// The tuner's ear: the pitch of a bass note, from the last ~85 ms of the input.
// It looks for the time after which the wave repeats (the YIN method: for each
// candidate period, how different the wave is from itself that much later; the
// first period where that difference all but vanishes is the note). That finds
// the fundamental even when a harmonic is louder, which an analyser's tallest
// peak does not.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace bass {

class Tuner {
public:
    struct Reading { bool heard = false; double hz = 0.0; int midi = 0; float cents = 0.f; };

    // `samples`: the newest `count` samples, oldest first (count >= 4096)
    Reading listen(const float* samples, int count, double sampleRate) {
        Reading out;
        const int step = std::max(1, int(sampleRate / 12000.0 + 0.5));           // work at about 12 kHz: plenty for a bass
        const double fs = sampleRate / step;
        const int n = std::min(1100, count / step);
        work_.resize(std::size_t(n));
        const float* from = samples + count - n * step;
        double energy = 0.0, mean = 0.0;
        for (int i = 0; i < n; ++i) {
            float s = 0.f;
            for (int k = 0; k < step; ++k) s += from[i * step + k];
            work_[std::size_t(i)] = s / float(step);
            mean += double(work_[std::size_t(i)]);
        }
        mean /= n;
        for (float& v : work_) { v -= float(mean); energy += double(v) * v; }
        if (energy / n < 1e-6) return out;                                         // below -60 dBFS: nothing to tune
        const int tauMin = int(fs / 520.0), tauMax = std::min(int(fs / 26.0), n / 2);      // 26 Hz (below a low B) .. 520 Hz
        const int window = n - tauMax;
        diff_.assign(std::size_t(tauMax + 2), 0.f);
        double running = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau) {
            double d = 0.0;
            for (int i = 0; i < window; ++i) { const double e = double(work_[std::size_t(i)]) - double(work_[std::size_t(i + tau)]); d += e * e; }
            running += d;
            diff_[std::size_t(tau)] = running > 0.0 ? float(d * tau / running) : 1.f;      // (the difference, against its average so far)
        }
        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (diff_[std::size_t(tau)] < 0.12f) {
                while (tau + 1 < tauMax && diff_[std::size_t(tau + 1)] < diff_[std::size_t(tau)]) ++tau;
                best = tau;
                break;
            }
        if (best < 0) {                                                            // no clear dip: the deepest, if it is deep enough
            for (int tau = tauMin; tau < tauMax; ++tau) if (best < 0 || diff_[std::size_t(tau)] < diff_[std::size_t(best)]) best = tau;
            if (best < 0 || diff_[std::size_t(best)] > 0.3f) return out;
        }
        const float l = diff_[std::size_t(best - 1)], c = diff_[std::size_t(best)], r = diff_[std::size_t(best + 1)];
        const float denom = l - 2.f * c + r;
        const double tau = double(best) + (std::abs(denom) > 1e-9f ? double(0.5f * (l - r) / denom) : 0.0);
        out.hz = fs / tau;
        const double note = 69.0 + 12.0 * std::log2(out.hz / 440.0);
        out.midi = int(std::floor(note + 0.5));
        out.cents = float((note - out.midi) * 100.0);
        out.heard = true;
        return out;
    }

private:
    std::vector<float> work_, diff_;
};

}  // namespace bass
