// render - demo WAVs of Bearings on synthesised hats, percussion and a pad, at 120 BPM with the transport running.
// A probe, not a test: it prints how far left/right the output leans over time, and where the sound is (front,
// side or behind), so you can see the motion too. Listen on headphones.
//
//   clang++ -std=c++17 -O2 -I../../../framework -o build/render tools/render.cpp && build/render ../build

#define private public
#include "../../src/Bearings.cpp"
#undef private

#include "dsp/noise.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

constexpr double kSr = 44100.0, kBpm = 120.0;
constexpr double kBeat = 60.0 / kBpm;

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::printf("cannot write %s\n", path.c_str()); return; }
    const uint32_t n = (uint32_t)L.size(), data = n * 4, sr = (uint32_t)kSr, br = sr * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + data); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(sr); u32(br); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(data);
    for (uint32_t i = 0; i < n; ++i)
    {
        const int16_t l = (int16_t)std::lround(clamp(L[i], -1.0f, 1.0f) * 32767.0f);
        const int16_t r = (int16_t)std::lround(clamp(R[i], -1.0f, 1.0f) * 32767.0f);
        std::fwrite(&l, 2, 1, f); std::fwrite(&r, 2, 1, f);
    }
    std::fclose(f);
}

static std::vector<float> hats(double secs)
{
    std::vector<float> v((size_t)(secs * kSr), 0.0f);
    Xorshift32 rng(99);
    OnePoleHP hp; hp.setCutoff(7000.0f, kSr);
    const double step = kBeat / 4.0;
    for (int k = 0; k * step < secs; ++k)
    {
        const size_t at = (size_t)(k * step * kSr);
        const float acc = (k % 4 == 2) ? 0.6f : 0.3f;
        for (size_t i = 0; i < 3000 && at + i < v.size(); ++i)
            v[at + i] += acc * rng.nextBipolar() * (float)std::exp(-(double)i / 500.0);
    }
    for (float& x : v) x = hp.process(x) * 1.6f;
    return v;
}
static std::vector<float> percs(double secs)
{
    std::vector<float> v((size_t)(secs * kSr), 0.0f);
    const double pattern[] = { 0.5, 1.25, 1.75, 2.5, 3.0, 3.5 };   // beats within each bar
    const double freqs[] = { 220.0, 330.0, 260.0, 220.0, 390.0, 290.0 };
    for (int bar = 0; bar * 4 * kBeat < secs; ++bar)
        for (int j = 0; j < 6; ++j)
        {
            const size_t at = (size_t)((bar * 4 + pattern[j]) * kBeat * kSr);
            double ph = 0.0;
            for (size_t i = 0; i < 9000 && at + i < v.size(); ++i)
            {
                const double t = (double)i / kSr;
                ph += 2.0 * M_PI * freqs[j] * (1.0 + 0.6 * std::exp(-t * 40.0)) / kSr;
                v[at + i] += 0.5f * (float)(std::sin(ph) * std::exp(-t * 14.0));
            }
        }
    return v;
}
// A stereo pad: the detuned pairs split left and right, so Width has something to keep.
static std::vector<float> pad(double secs, int side = -1)
{
    std::vector<float> v((size_t)(secs * kSr), 0.0f);
    const double notes[] = { 130.81, 155.56, 196.0, 261.63, 311.13 };   // C minor
    double ph[10] = {};
    OnePoleLP lp; lp.setCutoff(2500.0f, kSr);
    for (size_t i = 0; i < v.size(); ++i)
    {
        float s = 0.0f;
        for (int k = 0; k < 10; ++k)
        {
            ph[k] += notes[k / 2] * (k & 1 ? 1.004 : 0.996) / kSr;
            ph[k] -= std::floor(ph[k]);
            if (side < 0 || (k & 1) == side) s += (float)(2.0 * ph[k] - 1.0) * (side < 0 ? 1.0f : 2.0f);
        }
        const double t = (double)i / kSr;
        const float env = (float)std::fmin(1.0, t / 0.8) * (float)std::fmin(1.0, (secs - t) / 0.8);
        v[i] = lp.process(s) * 0.07f * env;
    }
    return v;
}

static void render(const std::string& dir, const char* file, const char* program, const std::vector<float>& in,
                   const std::vector<float>* inR = nullptr)
{
    Bearings p;
    p.prepare(kSr, 512);
    int prog = -1;
    for (int i = 0; i < p.numPrograms(); ++i) if (std::string(p.programName(i)) == program) prog = i;
    if (prog < 0) { std::printf("no program %s\n", program); return; }
    p.setProgram(prog);
    p.reset();

    const size_t n = in.size();
    std::vector<float> L(n), R(n), a(128), b(128);
    double ppq = 0.0;
    std::string where;
    for (size_t pos = 0; pos < n; pos += 128)
    {
        const int frames = (int)std::min((size_t)128, n - pos);
        for (int i = 0; i < frames; ++i)
        {
            a[(size_t)i] = in[pos + (size_t)i];
            b[(size_t)i] = inR != nullptr ? (*inR)[pos + (size_t)i] : in[pos + (size_t)i];
        }
        const float* ins[2] = { a.data(), b.data() };
        float* outs[2] = { a.data(), b.data() };
        mpc::ProcessContext ctx;
        ctx.inputs = ins; ctx.outputs = outs; ctx.numInputs = 2; ctx.numOutputs = 2; ctx.numFrames = frames;
        ctx.sampleRate = kSr;
        ctx.transport.valid = ctx.transport.tempoValid = ctx.transport.playing = ctx.transport.ppqValid = true;
        ctx.transport.bpm = kBpm; ctx.transport.ppqPos = ppq;
        p.process(ctx);
        for (int i = 0; i < frames; ++i) { L[pos + (size_t)i] = a[(size_t)i]; R[pos + (size_t)i] = b[(size_t)i]; }
        ppq += frames / kSr * kBpm / 60.0;
        if ((pos / 128) % (size_t)(kBeat * 0.5 * kSr / 128) == 0 && where.size() < 16)
        {
            const float az = std::atan2(p.em_[0].dir.x, p.em_[0].dir.f) * 180.0f / (float)M_PI;
            where += std::fabs(az) > 112.5f ? 'B' : std::fabs(az) < 67.5f ? 'F' : 'S';
        }
    }
    writeWav(dir + "/" + file, L, R);

    // Lean per half beat: L-R balance in dB, drawn as a bar.
    std::printf("%-22s %-14s  ", file, program);
    const size_t hop = (size_t)(kBeat * 0.5 * kSr);
    for (size_t at = 0; at + hop <= n && at < 16 * hop; at += hop)
    {
        double l = 1e-12, r = 1e-12;
        for (size_t i = at; i < at + hop; ++i) { l += (double)L[i] * L[i]; r += (double)R[i] * R[i]; }
        const double db = 10.0 * std::log10(r / l);
        std::printf("%c", db < -6 ? 'L' : db < -2 ? 'l' : db > 6 ? 'R' : db > 2 ? 'r' : '|');
    }
    std::printf("   %s\n", where.c_str());
}

int main(int argc, char** argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    const double secs = 16.0 * kBeat;   // four bars
    const auto h = hats(secs), pc = percs(secs), pd = pad(secs);
    std::vector<float> kit(h.size());
    for (size_t i = 0; i < kit.size(); ++i) kit[i] = h[i] + pc[i];

    const auto padL = pad(secs, 0), padR = pad(secs, 1);
    std::printf("per 1/8 note over 2 bars - lean: L/l = left, | = centre, r/R = right;  where: F front, S side, B behind\n");
    render(dir, "demo-dry-hats.wav",      "Front & Centre", h);
    render(dir, "demo-hat-orbit.wav",     "Hat Orbit",      h);
    render(dir, "demo-pingpong.wav",      "Ping-Pong",      h);
    render(dir, "demo-step-percs.wav",    "Step Around",    pc);
    render(dir, "demo-scatter-percs.wav", "Scatter Percs",  pc);
    render(dir, "demo-formation-a.wav",   "Formation A",    pc);
    render(dir, "demo-comet-trail.wav",   "Comet Trail",    pc);
    render(dir, "demo-echo-circle.wav",   "Echo Circle",    pc);
    render(dir, "demo-dry-pad.wav",       "Front & Centre", padL, &padR);
    render(dir, "demo-orbit-pad.wav",     "Slow Orbit",     padL, &padR);
    render(dir, "demo-prism-pad.wav",     "Prism Pad",      padL, &padR);
    render(dir, "demo-halo-pad.wav",      "Halo",           padL, &padR);
    render(dir, "demo-tide-pad.wav",      "Tide",           padL, &padR);
    render(dir, "demo-behind-pad.wav",    "Behind You",     padL, &padR);
    render(dir, "demo-flyby-pad.wav",     "Fly-by",         pd);
    render(dir, "demo-far-away.wav",      "Far Away",       kit);
    render(dir, "demo-kick-push.wav",     "Kick Push",      kit);
    return 0;
}
