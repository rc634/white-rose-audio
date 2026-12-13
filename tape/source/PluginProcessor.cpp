#include "PluginProcessor.h"

#include "PluginEditor.h"

namespace {

juce::String format(float v, const juce::String& unit) {
    if (unit == "ms") return v >= 1000.f ? juce::String(v / 1000.f, 2) + " s" : juce::String(juce::roundToInt(v)) + " ms";
    if (unit == "pct") return juce::String(juce::roundToInt(v * 100.f)) + "%";
    if (unit == "hz") {
        if (v <= 20.5f) return "OFF";
        if (v >= 19900.f) return "OFF";
        return v >= 1000.f ? juce::String(v / 1000.f, 1) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz";
    }
    if (unit == "toggle") return v > 0.5f ? "ON" : "OFF";
    return juce::String(v, 2);
}

}  // namespace

juce::AudioProcessorValueTreeState::ParameterLayout WhiteRoseTapeProcessor::makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const tape::ParamInfo& p : tape::kParams) {
        const juce::String unit(p.unit);
        if (unit == "toggle") {
            layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{p.id, 1}, p.name, p.def > 0.5f));
            continue;
        }
        juce::NormalisableRange<float> range(p.min, p.max);
        if (p.centre > 0.f) range.setSkewForCentre(p.centre);
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{p.id, 1}, p.name, range, p.def,
            juce::AudioParameterFloatAttributes()
                .withLabel(unit == "ms" ? "ms" : unit == "pct" ? "%" : unit == "hz" ? "Hz" : "")
                .withStringFromValueFunction([unit](float v, int) { return format(v, unit); })));
    }
    return layout;
}

WhiteRoseTapeProcessor::WhiteRoseTapeProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "TokkiTape", makeLayout()) {   // "TokkiTape": the saved state's tag, kept so projects saved before the rename still load
    for (int i = 0; i < tape::NumParams; ++i)
        raw_[std::size_t(i)] = params.getRawParameterValue(tape::kParams[std::size_t(i)].id);
}

void WhiteRoseTapeProcessor::prepareToPlay(double sampleRate, int) {
    rate_ = sampleRate;
    engine_.prepare(sampleRate);
}

bool WhiteRoseTapeProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    // mono -> mono (one tape), mono -> stereo and stereo -> stereo (two tapes)
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (out == juce::AudioChannelSet::mono()) return in == juce::AudioChannelSet::mono();
    if (out == juce::AudioChannelSet::stereo())
        return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    return false;
}

void WhiteRoseTapeProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    for (int i = 0; i < tape::NumParams; ++i) engine_.setParam(i, raw_[std::size_t(i)]->load(std::memory_order_relaxed));
    const int n = buffer.getNumSamples();
    const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels();
    const bool stereo = outs >= 2;
    stereo_.store(stereo, std::memory_order_relaxed);
    if (stereo && ins == 1) buffer.copyFrom(1, 0, buffer, 0, 0, n);         // mono in, stereo out: both tapes hear it
    engine_.process(buffer.getWritePointer(0), stereo ? buffer.getWritePointer(1) : nullptr, n);
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    for (int k = 0; k < 2; ++k) {
        const auto& t = engine_.tape(k);
        level_[std::size_t(k)].store(std::max(level_[std::size_t(k)].load(std::memory_order_relaxed), t.level()), std::memory_order_relaxed);
        speed_[std::size_t(k)].store(float(t.speed() * rate_), std::memory_order_relaxed);
        duck_[std::size_t(k)].store(engine_.ducking(k), std::memory_order_relaxed);
    }
}

juce::AudioProcessorEditor* WhiteRoseTapeProcessor::createEditor() { return new WhiteRoseTapeEditor(*this); }

void WhiteRoseTapeProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, destData);
}

void WhiteRoseTapeProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(params.state.getType())) params.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WhiteRoseTapeProcessor(); }
