// Chip Synth - a synth in the spirit of the Commodore 64's sound chip, for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// SIGNAL FLOW, per voice (a voice is a whole chip of its own):
//
//   OSC 1 <-- OSC 3                         .--- Filter off --------------------.
//   OSC 2 <-- OSC 1   (sync and ring)       |                                   v
//   OSC 3 <-- OSC 2                         |
//     each: triangle, saw, pulse, noise or two or three at once x Level x amp envelope
//                                           '--- Filter on --> Drive --> FILTER --> + --> voice
//
//   then: sum of voices -> half the rate -> CRUNCH -> CHORUS, DELAY, REVERB -> Volume -> soft clip -> L/R
//
// The envelope comes BEFORE the filter, as on the chip: with the Old filter a note gets cleaner as it dies away.
//
// THE FRAME CLOCK. C64 players updated the chip once per video frame, 50 times a second. Each note has its own frame clock:
// it steps the TABLE (a wave and a pitch per step) and the Key Trill, and with Stepped on it also holds the filter, the
// pulse width and every pitch movement still between frames.
//
// Table Speed and Trill Speed count frames, or take a note value: then their steps follow the song's tempo and, while it
// plays, land on its grid.
//
// PLAY    Poly: 8 notes, each with its own chip.   Mono: one voice, glide, last key first.
//         One Chip: 3 notes through ONE filter, driven by the newest note.   Key Trill: one voice runs through the held keys.
//
// CONTROL runs every 8 samples (kTick), the audio at twice the output rate. MIDI is taken at the next tick, so a note can
// be up to 0.2 ms late.

#include "mpc_plugin.h"
#include "mpc_modfx.h"

#include "dsp/math.h"
#include "dsp/noise.h"
#include "dsp/onepole.h"

#include "Chip.h"

#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using mpc::dsp::clamp;
using namespace chipsound;

// The order and the ids are permanent. New parameters go at the end.
enum OscParam { oWave = 0, oWidth, oLevel, oMod, oSemi, oFine, oFilter, oPwm, kOscParams };
enum ParamIndex
{
    kVolume = 0,                    // dB, harmless
    kOsc1, kOsc2 = kOsc1 + kOscParams, kOsc3 = kOsc2 + kOscParams, kOscEnd = kOsc3 + kOscParams - 1,
    kCutoff, kReso, kFiltMode, kChip, kFiltEnv, kKeyTrack, kDrive, kStepped,
    kFiltA, kFiltD, kFiltS, kFiltR,
    kAmpA, kAmpD, kAmpS, kAmpR,
    kPlay, kGlide, kLegato, kVelLevel,
    kSpread, kCrunch, kBendRange,
    kTable, kTableSpeed, kTableOsc, kFrameRate,
    kMySteps, kMyLoop, kTrillSpeed, kTrillOct,
    kPwmRate, kPwmSpread, kPwmRetrig,
    kStepWave, kStepNote = kStepWave + 8, kStepLen = kStepNote + 8, kStepEnd = kStepLen + 7,
    MPC_MODFX_PARAMS(k),
    kNumParams
};
constexpr int osc(int i, int p) { return kOsc1 + i * kOscParams + p; }

enum Play { kPoly = 0, kMono, kOneChip, kTrill };
constexpr int kMaxVoices = 8, kChipNotes = 3, kTick = 8, kMaxHeld = 16;

enum ModSource { sOff = 0, sLfo1, sLfo2, sModEnv, sFiltEnv, sAmpEnv, sVel, sKey, sRandom, sWheel, sAfter, kNumSources };
enum ModDest {
    dOff = 0, dPitch, dCutoff, dReso, dLevel, dPan, dChorus, dDelay, dReverb, dL1Rate, dL2Rate,
    dWidth, dWidth1, dWidth2, dWidth3, dPitch1, dPitch2, dPitch3, dLevel1, dLevel2, dLevel3, dDrive, kNumDests
};

const char* const kFrameNames[] = {"50 Hz", "60 Hz", "100 Hz", "200 Hz"};
constexpr float kFrameHz[] = {50.0f, 60.0f, 100.0f, 200.0f};

// Table Speed and Trill Speed: 1 to 16 frames, then these. Positions are permanent.
constexpr int kFrameSpeeds = 16;
struct NoteSpeed { const char* name; double beats; };
constexpr NoteSpeed kNoteSpeeds[] = {
    {"1/64", 0.0625}, {"1/32T", 1.0 / 12.0}, {"1/32", 0.125}, {"1/16T", 1.0 / 6.0}, {"1/16", 0.25}, {"1/8T", 1.0 / 3.0},
    {"1/16D", 0.375}, {"1/8", 0.5}, {"1/4T", 2.0 / 3.0}, {"1/8D", 0.75}, {"1/4", 1.0}};
std::vector<std::string> speedNames()
{
    std::vector<std::string> n = {"1 frame"};
    for (int i = 2; i <= kFrameSpeeds; ++i) n.push_back(std::to_string(i) + " frames");
    for (const NoteSpeed& s : kNoteSpeeds) n.push_back(s.name);
    return n;
}

// How fast a table or a trill steps, read once per block.
struct Speed
{
    int frames = 1;                 // per step; 0 = in time with the song
    double perBeat = 4.0;           // steps in a beat, when in time
    void set(int choice)
    {
        frames = choice < kFrameSpeeds ? choice + 1 : 0;
        if (frames == 0) perBeat = 1.0 / kNoteSpeeds[clamp(choice - kFrameSpeeds, 0, 10)].beats;
    }
};
// A note's place between two steps, for a speed in time with the song. Steps fall on the song's grid; a note played just
// ahead of a grid line keeps its first step across it instead of losing it.
struct BeatClock
{
    double at = 0.0;
    void start(bool locked, double song) { at = locked ? song - std::floor(song) : 0.0; if (at > 0.5) at -= 1.0; }
    bool step(bool locked, double song, double inc)
    {
        const double from = at;
        at += inc;
        if (locked)
        {
            double off = (song - std::floor(song)) - (at - std::floor(at));
            off -= std::floor(off + 0.5);
            at += off;
            if (from >= 0.0 && at < from) at = from;            // never back over a line it has crossed
        }
        if (at < 1.0) return false;
        at -= 1.0; if (at >= 1.0) at = 0.0;
        return true;
    }
};

const CombinedWaves& combined() { static const CombinedWaves c; return c; }        // made on first use, in the constructor

struct Voice
{
    OscTrio trio;
    Filter filter;
    mpc::dsp::ModEnv amp, fenv;
    mpc::ModVoice mod;

    bool active = false, held = false, sustained = false, fresh = true;
    int  note = 60, tail = 0;
    uint32_t order = 0;
    float velocity = 0.0f, random = 0.0f;
    float pitch = 60.0f, target = 60.0f, glideStep = 0.0f;      // semitones

    float frame = 0.0f;                                         // the frame clock, 0..1
    int   step = 0, framesLeft = 1, stepWave = kOwnWave, stepNote = 0;
    int   trillAt = 0, trillLeft = 1;
    BeatClock tableClock, trillClock;                           // for speeds in time with the song
    bool  begin = false;                                        // a note has just started
    float pwm = 0.0f;                                           // the pulse sweep's own phase

    float m[kNumDests] = {};
    // What the audio loop uses, with a step per output sample
    float gain[3] = {}, gainStep[3] = {};
    float g = 0.05f, gStep = 0.0f, k = 1.0f, drive = 1.0f;
    float left = 0.707f, right = 0.707f, leftStep = 0.0f, rightStep = 0.0f;

    void silence()
    {
        active = held = sustained = false; fresh = true; tail = 0;
        amp.reset(); fenv.reset(); mod.reset(); filter.reset();
        for (int i = 0; i < 3; ++i) { gain[i] = gainStep[i] = 0.0f; trio.osc[i].held = 0.0f; }
    }
};

} // namespace

class ChipSynth : public mpc::Plugin
{
public:
    ChipSynth() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        combined();

        addParam(floatParam("volume", "Volume", -40.0f, 6.0f, 0.0f, "dB", 1));
        const std::vector<std::string> waves = {"Off", "Triangle", "Saw", "Pulse", "Noise", "Tri+Saw", "Tri+Pulse", "Saw+Pulse", "All Three"};
        for (int i = 1; i <= 3; ++i)
        {
            const std::string id = "o" + std::to_string(i), name = "Osc" + std::to_string(i) + " ";
            addParam(choiceParam((id + "wave").c_str(),  (name + "Wave").c_str(), waves, i == 1 ? kPulse : kOff));
            addParam(floatParam ((id + "width").c_str(), (name + "Width").c_str(), 2.0f, 98.0f, 50.0f, "%", 0));
            addParam(floatParam ((id + "level").c_str(), (name + "Level").c_str(), 0.0f, 100.0f, 80.0f, "%", 0));
            addParam(choiceParam((id + "mod").c_str(),   (name + "Mod").c_str(), {"Off", "Ring", "Sync", "Both"}, 0));
            addParam(intParam   ((id + "semi").c_str(),  (name + "Semi").c_str(), -36, 36, 0, "st"));
            addParam(floatParam ((id + "fine").c_str(),  (name + "Fine").c_str(), -50.0f, 50.0f, 0.0f, "ct", 0));
            addParam(boolParam  ((id + "filt").c_str(),  (name + "Filter").c_str(), true));
            addParam(floatParam ((id + "pwm").c_str(),   (name + "PWM").c_str(), 0.0f, 100.0f, 0.0f, "%", 0));
        }
        addParam(logParam   ("cutoff", "Cutoff", 30.0f, 16000.0f, 6000.0f, "", 0));
        addParam(floatParam ("reso", "Reso", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(choiceParam("fmode", "Filter Mode", {"LP", "BP", "HP", "Ntch"}, kLow));
        addParam(choiceParam("chip", "Chip", {"Old", "New"}, kOld));
        addParam(floatParam ("fenv", "Filter Env", -100.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("keytrk", "Key Track", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(floatParam ("drive", "Drive", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(boolParam  ("stepped", "Stepped", false));
        addParam(logParam   ("fa", "Filt Attack", 1.0f, 10000.0f, 2.0f, "ms", 0));
        addParam(logParam   ("fd", "Filt Decay", 1.0f, 10000.0f, 300.0f, "ms", 0));
        addParam(floatParam ("fs", "Filt Sustain", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam   ("fr", "Filt Release", 1.0f, 10000.0f, 200.0f, "ms", 0));
        addParam(logParam   ("aa", "Amp Attack", 1.0f, 10000.0f, 2.0f, "ms", 0));
        addParam(logParam   ("ad", "Amp Decay", 1.0f, 10000.0f, 400.0f, "ms", 0));
        addParam(floatParam ("as", "Amp Sustain", 0.0f, 100.0f, 75.0f, "%", 0));
        addParam(logParam   ("ar", "Amp Release", 1.0f, 10000.0f, 150.0f, "ms", 0));
        addParam(choiceParam("play", "Play", {"Poly", "Mono", "One Chip", "Key Trill"}, kPoly));
        addParam(floatParam ("glide", "Glide", 0.0f, 1000.0f, 0.0f, "ms", 0, 0.5f));
        addParam(boolParam  ("legato", "Legato", false));
        addParam(floatParam ("vellevel", "Vel>Level", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(floatParam ("spread", "Spread", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("crunch", "Crunch", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(intParam   ("bend", "Bend Range", 0, 24, 2, "st"));

        std::vector<std::string> tables = {"Off", "My Table"};
        for (const Table& t : kTables) tables.push_back(t.name);
        addParam(choiceParam("table", "Table", tables, 0));
        addParam(choiceParam("tspeed", "Table Speed", speedNames(), 0));
        addParam(choiceParam("tosc", "Table Osc", {"1", "1+2", "All"}, 0));
        addParam(choiceParam("frames", "Frame Rate", {kFrameNames[0], kFrameNames[1], kFrameNames[2], kFrameNames[3]}, 0));
        addParam(intParam   ("mysteps", "My Steps", 1, 8, 4));
        addParam(choiceParam("myloop", "Loop To", {"Hold", "Step 1", "Step 2", "Step 3", "Step 4", "Step 5", "Step 6", "Step 7", "Step 8"}, 1));
        addParam(choiceParam("trspeed", "Trill Speed", speedNames(), 0));
        addParam(intParam   ("troct", "Trill Octaves", 1, 3, 1));
        addParam(logParam   ("pwmrate", "PWM Rate", 0.02f, 20.0f, 0.6f, "Hz", 2));
        addParam(floatParam ("pwmspread", "PWM Spread", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(boolParam  ("pwmretrig", "PWM Retrig", false));

        std::vector<std::string> stepWaves = waves;
        stepWaves[0] = "Own"; stepWaves.push_back("Rest");
        auto each = [](const char* what, int i) { return std::string(what) + std::to_string(i); };
        for (int i = 1; i <= 8; ++i) addParam(choiceParam(each("swave", i).c_str(), ("Wave " + std::to_string(i)).c_str(), stepWaves, 0));
        for (int i = 1; i <= 8; ++i) addParam(intParam(each("snote", i).c_str(), ("Note " + std::to_string(i)).c_str(), -60, 60, 0, "st"));
        for (int i = 1; i <= 8; ++i) addParam(intParam(each("slen", i).c_str(), ("Length " + std::to_string(i)).c_str(), 1, 32, 1));

        mods_.addParams(*this,
            {"Off", "LFO 1", "LFO 2", "Mod Env", "Filt Env", "Amp Env", "Velocity", "Key", "Random", "Mod Wheel", "Aftertouch"},
            {"Off", "Pitch", "Cutoff", "Resonance", "Level", "Pan", "Chorus", "Delay", "Reverb", "LFO 1 Rate", "LFO 2 Rate",
             "Width", "Osc1 Width", "Osc2 Width", "Osc3 Width", "Pitch Osc1", "Pitch Osc2", "Pitch Osc3",
             "Osc1 Level", "Osc2 Level", "Osc3 Level", "Drive"});
        addPrograms();
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index == kCutoff)
        { char b[24]; std::snprintf(b, sizeof b, plain < 1000.0f ? "%.0f Hz" : "%.1f kHz", (double)(plain < 1000.0f ? plain : plain * 0.001f)); out = b; return true; }
        return mods_.formatValue(*this, index, plain, out);
    }

    void prepare(double sampleRate, int) override
    {
        sampleRate_ = (float)sampleRate;
        dcL_.prepare(sampleRate, 10.0f); dcR_.prepare(sampleRate, 10.0f);
        mods_.prepare(sampleRate, kTick);
        reset();
    }

    void reset() override
    {
        for (int i = 0; i < kMaxVoices; ++i) { voices_[i].silence(); voices_[i].trio.scatter((uint32_t)i + 11u); voices_[i].order = 0; }
        shared_.reset(); downL_.reset(); downR_.reset(); dcL_.reset(); dcR_.reset(); mods_.reset();
        tickLeft_ = 0; order_ = 0; numHeld_ = 0; pedal_ = false; lastPitch_ = -1.0f;
        bend_ = wheel_ = after_ = 0.0f; quiet_ = 0;
        play_ = getInt(kPlay);
        volume_ = mpc::dsp::dbToGain(get(kVolume));
    }

    void process(mpc::ProcessContext& ctx) override
    {
        readBlock(ctx);
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        int midi = 0;
        for (int at = 0; at < ctx.numFrames; )
        {
            if (tickLeft_ == 0)
            {
                while (midi < ctx.numMidiEvents && ctx.midi[midi].sampleOffset <= at) handleMidi(ctx.midi[midi++]);
                tickLeft_ = kTick;
                beat_ = blockBeat_ + (double)at * beatsPerSample_;
                control();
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
    // ----- settings, once per block ------------------------------------------------------------------
    struct OscSettings { int wave; float width, level, tune, pwm; bool filter; };

    void readBlock(const mpc::ProcessContext& ctx)
    {
        const float tickSec = (float)kTick / sampleRate_;
        for (int i = 0; i < 3; ++i)
        {
            OscSettings& o = osc_[i];
            o.wave = clamp(getInt(osc(i, oWave)), 0, kNumWaves - 1);
            o.width = get(osc(i, oWidth)) * 0.01f;
            o.level = get(osc(i, oLevel)) * 0.01f;
            o.tune = (float)getInt(osc(i, oSemi)) + get(osc(i, oFine)) * 0.01f;
            o.pwm = get(osc(i, oPwm)) * 0.01f;
            o.filter = getBool(osc(i, oFilter));
            const int mod = getInt(osc(i, oMod));
            for (Voice& v : voices_) { v.trio.ring[i] = (mod & 1) != 0; v.trio.sync[i] = (mod & 2) != 0; }
        }
        cutoff_ = std::log2(get(kCutoff)); reso_ = get(kReso) * 0.01f;
        mode_ = clamp(getInt(kFiltMode), 0, 3); chip_ = clamp(getInt(kChip), 0, 1);
        filtEnv_ = get(kFiltEnv) * 0.01f; keyTrack_ = get(kKeyTrack) * 0.01f; drive_ = get(kDrive) * 0.01f;
        stepped_ = getBool(kStepped);
        fset_.set(get(kFiltA), get(kFiltD), get(kFiltS) * 0.01f, get(kFiltR), tickSec);
        aset_.set(get(kAmpA), get(kAmpD), get(kAmpS) * 0.01f, get(kAmpR), tickSec);
        glideTicks_ = get(kGlide) * 0.001f / tickSec;
        legato_ = getBool(kLegato); velLevel_ = get(kVelLevel) * 0.01f;
        spread_ = get(kSpread) * 0.01f; bendRange_ = (float)getInt(kBendRange);
        const float crunch = get(kCrunch) * 0.01f;
        crunchStep_ = crunch > 0.0f ? std::exp2(-13.0f + 10.6f * crunch) : 0.0f;
        volumeTo_ = mpc::dsp::dbToGain(get(kVolume));

        frameInc_ = kFrameHz[clamp(getInt(kFrameRate), 0, 3)] * tickSec;
        tableSpeed_.set(getInt(kTableSpeed)); tableOscs_ = getInt(kTableOsc) + 1;
        trillSpeed_.set(getInt(kTrillSpeed)); trillOct_ = getInt(kTrillOct);
        const int t = getInt(kTable);
        if (t <= 0) table_.count = 0;
        else if (t >= 2) table_ = kTables[clamp(t - 2, 0, kNumTables - 1)];
        else
        {
            table_.count = clamp(getInt(kMySteps), 1, 8);
            table_.loop = getInt(kMyLoop) - 1;
            if (table_.loop >= table_.count) table_.loop = table_.count - 1;
            for (int i = 0; i < 8; ++i) table_.step[i] = {getInt(kStepWave + i), getInt(kStepNote + i), getInt(kStepLen + i)};
        }
        pwmInc_ = get(kPwmRate) * tickSec; pwmSpread_ = get(kPwmSpread) * 0.01f / 3.0f; pwmRetrig_ = getBool(kPwmRetrig);

        const mpc::Transport& t2 = ctx.transport;
        beatsPerSample_ = (t2.valid && t2.tempoValid && t2.bpm > 1.0 ? t2.bpm : 120.0) / 60.0 / (double)sampleRate_;
        locked_ = t2.valid && t2.playing && t2.ppqValid;
        blockBeat_ = locked_ ? t2.ppqPos : 0.0;

        mods_.readBlock(*this, ctx);

        const int play = getInt(kPlay);
        if (play != play_) { play_ = play; numHeld_ = 0; for (Voice& v : voices_) release(v); }
    }

    // ----- notes ---------------------------------------------------------------------------------------
    bool single() const { return play_ == kMono || play_ == kTrill; }

    void handleMidi(const mpc::MidiEvent& e)
    {
        if (e.isNoteOn()) noteOn(e.note(), (float)e.velocity() / 127.0f);
        else if (e.isNoteOff()) noteOff(e.note());
        else if (e.isPitchBend()) bend_ = (float)e.pitchBend() / 8192.0f;
        else if (e.isAftertouch()) after_ = (float)e.data[1] / 127.0f;
        else if (e.status() == 0xA0) after_ = (float)e.data[2] / 127.0f;
        else if (e.isAllNotesOff())
        {
            numHeld_ = 0; pedal_ = false;
            for (Voice& v : voices_) { v.sustained = false; release(v); }
        }
        else if (e.isController() && e.controller() == 1) wheel_ = (float)e.controllerValue() / 127.0f;
        else if (e.isController() && e.controller() == 64)
        {
            pedal_ = e.controllerValue() >= 64;
            if (!pedal_) for (Voice& v : voices_) if (v.sustained) { v.sustained = false; release(v); }
        }
    }

    void noteOn(int note, float velocity)
    {
        if (single())
        {
            dropHeld(note);
            if (numHeld_ == kMaxHeld) dropHeld(held_[0]);
            held_[numHeld_++] = note;
            Voice& v = voices_[0];
            const bool again = v.active && v.held && (legato_ || play_ == kTrill) && !v.sustained;
            v.sustained = false;
            if (again && play_ == kMono) slideTo(v, note);
            if (!again) start(v, play_ == kTrill ? lowestHeld() : note, velocity);
            return;
        }
        const int limit = play_ == kOneChip ? kChipNotes : kMaxVoices;
        int best = -1;
        for (int i = 0; i < limit; ++i) if (voices_[i].active && voices_[i].note == note) best = i;       // the same key again
        if (best < 0) for (int i = 0; i < limit; ++i) if (!voices_[i].active && (best < 0 || voices_[i].order < voices_[best].order)) best = i;
        for (int pass = 0; pass < 2 && best < 0; ++pass)                                                   // steal: released first, then the oldest
            for (int i = 0; i < limit; ++i)
                if ((pass == 1 || !voices_[i].held) && (best < 0 || voices_[i].order < voices_[best].order)) best = i;
        start(voices_[best], note, velocity);
    }

    void start(Voice& v, int note, float velocity)
    {
        const bool fresh = !v.active;
        v.active = v.held = true; v.sustained = false; v.tail = 0;
        v.order = ++order_; v.velocity = velocity; v.random = rng_.nextBipolar();
        if (fresh) { v.filter.reset(); v.fresh = true; if (play_ != kMono) lastPitch_ = -1.0f; }
        const bool glide = play_ == kMono && lastPitch_ >= 0.0f;
        if (glide && fresh) v.pitch = lastPitch_;
        v.note = note;
        if (glide) slideTo(v, note);
        else { v.pitch = v.target = (float)note; v.glideStep = 0.0f; lastPitch_ = (float)note; }
        v.amp.on(fresh); v.fenv.on(fresh); v.mod.noteOn(mods_, fresh);
        v.frame = 1.0f; v.step = -1; v.framesLeft = 0; v.trillAt = -1; v.trillLeft = 0; v.begin = true;     // the first tick starts frame 1
        if (pwmRetrig_) v.pwm = 0.0f;
    }

    void slideTo(Voice& v, int note)
    {
        v.note = note; v.target = lastPitch_ = (float)note;
        v.glideStep = glideTicks_ < 1.0f ? 0.0f : (v.target - v.pitch) / glideTicks_;
        if (v.glideStep == 0.0f) v.pitch = v.target;
    }

    void noteOff(int note)
    {
        if (single())
        {
            Voice& v = voices_[0];
            dropHeld(note);
            if (numHeld_ == 0) { if (v.held) letGo(v); }
            else if (play_ == kMono && v.note == note && !pedal_)
            {
                const int back = held_[numHeld_ - 1];
                if (legato_) slideTo(v, back); else start(v, back, v.velocity);
            }
            return;
        }
        for (Voice& v : voices_) if (v.active && v.held && v.note == note) letGo(v);
    }
    void letGo(Voice& v) { v.held = false; if (pedal_) v.sustained = true; else release(v); }
    void release(Voice& v) { v.held = false; v.sustained = false; if (v.active) { v.amp.off(); v.fenv.off(); v.mod.noteOff(); } }

    void dropHeld(int note)
    {
        int n = 0;
        for (int i = 0; i < numHeld_; ++i) if (held_[i] != note) held_[n++] = held_[i];
        numHeld_ = n;
    }
    int lowestHeld() const { int low = 127; for (int i = 0; i < numHeld_; ++i) if (held_[i] < low) low = held_[i]; return low; }
    int heldInOrder(int rank) const                         // the rank-th held key from the bottom
    {
        for (int i = 0; i < numHeld_; ++i)
        {
            int below = 0;
            for (int j = 0; j < numHeld_; ++j) if (held_[j] < held_[i]) ++below;
            if (below == rank) return held_[i];
        }
        return numHeld_ > 0 ? held_[0] : 60;
    }

    // ----- control, once per tick -------------------------------------------------------------------------
    void control()
    {
        mods_.tick();
        const Voice* newest = nullptr;
        for (Voice& v : voices_)
        {
            if (!v.active) continue;
            controlVoice(v);
            if (v.active && (newest == nullptr || v.order > newest->order)) newest = &v;
        }
        newest_ = newest;
        if (newest != nullptr) mods_.setShared(newest->m);
    }

    void controlVoice(Voice& v)
    {
        v.mod.tick(mods_);
        v.fenv.step(fset_); v.amp.step(aset_);
        if (v.amp.stage == mpc::dsp::ModEnv::kIdle)
        {
            // Let the filter ring out, for at most 0.1 s.
            if (v.tail == 0) v.tail = (int)(0.1f * sampleRate_ / (float)kTick) + 1;
            if (--v.tail <= 1 || (v.filter.quiet() && v.gain[0] + v.gain[1] + v.gain[2] < 1.0e-5f)) { v.silence(); return; }
        }

        v.frame += frameInc_;
        const bool newFrame = v.frame >= 1.0f;
        if (newFrame) { v.frame -= 1.0f; if (v.frame >= 1.0f) v.frame = 0.0f; }
        const bool moved = steps(v, newFrame);

        v.pwm += pwmInc_; if (v.pwm >= 1.0f) v.pwm -= 1.0f;
        if (v.glideStep != 0.0f)
        {
            v.pitch += v.glideStep;
            if (v.glideStep > 0.0f ? v.pitch >= v.target : v.pitch <= v.target) { v.pitch = v.target; v.glideStep = 0.0f; }
        }

        const float src[kNumSources] = {0.0f, v.mod.lfo[0], v.mod.lfo[1], v.mod.env.value, v.fenv.value, v.amp.value, v.velocity,
                                        ((float)v.note - 60.0f) / 24.0f, v.random, wheel_, after_};
        mods_.matrix.apply(src, v.m, kNumDests);
        if (!stepped_ || newFrame || moved || v.fresh) shape(v);

        // Levels always move smoothly.
        const float level = 0.5f * v.amp.value * (1.0f - velLevel_ + velLevel_ * v.velocity * v.velocity)
                          * clamp(1.0f + v.m[dLevel], 0.0f, 2.0f);
        for (int i = 0; i < 3; ++i)
            v.gainStep[i] = (level * clamp(osc_[i].level + v.m[dLevel1 + i], 0.0f, 1.5f) - v.gain[i]) / (float)kTick;
        static const float kPlace[kMaxVoices] = {-0.6f, 0.6f, -1.0f, 1.0f, -0.25f, 0.25f, -0.8f, 0.8f};
        const float place = (single() ? 0.0f : kPlace[&v - voices_] * spread_) + v.m[dPan];
        float l, r;
        mpc::dsp::equalPowerPan(place, l, r);
        if (v.fresh) { v.left = l; v.right = r; }
        v.leftStep = (l - v.left) / (float)kTick; v.rightStep = (r - v.right) / (float)kTick;
        v.fresh = false;
    }

    // The trill and the table, each on the frame clock or on the song's. True when either moved.
    bool steps(Voice& v, bool newFrame)
    {
        const bool trill = due(v, trillSpeed_, v.trillClock, newFrame), table = due(v, tableSpeed_, v.tableClock, newFrame);
        v.begin = false;
        if (trill) trillStep(v);
        if (table) tableStep(v);
        return trill || table;
    }
    bool due(const Voice& v, const Speed& s, BeatClock& c, bool newFrame) const
    {
        const double song = beat_ * s.perBeat;
        if (v.begin) { c.start(locked_, song); return true; }
        if (s.frames > 0) return newFrame;
        return c.step(locked_, song, (double)kTick * beatsPerSample_ * s.perBeat);
    }

    void trillStep(Voice& v)
    {
        if (play_ == kTrill && --v.trillLeft <= 0 && numHeld_ > 0)
        {
            v.trillLeft = trillSpeed_.frames > 0 ? trillSpeed_.frames : 1;
            v.trillAt = (v.trillAt + 1) % (numHeld_ * trillOct_);
            v.pitch = v.target = (float)(heldInOrder(v.trillAt % numHeld_) + 12 * (v.trillAt / numHeld_));
            v.glideStep = 0.0f;
        }
    }

    void tableStep(Voice& v)
    {
        if (table_.count == 0) { v.stepWave = kOwnWave; v.stepNote = 0; v.step = -1; v.framesLeft = 0; return; }
        if (--v.framesLeft <= 0)
        {
            if (v.step + 1 < table_.count) ++v.step;
            else if (table_.loop >= 0) v.step = table_.loop;
            else v.step = table_.count - 1;
            v.framesLeft = table_.step[v.step].frames * (tableSpeed_.frames > 0 ? tableSpeed_.frames : 1);
        }
        v.stepWave = table_.step[v.step].wave; v.stepNote = table_.step[v.step].note;
    }

    // Pitch, wave, width and filter.
    void shape(Voice& v)
    {
        const float base = v.pitch + bend_ * bendRange_ + v.m[dPitch], perSample = 0.5f / sampleRate_;     // at twice the rate
        for (int i = 0; i < 3; ++i)
        {
            const OscSettings& o = osc_[i];
            Osc& w = v.trio.osc[i];
            const bool tabled = i < tableOscs_ && o.wave != kOff;
            const float note = base + o.tune + v.m[dPitch1 + i] + (tabled ? (float)v.stepNote : 0.0f);
            w.inc = clamp(440.0f * std::exp2((note - 69.0f) * (1.0f / 12.0f)) * perSample, 1.0e-6f, 0.45f);
            int wave = o.wave;
            if (tabled && v.stepWave == kRest) wave = kOff;
            else if (tabled && v.stepWave != kOwnWave) wave = v.stepWave;
            float p = v.pwm + pwmSpread_ * (float)i; p -= std::floor(p);
            const float sweep = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
            w.setWave(wave, clamp(o.width + 0.45f * o.pwm * sweep + 0.45f * (v.m[dWidth] + v.m[dWidth1 + i]), 0.02f, 0.98f), chip_, combined());
        }
        const float octaves = cutoff_ + 6.0f * filtEnv_ * v.fenv.value + keyTrack_ * (v.pitch - 60.0f) * (1.0f / 12.0f) + 5.0f * v.m[dCutoff];
        const float hz = clamp(Filter::cutoffHz(std::exp2(clamp(octaves, 4.0f, 14.5f)), chip_), 20.0f, 0.42f * 2.0f * sampleRate_);
        const float g = std::tan(mpc::dsp::kPi * hz * perSample);
        if (v.fresh) v.g = g;
        v.gStep = (g - v.g) / (float)kTick;
        v.k = Filter::damping(clamp(reso_ + 0.8f * v.m[dReso], 0.0f, 1.0f), chip_);
        const float d = clamp(drive_ + v.m[dDrive], 0.0f, 1.0f);
        v.drive = 1.0f + 7.0f * d * d;
    }

    // ----- audio ---------------------------------------------------------------------------------------------
    void render(float* L, float* R, int len)
    {
        float hiL[2 * kTick] = {}, hiR[2 * kTick] = {}, chipIn[2 * kTick] = {};
        const bool one = play_ == kOneChip;
        bool sounding = false;
        for (Voice& v : voices_)
        {
            if (!v.active) continue;
            sounding = true;
            const float makeup = 1.0f / (0.45f + 0.55f * v.drive);
            for (int i = 0; i < len; ++i)
            {
                for (int k = 0; k < 3; ++k) v.gain[k] += v.gainStep[k];
                v.g += v.gStep; v.left += v.leftStep; v.right += v.rightStep;
                for (int h = 2 * i; h < 2 * i + 2; ++h)
                {
                    float y[3], in = 0.0f, dry = 0.0f;
                    v.trio.step(y);
                    for (int k = 0; k < 3; ++k) (osc_[k].filter ? in : dry) += v.gain[k] * y[k];
                    if (one) chipIn[h] += in;
                    else dry += makeup * v.filter.process(v.drive * in, v.g, v.k, mode_, chip_);
                    hiL[h] += v.left * dry; hiR[h] += v.right * dry;
                }
            }
            if (tickLeft_ == 0) v.gStep = 0.0f;         // with Stepped on, the next tick may not set it
        }
        if (one)
        {
            if (newest_ != nullptr) { sharedG_ = newest_->g; sharedK_ = newest_->k; sharedDrive_ = newest_->drive; }
            if (sounding || !shared_.quiet())
            {
                const float makeup = 0.70710678f / (0.45f + 0.55f * sharedDrive_);
                for (int h = 0; h < 2 * len; ++h)
                {
                    chipG_ += 0.03f * (sharedG_ - chipG_);
                    const float y = makeup * shared_.process(sharedDrive_ * chipIn[h], chipG_, sharedK_, mode_, chip_);
                    hiL[h] += y; hiR[h] += y;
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
        mods_.effects(L, R, len);
        for (int i = 0; i < len; ++i)
        {
            volume_ += 0.002f * (volumeTo_ - volume_);
            const float a = L[i], b = R[i];
            quiet_ = !sounding && std::fabs(a) + std::fabs(b) < 1.0e-6f ? quiet_ + 1 : 0;
            if (quiet_ > 4000) { quiet_ = 4001; dcL_.reset(); dcR_.reset(); L[i] = R[i] = 0.0f; continue; }
            L[i] = mpc::dsp::flushDenormal(mpc::dsp::softClip(dcL_.process(a * volume_)));
            R[i] = mpc::dsp::flushDenormal(mpc::dsp::softClip(dcR_.process(b * volume_)));
        }
    }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Chip Synth"; i.vendor = "Groundswell";
        i.uniqueId = MPC_FOURCC('G', 'A', 'P', 'z');        // the same as "uid" in plugin.json
        i.version = 1210; i.isInstrument = true; i.numInputs = 0; i.numOutputs = 2;
        return i;
    }

    void addPrograms();

    Voice voices_[kMaxVoices];
    OscSettings osc_[3] = {};
    mpc::ModFx mods_;
    mpc::dsp::ModEnvSettings aset_, fset_;
    Table table_ = {"", 0, -1, {}};
    Filter shared_;
    HalfBand downL_, downR_;
    mpc::dsp::DCBlocker dcL_, dcR_;
    mpc::dsp::Xorshift32 rng_{0x51D6581u};
    const Voice* newest_ = nullptr;

    float sampleRate_ = 44100.0f, volume_ = 1.0f, volumeTo_ = 1.0f;
    float cutoff_ = 12.0f, reso_ = 0.2f, filtEnv_ = 0.0f, keyTrack_ = 0.0f, drive_ = 0.0f;
    float glideTicks_ = 0.0f, velLevel_ = 0.5f, spread_ = 0.0f, bendRange_ = 2.0f, crunchStep_ = 0.0f;
    float frameInc_ = 0.01f, pwmInc_ = 0.0f, pwmSpread_ = 0.0f;
    float bend_ = 0.0f, wheel_ = 0.0f, after_ = 0.0f, lastPitch_ = -1.0f;
    float sharedG_ = 0.05f, sharedK_ = 1.0f, sharedDrive_ = 1.0f, chipG_ = 0.05f;
    int   mode_ = 0, chip_ = 0, play_ = 0, tableOscs_ = 1, trillOct_ = 1;
    Speed tableSpeed_, trillSpeed_;
    double beat_ = 0.0, blockBeat_ = 0.0, beatsPerSample_ = 0.0;
    int   tickLeft_ = 0, quiet_ = 0, held_[kMaxHeld] = {}, numHeld_ = 0;
    uint32_t order_ = 0;
    bool  stepped_ = false, legato_ = false, pwmRetrig_ = false, pedal_ = false, locked_ = false;
};

// The built-in programs are written in bank.txt; tools/bank.py turns it into Bank.inc.
void ChipSynth::addPrograms()
{
#include "Bank.inc"
}

MPC_PLUGIN_ENTRY(ChipSynth)
