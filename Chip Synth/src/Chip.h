// Chip.h - the sound-making parts of Chip Synth: three linked oscillators, the filter, and the step tables.
//
// SPDX-License-Identifier: MIT
//
// Written from published descriptions of how the C64's sound chip behaves, not from any emulator's code. It aims at the
// character, not at a cycle-exact copy. Everything runs at twice the output rate; HalfBand brings it back down.

#ifndef CHIP_SYNTH_CHIP_H
#define CHIP_SYNTH_CHIP_H

#include <cmath>
#include <cstdint>

#include "dsp/math.h"

namespace chipsound {

using mpc::dsp::clamp;

// ---------------------------------------------------------------------------------------------
// Waves
// ---------------------------------------------------------------------------------------------
// Positions in the Wave choice lists: permanent.
enum Wave { kOff = 0, kTri, kSaw, kPulse, kNoise, kTriSaw, kTriPulse, kSawPulse, kAllThree, kNumWaves };

// Two waves switched on at once fight over the same wires inside the chip: a bit survives only where both have it, and is
// then dragged down by its neighbours that are 0. That leaves spiky, hollow waves. One table per mixture and chip.
struct CombinedWaves
{
    static constexpr int kSize = 4096;
    float table[2][4][kSize + 1];               // [chip][mixture][phase], one RMS level, not centred
    float sumAbove[2][4][kSize + 1];            // the sum from a phase to the end, for the mean behind a pulse gate

    CombinedWaves()
    {
        for (int chip = 0; chip < 2; ++chip)
            for (int mix = 0; mix < 4; ++mix) build(chip, mix);
    }

private:
    void build(int chip, int mix)
    {
        const float pull = chip == 0 ? 0.66f : 0.52f;                       // how far a low neighbour reaches
        const float need = chip == 0 ? 0.56f : 0.46f;                       // how many high neighbours a bit needs
        float weight[12];
        for (int d = 0; d < 12; ++d) weight[d] = std::pow(pull, (float)d);
        float* t = table[chip][mix];
        double sum = 0.0, squares = 0.0;
        for (int x = 0; x < kSize; ++x)
        {
            const int saw = x, tri = ((x & 0x800 ? 0xFFF - x : x) << 1) & 0xFFF;
            const int bits = mix == 1 ? tri : mix == 2 ? saw : (saw & tri);  // T+S, T+P, S+P, T+S+P
            float v = 0.0f;
            for (int i = 0; i < 12; ++i)
            {
                if (!(bits >> i & 1)) continue;
                float high = 0.0f, all = 0.0f;
                for (int j = 0; j < 12; ++j)
                {
                    const float w = weight[i > j ? i - j : j - i];
                    all += w; if (bits >> j & 1) high += w;
                }
                const float extra = mix == 3 ? 0.06f : 0.0f;
                const float pass = clamp((high / all - need - extra) * 6.0f + 0.5f, 0.0f, 1.0f);
                v += pass * (float)(1 << i) / 4096.0f;
            }
            t[x] = v; sum += v; squares += (double)v * v;
        }
        t[kSize] = t[0];
        const double mean = sum / kSize, rms = std::sqrt(squares / kSize - mean * mean);
        const float gain = std::fmin(4.0f, (float)(0.5 / (rms > 1.0e-6 ? rms : 1.0e-6)));
        for (int x = 0; x <= kSize; ++x) t[x] *= gain;
        float* s = sumAbove[chip][mix];
        s[kSize] = 0.0f;
        for (int x = kSize - 1; x >= 0; --x) s[x] = s[x + 1] + t[x];
    }
};

// One oscillator. Jumps in its wave are smoothed with a two-point BLEP whose height is measured, so the same code covers
// the plain waves, the combined ones, hard sync and ring modulation.
struct Osc
{
    float phase = 0.0f, inc = 0.001f, width = 0.5f;
    int   wave = kOff;
    const float* table = nullptr;
    float centre = 0.0f;                        // what to take off so the wave has no DC
    float held = 0.0f, sign = 1.0f;
    float before = 0.0f, after = 0.0f;          // corrections to the held and the new sample
    uint32_t shift = 0x7FFFF8u;                 // the 23-bit noise register
    float noise = 0.0f;

    void setWave(int w, float pulseWidth, int chip, const CombinedWaves& c)
    {
        wave = w; width = pulseWidth;
        table = nullptr; centre = 0.0f;
        if (w == kPulse) centre = 1.0f - 2.0f * width;
        else if (w >= kTriSaw)
        {
            table = c.table[chip][w - kTriSaw];
            const int from = w == kTriSaw ? 0 : (int)(width * (float)CombinedWaves::kSize);
            centre = c.sumAbove[chip][w - kTriSaw][from] * (1.0f / (float)CombinedWaves::kSize);
        }
    }
    bool gated() const { return wave == kPulse || wave >= kTriPulse; }

    inline float at(float p) const
    {
        switch (wave)
        {
            case kTri:   return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
            case kSaw:   return 2.0f * p - 1.0f;
            case kPulse: return (p >= width ? 1.0f : -1.0f) - centre;
            case kNoise: return noise;
            case kOff:   return 0.0f;
            case kTriSaw: return table[(int)(p * 4096.0f)] - centre;
            default:     return (p >= width ? table[(int)(p * 4096.0f)] : 0.0f) - centre;
        }
    }
    // A jump of `height` that happened `d` samples ago.
    inline void jump(float height, float d)
    {
        before += 0.5f * height * d * d;
        after  += 0.5f * height * (2.0f * d - d * d - 1.0f);
    }
    // Move on by `part` of a sample, ending `later` samples before the sample point.
    inline void run(float part, float later)
    {
        const float from = phase;
        float to = from + inc * part;
        const bool gate = gated();
        if (gate && from < width && to >= width) edge(width, later + (to - width) / inc);
        if (wave == kNoise) clockNoise((int)(to * 16.0f + 0.5f) - (int)(from * 16.0f + 0.5f));
        if (to >= 1.0f)
        {
            to -= 1.0f;
            if (wave != kTri && wave != kNoise) jump(sign * (at(0.0f) - at(0.99999f)), clamp(later + to / inc, 0.0f, 1.0f));
            if (gate && to >= width) edge(width, later + (to - width) / inc);
        }
        phase = to;
    }
    void restart(float d) { jump(sign * (at(0.0f) - at(phase)), d); phase = 0.0f; }

private:
    inline void edge(float p, float d)
    {
        const float height = wave == kPulse ? 2.0f : table[(int)(p * 4096.0f)];
        jump(sign * height, clamp(d, 0.0f, 1.0f));
    }
    // The register moves 16 times per cycle, so noise has a pitch. Eight of its bits make the output.
    void clockNoise(int times)
    {
        if (times <= 0) return;
        for (int i = times > 6 ? 6 : times; i > 0; --i)
            shift = ((shift << 1) | ((shift >> 22 ^ shift >> 17) & 1u)) & 0x7FFFFFu;
        const uint32_t v = (shift >> 20 & 1u) << 7 | (shift >> 18 & 1u) << 6 | (shift >> 14 & 1u) << 5 | (shift >> 11 & 1u) << 4
                         | (shift >> 9 & 1u) << 3 | (shift >> 5 & 1u) << 2 | (shift >> 2 & 1u) << 1 | (shift & 1u);
        noise = ((float)v - 127.5f) * (1.0f / 127.5f);
    }
};

// Three oscillators in a ring: 1 listens to 3, 2 listens to 1, 3 listens to 2, as on the chip.
struct OscTrio
{
    Osc osc[3];
    bool sync[3] = {}, ring[3] = {};

    void scatter(uint32_t seed)
    {
        for (int i = 0; i < 3; ++i)
        {
            osc[i].phase = (float)((seed * (2654435761u + 97u * (uint32_t)i)) >> 8 & 0xFFFFu) / 65536.0f;
            osc[i].shift = (0x7FFFF8u ^ (seed * 7919u + (uint32_t)i * 104729u)) & 0x7FFFFFu;
            if (osc[i].shift == 0) osc[i].shift = 1;
            osc[i].held = 0.0f; osc[i].sign = 1.0f;
        }
    }
    inline void step(float* out)
    {
        float ago[3]; bool wrapped[3];
        for (int i = 0; i < 3; ++i)
        {
            const float next = osc[i].phase + osc[i].inc;
            wrapped[i] = next >= 1.0f;
            ago[i] = wrapped[i] ? std::fmin((next - 1.0f) / osc[i].inc, 1.0f) : 0.0f;
        }
        for (int i = 0; i < 3; ++i)
        {
            Osc& o = osc[i];
            const int from = i == 0 ? 2 : i - 1;
            o.before = o.after = 0.0f;
            if (sync[i] && wrapped[from])
            {
                o.run(1.0f - ago[from], ago[from]);
                o.restart(ago[from]);
                o.run(ago[from], 0.0f);
            }
            else o.run(1.0f, 0.0f);
        }
        for (int i = 0; i < 3; ++i)
        {
            Osc& o = osc[i];
            if (o.wave == kOff && o.held == 0.0f) { out[i] = 0.0f; continue; }
            float want = 1.0f;
            if (ring[i])
            {
                const Osc& m = osc[i == 0 ? 2 : i - 1];
                want = m.phase < 0.5f ? 1.0f : -1.0f;
                if (want != o.sign)
                    o.jump((want - o.sign) * o.at(o.phase), std::fmin((m.phase < 0.5f ? m.phase : m.phase - 0.5f) / m.inc, 1.0f));
            }
            o.sign = want;
            out[i] = o.held + o.before;
            o.held = o.sign * o.at(o.phase) + o.after;
        }
    }
};

// ---------------------------------------------------------------------------------------------
// Filter
// ---------------------------------------------------------------------------------------------
enum FilterMode { kLow = 0, kBand, kHigh, kNotch };
enum Chip { kOld = 0, kNew };

// A two-integrator filter, like the chip's. New is clean. Old saturates on the way in and lets the signal push its own
// cutoff around, which is where the early chips' growl comes from; it also rings less and never closes completely.
struct Filter
{
    float s1 = 0.0f, s2 = 0.0f;
    void reset() { s1 = s2 = 0.0f; }
    bool quiet() const { return std::fabs(s1) + std::fabs(s2) < 1.0e-4f; }

    static float cutoffHz(float hz, int chip) { return chip == kOld ? 90.0f + 0.7f * hz : hz; }
    static float damping(float reso, int chip) { return chip == kOld ? 1.5f - 1.22f * reso : 1.41f - 1.30f * reso; }

    inline float process(float x, float g, float k, int mode, int chip)
    {
        if (chip == kOld)
        {
            x = mpc::dsp::fastTanh(1.25f * x + 0.16f) - 0.15865f;
            g *= 1.0f + 0.55f * clamp(s2, -0.9f, 0.9f);
        }
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1;
        const float v3 = x - s2;
        const float v1 = a1 * s1 + a2 * v3;
        const float v2 = s2 + g * v1;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        s1 = limit(s1, chip == kOld ? 1.4f : 3.0f);
        s2 = limit(s2, 4.0f);
        switch (mode)
        {
            case kBand:  return 1.4f * v1;
            case kHigh:  return x - k * v1 - v2;
            case kNotch: return x - k * v1;
            default:     return v2;
        }
    }

private:
    static inline float limit(float v, float at)            // straight up to half way, then bends over
    {
        const float half = 0.5f * at, a = std::fabs(v);
        if (a <= half) return v;
        const float over = (a - half) / half, y = half + half * over / (1.0f + over);
        return v < 0.0f ? -y : y;
    }
};

// Two samples in, one out.
struct HalfBand
{
    static constexpr int kSide = 8;                         // taps on each side that are not zero
    static constexpr int kLen = 4 * kSide - 1;              // 31
    float tap[kSide] = {}, line[2 * kLen] = {};
    int at = 0;

    HalfBand()
    {
        float sum = 0.0f;
        for (int i = 0; i < kSide; ++i)
        {
            const float n = (float)(2 * i + 1), x = n / (float)(2 * kSide);
            const float window = 0.42f + 0.5f * std::cos(mpc::dsp::kPi * x) + 0.08f * std::cos(2.0f * mpc::dsp::kPi * x);
            tap[i] = std::sin(mpc::dsp::kHalfPi * n) / (mpc::dsp::kPi * n) * window;
            sum += 2.0f * tap[i];
        }
        for (float& t : tap) t *= 0.5f / sum;               // unity at 0 Hz
    }
    void reset() { for (float& v : line) v = 0.0f; at = 0; }
    inline float process(float a, float b)
    {
        push(a); push(b);
        const float* x = line + at;                         // oldest first
        const int mid = kLen / 2;
        float y = 0.5f * x[mid];
        for (int i = 0; i < kSide; ++i) y += tap[i] * (x[mid - 1 - 2 * i] + x[mid + 1 + 2 * i]);
        return y;
    }

private:
    inline void push(float v) { line[at] = line[at + kLen] = v; if (++at == kLen) at = 0; }
};

// ---------------------------------------------------------------------------------------------
// Step tables: the C64 composers' trick of changing an oscillator's wave and pitch every video frame
// ---------------------------------------------------------------------------------------------
enum { kOwnWave = 0, kRest = kNumWaves };                   // in a step: 0 keeps the oscillator's wave, kRest is silence
struct Step { int wave, note, frames; };                    // note: semitones from the key
struct Table { const char* name; int count, loop; Step step[8]; };      // loop: the step to go back to, -1 = stay on the last

// Positions in the Table choice list: permanent. 0 is Off and 1 is the player's own; these follow.
static const Table kTables[] = {
    {"Octave",     2,  0, {{0, 0, 1}, {0, 12, 1}}},
    {"Fifth",      3,  0, {{0, 0, 1}, {0, 7, 1}, {0, 12, 1}}},
    {"Major",      3,  0, {{0, 0, 1}, {0, 4, 1}, {0, 7, 1}}},
    {"Minor",      3,  0, {{0, 0, 1}, {0, 3, 1}, {0, 7, 1}}},
    {"Sus4",       3,  0, {{0, 0, 1}, {0, 5, 1}, {0, 7, 1}}},
    {"Dim",        3,  0, {{0, 0, 1}, {0, 3, 1}, {0, 6, 1}}},
    {"Major 7",    4,  0, {{0, 0, 1}, {0, 4, 1}, {0, 7, 1}, {0, 11, 1}}},
    {"Minor 7",    4,  0, {{0, 0, 1}, {0, 3, 1}, {0, 7, 1}, {0, 10, 1}}},
    {"Major Oct",  4,  0, {{0, 0, 1}, {0, 4, 1}, {0, 7, 1}, {0, 12, 1}}},
    {"Minor Oct",  4,  0, {{0, 0, 1}, {0, 3, 1}, {0, 7, 1}, {0, 12, 1}}},
    {"Noise Tick", 2, -1, {{kNoise, 40, 1}, {0, 0, 1}}},
    {"Kick Bass",  5, -1, {{kNoise, 36, 1}, {kPulse, 19, 1}, {kPulse, 10, 1}, {kTri, 4, 1}, {0, 0, 1}}},
    {"Kick",       8, -1, {{kNoise, 40, 1}, {kPulse, 26, 1}, {kTri, 16, 1}, {kTri, 9, 1}, {kTri, 4, 1}, {kTri, 0, 2}, {kTri, -4, 2}, {kTri, -8, 1}}},
    {"Snare",      6,  4, {{kNoise, 44, 1}, {kPulse, 16, 1}, {kPulse, 11, 1}, {kNoise, 38, 1}, {kNoise, 41, 1}, {kNoise, 36, 1}}},
    {"Tom",        8, -1, {{kNoise, 38, 1}, {kTri, 14, 1}, {kTri, 11, 1}, {kTri, 8, 2}, {kTri, 5, 2}, {kTri, 2, 3}, {kTri, 0, 4}, {kTri, -2, 1}}},
    {"Hat",        2, -1, {{kNoise, 60, 1}, {kNoise, 55, 1}}},
    {"Zap Down",   8, -1, {{0, 36, 1}, {0, 29, 1}, {0, 23, 1}, {0, 17, 1}, {0, 12, 1}, {0, 7, 1}, {0, 3, 1}, {0, 0, 1}}},
    {"Zap Up",     8, -1, {{0, -24, 1}, {0, -19, 1}, {0, -14, 1}, {0, -10, 1}, {0, -6, 1}, {0, -3, 1}, {0, -1, 1}, {0, 0, 1}}},
    {"Wave Flip",  2,  0, {{kPulse, 0, 1}, {kSaw, 0, 1}}},
    {"Buzz Flip",  4,  0, {{kTriPulse, 0, 2}, {kSawPulse, 0, 2}, {kPulse, 0, 2}, {kSawPulse, 12, 2}}},
    {"Siren",      8,  0, {{0, 0, 2}, {0, 1, 2}, {0, 2, 2}, {0, 3, 2}, {0, 4, 2}, {0, 3, 2}, {0, 2, 2}, {0, 1, 2}}},
    {"Stutter",    4,  0, {{0, 0, 2}, {kRest, 0, 2}, {0, 12, 1}, {kRest, 0, 3}}},
};
constexpr int kNumTables = (int)(sizeof(kTables) / sizeof(kTables[0]));

} // namespace chipsound

#endif // CHIP_SYNTH_CHIP_H
