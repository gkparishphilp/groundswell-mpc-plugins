// Soundings - an EQ that listens. Groundswell, MIT.
//
// Signal flow (no delay anywhere):
//
//   in L, R -> middle and sides
//     -> Learn's correction: 16 bells, 0.6 octave apart, scaled by Amount
//     -> Low Cut -> Low shelf -> Mid 1, 2, 3 (each can also move with the sound: Dyn) -> High shelf -> Air -> High Cut
//     -> Width and Mono Bass (the sides only) -> back to L, R
//     -> Tame: 40 narrow bands; what rings out above its neighbours is turned down while it rings
//     -> Auto Level (undoes the change in loudness the EQ makes) -> Output
//
//   Analyser: 31 third-octave bands of the input. Learn averages them, Auto Level weighs the curve with them, and the
//   screen shows them with the curve added.
//
// Learn writes what it heard into 16 saved values, not into the EQ: turning Target or Amount afterwards works out the
// correction again, and the bands stay yours. Choosing a program leaves them alone.
//
// Coefficients are worked out every 32 samples at most, and only while something moves.

#include "mpc_plugin.h"
#include "dsp/math.h"

#include "Filters.h"
#include "Banks.h"
#include "Learn.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace snd;

// Parameter order is permanent: append new ones at the end.
enum ParamIndex
{
    kOutput = 0,    // dB after everything. Parameter 0: the host nudges it on load
    kLearn,         // on while it listens; goes off by itself
    kTarget,        // what the track should sound like
    kAmount,        // % of the correction
    kBefore,        // hold: the sound as it came in, at the same loudness
    kTameAmt,       // %
    kAir,           // % of a wide lift at the very top
    kWidth,         // % 0 = mono, 100 = as it is
    kLowCut,        // Hz, at the bottom = Off
    kLowFreq, kLowGain,
    kSlope,         // 12 / 24 dB per octave, both cuts
    kHighCut,       // Hz, at the top = Off
    kHighFreq, kHighGain,
    kFreq1, kGain1, kQ1, kDyn1,     // Dyn: dB more (or less) while that range is louder than usual
    kFreq2, kGain2, kQ2, kDyn2,
    kFreq3, kGain3, kQ3, kDyn3,
    kListen,        // hold: only what one band works on
    kListenTo,
    kLowPlace, kPlace1, kPlace2, kPlace3, kHighPlace,    // Stereo / Middle / Sides
    kMonoBass,      // Hz, at the bottom = Off
    kTameFocus,
    kTameSpeed,     // % slow .. fast
    kAutoLevel,
    kDisplay,       // the live screen
    kHeard0,        // 16: what Learn heard
    kSpec0 = kHeard0 + kHeard,      // 31: the screen's bars
    kCurve0 = kSpec0 + kBands,      // 31: the screen's curve
    kNumParams = kCurve0 + kBands
};

enum { kToLow = 0, kTo1, kTo2, kTo3, kToHigh, kToTame };

constexpr int kChunk = 32;
constexpr int kTakeEvery = 1024;
constexpr float kLowCutOff = 20.5f, kHighCutOff = 19900.0f, kMonoOff = 20.5f;
constexpr int kSpecSteps = 29, kCurveSteps = 40;      // frames - 1
constexpr float kSpecBottom = -66.0f, kSpecTop = -12.0f;

// One band of the EQ: its section, its gliding controls, and how much of it is heard in the middle and the sides.
struct Band
{
    Section s;
    float f = 1000, g = 0, q = 1;                 // where the controls are now
    float mix[2] = {1, 1};
    bool started = false;

    bool idle() const { return !s.on; }
};

} // namespace

class Soundings : public mpc::Plugin
{
public:
    Soundings() : mpc::Plugin(makeInfo())
    {
        auto hidden = [](mpc::Param p, bool saved) { p.automatable = false; p.saved = saved; return p; };
        auto hold = [](mpc::Param p) { p.saved = false; return p; };
        const std::vector<std::string> places = {"Stereo", "Middle", "Sides"};

        addParam(mpc::floatParam ("output",    "Output",     -24.0f, 12.0f, 0.0f, "", 1));
        addParam(hold(mpc::boolParam("learn",  "Learn",      false)));
        addParam(mpc::choiceParam("target",    "Target",     {"Smooth", "Full Mix", "Drums", "Kick", "Snare", "Bass", "Vocal", "Guitar", "Keys", "Synth"}, kSmooth));
        addParam(mpc::floatParam ("amount",    "Amount",     0.0f, 100.0f, 60.0f, "%", 0));
        addParam(hold(mpc::boolParam("before", "Before",     false)));
        addParam(mpc::floatParam ("tame",      "Tame",       0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::floatParam ("air",       "Air",        0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::floatParam ("width",     "Width",      0.0f, 200.0f, 100.0f, "%", 0));
        addParam(mpc::logParam   ("lowcut",    "Low Cut",    20.0f, 500.0f, 20.0f, "", 0));
        addParam(mpc::logParam   ("lowfreq",   "Low Freq",   30.0f, 500.0f, 100.0f, "", 0));
        addParam(mpc::floatParam ("lowgain",   "Low Gain",   -15.0f, 15.0f, 0.0f, "", 1));
        addParam(mpc::choiceParam("slope",     "Cut Slope",  {"12 dB", "24 dB"}, 0));
        addParam(mpc::logParam   ("highcut",   "High Cut",   2000.0f, 20000.0f, 20000.0f, "", 0));
        addParam(mpc::logParam   ("highfreq",  "High Freq",  1000.0f, 16000.0f, 6000.0f, "", 0));
        addParam(mpc::floatParam ("highgain",  "High Gain",  -15.0f, 15.0f, 0.0f, "", 1));
        static const float at[3] = {250.0f, 1000.0f, 3500.0f};
        for (int i = 0; i < 3; ++i)
        {
            const std::string n = std::to_string(i + 1);
            addParam(mpc::logParam  (("freq" + n).c_str(), ("Freq " + n).c_str(), 30.0f, 16000.0f, at[i], "", 0));
            addParam(mpc::floatParam(("gain" + n).c_str(), ("Gain " + n).c_str(), -15.0f, 15.0f, 0.0f, "", 1));
            addParam(mpc::logParam  (("q" + n).c_str(),    ("Q " + n).c_str(),    0.3f, 12.0f, 1.0f, "", 2));
            addParam(mpc::floatParam(("dyn" + n).c_str(),  ("Dyn " + n).c_str(),  -12.0f, 12.0f, 0.0f, "", 1));
        }
        addParam(hold(mpc::boolParam("listen", "Listen",     false)));
        addParam(mpc::choiceParam("listento",  "Listen To",  {"Low", "Mid 1", "Mid 2", "Mid 3", "High", "Tame"}, kTo1));
        addParam(mpc::choiceParam("lowplace",  "Low Place",  places, 0));
        addParam(mpc::choiceParam("place1",    "Place 1",    places, 0));
        addParam(mpc::choiceParam("place2",    "Place 2",    places, 0));
        addParam(mpc::choiceParam("place3",    "Place 3",    places, 0));
        addParam(mpc::choiceParam("highplace", "High Place", places, 0));
        addParam(mpc::logParam   ("monobass",  "Mono Bass",  20.0f, 400.0f, 20.0f, "", 0));
        addParam(mpc::choiceParam("tamefocus", "Tame Focus", {"All", "Mud", "Harsh", "Ess"}, 0));
        addParam(mpc::floatParam ("tamespeed", "Tame Speed", 0.0f, 100.0f, 50.0f, "%", 0));
        addParam(mpc::boolParam  ("autolevel", "Auto Level", true));
        addParam(mpc::boolParam  ("display",   "Display",    true));
        for (int i = 0; i < kHeard; ++i)
        {
            const std::string n = std::to_string(i + 1);
            addParam(hidden(mpc::floatParam(("heard" + n).c_str(), ("Heard " + n).c_str(), kNotHeard, 20.0f, kNotHeard, "", 1), true));
        }
        for (int i = 0; i < kBands; ++i)
        {
            const std::string n = std::to_string(i + 1);
            addParam(hidden(mpc::floatParam(("spec" + n).c_str(), ("Spec " + n).c_str(), 0.0f, 1.0f, 0.0f, "", 2), false));
        }
        for (int i = 0; i < kBands; ++i)
        {
            const std::string n = std::to_string(i + 1);
            addParam(hidden(mpc::floatParam(("curve" + n).c_str(), ("Curve " + n).c_str(), 0.0f, 1.0f, 0.5f, "", 2), false));
        }
        addPrograms();
        for (int i = 0; i < kBands; ++i) { shownSpec_[i] = 0; shownCurve_[i] = wantCurve_[i] = kCurveSteps / 2; }
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = sampleRate;
        analyser_.prepare(sr_);
        tame_.prepare(sr_);
        for (int i = 0; i < kBands; ++i)
        {
            const double hz = bandHz(i), s = std::sin(kPiD * std::min(0.5, hz / sr_));
            sin2_[i] = s * s;
            usable_[i] = hz < 0.47 * sr_;
            // roughly how loud the ear finds each band
            weight_[i] = mpc::dsp::dbToGain(hz < 50 ? -18.0f : hz < 100 ? -9.0f : hz < 200 ? -4.0f : hz < 1500 ? 0.0f : hz < 7000 ? 3.0f : hz < 12000 ? 0.0f : -6.0f);
            weight_[i] *= weight_[i];
        }
        solveMatch();
        reset();
    }

    void reset() override
    {
        analyser_.reset(); tame_.reset();
        for (Band& b : match_) start(b);
        for (Band* b : {&cut_[0], &cut_[1], &low_, &mid_[0], &mid_[1], &mid_[2], &high_, &air_, &top_[0], &top_[1], &mono_, &ess_}) start(*b);
        for (int i = 0; i < 3; ++i) { det_[i] = Det(); dyn_[i] = 0; }
        for (int i = 0; i < kBands; ++i) usual_[i] = fast_[i] = 0;
        solo_.clear();
        taken_ = 0; autoDb_ = 0; gain_ = -1; width_ = getWidth(); beforeMix_ = listenMix_ = tameAmt_ = 0;
        heardDirty_ = true; snap_ = true;
        learning_ = false; drawIn_ = 0; next_ = 0;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1) return;
        const float* inL = (ctx.inputs && ctx.numInputs > 0) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.inputs && ctx.numInputs > 1) ? ctx.inputs[1] : inL;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;

        readControls(ctx.transport);
        for (int pos = 0; pos < n; pos += kChunk)
        {
            const int m = std::min(kChunk, n - pos);
            for (int i = 0; i < m; ++i)
            {
                l_[i] = inL ? inL[pos + i] : 0.0f;
                r_[i] = inR ? inR[pos + i] : 0.0f;
                if (!(std::fabs(l_[i]) < 64.0f)) l_[i] = 0.0f;       // also catches NaN
                if (!(std::fabs(r_[i]) < 64.0f)) r_[i] = 0.0f;
            }
            chunk(m);
            for (int i = 0; i < m; ++i)
            {
                if (outR) { outL[pos + i] = l_[i]; outR[pos + i] = r_[i]; }
                else outL[pos + i] = 0.5f * (l_[i] + r_[i]);
            }
        }
        report();
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        char b[32];
        auto db = [&](float x) { if (std::fabs(x) < 0.05f) out = "0.0 dB"; else { std::snprintf(b, sizeof(b), "%+.1f dB", (double)x); out = b; } return true; };
        auto hz = [&](float x) {
            if (x < 999.5f) std::snprintf(b, sizeof(b), "%.0f Hz", (double)x);
            else std::snprintf(b, sizeof(b), x < 9995.0f ? "%.2f kHz" : "%.1f kHz", (double)x * 0.001);
            out = b; return true;
        };
        switch (index)
        {
            case kOutput: case kLowGain: case kHighGain: case kGain1: case kGain2: case kGain3: return db(v);
            case kDyn1: case kDyn2: case kDyn3: if (std::fabs(v) < 0.05f) { out = "Off"; return true; } return db(v);
            case kLowCut: if (v < kLowCutOff) { out = "Off"; return true; } return hz(v);
            case kMonoBass: if (v < kMonoOff) { out = "Off"; return true; } return hz(v);
            case kHighCut: if (v > kHighCutOff) { out = "Off"; return true; } return hz(v);
            case kLowFreq: case kHighFreq: case kFreq1: case kFreq2: case kFreq3: return hz(v);
            default: return false;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name           = "Soundings";
        info.vendor         = "Groundswell";
        info.uniqueId       = MPC_FOURCC('G', 'L', '2', 'n');   // must match plugin.json "uid"
        info.version        = 1000;            // 1.0.0.0
        info.isInstrument   = false;
        info.numInputs      = 2;
        info.numOutputs     = 2;
        info.latencySamples = 0;
        info.tailSamples    = 4096;
        return info;
    }

    // A program holds the controls only, never what Learn heard: trying presets must not forget your track.
    void addProgram(const char* name, std::vector<float> v)
    {
        if (v.size() > (size_t)kHeard0) v.resize((size_t)kHeard0);
        mpc::Plugin::addProgram(name, std::move(v));
    }
    void addPrograms()
    {
#include "Bank.inc"
    }

    // ---- controls ---------------------------------------------------------------------------------
    float getWidth() const { return get(kWidth) * 0.01f; }
    static void start(Band& b) { b.s.clear(); b.s.on = false; b.started = false; }
    double w0(float hz) const { return std::min(0.47 * 2.0 * kPiD, 2.0 * kPiD * hz / sr_); }

    // How the 16 bells add up at each other's centres, turned round: the gains that give the wanted curve.
    void solveMatch()
    {
        double m[kHeard][kHeard * 2] = {};
        for (int j = 0; j < kHeard; ++j)
        {
            const Coef c = bell(w0((float)heardHz(j)), 6.0, kMatchQ);
            for (int i = 0; i < kHeard; ++i)
            {
                const double s = std::sin(0.5 * w0((float)heardHz(i)));
                m[i][j] = 10.0 * std::log10(c.mag2(s * s)) / 6.0;
            }
        }
        for (int i = 0; i < kHeard; ++i) m[i][kHeard + i] = 1.0;
        for (int c = 0; c < kHeard; ++c)
        {
            const double d = 1.0 / m[c][c];
            for (int k = 0; k < kHeard * 2; ++k) m[c][k] *= d;
            for (int r = 0; r < kHeard; ++r)
                if (r != c) { const double f = m[r][c]; for (int k = 0; k < kHeard * 2; ++k) m[r][k] -= f * m[c][k]; }
        }
        for (int i = 0; i < kHeard; ++i) for (int j = 0; j < kHeard; ++j) inv_[i][j] = (float)m[i][kHeard + j];
    }

    void readControls(const mpc::Transport& t)
    {
        bool moved = heardDirty_ || getInt(kTarget) != target_;
        for (int i = 0; i < kHeard; ++i) { const float h = get(kHeard0 + i); if (h != heard_[i]) { heard_[i] = h; moved = true; } }
        if (moved)
        {
            heardDirty_ = false; target_ = getInt(kTarget);
            float want[kHeard];
            correction(heard_, target_, want);
            for (int i = 0; i < kHeard; ++i)
            {
                float g = 0;
                for (int j = 0; j < kHeard; ++j) g += inv_[i][j] * want[j];
                matchDb_[i] = mpc::clamp(g, -14.0f, 12.0f);
            }
        }
        const bool learn = getBool(kLearn);
        if (learn && !learning_)
        {
            learning_ = true; learnt_ = 0;
            for (float& a : learnSum_) a = 0;
            const float bars = t.bpm > 20.0 ? (float)(4.0 * 240.0 / t.bpm) : 8.0f;
            learnFor_ = t.playing ? mpc::clamp(bars, 4.0f, 12.0f) : 8.0f;
        }
        else if (!learn && learning_) finishLearn();
    }

    void finishLearn()
    {
        learning_ = false;
        if (learnt_ >= 1.0f)               // less than a second is a slip of the finger
        {
            for (int i = 0; i < kHeard; ++i)
            {
                // between the two analyser bands it falls in
                const double x = 10.0 * std::log10(heardHz(i) / 20.0);
                const int k = std::min(kBands - 2, (int)x);
                const float a = powDb(learnSum_[k] / learnt_), b = usable_[k + 1] ? powDb(learnSum_[k + 1] / learnt_) : a;
                const float h = mpc::clamp(a + (float)(x - k) * (b - a), -98.0f, 20.0f);
                set(kHeard0 + i, h);
            }
        }
        if (getBool(kLearn)) { set(kLearn, 0); notifyHostParameterChanged(kLearn); }
    }

    // ---- audio ------------------------------------------------------------------------------------
    enum Shape { kBell, kLowShelf, kHighShelf, kHighPass, kLowPass };

    // Glide one band to where its controls are and run it. `amt`: how much of it, for the cuts (0 = switched off).
    void band(Band& b, Shape shape, float f, float g, float q, int place, int n, float amt = 1.0f)
    {
        const bool cut = shape == kHighPass || shape == kLowPass;
        const float want[2] = {place == 2 ? 0.0f : amt, place == 1 ? 0.0f : amt};
        const bool wanted = cut ? amt > 0 : std::fabs(g) > 0.01f;
        if (!b.started)
        {
            b.started = true; b.f = f; b.q = q; b.g = snap_ ? g : 0.0f;
            for (int c = 0; c < 2; ++c) b.mix[c] = (snap_ || !cut) ? want[c] : 0.0f;
            b.s.on = false;
        }
        if (!b.s.on)
        {
            if (!wanted) { b.f = f; b.q = q; b.g = 0; if (!cut) { b.mix[0] = want[0]; b.mix[1] = want[1]; } else b.mix[0] = b.mix[1] = 0; return; }
            b.s.on = true; b.s.clear(); b.f = f; b.q = q;
            b.s.jump(design(shape, b.f, b.g, b.q));
        }
        const float k = glide_;
        const float df = f / b.f, dq = q / b.q, dg = g - b.g;
        if (std::fabs(df - 1.0f) > 1e-4f || std::fabs(dq - 1.0f) > 1e-3f || std::fabs(dg) > 0.005f)
        {
            b.f = std::fabs(df - 1.0f) > 2e-3f ? b.f * (1.0f + k * (df - 1.0f) / (df > 1.0f ? df : 1.0f)) : f;
            b.q = std::fabs(dq - 1.0f) > 5e-3f ? b.q + k * (q - b.q) : q;
            b.g = std::fabs(dg) > 0.01f ? b.g + k * dg : g;
            b.s.glide(design(shape, b.f, b.g, b.q));
        }
        float on = 0;
        for (int c = 0; c < 2; ++c)
        {
            const float m0 = b.mix[c], m1 = std::fabs(want[c] - m0) < 0.002f ? want[c] : m0 + 0.4f * k * (want[c] - m0);      // slower than the knobs: no corner
            b.mix[c] = m1; on = std::max(on, m1);
            double* x = c ? s_ : m_;
            if (m0 == 1.0f && m1 == 1.0f) b.s.run(x, n, c);
            else
            {
                double dry[kChunk];
                std::copy(x, x + n, dry);
                b.s.run(x, n, c);               // it runs even unheard, so that it can be faded in
                const double d = (m1 - m0) / n;
                for (int i = 0; i < n; ++i) x[i] = dry[i] + (m0 + d * (i + 1)) * (x[i] - dry[i]);
            }
        }
        b.s.arrived();
        if (!wanted && (cut ? on <= 0.0f : std::fabs(b.g) <= 0.01f)) b.s.on = false;
    }
    Coef design(Shape s, float f, float g, float q) const
    {
        switch (s)
        {
            case kBell:      return bell(w0(f), g, q);
            case kLowShelf:  return lowShelf(w0(f), g, q);
            case kHighShelf: return highShelf(w0(f), g, q);
            case kHighPass:  return highPass(w0(f), q);
            default:         return lowPass(w0(f), q);
        }
    }

    // How far a dynamic band has moved: 0 while its range is at its usual level, 1 when it is 9 dB over.
    struct Det { double c1 = 0, c2 = 0, sum = 0; float env = 0, usual = 0; int at = 0; };
    float dynamic(int b, float hz, float q, int place, int n)
    {
        Det& d = det_[b];
        const double g = std::tan(0.5 * w0(hz)), k = 1.0 / mpc::clamp(q, 0.5f, 4.0f), a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double* x = place == 2 ? s_ : m_;
        double c1 = d.c1, c2 = d.c2, sum = 0;
        for (int i = 0; i < n; ++i)
        {
            const double v3 = x[i] - c2, v1 = a1 * c1 + a2 * v3, v2 = c2 + a2 * c1 + a3 * v3;
            c1 = 2 * v1 - c1; c2 = 2 * v2 - c2;
            sum += v1 * v1;
        }
        d.c1 = c1; d.c2 = c2;
        const float p = (float)(sum * k * k / n), t = (float)(n / sr_);
        d.env += (p > d.env ? t / (t + 0.006f) : t / (t + 0.09f)) * (p - d.env);
        if (d.env < 1e-7f) return 0.0f;
        if (d.usual < 1e-9f) d.usual = d.env;
        d.usual += t / (t + 2.5f) * (d.env - d.usual);
        return mpc::clamp((powDb(d.env) - powDb(d.usual) - 1.0f) * 0.125f, 0.0f, 1.0f);
    }

    void chunk(int n)
    {
        glide_ = (float)(n / (n + 0.012 * sr_));
        float dryL[kChunk], dryR[kChunk];
        std::copy(l_, l_ + n, dryL); std::copy(r_, r_ + n, dryR);

        const bool autoOn = getBool(kAutoLevel), draw = getBool(kDisplay);
        if (autoOn || draw || learning_) { analyser_.run(l_, r_, n); taken_ += n; if (taken_ >= kTakeEvery) take(autoOn, draw); }
        else { taken_ = 0; autoT_ = 0; }

        for (int i = 0; i < n; ++i) { m_[i] = 0.5 * ((double)l_[i] + r_[i]); s_[i] = 0.5 * ((double)l_[i] - r_[i]); }

        float dynT[3] = {0, 0, 0};
        for (int i = 0; i < 3; ++i)
        {
            const float amt = get(kDyn1 + 4 * i);
            if (std::fabs(amt) > 0.05f) dynT[i] = amt * dynamic(i, get(kFreq1 + 4 * i), get(kQ1 + 4 * i), getInt(kPlace1 + i), n);
            else det_[i] = Det();
        }

        const float amount = get(kAmount) * 0.01f;
        for (int i = 0; i < kHeard; ++i)
            if (heardHz(i) < 0.47 * sr_) band(match_[i], kBell, (float)heardHz(i), amount * matchDb_[i], kMatchQ, 0, n);

        const bool steep = getInt(kSlope) == 1;
        const float lc = get(kLowCut), hc = get(kHighCut);
        const float lcOn = lc >= kLowCutOff ? 1.0f : 0.0f, hcOn = hc <= kHighCutOff ? 1.0f : 0.0f;
        band(cut_[0], kHighPass, lc, 0, steep ? 0.5412f : 0.7071f, 0, n, lcOn);
        band(cut_[1], kHighPass, lc, 0, 1.3066f, 0, n, steep ? lcOn : 0.0f);
        band(low_, kLowShelf, get(kLowFreq), get(kLowGain), 0.7071f, getInt(kLowPlace), n);
        for (int i = 0; i < 3; ++i)
            band(mid_[i], kBell, get(kFreq1 + 4 * i), mpc::clamp(get(kGain1 + 4 * i) + dynT[i], -18.0f, 18.0f), get(kQ1 + 4 * i), getInt(kPlace1 + i), n);
        band(high_, kHighShelf, get(kHighFreq), get(kHighGain), 0.7071f, getInt(kHighPlace), n);
        band(air_, kHighShelf, 13000.0f, 0.12f * get(kAir), 0.5f, 0, n);
        band(top_[0], kLowPass, hc, 0, steep ? 0.5412f : 0.7071f, 0, n, hcOn);
        band(top_[1], kLowPass, hc, 0, 1.3066f, 0, n, steep ? hcOn : 0.0f);

        // the sides: kept out of the bass, then widened or narrowed
        const float mb = get(kMonoBass);
        band(mono_, kHighPass, mb, 0, 0.7071f, 2, n, mb >= kMonoOff ? 1.0f : 0.0f);
        const float w1 = width_ + glide_ * (getWidth() - width_), dw = (w1 - width_) / n;
        for (int i = 0; i < n; ++i)
        {
            const double s = s_[i] * (width_ + dw * (i + 1));
            l_[i] = (float)(m_[i] + s); r_[i] = (float)(m_[i] - s);
        }
        width_ = std::fabs(w1 - getWidth()) < 1e-4f ? getWidth() : w1;

        const bool listen = getBool(kListen);
        const int to = getInt(kListenTo);
        const float tameT = get(kTameAmt) * 0.01f;
        if (tameT > 0.0f || tameAmt_ > 0.0f)
        {
            if (tameAmt_ <= 0.0f) { tame_.reset(); tame_.narrow = getInt(kTameFocus) == 3 ? 0.0f : 1.0f; start(ess_); }
            tameAmt_ = tameT > 0.0f ? tameT : (tame_.deepest() > 0.02f || ess_.s.on ? 1e-4f : 0.0f);      // let the last cuts go first
            const float rel = 260.0f * std::pow(0.08f, get(kTameSpeed) * 0.01f);
            float tl[kChunk], tr[kChunk];
            std::copy(l_, l_ + n, tl); std::copy(r_, r_ + n, tr);
            tame_.run(l_, r_, n, tameT, getInt(kTameFocus), rel);
            for (int i = 0; i < n; ++i) { m_[i] = l_[i]; s_[i] = r_[i]; }       // here simply left and right
            const float slow = glide_;
            glide_ = (float)(n / (n + 0.003 * sr_));
            band(ess_, kHighShelf, 5500.0f, -tame_.ess(), 0.7071f, 0, n);
            glide_ = slow;
            for (int i = 0; i < n; ++i) { l_[i] = (float)m_[i]; r_[i] = (float)s_[i]; }
            for (int i = 0; i < n; ++i) { tl[i] -= l_[i]; tr[i] -= r_[i]; }
            if (to == kToTame) { std::copy(tl, tl + n, hearL_); std::copy(tr, tr + n, hearR_); }
        }
        else if (to == kToTame) for (int i = 0; i < n; ++i) hearL_[i] = hearR_[i] = 0;

        // Listen: one band's range and nothing else
        if (listen || listenMix_ > 0.0f)
        {
            if (to != kToTame)
            {
                if (listenMix_ <= 0.0f) solo_.clear();
                const Coef c = to == kToLow ? lowPass(w0(get(kLowFreq) * 1.4f), 0.7071)
                             : to == kToHigh ? highPass(w0(get(kHighFreq) * 0.7f), 0.7071)
                             : bandPass(w0(get(kFreq1 + 4 * (to - 1))), std::max(0.7f, get(kQ1 + 4 * (to - 1))));
                double x[2][kChunk];
                for (int i = 0; i < n; ++i) { x[0][i] = l_[i]; x[1][i] = r_[i]; }
                if (listenMix_ <= 0.0f) solo_.jump(c); else solo_.glide(c);
                solo_.run(x[0], n, 0); solo_.run(x[1], n, 1); solo_.arrived();
                for (int i = 0; i < n; ++i) { hearL_[i] = (float)x[0][i]; hearR_[i] = (float)x[1][i]; }
            }
            fade(listenMix_, listen, n, hearL_, hearR_);
        }

        // level
        const float aT = autoOn ? autoT_ : 0.0f;
        autoDb_ += (float)(n / (n + 0.25 * sr_)) * (aT - autoDb_);
        if (!autoOn && std::fabs(autoDb_) < 0.001f) autoDb_ = 0;
        if (snap_) autoDb_ = aT;
        const bool before = getBool(kBefore);
        const float g1 = autoDb_ == 0.0f ? 1.0f : mpc::dsp::dbToGain(autoDb_);
        if (gain_ < 0) gain_ = g1;
        const float dg = (g1 - gain_) / n;
        for (int i = 0; i < n; ++i) { const float g = gain_ + dg * (i + 1); l_[i] *= g; r_[i] *= g; }
        gain_ = g1;
        if (before || beforeMix_ > 0.0f) fade(beforeMix_, before, n, dryL, dryR);

        const float oT = get(kOutput), o1 = std::fabs(oT) < 0.01f ? 1.0f : mpc::dsp::dbToGain(oT);
        if (snap_) out_ = o1;
        const float o2 = std::fabs(o1 - out_) < 1e-4f ? o1 : out_ + glide_ * (o1 - out_), od = (o2 - out_) / n;
        for (int i = 0; i < n; ++i) { const float g = out_ + od * (i + 1); l_[i] *= g; r_[i] *= g; }
        out_ = o2;
        snap_ = false;
    }

    static Coef bandPass(double w, double q)
    {
        const double a = std::sin(w) / (2.0 * q), g = 1.0 / (1.0 + a);
        return {a * g, 0.0, -a * g, -2.0 * std::cos(w) * g, (1.0 - a) * g};
    }
    // Cross-fade l_, r_ with another sound over 12 ms.
    void fade(float& mix, bool on, int n, const float* x, const float* y)
    {
        const float step = (float)(1.0 / (0.012 * sr_));
        for (int i = 0; i < n; ++i)
        {
            mix = on ? std::min(1.0f, mix + step) : std::max(0.0f, mix - step);
            l_[i] += mix * (x[i] - l_[i]); r_[i] += mix * (y[i] - r_[i]);
        }
    }

    // ---- what the analyser is for -----------------------------------------------------------------
    void take(bool autoOn, bool draw)
    {
        float p[kBands], all = 0;
        analyser_.take(p, taken_);
        const float t = (float)(taken_ / sr_);
        taken_ = 0;
        for (int i = 0; i < kBands; ++i) { if (!usable_[i]) p[i] = 0; all += p[i]; }
        const bool sounding = all > 1e-6f;

        if (learning_ && sounding)
        {
            for (int i = 0; i < kBands; ++i) learnSum_[i] += p[i] * t;
            learnt_ += t;
            if (learnt_ >= learnFor_) finishLearn();
        }
        if (!autoOn && !draw) return;

        // the curve as it is now, in dB: what is heard in the middle
        float curve[kBands];
        double h2[kBands];
        for (double& h : h2) h = 1.0;
        auto add = [&](const Band& b) { if (b.s.on && b.mix[0] > 0.5f) for (int i = 0; i < kBands; ++i) h2[i] *= b.s.c.mag2(sin2_[i]); };
        for (const Band& b : match_) add(b);
        for (const Band& b : mid_) add(b);
        add(cut_[0]); add(cut_[1]); add(low_); add(high_); add(air_); add(top_[0]); add(top_[1]);
        for (int i = 0; i < kBands; ++i) curve[i] = powDb((float)h2[i]);

        if (sounding)
        {
            const bool fresh = usual_[10] + usual_[17] + usual_[24] <= 0.0f;
            const float k = fresh ? 1.0f : t / (t + 1.5f);
            float in = 0, out = 0;
            for (int i = 0; i < kBands; ++i)
            {
                usual_[i] += k * (p[i] - usual_[i]);
                in += weight_[i] * usual_[i]; out += weight_[i] * usual_[i] * (float)std::min(h2[i], 1000.0);
            }
            autoT_ = in > 0 ? mpc::clamp(powDb(in) - powDb(out), -15.0f, 15.0f) : 0.0f;
            if (std::fabs(autoT_) < 0.02f) autoT_ = 0;
        }

        if (!draw) return;
        for (int i = 0; i < kBands; ++i) fast_[i] += (p[i] > fast_[i] ? t / (t + 0.02f) : t / (t + 0.22f)) * (p[i] - fast_[i]);
        drawIn_ -= t;
        if (drawIn_ > 0) return;
        drawIn_ = 0.09f;
        for (int i = 0; i < kBands; ++i)
        {
            const float level = (powDb(fast_[i]) + curve[i] - kSpecBottom) / (kSpecTop - kSpecBottom);
            wantSpec_[i] = (int)std::lround(mpc::clamp(level, 0.0f, 1.0f) * kSpecSteps);
            wantCurve_[i] = (int)std::lround(mpc::clamp(curve[i] / 30.0f + 0.5f, 0.0f, 1.0f) * kCurveSteps);
        }
    }

    // Tell the host about the screen a few columns at a time, and only those that changed.
    void report()
    {
        if (!getBool(kDisplay))
            for (int i = 0; i < kBands; ++i) { wantSpec_[i] = 0; wantCurve_[i] = kCurveSteps / 2; }
        int left = 4;
        for (int k = 0; k < 2 * kBands && left > 0; ++k)
        {
            const int i = next_;
            next_ = (next_ + 1) % (2 * kBands);
            const bool spec = i < kBands;
            const int b = spec ? i : i - kBands;
            int& shown = spec ? shownSpec_[b] : shownCurve_[b];
            const int want = spec ? wantSpec_[b] : wantCurve_[b];
            if (shown == want) continue;
            shown = want; --left;
            const int id = (spec ? kSpec0 : kCurve0) + b;
            set(id, (float)want / (float)(spec ? kSpecSteps : kCurveSteps));
            notifyHostParameterChanged(id);
        }
    }

    static constexpr float kMatchQ = 2.0f;

    double sr_ = 44100.0;
    Analyser analyser_;
    Tame tame_;
    Band match_[kHeard], cut_[2], low_, mid_[3], high_, air_, top_[2], mono_, ess_;
    Section solo_;
    Det det_[3];
    float dyn_[3] = {0, 0, 0};
    double m_[kChunk], s_[kChunk];
    float l_[kChunk], r_[kChunk], hearL_[kChunk] = {}, hearR_[kChunk] = {};
    float glide_ = 0, width_ = 1, tameAmt_ = 0, listenMix_ = 0, beforeMix_ = 0, autoDb_ = 0, autoT_ = 0, gain_ = -1, out_ = 1;
    bool snap_ = true;

    float inv_[kHeard][kHeard], heard_[kHeard] = {}, matchDb_[kHeard] = {};
    int target_ = 0;
    bool heardDirty_ = true, learning_ = false;
    float learnSum_[kBands] = {}, learnt_ = 0, learnFor_ = 8;

    double sin2_[kBands];
    bool usable_[kBands];
    float weight_[kBands], usual_[kBands] = {}, fast_[kBands] = {};
    int taken_ = 0;

    float drawIn_ = 0;
    int next_ = 0, shownSpec_[kBands], shownCurve_[kBands], wantSpec_[kBands] = {}, wantCurve_[kBands] = {};
};

MPC_PLUGIN_ENTRY(Soundings)
