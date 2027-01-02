// Learn: what the track sounded like, in 16 bands, against what its kind usually sounds like.
// The targets are our own starting points, drawn by hand from how such tracks are commonly balanced: no recording was
// measured or copied. They are in dB against pink noise, so a flat line is pink, and only the shape matters.
#pragma once
#include <algorithm>
#include <cmath>

namespace snd {

constexpr int kHeard = 16;
constexpr float kNotHeard = -100.0f;
inline double heardHz(int i) { return 30.0 * std::pow(2.0, 0.6 * i); }      // 30 Hz .. 15.4 kHz

enum Target { kSmooth = 0, kMix, kDrums, kKick, kSnare, kBass, kVocal, kGuitar, kKeys, kSynth, kNumTargets };
//                                   30   45   69  104  158  240  364  552  836 1.3k 1.9k 2.9k 4.4k 6.7k  10k  15k
constexpr float kTargets[kNumTargets][kHeard] = {
    {0},                                                     // Smooth: a soft arch through what was heard
    /* Mix    */ { -8,   0,   2, 1.5, 0.5,   0,  -1,  -2,  -3,  -4,  -5,-6.5,  -8, -10, -13, -18},
    /* Drums  */ { -8,   1,   4,   2,  -1,  -3,  -5,  -6,  -6,  -6,  -6,-5.5,  -6,  -7,  -9, -13},
    /* Kick   */ { -6,   4,   7,   4,  -3,  -9, -13, -15, -16, -16, -15, -13, -15, -20, -27, -36},
    /* Snare  */ {-35, -30, -22, -10,   0,   3,   0,  -3,  -4,  -4,  -3,  -2,-2.5,  -4,  -7, -12},
    /* Bass   */ { -8,   2,   5,   4,   2,  -1,  -4,  -7,  -9, -11, -14, -18, -24, -31, -39, -48},
    /* Vocal  */ {-45, -38, -26, -10,  -2,   1,   1,   0,-1.5,  -3,  -4,-4.5,-6.5,  -9, -12, -18},
    /* Guitar */ {-45, -34, -18,  -6,   0,   1,   0,-0.5,  -1,-1.5,  -2,  -3,  -6, -11, -19, -30},
    /* Keys   */ {-35, -22, -10,  -3,   0,   1, 0.5,  -1,-2.5,  -4,  -6,-8.5, -12, -16, -22, -30},
    /* Synth  */ {-20, -10,  -4,  -1,   0,   0,  -1,  -2,  -3,-4.5,  -6,  -8, -10,-12.5, -16, -22},
};

// heard: dB per band. out: the change to make, in dB. Nothing was heard: nothing to change.
inline void correction(const float* heard, int target, float* out)
{
    for (int i = 0; i < kHeard; ++i) out[i] = 0.0f;
    float top = -1000.0f;
    for (int i = 0; i < kHeard; ++i) { if (heard[i] <= kNotHeard + 1.0f) return; top = std::max(top, heard[i]); }

    float e[kHeard], w[kHeard];
    for (int i = 0; i < kHeard; ++i) w[i] = std::pow(10.0f, std::max(-40.0f, heard[i] - top) / 30.0f);
    if (target == kSmooth)
    {
        // a + b x + c x^2 through the bands that hold something, by least squares. Done again with less say for the
        // bands that are far off it, so that a bump stands out from the arch and does not pull it up.
        float say[kHeard];
        for (int i = 0; i < kHeard; ++i) say[i] = w[i];
        for (int pass = 0; pass < 6; ++pass)
        {
            double m[3][4] = {};
            for (int i = 0; i < kHeard; ++i)
            {
                const double x = (i - 7.5) / 7.5, p[3] = {1, x, x * x};
                for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) m[r][c] += say[i] * p[r] * p[c]; m[r][3] += say[i] * p[r] * heard[i]; }
            }
            for (int r = 0; r < 3; ++r) m[r][r] += 1e-6;
            for (int c = 0; c < 3; ++c)
                for (int r = 0; r < 3; ++r)
                    if (r != c) { const double f = m[r][c] / m[c][c]; for (int k = c; k < 4; ++k) m[r][k] -= f * m[c][k]; }
            for (int i = 0; i < kHeard; ++i)
            {
                const double x = (i - 7.5) / 7.5;
                e[i] = (float)(m[0][3] / m[0][0] + m[1][3] / m[1][1] * x + m[2][3] / m[2][2] * x * x) - heard[i];
                say[i] = w[i] / (1.0f + e[i] * e[i] * 0.6f);
            }
        }
    }
    else
    {
        const float* t = kTargets[target];
        float tt = -1000.0f;
        for (int i = 0; i < kHeard; ++i) tt = std::max(tt, t[i]);
        for (int i = 0; i < kHeard; ++i) { e[i] = t[i] - heard[i]; w[i] = std::max(w[i], std::pow(10.0f, std::max(-40.0f, t[i] - tt) / 30.0f)); }
    }
    // Line the two up by the weighted median, so that one big bump does not drag everything else along.
    int o[kHeard];
    for (int i = 0; i < kHeard; ++i) o[i] = i;
    std::sort(o, o + kHeard, [&](int a, int b) { return e[a] < e[b]; });
    float total = 0, run = 0, mid = 0;
    for (float x : w) total += x;
    for (int k = 0; k < kHeard; ++k) { run += w[o[k]]; if (run >= 0.5f * total) { mid = e[o[k]]; break; } }

    float d[kHeard];
    for (int i = 0; i < kHeard; ++i)
    {
        float x = e[i] - mid;
        // Far too little there usually means there is nothing there: lifting it would only lift noise.
        if (x > 0.0f) x = std::min(x, 7.0f) * std::min(1.0f, std::max(0.0f, (26.0f - x) / 12.0f));
        if (target == kSmooth && heard[i] < top - 30.0f) x = 0.0f;
        d[i] = std::max(-10.0f, x);
    }
    for (int i = 0; i < kHeard; ++i)
        out[i] = 0.2f * d[std::max(0, i - 1)] + 0.6f * d[i] + 0.2f * d[std::min(kHeard - 1, i + 1)];
}

} // namespace snd
