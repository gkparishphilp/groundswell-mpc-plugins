// Analog Synth (called Analog Synth before 1.2) — a two-oscillator subtractive synth for the MPC, by Groundswell
//
// DESIGN-mpc-synth.md in the grovr repo is the design record, and
// DESIGN-synth.md — grovr's own synth — stays the source of truth for what
// each parameter MEANS. N1 wired the oscillators, the filter, the envelopes,
// voices, glide, level and pan. N2 adds the rest of the signal path: the sub,
// the noise and its colour, FM, ring and the chorus. The two LFOs and the
// four-slot mod matrix are declared and INERT AT THEIR DEFAULTS until N3.
//
// SIGNAL FLOW, per voice:
//
//                     .--- FM (osc2 bends osc1's pitch) ---.
//                     v                                     |
//   OSC 1 --> RING ---+--\                              OSC 2
//   (x osc2, crossfaded)  |                                 |
//   SUB (an octave down) -+--> mix --> FILTER --> x ---------'--> Amp ADSR
//   NOISE --> COLOUR -----'                      ^
//                                                |
//              cutoff <- Filt ADSR * Filter Env (BIPOLAR) + Key Track
//
//   then: sum of voices -> CHORUS -> Level -> DC -> soft clip -> Pan -> L/R
//
// EVERY N2 PART IS BIT-EXACT ABSENT AT ZERO, with no branch to make it so:
// `y + 0.0f * anything` is `y`, and `y*(1-0) + (y*z)*0` is `y`. A patch saved
// before a feature existed must sound unchanged, and the way to be sure is
// arithmetic that cannot do otherwise rather than an `if` somebody can get
// wrong. tests 6 and 6b hold it to that, sample for sample.
//
// THE CONTINUOUS SHAPE KNOB is the one thing the framework does not provide.
// PolyBlepOsc::setWave is a discrete choice; grovr's SHAPE is a position along
// sine -> triangle -> saw -> pulse that blends between neighbours. So each
// oscillator is TWO phase-locked PolyBlepOsc instances, crossfaded. They share
// a frequency and are reset together, so the blend cannot beat against itself.
// This works only because mpc::dsp::Wave's enum order (Sine, Triangle, Saw,
// Square) is already grovr's SHAPE_PATH order — the position IS the wave index.
//
// Rules of the road:
//   * process() runs on the audio thread: no allocation, locks, logging or IO.
//   * Parameter 0 is nudged 0 -> 1 -> 0 by the MPC on every load, so it is the
//     output Level, whose only effect is a gain.
//   * The block size given to prepare() is a MAXIMUM; real blocks are 32..512.

#include "mpc_plugin.h"

#include "dsp/adsr.h"
#include "dsp/delay_line.h"
#include "dsp/noise.h"
#include "dsp/onepole.h"
#include "dsp/lfo.h"
#include "dsp/math.h"
#include "dsp/oscillator.h"
#include "dsp/svf.h"
#include "dsp/voice.h"

#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Parameters. THE ORDER IS THE DESIGN DOC'S TABLE AND IS PERMANENT: the index
// is the identity a saved project refers to. Append only, never reorder.
// ---------------------------------------------------------------------------
enum ParamIndex
{
    kLevel = 0,     // dB   — parameter 0, harmless (see above)
    kPan,           // %    bipolar
    kOsc1Shape,     // %    continuous sine -> triangle -> saw -> pulse
    kOsc1PW,        // %    pulse width, audible on the pulse end of SHAPE
    kOsc1Level,     // %
    kOsc2Shape,     // %
    kOsc2PW,        // %
    kOsc2Level,     // %
    kOsc2Semi,      // semitones, bipolar
    kOsc2Fine,      // cents, bipolar
    kOsc2Fixed,     // bool — osc 2 stops tracking the note (inharmonic FM, N2)
    kSubLevel,      // %    an octave below
    kSubWave,       // choice {Square, Triangle, Sine}
    kNoiseLevel,    // %
    kNoiseColour,   // %    dark -> bright, one pole
    kFM,            // %    osc2 -> osc1 pitch
    kRing,          // %    osc1 * osc2, crossfaded in from dry
    kFilter,        // choice 12 dB / Ladder / Acid / Growl
    kCutoff,        // %    mapped by cutoffHzFor() below
    kReso,          // %
    kDrive,         // %
    kFilterEnv,     // %    BIPOLAR: above opens, below closes
    kKeyTrack,      // %
    kAmpA, kAmpD, kAmpS, kAmpR,
    kFiltA, kFiltD, kFiltS, kFiltR,
    kL1Shape, kL1Rate, kL1Div, kL1Mode,   // N3
    kL2Shape, kL2Rate, kL2Div, kL2Mode,   // N3
    kVoices,        // int 1..8 — 1 is mono, and mono is what glide is for
    kGlide,         // ms
    kChorus,        // %    two counter-swept delays, on the way out
    kSrc1, kDst1, kAmt1,                  // N3, inert by default
    kSrc2, kDst2, kAmt2,
    kSrc3, kDst3, kAmt3,
    kSrc4, kDst4, kAmt4,
    kNumParams
};

constexpr int kMaxVoices = 8;
constexpr int kModSlots  = 4;

// The sub's three waves, in the order the choice parameter lists them, as
// indexes into mpc::dsp::Wave. Square first because that is grovr's default
// and the octave-down square is the classic minisub foundation; Sine is the
// one that matters, being the clean foundation under a bass that a square
// cannot be.
constexpr int kSubWaveToOsc[3] = {
    3,  // Square
    1,  // Triangle
    0,  // Sine
};

// The filter characters. The names are deliberately not "303" and "MS-20".
enum FilterKind { kF12db = 0, kFLadder, kFAcid, kFGrowl };

// ---------------------------------------------------------------------------
// N3: the modulation vocabulary. These are INDEXES INTO THE CHOICE LISTS the
// constructor declares, so they are as permanent as a parameter index — the
// list's length normalises the stored value, and its order gives that value
// its meaning. Append only, exactly like ParamIndex.
// ---------------------------------------------------------------------------
enum ModSource {
    kSrcOff = 0, kSrcLfo1, kSrcLfo2, kSrcFiltEnv, kSrcVel, kSrcKey,
    kSrcRandom, kSrcWheel, kSrcAfter
};
enum ModDest {
    kDstOff = 0, kDstPitch, kDstCutoff, kDstReso, kDstLevel, kDstPW1,
    kDstPW2, kDstFM, kDstRing, kDstOsc1Lvl, kDstOsc2Lvl, kDstSub,
    kDstNoise, kDstPan
};
// An LFO's four modes are two independent questions — is the rate a number of
// hertz or a note division, and does the shape restart on each note — which is
// why there are four and not two parameters' worth.
enum LfoMode { kLfoFree = 0, kLfoRetrig, kLfoSync, kLfoSyncRetrig };
inline bool lfoSynced(int mode)   { return mode == kLfoSync || mode == kLfoSyncRetrig; }
inline bool lfoPerVoice(int mode) { return mode == kLfoRetrig || mode == kLfoSyncRetrig; }

// Beats per cycle for the sync divisions, slowest first so the knob reads
// left-to-right as "faster" — Macro Synth's own table, and the same order as the
// division names the constructor declares.
constexpr float kDivBeats[] = { 16.0f, 8.0f, 4.0f, 3.0f, 2.0f, 1.5f, 1.0f,
                                0.75f, 0.5f, 0.375f, 0.25f, 0.125f };
constexpr int kNumDivs = (int)(sizeof(kDivBeats) / sizeof(kDivBeats[0]));

// THE CUTOFF LAW BELONGS TO THE TYPE, and it carries over from grovr unchanged
// even though the timbre is allowed to drift. "12 dB" keeps 120 + c^2 * 7000
// EXACTLY, because every synth ever saved in grovr was made through it and
// moving the floor would move the corner on all of them. The three four-pole
// characters use a law reaching 18 Hz, which is what "closed" should mean and
// what the original two-pole could never do.
inline float cutoffHzFor(int kind, float c01)
{
    c01 = mpc::dsp::clamp(c01, 0.0f, 1.0f);
    const float floorHz = (kind == kF12db) ? 120.0f : 18.0f;
    const float span    = (kind == kF12db) ? 7000.0f : 7182.0f;
    return floorHz + c01 * c01 * span;
}

// SHAPE -> the two neighbouring waves and the blend between them.
struct ShapeBlend { int lo; int hi; float mix; };
inline ShapeBlend shapeBlend(float shapePercent)
{
    const float p = mpc::dsp::clamp(shapePercent, 0.0f, 100.0f) * 0.01f * 3.0f;
    int lo = (int)p;
    if (lo > 3) lo = 3;
    float mix = p - (float)lo;
    const int hi = lo < 3 ? lo + 1 : 3;
    if (lo == 3) mix = 0.0f;
    return { lo, hi, mix };
}

// One oscillator: two phase-locked PolyBLEP instances crossfaded by SHAPE.
struct ShapedOsc
{
    mpc::dsp::PolyBlepOsc a, b;

    void setSampleRate(double sr) { a.setSampleRate(sr); b.setSampleRate(sr); }
    void resetPhase(float phase01 = 0.0f) { a.resetPhase(phase01); b.resetPhase(phase01); }
    void setFrequency(float hz) { a.setFrequency(hz); b.setFrequency(hz); }
    void setShape(const ShapeBlend& s, float pw)
    {
        a.setWave(s.lo); b.setWave(s.hi);
        a.setPulseWidth(pw); b.setPulseWidth(pw);
        mix_ = s.mix;
    }
    // WIDTH ALONE, for a PW route: setShape re-issues setWave and the blend,
    // which a per-sample modulation has no business touching. PolyBlepOsc
    // clamps to 0.05..0.95 itself, so a route cannot drive the pulse to a
    // constant.
    void setPulseWidth(float pw) { a.setPulseWidth(pw); b.setPulseWidth(pw); }
    // BOTH instances always run, even when the blend is degenerate: skipping
    // one would stop its phase advancing, so the next move of the SHAPE knob
    // would bring it back in at a phase of its own and click.
    float process()
    {
        const float ya = a.process();
        const float yb = b.process();
        return mix_ <= 0.0f ? ya : ya + mix_ * (yb - ya);
    }

private:
    float mix_ = 0.0f;
};

// One voice. The filter is two SVF stages; how many are used, where the
// resonance sits and how hard the input is driven is what separates the four.
struct AnalogVoice
{
    ShapedOsc osc1, osc2;
    mpc::dsp::PolyBlepOsc sub;          // one wave, no blend: the sub is a choice
    mpc::dsp::WhiteNoise noise;
    mpc::dsp::OnePoleLP colour;         // the noise's one pole, dark -> bright
    mpc::dsp::SVF f1, f2;
    mpc::dsp::ADSR amp, fenv;
    // N3. These run ONLY in the retriggering modes; the shared pair above the
    // voice loop serves Free and Sync, so a one-LFO-per-chord patch and a
    // one-LFO-per-note patch are different objects rather than one object with
    // a flag. Both sets are configured every block — see the ⚠️ in process().
    mpc::dsp::LFO lfo[2];
    float rnd = 0.0f;           // one draw per note (see handleMidi)
    float velocity = 0.0f;
    float noteHz = 440.0f;      // the note's own pitch — the glide TARGET
    float glideHz = 440.0f;     // where the glide has got to
    float glideStep = 1.0f;     // per-sample RATIO (see startGlide)
    int   note = 60;

    // GLIDE IS LOG-LINEAR IN PITCH, NOT LINEAR IN HERTZ. A one-pole on the
    // frequency was the first version and it swoops: the approach is a fixed
    // fraction of the remaining HERTZ per sample, so over two octaves the
    // first half of the time covers about five sixths of the distance in
    // pitch. An analog synth glided a control voltage, and CV is volts per
    // octave — log pitch. One ratio per sample is also CHEAPER than a
    // one-pole: a single multiply, with the exp paid once per note.
    //
    // It also makes the parameter honest. `glide` is now the time to ARRIVE,
    // which is what "200 ms" claims; a one-pole's time constant never arrives
    // at all.
    void startGlide(float fromHz, float ms, float sampleRate)
    {
        if (fromHz <= 0.0f || ms <= 0.0f || fromHz == noteHz)
        {
            glideHz = noteHz; glideStep = 1.0f; return;
        }
        glideHz = fromHz;
        const float n = ms * 0.001f * sampleRate;
        glideStep = std::exp(std::log(noteHz / fromHz) / (n < 1.0f ? 1.0f : n));
    }
    // Returns the frequency to play this sample.
    float advanceGlide()
    {
        if (glideHz != noteHz)
        {
            glideHz *= glideStep;
            if (glideStep > 1.0f ? glideHz >= noteHz : glideHz <= noteHz)
                glideHz = noteHz;
        }
        return glideHz;
    }

    void setSampleRate(double sr)
    {
        osc1.setSampleRate(sr); osc2.setSampleRate(sr);
        sub.setSampleRate(sr);
        lfo[0].setSampleRate(sr); lfo[1].setSampleRate(sr);
        f1.setSampleRate(sr);   f2.setSampleRate(sr);
        amp.setSampleRate(sr);  fenv.setSampleRate(sr);
    }
    void reset()
    {
        f1.reset(); f2.reset();
        amp.reset(); fenv.reset();
        osc1.resetPhase(); osc2.resetPhase(); sub.resetPhase();
        colour.reset();
        // ⚠️ THE PER-VOICE LFOs ARE DELIBERATELY NOT RESET HERE. A voice's LFO
        // phase belongs to the LFO's MODE, not to the voice lifecycle, and
        // resetting it here made `Retrig` work by accident: every freed slot
        // goes through this function, and VoiceAllocator::findFree only ever
        // hands back an inactive one, so the explicit retrigger at note-on was
        // unreachable-as-behaviour and a mutation deleting it changed nothing.
        // Found by the N3 mutation round, which is the only way a redundancy
        // like this shows: both the code and the test were right, and the
        // behaviour did not depend on either. Moving it makes note-on the one
        // place that decides, which is also where the mode is known.
        rnd = 0.0f;
        velocity = 0.0f;
    }
};

} // namespace

class AnalogSynth : public mpc::Plugin
{
public:
    AnalogSynth() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;

        // ---- output ------------------------------------------------------
        // Parameter 0. The host nudges it on every load, so it must be
        // harmless: a gain has no side effects.
        addParam(floatParam("level", "Level", -40.0f, 6.0f, 0.0f, "dB", 1));
        addParam(floatParam("pan",   "Pan",  -100.0f, 100.0f, 0.0f, "%", 0));

        // ---- the two oscillators -----------------------------------------
        // SHAPE is a POSITION, not a wave name: 0 is a sine, 100 a pulse, and
        // everything between blends the two it sits between.
        addParam(floatParam("o1shape", "Osc1 Shape", 0.0f, 100.0f, 66.7f, "%", 1));
        addParam(floatParam("o1pw",    "Osc1 PW",    5.0f,  95.0f, 50.0f, "%", 0));
        addParam(floatParam("o1level", "Osc1 Level", 0.0f, 100.0f, 80.0f, "%", 0));
        addParam(floatParam("o2shape", "Osc2 Shape", 0.0f, 100.0f, 66.7f, "%", 1));
        addParam(floatParam("o2pw",    "Osc2 PW",    5.0f,  95.0f, 50.0f, "%", 0));
        addParam(floatParam("o2level", "Osc2 Level", 0.0f, 100.0f, 0.0f,  "%", 0));
        addParam(intParam  ("o2semi",  "Osc2 Semi", -24, 24, 0, "st"));
        addParam(floatParam("o2fine",  "Osc2 Fine", -50.0f, 50.0f, 0.0f, "ct", 0));
        addParam(boolParam ("o2fixed", "Osc2 Fixed", false));

        // ---- the other two sources, and the cross-modulation -------------
        addParam(floatParam ("sublevel", "Sub Level",    0.0f, 100.0f, 0.0f, "%", 0));
        // ⚠️ THREE WAVES, NOT TWO. DESIGN-mpc-synth.md's table said
        // {Sine, Square} and grovr's own `subWave` is
        // ["square", "triangle", "sine"] — and that doc is explicit that
        // where the two disagree about what a parameter MEANS, grovr wins and
        // this is a port. Caught in N2 and fixed here rather than later
        // because a choice parameter's stored value is NORMALISED against the
        // length of this list: adding a third choice after release would turn
        // every saved "Square" into a "Sine". The order and the default are
        // grovr's own, so N4's migration is an index lookup.
        addParam(choiceParam("subwave",  "Sub Wave", {"Square", "Triangle", "Sine"}, 0));
        addParam(floatParam ("noiselvl", "Noise Level",  0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("noisecol", "Noise Colour", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(floatParam ("fm",       "FM",   0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("ring",     "Ring", 0.0f, 100.0f, 0.0f, "%", 0));

        // ---- the filter ---------------------------------------------------
        addParam(choiceParam("filter", "Filter", {"12 dB", "Ladder", "Acid", "Growl"}, kF12db));
        addParam(floatParam ("cutoff", "Cutoff", 0.0f, 100.0f, 70.0f, "%", 0));
        addParam(floatParam ("reso",   "Reso",   0.0f, 100.0f, 10.0f, "%", 0));
        addParam(floatParam ("drive",  "Drive",  0.0f, 100.0f, 0.0f,  "%", 0));
        // BIPOLAR, and that is load-bearing: 0 is no filter envelope at all,
        // above opens the filter on each note, BELOW CLOSES IT. A unipolar
        // version cannot make the downward sweep, which is how a pad blooms
        // inward and how a bass thumps shut.
        addParam(floatParam ("fenv",   "Filter Env", -100.0f, 100.0f, 55.0f, "%", 0));
        addParam(floatParam ("keytrk", "Key Track",  0.0f, 100.0f, 0.0f, "%", 0));

        // ---- the two envelopes --------------------------------------------
        addParam(logParam  ("ampa", "Amp Attack",  1.0f, 10000.0f, 3.0f,   "ms", 0));
        addParam(logParam  ("ampd", "Amp Decay",   1.0f, 10000.0f, 400.0f, "ms", 0));
        addParam(floatParam("amps", "Amp Sustain", 0.0f, 100.0f,  70.0f,   "%",  0));
        addParam(logParam  ("ampr", "Amp Release", 1.0f, 10000.0f, 300.0f, "ms", 0));
        addParam(logParam  ("fa",   "Filt Attack",  1.0f, 10000.0f, 3.0f,   "ms", 0));
        addParam(logParam  ("fd",   "Filt Decay",   1.0f, 10000.0f, 300.0f, "ms", 0));
        addParam(floatParam("fs",   "Filt Sustain", 0.0f, 100.0f,   0.0f,   "%",  0));
        addParam(logParam  ("fr",   "Filt Release", 1.0f, 10000.0f, 200.0f, "ms", 0));

        // ---- N3: the LFOs, declared, inert --------------------------------
        // Macro Synth's own vocabulary, so two Groundswell plugins read the same way.
        const std::vector<std::string> shapes = mpc::dsp::LFO::shapeNames();
        const std::vector<std::string> divs = {
            "4 bars", "2 bars", "1 bar", "1/2.", "1/2", "1/4.",
            "1/4", "1/8.", "1/8", "1/16.", "1/16", "1/32" };
        const std::vector<std::string> modes = { "Free", "Retrig", "Sync", "Sync Rtg" };
        addParam(choiceParam("l1shape", "LFO1 Shape", shapes, 0));
        addParam(logParam   ("l1rate",  "LFO1 Rate", 0.02f, 30.0f, 2.0f, "Hz", 2));
        addParam(choiceParam("l1div",   "LFO1 Div", divs, 6));      // 1/4
        addParam(choiceParam("l1mode",  "LFO1 Mode", modes, 0));
        addParam(choiceParam("l2shape", "LFO2 Shape", shapes, 1));
        addParam(logParam   ("l2rate",  "LFO2 Rate", 0.02f, 30.0f, 0.3f, "Hz", 2));
        addParam(choiceParam("l2div",   "LFO2 Div", divs, 2));      // 1 bar
        addParam(choiceParam("l2mode",  "LFO2 Mode", modes, 0));

        // ---- voicing ------------------------------------------------------
        addParam(intParam  ("voices", "Voices", 1, kMaxVoices, kMaxVoices));
        // Skewed: the useful glides are short, so give the low end the travel.
        addParam(floatParam("glide",  "Glide", 0.0f, 1000.0f, 0.0f, "ms", 0, 0.5f));
        addParam(floatParam("chorus", "Chorus", 0.0f, 100.0f, 0.0f, "%", 0));

        // ---- N3: four slots, EVERY ONE INERT BY DEFAULT -------------------
        const std::vector<std::string> srcs = {
            "Off", "LFO 1", "LFO 2", "Filt Env", "Velocity", "Key", "Random",
            "Mod Wheel", "Aftertouch" };
        const std::vector<std::string> dests = {
            "Off", "Pitch", "Cutoff", "Reso", "Level", "Osc1 PW", "Osc2 PW",
            "FM", "Ring", "Osc1 Level", "Osc2 Level", "Sub", "Noise", "Pan" };
        static const char* const ids[kModSlots][3] = {
            {"src1", "dst1", "amt1"}, {"src2", "dst2", "amt2"},
            {"src3", "dst3", "amt3"}, {"src4", "dst4", "amt4"} };
        static const char* const names[kModSlots][3] = {
            {"Src 1", "Dst 1", "Amt 1"}, {"Src 2", "Dst 2", "Amt 2"},
            {"Src 3", "Dst 3", "Amt 3"}, {"Src 4", "Dst 4", "Amt 4"} };
        for (int i = 0; i < kModSlots; ++i)
        {
            addParam(choiceParam(ids[i][0], names[i][0], srcs, 0));
            addParam(choiceParam(ids[i][1], names[i][1], dests, 0));
            addParam(floatParam (ids[i][2], names[i][2], -100.0f, 100.0f, 0.0f, "%", 0));
        }

        addPrograms();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sampleRate_ = (float)sampleRate;
        for (AnalogVoice& v : voices_) v.setSampleRate(sampleRate);
        // WITHOUT THIS the blocker runs on its built-in coefficient, which is
        // tuned for 44.1 kHz — a corner that moves with the sample rate, and a
        // bug that works by luck rather than failing.
        dcL_.prepare(sampleRate, 10.0f);
        dcR_.prepare(sampleRate, 10.0f);
        for (mpc::dsp::LFO& l : shared_) l.setSampleRate(sampleRate);
        // THE ONLY ALLOCATION, and it is here rather than in process() for
        // that reason. 50 ms covers the longer tap plus its full sweep.
        const int chLen = (int)(sampleRate * 0.05) + 1;
        ch1L_.prepare(chLen); ch2L_.prepare(chLen);
        ch1R_.prepare(chLen); ch2R_.prepare(chLen);
        chInc_ = 0.55f / (float)sampleRate;
        // How long the chorus needs to empty after the last voice stops. The
        // longer tap is 24 ms and it sweeps 4 ms either way, so 30 ms of
        // zeros written in is enough for every read to land on one.
        chFlush_ = (int)(sampleRate * 0.03) + 2;
        alloc_.setBendRange(2.0f);
        reset();
    }

    void reset() override
    {
        for (AnalogVoice& v : voices_) v.reset();
        alloc_.reset();
        dcL_.reset(); dcR_.reset();
        ch1L_.reset(); ch2L_.reset();
        ch1R_.reset(); ch2R_.reset();
        chPhase_ = 0.0f;
        for (mpc::dsp::LFO& l : shared_) l.reset();
        wheel_ = 0.0f;
        after_ = 0.0f;
        silentFor_ = chFlush_ + 1;
        gain_ = mpc::dsp::dbToGain(get(kLevel));
        lastHz_ = -1.0f;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        using mpc::dsp::clamp;

        const int numFrames = ctx.numFrames;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;

        // ---- read the block's parameters once ---------------------------
        const float targetGain = mpc::dsp::dbToGain(get(kLevel));
        float panL = 0.70710678f, panR = 0.70710678f;
        mpc::dsp::equalPowerPan(get(kPan) * 0.01f, panL, panR);

        const ShapeBlend s1 = shapeBlend(get(kOsc1Shape));
        const ShapeBlend s2 = shapeBlend(get(kOsc2Shape));
        const float pw1  = get(kOsc1PW) * 0.01f;
        const float pw2  = get(kOsc2PW) * 0.01f;
        const float lvl1 = get(kOsc1Level) * 0.01f;
        const float lvl2 = get(kOsc2Level) * 0.01f;
        const float o2ratio = mpc::dsp::semitonesToRatio((float)getInt(kOsc2Semi))
                            * mpc::dsp::centsToRatio(get(kOsc2Fine));
        const bool  o2fixed = getBool(kOsc2Fixed);
        // grovr's own scale for the sub, carried over: `(p.sub||0) * 0.55`.
        const float sub01    = get(kSubLevel) * 0.01f;
        const int   subWave  = kSubWaveToOsc[clamp(getInt(kSubWave), 0, 2)];
        // 2.0, AND IT IS A CALIBRATION RATHER THAN A GUESS. A mixer means
        // that each source at full is a peer of the others, and white noise
        // starts behind: its energy is spread to Nyquist while a saw's is
        // piled on the first few harmonics, so the filter — which cannot open
        // past 7.1 kHz — throws away most of the noise and little of the
        // tone. Measured at full with the filter wide: saw 0.1747, sub 0.1702,
        // noise 0.1678. Everything at full together peaks at 0.707, so the
        // soft clip is still barely touched. Without this a pure-noise patch
        // sat 12 dB down and grovr's Wind — no oscillators at all, noise
        // through a drifting filter — was not reachable.
        const float noise01  = get(kNoiseLevel) * 0.01f;
        // One pole, swept 40 Hz to 18 kHz: at the top it is open and the noise
        // is white, which is what "bright" means here. The doc says one pole
        // and this is one pole — no crossfade with a high-passed copy, which
        // would be a different and louder control.
        const float noiseHz  = 40.0f * std::pow(450.0f, clamp(get(kNoiseColour) * 0.01f, 0.0f, 1.0f));
        // FM depth in HERTZ, quadratic on the knob, scaled by the note:
        // grovr's `fm * fm * midiHz(note) * 10`. Quadratic because the useful
        // settings are all near the bottom; scaled by the note because a fixed
        // deviation is a different interval at every pitch.
        const float fm01     = clamp(get(kFM) * 0.01f, 0.0f, 1.0f);
        const float ring     = clamp(get(kRing) * 0.01f, 0.0f, 1.0f);

        const int   fkind   = clamp(getInt(kFilter), 0, 3);
        const float cut01   = get(kCutoff) * 0.01f;
        const float reso    = clamp(get(kReso) * 0.01f, 0.0f, 1.0f);
        const float drive01 = clamp(get(kDrive) * 0.01f, 0.0f, 1.0f);
        const float fenvAmt = clamp(get(kFilterEnv) * 0.01f, -1.0f, 1.0f);
        const float keytrk  = clamp(get(kKeyTrack) * 0.01f, 0.0f, 1.0f);

        // THE CHORUS IS grovr's, NUMBER FOR NUMBER: two delays at 18 and
        // 24 ms, one 0.55 Hz sine sweeping them in OPPOSITE directions by up
        // to 4 ms, and one knob driving both the sweep width and the wet
        // level. Counter-swept is the whole trick — the two taps drift apart
        // and back, so the ear hears movement rather than one detuned copy.
        // The dry is untouched, which is what keeps the knob safe at any
        // setting and bit-exact at zero.
        const float chDepth = clamp(get(kChorus) * 0.01f, 0.0f, 1.0f);
        const float chSweep = chDepth * 0.004f * sampleRate_;
        const float chBase1 = 0.018f * sampleRate_;
        const float chBase2 = 0.024f * sampleRate_;
        const float chWet   = (chDepth * 1.6f < 1.0f ? chDepth * 1.6f : 1.0f) * 0.5f;

        // ---- N3: the two LFOs -------------------------------------------
        const int   lMode[2]  = { clamp(getInt(kL1Mode), 0, 3), clamp(getInt(kL2Mode), 0, 3) };
        const int   lShape[2] = { getInt(kL1Shape), getInt(kL2Shape) };
        const float lHz[2]    = { get(kL1Rate), get(kL2Rate) };
        const float lBeats[2] = { kDivBeats[clamp(getInt(kL1Div), 0, kNumDivs - 1)],
                                  kDivBeats[clamp(getInt(kL2Div), 0, kNumDivs - 1)] };
        const bool  lSync[2]  = { lfoSynced(lMode[0]), lfoSynced(lMode[1]) };
        const bool  lVoice[2] = { lfoPerVoice(lMode[0]), lfoPerVoice(lMode[1]) };
        const double bpm = ctx.transport.valid && ctx.transport.tempoValid
                         && ctx.transport.bpm > 1.0 ? ctx.transport.bpm : 120.0;
        const bool locked = ctx.transport.valid && ctx.transport.playing
                         && ctx.transport.ppqValid;

        auto setupLfo = [&](mpc::dsp::LFO& l, int i) {
            l.setShape(lShape[i]);
            if (lSync[i]) l.setTempoSync(bpm, lBeats[i]);
            else          l.setFrequency(lHz[i]);
        };
        // ⚠️ BOTH SETS, EVERY BLOCK. The per-voice LFOs are separate objects
        // from the shared pair, so an LFO configured only in one place runs at
        // the class's own default shape and rate in the other two of the four
        // modes. That is exactly how it shipped in Reef: four knobs with no
        // effect under `Retrig` and `Sync Rtg`, no crash and no warning,
        // because there was no difference for a test to see. Configured
        // unconditionally rather than per mode, so switching modes mid-note
        // cannot land on a stale object either.
        for (AnalogVoice& v : voices_)
            for (int i = 0; i < 2; ++i) setupLfo(v.lfo[i], i);
        for (int i = 0; i < 2; ++i)
        {
            setupLfo(shared_[i], i);
            // ⚠️ ONLY THE SHARED SYNCED MODE RE-LOCKS TO THE SONG POSITION.
            // `Sync Rtg` is synced in RATE and started by its note, so
            // dragging its phase back to the bar every block is precisely
            // what the retrigger was asked not to do.
            //
            // The load-bearing half is that syncToPpq must never reach a
            // PER-VOICE LFO: mutation-checked, and a version that locked
            // those too failed test 8g2 immediately. The `lMode[i] ==
            // kLfoSync` half is defensive — in `Sync Rtg` the voice reads
            // v.lfo[i] and never looks at the shared object, so locking it
            // changes nothing, and that mutation survives. Kept because the
            // invariant then reads as one sentence instead of two.
            if (lSync[i] && lMode[i] == kLfoSync && locked)
                shared_[i].syncToPpq(ctx.transport.ppqPos);
        }

        // ---- N3: the four slots -----------------------------------------
        // Read once; the per-sample loop only dispatches on them. An amount
        // of exactly zero is a slot that is OFF, which is what makes every
        // default patch bit-exact against N2 without a branch anywhere in the
        // arithmetic below.
        int mSrc[kModSlots], mDst[kModSlots];
        float mAmt[kModSlots];
        bool anyMod = false, panMod = false;
        for (int m = 0; m < kModSlots; ++m)
        {
            mSrc[m] = getInt(kSrc1 + m * 3);
            mDst[m] = getInt(kDst1 + m * 3);
            mAmt[m] = get(kAmt1 + m * 3) * 0.01f;
            const bool live = mSrc[m] != kSrcOff && mDst[m] != kDstOff && mAmt[m] != 0.0f;
            if (!live) continue;
            anyMod = true;
            if (mDst[m] == kDstPan) panMod = true;
        }

        voiceLimit_ = clamp(getInt(kVoices), 1, kMaxVoices);
        // Read here so a note-on in this block starts with the knob's value;
        // the glide itself is set up once per note, in handleMidi.
        glideMs_ = get(kGlide);

        for (AnalogVoice& v : voices_)
        {
            v.amp.set(get(kAmpA), get(kAmpD), get(kAmpS) * 0.01f, get(kAmpR));
            v.fenv.set(get(kFiltA), get(kFiltD), get(kFiltS) * 0.01f, get(kFiltR));
            v.osc1.setShape(s1, pw1);
            v.osc2.setShape(s2, pw2);
            v.sub.setWave(subWave);
            v.colour.setCutoff(noiseHz, sampleRate_);
        }

        // ---- walk the block, honouring MIDI sample offsets ---------------
        int frame = 0, midiIndex = 0;
        while (frame < numFrames)
        {
            while (midiIndex < ctx.numMidiEvents && ctx.midi[midiIndex].sampleOffset <= frame)
            {
                handleMidi(ctx.midi[midiIndex]);
                ++midiIndex;
            }
            int segmentEnd = numFrames;
            if (midiIndex < ctx.numMidiEvents)
                segmentEnd = clamp(ctx.midi[midiIndex].sampleOffset, frame + 1, numFrames);

            const float bend = alloc_.bendRatio();

            for (int i = frame; i < segmentEnd; ++i)
            {
                gain_ += 0.002f * (targetGain - gain_);
                float mixL = 0.0f, mixR = 0.0f;
                int sounding = 0;

                // ONCE PER SAMPLE, before any voice reads them. Advanced
                // inside the voice loop they would run at eight times the
                // rate on an eight-note chord, which is the one thing
                // "shared" has to mean.
                const float sharedVal[2] = { shared_[0].process(), shared_[1].process() };

                for (int vi = 0; vi < kMaxVoices; ++vi)
                {
                    AnalogVoice& v = voices_[vi];
                    if (!v.amp.isActive()) continue;
                    ++sounding;

                    // THE FILTER ENVELOPE IS READ FIRST because it is also a
                    // mod SOURCE, and a route from it to FM or to Ring has to
                    // be known before osc1 runs. Same call, same sample as
                    // N2 — only the line it sits on moved.
                    const float fe = v.fenv.process();

                    // Per-voice LFOs advance for a SOUNDING voice only: the
                    // `isActive` continue above means an idle voice's LFO does
                    // not creep forward while silent, so a retriggered one
                    // starts where its note put it.
                    const float voiceLfo[2] = {
                        lVoice[0] ? v.lfo[0].process() : sharedVal[0],
                        lVoice[1] ? v.lfo[1].process() : sharedVal[1] };

                    // ---- this voice's modulation ------------------------
                    // EVERY OFFSET STARTS AT ZERO and is ADDED to a local
                    // copy; the parameters themselves are never written, so
                    // the panel keeps showing what was set. That is the only
                    // way a knob and a modulated value can coexist.
                    //
                    // The scales are WHAT 100 % MEANS for each destination,
                    // and they are grovr's own JS numbers (`modTarget` in
                    // v3_audio.js) wherever grovr had one, so a patch that
                    // moves from a grovr track to an Analog Synth track feels the
                    // same. Where it could not have had one — PW, whose JS
                    // number was a Web Audio delay time, and Cutoff, whose
                    // was absolute hertz against a knob that is a position —
                    // the comment says what was done instead.
                    float mPitch = 0.0f, mCut = 0.0f, mReso = 0.0f, mLvl = 0.0f;
                    float mPw1 = 0.0f, mPw2 = 0.0f, mFM = 0.0f, mRing = 0.0f;
                    float mL1 = 0.0f, mL2 = 0.0f, mSub = 0.0f, mNoise = 0.0f;
                    float mPan = 0.0f;
                    if (anyMod)
                    {
                        for (int m = 0; m < kModSlots; ++m)
                        {
                            if (mSrc[m] == kSrcOff || mDst[m] == kDstOff
                                || mAmt[m] == 0.0f) continue;
                            float sv = 0.0f;
                            switch (mSrc[m])
                            {
                                case kSrcLfo1:    sv = voiceLfo[0]; break;
                                case kSrcLfo2:    sv = voiceLfo[1]; break;
                                case kSrcFiltEnv: sv = fe; break;
                                case kSrcVel:     sv = v.velocity; break;
                                // grovr's own law: middle C is neutral and
                                // two octaves either way is full scale.
                                case kSrcKey:     sv = ((float)v.note - 60.0f) / 24.0f; break;
                                case kSrcRandom:  sv = v.rnd; break;
                                case kSrcWheel:   sv = wheel_; break;
                                case kSrcAfter:   sv = after_; break;
                                default: break;
                            }
                            const float a = mAmt[m] * sv;
                            switch (mDst[m])
                            {
                                case kDstPitch:   mPitch += a * 12.0f; break;   // grovr's 1200 cents
                                // ⚠️ POSITION, NOT HERTZ. grovr modulated the
                                // cutoff by +-4000 Hz absolute, which on this
                                // law (120 + c^2 * 7000) throws the filter
                                // wide open from anywhere near the bottom and
                                // barely moves it near the top. Modulating the
                                // KNOB means a sweep sounds like the same sweep
                                // wherever it starts. The number is grovr's
                                // own, converted: dHz/dc is 2c * 7000, so at a
                                // mid knob +-0.57 of position IS +-4000 Hz.
                                case kDstCutoff:  mCut  += a * 0.6f; break;
                                case kDstReso:    mReso += a * 0.5f; break;
                                case kDstLevel:   mLvl  += a * 0.4f; break;
                                // Half the 0.05..0.95 span. grovr's JS number
                                // was 1/f, the delay time of a Web Audio
                                // phase-shift trick that built its pulse out
                                // of two saws; Analog Synth's PW is the pulse's own
                                // width and that number means nothing here.
                                case kDstPW1:     mPw1 += a * 0.45f; break;
                                case kDstPW2:     mPw2 += a * 0.45f; break;
                                // grovr's full route added 4 * f of deviation.
                                // The knob is quadratic, so 0.63 squared times
                                // ten is that same 4 * f.
                                case kDstFM:      mFM   += a * 0.63f; break;
                                // ⚠️ ANALOG SYNTH'S RING ROUTE MOVES THE WHOLE
                                // CROSSFADE, where grovr's moved the wet gain
                                // only and left the dry at the knob's value.
                                // That was a limitation of the graph rather
                                // than a decision — two gain nodes, one
                                // reachable — so a full route in grovr never
                                // got to a full ring and here it does.
                                case kDstRing:    mRing += a * 0.8f; break;
                                case kDstOsc1Lvl: mL1   += a * 0.8f; break;
                                case kDstOsc2Lvl: mL2   += a * 0.8f; break;
                                case kDstSub:     mSub  += a * 0.8f; break;
                                case kDstNoise:   mNoise += a * 0.8f; break;
                                case kDstPan:     mPan  += a; break;
                                default: break;
                            }
                        }
                    }

                    // glide, then the sources. OSC 2 IS COMPUTED FIRST because
                    // it is the modulator: FM aims its output at osc1's
                    // frequency and ring multiplies osc1 by it, so osc1 cannot
                    // be evaluated until osc2 has spoken. It also means osc2
                    // must EXIST while inaudible — the classic two-operator FM
                    // patch is a silent modulator and an audible carrier, and
                    // a synth that skipped a source at zero level could not
                    // make it. Here it always runs, so that is free.
                    // x 1.0f IS EXACT for every finite float, so an
                    // unrouted Pitch costs the multiply and changes nothing.
                    const float hz = v.advanceGlide() * bend
                                   * (mPitch == 0.0f ? 1.0f
                                      : mpc::dsp::semitonesToRatio(mPitch));
                    // A PW route is a CALL rather than arithmetic, so this one
                    // does need the test: issuing it with the block's own
                    // value would be harmless but pointless, eight times a
                    // sample.
                    if (mPw1 != 0.0f) v.osc1.setPulseWidth(pw1 + mPw1);
                    if (mPw2 != 0.0f) v.osc2.setPulseWidth(pw2 + mPw2);
                    v.osc2.setFrequency(o2fixed ? 261.6256f * o2ratio : hz * o2ratio);
                    const float y2 = v.osc2.process();

                    // FM: the deviation is in hertz and it is osc2's RAW
                    // output, before its level — a modulator turned down is
                    // still a modulator.
                    const float fmv = mFM == 0.0f ? fm01
                                     : mpc::dsp::clamp(fm01 + mFM, 0.0f, 1.0f);
                    v.osc1.setFrequency(hz + fmv * fmv * v.noteHz * 10.0f * y2);
                    float y1 = v.osc1.process();

                    // RING CROSSFADES osc1 from dry to osc1 x osc2, which is
                    // what grovr's knob does. It touches osc1 only: osc2 keeps
                    // its own level path, so a ring patch can still have the
                    // modulator in the mix.
                    const float ringv = mRing == 0.0f ? ring
                                      : mpc::dsp::clamp(ring + mRing, 0.0f, 1.0f);
                    y1 = y1 * (1.0f - ringv) + (y1 * y2) * ringv;

                    v.sub.setFrequency(hz * 0.5f);
                    const float n = v.colour.process(v.noise.process());

                    // A NEGATIVE LEVEL IS A PHASE INVERSION DRESSED AS A
                    // VOLUME, so the four source levels floor at zero. Adding
                    // 0.0f is exact, and so is max(x, 0) on a knob value that
                    // is already non-negative — an unrouted patch is
                    // untouched.
                    auto lvlOf = [](float base, float m) {
                        const float x = base + m;
                        return x < 0.0f ? 0.0f : x;
                    };
                    const float raw = y1 * lvlOf(lvl1, mL1) + y2 * lvlOf(lvl2, mL2)
                                    + v.sub.process() * lvlOf(sub01, mSub) * 0.55f
                                    + n * lvlOf(noise01, mNoise) * 2.0f;

                    // the filter envelope (BIPOLAR) plus key tracking
                    const float c = cut01 + mCut + fenvAmt * fe
                                  + keytrk * ((float)v.note - 60.0f) * (1.0f / 60.0f);

                    const float y = runFilter(v, fkind, raw, cutoffHzFor(fkind, c),
                                              mReso == 0.0f ? reso
                                                : mpc::dsp::clamp(reso + mReso, 0.0f, 1.0f),
                                              drive01);
                    const float amp = y * v.amp.process() * v.velocity
                                    * lvlOf(1.0f, mLvl);

                    // ⚠️ CENTRE IS EXACTLY {1, 1}, BY BRANCH AND NOT BY
                    // ARITHMETIC. The tidy version had no special case —
                    // equal-power at pan 0 is 0.707 each and x1.414 is unity —
                    // but cos(pi/4) * 1.41421356f is 0.99999994, not 1. Reef
                    // measured the same thing: without the branch every sample
                    // of every patch that exists moves by about -132 dB, for a
                    // feature none of them use.
                    //
                    // NO TEST HOLDS THIS AND THE MUTATION SURVIVES, which is
                    // worth saying rather than leaving somebody to discover.
                    // Seeing the difference needs an absolute reference — a
                    // golden sample value measured against a build from before
                    // the change — because both channels move together and
                    // every relative comparison the suite makes is between two
                    // renders of the MUTATED engine. A golden value would fire
                    // on every legitimate change after it and be deleted for
                    // being noise. The branch stays for the second reason as
                    // well: it skips two transcendentals per voice per sample
                    // in the case that is almost always the one.
                    float vl = 1.0f, vr = 1.0f;
                    if (panMod && mPan != 0.0f)
                    {
                        const float vp = mpc::dsp::clamp(mPan, -1.0f, 1.0f);
                        mpc::dsp::equalPowerPan(vp, vl, vr);
                        vl *= 1.41421356f; vr *= 1.41421356f;
                    }
                    mixL += amp * vl;
                    mixR += amp * vr;

                    if (!v.amp.isActive()) { alloc_.voiceFinished(vi); v.reset(); }
                }

                // GAIN STAGING, AND WHY IT IS NOT WORST-CASE HEADROOM.
                // Eight voices with both oscillators at full is a legal patch
                // and it sums to about 7. Scaling so THAT cannot clip puts one
                // note 26 dB down — measured, with the Init program — which is
                // a synth too quiet to play next to a kit, and nobody reaches
                // for the quiet one twice. So the factor suits ONE note and the
                // master is soft-clipped instead: cubic, within 0.05 % of
                // straight through below 0.2 and saturating at 1.5, so an
                // ordinary patch is untouched and an extreme one distorts
                // rather than wrapping. The Level knob is right there.
                // NOTHING SOUNDING IS EXACTLY ZERO, and the DC blocker is
                // retired with it. Left running it decays by r per sample for
                // ever: inaudible, but it reaches float denormals about a
                // second into the silence and then every block pays for
                // arithmetic nobody can hear. It also means "the release
                // reached zero" is a claim the output can actually make —
                // which is the thing test 3 exists to check. The voice itself
                // snapped off at the envelope's own -66 dB floor one sample
                // earlier, so there is no step here that it did not make.
                //
                // ⚠️ BUT NOT UNTIL THE CHORUS HAS EMPTIED. In N1 this fired on
                // the first silent sample, which was right when nothing came
                // after the voices. With a 24 ms delay line behind them it
                // would cut the chorus off mid-tail — a click at the end of
                // every note, at exactly the setting that is meant to make
                // the sound smoother.
                silentFor_ = sounding > 0 ? 0 : silentFor_ + 1;
                if (sounding == 0 && silentFor_ > chFlush_)
                {
                    ch1L_.reset(); ch2L_.reset();
                    ch1R_.reset(); ch2R_.reset();
                    // The reset is DEFENSIVE and no test can justify it: the
                    // short-circuit already writes zero, so all it changes is
                    // a frozen y1_ re-injected at the next note-on, bounded by
                    // the envelope's own -66 dB floor. Mutation-checked and it
                    // survives. Kept because it makes the invariant simple —
                    // silence means the blocker holds nothing — not because
                    // anything can hear it.
                    dcL_.reset(); dcR_.reset();
                    outL[i] = 0.0f;
                    if (outR) outR[i] = 0.0f;
                    continue;
                }

                // CHORUS, on the voice's way out and before Level, which is
                // where grovr puts it: the knob after it is the track's.
                chPhase_ += chInc_;
                if (chPhase_ >= 1.0f) chPhase_ -= 1.0f;
                const float chLfo = mpc::dsp::fastSin01(chPhase_);
                const float d1 = chBase1 + chSweep * chLfo;
                const float d2 = chBase2 - chSweep * chLfo;
                // ONE LFO, BOTH CHANNELS, same topology. The two sides are
                // separate delay lines carrying separate signals, not a stereo
                // widener: fed the same samples they read the same taps and
                // answer the same numbers, which is what keeps an unpanned
                // patch identical to N2's single chain.
                const float wetL = ch1L_.readLinear(d1) + ch2L_.readLinear(d2);
                const float wetR = ch1R_.readLinear(d1) + ch2R_.readLinear(d2);
                ch1L_.write(mixL); ch2L_.write(mixL);
                ch1R_.write(mixR); ch2R_.write(mixR);
                mixL += wetL * chWet;
                mixR += wetR * chWet;

                mixL *= gain_ * 0.5f;
                mixR *= gain_ * 0.5f;
                // DC FIRST, THEN THE CLIPPER. A pulse at 5 % duty is +1 for a
                // twentieth of its cycle and -1 for the rest, so it carries an
                // offset of -0.9 — measured at -0.28 at the output before this
                // line existed. Left in, it eats headroom, clips on one side
                // only, and thumps at note-on. Blocking it after the clipper
                // would be too late: the clipper is what the offset ruins.
                mixL = mpc::dsp::softClip(dcL_.process(mixL));
                mixR = mpc::dsp::softClip(dcR_.process(mixR));

                // The block's Pan is the INSTRUMENT'S position and still
                // applies last; a Pan route is an offset from it, applied per
                // voice above.
                outL[i] = mixL * panL;
                if (outR) outR[i] = mixR * panR;
            }
            frame = segmentEnd;
        }
    }

    void parameterChanged(int index, float plainValue) override
    {
        (void)index; (void)plainValue;   // nothing is computed off the audio thread
    }

private:
    // THE FOUR CHARACTERS. FILTER_DESC in grovr is the spec, quoted here so the
    // code and the sentence the user reads cannot drift apart:
    //   12 dB  "2-pole, 12 dB/oct — gentle, the original"
    //   Ladder "4-pole, 24 dB/oct — creamy, resonance spread across the stages"
    //   Acid   "4-pole with the resonance piled on one stage, then driven"
    //   Growl  "driven INTO the resonance — dirt that grows with RESO"
    static float runFilter(AnalogVoice& v, int kind, float x,
                           float hz, float reso, float drive01)
    {
        using Mode = mpc::dsp::SVF::Mode;
        switch (kind)
        {
            case kF12db:
                v.f1.set(hz, reso);
                v.f1.setDrive(1.0f + drive01 * 9.0f);
                return v.f1.process(x, Mode::Lowpass);

            case kFLadder:
            {
                // The resonance is SPREAD, which is what makes it creamy rather
                // than peaky: neither stage reaches self-oscillation alone.
                const float half = reso * 0.62f;
                v.f1.set(hz, half); v.f2.set(hz, half);
                v.f1.setDrive(1.0f + drive01 * 9.0f);
                v.f2.setDrive(1.0f);
                return v.f2.process(v.f1.process(x, Mode::Lowpass), Mode::Lowpass);
            }
            case kFAcid:
            {
                // Nearly all the Q on ONE stage, and the drive AFTER the peak,
                // so what gets saturated is the squelch itself.
                v.f1.set(hz, reso * 0.99f); v.f2.set(hz, 0.0f);
                v.f1.setDrive(1.0f); v.f2.setDrive(1.0f);
                const float y = v.f2.process(v.f1.process(x, Mode::Lowpass), Mode::Lowpass);
                const float d = 1.0f + drive01 * 11.0f;
                return mpc::dsp::fastTanh(y * d) / mpc::dsp::fastTanh(d);
            }
            case kFGrowl:
            default:
            {
                // Driven INTO the resonance: the drive sits on the input of the
                // resonant stage AND rises with RESO, so the dirt grows with it.
                const float d = 1.0f + drive01 * 6.0f + reso * 5.0f;
                v.f1.set(hz, reso * 0.80f); v.f2.set(hz, reso * 0.45f);
                v.f1.setDrive(d);
                v.f2.setDrive(1.0f);
                return v.f2.process(v.f1.process(x, Mode::Lowpass), Mode::Lowpass);
            }
        }
    }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Analog Synth";
        i.vendor = "Groundswell";
        // PINNED BY DESIGN-mpc-synth.md and by plugin.json's "uid". The host
        // identifies a plugin by this; it must not change for Analog Synth's life.
        i.uniqueId = MPC_FOURCC('G', 'V', '3', 'd');
        i.version = 1200;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        return i;
    }

    void addPrograms()
    {
        // ⚠️ EVERY PROGRAM IS BUILT FROM THE DECLARED DEFAULTS, not from a
        // literal vector. setProgram applies `plainValues[k]` only while
        // `k < plainValues.size()`, so a SHORT vector leaves the tail at
        // whatever the last patch left there — a program that sounds different
        // depending on what you played before it. That is a real bug Macro Synth's
        // tests catch by name, and here it cannot be written: `base` is
        // numParams() long by construction because it is read back from the
        // parameters themselves, which also means it can never drift from the
        // declarations above.
        std::vector<float> base((size_t)numParams(), 0.0f);
        for (int i = 0; i < numParams(); ++i) base[(size_t)i] = get(i);

        // One program = the defaults plus what makes it that sound. Reading a
        // diff is how a bank stays editable by ear: the line says what is
        // unusual about the patch and nothing else.
        auto patch = [&](const char* name,
                         std::initializer_list<std::pair<int, float>> edits)
        {
            std::vector<float> v = base;
            for (const auto& e : edits) v[(size_t)e.first] = e.second;
            addProgram(name, std::move(v));
        };

        // THE BANK IS WHAT ANYBODY HEARS FIRST, so it is also the engine's
        // argument for itself: every filter character, both LFOs, all four
        // mode behaviours and the matrix all appear in it, and no two
        // programs are the same sound. Authored on the finished engine by
        // ear and then measured — test 8k holds the "no two the same" part,
        // which is the one a tidy-up can quietly break.

        // The neutral one, and the only one with an empty matrix. First in the
        // list because a program change on a device walks the list.
        patch("Init", {});

        patch("Fat Bass", {
            {kOsc1Shape, 66.7f}, {kOsc1Level, 85.0f},
            {kOsc2Shape, 66.7f}, {kOsc2Level, 70.0f}, {kOsc2Fine, -14.0f},
            {kSubLevel, 60.0f},  {kSubWave, 0.0f},        // square sub
            {kFilter, (float)kFLadder}, {kCutoff, 30.0f}, {kReso, 40.0f},
            {kDrive, 25.0f}, {kFilterEnv, 55.0f},
            {kAmpA, 1.0f}, {kAmpD, 260.0f}, {kAmpS, 55.0f}, {kAmpR, 140.0f},
            {kFiltA, 1.0f}, {kFiltD, 150.0f}, {kFiltS, 0.0f}, {kFiltR, 110.0f},
            {kVoices, 2.0f},
            // harder playing opens it, which is what makes a bass line phrase
            {kSrc1, (float)kSrcVel}, {kDst1, (float)kDstCutoff}, {kAmt1, 30.0f} });

        patch("Acid Line", {
            {kOsc1Shape, 100.0f}, {kOsc1PW, 50.0f}, {kOsc1Level, 90.0f},
            {kOsc2Level, 0.0f},
            {kFilter, (float)kFAcid}, {kCutoff, 26.0f}, {kReso, 88.0f},
            {kDrive, 55.0f}, {kFilterEnv, 85.0f},
            // ⚠️ SUSTAIN 25, NOT ZERO. Authored at zero first, which is the
            // plucky 303 blip and sounds right on a sixteenth — and measured
            // 30 dB below every other program in the bank, because a held
            // note was gone in 180 ms. A patch that quiet next to its
            // neighbours reads as broken rather than as short, and the one
            // thing a factory bank must not do is make the instrument look
            // faulty on the first note anybody plays.
            {kAmpA, 1.0f}, {kAmpD, 180.0f}, {kAmpS, 25.0f}, {kAmpR, 90.0f},
            {kFiltA, 1.0f}, {kFiltD, 190.0f}, {kFiltS, 10.0f}, {kFiltR, 90.0f},
            {kVoices, 1.0f}, {kGlide, 55.0f},
            {kSrc1, (float)kSrcVel}, {kDst1, (float)kDstCutoff}, {kAmt1, 25.0f} });

        patch("Warm Pad", {
            {kOsc1Shape, 33.3f}, {kOsc1Level, 70.0f},
            {kOsc2Shape, 40.0f}, {kOsc2Level, 70.0f}, {kOsc2Fine, 22.0f},
            {kFilter, (float)kF12db}, {kCutoff, 48.0f}, {kReso, 16.0f},
            {kFilterEnv, 24.0f},
            {kAmpA, 900.0f}, {kAmpD, 2000.0f}, {kAmpS, 80.0f}, {kAmpR, 1600.0f},
            {kFiltA, 1400.0f}, {kFiltD, 1800.0f}, {kFiltS, 45.0f}, {kFiltR, 1400.0f},
            {kChorus, 45.0f},
            // A SLOW FREE LFO, so the pad breathes across the whole chord
            // rather than each note breathing separately — the difference
            // `Free` exists for.
            {kL2Shape, 0.0f}, {kL2Rate, 0.13f}, {kL2Mode, (float)kLfoFree},
            {kSrc1, (float)kSrcLfo2}, {kDst1, (float)kDstCutoff}, {kAmt1, 22.0f},
            // and the wheel opens it, because a pad is something you ride
            {kSrc2, (float)kSrcWheel}, {kDst2, (float)kDstCutoff}, {kAmt2, 35.0f} });

        patch("Hollow Lead", {
            // PWM: the LFO on the WIDTH, and the shape is at the pulse end
            // because width needs a pulse to be the width of.
            {kOsc1Shape, 100.0f}, {kOsc1PW, 50.0f}, {kOsc1Level, 90.0f},
            {kOsc2Level, 0.0f},
            {kFilter, (float)kFLadder}, {kCutoff, 58.0f}, {kReso, 22.0f},
            {kFilterEnv, 18.0f},
            {kAmpA, 8.0f}, {kAmpD, 600.0f}, {kAmpS, 85.0f}, {kAmpR, 220.0f},
            {kFiltA, 6.0f}, {kFiltD, 400.0f}, {kFiltS, 60.0f}, {kFiltR, 200.0f},
            {kVoices, 1.0f}, {kGlide, 40.0f},
            {kL1Shape, 1.0f}, {kL1Rate, 0.55f}, {kL1Mode, (float)kLfoFree},
            {kSrc1, (float)kSrcLfo1}, {kDst1, (float)kDstPW1}, {kAmt1, 70.0f},
            {kSrc2, (float)kSrcAfter}, {kDst2, (float)kDstPitch}, {kAmt2, 4.0f} });

        patch("Rubber Keys", {
            {kOsc1Shape, 55.0f}, {kOsc1Level, 80.0f},
            {kOsc2Shape, 0.0f}, {kOsc2Level, 0.0f}, {kOsc2Semi, 12.0f},
            {kFM, 18.0f},                    // a touch of bell on the attack
            {kFilter, (float)kF12db}, {kCutoff, 46.0f}, {kReso, 12.0f},
            {kFilterEnv, 50.0f},
            {kAmpA, 2.0f}, {kAmpD, 700.0f}, {kAmpS, 25.0f}, {kAmpR, 260.0f},
            {kFiltA, 1.0f}, {kFiltD, 220.0f}, {kFiltS, 0.0f}, {kFiltR, 240.0f},
            {kChorus, 20.0f},
            // the envelope on the FM, so the clang is on the attack only
            {kSrc1, (float)kSrcFiltEnv}, {kDst1, (float)kDstFM}, {kAmt1, 30.0f},
            {kSrc2, (float)kSrcVel}, {kDst2, (float)kDstCutoff}, {kAmt2, 35.0f} });

        patch("Ring Bell", {
            {kOsc1Shape, 0.0f}, {kOsc1Level, 85.0f},
            {kOsc2Shape, 0.0f}, {kOsc2Level, 0.0f}, {kOsc2Fixed, 1.0f},
            {kOsc2Semi, 19.0f},              // fixed, so this is a RATIO of C4
            {kRing, 85.0f},
            {kFilter, (float)kF12db}, {kCutoff, 78.0f}, {kReso, 8.0f},
            {kFilterEnv, 0.0f},
            {kAmpA, 1.0f}, {kAmpD, 900.0f}, {kAmpS, 0.0f}, {kAmpR, 700.0f},
            {kFiltA, 1.0f}, {kFiltD, 900.0f}, {kFiltS, 0.0f}, {kFiltR, 700.0f},
            // RANDOM ON THE RING, so no two strikes are the same bell. A
            // per-note source, which is the only kind that can do that.
            {kSrc1, (float)kSrcRandom}, {kDst1, (float)kDstRing}, {kAmt1, 18.0f},
            // high notes quieter, as a real bell is. ⚠️ AUTHORED AT -20 AND
            // THAT WAS DECORATION: the Level scale is grovr's 0.4 and the Key
            // source is 0 at middle C, so -20 % moved a note a fifth up by two
            // per cent. Test 8l caught it by asking about this slot on its
            // own; the all-four-slots version it replaced could not, because
            // slot 1 was still moving.
            {kSrc2, (float)kSrcKey}, {kDst2, (float)kDstLevel}, {kAmt2, -70.0f} });

        patch("Wind", {
            // NO OSCILLATORS AT ALL — grovr's own Wind, and the patch N2's
            // noise calibration existed to make reachable: before it the noise
            // sat 12 dB under the mixer's other sources and this was inaudible.
            {kOsc1Level, 0.0f}, {kOsc2Level, 0.0f},
            {kNoiseLevel, 85.0f}, {kNoiseColour, 70.0f},
            {kFilter, (float)kFLadder}, {kCutoff, 34.0f}, {kReso, 55.0f},
            {kFilterEnv, 0.0f},
            {kAmpA, 1200.0f}, {kAmpD, 2000.0f}, {kAmpS, 90.0f}, {kAmpR, 2000.0f},
            {kFiltA, 1.0f}, {kFiltD, 1000.0f}, {kFiltS, 100.0f}, {kFiltR, 1000.0f},
            {kL1Shape, 0.0f}, {kL1Rate, 0.09f}, {kL1Mode, (float)kLfoFree},
            {kL2Shape, 4.0f}, {kL2Rate, 1.4f}, {kL2Mode, (float)kLfoFree},
            {kSrc1, (float)kSrcLfo1}, {kDst1, (float)kDstCutoff}, {kAmt1, 45.0f},
            {kSrc2, (float)kSrcLfo2}, {kDst2, (float)kDstNoise}, {kAmt2, 22.0f},
            {kSrc3, (float)kSrcLfo1}, {kDst3, (float)kDstPan}, {kAmt3, 40.0f} });

        patch("Sync Stab", {
            // THE TEMPO-SYNCED ONE, so the bank itself demonstrates that the
            // mode exists. A square LFO at 1/16 on the cutoff is a gate, and
            // it lands on the grid because the LFO is locked to the song.
            {kOsc1Shape, 66.7f}, {kOsc1Level, 85.0f},
            {kOsc2Shape, 100.0f}, {kOsc2Level, 55.0f}, {kOsc2Semi, -12.0f},
            {kFilter, (float)kFGrowl}, {kCutoff, 26.0f}, {kReso, 60.0f},
            {kDrive, 35.0f}, {kFilterEnv, 30.0f},
            {kAmpA, 1.0f}, {kAmpD, 1200.0f}, {kAmpS, 70.0f}, {kAmpR, 160.0f},
            {kFiltA, 1.0f}, {kFiltD, 400.0f}, {kFiltS, 30.0f}, {kFiltR, 150.0f},
            {kL1Shape, 3.0f}, {kL1Div, 10.0f}, {kL1Mode, (float)kLfoSync},  // 1/16
            {kSrc1, (float)kSrcLfo1}, {kDst1, (float)kDstCutoff}, {kAmt1, 42.0f} });

        patch("Sweep Drone", {
            // The OTHER retriggering mode, and the one that shows why `Sync
            // Rtg` is not the same as `Sync`: a saw synced to the bar, started
            // by each note, so every note gets its own bar-long sweep however
            // late it arrives.
            {kOsc1Shape, 72.0f}, {kOsc1Level, 70.0f},
            {kOsc2Shape, 72.0f}, {kOsc2Level, 60.0f}, {kOsc2Semi, 7.0f},
            {kOsc2Fine, -8.0f},
            {kSubLevel, 35.0f}, {kSubWave, 2.0f},        // sine sub
            {kFilter, (float)kFGrowl}, {kCutoff, 22.0f}, {kReso, 45.0f},
            {kDrive, 20.0f}, {kFilterEnv, 0.0f},
            {kAmpA, 300.0f}, {kAmpD, 2000.0f}, {kAmpS, 85.0f}, {kAmpR, 900.0f},
            {kFiltA, 1.0f}, {kFiltD, 1000.0f}, {kFiltS, 100.0f}, {kFiltR, 900.0f},
            {kChorus, 30.0f},
            {kL1Shape, 2.0f}, {kL1Div, 2.0f}, {kL1Mode, (float)kLfoSyncRetrig}, // 1 bar
            {kSrc1, (float)kSrcLfo1}, {kDst1, (float)kDstCutoff}, {kAmt1, 50.0f},
            {kSrc2, (float)kSrcLfo1}, {kDst2, (float)kDstReso}, {kAmt2, 25.0f} });

        // ---- 1.1: twenty-six more, appended so the first ten keep their
        // numbers. Same rule as above — a line says what is unusual about the
        // patch and nothing else — with the routes given as source,
        // destination, amount and filled into the slots in order.
        struct Route { int src, dst; float amt; };
        auto voiced = [&](const char* name,
                          std::initializer_list<std::pair<int, float>> edits,
                          std::initializer_list<Route> routes)
        {
            std::vector<float> v = base;
            for (const auto& e : edits) v[(size_t)e.first] = e.second;
            int at = kSrc1;
            for (const Route& r : routes)
            {
                v[(size_t)at++] = (float)r.src;
                v[(size_t)at++] = (float)r.dst;
                v[(size_t)at++] = r.amt;
            }
            addProgram(name, std::move(v));
        };
        // LEVEL is set per patch, from its peak on a phrase that suits it with the
        // clipper out of the way: a four-note pad reaches the clipper long
        // before a mono bass does, and the bank should not jump in loudness.
        const float ladder = kFLadder, acid = kFAcid, growl = kFGrowl;
        const float retrig = kLfoRetrig, sync = kLfoSync, syncRtg = kLfoSyncRetrig;

        // Basses
        voiced("Sub Bass", {
            {kLevel, 6}, {kOsc1Shape, 18}, {kOsc1Level, 55}, {kSubLevel, 100}, {kSubWave, 2},
            {kFilter, ladder}, {kCutoff, 24}, {kReso, 5}, {kFilterEnv, 12},
            {kAmpA, 3}, {kAmpD, 900}, {kAmpS, 85}, {kAmpR, 90}, {kFiltD, 200},
            {kVoices, 1}, {kGlide, 45} },
            { {kSrcVel, kDstCutoff, 18}, {kSrcWheel, kDstOsc1Lvl, 45} });
        voiced("Reese Bass", {
            {kLevel, 2}, {kOsc1Level, 85}, {kOsc2Level, 85}, {kOsc2Fine, 24}, {kSubLevel, 40}, {kSubWave, 2},
            {kFilter, ladder}, {kCutoff, 33}, {kReso, 18}, {kDrive, 30}, {kFilterEnv, 0},
            {kAmpA, 4}, {kAmpS, 95}, {kAmpR, 130}, {kVoices, 1}, {kGlide, 80}, {kChorus, 18},
            {kL2Shape, 0}, {kL2Rate, 0.17f} },
            { {kSrcLfo2, kDstCutoff, 14}, {kSrcWheel, kDstCutoff, 50} });
        voiced("FM Bass", {
            {kLevel, 3}, {kOsc1Shape, 0}, {kOsc1Level, 100}, {kOsc2Shape, 0}, {kFM, 16},
            {kCutoff, 75}, {kReso, 0}, {kFilterEnv, 0},
            {kAmpA, 1}, {kAmpD, 520}, {kAmpS, 35}, {kAmpR, 110}, {kFiltA, 1}, {kFiltD, 170}, {kFiltS, 0},
            {kSubLevel, 30}, {kSubWave, 2}, {kVoices, 1} },
            { {kSrcFiltEnv, kDstFM, 48}, {kSrcVel, kDstFM, 16} });
        voiced("Wobble Bass", {
            {kLevel, 2}, {kOsc1Shape, 78}, {kOsc1Level, 85}, {kOsc2Level, 50}, {kOsc2Fine, 14}, {kSubLevel, 60}, {kSubWave, 2},
            {kFilter, growl}, {kCutoff, 27}, {kReso, 42}, {kDrive, 30}, {kFilterEnv, 0},
            {kAmpA, 2}, {kAmpS, 100}, {kAmpR, 90}, {kVoices, 1}, {kGlide, 50},
            {kL1Shape, 0}, {kL1Div, 8}, {kL1Mode, sync}, {kL2Shape, 1}, {kL2Div, 2}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstCutoff, 34}, {kSrcLfo2, kDstReso, 30} });

        // Leads
        voiced("Saw Lead", {
            {kLevel, 1}, {kOsc1Level, 85}, {kOsc2Level, 70}, {kOsc2Fine, 9}, {kFilter, ladder}, {kCutoff, 76}, {kReso, 12},
            {kFilterEnv, 15}, {kFiltD, 350}, {kFiltS, 40}, {kAmpA, 4}, {kAmpS, 90}, {kAmpR, 180},
            {kVoices, 1}, {kGlide, 60}, {kChorus, 22}, {kL1Shape, 0}, {kL1Rate, 5.6f} },
            { {kSrcLfo1, kDstPitch, 1.6f}, {kSrcAfter, kDstCutoff, 25} });
        voiced("Robot Lead", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 38}, {kOsc1Level, 90}, {kOsc2Shape, 0}, {kOsc2Fixed, 1}, {kOsc2Semi, -9}, {kRing, 62},
            {kFilter, acid}, {kCutoff, 46}, {kReso, 58}, {kDrive, 35}, {kFilterEnv, 28}, {kFiltD, 260}, {kFiltS, 30},
            {kAmpA, 2}, {kAmpS, 85}, {kAmpR, 120}, {kVoices, 1}, {kGlide, 30} },
            { {kSrcWheel, kDstRing, 45}, {kSrcVel, kDstCutoff, 22} });
        voiced("Hoover", {
            {kLevel, -5}, {kOsc1Shape, 88}, {kOsc1PW, 40}, {kOsc1Level, 85}, {kOsc2Shape, 100}, {kOsc2PW, 35}, {kOsc2Level, 80}, {kOsc2Semi, -12},
            {kSubLevel, 35}, {kCutoff, 82}, {kReso, 10}, {kFilterEnv, 0}, {kFiltA, 1}, {kFiltD, 190}, {kFiltS, 0},
            {kAmpA, 6}, {kAmpS, 95}, {kAmpR, 260}, {kVoices, 1}, {kGlide, 110}, {kChorus, 85},
            {kL1Shape, 1}, {kL1Rate, 4.2f} },
            { {kSrcLfo1, kDstPW2, 60}, {kSrcLfo1, kDstPW1, -45}, {kSrcFiltEnv, kDstPitch, -45} });
        voiced("Breathy Flute", {
            {kLevel, 6}, {kOsc1Shape, 14}, {kOsc1Level, 85}, {kNoiseLevel, 5}, {kNoiseColour, 80},
            {kCutoff, 52}, {kReso, 22}, {kKeyTrack, 60}, {kFilterEnv, 0}, {kFiltA, 1}, {kFiltD, 130}, {kFiltS, 15},
            {kAmpA, 65}, {kAmpS, 88}, {kAmpR, 200}, {kVoices, 1}, {kGlide, 25},
            {kL1Shape, 0}, {kL1Rate, 4.9f} },
            { {kSrcFiltEnv, kDstNoise, 30}, {kSrcLfo1, kDstPitch, 1.2f}, {kSrcLfo1, kDstLevel, 22} });

        // Keys
        voiced("Tine Keys", {
            {kLevel, -5}, {kOsc1Shape, 0}, {kOsc1Level, 100}, {kOsc2Shape, 0}, {kOsc2Semi, 24}, {kFM, 6},
            {kCutoff, 80}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 1}, {kAmpD, 1500}, {kAmpS, 22}, {kAmpR, 320},
            {kFiltA, 1}, {kFiltD, 320}, {kFiltS, 0}, {kChorus, 22}, {kL1Shape, 0}, {kL1Rate, 4.4f} },
            { {kSrcFiltEnv, kDstFM, 15}, {kSrcVel, kDstFM, 12}, {kSrcLfo1, kDstPan, 45} });
        voiced("Clav", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 14}, {kOsc1Level, 100}, {kOsc2Shape, 100}, {kOsc2PW, 24}, {kOsc2Level, 45}, {kOsc2Semi, 12},
            {kFilter, acid}, {kCutoff, 45}, {kReso, 28}, {kDrive, 20}, {kFilterEnv, 45}, {kKeyTrack, 35},
            {kAmpA, 1}, {kAmpD, 420}, {kAmpS, 12}, {kAmpR, 60}, {kFiltA, 1}, {kFiltD, 140}, {kFiltS, 0} },
            { {kSrcVel, kDstCutoff, 38}, {kSrcWheel, kDstReso, 90} });
        voiced("Drawbar Organ", {
            {kLevel, -8}, {kOsc1Shape, 0}, {kOsc1Level, 80}, {kOsc2Shape, 6}, {kOsc2Level, 50}, {kOsc2Semi, 19}, {kSubLevel, 85}, {kSubWave, 2},
            {kCutoff, 78}, {kReso, 0}, {kDrive, 14}, {kFilterEnv, 0}, {kAmpA, 2}, {kAmpD, 100}, {kAmpS, 100}, {kAmpR, 40},
            {kFiltA, 1}, {kFiltD, 70}, {kFiltS, 0}, {kChorus, 48}, {kL1Shape, 0}, {kL1Rate, 6.4f} },
            { {kSrcLfo1, kDstPan, 32}, {kSrcLfo1, kDstLevel, 25}, {kSrcFiltEnv, kDstOsc2Lvl, 70} });

        // Plucks and bells
        voiced("Soft Pluck", {
            {kLevel, 2}, {kOsc1Shape, 45}, {kOsc1Level, 85}, {kOsc2Shape, 60}, {kOsc2Level, 45}, {kOsc2Fine, -8},
            {kCutoff, 30}, {kReso, 14}, {kFilterEnv, 48}, {kAmpA, 1}, {kAmpD, 480}, {kAmpS, 0}, {kAmpR, 380},
            {kFiltA, 1}, {kFiltD, 130}, {kFiltS, 0}, {kFiltR, 130}, {kChorus, 32} },
            { {kSrcRandom, kDstPan, 60}, {kSrcVel, kDstCutoff, 28}, {kSrcRandom, kDstCutoff, 10} });
        voiced("Kalimba", {
            {kLevel, 2}, {kOsc1Shape, 0}, {kOsc1Level, 100}, {kOsc2Shape, 0}, {kOsc2Semi, 24}, {kOsc2Fine, 50}, {kFM, 0}, {kNoiseColour, 60},
            {kCutoff, 70}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 1}, {kAmpD, 650}, {kAmpS, 0}, {kAmpR, 500},
            {kFiltA, 1}, {kFiltD, 45}, {kFiltS, 0} },
            { {kSrcFiltEnv, kDstFM, 70}, {kSrcFiltEnv, kDstNoise, 65}, {kSrcRandom, kDstPan, 30} });
        voiced("Glass Bell", {
            {kLevel, 4}, {kOsc1Shape, 0}, {kOsc1Level, 90}, {kOsc2Shape, 0}, {kOsc2Semi, 22}, {kOsc2Fine, 30}, {kFM, 18},
            {kCutoff, 95}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 1}, {kAmpD, 3200}, {kAmpS, 0}, {kAmpR, 2600},
            {kFiltA, 1}, {kFiltD, 1600}, {kFiltS, 0}, {kFiltR, 1600}, {kChorus, 30} },
            { {kSrcFiltEnv, kDstFM, 30}, {kSrcKey, kDstFM, -20}, {kSrcRandom, kDstPan, 50} });

        // Strings, brass, pads
        voiced("String Machine", {
            {kLevel, -6}, {kOsc1Level, 65}, {kOsc2Level, 50}, {kOsc2Semi, 12}, {kOsc2Fine, 6}, {kCutoff, 66}, {kReso, 4}, {kFilterEnv, 0},
            {kAmpA, 220}, {kAmpS, 95}, {kAmpR, 700}, {kChorus, 90}, {kL1Shape, 0}, {kL1Rate, 5.2f} },
            { {kSrcLfo1, kDstPitch, 0.8f}, {kSrcWheel, kDstOsc2Lvl, 50} });
        voiced("Soft Brass", {
            {kLevel, -7}, {kOsc1Level, 85}, {kOsc2Level, 65}, {kOsc2Fine, -11}, {kFilter, ladder}, {kCutoff, 28}, {kReso, 10}, {kFilterEnv, 36},
            {kAmpA, 28}, {kAmpS, 88}, {kAmpR, 190}, {kFiltA, 75}, {kFiltD, 420}, {kFiltS, 55}, {kFiltR, 180}, {kKeyTrack, 25} },
            { {kSrcVel, kDstCutoff, 24}, {kSrcAfter, kDstCutoff, 25}, {kSrcRandom, kDstPitch, 0.6f} });
        voiced("Breath Choir", {
            {kLevel, -4}, {kOsc1Shape, 100}, {kOsc1PW, 30}, {kOsc1Level, 55}, {kOsc2Shape, 85}, {kOsc2PW, 60}, {kOsc2Level, 40}, {kOsc2Fine, 13},
            {kNoiseLevel, 7}, {kNoiseColour, 70}, {kFilter, ladder}, {kCutoff, 37}, {kReso, 70}, {kFilterEnv, 0},
            {kAmpA, 480}, {kAmpS, 90}, {kAmpR, 1100}, {kChorus, 60}, {kL1Shape, 0}, {kL1Rate, 0.21f}, {kL2Shape, 0}, {kL2Rate, 4.7f} },
            { {kSrcLfo1, kDstCutoff, 9}, {kSrcLfo2, kDstPitch, 1}, {kSrcLfo1, kDstPW1, 35} });
        voiced("Night Pad", {
            {kLevel, -4}, {kOsc1Shape, 28}, {kOsc1Level, 75}, {kOsc2Shape, 50}, {kOsc2Level, 40}, {kOsc2Semi, -12}, {kOsc2Fine, 9}, {kSubLevel, 35}, {kSubWave, 2},
            {kFilter, ladder}, {kCutoff, 26}, {kReso, 25}, {kFilterEnv, 14}, {kAmpA, 1500}, {kAmpS, 90}, {kAmpR, 2600},
            {kFiltA, 2500}, {kFiltD, 3000}, {kFiltS, 60}, {kFiltR, 2400}, {kChorus, 50},
            {kL1Shape, 0}, {kL1Rate, 0.11f}, {kL1Mode, retrig}, {kL2Shape, 1}, {kL2Rate, 0.07f} },
            { {kSrcLfo1, kDstPan, 60}, {kSrcLfo2, kDstCutoff, 18}, {kSrcWheel, kDstCutoff, 40} });
        voiced("Shimmer Pad", {
            {kLevel, -7}, {kOsc1Shape, 60}, {kOsc1Level, 60}, {kOsc2Shape, 0}, {kOsc2Level, 45}, {kOsc2Semi, 24}, {kOsc2Fine, 5},
            {kCutoff, 50}, {kReso, 40}, {kFilterEnv, 0}, {kAmpA, 600}, {kAmpS, 90}, {kAmpR, 1500}, {kChorus, 65},
            {kL1Shape, 4}, {kL1Div, 10}, {kL1Mode, sync}, {kL2Shape, 0}, {kL2Rate, 0.23f} },
            { {kSrcLfo1, kDstCutoff, 22}, {kSrcLfo1, kDstOsc2Lvl, 40}, {kSrcLfo2, kDstPan, 45} });
        voiced("Closing Pad", {
            // The filter envelope the other way round: it starts open and folds in.
            {kLevel, -1}, {kOsc1Shape, 80}, {kOsc1Level, 60}, {kOsc2Level, 60}, {kOsc2Semi, 7}, {kOsc2Fine, 7}, {kCutoff, 74}, {kReso, 30}, {kFilterEnv, -52},
            {kAmpA, 120}, {kAmpS, 85}, {kAmpR, 1200}, {kFiltA, 1900}, {kFiltD, 3000}, {kFiltS, 80}, {kFiltR, 1200}, {kChorus, 40},
            {kL2Shape, 0}, {kL2Rate, 0.19f} },
            { {kSrcLfo2, kDstPW1, 50}, {kSrcRandom, kDstPan, 40} });

        // In time with the song
        voiced("Gated Strings", {
            {kLevel, -8}, {kOsc1Level, 46}, {kOsc2Level, 42}, {kOsc2Fine, 16}, {kCutoff, 70}, {kReso, 8}, {kFilterEnv, 0},
            {kAmpA, 15}, {kAmpS, 95}, {kAmpR, 300}, {kChorus, 45}, {kL1Shape, 3}, {kL1Div, 10}, {kL1Mode, sync},
            {kL2Shape, 1}, {kL2Div, 1}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstOsc1Lvl, 58}, {kSrcLfo1, kDstOsc2Lvl, 53}, {kSrcLfo2, kDstCutoff, 30} });
        voiced("Dotted Pulse", {
            {kLevel, -7}, {kOsc1Shape, 100}, {kOsc1PW, 35}, {kOsc1Level, 80}, {kOsc2Shape, 66.7f}, {kOsc2Level, 35}, {kOsc2Semi, 12},
            {kFilter, ladder}, {kCutoff, 38}, {kReso, 48}, {kFilterEnv, 0}, {kAmpA, 3}, {kAmpS, 90}, {kAmpR, 350}, {kChorus, 25},
            {kL1Shape, 2}, {kL1Div, 7}, {kL1Mode, sync}, {kL2Shape, 0}, {kL2Div, 4}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstCutoff, 38}, {kSrcLfo1, kDstLevel, 75}, {kSrcLfo2, kDstPan, 70} });
        voiced("Octave Bounce", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 25}, {kOsc1Level, 85}, {kCutoff, 72}, {kReso, 6}, {kFilterEnv, 20},
            {kAmpA, 1}, {kAmpD, 700}, {kAmpS, 45}, {kAmpR, 90}, {kFiltD, 200},
            {kL1Shape, 3}, {kL1Div, 10}, {kL1Mode, syncRtg}, {kL2Shape, 0}, {kL2Rate, 0.8f} },
            { {kSrcLfo1, kDstPitch, 50}, {kSrcLfo2, kDstPW1, 35} });

        // Stabs and effects
        voiced("Rave Stab", {
            {kLevel, 3}, {kOsc1Level, 85}, {kOsc2Level, 75}, {kOsc2Semi, 7}, {kSubLevel, 45}, {kNoiseLevel, 4},
            {kFilter, growl}, {kCutoff, 42}, {kReso, 28}, {kDrive, 45}, {kFilterEnv, 45},
            {kAmpA, 1}, {kAmpD, 360}, {kAmpS, 0}, {kAmpR, 160}, {kFiltA, 1}, {kFiltD, 240}, {kFiltS, 0}, {kChorus, 20} },
            { {kSrcVel, kDstCutoff, 28}, {kSrcRandom, kDstPan, 18} });
        voiced("Zap", {
            {kLevel, 3}, {kOsc1Shape, 30}, {kOsc1Level, 100}, {kFilter, acid}, {kCutoff, 50}, {kReso, 62}, {kDrive, 25}, {kFilterEnv, 50},
            {kAmpA, 1}, {kAmpD, 420}, {kAmpS, 0}, {kAmpR, 200}, {kFiltA, 1}, {kFiltD, 110}, {kFiltS, 0}, {kFiltR, 110} },
            { {kSrcFiltEnv, kDstPitch, 100}, {kSrcFiltEnv, kDstPitch, 100}, {kSrcFiltEnv, kDstFM, 40}, {kSrcRandom, kDstPan, 50} });
        voiced("Computer Talk", {
            {kLevel, 5}, {kOsc1Shape, 10}, {kOsc1Level, 85}, {kOsc2Shape, 0}, {kOsc2Fixed, 1}, {kOsc2Semi, 7}, {kRing, 25},
            {kCutoff, 65}, {kReso, 15}, {kFilterEnv, 0}, {kAmpA, 2}, {kAmpS, 90}, {kAmpR, 120},
            {kL1Shape, 4}, {kL1Div, 10}, {kL1Mode, sync}, {kL2Shape, 4}, {kL2Div, 8}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstPitch, 100}, {kSrcLfo2, kDstRing, 60}, {kSrcLfo2, kDstPan, 60} });
    }

    void handleMidi(const mpc::MidiEvent& e)
    {
        if (e.isNoteOn())
        {
            // LEGATO IS DECIDED BEFORE THE STEAL, because the steal is what
            // destroys the evidence. Glide slides from the note that is still
            // sounding; with Voices = 1 that note's own voice is the one about
            // to be taken, so asking afterwards always answers "nothing was
            // playing" and the glide never happens. Measured: every note
            // arrived in tune with a 200 ms glide set.
            const bool legato = alloc_.numActive() > 0;

            // The VOICES parameter is a cap on an eight-slot allocator, so a
            // note past the cap must free a slot rather than be dropped: a
            // limit you can hear is better than a note that never arrives.
            // A RELEASING voice is taken before a held one — the allocator's
            // own preference, and the one that costs the least that is audible.
            while (alloc_.numActive() >= voiceLimit_)
            {
                int victim = oldestActive(false);
                if (victim < 0) victim = oldestActive(true);
                if (victim < 0) break;
                alloc_.voiceFinished(victim);
                voices_[victim].reset();
            }

            const int vi = alloc_.noteOn(e.note(), e.velocity());
            AnalogVoice& v = voices_[vi];
            v.note = e.note();
            v.velocity = 0.2f + 0.8f * ((float)e.velocity() / 127.0f);
            v.noteHz = mpc::noteToHz((float)e.note());
            // GLIDE SLIDES FROM THE NOTE STILL SOUNDING, not from silence.
            // The first note of a phrase starts in tune — gliding up from
            // nothing is a portamento nobody asked for. And it is a MONO
            // behaviour: in a chord there is no single "last note" to leave.
            v.startGlide((voiceLimit_ == 1 && legato) ? lastHz_ : 0.0f,
                         glideMs_, sampleRate_);
            lastHz_ = v.noteHz;
            // ONE DRAW PER NOTE. Random is a per-note source, not noise —
            // grovr's own rule, and the reason S&H lives on the LFO, where it
            // has a clock. A cheap LCG rather than rand(): note handling runs
            // on the audio thread too, and nothing there may allocate or lock.
            rndState_ = rndState_ * 1664525u + 1013904223u;
            v.rnd = (float)((rndState_ >> 8) & 0xFFFFu) / 32767.5f - 1.0f;
            // ⚠️ ONLY THE RETRIGGERING MODES RESTART. A `Free` or `Sync` LFO
            // is shared and keeps running — restarting it here would be a
            // retrigger in all four modes, and the mode knob would have two
            // settings that did the same thing. The mode is read in process(),
            // so ask the parameter directly rather than caching it: a note can
            // arrive before the first block that saw the change.
            for (int i = 0; i < 2; ++i)
                if (lfoPerVoice(getInt(i == 0 ? kL1Mode : kL2Mode))) v.lfo[i].reset();
            v.f1.reset(); v.f2.reset();
            v.amp.noteOn();
            v.fenv.noteOn();
        }
        else if (e.isAllNotesOff())
        {
            alloc_.allNotesOff([&](int v) {
                voices_[v].amp.noteOff(); voices_[v].fenv.noteOff(); });
        }
        else if (e.isNoteOff())
        {
            const int vi = alloc_.noteOff(e.note());
            if (vi >= 0) { voices_[vi].amp.noteOff(); voices_[vi].fenv.noteOff(); }
        }
        else if (e.isController() && e.controller() == 64)
        {
            alloc_.setSustain(e.controllerValue() >= 64, [&](int v) {
                voices_[v].amp.noteOff(); voices_[v].fenv.noteOff(); });
        }
        else if (e.isPitchBend())
        {
            alloc_.setPitchBend(e.pitchBend());
        }
        // The two global sources — global because they are a PLAYER'S
        // gesture, not a note's. A per-voice wheel would mean the hand moved
        // for one key and not the others.
        else if (e.isController() && e.controller() == 1)
        {
            wheel_ = (float)(e.controllerValue() & 0x7F) / 127.0f;
        }
        // ⚠️ CHANNEL PRESSURE CARRIES ITS VALUE IN THE FIRST DATA BYTE, where
        // every other message here uses the second. Reading data[2] gives a
        // byte that is always zero, so an aftertouch route moves nothing at
        // all and there is nothing to see but a dead knob.
        else if (e.isAftertouch())
        {
            after_ = (float)(e.data[1] & 0x7F) / 127.0f;
        }
        // Poly pressure has no accessor and no per-note destination here, so
        // it is taken channel-wide: a keyboard that only sends poly still gets
        // an aftertouch source rather than silence.
        else if ((uint8_t)(e.data[0] & 0xF0) == 0xA0)
        {
            after_ = (float)(e.data[2] & 0x7F) / 127.0f;
        }
    }

    // Lowest allocation order among active voices; held ones only if asked.
    int oldestActive(bool includeHeld) const
    {
        int best = -1;
        for (int i = 0; i < kMaxVoices; ++i)
        {
            if (!alloc_.isActive(i)) continue;
            if (!includeHeld && alloc_.isHeld(i)) continue;
            if (best < 0 || alloc_.slot(i).order < alloc_.slot(best).order) best = i;
        }
        return best;
    }

    AnalogVoice voices_[kMaxVoices];
    mpc::dsp::VoiceAllocator<kMaxVoices> alloc_;
    float sampleRate_ = 44100.0f;
    float gain_ = 0.5f;
    float lastHz_ = -1.0f;
    int   voiceLimit_ = kMaxVoices;
    float glideMs_ = 0.0f;
    // ⚠️ TWO OF EACH, because N3's Pan destination is PER VOICE. grovr's own
    // note on this is the reason: "the strip's panner is ONE node shared by
    // every voice of the track, so a route there would stack — a six-note
    // chord would pan six times as far". A per-voice pan means the sum arrives
    // here as a stereo pair, so everything after it is a pair too. The two
    // chains are identical in topology and in state, so when no route touches
    // Pan the two sides are bit-for-bit equal and the output is exactly what
    // N2's mono chain produced. Test 8e holds that.
    mpc::dsp::DCBlocker dcL_, dcR_;
    mpc::dsp::DelayLine ch1L_, ch2L_, ch1R_, ch2R_;
    float chPhase_ = 0.0f, chInc_ = 0.0f;
    int   chFlush_ = 0, silentFor_ = 0;
    // N3. The shared LFO pair, advanced ONCE per sample outside the voice
    // loop: advanced inside it they would run at eight times the rate on an
    // eight-note chord and "shared" would mean nothing.
    mpc::dsp::LFO shared_[2];
    float wheel_ = 0.0f;        // CC1
    float after_ = 0.0f;        // channel or poly pressure, taken channel-wide
    uint32_t rndState_ = 0x9E3779B9u;   // the per-note Random source
};

MPC_PLUGIN_ENTRY(AnalogSynth)
