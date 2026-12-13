#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

// The panel: a pixel-art tape echo, drawn at 400x268 art pixels and scaled up
// (2x, 3x or 4x - the sizes that fit the screen) with hard edges, in the game's
// palette and fonts.
//
//   top     the maker's plate, a display (what the mouse is over), LINK, size, power
//   decks   one window per tape: two reels turning at the tape's speed (TIME),
//           the tape (it browns and spots with AGE), the heads, a level meter
//   knobs   per tape: TIME, FEEDBACK, AGE / WET, DRY, XTALK / DUCK, LOW CUT,
//           HIGH CUT. On a mono track
//           the second deck is covered: one tape.
class WhiteRoseTapeEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit WhiteRoseTapeEditor(WhiteRoseTapeProcessor&);
    ~WhiteRoseTapeEditor() override;

    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int kWidth = 400, kHeight = 268;

private:
    struct Hot {
        enum Kind { Knob, Link, Size } kind;
        juce::Rectangle<int> r;
        int index = 0;               // knob: parameter
    };

    void timerCallback() override;
    void layout();
    const Hot* hotAt(juce::Point<int> screen) const;
    juce::RangedAudioParameter* param(int id) const;
    void setLinked(int id, float normalised);     // sets a knob, and its twin when LINK is on
    juce::String readout() const;
    std::vector<int> scales() const;
    bool deckLive(int tape) const { return tape == 0 || proc_.isStereo(); }

    void put(int x, int y, std::uint32_t c);
    std::uint32_t get(int x, int y) const;
    void fill(int x, int y, int w, int h, std::uint32_t c);
    void frame(int x, int y, int w, int h, std::uint32_t c);
    int text(int x, int y, const juce::String& s, std::uint32_t c, bool big);
    static int textWidth(const juce::String& s, bool big);
    void knob(int cx, int cy, int id, bool big, bool live);
    void reel(int cx, int cy, float angle, float pack, int tape, bool live);
    void drawCase();
    void drawTop();
    void drawDeck(int tape);

    WhiteRoseTapeProcessor& proc_;
    juce::Image canvas_;
    std::uint8_t* pixels_ = nullptr;
    int stride_ = 0;

    std::vector<Hot> hots_;
    int hover_ = -1, dragParam_ = -1;
    float dragStart_ = 0.f;
    juce::Point<int> dragFrom_;
    double now_ = 0.0, last_ = 0.0;
    std::array<float, 2> angle_{}, level_{};
    bool wasStereo_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WhiteRoseTapeEditor)
};
