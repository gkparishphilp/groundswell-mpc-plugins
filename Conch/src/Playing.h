// Playing.h - which of the ringing notes each moment of the input reaches: Strum, Pattern and Follow (Conch 1.2).
//
// SPDX-License-Identifier: MIT
//
// The input that rings the notes is kept for a second. Every note has a tap into it (Strum: later notes listen
// further back) and a gain (Pattern: whose turn it is; Follow: how close the note is to the register of the hit).
// Taps and gains are set once per 32-sample sub-block and always move by crossfade or ramp, so nothing clicks. With all three
// off it reports "nothing to do" and the bank runs exactly as it did in 1.1.

#pragma once

#include "Resonators.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace conch {

enum StrumKind { kStrumOff = 0, kStrumUp, kStrumDown, kStrumRandom };
enum PatternKind { kPatOff = 0, kPatUp, kPatDown, kPatUpDown, kPatRandom, kPatSkip };

inline uint32_t hashInt(int64_t v)
{
    uint32_t x = (uint32_t)v * 0x9E3779B1u ^ 0x5BD1E995u;
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x;
}

// Which note a step lands on, 0 = the lowest of n.
inline int patternNote(int kind, int64_t step, int n)
{
    if (n <= 1) return 0;
    const auto mod = [](int64_t a, int m) { const int r = (int)(a % m); return r < 0 ? r + m : r; };
    switch (kind)
    {
        case kPatDown:   return n - 1 - mod(step, n);
        case kPatUpDown: { const int m = 2 * n - 2, i = mod(step, m); return i < n ? i : m - i; }
        case kPatRandom: { const int a = (int)(hashInt(step) % (uint32_t)n), b = (int)(hashInt(step - 1) % (uint32_t)n); return a == b ? (a + 1) % n : a; }
        case kPatSkip:   { const int i = mod(step, n); return (i & 1) ? std::min(n - 1, i + 1) : (i > 0 ? i - 1 : 0); }     // 1 3 2 5 4 ...
        default:         return mod(step, n);
    }
}

class Playing
{
public:
    void prepare(double sr)
    {
        sr_ = (float)sr;
        int len = 256;
        while (len < (int)(1.06 * sr) + 2 * kSub) len *= 2;
        ring_.assign((size_t)len, 0.0f); mask_ = len - 1;
        lead_ = (int)(0.005 * sr);
        reset();
    }
    void reset()
    {
        std::fill(ring_.begin(), ring_.end(), 0.0f); w_ = 0;
        for (int i = 0; i < kMaxPitches; ++i) { tap_[i] = 0; gain_[i] = 1.0f; order_[i] = i; }
        lp1_ = lp2_ = band_[0] = band_[1] = band_[2] = 0.0f; register_ = 0.3f; on_ = false; wasHit_ = false; since_ = 1 << 20; hits_ = 0;
    }

    // Follow listens to the input itself: how high is what just started?
    void listen(const float* x, int n)
    {
        // Three bands, split near 150 Hz and 2.5 kHz. Their loudness (not their energy) is weighed, so a snare, with a
        // low body and a bright rattle, lands in the middle rather than at whichever end is stronger.
        const float up = 1.0f - std::exp(-1.0f / (0.0012f * sr_)), down = 1.0f - std::exp(-1.0f / (0.025f * sr_));
        const float a1 = 1.0f - std::exp(-kTwoPi * 150.0f / sr_), a2 = 1.0f - std::exp(-kTwoPi * 2500.0f / sr_);
        for (int s = 0; s < n; ++s)
        {
            lp1_ += a1 * (x[s] - lp1_); lp2_ += a2 * (x[s] - lp2_);
            const float b[3] = {lp1_ * lp1_, (lp2_ - lp1_) * (lp2_ - lp1_), (x[s] - lp2_) * (x[s] - lp2_)};
            for (int k = 0; k < 3; ++k) band_[k] += (b[k] > band_[k] ? up : down) * (b[k] - band_[k]);
        }
        const float lo = std::sqrt(band_[0]), mid = std::sqrt(band_[1]), hi = std::sqrt(band_[2]), all = lo + mid + hi;
        if (all < 3.0e-4f) return;                                // nothing to hear: stay where the last hit was
        register_ = mpc::clamp(((0.5f * mid + hi) / all - 0.12f) / 0.72f, 0.0f, 1.0f);
    }
    float reg() const { return register_; }

    // One sub-block. Returns the notes' own excitations (kMaxPitches rows of kSub), or nullptr when they all share `exc`.
    const float* run(const float* exc, int m, int notes, int strum, float strumSeconds, int pattern, int64_t step, int stepNotes,
                     float follow, bool hit)
    {
        for (int s = 0; s < m; ++s) ring_[(size_t)((w_ + s) & mask_)] = exc[s];
        const bool want = notes > 0 && (strum != kStrumOff || pattern != kPatOff || follow > 0.004f);
        since_ += m;
        if (hit && !wasHit_ && since_ > (int)(0.06f * sr_)) { since_ = 0; ++hits_; if (strum == kStrumRandom) shuffle(notes); }
        wasHit_ = hit;
        if (!want && !on_) { w_ = (w_ + m) & mask_; return nullptr; }
        on_ = want;
        const float maxMove = (float)m / (0.002f * sr_);
        const int n = std::max(1, notes);

        float want_[kMaxPitches], sum = 0.0f;
        const int k = std::min(std::max(1, stepNotes), n), first = pattern != kPatOff ? patternNote(pattern, step, n) : 0;
        for (int i = 0; i < n; ++i)
        {
            float g = 1.0f;
            if (pattern != kPatOff) { const int d = ((i - first) % n + n) % n; const int gap = std::max(1, n / k); g = d % gap == 0 && d / gap < k ? 1.0f : 0.0f; }
            if (follow > 0.004f && n > 1)
            {
                const float d = ((float)i / (float)(n - 1) - register_) / 0.17f;
                g *= 1.0f - follow + follow * std::exp(-0.5f * d * d);
            }
            want_[i] = g; sum += g * g;
        }
        // Fewer notes share the sound, so each gets more of it, within reason.
        const float up = want ? std::min(2.6f, std::sqrt((float)n / std::max(0.05f, sum))) : 1.0f;

        for (int i = 0; i < kMaxPitches; ++i)
        {
            if (i >= n) { gain_[i] = 0.0f; tap_[i] = 0; continue; }
            int tap = 0;
            if (want)
            {
                const int place = strum == kStrumDown ? n - 1 - i : strum == kStrumRandom ? order_[i] % n : i;
                if (strum != kStrumOff && n > 1) tap = (int)(mpc::clamp(strumSeconds, 0.0f, 1.0f) * sr_ * (float)place / (float)(n - 1));
                if (follow > 0.004f || strum == kStrumRandom) tap += lead_;   // a moment to hear the hit, and to pick its order, before it rings
            }
            if (m < 16) tap = tap_[i];                            // too short to crossfade in
            const float g0 = gain_[i], g1 = g0 + mpc::clamp(want_[i] * up - g0, -maxMove, maxMove);
            float* o = out_ + i * kSub;
            const float inv = 1.0f / (float)m;
            const int a = w_ - tap_[i], b = w_ - tap;
            if (tap == tap_[i]) for (int s = 0; s < m; ++s) o[s] = ring_[(size_t)((a + s) & mask_)] * (g0 + (g1 - g0) * (float)(s + 1) * inv);
            else for (int s = 0; s < m; ++s)
            {
                const float t = (float)(s + 1) * inv, x = ring_[(size_t)((a + s) & mask_)];
                o[s] = (x + t * (ring_[(size_t)((b + s) & mask_)] - x)) * (g0 + (g1 - g0) * t);
            }
            tap_[i] = tap; gain_[i] = g1;
            if (!want && (tap != 0 || g1 != 1.0f)) on_ = true;    // still on the way back to plain
        }
        w_ = (w_ + m) & mask_;
        return out_;
    }

private:
    void shuffle(int n)
    {
        for (int i = 0; i < kMaxPitches; ++i) order_[i] = i;
        for (int i = std::min(n, kMaxPitches) - 1; i > 0; --i) std::swap(order_[i], order_[hashInt(hits_ * 31 + i) % (uint32_t)(i + 1)]);
    }

    float sr_ = 44100.0f;
    std::vector<float> ring_;
    int mask_ = 0, w_ = 0, lead_ = 220, since_ = 0;
    int tap_[kMaxPitches] = {}, order_[kMaxPitches] = {};
    float gain_[kMaxPitches] = {};
    float out_[kMaxPitches * kSub] = {};
    float lp1_ = 0, lp2_ = 0, band_[3] = {}, register_ = 0.3f;
    bool on_ = false, wasHit_ = false;
    int64_t hits_ = 0;
};

} // namespace conch
