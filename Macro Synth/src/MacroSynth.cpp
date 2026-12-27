// Macro Synth (called Macro Synth before 1.1) — a 24-engine macro oscillator for the MPC, and grovr's `macro` track.
//
// The DSP is Émilie Gillet's Plaits (MIT), vendored under src/plaits and
// src/stmlib and compiled as 39 separate translation units by the generated
// src/vendor_*.cpp shims. Nothing upstream is edited; see grovr's
// DESIGN-mpc-reef.md §2 for why the shims exist — Plaits does not unity-build,
// measurably, and the shim is the only file we own in which to put the one
// portability patch it needs.
//
// SIGNAL FLOW
//
//   MIDI note ──> voice allocator (own note first, then idle, then oldest)
//                   │
//                   ├─ Patch{note+glide, harmonics, timbre, morph, decay,
//                   │        lpg_colour, engine}
//                   └─ Modulations{trigger, level}
//                        │
//                   plaits::Voice::Render ──> Frame{out, aux}   (24 frames max)
//                        │
//                   sum of voices ──> pan ──> level ──> stereo out
//
// Plaits is ONE voice per module. Polyphony here is a pool of them inside one
// plugin instance, because a host gives a track one instance — grovr's
// pre-plugin arrangement used seven AudioWorklet nodes instead, which is the
// thing this replaces.
//
// NOT HERE YET, deliberately: the framework's LFOs, envelope and mod matrix
// (grovr still does those in JS), and `aux` — Plaits' second output — which is
// rendered and discarded exactly as grovr's current wrapper does, so the port
// can be A/B'd by ear before anything changes the sound.

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/lfo.h"
#include "dsp/adsr.h"

// ⚠️ TEST is Plaits'/stmlib's portability switch and must be defined in EVERY
// TU that sees stmlib — it picks portable Sqrt/Clip16 over Cortex-M assembly,
// and those are inline, so an inconsistent TEST is an ODR violation rather
// than a compile error. The generated shims define it too. It goes AFTER the
// framework includes so its reach stops at the Plaits headers; the framework
// does not use the name, but a macro this generic should not be let loose.
#ifndef TEST
#define TEST 1
#endif

#include "plaits/dsp/voice.h"
#include "stmlib/utils/buffer_allocator.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace macrosynth {

// ---------------------------------------------------------------------------
// Identity, and the one invariant that is already load-bearing
// ---------------------------------------------------------------------------

// ⚠️ THIS ORDER IS PLAITS' OWN ENGINE REGISTRATION ORDER (voice.cc:40-64) AND
// IT IS ALREADY BAKED INTO SAVED USER DATA. grovr's MACRO_MODELS is positional,
// its FACTORY_MACRO patches store the index beside the name it means, and every
// patch anybody has saved carries one. Renumbering is indistinguishable from
// corruption and arrives as a silently wrong sound rather than an error.
// Append only, and only at the end.
static const char* kEngineNames[] = {
    "VA + VCF",    // 0  virtual analog with its own filter
    "Phase Dist",  // 1  phase distortion
    "6-op FM A",   // 2  six-operator FM, bank A
    "6-op FM B",   // 3  bank B
    "6-op FM C",   // 4  bank C
    "Terrain",     // 5  wave terrain
    "Str Machine", // 6  string machine
    "Chiptune",    // 7  ⚠️ kChiptuneEngine — see the note in process()
    "Virt Analog", // 8  the classic saw/square
    "Wavefold",    // 9  west-coast wavefolder
    "2-op FM",     // 10 two-operator FM
    "Granular",    // 11
    "Additive",    // 12
    "Wavetable",   // 13
    "Chords",      // 14
    "Speech",      // 15
    "Swarm",       // 16
    "Noise",       // 17
    "Particle",    // 18
    "String",      // 19 physical modelling
    "Modal",       // 20
    "Bass Drum",   // 21
    "Snare",       // 22
    "Hi-Hat",      // 23
};
static const int kNumEngines = (int)(sizeof(kEngineNames) / sizeof(kEngineNames[0]));

// Plaits renders at most 24 frames per call (plaits/dsp/dsp.h). A host hands us
// up to 512, so every render is chunked.
static const int kChunk = (int)plaits::kMaxBlockSize;

// The voice pool's ceiling. 10.7 KB per plaits::Voice plus a 32 KB arena each,
// measured — 342 KB for eight. Memory is not the limit here; CPU is, and that
// is why `voices` is a parameter rather than a constant (DESIGN-mpc-reef.md §5).
static const int kMaxVoices = 8;
static const size_t kArenaBytes = 32768;

enum ParamIndex {
    kLevel = 0, kEngine, kHarmonics, kTimbre, kMorph, kDecay,
    kColour, kVoices, kGlide, kPan, kHold,
    // ---- R3b: modulation. APPENDED, and that is not a style choice ------
    // A parameter's index is its identity: it is what a saved patch, a
    // program and grovr's own sparse `mpc` map all store. Inserting one in the
    // middle would silently redefine every sound anybody has saved.
    kL1Shape, kL1Rate, kL1Div, kL1Mode,
    kL2Shape, kL2Rate, kL2Div, kL2Mode,
    kMAttack, kMDecay, kMSustain, kMRelease,
    kSrc1, kDst1, kAmt1,
    kSrc2, kDst2, kAmt2,
    kSrc3, kDst3, kAmt3,
    kSrc4, kDst4, kAmt4,
    kNumParams
};
static const int kModSlots = 4;
static const int kSlotStride = kSrc2 - kSrc1;   // src, dst, amt

// The matrix's sources. `Off` is index 0 so an unused slot says so, and so
// that EVERY ONE OF THESE PARAMETERS IS INERT AT ITS DEFAULT -- a patch saved
// before R3b has no value for any of them, takes the defaults, and must sound
// exactly as it did. That is the whole reason the defaults are not Wavetable Synth's
// (which ships slot 1 as LFO1 -> Pitch at 15%).
enum ModSource {
    kSrcOff = 0, kSrcLfo1, kSrcLfo2, kSrcEnv, kSrcVel, kSrcKey, kSrcRandom,
    kSrcWheel, kSrcAfter, kNumSources
};
// Destinations are this plugin's own parameters, which is exactly why there is
// no shared mod matrix in the framework to adopt (DESIGN-mpc-reef.md, R3).
// `delay` and `verb` from grovr's JS matrix are deliberately absent: they are
// mixer sends outside the plugin, and the mixer is grovr's.
enum ModDest {
    kDstOff = 0, kDstHarm, kDstTimbre, kDstMorph, kDstPitch, kDstLevel,
    kDstEngine, kDstDecay, kDstColour, kDstPan, kNumDests
};
// Free: one shared LFO, absolute time. Retrig: one per voice, from the note.
// Sync: shared, locked to the song position. Sync Rtg: per voice, at the
// division. Wavetable Synth's four, verbatim rather than a fifth idea -- and the two
// synced ones only mean anything because R3a made the song clock reach here.
enum LfoMode { kLfoFree = 0, kLfoRetrig, kLfoSync, kLfoSyncRetrig };

// Beats per cycle for the sync divisions, slowest first so the knob reads
// left-to-right as "longer".
static const float kDivBeats[] = { 16.0f, 8.0f, 4.0f, 3.0f, 2.0f, 1.5f, 1.0f,
                                   0.75f, 0.5f, 0.375f, 0.25f, 0.125f };
static const int kNumDivs = (int)(sizeof(kDivBeats) / sizeof(kDivBeats[0]));

// Plaits is a 47872.34 Hz design — the Eurorack module's real frame clock, and
// a deliberate choice of Gillet's (dsp.h: "only 4.6 cts of error, but we
// care!"). Phase increments are computed against that constant, so playing its
// samples out at any other rate transposes everything: +4.6 cents at 48 kHz,
// which is inaudible, but 142 cents at 44.1 kHz, which is not. So the note is
// compensated to the host's real rate. Macro Synth is therefore in tune where the
// hardware module is 4.6 cents sharp, which is the right way round for a plugin.
static float rateCompensation(double sampleRate)
{
    if (sampleRate <= 0.0) return 0.0f;
    return 12.0f * std::log2((float)(plaits::kCorrectedSampleRate / sampleRate));
}

// ---------------------------------------------------------------------------
// One voice
// ---------------------------------------------------------------------------

struct Slot
{
    plaits::Voice voice;
    plaits::Patch patch;
    plaits::Modulations mods;
    char arena[kArenaBytes];

    int   note = -1;         // the MIDI note being held, -1 when none
    bool  held = false;      // note-on seen, note-off not yet
    float baseNote = 48.0f;  // where glide is heading
    float curNote = 48.0f;   // where glide is now
    // >0 counts frames down to a percussive close; -1 waits for note-off.
    int   gateFrames = 0;
    // ⚠️ Plaits detects a rising EDGE, so a note arriving while the gate is
    // still high is not a new note at all. One chunk low first, then high —
    // half a millisecond, and the difference between a legato line retriggering
    // and not. Ported from grovr's macro wrapper, which learned it the hard way.
    bool  retrigLow = false;
    // ...and the OTHER half of that rule, which R4 found missing. Taking the
    // trigger low is not enough: Plaits only sees it if the voice RENDERS a
    // chunk while it is low, and `idle()` skips a released voice the instant
    // the gate and the level are gone. So a held note's release zeroed the
    // trigger, the voice was skipped from that block onwards, and Plaits' own
    // view of the trigger stayed HIGH for ever -- no falling edge, so the next
    // note-on raised a trigger the engine already believed was high, and every
    // trigger-driven engine was silent from the second note on. Measured: 8 of
    // 24 engines, with Hold on, which is the default.
    //
    // `lowPending` means "the trigger was taken down without being rendered
    // down", and the ONLY thing that reads it is noteOn, which then goes the
    // retrigLow way round rather than trusting the level. One mechanism, not
    // two: keeping the voice alive for one chunk instead would work equally
    // well and the two together made each other untestable -- every mutation
    // of either limb survived, because the other limb covered it.
    // See DESIGN-mpc-reef.md, R4.
    bool  lowPending = false;
    uint32_t age = 0;        // voice stealing: lowest age is oldest

    // Per-voice modulators. The two retriggering LFO modes need one LFO per
    // voice or every voice shares a phase, which is the thing "Retrig" exists
    // to avoid. The shared modes read the plugin's own pair instead, so these
    // sit idle rather than being wrong.
    //
    // `rnd` is drawn ONCE PER NOTE, which is what makes Random a per-note
    // source and not noise: grovr's JS drew it in macroMsg for the same reason.
    // Per-cycle randomness is an LFO shape (S&H), where it has a clock.
    mpc::dsp::LFO lfo[2];
    mpc::dsp::ADSR env;
    float rnd = 0.0f;
    float vel = 0.0f;        // the note's own velocity, held for the source
    // ⚠️ THE ENGINE IS LATCHED, NOT MODULATED (see "Engine as a destination"
    // in the design doc). `engOff` is how many engines this note's modulation
    // moved it, decided on the note's FIRST chunk and then held: Plaits does
    // not reset the LPG or filter state when `patch.engine` changes, so a
    // modulator that keeps rewriting it jumps timbre repeatedly mid-note. One
    // note, one instrument -- which is also what grovr's JS did
    // (v3w_macro.js:141 freezes the offset into `_offs` at note time and never
    // re-reads the LFO), so a patch that moved here still behaves.
    float engOff = 0.0f;
    bool  engLatch = false;  // set by noteOn, consumed by the first chunk

    void init()
    {
        stmlib::BufferAllocator allocator(arena, sizeof(arena));
        voice.Init(&allocator);
        std::memset(&patch, 0, sizeof(patch));
        std::memset(&mods, 0, sizeof(mods));
        patch.note = 48.0f;
        patch.harmonics = 0.5f;
        patch.timbre = 0.5f;
        patch.morph = 0.5f;
        patch.engine = 8;
        patch.decay = 0.5f;
        patch.lpg_colour = 0.2f;
        // ⚠️ The trigger is ALWAYS patched, because that is what fires the LPG
        // for every engine that has one. It is also why chiptune needs its
        // special case: with a patched trigger it reports already_enveloped,
        // the LPG is bypassed, and the field that case reuses becomes its only
        // envelope.
        rnd = 0.0f;
        vel = 0.0f;
        engOff = 0.0f;
        engLatch = false;
        env.reset();
        for (int i = 0; i < 2; ++i) lfo[i].reset();
        mods.trigger_patched = true;
        mods.frequency_patched = false;
        mods.timbre_patched = false;
        mods.morph_patched = false;
        mods.level_patched = false;
        silence();
    }

    void silence()
    {
        // one chunk of silence is owed to Plaits if the trigger was up, or a
        // panic leaves the engine believing the gate never fell -- which made
        // CC 123 followed by a note just as silent as the release path did.
        //
        // ⚠️ IT ACCUMULATES, it does not assign. A plain `= mods.trigger > 0`
        // CLEARED a debt the release had already recorded, so "held note,
        // note-off, then panic, then play" was silent while "held note, then
        // panic, then play" was fine. Found in the browser after the headless
        // panic test passed, because that test panicked mid-note and this is
        // the path a sequencer actually takes: the step ends, and only then
        // does the transport stop.
        lowPending = lowPending || mods.trigger > 0.0f;
        mods.trigger = 0.0f;
        mods.level = 0.0f;
        gateFrames = 0;
        retrigLow = false;
        note = -1;
        held = false;
        env.reset();     // a panic leaves no contour mid-flight either
    }

    // Nothing held, nothing counting down, no level and no gate: the LPG has
    // nothing left to ring, so the voice can be skipped entirely.
    bool idle() const
    {
        return note < 0 && !held && gateFrames == 0
            && mods.level <= 0.0f && mods.trigger <= 0.0f;
    }
};

class MacroSynth : public mpc::Plugin
{
public:
    MacroSynth() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;

        std::vector<std::string> engines;
        for (const char* e : kEngineNames) engines.push_back(e);

        // ⚠️ Parameter 0 is nudged by the host on every load, so it must be
        // harmless. Output level, no side effects. (SDK hard rule.)
        addParam(floatParam ("level",  "Level", -40.0f, 6.0f, -3.0f, "dB", 1));
        // The instrument. 24 choices, Plaits' numbering — see kEngineNames.
        addParam(choiceParam("engine", "Engine", engines, 8));
        // The three macro knobs. They mean something different in every engine,
        // which is the whole point of the instrument.
        addParam(floatParam ("harm",   "Harmonics", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam ("timbre", "Timbre",    0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam ("morph",  "Morph",     0.0f, 100.0f, 50.0f, "%", 0));
        // How long the internal low-pass gate rings after the trigger.
        addParam(floatParam ("decay",  "Decay",     0.0f, 100.0f, 50.0f, "%", 0));
        // How much of that decay is filter rather than amplitude. Plaits
        // exposes it and grovr never reached it, so this is new ground rather
        // than a port.
        addParam(floatParam ("colour", "LPG Colour", 0.0f, 100.0f, 20.0f, "%", 0));
        // Polyphony inside the instance. grovr can afford the top of this range
        // and MPC hardware cannot, which is exactly why it is a parameter.
        //
        // The default is the CEILING, which 6 only looked like. grovr's old
        // arrangement gave a macro track THREE separate pools -- one mono lane
        // voice, six for live fingers, six for a chord step -- so `MACRO_POLY =
        // 6` was a per-pool cap and the track's real worst case was thirteen
        // nodes. One shared pool has to cover their sum, and six fingers held
        // under a six-note chord step already exceeds any number we can offer.
        // What makes the top of the range the right default rather than a
        // greedy one: an idle slot is a `continue` in the render loop, and all
        // kMaxVoices arenas are inline members committed at construction
        // whatever this says -- so lowering it saves neither CPU nor memory in
        // grovr. It exists for the MPC build, which is CPU-bound per instance.
        addParam(intParam   ("voices", "Voices", 1, kMaxVoices, kMaxVoices));
        addParam(floatParam ("glide",  "Glide", 0.0f, 1000.0f, 0.0f, "ms", 0, 0.5f));
        addParam(floatParam ("pan",    "Pan", -100.0f, 100.0f, 0.0f, "%", 0));
        // Pluck: the note closes itself on a gate that rides DECAY, which is
        // what every Plaits percussion engine wants. Hold: the LPG follows
        // level and the note lasts until note-off. Appended after the design's
        // §4 table was written, because without it either drums sustain or pads
        // pluck — there is no one right answer across 24 engines.
        addParam(boolParam  ("hold",   "Hold", true));

        // ---- R3b: modulation -------------------------------------------
        // Rate is in Hz and used by the free modes; Div is the sync division
        // and used by the synced ones. Two parameters rather than one knob
        // reinterpreted, so switching mode cannot change the speed by accident
        // -- and so a patch can hold a sensible value for both.
        const std::vector<std::string> shapes = mpc::dsp::LFO::shapeNames();
        const std::vector<std::string> divs = {
            "4 bars", "2 bars", "1 bar", "1/2.", "1/2", "1/4.",
            "1/4", "1/8.", "1/8", "1/16.", "1/16", "1/32" };
        const std::vector<std::string> modes = { "Free", "Retrig", "Sync", "Sync Rtg" };
        const std::vector<std::string> srcs = {
            "Off", "LFO 1", "LFO 2", "Env", "Velocity", "Key", "Random",
            "Mod Wheel", "Aftertouch" };
        const std::vector<std::string> dests = {
            "Off", "Harmonics", "Timbre", "Morph", "Pitch", "Level",
            "Engine", "Decay", "LPG Colour", "Pan" };

        addParam(choiceParam("l1shape", "LFO1 Shape", shapes, 0));
        addParam(logParam   ("l1rate",  "LFO1 Rate", 0.02f, 30.0f, 2.0f, "Hz", 2));
        addParam(choiceParam("l1div",   "LFO1 Div", divs, 6));      // 1/4
        addParam(choiceParam("l1mode",  "LFO1 Mode", modes, kLfoFree));
        addParam(choiceParam("l2shape", "LFO2 Shape", shapes, 1));
        addParam(logParam   ("l2rate",  "LFO2 Rate", 0.02f, 30.0f, 0.3f, "Hz", 2));
        addParam(choiceParam("l2div",   "LFO2 Div", divs, 2));      // 1 bar
        addParam(choiceParam("l2mode",  "LFO2 Mode", modes, kLfoFree));

        // The MOD envelope, which is not the amplitude envelope: Plaits' own
        // low-pass gate shapes level from DECAY, and this is a separate
        // contour for the matrix to route. It CAN reach Level, and that is a
        // deliberate choice rather than an oversight -- excluding one
        // destination from one source is a rule nobody can see, and a mod
        // envelope into Level is how a plucked engine gets a swell.
        addParam(logParam   ("mattack",  "M Attack", 1.0f, 10000.0f, 5.0f, "", 0));
        addParam(logParam   ("mdecay",   "M Decay", 1.0f, 10000.0f, 300.0f, "", 0));
        addParam(floatParam ("msustain", "M Sustain", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam   ("mrelease", "M Release", 1.0f, 10000.0f, 200.0f, "", 0));

        // Four slots, and EVERY ONE INERT BY DEFAULT (Src = Off, Amt = 0).
        // Macro Synth has shipped without modulation, so a patch from before this
        // has to sound identical -- an absent parameter takes its default.
        static const char* const ids[kModSlots][3] = {
            {"src1", "dst1", "amt1"}, {"src2", "dst2", "amt2"},
            {"src3", "dst3", "amt3"}, {"src4", "dst4", "amt4"} };
        static const char* const names[kModSlots][3] = {
            {"Src 1", "Dst 1", "Amt 1"}, {"Src 2", "Dst 2", "Amt 2"},
            {"Src 3", "Dst 3", "Amt 3"}, {"Src 4", "Dst 4", "Amt 4"} };
        for (int i = 0; i < kModSlots; ++i)
        {
            addParam(choiceParam(ids[i][0], names[i][0], srcs, kSrcOff));
            addParam(choiceParam(ids[i][1], names[i][1], dests, kDstOff));
            addParam(floatParam (ids[i][2], names[i][2], -100.0f, 100.0f, 0.0f, "%", 0));
        }

        addPrograms();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sampleRate_ = (float)(sampleRate > 0.0 ? sampleRate : 48000.0);
        noteOffset_ = rateCompensation(sampleRate_);
        for (int i = 0; i < kMaxVoices; ++i) slots_[i].init();
        clock_ = 0;
        wheel_ = 0.0f;
        after_ = 0.0f;
        // ⚠️ THE MODULATORS' SAMPLE RATE IS THE CHUNK RATE, not the audio rate.
        // Plaits renders in 24-frame chunks (kChunk) and modulation is applied
        // once per chunk, so `process()` on an LFO or envelope is called once
        // per chunk too. Told the audio rate they would run 24x too slow -- an
        // LFO set to 1 Hz would take 24 seconds. Told the chunk rate, every
        // Hz and millisecond on the panel means what it says. 2 kHz of control
        // resolution at 48 kHz, which is far more than modulation needs.
        const double ctrl = (double)sampleRate_ / (double)kChunk;
        for (int i = 0; i < 2; ++i) shared_[i].setSampleRate(ctrl);
        for (int v = 0; v < kMaxVoices; ++v)
        {
            slots_[v].env.setSampleRate(ctrl);
            for (int i = 0; i < 2; ++i) slots_[v].lfo[i].setSampleRate(ctrl);
        }
    }

    void reset() override
    {
        for (int i = 0; i < kMaxVoices; ++i) slots_[i].silence();
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int nv = std::min(std::max(getInt(kVoices), 1), kMaxVoices);
        const int engine = std::min(std::max(getInt(kEngine), 0), kNumEngines - 1);
        const float harm = pct(kHarmonics);
        const float timbre = pct(kTimbre);
        const float morph = pct(kMorph);
        const float decay = pct(kDecay);
        const float colour = pct(kColour);
        const bool hold = getBool(kHold);
        const float gain = mpc::dsp::dbToGain(get(kLevel));

        // equal-power pan, so centre is not 3 dB down on hard left
        const float pan = get(kPan) * 0.01f;
        const float panL = std::cos((pan + 1.0f) * 0.25f * 3.14159265f);
        const float panR = std::sin((pan + 1.0f) * 0.25f * 3.14159265f);

        // One pole per chunk. Glide is a pitch ramp, not an audio signal, so
        // chunk resolution (0.5 ms) is far finer than it needs to be.
        const float glideMs = get(kGlide);
        const float glide = glideMs <= 0.5f ? 0.0f
            : std::exp(-(float)kChunk / (0.001f * glideMs * sampleRate_));

        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];

        // ---- R3b: the matrix, read once per block ----------------------
        // Four slots of (source, destination, amount). Reading them here
        // rather than per chunk keeps the voice loop to arithmetic, and a
        // knob move lands on the next block either way.
        int   mSrc[kModSlots], mDst[kModSlots];
        float mAmt[kModSlots];
        bool  anyMod = false;
        for (int i = 0; i < kModSlots; ++i)
        {
            mSrc[i] = std::min(std::max(getInt(kSrc1 + i * kSlotStride), 0), kNumSources - 1);
            mDst[i] = std::min(std::max(getInt(kDst1 + i * kSlotStride), 0), kNumDests - 1);
            mAmt[i] = get(kAmt1 + i * kSlotStride) * 0.01f;
            if (mSrc[i] != kSrcOff && mDst[i] != kDstOff && mAmt[i] != 0.0f) anyMod = true;
        }

        // The two LFOs, however they are clocked. A mode is "shared" or
        // "per voice"; the rate comes from Hz or from a division.
        const int lMode[2] = { std::min(std::max(getInt(kL1Mode), 0), 3),
                               std::min(std::max(getInt(kL2Mode), 0), 3) };
        const bool lSynced[2] = { lMode[0] == kLfoSync || lMode[0] == kLfoSyncRetrig,
                                  lMode[1] == kLfoSync || lMode[1] == kLfoSyncRetrig };
        const bool lPerVoice[2] = { lMode[0] == kLfoRetrig || lMode[0] == kLfoSyncRetrig,
                                    lMode[1] == kLfoRetrig || lMode[1] == kLfoSyncRetrig };
        const int lShape[2] = { getInt(kL1Shape), getInt(kL2Shape) };
        const float lHz[2] = { get(kL1Rate), get(kL2Rate) };
        const float lBeats[2] = {
            kDivBeats[std::min(std::max(getInt(kL1Div), 0), kNumDivs - 1)],
            kDivBeats[std::min(std::max(getInt(kL2Div), 0), kNumDivs - 1)] };
        const double bpm = ctx.transport.valid && ctx.transport.tempoValid
                         && ctx.transport.bpm > 1.0 ? ctx.transport.bpm : 120.0;
        const bool locked = ctx.transport.valid && ctx.transport.playing && ctx.transport.ppqValid;

        auto setupLfo = [&](mpc::dsp::LFO& l, int i) {
            l.setShape(lShape[i]);
            if (lSynced[i]) l.setTempoSync(bpm, lBeats[i]);
            else            l.setFrequency(lHz[i]);
        };
        // ⚠️ BOTH SETS. The per-voice LFOs are separate objects, so an LFO
        // configured only here runs at the class's own default shape and
        // frequency for every voice -- which is how `Retrig` and `Sync Rtg`
        // first shipped: four knobs with no effect in two of the four modes,
        // no crash, no warning, and a mutation test that could not see the
        // difference because there was none to see.
        for (int v = 0; v < nv; ++v)
            for (int i = 0; i < 2; ++i)
                if (lPerVoice[i]) setupLfo(slots_[v].lfo[i], i);
        for (int i = 0; i < 2; ++i)
        {
            setupLfo(shared_[i], i);
            // ⚠️ ONLY the shared synced mode re-locks to the song. `Sync Rtg`
            // is synced in RATE and started by its note, so dragging its phase
            // back to the song position every block is exactly what the
            // retrigger was asked not to do.
            if (lSynced[i] && lMode[i] == kLfoSync && locked)
                shared_[i].syncToPpq(ctx.transport.ppqPos);
        }
        // The mod envelope's four times, in ms, pushed to EVERY slot's
        // envelope each block -- a per-voice envelope means nv places to set,
        // and a slot that is idle now will be sounding by the time anyone
        // notices it was missed. Computing these and forgetting the loop is
        // how the four parameters shipped inert the first time: nothing
        // crashes, the envelope just runs at the ADSR's own defaults for ever,
        // and the only symptom is four knobs that do nothing.
        const float mA = get(kMAttack), mD = get(kMDecay);
        const float mS = get(kMSustain) * 0.01f, mR = get(kMRelease);
        for (int v = 0; v < nv; ++v) slots_[v].env.set(mA, mD, mS, mR);

        // Scales: WHAT 100% MEANS for each destination, and these are grovr's
        // JS numbers rather than new ones (v3w_macro.js's macroMsg), so a
        // patch that moved from a macro track to a Macro Synth track feels the same.
        // Decay, Colour and Pan are new -- they had no JS equivalent because
        // the matrix was outside the plugin and could not reach them.
        auto applyDest = [](int dst, float v, float& harm, float& timbre, float& morph,
                            float& pitch, float& lvl, float& eng, float& dec,
                            float& col, float& pan) {
            switch (dst)
            {
                case kDstHarm:   harm   += v * 0.5f;  break;
                case kDstTimbre: timbre += v * 0.5f;  break;
                case kDstMorph:  morph  += v * 0.5f;  break;
                case kDstPitch:  pitch  += v * 12.0f; break;   // semitones
                case kDstLevel:  lvl    += v * 0.4f;  break;
                case kDstEngine: eng    += v * 12.0f; break;   // engines
                case kDstDecay:  dec    += v * 0.5f;  break;
                case kDstColour: col    += v * 0.5f;  break;
                case kDstPan:    pan    += v;         break;
                default: break;
            }
        };

        int frame = 0;
        int ev = 0;
        while (frame < ctx.numFrames)
        {
            // MIDI arrives sorted by sampleOffset: apply everything due at or
            // before this chunk's first frame, then render the chunk.
            while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset <= frame)
                handleMidi(ctx.midi[ev++], hold, decay);

            const int n = std::min(kChunk, ctx.numFrames - frame);
            std::memset(mixL_, 0, sizeof(float) * (size_t)n);
            std::memset(mixR_, 0, sizeof(float) * (size_t)n);

            // ONCE PER CHUNK, before any voice reads them -- not once per
            // voice, or the shared LFOs would run at eight times the rate on
            // an eight-voice chord and "shared" would mean nothing.
            float sharedVal[2] = { 0.0f, 0.0f };
            for (int i = 0; i < 2; ++i) sharedVal[i] = shared_[i].process();

            for (int v = 0; v < nv; ++v)
            {
                Slot& s = slots_[v];
                if (s.idle()) continue;

                s.curNote = glide > 0.0f ? s.baseNote + (s.curNote - s.baseNote) * glide
                                         : s.baseNote;

                // ---- R3b: this voice's modulation ------------------
                // Start from the knobs; every slot adds to a local copy, so
                // the parameters themselves are never written. The panel keeps
                // showing what was set, which is the only way a knob and a
                // modulated value can coexist.
                float vHarm = harm, vTimbre = timbre, vMorph = morph;
                float vPitch = 0.0f, vLevel = 1.0f, vDecay = decay;
                float vColour = colour, vPan = 0.0f;
                // a DELTA in engines, not an engine: it is latched below, so
                // it must be separable from the knob's own value
                float vEngine = 0.0f;

                // Per-voice modulators advance for a SOUNDING voice only --
                // the `idle()` continue above means an idle voice's envelope
                // does not creep forward while silent.
                const float envVal = s.env.process();
                float voiceLfo[2];
                for (int i = 0; i < 2; ++i)
                    voiceLfo[i] = lPerVoice[i] ? s.lfo[i].process() : sharedVal[i];

                if (anyMod)
                {
                    for (int m = 0; m < kModSlots; ++m)
                    {
                        if (mSrc[m] == kSrcOff || mDst[m] == kDstOff || mAmt[m] == 0.0f) continue;
                        float sv = 0.0f;
                        switch (mSrc[m])
                        {
                            case kSrcLfo1:   sv = voiceLfo[0]; break;
                            case kSrcLfo2:   sv = voiceLfo[1]; break;
                            case kSrcEnv:    sv = envVal; break;
                            case kSrcVel:    sv = s.vel; break;
                            // the same law grovr's JS used, so middle C is
                            // neutral and two octaves is full scale
                            case kSrcKey:    sv = ((float)s.note - 60.0f) / 24.0f; break;
                            case kSrcRandom: sv = s.rnd; break;
                            case kSrcWheel:  sv = wheel_; break;
                            case kSrcAfter:  sv = after_; break;
                            default: break;
                        }
                        applyDest(mDst[m], mAmt[m] * sv, vHarm, vTimbre, vMorph,
                                  vPitch, vLevel, vEngine, vDecay, vColour, vPan);
                    }
                }

                // One note, one engine. The first chunk of a note decides;
                // every later chunk reuses it, so an LFO on Engine gives a
                // different instrument per NOTE rather than a stutter.
                if (s.engLatch) { s.engOff = vEngine; s.engLatch = false; }
                const int vEng = std::min(std::max(
                    (int)std::lround((float)engine + s.engOff), 0), kNumEngines - 1);
                s.patch.note = s.curNote + noteOffset_ + vPitch;
                s.patch.engine = vEng;
                s.patch.harmonics = clamp01(vHarm);
                s.patch.timbre = clamp01(vTimbre);
                s.patch.morph = clamp01(vMorph);
                s.patch.decay = clamp01(vDecay);
                s.patch.lpg_colour = clamp01(vColour);
                // ⚠️ CHIPTUNE. Plaits takes that engine's envelope SHAPE from
                // timbre_modulation_amount, but only when the trigger is
                // patched and TIMBRE is not (voice.cc:182, which also zeroes
                // the internal timbre envelope so the field is free to reuse).
                // Macro Synth always patches the trigger, so chiptune always reports
                // already_enveloped and this is its ONLY envelope. Left at zero
                // its per-sample decay works out to exactly 1.0 and the note
                // never ends — which is what a held chiptune note did. Higher
                // shape decays faster and DECAY runs the other way, so it
                // inverts. Zero on every other engine, where the field means
                // what it normally means.
                s.patch.timbre_modulation_amount =
                    vEng == kChiptuneEngine ? 1.0f - clamp01(vDecay) * 0.9f : 0.0f;
                s.patch.frequency_modulation_amount = 0.0f;
                s.patch.morph_modulation_amount = 0.0f;

                s.voice.Render(s.patch, s.mods, frames_, (size_t)n);
                // Level and Pan are PER VOICE now, so a key-tracked pan or an
                // envelope into level means what it says on a chord. The
                // block's own pan law still applies after this, as the
                // instrument's position; this is the offset from it.
                const float vg = vLevel < 0.0f ? 0.0f : (vLevel > 2.0f ? 2.0f : vLevel);
                // ⚠️ CENTRE IS EXACTLY 1.0, BY BRANCH AND NOT BY ARITHMETIC. The
                // tidy version of this had no special case -- equal-power at
                // vPan 0 is 0.707 each and x1.414 is unity -- but cos(pi/4) *
                // 1.41421356f is 0.99999994, not 1. Measured against the
                // pre-R3b build that moved every sample of every engine by up
                // to 2.4e-7 (about -132 dB): inaudible, and still a change to
                // the output of every patch that exists, for a feature none of
                // them use. The branch is also the common case, so it is
                // cheaper as well as honest.
                float vl = 1.0f, vr = 1.0f;
                if (vPan != 0.0f)
                {
                    const float vp = vPan < -1.0f ? -1.0f : (vPan > 1.0f ? 1.0f : vPan);
                    vl = std::cos((vp + 1.0f) * 0.25f * 3.14159265f) * 1.41421356f;
                    vr = std::sin((vp + 1.0f) * 0.25f * 3.14159265f) * 1.41421356f;
                }
                for (int i = 0; i < n; ++i)
                {
                    const float x = (float)frames_[i].out * (1.0f / 32768.0f) * vg;
                    mixL_[i] += x * vl;
                    mixR_[i] += x * vr;
                }

                advanceGate(s, n);
            }

            for (int i = 0; i < n; ++i)
            {
                outL[frame + i] = mixL_[i] * gain * panL;
                outR[frame + i] = mixR_[i] * gain * panR;
            }
            frame += n;
        }

        // events past the last frame still land, rather than being dropped
        while (ev < ctx.numMidiEvents) handleMidi(ctx.midi[ev++], hold, decay);
    }

    bool formatValue(int index, float plainValue, std::string& out) override
    {
        if (index == kGlide && plainValue <= 0.5f) { out = "Off"; return true; }
        return false;
    }

private:
    static const int kChiptuneEngine = 7;

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Macro Synth";
        i.vendor = "Groundswell";
        i.uniqueId = MPC_FOURCC('G', 'm', 'Z', 'D');
        i.version = 1100;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        return i;
    }

    float pct(int i) const { return get(i) * 0.01f; }
    static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // The gate is HELD, not pulsed. One family of engines reads TRIGGER_HIGH —
    // the six-op FM banks (2, 3, 4), where it is the DX7 key gate — and those
    // are registered already_enveloped, so Plaits' LPG is bypassed and that
    // gate is the only thing shaping them. Pulsed for a single chunk they open
    // for half a millisecond and are silent, which is exactly what they were
    // before grovr's wrapper learned this.
    //
    // A pluck has nobody to close it, so the gate rides DECAY — the same knob
    // that says how long the LPG rings, so one control keeps meaning one thing
    // across every engine.
    static int gateFor(bool hold, float decay, float sampleRate)
    {
        return hold ? -1 : (int)((0.02f + decay * 0.4f) * sampleRate);
    }

    void handleMidi(const mpc::MidiEvent& e, bool hold, float decay)
    {
        const uint8_t status = (uint8_t)(e.data[0] & 0xF0);
        const int d1 = e.data[1] & 0x7F;
        const int d2 = e.data[2] & 0x7F;

        if (status == 0x90 && d2 > 0) noteOn(d1, d2 / 127.0f, hold, decay);
        else if (status == 0x80 || (status == 0x90 && d2 == 0)) noteOff(d1);
        else if (status == 0xB0 && d1 == 1) wheel_ = d2 / 127.0f;
        else if (status == 0xD0) after_ = d1 / 127.0f;   // channel pressure: ONE data byte
        else if (status == 0xA0) after_ = d2 / 127.0f;   // poly pressure, taken channel-wide
        else if (status == 0xB0 && (d1 == 120 || d1 == 123)) reset();
    }

    void noteOn(int note, float level, bool hold, float decay)
    {
        const int nv = std::min(std::max(getInt(kVoices), 1), kMaxVoices);
        Slot* s = nullptr;

        // the same note again takes its own voice back, so a retrigger is a
        // retrigger rather than a second voice fighting the first
        for (int i = 0; i < nv; ++i) if (slots_[i].note == note) { s = &slots_[i]; break; }
        if (!s) for (int i = 0; i < nv; ++i) if (slots_[i].idle()) { s = &slots_[i]; break; }
        if (!s) for (int i = 0; i < nv; ++i) if (slots_[i].note < 0) { s = &slots_[i]; break; }
        if (!s)
        {
            uint32_t oldest = 0xFFFFFFFFu;
            for (int i = 0; i < nv; ++i)
                if (slots_[i].age < oldest) { oldest = slots_[i].age; s = &slots_[i]; }
        }
        if (!s) return;

        // Glide starts from where this voice already was. A voice that was
        // silent starts at pitch, or the first note of a patch would swoop up
        // from wherever the pool happened to be left.
        const bool wasSounding = !s->idle();
        s->note = note;
        s->held = true;
        s->age = ++clock_;
        s->vel = level;
        // ONE DRAW PER NOTE. Random is a per-note source, not noise -- the
        // same rule grovr's JS followed, and the reason S&H lives on the LFO
        // where it has a clock. A cheap LCG rather than rand(): process() must
        // not be the only thing on the audio thread that is allowed to
        // allocate or lock, and note handling runs on that thread too.
        rndState_ = rndState_ * 1664525u + 1013904223u;
        s->rnd = (float)((rndState_ >> 8) & 0xFFFFu) / 32767.5f - 1.0f;
        // the mod envelope starts with the note; a retrigger keeps its level,
        // which is what ADSR::noteOn() does and what stops a click
        s->env.noteOn();
        s->engLatch = true;              // this note picks its engine once
        // ⚠️ ONLY the retriggering modes restart. A `Free` or `Sync` LFO is
        // shared and absolute, so a note must not touch it -- that is the
        // difference between a tremolo running under a phrase and one that
        // stutters on every key.
        for (int i = 0; i < 2; ++i)
        {
            const int m = getInt(i == 0 ? kL1Mode : kL2Mode);
            if (m == kLfoRetrig || m == kLfoSyncRetrig) s->lfo[i].reset();
        }
        s->baseNote = (float)note;
        if (!wasSounding) s->curNote = (float)note;
        s->mods.level_patched = hold;
        s->mods.level = level;

        // High, or low but not yet rendered low: either way Plaits has not seen
        // a falling edge, so take the long way round -- one chunk at zero, then
        // up. `lowPending` is cleared because retrigLow now owns the low chunk.
        if (s->mods.trigger > 0.0f || s->lowPending)
        {
            s->mods.trigger = 0.0f;
            s->retrigLow = true;
            s->lowPending = false;
        }
        else s->mods.trigger = 1.0f;

        s->gateFrames = gateFor(hold, decay, sampleRate_);
    }

    void noteOff(int note)
    {
        for (int i = 0; i < kMaxVoices; ++i)
        {
            Slot& s = slots_[i];
            if (s.note != note) continue;
            s.note = -1;
            s.held = false;
            // the mod envelope releases with the key whatever the gate does --
            // it is a contour for the matrix, not the thing that ends the note
            s.env.noteOff();
            // A pluck is already counting itself down on DECAY and must not be
            // cut short by the key coming up; only a held note closes here.
            if (s.gateFrames < 0)
            {
                s.mods.level = 0.0f;
                s.mods.trigger = 0.0f;   // the six-op key gate goes down with it
                s.lowPending = true;     // ...and Plaits has to RENDER it low
                s.gateFrames = 0;
            }
        }
    }

    void advanceGate(Slot& s, int n)
    {
        if (s.retrigLow)
        {
            s.retrigLow = false;
            s.mods.trigger = 1.0f;     // the low chunk is rendered; edge now
        }
        else if (s.gateFrames > 0)
        {
            s.gateFrames -= n;
            if (s.gateFrames <= 0) { s.gateFrames = 0; s.mods.trigger = 0.0f; }
        }
    }

    void addPrograms();

    Slot slots_[kMaxVoices];
    plaits::Voice::Frame frames_[kChunk];
    // STEREO, since R3b: Pan is a modulation destination, so two voices in
    // one chunk can sit in different places. A voice at centre lands equally
    // in both and the instrument's own pan law still applies after, so this is
    // identical to the old mono path whenever nothing modulates Pan.
    float mixL_[kChunk];
    float mixR_[kChunk];
    float noteOffset_ = 0.0f;
    float sampleRate_ = 48000.0f;
    uint32_t clock_ = 0;
    uint32_t rndState_ = 0x9E3779B9u;   // the per-note Random source

    // The shared half of the LFO modes. One pair for the whole instance, so
    // `Free` and `Sync` mean "every voice on the same wave" -- which is what
    // makes a tremolo a tremolo rather than eight of them.
    mpc::dsp::LFO shared_[2];
    // Live controllers. Channel-wide, like the MIDI they come from, so they
    // are not per-voice however poly the instrument is.
    float wheel_ = 0.0f;
    float after_ = 0.0f;
};

// ---------------------------------------------------------------------------
// Programs
// ---------------------------------------------------------------------------
// DEFAULTS FIRST, THEN NAMED OVERRIDES -- Wavetable Synth's pattern (Programs.h),
// adopted here in R4 because the first version of this function was eight bare
// vectors of eleven floats and both of its problems were silent.
//
//   1. A SHORT VECTOR DOES NOT MEAN "DEFAULTS FOR THE REST". `setProgram`
//      walks `k < numParams() && k < plainValues.size()`, so eleven values
//      left R3b's twenty-four modulation parameters AT WHATEVER THE HOST HAD.
//      In a real host that is the bug: dial an LFO onto Pitch, load "Bass
//      Drum", and the drum warbles. grovr never saw it, because
//      `mpcPickProgram` applies the program to a FRESH oracle and reads every
//      saved parameter back -- so there the unlisted ones were defaults and
//      the sound was complete by accident of the client.
//   2. ELEVEN POSITIONAL FLOATS ARE UNREADABLE and the only thing mapping them
//      to parameters was a comment line nothing checked. Named overrides
//      cannot drift out of alignment.
//
// A full-length vector also means a program is a COMPLETE sound: loading one
// is "here is the whole instrument", not "here are some of the knobs".
//
// The list is a superset of grovr's FACTORY_MACRO (v5y_patches.js), which §8
// plans to delete -- so everything that only existed there is here, including
// the two patches that MOVED. A deletion that quietly dropped Wind and Talking
// would be a deletion with a cost nobody wrote down.
//
// Two measured findings carried across, both of them about Plaits rather than
// about this plugin:
//
//   - The six-operator banks (engines 2, 3, 4) are full of dead spots. The
//     first "FM Bells" sat on one and measured -108 dB, and the setting that
//     seemed to work read -41 dB in one sweep and -108 dB in the next at
//     identical knob positions. A factory program that is sometimes silent is
//     worse than none, so the two-operator engine (10) stands in: -29 dB, and
//     it rings every time.
//   - "Plucked String"'s obvious corner (harmonics 45, timbre 55) is both 6 dB
//     quieter and the least repeatable setting the string model has -- -48,
//     -53, -46 dB across three identical runs. Harmonics 30 / timbre 70 reads
//     -41 twice. ⚠️ R1's port of this program used the corner the grovr
//     comment exists to warn against, which is how a measured finding gets
//     thrown away: by being written down somewhere the port did not read.
void MacroSynth::addPrograms()
{
    // ⚠️ `voices` IS OVERRIDDEN ONLY WHERE THE PATCH IS MONOPHONIC BY DESIGN
    // -- Chord Organ makes the chord itself, Wind is a bed, a glide needs
    // there to be one voice to glide. R1's vectors set 6 on every poly patch,
    // which is a program quietly lowering the polyphony for no reason it
    // states: the default IS the ceiling, deliberately (see `voices` above),
    // because an idle slot is a `continue` and all eight arenas exist anyway.
    // Plain values: dB, percent, milliseconds, Hz, or a choice's index.
    auto program = [this](const char* name, std::initializer_list<std::pair<int, float>> o)
    {
        std::vector<float> v((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) v[(size_t)i] = param(i).def;
        for (const auto& x : o) v[(size_t)x.first] = x.second;
        addProgram(name, std::move(v));
    };

    // The classic saw/square through Plaits' own filter: the starting point,
    // and first so that "the default program" and "a sensible sound" agree.
    program("Virtual Analog", {{kEngine, 8}, {kDecay, 50}});

    // Eight detuned saws, slow and wide. The LFO is the point of the patch --
    // grovr's Swarm Pad carried `lfo -> timbre` at 25% and R1's port dropped
    // it, because the plugin had no matrix to put it in until R3b.
    // The mod envelope also earns its keep here rather than on a drum: Hold is
    // on, so Plaits' LPG follows the sustained level and its own decay shape is
    // bypassed -- which is exactly the case §4's answer 3 kept Level as a
    // destination for. Env -> Level is additive (`lvl += v * 0.4`), so this is
    // a swell on top of a note that is already sounding, never a fade from
    // silence.
    program("Swarm Pad", {{kEngine, 16}, {kHarmonics, 40}, {kTimbre, 55}, {kMorph, 60},
        {kDecay, 80},
        {kL1Shape, 0}, {kL1Rate, 0.3f}, {kL1Mode, kLfoFree},
        {kSrc1, kSrcLfo1}, {kDst1, kDstTimbre}, {kAmt1, 25},
        {kMAttack, 900}, {kMSustain, 100},
        {kSrc2, kSrcEnv}, {kDst2, kDstLevel}, {kAmt2, 40}});

    // Two-operator FM -- struck, metallic, rings on. Hold off, so the note
    // closes on its own gate and the ring is Decay's.
    program("FM Bells", {{kEngine, 10}, {kHarmonics, 60}, {kTimbre, 35}, {kMorph, 60},
        {kDecay, 75}, {kHold, 0}});

    // Whole chords from one note, so one internal voice is the right number.
    program("Chord Organ", {{kEngine, 14}, {kHarmonics, 50}, {kTimbre, 45}, {kMorph, 50},
        {kDecay, 60}, {kVoices, 1}});

    // West-coast wavefolder; HARMONICS is the drive.
    program("Folded Growl", {{kEngine, 9}, {kHarmonics, 75}, {kTimbre, 60}, {kMorph, 40},
        {kDecay, 30}, {kVoices, 1}, {kGlide, 40}});

    // Inharmonic string, struck and ringing. See the measurement above for why
    // these two knobs are where they are and not where they look like they
    // should be.
    program("Plucked String", {{kEngine, 19}, {kHarmonics, 30}, {kTimbre, 70}, {kMorph, 50},
        {kDecay, 60}, {kHold, 0}});

    // Vowels -- move MORPH while it plays.
    program("Talking", {{kEngine, 15}, {kHarmonics, 50}, {kTimbre, 60}, {kMorph, 45},
        {kDecay, 40}, {kVoices, 1}});

    // Filtered noise: a bed, not a note. grovr's Wind drifted TIMBRE with its
    // own "drift" shape, which this LFO has not got -- the nearest honest
    // translation is a slow S&H, so the gusts step rather than glide. Not
    // parity, and saying so beats a comment claiming it.
    program("Wind", {{kEngine, 17}, {kHarmonics, 30}, {kTimbre, 70}, {kMorph, 50},
        {kDecay, 85}, {kVoices, 1},
        {kL1Shape, 4}, {kL1Rate, 0.5f}, {kL1Mode, kLfoFree},
        {kSrc1, kSrcLfo1}, {kDst1, kDstTimbre}, {kAmt1, 40}});

    // Scanning waves, with a glide -- which is why it is one voice. Glide
    // between two notes needs there to be one voice to glide.
    program("Wavetable Lead", {{kEngine, 13}, {kHarmonics, 55}, {kTimbre, 50}, {kMorph, 65},
        {kDecay, 35}, {kVoices, 1}, {kGlide, 200}});

    // Physical modelling, struck: Macro Synth's own, not a grovr port.
    program("Modal Bell", {{kEngine, 20}, {kHarmonics, 55}, {kTimbre, 50}, {kMorph, 45},
        {kDecay, 40}, {kHold, 0}});

    // Plaits' own drum, left alone. Hold off, so the body is the engine's and
    // the gate is Decay's -- a mod envelope on top would be a second
    // amplitude law over a sound that already has one.
    program("Bass Drum", {{kEngine, 21}, {kHarmonics, 50}, {kTimbre, 40}, {kMorph, 50},
        {kDecay, 25}, {kVoices, 1}, {kHold, 0}});
}

}  // namespace macrosynth

MPC_PLUGIN_ENTRY(macrosynth::MacroSynth)
