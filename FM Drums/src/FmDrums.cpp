// FM Drums - an FM drum synth for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// Six voices, every one the same small FM machine: a carrier and two modulators (A and B), each
// with its own decay. Because the modulators fade at their own speed, the tone changes through the
// hit: a bright knock that melts into a sine, a metallic ring that dulls, a snap that turns to
// noise. Velocity can push the modulation harder (Vel FM), as FM drum machines do.
//
// SIGNAL FLOW (one voice)
//
//   Algo Stack:  B -> A -> Carrier          (deepest, most complex)
//   Algo Twin:   A -> Carrier <- B          (two colours on one carrier)
//   Algo Split:  A -> Carrier,  B heard     (B is a second sine, for bells and two-tone percs)
//   A feeds back on itself (Feedback): from a growl to noise.
//   Carrier pitch starts Sweep above Tune and falls in about a fifth of its Decay; modulators follow
//   the carrier's pitch at their Ratio. Noise (highpassed, on the carrier's envelope) for snares and hats.
//   -> Level, Pan -> kit Drive -> Master -> out 1-2
//
// CHOKE: voices given the same Choke group (1-3) cut each other off, like a closed and open hat.
//
// PADS: the 16 standard drum pads from note 36 (mpc_drums.h). Six are the voices themselves: 36 Kick (1), 37 Snare (2),
// 40 Closed Hat (5), 43 Bell (6), 45 Mid Tom (3), 47 Clave (4). The other ten are stand-ins: a voice's own settings with
// the pitch, decay and noise moved (kPads below), so they follow the voice's knobs. Each sounds on its own, without
// cutting off the voice it borrows. Any voice can still be any sound.
//
// CPU: three table sines and three multiplies of envelope per sounding voice per sample.

#include "mpc_plugin.h"
#include "mpc_drums.h"
#include "dsp/math.h"
#include "dsp/noise.h"
#include "dsp/oscillator.h"
#include "dsp/smoother.h"

#include <cmath>
#include <string>
#include <vector>

using namespace mpc::dsp;

namespace {

// Parameters. ORDER AND IDS ARE PERMANENT once anyone has a project: append, never insert.
constexpr int kNumVoices = 6;
enum Global
{
    kMaster = 0,                     // dB; parameter 0, nudged by the MPC on load: harmless
    kKitDrive,                       // % kit saturation
    kAccent,                         // % velocity -> level
    kVelFm,                          // % velocity -> modulation depth
    kKitTune,                        // st, the whole kit
    kLevel0,                         // 6 levels
    kPan0 = kLevel0 + kNumVoices,    // 6 pans
    kVoice0 = kPan0 + kNumVoices,    // 6 voices x 12
};
constexpr int kPerVoice = 12;
constexpr int kChoke0 = kVoice0 + kNumVoices * kPerVoice;   // 6 choke groups (appended in 1.0.1)
constexpr int kNumParams = kChoke0 + kNumVoices;
inline int vp(int v, int slot) { return kVoice0 + v * kPerVoice + slot; }

enum Slot { cTune, cDecay, cSweep, cNoise, aRatio, aLevel, aDecay, aFeedback, bRatio, bLevel, bDecay, bAlgo };
enum Algo { kStack = 0, kTwin, kSplit };

// What each pad plays: a voice, and for a stand-in how far its settings move. Order: mpc::drums::Pad.
struct PadSound { int voice; float tune, decay, noise; };       // semitones, times, added %
const PadSound kPads[mpc::drums::kNumPads] = {
    {0,   0, 1.0f,  0}, {1,  0, 1.0f, 0}, {1,  7, 0.8f, 30}, {3,  -7, 0.7f,  0},     // Kick, Snare, Clap, Rim
    {4,   0, 1.0f,  0}, {4,  0, 5.0f, 0}, {4, -3,  14.0f, 25}, {5, 0, 1.0f,  0},     // Closed Hat, Open Hat, Crash, Bell
    {2,  -5, 1.2f,  0}, {2,  0, 1.0f, 0}, {2,  5, 0.85f, 0}, {3,   0, 1.0f,  0},     // Low, Mid, High Tom, Perc 1
    {2,  10, 0.6f,  0}, {2, 15, 0.5f, 0}, {4,  5, 0.6f, 30}, {0,  -3, 1.5f,  0},     // Perc 2, Perc 3, Shaker, Kick 2
};
const mpc::DrumPad kPadNames[mpc::drums::kNumPads] = {
    {"Kick", "V1", true},        {"Snare", "V2", true},     {"Clap", "V2", false},     {"Rim", "V4", false},
    {"Closed Hat", "V5", true},  {"Open Hat", "V5", false}, {"Crash", "V5", false},    {"Bell", "V6", true},
    {"Low Tom", "V3", false},    {"Mid Tom", "V3", true},   {"High Tom", "V3", false}, {"Clave", "V4", true},
    {"Low Conga", "V3", false},  {"High Conga", "V3", false}, {"Shaker", "V5", false}, {"Low Kick", "V1", false},
};
using namespace mpc::drums;

struct Voice
{
    float sr = 44100.0f;
    bool active = false;
    float hz = 50.0f, sweep = 0.0f, pEnv = 0.0f, pK = 0.0f;
    float phC = 0.0f, phA = 0.0f, phB = 0.0f;
    float eC = 0.0f, kC = 0.0f, eA = 0.0f, kA = 0.0f, eB = 0.0f, kB = 0.0f;
    float iA = 0.0f, iB = 0.0f, bOut = 0.0f, fb = 0.0f, fb1 = 0.0f, fb2 = 0.0f;
    float rA = 1.0f, rB = 1.0f, noise = 0.0f, nLp = 0.0f, nK = 0.2f;
    int algo = kStack;
    float gain = 0.0f, declick = 0.0f, declickK = 0.0f, last = 0.0f;
    WhiteNoise wn;

    void prepare(float sampleRate, uint32_t seed)
    {
        sr = sampleRate;
        wn.reseed(seed);
        declickK = coef(3.0f);
        nK = 1.0f - std::exp(-6.2832f * 1800.0f / sr);   // noise highpass corner
        kill();
    }
    void kill() { active = false; declick = last = nLp = 0.0f; }
    // Cut off by another voice in the same choke group: every envelope falls 60 dB in 6 ms.
    void choke() { if (active) { const float k = coef(6.0f); kC = std::fmin(kC, k); kA = std::fmin(kA, k); kB = std::fmin(kB, k); } }
    float coef(float ms) const { return std::exp(-6.9078f / (std::fmax(ms, 0.3f) * 0.001f * sr)); }   // -60 dB in ms

    void trigger(const float* p, float kitTune, float levelGain, float fmScale)
    {
        declick = active ? last : 0.0f;
        active = true;
        hz = p[cTune] * semitonesToRatio(kitTune);
        sweep = p[cSweep] * 0.01f;
        pEnv = 1.0f; pK = coef(clamp(p[cDecay] * 0.2f, 4.0f, 150.0f));
        eC = eA = eB = 1.0f;
        kC = coef(p[cDecay]); kA = coef(p[aDecay]); kB = coef(p[bDecay]);
        const float a = clamp(p[aLevel] * 0.01f * fmScale, 0.0f, 1.0f);
        const float b = clamp(p[bLevel] * 0.01f * fmScale, 0.0f, 1.0f);
        iA = a * a * 1.6f;                 // modulation index in cycles (1.6 ~ 10 radians)
        iB = b * b * 1.6f;
        bOut = p[bLevel] * 0.01f;          // Split: B is heard at this level
        fb = p[aFeedback] * 0.01f * 0.4f;
        rA = p[aRatio]; rB = p[bRatio];
        noise = p[cNoise] * 0.01f;
        algo = clamp((int)p[bAlgo], 0, 2);
        phC = phA = phB = fb1 = fb2 = 0.0f;
        gain = levelGain;
    }

    float process()
    {
        const float inc = clamp(hz * (1.0f + sweep * 8.0f * pEnv) / sr, 0.0f, 0.45f);
        pEnv *= pK;

        const float b = WavetableSine::lookup(phB) * eB;
        const float a = WavetableSine::lookup(phA + fb * (fb1 + fb2) * 0.5f + (algo == kStack ? iB * b : 0.0f)) * eA;
        fb2 = fb1; fb1 = a;
        const float c = WavetableSine::lookup(phC + iA * a + (algo == kTwin ? iB * b : 0.0f)) * eC;

        float y = algo == kSplit ? c * (1.0f - 0.4f * bOut) + b * bOut * 0.8f : c;
        if (noise > 0.0f)
        {
            const float n = wn.process();
            nLp += nK * (n - nLp);
            y = y * (1.0f - 0.5f * noise) + (n - nLp) * noise * eC;
        }

        phC += inc;      phC -= std::floor(phC);
        phA += inc * rA; phA -= std::floor(phA);
        phB += inc * rB; phB -= std::floor(phB);
        eC *= kC; eA *= kA; eB *= kB;
        if (eC < 1e-4f && (algo != kSplit || eB < 1e-4f)) active = false;

        y *= gain;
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

class FmDrums : public mpc::Plugin
{
public:
    FmDrums() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam("master", "Master", -40.0f, 6.0f, -9.0f, "dB", 1));
        addParam(floatParam("kit_drive", "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("accent", "Accent", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam("vel_fm", "Vel FM", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam("kit_tune", "Kit Tune", -12.0f, 12.0f, 0.0f, "st", 1));
        for (int v = 0; v < kNumVoices; ++v)
            addParam(floatParam(id(v, "level").c_str(), name(v, "Level").c_str(), 0.0f, 100.0f, 80.0f, "%", 0));
        static const float pans[kNumVoices] = {0.0f, 5.0f, -25.0f, 30.0f, 35.0f, -30.0f};
        for (int v = 0; v < kNumVoices; ++v)
            addParam(floatParam(id(v, "pan").c_str(), name(v, "Pan").c_str(), -100.0f, 100.0f, pans[v], "%", 0));

        //          tune   dec  swp noi  A rat  lvl  dec  fb  B rat  lvl  dec   algo
        addVoice(0,   50, 450, 45,  0,  1.0f, 35,  60,  0,  2.0f, 10,  30, kStack);   // kick
        addVoice(1,  185, 170, 15, 55,  1.6f, 45,  60, 10,  3.2f, 20,  40, kTwin);    // snare
        addVoice(2,  110, 350, 25,  0,  1.5f, 30, 120,  0,  1.0f,  0,  50, kStack);   // tom
        addVoice(3, 1150,  60,  0,  0,  2.76f,30,  30,  0,  5.4f, 15,  20, kStack);   // clave
        addVoice(4,  900,  70,  0, 25,  1.41f,85,  80, 40,  2.73f,70,  70, kTwin);    // hat
        addVoice(5,  520, 900,  0,  0,  3.5f, 40, 400,  0,  1.4f, 50,1200, kSplit);   // bell

        // Choke: voices in the same group cut each other off (an open hat closed by the closed hat).
        for (int v = 0; v < kNumVoices; ++v)
            addParam(choiceParam(id(v, "choke").c_str(), name(v, "Choke").c_str(), {"Off", "1", "2", "3"}, 0));

        if (numParams() != kNumParams) mpc::log("FM Drums: parameter count mismatch");
        addPrograms();
    }

    void prepare(double sampleRate, int) override
    {
        for (int p = 0; p < kNumPads; ++p)
            voices_[p].prepare((float)sampleRate, 0x9E3779B9u * (uint32_t)(kPads[p].voice + 7 + (kPadNames[p].own ? 0 : 16 * (p + 1))));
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
        info.name         = "FM Drums";
        info.vendor       = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version      = 1100;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        info.tailSamples  = 0;
        return info;
    }
    static constexpr char kUid[5] = "GcAS";

    static std::string id(int v, const char* s) { return "v" + std::to_string(v + 1) + "_" + s; }
    static std::string name(int v, const char* s) { return "V" + std::to_string(v + 1) + " " + s; }

    void addVoice(int v, float tune, float dec, float sweep, float noise, float ra, float la, float da, float fb,
                  float rb, float lb, float db, int algo)
    {
        using namespace mpc;
        addParam(floatParam(id(v, "tune").c_str(),   name(v, "Tune").c_str(), 20.0f, 8000.0f, tune, "Hz", 0, 0.3f));
        addParam(floatParam(id(v, "decay").c_str(),  name(v, "Decay").c_str(), 5.0f, 4000.0f, dec, "ms", 0, 0.35f));
        addParam(floatParam(id(v, "sweep").c_str(),  name(v, "Sweep").c_str(), 0.0f, 100.0f, sweep, "%", 0));
        addParam(floatParam(id(v, "noise").c_str(),  name(v, "Noise").c_str(), 0.0f, 100.0f, noise, "%", 0));
        addParam(floatParam(id(v, "a_ratio").c_str(), name(v, "A Ratio").c_str(), 0.25f, 16.0f, ra, "x", 2, 0.5f));
        addParam(floatParam(id(v, "a_level").c_str(), name(v, "A Level").c_str(), 0.0f, 100.0f, la, "%", 0));
        addParam(floatParam(id(v, "a_decay").c_str(), name(v, "A Decay").c_str(), 1.0f, 4000.0f, da, "ms", 0, 0.35f));
        addParam(floatParam(id(v, "a_fb").c_str(),    name(v, "Feedback").c_str(), 0.0f, 100.0f, fb, "%", 0));
        addParam(floatParam(id(v, "b_ratio").c_str(), name(v, "B Ratio").c_str(), 0.25f, 16.0f, rb, "x", 2, 0.5f));
        addParam(floatParam(id(v, "b_level").c_str(), name(v, "B Level").c_str(), 0.0f, 100.0f, lb, "%", 0));
        addParam(floatParam(id(v, "b_decay").c_str(), name(v, "B Decay").c_str(), 1.0f, 4000.0f, db, "ms", 0, 0.35f));
        addParam(choiceParam(id(v, "algo").c_str(),   name(v, "Algo").c_str(), {"Stack", "Twin", "Split"}, algo));
    }

    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (ev.isNoteOn())
        {
            const int pad = padOf(ev.note()), v = kPads[pad].voice;
            float p[kPerVoice];
            for (int s = 0; s < kPerVoice; ++s) p[s] = get(vp(v, s));
            const PadSound& ps = kPads[pad];
            for (int s : {(int)cDecay, (int)aDecay, (int)bDecay}) p[s] = clamp(p[s] * ps.decay, 1.0f, 4000.0f);
            p[cNoise] = clamp(p[cNoise] + ps.noise, 0.0f, 100.0f);
            const int group = getInt(kChoke0 + v);
            if (group > 0)
                for (int w = 0; w < kNumPads; ++w)
                    if (w != pad && getInt(kChoke0 + kPads[w].voice) == group) voices_[w].choke();
            if (pad == padClosedHat) voices_[padOpenHat].choke();
            if (pad == padOpenHat) voices_[padClosedHat].choke();
            const float vel = (float)ev.velocity() / 127.0f;
            const float acc = get(kAccent) * 0.01f, vf = get(kVelFm) * 0.01f;
            voices_[pad].trigger(p, get(kKitTune) + ps.tune, get(kLevel0 + v) * 0.01f * kTrim[v] * (pad == padCrash ? 0.65f : 1.0f) * ((1.0f - acc) + acc * vel),
                               (1.0f - vf) + vf * vel * 1.25f);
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
            for (int i = from; i < to && vc.active; ++i)
            {
                const float y = vc.process();
                L[i] += y * panL_[v];
                if (R) R[i] += y * panR_[v];
            }
        }
    }

    void addPrograms()
    {
        std::vector<float> base((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) base[(size_t)i] = param(i).def;
        auto S = [](std::vector<float>& x, int v, int slot, float val) { x[(size_t)vp(v, slot)] = val; };

        std::vector<float> x = base;
        addProgram("Init Kit", x);

        x = base;   // long sine kick, dark snare, deep toms
        S(x, 0, cDecay, 900); S(x, 0, cSweep, 30); S(x, 0, aLevel, 15); S(x, 0, cTune, 45);
        S(x, 1, aLevel, 25); S(x, 1, cNoise, 40); S(x, 2, cTune, 80); S(x, 2, cDecay, 600);
        S(x, 3, cTune, 300); S(x, 3, aRatio, 1.0f); S(x, 3, cDecay, 250); S(x, 3, cSweep, 30);   // low tom
        addProgram("Deep", x);

        x = base;   // inharmonic, ringing, bright
        S(x, 0, aRatio, 1.41f); S(x, 0, aLevel, 55); S(x, 0, aFeedback, 20);
        S(x, 2, aRatio, 2.41f); S(x, 2, aLevel, 60); S(x, 2, cDecay, 500);
        S(x, 3, cTune, 700); S(x, 3, aRatio, 3.73f); S(x, 3, aLevel, 70); S(x, 3, cDecay, 400);
        S(x, 4, cDecay, 350); S(x, 4, aLevel, 100); S(x, 4, bLevel, 90);
        S(x, 5, aRatio, 7.1f); S(x, 5, bRatio, 2.76f); S(x, 5, cDecay, 2000); S(x, 5, bDecay, 2500);
        x[kChoke0 + 4] = 1; x[kChoke0 + 5] = 1;   // the ringing voice 6 is cut by the hat
        addProgram("Metal", x);

        x = base;   // woody knocks and marimba
        S(x, 0, cDecay, 250); S(x, 0, aRatio, 4.0f); S(x, 0, aLevel, 40); S(x, 0, aDecay, 15);
        S(x, 1, cNoise, 20); S(x, 1, aRatio, 3.0f); S(x, 1, aDecay, 20);
        S(x, 2, cTune, 220); S(x, 2, aRatio, 4.0f); S(x, 2, aLevel, 45); S(x, 2, aDecay, 25); S(x, 2, cSweep, 5);
        S(x, 3, cTune, 1700); S(x, 3, cDecay, 40);
        S(x, 5, cTune, 440); S(x, 5, aRatio, 4.0f); S(x, 5, aDecay, 60); S(x, 5, bRatio, 10.0f); S(x, 5, bLevel, 15);
        S(x, 5, bDecay, 40); S(x, 5, cDecay, 700);
        addProgram("Wood", x);

        x = base;   // feedback grit and zaps
        for (int v = 0; v < kNumVoices; ++v) S(x, v, aFeedback, 60);
        S(x, 0, cSweep, 80); S(x, 0, aLevel, 60); S(x, 1, cNoise, 70);
        S(x, 2, cSweep, 90); S(x, 2, cDecay, 200); S(x, 2, aLevel, 70);
        x[kKitDrive] = 40; x[kMaster] = -5;
        addProgram("Broken", x);
    }

    static constexpr float kTrim[kNumVoices] = {1.5f, 1.3f, 1.0f, 1.1f, 1.0f, 0.6f};

    Voice voices_[kNumPads];                    // one per pad: a stand-in never cuts off the voice it borrows
    float panL_[kNumVoices] = {}, panR_[kNumVoices] = {};
    Smoother master_, drive_;
};

constexpr float FmDrums::kTrim[kNumVoices];

MPC_PLUGIN_ENTRY(FmDrums)
