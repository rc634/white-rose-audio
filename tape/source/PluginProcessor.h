#pragma once
#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/TapeEngine.h"

class WhiteRoseTapeProcessor final : public juce::AudioProcessor {
public:
    WhiteRoseTapeProcessor();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "White Rose Tape"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // for the panel
    bool isStereo() const { return stereo_.load(std::memory_order_relaxed); }
    float takeLevel(int tape) { return level_[std::size_t(tape)].exchange(0.f, std::memory_order_relaxed); }
    float tapeSpeed(int tape) const { return speed_[std::size_t(tape)].load(std::memory_order_relaxed); }   // tape lengths per second
    float ducking(int tape) const { return duck_[std::size_t(tape)].load(std::memory_order_relaxed); }      // 1: not ducked
    int uiScale() const { return int(params.state.getProperty("uiScale", 3)); }
    void setUiScale(int s) { params.state.setProperty("uiScale", s, nullptr); }

    juce::AudioProcessorValueTreeState params;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();

    tape::Engine engine_;
    std::array<std::atomic<float>*, tape::NumParams> raw_{};
    std::atomic<bool> stereo_{true};
    std::array<std::atomic<float>, 2> level_{}, speed_{}, duck_{};
    double rate_ = 48000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WhiteRoseTapeProcessor)
};
