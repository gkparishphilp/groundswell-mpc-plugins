// BassTop.h - the parts of Bass Synth's top layer that run at twice the sample rate.
//
// SPDX-License-Identifier: MIT
//
//   AcidFilter   three low-passes behind one interface:
//                  Acid    a four-stage diode ladder. Its stages load each other, so the slope starts gently and the
//                          resonance squelches instead of whistling. A high-pass in the feedback path keeps the
//                          resonance out of the lowest bass, as in the original circuit.
//                  Ladder  a four-stage transistor ladder: rounder, deeper, can whistle.
//                  Clean   a 12 dB state-variable filter: brighter, polite.
//                Both ladders are solved without a unit delay in the loop (zero-delay feedback), so the peak sits on the
//                cutoff; one tanh at the ladder's input limits the resonance. Written from the circuit equations.
//   Dirt         Warm, Fuzz, Fold and Bits, with the level roughly matched as Drive goes up.
//   HalfBand     31-tap FIR that brings the result back down to the normal rate.

#ifndef BASS_SYNTH_TOP_H
#define BASS_SYNTH_TOP_H

#include <cmath>

#include "dsp/math.h"

namespace bass {

using mpc::dsp::clamp;
using mpc::dsp::fastTanh;

class AcidFilter
{
public:
    enum Type { kAcid = 0, kLadder, kClean };

    void setSampleRate(float sr) { sr_ = sr; }
    void reset() { s1_ = s2_ = s3_ = s4_ = hp_ = 0.0f; }

    // Once per control tick. reso 0..1
    void set(int type, float hz, float reso)
    {
        type_ = type;
        const float t = std::tan(mpc::dsp::kPi * clamp(hz, 16.0f, 0.42f * sr_) / sr_);
        if (type == kAcid)
        {
            // Where the loop's phase comes back round, with the four coupled stages and the high-pass (r = its corner
            // over the cutoff) both counted: x = that frequency over the stage rate, crit = the feedback that would
            // oscillate there. Solved exactly, so the peak stays on the cutoff and rings equally over the whole range.
            const float hp = std::fmin(80.0f, 0.1f * hz), r = 1.2f * hp / std::fmax(hz, 16.0f);
            const float qa = 7.0f + r, qb = 10.0f + 15.0f * r;
            const float xx = (qb + std::sqrt(qb * qb - 4.0f * qa * r)) / (2.0f * qa), x = std::sqrt(xx);
            const float crit = 15.0f * xx - 1.0f - xx * xx - (10.0f - 7.0f * xx) * r;
            hpC_ = 1.0f - std::exp(-mpc::dsp::kTwoPi * hp / sr_);
            g_ = t / x;
            k_ = crit * (1.0f - std::exp2(-6.4f * reso));       // even steps in how hard it rings
            const float d = 1.0f + 2.0f * g_;
            i4_ = 1.0f / (1.0f + g_);      a4_ = g_ * i4_;
            i3_ = 1.0f / (d - g_ * a4_);   a3_ = g_ * i3_;
            i2_ = 1.0f / (d - g_ * a3_);   a2_ = g_ * i2_;
            i1_ = 1.0f / (d - g_ * a2_);   a1_ = g_ * i1_;
            solve_ = 1.0f / (1.0f + k_ * a1_ * a2_ * a3_ * a4_);
            in_ = 1.6f + 0.30f * k_;                       // ringing hard, it passes 25 dB less below the peak
        }
        else if (type == kLadder)
        {
            g_ = t; k_ = 4.05f * reso;
            i1_ = 1.0f / (1.0f + g_); a1_ = g_ * i1_;
            solve_ = 1.0f / (1.0f + k_ * a1_ * a1_ * a1_ * a1_);
            in_ = 1.0f + 0.55f * k_;
        }
        else
        {
            g_ = t; k_ = 2.0f - 1.92f * reso;
            i1_ = 1.0f / (1.0f + g_ * (g_ + k_));
            in_ = 1.0f;
        }
    }

    float process(float x)
    {
        switch (type_)
        {
            case kAcid:
            {
                const float b4 = s4_ * i4_, b3 = (s3_ + g_ * b4) * i3_, b2 = (s2_ + g_ * b3) * i2_, b1 = (s1_ + g_ * b2) * i1_;
                const float rest = a4_ * (a3_ * (a2_ * b1 + b2) + b3) + b4;
                const float u = limit((x * in_ - k_ * (rest - hp_)) * solve_);
                const float y1 = a1_ * u + b1, y2 = a2_ * y1 + b2, y3 = a3_ * y2 + b3, y4 = a4_ * y3 + b4;
                s1_ = 2.0f * y1 - s1_; s2_ = 2.0f * y2 - s2_; s3_ = 2.0f * y3 - s3_; s4_ = 2.0f * y4 - s4_;
                hp_ += hpC_ * (y4 - hp_);
                return y4;
            }
            case kLadder:
            {
                const float b1 = s1_ * i1_, b2 = s2_ * i1_, b3 = s3_ * i1_, b4 = s4_ * i1_;
                const float rest = a1_ * (a1_ * (a1_ * b1 + b2) + b3) + b4;
                const float u = limit((x * in_ - k_ * rest) * solve_);
                const float y1 = a1_ * u + b1, y2 = a1_ * y1 + b2, y3 = a1_ * y2 + b3, y4 = a1_ * y3 + b4;
                s1_ = 2.0f * y1 - s1_; s2_ = 2.0f * y2 - s2_; s3_ = 2.0f * y3 - s3_; s4_ = 2.0f * y4 - s4_;
                return y4;
            }
            default:
            {
                const float band = i1_ * (s1_ + g_ * (limit(x) - s2_)), low = s2_ + g_ * band;
                s1_ = 2.0f * band - s1_; s2_ = 2.0f * low - s2_;
                return low;
            }
        }
    }

private:
    static float limit(float v) { return 1.6f * fastTanh(v * 0.625f); }
    int type_ = kAcid;
    float sr_ = 88200.0f, g_ = 0.1f, k_ = 0, solve_ = 1, in_ = 1, hpC_ = 0.01f, hp_ = 0;
    float a1_ = 0, a2_ = 0, a3_ = 0, a4_ = 0, i1_ = 1, i2_ = 1, i3_ = 1, i4_ = 1;
    float s1_ = 0, s2_ = 0, s3_ = 0, s4_ = 0;
};

// ---------------------------------------------------------------------------------------------------
class Dirt
{
public:
    enum Type { kWarm = 0, kFuzz, kFold, kBits };

    void set(int type, float amount)       // amount 0..1, once per control tick
    {
        type_ = type;
        const float d = clamp(amount, 0.0f, 1.0f);
        wet_ = std::fmin(1.0f, d * 12.0f);                 // 0 is a true bypass
        constexpr float ref = 0.45f;                       // the level that is held steady
        switch (type)
        {
            case kWarm: pre_ = 1.0f + 22.0f * d * d;  bias_ = 0.35f * d; off_ = fastTanh(bias_);
                        post_ = ref / fastTanh(ref * pre_) * (1.0f - 0.2f * d); break;
            case kFuzz: pre_ = 1.5f + 140.0f * d * d; post_ = ref / clamp(ref * pre_, 0.0f, 0.75f) * (1.0f - 0.2f * d); break;
            case kFold: pre_ = 1.2f + 11.0f * d;      post_ = 0.55f; break;
            default:    pre_ = 1.2f + 3.0f * d; steps_ = std::exp2(5.5f - 4.6f * d); inv_ = 1.0f / steps_;
                        post_ = ref / fastTanh(ref * pre_) * (1.0f - 0.15f * d); break;
        }
    }
    float process(float x) const
    {
        if (wet_ <= 0.0f) return x;
        float y;
        switch (type_)
        {
            case kWarm: y = fastTanh(x * pre_ + bias_) - off_; break;
            case kFuzz: { const float v = x * pre_; y = clamp(v, -0.75f, 0.75f) + 0.25f * fastTanh(0.3f * v); break; }
            case kFold: y = tri(x * pre_ * 0.25f); break;
            default:    y = std::floor(fastTanh(x * pre_) * steps_ + 0.5f) * inv_; break;
        }
        return x + wet_ * (y * post_ - x);
    }

private:
    // A sine-shaped folder: phase in cycles, y = sin(2 pi p), by parabola.
    static float tri(float p) { p -= std::floor(p + 0.5f); return p * (8.0f - 16.0f * std::fabs(p)); }
    int type_ = kWarm;
    float wet_ = 0, pre_ = 1, post_ = 1, bias_ = 0, off_ = 0, steps_ = 32, inv_ = 1.0f / 32.0f;
};

// ---------------------------------------------------------------------------------------------------
class HalfBand
{
public:
    HalfBand()
    {
        float sum = 0.5f;
        for (int i = 0; i < 8; ++i)
        {
            const float n = (float)(2 * i + 1), w = 0.42f + 0.5f * std::cos(mpc::dsp::kPi * n / 16.0f) + 0.08f * std::cos(mpc::dsp::kTwoPi * n / 16.0f);
            c_[i] = std::sin(mpc::dsp::kHalfPi * n) / (mpc::dsp::kPi * n) * w;
            sum += 2.0f * c_[i];
        }
        for (float& c : c_) c /= sum;
        mid_ = 0.5f / sum;
    }
    void reset() { for (float& v : z_) v = 0.0f; w_ = 0; }
    float process(float a, float b)        // two samples in, one out
    {
        push(a); push(b);
        const float* p = z_ + w_;          // the oldest of the last 32
        float y = mid_ * p[16];
        for (int i = 0; i < 8; ++i) y += c_[i] * (p[15 - 2 * i] + p[17 + 2 * i]);
        return y;
    }

private:
    void push(float v) { z_[w_] = z_[w_ + 32] = v; w_ = (w_ + 1) & 31; }
    float c_[8], mid_, z_[64] = {};
    int w_ = 0;
};

} // namespace bass

#endif
