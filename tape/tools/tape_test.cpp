// Offline checks of the tape engine (no JUCE):
//   tape_test measure        echo times, how each repeat falls, feedback past 100%, age's wobble, speed
//   tape_test render <dir>   a few .wav files to listen to
// Build: c++ -std=c++17 -O2 -Isource tools/tape_test.cpp -o tape_test
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "dsp/TapeEngine.h"

namespace {

constexpr int kRate = 48000;

void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r) {
    std::ofstream out(path, std::ios::binary);
    const std::uint32_t frames = std::uint32_t(l.size()), bytes = frames * 4;
    auto u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out.write("RIFF", 4); u32(36 + bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); u32(16); u16(1); u16(2); u32(kRate); u32(kRate * 4); u16(4); u16(16);
    out.write("data", 4); u32(bytes);
    for (std::uint32_t i = 0; i < frames; ++i)
        for (float s : {l[i], r[i]}) {
            const auto v = std::int16_t(std::lround(std::clamp(s, -1.f, 1.f) * 32767.f));
            out.write(reinterpret_cast<const char*>(&v), 2);
        }
}

// a plucked string (Karplus-Strong), for something musical to echo
std::vector<float> plucks(float seconds, const std::vector<std::pair<float, int>>& notes) {
    std::vector<float> out(std::size_t(seconds * kRate), 0.f);
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(-1.f, 1.f);
    for (auto [at, midi] : notes) {
        const double hz = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
        std::vector<float> line(std::size_t(kRate / hz));
        float lp = 0.f;
        for (float& s : line) { lp += (u(rng) - lp) * 0.5f; s = lp * 0.5f; }
        std::size_t p = 0;
        for (std::size_t i = std::size_t(at * kRate); i < out.size() && i < std::size_t((at + 1.2f) * kRate); ++i) {
            const std::size_t nx = (p + 1) % line.size();
            const float y = line[p];
            line[p] = 0.996f * 0.5f * (y + line[nx]);
            p = nx;
            out[i] += y;
        }
    }
    return out;
}

void run(tape::Engine& e, std::vector<float>& l, std::vector<float>& r, bool stereo) {
    for (std::size_t at = 0; at < l.size(); at += 256) {
        const int n = int(std::min<std::size_t>(256, l.size() - at));
        e.process(l.data() + at, stereo ? r.data() + at : nullptr, n);
    }
}

}  // namespace

int main(int argc, char** argv) {
    using namespace tape;
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "measure") {
        // 1. echo time and each repeat's level, mono, age 0
        for (float fb : {0.3f, 0.6f, 0.9f}) {
            Engine e; e.prepare(kRate);
            e.setParam(TimeA, 250.f); e.setParam(FeedbackA, fb); e.setParam(AgeA, 0.f); e.setParam(DryA, 0.f); e.setParam(WetA, 1.f);
            std::vector<float> l(std::size_t(kRate * 2), 0.f), r;
            for (int i = 0; i < 48; ++i) l[std::size_t(100 + i)] = 0.25f * std::sin(float(i) / 48.f * kPi);   // a short soft blip
            run(e, l, r, false);
            std::printf("feedback %3.0f%%: repeats at", fb * 100);
            for (int k = 1; k <= 5; ++k) {
                const std::size_t c = std::size_t(100 + k * 0.25f * kRate);
                float pk = 0.f; std::size_t at = c;
                for (std::size_t i = c - 400; i < c + 400; ++i) if (std::abs(l[i]) > pk) { pk = std::abs(l[i]); at = i; }
                std::printf("  %.1f ms %+.1f dB", (double(at) - 124.0) * 1000.0 / kRate, 20 * std::log10(pk / 0.25f + 1e-9f));
            }
            std::printf("\n");
        }
        // 2. feedback past 100%: does it hold and not run away?
        for (float fb : {1.0f, 1.1f}) {
            Engine e; e.prepare(kRate);
            e.setParam(TimeA, 300.f); e.setParam(FeedbackA, fb); e.setParam(DryA, 0.f); e.setParam(WetA, 1.f);
            auto l = plucks(20.f, {{0.f, 52}, {0.3f, 59}});
            std::vector<float> r;
            run(e, l, r, false);
            auto peak = [&](float a, float b) { float p = 0; for (std::size_t i = std::size_t(a * kRate); i < std::size_t(b * kRate); ++i) p = std::max(p, std::abs(l[i])); return 20 * std::log10(p + 1e-9f); };
            std::printf("feedback %3.0f%%: peak %+.1f dB at 1-3 s, %+.1f dB at 8-10 s, %+.1f dB at 18-20 s\n", fb * 100, peak(1, 3), peak(8, 10), peak(18, 20));
        }
        // 3. AGE: how far the pitch wobbles (a steady 1 kHz through a 400 ms tape)
        for (float age : {0.f, 0.25f, 0.5f, 1.f}) {
            Engine e; e.prepare(kRate);
            e.setParam(TimeA, 400.f); e.setParam(FeedbackA, 0.f); e.setParam(AgeA, age); e.setParam(DryA, 0.f); e.setParam(WetA, 1.f);
            std::vector<float> l(std::size_t(kRate * 12)), r;
            for (std::size_t i = 0; i < l.size(); ++i) l[i] = 0.1f * std::sin(2.f * kPi * 1000.f * float(i) / kRate);
            run(e, l, r, false);
            // the pitch from zero crossings, over 10 ms windows
            float lo = 1e9f, hi = -1e9f;
            const std::size_t win = kRate / 50;
            for (std::size_t s = kRate * 2; s + win < l.size(); s += win) {
                double first = -1, last = -1; int n = 0;
                for (std::size_t i = s; i < s + win; ++i)
                    if (l[i - 1] < 0.f && l[i] >= 0.f) {
                        const double t = double(i) - l[i] / (l[i] - l[i - 1]);
                        if (first < 0) first = t;
                        last = t; ++n;
                    }
                if (n > 2) {
                    const float hz = float((n - 1) / ((last - first) / kRate));
                    const float cents = 1200.f * std::log2(hz / 1000.f);
                    lo = std::min(lo, cents); hi = std::max(hi, cents);
                }
            }
            std::printf("age %3.0f%%: the pitch wanders %+.1f .. %+.1f cents\n", age * 100, lo, hi);
        }
        // 4. TIME turned mid-echo: the echoes bend
        {
            Engine e; e.prepare(kRate);
            e.setParam(TimeA, 400.f); e.setParam(FeedbackA, 0.f); e.setParam(DryA, 0.f);
            std::vector<float> l(std::size_t(kRate * 2)), r;
            for (std::size_t i = 0; i < l.size(); ++i) l[i] = 0.1f * std::sin(2.f * kPi * 1000.f * float(i) / kRate);
            for (std::size_t at = 0; at < l.size(); at += 256) {
                if (at >= std::size_t(kRate)) e.setParam(TimeA, 200.f);
                e.process(l.data() + at, nullptr, int(std::min<std::size_t>(256, l.size() - at)));
            }
            int n = 0; double first = -1, last = 0;
            for (std::size_t i = kRate + 2400; i < kRate + 7200; ++i)
                if (l[i - 1] < 0.f && l[i] >= 0.f) { const double t = double(i); if (first < 0) first = t; last = t; ++n; }
            std::printf("TIME 400 -> 200 ms: for the next 0.1 s the echo plays at %.0f Hz (from 1000: the tape speeding up)\n", (n - 1) / ((last - first) / kRate));
        }
        // 5. stereo crosstalk: A only gets input; how much comes out of B
        for (float x : {0.f, 0.3f, 0.7f}) {
            Engine e; e.prepare(kRate);
            e.setParam(FeedbackA, 0.4f); e.setParam(FeedbackB, 0.4f); e.setParam(CrossA, x);
            e.setParam(DryA, 0.f); e.setParam(DryB, 0.f);
            auto l = plucks(4.f, {{0.f, 57}});
            std::vector<float> r(l.size(), 0.f);
            run(e, l, r, true);
            double el = 0, er = 0;
            for (std::size_t i = 0; i < l.size(); ++i) { el += double(l[i]) * l[i]; er += double(r[i]) * r[i]; }
            std::printf("crosstalk A %3.0f%% (input on the left only): the right tape %s\n", x * 100,
                        er < 1e-12 ? "silent" : (std::to_string(int(std::round(10 * std::log10(er / el)))) + " dB against the left").c_str());
        }
        // 6. DUCK: the echoes while playing against the echoes in the gap after
        for (float duck : {0.f, 0.5f, 1.f}) {
            Engine e; e.prepare(kRate);
            e.setParam(TimeA, 300.f); e.setParam(FeedbackA, 0.5f); e.setParam(DryA, 0.f); e.setParam(DuckA, duck);
            std::vector<float> l(std::size_t(kRate * 4)), r;
            for (std::size_t i = 0; i < std::size_t(kRate * 2); ++i) l[i] = 0.2f * std::sin(2.f * kPi * 330.f * float(i) / kRate);   // play for 2 s, then stop
            run(e, l, r, false);
            double during = 0, after = 0;
            for (std::size_t i = std::size_t(kRate * 1.0); i < std::size_t(kRate * 1.9); ++i) during += double(l[i]) * l[i];
            for (std::size_t i = std::size_t(kRate * 2.6); i < std::size_t(kRate * 2.9); ++i) after += double(l[i]) * l[i];
            std::printf("duck %3.0f%%: the echoes while playing %+.1f dB, in the gap after %+.1f dB\n", duck * 100,
                        10 * std::log10(during / (0.9 * kRate) + 1e-20) - 20 * std::log10(0.2 / std::sqrt(2.0)),
                        10 * std::log10(after / (0.3 * kRate) + 1e-20) - 20 * std::log10(0.2 / std::sqrt(2.0)));
        }
        // 7. LOW / HIGH CUT on the wet: the echo of a 100 Hz and a 8 kHz tone
        for (const auto& cut : {std::pair{20.f, 20000.f}, {300.f, 20000.f}, {20.f, 2000.f}}) {
            const float lo = cut.first, hi = cut.second;   // (a lambda can't capture structured bindings in C++17)
            auto level = [&](float hz) {
                Engine e; e.prepare(kRate);
                e.setParam(TimeA, 50.f); e.setParam(FeedbackA, 0.f); e.setParam(DryA, 0.f); e.setParam(AgeA, 0.f);
                e.setParam(LowCutA, lo); e.setParam(HighCutA, hi);
                std::vector<float> l(static_cast<std::size_t>(kRate)), r;
                for (std::size_t i = 0; i < l.size(); ++i) l[i] = 0.1f * std::sin(2.f * kPi * hz * float(i) / kRate);
                run(e, l, r, false);
                double s2 = 0; for (std::size_t i = kRate / 2; i < l.size(); ++i) s2 += double(l[i]) * l[i];
                return 10 * std::log10(s2 / (kRate / 2)) - 20 * std::log10(0.1 / std::sqrt(2.0));
            };
            std::printf("low cut %5.0f Hz, high cut %5.0f Hz: the echo of 100 Hz %+.1f dB, 1 kHz %+.1f dB, 8 kHz %+.1f dB\n", lo, hi, level(100.f), level(1000.f), level(8000.f));
        }
        // 8. speed
        {
            Engine e; e.prepare(kRate);
            e.setParam(AgeA, 1.f); e.setParam(AgeB, 1.f); e.setParam(CrossA, 0.5f); e.setParam(CrossB, 0.5f);
            e.setParam(DuckA, 0.5f); e.setParam(DuckB, 0.5f); e.setParam(LowCutA, 200.f); e.setParam(HighCutB, 3000.f);
            std::vector<float> l(256, 0.1f), r(256, 0.1f);
            const int blocks = kRate * 60 / 256;
            const auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b) e.process(l.data(), r.data(), 256);
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("stereo, both tapes, age, crosstalk, ducking and filters on: %.2f%% of one core\n", s / 60.0 * 100.0);
        }
        return 0;
    }
    if (mode == "render" && argc > 2) {
        const std::string dir = argv[2];
        const std::vector<std::pair<float, int>> riff = {{0.f, 52}, {0.6f, 55}, {1.2f, 57}, {1.8f, 59}, {2.4f, 62}, {3.6f, 64}};
        auto go = [&](const char* name, std::initializer_list<std::pair<int, float>> set, float secs) {
            Engine e; e.prepare(kRate);
            for (auto [id, v] : set) e.setParam(id, v);
            auto l = plucks(secs, riff);
            auto r = l;
            run(e, l, r, true);
            writeWav(dir + "/" + name, l, r);
        };
        go("1_default.wav", {}, 10.f);
        go("2_slapback_aged.wav", {{TimeA, 110.f}, {TimeB, 125.f}, {FeedbackA, 0.15f}, {FeedbackB, 0.15f}, {AgeA, 0.6f}, {AgeB, 0.6f}}, 8.f);
        go("3_psych_wash.wav", {{TimeA, 620.f}, {TimeB, 470.f}, {FeedbackA, 0.8f}, {FeedbackB, 0.8f}, {AgeA, 0.75f}, {AgeB, 0.75f},
                                {CrossA, 0.5f}, {CrossB, 0.5f}, {WetA, 0.7f}, {WetB, 0.7f}}, 14.f);
        go("4_looper_held.wav", {{TimeA, 1800.f}, {TimeB, 1800.f}, {FeedbackA, 1.0f}, {FeedbackB, 1.0f}, {AgeA, 0.2f}, {AgeB, 0.2f}}, 16.f);
        // turning TIME while it plays: the bend
        {
            Engine e; e.prepare(kRate);
            e.setParam(FeedbackA, 0.7f); e.setParam(FeedbackB, 0.7f);
            auto l = plucks(10.f, riff);
            auto r = l;
            for (std::size_t at = 0; at < l.size(); at += 256) {
                const float t = float(at) / kRate;
                const float ms = t < 4.f ? 420.f : t < 6.f ? 420.f - (t - 4.f) * 150.f : 120.f;
                e.setParam(TimeA, ms); e.setParam(TimeB, ms * 0.75f);
                const int n = int(std::min<std::size_t>(256, l.size() - at));
                e.process(l.data() + at, r.data() + at, n);
            }
            writeWav(dir + "/5_time_turned.wav", l, r);
        }
        return 0;
    }
    std::puts("usage: tape_test measure | render <dir>");
    return 1;
}
