// Plankton's parts. 1.2: the chord tables, the onset detector behind Hits, and the band-limited copies of the buffer behind
// Clean. 1.3: scales and progressions, the note finder behind Scale, and the phrase detector behind Answer. Original Groundswell code, MIT licence.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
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

// ==== 1.3 ==========================================================================================================

// ---- Key: scales, chords as steps of a scale, progressions ---------------------------------------------------------
struct ScaleDef { const char* name; int count; int notes[7]; int parent; };   // parent: the seven-note scale its chords come from
static const ScaleDef kScales[] = {
    {"Off",        7, {0, 2, 4, 5, 7, 9, 11}, 0},
    {"Major",      7, {0, 2, 4, 5, 7, 9, 11}, 1}, {"Minor",      7, {0, 2, 3, 5, 7, 8, 10}, 2},
    {"Dorian",     7, {0, 2, 3, 5, 7, 9, 10}, 3}, {"Mixolydian", 7, {0, 2, 4, 5, 7, 9, 10}, 4},
    {"Phrygian",   7, {0, 1, 3, 5, 7, 8, 10}, 5}, {"Harm Minor", 7, {0, 2, 3, 5, 7, 8, 11}, 6},
    {"Penta Maj",  5, {0, 2, 4, 7, 9}, 1},        {"Penta Min",  5, {0, 3, 5, 7, 10}, 2},
};
constexpr int kNumScales = (int)(sizeof(kScales) / sizeof(kScales[0]));

// The same chords as kChords, counted in steps of the scale: Minor and Major both become the triad the key has there.
static const int kChordSteps[kNumChords][5] = {{0}, {0, 7}, {0, 4}, {0, 1, 4}, {0, 3, 4}, {0, 2, 4}, {0, 2, 4},
                                              {0, 2, 4, 6}, {0, 2, 4, 6}, {0, 2, 4, 6}, {0, 2, 4, 6, 8}, {0, 2, 4, 6, 8}};

struct ProgDef { const char* name; int steps[4]; };              // zero-based steps of the scale, taken the short way
static const ProgDef kProgs[] = {
    {"Off", {0, 0, 0, 0}},      {"1-6-4-5", {0, -2, 3, -3}}, {"1-5-6-4", {0, -3, -2, 3}}, {"1-4-5-1", {0, 3, -3, 0}},
    {"1-6-7-1", {0, -2, -1, 0}}, {"1-7-6-7", {0, -1, -2, -1}}, {"1-4-6-5", {0, 3, -2, -3}},
};
constexpr int kNumProgs = (int)(sizeof(kProgs) / sizeof(kProgs[0]));
static const float kProgBars[4] = {0.5f, 1.0f, 2.0f, 4.0f};

inline int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// The step of the scale nearest to a note (ties go down). `octave` gets the octave it is in.
inline int stepOf(const ScaleDef& sc, int root, int note, int& octave)
{
    octave = floorDiv(note - root, 12);
    const int in = note - root - 12 * octave;
    int best = 0, d = 99;
    for (int i = 0; i < sc.count; ++i) { const int e = std::abs(in - sc.notes[i]); if (e < d) { d = e; best = i; } }
    if (12 - in < d) { best = 0; ++octave; }                     // the root above is nearer
    return best;
}
// `steps` steps of the scale up from a note (from the scale note nearest to it).
inline int stepFrom(const ScaleDef& sc, int root, int note, int steps)
{
    int o; const int at = stepOf(sc, root, note, o) + steps, oct = floorDiv(at, sc.count);
    return root + 12 * (o + oct) + sc.notes[at - oct * sc.count];
}
// An interval in semitones, as steps of the scale: 4 is a third, 7 a fifth, 12 an octave.
inline int stepsFor(const ScaleDef& sc, int semis)
{
    int o; const int a = stepOf(sc, 0, std::abs(semis), o) + o * sc.count;
    return semis < 0 ? -a : a;
}

// ---- Note finder: which note is being played? YIN on a copy at about 11 kHz, a few lags per block ----------------
struct NoteFinder
{
    static constexpr int kWindow = 512, kMaxLag = 280, kLen = kWindow + kMaxLag, kRing = 2048;
    float ring[kRing] = {}, snap[kLen] = {}, d[kMaxLag + 1] = {};
    float a = 0, z1 = 0, z2 = 0, z3 = 0, rate = 11025.0f, sum = 0;
    int decim = 4, count = 0, minLag = 9, lag = 0;
    int64_t written = 0, snapAt = 0;
    void prepare(float sr)
    {
        decim = std::max(1, (int)std::lround(sr / 11025.0f)); rate = sr / (float)decim;
        a = 1.0f - std::exp(-6.2831853f * 1500.0f / sr); minLag = std::max(4, (int)(rate / 1250.0f));
        reset();
    }
    void reset() { std::fill(ring, ring + kRing, 0.0f); z1 = z2 = z3 = 0.0f; count = 0; lag = 0; written = 0; }
    void push(float x)
    {
        z1 += a * (x - z1); z2 += a * (z1 - z2); z3 += a * (z2 - z3);
        if (++count >= decim) { count = 0; ring[written++ & (kRing - 1)] = z3; }
    }
    // Do a share of the work. True when a search has just ended: `note` is a MIDI note, or -1 when there was none to hear.
    // The answer describes the sound around `age` frames ago.
    bool work(int lags, int& note, int64_t& age)
    {
        if (lag == 0)
        {
            if (written < kLen) return false;
            for (int i = 0; i < kLen; ++i) snap[i] = ring[(written - kLen + i) & (kRing - 1)];
            snapAt = written; sum = 0.0f; lag = 1;
            float e = 0.0f; for (int i = 0; i < kWindow; ++i) e += snap[i] * snap[i];
            if (e < 2.0e-7f * kWindow) { lag = 0; note = -1; age = 0; return true; }
        }
        for (; lags > 0 && lag <= kMaxLag; --lags, ++lag)
        {
            float s = 0.0f;
            for (int i = 0; i < kWindow; ++i) { const float x = snap[i] - snap[i + lag]; s += x * x; }
            sum += s;
            d[lag] = sum > 0.0f ? s * (float)lag / sum : 1.0f;
            // the first real dip wins, so it doesn't settle an octave too low
            if (lag > minLag + 1 && d[lag - 1] < 0.18f && d[lag] > d[lag - 1]) return finish(lag - 1, note, age);
        }
        if (lag <= kMaxLag) return false;
        lag = 0; note = -1; age = 0;
        return true;
    }
    bool finish(int at, int& note, int64_t& age)
    {
        const float p = d[at - 1], q = d[at], r = d[at + 1], den = p - 2.0f * q + r;
        const float fine = (float)at + (std::fabs(den) > 1.0e-9f ? 0.5f * (p - r) / den : 0.0f);
        note = (int)std::lround(69.0f + 12.0f * std::log2(rate / fine / 440.0f));
        age = (written - snapAt + kLen / 2) * decim;
        lag = 0;
        return true;
    }
};

// ---- Answer: when did they start, and have they stopped? (from Tidepools) ------------------------------------------
struct PhraseDetector
{
    bool  playing = false;
    float env = 0, peak = 0, arm = 0, atk = 0, rel = 0, armFall = 0;
    int64_t start = 0, end = 0, quiet = 0;
    void prepare(float sr)
    {
        atk = 1.0f - std::exp(-1.0f / (0.002f * sr)); rel = 1.0f - std::exp(-1.0f / (0.022f * sr));
        armFall = 1.0f - std::exp(-1.0f / (0.4f * sr));
    }
    void reset() { playing = false; env = peak = arm = 0.0f; start = end = quiet = 0; }
    // One sample at frame `at`. True when a phrase has just ended, in [start, end).
    bool process(float x, int64_t at, float sense, float gap, float sr)
    {
        env += (x > env ? atk : rel) * (x - env);
        arm -= armFall * arm;
        if (!playing)
        {
            if (env > open && env > arm) { playing = true; start = at - (int64_t)(0.01f * sr); peak = env; quiet = 0; }
            return false;
        }
        if (env > peak) peak = env;
        // Over once it has dropped this far below its own loudest point: a long release still ends.
        if (env > std::max(0.4f * open, peak * drop)) quiet = 0; else ++quiet;
        const bool stopped = (float)quiet > gap, ranOn = (float)(at - start) > (6.0f - 4.8f * sense) * sr;
        if (!stopped && !ranOn) return false;
        playing = false;
        end = stopped ? at - quiet : at;
        arm = env * 1.4f;                                        // it takes a new attack to count as playing again
        start = std::max(start, end - (int64_t)(6.0f * sr));
        return end - start >= (int64_t)(0.08f * sr);
    }
    float open = 0.005f, drop = 0.05f;
    void setSense(float s) { open = std::pow(10.0f, (-44.0f - 10.0f * s) / 20.0f); drop = std::pow(10.0f, (-34.0f + 24.0f * s) / 20.0f); }
};

} // namespace plankton
