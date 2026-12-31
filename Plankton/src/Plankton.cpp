// Plankton - a granular texture engine for live input, for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// Plankton keeps the last few seconds of the track in a stereo ring buffer and plays it back as a
// cloud of tiny overlapping grains: each grain is a short, windowed slice read from somewhere back in
// the buffer, at its own pitch, direction and place in the stereo field. Freeze stops the buffer
// recording, so the cloud plays from that captured moment for as long as you like; Drift keeps a frozen
// cloud wandering so it never sits still.
//
// SIGNAL FLOW
//
//   in L/R -+------------------------------------------------------------------------ dry ---+
//           |                                                                                |
//           +-> (+ Feedback x the cloud, DC-blocked, level-guarded) -> soft ceiling ->       |
//               x release fade-in -> RING BUFFER (stereo, >= 6 s; Freeze / Catch stop        |
//               writing)                                                                     |
//                   |                                                                        |
//                   +-> GRAIN SCHEDULER: Density grains per second (with +-20 % timing       |
//                   |   jitter), or one grain per Division locked to the song when Sync is on |
//                   |   (free-running at the song tempo while the transport is stopped)      |
//                   |                                                                        |
//                   +-> up to 48 GRAINS, each: start = Position + Spray x random + Drift     |
//                       back from the write head; pitch = Pitch + Scatter x random (snapped  |
//                       to octaves / fifths / a pentatonic scale) + Drift; reversed with     |
//                       probability Reverse; window from Shape (Hann -> flat-top -> struck); |
//                       4-point Hermite read; panned by Spread                               |
//                           |                                                                |
//                           +-> x density normalisation -> SMEAR (6 allpasses per side) ->   |
//                               TONE (low-pass left of centre, high-pass right) -- wet ------+-> Mix -> Output
//                                                                                                 -> soft ceiling
//
// CLICK-FREE FREEZE: the buffer's write head is a seam (newest sample next to the oldest). While live,
// grains are kept a few ms behind the head and well clear of the oldest material. On Freeze, the
// newest and oldest 8 ms either side of the seam are faded to silence in place, so a grain that runs
// into the seam fades through a short dip instead of a jump. On release, writing resumes with an 8 ms
// fade-in from the faded seam, and frozen grains never read the oldest 0.6 s (the part the writer
// reaches first), so nothing a grain is playing gets overwritten underneath it.
//
// NEW IN 1.2 (all off by default): SCAN moves the reading point through the sound at its own speed; CHORD deals the
// grains out over the notes of a chord; HITS listens for the start of a hit and lines up a burst of grains that replay
// it; SHUFFLE (with Sync) turns the grains into beat slices of the last bar and swaps them; GLOW gives each grain its
// own band-pass; BLOOM (hold) thickens, spreads and lifts the cloud; QUALITY Clean reads pitched-up grains from
// octave-by-octave band-limited copies of the buffer (PlanktonParts.h).
//
// CPU: grains are rendered grain by grain over the block (state stays in registers); per grain-sample
// one window-table lookup, two 4-point Hermite reads (stereo, interleaved buffer) and a 2x2 pan
// matrix. pow/exp/cos run once per grain at its birth, coefficients once per block. Window shapes are
// tables, blended into one table only when Shape moves. At most 48 grains sound at once; extra
// triggers are skipped (nothing is cut off), so extreme settings thin out rather than overload.

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/svf.h"
#include "dsp/tempo.h"
#include "dsp/noise.h"
#include "PlanktonParts.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Test hooks (tests/planktontest.cpp defines these to log what the scheduler does).
#ifndef PLANKTON_GRAIN_HOOK
#define PLANKTON_GRAIN_HOOK(offset, lag, rate, reversed, len) ((void)0)
#endif

using namespace mpc::dsp;

namespace plankton {

constexpr int   kPool = 48;               // grain slots: the most grains that can sound at once
constexpr int   kWinLen = 1024;           // window table length (plus one guard point)
constexpr float kBufSec = 12.0f;          // at least this much history in the ring buffer (Tail reaches far back)
constexpr float kMaxReadSec = 2.0f;       // a grain never reads more than this much material (pitch x size)
constexpr float kSeamSec = 0.008f;        // fade either side of the write head on Freeze, and fade-in on release
constexpr float kFrozenGuardSec = 0.6f;   // while frozen, the oldest 0.6 s is never read (see the header)
constexpr float kDriftPosMs = 750.0f;     // Drift 100 %: position wanders up to 750 ms further back
constexpr float kDriftPitchSt = 1.0f;     // Drift 100 %: pitch wanders up to +-1 semitone
constexpr float kFreeJitter = 0.2f;       // free-running grains: +-20 % timing jitter
constexpr int   kMaxTriggersPerBlock = 96;
constexpr float kTailRelDb = -20.0f;      // Tail: the input counts as "playing" while within 20 dB of its recent peak...
constexpr float kTailFloor = 0.0018f;     // ...and above -55 dBFS
constexpr float kTailFollowSec = 0.05f;   // level follower release
constexpr float kTailPeakSec = 1.5f;      // how fast the recent peak forgets
constexpr float kTailGapSec = 0.05f;      // a quiet gap longer than this starts a new "thing you played"
constexpr float kTailWindowSec = 1.0f;    // tail grains come from (at most) the last second of it
constexpr int   kEnvShift = 6;            // the loudness map keeps one peak per 64 frames of input
constexpr int   kTailTries = 4;           // a Tail grain takes the loudest of this many random spots
constexpr float kFbMax = 0.92f;           // feedback at 100 %
constexpr float kFbCeiling = 0.45f;       // cloud peak above which the feedback guard eases off

// Pitch snap for Scatter. Internal names carry the kSn prefix so they never collide with parameters.
enum SnapChoice { kSnFree = 0, kSnOctave, kSnFifth, kSnScale };
static const float kOctaveSet[] = {-24, -12, 0, 12, 24};
static const float kFifthSet[]  = {-24, -19, -12, -7, 0, 7, 12, 19, 24};
static const float kScaleSet[]  = {-24, -22, -19, -17, -15, -12, -10, -7, -5, -3, 0,
                                   3, 5, 7, 10, 12, 15, 17, 19, 22, 24};   // minor pentatonic, +-2 oct

// Drift periods when Sync is on (beats), slowest first, and their names.
static const float kDriftSyncBeats[] = {32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 1.0f, 0.5f, 0.25f};
static const char* const kDriftSyncNames[] = {"8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16"};
constexpr int kNumDriftSync = 8;
// Scan Length when Sync is on.
static const float kScanSyncBeats[] = {0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
static const char* const kScanSyncNames[] = {"1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars"};
constexpr int kNumScanSync = 6;
constexpr int kMaxPending = 160;
constexpr float kGlowMost = 0.85f;        // Glow 100 %: a little of the plain grain stays, so a colour that finds nothing isn't silent
constexpr int kSwarmLevels = 5, kSwarmPhases = 6;      // the panel's film strip: brightness x movement

// Smear: allpass lengths in ms per side (mutually prime-ish), so a cloud can melt into a wash.
static const float kSmearMsL[6] = {3.1f, 7.3f, 13.7f, 23.3f, 41.9f, 67.1f};
static const float kSmearMsR[6] = {3.7f, 8.1f, 14.9f, 25.7f, 44.3f, 71.9f};

inline float smoothstep01(float x)
{
    const float t = mpc::clamp(x, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Bend above 0.8 smoothly toward 1.0: used on the output and on what is written into the buffer.
inline float ceiling(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.8f) return x;
    const float y = 0.8f + 0.2f * fastTanh((a - 0.8f) * 5.0f);
    return x < 0.0f ? -y : y;
}

// Integer hash -> [-1, 1]: Drift's random targets, so a synced drift repeats with the song.
inline float hashBipolar(int64_t seg, uint32_t salt)
{
    uint32_t x = (uint32_t)(seg * 0x9E3779B1LL) ^ (salt * 0x85EBCA77u);
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return (float)(x >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

// 4-point, 3rd-order Hermite interpolation.
inline float hermite(float xm1, float x0, float x1, float x2, float f)
{
    const float c = (x1 - xm1) * 0.5f;
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f;
    const float b = w + a;
    return ((a * f - b) * f + c) * f + x0;
}

struct Allpass
{
    std::vector<float> buf;
    int len = 1, pos = 0;
    void allocate(int n) { len = std::max(1, n); buf.assign((size_t)len, 0.0f); pos = 0; }
    void clear() { std::fill(buf.begin(), buf.end(), 0.0f); pos = 0; }
    float process(float x, float g)
    {
        const float d = buf[(size_t)pos];
        const float v = x - g * d;
        buf[(size_t)pos] = v;
        if (++pos >= len) pos = 0;
        return d + g * v;
    }
};

struct Grain
{
    bool   active = false;
    double pos = 0.0;          // read position in the buffer (frames), kept positive, wrapped by mask
    float  inc = 1.0f;         // frames per sample: +rate forward, -rate reversed
    float  wph = 0.0f;         // window phase, 0..kWinLen
    float  winc = 1.0f;        // window phase per sample
    float  dinc = 0.0f;        // Glide: how much inc changes per sample
    float  mLL = 1, mRL = 0, mLR = 0, mRR = 1;   // pan matrix: outL = mLL*l + mRL*r, outR = mLR*l + mRR*r
    int    life = -1;          // samples until a forced stop (-1: none). Set on Freeze for grains that
                               // would run through the seam; they stop where the faded seam is silent.
    // 1.2: only used (and only cost anything) when Shuffle, Glow or Clean made this grain
    bool   special = false;
    bool   slice = false;      // a beat slice: held at full level, with a quick fade at each end
    float  fade = 1.0f;        // slice: fades, in window phase
    int    level = 0;          // Clean: which copy of the buffer it reads (0 = the buffer itself)
    float  glow = 0.0f, a1 = 0, a2 = 0, a3 = 0, k = 1;   // Glow: a band-pass of its own
    float  s1l = 0, s2l = 0, s1r = 0, s2r = 0;
};

// A grain with its own idea of where to read: a Hits burst or a Shuffle slice.
struct Special
{
    double  lag = 0.0;         // where the grain starts reading, frames back
    float   len = 0.0f;
    bool    slice = false;
};
// One that is due later.
struct Pending { int64_t at = 0, src = 0; float gain = 1.0f, len = 0.0f; bool slice = false; };

} // namespace plankton

using namespace plankton;

class Plankton : public mpc::Plugin
{
public:
    // Parameter order and ids are permanent once users have projects: append new ones at the end.
    enum Params
    {
        kOutput = 0,
        kMix, kFreeze, kCatch,
        kSize, kDensity, kPosition, kSpray,
        kPitch, kScatter, kSnap, kReverse,
        kShape, kSpread,
        kDrift, kDriftRate,
        kFeedback, kSmear, kTone,
        kSync, kDivision,
        // appended after the first install: keep it last
        kLinger,
        kTail,
        // 1.2
        kScan,         // a playhead that travels through the sound at its own speed
        kScanSpeed,    // %, 100 = as recorded, 0 = still, below 0 = backwards (the pitch stays)
        kScanLength,   // how much of the sound it travels before starting again
        kChord,        // deal the grains out across a chord
        kOrder,        // Random / Up / Down
        kOctaves,      // spread the chord over 1-3 octaves
        kHits,         // every hit you play throws off a burst: Off / Scatter / Bounce / Slow
        kHitGrains, kHitLength, kHitSense,
        kCloud,        // %, level of the ordinary grains (0 = only the hits)
        kShuffle,      // %, Sync: grains become beat slices of the last bar, swapped this often
        kGlow,         // %, a resonant filter of its own on every grain
        kGlowTone,     // Hz, around here
        kBloom,        // hold button: the cloud thickens, spreads and climbs
        kBloomTime, kBloomRise,
        kQuality,      // Normal (1.0) / Clean: no fold-back on grains pitched up
        kSwarm,        // display: the glowing swarm on the panel
        // 1.3
        kAnswer,       // wait until you stop, then play the phrase back as grains: Off / Now / Beat / Bar
        kGap,          // ms of quiet that end a phrase
        kRepeats,      // %, how much of the answer is left each time round
        kTrade,        // %, how far the answer ducks while you play
        kListen,       // %, how readily it decides you have stopped
        kKey, kScale,  // what the chords, Pitch, Scatter, Glide and Glow keep to
        kProg, kProgLen,          // the cloud moves through a progression
        kGlowRing, kGlowHold,     // how long the glow filters ring; how many grains share one colour
        kGlide, kGlideDepth, kGlideTime,   // the whole cloud slides
        kTurn, kHeard, // displays: whose turn it is, and the note it hears
        kNumParams
    };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Plankton";
        i.vendor = "Groundswell";
        i.uniqueId = MPC_FOURCC('G', '3', 'D', 'd');   // == "uid" in plugin.json. Never change.
        i.version = 1300;   // 1.3.0.0
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.tailSamples = 0;   // unknown: Freeze is endless
        return i;
    }

    Plankton() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        // Parameter 0: the host nudges it on every load, which is harmless for a level.
        addParam(floatParam ("output",   "Output", -24.0f, 6.0f, 0.0f, "dB", 1));
        // Dry / cloud balance (equal power).
        addParam(floatParam ("mix",      "Mix", 0.0f, 100.0f, 50.0f, "%", 0));
        // Stop recording: the cloud plays from the captured moment until Freeze goes off. A toggle.
        addParam(boolParam  ("freeze",   "Freeze", false));
        // The same, but held: frozen only while Catch is on (on screen it springs back when you let go).
        auto hold = [this](const char* id, const char* name) { Param b = boolParam(id, name, false); b.saved = false; addParam(b); };
        hold("catch", "Catch");
        // Grain length.
        addParam(logParam   ("size",     "Size", 5.0f, 500.0f, 90.0f, "", 0));        // text from formatValue
        // Grains per second (free mode; Sync uses Division instead).
        addParam(logParam   ("density",  "Density", 1.0f, 200.0f, 16.0f, "/s", 1));
        // How far back in the buffer the grains play from (the delay at each grain's centre).
        addParam(floatParam ("position", "Position", 0.0f, 3000.0f, 150.0f, "", 0, 0.4f)); // text from formatValue
        // Random extra distance back, per grain.
        addParam(floatParam ("spray",    "Spray", 0.0f, 1000.0f, 80.0f, "", 0, 0.4f));      // text from formatValue
        // Transposition of every grain.
        addParam(floatParam ("pitch",    "Pitch", -24.0f, 24.0f, 0.0f, "st", 1));
        // Random transposition per grain, up to this many semitones either way...
        addParam(floatParam ("scatter",  "Scatter", 0.0f, 24.0f, 0.0f, "st", 1));
        // ...free, or snapped to octaves, fifths and octaves, or a minor pentatonic scale.
        addParam(choiceParam("snap",     "Snap", {"Free", "Oct", "5th", "Scale"}, kSnFree));
        // Chance that a grain plays backwards.
        addParam(floatParam ("reverse",  "Reverse", 0.0f, 100.0f, 0.0f, "%", 0));
        // Grain window: 0 smooth (Hann), 50 flat-topped, 100 struck (sharp attack, decaying).
        addParam(floatParam ("shape",    "Shape", 0.0f, 100.0f, 20.0f, "%", 0));
        // Random stereo placement per grain.
        addParam(floatParam ("spread",   "Spread", 0.0f, 100.0f, 60.0f, "%", 0));
        // Slow wander of position (further back) and pitch, so a frozen cloud keeps evolving.
        addParam(floatParam ("drift",    "Drift", 0.0f, 100.0f, 20.0f, "%", 0));
        // How fast Drift wanders: Hz free, or a musical period when Sync is on.
        addParam(logParam   ("driftrate","Drift Rate", 0.05f, 4.0f, 0.25f, "", 2));  // text from formatValue
        // The cloud written back into the buffer: growing, smearing textures (guarded, never runs away).
        addParam(floatParam ("feedback", "Feedback", 0.0f, 100.0f, 0.0f, "%", 0));
        // Allpass blur after the grains: 0 crisp, 100 a wash.
        addParam(floatParam ("smear",    "Smear", 0.0f, 100.0f, 25.0f, "%", 0));
        // Left of centre darker (low-pass down to 300 Hz), right thinner (high-pass up to 2 kHz).
        addParam(floatParam ("tone",     "Tone", -100.0f, 100.0f, 0.0f, "", 0));     // text from formatValue
        // Lock grain triggers and Drift to the song (free at the song tempo while stopped).
        addParam(boolParam  ("sync",     "Sync", false));
        // One grain per Division when Sync is on.
        addParam(choiceParam("division", "Division", divisionNames(), kDivisionSixteenth));
        // Release for Freeze and Catch: after you let go, the caught cloud keeps playing for this long and
        // gives way to the live input grain by grain. 0 = let go at once.
        addParam(floatParam ("linger",   "Linger", 0.0f, 10000.0f, 0.0f, "", 0, 0.4f));    // text from formatValue
        // Automatic tail: when the input goes quiet, the grains keep playing the last thing you played and
        // fade out, reaching -60 dB after this long. Play again and they move to the new sound. 0 = off.
        addParam(floatParam ("tail",     "Tail", 0.0f, 10000.0f, 0.0f, "", 0, 0.4f));      // text from formatValue

        // ----- 1.2 -----
        addParam(boolParam  ("scan",      "Scan", false));
        addParam(floatParam ("scanspeed", "Scan Speed", -200.0f, 200.0f, 25.0f, "", 0));      // text from formatValue
        addParam(logParam   ("scanlen",   "Scan Length", 0.1f, 8.0f, 2.0f, "", 2));           // text from formatValue
        {
            std::vector<std::string> names; for (const ChordDef& c : kChords) names.push_back(c.name);
            addParam(choiceParam("chord", "Chord", names, 0));
        }
        addParam(choiceParam("order",     "Order", {"Rand", "Up", "Down"}, 0));
        addParam(choiceParam("octaves",   "Octaves", {"1", "2", "3"}, 0));
        addParam(choiceParam("hits",      "Hits", {"Off", "Scatter", "Bounce", "Slow"}, 0));
        addParam(intParam   ("hitgrains", "Hit Grains", 2, 24, 8, ""));
        addParam(logParam   ("hitlen",    "Hit Length", 50.0f, 2000.0f, 500.0f, "", 0));      // text from formatValue
        addParam(floatParam ("hitsense",  "Hit Sense", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam ("cloud",     "Cloud", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(floatParam ("shuffle",   "Shuffle", 0.0f, 100.0f, 0.0f, "", 0));       // text from formatValue
        addParam(floatParam ("glow",      "Glow", 0.0f, 100.0f, 0.0f, "", 0));             // text from formatValue
        addParam(logParam   ("glowtone",  "Glow Tone", 200.0f, 6000.0f, 1400.0f, "Hz", 0));
        hold("bloom", "Bloom");
        addParam(choiceParam("bloomtime", "Bloom Time", {"Instant", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars"}, 3));
        addParam(intParam   ("bloomrise", "Bloom Rise", -24, 24, 12, "st"));
        addParam(choiceParam("quality",   "Quality", {"Normal", "Clean"}, 0));
        {
            Param m = floatParam("swarm", "Swarm", 0.0f, 1.0f, 0.0f, "", 2);
            m.automatable = false; m.saved = false;
            addParam(m);
        }

        // ----- 1.3 -----
        const std::vector<std::string> notes = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        auto names = [](auto& table) { std::vector<std::string> v; for (const auto& t : table) v.push_back(t.name); return v; };
        addParam(choiceParam("answer",    "Answer", {"Off", "Now", "Beat", "Bar"}, 0));
        addParam(logParam   ("gap",       "Gap", 40.0f, 1500.0f, 220.0f, "", 0));             // text from formatValue
        addParam(floatParam ("repeats",   "Repeats", 0.0f, 100.0f, 40.0f, "%", 0));
        addParam(floatParam ("trade",     "Trade", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam ("listen",    "Listen", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(choiceParam("key",       "Key", notes, 0));
        addParam(choiceParam("scale",     "Scale", names(kScales), 0));
        addParam(choiceParam("prog",      "Prog", names(kProgs), 0));
        addParam(choiceParam("proglen",   "Prog Length", {"1/2 Bar", "1 Bar", "2 Bars", "4 Bars"}, 1));
        addParam(floatParam ("glowring",  "Glow Ring", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(intParam   ("glowhold",  "Glow Hold", 1, 12, 1, ""));
        addParam(choiceParam("glide",     "Glide", {"Off", "Down", "Up", "Mixed"}, 0));
        addParam(intParam   ("glidedepth","Glide Depth", 1, 24, 12, "st"));
        addParam(choiceParam("glidetime", "Glide Time", {"1/4", "1/2", "1 Bar", "2 Bars", "4 Bars", "8 Bars"}, 2));
        {
            Param t = choiceParam("turn", "Turn", {"Idle", "Hear", "Wait", "Talk"}, 0);
            std::vector<std::string> h = {"-"}; h.insert(h.end(), notes.begin(), notes.end());
            Param n = choiceParam("heard", "Heard", h, 0);
            for (Param* d : {&t, &n}) { d->automatable = false; d->saved = false; addParam(*d); }
        }

        if (numParams() != kNumParams) mpc::log("Plankton: parameter count mismatch (%d vs %d)", numParams(), (int)kNumParams);

        auto program = [this](const char* name, std::initializer_list<std::pair<int, float>> overrides)
        {
            std::vector<float> v((size_t)numParams());
            for (int i = 0; i < numParams(); ++i) v[(size_t)i] = param(i).def;
            for (const auto& o : overrides) v[(size_t)o.first] = o.second;
            addProgram(name, std::move(v));
        };
        program("Soft Cloud", {{kTail, 3000}, {kLinger, 1500}, {kSize, 120}, {kDensity, 18}, {kPosition, 150}, {kSpray, 120}, {kShape, 15},
                               {kSpread, 60}, {kDrift, 25}, {kSmear, 35}, {kTone, -15}, {kMix, 50}});
        program("Frozen Pad", {{kTail, 6000}, {kLinger, 4000}, {kSize, 320}, {kDensity, 30}, {kPosition, 400}, {kSpray, 600}, {kShape, 0},
                               {kSpread, 85}, {kDrift, 55}, {kDriftRate, 0.12f}, {kSmear, 70}, {kTone, -20}, {kMix, 75}, {kOutput, 1.5f}});
        program("Shimmer Dust", {{kTail, 5000}, {kLinger, 2500}, {kSize, 90}, {kDensity, 40}, {kPosition, 120}, {kSpray, 300}, {kPitch, 12},
                                 {kScatter, 12}, {kSnap, kSnOctave}, {kShape, 10}, {kSpread, 95}, {kDrift, 20},
                                 {kFeedback, 25}, {kSmear, 55}, {kTone, 15}, {kMix, 45}});
        program("Reverse Swarm", {{kTail, 3000}, {kLinger, 1500}, {kSize, 180}, {kDensity, 26}, {kPosition, 300}, {kSpray, 500}, {kScatter, 0.3f},
                                  {kReverse, 100}, {kShape, 25}, {kSpread, 80}, {kDrift, 30}, {kSmear, 25}, {kMix, 55}});
        program("Rhythmic Grains", {{kLinger, 500}, {kSync, 1}, {kDivision, kDivisionSixteenth}, {kSize, 70}, {kPosition, 250},
                                    {kSpray, 0}, {kScatter, 12}, {kSnap, kSnOctave}, {kReverse, 25}, {kShape, 75},
                                    {kSpread, 50}, {kDrift, 15}, {kDriftRate, 0.5f}, {kSmear, 5}, {kMix, 60}, {kOutput, 2}});
        program("Smear Wash", {{kTail, 8000}, {kLinger, 3000}, {kSize, 300}, {kDensity, 50}, {kPosition, 500}, {kSpray, 800}, {kScatter, 0.2f},
                               {kShape, 0}, {kSpread, 90}, {kDrift, 40}, {kFeedback, 40}, {kSmear, 100}, {kTone, -30}, {kMix, 65}});
        program("Glitch Plankton", {{kSize, 14}, {kDensity, 60}, {kPosition, 80}, {kSpray, 900}, {kScatter, 12},
                                    {kSnap, kSnScale}, {kReverse, 50}, {kShape, 90}, {kSpread, 100}, {kDrift, 0},
                                    {kSmear, 0}, {kMix, 50}, {kOutput, 1}});
        program("Deep Sea", {{kTail, 6000}, {kLinger, 3000}, {kSize, 250}, {kDensity, 22}, {kPosition, 350}, {kSpray, 400}, {kPitch, -12},
                             {kScatter, 7}, {kSnap, kSnFifth}, {kShape, 5}, {kSpread, 70}, {kDrift, 40},
                             {kFeedback, 20}, {kSmear, 60}, {kTone, -60}, {kMix, 60}, {kOutput, 1.5f}});
        // Scan
        program("Slow Motion", {{kScan, 1}, {kScanSpeed, 40}, {kSync, 1}, {kScanLength, 1.4f}, {kDivision, kDivisionSixteenth}, {kSize, 220}, {kPosition, 60},
                                {kSpray, 10}, {kShape, 0}, {kDrift, 0}, {kSpread, 40}, {kSmear, 20}, {kMix, 80}, {kLinger, 1000}, {kOutput, 2}});
        program("Crawl", {{kScan, 1}, {kScanSpeed, 10}, {kScanLength, 2.0f}, {kSize, 160}, {kDensity, 40}, {kPosition, 20}, {kSpray, 30},
                          {kShape, 0}, {kDrift, 0}, {kSpread, 50}, {kSmear, 30}, {kMix, 80}, {kLinger, 3000}, {kTail, 3000}, {kOutput, 1}});
        program("Rewind", {{kScan, 1}, {kScanSpeed, -100}, {kSync, 1}, {kScanLength, 1.6f}, {kDivision, kDivisionSixteenth}, {kSize, 200}, {kPosition, 20},
                           {kSpray, 0}, {kReverse, 100}, {kShape, 30}, {kDrift, 0}, {kSpread, 40}, {kSmear, 10}, {kMix, 65}});
        // Chords
        program("Open Fifths", {{kChord, 2}, {kOctaves, 1}, {kTail, 5000}, {kLinger, 2500}, {kSize, 200}, {kDensity, 32}, {kSpray, 250}, {kShape, 0},
                                {kSpread, 90}, {kDrift, 10}, {kSmear, 60}, {kTone, -20}, {kMix, 60}, {kQuality, 1}});
        program("Minor Haze", {{kChord, 7}, {kTail, 6000}, {kLinger, 3000}, {kSize, 280}, {kDensity, 30}, {kSpray, 300}, {kShape, 0},
                               {kSpread, 90}, {kDrift, 10}, {kSmear, 70}, {kTone, -25}, {kMix, 60}, {kQuality, 1}});
        program("Major Haze", {{kChord, 11}, {kTail, 6000}, {kLinger, 3000}, {kSize, 260}, {kDensity, 32}, {kSpray, 300}, {kShape, 0},
                               {kSpread, 95}, {kDrift, 10}, {kSmear, 65}, {kTone, -10}, {kMix, 60}, {kQuality, 1}});
        program("Arp Cloud", {{kChord, 7}, {kOrder, 1}, {kOctaves, 1}, {kSync, 1}, {kDivision, kDivisionSixteenth}, {kSize, 170}, {kPosition, 60}, {kSpray, 0},
                              {kShape, 80}, {kSpread, 70}, {kDrift, 0}, {kSmear, 15}, {kTail, 2500}, {kMix, 65}, {kQuality, 1}, {kOutput, 2}});
        // Hits
        program("Bounce", {{kHits, 2}, {kHitGrains, 9}, {kHitLength, 900}, {kCloud, 0}, {kSize, 90}, {kShape, 85}, {kSpread, 70}, {kSmear, 5},
                           {kDrift, 0}, {kMix, 55}});
        program("Drum Dust", {{kHits, 1}, {kHitGrains, 14}, {kHitLength, 600}, {kCloud, 0}, {kSize, 45}, {kShape, 80}, {kPitch, 12}, {kScatter, 12},
                              {kSnap, kSnOctave}, {kSpread, 100}, {kSmear, 20}, {kDrift, 0}, {kMix, 50}, {kQuality, 1}});
        program("Slow Drip", {{kHits, 3}, {kHitGrains, 7}, {kHitLength, 1600}, {kCloud, 0}, {kSize, 130}, {kShape, 75}, {kScatter, 7}, {kSnap, kSnFifth},
                              {kSpread, 90}, {kSmear, 35}, {kGlow, 45}, {kGlowTone, 1200}, {kDrift, 0}, {kMix, 55}});
        // Shuffle
        program("Loop Shuffle", {{kSync, 1}, {kDivision, kDivisionEighth}, {kShuffle, 40}, {kSpread, 0}, {kDrift, 0}, {kSmear, 0}, {kMix, 100}});
        program("Slice Chaos", {{kSync, 1}, {kDivision, kDivisionSixteenth}, {kShuffle, 100}, {kReverse, 25}, {kSpread, 50}, {kDrift, 0}, {kSmear, 0}, {kMix, 100}});
        // Glow
        program("Fireflies", {{kGlow, 90}, {kGlowTone, 2200}, {kSize, 110}, {kDensity, 26}, {kSpray, 500}, {kShape, 60}, {kSpread, 100}, {kDrift, 25},
                              {kSmear, 25}, {kTail, 5000}, {kLinger, 2500}, {kMix, 55}});
        program("Glow Worms", {{kGlow, 75}, {kGlowTone, 550}, {kSize, 300}, {kDensity, 24}, {kSpray, 600}, {kShape, 0}, {kSpread, 90}, {kDrift, 45},
                               {kSmear, 60}, {kTail, 7000}, {kLinger, 3000}, {kMix, 65}});
        // Made for the Bloom button
        program("Rising Tide", {{kBloomTime, 5}, {kBloomRise, 12}, {kSize, 140}, {kDensity, 20}, {kSpray, 100}, {kShape, 10}, {kSmear, 30}, {kDrift, 15},
                                {kTail, 3000}, {kMix, 35}, {kQuality, 1}});
        program("Undertow Pull", {{kBloomTime, 3}, {kBloomRise, -12}, {kSize, 180}, {kDensity, 20}, {kSpray, 150}, {kShape, 0}, {kSmear, 45}, {kDrift, 20},
                                  {kTone, -25}, {kTail, 4000}, {kMix, 40}});

        // Answer
        program("Call and Answer", {{kAnswer, 2}, {kRepeats, 45}, {kSize, 110}, {kDensity, 40}, {kSpray, 30}, {kShape, 10}, {kDrift, 0}, {kSmear, 35}, {kSpread, 70}, {kMix, 50}, {kOutput, 2.5f}});
        program("Trading Bars", {{kAnswer, 3}, {kRepeats, 90}, {kTrade, 100}, {kSize, 160}, {kDensity, 34}, {kSpray, 80}, {kShape, 0}, {kDrift, 10}, {kSmear, 50}, {kSpread, 90}, {kMix, 50}, {kOutput, 2.5f}});
        program("Chopped Reply", {{kAnswer, 2}, {kRepeats, 65}, {kSync, 1}, {kDivision, kDivisionSixteenth}, {kShuffle, 75}, {kReverse, 15}, {kSpread, 60}, {kDrift, 0}, {kSmear, 5}, {kMix, 50}, {kOutput, 2.5f}});
        program("Ebb Tide", {{kAnswer, 3}, {kGap, 400}, {kRepeats, 50}, {kScan, 1}, {kScanSpeed, -60}, {kReverse, 100}, {kSize, 220}, {kDensity, 30}, {kSpray, 30}, {kShape, 0},
                              {kDrift, 0}, {kSmear, 55}, {kTone, -15}, {kSpread, 80}, {kMix, 50}, {kOutput, 2.5f}});
        // In key. All in C: set Key and Scale to your song.
        program("One Finger", {{kScale, 1}, {kChord, 8}, {kTail, 5000}, {kLinger, 2500}, {kSize, 240}, {kDensity, 36}, {kSpray, 120}, {kShape, 0}, {kSpread, 90}, {kDrift, 0}, {kSmear, 60},
                                {kMix, 60}, {kQuality, 1}});
        program("Backing Part", {{kScale, 2}, {kProg, 1}, {kChord, 7}, {kAnswer, 3}, {kRepeats, 97}, {kTrade, 85}, {kSize, 260}, {kDensity, 40}, {kSpray, 150}, {kShape, 0}, {kSpread, 90},
                                  {kDrift, 0}, {kSmear, 65}, {kTone, -20}, {kMix, 50}, {kQuality, 1}, {kOutput, 2.5f}});
        program("Arp Changes", {{kScale, 2}, {kProg, 4}, {kChord, 7}, {kOrder, 1}, {kOctaves, 1}, {kSync, 1}, {kDivision, kDivisionSixteenth}, {kSize, 170}, {kPosition, 60}, {kSpray, 0},
                                 {kShape, 80}, {kSpread, 70}, {kDrift, 0}, {kSmear, 15}, {kTail, 2500}, {kMix, 65}, {kQuality, 1}, {kOutput, 2}});
        // Tuned Glow
        program("Riff Machine", {{kGlow, 100}, {kGlowTone, 700}, {kGlowRing, 55}, {kGlowHold, 4}, {kScale, 8}, {kSync, 1}, {kDivision, kDivisionSixteenth}, {kSize, 150}, {kPosition, 60},
                                  {kSpray, 60}, {kShape, 70}, {kSpread, 80}, {kDrift, 0}, {kSmear, 10}, {kTail, 2000}, {kMix, 60}});
        program("Glass Harmonica", {{kGlow, 100}, {kGlowTone, 1300}, {kGlowRing, 95}, {kGlowHold, 9}, {kScale, 7}, {kSize, 420}, {kDensity, 24}, {kSpray, 400}, {kShape, 0}, {kSpread, 95},
                                     {kDrift, 20}, {kSmear, 70}, {kTail, 7000}, {kLinger, 3000}, {kMix, 60}});
        // Glide
        program("Octave Diver", {{kGlide, 1}, {kGlideDepth, 12}, {kGlideTime, 2}, {kSize, 90}, {kDensity, 60}, {kSpray, 60}, {kShape, 5}, {kDrift, 0}, {kSmear, 40}, {kTail, 2500}, {kMix, 55}});
        program("Wandering", {{kGlide, 3}, {kGlideDepth, 12}, {kGlideTime, 2}, {kSize, 140}, {kDensity, 45}, {kSpray, 150}, {kShape, 0}, {kDrift, 10}, {kSmear, 50}, {kSpread, 85},
                               {kTail, 4000}, {kMix, 55}});

        buildBaseWindows();
        rebuildWindow(get(kShape) * 0.01f);
    }

    // ----- lifecycle ------------------------------------------------------------------------------
    void prepare(double sampleRate, int maxBlockSize) override
    {
        sr_ = (float)mpc::clamp(sampleRate, 8000.0, 192000.0);
        maxBlock_ = std::max(32, std::min(maxBlockSize, 8192));
        // Ring buffer: a power of two, at least kBufSec of history plus a block.
        int n = 1 << 14;
        const int need = (int)(kBufSec * sr_) + maxBlock_ + 16;
        while (n < need) n <<= 1;
        bufFrames_ = n;
        mask_ = n - 1;
        envMask_ = (n >> kEnvShift) - 1;
        buf_.assign((size_t)n * 2, 0.0f);              // interleaved L/R
        envMap_.assign((size_t)(n >> kEnvShift), 0.0f);
        wetL_.assign((size_t)maxBlock_, 0.0f);
        wetR_.assign((size_t)maxBlock_, 0.0f);
        fbL_.assign((size_t)maxBlock_, 0.0f);
        fbR_.assign((size_t)maxBlock_, 0.0f);
        for (int j = 0; j < 6; ++j)
        {
            smL_[j].allocate((int)std::lround(kSmearMsL[j] * 0.001f * sr_));
            smR_[j].allocate((int)std::lround(kSmearMsR[j] * 0.001f * sr_));
        }
        for (SVF* f : {&lpL_, &lpR_, &hpL_, &hpR_}) f->setSampleRate(sr_);
        seam_ = std::max(16, (int)(kSeamSec * sr_));
        copies_.prepare(n);
        onset_.prepare(sr_);
        phrase_.prepare(sr_); finder_.prepare(sr_);
        noteMap_.assign((size_t)(n >> kNoteShift), (int8_t)-1);
        reset();
    }

    void reset() override
    {
        std::fill(buf_.begin(), buf_.end(), 0.0f);
        std::fill(envMap_.begin(), envMap_.end(), 0.0f);
        std::fill(fbL_.begin(), fbL_.end(), 0.0f);
        std::fill(fbR_.begin(), fbR_.end(), 0.0f);
        for (Grain& g : grains_) g.active = false;
        for (int j = 0; j < 6; ++j) { smL_[j].clear(); smR_[j].clear(); }
        for (SVF* f : {&lpL_, &lpR_, &hpL_, &hpR_}) f->reset();
        head_ = 0;
        filled_ = 0;
        frozen_ = false;
        lingerActive_ = false;
        lingerSpawns_ = 0;
        follow_ = peakRef_ = 0.0f;
        lastLoud_ = segStart_ = 0;
        releaseCount_ = seam_;     // no fade-in pending
        nextTrig_ = 0.0;
        lastSyncIdx_ = INT64_MIN;
        wasPlaying_ = false;
        wasSync_ = false;
        driftPhase_ = 0.0;
        driftSeg_ = 0;
        driftPos_ = driftPitch_ = 0.0f;
        driftPrimed_ = false;
        dcInL_ = dcInR_ = dcOutL_ = dcOutR_ = 0.0f;
        fbEnv_ = 0.0f;
        fbGuard_ = 1.0f;
        normCur_ = -1.0f;
        dryCur_ = wetCur_ = outCur_ = -1.0f;
        skipped_ = 0;
        rng_.reseed(0x51A7C0DEu);
        rng2_.reseed(0x9A1E70B5u);
        copies_.reset(); onset_.reset();
        clock_ = 0; numPending_ = 0; chordStep_ = 0; sliceCount_ = 0; frozenPpq_ = 0.0;
        scanLive_ = scanCaught_ = 0.0; scanStart_ = false;
        bloom_ = 0.0f; bloomNext_ = 0.0;
        rawPow_ = glowPow_ = 0.0f; glowMatch_ = 1.0f;
        swarmGlow_ = 0.0f; swarmPhase_ = 0.0; swarmWait_ = 0.0f; swarmShown_ = -1;
        phrase_.reset(); finder_.reset();
        std::fill(noteMap_.begin(), noteMap_.end(), (int8_t)-1);
        note_ = -1; talking_ = waiting_ = false; ansFrom_ = 0; ansLen_ = ansPeriod_ = 1.0; ansClock_ = 0.0; duck_ = 1.0f;
        progClock_ = 0.0; progSteps_ = 0;
        glowCount_ = 0; glowDraw_ = 0.0f;
        glideSeg_ = INT64_MIN; glidePhase_ = 0.0; glideStep_ = 0.0; glideFrom_ = glideTo_ = 0;
        shownTurn_ = shownHeard_ = -1;
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[32];
        switch (index)
        {
        case kSize:
        case kPosition:
        case kSpray:
            if (v < 1000.0f) std::snprintf(buf, sizeof(buf), "%.0f ms", (double)v);
            else std::snprintf(buf, sizeof(buf), "%.2f s", (double)v * 0.001);
            break;
        case kLinger:
        case kTail:
            if (v < 1.0f) std::snprintf(buf, sizeof(buf), "Off");
            else if (v < 1000.0f) std::snprintf(buf, sizeof(buf), "%.0f ms", (double)v);
            else std::snprintf(buf, sizeof(buf), "%.1f s", (double)v * 0.001);
            break;
        case kDriftRate:
            if (getBool(kSync)) std::snprintf(buf, sizeof(buf), "%s", kDriftSyncNames[driftSyncIndex()]);
            else std::snprintf(buf, sizeof(buf), v < 1.0f ? "%.2f Hz" : "%.1f Hz", (double)v);
            break;
        case kHitLength:
        case kGap:
            std::snprintf(buf, sizeof(buf), v < 1000.0f ? "%.0f ms" : "%.2f s", v < 1000.0f ? (double)v : (double)v * 0.001);
            break;
        case kScanSpeed:
            if (std::fabs(v) < 0.5f) std::snprintf(buf, sizeof(buf), "Still");
            else std::snprintf(buf, sizeof(buf), "%.0f %%", (double)v);
            break;
        case kScanLength:
            if (getBool(kSync)) std::snprintf(buf, sizeof(buf), "%s", kScanSyncNames[scanSyncIndex()]);
            else std::snprintf(buf, sizeof(buf), v < 1.0f ? "%.2f s" : "%.1f s", (double)v);
            break;
        case kShuffle:
        case kGlow:
            if (v < 0.5f) std::snprintf(buf, sizeof(buf), "Off");
            else std::snprintf(buf, sizeof(buf), "%.0f %%", (double)v);
            break;
        case kTone:
        {
            const int t = (int)std::lround(v);
            if (t == 0) std::snprintf(buf, sizeof(buf), "Flat");
            else if (t < 0) std::snprintf(buf, sizeof(buf), "Dark %d", -t);
            else std::snprintf(buf, sizeof(buf), "Thin %d", t);
            break;
        }
        case kPitch:
            std::snprintf(buf, sizeof(buf), "%+.1f", (double)v);            // the unit "st" is added by the host
            if (std::fabs(v) < 0.05f) std::snprintf(buf, sizeof(buf), "0.0");
            break;
        default:
            return false;
        }
        out = buf;
        return true;
    }

    // ----- audio ----------------------------------------------------------------------------------
    void process(mpc::ProcessContext& ctx) override
    {
        if (buf_.empty() || ctx.numOutputs < 1) return;
        // Treat maxBlock as a maximum, but stay safe if a host sends more: work in chunks.
        int done = 0;
        while (done < ctx.numFrames)
        {
            const int n = std::min(maxBlock_, ctx.numFrames - done);
            processChunk(ctx, done, n);
            done += n;
        }
    }

private:
    // ----- window tables --------------------------------------------------------------------------
    void buildBaseWindows()
    {
        for (int i = 0; i <= kWinLen; ++i)
        {
            const float x = (float)i / (float)kWinLen;                 // 0..1
            // Hann
            winHann_[i] = 0.5f - 0.5f * std::cos(2.0f * kPi * x);
            // Flat top (Tukey, 25 % taper each end)
            const float t = 0.25f;
            if (x < t) winFlat_[i] = 0.5f - 0.5f * std::cos(kPi * x / t);
            else if (x > 1.0f - t) winFlat_[i] = 0.5f - 0.5f * std::cos(kPi * (1.0f - x) / t);
            else winFlat_[i] = 1.0f;
            // Struck: 2 % raised-cosine attack, exponential decay, 6 % taper to zero at the end
            float s;
            if (x < 0.02f) s = 0.5f - 0.5f * std::cos(kPi * x / 0.02f);
            else s = std::exp(-5.0f * (x - 0.02f) / 0.98f);
            if (x > 0.94f) s *= 0.5f + 0.5f * std::cos(kPi * (x - 0.94f) / 0.06f);
            winPerc_[i] = s;
        }
        winHann_[0] = winFlat_[0] = winPerc_[0] = 0.0f;
        winHann_[kWinLen] = winFlat_[kWinLen] = winPerc_[kWinLen] = 0.0f;
    }

    // Blend the three base shapes into the live table (only when Shape moves) and measure its power.
    void rebuildWindow(float shape)
    {
        shape = mpc::clamp(shape, 0.0f, 1.0f);
        const float* a; const float* b; float t;
        if (shape < 0.5f) { a = winHann_; b = winFlat_; t = shape * 2.0f; }
        else              { a = winFlat_; b = winPerc_; t = (shape - 0.5f) * 2.0f; }
        double ms = 0.0;
        for (int i = 0; i <= kWinLen; ++i)
        {
            win_[i] = a[i] + t * (b[i] - a[i]);
            if (i < kWinLen) ms += (double)win_[i] * win_[i];
        }
        winMs_ = (float)(ms / kWinLen);
        winShape_ = shape;
    }

    int driftSyncIndex() const
    {
        return mpc::clamp((int)std::lround(getNormalised(kDriftRate) * (float)(kNumDriftSync - 1)), 0, kNumDriftSync - 1);
    }

    int scanSyncIndex() const
    {
        return mpc::clamp((int)std::lround(getNormalised(kScanLength) * (float)(kNumScanSync - 1)), 0, kNumScanSync - 1);
    }

    // ----- the next note of the chord ---------------------------------------------------------------
    int nextChordNote(const ChordDef& c)
    {
        const int total = c.count * (getInt(kOctaves) + 1), order = getInt(kOrder);
        int i;
        if (order == 0) i = std::min(total - 1, (int)(rng2_.nextFloat() * (float)total));
        else { chordStep_ = (chordStep_ + 1) % total; i = order == 1 ? chordStep_ : total - 1 - chordStep_; }
        return i;
    }
    float chordNote(float room)
    {
        const ChordDef& c = kChords[mpc::clamp(getInt(kChord), 0, kNumChords - 1)];
        const int i = nextChordNote(c);
        float st = (float)(c.notes[i % c.count] + 12 * (i / c.count));
        while (st > room && st >= 12.0f) st -= 12.0f;             // out of reach: the same note, an octave down
        return st;
    }

    // ----- in key (1.3) -------------------------------------------------------------------------------
    // How far to transpose a grain so that it lands where the key says. The sound it reads was `heard` (a MIDI note, or -1:
    // take it for the key note). The progression and the chord move it by steps of the scale, then `ask` semitones do.
    int inKey(int heard, int ask, int chordStep, int chordOct)
    {
        const int scale = mpc::clamp(getInt(kScale), 0, kNumScales - 1);
        const ScaleDef& sc = kScales[scale]; const ScaleDef& full = kScales[sc.parent];
        if (scale == 0) return stepFrom(full, 0, 0, progSteps_) + ask;      // no key: the note you play is the 1
        const int root = 60 + getInt(kKey), from = stepFrom(full, root, heard < 0 ? root : heard, 0);
        int to = stepFrom(full, root, from, progSteps_ + chordStep) + 12 * chordOct;
        if (ask != 0) to = stepFrom(sc, root, to, stepsFor(sc, ask));
        return to - from;
    }
    int noteAt(int64_t frame) const { return frame < 0 ? -1 : noteMap_[(size_t)((frame & mask_) >> kNoteShift)]; }
    static float glideCurve(double x) { return smoothstep01((float)x); }

    // ----- pitch scatter --------------------------------------------------------------------------
    float scatterOffset(float range, int snap)
    {
        if (range <= 0.001f) return 0.0f;
        const float o = range * rng_.nextBipolar();
        if (snap == kSnFree) return o;
        const float* set; int count;
        if (snap == kSnOctave) { set = kOctaveSet; count = 5; }
        else if (snap == kSnFifth) { set = kFifthSet; count = 9; }
        else { set = kScaleSet; count = 21; }
        float best = 0.0f, bestD = 1e9f;
        for (int i = 0; i < count; ++i)
        {
            if (std::fabs(set[i]) > range + 0.001f) continue;
            const float d = std::fabs(set[i] - o);
            if (d < bestD) { bestD = d; best = set[i]; }
        }
        return best;
    }

    // ----- grain birth ----------------------------------------------------------------------------
    struct BlockParams
    {
        float pitch, scatter, reverseProb, spread, posSamp, spraySamp, sizeSamp;
        int   snap;
        bool  keyed;              // Scale, Prog or Glide is on
    };

    // fromCaught: read the caught moment of a Freeze/Catch that has been let go (Linger), if it still fits.
    // tailCentre >= 0: a Tail grain, centred that many frames back (instead of Position + Spray), at level gain.
    void spawn(int offset, const BlockParams& bp, bool fromCaught = false, float tailCentre = -1.0f, float gain = 1.0f,
               const Special* sp = nullptr, float level = 1.0f)
    {
        int slot = -1;
        for (int i = 0; i < kPool; ++i) if (!grains_[i].active) { slot = i; break; }
        if (slot < 0) { ++skipped_; return; }
        Grain& g = grains_[slot];

        const float scat = scatterOffset(bp.scatter, bp.snap);
        float semis = bp.pitch + scat + driftPitch_, slide = 0.0f;     // slide: how much further the pitch moves during the grain
        const bool rev = rng_.nextFloat() < bp.reverseProb;
        // Delay at the grain's centre.
        float c = bp.posSamp + driftPos_ + bp.spraySamp * rng_.nextFloat();
        if (!bp.keyed)
        {
            if (getInt(kChord) > 0) semis += chordNote(36.0f - semis);
            if (bloom_ > 0.0f && rng2_.nextFloat() < 0.85f * bloom_) semis += get(kBloomRise);
        }
        else
        {
            const bool scaled = getInt(kScale) > 0;
            const float lag = sp ? (float)sp->lag - 0.5f * sp->len : tailCentre >= 0.0f && !fromCaught && !frozen_ ? tailCentre : c;
            const int heard = !scaled ? -1 : noteAt((fromCaught && !frozen_ ? lingerHead_ : frozen_ ? frozenHead_ : head_ + offset) - (int64_t)lag);
            float asked = bp.pitch + scat;
            if (bloom_ > 0.0f && rng2_.nextFloat() < 0.85f * bloom_) asked += get(kBloomRise);
            const int whole = (int)std::lround(asked);
            // Kept out of the snapping: the fine part of Pitch, and a Scatter small enough to be a detune.
            float fine = bp.pitch - (float)std::lround(bp.pitch) + (bp.scatter <= 1.0f ? scat : 0.0f);
            if (!scaled) fine = asked - (float)whole;
            int step = 0, oct = 0; float plain = 0.0f;
            const int ch = mpc::clamp(getInt(kChord), 0, kNumChords - 1);
            if (ch > 0)
            {
                const ChordDef& cd = kChords[ch]; const int i = nextChordNote(cd);
                if (scaled) { step = kChordSteps[ch][i % cd.count]; oct = i / cd.count; } else plain = (float)(cd.notes[i % cd.count] + 12 * (i / cd.count));
            }
            float g0 = 0.0f, g1 = 0.0f;
            const int base = inKey(heard, whole, step, oct);
            if (getInt(kGlide) > 0)
            {
                const float a = (float)(scaled ? inKey(heard, whole + glideFrom_, step, oct) - base : glideFrom_);
                const float b = (float)(scaled ? inKey(heard, whole + glideTo_, step, oct) - base : glideTo_);
                const double x = glidePhase_ + glideStep_ * offset;
                g0 = a + (b - a) * glideCurve(x); g1 = a + (b - a) * glideCurve(x + glideStep_ * (sp ? sp->len : bp.sizeSamp));
            }
            semis = (float)base + plain + fine + driftPitch_ + g0;
            const float high = std::max(semis, semis + g1 - g0);
            for (float over = high; over > 36.0f && semis >= 12.0f - 36.0f; over -= 12.0f) semis -= 12.0f;
            slide = g1 - g0;
        }
        semis = mpc::clamp(semis, -36.0f, 36.0f);
        slide = mpc::clamp(semis + slide, -36.0f, 36.0f) - semis;
        const float r0 = std::exp2(semis * (1.0f / 12.0f));
        const float r1 = slide != 0.0f ? std::exp2((semis + slide) * (1.0f / 12.0f)) : r0;
        const float r = slide != 0.0f ? 0.5f * (r0 + r1) : r0;         // the average: how much sound the grain reads
        float len = sp ? sp->len : bp.sizeSamp;
        const float maxRead = (sp && sp->slice ? 4.0f : 1.0f) * kMaxReadSec * sr_;
        if (r * len > maxRead) len = maxRead / r;
        len = std::max(len, 16.0f);
        const float ext = r * len;                       // material read, in frames
        const double N = (double)bufFrames_;
        double L0, lagMin, lagMax;
        int64_t H;                                        // the frame at lag 0 (this sample's input)
        bool caught = frozen_;
        if (fromCaught && !frozen_)
        {
            // Lingering: lags are measured back from the moment caught by the last Freeze/Catch. The recorder
            // has been overwriting that buffer from its oldest end since the release (w frames so far, the
            // whole chunk already written), so keep the grain clear of what it overwrites during the grain.
            H = lingerHead_ - 1;
            const double w = (double)(head_ + curN_ - lingerHead_);
            const double guard = kFrozenGuardSec * sr_;
            const double edge = std::min((double)lingerFilled_, N) - guard;
            const double ow = N - w - guard;
            if (!rev)
            {
                L0 = c + ext * 0.5f;
                lagMin = seam_ + 4.0 + ext;
                lagMax = std::min(edge, ow - std::max(0.0f, (1.0f - r) * len));
            }
            else
            {
                L0 = c - ext * 0.5f;
                lagMin = seam_ + 4.0;
                lagMax = std::min(edge - ext, ow - (1.0f + r) * len);
            }
            if (lagMax >= lagMin) caught = true;          // otherwise the caught moment is gone: a live grain
            else fromCaught = false;
        }
        if (fromCaught && caught) ++lingerSpawns_;        // bounds set above
        else if (!frozen_)
        {
            if (tailCentre >= 0.0f) c = tailCentre + driftPos_;
            H = head_ + offset;
            const double margin = seam_ + 4.0;
            const double oldEdge = N - maxBlock_ - seam_ - 8.0;
            if (!rev)
            {
                L0 = c + (r - 1.0f) * len * 0.5f;
                lagMin = margin + std::max(0.0f, (r - 1.0f) * len);
                lagMax = oldEdge - std::max(0.0f, (1.0f - r) * len);
            }
            else
            {
                L0 = c - (1.0f + r) * len * 0.5f;
                lagMin = margin;
                lagMax = oldEdge - (1.0f + r) * len;
            }
        }
        else
        {
            H = frozenHead_ - 1;                          // the newest frame captured
            const double cap = std::min((double)filled_, N) - kFrozenGuardSec * sr_;
            if (!rev)
            {
                L0 = c + ext * 0.5f;
                lagMin = seam_ + 4.0 + ext;
                lagMax = cap;
            }
            else
            {
                L0 = c - ext * 0.5f;
                lagMin = seam_ + 4.0;
                lagMax = cap - ext;
            }
        }
        if (sp) L0 = rev ? sp->lag - ext : sp->lag;
        if (slide != 0.0f) { const double bow = 0.125 * std::fabs(r1 - r0) * len; lagMin += bow; lagMax -= bow; }   // a sliding grain strays this far
        if (L0 > lagMax) L0 = lagMax;
        if (L0 < lagMin) L0 = lagMin;

        g.pos = (double)H - L0;
        g.pos = std::fmod(g.pos, N);
        if (g.pos < 0.0) g.pos += N;
        g.pos += 2.0 * N;                                 // stays positive for any reverse run
        g.inc = rev ? -r0 : r0;
        g.dinc = (rev ? r0 - r1 : r1 - r0) / len;
        g.wph = 0.0f;
        g.winc = (float)kWinLen / len;
        g.life = -1;

        // Stereo: narrow each grain toward mono by Spread, then pan it by Spread x random.
        const float a = bp.spread * 0.5f;
        const float p = bp.spread * rng_.nextBipolar();
        const float th = (p + 1.0f) * 0.25f * kPi;
        float gl = std::cos(th) * 1.41421356f, gr = std::sin(th) * 1.41421356f;
        if (!(fromCaught || frozen_) && gain < 1.0f) { gl *= gain; gr *= gain; }   // Tail's fade (in the pan matrix: free)
        if (level != 1.0f) { gl *= level; gr *= level; }
        g.special = slide != 0.0f; g.slice = false; g.level = 0; g.glow = 0.0f;
        if (sp && sp->slice)
        {
            g.special = g.slice = true;
            g.fade = std::min(0.25f, 0.0015f * sr_ / len) * (float)kWinLen;
        }
        const float top = std::max(r0, r1);
        if (top > 1.19f && getInt(kQuality) == 1) { g.special = true; g.level = top > 4.76f ? 3 : top > 2.38f ? 2 : 1; }
        const float glow = get(kGlow) * 0.01f;
        if (glow > 0.004f)
        {
            // A colour of its own: anywhere within an octave and a half of Glow Tone.
            // With Glow Hold, a few grains in a row share one; with a Scale, it is a note of the key, moving with the progression.
            if (--glowCount_ <= 0) { glowCount_ = getInt(kGlowHold); glowDraw_ = rng2_.nextBipolar(); }
            float want = get(kGlowTone) * std::exp2(1.5f * glowDraw_);
            if (getInt(kScale) > 0)
            {
                const ScaleDef& sc = kScales[mpc::clamp(getInt(kScale), 0, kNumScales - 1)];
                const int root = 60 + getInt(kKey), nearest = (int)std::lround(69.0f + 12.0f * std::log2(want / 440.0f));
                int n = stepFrom(sc, root, nearest, 0);
                if (progSteps_ != 0) n = stepFrom(sc, root, stepFrom(kScales[sc.parent], root, n, progSteps_), 0);
                want = 440.0f * std::exp2((float)(n - 69) / 12.0f);
            }
            const float hz = std::min(0.4f * sr_, want);
            const float t = std::tan(kPi * hz / sr_);
            g.special = true; g.glow = kGlowMost * glow; g.k = 1.0f / (2.0f + 10.0f * glow + 0.5f * get(kGlowRing));
            g.a1 = 1.0f / (1.0f + t * (t + g.k)); g.a2 = t * g.a1; g.a3 = t * g.a2;
            g.s1l = g.s2l = g.s1r = g.s2r = 0.0f;
        }
        g.mLL = gl * (1.0f - a); g.mRL = gl * a;
        g.mLR = gr * a;          g.mRR = gr * (1.0f - a);
        g.active = true;
        PLANKTON_GRAIN_HOOK(offset, (float)L0, r, rev, len);
        render(g, offset, curN_);
    }

    // Render one grain into wetL_/wetR_ from sample s0 to s1.
    void render(Grain& g, int s0, int s1)
    {
        if (g.special) { renderSpecial(g, s0, s1); return; }
        const float* b = buf_.data();
        const int64_t m = mask_;
        float* wl = wetL_.data();
        float* wr = wetR_.data();
        double pos = g.pos;
        float wph = g.wph;
        const float inc = g.inc, winc = g.winc;
        if (g.life >= 0)
        {
            if (s1 - s0 >= g.life) { s1 = s0 + g.life; g.active = false; }   // stops inside the faded seam
            g.life -= (s1 - s0);
        }
        for (int k = s0; k < s1; ++k)
        {
            const int wi = (int)wph;
            const float wf = wph - (float)wi;
            const float w = win_[wi] + wf * (win_[wi + 1] - win_[wi]);
            const int64_t ip = (int64_t)pos;
            const float f = (float)(pos - (double)ip);
            const float* p0 = b + ((ip - 1) & m) * 2;
            const float* p1 = b + (ip & m) * 2;
            const float* p2 = b + ((ip + 1) & m) * 2;
            const float* p3 = b + ((ip + 2) & m) * 2;
            const float l = hermite(p0[0], p1[0], p2[0], p3[0], f) * w;
            const float r = hermite(p0[1], p1[1], p2[1], p3[1], f) * w;
            wl[k] += g.mLL * l + g.mRL * r;
            wr[k] += g.mLR * l + g.mRR * r;
            pos += inc;
            wph += winc;
            if (wph >= (float)kWinLen) { g.active = false; break; }
        }
        g.pos = pos;
        g.wph = wph;
    }

    // The same for a slice, a glowing grain or one reading a clean copy.
    void renderSpecial(Grain& g, int s0, int s1)
    {
        const float* b = g.level ? copies_.buf[g.level - 1].data() : buf_.data();
        const int64_t m = g.level ? copies_.mask[g.level - 1] : mask_;
        const double scale = 1.0 / (double)(1 << g.level);
        if (g.life >= 0)
        {
            if (s1 - s0 >= g.life) { s1 = s0 + g.life; g.active = false; }
            g.life -= (s1 - s0);
        }
        const float invFade = 1.0f / g.fade;
        double pos = g.pos * scale;
        double inc = (double)g.inc * scale;
        const double dinc = (double)g.dinc * scale;
        float wph = g.wph, raw = 0.0f, lit = 0.0f;
        int k = s0;
        for (; k < s1; ++k)
        {
            float w;
            if (g.slice) w = std::min(1.0f, std::min(wph, (float)kWinLen - wph) * invFade);
            else { const int wi = (int)wph; w = win_[wi] + (wph - (float)wi) * (win_[wi + 1] - win_[wi]); }
            const int64_t ip = (int64_t)pos;
            const float f = (float)(pos - (double)ip);
            const float* p0 = b + ((ip - 1) & m) * 2; const float* p1 = b + (ip & m) * 2;
            const float* p2 = b + ((ip + 1) & m) * 2; const float* p3 = b + ((ip + 2) & m) * 2;
            float l = hermite(p0[0], p1[0], p2[0], p3[0], f);
            float r = hermite(p0[1], p1[1], p2[1], p3[1], f);
            if (g.glow > 0.0f)
            {
                const float vl3 = l - g.s2l, vl1 = g.a1 * g.s1l + g.a2 * vl3, vl2 = g.s2l + g.a2 * g.s1l + g.a3 * vl3;
                const float vr3 = r - g.s2r, vr1 = g.a1 * g.s1r + g.a2 * vr3, vr2 = g.s2r + g.a2 * g.s1r + g.a3 * vr3;
                g.s1l = 2.0f * vl1 - g.s1l; g.s2l = 2.0f * vl2 - g.s2l;
                g.s1r = 2.0f * vr1 - g.s1r; g.s2r = 2.0f * vr2 - g.s2r;
                raw += w * w * (l * l + r * r);
                l += g.glow * (g.k * vl1 - l); r += g.glow * (g.k * vr1 - r);
                lit += w * w * (l * l + r * r);
            }
            l *= w; r *= w;
            wetL_[(size_t)k] += g.mLL * l + g.mRL * r;
            wetR_[(size_t)k] += g.mLR * l + g.mRR * r;
            pos += inc; inc += dinc;
            wph += g.winc;
            if (wph >= (float)kWinLen) { g.active = false; ++k; break; }
        }
        rawPow_ += raw; glowPow_ += lit;
        const double did = (double)(k - s0);
        g.pos += (double)g.inc * did + 0.5 * (double)g.dinc * did * (did - 1.0);
        g.inc += g.dinc * (float)did;
        g.wph = wph;
    }

    // ----- freeze transitions ---------------------------------------------------------------------
    // Fade the frames either side of the write head to silence, so the frozen buffer has a soft seam.
    void fadeSeam()
    {
        float* b = buf_.data();
        for (int j = 0; j < seam_; ++j)
        {
            const float gn = smoothstep01(((float)j + 0.5f) / (float)seam_);
            const int64_t newest = (head_ - 1 - j) & mask_;
            const int64_t oldest = (head_ + j) & mask_;
            b[newest * 2] *= gn; b[newest * 2 + 1] *= gn;
            b[oldest * 2] *= gn; b[oldest * 2 + 1] *= gn;
        }
        copies_.fadeSeam(head_, seam_);
    }

    // ----- one chunk ------------------------------------------------------------------------------
    void processChunk(mpc::ProcessContext& ctx, int off, int n)
    {
        curN_ = n;
        const float* inL = (ctx.inputs && ctx.numInputs > 0) ? ctx.inputs[0] + off : nullptr;
        const float* inR = (ctx.inputs && ctx.numInputs > 1) ? ctx.inputs[1] + off : inL;
        float* outL = ctx.outputs[0] + off;
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] + off : nullptr;

        // ---- clock --------------------------------------------------------------------------------
        const mpc::Transport& tr = ctx.transport;
        const bool playing = tr.valid && tr.playing && tr.ppqValid;
        const double bpm = (tr.valid && tr.tempoValid) ? (double)safeBpm(tr.bpm) : 120.0;
        const double spb = (double)sr_ * 60.0 / bpm;        // samples per beat
        const double ppq0 = tr.ppqPos + (double)off / spb;

        // ---- parameters, once per chunk -----------------------------------------------------------
        const bool sync = getBool(kSync);
        const float shape = get(kShape) * 0.01f;
        if (std::fabs(shape - winShape_) > 0.0005f) rebuildWindow(shape);

        BlockParams bp;
        bp.pitch = get(kPitch);
        bp.scatter = get(kScatter);
        bp.snap = getInt(kSnap);
        bp.reverseProb = get(kReverse) * 0.01f;
        bp.spread = get(kSpread) * 0.01f;
        bp.posSamp = get(kPosition) * 0.001f * sr_;
        bp.spraySamp = get(kSpray) * 0.001f * sr_;
        bp.sizeSamp = get(kSize) * 0.001f * sr_;
        const float divBeats = divisionBeats(getInt(kDivision));
        const double divSamp = std::max(16.0, (double)divBeats * spb);
        const float density = get(kDensity);
        moveBloom(n, spb, tr);
        bp.keyed = getInt(kScale) > 0 || getInt(kProg) > 0 || getInt(kGlide) > 0;
        moveProg(n, spb, tr, playing, ppq0);
        moveGlide(n, spb, tr, playing, ppq0);
        if (bloom_ > 0.0f)
        {
            bp.sizeSamp *= 1.0f + 0.6f * bloom_;
            bp.spread += bloom_ * (1.0f - bp.spread);
            bp.spraySamp += bloom_ * 0.25f * sr_;
        }

        // ---- freeze -------------------------------------------------------------------------------
        const bool wantFrozen = getBool(kFreeze) || getBool(kCatch);
        if (wantFrozen && !frozen_)
        {
            fadeSeam();
            frozen_ = true;
            frozenHead_ = head_;
            frozenPpq_ = playing ? ppq0 : 0.0;    // where in the bar it was caught, for Shuffle
            scanStart_ = true;
            lingerActive_ = false;                // a new catch replaces any moment still lingering
            // Grains started live and pitched up would now run into the seam (the head no longer moves
            // away from them). Stop each one where it reaches the faded, silent part of the seam, so it
            // can never be reading the oldest frames when the writer comes back to them on release.
            const double N = (double)bufFrames_;
            const double H = (double)(frozenHead_ - 1);
            for (Grain& g : grains_)
            {
                if (!g.active || g.inc <= 0.0f) continue;
                double lag = std::fmod(H - g.pos, N);
                if (lag < 0.0) lag += N;
                const int remaining = (int)(((float)kWinLen - g.wph) / g.winc) + 1;
                const int life = std::max(0, (int)((lag - 3.0) / (double)(g.inc + std::max(0.0f, g.dinc * (float)remaining))));
                if (life < remaining) g.life = life;
            }
        }
        else if (!wantFrozen && frozen_)
        {
            frozen_ = false;
            releaseCount_ = 0;            // fade the input in from the (already faded) seam
            // Linger: keep drawing grains from the caught moment for a while after letting go.
            lingerActive_ = get(kLinger) >= 1.0f;
            lingerHead_ = frozenHead_;
            lingerFilled_ = filled_;
            lingerElapsed_ = 0;
        }

        // ---- drift (evaluated once per chunk, smoothed) ------------------------------------------
        {
            const float amt = get(kDrift) * 0.01f;
            float u, v;
            if (sync)
            {
                const float periodBeats = kDriftSyncBeats[driftSyncIndex()];
                if (playing)
                {
                    const double x = ppq0 / (double)periodBeats;
                    const double fl = std::floor(x);
                    driftSeg_ = (int64_t)fl;
                    driftPhase_ = x - fl;
                }
                else advanceDrift((double)n / ((double)periodBeats * spb));
            }
            else advanceDrift((double)n * (double)get(kDriftRate) / (double)sr_);
            const float t = smoothstep01((float)driftPhase_);
            u = hashBipolar(driftSeg_, 1u) + t * (hashBipolar(driftSeg_ + 1, 1u) - hashBipolar(driftSeg_, 1u));
            v = hashBipolar(driftSeg_, 2u) + t * (hashBipolar(driftSeg_ + 1, 2u) - hashBipolar(driftSeg_, 2u));
            const float targetPos = amt * kDriftPosMs * 0.001f * sr_ * 0.5f * (u + 1.0f);
            const float targetPitch = amt * kDriftPitchSt * v;
            if (!driftPrimed_) { driftPos_ = targetPos; driftPitch_ = targetPitch; driftPrimed_ = true; }
            const float k = 1.0f - std::exp(-(float)n / (0.15f * sr_));   // ~150 ms glide (sync jumps)
            driftPos_ += k * (targetPos - driftPos_);
            driftPitch_ += k * (targetPitch - driftPitch_);
        }

        // ---- Tail: follow the input level and remember the last frame where it was "playing" ---------
        {
            const float rel = std::exp(-1.0f / (kTailFollowSec * sr_));
            const float pkRel = std::exp(-1.0f / (kTailPeakSec * sr_));
            const float relGain = std::pow(10.0f, kTailRelDb / 20.0f);
            for (int k = 0; k < n; ++k)
            {
                const float x = std::max(std::fabs(inL ? inL[k] : 0.0f), std::fabs(inR ? inR[k] : 0.0f));
                if (!frozen_)
                {
                    // loudness map: the peak of each 64-frame cell (cleared as the cell is first written)
                    const int64_t f = head_ + k;
                    float& cell = envMap_[(size_t)((f >> kEnvShift) & envMask_)];
                    if ((f & ((1 << kEnvShift) - 1)) == 0) cell = 0.0f;
                    if (x > cell) cell = x;
                }
                follow_ = x > follow_ ? x : follow_ * rel;
                peakRef_ = follow_ > peakRef_ ? follow_ : peakRef_ * pkRel;
                if (follow_ > kTailFloor && follow_ >= relGain * peakRef_)
                {
                    if (head_ + k - lastLoud_ > (int64_t)(kTailGapSec * sr_)) segStart_ = head_ + k;   // a new event
                    lastLoud_ = head_ + k;
                }
            }
        }

        // ---- write the input into the buffer (whole chunk first, so grains can read any of it) ----
        if (!frozen_)
        {
            const float fbAmt = kFbMax * get(kFeedback) * 0.01f * fbGuard_;
            float* b = buf_.data();
            for (int k = 0; k < n; ++k)
            {
                float l = inL ? inL[k] : 0.0f;
                float r = inR ? inR[k] : 0.0f;
                if (fbAmt > 0.0f)
                {
                    // DC blocker on the fed-back cloud
                    const float xl = fbL_[(size_t)k], xr = fbR_[(size_t)k];
                    dcOutL_ = xl - dcInL_ + 0.995f * dcOutL_; dcInL_ = xl;
                    dcOutR_ = xr - dcInR_ + 0.995f * dcOutR_; dcInR_ = xr;
                    l += fbAmt * dcOutL_;
                    r += fbAmt * dcOutR_;
                }
                l = ceiling(l); r = ceiling(r);
                if (releaseCount_ < seam_)
                {
                    const float gIn = smoothstep01(((float)releaseCount_ + 0.5f) / (float)seam_);
                    l *= gIn; r *= gIn;
                    ++releaseCount_;
                }
                const int64_t i = (head_ + k) & mask_;
                b[i * 2] = l;
                b[i * 2 + 1] = r;
            }
            copies_.update(b, mask_, head_ + n);
        }

        // ---- Scale: which note is this? Answer: have they stopped? ------------------------------------
        findNote(inL, inR, n);
        const int answer = frozen_ ? 0 : getInt(kAnswer);
        const int answerAt = listenForPhrase(inL, inR, n, answer, spb, tr, playing, ppq0);

        // ---- Hits: listen for the start of a hit, and line up its burst ------------------------------
        const int hits = getInt(kHits);
        if (hits > 0)
        {
            const float sense = get(kHitSense) * 0.01f;
            const float ratio = 4.0f * std::pow(0.33f, sense), floorLevel = dbToGain(-34.0f - 24.0f * sense);
            for (int k = 0; k < n; ++k)
            {
                const float x = std::max(std::fabs(inL ? inL[k] : 0.0f), std::fabs(inR ? inR[k] : 0.0f));
                if (onset_.process(x, ratio, floorLevel)) burst(k, hits, bp);
            }
        }
        else onset_.reset();

        // ---- Scan: move the playheads ----------------------------------------------------------------
        const bool scan = getBool(kScan);
        const double scanSpeed = (double)get(kScanSpeed) * 0.01;
        double scanLen = scanLengthSamples(spb, sync), scanCaughtLen = scanLen;
        {
            const double cap = (double)std::min<int64_t>(frozen_ ? filled_ : lingerFilled_, bufFrames_) - kFrozenGuardSec * sr_
                               - bp.posSamp - 2.0 * bp.sizeSamp;
            scanCaughtLen = std::max(64.0, std::min(scanLen, cap));
            if (scanStart_) { scanCaught_ = scanSpeed >= 0.0 ? scanCaughtLen - 1.0 : 0.0; scanStart_ = false; }
            if (!scan) scanLive_ = 0.0;
        }

        // ---- render the grains already sounding --------------------------------------------------
        std::fill(wetL_.begin(), wetL_.begin() + n, 0.0f);
        std::fill(wetR_.begin(), wetR_.begin() + n, 0.0f);
        for (Grain& g : grains_) if (g.active) render(g, 0, n);

        // ---- schedule new grains in this chunk ---------------------------------------------------
        int trig[kMaxTriggersPerBlock];
        int64_t trigIdx[kMaxTriggersPerBlock];        // which Division of the song it is (Shuffle)
        int nt = 0;
        if (sync != wasSync_ || (sync && playing != wasPlaying_)) { nextTrig_ = 0.0; lastSyncIdx_ = INT64_MIN; }
        wasSync_ = sync;
        wasPlaying_ = playing;
        if (answerAt >= 0 && !(sync && playing)) nextTrig_ = (double)answerAt;       // the first grain comes in with the answer
        if (sync && playing)
        {
            // Grains on every Division boundary of the song position, on the nearest sample. A boundary
            // that rounds to the next chunk is left for it (the search starts half a sample early, and
            // lastSyncIdx_ stops a boundary firing twice).
            const double bps = 1.0 / spb;
            int64_t idx = (int64_t)std::ceil((ppq0 - 0.5 * bps) / (double)divBeats - 1e-9);
            for (;;)
            {
                const long at = std::lround(((double)idx * (double)divBeats - ppq0) / bps);
                if (at >= (long)n || nt >= kMaxTriggersPerBlock) break;
                if (idx != lastSyncIdx_ && at >= 0) { trigIdx[nt] = idx; trig[nt++] = (int)at; lastSyncIdx_ = idx; }
                ++idx;
            }
        }
        else
        {
            // Free: Density per second with jitter, or (Sync, stopped) the Division at the song tempo.
            const double interval = sync ? divSamp : (double)sr_ / (double)std::max(0.1f, density);
            while (nextTrig_ < (double)n && nt < kMaxTriggersPerBlock)
            {
                trigIdx[nt] = sliceCount_++;
                trig[nt++] = std::max(0, (int)nextTrig_);
                const double j = sync ? 1.0 : 1.0 + (double)kFreeJitter * (double)rng_.nextBipolar();
                nextTrig_ += std::max(1.0, interval * j);
            }
            nextTrig_ -= (double)n;
            if (nextTrig_ < -(double)n) nextTrig_ = 0.0;
        }
        // ---- level normalisation from the expected overlap ---------------------------------------
        const double rate = sync ? (double)sr_ / divSamp : (double)density;
        const double bloomRate = bloom_ > 0.0f ? 2.5 * bloom_ * std::max(10.0, rate) : 0.0;
        const float overlap = (float)std::min((double)kPool, (rate + bloomRate) * (double)bp.sizeSamp / (double)sr_);
        const float normTarget = (1.0f + 0.35f * bloom_) / std::sqrt(std::max(1.0f, overlap * winMs_));   // Bloom scatters the grains: make up for it
        if (normCur_ < 0.0f) normCur_ = normTarget;
        const float normStep = (normTarget - normCur_) / (float)n;

        // Each grain comes from the caught moment with a probability that falls from 1 to 0 over Linger (a
        // raised-cosine release, so the cloud stays caught for a while and then lets go smoothly), or from
        // the live buffer otherwise: the caught cloud gives way to the live one grain by grain.
        const float lingerLen = get(kLinger) * 0.001f * sr_;
        const float tailLen = get(kTail) * 0.001f * sr_;
        if (lingerActive_ && lingerLen < 1.0f) lingerActive_ = false;
        const float cloud = get(kCloud) * 0.01f;
        const bool shuffle = sync && get(kShuffle) >= 0.5f;
        const float posSamp = bp.posSamp;
        auto scanAt = [](double lag, double length) { const double x = std::fmod(lag, length); return x < 0.0 ? x + length : x; };
        auto cloudGrain = [&](int at, int64_t idx, bool mayBeSlice)
        {
            bool fromCaught = false;
            if (lingerActive_)
            {
                const float x = (float)(lingerElapsed_ + at) / lingerLen;
                const float env = x >= 1.0f ? 0.0f : 0.5f + 0.5f * std::cos(kPi * x);
                fromCaught = rng_.nextFloat() < env;
            }
            double phraseLag = 0.0;
            if (answer > 0 && !fromCaught)
            {
                // Answer: grains come from the phrase you just finished, a playhead running through it.
                if (!talking_) return;
                const double age = ansClock_ + at;
                if (age < 0.0) return;
                const double turn = std::floor(age / ansPeriod_), into = age - turn * ansPeriod_;
                float level = std::pow(ansKeep_, (float)turn);
                double x = into;
                if (scan) x = std::fabs(scanSpeed) < 0.005 ? 0.15 * ansLen_ : scanSpeed < 0.0 ? ansLen_ - 1.0 + into * scanSpeed : into * scanSpeed;
                if (level < 0.03f || x < 0.0 || x >= ansLen_) return;
                if (mayBeSlice && shuffle && answerSlice(at, x, divSamp, bp, cloud * level)) return;
                phraseLag = (double)(head_ + at - ansFrom_) - x + 0.5 * bp.spraySamp;
                const double edge = (double)bufFrames_ - (double)maxBlock_ - 5.0 * sr_ - phraseLag;     // about to be recorded over
                if (edge < 0.0) return;
                level *= std::min(1.0f, (float)edge / sr_);
                const float centre = (float)std::max(0.0, phraseLag - bp.spraySamp * rng2_.nextFloat());
                if (cloud > 0.0f) spawn(at, bp, false, centre, 1.0f, nullptr, cloud * level);
                return;
            }
            if (mayBeSlice && shuffle && slice(at, idx, fromCaught, divBeats, divSamp, bp, tr, cloud)) return;
            double scanLag = 0.0;
            if (scan)
                scanLag = (frozen_ || fromCaught) ? scanAt(scanCaught_ - scanSpeed * at, scanCaughtLen)
                                                  : scanAt(scanLive_ + (1.0 - scanSpeed) * at, scanLen);
            bp.posSamp = posSamp + (float)scanLag;
            float tailCentre = -1.0f, gain = 1.0f;
            if (!fromCaught && !frozen_ && tailLen >= 1.0f)
            {
                // The input has been quiet for `since`. Live grains keep reading the last thing you played
                // until they run past it (Position back); after that, Tail grains take over: each is
                // centred at random inside that last event (from where it got loud to where it got quiet,
                // its last second at most), and they fade, -60 dB after Tail. Below that, no grain starts.
                const float since = (float)std::max<int64_t>(0, head_ + at - lastLoud_);
                const float over = since - posSamp;
                if (over > 0.0f)
                {
                    gain = std::exp(-6.9078f * over / tailLen);
                    if (gain < 0.001f) return;
                    // Weighted toward the loud parts: the loudest of a few random spots in the event.
                    const float w = std::max(0.0f, std::min((float)(lastLoud_ - segStart_), kTailWindowSec * sr_));
                    float best = -1.0f;
                    if (scan && bp.posSamp >= since && bp.posSamp <= since + w) tailCentre = bp.posSamp;   // still scanning it
                    else for (int tr = 0; tr < kTailTries; ++tr)
                    {
                        const float back = w * rng_.nextFloat();
                        const int64_t f = lastLoud_ - (int64_t)back;
                        const float e = envMap_[(size_t)((f >> kEnvShift) & envMask_)];
                        if (e > best) { best = e; tailCentre = since + back; }
                    }
                }
            }
            if (cloud > 0.0f) spawn(at, bp, fromCaught, tailCentre, gain, nullptr, cloud);
        };
        for (int t = 0; t < nt; ++t) cloudGrain(trig[t], trigIdx[t], true);
        if (bloomRate > 0.0)
        {
            // Bloom's extra grains fall between the others
            // (counted in grains, not in time, as the rate climbs all the while)
            const double perSample = bloomRate / (double)sr_, due = perSample * (double)n;
            for (int k = 0; bloomNext_ < due && k < kMaxTriggersPerBlock; ++k)
            {
                cloudGrain(mpc::clamp((int)(bloomNext_ / perSample), 0, n - 1), 0, false);
                bloomNext_ += 1.0 + 0.3 * (double)rng2_.nextBipolar();
            }
            bloomNext_ = std::max(0.0, bloomNext_ - due);
        }
        bp.posSamp = posSamp;
        if (scan)
        {
            scanLive_ = scanAt(scanLive_ + (1.0 - scanSpeed) * n, scanLen);
            scanCaught_ = scanAt(scanCaught_ - scanSpeed * n, scanCaughtLen);
        }
        playPending(n, bp);
        if (talking_) ansClock_ += n;
        if (lingerActive_)
        {
            lingerElapsed_ += n;
            if ((float)lingerElapsed_ >= lingerLen) lingerActive_ = false;
        }

        // ---- smear, tone ----------------------------------------------------------------------------
        float smear = get(kSmear) * 0.01f;
        if (bloom_ > 0.0f) smear += bloom_ * 0.6f * (1.0f - smear);
        const float sg = 0.4f + 0.3f * smear;
        const float tone = get(kTone) * 0.01f;
        const float lpHz = tone < 0.0f ? 18000.0f * std::pow(300.0f / 18000.0f, -tone) : 20000.0f;
        const float hpHz = tone > 0.0f ? 20.0f * std::pow(2000.0f / 20.0f, tone) : 10.0f;
        lpL_.set(lpHz, 0.1f); lpR_.set(lpHz, 0.1f);
        hpL_.set(hpHz, 0.1f); hpR_.set(hpHz, 0.1f);
        const bool useLp = tone < -0.001f, useHp = tone > 0.001f;

        // ---- Glow: the filters throw most of the sound away, so match the level of what went in -------
        const bool glowing = get(kGlow) * 0.01f > 0.004f;
        const float matchFrom = glowMatch_;
        {
            const float keep = std::exp(-(float)n / (0.25f * sr_));
            const float t = glowing && glowPow_ > 1.0e-7f ? mpc::clamp(std::sqrt(rawPow_ / glowPow_), 1.0f, 7.0f) : glowing ? glowMatch_ : 1.0f;
            rawPow_ *= keep; glowPow_ *= keep;
            glowMatch_ += (1.0f - std::exp(-(float)n / (0.08f * sr_))) * (t - glowMatch_);
            if (!glowing && glowMatch_ < 1.0005f) { glowMatch_ = 1.0f; rawPow_ = glowPow_ = 0.0f; }
        }
        const bool matching = matchFrom != 1.0f || glowMatch_ != 1.0f;
        const float matchStep = (glowMatch_ - matchFrom) / (float)n;

        // ---- mix and output ramps ----------------------------------------------------------------
        float mix = get(kMix) * 0.01f;
        if (bloom_ > 0.0f && mix < 0.75f) mix += bloom_ * 0.7f * (0.75f - mix);
        const float dryT = std::cos(mix * 0.5f * kPi), wetT = std::sin(mix * 0.5f * kPi);
        const float outT = dbToGain(get(kOutput));
        if (dryCur_ < 0.0f) { dryCur_ = dryT; wetCur_ = wetT; outCur_ = outT; }
        const float inv = 1.0f / (float)n;
        const float dStep = (dryT - dryCur_) * inv, wStep = (wetT - wetCur_) * inv, oStep = (outT - outCur_) * inv;

        // Trade: while you play, the answer gives way.
        const bool ducking = answer > 0 || duck_ < 1.0f;
        const float tradeDown = 1.0f - std::exp(-1.0f / (0.004f * sr_)), tradeUp = 1.0f - std::exp(-1.0f / (0.12f * sr_));
        const float duckT = answer > 0 ? 1.0f - get(kTrade) * 0.01f * std::min(1.0f, 12.0f * follow_) : 1.0f;

        float peak = 0.0f;
        for (int k = 0; k < n; ++k)
        {
            normCur_ += normStep;
            float l = wetL_[(size_t)k] * normCur_;
            float r = wetR_[(size_t)k] * normCur_;
            if (matching) { const float mg = matchFrom + matchStep * (float)k; l *= mg; r *= mg; }
            if (smear > 0.001f)
            {
                float dl = l, dr = r;
                for (int j = 0; j < 6; ++j) { dl = smL_[j].process(dl, sg); dr = smR_[j].process(dr, sg); }
                l += smear * (dl - l);
                r += smear * (dr - r);
            }
            if (useLp) { l = lpL_.process(l, SVF::Mode::Lowpass); r = lpR_.process(r, SVF::Mode::Lowpass); }
            if (useHp) { l = hpL_.process(l, SVF::Mode::Highpass); r = hpR_.process(r, SVF::Mode::Highpass); }
            fbL_[(size_t)k] = l;
            fbR_[(size_t)k] = r;
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));

            if (ducking)
            {
                duck_ += (duckT < duck_ ? tradeDown : tradeUp) * (duckT - duck_);
                l *= duck_; r *= duck_;
            }
            const float xl = inL ? inL[k] : 0.0f;          // read the input before writing the output
            const float xr = inR ? inR[k] : 0.0f;
            dryCur_ += dStep; wetCur_ += wStep; outCur_ += oStep;
            const float yl = (xl * dryCur_ + l * wetCur_) * outCur_;
            const float yr = (xr * dryCur_ + r * wetCur_) * outCur_;
            outL[k] = ceiling(yl);
            if (outR) outR[k] = ceiling(yr);
        }
        if (answer == 0 && duck_ > 0.9999f) duck_ = 1.0f;
        normCur_ = normTarget;
        dryCur_ = dryT; wetCur_ = wetT; outCur_ = outT;
        // A chunk shorter than the feedback buffer leaves stale samples past n: clear them.
        if (n < maxBlock_)
        {
            std::fill(fbL_.begin() + n, fbL_.end(), 0.0f);
            std::fill(fbR_.begin() + n, fbR_.end(), 0.0f);
        }

        // ---- feedback guard: ease the feedback off as the cloud gets loud ------------------------
        fbEnv_ = std::max(peak, fbEnv_ * std::exp(-(float)n / (0.3f * sr_)));
        const float guardT = fbEnv_ > kFbCeiling ? kFbCeiling / fbEnv_ : 1.0f;
        fbGuard_ += (guardT < fbGuard_ ? 0.5f : 0.05f) * (guardT - fbGuard_);

        showSwarm(n, peak);
        showTurn(answer);
        clock_ += n;

        // ---- advance the write head --------------------------------------------------------------
        if (!frozen_)
        {
            head_ += n;
            filled_ = std::min<int64_t>((int64_t)bufFrames_, filled_ + n);
        }
    }

    double scanLengthSamples(double spb, bool sync) const
    {
        const double len = sync ? (double)kScanSyncBeats[scanSyncIndex()] * spb : (double)get(kScanLength) * sr_;
        return mpc::clamp(len, 64.0, (double)bufFrames_ - 5.0 * sr_);
    }

    // ----- Bloom: up over the time you set, back down in about a second -----------------------------
    void moveBloom(int n, double spb, const mpc::Transport& tr)
    {
        if (getBool(kBloom))
        {
            static const double beats[3] = {0.0, 1.0, 2.0};
            const int t = mpc::clamp(getInt(kBloomTime), 0, 5);
            const double b = t < 3 ? beats[t] : barBeats(tr) * (double)(1 << (t - 3));
            bloom_ = std::min(1.0f, bloom_ + (float)((double)n / std::max(0.05 * (double)sr_, b * spb)));
        }
        else if (bloom_ > 0.0f)
        {
            bloom_ = std::max(0.0f, bloom_ - (float)n / (1.0f * sr_));
            if (bloom_ <= 0.0f) bloomNext_ = 0.0;
        }
    }
    static double barBeats(const mpc::Transport& tr)
    {
        return tr.timeSigNumerator > 0 && tr.timeSigDenominator > 0 ? 4.0 * tr.timeSigNumerator / tr.timeSigDenominator : 4.0;
    }

    // ----- 1.3: the progression, Glide, the note finder and Answer ----------------------------------------
    // Both follow the song position while it plays, and the song's tempo while it doesn't.
    void moveProg(int n, double spb, const mpc::Transport& tr, bool playing, double ppq0)
    {
        const int p = mpc::clamp(getInt(kProg), 0, kNumProgs - 1);
        if (p == 0) { progSteps_ = 0; progClock_ = 0.0; return; }
        const double beats = barBeats(tr) * (double)kProgBars[mpc::clamp(getInt(kProgLen), 0, 3)];
        // by the end of the block, so a grain on the downbeat is already on the new chord
        const double at = playing ? ppq0 + (double)n / spb : progClock_;
        progSteps_ = kProgs[p].steps[(int)(((int64_t)std::floor(at / beats + 1e-6) % 4 + 4) % 4)];
        progClock_ = playing ? 0.0 : progClock_ + (double)n / spb;
    }
    void moveGlide(int n, double spb, const mpc::Transport& tr, bool playing, double ppq0)
    {
        const int kind = getInt(kGlide);
        if (kind == 0) { glideSeg_ = INT64_MIN; glidePhase_ = 0.0; glideFrom_ = glideTo_ = 0; return; }
        const int t = mpc::clamp(getInt(kGlideTime), 0, 5);
        const double beats = t < 2 ? (double)(1 + t) : barBeats(tr) * (double)(1 << (t - 2));
        glideStep_ = 1.0 / (beats * spb);
        int64_t seg = glideSeg_ == INT64_MIN ? 0 : glideSeg_;
        if (playing) { const double x = ppq0 / beats, f = std::floor(x + 1e-9); seg = (int64_t)f; glidePhase_ = std::max(0.0, x - f); }
        else { glidePhase_ += glideSeg_ == INT64_MIN ? 0.0 : glideStep_ * n; if (glidePhase_ >= 1.0) { glidePhase_ -= std::floor(glidePhase_); ++seg; } }
        const int depth = getInt(kGlideDepth);
        if (kind < 3)
        {   // a tide: out over one pass, back over the next
            const int reach = kind == 1 ? -depth : depth; const bool back = (seg & 1) != 0;
            glideFrom_ = back ? reach : 0; glideTo_ = back ? 0 : reach;
        }
        else if (seg != glideSeg_)
        {   // somewhere new every pass, from wherever the last one ended
            static const int jumps[6] = {2, 5, 7, 12, 19, 24};
            int list[13], c = 0; list[c++] = 0;
            for (int j : jumps) if (j <= depth) { list[c++] = j; list[c++] = -j; }
            if (c == 1) { list[c++] = depth; list[c++] = -depth; }
            glideFrom_ = glideTo_;
            int i = (int)((hashBipolar(seg, 3u) * 0.5f + 0.5f) * (float)c) % c;
            if (list[i] == glideFrom_) i = (i + 1) % c;
            glideTo_ = list[i];
        }
        glideSeg_ = seg;
    }
    void findNote(const float* l, const float* r, int n)
    {
        if (getInt(kScale) == 0) { note_ = -1; return; }
        if (frozen_) return;
        for (int k = 0; k < n; ++k) finder_.push(0.5f * ((l ? l[k] : 0.0f) + (r ? r[k] : 0.0f)));
        int found; int64_t age;
        int64_t from = head_;
        if (finder_.work(std::max(12, n / 5), found, age) && found >= 0) { if (found != note_) from = std::max<int64_t>(0, head_ + n - age); note_ = found; }
        for (int64_t c = from >> kNoteShift; c <= (head_ + n - 1) >> kNoteShift; ++c) noteMap_[(size_t)(c & (int64_t)(noteMap_.size() - 1))] = (int8_t)note_;
    }
    // Returns where in this chunk an answer starts, or -1.
    int listenForPhrase(const float* l, const float* r, int n, int answer, double spb, const mpc::Transport& tr, bool playing, double ppq0)
    {
        if (answer == 0) { if (talking_ || waiting_ || phrase_.playing) { talking_ = waiting_ = false; phrase_.reset(); } return -1; }
        const float sense = get(kListen) * 0.01f, gap = get(kGap) * 0.001f * sr_;
        phrase_.setSense(sense);
        const double unit = answer == 3 ? barBeats(tr) : 1.0;
        int at = -1;
        for (int k = 0; k < n; ++k)
        {
            const float x = std::max(std::fabs(l ? l[k] : 0.0f), std::fabs(r ? r[k] : 0.0f));
            if (!phrase_.process(x, head_ + k, sense, gap, sr_)) continue;
            waiting_ = true; nextFrom_ = std::max<int64_t>(0, phrase_.start); nextLen_ = (double)(phrase_.end - nextFrom_);
            onGrid_ = answer > 1 && playing;
            startPpq_ = onGrid_ ? std::ceil((ppq0 + (double)k / spb) / unit - 1e-6) * unit : 0.0;
            at = k;
        }
        if (waiting_)
        {
            int start = std::max(0, at);
            if (onGrid_ && playing)
            {
                const double wait = (startPpq_ - ppq0) * spb;
                if (wait >= (double)n && startPpq_ - ppq0 <= unit * 1.01) start = -1;       // not yet (a song that jumped starts it at once)
                else if (wait < (double)n) start = std::max(start, (int)std::lround(wait));
            }
            if (start >= 0)
            {
                start = std::min(start, n - 1);
                waiting_ = false; talking_ = true;
                ansFrom_ = nextFrom_; ansLen_ = std::max(64.0, nextLen_); ansClock_ = -(double)start;
                // In time, it comes round again on the beat or the bar too.
                const double u = unit * spb, speed = getBool(kScan) ? std::max(0.05, std::fabs((double)get(kScanSpeed) * 0.01)) : 1.0;
                ansPeriod_ = ansLen_ / speed;
                if (onGrid_) ansPeriod_ = std::max(1.0, std::ceil(ansPeriod_ / u - 0.12)) * u;
                at = start;
            }
            else at = -1;
        }
        else at = -1;
        const float rep = get(kRepeats) * 0.01f;
        ansKeep_ = rep < 0.005f ? 0.0f : 0.15f + 0.85f * rep;
        if (talking_)
        {
            const double turns = std::floor((ansClock_ + n) / ansPeriod_);
            if (turns > 0.0 && std::pow(ansKeep_, (float)turns) < 0.03f) talking_ = false;
            if ((double)(head_ - ansFrom_) - ansLen_ > (double)bufFrames_ - 5.0 * sr_) talking_ = false;
        }
        return at;
    }
    // Shuffle inside an answer: the phrase itself is cut on the Divisions.
    bool answerSlice(int at, double x, double divSamp, const BlockParams& bp, float level)
    {
        const int count = std::max(1, (int)std::ceil(ansLen_ / divSamp - 0.1));
        const float amount = get(kShuffle) * 0.01f;
        int j = std::min(count - 1, (int)(x / divSamp + 0.01));
        const bool swapped = rng2_.nextFloat() < amount;
        if (swapped) j = std::min(count - 1, (int)(rng2_.nextFloat() * (float)count));
        const int parts = swapped && rng2_.nextFloat() < 0.7f * (amount - 0.5f) ? (rng2_.nextFloat() < 0.5f ? 2 : 4) : 1;
        Special sp;
        const int64_t src = ansFrom_ + (int64_t)std::llround(j * divSamp);
        sp.lag = (double)(head_ + at - src); sp.slice = true; sp.len = (float)(divSamp / parts) + 0.0015f * sr_;
        if (sp.lag > (double)bufFrames_ - (double)maxBlock_ - 5.0 * sr_) return true;
        if (level > 0.0f) spawn(at, bp, false, -1.0f, 1.0f, &sp, level / normCur_);
        for (int k = 1; k < parts; ++k)
        {
            Pending p;
            p.at = clock_ + at + (int64_t)std::llround(divSamp * k / parts);
            p.src = src; p.gain = level; p.len = sp.len; p.slice = true;
            addPending(p);
        }
        return true;
    }
    void showTurn(int answer)
    {
        const int t = answer == 0 ? 0 : phrase_.playing ? 1 : waiting_ ? 2 : talking_ ? 3 : 0, h = note_ < 0 ? 0 : 1 + note_ % 12;
        if (t != shownTurn_) { shownTurn_ = t; set(kTurn, (float)t); notifyHostParameterChanged(kTurn); }
        if (h != shownHeard_) { shownHeard_ = h; set(kHeard, (float)h); notifyHostParameterChanged(kHeard); }
    }

    // ----- grains that are due later: Hits bursts and Shuffle's repeats -----------------------------
    void addPending(const Pending& p) { if (numPending_ < kMaxPending) pending_[numPending_++] = p; }
    void playPending(int n, BlockParams& bp)
    {
        for (int i = 0; i < numPending_;)
        {
            const Pending p = pending_[i];
            if (p.at >= clock_ + n) { ++i; continue; }
            pending_[i] = pending_[--numPending_];
            const int at = (int)std::max<int64_t>(0, p.at - clock_);
            if (p.src == INT64_MIN) { spawn(at, bp, false, -1.0f, 1.0f, nullptr, p.gain / normCur_); continue; }   // frozen: from the cloud
            Special sp;
            sp.lag = (double)((frozen_ ? frozenHead_ - 1 : head_ + at) - p.src);
            sp.len = p.len; sp.slice = p.slice;
            if (sp.lag >= 0.0) spawn(at, bp, false, -1.0f, 1.0f, &sp, p.gain / normCur_);
        }
    }

    // ----- Hits: one burst, starting just after the hit, every grain replaying it -------------------
    void burst(int at, int pattern, const BlockParams& bp)
    {
        const int count = mpc::clamp(getInt(kHitGrains), 2, 24);
        const float length = get(kHitLength) * 0.001f * sr_;
        const float q = std::pow(0.05f, 1.0f / (float)count);       // each gap this much of the last (Bounce)
        const float overlap = (float)count * bp.sizeSamp / length * winMs_;
        const float level = 1.0f / std::sqrt(std::max(1.0f, overlap));
        for (int i = 0; i < count; ++i)
        {
            const float x = (float)i / (float)count;
            float t;
            if (pattern == 1) t = (float)(i + rng2_.nextFloat()) / (float)count;
            else if (pattern == 2) t = (1.0f - std::pow(q, (float)i)) / (1.0f - std::pow(q, (float)count));
            else t = (std::pow(q, (float)-i) - 1.0f) / (std::pow(q, (float)-count) - 1.0f);
            Pending p;
            p.at = clock_ + at + (int64_t)(0.012f * sr_ + t * length);
            p.src = frozen_ ? INT64_MIN : head_ + at - (int64_t)(0.004f * sr_);
            p.gain = level * std::pow(10.0f, -0.7f * x);            // 14 dB quieter by the end
            p.len = bp.sizeSamp;
            addPending(p);
        }
    }

    // ----- Shuffle: a beat slice ---------------------------------------------------------------------
    // The last bar is cut on the Divisions. A slice normally plays exactly one bar late, so a loop runs on as it
    // was; with the chance set by Shuffle it plays some other slice of that bar instead. Past half way, some of
    // those repeat in halves or quarters.
    bool slice(int at, int64_t idx, bool fromCaught, float divBeats, double divSamp, const BlockParams& bp,
               const mpc::Transport& tr, float cloud)
    {
        const bool caught = frozen_ || fromCaught;
        int count = std::max(4, (int)std::lround(barBeats(tr) / (double)divBeats));
        const double have = (double)(caught ? std::min<int64_t>(frozen_ ? filled_ : lingerFilled_, bufFrames_) - (int64_t)(kFrozenGuardSec * sr_)
                                            : std::min<int64_t>(head_ + at, bufFrames_ - maxBlock_ - 4 * seam_));
        double phase = 0.0;
        if (caught)
        {
            const double x = frozenPpq_ / (double)divBeats;
            phase = (x - std::floor(x)) * divSamp;
        }
        count = std::min(count, (int)std::floor((have - phase) / divSamp));
        if (count < 1) return false;                                 // nothing to cut up yet: an ordinary grain
        const float amount = get(kShuffle) * 0.01f;
        const bool swapped = rng2_.nextFloat() < amount;
        int j = count;
        if (swapped) j = 1 + std::min(count - 1, (int)(rng2_.nextFloat() * (float)count));
        else if (caught)
        {
            const int64_t f = (int64_t)std::floor(frozenPpq_ / (double)divBeats);
            j = (int)((((f - idx) % count) + count) % count);
            if (j < 1) j += count;
        }
        const double lag = phase + (double)j * divSamp - (caught ? 1.0 : 0.0);
        int parts = 1;
        if (swapped && rng2_.nextFloat() < 0.7f * (amount - 0.5f)) parts = rng2_.nextFloat() < 0.5f ? 2 : 4;
        Special sp;
        sp.lag = lag; sp.slice = true;
        sp.len = (float)(divSamp / parts) + 0.0015f * sr_;
        const float gain = cloud / normCur_;
        if (gain <= 0.0f) return true;
        spawn(at, bp, fromCaught, -1.0f, 1.0f, &sp, gain);
        const int64_t src = (caught ? (frozen_ ? frozenHead_ : lingerHead_) - 1 : head_ + at) - (int64_t)std::llround(lag);
        for (int k = 1; k < parts; ++k)
        {
            Pending p;
            p.at = clock_ + at + (int64_t)std::llround(divSamp * k / parts);
            p.src = src; p.gain = cloud; p.len = sp.len; p.slice = true;
            addPending(p);
        }
        return true;
    }

    // ----- the swarm on the panel: brighter with every grain sounding, drifting, still while frozen --
    void showSwarm(int n, float peak)
    {
        int count = 0; for (const Grain& g : grains_) count += g.active ? 1 : 0;
        const float t = peak < 0.003f ? 0.0f : std::min(1.0f, 0.25f + 0.75f * std::log2(1.0f + (float)count) / 5.0f);
        const float dt = (float)n / sr_;
        swarmGlow_ += (1.0f - std::exp(-dt / (t > swarmGlow_ ? 0.06f : 0.35f))) * (t - swarmGlow_);
        const int level = mpc::clamp((int)std::lround(swarmGlow_ * (float)(kSwarmLevels - 1)), 0, kSwarmLevels - 1);
        if (level > 0 && !frozen_) swarmPhase_ += (double)dt * (2.0 + 1.5 * level);
        swarmWait_ -= dt;
        if (swarmWait_ > 0.0f) return;
        const int frame = level * kSwarmPhases + (int)((int64_t)swarmPhase_ % kSwarmPhases);
        if (frame == swarmShown_) return;
        swarmShown_ = frame; swarmWait_ = 0.08f;
        set(kSwarm, (float)frame / (float)(kSwarmLevels * kSwarmPhases - 1));
        notifyHostParameterChanged(kSwarm);
    }

    void advanceDrift(double dPhase)
    {
        driftPhase_ += dPhase;
        if (driftPhase_ >= 1.0)
        {
            const double fl = std::floor(driftPhase_);
            driftSeg_ += (int64_t)fl;
            driftPhase_ -= fl;
        }
    }

    // ----- state ----------------------------------------------------------------------------------
    float sr_ = 44100.0f;
    int maxBlock_ = 512;
    int curN_ = 0;
    std::vector<float> buf_;          // interleaved stereo ring buffer
    int bufFrames_ = 0;
    int64_t mask_ = 0;
    int64_t head_ = 0;                // next frame to write (monotonic; masked on use)
    int64_t frozenHead_ = 0;
    int64_t filled_ = 0;
    int seam_ = 352;
    int releaseCount_ = 0;
    bool frozen_ = false;
    bool lingerActive_ = false;       // drawing grains from the last caught moment after a release
    int64_t lingerHead_ = 0, lingerFilled_ = 0, lingerElapsed_ = 0;
    int lingerSpawns_ = 0;            // grains drawn from a lingering moment (tests read it)
    float follow_ = 0.0f, peakRef_ = 0.0f;   // Tail's input level follower and its recent peak
    int64_t lastLoud_ = 0;                   // the last frame where the input counted as playing
    int64_t segStart_ = 0;                   // where that stretch of playing began
    std::vector<float> envMap_;              // input loudness, one peak per 64 frames, aligned with the buffer
    int64_t envMask_ = 0;

    Grain grains_[kPool];
    int skipped_ = 0;                 // triggers dropped because all grains were busy (tests read it)
    Xorshift32 rng_;
    Xorshift32 rng2_;                 // everything new in 1.2 draws from here, so 1.1 songs roll the same dice

    CleanCopies copies_;
    OnsetDetector onset_;
    Pending pending_[kMaxPending];
    int numPending_ = 0;
    int64_t clock_ = 0;               // frames since reset; keeps counting while frozen
    int chordStep_ = 0;
    int64_t sliceCount_ = 0;
    double frozenPpq_ = 0.0;
    double scanLive_ = 0.0, scanCaught_ = 0.0; bool scanStart_ = false;
    float bloom_ = 0.0f; double bloomNext_ = 0.0;
    float rawPow_ = 0.0f, glowPow_ = 0.0f, glowMatch_ = 1.0f;
    float swarmGlow_ = 0.0f, swarmWait_ = 0.0f; double swarmPhase_ = 0.0; int swarmShown_ = -1;

    // 1.3
    static constexpr int kNoteShift = 10;      // the note map keeps one note per 1024 frames, aligned with the buffer
    NoteFinder finder_; std::vector<int8_t> noteMap_; int note_ = -1;
    PhraseDetector phrase_;
    bool talking_ = false, waiting_ = false, onGrid_ = false;
    int64_t ansFrom_ = 0, nextFrom_ = 0;
    double ansLen_ = 1.0, ansPeriod_ = 1.0, ansClock_ = 0.0, nextLen_ = 1.0, startPpq_ = 0.0;
    float ansKeep_ = 0.0f, duck_ = 1.0f;
    double progClock_ = 0.0; int progSteps_ = 0;
    int glowCount_ = 0; float glowDraw_ = 0.0f;
    int64_t glideSeg_ = INT64_MIN; double glidePhase_ = 0.0, glideStep_ = 0.0; int glideFrom_ = 0, glideTo_ = 0;
    int shownTurn_ = -1, shownHeard_ = -1;

    float winHann_[kWinLen + 1], winFlat_[kWinLen + 1], winPerc_[kWinLen + 1];
    float win_[kWinLen + 1];
    float winMs_ = 0.375f;
    float winShape_ = -1.0f;

    double nextTrig_ = 0.0;
    int64_t lastSyncIdx_ = INT64_MIN;
    bool wasPlaying_ = false, wasSync_ = false;

    double driftPhase_ = 0.0;
    int64_t driftSeg_ = 0;
    float driftPos_ = 0.0f, driftPitch_ = 0.0f;
    bool driftPrimed_ = false;

    std::vector<float> wetL_, wetR_, fbL_, fbR_;
    float dcInL_ = 0, dcInR_ = 0, dcOutL_ = 0, dcOutR_ = 0;
    float fbEnv_ = 0.0f, fbGuard_ = 1.0f;
    Allpass smL_[6], smR_[6];
    SVF lpL_, lpR_, hpL_, hpR_;
    float normCur_ = -1.0f, dryCur_ = -1.0f, wetCur_ = -1.0f, outCur_ = -1.0f;
};

MPC_PLUGIN_ENTRY(Plankton)
