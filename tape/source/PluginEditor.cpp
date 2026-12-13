#include "PluginEditor.h"

#include "ui/PixelData.h"

using namespace tokki::ui;

namespace {

const std::uint32_t INK = night[0];
const std::uint32_t GOLD = accent[4], CYAN = accent[2], PINK = accent[1], VIOLET = accent[0], LIME = accent[3];

// where things sit (art pixels)
constexpr int kLcdX = 140, kLcdY = 4, kLcdW = 164, kLcdH = 15;
const juce::Rectangle<int> kLinkKey{311, 6, 31, 11}, kSizeKey{347, 6, 17, 11};
constexpr int kDeckX[2] = {18, 205}, kDeckY = 27, kDeckW = 177, kDeckH = 80;
constexpr int kRow1 = 136, kRow2 = 180, kRow3 = 224;
constexpr int kLipY = 258;

// a deck's knobs: which (A's id; B's is + kPerTape), where (from the deck's left), big, label
struct KnobAt { int param, dx, y; bool big; const char* label; };
const KnobAt kKnobs[] = {
    {tape::TimeA, 32, kRow1, true, "TIME"}, {tape::FeedbackA, 89, kRow1, false, "FEEDBACK"}, {tape::AgeA, 146, kRow1, false, "AGE"},
    {tape::WetA, 32, kRow2, false, "WET"},  {tape::DryA, 89, kRow2, false, "DRY"},           {tape::CrossA, 146, kRow2, false, "XTALK"},
    {tape::DuckA, 32, kRow3, false, "DUCK"}, {tape::LowCutA, 89, kRow3, false, "LOW CUT"},    {tape::HighCutA, 146, kRow3, false, "HIGH CUT"},
};

const Glyph* findGlyph(const Glyph* font, std::size_t count, juce::juce_wchar ch) {
    for (std::size_t i = 0; i < count; ++i)
        if (font[i].ch == ch) return &font[i];
    return nullptr;
}

std::uint32_t hash(std::uint32_t a, std::uint32_t b) {
    std::uint32_t h = a * 0x9e3779b1u ^ (b + 0x7f4a7c15u) * 0x85ebca6bu;
    h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h;
}

int tapeOf(int param) { return param >= tape::WetB && param <= tape::CrossB ? 1 : 0; }

}  // namespace

// ============================================================================ setup

WhiteRoseTapeEditor::WhiteRoseTapeEditor(WhiteRoseTapeProcessor& p)
    : AudioProcessorEditor(p), proc_(p),
      canvas_(juce::Image::ARGB, kWidth, kHeight, true, juce::SoftwareImageType()) {
    wasStereo_ = proc_.isStereo();
    layout();
    const auto fit = scales();
    int scale = fit.front();
    for (int sc : fit) if (sc <= proc_.uiScale()) scale = sc;
    setSize(kWidth * scale, kHeight * scale);
    setOpaque(true);
    last_ = juce::Time::getMillisecondCounterHiRes() * 0.001;
    startTimerHz(30);
}

WhiteRoseTapeEditor::~WhiteRoseTapeEditor() {
    stopTimer();
    if (dragParam_ >= 0) param(dragParam_)->endChangeGesture();
}

juce::RangedAudioParameter* WhiteRoseTapeEditor::param(int id) const {
    return proc_.params.getParameter(tape::kParams[std::size_t(id)].id);
}

std::vector<int> WhiteRoseTapeEditor::scales() const {
    int w = 1920, h = 1080;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
        w = d->userBounds.getWidth();
        h = d->userBounds.getHeight();
    }
    std::vector<int> out;
    for (int sc : {2, 3, 4})
        if (kWidth * sc <= w - 40 && kHeight * sc <= h - 80) out.push_back(sc);
    if (out.empty()) out.push_back(2);
    return out;
}

void WhiteRoseTapeEditor::layout() {
    hots_.clear();
    hover_ = -1;
    hots_.push_back({Hot::Size, kSizeKey, 0});
    if (proc_.isStereo()) hots_.push_back({Hot::Link, kLinkKey, tape::Link});
    for (int t = 0; t < 2; ++t) {
        if (!deckLive(t)) continue;                          // mono: the second deck is covered
        for (const KnobAt& k : kKnobs) {
            if (k.param == tape::CrossA && !proc_.isStereo()) continue;
            const int r = k.big ? 14 : 12, cx = kDeckX[t] + k.dx;
            hots_.push_back({Hot::Knob, {cx - r, k.y - r, 2 * r + 1, 2 * r + 14}, k.param + t * tape::kPerTape});
        }
    }
}

// ============================================================================ the mouse

const WhiteRoseTapeEditor::Hot* WhiteRoseTapeEditor::hotAt(juce::Point<int> screen) const {
    const juce::Point<int> p{screen.x * kWidth / juce::jmax(1, getWidth()), screen.y * kHeight / juce::jmax(1, getHeight())};
    for (const Hot& h : hots_)
        if (h.r.contains(p)) return &h;
    return nullptr;
}

void WhiteRoseTapeEditor::setLinked(int id, float v) {
    param(id)->setValueNotifyingHost(v);
    const bool linked = proc_.isStereo() && param(tape::Link)->getValue() > 0.5f;
    if (linked && id != tape::Link) {
        auto* twin = param(tapeOf(id) == 0 ? id + tape::kPerTape : id - tape::kPerTape);
        twin->setValueNotifyingHost(v);
    }
}

void WhiteRoseTapeEditor::mouseMove(const juce::MouseEvent& e) {
    const Hot* h = hotAt(e.getPosition());
    hover_ = h ? int(h - hots_.data()) : -1;
}

void WhiteRoseTapeEditor::mouseExit(const juce::MouseEvent&) { if (dragParam_ < 0) hover_ = -1; }

void WhiteRoseTapeEditor::mouseDown(const juce::MouseEvent& e) {
    const Hot* h = hotAt(e.getPosition());
    if (h == nullptr) return;
    switch (h->kind) {
        case Hot::Knob: {
            dragParam_ = h->index;
            dragStart_ = param(h->index)->getValue();
            dragFrom_ = e.getPosition();
            param(h->index)->beginChangeGesture();
            break;
        }
        case Hot::Link: {
            auto* p = param(tape::Link);
            const bool on = p->getValue() < 0.5f;
            p->beginChangeGesture();
            p->setValueNotifyingHost(on ? 1.f : 0.f);
            p->endChangeGesture();
            if (on)                                          // linking: B takes A's settings
                for (int i = tape::WetA; i <= tape::HighCutA; ++i) {
                    auto* b = param(i + tape::kPerTape);
                    b->beginChangeGesture();
                    b->setValueNotifyingHost(param(i)->getValue());
                    b->endChangeGesture();
                }
            break;
        }
        case Hot::Size: {
            const auto fit = scales();
            const int now = getWidth() / kWidth;
            int next = fit.front();
            for (int sc : fit) if (sc > now) { next = sc; break; }
            proc_.setUiScale(next);
            setSize(kWidth * next, kHeight * next);
            break;
        }
    }
}

void WhiteRoseTapeEditor::mouseDrag(const juce::MouseEvent& e) {
    if (dragParam_ < 0) return;
    const float scale = float(getWidth()) / float(kWidth);
    const float moved = float((dragFrom_.y - e.y) + (e.x - dragFrom_.x)) / (90.f * scale);
    const float fine = e.mods.isShiftDown() ? 0.2f : 1.f;
    setLinked(dragParam_, juce::jlimit(0.f, 1.f, dragStart_ + moved * fine));
}

void WhiteRoseTapeEditor::mouseUp(const juce::MouseEvent& e) {
    if (dragParam_ >= 0) {
        param(dragParam_)->endChangeGesture();
        dragParam_ = -1;
    }
    mouseMove(e);
}

void WhiteRoseTapeEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    const Hot* h = hotAt(e.getPosition());
    if (h == nullptr || h->kind != Hot::Knob) return;
    auto* p = param(h->index);
    p->beginChangeGesture();
    setLinked(h->index, p->getDefaultValue());
    p->endChangeGesture();
}

void WhiteRoseTapeEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const Hot* h = hotAt(e.getPosition());
    if (h == nullptr || h->kind != Hot::Knob || dragParam_ >= 0) return;
    auto* p = param(h->index);
    const float step = (w.deltaY + (w.isReversed ? -w.deltaX : w.deltaX)) * 0.12f;
    p->beginChangeGesture();
    setLinked(h->index, juce::jlimit(0.f, 1.f, p->getValue() + step));
    p->endChangeGesture();
}

// ============================================================================ animation

void WhiteRoseTapeEditor::timerCallback() {
    now_ = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = float(juce::jlimit(0.0, 0.2, now_ - last_));
    last_ = now_;
    if (proc_.isStereo() != wasStereo_) {                    // the track changed between mono and stereo
        wasStereo_ = proc_.isStereo();
        layout();
    }
    for (int t = 0; t < 2; ++t) {
        // the reels turn with the tape's speed (a short TIME: fast), wobbling with AGE
        const float speed = proc_.tapeSpeed(t);
        const float age = param(tape::AgeA + t * tape::kPerTape)->convertFrom0to1(param(tape::AgeA + t * tape::kPerTape)->getValue());
        float rps = std::min(0.35f * std::pow(std::max(speed, 0.f), 0.7f), 1.2f);
        rps *= 1.f + 0.25f * age * std::sin(float(now_) * 3.7f + float(t));
        if (!deckLive(t)) rps = 0.f;
        angle_[std::size_t(t)] += rps * dt * 6.2831853f;
        level_[std::size_t(t)] = std::max(proc_.takeLevel(t), level_[std::size_t(t)] * 0.85f);
    }
    repaint();
}

juce::String WhiteRoseTapeEditor::readout() const {
    const int h = dragParam_ >= 0 ? -2 : hover_;
    int id = dragParam_;
    if (h >= 0) {
        const Hot& hot = hots_[std::size_t(h)];
        if (hot.kind == Hot::Size) return "SIZE " + juce::String(getWidth() / kWidth) + "X";
        if (hot.kind == Hot::Link) return param(tape::Link)->getValue() > 0.5f ? "LINK ON: A = B" : "LINK OFF";
        id = hot.index;
    }
    if (id >= 0) {
        juce::String name = tape::kParams[std::size_t(id)].name;
        if (!proc_.isStereo()) name = name.upToLastOccurrenceOf(" ", false, false);
        if (id == tape::CrossA || id == tape::CrossB) name = name.replace("Crosstalk", "Xtalk");
        return name.toUpperCase() + " " + param(id)->getCurrentValueAsText().toUpperCase();
    }
    if (!proc_.isStereo()) return "MONO  " + param(tape::TimeA)->getCurrentValueAsText().toUpperCase();
    return "A " + param(tape::TimeA)->getCurrentValueAsText().toUpperCase() + "  B " + param(tape::TimeB)->getCurrentValueAsText().toUpperCase();
}

// ============================================================================ drawing: pixels

void WhiteRoseTapeEditor::put(int x, int y, std::uint32_t c) {
    if (x >= 0 && y >= 0 && x < kWidth && y < kHeight)
        *reinterpret_cast<std::uint32_t*>(pixels_ + y * stride_ + x * 4) = c;
}

std::uint32_t WhiteRoseTapeEditor::get(int x, int y) const {
    if (x < 0 || y < 0 || x >= kWidth || y >= kHeight) return 0;
    return *reinterpret_cast<const std::uint32_t*>(pixels_ + y * stride_ + x * 4);
}

void WhiteRoseTapeEditor::fill(int x, int y, int w, int h, std::uint32_t c) {
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) put(i, j, c);
}

void WhiteRoseTapeEditor::frame(int x, int y, int w, int h, std::uint32_t c) {
    fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c);
    fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c);
}

int WhiteRoseTapeEditor::textWidth(const juce::String& s, bool big) {
    int w = 0;
    for (auto ch : s.toUpperCase()) {
        const Glyph* g = big ? findGlyph(kBigFont, std::size(kBigFont), ch) : findGlyph(kTinyFont, std::size(kTinyFont), ch);
        w += g ? g->width + 1 : (big ? 4 : 3);
    }
    return std::max(0, w - 1);
}

int WhiteRoseTapeEditor::text(int x, int y, const juce::String& s, std::uint32_t c, bool big) {
    for (auto ch : s.toUpperCase()) {
        const Glyph* g = big ? findGlyph(kBigFont, std::size(kBigFont), ch) : findGlyph(kTinyFont, std::size(kTinyFont), ch);
        if (g == nullptr) { x += big ? 4 : 3; continue; }
        const int rows = big ? 7 : 5;
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < g->width; ++k)
                if (g->rows[r] & (1 << (g->width - 1 - k))) put(x + k, y + r, c);
        x += g->width + 1;
    }
    return x;
}

// ============================================================================ drawing: parts

void WhiteRoseTapeEditor::knob(int cx, int cy, int id, bool big, bool live) {
    const float v = param(id)->getValue();
    const bool active = dragParam_ == id ||
                        (hover_ >= 0 && hots_[std::size_t(hover_)].kind == Hot::Knob && hots_[std::size_t(hover_)].index == id);
    const float ringR = big ? 12.f : 9.5f, body = big ? 8.5f : 6.5f;
    // the LED ring, 7 o'clock to 5
    const int dots = big ? 21 : 15;
    for (int i = 0; i < dots; ++i) {
        const float f = float(i) / float(dots - 1);
        const float a = juce::degreesToRadians(-135.f + 270.f * f);
        const int x = cx + juce::roundToInt(ringR * std::sin(a)), y = cy - juce::roundToInt(ringR * std::cos(a));
        std::uint32_t c = dusk[0];
        if (live && v > 0.001f && f <= v + 1e-4f) c = big ? GOLD : CYAN;
        if (live && id >= 0 && (id == tape::FeedbackA || id == tape::FeedbackB) && f > 1.f / 1.1f && f <= v + 1e-4f) c = PINK;   // past 100%
        put(x, y, c);
    }
    // a cream chicken-head-ish knob: lit from the top left, ink round it
    for (int dy = -int(body) - 1; dy <= int(body) + 1; ++dy)
        for (int dx = -int(body) - 1; dx <= int(body) + 1; ++dx) {
            const float d = std::sqrt(float(dx * dx + dy * dy));
            if (d <= body) {
                const float light = -(float(dx) * 0.6f + float(dy) * 0.8f) / body;
                const std::uint32_t c = !live ? (light > 0.f ? dusk[2] : dusk[1])
                                              : light > 0.45f ? stone[6] : light > 0.f ? stone[5] : light > -0.45f ? stone[4] : stone[3];
                put(cx + dx, cy + dy, d > body - 1.2f ? (light > 0.2f ? stone[5] : stone[2]) : c);
            } else if (d <= body + 1.f) {
                put(cx + dx, cy + dy, INK);
            }
        }
    const float a = juce::degreesToRadians(-135.f + 270.f * v);
    for (float r = 1.5f; r <= body - 0.5f; r += 0.5f)
        put(cx + juce::roundToInt(r * std::sin(a)), cy - juce::roundToInt(r * std::cos(a)), active ? PINK : INK);
}

// A reel seen face on: a silver flange with three windows onto the tape wound
// on the hub (`pack` 0..1: how full), turned by `angle`.
void WhiteRoseTapeEditor::reel(int cx, int cy, float angle, float pack, int t, bool live) {
    constexpr float R = 24.f;
    const float hub = 5.f, packR = hub + 2.f + pack * (R - hub - 4.f);
    const float age = param(tape::AgeA + t * tape::kPerTape)->getValue();
    const std::uint32_t tapeCol[2] = {age > 0.6f ? soil[1] : earth[2], age > 0.6f ? soil[0] : earth[1]};
    for (int dy = -int(R) - 1; dy <= int(R) + 1; ++dy)
        for (int dx = -int(R) - 1; dx <= int(R) + 1; ++dx) {
            const float d = std::sqrt(float(dx * dx + dy * dy));
            if (d > R + 1.f) continue;
            if (d > R) { put(cx + dx, cy + dy, INK); continue; }
            const float th = std::atan2(float(dy), float(dx)) - angle;
            float w = std::fmod(th, 2.0943951f);                     // three windows
            if (w < 0.f) w += 2.0943951f;
            const bool window = d > hub + 2.f && d < R - 3.f && std::abs(w - 1.047f) < 0.62f - 0.6f / d;
            std::uint32_t c;
            if (d < 2.f) c = INK;                                         // the spindle
            else if (d < hub) c = live ? stone[5] : stone[3];             // the hub
            else if (window) {
                if (d < packR) {                                          // the tape pack, wound in rings
                    c = (int(d) % 3 == 0) ? tapeCol[1] : tapeCol[0];
                    if (age > 0.3f && hash(std::uint32_t(dx + 64), std::uint32_t(dy + 64)) % 97 < std::uint32_t(age * 12.f)) c = olive[2];   // old tape: spots
                } else {
                    c = night[1];
                }
            } else {                                                      // the flange, lit from the top left
                const float light = -(float(dx) * 0.6f + float(dy) * 0.8f) / R;
                c = !live ? dusk[2] : light > 0.4f ? stone[5] : light > -0.1f ? stone[4] : light > -0.5f ? stone[3] : stone[2];
                if (std::abs(d - (R - 1.5f)) < 0.5f) c = live ? stone[6] : dusk[3];      // the lip
            }
            put(cx + dx, cy + dy, c);
        }
}

void WhiteRoseTapeEditor::drawCase() {
    fill(0, 0, kWidth, kHeight, INK);
    for (int side = 0; side < 2; ++side) {                              // wooden cheeks
        const int x0 = side == 0 ? 0 : kWidth - 9;
        for (int x = x0; x < x0 + 9; ++x)
            for (int y = 0; y < kHeight; ++y) {
                const std::uint32_t h = hash(std::uint32_t(x), std::uint32_t(y / 7 + x * 3));
                std::uint32_t c = (h % 5 == 0) ? earth[1] : (h % 7 == 0) ? earth[3] : earth[2];
                if (x == x0 + 1) c = side == 0 ? earth[4] : earth[3];
                if (x == x0 + 7) c = earth[1];
                if (x == x0 || x == x0 + 8) c = INK;
                put(x, y, c);
            }
    }
    // the face: brushed teal metal
    for (int y = 1; y < kLipY - 1; ++y)
        for (int x = 10; x < kWidth - 10; ++x)
            put(x, y, (hash(std::uint32_t(y), std::uint32_t(x / 23)) % 29 == 0) ? dusk[2] : dusk[1]);
    fill(10, 1, kWidth - 20, 1, dusk[3]);
    fill(10, 1, 1, kLipY - 2, dusk[2]);
    fill(10, kLipY - 1, kWidth - 20, 1, dusk[0]);
    // the lip, with the maker's printing
    fill(10, kLipY, kWidth - 20, 1, INK);
    fill(10, kLipY + 1, kWidth - 20, kHeight - kLipY - 2, dusk[0]);
    fill(10, kLipY + 1, kWidth - 20, 1, dusk[1]);
    text(16, kLipY + 3, "MODEL TL-2", dusk[3], false);
    const juce::String note = proc_.isStereo() ? "STEREO: TWO TAPES  A LEFT  B RIGHT" : "MONO: ONE TAPE";
    text(kWidth - 15 - textWidth(note, false), kLipY + 3, note, dusk[3], false);
    for (auto [x, y] : {std::pair{13, 4}, {kWidth - 17, 4}, {13, kLipY - 6}, {kWidth - 17, kLipY - 6}}) {
        fill(x, y, 3, 3, stone[3]);
        put(x, y, stone[5]);
        put(x + 1, y + 1, stone[1]);
        put(x + 2, y + 2, stone[1]);
        frame(x - 1, y - 1, 5, 5, dusk[0]);
    }
    fill(16, 22, kWidth - 32, 1, dusk[0]);
    fill(16, 23, kWidth - 32, 1, dusk[3]);
}

void WhiteRoseTapeEditor::drawTop() {
    text(20, 6, "WHITE ROSE", stone[5], false);
    text(20, 12, "AUDIO", stone[5], false);
    text(63, 8, "TAPE", INK, true);
    text(62, 7, "TAPE", GOLD, true);
    // a little row of cassette-window dots, like the drum machine's grille
    for (int y = 7; y <= 15; y += 2)
        for (int x = 92; x <= 130; x += 2) put(x + (y / 2 % 2), y, dusk[0]);
    // the display
    fill(kLcdX - 1, kLcdY - 1, kLcdW + 2, kLcdH + 2, dusk[0]);
    fill(kLcdX, kLcdY, kLcdW, kLcdH, night[0]);
    fill(kLcdX - 1, kLcdY + kLcdH, kLcdW + 2, 1, dusk[3]);
    for (int y = kLcdY + 1; y < kLcdY + kLcdH; y += 2) fill(kLcdX, y, kLcdW, 1, umber[0]);
    juce::String shown = readout();
    while (shown.isNotEmpty() && textWidth(shown, true) > kLcdW - 8) shown = shown.dropLastCharacters(1);
    text(kLcdX + 4, kLcdY + 4, shown, honey[4], true);
    // LINK (stereo only)
    auto key = [&](juce::Rectangle<int> r, const juce::String& label, bool lit, bool hot, bool enabled) {
        frame(r.getX() - 1, r.getY() - 1, r.getWidth() + 2, r.getHeight() + 2, INK);
        fill(r.getX(), r.getY(), r.getWidth(), r.getHeight(), lit ? sea[2] : dusk[2]);
        fill(r.getX(), r.getY(), r.getWidth(), 1, lit ? sea[3] : dusk[3]);
        fill(r.getX(), r.getBottom() - 1, r.getWidth(), 1, dusk[0]);
        text(r.getX() + (r.getWidth() - textWidth(label, false)) / 2, r.getY() + 3, label,
             !enabled ? dusk[1] : hot ? GOLD : stone[6], false);
    };
    bool linkHot = false, sizeHot = false;
    if (hover_ >= 0) {
        linkHot = hots_[std::size_t(hover_)].kind == Hot::Link;
        sizeHot = hots_[std::size_t(hover_)].kind == Hot::Size;
    }
    const bool linked = proc_.isStereo() && param(tape::Link)->getValue() > 0.5f;
    key(kLinkKey, "LINK", linked, linkHot, proc_.isStereo());
    key(kSizeKey, juce::String(getWidth() / kWidth) + "X", false, sizeHot, true);
    fill(372, 9, 4, 4, INK);
    fill(373, 10, 2, 2, LIME);
    put(373, 10, stone[6]);
    text(370, 15, "ON", dusk[3], false);
}

void WhiteRoseTapeEditor::drawDeck(int t) {
    const int x0 = kDeckX[t], y0 = kDeckY;
    const bool live = deckLive(t);
    const int base = t * tape::kPerTape;
    // the window: dark glass in a chrome bezel
    frame(x0 - 2, y0 - 2, kDeckW + 4, kDeckH + 4, INK);
    frame(x0 - 1, y0 - 1, kDeckW + 2, kDeckH + 2, stone[3]);
    fill(x0 - 1, y0 - 1, kDeckW + 2, 1, stone[5]);
    fill(x0, y0, kDeckW, kDeckH, night[1]);
    for (int y = y0; y < y0 + kDeckH; ++y)                         // a faint glare across the glass
        for (int x = x0; x < x0 + kDeckW; ++x)
            if ((x - x0) + (y - y0) / 2 > 18 && (x - x0) + (y - y0) / 2 < 23) put(x, y, night[2]);
    // the reels, and the tape between them past the heads
    const int ly = y0 + 34, lx = x0 + 45, rx = x0 + 132;
    const float a = angle_[std::size_t(t)];
    const float age = param(tape::AgeA + base)->getValue();
    const std::uint32_t tapeCol = age > 0.6f ? soil[1] : earth[2];
    const int hx = x0 + kDeckW / 2, hy = y0 + kDeckH - 9;
    // the tape path: down from each reel to the guides, along the heads
    for (int y = ly; y <= hy; ++y) { put(lx - 24, y, tapeCol); put(rx + 24, y, tapeCol); }
    fill(lx - 24, hy, rx + 24 - (lx - 24) + 1, 1, tapeCol);
    // guide rollers
    for (int gx : {lx - 24, rx + 24}) { fill(gx - 2, hy - 2, 5, 5, stone[3]); put(gx, hy, INK); frame(gx - 3, hy - 3, 7, 7, INK); }
    // the heads: erase, record (red while it records), play (cyan while it plays back)
    const float lvl = live ? level_[std::size_t(t)] : 0.f;
    const float wet = param(tape::WetA + base)->getValue();
    struct HeadAt { int dx; std::uint32_t lit; bool on; const char* name; };
    const HeadAt heads[3] = {{-26, stone[4], false, "E"}, {-8, poppy[2], lvl > 0.01f, "R"}, {12, CYAN, lvl > 0.01f && wet > 0.01f, "P"}};
    for (const HeadAt& h : heads) {
        const int x = hx + h.dx;
        fill(x - 4, hy + 1, 9, 6, INK);
        fill(x - 3, hy + 1, 7, 5, stone[3]);
        fill(x - 3, hy + 1, 7, 1, stone[5]);
        fill(x - 1, hy + 1, 3, 2, h.on ? h.lit : stone[2]);
        text(x - 1, hy - 7, h.name, stone[2], false);
    }
    reel(lx, ly, a, 0.75f, t, live);
    reel(rx, ly, a * 1.18f, 0.45f, t, live);
    // the deck's label
    const juce::String label = !proc_.isStereo() ? juce::String("TAPE  MONO") : t == 0 ? juce::String("TAPE A  LEFT") : juce::String("TAPE B  RIGHT");
    fill(x0 + 2, y0 + 2, textWidth(label, false) + 4, 8, night[0]);
    text(x0 + 4, y0 + 3, label, live ? GOLD : dusk[2], false);
    // its level: a row of LEDs under the window
    const float db = 20.f * std::log10(std::max(lvl, 1e-5f));
    const int lit = juce::jlimit(0, 22, int((db + 42.f) / 42.f * 22.f + 0.5f));
    for (int i = 0; i < 22; ++i)
        fill(x0 + 22 + i * 6, y0 + kDeckH + 5, 4, 2, live && i < lit ? (i < 15 ? CYAN : i < 19 ? GOLD : PINK) : dusk[0]);
    text(x0 + 2, y0 + kDeckH + 4, "REC", dusk[3], false);

    if (!live) {                                                    // mono: a plate over this deck
        for (int y = y0 - 2; y < kLipY - 6; ++y)
            for (int x = x0 - 2; x < x0 + kDeckW + 2; ++x)
                if ((x + y) % 3 != 0) put(x, y, (get(x, y) == INK) ? INK : dusk[0]);
        const int pw = 104, ph = 30, px = x0 + (kDeckW - pw) / 2, py = 120;
        frame(px - 1, py - 1, pw + 2, ph + 2, INK);
        fill(px, py, pw, ph, dusk[2]);
        fill(px, py, pw, 1, dusk[3]);
        text(px + (pw - textWidth("MONO TRACK", true)) / 2, py + 5, "MONO TRACK", stone[6], true);
        text(px + (pw - textWidth("ONE TAPE - USE TAPE A", false)) / 2, py + 19, "ONE TAPE - USE TAPE A", stone[4], false);
        return;
    }
    for (const KnobAt& k : kKnobs) {
        const int id = k.param + base;
        const bool on = !(k.param == tape::CrossA && !proc_.isStereo());
        const int cx = x0 + k.dx;
        knob(cx, k.y, id, k.big, on);
        const bool hot = dragParam_ == id || (hover_ >= 0 && hots_[std::size_t(hover_)].kind == Hot::Knob && hots_[std::size_t(hover_)].index == id);
        const int ly2 = k.y + (k.big ? 15 : 13);
        text(cx - textWidth(k.label, false) / 2, ly2, k.label, hot ? GOLD : on ? stone[5] : dusk[2], false);
        juce::String v = param(id)->getCurrentValueAsText().toUpperCase().removeCharacters(" ");
        text(cx - textWidth(v, false) / 2, ly2 + 7, v, on ? CYAN : dusk[2], false);
        if (k.param == tape::DuckA && param(id)->getValue() > 0.001f) {          // a lamp: lit while it ducks
            const float d = 1.f - proc_.ducking(t);
            fill(cx + 12, k.y - 11, 4, 4, INK);
            fill(cx + 13, k.y - 10, 2, 2, d > 0.5f ? VIOLET : d > 0.15f ? bloom[2] : dusk[0]);
        }
    }
}

void WhiteRoseTapeEditor::paint(juce::Graphics& g) {
    {
        juce::Image::BitmapData bits(canvas_, juce::Image::BitmapData::readWrite);
        pixels_ = bits.data;
        stride_ = bits.lineStride;
        drawCase();
        drawTop();
        drawDeck(0);
        drawDeck(1);
        // between the decks: the crosstalk, drawn as two arrows crossing (lit when it is up)
        if (proc_.isStereo()) {
            const float xa = param(tape::CrossA)->getValue(), xb = param(tape::CrossB)->getValue();
            const int cx = (kDeckX[0] + kDeckW + kDeckX[1]) / 2;
            for (int k = 0; k < 6; ++k) {
                put(cx - 3 + k, 160 + k, xa > 0.01f ? VIOLET : dusk[2]);
                put(cx + 2 - k, 160 + k, xb > 0.01f ? VIOLET : dusk[2]);
            }
        }
        pixels_ = nullptr;
    }
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
    g.drawImage(canvas_, 0, 0, getWidth(), getHeight(), 0, 0, kWidth, kHeight);
}
