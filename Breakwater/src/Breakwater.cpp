// Breakwater - a guitar amp, from glassy cleans to singing leads, with the pedal, the room and a second amp
// beside it. Groundswell, MIT.
//
// Signal flow (one guitar in: left and right are summed, (L + R) / 2):
//
//   in L+R -> Gate -> Input gain -> Comp (gentle peak compressor) -> coupling high-pass -> Vibrato (pitch)
//          -> Boost pedal (Clean, Screamer or Treble; 2x oversampled)
//          -> amp A, and amp B beside it when Two Amps is on. Each amp (AmpChannel.h):
//               Bright -> [ 2x oversampled: stage 1 -> (Lead: an extra stage) -> Gain -> stage 2
//                 -> tone stack (the passive bass/middle/treble circuit, Yeh & Smith)
//                 -> Chime (presence peak + a little even-harmonic "shimmer" on the upper mids)
//                 -> Master -> power stage (soft push-pull clip on a sagging supply rail) ]
//               -> Tremolo -> Cone (speaker breakup) -> Cabinet (Mic, Distance)
//          -> Width, Balance and Spread place the two amps (or one amp and its late copy) -> + Room (stereo) -> + Spring reverb (stereo) -> Output -> L, R
//
// Voice picks the character of the whole amp: tone-stack component values, how hard stage 1 is
// pushed, the bias (even harmonics) of each stage, interstage brightness, the Chime frequency and
// how much the power stage sags. "American" is the clean, scooped, big-headroom amp; "British" the
// chimey, mid-forward one that breaks up earlier; "Boutique" the fat, touch-sensitive edge; "Tweed" the
// raw little one that is never quite clean; "Lead" has a third gain stage for sustain.
//
// Swell (hold) turns Gain, Master and the level into the amp up to the top over Swell Time; letting go drops back.
//
// Everything after Trem Rate came with 1.2 and is off by default: a song saved before then sounds the same.
//
// No per-sample transcendental functions: the shapers are rational (fastTanh); every exp/pow/log
// runs per block (coefficients) or every 16 samples (the compressor and the gate).

#include "mpc_plugin.h"
#include "dsp/biquad.h"
#include "dsp/math.h"
#include "dsp/tempo.h"

#include "AmpParts.h"
#include "AmpChannel.h"
#include "Front.h"
#include "Spring.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace mpc::dsp;
using namespace bw;

// Parameter order is permanent: append new ones at the end.
enum ParamIndex
{
    kOutput = 0,   // dB after everything. Parameter 0: the host nudges it on load, so it does nothing else
    kInput,        // dB into the amp: sets where your playing sits against the breakup point
    kComp,         // % gentle compression before the preamp (evens pick strokes)
    kVoice,        // American / British / Boutique / Tweed / Lead
    kGain,         // 0..10 preamp gain (how hard stage 2 is driven)
    kBright,       // bright switch: treble boost, strongest at low Gain
    kBass,         // 0..10 tone stack (audio-taper pot)
    kMiddle,       // 0..10 tone stack
    kTreble,       // 0..10 tone stack
    kChime,        // 0..10 upper-mid presence and class-A shimmer
    kSag,          // 0..10 supply sag: compression and bloom when you hit hard
    kMaster,       // 0..10 drive into the power stage (output is roughly compensated)
    kCab,          // 1x12 / 2x12 / 4x12 / Direct / 1x10 / 2x12 Alnico
    kMic,          // % 0 = centre of the cone (bright), 100 = edge (darker, rounder)
    kDistance,     // cm from the grille: proximity bass up close, floor bounce and less top further back
    kDwell,        // 0..10 how hard the spring is driven, and how long it rings
    kRevTone,      // 0..10 the reverb's brightness
    kRevMix,       // % reverb level
    kTremMode,     // Smooth / Opto / Harmonic
    kTremDepth,    // % 0 = off
    kTremSync,     // Free / Sync
    kTremRate,     // 0..1: 0.5..12 Hz free, or 2 bars..1/32 synced
    // ---- 1.2 ----
    kGate,         // % 0 = off. Quiets hum and hiss between notes; higher closes sooner
    kBoost,        // the pedal's switch
    kBoostType,    // Clean / Screamer / Treble
    kBoostDrive,   // 0..10
    kBoostTone,    // 0..10, 5 = as it is
    kBoostLevel,   // dB into the amp
    kTwoAmps,      // a second amp on the other side
    kVoiceB,       // its voice
    kGainB,        // its gain (the other knobs are shared)
    kCabB,         // its cabinet
    kWidth,        // % 0 = both in the middle, 100 = one on each side
    kBalance,      // -100 = only amp A, 100 = only amp B
    kRoom,         // % the room round the cabinets
    kCone,         // % how easily the speaker itself breaks up
    kVibrato,      // % pitch vibrato, 0 = off, 100 = half a semitone either way
    kVibSync,      // Free / Sync
    kVibRate,      // 0..1, as Trem Rate
    kSwell,        // hold button: everything up, let go to drop back
    kSwellTime,    // how long the way up takes
    kGlow,         // display: how hard the power stage is working
    // ---- 1.3 ----
    kSpread,       // ms the second side is behind the first. 0 = Auto: set by Width with Two Amps, nothing with one
    kNumParams
};

// ---- Tremolo rates ----------------------------------------------------------------------------
struct SyncDiv { const char* name; float beats; };
constexpr SyncDiv kSyncDivs[] = {
    {"2 bars", 8.0f}, {"1 bar", 4.0f}, {"1/2", 2.0f}, {"1/4D", 1.5f}, {"1/4", 1.0f}, {"1/8D", 0.75f},
    {"1/4T", 0.66667f}, {"1/8", 0.5f}, {"1/8T", 0.33333f}, {"1/16", 0.25f}, {"1/16T", 0.16667f}, {"1/32", 0.125f}
};
constexpr int kNumSyncDivs = (int)(sizeof(kSyncDivs) / sizeof(kSyncDivs[0]));
inline int syncIndex(float r) { return mpc::clamp((int)std::lround(r * (kNumSyncDivs - 1)), 0, kNumSyncDivs - 1); }
inline float syncPos(int i) { return (float)i / (float)(kNumSyncDivs - 1); }
inline float freeHz(float r) { return 0.5f * std::pow(24.0f, mpc::clamp(r, 0.0f, 1.0f)); }
inline float freePos(float hz) { return std::log(hz / 0.5f) / std::log(24.0f); }

constexpr int kCompTick = 16;

// ---- Swell ----
constexpr float kSwellBeats[3] = {0.0f, 1.0f, 2.0f};          // Instant, 1/4, 1/2; then bars
constexpr float kSwellMs = 40.0f, kSwellBackMs = 120.0f;      // Instant, and the way back
constexpr float kSwellInDb = 6.0f;                            // extra level into the amp at the top

} // namespace

class Breakwater : public mpc::Plugin
{
public:
    Breakwater() : mpc::Plugin(makeInfo())
    {
        addParam(mpc::floatParam ("output",    "Output",     -24.0f, 12.0f, -2.0f, "", 1));    // "dB" from formatValue
        addParam(mpc::floatParam ("input",     "Input",      -12.0f, 18.0f, 0.0f, "", 1));     // "dB" from formatValue
        addParam(mpc::floatParam ("comp",      "Comp",       0.0f, 100.0f, 15.0f, "%", 0));
        addParam(mpc::choiceParam("voice",     "Voice",      {"American", "British", "Boutique", "Tweed", "Lead"}, kBritish));
        addParam(mpc::floatParam ("gain",      "Gain",       0.0f, 10.0f, 6.0f, "", 1));
        addParam(mpc::boolParam  ("bright",    "Bright",     true));
        addParam(mpc::floatParam ("bass",      "Bass",       0.0f, 10.0f, 4.5f, "", 1));
        addParam(mpc::floatParam ("middle",    "Middle",     0.0f, 10.0f, 6.0f, "", 1));
        addParam(mpc::floatParam ("treble",    "Treble",     0.0f, 10.0f, 6.0f, "", 1));
        addParam(mpc::floatParam ("chime",     "Chime",      0.0f, 10.0f, 6.0f, "", 1));
        addParam(mpc::floatParam ("sag",       "Sag",        0.0f, 10.0f, 5.0f, "", 1));
        addParam(mpc::floatParam ("master",    "Master",     0.0f, 10.0f, 6.0f, "", 1));
        addParam(mpc::choiceParam("cab",       "Cab",        cabNames(), k2x12));
        addParam(mpc::floatParam ("mic",       "Mic",        0.0f, 100.0f, 30.0f, "", 0));     // text from formatValue
        addParam(mpc::logParam   ("distance",  "Distance",   2.0f, 100.0f, 15.0f, "", 0));     // text from formatValue
        addParam(mpc::floatParam ("dwell",     "Dwell",      0.0f, 10.0f, 3.0f, "", 1));
        addParam(mpc::floatParam ("rev_tone",  "Rev Tone",   0.0f, 10.0f, 5.0f, "", 1));
        addParam(mpc::floatParam ("rev_mix",   "Rev Mix",    0.0f, 100.0f, 12.0f, "%", 0));
        addParam(mpc::choiceParam("trem_mode", "Trem Mode",  {"Smooth", "Opto", "Harmonic"}, kSmooth));
        addParam(mpc::floatParam ("trem_depth","Trem Depth", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::choiceParam("trem_sync", "Trem Sync",  {"Free", "Sync"}, 1));
        addParam(mpc::floatParam ("trem_rate", "Trem Rate",  0.0f, 1.0f, syncPos(7), "", 3));   // text from formatValue


        // ---- 1.2: everything here starts switched off ----
        addParam(mpc::floatParam ("gate",      "Gate",       0.0f, 100.0f, 0.0f, "", 0));     // text from formatValue
        addParam(mpc::boolParam  ("boost",     "Boost",      false));
        addParam(mpc::choiceParam("boosttype", "Boost Type", {"Clean", "Screamer", "Treble"}, Boost::kScreamer));
        addParam(mpc::floatParam ("boostdrive","Boost Drive",0.0f, 10.0f, 4.0f, "", 1));
        addParam(mpc::floatParam ("boosttone", "Boost Tone", 0.0f, 10.0f, 5.0f, "", 1));
        addParam(mpc::floatParam ("boostlevel","Boost Level",-12.0f, 18.0f, 3.0f, "", 1));     // "dB" from formatValue
        addParam(mpc::boolParam  ("twoamps",   "Two Amps",   false));
        addParam(mpc::choiceParam("voiceb",    "Voice B",    {"American", "British", "Boutique", "Tweed", "Lead"}, kAmerican));
        addParam(mpc::floatParam ("gainb",     "Gain B",     0.0f, 10.0f, 4.0f, "", 1));
        addParam(mpc::choiceParam("cabb",      "Cab B",      cabNames(), k1x12));
        addParam(mpc::floatParam ("width",     "Width",      0.0f, 100.0f, 80.0f, "%", 0));
        addParam(mpc::floatParam ("balance",   "Balance",    -100.0f, 100.0f, 0.0f, "", 0));   // text from formatValue
        addParam(mpc::floatParam ("room",      "Room",       0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::floatParam ("cone",      "Cone",       0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::floatParam ("vibrato",   "Vibrato",    0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::choiceParam("vibsync",   "Vib Sync",   {"Free", "Sync"}, 0));
        addParam(mpc::floatParam ("vibrate",   "Vib Rate",   0.0f, 1.0f, freePos(5.0f), "", 3));   // text from formatValue
        {
            mpc::Param b = mpc::boolParam("swell", "Swell", false);
            b.saved = false;                                   // a song never loads with a finger on the button
            addParam(b);
        }
        addParam(mpc::choiceParam("swelltime", "Swell Time", {"Instant", "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars"}, 3));
        {
            mpc::Param m = mpc::floatParam("glow", "Glow", 0.0f, 1.0f, 0.0f, "", 2);
            m.automatable = false; m.saved = false;
            addParam(m);
        }

        // ---- 1.3 ----
        addParam(mpc::floatParam ("spread",    "Spread",     0.0f, 25.0f, 0.0f, "", 1));       // text from formatValue

        // Written in bank.txt; tools/bank.py turns it into Bank.inc.
#include "Bank.inc"
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = (float)sampleRate;
        hb_.design();
        spring_.prepare(sr_);
        room_.prepare(sr_);
        gate_.prepare(sr_);
        boost_.prepare(2.0f * sr_);
        vib_.prepare(sr_);
        apart_.prepare(sr_);
        ampA_.prepare(sr_);
        ampB_.prepare(sr_);

        inHp_.set(40.0f, sr_);
        compAtt_ = onePoleCoeff(1.5f, sr_);
        compRel_ = onePoleCoeff(120.0f, sr_);
        glide_ = onePoleCoeff(12.0f, sr_);
        optoAtt_ = onePoleCoeff(3.0f, sr_);
        optoRel_ = onePoleCoeff(30.0f, sr_);
        fade_ = 1.0f / (0.012f * sr_);
        reset();
    }

    void reset() override
    {
        inHp_.reset();
        gate_.reset(); vib_.reset(); pedalUp_.reset(); room_.reset(); spring_.reset();
        ampA_.reset(); ampB_.reset();
        springOn_ = roomOn_ = pedalOn_ = false;
        compEnv_ = 0.0f; compG_ = 1.0f; compStep_ = 0.0f; compCount_ = 0;
        optoEnv_ = 0.0f;
        tremPhase_ = 0.0;
        swell_ = 0.0f;
        pedalMix_ = getBool(kBoost) ? 1.0f : 0.0f;
        two_ = getBool(kTwoAmps) ? 1.0f : 0.0f;
        late_ = get(kSpread) > 0.0f ? 1.0f : 0.0f;

        // Snap every smoothed control to its target, so a load starts settled.
        snapControls_ = true;
        updateControls(0);
        snapControls_ = false;
        boost_.reset();
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1) return;
        clock(ctx);
        moveSwell(n);
        updateControls(n);

        const float* inL = (ctx.inputs && ctx.numInputs > 0) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.inputs && ctx.numInputs > 1) ? ctx.inputs[1] : nullptr;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;

        const bool tremOn = tremDepthT_ > 0.0f || tremDepth_.v > 1.0e-4f;
        const bool revOn = revMixT_ > 0.0f || revWet_.v > 1.0e-5f;
        if (!revOn && springOn_) spring_.reset();
        springOn_ = revOn;
        const bool roomOn = roomT_ > 0.0f || roomWet_.v > 1.0e-5f;
        if (!roomOn && roomOn_) room_.reset();
        roomOn_ = roomOn;
        const float pedalT = getBool(kBoost) ? 1.0f : 0.0f, twoT = getBool(kTwoAmps) ? 1.0f : 0.0f;
        const bool pedalOn = pedalT > 0.0f || pedalMix_ > 0.0f;
        if (pedalOn && !pedalOn_) { pedalUp_.reset(); boost_.reset(); ampA_.bright2.reset(); ampB_.bright2.reset(); }
        pedalOn_ = pedalOn;
        const bool twoOn = twoT > 0.0f || two_ > 0.0f;
        const float spread = get(kSpread), lateT = spread > 0.0f ? 1.0f : 0.0f;
        const bool sides = twoOn || lateT > 0.0f || late_ > 0.0f;
        const bool gateOn = gateT_ > 0.0f || gate_.g < 0.999f;
        const bool vibOn = vib_.active();
        const bool harmonic = tremMode_ == kHarmonic;

        // In chunks the spring can take at once: the front end into x_, then the amps, then the mix.
        for (int start = 0; start < n; start += SpringReverb::kBlock)
        {
            const int m = std::min(SpringReverb::kBlock, n - start);

            // ---- gate, input, compressor, vibrato (base rate) ----
            for (int j = 0; j < m; ++j)
            {
                const int i = start + j;
                const float l = inL ? inL[i] : 0.0f;
                const float r = inR ? inR[i] : l;
                float x = 0.5f * (l + r);
                if (gateOn) x = gate_.process(x);
                x *= inGain_.step(inGainT_, glide_);
                const float ax = std::fabs(x);
                compEnv_ += (ax > compEnv_ ? compAtt_ : compRel_) * (ax - compEnv_);
                if (--compCount_ <= 0) { compCount_ = kCompTick; compStep_ = (compTarget() - compG_) / (float)kCompTick; }
                compG_ += compStep_;
                x *= compG_;
                x = inHp_.process(x);
                if (vibOn) x = vib_.process(x);
                x_[j] = x;
            }

            // ---- the Boost pedal, at the 2x rate ----
            if (pedalOn)
                for (int j = 0; j < m; ++j)
                {
                    float u0, u1;
                    pedalUp_.process(x_[j], hb_, u0, u1);
                    pedal_[2 * j] = boost_.process(u0);
                    pedal_[2 * j + 1] = boost_.process(u1);
                    pedalMix_ = pedalMix_ < pedalT ? std::min(pedalT, pedalMix_ + fade_) : std::max(pedalT, pedalMix_ - fade_);
                    pmix_[j] = pedalMix_;
                }

            // ---- the amps ----
            if (tremOn) for (int j = 0; j < m; ++j) trem_[j] = tremolo();
            const TremStep* trem = tremOn ? trem_ : nullptr;
            const float* pedal = pedalOn ? pedal_ : nullptr;
            ampA_.process(x_, pedal, pmix_, trem, harmonic, hb_, a_, m);
            if (twoOn) ampB_.process(x_, pedal, pmix_, trem, harmonic, hb_, b_, m);

            // Where the amps stand: one alone sits in the middle; with two, Width moves them apart.
            // With Spread on, one amp's own late copy stands where the second amp would.
            if (!sides) for (int j = 0; j < m; ++j) { l_[j] = r_[j] = mono_[j] = a_[j]; }
            else
                for (int j = 0; j < m; ++j)
                {
                    // a second amp that was just switched on warms up for a moment before it is heard
                    if (warm_ > 0) --warm_;
                    else two_ = two_ < twoT ? std::min(twoT, two_ + fade_) : std::max(twoT, two_ - fade_);
                    if (warmLate_ > 0) --warmLate_;
                    else late_ = late_ < lateT ? std::min(lateT, late_ + fade_) : std::max(lateT, late_ - fade_);
                    const float s = std::max(two_, late_);
                    const float w = width_.step(widthT_, glide_), ga = balA_.step(balAT_, glide_), gb = s * balB_.step(balBT_, glide_);
                    const float a = a_[j], other = two_ >= 1.0f ? b_[j] : two_ > 0.0f ? a + two_ * (b_[j] - a) : a;
                    const float b = gb * apart_.process(other, w, spread);
                    l_[j] = a * (1.0f - s * (1.0f - ga * (0.5f + 0.5f * w))) + b * (0.5f - 0.5f * w);
                    r_[j] = a * (1.0f - s * (1.0f - ga * (0.5f - 0.5f * w))) + b * (0.5f + 0.5f * w);
                    // What the room and the spring hear. One amp goes to them without its copy, which would hollow it out.
                    const float both = 0.5f * (l_[j] + r_[j]) * (1.0f + two_ * 0.5f);
                    mono_[j] = two_ >= 1.0f ? both : a + two_ * (both - a);
                }

            // ---- room, spring and output ----
            if (roomOn_)
                for (int j = 0; j < m; ++j)
                {
                    float wl, wr;
                    room_.process(mono_[j], wl, wr);
                    const float wet = roomWet_.step(roomT_, glide_), dry = 1.0f - 0.25f * wet;
                    l_[j] = l_[j] * dry + wet * wl;
                    r_[j] = r_[j] * dry + wet * wr;
                }
            if (springOn_) spring_.processBlock(mono_, wetL_, wetR_, m);
            for (int j = 0; j < m; ++j)
            {
                const int i = start + j;
                const float og = outGain_.step(outGainT_, glide_);
                const float dry = revDry_.step(revDryT_, glide_);
                const float wet = revWet_.step(revWetT_, glide_);
                float yl = l_[j] * dry, yr = r_[j] * dry;
                if (springOn_) { yl += wet * wetL_[j]; yr += wet * wetR_[j]; }
                outL[i] = yl * og;
                if (outR) outR[i] = yr * og;
            }
        }
        showGlow(twoOn);
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char b[32];
        switch (index)
        {
            case kOutput: case kInput: case kBoostLevel:
                std::snprintf(b, sizeof(b), "%+.1f dB", (double)v);
                if (std::fabs(v) < 0.05f) std::snprintf(b, sizeof(b), "0.0 dB");
                out = b; return true;
            case kGate:
                if (v < 0.5f) out = "Off"; else { std::snprintf(b, sizeof(b), "%.0f%%", (double)v); out = b; }
                return true;
            case kSpread:
                if (v < 0.05f) out = getBool(kTwoAmps) ? "Auto" : "Off";
                else { std::snprintf(b, sizeof(b), "%.1f ms", (double)v); out = b; }
                return true;
            case kBalance:
                if (std::fabs(v) < 0.5f) out = "Equal";
                else { std::snprintf(b, sizeof(b), "%c +%.0f%%", v < 0.0f ? 'A' : 'B', (double)std::fabs(v)); out = b; }
                return true;
            case kMic:
                if (v < 2.5f) out = "Centre";
                else if (v > 97.5f) out = "Edge";
                else { std::snprintf(b, sizeof(b), "%.0f%% edge", (double)v); out = b; }
                return true;
            case kDistance:
                std::snprintf(b, sizeof(b), "%.0f cm", (double)v); out = b; return true;
            case kTremRate: case kVibRate:
                if (getInt(index == kTremRate ? kTremSync : kVibSync) == 1) out = kSyncDivs[syncIndex(v)].name;
                else { std::snprintf(b, sizeof(b), "%.1f Hz", (double)freeHz(v)); out = b; }
                return true;
            default: return false;
        }
    }

private:
    static std::vector<std::string> cabNames() { return {"1x12", "2x12", "4x12", "Direct", "1x10", "2x12 Alnico"}; }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name           = "Breakwater";
        info.vendor         = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId       = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version        = 1300;            // 1.3.0.0
        info.isInstrument   = false;
        info.numInputs      = 2;
        info.numOutputs     = 2;
        info.latencySamples = kOversampleLatency;
        info.tailSamples    = 5 * 44100;       // the spring at full Dwell
        return info;
    }
    static constexpr char kUid[5] = "GAxC";

    float compTarget() const
    {
        if (compAmt_ < 0.005f) return 1.0f;
        const float lvl = gainToDb(compEnv_ + 1.0e-9f);
        return dbToGain(compGr(lvl) + compMakeup_);
    }
    // Gain change (dB, <= 0) for a peak level, with a soft knee.
    float compGr(float lvlDb) const
    {
        const float over = lvlDb - compThr_, knee = 8.0f;
        const float slope = 1.0f / compRatio_ - 1.0f;
        if (over <= -0.5f * knee) return 0.0f;
        if (over < 0.5f * knee) return slope * (over + 0.5f * knee) * (over + 0.5f * knee) / (2.0f * knee);
        return slope * over;
    }

    // The tremolo's next step, for both amps.
    TremStep tremolo()
    {
        const float depth = tremDepth_.step(tremDepthT_, glide_);
        tremPhase_ += tremInc_;
        if (tremPhase_ >= 1.0) tremPhase_ -= std::floor(tremPhase_);
        const float c = fastSin01((float)tremPhase_ + 0.25f);   // +1 on the beat: full volume there
        TremStep t;
        if (tremMode_ == kOpto)
        {
            // A lamp and light cell: a squarer pulse that switches on quickly and lets go slowly.
            float o = 0.5f * (1.0f - c);
            o = o * o * (3.0f - 2.0f * o);
            o = o * o * (3.0f - 2.0f * o);
            optoEnv_ += (o > optoEnv_ ? optoAtt_ : optoRel_) * (o - optoEnv_);
            t.a = 1.0f - depth * optoEnv_;
        }
        else
        {
            t.a = 1.0f - depth * 0.5f * (1.0f - c);
            t.b = 1.0f - depth * 0.5f * (1.0f + c);
        }
        return t;
    }

    // The song's clock: the tremolo and vibrato are locked to it while it plays and they are synced, and run free
    // otherwise. Swell Time counts in its beats.
    void clock(const mpc::ProcessContext& ctx)
    {
        const mpc::Transport& tr = ctx.transport;
        const double bpm = tr.bpm > 1.0 ? tr.bpm : 120.0;
        beatsPerSample_ = bpm / 60.0 / (double)sr_;
        barBeats_ = tr.valid && tr.timeSigNumerator > 0 && tr.timeSigDenominator > 0 ? 4.0 * tr.timeSigNumerator / tr.timeSigDenominator : 4.0;
        const bool locked = tr.playing && tr.ppqValid;
        const float rate = get(kTremRate);
        if (getInt(kTremSync) == 1)
        {
            const float beats = kSyncDivs[syncIndex(rate)].beats;
            tremInc_ = (double)beatsToHz(beats, tr.bpm) / sr_;
            if (locked) { const double c = tr.ppqPos / (double)beats; tremPhase_ = c - std::floor(c); }
        }
        else
            tremInc_ = (double)freeHz(rate) / sr_;

        const float vr = get(kVibRate);
        double hz = freeHz(vr);
        if (getInt(kVibSync) == 1)
        {
            const float beats = kSyncDivs[syncIndex(vr)].beats;
            hz = beatsToHz(beats, bpm);
            if (locked) { const double c = tr.ppqPos / (double)beats; vib_.phase = c - std::floor(c); }
        }
        vib_.set(0.42f * get(kVibrato), hz);                  // the sine is a cheap one, steepest at its middle: 50 cents at 100
    }

    // Swell: where between the knobs (0) and everything up (1) we are.
    void moveSwell(int n)
    {
        const float want = getBool(kSwell) ? 1.0f : 0.0f;
        if (swell_ == want) return;
        const int t = mpc::clamp(getInt(kSwellTime), 0, 5);
        const double beats = t >= 3 ? barBeats_ * (double)(1 << (t - 3)) : (double)kSwellBeats[t];
        const float up = beats > 0.0 ? (float)(beatsPerSample_ / beats) : 1.0f / (kSwellMs * 0.001f * sr_);
        const float down = 1.0f / (kSwellBackMs * 0.001f * sr_);
        swell_ = want > 0.5f ? std::min(1.0f, swell_ + up * (float)n) : std::max(0.0f, swell_ - down * (float)n);
    }

    // ---- per-block control updates: coefficients only when something moved ----
    void updateControls(int n)
    {
        // Knob glide for the controls that set filter coefficients (about 30 ms).
        const float k = snapControls_ ? 1.0f : 1.0f - std::exp(-(float)n / (0.03f * sr_));
        auto glideKnob = [&](float& s, float target) { s += k * (target - s); if (std::fabs(target - s) < 1.0e-4f) s = target; };
        const float up = swell_;
        auto lift = [&](float knob, float top) { return knob + up * std::max(0.0f, top - knob); };

        glideKnob(gainA_, lift(get(kGain) * 0.1f, 1.0f));
        glideKnob(gainB_, lift(get(kGainB) * 0.1f, 1.0f));
        glideKnob(knobs_.bass, get(kBass) * 0.1f);
        glideKnob(knobs_.mid, get(kMiddle) * 0.1f);
        glideKnob(knobs_.treb, get(kTreble) * 0.1f);
        glideKnob(knobs_.chime, get(kChime) * 0.1f);
        glideKnob(knobs_.mic, get(kMic) * 0.01f);
        glideKnob(knobs_.distCm, get(kDistance));
        glideKnob(kDwell_, get(kDwell) * 0.1f);
        glideKnob(kRevTone_, get(kRevTone) * 0.1f);
        glideKnob(knobs_.bright, getBool(kBright) ? 1.0f : 0.0f);
        knobs_.master = lift(get(kMaster) * 0.1f, 0.8f);
        knobs_.sag = get(kSag) * 0.1f;
        knobs_.cone = get(kCone) * 0.01f;

        knobs_.voice = getInt(kVoice); knobs_.cab = getInt(kCab); knobs_.gain = gainA_;
        ampA_.update(knobs_, snapControls_);
        // Amp B waits, clean and up to date, until it is switched on.
        const bool twoOn = getBool(kTwoAmps) || two_ > 0.0f;
        if (twoOn || snapControls_)
        {
            const bool fresh = snapControls_ || !twoOn_;
            if (fresh) { ampB_.reset(); warm_ = snapControls_ ? 0 : (int)(0.05f * sr_); }
            knobs_.voice = getInt(kVoiceB); knobs_.cab = getInt(kCabB); knobs_.gain = gainB_;
            ampB_.update(knobs_, fresh);
        }
        twoOn_ = twoOn;
        const bool lateOn = get(kSpread) > 0.0f || late_ > 0.0f;
        if ((lateOn || twoOn) && (snapControls_ || !sidesOn_)) apart_.snap(get(kWidth) * 0.01f, get(kSpread));
        if (lateOn && !lateOn_) warmLate_ = snapControls_ ? 0 : (int)(0.05f * sr_);     // the delay fills before it is heard
        lateOn_ = lateOn; sidesOn_ = lateOn || twoOn;

        // Gate and Boost.
        gateT_ = get(kGate) * 0.01f;
        gate_.set(gateT_);
        if (gateT_ <= 0.0f) gate_.thr = -400.0f;             // off: it opens, then is skipped
        boost_.set(getInt(kBoostType), get(kBoostDrive) * 0.1f, get(kBoostTone) * 0.1f, get(kBoostLevel));

        // Compressor.
        compAmt_ = get(kComp) * 0.01f;
        compThr_ = -14.0f - 16.0f * compAmt_;
        compRatio_ = 1.0f + 3.0f * compAmt_;
        compMakeup_ = -0.8f * compGr(-14.0f);

        // Spring.
        if (kDwell_ != spDwell_ || kRevTone_ != spTone_ || snapControls_)
        {
            spDwell_ = kDwell_; spTone_ = kRevTone_;
            spring_.set(spDwell_, spTone_);
        }
        const float mix = get(kRevMix) * 0.01f;
        revMixT_ = mix;
        revDryT_ = 1.0f - 0.45f * mix * mix;
        revWetT_ = kSpringWet * mix;

        // Tremolo.
        // Another mode: the depth goes to nothing first, where all three are the same.
        tremDepthT_ = get(kTremDepth) * 0.01f;
        if (getInt(kTremMode) != tremMode_)
        {
            if (!snapControls_ && tremDepth_.v > 0.004f) tremDepthT_ = 0.0f;
            else { tremMode_ = getInt(kTremMode); optoEnv_ = 0.0f; ampA_.harmLp.reset(); ampB_.harmLp.reset(); }
        }

        // Placing, room and gains.
        const float bal = get(kBalance) * 0.01f;
        widthT_ = get(kWidth) * 0.01f;
        balAT_ = std::min(1.0f, 1.0f - bal);
        balBT_ = std::min(1.0f, 1.0f + bal);
        roomT_ = get(kRoom) * 0.01f;
        inGainT_ = dbToGain(get(kInput) + up * kSwellInDb);
        outGainT_ = dbToGain(get(kOutput));

        if (snapControls_)
        {
            inGain_.v = inGainT_; outGain_.v = outGainT_; revDry_.v = revDryT_; revWet_.v = revWetT_; tremDepth_.v = tremDepthT_;
            width_.v = widthT_; balA_.v = balAT_; balB_.v = balBT_; roomWet_.v = roomT_;
        }
    }

    // The valves on the panel follow the power stage.
    void showGlow(bool twoOn)
    {
        const float hit = twoOn ? std::max(ampA_.sagEnv, ampB_.sagEnv) : ampA_.sagEnv;
        const float db = hit > 1.0e-4f ? 20.0f * std::log10(hit) : -99.0f;
        const int step = mpc::clamp((int)std::lround((db + 30.0f) * (20.0f / 28.0f)), 0, 20);
        if (step == shownGlow_) return;
        shownGlow_ = step;
        set(kGlow, (float)step * 0.05f);
        notifyHostParameterChanged(kGlow);
    }

    static constexpr float kSpringWet = 1.0f;   // wet normalisation: at Dwell 5, Mix 50% sits the tail ~6 dB under the dry

    // ---- state ----
    float sr_ = 44100.0f;
    HalfbandTaps hb_;
    OnePoleHP inHp_;
    Gate gate_;
    Vibrato vib_;
    Upsampler2x pedalUp_;
    Boost boost_;
    AmpChannel ampA_, ampB_;
    Apart apart_;
    Room room_;
    SpringReverb spring_;
    float x_[SpringReverb::kBlock] = {}, a_[SpringReverb::kBlock] = {}, b_[SpringReverb::kBlock] = {}, pmix_[SpringReverb::kBlock] = {};
    float l_[SpringReverb::kBlock] = {}, r_[SpringReverb::kBlock] = {}, mono_[SpringReverb::kBlock] = {};
    float wetL_[SpringReverb::kBlock] = {}, wetR_[SpringReverb::kBlock] = {}, pedal_[2 * SpringReverb::kBlock] = {};
    TremStep trem_[SpringReverb::kBlock];
    bool springOn_ = false, roomOn_ = false, pedalOn_ = false, twoOn_ = false;

    // controls
    bool snapControls_ = false;
    AmpKnobs knobs_;
    float gainA_ = 0, gainB_ = 0, kDwell_ = 0, kRevTone_ = 0, spDwell_ = -1, spTone_ = -1;
    float inGainT_ = 1, outGainT_ = 1, gateT_ = 0, roomT_ = 0, widthT_ = 1, balAT_ = 1, balBT_ = 1;
    float revMixT_ = 0, revDryT_ = 1, revWetT_ = 0, tremDepthT_ = 0;
    Glide inGain_, outGain_, revDry_, revWet_, tremDepth_, roomWet_, width_, balA_, balB_;
    float glide_ = 0.01f, fade_ = 0.002f;
    float pedalMix_ = 0.0f, two_ = 0.0f, late_ = 0.0f, swell_ = 0.0f;     // 0..1: the pedal's, second amp's and Spread's switches, and Swell
    double beatsPerSample_ = 2.0 / 44100.0, barBeats_ = 4.0;
    int shownGlow_ = 0, warm_ = 0, warmLate_ = 0;
    bool lateOn_ = false, sidesOn_ = false;

    // compressor
    float compAmt_ = 0, compThr_ = -14, compRatio_ = 1, compMakeup_ = 0;
    float compEnv_ = 0, compG_ = 1, compStep_ = 0, compAtt_ = 0.1f, compRel_ = 0.001f;
    int compCount_ = 0;

    // tremolo
    int tremMode_ = 0;
    double tremPhase_ = 0.0, tremInc_ = 0.0;
    float optoEnv_ = 0, optoAtt_ = 0.1f, optoRel_ = 0.01f;
};

MPC_PLUGIN_ENTRY(Breakwater)
