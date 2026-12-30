// Whirlpool's 1.1 parts: the Tube drive, the cabinets and the tape-stop. Original Groundswell code, MIT licence.
// (The halfband oversampler is the one from Groundswell's Urchin and Breakwater.)
#pragma once

#include "dsp/biquad.h"
#include "dsp/math.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace wp {

// A Kaiser-windowed halfband filter for 2x oversampling.
constexpr int kHbK = 12;
constexpr int kHbLen = 2 * kHbK;
constexpr int kOversampleLatency = 2 * kHbK - 1;

struct HalfbandTaps
{
    float g[kHbK] = {};

    void design()
    {
        const int N = 4 * kHbK - 1;
        const int c = 2 * kHbK - 1;
        const double beta = 8.0;
        auto i0 = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; }
            return sum;
        };
        double tmp[kHbK], sum = 0.0;
        for (int j = 0; j < kHbK; ++j)
        {
            const int d = 2 * j + 1;
            const double x = 3.14159265358979 * d / 2.0;
            const double r = 2.0 * (double)(c + d) / (double)(N - 1) - 1.0;
            const double w = i0(beta * std::sqrt(std::fmax(0.0, 1.0 - r * r))) / i0(beta);
            tmp[j] = 0.5 * (std::sin(x) / x) * w;
            sum += tmp[j];
        }
        for (int j = 0; j < kHbK; ++j) g[j] = (float)(tmp[j] * 0.25 / sum);
    }
};

struct Upsampler2x
{
    float h[2 * kHbLen] = {};
    int p = 0;
    void reset() { for (float& v : h) v = 0.0f; p = 0; }
    void process(float x, const HalfbandTaps& t, float& o0, float& o1)
    {
        p = (p == 0) ? kHbLen - 1 : p - 1;
        h[p] = h[p + kHbLen] = x;
        const float* s = h + p;
        float acc = 0.0f;
        for (int j = 0; j < kHbK; ++j) acc += t.g[j] * (s[kHbK - 1 - j] + s[kHbK + j]);
        o0 = 2.0f * acc;
        o1 = s[kHbK - 1];
    }
};

struct Downsampler2x
{
    float e[2 * kHbLen] = {};
    float o[2 * kHbLen] = {};
    int p = 0;
    void reset() { for (float& v : e) v = 0.0f; for (float& v : o) v = 0.0f; p = 0; }
    float process(float p0, float p1, const HalfbandTaps& t)
    {
        p = (p == 0) ? kHbLen - 1 : p - 1;
        e[p] = e[p + kHbLen] = p0;
        o[p] = o[p + kHbLen] = p1;
        const float* s = e + p;
        float acc = 0.5f * o[p + kHbK];
        for (int j = 0; j < kHbK; ++j) acc += t.g[j] * (s[kHbK + j] + s[kHbK - 1 - j]);
        return acc;
    }
};

// ---------------------------------------------------------------------------------------------
// Tube: a smooth, lopsided soft clip that sags when it is played hard. Twice oversampled, and the curve is averaged
// over the line between two samples (first-order ADAA), so bright sounds don't turn to fizz.
// ---------------------------------------------------------------------------------------------
struct TubeStage
{
    Upsampler2x up; Downsampler2x down;
    double x1 = 0.0, F1 = 0.0;
    float hp = 0, env = 0, lp1 = 0, lp2 = 0, dc = 0;
    void reset() { up.reset(); down.reset(); x1 = F1 = 0.0; hp = env = lp1 = lp2 = dc = 0.0f; }

    static double f(double x) { return x >= 1.0 ? 1.0 : x <= -1.0 ? -1.0 : 1.5 * (x - x * x * x * (1.0 / 3.0)); }
    static double F(double x)
    {
        const double a = std::fabs(x);
        if (a >= 1.0) return a - 0.375;
        const double s = x * x;
        return 1.5 * (0.5 * s - s * s * (1.0 / 12.0));
    }
    float shape(double x)
    {
        const double Fx = F(x), d = x - x1;
        const double y = std::fabs(d) > 1.0e-4 ? (Fx - F1) / d : f(0.5 * (x + x1));
        x1 = x; F1 = Fx;
        return (float)y;
    }

    struct Coefs { float hp, lp, dc, atk, rel; };
    float process(float x, float pre, const Coefs& c, const HalfbandTaps& t)
    {
        hp += c.hp * (x - hp);
        const float v = (x - 0.5f * hp) * pre;
        const float a = std::min(std::fabs(v), 4.0f);
        env += (a > env ? c.atk : c.rel) * (a - env);
        const float drive = 0.667f / (1.0f + 0.35f * env);      // sag: digging in pulls it down and it swells back
        const double bias = 0.16 + 0.10 * (double)std::min(env, 2.0f);   // and leans it, for a warmer, rounder growl
        float u0, u1; up.process(v * drive, t, u0, u1);
        float y = down.process(shape((double)u0 + bias), shape((double)u1 + bias), t);
        dc += c.dc * (y - dc); y -= dc;
        lp1 += c.lp * (y - lp1); lp2 += c.lp * (lp1 - lp2);
        return lp2;
    }
    void flush() { for (float* s : {&hp, &env, &lp1, &lp2, &dc}) if (std::fabs(*s) < 1.0e-20f) *s = 0.0f; }
};

// ---------------------------------------------------------------------------------------------
// Cabinets: the box and the cone the rotors sit in. Open is the bare rotors of 1.0.
// ---------------------------------------------------------------------------------------------
enum { kCabOpen = 0, kCabWood, kCabSmall, kCabTorn, kNumCabs };

struct Cabinet
{
    mpc::dsp::Biquad low, box, body, top, rattle;
    float cone = 0, flap = 0;
    void reset() { low.reset(); box.reset(); body.reset(); top.reset(); rattle.reset(); cone = flap = 0.0f; }

    void set(int kind, float sr)
    {
        using C = mpc::dsp::BiquadCoeffs;
        const float hi = 0.42f * sr;
        if (kind == kCabWood)          // a big hardwood box: chesty, scooped, closed on top
        {
            low.setCoeffs(C::highpass(sr, 55.0f, 0.9f));
            box.setCoeffs(C::peak(sr, 170.0f, 1.1f, 5.5f));
            body.setCoeffs(C::peak(sr, 1500.0f, 0.8f, -4.0f));
            top.setCoeffs(C::lowpass(sr, std::min(5200.0f, hi), 0.9f));
        }
        else if (kind == kCabSmall)    // a little combo: no lows, a honk, not much top
        {
            low.setCoeffs(C::highpass(sr, 170.0f, 0.9f));
            box.setCoeffs(C::peak(sr, 420.0f, 1.4f, 3.0f));
            body.setCoeffs(C::peak(sr, 1300.0f, 0.9f, 7.0f));
            top.setCoeffs(C::lowpass(sr, std::min(4200.0f, hi), 0.8f));
        }
        else                           // Torn: a tired cone
        {
            low.setCoeffs(C::highpass(sr, 85.0f, 1.0f));
            box.setCoeffs(C::peak(sr, 260.0f, 1.6f, 4.0f));
            body.setCoeffs(C::peak(sr, 2100.0f, 1.6f, 5.0f));
            top.setCoeffs(C::lowpass(sr, std::min(4600.0f, hi), 1.1f));
            rattle.setCoeffs(C::bandpass(sr, std::min(1900.0f, hi), 1.2f));
        }
    }

    float process(int kind, float x, float noise, float coneC, float flapC)
    {
        if (kind == kCabTorn)
        {
            // The cone's travel is the low end of the sound. Past its limit (nearer on one side) it bottoms out and the
            // torn edge slaps: that is the rattle, and it only comes with playing loud enough.
            cone += coneC * (x - cone);
            const float over = std::max(0.0f, cone - 0.05f) + std::max(0.0f, -cone - 0.11f);
            flap += flapC * (over - flap);
            x -= 0.6f * (cone > 0.0f ? over : -over);
            x += 1.6f * rattle.process(flap * noise + 0.8f * (over - flap));
        }
        return top.process(body.process(box.process(low.process(x))));
    }
    void flush() { if (std::fabs(cone) < 1.0e-20f) cone = 0.0f; if (std::fabs(flap) < 1.0e-20f) flap = 0.0f; }
};

// ---------------------------------------------------------------------------------------------
// Tape-stop: the whole output slows to a stop, and winds back up to land exactly in time.
// ---------------------------------------------------------------------------------------------
struct TapeStop
{
    std::vector<float> buf[2];
    int mask = 0, w = 0;
    int filled = 0;                // samples recorded since it was armed
    float rate = 1.0f;             // how fast the tape runs
    double lag = 2.0;              // how far behind the song it is, samples
    double lagB = 2.0;             // the head it is changing over from
    float cross = 1.0f;            // 0..1: from the old head to this one
    float wet = 0.0f;              // 0 = the live sound, 1 = the tape
    bool on = false;               // braking

    void prepare(float sr)
    {
        int n = 1024; while ((float)n < 4.3f * sr) n <<= 1;
        for (auto& b : buf) b.assign((size_t)n, 0.0f);
        mask = n - 1;
    }
    void reset(bool stopped)
    {
        for (auto& b : buf) std::fill(b.begin(), b.end(), 0.0f);
        w = 0; filled = 0; lag = lagB = 2.0; cross = 1.0f; on = stopped;
        rate = stopped ? 0.0f : 1.0f; wet = stopped ? 1.0f : 0.0f;
    }
    bool idle() const { return wet <= 0.0f && !on; }

    float read(int c, double d) const
    {
        if (d + 4.0 > (double)filled) return 0.0f;               // before it was switched on: nothing there
        const double p = (double)w - 1.0 - d;
        const long long i = (long long)std::floor(p);
        const float f = (float)(p - (double)i);
        const float* b = buf[c].data();
        const float xm = b[(size_t)((i - 1) & mask)], x0 = b[(size_t)(i & mask)], x1 = b[(size_t)((i + 1) & mask)], x2 = b[(size_t)((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    // step: how much the rate changes in a sample. Everything else follows from it.
    void process(float& l, float& r, bool brake, float step, float fade)
    {
        buf[0][(size_t)w] = l; buf[1][(size_t)w] = r; w = (w + 1) & mask;
        filled = std::min(filled + 1, mask);
        if (!brake && idle()) return;
        if (brake != on && cross >= 1.0f)
        {
            on = brake;
            if (brake) { if (wet <= 0.0f) { lag = 2.0; rate = 1.0f; } }
            else
            {
                // Wind up from exactly as far back as the wind-up will lose, so it lands on the live sound.
                const double left = 1.0 - (double)rate;
                lagB = lag; lag = 2.0 + 0.5 * left * left / (double)step; cross = 0.0f;
            }
        }
        if (on) { rate = std::max(0.0f, rate - step); wet = std::min(1.0f, wet + fade); }
        else
        {
            rate = std::min(1.0f, rate + step);
            if (rate >= 1.0f && cross >= 1.0f) wet = std::max(0.0f, wet - fade);
        }
        lag = std::min(std::max(2.0, lag + 1.0 - (double)rate), (double)mask - 8.0);
        const float g = std::min(1.0f, 5.0f * rate);
        const float gain = g * g * (3.0f - 2.0f * g);
        float a = read(0, lag), b = read(1, lag);
        if (cross < 1.0f)
        {
            lagB = std::min(lagB + 1.0 - (double)rate, (double)mask - 8.0);
            a = cross * a + (1.0f - cross) * read(0, lagB); b = cross * b + (1.0f - cross) * read(1, lagB);
            cross = std::min(1.0f, cross + 0.4f * fade);
        }
        l += wet * (gain * a - l); r += wet * (gain * b - r);
    }
};

} // namespace wp
