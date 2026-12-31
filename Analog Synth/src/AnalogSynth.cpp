// Analog Synth (called Manta before 1.2) — a two-oscillator subtractive synth for the MPC, by Groundswell
//
// DESIGN-mpc-synth.md in the grovr repo is the design record, and
// DESIGN-synth.md — grovr's own synth — stays the source of truth for what
// each parameter MEANS. N1 wired the oscillators, the filter, the envelopes,
// voices, glide, level and pan. N2 added the rest of the signal path: the sub,
// the noise and its colour, FM and ring. The LFOs, mod envelope, matrix and
// effects are Groundswell's standard MODS, MATRIX and FX tabs
// (framework/mpc_modfx.h) since 1.3, INERT AT THEIR DEFAULTS.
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
//   then: sum of voices -> WARMTH -> CHORUS, DELAY, REVERB -> Level -> DC -> soft clip -> Pan -> L/R
//
// Since 1.4 the two oscillators can be stacked: UNISON 1..4 copies of the pair,
// spread by DETUNE and placed left to right by WIDTH (the filter is then two
// filters with one set of coefficients). SYNC makes osc 1 restart with a hidden
// oscillator at the note's pitch while it runs up to three octaves faster, and
// DRIFT lets pitch and cutoff wander. All twelve of 1.4's controls do nothing at
// their defaults, by branch: tests/oldbank.sh compares every older program with
// the previous version, sample for sample.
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
#include "mpc_modfx.h"

#include "dsp/adsr.h"
#include "dsp/noise.h"
#include "dsp/onepole.h"
#include "dsp/math.h"
#include "dsp/oscillator.h"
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
    kVoices,        // int 1..8 — 1 is mono, and mono is what glide is for
    kGlide,         // ms
    MPC_MODFX_PARAMS(k),   // the standard MODS, MATRIX and FX tabs, since 1.3
    // ---- 1.4 ----
    kUnison,        // int 1..4 copies of both oscillators
    kDetune,        // %    how far the copies spread
    kWidth,         // %    how far apart they stand in stereo
    kDrift,         // %    slow random wander, and notes that start anywhere in the cycle
    kSync,          // %    osc 1 restarts at the note's pitch, running up to 3 octaves faster
    kSyncEnv,       // %    bipolar: the mod envelope added to Sync
    kFiltMode,      // choice LP / BP / HP / Notch, in all four characters
    kOpen,          // %    lifts the top of the Cutoff knob from 7 to 18 kHz
    kLegato,        // bool with Voices 1: overlapping notes slide on without a new attack
    kVelLevel,      // %    how much velocity sets the level
    kWarmth,        // %    soft saturation of the whole sound
    kBendRange,     // int  semitones
    kNumParams
};

constexpr int kMaxVoices = 8;
constexpr int kTick      = 8;   // samples per step of the modulation
constexpr int kMaxUnison = 4;

// Where each unison copy sits, for detune and for stereo: 1..4 copies.
constexpr float kUniOff[kMaxUnison + 1][kMaxUnison] = {
    {0, 0, 0, 0}, {0, 0, 0, 0}, {-1, 1, 0, 0}, {-1, 0, 1, 0}, {-1, -0.33f, 0.33f, 1}};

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
    kSrcOff = 0, kSrcLfo1, kSrcLfo2, kSrcModEnv, kSrcFiltEnv, kSrcAmpEnv, kSrcVel, kSrcKey,
    kSrcRandom, kSrcWheel, kSrcAfter, kNumSources
};
enum ModDest {
    kDstOff = 0, kDstPitch, kDstCutoff, kDstReso, kDstLevel, kDstPan,
    kDstChorus, kDstDelay, kDstReverb, kDstL1Rate, kDstL2Rate,
    kDstFM, kDstRing, kDstPW1, kDstPW2, kDstOsc1Lvl, kDstOsc2Lvl, kDstSub, kDstNoise, kNumDests
};

// WHAT 100 % MEANS for each destination. These are grovr's own JS numbers
// (`modTarget` in v3_audio.js) wherever grovr had one.
//   Cutoff      a POSITION on the knob, not hertz, so a sweep sounds like the
//               same sweep wherever it starts. dHz/dc is 2c * 7000, so at a mid
//               knob +-0.57 of position is grovr's +-4000 Hz.
//   PW          half the 0.05..0.95 span.
//   FM          the knob is quadratic: 0.63 squared times ten is grovr's 4 * f.
//   Ring        moves the whole crossfade, dry included.
// Pitch arrives from the matrix already in semitones, and the effects and LFO
// rates are handled by mpc::ModFx.
constexpr float kDestScale[kNumDests] = {
    0.0f, 1.0f, 0.6f, 0.5f, 0.4f, 1.0f,
    1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
    0.63f, 0.8f, 0.45f, 0.45f, 0.8f, 0.8f, 0.8f, 0.8f };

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
// OPEN lifts only the top of that curve (the sixth power is nothing at half way),
// so a dark patch stays where it was and a wide open one reaches 18 kHz.
inline float openCutoffHz(int kind, float c01, float open)
{
    const float hz = cutoffHzFor(kind, c01);
    if (open <= 0.0f) return hz;
    c01 = mpc::dsp::clamp(c01, 0.0f, 1.0f);
    const float c2 = c01 * c01;
    return hz + open * 11000.0f * c2 * c2 * c2;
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

// The per-sample oscillator code runs up to 64 times a sample; a call would cost
// as much as the wave.
#if defined(__GNUC__) || defined(__clang__)
#define ANALOG_INLINE inline __attribute__((always_inline))
#else
#define ANALOG_INLINE inline
#endif

// One oscillator: two neighbouring band-limited waves crossfaded by SHAPE, on ONE
// phase. The arithmetic is mpc::dsp::PolyBlepOsc's, term for term, so it sounds
// the same to the last bit; sharing the phase and leaving out a wave the blend does
// not use is what pays for unison.
struct ShapedOsc
{
    void setSampleRate(double sr) { sr_ = (float)sr; }
    void resetPhase(float phase01 = 0.0f)
    {
        phase_ = mpc::dsp::wrapPhase(phase01); triLive_ = false;
        master_ = 0.0f; held_ = 0.0f;
    }
    void setFrequency(float hz)
    {
        inc_ = hz / sr_;
        if (inc_ > 0.49f) inc_ = 0.49f;
        if (inc_ < 0.0f) inc_ = 0.0f;
    }
    // `thrifty`, for stacked copies: a trace of the next wave (the Saw position is
    // 0.1 % pulse) is dropped, because it costs as much as the wave itself.
    void setShape(const ShapeBlend& s, float pw, bool thrifty)
    {
        lo_ = s.lo; hi_ = s.hi; mix_ = thrifty && s.mix < 0.005f ? 0.0f : s.mix;
        useTri_ = lo_ == 1 || (hi_ == 1 && mix_ > 0.0f);
        setPulseWidth(pw);
    }
    void setPulseWidth(float pw) { pw_ = mpc::dsp::clamp(pw, 0.05f, 0.95f); }
    void skip() { advance(); triLive_ = false; }       // silent this sample, but its phase runs on

    // `cheapSine`: a table instead of std::sin, for stacked copies.
    ANALOG_INLINE float process(bool cheapSine)
    {
        const float ya = wave(lo_, phase_, cheapSine);
        const float y = mix_ <= 0.0f ? ya : ya + mix_ * (wave(hi_, phase_, cheapSine) - ya);
        triLive_ = useTri_;
        advance();
        return y;
    }

    // HARD SYNC. A hidden master runs at `masterHz`; each time it wraps, this
    // oscillator starts its cycle again. Every jump, its own edges and the restart,
    // is smoothed by the same two-sample polynomial the waves use, but placed by
    // when it HAPPENED: a restart cannot be seen coming in the phase, so the output
    // runs one sample late and the sample before the jump is still correctable.
    float processSync(float masterHz)
    {
        float mi = masterHz / sr_;
        mi = mi > 0.49f ? 0.49f : (mi < 0.0f ? 0.0f : mi);
        float before = 0.0f, after = 0.0f;              // corrections to the held and the new sample
        master_ += mi;
        if (master_ >= 1.0f)
        {
            master_ -= 1.0f;
            float d = master_ / mi;                     // how long ago the restart was, in samples
            if (d > 1.0f) d = 1.0f;
            run(1.0f - d, d, before, after);
            jump(naive(0.0f) - naive(phase_), d, before, after);
            phase_ = 0.0f;
            run(d, 0.0f, before, after);
        }
        else run(1.0f, 0.0f, before, after);
        const float y = held_ + before;
        held_ = naive(phase_) + after;
        triLive_ = false;
        return y;
    }

private:
    static ANALOG_INLINE float blep(float t, float dt)
    {
        if (dt <= 0.0f) return 0.0f;
        if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }
    // `fall`: the phase as seen from the falling edge.
    ANALOG_INLINE float pulse(float t, float width, float fall) const
    {
        float y = t < width ? 1.0f : -1.0f;
        y += blep(t, inc_);
        y -= blep(fall >= 1.0f ? fall - 1.0f : fall, inc_);
        return y;
    }
    ANALOG_INLINE float wave(int w, float t, bool cheapSine)
    {
        if (w == 0) return cheapSine ? mpc::dsp::WavetableSine::lookup(t) : std::sin(mpc::dsp::kTwoPi * t);
        if (w == 2) { float y = 2.0f * t - 1.0f; y -= blep(t, inc_); return y; }
        if (w == 3) return pulse(t, pw_, t + 1.0f - pw_);
        if (!triLive_) tri_ = t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t;     // joins where a triangle would be
        const float sq = pulse(t, 0.5f, t + 0.5f);
        tri_ = tri_ * (1.0f - inc_ * 0.5f) + sq * 4.0f * inc_;
        return tri_;
    }
    void advance() { phase_ += inc_; if (phase_ >= 1.0f) phase_ -= 1.0f; }

    // ---- the synced version: plain waves, and jumps smoothed as they happen
    float plain(int w, float t) const
    {
        if (w == 0) return mpc::dsp::WavetableSine::lookup(t);
        if (w == 1) return t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t;
        if (w == 2) return 2.0f * t - 1.0f;
        return t < pw_ ? 1.0f : -1.0f;
    }
    float naive(float t) const
    {
        const float a = plain(lo_, t);
        return mix_ <= 0.0f ? a : a + mix_ * (plain(hi_, t) - a);
    }
    float weight(int w) const { return (lo_ == w ? 1.0f - mix_ : 0.0f) + (hi_ == w && hi_ != lo_ ? mix_ : 0.0f); }
    static void jump(float height, float d, float& before, float& after)
    {
        before += 0.5f * height * d * d;
        after  += 0.5f * height * (2.0f * d - d * d - 1.0f);
    }
    // Runs the cycle for `part` of a sample that ends `later` samples before now.
    void run(float part, float later, float& before, float& after)
    {
        const float step = inc_ * part;
        if (step <= 0.0f) return;
        const float saw = lo_ == 3 ? 0.0f : weight(2), pul = lo_ == 3 ? 1.0f : weight(3);
        const float from = phase_;
        float to = from + step;
        if (pul > 0.0f && from < pw_ && to >= pw_) jump(-2.0f * pul, later + (to - pw_) / inc_, before, after);
        if (to >= 1.0f)
        {
            jump(2.0f * (pul - saw), later + (to - 1.0f) / inc_, before, after);
            to -= 1.0f;
            if (pul > 0.0f && to >= pw_) jump(-2.0f * pul, later + (to - pw_) / inc_, before, after);
        }
        phase_ = to;
    }

    float sr_ = 44100.0f, inc_ = 0.01f, phase_ = 0.0f, pw_ = 0.5f, mix_ = 0.0f, tri_ = 0.0f;
    float master_ = 0.0f, held_ = 0.0f;
    int   lo_ = 2, hi_ = 3;
    bool  useTri_ = false, triLive_ = false;
};

// The filter: mpc::dsp::SVF's arithmetic with the coefficients held apart from the
// state, so two stages and two channels can share one tan(), and a cutoff that is
// not moving costs none.
struct FilterCoef
{
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 2.0f;
    void set(float g, float resonance)
    {
        k = 2.0f - 1.98f * mpc::dsp::clamp(resonance, 0.0f, 1.0f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
};
enum FilterMode { kModeLP = 0, kModeBP, kModeHP, kModeNotch };
struct FilterStage
{
    float s1 = 0.0f, s2 = 0.0f;
    float process(const FilterCoef& c, float x, int mode, float drive)
    {
        if (drive > 1.0f) x = mpc::dsp::fastTanh(x * drive) / mpc::dsp::fastTanh(drive);
        const float v3 = x - s2;
        const float v1 = c.a1 * s1 + c.a2 * v3;
        const float v2 = s2 + c.a2 * s1 + c.a3 * v3;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        switch (mode)
        {
            case kModeBP:    return 1.6f * v1;          // about as loud as the low-pass
            case kModeHP:    return x - c.k * v1 - v2;
            case kModeNotch: return x - c.k * v1;
            default:         return v2;
        }
    }
};
struct FilterPair { FilterStage a, b; };                // one channel

// DRIFT's wander: smooth glides between random points, one every one to four seconds.
struct Wander
{
    float from = 0.0f, to = 0.0f, at = 0.0f, rate = 0.5f;
    void start(mpc::dsp::Xorshift32& r)
    {
        from = r.nextBipolar(); to = r.nextBipolar(); at = r.nextFloat(); rate = 0.25f + 0.75f * r.nextFloat();
    }
    float step(float seconds, mpc::dsp::Xorshift32& r)
    {
        at += rate * seconds;
        if (at >= 1.0f) { at = 0.0f; from = to; to = r.nextBipolar(); }
        return from + (to - from) * at * at * (3.0f - 2.0f * at);
    }
};

// One voice. The filter is two SVF stages; how many are used, where the
// resonance sits and how hard the input is driven is what separates the four.
struct AnalogVoice
{
    ShapedOsc osc1[kMaxUnison], osc2[kMaxUnison];
    mpc::dsp::PolyBlepOsc sub;          // one wave, no blend: the sub is a choice
    mpc::dsp::WhiteNoise noise;
    mpc::dsp::OnePoleLP colour;         // the noise's one pole, dark -> bright
    FilterCoef c1, c2;                  // the two stages, shared by both channels
    float coefHz = -1.0f, coefReso = -1.0f; int coefKind = -1;
    FilterPair left, right;             // right only runs when the copies are spread
    bool  wide = false;
    Wander wander[3];                   // osc 1, osc 2, cutoff
    float drift1 = 1.0f, drift2 = 1.0f, driftCut = 0.0f;
    float syncOct = 0.0f;               // how far above the note osc 1 runs, in octaves
    bool  syncFresh = true;
    float vel127 = 0.0f;                // the key's own velocity, for Vel>Level
    mpc::dsp::ADSR amp, fenv;
    mpc::ModVoice mod;                  // this note's LFOs and mod envelope
    // The matrix's offsets, worked out every kTick samples and moved in a
    // straight line between, so a fast envelope on Pitch or FM has no steps.
    // Pitch is held as a frequency RATIO: 1 when nothing is routed to it.
    float m[kNumDests] = {}, mStep[kNumDests] = {};
    bool  mMoving = false, mFresh = true;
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
        for (int u = 0; u < kMaxUnison; ++u) { osc1[u].setSampleRate(sr); osc2[u].setSampleRate(sr); }
        sub.setSampleRate(sr);
        coefHz = -1.0f;
        amp.setSampleRate(sr);  fenv.setSampleRate(sr);
    }
    void reset()
    {
        left = right = FilterPair();
        amp.reset(); fenv.reset();
        for (int u = 0; u < kMaxUnison; ++u) { osc1[u].resetPhase(); osc2[u].resetPhase(); }
        sub.resetPhase();
        drift1 = drift2 = 1.0f; driftCut = 0.0f; syncFresh = true;
        colour.reset();
        mod.reset(); clearMod();
        rnd = 0.0f;
        velocity = 0.0f;
    }
    void clearMod()
    {
        for (int d = 0; d < kNumDests; ++d) m[d] = mStep[d] = 0.0f;
        m[kDstPitch] = 1.0f; mMoving = false; mFresh = true;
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

        // ---- voicing ------------------------------------------------------
        addParam(intParam  ("voices", "Voices", 1, kMaxVoices, kMaxVoices));
        // Skewed: the useful glides are short, so give the low end the travel.
        addParam(floatParam("glide",  "Glide", 0.0f, 1000.0f, 0.0f, "ms", 0, 0.5f));

        // ---- MODS, MATRIX, FX: every slot and effect inert by default -----
        mods_.addParams(*this,
            {"Off", "LFO 1", "LFO 2", "Mod Env", "Filt Env", "Amp Env", "Velocity", "Key", "Random", "Mod Wheel", "Aftertouch"},
            {"Off", "Pitch", "Cutoff", "Resonance", "Level", "Pan", "Chorus", "Delay", "Reverb", "LFO 1 Rate", "LFO 2 Rate",
             "FM", "Ring", "Osc1 PW", "Osc2 PW", "Osc1 Level", "Osc2 Level", "Sub", "Noise"});

        // ---- 1.4. After everything else, and silent at these defaults ------
        addParam(intParam   ("unison",  "Unison", 1, kMaxUnison, 1));
        addParam(floatParam ("detune",  "Detune", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(floatParam ("width",   "Width",  0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam ("drift",   "Drift",  0.0f, 100.0f, 0.0f,  "%", 0));
        addParam(floatParam ("sync",    "Sync",   0.0f, 100.0f, 0.0f,  "%", 0));
        addParam(floatParam ("syncenv", "Sync Env", -100.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("filtmode", "Filter Mode", {"Low-pass", "Band-pass", "High-pass", "Notch"}, kModeLP));
        addParam(floatParam ("open",    "Open",   0.0f, 100.0f, 0.0f,  "%", 0));
        addParam(boolParam  ("legato",  "Legato", false));
        addParam(floatParam ("vellevel", "Vel>Level", 0.0f, 100.0f, 80.0f, "%", 0));
        addParam(floatParam ("warmth",  "Warmth", 0.0f, 100.0f, 0.0f,  "%", 0));
        addParam(intParam   ("bendrange", "Bend Range", 0, 24, 2, "st"));

        addPrograms();
    }

    bool formatValue(int index, float plain, std::string& out) override { return mods_.formatValue(*this, index, plain, out); }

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
        mods_.prepare(sampleRate, kTick);
        // How long the output must be silent before the DC blockers are retired.
        dcFlush_ = (int)(sampleRate * 0.03) + 2;
        bendRange_ = -1;
        reset();
    }

    void reset() override
    {
        for (AnalogVoice& v : voices_) v.reset();
        alloc_.reset();
        dcL_.reset(); dcR_.reset();
        mods_.reset(); tickLeft_ = 0;
        wheel_ = 0.0f;
        after_ = 0.0f;
        silentFor_ = dcFlush_ + 1;
        gain_ = mpc::dsp::dbToGain(get(kLevel));
        lastHz_ = -1.0f;
        numHeld_ = 0;
        warm_ = get(kWarmth) * 0.01f;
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

        mods_.readBlock(*this, ctx);
        const bool panMod = mods_.matrix.isRouted(kDstPan);

        // ---- 1.4 ----
        const auto routed = [&](int d) { return mods_.matrix.isRouted(d); };
        const int   U        = clamp(getInt(kUnison), 1, kMaxUnison);
        const float detune   = get(kDetune) * 0.01f, width = get(kWidth) * 0.01f;
        const bool  wide     = U > 1 && width > 0.0f;
        const float uniLevel = 1.0f / std::sqrt((float)U);
        float uniRatio[kMaxUnison], uniL[kMaxUnison], uniR[kMaxUnison];
        for (int u = 0; u < U; ++u)
        {
            // Up to 50 cents each way, squared: the useful spreads are small ones.
            uniRatio[u] = mpc::dsp::centsToRatio(kUniOff[U][u] * 50.0f * detune * detune);
            uniL[u] = uniR[u] = uniLevel;
            if (wide)
            {
                const float p = kUniOff[U][u] * width;
                uniL[u] = uniLevel * std::sqrt(1.0f - p);
                uniR[u] = uniLevel * std::sqrt(1.0f + p);
            }
        }
        drift_ = get(kDrift) * 0.01f; unison_ = U;
        const float sync01  = get(kSync) * 0.01f, syncEnv = get(kSyncEnv) * 0.01f;
        const bool  syncOn  = sync01 > 0.0f || syncEnv != 0.0f;
        const int   fmode   = clamp(getInt(kFiltMode), 0, 3);
        const float open01  = get(kOpen) * 0.01f;
        legato_ = getBool(kLegato);
        const float velAmt  = get(kVelLevel) * 0.01f;
        const bool  velAsWas = velAmt > 0.7999f && velAmt < 0.8001f;     // the fixed law before 1.4
        const float warmTo  = get(kWarmth) * 0.01f;
        if (getInt(kBendRange) != bendRange_) { bendRange_ = getInt(kBendRange); alloc_.setBendRange((float)bendRange_); }
        // A source nobody can hear keeps its phase and does no other work. Osc 2 at
        // level 0 still counts as heard while it bends or rings osc 1.
        const bool osc2On  = lvl2 > 0.0f || fm01 > 0.0f || ring > 0.0f || routed(kDstOsc2Lvl) || routed(kDstFM) || routed(kDstRing);
        const bool subOn   = sub01 > 0.0f || routed(kDstSub);
        const bool noiseOn = noise01 > 0.0f || routed(kDstNoise);

        voiceLimit_ = clamp(getInt(kVoices), 1, kMaxVoices);
        // Read here so a note-on in this block starts with the knob's value;
        // the glide itself is set up once per note, in handleMidi.
        glideMs_ = get(kGlide);

        for (AnalogVoice& v : voices_)
        {
            v.amp.set(get(kAmpA), get(kAmpD), get(kAmpS) * 0.01f, get(kAmpR));
            v.fenv.set(get(kFiltA), get(kFiltD), get(kFiltS) * 0.01f, get(kFiltR));
            for (int u = 0; u < U; ++u) { v.osc1[u].setShape(s1, pw1, U > 1); v.osc2[u].setShape(s2, pw2, U > 1); }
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

            for (int at = frame; at < segmentEnd; )
            {
              const bool ticked = tickLeft_ == 0;
              if (ticked) { tickLeft_ = kTick; mods_.tick(); }
              const int len = tickLeft_ < segmentEnd - at ? tickLeft_ : segmentEnd - at;
              tickLeft_ -= len;
              float bufL[kTick] = {}, bufR[kTick] = {};
              bool sounding = false;
              const int newest = newestActive();

              for (int vi = 0; vi < kMaxVoices; ++vi)
              {
                AnalogVoice& v = voices_[vi];
                if (!v.amp.isActive()) continue;
                sounding = true;
                // The filter envelope first: it is also a source, and what it
                // moves has to arrive with it, not a step later.
                float fenv[kTick];
                for (int i = 0; i < len; ++i) fenv[i] = v.fenv.process();
                modulate(v, ticked && !v.mFresh, fenv[len - 1], len, vi == newest);

                if (drift_ > 0.0f && ticked)
                {
                    const float dt = (float)kTick / sampleRate_;
                    v.drift1   = mpc::dsp::centsToRatio(18.0f * drift_ * v.wander[0].step(dt, rng_));
                    v.drift2   = mpc::dsp::centsToRatio(18.0f * drift_ * v.wander[1].step(dt, rng_));
                    v.driftCut = 0.04f * drift_ * v.wander[2].step(dt, rng_);
                }
                else if (drift_ <= 0.0f) { v.drift1 = v.drift2 = 1.0f; v.driftCut = 0.0f; }

                // How far osc 1 runs above the note while synced, as a ratio that
                // moves smoothly to where the mod envelope will be.
                float syncRatio = 1.0f, syncStep = 1.0f;
                if (syncOn)
                {
                    const float to = 3.0f * clamp(sync01 + syncEnv * v.mod.env.value, 0.0f, 1.0f);
                    if (v.syncFresh) v.syncOct = to;
                    syncRatio = std::exp2(v.syncOct);
                    if (to != v.syncOct) syncStep = std::exp2((to - v.syncOct) / (float)len);
                    v.syncOct = to;
                }
                v.syncFresh = !syncOn;

                if (wide && !v.wide) v.right = v.left;  // the second channel joins where the first is
                v.wide = wide;
                const float velGain = velAsWas ? v.velocity : 1.0f - velAmt + velAmt * v.vel127;

                for (int i = 0; i < len && v.amp.isActive(); ++i)
                {
                    const float fe = fenv[i];

                    // EVERY OFFSET IS ADDED to a local copy; the parameters
                    // themselves are never written, so the panel keeps showing
                    // what was set.
                    if (v.mMoving) for (int d = 1; d < kNumDests; ++d) v.m[d] += v.mStep[d];
                    const float mCut = v.m[kDstCutoff], mReso = v.m[kDstReso], mLvl = v.m[kDstLevel], mPan = v.m[kDstPan];
                    const float mPw1 = v.m[kDstPW1], mPw2 = v.m[kDstPW2], mFM = v.m[kDstFM], mRing = v.m[kDstRing];
                    const float mL1 = v.m[kDstOsc1Lvl], mL2 = v.m[kDstOsc2Lvl], mSub = v.m[kDstSub], mNoise = v.m[kDstNoise];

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
                    const float hz = v.advanceGlide() * bend * v.m[kDstPitch];
                    // A PW route is a CALL rather than arithmetic, so this one
                    // does need the test: issuing it with the block's own
                    // value would be harmless but pointless, eight times a
                    // sample.
                    if (mPw1 != 0.0f) for (int u = 0; u < U; ++u) v.osc1[u].setPulseWidth(pw1 + mPw1);
                    if (mPw2 != 0.0f) for (int u = 0; u < U; ++u) v.osc2[u].setPulseWidth(pw2 + mPw2);

                    const float fmv = mFM == 0.0f ? fm01
                                     : mpc::dsp::clamp(fm01 + mFM, 0.0f, 1.0f);
                    const float ringv = mRing == 0.0f ? ring
                                      : mpc::dsp::clamp(ring + mRing, 0.0f, 1.0f);
                    // A NEGATIVE LEVEL IS A PHASE INVERSION DRESSED AS A
                    // VOLUME, so the four source levels floor at zero. Adding
                    // 0.0f is exact, and so is max(x, 0) on a knob value that
                    // is already non-negative — an unrouted patch is
                    // untouched.
                    auto lvlOf = [](float base, float m) {
                        const float x = base + m;
                        return x < 0.0f ? 0.0f : x;
                    };

                    // One copy of the pair: osc 2, then osc 1 bent and ringed by it.
                    auto pair = [&](int u, float f, float& y1, float& y2)
                    {
                        const float f2 = o2fixed ? 261.6256f * o2ratio : f * o2ratio;
                        v.osc2[u].setFrequency(drift_ > 0.0f ? f2 * v.drift2 : f2);
                        if (osc2On) y2 = v.osc2[u].process(U > 1);
                        else { v.osc2[u].skip(); y2 = 0.0f; }

                        // FM: the deviation is in hertz and it is osc2's RAW
                        // output, before its level — a modulator turned down is
                        // still a modulator.
                        const float f1 = drift_ > 0.0f ? f * v.drift1 : f;
                        if (syncOn)
                        {
                            v.osc1[u].setFrequency(f1 * syncRatio + fmv * fmv * v.noteHz * 10.0f * y2);
                            y1 = v.osc1[u].processSync(f1);
                        }
                        else
                        {
                            v.osc1[u].setFrequency(f1 + fmv * fmv * v.noteHz * 10.0f * y2);
                            y1 = v.osc1[u].process(U > 1);
                        }

                        // RING CROSSFADES osc1 from dry to osc1 x osc2, which is
                        // what grovr's knob does. It touches osc1 only: osc2 keeps
                        // its own level path, so a ring patch can still have the
                        // modulator in the mix.
                        y1 = y1 * (1.0f - ringv) + (y1 * y2) * ringv;
                    };
                    const float l1 = lvlOf(lvl1, mL1), l2 = lvlOf(lvl2, mL2);
                    float y1 = 0.0f, y2 = 0.0f, stackL = 0.0f, stackR = 0.0f;
                    if (U == 1) pair(0, hz, y1, y2);
                    else for (int u = 0; u < U; ++u)
                    {
                        pair(u, hz * uniRatio[u], y1, y2);
                        const float both = y1 * l1 + y2 * l2;
                        stackL += both * uniL[u];
                        stackR += both * uniR[u];
                    }
                    syncRatio *= syncStep;

                    v.sub.setFrequency(hz * 0.5f);
                    const float n  = noiseOn ? v.colour.process(v.noise.process()) : 0.0f;
                    const float sb = subOn ? v.sub.process() : 0.0f;
                    const float raw = U == 1
                        ? y1 * l1 + y2 * l2
                                    + sb * lvlOf(sub01, mSub) * 0.55f
                                    + n * lvlOf(noise01, mNoise) * 2.0f
                        : stackL + sb * lvlOf(sub01, mSub) * 0.55f + n * lvlOf(noise01, mNoise) * 2.0f;

                    // the filter envelope (BIPOLAR) plus key tracking
                    const float c = cut01 + mCut + fenvAmt * fe
                                  + keytrk * ((float)v.note - 60.0f) * (1.0f / 60.0f);

                    const float r = mReso == 0.0f ? reso : mpc::dsp::clamp(reso + mReso, 0.0f, 1.0f);
                    setFilter(v, fkind, openCutoffHz(fkind, drift_ > 0.0f ? c + v.driftCut : c, open01), r);
                    const float y  = runFilter(v, v.left, fkind, fmode, raw, r, drive01);
                    const float yr = wide ? runFilter(v, v.right, fkind, fmode, raw - stackL + stackR, r, drive01) : y;
                    const float env = v.amp.process();
                    const float amp  = y * env * velGain * lvlOf(1.0f, mLvl);
                    const float ampR = wide ? yr * env * velGain * lvlOf(1.0f, mLvl) : amp;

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
                    bufL[i] += amp * vl;
                    bufR[i] += ampR * vr;
                }
                if (!v.amp.isActive()) { alloc_.voiceFinished(vi); v.reset(); }
              }

              // WARMTH: a slightly lopsided soft curve, so it adds even harmonics as
              // well as odd ones. Its slope at zero is held near 1.5 at full, so
              // quiet sounds thicken instead of only the peaks being shaved.
              if (warmTo > 0.0f || warm_ > 0.0f)
              {
                  const float bias = 0.18f, d = 1.8f;
                  const float zero = mpc::dsp::fastTanh(bias), scale = 1.5f / (d * (1.0f - zero * zero));
                  for (int i = 0; i < len; ++i)
                  {
                      warm_ += 0.002f * (warmTo - warm_);
                      bufL[i] += warm_ * (scale * (mpc::dsp::fastTanh(d * bufL[i] + bias) - zero) - bufL[i]);
                      bufR[i] += warm_ * (scale * (mpc::dsp::fastTanh(d * bufR[i] + bias) - zero) - bufR[i]);
                  }
                  if (warmTo == 0.0f && warm_ < 1.0e-4f) warm_ = 0.0f;
              }

              // THE EFFECTS, on the voices' way out and before Level, which is
              // where grovr puts them: the knob after them is the track's.
              mods_.effects(bufL, bufR, len);

              for (int i = 0; i < len; ++i)
              {
                float mixL = bufL[i], mixR = bufR[i];
                gain_ += 0.002f * (targetGain - gain_);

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
                // ⚠️ BUT NOT WHILE AN EFFECT STILL RINGS: what counts is what
                // comes out of the effects, not whether a voice is sounding.
                const bool quiet = !sounding && mixL < 1.0e-7f && mixL > -1.0e-7f && mixR < 1.0e-7f && mixR > -1.0e-7f;
                silentFor_ = quiet ? silentFor_ + 1 : 0;
                if (quiet && silentFor_ > dcFlush_)
                {
                    silentFor_ = dcFlush_ + 1;
                    // The reset is DEFENSIVE and no test can justify it: the
                    // short-circuit already writes zero, so all it changes is
                    // a frozen y1_ re-injected at the next note-on, bounded by
                    // the envelope's own -66 dB floor. Mutation-checked and it
                    // survives. Kept because it makes the invariant simple —
                    // silence means the blocker holds nothing — not because
                    // anything can hear it.
                    dcL_.reset(); dcR_.reset();
                    outL[at + i] = 0.0f;
                    if (outR) outR[at + i] = 0.0f;
                    continue;
                }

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
                outL[at + i] = mixL * panL;
                if (outR) outR[at + i] = mixR * panR;
              }
              at += len;
            }
            frame = segmentEnd;
        }
    }

    void parameterChanged(int index, float plainValue) override
    {
        (void)index; (void)plainValue;   // nothing is computed off the audio thread
    }

private:
    // One voice's modulation over the next `len` samples, ending where the
    // filter envelope will then be. A note that has just started begins at the
    // offsets it has with that envelope at zero.
    void modulate(AnalogVoice& v, bool advance, float fenvEnd, int len, bool newest)
    {
        if (advance) v.mod.tick(mods_);
        float to[kNumDests];
        if (v.mFresh) { offsets(v, 0.0f, v.m); v.mFresh = false; }
        offsets(v, fenvEnd, to);
        if (newest) mods_.setShared(to);
        v.mMoving = false;
        for (int d = 1; d < kNumDests; ++d)
        {
            const float gap = to[d] - v.m[d];
            if (gap < 1.0e-7f && gap > -1.0e-7f) { v.m[d] = to[d]; v.mStep[d] = 0.0f; }
            else { v.mStep[d] = gap / (float)len; v.mMoving = true; }
        }
    }
    void offsets(const AnalogVoice& v, float fenv, float* m) const
    {
        const float src[kNumSources] = {
            0.0f, v.mod.lfo[0], v.mod.lfo[1], v.mod.env.value, fenv, v.amp.level(), v.velocity,
            // grovr's own law: middle C is neutral and two octaves either way is full scale.
            ((float)v.note - 60.0f) / 24.0f,
            v.rnd, wheel_, after_ };
        mods_.matrix.apply(src, m, kNumDests);
        for (int d = 1; d < kNumDests; ++d) m[d] *= kDestScale[d];
        m[kDstPitch] = m[kDstPitch] == 0.0f ? 1.0f : mpc::dsp::semitonesToRatio(m[kDstPitch]);
    }

    // THE FOUR CHARACTERS. FILTER_DESC in grovr is the spec, quoted here so the
    // code and the sentence the user reads cannot drift apart:
    //   12 dB  "2-pole, 12 dB/oct — gentle, the original"
    //   Ladder "4-pole, 24 dB/oct — creamy, resonance spread across the stages"
    //   Acid   "4-pole with the resonance piled on one stage, then driven"
    //   Growl  "driven INTO the resonance — dirt that grows with RESO"
    // The coefficients both channels use: how the resonance is shared between the
    // two stages is most of what separates the four.
    void setFilter(AnalogVoice& v, int kind, float hz, float reso) const
    {
        if (hz == v.coefHz && reso == v.coefReso && kind == v.coefKind) return;
        v.coefHz = hz; v.coefReso = reso; v.coefKind = kind;
        const float g = std::tan(mpc::dsp::kPi * mpc::dsp::clamp(hz, 5.0f, 0.49f * sampleRate_) / sampleRate_);
        switch (kind)
        {
            case kF12db:   v.c1.set(g, reso); break;
            // The resonance is shared out, so neither stage peaks alone and
            // the whole thing stays creamy where Acid screams.
            case kFLadder: v.c1.set(g, reso * 0.62f); v.c2 = v.c1; break;
            // Nearly all the Q on ONE stage, then a hard drive after it — the
            // squelch is distortion of a peak, not a louder peak.
            case kFAcid:   v.c1.set(g, reso * 0.99f); v.c2.set(g, 0.0f); break;
            default:       v.c1.set(g, reso * 0.80f); v.c2.set(g, reso * 0.45f); break;
        }
    }
    // One channel through the voice's filter. FILTER MODE changes what both stages
    // give out, so each mode has four characters too.
    static float runFilter(const AnalogVoice& v, FilterPair& f, int kind, int mode, float x, float reso, float drive01)
    {
        switch (kind)
        {
            case kF12db:
                return f.a.process(v.c1, x, mode, 1.0f + drive01 * 9.0f);
            case kFLadder:
                return f.b.process(v.c2, f.a.process(v.c1, x, mode, 1.0f + drive01 * 9.0f), mode, 1.0f);
            case kFAcid:
            {
                const float y = f.b.process(v.c2, f.a.process(v.c1, x, mode, 1.0f), mode, 1.0f);
                const float d = 1.0f + drive01 * 11.0f;
                return mpc::dsp::fastTanh(y * d) / mpc::dsp::fastTanh(d);
            }
            // The drive is BEFORE the filter and rises with RESO, so turning
            // the resonance up makes it dirtier rather than just sharper.
            default:
                return f.b.process(v.c2, f.a.process(v.c1, x, mode, 1.0f + drive01 * 6.0f + reso * 5.0f), mode, 1.0f);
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
        i.version = 1410;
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
        using namespace mpc::dsp;            // the LFO shapes and modes
        const auto hertz = [](float hz) { return lfoKnobForHz(hz); };
        const auto beats = [](float b) { return lfoKnobForBeats(b); };
        const float dual = Chorus::kDual;    // the chorus this synth had before 1.3
        // Pitch amounts are curved: 100 % is an octave, 10 % is 0.12 semitones.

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
            {kChorus, 72}, {kChDepth, 45}, {kChType, dual},
            // A SLOW FREE LFO, so the pad breathes across the whole chord
            // rather than each note breathing separately — the difference
            // `Free` exists for.
            {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.13f)}, {kL2Mode, (float)kLfoFree},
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
            {kL1Shape, kLfoTriangle}, {kL1Rate, hertz(0.55f)}, {kL1Mode, (float)kLfoFree},
            {kSrc1, (float)kSrcLfo1}, {kDst1, (float)kDstPW1}, {kAmt1, 70.0f},
            {kSrc2, (float)kSrcAfter}, {kDst2, (float)kDstPitch}, {kAmt2, 20} });

        patch("Rubber Keys", {
            {kOsc1Shape, 55.0f}, {kOsc1Level, 80.0f},
            {kOsc2Shape, 0.0f}, {kOsc2Level, 0.0f}, {kOsc2Semi, 12.0f},
            {kFM, 18.0f},                    // a touch of bell on the attack
            {kFilter, (float)kF12db}, {kCutoff, 46.0f}, {kReso, 12.0f},
            {kFilterEnv, 50.0f},
            {kAmpA, 2.0f}, {kAmpD, 700.0f}, {kAmpS, 25.0f}, {kAmpR, 260.0f},
            {kFiltA, 1.0f}, {kFiltD, 220.0f}, {kFiltS, 0.0f}, {kFiltR, 240.0f},
            {kChorus, 32}, {kChDepth, 20}, {kChType, dual},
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
            {kL1Shape, kLfoSine}, {kL1Rate, hertz(0.09f)}, {kL1Mode, (float)kLfoFree},
            {kL2Shape, kLfoSteps}, {kL2Rate, hertz(1.4f)}, {kL2Mode, (float)kLfoFree},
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
            {kL1Shape, kLfoSquare}, {kL1Rate, beats(0.25f)}, {kL1Mode, (float)kLfoSync},  // 1/16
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
            {kChorus, 48}, {kChDepth, 30}, {kChType, dual},
            {kL1Shape, kLfoSawDown}, {kL1Rate, beats(4)}, {kL1Mode, (float)kLfoSyncRetrig}, // 1 bar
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
            int slot = 0;
            for (const Route& r : routes)
            {
                v[(size_t)(kSrc1 + slot)] = (float)r.src;
                v[(size_t)(kDst1 + slot)] = (float)r.dst;
                v[(size_t)(kAmt1 + slot++)] = r.amt;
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
            {kAmpA, 4}, {kAmpS, 95}, {kAmpR, 130}, {kVoices, 1}, {kGlide, 80}, {kChorus, 28.8f}, {kChDepth, 18}, {kChType, dual},
            {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.17f)} },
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
            {kL1Shape, kLfoSine}, {kL1Rate, beats(0.5f)}, {kL1Mode, sync}, {kL2Shape, kLfoTriangle}, {kL2Rate, beats(4)}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstCutoff, 34}, {kSrcLfo2, kDstReso, 30} });

        // Leads
        voiced("Saw Lead", {
            {kLevel, 1}, {kOsc1Level, 85}, {kOsc2Level, 70}, {kOsc2Fine, 9}, {kFilter, ladder}, {kCutoff, 76}, {kReso, 12},
            {kFilterEnv, 15}, {kFiltD, 350}, {kFiltS, 40}, {kAmpA, 4}, {kAmpS, 90}, {kAmpR, 180},
            {kVoices, 1}, {kGlide, 60}, {kChorus, 35.2f}, {kChDepth, 22}, {kChType, dual}, {kL1Shape, kLfoSine}, {kL1Rate, hertz(5.6f)} },
            { {kSrcLfo1, kDstPitch, 12.65f}, {kSrcAfter, kDstCutoff, 25} });
        voiced("Robot Lead", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 38}, {kOsc1Level, 90}, {kOsc2Shape, 0}, {kOsc2Fixed, 1}, {kOsc2Semi, -9}, {kRing, 62},
            {kFilter, acid}, {kCutoff, 46}, {kReso, 58}, {kDrive, 35}, {kFilterEnv, 28}, {kFiltD, 260}, {kFiltS, 30},
            {kAmpA, 2}, {kAmpS, 85}, {kAmpR, 120}, {kVoices, 1}, {kGlide, 30} },
            { {kSrcWheel, kDstRing, 45}, {kSrcVel, kDstCutoff, 22} });
        voiced("Hoover", {
            {kLevel, -5}, {kOsc1Shape, 88}, {kOsc1PW, 40}, {kOsc1Level, 85}, {kOsc2Shape, 100}, {kOsc2PW, 35}, {kOsc2Level, 80}, {kOsc2Semi, -12},
            {kSubLevel, 35}, {kCutoff, 82}, {kReso, 10}, {kFilterEnv, 0}, {kFiltA, 1}, {kFiltD, 190}, {kFiltS, 0},
            {kAmpA, 6}, {kAmpS, 95}, {kAmpR, 260}, {kVoices, 1}, {kGlide, 110}, {kChorus, 100}, {kChDepth, 85}, {kChType, dual},
            {kL1Shape, kLfoTriangle}, {kL1Rate, hertz(4.2f)} },
            { {kSrcLfo1, kDstPW2, 60}, {kSrcLfo1, kDstPW1, -45}, {kSrcFiltEnv, kDstPitch, -67.08f} });
        voiced("Breathy Flute", {
            {kLevel, 6}, {kOsc1Shape, 14}, {kOsc1Level, 85}, {kNoiseLevel, 5}, {kNoiseColour, 80},
            {kCutoff, 52}, {kReso, 22}, {kKeyTrack, 60}, {kFilterEnv, 0}, {kFiltA, 1}, {kFiltD, 130}, {kFiltS, 15},
            {kAmpA, 65}, {kAmpS, 88}, {kAmpR, 200}, {kVoices, 1}, {kGlide, 25},
            {kL1Shape, kLfoSine}, {kL1Rate, hertz(4.9f)} },
            { {kSrcFiltEnv, kDstNoise, 30}, {kSrcLfo1, kDstPitch, 10.95f}, {kSrcLfo1, kDstLevel, 22} });

        // Keys
        voiced("Tine Keys", {
            {kLevel, -5}, {kOsc1Shape, 0}, {kOsc1Level, 100}, {kOsc2Shape, 0}, {kOsc2Semi, 24}, {kFM, 6},
            {kCutoff, 80}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 1}, {kAmpD, 1500}, {kAmpS, 22}, {kAmpR, 320},
            {kFiltA, 1}, {kFiltD, 320}, {kFiltS, 0}, {kChorus, 35.2f}, {kChDepth, 22}, {kChType, dual}, {kL1Shape, kLfoSine}, {kL1Rate, hertz(4.4f)} },
            { {kSrcFiltEnv, kDstFM, 15}, {kSrcVel, kDstFM, 12}, {kSrcLfo1, kDstPan, 45} });
        voiced("Clav", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 14}, {kOsc1Level, 100}, {kOsc2Shape, 100}, {kOsc2PW, 24}, {kOsc2Level, 45}, {kOsc2Semi, 12},
            {kFilter, acid}, {kCutoff, 45}, {kReso, 28}, {kDrive, 20}, {kFilterEnv, 45}, {kKeyTrack, 35},
            {kAmpA, 1}, {kAmpD, 420}, {kAmpS, 12}, {kAmpR, 60}, {kFiltA, 1}, {kFiltD, 140}, {kFiltS, 0} },
            { {kSrcVel, kDstCutoff, 38}, {kSrcWheel, kDstReso, 90} });
        voiced("Drawbar Organ", {
            {kLevel, -8}, {kOsc1Shape, 0}, {kOsc1Level, 80}, {kOsc2Shape, 6}, {kOsc2Level, 50}, {kOsc2Semi, 19}, {kSubLevel, 85}, {kSubWave, 2},
            {kCutoff, 78}, {kReso, 0}, {kDrive, 14}, {kFilterEnv, 0}, {kAmpA, 2}, {kAmpD, 100}, {kAmpS, 100}, {kAmpR, 40},
            {kFiltA, 1}, {kFiltD, 70}, {kFiltS, 0}, {kChorus, 76.8f}, {kChDepth, 48}, {kChType, dual}, {kL1Shape, kLfoSine}, {kL1Rate, hertz(6.4f)} },
            { {kSrcLfo1, kDstPan, 32}, {kSrcLfo1, kDstLevel, 25}, {kSrcFiltEnv, kDstOsc2Lvl, 70} });

        // Plucks and bells
        voiced("Soft Pluck", {
            {kLevel, 2}, {kOsc1Shape, 45}, {kOsc1Level, 85}, {kOsc2Shape, 60}, {kOsc2Level, 45}, {kOsc2Fine, -8},
            {kCutoff, 30}, {kReso, 14}, {kFilterEnv, 48}, {kAmpA, 1}, {kAmpD, 480}, {kAmpS, 0}, {kAmpR, 380},
            {kFiltA, 1}, {kFiltD, 130}, {kFiltS, 0}, {kFiltR, 130}, {kChorus, 51.2f}, {kChDepth, 32}, {kChType, dual} },
            { {kSrcRandom, kDstPan, 60}, {kSrcVel, kDstCutoff, 28}, {kSrcRandom, kDstCutoff, 10} });
        voiced("Kalimba", {
            {kLevel, 2}, {kOsc1Shape, 0}, {kOsc1Level, 100}, {kOsc2Shape, 0}, {kOsc2Semi, 24}, {kOsc2Fine, 50}, {kFM, 0}, {kNoiseColour, 60},
            {kCutoff, 70}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 1}, {kAmpD, 650}, {kAmpS, 0}, {kAmpR, 500},
            {kFiltA, 1}, {kFiltD, 45}, {kFiltS, 0} },
            { {kSrcFiltEnv, kDstFM, 70}, {kSrcFiltEnv, kDstNoise, 65}, {kSrcRandom, kDstPan, 30} });
        voiced("Glass Bell", {
            {kLevel, 4}, {kOsc1Shape, 0}, {kOsc1Level, 90}, {kOsc2Shape, 0}, {kOsc2Semi, 22}, {kOsc2Fine, 30}, {kFM, 18},
            {kCutoff, 95}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 1}, {kAmpD, 3200}, {kAmpS, 0}, {kAmpR, 2600},
            {kFiltA, 1}, {kFiltD, 1600}, {kFiltS, 0}, {kFiltR, 1600}, {kChorus, 48}, {kChDepth, 30}, {kChType, dual} },
            { {kSrcFiltEnv, kDstFM, 30}, {kSrcKey, kDstFM, -20}, {kSrcRandom, kDstPan, 50} });

        // Strings, brass, pads
        voiced("String Machine", {
            {kLevel, -6}, {kOsc1Level, 65}, {kOsc2Level, 50}, {kOsc2Semi, 12}, {kOsc2Fine, 6}, {kCutoff, 66}, {kReso, 4}, {kFilterEnv, 0},
            {kAmpA, 220}, {kAmpS, 95}, {kAmpR, 700}, {kChorus, 100}, {kChDepth, 90}, {kChType, dual}, {kL1Shape, kLfoSine}, {kL1Rate, hertz(5.2f)} },
            { {kSrcLfo1, kDstPitch, 8.944f}, {kSrcWheel, kDstOsc2Lvl, 50} });
        voiced("Soft Brass", {
            {kLevel, -7}, {kOsc1Level, 85}, {kOsc2Level, 65}, {kOsc2Fine, -11}, {kFilter, ladder}, {kCutoff, 28}, {kReso, 10}, {kFilterEnv, 36},
            {kAmpA, 28}, {kAmpS, 88}, {kAmpR, 190}, {kFiltA, 75}, {kFiltD, 420}, {kFiltS, 55}, {kFiltR, 180}, {kKeyTrack, 25} },
            { {kSrcVel, kDstCutoff, 24}, {kSrcAfter, kDstCutoff, 25}, {kSrcRandom, kDstPitch, 7.746f} });
        voiced("Breath Choir", {
            {kLevel, -4}, {kOsc1Shape, 100}, {kOsc1PW, 30}, {kOsc1Level, 55}, {kOsc2Shape, 85}, {kOsc2PW, 60}, {kOsc2Level, 40}, {kOsc2Fine, 13},
            {kNoiseLevel, 7}, {kNoiseColour, 70}, {kFilter, ladder}, {kCutoff, 37}, {kReso, 70}, {kFilterEnv, 0},
            {kAmpA, 480}, {kAmpS, 90}, {kAmpR, 1100}, {kChorus, 96}, {kChDepth, 60}, {kChType, dual}, {kL1Shape, kLfoSine}, {kL1Rate, hertz(0.21f)}, {kL2Shape, kLfoSine}, {kL2Rate, hertz(4.7f)} },
            { {kSrcLfo1, kDstCutoff, 9}, {kSrcLfo2, kDstPitch, 10}, {kSrcLfo1, kDstPW1, 35} });
        voiced("Night Pad", {
            {kLevel, -4}, {kOsc1Shape, 28}, {kOsc1Level, 75}, {kOsc2Shape, 50}, {kOsc2Level, 40}, {kOsc2Semi, -12}, {kOsc2Fine, 9}, {kSubLevel, 35}, {kSubWave, 2},
            {kFilter, ladder}, {kCutoff, 26}, {kReso, 25}, {kFilterEnv, 14}, {kAmpA, 1500}, {kAmpS, 90}, {kAmpR, 2600},
            {kFiltA, 2500}, {kFiltD, 3000}, {kFiltS, 60}, {kFiltR, 2400}, {kChorus, 80}, {kChDepth, 50}, {kChType, dual},
            {kL1Shape, kLfoSine}, {kL1Rate, hertz(0.11f)}, {kL1Mode, retrig}, {kL2Shape, kLfoTriangle}, {kL2Rate, hertz(0.07f)} },
            { {kSrcLfo1, kDstPan, 60}, {kSrcLfo2, kDstCutoff, 18}, {kSrcWheel, kDstCutoff, 40} });
        voiced("Shimmer Pad", {
            {kLevel, -7}, {kOsc1Shape, 60}, {kOsc1Level, 60}, {kOsc2Shape, 0}, {kOsc2Level, 45}, {kOsc2Semi, 24}, {kOsc2Fine, 5},
            {kCutoff, 50}, {kReso, 40}, {kFilterEnv, 0}, {kAmpA, 600}, {kAmpS, 90}, {kAmpR, 1500}, {kChorus, 100}, {kChDepth, 65}, {kChType, dual},
            {kL1Shape, kLfoSteps}, {kL1Rate, beats(0.25f)}, {kL1Mode, sync}, {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.23f)} },
            { {kSrcLfo1, kDstCutoff, 22}, {kSrcLfo1, kDstOsc2Lvl, 40}, {kSrcLfo2, kDstPan, 45} });
        voiced("Closing Pad", {
            // The filter envelope the other way round: it starts open and folds in.
            {kLevel, -1}, {kOsc1Shape, 80}, {kOsc1Level, 60}, {kOsc2Level, 60}, {kOsc2Semi, 7}, {kOsc2Fine, 7}, {kCutoff, 74}, {kReso, 30}, {kFilterEnv, -52},
            {kAmpA, 120}, {kAmpS, 85}, {kAmpR, 1200}, {kFiltA, 1900}, {kFiltD, 3000}, {kFiltS, 80}, {kFiltR, 1200}, {kChorus, 64}, {kChDepth, 40}, {kChType, dual},
            {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.19f)} },
            { {kSrcLfo2, kDstPW1, 50}, {kSrcRandom, kDstPan, 40} });

        // In time with the song
        voiced("Gated Strings", {
            {kLevel, -8}, {kOsc1Level, 46}, {kOsc2Level, 42}, {kOsc2Fine, 16}, {kCutoff, 70}, {kReso, 8}, {kFilterEnv, 0},
            {kAmpA, 15}, {kAmpS, 95}, {kAmpR, 300}, {kChorus, 72}, {kChDepth, 45}, {kChType, dual}, {kL1Shape, kLfoSquare}, {kL1Rate, beats(0.25f)}, {kL1Mode, sync},
            {kL2Shape, kLfoTriangle}, {kL2Rate, beats(8)}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstOsc1Lvl, 58}, {kSrcLfo1, kDstOsc2Lvl, 53}, {kSrcLfo2, kDstCutoff, 30} });
        voiced("Dotted Pulse", {
            {kLevel, -7}, {kOsc1Shape, 100}, {kOsc1PW, 35}, {kOsc1Level, 80}, {kOsc2Shape, 66.7f}, {kOsc2Level, 35}, {kOsc2Semi, 12},
            {kFilter, ladder}, {kCutoff, 38}, {kReso, 48}, {kFilterEnv, 0}, {kAmpA, 3}, {kAmpS, 90}, {kAmpR, 350}, {kChorus, 40}, {kChDepth, 25}, {kChType, dual},
            {kL1Shape, kLfoSawDown}, {kL1Rate, beats(0.75f)}, {kL1Mode, sync}, {kL2Shape, kLfoSine}, {kL2Rate, beats(2)}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstCutoff, 38}, {kSrcLfo1, kDstLevel, 75}, {kSrcLfo2, kDstPan, 70} });
        voiced("Octave Bounce", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 25}, {kOsc1Level, 85}, {kCutoff, 72}, {kReso, 6}, {kFilterEnv, 20},
            {kAmpA, 1}, {kAmpD, 700}, {kAmpS, 45}, {kAmpR, 90}, {kFiltD, 200},
            {kL1Shape, kLfoSquare}, {kL1Rate, beats(0.25f)}, {kL1Mode, syncRtg}, {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.8f)} },
            { {kSrcLfo1, kDstPitch, 70.71f}, {kSrcLfo2, kDstPW1, 35} });

        // Stabs and effects
        voiced("Rave Stab", {
            {kLevel, 3}, {kOsc1Level, 85}, {kOsc2Level, 75}, {kOsc2Semi, 7}, {kSubLevel, 45}, {kNoiseLevel, 4},
            {kFilter, growl}, {kCutoff, 42}, {kReso, 28}, {kDrive, 45}, {kFilterEnv, 45},
            {kAmpA, 1}, {kAmpD, 360}, {kAmpS, 0}, {kAmpR, 160}, {kFiltA, 1}, {kFiltD, 240}, {kFiltS, 0}, {kChorus, 32}, {kChDepth, 20}, {kChType, dual} },
            { {kSrcVel, kDstCutoff, 28}, {kSrcRandom, kDstPan, 18} });
        voiced("Zap", {
            {kLevel, 3}, {kOsc1Shape, 30}, {kOsc1Level, 100}, {kFilter, acid}, {kCutoff, 50}, {kReso, 62}, {kDrive, 25}, {kFilterEnv, 50},
            {kAmpA, 1}, {kAmpD, 420}, {kAmpS, 0}, {kAmpR, 200}, {kFiltA, 1}, {kFiltD, 110}, {kFiltS, 0}, {kFiltR, 110} },
            { {kSrcFiltEnv, kDstPitch, 100}, {kSrcFiltEnv, kDstPitch, 100}, {kSrcFiltEnv, kDstFM, 40}, {kSrcRandom, kDstPan, 50} });
        voiced("Computer Talk", {
            {kLevel, 5}, {kOsc1Shape, 10}, {kOsc1Level, 85}, {kOsc2Shape, 0}, {kOsc2Fixed, 1}, {kOsc2Semi, 7}, {kRing, 25},
            {kCutoff, 65}, {kReso, 15}, {kFilterEnv, 0}, {kAmpA, 2}, {kAmpS, 90}, {kAmpR, 120},
            {kL1Shape, kLfoSteps}, {kL1Rate, beats(0.25f)}, {kL1Mode, sync}, {kL2Shape, kLfoSteps}, {kL2Rate, beats(0.5f)}, {kL2Mode, sync} },
            { {kSrcLfo1, kDstPitch, 100}, {kSrcLfo2, kDstRing, 60}, {kSrcLfo2, kDstPan, 60} });

        // ---- 1.4: twelve that use what 1.4 added, appended like the others.
        voiced("Supersaw", {
            {kLevel, -5.5f}, {kOsc1Level, 75}, {kOsc2Level, 65}, {kOsc2Semi, 12}, {kOsc2Fine, 6}, {kSubLevel, 25}, {kSubWave, 2},
            {kUnison, 4}, {kDetune, 62}, {kWidth, 90}, {kDrift, 15}, {kCutoff, 88}, {kOpen, 80}, {kReso, 4}, {kFilterEnv, 14},
            {kAmpA, 4}, {kAmpD, 900}, {kAmpS, 85}, {kAmpR, 420}, {kFiltD, 700}, {kFiltS, 30},
            {kReverb, 22}, {kRevSize, 55}, {kDelay, 14} },
            { {kSrcVel, kDstCutoff, 15}, {kSrcWheel, kDstCutoff, -45} });
        voiced("Tearing Sync", {
            // Osc 1 sweeps down through its harmonics against a note that stays put.
            {kLevel, 3}, {kOsc1Shape, 66.7f}, {kOsc1Level, 90}, {kSubLevel, 20}, {kSync, 14}, {kSyncEnv, 62}, {kMDecay, 750}, {kMRelease, 300},
            {kCutoff, 84}, {kOpen, 60}, {kReso, 6}, {kFilterEnv, 0}, {kVoices, 1}, {kGlide, 55}, {kLegato, 1}, {kWarmth, 35}, {kDrift, 10},
            {kAmpA, 2}, {kAmpD, 900}, {kAmpS, 85}, {kAmpR, 220}, {kDelay, 24}, {kDlyFdbk, 35},
            {kL2Shape, kLfoSine}, {kL2Rate, hertz(5.4f)}, {kL2Fade, 500}, {kL2Mode, retrig} },
            { {kSrcLfo2, kDstPitch, 12}, {kSrcAfter, kDstCutoff, 20} });
        voiced("Sync Bass", {
            {kLevel, 3}, {kOsc1Shape, 85}, {kOsc1PW, 40}, {kOsc1Level, 80}, {kSubLevel, 75}, {kSubWave, 2}, {kSync, 4}, {kSyncEnv, 45}, {kMDecay, 190},
            {kFilter, growl}, {kCutoff, 46}, {kReso, 18}, {kDrive, 20}, {kFilterEnv, 28}, {kFiltD, 220}, {kVoices, 1}, {kGlide, 40}, {kLegato, 1},
            {kAmpA, 1}, {kAmpD, 500}, {kAmpS, 65}, {kAmpR, 110}, {kWarmth, 40} },
            { {kSrcVel, kDstCutoff, 25} });
        voiced("Wide Brass", {
            {kLevel, -5}, {kOsc1Level, 80}, {kOsc2Level, 70}, {kOsc2Fine, -9}, {kUnison, 3}, {kDetune, 36}, {kWidth, 75}, {kDrift, 25}, {kWarmth, 45},
            {kFilter, ladder}, {kCutoff, 34}, {kReso, 12}, {kFilterEnv, 46}, {kKeyTrack, 30}, {kOpen, 40}, {kVelLevel, 60},
            {kAmpA, 22}, {kAmpS, 90}, {kAmpR, 260}, {kFiltA, 95}, {kFiltD, 650}, {kFiltS, 55}, {kFiltR, 240}, {kReverb, 16} },
            { {kSrcVel, kDstCutoff, 28}, {kSrcAfter, kDstCutoff, 20} });
        voiced("Drifting Pad", {
            {kLevel, -5}, {kOsc1Shape, 55}, {kOsc1Level, 70}, {kOsc2Shape, 100}, {kOsc2PW, 35}, {kOsc2Level, 45}, {kOsc2Fine, 7},
            {kUnison, 3}, {kDetune, 40}, {kWidth, 100}, {kDrift, 85}, {kFilter, ladder}, {kCutoff, 46}, {kReso, 14}, {kFilterEnv, 12},
            {kAmpA, 1300}, {kAmpS, 90}, {kAmpR, 2600}, {kFiltA, 2600}, {kFiltD, 3000}, {kFiltS, 60}, {kFiltR, 2400},
            {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.09f)}, {kReverb, 38}, {kRevSize, 75} },
            { {kSrcLfo2, kDstCutoff, 16}, {kSrcLfo2, kDstPW2, 40}, {kSrcWheel, kDstCutoff, 40} });
        voiced("Stacked Bass", {
            {kLevel, 2}, {kOsc1Level, 85}, {kOsc2Shape, 100}, {kOsc2Level, 45}, {kOsc2Fine, -8}, {kSubLevel, 70}, {kSubWave, 2},
            {kUnison, 4}, {kDetune, 34}, {kWidth, 45}, {kFilter, ladder}, {kCutoff, 25}, {kReso, 32}, {kDrive, 40}, {kFilterEnv, 52}, {kFiltD, 330}, {kFiltS, 12},
            {kAmpA, 2}, {kAmpD, 600}, {kAmpS, 60}, {kAmpR, 130}, {kVoices, 1}, {kGlide, 35}, {kLegato, 1}, {kWarmth, 50} },
            { {kSrcVel, kDstCutoff, 24}, {kSrcWheel, kDstCutoff, 45} });
        voiced("Solo Voltage", {
            // One voice, one envelope for the whole phrase: play it overlapped.
            {kLevel, 1}, {kOsc1Shape, 100}, {kOsc1PW, 24}, {kOsc1Level, 80}, {kOsc2Shape, 66.7f}, {kOsc2Level, 70}, {kOsc2Semi, -12}, {kOsc2Fine, 6}, {kFilter, ladder}, {kCutoff, 42}, {kReso, 42},
            {kDrive, 25}, {kFilterEnv, 34}, {kFiltD, 1100}, {kFiltS, 40}, {kKeyTrack, 40}, {kVoices, 1}, {kGlide, 95}, {kLegato, 1}, {kDrift, 35}, {kWarmth, 60},
            {kAmpA, 6}, {kAmpS, 90}, {kAmpR, 260}, {kBendRange, 7}, {kDelay, 20},
            {kL2Shape, kLfoSine}, {kL2Rate, hertz(5.1f)} },
            { {kSrcWheel, kDstCutoff, 25}, {kSrcLfo2, kDstPitch, 9} });
        voiced("Transistor Radio", {
            {kLevel, 3}, {kOsc1Shape, 100}, {kOsc1PW, 30}, {kOsc1Level, 80}, {kOsc2Level, 50}, {kOsc2Semi, 12}, {kNoiseLevel, 2},
            {kFiltMode, kModeBP}, {kCutoff, 48}, {kReso, 35}, {kDrive, 45}, {kFilterEnv, 10}, {kDrift, 45}, {kWarmth, 70},
            {kAmpA, 2}, {kAmpD, 900}, {kAmpS, 45}, {kAmpR, 220}, {kL2Shape, kLfoSmooth}, {kL2Rate, hertz(0.6f)} },
            { {kSrcVel, kDstCutoff, 20}, {kSrcLfo2, kDstCutoff, 12} });
        voiced("Thin Air", {
            // High-pass: only the top of a wide stack, for over a bass that is already there.
            {kLevel, 1}, {kOsc1Level, 70}, {kOsc2Level, 60}, {kOsc2Semi, 7}, {kNoiseLevel, 5}, {kUnison, 4}, {kDetune, 48}, {kWidth, 100}, {kDrift, 30},
            {kFiltMode, kModeHP}, {kCutoff, 47}, {kReso, 20}, {kFilterEnv, 18}, {kFiltA, 1800}, {kFiltD, 3000}, {kFiltS, 40}, {kFiltR, 1500},
            {kAmpA, 700}, {kAmpS, 90}, {kAmpR, 1900}, {kL2Shape, kLfoSine}, {kL2Rate, hertz(0.13f)}, {kReverb, 45}, {kRevSize, 80} },
            { {kSrcLfo2, kDstCutoff, 14}, {kSrcRandom, kDstPan, 30} });
        voiced("Notch Tide", {
            {kLevel, -5}, {kOsc1Level, 65}, {kOsc2Level, 60}, {kOsc2Semi, -12}, {kOsc2Fine, 8}, {kUnison, 2}, {kDetune, 45}, {kWidth, 85}, {kDrift, 20},
            {kFilter, ladder}, {kFiltMode, kModeNotch}, {kCutoff, 45}, {kReso, 0}, {kFilterEnv, 0}, {kAmpA, 350}, {kAmpS, 95}, {kAmpR, 1200},
            {kL1Shape, kLfoSine}, {kL1Rate, beats(8)}, {kL1Mode, sync}, {kChorus, 30} },
            { {kSrcLfo1, kDstCutoff, 45}, {kSrcWheel, kDstReso, 60} });
        voiced("Stadium Pluck", {
            {kLevel, 3}, {kOsc1Level, 80}, {kOsc2Level, 60}, {kOsc2Semi, 12}, {kUnison, 4}, {kDetune, 44}, {kWidth, 85}, {kFilter, ladder},
            {kCutoff, 34}, {kReso, 16}, {kFilterEnv, 58}, {kOpen, 60}, {kFiltD, 260}, {kFiltR, 220}, {kAmpA, 1}, {kAmpD, 480}, {kAmpS, 0}, {kAmpR, 380},
            {kDelay, 38}, {kDlyFdbk, 45}, {kReverb, 24}, {kRevSize, 60} },
            { {kSrcVel, kDstCutoff, 24}, {kSrcWheel, kDstCutoff, 40} });
        voiced("Old Poly Keys", {
            {kLevel, 0}, {kOsc1Shape, 100}, {kOsc1PW, 38}, {kOsc1Level, 70}, {kOsc2Level, 50}, {kOsc2Fine, 5}, {kSubLevel, 25}, {kDrift, 70}, {kWarmth, 55},
            {kFilter, ladder}, {kCutoff, 45}, {kReso, 10}, {kFilterEnv, 30}, {kFiltD, 500}, {kFiltS, 20}, {kKeyTrack, 45}, {kVelLevel, 90},
            {kAmpA, 2}, {kAmpD, 1400}, {kAmpS, 45}, {kAmpR, 320}, {kChorus, 45}, {kChType, Chorus::kDual}, {kL1Shape, kLfoSine}, {kL1Rate, hertz(0.4f)} },
            { {kSrcVel, kDstCutoff, 28}, {kSrcLfo1, kDstPW1, 30} });
    }

    void handleMidi(const mpc::MidiEvent& e)
    {
        if (e.isNoteOn())
        {
            hold(e.note());
            // LEGATO: one voice, still held down: move it, and leave the envelopes,
            // the LFOs and the filter as they are.
            const int now = legato_ && voiceLimit_ == 1 ? newestActive() : -1;
            if (now >= 0 && voices_[now].amp.isHeld()) { slideTo(now, e.note(), e.velocity()); return; }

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
            v.vel127 = (float)e.velocity() / 127.0f;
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
            v.mod.noteOn(mods_, true);
            v.clearMod();
            v.left = v.right = FilterPair();
            v.syncFresh = true;
            if (drift_ > 0.0f) for (Wander& w : v.wander) w.start(rng_);
            // A stack that starts in step is one loud buzz, and a drifting
            // oscillator is never found at the start of its cycle.
            if (unison_ > 1 || drift_ > 0.0f)
                for (int u = 0; u < kMaxUnison; ++u) { v.osc1[u].resetPhase(rng_.nextFloat()); v.osc2[u].resetPhase(rng_.nextFloat()); }
            v.amp.noteOn();
            v.fenv.noteOn();
        }
        else if (e.isAllNotesOff())
        {
            numHeld_ = 0;
            alloc_.allNotesOff([&](int v) {
                voices_[v].amp.noteOff(); voices_[v].fenv.noteOff(); voices_[v].mod.noteOff(); });
        }
        else if (e.isNoteOff())
        {
            unhold(e.note());
            // Legato: lifting the sounding key goes back to one still held.
            const int now = legato_ && voiceLimit_ == 1 && numHeld_ > 0 && !alloc_.sustain() ? newestActive() : -1;
            if (now >= 0 && alloc_.isHeld(now) && alloc_.slot(now).note == e.note())
            {
                slideTo(now, held_[numHeld_ - 1], alloc_.slot(now).velocity);
                return;
            }
            const int vi = alloc_.noteOff(e.note());
            if (vi >= 0) { voices_[vi].amp.noteOff(); voices_[vi].fenv.noteOff(); voices_[vi].mod.noteOff(); }
        }
        else if (e.isController() && e.controller() == 64)
        {
            alloc_.setSustain(e.controllerValue() >= 64, [&](int v) {
                voices_[v].amp.noteOff(); voices_[v].fenv.noteOff(); voices_[v].mod.noteOff(); });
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

    // The keys that are down, oldest first, for Legato.
    void unhold(int note)
    {
        int n = 0;
        for (int i = 0; i < numHeld_; ++i) if (held_[i] != note) held_[n++] = held_[i];
        numHeld_ = n;
    }
    void hold(int note)
    {
        unhold(note);
        if (numHeld_ == kMaxHeld) { for (int i = 1; i < kMaxHeld; ++i) held_[i - 1] = held_[i]; --numHeld_; }
        held_[numHeld_++] = note;
    }
    // Voice `vi` carries on at another note, gliding from wherever it had got to.
    void slideTo(int vi, int note, int velocity)
    {
        alloc_.voiceFinished(vi);
        const int to = alloc_.noteOn(note, velocity);
        if (to != vi) { voices_[to] = voices_[vi]; voices_[vi].reset(); }
        AnalogVoice& v = voices_[to];
        v.note = note;
        v.noteHz = mpc::noteToHz((float)note);
        v.startGlide(v.glideHz, glideMs_, sampleRate_);
        lastHz_ = v.noteHz;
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

    int newestActive() const
    {
        int best = -1;
        for (int i = 0; i < kMaxVoices; ++i)
            if (alloc_.isActive(i) && (best < 0 || alloc_.slot(i).order > alloc_.slot(best).order)) best = i;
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
    int   dcFlush_ = 0, silentFor_ = 0;
    mpc::ModFx mods_;           // LFOs, mod envelope, matrix, chorus, delay, reverb
    int   tickLeft_ = 0;
    float wheel_ = 0.0f;        // CC1
    float after_ = 0.0f;        // channel or poly pressure, taken channel-wide
    uint32_t rndState_ = 0x9E3779B9u;   // the per-note Random source
    // ---- 1.4 ----
    static constexpr int kMaxHeld = 16;
    int   held_[kMaxHeld] = {}, numHeld_ = 0;
    mpc::dsp::Xorshift32 rng_{0x51F15EEDu};     // Drift and unison start phases, apart from Random
    float drift_ = 0.0f, warm_ = 0.0f;
    int   unison_ = 1, bendRange_ = -1;
    bool  legato_ = false;
};

MPC_PLUGIN_ENTRY(AnalogSynth)
