// Bearings - place a sound around your head and move it there, by Groundswell. For headphones.
//
// SPDX-License-Identifier: MIT
//
// One instance per track (or per pad, where the MPC offers a pad insert) puts that sound somewhere around the
// listener - in front, beside, behind, near or far, a little above or below - and, if you like, sends it round a
// path: an orbit, a figure 8, a pendulum, a ping-pong, a slow random drift, a tide that breathes in and out, a
// fly-by, or a step / scatter that jumps on every hit. Locked to the song position, several instances with
// different Phase settings move in formation. Echoes can travel too: each repeat comes back from a new direction.
//
// Signal flow:
//
//   in L, R ─► (Width 0: mono) ─┬───────────────────────── (Split Off) ─────► EMITTER 0 ─┐
//                               └─► crossover (Split On): LOW ─────────────► EMITTER 0 ─┤
//                                                         MID ─────────────► EMITTER 1 ─┼─► wet L/R ─► soft knee ─► mix ─► Output
//                                                         HIGH ────────────► EMITTER 2 ─┤      ▲  ▲      (dry = the untouched
//                                                                                        │      │  │       stereo input)
//                                  each source's room send (pre-delayed, panned) ──────► ROOM ──┘  │
//                                  each source's echo send (encoded where it is) ──────► ECHO ─────┘
//
//   An EMITTER is one position: a direction round the head (azimuth, elevation) and a distance in metres. It holds
//   one SOURCE (the mono input) or, with Width above 0, two: the left input turned Width x 45 degrees to the left
//   of the position and the right input as far to the right, so stereo material keeps its width.
//
//   A SOURCE is rendered through a structural head model (no measured data, no files), after Brown & Duda, "A
//   Structural Model for Binaural Sound Synthesis" (1998), as written up in Lightlike's Binaural Echo (MIT):
//     interaural time   the far ear hears it later: Woodworth's spherical head, (a/c)(theta + sin theta)
//     head shadow       a first-order shelf per ear: brighter facing the sound, darker round the head
//     outer ear         five short echoes whose delays move with elevation and side, plus a shoulder echo
//     behind            the treble of a sound behind you is softened (the outer ear faces forwards)
//     direction colour  a presence lift around 3 kHz in front, a lift around 8 kHz above and a dip below
//     near field        closer than 1 m the level difference between the ears grows
//   Intensity exaggerates all of these (a bigger head, a deeper shadow, stronger ear echoes) because natural
//   cues are subtle in a mix. Mono Safe drops the time difference and the ear echoes (both comb in a mono sum).
//   Every 16 samples the targets are worked out; every parameter ramps there over the next 16.
//
//   Distance (Bearings' own): quieter (-20 dB per decade beyond 1 m at Depth 100, up to +6 dB closer than 1 m),
//   duller (up to 3 octaves of high cut at 10 m), later (sound takes r / 343 s to arrive, scaled by Doppler, so
//   moving towards or away bends the pitch; slew-limited so a jump cannot chirp), and wetter: more of it goes to
//   the room, with less pre-delay (25 ms close, 3 ms far). One shared four-line FDN room.
//
//   The position:
//     azimuth   = Azimuth + path angle                 (path angle smoothed by Glide)
//     elevation = Height  + Tilt x sin(path angle)     (the path tips up on the right, down on the left)
//     distance  = Distance x e^(path in/out + push)    (clamped 0.2..10 m)
//   Sweep scales the path's angle (100 % = all the way round to behind you), Reach its in-and-out (100 % = four
//   times nearer or farther). Fol>Size and Throw scale both; Fol>Push and Throw push the sound away.
//
//   Paths (all start at the set position, in front):
//     Fixed      stays put
//     Orbit      full turns round your head; Reach makes it an ellipse (nearer in front and behind)
//     Figure 8   side to side, in and out twice as fast
//     Pendulum   a swing that comes nearest in the middle
//     Ping-Pong  jumps side to side; Glide rounds the jumps off
//     Drift      a smooth random wander, two octaves of it
//     Tide       straight towards you and away
//     Fly-by     passes along a straight line, nearest at Distance, then back; Sweep sets how far it travels
//     Step       an orbit that moves Step Angle further round on each hit (onset detector) instead of in time
//     Scatter    a new random spot within Sweep / Reach on each hit
//
//   Split (band mode): Linkwitz-Riley 4th-order crossovers at Low Xover and High Xover, the low band phase-aligned
//   with an allpass so the three bands add back up flat. Each band is its own emitter on the same path, offset by
//   Mid Phase / High Phase. A band's Size draws its path in towards the set position (0 = still).
//
//   Echo: a delay running on a horizontal first-order sound field (W, X, F). Each source is encoded where it is
//   when it plays; on every trip round the feedback loop the field turns by Echo Step, so each repeat comes back
//   from a new direction (Step 0: the repeats stay where the sound was, a trail behind a moving one). A lowpass
//   in the loop darkens later repeats. Decoded to four virtual speakers round the head, each heard through the
//   head model (without the ear echoes, which cost most and add least to a repeat). Echo Duck lowers the echoes
//   while the input is loud.
//
//   2.1 (BearingsParts.h): a Place filters what goes in (water, a wall), adds six wall reflections that follow
//   the sound, and sets the room's decay and tone. Flock adds up to three light copies (no ear echoes). Speakers
//   mode is the last step before the soft knee. Whirl and Send Away move the position after Glide.
//
//   Clock: in Sync the phase is the song position divided by the cycle length, plus Phase, so every instance on
//   the same Rate and Phase is in the same place on the same beat. Free runs in Hz. Fol>Rate adds phase on top.
//
// Parameters (frozen since 2.0: append only):
//    0 Output      dB  -24..+12   0      level after everything (the host nudges parameter 0 on load)
//    1 Mix         %   0..100     100    dry stereo / placed
//    2 Azimuth     deg -180..180  Front  where the path is centred, round the head (+ = right, 180 = behind)
//    3 Distance    m   0.2..10    1.0    where the path is centred, near..far
//    4 Height      deg -90..90    Level  where the path is centred, below..above
//    5 Width       %   0..100     30     spread of the input's left and right (100 % = 45 degrees each way)
//    6 Intensity   %   0..100     60     how strongly the head cues are exaggerated (0 = a natural head)
//    7 Depth       %   0..100     60     how strongly distance changes level and tone
//    8 Doppler     %   0..100     25     pitch bend from movement towards / away (0 = none, 100 = real)
//    9 Room        %   0..100     20     room send; the farther the sound, the more of it
//   10 Room Size   %   0..100     40     small booth .. hall (also the decay)
//   11 Mono Safe   Off/On         Off    no interaural delay or ear echoes: nothing combs when summed to mono
//   12 Path        Fixed, Orbit, Figure 8, Pendulum, Ping-Pong, Drift, Tide, Fly-by, Step, Scatter
//   13 Sync        Free / Sync    Sync
//   14 Rate        0..1           2 bars one control for both modes: 0.01..10 Hz, or 16 bars .. 1/16
//   15 Direction   Clockwise / Counter
//   16 Sweep       %   0..100     50     how far round the path reaches each way (100 % = to behind you)
//   17 Reach       %   0..100     30     how far it moves in and out
//   18 Tilt        deg -45..45    0      the path rises on the right (+) or the left (-)
//   19 Phase       deg 0..360     0      where on the path this instance is (formation offset)
//   20 Glide       ms  5..2000    40     smoothing on every move; rounds off Ping-Pong, Step and Scatter
//   21 Step Angle  deg 15..180    90     Step: how far round each hit moves it
//   22 Hit Sens    %   0..100     50     Step / Scatter: how easily a hit is detected
//   23 Fol Attack  ms  1..1000    20     loudness follower
//   24 Fol Release ms  10..5000   400
//   25 Fol Gain    dB  -12..+36   12     raise for quiet sources
//   26 Fol>Size    %   -100..100  0      louder = bigger path (+) or smaller (-)
//   27 Fol>Rate    %   -100..100  0      louder = moves faster (+) or slower / backwards (-)
//   28 Fol>Push    %   -100..100  0      louder = pushed away (+) or pulled close (-)
//   29 Throw       %   0..100     0      manual fling for a Q-Link: out fast, drifts back over ~1.5 s
//   30 Split       Off / On       Off    three-band mode
//   31 Low Xover   Hz  60..1000   200
//   32 High Xover  Hz  1000..10000 2500
//   33 Low Size    %   0..100     0      each band's share of the path (0 = the bass stays put)
//   34 Mid Size    %   0..100     100
//   35 High Size   %   0..100     100
//   36 Mid Phase   deg 0..360     120    each band's offset along the path
//   37 High Phase  deg 0..360     240
//   38 Echo        %   0..100     0      echo level (0 = off)
//   39 Echo Time   ms  20..2000   375    time between repeats (Echo Sync Free)
//   40 Echo Sync   Free / Sync    Sync
//   41 Echo Div    1/32 .. 1 bar  1/8D   time between repeats (Echo Sync Sync)
//   42 Feedback    %   0..95      50     how many repeats
//   43 Echo Step   deg -180..180  R 90   how far each repeat turns (0 = stays put, 180 = front / back)
//   44 Damping     %   0..100     40     how fast the repeats darken
//   45 Echo Duck   %   0..100     0      echoes dip while the input is loud (uses the follower)
//   46 Az Now      meter (not saved, not automatable): where the sound is now, degrees (mid band in Split)
//   47 Dist Now    meter: metres
//   48..63 Dot 1..16  meters for the skin's globe: the ring round the head seen from behind, cut into 16 rows
//                  from in front to behind; the row the sound is in holds its left-right position as
//                  (column + 1) / 32, every other row holds 0 (no dot)
//
//   64 Listen On   Phones / Speakers / Small   Speakers: 30 degrees either side of you; Small: a box or laptop.
//                  Takes away what each ear hears of the other side's speaker
//   65 Place       Room (2.0's), Studio, Hall, Cave, Street, Underwater, Next Door
//   66 Walls       %   0..100     60     the place's six reflections (Room has none)
//   67 Whirl       hold (not saved)      spirals in and spins faster and faster; let go and it slows down to home
//   68 Whirl Time  s   0.2..8     2      how long it takes to wind up
//   69 Whirl Speed /s  0.5..8     4      turns a second at full speed
//   70 Send Away   hold (not saved)      flies off to 10 m and leaves only the room; let go and it rushes back
//   71 Away Time   s   0.2..8     2
//   72 Return      s   0.1..8     0.7    how long both held moves take to come home
//   73 Dance       Off / 8 patterns      sixteen steps in time, in place of the Path
//   74 Dance Step  1/2 .. 1/32    1/16
//   75 Dance Size  %   0..100     100    how far the steps reach round you (Reach: in and out)
//   76 Flock       Off, 2, 3, 4          copies, each on the path at its own place (not in Split)
//   77 Fan         %   0..100     100    how far apart they are (100 = evenly all round)
//   78 Stray       %   0..100     20     how far the copies wander by themselves
//   79 El Now      meter: height, degrees
//
// CPU: per source a short delay read at two points, plus six ear-echo taps per ear when Mono Safe is off, two
// first-order filters per ear and two peaking EQs; Width doubles the sources, Split triples them. The room is
// four delay lines and four allpasses; the echo three delay lines and four light virtual speakers, and it is
// skipped entirely while Echo is at 0 and its tail has died. Position maths runs every 16 samples.

#include "BearingsParts.h"

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/biquad.h"
#include "dsp/delay_line.h"
#include "dsp/onepole.h"
#include "dsp/smoother.h"
#include "dsp/tempo.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <utility>
#include <vector>

using namespace mpc::dsp;

namespace {

enum ParamIndex
{
    kOutput = 0, kMix, kAzimuth, kDistance, kHeight, kWidth, kIntensity, kDepth, kDoppler, kRoom, kRoomSize, kMonoSafe,
    kPath, kSync, kRate, kDirection, kSweep, kReach, kTilt, kPhase, kGlide, kStepAngle, kHitSens,
    kFolAttack, kFolRelease, kFolGain, kFolSize, kFolRate, kFolPush, kThrow,
    kSplit, kLowXover, kHighXover, kLowSize, kMidSize, kHighSize, kMidPhase, kHighPhase,
    kEcho, kEchoTime, kEchoSync, kEchoDiv, kFeedback, kEchoStep, kDamping, kEchoDuck,
    kAzNow, kDistNow,
    kDot0, kDotLast = kDot0 + 15,
    kListen, kPlace, kWalls, kWhirl, kWhirlTime, kWhirlSpeed, kAway, kAwayTime, kReturn,
    kDance, kDanceStep, kDanceSize, kFlock, kFan, kStray, kElNow,
    kNumParams
};

enum Path { kFixed = 0, kOrbit, kFigure8, kPendulum, kPingPong, kDrift, kTide, kFlyBy, kStep, kScatter };

constexpr int kCtrl = 16;                      // control-rate interval in samples
constexpr int kDotRows = 16, kDotCols = 32;    // the skin's globe: rows in front..behind, columns left..right
constexpr float kRingInner = 0.28f;            // the globe: the nearest distance is drawn this far out from the head
constexpr int kMaxEmitters = 3;                // one per band in Split
constexpr int kMaxExtra = 3;                   // Flock: copies beside the first
constexpr float kExtraSeconds[kMaxExtra] = { 0.0113f, 0.0171f, 0.0229f };   // each copy a little later: no comb
constexpr float kWhirlLog = -0.7985077f;       // Whirl spirals in to 0.45 m (or stays closer): ln 0.45

// Rate in Sync mode: slowest to fastest, so turning the knob up always speeds it up.
struct SyncDiv { const char* name; float beats; };
constexpr SyncDiv kSyncDivs[] = {
    {"16 bars", 64.0f}, {"8 bars", 32.0f}, {"4 bars", 16.0f}, {"2 bars", 8.0f}, {"1 bar", 4.0f}, {"1/2D", 3.0f},
    {"1/2", 2.0f}, {"1/4D", 1.5f}, {"1/4", 1.0f}, {"1/8D", 0.75f}, {"1/4T", 0.66667f}, {"1/8", 0.5f},
    {"1/8T", 0.33333f}, {"1/16", 0.25f}
};
constexpr int kNumSyncDivs = (int)(sizeof(kSyncDivs) / sizeof(kSyncDivs[0]));
inline int syncIndex(float rate01) { return mpc::clamp((int)std::lround(rate01 * (kNumSyncDivs - 1)), 0, kNumSyncDivs - 1); }
inline float syncPos(int index) { return (float)index / (float)(kNumSyncDivs - 1); }   // for programs
inline float freeHz(float rate01) { return 0.01f * std::pow(1000.0f, mpc::clamp(rate01, 0.0f, 1.0f)); }
inline float freePos(float hz) { return std::log(hz / 0.01f) / std::log(1000.0f); }       // for programs

// Echo Div: shortest to longest.
constexpr SyncDiv kEchoDivs[] = {
    {"1/32", 0.125f}, {"1/16T", 0.16667f}, {"1/16", 0.25f}, {"1/16D", 0.375f}, {"1/8T", 0.33333f}, {"1/8", 0.5f},
    {"1/8D", 0.75f}, {"1/4T", 0.66667f}, {"1/4", 1.0f}, {"1/4D", 1.5f}, {"1/2", 2.0f}, {"1 bar", 4.0f}
};
constexpr SyncDiv kDanceDivs[] = { {"1/2", 2.0f}, {"1/4", 1.0f}, {"1/8", 0.5f}, {"1/8T", 0.33333f}, {"1/16", 0.25f}, {"1/16T", 0.16667f}, {"1/32", 0.125f} };
constexpr int kNumDanceDivs = (int)(sizeof(kDanceDivs) / sizeof(kDanceDivs[0]));
constexpr int kNumEchoDivs = (int)(sizeof(kEchoDivs) / sizeof(kEchoDivs[0]));
enum EchoDivIndex { kE32 = 0, kE16T, kE16, kE16D, kE8T, kE8, kE8D, kE4T, kE4, kE4D, kE2, kE1 };

// ---- the head (Brown & Duda's structural model, after Lightlike's Binaural Echo, MIT) -------------------------
constexpr float kHeadA = 0.0875f;              // head radius, m
constexpr float kSound = 343.0f;               // speed of sound, m/s
constexpr int kNumPinna = 5, kTaps = kNumPinna + 1;   // five outer-ear echoes and a shoulder echo
constexpr float kPinnaRho[kNumPinna] = { 0.5f, -1.0f, 0.5f, -0.25f, 0.25f };   // reflection gains
constexpr float kPinnaA[kNumPinna] = { 1.0f, 5.0f, 5.0f, 5.0f, 5.0f };         // delay shape, samples at 44.1 kHz
constexpr float kPinnaB[kNumPinna] = { 2.0f, 4.0f, 7.0f, 11.0f, 13.0f };
constexpr float kPinnaD = 0.85f;
constexpr float kPinnaAmount = 0.45f;          // ear-echo level at Intensity 0 (tames the comb)
constexpr float kMaxSpreadDeg = 45.0f;         // Width 100: each input channel this far from the position
// The ears' gains are normalised so a source straight in front at 1 m comes out at unity at 1 kHz (measured by
// the test suite; see placetest "Centre").
constexpr float kHeadNorm = 1.49f;

// ---- distance and the room ------------------------------------------------------------------------------------
constexpr float kMinDist = 0.2f, kMaxDist = 10.0f;
constexpr float kFarDb = 20.0f;                // Depth 100: this much quieter per decade beyond 1 m
constexpr float kNearDb = 6.0f;                // Depth 100: this much louder at 0.2 m
constexpr float kAirOct = 3.0f;                // Depth 100: this many octaves of high cut at 10 m
constexpr float kMaxPropSeconds = kMaxDist / kSound;
constexpr float kPreNearSeconds = 0.025f;      // room pre-delay for a near source...
constexpr float kPreFarSeconds = 0.003f;       // ...and a far one
constexpr float kReachLog = 1.3862944f;        // Reach 100: ln 4, four times nearer or farther
constexpr float kPushLog = 1.7917595f;         // a full push: ln 6
constexpr float kMaxItdSeconds = 0.0012f;      // Woodworth at the side, exaggerated 1.8x, rounded up
constexpr float kMaxTapSeconds = 0.0016f;      // the longest ear / shoulder echo
constexpr float kEchoMaxSeconds = 6.0f;        // 1 bar at 40 bpm
constexpr int kNumSpk = 4;                     // the echo's virtual speakers: +/-45, +/-135 degrees

struct Vec3 { float x = 0.0f, y = 0.0f, f = 1.0f; };   // x = right, y = up, f = front
inline Vec3 dirFrom(float azDeg, float elDeg)
{
    const float az = azDeg * (kPi / 180.0f), el = elDeg * (kPi / 180.0f);
    Vec3 v; v.x = std::cos(el) * std::sin(az); v.y = std::sin(el); v.f = std::cos(el) * std::cos(az);
    return v;
}
inline float wrap180(float deg)
{
    deg = std::fmod(deg + 180.0f, 360.0f);
    if (deg < 0.0f) deg += 360.0f;
    return deg - 180.0f;
}
inline float distanceFar01(float r)   // 0 at 0.2 m .. 1 at 10 m, log
{
    return clamp(std::log(r * (1.0f / kMinDist)) * (1.0f / 3.9120230f), 0.0f, 1.0f);   // ln(10 / 0.2)
}

// Deterministic random value in -1..1 for step n, so a synced Drift walks the same way each time the song plays.
inline float hashBipolar(int64_t n, uint32_t seed)
{
    uint32_t x = (uint32_t)n * 0x9E3779B1u ^ (uint32_t)(n >> 32) ^ seed;
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return (float)(x >> 8) * (2.0f / 16777216.0f) - 1.0f;
}
inline float smoothRandom(double cycles, uint32_t seed)
{
    const double fl = std::floor(cycles);
    const float t = (float)(cycles - fl);
    const float s = t * t * (3.0f - 2.0f * t);
    const int64_t n = (int64_t)fl;
    return lerp(hashBipolar(n, seed), hashBipolar(n + 1, seed), s);
}

// The swinging paths at absolute position `cycles` (turns): u = side to side, v = in (-1) and out (+1), both
// -1..1. Orbit, Fly-by, Step and Scatter are worked out by the caller.
inline void pathAt(int path, double cycles, float& u, float& v)
{
    const float p = (float)(cycles - std::floor(cycles));
    const float a = kTwoPi * p;
    switch (path)
    {
        case kFigure8:  u = std::sin(a); v = std::sin(2.0f * a); break;
        case kPendulum: u = std::sin(a); v = 2.0f * u * u - 1.0f; break;
        case kPingPong: u = p < 0.5f ? -1.0f : 1.0f; v = 0.0f; break;
        case kDrift:
            u = 0.75f * smoothRandom(cycles, 0x68E31DA4u) + 0.25f * smoothRandom(cycles * 2.37, 0x1B56C4E9u);
            v = 0.75f * smoothRandom(cycles, 0x2545F491u) + 0.25f * smoothRandom(cycles * 2.37, 0x7A3F9D21u);
            u = clamp(u * 1.3f, -1.0f, 1.0f); v = clamp(v * 1.3f, -1.0f, 1.0f);   // a walk rarely reaches the edges
            break;
        case kTide:     u = 0.0f; v = -std::cos(a); break;
        case kFixed:
        default:        u = 0.0f; v = 0.0f; break;
    }
}

// Soft knee above -3 dBFS so a loud source close to one ear cannot clip harshly. Transparent below 0.7.
inline float softKnee(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.7f) return x;
    const float y = 0.7f + 0.3f * fastTanh((a - 0.7f) * (1.0f / 0.3f));
    return x < 0.0f ? -y : y;
}

// Peaking EQ (RBJ cookbook), transposed direct form II.
struct Peak
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
    void set(float hz, float q, float dB, float sampleRate)
    {
        hz = clamp(hz, 20.0f, 0.45f * sampleRate);
        const float A = std::pow(10.0f, dB / 40.0f);
        const float w = kTwoPi * hz / sampleRate;
        const float alpha = std::sin(w) / (2.0f * q), c = std::cos(w);
        const float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0; b1 = -2.0f * c / a0; b2 = (1.0f - alpha * A) / a0;
        a1 = -2.0f * c / a0;          a2 = (1.0f - alpha / A) / a0;
    }
    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = flushDenormal(b1 * x - a1 * y + z2);
        z2 = flushDenormal(b2 * x - a2 * y);
        return y;
    }
    void reset() { z1 = z2 = 0.0f; }
};

// A Schroeder allpass: diffuses the room's input so the tail starts dense instead of as a flutter.
struct Allpass
{
    std::vector<float> buf;
    int len = 1, pos = 0;
    void prepare(int n) { len = n < 1 ? 1 : n; buf.assign((size_t)len, 0.0f); pos = 0; }
    void reset() { for (float& b : buf) b = 0.0f; pos = 0; }
    float process(float x, float g)
    {
        const float d = buf[(size_t)pos];
        const float w = x + g * d;
        buf[(size_t)pos] = flushDenormal(w);
        if (++pos >= len) pos = 0;
        return d - g * w;
    }
};

// The room: a four-line feedback delay network (Hadamard mixing), as in Tidepools, with Size scaling the line
// lengths and the decay. Left input feeds lines 0 and 3, right feeds 1 and 2, so the first reflections come from
// the source's side.
class Room
{
public:
    static constexpr int kLines = 4;
    void prepare(double sampleRate)
    {
        sr_ = (float)sampleRate;
        const float scale = sr_ / 44100.0f;
        static constexpr int kLengths[kLines] = { 1931, 2749, 3671, 4493 };
        for (int i = 0; i < kLines; ++i)
        {
            maxLen_[i] = (float)kLengths[i] * scale;
            line_[i].prepare((int)maxLen_[i] + 8);
            damp_[i].setCutoff(6500.0f, sampleRate);
        }
        dampHz_ = 6500.0f;
        fbGlide_ = 1.0f - std::exp(-1.0f / (0.03f * sr_));
        static constexpr int kDiff[4] = { 142, 379, 107, 277 };
        for (int i = 0; i < 4; ++i) diff_[i].prepare((int)((float)kDiff[i] * scale));
        size_.snap(0.4f);
        reset();
    }
    void reset()
    {
        for (int i = 0; i < kLines; ++i) { line_[i].reset(); damp_[i].reset(); }
        for (Allpass& a : diff_) a.reset();
        glide_ = 0; rtWas_ = -1.0f;
    }
    // Once per block: Size 0..1 sets the line lengths (glided, so turning it only bends the tail) and the decay.
    // A place brings its own decay and treble limit; Size scales them.
    void setSize(float size01, int numFrames, const bearings::PlaceSpec& place)
    {
        size_.setTarget(clamp(size01, 0.0f, 1.0f), numFrames);
        const float s = size_.target();
        const float rt60 = place.rt > 0.0f ? place.rt * (0.4f + 1.5f * s) : 0.35f + 2.4f * s * s;   // seconds
        const float lenScale = 0.25f + 0.75f * s;
        for (int i = 0; i < kLines; ++i)
            fbTo_[i] = std::pow(10.0f, -3.0f * (maxLen_[i] * lenScale) / (rt60 * sr_));
        if (place.rt != rtWas_) { if (rtWas_ >= 0.0f) glide_ = (int)(0.15f * sr_); rtWas_ = place.rt; }
        if (glide_ <= 0) for (int i = 0; i < kLines; ++i) fb_[i] = fbTo_[i];
        const float hz = place.damp > 0.0f ? place.damp : 6500.0f;
        if (hz != dampHz_)
        {
            if (glide_ <= 0) { dampHz_ = hz; for (OnePoleLP& d : damp_) d.setCutoff(hz, sr_); }
            else             // the treble limit follows, a step per block
            {
                dampHz_ += (1.0f - std::exp(-(float)numFrames / (0.03f * sr_))) * (hz - dampHz_);
                for (OnePoleLP& d : damp_) d.setCutoff(dampHz_, sr_);
            }
        }
    }
    void process(float inL, float inR, float& outL, float& outR)
    {
        const float lenScale = 0.25f + 0.75f * size_.next();
        if (glide_ > 0)   // a new place: its decay and tone come in over 150 ms
        {
            --glide_;
            for (int i = 0; i < kLines; ++i) fb_[i] += fbGlide_ * (fbTo_[i] - fb_[i]);
        }
        float v[kLines];
        for (int i = 0; i < kLines; ++i) v[i] = line_[i].readLinear(maxLen_[i] * lenScale);
        const float a = v[0] + v[1], b = v[2] + v[3], c = v[0] - v[1], d = v[2] - v[3];
        const float m[kLines] = { 0.5f * (a + b), 0.5f * (c + d), 0.5f * (a - b), 0.5f * (c - d) };
        const float dl = diff_[2].process(diff_[0].process(inL, 0.6f), 0.6f);
        const float dr = diff_[3].process(diff_[1].process(inR, 0.6f), 0.6f);
        const float in[kLines] = { dl, dr, dr, dl };
        for (int i = 0; i < kLines; ++i)
            line_[i].write(flushDenormal(in[i] + damp_[i].process(m[i]) * fb_[i]));
        outL = 0.5f * (v[0] + v[2] - v[3]);
        outR = 0.5f * (v[1] + v[3] - v[2]);
    }

private:
    DelayLine line_[kLines];
    OnePoleLP damp_[kLines];
    Allpass diff_[4];
    float maxLen_[kLines] = {}, fb_[kLines] = {}, fbTo_[kLines] = {}, fbGlide_ = 1.0f, rtWas_ = -1.0f;
    int glide_ = 0;
    LinearRamp size_;
    float sr_ = 44100.0f, dampHz_ = 6500.0f;
};

// One ear's view of a sound from direction d (unit vector). side = -1 left ear, +1 right ear. nearField 0..1
// (closer than 1 m), k = Intensity 0..1. The delays and gains are what Source ramps towards.
struct EarTarget
{
    float itd = 0.0f;                          // samples, this ear only (the near ear gets 0)
    float tapD[kTaps] = {}, tapG[kTaps] = {};  // ear and shoulder echoes, relative to the direct sound
    float b0 = 1.0f, b1 = 0.0f;                // head shadow shelf (a1 is the same for every direction)
    float rear = 0.0f;                         // treble softening for a sound behind (0..1)
    float gain = 1.0f;                         // level difference between the ears, before distance
};

inline float woodworthSeconds(float x)
{
    const float lateral = std::fabs(std::asin(clamp(x, -1.0f, 1.0f)));
    return (kHeadA / kSound) * (lateral + std::sin(lateral));
}

void headEar(EarTarget& p, const Vec3& d, float side, float sr, float nearField, float k, bool monoSafe, bool echoes)
{
    const float lx = clamp(d.x * side, -1.0f, 1.0f);           // +1 = straight at this ear, -1 = the other side
    p.itd = (!monoSafe && lx < 0.0f) ? woodworthSeconds(d.x) * (1.0f + 0.8f * k) * sr : 0.0f;

    // Head shadow: H(s) = (1 + alpha s T) / (1 + s T), T = a / 2c; alpha 2 (+6 dB treble) facing the ear, down
    // to alpha_min 150 degrees round the head. Bilinear transform.
    const float theta = std::acos(lx);
    const float aMin = 0.1f * (1.0f - 0.6f * nearField) * (1.0f - 0.7f * k);
    const float alpha = clamp((1.0f + aMin * 0.5f) + (1.0f - aMin * 0.5f) * std::cos(theta * (180.0f / 150.0f)), 0.05f, 2.0f);
    const float tk = (kHeadA / kSound) * sr, n = 1.0f / (1.0f + tk);
    p.b0 = (1.0f + alpha * tk) * n;
    p.b1 = (1.0f - alpha * tk) * n;

    // Ear echoes: phi folds the rear onto the front hemisphere (front and back are told apart by `rear`).
    if (echoes && !monoSafe)
    {
        float phi = std::atan2(d.y, d.f) * (180.0f / kPi);         // 0 = front, 90 = up
        if (phi > 90.0f) phi = 180.0f - phi;
        if (phi < -90.0f) phi = -180.0f - phi;
        const float earAz = std::asin(lx);                        // + = towards this ear
        const float cosHalf = std::cos(earAz * 0.5f);
        const float s = std::sin(kPinnaD * (90.0f - phi) * (kPi / 180.0f));
        const float srScale = sr / 44100.0f;
        for (int i = 0; i < kNumPinna; ++i)
        {
            p.tapD[i] = std::fabs(kPinnaA[i] * cosHalf * s + kPinnaB[i]) * srScale;
            p.tapG[i] = kPinnaRho[i] * (kPinnaAmount + 0.35f * k);
        }
        // Shoulder: about 0.3..1.4 ms, fading out for sounds below the ear.
        const float thS = earAz * (180.0f / kPi);
        float tsh = 1.2f * (180.0f - thS) / 180.0f;
        const float q = (phi - 80.0f) * 180.0f / (180.0f + thS);
        tsh = clamp(tsh * (1.0f - 0.00004f * q * q), 0.3f, 1.4f);
        p.tapD[kNumPinna] = tsh * 0.001f * sr;
        p.tapG[kNumPinna] = 0.25f * clamp((phi + 45.0f) / 45.0f, 0.0f, 1.0f);
    }
    else
        for (int i = 0; i < kTaps; ++i) { p.tapD[i] = 1.0f; p.tapG[i] = 0.0f; }

    // Level difference: the +6 dB treble shelf facing the ear makes a side source brighter; 1 / (1 + 0.2|x|) keeps
    // the broadband level of a move from front to side within about 1.5 dB (both ears together). Near field and
    // Intensity widen the difference; -1.9 dB at full Intensity keeps the front level steady.
    const float nearSide = std::fmax(0.0f, lx), farSide = std::fmax(0.0f, -lx);
    p.gain = 0.62f / (1.0f + 0.2f * std::fabs(d.x)) * std::pow(10.0f, -0.095f * k)   // Intensity: level-neutral
           * (1.0f + nearField * (0.35f * nearSide - 0.5f * farSide))
           * (1.0f + k * (0.25f * nearSide - 0.55f * farSide));
    p.rear = (0.55f + 0.35f * k) * std::fmax(0.0f, -d.f);
}

// One input signal at one point. Before the delay: direction colour (two peaking EQs) and air (a one-pole low-
// pass). Per ear: a delay tap (propagation + interaural), the ear and shoulder echoes, the head-shadow shelf, the
// rear treble softening and a gain. Plus a pre-delayed, panned send to the room, and an encoded send to the echo.
// Targets are set every 16 samples and ramped towards, so the per-sample work is adds, multiplies and reads.
struct Source
{
    std::vector<float> buf;
    int mask = 0, pos = 0;
    float maxTap = 0.0f;
    Peak eqF, eqH;
    float eqFDb = 1.0e9f, eqHDb = 1.0e9f;
    float airY = 0.0f, airC = 1.0f, airCInc = 0.0f;
    float send = 0.0f, sendInc = 0.0f, encX = 0.0f, encXInc = 0.0f, encF = 1.0f, encFInc = 0.0f;
    float base[2] = {}, baseInc[2] = {};
    float tapD[2][kTaps] = {}, tapDInc[2][kTaps] = {}, tapG[2][kTaps] = {}, tapGInc[2][kTaps] = {};
    float b0[2] = { 1.0f, 1.0f }, b0Inc[2] = {}, b1[2] = {}, b1Inc[2] = {};
    float rear[2] = {}, rearInc[2] = {}, gain[2] = {}, gainInc[2] = {};
    float x1[2] = {}, y1[2] = {}, lp[2] = {};
    float roomTap = 0.0f, roomTapInc = 0.0f, roomG[2] = {}, roomGInc[2] = {};
    bool taps = false;
    bool fresh = true;                             // just cleared: jump to the first targets instead of ramping
    float prop = 0.0f, pre = 0.0f, itd[2] = {};   // slewed delay targets, samples

    void prepare(int maxTapSamples)
    {
        int size = 16;
        while (size < maxTapSamples + 4) size <<= 1;
        buf.assign((size_t)size, 0.0f);
        mask = size - 1;
        maxTap = (float)maxTapSamples;
        pos = 0;
    }
    void clear()
    {
        for (float& b : buf) b = 0.0f;
        pos = 0;
        airY = 0.0f;
        fresh = true;
        eqF.reset(); eqH.reset();
        for (int e = 0; e < 2; ++e) x1[e] = y1[e] = lp[e] = 0.0f;
    }
    float read(float d) const
    {
        d = d < 1.0f ? 1.0f : (d > maxTap ? maxTap : d);
        const int i = (int)d;
        const float f = d - (float)i;
        const float a = buf[(size_t)((pos - i) & mask)], b = buf[(size_t)((pos - i - 1) & mask)];
        return a + (b - a) * f;
    }
    // Adds this source's ears to l / r and its room send to rl / rr; returns its echo send (encoded by the caller).
    float process(float in, float a1, float rearC, bool withRoom, float& l, float& r, float& rl, float& rr)
    {
        airC += airCInc;
        airY = flushDenormal(airY + airC * (eqH.process(eqF.process(in)) - airY));
        buf[(size_t)pos] = airY;
        for (int e = 0; e < 2; ++e)
        {
            base[e] += baseInc[e];
            float x = read(base[e]);
            for (int k = 0; k < kTaps; ++k) { tapD[e][k] += tapDInc[e][k]; tapG[e][k] += tapGInc[e][k]; }
            if (taps)
                for (int k = 0; k < kTaps; ++k) x += tapG[e][k] * read(base[e] + tapD[e][k]);
            b0[e] += b0Inc[e]; b1[e] += b1Inc[e];
            const float y = b0[e] * x + b1[e] * x1[e] - a1 * y1[e];
            x1[e] = x;
            y1[e] = flushDenormal(y);
            lp[e] = flushDenormal(lp[e] + rearC * (y - lp[e]));
            rear[e] += rearInc[e];
            gain[e] += gainInc[e];
            (e == 0 ? l : r) += (y - rear[e] * (y - lp[e])) * gain[e];
        }
        roomTap += roomTapInc;
        roomG[0] += roomGInc[0];
        roomG[1] += roomGInc[1];
        if (withRoom)
        {
            const float s = read(roomTap);
            rl += s * roomG[0];
            rr += s * roomG[1];
        }
        send += sendInc; encX += encXInc; encF += encFInc;
        pos = (pos + 1) & mask;
        return airY * send;
    }
};

// One place: a direction and a distance, and the one or two sources rendered there.
struct Emitter
{
    Source src[2];
    float sAz = 0.0f, sLog = 0.0f;    // the path, smoothed: degrees round, log distance in / out
    Vec3 dir;                         // where it is now
    float r = 1.0f;
    float late = 0.0f;                // samples: a Flock copy trails the first
    bool light = false;               // no ear echoes (Flock copies)
};

// The echo: a delay on a horizontal first-order sound field (W, X = right, F = front), turned by Echo Step and
// low-passed on every trip round the loop.
struct EchoLoop
{
    std::vector<float> buf[3];
    int mask = 0, pos = 0;
    float lp[3] = {};

    void prepare(int maxDelay)
    {
        int n = 16;
        while (n < maxDelay + 4) n <<= 1;
        for (auto& b : buf) b.assign((size_t)n, 0.0f);
        mask = n - 1;
        reset();
    }
    void reset()
    {
        for (auto& b : buf) for (float& v : b) v = 0.0f;
        lp[0] = lp[1] = lp[2] = 0.0f;
        pos = 0;
    }
    int maxDelay() const { return mask - 3; }
    void process(const float in[3], float delay, float c, float s, float fb, float dampC, float out[3])
    {
        const int di = (int)delay;
        const float fr = delay - (float)di;
        float d[3];
        for (int ch = 0; ch < 3; ++ch)
        {
            const float a = buf[ch][(size_t)((pos - di) & mask)];
            const float b = buf[ch][(size_t)((pos - di - 1) & mask)];
            d[ch] = a + (b - a) * fr;
        }
        // Turning a direction by theta: x' = x cos + f sin, f' = f cos - x sin.
        const float rot[3] = { d[0], d[1] * c + d[2] * s, d[2] * c - d[1] * s };
        pos = (pos + 1) & mask;
        for (int ch = 0; ch < 3; ++ch)
        {
            lp[ch] = flushDenormal(lp[ch] + dampC * (rot[ch] - lp[ch]));
            out[ch] = lp[ch];
            buf[ch][(size_t)pos] = flushDenormal(in[ch] + fb * lp[ch]);
        }
    }
};

// A virtual speaker for the echo: a fixed direction heard through the head model (no ear echoes).
struct Speaker
{
    float buf[256] = {};
    int pos = 0;
    float sx = 0.0f, sf = 1.0f;
    EarTarget ear[2];
    float x1[2] = {}, y1[2] = {}, lp[2] = {};
    void reset()
    {
        for (float& b : buf) b = 0.0f;
        pos = 0;
        for (int e = 0; e < 2; ++e) x1[e] = y1[e] = lp[e] = 0.0f;
    }
    float read(float d) const
    {
        d = clamp(d, 0.0f, 250.0f);
        const int i = (int)d;
        const float f = d - (float)i;
        const float a = buf[(pos - i) & 255], b = buf[(pos - i - 1) & 255];
        return a + (b - a) * f;
    }
    void process(float in, float a1, float rearC, float& l, float& r)
    {
        pos = (pos + 1) & 255;
        buf[pos] = in;
        for (int e = 0; e < 2; ++e)
        {
            const EarTarget& t = ear[e];
            const float x = read(t.itd);
            const float y = t.b0 * x + t.b1 * x1[e] - a1 * y1[e];
            x1[e] = x;
            y1[e] = flushDenormal(y);
            lp[e] = flushDenormal(lp[e] + rearC * (y - lp[e]));
            (e == 0 ? l : r) += (y - t.rear * (y - lp[e])) * t.gain;
        }
    }
};

std::vector<std::string> pathNames()
{
    return {"Fixed", "Orbit", "Figure 8", "Pendulum", "Ping-Pong", "Drift", "Tide", "Fly-by", "Step", "Scatter"};
}
std::vector<std::string> placeNames()
{
    std::vector<std::string> v;
    for (const bearings::PlaceSpec& p : bearings::kPlaces) v.push_back(p.name);
    return v;
}
std::vector<std::string> danceNames()
{
    std::vector<std::string> v{"Off"};
    for (const bearings::DancePattern& p : bearings::kDances) v.push_back(p.name);
    return v;
}
std::vector<std::string> danceDivNames()
{
    std::vector<std::string> v;
    for (const SyncDiv& d : kDanceDivs) v.push_back(d.name);
    return v;
}
std::vector<std::string> echoDivNames()
{
    std::vector<std::string> v;
    for (const SyncDiv& d : kEchoDivs) v.push_back(d.name);
    return v;
}

} // namespace

class Bearings : public mpc::Plugin
{
public:
    Bearings() : mpc::Plugin(makeInfo())
    {
        addParam(mpc::floatParam ("output",    "Output",      -24.0f, 12.0f,   0.0f,   "dB", 1));
        addParam(mpc::floatParam ("mix",       "Mix",         0.0f,   100.0f,  100.0f, "%",  0));
        addParam(mpc::floatParam ("azimuth",   "Azimuth",     -180.0f, 180.0f, 0.0f,   "",   0));   // text from formatValue
        addParam(mpc::logParam   ("distance",  "Distance",    kMinDist, kMaxDist, 1.0f, "",  2));   // text from formatValue
        addParam(mpc::floatParam ("height",    "Height",      -90.0f, 90.0f,   0.0f,   "",   0));
        addParam(mpc::floatParam ("width",     "Width",       0.0f,   100.0f,  30.0f,  "%",  0));
        addParam(mpc::floatParam ("intensity", "Intensity",   0.0f,   100.0f,  60.0f,  "%",  0));
        addParam(mpc::floatParam ("depth",     "Depth",       0.0f,   100.0f,  60.0f,  "%",  0));
        addParam(mpc::floatParam ("doppler",   "Doppler",     0.0f,   100.0f,  25.0f,  "%",  0));
        addParam(mpc::floatParam ("room",      "Room",        0.0f,   100.0f,  20.0f,  "%",  0));
        addParam(mpc::floatParam ("room_size", "Room Size",   0.0f,   100.0f,  40.0f,  "%",  0));
        addParam(mpc::boolParam  ("mono_safe", "Mono Safe",   false));
        addParam(mpc::choiceParam("path",      "Path",        pathNames(), kOrbit));
        addParam(mpc::choiceParam("sync",      "Sync",        {"Free", "Sync"}, 1));
        addParam(mpc::floatParam ("rate",      "Rate",        0.0f,   1.0f,    syncPos(3), "", 3));   // text from formatValue
        addParam(mpc::choiceParam("direction", "Direction",   {"Clockwise", "Counter"}, 0));
        addParam(mpc::floatParam ("sweep",     "Sweep",       0.0f,   100.0f,  50.0f,  "%",  0));
        addParam(mpc::floatParam ("reach",     "Reach",       0.0f,   100.0f,  30.0f,  "%",  0));
        addParam(mpc::floatParam ("tilt",      "Tilt",        -45.0f, 45.0f,   0.0f,   "",   0));
        addParam(mpc::floatParam ("phase",     "Phase",       0.0f,   360.0f,  0.0f,   "deg", 0));
        addParam(mpc::logParam   ("glide",     "Glide",       5.0f,   2000.0f, 40.0f,  "",   0));
        addParam(mpc::floatParam ("step",      "Step Angle",  15.0f,  180.0f,  90.0f,  "deg", 0));
        addParam(mpc::floatParam ("hit_sens",  "Hit Sens",    0.0f,   100.0f,  50.0f,  "%",  0));
        addParam(mpc::logParam   ("fol_att",   "Fol Attack",  1.0f,   1000.0f, 20.0f,  "ms", 0));
        addParam(mpc::logParam   ("fol_rel",   "Fol Release", 10.0f,  5000.0f, 400.0f, "ms", 0));
        addParam(mpc::floatParam ("fol_gain",  "Fol Gain",    -12.0f, 36.0f,   12.0f,  "dB", 1));
        addParam(mpc::floatParam ("fol_size",  "Fol>Size",    -100.0f, 100.0f, 0.0f,   "",   0));
        addParam(mpc::floatParam ("fol_rate",  "Fol>Rate",    -100.0f, 100.0f, 0.0f,   "",   0));
        addParam(mpc::floatParam ("fol_push",  "Fol>Push",    -100.0f, 100.0f, 0.0f,   "",   0));
        addParam(mpc::floatParam ("throw",     "Throw",       0.0f,   100.0f,  0.0f,   "%",  0));
        addParam(mpc::boolParam  ("split",     "Split",       false));
        addParam(mpc::logParam   ("low_x",     "Low Xover",   60.0f,  1000.0f, 200.0f, "", 0));
        addParam(mpc::logParam   ("high_x",    "High Xover",  1000.0f, 10000.0f, 2500.0f, "", 0));
        addParam(mpc::floatParam ("low_size",  "Low Size",    0.0f,   100.0f,  0.0f,   "%",  0));
        addParam(mpc::floatParam ("mid_size",  "Mid Size",    0.0f,   100.0f,  100.0f, "%",  0));
        addParam(mpc::floatParam ("high_size", "High Size",   0.0f,   100.0f,  100.0f, "%",  0));
        addParam(mpc::floatParam ("mid_phase", "Mid Phase",   0.0f,   360.0f,  120.0f, "deg", 0));
        addParam(mpc::floatParam ("high_phase","High Phase",  0.0f,   360.0f,  240.0f, "deg", 0));
        addParam(mpc::floatParam ("echo",      "Echo",        0.0f,   100.0f,  0.0f,   "%",  0));
        addParam(mpc::logParam   ("echo_time", "Echo Time",   20.0f,  2000.0f, 375.0f, "",   0));
        addParam(mpc::choiceParam("echo_sync", "Echo Sync",   {"Free", "Sync"}, 1));
        addParam(mpc::choiceParam("echo_div",  "Echo Div",    echoDivNames(), kE8D));
        addParam(mpc::floatParam ("feedback",  "Feedback",    0.0f,   95.0f,   50.0f,  "%",  0));
        addParam(mpc::floatParam ("echo_step", "Echo Step",   -180.0f, 180.0f, 90.0f,  "",   0));
        addParam(mpc::floatParam ("damping",   "Damping",     0.0f,   100.0f,  40.0f,  "%",  0));
        addParam(mpc::floatParam ("echo_duck", "Echo Duck",   0.0f,   100.0f,  0.0f,   "%",  0));
        auto meter = [this](mpc::Param p) { p.automatable = false; p.saved = false; addParam(p); };
        meter(mpc::floatParam("az_now", "Az Now", -180.0f, 180.0f, 0.0f, "", 0));
        meter(mpc::logParam("dist_now", "Dist Now", kMinDist, kMaxDist, 1.0f, "", 2));
        for (int r = 0; r < kDotRows; ++r)
        {
            const std::string id = "dot" + std::to_string(r + 1), name = "Dot " + std::to_string(r + 1);
            meter(mpc::floatParam(id.c_str(), name.c_str(), 0.0f, 1.0f, 0.0f, "", 3));
        }
        // 2.1. Everything here starts off, so songs made with 2.0 sound the same.
        auto hold = [this](mpc::Param p) { p.saved = false; addParam(p); };
        addParam(mpc::choiceParam("listen",     "Listen On",   {"Phones", "Speakers", "Small"}, 0));
        addParam(mpc::choiceParam("place",      "Place",       placeNames(), 0));
        addParam(mpc::floatParam ("walls",      "Walls",       0.0f,  100.0f, 60.0f,  "%",  0));
        hold(mpc::boolParam      ("whirl",      "Whirl",       false));
        addParam(mpc::logParam   ("whirl_time", "Whirl Time",  0.2f,  8.0f,   2.0f,   "s",  2));
        addParam(mpc::logParam   ("whirl_speed","Whirl Speed", 0.5f,  8.0f,   4.0f,   "/s", 1));
        hold(mpc::boolParam      ("away",       "Send Away",   false));
        addParam(mpc::logParam   ("away_time",  "Away Time",   0.2f,  8.0f,   2.0f,   "s",  2));
        addParam(mpc::logParam   ("return",     "Return",      0.1f,  8.0f,   0.7f,   "s",  2));
        addParam(mpc::choiceParam("dance",      "Dance",       danceNames(), 0));
        addParam(mpc::choiceParam("dance_step", "Dance Step",  danceDivNames(), 4));
        addParam(mpc::floatParam ("dance_size", "Dance Size",  0.0f,  100.0f, 100.0f, "%",  0));
        addParam(mpc::choiceParam("flock",      "Flock",       {"Off", "2", "3", "4"}, 0));
        addParam(mpc::floatParam ("fan",        "Fan",         0.0f,  100.0f, 100.0f, "%",  0));
        addParam(mpc::floatParam ("stray",      "Stray",       0.0f,  100.0f, 20.0f,  "%",  0));
        meter(mpc::floatParam("el_now", "El Now", -90.0f, 90.0f, 0.0f, "", 0));

        // Programs: every parameter from its default, then the few each program changes.
        std::vector<float> defaults;
        for (int i = 0; i < numParams(); ++i) defaults.push_back(param(i).def);
        auto prog = [this, &defaults](const char* name, std::initializer_list<std::pair<int, float>> changes)
        {
            std::vector<float> v = defaults;
            for (const auto& c : changes) v[(size_t)c.first] = c.second;
            addProgram(name, v);
        };
        // Moving.
        prog("Slow Orbit",     {});
        prog("Halo",           {{kRate, syncPos(2)}, {kHeight, 30}, {kTilt, 15}, {kDistance, 1.8f}, {kRoom, 30},
                                {kRoomSize, 55}, {kGlide, 120}, {kOutput, 1.5f}});
        prog("Hat Orbit",      {{kRate, syncPos(4)}, {kDistance, 0.8f}, {kReach, 10}, {kDepth, 40}, {kRoom, 8}, {kWidth, 10}});
        prog("Pendulum Keys",  {{kPath, kPendulum}, {kSweep, 50}, {kReach, 25}, {kWidth, 50}, {kRoom, 15}});
        prog("Ping-Pong",      {{kPath, kPingPong}, {kRate, syncPos(6)}, {kSweep, 50}, {kGlide, 20}, {kRoom, 12}});
        prog("Drift Away",     {{kPath, kDrift}, {kSync, 0}, {kRate, freePos(0.08f)}, {kSweep, 100}, {kReach, 60},
                                {kDistance, 2.5f}, {kRoom, 35}, {kRoomSize, 60}, {kGlide, 200}, {kOutput, 2.5f}});
        prog("Tide",           {{kPath, kTide}, {kReach, 90}, {kDistance, 2.0f}, {kDepth, 80}, {kRoom, 40}, {kRoomSize, 55}, {kOutput, 1}});
        prog("Fly-by",         {{kPath, kFlyBy}, {kSweep, 60}, {kDistance, 1.5f}, {kDoppler, 70}, {kRoom, 25}, {kOutput, 3}});
        prog("Kick Push",      {{kPath, kFixed}, {kDistance, 0.8f}, {kFolPush, 80}, {kFolAttack, 3}, {kFolRelease, 250},
                                {kRoom, 30}, {kDepth, 75}, {kWidth, 0}, {kOutput, 1.5f}});
        prog("Step Around",    {{kPath, kStep}, {kStepAngle, 90}, {kReach, 20}, {kGlide, 60}, {kRoom, 15}});
        prog("Scatter Percs",  {{kPath, kScatter}, {kSweep, 100}, {kReach, 50}, {kGlide, 12}, {kRoom, 20}, {kDistance, 1.2f},
                                {kWidth, 0}});
        prog("Prism Pad",      {{kSplit, 1}, {kRate, syncPos(2)}, {kWidth, 50}, {kRoom, 30}, {kRoomSize, 60},
                                {kDistance, 1.5f}, {kGlide, 150}, {kOutput, 2}});
        prog("Formation A",    {{kPhase, 0}});
        prog("Formation B",    {{kPhase, 120}});
        prog("Formation C",    {{kPhase, 240}});
        prog("Swell Swing",    {{kPath, kPendulum}, {kRate, syncPos(4)}, {kSweep, 25}, {kReach, 10}, {kFolSize, 90},
                                {kFolAttack, 60}, {kFolRelease, 900}, {kRoom, 20}});
        // Still.
        prog("Front & Centre", {{kPath, kFixed}, {kRoom, 10}, {kOutput, 1}});
        prog("Behind You",     {{kPath, kFixed}, {kAzimuth, 180}, {kDistance, 1.2f}, {kOutput, 2}});
        prog("Overhead",       {{kPath, kFixed}, {kHeight, 60}, {kDistance, 1.2f}, {kOutput, 2.5f}});
        prog("Whisper",        {{kPath, kFixed}, {kAzimuth, -70}, {kDistance, 0.3f}, {kRoom, 3}, {kWidth, 0},
                                {kDoppler, 0}, {kOutput, -5.5f}});
        prog("Far Away",       {{kPath, kFixed}, {kDistance, 6.0f}, {kDepth, 80}, {kRoom, 50}, {kRoomSize, 65}, {kOutput, 1}});
        // With echoes.
        prog("Comet Trail",    {{kRate, syncPos(4)}, {kEcho, 45}, {kEchoDiv, kE16}, {kFeedback, 60}, {kEchoStep, 0},
                                {kDamping, 45}});
        prog("Echo Circle",    {{kPath, kFixed}, {kEcho, 50}, {kEchoDiv, kE4}, {kFeedback, 60}, {kEchoStep, 90},
                                {kDamping, 35}});
        prog("Front-Back",     {{kPath, kFixed}, {kEcho, 50}, {kEchoDiv, kE8D}, {kFeedback, 55}, {kEchoStep, 180}, {kOutput, 1}});
        prog("Swirl Echo",     {{kRate, syncPos(4)}, {kEcho, 45}, {kEchoDiv, kE8}, {kFeedback, 60}, {kEchoStep, -45}});
        prog("Slow Creep",     {{kPath, kFixed}, {kAzimuth, -30}, {kDistance, 1.5f}, {kEcho, 40}, {kEchoSync, 0},
                                {kEchoTime, 450}, {kFeedback, 75}, {kEchoStep, 25}, {kDamping, 50}, {kOutput, 1}});
        // 2.1: places, Dance, Flock, the held moves, speakers.
        using namespace bearings;
        prog("Hall Orbit",     {{kPlace, kPlaceHall}, {kRate, syncPos(2)}, {kDistance, 2.0f}, {kRoom, 35}, {kWalls, 70}, {kGlide, 80}});
        prog("Cave Call",      {{kPlace, kPlaceCave}, {kPath, kPendulum}, {kRate, syncPos(2)}, {kSweep, 35}, {kDistance, 2.5f}, {kRoom, 40},
                                {kWalls, 80}, {kEcho, 30}, {kEchoDiv, kE4D}, {kFeedback, 45}, {kEchoStep, 120}, {kDamping, 60}});
        prog("Street Pass",    {{kPlace, kPlaceStreet}, {kPath, kFlyBy}, {kSweep, 80}, {kDistance, 1.5f}, {kDoppler, 90}, {kRoom, 25}, {kWalls, 80}, {kOutput, 2.5f}});
        prog("Deep End",       {{kPlace, kPlaceWater}, {kPath, kDrift}, {kSync, 0}, {kRate, freePos(0.12f)}, {kSweep, 70}, {kReach, 40}, {kRoom, 45},
                                {kWalls, 60}, {kGlide, 300}});
        prog("Party Next Door", {{kPlace, kPlaceNextDoor}, {kPath, kFixed}, {kAzimuth, -60}, {kDistance, 1.5f}, {kRoom, 30}, {kWalls, 70}, {kWidth, 0}, {kOutput, 2}});
        prog("Dancing Hats",   {{kDance, 6}, {kDanceStep, 4}, {kReach, 40}, {kGlide, 12}, {kDistance, 0.9f}, {kRoom, 10}, {kWidth, 0}, {kDoppler, 0}, {kOutput, -1}});
        prog("Four Corners",   {{kDance, 2}, {kDanceStep, 2}, {kGlide, 25}, {kPlace, kPlaceStudio}, {kWalls, 60}, {kRoom, 20}, {kWidth, 10}, {kDoppler, 0}});
        prog("Flock Pad",      {{kFlock, 3}, {kStray, 50}, {kRate, syncPos(1)}, {kDistance, 1.4f}, {kPlace, kPlaceHall}, {kWalls, 40}, {kRoom, 30},
                                {kWidth, 60}, {kGlide, 200}});
        prog("Vanishing Act",  {{kPath, kFixed}, {kPlace, kPlaceHall}, {kWalls, 40}, {kRoom, 15}, {kAwayTime, 4.0f}, {kReturn, 0.25f},
                                {kWhirlTime, 3.0f}, {kWhirlSpeed, 6.0f}});
        prog("Speaker Orbit",  {{kListen, 1}, {kDistance, 1.2f}, {kSweep, 50}, {kRoom, 15}, {kIntensity, 40}});
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate;
        const int maxTap = (int)std::ceil((kMaxPropSeconds + kPreNearSeconds + kMaxItdSeconds + kMaxTapSeconds + 0.002f) * sr_);
        for (int b = 0; b < kMaxEmitters; ++b) for (Source& s : em_[b].src) s.prepare(maxTap);
        for (int i = 0; i < kMaxExtra; ++i)
        {
            Emitter& e = em_[kMaxEmitters + i];
            e.late = kExtraSeconds[i] * sr_;
            e.light = true;
            e.src[0].prepare(maxTap + (int)e.late + 8);
        }
        walls_.prepare(sampleRate);
        room_.prepare(sampleRate);
        echo_.prepare((int)(kEchoMaxSeconds * sr_));
        powCoef_ = onePoleCoeff(10.0f, sampleRate);
        airW0_ = kTwoPi * std::fmin(20000.0f, 0.45f * sr_) / sr_;
        airNorm_ = 1.0f / (1.0f - std::exp(-airW0_));
        const float tk = (kHeadA / kSound) * sr_;
        a1_ = (1.0f - tk) / (1.0f + tk);
        rearC_ = 1.0f - std::exp(-kTwoPi * std::fmin(4000.0f, 0.45f * sr_) / sr_);
        static constexpr float kSpkAz[kNumSpk] = { -45.0f, 45.0f, 135.0f, -135.0f };
        for (int k = 0; k < kNumSpk; ++k)
        {
            const Vec3 d = dirFrom(kSpkAz[k], 0.0f);
            spk_[k].sx = d.x; spk_[k].sf = d.f;
        }
        spkK_ = -1.0f;
        lastLowX_ = lastHighX_ = -1.0f;
        listenMode_ = 0;
        reset();
    }

    void reset() override
    {
        for (Emitter& e : em_) { for (Source& s : e.src) s.clear(); e.sAz = e.sLog = 0.0f; }
        for (auto& side : xo_) for (Biquad& b : side) b.reset();
        room_.reset();
        echo_.reset();
        for (Speaker& s : spk_) s.reset();
        roomTail_ = echoTail_ = 0.0f;
        power_ = peak_ = 0.0f; fol_ = 0.0f; fast_ = slow_ = 0.0f; holdoff_ = 0; hits_ = 0;
        stepCur_ = stepTarget_ = 0.0f; throw_ = get(kThrow) * 0.01f;
        cycles_ = 0.0; rateOffset_ = 0.0;
        ctrlCount_ = 0; snap_ = true;
        meterWait_ = 0; lastAz_ = lastDist_ = -1000.0f;
        for (float& d : lastDot_) d = -1.0f;
        mix_.snap(get(kMix) * 0.01f);
        out_.snap(dbToGain(get(kOutput)));
        roomAmt_.snap(get(kRoom) * 0.01f);
        echoAmt_ = get(kEcho) * 0.01f;
        echoDelay_ = -1.0f;
        splitWas_ = getBool(kSplit);
        stereo_ = stereoWas_ = get(kWidth) > 0.05f;
        place_ = mpc::clamp(getInt(kPlace), 0, bearings::kNumPlaces - 1);
        placeAmt_ = place_ != 0 ? 1.0f : 0.0f;
        wallLevel_ = get(kWalls) * 0.01f;
        walls_.reset();
        for (auto& side : medium_) for (Biquad& b : side) b.reset();
        mediumFor_ = -1;
        tailGain_.snap(bearings::kPlaces[place_].tail);
        listenAmt_ = 0.0f;
        xtc_.reset();
        whirl_.reset(); away_.reset();
        dance_ = 0.0; strayCyc_ = 0.0; lastEl_ = -1000.0f;
        flockMain_ = flockGain(0);
        for (int i = 0; i < kMaxExtra; ++i) { extra_[i] = flockGain(i + 1); extraRest_[i] = 0; }
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        const int nch = mpc::clamp(ctx.numOutputs, 0, 2);
        if (nch == 0) return;
        const bool haveIn = ctx.inputs != nullptr && ctx.numInputs > 0;

        // ---- per-block reads ------------------------------------------------------------------------------
        const bool split = getBool(kSplit);
        if (split != splitWas_)
        {
            // Bands on or off: start the newly used emitters (and the crossover) clean.
            for (int b = 1; b < kMaxEmitters; ++b) for (Source& s : em_[b].src) s.clear();
            for (auto& side : xo_) for (Biquad& q : side) q.reset();
            splitWas_ = split;
        }
        numEm_ = split ? 3 : 1;
        if (split) updateCrossover();
        stereo_ = get(kWidth) > 0.05f;
        if (stereo_ && !stereoWas_) for (int b = 0; b < kMaxEmitters; ++b) em_[b].src[1].clear();   // the second source starts clean
        stereoWas_ = stereo_;

        mix_.setTarget(get(kMix) * 0.01f, n);
        out_.setTarget(dbToGain(get(kOutput)), n);
        const float sent = away_.amount();
        float roomT = get(kRoom) * 0.01f;
        if (sent > 0.0f) roomT += (std::fmax(roomT, 0.6f) - roomT) * sent;   // it leaves into the room, even a dry one
        roomAmt_.setTarget(roomT, n);
        updatePlace();
        updateListen();
        const bearings::PlaceSpec& place = bearings::kPlaces[place_];
        tailGain_.setTarget(place.tail, n);
        room_.setSize(get(kRoomSize) * 0.01f, n, place);
        const bool inPlace = place_ != 0;
        const float placeStep = 1.0f / (0.025f * sr_), flockStep = 1.0f / (0.03f * sr_);
        const float placeT = getInt(kPlace) == place_ ? 1.0f : 0.0f;
        bool extraOn[kMaxExtra];
        float extraT[kMaxExtra];
        const float mainT = flockGain(0), lean = 0.7f * get(kWidth) * 0.01f;
        for (int i = 0; i < kMaxExtra; ++i)
        {
            extraT[i] = flockGain(i + 1);
            const bool was = extraRest_[i] > 0;
            if (extraT[i] > 0.0f || extra_[i] > 0.0f) extraRest_[i] = (int)(0.09f * sr_);   // then its delay plays out
            else if (was) extraRest_[i] = std::max(0, extraRest_[i] - n);
            extraOn[i] = extraRest_[i] > 0;
            if (extraOn[i] && !was) { em_[kMaxEmitters + i].src[0].clear(); ctrlCount_ = 0; }   // a new copy starts clean, in its place
            runs_[kMaxEmitters + i] = extraOn[i];
        }
        for (int b = 0; b < kMaxEmitters; ++b) runs_[b] = b < numEm_;
        const bool roomOn = roomAmt_.target() > 0.0f || roomAmt_.value() > 0.0f || roomTail_ > 1.0e-5f;

        updateClock(ctx);
        updateEcho(ctx);
        const bool echoOn = echoT_ > 0.0f || echoAmt_ > 1.0e-4f || echoTail_ > 1.0e-5f;
        if (!echoOn && echoWasOn_) for (Speaker& sp : spk_) sp.reset();   // the loop itself has died away to silence
        echoWasOn_ = echoOn;
        const float echoIn = echoT_ > 0.0f ? 1.0f : 0.0f;   // at Echo 0 the loop gets no input, so its tail dies
        const float echoSmooth = 1.0f - std::exp(-1.0f / (0.012f * sr_));
        const float delayGlide = 1.0f - std::exp(-1.0f / (0.080f * sr_));
        const float c = std::cos(echoStepRad_), s = std::sin(echoStepRad_);

        const float* inL = haveIn ? ctx.inputs[0] : nullptr;
        const float* inR = haveIn ? ctx.inputs[ctx.numInputs > 1 ? 1 : 0] : nullptr;
        float* outL = ctx.outputs[0];
        float* outR = nch > 1 ? ctx.outputs[1] : nullptr;
        float tail = 0.0f, etail = 0.0f;
        const int nsrc = stereo_ ? 2 : 1;

        for (int i = 0; i < n; ++i)
        {
            if (ctrlCount_ == 0) controlTick();
            if (++ctrlCount_ >= kCtrl) ctrlCount_ = 0;

            const float xl = (inL != nullptr && inL[i] == inL[i]) ? inL[i] : 0.0f;
            const float xr = (inR != nullptr && inR[i] == inR[i]) ? inR[i] : xl;
            const float m = 0.5f * (xl + xr);

            // Follower and hit detector listen to the mono input.
            power_ += powCoef_ * (m * m - power_);
            const float pk = std::fabs(m);
            if (pk > peak_) peak_ = pk;

            // The sources' inputs: the mono sum, or each side at half level (so a centred sound keeps its level).
            float ch[2] = { stereo_ ? 0.5f * xl : m, 0.5f * xr };
            if (inPlace)
            {
                placeAmt_ += clamp(placeT - placeAmt_, -placeStep, placeStep);
                if (place.mediumHz > 0.0f)   // through the water, or through the wall
                    for (int k = 0; k < nsrc; ++k)
                        ch[k] += placeAmt_ * (place.mediumGain * medium_[k][1].process(medium_[k][0].process(ch[k])) - ch[k]);
            }
            const float whole = stereo_ ? ch[0] + ch[1] : ch[0];
            float band[kMaxEmitters][2] = { { ch[0], ch[1] } };
            if (split)
                for (int k = 0; k < nsrc; ++k)
                {
                    Biquad* q = xo_[k];
                    const float x = ch[k];
                    band[0][k] = q[4].process(q[1].process(q[0].process(x)));   // LR4 low, allpassed at f2
                    const float rest = q[3].process(q[2].process(x));
                    band[1][k] = q[6].process(q[5].process(rest));
                    band[2][k] = q[8].process(q[7].process(rest));
                }

            float wl = 0.0f, wr = 0.0f, sl = 0.0f, sr = 0.0f;
            float enc[3] = { 0.0f, 0.0f, 0.0f };
            for (int b = 0; b < numEm_; ++b)
                for (int k = 0; k < nsrc; ++k)
                {
                    Source& src = em_[b].src[k];
                    const float e = src.process(band[b][k] * flockMain_, a1_, rearC_, roomOn, wl, wr, sl, sr);
                    enc[0] += e; enc[1] += e * src.encX; enc[2] += e * src.encF;
                }
            flockMain_ += clamp(mainT - flockMain_, -flockStep, flockStep);
            for (int x = 0; x < kMaxExtra; ++x)
            {
                if (!extraOn[x]) continue;
                extra_[x] += clamp(extraT[x] - extra_[x], -flockStep, flockStep);
                // One source each, leaning to the input's left or right by Width, so a stereo sound spreads over them.
                const float own = stereo_ ? whole + lean * (2.0f * ch[x & 1] - whole) : whole;
                Source& src = em_[kMaxEmitters + x].src[0];
                const float e = src.process(own * extra_[x], a1_, rearC_, roomOn, wl, wr, sl, sr);
                enc[0] += e; enc[1] += e * src.encX; enc[2] += e * src.encF;
            }
            if (inPlace)
            {
                float el = 0.0f, er = 0.0f;
                walls_.process(whole * placeAmt_, placeAmt_, el, er);   // fades in and out at both ends of its delay
                wl += el; wr += er;
                sl += 0.5f * el; sr += 0.5f * er;   // the walls feed the tail too
            }

            if (echoOn)
            {
                echoAmt_ += echoSmooth * (echoT_ * duckGain_ - echoAmt_);
                echoDelay_ += delayGlide * (echoDelayT_ - echoDelay_);
                float o[3];
                for (float& v : enc) v *= echoIn;
                echo_.process(enc, echoDelay_, c, s, echoFb_, echoDampC_, o);
                etail = std::fmax(etail, std::fabs(o[0]) + std::fabs(o[1]) + std::fabs(o[2]));
                float el = 0.0f, er = 0.0f;
                for (Speaker& sp : spk_)
                    sp.process(0.25f * echoAmt_ * (o[0] + 1.4142136f * (sp.sx * o[1] + sp.sf * o[2])), a1_, rearC_, el, er);
                wl += el; wr += er;
                sl += 0.5f * el; sr += 0.5f * er;   // the echoes are in the room too
            }

            const float ra = roomAmt_.next();
            if (roomOn)
            {
                float rl, rr;
                room_.process(sl * ra, sr * ra, rl, rr);
                const float tg = tailGain_.next();
                wl += rl * tg; wr += rr * tg;
                tail = std::fmax(tail, std::fmax(std::fabs(rl), std::fabs(rr)));
            }

            if (listenMode_ != 0)
            {
                listenAmt_ += clamp(listenT_ - listenAmt_, -placeStep, placeStep);
                float xl2 = wl, xr2 = wr;
                xtc_.process(xl2, xr2);
                wl += listenAmt_ * (xl2 - wl); wr += listenAmt_ * (xr2 - wr);
            }
            const float mix = mix_.next();
            const float og = out_.next();
            float yl = xl + (softKnee(wl) - xl) * mix;
            float yr = xr + (softKnee(wr) - xr) * mix;
            yl *= og; yr *= og;
            if (!std::isfinite(yl) || !std::isfinite(yr))
            {
                yl = yr = 0.0f;
                for (Emitter& em : em_) for (Source& so : em.src) so.clear();
                room_.reset(); echo_.reset(); walls_.reset(); xtc_.reset();
                for (auto& side : medium_) for (Biquad& q : side) q.reset();
            }
            if (outR != nullptr) { outL[i] = yl; outR[i] = yr; }
            else outL[i] = 0.5f * (yl + yr);
        }
        roomTail_ = roomOn ? tail : 0.0f;
        echoTail_ = echoOn ? etail : 0.0f;

        // Meters, at most every ~30 ms and only when they have moved a step.
        meterWait_ -= n;
        if (meterWait_ <= 0)
        {
            meterWait_ = (int)(0.03f * sr_);
            const Emitter& e = em_[split ? 1 : 0];
            const float az = std::atan2(e.dir.x, e.dir.f) * (180.0f / kPi);
            sendMeter(kAzNow, std::round(az), lastAz_);
            sendMeter(kElNow, std::round(std::asin(clamp(e.dir.y, -1.0f, 1.0f)) * (180.0f / kPi)), lastEl_);
            sendMeter(kDistNow, std::round(e.r * 50.0f) / 50.0f, lastDist_);
            int row = 0, col = 0;
            dotCell(e.dir, e.r, row, col);
            for (int r = 0; r < kDotRows; ++r)
                sendMeter(kDot0 + r, r == row ? (float)(col + 1) / (float)kDotCols : 0.0f, lastDot_[r]);
        }
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char b[32];
        auto turn = [&](const char* zero, const char* back, const char* neg, const char* pos)
        {
            const int d = (int)std::lround(v);
            if (d == 0) out = zero;
            else if (back != nullptr && (d >= 180 || d <= -180)) out = back;
            else { std::snprintf(b, sizeof(b), "%s %d", d < 0 ? neg : pos, d < 0 ? -d : d); out = b; }
            return true;
        };
        switch (index)
        {
            case kAzimuth: case kAzNow: return turn("Front", "Back", "L", "R");
            case kEchoStep:             return turn("None", "Back", "L", "R");
            case kHeight: case kElNow:  return turn("Level", nullptr, "Down", "Up");
            case kTilt:                 return turn("Level", nullptr, "L up", "R up");
            case kDistance: case kDistNow:
                std::snprintf(b, sizeof(b), v < 0.995f ? "%.2f m" : (v < 9.95f ? "%.1f m" : "%.0f m"), (double)v);
                out = b; return true;
            case kRate:
                if (getInt(kSync) == 1) out = kSyncDivs[syncIndex(v)].name;
                else { const float hz = freeHz(v); std::snprintf(b, sizeof(b), hz < 1.0f ? "%.3f Hz" : "%.2f Hz", (double)hz); out = b; }
                return true;
            case kGlide: case kEchoTime:
                if (v >= 1000.0f) { std::snprintf(b, sizeof(b), "%.2f s", (double)(v * 0.001f)); out = b; }
                else              { std::snprintf(b, sizeof(b), "%.0f ms", (double)v); out = b; }
                return true;
            case kLowXover: case kHighXover:
                if (v >= 1000.0f) std::snprintf(b, sizeof(b), "%.2f kHz", (double)(v * 0.001f));
                else              std::snprintf(b, sizeof(b), "%.0f Hz", (double)v);
                out = b; return true;
            case kFolSize: case kFolRate: case kFolPush:
                if (std::fabs(v) < 0.5f) out = "0 %";
                else { std::snprintf(b, sizeof(b), "%+.0f %%", (double)v); out = b; }
                return true;
            default: return false;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Bearings";
        info.vendor       = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version      = 2100;           // 2.1.0.0
        info.isInstrument = false;
        info.numInputs    = 2;
        info.numOutputs   = 2;
        info.tailSamples  = 10 * 48000;     // echoes at high feedback
        return info;
    }
    static constexpr char kUid[5] = "GDHt";

    void sendMeter(int index, float plain, float& last)
    {
        if (plain == last) return;
        last = plain;
        set(index, plain);
        notifyHostParameterChanged(index);
    }

    // The globe's grid cell for a position: the ring round the head seen from behind, front at the top.
    static void dotCell(const Vec3& d, float r, int& row, int& col)
    {
        const float h = std::sqrt(d.x * d.x + d.f * d.f);
        const float sx = h > 1.0e-4f ? d.x / h : 0.0f, sf = h > 1.0e-4f ? d.f / h : 1.0f;
        const float rho = kRingInner + (1.0f - kRingInner) * distanceFar01(r);
        row = mpc::clamp((int)((1.0f - rho * sf) * 0.5f * kDotRows), 0, kDotRows - 1);
        col = mpc::clamp((int)std::lround((rho * sx + 1.0f) * 0.5f * (kDotCols - 1)), 0, kDotCols - 1);
    }

    // Linkwitz-Riley 4th order: two Butterworth sections per side. The low band also passes an allpass at the
    // upper crossover, so low + mid + high has a flat magnitude (the phase of a single LR4 split, twice).
    void updateCrossover()
    {
        const float f1 = clamp(get(kLowXover), 40.0f, 0.2f * sr_);
        const float f2 = clamp(std::fmax(get(kHighXover), f1 * 1.5f), 60.0f, 0.4f * sr_);
        if (f1 == lastLowX_ && f2 == lastHighX_) return;
        lastLowX_ = f1; lastHighX_ = f2;
        const double sr = sr_;
        const BiquadCoeffs lp1 = BiquadCoeffs::lowpass(sr, f1), hp1 = BiquadCoeffs::highpass(sr, f1);
        const BiquadCoeffs lp2 = BiquadCoeffs::lowpass(sr, f2), hp2 = BiquadCoeffs::highpass(sr, f2);
        const BiquadCoeffs ap = BiquadCoeffs::allpass(sr, f2, 0.70710678f);
        for (auto& q : xo_)
        {
            q[0].setCoeffs(lp1); q[1].setCoeffs(lp1);
            q[2].setCoeffs(hp1); q[3].setCoeffs(hp1);
            q[4].setCoeffs(ap);
            q[5].setCoeffs(lp2); q[6].setCoeffs(lp2);
            q[7].setCoeffs(hp2); q[8].setCoeffs(hp2);
        }
    }

    // Flock: each voice's share. The copies arrive at different times, so their powers add. Split has its own three.
    float flockGain(int voice) const
    {
        const int n = getBool(kSplit) ? 1 : 1 + mpc::clamp(getInt(kFlock), 0, kMaxExtra);
        return voice < n ? 1.0f / std::sqrt((float)n) : 0.0f;
    }

    // A new place: the old one fades out (25 ms), then the walls, the tail and the medium change, then it fades in.
    void updatePlace()
    {
        const int want = mpc::clamp(getInt(kPlace), 0, bearings::kNumPlaces - 1);
        if (want != place_ && (place_ == 0 || placeAmt_ <= 0.0f))
        {
            place_ = want;
            placeAmt_ = 0.0f;
            walls_.reset();
        }
        const bearings::PlaceSpec& p = bearings::kPlaces[place_];
        if (mediumFor_ != place_)
        {
            mediumFor_ = place_;
            for (auto& side : medium_)
                for (int i = 0; i < 2; ++i)
                {
                    side[i].reset();
                    if (p.mediumHz > 0.0f) side[i].setCoeffs(BiquadCoeffs::lowpass(sr_, p.mediumHz, i == 0 ? 0.55f : 1.3f * p.mediumQ));
                }
        }
    }

    // Listening on speakers: 30 degrees either side of you, or a small box (10 degrees). Fades out before changing.
    void updateListen()
    {
        const int want = getInt(kListen);
        if (want != listenMode_ && listenAmt_ <= 0.0f)
        {
            listenMode_ = want;
            if (want != 0)
            {
                const Vec3 d = dirFrom(want == 1 ? 30.0f : 10.0f, 0.0f);
                EarTarget nearEar, farEar;
                headEar(nearEar, d,  1.0f, sr_, 0.0f, 0.0f, false, false);
                headEar(farEar,  d, -1.0f, sr_, 0.0f, 0.0f, false, false);
                xtc_.set(farEar.itd, farEar.b0 / nearEar.b0, farEar.b1 / nearEar.b0, nearEar.b1 / nearEar.b0, sr_);
                xtc_.reset();
            }
        }
        listenT_ = want == listenMode_ && want != 0 ? 1.0f : 0.0f;
    }

    // Where the path is: locked to the song position while synced and playing, free-running otherwise.
    void updateClock(const mpc::ProcessContext& ctx)
    {
        const float rate = get(kRate);
        if (getInt(kSync) == 1)
        {
            const float beats = kSyncDivs[syncIndex(rate)].beats;
            inc_ = (double)beatsToHz(beats, ctx.transport.bpm) / sr_;
            if (ctx.transport.playing && ctx.transport.ppqValid)
            {
                cycles_ = ctx.transport.ppqPos / (double)beats;
                ctrlCount_ = 0;   // start a control tick on the block boundary so the phase lands exactly
            }
        }
        else
            inc_ = (double)freeHz(rate) / sr_;
        // Dance always keeps time: from the song position while it plays, at the song's tempo otherwise.
        const float stepBeats = kDanceDivs[mpc::clamp(getInt(kDanceStep), 0, kNumDanceDivs - 1)].beats;
        danceInc_ = (double)beatsToHz(stepBeats, ctx.transport.bpm) / sr_;
        if (getInt(kDance) > 0 && ctx.transport.playing && ctx.transport.ppqValid)
        {
            dance_ = ctx.transport.ppqPos / (double)stepBeats;
            ctrlCount_ = 0;
        }
    }

    // The echo's settings for this block, and the virtual speakers' ears when Intensity or Mono Safe change.
    void updateEcho(const mpc::ProcessContext& ctx)
    {
        echoT_ = get(kEcho) * 0.01f;
        const float bpm = safeBpm(ctx.transport.tempoValid ? ctx.transport.bpm : 120.0);
        float d = getInt(kEchoSync) == 1
            ? kEchoDivs[mpc::clamp(getInt(kEchoDiv), 0, kNumEchoDivs - 1)].beats * 60.0f / bpm * sr_
            : get(kEchoTime) * 0.001f * sr_;
        echoDelayT_ = clamp(d, 1.0f, (float)echo_.maxDelay());
        if (echoDelay_ < 0.0f) echoDelay_ = echoDelayT_;
        echoFb_ = clamp(get(kFeedback) * 0.01f, 0.0f, 0.95f);
        const float dmp = get(kDamping) * 0.01f;
        const float fc = std::fmin(600.0f + 16000.0f * (1.0f - 0.9f * dmp) * (1.0f - 0.9f * dmp), 0.45f * sr_);
        echoDampC_ = 1.0f - std::exp(-kTwoPi * fc / sr_);
        echoStepRad_ = get(kEchoStep) * (kPi / 180.0f);
        duckGain_ = 1.0f - get(kEchoDuck) * 0.01f * fol_;
        const float k = get(kIntensity) * 0.01f;
        const bool mono = getBool(kMonoSafe);
        if (k != spkK_ || mono != spkMono_)
        {
            spkK_ = k; spkMono_ = mono;
            for (Speaker& sp : spk_)
            {
                Vec3 v; v.x = sp.sx; v.y = 0.0f; v.f = sp.sf;
                for (int e = 0; e < 2; ++e)
                {
                    headEar(sp.ear[e], v, e == 0 ? -1.0f : 1.0f, sr_, 0.0f, k, mono, false);
                    sp.ear[e].gain *= kHeadNorm;
                }
            }
        }
    }

    // Everything that moves, once every kCtrl samples.
    void controlTick()
    {
        const float dt = (float)kCtrl;

        // Follower: RMS -> dB -> 0..1 over a 36 dB window, then attack / release.
        const float amp = std::sqrt(power_ > 0.0f ? power_ : 0.0f);
        const float db = gainToDb(amp, -120.0f) + get(kFolGain);
        const float target = clamp((db + 36.0f) * (1.0f / 36.0f), 0.0f, 1.0f);
        const float att = 1.0f - std::exp(-dt / (get(kFolAttack) * 0.001f * sr_));
        const float rel = 1.0f - std::exp(-dt / (get(kFolRelease) * 0.001f * sr_));
        fol_ += (target > fol_ ? att : rel) * (target - fol_);
        duckGain_ = 1.0f - get(kEchoDuck) * 0.01f * fol_;

        // Hit detector (Step, Scatter): a fast peak follower jumping well above a slow one.
        const float pk = peak_; peak_ = 0.0f;
        const float sens = get(kHitSens) * 0.01f;
        fast_ += (pk > fast_ ? 0.7f : 0.06f) * (pk - fast_);
        slow_ += (fast_ > slow_ ? 0.012f : 0.004f) * (fast_ - slow_);
        const float ratio = 1.3f + 2.7f * (1.0f - sens);
        const float floorAmp = dbToGain(-54.0f + 24.0f * (1.0f - sens));
        if (holdoff_ > 0) --holdoff_;
        if (holdoff_ == 0 && fast_ > floorAmp && fast_ > slow_ * ratio)
        {
            ++hits_;
            stepTarget_ += get(kStepAngle) / 360.0f;   // read at the hit, so turning Step Angle moves later hits only
            holdoff_ = (int)(0.05f * sr_ / dt);   // 50 ms before the next hit counts
        }

        // Throw: out in ~30 ms, back over ~1.5 s, so a quick flick of the Q-Link flings it and lets it drift home.
        const float th = get(kThrow) * 0.01f;
        throw_ += (th > throw_ ? 1.0f - std::exp(-dt / (0.03f * sr_)) : 1.0f - std::exp(-dt / (0.5f * sr_))) * (th - throw_);

        // Clock: time-based paths advance; Fol>Rate adds phase on top.
        const double cyc = cycles_ + rateOffset_ + get(kPhase) / 360.0;
        cycles_ += inc_ * kCtrl;
        if (cycles_ > 1.0e7) cycles_ -= 1.0e7;
        rateOffset_ += inc_ * kCtrl * 2.0 * (double)(get(kFolRate) * 0.01f * fol_);
        if (rateOffset_ > 1.0e6 || rateOffset_ < -1.0e6) rateOffset_ = 0.0;

        const int dance = mpc::clamp(getInt(kDance), 0, bearings::kNumDances);
        const double danceAt = dance_ + 1.0e-6;
        dance_ += danceInc_ * kCtrl;
        if (dance_ > 1.6e7) dance_ -= 1.6e7;
        strayCyc_ += (double)(dt / sr_) * 0.22;
        const float secs = dt / sr_;
        whirl_.tick(getBool(kWhirl), secs, get(kWhirlTime), get(kWhirlSpeed), get(kReturn));
        away_.tick(getBool(kAway), secs, get(kAwayTime), get(kReturn));
        sent_ = away_.amount();
        wallLevel_ += (1.0f - std::exp(-dt / (0.02f * sr_))) * (get(kWalls) * 0.01f - wallLevel_);
        const float whirlDeg = (float)((whirl_.turns - std::floor(whirl_.turns)) * 360.0);
        const int flock = 1 + mpc::clamp(getInt(kFlock), 0, kMaxExtra);
        const float fan = get(kFan) * 0.01f, stray = get(kStray) * 0.01f;

        const int path = getInt(kPath);
        const float glideMs = get(kGlide);
        const float glide = snap_ ? 1.0f : 1.0f - std::exp(-dt / (std::fmax(glideMs, 5.0f) * 0.001f * sr_));
        if (path == kStep) stepCur_ += glide * (stepTarget_ - stepCur_);
        else stepCur_ = stepTarget_;   // so switching to Step starts where it is
        if (stepCur_ > 1000.0f) { stepCur_ -= 1000.0f; stepTarget_ -= 1000.0f; }   // whole turns: keep float precision

        const float mirror = getInt(kDirection) == 1 ? -1.0f : 1.0f;
        const float sizeMul = std::fmax(0.0f, 1.0f + get(kFolSize) * 0.01f * fol_) * (1.0f + throw_);
        const float push = (get(kFolPush) * 0.01f * fol_ * 0.6f + 0.5f * throw_) * kPushLog;
        const float sweep = get(kSweep) * 0.01f * sizeMul, reach = get(kReach) * 0.01f * sizeMul * kReachLog;
        const float azC = get(kAzimuth), elC = get(kHeight), tilt = get(kTilt);
        const float distC = clamp(get(kDistance), kMinDist, kMaxDist);
        const float logC = std::log(distC) + push;
        const bool split = numEm_ > 1;
        const float bandSize[kMaxEmitters] = { get(kLowSize) * 0.01f, get(kMidSize) * 0.01f, get(kHighSize) * 0.01f };
        const float bandPhase[kMaxEmitters] = { 0.0f, get(kMidPhase) / 360.0f, get(kHighPhase) / 360.0f };
        const Vec3 centreDir = dirFrom(azC, elC);

        for (int b = 0; b < kMaxEmitters + kMaxExtra; ++b)
        {
            if (!runs_[b]) continue;
            Emitter& e = em_[b];
            const int copy = b - kMaxEmitters + 1;                     // 1..3 for a Flock copy
            const bool isCopy = copy > 0;
            const bool banded = split && !isCopy;
            float apart = 0.0f;
            if (isCopy)   // evenly spread; when the number of copies changes they move to their new places
            {
                float& now = apart_[copy - 1];
                if (copy < flock)
                {
                    const float to = fan * (float)copy / (float)flock;
                    if (snap_ || e.src[0].fresh) now = to;
                    else now += (1.0f - std::exp(-dt / (0.08f * sr_))) * (to - now);
                }
                apart = now;
            }
            const float bs = banded ? bandSize[b] : 1.0f;
            const bool still = bs <= 0.0f;   // a band at Size 0 stays put (and needs no path maths)
            const float offset = get(kPhase) / 360.0f + (banded ? bandPhase[b] : apart);
            const double bc = cyc + (banded ? (double)bandPhase[b] : (double)apart);
            float tAz = 0.0f, tLog = 0.0f;
            bool turning = false;          // Orbit and Step go round and round: glide the short way
            if (!still)
            {
                if (dance > 0)
                {
                    const double at = std::floor(danceAt + (double)offset * 16.0);
                    const bearings::DanceSpot& spot = bearings::kDances[dance - 1].step[(int)(at - 16.0 * std::floor(at / 16.0)) & 15];
                    const float size = get(kDanceSize) * 0.01f * sizeMul;
                    tAz = spot.az * size;
                    tLog = reach * spot.inout;
                    turning = true;
                }
                else if (path == kOrbit || path == kStep)
                {
                    const double turns = path == kOrbit ? bc : (double)(stepCur_ + offset);
                    const float p = (float)(turns - std::floor(turns));
                    tAz = 360.0f * p;
                    tLog = -reach * std::cos(2.0f * kTwoPi * p);   // nearer in front and behind, farther at the sides
                    turning = true;
                }
                else if (path == kScatter)
                {
                    const uint32_t seed = 0xA511E9B3u + 0x2F1Bu * (uint32_t)b;
                    tAz = sweep * 180.0f * hashBipolar(hits_, seed);
                    tLog = reach * hashBipolar(hits_, seed ^ 0x5bd1e995u);
                }
                else if (path == kFlyBy)
                {
                    // Along a straight line across the set direction, nearest at Distance: 1..10 m each way.
                    const float p = (float)(bc - std::floor(bc));
                    const float t = (1.0f + 9.0f * sweep) * -std::cos(kTwoPi * p);
                    tAz = std::atan2(t, distC) * (180.0f / kPi);
                    tLog = 0.5f * std::log(1.0f + (t * t) / (distC * distC));
                }
                else
                {
                    float u, v;
                    pathAt(path, bc, u, v);
                    tAz = sweep * 180.0f * u;
                    tLog = reach * v;
                }
                tAz *= mirror;
            }
            if (snap_ || (isCopy && e.src[0].fresh)) { e.sAz = tAz; e.sLog = tLog; }
            else if (turning)
            {
                const float g = path == kStep && dance == 0 ? 1.0f : glide;   // Step glides round the circle, not across it
                e.sAz = wrap180(e.sAz + g * wrap180(tAz - e.sAz));
                e.sLog += g * (tLog - e.sLog);
            }
            else
            {
                e.sAz += glide * (tAz - e.sAz);
                e.sLog += glide * (tLog - e.sLog);
            }

            float az = azC + e.sAz, inOut = e.sLog;
            if (isCopy)
            {
                // Paths that go round spread the copies by themselves; the others get a direction each.
                if (dance == 0 && path != kOrbit && path != kStep && path != kFlyBy && path != kScatter) az += 360.0f * apart;
                az += stray * 55.0f * smoothRandom(strayCyc_ * (1.0 + 0.23 * copy), 0x51ED270Bu * (uint32_t)copy);
                inOut += stray * 0.45f * smoothRandom(strayCyc_ * (0.8 + 0.31 * copy), 0x9E37u + 0x2C1Bu * (uint32_t)copy);
            }
            float logR = logC + inOut;
            if (whirl_.active())
            {
                az += mirror * whirlDeg;
                logR += whirl_.amount * (std::fmin(kWhirlLog, logC) - logR);
            }
            const float el = clamp(elC + tilt * std::sin(e.sAz * (kPi / 180.0f)), -90.0f, 90.0f);
            float r = clamp(std::exp(logR), kMinDist, kMaxDist);
            Vec3 d = dirFrom(az, el);
            if (banded && bs < 1.0f)
            {
                // A smaller band Size draws the path in towards the set position.
                const float rc = clamp(std::exp(logC), kMinDist, kMaxDist);
                const float bsc = std::fmax(bs, 0.0f);
                Vec3 p;
                p.x = rc * centreDir.x + bsc * (r * d.x - rc * centreDir.x);
                p.y = rc * centreDir.y + bsc * (r * d.y - rc * centreDir.y);
                p.f = rc * centreDir.f + bsc * (r * d.f - rc * centreDir.f);
                const float len = std::sqrt(p.x * p.x + p.y * p.y + p.f * p.f);
                if (len > 1.0e-3f) { d.x = p.x / len; d.y = p.y / len; d.f = p.f / len; }
                else d = centreDir;
                r = clamp(len, kMinDist, kMaxDist);
            }
            if (sent_ > 0.0f) r = std::exp(lerp(std::log(r), std::log(kMaxDist), sent_));
            e.dir = d;
            e.r = r;
            aim(e);
        }
        if (place_ != 0)
        {
            const Emitter& e = em_[split ? 1 : 0];
            walls_.aim(bearings::kPlaces[place_], e.dir.x, e.dir.y, e.dir.f, e.r, e.src[0].prop,
                       0.7f + 0.75f * get(kRoomSize) * 0.01f, wallLevel_ * (1.0f - 0.8f * sent_), kCtrl);
        }
        snap_ = false;
    }

    // Turn an emitter's position into its sources' targets, reached over the next kCtrl samples.
    void aim(Emitter& e)
    {
        const float r = e.r;
        const float depth = get(kDepth) * 0.01f;
        const float dop = lerp(get(kDoppler) * 0.01f, std::fmax(get(kDoppler) * 0.01f, 0.7f), sent_);   // Send Away rushes back
        const float k = get(kIntensity) * 0.01f;
        const bool monoSafe = getBool(kMonoSafe);

        // Distance: level, air, propagation delay, room send and pre-delay.
        const float nearField = clamp((1.0f - r) / 0.8f, 0.0f, 1.0f);
        const float distDb = r >= 1.0f ? -kFarDb * depth * std::log10(r) : kNearDb * depth * nearField;
        const float distGain = dbToGain(distDb) * (1.0f - 0.97f * sent_ * sent_)     // sent away: only the room is left
                             * (1.0f - 0.45f * whirl_.amount);      // whirling close by: no louder than before
        const float airOct = kAirOct * depth * clamp(std::log10(r), 0.0f, 1.0f) + 2.0f * sent_;
        const float airC = airOct < 1.0e-4f ? 1.0f : (1.0f - std::exp(-airW0_ * std::exp2(-airOct))) * airNorm_;
        const bearings::PlaceSpec& place = bearings::kPlaces[place_];
        float propT = dop * (r / kSound) * sr_ + e.late;
        if (place.wobble > 0.0f) propT += place.wobble * sr_ * (1.0f + smoothRandom(strayCyc_ * 4.0, 0x3C6EF372u));
        const float far01 = distanceFar01(r);
        const float preT = (kPreFarSeconds + (kPreNearSeconds - kPreFarSeconds) * (1.0f - far01)) * sr_;
        const float roomScale = (0.7f + 0.3f * far01) * 2.0f * (1.0f - 0.7f * sent_);

        const float spread = get(kWidth) * 0.01f * kMaxSpreadDeg * (kPi / 180.0f);
        const bool pair = stereo_ && !e.light;
        const int nsrc = pair ? 2 : 1;
        for (int si = 0; si < nsrc; ++si)
        {
            // The left input turned to the left of the position, the right input to the right.
            Vec3 d = e.dir;
            if (pair)
            {
                const float th = si == 0 ? -spread : spread, c = std::cos(th), s = std::sin(th);
                d.x = e.dir.x * c + e.dir.f * s;
                d.f = e.dir.f * c - e.dir.x * s;
            }
            aimSource(e.src[si], d, nearField, k, monoSafe, distGain, airC, propT, preT, roomScale, dop, e.light, place.itd);
        }
    }

    void aimSource(Source& s, const Vec3& d, float nearField, float k, bool monoSafe, float distGain, float airC,
                   float propT, float preT, float roomScale, float dop, bool light, float itdScale)
    {
        const float invN = 1.0f / (float)kCtrl;
        const bool snap = snap_ || s.fresh;
        s.fresh = false;

        // Direction colour: only re-designed when it has moved a noticeable step.
        const float fDb = k * 6.0f * std::fmax(0.0f, d.f) * (1.0f - std::fabs(d.y));
        const float hDb = k * (9.0f * std::fmax(0.0f, d.y) - 7.0f * std::fmax(0.0f, -d.y));
        if (std::fabs(fDb - s.eqFDb) > 0.05f) { s.eqFDb = fDb; s.eqF.set(3200.0f, 0.9f, fDb, sr_); }
        if (std::fabs(hDb - s.eqHDb) > 0.05f) { s.eqHDb = hDb; s.eqH.set(8000.0f, 1.0f, hDb, sr_); }

        EarTarget t[2];
        headEar(t[0], d, -1.0f, sr_, nearField, k, monoSafe, !light);
        headEar(t[1], d,  1.0f, sr_, nearField, k, monoSafe, !light);
        t[0].itd *= itdScale; t[1].itd *= itdScale;

        // Delays, slew-limited so a jump cannot click or chirp: propagation at most 0.4..4.4 % pitch, the
        // interaural delay and the room pre-delay at most 5 %.
        if (snap) { s.prop = propT; s.pre = preT; s.itd[0] = t[0].itd; s.itd[1] = t[1].itd; }
        else
        {
            const float maxStep = (float)kCtrl * (0.004f + 0.04f * dop);
            s.prop += clamp(propT - s.prop, -maxStep, maxStep);
            const float maxPre = (float)kCtrl * 0.05f;
            s.pre += clamp(preT - s.pre, -maxPre, maxPre);
            for (int ear = 0; ear < 2; ++ear) s.itd[ear] += clamp(t[ear].itd - s.itd[ear], -maxPre, maxPre);
        }

        float base[2], gain[2], rg[2];
        for (int ear = 0; ear < 2; ++ear)
        {
            base[ear] = 1.0f + s.prop + s.itd[ear];
            gain[ear] = t[ear].gain * kHeadNorm * distGain;
            const float p = ear == 0 ? -d.x : d.x;                     // 1 = the source is at this ear
            rg[ear] = std::cos(0.78539816f * (1.0f - p)) * roomScale;  // room send rises with distance
        }
        const float rt = 1.0f + s.prop + s.pre;
        const float ex = d.x, ef = d.f;   // encoded horizontally (a raised sound is a little quieter in the echo)

        bool anyTap = false;
        for (int ear = 0; ear < 2; ++ear)
            for (int i = 0; i < kTaps; ++i)
                anyTap = anyTap || t[ear].tapG[i] != 0.0f || s.tapG[ear][i] != 0.0f;
        s.taps = anyTap;

        if (snap)
        {
            for (int ear = 0; ear < 2; ++ear)
            {
                s.base[ear] = base[ear]; s.gain[ear] = gain[ear]; s.b0[ear] = t[ear].b0; s.b1[ear] = t[ear].b1;
                s.rear[ear] = t[ear].rear; s.roomG[ear] = rg[ear];
                s.baseInc[ear] = s.gainInc[ear] = s.b0Inc[ear] = s.b1Inc[ear] = s.rearInc[ear] = s.roomGInc[ear] = 0.0f;
                for (int i = 0; i < kTaps; ++i)
                {
                    s.tapD[ear][i] = t[ear].tapD[i]; s.tapG[ear][i] = t[ear].tapG[i];
                    s.tapDInc[ear][i] = s.tapGInc[ear][i] = 0.0f;
                }
            }
            s.roomTap = rt; s.roomTapInc = 0.0f;
            s.airC = airC; s.airCInc = 0.0f;
            s.send = distGain; s.sendInc = 0.0f;
            s.encX = ex; s.encF = ef; s.encXInc = s.encFInc = 0.0f;
            return;
        }
        for (int ear = 0; ear < 2; ++ear)
        {
            s.baseInc[ear] = (base[ear] - s.base[ear]) * invN;
            s.gainInc[ear] = (gain[ear] - s.gain[ear]) * invN;
            s.b0Inc[ear] = (t[ear].b0 - s.b0[ear]) * invN;
            s.b1Inc[ear] = (t[ear].b1 - s.b1[ear]) * invN;
            s.rearInc[ear] = (t[ear].rear - s.rear[ear]) * invN;
            s.roomGInc[ear] = (rg[ear] - s.roomG[ear]) * invN;
            for (int i = 0; i < kTaps; ++i)
            {
                s.tapDInc[ear][i] = (t[ear].tapD[i] - s.tapD[ear][i]) * invN;
                s.tapGInc[ear][i] = (t[ear].tapG[i] - s.tapG[ear][i]) * invN;
            }
        }
        s.roomTapInc = (rt - s.roomTap) * invN;
        s.airCInc = (airC - s.airC) * invN;
        s.sendInc = (distGain - s.send) * invN;
        s.encXInc = (ex - s.encX) * invN;
        s.encFInc = (ef - s.encF) * invN;
    }

    Emitter em_[kMaxEmitters + kMaxExtra];
    bool runs_[kMaxEmitters + kMaxExtra] = { true };
    float flockMain_ = 1.0f, extra_[kMaxExtra] = {};
    int extraRest_[kMaxExtra] = {};
    float apart_[kMaxExtra] = {};
    double strayCyc_ = 0.0, dance_ = 0.0, danceInc_ = 0.0;
    bearings::Whirl whirl_;
    bearings::Away away_;
    float sent_ = 0.0f;
    bearings::Walls walls_;
    int place_ = 0, mediumFor_ = -1;
    float placeAmt_ = 0.0f, wallLevel_ = 0.6f;
    Biquad medium_[2][2];
    LinearRamp tailGain_;
    bearings::Crosstalk xtc_;
    int listenMode_ = 0;
    float listenAmt_ = 0.0f, listenT_ = 0.0f, lastEl_ = -1000.0f;
    int numEm_ = 1;
    bool stereo_ = true, stereoWas_ = true;
    Biquad xo_[2][9];
    float lastLowX_ = -1.0f, lastHighX_ = -1.0f;
    bool splitWas_ = false;
    Room room_;
    float roomTail_ = 0.0f;
    EchoLoop echo_;
    Speaker spk_[kNumSpk];
    float spkK_ = -1.0f;
    bool spkMono_ = false, echoWasOn_ = false;
    float echoT_ = 0.0f, echoAmt_ = 0.0f, echoDelay_ = -1.0f, echoDelayT_ = 1.0f, echoFb_ = 0.5f, echoDampC_ = 0.5f;
    float echoStepRad_ = 0.0f, duckGain_ = 1.0f, echoTail_ = 0.0f;
    float sr_ = 44100.0f;
    float airW0_ = 1.0f, airNorm_ = 1.0f, a1_ = 0.0f, rearC_ = 0.5f;
    float powCoef_ = 0.0f, power_ = 0.0f, peak_ = 0.0f;
    float fol_ = 0.0f, fast_ = 0.0f, slow_ = 0.0f;
    int holdoff_ = 0;
    int64_t hits_ = 0;
    float stepCur_ = 0.0f, stepTarget_ = 0.0f, throw_ = 0.0f;
    double cycles_ = 0.0, inc_ = 0.0, rateOffset_ = 0.0;
    int ctrlCount_ = 0;
    bool snap_ = true;
    int meterWait_ = 0;
    float lastAz_ = -1000.0f, lastDist_ = -1000.0f, lastDot_[kDotRows] = {};
    LinearRamp mix_, out_, roomAmt_;
};

MPC_PLUGIN_ENTRY(Bearings)
