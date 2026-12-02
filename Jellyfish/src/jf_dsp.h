// jf_dsp.h - Jellyfish building blocks: sine table, delay line with Hermite reads, one-pole filters,
// first-order allpass, Hilbert pair, smooth random "tentacles", and the per-tick ramp.
// By Groundswell. MIT licence. Everything here is allocation free except Line::prepare().

#ifndef JF_DSP_H
#define JF_DSP_H

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>

namespace jf {

constexpr int   kTick   = 16;              // control-rate tick in samples
constexpr int   kSinN   = 2048;
constexpr float kPi     = 3.14159265358979f;
constexpr float kTwoPi  = 6.28318530717959f;

template <typename T> inline T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double frac(double x) { return x - std::floor(x); }
inline float fracf(float x) { return x - std::floor(x); }

// ---------------------------------------------------------------------------------------------------------
// Sine table: phase in cycles (any value), output -1..1. Linear interpolation, 2048 points (error < 1e-6).
// ---------------------------------------------------------------------------------------------------------
struct SinTable
{
    float t[kSinN + 1];
    SinTable() { for (int i = 0; i <= kSinN; ++i) t[i] = (float)std::sin(6.283185307179586 * i / kSinN); }
};
inline const SinTable& sinTable() { static SinTable s; return s; }

inline float sinCyc(float ph)
{
    const float* t = sinTable().t;
    float x = (ph - std::floor(ph)) * (float)kSinN;
    int i = (int)x;
    if (i >= kSinN) i = kSinN - 1;
    if (i < 0) i = 0;
    const float f = x - (float)i;
    return t[i] + f * (t[i + 1] - t[i]);
}
inline float cosCyc(float ph) { return sinCyc(ph + 0.25f); }

// LFO shapes used by the engines, phase in cycles, output -1..1.
enum Shape { kSine = 0, kTri, kRoundTri, kSoftSquare, kRampUp, kRampDown };
inline float shapeAt(int shape, float ph)
{
    ph = fracf(ph);
    switch (shape)
    {
        case kTri:        return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
        case kRoundTri:   { const float tr = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
                            return 0.65f * tr + 0.35f * sinCyc(ph - 0.25f); }   // triangle with rounded corners
        case kSoftSquare: return clampv(2.5f * sinCyc(ph), -1.0f, 1.0f);
        case kRampUp:     { // rises over 90 % of the cycle, falls over 10 % (never an instant jump)
                            return ph < 0.9f ? -1.0f + 2.0f * ph / 0.9f : 1.0f - 2.0f * (ph - 0.9f) / 0.1f; }
        case kRampDown:   return ph < 0.1f ? -1.0f + 2.0f * ph / 0.1f : 1.0f - 2.0f * (ph - 0.1f) / 0.9f;
        case kSine:
        default:          return sinCyc(ph);
    }
}

// ---------------------------------------------------------------------------------------------------------
// A per-sample linear ramp towards a value set once per tick.
// ---------------------------------------------------------------------------------------------------------
struct Ramp
{
    float v = 0.0f, inc = 0.0f;
    void to(float target, float invN) { inc = (target - v) * invN; }
    void snap(float x) { v = x; inc = 0.0f; }
    float next() { const float o = v; v += inc; return o; }
};

// ---------------------------------------------------------------------------------------------------------
// Power-of-two delay line. write() then read: d = 0 is the sample just written, d = 1 the one before.
// Hermite (Catmull-Rom) cubic interpolation for modulated reads (keep d >= 2, because the 4-point kernel
// reaches two samples newer than floor(d)); linear for the Haas line (d >= 0).
// ---------------------------------------------------------------------------------------------------------
struct Line
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    void prepare(int minLen)
    {
        int n = 64; while (n < minLen) n <<= 1;
        buf.assign((size_t)n, 0.0f); mask = n - 1; w = 0;
    }
    int size() const { return mask + 1; }
    void clear() { if (!buf.empty()) std::memset(buf.data(), 0, sizeof(float) * buf.size()); w = 0; }
    void write(float x) { buf[(size_t)w] = x; w = (w + 1) & mask; }
    // d = 0 is the sample just written.
    float readLin(float d) const
    {
        const float p = (float)(w - 1) - d;
        const float fl = std::floor(p);
        const int i = (int)fl;
        const float f = p - fl;
        const float a = buf[(size_t)(i & mask)], b = buf[(size_t)((i + 1) & mask)];
        return a + f * (b - a);
    }
    // d >= 2 keeps the 4-point kernel inside written history.
    float readHerm(float d) const
    {
        const float p = (float)(w - 1) - d;
        const float fl = std::floor(p);
        const int i = (int)fl;
        const float f = p - fl;
        const float xm1 = buf[(size_t)((i - 1) & mask)];
        const float x0  = buf[(size_t)(i & mask)];
        const float x1  = buf[(size_t)((i + 1) & mask)];
        const float x2  = buf[(size_t)((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
};

// ---------------------------------------------------------------------------------------------------------
// One-pole filters. Coefficients from a cutoff are computed per block (one exp), never per sample.
// ---------------------------------------------------------------------------------------------------------
inline float onePoleCoef(float hz, float sr)
{
    hz = clampv(hz, 5.0f, 0.45f * sr);
    return 1.0f - std::exp(-kTwoPi * hz / sr);
}
struct OnePole
{
    float s = 0.0f;
    float lp(float x, float c) { s += c * (x - s); return s; }
    float hp(float x, float c) { s += c * (x - s); return x - s; }
    void reset() { s = 0.0f; }
};

// The slot Tone control: negative darkens (low-pass 18 kHz -> 700 Hz), positive thins (high-pass 20 Hz
// -> 1.5 kHz). tone in -1..1.
struct ToneFilter
{
    float c = 1.0f; int mode = 0;   // 0 = off, 1 = LP, 2 = HP
    OnePole f[2];
    void set(float tone, float sr)
    {
        if (tone < -0.01f)      { mode = 1; c = onePoleCoef(18000.0f * std::pow(0.039f, -tone), sr); }
        else if (tone > 0.01f)  { mode = 2; c = onePoleCoef(20.0f * std::pow(75.0f, tone), sr); }
        else                    { mode = 0; }
    }
    float process(int ch, float x)
    {
        if (mode == 1) return f[ch].lp(x, c);
        if (mode == 2) return f[ch].hp(x, c);
        return x;
    }
    void reset() { f[0].reset(); f[1].reset(); }
};

// First-order allpass, coefficient a in (-1, 1): H(z) = (a + z^-1) / (1 + a z^-1).
struct AP1
{
    float s = 0.0f;
    float process(float x, float a) { const float y = a * x + s; s = x - a * y; return y; }
    void reset() { s = 0.0f; }
};
// Coefficient that puts the allpass's 90-degree point at hz.
inline float ap1Coef(float hz, float sr)
{
    const float t = std::tan(kPi * clampv(hz, 10.0f, 0.45f * sr) / sr);
    return (t - 1.0f) / (t + 1.0f);
}

// ---------------------------------------------------------------------------------------------------------
// Hilbert pair: two cascades of four second-order allpass sections in z^-2 (coefficients from Olli
// Niemitalo's public-domain design). Their outputs stay 90 degrees apart within about 0.7 degrees from
// roughly 15 Hz to 0.47 * fs. re() = path A delayed one sample, im() = path B.
// ---------------------------------------------------------------------------------------------------------
struct Hilbert
{
    static constexpr float kA[4] = {0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f};
    static constexpr float kB[4] = {0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f};
    float ax1[4] = {}, ax2[4] = {}, ay1[4] = {}, ay2[4] = {};
    float bx1[4] = {}, bx2[4] = {}, by1[4] = {}, by2[4] = {};
    float aDelay = 0.0f;
    void reset() { *this = Hilbert(); }
    // Returns the analytic pair (re, im) for input x.
    void process(float x, float& re, float& im)
    {
        float a = x, b = x;
        for (int k = 0; k < 4; ++k)
        {
            const float c = kA[k] * kA[k];
            const float y = c * (a + ay2[k]) - ax2[k];
            ax2[k] = ax1[k]; ax1[k] = a; ay2[k] = ay1[k]; ay1[k] = y; a = y;
        }
        for (int k = 0; k < 4; ++k)
        {
            const float c = kB[k] * kB[k];
            const float y = c * (b + by2[k]) - bx2[k];
            bx2[k] = bx1[k]; bx1[k] = b; by2[k] = by1[k]; by1[k] = y; b = y;
        }
        re = aDelay; aDelay = a;
        im = b;
    }
};

// ---------------------------------------------------------------------------------------------------------
// Tentacle: a smooth random value in -1..1. Each segment glides (raised cosine) to a new random target over
// a random time of 1.2..5 s, so the motion never repeats and never jumps. Advanced once per tick.
// ---------------------------------------------------------------------------------------------------------
struct Rng
{
    uint32_t s = 0x9E3779B9u;
    void seed(uint32_t x) { s = x ? x : 0x9E3779B9u; }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float bi() { return uni() * 2.0f - 1.0f; }
};
struct Tentacle
{
    float from = 0.0f, to = 0.0f, ph = 1.0f, inc = 0.0f;
    float value = 0.0f;
    Rng rng;
    void seed(uint32_t s) { rng.seed(s); from = to = value = 0.0f; ph = 1.0f; }
    void reset() { from = to = value = 0.0f; ph = 1.0f; }
    float tick(float tickSeconds)
    {
        ph += inc;
        if (ph >= 1.0f)
        {
            from = to; to = rng.bi(); ph = 0.0f;
            inc = tickSeconds / (1.2f + 3.8f * rng.uni());
        }
        const float w = 0.5f - 0.5f * cosCyc(0.5f * ph);   // raised cosine 0..1
        value = from + (to - from) * w;
        return value;
    }
};

// Cheap saturation for feedback paths (|y| < 1 for any x; ~linear below 0.3).
inline float satf(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

} // namespace jf

#endif // JF_DSP_H
