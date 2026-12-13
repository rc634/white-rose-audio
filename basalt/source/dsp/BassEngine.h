// BASALT: a valve bass amp. Mono.
//
//   in ─ INPUT (gain, comp) ─┬─ CHANNEL A (gain, bass / mid / treble) ─┐
//                            └─ CHANNEL B (the same, set differently) ─┴─ MIX ─ graphic EQ (12 bands)
//      ─ power valves (VOLUME, BOOM, PRESENCE) ─ speaker (size, how many) ─ LEVEL ─ limiter ─ out
//
// The two channels run side by side on the same input, and MIX blends them.
//   A  the clean one: one valve, then the tone stack, then a second. Warm when pushed.
//   B  the rock one (after the dirty channel of a British "rocker" amp, made kind to
//      a bass): the same at low GAIN, and just as clean - but from about 3 on the
//      knob an extra valve comes in ahead of the tone stack, fed a thick push in the
//      mids (750 Hz), and the top is rounded off (down to 6 kHz) so the grit is
//      smooth rather than fizzy. Everything below 140 Hz goes round that valve
//      untouched, so the note under the roar stays solid.
//
// The valves are the guitar amp's (a triode stage that leans its bias when
// pushed; a push-pull pair on a sagging supply), fed for bass:
//   - nothing is cut below 20 Hz on the way in, and the coupling caps sit at
//     12-15 Hz (the guitar amp's are several times higher);
//   - the more a channel's GAIN, the more its lows are held back *before* its
//     valves and given back after them: the low string stays a note rather than
//     turning to mud, and the growl comes from the mids and highs;
//   - the tone controls sit where a bass needs them (90 Hz, 500 Hz, 2.8 kHz),
//     and BOOM / PRESENCE are gentle (6 dB at most);
//   - the power stage is stiff (a lot of feedback, little sag) and has headroom:
//     clean to past noon, then it compresses and grinds.
// Everything from the channels to the power valves runs at four times the sample
// rate, so the distortion does not fold back down as aliasing.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

#include "Blocks.h"
#include "Valves.h"

namespace bass {

using dsp::Biquad;
using dsp::Compressor;
using dsp::Smooth;
using dsp::kPi;

constexpr int kBands = 12;
inline constexpr float kBandHz[kBands] = {40.f, 63.f, 100.f, 160.f, 250.f, 400.f, 630.f, 1000.f, 1600.f, 2500.f, 4000.f, 6300.f};
inline constexpr const char* kBandNames[kBands] = {"40", "63", "100", "160", "250", "400", "630", "1K", "1K6", "2K5", "4K", "6K3"};
inline constexpr int kSizes[4] = {8, 10, 12, 15};
inline constexpr int kCounts[3] = {1, 2, 4};
inline constexpr const char* kCountNames[3] = {"1X1", "1X2", "2X2"};

enum Param {
    InGain, Comp,
    AGain, ABass, AMid, ATreble,
    BGain, BBass, BMid, BTreble,
    Mix, Volume, Boom, Presence,
    Geq0, GeqOn = Geq0 + kBands,
    SpkSize, SpkCount, CabOn,
    OutLevel, LimitOn,
    NumParams
};

struct ParamInfo { const char* id; const char* name; float min, max, def; const char* unit; };

#define BASS_GEQ(n, hz) {"geq" #n, "EQ " hz, -12.f, 12.f, 0.f, "db"}
inline constexpr std::array<ParamInfo, NumParams> kParams = {{
    {"in_gain", "Input Gain", 0.f, 1.f, 0.5f, "trim"},
    {"comp", "Compressor", 0.f, 1.f, 0.3f, "ten"},
    {"a_gain", "A Gain", 0.f, 1.f, 0.35f, "ten"},
    {"a_bass", "A Bass", 0.f, 1.f, 0.55f, "eq"},
    {"a_mid", "A Mid", 0.f, 1.f, 0.5f, "eq"},
    {"a_treble", "A Treble", 0.f, 1.f, 0.45f, "eq"},
    {"b_gain", "B Gain", 0.f, 1.f, 0.7f, "ten"},
    {"b_bass", "B Bass", 0.f, 1.f, 0.4f, "eq"},
    {"b_mid", "B Mid", 0.f, 1.f, 0.6f, "eq"},
    {"b_treble", "B Treble", 0.f, 1.f, 0.55f, "eq"},
    {"mix", "Mix", 0.f, 1.f, 0.3f, "mix"},
    {"volume", "Volume", 0.f, 1.f, 0.5f, "ten"},
    {"boom", "Boom", 0.f, 1.f, 0.4f, "ten"},
    {"presence", "Presence", 0.f, 1.f, 0.4f, "ten"},
    BASS_GEQ(1, "40 Hz"), BASS_GEQ(2, "63 Hz"), BASS_GEQ(3, "100 Hz"), BASS_GEQ(4, "160 Hz"), BASS_GEQ(5, "250 Hz"), BASS_GEQ(6, "400 Hz"),
    BASS_GEQ(7, "630 Hz"), BASS_GEQ(8, "1 kHz"), BASS_GEQ(9, "1.6 kHz"), BASS_GEQ(10, "2.5 kHz"), BASS_GEQ(11, "4 kHz"), BASS_GEQ(12, "6.3 kHz"),
    {"geq_on", "Graphic EQ", 0.f, 1.f, 1.f, "toggle"},
    {"spk_size", "Speaker Size", 0.f, 3.f, 1.f, "size"},
    {"spk_count", "Speakers", 0.f, 2.f, 2.f, "count"},
    {"cab_on", "Speaker", 0.f, 1.f, 1.f, "toggle"},
    {"out_level", "Level", -24.f, 12.f, 0.f, "db"},
    {"limit_on", "Limiter", 0.f, 1.f, 1.f, "toggle"},
}};
#undef BASS_GEQ

inline float eqDb(float knob, float range) { return (knob - 0.5f) * 2.f * range; }          // noon: flat
inline float trimDb(float knob) { return -12.f + 30.f * knob; }                              // INPUT GAIN: -12 .. +18 dB (noon: +3)

// ---- 4x oversampling: two half-band stages, each a pair of all-pass chains ----
struct Halfband {
    static constexpr int kN = 6;
    static constexpr float kA[kN] = {0.036681502163648017f, 0.2746317593794541f, 0.56109896978791948f, 0.769741833862266f, 0.8922608180038789f, 0.962094548378084f};
    static constexpr float kB[kN] = {0.13654762463195771f, 0.42313861743656667f, 0.6775400499741616f, 0.839889624849638f, 0.9315419599631839f, 0.9878163707328971f};
    float ax[kN]{}, ay[kN]{}, bx[kN]{}, by[kN]{}, held = 0.f;
    void reset() { *this = Halfband(); }
    float pathA(float x) { for (int k = 0; k < kN; ++k) { const float y = kA[k] * (x - ay[k]) + ax[k]; ax[k] = x; ay[k] = y; x = y; } return x; }
    float pathB(float x) { for (int k = 0; k < kN; ++k) { const float y = kB[k] * (x - by[k]) + bx[k]; bx[k] = x; by[k] = y; x = y; } return x; }
    void up(float x, float& y0, float& y1) { y0 = pathA(x); y1 = pathB(x); }
    float down(float x0, float x1) { const float r = 0.5f * (pathA(x0) + held); held = pathB(x1); return r; }
};

// ---- every linear filter in the amp, designed from the knobs -------------------
// (one place, so the sound and the curve on the panel can never disagree)
struct Curves {
    Biquad tight[2], tone[2][3], loose[2];      // per channel: lows held back, the tone stack, lows given back
    Biquad push, smooth;                        // channel B only: its mid push, its rounded top (both grow with its GAIN)
    float rock = 0.f;                           // how far channel B's extra valve is in, 0..1
    Biquad geq[kBands];
    Biquad boom, pres;
    Biquad spk[8];
    float mix = 0.3f;
    bool cab = true;
    static constexpr double kInputHz = 20.0, kCouplingHz[3] = {15.0, 12.0, 8.0}, kMillerHz[2] = {12000.0, 14000.0};
    double fsOs = 192000.0, fs = 48000.0;

    static float tightDb(float gain) { return 12.f * smoothstep(0.3f, 1.f, gain); }      // how much low end sits out the distortion
    static float rockOf(float gain) { return smoothstep(0.3f, 0.8f, gain); }             // channel B's extra valve: out below 3, all in by 8

    void design(const std::array<float, NumParams>& p, double rate, double rateOs) {
        fs = rate;
        fsOs = rateOs;
        for (int c = 0; c < 2; ++c) {
            const int o = c == 0 ? AGain : BGain;
            const double t = double(tightDb(p[std::size_t(o)]));
            tight[c].lowShelf(fsOs, 200.0, -t, 0.6);
            loose[c].lowShelf(fsOs, 200.0, t, 0.6);
            tone[c][0].lowShelf(fsOs, 90.0, double(eqDb(p[std::size_t(o + 1)], 13.f)), 0.7);
            tone[c][1].peak(fsOs, 500.0, 0.75, double(eqDb(p[std::size_t(o + 2)], 12.f)));
            tone[c][2].highShelf(fsOs, 2800.0, double(eqDb(p[std::size_t(o + 3)], 13.f)), 0.7);
        }
        rock = rockOf(p[BGain]);
        push.peak(fsOs, 750.0, 0.7, 5.0 * double(rock));
        smooth.lowPass(fsOs, 12000.0 * std::pow(0.5, double(rock)), 0.7);
        const bool geqOn = p[GeqOn] > 0.5f;
        for (int k = 0; k < kBands; ++k) geq[k].peak(fsOs, double(kBandHz[k]), 1.9, geqOn ? double(p[std::size_t(Geq0 + k)]) : 0.0);
        boom.peak(fsOs, 65.0, 0.8, 6.0 * double(p[Boom]));
        pres.highShelf(fsOs, 2600.0, 6.0 * double(p[Presence]), 0.7);
        mix = p[Mix];
        cab = p[CabOn] > 0.5f;
        designSpeaker(int(p[SpkSize] + 0.5f), int(p[SpkCount] + 0.5f));
    }

    // A speaker cab from two facts: how big the cones are, and how many there are.
    //   bigger cone   a lower resonance and deeper lows; it breaks up, and stops, lower (a 15 is warm and
    //                 round, an 8 is tight, nasal and clear)
    //   more cones    they push together on the lows (fuller), and interfere at the top (smoother, a touch darker)
    void designSpeaker(int sizeI, int countI) {
        sizeI = std::clamp(sizeI, 0, 3);
        countI = std::clamp(countI, 0, 2);
        static constexpr double kRes[4] = {92, 68, 54, 41};            // the cone's own resonance in its box (Hz)
        static constexpr double kTop[4] = {5600, 4500, 3600, 2500};    // where the cone stops
        static constexpr double kBody[4] = {-2.5, 0.0, 1.2, 2.5};      // low mids (dB at 200 Hz)
        static constexpr double kVoiceHz[4] = {1250, 2300, 1700, 800}; // each size's character in the mids...
        static constexpr double kVoiceDb[4] = {3.0, 2.5, 1.5, -2.5};   // ...a honk, a punch, a bark, a scoop
        static constexpr double kMany[3] = {1.0, 0.92, 0.85};
        const double res = kRes[sizeI] * kMany[countI], top = kTop[sizeI];
        spk[0].highPass(fs, res, 1.0);
        spk[1].peak(fs, res * 1.5, 1.0, 2.0);
        spk[2].lowShelf(fs, 200.0, kBody[sizeI] + 1.5 * countI, 0.6);
        spk[3].peak(fs, kVoiceHz[sizeI], 1.0, kVoiceDb[sizeI]);
        spk[4].peak(fs, top * 0.8, 2.0, 3.0);
        spk[5].lowPass(fs, top, 0.8);
        spk[6].lowPass(fs, top * 1.35, 0.6);
        spk[7].highShelf(fs, 1800.0, -1.6 * countI, 0.7);
    }

    // The amp's curve (dB at f): its tone shaping - the two channels' tone stacks (and B's mid push and
    // rounded top) mixed, the graphic EQ, BOOM and PRESENCE, the speaker. (The valves' own gain and
    // compression are not in it: with B's extra valve in, quiet mids come out louder than this.)
    double responseDb(double f) const {
        std::complex<double> ch[2];
        for (int c = 0; c < 2; ++c) {
            ch[c] = 1.0;
            for (const Biquad& b : tone[c]) ch[c] *= b.response(f, fsOs);
        }
        ch[1] *= (1.0 + double(rock) * (push.response(f, fsOs) - 1.0)) * smooth.response(f, fsOs);
        std::complex<double> h = ch[0] * double(1.f - mix) + ch[1] * double(mix);
        for (const Biquad& b : geq) h *= b.response(f, fsOs);
        h *= boom.response(f, fsOs) * pres.response(f, fsOs);
        if (cab) for (const Biquad& b : spk) h *= b.response(f, fs);
        double db = 20.0 * std::log10(std::abs(h) + 1e-9);
        // the parts no knob moves: the input's 20 Hz filter, the coupling caps, the valves' own top-end roll-off
        const double r = f / kInputHz;
        db += 20.0 * std::log10(r * r / std::sqrt(1.0 + r * r * r * r));
        for (double hz : kCouplingHz) db += 10.0 * std::log10((f / hz) * (f / hz) / (1.0 + (f / hz) * (f / hz)));
        for (double hz : kMillerHz) db -= 10.0 * std::log10(1.0 + (f / hz) * (f / hz));
        return db;
    }
};

class Engine {
public:
    static constexpr int kOs = 4;

    void prepare(double fs) {
        fs_ = fs;
        osFs_ = fs * kOs;
        for (auto& h : up_) h.reset();
        for (auto& h : down_) h.reset();
        inHp_.highPass(fs, Curves::kInputHz, 0.707);
        inHp_.reset();
        comp_.prepare(fs);
        for (int c = 0; c < 2; ++c) {
            v1_[c].prepare(osFs_, Curves::kCouplingHz[0]);
            v1_[c].bias = 0.16f; v1_[c].bounce = 0.35f;
            v2_[c].prepare(osFs_, Curves::kCouplingHz[1]);
            v2_[c].bias = 0.12f; v2_[c].bounce = 0.25f;
            miller1_[c].setLow(osFs_, Curves::kMillerHz[0]);
            miller2_[c].setLow(osFs_, Curves::kMillerHz[1]);
            miller1_[c].s = miller2_[c].s = 0.f;
            gain_[c].prepare(osFs_, 0.02, 1.f);
            if (c == 1) { rockV_.prepare(osFs_, 30.0); rockV_.bias = 0.2f; rockV_.bounce = 0.45f; rockHp_.setLow(osFs_, 140.0); rockHp_.s = 0.f; rockLp_.setLow(osFs_, 9000.0); rockLp_.s = 0.f; rock_.prepare(osFs_, 0.03, 0.f); }
            trim_[c].prepare(osFs_, 0.02, 1.f);
        }
        power_.prepare(osFs_);
        power_.setSag(0.3f);                 // a stiff supply: a bass amp must not fold on a low note
        power_.damping = 0.75f;
        power_.mismatch = 0.025f;
        otSplit_.setLow(osFs_, 70.0);
        otSplit_.s = 0.f;
        dcOut_.setLow(osFs_, Curves::kCouplingHz[2]);
        dcOut_.s = 0.f;
        mix_.prepare(osFs_, 0.02, 0.3f);
        powGain_.prepare(osFs_, 0.02, 1.f);
        powTrim_.prepare(osFs_, 0.02, 1.f);
        inGain_.prepare(fs, 0.02, 1.f);
        outGain_.prepare(fs, 0.02, 1.f);
        cabMix_.prepare(fs, 0.01, 1.f);
        limMix_.prepare(fs, 0.01, 1.f);
        dirty_ = true;
        first_ = true;
    }

    void setParam(int i, float v) {
        if (std::abs(p_[std::size_t(i)] - v) > 0.f) { p_[std::size_t(i)] = v; dirty_ = true; }
    }
    float param(int i) const { return p_[std::size_t(i)]; }

    // meters, for the panel (read after a block)
    float reductionDb() const { return comp_.reductionDb(); }
    float glow() const { return glow_; }                 // how hard the power valves are working, 0..1
    float takePreLimitPeak() { const float p = prePeak_; prePeak_ = 0.f; return p; }      // the loudest sample offered to the limiter

    void process(const float* in, float* out, int n) {
        if (dirty_) { design(); dirty_ = false; }
        for (int i = 0; i < n; ++i) {
            // ---- the input: its gain, the comp
            float x = comp_.process(inHp_.process(in[i]) * inGain_.next());

            // ---- up to 4x
            float two[2], four[4];
            up_[0].up(x, two[0], two[1]);
            up_[1].up(two[0], four[0], four[1]);
            up_[1].up(two[1], four[2], four[3]);
            for (float& s : four) s = valves(s);
            two[0] = down_[1].down(four[0], four[1]);
            two[1] = down_[1].down(four[2], four[3]);
            float y = down_[0].down(two[0], two[1]);

            // ---- the speaker
            const float cm = cabMix_.next();
            if (cm > 1e-4f) {
                float s = y;
                for (Biquad& b : live_.spk) s = b.process(s);
                y += (s * spkTrim_ - y) * cm;
            }
            // ---- level, and the limiter: a soft ceiling just under full scale
            y *= outGain_.next();
            prePeak_ = std::max(prePeak_, std::abs(y));
            const float lm = limMix_.next();
            if (lm > 1e-4f) y += (dsp::fastTanh(y) - y) * lm;
            out[i] = y;
        }
        glow_ = std::min(1.f, 0.25f * std::min(power_.sagEnv, 1.f) * 2.f + power_.squash());
    }

private:
    // one sample at the oversampled rate: both channels, the mix, the graphic EQ, the power valves
    float valves(float x) {
        float ch[2];
        for (int c = 0; c < 2; ++c) {
            float s = live_.tight[c].process(x);
            s = miller1_[c].low(v1_[c].process(s * gain_[c].next()));
            if (c == 1) {                                                // channel B's extra valve, as its GAIN comes up
                const float k = rock_.next();
                if (k > 1e-4f) {
                    const float low = rockHp_.low(s);                     // below 140 Hz goes round the valve, untouched
                    const float d = rockLp_.low(rockV_.process(live_.push.process(s - low) * kRockDrive)) * kRockOut + low;
                    s += (d - s) * k;
                }
            }
            for (Biquad& b : live_.tone[c]) s = b.process(s);
            s = miller2_[c].low(v2_[c].process(s * kV2Drive));
            if (c == 1) s = live_.smooth.process(s);
            ch[c] = live_.loose[c].process(s) * trim_[c].next();
        }
        float s = ch[0] + (ch[1] - ch[0]) * mix_.next();
        for (Biquad& b : live_.geq) s = b.process(s);
        // the power section: BOOM and PRESENCE shape what the valves are asked for
        s = live_.pres.process(live_.boom.process(s)) * powGain_.next();
        s = power_.process(s);
        // the output transformer: its iron saturates on the lowest notes first
        const float low = otSplit_.low(s);
        s += (dsp::fastTanh(low * 1.1f) / 1.1f - low) * 0.8f;
        return dcOut_.high(s) * powTrim_.next();
    }

    void design() {
        live_.design(p_, fs_, osFs_);
        if (first_) for (auto* list : {live_.tight, live_.loose}) for (int c = 0; c < 2; ++c) list[c].reset();
        static constexpr float kGainAt[4] = {-6.f, 6.f, 19.f, 30.f};       // a channel's GAIN: dB into its first valve
        static constexpr float kVolAt[4] = {-14.f, -6.f, 5.f, 14.f};       // VOLUME: dB into the power valves
        for (int c = 0; c < 2; ++c) {
            const float g = knobGain(p_[std::size_t(c == 0 ? AGain : BGain)], kGainAt);
            gain_[c].target = g;
            // louder as it is turned up, but nothing like as much as the valves are driven
            trim_[c].target = g > 1e-4f ? kChannelOut * std::pow(std::max(g, 0.25f), -0.55f) * std::min(1.f, g / 0.25f) : 0.f;
            if (c == 1) { rock_.target = live_.rock; trim_[c].target *= 1.f - 0.12f * live_.rock; }
        }
        const float pg = knobGain(p_[Volume], kVolAt);
        powGain_.target = pg;
        powTrim_.target = pg > 1e-4f ? kPowerOut * std::pow(std::max(pg, 0.2f), -0.5f) * std::min(1.f, pg / 0.2f) : 0.f;
        mix_.target = p_[Mix];
        inGain_.target = dsp::dbToGain(trimDb(p_[InGain]));
        comp_.set(p_[Comp]);
        outGain_.target = dsp::dbToGain(p_[OutLevel]);
        cabMix_.target = p_[CabOn] > 0.5f ? 1.f : 0.f;
        limMix_.target = p_[LimitOn] > 0.5f ? 1.f : 0.f;
        // more and bigger cones move more air - but only a little louder (measured, and mostly evened out)
        static constexpr float kSpkDb[4][3] = {{2.0f, 1.4f, 0.8f}, {-0.1f, -0.7f, -1.0f}, {-1.2f, -1.6f, -1.8f}, {-2.1f, -2.3f, -2.3f}};
        spkTrim_ = dsp::dbToGain(kSpkDb[std::clamp(int(p_[SpkSize] + 0.5f), 0, 3)][std::clamp(int(p_[SpkCount] + 0.5f), 0, 2)]);
        if (first_) {
            for (int c = 0; c < 2; ++c) { gain_[c].cur = gain_[c].target; trim_[c].cur = trim_[c].target; }
            rock_.cur = rock_.target;
            powGain_.cur = powGain_.target; powTrim_.cur = powTrim_.target; mix_.cur = mix_.target;
            inGain_.cur = inGain_.target; outGain_.cur = outGain_.target; cabMix_.cur = cabMix_.target; limMix_.cur = limMix_.target;
            first_ = false;
        }
    }

    static constexpr float kV2Drive = 1.3f, kChannelOut = 1.0f, kPowerOut = 0.6f, kRockDrive = 9.f, kRockOut = 0.6f;

    double fs_ = 48000.0, osFs_ = 192000.0;
    std::array<float, NumParams> p_ = [] {
        std::array<float, NumParams> v{};
        for (int i = 0; i < NumParams; ++i) v[std::size_t(i)] = kParams[std::size_t(i)].def;
        return v;
    }();
    Curves live_;
    Halfband up_[2], down_[2];
    Biquad inHp_;
    Compressor comp_;
    Triode v1_[2], v2_[2], rockV_;
    OnePole miller1_[2], miller2_[2], otSplit_, dcOut_, rockHp_, rockLp_;
    PowerPair power_;
    Smooth gain_[2], trim_[2], rock_, mix_, powGain_, powTrim_, inGain_, outGain_, cabMix_, limMix_;
    float spkTrim_ = 1.f, glow_ = 0.f, prePeak_ = 0.f;
    bool dirty_ = true, first_ = true;
};

}  // namespace bass
