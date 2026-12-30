// Whirlpool - a rotary speaker cabinet, done properly, with a few twists. By Groundswell. MIT licence.
//
// SIGNAL FLOW
//
//   in L+R --(mono)--> Valve drive --> crossover --+--> DRUM rotor (bass) ------+--> two mics --> room --+
//                     (optional)      (LR4)        |                            |    (Mic Angle,         |
//                                                  +--> [MID rotor, Spiral] ----+     Distance)          |
//                                                  +--> HORN rotor (treble) ----+                        |
//                                                                                                        v
//   out <-- Output <-- dry/wet Mix <-- Submerge (wobble, low-pass, soft transients, bubbles) <-- Orbit <-+
//
// A rotor is a short delay line that every mic reads with its own delay and gain, both computed from the
// rotor's angle relative to that mic:
//   * Doppler: the horn mouth (or drum opening) moves towards and away from the mic, so the delay swings by
//     radius/c * (1 - cos a). That is a modulated delay line: real pitch modulation, not a chorus guess.
//   * Amplitude: the horn beams. Facing the mic it is loud and bright, facing away it is quiet and dark, so
//     the gain and a one-pole low-pass both follow the angle (horn: beam^2, drum: a softer beam).
//   * Horn reflection: the sound the horn throws away from the mic comes back off the cabinet and the room a
//     little later, with the opposite Doppler. That second path is what makes the classic swirl dense.
//
// Rotor motion is computed at control rate (every <= 16 samples) and every per-sample value is ramped
// linearly between ticks, so speed changes are phase-continuous and click-free. Angles live in revolutions
// and are looked up in a sine table: no per-sample sin/cos/exp/pow.
//   * Inertia: each rotor approaches its target speed exponentially; Accel/Decel are the times to reach 95 %.
//     The horn is light, the drum heavy, so their spin-ups overlap the way the real thing does.
//   * Brake: rotors coast down; below ~1 rev/s they switch to a constant-deceleration glide that ends exactly
//     on the Park angle (never reversing). Moving Park while parked glides them to the new angle.
//   * Sync: speeds become one revolution per division of the song, and once at speed a gentle phase lock
//     (at most +-30 % speed trim) lines the horn up with the beat. Quantise holds a Slow/Fast change until
//     the next beat or bar; the block is split at that exact sample.
//
// MODES
//   Classic : horn + drum.
//   Spiral  : three bands (low / mid / high) spinning at a chosen ratio (2:3:4, 3:5:7 ...), the high band at
//             the horn's speed. With Sync each band turns a whole number of times per cycle: a polyrhythm.
//   Vortex  : one Spin control from 0.05 Hz (a seasick wobble) to 80 Hz (AM and Doppler sidebands: ring-mod
//             growl and metallic shimmer). Speed moves on a log curve with the rotors' inertia.
//
// Twists that work in every mode: Surge (input level spins it up), Auto (wanders between Slow and Fast or
// alternates on a bar cycle), Submerge (sinks the cabinet underwater), Orbit (the whole sound circles the
// listener; speaker-friendly amplitude/phase panning, not Bearings' binaural head model).
//
// 1.1 (WhirlpoolParts.h): a Tube drive beside the Valve one; a cabinet (Wood, Small, Torn) between the drive and the
// crossover; a Stereo input, where each mic hears its own side through a second set of rotor lines; Plunge (hold), which
// winds the rotors up into the vortex and lets them go; and a Tape brake after the Mix, which drags the pitch down to a
// stop and winds back up to land in time. All of them are off or neutral by default.
//
// CPU: Classic ~3 SVF ticks + 6 delay reads + 6 one-poles + 8 room taps per sample; Spiral adds one rotor.

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/tempo.h"
#include "WhirlpoolParts.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace wp {

constexpr int    kTick   = 16;          // control-rate tick, samples (chunks are cut shorter at beat lines)
constexpr int    kSinN   = 2048;
constexpr double kC      = 343.0;       // speed of sound, m/s
constexpr float  kTwoPi  = 6.28318530718f;

// ---------------------------------------------------------------------------------------------------------
// Sine table (revolutions in, -1..1 out)
// ---------------------------------------------------------------------------------------------------------
struct SinTable
{
    float t[kSinN + 1];
    SinTable() { for (int i = 0; i <= kSinN; ++i) t[i] = (float)std::sin(6.283185307179586 * i / kSinN); }
};
static const SinTable& sinTable() { static SinTable s; return s; }

inline float sinRev(double ph)
{
    const float* t = sinTable().t;
    double x = ph - std::floor(ph);
    x *= kSinN;
    int i = (int)x;
    if (i >= kSinN) i = kSinN - 1;
    const float f = (float)(x - i);
    return t[i] + f * (t[i + 1] - t[i]);
}
inline float cosRev(double ph) { return sinRev(ph + 0.25); }
inline double frac(double x) { return x - std::floor(x); }
inline double wrapSigned(double x) { return x - std::floor(x + 0.5); }   // -0.5 .. 0.5

// ---------------------------------------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------------------------------------
// A per-sample linear ramp between control ticks.
struct Ramp
{
    float v = 0.0f, inc = 0.0f;
    void to(float target, float invN) { inc = (target - v) * invN; }
    void snap(float x) { v = x; inc = 0.0f; }
    float next() { const float o = v; v += inc; return o; }
};

// A power-of-two delay line with linear and 4-point Hermite reads (delay in samples, >= 1).
struct Line
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    void prepare(int minLen)
    {
        int n = 64; while (n < minLen) n <<= 1;
        buf.assign((size_t)n, 0.0f); mask = n - 1; w = 0;
    }
    void clear() { std::fill(buf.begin(), buf.end(), 0.0f); w = 0; }
    void write(float x) { buf[(size_t)w] = x; w = (w + 1) & mask; }
    float readLin(float d) const
    {
        const float p = (float)w - 1.0f - d;
        const int i = (int)std::floor(p);
        const float f = p - (float)i;
        const float a = buf[(size_t)(i & mask)], b = buf[(size_t)((i + 1) & mask)];
        return a + f * (b - a);
    }
    float readHerm(float d) const
    {
        const float p = (float)w - 1.0f - d;
        const int i = (int)std::floor(p);
        const float f = p - (float)i;
        const float xm = buf[(size_t)((i - 1) & mask)], x0 = buf[(size_t)(i & mask)];
        const float x1 = buf[(size_t)((i + 1) & mask)], x2 = buf[(size_t)((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm);
        const float c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
};

// Topology-preserving SVF with an explicit damping k (sqrt 2 = Butterworth). Coefficients set at tick rate.
struct Svf
{
    float a1 = 0, a2 = 0, a3 = 0, k = 1.41421356f, s1 = 0, s2 = 0;
    void set(float hz, float sr, float damp)
    {
        hz = mpc::clamp(hz, 10.0f, 0.45f * sr);
        const float g = std::tan(3.14159265f * hz / sr);
        k = damp;
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void copyFrom(const Svf& o) { a1 = o.a1; a2 = o.a2; a3 = o.a3; k = o.k; }      // coefficients only
    void reset() { s1 = s2 = 0.0f; }
    inline void run(float x, float& lp, float& hp)
    {
        const float v3 = x - s2;
        const float v1 = a1 * s1 + a2 * v3;
        const float v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
        lp = v2; hp = x - k * v1 - v2;
    }
    inline float lp(float x) { float l, h; run(x, l, h); return l; }
    inline float hp(float x) { float l, h; run(x, l, h); return h; }
};

// Linkwitz-Riley 4th-order split: two Butterworth sections per side.
struct Split
{
    Svf a, lo2, hi2;
    void set(float hz, float sr) { a.set(hz, sr, 1.41421356f); lo2.set(hz, sr, 1.41421356f); hi2.set(hz, sr, 1.41421356f); }
    void copyFrom(const Split& o) { a.copyFrom(o.a); lo2.copyFrom(o.lo2); hi2.copyFrom(o.hi2); }
    void reset() { a.reset(); lo2.reset(); hi2.reset(); }
    inline void run(float x, float& lo, float& hi)
    {
        float l, h; a.run(x, l, h);
        lo = lo2.lp(l); hi = hi2.hp(h);
    }
};

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }   // 0..1
    float bi() { return uni() * 2.0f - 1.0f; }
};

// A smooth chaotic wander in -1..1: a new random target at random intervals, through two one-poles.
struct Wander
{
    float target = 0, a = 0, b = 0, timer = 0;
    float minT = 0.4f, maxT = 1.2f;
    float tick(float dt, Rng& r, float coef)
    {
        timer -= dt;
        if (timer <= 0.0f) { target = r.bi(); timer = minT + (maxT - minT) * r.uni(); }
        a += coef * (target - a);
        b += coef * (a - b);
        return b;
    }
};

// ---------------------------------------------------------------------------------------------------------
// The rotor's motion
// ---------------------------------------------------------------------------------------------------------
struct Rotor
{
    double angle = 0.0;   // revolutions, 0..1; 0 = facing the front (between the mics)
    float  speed = 0.0f;  // rev/s, signed (Spiral may counter-rotate)
    float  used  = 0.0f;  // speed actually applied this tick (speed + phase-lock trim)
    bool   parking = false, parked = false;
    float  remain = 0.0f; int dir = 1;

    // set by the speed brain each tick
    float  target = 0.0f, accel = 1.0f, decel = 1.0f;
    bool   logRamp = false;
    bool   lock = false; double lockPhase = 0.0; float lockTau = 0.6f;
    float  vPark = 1.0f;

    void reset(double a, float s) { angle = a; speed = used = s; parking = parked = false; remain = 0; }

    void update(float dt, bool brake, double park)
    {
        if (brake)
        {
            if (parked || (!parking && std::fabs(speed) < 1.0e-4f))
            {
                // at rest: glide to the Park angle (it may have moved)
                parked = true; parking = false; speed = 0.0f;
                const double err = wrapSigned(park - angle);
                const double step = err * (1.0 - std::exp(-dt / 0.25f));
                angle = frac(angle + step);
                used = (float)(step / dt);
                return;
            }
            if (!parking)
            {
                if (std::fabs(speed) <= vPark)
                {
                    dir = speed >= 0.0f ? 1 : -1;
                    double r = dir > 0 ? frac(park - angle) : frac(angle - park);
                    const double minDist = 0.5 * std::fabs(speed) * mpc::clamp(decel * 0.5f, 0.4f, 3.0f);
                    while (r < minDist) r += 1.0;
                    remain = (float)r; parking = true;
                }
                else
                {
                    speed -= speed * (1.0f - std::exp(-dt * 3.0f / decel));
                    used = speed;
                    angle = frac(angle + (double)speed * dt);
                    return;
                }
            }
            // constant deceleration that ends exactly on the Park angle (recomputed each tick, so it converges)
            const float v = std::fabs(speed);
            const float a = v * v / (2.0f * std::fmax(remain, 1.0e-7f));
            float vn = v - a * dt; if (vn < 0.0f) vn = 0.0f;
            float move = 0.5f * (v + vn) * dt; if (move > remain) move = remain;
            remain -= move;
            angle = frac(angle + (double)dir * move);
            speed = (float)dir * vn;
            used = (float)dir * move / dt;
            if (remain < 1.0e-6f || vn < 1.0e-4f)
            {
                angle = frac(park); speed = 0.0f; parking = false; parked = true;
            }
            return;
        }

        parking = false; parked = false;
        const float T = (std::fabs(target) > std::fabs(speed) ? accel : decel) * (1.0f / 3.0f);
        const float c = 1.0f - std::exp(-dt / std::fmax(T, 1.0e-3f));
        if (logRamp && target * speed > 0.0f && std::fabs(speed) > 1.0e-3f)
            speed *= std::pow(target / speed, c);
        else
            speed += (target - speed) * c;

        used = speed;
        if (lock && std::fabs(speed - target) < 0.03f * std::fabs(target))
        {
            const float err = (float)wrapSigned(lockPhase - angle);
            const float lim = 0.3f * std::fabs(target);
            used += mpc::clamp(err / lockTau, -lim, lim);
        }
        angle = frac(angle + (double)used * dt);
    }
};

// One rotor as heard by one mic: the ramps for its direct path (and the horn's reflection).
struct Tap
{
    Ramp d, g, k, dr, gr;
    float lp = 0.0f, lpr = 0.0f;
    void reset() { lp = lpr = 0.0f; }
};

// Spiral ratios (low, mid, high); the largest magnitude turns at the horn's speed.
struct Ratio { const char* name; float r[3]; };
static const Ratio kRatios[] = {
    {"2:3:4", {2, 3, 4}}, {"1:2:3", {1, 2, 3}}, {"3:4:5", {3, 4, 5}}, {"1:2:4", {1, 2, 4}},
    {"2:3:5", {2, 3, 5}}, {"3:5:7", {3, 5, 7}}, {"4:3:2", {4, 3, 2}}, {"2:-3:4", {2, -3, 4}},
};
constexpr int kNumRatios = (int)(sizeof(kRatios) / sizeof(kRatios[0]));

// Rotor sync divisions: beats per revolution (bar-based ones use the time signature).
struct Div { const char* name; float beats; bool bars; };
static const Div kRotorDivs[] = {
    {"2 Bars", 2, true}, {"1 Bar", 1, true}, {"1/2", 2, false}, {"1/4", 1, false}, {"1/8T", 1.0f / 3.0f, false},
    {"1/8", 0.5f, false}, {"1/16T", 1.0f / 6.0f, false}, {"1/16", 0.25f, false}, {"1/32", 0.125f, false},
};
constexpr int kNumRotorDivs = (int)(sizeof(kRotorDivs) / sizeof(kRotorDivs[0]));
static const Div kOrbitDivs[] = {
    {"8 Bars", 8, true}, {"4 Bars", 4, true}, {"2 Bars", 2, true}, {"1 Bar", 1, true}, {"1/2", 2, false}, {"1/4", 1, false},
};
constexpr int kNumOrbitDivs = (int)(sizeof(kOrbitDivs) / sizeof(kOrbitDivs[0]));

inline double divBeats(const Div& d, double barBeats) { return d.bars ? d.beats * barBeats : d.beats; }

// Vortex Spin: 0..100 % -> 0.05 .. 80 Hz on a log curve (chorale ~38 %, tremolo ~67 %).
inline float spinHz(float pct) { return 0.05f * std::pow(1600.0f, mpc::clamp(pct, 0.0f, 100.0f) * 0.01f); }

} // namespace wp

// =========================================================================================================
class Whirlpool : public mpc::Plugin
{
public:
    // Parameter indices. IDs and ORDER ARE PERMANENT once released: append new ones at the end.
    enum
    {
        kOutput = 0,   // dB, master level (parameter 0: nudged by the host on load, harmless)
        kMix,          // % wet
        kSpeed,        // Slow / Fast (latching; the classic switch)
        kFastHold,     // momentary: Fast while held
        kBrake,        // latching brake: rotors coast to a stop at Park
        kBrakeHold,    // momentary brake
        kPark,         // degrees: where the rotors stop (0 = horn facing the front, 180 = facing away)
        kMode,         // Classic / Spiral / Vortex
        kHornSlow, kHornFast, kHornAccel, kHornDecel,   // Hz, Hz, s, s
        kDrumSlow, kDrumFast, kDrumAccel, kDrumDecel,   // Hz, Hz, s, s
        kCrossover,    // Hz, horn/drum split (Spiral bands at /2.5 and x2.5)
        kBalance,      // %, + = more horn, - = more drum
        kDrive,        // %, valve drive before the speaker (0 = clean, bypassed)
        kDoppler,      // %, Doppler depth (100 = real radius)
        kAmDepth,      // %, amplitude/filter beaming depth
        kMicAngle,     // degrees between the two mics (0 = mono, 180 = opposite sides)
        kDistance,     // %, mics farther away: less throb, more room
        kSync,         // rotor speeds (and Orbit) lock to the song
        kSlowDiv, kFastDiv,   // one revolution per ... at Slow / Fast when synced
        kQuantise,     // Off / Beat / Bar: when a Slow/Fast change lands
        kSpiral,       // Spiral band ratio
        kSpin,         // %, Vortex speed
        kSurge,        // %, input level pushes the speed towards Fast
        kResponse,     // ms, Surge follower time
        kAuto,         // Off / Wander / 1 Bar / 2 Bars / 4 Bars
        kSubmerge,     // %, underwater macro
        kBubbles,      // %, bubble texture inside Submerge
        kOrbit,        // %, how much of the sound circles the listener
        kOrbitRate,    // Hz (free)
        kOrbitDiv,     // one circle per ... (Sync on)
        // 1.1
        kCabinet,      // Open (the bare rotors of 1.0) / Wood / Small / Torn
        kDriveType,    // Valve (1.0) / Tube
        kStereoIn,     // Mono (like a real cabinet) / Stereo: left and right spin side by side
        kBrakeType,    // Rotor / Tape: braking drags the pitch down to a stop as well
        kTapeTime,     // s, how long the tape takes to stop, and to wind back up
        kPlunge,       // hold button: the rotors wind up into the vortex; let go and they slow down
        kPlungeTime,   // how long the wind-up takes
        kPlungeTo,     // %, the speed at the bottom (same scale as Spin)
        kTurn,         // display: the angle of the whirlpool on the panel
        kNumParams
    };
    enum { kModeClassic = 0, kModeSpiral, kModeVortex };

    Whirlpool() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        (void)wp::sinTable();
        std::vector<std::string> ratios, rdivs, odivs;
        for (int i = 0; i < wp::kNumRatios; ++i) ratios.push_back(wp::kRatios[i].name);
        for (int i = 0; i < wp::kNumRotorDivs; ++i) rdivs.push_back(wp::kRotorDivs[i].name);
        for (int i = 0; i < wp::kNumOrbitDivs; ++i) odivs.push_back(wp::kOrbitDivs[i].name);

        addParam(floatParam("output", "Output", -24.0f, 12.0f, 0.0f, "dB", 1));
        addParam(floatParam("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(choiceParam("speed", "Speed", {"Slow", "Fast"}, 0));
        auto hold = [this](const char* id, const char* name)
        {   // a hold button: a song never loads with a finger on it
            Param b = boolParam(id, name, false); b.saved = false; addParam(b);
        };
        hold("fasthold", "Fast Hold");
        addParam(boolParam("brake", "Brake", false));
        hold("brakehold", "Brake Hold");
        addParam(floatParam("park", "Park", 0.0f, 360.0f, 0.0f, "deg", 0));
        addParam(choiceParam("mode", "Mode", {"Classic", "Spiral", "Vortex"}, 0));
        addParam(logParam("hornslow", "Horn Slow", 0.1f, 3.0f, 0.80f, "Hz", 2));
        addParam(logParam("hornfast", "Horn Fast", 2.0f, 12.0f, 6.8f, "Hz", 2));
        addParam(logParam("hornaccel", "Horn Accel", 0.1f, 10.0f, 0.9f, "s", 2));
        addParam(logParam("horndecel", "Horn Decel", 0.1f, 10.0f, 1.6f, "s", 2));
        addParam(logParam("drumslow", "Drum Slow", 0.1f, 3.0f, 0.67f, "Hz", 2));
        addParam(logParam("drumfast", "Drum Fast", 2.0f, 12.0f, 5.8f, "Hz", 2));
        addParam(logParam("drumaccel", "Drum Accel", 0.2f, 20.0f, 4.5f, "s", 2));
        addParam(logParam("drumdecel", "Drum Decel", 0.2f, 20.0f, 5.5f, "s", 2));
        addParam(logParam("crossover", "Crossover", 200.0f, 3000.0f, 800.0f, "Hz", 0));
        addParam(floatParam("balance", "Balance", -100.0f, 100.0f, 0.0f, "", 0));   // "Horn 40" / "Drum 40"
        addParam(floatParam("drive", "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("doppler", "Doppler", 0.0f, 200.0f, 100.0f, "%", 0));
        addParam(floatParam("amdepth", "AM Depth", 0.0f, 150.0f, 100.0f, "%", 0));
        addParam(floatParam("micangle", "Mic Angle", 0.0f, 180.0f, 120.0f, "deg", 0));
        addParam(floatParam("distance", "Distance", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(boolParam("sync", "Sync", false));
        addParam(choiceParam("slowdiv", "Slow Div", rdivs, 2));
        addParam(choiceParam("fastdiv", "Fast Div", rdivs, 7));
        addParam(choiceParam("quantise", "Quantise", {"Off", "Beat", "Bar"}, 0));
        addParam(choiceParam("spiral", "Spiral", ratios, 0));
        addParam(floatParam("spin", "Spin", 0.0f, 100.0f, 50.0f, "", 0));   // shown in Hz by formatValue
        addParam(floatParam("surge", "Surge", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam("response", "Response", 20.0f, 2000.0f, 300.0f, "ms", 0));
        addParam(choiceParam("auto", "Auto", {"Off", "Wander", "1 Bar", "2 Bars", "4 Bars"}, 0));
        addParam(floatParam("submerge", "Submerge", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("bubbles", "Bubbles", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(floatParam("orbit", "Orbit", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam("orbitrate", "Orbit Rate", 0.05f, 4.0f, 0.25f, "Hz", 2));
        addParam(choiceParam("orbitdiv", "Orbit Div", odivs, 3));

        addParam(choiceParam("cabinet", "Cabinet", {"Open", "Wood", "Small", "Torn"}, 0));
        addParam(choiceParam("drivetype", "Drive Type", {"Valve", "Tube"}, 0));
        addParam(choiceParam("stereoin", "Input", {"Mono", "Stereo"}, 0));
        addParam(choiceParam("braketype", "Brake Type", {"Rotor", "Tape"}, 0));
        addParam(logParam("tapetime", "Tape Time", 0.1f, 4.0f, 0.8f, "s", 2));
        hold("plunge", "Plunge");
        addParam(choiceParam("plungetime", "Plunge Time", {"Instant", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars"}, 3));
        addParam(floatParam("plungeto", "Plunge To", 50.0f, 100.0f, 86.0f, "", 0));   // shown in Hz by formatValue
        {
            Param m = floatParam("turn", "Turn", 0.0f, 1.0f, 0.0f, "", 2);
            m.automatable = false; m.saved = false;
            addParam(m);
        }
        hb_.design();

        wobAm_.minT = 0.06f; wobAm_.maxT = 0.25f;
        rng_.s = 0x2545F491u;
        addPrograms();
    }

    // ------------------------------------------------------------------------------------------------------
    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = (float)sampleRate;
        setDerivedConstants();
        for (auto& r : rotorLine_) for (auto& l : r) l.prepare((int)(0.012f * sr_) + 8);
        tape_.prepare(sr_);
        roomLine_.prepare((int)(0.045f * sr_) + 8);
        orbitLine_.prepare((int)(0.008f * sr_) + 8);
        for (auto& l : wobLine_) l.prepare((int)(0.016f * sr_) + 8);
        static const float tapsMs[2][4] = {{7.3f, 13.1f, 19.7f, 29.3f}, {8.9f, 15.7f, 23.3f, 31.1f}};
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 4; ++i) roomTap_[c][i] = tapsMs[c][i] * 0.001f * sr_;
        reset();
    }

    void reset() override
    {
        for (auto& r : rotorLine_) for (auto& l : r) l.clear();
        roomLine_.clear(); orbitLine_.clear();
        for (auto& l : wobLine_) l.clear();
        for (int c = 0; c < 2; ++c) resetChannel(c);
        for (auto& r : tap_) for (auto& t : r) t.reset();
        roomLp_[0] = roomLp_[1] = 0.0f;
        orbLp_[0] = orbLp_[1] = 0.0f;
        subSvf_[0].reset(); subSvf_[1].reset();
        envIn_ = envFast_ = envSlow_ = 0.0f;
        bubLp_ = 0.0f;
        for (auto& b : bub_) b.active = false;

        const bool fast = getInt(kSpeed) == 1;
        fastState_ = fast; pendingFast_ = false;
        const int mode = getInt(kMode);
        activeMode_ = mode; modeFade_ = 1.0f;
        cab_ = getInt(kCabinet); driveType_ = getInt(kDriveType); stereo_ = getInt(kStereoIn) == 1;
        setCabinet();
        plunge_ = 0.0f; plunging_ = false; plungeEase_ = 0.0f;
        shownTurn_ = -1; turnWait_ = 0.0f; turnAngle_ = 0.0;
        lastPlaying_ = false; freeBeat_ = 0.0; lastBar_ = -1; autoFast_ = false;

        // start the rotors at their resting speed for the current settings, so a fresh load spins at once
        computeTargets(120.0, 4.0, 0.0, false, 0.0f);
        const bool brake = getBool(kBrake) || getBool(kBrakeHold);
        const double park = get(kPark) / 360.0;
        static const double startAngle[3] = {0.5, 0.3, 0.0};
        for (int i = 0; i < 3; ++i)
        {
            rot_[i].reset(brake ? park : startAngle[i], brake ? 0.0f : rot_[i].target);
            if (brake) rot_[i].parked = true;
        }
        tape_.reset(brake && getInt(kBrakeType) == 1);
        orbit_.reset(0.0, 0.0f);

        // control smoothers snap to the current values
        sm_.snap(this);
        for (int r = 0; r < 3; ++r) for (int m = 0; m < 2; ++m) { snapTap(r, m); }
        outGain_.snap(outputGain());
        mixR_.snap(get(kMix) * 0.01f);
        orbitR_.snap(0.0f); subR_.snap(0.0f); subMake_.snap(1.0f);
        softR_.snap(1.0f); bubAmR_.snap(1.0f);
        drvWetR_.snap(0.0f);
        xfLo_ = xfHi_ = 0.0f; xfInit_ = false;
        updateSplits(1.0f);
    }

    // ------------------------------------------------------------------------------------------------------
    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1) return;
        const float* inL = (ctx.numInputs > 0 && ctx.inputs) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.numInputs > 1 && ctx.inputs) ? ctx.inputs[1] : inL;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;

        // ---- transport ----------------------------------------------------------------------------------
        const mpc::Transport& tr = ctx.transport;
        const bool playing = tr.valid && tr.playing && tr.ppqValid;
        const double bpm = (tr.valid && tr.tempoValid) ? (double)mpc::dsp::safeBpm(tr.bpm) : 120.0;
        double barBeats = 4.0;
        if (tr.valid && tr.timeSigNumerator > 0 && tr.timeSigDenominator > 0)
            barBeats = mpc::clamp((double)tr.timeSigNumerator * 4.0 / (double)tr.timeSigDenominator, 1.0, 16.0);
        const double beatsPerSample = bpm / (60.0 * (double)sr_);
        const double ppq0 = playing ? tr.ppqPos : 0.0;

        // ---- parameters, once per block -----------------------------------------------------------------
        const int quant = getInt(kQuantise);
        const int autoMode = getInt(kAuto);
        const bool reqLatched = getInt(kSpeed) == 1;
        const bool fastHold = getBool(kFastHold);
        const bool brakeOn = getBool(kBrake) || getBool(kBrakeHold);
        const double park = wp::frac(get(kPark) / 360.0);
        const int wantMode = getInt(kMode);
        const int wantCab = getInt(kCabinet), wantType = getInt(kDriveType);
        const bool wantStereo = getInt(kStereoIn) == 1;
        const bool tapeOn = getInt(kBrakeType) == 1 || !tape_.idle();
        if (!tapeOn) tape_.filled = 0;
        const bool tapeBrake = brakeOn && getInt(kBrakeType) == 1;
        const float tapeStep = 1.0f / (get(kTapeTime) * sr_), tapeFade = 1.0f / (0.005f * sr_);
        const float surgeAmt = get(kSurge) * 0.01f;
        const float respMs = get(kResponse);
        const float atk = 1.0f - std::exp(-1.0f / (0.25f * respMs * 0.001f * sr_));
        const float rel = 1.0f - std::exp(-1.0f / (respMs * 0.001f * sr_));
        const float wetGainTarget = outputGain();
        const float mixTarget = get(kMix) * 0.01f;

        // per-sample smoothing coefficients for the softener envelopes
        const float fAtk = 1.0f - std::exp(-1.0f / (0.0005f * sr_)), fRel = 1.0f - std::exp(-1.0f / (0.030f * sr_));
        const float sAtk = 1.0f - std::exp(-1.0f / (0.030f * sr_)), sRel = 1.0f - std::exp(-1.0f / (0.150f * sr_));

        if (playing && !lastPlaying_) lastBar_ = -1;
        lastPlaying_ = playing;

        int s = 0;
        while (s < n)
        {
            // ---- where are we in the song? (cut the chunk at the next beat line while playing) ----------
            const double ppqS = playing ? ppq0 + (double)s * beatsPerSample : freeBeat_;
            int len = std::min(wp::kTick, n - s);
            if (playing)
            {
                const double nextBeat = std::floor(ppqS + 1.0e-9) + 1.0;
                const int toBeat = (int)std::ceil((nextBeat - ppqS) / beatsPerSample - 1.0e-6);
                if (toBeat > 0 && toBeat < len) len = toBeat;
            }
            const float dt = (float)len / sr_;
            const float invN = 1.0f / (float)len;

            // ---- Auto: at bar lines (song or a free clock at the song's tempo) ---------------------------
            const long long bar = (long long)std::floor(ppqS / barBeats + 1.0e-9);
            if (autoMode != 0 && bar != lastBar_)
            {
                if (autoMode == 1) { if (lastBar_ >= 0 && rng_.uni() < 0.35f) autoFast_ = !autoFast_; }
                else
                {
                    const long long cyc = autoMode == 2 ? 1 : autoMode == 3 ? 2 : 4;
                    autoFast_ = ((bar >= 0 ? bar : -bar) / cyc) % 2 == 1;
                }
            }
            lastBar_ = bar;

            // ---- Slow/Fast, with Quantise -----------------------------------------------------------------
            const bool req = (autoMode != 0 ? autoFast_ : reqLatched) || fastHold;
            if (req != fastState_)
            {
                if (quant == 0 || !playing) { fastState_ = req; pendingFast_ = false; }
                else
                {
                    const double q = quant == 1 ? 1.0 : barBeats;
                    if (!pendingFast_) { pendingFast_ = true; pendingAt_ = std::ceil(ppqS / q - 1.0e-9) * q; }
                    if (ppqS >= pendingAt_ - 1.0e-7) { fastState_ = req; pendingFast_ = false; switchPpq_ = ppqS; }
                }
            }
            else pendingFast_ = false;

            // ---- Mode change: a short dip in the wet signal hides the restructure -------------------------
            if (wantMode != activeMode_ && modeFade_ <= 0.0f) { activeMode_ = wantMode; xfInit_ = false; }
            if (modeFade_ <= 0.0f && (wantCab != cab_ || wantType != driveType_ || wantStereo != stereo_))
            {
                if (wantStereo && !stereo_)
                    for (int r = 0; r < 3; ++r) rotorLine_[r][1].clear();
                cab_ = wantCab; driveType_ = wantType; stereo_ = wantStereo;
                for (int c = 0; c < 2; ++c) { cabinet_[c].reset(); tube_[c].reset(); if (c) resetChannel(c); }
                setCabinet();
            }

            // ---- Plunge ------------------------------------------------------------------------------------
            movePlunge(bpm, barBeats, dt);
            const bool brake = brakeOn && plunge_ <= 0.0f;

            // ---- smoothed controls, targets, rotor motion --------------------------------------------------
            sm_.tick(this, dt);
            const float lvlDb = 20.0f * std::log10(envIn_ + 1.0e-9f);
            const float surgeT = surgeAmt * mpc::clamp((lvlDb + 45.0f) / 30.0f, 0.0f, 1.0f);
            computeTargets(bpm, barBeats, ppqS, playing, surgeT);
            if (plunge_ > 0.0f || settling_ > 0.0f) aimPlunge(dt);
            for (int i = 0; i < 3; ++i) rot_[i].update(dt, brake, park);
            updateOrbit(bpm, barBeats, ppqS, playing, dt);
            updateSplits(dt);
            for (int r = 0; r < 3; ++r) for (int m = 0; m < 2; ++m) aimTap(r, m, invN);
            aimOrbit(invN);
            aimSubmerge(dt, invN);

            outGain_.to(wetGainTarget, invN);
            mixR_.to(plungeEase_ > 0.0f ? mixTarget + plungeEase_ * (1.0f - mixTarget) : mixTarget, invN);
            drvWetR_.to(mpc::clamp(sm_.drive * 12.0f, 0.0f, 1.0f), invN);
            const float drvPre = mpc::dsp::dbToGain(sm_.drive * 30.0f);
            const float drvPost = 1.0f / std::pow(drvPre, 0.42f);
            const float tubePre = mpc::dsp::dbToGain(2.0f + sm_.drive * 32.0f);
            const float tubePost = kTubeGain / std::pow(tubePre, 0.28f);
            const bool tube = driveType_ == 1;
            const int cab = cab_, nCh = stereo_ ? 2 : 1;
            const float cabGain = kCabGain[cab];
            const float roomLvl = 0.55f * sm_.dist;
            const float directLvl = kWetGain * (1.0f - 0.3f * sm_.dist);
            const float hornG = std::fmin(1.0f, 1.0f + sm_.balance) * directLvl;
            const float drumG = std::fmin(1.0f, 1.0f - sm_.balance) * directLvl;
            const int mode = activeMode_;
            const bool spiral = mode == kModeSpiral;
            const float fadeStep = 1.0f / (0.006f * sr_);
            const bool fadeDown = wantMode != activeMode_ || wantCab != cab_ || wantType != driveType_ || wantStereo != stereo_;
            const bool doOrbit = orbitR_.v > 1.0e-5f || orbitR_.inc != 0.0f;
            const bool doSub = subR_.v > 1.0e-5f || subR_.inc != 0.0f;

            // ---- audio ----------------------------------------------------------------------------------------
            for (int i = s; i < s + len; ++i)
            {
                const float xl = inL ? inL[i] : 0.0f;
                const float xr = inR ? inR[i] : xl;
                const float xm = 0.5f * (xl + xr);
                const float ax = std::fabs(xm);
                envIn_ += (ax > envIn_ ? atk : rel) * (ax - envIn_);

                const float dw = drvWetR_.next();
                const float noise = cab == wp::kCabTorn ? cabRng_.bi() : 0.0f;
                for (int c = 0; c < nCh; ++c)
                {
                    float x = nCh == 1 ? xm : (c == 0 ? xl : xr);
                    // valve drive: tightened low end, asymmetric soft clip, amp-like top roll-off
                    if (dw > 0.0f)
                    {
                        if (tube) x += dw * (tube_[c].process(x, tubePre, tubeC_, hb_) * tubePost - x);
                        else
                        {
                            drvHp_[c] += kDrvHpC * (x - drvHp_[c]);
                            float v = (x - 0.7f * drvHp_[c]) * drvPre;
                            v = mpc::dsp::fastTanh(v + 0.18f) - kTanhBias;
                            drvLp_[c] += kDrvLpC * (v - drvLp_[c]);
                            x += dw * (drvLp_[c] * drvPost * 1.1f - x);
                        }
                    }
                    if (cab != wp::kCabOpen) x = cabGain * cabinet_[c].process(cab, x, noise, coneC_, flapC_);

                    // crossover into the rotors
                    float lo, hi, mid = 0.0f;
                    if (spiral)
                    {
                        float rest; splitA_[c].run(x, lo, rest); splitB_[c].run(rest, mid, hi);
                    }
                    else splitA_[c].run(x, lo, hi);
                    rotorLine_[0][c].write(lo); rotorLine_[1][c].write(mid); rotorLine_[2][c].write(hi);
                }

                float mic[2];
                for (int m = 0; m < 2; ++m)
                {
                    const int c = nCh == 1 ? 0 : m;                 // Stereo: each mic hears its own side, spinning
                    // drum / low band
                    wp::Tap& td = tap_[0][m];
                    float y = rotorLine_[0][c].readLin(td.d.next());
                    td.lp += td.k.next() * (y - td.lp);
                    float acc = td.lp * td.g.next() * drumG;
                    td.dr.next(); td.gr.next();
                    // mid band (Spiral)
                    wp::Tap& tm = tap_[1][m];
                    if (spiral)
                    {
                        y = rotorLine_[1][c].readLin(tm.d.next());
                        tm.lp += tm.k.next() * (y - tm.lp);
                        acc += tm.lp * tm.g.next() * directLvl;
                    }
                    else { tm.d.next(); tm.k.next(); tm.g.next(); }
                    tm.dr.next(); tm.gr.next();
                    // horn / high band, with its reflection
                    wp::Tap& th = tap_[2][m];
                    y = rotorLine_[2][c].readHerm(th.d.next());
                    th.lp += th.k.next() * (y - th.lp);
                    const float yr = rotorLine_[2][c].readLin(th.dr.next());
                    th.lpr += kReflLpC * (yr - th.lpr);
                    acc += (th.lp * th.g.next() + th.lpr * th.gr.next()) * hornG;
                    mic[m] = acc;
                }

                // room: a few early reflections of both mics, darker than the direct sound
                roomLine_.write(0.5f * (mic[0] + mic[1]));
                float cl = mic[0], cr = mic[1];
                if (roomLvl > 0.0f)
                {
                    const float rl = 0.5f * roomLine_.readLin(roomTap_[0][0]) + 0.4f * roomLine_.readLin(roomTap_[0][1])
                                   + 0.3f * roomLine_.readLin(roomTap_[0][2]) + 0.22f * roomLine_.readLin(roomTap_[0][3]);
                    const float rr = 0.5f * roomLine_.readLin(roomTap_[1][0]) + 0.4f * roomLine_.readLin(roomTap_[1][1])
                                   + 0.3f * roomLine_.readLin(roomTap_[1][2]) + 0.22f * roomLine_.readLin(roomTap_[1][3]);
                    roomLp_[0] += kRoomLpC * (rl - roomLp_[0]);
                    roomLp_[1] += kRoomLpC * (rr - roomLp_[1]);
                    cl += roomLvl * roomLp_[0]; cr += roomLvl * roomLp_[1];
                }

                // Orbit: the cabinet circles the listener (level + time difference, darker behind)
                const float od = orbitR_.next();
                const float ogl = orbGL_.next(), ogr = orbGR_.next(), odl = orbDL_.next(), odr = orbDR_.next();
                const float okl = orbKL_.next(), okr = orbKR_.next();
                if (doOrbit)
                {
                    orbitLine_.write(0.5f * (cl + cr));
                    const float a = orbitLine_.readLin(odl), b = orbitLine_.readLin(odr);
                    orbLp_[0] += okl * (a - orbLp_[0]);
                    orbLp_[1] += okr * (b - orbLp_[1]);
                    cl += od * (orbLp_[0] * ogl - cl);
                    cr += od * (orbLp_[1] * ogr - cr);
                }

                // Submerge: wobble (a slow chaotic delay swing), soft transients, low-pass, bubbles
                const float sd = subR_.next();
                const float smk = subMake_.next();
                const float wdl = wobDL_.next(), wdr = wobDR_.next(), soft = softR_.next(), bam = bubAmR_.next();
                if (doSub)
                {
                    const float am = std::fabs(0.5f * (cl + cr));
                    envFast_ += (am > envFast_ ? fAtk : fRel) * (am - envFast_);
                    envSlow_ += (am > envSlow_ ? sAtk : sRel) * (am - envSlow_);
                    wobLine_[0].write(cl); wobLine_[1].write(cr);
                    float wl = wobLine_[0].readLin(wdl) * soft * bam;
                    float wr = wobLine_[1].readLin(wdr) * soft * bam;
                    float bsum = 0.0f;
                    for (auto& bb : bub_)
                    {
                        if (!bb.active) continue;
                        bsum += bb.amp * wp::sinRev(bb.phase);
                        bb.phase += bb.inc; if (bb.phase >= 1.0) bb.phase -= 1.0;
                        bb.inc *= bb.rise; bb.amp *= bb.decay;
                        if (bb.amp < 1.0e-5f) bb.active = false;
                    }
                    bubLp_ += kBubLpC * (bsum - bubLp_);
                    wl = subSvf_[0].lp(wl) * smk + bubLp_;
                    wr = subSvf_[1].lp(wr) * smk + bubLp_;
                    cl += sd * (wl - cl);
                    cr += sd * (wr - cr);
                }

                // mode-change dip
                if (fadeDown) { modeFade_ -= fadeStep; if (modeFade_ < 0.0f) modeFade_ = 0.0f; }
                else if (modeFade_ < 1.0f) { modeFade_ += fadeStep; if (modeFade_ > 1.0f) modeFade_ = 1.0f; }
                cl *= modeFade_; cr *= modeFade_;

                const float mx = mixR_.next(), g = outGain_.next();
                float ol = xl + mx * (cl - xl), orr = xr + mx * (cr - xr);
                if (tapeOn) tape_.process(ol, orr, tapeBrake, tapeStep, tapeFade);      // only listens until you brake
                ol *= g; orr *= g;
                outL[i] = ol;
                if (outR) outR[i] = orr;
            }

            if (!playing) freeBeat_ += (double)len * beatsPerSample;
            s += len;
        }
        for (int c = 0; c < 2; ++c) { cabinet_[c].flush(); tube_[c].flush(); }
        showTurn((float)n / sr_);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char b[48];
        if (index == kSpin || index == kPlungeTo) { const float hz = wp::spinHz(v); std::snprintf(b, sizeof b, hz < 10.0f ? "%.2f Hz" : "%.1f Hz", hz); out = b; return true; }
        if (index == kBalance)
        {
            const int p = (int)std::lround(v);
            if (p == 0) out = "Even";
            else { std::snprintf(b, sizeof b, p > 0 ? "Horn %d" : "Drum %d", p > 0 ? p : -p); out = b; }
            return true;
        }
        return false;
    }

    // ------------------------------------------------------------------------------------------------------
private:
    static constexpr float kWetGain = 1.33f;   // overall cabinet level, calibrated so Classic ~= unity loudness
    static constexpr float kTubeGain = 1.0f;   // Tube against Valve
    static constexpr float kCabGain[wp::kNumCabs] = {1.0f, 0.75f, 0.9f, 0.94f};    // as loud as Open
    static constexpr int kTurnFrames = 24;     // steps of the picture's film strip

    float outputGain() const { const float d = get(kOutput); return std::fabs(d) < 0.01f ? 1.0f : mpc::dsp::dbToGain(d); }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Whirlpool";
        i.vendor = "Groundswell";                    // == plugin.json "manufacturer"
        i.uniqueId = MPC_FOURCC('G', 'B', '7', 'F');  // == "uid" in plugin.json. Never change.
        i.version = 1100;
        i.isInstrument = false;
        i.numInputs = 2; i.numOutputs = 2;
        i.tailSamples = 4410;                        // ~0.1 s: delay lines and the little room
        return i;
    }

    // Smoothed continuous controls (one-pole at tick rate, ~40 ms).
    struct Smooth
    {
        float balance = 0, drive = 0, doppler = 1, am = 1, mic = 120, dist = 0.25f, xover = 800, orbit = 0, sub = 0;
        void read(Whirlpool* p, float& bal, float& drv, float& dop, float& a, float& mc, float& ds, float& xo, float& ob, float& sb)
        {
            bal = p->get(kBalance) * 0.01f; drv = p->get(kDrive) * 0.01f; dop = p->get(kDoppler) * 0.01f;
            a = p->get(kAmDepth) * 0.01f; mc = p->get(kMicAngle); ds = p->get(kDistance) * 0.01f;
            xo = p->get(kCrossover); ob = p->get(kOrbit) * 0.01f; sb = p->get(kSubmerge) * 0.01f;
        }
        void snap(Whirlpool* p) { read(p, balance, drive, doppler, am, mic, dist, xover, orbit, sub); }
        void tick(Whirlpool* p, float dt)
        {
            float bal, drv, dop, a, mc, ds, xo, ob, sb;
            read(p, bal, drv, dop, a, mc, ds, xo, ob, sb);
            const float c = 1.0f - std::exp(-dt / 0.04f);
            balance += c * (bal - balance); drive += c * (drv - drive); doppler += c * (dop - doppler);
            am += c * (a - am); mic += c * (mc - mic); dist += c * (ds - dist);
            xover += c * (xo - xover); orbit += c * (ob - orbit); sub += c * (sb - sub);
        }
    };

    struct Bubble { bool active = false; double phase = 0, inc = 0; float rise = 1, amp = 0, decay = 0; };

    // -------- speed brain: what each rotor is aiming for this tick --------
    void computeTargets(double bpm, double barBeats, double ppq, bool playing, float surgeT)
    {
        const int mode = activeMode_;
        const bool sync = getBool(kSync) && mode != kModeVortex;
        const float t = fastState_ ? 1.0f : mpc::clamp(surgeT, 0.0f, 1.0f);
        const float hornAcc = get(kHornAccel), hornDec = get(kHornDecel);
        const float drumAcc = get(kDrumAccel), drumDec = get(kDrumDecel);

        float hs, hf, ds, df;
        double hornDivBeats = 1.0;
        if (sync)
        {
            const double bS = wp::divBeats(wp::kRotorDivs[mpc::clamp(getInt(kSlowDiv), 0, wp::kNumRotorDivs - 1)], barBeats);
            const double bF = wp::divBeats(wp::kRotorDivs[mpc::clamp(getInt(kFastDiv), 0, wp::kNumRotorDivs - 1)], barBeats);
            hs = (float)(bpm / 60.0 / bS); hf = (float)(bpm / 60.0 / bF);
            ds = hs * kDrumSyncRatio; df = hf * kDrumSyncRatio;
            hornDivBeats = (t >= 1.0f) ? bF : bS;
        }
        else { hs = get(kHornSlow); hf = get(kHornFast); ds = get(kDrumSlow); df = get(kDrumFast); }

        const float hornT = hs + (hf - hs) * t;
        const float drumT = ds + (df - ds) * t;
        const bool canLock = sync && playing && (t <= 0.0f || t >= 1.0f);

        for (auto& r : rot_) { r.logRamp = false; r.lock = false; r.vPark = 1.0f; }

        if (mode == kModeVortex)
        {
            const float hz = wp::spinHz(get(kSpin));
            rot_[2].target = hz;          rot_[2].accel = hornAcc; rot_[2].decel = hornDec;
            rot_[0].target = hz * 0.86f;  rot_[0].accel = drumAcc; rot_[0].decel = drumDec;
            rot_[1].target = hz * 0.93f;  rot_[1].accel = 0.5f * (hornAcc + drumAcc); rot_[1].decel = 0.5f * (hornDec + drumDec);
            for (auto& r : rot_) r.logRamp = true;
        }
        else if (mode == kModeSpiral)
        {
            const wp::Ratio& R = wp::kRatios[mpc::clamp(getInt(kSpiral), 0, wp::kNumRatios - 1)];
            float rmax = 0.0f; for (float v : R.r) rmax = std::fmax(rmax, std::fabs(v));
            const float acc[3] = {drumAcc, 0.5f * (hornAcc + drumAcc), hornAcc};
            const float dec[3] = {drumDec, 0.5f * (hornDec + drumDec), hornDec};
            for (int i = 0; i < 3; ++i)
            {
                const float k = R.r[i] / rmax;
                rot_[i].target = hornT * k; rot_[i].accel = acc[i]; rot_[i].decel = dec[i];
                if (canLock)
                {
                    // band i turns r_i times per (rmax divisions): a polyrhythm that repeats every cycle
                    rot_[i].lock = true;
                    rot_[i].lockPhase = wp::frac(ppq * (double)k / hornDivBeats);
                    rot_[i].lockTau = 0.6f + 0.4f * (float)(2 - i);
                }
            }
        }
        else
        {
            rot_[2].target = hornT; rot_[2].accel = hornAcc; rot_[2].decel = hornDec;
            rot_[0].target = drumT; rot_[0].accel = drumAcc; rot_[0].decel = drumDec; rot_[0].vPark = 0.8f;
            rot_[1].target = 0.5f * (hornT + drumT); rot_[1].accel = 0.5f * (hornAcc + drumAcc); rot_[1].decel = 0.5f * (hornDec + drumDec);
            if (canLock)
            {
                rot_[2].lock = true; rot_[2].lockPhase = wp::frac(ppq / hornDivBeats); rot_[2].lockTau = 0.6f;
                rot_[0].lock = true; rot_[0].lockPhase = wp::frac(ppq * kDrumSyncRatio / hornDivBeats + 0.5); rot_[0].lockTau = 1.2f;
            }
        }
    }

    void resetChannel(int c) { splitA_[c].reset(); splitB_[c].reset(); drvHp_[c] = drvLp_[c] = 0.0f; cabinet_[c].reset(); tube_[c].reset(); }
    void setCabinet() { for (auto& c : cabinet_) if (cab_ != wp::kCabOpen) c.set(cab_, sr_); }

    // -------- Plunge: from wherever the rotors are, along a log curve, to the speed at the bottom --------
    void movePlunge(double bpm, double barBeats, float dt)
    {
        static const double beats[3] = {0.0, 1.0, 2.0};
        const bool want = getBool(kPlunge);
        if (want && !plunging_)
        {
            for (int i = 0; i < 3; ++i)
            {
                const float v = std::fabs(rot_[i].speed);
                plungeFrom_[i] = std::fmax(v, 0.3f);
                plungeDir_[i] = rot_[i].speed < 0.0f ? -1.0f : 1.0f;
            }
            plunge_ = 0.0f;
        }
        else if (!want && plunging_) { settling_ = 3.0f; plunge_ = 0.0f; }
        plunging_ = want;
        settling_ = std::fmax(0.0f, settling_ - dt);
        if (want)
        {
            const int t = mpc::clamp(getInt(kPlungeTime), 0, 5);
            const double b = t < 3 ? beats[t] : barBeats * (double)(1 << (t - 3));
            const float secs = b > 0.0 ? (float)(b * 60.0 / bpm) : 0.05f;
            plunge_ = std::fmin(1.0f, plunge_ + dt / secs);
        }
        // the mix and the throb go to full with it, and come back with the rotors
        const float to = want ? plunge_ : 0.0f;
        plungeEase_ += (1.0f - std::exp(-dt / (want ? 0.02f : 0.15f))) * (to - plungeEase_);
        if (!want && plungeEase_ < 1.0e-4f) plungeEase_ = 0.0f;
    }
    void aimPlunge(float dt)
    {
        static const float ratio[3] = {0.86f, 0.93f, 1.0f};
        (void)dt;
        for (int i = 0; i < 3; ++i)
        {
            wp::Rotor& r = rot_[i];
            r.logRamp = true;
            if (plunging_)
            {
                const float hz = wp::spinHz(get(kPlungeTo)) * ratio[i];
                r.target = plungeDir_[i] * plungeFrom_[i] * std::pow(hz / plungeFrom_[i], plunge_);
                if (r.speed == 0.0f) r.speed = 0.05f * plungeDir_[i];
                r.accel = r.decel = 0.03f; r.lock = false;
            }
            else r.decel = std::fmin(r.decel, 1.6f);           // even the heavy drum is back within a couple of seconds
        }
    }

    // -------- the whirlpool on the panel turns with the horn --------
    // Up to about 3 turns a second it is the horn's own angle and speed. Faster than that the eye (and the screen) could
    // only see it flicker, so the picture levels off at about 4.
    void showTurn(float dt)
    {
        const float v = rot_[2].used, a = std::fabs(v);
        const float seen = a <= 3.0f ? a : 3.0f + (1.0f - std::exp(-(a - 3.0f) * 0.5f));
        turnAngle_ = wp::frac(turnAngle_ + (v < 0.0f ? -1.0 : 1.0) * (double)seen * dt);
        turnWait_ -= dt;
        if (turnWait_ > 0.0f) return;
        const int step = (int)(turnAngle_ * kTurnFrames) % kTurnFrames;
        if (step == shownTurn_) return;
        shownTurn_ = step; turnWait_ = 0.03f;
        set(kTurn, (float)step / (float)(kTurnFrames - 1));
        notifyHostParameterChanged(kTurn);
    }

    void updateOrbit(double bpm, double barBeats, double ppq, bool playing, float dt)
    {
        const bool sync = getBool(kSync);
        if (sync)
        {
            const double b = wp::divBeats(wp::kOrbitDivs[mpc::clamp(getInt(kOrbitDiv), 0, wp::kNumOrbitDivs - 1)], barBeats);
            orbit_.target = (float)(bpm / 60.0 / b);
            orbit_.lock = playing; orbit_.lockPhase = wp::frac(ppq / b); orbit_.lockTau = 1.0f;
        }
        else { orbit_.target = get(kOrbitRate); orbit_.lock = false; }
        orbit_.accel = orbit_.decel = 0.5f;
        orbit_.update(dt, false, 0.0);
    }

    void updateSplits(float dt)
    {
        const float fx = sm_.xover;
        const bool spiral = activeMode_ == kModeSpiral;
        const float lo = spiral ? fx / 2.5f : fx;
        const float hi = fx * 2.5f;
        if (!xfInit_) { xfLo_ = lo; xfHi_ = hi; xfInit_ = true; }
        const float c = 1.0f - std::exp(-dt / 0.03f);
        xfLo_ += c * (lo - xfLo_); xfHi_ += c * (hi - xfHi_);
        splitA_[0].set(xfLo_, sr_); splitB_[0].set(xfHi_, sr_);
        if (stereo_) { splitA_[1].copyFrom(splitA_[0]); splitB_[1].copyFrom(splitB_[0]); }
    }

    // -------- what one mic hears of one rotor, at the rotor's new angle --------
    struct TapVals { float d, g, k, dr, gr; };
    TapVals tapValues(int r, int m) const
    {
        const wp::Rotor& R = rot_[r];
        const double micOff = (m == 0 ? -0.5 : 0.5) * (double)sm_.mic / 360.0;
        const double a = R.angle - micOff;
        const float c = wp::cosRev(a);
        const float beam = 0.5f * (1.0f + c);
        // per-rotor character: radius (m), AM depth, beam sharpness, filter range
        static const float radius[3] = {0.09f, 0.12f, 0.16f};
        static const float amScale[3] = {0.5f, 0.65f, 0.8f};
        static const float fcLo[3] = {500.0f, 1200.0f, 2600.0f};
        static const float fcOct[3] = {2.0f, 2.0f, 2.6f};
        const float spd = std::fabs(R.used);
        const float vortexScale = spd > 20.0f ? std::sqrt(20.0f / spd) : 1.0f;   // keep the FM sane at 80 Hz
        const float swing = (float)(radius[r] / wp::kC) * sr_ * sm_.doppler * vortexScale;
        const float base = 0.0005f * sr_ + 3.0f;
        const float smAm = plungeEase_ > 0.0f ? sm_.am + plungeEase_ * std::fmax(0.0f, 1.0f - sm_.am) : sm_.am;
        const float am = std::fmin(1.0f, amScale[r] * smAm * (1.0f - 0.5f * sm_.dist));
        const float shape = r == 0 ? 0.25f + 0.75f * beam : 0.15f + 0.85f * beam * beam;
        TapVals v;
        v.d = base + swing * (1.0f - c);
        v.g = 1.0f - am * (1.0f - shape);
        // the low-pass follows the beam (two octaves on the horn); depth scales with AM Depth
        const float bt = 1.0f - std::fmin(1.0f, smAm) * (1.0f - beam);
        const float fc = fcLo[r] * std::exp2(fcOct[r] * bt);
        v.k = 1.0f - std::exp(-wp::kTwoPi * std::fmin(fc, 0.45f * sr_) / sr_);
        if (r == 2)
        {
            v.dr = base + 0.0011f * sr_ + swing * (1.0f + c);
            v.gr = 0.34f * (1.0f - beam) * std::fmin(1.0f, smAm * 1.3f);
        }
        else { v.dr = base; v.gr = 0.0f; }
        return v;
    }
    void aimTap(int r, int m, float invN)
    {
        const TapVals v = tapValues(r, m);
        wp::Tap& t = tap_[r][m];
        t.d.to(v.d, invN); t.g.to(v.g, invN); t.k.to(v.k, invN); t.dr.to(v.dr, invN); t.gr.to(v.gr, invN);
    }
    void snapTap(int r, int m)
    {
        const TapVals v = tapValues(r, m);
        wp::Tap& t = tap_[r][m];
        t.d.snap(v.d); t.g.snap(v.g); t.k.snap(v.k); t.dr.snap(v.dr); t.gr.snap(v.gr);
    }

    void aimOrbit(float invN)
    {
        orbitR_.to(sm_.orbit < 1.0e-4f ? 0.0f : sm_.orbit, invN);
        const double psi = orbit_.angle;
        const float p = wp::sinRev(psi);      // -1 left .. +1 right
        const float f = wp::cosRev(psi);      // +1 front .. -1 behind
        const float rear = 1.0f - 0.2f * 0.5f * (1.0f - f);
        orbGL_.to(std::sqrt(0.5f * (1.0f - p)) * rear * 1.41421356f, invN);
        orbGR_.to(std::sqrt(0.5f * (1.0f + p)) * rear * 1.41421356f, invN);
        // the circle sits a little off-centre: nearer in front, farther behind (a slight Doppler bend)
        const float nearer = 0.0012f * sr_ * 0.5f * (1.0f - f);
        const float itd = 0.00045f * sr_;
        orbDL_.to(2.0f + nearer + (p > 0.0f ? p * itd : 0.0f), invN);
        orbDR_.to(2.0f + nearer + (p < 0.0f ? -p * itd : 0.0f), invN);
        const float fcF = 4000.0f * std::exp2(2.2f * 0.5f * (1.0f + f));
        const float fcL = fcF * (p > 0.0f ? 1.0f - 0.35f * p : 1.0f);
        const float fcR = fcF * (p < 0.0f ? 1.0f + 0.35f * p : 1.0f);
        orbKL_.to(1.0f - std::exp(-wp::kTwoPi * std::fmin(fcL, 0.45f * sr_) / sr_), invN);
        orbKR_.to(1.0f - std::exp(-wp::kTwoPi * std::fmin(fcR, 0.45f * sr_) / sr_), invN);
    }

    void aimSubmerge(float dt, float invN)
    {
        const float sub = sm_.sub < 1.0e-4f ? 0.0f : sm_.sub;
        subR_.to(sub, invN);
        subMake_.to(mpc::dsp::dbToGain(5.0f * sub), invN);   // loudness makeup for what the low-pass takes
        const float wc = 1.0f - std::exp(-dt / 0.35f);
        const float w0 = wobC_.tick(dt, rng_, wc), w1 = wobL_.tick(dt, rng_, wc), w2 = wobR_.tick(dt, rng_, wc);
        const float swing = 0.0042f * sr_ * sub;
        const float base = 0.0075f * sr_;
        wobDL_.to(base + swing * (0.6f * w0 + 0.4f * w1), invN);
        wobDR_.to(base + swing * (0.6f * w0 + 0.4f * w2), invN);
        // low-pass from 18 kHz down to ~380 Hz, a little resonant, breathing with the wobble
        const float fc = 18000.0f * std::pow(380.0f / 18000.0f, std::pow(sub, 0.7f)) * (1.0f + 0.18f * sub * w0);
        const float damp = 1.41421356f - 0.75f * sub;
        subSvf_[0].set(fc, sr_, damp); subSvf_[1].set(fc, sr_, damp);
        // soft transients: hold the fast envelope down to the slow one
        const float ratio = envSlow_ / (envFast_ + 1.0e-9f);
        softR_.to(std::pow(mpc::clamp(ratio, 0.05f, 1.0f), 1.1f * sub), invN);
        // bubbles: random AM dips and little rising chirps, only while something is playing
        const float bub = get(kBubbles) * 0.01f * sub;
        const float wa = wobAm_.tick(dt, rng_, 1.0f - std::exp(-dt / 0.05f));
        bubAmR_.to(1.0f - 0.28f * bub * (0.5f + 0.5f * wa), invN);
        const float lvl = mpc::clamp(envIn_ * 4.0f, 0.0f, 1.0f);
        if (bub > 0.0f && rng_.uni() < bub * lvl * 9.0f * dt)
        {
            for (auto& b : bub_)
            {
                if (b.active) continue;
                const float f0 = (350.0f + 1100.0f * rng_.uni()) * (1.0f - 0.35f * sub);
                const float life = 0.02f + 0.045f * rng_.uni();
                b.active = true; b.phase = 0.0;
                b.inc = f0 / sr_;
                b.rise = std::pow(1.8f, 1.0f / (life * sr_));
                b.amp = 0.35f * envIn_ * bub * (0.5f + 0.5f * rng_.uni());
                b.decay = std::exp(-4.0f / (life * sr_));
                break;
            }
        }
    }

    void addPrograms()
    {
        auto P = [this](const char* name, std::initializer_list<std::pair<int, float>> v)
        {
            std::vector<float> vals((size_t)kNumParams);
            for (int i = 0; i < kNumParams; ++i) vals[(size_t)i] = param(i).def;
            for (auto& kv : v) vals[(size_t)kv.first] = kv.second;
            addProgram(name, vals);
        };
        // Organs and keys
        P("Classic Chorale", {});
        P("Classic Tremolo", {{kSpeed, 1}});
        P("Gospel Swell", {{kSurge, 85}, {kResponse, 450}, {kDrive, 18}, {kHornAccel, 0.7f}, {kDrumAccel, 3.5f}});
        P("Wooden Box", {{kCabinet, 1}, {kDrive, 22}, {kDriveType, 1}});
        P("Tube Growl", {{kCabinet, 1}, {kDrive, 65}, {kDriveType, 1}, {kSpeed, 1}, {kDistance, 12}, {kOutput, -4.5f}});
        P("Growl Cabinet", {{kDrive, 62}, {kSpeed, 1}, {kBalance, 15}, {kDistance, 10}, {kMicAngle, 100}, {kOutput, -4}});
        P("Electric Keys", {{kStereoIn, 1}, {kMix, 65}, {kAmDepth, 70}, {kMicAngle, 150}, {kSurge, 40}, {kResponse, 600}, {kOutput, 1}});
        // Guitars
        P("Little Combo", {{kCabinet, 2}, {kDrive, 35}, {kDriveType, 1}, {kDistance, 15}, {kOutput, -4}});
        P("Broken Speaker", {{kCabinet, 3}, {kDrive, 28}, {kDriveType, 1}, {kHornSlow, 1.1f}, {kDistance, 10}, {kOutput, -4}});
        P("Brake Stop", {{kBrake, 1}, {kPark, 150}, {kDistance, 15}, {kOutput, 2}});
        // Pads, loops and mixes
        P("Synced Spin", {{kSync, 1}, {kSlowDiv, 2}, {kFastDiv, 7}, {kQuantise, 2}, {kDistance, 20}});
        P("Spiral Pad", {{kMode, kModeSpiral}, {kSpiral, 5}, {kSync, 1}, {kSlowDiv, 1}, {kMicAngle, 170}, {kDistance, 45},
                         {kAmDepth, 80}, {kOrbit, 25}, {kOrbitDiv, 1}, {kOutput, 2}});
        P("Wide Pad", {{kStereoIn, 1}, {kMicAngle, 160}, {kDistance, 35}, {kHornSlow, 0.45f}, {kDrumSlow, 0.38f}, {kOutput, 1}});
        P("Whole Mix", {{kStereoIn, 1}, {kMix, 45}, {kAmDepth, 60}, {kDoppler, 50}, {kDistance, 20}});
        P("Worn Loop", {{kCabinet, 3}, {kStereoIn, 1}, {kSync, 1}, {kSlowDiv, 1}, {kMix, 80}, {kAmDepth, 70}});
        P("Orbiting Loop", {{kSync, 1}, {kOrbit, 85}, {kOrbitDiv, 3}, {kSlowDiv, 1}, {kAmDepth, 45}, {kDoppler, 50}, {kMix, 85}, {kOutput, 2.5f}});
        P("Wandering Rotor", {{kAuto, 1}, {kSync, 1}, {kQuantise, 1}, {kDrive, 10}});
        // Made for the Plunge and Brake buttons
        P("Down The Drain", {{kStereoIn, 1}, {kPlungeTime, 4}, {kPlungeTo, 92}, {kDistance, 20}});
        P("Tape Stop", {{kStereoIn, 1}, {kBrakeType, 1}, {kTapeTime, 0.8f}, {kMix, 55}, {kAmDepth, 70}, {kOutput, 1.5f}});
        P("Power Cut", {{kCabinet, 1}, {kDrive, 30}, {kDriveType, 1}, {kSpeed, 1}, {kBrakeType, 1}, {kTapeTime, 2.0f}, {kPlungeTime, 3}, {kOutput, -2.5f}});
        // Strange water
        P("Vortex Shimmer", {{kMode, kModeVortex}, {kSpin, 88}, {kMix, 70}, {kHornAccel, 0.5f}, {kHornDecel, 0.8f},
                             {kDrumAccel, 1.0f}, {kDrumDecel, 1.5f}, {kDoppler, 140}, {kMicAngle, 150}, {kOutput, 2}});
        P("Seasick", {{kMode, kModeVortex}, {kSpin, 12}, {kDoppler, 200}, {kAmDepth, 60}, {kSubmerge, 25}, {kBubbles, 0}, {kOutput, 1.5f}});
        P("Submerged Organ", {{kSubmerge, 70}, {kBubbles, 45}, {kDistance, 40}, {kSpeed, 0}, {kOutput, 4}});
        P("Shipwreck", {{kCabinet, 3}, {kStereoIn, 1}, {kSubmerge, 45}, {kBubbles, 60}, {kMode, kModeSpiral}, {kSpiral, 7}, {kOutput, 2}});
    }

    // ---- constants derived from the sample rate (set in prepare via setters below) ----
    float sr_ = 44100.0f;
    static constexpr float kDrumSyncRatio = 0.875f;     // synced drum: 7 turns per 8 horn turns
    float kDrvHpC = 0.0142f;   // ~100 Hz at 44.1 k (recomputed in prepare)
    float kDrvLpC = 0.55f;     // ~6.5 kHz
    float kReflLpC = 0.43f;    // ~4 kHz
    float kRoomLpC = 0.5f;     // ~5 kHz
    float kBubLpC = 0.3f;      // ~2.5 kHz
    float kTanhBias = 0.0f;

public:
    void setDerivedConstants()
    {
        auto c = [this](float hz) { return 1.0f - std::exp(-wp::kTwoPi * hz / sr_); };
        kDrvHpC = c(100.0f); kDrvLpC = c(6500.0f); kReflLpC = c(4000.0f); kRoomLpC = c(5000.0f); kBubLpC = c(2500.0f);
        kTanhBias = mpc::dsp::fastTanh(0.18f);
        tubeC_ = {c(90.0f), c(6500.0f), c(12.0f), 1.0f - std::exp(-1.0f / (0.004f * sr_)), 1.0f - std::exp(-1.0f / (0.12f * sr_))};
        coneC_ = c(220.0f); flapC_ = c(60.0f);
    }

private:
    wp::Rotor rot_[3];    // 0 = drum / low, 1 = mid (Spiral), 2 = horn / high
    wp::Rotor orbit_;
    wp::Line rotorLine_[3][2], roomLine_, orbitLine_, wobLine_[2];
    wp::Tap tap_[3][2];
    wp::Split splitA_[2], splitB_[2];             // [1] and the second lines are only used with a Stereo input
    wp::HalfbandTaps hb_;
    wp::TubeStage tube_[2]; wp::TubeStage::Coefs tubeC_{};
    wp::Cabinet cabinet_[2]; float coneC_ = 0, flapC_ = 0;
    wp::TapeStop tape_;
    wp::Rng cabRng_;                              // its own, so the wobble and the bubbles of old songs stay as they were
    int cab_ = 0, driveType_ = 0; bool stereo_ = false;
    float plunge_ = 0, plungeEase_ = 0, settling_ = 0, plungeFrom_[3] = {1, 1, 1}, plungeDir_[3] = {1, 1, 1}; bool plunging_ = false;
    double turnAngle_ = 0; float turnWait_ = 0; int shownTurn_ = -1;
    float xfLo_ = 0, xfHi_ = 0; bool xfInit_ = false;
    wp::Svf subSvf_[2];
    float roomTap_[2][4] = {};
    float roomLp_[2] = {}, orbLp_[2] = {};
    float drvHp_[2] = {}, drvLp_[2] = {};
    float envIn_ = 0, envFast_ = 0, envSlow_ = 0, bubLp_ = 0;
    Bubble bub_[4];
    wp::Rng rng_;
    wp::Wander wobC_, wobL_, wobR_, wobAm_;
    Smooth sm_;
    wp::Ramp outGain_, mixR_, drvWetR_, orbitR_, subR_, softR_, bubAmR_;
    wp::Ramp orbGL_, orbGR_, orbDL_, orbDR_, orbKL_, orbKR_, wobDL_, wobDR_, subMake_;

    bool fastState_ = false, pendingFast_ = false, autoFast_ = false, lastPlaying_ = false;
    double pendingAt_ = 0.0, switchPpq_ = -1.0, freeBeat_ = 0.0;
    long long lastBar_ = -1;
    int activeMode_ = 0;
    float modeFade_ = 1.0f;
};

MPC_PLUGIN_ENTRY(Whirlpool)
