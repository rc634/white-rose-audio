#pragma once
#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/BassEngine.h"
#include "dsp/Spectrum.h"

// BASALT: a valve bass amp. Mono: a stereo track is summed on the way in and
// gets the same signal on both sides on the way out. No latency.
class BasaltProcessor final : public juce::AudioProcessor {
public:
    BasaltProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Basalt"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ---- for the panel
    static constexpr int kFifo = bass::Spectrum::kSize;
    void readInput(std::array<float, kFifo>& out) const { read(in_, out); }       // the newest 8192 samples, oldest first
    void readOutput(std::array<float, kFifo>& out) const { read(out_, out); }
    double sampleRateNow() const { return rate_.load(std::memory_order_relaxed); }
    float takeInPeak() { return inPeak_.exchange(0.f, std::memory_order_relaxed); }
    float takeOutPeak() { return outPeak_.exchange(0.f, std::memory_order_relaxed); }
    float takePreLimitPeak() { return prePeak_.exchange(0.f, std::memory_order_relaxed); }      // before the limiter
    float reductionDb() const { return reduction_.load(std::memory_order_relaxed); }
    float glow() const { return glow_.load(std::memory_order_relaxed); }
    float uiZoom() const { return float(double(params.state.getProperty("uiZoom", 0.0))); }
    void setUiZoom(float z) { params.state.setProperty("uiZoom", double(z), nullptr); }

    juce::AudioProcessorValueTreeState params;

private:
    struct Fifo { std::array<std::atomic<float>, kFifo> data{}; std::atomic<int> pos{0}; };
    static void read(const Fifo& f, std::array<float, kFifo>& out) {
        const int pos = f.pos.load(std::memory_order_relaxed);
        for (int i = 0; i < kFifo; ++i) out[std::size_t(i)] = f.data[std::size_t((pos + i) % kFifo)].load(std::memory_order_relaxed);
    }
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();

    bass::Engine engine_;
    std::array<std::atomic<float>*, bass::NumParams> raw_{};
    juce::AudioBuffer<float> mono_;
    Fifo in_, out_;
    std::atomic<double> rate_{48000.0};
    std::atomic<float> inPeak_{0.f}, outPeak_{0.f}, prePeak_{0.f}, reduction_{0.f}, glow_{0.f};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BasaltProcessor)
};
