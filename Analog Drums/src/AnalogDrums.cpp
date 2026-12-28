// Analog Drums - an analogue drum machine for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// Sixteen synthesized drum voices in the 808 / 909 lineage, one per pad. Every sound is made from
// scratch: no samples, no copied circuits or firmware. The recipes follow how those machines are
// widely described (sines with a pitch drop, filtered noise, six detuned squares for the metal).
//
// SIGNAL FLOW
//
//   MIDI note -> pad (notes 36..51, repeating every 16 notes) -> its drum voice (one-shot, retriggers)
//
//   each voice:  oscillators / noise -> its own filters -> envelopes -> level x velocity (Accent)
//                -> a fixed place in the stereo field (scaled by Width)
//   the kit:     sum -> Drive (tanh saturation, loudness compensated) -> Master -> out 1-2
//
//   Kick, Snare, Clap and the Hats (closed, open, cymbal) each have an 808 / 909 Model switch.
//   The closed hat chokes the open hat, as on the originals.
//
// THE PADS (MIDI note: drum). The 16 standard drum pads (mpc_drums.h), every one a voice of its own.
//
//   36 Kick     37 Snare    38 Clap     39 Rim
//   40 CHat     41 OHat     42 Cymbal   43 Cowbell
//   44 LTom     45 MTom     46 HTom     47 Clave
//   48 LConga   49 HConga   50 Maracas  51 Boom
//
// Every drum has Tune (semitones), Decay, Tone and Level. What Tone does depends on the drum:
//   Kick: the attack click        Snare: snappy (noise vs body)   Clap: filter colour
//   Rim, Clave: brightness        Hats, Cymbal: brightness        Cowbell: filter colour
//   Toms, Congas: the stick click Maracas: brightness             Boom: drive (808 sub distortion)
//
// CPU: each voice is a handful of multiplies per sample and only sounding voices run. Filters are
// set once per hit, never per sample. All sixteen ringing at once is still well under 1% of a laptop
// core; the MPC is ~10x slower.

#include "mpc_plugin.h"
#include "mpc_drums.h"
#include "dsp/math.h"
#include "dsp/noise.h"
#include "dsp/onepole.h"
#include "dsp/oscillator.h"
#include "dsp/smoother.h"
#include "dsp/svf.h"

#include <cmath>
#include <string>
#include <vector>

using namespace mpc::dsp;

namespace {

// ---------------------------------------------------------------------------------------------
// Parameters. The ORDER IS PERMANENT once anyone has a project: append, never insert.
// ---------------------------------------------------------------------------------------------
enum Drum
{
    kKick = 0, kSnare, kClap, kRim,
    kCHat, kOHat, kCymbal, kCowbell,
    kLTom, kMTom, kHTom, kClave,
    kLConga, kHConga, kMaracas, kBoom,
    kNumDrums
};

enum GlobalParam
{
    kMaster = 0,     // dB. Parameter 0, which the MPC nudges on load: harmless by design.
    kDrive,          // % kit saturation
    kAccent,         // % how much velocity changes the level (0 = every hit full)
    kWidth,          // % stereo spread of the kit (0 = mono)
    kKickModel,      // 808 / 909
    kSnareModel,     // 808 / 909
    kClapModel,      // 808 / 909
    kHatModel,       // 808 / 909: closed hat, open hat and cymbal
    kKickSweep,      // % depth of the kick's pitch drop
    kKickBend,       // ms how long the kick's pitch drop takes
    kNumGlobals
};

enum VoiceParam { kTune = 0, kDecay, kTone, kLevel, kPerVoice };

constexpr int kNumParams = kNumGlobals + kNumDrums * kPerVoice;

inline int vp(int drum, int which) { return kNumGlobals + drum * kPerVoice + which; }

struct DrumInfo { const char* id; const char* name; float pan; };

// Names are short so "<name> Decay" stays within the MPC's 12 characters.
const DrumInfo kDrums[kNumDrums] = {
    {"kick",    "Kick",    0.00f}, {"snare",   "Snare",  0.05f}, {"clap",    "Clap",  -0.10f}, {"rim",     "Rim",    0.25f},
    {"chat",    "CHat",    0.30f}, {"ohat",    "OHat",   0.35f}, {"cymbal",  "Cymbal",-0.40f}, {"cowbell", "Bell",  -0.30f},
    {"ltom",    "LTom",   -0.45f}, {"mtom",    "MTom",  -0.10f}, {"htom",    "HTom",   0.30f}, {"clave",   "Clave",  0.45f},
    {"lconga",  "LConga", -0.35f}, {"hconga",  "HConga", 0.35f}, {"maracas", "Maraca", 0.55f}, {"boom",    "Boom",   0.00f},
};

const mpc::DrumPad kPadNames[kNumDrums] = {
    {"Kick", "Kick", true},        {"Snare", "Snare", true},      {"Clap", "Clap", true},       {"Rim", "Rim", true},
    {"Closed Hat", "CHat", true},  {"Open Hat", "OHat", true},    {"Cymbal", "Cymbal", true},   {"Cowbell", "Bell", true},
    {"Low Tom", "LTom", true},     {"Mid Tom", "MTom", true},     {"High Tom", "HTom", true},   {"Clave", "Clave", true},
    {"Low Conga", "LConga", true}, {"High Conga", "HConga", true}, {"Maracas", "Maraca", true}, {"Boom", "Boom", true},
};
static_assert(kNumDrums == (int)mpc::drums::kNumPads && kBoom == (int)mpc::drums::padKick2, "the voices are the standard pads, in order");

// lo * (hi/lo)^t: knob travel that feels even for times and frequencies
inline float expMap(float t, float lo, float hi) { return lo * std::pow(hi / lo, clamp(t, 0.0f, 1.0f)); }

// ---------------------------------------------------------------------------------------------
// One drum voice. One struct serves all sixteen; trigger() sets it up, process() is a switch.
// ---------------------------------------------------------------------------------------------
struct Voice
{
    int type = kKick;
    float sr = 44100.0f;
    bool active = false;
    bool is909 = false;

    float gain = 0.0f;
    float amp = 0.0f, ampK = 0.0f;         // main envelope (exponential decay)
    float amp2 = 0.0f, amp2K = 0.0f;       // second envelope: noise, tail or the cowbell's body
    float pEnv = 0.0f, pK = 0.0f;          // pitch envelope, 1 -> 0
    float click = 0.0f, clickK = 0.0f;     // attack transient
    float baseHz = 50.0f, sweep = 0.0f;    // frequency = baseHz * (1 + sweep * pEnv)
    float tone = 0.5f, drive = 1.0f, driveNorm = 1.0f;
    float attack = 1.0f, attackInc = 0.0f; // maracas' soft start
    int bursts = 0, burstTimer = 0, burstLen = 0;
    float ph[6] = {}, inc[6] = {};         // square oscillators (hats, cymbal, cowbell)
    float declick = 0.0f, declickK = 0.0f, last = 0.0f;

    WavetableSine s1, s2;
    WhiteNoise noise;
    SVF f1;
    OnePoleHP hp;
    OnePoleLP lp;

    void prepare(int t, float sampleRate, uint32_t seed)
    {
        type = t; sr = sampleRate;
        s1.setSampleRate(sr); s2.setSampleRate(sr);
        f1.setSampleRate(sr);
        noise.reseed(seed);
        declickK = coef(3.0f);
        kill();
    }

    void kill()
    {
        active = false; amp = amp2 = click = declick = last = 0.0f;
        f1.reset(); hp.reset(); lp.reset();
    }

    // Fade out in a few ms instead of cutting (the open hat when the closed hat chokes it).
    void choke()
    {
        if (!active) return;
        ampK = amp2K = coef(4.0f);
    }

    // Coefficient that falls 60 dB in `ms`: what players expect a decay knob to mean.
    float coef(float ms) const { return std::exp(-6.9078f / (std::fmax(ms, 0.5f) * 0.001f * sr)); }

    void setSquares(const float* hz, int n, float ratio)
    {
        for (int k = 0; k < n; ++k) inc[k] = clamp(hz[k] * ratio / sr, 0.0f, 0.45f);
    }

    float squares(int n)
    {
        float s = 0.0f;
        for (int k = 0; k < n; ++k)
        {
            s += ph[k] < 0.5f ? 1.0f : -1.0f;
            ph[k] += inc[k]; if (ph[k] >= 1.0f) ph[k] -= 1.0f;
        }
        return s / (float)n;
    }

    // tune: semitones; decay, toneIn, level, vel: 0..1; sweepAmt 0..1; bendMs: the kick's pitch time
    void trigger(float tune, float decay, float toneIn, float level, float velGain, bool model909,
                 float sweepAmt, float bendMs)
    {
        // Carry what was sounding into a 3 ms fade, so a retrigger never clicks.
        declick = active ? last : 0.0f;
        active = true;
        is909 = model909;
        tone = clamp(toneIn, 0.0f, 1.0f);
        gain = level * velGain;
        amp = 1.0f; amp2 = 1.0f; pEnv = 1.0f; click = 1.0f; attack = 1.0f; attackInc = 0.0f;
        sweep = 0.0f; bursts = 0;
        const float ratio = semitonesToRatio(tune);
        f1.reset(); hp.reset(); lp.reset();

        switch (type)
        {
            case kKick:
                if (!is909)
                {   // 808: a near-pure sine with a gentle drop, long and round
                    baseHz = 49.0f * ratio;
                    sweep = 1.6f * sweepAmt;
                    pK = coef(bendMs * 3.0f);
                    ampK = coef(expMap(decay, 90.0f, 2600.0f));
                    clickK = coef(5.0f);
                    lp.setCutoff(2500.0f, sr);
                }
                else
                {   // 909: a hard, fast sweep from high up, a shaped sine and a noisy beater click
                    baseHz = 53.0f * ratio;
                    sweep = 5.0f * sweepAmt;
                    pK = coef(bendMs * 1.6f);
                    ampK = coef(expMap(decay, 80.0f, 1300.0f));
                    clickK = coef(7.0f);
                    lp.setCutoff(6000.0f, sr);
                }
                hp.setCutoff(25.0f, sr);
                s1.resetPhase(0.0f);
                break;

            case kBoom:     // the long 808 sub: a sine that glides down into the note, Tone = drive
                baseHz = 44.0f * ratio;
                sweep = 0.6f;
                pK = coef(110.0f);
                ampK = coef(expMap(decay, 250.0f, 5000.0f));
                drive = 1.0f + tone * 7.0f;
                driveNorm = 1.0f / fastTanh(drive);
                s1.resetPhase(0.0f);
                break;

            case kSnare:
                if (!is909)
                {   // 808: two tuned bodies, an octave apart, and a highpassed noise "snappy"
                    baseHz = 238.0f * ratio;
                    sweep = 0.12f; pK = coef(25.0f);
                    s2.setFrequency(476.0f * ratio);
                    ampK = coef(expMap(decay, 70.0f, 400.0f));
                    amp2K = coef(expMap(decay, 90.0f, 650.0f));
                    hp.setCutoff(1800.0f, sr);
                    f1.set(9000.0f, 0.0f);
                }
                else
                {   // 909: two bodies with a pitch drop, brighter, longer noise
                    baseHz = 185.0f * ratio;
                    sweep = 0.7f; pK = coef(30.0f);
                    s2.setFrequency(331.0f * ratio);
                    ampK = coef(expMap(decay, 60.0f, 300.0f));
                    amp2K = coef(expMap(decay, 120.0f, 800.0f));
                    hp.setCutoff(600.0f, sr);
                    f1.set(7500.0f, 0.15f);
                }
                s1.resetPhase(0.0f); s2.resetPhase(0.0f);
                break;

            case kClap:
                // A few fast noise bursts, then a tail. The 909's are tighter and brighter.
                bursts = is909 ? 4 : 3;
                burstLen = (int)((is909 ? 0.008f : 0.0105f) * sr);
                burstTimer = burstLen;
                ampK = coef(is909 ? 9.0f : 12.0f);
                amp2K = coef(expMap(decay, is909 ? 70.0f : 90.0f, is909 ? 500.0f : 700.0f));
                f1.set(expMap(tone, is909 ? 900.0f : 700.0f, is909 ? 2600.0f : 2000.0f) * ratio, is909 ? 0.35f : 0.45f);
                hp.setCutoff(400.0f, sr);
                break;

            case kRim:      // two short pings, the higher one brought up by Tone
                baseHz = 455.0f * ratio;
                s2.setFrequency(1667.0f * ratio);
                s1.resetPhase(0.0f); s2.resetPhase(0.0f);
                ampK = coef(expMap(decay, 12.0f, 90.0f));
                hp.setCutoff(250.0f, sr);
                break;

            case kCHat:
            case kOHat:
            case kCymbal:
            {
                // Six detuned squares, the frequencies the 808's metal is usually described with.
                static const float metal[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
                setSquares(metal, 6, ratio);
                if (type == kCymbal)
                {
                    ampK = coef(expMap(decay, 400.0f, 4500.0f));
                    amp2K = coef(expMap(decay, 150.0f, 1200.0f));     // the bright strike fades first
                    f1.set(expMap(tone, 2600.0f, 5200.0f), 0.3f);
                    hp.setCutoff(expMap(tone, 2500.0f, 5000.0f), sr);
                }
                else
                {
                    ampK = coef(type == kCHat ? expMap(decay, 18.0f, 260.0f) : expMap(decay, 140.0f, 1800.0f));
                    f1.set(expMap(tone, 5500.0f, 9500.0f), is909 ? 0.15f : 0.3f);
                    hp.setCutoff(expMap(tone, 5000.0f, 9000.0f), sr);
                }
                break;
            }

            case kCowbell:
            {
                // Two squares a fifth-ish apart into a bandpass; a fast strike over a longer body.
                static const float bell[2] = {540.0f, 800.0f};
                setSquares(bell, 2, ratio);
                ampK = coef(18.0f);
                amp2K = coef(expMap(decay, 60.0f, 700.0f));
                f1.set(expMap(tone, 700.0f, 2800.0f) * ratio, 0.5f);
                break;
            }

            case kLTom: case kMTom: case kHTom:
            case kLConga: case kHConga:
            {
                static const float hz[] = {0, 0, 0, 0, 0, 0, 0, 0, 88.0f, 128.0f, 176.0f, 0, 190.0f, 292.0f};
                baseHz = hz[type] * ratio;
                const bool conga = type == kLConga || type == kHConga;
                sweep = conga ? 0.1f : 0.28f;
                pK = coef(conga ? 25.0f : 70.0f);
                ampK = coef(conga ? expMap(decay, 40.0f, 450.0f) : expMap(decay, 100.0f, 1400.0f));
                clickK = coef(conga ? 4.0f : 9.0f);
                lp.setCutoff(conga ? 5000.0f : 3000.0f, sr);
                s1.resetPhase(0.0f);
                break;
            }

            case kClave:    // a short high ping; Tone drives it from wood to glass
                baseHz = 2500.0f * ratio;
                s1.resetPhase(0.0f);
                ampK = coef(expMap(decay, 15.0f, 140.0f));
                drive = 1.0f + tone * 4.0f;
                driveNorm = 1.0f / fastTanh(drive);
                break;

            case kMaracas:  // highpassed noise with a soft 3 ms start
            default:
                attack = 0.0f; attackInc = 1.0f / (0.003f * sr);
                ampK = coef(expMap(decay, 25.0f, 300.0f));
                hp.setCutoff(expMap(tone, 3000.0f, 10000.0f) * clamp(ratio, 0.25f, 2.0f), sr);
                break;
        }
        s1.setFrequency(baseHz * (1.0f + sweep));
    }

    // One mono sample.
    float process()
    {
        float y = 0.0f;
        switch (type)
        {
            case kKick:
            {
                s1.setFrequency(baseHz * (1.0f + sweep * pEnv));
                const float body = s1.process();
                const float clk = click * (is909 ? lp.process(noise.process()) * 1.4f + 0.5f
                                                 : 0.8f + 0.2f * lp.process(noise.process()));
                y = (is909 ? fastTanh(body * 2.2f) : 1.35f * fastTanh(body * 1.15f)) * amp + hp.process(clk) * tone * 0.9f;
                pEnv *= pK; click *= clickK; amp *= ampK;
                if (amp < 1e-4f) active = false;
                break;
            }
            case kBoom:
            {
                s1.setFrequency(baseHz * (1.0f + sweep * pEnv));
                y = fastTanh(s1.process() * drive) * driveNorm * amp;
                pEnv *= pK; amp *= ampK;
                if (amp < 1e-4f) active = false;
                break;
            }
            case kSnare:
            {
                s1.setFrequency(baseHz * (1.0f + sweep * pEnv));
                const float body = (s1.process() * 0.65f + s2.process() * 0.35f) * amp;
                const float n = hp.process(f1.process(noise.process(), SVF::Mode::Lowpass)) * amp2;
                const float snappy = 0.15f + 1.1f * tone;
                y = body * (1.0f - 0.45f * tone) + n * snappy * (is909 ? 0.9f : 0.75f);
                if (is909) y = fastTanh(y * 1.3f);
                pEnv *= pK; amp *= ampK; amp2 *= amp2K;
                if (amp < 1e-4f && amp2 < 1e-4f) active = false;
                break;
            }
            case kClap:
            {
                const float n = hp.process(f1.process(noise.process(), SVF::Mode::Bandpass)) * 3.0f;
                if (bursts > 0)
                {
                    y = n * amp; amp *= ampK;
                    if (--burstTimer <= 0) { amp = 1.0f; burstTimer = burstLen; --bursts; }
                }
                else
                {
                    y = n * amp2; amp2 *= amp2K;
                    if (amp2 < 1e-4f) active = false;
                }
                break;
            }
            case kRim:
            {
                const float p = s1.process() * 0.7f + s2.process() * (0.15f + 0.6f * tone);
                y = hp.process(fastTanh(p * 2.5f)) * amp * 0.8f;
                amp *= ampK;
                if (amp < 1e-4f) active = false;
                break;
            }
            case kCHat:
            case kOHat:
            case kCymbal:
            {
                float m = squares(6);
                if (is909) m = 0.55f * m + 0.45f * noise.process();   // the 909's sizzle
                if (type == kCymbal)
                {
                    const float body = f1.process(m, SVF::Mode::Bandpass);
                    const float strike = hp.process(m);
                    y = (body * 1.6f * amp + strike * 0.6f * amp2);
                    amp *= ampK; amp2 *= amp2K;
                }
                else
                {
                    y = hp.process(f1.process(m, SVF::Mode::Highpass)) * amp * 1.4f;
                    amp *= ampK;
                }
                if (amp < 1e-4f) active = false;
                break;
            }
            case kCowbell:
            {
                const float b = f1.process(squares(2), SVF::Mode::Bandpass) * 2.2f;
                y = fastTanh(b) * (0.55f * amp + 0.45f * amp2);
                amp *= ampK; amp2 *= amp2K;
                if (amp2 < 1e-4f) active = false;
                break;
            }
            case kLTom: case kMTom: case kHTom:
            case kLConga: case kHConga:
            {
                s1.setFrequency(baseHz * (1.0f + sweep * pEnv));
                const float clk = lp.process(noise.process()) * click * tone * 0.8f;
                y = fastTanh(s1.process() * 1.25f) * amp + clk;
                pEnv *= pK; click *= clickK; amp *= ampK;
                if (amp < 1e-4f) active = false;
                break;
            }
            case kClave:
            {
                y = fastTanh(s1.process() * drive) * driveNorm * amp * 0.7f;
                amp *= ampK;
                if (amp < 1e-4f) active = false;
                break;
            }
            case kMaracas:
            default:
            {
                if (attack < 1.0f) attack = std::fmin(1.0f, attack + attackInc);
                y = hp.process(noise.process()) * amp * attack * 1.2f;
                amp *= ampK;
                if (amp < 1e-4f) active = false;
                break;
            }
        }
        y *= gain;
        last = y;
        if (declick != 0.0f)
        {
            y += declick;
            declick *= declickK;
            if (std::fabs(declick) < 1e-5f) declick = 0.0f;
        }
        return y;
    }
};

} // namespace

// ---------------------------------------------------------------------------------------------
class AnalogDrums : public mpc::Plugin
{
public:
    AnalogDrums() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        static const std::vector<std::string> models = {"808", "909"};

        addParam(floatParam("master", "Master", -40.0f, 6.0f, -4.0f, "dB", 1));
        addParam(floatParam("drive", "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("accent", "Accent", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam("width", "Width", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(choiceParam("kick_model", "Kick Model", models, 0));
        addParam(choiceParam("snare_model", "Snare Model", models, 0));
        addParam(choiceParam("clap_model", "Clap Model", models, 0));
        addParam(choiceParam("hat_model", "Hat Model", models, 0));
        addParam(floatParam("kick_sweep", "Kick Sweep", 0.0f, 100.0f, 40.0f, "%", 0));
        addParam(floatParam("kick_bend", "Kick Bend", 5.0f, 200.0f, 40.0f, "ms", 0, 0.5f));

        for (int d = 0; d < kNumDrums; ++d)
        {
            const std::string id = kDrums[d].id, nm = kDrums[d].name;
            addParam(floatParam((id + "_tune").c_str(),  (nm + " Tune").c_str(),  -12.0f, 12.0f, 0.0f, "st", 1));
            addParam(floatParam((id + "_decay").c_str(), (nm + " Decay").c_str(), 0.0f, 100.0f, 50.0f, "%", 0));
            addParam(floatParam((id + "_tone").c_str(),  (nm + " Tone").c_str(),  0.0f, 100.0f, 50.0f, "%", 0));
            addParam(floatParam((id + "_level").c_str(), (nm + " Level").c_str(), 0.0f, 100.0f, 80.0f, "%", 0));
        }
        if (numParams() != kNumParams) mpc::log("Analog Drums: parameter count mismatch");

        addPrograms();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        sr_ = (float)sampleRate;
        for (int d = 0; d < kNumDrums; ++d) voices_[d].prepare(d, sr_, 0x9E3779B9u * (uint32_t)(d + 1));
        master_.setTime(15.0f, sampleRate);
        master_.snap(dbToGain(get(kMaster)));
        drive_.setTime(30.0f, sampleRate);
        drive_.snap(get(kDrive) * 0.01f);
    }

    const mpc::DrumPad* drumPads() const override { return kPadNames; }

    void reset() override
    {
        for (auto& v : voices_) v.kill();
        master_.snap(dbToGain(get(kMaster)));
        drive_.snap(get(kDrive) * 0.01f);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        master_.setTarget(dbToGain(get(kMaster)));
        drive_.setTarget(get(kDrive) * 0.01f);

        const float width = get(kWidth) * 0.01f;
        for (int d = 0; d < kNumDrums; ++d) equalPowerPan(kDrums[d].pan * width, panL_[d], panR_[d]);

        int pos = 0;
        for (int e = 0; e < ctx.numMidiEvents; ++e)   // sample-accurate triggering
        {
            const mpc::MidiEvent& ev = ctx.midi[e];
            const int at = clamp(ev.sampleOffset, 0, ctx.numFrames);
            if (at > pos) { render(ctx, pos, at); pos = at; }
            handleMidi(ev);
        }
        render(ctx, pos, ctx.numFrames);

        // Drive, then Master. Drive is a tanh scaled so a hit peaking at 0.7 still peaks at 0.7:
        // peaks stay put while the tails and the body come up, which is what drive should feel like.
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        for (int i = 0; i < ctx.numFrames; ++i)
        {
            const float g = master_.process();
            const float dr = drive_.process();
            float l = L[i], r = R ? R[i] : 0.0f;
            if (dr > 0.001f)
            {
                const float pre = 1.0f + dr * 6.0f;
                const float post = 0.7f / fastTanh(0.7f * pre);
                l = fastTanh(l * pre) * post;
                r = fastTanh(r * pre) * post;
            }
            L[i] = l * g;
            if (R) R[i] = r * g;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Analog Drums";
        info.vendor       = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version      = 1020;           // 1.0.2.0
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        info.tailSamples  = 0;
        return info;
    }

    static constexpr char kUid[5] = "Gz5J";

    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (ev.isNoteOn())
        {
            // 36..51 are the 16 pads of bank A; every other note wraps onto them, so any pad bank or
            // keyboard octave plays the kit.
            const int d = mpc::drums::padOf(ev.note());
            if (d == kCHat) voices_[kOHat].choke();

            const float vel = (float)ev.velocity() / 127.0f;
            const float accent = get(kAccent) * 0.01f;
            const float velGain = (1.0f - accent) + accent * vel;

            bool model = false;
            if (d == kKick) model = getInt(kKickModel) == 1;
            else if (d == kSnare) model = getInt(kSnareModel) == 1;
            else if (d == kClap) model = getInt(kClapModel) == 1;
            else if (d == kCHat || d == kOHat || d == kCymbal) model = getInt(kHatModel) == 1;

            voices_[d].trigger(get(vp(d, kTune)), get(vp(d, kDecay)) * 0.01f, get(vp(d, kTone)) * 0.01f,
                               get(vp(d, kLevel)) * 0.01f * kVoiceTrim[d], velGain, model,
                               get(kKickSweep) * 0.01f, get(kKickBend));
        }
        else if (ev.isController() && (ev.controller() == 120 || ev.controller() == 123))
        {
            for (auto& v : voices_) v.kill();   // all sound off / all notes off
        }
        // note-offs are ignored: drums are one-shots
    }

    void render(mpc::ProcessContext& ctx, int from, int to)
    {
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        for (int d = 0; d < kNumDrums; ++d)
        {
            Voice& v = voices_[d];
            if (!v.active) continue;
            const float gl = panL_[d], gr = panR_[d];
            for (int i = from; i < to && v.active; ++i)
            {
                const float y = v.process();
                L[i] += y * gl;
                if (R) R[i] += y * gr;
            }
        }
    }

    // Built-in programs: kits made by moving a few knobs away from the defaults.
    void addPrograms()
    {
        std::vector<float> base((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) base[(size_t)i] = param(i).def;
        auto set = [](std::vector<float>& v, int d, int which, float x) { v[(size_t)vp(d, which)] = x; };

        std::vector<float> v = base;
        addProgram("808 Classic", v);

        v = base;
        v[kKickModel] = v[kSnareModel] = v[kClapModel] = v[kHatModel] = 1;
        v[kKickSweep] = 60; v[kKickBend] = 25;
        set(v, kKick, kDecay, 40); set(v, kKick, kTone, 65);
        set(v, kSnare, kTone, 60); set(v, kCHat, kDecay, 35); set(v, kOHat, kDecay, 40);
        addProgram("909 Classic", v);

        v = base;
        set(v, kKick, kDecay, 88); set(v, kKick, kTune, -2); set(v, kKick, kTone, 35);
        set(v, kBoom, kDecay, 80); set(v, kBoom, kTone, 35); set(v, kBoom, kLevel, 85);
        set(v, kCHat, kDecay, 20); set(v, kCHat, kTone, 75);
        set(v, kSnare, kTone, 70); set(v, kClap, kLevel, 85); set(v, kClap, kDecay, 40);
        addProgram("808 Trap", v);

        v = base;
        v[kKickModel] = v[kClapModel] = v[kHatModel] = 1;
        v[kDrive] = 15; v[kKickSweep] = 55; v[kKickBend] = 30;
        set(v, kKick, kDecay, 50); set(v, kKick, kTone, 60);
        set(v, kOHat, kDecay, 45); set(v, kClap, kTone, 55); set(v, kRim, kTone, 65);
        addProgram("909 House", v);

        v = base;
        v[kKickModel] = 1; v[kClapModel] = 1;
        set(v, kKick, kDecay, 55); set(v, kSnare, kTone, 55); set(v, kCHat, kDecay, 30);
        addProgram("Hybrid", v);

        v = base;
        v[kKickModel] = 1; v[kDrive] = 60; v[kWidth] = 20; v[kMaster] = -1;
        set(v, kKick, kTone, 75); set(v, kSnare, kTone, 70); set(v, kCHat, kTone, 80);
        addProgram("Crunch", v);

        v = base;
        v[kKickSweep] = 55;
        set(v, kKick, kDecay, 70); set(v, kKick, kTone, 70);
        set(v, kLTom, kTune, 3); set(v, kMTom, kTune, 3); set(v, kHTom, kTune, 3);
        set(v, kCowbell, kLevel, 90); set(v, kClave, kTone, 60);
        addProgram("Electro", v);
    }

    // Per-drum loudness trims so the defaults sit together; Level stays 0..100 % for the user.
    static constexpr float kVoiceTrim[kNumDrums] = {
        0.95f, 0.8f, 0.75f, 0.85f,
        1.5f,  1.4f,  0.45f, 0.55f,
        0.85f, 0.85f, 0.85f, 0.95f,
        0.8f,  0.8f,  0.85f, 0.9f,
    };

    float sr_ = 44100.0f;
    Voice voices_[kNumDrums];
    float panL_[kNumDrums] = {}, panR_[kNumDrums] = {};
    Smoother master_, drive_;
};

constexpr float AnalogDrums::kVoiceTrim[kNumDrums];

MPC_PLUGIN_ENTRY(AnalogDrums)
