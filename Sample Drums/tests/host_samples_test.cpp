// Does Sample Drums play audio a host hands it through loadSample()? The check for the host-samples
// call (docs/host-contract.md, "Samples from the host"), which host_sim cannot make.
//
//   mkdir -p tests/build
//   clang++ -std=c++17 -O1 -g -fsanitize=address,undefined -I../../framework tests/host_samples_test.cpp -o tests/build/hst && tests/build/hst
//   clang++ -std=c++17 -O1 -g -fsanitize=thread           -I../../framework tests/host_samples_test.cpp -o tests/build/hst-tsan && tests/build/hst-tsan
//
// Exits 0 when every check passes.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include "../src/SampleDrums.cpp"

static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

static const double kSR = 48000.0;
static const int kBlock = 128;

struct Rig
{
    SampleDrums p;
    std::vector<float> L, R;
    Rig() { p.prepare(kSR, kBlock); }
    // Renders `seconds`, playing `note` (or none) at the start. Returns the left channel.
    std::vector<float> play(int note, double seconds, std::vector<float>* right = nullptr)
    {
        const int n = (int)(seconds * kSR);
        std::vector<float> outL, outR;
        float bl[kBlock], br[kBlock];
        float* outs[2] = {bl, br};
        for (int pos = 0; pos < n; pos += kBlock)
        {
            std::memset(bl, 0, sizeof bl); std::memset(br, 0, sizeof br);
            mpc::MidiEvent ev; ev.size = 3; ev.data[0] = 0x90; ev.data[1] = (uint8_t)note; ev.data[2] = 120;
            mpc::ProcessContext ctx;
            ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = kBlock; ctx.sampleRate = kSR;
            if (pos == 0 && note >= 0) { ctx.midi = &ev; ctx.numMidiEvents = 1; }
            p.process(ctx);
            outL.insert(outL.end(), bl, bl + kBlock); outR.insert(outR.end(), br, br + kBlock);
        }
        if (right) *right = outR;
        return outL;
    }
};

static float peak(const std::vector<float>& x, size_t a = 0, size_t b = SIZE_MAX)
{
    float m = 0.0f;
    for (size_t i = a; i < std::min(b, x.size()); ++i) m = std::max(m, std::fabs(x[i]));
    return m;
}
static double hz(const std::vector<float>& x, size_t a, size_t b)
{
    int z = 0;
    for (size_t i = a + 1; i < b; ++i) if ((x[i - 1] < 0.0f) != (x[i] < 0.0f)) ++z;
    return z / 2.0 / ((b - a) / kSR);
}
static std::vector<float> sine(double f, double sr, double seconds, float amp = 0.5f)
{
    std::vector<float> v((size_t)(sr * seconds));
    for (size_t i = 0; i < v.size(); ++i) v[i] = amp * (float)std::sin(2.0 * M_PI * f * (double)i / sr);
    return v;
}

int main()
{
    {
        Rig r;
        const std::vector<float> folder = r.play(36, 0.3);
        check(peak(folder) > 0.01f, "before any host audio, the folder kit plays");

        // A 440 Hz sine recorded at 44.1 kHz, played at 48 kHz: still 440 Hz.
        std::vector<float> a = sine(440.0, 44100.0, 0.5);
        const float* ch[1] = {a.data()};
        check(r.p.loadSample(0, ch, 1, a.size(), 44100.0), "loadSample takes pad 1");
        std::string text;
        r.p.formatValue(1, 1.0f, text);
        check(text == "Host", "the Kit knob says Host once a host has handed over audio");
        r.play(-1, 0.01);   // one block to swap the kit in
        const std::vector<float> o = r.play(36, 0.4);
        const double f = hz(o, (size_t)(0.05 * kSR), (size_t)(0.35 * kSR));
        check(std::fabs(f - 440.0) < 3.0, "pad 1 plays the host's sine at 440 Hz (rate converted)");
        std::printf("      measured %.1f Hz, peak %.3f\n", f, peak(o));
        r.play(-1, 0.6);   // let pad 1 ring out
        check(peak(r.play(37, 0.3)) < 1e-6f, "an empty pad is silent in host mode (no repeat, no folder kit)");
        check(peak(r.play(52, 0.3)) > 0.01f, "note 52 wraps to pad 1");
        r.play(-1, 0.6);

        // Stereo: left only.
        std::vector<float> sl = sine(220.0, 48000.0, 0.3), sr(sl.size(), 0.0f);
        const float* st[2] = {sl.data(), sr.data()};
        r.p.loadSample(2, st, 2, sl.size(), 48000.0);
        r.play(-1, 0.01);
        std::vector<float> right;
        const std::vector<float> left = r.play(38, 0.2, &right);
        check(peak(left) > 0.1f && peak(right) < 1e-6f, "a stereo sample keeps its channels");

        // Clearing.
        r.play(-1, 0.3);   // let the stereo pad ring out
        r.p.loadSample(0, nullptr, 0, 0, 44100.0);
        r.play(-1, 0.01);
        check(peak(r.play(36, 0.2)) < 1e-6f, "loadSample with 0 frames clears the pad");

        // Rejects.
        check(!r.p.loadSample(16, ch, 1, a.size(), 44100.0) && !r.p.loadSample(-1, ch, 1, a.size(), 44100.0),
              "slots outside 0-15 are refused");
    }
    {
        // A pad keeps sounding while the host re-sends a different pad.
        Rig r;
        std::vector<float> longTone = sine(300.0, 48000.0, 2.0);
        const float* ch[1] = {longTone.data()};
        r.p.loadSample(0, ch, 1, longTone.size(), 48000.0);
        r.play(-1, 0.01);
        std::vector<float> first = r.play(36, 0.2);
        std::vector<float> other = sine(500.0, 48000.0, 0.1);
        const float* oc[1] = {other.data()};
        r.p.loadSample(5, oc, 1, other.size(), 48000.0);
        std::vector<float> after = r.play(-1, 0.3);
        check(peak(after, 0, (size_t)(0.2 * kSR)) > 0.8f * peak(first), "re-sending pad 6 does not cut pad 1 off");
    }
    {
        // Thread safety: a loader thread hammers loadSample while the audio thread plays.
        Rig r;
        std::atomic<bool> stop{false};
        std::vector<float> a = sine(330.0, 44100.0, 0.25), b = sine(660.0, 22050.0, 0.1);
        std::thread loader([&] {
            int i = 0;
            while (!stop.load())
            {
                const std::vector<float>& s = (i & 1) ? a : b;
                const float* c[1] = {s.data()};
                r.p.loadSample(i % 16, c, 1, (i % 7 == 0) ? 0 : s.size(), (i & 1) ? 44100.0 : 22050.0);
                ++i;
            }
        });
        float worst = 0.0f;
        bool finite = true;
        for (int k = 0; k < 400; ++k)
        {
            const std::vector<float> o = r.play(36 + (k % 16), 0.02);
            for (float v : o) if (!std::isfinite(v)) finite = false;
            worst = std::max(worst, peak(o));
        }
        stop.store(true);
        loader.join();
        check(finite && worst < 2.0f, "400 blocks of notes while another thread reloads pads: no crash, no NaN");
    }
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
