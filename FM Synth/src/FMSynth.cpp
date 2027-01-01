// FM Synth - a four-operator FM synthesizer for the MPC and grovr, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// Four operators, each a waveform with its own ratio, level and envelope, wired together by one of
// eight algorithms. An operator that reaches the output (a "carrier") is heard; one that feeds
// another (a "modulator") bends its phase, which is what makes the tone bright, metallic or hollow.
// Turning up a modulator's Level makes the sound brighter; its envelope makes that brightness move.
//
// SIGNAL FLOW (one note)
//
//   Op 4 (with Feedback) -> algorithm <- Op 3, Op 2
//                              |
//                              +-> Op 1 (always heard) and any other carriers
//   x1-4 unison layers, detuned and spread -> filter (own envelope) -> note level
//   all notes -> DC blocker -> Drive -> Chorus -> Delay -> Reverb -> Master -> out 1-2
//
// ALGORITHMS (">" = modulates, "," = both heard)
//   1 Stack   4>3>2>1             5 Pairs   2>1, 4>3
//   2 Merge   (3+4)>2>1           6 Fan     4>1, 4>2, 4>3
//   3 Branch  3>2>1, 4>1          7 Trio    1, 2, 4>3
//   4 Split   2>1, 4>3>1          8 Organ   1, 2, 3, 4
//
// CONTROL RATE: envelopes, LFO, pitch, filter coefficients and gains are worked out every 16 samples
// (kTick) and ramped in between, so the inner loop is only table lookups, multiplies and adds.
//
// ALIASING: each modulator's depth is limited so that the sidebands it makes stay below the top of
// the audible range. It only bites on high notes with high ratios.
//
// SHIFT moves every modulator up by whole multiples of its carrier's frequency. The pitch holds, because
// the carriers stay where they are and the new sidebands still fall on the same grid; the tone steps through
// related colours. "Shift By" adds movement on top, chosen as each note starts: how hard it is played, chance, or
// a cycle that takes the next step with every note and starts again when the song does. Few steps leap far, many steps
// walk. A shifted modulator also gets a least depth that lasts as long as its carrier, so that the colour is heard on
// gentle sounds and through the whole note, not only in the attack.
//
// MOD: two LFOs, a mod envelope, four matrix slots and the effects are the standard MODS, MATRIX and FX tabs of every
// Groundswell synth (framework/mpc_modfx.h). LFO 1 is also the vibrato that Wheel>Vib brings in.
//
// MPE: per-note bend; Press adds FM (and a little level), Slide moves the FM amount and the cutoff.
// Without MPE, channel aftertouch does what Press does.

#include "mpc_plugin.h"
#include "mpc_modfx.h"
#include "dsp/math.h"
#include "dsp/mpe.h"
#include "dsp/noise.h"
#include "dsp/smoother.h"
#include "dsp/svf.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace fmsynth {

using namespace mpc::dsp;

// ---------------------------------------------------------------------------------------------------
// Parameters. ORDER AND IDS ARE PERMANENT once anyone has a project: append, never insert.
// ---------------------------------------------------------------------------------------------------
enum ParamIndex
{
    pMaster = 0,                                    // dB; parameter 0, nudged by the MPC on load: harmless
    pDrive, pWidth, pBend,                          // output
    pAlgo, pFeedback, pFmAmount, pEnvTime,          // voice macros
    pPlayMode, pGlide, pUnison, pDetune,            // how notes play
    pOp0,                                           // 4 operators x 12 (OpSlot)
    pFilterType = pOp0 + 4 * 12, pCutoff, pReso, pFiltEnv,
    pFA, pFD, pFS, pFR,
    pPitchAmt, pPitchTime, pWheelVib, pWheelFm,
    pShift, pShiftBy, pShiftSteps,                  // 1.1
    MPC_MODFX_PARAMS(p),                            // 1.3: the standard modulation and effects
    kNumParams
};
enum ModSource { sOff = 0, sLfo1, sLfo2, sModEnv, sFiltEnv, sAmpEnv, sVelocity, sKey, sRandom, sWheel, sPressure, kNumSources };
enum ModDest
{
    dOff = 0, dPitch, dCutoff, dReso, dLevel, dPan, dChorus, dDelay, dReverb, dLfo1Rate, dLfo2Rate,
    dFm, dFeedback, dOp1, dOp2, dOp3, dOp4, dDetune, kNumDests
};
enum OpSlot { oRatio = 0, oFine, oMode, oFixed, oLevel, oVel, oKey, oWave, oA, oD, oS, oR, kOpSlots };
inline int op(int o, int slot) { return pOp0 + o * kOpSlots + slot; }

enum PlayMode { kPoly = 0, kMono, kLegato };
enum Wave { kSine = 0, kHalf, kFull, kPulse, kEven, kSquare, kNumWaves };
enum ShiftBy { kShiftKnob = 0, kShiftVelocity, kShiftRandom, kShiftCycle };
enum FilterType { kFiltOff = 0, kFiltLP, kFiltBP, kFiltHP };

// Frequency ratios: the whole numbers are harmonic; the others are the classic clangorous ones.
constexpr float kRatios[] = {0.25f, 0.5f, 0.71f, 0.78f, 1.0f, 1.41f, 1.5f, 1.73f, 2.0f, 2.45f, 2.82f, 3.0f, 3.14f, 3.46f,
                             4.0f, 4.24f, 4.71f, 5.0f, 5.19f, 6.0f, 6.28f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f,
                             14.0f, 15.0f, 16.0f};
constexpr int kNumRatios = (int)(sizeof(kRatios) / sizeof(kRatios[0]));

// ---------------------------------------------------------------------------------------------------
// Algorithms
// ---------------------------------------------------------------------------------------------------
constexpr int kNumAlgos = 8;
constexpr int kCarriers[kNumAlgos] = {1, 1, 1, 1, 1 | 4, 1 | 2 | 4, 1 | 2 | 4, 15};             // bit o = op o+1 is heard
constexpr int kTarget[kNumAlgos][4] = {{0, 0, 1, 2}, {0, 0, 1, 1}, {0, 0, 1, 0}, {0, 0, 0, 2},   // whom op o modulates
                                       {0, 0, 2, 2}, {0, 1, 2, 0}, {0, 1, 2, 2}, {0, 1, 2, 3}};
constexpr float kAlgoTrim[kNumAlgos] = {1.0f, 1.0f, 1.0f, 1.0f, 0.72f, 0.6f, 0.6f, 0.5f};

// ---------------------------------------------------------------------------------------------------
// Waveforms: 2048-point tables, no DC (a modulator with DC would shift the pitch of what it modulates)
// ---------------------------------------------------------------------------------------------------
constexpr int kTableBits = 11, kTableSize = 1 << kTableBits;
struct Tables
{
    float w[kNumWaves][kTableSize + 1];
    Tables()
    {
        for (int k = 0; k < kNumWaves; ++k)
        {
            double sum = 0.0;
            for (int i = 0; i < kTableSize; ++i)
            {
                const double x = (double)i / kTableSize, s = std::sin(6.283185307179586 * x);
                double y = s;
                if (k == kHalf)        y = s > 0.0 ? s : 0.0;                                       // half sine: adds even harmonics
                else if (k == kFull)   y = std::fabs(s);                                            // rectified: an octave up, buzzy
                else if (k == kPulse)  y = x < 0.5 ? s * s : 0.0;                                   // narrow bump: reedy
                else if (k == kEven)   y = x < 0.5 ? std::sin(12.566370614359172 * x) : 0.0;        // one fast cycle, then rest
                else if (k == kSquare) y = std::tanh(4.0 * s);                                      // soft square: hollow
                w[k][i] = (float)y; sum += y;
            }
            const float dc = (float)(sum / kTableSize);
            float peak = 1e-6f;
            for (int i = 0; i < kTableSize; ++i) { w[k][i] -= dc; peak = std::fmax(peak, std::fabs(w[k][i])); }
            for (int i = 0; i < kTableSize; ++i) w[k][i] /= peak;
            w[k][kTableSize] = w[k][0];
        }
    }
};
inline const Tables& tables() { static const Tables t; return t; }   // built by the constructor, off the audio thread

// Phase is a 32-bit counter (one cycle = 2^32) so it wraps for free. pm is in cycles, up to +-127.
inline uint32_t pmToPhase(float pm) { return (uint32_t)(int32_t)(pm * 16777216.0f) << 8; }
inline float look(const float* t, uint32_t ph)
{
    const uint32_t i = ph >> (32 - kTableBits);
    const float f = (float)(ph & ((1u << (32 - kTableBits)) - 1)) * (1.0f / (float)(1u << (32 - kTableBits)));
    return t[i] + f * (t[i + 1] - t[i]);
}

// ---------------------------------------------------------------------------------------------------
// Envelopes: run once per tick. The coefficients are shared by every note, so they are computed once.
// ---------------------------------------------------------------------------------------------------
constexpr int kTick = 16;

struct EnvShape
{
    float a = 0, aB = 1.3f, d = 0, dB = 0, s = 1, r = 0, rB = 0;
    float key[4] = {-1, -1, -1, -1}, keyRate = 0;

    void set(float aMs, float dMs, float sus, float rMs, float tickRate)
    {
        if (key[0] == aMs && key[1] == dMs && key[2] == sus && key[3] == rMs && keyRate == tickRate) return;
        key[0] = aMs; key[1] = dMs; key[2] = sus; key[3] = rMs; keyRate = tickRate;
        s = sus;
        a = coef(aMs, 0.3f, tickRate);     aB = 1.3f * (1.0f - a);
        d = coef(dMs, 0.0001f, tickRate);  dB = (s - 0.0001f) * (1.0f - d);
        r = coef(rMs, 0.0001f, tickRate);  rB = -0.0001f * (1.0f - r);
    }
    static float coef(float ms, float target, float tickRate)
    {
        const float n = ms * 0.001f * tickRate;
        return n < 1.0f ? 0.0f : std::exp(-std::log((1.0f + target) / target) / n);
    }
};
struct Env
{
    enum Stage { Idle = 0, Attack, Decay, Sustain, Release } stage = Idle;
    float level = 0.0f;

    void start(bool fromZero) { if (fromZero) level = 0.0f; stage = Attack; }
    void release() { if (stage != Idle) stage = Release; }
    void kill() { stage = Idle; level = 0.0f; }
    bool silent() const { return stage == Idle || (stage == Sustain && level < 0.0005f); }
    float tick(const EnvShape& c)
    {
        switch (stage)
        {
            case Idle: break;
            case Attack:  level = c.aB + level * c.a; if (level >= 1.0f) { level = 1.0f; stage = Decay; } break;
            case Decay:   level = c.dB + level * c.d; if (level <= c.s) { level = c.s; stage = Sustain; } break;
            case Sustain: level += 0.2f * (c.s - level); break;              // follows the knob without a step
            case Release: level = c.rB + level * c.r; if (level <= 0.0003f) { level = 0.0f; stage = Idle; } break;
        }
        return level;
    }
};

// A value ramped linearly across a tick.
struct Ramp
{
    float v = 0.0f, d = 0.0f;
    void to(float target, float invN) { d = (target - v) * invN; }
    void snap(float x) { v = x; d = 0.0f; }
    void skip(int n) { v += d * (float)n; }
};

// ---------------------------------------------------------------------------------------------------
// The plugin
// ---------------------------------------------------------------------------------------------------
class FMSynth : public mpc::Plugin
{
public:
    FMSynth() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        tables();

        addParam(floatParam ("master",   "Master", -40.0f, 6.0f, -6.0f, "dB", 1));
        addParam(floatParam ("drive",    "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("width",    "Width", 0.0f, 100.0f, 50.0f, "%", 0));             // unison spread, and low-left / high-right
        addParam(intParam   ("bend",     "Bend Range", 0, 24, 2, "st"));
        addParam(choiceParam("algo",     "Algorithm", {"1 Stack", "2 Merge", "3 Branch", "4 Split", "5 Pairs", "6 Fan", "7 Trio", "8 Organ"}, 4));
        addParam(floatParam ("feedback", "Feedback", 0.0f, 100.0f, 0.0f, "%", 0));           // op 4 onto itself: sine to saw to noise
        addParam(floatParam ("fmamt",    "FM Amount", 0.0f, 200.0f, 100.0f, "%", 0));        // scales every modulator at once
        addParam(logParam   ("envtime",  "Env Time", 0.25f, 4.0f, 1.0f, "x", 2));            // stretches every operator envelope
        addParam(choiceParam("playmode", "Play Mode", {"Poly", "Mono", "Legato"}, kPoly));
        addParam(floatParam ("glide",    "Glide", 0.0f, 2000.0f, 0.0f, "ms", 0, 0.4f));
        addParam(choiceParam("unison",   "Unison", {"Off", "2", "4"}, 0));
        addParam(floatParam ("detune",   "Detune", 0.0f, 50.0f, 12.0f, "ct", 0));

        //    op  ratio level  vel   A     D     S     R
        addOp(0,  1.0f, 100,   40,   1, 1800,   0,  300);
        addOp(1,  1.0f,  32,   60,   1,  900,   0,  300);
        addOp(2,  1.0f,  60,   40,   1, 1200,   0,  300);
        addOp(3, 14.0f,  20,   80,   1,  250,   0,  200);

        addParam(choiceParam("ftype",    "Filter", {"Off", "LP", "BP", "HP"}, kFiltLP));
        addParam(logParam   ("cutoff",   "Cutoff", 40.0f, 18000.0f, 18000.0f, "Hz", 0));     // follows the keyboard by 40 %
        addParam(floatParam ("reso",     "Resonance", 0.0f, 100.0f, 10.0f, "%", 0));
        addParam(floatParam ("fenv",     "Filter Env", -100.0f, 100.0f, 0.0f, "%", 0));      // 100 % = +6 octaves
        addParam(logParam   ("fa",       "Filt Attack", 1.0f, 10000.0f, 1.0f, "ms", 0));
        addParam(logParam   ("fd",       "Filt Decay", 1.0f, 10000.0f, 500.0f, "ms", 0));
        addParam(floatParam ("fs",       "Filt Sustain", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam   ("fr",       "Filt Release", 1.0f, 10000.0f, 300.0f, "ms", 0));

        addParam(floatParam ("pitchamt", "Pitch Env", -48.0f, 48.0f, 0.0f, "st", 1));        // starts here, falls to the note
        addParam(logParam   ("pitchtime", "Pitch Time", 2.0f, 2000.0f, 60.0f, "ms", 0));
        addParam(floatParam ("wheelvib", "Wheel>Vib", 0.0f, 100.0f, 30.0f, "ct", 0));
        addParam(floatParam ("wheelfm",  "Wheel>FM", 0.0f, 100.0f, 0.0f, "%", 0));

        addParam(intParam   ("shift",    "Shift", 0, 8, 0));                                  // modulators up the harmonics, a step at a time
        addParam(choiceParam("shiftby",  "Shift By", {"Knob", "Velocity", "Random", "Cycle"}, kShiftKnob));
        addParam(intParam   ("shiftn",   "Shift Steps", 2, 8, 3));                            // how many positions Shift By moves over

        mods_.addParams(*this,
            {"Off", "LFO 1", "LFO 2", "Mod Env", "Filt Env", "Amp Env", "Velocity", "Key", "Random", "Mod Wheel", "Aftertouch"},
            {"Off", "Pitch", "Cutoff", "Resonance", "Level", "Pan", "Chorus", "Delay", "Reverb", "LFO 1 Rate", "LFO 2 Rate",
             "FM Amount", "Feedback", "Op1 Level", "Op2 Level", "Op3 Level", "Op4 Level", "Detune"});

        if (numParams() != kNumParams) mpc::log("FM Synth: parameter count mismatch (%d, expected %d)", numParams(), (int)kNumParams);
        enableMpe();        // always last: appends the standard MPE parameters
        addPrograms();
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        return mods_.formatValue(*this, index, plain, out);
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate;
        mods_.prepare(sampleRate, kTick);
        for (Note& n : notes_) { n.filtL.setSampleRate(sampleRate); n.filtR.setSampleRate(sampleRate); }
        master_.setTime(15.0f, sampleRate); drive_.setTime(30.0f, sampleRate);
        dcK_ = 1.0f - std::exp(-kTwoPi * 6.0f / sr_);
        reset();
    }

    void reset() override
    {
        for (Note& n : notes_) n.kill();
        stackSize_ = 0; hasLast_ = false; pedal_ = false; order_ = 0;
        wheel_ = press_ = bend_ = wheelS_ = pressS_ = 0.0f;
        tickLeft_ = 0;
        dcL_ = dcR_ = 0.0f;
        cycle_ = -1; sinceCycle_ = 1 << 30; wasPlaying_ = false;
        mpeIn_.reset();
        mods_.reset();
        master_.snap(dbToGain(get(pMaster))); drive_.snap(get(pDrive) * 0.01f);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        readParams(ctx);

        int pos = 0;
        for (int e = 0; e < ctx.numMidiEvents; ++e)
        {
            const mpc::MidiEvent& ev = ctx.midi[e];
            const int at = clamp(ev.sampleOffset, 0, ctx.numFrames);
            if (at > pos) { render(ctx, pos, at); pos = at; }
            handleMidi(ev);
        }
        if (pos < ctx.numFrames) render(ctx, pos, ctx.numFrames);
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "FM Synth";
        info.vendor       = "Groundswell";                      // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC('G', 'Z', 'f', 'V');     // must match plugin.json "uid"
        info.version      = 1400;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        return info;
    }

    void addOp(int o, float ratio, float level, float vel, float a, float d, float s, float r)
    {
        using namespace mpc;
        const std::string i = "op" + std::to_string(o + 1) + "_", n = "Op" + std::to_string(o + 1) + " ";
        auto id = [&](const char* x) { return i + x; };
        auto nm = [&](const char* x) { return n + x; };
        std::vector<std::string> ratios;
        for (float q : kRatios)
        {
            char b[16];
            if (q == std::floor(q)) std::snprintf(b, sizeof b, "%d", (int)q); else std::snprintf(b, sizeof b, "%.2f", (double)q);
            ratios.push_back(b);
        }
        addParam(choiceParam(id("ratio").c_str(), nm("Ratio").c_str(), ratios, ratioIndex(ratio)));
        addParam(floatParam (id("fine").c_str(),  nm("Fine").c_str(), -100.0f, 100.0f, 0.0f, "ct", 0));
        addParam(choiceParam(id("mode").c_str(),  nm("Tuning").c_str(), {"Ratio", "Fixed"}, 0));        // Fixed: ignores the key
        addParam(logParam   (id("fixed").c_str(), nm("Fixed").c_str(), 1.0f, 8000.0f, 440.0f, "Hz", 0));
        addParam(floatParam (id("level").c_str(), nm("Level").c_str(), 0.0f, 100.0f, level, "%", 0));
        addParam(floatParam (id("vel").c_str(),   nm("Velocity").c_str(), 0.0f, 100.0f, vel, "%", 0));
        addParam(floatParam (id("key").c_str(),   nm("Key Scale").c_str(), -100.0f, 100.0f, 0.0f, "%", 0)); // - = less up the keyboard
        addParam(choiceParam(id("wave").c_str(),  nm("Wave").c_str(), {"Sine", "Half", "Full", "Pulse", "Even", "Square"}, kSine));
        addParam(logParam   (id("a").c_str(),     nm("Attack").c_str(), 1.0f, 10000.0f, a, "ms", 0));
        addParam(logParam   (id("d").c_str(),     nm("Decay").c_str(), 1.0f, 20000.0f, d, "ms", 0));
        addParam(floatParam (id("s").c_str(),     nm("Sustain").c_str(), 0.0f, 100.0f, s, "%", 0));
        addParam(logParam   (id("r").c_str(),     nm("Release").c_str(), 1.0f, 10000.0f, r, "ms", 0));
    }
    static int ratioIndex(float r)
    {
        int best = 0;
        for (int i = 1; i < kNumRatios; ++i) if (std::fabs(kRatios[i] - r) < std::fabs(kRatios[best] - r)) best = i;
        return best;
    }

    // ----- one note -------------------------------------------------------------------------------
    static constexpr int kMaxLayers = 4, kNumNotes = 16;      // slots; how many sound at once is s_.maxNotes

    struct Layer { uint32_t ph[4] = {}; uint32_t inc[4] = {}; float fb1 = 0.0f, fb2 = 0.0f, panL = 0.7f, panR = 0.7f, detune = 0.0f; };
    struct Note
    {
        bool active = false, held = false, pedal = false, fading = false, dying = false;
        int note = 60, channel = 0, layers = 1;
        uint32_t order = 0;
        float vel = 1.0f, pitch = 60.0f, target = 60.0f, glideStep = 0.0f, pitchEnv = 0.0f, rnd = 0.0f, fade = 1.0f;
        float press = 0.0f, slide = 0.0f;
        int shiftPos = 0;                                     // harmonics Shift By added to this note
        Layer layer[kMaxLayers];
        Env env[4], fenv;
        mpc::ModVoice mod;                                    // this note's LFOs and mod envelope
        Ramp gain[4], fb, amp;
        SVF filtL, filtR;
        void kill() { active = held = pedal = fading = dying = false; for (Env& e : env) e.kill(); fenv.kill(); mod.reset(); }
    };

    // ----- per-block parameter snapshot -----------------------------------------------------------
    struct Settings
    {
        int algo = 0, playMode = 0, layers = 1, maxNotes = 12, filter = 0;
        float fbKnob = 0, fmAmount = 1, glideMs = 0, detune = 0, width = 0, bendRange = 2;
        float opRatio[4] = {}, opHz[4] = {}, opKnob[4] = {}, opVel[4] = {}, opKey[4] = {};
        bool opFixed[4] = {};
        const float* opWave[4] = {};
        EnvShape opEnv[4], filtEnv;
        float cutoff = 18000, reso = 0, filtAmt = 0;
        int shift = 0, shiftBy = 0, shiftSteps = 3;
        float pitchAmt = 0, pitchK = 0, wheelVib = 0, wheelFm = 0;
        bool mpe = false, pressOn = false, slideOn = false;
    } s_;

    void readParams(const mpc::ProcessContext& ctx)
    {
        Settings& s = s_;
        const float tickRate = sr_ / (float)kTick;
        s.algo = clamp(getInt(pAlgo), 0, kNumAlgos - 1);
        s.playMode = getInt(pPlayMode);
        static const int layers[3] = {1, 2, 4}, notes[3] = {12, 8, 5};
        const int u = clamp(getInt(pUnison), 0, 2);
        s.layers = layers[u]; s.maxNotes = notes[u];
        s.fbKnob = get(pFeedback) * 0.01f;
        s.fmAmount = get(pFmAmount) * 0.01f;
        s.glideMs = get(pGlide); s.detune = get(pDetune); s.width = get(pWidth) * 0.01f; s.bendRange = (float)getInt(pBend);

        const float time = get(pEnvTime);
        for (int o = 0; o < 4; ++o)
        {
            const float fine = semitonesToRatio(get(op(o, oFine)) * 0.01f);
            s.opRatio[o] = kRatios[clamp(getInt(op(o, oRatio)), 0, kNumRatios - 1)] * fine;
            s.opFixed[o] = getInt(op(o, oMode)) == 1;
            s.opHz[o]    = get(op(o, oFixed)) * fine;
            s.opKnob[o]  = get(op(o, oLevel)) * 0.01f;
            s.opVel[o]   = get(op(o, oVel)) * 0.01f;
            s.opKey[o]   = get(op(o, oKey)) * 0.01f;
            s.opWave[o]  = tables().w[clamp(getInt(op(o, oWave)), 0, kNumWaves - 1)];
            s.opEnv[o].set(get(op(o, oA)) * time, get(op(o, oD)) * time, get(op(o, oS)) * 0.01f, get(op(o, oR)) * time, tickRate);
        }
        s.filter = getInt(pFilterType);
        s.cutoff = get(pCutoff); s.reso = get(pReso) * 0.0095f; s.filtAmt = get(pFiltEnv) * 0.06f;
        s.filtEnv.set(get(pFA), get(pFD), get(pFS) * 0.01f, get(pFR), tickRate);

        const mpc::Transport& t = ctx.transport;
        mods_.readBlock(*this, ctx);
        s.pitchAmt = get(pPitchAmt);
        s.pitchK = std::exp(-3.0f / (get(pPitchTime) * 0.001f * tickRate));       // 95 % of the way there in Pitch Time
        s.wheelVib = get(pWheelVib) * 0.01f; s.wheelFm = get(pWheelFm) * 0.01f;

        s.shift = getInt(pShift); s.shiftBy = getInt(pShiftBy); s.shiftSteps = getInt(pShiftSteps);
        if (t.playing && !wasPlaying_) { cycle_ = -1; sinceCycle_ = 1 << 30; }     // a song always starts on the first step
        wasPlaying_ = t.playing;

        const mpc::MpeSettings m = mpe();
        const mpc::MpePerformance perf = mpePerformance();
        mpeIn_.setSettings(m);
        s.mpe = m.enabled; s.pressOn = perf.pressOn; s.slideOn = perf.slideOn;

        master_.setTarget(dbToGain(get(pMaster)));
        drive_.setTarget(get(pDrive) * 0.01f);
    }

    // ----- MIDI -----------------------------------------------------------------------------------
    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (mpeIn_.handle(ev)) return;
        const int ch = ev.channel();
        if (ev.isNoteOn())          noteOn(ev.note(), (float)ev.velocity() / 127.0f, ch);
        else if (ev.isNoteOff())    noteOff(ev.note(), ch);
        else if (ev.isPitchBend())  bend_ = (float)ev.pitchBend() / 8192.0f;
        else if (ev.isAftertouch()) press_ = (float)ev.data[1] / 127.0f;
        else if (ev.isController())
        {
            const int v = ev.controllerValue();
            switch (ev.controller())
            {
                case 1: wheel_ = (float)v / 127.0f; break;
                case 64:
                    pedal_ = v >= 64;
                    if (!pedal_) for (Note& n : notes_) if (n.active && n.pedal) { n.pedal = false; releaseNote(n); }
                    break;
                case 120: for (Note& n : notes_) n.kill(); stackSize_ = 0; break;
                case 123:
                    stackSize_ = 0;
                    for (Note& n : notes_) if (n.active && !n.fading) { n.held = n.pedal = false; releaseNote(n); }
                    break;
                default: break;
            }
        }
    }

    void noteOn(int note, float vel, int ch)
    {
        const bool glideOn = s_.glideMs >= 1.0f && hasLast_;
        const int shiftPos = nextShiftPos(vel);
        if (s_.playMode == kPoly)
        {
            startNote(freeSlot(), note, vel, ch, glideOn, shiftPos);
        }
        else
        {
            const bool overlapping = stackSize_ > 0;
            removeFromStack(note, ch);
            if (stackSize_ == kMaxStack) { for (int i = 1; i < kMaxStack; ++i) stack_[i - 1] = stack_[i]; --stackSize_; }
            stack_[stackSize_++] = {note, ch};
            Note* n = monoNote();
            if (n == nullptr) startNote(freeSlot(), note, vel, ch, glideOn && s_.playMode == kMono, shiftPos);
            else
            {
                moveTo(*n, note, ch, s_.playMode == kMono || overlapping);
                n->held = true; n->pedal = false; n->shiftPos = shiftPos;
                if (s_.playMode == kMono || !overlapping) { n->vel = vel; trigger(*n, false); }
            }
        }
        lastPitch_ = (float)note; hasLast_ = true;
    }

    // Where Shift By puts a new note: a step times the stride, which covers about 7 harmonics however few the steps. In a cycle, notes that start together (a chord) share one step.
    int nextShiftPos(float vel)
    {
        const int n = s_.shiftSteps, stride = n <= 3 ? 4 : n <= 5 ? 2 : 1;
        return stride * nextShiftStep(vel, n);
    }
    int nextShiftStep(float vel, int n)
    {
        switch (s_.shiftBy)
        {
            case kShiftVelocity: return clamp((int)(vel * (float)n), 0, n - 1);
            case kShiftRandom:   return clamp((int)(shiftRng_.nextFloat() * (float)n), 0, n - 1);
            case kShiftCycle:
                if (cycle_ < 0 || (float)sinceCycle_ > 0.02f * sr_) { cycle_ = (cycle_ + 1) % n; sinceCycle_ = 0; }
                return cycle_ % n;
            default: return 0;
        }
    }

    void noteOff(int note, int ch)
    {
        if (s_.playMode == kPoly || stackSize_ == 0)
        {
            Note* best = nullptr;
            for (Note& n : notes_)
                if (n.active && n.held && !n.fading && n.note == note && (!s_.mpe || n.channel == ch) && (best == nullptr || n.order < best->order)) best = &n;
            if (best != nullptr) letGo(*best);
            return;
        }
        const bool wasTop = stack_[stackSize_ - 1].note == note && (!s_.mpe || stack_[stackSize_ - 1].ch == ch);
        removeFromStack(note, ch);
        Note* n = monoNote();
        if (n == nullptr) return;
        if (stackSize_ == 0) letGo(*n);
        else if (wasTop)                                                         // fall back to the key still held
        {
            const Key k = stack_[stackSize_ - 1];
            moveTo(*n, k.note, k.ch, true);
            lastPitch_ = (float)k.note;
        }
    }

    void letGo(Note& n) { n.held = false; if (pedal_) n.pedal = true; else releaseNote(n); }
    static void releaseNote(Note& n) { for (Env& e : n.env) e.release(); n.fenv.release(); n.mod.noteOff(); }

    // The slot for a new note. Over the limit, the oldest released note (else the oldest) fades out quickly.
    Note& freeSlot()
    {
        int sounding = 0;
        for (Note& n : notes_) sounding += n.active && !n.fading;
        while (sounding >= s_.maxNotes)
        {
            Note* victim = nullptr;
            for (Note& n : notes_)
            {
                if (!n.active || n.fading) continue;
                const bool better = victim == nullptr || (n.held != victim->held ? !n.held : n.order < victim->order);
                if (better) victim = &n;
            }
            if (victim == nullptr) break;
            victim->fading = true; victim->held = victim->pedal = false; --sounding;
        }
        for (Note& n : notes_) if (!n.active) return n;
        Note* quietest = &notes_[0];
        for (Note& n : notes_) if (n.fading && (!quietest->fading || n.fade < quietest->fade)) quietest = &n;
        return *quietest;
    }

    void startNote(Note& n, int note, float vel, int ch, bool glide, int shiftPos)
    {
        n.kill();
        n.shiftPos = shiftPos;
        n.active = n.held = true;
        n.order = ++order_; n.note = note; n.channel = ch; n.vel = vel;
        n.target = (float)note; n.pitch = glide ? lastPitch_ : (float)note;
        setGlide(n);
        n.layers = s_.layers;
        // Layers start apart in time, not in step, or a chord would begin with a loud comb-filtered thump.
        static const uint32_t offset[kMaxLayers] = {0u, 0x5A000000u, 0x31000000u, 0x9C000000u};
        for (int l = 0; l < n.layers; ++l)
        {
            Layer& y = n.layer[l];
            for (uint32_t& p : y.ph) p = offset[l];
            y.fb1 = y.fb2 = 0.0f;
        }
        for (Ramp& g : n.gain) g.snap(0.0f);
        n.fb.snap(0.0f); n.amp.snap(1.0f); n.fade = 1.0f;
        n.filtL.reset(); n.filtR.reset();
        n.press = s_.mpe ? (s_.pressOn ? mpeIn_.pressure(ch) : 0.0f) : 0.0f;     // the MPC sends these before the note
        n.slide = s_.mpe && s_.slideOn ? mpeIn_.slide(ch) * 2.0f - 1.0f : 0.0f;
        trigger(n, true);
        if (tickLeft_ > 0) tickNote(n, tickLeft_, false, true);                                // join the running tick
    }
    void trigger(Note& n, bool fresh)
    {
        for (Env& e : n.env) e.start(fresh);
        n.fenv.start(fresh);
        n.pitchEnv = 1.0f;
        n.rnd = noteRng_.nextBipolar();                       // the Random source: one draw per note
        n.mod.noteOn(mods_, fresh);
    }
    void moveTo(Note& n, int note, int ch, bool glide)
    {
        n.note = note; n.channel = ch; n.target = (float)note;
        if (!glide) n.pitch = n.target;
        setGlide(n);
    }
    void setGlide(Note& n) const
    {
        if (s_.glideMs < 1.0f) { n.pitch = n.target; n.glideStep = 0.0f; return; }
        n.glideStep = (n.target - n.pitch) * (float)kTick / (s_.glideMs * 0.001f * sr_);
    }

    struct Key { int note, ch; };
    void removeFromStack(int note, int ch)
    {
        int w = 0;
        for (int i = 0; i < stackSize_; ++i)
            if (stack_[i].note != note || (s_.mpe && stack_[i].ch != ch)) stack_[w++] = stack_[i];
        stackSize_ = w;
    }
    Note* monoNote()
    {
        Note* best = nullptr;
        for (Note& n : notes_) if (n.active && !n.fading && (best == nullptr || n.order > best->order)) best = &n;
        return best;
    }

    // ----- control rate ---------------------------------------------------------------------------
    void tickGlobal()
    {
        mods_.tick();
        wheelS_ += 0.04f * (wheel_ - wheelS_);
        pressS_ += 0.04f * ((s_.mpe ? mpeIn_.masterPressure() : press_) - pressS_);
        const Note* newest = monoNote();                                          // the effects and LFO rates follow it
        for (Note& n : notes_) if (n.active) tickNote(n, kTick, true, &n == newest);
    }

    void tickNote(Note& n, int len, bool advance, bool newest)
    {
        const Settings& s = s_;
        const float invN = 1.0f / (float)len;

        // Pitch: glide, bend, pitch envelope, vibrato
        if (n.glideStep != 0.0f)
        {
            n.pitch += n.glideStep;
            if ((n.glideStep > 0.0f) == (n.pitch >= n.target)) { n.pitch = n.target; n.glideStep = 0.0f; }
        }
        float bend = bend_ * s.bendRange;
        float press = pressS_, slide = 0.0f;
        if (s.mpe)
        {
            n.press += 0.04f * ((s.pressOn ? mpeIn_.pressure(n.channel) : 0.0f) - n.press);
            n.slide += 0.04f * ((s.slideOn ? mpeIn_.slide(n.channel) * 2.0f - 1.0f : 0.0f) - n.slide);
            bend = mpeIn_.masterBend() * s.bendRange + mpeIn_.bendSemitones(n.channel);
            press = std::fmax(press, n.press); slide = n.slide;
        }

        // The matrix. m[dPitch] is in semitones; 100 % at the others is a full turn of the knob, or 4 octaves of cutoff.
        if (advance) n.mod.tick(mods_);
        const float keyOct = (n.pitch - 60.0f) * (1.0f / 12.0f);
        const float src[kNumSources] = {0.0f, n.mod.lfo[0], n.mod.lfo[1], n.mod.env.value, n.fenv.level, n.env[0].level, n.vel,
                                        clamp(0.5f * keyOct, -1.0f, 1.0f), n.rnd, wheelS_, press};
        float m[kNumDests];
        mods_.matrix.apply(src, m, kNumDests);
        if (newest) mods_.setShared(m);

        const float semis = n.pitch + bend + s.pitchAmt * n.pitchEnv + m[dPitch] + n.mod.lfo[0] * s.wheelVib * wheelS_;
        n.pitchEnv *= s.pitchK;
        const float hz = midiToHz(clamp(semis, -24.0f, 150.0f));

        // Operators: frequency, then gain = envelope x level x velocity x key scale (x FM depth for modulators)
        const int carriers = kCarriers[s.algo];
        float freq[4], level[4];
        for (int o = 0; o < 4; ++o) { const float l = clamp(s.opKnob[o] + m[dOp1 + o], 0.0f, 1.0f); level[o] = l * l; }
        const float fbk = clamp(s.fbKnob + m[dFeedback], 0.0f, 1.0f);
        const float feedback = fbk * std::sqrt(fbk) * 0.2f;                       // a clean saw near 70 %, breaking into noise at the top
        for (int o = 0; o < 4; ++o) freq[o] = clamp(s.opFixed[o] ? s.opHz[o] : hz * s.opRatio[o], 0.0f, sr_ * 0.45f);
        // Shift: whole steps of the carrier's frequency. hold = the least depth (cycles of phase) of a modulator that
        // feeds a carrier directly; it follows the carrier's envelope. The note is turned down as it gets brighter.
        float hold[4] = {}, env[4] = {}, shiftTrim = 1.0f;
        const int shift = s.shift + n.shiftPos;
        if (shift != 0)
        {
            shiftTrim = 1.0f / (1.0f + kShiftTrim * std::sqrt((float)shift));
            for (int o = 1; o < 4; ++o)
            {
                if ((carriers & (1 << o)) || s.opFixed[o]) continue;
                int c = kTarget[s.algo][o];
                while (!(carriers & (1 << c))) c = kTarget[s.algo][c];
                const float step = std::fmax(s.opFixed[c] ? hz : freq[c], 1.0f);
                freq[o] = std::fmin(freq[o] + (float)shift * step, sr_ * 0.45f);
                if (kTarget[s.algo][o] == c) hold[o] = kShiftHold * std::fmin(1.0f, level[o] * 20.0f);     // Level 0 stays silent
            }
        }
        float fm = s.fmAmount * (1.0f + press + s.wheelFm * wheelS_ + m[dFm]);
        if (slide != 0.0f) fm *= std::pow(2.0f, slide);
        fm = clamp(fm, 0.0f, 4.0f);
        bool alive = false;
        for (int o = 0; o < 4; ++o)
        {
            const float e = env[o] = n.env[o].tick(s.opEnv[o]);
            float g = level[o] * (1.0f - s.opVel[o] + s.opVel[o] * n.vel * n.vel);
            if (s.opKey[o] != 0.0f) g *= std::fmin(4.0f, std::pow(2.0f, keyOct * s.opKey[o]));
            if (carriers & (1 << o))
            {
                g = std::fmin(g, 1.5f) * kAlgoTrim[s.algo] * shiftTrim * e;
                alive = alive || !n.env[o].silent();
            }
            else
            {
                const float room = std::fmax(0.0f, 0.45f * sr_ - freq[kTarget[s.algo][o]]);
                // Sidebands reach about (index + 1.2) x the modulator's frequency; keep them inside the room there is.
                const float cap = std::fmax(0.0f, room / std::fmax(freq[o], 1.0f) - 1.2f) * (1.0f / kTwoPi);
                g = std::fmin(std::fmin(g * fm * kMaxIndex, cap), 12.0f) * e;
                if (hold[o] > 0.0f) g = std::fmax(g, std::fmin(hold[o] * env[kTarget[s.algo][o]] * fm, cap));
            }
            n.gain[o].to(g, invN);
            if (o == 3) n.fb.to(feedback * e, invN);
        }

        // Unison layers: detune and pan
        const float keyPan = clamp((n.pitch - 60.0f) * (1.0f / 48.0f), -1.0f, 1.0f) * s.width * 0.5f;
        const float detune = clamp(s.detune + 50.0f * m[dDetune], 0.0f, 50.0f);
        const float phaseScale = 4294967296.0f / sr_;
        for (int l = 0; l < n.layers; ++l)
        {
            Layer& y = n.layer[l];
            const float pos = n.layers == 1 ? 0.0f : 2.0f * (float)l / (float)(n.layers - 1) - 1.0f;     // -1..1
            const float cents = pos * detune;
            const float ratio = 1.0f + cents * 0.00057779f;                       // close enough up to 50 cents
            for (int o = 0; o < 4; ++o) y.inc[o] = (uint32_t)(freq[o] * (s.opFixed[o] ? 1.0f : ratio) * phaseScale);
            equalPowerPan(clamp((n.layers == 1 ? keyPan : pos * s.width) + m[dPan], -1.0f, 1.0f), y.panL, y.panR);
        }

        // Filter
        const float fe = n.fenv.tick(s.filtEnv);
        if (s.filter != kFiltOff)
        {
            const float oct = s.filtAmt * fe + 4.0f * m[dCutoff] + 0.4f * keyOct + 2.0f * slide;
            const float c = clamp(s.cutoff * std::pow(2.0f, clamp(oct, -9.0f, 9.0f)), 20.0f, 0.45f * sr_);
            const float reso = clamp(s.reso + 0.95f * m[dReso], 0.0f, 0.95f);
            n.filtL.set(c, reso);
            if (n.layers > 1) n.filtR.set(c, reso);
        }

        // Note level: matrix, press, unison, and the quick fade of a stolen note
        if (n.fading) { n.fade -= (float)kTick / (0.005f * sr_); if (n.fade <= 0.0f) { n.fade = 0.0f; alive = false; } }
        static const float layerGain[kMaxLayers + 1] = {1.0f, 1.0f, 0.72f, 0.6f, 0.52f};
        n.amp.to(kNoteGain * layerGain[n.layers] * std::fmax(0.0f, 1.0f + m[dLevel]) * (1.0f + 0.4f * press) * n.fade, invN);
        n.dying = !alive;
    }

    // ----- audio rate -----------------------------------------------------------------------------
    // One layer through one algorithm. g[] are the operators' gains: cycles of phase for a modulator, level for a carrier.
    template <int A>
    static void renderOps(Layer& y, const float* const* w, const Ramp* gain, Ramp fb, int n, float* out)
    {
        uint32_t p0 = y.ph[0], p1 = y.ph[1], p2 = y.ph[2], p3 = y.ph[3];
        float g0 = gain[0].v, g1 = gain[1].v, g2 = gain[2].v, g3 = gain[3].v, f1 = y.fb1, f2 = y.fb2, f = fb.v;
        for (int i = 0; i < n; ++i)
        {
            const float raw4 = look(w[3], p3 + pmToPhase(f * (f1 + f2)));
            f2 = f1; f1 = raw4;
            const float o4 = g3 * raw4;
            float v;
            if (A == 0)
            {
                const float o3 = g2 * look(w[2], p2 + pmToPhase(o4)), o2 = g1 * look(w[1], p1 + pmToPhase(o3));
                v = g0 * look(w[0], p0 + pmToPhase(o2));
            }
            else if (A == 1)
            {
                const float o3 = g2 * look(w[2], p2), o2 = g1 * look(w[1], p1 + pmToPhase(o3 + o4));
                v = g0 * look(w[0], p0 + pmToPhase(o2));
            }
            else if (A == 2)
            {
                const float o3 = g2 * look(w[2], p2), o2 = g1 * look(w[1], p1 + pmToPhase(o3));
                v = g0 * look(w[0], p0 + pmToPhase(o2 + o4));
            }
            else if (A == 3)
            {
                const float o3 = g2 * look(w[2], p2 + pmToPhase(o4)), o2 = g1 * look(w[1], p1);
                v = g0 * look(w[0], p0 + pmToPhase(o2 + o3));
            }
            else if (A == 4)
            {
                const float o2 = g1 * look(w[1], p1);
                v = g0 * look(w[0], p0 + pmToPhase(o2)) + g2 * look(w[2], p2 + pmToPhase(o4));
            }
            else if (A == 5)
            {
                const uint32_t m = pmToPhase(o4);
                v = g0 * look(w[0], p0 + m) + g1 * look(w[1], p1 + m) + g2 * look(w[2], p2 + m);
            }
            else if (A == 6) v = g0 * look(w[0], p0) + g1 * look(w[1], p1) + g2 * look(w[2], p2 + pmToPhase(o4));
            else             v = g0 * look(w[0], p0) + g1 * look(w[1], p1) + g2 * look(w[2], p2) + o4;
            out[i] = v;
            p0 += y.inc[0]; p1 += y.inc[1]; p2 += y.inc[2]; p3 += y.inc[3];
            g0 += gain[0].d; g1 += gain[1].d; g2 += gain[2].d; g3 += gain[3].d; f += fb.d;
        }
        y.ph[0] = p0; y.ph[1] = p1; y.ph[2] = p2; y.ph[3] = p3; y.fb1 = f1; y.fb2 = f2;
    }

    void renderNote(Note& n, float* L, float* R, int len)
    {
        float tmp[kTick], l[kTick] = {}, r[kTick] = {};
        for (int k = 0; k < n.layers; ++k)
        {
            Layer& y = n.layer[k];
            switch (s_.algo)
            {
                case 0:  renderOps<0>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                case 1:  renderOps<1>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                case 2:  renderOps<2>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                case 3:  renderOps<3>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                case 4:  renderOps<4>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                case 5:  renderOps<5>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                case 6:  renderOps<6>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
                default: renderOps<7>(y, s_.opWave, n.gain, n.fb, len, tmp); break;
            }
            if (n.layers == 1) for (int i = 0; i < len; ++i) l[i] = tmp[i];       // filtered in mono, panned below
            else for (int i = 0; i < len; ++i) { l[i] += tmp[i] * y.panL; r[i] += tmp[i] * y.panR; }
        }
        for (Ramp& g : n.gain) g.skip(len);
        n.fb.skip(len);

        if (s_.filter != kFiltOff)
        {
            const SVF::Mode mode = s_.filter == kFiltLP ? SVF::Mode::Lowpass : s_.filter == kFiltBP ? SVF::Mode::Bandpass : SVF::Mode::Highpass;
            for (int i = 0; i < len; ++i) l[i] = n.filtL.process(l[i], mode);
            if (n.layers > 1) for (int i = 0; i < len; ++i) r[i] = n.filtR.process(r[i], mode);
        }
        float a = n.amp.v;
        if (n.layers == 1)
        {
            const float pl = n.layer[0].panL, pr = n.layer[0].panR;
            for (int i = 0; i < len; ++i) { const float v = l[i] * a; L[i] += v * pl; R[i] += v * pr; a += n.amp.d; }
        }
        else for (int i = 0; i < len; ++i) { L[i] += l[i] * a; R[i] += r[i] * a; a += n.amp.d; }
        n.amp.skip(len);
    }

    void render(mpc::ProcessContext& ctx, int from, int to)
    {
        while (from < to)
        {
            if (tickLeft_ == 0) { tickGlobal(); tickLeft_ = kTick; }
            const int len = std::min(to - from, tickLeft_);
            float L[kTick] = {}, R[kTick] = {};
            tickLeft_ -= len;
            for (Note& n : notes_)
            {
                if (!n.active) continue;
                renderNote(n, L, R, len);
                if (n.dying && tickLeft_ == 0) n.kill();                          // its last ramp has reached silence
            }
            effects(L, R, len);
            float* outL = ctx.outputs[0] + from;
            if (ctx.numOutputs > 1)
            {
                float* outR = ctx.outputs[1] + from;
                for (int i = 0; i < len; ++i) { outL[i] = L[i]; outR[i] = R[i]; }
            }
            else for (int i = 0; i < len; ++i) outL[i] = 0.5f * (L[i] + R[i]);
            from += len;
            if (sinceCycle_ < (1 << 30)) sinceCycle_ += len;
        }
    }

    void effects(float* L, float* R, int len)
    {
        for (int i = 0; i < len; ++i)
        {
            dcL_ += dcK_ * (L[i] - dcL_); L[i] -= dcL_;
            dcR_ += dcK_ * (R[i] - dcR_); R[i] -= dcR_;
            const float dr = drive_.process();
            if (dr > 0.001f)
            {
                const float pre = 1.0f + dr * 7.0f, post = 0.6f / fastTanh(0.6f * pre);
                L[i] = fastTanh(L[i] * pre) * post; R[i] = fastTanh(R[i] * pre) * post;
            }
        }
        mods_.effects(L, R, len);
        for (int i = 0; i < len; ++i) { const float g = master_.process(); L[i] *= g; R[i] *= g; }
    }

// The built-in programs are written in bank.txt; tools/bank.py turns it into Bank.inc.
void addPrograms()
{
#include "Bank.inc"
}

    static constexpr float kMaxIndex = 2.2f;      // a modulator at Level 100 %: cycles of phase (about 14 radians)
    static constexpr float kShiftHold = 0.32f;    // a shifted modulator's least depth: cycles of phase (2 radians)
    static constexpr float kShiftTrim = 0.35f;    // level taken off as Shift goes up: 2.6 dB at 1, 6 dB at 8
    static constexpr float kNoteGain = 0.42f;
    static constexpr int kMaxStack = 16;

    Note notes_[kNumNotes];
    Key stack_[kMaxStack] = {};
    int stackSize_ = 0;
    uint32_t order_ = 0;
    float lastPitch_ = 60.0f;
    bool hasLast_ = false, pedal_ = false;
    float wheel_ = 0, press_ = 0, bend_ = 0, wheelS_ = 0, pressS_ = 0;

    float sr_ = 44100.0f;
    int tickLeft_ = 0;
    mpc::ModFx mods_;                             // LFOs, mod envelope, matrix, chorus, delay, reverb
    Xorshift32 noteRng_{0x51AFE5u}, shiftRng_{0x2C0FFEEu};
    int cycle_ = -1, sinceCycle_ = 1 << 30;       // Shift By Cycle: the last step taken, and samples since
    bool wasPlaying_ = false;

    float dcL_ = 0, dcR_ = 0, dcK_ = 0.001f;
    Smoother master_, drive_;
    MpeInput mpeIn_;
};

} // namespace fmsynth

using fmsynth::FMSynth;
MPC_PLUGIN_ENTRY(FMSynth)
