// AmpChannel.h - one complete Breakwater amp: preamp, tone stack, power stage, tremolo and cabinet.
// Breakwater runs one of these, or two side by side when Two Amps is on.
//
//   in -> Bright -> [ 2x oversampled: stage 1 -> (Lead: an extra stage) -> Gain -> stage 2 -> tone stack
//                     -> Chime -> Master -> power stage (Sag) ] -> tremolo -> Cone -> cabinet -> out
//
// With the Boost pedal on, its output (already at the 2x rate) replaces the plain input; Bright then
// runs at the 2x rate after it, because on a real amp the bright cap comes after the pedal.
//
// SPDX-License-Identifier: MIT

#ifndef BREAKWATER_AMP_CHANNEL_H
#define BREAKWATER_AMP_CHANNEL_H

#include "AmpParts.h"
#include "dsp/biquad.h"
#include "dsp/math.h"

#include <algorithm>
#include <cmath>

namespace bw {

using mpc::dsp::Biquad;
using mpc::dsp::BiquadCoeffs;
using mpc::dsp::dbToGain;

// The choices' order is permanent: new ones go at the end.
enum Voice { kAmerican = 0, kBritish, kBoutique, kTweed, kLead, kNumVoices };
enum Cab { k1x12 = 0, k2x12, k4x12, kDirect, k1x10, k2x12Alnico, kNumCabs };
enum TremMode { kSmooth = 0, kOpto, kHarmonic };

// ---- Voices -----------------------------------------------------------------------------------
struct VoiceDef
{
    ToneStackParts stack;
    float makeupDb;        // the tone stack's insertion loss at noon given back (American: +3 dB more, its clean range sits low)
    float pre1;            // stage 1 drive
    float asym1, asym2;    // how much later each stage clips on the negative swing: more = more even harmonics as you dig in
    float stageLpHz;       // interstage low-pass
    float gainLoDb, gainHiDb;
    float presenceHz;      // where Chime's peak sits
    float powerAsym;       // power stage asymmetry (class-A flavour)
    float sagScale;
    float leadLoDb, leadHiDb;   // the extra stage's drive at Gain 0 and 10 (both 0: no extra stage)
    float outDb;           // evens out the voices that are squashed hardest
};

// Component values: C1, C2, C3 (F), R1 treble, R2 bass, R3 middle, R4 slope (ohm).
const VoiceDef kVoices[kNumVoices] = {
    // American clean: scooped stack, lots of headroom, stiff supply.
    { {250e-12, 100e-9, 47e-9, 250e3, 250e3, 10e3, 100e3}, 15.65f, 0.9f, 0.15f, 0.25f, 9000.0f,
      -6.0f, 26.0f, 3300.0f, 0.08f, 0.8f, 0.0f, 0.0f, 0.0f },
    // British chime: mid-forward stack, brighter interstage, earlier breakup, class-A asymmetry.
    { {470e-12, 22e-9, 22e-9, 220e3, 1e6, 25e3, 33e3}, 5.31f, 1.3f, 0.35f, 0.50f, 11000.0f,
      -3.0f, 29.0f, 2700.0f, 0.40f, 1.0f, 0.0f, 0.0f, 0.0f },
    // Boutique edge: fat mids, warmer interstage, the most touch-sensitive breakup and sag.
    { {250e-12, 20e-9, 20e-9, 250e3, 1e6, 25e3, 56e3}, 7.65f, 1.6f, 0.40f, 0.45f, 7500.0f,
      0.0f, 30.0f, 2400.0f, 0.20f, 1.25f, 0.0f, 0.0f, 0.0f },
    // Tweed: an old, small, raw amp. Hot first stage, lopsided clipping, a dark top and a supply that gives way.
    { {250e-12, 22e-9, 22e-9, 250e3, 1e6, 25e3, 47e3}, 6.6f, 3.2f, 0.70f, 0.75f, 5600.0f,
      4.0f, 32.0f, 1900.0f, 0.35f, 1.8f, 0.0f, 0.0f, -2.0f },
    // Lead: a third gain stage with its lows trimmed first, so it sustains and sings without going to mud.
    { {470e-12, 22e-9, 22e-9, 250e3, 1e6, 25e3, 39e3}, 6.0f, 1.8f, 0.30f, 0.40f, 7000.0f,
      2.0f, 26.0f, 2500.0f, 0.15f, 0.9f, 2.0f, 24.0f, -4.5f },
};

// ---- Cabinets ---------------------------------------------------------------------------------
struct CabDef
{
    float hpHz, hpQ;              // low-end roll-off and its resonant bump
    float lowHz, lowDb;           // low-mid body
    float midHz, midDb, midQ;     // the cone's mid dip (or, for the small open back, its honk)
    float presHz, presDb, presQ;  // the speaker's presence peak
    float lpHz;                   // where the cone stops: three low-pass sections from here up
    float backLevel;              // open back: a reflection from the wall behind
};
const CabDef kCabs[kNumCabs] = {
    // 1x12 open back: lighter low end, a boxy upper-mid honk, the brightest top.
    { 105.0f, 0.70f, 220.0f, 1.0f, 1100.0f,  2.0f, 1.2f, 3200.0f, 3.0f, 1.4f, 4700.0f, 0.30f },
    // 2x12 open back: fuller lows, a scooped lower mid, a broad presence hump.
    {  82.0f, 1.00f, 150.0f, 3.0f,  650.0f, -4.0f, 0.9f, 2200.0f, 5.0f, 1.3f, 4800.0f, 0.22f },
    // 4x12 closed back: the tight resonant thump, the deepest mid scoop, a sharp upper presence.
    {  75.0f, 1.60f, 110.0f, 4.0f,  480.0f, -6.0f, 0.8f, 3000.0f, 6.0f, 2.2f, 4200.0f, 0.0f  },
    // Direct: no cabinet (never read).
    { 100.0f, 0.70f, 200.0f, 0.0f, 1000.0f,  0.0f, 1.0f, 3000.0f, 0.0f, 1.0f, 9000.0f, 0.0f  },
    // 1x10 open back: a small practice amp. Hardly any lows, all nose, and it stops early.
    { 165.0f, 1.10f, 420.0f, 3.0f, 1500.0f,  4.5f, 1.0f, 2700.0f, 2.0f, 1.2f, 3900.0f, 0.34f },
    // 2x12 with alnico speakers: smooth lower mids, a bell-like upper peak, an airier top.
    {  92.0f, 0.80f, 240.0f, 1.5f,  850.0f, -2.5f, 0.7f, 3600.0f, 7.0f, 1.0f, 5300.0f, 0.26f },
};
constexpr int kCabDelaySize = 2048;      // floor bounce + back wall, up to ~9 ms at 192 kHz

// Per-sample one-pole glide for gains, so knob moves never zipper.
struct Glide
{
    float v = 0.0f;
    float step(float target, float c) { v += c * (target - v); return v; }
};

// A Tube whose output can be averaged over the step between two samples (Simpson's rule on four
// sub-steps). That removes most of the aliasing a hard-driven stage makes at 2x. `amount` fades it in
// with the drive: at 0 this is the plain Tube, sample for sample.
struct SmoothTube
{
    Tube t;
    float u1 = 0.0f, f1 = 0.0f;
    void reset() { u1 = f1 = 0.0f; }
    template <bool kSmooth> float process(float u, float amount)
    {
        const float f = t(u);
        float y = f;
        if (kSmooth)
        {
            const float d = 0.25f * (u - u1);
            const float avg = (f1 + 4.0f * (t(u1 + d) + t(u - d)) + 2.0f * t(u1 + 2.0f * d) + f) * (1.0f / 12.0f);
            y += amount * (avg - f);
        }
        u1 = u; f1 = f;
        return y;
    }
};

// What the tremolo does on one sample, worked out once and used by both amps.
struct TremStep { float a = 1.0f, b = 1.0f; };      // whole signal x a; Harmonic: lows x a, highs x b

// The knobs an amp is set from, after their glide. 0..1 unless noted.
struct AmpKnobs
{
    float gain = 0, bass = 0, mid = 0, treb = 0, chime = 0, mic = 0, distCm = 15, master = 0, sag = 0, cone = 0;
    float bright = 0;                 // 0 off, 1 on, and in between for the moment after the switch is flipped
    int voice = 0, cab = 0;
};

struct AmpChannel
{
    float sr = 44100.0f, sr2 = 88200.0f, glide = 0.01f;

    Upsampler2x up;
    Downsampler2x down;
    SmoothTube tube1, tubeX, tube2, tubeP;
    OnePoleLP lp1, lpX;
    OnePoleHP dc1, hpX, dc2, dcP, shimHp;
    ToneStack stack;
    Biquad bright, bright2, presence, harmLp;
    Biquad cabF[8];
    OnePoleLP coneLp;
    Biquad coneBp;
    float cabBuf[kCabDelaySize] = {};
    int cabW = 0;
    float floorDelay = 10.0f, floorLevel = 0.0f, backDelay = 180.0f, backLevel = 0.0f, cabGain = 1.0f;

    int voice = -1, cab = -1;                        // what is loaded
    float tsB = -1, tsM = -1, tsT = -1, brG = -1, brOn = -1, chimeSet = -1, cabMic = -1, cabDist = -1;
    float makeup = 1.0f, shimAmt = 0.0f, sagK = 0.0f, coneT = 0.0f, leadT = 1.0f, aaT = 0.0f;
    float gainT = 1, postT = 1, pDriveT = 1, pCompT = 1;
    Glide gain, post, pDrive, pComp, lead, cone;
    float sagEnv = 0.0f, sagAtt = 0.01f, sagRel = 0.0001f;
    float duck = 1.0f, duckT = 1.0f, duckStep = 0.01f;   // a voice or cab change dips to silence and back: no click

    void prepare(float sampleRate)
    {
        sr = sampleRate; sr2 = 2.0f * sr;
        dc1.set(15.0f, sr2); dc2.set(15.0f, sr2); dcP.set(10.0f, sr2);
        shimHp.set(1200.0f, sr2);
        hpX.set(170.0f, sr2); lpX.set(6500.0f, sr2);
        harmLp.setCoeffs(BiquadCoeffs::lowpass(sr, 650.0f, 0.6f));
        coneLp.set(1800.0f, sr);
        coneBp.setCoeffs(BiquadCoeffs::bandpass(sr, 2100.0f, 0.7f));
        sagAtt = mpc::dsp::onePoleCoeff(8.0f, sr2);
        sagRel = mpc::dsp::onePoleCoeff(220.0f, sr2);
        glide = mpc::dsp::onePoleCoeff(12.0f, sr);
        duckStep = 1.0f / (0.010f * sr);
    }

    void reset()
    {
        up.reset(); down.reset();
        tube1.reset(); tubeX.reset(); tube2.reset(); tubeP.reset();
        lp1.reset(); lpX.reset(); dc1.reset(); hpX.reset(); dc2.reset(); dcP.reset(); shimHp.reset();
        bright.reset(); bright2.reset(); presence.reset(); stack.reset(); harmLp.reset();
        for (auto& f : cabF) f.reset();
        coneLp.reset(); coneBp.reset();
        for (float& v : cabBuf) v = 0.0f;
        cabW = 0; sagEnv = 0.0f;
        duck = duckT = 1.0f;
    }

    // Per block: coefficients are worked out again only when something moved. snap: no glides.
    void update(const AmpKnobs& k, bool snap)
    {
        bool voiceChanged = snap;
        if (snap) { voice = k.voice; cab = -1; }
        else if (k.voice != voice || k.cab != cab)
        {
            duckT = 0.0f;
            if (duck <= 0.0f) { voiceChanged = k.voice != voice; voice = k.voice; }
        }
        const bool silent = !snap && duck <= 0.0f;
        const VoiceDef& vd = kVoices[voice];
        if (voiceChanged)
        {
            tube1.t.set(vd.asym1); tubeX.t.set(0.25f); tube2.t.set(vd.asym2); tubeP.t.set(vd.powerAsym);
            lp1.set(vd.stageLpHz, sr2);
            makeup = dbToGain(vd.makeupDb);
        }

        // Tone stack.
        if (voiceChanged || k.bass != tsB || k.mid != tsM || k.treb != tsT)
        {
            tsB = k.bass; tsM = k.mid; tsT = k.treb;
            stack.set(vd.stack, (double)tsT, (double)tsM, audioTaper((double)tsB), (double)sr2);
        }

        // Gain and Bright: the bright cap passes treble around the volume pot, so its boost is
        // biggest with the volume low and gone at full.
        const float gainDb = vd.gainLoDb + (vd.gainHiDb - vd.gainLoDb) * k.gain;
        gainT = dbToGain(gainDb);
        postT = 1.0f / std::pow(gainT, 0.6f);
        leadT = vd.leadHiDb > 0.0f ? dbToGain(vd.leadLoDb + (vd.leadHiDb - vd.leadLoDb) * k.gain) : 1.0f;
        aaT = voice >= kTweed ? 1.0f : mpc::dsp::clamp((k.gain - 0.7f) / 0.15f, 0.0f, 1.0f);
        if (voiceChanged || k.gain != brG || k.bright != brOn)
        {
            brG = k.gain; brOn = k.bright;
            const float boost = k.bright > 0.0f ? k.bright * 9.0f * std::pow(1.0f - std::min(1.0f, k.gain), 1.3f) : 0.0f;
            bright.setCoeffs(BiquadCoeffs::highShelf(sr, 2200.0f, 0.7f, boost));
            bright2.setCoeffs(BiquadCoeffs::highShelf(sr2, 2200.0f, 0.7f, boost));
        }

        // Chime.
        if (voiceChanged || k.chime != chimeSet)
        {
            chimeSet = k.chime;
            presence.setCoeffs(BiquadCoeffs::peak(sr2, vd.presenceHz, 0.8f, 7.0f * k.chime));
            shimAmt = 0.9f * k.chime * k.chime;
        }

        // Power stage.
        pDriveT = dbToGain(-12.0f + 24.0f * k.master);
        pCompT = 1.0f / std::pow(pDriveT, 0.7f);
        if (vd.outDb != 0.0f) pCompT *= dbToGain(vd.outDb);
        sagK = k.sag * vd.sagScale * 3.0f;
        coneT = k.cone;

        // Cabinet.
        if (snap || (silent && k.cab != cab)) { cab = k.cab; cabMic = -1.0f; }
        if (k.mic != cabMic || k.distCm != cabDist)
        {
            cabMic = k.mic; cabDist = k.distCm;
            if (cab != kDirect) setCab();
        }
        if (voice == k.voice && cab == k.cab) duckT = 1.0f;

        if (snap)
        {
            gain.v = gainT; post.v = postT; pDrive.v = pDriveT; pComp.v = pCompT; lead.v = leadT; cone.v = coneT;
        }
    }

    // x: the guitar at the base rate. pedal: the Boost's output at the 2x rate (2n samples), or null when it is off;
    // pmix fades between the two. trem: one step per sample, or null. out: the amp's sound, n samples.
    void process(const float* x, const float* pedal, const float* pmix, const TremStep* trem, bool harmonic,
                 const HalfbandTaps& hb, float* out, int n)
    {
        // The three kinds of amp are compiled separately, so the plain one does not pay for what it does not use.
        if (kVoices[voice].leadHiDb > 0.0f) run<true, true>(x, pedal, pmix, trem, harmonic, hb, out, n);
        else if (aaT > 0.0f)                run<false, true>(x, pedal, pmix, trem, harmonic, hb, out, n);
        else                                run<false, false>(x, pedal, pmix, trem, harmonic, hb, out, n);
    }

private:
    template <bool hasLead, bool kSmooth>
    void run(const float* x, const float* pedal, const float* pmix, const TremStep* trem, bool harmonic,
             const HalfbandTaps& hb, float* out, int n)
    {
        const bool cabOn = cab != kDirect;
        const bool coneOn = coneT > 0.0f || cone.v > 1.0e-4f;
        const float pre1 = kVoices[voice].pre1;
        for (int j = 0; j < n; ++j)
        {
            float u[2];
            up.process(bright.process(x[j]), hb, u[0], u[1]);
            if (pedal)
                for (int i = 0; i < 2; ++i) u[i] += pmix[j] * (bright2.process(pedal[2 * j + i]) - u[i]);

            const float g = gain.step(gainT, glide), po = post.step(postT, glide);
            const float pd = pDrive.step(pDriveT, glide), pc = pComp.step(pCompT, glide);
            const float lg = hasLead ? lead.step(leadT, glide) : 1.0f;
            float p[2];
            for (int i = 0; i < 2; ++i) p[i] = ampSample<hasLead, kSmooth>(pre1 * u[i], lg, g, po, pd, pc);
            float a = down.process(p[0], p[1], hb);

            if (trem)
            {
                if (harmonic)
                {
                    // Lows and highs swell in opposite phase: the level barely moves, the tone swirls.
                    const float lo = harmLp.process(a), hi = a - lo;
                    a = lo * trem[j].a + hi * trem[j].b;
                }
                else a *= trem[j].a;
            }
            if (coneOn) a = coneBreakup(a, cone.step(coneT, glide));
            if (cabOn) a = cabinet(a);
            if (duck != duckT) duck = duck < duckT ? std::min(duckT, duck + duckStep) : std::max(duckT, duck - duckStep);
            out[j] = a * duck * duck * (3.0f - 2.0f * duck);
        }
    }

    // ---- one oversampled sample through the amp ----
    template <bool hasLead, bool kSmooth>
    float ampSample(float u, float leadG, float g, float po, float pdrive, float pcomp)
    {
        float s = tube1.process<kSmooth>(u, aaT);
        s = dc1.process(lp1.process(s));
        if (hasLead) s = lpX.process(tubeX.process<true>(hpX.process(s) * leadG, 1.0f));
        s = tube2.process<kSmooth>(s * g, aaT) * po;
        s = dc2.process(s);
        s = stack.process(s) * makeup;

        // Chime: the presence peak, then the shimmer - the squared upper mids add a second harmonic
        // that grows with level (DC removed after the power stage).
        s = presence.process(s);
        const float h = shimHp.process(s);
        s += shimAmt * h * h;

        // Power stage on a sagging rail: the rail drops as the output gets loud, so the stage
        // compresses and clips earlier, then recovers over a couple of hundred ms (the bloom).
        const float invRail = 1.0f + sagK * sagEnv;
        float y = tubeP.process<kSmooth>(pdrive * s * invRail, aaT) / invRail;
        const float ay = std::fabs(y);
        sagEnv += (ay > sagEnv ? sagAtt : sagRel) * (ay - sagEnv);
        return dcP.process(y * pcomp);
    }

    // Cone: a paper cone that runs out of travel. Only the lows and mids move it far, so what it cannot
    // follow is taken from them, and comes back as a papery rasp in the upper mids. Quiet playing passes.
    float coneBreakup(float x, float amt)
    {
        const float m = coneLp.process(x);
        constexpr float k = 5.0f;
        const float lost = m - fastTanh(k * m + 0.5f * k * k * m * m * 0.4f) * (1.0f / k);
        return x - 0.6f * amt * lost + 4.0f * amt * coneBp.process(lost);
    }

    float cabinet(float x)
    {
        // Floor bounce and (open backs) the wall behind: two short reflections that comb the sound
        // more as the mic moves back.
        cabBuf[cabW] = x;
        const float y = x + floorLevel * readCab(floorDelay) + backLevel * readCab(backDelay);
        cabW = (cabW + 1) & (kCabDelaySize - 1);
        float s = y;
        for (auto& f : cabF) s = f.process(s);
        return s * cabGain;
    }
    float readCab(float d) const
    {
        const float rp = (float)cabW - d;
        const int i0 = (int)std::floor(rp);
        const float fr = rp - (float)i0;
        const float a = cabBuf[i0 & (kCabDelaySize - 1)], b = cabBuf[(i0 + 1) & (kCabDelaySize - 1)];
        return a + fr * (b - a);
    }

    void setCab()
    {
        using mpc::dsp::clamp;
        const CabDef& c = kCabs[cab];
        const float m = cabMic;                    // 0 centre .. 1 edge
        const float dm = cabDist * 0.01f;          // metres
        const float close = 1.0f - clamp((cabDist - 2.0f) / 48.0f, 0.0f, 1.0f);   // 1 at 2 cm, 0 past 50 cm

        // Mic: on the dust cap (centre) the presence peak is strong and the top extends; towards the
        // edge of the cone it fades, the top closes in and the low mids fill out.
        const float presDb = c.presDb * (1.4f - 1.1f * m);
        const float presHz = c.presHz * (1.2f - 0.4f * m);
        const float lpHz = c.lpHz * (1.25f - 0.6f * m) * (1.0f - 0.15f * (1.0f - close));
        const float lowDb = c.lowDb + 2.0f * m;
        const float proxDb = 7.0f * close * close;    // proximity effect: a directional mic up close

        cabF[0].setCoeffs(BiquadCoeffs::highpass(sr, c.hpHz, c.hpQ));
        cabF[1].setCoeffs(BiquadCoeffs::lowShelf(sr, 220.0f, 0.7f, proxDb));
        cabF[2].setCoeffs(BiquadCoeffs::peak(sr, c.lowHz, 0.8f, lowDb));
        cabF[3].setCoeffs(BiquadCoeffs::peak(sr, c.midHz, c.midQ, c.midDb));
        cabF[4].setCoeffs(BiquadCoeffs::peak(sr, presHz, c.presQ, presDb));
        cabF[5].setCoeffs(BiquadCoeffs::lowpass(sr, lpHz, 0.7f));
        cabF[6].setCoeffs(BiquadCoeffs::lowpass(sr, lpHz * 1.15f, 1.1f));
        cabF[7].setCoeffs(BiquadCoeffs::lowpass(sr, std::fmin(lpHz * 1.4f, 0.45f * sr), 0.6f));

        // Floor bounce: mic 0.6 m above the floor. Path difference and level from the geometry.
        const float h2 = 1.2f;
        const float path = std::sqrt(dm * dm + h2 * h2);
        floorDelay = clamp((path - dm) / 343.0f * sr, 1.0f, (float)kCabDelaySize - 4.0f);
        floorLevel = 0.6f * dm / path;
        // Open back: the wall behind the amp, about 4 ms further, louder in the room mix.
        backDelay = clamp((0.0042f + 0.002f * dm) * sr, 1.0f, (float)kCabDelaySize - 4.0f);
        backLevel = c.backLevel * (0.35f + 0.65f * clamp(dm * 2.0f, 0.0f, 1.0f));
        cabGain = 1.0f / (1.0f + 0.5f * (floorLevel + backLevel)) / dbToGain(0.5f * proxDb);
    }
};

} // namespace bw

#endif // BREAKWATER_AMP_CHANNEL_H
