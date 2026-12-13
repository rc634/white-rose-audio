// Small building blocks shared by the bass amp: filters, glides, a fast tanh.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>

namespace bass::dsp {

constexpr double kPi = 3.141592653589793;

inline float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float dbToGain(float db) { return std::pow(10.f, db * 0.05f); }

// tanh as a rational (Pade) curve: accurate to ~1e-5, many times cheaper
inline float fastTanh(float x) {
    if (x > 4.97f) return 1.f;
    if (x < -4.97f) return -1.f;
    const float x2 = x * x;
    return x * (135135.f + x2 * (17325.f + x2 * (378.f + x2))) /
           (135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f)));
}

// A biquad (RBJ cookbook), transposed direct form II, double state so low
// corners stay clean at 4x rates.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    float process(float xf) {
        const double x = xf;
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return float(y);
    }
    void reset() { z1 = z2 = 0; }
    void set(double nb0, double nb1, double nb2, double na0, double na1, double na2) {
        b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
    }
    void flat() { set(1, 0, 0, 1, 0, 0); }
    // what it does to a sine at f (for drawing the amp's curve)
    std::complex<double> response(double f, double fs) const {
        const std::complex<double> z1c = std::polar(1.0, -2 * kPi * f / fs), z2c = z1c * z1c;
        return (b0 + b1 * z1c + b2 * z2c) / (1.0 + a1 * z1c + a2 * z2c);
    }
    void peak(double fs, double f, double q, double db) {
        const double A = std::pow(10.0, db / 40.0), w = 2 * kPi * std::min(f, fs * 0.45) / fs, al = std::sin(w) / (2 * q), c = std::cos(w);
        set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf(double fs, double f, double db, double s = 0.8) {
        const double A = std::pow(10.0, db / 40.0), w = 2 * kPi * f / fs, c = std::cos(w);
        const double al = std::sin(w) / 2 * std::sqrt((A + 1 / A) * (1 / s - 1) + 2), sq = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
            (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
    }
    void highShelf(double fs, double f, double db, double s = 0.8) {
        const double A = std::pow(10.0, db / 40.0), w = 2 * kPi * std::min(f, fs * 0.45) / fs, c = std::cos(w);
        const double al = std::sin(w) / 2 * std::sqrt((A + 1 / A) * (1 / s - 1) + 2), sq = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
            (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    }
    void lowPass(double fs, double f, double q) {
        const double w = 2 * kPi * std::min(f, fs * 0.45) / fs, al = std::sin(w) / (2 * q), c = std::cos(w);
        set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highPass(double fs, double f, double q) {
        const double w = 2 * kPi * f / fs, al = std::sin(w) / (2 * q), c = std::cos(w);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void allPass(double fs, double f, double q) {          // moves phase, not level
        const double w = 2 * kPi * std::min(f, fs * 0.45) / fs, al = std::sin(w) / (2 * q), c = std::cos(w);
        set(1 - al, -2 * c, 1 + al, 1 + al, -2 * c, 1 - al);
    }
};

// One-pole low/high pass (coupling capacitors, Miller roll-off, damping)
struct OnePole {
    float a = 0.f, s = 0.f;
    void setLow(double fs, double f) { a = float(1.0 - std::exp(-2 * kPi * f / fs)); }
    float low(float x) { s += (x - s) * a; return s; }
    float high(float x) { s += (x - s) * a; return x - s; }
};

// A value that glides to where it is sent (no zipper noise)
struct Smooth {
    float cur = 0.f, target = 0.f, k = 1.f;
    void prepare(double fs, double seconds, float v) { k = float(1.0 - std::exp(-1.0 / (seconds * fs))); cur = target = v; }
    float next() { cur += (target - cur) * k; return cur; }
};

// A one-knob compressor (the input's COMP): from nothing, to an even sustain,
// to a squash. Slow enough (12 ms on, 220 ms off) not to ride a low note's own wave. Feed-forward, peak sensing, soft knee; the level it takes from
// a typical bass peak (-12 dBFS) is given back.
class Compressor {
public:
    void prepare(double fs) {
        attack_ = float(std::exp(-1.0 / (0.012 * fs)));
        release_ = float(std::exp(-1.0 / (0.22 * fs)));
        reduction_ = 0.f;
    }
    void set(float amount) {
        amount_ = amount;
        threshold_ = -8.f - 30.f * amount;                  // dBFS
        slope_ = 1.f - 1.f / (1.5f + 6.5f * amount);          // ratio up to 8:1
        makeup_ = std::max(0.f, -12.f - threshold_) * slope_ * 0.85f;
    }
    float process(float x) {
        if (amount_ <= 0.f && reduction_ < 1e-3f) return x;
        const float db = 20.f * std::log10(std::max(std::abs(x), 1e-6f));
        const float over = db - threshold_, knee = 8.f;
        float want = 0.f;
        if (over > knee * 0.5f) want = over * slope_;
        else if (over > -knee * 0.5f) want = slope_ * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.f * knee);
        reduction_ = want + (reduction_ - want) * (want > reduction_ ? attack_ : release_);
        return x * dbToGain((amount_ > 0.f ? makeup_ : 0.f) - reduction_);
    }
    float reductionDb() const { return reduction_; }

private:
    float attack_ = 0.f, release_ = 0.f, reduction_ = 0.f, amount_ = 0.f, threshold_ = 0.f, slope_ = 0.f, makeup_ = 0.f;
};

}  // namespace bass::dsp
