#include "PluginEditor.h"

#include "ui/PixelData.h"

using namespace tokki::ui;

namespace {

const std::uint32_t INK = night[0];
const std::uint32_t CYAN = accent[2], PINK = accent[1], GOLD = accent[4], LIME = accent[3], VIOLET = accent[0];
const std::uint32_t ORANGE = ember[3], WHITE = 0xffd9dae4;      // the input is orange, the output yellow (GOLD), the amp's curve an off-white
const std::uint32_t WHITE_WARM = 0xffe6dccd, WHITE_COOL = 0xffcbdcec;      // ...that drifts from a warm tint in the lows to a cool one in the highs
const std::uint32_t PANEL = 0xff0b0a10, PLATE = 0xff14131b, EDGE = 0xff25232f, RULE = 0xff1c1b25;       // the blacks

// ---- where things are (art pixels)
constexpr int kLcdX = 70, kLcdY = 3, kLcdW = 206, kLcdH = 14;
constexpr int kMeterX = 283, kMeterBarX = 299, kMeterSegs = 27, kMeterLampX = 357;      // the output meter: 2 dB a segment, -54 .. 0
const juce::Rectangle<int> kMeterRect{kMeterX, 3, 84, 14};
const juce::Rectangle<int> kSizeKey{372, 5, 22, 10};
constexpr int kGraphX = 6, kGraphY = 22, kGraphW = 408, kGraphH = 90;
constexpr int kPlotX = 30, kPlotY = 26, kPlotW = 380, kPlotH = 76;              // the plot itself, inside the frame
constexpr int kTunerX = kPlotX + kPlotW - 92, kTunerY = kPlotY + 1, kTunerW = 91, kTunerH = 25;
constexpr float kDbTop = 0.f, kDbBottom = -90.f, kCurveZero = -36.f;           // the amp's curve is drawn about the -36 dB line
constexpr double kHzLo = 20.0, kHzHi = 20000.0;
constexpr int kRow1 = 116, kRow1H = 62, kRow2 = 182, kRow2H = 82;
constexpr int kInX = 6, kInW = 86, kChAX = 96, kChBX = 257, kChW = 157;
constexpr int kPowX = 6, kPowW = 128, kGeqX = 138, kGeqW = 176, kSpkX = 318, kSpkW = 96;
constexpr int kSliderTop = 15, kSliderTravel = 46;

const Glyph* findGlyph(const Glyph* font, std::size_t count, juce::juce_wchar ch) {
    for (std::size_t i = 0; i < count; ++i)
        if (font[i].ch == ch) return &font[i];
    return nullptr;
}

float xOfHz(double hz) { return float(std::log(hz / kHzLo) / std::log(kHzHi / kHzLo)); }               // 0..1 across the plot
float yOfDb(float db) { return std::clamp((kDbTop - db) / (kDbTop - kDbBottom), 0.f, 1.f); }          // 0 at the top

// the limiter's lamp: dark blue for silence, through green and gold, to red at full scale
std::uint32_t levelColour(float peak) {
    const float db = 20.f * std::log10(std::max(peak, 1e-5f));
    static const std::uint32_t ramp[] = {night[2], sea[1], sea[3], accent[2], accent[3], accent[4], honey[3], poppy[1]};
    const int i = std::clamp(int((db + 48.f) / 48.f * 7.f + 0.5f), 0, 7);
    return ramp[i];
}

juce::String noteName(double hz) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int midi = juce::roundToInt(69.0 + 12.0 * std::log2(hz / 440.0));
    return juce::String(names[((midi % 12) + 12) % 12]) + juce::String(midi / 12 - 1);
}

}  // namespace

// ============================================================================ setup

BasaltEditor::BasaltEditor(BasaltProcessor& p)
    : AudioProcessorEditor(p), proc_(p),
      canvas_(juce::Image::ARGB, kWidth, kHeight, true, juce::SoftwareImageType()) {
    inDb_.fill(-140.f);
    outDb_.fill(-140.f);
    curveDb_.fill(0.f);
    const auto fits = zooms();
    zoom_ = proc_.uiZoom();
    const auto near = [this](float z) { return std::abs(z - zoom_) < 0.01f; };
    if (std::none_of(fits.begin(), fits.end(), near)) zoom_ = fits.back();
    layout();
    setSize(juce::roundToInt(float(kWidth) * zoom_), juce::roundToInt(float(kHeight) * zoom_));
    setOpaque(true);
    for (int k = 0; k < 8; ++k) analyse();          // (the curves settle before the first frame)
    startTimerHz(30);
}

BasaltEditor::~BasaltEditor() { stopTimer(); }

std::vector<float> BasaltEditor::zooms() const {
    std::vector<float> fit;
    double h = 900.0, w = 1440.0;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) { h = d->userBounds.getHeight(); w = d->userBounds.getWidth(); }
    for (float z : {1.5f, 2.f, 2.5f, 3.f})
        if (double(kHeight) * z + 90.0 <= h && double(kWidth) * z <= w) fit.push_back(z);
    if (fit.empty()) fit.push_back(1.5f);
    return fit;
}

juce::RangedAudioParameter* BasaltEditor::param(int id) const { return proc_.params.getParameter(bass::kParams[std::size_t(id)].id); }
float BasaltEditor::value(int id) const { return param(id)->getValue(); }
float BasaltEditor::raw(int id) const { return param(id)->convertFrom0to1(param(id)->getValue()); }

void BasaltEditor::setNow(int id, float v) {
    auto* p = param(id);
    p->beginChangeGesture();
    p->setValueNotifyingHost(juce::jlimit(0.f, 1.f, v));
    p->endChangeGesture();
}

void BasaltEditor::layout() {
    hots_.clear();
    hover_ = -1;
    hots_.push_back({Hot::Size, kSizeKey, 0, 0, ""});
    hots_.push_back({Hot::Meter, kMeterRect, 0, 0, ""});
    hots_.push_back({Hot::TunerBox, {kTunerX, kTunerY, kTunerW, kTunerH}, 0, 0, ""});
    auto knobAt = [this](int cx, int cy, int id, std::uint32_t colour, const char* label) {
        hots_.push_back({Hot::Knob, {cx - 15, cy - 14, 30, 36}, id, colour, label});
    };
    knobAt(kInX + 24, kRow1 + 30, bass::InGain, ORANGE, "GAIN");
    knobAt(kInX + 62, kRow1 + 30, bass::Comp, ORANGE, "COMP");
    const char* chNames[4] = {"GAIN", "BASS", "MID", "TREBLE"};
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 4; ++k)
            knobAt((c == 0 ? kChAX : kChBX) + 23 + k * 37, kRow1 + 30, (c == 0 ? bass::AGain : bass::BGain) + k, c == 0 ? CYAN : PINK, chNames[k]);
    const int pow[4] = {bass::Mix, bass::Volume, bass::Boom, bass::Presence};
    const char* powNames[4] = {"MIX", "VOLUME", "BOOM", "PRES"};
    for (int k = 0; k < 4; ++k) knobAt(kPowX + 19 + k * 30, kRow2 + 32, pow[k], LIME, powNames[k]);
    for (int k = 0; k < bass::kBands; ++k)
        hots_.push_back({Hot::Slider, {kGeqX + 7 + k * 13, kRow2 + kSliderTop - 3, 13, kSliderTravel + 7}, bass::Geq0 + k, VIOLET, bass::kBandNames[k]});
    hots_.push_back({Hot::Toggle, {kGeqX + kGeqW - 22, kRow2 + 3, 18, 8}, bass::GeqOn, VIOLET, "ON"});
    hots_.push_back({Hot::Cycle, {kSpkX + 50, kRow2 + 14, 42, 10}, bass::SpkSize, GOLD, ""});
    hots_.push_back({Hot::Cycle, {kSpkX + 50, kRow2 + 27, 42, 10}, bass::SpkCount, GOLD, ""});
    hots_.push_back({Hot::Toggle, {kSpkX + 50, kRow2 + 40, 42, 10}, bass::CabOn, GOLD, ""});
    knobAt(kSpkX + 24, kRow2 + 67, bass::OutLevel, GOLD, "");
    hots_.push_back({Hot::Toggle, {kSpkX + 50, kRow2 + 66, 42, 10}, bass::LimitOn, GOLD, "LIMIT"});
}

// ============================================================================ the mouse

juce::Point<int> BasaltEditor::toArt(juce::Point<int> s) const {
    return {s.x * kWidth / juce::jmax(1, getWidth()), s.y * kHeight / juce::jmax(1, getHeight())};
}

int BasaltEditor::hotAt(juce::Point<int> screen) const {
    const auto a = toArt(screen);
    for (int i = 0; i < int(hots_.size()); ++i)
        if (hots_[std::size_t(i)].r.contains(a)) return i;
    return -1;
}

void BasaltEditor::mouseMove(const juce::MouseEvent& e) { hover_ = hotAt(e.getPosition()); }
void BasaltEditor::mouseExit(const juce::MouseEvent&) { if (drag_ < 0) hover_ = -1; }

void BasaltEditor::mouseDown(const juce::MouseEvent& e) {
    const int i = hotAt(e.getPosition());
    hover_ = i;
    if (i < 0) return;
    const Hot& h = hots_[std::size_t(i)];
    switch (h.kind) {
        case Hot::Knob:
        case Hot::Slider:
            drag_ = i;
            dragStart_ = value(h.param);
            dragFrom_ = e.getPosition();
            param(h.param)->beginChangeGesture();
            if (h.kind == Hot::Slider) mouseDrag(e);                       // a slider jumps to where it is clicked
            break;
        case Hot::Toggle:
            setNow(h.param, value(h.param) > 0.5f ? 0.f : 1.f);
            break;
        case Hot::Cycle: {
            const int count = h.param == bass::SpkSize ? 4 : 3, now = juce::roundToInt(raw(h.param));
            const int next = (now + (e.mods.isPopupMenu() ? count - 1 : 1)) % count;        // right click: back
            setNow(h.param, float(next) / float(count - 1));
            break;
        }
        case Hot::Meter:
        case Hot::TunerBox:
            break;
        case Hot::Size: {
            const auto fit = zooms();
            float next = fit.front();
            for (float z : fit) if (z > zoom_ + 0.01f) { next = z; break; }
            zoom_ = next;
            proc_.setUiZoom(zoom_);
            setSize(juce::roundToInt(float(kWidth) * zoom_), juce::roundToInt(float(kHeight) * zoom_));
            break;
        }
    }
}

void BasaltEditor::mouseDrag(const juce::MouseEvent& e) {
    if (drag_ < 0) return;
    const Hot& h = hots_[std::size_t(drag_)];
    if (h.kind == Hot::Slider) {
        const float y = float(e.y) * float(kHeight) / float(juce::jmax(1, getHeight()));
        float v = 1.f - (y - float(kRow2 + kSliderTop)) / float(kSliderTravel);
        if (std::abs(v - 0.5f) < 0.03f) v = 0.5f;                          // a catch at 0 dB
        param(h.param)->setValueNotifyingHost(juce::jlimit(0.f, 1.f, v));
    } else {
        const float moved = float((dragFrom_.y - e.y) + (e.x - dragFrom_.x)) / (100.f * zoom_);
        param(h.param)->setValueNotifyingHost(juce::jlimit(0.f, 1.f, dragStart_ + moved * (e.mods.isShiftDown() ? 0.2f : 1.f)));
    }
}

void BasaltEditor::mouseUp(const juce::MouseEvent& e) {
    if (drag_ >= 0) { param(hots_[std::size_t(drag_)].param)->endChangeGesture(); drag_ = -1; }
    hover_ = hotAt(e.getPosition());
}

void BasaltEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    const int i = hotAt(e.getPosition());
    if (i < 0) return;
    const Hot& h = hots_[std::size_t(i)];
    if (h.kind == Hot::Knob || h.kind == Hot::Slider) setNow(h.param, param(h.param)->getDefaultValue());
}

void BasaltEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int i = hotAt(e.getPosition());
    if (i < 0 || drag_ >= 0) return;
    const Hot& h = hots_[std::size_t(i)];
    if (h.kind != Hot::Knob && h.kind != Hot::Slider) return;
    setNow(h.param, value(h.param) + (w.deltaY + (w.isReversed ? -w.deltaX : w.deltaX)) * 0.12f);
}

// ============================================================================ the analyser

void BasaltEditor::analyse() {
    const double fs = proc_.sampleRateNow();
    auto bandOf = [](int k, double& lo, double& hi) {
        lo = kHzLo * std::pow(kHzHi / kHzLo, (double(k) - 0.5) / double(kColumns - 1));
        hi = kHzLo * std::pow(kHzHi / kHzLo, (double(k) + 0.5) / double(kColumns - 1));
    };
    auto follow = [&](std::array<float, kColumns>& shown) {
        std::array<float, kColumns> now{};
        for (int k = 0; k < kColumns; ++k) { double lo, hi; bandOf(k, lo, hi); now[std::size_t(k)] = hi < fs * 0.49 ? spectrum_.level(lo, hi) : -140.f; }
        for (int k = 0; k < kColumns; ++k) {                              // a little smoothing along the curve, then in time
            const float a = now[std::size_t(std::max(k - 1, 0))], b = now[std::size_t(k)], c = now[std::size_t(std::min(k + 1, kColumns - 1))];
            const float v = std::max(b, 0.25f * a + 0.5f * b + 0.25f * c);
            float& s = shown[std::size_t(k)];
            s = v > s ? s + (v - s) * 0.6f : std::max(v, s - 2.2f);        // up fast, down at 2.2 dB a frame
        }
    };
    proc_.readInput(samples_);
    // the tuner listens to the bass itself (the input), not to the amp
    const auto heard = tuner_.listen(samples_.data(), int(samples_.size()), fs);
    if (heard.heard) {
        cents_ = (tunerSilent_ < 6 && heard.midi == tuned_.midi) ? cents_ + (heard.cents - cents_) * 0.35f : heard.cents;       // steady on one note, instant on a new one
        tuned_ = heard;
        tunerSilent_ = 0;
    } else if (tunerSilent_ < 1000) ++tunerSilent_;
    spectrum_.analyse(samples_.data(), fs);
    follow(inDb_);
    proc_.readOutput(samples_);
    spectrum_.analyse(samples_.data(), fs);
    follow(outDb_);
    double hz = 0.0; float db = -140.f;
    if (spectrum_.peak(27.0, 1200.0, hz, db) && db > -66.f) { noteHz_ = hz; noteDb_ = db; } else noteDb_ = -140.f;

    // the amp's own curve, from the knobs as they are now
    std::array<float, bass::NumParams> p{};
    for (int i = 0; i < bass::NumParams; ++i) p[std::size_t(i)] = raw(i);
    bass::Curves curves;
    curves.design(p, fs, fs * bass::Engine::kOs);
    for (int k = 0; k < kColumns; ++k)
        curveDb_[std::size_t(k)] = float(curves.responseDb(kHzLo * std::pow(kHzHi / kHzLo, double(k) / double(kColumns - 1))));
}

void BasaltEditor::timerCallback() {
    inPeak_ = std::max(proc_.takeInPeak(), inPeak_ * 0.85f);
    const float outNow = proc_.takeOutPeak(), preNow = proc_.takePreLimitPeak();
    outPeak_ = std::max(outNow, outPeak_ * 0.85f);
    prePeak_ = std::max(preNow, prePeak_ * 0.85f);
    if (outNow >= holdPeak_) { holdPeak_ = outNow; holdFrames_ = 45; }           // the peak holds for 1.5 s, then falls
    else if (--holdFrames_ < 0) holdPeak_ *= 0.9f;
    const bool limiting = value(bass::LimitOn) > 0.5f;
    const float squashed = (limiting && outNow > 1e-4f) ? 20.f * std::log10(std::max(preNow, 1e-5f) / outNow) : 0.f;       // dB the limiter took off the peak
    limitDb_ = std::max(squashed, limitDb_ * 0.9f);
    limitLamp_ = squashed > 1.f ? 1.f : limitLamp_ * 0.93f;
    clipLamp_ = ((!limiting && outNow >= 0.999f) || squashed > 6.f) ? 1.f : clipLamp_ * 0.96f;
    reduction_ = proc_.reductionDb();
    glow_ += (proc_.glow() - glow_) * 0.3f;
    analyse();
    repaint();
}

juce::String BasaltEditor::readout() const {
    const int i = drag_ >= 0 ? drag_ : hover_;
    if (i >= 0) {
        const Hot& h = hots_[std::size_t(i)];
        const juce::String name = juce::String(bass::kParams[std::size_t(h.param < 0 ? 0 : h.param)].name).toUpperCase();
        switch (h.kind) {
            case Hot::Knob:
            case Hot::Slider: return name + "  " + param(h.param)->getCurrentValueAsText().toUpperCase();
            case Hot::Toggle:
                if (h.param == bass::CabOn) return value(h.param) > 0.5f ? "SPEAKER ON" : "SPEAKER OFF: A DIRECT OUT";
                if (h.param == bass::LimitOn) return value(h.param) > 0.5f ? "LIMITER ON: SOFT CEILING" : "LIMITER OFF";
                return name + (value(h.param) > 0.5f ? "  ON" : "  OFF");
            case Hot::Cycle:
                return h.param == bass::SpkSize ? "SPEAKER SIZE  " + juce::String(bass::kSizes[juce::roundToInt(raw(h.param))]) + " INCH"
                                                : "SPEAKERS  " + juce::String(bass::kCountNames[juce::roundToInt(raw(h.param))]);
            case Hot::Size: return "SIZE " + juce::String(zoom_, 1) + "X";
            case Hot::Meter: {
                const float db = 20.f * std::log10(std::max(holdPeak_, 1e-5f));
                return "OUT PEAK " + juce::String(db, 1) + " DB" + (limitDb_ > 0.5f ? "  LIMIT " + juce::String(limitDb_, 1) : juce::String());
            }
            case Hot::TunerBox:
                return tunerSilent_ < 20 ? "TUNER  " + noteName(tuned_.hz) + "  " + juce::String(tuned_.hz, 2) + " HZ  " + (cents_ > 0.f ? "+" : "") + juce::String(cents_, 0) + " CENT"
                                         : juce::String("TUNER: PLAY ONE NOTE");
        }
    }
    const juce::String cab = value(bass::CabOn) > 0.5f
                                 ? juce::String(bass::kCounts[juce::roundToInt(raw(bass::SpkCount))]) + "X" + juce::String(bass::kSizes[juce::roundToInt(raw(bass::SpkSize))])
                                 : juce::String("DIRECT");
    return "VALVE BASS AMP  " + cab;
}

// ============================================================================ drawing: pixels

void BasaltEditor::put(int x, int y, std::uint32_t c) {
    if (x >= 0 && y >= 0 && x < kWidth && y < kHeight)
        *reinterpret_cast<std::uint32_t*>(pixels_ + y * stride_ + x * 4) = c;
}

void BasaltEditor::fill(int x, int y, int w, int h, std::uint32_t c) {
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) put(i, j, c);
}

void BasaltEditor::frame(int x, int y, int w, int h, std::uint32_t c) {
    fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c);
    fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c);
}

void BasaltEditor::disc(float cx, float cy, float r, std::uint32_t c) {
    for (int y = int(cy - r - 1); y <= int(cy + r + 1); ++y)
        for (int x = int(cx - r - 1); x <= int(cx + r + 1); ++x) {
            const float dx = float(x) + 0.5f - cx, dy = float(y) + 0.5f - cy;
            if (dx * dx + dy * dy <= r * r) put(x, y, c);
        }
}

int BasaltEditor::textWidth(const juce::String& s, bool big) {
    int w = 0;
    for (auto ch : s.toUpperCase()) {
        const Glyph* g = big ? findGlyph(kBigFont, std::size(kBigFont), ch) : findGlyph(kTinyFont, std::size(kTinyFont), ch);
        w += g ? g->width + 1 : (big ? 4 : 3);
    }
    return std::max(0, w - 1);
}

int BasaltEditor::text(int x, int y, const juce::String& s, std::uint32_t c, bool big) {
    for (auto ch : s.toUpperCase()) {
        const Glyph* g = big ? findGlyph(kBigFont, std::size(kBigFont), ch) : findGlyph(kTinyFont, std::size(kTinyFont), ch);
        if (g == nullptr) { x += big ? 4 : 3; continue; }
        for (int r = 0; r < (big ? 7 : 5); ++r)
            for (int k = 0; k < g->width; ++k)
                if (g->rows[r] & (1 << (g->width - 1 - k))) put(x + k, y + r, c);
        x += g->width + 1;
    }
    return x;
}

// ============================================================================ drawing: parts

// a black knob, a white pointer, a ring of lights in its section's colour
void BasaltEditor::knob(int cx, int cy, int id, bool active, std::uint32_t lit) {
    const float v = value(id);
    const float body = 7.5f, ringR = 10.5f;
    const auto& info = bass::kParams[std::size_t(id)];
    const juce::String unit(info.unit);
    const bool bipolar = unit == "eq" || unit == "mix" || id == bass::OutLevel;
    const float zero = id == bass::OutLevel ? param(id)->convertTo0to1(0.f) : 0.5f;
    for (int i = 0; i < 52; ++i) {
        const float f = float(i) / 51.f, a = juce::degreesToRadians(-150.f + 300.f * f);
        const bool on = bipolar ? (f >= std::min(v, zero) - 0.01f && f <= std::max(v, zero) + 0.01f) : (v > 0.004f && f <= v);
        put(cx + juce::roundToInt(ringR * std::sin(a)), cy - juce::roundToInt(ringR * std::cos(a)), on ? lit : EDGE);
    }
    disc(float(cx) + 0.5f, float(cy) + 0.5f, body + 1.f, INK);
    for (int dy = -int(body) - 1; dy <= int(body) + 1; ++dy)
        for (int dx = -int(body) - 1; dx <= int(body) + 1; ++dx) {
            const float d = std::sqrt(float(dx * dx + dy * dy));
            if (d > body) continue;
            const float light = -(float(dx) * 0.6f + float(dy) * 0.8f) / body;
            std::uint32_t c;
            if (d > body - 1.6f) c = light > 0.3f ? stone[1] : night[1];
            else c = light > 0.5f ? stone[2] : light > 0.f ? stone[1] : light > -0.45f ? stone[0] : night[1];
            put(cx + dx, cy + dy, c);
        }
    const float a = juce::degreesToRadians(-150.f + 300.f * v);
    for (float r = 2.f; r <= body - 0.5f; r += 0.5f)
        put(cx + juce::roundToInt(r * std::sin(a)), cy - juce::roundToInt(r * std::cos(a)), active ? GOLD : stone[6]);
}

void BasaltEditor::key(const juce::Rectangle<int>& r, const juce::String& label, bool lit, bool hot, std::uint32_t litColour) {
    frame(r.getX() - 1, r.getY() - 1, r.getWidth() + 2, r.getHeight() + 2, INK);
    fill(r.getX(), r.getY(), r.getWidth(), r.getHeight(), lit ? EDGE : PANEL);
    fill(r.getX(), r.getY(), r.getWidth(), 1, lit ? night[3] : RULE);
    text(r.getX() + (r.getWidth() - textWidth(label, false) + 1) / 2, r.getY() + (r.getHeight() - 5 + 1) / 2, label,
         hot ? stone[6] : lit ? litColour : stone[2], false);
}

// a section: a slightly lighter black, a hairline edge, its name with a short rule in its colour
void BasaltEditor::plate(int x, int y, int w, int h, const char* title, std::uint32_t colour) {
    fill(x, y, w, h, PLATE);
    frame(x, y, w, h, EDGE);
    text(x + 5, y + 4, title, stone[4], false);
    fill(x + 5, y + 11, textWidth(title, false), 1, colour);
}

// the cab's front, to scale: cones of the chosen size, as many as chosen
void BasaltEditor::drawSpeaker(int x, int y) {
    const int w = 42, h = 38;
    const bool on = value(bass::CabOn) > 0.5f;
    const int size = bass::kSizes[juce::roundToInt(raw(bass::SpkSize))], count = bass::kCounts[juce::roundToInt(raw(bass::SpkCount))];
    fill(x, y, w, h, INK);
    frame(x, y, w, h, on ? stone[1] : EDGE);
    for (int j = y + 2; j < y + h - 2; ++j)
        for (int i = x + 2; i < x + w - 2; ++i) put(i, j, ((i + j) % 2 == 0) ? PLATE : PANEL);
    const float r = float(size) * (count == 1 ? 1.07f : 0.54f);
    std::vector<juce::Point<float>> at;
    const float cx = float(x) + float(w) * 0.5f, cy = float(y) + float(h) * 0.5f;
    if (count == 1) at.push_back({cx, cy});
    if (count == 2) { at.push_back({cx, cy - 9.f}); at.push_back({cx, cy + 9.f}); }
    if (count == 4) for (float sx : {-10.f, 10.f}) for (float sy : {-9.f, 9.f}) at.push_back({cx + sx, cy + sy});
    for (auto c : at) {
        const float rr = std::min(r, count == 1 ? 16.f : 8.f);
        disc(c.x, c.y, rr + 1.f, INK);
        disc(c.x, c.y, rr, on ? stone[1] : night[1]);
        disc(c.x, c.y, rr - 1.5f, on ? stone[0] : PANEL);
        disc(c.x, c.y, std::max(1.5f, rr * 0.33f), on ? stone[3] : night[2]);
        if (on) put(int(c.x - rr * 0.15f), int(c.y - rr * 0.15f), stone[5]);
    }
}

// ============================================================================ drawing: the scene

void BasaltEditor::drawTop() {
    fill(0, 0, kWidth, kHeight, PANEL);
    fill(0, 0, kWidth, 20, INK);
    fill(0, 19, kWidth, 1, EDGE);
    text(7, 6, "BASALT", stone[6], true);
    fill(7, 15, textWidth("BASALT", true), 1, GOLD);
    fill(kLcdX - 1, kLcdY - 1, kLcdW + 2, kLcdH + 2, EDGE);
    fill(kLcdX, kLcdY, kLcdW, kLcdH, INK);
    juce::String shown = readout();
    while (shown.isNotEmpty() && textWidth(shown, true) > kLcdW - 8) shown = shown.dropLastCharacters(1);
    text(kLcdX + 4, kLcdY + 4, shown, honey[4], true);
    for (int i = 0; i < int(hots_.size()); ++i)
        if (hots_[std::size_t(i)].kind == Hot::Size)
            key(kSizeKey, juce::String(zoom_, std::abs(zoom_ - std::round(zoom_)) < 0.01f ? 0 : 1) + "X", true, isActive(i), stone[5]);
    // the valves, seen through a slot: they glow as the power stage works
    for (int k = 0; k < 4; ++k) {
        const int x = 400 + k * 4;
        fill(x, 6, 3, 9, night[1]);
        fill(x, 8, 3, 6, glow_ > 0.66f ? accent[4] : glow_ > 0.3f ? honey[3] : glow_ > 0.08f ? ember[1] : umber[2]);
        fill(x + 1, 7, 1, 1, stone[3]);
    }
}

// the graph's paper: frame, grid, scales (the curves themselves are drawn over it, smooth)
void BasaltEditor::drawGraph() {
    fill(kGraphX, kGraphY, kGraphW, kGraphH, INK);
    frame(kGraphX, kGraphY, kGraphW, kGraphH, EDGE);
    for (int db = 0; db >= -84; db -= 12) {
        const int y = kPlotY + juce::roundToInt(yOfDb(float(db)) * float(kPlotH));
        for (int x = kPlotX; x <= kPlotX + kPlotW; x += (db % 24 == 0 ? 2 : 4)) put(x, y, db == 0 ? EDGE : RULE);
        if (db % 24 == 0) { const juce::String s = juce::String(db); text(kPlotX - 3 - textWidth(s, false), y - 2, s, stone[2], false); }
    }
    text(kGraphX + 3, kGraphY + 3, "DB", stone[1], false);
    for (const auto& [hz, label] : {std::pair{20.0, "20"}, {50.0, "50"}, {100.0, "100"}, {200.0, "200"}, {500.0, "500"}, {1000.0, "1K"}, {2000.0, "2K"}, {5000.0, "5K"}, {10000.0, "10K"}, {20000.0, "20K"}}) {
        const int x = kPlotX + juce::roundToInt(xOfHz(hz) * float(kPlotW));
        for (int y = kPlotY; y <= kPlotY + kPlotH; y += 2) put(x, y, EDGE);
        const int tw = textWidth(label, false);
        text(std::min(x - tw / 2, kGraphX + kGraphW - tw - 2), kPlotY + kPlotH + 3, label, stone[2], false);
    }
    for (double hz : {30.0, 40.0, 60.0, 70.0, 80.0, 90.0, 300.0, 400.0, 600.0, 700.0, 800.0, 900.0, 3000.0, 4000.0, 6000.0, 7000.0, 8000.0, 9000.0}) {
        const int x = kPlotX + juce::roundToInt(xOfHz(hz) * float(kPlotW));
        for (int y = kPlotY; y <= kPlotY + kPlotH; y += 4) put(x, y, RULE);
    }
    // the key, and the note being played
    int x = kPlotX + 4;
    for (const auto& [label, colour] : {std::pair{"IN", ORANGE}, {"OUT", GOLD}, {"AMP CURVE", WHITE}}) {
        fill(x, kPlotY + 5, 6, 1, colour);
        x = text(x + 8, kPlotY + 3, label, stone[3], false) + 6;
    }
    drawTuner();
}

// The tuner, in the graph's top right corner: the note, its frequency, and a strip 50 cents either
// side of in tune. Green within 3 cents.
void BasaltEditor::drawTuner() {
    const int x = kTunerX, y = kTunerY, w = kTunerW, h = kTunerH;
    fill(x, y, w, h, INK);
    frame(x, y, w, h, EDGE);
    const bool live = tunerSilent_ < 20;                                   // (it holds its last reading for two thirds of a second)
    const bool inTune = live && std::abs(cents_) < 3.f;
    text(x + 4, y + 4, "TUNER", stone[2], false);
    const juce::String name = live ? noteName(tuned_.hz) : juce::String("--");
    text(x + 30, y + 3, name, inTune ? LIME : live ? GOLD : stone[1], true);
    if (live) {
        const juce::String hz = juce::String(tuned_.hz, 1) + " HZ";
        text(x + w - 4 - textWidth(hz, false), y + 4, hz, stone[3], false);
    }
    // the strip: a tick every 10 cents, the middle one tall
    const int sx = x + 5, sw = w - 10, sy = y + 15, mid = sx + sw / 2;
    fill(sx, sy + 3, sw + 1, 1, RULE);
    for (int c = -50; c <= 50; c += 10) {
        const int tx = mid + c * (sw / 2) / 50;
        fill(tx, sy + (c == 0 ? 0 : c % 50 == 0 ? 1 : 2), 1, c == 0 ? 7 : c % 50 == 0 ? 5 : 3, c == 0 ? stone[4] : EDGE);
    }
    if (live) {
        const int nx = mid + juce::roundToInt(std::clamp(cents_, -50.f, 50.f) * float(sw / 2) / 50.f);
        const std::uint32_t c = inTune ? LIME : std::abs(cents_) < 15.f ? GOLD : poppy[1];
        fill(nx - 1, sy, 3, 7, c);
        fill(std::min(nx, mid), sy + 3, std::abs(nx - mid) + 1, 1, c);
    }
}

// The output meter, in the top bar: -54 .. 0 dBFS at 2 dB a segment, a peak that holds, and a lamp:
// amber while the limiter is holding peaks down, red when the output clips (or the limiter is crushed).
void BasaltEditor::drawMeter() {
    text(kMeterX, 8, "OUT", stone[3], false);
    fill(kMeterBarX - 1, 5, kMeterSegs * 2 + 1, 10, INK);
    auto segOf = [](float peak) { return std::clamp(int((20.f * std::log10(std::max(peak, 1e-5f)) + 54.f) / 2.f + 1.f), 0, kMeterSegs); };
    const int lit = segOf(outPeak_), hold = segOf(holdPeak_);
    for (int i = 0; i < kMeterSegs; ++i) {
        const std::uint32_t on = i >= kMeterSegs - 1 ? poppy[1] : i >= kMeterSegs - 4 ? GOLD : LIME;          // red: the top 2 dB; gold: the 6 below
        fill(kMeterBarX + i * 2, 6, 1, 8, i < lit ? on : (i == hold - 1 && hold > 0) ? on : EDGE);
    }
    for (int db : {-48, -24, -12, 0}) put(kMeterBarX + (db + 54) / 2 * 2 - (db == 0 ? 2 : 0), 15, stone[1]);
    fill(kMeterLampX - 1, 6, 8, 8, INK);
    fill(kMeterLampX, 7, 6, 6, clipLamp_ > 0.25f ? poppy[1] : limitLamp_ > 0.25f ? honey[3] : EDGE);
}

void BasaltEditor::drawRows() {
    plate(kInX, kRow1, kInW, kRow1H, "INPUT", ORANGE);
    plate(kChAX, kRow1, kChW, kRow1H, "CHANNEL A", CYAN);
    plate(kChBX, kRow1, kChW, kRow1H, "CHANNEL B", PINK);
    // each channel's wave, in its colour, set pixel by pixel: a sine for A (clean), a triangle for B (driven)
    static constexpr int kSine[12] = {1, 2, 3, 3, 2, 1, -1, -2, -3, -3, -2, -1};
    static constexpr int kTriangle[12] = {0, 1, 2, 3, 2, 1, 0, -1, -2, -3, -2, -1};
    for (int c = 0; c < 2; ++c) {
        const int x0 = (c == 0 ? kChAX : kChBX) + 50, mid = kRow1 + 7;
        for (int i = 0; i < 30; ++i) put(x0 + i, mid - (c == 0 ? kSine : kTriangle)[i % 12], c == 0 ? CYAN : PINK);
        const float gain = value(bass::BGain);
        text(x0 + 35, kRow1 + 4, c == 0 ? "CLEAN" : (gain < 0.3f ? "CLEAN" : gain < 0.6f ? "CRUNCH" : "ROCK"), stone[2], false);
    }
    plate(kPowX, kRow2, kPowW, kRow2H, "POWER", LIME);
    plate(kGeqX, kRow2, kGeqW, kRow2H, "GRAPHIC EQ", VIOLET);
    plate(kSpkX, kRow2, kSpkW, kRow2H, "SPEAKER", GOLD);

    // the comp's meter: how much it is taking off, 3 dB a lamp
    text(kInX + 49, kRow1 + 4, "GR", stone[2], false);
    for (int k = 0; k < 6; ++k) fill(kInX + 60 + k * 4, kRow1 + 5, 3, 3, reduction_ > 0.5f + 3.f * float(k) ? (k < 4 ? ORANGE : poppy[1]) : EDGE);
    // which way MIX leans
    const float mix = value(bass::Mix);
    text(kPowX + 5, kRow2 + 20, "A", mix < 0.5f ? CYAN : stone[2], false);
    text(kPowX + 31, kRow2 + 20, "B", mix > 0.5f ? PINK : stone[2], false);

    const bool geqOn = value(bass::GeqOn) > 0.5f;
    const int zeroY = kRow2 + kSliderTop + kSliderTravel / 2;
    fill(kGeqX + 6, zeroY, bass::kBands * 13 + 2, 1, RULE);
    text(kGeqX + kGeqW - 13, kRow2 + kSliderTop - 2, "+12", stone[1], false);
    text(kGeqX + kGeqW - 9, zeroY - 2, "0", stone[1], false);
    text(kGeqX + kGeqW - 13, kRow2 + kSliderTop + kSliderTravel - 2, "-12", stone[1], false);

    for (int i = 0; i < int(hots_.size()); ++i) {
        const Hot& h = hots_[std::size_t(i)];
        const bool hot = isActive(i);
        if (h.kind == Hot::Knob) {
            const int cx = h.r.getCentreX(), cy = h.r.getY() + 14;
            knob(cx, cy, h.param, hot, h.colour);
            const juce::String label = h.param == bass::OutLevel ? juce::String() : juce::String(h.label);
            text(cx - textWidth(label, false) / 2 + 1, cy + 14, label, hot ? stone[6] : stone[4], false);
            if (h.param != bass::OutLevel) {                               // its value, underneath
                juce::String val = param(h.param)->getCurrentValueAsText().toUpperCase();
                if (h.param == bass::Mix) val = juce::String(100 - juce::roundToInt(value(h.param) * 100.f)) + ":" + juce::String(juce::roundToInt(value(h.param) * 100.f));
                text(cx - textWidth(val, false) / 2 + 1, cy + 22, val, hot ? GOLD : stone[2], false);
            }
        } else if (h.kind == Hot::Slider) {
            const int cx = h.r.getCentreX(), top = kRow2 + kSliderTop;
            fill(cx - 1, top, 2, kSliderTravel + 1, INK);
            fill(cx, top, 1, kSliderTravel + 1, RULE);
            const int y = top + juce::roundToInt((1.f - value(h.param)) * float(kSliderTravel));
            if (geqOn) for (int yy = std::min(y, zeroY); yy <= std::max(y, zeroY); ++yy) put(cx, yy, VIOLET);
            fill(cx - 4, y - 2, 9, 5, INK);
            fill(cx - 3, y - 1, 7, 3, hot ? stone[4] : geqOn ? stone[2] : stone[0]);
            fill(cx - 3, y, 7, 1, hot ? GOLD : geqOn ? stone[6] : stone[2]);
            text(cx - textWidth(h.label, false) / 2 + 1, top + kSliderTravel + 5 + ((h.param - bass::Geq0) % 2) * 7, h.label, hot ? stone[6] : stone[2], false);      // (staggered, so they do not run together)
        } else if (h.kind == Hot::Toggle) {
            const bool on = value(h.param) > 0.5f;
            if (h.param == bass::CabOn) key(h.r, on ? "CAB ON" : "CAB OFF", on, hot, GOLD);
            else if (h.param == bass::LimitOn) {
                key(h.r, "", on, hot, GOLD);
                const std::uint32_t c = levelColour(outPeak_);
                fill(h.r.getX() + 2, h.r.getY() + 2, 6, 6, INK);
                fill(h.r.getX() + 3, h.r.getY() + 3, 4, 4, on ? c : EDGE);
                text(h.r.getX() + 11, h.r.getY() + 3, "LIMIT", hot ? stone[6] : on ? stone[5] : stone[2], false);
            } else key(h.r, on ? "ON" : "OFF", on, hot, h.colour);
        } else if (h.kind == Hot::Cycle) {
            const int now = juce::roundToInt(raw(h.param));
            key(h.r, h.param == bass::SpkSize ? juce::String(bass::kSizes[now]) + " INCH" : juce::String(bass::kCountNames[now]), true, hot, GOLD);
        }
    }
    drawSpeaker(kSpkX + 4, kRow2 + 14);
    text(kSpkX + 40, kRow2 + 56, "LEVEL", stone[4], false);
    text(kSpkX + 40, kRow2 + 70, "", stone[2], false);
    // input and output lamps, on the level knob's row
    { const juce::String v = param(bass::OutLevel)->getCurrentValueAsText().toUpperCase(); text(kSpkX + 92 - textWidth(v, false), kRow2 + 56, v, stone[2], false); }
    fill(kInX + 38, kRow1 + 4, 6, 6, INK);                                // the input's level lamp (red: too hot)
    fill(kInX + 39, kRow1 + 5, 4, 4, inPeak_ > 0.98f ? poppy[1] : levelColour(inPeak_));
}

// the three curves, drawn smooth at the screen's own resolution over the pixel-art grid
void BasaltEditor::drawCurves(juce::Graphics& g) {
    const float sx = float(getWidth()) / float(kWidth), sy = float(getHeight()) / float(kHeight);
    const juce::Rectangle<float> plot(float(kPlotX) * sx, float(kPlotY) * sy, float(kPlotW) * sx, float(kPlotH) * sy);
    juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(plot.toNearestInt().expanded(0, 1));
    g.excludeClipRegion(juce::Rectangle<float>(float(kTunerX) * sx, float(kTunerY) * sy, float(kTunerW) * sx, float(kTunerH) * sy).toNearestInt());
    auto path = [&](const std::array<float, kColumns>& db, float offset) {
        juce::Path p;
        for (int k = 0; k < kColumns; ++k) {
            const float x = plot.getX() + plot.getWidth() * float(k) / float(kColumns - 1);
            const float y = plot.getY() + plot.getHeight() * yOfDb(db[std::size_t(k)] + offset);
            if (k == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        return p.createPathWithRoundedCorners(4.f * sx);
    };
    auto argb = [](std::uint32_t c) { return juce::Colour(c); };
    const float thin = juce::jmax(1.f, 0.55f * sx);

    juce::Path out = path(outDb_, 0.f);
    juce::Path under = out;
    under.lineTo(plot.getRight(), plot.getBottom());
    under.lineTo(plot.getX(), plot.getBottom());
    under.closeSubPath();
    g.setGradientFill(juce::ColourGradient(argb(GOLD).withAlpha(0.22f), 0.f, plot.getY(), argb(GOLD).withAlpha(0.02f), 0.f, plot.getBottom(), false));
    g.fillPath(under);
    g.setColour(argb(ORANGE).withAlpha(0.95f));
    g.strokePath(path(inDb_, 0.f), juce::PathStrokeType(thin, juce::PathStrokeType::curved));
    {
        juce::ColourGradient tint(argb(WHITE_WARM).withAlpha(0.85f), plot.getX(), 0.f, argb(WHITE_COOL).withAlpha(0.85f), plot.getRight(), 0.f, false);
        tint.addColour(0.5, argb(WHITE).withAlpha(0.85f));
        g.setGradientFill(tint);
    }
    g.strokePath(path(curveDb_, kCurveZero), juce::PathStrokeType(thin, juce::PathStrokeType::curved));
    g.setColour(argb(GOLD));
    g.strokePath(out, juce::PathStrokeType(thin * 1.3f, juce::PathStrokeType::curved));
    if (noteDb_ > -100.f) {                                                // a tick on the note being played
        const float x = plot.getX() + plot.getWidth() * xOfHz(noteHz_), y = plot.getY() + plot.getHeight() * yOfDb(noteDb_);
        g.setColour(argb(stone[6]));
        g.fillEllipse(x - 1.6f * thin, y - 1.6f * thin, 3.2f * thin, 3.2f * thin);
    }
}

void BasaltEditor::paint(juce::Graphics& g) {
    {
        juce::Image::BitmapData bits(canvas_, juce::Image::BitmapData::readWrite);
        pixels_ = bits.data;
        stride_ = bits.lineStride;
        drawTop();
        drawGraph();
        drawMeter();
        drawRows();
        pixels_ = nullptr;
    }
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(canvas_, 0, 0, getWidth(), getHeight(), 0, 0, kWidth, kHeight);
    drawCurves(g);
}
