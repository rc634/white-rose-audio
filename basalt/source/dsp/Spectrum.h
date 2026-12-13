// A small FFT and what the panel's analyser needs from it: the level (dBFS)
// at any frequency, from the last 8192 samples.
#pragma once
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace bass {

class Spectrum {
public:
    static constexpr int kOrder = 13, kSize = 1 << kOrder;

    Spectrum() : window_(kSize), work_(kSize), db_(kSize / 2, -140.f) {
        for (int i = 0; i < kSize; ++i) window_[std::size_t(i)] = 0.5f - 0.5f * std::cos(6.2831853f * float(i) / float(kSize - 1));
    }

    // `samples`: the newest kSize samples, oldest first
    void analyse(const float* samples, double sampleRate) {
        fs_ = sampleRate;
        for (int i = 0; i < kSize; ++i) work_[std::size_t(i)] = {samples[i] * window_[std::size_t(i)], 0.f};
        fft();
        const float norm = 4.f / float(kSize);                     // a full-scale sine reads 0 dB
        for (int i = 0; i < kSize / 2; ++i) db_[std::size_t(i)] = 20.f * std::log10(std::abs(work_[std::size_t(i)]) * norm + 1e-7f);
    }

    // the level at a frequency, for a band from lo to hi Hz: between bins it is a smooth curve through
    // them; where a band covers several bins, the loudest of them
    float level(double lo, double hi) const {
        const double binHz = fs_ / kSize, a = lo / binHz, b = hi / binHz;
        if (b - a < 1.0) return at(0.5 * (a + b));
        float best = -140.f;
        for (int i = std::max(1, int(std::ceil(a))); i <= int(b) && i < kSize / 2; ++i) best = std::max(best, db_[std::size_t(i)]);
        return std::max(best, std::max(at(a), at(b)));
    }

    // the loudest peak between lo and hi Hz: its frequency (refined between bins) and level
    bool peak(double lo, double hi, double& hz, float& db) const {
        const double binHz = fs_ / kSize;
        int best = -1;
        for (int i = std::max(2, int(lo / binHz)); i < std::min(kSize / 2 - 2, int(hi / binHz)); ++i)
            if (db_[std::size_t(i)] > db_[std::size_t(i - 1)] && db_[std::size_t(i)] >= db_[std::size_t(i + 1)] && (best < 0 || db_[std::size_t(i)] > db_[std::size_t(best)])) best = i;
        if (best < 0) return false;
        const float l = db_[std::size_t(best - 1)], c = db_[std::size_t(best)], r = db_[std::size_t(best + 1)];
        const float off = 0.5f * (l - r) / (l - 2.f * c + r - 1e-9f);
        hz = (double(best) + double(off)) * binHz;
        db = c - 0.25f * (l - r) * off;
        return true;
    }

private:
    float at(double bin) const {                                    // Catmull-Rom through the bins
        const int i = int(bin);
        if (i < 1 || i >= kSize / 2 - 2) return -140.f;
        const float t = float(bin - i), p0 = db_[std::size_t(i - 1)], p1 = db_[std::size_t(i)], p2 = db_[std::size_t(i + 1)], p3 = db_[std::size_t(i + 2)];
        return p1 + 0.5f * t * (p2 - p0 + t * (2.f * p0 - 5.f * p1 + 4.f * p2 - p3 + t * (3.f * (p1 - p2) + p3 - p0)));
    }
    void fft() {
        auto& x = work_;
        for (int i = 1, j = 0; i < kSize; ++i) {
            int bit = kSize >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(x[std::size_t(i)], x[std::size_t(j)]);
        }
        for (int len = 2; len <= kSize; len <<= 1) {
            const float ang = -6.2831853f / float(len);
            const std::complex<float> wl(std::cos(ang), std::sin(ang));
            for (int i = 0; i < kSize; i += len) {
                std::complex<float> w(1.f, 0.f);
                for (int k = 0; k < len / 2; ++k) {
                    const auto u = x[std::size_t(i + k)], v = x[std::size_t(i + k + len / 2)] * w;
                    x[std::size_t(i + k)] = u + v;
                    x[std::size_t(i + k + len / 2)] = u - v;
                    w *= wl;
                }
            }
        }
    }
    std::vector<float> window_;
    std::vector<std::complex<float>> work_;
    std::vector<float> db_;
    double fs_ = 48000.0;
};

}  // namespace bass
