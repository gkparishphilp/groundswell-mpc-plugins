// Fiddler - an XY-pad scratch effect for the MPC, by Groundswell.
//
// The prototype of Cutbox's scratch engine (scratch_core.h is the part meant to be shared with its Daisy firmware).
//
// Signal flow
// -----------
//
//   track in ──┬─────────────────────────────────────── dry ──────────────────────┐
//              │                                                                  │
//              └─► CaptureBuffer (records the last 1/2, 1 or 2 bars, tempo-synced)│
//                      │ moving X, or Hold, freezes it                            │
//                      ▼                                                          │
//   Platter (X) ─► ScratchServo ─► rate ─► readLoop (Hermite) ─┐                  │
//                  (motor spins it back to 1x on release)      │ Hold off: the    │
//                                                              │ live input       ▼
//                                           wet ◄──────────────┴──► Tone ─► CutGate (Fader, Y) ─► Mix ─► Output
//
// * Hold off ("thru"): the wet path is the live track, so the Fader still cuts it: transformer cuts on anything.
//   Moving the Platter (auto-grab) freezes the last loop under the hand; once the hand is off and the motor has the
//   record back at 1x, it crossfades back to the live track (now: back on the song's beat, with a jump).
// * Hold on: the wet path is the frozen loop. It starts playing at 1x from the start of the captured bar, which is
//   exactly one bar (or 1/2, 2) behind "now", so it stays on the grid until you scratch it.
// * Platter (X) is a record under your hand: moving it grabs the record where it is and drags it. Stop moving for
//   Let Go and the hand is off: the motor spins it back to normal speed in Motor ms. Let Go at its maximum (Never)
//   leaves the record stopped under the hand until you move it again.
// * Fader (Y) is the crossfader: open at the top, cut below about 30 %; Curve goes from a long fade to a switch.
//
// The pad's positions arrive at UI rate (steps, 30-60 times a second). The servo turns them into a smooth rate:
// see scratch_core.h. CPU: two Hermite reads per sample (four in the last 6 ms of the loop), a gate and a one-pole.

#include "mpc_plugin.h"
#include "scratch_core.h"

#include <cmath>

namespace {

// Parameter order is permanent (saved projects, Q-Links, the MPC Sample knob mapping): append, never reorder.
enum ParamIndex
{
    kOutput = 0,   // dB, output level (parameter 0: nudged by the MPC on every load, harmless)
    kMix,          // %, dry/wet; 100 = only the scratch (and the cut) is heard
    kPlatter,      // %, X: the record under your hand
    kFader,        // %, Y: the crossfader (0 = closed end, 100 = open)
    kHold,         // freeze the captured bar and scratch it
    kLength,       // how much is captured: 1/2 Bar, 1 Bar, 2 Bars (tempo-synced)
    kMotor,        // ms, released record: standstill to normal speed
    kLetGo,        // ms, stillness that counts as letting go (max = Never)
    kCurve,        // %, crossfader curve: 0 = long fade, 100 = switch (tiny cut-in)
    kTone,         // Hz, lowpass on the scratch (max = open)
    kNumParams
};

constexpr float kLetGoNever = 2000.0f;    // the top of Let Go's range means "never let go"
constexpr float kToneOpen = 20000.0f;     // the top of Tone's range bypasses the filter
constexpr double kMaxLoopSeconds = 12.0;  // 2 bars of 4/4 at 40 BPM
constexpr double kHoldFade = 0.010;       // s, live <-> loop crossfade when Hold changes or an auto-grab starts/ends
constexpr float kGrabDeadband = 0.03f;    // Hold off: Platter travel that counts as grabbing the record
constexpr double kGrabRest = 0.10;        // s, Hold off: a Platter still this long is resting (drift resets)
constexpr float kPi = 3.14159265358979f;

} // namespace

class Fiddler : public mpc::Plugin
{
public:
    Fiddler() : mpc::Plugin(makeInfo())
    {
        addParam(mpc::floatParam("output", "Output", -24.0f, 6.0f, 0.0f, "dB", 1));
        addParam(mpc::floatParam("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(mpc::floatParam("x", "Platter", 0.0f, 100.0f, 50.0f, "%", 1));
        addParam(mpc::floatParam("y", "Fader", 0.0f, 100.0f, 100.0f, "%", 1));
        addParam(mpc::boolParam("hold", "Hold", false));
        addParam(mpc::choiceParam("length", "Length", {"1/2 Bar", "1 Bar", "2 Bars"}, 1));
        addParam(mpc::logParam("motor", "Motor", 20.0f, 3000.0f, 300.0f, "ms", 0));
        addParam(mpc::logParam("letgo", "Let Go", 30.0f, kLetGoNever, 120.0f, "", 0));   // "ms" or "Never": formatValue
        addParam(mpc::floatParam("curve", "Curve", 0.0f, 100.0f, 85.0f, "%", 0));
        addParam(mpc::logParam("tone", "Tone", 400.0f, kToneOpen, kToneOpen, "", 0));      // "Hz" or "Open": formatValue

        //              Output Mix Platter Fader Hold Length Motor LetGo Curve Tone
        addProgram("Baby Scratch", {0, 100, 50, 100, 0, 1, 300, 120, 85, kToneOpen});
        addProgram("Chirps",       {0, 100, 50, 100, 0, 1, 200, 90, 100, 12000});
        addProgram("Transformer",  {0, 100, 50, 100, 0, 0, 250, 150, 100, kToneOpen});
        addProgram("Slow Motor",   {0, 100, 50, 100, 0, 1, 1500, 120, 85, kToneOpen});
        addProgram("Knob Platter", {0, 100, 50, 100, 0, 1, 400, 600, 85, kToneOpen});
        addProgram("Hand Brake",   {0, 100, 50, 100, 0, 1, 300, kLetGoNever, 85, kToneOpen});
        addProgram("Dusty Vinyl",  {0, 100, 50, 100, 0, 2, 600, 150, 60, 4500});
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = sampleRate;
        capture_.allocate(sampleRate, kMaxLoopSeconds);   // the only allocation: ~4.6 MB at 48 kHz
        cut_.prepare(sampleRate);
        reset();
    }

    void reset() override
    {
        capture_.clear();
        recorded_ = 0;
        held_ = grab_ = false;
        holdFade_ = 0.0f;
        thruX_ = anchorX_ = xNorm();
        stillFrames_ = 0;
        servo_.s.sampleRate = sr_;
        servo_.reset(0.0, 1.0, xNorm());
        cut_.reset(scratch::CutGate::shape(get(kFader) * 0.01f, get(kCurve) * 0.01f));
        toneL_ = toneR_ = 0.0f;
        mix_ = get(kMix) * 0.01f;
        gain_ = dbToGain(get(kOutput));
        lengthChoice_ = getInt(kLength);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (ctx.numOutputs < 1) return;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        const float* inL = (ctx.inputs && ctx.numInputs > 0) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.inputs && ctx.numInputs > 1) ? ctx.inputs[1] : inL;

        // --- tempo: bar and beat lengths in samples ----------------------------------------------------------
        const mpc::Transport& tr = ctx.transport;
        const double bpm = (tr.valid && tr.tempoValid) ? mpc::clamp(tr.bpm, 40.0, 300.0) : 120.0;
        const int num = (tr.valid && tr.timeSigNumerator > 0) ? tr.timeSigNumerator : 4;
        const int den = (tr.valid && tr.timeSigDenominator > 0) ? tr.timeSigDenominator : 4;
        const double beat = 60.0 / bpm * sr_;                       // a quarter note
        const double bar = beat * (double)num * 4.0 / (double)den;
        const int choice = getInt(kLength);
        const double lengths[3] = {0.5, 1.0, 2.0};
        const int loopLen = (int)std::lround(bar * lengths[mpc::clamp(choice, 0, 2)]);

        // --- Hold and auto-grab: freeze or release the capture -----------------------------------------------------
        const bool hold = getBool(kHold);
        const float x = xNorm();
        if (hold)
        {
            if (grab_) { grab_ = false; held_ = true; }   // Hold during a grab keeps the record where the hand has it
            else if (!held_ && recorded_ >= (long)loopLen)  // a fresh load with Hold on waits for a whole bar
            {
                capture_.freeze(loopLen);
                servo_.reset(0.0, 1.0, x);   // play on from the start of the captured bar: one bar behind, on grid
                lengthChoice_ = choice;
            }
            held_ = held_ || capture_.frozen();
        }
        else
        {
            if (held_) { held_ = false; capture_.unfreeze(); }
            // An auto-grab ends once the hand is off and the motor has the record back at normal speed: back to live.
            if (grab_ && !servo_.touched() && std::fabs(servo_.rate() - 1.0) < 2.0e-3)
            {
                grab_ = false;
                capture_.unfreeze();
            }
            if (!grab_) watchHand(x, n, loopLen, choice);
        }
        if ((held_ || grab_) && choice != lengthChoice_)
        {
            capture_.setLength(loopLen);     // re-slice what was captured; the playhead wraps into it
            lengthChoice_ = choice;
        }

        // --- the servo's settings for this block ----------------------------------------------------------------
        scratch::ScratchServo::Settings& s = servo_.s;
        s.sampleRate = sr_;
        s.span = mpc::clamp(beat, 0.25 * sr_, 1.0 * sr_);           // the whole pad width = one beat of record
        s.motor = get(kMotor) * 0.001;
        const float letGo = get(kLetGo);
        const bool never = letGo >= kLetGoNever - 0.5f;
        // Never keeps a held record under the hand; an auto-grab still lets go after 2 s so it gets back to live.
        s.letGo = never ? (held_ ? HUGE_VAL : kLetGoNever * 0.001) : letGo * 0.001;
        if (held_ || grab_)
        {
            servo_.hand(x);
            thruX_ = anchorX_ = x;          // so leaving the record never looks like a movement
            stillFrames_ = 0;
        }

        cut_.set(get(kFader) * 0.01f, get(kCurve) * 0.01f);
        const float tone = get(kTone);
        const bool toneOn = tone < kToneOpen - 1.0f;
        const float toneCoef = 1.0f - std::exp(-2.0f * kPi * mpc::clamp(tone, 20.0f, 0.45f * (float)sr_) / (float)sr_);
        const float mixTarget = get(kMix) * 0.01f;
        const float gainTarget = dbToGain(get(kOutput));
        const float smooth = 1.0f - std::exp(-1.0f / (0.010f * (float)sr_));
        const float holdStep = (float)(1.0 / (kHoldFade * sr_));
        const float holdTarget = (held_ || grab_) ? 1.0f : 0.0f;

        // --- render in servo ticks --------------------------------------------------------------------------------
        int i = 0;
        while (i < n)
        {
            const int m = (n - i) < scratch::kTickFrames ? (n - i) : scratch::kTickFrames;
            const bool reading = held_ || grab_ || holdFade_ > 0.0f;
            double rate = 1.0, dr = 0.0, pos = servo_.position();
            if (reading)
            {
                servo_.wrap((double)capture_.length());
                pos = servo_.position();
                servo_.tick(m, rate, dr);
            }

            for (int k = 0; k < m; ++k, ++i)
            {
                const float dl = inL ? inL[i] : 0.0f;
                const float dR = inR ? inR[i] : 0.0f;
                if (!capture_.frozen()) { capture_.write(dl, dR); if (recorded_ < (1L << 30)) ++recorded_; }

                float wl = dl, wr = dR;
                if (reading)
                {
                    float ll, lr;
                    capture_.readLoop(pos, ll, lr);   // read here, then move: the first sample after Hold is loop 0
                    rate += dr;
                    pos += rate;
                    holdFade_ += mpc::clamp(holdTarget - holdFade_, -holdStep, holdStep);
                    const float w = holdFade_ * holdFade_ * (3.0f - 2.0f * holdFade_);   // smoothstep: no corner
                    wl = dl + (ll - dl) * w;
                    wr = dR + (lr - dR) * w;
                }
                if (toneOn)
                {
                    toneL_ += (wl - toneL_) * toneCoef;
                    toneR_ += (wr - toneR_) * toneCoef;
                    wl = toneL_; wr = toneR_;
                }
                else { toneL_ = wl; toneR_ = wr; }

                const float g = cut_.next();
                mix_ += (mixTarget - mix_) * smooth;
                gain_ += (gainTarget - gain_) * smooth;
                outL[i] = (dl + (wl * g - dl) * mix_) * gain_;
                if (outR) outR[i] = (dR + (wr * g - dR) * mix_) * gain_;
            }
        }
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char buf[32];
        if (index == kLetGo)
        {
            if (plain >= kLetGoNever - 0.5f) out = "Never";
            else { std::snprintf(buf, sizeof(buf), "%.0f ms", (double)plain); out = buf; }
            return true;
        }
        if (index == kTone)
        {
            if (plain >= kToneOpen - 1.0f) out = "Open";
            else if (plain >= 1000.0f) { std::snprintf(buf, sizeof(buf), "%.1f kHz", (double)plain * 0.001); out = buf; }
            else { std::snprintf(buf, sizeof(buf), "%.0f Hz", (double)plain); out = buf; }
            return true;
        }
        return false;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Fiddler";
        info.vendor = "Groundswell";
        info.uniqueId = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);
        info.version = 1000;
        info.isInstrument = false;
        info.numInputs = 2;
        info.numOutputs = 2;
        info.tailSamples = 1;
        return info;
    }
    static constexpr char kUid[5] = "GNxy";

    static float dbToGain(float dB) { return std::pow(10.0f, dB / 20.0f); }
    float xNorm() const { return get(kPlatter) * 0.01f; }

    // Hold off and nothing grabbed: watch the Platter. A real movement (more than kGrabDeadband of the travel from
    // where the hand rested) grabs the last loop's worth of audio, with the playhead at its start (one loop behind
    // now, so on grid), and hands it the movement. A jump (a tap somewhere else on the pad) only puts the hand down,
    // and small drift while cutting with the Fader stays under the deadband.
    void watchHand(float x, int n, int loopLen, int choice)
    {
        const float dx = x - thruX_;
        if (std::fabs(dx) > 1.0e-7f)
        {
            if (std::fabs(dx) > (float)servo_.s.jumpThreshold) anchorX_ = x;
            thruX_ = x;
            stillFrames_ = 0;
        }
        else if (stillFrames_ < (1L << 30)) stillFrames_ += n;
        if ((double)stillFrames_ > kGrabRest * sr_) anchorX_ = x;   // resting: drift so far does not add up

        if (std::fabs(x - anchorX_) > kGrabDeadband && recorded_ >= (long)loopLen && holdFade_ <= 0.0f)
        {
            capture_.freeze(loopLen);
            servo_.reset(0.0, 1.0, anchorX_);   // hand() then sees the whole movement from the resting point
            lengthChoice_ = choice;
            grab_ = true;
        }
    }

    double sr_ = 44100.0;
    scratch::CaptureBuffer capture_;
    scratch::ScratchServo servo_;
    scratch::CutGate cut_;
    bool held_ = false;
    bool grab_ = false;          // Hold off: the Platter grabbed the last loop; back to live after the motor
    float thruX_ = 0.5f, anchorX_ = 0.5f;   // Hold off: last Platter value seen, and where the hand rested
    long stillFrames_ = 0;
    long recorded_ = 0;   // samples captured since the last reset (Hold waits for a whole loop's worth)
    float holdFade_ = 0.0f;
    int lengthChoice_ = 1;
    float toneL_ = 0.0f, toneR_ = 0.0f, mix_ = 1.0f, gain_ = 1.0f;
};

MPC_PLUGIN_ENTRY(Fiddler)
