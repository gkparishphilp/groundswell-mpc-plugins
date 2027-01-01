// Whirlpool render test: do the rotors spin at the right rates with the right inertia, park where asked,
// lock to the song, land quantised switches on the beat, keep Spiral's ratios, survive Vortex at 80 Hz,
// follow Surge, stay click-free, finite and cheap? Also renders the demo (build/whirlpool-demo.wav).
//
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/whirlpooltest.cpp -o tests/build/whirlpooltest
//   tests/build/whirlpooltest [demo.wav]          (run from plugins/Whirlpool; log goes to stdout)
#include <cstdlib>
#include <vector>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cstdarg>
#include <string>
#include <chrono>
#include <algorithm>
#include <functional>

#define private public
#define protected public
#include "../src/Whirlpool.cpp"
#undef private
#undef protected

// A program's number, by its name with or without the group in front: the order of bank.txt may change.
template <class P> static int programNamed(const P& p, const std::string& n)
{
    for (size_t i = 0; i < p.programs_.size(); ++i)
    {
        const std::string s = p.programs_[i].name;
        if (s == n || (s.size() > n.size() && s.compare(s.size() - n.size() - 1, std::string::npos, " " + n) == 0)) return (int)i;
    }
    std::printf("FAIL  no program called %s\n", n.c_str());
    std::exit(1);
}

static const double SR = 44100.0;
static int failures = 0, passes = 0;
static void check(bool ok, const char* fmt, ...)
{
    char buf[512];
    va_list a; va_start(a, fmt); std::vsnprintf(buf, sizeof(buf), fmt, a); va_end(a);
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", buf);
    if (ok) ++passes; else ++failures;
}
static void info(const char* fmt, ...)
{
    char buf[512];
    va_list a; va_start(a, fmt); std::vsnprintf(buf, sizeof(buf), fmt, a); va_end(a);
    std::printf("INFO  %s\n", buf);
}

typedef std::vector<float> Buf;
static const double TWO_PI = 6.283185307179586;
typedef Whirlpool W;

static void writeWav(const char* path, const Buf& l, const Buf& r)
{
    FILE* f = std::fopen(path, "wb"); if (!f) return;
    const uint32_t n = (uint32_t)l.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32((uint32_t)SR); u32((uint32_t)SR * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        int16_t a = (int16_t)std::lround(std::fmax(-1.0, std::fmin(1.0, l[i])) * 32767.0);
        int16_t b = (int16_t)std::lround(std::fmax(-1.0, std::fmin(1.0, r[i])) * 32767.0);
        std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f);
    }
    std::fclose(f);
}

// ---------------------------------------------------------------------------------------------------
// Running the plugin
// ---------------------------------------------------------------------------------------------------
struct Song { bool playing = false; double bpm = 120.0; double ppqStart = 0.0; };

static double ppqAt(const Song& song, long long sample) { return song.ppqStart + (double)sample * song.bpm / (60.0 * SR); }

// Process in -> out in blocks, calling between(sample) before each block. Transport follows `song`.
static void run(W& p, const Buf& inL, const Buf& inR, Buf& outL, Buf& outR, int block,
                const Song& song = Song(), std::function<void(long long)> between = nullptr, long long startSample = 0)
{
    const size_t n = inL.size();
    outL.assign(n, 0.0f); outR.assign(n, 0.0f);
    Buf l((size_t)block), r((size_t)block);
    for (size_t s = 0; s < n; s += (size_t)block)
    {
        const int m = (int)std::min((size_t)block, n - s);
        if (between) between((long long)s);
        std::copy(inL.begin() + (long)s, inL.begin() + (long)s + m, l.begin());
        std::copy(inR.begin() + (long)s, inR.begin() + (long)s + m, r.begin());
        float* io[2] = {l.data(), r.data()};
        mpc::ProcessContext ctx;
        ctx.inputs = io; ctx.outputs = io; ctx.numInputs = 2; ctx.numOutputs = 2; ctx.numFrames = m;
        ctx.sampleRate = SR;
        ctx.transport.valid = true; ctx.transport.tempoValid = true; ctx.transport.bpm = song.bpm;
        ctx.transport.playing = song.playing; ctx.transport.ppqValid = true;
        ctx.transport.ppqPos = ppqAt(song, startSample + (long long)s);
        {
            mpc::ScopedDenormalsOff ftz;
            p.process(ctx);
        }
        std::copy(l.begin(), l.begin() + m, outL.begin() + (long)s);
        std::copy(r.begin(), r.begin() + m, outR.begin() + (long)s);
    }
}
static void runMono(W& p, const Buf& in, Buf& outL, Buf& outR, int block, const Song& song = Song(),
                    std::function<void(long long)> between = nullptr, long long start = 0)
{ run(p, in, in, outL, outR, block, song, between, start); }

static void fresh(W& p) { p.internalSetSampleRate(SR); p.prepare(SR, 512); p.reset(); }
static void setDefaults(W& p) { for (int i = 0; i < p.numParams(); ++i) p.set(i, p.param(i).def); }
static void program(W& p, int prog)
{
    const auto& pv = p.programs_[(size_t)prog].plainValues;
    for (int i = 0; i < p.numParams(); ++i) p.set(i, pv[(size_t)i]);
}

// ---------------------------------------------------------------------------------------------------
// Signals
// ---------------------------------------------------------------------------------------------------
static Buf sine(size_t n, double hz, float amp) { Buf b(n); for (size_t i = 0; i < n; ++i) b[i] = amp * (float)std::sin(TWO_PI * hz * (double)i / SR); return b; }
static Buf silence(size_t n) { return Buf(n, 0.0f); }
static Buf noise(size_t n, uint32_t seed, float amp)
{
    Buf b(n); uint32_t x = seed;
    for (size_t i = 0; i < n; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; b[i] = amp * ((float)(x >> 8) / 8388608.0f - 1.0f); }
    return b;
}
static size_t secs(double s) { return (size_t)(s * SR); }
static double rms(const Buf& b, size_t a = 0, size_t e = 0)
{
    if (e == 0 || e > b.size()) e = b.size();
    double s = 0; for (size_t i = a; i < e; ++i) s += (double)b[i] * b[i];
    return std::sqrt(s / (double)std::max<size_t>(1, e - a));
}
static double db(double x) { return 20.0 * std::log10(x + 1e-12); }
static float peak(const Buf& b) { float m = 0; for (float v : b) m = std::fmax(m, std::fabs(v)); return m; }
static bool finite(const Buf& b) { for (float v : b) if (!std::isfinite(v)) return false; return true; }
static int subnormals(const Buf& b) { int c = 0; for (float v : b) if (v != 0.0f && std::fabs(v) < 1.17549435e-38f) ++c; return c; }

// A drawbar-style organ: nine sine footages per note, a key click, a little tonewheel detune.
struct Organ
{
    // footage ratios 16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'
    double ratio[9] = {0.5, 1.5, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0};
    float bars[9] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
};
struct NoteEv { double t0, t1; int note; };
static Buf renderOrgan(size_t n, const std::vector<NoteEv>& notes, const float bars[9], float level,
                       std::function<float(double)> expr = nullptr, uint32_t seed = 7)
{
    static const double ratio[9] = {0.5, 1.5, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0};
    Buf out(n, 0.0f);
    uint32_t x = seed;
    for (const auto& ev : notes)
    {
        const size_t a = (size_t)(ev.t0 * SR), e = std::min(n, (size_t)(ev.t1 * SR) + secs(0.03));
        const double f = 440.0 * std::pow(2.0, (ev.note - 69) / 12.0);
        for (int k = 0; k < 9; ++k)
        {
            if (bars[k] <= 0) continue;
            const double hz = f * ratio[k] * (1.0 + 0.0007 * (k - 4));
            if (hz > 9000.0) continue;
            const float amp = level * std::pow(10.0f, (bars[k] - 8.0f) * 3.0f / 20.0f) * 0.25f;
            const double ph0 = 0.37 * k;
            for (size_t i = a; i < e; ++i)
            {
                const double t = (double)(i - a) / SR, rel = (double)i / SR - ev.t1;
                float env = (float)std::fmin(1.0, t / 0.004);
                if (rel > 0) env *= (float)std::fmax(0.0, 1.0 - rel / 0.03);
                out[i] += amp * env * (float)std::sin(TWO_PI * hz * t + ph0);
            }
        }
        // key click: 3 ms of bright noise
        for (size_t i = a; i < std::min(n, a + secs(0.003)); ++i)
        {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            out[i] += level * 0.12f * ((float)(x >> 8) / 8388608.0f - 1.0f) * (1.0f - (float)(i - a) / (float)secs(0.003));
        }
    }
    if (expr) for (size_t i = 0; i < n; ++i) out[i] *= expr((double)i / SR);
    return out;
}
static std::vector<NoteEv> chords(double t0, double dur, double each, const std::vector<std::vector<int>>& prog, double gap = 0.04)
{
    std::vector<NoteEv> v; int c = 0;
    for (double t = t0; t < t0 + dur - 1e-6; t += each, ++c)
        for (int nt : prog[(size_t)c % prog.size()]) v.push_back({t, std::min(t0 + dur, t + each - gap), nt});
    return v;
}

// A drum loop: kick, snare, closed hats (8ths, with some 16ths).
static void addDrums(Buf& b, double bpm, double t0, double dur, float level, uint32_t seed = 3)
{
    const double beat = 60.0 / bpm;
    uint32_t x = seed;
    auto rnd = [&]() { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) / 8388608.0f - 1.0f; };
    const int steps = (int)std::floor(dur / (beat / 4.0) + 1e-6);
    for (int st = 0; st < steps; ++st)
    {
        const size_t a = (size_t)((t0 + st * beat / 4.0) * SR);
        const int pos = st % 16;
        const bool kick = pos == 0 || pos == 6 || pos == 8 || pos == 11;
        const bool snare = pos == 4 || pos == 12;
        const bool hat = (pos % 2 == 0) || pos == 15 || pos == 7;
        if (kick)
        {
            double ph = 0;
            for (size_t i = a; i < std::min(b.size(), a + secs(0.35)); ++i)
            {
                const double t = (double)(i - a) / SR;
                const double f = 45.0 + 85.0 * std::exp(-t / 0.035);
                ph += TWO_PI * f / SR;
                b[i] += level * 0.9f * (float)(std::sin(ph) * std::exp(-t / 0.12));
            }
        }
        if (snare)
        {
            float lp = 0;
            for (size_t i = a; i < std::min(b.size(), a + secs(0.25)); ++i)
            {
                const double t = (double)(i - a) / SR;
                const float nz = rnd(); lp += 0.5f * (nz - lp);
                b[i] += level * (float)(0.45 * (nz - lp) * std::exp(-t / 0.07) + 0.35 * std::sin(TWO_PI * 185.0 * t) * std::exp(-t / 0.05));
            }
        }
        if (hat)
        {
            float prev = 0;
            const float acc = pos % 4 == 2 ? 0.28f : 0.16f;
            for (size_t i = a; i < std::min(b.size(), a + secs(0.06)); ++i)
            {
                const double t = (double)(i - a) / SR;
                const float nz = rnd(); const float hp = nz - prev; prev = nz;
                b[i] += level * acc * hp * (float)std::exp(-t / 0.018);
            }
        }
    }
}

// A soft pad: detuned additive saws, slow attack, gentle low-pass by keeping few harmonics.
static void addPad(Buf& b, const std::vector<NoteEv>& notes, float level)
{
    for (const auto& ev : notes)
    {
        const size_t a = (size_t)(ev.t0 * SR), e = std::min(b.size(), (size_t)((ev.t1 + 0.8) * SR));
        const double f = 440.0 * std::pow(2.0, (ev.note - 69) / 12.0);
        for (int d = -1; d <= 1; ++d)
        {
            const double fd = f * (1.0 + 0.004 * d);
            for (int h = 1; h <= 10; ++h)
            {
                if (fd * h > 6000) break;
                const float amp = level * 0.18f / (float)h * (h > 4 ? 0.6f : 1.0f);
                const double ph0 = 1.1 * h + 2.3 * d;
                for (size_t i = a; i < e; ++i)
                {
                    const double t = (double)(i - a) / SR, rel = (double)i / SR - ev.t1;
                    float env = (float)std::fmin(1.0, t / 0.9);
                    if (rel > 0) env *= (float)std::fmax(0.0, 1.0 - rel / 0.8);
                    b[i] += amp * env * (float)std::sin(TWO_PI * fd * h * t + ph0);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------
// Rotor tracing helpers
// ---------------------------------------------------------------------------------------------------
struct Trace { std::vector<double> t; std::vector<float> speed[3]; std::vector<double> unwrapped[3]; std::vector<double> ang[3]; };
static void traceRun(W& p, double seconds, Trace& tr, const Song& song = Song(), std::function<void(long long)> act = nullptr,
                     const Buf* input = nullptr, int block = 64, long long start = 0)
{
    const size_t n = secs(seconds);
    Buf in = input ? *input : silence(n);
    in.resize(n, 0.0f);
    Buf oL, oR;
    double prevA[3]; double unw[3];
    for (int i = 0; i < 3; ++i) { prevA[i] = p.rot_[i].angle; unw[i] = tr.unwrapped[i].empty() ? 0.0 : tr.unwrapped[i].back(); }
    runMono(p, in, oL, oR, block, song, [&](long long s)
    {
        if (act) act(s);
        tr.t.push_back((double)(start + s) / SR);
        for (int i = 0; i < 3; ++i)
        {
            const double a = p.rot_[i].angle;
            double d = a - prevA[i]; d -= std::floor(d + 0.5); unw[i] += d; prevA[i] = a;
            tr.speed[i].push_back(p.rot_[i].speed); tr.unwrapped[i].push_back(unw[i]); tr.ang[i].push_back(a);
        }
    }, start);
}
// time (s) from t0 until speed of rotor r first comes within 5 % of the change from v0 to v1
static double timeTo95(const Trace& tr, int r, double t0, float v0, float v1)
{
    for (size_t i = 0; i < tr.t.size(); ++i)
    {
        if (tr.t[i] < t0) continue;
        if (std::fabs(tr.speed[r][i] - v1) <= 0.05f * std::fabs(v1 - v0)) return tr.t[i] - t0;
    }
    return -1.0;
}
static double avgSpeed(const Trace& tr, int r, double ta, double tb)
{
    size_t ia = 0, ib = 0;
    for (size_t i = 0; i < tr.t.size(); ++i) { if (tr.t[i] <= ta) ia = i; if (tr.t[i] <= tb) ib = i; }
    return (tr.unwrapped[r][ib] - tr.unwrapped[r][ia]) / (tr.t[ib] - tr.t[ia]);
}

// Envelope period by autocorrelation (for checking rotation from the audio alone).
static double envelopeRate(const Buf& x, double lo, double hi)
{
    Buf env(x.size()); float e = 0; const float c = 1.0f - std::exp(-TWO_PI * 60.0 / SR);
    for (size_t i = 0; i < x.size(); ++i) { e += c * (std::fabs(x[i]) - e); env[i] = e; }
    // decimate by 32
    std::vector<double> d; for (size_t i = 0; i < env.size(); i += 32) d.push_back(env[i]);
    double mean = 0; for (double v : d) mean += v; mean /= d.size();
    for (double& v : d) v -= mean;
    const double fs = SR / 32.0;
    const int lagLo = (int)(fs / hi), lagHi = (int)(fs / lo);
    double best = -1e30; int bestLag = lagLo;
    for (int L = lagLo; L <= lagHi; ++L)
    {
        double s = 0; for (size_t i = 0; i + (size_t)L < d.size(); ++i) s += d[i] * d[i + (size_t)L];
        s /= (double)(d.size() - (size_t)L);
        if (s > best) { best = s; bestLag = L; }
    }
    // parabolic refinement
    auto ac = [&](int L) { double s = 0; for (size_t i = 0; i + (size_t)L < d.size(); ++i) s += d[i] * d[i + (size_t)L]; return s / (double)(d.size() - (size_t)L); };
    const double ym = ac(bestLag - 1), y0 = ac(bestLag), yp = ac(bestLag + 1);
    const double den = ym - 2 * y0 + yp;
    const double off = std::fabs(den) > 1e-30 ? 0.5 * (ym - yp) / den : 0.0;
    return fs / ((double)bestLag + off);
}

// 4th-order high-pass at 6 kHz (two SVF sections): what's left of a low tone is mostly clicks.
static Buf hp6k(const Buf& x)
{
    wp::Svf a, b; a.set(6000.0f, (float)SR, 1.41421356f); b.set(6000.0f, (float)SR, 1.41421356f);
    Buf y(x.size()); for (size_t i = 0; i < x.size(); ++i) y[i] = b.hp(a.hp(x[i]));
    return y;
}

// ---------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
    const char* demoPath = argc > 1 ? argv[1] : "build/whirlpool-demo.wav";
    W p;

    // ===== 1. Rates =====================================================================================
    std::printf("\n== Rotor rates ==\n");
    {
        fresh(p); setDefaults(p);
        p.reset();
        Trace tr; traceRun(p, 4.0, tr);
        const double h = avgSpeed(tr, 2, 1.0, 4.0), d = avgSpeed(tr, 0, 1.0, 4.0);
        check(std::fabs(h - 0.80) < 0.004, "horn chorale %.4f Hz (Horn Slow 0.80)", h);
        check(std::fabs(d - 0.67) < 0.004, "drum chorale %.4f Hz (Drum Slow 0.67)", d);
        p.set(W::kSpeed, 1); p.reset();
        Trace tf; traceRun(p, 3.0, tf);
        const double hf = avgSpeed(tf, 2, 0.5, 3.0), df = avgSpeed(tf, 0, 0.5, 3.0);
        check(std::fabs(hf - 6.8) < 0.03, "horn tremolo %.3f Hz (Horn Fast 6.8)", hf);
        check(std::fabs(df - 5.8) < 0.03, "drum tremolo %.3f Hz (Drum Fast 5.8)", df);

        // and from the audio alone: a 6 kHz tone (horn) and a 120 Hz tone (drum), one mic position
        p.set(W::kMicAngle, 0); p.set(W::kDistance, 0); p.set(W::kSpeed, 1); p.reset();
        Buf oL, oR; runMono(p, sine(secs(6), 6000, 0.3f), oL, oR, 128);
        const double ah = envelopeRate(Buf(oL.begin() + secs(1), oL.end()), 3.0, 12.0);
        check(std::fabs(ah - 6.8) < 0.1, "horn rate heard in the audio (6 kHz tone): %.3f Hz", ah);
        p.reset();
        runMono(p, sine(secs(6), 120, 0.3f), oL, oR, 128);
        const double ad = envelopeRate(Buf(oL.begin() + secs(1), oL.end()), 3.0, 12.0);
        check(std::fabs(ad - 5.8) < 0.1, "drum rate heard in the audio (120 Hz tone): %.3f Hz", ad);
    }

    // ===== 2. Inertia ===================================================================================
    std::printf("\n== Inertia (Accel / Decel = time to 95 %%) ==\n");
    {
        fresh(p); setDefaults(p); p.reset();
        Trace tr;
        const long long sw1 = (long long)secs(1.0) - (long long)secs(1.0) % 64, sw2 = (long long)secs(8.0) - (long long)secs(8.0) % 64;
        traceRun(p, 14.0, tr, Song(), [&](long long s) { if (s == sw1) p.set(W::kSpeed, 1); if (s == sw2) p.set(W::kSpeed, 0); });
        const double tSwitch1 = (double)sw1 / SR, tSwitch2 = (double)sw2 / SR;
        const double hA = timeTo95(tr, 2, tSwitch1, 0.80f, 6.8f), dA = timeTo95(tr, 0, tSwitch1, 0.67f, 5.8f);
        const double hD = timeTo95(tr, 2, tSwitch2, 6.8f, 0.80f), dD = timeTo95(tr, 0, tSwitch2, 5.8f, 0.67f);
        check(std::fabs(hA - 0.9) < 0.09, "horn spin-up %.2f s (Horn Accel 0.9)", hA);
        check(std::fabs(dA - 4.5) < 0.45, "drum spin-up %.2f s (Drum Accel 4.5)", dA);
        check(std::fabs(hD - 1.6) < 0.16, "horn slow-down %.2f s (Horn Decel 1.6)", hD);
        check(std::fabs(dD - 5.5) < 0.55, "drum slow-down %.2f s (Drum Decel 5.5)", dD);
        // overlap: when the horn is up to speed, the drum is still well short of it
        size_t ih = 0; for (size_t i = 0; i < tr.t.size(); ++i) if (tr.t[i] >= tSwitch1 + hA) { ih = i; break; }
        const float dFrac = (tr.speed[0][ih] - 0.67f) / (5.8f - 0.67f);
        check(dFrac < 0.6f && dFrac > 0.2f, "spin-ups overlap: drum at %.0f %% of its change when the horn arrives", dFrac * 100);
        // speed is continuous: no tick-to-tick jump bigger than the ramp allows
        float maxJump = 0; for (size_t i = 1; i < tr.t.size(); ++i) maxJump = std::fmax(maxJump, std::fabs(tr.speed[2][i] - tr.speed[2][i - 1]));
        check(maxJump < 0.25f, "horn speed changes smoothly (largest step per 64 samples %.3f Hz)", maxJump);
    }

    // ===== 3. Brake =====================================================================================
    std::printf("\n== Brake and Park ==\n");
    {
        const float parks[3] = {90.0f, 0.0f, 237.0f};
        for (float pk : parks)
        {
            fresh(p); setDefaults(p); p.set(W::kSpeed, 1); p.set(W::kPark, pk); p.reset();
            Trace tr; bool reversed = false;
            traceRun(p, 14.0, tr, Song(), [&](long long s) { if (s == 0) p.set(W::kBrake, 1); for (int i = 0; i < 3; ++i) if (p.rot_[i].used < -1e-6f) reversed = true; });
            double worst = 0; bool allParked = true;
            for (int i = 0; i < 3; ++i) { worst = std::fmax(worst, std::fabs(wp::wrapSigned(p.rot_[i].angle - pk / 360.0)) * 360.0); allParked &= p.rot_[i].parked && p.rot_[i].speed == 0.0f; }
            check(allParked && worst < 0.1, "brake from Fast parks every rotor at %.0f deg (worst %.4f deg)", pk, worst);
            check(!reversed, "  ...without ever turning backwards");
            // time to stop (horn): from 6.8 Hz
            double stopT = -1; for (size_t i = 0; i < tr.t.size(); ++i) if (tr.speed[2][i] == 0.0f) { stopT = tr.t[i]; break; }
            info("  horn stopped after %.2f s, drum after ~%.2f s", stopT, [&]() { for (size_t i = 0; i < tr.t.size(); ++i) if (tr.speed[0][i] == 0.0f) return tr.t[i]; return -1.0; }());
        }
        // moving Park while parked glides there
        fresh(p); setDefaults(p); p.set(W::kBrake, 1); p.set(W::kPark, 30); p.reset();
        Trace tr; traceRun(p, 3.0, tr, Song(), [&](long long s) { if (s == (long long)secs(0.5) - (long long)secs(0.5) % 64) p.set(W::kPark, 200); });
        check(std::fabs(wp::wrapSigned(p.rot_[2].angle - 200.0 / 360.0)) * 360.0 < 0.5, "moving Park while parked glides the horn to 200 deg (%.2f)", p.rot_[2].angle * 360.0);
        // brake from Slow, then release: back to speed
        fresh(p); setDefaults(p); p.set(W::kPark, 120); p.reset();
        Trace t2; traceRun(p, 12.0, t2, Song(), [&](long long s) { if (s == 0) p.set(W::kBrake, 1); if (s == (long long)secs(6) - (long long)secs(6) % 64) p.set(W::kBrake, 0); });
        check(std::fabs(avgSpeed(t2, 2, 10.0, 12.0) - 0.8) < 0.01, "released from the brake, horn back at chorale (%.3f Hz)", avgSpeed(t2, 2, 10.0, 12.0));
        // the parked tone: horn facing the mics is louder and brighter than facing away
        auto parkedLevel = [&](float pk)
        {
            fresh(p); setDefaults(p); p.set(W::kBrake, 1); p.set(W::kPark, pk); p.set(W::kMicAngle, 0); p.set(W::kDistance, 0); p.reset();
            Buf oL, oR; runMono(p, sine(secs(1), 5000, 0.3f), oL, oR, 128);
            return db(rms(oL, secs(0.5)));
        };
        const double front = parkedLevel(0), back = parkedLevel(180), side = parkedLevel(90);
        check(front - back > 8.0, "parked tone: 5 kHz %.1f dB facing the mics, %.1f dB at the side, %.1f dB facing away", front, side, back);
        // momentary Brake Hold works like Brake
        fresh(p); setDefaults(p); p.set(W::kSpeed, 1); p.set(W::kPark, 45); p.reset();
        Trace t3; traceRun(p, 12.0, t3, Song(), [&](long long s) { if (s == 0) p.set(W::kBrakeHold, 1); });
        check(p.rot_[2].parked && std::fabs(wp::wrapSigned(p.rot_[2].angle - 0.125)) * 360 < 0.1, "Brake Hold parks too (horn at %.2f deg)", p.rot_[2].angle * 360);
    }

    // ===== 4. Sync ======================================================================================
    std::printf("\n== Sync ==\n");
    {
        Song song; song.playing = true; song.bpm = 120.0;
        fresh(p); setDefaults(p); p.set(W::kSync, 1); p.set(W::kSlowDiv, 2); p.set(W::kFastDiv, 7); p.reset();
        Trace tr; traceRun(p, 8.0, tr, song);
        const double h = avgSpeed(tr, 2, 5.0, 8.0), d = avgSpeed(tr, 0, 5.0, 8.0);
        check(std::fabs(h - 1.0) < 0.003, "synced slow 1/2 at 120 BPM: horn %.4f rev/s (1 per half note = 1.0)", h);
        check(std::fabs(d - 0.875) < 0.003, "  drum %.4f rev/s (7/8 of the horn)", d);
        const double ppqEnd = ppqAt(song, (long long)secs(8.0));
        double e = std::fabs(wp::wrapSigned(p.rot_[2].angle - wp::frac(ppqEnd / 2.0))) * 360.0;
        check(e < 2.0, "  horn phase-locked to the song (front on every half note): error %.2f deg", e);
        // switch to fast: 1/16 = 8 rev/s, then locked
        Trace tf; traceRun(p, 6.0, tf, song, [&](long long s) { if (s == 0) p.set(W::kSpeed, 1); }, nullptr, 64, (long long)secs(8.0));
        const double hf = avgSpeed(tf, 2, 12.0, 14.0);
        check(std::fabs(hf - 8.0) < 0.02, "synced fast 1/16: horn %.3f rev/s (8.0)", hf);
        const double ppq2 = ppqAt(song, (long long)secs(14.0));
        e = std::fabs(wp::wrapSigned(p.rot_[2].angle - wp::frac(ppq2 / 0.25))) * 360.0;
        check(e < 3.0, "  locked at fast: phase error %.2f deg", e);
        // other tempo
        song.bpm = 93.0; fresh(p); setDefaults(p); p.set(W::kSync, 1); p.set(W::kSlowDiv, 1); p.reset();
        Trace t3; traceRun(p, 10.0, t3, song);
        check(std::fabs(avgSpeed(t3, 2, 6.0, 10.0) - 93.0 / 60.0 / 4.0) < 0.002, "1 Bar at 93 BPM: horn %.4f rev/s (%.4f)", avgSpeed(t3, 2, 6.0, 10.0), 93.0 / 240.0);
        // transport stopped: runs free at the song tempo
        Song stopped; stopped.playing = false; stopped.bpm = 120.0;
        fresh(p); setDefaults(p); p.set(W::kSync, 1); p.set(W::kSlowDiv, 3); p.reset();
        Trace t4; traceRun(p, 4.0, t4, stopped);
        check(std::fabs(avgSpeed(t4, 2, 1.0, 4.0) - 2.0) < 0.005, "stopped transport: free at the tempo (1/4 at 120 = %.3f rev/s)", avgSpeed(t4, 2, 1.0, 4.0));
    }

    // ===== 5. Quantise ==================================================================================
    std::printf("\n== Quantise ==\n");
    {
        Song song; song.playing = true; song.bpm = 120.0;
        fresh(p); setDefaults(p); p.set(W::kQuantise, 2); p.reset();
        const long long req = (long long)(1.3 * 60.0 / 120.0 * SR);
        float speedBefore = 0; bool flippedEarly = false;
        Trace tr;
        traceRun(p, 4.0, tr, song, [&](long long s)
        {
            if (s >= req && p.getInt(W::kSpeed) == 0) p.set(W::kSpeed, 1);
            const double q = ppqAt(song, s);
            if (q < 3.99 && p.fastState_) flippedEarly = true;
            if (q < 3.99) speedBefore = p.rot_[2].speed;
        }, nullptr, 100);
        const double errSamples = (p.switchPpq_ - 4.0) * 60.0 / 120.0 * SR;
        check(!flippedEarly && p.fastState_ && std::fabs(errSamples) < 1.0, "Fast pressed at beat 1.3 lands on the bar line: switched at beat %.6f (%.2f samples off)", p.switchPpq_, errSamples);
        check(std::fabs(speedBefore - 0.8f) < 0.01f, "  horn still at chorale just before the bar (%.3f Hz)", speedBefore);
        // Beat: request at beat 5.2 -> beat 6
        fresh(p); setDefaults(p); p.set(W::kQuantise, 1); p.set(W::kSpeed, 1); p.reset();
        const long long req2 = (long long)(5.2 * 0.5 * SR);
        Trace t2; traceRun(p, 4.0, t2, song, [&](long long s) { if (s >= req2 && p.getInt(W::kSpeed) == 1) p.set(W::kSpeed, 0); }, nullptr, 77);
        check(!p.fastState_ && std::fabs(p.switchPpq_ - 6.0) * 0.5 * SR < 1.0, "Slow pressed at beat 5.2 with Quantise Beat lands on beat %.6f", p.switchPpq_);
        // stopped transport: immediate
        Song st; fresh(p); setDefaults(p); p.set(W::kQuantise, 2); p.reset();
        Trace t3; bool atOnce = false;
        traceRun(p, 0.1, t3, st, [&](long long s) { if (s == 0) p.set(W::kSpeed, 1); if (s == 64 && p.fastState_) atOnce = true; });
        check(atOnce, "with the transport stopped, Quantise switches at once");
        // Auto 1 Bar alternates on bar lines
        fresh(p); setDefaults(p); p.set(W::kAuto, 2); p.reset();
        bool s0 = true, s1 = false, s2 = true;
        Trace t4; traceRun(p, 6.0, t4, song, [&](long long s)
        {
            const double q = ppqAt(song, s);
            if (std::fabs(q - 2.0) < 0.02) s0 = p.fastState_;
            if (std::fabs(q - 6.0) < 0.02) s1 = p.fastState_;
            if (std::fabs(q - 10.0) < 0.02) s2 = p.fastState_;
        });
        check(!s0 && s1 && !s2, "Auto 1 Bar: slow in bar 1, fast in bar 2, slow in bar 3");
        // Wander changes sometimes, but not every bar
        fresh(p); setDefaults(p); p.set(W::kAuto, 1); p.reset();
        int changes = 0; bool last = p.fastState_;
        Trace t5; traceRun(p, 80.0, t5, song, [&](long long) { if (p.fastState_ != last) { ++changes; last = p.fastState_; } }, nullptr, 256);
        check(changes >= 5 && changes <= 30, "Auto Wander: %d changes in 40 bars", changes);
    }

    // ===== 6. Spiral ====================================================================================
    std::printf("\n== Spiral ==\n");
    {
        fresh(p); setDefaults(p); p.set(W::kMode, W::kModeSpiral); p.set(W::kSpiral, 0); p.reset();
        Trace tr; traceRun(p, 14.0, tr);
        const double s0 = avgSpeed(tr, 0, 10, 14), s1 = avgSpeed(tr, 1, 10, 14), s2 = avgSpeed(tr, 2, 10, 14);
        check(std::fabs(s0 / s2 - 0.5) < 0.005 && std::fabs(s1 / s2 - 0.75) < 0.005 && std::fabs(s2 - 0.8) < 0.005,
              "2:3:4 free: %.3f / %.3f / %.3f rev/s (ratios %.3f : %.3f : 1)", s0, s1, s2, s0 / s2, s1 / s2);
        p.set(W::kSpiral, 7);
        Trace t2; traceRun(p, 12.0, t2);
        const double c1 = avgSpeed(t2, 1, 9, 12);
        check(c1 < 0 && std::fabs(c1 / avgSpeed(t2, 2, 9, 12) + 0.75) < 0.01, "2:-3:4: the mid band counter-rotates (%.3f rev/s)", c1);
        // synced polyrhythm: 3:5:7 at 1 Bar -> high 1 turn per bar, mid 5/7, low 3/7
        Song song; song.playing = true; song.bpm = 120.0;
        fresh(p); setDefaults(p); p.set(W::kMode, W::kModeSpiral); p.set(W::kSpiral, 5); p.set(W::kSync, 1); p.set(W::kSlowDiv, 1); p.reset();
        Trace t3; traceRun(p, 24.0, t3, song);
        const double ppq = ppqAt(song, (long long)secs(24.0));
        const double k[3] = {3.0 / 7.0, 5.0 / 7.0, 1.0};
        double worst = 0, worstRate = 0;
        for (int i = 0; i < 3; ++i)
        {
            worst = std::fmax(worst, std::fabs(wp::wrapSigned(p.rot_[i].angle - wp::frac(ppq * k[i] / 4.0))) * 360.0);
            worstRate = std::fmax(worstRate, std::fabs(avgSpeed(t3, i, 16, 24) - 0.5 * k[i]) / (0.5 * k[i]));
        }
        check(worst < 3.0 && worstRate < 0.005, "3:5:7 synced to 1 Bar: 3, 5 and 7 turns every 7 bars, phase-locked (worst %.2f deg, rate %.2f %%)", worst, worstRate * 100);
    }

    // ===== 7. Vortex ====================================================================================
    std::printf("\n== Vortex ==\n");
    {
        const float bars[9] = {8, 8, 8, 6, 0, 4, 0, 0, 3};
        const Buf org = renderOrgan(secs(10), chords(0, 10, 2.5, {{60, 64, 67, 72}, {57, 60, 64, 69}}), bars, 0.5f);
        fresh(p); setDefaults(p); p.set(W::kMode, W::kModeVortex); p.set(W::kSpin, 100); p.reset();
        Trace tr; traceRun(p, 10.0, tr, Song(), nullptr, &org);
        check(std::fabs(avgSpeed(tr, 2, 7, 10) - 80.0) < 0.5, "Spin 100 %%: horn at %.1f rev/s (80)", avgSpeed(tr, 2, 7, 10));
        Buf oL, oR; fresh(p); setDefaults(p); p.set(W::kMode, W::kModeVortex); p.set(W::kSpin, 100); p.reset();
        runMono(p, org, oL, oR, 128);
        const double ri = db(rms(org, secs(2))), ro = db(rms(oL, secs(2)));
        check(finite(oL) && finite(oR) && peak(oL) < 2.0f && std::fabs(ro - ri) < 6.0, "80 rev/s is stable: peak %.2f, level %+.1f dB vs input", peak(oL), ro - ri);
        // sweep 0 -> 100 -> 0 in 3 s each way, with Doppler 200 %
        fresh(p); setDefaults(p); p.set(W::kMode, W::kModeVortex); p.set(W::kDoppler, 200); p.set(W::kAmDepth, 150); p.set(W::kSpin, 0); p.reset();
        const Buf org2 = renderOrgan(secs(8), chords(0, 8, 4, {{60, 64, 67, 72}}), bars, 0.5f);
        runMono(p, org2, oL, oR, 64, Song(), [&](long long s) { const double t = (double)s / SR; p.set(W::kSpin, (float)(t < 3 ? t / 3 * 100 : t < 6 ? (6 - t) / 3 * 100 : 0)); });
        check(finite(oL) && finite(oR) && peak(oL) < 2.0f && peak(oR) < 2.0f, "Spin swept 0-100-0 %% with Doppler 200 %% and AM 150 %%: finite, peak %.2f", std::fmax(peak(oL), peak(oR)));
        fresh(p); setDefaults(p); p.set(W::kMode, W::kModeVortex); p.set(W::kSpin, 0); p.reset();
        Trace t0; traceRun(p, 3, t0);
        check(std::fabs(avgSpeed(t0, 2, 0.5, 3) - 0.05) < 0.002, "Spin 0 %%: %.4f rev/s (a 20 s seasick wobble)", avgSpeed(t0, 2, 0.5, 3));
    }

    // ===== 8. Surge =====================================================================================
    std::printf("\n== Surge ==\n");
    {
        fresh(p); setDefaults(p); p.set(W::kSurge, 100); p.set(W::kResponse, 300); p.reset();
        Buf in(secs(16));
        for (size_t i = 0; i < in.size(); ++i)
        {
            const double t = (double)i / SR;
            const float a = (t >= 4 && t < 9) ? 0.5f : 0.003f;
            in[i] = a * (float)std::sin(TWO_PI * 330.0 * t);
        }
        Trace tr; traceRun(p, 16.0, tr, Song(), nullptr, &in);
        auto spAt = [&](double t) { for (size_t i = 0; i < tr.t.size(); ++i) if (tr.t[i] >= t) return tr.speed[2][i]; return 0.0f; };
        const float quiet = spAt(3.9f), loud = spAt(8.9f), after = spAt(15.9f);
        check(quiet < 0.9f, "Surge: quiet playing (-50 dBFS) leaves the horn at chorale (%.2f Hz)", quiet);
        check(loud > 0.85f * 6.8f, "  digging in (-6 dBFS) spins it up (%.2f Hz)", loud);
        check(after < 0.8f + 0.2f * 6.0f, "  backing off lets it coast down (%.2f Hz after 7 s)", after);
        // the coast follows the horn's Decel, not a jump
        float maxJump = 0; for (size_t i = 1; i < tr.t.size(); ++i) maxJump = std::fmax(maxJump, std::fabs(tr.speed[2][i] - tr.speed[2][i - 1]));
        check(maxJump < 0.3f, "  speed moves smoothly (largest step %.3f Hz per 64 samples)", maxJump);
    }

    // ===== 9. Clicks ====================================================================================
    std::printf("\n== No clicks ==\n");
    {
        const size_t n = secs(30);
        Buf in(n); for (size_t i = 0; i < n; ++i) { const double t = (double)i / SR; in[i] = 0.25f * (float)(std::sin(TWO_PI * 330 * t) + 0.7 * std::sin(TWO_PI * 523.25 * t)); }
        // steady reference: tremolo, nothing touched
        fresh(p); setDefaults(p); p.set(W::kSpeed, 1); p.reset();
        Buf rL, rR; runMono(p, Buf(in.begin(), in.begin() + (long)secs(6)), rL, rR, 64);
        const Buf rh = hp6k(rL); const float base = peak(Buf(rh.begin() + (long)secs(1), rh.end()));
        // everything that changes speed or structure, every second and a half
        fresh(p); setDefaults(p); p.reset();
        Song song; song.playing = true; song.bpm = 120;
        Buf oL, oR;
        runMono(p, in, oL, oR, 64, song, [&](long long s)
        {
            const int step = (int)(s / (long long)secs(1.5)); static int lastStep = -1;
            if (s == 0) lastStep = -1;
            if (step == lastStep) return; lastStep = step;
            switch (step)
            {
                case 1: p.set(W::kSpeed, 1); break;            case 2: p.set(W::kSpeed, 0); break;
                case 3: p.set(W::kFastHold, 1); break;         case 4: p.set(W::kFastHold, 0); break;
                case 5: p.set(W::kBrake, 1); break;            case 7: p.set(W::kPark, 180); break;
                case 8: p.set(W::kBrake, 0); break;            case 9: p.set(W::kSync, 1); break;
                case 10: p.set(W::kSpeed, 1); break;           case 11: p.set(W::kQuantise, 2); p.set(W::kSpeed, 0); break;
                case 12: p.set(W::kMode, W::kModeSpiral); break; case 13: p.set(W::kSpiral, 5); break;
                case 14: p.set(W::kSpeed, 1); break;           case 15: p.set(W::kMode, W::kModeVortex); break;
                case 16: p.set(W::kSpin, 90); break;           case 17: p.set(W::kSpin, 10); break;
                case 18: p.set(W::kMode, W::kModeClassic); p.set(W::kSync, 0); break;
                case 19: p.set(W::kMicAngle, 30); p.set(W::kDistance, 80); break;
                case 20: p.set(W::kOrbit, 100); break;         case 21: p.set(W::kSubmerge, 60); break;
                case 22: p.set(W::kSubmerge, 0); p.set(W::kOrbit, 0); break;
                case 23: p.set(W::kDrive, 40); break;          case 24: p.set(W::kCrossover, 2000); break;
                case 25: p.set(W::kBalance, -80); break;       case 26: p.set(W::kDoppler, 200); break;
                default: break;
            }
        });
        const Buf h = hp6k(oL), h2 = hp6k(oR);
        float worst = 0; double worstT = 0;
        for (size_t i = secs(0.5); i < secs(22.5); ++i)   // up to the Drive change (Drive adds real highs)
        {
            const float v = std::fmax(std::fabs(h[i]), std::fabs(h2[i]));
            if (v > worst) { worst = v; worstT = (double)i / SR; }
        }
        info("steady tremolo leaves %.1f dBFS above 6 kHz; the automation run leaves %.1f dBFS (at %.2f s)", db(base), db(worst), worstT);
        check(worst < std::fmax(4.0f * base, 0.002f), "speed changes, brake, park, sync, quantise, mode, Spiral, Vortex, mics, Orbit, Submerge: no clicks (peak above 6 kHz %.1f dBFS)", db(worst));
        check(finite(oL) && finite(oR), "  and finite throughout");
    }

    // ===== 10. NaN / denormals / random settings =========================================================
    std::printf("\n== Finite, no denormals ==\n");
    {
        fresh(p); setDefaults(p);
        p.set(W::kMode, W::kModeSpiral); p.set(W::kDrive, 70); p.set(W::kOrbit, 80); p.set(W::kSubmerge, 80); p.set(W::kBubbles, 100);
        p.set(W::kDistance, 100); p.reset();
        Buf in(secs(8), 0.0f);
        Buf tiny = noise(secs(2), 5, 1e-30f); std::copy(tiny.begin(), tiny.end(), in.begin());
        for (int k = 0; k < 6; ++k) in[secs(2.2 + 0.3 * k)] = 0.9f;
        Buf oL, oR; runMono(p, in, oL, oR, 128);
        const Buf tail(oL.begin() + (long)secs(6), oL.end());
        check(finite(oL) && finite(oR), "tiny noise (1e-30), impulses and silence through every stage: finite");
        check(subnormals(oL) + subnormals(oR) == 0, "  no denormal output samples (%d)", subnormals(oL) + subnormals(oR));
        check(peak(tail) < 1e-6f, "  silent after the input stops (tail peak %.2e)", peak(tail));
        // silence in, bubbles on: still silence (bubbles follow the input)
        fresh(p); setDefaults(p); p.set(W::kSubmerge, 100); p.set(W::kBubbles, 100); p.reset();
        runMono(p, silence(secs(3)), oL, oR, 128);
        check(peak(oL) == 0.0f && peak(oR) == 0.0f, "Submerge 100 %% + Bubbles 100 %% on silence: exact silence");
        // 300 random settings, 0.15 s each, loud noise
        fresh(p); setDefaults(p); p.reset();
        wp::Rng r; r.s = 12345; bool ok = true; float pk = 0;
        const Buf nz = noise(secs(0.15), 9, 0.7f);
        for (int k = 0; k < 300; ++k)
        {
            for (int i = 0; i < p.numParams(); ++i) if (i != W::kOutput) p.setNormalised(i, r.uni());
            Song s; s.playing = r.uni() < 0.5f; s.bpm = 60 + 120 * r.uni();
            runMono(p, nz, oL, oR, 32 + (int)(r.uni() * 480), s, nullptr, (long long)k * (long long)nz.size());
            ok &= finite(oL) && finite(oR); pk = std::fmax(pk, std::fmax(peak(oL), peak(oR)));
        }
        check(ok && pk < 6.0f, "300 random settings (random blocks 32-512, playing/stopped): finite, peak %.2f", pk);
    }

    // ===== 11. Mix 0 and levels ==========================================================================
    std::printf("\n== Levels ==\n");
    {
        fresh(p); setDefaults(p); p.set(W::kMix, 0); p.reset();
        const Buf nz = noise(secs(1), 11, 0.5f), nz2 = noise(secs(1), 12, 0.5f);
        Buf oL, oR; run(p, nz, nz2, oL, oR, 128);
        bool same = true; for (size_t i = 0; i < nz.size(); ++i) same &= oL[i] == nz[i] && oR[i] == nz2[i];
        check(same, "Mix 0 %%: output is the input, bit for bit");

        const float bars[9] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
        const Buf org = renderOrgan(secs(8), chords(0, 8, 2, {{48, 60, 64, 67}, {45, 57, 60, 64}, {41, 53, 57, 60}, {43, 55, 59, 62}}), bars, 0.5f);
        const double ri = db(rms(org, secs(1)));
        for (int pr = 0; pr < p.numPrograms(); ++pr)
        {
            fresh(p); program(p, pr); p.reset();
            run(p, org, org, oL, oR, 128);
            const double ro = db(0.5 * (rms(oL, secs(1)) + rms(oR, secs(1))));
            const double tol = pr == 0 ? 1.5 : 4.0;
            check(std::fabs(ro - ri) < tol && finite(oL), "program %-16s %+5.1f dB vs dry (organ chords)", p.programs_[(size_t)pr].name.c_str(), ro - ri);
        }
        // stereo: Mic Angle 0 is mono, 120 deg is wide
        fresh(p); setDefaults(p); p.set(W::kMicAngle, 0); p.set(W::kDistance, 0); p.reset();
        run(p, org, org, oL, oR, 128);
        double dmax = 0; for (size_t i = 0; i < oL.size(); ++i) dmax = std::fmax(dmax, std::fabs(oL[i] - oR[i]));
        fresh(p); setDefaults(p); p.set(W::kSpeed, 1); p.reset();
        Buf wL, wR; run(p, org, org, wL, wR, 128);
        double sd = 0, ss = 0; for (size_t i = secs(1); i < wL.size(); ++i) { sd += (wL[i] - wR[i]) * (wL[i] - wR[i]); ss += (wL[i] + wR[i]) * (wL[i] + wR[i]); }
        check(dmax < 1e-6 && sd / ss > 0.05, "Mic Angle 0 with Distance 0 is mono (max L-R %.1e); 120 deg gives side/mid %.1f dB", dmax, 10 * std::log10(sd / ss));
        // Submerge darkens
        auto hiBand = [&](float sub)
        {
            fresh(p); setDefaults(p); p.set(W::kSubmerge, sub); p.set(W::kBubbles, 0); p.reset();
            const Buf w = noise(secs(2), 21, 0.3f); Buf a, b; runMono(p, w, a, b, 128);
            wp::Svf h1, h2; h1.set(4000, (float)SR, 1.414f); h2.set(4000, (float)SR, 1.414f);
            Buf hh(a.size()); for (size_t i = 0; i < a.size(); ++i) hh[i] = h2.hp(h1.hp(a[i]));
            return db(rms(hh, secs(1)));
        };
        const double h0 = hiBand(0), h1 = hiBand(100);
        check(h0 - h1 > 25.0, "Submerge 100 %% takes %.1f dB off everything above 4 kHz", h0 - h1);
        // Orbit circles: L/R balance swings both ways at the Orbit rate
        fresh(p); setDefaults(p); p.set(W::kOrbit, 100); p.set(W::kOrbitRate, 0.5f); p.set(W::kMicAngle, 0); p.reset();
        runMono(p, noise(secs(6), 31, 0.3f), oL, oR, 128);
        double mx = -99, mn = 99;
        for (size_t a = secs(1); a + secs(0.05) < oL.size(); a += secs(0.05))
        {
            const double d = db(rms(oL, a, a + secs(0.05))) - db(rms(oR, a, a + secs(0.05)));
            mx = std::fmax(mx, d); mn = std::fmin(mn, d);
        }
        check(mx > 9 && mn < -9, "Orbit 100 %%: the sound swings %.1f dB left to %.1f dB right", mx, mn);
    }

    // ===== 1.1 ===========================================================================================
    const float orgBars[9] = {8, 8, 8, 4, 0, 3, 0, 0, 0};
    const Buf org11 = renderOrgan(secs(12), chords(0, 12, 2, {{48, 60, 64, 67}, {45, 57, 60, 64}, {41, 53, 57, 60}, {43, 55, 59, 62}}), orgBars, 0.5f);
    Buf drums11 = silence(secs(12)); addDrums(drums11, 120, 0, 12, 0.6f);
    Buf pad11 = silence(secs(12)); addPad(pad11, chords(0, 12, 3, {{48, 60, 63, 67}, {44, 56, 60, 63}}), 0.8f);
    struct Src { const char* name; const Buf* b; }; const Src srcs[3] = {{"organ", &org11}, {"drums", &drums11}, {"pad", &pad11}};
    auto lev = [](const Buf& l, const Buf& r, double a, double b) { const double x = rms(l, secs(a), secs(b)), y = rms(r, secs(a), secs(b)); return db(std::sqrt(0.5 * (x * x + y * y))); };
    auto toneAt = [](const Buf& b, double hz, double a, double e) { double c = 0, s = 0; const size_t n0 = secs(a), n1 = secs(e); for (size_t i = n0; i < n1; ++i) { const double w = 0.5 - 0.5 * std::cos(TWO_PI * (double)(i - n0) / (double)(n1 - n0)); c += w * b[i] * std::cos(TWO_PI * hz * i / SR); s += w * b[i] * std::sin(TWO_PI * hz * i / SR); } return db(4.0 * std::sqrt(c * c + s * s) / (double)(n1 - n0)); };

    // ===== 11b. Cabinets =================================================================================
    std::printf("\n== Cabinets ==\n");
    {
        static const char* nm[4] = {"Open", "Wood", "Small", "Torn"};
        double base[3] = {}; bool level = true; double mean[4] = {};
        double resp[4][5]; static const double hz[5] = {70, 180, 1300, 2100, 7000};
        for (int c = 0; c < 4; ++c)
        {
            for (int k = 0; k < 3; ++k)
            {
                fresh(p); setDefaults(p); p.set(W::kCabinet, (float)c); p.reset(); Buf l, r; runMono(p, *srcs[k].b, l, r, 128);
                const double v = lev(l, r, 1, 12); if (c == 0) base[k] = v;
                if (k != 1) mean[c] += (v - base[k]) / 2; info("%-6s %-6s %+5.1f dB against Open, peak %.2f", nm[c], srcs[k].name, v - base[k], std::fmax(peak(l), peak(r)));
            }
            if (std::fabs(mean[c]) > 1.0) level = false;
            for (int h = 0; h < 5; ++h) { fresh(p); setDefaults(p); p.set(W::kCabinet, (float)c); p.set(W::kAmDepth, 0); p.set(W::kDoppler, 0); p.set(W::kDistance, 0); p.reset(); Buf l, r; runMono(p, sine(secs(1.5), hz[h], 0.04f), l, r, 128); resp[c][h] = lev(l, r, 0.5, 1.5); }
        }
        info("means: Wood %+.2f, Small %+.2f, Torn %+.2f dB", mean[1], mean[2], mean[3]);
        check(level, "every cabinet is as loud as Open on organ and pad (within 1 dB)");
        for (int c = 1; c < 4; ++c) info("%-6s against Open: 70 Hz %+.1f, 180 Hz %+.1f, 1.3 kHz %+.1f, 2.1 kHz %+.1f, 7 kHz %+.1f dB", nm[c], resp[c][0] - resp[0][0], resp[c][1] - resp[0][1], resp[c][2] - resp[0][2], resp[c][3] - resp[0][3], resp[c][4] - resp[0][4]);
        auto rel = [&](int c, int a, int b) { return (resp[c][a] - resp[0][a]) - (resp[c][b] - resp[0][b]); };
        check(rel(1, 1, 2) > 6 && rel(1, 1, 4) > 6, "Wood is chesty: 180 Hz stands over the mids and the top");
        check(rel(2, 2, 0) > 15 && rel(2, 2, 4) > 8, "Small is all middle");
        auto dirt = [&](float amp) { fresh(p); setDefaults(p); p.set(W::kCabinet, 3); p.set(W::kAmDepth, 0); p.set(W::kDoppler, 0); p.set(W::kDistance, 0); p.reset(); Buf l, r; runMono(p, sine(secs(2), 90, amp), l, r, 128); wp::Svf a, b; a.set(900, (float)SR, 1.414f); b.set(900, (float)SR, 1.414f); Buf h(l.size()); for (size_t i = 0; i < l.size(); ++i) h[i] = b.hp(a.hp(l[i])); return db(rms(h, secs(1))) - db(rms(l, secs(1))); };
        const double dq = dirt(0.03f), dl = dirt(0.5f);
        check(dl > dq + 15 && dl > -35, "Torn rattles when it is played hard: %.0f dB of buzz loud, %.0f dB quiet", dl, dq);
    }

    // ===== 11c. Tube =====================================================================================
    std::printf("\n== Tube drive ==\n");
    {
        double lo = 99, hi = -99;
        for (float d : {15.0f, 40.0f, 70.0f, 100.0f}) for (const Src& s : srcs)
        {
            double v[3];
            for (int k = 0; k < 3; ++k) { fresh(p); setDefaults(p); p.set(W::kDrive, k ? d : 0); p.set(W::kDriveType, k == 2 ? 1 : 0); p.reset(); Buf l, r; runMono(p, *s.b, l, r, 128); v[k] = lev(l, r, 1, 12); }
            info("Drive %3.0f %-6s Valve %+5.1f dB, Tube %+5.1f dB against clean", d, s.name, v[1] - v[0], v[2] - v[0]);
            lo = std::fmin(lo, v[2] - v[0]); hi = std::fmax(hi, v[2] - v[0]);
        }
        check(lo > -4 && hi < 6, "Tube keeps the level: %+.1f to %+.1f dB across Drive", lo, hi);
        auto alias = [&](int type)      // 5111 Hz: everything that is not a multiple of it is a fold-back
        {
            fresh(p); setDefaults(p); p.set(W::kDrive, 100); p.set(W::kDriveType, (float)type); p.set(W::kAmDepth, 0); p.set(W::kDoppler, 0); p.set(W::kDistance, 0); p.reset();
            Buf l, r; runMono(p, sine(secs(2), 5111, 0.5f), l, r, 128);
            double worst = -200; for (int k = 5; k <= 24; ++k) { double f = std::fmod(5111.0 * k, SR); if (f > SR / 2) f = SR - f; worst = std::fmax(worst, toneAt(l, f, 0.5, 1.5)); }
            return worst - toneAt(l, 5111, 0.5, 1.5);
        };
        const double a0 = alias(0), a1 = alias(1);
        check(a1 < a0 - 25 && a1 < -50, "Tube has no fizz: worst fold-back %.0f dB (Valve %.0f dB)", a1, a0);
    }

    // ===== 11d. Stereo input =============================================================================
    std::printf("\n== Stereo input ==\n");
    {
        Buf a, b, c, d; bool same = true;
        for (int mode : {0, 1, 2})
        {
            for (int st : {0, 1}) { fresh(p); setDefaults(p); p.set(W::kMode, (float)mode); p.set(W::kDrive, 40); p.set(W::kDriveType, 1); p.set(W::kCabinet, 1); p.set(W::kStereoIn, (float)st); p.reset(); runMono(p, org11, st ? c : a, st ? d : b, 128); }
            for (size_t i = 0; i < a.size(); ++i) if (a[i] != c[i] || b[i] != d[i]) same = false;
        }
        check(same, "a mono track sounds exactly the same on Stereo as on Mono, in every mode");
        fresh(p); setDefaults(p); p.set(W::kStereoIn, 1); p.set(W::kDistance, 0); p.reset(); run(p, org11, drums11, a, b, 128);
        fresh(p); setDefaults(p); p.set(W::kDistance, 0); p.reset(); runMono(p, org11, c, d, 128);
        double e = 0; for (size_t i = 0; i < a.size(); ++i) e = std::fmax(e, std::fabs(a[i] - c[i]));
        check(e < 1e-6, "left stays left: the left side is exactly what the left input alone gives");
    }

    // ===== 11e. Tape brake ===============================================================================
    std::printf("\n== Tape brake ==\n");
    {
        // Mix 0: only the tape between in and out
        const Buf in = sine(secs(8), 1000, 0.3f); Buf l, r;
        auto go = [&](const Buf& x, double on, double off, float T, Buf& ol, Buf& orr, int block = 128) { fresh(p); setDefaults(p); p.set(W::kMix, 0); p.set(W::kBrakeType, 1); p.set(W::kTapeTime, T); p.reset(); runMono(p, x, ol, orr, block, Song(), [&](long long s) { p.set(W::kBrakeHold, (double)s >= on * SR && (double)s < off * SR ? 1.0f : 0.0f); }); };
        auto pitch = [&](const Buf& b, double t) { int z = 0; size_t f = 0, la = 0; for (size_t i = secs(t - 0.02) + 1; i < secs(t + 0.02); ++i) if (b[i - 1] < 0 && b[i] >= 0) { if (!z) f = i; la = i; ++z; } return z > 1 ? (z - 1) * SR / (double)(la - f) : 0.0; };
        go(in, 1.0, 4.0, 1.0f, l, r);
        const double p1 = pitch(l, 1.25), p2 = pitch(l, 1.5), p3 = pitch(l, 4.5);
        check(std::fabs(p1 - 750) < 25 && std::fabs(p2 - 500) < 25, "braking drags the pitch down evenly: %.0f Hz a quarter of the way, %.0f Hz half way", p1, p2);
        check(db(rms(l, secs(2.2), secs(3.9))) < -120, "stopped is silent");
        check(std::fabs(p3 - 500) < 25, "letting go winds it back up: %.0f Hz half way", p3);
        go(drums11, 1.0, 4.0, 1.0f, l, r);
        double e = 0; for (size_t i = secs(5.05); i < l.size(); ++i) e = std::fmax(e, std::fabs(l[i] - drums11[i]));
        check(e == 0.0, "and lands exactly in time: from then on the output is the input");
        double worst = -200, wp6 = 0;
        for (double off : {1.05, 1.3, 1.6, 1.99, 2.5}) for (float T : {0.1f, 1.0f, 4.0f})
        {
            const Buf low = sine(secs(12), 220, 0.4f); go(low, 1.0, off, T, l, r, 97);
            worst = std::fmax(worst, db(rms(hp6k(l), secs(0.5)))); wp6 = std::fmax(wp6, db(peak(hp6k(l))));
            double q = 0; for (size_t i = secs(off + 2 * T + 0.2); i < l.size(); ++i) q = std::fmax(q, std::fabs(l[i] - low[i])); if (q != 0.0) worst = 99;
        }
        check(worst < -60, "let go at any moment, any time: no clicks (above 6 kHz %.0f dBFS) and always back in time", worst);
        go(in, 1.0, 1.0, 1.0f, l, r); double q = 0; for (size_t i = 0; i < l.size(); ++i) q = std::fmax(q, std::fabs(l[i] - in[i]));
        check(q == 0.0, "until you brake, it does nothing at all");
        fresh(p); setDefaults(p); p.set(W::kBrake, 1); p.set(W::kBrakeType, 1); p.reset(); runMono(p, org11, l, r, 128, Song(), [&](long long s) { if (s > (long long)secs(3)) p.set(W::kBrake, 0); });
        check(rms(l, 0, secs(2.9)) < 1e-7 && db(rms(l, secs(5), secs(8))) > -30, "a song that opens with the tape stopped opens silent, and starts when the brake is let go");
    }

    // ===== 11f. Plunge ===================================================================================
    std::printf("\n== Plunge ==\n");
    {
        Song s; s.playing = true; s.bpm = 120;
        fresh(p); setDefaults(p); p.set(W::kPlungeTime, 3); p.set(W::kPlungeTo, 90); p.reset();
        Trace tr; traceRun(p, 9, tr, s, [&](long long i) { p.set(W::kPlunge, (double)i >= 2 * SR && (double)i < 5 * SR ? 1.0f : 0.0f); });
        const double top = wp::spinHz(90), half = avgSpeed(tr, 2, 2.95, 3.05), full = avgSpeed(tr, 2, 4.2, 4.8), back = avgSpeed(tr, 2, 8.4, 9.0), drum = avgSpeed(tr, 0, 8.4, 9.0);
        check(std::fabs(full / top - 1) < 0.02, "one bar down it is at the bottom: %.1f of %.1f rev/s", full, top);
        check(std::fabs(half / std::sqrt(0.8 * top) - 1) < 0.15, "half way it is at %.1f rev/s: an even climb to the ear", half);
        check(std::fabs(back - 0.8) < 0.08 && drum < 1.2, "let go and it is back at chorale: horn %.2f, drum %.2f rev/s", back, drum);
        double lo = 0, hi = 0, land = 0, burst = -99, pk = 0, clk = -200; std::string wl, wh, wa, wb;
        for (int pr = 0; pr < p.numPrograms(); ++pr) for (const Src& in : srcs)
        {
            Buf a, b, x, y;
            for (int k = 0; k < 2; ++k)
            {
                fresh(p); program(p, pr); p.set(W::kPlungeTime, 2); p.set(W::kAuto, 0); p.reset();
                runMono(p, *in.b, k ? x : a, k ? y : b, 128, s, [&](long long i) { p.set(W::kPlunge, k && (double)i >= 3 * SR && (double)i < 6 * SR ? 1.0f : 0.0f); });
            }
            const std::string who = p.programs_[(size_t)pr].name + "/" + in.name;
            const bool silentProg = lev(a, b, 3, 12) < -70; if (silentProg) continue;
            const double h = lev(x, y, 4.2, 6) - lev(a, b, 4.2, 6), e = lev(x, y, 9, 12) - lev(a, b, 9, 12);
            const double g = db(std::fmax(peak(Buf(x.begin() + secs(6), x.begin() + secs(8))), peak(Buf(y.begin() + secs(6), y.begin() + secs(8))))) - db(std::fmax(peak(a), peak(b)));
            if (h < lo) { lo = h; wl = who; } if (h > hi) { hi = h; wh = who; } if (std::fabs(e) > std::fabs(land)) { land = e; wa = who; } if (g > burst) { burst = g; wb = who; }
            pk = std::fmax(pk, std::fmax(peak(x), peak(y)));
        }
        info("held %+.1f (%s) to %+.1f dB (%s); after %+.1f (%s); loudest on the way back %+.1f dB over the program's own peak (%s); peak %.2f", lo, wl.c_str(), hi, wh.c_str(), land, wa.c_str(), burst, wb.c_str(), pk);
        check(lo > -5 && hi < 5, "Plunge keeps the level on every program");
        check(std::fabs(land) < 1.0, "and leaves it where it was");
        check(burst < 3.0, "no burst on the way back");
        for (int mode : {0, 1, 2})
        {
            fresh(p); setDefaults(p); p.set(W::kMode, (float)mode); p.set(W::kPlungeTime, 0); p.set(W::kPlungeTo, 70); p.reset(); Buf l, r;
            runMono(p, sine(secs(8), 220, 0.4f), l, r, 128, s, [&](long long i) { p.set(W::kPlunge, (i / (long long)secs(0.7)) & 1 ? 1.0f : 0.0f); p.set(W::kBrake, (i / (long long)secs(1.9)) & 1 ? 1.0f : 0.0f); });
            clk = std::fmax(clk, db(rms(hp6k(l), secs(0.5))));
        }
        check(clk < -60, "no clicks, mashed together with the Brake (above 6 kHz %.0f dBFS)", clk);
        // the switches that rebuild the cabinet
        fresh(p); setDefaults(p); p.set(W::kDrive, 20); p.reset(); Buf l, r;
        runMono(p, sine(secs(8), 220, 0.4f), l, r, 128, s, [&](long long i) { const int q = (int)(i / (long long)secs(0.5)); p.set(W::kCabinet, (float)(q % 4)); p.set(W::kDriveType, (float)((q / 2) & 1)); p.set(W::kStereoIn, (float)((q / 3) & 1)); });
        const double ck = db(rms(hp6k(l), secs(0.5)));
        check(ck < -50 && finite(l), "changing Cabinet, Drive Type and Input while it plays is click-free (above 6 kHz %.0f dBFS)", ck);
        // held buttons are not saved
        p.set(W::kPlunge, 1); p.set(W::kFastHold, 1); p.set(W::kBrakeHold, 1); const std::vector<uint8_t> st = p.internalSaveState();
        W q; q.prepare(SR, 512); q.internalLoadState(st.data(), st.size());
        check(!q.getBool(W::kPlunge) && !q.getBool(W::kFastHold) && !q.getBool(W::kBrakeHold), "a song never opens with a button held");
    }

    // ===== 11g. The picture ==============================================================================
    {
        auto turns = [&](double sec, int& n) { double u = 0; float pv = p.get(W::kTurn); n = 0; const Buf z = silence(secs(sec)); Buf l, r; runMono(p, z, l, r, 128, Song(), [&](long long) { const float v = p.get(W::kTurn); if (v != pv) { double d = (v - pv) * 23.0 / 24.0; d -= std::floor(d + 0.5); u += d; ++n; pv = v; } }); return u / sec; };
        int n1, n2, n3; fresh(p); setDefaults(p); p.reset(); const double slow = turns(5, n1);
        p.set(W::kSpeed, 1); p.reset(); const double fast = turns(5, n2);
        p.set(W::kBrake, 1); p.reset(); turns(0.2, n3); const double still = turns(2, n3);
        check(std::fabs(slow - 0.8) < 0.05 && fast > 3 && fast < 4.2 && still == 0 && n2 / 5 < 36, "the picture turns with the horn: %.2f a second slow, %.2f fast (levelled off), still when braked; %d updates a second at most", slow, fast, n2 / 5);
    }

    // ===== 12. CPU ======================================================================================
    std::printf("\n== CPU (desktop, one core, 44.1 kHz, blocks of 128) ==\n");
    {
        const Buf nz = noise(secs(20), 41, 0.3f);
        struct Case { const char* name; std::function<void(W&)> set; };
        std::vector<Case> cases = {
            {"Classic", [](W& q) { q.set(W::kSpeed, 1); }},
            {"Spiral", [](W& q) { q.set(W::kMode, W::kModeSpiral); }},
            {"Vortex 80 Hz", [](W& q) { q.set(W::kMode, W::kModeVortex); q.set(W::kSpin, 100); }},
            {"1.1 Everything", [](W& q) { q.set(W::kMode, W::kModeSpiral); q.set(W::kDrive, 50); q.set(W::kDriveType, 1); q.set(W::kCabinet, 3); q.set(W::kStereoIn, 1); q.set(W::kOrbit, 70); q.set(W::kSubmerge, 70); q.set(W::kBubbles, 100); q.set(W::kDistance, 80); q.set(W::kSync, 1); }},
            {"Tube, Wood", [](W& q) { q.set(W::kDrive, 50); q.set(W::kDriveType, 1); q.set(W::kCabinet, 1); }},
            {"Stereo input", [](W& q) { q.set(W::kStereoIn, 1); }},
            {"Everything", [](W& q) { q.set(W::kMode, W::kModeSpiral); q.set(W::kDrive, 50); q.set(W::kOrbit, 70); q.set(W::kSubmerge, 70); q.set(W::kBubbles, 100); q.set(W::kDistance, 80); q.set(W::kSync, 1); }},
        };
        double worst = 0;
        for (auto& c : cases)
        {
            fresh(p); setDefaults(p); c.set(p); p.reset();
            Song s; s.playing = true;
            Buf oL, oR;
            const auto t0 = std::chrono::steady_clock::now();
            runMono(p, nz, oL, oR, 128, s);
            const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const double pct = 100.0 * el / 20.0;
            worst = std::fmax(worst, pct);
            info("%-14s %.3f %% of a core", c.name, pct);
        }
        check(worst < 0.6, "worst case %.3f %% of a desktop core (MPC is roughly 10-20x slower)", worst);
    }

    // ===== Demo =========================================================================================
    std::printf("\n== Demo ==\n");
    {
        Buf demoL, demoR;
        std::vector<std::pair<double, std::string>> marks;
        auto append = [&](const char* name, const Buf& l, const Buf& r)
        {
            marks.push_back({(double)demoL.size() / SR, name});
            demoL.insert(demoL.end(), l.begin(), l.end()); demoR.insert(demoR.end(), r.begin(), r.end());
            const size_t gap = secs(0.6); demoL.insert(demoL.end(), gap, 0.0f); demoR.insert(demoR.end(), gap, 0.0f);
        };
        const std::vector<std::vector<int>> prog1 = {{48, 60, 64, 67, 72}, {45, 57, 60, 64, 69}, {41, 53, 57, 60, 65}, {43, 55, 59, 62, 67}};
        const std::vector<std::vector<int>> prog2 = {{50, 62, 65, 69, 72}, {55, 62, 65, 67, 71}, {48, 60, 64, 67, 71}, {48, 60, 63, 67, 70}};
        const float jazz[9] = {8, 8, 8, 0, 0, 0, 0, 0, 0};
        const float full[9] = {8, 8, 8, 8, 0, 6, 0, 4, 6};
        const float gospel[9] = {8, 6, 8, 8, 4, 5, 0, 3, 4};

        // 1. Classic: chorale, ramp to tremolo, back, brake, release
        {
            const double D = 30;
            const Buf org = renderOrgan(secs(D), chords(0, D, 2.5, prog1), jazz, 0.45f);
            fresh(p); program(p, programNamed(p, "Classic Chorale")); p.reset(); Buf l, r;
            runMono(p, org, l, r, 128, Song(), [&](long long s)
            {
                const double t = (double)s / SR;
                p.set(W::kSpeed, (t > 6 && t < 15) ? 1 : 0);
                p.set(W::kBrake, (t > 20 && t < 26) ? 1 : 0);
            });
            append("Classic: chorale, Fast at 6 s, Slow at 15 s, Brake 20-26 s (parks), released", l, r);
        }
        // 2. Growl cabinet
        {
            const double D = 12;
            const Buf org = renderOrgan(secs(D), chords(0, D, 1.5, prog2), full, 0.6f);
            fresh(p); program(p, programNamed(p, "Growl Cabinet")); p.reset(); Buf l, r; runMono(p, org, l, r, 128);
            append("Growl Cabinet: Drive 62 %, tremolo", l, r);
        }
        // 3. Sync: drums + organ at 110 BPM, quantised to the bar, Slow/Fast every 2 bars
        {
            Song song; song.playing = true; song.bpm = 110;
            const double bar = 4 * 60.0 / 110.0, D = 8 * bar;
            Buf mix = renderOrgan(secs(D), chords(0, D, bar, prog1, 0.05), jazz, 0.35f);
            addDrums(mix, 110, 0, D, 0.5f);
            fresh(p); program(p, programNamed(p, "Synced Spin")); p.reset(); Buf l, r;
            runMono(p, mix, l, r, 128, song, [&](long long s) { const double t = (double)s / SR; p.set(W::kSpeed, ((int)((t + 0.4 * bar) / (2 * bar)) % 2) ? 1 : 0); });
            append("Synced Spin: 110 BPM, half note / 1/16, Fast pressed mid-bar lands on the bar", l, r);
        }
        // 4. Spiral pad
        {
            Song song; song.playing = true; song.bpm = 90;
            const double D = 22;
            Buf pad(secs(D), 0.0f);
            addPad(pad, chords(0, D - 1, 5.3, {{50, 57, 62, 65, 69}, {46, 53, 58, 62, 65}, {43, 50, 55, 58, 62}, {45, 52, 57, 61, 64}}, 0.0), 0.5f);
            fresh(p); program(p, programNamed(p, "Spiral Pad")); p.reset(); Buf l, r; runMono(p, pad, l, r, 128, song);
            append("Spiral Pad: 3:5:7 locked to the bar at 90 BPM, a little Orbit", l, r);
        }
        // 5. Spiral drum loop
        {
            Song song; song.playing = true; song.bpm = 100;
            const double D = 4 * 4 * 60.0 / 100.0 * 2;
            Buf dr(secs(D), 0.0f); addDrums(dr, 100, 0, D, 0.6f);
            fresh(p); setDefaults(p); p.set(W::kMode, W::kModeSpiral); p.set(W::kSpiral, 0); p.set(W::kSync, 1); p.set(W::kSlowDiv, 3);
            p.set(W::kFastDiv, 5); p.set(W::kMix, 80); p.set(W::kMicAngle, 160); p.reset();
            Buf l, r; runMono(p, dr, l, r, 128, song, [&](long long s) { p.set(W::kSpeed, (double)s / SR > D / 2 ? 1 : 0); });
            append("Spiral on drums: 2:3:4 at a quarter note, then an eighth", l, r);
        }
        // 6. Vortex sweep
        {
            const double D = 24;
            const Buf org = renderOrgan(secs(D), chords(0, D, 3, prog2), full, 0.45f);
            fresh(p); program(p, programNamed(p, "Vortex Shimmer")); p.set(W::kMix, 85); p.reset(); Buf l, r;
            runMono(p, org, l, r, 64, Song(), [&](long long s)
            {
                const double t = (double)s / SR;
                const double spin = t < 3 ? 10 : t < 13 ? 10 + (t - 3) / 10 * 88 : t < 17 ? 98 : 98 - (t - 17) / 7 * 70;
                p.set(W::kSpin, (float)spin);
            });
            append("Vortex: Spin from a 0.1 Hz wobble up through tremolo to ~70 Hz shimmer and back", l, r);
        }
        // 7. Surge
        {
            const double D = 22;
            auto expr = [](double t) { const double ph = std::fmod(t, 5.5) / 5.5; return (float)(0.12 + 0.88 * std::pow(std::sin(3.14159 * ph), 2.0)); };
            const Buf org = renderOrgan(secs(D), chords(0, D, 1.375, prog1), gospel, 0.6f, expr);
            fresh(p); program(p, programNamed(p, "Gospel Swell")); p.reset(); Buf l, r; runMono(p, org, l, r, 128);
            append("Gospel Swell (Surge): swells spin the rotors up, the soft parts let them coast", l, r);
        }
        // 8. Submerge: organ sinks and comes back up, then drums underwater
        {
            const double D = 22;
            Buf org = renderOrgan(secs(D), chords(0, D, 2.75, prog2), jazz, 0.45f);
            addDrums(org, 96, 14, 8, 0.4f);
            fresh(p); program(p, programNamed(p, "Submerged Organ")); p.reset(); Buf l, r;
            runMono(p, org, l, r, 128, Song(), [&](long long s)
            {
                const double t = (double)s / SR;
                p.set(W::kSubmerge, (float)(t < 2 ? 0 : t < 8 ? (t - 2) / 6 * 85 : t < 12 ? 85 : t < 14 ? 85 - (t - 12) * 25 : 35 + (t - 14) / 8 * 50));
            });
            append("Submerge: the cabinet sinks to 85 %, surfaces, then drums go under with bubbles", l, r);
        }
        // 9. Orbit: drums + pad circling, one turn per bar
        {
            Song song; song.playing = true; song.bpm = 100;
            const double bar = 2.4, D = 8 * bar;
            Buf mix(secs(D), 0.0f); addDrums(mix, 100, 0, D, 0.5f);
            addPad(mix, chords(0, D, 2 * bar, {{57, 64, 69, 72}, {53, 60, 65, 69}}, 0.0), 0.3f);
            fresh(p); program(p, programNamed(p, "Orbiting Loop")); p.reset(); Buf l, r; runMono(p, mix, l, r, 128, song);
            append("Orbiting Loop: one circle per bar round the listener", l, r);
        }

        // normalise to -1 dBFS
        float pk = std::fmax(peak(demoL), peak(demoR));
        const float g = pk > 0 ? 0.891f / pk : 1.0f;
        for (auto& v : demoL) v *= g; for (auto& v : demoR) v *= g;
        writeWav(demoPath, demoL, demoR);
        info("wrote %s (%.1f s, gain %+.1f dB to -1 dBFS)", demoPath, demoL.size() / SR, db(g));
        for (auto& m : marks) info("  %6.1f s  %s", m.first, m.second.c_str());
    }

    std::printf("\n%d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
