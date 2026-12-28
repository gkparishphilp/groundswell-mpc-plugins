// Sample Drums - a sample player for the MPC, by Groundswell.
//
// SPDX-License-Identifier: MIT
//
// Sixteen pads that play WAV files from kit folders inside the plugin's own Content folder:
//
//   Groundswell - VST - Sample Drums/Content/Kits/
//     01 Analog 808/   01 Kick.wav, 02 Snare.wav, ...   up to 16 WAVs: pad 1 plays the first by name
//     05 Break/        loop.wav                          ONE WAV in a folder: it is cut into Slices
//
// The Kit knob picks the folder whose name starts with that number (1-16). Copy your own WAVs into a
// numbered folder to make a kit; any sample rate, mono or stereo, 16/24/32-bit.
//
// SIGNAL FLOW (one pad)
//   sample (or slice) -> pitch (Tune + Kit Tune, linear interpolation) -> Length (plays that much of
//   the sound, fading out over its last quarter) -> Level x velocity (Accent) -> Pan -> kit Drive -> Master
//   Reverse plays every sound backwards. Pads in the same Choke group cut each other off.
//
// PADS: MIDI notes 36-51 are pads 1-16 (the map repeats every 16). They are the 16 standard drum pads (mpc_drums.h), and
// the starter kits put each sound on its own pad; your own kits should too. A sliced loop has no roles. A kit with fewer than 16 sounds
// repeats them across the pads; a sliced loop repeats its slices.
//
// TWO KIT SOURCES
//   Folders (the MPC, the desktop software): the Kit knob picks a Content/Kits folder, as above.
//   The host (grovr): the host hands each pad its audio through loadSample(pad 0-15, ...), the SDK's
//   host-samples call. Once a host has handed over any audio the plugin plays the host's pads only:
//   pad N plays slot N (an empty slot is silent; nothing repeats or slices), and Kit and Slices do
//   nothing. Importing, recording, chopping and trimming are the host's; it re-sends a pad it edits.
//   The plugin does not save host audio in its state: the host owns it and hands it over again.
//
// LOADING: files are read by a background thread, never on the audio thread. Turning Kit loads the new
// folder there and swaps it in when ready; sounding pads stop. The first kit is loaded in the constructor.

#include "mpc_plugin.h"
#include "mpc_drums.h"
#include "dsp/math.h"
#include "dsp/smoother.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(__EMSCRIPTEN__)
  #define SD_NO_FILES 1          // the web build has no Content folder and no threads
#else
  #include "dsp/wav.h"    // folder kits only: a web host has no files (and its global dsp:: would clash there)
  #include <chrono>
  #include <thread>
  #if defined(_WIN32)
    #include <windows.h>
  #else
    #include <dirent.h>
    #include <sys/stat.h>
  #endif
#endif

using namespace mpc::dsp;

namespace {

constexpr int kNumPads = 16;
constexpr int kMaxSeconds = 20;   // longer files are cut here

// Parameters. ORDER AND IDS ARE PERMANENT once anyone has a project: append, never insert.
enum Global
{
    kMaster = 0,     // dB; parameter 0, nudged by the MPC on load: harmless
    kKit,            // 1-16: the Content/Kits folder whose name starts with this number
    kSlices,         // 4 / 8 / 16: how a single-file kit is cut
    kAccent,         // % velocity -> level
    kKitTune,        // st
    kDrive,          // % kit saturation
    kReverse,        // Off / On
    kPad0,           // 16 pads x 5
};
constexpr int kPerPad = 5;
enum PadSlot { pTune, pLength, pLevel, pPan, pChoke };
constexpr int kNumParams = kPad0 + kNumPads * kPerPad;
inline int pp(int pad, int slot) { return kPad0 + pad * kPerPad + slot; }

// The pads are whatever is loaded; these are the drums a kit is expected to put there.
const mpc::DrumPad kPadNames[kNumPads] = {
    {"Kick", "P1", true}, {"Snare", "P2", true}, {"Clap", "P3", true}, {"Rim", "P4", true},
    {"Closed Hat", "P5", true}, {"Open Hat", "P6", true}, {"Crash", "P7", true}, {"Bell", "P8", true},
    {"Low Tom", "P9", true}, {"Mid Tom", "P10", true}, {"High Tom", "P11", true}, {"Perc 1", "P12", true},
    {"Perc 2", "P13", true}, {"Perc 3", "P14", true}, {"Shaker", "P15", true}, {"Kick 2", "P16", true},
};
static_assert(kNumPads == (int)mpc::drums::kNumPads, "the pads are the standard pads");

struct Sample
{
    std::vector<float> L, R;     // R empty for mono
    float rate = 44100.0f;
    size_t frames() const { return L.size(); }
};

using SamplePtr = std::shared_ptr<const Sample>;

constexpr int kHostKit = 0;       // Kit::number of a kit the host handed over

struct Kit
{
    int number = 0;               // 1-16 a folder kit, kHostKit the host's pads
    bool sliced = false;          // folder kit of one file, cut into Slices
    std::vector<SamplePtr> samples;   // folder kit: in name order; host kit: exactly 16, pad by pad (may be null)
};

// ----- files ---------------------------------------------------------------------------------
#if !defined(SD_NO_FILES)
std::vector<std::string> listFolder(const std::string& dir, bool folders)
{
    std::vector<std::string> out;
#if defined(_WIN32)
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "/*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::string n = fd.cFileName;
        if (n == "." || n == ".." || n[0] == '.') continue;
        const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDir == folders) out.push_back(n);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d))
    {
        const std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;   // also skips macOS "._" files
        struct stat st;
        if (stat((dir + "/" + n).c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode) == folders) out.push_back(n);
    }
    closedir(d);
#endif
    std::sort(out.begin(), out.end());
    return out;
}

bool isWav(const std::string& n)
{
    if (n.size() < 4) return false;
    std::string e = n.substr(n.size() - 4);
    for (char& c : e) c = (char)std::tolower((unsigned char)c);
    return e == ".wav";
}

Kit* loadKit(int number)
{
    Kit* kit = new Kit();
    kit->number = number;
    const std::string root = mpc::contentPath("Kits");
    for (const std::string& f : listFolder(root, true))
    {
        if (!std::isdigit((unsigned char)f[0]) || std::atoi(f.c_str()) != number) continue;
        const std::string dir = root + "/" + f;
        for (const std::string& w : listFolder(dir, false))
        {
            if (!isWav(w) || (int)kit->samples.size() >= kNumPads) continue;
            ::dsp::WavData wav;
            if (!::dsp::loadWav(dir + "/" + w, wav) || wav.numFrames() == 0) continue;
            auto s = std::make_shared<Sample>();
            s->rate = (float)wav.sampleRate;
            const size_t n = std::min(wav.numFrames(), (size_t)(wav.sampleRate * kMaxSeconds));
            s->L.assign(wav.channels[0].begin(), wav.channels[0].begin() + (long)n);
            if (wav.numChannels() > 1) s->R.assign(wav.channels[1].begin(), wav.channels[1].begin() + (long)n);
            kit->samples.push_back(std::move(s));
        }
        break;
    }
    kit->sliced = kit->samples.size() == 1;
    return kit;
}
#else
Kit* loadKit(int number) { Kit* k = new Kit(); k->number = number; return k; }
#endif

// ----- one pad's voice -------------------------------------------------------------------------
struct Voice
{
    const Sample* s = nullptr;
    bool active = false, reverse = false;
    double pos = 0.0, inc = 1.0;
    double first = 0.0, last = 0.0;            // region in frames (first < last)
    double played = 0.0, length = 1.0;         // frames advanced, region length in source frames
    double fadeIn = 0.0, fadeOut = 1.0;        // in source frames
    float gl = 0.0f, gr = 0.0f;
    float chokeGain = 1.0f, chokeK = 1.0f;
    float declickL = 0.0f, declickR = 0.0f, declickK = 0.0f, lastL = 0.0f, lastR = 0.0f;

    void stop() { declickL = lastL; declickR = lastR; active = false; s = nullptr; }
    void choke(float k) { if (active) chokeK = k; }

    void start(const Sample* smp, double a, double b, double rateRatio, bool rev, double lengthFrac,
               bool sliceStart, float gainL, float gainR, float sr)
    {
        declickL = active ? lastL : 0.0f; declickR = active ? lastR : 0.0f;
        s = smp; reverse = rev;
        first = a; last = a + (b - a) * lengthFrac;
        if (last - first < 8.0) last = first + 8.0;
        last = std::min(last, (double)smp->frames() - 1.0);
        if (last <= first) { active = false; return; }   // a file too short to play
        length = last - first;
        inc = rateRatio;
        pos = rev ? last - 1.0 : first;
        played = 0.0;
        fadeIn = (sliceStart || rev) ? smp->rate * 0.0015 : 0.0;
        fadeOut = lengthFrac < 0.999 ? length * 0.25 : std::min(length, (double)smp->rate * 0.004);
        gl = gainL; gr = gainR;
        chokeGain = 1.0f; chokeK = 1.0f;
        declickK = std::exp(-6.9078f / (0.003f * sr));
        active = true;
    }

    // Adds into L/R; returns false when finished.
    void render(float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            float l = 0.0f, r = 0.0f;
            if (active)
            {
                const size_t i0 = (size_t)pos;
                const float f = (float)(pos - (double)i0);
                const size_t i1 = std::min(i0 + 1, s->frames() - 1);
                l = s->L[i0] + f * (s->L[i1] - s->L[i0]);
                r = s->R.empty() ? l : s->R[i0] + f * (s->R[i1] - s->R[i0]);

                float env = 1.0f;
                if (played < fadeIn) env = (float)(played / fadeIn);
                const double left = length - played;
                if (left < fadeOut) env *= (float)std::max(0.0, left / fadeOut);
                env *= chokeGain;
                chokeGain *= chokeK;
                l *= env * gl; r *= env * gr;

                played += inc;
                pos += reverse ? -inc : inc;
                if (played >= length || pos < first || pos >= last || chokeGain < 1e-4f) { lastL = l; lastR = r; stop(); declickL = declickR = 0.0f; }
                else { lastL = l; lastR = r; }
            }
            if (declickL != 0.0f || declickR != 0.0f)
            {
                l += declickL; r += declickR;
                declickL *= declickK; declickR *= declickK;
                if (std::fabs(declickL) + std::fabs(declickR) < 1e-5f) declickL = declickR = 0.0f;
            }
            L[i] += l;
            if (R) R[i] += r;
        }
    }
    bool busy() const { return active || declickL != 0.0f || declickR != 0.0f; }
};

} // namespace

// -----------------------------------------------------------------------------------------------
class SampleDrums : public mpc::Plugin
{
public:
    SampleDrums() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam("master", "Master", -40.0f, 6.0f, -6.0f, "dB", 1));
        addParam(intParam("kit", "Kit", 1, 16, 1));
        addParam(choiceParam("slices", "Slices", {"4", "8", "16"}, 2));
        addParam(floatParam("accent", "Accent", 0.0f, 100.0f, 60.0f, "%", 0));
        addParam(floatParam("kit_tune", "Kit Tune", -24.0f, 24.0f, 0.0f, "st", 1));
        addParam(floatParam("drive", "Drive", 0.0f, 100.0f, 0.0f, "%", 0));
        addParam(choiceParam("reverse", "Reverse", {"Off", "On"}, 0));
        for (int p = 0; p < kNumPads; ++p)
        {
            const std::string i = "p" + std::to_string(p + 1) + "_", n = "P" + std::to_string(p + 1) + " ";
            addParam(floatParam((i + "tune").c_str(),   (n + "Tune").c_str(), -24.0f, 24.0f, 0.0f, "st", 1));
            addParam(floatParam((i + "length").c_str(), (n + "Length").c_str(), 1.0f, 100.0f, 100.0f, "%", 0));
            addParam(floatParam((i + "level").c_str(),  (n + "Level").c_str(), 0.0f, 100.0f, 80.0f, "%", 0));
            addParam(floatParam((i + "pan").c_str(),    (n + "Pan").c_str(), -100.0f, 100.0f, 0.0f, "%", 0));
            addParam(choiceParam((i + "choke").c_str(), (n + "Choke").c_str(), {"Off", "1", "2", "3"}, 0));
        }
        if (numParams() != kNumParams) mpc::log("Sample Drums: parameter count mismatch");
        addPrograms();

        current_ = loadKit(1);
        workerKit_.store(1);
#if !defined(SD_NO_FILES)
        // The Kit knob shows the folder's name. Read once here; folders added later show as numbers.
        for (const std::string& f : listFolder(mpc::contentPath("Kits"), true))
        {
            const int n = std::atoi(f.c_str());
            if (std::isdigit((unsigned char)f[0]) && n >= 1 && n <= 16 && kitNames_[n].empty())
            {
                size_t i = 0;
                while (i < f.size() && (std::isdigit((unsigned char)f[i]) || f[i] == ' ' || f[i] == '-' || f[i] == '_')) ++i;
                kitNames_[n] = std::to_string(n) + (i < f.size() ? " " + f.substr(i) : "");
            }
        }
#endif
#if !defined(SD_NO_FILES)
        worker_ = std::thread([this] { workerLoop(); });
#endif
    }

    ~SampleDrums() override
    {
#if !defined(SD_NO_FILES)
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
#endif
        delete pending_.exchange(nullptr);
        delete retired_.exchange(nullptr);
        delete current_;
    }

    // The host hands pad `slot` (0-15) its audio. Off the audio thread; copies, then publishes a new
    // host kit that process() swaps in. Pads the host did not touch keep their (shared) samples.
    bool loadSample(int slot, const float* const* ch, int numChannels, size_t numFrames, double sampleRate) override
    {
        if (slot < 0 || slot >= kNumPads || (numFrames > 0 && (!ch || numChannels < 1 || !ch[0]))) return false;
        std::lock_guard<std::mutex> lock(loaderMutex_);
        delete retired_.exchange(nullptr);           // process() is done with it
        SamplePtr smp;
        if (numFrames > 0)
        {
            auto s = std::make_shared<Sample>();
            s->rate = (float)clamp(sampleRate, 1000.0, 384000.0);
            const size_t n = std::min(numFrames, (size_t)(s->rate * kMaxSeconds));
            s->L.assign(ch[0], ch[0] + n);
            if (numChannels > 1 && ch[1]) s->R.assign(ch[1], ch[1] + n);
            smp = std::move(s);
        }
        hostPads_[slot] = std::move(smp);
        hostMode_.store(true);
        Kit* k = new Kit();
        k->number = kHostKit;
        k->samples.assign(hostPads_, hostPads_ + kNumPads);
        delete pending_.exchange(k);                 // an unswapped older host kit is superseded
        return true;
    }

    // Project and preset loads come through here on the UI thread (never the audio thread): load the
    // project's kit now, so it plays from the first note. The kit number is the whole extra state.
    void saveExtraState(std::vector<uint8_t>& out) override { out.push_back(1); out.push_back((uint8_t)clamp(getInt(kKit), 1, 16)); }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (size < 2 || data[0] != 1 || hostMode_.load()) return;
        const int want = clamp((int)data[1], 1, 16);
        std::lock_guard<std::mutex> lock(loaderMutex_);
        Kit* k = loadKit(want);
        workerKit_.store(want);
        delete pending_.exchange(k);   // whatever was waiting is ours to free once swapped out
    }

    bool formatValue(int index, float plainValue, std::string& out) override
    {
        if (index != kKit) return false;
        if (hostMode_.load()) { out = "Host"; return true; }
        const int n = clamp((int)std::lround(plainValue), 1, 16);
        out = kitNames_[n].empty() ? std::to_string(n) + " (empty)" : kitNames_[n];
        return true;
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate;
        // Not the audio thread: load the selected kit now, so a project opens with its own kit.
        const int want = clamp(getInt(kKit), 1, 16);
        if (!hostMode_.load() && (!current_ || current_->number != want)) { Kit* k = loadKit(want); delete current_; current_ = k; }
        workerKit_.store(want);
        for (auto& v : voices_) { v.active = false; v.declickL = v.declickR = 0.0f; }
        master_.setTime(15.0f, sampleRate); master_.snap(dbToGain(get(kMaster)));
        drive_.setTime(30.0f, sampleRate);  drive_.snap(get(kDrive) * 0.01f);
    }

    const mpc::DrumPad* drumPads() const override { return kPadNames; }

    void reset() override
    {
        for (auto& v : voices_) { v.active = false; v.declickL = v.declickR = 0.0f; }
        master_.snap(dbToGain(get(kMaster)));
        drive_.snap(get(kDrive) * 0.01f);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        swapInNewKit();
        master_.setTarget(dbToGain(get(kMaster)));
        drive_.setTarget(get(kDrive) * 0.01f);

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
            const float g = master_.process(), dr = drive_.process();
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
        info.name         = "Sample Drums";
        info.vendor       = "Groundswell";   // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);   // must match plugin.json "uid"
        info.version      = 1200;
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        info.tailSamples  = 0;
        return info;
    }
    static constexpr char kUid[5] = "GRDk";

    // ----- kit loading: the worker loads, the audio thread swaps, the worker frees -------------
#if !defined(SD_NO_FILES)
    void workerLoop()
    {
        while (!quit_.load())
        {
            std::unique_lock<std::mutex> lock(loaderMutex_);
            delete retired_.exchange(nullptr);
            const int want = clamp(getInt(kKit), 1, 16);
            if (!hostMode_.load() && want != workerKit_.load() && pending_.load() == nullptr)
            {
                Kit* k = loadKit(want);
                workerKit_.store(want);
                Kit* none = nullptr;
                if (!pending_.compare_exchange_strong(none, k)) delete k;   // a state load got there first
            }
            lock.unlock();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
#endif

    void swapInNewKit()
    {
        if (retired_.load() != nullptr) return;           // the worker has not freed the last one yet
        Kit* k = pending_.exchange(nullptr);
        if (!k) return;
        if (k->number != kHostKit && k->number != clamp(getInt(kKit), 1, 16)) { retired_.store(k); return; }   // Kit moved on: stale
        // A sounding pad keeps playing if its sample is in the new kit too (the host re-sent another
        // pad); otherwise it points into the old kit, which is about to be freed, so it stops.
        for (auto& v : voices_)
        {
            if (!v.active) continue;
            bool kept = false;
            for (const SamplePtr& sp : k->samples) if (sp.get() == v.s) { kept = true; break; }
            if (!kept) v.stop();
        }
        retired_.store(current_);
        current_ = k;
    }

    // ----- playing ---------------------------------------------------------------------------
    void handleMidi(const mpc::MidiEvent& ev)
    {
        if (ev.isNoteOn())
        {
            const int pad = mpc::drums::padOf(ev.note());
            const Kit* kit = current_;
            if (!kit || kit->samples.empty()) return;

            const int group = getInt(pp(pad, pChoke));
            if (group > 0)
            {
                const float k = std::exp(-6.9078f / (0.006f * sr_));
                for (int w = 0; w < kNumPads; ++w)
                    if (w != pad && getInt(pp(w, pChoke)) == group) voices_[w].choke(k);
            }

            const Sample* s;
            double a, b;
            if (kit->number == kHostKit)
            {
                s = kit->samples[(size_t)pad].get();
                if (!s || s->frames() < 2) return;   // an empty pad is silent
                a = 0.0; b = (double)s->frames();
            }
            else if (kit->sliced)
            {
                static const int counts[3] = {4, 8, 16};
                const int n = counts[clamp(getInt(kSlices), 0, 2)];
                s = kit->samples[0].get();
                const int slice = pad % n;
                a = (double)s->frames() * slice / n;
                b = (double)s->frames() * (slice + 1) / n;
            }
            else
            {
                s = kit->samples[(size_t)(pad % (int)kit->samples.size())].get();
                a = 0.0; b = (double)s->frames();
            }

            const float vel = (float)ev.velocity() / 127.0f, acc = get(kAccent) * 0.01f;
            const float gain = get(pp(pad, pLevel)) * 0.01f * ((1.0f - acc) + acc * vel);
            float pl, pr;
            equalPowerPan(get(pp(pad, pPan)) * 0.01f, pl, pr);
            const double ratio = (double)s->rate / sr_ * semitonesToRatio(get(pp(pad, pTune)) + get(kKitTune));
            voices_[pad].start(s, a, b, ratio, getInt(kReverse) == 1, get(pp(pad, pLength)) * 0.01,
                               kit->sliced && kit->number != kHostKit, gain * pl * 1.4142f, gain * pr * 1.4142f, sr_);
        }
        else if (ev.isController() && (ev.controller() == 120 || ev.controller() == 123))
        {
            for (auto& v : voices_) { v.active = false; v.declickL = v.declickR = 0.0f; }
        }
    }

    void render(mpc::ProcessContext& ctx, int from, int to)
    {
        if (to <= from) return;
        float* L = ctx.outputs[0] + from;
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] + from : nullptr;
        for (auto& v : voices_)
            if (v.busy()) v.render(L, R, to - from);
    }

    void addPrograms()
    {
        std::vector<float> base((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) base[(size_t)i] = param(i).def;
        // One program per starter kit; the closed and open hat choke each other on the four drum kits.
        struct P { const char* name; int kit; int closed, open; };
        const P progs[] = {{"Analog 808", 1, 4, 5}, {"Analog 909", 2, 4, 5}, {"Digital", 3, 4, 5},
                           {"FM", 4, 4, 5}, {"Break Slices", 5, -1, -1}};
        for (const P& p : progs)
        {
            std::vector<float> x = base;
            x[kKit] = (float)p.kit;
            if (p.closed >= 0) { x[(size_t)pp(p.closed, pChoke)] = 1; x[(size_t)pp(p.open, pChoke)] = 1; }
            addProgram(p.name, x);
        }
    }

    float sr_ = 44100.0f;
    Voice voices_[kNumPads];
    Kit* current_ = nullptr;                    // audio thread
    std::atomic<Kit*> pending_{nullptr};        // worker -> audio
    std::atomic<Kit*> retired_{nullptr};        // audio -> worker (to free)
    std::atomic<int> workerKit_{0};             // the kit the worker last loaded (or prepare())
    std::atomic<bool> quit_{false};
    std::atomic<bool> hostMode_{false};         // a host has handed over audio: play its pads only
    SamplePtr hostPads_[kNumPads];              // the host's pads (loader side; under loaderMutex_)
    std::mutex loaderMutex_;                    // worker vs loadSample vs state load; never process()
#if !defined(SD_NO_FILES)
    std::thread worker_;
#endif
    std::string kitNames_[17];                  // written in the constructor only
    Smoother master_, drive_;
};

MPC_PLUGIN_ENTRY(SampleDrums)
