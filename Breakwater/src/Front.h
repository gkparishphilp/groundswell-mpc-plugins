// Front.h - what sits around Breakwater's amps: the noise gate, the Boost pedal and the pitch vibrato
// in front of them, and the room behind them.
//
// SPDX-License-Identifier: MIT

#ifndef BREAKWATER_FRONT_H
#define BREAKWATER_FRONT_H

#include "AmpParts.h"
#include "dsp/biquad.h"
#include "dsp/math.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace bw {

// ---------------------------------------------------------------------------------------------
// Gate: a downward expander on the guitar itself, before any gain. Below the threshold the level is
// pushed down 3.5 dB further for every dB it falls, so a note fades out instead of being chopped, and
// only the hum that is left disappears. It opens within a millisecond and closes over about 90 ms.
// The detector does not hear below 90 Hz, where mains hum is strongest.
// ---------------------------------------------------------------------------------------------
struct Gate
{
    static constexpr int kTick = 16;      // the dB maths runs every 16 samples
    OnePoleHP hp;
    float env = 0.0f, g = 1.0f, step = 0.0f, rel = 0.001f, open = 0.5f, close = 0.01f, thr = -120.0f, target = 1.0f;
    int count = 0;
    bool isOpen = true;

    void prepare(float sr)
    {
        hp.set(90.0f, sr);
        rel = mpc::dsp::onePoleCoeff(45.0f, sr);
        open = mpc::dsp::onePoleCoeff(0.4f, sr / kTick);
        close = mpc::dsp::onePoleCoeff(90.0f, sr / kTick);
    }
    void reset() { hp.reset(); env = 0.0f; g = target = 1.0f; step = 0.0f; count = 0; isOpen = true; }
    // amount 0..1: the threshold, -74 .. -26 dBFS.
    void set(float amount) { thr = -74.0f + 48.0f * amount; }

    float process(float x)
    {
        const float a = std::fabs(hp.process(x));
        env = a > env ? a : env + rel * (a - env);
        if (--count <= 0)
        {
            count = kTick;
            const float lvl = mpc::dsp::gainToDb(env + 1.0e-7f);
            if (isOpen ? lvl < thr - 3.0f : lvl > thr + 2.0f) isOpen = !isOpen;    // no chatter round the threshold
            const float under = lvl - thr;
            const float want = isOpen ? 1.0f : mpc::dsp::dbToGain(std::max(-90.0f, 3.5f * std::min(0.0f, under)));
            target += (want > target ? open : close) * (want - target);
            step = (target - g) / (float)kTick;
        }
        g += step;
        return x * g;
    }
};

// ---------------------------------------------------------------------------------------------
// Boost: a pedal between the guitar and the amp, at the 2x rate.
//   Clean     a loud, nearly clean lift that pushes the amp's own valves
//   Screamer  only the mids and highs are clipped, softly, and the clean signal stays underneath; a mid hump
//   Treble    thins the lows out, then clips lopsidedly, like one germanium transistor
// ---------------------------------------------------------------------------------------------
struct Boost
{
    enum Type { kClean = 0, kScreamer, kTreble };
    int type = kScreamer;
    OnePoleHP hp, dc;
    OnePoleLP lp;
    mpc::dsp::Biquad voiceEq, toneEq;
    float sr2 = 88200.0f, driveT = 1.0f, drive = 1.0f, levelT = 1.0f, level = 1.0f, glide = 0.001f;
    float setType = -1.0f, setTone = -1.0f;
    float dip = 1.0f, dipT = 1.0f, dipStep = 0.001f;      // another Type fades out and back in: no click
    float x1 = 0.0f, f1 = 0.0f;

    void prepare(float rate2)
    {
        sr2 = rate2;
        glide = mpc::dsp::onePoleCoeff(12.0f, sr2);
        dc.set(15.0f, sr2);
        dipStep = 1.0f / (0.008f * sr2);
        setType = setTone = -1.0f;
    }
    void reset() { hp.reset(); dc.reset(); lp.reset(); voiceEq.reset(); toneEq.reset(); x1 = f1 = 0.0f; drive = driveT; level = levelT; dip = dipT = 1.0f; }

    // driveAmt, tone: 0..1.
    void set(int t, float driveAmt, float tone, float levelDb)
    {
        using namespace mpc::dsp;
        if ((float)t != setType && setType >= 0.0f && dip > 0.0f) { dipT = 0.0f; t = type; }
        else if ((float)t != setType)
        {
            dipT = 1.0f;
            type = t; setType = (float)t;
            hp.set(t == kScreamer ? 720.0f : 1500.0f, sr2);
            lp.set(t == kClean ? 12000.0f : t == kScreamer ? 5200.0f : 9000.0f, sr2);
            voiceEq.setCoeffs(t == kScreamer ? BiquadCoeffs::peak(sr2, 760.0f, 0.7f, 5.0f) : BiquadCoeffs::identity());
            x1 = f1 = 0.0f;
        }
        if (tone != setTone)
        {
            setTone = tone;
            toneEq.setCoeffs(BiquadCoeffs::highShelf(sr2, 1600.0f, 0.6f, 18.0f * (tone - 0.5f)));
        }
        // More Drive is more dirt, not more level: each type gives most of its gain back.
        float db, back;
        if (t == kClean)         { db = 14.0f * driveAmt;         back = 0.35f * db; }
        else if (t == kScreamer) { db = 12.0f + 28.0f * driveAmt; back = 4.0f + 4.5f * driveAmt; }
        else                     { db = 8.0f + 24.0f * driveAmt;  back = 2.5f + 7.0f * driveAmt; }
        driveT = dbToGain(db);
        levelT = dbToGain(levelDb - back);
    }

    float process(float x)
    {
        drive += glide * (driveT - drive);
        level += glide * (levelT - level);
        float y;
        if (type == kClean) y = clip(x * drive, 1.1f, 1.0f);
        else if (type == kScreamer) y = x + clip(hp.process(x) * drive, 0.16f, 1.0f);
        else y = clip((hp.process(x) + 0.12f * x) * drive, 0.3f, 1.8f);
        y = lp.process(dc.process(y));
        if (dip != dipT) dip = dip < dipT ? std::min(dipT, dip + dipStep) : std::max(dipT, dip - dipStep);
        return toneEq.process(voiceEq.process(y)) * level * dip * dip * (3.0f - 2.0f * dip);
    }

private:
    // A tanh that saturates at +limit and -limit * asym, averaged over the step from the last sample.
    float clip(float x, float limit, float asym)
    {
        const float i0 = 1.0f / limit, i1 = i0 / asym;
        auto f = [&](float v) { return v >= 0.0f ? limit * fastTanh(v * i0) : limit * asym * fastTanh(v * i1); };
        const float fx = f(x);
        const float y = (f1 + 4.0f * f(0.5f * (x + x1)) + fx) * (1.0f / 6.0f);
        x1 = x; f1 = fx;
        return y;
    }
};

// ---------------------------------------------------------------------------------------------
// Vibrato: real pitch movement, from a short delay whose length follows a sine. Depth is in cents, the
// same at every rate. When it is off the signal does not go through the delay, so it adds no time.
// ---------------------------------------------------------------------------------------------
struct Vibrato
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    float sr = 44100.0f, mix = 0.0f, depth = 0.0f, depthT = 0.0f, glide = 0.001f, mixStep = 0.002f;
    double phase = 0.0, inc = 0.0;
    bool on = false;

    void prepare(float rate)
    {
        sr = rate;
        int size = 1; while (size < (int)(0.03f * sr) + 8) size <<= 1;
        buf.assign((size_t)size, 0.0f); mask = size - 1;
        glide = mpc::dsp::onePoleCoeff(40.0f, sr);
        mixStep = 1.0f / (0.01f * sr);
    }
    void reset() { std::fill(buf.begin(), buf.end(), 0.0f); w = 0; mix = 0.0f; depth = 0.0f; phase = 0.0; }
    void set(float cents, double hz)
    {
        on = cents > 0.0f;
        inc = hz / sr;
        // peak pitch deviation (ratio - 1) = 2 pi f D, so the delay swings by D seconds either way; at most 12 ms
        depthT = on ? std::min(0.012f, (std::pow(2.0f, cents / 1200.0f) - 1.0f) / (float)(6.2831853 * std::max(0.1, hz))) * sr : 0.0f;
    }
    bool active() const { return on || mix > 0.0f; }

    float process(float x)
    {
        buf[(size_t)w] = x;
        phase += inc; if (phase >= 1.0) phase -= std::floor(phase);
        depth += glide * (depthT - depth);
        mix = on ? std::min(1.0f, mix + mixStep) : std::max(0.0f, mix - mixStep);
        const float d = 2.0f + depth * (1.0f + mpc::dsp::fastSin01((float)phase));
        const float rp = (float)w - d;
        const int i = (int)std::floor(rp);
        const float t = rp - (float)i;
        const float a = at(i - 1), b = at(i), c = at(i + 1), e = at(i + 2);      // Catmull-Rom
        const float y = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - e + t * (3.0f * (b - c) + e - a)));
        w = (w + 1) & mask;
        return x + mix * (y - x);
    }

private:
    float at(int i) const { return buf[(size_t)(i & mask)]; }
};

// ---------------------------------------------------------------------------------------------
// Apart: two amps playing the same guitar still sound like one wide amp, and one amp is not wide at all. So
// the second side's mids and highs arrive a little later, which is what makes two sources stand apart. Its
// lows stay in time, so the bottom end is still whole when the track is played in mono.
//   Spread at Auto   past half Width, up to 9 ms
//   Spread in ms     that long, wandering by a few percent like a second player, and never quite repeating
// ---------------------------------------------------------------------------------------------
struct Apart
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    float sr = 44100.0f, d = 0.0f, glide = 0.001f, manual = 0.0f;
    double ph1 = 0.0, ph2 = 0.3, inc1 = 0.0, inc2 = 0.0;
    OnePoleLP lowA, lowB;

    void prepare(float rate)
    {
        sr = rate;
        int size = 1; while (size < (int)(0.03f * sr) + 8) size <<= 1;
        buf.assign((size_t)size, 0.0f); mask = size - 1;
        lowA.set(420.0f, sr); lowB.set(420.0f, sr);
        glide = mpc::dsp::onePoleCoeff(60.0f, sr);
        inc1 = 0.13 / sr; inc2 = 0.31 / sr;
    }
    void reset() { std::fill(buf.begin(), buf.end(), 0.0f); w = 0; lowA.reset(); lowB.reset(); }
    // spreadMs 0: Auto.
    float target(float width, float spreadMs) const
    {
        return spreadMs > 0.0f ? spreadMs * 0.001f * sr : std::max(0.0f, width - 0.5f) * 2.0f * 0.009f * sr;
    }
    void snap(float width, float spreadMs) { reset(); d = target(width, spreadMs); manual = spreadMs > 0.0f ? 1.0f : 0.0f; }
    float process(float x, float width, float spreadMs)
    {
        // The length slides at most 3% of real time, so turning the knob bends the pitch by half a semitone at the most.
        d += mpc::dsp::clamp(glide * (target(width, spreadMs) - d), -0.03f, 0.03f);
        manual += glide * ((spreadMs > 0.0f ? 1.0f : 0.0f) - manual);
        float len = d;
        if (manual > 1.0e-4f)
        {
            ph1 += inc1; if (ph1 >= 1.0) ph1 -= 1.0;
            ph2 += inc2; if (ph2 >= 1.0) ph2 -= 1.0;
            len += manual * d * (0.035f * mpc::dsp::fastSin01((float)ph1) + 0.02f * mpc::dsp::fastSin01((float)ph2));
        }
        const float low = lowB.process(lowA.process(x));
        buf[(size_t)w] = x - low;
        const float rp = (float)w - len;
        const int i = (int)std::floor(rp);
        const float t = rp - (float)i, a = buf[(size_t)(i & mask)], b = buf[(size_t)((i + 1) & mask)];
        w = (w + 1) & mask;
        return low + (t > 0.0f ? a + t * (b - a) : a);
    }
};

// ---------------------------------------------------------------------------------------------
// Room: the space the cabinet stands in. Six early reflections a side, then a short, dark tail from four
// delays that feed each other. In mono, out stereo, wet only.
// ---------------------------------------------------------------------------------------------
struct Room
{
    std::vector<float> early, line[4];
    int em = 0, ew = 0, len[4] = {}, pos[4] = {};
    int tapL[6] = {}, tapR[6] = {};
    float fb[4] = {};
    OnePoleHP hp;
    OnePoleLP soft, damp[4];
    float in = 0.0f, inStep = 0.001f;      // the sound fades into the room when it is switched on

    void prepare(float sr)
    {
        const float l[6] = {5.3f, 9.1f, 13.7f, 19.9f, 27.1f, 36.3f}, r[6] = {6.7f, 11.3f, 15.1f, 22.3f, 30.7f, 39.1f};
        const float d[4] = {23.3f, 29.9f, 36.7f, 43.1f};
        int size = 1; while (size < (int)(0.045f * sr) + 4) size <<= 1;
        early.assign((size_t)size, 0.0f); em = size - 1;
        for (int i = 0; i < 6; ++i) { tapL[i] = (int)(l[i] * 0.001f * sr); tapR[i] = (int)(r[i] * 0.001f * sr); }
        for (int i = 0; i < 4; ++i)
        {
            len[i] = (int)(d[i] * 0.001f * sr);
            line[i].assign((size_t)len[i], 0.0f);
            fb[i] = std::pow(10.0f, -3.0f * d[i] * 0.001f / 0.55f);      // gone (-60 dB) in 0.55 s
            damp[i].set(3800.0f, sr);
        }
        hp.set(140.0f, sr); soft.set(5200.0f, sr);
        inStep = 1.0f / (0.03f * sr);
    }
    void reset()
    {
        std::fill(early.begin(), early.end(), 0.0f);
        for (int i = 0; i < 4; ++i) { std::fill(line[i].begin(), line[i].end(), 0.0f); pos[i] = 0; damp[i].reset(); }
        ew = 0; in = 0.0f; hp.reset(); soft.reset();
    }
    void process(float x, float& outL, float& outR)
    {
        static constexpr float gL[6] = {0.62f, -0.50f, 0.42f, 0.35f, -0.28f, 0.22f}, gR[6] = {0.58f, 0.52f, -0.40f, 0.33f, 0.27f, -0.21f};
        if (in < 1.0f) in = std::min(1.0f, in + inStep);
        x = soft.process(hp.process(x)) * in * in * (3.0f - 2.0f * in);
        early[(size_t)ew] = x;
        float l = 0.0f, r = 0.0f;
        for (int i = 0; i < 6; ++i)
        {
            l += gL[i] * early[(size_t)((ew - tapL[i]) & em)];
            r += gR[i] * early[(size_t)((ew - tapR[i]) & em)];
        }
        ew = (ew + 1) & em;
        float o[4], sum = 0.0f;
        for (int i = 0; i < 4; ++i) { o[i] = damp[i].process(line[i][(size_t)pos[i]]) * fb[i]; sum += o[i]; }
        for (int i = 0; i < 4; ++i)
        {
            line[i][(size_t)pos[i]] = mpc::dsp::flushDenormal(o[i] - 0.5f * sum + ((i & 1) ? r : l) * 0.5f);
            if (++pos[i] >= len[i]) pos[i] = 0;
        }
        outL = l + 0.8f * (o[0] - o[2]);
        outR = r + 0.8f * (o[1] - o[3]);
    }
};

} // namespace bw

#endif // BREAKWATER_FRONT_H
