// scratch_core.h - Fiddler's scratch engine, written to be shared with Cutbox's Daisy firmware.
//
// SPDX-License-Identifier: MIT
//
// Nothing in here knows about the MPC, VST or the SDK: plain C++17, <cmath>, <vector> and <cstdint>. The plugin
// (Fiddler.cpp) owns one of each piece below and feeds them; Cutbox's AudioCallback can do the same with a fader
// and a platter in place of the XY pad. The structure follows cutbox/DESIGN.md, "The scratch engine":
//
//   hand position ──► ScratchServo ──► read RATE ──► CaptureBuffer::readLoop() (4-point Hermite) ──► CutGate ──► out
//                     (position error → rate,           any fraction, any direction,
//                      one-pole on rate, per tick)      seamless loop join
//
// * Position does not drive playback; a servo does. The hand sets a TARGET position, the error becomes a rate
//   (P gain), and the rate is one-pole smoothed. That is the SC1000 recipe Cutbox copies. Smoothing lives in exactly
//   one place (the one-pole on rate) plus one thing the SC1000 does not need: here the hand arrives in steps at UI
//   rate (30-60 Hz from a touch screen, slower from a knob), so each step is spread over the time since the last one
//   (a linear target ramp) before the servo sees it, and the servo's stiffness follows how often the steps come
//   (gain = stiffness / step interval). With a 16-bit fader read every block (Cutbox) each ramp lasts one block and
//   does nothing measurable, and the gain sits at gainMax.
// * The servo runs once per control TICK, not per host block: the owner cuts each host block into ticks of at most
//   kTickFrames samples, so the feel does not change with the host's block size. Cutbox's 4..32-sample Daisy block
//   IS a tick, which is the point.
// * The rate is linearly interpolated across a tick, so the pitch never steps at a tick boundary.
// * The two axes are different controls: the CUT is a gate (CutGate), never a second use of the servo.
//
// The hand is a PLATTER, not a needle: the first movement after a release grabs the record where it is (the position
// under the hand is re-zeroed to the playhead, like the SC1000's angleOffset), and only the movement from there
// counts. A jump bigger than jumpThreshold in one step is a finger put down somewhere else: it re-grabs without
// moving the record (the inverse of the SC1000's SKIP_THRESHOLD, which hard-seeks: a seek clicks, a re-grab does not).
//
// Release: a touch screen does not report a lifted finger, so "released" means the hand has not moved for letGo
// seconds (Cutbox's platter has a touch sensor and sets touched directly: call setTouched()). Released, a constant-
// torque motor brings the rate back to 1 (normal play) in `motor` seconds from a standstill.

#ifndef GROUNDSWELL_SCRATCH_CORE_H
#define GROUNDSWELL_SCRATCH_CORE_H

#include <cmath>
#include <cstdint>
#include <vector>

namespace scratch {

constexpr int kTickFrames = 32;   // servo tick: 0.73 ms at 44.1 kHz (a Daisy block is 4..32)

template <typename T> inline T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

// 4-point, 3rd-order Hermite, the same polynomial as daisysp::DelayLine::ReadHermite. f in [0,1) between x0 and x1.
inline float hermite(float xm1, float x0, float x1, float x2, float f)
{
    const float c = (x1 - xm1) * 0.5f;
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f;
    const float bNeg = w + a;
    return (((a * f) - bNeg) * f + c) * f + x0;
}

// ---------------------------------------------------------------------------------------------------------------
// CaptureBuffer: a stereo ring that records continuously until frozen, then plays a loop of the last `length`
// samples before the freeze. The loop join is crossfaded with the audio just before the loop's start (which the
// ring still holds), so a loop played through its end, in either direction, has no seam click.
// ---------------------------------------------------------------------------------------------------------------
class CaptureBuffer
{
public:
    static constexpr int kSeam = 256;   // loop-join crossfade, samples (5.8 ms at 44.1 kHz)
    static constexpr int kGuard = 4096; // ring kept beyond the longest loop: seam, Hermite taps, writes while fading

    // Not realtime: call from prepare(). seconds = the longest loop that will be asked for.
    void allocate(double sampleRate, double seconds)
    {
        cap_ = (int)std::ceil(sampleRate * seconds) + kSeam + kGuard;
        l_.assign((size_t)cap_, 0.0f);
        r_.assign((size_t)cap_, 0.0f);
        write_ = 0;
        frozen_ = false;
    }
    void clear()
    {
        for (float& v : l_) v = 0.0f;
        for (float& v : r_) v = 0.0f;
        write_ = 0;
        frozen_ = false;
    }
    int capacity() const { return cap_; }
    int longestLoop() const { return cap_ - kSeam - kGuard; }

    void write(float l, float r)
    {
        if (frozen_ || cap_ == 0) return;
        l_[(size_t)write_] = l;
        r_[(size_t)write_] = r;
        if (++write_ >= cap_) write_ = 0;
    }
    void freeze(int length) { frozen_ = true; freezeEnd_ = write_; setLength(length); }
    void unfreeze() { frozen_ = false; }   // recording resumes over the oldest audio; the loop stays readable for a while
    bool frozen() const { return frozen_; }
    void setLength(int length) { len_ = clampv(length, kSeam * 2, longestLoop()); }
    int length() const { return len_; }

    // Read the loop at a loop-relative position (any real number: it is wrapped into [0, length)).
    void readLoop(double pos, float& outL, float& outR) const
    {
        const double L = (double)len_;
        double p = std::fmod(pos, L);
        if (p < 0.0) p += L;
        const int base = freezeEnd_ - len_;          // ring index of loop position 0 (may be negative: wrapped below)
        read(base, p, outL, outR);
        const double seamStart = L - (double)kSeam;
        if (p > seamStart)                            // last kSeam samples: fade into the audio before position 0
        {
            float w = (float)((p - seamStart) / (double)kSeam);
            w = w * w * (3.0f - 2.0f * w);            // smoothstep: no kink in the signal where the fade starts or ends
            float bl, br;
            read(base, p - L, bl, br);
            outL += (bl - outL) * w;
            outR += (br - outR) * w;
        }
    }

private:
    int wrap(int i) const { i %= cap_; return i < 0 ? i + cap_ : i; }
    void read(int base, double p, float& outL, float& outR) const
    {
        const double fl = std::floor(p);
        const float f = (float)(p - fl);
        const int i0 = wrap(base + (int)fl);
        const int im1 = i0 == 0 ? cap_ - 1 : i0 - 1;
        const int i1 = i0 + 1 >= cap_ ? 0 : i0 + 1;
        const int i2 = i1 + 1 >= cap_ ? 0 : i1 + 1;
        outL = hermite(l_[(size_t)im1], l_[(size_t)i0], l_[(size_t)i1], l_[(size_t)i2], f);
        outR = hermite(r_[(size_t)im1], r_[(size_t)i0], r_[(size_t)i1], r_[(size_t)i2], f);
    }

    std::vector<float> l_, r_;
    int cap_ = 0, write_ = 0, freezeEnd_ = 0, len_ = kSeam * 2;
    bool frozen_ = false;
};

// ---------------------------------------------------------------------------------------------------------------
// ScratchServo: hand position in, playhead rate out. Positions are loop-relative samples, unwrapped (the owner wraps
// them with wrap() so they stay small).
// ---------------------------------------------------------------------------------------------------------------
class ScratchServo
{
public:
    struct Settings
    {
        double sampleRate = 44100.0;
        double span = 22050.0;        // samples of audio across the hand's whole travel (x 0..1)
        // P gain, 1/s (rate = gain * error, error in seconds of audio). It follows the hand's step rate: as stiff as
        // the steps allow, gain = stiffness / step interval, kept within [gainMin, gainMax]. 60 Hz pad steps give
        // ~78/s (28 ms lag), a 20 Hz knob ~26/s (smooth, ~55 ms lag); a fader read every block (Cutbox) gets gainMax.
        // The one-pole on rate is set for critical damping: rateTau = 1 / (4 * gain).
        double stiffness = 1.3;
        double gainMin = 25.0, gainMax = 100.0;
        double rampMax = 0.080;       // longest step spread, s (a 12.5 Hz knob); longer gaps are pauses
        double rampDefault = 0.016;   // spread for the first step after a pause, s
        double letGo = 0.12;          // stillness that counts as a release, s (HUGE_VAL = never)
        double motor = 0.30;          // released: 0 -> 1 rate in this many seconds (constant torque)
        double jumpThreshold = 0.2;   // one step bigger than this (of the travel) is a re-grab, not a movement
        double maxRate = 24.0;        // |rate| limit, x normal speed
    };

    Settings s;

    // Start free-running at `rate` from position `pos`, with the hand at x and not touching.
    void reset(double pos, double rate, float x)
    {
        pos_ = pos; rate_ = rate; cmd_ = rate;
        target_ = from_ = to_ = pos;
        rampT_ = rampDur_ = 0.0;
        touched_ = false;
        lastX_ = x;
        time_ = 0.0; lastMove_ = -1.0e9;
    }

    // Track the hand without acting on it (while nothing is held), so the next real movement is measured from here.
    void trackHand(float x) { lastX_ = x; }

    // A new hand position, once per host block (before tick()). Nothing happens unless it changed.
    void hand(float x)
    {
        const double dx = (double)x - (double)lastX_;
        if (std::fabs(dx) < 1.0e-7) return;
        lastX_ = x;

        const bool regrab = std::fabs(dx) > s.jumpThreshold;
        if (!touched_ || regrab)
        {
            // Grab the record where it is. A small first step is a real movement; a jump only puts the hand down.
            from_ = to_ = target_ = pos_;
            touched_ = true;
            rampT_ = rampDur_ = 0.0;
            if (regrab) { lastMove_ = time_; lastStep_ = time_; return; }
            beginRamp(pos_ + dx * s.span, s.rampDefault);
        }
        else
        {
            const double since = time_ - lastStep_;
            const double dur = since > s.rampMax ? s.rampDefault : since;
            if (since <= s.rampMax) interval_ += (since - interval_) * 0.3;   // how often the hand reports, smoothed
            beginRamp(to_ + dx * s.span, dur);
        }
        lastMove_ = time_;
        lastStep_ = time_;
    }

    // Set touch directly (a platter with a touch sensor). Releasing hands the record to the motor.
    void setTouched(bool on)
    {
        if (on == touched_) return;
        touched_ = on;
        if (on) { from_ = to_ = target_ = pos_; rampT_ = rampDur_ = 0.0; lastMove_ = time_; }
        else cmd_ = rate_;
    }

    // One control tick of n samples. Returns the rate to use at the tick's start (r0) and its per-sample increment
    // (dr), so sample i (1-based) plays at rate r0 + dr * i; the servo's own position advances by the same amount.
    void tick(int n, double& r0, double& dr)
    {
        const double dt = (double)n / s.sampleRate;
        time_ += dt;

        if (rampDur_ > 0.0 && rampT_ < rampDur_)
        {
            rampT_ = rampT_ + dt < rampDur_ ? rampT_ + dt : rampDur_;
            target_ = from_ + (to_ - from_) * (rampT_ / rampDur_);
        }
        else target_ = to_;

        if (touched_ && time_ - lastMove_ > s.letGo)
        {
            touched_ = false;   // the hand let go: the motor takes the record from the rate it has now
            cmd_ = rate_;
        }

        if (touched_)
            cmd_ = gain() * (target_ - pos_) / s.sampleRate;   // error (samples) * gain (1/s) / sr = samples per sample
        else
        {
            const double step = s.motor > 1.0e-4 ? dt / s.motor : 1.0e9;
            cmd_ += clampv(1.0 - cmd_, -step, step);
        }
        cmd_ = clampv(cmd_, -s.maxRate, s.maxRate);

        const double a = 1.0 - std::exp(-dt / rateTau());
        const double next = rate_ + (cmd_ - rate_) * a;
        r0 = rate_;
        dr = (next - rate_) / (double)n;
        pos_ += (double)n * rate_ + dr * (double)n * (double)(n + 1) * 0.5;
        rate_ = next;
    }

    // Keep the positions near [0, L): shift everything by whole loops when the playhead leaves.
    void wrap(double L)
    {
        if (L <= 0.0) return;
        double k = std::floor(pos_ / L);
        if (k == 0.0) return;
        const double d = k * L;
        pos_ -= d; target_ -= d; from_ -= d; to_ -= d;
    }

    double gain() const { return clampv(s.stiffness / (interval_ > 1.0e-4 ? interval_ : 1.0e-4), s.gainMin, s.gainMax); }
    double rateTau() const { return 0.25 / gain(); }
    double position() const { return pos_; }
    double rate() const { return rate_; }
    double target() const { return target_; }
    bool touched() const { return touched_; }

private:
    void beginRamp(double to, double dur)
    {
        from_ = target_;
        to_ = to;
        rampT_ = 0.0;
        rampDur_ = dur > 1.0e-4 ? dur : 0.0;
        if (rampDur_ == 0.0) target_ = to_;
    }

    double pos_ = 0.0, rate_ = 1.0, cmd_ = 1.0;
    double target_ = 0.0, from_ = 0.0, to_ = 0.0, rampT_ = 0.0, rampDur_ = 0.0;
    double time_ = 0.0, lastMove_ = -1.0e9, lastStep_ = -1.0e9, interval_ = 0.016;
    float lastX_ = 0.5f;
    bool touched_ = false;
};

// ---------------------------------------------------------------------------------------------------------------
// CutGate: the crossfader. A gate with an adjustable curve, not a volume control: `curve` 0 is a long fade across the
// bottom of the travel, 1 is a switch with a 2 % cut-in (Cutbox: daisysp::CrossFade's curves plus a ramp). The gain
// is slew-limited (full swing in kRamp seconds) then one-pole smoothed, so even the switch never clicks.
// Cutbox's fader is noisy and wants hysteresis on top (faderopenpoint / faderclosepoint); a touch pad does not.
// ---------------------------------------------------------------------------------------------------------------
class CutGate
{
public:
    static constexpr double kRamp = 0.002;   // s for a full close/open; the SC1000's FADERDECAY is 20 ms (retune by ear)
    static constexpr float kEdge = 0.30f;    // the cut sits around 30 % of the travel; below it is silence

    void prepare(double sampleRate) { sr_ = sampleRate; }
    void reset(float gain) { slewed_ = smooth_ = gain; }

    // Gate gain for a fader position y (0 = closed end, 1 = open end) and curve (0 fade .. 1 switch).
    static float shape(float y, float curve)
    {
        curve = clampv(curve, 0.0f, 1.0f);
        const float width = 0.60f + (0.02f - 0.60f) * curve;   // travel over which the gate opens
        const float lo = kEdge - width * 0.5f > 0.0f ? kEdge - width * 0.5f : 0.0f;   // fade: 0..60 %, switch: 29..31 %
        const float t = clampv((y - lo) / width, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);                       // smoothstep: no corner at either end
    }

    // Per block: the target and the smoothing for this curve.
    void set(float y, float curve)
    {
        target_ = shape(y, curve);
        const double tau = 0.006 + (0.0006 - 0.006) * (double)clampv(curve, 0.0f, 1.0f);
        coef_ = (float)(1.0 - std::exp(-1.0 / (tau * sr_)));
        step_ = (float)(1.0 / (kRamp * sr_));
    }
    float next()
    {
        slewed_ += clampv(target_ - slewed_, -step_, step_);
        smooth_ += (slewed_ - smooth_) * coef_;
        return smooth_;
    }
    float value() const { return smooth_; }

private:
    double sr_ = 44100.0;
    float target_ = 1.0f, slewed_ = 1.0f, smooth_ = 1.0f, coef_ = 0.1f, step_ = 0.01f;
};

} // namespace scratch

#endif
