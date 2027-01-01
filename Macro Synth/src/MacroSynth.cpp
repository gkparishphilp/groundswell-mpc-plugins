// Macro Synth (called Reef before 1.1) — a 24-engine macro oscillator for the MPC, and grovr's `macro` track.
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
//                   sum of voices ──> pan ──> level ──> chorus, delay, reverb ──> stereo out
//
// Plaits is ONE voice per module. Polyphony here is a pool of them inside one
// plugin instance, because a host gives a track one instance — grovr's
// pre-plugin arrangement used seven AudioWorklet nodes instead, which is the
// thing this replaces.
//
// Modulation and effects are Groundswell's standard MODS, MATRIX and FX tabs
// (framework/mpc_modfx.h). `aux`, Plaits' second output, is rendered and
// discarded, as grovr's own wrapper did.

#include "mpc_plugin.h"
#include "mpc_modfx.h"
#include "dsp/math.h"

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
static const int kQuietFrames = 2400;      // a released voice this long below -80 dB is done

enum ParamIndex {
    kLevel = 0, kEngine, kHarmonics, kTimbre, kMorph, kDecay,
    kColour, kVoices, kGlide, kPan, kHold,
    // ---- the standard MODS, MATRIX and FX tabs (framework/mpc_modfx.h), since
    // 1.2. They replaced R3b's own LFO, envelope and slot parameters, so a patch
    // saved before 1.2 that used those has to be converted by whoever stored it.
    MPC_MODFX_PARAMS(k),
    kNumParams
};
// The matrix's sources. `Off` is index 0 so an unused slot says so, and so
// that EVERY ONE OF THESE PARAMETERS IS INERT AT ITS DEFAULT -- a patch saved
// before R3b has no value for any of them, takes the defaults, and must sound
// exactly as it did. That is the whole reason the defaults are not Wavetable Synth's
// (which ships slot 1 as LFO1 -> Pitch at 15%).
enum ModSource {
    kSrcOff = 0, kSrcLfo1, kSrcLfo2, kSrcModEnv, kSrcVel, kSrcKey, kSrcRandom,
    kSrcWheel, kSrcAfter, kNumSources
};
// The shared destinations first, in the order every Groundswell synth has them,
// then this plugin's own parameters.
enum ModDest {
    kDstOff = 0, kDstPitch, kDstLevel, kDstPan, kDstChorus, kDstDelay, kDstReverb, kDstL1Rate, kDstL2Rate,
    kDstHarm, kDstTimbre, kDstMorph, kDstEngine, kDstDecay, kDstColour, kNumDests
};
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
    int   quiet = kQuietFrames;   // frames since a released voice was last heard
    float release = 1.0f;    // the fade after key-up, for engines that ignore the level
    float gL = 1.0f, gR = 1.0f;   // level x pan, moving to where the matrix wants them
    bool  gFresh = true;     // a new note starts there
    // A note struck while this voice still sounds makes the engine jump. What is
    // left of the old level at that moment dies away over the new note instead.
    // Plaits strikes a few chunks after it is told to, and only ever at the start of one.
    int   join = 0;          // chunks in which the jump may still come
    float lastL = 0.0f, lastR = 0.0f, slopeL = 0.0f, slopeR = 0.0f, resL = 0.0f, resR = 0.0f;

    // Per-voice modulators. The two retriggering LFO modes need one LFO per
    // voice or every voice shares a phase, which is the thing "Retrig" exists
    // to avoid. The shared modes read the plugin's own pair instead, so these
    // sit idle rather than being wrong.
    //
    // `rnd` is drawn ONCE PER NOTE, which is what makes Random a per-note
    // source and not noise: grovr's JS drew it in macroMsg for the same reason.
    // Per-cycle randomness is an LFO shape (S&H), where it has a clock.
    mpc::ModVoice mod;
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
        mod.reset();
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
        quiet = kQuietFrames;
        mods.trigger = 0.0f;
        mods.level = 0.0f;
        gateFrames = 0;
        retrigLow = false;
        note = -1;
        held = false;
        mod.reset();     // a panic leaves no contour mid-flight either
    }

    // Released, and the sound has died away: the voice can be skipped entirely.
    // Until 1.3 a voice was skipped the moment its key came up, which cut every
    // held sound dead, and a pluck's voice was never skipped at all.
    bool idle() const
    {
        return note < 0 && !held && gateFrames == 0 && quiet >= kQuietFrames;
    }
};

// Takes out a constant offset (8 Hz high-pass): some of the models put their pulse or filter a long way off centre.
struct OffsetBlocker
{
    float k = 0.9989f, xL = 0, xR = 0, yL = 0, yR = 0;
    void prepare(float sr) { k = std::exp(-6.2831853f * 8.0f / sr); reset(); }
    void reset() { xL = xR = yL = yR = 0.0f; }
    void process(float* l, float* r, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            yL = l[i] - xL + k * yL; xL = l[i]; l[i] = yL;
            yR = r[i] - xR + k * yR; xR = r[i]; r[i] = yR;
        }
        if (std::fabs(yL) < 1.0e-12f) yL = 0.0f;
        if (std::fabs(yR) < 1.0e-12f) yR = 0.0f;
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
        addParam(floatParam ("glide",  "Glide", 0.0f, 1000.0f, 0.0f, "", 0, 0.5f));
        addParam(floatParam ("pan",    "Pan", -100.0f, 100.0f, 0.0f, "%", 0));
        // Pluck: the note closes itself on a gate that rides DECAY, which is
        // what every Plaits percussion engine wants. Hold: the LPG follows
        // level and the note lasts until note-off. Appended after the design's
        // §4 table was written, because without it either drums sustain or pads
        // pluck — there is no one right answer across 24 engines.
        addParam(boolParam  ("hold",   "Hold", true));

        // ---- MODS, MATRIX, FX: EVERY SLOT AND EFFECT INERT BY DEFAULT ----
        mods_.addParams(*this,
            {"Off", "LFO 1", "LFO 2", "Mod Env", "Velocity", "Key", "Random", "Mod Wheel", "Aftertouch"},
            {"Off", "Pitch", "Level", "Pan", "Chorus", "Delay", "Reverb", "LFO 1 Rate", "LFO 2 Rate",
             "Harmonics", "Timbre", "Morph", "Engine", "Decay", "LPG Colour"});

        addPrograms();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sampleRate_ = (float)(sampleRate > 0.0 ? sampleRate : 48000.0);
        noteOffset_ = rateCompensation(sampleRate_);
        joinK_ = std::exp(-1.0f / (0.0015f * sampleRate_));
        for (int i = 0; i < kMaxVoices; ++i) slots_[i].init();
        chunkLeft_ = 0;
        clock_ = 0;
        wheel_ = 0.0f;
        after_ = 0.0f;
        // THE MODULATORS TICK ONCE PER kChunk FRAMES OF AUDIO, counted across
        // blocks (modLeft_). Counting Plaits' render calls instead ran them
        // fast: a 128-frame block is five whole chunks and a short one.
        mods_.prepare((double)sampleRate_, kChunk);
        offset_.prepare(sampleRate_);
        modLeft_ = 0;
    }

    void reset() override
    {
        for (int i = 0; i < kMaxVoices; ++i) slots_[i].silence();
        chunkLeft_ = 0;
        offset_.reset();
        mods_.reset();
        modLeft_ = 0;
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

        mods_.readBlock(*this, ctx);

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
                case kDstPitch:  pitch  += v;         break;   // semitones already
                case kDstLevel:  lvl    += v * 0.4f;  break;
                case kDstEngine: eng    += v * 12.0f; break;   // engines
                case kDstDecay:  dec    += v * 0.5f;  break;
                case kDstColour: col    += v * 0.5f;  break;
                case kDstPan:    pan    += v;         break;
                default: break;
            }
        };

        // ⚠️ PLAITS IS ALWAYS ASKED FOR kChunk FRAMES, never for what happens to
        // be left of the block. Its six-operator engines render their two
        // voices in turn, each two calls ahead, so a short call (128 = 5 x 24 +
        // 8) gave every other note 112 frames of pitch for 128 of time: 231
        // cents flat, and the notes between them sharp. What a block does not
        // use waits in chunkL_/R_ for the next one.
        int frame = 0;
        int ev = 0;
        while (frame < ctx.numFrames)
        {
            if (chunkLeft_ > 0)
            {
                const int k = std::min(chunkLeft_, ctx.numFrames - frame), from = kChunk - chunkLeft_;
                for (int i = 0; i < k; ++i) { outL[frame + i] = chunkL_[from + i]; outR[frame + i] = chunkR_[from + i]; }
                chunkLeft_ -= k; frame += k;
                continue;
            }
            // MIDI arrives sorted by sampleOffset: apply everything due at or
            // before this chunk's first frame, then render the chunk.
            while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset <= frame)
                handleMidi(ctx.midi[ev++], hold, decay);

            const int n = kChunk;
            std::memset(mixL_, 0, sizeof(float) * (size_t)n);
            std::memset(mixR_, 0, sizeof(float) * (size_t)n);

            // The shared LFOs, before any voice reads them.
            const bool modTick = modLeft_ <= 0;
            if (modTick) { modLeft_ += kChunk; mods_.tick(); }
            modLeft_ -= n;
            // the newest note still sounding moves the effects and LFO rates
            uint32_t newest = 0;
            for (int v = 0; v < nv; ++v) if (!slots_[v].idle()) newest = std::max(newest, slots_[v].age);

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
                if (modTick) s.mod.tick(mods_);
                const float src[kNumSources] = {
                    0.0f, s.mod.lfo[0], s.mod.lfo[1], s.mod.env.value, s.vel,
                    // middle C is neutral and two octaves is full scale
                    ((float)s.note - 60.0f) / 24.0f,
                    s.rnd, wheel_, after_ };
                float m[kNumDests];
                mods_.matrix.apply(src, m, kNumDests);
                if (mods_.matrix.routed != 0)
                    for (int d = 1; d < kNumDests; ++d)
                        if (m[d] != 0.0f)
                            applyDest(d, m[d], vHarm, vTimbre, vMorph, vPitch, vLevel, vEngine, vDecay, vColour, vPan);
                if (s.age == newest) mods_.setShared(m);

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
                float vg = vLevel < 0.0f ? 0.0f : (vLevel > 2.0f ? 2.0f : vLevel);
                // Key up. Most engines fade through Plaits' own low-pass gate,
                // and the six-operator ones through their own envelopes. The
                // chip, string and modal engines hear neither, so a held note
                // of theirs is faded here, over the time Decay asks for.
                float peak = 0.0f, fade = 0.0f;
                const bool released = s.note < 0 && s.gateFrames == 0;
                if (released && s.mods.level_patched && (vEng == kChiptuneEngine || vEng == 19 || vEng == 20))
                {
                    const float d = clamp01(vDecay);
                    const float to = s.release * std::exp(-6.9f * (float)n / ((0.05f + 4.0f * d * d) * sampleRate_));
                    fade = (to - s.release) / (float)n;
                }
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
                // Both move in a line across the chunk, over about a millisecond,
                // so a square LFO or a fast envelope on Level has no steps in it.
                const float toL = vg * vl, toR = vg * vr;
                if (s.gFresh) { s.gL = toL; s.gR = toR; s.gFresh = false; }
                const float endL = std::fabs(toL - s.gL) < 1.0e-5f ? toL : s.gL + 0.4f * (toL - s.gL);
                const float endR = std::fabs(toR - s.gR) < 1.0e-5f ? toR : s.gR + 0.4f * (toR - s.gR);
                const float stepL = (endL - s.gL) / (float)n, stepR = (endR - s.gR) / (float)n;
                if (vEng >= 21) s.join = 0;          // the three drum engines: the step is their attack
                for (int i = 0; i < n; ++i)
                {
                    s.release += fade; s.gL += stepL; s.gR += stepR;
                    const float x = (float)frames_[i].out * (1.0f / 32768.0f) * s.release;
                    float l = x * s.gL, r = x * s.gR;
                    if (i == 0 && s.join > 0)
                    {
                        --s.join;
                        // A jump: far from where the wave was heading, compared with how fast it was moving.
                        const float offL = l + s.resL - s.lastL - s.slopeL, offR = r + s.resR - s.lastR - s.slopeR;
                        if (std::fabs(offL) + std::fabs(offR) > 0.002f + 2.0f * (std::fabs(s.slopeL) + std::fabs(s.slopeR)))
                        {
                            s.resL = s.lastL + s.slopeL - l; s.resR = s.lastR + s.slopeR - r;
                        }
                    }
                    l += s.resL; r += s.resR;
                    s.slopeL = l - s.lastL; s.slopeR = r - s.lastR;
                    s.resL *= joinK_; s.resR *= joinK_;
                    s.lastL = l; s.lastR = r;
                    peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
                    mixL_[i] += l;
                    mixR_[i] += r;
                }
                s.gL = endL; s.gR = endR;
                if (std::fabs(s.resL) + std::fabs(s.resR) < 1.0e-6f) s.resL = s.resR = 0.0f;

                s.quiet = !released || peak > 0.0001f ? 0 : s.quiet + n;
                advanceGate(s, n);
            }

            for (int i = 0; i < n; ++i)
            {
                chunkL_[i] = mixL_[i] * gain * panL;
                chunkR_[i] = mixR_[i] * gain * panR;
            }
            offset_.process(chunkL_, chunkR_, n);
            if (ctx.numOutputs > 1) mods_.effects(chunkL_, chunkR_, n);
            chunkLeft_ = n;
        }

        // events past the last frame still land, rather than being dropped
        while (ev < ctx.numMidiEvents) handleMidi(ctx.midi[ev++], hold, decay);
    }

    bool formatValue(int index, float plainValue, std::string& out) override
    {
        if (index == kGlide) { out = plainValue <= 0.5f ? "Off" : std::to_string((int)(plainValue + 0.5f)) + " ms"; return true; }
        if (mods_.formatValue(*this, index, plainValue, out)) return true;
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
        i.version = 1310;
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
        if (!s) for (int i = 0; i < nv; ++i)                            // the one released longest ago
            if (slots_[i].note < 0 && (!s || slots_[i].age < s->age)) s = &slots_[i];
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
        s->quiet = 0;
        s->release = 1.0f;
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
        if (wasSounding) s->join = 12;
        else { s->gFresh = true; s->join = 0; s->lastL = s->lastR = s->slopeL = s->slopeR = s->resL = s->resR = 0.0f; }
        s->engLatch = true;              // this note picks its engine once
        // The mod envelope, the fades and the retriggering LFOs start with the
        // note. A voice that was sounding keeps its envelope level: no click.
        s->mod.noteOn(mods_, !wasSounding);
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
            s.mod.noteOff();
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
    float chunkL_[kChunk] = {}, chunkR_[kChunk] = {};   // the last chunk rendered, and how much of it is still to play
    int chunkLeft_ = 0;
    OffsetBlocker offset_;
    float noteOffset_ = 0.0f;
    float sampleRate_ = 48000.0f;
    float joinK_ = 0.99f;    // how fast the old level dies away when a sounding voice is struck again
    uint32_t clock_ = 0;
    uint32_t rndState_ = 0x9E3779B9u;   // the per-note Random source

    mpc::ModFx mods_;        // LFOs, mod envelope, matrix, chorus, delay, reverb
    int modLeft_ = 0;        // frames until they tick again
    // Live controllers. Channel-wide, like the MIDI they come from, so they
    // are not per-voice however poly the instrument is.
    float wheel_ = 0.0f;
    float after_ = 0.0f;
};

// ---------------------------------------------------------------------------
// Programs
// ---------------------------------------------------------------------------
// Written as text in bank.txt, one line per sound; tools/bank.py turns them into
// Bank.inc. Every program sets every parameter, listed or not: loading one is a
// complete sound, never some knobs left where the last one had them.
void MacroSynth::addPrograms()
{
#include "Bank.inc"
}

}  // namespace macrosynth

MPC_PLUGIN_ENTRY(macrosynth::MacroSynth)
