// jf_slot.h - one Jellyfish slot: every modulation engine, run one at a time.
// By Groundswell. MIT licence.
//
// A slot turns a stereo input into   effect = dryC * input + wet   (per channel). dryC is the engine's own
// dry blend (0.7 for a flanger or phaser, whose notches need it; 0 for vibrato, tremolo or the shifter),
// wet is everything the engine adds. Keeping the two apart lets the plugin crossfade slot A to slot B
// equal-power on the wet and equal-gain on the dry, so Morph never bumps the level.
//
// Control values (delay times, allpass coefficients, gains, windows) are computed once per tick (<= 16
// samples) at the tick's END and ramped linearly per sample, so every movement is click-free and there is
// no sin/cos/exp/tan per sample: LFOs read a sine table, exponentials and tangents run per tick.
//
// Engines (all stereo; R's LFOs are offset by Spread unless noted; with several voices or taps 120/180 deg
// apart, Spread is a fraction of that spacing, so 180 deg always gives the most different L and R):
//   Chorus     1-3 voices on one delay line per channel, rounded-triangle LFOs 120/180 deg apart, 7 ms
//              centre, up to +-4 ms sweep. Mode = 1, 2 or 3 voices, or "3 Deep" (8 ms, +-6 ms).
//   Dimension  the four-button studio ensemble: one slow triangle LFO moving L and R delays in anti-phase,
//              each wet cross-fed into the other side inverted. Mode = button 1-4 (fixed rate, depth and
//              width). Rate and Feedback are not used; Depth trims the mode (50 % = as designed); Spread
//              is not used.
//   Ensemble   the 70s string-machine shimmer: three voices 120 deg apart, each swept by a slow and a fast
//              sine together. Mode: Classic, Slow, Shimmer, Wide.
//   Flanger    one swept tap, exponential sweep 0.1-10 ms (uniform in octaves), +-feedback. Mode: polarity
//              and LFO shape.
//   Thru-Zero  the dry path is delayed by D0 and the wet sweeps 0..2*D0, so the wet crosses the dry: with
//              negative polarity they cancel completely at the crossing.
//   Barber Flg three taps sweeping in one direction forever, 120 deg apart, each faded in and out by a
//              raised-cosine window (the windows always sum to one), so the notches rise (or fall)
//              endlessly. Mode: Up, Down, Up -, Down -.
//   Phaser     4/6/8/12 first-order allpass stages swept together, with feedback. N stages = N/2 notches.
//   Barber Phs three 6- or 10-stage allpass chains sweeping one way, overlapped with the same windows.
//   Vibrato    a single swept tap, no dry. Mode: Sine, Triangle, Drift (smooth random), Trill.
//   Tremolo    gain modulation. Mode: Sine, Triangle, Square (softened), Ramp.
//   Auto-Pan   equal-power balance modulation (Spread not used: the two sides are already opposite).
//   Freq Shift Hilbert pair -> complex oscillator. Shift = Rate x 100^Depth (Depth 0 % = Rate, 100 % =
//              100 x Rate). Mode: Up, Down, Split (L up, R down), Ring. With feedback: endless spirals.

#ifndef JF_SLOT_H
#define JF_SLOT_H

#include "jf_dsp.h"

namespace jf {

enum Engine
{
    kOff = 0, kChorus, kDimension, kEnsemble, kFlanger, kThruZero, kBarberFlange, kPhaser, kBarberPhase,
    kVibrato, kTremolo, kAutoPan, kFreqShift, kNumEngines
};

// What the plugin hands a slot every tick.
struct SlotCtl
{
    int    engine = kChorus;
    int    mode = 1;            // 1..4
    float  rateHz = 1.0f;       // effective LFO rate (free)
    bool   locked = false;      // phase-locked to the song
    double lockPhase = 0.0;     // master phase (cycles) the song implies at the END of this tick
    float  depth = 0.5f;        // 0..1 effective (Depth x Intensity x Pulse x Follow)
    float  amount = 1.0f;       // Freq Shift only: Pulse/Follow scale the wet instead of the shift
    float  shiftDepth = 0.5f;   // Freq Shift: the Depth knob x Intensity (sets the shift multiplier)
    float  feedback = 0.0f;     // -1..1
    float  spread = 0.25f;      // R phase offset, cycles (0..0.5)
    float  crossFb = 0.0f;      // 0..1
    float  tentacles = 0.0f;    // 0..1
};

class Slot
{
public:
    float dryC = 1.0f;     // engine dry blend for this sample (ramped through the engine fade)
    int   engine = kOff;   // the engine actually running
    int   mode = 1;

    void prepare(double sampleRate, uint32_t seed)
    {
        sr = (float)sampleRate;
        const int len = (int)(0.018 * sampleRate) + 8;
        for (int c = 0; c < 2; ++c) { line[c].prepare(len); dry[c].prepare(len); }
        maxD = (float)(line[0].size() - 4);
        for (int c = 0; c < 2; ++c)
            for (int v = 0; v < 3; ++v)
                for (int k = 0; k < 3; ++k) tent[c][v][k].seed(seed + 977u * (uint32_t)(c * 9 + v * 3 + k) + 13u);
        noise.seed(seed ^ 0x5bd1e995u);
        fadeStep = 1.0f / (0.012f * sr);
        vEnvRel = std::exp(-1.0f / (0.15f * sr));
        reset();
    }

    void reset()
    {
        clearState();
        phase = 0.0; fastPhase = 0.0;
        engine = kOff; mode = 1; fade = 0.0f; dryC = 1.0f;
        for (int c = 0; c < 2; ++c) for (int v = 0; v < 3; ++v) for (int k = 0; k < 3; ++k) tent[c][v][k].reset();
        first = true;
    }

    // Clears audio memory (delay lines, filters). Used when the engine changes and when a dormant slot
    // wakes up; its output is faded in from zero afterwards, so a clear never clicks.
    void clearState()
    {
        for (int c = 0; c < 2; ++c)
        {
            line[c].clear(); dry[c].clear();
            fbOut[c] = 0.0f;
            hil[c].reset();
            for (int k = 0; k < 3; ++k) for (int s = 0; s < 12; ++s) ap[c][k][s].reset();
            vlp[c].reset(); zohPh[c] = 0.0f; zohHeld[c] = 0.0f; vEnv = 0.0f;
            rndFrom[c] = rndTo[c] = 0.0f;
        }
        tone.reset();
        first = true;
    }

    void setTone(float t) { tone.set(t, sr); }
    void setVintage(float v)
    {
        vintage = v;
        vintageC = onePoleCoef(16000.0f - 11500.0f * v, sr);
        zohRatio = 1.0f / (1.0f + 1.6f * v);
    }

    // A slot that slept (Morph had faded it out) wakes up empty and silent, waits for its delay lines to
    // fill, then fades in: the wet never starts with a step.
    void wake() { clearState(); if (engine != kOff) fade = -kWait; }

    // Is the slot doing anything audible (engine running or fading)?
    bool active() const { return engine != kOff || fade > 0.0f; }

    // ---------------------------------------------------------------------------------------------------
    // Control tick: advance phases, compute this tick's end targets and set the per-sample ramps.
    // n = samples in this tick.
    // ---------------------------------------------------------------------------------------------------
    void tick(const SlotCtl& ctl, int n)
    {
        const float invN = 1.0f / (float)n;
        const float tickSec = (float)n / sr;

        // Engine / mode change: fade out, switch, fade in (12 ms each way).
        target = ctl.engine; targetMode = ctl.mode;
        if (engine == kOff && fade <= 0.0f && target != kOff) { switchEngine(); }

        // Master phase.
        float rate = ctl.rateHz;
        if (engine == kDimension) rate = dimRate[mode - 1];
        const double inc = (double)rate * (double)n / (double)sr;
        double next = phase + inc;
        if (ctl.locked && engine != kDimension)
        {
            double err = (ctl.lockPhase - next);
            err -= std::floor(err + 0.5);
            next += first ? err : 0.25 * err;         // glide onto the song's phase (a few ms)
        }
        phase = next - std::floor(next);
        fastPhase = frac(fastPhase + (double)std::min(rate * ensFastRatio(), 9.0f) * (double)n / (double)sr);

        // Tentacles (smooth random per voice): phase wobble, depth wobble, delay-centre wobble.
        const float ta = ctl.tentacles;
        for (int c = 0; c < 2; ++c)
            for (int v = 0; v < 3; ++v)
            {
                tp[c][v] = ta * 0.12f * tent[c][v][0].tick(tickSec);
                td[c][v] = 1.0f + ta * 0.5f * tent[c][v][1].tick(tickSec);
                tc[c][v] = ta * tent[c][v][2].tick(tickSec);
            }

        fbAmt = ctl.feedback; xfb = ctl.crossFb;
        spreadR.to(ctl.spread, invN);
        const float spread = ctl.spread;
        const float depth = ctl.depth;
        const float msS = 0.001f * sr;

        switch (engine)
        {
            case kChorus:
            {
                const int nv = mode < 1 ? 1 : (mode > 3 ? 3 : mode);
                const float span = (mode == 4) ? 6.0f : 4.0f;          // mode 4 "3 Deep": half as deep again
                for (int c = 0; c < 2; ++c)
                    for (int v = 0; v < nv; ++v)
                    {
                        const float ph = (float)phase + (float)v / (float)nv + (c ? spread / (float)nv : 0.0f) + tp[c][v];
                        const float a = clampv(depth * td[c][v], 0.0f, 1.0f) * span;
                        const float d = ((mode == 4 ? 8.0f : 7.0f) + tc[c][v] + a * shapeAt(kRoundTri, ph)) * msS;
                        setD(c, v, d, invN);
                    }
                break;
            }
            case kDimension:
            {
                const int m = mode - 1;
                const float a = dimDepth[m] * clampv(depth * 2.0f, 0.0f, 2.0f);
                for (int c = 0; c < 2; ++c)
                {
                    const float l = shapeAt(kRoundTri, (float)phase + tp[c][0]);
                    const float d = (6.0f + (c ? -a : a) * l * clampv(td[c][0], 0.0f, 2.0f)) * msS;
                    setD(c, 0, d, invN);
                }
                break;
            }
            case kEnsemble:
            {
                float slowA = 1.6f, fastA = 0.35f;
                if (mode == 2) { slowA = 2.4f; fastA = 0.0f; }
                else if (mode == 3) { slowA = 0.8f; fastA = 0.6f; }
                for (int c = 0; c < 2; ++c)
                    for (int v = 0; v < 3; ++v)
                    {
                        const float off = (float)v / 3.0f + (c ? spread : 0.0f) + tp[c][v];
                        const float dd = clampv(depth * td[c][v], 0.0f, 1.0f) * 1.4f;
                        const float m = slowA * sinCyc((float)phase + off) + fastA * sinCyc((float)fastPhase + off);
                        setD(c, v, (5.5f + 0.6f * tc[c][v] + dd * m) * msS, invN);
                    }
                break;
            }
            case kFlanger:
            case kThruZero:
            case kVibrato:
            {
                const bool tri = (engine != kVibrato) ? (mode >= 3) : (mode == 2);
                for (int c = 0; c < 2; ++c)
                {
                    const float ph = (float)phase + (c ? spread : 0.0f) + tp[c][0];
                    float l;
                    if (engine == kVibrato && mode == 3) l = driftValue(c, ph);
                    else if (engine == kVibrato && mode == 4) l = shapeAt(kSoftSquare, ph);
                    else l = shapeAt(tri ? kTri : kSine, ph);
                    const float dp = clampv(depth * td[c][0], 0.0f, 1.0f);
                    float d;
                    if (engine == kFlanger)       d = 1.0f * std::exp2(0.5f * 6.6f * dp * l) * msS;
                    else if (engine == kThruZero) { const float d0 = (0.4f + 4.6f * clampv(depth, 0.0f, 1.0f)) * msS;
                                                    if (c == 0) tzDry.to(d0, invN);
                                                    d = d0 * (1.0f + dp * l); }
                    else                          { const float a = dp * 5.0f; d = (a + 0.25f + a * l) * msS; }
                    setD(c, 0, d, invN);
                }
                break;
            }
            case kBarberFlange:
            {
                const bool up = (mode == 1 || mode == 3);
                const float dlo = 0.12f, dhi = std::min(dlo * std::exp2(2.0f + 5.0f * clampv(depth, 0.0f, 1.0f)), 14.0f);
                for (int c = 0; c < 2; ++c)
                    for (int k = 0; k < 3; ++k)
                    {
                        const float ph = fracf((float)phase + (float)k / 3.0f + (c ? spread / 3.0f : 0.0f) + tp[c][0]);
                        const float u = up ? ph : 1.0f - ph;
                        const float d = dhi * std::pow(dlo / dhi, u) * msS;   // up: long -> short = notches rise
                        const float w = (0.5f - 0.5f * cosCyc(ph)) * (2.0f / 3.0f);
                        const bool wrapped = ph < lastPh[c][k];
                        lastPh[c][k] = ph;
                        if (wrapped || first) { dl[c][k].snap(clampD(d)); win[c][k].snap(w); }
                        else { dl[c][k].to(clampD(d), invN); win[c][k].to(w, invN); }
                    }
                break;
            }
            case kPhaser:
            {
                for (int c = 0; c < 2; ++c)
                {
                    const float ph = (float)phase + (c ? spread : 0.0f) + tp[c][0];
                    const float dp = clampv(depth * td[c][0], 0.0f, 1.0f);
                    const float f = 700.0f * std::exp2(3.3f * dp * sinCyc(ph));
                    setC(c, 0, ap1Coef(f, sr), invN);
                }
                break;
            }
            case kBarberPhase:
            {
                const bool up = (mode == 1 || mode == 3);
                const float flo = 50.0f, oct = 3.0f + 5.0f * clampv(depth, 0.0f, 1.0f);
                for (int c = 0; c < 2; ++c)
                    for (int k = 0; k < 3; ++k)
                    {
                        const float ph = fracf((float)phase + (float)k / 3.0f + (c ? spread / 3.0f : 0.0f) + tp[c][0]);
                        const float u = up ? ph : 1.0f - ph;
                        const float f = std::min(flo * std::exp2(oct * u), 0.42f * sr);
                        const float w = (0.5f - 0.5f * cosCyc(ph)) * (2.0f / 3.0f);
                        const bool wrapped = ph < lastPh[c][k];
                        lastPh[c][k] = ph;
                        const float cf = ap1Coef(f, sr);
                        if (wrapped || first) { apc[c][k].snap(cf); win[c][k].snap(w); }
                        else { apc[c][k].to(cf, invN); win[c][k].to(w, invN); }
                    }
                break;
            }
            case kTremolo:
            case kAutoPan:
            {
                static const int shapes[4] = {kSine, kTri, kSoftSquare, kRampDown};
                const int sh = shapes[clampv(mode, 1, 4) - 1];
                if (engine == kTremolo)
                {
                    for (int c = 0; c < 2; ++c)
                    {
                        const float s = shapeAt(sh, (float)phase + (c ? spread : 0.0f) + tp[c][0]);
                        const float dp = clampv(depth * td[c][0], 0.0f, 1.0f);
                        setG(c, 1.0f - dp * (0.5f - 0.5f * s), invN);
                    }
                }
                else
                {
                    const float s = shapeAt(sh, (float)phase + tp[0][0]);
                    const float p = clampv(depth * td[0][0], 0.0f, 1.0f) * s;      // -1 (left) .. 1 (right)
                    setG(0, 1.41421356f * cosCyc((p + 1.0f) * 0.125f), invN);
                    setG(1, 1.41421356f * sinCyc((p + 1.0f) * 0.125f), invN);
                }
                break;
            }
            case kFreqShift:
            {
                const float mul = std::pow(100.0f, clampv(ctl.shiftDepth, 0.0f, 1.0f));
                for (int c = 0; c < 2; ++c)
                {
                    const float hz = std::min(ctl.rateHz * mul * (1.0f + 0.1f * tc[c][0]), 0.25f * sr);
                    oscInc[c] = (double)hz / (double)sr;
                }
                ampR.to(ctl.amount, invN);
                break;
            }
            default: break;
        }
        if (engine != kFreqShift) ampR.to(1.0f, invN);
        first = false;
    }

    // ---------------------------------------------------------------------------------------------------
    // Per sample. In: x[2]. Out: wet[2]; dryC is set for this sample.
    // ---------------------------------------------------------------------------------------------------
    inline void process(const float* x, float* wet)
    {
        // engine fade
        if (target != engine || targetMode != mode)
        {
            fade -= fadeStep;
            if (fade <= 0.0f) { fade = 0.0f; switchEngine(); }
        }
        else if (fade < 1.0f && engine != kOff) { fade = std::min(1.0f, fade + fadeStep); }
        const float fe = fade > 0.0f ? fade : 0.0f;   // negative = waiting for the delay lines to fill

        float ed = 1.0f;
        wet[0] = wet[1] = 0.0f;
        const float fbIn0 = (1.0f - xfb) * fbOut[0] + xfb * fbOut[1];
        const float fbIn1 = (1.0f - xfb) * fbOut[1] + xfb * fbOut[0];
        const float fbIn[2] = {fbIn0, fbIn1};

        switch (engine)
        {
            case kChorus:
            {
                const int nv = mode < 1 ? 1 : (mode > 3 ? 3 : mode);
                static const float gains[3] = {0.72f, 0.92f, 1.06f};
                const float inv = 1.0f / (float)nv;
                for (int c = 0; c < 2; ++c)
                {
                    line[c].write(x[c] + satf(0.9f * fbAmt * fbIn[c]));
                    float s = 0.0f;
                    for (int v = 0; v < nv; ++v) s += line[c].readHerm(dl[c][v].next());
                    const float t = tone.process(c, s * inv);
                    fbOut[c] = t;
                    wet[c] = t * gains[nv - 1];
                }
                ed = 0.72f;
                break;
            }
            case kDimension:
            {
                const int m = mode - 1;
                const float k = dimCross[m];
                for (int c = 0; c < 2; ++c) line[c].write(x[c]);
                const float tl = line[0].readHerm(dl[0][0].next());
                const float tr = line[1].readHerm(dl[1][0].next());
                wet[0] = tone.process(0, tl - k * tr) * 0.62f;
                wet[1] = tone.process(1, tr - k * tl) * 0.62f;
                ed = 0.8f;
                break;
            }
            case kEnsemble:
            {
                float v[2][3];
                for (int c = 0; c < 2; ++c)
                {
                    line[c].write(x[c] + satf(0.7f * fbAmt * fbIn[c]));
                    for (int i = 0; i < 3; ++i) v[c][i] = line[c].readHerm(dl[c][i].next());
                    fbOut[c] = v[c][1];
                }
                float l, r;
                if (mode == 4) { l = 0.85f * v[0][0] + 0.35f * v[0][1]; r = 0.85f * v[1][2] + 0.35f * v[1][1]; }
                else { l = 0.62f * v[0][0] + 0.45f * v[0][1] + 0.2f * v[0][2]; r = 0.2f * v[1][0] + 0.45f * v[1][1] + 0.62f * v[1][2]; }
                wet[0] = tone.process(0, l) * 1.04f;
                wet[1] = tone.process(1, r) * 1.04f;
                ed = 0.65f;
                break;
            }
            case kFlanger:
            {
                const float pol = (mode == 2 || mode == 4) ? -1.0f : 1.0f;
                for (int c = 0; c < 2; ++c)
                {
                    line[c].write(x[c] + satf(0.92f * fbAmt * fbIn[c]));
                    const float t = tone.process(c, line[c].readHerm(dl[c][0].next()));
                    fbOut[c] = t;
                    wet[c] = pol * 0.7f * t;
                }
                ed = 0.7f;
                break;
            }
            case kThruZero:
            {
                const float pol = (mode == 1 || mode == 3) ? -1.0f : 1.0f;
                const float d0 = tzDry.next();
                for (int c = 0; c < 2; ++c)
                {
                    dry[c].write(x[c]);
                    line[c].write(x[c] + satf(0.85f * fbAmt * fbIn[c]));
                    const float t = tone.process(c, line[c].readHerm(dl[c][0].next()));
                    fbOut[c] = t;
                    wet[c] = 0.7f * (dry[c].readHerm(d0) + pol * t);
                }
                ed = 0.0f;
                break;
            }
            case kBarberFlange:
            {
                const float pol = (mode >= 3) ? -1.0f : 1.0f;
                for (int c = 0; c < 2; ++c)
                {
                    line[c].write(x[c] + satf(0.88f * fbAmt * fbIn[c]));
                    float s = 0.0f;
                    for (int k = 0; k < 3; ++k) s += win[c][k].next() * line[c].readHerm(dl[c][k].next());
                    const float t = tone.process(c, s);
                    fbOut[c] = t;
                    wet[c] = pol * 0.8f * t;
                }
                ed = 0.8f;
                break;
            }
            case kPhaser:
            {
                static const int stages[4] = {4, 6, 8, 12};
                const int ns = stages[clampv(mode, 1, 4) - 1];
                for (int c = 0; c < 2; ++c)
                {
                    const float a = apc[c][0].next();
                    float y = x[c] + satf(0.9f * fbAmt * fbIn[c]);
                    for (int s = 0; s < ns; ++s) y = ap[c][0][s].process(y, a);
                    const float t = tone.process(c, y);
                    fbOut[c] = t;
                    wet[c] = 0.6f * t;
                }
                ed = 0.6f;
                break;
            }
            case kBarberPhase:
            {
                const int ns = (mode <= 2) ? 6 : 10;
                for (int c = 0; c < 2; ++c)
                {
                    const float in = x[c] + satf(0.85f * fbAmt * fbIn[c]);
                    float s = 0.0f;
                    for (int k = 0; k < 3; ++k)
                    {
                        const float a = apc[c][k].next();
                        float y = in;
                        for (int i = 0; i < ns; ++i) y = ap[c][k][i].process(y, a);
                        s += win[c][k].next() * y;
                    }
                    const float t = tone.process(c, s);
                    fbOut[c] = t;
                    wet[c] = 0.56f * t;
                }
                ed = 0.56f;
                break;
            }
            case kVibrato:
            {
                for (int c = 0; c < 2; ++c)
                {
                    line[c].write(x[c]);
                    wet[c] = tone.process(c, line[c].readHerm(dl[c][0].next()));
                }
                ed = 0.0f;
                break;
            }
            case kTremolo:
            case kAutoPan:
            {
                for (int c = 0; c < 2; ++c) wet[c] = tone.process(c, x[c]) * gR[c].next();
                ed = 0.0f;
                break;
            }
            case kFreqShift:
            {
                const float sp = spreadR.next();
                const float amp = ampR.next();
                for (int c = 0; c < 2; ++c)
                {
                    const float in = x[c] + satf(0.9f * fbAmt * fbIn[c]);
                    float re, im;
                    hil[c].process(in, re, im);
                    const float ph = (float)osc[c] + (c ? sp : 0.0f);
                    const float co = cosCyc(ph), si = sinCyc(ph);
                    float sgn;
                    if (mode == 1) sgn = 1.0f; else if (mode == 2) sgn = -1.0f;
                    else if (mode == 3) sgn = c ? -1.0f : 1.0f; else sgn = 0.0f;
                    float y = re * co + sgn * im * si;
                    if (mode == 4) y *= 1.41421356f;
                    osc[c] += oscInc[c];
                    if (osc[c] >= 1.0) osc[c] -= 1.0;
                    const float t = tone.process(c, y);
                    fbOut[c] = t;
                    wet[c] = t * amp;
                }
                ed = 0.0f;
                break;
            }
            default:
                break;
        }
        if (engine != kFreqShift) { spreadR.next(); ampR.next(); }

        // Vintage: a touch of compander saturation, clock-ish sample-and-hold grit, darkening and hiss.
        if (vintage > 0.001f && engine != kOff)
        {
            // The hiss breathes with the signal like a compander chip's: gone in silence.
            const float a = std::max(std::fabs(x[0]), std::fabs(x[1]));
            vEnv = a > vEnv ? a : vEnv * vEnvRel;
            const float hiss = vintage * 0.0011f * std::min(1.0f, 8.0f * vEnv);
            for (int c = 0; c < 2; ++c)
            {
                float y = wet[c];
                y += vintage * (satf(1.4f * y) * (1.0f / 1.4f) - y);
                zohPh[c] += zohRatio;
                if (zohPh[c] >= 1.0f) { zohPh[c] -= 1.0f; zohHeld[c] = y; }
                y = vlp[c].lp(zohHeld[c], vintageC);
                y += hiss * noise.bi();
                wet[c] = y;
            }
        }

        dryC = 1.0f + fe * (ed - 1.0f);
        wet[0] *= fe; wet[1] *= fe;
    }

    // Display helper: the Freq Shift amount for a given rate / depth.
    static float shiftHz(float rateHz, float depth) { return rateHz * std::pow(100.0f, clampv(depth, 0.0f, 1.0f)); }

private:
    float sr = 44100.0f, maxD = 1000.0f;
    int target = kOff, targetMode = 1;
    float fade = 0.0f, fadeStep = 0.002f;
    static constexpr float kWait = 1.5f;   // x 12 ms = 18 ms of silence before a fade-in (longest delay 15 ms)
    double phase = 0.0, fastPhase = 0.0;
    bool first = true;

    Line line[2], dry[2];
    Ramp dl[2][3], win[2][3], apc[2][3], gR[2], tzDry, spreadR, ampR;
    float lastPh[2][3] = {};
    AP1 ap[2][3][12];
    Hilbert hil[2];
    double osc[2] = {0.0, 0.0}, oscInc[2] = {0.0, 0.0};
    ToneFilter tone;
    float fbOut[2] = {0.0f, 0.0f}, fbAmt = 0.0f, xfb = 0.0f;
    Tentacle tent[2][3][3];
    float tp[2][3] = {}, td[2][3] = {}, tc[2][3] = {};
    float rndFrom[2] = {}, rndTo[2] = {}, rndLastPh[2] = {};
    Rng driftRng;

    float vintage = 0.0f, vintageC = 1.0f, zohRatio = 1.0f;
    float zohPh[2] = {}, zohHeld[2] = {}, vEnv = 0.0f, vEnvRel = 0.9998f;
    OnePole vlp[2];
    Rng noise;

    // Dimension buttons 1-4: LFO rate (Hz), sweep (ms), cross-feed (anti-phase width).
    static constexpr float dimRate[4]  = {0.25f, 0.25f, 0.40f, 0.55f};
    static constexpr float dimDepth[4] = {0.45f, 0.85f, 1.15f, 1.55f};
    static constexpr float dimCross[4] = {0.30f, 0.45f, 0.60f, 0.80f};

    float ensFastRatio() const { return engine == kEnsemble ? (mode == 3 ? 12.0f : 9.8f) : 0.0f; }

    float clampD(float d) const { return clampv(d, 2.0f, maxD); }   // Hermite needs 2 samples of history ahead
    void setD(int c, int v, float d, float invN)
    {
        d = clampD(d);
        if (first) dl[c][v].snap(d); else dl[c][v].to(d, invN);
    }
    void setC(int c, int k, float a, float invN) { if (first) apc[c][k].snap(a); else apc[c][k].to(a, invN); }
    void setG(int c, float g, float invN) { if (first) gR[c].snap(g); else gR[c].to(g, invN); }

    // Vibrato "Drift": a new random target every LFO cycle, glided with a raised cosine.
    float driftValue(int c, float ph)
    {
        ph = fracf(ph);
        if (ph < rndLastPh[c]) { rndFrom[c] = rndTo[c]; rndTo[c] = driftRng.bi(); }
        rndLastPh[c] = ph;
        const float w = 0.5f - 0.5f * cosCyc(0.5f * ph);
        return rndFrom[c] + (rndTo[c] - rndFrom[c]) * w;
    }

    void switchEngine()
    {
        if (engine != target || mode != targetMode) clearState();
        engine = target; mode = clampv(targetMode, 1, 4);
        first = true;
        fade = engine != kOff ? -kWait : 0.0f;
        if (engine == kThruZero) tzDry.snap(0.4f * 0.001f * sr);
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 3; ++k) lastPh[c][k] = 0.0f;
        osc[0] = osc[1] = 0.0;
        spreadR.snap(0.0f); ampR.snap(1.0f);
    }
};

} // namespace jf

#endif // JF_SLOT_H
