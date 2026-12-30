// Plankton's 1.2 parts: the chord tables, the onset detector behind Hits, and the band-limited copies of the buffer
// behind Clean. Original Groundswell code, MIT licence.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace plankton {

// ---- Chords: the notes each grain can be dealt, in semitones above the input --------------------------------------
struct ChordDef { const char* name; int count; int notes[5]; };
static const ChordDef kChords[] = {
    {"Off",     1, {0}},              {"Octave",  2, {0, 12}},           {"5th",     2, {0, 7}},
    {"Sus 2",   3, {0, 2, 7}},        {"Sus 4",   3, {0, 5, 7}},         {"Minor",   3, {0, 3, 7}},
    {"Major",   3, {0, 4, 7}},        {"Minor 7", 4, {0, 3, 7, 10}},     {"Major 7", 4, {0, 4, 7, 11}},
    {"Dom 7",   4, {0, 4, 7, 10}},    {"Minor 9", 5, {0, 3, 7, 10, 14}}, {"Major 9", 5, {0, 4, 7, 11, 14}},
};
constexpr int kNumChords = (int)(sizeof(kChords) / sizeof(kChords[0]));

// ---- Hits: finds the start of a drum hit or a note ----------------------------------------------------------------
struct OnsetDetector
{
    float fast = 0, slow = 0, relF = 0, atkS = 0, relS = 0;
    int wait = 0, hold = 0;
    void prepare(float sr)
    {
        relF = std::exp(-1.0f / (0.012f * sr));
        atkS = 1.0f - std::exp(-1.0f / (0.030f * sr));
        relS = 1.0f - std::exp(-1.0f / (0.120f * sr));
        hold = (int)(0.07f * sr);
    }
    void reset() { fast = slow = 0.0f; wait = 0; }
    bool process(float x, float ratio, float floorLevel)
    {
        fast = x > fast ? x : fast * relF;
        const bool hit = wait <= 0 && fast > floorLevel && fast > ratio * slow;
        slow += (fast > slow ? atkS : relS) * (fast - slow);
        if (hit) wait = hold; else if (wait > 0) --wait;
        return hit;
    }
};

// ---- Clean: three copies of the buffer, each an octave duller and half as long. A grain pitched up reads the one
// whose top end still fits under the ceiling after the shift, so nothing folds back. ---------------------------------
struct CleanCopies
{
    static constexpr int kLevels = 3, kSide = 12;          // halfband: 12 pairs either side of the middle
    std::vector<float> buf[kLevels];
    int64_t next[kLevels] = {}, mask[kLevels] = {};
    float taps[kSide] = {};

    static double bessel(double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
    void prepare(int frames)
    {
        double sum = 0.0;
        for (int k = 0; k < kSide; ++k)
        {
            const double n = 2 * k + 1, x = n / (2.0 * kSide);
            const double w = bessel(7.0 * std::sqrt(std::max(0.0, 1.0 - x * x))) / bessel(7.0);
            taps[k] = (float)(((k & 1) ? -1.0 : 1.0) / (3.14159265358979 * n) * w);
            sum += 2.0 * taps[k];
        }
        for (float& t : taps) t *= (float)(0.5 / sum);
        for (int l = 0; l < kLevels; ++l) { const int m = frames >> (l + 1); buf[l].assign((size_t)m * 2, 0.0f); mask[l] = m - 1; }
        reset();
    }
    void reset() { for (int l = 0; l < kLevels; ++l) { std::fill(buf[l].begin(), buf[l].end(), 0.0f); next[l] = 0; } }

    // Bring the copies up to date: the main buffer now holds everything before `head`.
    void update(const float* main, int64_t mainMask, int64_t head)
    {
        const float* src = main; int64_t sm = mainMask, end = head;
        for (int l = 0; l < kLevels; ++l)
        {
            float* d = buf[l].data();
            int64_t i = next[l];
            for (; 2 * i + 2 * kSide - 1 < end; ++i)
            {
                const int64_t c = 2 * i;
                float a = 0.5f * src[(c & sm) * 2], b = 0.5f * src[(c & sm) * 2 + 1];
                for (int k = 0; k < kSide; ++k)
                {
                    const float* p = src + ((c - 2 * k - 1) & sm) * 2; const float* q = src + ((c + 2 * k + 1) & sm) * 2;
                    a += taps[k] * (p[0] + q[0]); b += taps[k] * (p[1] + q[1]);
                }
                const int64_t o = (i & mask[l]) * 2;
                d[o] = a; d[o + 1] = b;
            }
            next[l] = i; src = d; sm = mask[l]; end = i;
        }
    }
    // The same soft seam as the main buffer gets on Freeze.
    void fadeSeam(int64_t head, int seam)
    {
        for (int l = 0; l < kLevels; ++l)
        {
            const int64_t step = (int64_t)2 << l;
            for (int64_t i = (head - seam) / step; i * step < head + seam; ++i)
            {
                const float t = std::min(1.0f, (float)std::llabs(i * step - head) / (float)seam);
                const float g = (i >= next[l] && i * step < head) ? 0.0f : t * t * (3.0f - 2.0f * t);
                float* p = &buf[l][(size_t)(i & mask[l]) * 2];
                p[0] *= g; p[1] *= g;
            }
        }
    }
};

} // namespace plankton
