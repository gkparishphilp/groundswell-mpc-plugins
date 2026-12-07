// Reef — a 24-engine macro oscillator for the MPC, and grovr's `macro` track.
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

namespace reef {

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
    kColour, kVoices, kGlide, kPan, kHold, kNumParams
};

// Plaits is a 47872.34 Hz design — the Eurorack module's real frame clock, and
// a deliberate choice of Gillet's (dsp.h: "only 4.6 cts of error, but we
// care!"). Phase increments are computed against that constant, so playing its
// samples out at any other rate transposes everything: +4.6 cents at 48 kHz,
// which is inaudible, but 142 cents at 44.1 kHz, which is not. So the note is
// compensated to the host's real rate. Reef is therefore in tune where the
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
    uint32_t age = 0;        // voice stealing: lowest age is oldest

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
        mods.trigger_patched = true;
        mods.frequency_patched = false;
        mods.timbre_patched = false;
        mods.morph_patched = false;
        mods.level_patched = false;
        silence();
    }

    void silence()
    {
        mods.trigger = 0.0f;
        mods.level = 0.0f;
        gateFrames = 0;
        retrigLow = false;
        note = -1;
        held = false;
    }

    // Nothing held, nothing counting down, no level and no gate: the LPG has
    // nothing left to ring, so the voice can be skipped entirely.
    bool idle() const
    {
        return note < 0 && !held && gateFrames == 0
            && mods.level <= 0.0f && mods.trigger <= 0.0f;
    }
};

class Reef : public mpc::Plugin
{
public:
    Reef() : mpc::Plugin(makeInfo())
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

        addPrograms();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sampleRate_ = (float)(sampleRate > 0.0 ? sampleRate : 48000.0);
        noteOffset_ = rateCompensation(sampleRate_);
        for (int i = 0; i < kMaxVoices; ++i) slots_[i].init();
        clock_ = 0;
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

        int frame = 0;
        int ev = 0;
        while (frame < ctx.numFrames)
        {
            // MIDI arrives sorted by sampleOffset: apply everything due at or
            // before this chunk's first frame, then render the chunk.
            while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset <= frame)
                handleMidi(ctx.midi[ev++], hold, decay);

            const int n = std::min(kChunk, ctx.numFrames - frame);
            std::memset(mix_, 0, sizeof(float) * (size_t)n);

            for (int v = 0; v < nv; ++v)
            {
                Slot& s = slots_[v];
                if (s.idle()) continue;

                s.curNote = glide > 0.0f ? s.baseNote + (s.curNote - s.baseNote) * glide
                                         : s.baseNote;

                s.patch.note = s.curNote + noteOffset_;
                s.patch.engine = engine;
                s.patch.harmonics = harm;
                s.patch.timbre = timbre;
                s.patch.morph = morph;
                s.patch.decay = decay;
                s.patch.lpg_colour = colour;
                // ⚠️ CHIPTUNE. Plaits takes that engine's envelope SHAPE from
                // timbre_modulation_amount, but only when the trigger is
                // patched and TIMBRE is not (voice.cc:182, which also zeroes
                // the internal timbre envelope so the field is free to reuse).
                // Reef always patches the trigger, so chiptune always reports
                // already_enveloped and this is its ONLY envelope. Left at zero
                // its per-sample decay works out to exactly 1.0 and the note
                // never ends — which is what a held chiptune note did. Higher
                // shape decays faster and DECAY runs the other way, so it
                // inverts. Zero on every other engine, where the field means
                // what it normally means.
                s.patch.timbre_modulation_amount =
                    engine == kChiptuneEngine ? 1.0f - decay * 0.9f : 0.0f;
                s.patch.frequency_modulation_amount = 0.0f;
                s.patch.morph_modulation_amount = 0.0f;

                s.voice.Render(s.patch, s.mods, frames_, (size_t)n);
                for (int i = 0; i < n; ++i)
                    mix_[i] += (float)frames_[i].out * (1.0f / 32768.0f);

                advanceGate(s, n);
            }

            for (int i = 0; i < n; ++i)
            {
                const float x = mix_[i] * gain;
                outL[frame + i] = x * panL;
                outR[frame + i] = x * panR;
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
        i.name = "Reef";
        i.vendor = "Groundswell";
        i.uniqueId = MPC_FOURCC('G', 'm', 'Z', 'D');
        i.version = 1000;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        return i;
    }

    float pct(int i) const { return get(i) * 0.01f; }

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
        s->baseNote = (float)note;
        if (!wasSounding) s->curNote = (float)note;
        s->mods.level_patched = hold;
        s->mods.level = level;

        if (s->mods.trigger > 0.0f) { s->mods.trigger = 0.0f; s->retrigLow = true; }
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
            // A pluck is already counting itself down on DECAY and must not be
            // cut short by the key coming up; only a held note closes here.
            if (s.gateFrames < 0)
            {
                s.mods.level = 0.0f;
                s.mods.trigger = 0.0f;   // the six-op key gate goes down with it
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
    float mix_[kChunk];
    float noteOffset_ = 0.0f;
    float sampleRate_ = 48000.0f;
    uint32_t clock_ = 0;
};

// ---------------------------------------------------------------------------
// Programs
// ---------------------------------------------------------------------------
// Ported from grovr's FACTORY_MACRO, which carries a finding worth keeping:
// the six-operator banks (2, 3, 4) are full of dead spots. Its first "FM
// Bells" sat on one and measured -108 dB, and the setting that seemed to work
// read -41 dB in one sweep and -108 dB in the next at identical knob
// positions. A factory program that is sometimes silent is worse than none, so
// the two-operator engine (10) stands in: -29 dB, and it rings every time.
// That is a fact about Plaits, so it is still true of Reef.
void Reef::addPrograms()
{
    //          name              level engine harm timbre morph decay colour voices glide pan hold
    addProgram("Swarm Pad",       { -3, 16, 40, 55, 60, 80, 20, 6,   0, 0, 1 });
    addProgram("FM Bells",        { -3, 10, 60, 35, 60, 75, 20, 6,   0, 0, 0 });
    addProgram("Chord Organ",     { -3, 14, 50, 45, 50, 60, 20, 1,   0, 0, 1 });
    addProgram("Folded Growl",    { -3,  9, 75, 60, 40, 30, 20, 1,  40, 0, 1 });
    addProgram("Virtual Analog",  { -3,  8, 50, 50, 50, 50, 20, 6,   0, 0, 1 });
    addProgram("Plucked String",  { -3, 19, 45, 55, 50, 35, 20, 6,   0, 0, 0 });
    addProgram("Modal Bell",      { -3, 20, 55, 50, 45, 40, 20, 4,   0, 0, 0 });
    addProgram("Bass Drum",       { -3, 21, 50, 40, 50, 25, 20, 1,   0, 0, 0 });
}

}  // namespace reef

MPC_PLUGIN_ENTRY(reef::Reef)
