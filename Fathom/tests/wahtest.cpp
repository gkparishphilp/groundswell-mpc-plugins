// Checks Fathom 1.6's wah voices and foot shapes. From plugins/Fathom:
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/wahtest.cpp -o tests/build/wahtest && tests/build/wahtest
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define private public          // the test reads the filters' positions
#include "../src/Fathom.cpp"
#undef private

static int failures = 0;
static void check(bool ok, const char* f, ...)
{
    std::printf(ok ? "PASS  " : "FAIL  "); va_list a; va_start(a, f); std::vprintf(f, a); va_end(a); std::printf("\n");
    failures += !ok;
}
static double gainDb(int voice, float cutoff, float reso, double hz)
{
    FilterSlot s; s.setSampleRate(44100); s.type = kWah; s.voice = voice; s.set(cutoff, reso);
    double re = 0, im = 0; const int N = 22050;
    for (int i = 0; i < 2 * N; ++i)
    {
        const double w = 2 * M_PI * hz * i / 44100; const float y = s.process((float)std::sin(w));
        if (i >= N) { re += y * std::sin(w); im += y * std::cos(w); }
    }
    return 20 * std::log10(2 * std::hypot(re, im) / N + 1e-9);
}
// Render a sine or held chord through a program with timed changes; returns the left channel.
struct Pc { double t; int p; float v; };
static std::vector<float> run(Fathom& p, double sec, double sr, std::vector<Pc> pcs, bool chord, double bpm = 120)
{
    std::vector<float> out; std::vector<float> l(64), r(64); size_t k = 0;
    for (int n = 0; n < (int)(sec * sr); n += 64)
    {
        while (k < pcs.size() && pcs[k].t <= n / sr) { p.set(pcs[k].p, pcs[k].v); ++k; }
        for (int i = 0; i < 64; ++i)
        {
            double x = 0; const double t = (n + i) / sr;
            if (chord) for (double f : {110.0, 220.0, 330.0, 440.0, 660.0, 880.0, 1320.0, 1760.0}) x += 0.06 * std::sin(2 * M_PI * f * t);
            else x = 0.3 * std::sin(2 * M_PI * 220 * t);
            l[i] = r[i] = (float)x;
        }
        float* io[2] = {l.data(), r.data()}; mpc::ProcessContext c;
        c.inputs = io; c.outputs = io; c.numInputs = c.numOutputs = 2; c.numFrames = 64; c.sampleRate = sr;
        c.transport.bpm = bpm; c.transport.playing = true; c.transport.ppqValid = true; c.transport.ppqPos = n / sr * bpm / 60;
        p.process(c); out.insert(out.end(), l.begin(), l.end());
    }
    return out;
}
static float bend(const std::vector<float>& x, size_t a, size_t b)
{
    float m = 0; for (size_t i = std::max<size_t>(a, 2); i < b; ++i) m = std::max(m, std::fabs(x[i] - 2 * x[i - 1] + x[i - 2])); return m;
}
static void defaults(Fathom& p, double sr) { p.prepare(sr, 64); for (int i = 0; i < p.numParams(); ++i) p.set(i, p.param(i).def); }

int main()
{
    const char* names[] = {"Fathom", "Vintage", "Modern", "Bass"};
    for (int v = 1; v < 4; ++v)
        for (int toe = 0; toe < 2; ++toe)
        {
            const float fc = std::exp2(toe ? kWahVoices[v].hi : kWahVoices[v].lo);
            double best = -99, at = 0;
            for (double h = 60; h < 9000; h *= 1.02) { const double g = gainDb(v, fc, 0.6f, h); if (g > best) { best = g; at = h; } }
            double a = at, b = at; while (gainDb(v, fc, 0.6f, a) > best - 3.01) a /= 1.005; while (gainDb(v, fc, 0.6f, b) > best - 3.01) b *= 1.005;
            const double low = gainDb(v, fc, 0.6f, 60);
            check(std::fabs(std::log2(at / fc)) < 0.15 && best > 3 && best < 13, "%-7s %s: peak at %4.0f Hz, %+.1f dB, Q %.1f; 60 Hz at %+.1f dB",
                  names[v], toe ? "toe " : "heel", at, best, at / (b - a), low);
            if (v == 3) check(low > -4, "        and the lows stay");
        }
    for (int v = 1; v < 4; ++v)     // the stops hold however hard it is pushed
    {
        Fathom p; defaults(p, 44100); p.set(kWahVoice, (float)v); p.set(kBreathe, 0); p.set(kFolA, 0); p.set(kLfoA, 4); p.set(kFolLfo, 0); p.set(kLfoRate, syncPos(7)); p.set(kSpread, 0); p.reset();
        p.set(kLfoSync, 0); p.set(kLfoRate, 0.6f); p.reset();       // 1.3 Hz
        float lo = 99, hi = 0;
        for (int i = 0; i < 2000; ++i) { run(p, 0.0014, 44100, {}, true); lo = std::min(lo, p.octA_[0]); hi = std::max(hi, p.octA_[0]); }
        check(lo >= kWahVoices[v].lo - 0.01f && hi <= kWahVoices[v].hi + 0.01f && hi - lo > 1.8f, "%-7s pushed +-4 octaves stays %.0f .. %.0f Hz", names[v], std::exp2(lo), std::exp2(hi));
    }
    for (int s = kFoot; s <= kFunk; ++s)
    {
        float step = 0, lo = 9, hi = -9, prev = lfoShape(s, 1.0 - 1e-4);
        for (int i = 0; i < 10000; ++i) { const float y = lfoShape(s, i / 10000.0); step = std::max(step, std::fabs(y - prev)); lo = std::min(lo, y); hi = std::max(hi, y); prev = y; }
        check(step < 0.01f && lo > -1.001f && hi < 1.001f && lfoShape(s, 0) < -0.99f, "%-8s closed on the downbeat, no jumps, %.1f .. %.1f", shapeNames()[(size_t)s].c_str(), lo, hi);
    }
    for (int pat = 0; pat < 3; ++pat)
    {
        bool ok = true; for (int i = 0; i < 8; ++i) ok = ok && std::fabs(lfoShape(kToeToe + pat, i / 8.0) - (2 * kFootSteps[pat][i] - 1)) < 0.001f;
        check(ok, "%-8s is where it should be on every eighth", shapeNames()[(size_t)(kToeToe + pat)].c_str());
    }
    {   // changing a voice, type or routing under a steady tone: against the same tone switched as one hard edge
        struct Ch { const char* what; int p; float from, to; };
        for (const Ch& c : {Ch{"Fathom to Vintage", kWahVoice, 0, 1}, Ch{"Vintage to Modern", kWahVoice, 1, 2}, Ch{"Modern to Bass", kWahVoice, 2, 3}, Ch{"Bass to Fathom", kWahVoice, 3, 0},
                            Ch{"A Type Wah to Notch", kAType, 0, 4}, Ch{"B Type Off to Lowpass", kBType, 0, 2}, Ch{"Series to Parallel", kRouting, 0, 1}})
        {
            Fathom p; defaults(p, 44100); p.set(kBreathe, 0); p.set(kFolA, 0); p.set(kLfoA, 0); p.set(kAFreq, 900); p.set(kDrive, 0); if (c.p == kRouting) p.set(kBType, 2);
            p.set(c.p, c.from); p.reset();
            const auto o = run(p, 2, 44100, {{1, c.p, c.to}}, false);
            const float at = bend(o, 44000, 47000);
            check(at < 0.006f, "%s: no click (sharpest corner %.1f dBFS)", c.what, 20 * std::log10(at));
        }
    }
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (int v = 1; v < 4; ++v)
        {
            Fathom p; defaults(p, sr); p.set(kWahVoice, (float)v); p.set(kARes, 100); p.set(kBType, 1); p.set(kBRes, 100); p.set(kLfoShape, kFunk); p.set(kLfoRate, 1); p.set(kLfoA, 4); p.set(kLfoB, 4); p.set(kFolReso, 100); p.reset();
            auto o = run(p, 3, sr, {}, true); float pk = 0; bool fin = true; for (float x : o) { pk = std::max(pk, std::fabs(x)); fin = fin && std::isfinite(x); }
            check(fin && pk <= 1.0f, "%.0f Hz %-7s at its wildest: finite, peak %.2f", sr, names[v], pk);
        }
    // Warble: how far the pitch of a steady 1 kHz tone moves, from the times it crosses zero
    for (double sr : {44100.0, 96000.0})
        for (float w : {0.0f, 35.0f, 50.0f, 100.0f})
        {
            Fathom p; defaults(p, sr); p.set(kMix, 0); p.set(kWarble, w); p.reset();
            std::vector<float> l(64), r(64); std::vector<double> z; double last = 0; float worst = 0, y1 = 0, y2 = 0, pk = 0;
            const int N = (int)(20 * sr);
            for (int n = 0; n < N; n += 64)
            {
                for (int i = 0; i < 64; ++i) l[i] = r[i] = 0.5f * (float)std::sin(2 * M_PI * std::fmod(1000.0 * (n + i) / sr, 1.0));
                float* io[2] = {l.data(), r.data()}; mpc::ProcessContext c; c.inputs = io; c.outputs = io; c.numInputs = c.numOutputs = 2; c.numFrames = 64; c.sampleRate = sr; p.process(c);
                for (int i = 0; i < 64; ++i)
                {
                    if (n > sr) { if (last < 0 && l[i] >= 0) z.push_back(n + i - l[i] / (l[i] - last)); worst = std::max(worst, std::fabs(l[i] - 2 * y1 + y2)); pk = std::max(pk, std::fabs(l[i])); }
                    y2 = y1; y1 = last = l[i];
                }
            }
            double lo = 0, hi = 0, sq = 0; int m = 0;
            for (size_t k = 50; k < z.size(); k += 10) { const double ct = 1200 * std::log2(50 * sr / (z[k] - z[k - 50]) / 1000.0); lo = std::min(lo, ct); hi = std::max(hi, ct); sq += ct * ct; ++m; }
            const float smooth = 0.5f * std::pow((float)(2 * M_PI * 1000 / sr), 2.0f);
            check(w == 0 ? hi - lo < 0.01 : hi - lo > 3 && hi < 60 && lo > -60 && worst < 1.15f * smooth && pk < 0.505f,
                  "Warble %3.0f %% at %.0f: %+.1f to %+.1f cents (rms %.1f), corner %.2fx a plain tone's", (double)w, sr, lo, hi, std::sqrt(sq / m), worst / smooth);
        }
    {   // turned up and down while playing, and off again leaves no delay
        Fathom p; defaults(p, 44100); p.set(kMix, 0); p.reset();
        const auto o = run(p, 8, 44100, {{1, kWarble, 100}, {3, kWarble, 0}, {5, kWarble, 60}, {5.5, kWarble, 0}}, false);
        const float steady = bend(o, 20000, 40000), moving = bend(o, 44000, 300000);
        check(moving < 1.2f * steady, "turning Warble up and down: corner %.2fx the plain tone's", moving / steady);
        check(p.tape_.delay == 0.0f, "back at 0 there is no delay left");
    }
    std::printf("%d failures\n", failures); return failures != 0;
}
