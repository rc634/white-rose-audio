// The offline bench for BASALT (no JUCE):  bass_test measure | bench | demo out.wav
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include "dsp/BassEngine.h"
#include "dsp/Tuner.h"

using namespace bass;
static const double FS = 48000.0;
typedef std::vector<float> Buf;

static void defaults(Engine& e) { for (int i = 0; i < NumParams; ++i) e.setParam(i, kParams[std::size_t(i)].def); }
static Buf run(Engine& e, const Buf& in) { Buf out(in.size()); for (std::size_t i = 0; i < in.size(); i += 256) e.process(in.data() + i, out.data() + i, int(std::min<std::size_t>(256, in.size() - i))); return out; }
static Buf sine(double f, double amp, double seconds) { Buf b(std::size_t(seconds * FS)); for (std::size_t i = 0; i < b.size(); ++i) b[i] = float(amp * std::sin(2 * kPi * f * double(i) / FS)); return b; }
static double rmsDb(const Buf& b, std::size_t a, std::size_t z) { double s = 0; for (std::size_t i = a; i < z; ++i) s += double(b[i]) * b[i]; return 10 * std::log10(s / double(z - a) + 1e-20); }
static double peakDb(const Buf& b, std::size_t a = 0) { float p = 0; for (std::size_t i = a; i < b.size(); ++i) p = std::max(p, std::abs(b[i])); return 20 * std::log10(p + 1e-9f); }
static double bin(const Buf& b, double f, std::size_t a, std::size_t n) {          // level of one frequency (dB), Hann window
    std::complex<double> s = 0; double w = 0;
    for (std::size_t i = 0; i < n; ++i) { const double h = 0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(n)); s += h * double(b[a + i]) * std::polar(1.0, -2 * kPi * f * double(i) / FS); w += h; }
    return 20 * std::log10(2 * std::abs(s) / w + 1e-12);
}
// a plucked bass string: a harmonic series, the upper partials dying sooner, a finger's attack
static void pluck(Buf& b, double at, double hz, double amp, double len) {
    const std::size_t a = std::size_t(at * FS), n = std::size_t(len * FS);
    for (std::size_t i = 0; i < n && a + i < b.size(); ++i) {
        const double t = double(i) / FS;
        double s = 0;
        for (int h = 1; h <= 14; ++h) {
            const double fh = hz * h * std::sqrt(1 + 0.00012 * h * h);
            if (fh > 9000) break;
            s += std::sin(2 * kPi * fh * t + 0.3 * h) * std::sin(kPi * h * 0.18) / h * std::exp(-t * (1.2 + 0.55 * h));
        }
        const double env = (1 - std::exp(-t / 0.002)) * std::min(1.0, (len - t) / 0.02);
        b[a + i] += float(amp * 1.6 * s * env);
    }
}
static Buf bassLine(double& seconds) {
    const double beat = 60.0 / 96.0;
    const int notes[] = {28, 28, 40, 28, 31, 31, 33, 35, 28, 40, 28, 28, 36, 35, 33, 31};       // E1 ...
    seconds = 16 * beat * 0.5 + 1.0;
    Buf b(std::size_t(seconds * FS), 0.f);
    for (int i = 0; i < 16; ++i) pluck(b, i * beat * 0.5, 440.0 * std::pow(2.0, (notes[i] - 69) / 12.0), i % 4 == 0 ? 0.3 : 0.22, beat * 0.5 * (i % 4 == 3 ? 0.5 : 0.95));
    return b;
}
static void wav(const char* path, const Buf& b) {
    std::ofstream out(path, std::ios::binary);
    const std::uint32_t bytes = std::uint32_t(b.size() * 2);
    auto u32 = [&](std::uint32_t x) { out.write(reinterpret_cast<const char*>(&x), 4); };
    auto u16 = [&](std::uint16_t x) { out.write(reinterpret_cast<const char*>(&x), 2); };
    out.write("RIFF", 4); u32(36 + bytes); out.write("WAVE", 4); out.write("fmt ", 4); u32(16); u16(1); u16(1); u32(std::uint32_t(FS)); u32(std::uint32_t(FS) * 2); u16(2); u16(16);
    out.write("data", 4); u32(bytes);
    for (float s : b) { const auto q = std::int16_t(std::lround(std::clamp(s, -1.f, 1.f) * 32767)); out.write(reinterpret_cast<const char*>(&q), 2); }
}

static void measure() {
    printf("== the 4x oversampler alone (up then down): level at Hz; and how much of a 30 kHz tone made at 4x folds back\n  ");
    {
        Halfband u[2], d[2];
        for (double f : {30.0, 1000.0, 10000.0, 16000.0, 19000.0, 21000.0}) {
            Buf in = sine(f, 0.5, 0.5), out(in.size());
            for (auto& h : u) h.reset(); for (auto& h : d) h.reset();
            for (std::size_t i = 0; i < in.size(); ++i) {
                float t[2], q[4];
                u[0].up(in[i], t[0], t[1]); u[1].up(t[0], q[0], q[1]); u[1].up(t[1], q[2], q[3]);
                t[0] = d[1].down(q[0], q[1]); t[1] = d[1].down(q[2], q[3]);
                out[i] = d[0].down(t[0], t[1]);
            }
            printf("%.0f: %+.2f dB   ", f, rmsDb(out, 12000, 24000) - rmsDb(in, 12000, 24000));
        }
        Buf out(24000);
        for (auto& h : d) h.reset();
        for (std::size_t i = 0; i < out.size(); ++i) {
            float q[4], t[2];
            for (int k = 0; k < 4; ++k) q[k] = float(0.5 * std::sin(2 * kPi * 30000.0 * double(i * 4 + std::size_t(k)) / (FS * 4)));
            t[0] = d[1].down(q[0], q[1]); t[1] = d[1].down(q[2], q[3]);
            out[i] = d[0].down(t[0], t[1]);
        }
        printf("\n  30 kHz at 4x, after coming down: %.1f dB (it should be gone)\n", rmsDb(out, 12000, 24000) + 9.03);
    }
    Engine e;
    printf("\n== defaults but channel B's GAIN at 2.5 (its extra valve out), a quiet sine (-40 dBFS): dB re 400 Hz, measured against the panel's curve\n");
    {
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f);
        Curves c; std::array<float, NumParams> p{}; for (int i = 0; i < NumParams; ++i) p[std::size_t(i)] = kParams[std::size_t(i)].def;
        p[BGain] = 0.25f;
        c.design(p, FS, FS * 4);
        double ref = 0, refC = c.responseDb(400);
        std::vector<double> fr = {30, 41, 55, 82, 110, 220, 400, 800, 1500, 3000, 5000, 8000};
        for (int pass = 0; pass < 2; ++pass)
            for (double f : fr) {
                if (pass == 0 && std::abs(f - 400) > 1e-9) continue;
                e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(BGain, 0.25f);
                const Buf out = run(e, sine(f, 0.01, 1.0));
                const double l = bin(out, f, 24000, 16384);
                if (pass == 0) ref = l; else printf("  %6.0f Hz  measured %+6.1f   curve %+6.1f\n", f, l - ref, c.responseDb(f) - refC);
            }
    }
    printf("\n== a channel's GAIN (the other channel out of the mix, VOLUME noon, no comp, no speaker): a 110 Hz sine at -12 dBFS\n   gain   out dBFS   2nd   3rd   5th harmonic (dB re fundamental)\n");
    for (float g : {0.f, 0.2f, 0.35f, 0.5f, 0.7f, 0.85f, 1.f}) {
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(Mix, 0.f); e.setParam(AGain, g); e.setParam(CabOn, 0.f); e.setParam(LimitOn, 0.f);
        e.setParam(ABass, 0.5f); e.setParam(ATreble, 0.5f);
        const Buf out = run(e, sine(110, 0.25, 1.0));
        const double f1 = bin(out, 110, 24000, 16384);
        printf("   %4.2f   %7.1f   %5.1f %5.1f %5.1f\n", double(g), rmsDb(out, 24000, 48000), bin(out, 220, 24000, 16384) - f1, bin(out, 330, 24000, 16384) - f1, bin(out, 550, 24000, 16384) - f1);
    }
    printf("\n== channel B (the rock one), alone: a 110 Hz sine at -12 dBFS, and one at -30 dBFS (how much the quiet one is brought up = sustain)\n   gain   out dBFS   2nd   3rd   5th   7th      quiet one in, out\n");
    for (float g : {0.2f, 0.35f, 0.5f, 0.7f, 0.85f, 1.f}) {
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(Mix, 1.f); e.setParam(BGain, g); e.setParam(CabOn, 0.f); e.setParam(LimitOn, 0.f);
        e.setParam(BBass, 0.5f); e.setParam(BMid, 0.5f); e.setParam(BTreble, 0.5f);
        const Buf out = run(e, sine(110, 0.25, 1.0));
        const double f1 = bin(out, 110, 24000, 16384);
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(Mix, 1.f); e.setParam(BGain, g); e.setParam(CabOn, 0.f); e.setParam(LimitOn, 0.f);
        e.setParam(BBass, 0.5f); e.setParam(BMid, 0.5f); e.setParam(BTreble, 0.5f);
        const Buf q = run(e, sine(110, 0.0316, 1.0));
        printf("   %4.2f   %7.1f   %5.1f %5.1f %5.1f %5.1f      -30.0 -> %5.1f\n", double(g), rmsDb(out, 24000, 48000), bin(out, 220, 24000, 16384) - f1, bin(out, 330, 24000, 16384) - f1,
               bin(out, 550, 24000, 16384) - f1, bin(out, 770, 24000, 16384) - f1, rmsDb(q, 24000, 48000) + 3.0);
    }
    printf("\n== VOLUME (channel A clean): 55 Hz at -12 dBFS: out dBFS, 3rd harmonic\n");
    for (float v : {0.f, 0.2f, 0.5f, 0.65f, 0.8f, 1.f}) {
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(Mix, 0.f); e.setParam(AGain, 0.3f); e.setParam(Volume, v); e.setParam(CabOn, 0.f); e.setParam(LimitOn, 0.f);
        const Buf out = run(e, sine(55, 0.25, 1.0));
        printf("   %4.2f   %7.1f   %5.1f\n", double(v), rmsDb(out, 24000, 48000), bin(out, 165, 24000, 16384) - bin(out, 55, 24000, 16384));
    }
    printf("\n== low notes stay notes: channel GAIN at 10, E1 (41 Hz) + its octave together; how far the mud (intermodulation at 123.6 - 2x41.2... ) sits below\n");
    for (float g : {0.5f, 0.8f, 1.f}) {
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(Mix, 0.f); e.setParam(AGain, g); e.setParam(CabOn, 0.f);
        Buf in = sine(41.2, 0.2, 1.0); const Buf hi = sine(987.8, 0.05, 1.0);
        for (std::size_t i = 0; i < in.size(); ++i) in[i] += hi[i];
        const Buf out = run(e, in);
        printf("   gain %.1f: 41 Hz %6.1f dB, 988 Hz %6.1f dB, sidebands at 988 +- 41 Hz %6.1f dB\n", double(g), bin(out, 41.2, 16000, 32768), bin(out, 987.8, 16000, 32768),
               std::max(bin(out, 987.8 - 41.2, 16000, 32768), bin(out, 987.8 + 41.2, 16000, 32768)));
    }
    printf("\n== aliasing: channel B at 10, VOLUME at 10, a 3 kHz sine at -6 dBFS: the loudest thing that is not a harmonic (dB re fundamental)\n");
    {
        e.prepare(FS); defaults(e); e.setParam(Comp, 0.f); e.setParam(Mix, 1.f); e.setParam(BGain, 1.f); e.setParam(Volume, 1.f); e.setParam(CabOn, 0.f); e.setParam(LimitOn, 0.f);
        const Buf out = run(e, sine(3000, 0.5, 1.0));
        double worst = -200; double wf = 0; const double f1 = bin(out, 3000, 16000, 32768);
        for (double f = 100; f < 20000; f += 50) { if (std::fmod(f, 3000.0) < 1 ) continue; const double l = bin(out, f, 16000, 32768) - f1; if (l > worst) { worst = l; wf = f; } }
        printf("   %.1f dB at %.0f Hz\n", worst, wf);
    }
    printf("\n== the speakers (quiet 1/3-octave points, dB re each one's 400 Hz), and each one's level\n   ");
    const double sf[] = {30, 41, 60, 82, 120, 250, 400, 800, 1600, 2500, 4000, 6000, 9000};
    printf("             "); for (double f : sf) printf("%6.0f", f); printf("   level\n");
    for (int size = 0; size < 4; ++size)
        for (int count = 0; count < 3; ++count) {
            Curves c; std::array<float, NumParams> p{}; for (int i = 0; i < NumParams; ++i) p[std::size_t(i)] = 0.f;
            c.fs = FS; c.designSpeaker(size, count);
            printf("   %2d in %s  ", kSizes[size], kCountNames[count]);
            auto at = [&](double f) { std::complex<double> h = 1.0; for (const Biquad& b : c.spk) h *= b.response(f, FS); return 20 * std::log10(std::abs(h)); };
            for (double f : sf) printf("%6.1f", at(f) - at(400));
            e.prepare(FS); defaults(e); e.setParam(SpkSize, float(size)); e.setParam(SpkCount, float(count));
            double secs; const Buf line = bassLine(secs);
            printf("   %6.1f\n", rmsDb(run(e, line), 0, line.size()));
        }
    printf("\n== COMP: a note at -6 dBFS then one at -24 dBFS: how far apart they come out (18 dB in), and the most gain taken off\n");
    for (float cp : {0.f, 0.3f, 0.6f, 1.f}) {
        e.prepare(FS); defaults(e); e.setParam(Comp, cp); e.setParam(Mix, 0.f); e.setParam(AGain, 0.2f); e.setParam(CabOn, 0.f); e.setParam(InGain, 0.4f);
        Buf in = sine(110, 0.5, 1.0); const Buf quiet = sine(110, 0.063, 1.0); in.insert(in.end(), quiet.begin(), quiet.end());
        float gr = 0; Buf out(in.size());
        for (std::size_t i = 0; i < in.size(); i += 256) { e.process(in.data() + i, out.data() + i, 256 <= in.size() - i ? 256 : int(in.size() - i)); if (i < 48000) gr = std::max(gr, e.reductionDb()); }
        printf("   comp %.1f: %5.1f dB apart, %4.1f dB off the loud one\n", double(cp), rmsDb(out, 30000, 46000) - rmsDb(out, 78000, 94000), double(gr));
    }
    printf("\n== the bass line through it (in: %s): out rms / peak dBFS\n", "rms see first row");
    {
        double secs; const Buf line = bassLine(secs);
        printf("   dry in                         rms %6.1f  peak %6.1f\n", rmsDb(line, 0, line.size()), peakDb(line));
        struct S { const char* name; std::vector<std::pair<int, float>> set; };
        const S cases[] = {{"defaults", {}}, {"A only, clean", {{Mix, 0.f}}}, {"B only, growl", {{Mix, 1.f}}}, {"everything at 10", {{AGain, 1.f}, {BGain, 1.f}, {Volume, 1.f}, {Mix, 0.5f}}},
                           {"limiter off, level +12", {{LimitOn, 0.f}, {OutLevel, 12.f}}}, {"limiter on, level +12", {{OutLevel, 12.f}}}, {"no speaker", {{CabOn, 0.f}}}};
        for (const S& s : cases) {
            e.prepare(FS); defaults(e); for (auto [id, v] : s.set) e.setParam(id, v);
            const Buf out = run(e, line);
            printf("   %-30s rms %6.1f  peak %6.1f\n", s.name, rmsDb(out, 0, out.size()), peakDb(out));
        }
    }
}

static void bench() {
    Engine e; e.prepare(FS); defaults(e);
    double secs; Buf line = bassLine(secs);
    Buf in; for (int k = 0; k < 3; ++k) in.insert(in.end(), line.begin(), line.end());
    const auto t0 = std::chrono::steady_clock::now();
    const Buf out = run(e, in);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("%.2f%% of one core (48 kHz)\n", 100.0 * sec / (double(in.size()) / FS));
}

static void demo(const char* path) {
    Engine e; double secs; const Buf line = bassLine(secs);
    Buf all;
    struct S { std::vector<std::pair<int, float>> set; };
    const S cases[] = {{{{CabOn, 0.f}, {Mix, 0.f}, {AGain, 0.2f}, {Comp, 0.f}}}, {{}}, {{{Mix, 0.f}}}, {{{Mix, 1.f}}}, {{{Mix, 0.5f}, {BGain, 0.9f}, {Volume, 0.75f}}},
                       {{{SpkSize, 3.f}, {SpkCount, 0.f}, {Mix, 0.1f}}}, {{{SpkSize, 0.f}, {SpkCount, 2.f}, {Mix, 0.6f}}}};
    for (const S& s : cases) {
        e.prepare(FS); defaults(e); for (auto [id, v] : s.set) e.setParam(id, v);
        const Buf out = run(e, line);
        all.insert(all.end(), out.begin(), out.end());
    }
    wav(path, all);
    printf("%.1f s, peak %.1f dBFS\n", double(all.size()) / FS, peakDb(all));
}

// the tuner against plucked notes of known pitch (some deliberately off), at two sample rates
static void tunerTest() {
    Tuner t;
    printf("   note  true Hz   offset   heard Hz   reads            error\n");
    const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (double rate : {44100.0, 48000.0, 96000.0})
        for (auto [midi, off] : {std::pair{23, 0.0}, {28, 0.0}, {28, -12.0}, {33, 7.0}, {40, 0.0}, {43, 23.0}, {52, -4.0}, {60, 0.0}, {67, 31.0}}) {
            const double hz = 440.0 * std::pow(2.0, (midi - 69 + off / 100.0) / 12.0);
            std::vector<float> b(8192, 0.f);
            for (std::size_t i = 0; i < b.size(); ++i) {
                const double tt = double(i) / rate; double s = 0;
                for (int h = 1; h <= 12; ++h) s += std::sin(2 * kPi * hz * h * tt + 0.7 * h) * (h == 2 ? 1.6 : 1.0) / h * std::exp(-tt * (1.0 + 0.5 * h));       // a loud 2nd harmonic
                b[i] = float(0.2 * s);
            }
            const auto r = t.listen(b.data(), int(b.size()), rate);
            if (rate != 48000.0 && midi != 23 && midi != 67) continue;
            printf("   %s%d   %7.2f   %+5.0f c   %7.2f   %s%d %+6.1f c   %+5.1f c   (%.0f Hz rate)%s\n", names[midi % 12], midi / 12 - 1, hz, off, r.hz, names[((r.midi % 12) + 12) % 12], r.midi / 12 - 1,
                   double(r.cents), r.heard ? 1200.0 * std::log2(r.hz / hz) : 0.0, rate, r.heard ? "" : "  NOT HEARD");
        }
    std::vector<float> quiet(8192, 0.f);
    printf("   silence: %s\n", t.listen(quiet.data(), 8192, 48000.0).heard ? "HEARD SOMETHING" : "nothing (right)");
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "tuner")) { tunerTest(); return 0; }
    if (argc > 1 && !std::strcmp(argv[1], "bench")) bench();
    else if (argc > 2 && !std::strcmp(argv[1], "demo")) demo(argv[2]);
    else measure();
    return 0;
}
