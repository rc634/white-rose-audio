// The valves, as in the guitar amp (MOSAIC 50): a triode gain stage and a
// push-pull power pair. Here they are fed and voiced for bass (see BassEngine.h).
#pragma once
#include <algorithm>
#include <cmath>

#include "Blocks.h"

namespace bass {

using dsp::OnePole;
using dsp::dbToGain;
using dsp::fastTanh;
using dsp::smoothstep;

// How hard a VOLUME knob drives its valves (dB), along the knob's travel
// (0 = 7 o'clock, 0.2 = 9, 0.5 = 12, 0.8 = 3, 1 = 5 o'clock, 1.1 = 6 o'clock:
// "11"). Below 9 o'clock it fades out to true silence at the bottom; past 10
// it climbs on by `beyond` dB more.
inline float driveDb(float t, const float (&at)[4], float beyond = 0.f) {
    if (t > 1.f) return at[3] + beyond * std::min((t - 1.f) / 0.1f, 1.f);
    if (t <= 0.2f) return at[0] - 40.f * (0.2f - t) / 0.2f;
    if (t <= 0.5f) return at[0] + (at[1] - at[0]) * (t - 0.2f) / 0.3f;
    if (t <= 0.8f) return at[1] + (at[2] - at[1]) * (t - 0.5f) / 0.3f;
    return at[2] + (at[3] - at[2]) * (t - 0.8f) / 0.2f;
}
inline float knobGain(float t, const float (&at)[4], float beyond = 0.f) {
    return smoothstep(0.f, 0.06f, t) * dbToGain(driveDb(t, at, beyond));     // 7 o'clock: silent
}

// A triode (12AX7) gain stage: an asymmetric curve (the grid conducts and
// flattens the top before the bottom cuts off), whose bias is pushed down by
// its own loud peaks (grid current charging the coupling cap) - the "squish"
// of a valve played hard. A coupling cap (high pass) follows.
struct Triode {
    float bias = 0.15f, bounce = 0.4f;
    float env = 0.f, envA = 0.f, envR = 0.f;
    OnePole coupling;
    void prepare(double fs, double couplingHz) {
        envA = float(1.0 - std::exp(-1.0 / (0.0008 * fs)));
        envR = float(1.0 - std::exp(-1.0 / (0.06 * fs)));
        coupling.setLow(fs, couplingHz);
        env = 0.f; coupling.s = 0.f;
    }
    float process(float x) {
        const float b = bias - bounce * env;
        const float y = fastTanh(x + b) - fastTanh(b);
        const float over = std::max(x, 0.f);
        env += (over - env) * (over > env ? envA : envR);
        env = std::min(env, 2.f);
        return coupling.high(y);
    }
};

// The power section: a push-pull pair (EL34s) - symmetrical, a softer knee
// than a triode - on a supply that sags under load. SAG sets how:
//   7 o'clock   no sag, a harder knee, instant: almost solid state
//   noon        a valve amp: the supply dips by up to 40% and recovers in ~120 ms
//   5 o'clock   a tube rectifier on its knees: a deeper, slower dip, and the
//               output can only move so fast (a slew limit, down to 6k/s,
//               that tightens further as the supply sags) - attacks get rounded,
//               notes squish then bloom: flubby, tubey
//
// DAMPING (the amp's negative feedback, emulated): turned up, the pair stays
// cleaner until near its limit and then clips more abruptly (a harder knee);
// turned down it is looser and softer (and, after it, the speaker's own
// impedance shows: see the engine). Overdriven hard, grid current biases both
// valves colder for a moment - a notch opens at the crossover (blocking
// distortion: the splutter of a cranked amp). And no pair is perfectly matched:
// one side has slightly more gain (a few even harmonics; it drifts with heat).
struct PowerPair {
    float sagEnv = 0.f, sagA = 0.f, sagR = 0.f, depth = 0.4f, hard = 0.f, slew = 0.f, out = 0.f;
    float sagKnob = -1.f;
    float damping = 0.6f, mismatch = 0.03f, blockEnv = 0.f, blockA = 0.f, blockR = 0.f, overEnv = 0.f, overR = 0.f;
    double fs = 192000.0;
    void prepare(double rate) {
        fs = rate;
        sagKnob = -1.f;
        setSag(0.5f);
        sagEnv = 0.f; out = 0.f;
        blockA = float(1.0 - std::exp(-1.0 / (0.001 * rate)));
        blockR = float(1.0 - std::exp(-1.0 / (0.08 * rate)));
        overR = float(1.0 - std::exp(-1.0 / (0.15 * rate)));
        blockEnv = overEnv = 0.f;
    }
    // how hard it is being overdriven, 0..1 (for the speaker load's opening up)
    float squash() const { return std::min(overEnv * 1.5f, 1.f); }
    void setSag(float s) {
        if (std::abs(s - sagKnob) < 1e-6f) return;
        sagKnob = s;
        const float lo = std::min(s / 0.5f, 1.f), hi = std::max((s - 0.5f) / 0.5f, 0.f);
        // the supply catches up in 6 ms at noon, lags to 20 ms at the top (the note's front gets through, then squishes)
        sagA = float(1.0 - std::exp(-1.0 / ((0.006 + 0.014 * hi) * fs)));
        depth = s <= 0.5f ? 0.4f * lo : 0.4f + 0.3f * hi;
        const double release = s <= 0.5f ? 0.03 + 0.09 * lo : 0.12 + 0.28 * hi;
        sagR = float(1.0 - std::exp(-1.0 / (release * fs)));
        hard = s < 0.5f ? 0.5f * (1.f - lo) : 0.f;
        // full-scale units per second it may move (0: no limit): 200k/s just past noon .. 6k/s at the top
        slew = hi > 0.f ? float(200000.0 * std::pow(0.03, std::pow(double(hi), 0.6)) / fs) : 0.f;
    }
    float process(float x) {
        const float head = 1.f - depth * std::min(sagEnv, 1.f);
        float u = x / head;
        u *= u > 0.f ? 1.f + mismatch : 1.f - mismatch;                    // the mismatched pair
        float y = 0.75f * fastTanh(u) + 0.25f * u / (1.f + std::abs(u));
        if (damping > 0.f) {                                               // feedback: straighter, then a harder knee
            float q = u * u;
            q *= q;
            const float knee = u / std::sqrt(std::sqrt(1.f + q));
            y += (knee - y) * 0.8f * damping;
        }
        if (hard > 0.f) y += (0.97f * fastTanh(2.2f * u) - y) * hard;      // towards a harder, transistor-ish knee
        // blocking: well past the limit, a notch opens at the crossover for a moment
        const float over = std::max(std::abs(u) - 1.f, 0.f);
        blockEnv += (over - blockEnv) * (over > blockEnv ? blockA : blockR);
        overEnv += (over - overEnv) * (over > overEnv ? blockA : overR);
        const float notch = std::min(0.5f, 0.35f * blockEnv);
        if (notch > 1e-4f) y *= 1.f - notch / (1.f + u * u * 156.f);      // ~0.08 wide
        y *= head;
        if (slew > 0.f) {
            const float limit = slew * (1.f - 0.5f * std::min(sagEnv, 1.f));
            out += std::clamp(y - out, -limit, limit);
            y = out;
        } else {
            out = y;
        }
        const float a = std::abs(y);
        sagEnv += (a - sagEnv) * (a > sagEnv ? sagA : sagR);
        return y;
    }
};

}  // namespace bass
