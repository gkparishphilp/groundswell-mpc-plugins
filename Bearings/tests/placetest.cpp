// placetest - does Bearings put the sound where it says, and move it the way it says?
//
// Includes the plugin source with `private` defined away, so it can read where each emitter is instead of
// guessing from the audio, then checks the audio as well: levels round the head, interaural delay, front / back
// and height colour, distance cues, Width, a flat band split, song-locked paths, Fly-by and Doppler, hits, the
// travelling echo, the globe's meters, every program, and the CPU cost.
//
//   clang++ -std=c++17 -O2 -I../../../framework -o build/placetest placetest.cpp && build/placetest

#define private public
#include "../src/Bearings.cpp"
#undef private

#include "dsp/noise.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
static void check(bool ok, const std::string& what)
{
    ++checks;
    std::printf("    %s  %s\n", ok ? "OK  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
static std::string fmt(const char* f, double a, double b = 0.0, double c = 0.0)
{
    char buf[256]; std::snprintf(buf, sizeof(buf), f, a, b, c); return buf;
}

constexpr double kSr = 44100.0;

struct Rig
{
    std::unique_ptr<Bearings> p{ new Bearings() };
    double ppq = 0.0, bpm = 120.0;
    bool playing = false;
    int block = 128;

    Rig() { p->prepare(kSr, 512); }
    void set(int i, float v) { p->set(i, v); }
    void neutral()   // in front at 1 m, still, mono, dry room, no Doppler, no echo
    {
        set(kPath, kFixed); set(kAzimuth, 0); set(kDistance, 1.0f); set(kHeight, 0); set(kWidth, 0);
        set(kRoom, 0); set(kDoppler, 0); set(kGlide, 5); set(kMix, 100); set(kOutput, 0); set(kEcho, 0);
        p->reset();
    }
    // Run `in` through the plugin (to both inputs, or `inR` to the right); returns L and R.
    void run(const std::vector<float>& in, std::vector<float>& L, std::vector<float>& R,
             const std::vector<float>* inR = nullptr)
    {
        const size_t n = in.size();
        L.assign(n, 0.0f); R.assign(n, 0.0f);
        std::vector<float> a(512), b(512);
        for (size_t pos = 0; pos < n; pos += (size_t)block)
        {
            const int frames = (int)std::min((size_t)block, n - pos);
            for (int i = 0; i < frames; ++i)
            {
                a[(size_t)i] = in[pos + (size_t)i];
                b[(size_t)i] = inR != nullptr ? (*inR)[pos + (size_t)i] : in[pos + (size_t)i];
            }
            const float* ins[2] = { a.data(), b.data() };
            float* outs[2] = { a.data(), b.data() };   // in place, like the MPC
            mpc::ProcessContext ctx;
            ctx.inputs = ins; ctx.outputs = outs; ctx.numInputs = 2; ctx.numOutputs = 2;
            ctx.numFrames = frames; ctx.sampleRate = kSr;
            ctx.transport.valid = true; ctx.transport.tempoValid = true; ctx.transport.bpm = bpm;
            ctx.transport.playing = playing; ctx.transport.ppqValid = playing; ctx.transport.ppqPos = ppq;
            p->process(ctx);
            for (int i = 0; i < frames; ++i) { L[pos + (size_t)i] = a[(size_t)i]; R[pos + (size_t)i] = b[(size_t)i]; }
            if (playing) ppq += frames / kSr * bpm / 60.0;
        }
    }
    void silence(double secs) { std::vector<float> L, R; run(std::vector<float>((size_t)(secs * kSr), 0.0f), L, R); }
    void until(double targetPpq) { silence((targetPpq - ppq) * 60.0 / bpm); }
    float az(int e = 0) const { return std::atan2(p->em_[e].dir.x, p->em_[e].dir.f) * 180.0f / (float)M_PI; }
    float el(int e = 0) const { return std::asin(clamp(p->em_[e].dir.y, -1.0f, 1.0f)) * 180.0f / (float)M_PI; }
    float dist(int e = 0) const { return p->em_[e].r; }
};

static std::vector<float> sine(double hz, double secs, float amp = 0.5f)
{
    std::vector<float> v((size_t)(secs * kSr));
    for (size_t i = 0; i < v.size(); ++i) v[i] = amp * (float)std::sin(2.0 * M_PI * hz * (double)i / kSr);
    return v;
}
static std::vector<float> noise(double secs, float amp = 0.3f, uint32_t seed = 7)
{
    Xorshift32 r(seed);
    std::vector<float> v((size_t)(secs * kSr));
    for (float& x : v) x = amp * r.nextBipolar();
    return v;
}
// Pink-ish noise (Paul Kellet's economy filter): closer to music than white noise for level checks.
static std::vector<float> pink(double secs, float amp = 0.3f, uint32_t seed = 3)
{
    Xorshift32 r(seed);
    std::vector<float> v((size_t)(secs * kSr));
    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f;
    for (float& x : v)
    {
        const float w = r.nextBipolar();
        b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
        x = amp * 0.33f * (b0 + b1 + b2 + w * 0.1848f);
    }
    return v;
}
static double rmsDb(const std::vector<float>& v, size_t from, size_t to)
{
    double s = 0.0; to = std::min(to, v.size());
    for (size_t i = from; i < to; ++i) s += (double)v[i] * v[i];
    return 10.0 * std::log10(s / (double)(to - from) + 1e-30);
}
static double powDb(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to)   // both ears
{
    double s = 0.0; to = std::min(to, a.size());
    for (size_t i = from; i < to; ++i) s += 0.5 * ((double)a[i] * a[i] + (double)b[i] * b[i]);
    return 10.0 * std::log10(s / (double)(to - from) + 1e-30);
}
// Lag (in samples) at which R best matches L: positive = R is later.
static int bestLag(const std::vector<float>& L, const std::vector<float>& R, size_t from, size_t to, int maxLag)
{
    int best = 0; double bestV = -1e30;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        double s = 0.0;
        for (size_t i = from; i < to; ++i) s += (double)L[i] * R[(size_t)((long)i + lag)];
        if (s > bestV) { bestV = s; best = lag; }
    }
    return best;
}
// Energy in a band (2nd-order band-pass, Q 4), dB.
static double bandDb(const std::vector<float>& v, double hz, size_t from, size_t to = (size_t)-1)
{
    Biquad bp; bp.setCoeffs(BiquadCoeffs::bandpass(kSr, (float)hz, 4.0f));
    double s = 0.0; to = std::min(to, v.size());
    for (size_t i = 0; i < to; ++i) { const float y = bp.process(v[i]); if (i >= from) s += (double)y * y; }
    return 10.0 * std::log10(s + 1e-30);
}
// Largest deviation of a tone's instantaneous frequency from `hz`, as a ratio, from zero crossings.
static double maxDeviation(const std::vector<float>& v, size_t from, size_t to, double hz)
{
    double worst = 0.0, last = -1.0;
    to = std::min(to, v.size());
    for (size_t i = from + 1; i < to; ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f)
        {
            const double t = (double)(i - 1) + v[i - 1] / (v[i - 1] - v[i]);
            if (last >= 0.0) worst = std::max(worst, std::fabs(kSr / (t - last) / hz - 1.0));
            last = t;
        }
    return worst;
}

int main()
{
    std::vector<float> L, R;
    const size_t a = 22050, b = 44100;   // the second half of a 1 s render

    std::printf("Centre: a source in front at 1 m comes out at the level it went in\n");
    {
        Rig r; r.neutral();
        const auto in = sine(1000.0, 1.0);
        r.run(in, L, R);
        const double inDb = rmsDb(in, a, b), lDb = rmsDb(L, a, b), rDb = rmsDb(R, a, b);
        check(std::fabs(lDb - inDb) < 0.5 && std::fabs(rDb - inDb) < 0.5,
              fmt("1 kHz: L %+.2f dB, R %+.2f dB against the input", lDb - inDb, rDb - inDb));
        for (float k : { 0.0f, 100.0f })
        {
            Rig q; q.neutral(); q.set(kIntensity, k); q.p->reset();
            const auto nz = pink(1.0);
            q.run(nz, L, R);
            check(std::fabs(powDb(L, R, a, b) - rmsDb(nz, a, b)) < 1.0,
                  fmt("Intensity %.0f: pink noise level %+.2f dB", k, powDb(L, R, a, b) - rmsDb(nz, a, b)));
        }
    }

    std::printf("Round the head: the level stays steady, the side is louder at the near ear and later at the far\n");
    {
        const auto in = pink(1.0);
        double lo = 99.0, hi = -99.0;
        for (float az : { 0.0f, 45.0f, 90.0f, 135.0f, 180.0f, -90.0f })
        {
            Rig r; r.neutral(); r.set(kAzimuth, az); r.p->reset(); r.run(in, L, R);
            const double d = powDb(L, R, a, b) - rmsDb(in, a, b);
            lo = std::min(lo, d); hi = std::max(hi, d);
        }
        check(hi - lo < 2.5, fmt("pink noise, both ears together stay within %.1f dB (%+.1f .. %+.1f)", hi - lo, lo, hi));

        Rig r; r.neutral(); r.set(kAzimuth, 90); r.p->reset(); r.run(in, L, R);
        const double ild = rmsDb(R, a, b) - rmsDb(L, a, b);
        check(ild > 6.0 && ild < 20.0, fmt("R 90: the right ear is %.1f dB louder", ild));
        const int lag = bestLag(R, L, a, 40000, 80);
        const double want = woodworthSeconds(1.0f) * 1.48 * kSr;
        check(std::fabs(lag - want) <= 3.0, fmt("and the left ear hears it %.0f samples later (model %.0f)", lag, want));

        Rig m; m.neutral(); m.set(kAzimuth, 90); m.set(kMonoSafe, 1); m.p->reset(); m.run(in, L, R);
        check(bestLag(R, L, a, 40000, 80) == 0, "Mono Safe: no interaural delay");
        check(!m.p->em_[0].src[0].taps, "Mono Safe: no ear echoes");

        Rig q; q.neutral(); q.set(kAzimuth, -90); q.p->reset(); q.run(in, L, R);
        const double ild2 = rmsDb(L, a, b) - rmsDb(R, a, b);
        check(std::fabs(ild2 - ild) < 0.3, fmt("L 90 mirrors it (%.1f dB)", ild2));
    }

    std::printf("Front and back, up and down: the colour tells them apart\n");
    {
        const auto in = noise(1.0);
        Rig f; f.neutral(); f.run(in, L, R);
        const double fHi = bandDb(L, 6000.0, a), fLo = bandDb(L, 500.0, a), fPres = bandDb(L, 3200.0, a);
        Rig k; k.neutral(); k.set(kAzimuth, 180); k.p->reset(); k.run(in, L, R);
        const double bHi = bandDb(L, 6000.0, a), bLo = bandDb(L, 500.0, a), bPres = bandDb(L, 3200.0, a);
        check(fHi - bHi > 3.0, fmt("behind is %.1f dB darker at 6 kHz", fHi - bHi));
        check(std::fabs(fLo - bLo) < 1.5, fmt("but within %.1f dB at 500 Hz", std::fabs(fLo - bLo)));
        check(fPres - bPres > 2.0, fmt("in front has %.1f dB more presence at 3.2 kHz", fPres - bPres));
        Rig u; u.neutral(); u.set(kHeight, 60); u.p->reset(); u.run(in, L, R);
        const double uHi = bandDb(L, 8000.0, a), fH8 = bandDb(R, 8000.0, a);
        Rig d; d.neutral(); d.set(kHeight, -60); d.p->reset(); d.run(in, L, R);
        const double dHi = bandDb(L, 8000.0, a);
        check(uHi - dHi > 3.0, fmt("Up 60 is %.1f dB brighter at 8 kHz than Down 60", uHi - dHi));
        (void)fH8;
        Rig z; z.neutral(); z.set(kIntensity, 0); z.p->reset(); z.run(in, L, R);
        const double zPres = bandDb(L, 3200.0, a);
        Rig zb; zb.neutral(); zb.set(kIntensity, 0); zb.set(kAzimuth, 180); zb.p->reset(); zb.run(in, L, R);
        check(zPres - bandDb(L, 3200.0, a) < fPres - bPres - 1.0, "Intensity 0 makes the difference smaller");
    }

    std::printf("Distance: far away is quieter, duller, later and wetter; up close is louder and wider\n");
    {
        const auto in = noise(1.0);
        Rig n; n.neutral(); n.set(kDepth, 100); n.p->reset(); n.run(in, L, R);
        const double nDb = rmsDb(L, a, b), n300 = bandDb(L, 300.0, a), nHi = bandDb(L, 8000.0, a), nLo = bandDb(L, 300.0, a);
        Rig f; f.neutral(); f.set(kDepth, 100); f.set(kDistance, 10); f.p->reset(); f.run(in, L, R);
        const double f300 = bandDb(L, 300.0, a), fHi = bandDb(L, 8000.0, a), fLo = bandDb(L, 300.0, a);
        check(std::fabs((n300 - f300) - 20.0) < 1.5, fmt("10 m is %.1f dB quieter than 1 m at Depth 100 (300 Hz, below the air)", n300 - f300));
        check((nHi - fHi) - (nLo - fLo) > 8.0, fmt("the highs fall %.1f dB more than the lows", (nHi - fHi) - (nLo - fLo)));
        Rig c; c.neutral(); c.set(kDepth, 100); c.set(kDistance, 0.2f); c.p->reset(); c.run(in, L, R);
        check(std::fabs((rmsDb(L, a, b) - nDb) - 6.0) < 1.5, fmt("0.2 m is %.1f dB louder", rmsDb(L, a, b) - nDb));
        Rig d0; d0.neutral(); d0.set(kDepth, 0); d0.set(kDistance, 10); d0.p->reset(); d0.run(in, L, R);
        check(std::fabs(rmsDb(L, a, b) - nDb) < 0.5, "Depth 0: distance leaves the level alone");

        auto ildAt = [&](float dist)
        {
            Rig s; s.neutral(); s.set(kAzimuth, 90); s.set(kDistance, dist); s.p->reset(); s.run(in, L, R);
            return rmsDb(R, a, b) - rmsDb(L, a, b);
        };
        const double ild1 = ildAt(1.0f), ild03 = ildAt(0.3f);
        check(ild03 > ild1 + 3.0, fmt("at the side, 0.3 m has %.1f dB between the ears, 1 m %.1f dB", ild03, ild1));

        // Propagation: at Doppler 100 sound from 10 m arrives r / 343 s later.
        std::vector<float> click((size_t)(0.2 * kSr), 0.0f); click[1000] = 1.0f;
        Rig p; p.neutral(); p.set(kDoppler, 100); p.set(kDistance, 10); p.set(kDepth, 0); p.set(kIntensity, 0);
        p.p->reset(); p.run(click, L, R);
        size_t pk = 0; for (size_t i = 0; i < L.size(); ++i) if (std::fabs(L[i]) > std::fabs(L[pk])) pk = i;
        const double ms = (double)(pk - 1000) / kSr * 1000.0;
        check(std::fabs(ms - 29.2) < 1.0, fmt("10 m at Doppler 100 arrives %.1f ms late (29.2 ms)", ms));

        auto roomShare = [&](float dist)
        {
            Rig dry; dry.neutral(); dry.set(kDistance, dist); dry.set(kDepth, 0); dry.p->reset(); dry.run(in, L, R);
            const double dryDb = rmsDb(L, a, b);
            Rig wet; wet.neutral(); wet.set(kDistance, dist); wet.set(kDepth, 0); wet.set(kRoom, 60); wet.p->reset(); wet.run(in, L, R);
            return rmsDb(L, a, b) - dryDb;
        };
        const double nearRoom = roomShare(0.3f), farRoom = roomShare(8.0f);
        check(farRoom > nearRoom + 0.4 && nearRoom > 0.5, fmt("Room adds %.1f dB close, %.1f dB far (Depth 0)", nearRoom, farRoom));
    }

    std::printf("Width: stereo stays stereo, a centred sound keeps its level\n");
    {
        const auto left = noise(1.0, 0.3f, 11);
        const std::vector<float> zero(left.size(), 0.0f);
        Rig w; w.neutral(); w.set(kWidth, 100); w.p->reset(); w.run(left, L, R, &zero);
        const double lean = rmsDb(L, a, b) - rmsDb(R, a, b);
        check(lean > 3.0, fmt("Width 100: the left input leans %.1f dB left", lean));
        Rig m; m.neutral(); m.set(kWidth, 0); m.p->reset(); m.run(left, L, R, &zero);
        check(std::fabs(rmsDb(L, a, b) - rmsDb(R, a, b)) < 0.2, "Width 0: summed to one point in the middle");
        const auto mono = noise(1.0);
        Rig w0; w0.neutral(); w0.run(mono, L, R);
        const double l0 = powDb(L, R, a, b);
        Rig w1; w1.neutral(); w1.set(kWidth, 100); w1.p->reset(); w1.run(mono, L, R);
        check(std::fabs(powDb(L, R, a, b) - l0) < 1.5, fmt("a mono source at Width 100 is %+.2f dB", powDb(L, R, a, b) - l0));
    }

    std::printf("Split: with nothing moving, three bands add back up flat\n");
    {
        const auto in = noise(1.5);
        for (float width : { 0.0f, 50.0f })
        {
            Rig x; x.neutral(); x.set(kWidth, width); x.p->reset(); x.run(in, L, R);
            std::vector<float> whole = L;
            Rig y; y.neutral(); y.set(kWidth, width); y.set(kSplit, 1); y.p->reset(); y.run(in, L, R);
            double worst = 0.0, worstHz = 0.0;
            for (double hz : { 60.0, 120.0, 200.0, 350.0, 700.0, 1400.0, 2500.0, 4000.0, 8000.0, 14000.0 })
            {
                const double d = bandDb(L, hz, a) - bandDb(whole, hz, a);
                if (std::fabs(d) > std::fabs(worst)) { worst = d; worstHz = hz; }
            }
            check(std::fabs(worst) < 0.5, fmt("Width %.0f: largest difference %+.2f dB at %.0f Hz", width, worst, worstHz));
        }
    }

    std::printf("Paths: a synced orbit is where the song position says\n");
    {
        auto orbit = [](Rig& g) { g.neutral(); g.set(kPath, kOrbit); g.set(kRate, syncPos(4)); g.set(kReach, 0);
                                  g.p->reset(); g.playing = true; };
        Rig r; orbit(r);
        r.until(1.0); const float a1 = r.az();
        r.until(2.0); const float a2 = r.az();
        r.until(3.0); const float a3 = r.az();
        check(std::fabs(a1 - 90.0f) < 2.0f, fmt("beat 2: %+.1f degrees (right)", a1));
        check(std::fabs(std::fabs(a2) - 180.0f) < 2.0f, fmt("beat 3: %+.1f degrees (behind)", a2));
        check(std::fabs(a3 + 90.0f) < 2.0f, fmt("beat 4: %+.1f degrees (left)", a3));
        check(std::fabs(r.dist() - 1.0f) < 0.01f, fmt("Reach 0 keeps it at %.2f m", r.dist()));

        Rig c; orbit(c); c.set(kDirection, 1); c.until(1.0);
        check(std::fabs(c.az() + 90.0f) < 2.0f, "Counter goes left first");

        Rig late; orbit(late); late.ppq = 8.0; late.until(9.0);
        check(std::fabs(late.az() - a1) < 1.0f, fmt("started two bars late, beat 2 is still %+.1f", late.az()));
        Rig ph; orbit(ph); ph.set(kPhase, 120); ph.until(1.0);
        check(std::fabs(wrap180(ph.az() - 210.0f)) < 2.0f, fmt("Phase 120: %+.1f degrees (expected -150)", ph.az()));

        Rig s32; orbit(s32); s32.block = 32; s32.until(1.3);
        Rig s512; orbit(s512); s512.block = 512; s512.until(1.3);
        check(std::fabs(s32.az() - s512.az()) < 0.5f, fmt("blocks of 32 and 512 agree (%+.2f, %+.2f)", s32.az(), s512.az()));

        Rig t; orbit(t); t.set(kTilt, 30); t.until(1.0);
        const float eR = t.el(); t.until(3.0);
        check(std::fabs(eR - 30.0f) < 1.5f && std::fabs(t.el() + 30.0f) < 1.5f,
              fmt("Tilt 30: up %.1f on the right, %.1f on the left", eR, t.el()));

        Rig e; orbit(e); e.set(kReach, 100); e.until(0.0001);
        const float dFront = e.dist(); e.until(1.0);
        check(dFront < 0.3f && e.dist() > 3.5f, fmt("Reach 100: %.2f m in front, %.2f m at the side", dFront, e.dist()));

        Rig p; p.neutral(); p.set(kPath, kPendulum); p.set(kRate, syncPos(4)); p.set(kSweep, 100); p.set(kReach, 0);
        p.p->reset(); p.playing = true;
        float most = 0.0f;
        for (int k = 1; k <= 16; ++k) { p.until(k * 0.25); most = std::max(most, std::fabs(p.az())); }
        check(most > 170.0f, fmt("Pendulum at Sweep 100 swings round to %.0f degrees", most));

        Rig td; td.neutral(); td.set(kPath, kTide); td.set(kRate, syncPos(4)); td.set(kReach, 100); td.set(kDistance, 2.0f);
        td.p->reset(); td.playing = true; td.until(2.0);
        check(std::fabs(td.az()) < 0.5f && td.dist() > 7.5f, fmt("Tide at half a bar: %+.1f degrees, %.1f m", td.az(), td.dist()));
    }

    std::printf("Fly-by: passes along a line, nearest at Distance, and Doppler bends the pitch on the way\n");
    {
        Rig f; f.neutral(); f.set(kPath, kFlyBy); f.set(kRate, syncPos(4)); f.set(kSweep, 100); f.set(kDistance, 1.5f);
        f.p->reset(); f.playing = true;
        f.until(0.0001); const float a0 = f.az(), d0 = f.dist();
        f.until(1.0);   const float a1 = f.az(), d1 = f.dist();
        f.until(2.0);   const float a2 = f.az();
        check(a0 < -75.0f && d0 > 8.0f, fmt("starts far off to the left (%+.0f degrees, %.1f m)", a0, d0));
        check(std::fabs(a1) < 8.0f && std::fabs(d1 - 1.5f) < 0.05f, fmt("passes in front at %.2f m (%+.1f degrees: Glide lags a fast pass)", d1, a1));
        check(a2 > 75.0f, fmt("and ends far off to the right (%+.0f degrees)", a2));

        const auto tone = sine(1000.0, 4.0);
        Rig d; d.neutral(); d.set(kPath, kFlyBy); d.set(kRate, syncPos(4)); d.set(kSweep, 100); d.set(kDistance, 1.5f);
        d.set(kDoppler, 100); d.set(kDepth, 0); d.set(kIntensity, 0); d.set(kMonoSafe, 1); d.p->reset(); d.playing = true;
        d.run(tone, L, R);
        const double dev = maxDeviation(L, 4410, L.size(), 1000.0);
        check(dev > 0.015 && dev < 0.05, fmt("Doppler 100: the pitch bends up to %.2f %%", dev * 100.0));
        Rig o; o.neutral(); o.set(kPath, kOrbit); o.set(kRate, syncPos(4)); o.set(kReach, 0); o.set(kDoppler, 100);
        o.set(kDepth, 0); o.set(kMonoSafe, 1); o.p->reset(); o.playing = true;
        o.run(tone, L, R);
        const double devO = maxDeviation(L, 4410, L.size(), 1000.0);
        check(devO < 0.004, fmt("an orbit at a steady distance bends it only %.2f %% (no Doppler)", devO * 100.0));
    }

    std::printf("Hits: Step moves a set angle per hit, Scatter jumps somewhere new\n");
    {
        std::vector<float> clicks((size_t)(2.0 * kSr), 0.0f);   // clicks every 250 ms
        for (int k = 0; k < 8; ++k)
            for (int i = 0; i < 200; ++i)
                clicks[(size_t)(k * 11025 + 2000 + i)] = 0.8f * (float)std::exp(-i / 30.0) * ((i & 1) ? 1.0f : -1.0f);
        Rig s; s.neutral(); s.set(kPath, kStep); s.set(kStepAngle, 90); s.set(kReach, 0); s.p->reset();
        s.run(std::vector<float>(clicks.begin(), clicks.begin() + 6000), L, R);
        check(std::fabs(s.az() - 90.0f) < 2.0f, fmt("one step: %+.1f degrees (right)", s.az()));
        s.run(std::vector<float>(clicks.begin() + 6000, clicks.begin() + 11025 + 6000), L, R);
        check(s.p->hits_ == 2, fmt("2 clicks counted as %.0f hits", (double)s.p->hits_));
        check(std::fabs(std::fabs(s.az()) - 180.0f) < 2.0f, fmt("two steps: %+.1f degrees (behind)", s.az()));

        Rig sc; sc.neutral(); sc.set(kPath, kScatter); sc.set(kSweep, 100); sc.set(kReach, 100); sc.p->reset();
        float lastAz = 999.0f; int moved = 0; bool inside = true;
        for (int k = 0; k < 8; ++k)
        {
            sc.run(std::vector<float>(clicks.begin() + k * 11025, clicks.begin() + (k + 1) * 11025), L, R);
            if (std::fabs(wrap180(sc.az() - lastAz)) > 3.0f) ++moved;
            lastAz = sc.az();
            inside = inside && sc.dist() >= kMinDist && sc.dist() <= kMaxDist;
        }
        check(moved >= 7, fmt("Scatter landed somewhere new %.0f times in 8 hits", moved));
        check(inside, "and stayed between 0.2 and 10 m");

        // Scatter at the shortest Glide and Doppler 100: each jump is slew-limited.
        std::vector<float> mix = sine(1000.0, 3.0);
        for (int k = 0; k < 10; ++k) for (int i = 0; i < 100; ++i) mix[(size_t)(k * 13000 + 3000 + i)] += 0.9f;
        Rig sd; sd.neutral(); sd.set(kPath, kScatter); sd.set(kSweep, 100); sd.set(kReach, 100); sd.set(kDepth, 0);
        sd.set(kDoppler, 100); sd.set(kGlide, 5); sd.set(kHitSens, 90); sd.set(kMonoSafe, 1); sd.set(kIntensity, 0);
        sd.p->reset(); sd.run(mix, L, R);
        double worst = 0.0;
        for (int k = 0; k < 10; ++k)   // after each click, which arrives up to 29 ms late
            worst = std::max(worst, maxDeviation(L, (size_t)(k * 13000 + 4500), (size_t)(k * 13000 + 12900), 1000.0));
        check(sd.p->hits_ >= 8, fmt("Scatter took %.0f hits", (double)sd.p->hits_));
        check(worst < 0.05, fmt("and no jump bent the pitch more than %.2f %%", worst * 100.0));
    }

    std::printf("Echo: each repeat comes back from a new direction, darker\n");
    {
        std::vector<float> click((size_t)(1.0 * kSr), 0.0f);
        for (int i = 0; i < 64; ++i) click[(size_t)(100 + i)] = 0.8f * (float)std::exp(-i / 8.0) * ((i & 1) ? 1.0f : -1.0f);
        auto win = [&](const std::vector<float>& v, double ms) { const size_t c = (size_t)(ms * 0.001 * kSr) + 100;
                                                                 return rmsDb(v, c - 200, c + 1600); };
        Rig e; e.neutral(); e.set(kEcho, 100); e.set(kEchoSync, 0); e.set(kEchoTime, 200); e.set(kFeedback, 80);
        e.set(kEchoStep, 90); e.set(kDamping, 30); e.p->reset(); e.run(click, L, R);
        const double l1 = win(L, 200), r1 = win(R, 200), l2 = win(L, 400), r2 = win(R, 400), l3 = win(L, 600), r3 = win(R, 600);
        check(r1 - l1 > 4.0, fmt("Step R 90: the first repeat is on the right (%+.1f dB R-L)", r1 - l1));
        check(std::fabs(r2 - l2) < 2.0, fmt("the second behind, in the middle (%+.1f dB)", r2 - l2));
        check(l3 - r3 > 4.0, fmt("the third on the left (%+.1f dB L-R)", l3 - r3));
        const double h1 = bandDb(R, 6000.0, 8820 - 200, 8820 + 1600), h3 = bandDb(L, 6000.0, 26460 - 200, 26460 + 1600);
        check(h1 - h3 > 3.0, fmt("and later repeats are darker (6 kHz %.1f dB down by the third)", h1 - h3));

        Rig z; z.neutral(); z.set(kEcho, 100); z.set(kEchoSync, 0); z.set(kEchoTime, 200); z.set(kFeedback, 80);
        z.set(kEchoStep, 0); z.p->reset(); z.run(click, L, R);
        check(std::fabs(win(L, 400) - win(R, 400)) < 0.5, "Step None: the repeats stay in front");

        Rig s; s.neutral(); s.set(kEcho, 100); s.set(kEchoDiv, kE4); s.set(kFeedback, 50); s.p->reset(); s.run(click, L, R);
        check(win(L, 500) - win(L, 300) > 20.0, "Echo Div 1/4 at 120 bpm: the repeat is at 500 ms");

        Rig o; o.neutral(); o.set(kEcho, 100); o.set(kFeedback, 50); o.p->reset(); o.run(click, L, R);
        o.set(kEcho, 0); o.silence(6.0);
        check(o.p->echoTail_ == 0.0f && o.p->echoT_ == 0.0f, "Echo 0: the loop dies away and switches off");

        // Duck: a steady loud input pulls the echoes down. The echo's share is the output minus the dry render.
        const auto loud = noise(2.0, 0.5f);
        auto echoShare = [&](float duck)
        {
            Rig x; x.neutral(); x.p->reset(); x.run(loud, L, R);
            const double dry = std::pow(10.0, rmsDb(L, 44100, 88200) / 10.0);
            Rig y; y.neutral(); y.set(kEcho, 100); y.set(kEchoStep, 90); y.set(kFeedback, 0); y.set(kEchoDuck, duck);
            y.p->reset(); y.run(loud, L, R);
            return 10.0 * std::log10(std::fabs(std::pow(10.0, rmsDb(L, 44100, 88200) / 10.0) - dry) + 1e-30);
        };
        const double e0 = echoShare(0.0f), e1 = echoShare(100.0f);
        check(e0 - e1 > 10.0, fmt("Echo Duck 100: the echoes %.1f dB lower under a loud input", e0 - e1));
    }

    std::printf("Display: the globe's dot meters light one row, in the right place\n");
    {
        auto lit = [](Rig& g, int& row, float& val)
        {
            int n = 0; row = -1; val = 0.0f;
            for (int k = 0; k < kDotRows; ++k) if (g.p->get(kDot0 + k) > 0.0f) { ++n; row = k; val = g.p->get(kDot0 + k); }
            return n;
        };
        int row; float val;
        Rig f; f.neutral(); f.set(kDistance, 10); f.p->reset(); f.silence(0.1);
        check(lit(f, row, val) == 1 && row == 0 && std::fabs(val - 16.0f / 32.0f) < 0.04f,
              fmt("10 m in front: row %.0f (top), column value %.2f (middle)", row, val));
        Rig k; k.neutral(); k.set(kDistance, 10); k.set(kAzimuth, 180); k.p->reset(); k.silence(0.1);
        check(lit(k, row, val) == 1 && row == kDotRows - 1, fmt("10 m behind: row %.0f (bottom)", row));
        Rig r; r.neutral(); r.set(kDistance, 10); r.set(kAzimuth, 90); r.p->reset(); r.silence(0.1);
        check(lit(r, row, val) == 1 && std::fabs(val - 1.0f) < 1e-4f && (row == 7 || row == 8),
              fmt("10 m right: the last column, middle row (%.0f)", row));
        Rig c; c.neutral(); c.set(kDistance, 0.2f); c.set(kAzimuth, -90); c.p->reset(); c.silence(0.1);
        check(lit(c, row, val) == 1 && val < 0.5f && val > 0.25f, fmt("0.2 m left: just left of the head (%.2f)", val));
        check(std::fabs(c.p->get(kAzNow) + 90.0f) < 1.0f && std::fabs(c.p->get(kDistNow) - 0.2f) < 0.02f, "Az Now and Dist Now");
    }

    std::printf("Programs: every one is finite, audible and under full scale\n");
    {
        const auto inL = noise(3.0, 0.35f, 5), inR = noise(3.0, 0.35f, 6);
        Bearings probe;
        for (int pr = 0; pr < probe.numPrograms(); ++pr)
        {
            Rig r; r.p->setProgram(pr); r.p->reset(); r.playing = true;
            r.run(inL, L, R, &inR);
            double peak = 0.0; bool finite = true;
            for (size_t i = 0; i < L.size(); ++i)
            {
                finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]);
                peak = std::max(peak, (double)std::max(std::fabs(L[i]), std::fabs(R[i])));
            }
            const double lvl = std::max(rmsDb(L, a, L.size()), rmsDb(R, a, R.size()));
            check(finite && peak < 1.0 && lvl > -33.0,
                  std::string(r.p->programName(pr)) + fmt(": peak %.2f, level %.1f dB", peak, lvl));
        }
    }

    // ---------------------------------------------------------------------------------------------- Bearings 2.1
    // A click shows as a jump in the second difference of a slow tone.
    auto rough = [](const std::vector<float>& v, double t0, double t1)
    {
        double w = 0.0;
        for (size_t i = (size_t)(t0 * kSr) + 2; i < std::min((size_t)(t1 * kSr), v.size()); ++i)
            w = std::max(w, (double)std::fabs(v[i] - 2.0f * v[i - 1] + v[i - 2]));
        return w;
    };
    auto join = [](std::vector<float>& a, const std::vector<float>& b) { a.insert(a.end(), b.begin(), b.end()); };

    std::printf("Speakers: a listener in front of two speakers hears the sides again\n");
    {
        // Each ear gets the near speaker, and the far one later and duller: the head model at its natural setting.
        auto listen = [&](const std::vector<float>& sl, const std::vector<float>& sr, float deg, std::vector<float>& el, std::vector<float>& er)
        {
            const Vec3 d = dirFrom(deg, 0.0f);
            EarTarget n, f; headEar(n, d, 1.0f, (float)kSr, 0, 0, false, false); headEar(f, d, -1.0f, (float)kSr, 0, 0, false, false);
            const float tk = (kHeadA / kSound) * (float)kSr, a1 = (1.0f - tk) / (1.0f + tk);
            el.assign(sl.size(), 0.0f); er = el;
            auto add = [&](const std::vector<float>& s, const EarTarget& t, std::vector<float>& ear)
            {
                float x1 = 0, y1 = 0;
                for (size_t i = 40; i < s.size(); ++i)
                {
                    const int k = (int)t.itd; const float fr = t.itd - (float)k;
                    const float x = s[i - (size_t)k] * (1 - fr) + s[i - (size_t)k - 1] * fr;
                    const float y = t.b0 * x + t.b1 * x1 - a1 * y1; x1 = x; y1 = y; ear[i] += y;
                }
            };
            add(sl, n, el); add(sr, f, el); add(sr, n, er); add(sl, f, er);
        };
        const auto in = pink(2.0);
        const char* names[] = { "Speakers", "Small" };
        for (int mode = 1; mode <= 2; ++mode)
        {
            const float deg = mode == 1 ? 30.0f : 10.0f;
            double ild[2];
            for (int on = 0; on < 2; ++on)
            {
                Rig r; r.neutral(); r.set(kAzimuth, 90); r.set(kListen, on ? mode : 0); r.p->reset();
                std::vector<float> el, er; r.run(in, L, R); listen(L, R, deg, el, er);
                double s = 0; for (double hz : { 400.0, 600.0, 900.0, 1300.0, 2000.0, 3000.0 }) s += (bandDb(er, hz, a) - bandDb(el, hz, a)) / 6.0;
                ild[on] = s;
            }
            check(ild[1] > ild[0] + 3.0, std::string(names[mode - 1]) + fmt(": a sound at the right is %.1f dB louder in the right ear (%.1f dB without)", ild[1], ild[0]));
            Rig c; c.neutral(); c.run(in, L, R); const double phones = powDb(L, R, a, L.size());
            c.set(kListen, mode); c.p->reset(); c.run(in, L, R);
            check(std::fabs(powDb(L, R, a, L.size()) - phones) < 2.0, std::string(names[mode - 1]) + fmt(": a centred sound changes by %.1f dB", powDb(L, R, a, L.size()) - phones));
            Rig s; s.neutral(); s.set(kAzimuth, 90); s.run(in, L, R); const double sp = powDb(L, R, a, L.size());
            s.set(kListen, mode); s.p->reset(); s.run(in, L, R);
            check(std::fabs(powDb(L, R, a, L.size()) - sp) < 4.5, std::string(names[mode - 1]) + fmt(": a sound at the side changes by %.1f dB", powDb(L, R, a, L.size()) - sp));
        }
        Rig r; r.neutral(); r.set(kAzimuth, 60); r.p->reset();
        std::vector<float> all;
        for (int mode : { 0, 1, 2, 0 }) { r.set(kListen, mode); r.run(sine(220, 0.4), L, R); join(all, R); }
        check(rough(all, 0.38, 1.6) < 2.5 * rough(all, 0.1, 0.38), "changing over makes no click");
    }

    std::printf("Places: walls, tails and what the sound comes through\n");
    {
        double rt[bearings::kNumPlaces], tone[bearings::kNumPlaces], lvl[bearings::kNumPlaces];
        const auto pk = pink(3.0);
        for (int pl = 0; pl < bearings::kNumPlaces; ++pl)
        {
            Rig r; r.neutral(); r.set(kPlace, pl); r.set(kRoom, 40); r.p->reset();
            auto in = noise(0.5, 0.4f); in.resize((size_t)(9.0 * kSr), 0.0f);
            r.run(in, L, R);
            const double e0 = powDb(L, R, (size_t)(0.75 * kSr), (size_t)(0.85 * kSr));
            size_t at = (size_t)(0.85 * kSr);
            while (at + 4410 < L.size() && powDb(L, R, at, at + 4410) > e0 - 30.0) at += 441;
            rt[pl] = 2.0 * ((double)at / kSr - 0.8);
            Rig q; q.neutral(); q.set(kPlace, pl); q.set(kRoom, 20); q.p->reset(); q.run(pk, L, R);
            lvl[pl] = powDb(L, R, a, L.size());
            tone[pl] = bandDb(L, 5000, a) - bandDb(L, 200, a);
            std::printf("    ....  %-10s 60 dB in about %.1f s, level %.1f dB, 5 kHz against 200 Hz %.0f dB\n", bearings::kPlaces[pl].name, rt[pl], lvl[pl], tone[pl]);
        }
        using namespace bearings;
        check(rt[kPlaceStudio] < rt[kPlaceStreet] && rt[kPlaceStreet] < rt[kPlaceHall] && rt[kPlaceHall] < rt[kPlaceCave], "Studio, Street, Hall, Cave ring longer and longer");
        check(tone[kPlaceWater] < tone[0] - 15 && tone[kPlaceNextDoor] < tone[kPlaceWater] - 3, "Underwater is dark and Next Door darker");
        for (int pl = 1; pl < kNumPlaces; ++pl)
            check(std::fabs(lvl[pl] - lvl[0]) < 3.0, std::string(kPlaces[pl].name) + fmt(": level within 3 dB of Room (%.1f)", lvl[pl] - lvl[0]));

        // The walls: a click at 2 m to the right in the Street. The right wall answers first, and at the right ear.
        Rig w; w.neutral(); w.set(kPlace, kPlaceStreet); w.set(kAzimuth, 90); w.set(kDistance, 2); w.set(kWalls, 100); w.p->reset(); w.silence(0.1);
        const float hw = 0.5f * 13.0f * (0.7f + 0.75f * 0.4f), ox = 0.17f * hw;
        const float want = (2.0f * hw - 2.0f * ox - 2.0f - 2.0f) / 343.0f * (float)kSr + 1.0f;
        check(std::fabs(w.p->walls_.delayOf(1, 1) - want) < 2.0f, fmt("the right wall answers after %.0f samples (its mirror image says %.0f)", w.p->walls_.delayOf(1, 1), want));
        check(w.p->walls_.gainOf(1, 1) > 1.5f * w.p->walls_.gainOf(1, 0) && w.p->walls_.delayOf(1, 0) > w.p->walls_.delayOf(1, 1) + 20, "from the right: louder and sooner in the right ear");
        check(w.p->walls_.delayOf(0, 1) > w.p->walls_.delayOf(1, 1) + 300, "the left wall answers later");
        const auto ns = noise(1.0);
        Rig n0; n0.neutral(); n0.set(kPlace, kPlaceHall); n0.set(kWalls, 0); n0.p->reset(); n0.run(ns, L, R); const auto L0 = L;
        Rig n1; n1.neutral(); n1.run(ns, L, R);
        double worst = 0; for (size_t i = 0; i < L.size(); ++i) worst = std::max(worst, (double)std::fabs(L[i] - L0[i]));
        check(worst < 1e-6, "Walls 0 and Room 0: a place adds nothing");
        Rig r; r.neutral(); r.set(kRoom, 20); r.p->reset(); std::vector<float> all;
        for (int pl = 0; pl <= kNumPlaces; ++pl) { r.set(kPlace, pl % kNumPlaces); r.run(sine(110, 0.5), L, R); join(all, L); }
        check(rough(all, 0.45, 4.0) < 0.001, fmt("walking through all of them makes no click (largest corner %.5f)", rough(all, 0.45, 4.0)));
    }

    std::printf("Whirl: winds up, and comes home\n");
    {
        Rig r; r.neutral(); r.set(kAzimuth, 20); r.set(kDistance, 1.5f); r.set(kWhirlTime, 1.0f); r.set(kWhirlSpeed, 4.0f); r.set(kReturn, 0.8f); r.p->reset();
        std::vector<float> all;
        r.run(sine(200, 0.4), L, R); join(all, L);
        r.set(kWhirl, 1);
        auto turnsIn = [&](double secs) { double sum = 0; float last = r.az(); for (int i = 0; i < (int)(secs / 0.005); ++i) { r.run(sine(200, 0.005), L, R); const float now = r.az(); sum += wrap180(now - last); last = now; } return sum / 360.0; };
        const double t0 = turnsIn(0.25), t1 = turnsIn(0.75), t2 = turnsIn(0.5);
        check(t0 > 0.02 && t1 > 3 * t0 && std::fabs(t2 / 0.5 - 4.0) < 0.3, fmt("turns: %.2f in the first quarter second, %.2f in the rest of it, then %.1f a second", t0, t1, t2 / 0.5));
        check(std::fabs(r.dist() - 0.45f) < 0.02f, fmt("spirals in to %.2f m", r.dist()));
        r.set(kWhirl, 0);
        double worstBack = 0; { float last = r.az(); for (int i = 0; i < 170; ++i) { r.run(sine(200, 0.005), L, R); const float now = r.az(); worstBack = std::min(worstBack, (double)wrap180(now - last)); last = now; } }
        check(std::fabs(r.az() - 20.0f) < 0.1f && std::fabs(r.dist() - 1.5f) < 0.01f && worstBack > -0.5, fmt("released: home at %.1f degrees, %.2f m, never turning back", r.az(), r.dist()));
        // Presses of every length end at home.
        bool home = true;
        for (int len = 1; len < 40; ++len)
        {
            r.set(kWhirl, 1); r.silence(0.037 * len); r.set(kWhirl, 0); r.silence(len % 3 == 0 ? 0.2 : 0.9);
            if (len % 3 != 0) home = home && std::fabs(r.az() - 20.0f) < 0.2f;
        }
        check(home, "long, short and interrupted presses all end at home");
        Rig q; q.neutral(); q.set(kPath, kOrbit); q.set(kDoppler, 25); q.set(kWhirlTime, 0.5f); q.set(kWhirlSpeed, 8.0f); q.p->reset();
        std::vector<float> s; q.run(sine(150, 0.5), L, R);
        q.set(kWhirl, 1); auto tn = sine(150, 1.0); q.run(tn, L, R); join(s, L); q.set(kWhirl, 0); q.run(tn, L, R); join(s, L);
        check(rough(s, 0.0, 2.0) < 0.02, fmt("no clicks at full speed (%.4f)", rough(s, 0.0, 2.0)));
        Rig c; c.neutral(); c.set(kDirection, 1); c.set(kWhirl, 1); c.p->reset(); c.silence(0.3);
        check(c.az() < -1.0f, "Direction Counter: turns the other way");
    }

    std::printf("Send Away: leaves, and rushes back\n");
    {
        Rig r; r.neutral(); r.set(kAwayTime, 1.0f); r.set(kReturn, 0.4f); r.p->reset();
        std::vector<float> all; const auto pk = pink(1.0);
        r.run(pk, L, R); const double before = powDb(L, R, a, L.size());
        r.set(kAway, 1); r.run(pk, L, R); r.run(pk, L, R);
        const double gone = powDb(L, R, a, L.size());
        check(r.dist() > 9.9f && gone < before - 9.0 && gone > before - 30.0, fmt("gone to %.1f m: %.1f dB down, with the room still there though Room is 0", r.dist(), gone - before));
        auto quiet = std::vector<float>((size_t)kSr, 0.0f);
        r.set(kAway, 0); r.run(pk, L, R); r.run(quiet, L, R); r.run(quiet, L, R); r.run(quiet, L, R); r.run(pk, L, R);
        check(std::fabs(powDb(L, R, a, L.size()) - before) < 0.3 && std::fabs(r.dist() - 1.0f) < 0.01f, fmt("back as it was (%.2f dB)", powDb(L, R, a, L.size()) - before));
        Rig q; q.neutral(); q.set(kReturn, 0.5f); q.set(kAwayTime, 1.0f); q.p->reset(); q.run(sine(1000, 0.3), L, R);
        q.set(kAway, 1); q.run(sine(1000, 1.0), L, R); std::vector<float> s = L; q.set(kAway, 0); q.run(sine(1000, 0.7), L, R); join(s, L);
        check(rough(s, 0.0, 1.0) < 0.05 && rough(s, 1.02, 1.7) < 0.05, "no clicks going or coming");
    }

    std::printf("Dance: sixteen steps in time\n");
    {
        for (int k = 0; k < bearings::kNumDances; ++k)
        {
            Rig r; r.neutral(); r.set(kDance, k + 1); r.set(kDanceStep, 4); r.set(kReach, 50); r.playing = true; r.p->reset(); r.ppq = 8.0;
            bool ok = true;
            for (int s = 0; s < 32; ++s)
            {
                r.until(8.0 + s * 0.25 + 0.2);
                const auto& w = bearings::kDances[k].step[s & 15];
                ok = ok && std::fabs(wrap180(r.az() - w.az)) < 3.0f && std::fabs(std::log(r.dist()) - 0.5f * kReachLog * w.inout) < 0.06f;
            }
            check(ok, std::string(bearings::kDances[k].name) + ": every step is where the pattern says");
        }
        Rig l; l.neutral(); l.set(kDance, 4); l.playing = true; l.ppq = 101.3; l.p->reset(); l.until(102.2);   // step 408 -> 8
        check(std::fabs(wrap180(l.az() - 180.0f)) < 3.0f, "a late start joins on the right step");
        Rig d; d.neutral(); d.set(kDance, 4); d.set(kDanceSize, 50); d.set(kDirection, 1); d.playing = true; d.p->reset(); d.until(1.2);   // step 4: 90
        check(std::fabs(d.az() + 45.0f) < 2.0f, "Dance Size and Direction apply");
        Rig f; f.neutral(); f.set(kDance, 4); f.p->reset(); f.silence(0.125 * 4 + 0.1);
        check(std::fabs(f.az() - 90.0f) < 3.0f, "stopped: keeps time by itself");
    }

    std::printf("Flock: copies that go their own way\n");
    {
        const auto pk = pink(3.0);
        double base = 0;
        for (int n = 0; n < 4; ++n)
        {
            Rig r; r.neutral(); r.set(kPath, kOrbit); r.set(kReach, 0); r.set(kStray, 0); r.set(kFlock, n); r.playing = true; r.p->reset();
            r.run(pk, L, R); const double lv = powDb(L, R, a, L.size());
            if (n == 0) { base = lv; continue; }
            check(std::fabs(lv - base) < 1.5, fmt("%.0f copies: level %.1f dB from one", n + 1, lv - base));
            bool ok = true;
            for (int c = 1; c <= n; ++c) ok = ok && std::fabs(wrap180(r.az(kMaxEmitters + c - 1) - r.az(0) - 360.0f * (float)c / (float)(n + 1))) < 2.0f;
            check(ok, fmt("%.0f copies: evenly round the circle", n + 1));
        }
        Rig s; s.neutral(); s.set(kFlock, 3); s.set(kStray, 100); s.p->reset(); float lo = 999, hi = -999;
        for (int i = 0; i < 60; ++i) { s.silence(0.2); const float z = s.az(kMaxEmitters); lo = std::min(lo, z); hi = std::max(hi, z); }
        check(hi - lo > 25.0f && std::fabs(s.az(0)) < 0.5f, fmt("Stray: a copy wanders over %.0f degrees, the first stays", hi - lo));
        Rig b; b.neutral(); b.set(kSplit, 1); b.set(kFlock, 3); b.p->reset(); b.silence(0.1);
        check(b.p->extra_[0] == 0.0f && !b.p->runs_[kMaxEmitters], "in Split the bands are the flock: no copies");
        Rig c; c.neutral(); c.p->reset(); std::vector<float> all;
        for (int n : { 0, 3, 1, 2, 0, 3 }) { c.set(kFlock, n); c.run(sine(200, 0.5), L, R); join(all, L); }
        check(rough(all, 0.4, 3.0) < 3.0 * rough(all, 0.1, 0.4), fmt("switching makes no click (%.1fx)", rough(all, 0.4, 3.0) / rough(all, 0.1, 0.4)));
    }

    std::printf("Held moves on every program: finite, under full scale, home again\n");
    {
        const auto in = noise(0.8, 0.35f, 5), in2 = noise(0.8, 0.35f, 6);
        Bearings probe; double peak = 0; bool finite = true; std::string loud;
        for (int pr = 0; pr < probe.numPrograms(); ++pr)
            for (int which : { kWhirl, kAway })
            {
                Rig r; r.p->setProgram(pr); r.p->reset(); r.playing = true;
                double pk = 0;
                for (int ph = 0; ph < 5; ++ph)
                {
                    if (ph == 1) r.set(which, 1);
                    if (ph == 3) r.set(which, 0);
                    r.run(in, L, R, &in2);
                    for (size_t i = 0; i < L.size(); ++i) { finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]); pk = std::max(pk, (double)std::max(std::fabs(L[i]), std::fabs(R[i]))); }
                }
                if (pk > 1.0) std::printf("    ....  %s, %s: %.2f\n", r.p->programName(pr), which == kWhirl ? "Whirl" : "Send Away", pk);
                if (pk > peak) { peak = pk; loud = r.p->programName(pr); }
            }
        check(finite && peak < 1.0, fmt("highest peak %.2f", peak) + " (" + loud + ")");
        check(!probe.param(kWhirl).saved && !probe.param(kAway).saved, "a song never saves a held button");
    }

    std::printf("CPU: the heaviest setting, on this computer\n");
    {
        const auto in = noise(10.0, 0.3f);
        auto cost = [&](bool heavy)
        {
            Rig r; r.neutral(); r.set(kPath, kOrbit); r.set(kWidth, heavy ? 50 : 0); r.set(kSplit, heavy ? 1 : 0);
            r.set(kEcho, heavy ? 50 : 0); r.set(kRoom, 30); r.p->reset(); r.playing = true;
            const auto t0 = std::chrono::steady_clock::now();
            r.run(in, L, R);
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 10.0 * 100.0;
        };
        const double light = cost(false), heavy = cost(true);
        std::printf("    ....  Width 0, no Split, no echo: %.2f %% of real time; Width + Split + Echo: %.2f %%\n", light, heavy);
        check(heavy < 2.0, "well under 2 % of real time here");
        auto cost21 = [&](int flock, bool place, bool speakers, bool echo)
        {
            Rig r; r.neutral(); r.set(kPath, kOrbit); r.set(kWidth, 50); r.set(kRoom, 30); r.set(kFlock, flock); r.set(kPlace, place ? 2 : 0);
            r.set(kListen, speakers ? 1 : 0); r.set(kEcho, echo ? 50 : 0); r.p->reset(); r.playing = true;
            const auto t0 = std::chrono::steady_clock::now(); r.run(in, L, R);
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 10.0 * 100.0;
        };
        const double all21 = cost21(3, true, true, true);
        std::printf("    ....  plain stereo %.2f %%; + Place %.2f %%; + Flock 4 %.2f %%; + Speakers %.2f %%; all three and Echo %.2f %%\n",
                    cost21(0, false, false, false), cost21(0, true, false, false), cost21(3, false, false, false), cost21(0, false, true, false), all21);
        check(all21 < 2.0, "everything on: under 2 % here");
    }

    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
