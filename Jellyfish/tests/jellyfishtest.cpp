// Jellyfish render test: does every engine show its signature (moving flanger notches, N/2 phaser notches,
// an accurate frequency shift, a through-zero null), do the barber poles run on without seams, is Morph
// click-free, do synced rates and Pulse lock to the song, does Sides keep the centre, does feedback stay
// bounded, is everything finite and denormal-free, and what does it cost with both slots running?
// Also renders the demo (build/jellyfish-demo.wav).
//
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework -Isrc tests/jellyfishtest.cpp -o tests/build/jellyfishtest
//   tests/build/jellyfishtest [demo.wav]          (run from plugins/Jellyfish; log goes to stdout)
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
#include <complex>

#define private public
#define protected public
#include "../src/Jellyfish.cpp"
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
typedef Jellyfish J;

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

static void run(J& p, const Buf& inL, const Buf& inR, Buf& outL, Buf& outR, int block = 128,
                const Song& song = Song(), std::function<void(long long)> between = nullptr)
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
        ctx.transport.ppqPos = ppqAt(song, (long long)s);
        { mpc::ScopedDenormalsOff ftz; p.process(ctx); }
        std::copy(l.begin(), l.begin() + m, outL.begin() + (long)s);
        std::copy(r.begin(), r.begin() + m, outR.begin() + (long)s);
    }
}
static void runMono(J& p, const Buf& in, Buf& outL, Buf& outR, int block = 128, const Song& song = Song(),
                    std::function<void(long long)> between = nullptr)
{ run(p, in, in, outL, outR, block, song, between); }

static void fresh(J& p) { p.internalSetSampleRate(SR); p.prepare(SR, 512); p.reset(); }
static void setDefaults(J& p) { for (int i = 0; i < p.numParams(); ++i) p.set(i, p.param(i).def); }
static void program(J& p, int prog)
{
    const auto& pv = p.programs_[(size_t)prog].plainValues;
    for (int i = 0; i < p.numParams(); ++i) p.set(i, pv[(size_t)i]);
}
// Defaults, slot A = engine (B off), then the caller's tweaks, then prepare/reset.
static void setup(J& p, int engineA, std::function<void(J&)> tweak = nullptr)
{
    setDefaults(p);
    p.set(kAEngine, (float)engineA);
    p.set(kBEngine, (float)kOff);
    if (tweak) tweak(p);
    fresh(p);
}

// ---------------------------------------------------------------------------------------------------
// Signals and measurements
// ---------------------------------------------------------------------------------------------------
static size_t secs(double s) { return (size_t)(s * SR); }
static Buf sine(size_t n, double hz, float amp) { Buf b(n); for (size_t i = 0; i < n; ++i) b[i] = amp * (float)std::sin(TWO_PI * hz * (double)i / SR); return b; }
static Buf silence(size_t n) { return Buf(n, 0.0f); }
static Buf noise(size_t n, uint32_t seed, float amp)
{
    Buf b(n); uint32_t x = seed;
    for (size_t i = 0; i < n; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; b[i] = amp * ((float)(x >> 8) / 8388608.0f - 1.0f); }
    return b;
}
static double rms(const Buf& b, size_t a = 0, size_t e = 0)
{
    if (e == 0 || e > b.size()) e = b.size();
    double s = 0; for (size_t i = a; i < e; ++i) s += (double)b[i] * b[i];
    return std::sqrt(s / (double)std::max<size_t>(1, e - a));
}
static double db(double x) { return 20.0 * std::log10(x + 1e-12); }
static float peak(const Buf& b, size_t a = 0, size_t e = 0)
{
    if (e == 0 || e > b.size()) e = b.size();
    float m = 0; for (size_t i = a; i < e; ++i) m = std::fmax(m, std::fabs(b[i])); return m;
}
static bool finite(const Buf& b) { for (float v : b) if (!std::isfinite(v)) return false; return true; }
static int subnormals(const Buf& b) { int c = 0; for (float v : b) if (v != 0.0f && std::fabs(v) < 1.17549435e-38f) ++c; return c; }
static Buf mid(const Buf& l, const Buf& r) { Buf m(l.size()); for (size_t i = 0; i < l.size(); ++i) m[i] = 0.5f * (l[i] + r[i]); return m; }
static double corr(const Buf& a, const Buf& b, size_t s, size_t e)
{
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = s; i < e; ++i) { ab += (double)a[i] * b[i]; aa += (double)a[i] * a[i]; bb += (double)b[i] * b[i]; }
    return ab / std::sqrt(aa * bb + 1e-30);
}
// Peak of the second difference: a click detector (a step or a kink shows up as a spike).
static double d2peak(const Buf& b, size_t s, size_t e)
{
    double m = 0;
    for (size_t i = std::max<size_t>(s, 2); i < e && i < b.size(); ++i) m = std::fmax(m, std::fabs((double)b[i] - 2.0 * b[i - 1] + b[i - 2]));
    return m;
}
// Goertzel magnitude (normalised so a full-scale sine of amplitude A reads A).
static double tone(const Buf& b, double hz, size_t s, size_t e)
{
    const double w = TWO_PI * hz / SR, c = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = s; i < e; ++i) { const double s0 = b[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
    return 2.0 * std::sqrt(re * re + im * im) / (double)(e - s);
}

static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -TWO_PI / (double)len;
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1);
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wl;
            }
        }
    }
}
// Magnitude response (dB) of an impulse response, N bins (N = 8192 -> 5.4 Hz resolution).
static std::vector<double> magDb(const Buf& ir, size_t N = 8192)
{
    std::vector<std::complex<double>> a(N);
    for (size_t i = 0; i < N && i < ir.size(); ++i) a[i] = ir[i];
    fft(a);
    std::vector<double> m(N / 2);
    for (size_t k = 0; k < N / 2; ++k) m[k] = db(std::abs(a[k]));
    return m;
}
static double binHz(size_t k, size_t N = 8192) { return (double)k * SR / (double)N; }

// Notches: contiguous regions below `thr` dB between lo and hi Hz. Returns each region's deepest frequency.
static std::vector<double> notches(const std::vector<double>& m, double lo, double hi, double thr = -20.0)
{
    std::vector<double> out;
    const size_t N = m.size() * 2;
    bool in = false; double best = 1e9; size_t bk = 0;
    for (size_t k = 1; k < m.size(); ++k)
    {
        const double f = binHz(k, N);
        if (f < lo || f > hi) { if (in) { out.push_back(binHz(bk, N)); in = false; } continue; }
        if (m[k] < thr) { if (!in) { in = true; best = 1e9; } if (m[k] < best) { best = m[k]; bk = k; } }
        else if (in) { out.push_back(binHz(bk, N)); in = false; }
    }
    if (in) out.push_back(binHz(bk, N));
    return out;
}

// Impulse response of the plugin (left channel) with the song stopped at `ppq` (LFOs locked, if synced,
// to that position: a very slow synced LFO is effectively frozen there).
static Buf impulseAt(J& p, double ppq, double bpm, size_t len = 8192, int ch = 0)
{
    const size_t pre = secs(0.3);
    Buf in(pre + len, 0.0f); in[pre] = 0.5f;
    Buf oL, oR; Song s; s.playing = true; s.bpm = bpm; s.ppqStart = ppq - (double)pre * bpm / (60.0 * SR);
    runMono(p, in, oL, oR, 128, s);
    const Buf& o = ch == 0 ? oL : oR;
    Buf ir(len); for (size_t i = 0; i < len; ++i) ir[i] = o[pre + i] * 2.0f;
    return ir;
}

// Log-frequency shift of one magnitude response relative to another (grid points of 1/32 octave;
// positive = the pattern moved up).
static int logShift(const std::vector<double>& a, const std::vector<double>& b, double lo = 120.0, double hi = 7000.0)
{
    const int P = (int)std::floor(std::log2(hi / lo) * 32.0);
    auto sample = [&](const std::vector<double>& m, double f) {
        const double k = f * 8192.0 / SR; const size_t i = (size_t)k; const double t = k - (double)i;
        return m[i] * (1 - t) + m[i + 1] * t; };
    std::vector<double> A(P), B(P);
    for (int i = 0; i < P; ++i) { const double f = lo * std::exp2(i / 32.0); A[(size_t)i] = sample(a, f); B[(size_t)i] = sample(b, f); }
    auto demean = [](std::vector<double>& v) { double s = 0; for (double x : v) s += x; s /= (double)v.size(); for (double& x : v) x -= s; };
    demean(A); demean(B);
    int best = 0; double bc = -1e30;
    for (int lag = -16; lag <= 16; ++lag)
    {
        double c = 0;
        for (int i = 20; i < P - 20; ++i) c += A[(size_t)i] * B[(size_t)(i + lag)];
        if (c > bc) { bc = c; best = lag; }
    }
    return best;    // B(i) = A(i - s) when B is A moved up by s points: the correlation peaks at lag = s
}

// RMS envelope in windows of w samples.
static std::vector<double> envelope(const Buf& b, size_t w, size_t s = 0, size_t e = 0)
{
    if (e == 0 || e > b.size()) e = b.size();
    std::vector<double> v;
    for (size_t i = s; i + w <= e; i += w) v.push_back(rms(b, i, i + w));
    return v;
}

// ---------------------------------------------------------------------------------------------------
// Demo sources
// ---------------------------------------------------------------------------------------------------
struct Rnd { uint32_t x = 12345; float bi() { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) / 8388608.0f - 1.0f; } };
static double mtof(double n) { return 440.0 * std::pow(2.0, (n - 69.0) / 12.0); }

// Plucked string (Karplus-Strong with a little body): a guitar-ish line.
static void addPluck(Buf& out, double t0, double note, float vel, double dur = 1.6)
{
    Rnd r; r.x = (uint32_t)(note * 7919 + t0 * 1000) | 1u;
    const double f = mtof(note);
    const int L = std::max(2, (int)std::lround(SR / f));
    std::vector<float> line((size_t)L);
    for (int i = 0; i < L; ++i) line[(size_t)i] = r.bi() * vel;
    float lp = 0; size_t a = secs(t0), e = std::min(out.size(), a + secs(dur));
    int idx = 0; float prev = 0;
    for (size_t i = a; i < e; ++i)
    {
        const float y = line[(size_t)idx];
        const int nx = (idx + 1) % L;
        line[(size_t)idx] = 0.996f * 0.5f * (y + line[(size_t)nx]);
        idx = nx;
        lp += 0.35f * (y - lp);
        const float env = (float)std::fmin(1.0, (double)(e - i) / (0.05 * SR));
        out[i] += 0.8f * (lp + 0.3f * (y - prev)) * env;
        prev = y;
    }
}
static Buf pluckLine(double len, double bpm)
{
    Buf b(secs(len), 0.0f);
    const int notes[] = {52, 59, 64, 67, 71, 67, 64, 59, 57, 64, 69, 72, 76, 72, 69, 64};
    const double step = 60.0 / bpm / 2.0;
    int i = 0;
    for (double t = 0.0; t < len - 0.5; t += step, ++i) addPluck(b, t, notes[i % 16], (i % 4 == 0) ? 0.9f : 0.6f);
    return b;
}
// Pad: detuned saws (soft-filtered) playing a chord progression.
static Buf padChords(double len, double bpm)
{
    Buf b(secs(len), 0.0f);
    const int chords[4][4] = {{48, 55, 60, 64}, {45, 52, 57, 60}, {41, 48, 53, 57}, {43, 50, 55, 59}};
    const double bar = 4.0 * 60.0 / bpm;
    double ph[4][3] = {};
    float lp = 0, lp2 = 0;
    for (size_t i = 0; i < b.size(); ++i)
    {
        const double t = (double)i / SR;
        const int c = (int)(t / bar) % 4;
        const double tin = std::fmod(t, bar);
        const float env = (float)(std::fmin(1.0, tin / 0.25) * std::fmin(1.0, (bar - tin) / 0.08));
        float s = 0;
        for (int v = 0; v < 4; ++v)
            for (int d = 0; d < 3; ++d)
            {
                const double f = mtof(chords[c][v]) * (1.0 + 0.004 * (d - 1));
                ph[v][d] += f / SR; ph[v][d] -= std::floor(ph[v][d]);
                s += (float)(2.0 * ph[v][d] - 1.0);
            }
        lp += 0.12f * (s - lp); lp2 += 0.12f * (lp - lp2);
        b[i] = 0.05f * lp2 * env;
    }
    return b;
}
// Drum loop: kick, snare, hats.
static Buf drumLoop(double len, double bpm)
{
    Buf b(secs(len), 0.0f);
    Rnd r;
    const double s16 = 60.0 / bpm / 4.0;
    const int steps = (int)(len / s16);
    for (int st = 0; st < steps; ++st)
    {
        const size_t a = secs(st * s16);
        const int pos = st % 16;
        if (pos == 0 || pos == 6 || pos == 10)
        {
            double ph = 0;
            for (size_t i = a; i < std::min(b.size(), a + secs(0.4)); ++i)
            {
                const double t = (double)(i - a) / SR;
                ph += (45.0 + 90.0 * std::exp(-t * 30.0)) / SR;
                b[i] += 0.8f * (float)(std::sin(TWO_PI * ph) * std::exp(-t * 7.0));
            }
        }
        if (pos == 4 || pos == 12)
        {
            float hp = 0, prev = 0;
            for (size_t i = a; i < std::min(b.size(), a + secs(0.25)); ++i)
            {
                const double t = (double)(i - a) / SR;
                const float n = r.bi(); hp = 0.7f * (hp + n - prev); prev = n;
                b[i] += (float)(0.45 * hp * std::exp(-t * 16.0) + 0.3 * std::sin(TWO_PI * 190.0 * t) * std::exp(-t * 20.0));
            }
        }
        if (pos % 2 == 0 || pos == 15)
        {
            float hp = 0, prev = 0;
            for (size_t i = a; i < std::min(b.size(), a + secs(0.06)); ++i)
            {
                const double t = (double)(i - a) / SR;
                const float n = r.bi(); hp = 0.5f * (hp + n - prev); prev = n;
                b[i] += (float)(0.18 * hp * std::exp(-t * 60.0)) * ((pos % 4 == 2) ? 1.0f : 0.6f);
            }
        }
    }
    return b;
}
// Vocal-ish: a buzzy glottal source with vibrato through three formant resonators gliding between vowels.
static Buf vocal(double len)
{
    Buf b(secs(len), 0.0f);
    const double vowels[5][3] = {{800, 1150, 2900}, {400, 1600, 2700}, {350, 2300, 3000}, {450, 800, 2830}, {325, 700, 2530}};
    const int melody[] = {57, 60, 62, 64, 62, 60, 57, 55};
    double ph = 0;
    float s1[3] = {}, s2[3] = {};
    for (size_t i = 0; i < b.size(); ++i)
    {
        const double t = (double)i / SR;
        const int ni = (int)(t / 0.9) % 8;
        const double f0 = mtof(melody[ni]) * (1.0 + 0.012 * std::sin(TWO_PI * 5.2 * t) * std::fmin(1.0, std::fmod(t, 0.9) / 0.3));
        ph += f0 / SR; ph -= std::floor(ph);
        const float src = (float)(ph < 0.4 ? std::sin(TWO_PI * ph / 0.8) : 0.0) - 0.25f;
        const double vp = std::fmod(t / 1.8, 5.0);
        const int v0 = (int)vp, v1 = (v0 + 1) % 5;
        const double w = vp - v0;
        float y = 0;
        for (int k = 0; k < 3; ++k)
        {
            const double f = vowels[v0][k] * (1 - w) + vowels[v1][k] * w;
            const double bw = 80.0 + 40.0 * k;
            const double rr = std::exp(-M_PI * bw / SR), th = TWO_PI * f / SR;
            const float a1 = (float)(2 * rr * std::cos(th)), a2 = (float)(-rr * rr);
            const float o = src * (float)(1 - rr) + a1 * s1[k] + a2 * s2[k];
            s2[k] = s1[k]; s1[k] = o;
            y += o * (k == 0 ? 1.0f : (k == 1 ? 0.7f : 0.35f));
        }
        const double tin = std::fmod(t, 0.9);
        b[i] = 0.5f * y * (float)std::fmin(1.0, std::fmin(tin / 0.05, (0.9 - tin) / 0.08));
    }
    return b;
}

// ---------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
    const char* demoPath = argc > 1 ? argv[1] : "build/jellyfish-demo.wav";
    J p;

    // ===== 1. Every engine and mode: level, finiteness ==================================================
    std::printf("\n== Every engine and mode: loudness, finite output ==\n");
    {
        const Buf n = noise(secs(2.0), 7, 0.3f);
        const double inDb = db(rms(n, secs(0.5)));
        for (int e = 1; e < kNumEngines; ++e)
        {
            double lo = 1e9, hi = -1e9; bool ok = true;
            for (int m = 1; m <= 4; ++m)
            {
                setup(p, e, [&](J& q) { q.set(kAMode, (float)m); });
                Buf oL, oR; runMono(p, n, oL, oR);
                ok = ok && finite(oL) && finite(oR);
                const double d = db(rms(mid(oL, oR), secs(0.5))) - inDb;
                lo = std::min(lo, d); hi = std::max(hi, d);
            }
            check(ok && lo > -6.0 && hi < 3.5, "%-10s modes 1-4: level %+.1f..%+.1f dB vs input, finite", kEngineNames[e], lo, hi);
        }
    }

    // ===== 2. Flanger: comb notches where the delay says, and they move ====================================
    std::printf("\n== Flanger: notches follow the sweep ==\n");
    {
        // Synced to a 2/1 LFO at 20 bpm (24 s per cycle): at ppq 2 (phase 0.25) the delay is longest,
        // at ppq 6 (phase 0.75) shortest. Depth 60 %: d = 1 ms * 2^(+-1.98).
        auto set = [](J& q) { q.set(kAMode, 1); q.set(kASync, 1); q.set(kADiv, 16); q.set(kADepth, 60); };
        setup(p, kFlanger, set);
        const auto mA = magDb(impulseAt(p, 2.0, 20.0));
        setup(p, kFlanger, set);
        const auto mB = magDb(impulseAt(p, 6.0, 20.0));
        const auto nA = notches(mA, 30, 20000), nB = notches(mB, 30, 20000);
        const double dA = 1.0e-3 * std::exp2(0.5 * 6.6 * 0.6), dB = 1.0e-3 * std::exp2(-0.5 * 6.6 * 0.6);
        const double eA = 1.0 / (2.0 * dA), eB = 1.0 / (2.0 * dB);
        check(!nA.empty() && std::fabs(nA[0] - eA) < 0.06 * eA + 6.0, "long sweep end: first notch %.0f Hz (expected %.0f), %zu notches", nA.empty() ? 0.0 : nA[0], eA, nA.size());
        check(!nB.empty() && std::fabs(nB[0] - eB) < 0.06 * eB + 6.0, "short sweep end: first notch %.0f Hz (expected %.0f), %zu notches", nB.empty() ? 0.0 : nB[0], eB, nB.size());
        check(nA.size() > 3 * nB.size(), "the comb moves: %zu notches at the long end, %zu at the short end", nA.size(), nB.size());
        if (nA.size() > 3) check(std::fabs((nA[2] - nA[1]) - 2 * eA) < 0.08 * 2 * eA, "notch spacing %.0f Hz = 1/d (%.0f Hz)", nA[2] - nA[1], 2 * eA);
    }

    // ===== 3. Phaser: N stages = N/2 notches ===========================================================
    std::printf("\n== Phaser: notch count follows the stages ==\n");
    {
        const int st[4] = {4, 6, 8, 12};
        for (int m = 1; m <= 4; ++m)
        {
            setup(p, kPhaser, [&](J& q) { q.set(kAMode, (float)m); q.set(kADepth, 0); });
            const auto mg = magDb(impulseAt(p, 0.0, 120.0));
            const auto nt = notches(mg, 20, 20000, -25.0);
            check((int)nt.size() == st[m - 1] / 2, "%d stages: %zu notches (expected %d)%s", st[m - 1], nt.size(), st[m - 1] / 2,
                  nt.empty() ? "" : "");
        }
        // and the notches sweep with the LFO
        auto set = [](J& q) { q.set(kAMode, 2); q.set(kASync, 1); q.set(kADiv, 16); q.set(kADepth, 70); };
        setup(p, kPhaser, set); const auto a = notches(magDb(impulseAt(p, 2.0, 20.0)), 20, 20000, -25.0);
        setup(p, kPhaser, set); const auto b = notches(magDb(impulseAt(p, 6.0, 20.0)), 20, 20000, -25.0);
        check(a.size() == 3 && b.size() == 3 && a[0] > 3.0 * b[0], "6-stage notches sweep: lowest at %.0f Hz (top of the LFO) vs %.0f Hz (bottom)", a.empty() ? 0.0 : a[0], b.empty() ? 0.0 : b[0]);
    }

    // ===== 4. Frequency shifter =======================================================================
    std::printf("\n== Frequency shifter: offset accuracy and sideband rejection ==\n");
    {
        struct Case { int mode; float rate, depth; double expL, expR; };
        const Case cases[] = {{1, 10.0f, 0.0f, 1010, 1010}, {2, 10.0f, 0.0f, 990, 990}, {1, 1.0f, 100.0f, 1100, 1100},
                              {3, 2.5f, 50.0f, 1025, 975}, {1, 20.0f, 100.0f, 3000, 3000}};
        for (const Case& c : cases)
        {
            setup(p, kFreqShift, [&](J& q) { q.set(kAMode, (float)c.mode); q.set(kARate, c.rate); q.set(kADepth, c.depth); });
            Buf oL, oR; runMono(p, sine(secs(2.5), 1000.0, 0.4f), oL, oR);
            const size_t s = secs(0.5), e = secs(2.5);
            const double pl = tone(oL, c.expL, s, e), il = tone(oL, 2000.0 - c.expL, s, e);
            const double pr = tone(oR, c.expR, s, e);
            const double nb = std::max(tone(oL, c.expL + 1.5, s, e), tone(oL, c.expL - 1.5, s, e));
            check(pl > 0.3 && pr > 0.3 && db(pl / (il + 1e-9)) > 30.0 && db(pl / (nb + 1e-9)) > 15.0,
                  "mode %d, 1 kHz -> L %.0f Hz / R %.0f Hz: level %.2f, image %.0f dB down, +-1.5 Hz %.0f dB down",
                  c.mode, c.expL, c.expR, pl, db(pl / (il + 1e-9)), db(pl / (nb + 1e-9)));
        }
        // image rejection across the band
        double worst = 1e9;
        for (double f : {60.0, 200.0, 1000.0, 5000.0, 12000.0})
        {
            setup(p, kFreqShift, [&](J& q) { q.set(kAMode, 1); q.set(kARate, 5.0f); q.set(kADepth, 50); });
            Buf oL, oR; runMono(p, sine(secs(1.5), f, 0.4f), oL, oR);
            const double sh = 5.0 * 10.0;
            worst = std::min(worst, db(tone(oL, f + sh, secs(0.5), secs(1.5)) / (tone(oL, f - sh, secs(0.5), secs(1.5)) + 1e-9)));
        }
        check(worst > 30.0, "image rejection 60 Hz - 12 kHz: worst %.1f dB", worst);
    }

    // ===== 5. Through-zero ============================================================================
    std::printf("\n== Through-zero: the wet crosses the dry ==\n");
    {
        // 2/1 synced at 10 bpm: the LFO crosses zero at ppq 0 and 4 (phase 0 and 0.5). Noise low-passed at
        // ~2 kHz so the fractional dry delay (interpolated) is transparent and levels compare fairly.
        Buf n = noise(secs(3.0), 11, 0.6f);
        { float z = 0; for (float& v : n) { z += 0.25f * (v - z); v = z; } }
        for (int pol = 1; pol <= 2; ++pol)
        {
            setup(p, kThruZero, [&](J& q) { q.set(kAMode, (float)pol); q.set(kASync, 1); q.set(kADiv, 16); q.set(kADepth, 60); });
            Buf oL, oR; Song s; s.playing = true; s.bpm = 10.0; s.ppqStart = 4.0 - 1.5 * 10.0 / 60.0;   // crossing at t = 1.5 s
            runMono(p, n, oL, oR, 128, s);
            const size_t d0 = (size_t)std::lround((0.4 + 4.6 * 0.6) * 1e-3 * SR);   // the dry path's delay
            const double ref = rms(n, secs(1.5) - 44 - d0, secs(1.5) + 44 - d0);   // the input those 2 ms came from
            const double atX = rms(oL, secs(1.5) - 44, secs(1.5) + 44);
            const double away = rms(oL, secs(0.5), secs(0.6)) / rms(n, secs(0.5), secs(0.6)) * ref;
            if (pol == 1) check(db(atX / ref) < -35.0, "negative polarity: %.1f dB at the crossing (2 ms window), %.1f dB away from it", db(atX / ref), db(away / ref));
            else check(db(atX / ref) > 2.5, "positive polarity: %+.1f dB at the crossing (doubling)", db(atX / ref));
        }
    }

    // ===== 6. Barber poles ============================================================================
    std::printf("\n== Barber poles: endless, seamless, in the chosen direction ==\n");
    {
        for (int eng : {kBarberFlange, kBarberPhase})
        {
            // direction: the notch pattern moves up (Up) or down (Down) at six points of the cycle
            for (int mode : {1, 2})
            {
                int agree = 0; int lags[6];
                for (int k = 0; k < 6; ++k)
                {
                    const double ppq = 8.0 * (k / 6.0);        // 2/1 = 8 beats per cycle
                    auto set = [&](J& q) { q.set(kAMode, (float)mode); q.set(kASync, 1); q.set(kADiv, 16); q.set(kADepth, 60); };
                    setup(p, eng, set); const auto a = magDb(impulseAt(p, ppq, 15.0));
                    setup(p, eng, set); const auto b = magDb(impulseAt(p, ppq + 0.16, 15.0));
                    lags[k] = logShift(a, b);
                    if ((mode == 1 && lags[k] > 0) || (mode == 2 && lags[k] < 0)) ++agree;
                }
                check(agree == 6, "%s %s: pattern moves %s at 6/6 points of the cycle (shifts %d %d %d %d %d %d /32 oct)",
                      kEngineNames[eng], mode == 1 ? "Up" : "Down", mode == 1 ? "up" : "down", lags[0], lags[1], lags[2], lags[3], lags[4], lags[5]);
            }
            // continuity: noise through 3 full cycles, 50 ms RMS ripple and no clicks
            setup(p, eng, [&](J& q) { q.set(kARate, 0.5f); q.set(kADepth, 60); q.set(kAFeedback, 40); });
            const Buf n = noise(secs(7.0), 5, 0.3f);
            Buf oL, oR; runMono(p, n, oL, oR);
            const auto env = envelope(oL, secs(0.1), secs(1.0));
            double lo = 1e9, hi = 0; for (double v : env) { lo = std::min(lo, v); hi = std::max(hi, v); }
            check(db(hi / lo) < 3.0, "%s: 100 ms level ripple %.2f dB over 3 sweeps (no dips at the wraps)", kEngineNames[eng], db(hi / lo));
            // clicks: compare with the same noise through a static flanger-ish reference (the input itself)
            const double ratio = d2peak(oL, secs(1.0), secs(7.0)) / d2peak(n, secs(1.0), secs(7.0));
            check(ratio < 2.0, "%s: no clicks (2nd-difference peak %.2fx the input's)", kEngineNames[eng], ratio);
        }
    }

    // ===== 7. Morph and switching are click-free ======================================================
    std::printf("\n== Morph, routing and engine changes are click-free ==\n");
    {
        const Buf s = sine(secs(4.0), 220.0, 0.5f);
        for (int routing : {1, 0})
        {
            // jump Morph 0 -> 100 at 1.5 s and back at 2.5 s
            setDefaults(p); p.set(kAEngine, kChorus); p.set(kBEngine, kFlanger); p.set(kRouting, (float)routing); fresh(p);
            Buf oL, oR;
            runMono(p, s, oL, oR, 128, Song(), [&](long long at) { if (at == (long long)secs(1.5) / 128 * 128) p.set(kMorph, 100); if (at == (long long)secs(2.5) / 128 * 128) p.set(kMorph, 0); });
            const double steady = std::max(d2peak(oL, secs(0.5), secs(1.4)), d2peak(oL, secs(3.2), secs(4.0)));
            const double jump = std::max(d2peak(oL, secs(1.45), secs(1.7)), d2peak(oL, secs(2.45), secs(2.7)));
            check(jump < 1.6 * steady, "%s: Morph jumps 0 -> 100 -> 0 on a sine: 2nd-difference peak %.4f vs %.4f steady",
                  routing ? "parallel" : "series", jump, steady);
        }
        {
            // level through a slow Morph sweep (noise, parallel): equal-power on the wet, no bump
            setDefaults(p); p.set(kAEngine, kChorus); p.set(kBEngine, kEnsemble); fresh(p);
            const Buf n = noise(secs(6.0), 3, 0.3f);
            Buf oL, oR;
            runMono(p, n, oL, oR, 128, Song(), [&](long long at) { p.set(kMorph, (float)std::clamp(100.0 * ((double)at / SR - 1.0) / 4.0, 0.0, 100.0)); });
            // stereo power in 250 ms windows; the sweep runs from 1 s to 5 s
            Buf pw(oL.size()); for (size_t i = 0; i < pw.size(); ++i) pw[i] = std::sqrt(0.5f * (oL[i] * oL[i] + oR[i] * oR[i]));
            const double a0 = db(rms(oL, secs(0.4), secs(0.95)) * 0 + rms(pw, secs(0.4), secs(0.95)));
            const double a1 = db(rms(pw, secs(5.1), secs(5.9)));
            double bump = 0;
            for (double t = 1.0; t < 5.0; t += 0.25)
            {
                const double lin = a0 + (a1 - a0) * (t + 0.125 - 1.0) / 4.0;
                bump = std::max(bump, std::fabs(db(rms(pw, secs(t), secs(t + 0.25))) - lin));
            }
            check(bump < 1.0, "Chorus -> Ensemble Morph sweep: within %.2f dB of a straight line between the two engines (%.1f -> %.1f dB)", bump, a0, a1);
        }
        {
            setDefaults(p); p.set(kAEngine, kChorus); fresh(p);
            Buf oL, oR;
            runMono(p, s, oL, oR, 128, Song(), [&](long long at) {
                if (at == (long long)secs(1.0) / 128 * 128) p.set(kAEngine, kFlanger);
                if (at == (long long)secs(2.0) / 128 * 128) p.set(kAMode, 2);
                if (at == (long long)secs(3.0) / 128 * 128) p.set(kRouting, 0); });
            const double steady = d2peak(oL, secs(0.4), secs(0.95));
            const double sw = std::max({d2peak(oL, secs(1.0), secs(1.2)), d2peak(oL, secs(2.0), secs(2.2)), d2peak(oL, secs(3.0), secs(3.2))});
            check(sw < 1.6 * steady, "engine, mode and routing changes fade: 2nd-difference peak %.4f vs %.4f steady", sw, steady);
        }
    }

    // ===== 8. Tempo lock: synced rates and Pulse =====================================================
    std::printf("\n== Synced rates and Pulse lock to the song ==\n");
    {
        struct T { double bpm; int div; double ppq0; };
        for (const T& t : {T{120.0, mpc::dsp::kDivisionQuarter, 0.0}, T{97.0, 5 /*1/8T*/, 3.3}, T{140.0, mpc::dsp::kDivisionHalf, 1.75}})
        {
            setup(p, kTremolo, [&](J& q) { q.set(kAMode, 1); q.set(kASync, 1); q.set(kADiv, (float)t.div); q.set(kADepth, 100); q.set(kSpread, 0); });
            Song s; s.playing = true; s.bpm = t.bpm; s.ppqStart = t.ppq0;
            Buf oL, oR; runMono(p, sine(secs(6.0), 2000.0, 0.5f), oL, oR, 128, s);
            // minima of the gain: sine LFO at phase 0.75 of each cycle -> ppq = (k + 0.75) * beats
            const double beats = mpc::dsp::divisionBeats(t.div);
            const size_t w = 22;     // 0.5 ms
            const auto env = envelope(oL, w);
            double worst = 0; int count = 0;
            for (int k = 0; k < 200; ++k)
            {
                const double ppqMin = (std::floor(t.ppq0 / beats) + k + 0.75) * beats;
                const double tm = (ppqMin - t.ppq0) * 60.0 / t.bpm;
                if (tm < 1.0) continue;
                if (tm > 5.5) break;
                // find the envelope minimum within +-15 % of a cycle
                const double span = 0.15 * beats * 60.0 / t.bpm;
                size_t a = (size_t)((tm - span) * SR / w), e = (size_t)((tm + span) * SR / w);
                size_t best = a; for (size_t i = a; i < e && i < env.size(); ++i) if (env[i] < env[best]) best = i;
                const double found = ((double)best + 0.5) * w / SR;
                worst = std::max(worst, std::fabs(found - tm)); ++count;
            }
            check(count > 3 && worst < 0.0015, "Tremolo %s at %.0f bpm from ppq %.2f: %d gain minima on the beat grid, worst %.2f ms off",
                  mpc::dsp::divisionName(t.div), t.bpm, t.ppq0, count, worst * 1000.0);
        }
        // Pulse: Square on 1/4 gates the depth of a fast free tremolo in the first half of every beat
        for (int playing : {1, 0})
        {
            setup(p, kTremolo, [&](J& q) { q.set(kAMode, 1); q.set(kARate, 15.0f); q.set(kADepth, 100); q.set(kPulse, 100); q.set(kPulseShape, 4);
                                           q.set(kPulseDiv, mpc::dsp::kDivisionQuarter); q.set(kSpread, 0); });
            Song s; s.playing = playing != 0; s.bpm = 120.0; s.ppqStart = 0.0;
            Buf oL, oR; runMono(p, sine(secs(5.0), 2000.0, 0.5f), oL, oR, 128, s);
            // modulation depth (max/min of 2 ms RMS) in each quarter-beat window, skipping edges
            auto modDepth = [&](double t0, double t1) {
                const auto env = envelope(oL, 88, secs(t0), secs(t1));
                double lo = 1e9, hi = 0; for (double v : env) { lo = std::min(lo, v); hi = std::max(hi, v); }
                return db(hi / (lo + 1e-9)); };
            if (playing)
            {
                double onMin = 1e9, offMax = 0;
                for (int b = 2; b < 9; ++b)
                {
                    const double t = b * 0.5;
                    onMin = std::min(onMin, modDepth(t + 0.04, t + 0.21));
                    offMax = std::max(offMax, modDepth(t + 0.29, t + 0.46));
                }
                check(onMin > 20.0 && offMax < 1.0, "Pulse Square 1/4, playing: modulation %.0f dB in the first half of each beat, %.2f dB in the second", onMin, offMax);
            }
            else
            {
                // stopped: still a 0.5 s cycle (free at the song tempo)
                // 125 ms windows: two modulated, two still, repeating every 4 windows
                std::vector<double> d;
                for (double t = 1.0; t < 4.87; t += 0.125) d.push_back(modDepth(t + 0.01, t + 0.115));
                int agree = 0, tot = 0, on = 0;
                for (size_t i = 0; i + 4 < d.size(); ++i) { tot++; if ((d[i] > 10.0) == (d[i + 4] > 10.0)) agree++; if (d[i] > 10.0) on++; }
                check(agree == tot && on > tot / 4 && on < 3 * tot / 4, "Pulse with the transport stopped runs free at the song tempo: %d/%d windows repeat every 0.5 s (%d modulated)", agree, tot, on);
            }
        }
    }

    // ===== 9. Stereo ==================================================================================
    std::printf("\n== Stereo: Spread, Sides, Width, Cross FB ==\n");
    {
        const Buf n = noise(secs(3.0), 9, 0.3f);
        Buf oL, oR;
        setup(p, kChorus, [](J& q) { q.set(kSpread, 0); });
        runMono(p, n, oL, oR);
        double maxd = 0; for (size_t i = 0; i < oL.size(); ++i) maxd = std::max(maxd, (double)std::fabs(oL[i] - oR[i]));
        check(maxd < 1e-6, "Spread 0: mono in, mono out (max L-R %.1e)", maxd);
        setup(p, kChorus, [](J& q) { q.set(kSpread, 180); q.set(kADepth, 80); });
        runMono(p, n, oL, oR);
        const double c180 = corr(oL, oR, secs(0.5), secs(3.0));
        check(c180 < 0.95, "Spread 180: L/R correlation %.3f (wide)", c180);
        const double monoLoss = db(rms(mid(oL, oR), secs(0.5)) / rms(n, secs(0.5)));
        check(monoLoss > -2.0, "Spread 180 still sums to mono well: %+.2f dB vs input", monoLoss);

        // defaults are mono-compatible: folding to mono loses almost nothing against the stereo channels
        setDefaults(p); fresh(p);
        runMono(p, n, oL, oR);
        const double fold = db(rms(mid(oL, oR), secs(0.5)) / (0.5 * (rms(oL, secs(0.5)) + rms(oR, secs(0.5)))));
        check(fold > -1.0, "defaults: mono fold-down %+.2f dB against the L/R channels (mono-compatible)", fold);

        // Sides: the mono sum is exactly the dry, even with Haas width and a wide flanger
        for (int eng : {kChorus, kFlanger, kFreqShift})
        {
            setup(p, eng, [](J& q) { q.set(kStereo, 1); q.set(kSpread, 120); q.set(kWidth, 12); });
            runMono(p, n, oL, oR);
            const Buf m = mid(oL, oR);
            double err = 0; for (size_t i = secs(0.1); i < m.size(); ++i) err = std::max(err, (double)std::fabs(m[i] - n[i]));
            const double side = rms(oL, secs(0.5)) > 0 ? db(rms([&] { Buf s(oL.size()); for (size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * (oL[i] - oR[i]); return s; }(), secs(0.5)) / rms(n, secs(0.5))) : -120.0;
            check(err < 1e-5 && side > -20.0, "Sides with %s: centre = dry (max error %.1e), side signal %+.1f dB", kEngineNames[eng], err, side);
        }
        // Width: Haas delay on the wet right channel
        setup(p, kVibrato, [](J& q) { q.set(kADepth, 0); q.set(kWidth, 10); q.set(kSpread, 0); });
        Buf imp(secs(0.5), 0.0f); imp[secs(0.2)] = 1.0f;
        runMono(p, imp, oL, oR);
        size_t pl = 0, pr = 0; for (size_t i = 0; i < oL.size(); ++i) { if (std::fabs(oL[i]) > std::fabs(oL[pl])) pl = i; if (std::fabs(oR[i]) > std::fabs(oR[pr])) pr = i; }
        check(std::fabs(((double)pr - (double)pl) / SR * 1000.0 - 10.0) < 0.2, "Width 10 ms: right arrives %.2f ms after left", ((double)pr - (double)pl) / SR * 1000.0);
        // Cross FB: a left-only input with a feedback flanger comes out on the right too
        setup(p, kFlanger, [](J& q) { q.set(kAFeedback, 80); q.set(kCrossFb, 100); });
        Buf zl = noise(secs(1.0), 3, 0.3f), zr = silence(secs(1.0));
        run(p, zl, zr, oL, oR);
        const double rr0 = rms(oR, secs(0.2));
        setup(p, kFlanger, [](J& q) { q.set(kAFeedback, 80); q.set(kCrossFb, 0); });
        run(p, zl, zr, oL, oR);
        check(rr0 > 0.02 && rms(oR, secs(0.2)) < 1e-6, "Cross FB 100 %%: left-only input feeds back into the right (%.1f dB vs silence without)", db(rr0));
    }

    // ===== 10. Feedback bounded, tails decay ===========================================================
    std::printf("\n== Feedback stays bounded and decays ==\n");
    {
        for (int e : {kChorus, kEnsemble, kFlanger, kThruZero, kBarberFlange, kPhaser, kBarberPhase, kFreqShift})
        {
            float pk = 0; double tail = 0; bool ok = true;
            for (float fb : {100.0f, -100.0f})
            {
                setup(p, e, [&](J& q) { q.set(kAFeedback, fb); q.set(kCrossFb, 50); q.set(kADepth, 100); q.set(kAMode, 4); });
                Buf in(secs(5.0), 0.0f);
                for (size_t i = 0; i < secs(1.0); ++i) in[i] = (i / 50) % 2 ? 0.99f : -0.99f;   // full-scale square
                Buf oL, oR; runMono(p, in, oL, oR);
                ok = ok && finite(oL) && finite(oR);
                pk = std::max(pk, std::max(peak(oL), peak(oR)));
                tail = std::max(tail, rms(oL, secs(4.5), secs(5.0)));
            }
            check(ok && pk < 4.0f && db(tail) < -60.0, "%-10s feedback +-100 %%, cross 50 %%, full-scale input: peak %.2f, tail after 3.5 s %.0f dB",
                  kEngineNames[e], pk, db(tail));
        }
    }

    // ===== 11. No NaN, no denormals ==================================================================
    std::printf("\n== Finite and denormal-free ==\n");
    {
        int bad = 0, subs = 0;
        for (int prog = 0; prog < (int)p.programs_.size(); ++prog)
        {
            setDefaults(p); program(p, prog); p.set(kVintage, 60); p.set(kTentacles, 100); p.set(kPulse, 50); p.set(kFollow, 100); fresh(p);
            Buf in = noise(secs(1.0), 2, 0.4f); in.resize(secs(4.0), 0.0f);
            for (size_t i = secs(1.0); i < secs(2.0); ++i) in[i] = 1.0e-30f * ((i & 1) ? 1.0f : -1.0f);   // denormal-bait
            Buf oL, oR; Song s; s.playing = true;
            runMono(p, in, oL, oR, 64, s);
            if (!finite(oL) || !finite(oR)) ++bad;
            subs += subnormals(oL) + subnormals(oR);
        }
        check(bad == 0, "every program (with Vintage, Tentacles, Pulse, Follow pushed): finite output (%d bad)", bad);
        check(subs == 0, "no subnormal output samples (%d)", subs);
        // random parameter storm
        uint32_t x = 99; int stormBad = 0; float stormPeak = 0;
        auto rnd = [&]() { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) / 16777216.0f; };
        setDefaults(p); fresh(p);
        Buf in = noise(secs(8.0), 4, 0.5f), oL, oR;
        runMono(p, in, oL, oR, 96, Song(), [&](long long at) { if (at % 4416 < 96) for (int i = 1; i < kNumParams; ++i) p.setNormalised(i, rnd()); });
        if (!finite(oL) || !finite(oR)) ++stormBad;
        stormPeak = std::max(peak(oL), peak(oR));
        check(stormBad == 0 && stormPeak < 8.0f, "random parameter storm (every 100 ms, 8 s): finite, peak %.2f", stormPeak);
    }

    // ===== 12. Twists: Tentacles, Follow, Duck, Vintage ===============================================
    std::printf("\n== Tentacles, Follow, Duck, Vintage ==\n");
    {
        const Buf n = noise(secs(4.0), 21, 0.3f);
        Buf a, b, c, d;
        setup(p, kChorus, [](J& q) { q.set(kAMode, 3); q.set(kTentacles, 0); });
        runMono(p, n, a, b);
        setup(p, kChorus, [](J& q) { q.set(kAMode, 3); q.set(kTentacles, 100); });
        runMono(p, n, c, d);
        Buf diff(a.size()); for (size_t i = 0; i < a.size(); ++i) diff[i] = a[i] - c[i];
        check(db(rms(diff, secs(1.5)) / rms(a, secs(1.5))) > -25.0 && finite(c), "Tentacles 100 %% moves the voices (difference %.1f dB vs Tentacles 0)", db(rms(diff, secs(1.5)) / rms(a, secs(1.5))));

        // Follow -> Depth: a quiet tremolo input barely moves, a loud one moves deeply
        auto tremDepth = [&](float amp, float follow) {
            setup(p, kTremolo, [&](J& q) { q.set(kARate, 6.0f); q.set(kADepth, 40); q.set(kFollow, follow); q.set(kFollowTgt, 1); q.set(kSpread, 0); });
            Buf oL, oR; runMono(p, sine(secs(2.0), 2000.0, amp), oL, oR);
            const auto env = envelope(oL, 88, secs(1.0));
            double lo = 1e9, hi = 0; for (double v : env) { lo = std::min(lo, v); hi = std::max(hi, v); }
            return db(hi / lo); };
        const double q0 = tremDepth(0.01f, 100), l0 = tremDepth(0.7f, 100), base = tremDepth(0.7f, 0);
        check(l0 > q0 + 3.0 && l0 > base + 3.0, "Follow +100 %% -> Depth: tremolo %.1f dB on a loud input, %.1f dB quiet, %.1f dB without Follow", l0, q0, base);
        // Follow -> Speed: louder = faster
        auto tremRate = [&](float amp) {
            setup(p, kTremolo, [&](J& q) { q.set(kARate, 2.0f); q.set(kADepth, 100); q.set(kFollow, 80); q.set(kFollowTgt, 0); q.set(kSpread, 0); });
            Buf oL, oR; runMono(p, sine(secs(4.0), 2000.0, amp), oL, oR);
            const auto env = envelope(oL, 44, secs(1.0));
            int cross = 0; double m = 0; for (double v : env) m += v; m /= (double)env.size();
            for (size_t i = 1; i < env.size(); ++i) if ((env[i - 1] < m) != (env[i] < m)) ++cross;
            return cross / 2.0 / 3.0; };
        const double rq = tremRate(0.004f), rl = tremRate(0.8f);
        check(rl > 1.8 * rq, "Follow +80 %% -> Speed: %.2f Hz loud vs %.2f Hz quiet (Rate 2 Hz)", rl, rq);

        // Duck: the wet dips on drum hits
        const Buf dr = drumLoop(4.0, 120.0);
        auto wetAtHits = [&](float duck) {
            setup(p, kFlanger, [&](J& q) { q.set(kAFeedback, 60); q.set(kDuck, duck); });
            Buf oL, oR; runMono(p, dr, oL, oR);
            Buf w(oL.size()); for (size_t i = 0; i < w.size(); ++i) w[i] = oL[i] - dr[i];
            double e = 0;
            for (int st = 4; st < 32; ++st) if (st % 16 == 0 || st % 16 == 4 || st % 16 == 12) { const size_t a2 = secs(st * 0.125); e += rms(w, a2 + 30, a2 + secs(0.02)); }
            return e; };
        const double w0 = wetAtHits(0), w1 = wetAtHits(100);
        check(db(w1 / w0) < -6.0, "Duck 100 %%: the effect is %.1f dB lower in the first 20 ms of each kick/snare", db(w1 / w0));

        // Vintage: silent in silence, darker with signal
        setup(p, kChorus, [](J& q) { q.set(kVintage, 100); });
        Buf in = noise(secs(1.0), 8, 0.3f); in.resize(secs(3.0), 0.0f);
        Buf oL, oR; runMono(p, in, oL, oR);
        check(db(rms(oL, secs(2.5))) < -100.0, "Vintage 100 %%: hiss gone in silence (%.0f dBFS), breathing with the signal", db(rms(oL, secs(2.5))));
        Buf hf = sine(secs(1.0), 9000.0, 0.3f);
        setup(p, kVibrato, [](J& q) { q.set(kADepth, 0); q.set(kVintage, 100); });
        runMono(p, hf, oL, oR);
        const double v9 = db(tone(oL, 9000.0, secs(0.5), secs(1.0)) / 0.3);
        check(v9 < -3.0, "Vintage 100 %% darkens the wet: 9 kHz %.1f dB", v9);
    }

    // ===== 13. Programs ==============================================================================
    std::printf("\n== Programs ==\n");
    {
        const Buf src = [&] { Buf a = padChords(6.0, 100.0), b = drumLoop(6.0, 100.0); for (size_t i = 0; i < a.size(); ++i) a[i] = 2.0f * a[i] + 0.5f * b[i]; return a; }();
        const double inDb = db(rms(src, secs(1.0)));
        for (int prog = 0; prog < (int)p.programs_.size(); ++prog)
        {
            setDefaults(p); program(p, prog); fresh(p);
            Buf oL, oR; Song s; s.playing = true; s.bpm = 100.0;
            runMono(p, src, oL, oR, 128, s);
            const double d = db(std::sqrt(0.5 * (rms(oL, secs(1.0)) * rms(oL, secs(1.0)) + rms(oR, secs(1.0)) * rms(oR, secs(1.0))))) - inDb;   // stereo power
            const float pk = std::max(peak(oL), peak(oR));
            check(finite(oL) && finite(oR) && std::fabs(d) < 6.0 && pk < 1.2f, "%2d %-22s level %+.1f dB (stereo power), peak %.2f", prog, p.programs_[(size_t)prog].name.c_str(), d, pk);
        }
    }

    // ===== 14. CPU ===================================================================================
    std::printf("\n== CPU (desktop, one core, 44.1 kHz, blocks of 128) ==\n");
    {
        struct C { const char* name; int a, am, b, bm; float morph; int routing; bool extras; };
        const C cs[] = {{"defaults (Chorus 2 voices, B asleep)", kChorus, 2, kPhaser, 2, 0, 1, false},
                        {"Chorus 3 + Phaser 12, parallel, Morph 50 %", kChorus, 3, kPhaser, 4, 50, 1, false},
                        {"Ensemble + Barber Phs 10, series, Morph 50 %", kEnsemble, 1, kBarberPhase, 4, 50, 0, false},
                        {"Barber Flg + Barber Phs 10, all twists on", kBarberFlange, 1, kBarberPhase, 4, 50, 1, true},
                        {"Freq Shift + Chorus 3 Deep, all twists on", kFreqShift, 3, kChorus, 4, 50, 1, true}};
        const Buf n = noise(secs(10.0), 1, 0.3f);
        double worst = 0;
        for (const C& c : cs)
        {
            setDefaults(p); p.set(kAEngine, (float)c.a); p.set(kAMode, (float)c.am); p.set(kBEngine, (float)c.b); p.set(kBMode, (float)c.bm);
            p.set(kMorph, c.morph); p.set(kRouting, (float)c.routing);
            if (c.extras) { p.set(kTentacles, 60); p.set(kPulse, 50); p.set(kFollow, 50); p.set(kVintage, 50); p.set(kDuck, 50); p.set(kTilt, 30); p.set(kWidth, 8); p.set(kStereo, 1); p.set(kLowKeep, 150); p.set(kAFeedback, 50); p.set(kBFeedback, 50); }
            fresh(p);
            Buf oL, oR;
            const auto t0 = std::chrono::steady_clock::now();
            runMono(p, n, oL, oR, 128);
            const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const double pct = 100.0 * el / 10.0;
            worst = std::max(worst, pct);
            info("%-46s %.3f %% of one core", c.name, pct);
        }
        check(worst < 1.0, "worst case %.2f %% of a desktop core (MPC estimate: x15-25 -> %.0f-%.0f %%)", worst, worst * 15, worst * 25);
    }

    // ===== Flip ======================================================================================
    std::printf("\n== Flip: Morph at the far slot while held ==\n");
    {
        const Buf in = padChords(5.0, 100.0);
        auto go = [&](float morph, std::function<void(long long)> f, Buf& l, Buf& r) { setDefaults(p); p.set(kMorph, morph); fresh(p); runMono(p, in, l, r, 128, Song(), f); };
        auto at = [](double t) { return (long long)secs(t) / 128 * 128; };
        for (float m : {0.0f, 30.0f, 50.0f, 51.0f, 100.0f})
        {
            const float far = m <= 50.0f ? 100.0f : 0.0f;
            Buf fl, fr, ml, mr;
            go(m, [&](long long s) { if (s == at(1.5)) p.set(kFlip, 1); if (s == at(3.0)) p.set(kFlip, 0); }, fl, fr);
            const float back = p.morphS_ * 100.0f;
            go(m, [&](long long s) { if (s == at(1.5)) p.set(kMorph, far); if (s == at(3.0)) p.set(kMorph, m); }, ml, mr);
            check(fl == ml && fr == mr && std::fabs(back - m) < 0.01f, "Morph %3.0f %%: Flip is the same as turning it to %.0f %% and back, bit for bit", (double)m, (double)far);
        }
        // Rhythmic use: eighths at 120 bpm. Never a hole in the sound, never a step, and the meter follows.
        Buf l, r; float seenLo = 1, seenHi = 0;
        go(0, [&](long long s) { p.set(kFlip, (float)((s / (long long)secs(0.25)) & 1)); const float v = p.getNormalised(kMorphNow); if (s > at(1)) { seenLo = std::min(seenLo, v); seenHi = std::max(seenHi, v); } }, l, r);
        Buf pl, pr; go(0, nullptr, pl, pr);
        double dip = 0; for (size_t i = secs(0.6); i + secs(0.02) < secs(4.5); i += secs(0.02)) dip = std::min(dip, db(rms(l, i, i + secs(0.02)) / std::max(1e-9, rms(in, i, i + secs(0.02)))));
        double dip0 = 0; for (size_t i = secs(0.6); i + secs(0.02) < secs(4.5); i += secs(0.02)) dip0 = std::min(dip0, db(rms(pl, i, i + secs(0.02)) / std::max(1e-9, rms(in, i, i + secs(0.02)))));
        check(dip > dip0 - 6.0, "tapped in eighths: quietest 20 ms is %.1f dB against the input (%.1f dB without Flip)", dip, dip0);
        check(seenLo < 0.05f && seenHi > 0.95f, "the A-B meter swings %.2f to %.2f", seenLo, seenHi);
        Buf sn(secs(3.0)); for (size_t i = 0; i < sn.size(); ++i) sn[i] = 0.3f * (float)std::sin(TWO_PI * 220.0 * (double)i / SR);
        setDefaults(p); fresh(p);
        runMono(p, sn, l, r, 128, Song(), [&](long long s) { if (s == at(1.0)) p.set(kFlip, 1); if (s == at(2.0)) p.set(kFlip, 0); });
        auto corner = [&](double a, double b) { double m = 0; for (size_t i = secs(a); i < secs(b); ++i) m = std::max(m, (double)std::fabs(l[i] - 2 * l[i - 1] + l[i - 2])); return m; };
        const double steady = std::max(corner(0.5, 0.95), corner(1.4, 1.95));
        check(corner(0.99, 1.2) < 2.0 * steady && corner(1.99, 2.2) < 2.0 * steady, "pressing and letting go do not click (corner %.2fx and %.2fx the steady tone's)", corner(0.99, 1.2) / steady, corner(1.99, 2.2) / steady);
    }

    // ===== Low Keep ==================================================================================
    std::printf("\n== Low Keep: dry below, the full effect above ==\n");
    {
        auto sine = [](double f, double len) { Buf b(secs(len)); for (size_t i = 0; i < b.size(); ++i) b[i] = 0.3f * (float)std::sin(TWO_PI * f * (double)i / SR); return b; };
        Buf l, r, l0, r0;
        double worst = 0;
        for (double f : {30.0, 60.0, 120.0, 200.0, 280.0, 500.0, 1000.0, 5000.0, 15000.0})
        {
            const Buf in = sine(f, 1.0);
            setup(p, kOff, [](J& q) { q.set(kLowKeep, 200); }); runMono(p, in, l, r);
            worst = std::max(worst, std::fabs(db(rms(l, secs(0.4)) / rms(in, secs(0.4)))));
        }
        check(worst < 0.05, "the two halves add up flat, 30 Hz to 15 kHz: worst %.3f dB", worst);
        // How much a tone's level moves over 20 ms windows, and how far it sits from the input.
        auto move = [&](const Buf& b, double f) { const double w = std::max(0.02, 2.0 / f); double lo = 1e9, hi = -1e9; for (double t = 0.5; t + w < 4.0; t += w) { const double v = db(rms(b, secs(t), secs(t + w)) + 1e-6); lo = std::min(lo, v); hi = std::max(hi, v); } return hi - lo; };
        struct E { int eng; const char* n; };
        for (const E& e : {E{kTremolo, "Tremolo"}, E{kFlanger, "Flanger"}, E{kChorus, "Chorus"}, E{kThruZero, "Thru-Zero"}})
            for (float mix : {100.0f, 50.0f})
            {
                const Buf lo = sine(50, 4.2), hi = sine(3000, 4.2);
                auto go = [&](const Buf& in, float keep, Buf& a, Buf& b) { setup(p, e.eng, [&](J& q) { q.set(kARate, 1.5f); q.set(kADepth, 90); q.set(kMix, mix); q.set(kLowKeep, keep); }); runMono(p, in, a, b); };
                go(lo, 20, l0, r0); go(lo, 200, l, r);
                const double off = std::max(std::fabs(db(rms(l, secs(0.5)) / rms(lo, secs(0.5)))), std::fabs(db(rms(r, secs(0.5)) / rms(lo, secs(0.5)))));
                const double m1 = std::max(move(l, 50), move(r, 50)), m0 = std::max(move(l0, 50), move(r0, 50));
                go(hi, 20, l0, r0); const double h0 = move(l0, 3000); go(hi, 200, l, r); const double h1 = move(l, 3000);
                check(off < 0.3 && m1 < 0.6 && std::fabs(h1 - h0) < 0.15 * h0 + 0.5, "%-9s Mix %3.0f: 50 Hz moves %.2f dB (%.1f without), level %.2f dB off; 3 kHz still moves %.1f dB (%.1f)", e.n, (double)mix, m1, m0, off, h1, h0);
            }
        // Dragging and switching it: no click.
        const Buf in = sine(220, 5.0);
        setup(p, kVibrato, [](J& q) { q.set(kARate, 0.5f); });
        runMono(p, in, l, r, 128, Song(), [&](long long s) { const double t = (double)s / SR; p.set(kLowKeep, t < 1 ? 20.0f : t < 2 ? 200.0f : t < 3 ? 60.0f : t < 4 ? 600.0f : 20.0f); });
        double c = 0; for (size_t i = secs(0.3); i < l.size(); ++i) c = std::max(c, (double)std::fabs(l[i] - 2 * l[i - 1] + l[i - 2]));
        const double sm = 0.3 * std::pow(TWO_PI * 220.0 / SR, 2);
        check(c < 2.0 * sm, "on, off and jumping between frequencies: corner %.2fx a plain sine's", c / sm);
    }

    // ===== Flip Time and Pulse to Morph ================================================================
    std::printf("\n== Flip Time and Pulse to Morph ==\n");
    {
        const Buf in = padChords(9.0, 120.0); Buf l, r;
        for (int ft = 1; ft < 6; ++ft)
        {
            const double want = (double)kFlipBeats[ft] * 0.5; double there = -1, back = -1;
            setDefaults(p); p.set(kFlipTime, (float)ft); fresh(p);
            runMono(p, in, l, r, 32, Song(), [&](long long s) { const double t = (double)s / SR;
                p.set(kFlip, t >= 0.2 && t < 4.5 ? 1.0f : 0.0f);
                if (there < 0 && p.flipPos_ >= 1.0f) there = t - 0.2; if (back < 0 && t > 4.5 && p.flipPos_ <= 0.0f) back = t - 4.5; });
            check(std::fabs(there - want) < 0.005 && std::fabs(back - want) < 0.005, "Flip Time %-6s at 120 bpm: there in %.3f s, back in %.3f s (want %.3f)", kFlipTimes[ft], there, back, want);
        }
        // Tapping mid-glide and turning Morph past the middle: Morph itself never jumps.
        setDefaults(p); p.set(kFlipTime, 3); p.set(kMorph, 40); fresh(p);
        float last = p.morphS_, jump = 0;
        runMono(p, in, l, r, 16, Song(), [&](long long s) { const double t = (double)s / SR;
            p.set(kFlip, std::fmod(t, 0.7) < 0.45 ? 1.0f : 0.0f); if (t > 2) p.set(kMorph, 40.0f + 20.0f * (float)std::min(1.0, t - 2));
            jump = std::max(jump, std::fabs(p.morphS_ - last)); last = p.morphS_; });
        check(jump < 0.005f, "tapped mid-glide while the knob crosses the middle: largest Morph step in 16 samples %.4f", (double)jump);

        // Pulse to Morph follows the pattern; Flip turns it inside out.
        for (int held = 0; held < 2; ++held)
        {
            setDefaults(p); p.set(kPulse, 100); p.set(kPulseShape, 6); p.set(kPulseDiv, mpc::dsp::kDivisionSixteenth); p.set(kPulseTgt, 1); p.set(kFlip, (float)held); fresh(p);
            Song song; song.playing = true; int right = 0, steps = 0; bool awake = true;
            runMono(p, in, l, r, 32, song, [&](long long s) { const double b = ppqAt(song, s) * 4.0; const int st = (int)b; if (st < 1) return; awake = awake && p.awake_[0] && p.awake_[1];
                static int seen = -1; if (b - st > 0.55 && b - st < 0.65 && st != seen) { seen = st; ++steps; const bool hit = kPatterns[0][st % 8] == 'x'; if ((p.morphS_ > 0.5f) == (hit != (held == 1))) ++right; } });
            check(steps > 60 && right == steps && awake, "Pulse to Morph, Tresillo%s: %d of %d steps on the right slot, both slots awake", held ? " with Flip held (inside out)" : "", right, steps);
        }
        Buf sn(secs(4.0)); for (size_t i = 0; i < sn.size(); ++i) sn[i] = 0.3f * (float)std::sin(TWO_PI * 220.0 * (double)i / SR);
        setDefaults(p); p.set(kPulse, 100); p.set(kPulseShape, 4); p.set(kPulseDiv, mpc::dsp::kDivisionEighth); p.set(kPulseTgt, 1); fresh(p);
        runMono(p, sn, l, r);
        double c = 0; for (size_t i = secs(0.3); i < l.size(); ++i) c = std::max(c, (double)std::fabs(l[i] - 2 * l[i - 1] + l[i - 2]));
        check(c < 2.0 * 0.3 * std::pow(TWO_PI * 220.0 / SR, 2), "a hard Square Pulse swapping slots does not click: corner %.2fx a plain sine's", c / (0.3 * std::pow(TWO_PI * 220.0 / SR, 2)));
    }

    // ===== 15. Demo ==================================================================================
    std::printf("\n== Demo ==\n");
    {
        const double bpm = 100.0, secLen = 10.0;
        struct D { int prog; int src; bool morphSweep; };
        // sources: 0 pluck, 1 pad, 2 drums, 3 vocal, 4 pad + drums
        auto prog = [&](const char* n) { return programNamed(p, n); };
        const D tour[] = {{prog("Warm Chorus"), 0, false}, {prog("Dimension Wide"), 1, false}, {prog("String Ensemble"), 1, false}, {prog("Jet Flange"), 2, false}, {prog("Through-Zero"), 4, false}, {prog("Barber Pole Up"), 1, false}, {prog("Six-Stage Phase"), 0, false},
                          {prog("Swirl Phaser"), 1, false}, {prog("Shifter Spiral"), 3, false}, {prog("Tentacle Swarm"), 1, false}, {prog("Pulse Chorus"), 0, false}, {prog("Seasick Vibrato"), 3, false}, {prog("Flange-to-Phase"), 2, true}, {prog("Vintage Wobble"), 0, false}};
        const Buf srcs[5] = {pluckLine(secLen, bpm), padChords(secLen, bpm), drumLoop(secLen, bpm), vocal(secLen),
                             [&] { Buf a = padChords(secLen, bpm), b = drumLoop(secLen, bpm); for (size_t i = 0; i < a.size(); ++i) a[i] = 1.6f * a[i] + 0.6f * b[i]; return a; }()};
        const char* srcName[5] = {"pluck", "pad", "drums", "vocal", "pad + drums"};
        Buf L, R;
        double t = 0;
        for (const D& d : tour)
        {
            setDefaults(p); program(p, d.prog); fresh(p);
            Buf in = srcs[d.src];
            const float norm = 0.5f / std::max(1e-6f, peak(in));      // every source peaks at -6 dBFS
            for (float& v : in) v *= norm;
            Buf oL, oR; Song s; s.playing = true; s.bpm = bpm;
            runMono(p, in, oL, oR, 128, s, [&](long long at) { if (d.morphSweep) p.set(kMorph, (float)(100.0 * 0.5 * (1.0 - std::cos(TWO_PI * (double)at / SR / secLen)))); });
            for (size_t i = 0; i < oL.size(); ++i) { const float f = (float)std::fmin(1.0, (double)(oL.size() - i) / (0.3 * SR)); L.push_back(oL[i] * f); R.push_back(oR[i] * f); }
            for (size_t i = 0; i < secs(0.5); ++i) { L.push_back(0); R.push_back(0); }
            info("%5.1f s  %-22s on %s%s", t, p.programs_[(size_t)d.prog].name.c_str(), srcName[d.src], d.morphSweep ? " (Morph swept 0 -> 100 -> 0)" : "");
            t += secLen + 0.5;
        }
        writeWav(demoPath, L, R);
        info("wrote %s (%.0f s)", demoPath, (double)L.size() / SR);
    }

    std::printf("\n%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
