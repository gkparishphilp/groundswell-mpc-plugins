// Chip Drums - a drum kit in the spirit of the Commodore 64's sound chip, for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// The C64 had no drums. Its composers made them from one plain oscillator, by changing its wave and pitch on every video
// frame: a burst of noise, a square high up, then a triangle falling away is a kick. This plugin does that on 16 pads.
// The oscillators and the filter are Chip Synth's.
//
// SIGNAL FLOW, per pad (every pad has a chip of its own)
//
//   TABLE: a wave and a pitch for each frame --> OSC <-- ring / sync -- a second oscillator, Mod Tune away
//     --> Decay --> Grit --> FILTER (Cutoff, Reso, Mode; the Old or the New chip's) --> Level, Pan
//   then: sum -> half the rate -> CRUNCH -> DRIVE -> Master -> soft clip -> out 1-2
//
//   The decay comes BEFORE the filter, as on the chip: with the Old filter a drum gets cleaner as it dies away.
//   Frames last 1/50 s. Speed runs a table up to four times as fast (as "multispeed" players did) or eight times slower.
//   Bend scales the table's pitch moves. Wave is what plays wherever the table doesn't name a wave.
//
// PADS: the 16 standard drum pads from note 36 (mpc_drums.h). Seven drums have their own controls: Kick, Snare, Clap, Hat
// (closed and open), Tom, Bell and Zap. The other pads are stand-ins: one of those with the pitch and decay moved (kPads), so
// they follow its knobs without cutting it off. The closed and the open hat cut each other off.
//
// VOICES: All lets every pad ring. 3 and 1 share that many chip channels, so a new hit cuts the oldest one off, as in a game.
//
// CONTROL runs every 8 samples (kTick), the audio at twice the output rate; a hit can be up to 0.2 ms late.

#include "mpc_plugin.h"
#include "mpc_drums.h"

#include "dsp/math.h"
#include "dsp/onepole.h"

#include "Chip.h"
#include "DrumTables.h"

#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using mpc::dsp::clamp;
using namespace chipsound;
using namespace mpc::drums;

// The order and the ids are permanent. New parameters go at the end.
enum DrumId { kKick = 0, kSnare, kClap, kHat, kTom, kBell, kZap, kNumDrums };
enum DrumParam { dTable = 0, dTune, dBend, dSpeed, dWave, dWidth, dMod, dModTune, dDecay, dCutoff, dReso, dMode, kPerDrum };
enum ParamIndex
{
    kMaster = 0,                    // dB, harmless
    kDrive, kAccent, kKitTune,
    kChip, kGrit, kCrunch, kVoices,
    kOpen, kCrash, kVelCut, kSpread,
    kDrum0, kLevel0 = kDrum0 + kNumDrums * kPerDrum, kPan0 = kLevel0 + kNumDrums,
    kMySteps = kPan0 + kNumDrums, kMyLoop,
    kStepWave, kStepNote = kStepWave + 8, kStepLen = kStepNote + 8, kNumParams = kStepLen + 8
};
constexpr int dp(int drum, int p) { return kDrum0 + drum * kPerDrum + p; }

const char* const kDrumIds[kNumDrums] = {"kick", "snare", "clap", "hat", "tom", "bell", "zap"};
const char* const kDrumNames[kNumDrums] = {"Kick", "Snare", "Clap", "Hat", "Tom", "Bell", "Zap"};
constexpr float kBaseNote[kNumDrums] = {33.0f, 57.0f, 60.0f, 84.0f, 47.0f, 72.0f, 55.0f};      // MIDI notes at Tune 0
constexpr float kTrim[kNumDrums] = {1.25f, 1.0f, 1.0f, 0.75f, 1.1f, 0.7f, 0.7f};

// Table steps per frame, by position in the Speed list (permanent)
const std::vector<std::string>& speedNames() { static const std::vector<std::string> n = {"4x", "2x", "1x", "1/2", "1/3", "1/4", "1/6", "1/8"}; return n; }
constexpr float kSpeeds[8] = {4.0f, 2.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f};

// What each pad plays: a drum, and for a stand-in how far its settings move. Order: mpc::drums::Pad.
struct PadSound { int drum; float tune, decay, level; };
const PadSound kPads[kNumPads] = {
    {kKick,  0, 1.0f, 1.0f},   {kSnare, 0, 1.0f, 1.0f},  {kClap, 0, 1.0f, 1.0f},   {kSnare, 17, 0.22f, 0.9f},    // Kick, Snare, Clap, Rim
    {kHat,   0, 1.0f, 1.0f},   {kHat,   0, 1.0f, 1.0f},  {kHat, -9, 1.0f, 1.0f},   {kBell, 0, 1.0f, 1.0f},       // Closed Hat, Open Hat, Crash, Bell
    {kTom,  -5, 1.25f, 1.0f},  {kTom,   0, 1.0f, 1.0f},  {kTom,  5, 0.85f, 1.0f},  {kZap,  0, 1.0f, 1.0f},       // Low, Mid, High Tom, Perc 1
    {kTom,  12, 0.5f, 0.9f},   {kTom,  17, 0.4f, 0.9f},  {kHat,  3, 1.1f, 1.2f},   {kKick, -4, 1.7f, 1.0f},      // Perc 2, Perc 3, Shaker, Kick 2
};
const mpc::DrumPad kPadNames[kNumPads] = {
    {"Kick", "Kick", true},        {"Snare", "Snare", true},    {"Clap", "Clap", true},      {"Rim", "Snare", false},
    {"Closed Hat", "Hat", true},   {"Open Hat", "Hat", true},   {"Crash", "Hat", false},     {"Bell", "Bell", true},
    {"Low Tom", "Tom", false},     {"Mid Tom", "Tom", true},    {"High Tom", "Tom", false},  {"Zap", "Zap", true},
    {"Low Conga", "Tom", false},   {"High Conga", "Tom", false}, {"Shaker", "Hat", false},   {"Low Kick", "Kick", false},
};

constexpr int kTick = 8;
const CombinedWaves& combined() { static const CombinedWaves c; return c; }        // made on first use, in the constructor

struct Voice
{
    OscTrio trio;                                   // oscillator 1 is heard; 3 rings or syncs it; 2 is off
    Filter filter;
    Table table = {"", 0, -1, {}};
    bool  active = false, fresh = true;
    int   drum = 0, step = 0, wave = kTri, tail = 0;
    uint32_t order = 0;
    float note = 60.0f, bend = 1.0f, width = 0.5f, modTune = 0.0f;
    float framesLeft = 0.0f, rate = 1.0f;
    float env = 0.0f, fall = 0.0f, level = 0.0f;    // the decay, and its step per tick
    float gain = 0.0f, gainStep = 0.0f;
    float g = 0.05f, k = 1.0f;
    int   mode = kLow;

    bool  cutOff = false;                           // already making room for another hit
    void silence() { active = false; fresh = true; env = gain = gainStep = 0.0f; filter.reset(); for (Osc& o : trio.osc) o.held = 0.0f; }
};

} // namespace

class ChipDrums : public mpc::Plugin
{
public:
    ChipDrums() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        combined();

        addParam(floatParam ("master", "Master", -40.0f, 6.0f, -6.0f, "dB", 1));
        addParam(floatParam ("drive", "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("accent", "Accent", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam ("kit_tune", "Kit Tune", -12.0f, 12.0f, 0.0f, "st", 1));
        addParam(choiceParam("chip", "Chip", {"Old", "New"}, kOld));
        addParam(floatParam ("grit", "Grit", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(floatParam ("crunch", "Crunch", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("voices", "Voices", {"All", "3", "1"}, 0));
        addParam(logParam   ("open", "Open Decay", 40.0f, 4000.0f, 420.0f, "ms", 0));
        addParam(logParam   ("crash", "Crash Decay", 100.0f, 6000.0f, 1500.0f, "ms", 0));
        addParam(floatParam ("velcut", "Vel>Cutoff", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(floatParam ("spread", "Width", 0.0f, 100.0f, 50.0f, "%", 0));

        //       table        bend speed wave      width mod tune  decay cutoff  reso mode
        addDrum(kKick,  "Kick",  100, 1, kTri,      50, 0,  7,    420,  9000,  10, kLow);
        addDrum(kSnare, "Snare", 100, 2, kPulse,    50, 0,  7,    260, 12000,  10, kLow);
        addDrum(kClap,  "Clap",  100, 1, kNoise,    50, 0,  7,    260,  2600,  35, kBand);
        addDrum(kHat,   "Hat",   100, 2, kNoise,    50, 0,  7,     70,  6000,  10, kHigh);
        addDrum(kTom,   "Tom",   100, 2, kTri,      50, 0,  7,    380,  9000,  10, kLow);
        addDrum(kBell,  "Bell",  100, 2, kTri,      50, 1, 6.4f,  700,  9000,  10, kLow);
        addDrum(kZap,   "Zap Down", 100, 2, kPulse, 30, 0,  7,    240,  8000,  15, kLow);

        for (int d = 0; d < kNumDrums; ++d) addParam(floatParam(id(d, "level").c_str(), name(d, "Level").c_str(), 0.0f, 100.0f, 80.0f, "%", 0));
        static const float pans[kNumDrums] = {0, 5, -15, 35, -25, -40, 40};
        for (int d = 0; d < kNumDrums; ++d) addParam(floatParam(id(d, "pan").c_str(), name(d, "Pan").c_str(), -100.0f, 100.0f, pans[d], "%", 0));

        addParam(intParam   ("mysteps", "My Steps", 1, 8, 4));
        addParam(choiceParam("myloop", "Loop To", {"Hold", "Step 1", "Step 2", "Step 3", "Step 4", "Step 5", "Step 6", "Step 7", "Step 8"}, 0));
        std::vector<std::string> waves = waveNames();
        waves.insert(waves.begin(), "Own"); waves.push_back("Rest");
        static const int myWave[8] = {kNoise, kPulse, 0, 0, 0, 0, 0, 0}, myNote[8] = {40, 19, 7, 0, 0, 0, 0, 0};
        auto each = [](const char* what, int i) { return std::string(what) + std::to_string(i + 1); };
        for (int i = 0; i < 8; ++i) addParam(choiceParam(each("swave", i).c_str(), each("Wave ", i).c_str(), waves, myWave[i]));
        for (int i = 0; i < 8; ++i) addParam(intParam(each("snote", i).c_str(), each("Note ", i).c_str(), -60, 60, myNote[i], "st"));
        for (int i = 0; i < 8; ++i) addParam(intParam(each("slen", i).c_str(), each("Length ", i).c_str(), 1, 32, 1));
        addPrograms();
    }

    const mpc::DrumPad* drumPads() const override { return kPadNames; }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index < kDrum0 || index >= kLevel0 || (index - kDrum0) % kPerDrum != dCutoff) return false;
        char b[24]; std::snprintf(b, sizeof b, plain < 1000.0f ? "%.0f Hz" : "%.1f kHz", (double)(plain < 1000.0f ? plain : plain * 0.001f)); out = b;
        return true;
    }

    void prepare(double sampleRate, int) override
    {
        sampleRate_ = (float)sampleRate;
        dcL_.prepare(sampleRate, 10.0f); dcR_.prepare(sampleRate, 10.0f);
        reset();
    }

    void reset() override
    {
        for (int i = 0; i < kNumPads; ++i) { voices_[i].silence(); voices_[i].trio.scatter((uint32_t)i + 31u); voices_[i].order = 0; }
        downL_.reset(); downR_.reset(); dcL_.reset(); dcR_.reset();
        tickLeft_ = 0; order_ = 0; quiet_ = 0;
        master_ = mpc::dsp::dbToGain(get(kMaster)); drive_ = get(kDrive) * 0.01f;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        readBlock();
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        int midi = 0;
        for (int at = 0; at < ctx.numFrames; )
        {
            if (tickLeft_ == 0)
            {
                while (midi < ctx.numMidiEvents && ctx.midi[midi].sampleOffset <= at) handleMidi(ctx.midi[midi++]);
                tickLeft_ = kTick;
                for (Voice& v : voices_) if (v.active) control(v);
            }
            const int len = tickLeft_ < ctx.numFrames - at ? tickLeft_ : ctx.numFrames - at;
            tickLeft_ -= len;
            float L[kTick], R[kTick];
            render(L, R, len);
            for (int i = 0; i < len; ++i) { outL[at + i] = L[i]; if (outR) outR[at + i] = R[i]; }
            at += len;
        }
        while (midi < ctx.numMidiEvents) handleMidi(ctx.midi[midi++]);      // heard from the next tick
    }

private:
    // ----- parameters ----------------------------------------------------------------------------------
    static std::string id(int d, const char* s) { return std::string(kDrumIds[d]) + "_" + s; }
    static std::string name(int d, const char* s) { return std::string(kDrumNames[d]) + " " + s; }
    static std::vector<std::string> waveNames() { return {"Triangle", "Saw", "Pulse", "Noise", "Tri+Saw", "Tri+Pulse", "Saw+Pulse", "All Three"}; }     // Wave from 1

    void addDrum(int d, const char* table, float bend, int speed, int wave, float width, int mod, float modTune, float decay, float cutoff, float reso, int mode)
    {
        using namespace mpc;
        std::vector<std::string> tables = {"Steady", "My Table"};
        int at = 0;
        for (const Table& t : kTables) { if (std::string(t.name) == table) at = (int)tables.size(); tables.push_back(t.name); }
        addParam(choiceParam(id(d, "table").c_str(),   name(d, "Table").c_str(), tables, at));
        addParam(floatParam (id(d, "tune").c_str(),    name(d, "Tune").c_str(), -36.0f, 36.0f, 0.0f, "st", 1));
        addParam(floatParam (id(d, "bend").c_str(),    name(d, "Bend").c_str(), 0.0f, 200.0f, bend, "%", 0));
        addParam(choiceParam(id(d, "speed").c_str(),   name(d, "Speed").c_str(), speedNames(), speed));
        addParam(choiceParam(id(d, "wave").c_str(),    name(d, "Wave").c_str(), waveNames(), wave - kTri));
        addParam(floatParam (id(d, "width").c_str(),   name(d, "Pulse").c_str(), 2.0f, 98.0f, width, "%", 0));
        addParam(choiceParam(id(d, "mod").c_str(),     name(d, "Mod").c_str(), {"Off", "Ring", "Sync", "Both"}, mod));
        addParam(floatParam (id(d, "modtune").c_str(), name(d, "Mod Tune").c_str(), -36.0f, 48.0f, modTune, "st", 1));
        addParam(logParam   (id(d, "decay").c_str(),   name(d, "Decay").c_str(), 10.0f, 4000.0f, decay, "ms", 0));
        addParam(logParam   (id(d, "cutoff").c_str(),  name(d, "Cutoff").c_str(), 30.0f, 16000.0f, cutoff, "", 0));
        addParam(floatParam (id(d, "reso").c_str(),    name(d, "Reso").c_str(), 0.0f, 100.0f, reso, "%", 0));
        addParam(choiceParam(id(d, "fmode").c_str(),   name(d, "Filter").c_str(), {"LP", "BP", "HP", "Ntch"}, mode));
    }

    void readBlock()
    {
        chip_ = clamp(getInt(kChip), 0, 1);
        const float grit = get(kGrit) * 0.01f, crunch = get(kCrunch) * 0.01f;
        grit_ = 1.0f + 9.0f * grit * grit;
        crunchStep_ = crunch > 0.0f ? std::exp2(-12.0f + 10.0f * crunch) : 0.0f;
        masterTo_ = mpc::dsp::dbToGain(get(kMaster)); driveTo_ = get(kDrive) * 0.01f;
        const float spread = get(kSpread) * 0.02f;          // 50 % is the pans as they are set
        for (int d = 0; d < kNumDrums; ++d)
        {
            mpc::dsp::equalPowerPan(clamp(get(kPan0 + d) * 0.01f * spread, -1.0f, 1.0f), panL_[d], panR_[d]);
            level_[d] = get(kLevel0 + d) * 0.01f * kTrim[d];
        }
    }

    // ----- hits ----------------------------------------------------------------------------------------
    float fall(float ms) const { return std::exp(-6.9078f * (float)kTick / (std::fmax(ms, 1.0f) * 0.001f * sampleRate_)); }    // 60 dB in ms
    void choke(Voice& v) { if (v.active) { v.fall = std::fmin(v.fall, fall(5.0f)); v.cutOff = true; } }

    void handleMidi(const mpc::MidiEvent& e)
    {
        if (e.isNoteOn()) hit(padOf(e.note()), (float)e.velocity() / 127.0f);
        else if (e.isController() && (e.controller() == 120 || e.controller() == 123)) for (Voice& v : voices_) choke(v);
    }

    void hit(int pad, float velocity)
    {
        const PadSound& ps = kPads[pad];
        const int d = ps.drum;
        Voice& v = voices_[pad];

        if (pad == padClosedHat) choke(voices_[padOpenHat]);
        if (pad == padOpenHat) choke(voices_[padClosedHat]);
        const int channels = getInt(kVoices) == 0 ? kNumPads : getInt(kVoices) == 1 ? 3 : 1;
        for (int ringing = 0; channels < kNumPads; )
        {
            Voice* oldest = nullptr; ringing = 0;
            for (Voice& w : voices_)
                if (&w != &v && w.active && !w.cutOff) { ++ringing; if (oldest == nullptr || w.order < oldest->order) oldest = &w; }
            if (ringing < channels) break;
            choke(*oldest);
        }

        const int t = getInt(dp(d, dTable));
        if (t >= 2) v.table = kTables[clamp(t - 2, 0, kNumTables - 1)];
        else if (t == 1)
        {
            v.table.count = clamp(getInt(kMySteps), 1, 8);
            v.table.loop = getInt(kMyLoop) - 1;
            if (v.table.loop >= v.table.count) v.table.loop = v.table.count - 1;
            for (int i = 0; i < 8; ++i) v.table.step[i] = {getInt(kStepWave + i), getInt(kStepNote + i), getInt(kStepLen + i)};
        }
        else { v.table.count = 1; v.table.loop = -1; v.table.step[0] = {kOwnWave, 0, 1}; }

        v.drum = d; v.order = ++order_; v.tail = 0; v.cutOff = false;
        v.note = kBaseNote[d] + get(dp(d, dTune)) + get(kKitTune) + ps.tune;
        v.bend = get(dp(d, dBend)) * 0.01f;
        v.rate = kSpeeds[clamp(getInt(dp(d, dSpeed)), 0, 7)];
        v.wave = kTri + clamp(getInt(dp(d, dWave)), 0, kNumWaves - 2);
        v.width = get(dp(d, dWidth)) * 0.01f;
        v.modTune = get(dp(d, dModTune));
        const int mod = getInt(dp(d, dMod));
        v.trio.ring[0] = (mod & 1) != 0; v.trio.sync[0] = (mod & 2) != 0;
        v.step = -1; v.framesLeft = 0.0f;

        const float decay = pad == padOpenHat ? get(kOpen) : pad == padCrash ? get(kCrash) : get(dp(d, dDecay)) * ps.decay;
        const float accent = get(kAccent) * 0.01f;
        v.env = 1.0f; v.fall = fall(decay);
        v.level = ps.level * (1.0f - accent + accent * velocity);

        v.mode = clamp(getInt(dp(d, dMode)), 0, 3);
        const float octaves = std::log2(get(dp(d, dCutoff))) - 4.0f * get(kVelCut) * 0.01f * (1.0f - velocity);
        const float hz = clamp(Filter::cutoffHz(std::exp2(clamp(octaves, 4.0f, 14.5f)), chip_), 20.0f, 0.84f * sampleRate_);
        v.g = std::tan(mpc::dsp::kPi * hz * 0.5f / sampleRate_);
        v.k = Filter::damping(get(dp(d, dReso)) * 0.01f, chip_);
        if (!v.active)                              // start every hit the same way: a kick has to be as loud each time
        {
            v.filter.reset(); v.gain = 0.0f;
            for (Osc& o : v.trio.osc) { o.phase = 0.0f; o.held = 0.0f; o.sign = 1.0f; }
            v.trio.osc[0].phase = 0.25f;            // a triangle's zero crossing
        }
        v.active = true;
    }

    // ----- once per tick ---------------------------------------------------------------------------------
    void control(Voice& v)
    {
        v.framesLeft -= v.rate * 50.0f * (float)kTick / sampleRate_;
        bool moved = false;
        while (v.framesLeft <= 0.0f)
        {
            if (v.step + 1 < v.table.count) ++v.step;
            else if (v.table.loop >= 0) v.step = v.table.loop;
            else { v.framesLeft = 1.0e9f; break; }                                       // stays on the last
            v.framesLeft += (float)v.table.step[v.step].frames;
            moved = true;
        }
        if (moved)
        {
            const Step& s = v.table.step[v.step];
            const float per = 0.5f / sampleRate_;                                        // at twice the rate
            const float note = v.note + (float)s.note * v.bend;
            auto inc = [&](float n) { return clamp(440.0f * std::exp2((n - 69.0f) * (1.0f / 12.0f)) * per, 1.0e-6f, 0.45f); };
            v.trio.osc[0].inc = inc(note);
            v.trio.osc[0].setWave(s.wave == kRest ? (int)kOff : s.wave == kOwnWave ? v.wave : s.wave, v.width, chip_, combined());
            v.trio.osc[2].inc = inc(note + v.modTune);
        }
        const float to = 0.5f * v.env * v.level * level_[v.drum];
        v.gainStep = (to - v.gain) / (float)kTick;
        v.env *= v.fall;
        if (v.env < 3.0e-4f)
        {
            v.env = 0.0f;                           // let the filter ring out, for at most 0.1 s
            if (++v.tail > (int)(0.1f * sampleRate_ / (float)kTick) || (v.tail > 2 && v.filter.quiet())) v.silence();
        }
    }

    // ----- audio -----------------------------------------------------------------------------------------
    void render(float* L, float* R, int len)
    {
        float hiL[2 * kTick] = {}, hiR[2 * kTick] = {};
        bool sounding = false;
        const float makeup = 1.0f / (0.45f + 0.55f * grit_);
        for (Voice& v : voices_)
        {
            if (!v.active) continue;
            sounding = true;
            const float l = panL_[v.drum], r = panR_[v.drum];
            for (int i = 0; i < len; ++i)
            {
                v.gain += v.gainStep;
                for (int h = 2 * i; h < 2 * i + 2; ++h)
                {
                    float y[3];
                    v.trio.step(y);
                    const float out = makeup * v.filter.process(grit_ * v.gain * y[0], v.g, v.k, v.mode, chip_);
                    hiL[h] += l * out; hiR[h] += r * out;
                }
            }
        }
        for (int i = 0; i < len; ++i)
        {
            L[i] = downL_.process(hiL[2 * i], hiL[2 * i + 1]);
            R[i] = downR_.process(hiR[2 * i], hiR[2 * i + 1]);
        }
        if (crunchStep_ > 0.0f)
        {
            const float per = 1.0f / crunchStep_;
            for (int i = 0; i < len; ++i) { L[i] = crunchStep_ * std::floor(L[i] * per + 0.5f); R[i] = crunchStep_ * std::floor(R[i] * per + 0.5f); }
        }
        for (int i = 0; i < len; ++i)
        {
            master_ += 0.002f * (masterTo_ - master_); drive_ += 0.002f * (driveTo_ - drive_);
            quiet_ = !sounding && std::fabs(L[i]) + std::fabs(R[i]) < 1.0e-6f ? quiet_ + 1 : 0;
            if (quiet_ > 4000) { quiet_ = 4001; dcL_.reset(); dcR_.reset(); L[i] = R[i] = 0.0f; continue; }
            float a = dcL_.process(L[i]), b = dcR_.process(R[i]);
            if (drive_ > 0.001f)
            {
                const float pre = 1.0f + 6.0f * drive_, post = 0.7f / mpc::dsp::fastTanh(0.7f * pre);
                a = mpc::dsp::fastTanh(a * pre) * post; b = mpc::dsp::fastTanh(b * pre) * post;
            }
            L[i] = mpc::dsp::flushDenormal(mpc::dsp::softClip(a * master_));
            R[i] = mpc::dsp::flushDenormal(mpc::dsp::softClip(b * master_));
        }
    }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Chip Drums"; i.vendor = "Groundswell";
        i.uniqueId = MPC_FOURCC('G', 'Y', '7', 'P');        // the same as "uid" in plugin.json
        i.version = 1000; i.isInstrument = true; i.numInputs = 0; i.numOutputs = 2;
        return i;
    }

    // Written in bank.txt; tools/bank.py makes Bank.inc from it.
    void addPrograms()
    {
#include "Bank.inc"
    }

    Voice voices_[kNumPads];                        // one per pad: a stand-in never cuts off the drum it borrows
    HalfBand downL_, downR_;
    mpc::dsp::DCBlocker dcL_, dcR_;
    float sampleRate_ = 44100.0f, master_ = 1.0f, masterTo_ = 1.0f, drive_ = 0.0f, driveTo_ = 0.0f;
    float grit_ = 1.0f, crunchStep_ = 0.0f, level_[kNumDrums] = {}, panL_[kNumDrums] = {}, panR_[kNumDrums] = {};
    int   chip_ = 0, tickLeft_ = 0, quiet_ = 0;
    uint32_t order_ = 0;
};

MPC_PLUGIN_ENTRY(ChipDrums)
