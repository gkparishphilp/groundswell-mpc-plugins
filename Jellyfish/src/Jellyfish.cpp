// Jellyfish - an all-in-one modulation box with two engine slots, morphing and really nice stereo.
// By Groundswell. MIT licence.
//
// SIGNAL FLOW
//
//                 +--> Slot A (any engine) --+                       Parallel: A and B both hear the input;
//   in L/R -------+                          +--> Morph ---+          Morph crossfades A -> B (equal-power on
//        |        +--> Slot B (any engine) --+             |          the wet, equal-gain on the dry).
//        |                                                 |          Series: in -> A -> B; Morph fades A out
//        |        (Series: in -> A -> B, Morph = how much  |          and B in (both fully in at the centre).
//        |         of each is in the chain)                v
//        |                                     Tilt (wet tone) -> Haas Width -> Stereo (L/R or Sides only)
//        |                                                 |
//        +------------------ dry ----------> Mix <---------+  x Duck (the wet dips on transients)
//                                             |
//                                           Output
//
// Engines (jf_slot.h): Chorus (1-3 voices or 3 Deep), Dimension (4 fixed widths), Ensemble (string machine),
// Flanger, Thru-Zero flanger, Barber-pole flanger, Phaser (4/6/8/12 stages), Barber-pole phaser, Vibrato,
// Tremolo, Auto-Pan, Frequency shifter. Each slot has Rate (free in Hz, or synced to a note division),
// Depth, Feedback (where it applies), Tone and a Mode whose meaning depends on the engine.
//
// Modulation of the modulation (all per tick, <= 16 samples):
//   Speed / Intensity : global rate multiplier (+-2 octaves; whole octaves when synced) and depth scale.
//   Tentacles         : every voice drifts with its own smooth random wobble of phase (= rate), depth and
//                       delay centre, so a chorus becomes a living swarm.
//   Pulse             : a tempo-locked depth pattern (6 shapes, 5 step patterns) swells the modulation in
//                       time; free-running at the song tempo when the transport is stopped.
//   Follow            : the input level pushes speed and/or depth up (positive) or down (negative).
//   Vintage           : analogue-chip character on the wet: compander saturation, clock grit, darkening, hiss.
//   Duck              : a transient detector dips the wet so drums stay punchy.
//
// Stereo: Spread is the L/R LFO phase offset (0-180 deg). Stereo "Sides" keeps the dry centre and adds only
// the wet's side signal, so the centre stays solid and the mono sum is exactly the dry. Width is a Haas
// delay on the wet right channel (0-20 ms). Cross FB feeds each channel's feedback into the other.
// Defaults are mono-compatible (L/R mode, no Haas).
//
// CPU: only engines that are selected and audible run (a slot that Morph has faded out sleeps and wakes up
// silent). Delay reads are 4-point Hermite; LFOs read a 2048-point sine table; exp/tan/pow run per tick.

#include "mpc_plugin.h"
#include "dsp/tempo.h"
#include "jf_slot.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace jf;

enum ParamIndex
{
    kOutput = 0,   // master level, dB. Parameter 0 is nudged by the host on load: harmless here.
    kMix,          // dry / effect, %
    kMorph,        // A -> B, %
    kRouting,      // Series / Parallel
    kSpeed,        // global rate multiplier, octaves (-2..+2)
    kIntensity,    // global depth scale, % (0..200)
    // slot A (8 parameters), then slot B with the same layout
    kAEngine, kARate, kASync, kADiv, kADepth, kAFeedback, kATone, kAMode,
    kBEngine, kBRate, kBSync, kBDiv, kBDepth, kBFeedback, kBTone, kBMode,
    kSpread,       // L/R LFO offset, degrees
    kStereo,       // L/R or Sides (mid stays dry)
    kWidth,        // Haas delay on the wet right channel, ms
    kCrossFb,      // feedback crossed between channels, %
    kTentacles,    // per-voice random drift, %
    kPulse,        // Pulse depth, %
    kPulseShape,   // shape or step pattern
    kPulseDiv,     // note division of one shape cycle / one step
    kFollow,       // envelope follower amount, -100..100 %
    kFollowTgt,    // Speed / Depth / Both
    kVintage,      // analogue-chip character, %
    kDuck,         // wet dips on transients, %
    kTilt,         // wet tone tilt, -100 (dark) .. 100 (bright)
    kFlip,         // momentary (1.1): Morph swings to the far slot while held. Never saved
    kMorphNow,     // display only (1.1): where Morph is, Flip included, for the panel's A-B meter
    kLowKeep,      // (1.2) everything below this frequency stays dry, Hz; 20 = off
    kFlipTime,     // (1.2) how long Flip takes to get there, and back
    kPulseTgt,     // (1.2) Pulse moves Depth / Morph / Both
    kNumParams
};
constexpr int kSlotParams = 8;   // offsets inside a slot block
enum { sEngine = 0, sRate, sSync, sDiv, sDepth, sFeedback, sTone, sMode };

static const char* const kEngineNames[kNumEngines] = {
    "Off", "Chorus", "Dimension", "Ensemble", "Flanger", "Thru-Zero", "Barber Flg", "Phaser", "Barber Phs",
    "Vibrato", "Tremolo", "Auto-Pan", "Freq Shift"};

static const char* const kModeNames[kNumEngines][4] = {
    {"-", "-", "-", "-"},
    {"1 Voice", "2 Voices", "3 Voices", "3 Deep"},
    {"Dim 1", "Dim 2", "Dim 3", "Dim 4"},
    {"Classic", "Slow", "Shimmer", "Wide"},
    {"+ Sine", "- Sine", "+ Tri", "- Tri"},
    {"- Sine", "+ Sine", "- Tri", "+ Tri"},
    {"Up", "Down", "Up -", "Down -"},
    {"4 Stage", "6 Stage", "8 Stage", "12 Stage"},
    {"Up 6", "Down 6", "Up 10", "Down 10"},
    {"Sine", "Triangle", "Drift", "Trill"},
    {"Sine", "Triangle", "Square", "Ramp"},
    {"Sine", "Triangle", "Square", "Ramp"},
    {"Up", "Down", "Split", "Ring"}};

// Pulse: 6 shapes over one division, then 5 step patterns (one step per division).
static const char* const kPulseShapes[] = {"Swell", "Rise", "Fall", "Pump", "Square", "Breath",
                                           "Tresillo", "Gallop", "Offbeat", "Clave", "Stutter"};
constexpr int kNumPulseShapes = (int)(sizeof(kPulseShapes) / sizeof(kPulseShapes[0]));
constexpr int kFirstPattern = 6;
static const char* const kPatterns[] = {"x..x..x.", "x.xxx.xx", "..x.", "x..x..x...x.x...", "xxx.xx.xx.x.x..."};

static const char* const kFlipTimes[] = {"Instant", "1/8", "1/4", "1/2", "1 Bar", "2 Bars"};
static const float kFlipBeats[] = {0.0f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f};
constexpr float kLowKeepOff = 20.5f;    // Low Keep below this is off

// Low Keep's crossover: two Butterworth sections in a row (Linkwitz-Riley, 24 dB/oct), so the low and the high
// half add up flat.
struct Split4
{
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, ic[2][2] = {{0.0f, 0.0f}, {0.0f, 0.0f}};
    void clear() { ic[0][0] = ic[0][1] = ic[1][0] = ic[1][1] = 0.0f; }
    void coefs(float g) { a1 = 1.0f / (1.0f + g * (g + 1.41421356f)); a2 = g * a1; a3 = g * a2; }
    template <bool High> float run(float x)
    {
        for (int k = 0; k < 2; ++k)
        {
            float* z = ic[k];
            const float v3 = x - z[1], v1 = a1 * z[0] + a2 * v3, v2 = z[1] + a2 * z[0] + a3 * v3;
            z[0] = 2.0f * v1 - z[0]; z[1] = 2.0f * v2 - z[1];
            x = High ? x - 1.41421356f * v1 - v2 : v2;
        }
        return x;
    }
};

// Pulse shape value 0..1 at a position in beats.
static float pulseValue(int shape, double beats, float divBeats)
{
    const double pos = beats / (double)divBeats;
    const float ph = (float)(pos - std::floor(pos));
    switch (shape)
    {
        case 0: return 0.5f - 0.5f * cosCyc(ph);                                        // Swell
        case 1: return ph;                                                             // Rise
        case 2: return 1.0f - ph;                                                      // Fall
        case 3: { const float q = 1.0f - ph; return 1.0f - q * q * q; }                // Pump
        case 4: return ph < 0.5f ? 1.0f : 0.0f;                                        // Square
        case 5: return ph < 0.3f ? 0.5f - 0.5f * cosCyc(ph / 0.6f)                     // Breath
                                 : 0.5f + 0.5f * cosCyc((ph - 0.3f) / 1.4f);
        default:
        {
            const char* pat = kPatterns[clampv(shape - kFirstPattern, 0, 4)];
            const long long len = (long long)std::strlen(pat);
            long long step = (long long)std::floor(pos) % len;
            if (step < 0) step += len;
            return pat[step] == 'x' ? 1.0f - 0.35f * ph : 0.0f;
        }
    }
}

class Jellyfish : public mpc::Plugin
{
public:
    Jellyfish() : mpc::Plugin(makeInfo())
    {
        using mpc::floatParam; using mpc::logParam; using mpc::choiceParam; using mpc::boolParam; using mpc::intParam;
        const std::vector<std::string> divs = mpc::dsp::divisionNames();

        addParam(floatParam("output", "Output", -24.0f, 12.0f, 0.0f, "dB", 1));
        addParam(floatParam("mix", "Mix", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(floatParam("morph", "Morph", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("routing", "Routing", {"Series", "Parallel"}, 1));
        addParam(floatParam("speed", "Speed", -2.0f, 2.0f, 0.0f, "", 2));            // shown as x0.25..x4
        addParam(floatParam("intensity", "Intensity", 0.0f, 200.0f, 100.0f, "%", 0));
        addSlot("a", "A", kChorus, 0.8f, 50.0f, 2);
        addSlot("b", "B", kPhaser, 0.3f, 60.0f, 2);
        addParam(floatParam("spread", "Spread", 0.0f, 180.0f, 90.0f, "deg", 0));
        addParam(choiceParam("stereo", "Stereo", {"L/R", "Sides"}, 0));
        addParam(floatParam("width", "Width", 0.0f, 20.0f, 0.0f, "ms", 1));
        addParam(floatParam("crossfb", "Cross FB", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("tentacles", "Tentacles", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("pulse", "Pulse", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("pulseshape", "Pulse Shape", std::vector<std::string>(kPulseShapes, kPulseShapes + kNumPulseShapes), 0));
        addParam(choiceParam("pulsediv", "Pulse Div", divs, mpc::dsp::kDivisionQuarter));
        addParam(floatParam("follow", "Follow", -100.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("followtgt", "Follow Tgt", {"Speed", "Depth", "Both"}, 1));
        addParam(floatParam("vintage", "Vintage", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("duck", "Duck", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam("tilt", "Tilt", -100.0f, 100.0f, 0.0f, "", 0));
        // 1.1
        mpc::Param flip = boolParam("flip", "Flip", false);
        flip.saved = false;                       // a song never loads with a finger on it
        addParam(flip);
        mpc::Param now = floatParam("morph_now", "Morph Now", 0.0f, 100.0f, 0.0f, "%", 0);
        now.automatable = false; now.saved = false;
        addParam(now);
        // 1.2
        addParam(logParam("lowkeep", "Low Keep", 20.0f, 600.0f, 20.0f, "", 0));     // 20 is shown as Off
        addParam(choiceParam("fliptime", "Flip Time", std::vector<std::string>(kFlipTimes, kFlipTimes + 6), 0));
        addParam(choiceParam("pulsetgt", "Pulse Tgt", {"Depth", "Morph", "Both"}, 0));
        addPrograms();
    }

    // ------------------------------------------------------------------------------------------------------
    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = (float)sampleRate;
        slot_[0].prepare(sampleRate, 0x1234567u);
        slot_[1].prepare(sampleRate, 0x89ABCDEu);
        haas_.prepare((int)(0.022 * sampleRate) + 8);
        const float t = (float)kTick;
        kSmooth_ = 1.0f - std::exp(-t / (0.03f * sr_));
        kMorph_  = 1.0f - std::exp(-t / (0.025f * sr_));
        kPulse_  = 1.0f - std::exp(-t / (0.006f * sr_));
        kHaas_   = 1.0f - std::exp(-t / (0.08f * sr_));
        kRho_    = 1.0f - std::exp(-t / (0.1f * sr_));
        kDuckA_  = 1.0f - std::exp(-t / (0.0015f * sr_));
        kDuckR_  = 1.0f - std::exp(-t / (0.12f * sr_));
        folAtt_  = 1.0f - std::exp(-1.0f / (0.008f * sr_));
        folRel_  = 1.0f - std::exp(-1.0f / (0.25f * sr_));
        dfRel_   = std::exp(-1.0f / (0.025f * sr_));
        dsAtt_   = 1.0f - std::exp(-1.0f / (0.025f * sr_));
        dsRel_   = 1.0f - std::exp(-1.0f / (0.3f * sr_));
        tiltC_   = onePoleCoef(700.0f, sr_);
        reset();
    }

    void reset() override
    {
        slot_[0].reset(); slot_[1].reset();
        haas_.clear();
        tiltLp_[0].reset(); tiltLp_[1].reset();
        fEnv_ = dFast_ = dSlow_ = 0.0f;
        duckG_ = 1.0f; duckR_.snap(1.0f);
        pulseBeats_ = 0.0; pulseS_ = 1.0f;
        cAB_ = cAA_ = cBB_ = 0.0f; sAB_ = 0.0f; sAA_ = sBB_ = 1.0f; rho_ = 0.0f;
        for (int s = 0; s < 2; ++s)
        {
            depthS_[s] = get(slotIdx(s, sDepth)) * 0.01f;
            fbS_[s] = get(slotIdx(s, sFeedback)) * 0.01f;
            awake_[s] = false;
        }
        spreadS_ = get(kSpread) / 360.0f;
        flipPos_ = getBool(kFlip) ? 1.0f : 0.0f;
        farB_ = get(kMorph) <= 50.0f;
        morphS_ = morphAt(flipPos_);
        keepRun_ = get(kLowKeep) > kLowKeepOff;
        keepMix_ = keepRun_ ? 1.0f : 0.0f; keepWait_ = 0; keepR_.snap(keepMix_);
        clearKeep(); setKeep(get(kLowKeep));
        meterWait_ = 0; lastMeter_ = -1.0f;
        routing_ = getInt(kRouting); topo_ = 1.0f;
        haasS_ = get(kWidth);
        tiltS_ = get(kTilt) * 0.01f;
        sidesS_ = getInt(kStereo) == 1 ? 1.0f : 0.0f;
        mixR_.snap(get(kMix) * 0.01f);
        outR_.snap(std::pow(10.0f, get(kOutput) / 20.0f));
        const float m = morphS_;
        setWeights(m, true, 1.0f);
        haasR_.snap(haasS_ * 0.001f * sr_);
        topoR_.snap(1.0f); sidesR_.snap(sidesS_);
        tiltGlR_.snap(1.0f); tiltGhR_.snap(1.0f);
        tiltOn_ = false;
    }

    // ------------------------------------------------------------------------------------------------------
    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 2) return;
        const float* inL = (ctx.numInputs > 0 && ctx.inputs) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.numInputs > 1 && ctx.inputs) ? ctx.inputs[1] : inL;
        float* outL = ctx.outputs[0];
        float* outR = ctx.outputs[1];

        // ---- block-rate parameters ----------------------------------------------------------------------
        const mpc::Transport& tr = ctx.transport;
        bpm_ = mpc::dsp::safeBpm(tr.tempoValid ? tr.bpm : 120.0);
        lastBpm_.store(bpm_, std::memory_order_relaxed);
        playing_ = tr.valid && tr.playing && tr.ppqValid;
        ppq0_ = tr.ppqPos;
        for (int s = 0; s < 2; ++s)
        {
            slot_[s].setTone(get(slotIdx(s, sTone)) * 0.01f);
            slot_[s].setVintage(get(kVintage) * 0.01f);
        }

        int pos = 0;
        while (pos < n)
        {
            const int m = std::min(kTick, n - pos);
            controlTick(pos, m);
            for (int i = 0; i < m; ++i)
            {
                const int k = pos + i;
                const float xl = inL ? inL[k] : 0.0f;
                const float xr = inR ? inR[k] : xl;
                float yl, yr;
                processSample(xl, xr, yl, yr);
                outL[k] = yl; outR[k] = yr;
            }
            pos += m;
        }

        // The A-B meter: at most every ~30 ms, and only when it has moved a step.
        meterWait_ -= n;
        if (meterWait_ <= 0)
        {
            meterWait_ = (int)(0.03f * sr_);
            const float v = std::round(morphS_ * 24.0f) / 24.0f;
            if (v != lastMeter_) { lastMeter_ = v; setNormalised(kMorphNow, v); notifyHostParameterChanged(kMorphNow); }
        }
    }

    // ------------------------------------------------------------------------------------------------------
    bool formatValue(int index, float v, std::string& out) override
    {
        char b[48];
        if (index == kSpeed) { std::snprintf(b, sizeof b, "x%.2f", std::exp2(v)); out = b; return true; }
        if (index == kLowKeep)
        {
            if (v <= kLowKeepOff) out = "Off"; else { std::snprintf(b, sizeof b, "%.0f Hz", v); out = b; }
            return true;
        }
        if (index == kTilt || index == kATone || index == kBTone)
        {
            const int iv = (int)std::lround(v);
            if (iv == 0) out = "Flat";
            else { std::snprintf(b, sizeof b, iv < 0 ? "Dark %d" : "Bright %d", std::abs(iv)); out = b; }
            return true;
        }
        for (int s = 0; s < 2; ++s)
        {
            const int base = kAEngine + s * kSlotParams;
            const int eng = clampv(getInt(base + sEngine), 0, kNumEngines - 1);
            if (index == base + sMode) { out = kModeNames[eng][clampv((int)std::lround(v), 1, 4) - 1]; return true; }
            if (index == base + sRate) { std::snprintf(b, sizeof b, v < 1.0f ? "%.2f Hz" : "%.1f Hz", v); out = b; return true; }
            if (index == base + sDepth)
            {
                if (eng == kFreqShift)
                {
                    float rate = get(base + sRate);
                    if (getBool(base + sSync))
                        rate = mpc::dsp::beatsToHz(mpc::dsp::divisionBeats(getInt(base + sDiv)), lastBpm_.load(std::memory_order_relaxed));
                    const float hz = Slot::shiftHz(rate * std::exp2(get(kSpeed)), v * 0.01f * get(kIntensity) * 0.01f);
                    std::snprintf(b, sizeof b, hz < 10.0f ? "%.2f Hz" : (hz < 100.0f ? "%.1f Hz" : "%.0f Hz"), hz);
                }
                else std::snprintf(b, sizeof b, "%d %%", (int)std::lround(v));
                out = b; return true;
            }
            if (index == base + sFeedback && (eng == kDimension || eng == kVibrato || eng == kTremolo || eng == kAutoPan || eng == kOff))
            { out = "n/a"; return true; }
        }
        return false;
    }

private:
    // ---- state ----------------------------------------------------------------------------------------
    float sr_ = 44100.0f, bpm_ = 120.0f;
    std::atomic<float> lastBpm_{120.0f};
    bool playing_ = false;
    double ppq0_ = 0.0;
    Slot slot_[2];
    bool awake_[2] = {false, false};
    Line haas_;
    OnePole tiltLp_[2];

    float kSmooth_ = 0.1f, kMorph_ = 0.1f, kPulse_ = 0.3f, kHaas_ = 0.05f, kDuckA_ = 0.2f, kDuckR_ = 0.01f;
    float folAtt_ = 0.01f, folRel_ = 0.001f, dfRel_ = 0.999f, dsAtt_ = 0.001f, dsRel_ = 0.0001f, tiltC_ = 0.1f;

    float depthS_[2] = {0.5f, 0.5f}, fbS_[2] = {0.0f, 0.0f};
    float spreadS_ = 0.25f, morphS_ = 0.0f, haasS_ = 0.0f, tiltS_ = 0.0f, sidesS_ = 0.0f;
    int routing_ = 1; float topo_ = 1.0f;
    float fEnv_ = 0.0f, dFast_ = 0.0f, dSlow_ = 0.0f, duckG_ = 1.0f;
    double pulseBeats_ = 0.0; float pulseS_ = 1.0f;
    bool tiltOn_ = false;
    float cAB_ = 0.0f, cAA_ = 0.0f, cBB_ = 0.0f;   // per-tick sums of the two wets (parallel Morph)
    float sAB_ = 0.0f, sAA_ = 1.0f, sBB_ = 1.0f, rho_ = 0.0f, kRho_ = 0.01f;

    // per-sample ramps
    Ramp gAd_, gBd_, gAw_, gBw_;   // parallel: dry and wet weights; series: gAw_/gBw_ are the amounts
    Ramp mixR_, outR_, duckR_, haasR_, topoR_, sidesR_, tiltGlR_, tiltGhR_;

    int meterWait_ = 0; float lastMeter_ = -1.0f;

    // Flip and Pulse (Pulse Tgt = Morph) both swing Morph from its knob to the slot it is further from.
    float flipPos_ = 0.0f;     // Flip: 0 = let go, 1 = there; Flip Time long in between
    bool farB_ = true;         // which slot that is; only decided again while Morph is at its knob, so
                               // turning the knob past the middle during a swing never jumps
    float morphAt(float pos) const
    {
        const float m = get(kMorph) * 0.01f, far = farB_ ? 1.0f : 0.0f;
        return pos <= 0.0f ? m : (pos >= 1.0f ? far : m + (far - m) * pos);
    }

    // Low Keep
    Split4 keepLo_[2], keepHi_[2];
    Ramp keepR_;
    bool keepRun_ = false;
    float keepMix_ = 0.0f, keepHz_ = 20.0f;
    int keepWait_ = 0;
    void clearKeep() { for (int c = 0; c < 2; ++c) { keepLo_[c].clear(); keepHi_[c].clear(); } }
    void setKeep(float hz)
    {
        keepHz_ = hz;
        const float g = std::tan(3.14159265f * std::min(hz, 0.45f * sr_) / sr_);
        for (int c = 0; c < 2; ++c) { keepLo_[c].coefs(g); keepHi_[c].coefs(g); }
    }

    static int slotIdx(int s, int off) { return kAEngine + s * kSlotParams + off; }

    void addSlot(const char* id, const char* nm, int engine, float rate, float depth, int mode)
    {
        using namespace mpc;
        auto P = [&](const char* suffix) { return std::string(id) + "_" + suffix; };
        auto N = [&](const char* base) { return std::string(base) + " " + nm; };
        const std::vector<std::string> engines(kEngineNames, kEngineNames + kNumEngines);
        Param p;
        p = choiceParam("", "", engines, engine); p.id = P("engine"); p.name = N("Engine"); addParam(p);
        p = logParam("", "", 0.02f, 20.0f, rate, "", 2); p.id = P("rate"); p.name = N("Rate"); addParam(p);
        p = boolParam("", "", false); p.id = P("sync"); p.name = N("Sync"); addParam(p);
        p = choiceParam("", "", dsp::divisionNames(), dsp::kDivisionBar); p.id = P("div"); p.name = N("Div"); addParam(p);
        p = floatParam("", "", 0.0f, 100.0f, depth, "", 0); p.id = P("depth"); p.name = N("Depth"); addParam(p);
        p = floatParam("", "", -100.0f, 100.0f, 0.0f, "%", 0); p.id = P("feedback"); p.name = N("Feedback"); addParam(p);
        p = floatParam("", "", -100.0f, 100.0f, 0.0f, "", 0); p.id = P("tone"); p.name = N("Tone"); addParam(p);
        p = intParam("", "", 1, 4, mode, ""); p.id = P("mode"); p.name = N("Mode"); addParam(p);
    }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Jellyfish";
        i.vendor = "Groundswell";
        i.uniqueId = MPC_FOURCC('G', 'w', 'H', 'B');
        i.version = 1200;
        i.isInstrument = false;
        i.numInputs = 2; i.numOutputs = 2;
        i.tailSamples = 44100;    // ~1 s: high-feedback flanges and shifter spirals ring on
        return i;
    }

    // Morph weights. Parallel: wet equal-power (cos/sin), dry equal-gain. Series: per-slot amounts that
    // are both 1 at the centre.
    void setWeights(float m, bool snap, float invN)
    {
        const float c = cosCyc(0.25f * m), s = sinCyc(0.25f * m);
        float ad, bd, aw, bw;
        // cos/sin keeps the power of two unrelated wets; two wets that are partly alike (correlation rho,
        // measured as they play) would add up louder in the middle, so scale by 1/sqrt(1 + rho sin(pi m)).
        const float k = 1.0f / std::sqrt(1.0f + rho_ * sinCyc(0.5f * m));
        if (routing_ == 1) { ad = 1.0f - m; bd = m; aw = c * k; bw = s * k; }
        else { ad = bd = 0.0f; aw = std::min(1.0f, 1.41421356f * c); bw = std::min(1.0f, 1.41421356f * s); }
        if (snap) { gAd_.snap(ad); gBd_.snap(bd); gAw_.snap(aw); gBw_.snap(bw); }
        else { gAd_.to(ad, invN); gBd_.to(bd, invN); gAw_.to(aw, invN); gBw_.to(bw, invN); }
    }

    // ------------------------------------------------------------------------------------------------------
    // Control tick: everything that moves slower than audio.
    // ------------------------------------------------------------------------------------------------------
    void controlTick(int pos, int m)
    {
        const float invN = 1.0f / (float)m;
        const double beatsPerSample = (double)bpm_ / (60.0 * (double)sr_);
        const double ppqEnd = ppq0_ + (double)(pos + m) * beatsPerSample;

        // Follow: input level 0..1 over -48..0 dBFS.
        const float envDb = 20.0f * std::log10(std::max(fEnv_, 1.0e-6f));
        const float e01 = clampv((envDb + 48.0f) / 48.0f, 0.0f, 1.0f);
        const float fol = get(kFollow) * 0.01f;
        const int folT = getInt(kFollowTgt);
        const float speedF = (folT != 1) ? std::exp2(2.5f * fol * e01) : 1.0f;
        const float depthF = (folT != 0) ? clampv(1.0f + 1.5f * fol * e01, 0.0f, 2.5f) : 1.0f;

        // Pulse: song position while playing, free at the song tempo when stopped.
        if (playing_) pulseBeats_ = ppqEnd; else pulseBeats_ += (double)m * beatsPerSample;
        const float pd = get(kPulse) * 0.01f;
        const float pv = pulseValue(getInt(kPulseShape), pulseBeats_, mpc::dsp::divisionBeats(getInt(kPulseDiv)));
        pulseS_ += kPulse_ * (pv - pulseS_);
        const int pulseT = getInt(kPulseTgt);
        const float pulseF = pulseT != 1 ? 1.0f - pd + pd * pulseS_ : 1.0f;
        const float pulseM = pulseT != 0 ? pd * pulseS_ : 0.0f;
        const bool swinging = pulseT != 0 && pd > 0.0f;     // both slots stay awake, so every hit is on time

        // Shared smoothed values.
        spreadS_ += kSmooth_ * (get(kSpread) / 360.0f - spreadS_);
        const float speedOct = get(kSpeed);
        const float intensity = get(kIntensity) * 0.01f;
        const float crossFb = get(kCrossFb) * 0.01f;
        const float tent = get(kTentacles) * 0.01f;

        // Routing change: fade the effect to dry, switch, fade back (10 ms each way).
        const int wantRouting = getInt(kRouting);
        const float topoStep = (float)m / (0.01f * sr_);
        if (wantRouting != routing_)
        {
            topo_ -= topoStep;
            if (topo_ <= 0.0f) { topo_ = 0.0f; routing_ = wantRouting; setWeights(morphS_, true, invN); }
        }
        else topo_ = std::min(1.0f, topo_ + topoStep);
        topoR_.to(topo_, invN);

        // correlation of the two wets (only meaningful while both run in parallel)
        if (cAA_ > 1.0e-9f && cBB_ > 1.0e-9f)
        {
            sAB_ += kRho_ * (cAB_ - sAB_); sAA_ += kRho_ * (cAA_ - sAA_); sBB_ += kRho_ * (cBB_ - sBB_);
            rho_ = clampv(sAB_ / std::sqrt(sAA_ * sBB_ + 1.0e-20f), 0.0f, 1.0f);
        }
        cAB_ = cAA_ = cBB_ = 0.0f;

        const float flipT = getBool(kFlip) ? 1.0f : 0.0f;
        const float flipB = kFlipBeats[clampv(getInt(kFlipTime), 0, 5)];
        const float flipStep = flipB > 0.0f ? (float)((double)m * beatsPerSample) / flipB : 1.0f;
        flipPos_ = flipT > flipPos_ ? std::min(flipT, flipPos_ + flipStep) : std::max(flipT, flipPos_ - flipStep);
        const float swing = flipPos_ + pulseM - 2.0f * flipPos_ * pulseM;     // Flip held turns the pattern inside out
        if (swing < 0.05f || (flipB <= 0.0f && !swinging)) farB_ = get(kMorph) <= 50.0f;
        const float morphT = morphAt(swing);
        morphS_ += kMorph_ * (morphT - morphS_);
        if (std::fabs(morphT - morphS_) < 1.0e-4f) morphS_ = morphT;
        setWeights(morphS_, false, invN);

        for (int s = 0; s < 2; ++s)
        {
            Slot& sl = slot_[s];
            const int eng = clampv(getInt(slotIdx(s, sEngine)), 0, kNumEngines - 1);
            // Is this slot audible at all? (Morph can fade one out completely; then it sleeps.)
            const float mc = cosCyc(0.25f * morphS_), ms = sinCyc(0.25f * morphS_);
            float wgt, wgtTarget;
            if (routing_ == 1)
            {
                wgt = s == 0 ? std::max(gAd_.v, gAw_.v) : std::max(gBd_.v, gBw_.v);
                wgtTarget = s == 0 ? std::max(1.0f - morphS_, mc) : std::max(morphS_, ms);
            }
            else
            {
                wgt = s == 0 ? gAw_.v : gBw_.v;
                wgtTarget = std::min(1.0f, 1.41421356f * (s == 0 ? mc : ms));
            }
            const bool want = (eng != kOff || sl.active()) && (swinging || wgt > 1.0e-4f || wgtTarget > 1.0e-4f);
            if (!want) { awake_[s] = false; continue; }
            if (!awake_[s]) { sl.wake(); awake_[s] = true; }

            depthS_[s] += kSmooth_ * (get(slotIdx(s, sDepth)) * 0.01f - depthS_[s]);
            fbS_[s] += kSmooth_ * (get(slotIdx(s, sFeedback)) * 0.01f - fbS_[s]);

            SlotCtl c;
            c.engine = eng;
            c.mode = clampv(getInt(slotIdx(s, sMode)), 1, 4);
            if (getBool(slotIdx(s, sSync)))
            {
                const float period = mpc::dsp::divisionBeats(getInt(slotIdx(s, sDiv))) / std::exp2(std::round(speedOct));
                c.rateHz = mpc::dsp::beatsToHz(period, bpm_);
                if (playing_) { c.locked = true; c.lockPhase = frac(ppqEnd / (double)period); }
            }
            else c.rateHz = get(slotIdx(s, sRate)) * std::exp2(speedOct) * speedF;
            if (eng == kFreqShift)
            {
                c.depth = clampv(depthS_[s] * intensity, 0.0f, 1.0f);
                c.shiftDepth = c.depth;
                c.amount = clampv(pulseF * depthF, 0.0f, 1.0f);
            }
            else c.depth = clampv(depthS_[s] * intensity * pulseF * depthF, 0.0f, 1.0f);
            c.feedback = fbS_[s];
            c.spread = spreadS_;
            c.crossFb = crossFb;
            c.tentacles = tent;
            sl.tick(c, m);
        }

        // Duck: transient = fast envelope well above the slow one.
        const float duckAmt = get(kDuck) * 0.01f;
        float duckT = 1.0f;
        if (duckAmt > 0.0f)
        {
            const float rise = 20.0f * std::log10(std::max(dFast_, 1.0e-6f) / std::max(dSlow_, 1.0e-6f));
            const float trans = (dFast_ > 1.0e-4f) ? clampv((rise - 4.0f) / 8.0f, 0.0f, 1.0f) : 0.0f;
            duckT = 1.0f - duckAmt * trans;
        }
        duckG_ += (duckT < duckG_ ? kDuckA_ : kDuckR_) * (duckT - duckG_);
        duckR_.to(duckG_, invN);

        mixR_.to(get(kMix) * 0.01f, invN);
        outR_.to(std::pow(10.0f, get(kOutput) / 20.0f), invN);

        // Low Keep. Its filters settle for 30 ms before they are heard, then fade in.
        const float keepT = get(kLowKeep);
        const bool keepOn = keepT > kLowKeepOff;
        if (keepOn && !keepRun_) { keepRun_ = true; keepWait_ = (int)(0.03f * sr_); clearKeep(); setKeep(keepT); }
        if (keepRun_)
        {
            if (keepOn && std::fabs(keepT - keepHz_) > 0.01f) setKeep(keepHz_ * std::exp2(kSmooth_ * std::log2(keepT / keepHz_)));
            keepWait_ = std::max(0, keepWait_ - m);
            const float ks = (float)m / (0.05f * sr_);
            if (!keepOn && keepMix_ <= 0.0f && keepR_.v < 1.0e-5f) { keepRun_ = false; keepR_.snap(0.0f); }
            keepMix_ = (keepOn && keepWait_ == 0) ? std::min(1.0f, keepMix_ + ks) : std::max(0.0f, keepMix_ - (keepOn ? 0.0f : ks));
            keepR_.to(keepMix_ * keepMix_ * (3.0f - 2.0f * keepMix_), invN);     // eased: no corner at either end
        }

        haasS_ += kHaas_ * (get(kWidth) - haasS_);
        haasR_.to(haasS_ * 0.001f * sr_, invN);

        const float sidesT = getInt(kStereo) == 1 ? 1.0f : 0.0f;
        const float sStep = (float)m / (0.02f * sr_);
        sidesS_ = sidesT > sidesS_ ? std::min(sidesT, sidesS_ + sStep) : std::max(sidesT, sidesS_ - sStep);
        sidesR_.to(sidesS_, invN);

        tiltS_ += kSmooth_ * (get(kTilt) * 0.01f - tiltS_);
        if (std::fabs(get(kTilt) * 0.01f - tiltS_) < 1.0e-4f) tiltS_ = get(kTilt) * 0.01f;
        tiltOn_ = std::fabs(tiltS_) > 1.0e-4f || tiltGlR_.v != 1.0f || tiltGhR_.v != 1.0f;
        tiltGlR_.to(std::exp2(-tiltS_), invN);    // +-6 dB shelves either side of 700 Hz
        tiltGhR_.to(std::exp2(tiltS_), invN);
    }

    // ------------------------------------------------------------------------------------------------------
    inline void processSample(float xl, float xr, float& yl, float& yr)
    {
        // Envelopes for Follow and Duck.
        const float a = std::max(std::fabs(xl), std::fabs(xr));
        fEnv_ += (a > fEnv_ ? folAtt_ : folRel_) * (a - fEnv_);
        dFast_ = a > dFast_ ? a : dFast_ * dfRel_;
        dSlow_ += (a > dSlow_ ? dsAtt_ : dsRel_) * (a - dSlow_);

        const float x[2] = {xl, xr};
        float e[2];
        const float gad = gAd_.next(), gbd = gBd_.next(), gaw = gAw_.next(), gbw = gBw_.next();
        float wa[2] = {0.0f, 0.0f}, wb[2] = {0.0f, 0.0f};
        float da = 1.0f, db = 1.0f;
        if (routing_ == 1)
        {
            if (awake_[0] && slot_[0].active()) { slot_[0].process(x, wa); da = slot_[0].dryC; }
            if (awake_[1] && slot_[1].active()) { slot_[1].process(x, wb); db = slot_[1].dryC; }
            cAB_ += wa[0] * wb[0] + wa[1] * wb[1];
            cAA_ += wa[0] * wa[0] + wa[1] * wa[1];
            cBB_ += wb[0] * wb[0] + wb[1] * wb[1];
            const float dg = gad * da + gbd * db;
            e[0] = x[0] * dg + gaw * wa[0] + gbw * wb[0];
            e[1] = x[1] * dg + gaw * wa[1] + gbw * wb[1];
        }
        else
        {
            float oa[2] = {x[0], x[1]};
            if (awake_[0] && slot_[0].active())
            {
                slot_[0].process(x, wa); da = slot_[0].dryC;
                for (int c = 0; c < 2; ++c) oa[c] = x[c] + gaw * (x[c] * da + wa[c] - x[c]);
            }
            e[0] = oa[0]; e[1] = oa[1];
            if (awake_[1] && slot_[1].active())
            {
                slot_[1].process(oa, wb); db = slot_[1].dryC;
                for (int c = 0; c < 2; ++c) e[c] = oa[c] + gbw * (oa[c] * db + wb[c] - oa[c]);
            }
        }
        const float topo = topoR_.next();
        e[0] = x[0] + topo * (e[0] - x[0]);
        e[1] = x[1] + topo * (e[1] - x[1]);

        // Tilt (wet tone): +-6 dB shelves around 700 Hz.
        const float gl = tiltGlR_.next(), gh = tiltGhR_.next();
        if (tiltOn_)
            for (int c = 0; c < 2; ++c) { const float lp = tiltLp_[c].lp(e[c], tiltC_); e[c] = lp * gl + (e[c] - lp) * gh; }

        // Haas width on the wet right channel.
        haas_.write(e[1]);
        e[1] = haas_.readLin(haasR_.next());

        // Sides: keep the dry centre, add only the wet's side signal.
        const float sd = sidesR_.next();
        if (sd > 0.0f)
        {
            const float dm = 0.5f * (x[0] + x[1]);
            const float es = 0.5f * (e[0] - e[1]);
            e[0] += sd * (dm + es - e[0]);
            e[1] += sd * (dm - es - e[1]);
        }

        const float g = mixR_.next() * duckR_.next();
        const float o = outR_.next();
        yl = x[0] + g * (e[0] - x[0]);
        yr = x[1] + g * (e[1] - x[1]);
        if (keepRun_)      // the lows of the input under the highs of the result
        {
            const float k = keepR_.next();
            yl += k * (keepLo_[0].run<false>(x[0]) + keepHi_[0].run<true>(yl) - yl);
            yr += k * (keepLo_[1].run<false>(x[1]) + keepHi_[1].run<true>(yr) - yr);
        }
        yl *= o; yr *= o;
    }

    // ------------------------------------------------------------------------------------------------------
    // Programs. Each starts from the defaults and changes what it needs.
    // ------------------------------------------------------------------------------------------------------
    struct PV { int i; float v; };
    void prog(const char* name, std::initializer_list<PV> changes)
    {
        std::vector<float> v((size_t)kNumParams);
        for (int i = 0; i < kNumParams; ++i) v[(size_t)i] = param(i).def;
        for (const PV& c : changes) v[(size_t)c.i] = c.v;
        addProgram(name, v);
    }
    void addPrograms()
    {
        // Chorus. Program 0 is also the MPC Sample's whole personality (it loads program 0 and shows six knobs):
        // a warm chorus that Morph turns into a slow phaser.
        prog("Warm Chorus", {{kAEngine, kChorus}, {kAMode, 2}, {kARate, 0.6f}, {kADepth, 45}, {kATone, -20},
                             {kBEngine, kPhaser}, {kBMode, 2}, {kBRate, 0.25f}, {kBDepth, 70}, {kBFeedback, 35},
                             {kTentacles, 15}, {kVintage, 25}, {kSpread, 90}});
        prog("Clean Sparkle", {{kAEngine, kChorus}, {kAMode, 3}, {kARate, 0.7f}, {kADepth, 38}, {kATone, 8},
             {kBEngine, kDimension}, {kBMode, 4},
             {kMorph, 25}, {kSpread, 150}, {kDuck, 25}});
        prog("Dimension Wide", {{kAEngine, kDimension}, {kAMode, 3}, {kADepth, 50},
                                {kBEngine, kEnsemble}, {kBMode, 4}, {kBRate, 0.5f}, {kBDepth, 50}, {kSpread, 120}});
        prog("String Ensemble", {{kAEngine, kEnsemble}, {kAMode, 1}, {kARate, 0.6f}, {kADepth, 70}, {kATone, -10},
                                 {kBEngine, kChorus}, {kBMode, 3}, {kBRate, 0.4f}, {kBDepth, 50}, {kSpread, 120},
                                 {kTentacles, 10}});
        prog("Tentacle Swarm", {{kAEngine, kChorus}, {kAMode, 3}, {kARate, 0.5f}, {kADepth, 60},
                                {kBEngine, kEnsemble}, {kBMode, 4}, {kBRate, 0.4f}, {kBDepth, 60},
                                {kMorph, 35}, {kTentacles, 85}, {kSpread, 120}});
        // Flangers
        prog("Jet Flange", {{kAEngine, kFlanger}, {kAMode, 1}, {kARate, 0.12f}, {kADepth, 75}, {kAFeedback, 78}, {kATone, 10},
                            {kBEngine, kThruZero}, {kBRate, 0.15f}, {kBDepth, 60}, {kSpread, 60},
                            {kFollow, 30}, {kFollowTgt, 0}, {kOutput, -5.0f}});
        prog("Tape Flange", {{kAEngine, kThruZero}, {kAMode, 2}, {kARate, 0.09f}, {kADepth, 70},
             {kBEngine, kThruZero}, {kBMode, 1}, {kBRate, 0.09f}, {kBDepth, 70},
             {kSpread, 0}, {kVintage, 25}});
        prog("Through-Zero", {{kAEngine, kThruZero}, {kAMode, 1}, {kARate, 0.15f}, {kADepth, 60}, {kAFeedback, 0},
                              {kBEngine, kFlanger}, {kBRate, 0.1f}, {kBDepth, 70}, {kBFeedback, 50},
                              {kSpread, 30}, {kDuck, 40}});
        prog("Metal Flange", {{kAEngine, kFlanger}, {kAMode, 2}, {kARate, 0.2f}, {kADepth, 60}, {kAFeedback, -80},
             {kBEngine, kFlanger}, {kBMode, 1}, {kBRate, 2.5f}, {kBDepth, 35}, {kBFeedback, 55},
             {kSpread, 90}, {kOutput, -0.5f}});
        prog("Barber Pole Up", {{kAEngine, kBarberFlange}, {kAMode, 1}, {kARate, 0.08f}, {kADepth, 65}, {kAFeedback, 55},
                                {kBEngine, kBarberPhase}, {kBMode, 2}, {kBRate, 0.06f}, {kBDepth, 70}, {kBFeedback, 40},
                                {kSpread, 45}, {kOutput, -2.0f}});
        // Phasers
        prog("Six-Stage Phase", {{kAEngine, kPhaser}, {kAMode, 2}, {kARate, 0.35f}, {kADepth, 70}, {kAFeedback, 45},
                                 {kBEngine, kPhaser}, {kBMode, 4}, {kBRate, 0.2f}, {kBDepth, 80}, {kBFeedback, 60},
                                 {kSpread, 90}, {kFollow, 25}, {kFollowTgt, 1}});
        prog("Slow Four", {{kAEngine, kPhaser}, {kAMode, 1}, {kARate, 0.18f}, {kADepth, 72},
             {kBEngine, kPhaser}, {kBMode, 1}, {kBRate, 1.6f}, {kBDepth, 65},
             {kSpread, 0}, {kVintage, 30}});
        prog("Two-Bar Phase", {{kAEngine, kPhaser}, {kAMode, 3}, {kASync, 1}, {kADiv, 16}, {kADepth, 80}, {kAFeedback, 55},
             {kBEngine, kBarberPhase}, {kBMode, 1}, {kBRate, 0.1f}, {kBDepth, 70}, {kBFeedback, 40},
             {kSpread, 60}, {kDuck, 30}});
        prog("Swirl Phaser", {{kAEngine, kBarberPhase}, {kAMode, 1}, {kARate, 0.1f}, {kADepth, 75}, {kAFeedback, 50},
                              {kBEngine, kPhaser}, {kBMode, 3}, {kBRate, 0.3f}, {kBDepth, 70}, {kSpread, 180}, {kOutput, 3.0f}});
        // Tremolo and pan
        prog("Surf Tremolo", {{kAEngine, kTremolo}, {kAMode, 1}, {kARate, 6.2f}, {kADepth, 72},
             {kBEngine, kTremolo}, {kBMode, 1}, {kBRate, 3.4f}, {kBDepth, 85},
             {kSpread, 0}, {kOutput, 2.0f}});
        prog("Ping-Pong Trem", {{kAEngine, kTremolo}, {kAMode, 1}, {kASync, 1}, {kADiv, mpc::dsp::kDivisionEighth}, {kADepth, 80},
             {kBEngine, kTremolo}, {kBMode, 1}, {kBSync, 1}, {kBDiv, mpc::dsp::kDivisionSixteenth}, {kBDepth, 90},
             {kSpread, 180}, {kOutput, 2.5f}});
        prog("Chop Gate", {{kAEngine, kTremolo}, {kAMode, 3}, {kASync, 1}, {kADiv, mpc::dsp::kDivisionEighth}, {kADepth, 100},
             {kBEngine, kTremolo}, {kBMode, 3}, {kBSync, 1}, {kBDiv, mpc::dsp::kDivisionSixteenth}, {kBDepth, 100},
             {kSpread, 0}, {kOutput, 1.0f}});
        prog("Slow Pan", {{kAEngine, kAutoPan}, {kAMode, 1}, {kASync, 1}, {kADiv, mpc::dsp::kDivisionBar}, {kADepth, 80},
             {kBEngine, kAutoPan}, {kBMode, 2}, {kBSync, 1}, {kBDiv, mpc::dsp::kDivisionEighth}, {kBDepth, 70}, {kOutput, -1.0f}});
        prog("Pulse Chorus", {{kAEngine, kChorus}, {kAMode, 2}, {kARate, 1.2f}, {kADepth, 85},
                              {kBEngine, kAutoPan}, {kBSync, 1}, {kBDiv, mpc::dsp::kDivisionHalf}, {kBDepth, 60}, {kBMode, 1},
                              {kRouting, 0}, {kMorph, 50}, {kPulse, 85}, {kPulseShape, 7}, {kPulseDiv, mpc::dsp::kDivisionSixteenth}});
        // Worn and wobbly
        prog("Dusty Warble", {{kAEngine, kVibrato}, {kAMode, 3}, {kARate, 0.9f}, {kADepth, 30}, {kATone, -35},
             {kBEngine, kChorus}, {kBMode, 1}, {kBRate, 0.5f}, {kBDepth, 40}, {kBTone, -35},
             {kTentacles, 45}, {kVintage, 60}, {kSpread, 15}, {kTilt, -15}});
        prog("Vintage Wobble", {{kAEngine, kChorus}, {kAMode, 1}, {kARate, 4.5f}, {kADepth, 35}, {kATone, -40},
                                {kBEngine, kVibrato}, {kBRate, 0.4f}, {kBDepth, 30},
                                {kVintage, 80}, {kTentacles, 30}, {kSpread, 180}, {kTilt, -20}});
        prog("Seasick Vibrato", {{kAEngine, kVibrato}, {kAMode, 3}, {kARate, 0.35f}, {kADepth, 55}, {kATone, -15},
                                 {kBEngine, kTremolo}, {kBSync, 1}, {kBDiv, mpc::dsp::kDivisionEighth}, {kBDepth, 50},
                                 {kTentacles, 50}, {kVintage, 40}, {kSpread, 40}});
        prog("Underwater", {{kAEngine, kVibrato}, {kAMode, 1}, {kARate, 0.7f}, {kADepth, 60}, {kATone, -75},
             {kBEngine, kPhaser}, {kBMode, 3}, {kBRate, 0.25f}, {kBDepth, 80}, {kBFeedback, 50}, {kBTone, -60},
             {kRouting, 0}, {kMorph, 50}, {kTentacles, 35}, {kSpread, 120}, {kOutput, 1.5f}});
        // Shifters
        prog("Shifter Spiral", {{kAEngine, kFreqShift}, {kAMode, 3}, {kARate, 0.5f}, {kADepth, 30}, {kAFeedback, 70}, {kATone, -30},
                                {kBEngine, kFreqShift}, {kBMode, 2}, {kBRate, 2.0f}, {kBDepth, 40}, {kBFeedback, 50},
                                {kMix, 70}, {kSpread, 90}});
        prog("Drift Apart", {{kAEngine, kFreqShift}, {kAMode, 3}, {kARate, 0.25f}, {kADepth, 0},
             {kBEngine, kFreqShift}, {kBMode, 3}, {kBRate, 2.0f}, {kBDepth, 0},
             {kMix, 50}, {kSpread, 90}, {kOutput, 1.5f}});
        prog("Ring Bell", {{kAEngine, kFreqShift}, {kAMode, 4}, {kARate, 2.2f}, {kADepth, 100},
             {kBEngine, kFreqShift}, {kBMode, 4}, {kBRate, 6.0f}, {kBDepth, 100},
             {kMix, 45}, {kSpread, 30}, {kOutput, 2.0f}});
        // The low end stays dry
        prog("Bass Chorus", {{kAEngine, kChorus}, {kAMode, 2}, {kARate, 0.5f}, {kADepth, 60},
             {kBEngine, kPhaser}, {kBMode, 1}, {kBRate, 0.3f}, {kBDepth, 70}, {kBFeedback, 30},
             {kLowKeep, 220}, {kSpread, 120}, {kVintage, 15}});
        prog("Whole Mix Sweep", {{kAEngine, kPhaser}, {kAMode, 2}, {kASync, 1}, {kADiv, 16}, {kADepth, 75}, {kAFeedback, 40},
             {kBEngine, kThruZero}, {kBMode, 2}, {kBSync, 1}, {kBDiv, 16}, {kBDepth, 65},
             {kLowKeep, 180}, {kSpread, 40}, {kDuck, 25}, {kFlipTime, 3}});
        // Two slots at play: hold Flip, or turn Morph
        prog("Flip Side", {{kAEngine, kChorus}, {kAMode, 2}, {kARate, 0.5f}, {kADepth, 30},
             {kBEngine, kFlanger}, {kBMode, 1}, {kBRate, 0.35f}, {kBDepth, 80}, {kBFeedback, 75},
             {kSpread, 90}, {kVintage, 15}});
        prog("Morph Flange-to-Phase", {{kAEngine, kFlanger}, {kASync, 1}, {kADiv, 16}, {kADepth, 70}, {kAFeedback, 60},
                                       {kBEngine, kPhaser}, {kBSync, 1}, {kBDiv, mpc::dsp::kDivisionBar}, {kBMode, 3}, {kBDepth, 75}, {kBFeedback, 50},
                                       {kMorph, 50}, {kSpread, 90}});
        prog("Slow Build", {{kAEngine, kChorus}, {kAMode, 2}, {kARate, 0.4f}, {kADepth, 35},
             {kBEngine, kFlanger}, {kBMode, 1}, {kBRate, 0.2f}, {kBDepth, 80}, {kBFeedback, 75},
             {kFlipTime, 5}, {kLowKeep, 150}, {kSpread, 90}});
        // Pulse swaps the slots in time
        prog("Offbeat Jets", {{kAEngine, kPhaser}, {kAMode, 2}, {kARate, 0.25f}, {kADepth, 70}, {kAFeedback, 40},
             {kBEngine, kFlanger}, {kBMode, 1}, {kBRate, 0.3f}, {kBDepth, 75}, {kBFeedback, 78},
             {kPulse, 100}, {kPulseShape, 8}, {kPulseDiv, mpc::dsp::kDivisionSixteenth}, {kPulseTgt, 1}, {kLowKeep, 150}});
        prog("Tresillo Swap", {{kAEngine, kDimension}, {kAMode, 3}, {kADepth, 50},
             {kBEngine, kFreqShift}, {kBMode, 4}, {kBRate, 2.2f}, {kBDepth, 100},
             {kPulse, 60}, {kPulseShape, 6}, {kPulseDiv, mpc::dsp::kDivisionSixteenth}, {kPulseTgt, 1}, {kLowKeep, 150}, {kSpread, 60}});
    }
};

MPC_PLUGIN_ENTRY(Jellyfish)
