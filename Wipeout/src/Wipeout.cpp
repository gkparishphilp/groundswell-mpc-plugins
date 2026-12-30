// Wipeout - a tempo-locked stutter / beat-repeat effect by Groundswell
//
// Wipeout cuts the track's audio up in time with the song: on a grid it rolls the dice and, when the
// dice say so, grabs a slice of what is playing and repeats it, plays it backwards or at half speed,
// stops it like a tape machine losing power, chops it with a gate, shuffles the last bar or scratches
// the last beat. Built for playing live: the chances are knobs, and seven buttons do a move for as long
// as they are held.
//
// Signal flow
// -----------
//   input ──┬──────────────────────────────────────────── dry ──┐
//           ├─> history ring (10 s; stops, shuffles, scratches) ├─> Mix ─> Output
//           └─> event slots (2) ──────────────────────── wet ────┘
//
//   * Clock. With the transport playing, beats come from the host's song position (ppq), so events land
//     exactly on the sequence's grid and follow loops. With the transport stopped, a free-running clock
//     at the host tempo (120 BPM if none) takes over, and it restarts on the first hit after a quiet
//     spell, so a pad played on its own starts the grid.
//   * Rolls. Every Grid (moved later by Offset), Wipeout draws from its random generator: one draw for
//     Chance (does an event happen?) and one each for the event's type and options. An event lasts
//     Length. While one is running, the rolls that fall inside it are skipped.
//   * Event types, in order of precedence: Tape Stop → Gate → Shuffle → Scratch (a chance each) → Repeat.
//     Shuffle and Scratch (1.2) have dice of their own, seeded from the pattern's, so older songs are unchanged.
//       Repeat:    the first slice plays through as it is captured into the slot's own buffer, then the
//                  slice repeats until the event ends. Each repeat after the first may play reversed
//                  (Reverse chance). Half Speed (chance per event) plays half the slice at half speed
//                  (an octave down) in the same time, so repeats stay on the grid.
//       Gate:      the live signal is switched on for the first half of each slice and off for the
//                  second half.
//       Tape Stop: the history ring is played back at a speed that falls from 1 to 0 over the event
//                  (pitch and speed sink together), fading out as it stops.
//     Roll (chance per Repeat/Gate event) halves the slice after the first third of the event and again
//     after the second third: 1/8 → 1/16 → 1/32, the classic build-up. Vary (chance per event) picks a
//     random slice size instead of the Slice setting. Decay makes each repeat quieter than the last.
//       Shuffle:   every slice is a piece from 1 slice to 1 bar back in the history ring.
//       Scratch:   the last beat is pushed and pulled, one Slice each way, in four gestures. Half a bar or
//                  more ends with a spin-back.
//   * Shaping over an event (1.2). Climb: every repeat is some semitones above or below the one before (a
//     repeat pitched up is over sooner; the grid stays). Rush: the slices get steadily shorter or longer.
//     Sweep: a low- or high-pass filter moves over the event, its cutoff set every 16 samples.
//   * Buttons (hold). Stutter (the parameter "hold") starts a Repeat on the next Slice boundary; the others
//     start on the next 1/16 and ignore Mix, Climb, Rush and Sweep. The last one pressed wins, and the dice
//     wait. Reverse and Half Speed start again from the song every bar, so they never outrun the ring. When
//     Stop Now is let go, a short "spin up" event brings the tape up to speed and level with the song. The
//     buttons' dice are separate, so they do not disturb a locked pattern.
//   * Pattern. "Free" draws new dice forever. Choosing 1, 2, 4 or 8 Bars freezes the pattern of the last
//     1, 2, 4 or 8 complete bars and replays it from the next bar on (the generator is reseeded at the
//     start of each cycle). Changing other parameters while locked changes what the dice mean, not the
//     dice themselves.
//   * Scenes A-D (1.1). Each scene is a snapshot of the controls you play (Chance, Slice, Length, Mix,
//     the event chances, Decay, Grid, Offset, Pattern, Climb, Rush, Sweep; not Output, Smooth, Stop Time or the buttons). Turning a knob edits
//     the scene in play; switching scenes puts the other scene's values on the knobs. Every program comes
//     with four scenes. Mix is ramped over a block so a scene change mid-event does not click.
//   * Clicks. Every slice is windowed with a short smoothstep fade (Smooth, ms) at its edges, and every
//     event fades in and out against the dry signal over the same time. Two slots let a new event fade
//     in while the old one fades out.
//   * Display. Now and Ride tell the panel what is playing and how far through it is, only when they change.
//
// Realtime: all buffers are allocated in prepare(); process() does no allocation, locking or I/O, and
// no transcendental functions per sample (a few multiplies, a linear interpolation, a smoothstep, a filter if Sweep is on).

#include "mpc_plugin.h"
#include "dsp/smoother.h"
#include "dsp/svf.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

// Test hooks (tests/listentest.cpp defines these before including this file).
#ifndef WIPEOUT_EVENT_HOOK
#define WIPEOUT_EVENT_HOOK(offset, type, sliceBeats, half, roll, hold)
#endif
#ifndef WIPEOUT_REP_HOOK
#define WIPEOUT_REP_HOOK(offset, repIndex, reversed, repLenSamples)
#endif

namespace {

// Parameter order and ids are permanent: append new parameters at the end.
enum ParamIndex
{
    kOutput = 0,   // dB: output level (parameter 0 is nudged by the host on every load; harmless here)
    kChance,       // %: chance that an event starts at each grid point
    kSlice,        // choice: size of the repeated slice (1/4 ... 1/32T)
    kLength,       // choice: how long an event lasts (1/8, 1/4, 1/2, 1, 2 or 4 bars)
    kMix,          // %: level of the effect during an event (100 = the dry signal is replaced)
    kReverse,      // %: chance that each repeat after the first plays backwards
    kHalf,         // %: chance that a Repeat event plays at half speed (an octave down)
    kTape,         // %: chance that an event is a Tape Stop
    kGate,         // %: chance that an event is a Gate (live audio chopped on/off per slice)
    kVary,         // %: chance that an event uses a random slice size
    kRoll,         // %: chance that the slice halves as the event goes on (1/8 → 1/16 → 1/32)
    kDecay,        // %: each repeat quieter than the last
    kHold,         // hold button, "Stutter": repeat now (from the next slice boundary) until let go
    kGrid,         // choice: how often the dice are rolled (1/4, 1/2, 1, 2, 4 or 8 bars)
    kOffset,       // 16ths (0..127, shown bar.beat.16th): moves the roll points later inside the grid; wraps at the grid
                   //   (12 = 1.4.1 = beat 4; with an 8-bar grid, 96 = 7.1.1 = the last two bars)
    kSmooth,       // ms: fade at every slice edge and event edge
    kPattern,      // choice: Free, or lock the last 1/2/4/8 bars of dice and replay them
    kScene,        // choice: A-D, the scene in play (switching recalls its settings; turning a knob edits it)
    // 1.2
    kShuffle,      // %: chance that an event plays pieces of the last bar in a new order
    kScratch,      // %: chance that an event rocks the last beat back and forth like a record
    kClimb,        // semitones: every repeat is this much higher (or lower) than the one before
    kSweep,        // %: a filter that opens (+) or closes (-) over the length of an event
    kSweepType,    // choice: Low Pass or High Pass
    kRush,         // %: repeats get steadily shorter (+) or longer (-) over the event
    kStopTime,     // choice: how long Stop Now takes to stop the tape
    kNowStop,      // hold buttons, one per move
    kNowRev,
    kNowHalf,
    kNowGate,
    kNowScratch,
    kNowShuffle,
    kNow,          // display: what is playing (0 = the dry track)
    kRide,         // display: how far through the event it is
    kNumParams
};

// The first three are the dice's 1.0 types; the display shows type + 1.
enum EventType { kTypeRepeat = 0, kTypeTape = 1, kTypeGate = 2, kTypeShuffle = 3, kTypeScratch = 4,
                 kTypeReverse = 5, kTypeHalf = 6, kTypeSpinUp = 7 };

// The hold buttons, and the event each one starts.
constexpr int kNumMoves = 7;
constexpr int kMoveParam[kNumMoves] = {kHold, kNowStop, kNowRev, kNowHalf, kNowGate, kNowScratch, kNowShuffle};
constexpr int kMoveType[kNumMoves]  = {kTypeRepeat, kTypeTape, kTypeReverse, kTypeHalf, kTypeGate, kTypeScratch, kTypeShuffle};

// What a scene holds: every control you play, but not Output, Smooth, Stop Time, the buttons or the Scene switch itself.
constexpr int kSceneParams[] = {kChance, kSlice, kLength, kMix, kReverse, kHalf, kTape, kGate,
                                kVary, kRoll, kDecay, kGrid, kOffset, kPattern,
                                kShuffle, kScratch, kClimb, kSweep, kSweepType, kRush};
constexpr int kNumScenes = 4;
inline bool inScene(int i) { for (int k : kSceneParams) if (k == i) return true; return false; }

constexpr int    kNumSlices = 8;
constexpr double kSliceBeats[kNumSlices] = {1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0};

constexpr double kMinBpm = 40.0, kMaxBpm = 300.0;
constexpr double kRingSeconds = 10.0;                 // Tape Stop history (a stop lags by up to half its length)
constexpr double kMinRepBeats = 0.0625;               // Roll never goes below a 1/64 note
constexpr double kMoveGrid = 0.25;                    // beats: a move starts on the next 1/16 (Stutter: the next Slice)
constexpr double kSpinUpBeats = 0.25;                 // Stop Now lets go: the tape is back up to speed in a 1/16
constexpr float  kMaxClimb = 24.0f;                   // semitones, up or down
constexpr int    kSweepEvery = 16;                    // samples between filter updates

inline float smoothstep01(float x)
{
    x = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
    return x * x * (3.0f - 2.0f * x);
}

// xorshift32 with visible state, so Pattern can save and restore it.
struct Rng
{
    uint32_t s = 0x2545F491u;
    float next() { uint32_t x = s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; s = x; return (float)(x >> 8) * (1.0f / 16777216.0f); }
};

struct Slot
{
    bool   active = false, releasing = false, hold = false;
    int    move = -1;             // the button that started it, or -1 for the dice
    bool   full = false;          // ignores Mix: a button does all of its move
    int    type = kTypeRepeat;
    double startBeat = 0.0, endBeat = 0.0, lengthBeats = 1.0;
    long long t = 0;              // samples since the event started
    float  ev = 0.0f, evStep = 0.0f, fade = 1.0f;

    // Repeat / Gate
    double sliceSamps = 1.0, minRep = 1.0;
    bool   half = false, roll = false;
    int    repIndex = 0;
    double repStart = 0.0, repLen = 1.0;   // exact (fractional) start and length, for the grid
    long long repT0 = 0;                    // first whole sample of the repetition: reads start here, so repeats are exact copies
    float  repFade = 1.0f;
    bool   repRev = false;
    float  repGain = 1.0f, decayMul = 1.0f;
    int    capLen = 0, capTarget = 0;
    Rng*   rng = nullptr;

    // Tape Stop
    double tapeLen = 1.0, readAbs = 0.0;

    // 1.2
    double shapeSamps = 1.0;      // what Rush and Sweep are spread over: the event, or Length for a held Stutter
    double rate = 1.0;            // playback speed of this repetition (Half Speed, Climb)
    double srcLen = 1.0;          // how much of the slice a repetition may use
    Rng    dice;                  // Shuffle and Scratch: their own dice, seeded from the pattern's
    long long startAbs = 0, srcAbs = 0;    // ring positions: the event's start, this repetition's source
    int    lag = 0;               // Shuffle: how many slices back the piece comes from
    int    gesture = 0;           // Scratch: the hand movement
    double spinFrom = 1.0e18;     // Scratch: sample the spin-back starts at
    double spinLen = 1.0;
    long long spinAbs = -1;
    bool   sweeping = false, sweepHigh = false;
    float  sweepA = 1000.0f, sweepRatio = 0.0f;    // cutoff at the start; log2 of end / start
    mpc::dsp::SVF filt[2];
};

} // namespace

class Wipeout : public mpc::Plugin
{
public:
    Wipeout() : mpc::Plugin(makeInfo())
    {
        // Momentary buttons: a song never loads with a finger on one. (A 1.1 song saved with Hold on still opens with it on.)
        auto hold = [this](const char* id, const char* name) { mpc::Param b = mpc::boolParam(id, name, false); b.saved = false; addParam(b); };
        auto show = [this](mpc::Param m) { m.automatable = false; m.saved = false; addParam(m); };
        addParam(mpc::floatParam ("output",  "Output",     -24.0f, 6.0f,   0.0f,  "dB", 1));
        addParam(mpc::floatParam ("chance",  "Chance",       0.0f, 100.0f, 50.0f, "%",  0));
        addParam(mpc::choiceParam("slice",   "Slice",      {"1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T"}, 4));
        addParam(mpc::choiceParam("length",  "Length",     {"1/8", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars"}, 1));
        addParam(mpc::floatParam ("mix",     "Mix",          0.0f, 100.0f, 100.0f, "%", 0));
        addParam(mpc::floatParam ("reverse", "Reverse",      0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("half",    "Half Speed",   0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("tape",    "Tape Stop",    0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("gate",    "Gate",         0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("vary",    "Vary",         0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("roll",    "Roll",         0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("decay",   "Decay",        0.0f, 100.0f, 0.0f,  "%",  0));
        hold("hold", "Stutter");
        addParam(mpc::choiceParam("grid",    "Grid",       {"1/4", "1/2", "1 Bar", "2 Bars", "4 Bars", "8 Bars"}, 2));
        addParam(mpc::intParam   ("offset",  "Offset",       0, 127, 12));
        addParam(mpc::logParam   ("smooth",  "Smooth",       0.5f, 20.0f, 3.0f, "ms", 1));
        addParam(mpc::choiceParam("pattern", "Pattern",    {"Free", "1 Bar", "2 Bars", "4 Bars", "8 Bars"}, 0));
        addParam(mpc::choiceParam("scene",   "Scene",      {"A", "B", "C", "D"}, 0));      // 1.1

        // 1.2
        addParam(mpc::floatParam ("shuffle", "Shuffle",      0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("scratch", "Scratch",      0.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::floatParam ("climb",   "Climb",      -12.0f, 12.0f,  0.0f,  "st", 1));
        addParam(mpc::floatParam ("sweep",   "Sweep",     -100.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::choiceParam("sweeptype", "Sweep Type", {"Low Pass", "High Pass"}, 0));
        addParam(mpc::floatParam ("rush",    "Rush",      -100.0f, 100.0f, 0.0f,  "%",  0));
        addParam(mpc::choiceParam("stoptime", "Stop Time", {"1/8", "1/4", "1/2", "1 Bar"}, 1));
        hold("nowstop",    "Stop Now");
        hold("nowrev",     "Reverse Now");
        hold("nowhalf",    "Half Now");
        hold("nowgate",    "Gate Now");
        hold("nowscratch", "Scratch Now");
        hold("nowshuffle", "Shuffle Now");
        show(mpc::intParam  ("now",  "Now",  0, 7, 0));
        show(mpc::floatParam("ride", "Ride", 0.0f, 1.0f, 0.0f, "", 2));

        addPrograms();
        loadBank(programScenes_[0]);   // the defaults above are Bar Fills, scene A
    }

    // ---- scenes ---------------------------------------------------------------------------------------
    // Four snapshots of the controls in kSceneParams. The knobs always show the scene in play: turning one
    // edits that scene, and switching scenes writes the new scene's values to the knobs (and tells the host,
    // so the screen follows). Choosing a program loads its four scenes and starts on A. Scenes are saved
    // with the project. None of this runs on the audio thread's hot path: process() only reads the knobs.
    void parameterChanged(int index, float plain) override
    {
        if (recalling_.load()) return;                    // our own writes while recalling a scene
        // setProgram() sets the program number before it writes the parameters, so the first write of a
        // program change arrives here with a new number: load that program's scenes and start on A.
        const int prog = currentProgram();
        if (prog != seenProgram_)
        {
            seenProgram_ = prog;
            if (prog >= 0 && prog < (int)programScenes_.size())
            {
                loadBank(programScenes_[(size_t)prog]);
                scene_.store(0);
                recalling_.store(true); set(kScene, 0.0f); recalling_.store(false);
            }
        }
        if (index == kScene)
        {
            const int s = mpc::clamp((int)std::lround(plain), 0, kNumScenes - 1);
            if (s != scene_.load()) { scene_.store(s); recallScene(s); }
            return;
        }
        if (inScene(index)) scenes_[scene_.load()][index].store(getNormalised(index));   // normalised: recalls are exact
    }

    // "WSC1" | u32 numParams | u32 scene | numScenes x numParams f32 (normalised 0..1 values by parameter index)
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        auto putU32 = [&out](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back((uint8_t)(v >> (8 * i))); };
        out.push_back('W'); out.push_back('S'); out.push_back('C'); out.push_back('1');
        putU32((uint32_t)kNumParams);
        putU32((uint32_t)scene_.load());
        for (int s = 0; s < kNumScenes; ++s)
            for (int i = 0; i < kNumParams; ++i)
            {
                const float f = scenes_[s][i].load(); uint32_t v; std::memcpy(&v, &f, 4); putU32(v);
            }
    }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (data == nullptr || size < 12 || std::memcmp(data, "WSC1", 4) != 0) return;
        auto u32At = [data](size_t pos) { uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= (uint32_t)data[pos + (size_t)i] << (8 * i); return v; };
        const uint32_t n = u32At(4);
        const int cur = mpc::clamp((int)u32At(8), 0, kNumScenes - 1);
        if (n == 0 || n > 1024 || size < 12 + (size_t)kNumScenes * n * 4) return;
        for (int s = 0; s < kNumScenes; ++s)
        {
            for (int i = (int)n; i < kNumParams; ++i) scenes_[s][i].store(param(i).toNormalised(param(i).def));   // an older song: new controls off
            for (uint32_t i = 0; i < n; ++i)
            {
                if ((int)i >= kNumParams || !inScene((int)i)) continue;
                const uint32_t v = u32At(12 + ((size_t)s * n + i) * 4); float f; std::memcpy(&f, &v, 4);
                if (std::isfinite(f)) scenes_[s][i].store(mpc::clamp(f, 0.0f, 1.0f));
            }
        }
        scene_.store(cur);
        if (getInt(kScene) != cur) { recalling_.store(true); set(kScene, (float)cur); recalling_.store(false); }
        recallScene(cur);
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = sampleRate > 1000.0 ? sampleRate : 44100.0;
        ringLen_ = (int)(kRingSeconds * sr_) + 8;
        capMax_ = (int)(60.0 / kMinBpm * sr_) + 8;          // one beat at the slowest tempo
        for (int c = 0; c < 2; ++c) ring_[c].assign((size_t)ringLen_, 0.0f);
        for (int s = 0; s < 2; ++s)
            for (int c = 0; c < 2; ++c) cap_[s][c].assign((size_t)capMax_, 0.0f);
        envRel_ = (float)std::exp(-1.0 / (0.05 * sr_));
        reset();
    }

    void reset() override
    {
        for (int c = 0; c < 2; ++c) std::fill(ring_[c].begin(), ring_[c].end(), 0.0f);
        writeAbs_ = 0; histStart_ = 0;
        for (Slot& s : slots_) s = Slot();
        cur_ = 0;
        beat_ = 0.0;
        wasPlaying_ = false;
        holdPending_ = false; pendMove_ = -1; want_ = -1; pressCount_ = 0;
        for (int i = 0; i < kNumMoves; ++i) pressed_[i] = 0;
        shownNow_ = -1; shownRide_ = -1;
        moveRng_.s = 0x6C078965u;
        patRng_.s = 0x2545F491u;
        holdRng_.s = 0x9E3779B9u;
        for (int i = 0; i < 16; ++i) seedRing_[i] = patRng_.s;
        lockActive_ = false; lockN_ = 0; lockBar_ = 0; lockSeed_ = patRng_.s;
        envF_ = 0.0f; quietSamps_ = 0;
        lastGrid_ = -1; lastOffset_ = -1; lastBarBeats_ = -1.0;
        out_.snap(dbToGain(get(kOutput)));
        mix_.snap(get(kMix) * 0.01f);
        needResync_ = true;
    }

    bool formatValue(int index, float plainValue, std::string& out) override
    {
        if (index == kOffset)
        {
            const int o = (int)std::lround(plainValue);
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d.%d.%d", o / 16 + 1, (o / 4) % 4 + 1, o % 4 + 1);   // bar.beat.16th
            out = buf;
            return true;
        }
        if (index == kNow)
        {
            static const char* const names[8] = {"Dry", "Repeat", "Tape Stop", "Gate", "Shuffle", "Scratch", "Reverse", "Half Speed"};
            out = names[mpc::clamp((int)std::lround(plainValue), 0, 7)];
            return true;
        }
        return false;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1 || ring_[0].empty()) return;

        // ---- clock ------------------------------------------------------------------------------
        const mpc::Transport& tr = ctx.transport;
        const bool playing = tr.valid && tr.playing && tr.ppqValid;
        double bpm = (tr.valid && tr.tempoValid) ? tr.bpm : 120.0;
        bpm = bpm < kMinBpm ? kMinBpm : (bpm > kMaxBpm ? kMaxBpm : bpm);
        const double spb = sr_ * 60.0 / bpm;                 // samples per beat (quarter note)
        const double bps = 1.0 / spb;
        double barBeats = 4.0;
        if (tr.valid && tr.timeSigNumerator > 0 && tr.timeSigDenominator > 0)
            barBeats = mpc::clamp((double)tr.timeSigNumerator * 4.0 / (double)tr.timeSigDenominator, 1.0, 16.0);

        if (playing)
        {
            const double b = tr.ppqPos;
            if (!wasPlaying_) histStart_ = writeAbs_;         // what came before the song started is not worth shuffling
            if (!wasPlaying_ || std::fabs(b - beat_) > 0.05) { beat_ = b; needResync_ = true; }
            else beat_ = b;
        }
        else if (wasPlaying_) needResync_ = true;             // transport stopped: free clock from here
        wasPlaying_ = playing;

        // ---- parameters, once per block -----------------------------------------------------------
        const int   gridIdx  = getInt(kGrid);
        const double gridBeats = gridIdx == 0 ? 1.0 : gridIdx == 1 ? 2.0 : barBeats * (double)(1 << mpc::clamp(gridIdx - 2, 0, 3));
        const int   offset16 = getInt(kOffset);
        if (gridIdx != lastGrid_ || offset16 != lastOffset_ || barBeats != lastBarBeats_) needResync_ = true;
        lastGrid_ = gridIdx; lastOffset_ = offset16; lastBarBeats_ = barBeats;
        const double offBeats = std::fmod(offset16 * 0.25, gridBeats);

        const float chance  = get(kChance) * 0.01f;
        const int   sliceIdx = mpc::clamp(getInt(kSlice), 0, kNumSlices - 1);
        const int   lenIdx  = getInt(kLength);
        const double lenBeats = lenIdx == 0 ? 0.5 : lenIdx == 1 ? 1.0 : lenIdx == 2 ? 2.0 : barBeats * (double)(1 << mpc::clamp(lenIdx - 3, 0, 2));
        revChance_          = get(kReverse) * 0.01f;
        const float halfCh  = get(kHalf) * 0.01f;
        const float tapeCh  = get(kTape) * 0.01f;
        const float gateCh  = get(kGate) * 0.01f;
        const float varyCh  = get(kVary) * 0.01f;
        const float rollCh  = get(kRoll) * 0.01f;
        const float decayMul = 1.0f - 0.6f * get(kDecay) * 0.01f;
        const float shufCh  = get(kShuffle) * 0.01f;
        const float scrCh   = get(kScratch) * 0.01f;
        climb_              = std::fabs(get(kClimb)) < 0.1f ? 0.0f : get(kClimb);       // a knob's centre is never quite 0
        rush_               = std::fabs(get(kRush)) < 1.5f ? 0.0f : get(kRush) * 0.01f;
        sweep_              = std::fabs(get(kSweep)) < 1.5f ? 0.0f : get(kSweep) * 0.01f;
        sweepHigh_          = getInt(kSweepType) == 1;
        barBeats_ = barBeats; spb_ = spb; shapeBeats_ = lenBeats;
        stopBeats_          = getInt(kStopTime) == 3 ? barBeats : 0.5 * (double)(1 << mpc::clamp(getInt(kStopTime), 0, 2));
        // the button pressed last wins; let go of it and the one still held takes over
        want_ = -1;
        for (int m = 0; m < kNumMoves; ++m)
        {
            if (!getBool(kMoveParam[m])) pressed_[m] = 0;
            else if (pressed_[m] == 0) pressed_[m] = ++pressCount_;
            if (pressed_[m] > 0 && (want_ < 0 || pressed_[m] > pressed_[want_])) want_ = m;
        }
        const float fade    = (float)mpc::clamp(get(kSmooth) * 0.001 * sr_, 8.0, 0.05 * sr_);
        const int   patMode = getInt(kPattern);
        const int   patN    = patMode <= 0 ? 0 : 1 << mpc::clamp(patMode - 1, 0, 3);   // 0, 1, 2, 4, 8 bars
        out_.setTarget(dbToGain(get(kOutput)), n);
        mix_.setTarget(get(kMix) * 0.01f, n);               // ramped: a scene change can jump it mid-event

        if (needResync_) { resync(gridBeats, offBeats, barBeats); needResync_ = false; }

        const int nIn = ctx.inputs != nullptr ? ctx.numInputs : 0;
        const bool stereoOut = ctx.numOutputs >= 2;

        for (int i = 0; i < n; ++i)
        {
            const float inL = (nIn > 0 && ctx.inputs[0] != nullptr) ? ctx.inputs[0][i] : 0.0f;
            const float inR = (nIn > 1 && ctx.inputs[1] != nullptr) ? ctx.inputs[1][i] : inL;

            // history ring for Tape Stop
            const int w = (int)(writeAbs_ % ringLen_);
            ring_[0][(size_t)w] = inL; ring_[1][(size_t)w] = inR;

            // stopped transport: restart the free clock on the first hit after a quiet spell
            if (!playing)
            {
                const float a = std::fmax(std::fabs(inL), std::fabs(inR));
                envF_ = a > envF_ ? a : envF_ * envRel_;
                if (envF_ < 0.003f) ++quietSamps_;
                else if (envF_ > 0.02f)
                {
                    if (quietSamps_ > (long long)(0.25 * sr_))
                    {
                        beat_ = 0.0;
                        resync(gridBeats, offBeats, barBeats);
                    }
                    quietSamps_ = 0;
                }
            }

            Slot& c = slots_[cur_];

            // the running event ends on its grid line (Hold ends when switched off)
            if (c.active && !c.releasing && !c.hold && beat_ >= c.endBeat - 1e-9) release(c, fade);

            // bar lines: Pattern seeds
            if (beat_ >= nextBarBeat_ - 1e-9)
            {
                const long long bar = (long long)std::floor(nextBarBeat_ / barBeats + 0.5);
                nextBarBeat_ += barBeats;
                onBar(bar, patN);
            }

            // grid: roll the dice (always the same number of draws, so a locked pattern replays exactly)
            if (beat_ >= nextGridBeat_ - 1e-9)
            {
                nextGridBeat_ += gridBeats;
                const uint32_t gridSeed = patRng_.s;
                const float rChance = patRng_.next(), rTape = patRng_.next(), rGate = patRng_.next();
                const float rVary = patRng_.next(), rPick = patRng_.next(), rRoll = patRng_.next(), rHalf = patRng_.next();
                const bool busy = slots_[cur_].active && !slots_[cur_].releasing;
                if (!busy && want_ < 0 && !holdPending_ && rChance < chance)
                {
                    int type = rTape < tapeCh ? kTypeTape : (rGate < gateCh ? kTypeGate : kTypeRepeat);
                    // The 1.2 types draw from dice of their own, seeded here: the draws above, and the patterns they make,
                    // are the same as before, and a locked pattern repeats these too.
                    Rng own; own.s = (gridSeed ^ 0x5BD1E995u) * 2654435761u; if (own.s == 0) own.s = 1;
                    for (int k = 0; k < 4; ++k) own.next();
                    const float rShuf = own.next(), rScr = own.next();
                    if (type == kTypeRepeat && rShuf < shufCh) type = kTypeShuffle;
                    else if (type == kTypeRepeat && rScr < scrCh) type = kTypeScratch;
                    int si = sliceIdx;
                    if (rVary < varyCh) si = mpc::clamp((int)(rPick * kNumSlices), 0, kNumSlices - 1);
                    double sb = kSliceBeats[si];
                    if (sb > lenBeats * 0.5) sb = lenBeats * 0.5;     // at least two slices per event
                    startEvent(i, type, sb, lenBeats, -1, (type == kTypeRepeat || type == kTypeShuffle) && rHalf < halfCh,
                               type != kTypeTape && rRoll < rollCh, spb, fade, decayMul, &patRng_, own.s);
                }
            }

            // the buttons: start on the next slice boundary (Stutter) or 1/16, end when let go
            {
                Slot& h = slots_[cur_];
                const int running = h.active && h.move >= 0 && !h.releasing ? h.move : -1;
                if (want_ >= 0)
                {
                    const double sb = want_ == 0 ? kSliceBeats[sliceIdx] : kMoveGrid;
                    if (running != want_ && (!holdPending_ || pendMove_ != want_))
                    {
                        holdPending_ = true; pendMove_ = want_;
                        holdStartBeat_ = std::ceil((beat_ - 1e-6) / sb) * sb;
                    }
                    else if (running == want_) holdPending_ = false;
                    if (holdPending_ && beat_ >= holdStartBeat_ - 1e-9)
                    {
                        holdPending_ = false;
                        startEvent(i, kMoveType[want_], kSliceBeats[sliceIdx], 1.0e9, want_, false, false, spb, fade, decayMul,
                                   &holdRng_, moveRng_.s);
                        if (want_ > 0) moveRng_.next();
                    }
                }
                else
                {
                    holdPending_ = false;
                    if (running >= 0)
                    {
                        // Stop Now: the tape runs back up to speed and lands on the song. The rest cut back to it.
                        if (h.type == kTypeTape) startEvent(i, kTypeSpinUp, kSpinUpBeats, kSpinUpBeats, -1, false, false, spb, fade, 1.0f, &holdRng_, 1u);
                        else release(h, fade);
                    }
                }
            }

            // run the slots
            float wetL = 0.0f, wetR = 0.0f, evSum = 0.0f;          // the dice and Stutter: through Mix
            float allL = 0.0f, allR = 0.0f, evAll = 0.0f;           // the other buttons: all the way
            for (int s = 0; s < 2; ++s)
                if (slots_[s].active)
                {
                    if (slots_[s].full) runSlot(s, inL, inR, i, allL, allR, evAll);
                    else runSlot(s, inL, inR, i, wetL, wetR, evSum);
                }
            if (evSum > 1.0f) evSum = 1.0f;

            const float g = out_.next();
            const float mix = mix_.next();
            const float dryAmt = std::fmax(0.0f, 1.0f - mix * evSum - evAll);
            const float oL = (inL * dryAmt + wetL * mix + allL) * g;
            const float oR = (inR * dryAmt + wetR * mix + allR) * g;
            ctx.outputs[0][i] = oL;
            if (stereoOut) ctx.outputs[1][i] = oR;

            ++writeAbs_;
            beat_ += bps;
        }
        showNow();
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Wipeout";
        info.vendor       = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version      = 1200;           // 1.2.0.0
        info.isInstrument = false;
        info.numInputs    = 2;
        info.numOutputs   = 2;
        info.tailSamples  = 0;              // repeats can outlast the input by up to a bar
        return info;
    }

    static constexpr char kUid[5] = "G0BG";

    static float dbToGain(float dB) { return std::pow(10.0f, dB / 20.0f); }

    // ---- scenes ---------------------------------------------------------------------------------------
    using SceneValues = std::array<float, kNumParams>;
    using SceneBank   = std::array<SceneValues, kNumScenes>;
    using Changes     = std::initializer_list<std::pair<int, float>>;

    void addSceneProgram(const char* name, std::vector<float> a, Changes b, Changes c, Changes d)
    {
        for (int i = (int)a.size(); i < kNumParams; ++i) a.push_back(param(i).def);   // so a program sets every control
        addProgram(name, a);
        SceneBank bank{};
        const Changes* changes[kNumScenes] = {nullptr, &b, &c, &d};
        for (int s = 0; s < kNumScenes; ++s)
        {
            for (int i = 0; i < kNumParams; ++i) bank[(size_t)s][(size_t)i] = i < (int)a.size() ? a[(size_t)i] : param(i).def;
            if (changes[s] != nullptr) for (const auto& ch : *changes[s]) bank[(size_t)s][(size_t)ch.first] = ch.second;
        }
        programScenes_.push_back(bank);
    }

    void sceneProgram(const char* name, Changes a, Changes b, Changes c, Changes d)
    {
        std::vector<float> v;
        for (int i = 0; i < kNumParams; ++i) v.push_back(param(i).def);
        for (const auto& ch : a) v[(size_t)ch.first] = ch.second;
        addSceneProgram(name, v, b, c, d);
    }

    void addPrograms()
    {
        // Programs: scene A first, then what B, C and D change. A program starts on A.
        // The 1.0 programs are written as rows (every control after Pattern at its default); the 1.2 ones name what they set.
        // Bar Fills must stay first: its scenes are what a new instance and a 1.0 song get.
        //                                 Out Chnc Slc Len  Mix  Rev Half Tape Gate Vary Roll Dcy Hold Grid Off Smth Pat

        // fills
        addSceneProgram("Bar Fills",    {0,  50,  4,  1,  100,  0,   0,   0,   0,   0,   0,   0,  0,   2,  12, 3,   0},
            {{kLength, 2}, {kRoll, 50}, {kOffset, 8}},                                     // B: half-bar fill from beat 3, rolling
            {{kChance, 80}, {kSlice, 2}, {kLength, 2}, {kRoll, 100}, {kGrid, 3}, {kOffset, 24}},   // C: a roll-up every 2 bars
            {{kChance, 100}, {kLength, 2}, {kTape, 100}, {kGrid, 4}, {kOffset, 56}});      // D: tape stop at the end of 4 bars
        addSceneProgram("Snare Rolls",  {0,  70,  2,  1,  100,  0,   0,   0,   0,   0,   100, 0,  0,   2,  12, 3,   0},
            {{kLength, 2}, {kOffset, 8}},                                                  // B: half-bar roll
            {{kChance, 100}, {kLength, 3}, {kGrid, 3}, {kOffset, 16}},                     // C: a bar of roll every 2 bars
            {{kChance, 100}, {kLength, 3}, {kDecay, 30}, {kGrid, 4}, {kOffset, 48}});      // D: bar 4 of every 4 rolls
        sceneProgram("Bouncing Ball", {{kChance, 100}, {kSlice, 2}, {kLength, 2}, {kGrid, 3}, {kOffset, 24}, {kRush, 80}, {kDecay, 12}},
            {{kLength, 3}, {kOffset, 16}, {kSlice, 0}},  // B: a whole bar of it
            {{kRush, -80}},  // C: it slows down instead
            {{kClimb, 2}, {kRush, 60}});  // D: bouncing upwards
        sceneProgram("Falling Fill", {{kChance, 100}, {kSlice, 4}, {kLength, 2}, {kGrid, 3}, {kOffset, 24}, {kClimb, -2}, {kSweep, -45}},
            {{kSlice, 2}, {kClimb, -5}},  // B: bigger steps
            {{kLength, 3}, {kOffset, 16}, {kClimb, -1}},  // C: a bar, a semitone at a time
            {{kClimb, 2}, {kSweep, 0}});  // D: up instead

        // breaks
        addSceneProgram("Tape Breaks",  {0,  45,  4,  2,  100,  0,   0,   80,  0,   0,   0,   0,  0,   2,  8,  3,   0},
            {{kTape, 40}, {kRoll, 40}},                                                    // B: tape stops and rolls
            {{kChance, 70}, {kLength, 3}, {kGrid, 3}, {kOffset, 16}},                      // C: a whole-bar stop on bar 2
            {{kChance, 100}, {kTape, 100}, {kLength, 4}, {kGrid, 5}, {kOffset, 96}});      // D: a 2-bar stop ending 8 bars
        sceneProgram("Breakbeat Chop", {{kChance, 100}, {kSlice, 2}, {kLength, 3}, {kGrid, 3}, {kOffset, 16}, {kShuffle, 100}},
            {{kSlice, 4}},  // B: smaller pieces
            {{kGrid, 2}, {kOffset, 8}, {kLength, 2}},  // C: the second half of every bar
            {{kLength, 4}, {kGrid, 2}, {kOffset, 0}, {kReverse, 20}});  // D: all the time, some of it backwards
        sceneProgram("Jungle Edits", {{kChance, 80}, {kSlice, 4}, {kLength, 2}, {kGrid, 1}, {kOffset, 0}, {kShuffle, 80}, {kRoll, 35}, {kReverse, 15}},
            {{kChance, 50}},  // B: more of the break left alone
            {{kSlice, 2}, {kRush, 60}, {kRoll, 0}},  // C: pieces that speed up
            {{kHalf, 40}, {kShuffle, 100}, {kClimb, 3}});  // D: some of it an octave down
        sceneProgram("Turntable", {{kChance, 70}, {kSlice, 4}, {kLength, 1}, {kGrid, 2}, {kOffset, 12}, {kScratch, 100}},
            {{kSlice, 2}},  // B: slower hands
            {{kLength, 2}, {kOffset, 8}},  // C: half a bar, with a spin-back
            {{kChance, 50}, {kGrid, 0}, {kOffset, 0}, {kVary, 60}, {kLength, 0}});  // D: little scratches anywhere
        sceneProgram("Rewind", {{kChance, 100}, {kSlice, 4}, {kLength, 2}, {kGrid, 4}, {kOffset, 56}, {kScratch, 100}},
            {{kLength, 3}, {kOffset, 48}},  // B: a bar
            {{kGrid, 5}, {kOffset, 112}, {kLength, 3}, {kSlice, 2}},  // C: bar 8 of every 8
            {{kGrid, 3}, {kOffset, 24}});  // D: every 2 bars

        // transitions
        addSceneProgram("Transitions",  {0,  100, 2,  4,  100,  0,   0,   0,   0,   0,   100, 0,  0,   5,  96, 3,   0},
            {{kLength, 3}, {kOffset, 112}},                                                // B: a 1-bar roll on bar 8
            {{kLength, 3}, {kOffset, 112}, {kRoll, 0}, {kTape, 100}},                      // C: a 1-bar tape stop on bar 8
            {{kLength, 5}, {kOffset, 64}});                                                // D: a 4-bar build from bar 5
        sceneProgram("Riser", {{kChance, 100}, {kSlice, 2}, {kLength, 4}, {kGrid, 5}, {kOffset, 96}, {kRoll, 100}, {kClimb, 0.5}, {kSweep, 70}, {kSweepType, 1}},
            {{kLength, 3}, {kOffset, 112}, {kClimb, 1}},  // B: one bar
            {{kLength, 5}, {kOffset, 64}, {kClimb, 0.25}},  // C: four bars
            {{kRoll, 0}, {kRush, 100}, {kSlice, 0}});  // D: speeding up smoothly
        sceneProgram("Under Water", {{kChance, 100}, {kLength, 4}, {kSlice, 2}, {kGrid, 5}, {kOffset, 96}, {kSweep, -65}, {kShuffle, 100}},
            {{kLength, 3}, {kOffset, 112}, {kShuffle, 0}, {kTape, 100}, {kSweep, -40}},  // B: a dark tape stop
            {{kShuffle, 0}, {kSlice, 0}, {kClimb, -1}},  // C: sinking repeats
            {{kSweep, 65}});  // D: coming up for air
        sceneProgram("Build And Drop", {{kChance, 100}, {kSlice, 0}, {kLength, 4}, {kGrid, 5}, {kOffset, 96}, {kRush, 90}, {kSweep, 55}, {kSweepType, 1}},
            {{kLength, 3}, {kOffset, 112}},  // B: shorter
            {{kSlice, 2}, {kRush, 0}, {kRoll, 100}, {kSweep, 75}},  // C: as a roll
            {{kLength, 2}, {kOffset, 120}, {kTape, 100}, {kSweep, 0}, {kRush, 0}});  // D: the last half bar stops

        // textures
        addSceneProgram("Trance Gate",  {0,  50,  5,  2,  100,  0,   0,   0,   100, 0,   30,  0,  0,   1,  4,  2,   0},
            {{kChance, 100}, {kRoll, 0}},                                                  // B: gate all the time
            {{kSlice, 6}, {kRoll, 60}},                                                    // C: faster chops
            {{kChance, 100}, {kGate, 0}, {kTape, 100}, {kGrid, 4}, {kOffset, 56}});        // D: breakdown tape stop
        sceneProgram("Opening Gate", {{kChance, 100}, {kSlice, 4}, {kLength, 3}, {kGrid, 2}, {kOffset, 0}, {kGate, 100}, {kSweep, 60}},
            {{kSlice, 2}},  // B: slower
            {{kLength, 4}, {kGrid, 3}, {kRush, 50}},  // C: two bars, faster and faster
            {{kSweep, -60}});  // D: closing
        addSceneProgram("Reverse Wash", {0,  40,  2,  1,  80,   80,  30,  0,   0,   20,  0,   30, 0,   1,  0,  6,   0},
            {{kChance, 70}},                                                               // B: more often
            {{kReverse, 100}, {kHalf, 70}},                                                // C: all backwards, mostly low
            {{kLength, 2}, {kDecay, 60}, {kMix, 60}});                                     // D: long, fading tails
        sceneProgram("Half Time", {{kChance, 100}, {kSlice, 0}, {kLength, 3}, {kGrid, 2}, {kOffset, 0}, {kShuffle, 100}, {kHalf, 100}},
            {{kSlice, 2}},  // B: smaller pieces
            {{kGrid, 3}, {kOffset, 16}, {kHalf, 50}},  // C: every other bar
            {{kSweep, -35}, {kReverse, 30}});  // D: darker, some backwards

        // glitches
        addSceneProgram("Glitch Storm", {0,  60,  6,  0,  100,  40,  25,  0,   20,  60,  0,   0,  0,   0,  0,  2,   0},
            {{kChance, 30}, {kVary, 30}},                                                  // B: sparser
            {{kChance, 90}, {kReverse, 60}, {kDecay, 40}},                                 // C: nearly constant
            {{kSlice, 5}, {kHalf, 50}, {kRoll, 60}, {kMix, 80}});                          // D: triplets, lower, rolling
        sceneProgram("Full Mangle", {{kChance, 75}, {kSlice, 4}, {kLength, 1}, {kGrid, 0}, {kOffset, 0}, {kShuffle, 30}, {kScratch, 25}, {kTape, 10}, {kGate, 15}, {kReverse, 30}, {kVary, 50}, {kRoll, 25}},
            {{kChance, 40}},  // B: less of it
            {{kClimb, 3}, {kRush, 50}},  // C: and everything climbs
            {{kClimb, -4}, {kSweep, -40}, {kHalf, 30}});  // D: and everything sinks

        // played by hand: Chance is 0, the buttons do it all
        addSceneProgram("Hold To Play", {0,  0,   4,  1,  100,  25,  0,   0,   0,   0,   0,   0,  0,   2,  0,  3,   0},
            {{kSlice, 2}},                                                                 // B: 1/8 repeats
            {{kSlice, 6}, {kReverse, 50}},                                                 // C: 1/32 buzz
            {{kSlice, 3}, {kDecay, 40}});                                                  // D: 1/8T, fading
        sceneProgram("Button Deck", {{kChance, 0}, {kSlice, 4}, {kLength, 3}, {kStopTime, 1}},
            {{kSlice, 2}, {kClimb, 1}, {kSweep, 50}, {kSweepType, 1}},  // B: Stutter climbs and thins out over a bar
            {{kSlice, 0}, {kRush, 100}},  // C: Stutter speeds up
            {{kSlice, 2}, {kClimb, -2}, {kSweep, -50}, {kDecay, 5}});  // D: Stutter sinks
    }

    void loadBank(const SceneBank& bank)
    {
        for (int s = 0; s < kNumScenes; ++s)
            for (int i = 0; i < kNumParams; ++i) scenes_[s][i].store(param(i).toNormalised(bank[(size_t)s][(size_t)i]));
    }

    // Write scene s to the knobs, and tell the host about each one that moved.
    void recallScene(int s)
    {
        bool moved = false;
        recalling_.store(true);
        for (int i : kSceneParams)
        {
            const float v = scenes_[s][i].load();
            if (getNormalised(i) == v) continue;
            setNormalised(i, v);
            notifyHostParameterChanged(i);
            moved = true;
        }
        recalling_.store(false);
        if (moved) requestDisplayUpdate();
    }

    std::vector<SceneBank> programScenes_;               // filled in the constructor, read-only after
    std::atomic<float> scenes_[kNumScenes][kNumParams];   // normalised values; only kSceneParams are used
    std::atomic<int>   scene_{0};
    std::atomic<bool>  recalling_{false};
    int                seenProgram_ = 0;

    // Recompute the next grid and bar lines from beat_, and let any running event fade out.
    void resync(double gridBeats, double offBeats, double barBeats)
    {
        nextGridBeat_ = std::ceil((beat_ - offBeats - 1e-6) / gridBeats) * gridBeats + offBeats;
        nextBarBeat_ = std::ceil((beat_ - 1e-6) / barBeats) * barBeats;
        holdPending_ = false;
        const float f = (float)(0.003 * sr_);
        for (Slot& s : slots_) if (s.active && !s.releasing) release(s, f);
    }

    void onBar(long long bar, int patN)
    {
        if (patN == 0)
        {
            seedRing_[bar & 15] = patRng_.s;          // remember where each bar's dice began
            lockActive_ = false;
            return;
        }
        if (!lockActive_ || patN != lockN_)
        {
            // freeze the last patN complete bars (or restart the cycle if the length changed)
            if (!lockActive_) lockSeed_ = seedRing_[(bar - patN) & 15];
            lockActive_ = true; lockN_ = patN; lockBar_ = bar;
            patRng_.s = lockSeed_;
            return;
        }
        long long k = (bar - lockBar_) % patN;
        if (k < 0) k += patN;
        if (k == 0) patRng_.s = lockSeed_;
    }

    // Tell the panel what is playing, in 20 steps, and only when it changes.
    void showNow()
    {
        const Slot& s = slots_[cur_];
        const bool on = s.active && !s.releasing;
        const int now = !on ? 0 : (s.type == kTypeSpinUp ? kTypeTape : s.type) + 1;
        const double len = s.type == kTypeTape || s.type == kTypeSpinUp ? s.tapeLen : s.shapeSamps;
        const int ride = !on ? 0 : (int)(20.0 * std::fmin(1.0, (double)s.t / std::fmax(1.0, len)));
        if (now != shownNow_)   { shownNow_ = now;   set(kNow, (float)now);           notifyHostParameterChanged(kNow); }
        if (ride != shownRide_) { shownRide_ = ride; set(kRide, (float)ride * 0.05f); notifyHostParameterChanged(kRide); }
    }

    void release(Slot& s, float fade)
    {
        s.releasing = true;
        s.evStep = -1.0f / (fade > 1.0f ? fade : 1.0f);
    }

    void startEvent(int offset, int type, double sliceBeats, double lenBeats, int move, bool half, bool roll,
                    double spb, float fade, float decayMul, Rng* rng, uint32_t seed)
    {
        Slot& old = slots_[cur_];
        if (old.active && !old.releasing) release(old, fade);
        cur_ ^= 1;
        Slot& s = slots_[cur_];
        s = Slot();
        const bool hold = move >= 0;
        s.active = true; s.hold = hold; s.type = type;
        s.move = move; s.full = move > 0 || type == kTypeSpinUp;
        s.startBeat = beat_; s.lengthBeats = lenBeats; s.endBeat = beat_ + lenBeats;
        s.ev = 0.0f; s.fade = fade; s.evStep = 1.0f / fade;
        s.half = half; s.roll = roll; s.rng = rng; s.decayMul = decayMul;
        s.sliceSamps = sliceBeats * spb;
        if (s.sliceSamps < 4.0 * fade) s.sliceSamps = 4.0 * fade;
        s.minRep = std::fmax(kMinRepBeats * spb, 4.0 * fade);
        s.capTarget = (int)std::fmin(std::ceil(s.sliceSamps) + 2.0, (double)capMax_);
        s.repIndex = 0; s.repStart = 0.0;
        s.dice.s = seed == 0 ? 1u : seed;
        s.startAbs = writeAbs_;
        s.srcLen = s.sliceSamps;
        s.shapeSamps = (hold ? shapeBeats_ : lenBeats) * spb;
        if (type == kTypeScratch)
        {
            // each push and each pull lasts one Slice, so a whole movement is two
            s.sliceSamps = std::fmax(mpc::clamp(sliceBeats * 2.0, 0.25, 1.0) * spb, 4.0 * fade);
            if (!hold && lenBeats >= 2.0)                     // half a bar or more ends with the record thrown back
            {
                s.spinLen = std::fmin(1.0, lenBeats * 0.5) * spb;
                s.spinFrom = lenBeats * spb - s.spinLen;
            }
        }
        else if (type == kTypeReverse || type == kTypeHalf)
        {
            // a bar at a time, or as much of one as the ring can hold: playing backwards falls behind twice as fast
            s.sliceSamps = barBeats_ * spb;
            while (s.sliceSamps * 2.0 > (double)(ringLen_ - 64)) s.sliceSamps *= 0.5;
        }
        startSweep(s);
        beginRep(s);
        if (type == kTypeTape)
        {
            // the read head lags by up to half the event: keep it inside the ring
            s.tapeLen = std::fmin((hold ? stopBeats_ : lenBeats) * spb, 2.0 * (ringLen_ - 16));
            s.readAbs = (double)writeAbs_;
        }
        else if (type == kTypeSpinUp) s.tapeLen = std::fmax(1.0, lenBeats * spb);
        WIPEOUT_EVENT_HOOK(offset, type, sliceBeats, half, roll, hold);
        (void)offset;
    }

    // Set up repetition s.repIndex starting at s.repStart.
    void beginRep(Slot& s)
    {
        int level = 0;
        if (s.roll && !s.hold)
        {
            const double q = (beat_ - s.startBeat) / s.lengthBeats;
            level = q < 1.0 / 3.0 - 1e-6 ? 0 : (q < 2.0 / 3.0 - 1e-6 ? 1 : 2);
            while (level > 0 && s.sliceSamps / (double)(1 << level) < s.minRep) --level;
        }
        s.repLen = s.sliceSamps / (double)(1 << level);
        const bool pureMove = s.move > 0;                     // the buttons other than Stutter do only their own thing
        if (rush_ != 0.0f && !pureMove && s.type != kTypeTape && s.type != kTypeSpinUp)
        {
            // up to three octaves of speed: a 1/8 slice ends as 1/64s (or starts as them)
            const double q = mpc::clamp(s.repStart / s.shapeSamps, 0.0, 1.0);
            s.repLen = std::fmax(std::fmin(s.minRep, s.repLen), s.repLen * std::exp2(-3.0 * (rush_ > 0.0f ? rush_ * q : -rush_ * (1.0 - q))));
        }
        const double onLen = s.type == kTypeGate ? s.repLen * 0.5 : s.repLen;
        s.repFade = (float)std::fmax(1.0, std::fmin((double)s.fade, onLen * 0.25));
        if (s.type == kTypeRepeat)
        {
            const float r = s.rng->next();          // always drawn, so a locked pattern stays in step
            s.repRev = s.repIndex >= 1 && r < revChance_;
            s.rate = s.half ? 0.5 : 1.0;
            if (climb_ != 0.0f && s.repIndex > 0)
                s.rate *= std::exp2((double)mpc::clamp(climb_ * (float)s.repIndex, -kMaxClimb, kMaxClimb) / 12.0);
            // Rush the other way: early repeats can be longer than what has been recorded so far
            if (s.repStart < s.repLen) { s.repRev = false; s.rate = std::fmin(s.rate, 1.0 + s.repStart / s.repLen); }
        }
        else s.repRev = false;
        if (s.type == kTypeShuffle) pickPiece(s, pureMove);
        else if (s.type == kTypeScratch) pickGesture(s);
        else if (s.type == kTypeReverse || s.type == kTypeHalf) s.srcAbs = writeAbs_;
        s.repGain = s.repIndex == 0 ? 1.0f : s.repGain * s.decayMul;
    }

    // Shuffle: the next piece comes from 1 slice to 1 bar back, on the slice grid. A third of the time it carries on
    // from the piece before, and on a beat half of the picks are whole beats back, so kicks and snares keep their feel.
    void pickPiece(Slot& s, bool pureMove)
    {
        const float rKeep = s.dice.next(), rPick = s.dice.next(), rBeat = s.dice.next(), rRev = s.dice.next();
        const double slice = s.sliceSamps;
        const double base = (double)s.startAbs + std::floor(s.repStart / slice + 1e-6) * slice;
        const double sliceBeats = slice / spb_;
        int most = (int)(std::fmin(barBeats_ * spb_, (double)ringLen_ * 0.5) / slice + 1e-6) - 1;
        most = std::min(most, (int)((base - (double)histStart_) / slice + 1e-6));
        if (most < 1) s.lag = 0;                              // the song has only just begun: play it as it is
        else if (s.lag < 1 || s.lag > most || rKeep >= 0.33f)
        {
            const int before = s.lag;
            const double perBeat = 1.0 / sliceBeats, at = s.startBeat + s.repStart / spb_;
            const int whole = (int)std::lround(perBeat);
            const bool onBeat = std::fabs(at - std::round(at)) < 0.01 && std::fabs(perBeat - whole) < 0.01 && whole >= 1 && most >= whole;
            if (onBeat && rBeat < 0.5f) s.lag = whole * (1 + std::min((int)(rPick * (float)(most / whole)), most / whole - 1));
            else s.lag = 1 + std::min((int)(rPick * (float)most), most - 1);
            if (s.lag == before && most > 1) s.lag = s.lag % most + 1;
        }
        s.srcAbs = std::llround(base - (double)s.lag * slice);
        s.rate = s.half && s.lag > 0 ? 0.5 : 1.0;
        s.repRev = s.lag > 0 && !pureMove && rRev < revChance_;
    }

    // Scratch: the record is the last beat that has played (its hit is at srcAbs); every movement starts from there.
    void pickGesture(Slot& s)
    {
        const float r = s.dice.next();
        s.gesture = s.repIndex == 0 || r < 0.4f ? 0 : (r < 0.6f ? 1 : (r < 0.8f ? 2 : 3));
        if (s.repIndex == 0 || writeAbs_ - s.srcAbs > (long long)(ringLen_ / 2))     // held for seconds: a newer beat
        {
            const double back = beat_ - std::floor(beat_ - 0.5 + 1e-6);
            s.srcAbs = std::max(histStart_, writeAbs_ - std::llround(back * spb_));
        }
    }

    void startSweep(Slot& s)
    {
        s.sweeping = sweep_ != 0.0f && s.move <= 0 && s.type != kTypeSpinUp;
        if (!s.sweeping) return;
        const float d = std::fabs(sweep_);
        s.sweepHigh = sweepHigh_;
        const float open = sweepHigh_ ? 20.0f : std::fmin(18000.0f, 0.42f * (float)sr_);
        const float shut = sweepHigh_ ? 20.0f * std::exp2(7.3f * d) : open * std::exp2(-7.0f * d);
        const bool rising = sweep_ > 0.0f;                    // + the cutoff goes up over the event, - it goes down
        s.sweepA = rising ? std::fmin(open, shut) : std::fmax(open, shut);
        s.sweepRatio = std::log2((rising ? std::fmax(open, shut) : std::fmin(open, shut)) / s.sweepA);
        for (auto& f : s.filt) { f.setSampleRate(sr_); f.reset(); }
    }

    inline float readCap(const std::vector<float>& b, double pos, int len) const
    {
        if (len <= 0) return 0.0f;
        if (pos < 0.0) pos = 0.0;
        const double maxPos = (double)(len - 1);
        if (pos > maxPos) pos = maxPos;
        const int i0 = (int)pos;
        const int i1 = i0 + 1 < len ? i0 + 1 : i0;
        const float fr = (float)(pos - (double)i0);
        return b[(size_t)i0] + (b[(size_t)i1] - b[(size_t)i0]) * fr;
    }

    inline float readRing(const std::vector<float>& b, double absPos) const
    {
        const long long a0 = (long long)absPos;
        const float fr = (float)(absPos - (double)a0);
        const int i0 = (int)(a0 % ringLen_);
        const int i1 = i0 + 1 < ringLen_ ? i0 + 1 : 0;
        return b[(size_t)i0] + (b[(size_t)i1] - b[(size_t)i0]) * fr;
    }

    void runSlot(int si, float inL, float inR, int offset, float& wetL, float& wetR, float& evSum)
    {
        Slot& s = slots_[si];
        (void)offset;

        // event envelope against the dry signal
        s.ev += s.evStep;
        if (s.ev >= 1.0f) { s.ev = 1.0f; s.evStep = 0.0f; }
        if (s.ev <= 0.0f && s.releasing) { s.active = false; return; }
        const float ev = smoothstep01(s.ev);

        float yL = 0.0f, yR = 0.0f;
        if (s.type == kTypeTape)
        {
            const double v = std::fmax(0.0, 1.0 - (double)s.t / s.tapeLen);
            const float g = smoothstep01((float)v * 5.0f);
            yL = readRing(ring_[0], s.readAbs) * g;
            yR = readRing(ring_[1], s.readAbs) * g;
            s.readAbs += v;
        }
        else if (s.type == kTypeSpinUp)
        {
            // from a standstill, a little too fast, and level with the song at the end: never ahead of it on the way
            const double u = std::fmin(1.0, (double)s.t / s.tapeLen);
            const double x = u >= 1.0 ? (double)writeAbs_ : std::fmin((double)writeAbs_, (double)s.startAbs + s.tapeLen * u * u * (2.0 - u));
            const float g = smoothstep01((float)(u * (4.0 - 3.0 * u)) * 5.0f);
            yL = readRing(ring_[0], x) * g;
            yR = readRing(ring_[1], x) * g;
        }
        else if (s.type >= kTypeShuffle) runFromRing(s, offset, yL, yR);
        else
        {
            // capture the first slice into this slot's own buffer (it plays through as it is captured)
            if (s.type == kTypeRepeat && s.capLen < s.capTarget)
            {
                cap_[si][0][(size_t)s.capLen] = inL;
                cap_[si][1][(size_t)s.capLen] = inR;
                ++s.capLen;
            }
            while ((double)s.t - s.repStart >= s.repLen)
            {
                s.repStart += s.repLen;
                s.repT0 = s.t;
                ++s.repIndex;
                beginRep(s);
                WIPEOUT_REP_HOOK(offset, s.repIndex, s.repRev, s.repLen);
            }
            const double p = (double)(s.t - s.repT0);
            const float f = s.repFade;
            const float pf = (float)p;
            if (s.type == kTypeRepeat)
            {
                double pos = p * s.rate;
                const double used = std::fmin(s.repLen * s.rate, s.srcLen);     // a repeat pitched up is over sooner
                const double left = used - pos;
                if (s.repRev) pos = used - 1.0 - pos;
                float win = 1.0f;
                if (s.repIndex > 0 && pf < f) win = smoothstep01(pf / f);
                const float rem = (float)(s.repStart + s.repLen - (double)s.t);
                if (rem < f) win *= smoothstep01(rem / f);
                if (used < s.repLen * s.rate) win *= left <= 0.0 ? 0.0f : smoothstep01((float)(left / s.rate) / f);
                win *= s.repGain;
                yL = readCap(cap_[si][0], pos, s.capLen) * win;
                yR = readCap(cap_[si][1], pos, s.capLen) * win;
            }
            else // Gate
            {
                const float on = (float)(s.repLen * 0.5);
                float win = 0.0f;
                if (pf < on)
                {
                    win = 1.0f;
                    if (s.repIndex > 0 && pf < f) win = smoothstep01(pf / f);
                    if (on - pf < f) win *= smoothstep01((on - pf) / f);
                }
                win *= s.repGain;
                yL = inL * win;
                yR = inR * win;
            }
        }
        if (s.sweeping)
        {
            if (s.t % kSweepEvery == 0)
            {
                const float hz = s.sweepA * std::exp2(s.sweepRatio * (float)std::fmin(1.0, (double)s.t / s.shapeSamps));
                s.filt[0].set(hz, 0.45f); s.filt[1].set(hz, 0.45f);
            }
            const auto mode = s.sweepHigh ? mpc::dsp::SVF::Mode::Highpass : mpc::dsp::SVF::Mode::Lowpass;
            yL = s.filt[0].process(yL, mode);
            yR = s.filt[1].process(yR, mode);
        }
        ++s.t;
        wetL += yL * ev;
        wetR += yR * ev;
        evSum += ev;
    }

    // Shuffle, Scratch, and the Reverse and Half Speed buttons: pieces of the history ring.
    void runFromRing(Slot& s, int offset, float& yL, float& yR)
    {
        double x = 0.0;
        float win = 1.0f;
        if ((double)s.t >= s.spinFrom)
        {
            // the spin-back: thrown at four times speed from where the song is now, slowing to a stop
            if (s.spinAbs < 0) s.spinAbs = writeAbs_;
            const double k = (double)s.t - s.spinFrom, u = std::fmin(1.0, k / s.spinLen);
            x = (double)s.spinAbs - 4.0 * s.spinLen * (u - 0.5 * u * u);
            win = smoothstep01((float)k / s.repFade) * smoothstep01((float)(1.0 - u) * 5.0f);
        }
        else
        {
            while ((double)s.t - s.repStart >= s.repLen)
            {
                s.repStart += s.repLen;
                s.repT0 = s.t;
                ++s.repIndex;
                beginRep(s);
                WIPEOUT_REP_HOOK(offset, s.repIndex, s.repRev, s.repLen);
            }
            (void)offset;
            const double p = (double)(s.t - s.repT0);
            const float f = s.repFade;
            double rem = std::fmin(s.repStart + s.repLen, s.spinFrom) - (double)s.t;
            if (s.type == kTypeScratch)
            {
                // the hand slows into each turn; at the start of a push the record runs at twice its speed
                double ph = p / s.repLen, size = s.repLen * 0.5;
                if (s.gesture == 1) { x = 3.0 * size * ph; rem = std::fmin(rem, 0.5 * s.repLen - p); }     // push, cut the pull
                else
                {
                    if (s.gesture == 2) { ph = 2.0 * ph; if (ph >= 1.0) ph -= 1.0; size *= 0.5; }          // two quick ones
                    x = size * 4.0 * ph * (1.0 - ph);
                    if (s.gesture == 3) x = size - x;                                                      // pull first
                }
                x += (double)s.srcAbs;
            }
            else if (s.type == kTypeReverse) x = (double)s.srcAbs - p;
            else if (s.type == kTypeHalf)    x = (double)s.srcAbs + p * 0.5;
            else x = (double)s.srcAbs + (s.repRev ? s.repLen * s.rate - 1.0 - p * s.rate : p * s.rate);    // Shuffle
            if (s.repIndex > 0 && (float)p < f) win = smoothstep01((float)p / f);
            if (rem < (double)f) win *= rem <= 0.0 ? 0.0f : smoothstep01((float)rem / f);
            win *= s.repGain;
        }
        // never ahead of the song, never before its start, never past the end of the ring
        x = std::fmin(x, (double)writeAbs_);
        if (x < 0.0 || x < (double)(writeAbs_ - ringLen_ + 4)) return;
        yL = readRing(ring_[0], x) * win;
        yR = readRing(ring_[1], x) * win;
    }

    // buffers (allocated in prepare)
    std::vector<float> ring_[2];
    std::vector<float> cap_[2][2];
    int       ringLen_ = 0, capMax_ = 0;
    long long writeAbs_ = 0, histStart_ = 0;
    double    sr_ = 44100.0;

    Slot   slots_[2];
    int    cur_ = 0;

    // clock
    double beat_ = 0.0, nextGridBeat_ = 0.0, nextBarBeat_ = 0.0, holdStartBeat_ = 0.0;
    bool   wasPlaying_ = false, holdPending_ = false, needResync_ = true;
    int    lastGrid_ = -1, lastOffset_ = -1;
    double lastBarBeats_ = -1.0;
    float  envF_ = 0.0f, envRel_ = 0.999f;
    long long quietSamps_ = 0;

    // the buttons
    int  want_ = -1, pendMove_ = -1;
    int  pressed_[kNumMoves] = {};       // 0 = up, otherwise the order they were pressed in
    int  pressCount_ = 0;
    int  shownNow_ = -1, shownRide_ = -1;

    // settings read once per block
    float  climb_ = 0.0f, rush_ = 0.0f, sweep_ = 0.0f;
    bool   sweepHigh_ = false;
    double barBeats_ = 4.0, spb_ = 22050.0, shapeBeats_ = 1.0, stopBeats_ = 1.0;

    // dice
    Rng      patRng_, holdRng_, moveRng_;
    uint32_t seedRing_[16] = {};
    bool     lockActive_ = false;
    int      lockN_ = 0;
    long long lockBar_ = 0;
    uint32_t lockSeed_ = 0;
    float    revChance_ = 0.0f;

    mpc::dsp::LinearRamp out_, mix_;
};

// This macro creates the exported VSTPluginMain entry point. Keep it last.
MPC_PLUGIN_ENTRY(Wipeout)
