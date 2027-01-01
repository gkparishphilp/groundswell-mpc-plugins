// Plankton render test: are the grains where they should be, in tune, on the beat, click-free and bounded?
// Also renders the demo (build/plankton-demo.wav).
//
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/planktontest.cpp -o tests/build/planktontest
//   tests/build/planktontest [demo.wav]          (run from plugins/Plankton; log goes to stdout)
#include <cstdlib>
#include <vector>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <chrono>
#include <algorithm>
#include <functional>

struct Birth { long long sample; float lag; float rate; bool rev; float len; };
static std::vector<Birth> g_births;
static long long g_now = 0;          // absolute sample at the start of the current chunk
#define PLANKTON_GRAIN_HOOK(off, lag, rate, rev, len) g_births.push_back({g_now + (off), (lag), (rate), (rev), (len)})

#define private public
#define protected public
#include "../src/Plankton.cpp"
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

// Process in[] -> out[] in blocks of `block`, calling `between(sampleIndex)` before each block (to move
// parameters). Transport follows `song` (ppq advances with the audio while playing).
static void run(Plankton& p, const Buf& inL, const Buf& inR, Buf& outL, Buf& outR, int block,
                const Song& song = Song(), std::function<void(long long)> between = nullptr, long long startSample = 0)
{
    const size_t n = inL.size();
    outL.assign(n, 0.0f); outR.assign(n, 0.0f);
    Buf l(block), r(block);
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
        ctx.transport.valid = true;
        ctx.transport.tempoValid = true;
        ctx.transport.bpm = song.bpm;
        ctx.transport.playing = song.playing;
        ctx.transport.ppqValid = true;
        ctx.transport.ppqPos = song.ppqStart + (double)(startSample + (long long)s) * song.bpm / (60.0 * SR);
        g_now = startSample + (long long)s;
        {
            mpc::ScopedDenormalsOff ftz;   // the host does this around every process() call
            p.process(ctx);
        }
        std::copy(l.begin(), l.begin() + m, outL.begin() + (long)s);
        std::copy(r.begin(), r.begin() + m, outR.begin() + (long)s);
    }
}

// A "clean" grain setup: one voice at a time, no randomness, unity pan, wet only.
static void clean(Plankton& p)
{
    p.set(Plankton::kOutput, 0); p.set(Plankton::kMix, 100); p.set(Plankton::kFreeze, 0); p.set(Plankton::kCatch, 0);
    p.set(Plankton::kSize, 50); p.set(Plankton::kDensity, 4); p.set(Plankton::kPosition, 500); p.set(Plankton::kSpray, 0);
    p.set(Plankton::kPitch, 0); p.set(Plankton::kScatter, 0); p.set(Plankton::kSnap, 0); p.set(Plankton::kReverse, 0);
    p.set(Plankton::kShape, 0); p.set(Plankton::kSpread, 0); p.set(Plankton::kDrift, 0); p.set(Plankton::kFeedback, 0);
    p.set(Plankton::kSmear, 0); p.set(Plankton::kTone, 0); p.set(Plankton::kSync, 0);
}

// ---------------------------------------------------------------------------------------------------
// Signals
// ---------------------------------------------------------------------------------------------------
static Buf noise(size_t n, uint32_t seed, float amp)
{
    Buf b(n); uint32_t x = seed;
    for (size_t i = 0; i < n; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; b[i] = amp * ((float)(x >> 8) / 8388608.0f - 1.0f); }
    return b;
}
static Buf sines(size_t n, std::initializer_list<double> hz, float amp, size_t from = 0, size_t to = (size_t)-1)
{
    Buf b(n, 0.0f);
    for (size_t i = from; i < std::min(n, to); ++i)
    {
        double s = 0; for (double f : hz) s += std::sin(TWO_PI * f * (double)i / SR);
        b[i] = amp * (float)s;
    }
    return b;
}
static double rms(const Buf& a, size_t i0, size_t n)
{
    double s = 0; for (size_t k = 0; k < n && i0 + k < a.size(); ++k) s += (double)a[i0 + k] * a[i0 + k];
    return n ? std::sqrt(s / (double)n) : 0.0;
}
static double goertzel(const Buf& a, size_t i0, size_t n, double hz)
{
    const double w = TWO_PI * hz / SR, c = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t k = 0; k < n; ++k)
    {
        const double win = 0.5 - 0.5 * std::cos(TWO_PI * (double)k / (double)(n - 1));
        const double s0 = a[i0 + k] * win + c * s1 - s2; s2 = s1; s1 = s0;
    }
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / (double)n;
}
static double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }
// Peak of the second difference: a click shows up as a spike here even on a loud smooth signal.
static double maxCurve(const Buf& a, size_t from, size_t to)
{
    double m = 0; for (size_t i = std::max<size_t>(from, 2); i < std::min(to, a.size()); ++i) m = std::fmax(m, std::fabs(a[i] - 2 * a[i - 1] + a[i - 2]));
    return m;
}

// ---------------------------------------------------------------------------------------------------
// Demo sources: a drum loop, a chord pad and a vocal-ish line, all synthesised here.
// ---------------------------------------------------------------------------------------------------
static void drumLoop(Buf& L, Buf& R, size_t n, double bpm)
{
    L.assign(n, 0.0f); R.assign(n, 0.0f);
    const double spb = SR * 60.0 / bpm, s16 = spb / 4.0;
    uint32_t x = 12345;
    auto rnd = [&]() { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) / 8388608.0f - 1.0f; };
    const int kick[16]  = {1,0,0,0, 0,0,1,0, 1,0,0,0, 0,0,0,1};
    const int snare[16] = {0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,0};
    for (size_t step = 0; (double)step * s16 < (double)n; ++step)
    {
        const size_t t0 = (size_t)((double)step * s16);
        const int st = (int)(step % 16);
        if (kick[st]) for (size_t k = 0; k < (size_t)(0.35 * SR) && t0 + k < n; ++k)
        {
            const double t = k / SR, f = 48.0 + 110.0 * std::exp(-t * 28.0);
            static double ph; if (k == 0) ph = 0; ph += TWO_PI * f / SR;
            const float v = 0.75f * (float)(std::sin(ph) * std::exp(-t * 7.0));
            L[t0 + k] += v; R[t0 + k] += v;
        }
        if (snare[st]) for (size_t k = 0; k < (size_t)(0.22 * SR) && t0 + k < n; ++k)
        {
            const double t = k / SR;
            const float v = (float)(0.35 * rnd() * std::exp(-t * 18.0) + 0.3 * std::sin(TWO_PI * 190.0 * t) * std::exp(-t * 25.0));
            L[t0 + k] += v * 0.9f; R[t0 + k] += v;
        }
        // closed hats on every 16th, accented on the offbeat
        const float acc = (st % 4 == 2) ? 0.22f : 0.1f;
        float hp = 0, prev = 0;
        for (size_t k = 0; k < (size_t)(0.05 * SR) && t0 + k < n; ++k)
        {
            const float w = rnd(); hp = 0.6f * (hp + w - prev); prev = w;
            const float v = acc * hp * (float)std::exp(-(double)k / SR * 70.0);
            L[t0 + k] += v * 0.7f; R[t0 + k] += v;
        }
    }
}
static void chordPad(Buf& L, Buf& R, size_t n, std::initializer_list<std::initializer_list<double>> chords, double chordSec)
{
    L.assign(n, 0.0f); R.assign(n, 0.0f);
    std::vector<std::vector<double>> cs; for (auto c : chords) cs.push_back(std::vector<double>(c));
    double lpL = 0, lpR = 0;
    std::vector<double> ph(16, 0.0);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const size_t ci = (size_t)(t / chordSec) % cs.size();
        const double inChord = std::fmod(t, chordSec);
        const double env = std::min(1.0, inChord / 0.4) * std::min(1.0, (chordSec - inChord) / 0.3);
        double sl = 0, sr = 0;
        for (size_t v = 0; v < cs[ci].size(); ++v)
            for (int d = 0; d < 2; ++d)
            {
                double& p = ph[v * 2 + d];
                p += cs[ci][v] * (d ? 1.004 : 0.996) / SR; p -= std::floor(p);
                const double saw = 2.0 * p - 1.0;
                (d ? sr : sl) += saw;
            }
        const double a = 0.06;   // gentle low-pass
        lpL += a * (sl - lpL); lpR += a * (sr - lpR);
        L[i] = (float)(0.22 * env * lpL); R[i] = (float)(0.22 * env * lpR);
    }
}
// Staccato chord stabs: 0.3 s every 2 s, so the tail has room.
static void stabs(Buf& L, Buf& R, size_t n)
{
    L.assign(n, 0.0f); R.assign(n, 0.0f);
    const double chords[3][4] = {{220.0, 261.63, 329.63, 440.0}, {174.61, 220.0, 261.63, 349.23}, {196.0, 246.94, 293.66, 392.0}};
    for (int s = 0; (double)s * 2.0 + 0.3 < (double)n / SR; ++s)
    {
        const size_t t0 = (size_t)((0.2 + 2.0 * s) * SR);
        for (size_t k = 0; k < (size_t)(0.3 * SR) && t0 + k < n; ++k)
        {
            const double t = k / SR, e = std::min(1.0, t / 0.005) * std::exp(-t * 6.0) * std::min(1.0, (0.3 - t) / 0.02);
            double v = 0; for (double f : chords[s % 3]) v += std::sin(TWO_PI * f * t) + 0.3 * std::sin(TWO_PI * 2 * f * t);
            L[t0 + k] += (float)(0.12 * e * v); R[t0 + k] += (float)(0.12 * e * v);
        }
    }
}
// Vowel-ish voice: a glottal pulse train through three formant resonators, a small melody with vibrato.
static void voice(Buf& L, Buf& R, size_t n)
{
    L.assign(n, 0.0f); R.assign(n, 0.0f);
    const double notes[] = {57, 60, 64, 62, 60, 59, 57, 55};
    const double vowels[][3] = {{730, 1090, 2440}, {270, 2290, 3010}, {570, 840, 2410}, {530, 1840, 2480}};
    double ph = 0, y[3][2] = {{0}};
    for (size_t i = 0; i < n; ++i)
    {
        const double t = i / SR;
        const double noteLen = 0.9;
        const size_t ni = (size_t)(t / noteLen) % 8;
        const double inNote = std::fmod(t, noteLen);
        const double env = std::min(1.0, inNote / 0.08) * std::min(1.0, (noteLen - 0.05 - inNote) / 0.12);
        const double f0 = 440.0 * std::pow(2.0, (notes[ni] - 69.0) / 12.0) * (1.0 + 0.012 * std::sin(TWO_PI * 5.2 * t) * std::min(1.0, inNote / 0.3));
        ph += f0 / SR; double pulse = 0; if (ph >= 1.0) { ph -= 1.0; pulse = 1.0; }
        const double* fm = vowels[(ni / 2) % 4];
        double out = 0;
        for (int k = 0; k < 3; ++k)
        {
            const double bw = 80.0 + 40.0 * k, r = std::exp(-M_PI * bw / SR);
            const double c1 = 2 * r * std::cos(TWO_PI * fm[k] / SR), c2 = -r * r;
            const double v = pulse * (1.0 - r) + c1 * y[k][0] + c2 * y[k][1];
            y[k][1] = y[k][0]; y[k][0] = v;
            out += v * (k == 0 ? 1.0 : k == 1 ? 0.6 : 0.3);
        }
        const float s = (float)(2.2 * std::max(0.0, env) * out);
        L[i] = s; R[i] = s;
    }
}

int main(int argc, char** argv)
{
    const char* demoPath = argc > 1 ? argv[1] : "build/plankton-demo.wav";
    const int BLOCK = 128;

    // =============================================================================================
    std::printf("== 1. Grains come from the right place in the buffer ==\n");
    {
        Plankton p; p.prepare(SR, 512); clean(p); p.reset();
        const size_t n = (size_t)(4.0 * SR);
        Buf inL = noise(n, 1, 0.5f), inR = noise(n, 2, 0.5f), oL, oR;
        g_births.clear();
        run(p, inL, inR, oL, oR, BLOCK);
        const float pos = 500.0f * 0.001f * (float)SR;
        int good = 0, tested = 0; double worst = 1.0; bool lagsOk = true;
        for (const Birth& b : g_births)
        {
            if (std::fabs(b.lag - pos) > 0.5f) lagsOk = false;
            const long long s0 = b.sample, len = (long long)b.len;
            if (s0 < (long long)(0.6 * SR) || s0 + len >= (long long)n) continue;
            // compare the output with window x input delayed by Position, over the middle half of the grain
            double ab = 0, aa = 0, bb = 0, ab2 = 0, bb2 = 0;
            for (long long k = len / 4; k < 3 * len / 4; ++k)
            {
                const double w = 0.5 - 0.5 * std::cos(TWO_PI * (double)k / (double)len);
                const long long t = s0 + k;
                const double x = oL[(size_t)t], y = w * inL[(size_t)(t - (long long)pos)];
                const double y2 = w * inL[(size_t)(t - (long long)pos - 441)];
                ab += x * y; aa += x * x; bb += y * y; ab2 += x * y2; bb2 += y2 * y2;
            }
            const double c = ab / std::sqrt(aa * bb), c2 = ab2 / std::sqrt(aa * bb2);
            ++tested; if (c > 0.999 && std::fabs(c2) < 0.2) ++good;
            worst = std::min(worst, c);
        }
        check(lagsOk, "every grain started at Position (500 ms = %.0f samples back)", pos);
        check(tested >= 10 && good == tested, "output = window x input from 500 ms ago (%d/%d grains, worst corr %.5f; 10 ms off: no match)", good, tested, worst);

        // Spray: start lags spread over [Position, Position + Spray]
        Plankton q; q.prepare(SR, 512); clean(q); q.set(Plankton::kSpray, 400); q.set(Plankton::kDensity, 40); q.reset();
        g_births.clear();
        run(q, inL, inR, oL, oR, BLOCK);
        float lo = 1e9f, hi = -1e9f;
        for (const Birth& b : g_births) { lo = std::min(lo, b.lag); hi = std::max(hi, b.lag); }
        check(lo >= pos - 1 && hi <= pos + 0.4f * SR + 1 && hi - lo > 0.3f * SR,
              "Spray 400 ms: grains from %.0f to %.0f ms back (inside 500..900)", lo * 1000 / SR, hi * 1000 / SR);

        // Reverse: output = window x input read backwards around the same centre
        Plankton r; r.prepare(SR, 512); clean(r); r.set(Plankton::kReverse, 100); r.reset();
        g_births.clear();
        run(r, inL, inR, oL, oR, BLOCK);
        good = 0; tested = 0;
        for (const Birth& b : g_births)
        {
            if (!b.rev) continue;
            const long long s0 = b.sample, len = (long long)b.len;
            if (s0 < (long long)(0.6 * SR) || s0 + len >= (long long)n) continue;
            // reversed: read position at k is (s0 - lag) - k
            double ab = 0, aa = 0, bb = 0;
            for (long long k = len / 4; k < 3 * len / 4; ++k)
            {
                const double w = 0.5 - 0.5 * std::cos(TWO_PI * (double)k / (double)len);
                const long long src = s0 - (long long)std::lround(b.lag) - k;
                const double x = oL[(size_t)(s0 + k)], y = w * inL[(size_t)src];
                ab += x * y; aa += x * x; bb += y * y;
            }
            ++tested; if (ab / std::sqrt(aa * bb) > 0.999) ++good;
        }
        // centre of a reversed grain: (s0 + len/2) - (s0 - lag - len/2) = lag + len  ->  lag = Position - len
        check(tested >= 10 && good == tested, "Reverse 100 %%: every grain is the input played backwards (%d/%d)", good, tested);
        bool centred = true;
        for (const Birth& b : g_births) if (std::fabs(b.lag + b.len - pos) > 1.5f) centred = false;
        check(centred, "reversed grains are centred on Position too");
    }

    // =============================================================================================
    std::printf("\n== 2. Pitch is accurate ==\n");
    {
        const size_t n = (size_t)(3.0 * SR);
        Buf in = sines(n, {440.0}, 0.4f), oL, oR;
        for (float st : {0.0f, 7.0f, -12.0f, 12.0f, 24.0f, -24.0f, 3.5f, -0.3f})
        {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kPitch, st); p.set(Plankton::kSize, 200); p.set(Plankton::kDensity, 3); p.set(Plankton::kPosition, 600);
            p.reset();
            g_births.clear();
            run(p, in, in, oL, oR, BLOCK);
            // Each grain alone (3/s, 200 ms: no overlap): frequency from the interpolated zero crossings
            // over the middle 70 % of the grain.
            const double want = 440.0 * std::pow(2.0, st / 12.0);
            double worst = 0; int measured = 0;
            for (const Birth& b : g_births)
            {
                // skip grains that could reach back before the sine started (up to 600 ms + 4 x 100 ms)
                if (b.sample < (long long)(1.2 * SR) || b.sample + (long long)b.len >= (long long)n) continue;
                const long long a0 = b.sample + (long long)(0.15 * b.len), a1 = b.sample + (long long)(0.85 * b.len);
                double first = -1, last = -1; int count = 0;
                for (long long i = a0 + 1; i < a1; ++i)
                    if (oL[(size_t)i - 1] < 0.0f && oL[(size_t)i] >= 0.0f)
                    {
                        const double t = (double)(i - 1) + oL[(size_t)i - 1] / (oL[(size_t)i - 1] - oL[(size_t)i]);
                        if (first < 0) first = t; last = t; ++count;
                    }
                if (count < 3) continue;
                const double got = SR * (double)(count - 1) / (last - first);
                worst = std::max(worst, std::fabs(cents(got, want))); ++measured;
            }
            check(measured >= 5 && worst < 1.0, "Pitch %+.1f st: %d grains at %.2f Hz, worst %.2f ct off", st, measured, want, worst);
        }
        // Scatter snapping: every grain's rate is an allowed interval
        struct { int snap; const float* set; int count; const char* name; } snaps[] = {
            {kSnOctave, kOctaveSet, 5, "Oct"}, {kSnFifth, kFifthSet, 9, "5th"}, {kSnScale, kScaleSet, 21, "Scale"}};
        for (auto& s : snaps)
        {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kPitch, 5); p.set(Plankton::kScatter, 24); p.set(Plankton::kSnap, (float)s.snap);
            p.set(Plankton::kDensity, 80); p.set(Plankton::kSize, 20); p.reset();
            g_births.clear();
            run(p, in, in, oL, oR, BLOCK);
            int bad = 0, distinct = 0; std::vector<int> seen;
            for (const Birth& b : g_births)
            {
                const float semis = 12.0f * std::log2(b.rate) - 5.0f;
                bool ok = false;
                for (int i = 0; i < s.count; ++i) if (std::fabs(semis - s.set[i]) < 0.01f) ok = true;
                if (!ok) ++bad;
                const int key = (int)std::lround(semis);
                if (std::find(seen.begin(), seen.end(), key) == seen.end()) { seen.push_back(key); ++distinct; }
            }
            check(bad == 0 && distinct >= std::min(s.count, 5), "Scatter 24 st, Snap %s: all %zu grains on the grid (%d different intervals)", s.name, g_births.size(), distinct);
        }
        // Shimmer Dust's octave scatter around +12: only 0, +12, +24 above the input
        Plankton p; p.prepare(SR, 512); p.setProgram(programNamed(p, "Shimmer Dust")); p.set(Plankton::kDrift, 0); p.reset();
        g_births.clear();
        run(p, in, in, oL, oR, BLOCK);
        int bad = 0; for (const Birth& b : g_births) { const float st = 12.0f * std::log2(b.rate); if (std::fabs(st) > 0.01f && std::fabs(st - 12) > 0.01f && std::fabs(st - 24) > 0.01f) ++bad; }
        check(bad == 0, "Shimmer Dust (Drift 0): every grain at unison, +12 or +24 st");
    }

    // =============================================================================================
    std::printf("\n== 3. Freeze holds the captured moment and lets go without clicks ==\n");
    {
        // A low chord (A minor) for 2 s, then a different low chord (G major). Freeze at 1.5 s, release at 5 s.
        const size_t n = (size_t)(8.0 * SR), tF = (size_t)(1.5 * SR), tR = (size_t)(5.0 * SR), tSwitch = (size_t)(2.0 * SR);
        Buf a = sines(n, {110.0, 130.81, 164.81}, 0.2f, 0, tSwitch);
        Buf g = sines(n, {98.0, 123.47, 146.83}, 0.2f, tSwitch);
        Buf in(n); for (size_t i = 0; i < n; ++i) in[i] = a[i] + g[i];
        for (int useCatch = 0; useCatch < 2; ++useCatch)
        {
            const char* what = useCatch ? "Catch (hold)" : "Freeze";
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSize, 150); p.set(Plankton::kDensity, 30); p.set(Plankton::kPosition, 250); p.set(Plankton::kSpray, 300);
            p.set(Plankton::kReverse, 50); p.set(Plankton::kSpread, 50); p.set(Plankton::kDrift, 60); p.set(Plankton::kDriftRate, 1.0f);
            p.reset();
            Buf oL, oR;
            const int param = useCatch ? Plankton::kCatch : Plankton::kFreeze;
            run(p, in, in, oL, oR, BLOCK, Song(), [&](long long s) {
                if (s == (long long)(tF / BLOCK * BLOCK)) p.set(param, 1);
                if (s == (long long)(tR / BLOCK * BLOCK)) p.set(param, 0);
            });
            // while frozen (from 2.5 s, after the old chord would have left the buffer): A minor, not G major
            const size_t w0 = (size_t)(3.0 * SR), wn = (size_t)(1.5 * SR);
            const double aE = goertzel(oL, w0, wn, 110.0) + goertzel(oL, w0, wn, 164.81);
            const double gE = goertzel(oL, w0, wn, 98.0) + goertzel(oL, w0, wn, 146.83);
            check(aE > 10.0 * gE && rms(oL, w0, wn) > 0.03, "%s: the frozen cloud keeps the captured chord (A %.4f vs G %.4f, rms %.3f)", what, aE, gE, rms(oL, w0, wn));
            const double held1 = rms(oL, (size_t)(2.5 * SR), (size_t)SR), held2 = rms(oL, (size_t)(4.0 * SR), (size_t)SR);
            check(std::fabs(20 * std::log10(held2 / held1)) < 3.0, "%s: frozen level holds (%.1f dB change over 1.5 s)", what, 20 * std::log10(held2 / held1));
            // after release (+ Position + Spray + a grain): the new chord
            const size_t r0 = (size_t)(6.2 * SR);
            const double aE2 = goertzel(oL, r0, wn, 110.0) + goertzel(oL, r0, wn, 164.81);
            const double gE2 = goertzel(oL, r0, wn, 98.0) + goertzel(oL, r0, wn, 146.83);
            check(gE2 > 10.0 * aE2, "%s off: the cloud follows the input again (G %.4f vs A %.4f)", what, gE2, aE2);
            // clicks: the curvature around each transition must stay within what steady frozen / live playing shows
            const double steady = std::max(maxCurve(oL, (size_t)(2.5 * SR), (size_t)(4.5 * SR)), maxCurve(oL, (size_t)(0.5 * SR), (size_t)(1.4 * SR)));
            const double atF = maxCurve(oL, tF - 2000, tF + (size_t)(0.6 * SR));
            const double atR = maxCurve(oL, tR - 2000, tR + (size_t)(1.2 * SR));
            const double steady2 = maxCurve(oL, (size_t)(6.2 * SR), (size_t)(7.9 * SR));
            check(atF <= 1.3 * steady, "%s on: no click (curvature %.5f, steady %.5f)", what, atF, steady);
            check(atR <= 1.3 * std::max(steady, steady2), "%s off: no click (curvature %.5f, steady %.5f / %.5f)", what, atR, steady, steady2);
            if (!useCatch) writeWav("build/test-freeze.wav", oL, oR);
        }
        // Hammering Freeze on and off every 37 ms with pitched, reversed, sprayed grains: still smooth
        {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSize, 120); p.set(Plankton::kDensity, 60); p.set(Plankton::kPosition, 30); p.set(Plankton::kSpray, 100);
            p.set(Plankton::kReverse, 50); p.set(Plankton::kPitch, 7); p.set(Plankton::kScatter, 12); p.set(Plankton::kSnap, 1);
            p.reset();
            const size_t n2 = (size_t)(6 * SR);
            Buf in2 = sines(n2, {110.0, 165.0}, 0.25f), oL, oR, refL, refR;
            p.set(Plankton::kLinger, 2000);   // and every release lingers, so caught and live grains interleave
            run(p, in2, in2, oL, oR, 64, Song(), [&](long long s) { p.set(Plankton::kFreeze, ((s / 1632) % 2) ? 1.0f : 0.0f); });
            Plankton q; q.prepare(SR, 512); clean(q);
            q.set(Plankton::kSize, 120); q.set(Plankton::kDensity, 60); q.set(Plankton::kPosition, 30); q.set(Plankton::kSpray, 100);
            q.set(Plankton::kReverse, 50); q.set(Plankton::kPitch, 7); q.set(Plankton::kScatter, 12); q.set(Plankton::kSnap, 1);
            q.reset();
            run(q, in2, in2, refL, refR, 64);
            const double c1 = maxCurve(oL, (size_t)SR, n2), c0 = maxCurve(refL, (size_t)SR, n2);
            check(c1 <= 1.3 * c0, "Freeze toggled every 37 ms with Linger 2 s (pitched, reversed): curvature %.4f vs %.4f never toggled", c1, c0);
        }
    }

    // =============================================================================================
    std::printf("\n== 3b. Linger: the caught cloud stays after letting go, then gives way ==\n");
    {
        const size_t n = (size_t)(10.0 * SR), tF = (size_t)(1.5 * SR), tR = (size_t)(5.0 * SR), tSwitch = (size_t)(2.0 * SR);
        Buf a = sines(n, {110.0, 130.81, 164.81}, 0.2f, 0, tSwitch);
        Buf g = sines(n, {98.0, 123.47, 146.83}, 0.2f, tSwitch);
        Buf in(n); for (size_t i = 0; i < n; ++i) in[i] = a[i] + g[i];
        auto render = [&](float lingerMs, Buf& oL, int& spawns) {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSize, 150); p.set(Plankton::kDensity, 30); p.set(Plankton::kPosition, 250); p.set(Plankton::kSpray, 300);
            p.set(Plankton::kSpread, 50); p.set(Plankton::kLinger, lingerMs);
            p.reset();
            Buf oR;
            run(p, in, in, oL, oR, BLOCK, Song(), [&](long long s) {
                if (s == (long long)(tF / BLOCK * BLOCK)) p.set(Plankton::kCatch, 1);
                if (s == (long long)(tR / BLOCK * BLOCK)) p.set(Plankton::kCatch, 0);
            });
            spawns = p.lingerSpawns_;
        };
        Buf o0, o3; int sp0 = 0, sp3 = 0;
        render(0.0f, o0, sp0);
        render(3000.0f, o3, sp3);
        auto aE = [&](const Buf& o, double t0, double len) { return goertzel(o, (size_t)(t0 * SR), (size_t)(len * SR), 110.0) + goertzel(o, (size_t)(t0 * SR), (size_t)(len * SR), 164.81); };
        auto gE = [&](const Buf& o, double t0, double len) { return goertzel(o, (size_t)(t0 * SR), (size_t)(len * SR), 98.0) + goertzel(o, (size_t)(t0 * SR), (size_t)(len * SR), 146.83); };
        check(sp0 == 0 && sp3 > 20, "Linger off draws no caught grains after release; Linger 3 s drew %d", sp3);
        check(gE(o0, 5.9, 0.5) > 5.0 * aE(o0, 5.9, 0.5), "Linger off: 0.9 s after letting go the cloud is the new chord (G %.4f vs A %.4f)", gE(o0, 5.9, 0.5), aE(o0, 5.9, 0.5));
        check(aE(o3, 5.9, 0.5) > 2.0 * gE(o3, 5.9, 0.5), "Linger 3 s: 0.9 s after letting go the caught chord still leads (A %.4f vs G %.4f)", aE(o3, 5.9, 0.5), gE(o3, 5.9, 0.5));
        const double mixA = aE(o3, 6.3, 0.5), mixG = gE(o3, 6.3, 0.5);
        check(mixA > 0.15 * mixG && mixG > 0.15 * mixA, "Linger 3 s: halfway through, both chords sound (A %.4f, G %.4f)", mixA, mixG);
        check(gE(o3, 8.4, 1.0) > 10.0 * aE(o3, 8.4, 1.0), "Linger 3 s: after it the cloud is the new chord (G %.4f vs A %.4f)", gE(o3, 8.4, 1.0), aE(o3, 8.4, 1.0));
        const double held = rms(o3, (size_t)(3.0 * SR), (size_t)(1.5 * SR)), during = rms(o3, (size_t)(5.5 * SR), (size_t)(2.5 * SR));
        check(std::fabs(20 * std::log10(during / held)) < 3.0, "Linger: no level dip while the clouds hand over (%.1f dB vs frozen)", 20 * std::log10(during / held));
        const double steady = maxCurve(o3, (size_t)(3.0 * SR), (size_t)(4.9 * SR));
        const double steady2 = maxCurve(o3, (size_t)(8.5 * SR), (size_t)(9.9 * SR));
        const double atR = maxCurve(o3, tR - 2000, (size_t)(8.5 * SR));
        check(atR <= 1.3 * std::max(steady, steady2), "Linger: no click through the release (curvature %.5f, steady %.5f / %.5f)", atR, steady, steady2);
        writeWav("build/test-linger.wav", o3, o3);

        // The hard case: a full buffer, the deepest reach (Position 3 s + Spray 1 s + Drift), pitched and
        // reversed grains, Linger 10 s, so the recorder overwrites the caught moment while it lingers.
        auto stress = [&](bool freeze) {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSize, 300); p.set(Plankton::kDensity, 40); p.set(Plankton::kPosition, 3000); p.set(Plankton::kSpray, 1000);
            p.set(Plankton::kDrift, 100); p.set(Plankton::kDriftRate, 2.0f); p.set(Plankton::kReverse, 50);
            p.set(Plankton::kScatter, 12); p.set(Plankton::kSnap, 1); p.set(Plankton::kLinger, 10000);
            p.reset();
            const size_t m = (size_t)(40.0 * SR);   // the buffer (~24 s at 44.1 kHz) is full before the freeze
            Buf inS = sines(m, {110.0, 165.0}, 0.25f), oL, oR;
            run(p, inS, inS, oL, oR, BLOCK, Song(), [&](long long s) {
                if (!freeze) return;
                if (s == (long long)(26.0 * SR) / BLOCK * BLOCK) p.set(Plankton::kFreeze, 1);
                if (s == (long long)(28.0 * SR) / BLOCK * BLOCK) p.set(Plankton::kFreeze, 0);
            });
            return std::make_pair(maxCurve(oL, (size_t)(25.0 * SR), m), p.lingerSpawns_);
        };
        const auto withFreeze = stress(true), without = stress(false);
        check(withFreeze.first <= 1.3 * without.first && withFreeze.second > 50,
              "Linger 10 s from a full buffer at the deepest reach: no clicks (curvature %.4f vs %.4f never frozen; %d caught grains)",
              withFreeze.first, without.first, withFreeze.second);
    }

    // =============================================================================================
    std::printf("\n== 3c. Tail: the cloud keeps playing after the input stops, and fades ==\n");
    {
        // A minor for 1 s (0.2-1.2 s), silence, then G major for 1 s (5.0-6.0 s), silence.
        const size_t n = (size_t)(11.0 * SR);
        Buf in(n, 0.0f);
        auto note = [&](double t0, double t1, std::initializer_list<double> hz) {
            for (size_t i = (size_t)(t0 * SR); i < (size_t)(t1 * SR); ++i)
            {
                const double t = i / SR, x = std::min(1.0, std::min((t - t0) / 0.02, (t1 - t) / 0.02));
                const double e = 0.5 - 0.5 * std::cos(M_PI * x);   // raised-cosine edges: no corners of its own
                double v = 0; for (double f : hz) v += std::sin(TWO_PI * f * t);
                in[i] = (float)(0.2 * e * v);
            }
        };
        note(0.2, 1.2, {110.0, 130.81, 164.81});
        note(5.0, 6.0, {98.0, 123.47, 146.83});
        auto render = [&](float tailMs) {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSize, 150); p.set(Plankton::kDensity, 30); p.set(Plankton::kPosition, 250); p.set(Plankton::kSpray, 200);
            p.set(Plankton::kSpread, 50); p.set(Plankton::kTail, tailMs);
            p.reset();
            Buf oL, oR;
            run(p, in, in, oL, oR, BLOCK);
            return oL;
        };
        const Buf o0 = render(0.0f), o4 = render(3000.0f);
        auto db = [](double v) { return 20.0 * std::log10(std::max(v, 1e-12)); };
        const double during = rms(o4, (size_t)(0.7 * SR), (size_t)(0.4 * SR));
        check(rms(o0, (size_t)(2.0 * SR), (size_t)(0.5 * SR)) < 1e-4, "Tail off: the cloud is gone 0.8 s after the note (%.1f dBFS)", db(rms(o0, (size_t)(2.0 * SR), (size_t)(0.5 * SR))));
        const double r1 = rms(o4, (size_t)(1.8 * SR), (size_t)(0.4 * SR)), r2 = rms(o4, (size_t)(2.8 * SR), (size_t)(0.4 * SR));
        check(r1 > 0.25 * during, "Tail 3 s: 0.6-1.0 s after the note the cloud still plays it (%.1f dB vs %.1f dB during)", db(r1), db(during));
        const double slope = db(r2) - db(r1);
        check(slope < -14.0 && slope > -26.0, "Tail 3 s: it fades about 20 dB per second (%.1f dB over 1 s)", slope);
        const double aE = goertzel(o4, (size_t)(2.0 * SR), (size_t)(0.8 * SR), 110.0) + goertzel(o4, (size_t)(2.0 * SR), (size_t)(0.8 * SR), 164.81);
        const double oE = goertzel(o4, (size_t)(2.0 * SR), (size_t)(0.8 * SR), 98.0) + goertzel(o4, (size_t)(2.0 * SR), (size_t)(0.8 * SR), 146.83);
        check(aE > 5.0 * oE, "Tail 3 s: the tail is the note that was played (A %.4f vs other %.4f)", aE, oE);
        // the tail starts once the live grains run past the note (Position, 250 ms) and lasts Tail (3 s), plus a grain
        check(rms(o4, (size_t)(4.7 * SR), (size_t)(0.25 * SR)) < 1e-5, "Tail 3 s: silent once the tail has run out (%.1f dBFS 3.5 s after the note)", db(rms(o4, (size_t)(4.7 * SR), (size_t)(0.25 * SR))));
        const double gG = goertzel(o4, (size_t)(5.55 * SR), (size_t)(0.4 * SR), 98.0) + goertzel(o4, (size_t)(5.55 * SR), (size_t)(0.4 * SR), 146.83);
        const double gA = goertzel(o4, (size_t)(5.55 * SR), (size_t)(0.4 * SR), 110.0) + goertzel(o4, (size_t)(5.55 * SR), (size_t)(0.4 * SR), 164.81);
        check(gG > 10.0 * gA && rms(o4, (size_t)(5.55 * SR), (size_t)(0.4 * SR)) > 0.6 * during, "Tail 3 s: a new note takes over at full level (G %.4f vs A %.4f)", gG, gA);
        const double steady = maxCurve(o4, (size_t)(0.6 * SR), (size_t)(1.15 * SR));
        check(maxCurve(o4, (size_t)(1.15 * SR), n) <= 1.3 * steady, "Tail: no clicks as the note ends, fades and a new one starts (curvature %.5f vs %.5f)", maxCurve(o4, (size_t)(1.15 * SR), n), steady);
        writeWav("build/test-tail.wav", o4, o4);
        // A drum-like input: short hits with gaps. The gaps fill with the last hit, then the next hit takes over.
        Buf hits(n, 0.0f);
        for (int h = 0; h < 8; ++h)
            for (size_t k = 0; k < (size_t)(0.12 * SR); ++k)
                hits[(size_t)((0.3 + 0.5 * h) * SR) + k] = (float)(0.6 * std::sin(TWO_PI * 180.0 * k / SR) * std::exp(-(double)k / SR * 30.0));
        Plankton p; p.prepare(SR, 512); clean(p); p.set(Plankton::kSize, 120); p.set(Plankton::kDensity, 30); p.set(Plankton::kPosition, 60);
        p.set(Plankton::kTail, 1500); p.reset();
        Buf hL, hR; run(p, hits, hits, hL, hR, BLOCK);
        double gapMin = 1e9;
        for (int h = 1; h < 7; ++h) gapMin = std::min(gapMin, rms(hL, (size_t)((0.3 + 0.5 * h - 0.12) * SR), (size_t)(0.08 * SR)));
        check(gapMin > 0.01, "Tail 1.5 s on hits every 0.5 s: the gaps stay filled (quietest gap %.1f dBFS)", db(gapMin));
    }

    // =============================================================================================
    std::printf("\n== 4. Synced grains follow the tempo ==\n");
    {
        struct Case { double bpm; int div; const char* name; double ppq0; int block; };
        const Case cases[] = {{120.0, kDivisionEighth, "1/8 at 120", 0.0, 128}, {93.0, 3, "1/16T at 93", 0.37, 160},
                              {174.0, kDivisionSixteenth, "1/16 at 174", 7.9, 37}, {60.0, kDivisionQuarter, "1/4 at 60", 2.0, 512}};
        for (const Case& c : cases)
        {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSync, 1); p.set(Plankton::kDivision, (float)c.div); p.set(Plankton::kSize, 20);
            p.reset();
            const size_t n = (size_t)(6.0 * SR);
            Buf in = noise(n, 3, 0.3f), oL, oR;
            g_births.clear();
            Song song; song.playing = true; song.bpm = c.bpm; song.ppqStart = c.ppq0;
            run(p, in, in, oL, oR, c.block, song);
            const double spb = SR * 60.0 / c.bpm, div = divisionBeats(c.div);
            int off = 0; double worst = 0;
            for (const Birth& b : g_births)
            {
                const double ppq = c.ppq0 + (double)b.sample / spb;
                const double frac = ppq / div - std::round(ppq / div);
                const double errSamp = std::fabs(frac * div * spb);
                worst = std::max(worst, errSamp); if (errSamp > 0.51) ++off;
            }
            // boundaries inside [ppq0, ppq0 + 6 s)
            const double ppqEnd = c.ppq0 + (6.0 * SR - 1.0) / spb;
            const double expect = std::floor(ppqEnd / div) - std::ceil(c.ppq0 / div - 1e-9) + 1.0;
            check(off == 0 && (double)g_births.size() == expect,
                  "Sync %s (block %d): %zu grains (expected %.0f), all within %.2f samples of the grid", c.name, c.block, g_births.size(), expect, worst);
        }
        // Stopped transport: free-running at the song tempo
        {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSync, 1); p.set(Plankton::kDivision, (float)kDivisionEighth); p.reset();
            const size_t n = (size_t)(3.0 * SR);
            Buf in = noise(n, 4, 0.3f), oL, oR;
            g_births.clear();
            Song song; song.playing = false; song.bpm = 100.0;
            run(p, in, in, oL, oR, 128, song);
            const double want = SR * 60.0 / 100.0 * 0.5;
            bool even = g_births.size() > 4;
            for (size_t i = 1; i < g_births.size(); ++i) if (std::fabs((double)(g_births[i].sample - g_births[i - 1].sample) - want) > 1.01) even = false;
            check(even, "Sync with the transport stopped: a grain every 1/8 at the song tempo (%zu grains, %.0f samples apart)", g_births.size(), want);
        }
        // Free mode: Density per second on average, with jitter
        {
            Plankton p; p.prepare(SR, 512); clean(p); p.set(Plankton::kDensity, 25); p.reset();
            const size_t n = (size_t)(8.0 * SR);
            Buf in = noise(n, 5, 0.3f), oL, oR;
            g_births.clear();
            run(p, in, in, oL, oR, 128);
            const double perSec = (double)g_births.size() / 8.0;
            double minGap = 1e9, maxGap = 0;
            for (size_t i = 1; i < g_births.size(); ++i) { const double gp = (double)(g_births[i].sample - g_births[i - 1].sample); minGap = std::min(minGap, gp); maxGap = std::max(maxGap, gp); }
            check(std::fabs(perSec - 25.0) < 1.5 && minGap >= 0.79 * SR / 25 && maxGap <= 1.21 * SR / 25,
                  "Density 25/s free: %.2f grains/s, gaps %.0f..%.0f ms (+-20 %% jitter)", perSec, minGap * 1000 / SR, maxGap * 1000 / SR);
        }
        // Synced Drift follows the song position (same place in the bar -> same drift)
        {
            Plankton p; p.prepare(SR, 512); clean(p);
            p.set(Plankton::kSync, 1); p.set(Plankton::kDrift, 100); p.set(Plankton::kDriftRate, p.param(Plankton::kDriftRate).toPlain(3.0f / 7.0f));   // 1 bar
            p.reset();
            const size_t n = (size_t)(4.0 * SR);
            Buf in = noise(n, 6, 0.3f), oL, oR;
            Song song; song.playing = true; song.bpm = 120.0;
            std::vector<int64_t> segs; std::vector<double> phases;
            run(p, in, in, oL, oR, 128, song, [&](long long) { segs.push_back(p.driftSeg_); phases.push_back(p.driftPhase_); });
            // after the run, check the last chunk's segment against the song position
            const double ppqEnd = (double)((n - 1) / 128 * 128) * 120.0 / (60.0 * SR);
            check(p.driftSeg_ == (int64_t)std::floor(ppqEnd / 4.0) && std::fabs(p.driftPhase_ - (ppqEnd / 4.0 - std::floor(ppqEnd / 4.0))) < 1e-6,
                  "Sync Drift (1 bar): wander segment %lld, phase %.3f = song position %.3f bars", (long long)p.driftSeg_, p.driftPhase_, ppqEnd / 4.0);
            std::string label; p.formatValue(Plankton::kDriftRate, p.get(Plankton::kDriftRate), label);
            check(label == "1 bar", "Drift Rate shows a musical period when synced (\"%s\")", label.c_str());
        }
    }

    // =============================================================================================
    std::printf("\n== 5. Feedback stays bounded ==\n");
    {
        Plankton p; p.prepare(SR, 512); p.setProgram(programNamed(p, "Smear Wash"));
        p.set(Plankton::kFeedback, 100); p.set(Plankton::kPitch, 12); p.set(Plankton::kScatter, 12); p.set(Plankton::kSnap, 1);
        p.set(Plankton::kDensity, 120); p.set(Plankton::kSize, 300); p.set(Plankton::kMix, 100); p.set(Plankton::kOutput, 6);
        p.reset();
        const size_t n = (size_t)(30.0 * SR);
        Buf in = noise(n, 7, 0.9f), oL, oR;
        for (size_t i = (size_t)(15 * SR); i < n; ++i) in[i] = 0.0f;        // loud noise for 15 s, then silence
        Buf inR = in;
        run(p, in, inR, oL, oR, BLOCK);
        double peak = 0; bool finite = true;
        for (size_t i = 0; i < n; ++i) { peak = std::max(peak, (double)std::fabs(oL[i])); peak = std::max(peak, (double)std::fabs(oR[i])); if (!std::isfinite(oL[i]) || !std::isfinite(oR[i])) finite = false; }
        float bufPeak = 0; for (float v : p.buf_) bufPeak = std::max(bufPeak, std::fabs(v));
        const double r1 = rms(oL, (size_t)(4 * SR), (size_t)(2 * SR)), r2 = rms(oL, (size_t)(12 * SR), (size_t)(2 * SR));
        const double tail = rms(oL, (size_t)(27 * SR), (size_t)(2 * SR));
        check(finite && peak <= 1.0, "Feedback 100 %% + octave shimmer, +6 dB out, 0.9 noise: output peak %.3f, finite", peak);
        check(bufPeak <= 1.0f, "buffer never exceeds full scale (peak %.3f)", bufPeak);
        check(r2 < r1 * 1.6, "cloud level does not keep growing (rms %.3f at 4 s, %.3f at 12 s)", r1, r2);
        info("12 s after the input stops the feedback tail sits at %.1f dBFS rms (guarded; it does not run away)", 20 * std::log10(std::max(1e-9, tail)));
        check(tail < 0.5, "feedback tail stays below -6 dBFS rms after the input stops (%.3f)", tail);
    }

    // =============================================================================================
    std::printf("\n== 6. No NaNs or denormals (random extremes, every program) ==\n");
    {
        bool finite = true; long long denorm = 0; int runs = 0;
        uint32_t x = 99;
        auto rnd = [&]() { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (float)(x >> 8) / 16777216.0f; };
        for (int pr = 0; pr < 8; ++pr)
        {
            Plankton p; p.prepare(SR, 512); p.setProgram(pr); p.reset();
            const size_t n = (size_t)(6.0 * SR);
            Buf in = noise(n, 10 + pr, 0.5f);
            for (size_t i = (size_t)(2 * SR); i < n; ++i) in[i] = (i < (size_t)(3 * SR)) ? in[i] * 1e-30f : 0.0f;   // tiny, then silence
            Buf oL, oR;
            run(p, in, in, oL, oR, 96, Song(), [&](long long s) {
                if (s % 4800 == 0 && s > 0) { const int k = (int)(rnd() * Plankton::kNumParams); p.setNormalised(k, rnd() < 0.3f ? (rnd() < 0.5f ? 0.0f : 1.0f) : rnd()); }
            });
            for (size_t i = 0; i < n; ++i)
            {
                if (!std::isfinite(oL[i]) || !std::isfinite(oR[i])) finite = false;
                if (oL[i] != 0.0f && std::fabs(oL[i]) < 1.17549435e-38f) ++denorm;
                if (oR[i] != 0.0f && std::fabs(oR[i]) < 1.17549435e-38f) ++denorm;
            }
            for (float v : p.buf_) if (v != 0.0f && std::fabs(v) < 1.17549435e-38f) ++denorm;
            ++runs;
        }
        check(finite, "all output finite over %d programs with random parameter jumps", runs);
        check(denorm == 0, "no denormal samples in the output or the buffer (%lld)", denorm);
        // Every parameter at both extremes at once
        for (int corner = 0; corner < 2; ++corner)
        {
            Plankton p; p.prepare(SR, 512);
            for (int k = 0; k < Plankton::kNumParams; ++k) if (k != Plankton::kFreeze && k != Plankton::kCatch) p.setNormalised(k, (float)corner);
            p.set(Plankton::kAnswer, 0);           // (it would wait for this noise to stop)
            p.reset();
            const size_t n = (size_t)(8 * SR);     // Position + Spray + Drift reach 4.75 s back at the maximum
            Buf in = noise(n, 20, 0.7f), oL, oR;
            run(p, in, in, oL, oR, 512);
            double peak = 0; bool fin = true;
            for (size_t i = 0; i < n; ++i) { if (!std::isfinite(oL[i])) fin = false; peak = std::max(peak, (double)std::fabs(oL[i])); }
            check(fin && peak <= 1.0 && peak > 0.01, "every parameter at its %s: finite, peak %.3f", corner ? "maximum" : "minimum", peak);
        }
        // Sample rates
        for (double sr : {44100.0, 48000.0, 96000.0})
        {
            Plankton p; p.prepare(sr, 256); p.setProgram(programNamed(p, "Shimmer Dust")); p.reset();
            const size_t n = (size_t)(2 * sr);
            Buf in = noise(n, 30, 0.5f), oL(n), oR(n);
            bool fin = true;
            Buf l(256), r(256);
            for (size_t s = 0; s < n; s += 256)
            {
                for (int k = 0; k < 256; ++k) l[k] = r[k] = in[s + k < n ? s + k : 0];
                float* io[2] = {l.data(), r.data()};
                mpc::ProcessContext ctx; ctx.inputs = io; ctx.outputs = io; ctx.numInputs = 2; ctx.numOutputs = 2;
                ctx.numFrames = 256; ctx.sampleRate = sr;
                mpc::ScopedDenormalsOff ftz; p.process(ctx);
                for (int k = 0; k < 256; ++k) if (!std::isfinite(l[k])) fin = false;
            }
            check(fin && p.bufFrames_ >= (int)(6.0 * sr), "%.0f kHz: finite, %.1f s of buffer", sr / 1000, p.bufFrames_ / sr);
        }
    }

    // =============================================================================================
    std::printf("\n== 7. CPU (desktop, for orientation) and the voice cap ==\n");
    {
        struct Load { const char* name; float density, size; float pitch, scatter; float smear; };
        const Load loads[] = {{"default (16/s, 90 ms)", 16, 90, 0, 0, 25}, {"busy (50/s, 200 ms)", 50, 200, 0, 7, 50},
                              {"maximum (200/s, 500 ms, +24 st, scatter 24)", 200, 500, 24, 24, 100}};
        for (const Load& L : loads)
        {
            Plankton p; p.prepare(SR, 128); p.setProgram(0);
            p.set(Plankton::kDensity, L.density); p.set(Plankton::kSize, L.size); p.set(Plankton::kPitch, L.pitch);
            p.set(Plankton::kScatter, L.scatter); p.set(Plankton::kSmear, L.smear); p.set(Plankton::kFeedback, 50); p.set(Plankton::kTone, -40);
            p.set(Plankton::kSpread, 100);
            p.reset();
            const size_t n = (size_t)(20.0 * SR);
            Buf in = noise(n, 40, 0.4f), oL, oR;
            int maxActive = 0;
            const auto t0 = std::chrono::steady_clock::now();
            run(p, in, in, oL, oR, 128, Song(), [&](long long) {
                int a = 0; for (const Grain& g : p.grains_) a += g.active ? 1 : 0; maxActive = std::max(maxActive, a); });
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const double pct = 100.0 * secs / 20.0;
            info("%s: %.2f %% of one desktop core, up to %d grains at once, %d triggers skipped", L.name, pct, maxActive, p.skipped_);
            if (L.density == 200) check(maxActive <= kPool && p.skipped_ > 0, "maximum density is capped at %d grains (extra triggers skipped, none cut off)", kPool);
            check(pct < 3.0, "%s under 3 %% of a desktop core (%.2f %%)", L.name, pct);
        }
    }

    // =============================================================================================
    std::printf("\n== 8. New in 1.2 ==\n");
    {
        typedef Plankton K;
        const double spb = SR * 0.5;                    // 120 BPM
        Song song; song.playing = true; song.bpm = 120;
        auto dB = [](double x) { return 20.0 * std::log10(std::max(1e-12, x)); };
        auto secs = [](double t) { return (size_t)(t * SR); };
        const Buf nz = noise(secs(12), 7, 0.3f);
        Buf oL, oR;

        // ---- Scan
        auto slope = [&](bool freeze, float speed, float len, bool& pitchOk)
        {   // how fast the reading point moves through the sound, 1 = as recorded
            K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 50); p.set(K::kPosition, 100); p.set(K::kScan, 1); p.set(K::kScanSpeed, speed); p.set(K::kScanLength, len); p.reset();
            g_births.clear();
            run(p, nz, nz, oL, oR, 256, Song(), [&](long long s) { p.set(K::kFreeze, freeze && s >= (long long)secs(5) ? 1.0f : 0.0f); });
            std::vector<double> v; pitchOk = true;
            for (size_t i = 1; i < g_births.size(); ++i)
            {
                const Birth& a = g_births[i - 1]; const Birth& b = g_births[i]; if (a.sample < (long long)secs(6)) continue;
                pitchOk &= b.rate == 1.0f;
                const double lagMove = -(double)(b.lag - a.lag) + (freeze ? 0.0 : (double)(b.sample - a.sample));
                v.push_back(lagMove / (double)(b.sample - a.sample));
            }
            std::sort(v.begin(), v.end()); return v.empty() ? -99.0 : v[v.size() / 2];
        };
        bool ok1, ok2, ok3, ok4, ok5;
        const double f10 = slope(true, 10, 2, ok1), f0 = slope(true, 0, 2, ok2), fr = slope(true, -50, 2, ok3), l40 = slope(false, 40, 1, ok4), lb = slope(false, -100, 1, ok5);
        check(std::fabs(f10 - 0.1) < 0.005 && std::fabs(f0) < 0.001 && std::fabs(fr + 0.5) < 0.01, "Scan, frozen: 10 %% moves at %.3f, 0 stands still (%.3f), -50 %% runs back at %.3f", f10, f0, fr);
        check(std::fabs(l40 - 0.4) < 0.01 && std::fabs(lb + 1.0) < 0.02, "Scan, live: 40 %% moves at %.3f, -100 %% at %.3f", l40, lb);
        check(ok1 && ok2 && ok3 && ok4 && ok5, "and the pitch stays where it was");

        // ---- Chords
        {
            bool in = true, all = true, rise = true;
            for (int c = 1; c < kNumChords; ++c) for (int oct = 0; oct < 3; ++oct)
            {
                K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 60); p.set(K::kChord, (float)c); p.set(K::kOctaves, (float)oct); p.reset(); g_births.clear();
                run(p, Buf(secs(3), 0.1f), Buf(secs(3), 0.1f), oL, oR, 256);
                std::vector<int> seen(64, 0); 
                for (const Birth& b : g_births) { const double st = 12 * std::log2((double)b.rate); const int i = (int)std::lround(st); bool hit = false;
                    for (int k = 0; k < kChords[c].count; ++k) for (int o = 0; o <= oct; ++o) hit |= i == std::min(99, kChords[c].notes[k] + 12 * o); in &= (hit || i <= 24) && std::fabs(st - i) < 0.01; if (i >= 0 && i < 64) seen[(size_t)i]++; }
                for (int k = 0; k < kChords[c].count; ++k) all &= seen[(size_t)kChords[c].notes[k]] > 0;
            }
            K p; p.prepare(SR, 512); clean(p); p.set(K::kSync, 1); p.set(K::kChord, 7); p.set(K::kOrder, 1); p.reset(); g_births.clear();
            run(p, nz, nz, oL, oR, 256, song);
            int up = 0, tot = 0; for (size_t i = 1; i < g_births.size(); ++i) { ++tot; up += g_births[i].rate > g_births[i - 1].rate; }
            rise = std::fabs((double)up / tot - 0.75) < 0.02;
            check(in && all, "every chord, over 1 to 3 octaves: only its own notes, dead in tune, and all of them");
            check(rise, "Order Up with Sync is an arpeggio (up three times out of four on a four-note chord)");
        }

        // ---- Hits
        {
            Buf drum(secs(10), 0.0f); std::vector<long long> at;
            for (int h = 0; h < 9; ++h) { const size_t a = secs(0.5 + h * 1.0); at.push_back((long long)a); for (size_t k = 0; k < secs(0.12); ++k) drum[a + k] = (h % 2 ? 0.5f : 0.25f) * std::sin(TWO_PI * 180 * k / SR) * std::exp(-(double)k / SR * 30.0); }
            static const char* nm[4] = {"", "Scatter", "Bounce", "Slow"};
            for (int m = 1; m < 4; ++m)
            {
                K p; p.prepare(SR, 512); clean(p); p.set(K::kSize, 40); p.set(K::kCloud, 0); p.set(K::kHits, (float)m); p.set(K::kHitGrains, 8); p.set(K::kHitLength, 600); p.reset(); g_births.clear();
                run(p, drum, drum, oL, oR, 200);
                bool each = true, from = true, shape = true; double first = 0;
                for (long long a : at)
                {
                    std::vector<Birth> b; for (const Birth& x : g_births) if (x.sample >= a && x.sample < a + (long long)secs(0.95)) b.push_back(x);
                    std::sort(b.begin(), b.end(), [](const Birth& x, const Birth& y) { return x.sample < y.sample; });
                    each &= b.size() == 8; if (b.size() != 8) continue;
                    for (const Birth& x : b) from &= std::fabs((double)(x.sample - a) - x.lag) < 0.009 * SR;   // starts at the hit
                    const double g0 = (double)(b[1].sample - b[0].sample), g1 = (double)(b[7].sample - b[6].sample);
                    first = std::max(first, (double)(b[0].sample - a) / SR * 1000);
                    if (m == 2) shape &= g1 < 0.3 * g0; if (m == 3) shape &= g1 > 3 * g0;
                }
                check(each && from && shape && g_births.size() == 72, "Hits %s: %zu grains for 9 hits, 8 each, all replaying the hit itself%s", nm[m], g_births.size(), m == 2 ? ", closer and closer" : m == 3 ? ", further and further apart" : "");
            }
            K p; p.prepare(SR, 512); clean(p); p.set(K::kCloud, 0); p.set(K::kHits, 1); p.reset(); g_births.clear();
            Buf hold = sines(secs(6), {220.0, 277.0}, 0.2f); for (size_t i = 0; i < secs(0.02); ++i) hold[i] *= (float)i / secs(0.02);
            run(p, hold, hold, oL, oR, 128);
            check(g_births.size() == 8, "a held chord is one hit (%zu grains)", g_births.size());
        }

        // ---- Shuffle
        {
            const size_t bar = (size_t)(4 * spb), div = (size_t)(spb / 2);
            auto go = [&](float amount, int freezeAt, const Buf& in, int block) { K p; p.prepare(SR, 512); clean(p); p.set(K::kSync, 1); p.set(K::kDivision, kDivisionEighth); p.set(K::kShuffle, amount); p.reset(); g_births.clear();
                run(p, in, in, oL, oR, block, song, [&](long long s) { p.set(K::kFreeze, freezeAt > 0 && s >= (long long)freezeAt ? 1.0f : 0.0f); }); };
            const Buf low = sines(secs(12), {61.0, 97.0, 143.0}, 0.2f);
            go(0.5f, 0, low, 128);
            size_t same = 0, tot = 0; for (size_t i = 2 * bar; i < low.size(); ++i) { ++tot; same += std::fabs(oL[i] - low[i - bar]) < 0.003; }
            check((double)same / tot > 0.93, "Shuffle at its lowest runs the loop on, one bar late (%.1f %% of it untouched)", 100.0 * same / tot);
            go(100, 0, nz, 100);
            bool grid = true; std::vector<int> used(9, 0); int n = 0;
            for (const Birth& b : g_births) { if (b.sample < (long long)(2 * bar)) continue; const double j = b.lag / (double)div, frac = std::fabs(j * 4 - std::lround(j * 4)) * div / 4; grid &= frac < 3; const long long onGrid = b.sample % (long long)div; if (onGrid < 3 || onGrid > (long long)div - 3) { ++n; const int k = (int)std::lround(j); if (k >= 0 && k < 9) used[(size_t)k]++; } }
            bool every = true; for (int k = 1; k <= 8; ++k) every &= used[(size_t)k] > 0;
            check(grid && every && n > 20, "Shuffle 100 %%: every slice starts on the beat, and all eight get used");
            const double pk = maxCurve(oL, 2 * bar, oL.size()), in = maxCurve(nz, 0, nz.size());
            check(pk < 1.3 * in, "no clicks between slices");
            go(0.5f, (int)(3 * bar + div / 3), nz, 128);
            double e = 0, en = 0; for (size_t i = 4 * bar; i + bar < secs(12); ++i) { e += std::pow(oL[i + bar] - oL[i], 2); en += oL[i] * oL[i]; }
            const double heldTo = dB(std::sqrt(e / en));
            check(heldTo < -8, "frozen, it is a beat repeat: every bar the same (%.0f dB apart)", heldTo);
        }

        // ---- Glow
        {
            Buf dl, dr, pl, pr; drumLoop(dl, dr, secs(8), 120); chordPad(pl, pr, secs(8), {{146.83, 220.0, 277.18, 349.23}, {116.54, 174.61, 233.08, 293.66}}, 4.0);
            double worst = 0; std::string list;
            for (int src = 0; src < 2; ++src) for (float tone : {500.0f, 1400.0f, 4000.0f})
            {
                double v[2];
                for (int k = 0; k < 2; ++k) { K p; p.prepare(SR, 512); p.set(K::kMix, 100); p.set(K::kDensity, 30); p.set(K::kGlow, k ? 100.0f : 0.0f); p.set(K::kGlowTone, tone); p.reset(); run(p, src ? pl : dl, src ? pr : dr, oL, oR, 128); v[k] = dB(rms(oL, secs(1), secs(7))); }
                char t[24]; std::snprintf(t, sizeof t, " %+.1f", v[1] - v[0]); list += t; if (std::fabs(v[1] - v[0]) > std::fabs(worst)) worst = v[1] - v[0];
            }
            check(std::fabs(worst) < 5, "Glow keeps the level (drums then pad, at 500, 1400 and 4000 Hz:%s dB)", list.c_str());
            auto ring = [&](float glow) { K p; p.prepare(SR, 512); clean(p); p.set(K::kSize, 200); p.set(K::kGlow, glow); p.reset(); run(p, nz, nz, oL, oR, 128); 
                double sum = 0, top = 0; for (double hz = 200; hz < 9000; hz *= 1.06) { const double m = goertzel(oL, secs(2), secs(0.15), hz); sum += m * m; top = std::max(top, m * m); } return top / sum; };
            check(ring(100) > ring(0), "a glowing grain is a colour, not the whole spectrum");
        }

        // ---- Clean
        {
            auto up = [&](double hz, float st, int q, double look) { K p; p.prepare(SR, 512); clean(p); p.set(K::kSize, 300); p.set(K::kDensity, 20); p.set(K::kPitch, st); p.set(K::kQuality, (float)q); p.reset();
                const Buf in = sines(secs(4), {hz}, 0.5f); run(p, in, in, oL, oR, 128); (void)look; return dB(rms(oL, secs(2), secs(2))); };
            const double a = up(9000, 24, 0, 0), b = up(9000, 24, 1, 0), c = up(2000, 24, 0, 0), d = up(2000, 24, 1, 0);
            check(b < a - 30, "Clean: a 9 kHz tone two octaves up can't be heard, so it is gone (%.0f dB; Normal folds it back at %.0f dB)", b, a);
            check(std::fabs(c - d) < 1.5, "and what does fit is left alone (%.1f dB)", d - c);
            K p; p.prepare(SR, 512); clean(p); p.set(K::kSize, 100); p.set(K::kDensity, 30); p.set(K::kPitch, 19); p.set(K::kQuality, 1); p.reset();
            const Buf in = sines(secs(6), {220.0, 330.0}, 0.2f); double base = 0;
            run(p, in, in, oL, oR, 128); base = maxCurve(oL, secs(1), secs(6));
            p.reset(); run(p, in, in, oL, oR, 128, Song(), [&](long long s) { p.set(K::kFreeze, (float)((s / (long long)secs(0.31)) & 1)); });
            check(maxCurve(oL, secs(1), secs(6)) < 1.5 * base, "Freeze on and off with Clean on: no clicks (%.4f against %.4f playing)", maxCurve(oL, secs(1), secs(6)), base);
        }

        // ---- Bloom, on every program
        {
            Buf dl, dr, pl, pr; drumLoop(dl, dr, secs(12), 120); chordPad(pl, pr, secs(12), {{146.83, 220.0, 277.18, 349.23}, {116.54, 174.61, 233.08, 293.66}}, 3.0);
            double lo = 0, hi = 0, land = 0, burst = -99; std::string wl, wh, wa, wb;
            K names; 
            for (int pr0 = 0; pr0 < names.numPrograms(); ++pr0) for (int src = 0; src < 2; ++src)
            {
                Buf a, b, x, y;
                for (int k = 0; k < 2; ++k) { K p; p.prepare(SR, 512); p.setProgram(pr0); p.set(K::kBloomTime, 2); p.reset(); run(p, src ? pl : dl, src ? pr : dr, k ? x : a, k ? y : b, 256, song, [&](long long s) { p.set(K::kBloom, k && s >= (long long)secs(3) && s < (long long)secs(6) ? 1.0f : 0.0f); }); }
                auto lv = [&](const Buf& l, const Buf& r, double t0, double t1) { return dB(std::hypot(rms(l, secs(t0), secs(t1 - t0)), rms(r, secs(t0), secs(t1 - t0)))); };
                auto pk = [&](const Buf& l, const Buf& r, double t0, double t1) { double m = 0; for (size_t i = secs(t0); i < secs(t1); ++i) m = std::max(m, (double)std::max(std::fabs(l[i]), std::fabs(r[i]))); return dB(m); };
                const std::string who = names.programs_[(size_t)pr0].name + (src ? "/pad" : "/drums");
                const double h = lv(x, y, 4, 6) - lv(a, b, 4, 6), e = lv(x, y, 8.5, 12) - lv(a, b, 8.5, 12), g = pk(x, y, 6, 8) - pk(a, b, 0, 12);
                if (h < lo) { lo = h; wl = who; } if (h > hi) { hi = h; wh = who; } if (names.programs_[(size_t)pr0].plainValues[K::kShuffle] == 0 && std::fabs(e) > std::fabs(land)) { land = e; wa = who; } if (g > burst) { burst = g; wb = who; }
            }
            info("Bloom held %+.1f (%s) to %+.1f dB (%s); after %+.1f (%s); loudest on the way back %+.1f dB over the program's own peak (%s)", lo, wl.c_str(), hi, wh.c_str(), land, wa.c_str(), burst, wb.c_str());
            check(lo > -5 && hi < 5, "Bloom keeps the level on every program");
            check(std::fabs(land) < 1.5, "and leaves it where it was (Shuffle programs aside: they never play the same twice)");
            check(burst < 3, "no burst on the way back");
            K p; p.prepare(SR, 512); clean(p); p.set(K::kSize, 60); p.set(K::kDensity, 20); p.set(K::kBloomTime, 1); p.reset(); g_births.clear();
            run(p, nz, nz, oL, oR, 128, song, [&](long long s) { p.set(K::kBloom, s >= (long long)secs(4) && s < (long long)secs(8) ? 1.0f : 0.0f); });
            int before = 0, during = 0, oct = 0, after = 0; for (const Birth& b : g_births) { const double t = b.sample / SR; if (t < 4) ++before; else if (t > 5 && t < 8) { ++during; oct += b.rate > 1.99f && b.rate < 2.01f; } else if (t > 9.1) { ++after; if (b.rate != 1.0f) after += 1000; } }
            check(during > 3 * before * 3 / 4 && std::fabs((double)oct / during - 0.85) < 0.08 && after < 80, "Bloom: %.0f grains a second become %.0f, %.0f %% of them an octave up, and it all goes back", before / 4.0, during / 3.0, 100.0 * oct / during);
            p.set(K::kBloom, 1); p.set(K::kCatch, 1); const std::vector<uint8_t> st = p.internalSaveState(); K q; q.prepare(SR, 512); q.internalLoadState(st.data(), st.size());
            check(!q.getBool(K::kBloom) && !q.getBool(K::kCatch), "a song never opens with a button held");
        }

        // ---- the picture
        {
            K p; p.prepare(SR, 512); p.reset(); int moves = 0, frozenMoves = 0; float pv = 0, dark = 1, lit = 0;
            const Buf z(secs(3), 0.0f);
            run(p, z, z, oL, oR, 128, Song(), [&](long long) { dark = p.get(K::kSwarm); });
            run(p, nz, nz, oL, oR, 128, Song(), [&](long long s) { p.set(K::kFreeze, s > (long long)secs(6) ? 1.0f : 0.0f); const float v = p.get(K::kSwarm); if (v != pv) { ++moves; if (s > (long long)secs(7)) { const int a = (int)std::lround(pv * 29), b = (int)std::lround(v * 29); frozenMoves += (a % 6) != (b % 6); } pv = v; } lit = std::max(lit, v); });
            check(dark == 0 && lit > 0.2f && moves > 20 && frozenMoves == 0 && moves < 12 * 12.5, "the swarm is dark in silence, glows with the grains and stands still when frozen (%d updates in 12 s)", moves);
        }

        // ---- worst cases, all at once
        {
            K p; p.prepare(SR, 512); p.set(K::kSync, 1); p.set(K::kShuffle, 80); p.set(K::kDivision, 0); p.set(K::kSize, 500); p.set(K::kGlow, 100); p.set(K::kQuality, 1); p.set(K::kChord, 11); p.set(K::kOctaves, 2); p.set(K::kHits, 1); p.set(K::kHitGrains, 24); p.set(K::kScan, 1); p.set(K::kSmear, 100); p.set(K::kFeedback, 60); p.set(K::kTone, -40); p.set(K::kBloom, 1);
            Buf dl, dr; drumLoop(dl, dr, secs(12), 120); double best = 1e9;
            for (int k = 0; k < 3; ++k) { p.reset(); const auto t0 = std::chrono::steady_clock::now(); run(p, dl, dr, oL, oR, 128, song); best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); }
            info("everything on, 48 grains glowing: %.2f %% of one desktop core", 100 * best / 12);
            check(100 * best / 12 < 1.5, "worst case under 1.5 %% of a desktop core");
            uint32_t x = 99; bool fin = true; double mx = 0;
            for (int round = 0; round < 8; ++round)
            {
                K q; q.prepare(SR, 512); q.setProgram((int)(round * 3)); q.reset();
                run(q, dl, dr, oL, oR, 37 + round * 60, song, [&](long long) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; if (x % 9 == 0) { const int i = 1 + (int)((x >> 8) % (K::kSwarm - 1)); q.setNormalised(i, (float)((x >> 16) & 255) / 255.0f); } });
                for (size_t i = 0; i < oL.size(); ++i) { fin &= std::isfinite(oL[i]) && std::isfinite(oR[i]); mx = std::max(mx, (double)std::max(std::fabs(oL[i]), std::fabs(oR[i]))); }
            }
            check(fin && mx <= 1.0001, "every control thrown about at random: no NaN, never over full scale (%.3f)", mx);
        }
    }

    // =============================================================================================
    std::printf("\n== 8b. New in 1.3 ==\n");
    {
        typedef Plankton K;
        const double spb = SR * 0.5;
        Song song; song.playing = true; song.bpm = 120;
        auto secs = [](double t) { return (size_t)(t * SR); };
        auto dB = [](double x) { return 20.0 * std::log10(std::max(1e-12, x)); };
        Buf oL, oR;
        auto tone = [&](Buf& b, double t0, double t1, double hz, float amp = 0.3f) {      // a soft-edged saw-ish note
            const size_t a = secs(t0), z = std::min(b.size(), secs(t1)); const double f = 0.004 * SR;
            for (size_t i = a; i < z; ++i) { const double ph = TWO_PI * hz * (double)(i - a) / SR; const double e = std::min(1.0, std::min((double)(i - a), (double)(z - i)) / f);
                b[i] += (float)(amp * e * (std::sin(ph) + 0.5 * std::sin(2 * ph) + 0.33 * std::sin(3 * ph)) / 1.5); } };
        auto hzOf = [](int m) { return 440.0 * std::pow(2.0, (m - 69) / 12.0); };

        // ---- Answer
        {
            Buf in(secs(12), 0.0f); tone(in, 1.10, 1.60, hzOf(57)); tone(in, 1.60, 2.15, hzOf(64));
            auto go = [&](int mode, float rep, int block, const Song& sg, float gap = 220) { K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 40); p.set(K::kSize, 60); p.set(K::kAnswer, (float)mode); p.set(K::kRepeats, rep); p.set(K::kGap, gap); p.reset(); g_births.clear(); run(p, in, in, oL, oR, block, sg); };
            auto firstLast = [&](double& a, double& z) { a = 99; z = 0; for (const Birth& b : g_births) { a = std::min(a, b.sample / SR); z = std::max(z, b.sample / SR); } };
            double a, z;
            go(1, 0, 128, Song()); firstLast(a, z);
            check(a > 2.30 && a < 2.45, "Answer Now: silent while you play, and it starts %.0f ms after you stop (Gap 220)", (a - 2.15) * 1000);
            check(z - a > 0.9 && z - a < 1.2, "Repeats 0: one reply, as long as the phrase (%.2f s)", z - a);
            const double A1 = goertzel(oL, secs(a + 0.1), secs(0.3), hzOf(57)), E1 = goertzel(oL, secs(a + 0.1), secs(0.3), hzOf(64)), A2 = goertzel(oL, secs(a + 0.65), secs(0.3), hzOf(57)), E2 = goertzel(oL, secs(a + 0.65), secs(0.3), hzOf(64));
            check(A1 > 8 * E1 && E2 > 8 * A2, "it plays the phrase back in order: the A, then the E");
            check(rms(oL, 0, secs(2.3)) < 1e-6 && rms(oL, secs(a + 2), secs(2)) < 1e-6, "and nothing before or after");
            bool inside = true; for (const Birth& b : g_births) { const double src = (b.sample - b.lag + 0.5 * b.len) / SR; inside &= src > 1.05 && src < 2.23; }
            check(inside, "every grain is taken from the phrase");
            bool grid = true; std::string list;
            for (int mode : {2, 3}) for (int block : {64, 441, 512}) for (double bpm : {87.0, 120.0, 171.0}) for (double at0 : {0.0, 2.3})
            {
                Song sg; sg.playing = true; sg.bpm = bpm; sg.ppqStart = at0; go(mode, 0, block, sg); firstLast(a, z);
                const double u = (mode == 3 ? 4 : 1), q = (at0 + a * bpm / 60) / u; const double late = (q - std::floor(q + 0.002)) * u * 60 / bpm; grid &= late < 0.003 && a > 2.3 && a < 2.4 + u * 60 / bpm;
                if (late >= 0.003) { char t[60]; std::snprintf(t, 60, " [%d %d %.0f %.3f]", mode, block, bpm, late); list += t; }
            }
            check(grid, "Beat and Bar: the reply starts on the beat or the bar, at any tempo and block size%s", list.c_str());
            go(2, 60, 128, song);
            std::vector<double> lv; firstLast(a, z); for (int k = 0; k < 4; ++k) lv.push_back(dB(rms(oL, secs(a + 1.5 * k), secs(1.0))));
            check(std::fabs(lv[1] - lv[0] - dB(0.66)) < 1.5 && std::fabs(lv[2] - lv[1] - dB(0.66)) < 1.5, "Repeats 60 %%: it comes round again every 3 beats, %.1f dB quieter each time", lv[1] - lv[0]);
        }
        {   // a drone, and a phrase kept going for as long as the buffer has it
            Buf in(secs(10), 0.0f); tone(in, 0.5, 10, 220);
            K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 40); p.set(K::kAnswer, 1); p.reset(); g_births.clear(); run(p, in, in, oL, oR, 256);
            check(g_births.size() > 50, "a note that never stops is answered anyway (%zu grains)", g_births.size());
            Buf lg(secs(40), 0.0f); tone(lg, 0.5, 1.5, 220);
            K q; q.prepare(SR, 512); clean(q); q.set(K::kDensity, 40); q.set(K::kAnswer, 1); q.set(K::kRepeats, 100); q.reset(); g_births.clear(); run(q, lg, lg, oL, oR, 256);
            const double last = g_births.back().sample / SR; bool pure = true; for (double t = 3; t < last - 2; t += 1.1) pure &= rms(oL, secs(t), secs(1.1)) > 0.02;
            check(last > 15 && last < 24 && pure && maxCurve(oL, secs(3), secs(30)) < 0.03, "Repeats 100 %%: it keeps going for %.0f s, then fades before the phrase is recorded over", last);
        }
        {   // Trade
            Buf in(secs(8), 0.0f); tone(in, 0.5, 1.5, 220); tone(in, 4.0, 5.0, 330);
            double got[2]; int i = 0;
            for (float trade : {0.0f, 100.0f}) { K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 40); p.set(K::kAnswer, 1); p.set(K::kRepeats, 100); p.set(K::kTrade, trade); p.reset(); run(p, in, in, oL, oR, 128); got[i++] = dB(rms(oL, secs(4.1), secs(0.8)) / rms(oL, secs(2.8), secs(1.0))); }
            check(got[0] > -2 && got[1] < -40, "Trade: play again and the reply gives way (0 %%: %.1f dB, 100 %%: %.0f dB)", got[0], got[1]);
            check(maxCurve(oL, secs(3.9), secs(8)) < 1.5 * maxCurve(oL, secs(2.2), secs(3.8)) , "without a click");
        }
        {   // Shuffle and Scan inside an answer
            Buf in(secs(9), 0.0f); for (int k = 0; k < 8; ++k) tone(in, 1.0 + 0.25 * k, 1.23 + 0.25 * k, hzOf(57 + k));
            K p; p.prepare(SR, 512); clean(p); p.set(K::kSync, 1); p.set(K::kDivision, kDivisionEighth); p.set(K::kShuffle, 100); p.set(K::kAnswer, 3); p.set(K::kRepeats, 80); p.reset(); g_births.clear(); run(p, in, in, oL, oR, 128, song);
            bool ok = true; std::vector<int> used(9, 0); for (const Birth& b : g_births) { const double src = ((double)b.sample - b.lag) / SR; ok &= src > 0.98 && src < 3.02; const int k = (int)std::lround((src - 0.99) / 0.25 - 0.01); if (k >= 0 && k < 9) used[(size_t)k]++; }
            int kinds = 0; for (int k = 0; k < 8; ++k) kinds += used[(size_t)k] > 0;
            check(ok && kinds >= 7 && g_births.size() > 12, "Shuffle in an answer rearranges the phrase itself (%d of its 8 slices used)", kinds);
            K q; q.prepare(SR, 512); clean(q); q.set(K::kDensity, 40); q.set(K::kAnswer, 1); q.set(K::kRepeats, 0); q.set(K::kScan, 1); q.set(K::kScanSpeed, -100); q.reset(); g_births.clear(); run(q, in, in, oL, oR, 128);
            const Birth& f = g_births.front(); const Birth& l = g_births.back(); check((f.sample - f.lag) / SR > 2.7 && (l.sample - l.lag) / SR < 1.3, "Scan at -100 %% answers with the phrase backwards");
            Buf w(secs(6), 0.0f); tone(w, 0.5, 1.5, 220); K r; r.prepare(SR, 512); clean(r); r.set(K::kDensity, 40); r.set(K::kAnswer, 1); r.reset();
            run(r, w, w, oL, oR, 128, Song(), [&](long long s) { r.set(K::kFreeze, s > (long long)secs(2) && s < (long long)secs(3) ? 1.0f : 0.0f); r.set(K::kAnswer, s > (long long)secs(4) ? 0.0f : 1.0f); });
            check(maxCurve(oL, secs(1.6), secs(6)) < 0.03, "Freeze and Answer switched in the middle of a reply: no clicks (%.4f)", maxCurve(oL, secs(1.6), secs(6)));
        }

        // ---- the note finder
        {
            int right = 0, all = 0; std::string bad;
            for (double sr : {44100.0, 96000.0}) for (int m = 28; m <= 84; ++m) for (int wave = 0; wave < 3; ++wave)
            {
                NoteFinder f; f.prepare((float)sr); int note = -1, n = -1; int64_t age;
                for (int b = 0; b < (int)(0.4 * sr / 128); ++b) { for (int k = 0; k < 128; ++k) { const double x = std::fmod(hzOf(m) * (b * 128 + k) / sr, 1.0); f.push((float)(0.3 * (wave == 0 ? std::sin(TWO_PI * x) : wave == 1 ? 2 * x - 1 : x < 0.3 ? 1 : -0.43))); } if (f.work(24, n, age) && n >= 0) note = n; }
                ++all; if (note == m) ++right; else if (bad.size() < 80) bad += " " + std::to_string(m) + "/" + std::to_string(wave) + ">" + std::to_string(note);
            }
            check(right == all, "the note finder: %d of %d notes right, E1 to C6, sine, saw and pulse, 44.1 and 96 kHz%s", right, all, bad.c_str());
            NoteFinder f; f.prepare(44100); const Buf nz = noise(secs(10), 5, 0.3f); int heard = 0, looks = 0, n; int64_t age; for (size_t i = 0; i < nz.size(); ++i) { f.push(nz[i]); if (i % 128 == 0 && f.work(24, n, age)) { ++looks; heard += n >= 0; } }
            check(heard < looks / 50, "and it hears no note in noise (%d of %d looks)", heard, looks);
        }

        // ---- Key: chords that belong
        {
            auto degrees = [&](int note, int scale, int key, int chord, float pitch, int prog, const Song& sg) {
                Buf in(secs(4), 0.0f); tone(in, 0.0, 4.0, hzOf(note));
                K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 60); p.set(K::kPosition, 100); p.set(K::kKey, (float)key); p.set(K::kScale, (float)scale); p.set(K::kChord, (float)chord); p.set(K::kPitch, pitch); p.set(K::kProg, (float)prog); p.reset(); g_births.clear(); run(p, in, in, oL, oR, 128, sg);
                std::vector<int> st; for (const Birth& b : g_births) { if (b.sample < (long long)secs(0.8)) continue; const double x = 12 * std::log2((double)b.rate); st.push_back(std::fabs(x - std::lround(x)) < 0.01 ? (int)std::lround(x) : 99); } std::sort(st.begin(), st.end()); st.erase(std::unique(st.begin(), st.end()), st.end()); return st; };
            const std::vector<int> maj{0, 4, 7}, min{0, 3, 7}, dim{0, 3, 6};
            const int on[7] = {60, 62, 64, 65, 67, 69, 71}; const std::vector<int>* want[7] = {&maj, &min, &min, &maj, &maj, &min, &dim};
            bool ok = true; for (int k = 0; k < 7; ++k) for (int tr : {0, 5}) ok &= degrees(on[k] - 12 + tr, 1, tr, 5, 0, 0, Song()) == *want[k];
            check(ok, "Scale on: a triad in C or F major is major on 1, 4 and 5, minor on 2, 3 and 6, diminished on 7");
            bool third = true; for (int k = 0; k < 7; ++k) { const int w[7] = {4, 3, 3, 4, 4, 3, 3}; third &= degrees(on[k], 1, 0, 0, 4, 0, Song()) == std::vector<int>{w[k]}; third &= degrees(on[k], 1, 0, 0, 12, 0, Song()) == std::vector<int>{12} && degrees(on[k], 1, 0, 0, -12, 0, Song()) == std::vector<int>{-12}; }
            check(third, "Pitch +4 is the third the key has on each note; an octave is still an octave");
            check(degrees(60, 0, 0, 5, 0, 0, Song()) == min, "Scale off: the chord is what it says");
            Buf in(secs(17), 0.0f); tone(in, 0, 17, hzOf(57)); K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 40); p.set(K::kKey, 9); p.set(K::kScale, 2); p.set(K::kProg, 1); p.reset(); g_births.clear(); run(p, in, in, oL, oR, 128, song);
            const int w[4] = {0, -4, 5, -5}; bool prog = true; for (const Birth& b : g_births) if (b.sample > (long long)secs(0.8)) prog &= std::lround(12 * std::log2((double)b.rate)) == w[(int)(b.sample / SR / 2.0 + 0.002) % 4]; 
            check(prog, "Prog 1-6-4-5 in A minor moves an A to F, D and E, one a bar, on the bar line");
            const Buf d = noise(secs(4), 9, 0.2f); K q; q.prepare(SR, 512); clean(q); q.set(K::kDensity, 40); q.set(K::kScale, 1); q.set(K::kChord, 5); q.reset(); g_births.clear(); run(q, d, d, oL, oR, 128);
            bool one = true; for (const Birth& b : g_births) { const int x = (int)std::lround(12 * std::log2((double)b.rate)); one &= x == 0 || x == 4 || x == 7; } check(one, "a sound with no note (drums) takes the key's own chord");
        }

        // ---- Tuned Glow
        {
            auto look = [&](int scale, int hold, float ring, std::vector<double>& hz) { const Buf nz = noise(secs(8), 3, 0.2f); K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 30); p.set(K::kSize, 20); p.set(K::kGlow, 100); p.set(K::kGlowTone, 900); p.set(K::kGlowRing, ring); p.set(K::kGlowHold, (float)hold); p.set(K::kKey, 9); p.set(K::kScale, (float)scale); p.reset(); g_births.clear(); size_t seen = 0; hz.clear();
                run(p, nz, nz, oL, oR, 32, Song(), [&](long long) { if (g_births.size() == seen) return; seen = g_births.size(); const Grain* g = nullptr; for (const Grain& x : p.grains_) if (x.active && (!g || x.wph < g->wph)) g = &x; if (g) hz.push_back(std::atan(g->a2 / g->a1) * SR / M_PI); }); };
            std::vector<double> hz; look(8, 1, 60, hz); bool in = hz.size() > 150; const int pent[5] = {9, 0, 2, 4, 7};
            for (double h : hz) { const double m = 69 + 12 * std::log2(h / 440); const int c = ((int)std::lround(m) % 12 + 12) % 12; bool ok = std::fabs(m - std::lround(m)) < 0.02; bool any = false; for (int x : pent) any |= x == c; in &= ok && any; }
            check(in, "Glow with a Scale: all %zu colours are notes of A minor pentatonic, in tune", hz.size());
            look(8, 6, 60, hz); int runs = 1; for (size_t i = 1; i < hz.size(); ++i) runs += std::fabs(hz[i] / hz[i - 1] - 1) > 0.001; const double per = (double)hz.size() / runs;
            check(per > 5.5 && per < 9, "Glow Hold 6: grains share a colour in groups (%.1f on average, some groups repeat a note)", per);
            Buf dl, dr, pl, pr; drumLoop(dl, dr, secs(8), 120); chordPad(pl, pr, secs(8), {{146.83, 220.0, 277.18, 349.23}, {116.54, 174.61, 233.08, 293.66}}, 4.0);
            double worst = 0; for (int src = 0; src < 2; ++src) for (float ring : {0.0f, 50.0f, 100.0f}) { double v[2]; for (int k = 0; k < 2; ++k) { K p; p.prepare(SR, 512); p.set(K::kMix, 100); p.set(K::kDensity, 30); p.set(K::kGlow, k ? 100.0f : 0.0f); p.set(K::kGlowRing, ring); p.set(K::kScale, k ? 7.0f : 0.0f); p.reset(); run(p, src ? pl : dl, src ? pr : dr, oL, oR, 128); v[k] = dB(rms(oL, secs(1), secs(7))); } info("Glow Ring %.0f on %s: %+.1f dB", ring, src ? "pad" : "drums", v[1] - v[0]); worst = std::min(worst, v[1] - v[0]); }
            check(worst > -9, "Glow Ring keeps most of the level (%.1f dB at worst)", worst);
        }

        // ---- Glide
        {
            Buf in(secs(17), 0.0f); tone(in, 0, 17, 220);
            auto go = [&](int kind, int depth, int scale, bool playing, int freeze, int q) { K p; p.prepare(SR, 512); clean(p); p.set(K::kDensity, 50); p.set(K::kSize, 80); p.set(K::kGlide, (float)kind); p.set(K::kGlideDepth, (float)depth); p.set(K::kKey, 9); p.set(K::kScale, (float)scale); p.set(K::kQuality, (float)q); p.reset(); g_births.clear(); Song sg = song; sg.playing = playing;
                run(p, in, in, oL, oR, 128, sg, [&](long long s) { p.set(K::kFreeze, freeze && (s / (long long)secs(0.7)) & 1 ? 1.0f : 0.0f); }); };
            auto near = [&](double t) { double best = 9, st = 99; for (const Birth& b : g_births) { const double d = std::fabs((b.sample + 0.5 * b.len) / SR - t); if (d < best) { best = d; st = 12 * std::log2((double)b.rate); } } return st; };
            bool ok = true; for (bool pl : {true, false}) { go(2, 12, 0, pl, 0, 0); ok &= std::fabs(near(3.0) - 6) < 0.4 && std::fabs(near(1.98) - 12) < 0.2 && std::fabs(near(4.0)) < 0.2 && std::fabs(near(1.0) - 6) < 0.4; } go(1, 7, 0, true, 0, 0); ok &= std::fabs(near(1.98) + 7) < 0.2;
            check(ok, "Glide Up and Down: out to the depth over one bar and back over the next, playing or stopped");
            go(3, 12, 0, true, 0, 0); bool jump = false, varied = false; double prev = 0; std::vector<int> ends; for (const Birth& b : g_births) { const double st = 12 * std::log2((double)b.rate); jump |= std::fabs(st - prev) > 1.2; prev = st; } for (int k = 1; k <= 8; ++k) ends.push_back((int)std::lround(near(2.0 * k - 0.02))); for (size_t i = 1; i < ends.size(); ++i) varied |= ends[i] != ends[0]; bool moves = true; for (size_t i = 1; i < ends.size(); ++i) moves &= ends[i] != ends[i - 1];
            check(!jump && varied && moves, "Glide Mixed: a new interval every bar, no jumps between (%d %d %d %d %d)", ends[0], ends[1], ends[2], ends[3], ends[4]);
            go(3, 12, 2, true, 0, 0); bool keyed = true; const int amin[7] = {9, 11, 0, 2, 4, 5, 7}; for (int k = 1; k <= 8; ++k) { const double st = near(2.0 * k - 0.02); const int c = (((int)std::lround(st) + 9) % 12 + 12) % 12; bool any = false; for (int x : amin) any |= x == c; keyed &= any && std::fabs(st - std::lround(st)) < 0.15; }
            check(keyed, "with a Scale it always lands on a note of the key");
            const double calm = [&] { go(2, 24, 0, true, 0, 0); return maxCurve(oL, secs(0.5), secs(16)); }(), fr = [&] { go(2, 24, 0, true, 1, 0); return maxCurve(oL, secs(0.5), secs(16)); }(), cl = [&] { go(2, 24, 0, true, 1, 1); return maxCurve(oL, secs(0.5), secs(16)); }();
            check(fr < 1.4 * calm && cl < 1.4 * calm, "Freeze pressed all through a two-octave Glide: no clicks (%.4f, Clean %.4f, against %.4f)", fr, cl, calm);
        }

        // ---- everything at once
        {
            Buf dl, dr; drumLoop(dl, dr, secs(12), 120); double best = 1e9;
            K p; p.prepare(SR, 512); p.set(K::kSize, 500); p.set(K::kDensity, 200); p.set(K::kGlow, 100); p.set(K::kQuality, 1); p.set(K::kChord, 11); p.set(K::kOctaves, 2); p.set(K::kScale, 2); p.set(K::kProg, 1); p.set(K::kGlide, 3); p.set(K::kAnswer, 1); p.set(K::kGap, 40); p.set(K::kListen, 100); p.set(K::kRepeats, 100); p.set(K::kSmear, 100); p.set(K::kFeedback, 60); p.set(K::kTone, -40); p.set(K::kBloom, 1); p.set(K::kHits, 1);
            for (int k = 0; k < 3; ++k) { p.reset(); const auto t0 = std::chrono::steady_clock::now(); run(p, dl, dr, oL, oR, 128, song); best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); }
            K q; q.prepare(SR, 512); double b0 = 1e9, b1 = 1e9; for (int s : {0, 1}) { q.set(K::kScale, (float)s); for (int k = 0; k < 4; ++k) { q.reset(); const auto t0 = std::chrono::steady_clock::now(); run(q, dl, dr, oL, oR, 128, song); (s ? b1 : b0) = std::min(s ? b1 : b0, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); } }
            info("listening for the note costs %.3f %% of one desktop core (default sound %.3f %%)", 100 * (b1 - b0) / 12, 100 * b0 / 12);
            check(100 * best / 12 < 2.0, "everything on: %.2f %% of one desktop core", 100 * best / 12);
            uint32_t x = 1234; bool fin = true; double mx = 0;
            for (int round = 0; round < 12; ++round)
            {
                K r; r.prepare(SR, 512); r.setProgram(round * 3 % r.numPrograms()); r.reset(); Song sg = song; sg.playing = round % 3 != 0;
                run(r, dl, dr, oL, oR, 37 + round * 41, sg, [&](long long) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; if (x % 7 == 0) { int i = 1 + (int)((x >> 8) % (K::kTurn - 1)); if (x % 3 == 0) i = K::kAnswer + (int)((x >> 8) % (K::kTurn - K::kAnswer)); if (i != K::kSwarm) r.setNormalised(i, (float)((x >> 16) & 255) / 255.0f); } });
                for (size_t i = 0; i < oL.size(); ++i) { fin &= std::isfinite(oL[i]) && std::isfinite(oR[i]); mx = std::max(mx, (double)std::max(std::fabs(oL[i]), std::fabs(oR[i]))); }
            }
            check(fin && mx <= 1.0001, "every control thrown about at random: no NaN, never over full scale (%.3f)", mx);
        }
    }

    // =============================================================================================
    std::printf("\n== 9. Demo ==\n");
    {
        const double bpm = 96.0;
        Buf drL, drR, padL, padR, voL, voR;
        const size_t secN = (size_t)(12.0 * SR);
        drumLoop(drL, drR, secN, bpm);
        chordPad(padL, padR, secN, {{146.83, 220.0, 277.18, 349.23}, {116.54, 174.61, 233.08, 293.66}, {130.81, 196.0, 261.63, 329.63}}, 4.0);
        voice(voL, voR, secN);
        Buf stL, stR; stabs(stL, stR, secN);
        struct Section { const char* name; const char* program; int source; double freezeAt, releaseAt; double sourceStop; };
        // source: 0 drums, 1 pad, 2 voice, 3 chord stabs. freeze/release in seconds within the section (<0: none).
        const Section sections[] = {
            {"dry drums", nullptr, 0, -1, -1, 99}, {"Rhythmic Grains on drums (synced, 96 BPM)", "Rhythmic Grains", 0, -1, -1, 99},
            {"Glitch Plankton on drums", "Glitch Plankton", 0, -1, -1, 99}, {"Smear Wash on drums", "Smear Wash", 0, -1, -1, 99},
            {"dry pad", nullptr, 1, -1, -1, 99}, {"Soft Cloud on the pad", "Soft Cloud", 1, -1, -1, 99},
            {"Frozen Pad: Freeze at 3 s, pad stops at 4 s, release at 7 s (Linger 4 s)", "Frozen Pad", 1, 3.0, 7.0, 4.0},
            {"Shimmer Dust on the pad", "Shimmer Dust", 1, -1, -1, 99},
            {"dry voice", nullptr, 2, -1, -1, 99}, {"Reverse Swarm on the voice", "Reverse Swarm", 2, -1, -1, 99},
            {"Deep Sea on the voice", "Deep Sea", 2, -1, -1, 99},
            {"Soft Cloud on the voice: Catch held 4-8 s while the voice goes on (Linger 1.5 s)", "Soft Cloud", 2, 4.0, 8.0, 99},
            {"dry chord stabs", nullptr, 3, -1, -1, 99}, {"Shimmer Dust on the stabs (Tail 5 s)", "Shimmer Dust", 3, -1, -1, 99},
            {"Deep Sea on the stabs (Tail 6 s)", "Deep Sea", 3, -1, -1, 99},
        };
        Buf outL, outR;
        double t = 0;
        std::printf("INFO  demo sections (start time):\n");
        for (const Section& s : sections)
        {
            const Buf& sl = s.source == 0 ? drL : s.source == 1 ? padL : s.source == 2 ? voL : stL;
            const Buf& sr = s.source == 0 ? drR : s.source == 1 ? padR : s.source == 2 ? voR : stR;
            Buf inL = sl, inR = sr;
            for (size_t i = (size_t)(s.sourceStop * SR); i < secN; ++i) { inL[i] = 0; inR[i] = 0; }
            Buf oL, oR;
            if (s.program == nullptr) { oL = inL; oR = inR; }
            else
            {
                Plankton p; p.prepare(SR, 512); p.setProgram(programNamed(p, s.program)); p.reset();
                Song song; song.playing = (s.source == 0); song.bpm = bpm;
                const int param = (std::string(s.program) == "Soft Cloud" && s.freezeAt > 0) ? Plankton::kCatch : Plankton::kFreeze;
                run(p, inL, inR, oL, oR, 256, song, [&](long long smp) {
                    if (s.freezeAt > 0 && smp == (long long)(s.freezeAt * SR) / 256 * 256) p.set(param, 1);
                    if (s.releaseAt > 0 && smp == (long long)(s.releaseAt * SR) / 256 * 256) p.set(param, 0);
                });
            }
            // 30 ms fades at the joins
            const size_t f = (size_t)(0.03 * SR);
            for (size_t i = 0; i < f; ++i) { const float g = (float)i / f; oL[i] *= g; oR[i] *= g; oL[secN - 1 - i] *= g; oR[secN - 1 - i] *= g; }
            std::printf("INFO    %5.1f s  %s\n", t, s.name);
            outL.insert(outL.end(), oL.begin(), oL.end());
            outR.insert(outR.end(), oR.begin(), oR.end());
            t += 12.0;
        }
        double peak = 0; for (size_t i = 0; i < outL.size(); ++i) peak = std::max(peak, (double)std::max(std::fabs(outL[i]), std::fabs(outR[i])));
        writeWav(demoPath, outL, outR);
        info("wrote %s (%.0f s, peak %.1f dBFS)", demoPath, outL.size() / SR, 20 * std::log10(peak));
        check(peak <= 1.0 && peak > 0.1, "demo peak %.2f", peak);
    }

    std::printf("\nResult: %d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
