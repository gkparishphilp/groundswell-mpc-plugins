// Digital Drums - a digital drum synth for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// Six deep voices in the shape of the LXR-02 school of digital drum machines: three drum voices, a
// snare, a 3-operator FM clap/cymbal and a hi-hat with open and closed notes. Rebuilt from how the
// LXR's owner's manual describes its parameters (names and ranges only); no firmware was read and no
// code taken. Analog Drums is the family's analogue machine; this is the digital one: phase-modulated
// oscillators, curved envelopes, sample-rate crush.
//
// SIGNAL FLOW (one voice)
//
//   drum:   osc (sine/tri/saw/rect/pulse/noise) <- FM from a sine at FM Ratio, depth FM Amt x pitch env
//           pitch env (Pitch) and a click spike (Click) push the frequency up at the hit
//   snare:  body osc (with a small pitch drop) + noise through a bandpass at Noise Frq, mixed by Noise
//   clap / hat:  carrier osc phase-modulated by two sines (M1, M2: ratio and depth): metal and noise
//
//   -> amp envelope: Attack (linear), then Decay shaped by Slope (0 % exponential, 50 % linear,
//      100 % logarithmic). Repeat (snare, clap) fires that many short bursts first: a flam or a clap.
//   -> filter (lowpass on drums and snare, highpass on clap and hat) -> Drive (tanh) -> Crush
//      (sample-rate and bit reduction) -> Level, Pan
//   kit: sum -> Drive -> Master -> out 1-2
//
// PADS: the 16 standard drum pads from note 36 (mpc_drums.h). Seven are the voices themselves: 36 Kick (Drum 1), 37 Snare,
// 38 Clap, 40 Closed Hat, 41 Open Hat, 45 Mid Tom (Drum 2), 47 Zap (Drum 3). The other nine are stand-ins: a voice's own
// settings with the pitch, decay and sweep moved (kPads below), so they follow the voice's knobs. Each sounds on its own,
// without cutting off the voice it borrows. The two hats are one voice, so each cuts the other off, as on the LXR.
//
// CPU: only sounding voices run; filters are set once per hit; every curve is a multiply per sample
// (no exp/sin/pow in the sample loop). Six voices at once measure ~0.1 % of a laptop core.

#include "mpc_plugin.h"
#include "mpc_drums.h"
#include "dsp/math.h"
#include "dsp/noise.h"
#include "dsp/oscillator.h"
#include "dsp/smoother.h"
#include "dsp/svf.h"

#include <cmath>
#include <string>
#include <vector>

using namespace mpc::dsp;

namespace {

// ---------------------------------------------------------------------------------------------
// Parameters. ORDER AND IDS ARE PERMANENT once anyone has a project: append, never insert.
// ---------------------------------------------------------------------------------------------
enum VoiceId { kD1 = 0, kD2, kD3, kSnare, kClap, kHat, kNumVoices };

enum Global
{
    kMaster = 0,              // dB; parameter 0, nudged by the MPC on load: harmless
    kKitDrive,                // % kit saturation
    kAccent,                  // % how much velocity changes the level
    kKitTune,                 // st, the whole kit
    kLevel0,                  // 6 levels, one per voice
    kPan0 = kLevel0 + kNumVoices,   // 6 pans
    kVoice0 = kPan0 + kNumVoices,   // 6 voices x 12
};
constexpr int kPerVoice = 12;
constexpr int kNumParams = kVoice0 + kNumVoices * kPerVoice;
inline int vp(int voice, int slot) { return kVoice0 + voice * kPerVoice + slot; }

// What each of a voice's 12 slots means. The page shows them in this order: three banks of four.
enum DrumSlot  { dTune, dWave, dFmAmt, dFmRatio, dAttack, dDecay, dSlope, dPitch, dClick, dFilter, dDrive, dCrush };
enum SnareSlot { sTune, sWave, sNoise, sNoiseFrq, sAttack, sDecay, sSlope, sRepeat, sClick, sFilter, sDrive, sCrush };
enum MetalSlot { mM1Ratio, mM1Depth, mM2Ratio, mM2Depth, mTune, mWave, mFilter, mCrush, mAttack,
                 mDecay /* clap: Decay   hat: Closed */, mSlope /* clap: Slope   hat: Open */,
                 mRepeat /* clap: Repeat hat: Slope */ };

const char* const kVoiceIds[kNumVoices]   = {"d1", "d2", "d3", "sn", "cp", "hh"};
const char* const kVoiceNames[kNumVoices] = {"D1", "D2", "D3", "SN", "CP", "HH"};
const float kBaseHz[kNumVoices]           = {55.0f, 55.0f, 55.0f, 180.0f, 800.0f, 440.0f};

inline float expMap(float t, float lo, float hi) { return lo * std::pow(hi / lo, clamp(t, 0.0f, 1.0f)); }

// What each pad plays: a voice, and for a stand-in how far its settings move. Order: mpc::drums::Pad.
struct PadSound { int voice; float tune, decay, sweep; };       // semitones, times, times (Pitch and Click)
const PadSound kPads[mpc::drums::kNumPads] = {
    {kD1,  0, 1.0f, 1.0f}, {kSnare, 0, 1.0f, 1.0f}, {kClap, 0, 1.0f, 1.0f}, {kSnare, 14, 0.2f, 1.0f},  // Kick, Snare, Clap, Rim
    {kHat, 0, 1.0f, 1.0f}, {kHat, 0, 1.0f, 1.0f},   {kClap, 9, 6.0f, 1.0f}, {kD3,  5, 3.0f, 0.0f},     // Closed, Open Hat, Crash, Bell
    {kD2, -5, 1.2f, 1.0f}, {kD2,  0, 1.0f, 1.0f},   {kD2,  5, 0.85f, 1.0f}, {kD3,  0, 1.0f, 1.0f},     // Low, Mid, High Tom, Perc 1
    {kD2, 10, 0.6f, 0.5f}, {kD2, 15, 0.5f, 0.5f},   {kHat, 5, 0.6f, 1.0f},  {kD1, -3, 1.5f, 1.0f},     // Perc 2, Perc 3, Shaker, Kick 2
};
const mpc::DrumPad kPadNames[mpc::drums::kNumPads] = {
    {"Kick", "D1", true},        {"Snare", "SN", true},       {"Clap", "CP", true},      {"Rim", "SN", false},
    {"Closed Hat", "HH", true},  {"Open Hat", "HH", true},    {"Crash", "CP", false},    {"Bell", "D3", false},
    {"Low Tom", "D2", false},    {"Mid Tom", "D2", true},     {"High Tom", "D2", false}, {"Zap", "D3", true},
    {"Low Conga", "D2", false},  {"High Conga", "D2", false}, {"Shaker", "HH", false},   {"Low Kick", "D1", false},
};
using namespace mpc::drums;

// ---------------------------------------------------------------------------------------------
// Building blocks
// ---------------------------------------------------------------------------------------------
inline float polyBlep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
inline float frac(float x) { return x - std::floor(x); }

// One sample of waveform `wave` at phase p (0..1, already including any phase modulation).
inline float waveAt(int wave, float p, float inc, WhiteNoise& noise)
{
    const float dt = clamp(inc, 1e-5f, 0.45f);
    switch (wave)
    {
        case 0: return WavetableSine::lookup(p);
        case 1: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
        case 2: return 2.0f * p - 1.0f - polyBlep(p, dt);
        case 3: return (p < 0.5f ? 1.0f : -1.0f) + polyBlep(p, dt) - polyBlep(frac(p + 0.5f), dt);
        case 4: return (p < 0.2f ? 1.0f : -1.0f) + polyBlep(p, dt) - polyBlep(frac(p + 0.8f), dt);
        default: return noise.process();
    }
}

// Attack (linear) then a decay that reaches zero in exactly `decay` ms, curved by slope:
// 0 = exponential (falls fast, then lingers), 0.5 = linear, 1 = logarithmic (holds, then drops).
// The curve is (x - e^-k) / (1 - e^-k) with x = e^(-k t) kept by one multiply per sample.
struct CurveEnv
{
    int atkN = 0, atkI = 0;
    float t = 1.0f, dt = 0.0f, x = 1.0f, r = 1.0f, ek = 0.0f, norm = 1.0f;
    bool lin = true;

    void start(float attackMs, float decayMs, float slope, float sr)
    {
        atkN = (int)(attackMs * 0.001f * sr); atkI = 0;
        t = 0.0f;
        dt = 1.0f / (std::fmax(decayMs, 1.0f) * 0.001f * sr);
        const float k = 7.0f * (1.0f - 2.0f * clamp(slope, 0.0f, 1.0f));
        lin = std::fabs(k) < 0.05f;
        x = 1.0f;
        r = std::exp(-k * dt);
        ek = std::exp(-k);
        norm = lin ? 1.0f : 1.0f / (1.0f - ek);
    }
    bool done() const { return atkI >= atkN && t >= 1.0f; }
    float next()
    {
        if (atkI < atkN) return (float)(++atkI) / (float)atkN;
        if (t >= 1.0f) return 0.0f;
        const float y = lin ? 1.0f - t : (x - ek) * norm;
        x *= r; t += dt;
        return clamp(y, 0.0f, 1.0f);
    }
};

// ---------------------------------------------------------------------------------------------
// One voice. trigger() reads its 12 slots; process() is a switch on the voice type.
// ---------------------------------------------------------------------------------------------
struct Voice
{
    int id = kD1;
    float sr = 44100.0f;
    bool active = false;

    // settings captured at the hit
    int wave = 0;
    float baseHz = 55.0f, gain = 0.0f;
    float fmIdx = 0.0f, fmRatio = 1.0f;              // drum
    float r1 = 1.0f, r2 = 1.0f, g1 = 0.0f, g2 = 0.0f;  // clap, hat
    float pitchAmt = 0.0f, clickAmt = 0.0f, noiseMix = 0.0f;
    float drivePre = 1.0f, drivePost = 1.0f; bool drive = false;
    float crushStep = 1.0f, crushQ = 0.0f; bool crush = false;

    // running state
    float ph = 0.0f, mph = 0.0f, m1 = 0.0f, m2 = 0.0f;
    float pEnv = 0.0f, pK = 0.0f, cEnv = 0.0f, cK = 0.0f;
    float burst = 0.0f, burstK = 0.0f; int repLeft = 0, repTimer = 0, repLen = 0;
    float crushAcc = 0.0f, held = 0.0f;
    float declick = 0.0f, declickK = 0.0f, last = 0.0f;
    CurveEnv env;
    float pendingAttack = 0.0f, pendingDecay = 100.0f, pendingSlope = 0.3f;
    WhiteNoise noise;
    SVF filt, nfilt;
    SVF::Mode filtMode = SVF::Mode::Lowpass;

    void prepare(int voiceId, float sampleRate, uint32_t seed)
    {
        id = voiceId; sr = sampleRate;
        filt.setSampleRate(sr); nfilt.setSampleRate(sr);
        noise.reseed(seed);
        declickK = coef(3.0f);
        kill();
    }
    void kill() { active = false; declick = last = held = 0.0f; filt.reset(); nfilt.reset(); }
    float coef(float ms) const { return std::exp(-6.9078f / (std::fmax(ms, 0.3f) * 0.001f * sr)); }

    void setDrive(float d)
    {
        drive = d > 0.001f;
        drivePre = 1.0f + d * 9.0f;
        drivePost = 0.7f / fastTanh(0.7f * drivePre);
    }
    void setCrush(float c)
    {
        crush = c > 0.001f;
        crushStep = expMap(1.0f - c, 1.0f / 40.0f, 1.0f);     // down to ~1.1 kHz at 44.1
        crushQ = expMap(1.0f - c, 12.0f, 2048.0f);             // and down to ~4 bits
        crushAcc = 1.0f;
    }

    // p: this voice's 12 slot values (plain). openHat: which hat note. kitTune: semitones.
    void trigger(const float* p, bool openHat, float kitTune, float velGain, float level)
    {
        declick = active ? last : 0.0f;
        active = true;
        gain = level * velGain;
        ph = mph = m1 = m2 = 0.0f;
        filt.reset(); nfilt.reset();
        cEnv = pEnv = 1.0f;
        repLeft = 0;

        if (id <= kD3)
        {
            baseHz = kBaseHz[id] * semitonesToRatio(p[dTune] + kitTune);
            wave = (int)p[dWave];
            const float a = p[dFmAmt] * 0.01f;
            fmIdx = a * a * 10.0f / 6.2832f;                 // radians -> cycles
            fmRatio = p[dFmRatio];
            pitchAmt = p[dPitch] * 0.01f;
            clickAmt = p[dClick] * 0.01f;
            pK = coef(clamp(p[dDecay] * 0.12f, 6.0f, 180.0f));
            cK = coef(3.0f);
            filt.set(p[dFilter], 0.15f); filtMode = SVF::Mode::Lowpass;
            setDrive(p[dDrive] * 0.01f); setCrush(p[dCrush] * 0.01f);
            env.start(p[dAttack], p[dDecay], p[dSlope] * 0.01f, sr);
        }
        else if (id == kSnare)
        {
            baseHz = kBaseHz[id] * semitonesToRatio(p[sTune] + kitTune);
            wave = (int)p[sWave];
            noiseMix = p[sNoise] * 0.01f;
            nfilt.set(p[sNoiseFrq], 0.35f);
            pitchAmt = 0.04f; pK = coef(30.0f);           // starts ~1.6x high, settles in 30 ms
            clickAmt = p[sClick] * 0.01f; cK = coef(3.0f);
            filt.set(p[sFilter], 0.15f); filtMode = SVF::Mode::Lowpass;
            setDrive(p[sDrive] * 0.01f); setCrush(p[sCrush] * 0.01f);
            startWithRepeats((int)p[sRepeat], 7.0f, p[sAttack], p[sDecay], p[sSlope] * 0.01f);
        }
        else
        {
            baseHz = kBaseHz[id] * semitonesToRatio(p[mTune] + kitTune);
            wave = (int)p[mWave];
            r1 = p[mM1Ratio]; r2 = p[mM2Ratio];
            const float a1 = p[mM1Depth] * 0.01f, a2 = p[mM2Depth] * 0.01f;
            g1 = a1 * a1 * 12.0f / 6.2832f; g2 = a2 * a2 * 12.0f / 6.2832f;
            pitchAmt = 0.0f; clickAmt = 0.0f;
            filt.set(p[mFilter], 0.1f); filtMode = SVF::Mode::Highpass;
            drive = false; setCrush(p[mCrush] * 0.01f);
            if (id == kClap)
                startWithRepeats((int)p[mRepeat], 10.0f, p[mAttack], p[mDecay], p[mSlope] * 0.01f);
            else
                env.start(p[mAttack], openHat ? p[mSlope] : p[mDecay], p[mRepeat] * 0.01f, sr);
        }
    }

    // Repeat bursts first (each repLenMs long, a fast decay), then the amp envelope.
    void startWithRepeats(int repeats, float repLenMs, float attack, float decay, float slope)
    {
        pendingAttack = attack; pendingDecay = decay; pendingSlope = slope;
        repLeft = repeats;
        if (repLeft > 0)
        {
            repLen = (int)(repLenMs * 0.001f * sr); repTimer = repLen;
            burst = 1.0f; burstK = coef(repLenMs * 0.9f);
            env.start(0.0f, 1.0f, 0.5f, sr); env.t = 1.0f;     // idle until the bursts end
        }
        else env.start(attack, decay, slope, sr);
    }

    float amp()
    {
        if (repLeft > 0)
        {
            const float a = burst; burst *= burstK;
            if (--repTimer <= 0)
            {
                burst = 1.0f; repTimer = repLen;
                if (--repLeft == 0) env.start(pendingAttack, pendingDecay, pendingSlope, sr);
            }
            return a;
        }
        return env.next();
    }

    float process()
    {
        float y;
        const float pe = pEnv, ce = cEnv;
        pEnv *= pK; cEnv *= cK;
        const float mul = 1.0f + pitchAmt * 16.0f * pe + clickAmt * 24.0f * ce;
        const float inc = clamp(baseHz * mul / sr, 0.0f, 0.45f);

        if (id <= kD3)
        {
            float pm = 0.0f;
            if (fmIdx > 0.0f)
            {
                pm = fmIdx * (0.35f + 0.65f * pe) * WavetableSine::lookup(mph);
                mph += inc * fmRatio; mph -= (float)(int)mph;
            }
            y = waveAt(wave, frac(ph + pm), inc, noise);
            y += clickAmt * ce * noise.process() * 0.5f;
        }
        else if (id == kSnare)
        {
            const float body = waveAt(wave, ph, inc, noise);
            const float n = nfilt.process(noise.process(), SVF::Mode::Bandpass) * 2.0f;
            y = body * (1.0f - noiseMix) + n * noiseMix + clickAmt * ce * noise.process() * 0.5f;
        }
        else
        {
            const float pm = g1 * WavetableSine::lookup(m1) + g2 * WavetableSine::lookup(m2);
            m1 += inc * r1; m1 -= (float)(int)m1;
            m2 += inc * r2; m2 -= (float)(int)m2;
            y = waveAt(wave, frac(ph + pm), inc, noise);
        }
        ph += inc; ph -= (float)(int)ph;

        y *= amp();
        y = filt.process(y, filtMode);
        if (drive) y = fastTanh(y * drivePre) * drivePost;
        if (crush)
        {
            crushAcc += crushStep;
            if (crushAcc >= 1.0f) { crushAcc -= 1.0f; held = std::floor(y * crushQ + 0.5f) / crushQ; }
            y = held;
        }
        y *= gain;

        if (repLeft == 0 && env.done()) active = false;
        last = y;
        if (declick != 0.0f)
        {
            y += declick; declick *= declickK;
            if (std::fabs(declick) < 1e-5f) declick = 0.0f;
        }
        return y;
    }
};

} // namespace

// ---------------------------------------------------------------------------------------------
class DigitalDrums : public mpc::Plugin
{
public:
    DigitalDrums() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam("master", "Master", -40.0f, 6.0f, -6.0f, "dB", 1));
        addParam(floatParam("kit_drive", "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("accent", "Accent", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam("kit_tune", "Kit Tune", -12.0f, 12.0f, 0.0f, "st", 1));
        for (int v = 0; v < kNumVoices; ++v)
            addParam(floatParam((std::string(kVoiceIds[v]) + "_level").c_str(), (std::string(kVoiceNames[v]) + " Level").c_str(),
                                0.0f, 100.0f, 80.0f, "%", 0));
        static const float pans[kNumVoices] = {0.0f, -25.0f, 30.0f, 5.0f, -15.0f, 35.0f};
        for (int v = 0; v < kNumVoices; ++v)
            addParam(floatParam((std::string(kVoiceIds[v]) + "_pan").c_str(), (std::string(kVoiceNames[v]) + " Pan").c_str(),
                                -100.0f, 100.0f, pans[v], "%", 0));

        // Default sounds: Drum 1 a kick, Drum 2 a tom, Drum 3 an FM zap.
        addDrum(kD1, 0.0f, 0, 0.0f, 1.0f, 0.0f, 450.0f, 25.0f, 40.0f, 35.0f, 18000.0f, 20.0f, 0.0f);
        addDrum(kD2, 10.0f, 1, 15.0f, 1.5f, 0.0f, 300.0f, 30.0f, 25.0f, 15.0f, 9000.0f, 10.0f, 0.0f);
        addDrum(kD3, 29.0f, 3, 30.0f, 2.01f, 0.0f, 140.0f, 20.0f, 55.0f, 0.0f, 6000.0f, 0.0f, 25.0f);
        addSnare();
        addMetal(kClap, 3.17f, 90.0f, 7.43f, 70.0f, 0.0f, 0, 900.0f, 0.0f);
        addMetal(kHat, 1.41f, 80.0f, 2.73f, 65.0f, 0.0f, 3, 7000.0f, 0.0f);

        if (numParams() != kNumParams) mpc::log("Digital Drums: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        sr_ = (float)sampleRate;
        for (int p = 0; p < kNumPads; ++p)
            voices_[p].prepare(kPads[p].voice, sr_, 0x85EBCA6Bu * (uint32_t)(kPads[p].voice + 3 + (kPadNames[p].own ? 0 : 16 * (p + 1))));
        master_.setTime(15.0f, sampleRate); master_.snap(dbToGain(get(kMaster)));
        drive_.setTime(30.0f, sampleRate);  drive_.snap(get(kKitDrive) * 0.01f);
    }

    const mpc::DrumPad* drumPads() const override { return kPadNames; }

    void reset() override
    {
        for (auto& v : voices_) v.kill();
        master_.snap(dbToGain(get(kMaster)));
        drive_.snap(get(kKitDrive) * 0.01f);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        master_.setTarget(dbToGain(get(kMaster)));
        drive_.setTarget(get(kKitDrive) * 0.01f);
        for (int v = 0; v < kNumVoices; ++v) equalPowerPan(get(kPan0 + v) * 0.01f, panL_[v], panR_[v]);

        int pos = 0;
        for (int e = 0; e < ctx.numMidiEvents; ++e)
        {
            const mpc::MidiEvent& ev = ctx.midi[e];
            const int at = clamp(ev.sampleOffset, 0, ctx.numFrames);
            if (at > pos) { render(ctx, pos, at); pos = at; }
            handleMidi(ev);
        }
        render(ctx, pos, ctx.numFrames);

        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        for (int i = 0; i < ctx.numFrames; ++i)
        {
            const float g = master_.process();
            const float dr = drive_.process();
            float l = L[i], r = R ? R[i] : 0.0f;
            if (dr > 0.001f)
            {
                const float pre = 1.0f + dr * 6.0f, post = 0.7f / fastTanh(0.7f * pre);
                l = fastTanh(l * pre) * post; r = fastTanh(r * pre) * post;
            }
            L[i] = l * g;
            if (R) R[i] = r * g;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Digital Drums";
        info.vendor       = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version      = 1100;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        info.tailSamples  = 0;
        return info;
    }

    static constexpr char kUid[5] = "G0v0";

    // ----- parameter tables ------------------------------------------------------------------
    std::string pid(int v, const char* s) const { return std::string(kVoiceIds[v]) + "_" + s; }
    std::string pname(int v, const char* s) const { return std::string(kVoiceNames[v]) + " " + s; }

    void addDrum(int v, float tune, int wave, float fm, float ratio, float atk, float dec, float slope,
                 float pitch, float click, float filter, float drive, float crush)
    {
        using namespace mpc;
        addParam(floatParam(pid(v, "tune").c_str(),   pname(v, "Tune").c_str(), -24.0f, 48.0f, tune, "st", 1));
        addParam(choiceParam(pid(v, "wave").c_str(),  pname(v, "Wave").c_str(), waves(), wave));
        addParam(floatParam(pid(v, "fm").c_str(),     pname(v, "FM Amt").c_str(), 0.0f, 100.0f, fm, "%", 0));
        addParam(floatParam(pid(v, "ratio").c_str(),  pname(v, "FM Ratio").c_str(), 0.25f, 8.0f, ratio, "x", 2, 0.5f));
        addParam(floatParam(pid(v, "attack").c_str(), pname(v, "Attack").c_str(), 0.0f, 250.0f, atk, "ms", 1, 0.4f));
        addParam(floatParam(pid(v, "decay").c_str(),  pname(v, "Decay").c_str(), 5.0f, 4000.0f, dec, "ms", 0, 0.35f));
        addParam(floatParam(pid(v, "slope").c_str(),  pname(v, "Slope").c_str(), 0.0f, 100.0f, slope, "%", 0));
        addParam(floatParam(pid(v, "pitch").c_str(),  pname(v, "Pitch").c_str(), 0.0f, 100.0f, pitch, "%", 0));
        addParam(floatParam(pid(v, "click").c_str(),  pname(v, "Click").c_str(), 0.0f, 100.0f, click, "%", 0));
        addParam(floatParam(pid(v, "filter").c_str(), pname(v, "Filter").c_str(), 40.0f, 20000.0f, filter, "Hz", 0, 0.3f));
        addParam(floatParam(pid(v, "drive").c_str(),  pname(v, "Drive").c_str(), 0.0f, 100.0f, drive, "%", 0));
        addParam(floatParam(pid(v, "crush").c_str(),  pname(v, "Crush").c_str(), 0.0f, 100.0f, crush, "%", 0));
    }

    void addSnare()
    {
        using namespace mpc;
        const int v = kSnare;
        addParam(floatParam(pid(v, "tune").c_str(),   pname(v, "Tune").c_str(), -24.0f, 24.0f, 0.0f, "st", 1));
        addParam(choiceParam(pid(v, "wave").c_str(),  pname(v, "Wave").c_str(), waves(), 1));
        addParam(floatParam(pid(v, "noise").c_str(),  pname(v, "Noise").c_str(), 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam(pid(v, "noise_frq").c_str(), pname(v, "Noise Frq").c_str(), 200.0f, 16000.0f, 5000.0f, "Hz", 0, 0.3f));
        addParam(floatParam(pid(v, "attack").c_str(), pname(v, "Attack").c_str(), 0.0f, 250.0f, 0.0f, "ms", 1, 0.4f));
        addParam(floatParam(pid(v, "decay").c_str(),  pname(v, "Decay").c_str(), 5.0f, 4000.0f, 220.0f, "ms", 0, 0.35f));
        addParam(floatParam(pid(v, "slope").c_str(),  pname(v, "Slope").c_str(), 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(intParam(pid(v, "repeat").c_str(),   pname(v, "Repeat").c_str(), 0, 6, 0));
        addParam(floatParam(pid(v, "click").c_str(),  pname(v, "Click").c_str(), 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(floatParam(pid(v, "filter").c_str(), pname(v, "Filter").c_str(), 40.0f, 20000.0f, 12000.0f, "Hz", 0, 0.3f));
        addParam(floatParam(pid(v, "drive").c_str(),  pname(v, "Drive").c_str(), 0.0f, 100.0f, 15.0f, "%", 0));
        addParam(floatParam(pid(v, "crush").c_str(),  pname(v, "Crush").c_str(), 0.0f, 100.0f, 0.0f, "%", 0));
    }

    void addMetal(int v, float r1, float d1, float r2, float d2, float tune, int wave, float filter, float crush)
    {
        using namespace mpc;
        const bool hat = v == kHat;
        addParam(floatParam(pid(v, "m1_ratio").c_str(), pname(v, "M1 Ratio").c_str(), 0.25f, 16.0f, r1, "x", 2, 0.5f));
        addParam(floatParam(pid(v, "m1_depth").c_str(), pname(v, "M1 Depth").c_str(), 0.0f, 100.0f, d1, "%", 0));
        addParam(floatParam(pid(v, "m2_ratio").c_str(), pname(v, "M2 Ratio").c_str(), 0.25f, 16.0f, r2, "x", 2, 0.5f));
        addParam(floatParam(pid(v, "m2_depth").c_str(), pname(v, "M2 Depth").c_str(), 0.0f, 100.0f, d2, "%", 0));
        addParam(floatParam(pid(v, "tune").c_str(),   pname(v, "Tune").c_str(), -24.0f, 24.0f, tune, "st", 1));
        addParam(choiceParam(pid(v, "wave").c_str(),  pname(v, "Wave").c_str(), waves(), wave));
        addParam(floatParam(pid(v, "filter").c_str(), pname(v, "Filter").c_str(), 40.0f, 16000.0f, filter, "Hz", 0, 0.3f));
        addParam(floatParam(pid(v, "crush").c_str(),  pname(v, "Crush").c_str(), 0.0f, 100.0f, crush, "%", 0));
        addParam(floatParam(pid(v, "attack").c_str(), pname(v, "Attack").c_str(), 0.0f, 250.0f, 0.0f, "ms", 1, 0.4f));
        if (hat)
        {
            addParam(floatParam(pid(v, "closed").c_str(), pname(v, "Closed").c_str(), 10.0f, 1000.0f, 60.0f, "ms", 0, 0.4f));
            addParam(floatParam(pid(v, "open").c_str(),   pname(v, "Open").c_str(), 40.0f, 4000.0f, 450.0f, "ms", 0, 0.4f));
            addParam(floatParam(pid(v, "slope").c_str(),  pname(v, "Slope").c_str(), 0.0f, 100.0f, 25.0f, "%", 0));
        }
        else
        {
            addParam(floatParam(pid(v, "decay").c_str(),  pname(v, "Decay").c_str(), 5.0f, 4000.0f, 260.0f, "ms", 0, 0.35f));
            addParam(floatParam(pid(v, "slope").c_str(),  pname(v, "Slope").c_str(), 0.0f, 100.0f, 20.0f, "%", 0));
            addParam(intParam(pid(v, "repeat").c_str(),   pname(v, "Repeat").c_str(), 0, 6, 3));
        }
    }

    static std::vector<std::string> waves() { return {"Sine", "Tri", "Saw", "Rect", "Pulse", "Noise"}; }

    // ----- playing -----------------------------------------------------------------------------
    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (ev.isNoteOn())
        {
            const int pad = padOf(ev.note());
            const PadSound& ps = kPads[pad];
            const int v = ps.voice;

            float p[kPerVoice];
            for (int s = 0; s < kPerVoice; ++s) p[s] = get(vp(v, s));
            const int decay = v <= kD3 ? (int)dDecay : v == kSnare ? (int)sDecay : (int)mDecay;
            p[decay] = clamp(p[decay] * ps.decay, 1.0f, 4000.0f);
            if (v <= kD3) { p[dPitch] *= ps.sweep; p[dClick] *= ps.sweep; }
            if (pad == padRim) p[sRepeat] = 0.0f;       // one stick, whatever the snare's flam
            if (pad == padCrash) p[mRepeat] = 0.0f;     // the clap's metal without its bursts

            const float vel = (float)ev.velocity() / 127.0f;
            const float accent = get(kAccent) * 0.01f;
            const float velGain = (1.0f - accent) + accent * vel;
            voices_[pad == padOpenHat ? (int)padClosedHat : pad].trigger(p, pad == padOpenHat, get(kKitTune) + ps.tune, velGain, get(kLevel0 + v) * 0.01f * kTrim[v] * (pad == padCrash || pad == padBell ? 0.6f : 1.0f));
        }
        else if (ev.isController() && (ev.controller() == 120 || ev.controller() == 123))
        {
            for (auto& v : voices_) v.kill();
        }
    }

    void render(mpc::ProcessContext& ctx, int from, int to)
    {
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        for (int pad = 0; pad < kNumPads; ++pad)
        {
            Voice& vc = voices_[pad];
            const int v = kPads[pad].voice;
            if (!vc.active) continue;
            const float gl = panL_[v], gr = panR_[v];
            for (int i = from; i < to && vc.active; ++i)
            {
                const float y = vc.process();
                L[i] += y * gl;
                if (R) R[i] += y * gr;
            }
        }
    }

    // ----- programs --------------------------------------------------------------------------
    void addPrograms()
    {
        std::vector<float> base((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) base[(size_t)i] = param(i).def;
        auto S = [](std::vector<float>& x, int v, int slot, float val) { x[(size_t)vp(v, slot)] = val; };

        std::vector<float> x = base;
        addProgram("Init Kit", x);

        x = base;   // long driven kick, flammed snare, tight hats
        S(x, kD1, dDecay, 700); S(x, kD1, dDrive, 45); S(x, kD1, dPitch, 50); S(x, kD1, dTune, -2);
        S(x, kD2, dTune, 3); S(x, kD2, dDecay, 380);
        S(x, kSnare, sRepeat, 1); S(x, kSnare, sNoise, 70); S(x, kSnare, sDecay, 260);
        S(x, kHat, mDecay, 40); S(x, kHat, mSlope, 300); x[kKitDrive] = 20;
        addProgram("Techno", x);

        x = base;   // pitch-swept zaps and blips
        S(x, kD1, dWave, 1); S(x, kD1, dPitch, 75); S(x, kD1, dDecay, 520); S(x, kD1, dClick, 10);
        S(x, kD2, dWave, 2); S(x, kD2, dFmAmt, 45); S(x, kD2, dFmRatio, 3.5f); S(x, kD2, dPitch, 70); S(x, kD2, dTune, 17);
        S(x, kD3, dFmAmt, 65); S(x, kD3, dFmRatio, 3.5f); S(x, kD3, dPitch, 85); S(x, kD3, dDecay, 90);
        S(x, kClap, mRepeat, 4);
        addProgram("Electro Zap", x);

        x = base;   // everything through the crusher
        for (int v = kD1; v <= kSnare; ++v) S(x, v, dCrush, 45);
        S(x, kClap, mCrush, 50); S(x, kHat, mCrush, 55); x[kKitDrive] = 35;
        S(x, kD1, dDrive, 40);
        addProgram("Crushed", x);

        x = base;   // metal, noise and distortion
        S(x, kD1, dWave, 3); S(x, kD1, dDrive, 80); S(x, kD1, dFilter, 2500); S(x, kD1, dFmAmt, 25);
        S(x, kD2, dWave, 5); S(x, kD2, dDecay, 180); S(x, kD2, dFilter, 3000);
        S(x, kSnare, sNoise, 85); S(x, kSnare, sRepeat, 2); S(x, kSnare, sDrive, 70);
        S(x, kClap, mM1Depth, 100); S(x, kClap, mM2Depth, 100); S(x, kClap, mDecay, 600); S(x, kClap, mRepeat, 0);
        x[kKitDrive] = 50; x[kMaster] = -4;
        addProgram("Industrial", x);

        x = base;   // short, dry, clicky
        S(x, kD1, dDecay, 220); S(x, kD1, dClick, 60); S(x, kD1, dDrive, 0);
        S(x, kD2, dDecay, 120); S(x, kD3, dDecay, 60); S(x, kD3, dCrush, 0);
        S(x, kSnare, sDecay, 120); S(x, kSnare, sDrive, 0);
        S(x, kClap, mDecay, 150); S(x, kHat, mDecay, 25); S(x, kHat, mSlope, 180);
        addProgram("Minimal", x);
    }

    // Per-voice loudness trims so the defaults sit together; Level stays 0..100 % for the user.
    static constexpr float kTrim[kNumVoices] = {1.25f, 0.85f, 0.85f, 1.0f, 0.6f, 0.65f};

    float sr_ = 44100.0f;
    Voice voices_[kNumPads];                    // one per pad (both hats share the Closed Hat's)
    float panL_[kNumVoices] = {}, panR_[kNumVoices] = {};
    Smoother master_, drive_;
};

constexpr float DigitalDrums::kTrim[kNumVoices];

MPC_PLUGIN_ENTRY(DigitalDrums)
