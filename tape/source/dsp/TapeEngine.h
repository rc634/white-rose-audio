// White Rose Tape: a tape echo / looper. Plain C++17, no JUCE.
//
// Each tape is a loop of tape running past a record head and, a little further
// on, a play head. The time between the two heads is the echo; turning TIME is
// turning the motor's speed, so the echoes already on the tape bend in pitch as
// it speeds up or slows down - the delay time glides rather than jumps.
//
//   in ──┬──────────────────────────────────────────────────── DRY ──┐
//        └─► (+) ─► squash ─► saturate ─► tape ─► low/high cut, duck ┴─ WET ─► out
//             ▲                  ...the play head │
//             ├──── FEEDBACK ────────────────────┤
//             └──── the other tape's CROSSTALK    (stereo)
//
// What goes onto the tape is the input plus what is coming off it (FEEDBACK)
// - and, in stereo, a share of the other tape (that tape's CROSSTALK). On its way
// onto the tape it is gently compressed and softly saturated (and the tape's
// own losses take a little top and bottom off each pass), so repeats darken and
// thicken, and even FEEDBACK past 100% does not run away - it saturates into
// a held, singing loop. AGE wobbles the motor: a slow wow, a quick flutter
// and a wandering drift, more the more it is turned.
//
// Cheap: per sample and per tape one interpolated read, one write, a few
// one-pole filters and a tanh. No allocation after prepare().
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace tape {

enum Param : int {
    WetA, DryA, TimeA, FeedbackA, AgeA, CrossA, DuckA, LowCutA, HighCutA,
    WetB, DryB, TimeB, FeedbackB, AgeB, CrossB, DuckB, LowCutB, HighCutB,
    Link,
    NumParams
};
inline constexpr int kPerTape = 9;           // WetA..HighCutA, then the same for B

struct ParamInfo {
    const char* id;
    const char* name;
    float min, max, def;
    float centre;                            // the value at noon (skewed knobs); 0 = linear
    const char* unit;                        // pct, ms, hz, toggle
};

inline constexpr std::array<ParamInfo, NumParams> kParams{{
    {"wet_a",   "Wet A",       0.f,    1.f,   .5f,   0.f,  "pct"},
    {"dry_a",   "Dry A",       0.f,    1.f,   1.f,   0.f,  "pct"},
    {"time_a",  "Time A",     20.f, 2000.f, 420.f, 350.f,  "ms"},
    {"fb_a",    "Feedback A",  0.f,   1.1f,  .45f,   0.f,  "pct"},
    {"age_a",   "Age A",       0.f,    1.f,  .25f,   0.f,  "pct"},
    {"cross_a", "Crosstalk A", 0.f,    1.f,   0.f,   0.f,  "pct"},
    {"duck_a",  "Duck A",      0.f,    1.f,   0.f,   0.f,  "pct"},
    {"locut_a", "Low Cut A",  20.f, 2000.f,  20.f, 200.f,  "hz"},
    {"hicut_a", "High Cut A", 800.f, 20000.f, 20000.f, 4000.f, "hz"},
    {"wet_b",   "Wet B",       0.f,    1.f,   .5f,   0.f,  "pct"},
    {"dry_b",   "Dry B",       0.f,    1.f,   1.f,   0.f,  "pct"},
    {"time_b",  "Time B",     20.f, 2000.f, 315.f, 350.f,  "ms"},
    {"fb_b",    "Feedback B",  0.f,   1.1f,  .45f,   0.f,  "pct"},
    {"age_b",   "Age B",       0.f,    1.f,  .25f,   0.f,  "pct"},
    {"cross_b", "Crosstalk B", 0.f,    1.f,   0.f,   0.f,  "pct"},
    {"duck_b",  "Duck B",      0.f,    1.f,   0.f,   0.f,  "pct"},
    {"locut_b", "Low Cut B",  20.f, 2000.f,  20.f, 200.f,  "hz"},
    {"hicut_b", "High Cut B", 800.f, 20000.f, 20000.f, 4000.f, "hz"},
    {"link",    "Link A=B",    0.f,    1.f,   0.f,   0.f,  "toggle"},
}};

inline constexpr float kMaxSeconds = 2.0f;   // the longest TIME
inline constexpr float kPi = 3.14159265358979f;

// --------------------------------------------------------------------- pieces

struct OnePole {                             // a one-pole low pass; high = x - low
    float a = 1.f, z = 0.f;
    void set(float hz, float rate) { a = 1.f - std::exp(-2.f * kPi * std::min(hz, rate * 0.45f) / rate); }
    float low(float x) { z += (x - z) * a; return z; }
    float high(float x) { return x - low(x); }
};

struct Rng {                                 // xorshift, for the drift
    std::uint32_t s = 0x9e3779b9u;
    float next() {                           // -1..1
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return float(s & 0xffffff) / float(0x7fffff) - 1.f;
    }
};

// One loop of tape: its heads, its motor, what it does to what goes on it.
class Tape {
public:
    void prepare(float rate, std::uint32_t seed) {
        rate_ = rate;
        std::size_t size = 1;
        while (size < std::size_t(rate * (kMaxSeconds + 0.1f)) + 8) size <<= 1;
        buf_.assign(size, 0.f);
        mask_ = size - 1;
        write_ = 0;
        rng_.s = seed | 1u;
        // the tape's losses on each pass: the top above ~6.5 kHz, the bottom below ~70 Hz;
        // a soft 3 kHz "head bump" shelf would be next if it needed more character
        lossLo_.set(6500.f, rate);
        lossLo2_.set(9000.f, rate);
        lossHi_.set(70.f, rate);
        driftLp_.set(0.35f, rate);
        attack_ = 1.f - std::exp(-1.f / (0.005f * rate));
        release_ = 1.f - std::exp(-1.f / (0.18f * rate));
        reset();
    }
    void reset() {
        std::fill(buf_.begin(), buf_.end(), 0.f);
        lossLo_.z = lossLo2_.z = lossHi_.z = 0.f;
        driftLp_.z = 0.f;
        env_ = 0.f;
        out_ = 0.f;
        delay_ = -1.f;
        wow_ = flutter_ = 0.f;
        level_ = 0.f;
    }

    // per block: the knobs
    void set(float timeMs, float feedback, float age) {
        target_ = std::clamp(timeMs, 20.f, kMaxSeconds * 1000.f) * 0.001f * rate_;
        if (delay_ < 0.f) delay_ = target_;            // the first block: start at speed
        feedback_ = feedback;
        age_ = std::clamp(age, 0.f, 1.f);
    }

    // what is under the play head now (call before write)
    float read() {
        // the motor: TIME glides (about a quarter of a second to settle, so a
        // turn of the knob bends the echoes like a tape slowing or speeding up)
        delay_ += (target_ - delay_) * glide_;
        // AGE: wow (~0.6 Hz), flutter (~7 Hz) and a slow random drift
        wow_ += 0.6f / rate_;  wow_ -= std::floor(wow_);
        flutter_ += 7.1f / rate_;  flutter_ -= std::floor(flutter_);
        if (--driftCount_ <= 0) { driftCount_ = 64; driftTarget_ = rng_.next(); }
        const float drift = driftLp_.low(driftTarget_);
        const float a2 = age_ * age_;
        const float wobbleMs = a2 * (2.6f * std::sin(2.f * kPi * wow_) + 2.2f * drift)
                             + age_ * 0.09f * std::sin(2.f * kPi * flutter_);
        float d = delay_ + wobbleMs * 0.001f * rate_;
        d = std::clamp(d, 4.f, float(buf_.size()) - 8.f);
        // 4-point (Hermite) interpolation: clean even as the speed slides
        // (the write head is kept inside the loop, so this position stays exact however long it runs)
        float pos = float(write_) - d;
        if (pos < 0.f) pos += float(buf_.size());
        const float fl = std::floor(pos);
        const float f = pos - fl;
        const auto i = std::size_t(fl);
        const float xm1 = buf_[(i - 1) & mask_], x0 = buf_[i & mask_], x1 = buf_[(i + 1) & mask_], x2 = buf_[(i + 2) & mask_];
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        out_ = ((c3 * f + c2) * f + c1) * f + x0;
        return out_;
    }

    // what goes on: the input, plus `extra` (the other tape's crosstalk)
    void write(float in, float extra) {
        float x = in + out_ * feedback_ + extra;
        // the record amp: a gentle compressor (2:1 above about -14 dBFS)...
        const float a = std::abs(x);
        env_ += (a - env_) * (a > env_ ? attack_ : release_);
        constexpr float thr = 0.2f;
        const float g = env_ > thr ? std::sqrt(thr / env_) : 1.f;
        x *= g;
        // ...then the tape itself: soft saturation, a little lopsided (warmth)
        constexpr float bias = 0.08f;
        x = (std::tanh(1.4f * x + bias) - std::tanh(bias)) / 1.4f;
        // ...and its losses
        x = lossHi_.high(lossLo2_.low(lossLo_.low(x)));
        buf_[write_] = x;
        write_ = (write_ + 1) & mask_;
        level_ = std::max(level_ * 0.9995f, std::abs(x));
    }

    float out() const { return out_; }
    float level() const { return level_; }               // what is on the tape (for the meter)
    float speed() const { return delay_ > 0.f ? 1.f / delay_ : 0.f; }   // the motor's speed, for the reels

private:
    std::vector<float> buf_;
    std::size_t mask_ = 0, write_ = 0;
    float rate_ = 48000.f, target_ = 0.f, delay_ = -1.f, glide_ = 0.f;
    float feedback_ = 0.f, age_ = 0.f, out_ = 0.f, env_ = 0.f, attack_ = 0.f, release_ = 0.f, level_ = 0.f;
    float wow_ = 0.f, flutter_ = 0.f, driftTarget_ = 0.f;
    int driftCount_ = 0;
    OnePole lossLo_, lossLo2_, lossHi_, driftLp_;
    Rng rng_;

public:
    void setGlide(float rate) { glide_ = 1.f - std::exp(-1.f / (0.09f * rate)); }
};

// What happens to what comes off a tape on its way to the output (not what
// goes back onto it): LOW CUT and HIGH CUT (12 dB/octave each), and the DUCK -
// the echoes step back while you play and swell up in the gaps. It listens to
// the input: from about -36 dBFS it starts pulling the echoes down, up to 24 dB
// at full DUCK; it lets go within a few tenths of a second.
class WetPath {
public:
    void prepare(float rate) {
        rate_ = rate;
        env_ = 0.f;
        gain_ = 1.f;
        for (auto& z : z_) z = 0.f;
        attack_ = 1.f - std::exp(-1.f / (0.004f * rate));
        release_ = 1.f - std::exp(-1.f / (0.12f * rate));
        glide_ = 1.f - std::exp(-1.f / (0.01f * rate));
        lowHz_ = highHz_ = -1.f;
    }
    void set(float lowHz, float highHz, float duck) {
        if (std::abs(lowHz - lowHz_) > 0.01f) { lowHz_ = lowHz; biquad(hp_, lowHz, true); }
        if (std::abs(highHz - highHz_) > 0.01f) { highHz_ = highHz; biquad(lp_, highHz, false); }
        duck_ = duck;
    }
    // the input (for the ducker) and what came off the tape
    float process(float in, float wet) {
        const float a = std::abs(in);
        env_ += (a - env_) * (a > env_ ? attack_ : release_);
        float target = 1.f;
        if (duck_ > 0.f) {
            const float db = 20.f * std::log10(std::max(env_, 1e-6f));
            const float depth = std::clamp((db + 36.f) / 20.f, 0.f, 1.f);      // from -36 dBFS, fully ducked by -16
            target = std::pow(10.f, -24.f * duck_ * depth / 20.f);
        }
        gain_ += (target - gain_) * glide_;
        float y = wet;
        if (lowHz_ > 20.5f) y = run(hp_, 0, y);
        if (highHz_ < 19900.f) y = run(lp_, 2, y);
        return y * gain_;
    }
    float ducking() const { return gain_; }

private:
    struct Coefs { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    void biquad(Coefs& c, float hz, bool high) {
        const float w = 2.f * kPi * std::min(hz, rate_ * 0.45f) / rate_, cs = std::cos(w), al = std::sin(w) / (2.f * 0.7071f);
        const float a0 = 1.f + al;
        if (high) { c.b0 = (1.f + cs) / 2.f / a0; c.b1 = -(1.f + cs) / a0; c.b2 = c.b0; }
        else { c.b0 = (1.f - cs) / 2.f / a0; c.b1 = (1.f - cs) / a0; c.b2 = c.b0; }
        c.a1 = -2.f * cs / a0;
        c.a2 = (1.f - al) / a0;
    }
    float run(const Coefs& c, int k, float x) {            // transposed direct form II
        const float y = c.b0 * x + z_[k];
        z_[k] = c.b1 * x - c.a1 * y + z_[k + 1];
        z_[k + 1] = c.b2 * x - c.a2 * y;
        return y;
    }
    Coefs hp_, lp_;
    float z_[4] = {};
    float rate_ = 48000.f, env_ = 0.f, gain_ = 1.f, attack_ = 0.f, release_ = 0.f, glide_ = 0.f, duck_ = 0.f;
    float lowHz_ = -1.f, highHz_ = -1.f;
};

// Two tapes and the routing. Mono: tape A only. Stereo: A on the left, B on
// the right (a mono input feeds both), each tape's CROSSTALK sending a share of
// what comes off it onto the other.
class Engine {
public:
    Engine() { for (int i = 0; i < NumParams; ++i) p_[i] = kParams[std::size_t(i)].def; }
    void setParam(int id, float v) { if (id >= 0 && id < NumParams) p_[id] = v; }
    float param(int id) const { return p_[id]; }

    void prepare(double rate) {
        rate_ = float(rate);
        tapes_[0].prepare(rate_, 0x1234567u);
        tapes_[1].prepare(rate_, 0x89abcdeu);
        for (Tape& t : tapes_) t.setGlide(rate_);
        for (WetPath& w : wet_) w.prepare(rate_);
        for (auto& s : smooth_) s = -1.f;
        smoothK_ = 1.f - std::exp(-1.f / (0.02f * rate_));
    }
    void reset() { for (Tape& t : tapes_) t.reset(); }

    // in place; `right` null for mono. `stereoIn`: the input had two channels.
    void process(float* left, float* right, int n) {
        const bool stereo = right != nullptr;
        for (int k = 0; k < (stereo ? 2 : 1); ++k) {
            const int b = k * kPerTape;
            tapes_[std::size_t(k)].set(p_[b + TimeA], p_[b + FeedbackA], p_[b + AgeA]);
            wet_[std::size_t(k)].set(p_[b + LowCutA], p_[b + HighCutA], p_[b + DuckA]);
        }
        float target[4] = {p_[WetA], p_[DryA], p_[WetB], p_[DryB]};
        for (int k = 0; k < 4; ++k) if (smooth_[k] < 0.f) smooth_[k] = target[k];
        const float crossA = stereo ? p_[CrossA] : 0.f, crossB = stereo ? p_[CrossB] : 0.f;
        for (int i = 0; i < n; ++i) {
            for (int k = 0; k < 4; ++k) smooth_[k] += (target[k] - smooth_[k]) * smoothK_;
            if (!stereo) {
                const float x = left[i];
                const float y = tapes_[0].read();
                tapes_[0].write(x, 0.f);
                left[i] = safety(x * smooth_[1] + wet_[0].process(x, y) * smooth_[0]);
                continue;
            }
            const float xl = left[i], xr = right[i];
            const float ya = tapes_[0].read(), yb = tapes_[1].read();
            tapes_[0].write(xl, yb * crossB);
            tapes_[1].write(xr, ya * crossA);
            left[i] = safety(xl * smooth_[1] + wet_[0].process(xl, ya) * smooth_[0]);
            right[i] = safety(xr * smooth_[3] + wet_[1].process(xr, yb) * smooth_[2]);
        }
    }

    const Tape& tape(int k) const { return tapes_[std::size_t(k)]; }

    // the output's safety: untouched below 0.8 (-2 dBFS), then a tanh knee that
    // never reaches full scale - dry and echoes together can never clip
    static float safety(float x) {
        const float a = std::abs(x);
        if (a <= 0.8f) return x;
        return std::copysign(0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f), x);
    }
    float ducking(int k) const { return wet_[std::size_t(k)].ducking(); }     // 1: not ducked

private:
    float p_[NumParams];
    float rate_ = 48000.f, smoothK_ = 0.01f;
    float smooth_[4] = {-1.f, -1.f, -1.f, -1.f};
    std::array<Tape, 2> tapes_;
    std::array<WetPath, 2> wet_;
};

}  // namespace tape
