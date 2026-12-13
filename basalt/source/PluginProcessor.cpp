#include "PluginProcessor.h"

#include "PluginEditor.h"

namespace {

juce::String format(float v, const juce::String& unit) {
    if (unit == "ten") return juce::String(v * 10.f, 1);
    if (unit == "db") return (v > 0.05f ? "+" : "") + juce::String(v, 1) + " dB";
    if (unit == "trim") { const float d = bass::trimDb(v); return (d > 0.05f ? "+" : "") + juce::String(d, 1) + " dB"; }
    if (unit == "eq") { const float d = bass::eqDb(v, 13.f); return std::abs(d) < 0.05f ? juce::String("FLAT") : (d > 0.f ? "+" : "") + juce::String(d, 1) + " dB"; }
    if (unit == "mix") {
        const int b = juce::roundToInt(v * 100.f);
        return b == 0 ? juce::String("A") : b == 100 ? juce::String("B") : "A " + juce::String(100 - b) + " : B " + juce::String(b);
    }
    return juce::String(v, 2);
}

}  // namespace

juce::AudioProcessorValueTreeState::ParameterLayout BasaltProcessor::makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const bass::ParamInfo& p : bass::kParams) {
        const juce::String unit(p.unit);
        if (unit == "toggle") {
            layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{p.id, 1}, p.name, p.def > 0.5f));
        } else if (unit == "size") {
            layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{p.id, 1}, p.name, juce::StringArray{"8 inch", "10 inch", "12 inch", "15 inch"}, int(p.def)));
        } else if (unit == "count") {
            layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{p.id, 1}, p.name, juce::StringArray{"1x1", "1x2", "2x2"}, int(p.def)));
        } else {
            layout.add(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{p.id, 1}, p.name, juce::NormalisableRange<float>(p.min, p.max), p.def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction([unit](float v, int) { return format(v, unit); })));
        }
    }
    return layout;
}

BasaltProcessor::BasaltProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::mono(), true)
                         .withOutput("Output", juce::AudioChannelSet::mono(), true)),
      params(*this, nullptr, "Basalt", makeLayout()) {
    for (int i = 0; i < bass::NumParams; ++i) raw_[std::size_t(i)] = params.getRawParameterValue(bass::kParams[std::size_t(i)].id);
}

void BasaltProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine_.prepare(sampleRate);
    rate_.store(sampleRate, std::memory_order_relaxed);
    mono_.setSize(2, juce::jmax(16, samplesPerBlock));
}

// mono -> mono, mono -> stereo, stereo -> stereo
bool BasaltProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const bool inOk = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk && in.size() <= out.size();
}

void BasaltProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    for (int i = 0; i < bass::NumParams; ++i) engine_.setParam(i, raw_[std::size_t(i)]->load(std::memory_order_relaxed));
    const int n = buffer.getNumSamples(), ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels();
    if (n == 0 || buffer.getNumChannels() == 0) return;
    if (mono_.getNumSamples() < n) mono_.setSize(2, n, false, false, true);
    float* in = mono_.getWritePointer(0);
    float* out = mono_.getWritePointer(1);
    if (ins >= 2 && buffer.getNumChannels() >= 2) for (int i = 0; i < n; ++i) in[i] = 0.5f * (buffer.getSample(0, i) + buffer.getSample(1, i));
    else std::copy(buffer.getReadPointer(0), buffer.getReadPointer(0) + n, in);

    engine_.process(in, out, n);

    for (int c = 0; c < buffer.getNumChannels(); ++c) {
        if (c < juce::jmax(1, outs)) buffer.copyFrom(c, 0, out, n);
        else buffer.clear(c, 0, n);
    }
    // for the panel: the analyser's two signals, the meters
    int pi = in_.pos.load(std::memory_order_relaxed), po = out_.pos.load(std::memory_order_relaxed);
    float inPeak = 0.f, outPeak = 0.f;
    for (int i = 0; i < n; ++i) {
        in_.data[std::size_t(pi)].store(in[i], std::memory_order_relaxed);
        out_.data[std::size_t(po)].store(out[i], std::memory_order_relaxed);
        pi = (pi + 1) % kFifo;
        po = (po + 1) % kFifo;
        inPeak = std::max(inPeak, std::abs(in[i]));
        outPeak = std::max(outPeak, std::abs(out[i]));
    }
    in_.pos.store(pi, std::memory_order_relaxed);
    out_.pos.store(po, std::memory_order_relaxed);
    if (inPeak > inPeak_.load(std::memory_order_relaxed)) inPeak_.store(inPeak, std::memory_order_relaxed);
    if (outPeak > outPeak_.load(std::memory_order_relaxed)) outPeak_.store(outPeak, std::memory_order_relaxed);
    const float pre = engine_.takePreLimitPeak();
    if (pre > prePeak_.load(std::memory_order_relaxed)) prePeak_.store(pre, std::memory_order_relaxed);
    reduction_.store(engine_.reductionDb(), std::memory_order_relaxed);
    glow_.store(engine_.glow(), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* BasaltProcessor::createEditor() { return new BasaltEditor(*this); }

void BasaltProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void BasaltProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) params.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BasaltProcessor(); }
