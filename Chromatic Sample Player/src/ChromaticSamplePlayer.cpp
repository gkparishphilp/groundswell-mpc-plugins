// Chromatic Sample Player - plays recordings up and down the keyboard, by Groundswell, for the MPC and grovr.
//
// SPDX-License-Identifier: MIT
//
// Each of 16 voices:
//
//   zone nearest the note -> Start / End / Reverse -> Loop (with a crossfade) -> Filter and its envelope
//      -> amp envelope, Velocity -> Pan, Spread --+
//                                                 +--> Lo-Fi -> Chorus -> Delay -> Reverb -> Master
//
// SOUNDS  On the MPC a sound is a numbered folder of WAV files in Content/Sounds, each file named with the note it was
//         recorded at ("01 Tine Keys/Tine C3.wav"). In a web host the samples come through loadSample(): slot = root note,
//         and slot 128 + root = that note's loop points (see there). SampleSet.h has the details.
// LOOP    Auto uses the loop points in the file, or a stretch the loader found by itself. Set uses the two knobs. Loop Fade
//         is how much of the loop is crossfaded (in Auto never more than 40 ms, the stretch known to match).
// MOD     Four slots, each a source, a destination and an amount from -100 to 100 %. A slot adds to its knob and never moves
//         it. Envelopes, Velocity, Key and Random belong to each voice; at the shared destinations (Lo-Fi, the effects and
//         the LFO rates) the newest voice counts.
//
// Files are read when the plugin opens and by a background thread, never by the audio thread. Envelopes, pitch, LFOs and
// filter coefficients are worked out every 8 samples (kTick).

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/noise.h"
#include "dsp/tempo.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "SampleSet.h"
#include "PlayerFx.h"
#if !defined(CSP_NO_FILES)
  #include <chrono>
  #include <thread>
#endif

namespace player {

using namespace mpc::dsp;

// ---------------------------------------------------------------------------------------------------
// Parameters. ORDER AND IDS ARE PERMANENT once anyone has a project: append, never insert.
// ---------------------------------------------------------------------------------------------------
enum ParamIndex
{
    pMaster = 0,                                    // dB; parameter 0, nudged by the MPC on load: harmless
    pSound,                                         // 1..32: the Content/Sounds folder whose name starts with this number
    pStart, pEnd, pReverse,
    pLoop, pLoopStart, pLoopEnd, pLoopFade,
    pTune, pFine, pDrift,
    pTrigger, pVoices, pGlide, pBend,
    pVelocity, pVelStart, pWheelVib, pPan, pSpread,
    pFilter, pCutoff, pReso, pDrive, pEnvAmt, pKeyTrack, pVelCut,
    pFA, pFD, pFS, pFR,
    pAA, pAD, pAS, pAR,
    pLoFi, pChorus, pReverb, pRevSize, pDelay, pDelayTime, pDelayFb,
    pLfoRate, pLfoSync, pLfoShape, pLfoRetrig, pLfo2Rate, pLfo2Sync, pLfo2Shape, pLfo2Retrig,
    pSrc1, pDst1, pAmt1, pSrc2, pDst2, pAmt2, pSrc3, pDst3, pAmt3, pSrc4, pDst4, pAmt4,
    kNumParams
};

constexpr int kTick = 8, kSlots = 4, kPoly = 16, kNumSounds = 32;

// These are positions in the choice lists, so they are as permanent as the parameters.
enum LoopMode { kLoopOff = 0, kLoopAuto, kLoopSet };
enum VoiceMode { kPolyMode = 0, kMonoMode, kLegatoMode };
enum FilterType { k12dB = 0, kLadder, kAcid, kGrowl };
enum ModSource { sOff = 0, sLfo1, sLfo2, sFiltEnv, sAmpEnv, sVelocity, sKey, sRandom, sWheel, sPressure, kNumSources };
enum ModDest { dOff = 0, dPitch, dCutoff, dReso, dDrive, dEnvAmt, dLevel, dPan, dStart, dLoFi, dChorus, dDelay, dReverb, dLfo1Rate, dLfo2Rate, kNumDests };

struct Lfo
{
    float phase = 0.0f, hold = 0.0f, inc = 0.0f, out = 0.0f;
    Xorshift32 rng;
    explicit Lfo(uint32_t seed) : rng(seed) {}
    void reset() { phase = hold = out = 0.0f; }
    void restart() { phase = 0.0f; hold = rng.nextBipolar(); }
    void lockTo(float ph) { if (ph < phase - 0.5f) hold = rng.nextBipolar(); phase = ph; }
    void tick(int shape)
    {
        phase += inc;
        if (phase >= 1.0f) { phase -= std::floor(phase); hold = rng.nextBipolar(); }
        const float p = phase;
        float l;
        switch (shape)
        {
            case 0:  l = fastSin01(p); break;
            case 1:  l = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p; break;
            case 2:  l = 1.0f - 2.0f * p; break;
            case 3:  l = p < 0.5f ? 1.0f : -1.0f; break;
            default: l = hold; break;
        }
        out += 0.15f * (l - out);                                         // takes the click off the jumps
    }
};

struct EnvRates
{
    float a = 1.0f, d = 0.01f, s = 0.0f, r = 0.1f; bool snap = false;
    void set(float aMs, float dMs, float sus, float rMs, float rate)
    {
        snap = aMs < 0.5f;                                                // the recording's own attack, untouched
        a = rateOf(aMs, 1.4663f, rate); d = rateOf(dMs, 4.6f, rate); r = rateOf(rMs, 4.6f, rate); s = sus;
    }
    // The one-pole step that covers `span` time constants in ms.
    static float rateOf(float ms, float span, float rate) { return 1.0f - std::exp(-span / std::fmax(1.0f, ms * 0.001f * rate)); }
};
struct Env                                          // attack / decay / sustain / release, one step per tick
{
    enum Stage { Idle, Attack, Decay, Release } stage = Idle;
    float level = 0.0f;
    void on(const EnvRates& e) { level = e.snap ? 1.0f : 0.0f; stage = e.snap ? Decay : Attack; }
    void off() { if (stage != Idle) stage = Release; }
    void kill() { stage = Idle; level = 0.0f; }
    void tick(const EnvRates& e)
    {
        switch (stage)
        {
            case Idle: break;
            case Attack:  level += e.a * (1.3f - level); if (level >= 1.0f) { level = 1.0f; stage = Decay; } break;
            case Decay:   level += e.d * (e.s - level); if (e.s < 0.0001f && level < 0.0002f) kill(); break;
            case Release: level -= e.r * level; if (level < 0.0002f) kill(); break;
        }
    }
};

struct Ramp                                         // a value ramped across one tick
{
    float v = 0.0f, d = 0.0f;
    void to(float target) { d = (target - v) * (1.0f / (float)kTick); }
    float next() { v += d; return v; }
    void snap(float x) { v = x; d = 0.0f; }
};

// The state variable filter from dsp/svf.h, low-pass only, one set of coefficients for both sides.
struct StereoSvf
{
    float a1 = 1, a2 = 0, a3 = 0, s1[2] = {}, s2[2] = {};
    void set(float g, float reso)
    {
        a1 = 1.0f / (1.0f + g * (g + 2.0f - 1.98f * reso)); a2 = g * a1; a3 = g * a2;
    }
    void settle(int c, float x) { s1[c] = 0.0f; s2[c] = x; }               // as if x had been going through for ever
    float lp(int c, float x)
    {
        const float v3 = x - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
        s1[c] = 2.0f * v1 - s1[c]; s2[c] = 2.0f * v2 - s2[c];
        return v2;
    }
};

struct Voice
{
    // What it plays. Positions count frames from where the note starts, in the direction it plays.
    const Zone* zone = nullptr;
    double fileLoopS = 0, fileLoopE = 0;            // this zone's Auto loop, in the recording's own frames
    double pos = 0, inc = 0, length = 0;
    double origin = 0, dir = 1;                     // frame = origin + dir * pos
    double before = 0;                              // frames that exist before position 0
    bool loop = false;
    float fileMatch = 1, match = 1;
    double loopS = 0, loopE = 0, fade = 0, endFade = 1;
    int level = 0;

    int note = -1;
    uint32_t age = 0;
    bool active = false, begins = false;
    bool held = false, down = false;                // held: not released yet; down: the key itself
    float pitch = 60, target = 60, vel = 1, velGain = 1, random = 0, drift = 0, side = 1;
    Env amp, filt;
    Ramp gl, gr;
    StereoSvf f1, f2;
    bool filtering = false, settle = false, jump = false;
    int type = k12dB;
    float pre = 1, post = 1;
    float srcL = 0, srcR = 0, resL = 0, resR = 0, outL = 0, outR = 0;

    static float hermite(const int16_t* p, float f)
    {
        const float a = p[-1], b = p[0], c = p[1], d = p[2];
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }
    void read(double q, float& l, float& r) const
    {
        static const double scale[kLevels] = {1.0, 0.5, 0.25, 0.125};
        double x = origin + dir * q;
        x = (x < 0.0 ? 0.0 : x > (double)(zone->frames - 1) ? (double)(zone->frames - 1) : x) * scale[level];
        const int i = (int)x; const float f = (float)(x - (double)i);
        l = hermite(zone->at(0, level) + i, f) * zone->scale;
        r = zone->channels > 1 ? hermite(zone->at(1, level) + i, f) * zone->scale : l;
    }
    // Adds up to kTick samples to L and R. `resK` is how fast a jump in the recording is smoothed over.
    void render(float* L, float* R, int n, float resK)
    {
        const bool stereo = zone->channels > 1;
        for (int i = 0; i < n; ++i)
        {
            float l = 0, r = 0;
            if (pos < length)
            {
                read(pos, l, r);
                if (loop)
                {
                    const double into = pos - (loopE - fade);
                    if (into > 0.0 && fade > 0.0)
                    {
                        float l2, r2;
                        read(pos - (loopE - loopS), l2, r2);
                        float t = std::fmin(1.0f, (float)(into / fade)), u = 1.0f - t;
                        const float even = 1.0f / std::sqrt(t * t + u * u + 2.0f * t * u * match);   // the same loudness all the way across
                        t *= even; u *= even;
                        l = u * l + t * l2; r = u * r + t * r2;
                    }
                }
                else if (length - pos < endFade) { const float g = (float)((length - pos) / endFade); l *= g; r *= g; }
            }
            if (jump) { resL = srcL - l; resR = srcR - r; jump = false; }
            l += resL; r += resR; resL *= resK; resR *= resK;
            srcL = l; srcR = r;
            pos += inc;
            if (loop && pos >= loopE) { pos -= loopE - loopS; if (pos >= loopE) pos = loopS; }

            if (filtering)
            {
                if (settle) { f1.settle(0, l); f1.settle(1, r); f2.settle(0, l); f2.settle(1, r); settle = false; }
                l = filter(0, l); r = stereo ? filter(1, r) : l;
            }
            outL = l * gl.next(); outR = r * gr.next();
            L[i] += outL; R[i] += outR;
        }
        if (!loop && pos >= length) { active = false; outL = outR = 0; }      // the end is already faded out
        else if (amp.stage == Env::Idle && std::fabs(gl.v) + std::fabs(gr.v) < 1.0e-4f) active = false;
    }
    // Four characters, the same as Analog Synth's: 12 dB (gentle), Ladder (24 dB, the resonance shared between two stages),
    // Acid (24 dB, all of it on one stage, then driven), Growl (driven into the resonance).
    float filter(int c, float x)
    {
        if (type == kAcid) { x = f2.lp(c, f1.lp(c, x)); return pre > 1.001f ? fastTanh(x * pre) * post : x; }
        if (pre > 1.001f) x = fastTanh(x * pre) * post;
        x = f1.lp(c, x);
        return type == k12dB ? x : f2.lp(c, x);
    }
    void setFilter(int newType, float hz, float reso, float drive, float sr)
    {
        if (type != newType) { type = newType; settle = true; }
        const float g = std::tan(kPi * std::fmin(hz, 0.45f * sr) / sr);
        switch (type)
        {
            case k12dB:   f1.set(g, reso); pre = 1.0f + 9.0f * drive; break;
            case kLadder: f1.set(g, 0.62f * reso); f2.set(g, 0.62f * reso); pre = 1.0f + 9.0f * drive; break;
            case kAcid:   f1.set(g, 0.99f * reso); f2.set(g, 0.0f); pre = 1.0f + 11.0f * drive; break;
            default:      f1.set(g, 0.8f * reso); f2.set(g, 0.45f * reso); pre = 1.0f + 6.0f * drive + 5.0f * reso; break;
        }
        post = pre > 1.001f ? std::pow(pre, -0.4f) / fastTanh(pre) : 1.0f;    // about as loud driven as not
    }
};

// ---------------------------------------------------------------------------------------------------
class ChromaticSamplePlayer : public mpc::Plugin
{
public:
    ChromaticSamplePlayer() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam ("master",    "Master", -40.0f, 6.0f, -3.0f, "dB", 1));
        addParam(intParam   ("sound",     "Sound", 1, kNumSounds, 1));
        addParam(floatParam ("start",     "Start", 0.0f, 100.0f, 0.0f, "%", 1));
        addParam(floatParam ("end",       "End", 0.0f, 100.0f, 100.0f, "%", 1));
        addParam(boolParam  ("reverse",   "Reverse", false));
        addParam(choiceParam("loop",      "Loop", {"Off", "Auto", "Set"}, kLoopOff));
        addParam(floatParam ("loopstart", "Loop Start", 0.0f, 100.0f, 40.0f, "%", 1));
        addParam(floatParam ("loopend",   "Loop End", 0.0f, 100.0f, 80.0f, "%", 1));
        addParam(floatParam ("loopfade",  "Loop Fade", 0.0f, 100.0f, 40.0f, "%", 0));
        addParam(floatParam ("tune",      "Tune", -24.0f, 24.0f, 0.0f, "st", 0));
        addParam(floatParam ("fine",      "Fine", -100.0f, 100.0f, 0.0f, "ct", 0));
        addParam(floatParam ("drift",     "Drift", 0.0f, 50.0f, 0.0f, "ct", 0));                 // each note a little out of tune

        addParam(choiceParam("trigger",   "Trigger", {"Gate", "One-Shot"}, 0));
        addParam(choiceParam("voices",    "Voices", {"Poly", "Mono", "Legato"}, kPolyMode));
        addParam(floatParam ("glide",     "Glide", 0.0f, 2000.0f, 0.0f, "ms", 0, 0.4f));
        addParam(intParam   ("bend",      "Bend Range", 0, 24, 2, "st"));
        addParam(floatParam ("velocity",  "Velocity", 0.0f, 100.0f, 70.0f, "%", 0));             // how much it changes the level
        addParam(floatParam ("velstart",  "Vel>Start", 0.0f, 200.0f, 0.0f, "ms", 0));            // soft notes skip this much of the attack
        addParam(floatParam ("wheelvib",  "Wheel Vibr", 0.0f, 100.0f, 30.0f, "ct", 0));
        addParam(floatParam ("pan",       "Pan", -100.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("spread",    "Spread", 0.0f, 100.0f, 0.0f, "%", 0));                // notes alternate left and right

        addParam(choiceParam("filter",    "Filter", {"12 dB", "Ladder", "Acid", "Growl"}, k12dB));
        addParam(logParam   ("cutoff",    "Cutoff", 30.0f, 18000.0f, 18000.0f, "Hz", 0));
        addParam(floatParam ("reso",      "Resonance", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("drive",     "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("envamt",    "Env Amount", -100.0f, 100.0f, 0.0f, "%", 0));         // 100 % = 6 octaves
        addParam(floatParam ("keytrack",  "Key Track", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("velcut",    "Vel>Cutoff", 0.0f, 100.0f, 0.0f, "%", 0));            // soft notes up to 4 octaves darker
        addParam(floatParam ("fa",        "Filt Attack", 0.0f, 5000.0f, 0.0f, "ms", 0, 0.35f));
        addParam(logParam   ("fd",        "Filt Decay", 10.0f, 10000.0f, 400.0f, "ms", 0));
        addParam(floatParam ("fs",        "Filt Sustain", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam   ("fr",        "Filt Release", 5.0f, 10000.0f, 300.0f, "ms", 0));
        addParam(floatParam ("aa",        "Amp Attack", 0.0f, 5000.0f, 0.0f, "ms", 0, 0.35f));
        addParam(logParam   ("ad",        "Amp Decay", 10.0f, 10000.0f, 1500.0f, "ms", 0));
        addParam(floatParam ("as",        "Amp Sustain", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(logParam   ("ar",        "Amp Release", 5.0f, 10000.0f, 250.0f, "ms", 0));

        addParam(floatParam ("lofi",      "Lo-Fi", 0.0f, 100.0f, 0.0f, "%", 0));                 // an old sampler: fewer bits, slower clock
        addParam(floatParam ("chorus",    "Chorus", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("reverb",    "Reverb", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("revsize",   "Reverb Size", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam ("delay",     "Delay", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("delaytime", "Delay Time", divisionNames(), 9));                    // dotted eighth
        addParam(floatParam ("delayfb",   "Delay Fdbk", 0.0f, 90.0f, 40.0f, "%", 0));

        const std::vector<std::string> shapes = {"Sine", "Triangle", "Saw", "Square", "Random"};
        addParam(floatParam ("lforate",   "LFO Rate", 0.0f, 100.0f, 56.25f, "", 0));             // 1/8; text from formatValue
        addParam(boolParam  ("lfosync",   "LFO Sync", true));
        addParam(choiceParam("lfoshape",  "LFO Shape", shapes, 0));
        addParam(boolParam  ("lforetrig", "LFO Retrig", false));                                 // restart on the first key down
        addParam(floatParam ("lfo2rate",  "LFO2 Rate", 0.0f, 100.0f, 6.25f, "", 0));             // one bar
        addParam(boolParam  ("lfo2sync",  "LFO2 Sync", true));
        addParam(choiceParam("lfo2shape", "LFO2 Shape", shapes, 1));
        addParam(boolParam  ("lfo2retrig", "LFO2 Retrig", false));
        const std::vector<std::string> sources = {"Off", "LFO 1", "LFO 2", "Filt Env", "Amp Env", "Velocity", "Key", "Random", "Mod Wheel", "Aftertouch"};
        const std::vector<std::string> dests = {"Off", "Pitch", "Cutoff", "Resonance", "Drive", "Env Amount", "Level", "Pan", "Start", "Lo-Fi",
                                                "Chorus", "Delay", "Reverb", "LFO 1 Rate", "LFO 2 Rate"};
        for (int i = 1; i <= kSlots; ++i)
        {
            const std::string n = std::to_string(i);
            addParam(choiceParam(("src" + n).c_str(), ("Src " + n).c_str(), sources, 0));
            addParam(choiceParam(("dst" + n).c_str(), ("Dst " + n).c_str(), dests, 0));
            addParam(floatParam (("amt" + n).c_str(), ("Amt " + n).c_str(), -100.0f, 100.0f, 0.0f, "%", 0));
        }
        if (numParams() != kNumParams) mpc::log("Chromatic Sample Player: parameter count mismatch (%d, expected %d)", numParams(), (int)kNumParams);
        addPrograms();

        current_ = loadSound(1);
        loaded_.store(1);
#if !defined(CSP_NO_FILES)
        // The Sound knob shows the folder's name. Read once here; folders added later show as numbers.
        for (const std::string& f : listFolder(soundsFolder(), true))
        {
            const int n = std::atoi(f.c_str());
            if (!std::isdigit((unsigned char)f[0]) || n < 1 || n > kNumSounds || !names_[n].empty()) continue;
            size_t i = 0;
            while (i < f.size() && (std::isdigit((unsigned char)f[i]) || f[i] == ' ' || f[i] == '-' || f[i] == '_')) ++i;
            names_[n] = std::to_string(n) + (i < f.size() ? " " + f.substr(i) : "");
        }
        worker_ = std::thread([this] { workerLoop(); });
#endif
    }

    ~ChromaticSamplePlayer() override
    {
#if !defined(CSP_NO_FILES)
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
#endif
        delete pending_.exchange(nullptr);
        delete retired_.exchange(nullptr);
        delete current_;
    }

    // ----- samples from the host (docs/host-samples.md) -------------------------------------------------
    //   slot 0..127     the recording whose root is that MIDI note; numFrames 0 takes it away
    //   slot 128..255   loop points for root (slot - 128): one channel of two values, the loop's start and end as fractions
    //                   0..1 of the recording; two zeros: this one does not loop. numFrames 0 goes back to the loop found
    //                   automatically. May come before its audio.
    // Off the audio thread. Copies, then publishes a new Sound that process() swaps in; untouched zones are shared, so notes
    // playing on them carry on.
    bool loadSample(int slot, const float* const* ch, int numChannels, size_t numFrames, double sampleRate) override
    {
        if (slot < 0 || slot > 255 || (numFrames > 0 && (!ch || numChannels < 1 || !ch[0]))) return false;
        std::lock_guard<std::mutex> lock(loaderMutex_);
        delete retired_.exchange(nullptr);                                  // process() is done with it
        const int root = slot & 127;
        if (slot >= 128)
        {
            if (numFrames == 0) hostLoops_.erase(root);
            else
            {
                const bool none = numFrames >= 2 && ch[0][0] == 0.0f && ch[0][1] == 0.0f;
                if (!none && (numFrames < 2 || !(ch[0][0] >= 0.0f) || !(ch[0][1] <= 1.0f) || !(ch[0][1] > ch[0][0]))) return false;
                hostLoops_[root] = {ch[0][0], ch[0][1]};
            }
            if (hostZones_.count(root) == 0) return true;                   // waits for its audio
        }
        else if (numFrames == 0) hostZones_.erase(root);
        else
        {
            auto z = makeZone(ch, numChannels, numFrames, sampleRate, root);
            if (!z) return false;
            size_t total = z->samples();
            for (const auto& h : hostZones_) if (h.first != root) total += h.second->samples();
            if (total > kMaxSamples) return false;
            findLoop(*z);
            hostZones_[root] = z;
        }
        hostMode_.store(true);
        Sound* s = new Sound();
        s->number = kHostSound;
        for (const auto& h : hostZones_)
        {
            const Zone& z = *h.second;
            Entry e{h.second, z.loopStart, z.loopEnd, z.match};
            const auto l = hostLoops_.find(h.first);
            if (l != hostLoops_.end()) { e.loopStart = l->second.first * (double)z.frames; e.loopEnd = l->second.second * (double)z.frames; e.match = kMatchGuess; }
            s->zones.push_back(e);
        }
        delete pending_.exchange(s);                                        // an unswapped older set is superseded
        return true;
    }

    // Projects open through here on the UI thread: load the project's sound now, so it plays from the first note.
    void saveExtraState(std::vector<uint8_t>& out) override { out.push_back(1); out.push_back((uint8_t)clamp(getInt(pSound), 1, kNumSounds)); }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (size < 2 || data[0] != 1 || hostMode_.load()) return;
        const int want = clamp((int)data[1], 1, kNumSounds);
        std::lock_guard<std::mutex> lock(loaderMutex_);
        Sound* s = loadSound(want);
        loaded_.store(want);
        delete pending_.exchange(s);
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char b[24];
        if (index == pLfoRate || index == pLfo2Rate)
        {
            if (getBool(index == pLfoRate ? pLfoSync : pLfo2Sync)) { out = divisionName(lfoDivision(plain)); return true; }
            const float hz = lfoHz(plain);
            std::snprintf(b, sizeof b, hz < 1.0f ? "%.2f Hz" : "%.1f Hz", (double)hz);
            out = b; return true;
        }
        if (index == pSound)
        {
            if (hostMode_.load()) { out = "Host"; return true; }
            const int n = clamp((int)std::lround(plain), 1, kNumSounds);
            out = names_[n].empty() ? std::to_string(n) + " (empty)" : names_[n];
            return true;
        }
        return false;
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate; tickRate_ = sr_ / (float)kTick;
        resK_ = std::exp(-6.9078f / (0.004f * sr_));
        chorus_.prepare(sr_); delay_.prepare(sr_); reverb_.prepare(sr_);
        {
            // Not the audio thread: load the selected sound now.
            std::lock_guard<std::mutex> lock(loaderMutex_);
            const int want = clamp(getInt(pSound), 1, kNumSounds);
            if (!hostMode_.load() && (current_ == nullptr || current_->number != want))
            {
                stopAll();
                Sound* s = loadSound(want);
                delete current_; current_ = s;
                delete pending_.exchange(nullptr);
                loaded_.store(want);
            }
        }
        reset();
    }

    void reset() override
    {
        stopAll();
        busL_ = busR_ = 0.0f;
        chorus_.reset(); delay_.reset(); reverb_.reset();
        stackSize_ = 0; pedal_ = hasLast_ = false; newest_ = 0;
        wheel_ = press_ = bend_ = bendS_ = wheelS_ = pressS_ = vibPhase_ = 0.0f;
        lfo1_.reset(); lfo2_.reset();
        for (float& m : m_) m = 0.0f;
        tickLeft_ = 0;
        cutS_ = std::log2(get(pCutoff)); resoS_ = get(pReso) * 0.01f; driveS_ = get(pDrive) * 0.01f; panS_ = get(pPan) * 0.01f;
        tuneS_ = get(pTune) + 0.01f * get(pFine);
        masterS_ = dbToGain(get(pMaster)); master_.snap(masterS_);
        lofi_ = get(pLoFi) * 0.01f; clock_ = 1.0f; heldL_ = heldR_ = 0.0f;
        chMix_ = get(pChorus) * 0.01f; dlMix_ = get(pDelay) * 0.01f; rvMix_ = get(pReverb) * 0.01f;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        swapInNewSound();
        readParams(ctx);
        int pos = 0;
        for (int e = 0; e < ctx.numMidiEvents; ++e)
        {
            const mpc::MidiEvent& ev = ctx.midi[e];
            const int at = clamp(ev.sampleOffset, 0, ctx.numFrames);
            if (at > pos) { render(ctx, pos, at); pos = at; }
            handleMidi(ev);
        }
        if (pos < ctx.numFrames) render(ctx, pos, ctx.numFrames);
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Chromatic Sample Player";
        info.vendor       = "Groundswell";                      // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC('G', 'j', 'e', 'U');     // must match plugin.json "uid"
        info.version      = 1000;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        return info;
    }
    static float lfoHz(float plain) { return 0.05f * std::pow(600.0f, clamp(plain * 0.01f, 0.0f, 1.0f)); }        // 0.05..30 Hz
    static int lfoDivision(float plain) { return kNumDivisions - 1 - (int)std::lround(clamp(plain * 0.01f, 0.0f, 1.0f) * (float)(kNumDivisions - 1)); }
    static float unit(float v) { return clamp(v, 0.0f, 1.0f); }

    // ----- loading: the worker loads, the audio thread swaps, the worker frees ------------------------
#if !defined(CSP_NO_FILES)
    void workerLoop()
    {
        while (!quit_.load())
        {
            {
                std::lock_guard<std::mutex> lock(loaderMutex_);
                delete retired_.exchange(nullptr);
                const int want = clamp(getInt(pSound), 1, kNumSounds);
                if (!hostMode_.load() && want != loaded_.load())
                {
                    Sound* s = loadSound(want);
                    loaded_.store(want);
                    delete pending_.exchange(s);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
#endif
    void swapInNewSound()
    {
        if (retired_.load() != nullptr) return;                             // the last one has not been freed yet
        Sound* s = pending_.exchange(nullptr);
        if (s == nullptr) return;
        // A voice keeps playing if its recording is in the new set too; otherwise the recording is about to be freed.
        for (Voice& v : voices_)
        {
            if (v.zone == nullptr) continue;
            const Entry* kept = nullptr;
            for (const Entry& e : s->zones) if (e.zone.get() == v.zone) kept = &e;
            if (kept != nullptr) { v.fileLoopS = kept->loopStart; v.fileLoopE = kept->loopEnd; v.fileMatch = kept->match; }
            else { stop(v); v.zone = nullptr; }
        }
        retired_.store(current_);
        current_ = s;
    }

    // ----- once per block -------------------------------------------------------------------------
    void readParams(const mpc::ProcessContext& ctx)
    {
        ampRates_.set(get(pAA), get(pAD), get(pAS) * 0.01f, get(pAR), tickRate_);
        filtRates_.set(get(pFA), get(pFD), get(pFS) * 0.01f, get(pFR), tickRate_);
        glideOn_ = get(pGlide) >= 1.0f;
        glideK_  = glideOn_ ? EnvRates::rateOf(get(pGlide), 4.0f, tickRate_) : 1.0f;
        smoothK_ = EnvRates::rateOf(12.0f, 1.0f, tickRate_);

        const mpc::Transport& t = ctx.transport;
        const double bpm = t.tempoValid ? t.bpm : 120.0;
        setLfo(lfo1_, get(pLfoRate) + 100.0f * m_[dLfo1Rate], getBool(pLfoSync), getBool(pLfoRetrig), t, bpm, tickRate_);
        setLfo(lfo2_, get(pLfo2Rate) + 100.0f * m_[dLfo2Rate], getBool(pLfo2Sync), getBool(pLfo2Retrig), t, bpm, tickRate_);
        routed_ = 0;                                                        // one bit per destination in use
        for (int i = 0; i < kSlots; ++i)
        {
            Slot& sl = slots_[i];
            sl.src = getInt(pSrc1 + 3 * i); sl.dst = getInt(pDst1 + 3 * i); sl.amt = get(pAmt1 + 3 * i) * 0.01f;
            if (sl.src == sOff || sl.dst == dOff || sl.amt == 0.0f) sl.dst = dOff; else routed_ |= 1u << sl.dst;
        }
        delaySec_ = beatsToSeconds(divisionBeats(getInt(pDelayTime)), bpm);
        while (delaySec_ > 1.95f) delaySec_ *= 0.5f;                        // the buffer is 2 s: halve, still in time

        const int mode = getInt(pVoices);
        if (mode != mode_)
        {
            mode_ = mode; stackSize_ = 0;
            for (Voice& v : voices_) if (v.active) { v.down = false; release(v); }
        }
        for (Voice& v : voices_) if (v.active) placeLoop(v, false);         // the loop knobs work on held notes
    }
    static void setLfo(Lfo& l, float rate, bool sync, bool retrig, const mpc::Transport& t, double bpm, float tickRate)
    {
        if (!sync) { l.inc = lfoHz(rate) / tickRate; return; }
        const float beats = divisionBeats(lfoDivision(rate));
        l.inc = beatsToHz(beats, bpm) / tickRate;
        if (!retrig && t.playing && t.ppqValid) l.lockTo(ppqPhase(t.ppqPos, beats));             // locked to the song
    }

    // ----- MIDI -----------------------------------------------------------------------------------
    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (ev.isNoteOn())          noteOn(ev.note(), ev.velocity());
        else if (ev.isNoteOff())    noteOff(ev.note());
        else if (ev.isPitchBend())  bend_ = (float)ev.pitchBend() / 8192.0f;
        else if (ev.isAftertouch()) press_ = (float)ev.data[1] / 127.0f;
        else if (ev.isController())
        {
            const int value = ev.controllerValue();
            switch (ev.controller())
            {
                case 1:   wheel_ = (float)value / 127.0f; break;
                case 64:
                    pedal_ = value >= 64;
                    if (!pedal_) for (Voice& v : voices_) if (v.active && v.held && !v.down) release(v);
                    break;
                case 120: stackSize_ = 0; stopAll(); break;
                case 123: stackSize_ = 0; for (Voice& v : voices_) if (v.active) { v.down = false; release(v); } break;
                default: break;
            }
        }
    }

    void noteOn(int note, int velocity)
    {
        const bool anyHeld = std::any_of(voices_, voices_ + kPoly, [](const Voice& v) { return v.active && v.held; });
        if (!anyHeld)
        {
            if (getBool(pLfoRetrig)) lfo1_.restart();
            if (getBool(pLfo2Retrig)) lfo2_.restart();
        }
        if (mode_ != kPolyMode)
        {
            const bool overlapping = stackSize_ > 0 && voices_[0].active && voices_[0].held;
            removeFromStack(note);
            if (stackSize_ == kMaxStack) { for (int i = 1; i < kMaxStack; ++i) stack_[i - 1] = stack_[i]; --stackSize_; }
            stack_[stackSize_++] = note;
            if (overlapping && mode_ == kLegatoMode) { voices_[0].target = (float)note; voices_[0].note = note; voices_[0].down = true; lastPitch_ = (float)note; return; }
            start(voices_[0], note, velocity);
            return;
        }
        for (Voice& v : voices_) if (v.active && v.held && v.note == note) { v.down = false; if (getInt(pTrigger) == 0) release(v); }
        Voice* pick = nullptr;
        float worst = 1.0e9f;
        for (Voice& v : voices_)
        {
            if (!v.active) { pick = &v; break; }
            // The quietest released note goes first, then the oldest held one.
            const float worth = v.held ? 2.0f + 1.0f / (1.0f + (float)(clockAge_ - v.age)) : v.amp.level;
            if (worth < worst) { worst = worth; pick = &v; }
        }
        start(*pick, note, velocity);
    }

    void start(Voice& v, int note, int velocity)
    {
        const float from = v.active && mode_ != kPolyMode ? v.pitch : lastPitch_;
        if (v.active) stop(v);
        const Entry* e = current_ != nullptr ? current_->nearest(note) : nullptr;
        const bool glides = glideOn_ && hasLast_;
        lastPitch_ = (float)note; hasLast_ = true;
        v.zone = nullptr;
        if (e == nullptr) return;                                           // an empty sound is silent
        const Zone* z = e->zone.get();
        v.zone = z; v.fileLoopS = e->loopStart; v.fileLoopE = e->loopEnd; v.fileMatch = e->match;
        v.note = note; v.age = ++clockAge_; v.held = v.down = true;
        v.target = (float)note; v.pitch = glides ? from : v.target;
        v.vel = (float)velocity / 127.0f;
        const float amount = get(pVelocity) * 0.01f;
        v.velGain = 1.0f - amount + amount * v.vel * v.vel;
        v.random = rng_.nextBipolar(); v.drift = rng_.nextBipolar() * 0.01f * get(pDrift);
        side_ = -side_; v.side = side_;
        v.amp.on(ampRates_); v.filt.on(filtRates_);

        // The window, then where in it this note starts
        const double last = (double)(z->frames - 1);
        double a = get(pStart) * 0.01 * last, b = get(pEnd) * 0.01 * last;
        if (a > b) std::swap(a, b);
        if (b - a < 32.0) { b = std::min(last, a + 32.0); a = std::max(0.0, b - 32.0); }
        const bool rev = getBool(pReverse);
        float m[kNumDests];
        route(v, m);
        double skip = clamp((double)m[dStart], 0.0, 0.98) * (b - a) + get(pVelStart) * 0.001 * (1.0 - v.vel) * z->rate;
        skip = std::min(skip, 0.98 * (b - a));
        v.origin = rev ? b : a; v.dir = rev ? -1.0 : 1.0;
        v.before = rev ? last - b : a;
        v.length = b - a;
        v.endFade = std::min(0.25 * v.length, 0.012 * z->rate);
        v.pos = skip; v.level = 0;
        v.loop = false; placeLoop(v, true);
        v.srcL = v.srcR = v.resL = v.resR = v.outL = v.outR = 0.0f;
        v.jump = v.pos > 0.0 || v.origin > 0.0;                             // a start inside the recording fades in, no click
        v.filtering = false; v.type = -1;
        v.active = v.begins = true;
        newest_ = (int)(&v - voices_);
        tickLeft_ = 0;                                                      // act on it now, not at the next tick
    }

    void noteOff(int note)
    {
        const bool gate = getInt(pTrigger) == 0;
        if (mode_ != kPolyMode)
        {
            const bool wasTop = stackSize_ > 0 && stack_[stackSize_ - 1] == note;
            removeFromStack(note);
            Voice& v = voices_[0];
            if (!wasTop || !v.active) return;
            if (stackSize_ > 0) { v.note = stack_[stackSize_ - 1]; v.target = (float)v.note; lastPitch_ = v.target; return; }   // back to the key still held
            v.down = false;
            if (gate && !pedal_) release(v);
            return;
        }
        for (Voice& v : voices_)
            if (v.active && v.down && v.note == note) { v.down = false; if (gate && !pedal_) release(v); }
    }
    static void release(Voice& v) { v.held = false; v.amp.off(); v.filt.off(); }
    // Stops now; what it was putting out fades away in the bus over a few milliseconds.
    void stop(Voice& v) { if (v.active) { busL_ += v.outL; busR_ += v.outR; } v.active = v.held = v.down = false; v.amp.kill(); v.filt.kill(); }
    void stopAll() { for (Voice& v : voices_) stop(v); }
    void removeFromStack(int note)
    {
        int w = 0;
        for (int i = 0; i < stackSize_; ++i) if (stack_[i] != note) stack_[w++] = stack_[i];
        stackSize_ = w;
    }

    // Works out a voice's loop from the knobs, in its own direction. Cheap: once per block and voice.
    void placeLoop(Voice& v, bool first)
    {
        const int mode = getInt(pTrigger) == 1 ? (int)kLoopOff : getInt(pLoop);    // a one-shot has to end
        const double last = (double)(v.zone->frames - 1);
        double s = 0.0, e = 0.0;
        if (mode == kLoopAuto) { s = v.fileLoopS; e = v.fileLoopE; }
        else if (mode == kLoopSet) { s = get(pLoopStart) * 0.01 * last; e = get(pLoopEnd) * 0.01 * last; if (s > e) std::swap(s, e); e = std::max(e, s + 0.002 * v.zone->rate); }
        double ls = v.dir > 0 ? s - v.origin : v.origin - e, le = v.dir > 0 ? e - v.origin : v.origin - s;
        ls = std::max(ls, 0.0); le = std::min(le, v.length);                // only inside Start..End
        const bool on = le - ls >= 16.0;
        if (!on) { if (v.loop) { v.loop = false; v.jump = true; } return; }
        double fade = std::min(get(pLoopFade) * 0.01 * (le - ls), ls + v.before);
        if (mode == kLoopAuto) fade = std::min(fade, kAutoFade * v.zone->rate);
        if (v.loop && ls == v.loopS && le == v.loopE && fade == v.fade) return;
        const bool was = v.loop && v.pos > v.loopE - v.fade;
        v.loop = true; v.loopS = ls; v.loopE = le; v.fade = fade; v.match = mode == kLoopSet ? kMatchGuess : v.fileMatch;
        if (v.pos >= le) { v.pos = first ? ls : ls + std::fmod(v.pos - ls, le - ls); v.jump = true; }
        else if (!first && (was || v.pos > le - fade)) v.jump = true;
    }

    // ----- control rate ---------------------------------------------------------------------------
    // Adds up the slots for one voice, one offset per destination.
    void route(const Voice& v, float* m) const
    {
        for (int i = 0; i < kNumDests; ++i) m[i] = 0.0f;
        if (routed_ == 0) return;
        const float src[kNumSources] = { 0.0f, lfo1_.out, lfo2_.out, v.filt.level, v.amp.level, v.vel,
                                         clamp((v.target - 60.0f) * (1.0f / 24.0f), -1.0f, 1.0f),       // C3 is neutral, two octaves either way is full
                                         v.random, wheelS_, pressS_ };
        for (const Slot& sl : slots_) if (sl.dst != dOff) m[sl.dst] += sl.amt * src[sl.src];
    }

    void tick()
    {
        lfo1_.tick(getInt(pLfoShape)); lfo2_.tick(getInt(pLfo2Shape));
        wheelS_ += smoothK_ * (wheel_ - wheelS_);
        pressS_ += smoothK_ * (press_ - pressS_);
        bendS_  += 0.1f * (bend_ - bendS_);
        vibPhase_ += 5.5f / tickRate_; if (vibPhase_ >= 1.0f) vibPhase_ -= 1.0f;
        tuneS_  += 0.1f * (get(pTune) + 0.01f * get(pFine) - tuneS_);
        cutS_   += smoothK_ * (std::log2(get(pCutoff)) - cutS_);
        resoS_  += smoothK_ * (get(pReso) * 0.01f - resoS_);
        driveS_ += smoothK_ * (get(pDrive) * 0.01f - driveS_);
        panS_   += smoothK_ * (get(pPan) * 0.01f - panS_);
        pitchAll_ = tuneS_ + bendS_ * (float)getInt(pBend) + (wheelS_ > 0.0005f ? 0.01f * get(pWheelVib) * wheelS_ * fastSin01(vibPhase_) : 0.0f);
        for (Voice& v : voices_) if (v.active) updateVoice(v);
        route(voices_[newest_], m_);
        lofi_ += smoothK_ * (unit(get(pLoFi) * 0.01f + m_[dLoFi]) - lofi_);
        if (lofi_ > 0.001f)
        {
            clockInc_ = std::fmin(1.0f, 40000.0f * std::pow(0.09f, lofi_) / sr_);              // 40 kHz .. 3.6 kHz
            steps_ = std::exp2(13.0f - 8.0f * lofi_);                                          // 14 .. 6 bits
        }
        masterS_ += smoothK_ * (dbToGain(get(pMaster)) - masterS_);
        master_.to(masterS_);
    }

    void updateVoice(Voice& v)
    {
        v.amp.tick(ampRates_); v.filt.tick(filtRates_);
        float m[kNumDests];
        route(v, m);
        v.pitch += glideK_ * (v.target - v.pitch);
        const float semis = clamp(v.pitch + pitchAll_ + v.drift + 12.0f * m[dPitch] - (float)v.zone->root, -96.0f, 72.0f);
        v.inc = (double)std::exp2(semis * (1.0f / 12.0f)) * v.zone->rate / (double)sr_;
        // Going up more than half an octave reads a slower copy, with nothing in it that would fold back.
        v.level = v.inc <= 1.42 ? 0 : v.inc <= 2.84 ? 1 : v.inc <= 5.68 ? 2 : 3;

        const float reso = unit(resoS_ + m[dReso]), drive = unit(driveS_ + m[dDrive]);
        const float oct = cutS_ + 6.0f * clamp(get(pEnvAmt) * 0.01f + m[dEnvAmt], -1.0f, 1.0f) * v.filt.level
                        + 0.01f * get(pKeyTrack) * (v.pitch - 60.0f) * (1.0f / 12.0f)
                        - 0.04f * get(pVelCut) * (1.0f - v.vel) + 4.0f * m[dCutoff];
        const float hz = std::exp2(clamp(oct, 4.3f, 14.2f));
        if (!v.filtering && (hz < kOpen || reso > 0.01f || drive > 0.01f)) { v.filtering = true; v.settle = true; }   // wide open costs nothing
        if (v.filtering) v.setFilter(getInt(pFilter), hz, reso, drive, sr_);

        const float g = v.amp.level * v.velGain * clamp(1.0f + m[dLevel], 0.0f, 2.0f) * kVoiceGain;
        const float pan = clamp(panS_ + v.side * 0.01f * get(pSpread) + m[dPan], -1.0f, 1.0f);
        const float gl = g * std::sqrt(1.0f - pan), gr = g * std::sqrt(1.0f + pan);              // equal power, 0 dB in the middle
        if (v.begins) { v.gl.snap(ampRates_.snap ? gl : 0.0f); v.gr.snap(ampRates_.snap ? gr : 0.0f); v.begins = false; }   // no fade over a sharp attack
        v.gl.to(gl); v.gr.to(gr);
    }

    // ----- audio rate -----------------------------------------------------------------------------
    void render(mpc::ProcessContext& ctx, int from, int to)
    {
        while (from < to)
        {
            if (tickLeft_ == 0) { tick(); tickLeft_ = kTick; }
            const int len = std::min(to - from, tickLeft_);
            tickLeft_ -= len;
            float L[kTick] = {}, R[kTick] = {};
            for (Voice& v : voices_) if (v.active) v.render(L, R, len, resK_);
            for (int i = 0; i < len; ++i) { L[i] += busL_; R[i] += busR_; busL_ *= resK_; busR_ *= resK_; }
            if (std::fabs(busL_) + std::fabs(busR_) < 1.0e-6f) busL_ = busR_ = 0.0f;
            effects(L, R, len);
            float* outL = ctx.outputs[0] + from;
            float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] + from : nullptr;
            for (int i = 0; i < len; ++i)
            {
                const float m = master_.next(), l = soft(L[i] * m), r = soft(R[i] * m);
                if (outR != nullptr) { outL[i] = l; outR[i] = r; } else outL[i] = 0.5f * (l + r);
            }
            from += len;
        }
    }
    // Leaves everything under 0.7 alone and bends the rest so that it never passes 1.
    static float soft(float x)
    {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        const float y = 0.7f + 0.3f * fastTanh((a - 0.7f) * (1.0f / 0.3f));
        return x < 0.0f ? -y : y;
    }

    // An effect's mix glides to its knob; at zero the effect is skipped and its memory cleared once. One with a mod route
    // is never skipped, because its tail has to ring on while the route is closed.
    template <typename Fx> static bool fxOn(float& mix, float target, int len, Fx& fx, bool routed = false)
    {
        if (!routed && mix == 0.0f && target == 0.0f) return false;
        mix += (target - mix) * std::fmin(1.0f, 0.0015f * (float)len);
        if (!routed && target == 0.0f && mix < 0.0005f) { mix = 0.0f; fx.reset(); return false; }
        return true;
    }
    void effects(float* L, float* R, int len)
    {
        if (lofi_ > 0.001f)
        {
            const float wet = std::fmin(1.0f, 20.0f * lofi_), back = 1.0f / steps_;
            for (int i = 0; i < len; ++i)
            {
                clock_ += clockInc_;
                if (clock_ >= 1.0f) { clock_ -= 1.0f; heldL_ = std::floor(L[i] * steps_ + 0.5f) * back; heldR_ = std::floor(R[i] * steps_ + 0.5f) * back; }
                L[i] += wet * (heldL_ - L[i]); R[i] += wet * (heldR_ - R[i]);
            }
        }
        const bool dl = (routed_ & (1u << dDelay)) != 0, rv = (routed_ & (1u << dReverb)) != 0;
        if (fxOn(chMix_, unit(get(pChorus) * 0.01f + m_[dChorus]), len, chorus_)) chorus_.process(L, R, len, chMix_, 0.55f, 0.55f, Chorus::kChorus);
        // Without a route the mix sets how loud the effect is; with one it sets how much is sent into it.
        if (fxOn(dlMix_, unit(get(pDelay) * 0.01f + m_[dDelay]), len, delay_, dl))
            delay_.process(L, R, len, dl ? 0.8f : dlMix_ * 0.8f, delaySec_, get(pDelayFb) * 0.01f, 0.55f, dl ? dlMix_ : 1.0f);
        if (fxOn(rvMix_, unit(get(pReverb) * 0.01f + m_[dReverb]), len, reverb_, rv))
            reverb_.process(L, R, len, rv ? 1.0f : rvMix_, get(pRevSize) * 0.01f, 0.5f, 10.0f, rv ? rvMix_ : 1.0f);
    }

#include "Programs.inc"

    static constexpr int kMaxStack = 16;
    static constexpr float kVoiceGain = 0.6f, kOpen = 17500.0f;

    float sr_ = 44100.0f, tickRate_ = 5512.5f, resK_ = 0.96f;
    int tickLeft_ = 0;

    // The sound playing, and the ones on their way in and out
    Sound* current_ = nullptr;
    std::atomic<Sound*> pending_{nullptr}, retired_{nullptr};
    std::atomic<int> loaded_{0};
    std::atomic<bool> hostMode_{false}, quit_{false};
    std::mutex loaderMutex_;                                                // never taken by process()
    std::map<int, ZonePtr> hostZones_;
    std::map<int, std::pair<float, float>> hostLoops_;
    std::string names_[kNumSounds + 1];
#if !defined(CSP_NO_FILES)
    std::thread worker_;
#endif

    // Playing
    Voice voices_[kPoly];
    int mode_ = kPolyMode, newest_ = 0;
    uint32_t clockAge_ = 0;
    int stack_[kMaxStack] = {}, stackSize_ = 0;
    bool pedal_ = false, hasLast_ = false, glideOn_ = false;
    float lastPitch_ = 60, side_ = 1, busL_ = 0, busR_ = 0;
    float wheel_ = 0, press_ = 0, bend_ = 0, wheelS_ = 0, pressS_ = 0, bendS_ = 0, vibPhase_ = 0, pitchAll_ = 0;

    // Knobs, smoothed, and modulation
    EnvRates ampRates_, filtRates_;
    float glideK_ = 1, smoothK_ = 1, tuneS_ = 0, cutS_ = 14, resoS_ = 0, driveS_ = 0, panS_ = 0, masterS_ = 1;
    Lfo lfo1_{0x5A3B1u}, lfo2_{0xC0A57u};
    Xorshift32 rng_{0xAB41u};
    struct Slot { int src = sOff, dst = dOff; float amt = 0.0f; } slots_[kSlots];
    float m_[kNumDests] = {};                       // the shared destinations
    uint32_t routed_ = 0;

    // Effects
    Ramp master_;
    float lofi_ = 0, clock_ = 1, clockInc_ = 1, steps_ = 8192, heldL_ = 0, heldR_ = 0;
    Chorus chorus_;
    PingPongDelay delay_;
    SmallReverb reverb_;
    float chMix_ = 0, dlMix_ = 0, rvMix_ = 0, delaySec_ = 0.375f;
};

} // namespace player

using player::ChromaticSamplePlayer;
MPC_PLUGIN_ENTRY(ChromaticSamplePlayer)
