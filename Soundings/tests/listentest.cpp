// Soundings' test: are the filters right up to the top, is it silent about doing nothing, does Learn find and undo a
// known fault, do Tame, Dyn, Auto Level, Listen, Before and the places do what they say, does any switch click, is it
// stable and cheap? Also renders a demo.
//
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/listentest.cpp -o tests/build/listentest
//   tests/build/listentest          (run from plugins/Soundings)
#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>
#include <memory>

#define private public
#define protected public
#include "../src/Soundings.cpp"
#undef private
#undef protected

typedef std::vector<float> V;
struct St { V l, r; };
static double SR = 44100.0;
static int failures = 0;
static char msg[300];
static void check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }
static unsigned g_rs = 1;
static float rnd() { g_rs = g_rs * 1664525u + 1013904223u; return (float)(g_rs >> 8) / 8388608.0f - 1.0f; }

static const char* p_name(int t) { static Soundings s; return s.param(kTarget).choices[(size_t)t].c_str(); }
static std::unique_ptr<Soundings> fresh(std::function<void(Soundings&)> set = nullptr)
{
    std::unique_ptr<Soundings> p(new Soundings());
    p->prepare(SR, 512);
    if (set) { set(*p); p->reset(); }
    return p;
}
static St run(Soundings& p, const St& x, int block = 128, std::function<void(size_t)> at = nullptr)
{
    St o{V(x.l.size()), V(x.l.size())};
    for (size_t i = 0; i < x.l.size(); i += (size_t)block)
    {
        if (at) at(i);
        mpc::ProcessContext c;
        const float* in[2] = {&x.l[i], &x.r[i]};
        float* out[2] = {&o.l[i], &o.r[i]};
        c.inputs = in; c.outputs = out; c.numInputs = c.numOutputs = 2;
        c.numFrames = (int)std::min((size_t)block, x.l.size() - i);
        c.sampleRate = SR; c.transport.valid = c.transport.playing = true; c.transport.bpm = 120;
        p.process(c);
    }
    return o;
}
static double level(const V& x, double a = 0.3, double b = 1.0)
{
    double s = 0; const size_t i0 = (size_t)(a * x.size()), i1 = (size_t)(b * x.size());
    for (size_t i = i0; i < i1; ++i) s += x[i] * x[i];
    return 10 * std::log10(s / (i1 - i0) + 1e-20);
}
static double tone(const V& x, double f)
{
    std::complex<double> z = 0; double w = 0; const size_t a = x.size() / 2;
    for (size_t i = a; i < x.size(); ++i) { const double h = 0.5 - 0.5 * std::cos(2 * kPiD * (i - a) / (x.size() - a)); z += (double)x[i] * h * std::polar(1.0, -2 * kPiD * f * i / SR); w += h; }
    return 20 * std::log10(2 * std::abs(z) / w + 1e-15);
}
static V sine(double f, float g, double s) { V x((size_t)(s * SR)); for (size_t i = 0; i < x.size(); ++i) x[i] = g * (float)std::sin(2 * kPiD * f * i / SR); return x; }
static V pink(double s, float g)
{
    V x((size_t)(s * SR)); double b[6] = {};
    for (float& v : x)
    {
        const double w = rnd();
        b[0] = .99886 * b[0] + w * .0555179; b[1] = .99332 * b[1] + w * .0750759; b[2] = .969 * b[2] + w * .153852;
        b[3] = .8665 * b[3] + w * .3104856; b[4] = .55 * b[4] + w * .5329522; b[5] = -.7616 * b[5] - w * .016898;
        v = g * 0.11f * (float)(b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + w * .5362);
    }
    return x;
}
static V through(const V& x, const Coef& c) { std::vector<double> d(x.begin(), x.end()); Section s; s.jump(c); s.run(d.data(), (int)d.size(), 0); return V(d.begin(), d.end()); }
// A small band: kick, snare, hats, bass and a pad, in stereo.
static St music(double s)
{
    St o{V((size_t)(s * SR)), V((size_t)(s * SR))};
    const double beat = SR * 0.5; double pb = 0, pad[8] = {};
    const double roots[4] = {55, 43.65, 65.41, 49}, chord[4] = {4, 4.7568, 5.9932, 8};
    float hp = 0;
    for (size_t i = 0; i < o.l.size(); ++i)
    {
        const double b = i / beat; const int k = (int)b, e = (int)(b * 2);
        const double t = (b - k) * 0.5, te = (b * 2 - e) * 0.25, root = roots[(k / 4) % 4];
        const double kick = (k % 2 == 0) ? 0.5 * std::sin(2 * kPiD * (48 * t + 3.2 * (1 - std::exp(-t * 32)))) * std::exp(-t * 8) : 0;
        const float n = rnd(), h = n - hp; hp = n;
        const double sn = (k % 2 == 1) ? (0.16 * n + 0.18 * std::sin(2 * kPiD * 190 * t)) * std::exp(-t * 16) : 0;
        pb += root / SR; pb -= (int)pb;
        const double bass = 0.16 * (2 * pb - 1) * std::exp(-te * 4);
        double L = kick + sn + bass + 0.04 * h * std::exp(-te * 45), R = L;
        for (int c = 0; c < 8; ++c) { pad[c] += root * chord[c % 4] * (c < 4 ? 1.002 : 0.998) / SR; pad[c] -= (int)pad[c]; (c < 4 ? L : R) += 0.028 * (2 * pad[c] - 1); }
        o.l[i] = (float)(0.7 * L); o.r[i] = (float)(0.7 * R);
    }
    return o;
}
static void wav(const char* path, const St& x)
{
    std::FILE* f = std::fopen(path, "wb"); if (!f) return;
    const uint32_t n = (uint32_t)x.l.size() * 4, sr = (uint32_t)SR, br = sr * 4, a = 36 + n, sz = 16; const uint16_t pcm = 1, ch = 2, al = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&a, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&sz, 4, 1, f); std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&al, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&n, 4, 1, f);
    for (size_t i = 0; i < x.l.size(); ++i) for (float v : {x.l[i], x.r[i]}) { const int16_t s = (int16_t)std::lround(mpc::clamp(v, -1.0f, 1.0f) * 32767); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

int main()
{
    std::printf("== 1. Filters ==\n");
    for (double sr : {44100.0, 48000.0, 96000.0})
    {
        SR = sr; double worst = 0; bool stable = true;
        for (double f0 : {30.0, 200.0, 1000.0, 5000.0, 10000.0, 16000.0})
            for (double g : {-15.0, -4.0, 4.0, 15.0})
                for (double q : {0.3, 0.7071, 2.0, 12.0})
                {
                    const Coef c = bell(2 * kPiD * f0 / SR, g, q);
                    stable = stable && std::fabs(c.a2) < 1 && std::fabs(c.a1) < 1 + c.a2;
                    for (double f = 20; f < 16000; f *= 1.06)
                    { const double s = std::sin(kPiD * f / SR); worst = std::max(worst, std::fabs(10 * std::log10(c.mag2(s * s) / analogBell2(f / f0, std::pow(10, g / 40), q)))); }
                }
        std::snprintf(msg, sizeof(msg), "%.0f Hz: every bell from 30 Hz to 16 kHz, +-15 dB, is within %.1f dB of the analogue curve, and stable", sr, worst);
        check(stable && worst < 1.8, msg);
    }
    SR = 44100;
    {
        auto p = fresh([](Soundings& s) { s.set(kAutoLevel, 0); s.set(kLowCut, 200); s.set(kSlope, 1); s.set(kFreq2, 1000); s.set(kGain2, 9); s.set(kHighFreq, 6000); s.set(kHighGain, -6); });
        auto at = [&](double f) { return tone(run(*p, {sine(f, 0.1f, 1), sine(f, 0.1f, 1)}).l, f) + 20; };
        const double a = at(100), b = at(1000), c = at(14000);
        std::snprintf(msg, sizeof(msg), "through the plugin: %.1f dB an octave under a 24 dB Low Cut, %+.1f at a +9 bell, %+.1f above a -6 shelf", a, b, c);
        check(std::fabs(a + 24) < 1.5 && std::fabs(b - 9) < 0.3 && std::fabs(c + 6) < 0.6, msg);
    }
    const St song = music(8);
    {
        auto p = fresh(); const St o = run(*p, song);
        check(o.l == song.l && o.r == song.r, "a new Soundings gives back exactly what goes in, with no delay");
    }

    std::printf("\n== 2. Learn ==\n");
    {
        // The same pink noise with and without a fault: what Learn does about the fault is the difference.
        const V x = pink(10, 0.25f);
        const V y = through(through(x, bell(2 * kPiD * 300 / SR, 9, 1.2)), bell(2 * kPiD * 3000 / SR, -9, 1.2));
        for (int t : {(int)kSmooth, (int)kMix, (int)kDrums})
        {
            auto fix = [&](const V& in, double hz) {
                auto p = fresh([&](Soundings& s) { s.set(kAutoLevel, 0); s.set(kTarget, (float)t); s.set(kAmount, 100); });
                p->set(kLearn, 1); run(*p, {in, in});
                if (p->getBool(kLearn)) return -99.0;
                double h = 1; const double s = std::sin(kPiD * hz / SR);
                for (const Band& b : p->match_) if (b.s.on) h *= b.s.c.mag2(s * s);
                return 10 * std::log10(h);
            };
            const double lo = fix(y, 300) - fix(x, 300), hi = fix(y, 3000) - fix(x, 3000);
            std::snprintf(msg, sizeof(msg), "%s: a 9 dB bump at 300 Hz is turned %+.1f dB, a 9 dB hole at 3 kHz %+.1f dB", p_name(t), lo, hi);
            check(lo < -2.5 && lo > -10 && hi > 2.0 && hi < 10, msg);
        }
        auto p = fresh(); p->set(kLearn, 1); run(*p, {V(44100 * 10), V(44100 * 10)});
        check(p->getBool(kLearn) && p->get(kHeard0) == kNotHeard, "silence teaches it nothing: it keeps waiting");
        p->set(kLearn, 0); run(*p, song); check(p->get(kHeard0) == kNotHeard, "and turned off without having heard anything, it changes nothing");
        p->set(kLearn, 1); run(*p, song); p->set(kLearn, 0); run(*p, {V(512), V(512)});
        const float h = p->get(kHeard0 + 5);
        bool kept = h != kNotHeard; for (int k = 0; k < p->numPrograms(); ++k) { p->setProgram(k); kept = kept && p->get(kHeard0 + 5) == h; }
        check(kept, "trying every program leaves what it heard alone");
        // a saved project
        std::vector<float> was; for (int i = 0; i < kHeard; ++i) was.push_back(p->get(kHeard0 + i));
        bool saved = !p->param(kLearn).saved && !p->param(kListen).saved && !p->param(kBefore).saved;
        for (int i = 0; i < kHeard; ++i) saved = saved && p->param(kHeard0 + i).saved;
        check(saved, "what it heard is saved with the song; Learn, Listen and Before never load switched on");
        bool sane = true;
        for (int t = 0; t < kNumTargets; ++t) { float c[kHeard]; correction(was.data(), t, c); for (float v : c) sane = sane && v >= -10.01f && v <= 7.01f; }
        check(sane, "no target ever asks for more than +7 or -10 dB");
    }

    std::printf("\n== 3. Tame, Dyn and Auto Level ==\n");
    {
        const V n = pink(4, 0.15f); V y = n, chord((size_t)(4 * SR));
        for (size_t i = 0; i < y.size(); ++i) y[i] += 0.15f * (float)std::sin(2 * kPiD * 2600 * i / SR);
        for (double f : {130.8, 164.8, 196.0, 261.6}) { double ph = 0; for (float& v : chord) { ph += f / SR; ph -= (int)ph; v += (float)(0.1 * (2 * ph - 1)); } }
        auto p = fresh([](Soundings& s) { s.set(kAutoLevel, 0); s.set(kTameAmt, 60); });
        const double ring = tone(run(*p, {y, y}).l, 2600) - tone(y, 2600); p->reset();
        const double plain = level(run(*p, {n, n}).l) - level(n); p->reset();
        const double ch = level(run(*p, {chord, chord}).l) - level(chord);
        std::snprintf(msg, sizeof(msg), "Tame 60: a ringing 2.6 kHz comes down %.1f dB; noise moves %+.2f dB and a saw chord %+.2f dB", -ring, plain, ch);
        check(ring < -5 && std::fabs(plain) < 0.3 && std::fabs(ch) < 0.5, msg);

        V ess = through(pink(6, 0.12f), lowPass(2 * kPiD * 2500 / SR, 0.7)), s((size_t)(6 * SR));
        for (float& v : s) v = 0.25f * rnd();
        s = through(through(s, highPass(2 * kPiD * 6000 / SR, 0.7)), highPass(2 * kPiD * 6000 / SR, 0.7));
        V mix = ess; for (size_t i = 0; i < mix.size(); ++i) if (std::fmod(i / SR, 1.0) > 0.85) mix[i] += s[i];
        auto q = fresh([](Soundings& z) { z.set(kAutoLevel, 0); z.set(kTameAmt, 70); z.set(kTameFocus, 3); });
        const V o = run(*q, {mix, mix}).l;
        auto seg = [&](const V& v, double a, double b) { double e = 0; for (size_t i = (size_t)(a * SR); i < (size_t)(b * SR); ++i) e += v[i] * v[i]; return 10 * std::log10(e); };
        const double es = seg(o, 4.88, 4.98) - seg(mix, 4.88, 4.98), ow = seg(o, 4.3, 4.8) - seg(mix, 4.3, 4.8);
        std::snprintf(msg, sizeof(msg), "Ess: each S comes down %.1f dB, the sound between them %+.2f dB", -es, ow);
        check(es < -6.0 && std::fabs(ow) < 0.5, msg);

        auto d = fresh([](Soundings& z) { z.set(kAutoLevel, 0); z.set(kFreq3, 3000); z.set(kDyn3, -10); });
        V t = sine(3000, 0.05f, 6); for (size_t i = 0; i < t.size(); ++i) if ((int)(i / SR * 2) % 4 == 3) t[i] *= 6;
        const V u = run(*d, {t, t}).l; const double qt = seg(u, 5.2, 5.4) - seg(t, 5.2, 5.4), ld = seg(u, 5.6, 5.7) - seg(t, 5.6, 5.7);
        std::snprintf(msg, sizeof(msg), "Dyn -10: %+.1f dB while quiet, %+.1f dB when that range gets loud", qt, ld);
        check(std::fabs(qt) < 0.5 && ld < -4, msg);

        double worst = 0; const St mus = music(8);
        auto loud = [&](const St& v) { Analyser a; a.prepare(SR); const size_t h = v.l.size() / 2; a.run(&v.l[h], &v.r[h], (int)h); float b[kBands], e = 0; a.take(b, (int)h); auto w = fresh(); for (int i = 0; i < kBands; ++i) e += b[i] * w->weight_[i]; return powDb(e); };
        const float was = loud(mus);
        for (auto f : std::vector<std::function<void(Soundings&)>>{[](Soundings& z) { z.set(kLowGain, 12); }, [](Soundings& z) { z.set(kGain2, 12); z.set(kQ2, 0.4f); }, [](Soundings& z) { z.set(kAir, 100); }, [](Soundings& z) { z.set(kHighCut, 2000); }, [](Soundings& z) { z.set(kHighGain, 15); z.set(kHighFreq, 2000); }})
        { auto a = fresh(f); worst = std::max(worst, (double)std::fabs(loud(run(*a, mus)) - was)); }
        std::snprintf(msg, sizeof(msg), "Auto Level: after five big changes the loudness is within %.1f dB of what it was", worst);
        check(worst < 1.5, msg);
        auto b = fresh([](Soundings& z) { z.set(kGain2, 12); z.set(kLowGain, 9); });
        run(*b, mus); b->set(kBefore, 1); const St bf = run(*b, mus); double diff = 0;
        for (size_t i = 4410; i < bf.l.size(); ++i) diff = std::max(diff, (double)std::fabs(bf.l[i] - mus.l[i]));
        check(diff < 1e-5, "Before gives the untouched sound");
    }

    std::printf("\n== 4. Listen, places, width ==\n");
    {
        auto at = [&](std::function<void(Soundings&)> f, double hz, bool sides) {
            auto p = fresh([&](Soundings& s) { s.set(kAutoLevel, 0); f(s); });
            V a = sine(hz, 0.1f, 1), b = a; if (sides) for (float& v : b) v = -v;
            return tone(run(*p, {a, b}).l, hz) + 20;
        };
        auto lis = [](Soundings& s) { s.set(kListen, 1); s.set(kListenTo, kTo2); s.set(kQ2, 2); };
        std::snprintf(msg, sizeof(msg), "Listen to Mid 2: %.1f dB at its 1 kHz, %.1f at 100 Hz, %.1f at 8 kHz", at(lis, 1000, false), at(lis, 100, false), at(lis, 8000, false));
        check(at(lis, 1000, false) > -0.5 && at(lis, 100, false) < -20 && at(lis, 8000, false) < -18, msg);
        auto mid = [](Soundings& s) { s.set(kGain2, 9); s.set(kPlace2, 1); }; auto sid = [](Soundings& s) { s.set(kGain2, 9); s.set(kPlace2, 2); };
        check(std::fabs(at(mid, 1000, false) - 9) < 0.2 && std::fabs(at(mid, 1000, true)) < 0.1 && std::fabs(at(sid, 1000, true) - 9) < 0.2 && std::fabs(at(sid, 1000, false)) < 0.1,
              "a band in the Middle leaves the sides alone, and the other way round");
        auto mb = [](Soundings& s) { s.set(kMonoBass, 150); }; auto w0 = [](Soundings& s) { s.set(kWidth, 0); };
        check(at(mb, 50, true) < -15 && at(mb, 1000, true) > -0.5 && std::fabs(at(mb, 50, false)) < 0.1 && at(w0, 1000, true) < -100, "Mono Bass and Width 0 take away only the sides");
    }

    std::printf("\n== 5. Clicks, stability, other rates ==\n");
    {
        struct Sw { const char* name; int id; float from, to; int also; float av; };
        const Sw sw[] = {{"Low Cut on", kLowCut, 20, 120, -1, 0}, {"Low Cut off", kLowCut, 120, 20, -1, 0}, {"Slope", kSlope, 0, 1, kLowCut, 150}, {"High Cut on", kHighCut, 20000, 2000, -1, 0}, {"High Cut off", kHighCut, 2000, 20000, -1, 0},
                         {"Low Gain", kLowGain, 0, 12, -1, 0}, {"Gain 1", kGain1, 12, 0, -1, 0}, {"Freq 1", kFreq1, 100, 5000, kGain1, 12}, {"Place 1", kPlace1, 0, 2, kGain1, 12}, {"Place 1 back", kPlace1, 2, 0, kGain1, 12},
                         {"Mono Bass", kMonoBass, 20, 300, -1, 0}, {"Width", kWidth, 0, 200, -1, 0}, {"Tame on", kTameAmt, 0, 100, -1, 0}, {"Tame off", kTameAmt, 100, 0, -1, 0}, {"Tame Focus", kTameFocus, 0, 3, kTameAmt, 100}, {"Listen", kListen, 0, 1, kListenTo, 0},
                         {"Before", kBefore, 0, 1, kLowGain, 9}, {"Auto Level", kAutoLevel, 1, 0, kLowGain, 12}, {"Dyn", kDyn1, 0, 12, -1, 0}, {"Air", kAir, 0, 100, -1, 0}, {"Display", kDisplay, 1, 0, -1, 0}, {"Output", kOutput, 0, 6, -1, 0}};
        double worst = 0; const char* which = "";
        const V a = sine(196, 0.2f, 2), b = sine(196, 0.1f, 2);
        for (const Sw& w : sw)
            for (int shift : {0, 64, 128, 192})
            {
                auto p = fresh([&](Soundings& s) { if (w.also >= 0) s.set(w.also, w.av); s.set(w.id, w.from); });
                const size_t cut = 44032 + (size_t)shift;
                const St o = run(*p, {a, b}, 64, [&](size_t i) { if (i == cut) p->set(w.id, w.to); });
                for (const V* c : {&o.l, &o.r})
                {
                    auto d2 = [&](size_t i) { return (double)std::fabs((*c)[i] - 2 * (*c)[i - 1] + (*c)[i - 2]); };
                    double here = 0, near = 1e-5;
                    for (size_t i = cut - 10; i < cut + 8000; ++i) here = std::max(here, d2(i));
                    for (size_t i = cut - 9000; i < cut - 100; ++i) near = std::max(near, d2(i));
                    for (size_t i = cut + 22000; i < cut + 30000; ++i) near = std::max(near, d2(i));
                    if (here / near > worst) { worst = here / near; which = w.name; }
                }
            }
        std::snprintf(msg, sizeof(msg), "changing any control at once makes no click (sharpest corner %.1f x the sound's own: %s)", worst, which);
        check(worst < 4.0, msg);
        for (double sr : {44100.0, 48000.0, 96000.0})
        {
            SR = sr; bool ok = true; unsigned seed = 9;
            auto p = fresh(); St n{V((size_t)(6 * SR)), V((size_t)(6 * SR))}; for (float& v : n.l) v = rnd(); for (float& v : n.r) v = rnd();
            const St o = run(*p, n, 96, [&](size_t i) { if (i % 9600 == 0) for (int k = 1; k < kSpec0; ++k) { seed = seed * 1664525u + 1013904223u; p->setNormalised(k, (float)(seed >> 8) / 16777216.0f); } });
            for (float v : o.l) ok = ok && std::isfinite(v) && std::fabs(v) < 3000;     // three +15 dB bells on one spot is +45
            auto q = fresh([](Soundings& s) { for (int i = 1; i < kHeard0; ++i) s.set(i, s.param(i).max); s.set(kFreq1, 200); s.set(kFreq2, 1000); s.set(kBefore, 0); s.set(kListen, 0); });
            for (float v : run(*q, n).r) ok = ok && std::isfinite(v) && std::fabs(v) < 3000;
            std::snprintf(msg, sizeof(msg), "%.0f Hz: random settings ten times a second, and everything at its top, on full noise: finite", sr);
            check(ok, msg);
        }
        SR = 44100;
    }

    std::printf("\n== 6. The screen and the programs ==\n");
    {
        auto p = fresh([](Soundings& s) { s.set(kGain2, 12); s.set(kAutoLevel, 0); });
        run(*p, {sine(1000, 0.03f, 2), sine(1000, 0.03f, 2)});
        int top = 0; for (int i = 0; i < kBands; ++i) if (p->get(kSpec0 + i) > p->get(kSpec0 + top)) top = i;
        std::snprintf(msg, sizeof(msg), "a 1 kHz tone stands in column %d of 31 (18 is 1 kHz), where the curve reads %+.1f dB", top + 1, (p->get(kCurve0 + 17) - 0.5f) * 30);
        check(top == 17 && std::fabs(p->get(kCurve0 + 17) * 30 - 27) < 1.0, msg);
        p->set(kDisplay, 0); run(*p, song); bool off = true; for (int i = 0; i < kBands; ++i) off = off && p->get(kSpec0 + i) == 0 && std::fabs(p->get(kCurve0 + i) - 0.5f) < 0.02f;
        check(off, "Display off clears it");
        const double dry = level(song.l, 0.5); int bad = 0;
        for (int k = 0; k < p->numPrograms(); ++k)
        {
            auto q = fresh(); q->setProgram(k); q->reset(); const St o = run(*q, song); double pk = 0; for (float v : o.l) pk = std::max(pk, (double)std::fabs(v));
            const double d = level(o.l, 0.5) - dry; const std::string nm = q->programs_[(size_t)k].name;
            if (pk > 1.0 || std::fabs(d) > (nm.compare(0, 2, "FX") == 0 || nm.compare(0, 4, "BASS") == 0 ? 9 : 5)) { ++bad; std::printf("  %-26s %+.1f dB, peak %.2f\n", nm.c_str(), d, pk); }
        }
        std::snprintf(msg, sizeof(msg), "all %d programs stay near the level of the music and under full scale", p->numPrograms());
        check(bad == 0, msg);
    }

    std::printf("\n== 7. CPU ==\n");
    {
        const St x = music(20);
        auto cpu = [&](const char* name, std::function<void(Soundings&)> f) {
            auto p = fresh(f); const auto t = std::chrono::steady_clock::now(); run(*p, x);
            const double c = 100 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 20;
            std::printf("  %-34s %.3f%% of one desktop core\n", name, c); return c;
        };
        auto heard = [](Soundings& p) { for (int i = 0; i < kHeard; ++i) p.set(kHeard0 + i, -20.0f - 2 * i + (i % 3) * 4); p.set(kTarget, kMix); };
        cpu("flat, no screen, no Auto Level", [](Soundings& p) { p.set(kDisplay, 0); p.set(kAutoLevel, 0); });
        cpu("flat", nullptr);
        cpu("five bands", [](Soundings& p) { for (int i : {(int)kLowGain, (int)kGain1, (int)kGain2, (int)kGain3, (int)kHighGain}) p.set(i, 3); });
        cpu("after Learn", heard);
        cpu("Tame", [](Soundings& p) { p.set(kTameAmt, 50); });
        const double all = cpu("everything", [&](Soundings& p) { heard(p); p.set(kTameAmt, 50); p.set(kSlope, 1); p.set(kLowCut, 60); p.set(kHighCut, 15000); p.set(kAir, 50); p.set(kLowGain, 3); p.set(kHighGain, 3); p.set(kMonoBass, 100); for (int i = 0; i < 3; ++i) { p.set(kGain1 + 4 * i, 3); p.set(kDyn1 + 4 * i, -6); } });
        check(all < 1.2, "everything at once is under 1.2% of a desktop core");
    }

    // Demo: a dull, boomy, ringing recording; the same after Learn; with Tame; then a few programs on the clean one.
    {
        St bad = music(8), demo;
        for (V* c : {&bad.l, &bad.r}) { *c = through(through(through(*c, bell(2 * kPiD * 260 / SR, 9, 1)), highShelf(2 * kPiD * 4000 / SR, -9, 0.7)), bell(2 * kPiD * 1850 / SR, 14, 14)); for (float& v : *c) v *= 0.6f; }
        auto add = [&](const St& o, const char* what) { std::printf("  %5.1f s  %s\n", demo.l.size() / SR, what); demo.l.insert(demo.l.end(), o.l.begin(), o.l.end()); demo.r.insert(demo.r.end(), o.r.begin(), o.r.end()); };
        std::printf("\n== Demo ==\n");
        add(bad, "a dull, boomy recording with a ring in it");
        auto p = fresh([](Soundings& s) { s.set(kTarget, kMix); s.set(kAmount, 90); s.set(kLearn, 1); });
        run(*p, bad); add(run(*p, bad), "after Learn: Full Mix, Amount 90");
        p->set(kTameAmt, 70); p->set(kAir, 20); add(run(*p, bad), "with Tame 70 and a little Air");
        for (const char* n : {"Flat", "MIX Loud Smile", "MIX Dark Room", "DRUM Live Hits", "FX Radio Next Door"})
            for (int k = 0; k < p->numPrograms(); ++k) if (p->programs_[(size_t)k].name == n) { auto q = fresh(); q->setProgram(k); q->reset(); add(run(*q, song), n); }
        wav("build/soundings-demo.wav", demo);
    }
    std::printf("\n%s: %d failure(s)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures != 0;
}
