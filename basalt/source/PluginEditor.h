#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "dsp/Tuner.h"

// The panel: 420x270 art pixels, scaled up with hard edges - black, plain.
//
//   top      the name, a display (what the mouse is over), the OUTPUT METER (level, a peak
//            that holds, and a lamp: amber when the limiter is working, red when the
//            output clips), the size key
//   graph    an analyser, 20 Hz to 20 kHz: the bass going in (orange), what comes
//            out (yellow), and the amp's own curve (off-white: tone stacks, graphic
//            EQ, BOOM / PRESENCE and the speaker). In its top right corner, the TUNER:
//            the note being played and how many cents flat or sharp it is.
//            These three are drawn as smooth lines over the pixel-art grid.
//   row 1    INPUT (gain, comp) | CHANNEL A | CHANNEL B (gain, bass, mid, treble)
//   row 2    POWER (mix, volume, boom, presence) | GRAPHIC EQ (12 bands) |
//            SPEAKER (size, how many, on / off), LEVEL, the limiter
class BasaltEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BasaltEditor(BasaltProcessor&);
    ~BasaltEditor() override;

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int kWidth = 420, kHeight = 270;
    static constexpr int kColumns = 192;                 // points along each curve

private:
    struct Hot {
        enum Kind { Knob, Slider, Toggle, Cycle, Size, Meter, TunerBox } kind;
        juce::Rectangle<int> r;
        int param = -1;
        std::uint32_t colour = 0;
        const char* label = "";
    };

    void timerCallback() override;
    void layout();
    int hotAt(juce::Point<int> screen) const;
    juce::Point<int> toArt(juce::Point<int> screen) const;
    juce::RangedAudioParameter* param(int id) const;
    float value(int id) const;
    float raw(int id) const;
    void setNow(int id, float normalised);
    bool isActive(int i) const { return i >= 0 && (drag_ == i || (drag_ < 0 && hover_ == i)); }
    juce::String readout() const;
    std::vector<float> zooms() const;
    void analyse();

    void put(int x, int y, std::uint32_t c);
    void fill(int x, int y, int w, int h, std::uint32_t c);
    void frame(int x, int y, int w, int h, std::uint32_t c);
    void disc(float cx, float cy, float r, std::uint32_t c);
    int text(int x, int y, const juce::String& s, std::uint32_t c, bool big);
    static int textWidth(const juce::String& s, bool big);
    void knob(int cx, int cy, int id, bool active, std::uint32_t lit);
    void key(const juce::Rectangle<int>& r, const juce::String& label, bool lit, bool hot, std::uint32_t litColour);
    void plate(int x, int y, int w, int h, const char* title, std::uint32_t colour);
    void drawTop();
    void drawGraph();
    void drawTuner();
    void drawMeter();
    void drawRows();
    void drawSpeaker(int x, int y);
    void drawCurves(juce::Graphics&);

    BasaltProcessor& proc_;
    juce::Image canvas_;
    std::uint8_t* pixels_ = nullptr;
    int stride_ = 0;
    float zoom_ = 2.f;

    std::vector<Hot> hots_;
    int hover_ = -1, drag_ = -1;
    float dragStart_ = 0.f;
    juce::Point<int> dragFrom_;

    bass::Spectrum spectrum_;
    bass::Tuner tuner_;
    bass::Tuner::Reading tuned_;
    float cents_ = 0.f, holdPeak_ = 0.f, prePeak_ = 0.f, clipLamp_ = 0.f, limitLamp_ = 0.f, limitDb_ = 0.f;
    int tunerSilent_ = 1000, holdFrames_ = 0;
    std::array<float, BasaltProcessor::kFifo> samples_{};
    std::array<float, kColumns> inDb_{}, outDb_{}, curveDb_{};
    float inPeak_ = 0.f, outPeak_ = 0.f, reduction_ = 0.f, glow_ = 0.f, noteDb_ = -140.f;
    double noteHz_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BasaltEditor)
};
