// Bass Synth - an acid bass with a separate, clean sub underneath, by Groundswell, for grovr and the MPC.
//
// SPDX-License-Identifier: MIT
//
// One note at a time, two layers:
//
//   TOP   3 oscillators (Shape: saw to pulse; Fat adds the detuned pair) -> filter (Acid / Ladder / Clean)
//         -> amp envelope and accent -> Drive -> Tone -> Split high-pass -> Chorus, Delay, Reverb --+
//                                                                                                   +-> Master
//   SUB   sine / triangle / square with Punch (a pitch drop) and Warmth -> its own envelope --------+
//
// The sub never goes through the filter, the drive or the effects, and it is always mono, so the low end stays solid
// however wild the top gets. Split takes the lows out of the top to make room for it.
//
// ACCENT  Notes at or above the "Accent At" velocity are accented: louder, with a short bright bite. Each accent also
//         charges a slow "capacitor" that pushes the filter open, and "Accent Build" is how slowly it empties. Accents
//         close together therefore climb, which is what makes an acid line sing.
// SLIDE   A note that starts while the last one is still held slides to its pitch, and the envelopes carry on without a
//         new attack. The slide takes the same time whatever the interval.
//
// The top layer runs at twice the sample rate up to and including the drive, to keep aliasing down. Envelopes, pitch,
// LFO and filter coefficients are worked out every 8 samples (kTick).

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/noise.h"
#include "dsp/oscillator.h"
#include "dsp/tempo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "BassFx.h"
#include "BassTop.h"

namespace bass {

using namespace mpc::dsp;

// ---------------------------------------------------------------------------------------------------
// Parameters. ORDER AND IDS ARE PERMANENT once anyone has a project: append, never insert.
// ---------------------------------------------------------------------------------------------------
enum ParamIndex
{
    pMaster = 0,                                    // dB; parameter 0, nudged by the MPC on load: harmless
    pCutoff, pReso, pEnvMod, pDecay,                // the acid knobs
    pAccent, pSlide, pDrive, pDriveType,
    pTopLevel, pSubLevel, pSplit,
    pShape, pWidth, pFat, pDetune,                  // top oscillators
    pFilter, pKeyTrack, pVelCut, pFiltA,
    pAA, pAD, pAS, pAR,                             // top amp envelope
    pSubWave, pSubOct, pWarmth,                     // sub
    pSA, pSD, pSS, pSR,
    pPunch, pPunchTime,
    pBuild, pAccDrive, pAccAt,                      // accent and playing
    pSlideWhen, pTopOct, pBend, pWheelCut,
    pLfoRate, pLfoSync, pLfoShape, pLfoCut,
    pTone, pChorus, pReverb,                        // effects on the top layer
    pDelay, pDelayTime, pDelayFb,
    kNumParams
};

constexpr int kTick = 8;

// Attack / decay / sustain / release, one step per tick. A new note starts from wherever the level is: no click.
struct Env
{
    enum Stage { Idle, Attack, Decay, Release } stage = Idle;
    float level = 0.0f, a = 1.0f, d = 0.01f, s = 0.0f, r = 0.1f;

    void set(float aMs, float dMs, float sus, float rMs, float rate)
    {
        a = rateOf(aMs, 1.4663f, rate); d = rateOf(dMs, 4.6f, rate); r = rateOf(rMs, 4.6f, rate); s = sus;
    }
    // The one-pole step that covers `span` time constants in ms.
    static float rateOf(float ms, float span, float rate) { return 1.0f - std::exp(-span / std::fmax(1.0f, ms * 0.001f * rate)); }
    void on() { stage = Attack; }
    void off() { if (stage != Idle) stage = Release; }
    void kill() { stage = Idle; level = 0.0f; }
    float tick()
    {
        switch (stage)
        {
            case Idle: break;
            case Attack:  level += a * (1.3f - level); if (level >= 1.0f) { level = 1.0f; stage = Decay; } break;
            case Decay:   level += d * (s - level); break;
            case Release: level -= r * level; if (level < 0.0002f) kill(); break;
        }
        return level;
    }
};

struct Ramp                                         // a value ramped across one tick
{
    float v = 0.0f, d = 0.0f;
    void to(float target) { d = (target - v) * (1.0f / (float)kTick); }
    float next() { v += d; return v; }
    void snap(float x) { v = x; d = 0.0f; }
};

// ---------------------------------------------------------------------------------------------------
class BassSynth : public mpc::Plugin
{
public:
    BassSynth() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam ("master",    "Master", -40.0f, 6.0f, -3.0f, "dB", 1));
        addParam(logParam   ("cutoff",    "Cutoff", 30.0f, 12000.0f, 320.0f, "Hz", 0));
        addParam(floatParam ("reso",      "Resonance", 0.0f, 100.0f, 65.0f, "%", 0));
        addParam(floatParam ("envmod",    "Env Mod", 0.0f, 100.0f, 50.0f, "%", 0));              // 100 % = +6 octaves
        addParam(logParam   ("decay",     "Decay", 30.0f, 4000.0f, 400.0f, "ms", 0));            // filter envelope
        addParam(floatParam ("accent",    "Accent", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam ("slide",     "Slide", 0.0f, 1000.0f, 60.0f, "ms", 0, 0.4f));
        addParam(floatParam ("drive",     "Drive", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(choiceParam("drivetype", "Drive Type", {"Warm", "Fuzz", "Fold", "Bits"}, Dirt::kWarm));
        addParam(floatParam ("top",       "Top Level", 0.0f, 100.0f, 82.0f, "%", 0));
        addParam(floatParam ("sub",       "Sub Level", 0.0f, 100.0f, 66.0f, "%", 0));
        addParam(logParam   ("split",     "Split", 20.0f, 400.0f, 90.0f, "Hz", 0));              // the top is high-passed here

        addParam(floatParam ("shape",     "Shape", 0.0f, 100.0f, 0.0f, "%", 0));                 // saw .. pulse
        addParam(floatParam ("pw",        "Pulse Width", 5.0f, 95.0f, 50.0f, "%", 0));
        addParam(floatParam ("fat",       "Fat", 0.0f, 100.0f, 0.0f, "%", 0));                   // the detuned pair
        addParam(floatParam ("detune",    "Detune", 0.0f, 50.0f, 12.0f, "ct", 0));
        addParam(choiceParam("filter",    "Filter", {"Acid", "Ladder", "Clean"}, AcidFilter::kAcid));
        addParam(floatParam ("keytrack",  "Key Track", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(floatParam ("velcut",    "Vel>Cutoff", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("fattack",   "Filt Attack", 0.0f, 1000.0f, 0.0f, "ms", 0, 0.4f));
        addParam(logParam   ("aa",        "Amp Attack", 1.0f, 1000.0f, 2.0f, "ms", 0));
        addParam(logParam   ("ad",        "Amp Decay", 20.0f, 8000.0f, 2500.0f, "ms", 0));
        addParam(floatParam ("as",        "Amp Sustain", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(logParam   ("ar",        "Amp Release", 3.0f, 4000.0f, 15.0f, "ms", 0));

        addParam(choiceParam("subwave",   "Sub Wave", {"Sine", "Tri", "Square"}, 0));
        addParam(choiceParam("suboct",    "Sub Octave", {"0", "-1", "-2"}, 0));
        addParam(floatParam ("warmth",    "Warmth", 0.0f, 100.0f, 20.0f, "%", 0));               // harmonics small speakers can play
        addParam(logParam   ("sa",        "Sub Attack", 1.0f, 1000.0f, 3.0f, "ms", 0));
        addParam(logParam   ("sd",        "Sub Decay", 20.0f, 8000.0f, 2500.0f, "ms", 0));
        addParam(floatParam ("ss",        "Sub Sustain", 0.0f, 100.0f, 80.0f, "%", 0));
        addParam(logParam   ("sr",        "Sub Release", 3.0f, 4000.0f, 40.0f, "ms", 0));
        addParam(floatParam ("punch",     "Punch", 0.0f, 36.0f, 0.0f, "st", 1));                 // the sub starts this far above
        addParam(logParam   ("punchtime", "Punch Time", 5.0f, 500.0f, 50.0f, "ms", 0));

        addParam(floatParam ("build",     "Accent Build", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam ("accdrive",  "Accent>Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(intParam   ("accat",     "Accent At", 1, 127, 100));                            // velocity
        addParam(choiceParam("slidewhen", "Slide When", {"Overlap", "Always"}, 0));
        addParam(intParam   ("topoct",    "Top Octave", -2, 2, 0));
        addParam(intParam   ("bend",      "Bend Range", 0, 24, 2, "st"));
        addParam(floatParam ("wheelcut",  "Wheel>Cutoff", -100.0f, 100.0f, 50.0f, "%", 0));      // aftertouch does the same
        addParam(floatParam ("lforate",   "LFO Rate", 0.0f, 100.0f, 56.25f, "", 0));              // 1/8; text from formatValue
        addParam(boolParam  ("lfosync",   "LFO Sync", true));
        addParam(choiceParam("lfoshape",  "LFO Shape", {"Sine", "Triangle", "Saw", "Square", "Random"}, 0));
        addParam(floatParam ("lfocut",    "LFO>Cutoff", -100.0f, 100.0f, 0.0f, "%", 0));

        addParam(floatParam ("tone",      "Tone", 0.0f, 100.0f, 100.0f, "%", 0));                // low-pass after the drive
        addParam(floatParam ("chorus",    "Chorus", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("reverb",    "Reverb", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("delay",     "Delay", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("delaytime", "Delay Time", divisionNames(), 9));                    // dotted eighth
        addParam(floatParam ("delayfb",   "Delay Fdbk", 0.0f, 90.0f, 40.0f, "%", 0));

        if (numParams() != kNumParams) mpc::log("Bass Synth: parameter count mismatch (%d, expected %d)", numParams(), (int)kNumParams);
        WavetableSine::lookup(0.0f);                // builds the sine table here, off the audio thread
        addPrograms();
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char b[24];
        if (index == pLfoRate)
        {
            if (getBool(pLfoSync)) { out = divisionName(lfoDivision(plain)); return true; }
            const float hz = lfoHz(plain);
            std::snprintf(b, sizeof b, hz < 1.0f ? "%.2f Hz" : "%.1f Hz", (double)hz);
            out = b; return true;
        }
        if (index == pSplit && plain < 20.5f) { out = "Off"; return true; }
        return false;
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate; os_ = 2.0f * sr_; tickRate_ = sr_ / (float)kTick;
        filter_.setSampleRate(os_);
        chorus_.prepare(sr_); delay_.prepare(sr_); reverb_.prepare(sr_);
        reset();
    }

    void reset() override
    {
        amp_.kill(); sub_.kill(); filter_.reset(); half_.reset();
        chorus_.reset(); delay_.reset(); reverb_.reset();
        stackSize_ = 0; hasLast_ = pedal_ = gate_ = accented_ = false;
        pitch_ = pitchTo_ = subPitch_ = subTo_ = 36.0f; vel_ = velS_ = 0.8f;
        phase_[0] = 0.0f; phase_[1] = 0.37f; phase_[2] = 0.71f; subPhase_ = 0.0f;
        fenv_ = 0.0f; fAttack_ = false; accEnv_ = accCap_ = punch_ = 0.0f;
        wheel_ = press_ = bend_ = mod_ = bendS_ = 0.0f; lfo_ = lfoPhase_ = lfoHold_ = 0.0f;
        hp1_ = hp2_ = tone_ = 0.0f; tickLeft_ = 0;
        cutS_ = std::log2(get(pCutoff)); resoS_ = get(pReso) * 0.01f; driveS_ = get(pDrive) * 0.01f;
        topG_.snap(0.0f); subG_.snap(0.0f); masterS_ = dbToGain(get(pMaster)); master_.snap(masterS_);
        shape_ = get(pShape) * 0.01f; pw_ = get(pWidth) * 0.01f; fat_ = get(pFat) * 0.01f; warm_ = get(pWarmth) * 0.01f;
        topLevel_ = levelOf(get(pTopLevel)); subLevel_ = levelOf(get(pSubLevel));
        chMix_ = get(pChorus) * 0.01f; dlMix_ = get(pDelay) * 0.01f; rvMix_ = get(pReverb) * 0.01f;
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
        info.name         = "Bass Synth";
        info.vendor       = "Groundswell";                      // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC('G', 'Y', 'a', 'S');     // must match plugin.json "uid"
        info.version      = 1000;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        return info;
    }

    static float lfoHz(float plain) { return 0.05f * std::pow(600.0f, clamp(plain * 0.01f, 0.0f, 1.0f)); }        // 0.05..30 Hz
    static int lfoDivision(float plain) { return kNumDivisions - 1 - (int)std::lround(clamp(plain * 0.01f, 0.0f, 1.0f) * (float)(kNumDivisions - 1)); }
    static float levelOf(float percent) { const float v = percent * 0.01f; return v * v; }

    // ----- once per block -------------------------------------------------------------------------
    void readParams(const mpc::ProcessContext& ctx)
    {
        amp_.set(get(pAA), get(pAD), get(pAS) * 0.01f, get(pAR), tickRate_);
        sub_.set(get(pSA), get(pSD), get(pSS) * 0.01f, get(pSR), tickRate_);
        const float slide = get(pSlide);
        slideOn_ = slide >= 1.0f;
        slideK_   = slideOn_ ? Env::rateOf(slide, 4.0f, tickRate_) : 1.0f;                       // 98 % there in Slide
        decayK_   = Env::rateOf(get(pDecay), 3.0f, tickRate_);
        accFiltK_ = Env::rateOf(std::fmin(get(pDecay), 200.0f), 3.0f, tickRate_);                // an accent snaps shut quickly
        fattackK_ = Env::rateOf(get(pFiltA), 1.4663f, tickRate_);
        accK_     = Env::rateOf(200.0f, 3.0f, tickRate_);
        capIn_    = 1.0f / (0.14f * tickRate_);
        capOut_   = Env::rateOf(40.0f * std::pow(25.0f, get(pBuild) * 0.01f), 1.0f, tickRate_);  // empties in 40 ms .. 1 s
        punchK_   = Env::rateOf(get(pPunchTime), 3.0f, tickRate_);
        smoothK_  = Env::rateOf(12.0f, 1.0f, tickRate_);
        hpG_ = std::tan(kPi * get(pSplit) / os_); hpA_ = 1.0f / (1.0f + hpG_ * (hpG_ + kSqrt2));
        toneC_ = 1.0f - std::exp(-kTwoPi * 300.0f * std::pow(66.0f, get(pTone) * 0.01f) / os_);  // 300 Hz .. 19.8 kHz

        const mpc::Transport& t = ctx.transport;
        const double bpm = t.tempoValid ? t.bpm : 120.0;
        if (getBool(pLfoSync))
        {
            const float beats = divisionBeats(lfoDivision(get(pLfoRate)));
            lfoInc_ = beatsToHz(beats, bpm) / tickRate_;
            if (t.playing && t.ppqValid)                                                         // locked to the song
            {
                const float ph = ppqPhase(t.ppqPos, beats);
                if (ph < lfoPhase_ - 0.5f) lfoHold_ = rng_.nextBipolar();
                lfoPhase_ = ph;
            }
        }
        else lfoInc_ = lfoHz(get(pLfoRate)) / tickRate_;
        delaySec_ = beatsToSeconds(divisionBeats(getInt(pDelayTime)), bpm);
        while (delaySec_ > 1.95f) delaySec_ *= 0.5f;                                             // the buffer is 2 s: halve, still in time
    }

    // ----- MIDI: one voice, last note wins, held notes are remembered -------------------------------
    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (ev.isNoteOn())          noteOn(ev.note(), ev.velocity());
        else if (ev.isNoteOff())    noteOff(ev.note());
        else if (ev.isPitchBend())  bend_ = (float)ev.pitchBend() / 8192.0f;
        else if (ev.isAftertouch()) press_ = (float)ev.data[1] / 127.0f;
        else if (ev.isController())
        {
            const int v = ev.controllerValue();
            switch (ev.controller())
            {
                case 1:   wheel_ = (float)v / 127.0f; break;
                case 64:  pedal_ = v >= 64; if (!pedal_ && stackSize_ == 0) letGo(); break;
                case 120: stackSize_ = 0; gate_ = false; amp_.kill(); sub_.kill(); break;
                case 123: stackSize_ = 0; letGo(); break;
                default: break;
            }
        }
    }

    void noteOn(int note, int velocity)
    {
        const bool overlapping = gate_ && stackSize_ > 0;
        removeFromStack(note);
        if (stackSize_ == kMaxStack) { for (int i = 1; i < kMaxStack; ++i) stack_[i - 1] = stack_[i]; --stackSize_; }
        stack_[stackSize_++] = note;

        const bool tied = overlapping && slideOn_;
        moveTo(note, tied || (slideOn_ && hasLast_ && getInt(pSlideWhen) == 1));
        vel_ = (float)velocity / 127.0f;
        if (amp_.level < 0.02f && sub_.level < 0.02f) velS_ = vel_;       // otherwise it glides: no step in level
        accented_ = velocity >= getInt(pAccAt);
        if (accented_) accEnv_ = 1.0f;                                    // an accented slide still bites
        if (!tied)
        {
            if (sub_.level < 0.02f) subPhase_ = 0.0f;                     // from silence, every hit starts the same
            amp_.on(); sub_.on();
            punch_ = 1.0f;
            fAttack_ = get(pFiltA) >= 1.0f;
            if (!fAttack_) fenv_ = 1.0f;
        }
        gate_ = hasLast_ = true;
        tickLeft_ = 0;                                                    // act on it now, not at the next tick
    }

    void noteOff(int note)
    {
        const bool wasTop = stackSize_ > 0 && stack_[stackSize_ - 1] == note;
        removeFromStack(note);
        if (stackSize_ == 0) { if (wasTop && !pedal_) letGo(); }
        else if (wasTop) moveTo(stack_[stackSize_ - 1], slideOn_);        // slide back to the key still held
    }
    void letGo() { gate_ = false; amp_.off(); sub_.off(); }
    void moveTo(int note, bool slide)
    {
        pitchTo_ = (float)note;
        float s = (float)(note - 12 * getInt(pSubOct));
        while (s < 23.0f) s += 12.0f;                                     // under 31 Hz nobody hears it: up an octave
        subTo_ = s;
        if (!slide) { pitch_ = pitchTo_; subPitch_ = subTo_; }
    }
    void removeFromStack(int note)
    {
        int w = 0;
        for (int i = 0; i < stackSize_; ++i) if (stack_[i] != note) stack_[w++] = stack_[i];
        stackSize_ = w;
    }

    // ----- control rate ---------------------------------------------------------------------------
    void tick()
    {
        // LFO, wheel and pressure, bend
        lfoPhase_ += lfoInc_;
        if (lfoPhase_ >= 1.0f) { lfoPhase_ -= std::floor(lfoPhase_); lfoHold_ = rng_.nextBipolar(); }
        const float p = lfoPhase_;
        float l;
        switch (getInt(pLfoShape))
        {
            case 0:  l = fastSin01(p); break;
            case 1:  l = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p; break;
            case 2:  l = 1.0f - 2.0f * p; break;
            case 3:  l = p < 0.5f ? 1.0f : -1.0f; break;
            default: l = lfoHold_; break;
        }
        lfo_   += 0.15f * (l - lfo_);                                     // takes the click off the jumps
        mod_   += smoothK_ * (std::fmax(wheel_, press_) - mod_);
        bendS_ += 0.1f * (bend_ - bendS_);

        // Pitch
        pitch_    += slideK_ * (pitchTo_ - pitch_);
        subPitch_ += slideK_ * (subTo_ - subPitch_);
        punch_    -= punchK_ * punch_;
        const float bend = bendS_ * (float)getInt(pBend);
        const float hz = midiToHz(clamp(pitch_ + bend + 12.0f * (float)getInt(pTopOct), 0.0f, 120.0f));
        const float det = 1.0f + get(pDetune) * 0.00057779f;
        inc_[0] = hz / os_; inc_[1] = inc_[0] * det; inc_[2] = inc_[0] / det;
        subInc_ = midiToHz(clamp(subPitch_ + bend + get(pPunch) * punch_, 0.0f, 110.0f)) / sr_;
        shape_ += smoothK_ * (get(pShape) * 0.01f - shape_);
        pw_    += smoothK_ * (get(pWidth) * 0.01f - pw_);
        fat_   += smoothK_ * (get(pFat) * 0.01f - fat_);

        velS_ += smoothK_ * (vel_ - velS_);

        // Accent: a 200 ms bite, and the capacitor it charges
        const float accent = get(pAccent) * 0.01f;
        accEnv_ -= accK_ * accEnv_;
        accCap_ += capIn_ * accEnv_ * (1.0f - accCap_ * 0.55f) - capOut_ * accCap_;
        // Filter envelope
        if (fAttack_) { fenv_ += fattackK_ * (1.3f - fenv_); if (fenv_ >= 1.0f) { fenv_ = 1.0f; fAttack_ = false; } }
        else fenv_ -= (accented_ && accent > 0.0f ? accFiltK_ : decayK_) * fenv_;

        // Cutoff, in octaves
        cutS_  += smoothK_ * (std::log2(get(pCutoff)) - cutS_);
        resoS_ += smoothK_ * (get(pReso) * 0.01f - resoS_);
        const float oct = cutS_ + 0.06f * get(pEnvMod) * fenv_ + accent * (0.9f * accEnv_ + 2.2f * accCap_)
                        + 0.01f * get(pKeyTrack) * (pitch_ - 36.0f) * (1.0f / 12.0f)
                        + 0.03f * get(pVelCut) * velS_ + 0.04f * (get(pWheelCut) * mod_ + get(pLfoCut) * lfo_);
        filter_.set(getInt(pFilter), std::exp2(clamp(oct, 4.0f, 14.2f)), resoS_);

        // Drive, levels
        driveS_ += smoothK_ * (get(pDrive) * 0.01f - driveS_);
        dirt_.set(getInt(pDriveType), driveS_ + 0.01f * get(pAccDrive) * accEnv_);
        topLevel_ += smoothK_ * (levelOf(get(pTopLevel)) - topLevel_);
        subLevel_ += smoothK_ * (levelOf(get(pSubLevel)) - subLevel_);
        topG_.to(amp_.tick() * (0.65f + 0.35f * velS_) * (1.0f + 0.9f * accent * accEnv_));      // into the drive
        subG_.to(sub_.tick() * (0.8f + 0.2f * velS_) * subLevel_ * kSubGain);
        warm_ += smoothK_ * (get(pWarmth) * 0.01f - warm_);
        warmPre_ = 1.0f + 3.0f * warm_; warmBias_ = 0.5f * warm_; warmOff_ = fastTanh(warmBias_);
        warmPost_ = 1.0f / fastTanh(warmPre_);
        masterS_ += smoothK_ * (dbToGain(get(pMaster)) - masterS_);
        master_.to(masterS_);
    }

    // ----- audio rate -----------------------------------------------------------------------------
    static float saw(float t, float dt)             // band-limited, falling back to plain away from the edge
    {
        float y = 2.0f * t - 1.0f;
        if (t < dt)             { const float x = t / dt;          y -= x + x - x * x - 1.0f; }
        else if (t > 1.0f - dt) { const float x = (t - 1.0f) / dt; y -= x * x + x + x + 1.0f; }
        return y;
    }
    // Saw at shape 0; at shape 1 the difference of two saws, which is a pulse of width pw.
    float oscillator(int i)
    {
        const float t = phase_[i], dt = inc_[i];
        float t2 = t + 1.0f - pw_; if (t2 >= 1.0f) t2 -= 1.0f;
        phase_[i] = t + dt >= 1.0f ? t + dt - 1.0f : t + dt;
        return saw(t, dt) - (shape_ > 0.001f ? shape_ * saw(t2, dt) : 0.0f);
    }
    float topSample(float gain)                     // at twice the sample rate
    {
        float x = oscillator(0);
        if (fat_ > 0.001f) x = (x + fat_ * (oscillator(1) + oscillator(2))) * (1.0f / (1.0f + 0.9f * fat_));
        x = dirt_.process(filter_.process(0.5f * x) * gain);
        tone_ += toneC_ * (x - tone_);
        const float high = hpA_ * (tone_ - (hpG_ + kSqrt2) * hp1_ - hp2_);      // Split: a 12 dB high-pass; also removes the drive's DC
        const float band = hpG_ * high + hp1_, low = hpG_ * band + hp2_;
        hp1_ = hpG_ * high + band; hp2_ = hpG_ * band + low;
        return high;
    }
    float subSample()
    {
        const float t = subPhase_;
        subPhase_ += subInc_; if (subPhase_ >= 1.0f) subPhase_ -= 1.0f;
        float x;
        switch (getInt(pSubWave))
        {
            case 0:  x = WavetableSine::lookup(t); break;
            case 1:  x = t < 0.25f ? 4.0f * t : t < 0.75f ? 2.0f - 4.0f * t : 4.0f * t - 4.0f; break;
            default: x = 0.8f * fastTanh(5.0f * WavetableSine::lookup(t)); break;                 // rounded: no aliasing down here
        }
        if (warm_ < 0.001f) return x;
        const float w = (fastTanh(warmPre_ * x + warmBias_) - warmOff_) * warmPost_;
        return x + std::fmin(1.0f, 10.0f * warm_) * (0.9f * w - x);
    }

    void render(mpc::ProcessContext& ctx, int from, int to)
    {
        while (from < to)
        {
            if (tickLeft_ == 0) { tick(); tickLeft_ = kTick; }
            const int len = std::min(to - from, tickLeft_);
            tickLeft_ -= len;
            float L[kTick], R[kTick], S[kTick];
            const bool topOn = amp_.stage != Env::Idle || topG_.v > 1.0e-5f, subOn = sub_.stage != Env::Idle || subG_.v > 1.0e-5f;
            for (int i = 0; i < len; ++i)
            {
                const float g = topG_.next(), sg = subG_.next();
                float y = 0.0f;
                if (topOn) { const float a = topSample(g), b = topSample(g); y = half_.process(a, b) * topLevel_ * kTopGain; }
                L[i] = R[i] = y;
                S[i] = subOn ? subSample() * sg : 0.0f;
            }
            effects(L, R, len);
            float* outL = ctx.outputs[0] + from;
            float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] + from : nullptr;
            for (int i = 0; i < len; ++i)
            {
                const float m = master_.next(), l = soft((L[i] + S[i]) * m), r = soft((R[i] + S[i]) * m);
                if (outR != nullptr) { outL[i] = l; outR[i] = r; } else outL[i] = 0.5f * (l + r);
            }
            from += len;
        }
    }
    // Leaves everything under 0.7 alone and bends the rest so that it never passes 1.
    static float soft(float x)
    {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        const float y = 0.7f + 0.3f * fastTanh((a - 0.7f) * (1.0f / 0.3f));
        return x < 0.0f ? -y : y;
    }

    // An effect's mix glides to its knob; at zero the effect is skipped and its memory cleared once.
    template <typename Fx> static bool fxOn(float& mix, float target, int len, Fx& fx)
    {
        if (mix == 0.0f && target == 0.0f) return false;
        mix += (target - mix) * std::fmin(1.0f, 0.0015f * (float)len);
        if (target == 0.0f && mix < 0.0005f) { mix = 0.0f; fx.reset(); return false; }
        return true;
    }
    void effects(float* L, float* R, int len)
    {
        if (fxOn(chMix_, get(pChorus) * 0.01f, len, chorus_)) chorus_.process(L, R, len, chMix_, 0.55f, 0.55f, Chorus::kChorus);
        if (fxOn(dlMix_, get(pDelay) * 0.01f, len, delay_))   delay_.process(L, R, len, dlMix_ * 0.8f, delaySec_, get(pDelayFb) * 0.01f, 0.55f);
        if (fxOn(rvMix_, get(pReverb) * 0.01f, len, reverb_)) reverb_.process(L, R, len, rvMix_, 0.5f, 0.5f, 10.0f);
    }

#include "Programs.inc"

    static constexpr int kMaxStack = 16;
    static constexpr float kTopGain = 2.1f, kSubGain = 0.95f;

    float sr_ = 44100.0f, os_ = 88200.0f, tickRate_ = 5512.5f;
    int tickLeft_ = 0;

    // Playing
    int stack_[kMaxStack] = {}, stackSize_ = 0;
    bool hasLast_ = false, pedal_ = false, gate_ = false, accented_ = false, slideOn_ = true;
    float pitch_ = 36, pitchTo_ = 36, subPitch_ = 36, subTo_ = 36, vel_ = 0.8f, velS_ = 0.8f;
    float wheel_ = 0, press_ = 0, bend_ = 0, mod_ = 0, bendS_ = 0;

    // Envelopes and modulation
    Env amp_, sub_;
    float fenv_ = 0, accEnv_ = 0, accCap_ = 0, punch_ = 0;
    bool fAttack_ = false;
    float slideK_ = 1, decayK_ = 0, accFiltK_ = 0, fattackK_ = 1, accK_ = 0, capIn_ = 0, capOut_ = 0, punchK_ = 0, smoothK_ = 1;
    float lfo_ = 0, lfoPhase_ = 0, lfoHold_ = 0, lfoInc_ = 0;
    Xorshift32 rng_{0x0BA55u};

    // Top layer
    float phase_[3] = {}, inc_[3] = {}, shape_ = 0, pw_ = 0.5f, fat_ = 0;
    float cutS_ = 8, resoS_ = 0, driveS_ = 0, topLevel_ = 0, tone_ = 0, toneC_ = 1, hp1_ = 0, hp2_ = 0, hpG_ = 0, hpA_ = 1;
    AcidFilter filter_;
    Dirt dirt_;
    HalfBand half_;
    Ramp topG_, subG_, master_;

    // Sub layer
    float subPhase_ = 0, subInc_ = 0, subLevel_ = 0, warm_ = 0, warmPre_ = 1, warmBias_ = 0, warmOff_ = 0, warmPost_ = 1;

    // Effects
    Chorus chorus_;
    PingPongDelay delay_;
    SmallReverb reverb_;
    float chMix_ = 0, dlMix_ = 0, rvMix_ = 0, delaySec_ = 0.3f, masterS_ = 0.7f;
};

} // namespace bass

using bass::BassSynth;
MPC_PLUGIN_ENTRY(BassSynth)
