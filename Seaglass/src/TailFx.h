// TailFx.h - Seaglass's movement on the reverb tail: chorus, flange or phaser.
//
// SPDX-License-Identifier: MIT
//
// It sits on the finished wet signal (live reverb plus frozen pad), outside every feedback loop, so it can neither
// wear a frozen pad away nor change how long a tail lasts. The dry sound never passes through it.
//
//   CHORUS  two taps per side, 9..21 ms, sweeping against each other
//   FLANGE  one tap per side, 0.4..7 ms, with feedback: the jet sweep
//   PHASER  six allpass stages per side, 250 Hz..3.5 kHz, with feedback: a softer, notched swirl
//
// The right side runs a quarter turn behind the left. Changing type fades out, starts the new one from
// silence and lets it fill (30 ms), and fades back in, so its empty delay is never heard.
// Off costs nothing. Control values are worked out every 32 samples and ramped, so the sound does not depend on the
// host's block size.
#pragma once

#include "dsp/math.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace seaglass {

class TailFx
{
public:
    enum Type { kOff = 0, kChorus, kFlange, kPhaser };

    void prepare(float sr)
    {
        sr_ = sr;
        int size = 16;
        while (size < (int)(0.03f * sr) + 8) size <<= 1;
        for (auto& b : buf_) b.assign((size_t)size, 0.0f);
        mask_ = size - 1;
        fadeStep_ = 1.0f / (0.015f * sr);
        reset(kOff);
    }
    void reset(int type)
    {
        type_ = want_ = type;
        phase_ = 0.0f;
        amount_ = target_;
        clear();
        fade_ = fill_ = type == kOff ? 0.0f : 1.0f;
    }
    // Once per block. amount 0..1, rate in Hz.
    void set(int type, float amount, float rate) { want_ = type; target_ = amount; rate_ = rate; }
    bool running() const { return type_ != kOff || want_ != kOff; }

    inline void process(float& l, float& r)
    {
        if (type_ != want_)
        {
            fade_ -= fadeStep_;
            if (fade_ <= 0.0f) { fade_ = 0.0f; type_ = want_; clear(); }
        }
        else if (type_ != kOff && fill_ < 1.0f) fill_ = std::min(1.0f, fill_ + 0.5f * fadeStep_);
        else if (type_ != kOff && fade_ < 1.0f) fade_ = std::min(1.0f, fade_ + fadeStep_);
        if (type_ == kOff) return;
        if (left_ == 0) control();
        --left_;
        for (int i = 0; i < 4; ++i) cur_[i] += step_[i];
        gain_ += gainStep_; depth_ += depthStep_; fb_ += fbStep_;
        l = side(0, l);
        r = side(1, r);
        ++pos_;
    }

private:
    static constexpr int kCtl = 32;

    void clear()
    {
        for (auto& b : buf_) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& s : ap_) for (float& v : s) v = 0.0f;
        last_[0] = last_[1] = 0.0f;
        pos_ = 0;
        left_ = 0;
        fill_ = 0.0f;
        first_ = true;
    }

    void control()
    {
        left_ = kCtl;
        amount_ += (target_ - amount_) * std::min(1.0f, (float)kCtl / (0.03f * sr_));
        if (std::fabs(target_ - amount_) < 1e-4f) amount_ = target_;
        phase_ = mpc::dsp::wrapPhase(phase_ + rate_ * (float)kCtl / sr_);
        // Fast sweeps are shallower, so the pitch bend they cause stays a shimmer and not a siren.
        const float sweep = 1.0f / std::sqrt(1.0f + 0.25f * rate_ * rate_);
        float to[4], gain, depth, fb = 0.0f;
        for (int c = 0; c < 2; ++c)
        {
            const float s = mpc::dsp::fastSin01(phase_ + 0.25f * (float)c) * (type_ == kPhaser ? 1.0f : sweep);
            const float u = 0.5f + 0.5f * s;
            if (type_ == kChorus)
            {
                to[2 * c]     = (0.015f + 0.006f * amount_ * s) * sr_;
                to[2 * c + 1] = (0.013f - 0.004f * amount_ * s) * sr_;
            }
            else if (type_ == kFlange) { to[2 * c] = (0.0004f + 0.0066f * u * u) * sr_; to[2 * c + 1] = 0.0f; }
            else
            {
                const float hz = std::min(250.0f * std::pow(14.0f, u), 0.4f * sr_);
                const float t = std::tan(3.14159265f * hz / sr_);
                to[2 * c] = (t - 1.0f) / (t + 1.0f); to[2 * c + 1] = 0.0f;
            }
        }
        // depth = how much of the moved copy joins the straight one; gain keeps the sum at about one level.
        if (type_ == kChorus) { depth = 0.8f * amount_; gain = 1.0f / std::sqrt(1.0f + 2.0f * depth * depth); }
        else
        {
            depth = amount_;
            fb = (type_ == kFlange ? 0.7f : 0.6f) * amount_;
            gain = 1.0f / std::sqrt(1.0f + depth * depth / (1.0f - fb * fb));
        }
        if (first_)
        {
            for (int i = 0; i < 4; ++i) cur_[i] = to[i];
            gain_ = gain; depth_ = depth; fb_ = fb;
            first_ = false;
        }
        constexpr float k = 1.0f / (float)kCtl;
        for (int i = 0; i < 4; ++i) step_[i] = (to[i] - cur_[i]) * k;
        gainStep_ = (gain - gain_) * k; depthStep_ = (depth - depth_) * k; fbStep_ = (fb - fb_) * k;
    }

    inline float tap(int c, float d) const
    {
        const int i = (int)d;
        const float f = d - (float)i;
        const float a = buf_[c][(size_t)((pos_ - i) & mask_)], b = buf_[c][(size_t)((pos_ - i - 1) & mask_)];
        return a + f * (b - a);
    }

    inline float side(int c, float x)
    {
        const float in = x * std::min(1.0f, 2.0f * fill_);     // eased in while the delay fills
        float moved;
        if (type_ == kPhaser)
        {
            const float a = cur_[2 * c];
            float v = in + fb_ * last_[c];
            for (float& z : ap_[c]) { const float y = a * v + z; z = v - a * y; v = y; }
            last_[c] = v;
            moved = v;
        }
        else
        {
            buf_[c][(size_t)(pos_ & mask_)] = in + fb_ * last_[c];
            moved = tap(c, cur_[2 * c]);
            if (type_ == kChorus) moved += tap(c, cur_[2 * c + 1]);
            else last_[c] = moved;
        }
        return x + fade_ * (gain_ * (x + depth_ * moved) - x);
    }

    float sr_ = 44100.0f;
    std::vector<float> buf_[2];
    int mask_ = 0, pos_ = 0, left_ = 0;
    float ap_[2][6] = {}, last_[2] = {};
    int type_ = kOff, want_ = kOff;
    float fade_ = 0.0f, fill_ = 0.0f, fadeStep_ = 0.001f, phase_ = 0.0f, rate_ = 0.3f;
    float amount_ = 0.5f, target_ = 0.5f;
    float cur_[4] = {}, step_[4] = {};
    float gain_ = 1.0f, gainStep_ = 0.0f, depth_ = 0.0f, depthStep_ = 0.0f, fb_ = 0.0f, fbStep_ = 0.0f;
    bool first_ = true;
};

} // namespace seaglass
