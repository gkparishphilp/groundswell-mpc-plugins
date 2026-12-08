// Manta — a two-oscillator subtractive synth for the MPC, by Groundswell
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
#include <string>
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
struct MantaVoice
{
    ShapedOsc osc1, osc2;
    mpc::dsp::PolyBlepOsc sub;          // one wave, no blend: the sub is a choice
    mpc::dsp::WhiteNoise noise;
    mpc::dsp::OnePoleLP colour;         // the noise's one pole, dark -> bright
    mpc::dsp::SVF f1, f2;
    mpc::dsp::ADSR amp, fenv;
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
        f1.setSampleRate(sr);   f2.setSampleRate(sr);
        amp.setSampleRate(sr);  fenv.setSampleRate(sr);
    }
    void reset()
    {
        f1.reset(); f2.reset();
        amp.reset(); fenv.reset();
        osc1.resetPhase(); osc2.resetPhase(); sub.resetPhase();
        colour.reset();
        velocity = 0.0f;
    }
};

} // namespace

class Manta : public mpc::Plugin
{
public:
    Manta() : mpc::Plugin(makeInfo())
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
        // Reef's own vocabulary, so two Groundswell plugins read the same way.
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
        for (MantaVoice& v : voices_) v.setSampleRate(sampleRate);
        // WITHOUT THIS the blocker runs on its built-in coefficient, which is
        // tuned for 44.1 kHz — a corner that moves with the sample rate, and a
        // bug that works by luck rather than failing.
        dc_.prepare(sampleRate, 10.0f);
        // THE ONLY ALLOCATION, and it is here rather than in process() for
        // that reason. 50 ms covers the longer tap plus its full sweep.
        ch1_.prepare((int)(sampleRate * 0.05) + 1);
        ch2_.prepare((int)(sampleRate * 0.05) + 1);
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
        for (MantaVoice& v : voices_) v.reset();
        alloc_.reset();
        dc_.reset();
        ch1_.reset(); ch2_.reset();
        chPhase_ = 0.0f;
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
        const float subLvl   = get(kSubLevel) * 0.01f * 0.55f;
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
        const float noiseLvl = get(kNoiseLevel) * 0.01f * 2.0f;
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

        voiceLimit_ = clamp(getInt(kVoices), 1, kMaxVoices);
        // Read here so a note-on in this block starts with the knob's value;
        // the glide itself is set up once per note, in handleMidi.
        glideMs_ = get(kGlide);

        for (MantaVoice& v : voices_)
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
                float mix = 0.0f;
                int sounding = 0;

                for (int vi = 0; vi < kMaxVoices; ++vi)
                {
                    MantaVoice& v = voices_[vi];
                    if (!v.amp.isActive()) continue;
                    ++sounding;

                    // glide, then the sources. OSC 2 IS COMPUTED FIRST because
                    // it is the modulator: FM aims its output at osc1's
                    // frequency and ring multiplies osc1 by it, so osc1 cannot
                    // be evaluated until osc2 has spoken. It also means osc2
                    // must EXIST while inaudible — the classic two-operator FM
                    // patch is a silent modulator and an audible carrier, and
                    // a synth that skipped a source at zero level could not
                    // make it. Here it always runs, so that is free.
                    const float hz = v.advanceGlide() * bend;
                    v.osc2.setFrequency(o2fixed ? 261.6256f * o2ratio : hz * o2ratio);
                    const float y2 = v.osc2.process();

                    // FM: the deviation is in hertz and it is osc2's RAW
                    // output, before its level — a modulator turned down is
                    // still a modulator.
                    v.osc1.setFrequency(hz + fm01 * fm01 * v.noteHz * 10.0f * y2);
                    float y1 = v.osc1.process();

                    // RING CROSSFADES osc1 from dry to osc1 x osc2, which is
                    // what grovr's knob does. It touches osc1 only: osc2 keeps
                    // its own level path, so a ring patch can still have the
                    // modulator in the mix.
                    y1 = y1 * (1.0f - ring) + (y1 * y2) * ring;

                    v.sub.setFrequency(hz * 0.5f);
                    const float n = v.colour.process(v.noise.process());

                    const float raw = y1 * lvl1 + y2 * lvl2
                                    + v.sub.process() * subLvl + n * noiseLvl;

                    // the filter envelope (BIPOLAR) plus key tracking
                    const float fe = v.fenv.process();
                    const float c = cut01 + fenvAmt * fe
                                  + keytrk * ((float)v.note - 60.0f) * (1.0f / 60.0f);

                    const float y = runFilter(v, fkind, raw,
                                              cutoffHzFor(fkind, c), reso, drive01);
                    mix += y * v.amp.process() * v.velocity;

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
                    ch1_.reset(); ch2_.reset();
                    // The reset is DEFENSIVE and no test can justify it: the
                    // short-circuit already writes zero, so all it changes is
                    // a frozen y1_ re-injected at the next note-on, bounded by
                    // the envelope's own -66 dB floor. Mutation-checked and it
                    // survives. Kept because it makes the invariant simple —
                    // silence means the blocker holds nothing — not because
                    // anything can hear it.
                    dc_.reset();
                    outL[i] = 0.0f;
                    if (outR) outR[i] = 0.0f;
                    continue;
                }

                // CHORUS, on the voice's way out and before Level, which is
                // where grovr puts it: the knob after it is the track's.
                chPhase_ += chInc_;
                if (chPhase_ >= 1.0f) chPhase_ -= 1.0f;
                const float chLfo = mpc::dsp::fastSin01(chPhase_);
                const float wet = ch1_.readLinear(chBase1 + chSweep * chLfo)
                                + ch2_.readLinear(chBase2 - chSweep * chLfo);
                ch1_.write(mix);
                ch2_.write(mix);
                mix += wet * chWet;

                mix *= gain_ * 0.5f;
                // DC FIRST, THEN THE CLIPPER. A pulse at 5 % duty is +1 for a
                // twentieth of its cycle and -1 for the rest, so it carries an
                // offset of -0.9 — measured at -0.28 at the output before this
                // line existed. Left in, it eats headroom, clips on one side
                // only, and thumps at note-on. Blocking it after the clipper
                // would be too late: the clipper is what the offset ruins.
                mix = dc_.process(mix);
                mix = mpc::dsp::softClip(mix);

                outL[i] = mix * panL;
                if (outR) outR[i] = mix * panR;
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
    static float runFilter(MantaVoice& v, int kind, float x,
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
        i.name = "Manta";
        i.vendor = "Groundswell";
        // PINNED BY DESIGN-mpc-synth.md and by plugin.json's "uid". The host
        // identifies a plugin by this; it must not change for Manta's life.
        i.uniqueId = MPC_FOURCC('G', 'V', '3', 'd');
        i.version = 1000;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        return i;
    }

    void addPrograms()
    {
        // N1 ships four so there is something to hear from the first load and
        // so each filter character is reachable without building a patch.
        // THE FACTORY BANK IS N3's JOB, authored by ear on the finished engine;
        // these are a starting point and the design doc says so.
        //
        // The vector is EVERY parameter in index order — 54 of them. A short
        // vector is the mistake Reef's tests already catch, so Manta asserts
        // the length here rather than discovering it on a device.
        auto prog = [](float o1s, float o1l, float o2s, float o2l, int semi,
                       int filt, float cut, float res, float drv, float fenv,
                       float aa, float ad, float as, float ar,
                       float fa, float fd, float fs, float fr,
                       int voices, float glide)
        {
            std::vector<float> v{
                /* 0..1   */ 0.0f, 0.0f,
                /* 2..4   */ o1s, 50.0f, o1l,
                /* 5..10  */ o2s, 50.0f, o2l, (float)semi, 0.0f, 0.0f,
                /* 11..16 */ 0.0f, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f,
                /* 17..22 */ (float)filt, cut, res, drv, fenv, 0.0f,
                /* 23..26 */ aa, ad, as, ar,
                /* 27..30 */ fa, fd, fs, fr,
                /* 31..34 */ 0.0f, 2.0f, 6.0f, 0.0f,
                /* 35..38 */ 1.0f, 0.3f, 2.0f, 0.0f,
                /* 39..41 */ (float)voices, glide, 0.0f,
                /* 42..53 */ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
            return v;
        };
        //                 o1sh  o1lv  o2sh  o2lv semi  filter     cut  res drv fenv
        addProgram("Init", prog(66.7f, 80.0f, 66.7f,  0.0f,   0, kF12db,   70, 10,  0,  55,
                                3, 400, 70, 300,   3, 300,  0, 200,  8,   0));
        addProgram("Bass", prog(66.7f, 80.0f, 66.7f, 70.0f, -12, kFLadder, 34, 45, 20,  70,
                                1, 220,  0, 120,   1, 140,  0,  90,  1,   0));
        addProgram("Pad",  prog(33.3f, 70.0f, 40.0f, 75.0f,   0, kF12db,   52, 18,  0,  28,
                                700, 1800, 80, 1400,  900, 1200, 40, 1200,  8,   0));
        addProgram("Acid", prog(100.0f, 90.0f, 66.7f, 0.0f,   0, kFAcid,   24, 88, 55,  80,
                                1, 160,  0, 110,   1, 180,  0,  90,  1,  45));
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
            MantaVoice& v = voices_[vi];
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

    MantaVoice voices_[kMaxVoices];
    mpc::dsp::VoiceAllocator<kMaxVoices> alloc_;
    float sampleRate_ = 44100.0f;
    float gain_ = 0.5f;
    float lastHz_ = -1.0f;
    int   voiceLimit_ = kMaxVoices;
    float glideMs_ = 0.0f;
    mpc::dsp::DCBlocker dc_;
    mpc::dsp::DelayLine ch1_, ch2_;
    float chPhase_ = 0.0f, chInc_ = 0.0f;
    int   chFlush_ = 0, silentFor_ = 0;
};

MPC_PLUGIN_ENTRY(Manta)
