// A dumb offline renderer for Manta, so manta.test.mjs can MEASURE.
//
// It is deliberately stupid: it sets parameters, plays notes, and writes
// interleaved stereo float32 to a file. Every judgement — spectra, centroids,
// whether a release reached zero — lives in the test, where it is readable and
// where a mutation check can break it. A renderer that also decided what was
// correct would be a second place for the rules to live.
//
// Build (the test does this for you):
//   mkdir -p plugins/Manta/tests/build
//   c++ -std=c++17 -O2 -I framework \
//       -o plugins/Manta/tests/build/render plugins/Manta/tests/render.cpp
//
// -I framework ONLY. Adding -I framework/dsp makes libc++'s own
// `#include <math.h>` resolve to the SDK's dsp/math.h, and the build dies
// inside <cmath> complaining that std::floor does not exist.
//
// Usage:
//   render --out FILE [--sr 48000] [--block 128] [--frames 48000]
//          [--set INDEX=PLAIN ...] [--ev NOTE,VEL,ONFRAME,OFFFRAME ...]
//          [--prog N]
// --ev may repeat; OFFFRAME < 0 means "never release".

#include "../src/Manta.cpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Ev { int note, vel, on, off; };

bool parseSet(const char* s, int& idx, float& val)
{
    const char* eq = std::strchr(s, '=');
    if (eq == nullptr) return false;
    idx = std::atoi(std::string(s, eq - s).c_str());
    val = (float)std::atof(eq + 1);
    return true;
}

bool parseEv(const char* s, Ev& e)
{
    return std::sscanf(s, "%d,%d,%d,%d", &e.note, &e.vel, &e.on, &e.off) == 4;
}

} // namespace

int main(int argc, char** argv)
{
    const char* out = nullptr;
    double sr = 48000.0;
    int block = 128, frames = 48000, prog = -1;
    std::vector<std::pair<int, float>> sets;
    std::vector<Ev> evs;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&]() -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "render: %s needs a value\n", a.c_str()); std::exit(2); }
            return argv[++i];
        };
        if (a == "--out") out = next();
        else if (a == "--sr") sr = std::atof(next());
        else if (a == "--block") block = std::atoi(next());
        else if (a == "--frames") frames = std::atoi(next());
        else if (a == "--prog") prog = std::atoi(next());
        else if (a == "--set")
        {
            int idx; float val;
            if (!parseSet(next(), idx, val)) { std::fprintf(stderr, "render: bad --set\n"); return 2; }
            sets.push_back({idx, val});
        }
        else if (a == "--ev")
        {
            Ev e;
            if (!parseEv(next(), e)) { std::fprintf(stderr, "render: bad --ev\n"); return 2; }
            evs.push_back(e);
        }
        else { std::fprintf(stderr, "render: unknown argument %s\n", a.c_str()); return 2; }
    }
    if (out == nullptr) { std::fprintf(stderr, "render: --out is required\n"); return 2; }
    if (block < 1 || frames < 1) { std::fprintf(stderr, "render: bad sizes\n"); return 2; }

    Manta m;
    // A program first, then explicit --set, so a test can start from a factory
    // sound and override one knob.
    if (prog >= 0) m.setProgram(prog);
    m.prepare(sr, block);
    for (const auto& s : sets)
    {
        if (s.first < 0 || s.first >= m.numParams())
        { std::fprintf(stderr, "render: parameter %d is out of range\n", s.first); return 2; }
        m.set(s.first, s.second);
    }
    m.reset();

    std::vector<float> l((size_t)block, 0.0f), r((size_t)block, 0.0f);
    std::vector<float> interleaved((size_t)frames * 2, 0.0f);

    for (int pos = 0; pos < frames; pos += block)
    {
        const int n = (frames - pos) < block ? (frames - pos) : block;
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);

        mpc::MidiEvent midi[64];
        int numMidi = 0;
        for (const Ev& e : evs)
        {
            if (e.on >= pos && e.on < pos + n && numMidi < 64)
                midi[numMidi++] = mpc::MidiEvent::noteOn(0, e.note, e.vel, e.on - pos);
            if (e.off >= 0 && e.off >= pos && e.off < pos + n && numMidi < 64)
                midi[numMidi++] = mpc::MidiEvent::noteOff(0, e.note, e.off - pos);
        }

        float* outs[2] = { l.data(), r.data() };
        mpc::ProcessContext ctx;
        ctx.outputs = outs;
        ctx.numOutputs = 2;
        ctx.numFrames = n;
        ctx.midi = midi;
        ctx.numMidiEvents = numMidi;
        m.process(ctx);

        for (int i = 0; i < n; ++i)
        {
            interleaved[(size_t)(pos + i) * 2] = l[(size_t)i];
            interleaved[(size_t)(pos + i) * 2 + 1] = r[(size_t)i];
        }
    }

    FILE* f = std::fopen(out, "wb");
    if (f == nullptr) { std::fprintf(stderr, "render: cannot write %s\n", out); return 2; }
    std::fwrite(interleaved.data(), sizeof(float), interleaved.size(), f);
    std::fclose(f);
    return 0;
}
