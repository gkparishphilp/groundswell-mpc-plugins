// A dumb offline renderer for Analog Synth, so analog-synth.test.mjs can MEASURE.
//
// It is deliberately stupid: it sets parameters, plays notes, and writes
// interleaved stereo float32 to a file. Every judgement — spectra, centroids,
// whether a release reached zero — lives in the test, where it is readable and
// where a mutation check can break it. A renderer that also decided what was
// correct would be a second place for the rules to live.
//
// Build (the test does this for you):
//   mkdir -p plugins/Analog Synth/tests/build
//   c++ -std=c++17 -O2 -I framework \
//       -o plugins/Analog Synth/tests/build/render plugins/Analog Synth/tests/render.cpp
//
// -I framework ONLY. Adding -I framework/dsp makes libc++'s own
// `#include <math.h>` resolve to the SDK's dsp/math.h, and the build dies
// inside <cmath> complaining that std::floor does not exist.
//
// Usage:
//   render --out FILE [--sr 48000] [--block 128] [--frames 48000]
//          [--set INDEX=PLAIN ...] [--ev NOTE,VEL,ONFRAME,OFFFRAME ...]
//          [--cc CONTROLLER,VALUE,FRAME ...] [--at VALUE,FRAME ...]
//          [--bend RAW,FRAME ...]     (pitch bend, -8192..8191)
//          [--prog N ...] [--bpm 120] [--playing] [--dump]
// --ev, --cc and --at may repeat; OFFFRAME < 0 means "never release".
//
// --bpm and --playing drive the TRANSPORT, which is the only way to reach the
// two synced LFO modes: ppqPos advances from zero at the given tempo, so
// `--playing` means a song running from the top and its absence means a host
// that is stopped. A renderer that always claimed to be playing could not test
// the difference, and the difference is a whole mode.

#include "../src/AnalogSynth.cpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Ev { int note, vel, on, off; };
struct Cc { int num, val, at; };
struct At { int val, at; };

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

bool parseCc(const char* s, Cc& c)
{
    return std::sscanf(s, "%d,%d,%d", &c.num, &c.val, &c.at) == 3;
}

bool parseAt(const char* s, At& a)
{
    return std::sscanf(s, "%d,%d", &a.val, &a.at) == 2;
}

} // namespace

int main(int argc, char** argv)
{
    const char* out = nullptr;
    double sr = 48000.0;
    int block = 128, frames = 48000;
    double bpm = 120.0;
    bool playing = false, dump = false;
    std::vector<std::pair<int, float>> sets;
    std::vector<int> progs;
    std::vector<Ev> evs;
    std::vector<Cc> ccs;
    std::vector<At> ats, bends;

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
        else if (a == "--prog") progs.push_back(std::atoi(next()));
        else if (a == "--set")
        {
            int idx; float val;
            if (!parseSet(next(), idx, val)) { std::fprintf(stderr, "render: bad --set\n"); return 2; }
            sets.push_back({idx, val});
        }
        else if (a == "--dump") dump = true;
        else if (a == "--bpm") bpm = std::atof(next());
        else if (a == "--playing") playing = true;
        else if (a == "--ev")
        {
            Ev e;
            if (!parseEv(next(), e)) { std::fprintf(stderr, "render: bad --ev\n"); return 2; }
            evs.push_back(e);
        }
        else if (a == "--cc")
        {
            Cc c;
            if (!parseCc(next(), c)) { std::fprintf(stderr, "render: bad --cc\n"); return 2; }
            ccs.push_back(c);
        }
        else if (a == "--bend")
        {
            At t;
            if (!parseAt(next(), t)) { std::fprintf(stderr, "render: bad --bend\n"); return 2; }
            bends.push_back(t);
        }
        else if (a == "--at")
        {
            At t;
            if (!parseAt(next(), t)) { std::fprintf(stderr, "render: bad --at\n"); return 2; }
            ats.push_back(t);
        }
        else { std::fprintf(stderr, "render: unknown argument %s\n", a.c_str()); return 2; }
    }
    if (out == nullptr && !dump) { std::fprintf(stderr, "render: --out is required\n"); return 2; }
    if (block < 1 || frames < 1) { std::fprintf(stderr, "render: bad sizes\n"); return 2; }

    AnalogSynth m;
    // A program first, then explicit --set, so a test can start from a factory
    // sound and override one knob.
    //
    // --prog MAY REPEAT, and each is applied in order. That is the only way to
    // test for a SHORT program vector: setProgram writes plainValues[k] while
    // k < size(), so a program missing its tail silently keeps whatever the
    // previous program left there — a patch that sounds different depending on
    // what you played before it. One --prog can never show that, because a
    // fresh plugin's tail holds the declared defaults and looks correct.
    for (int p : progs) m.setProgram(p);
    m.prepare(sr, block);
    for (const auto& s : sets)
    {
        if (s.first < 0 || s.first >= m.numParams())
        { std::fprintf(stderr, "render: parameter %d is out of range\n", s.first); return 2; }
        m.set(s.first, s.second);
    }
    m.reset();

    // --dump prints the 54 plain values and stops. It is how a test asks what
    // a FACTORY PROGRAM actually contains without a second copy of the bank
    // living in the test file — a copy that would go stale the first time
    // somebody voices a patch by ear, and would then be asserting against
    // itself rather than against the plugin.
    if (dump)
    {
        std::printf("[");
        for (int i = 0; i < m.numParams(); ++i)
            std::printf("%s%.6g", i ? "," : "", (double)m.get(i));
        std::printf("]\n");
        return 0;
    }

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
        for (const Cc& c : ccs)
            if (c.at >= pos && c.at < pos + n && numMidi < 64)
                midi[numMidi++] = mpc::MidiEvent::cc(0, c.num, c.val, c.at - pos);
        for (const At& t : ats)
            if (t.at >= pos && t.at < pos + n && numMidi < 64)
            {
                // Channel pressure by hand: the framework has a `cc` factory
                // and no pressure one, and the VALUE GOES IN data[1] — which
                // is the whole reason this is worth a test.
                mpc::MidiEvent e;
                e.sampleOffset = t.at - pos;
                e.size = 2;
                e.data[0] = 0xD0;
                e.data[1] = (uint8_t)(t.val & 0x7F);
                midi[numMidi++] = e;
            }
        for (const At& t : bends)
            if (t.at >= pos && t.at < pos + n && numMidi < 64)
            {
                mpc::MidiEvent e;
                e.sampleOffset = t.at - pos;
                e.size = 3;
                e.data[0] = 0xE0;
                e.data[1] = (uint8_t)((t.val + 8192) & 0x7F);
                e.data[2] = (uint8_t)(((t.val + 8192) >> 7) & 0x7F);
                midi[numMidi++] = e;
            }
        // MIDI must arrive sorted by offset — the plugin walks the block in
        // segments and never looks backwards.
        std::sort(midi, midi + numMidi, [](const mpc::MidiEvent& a, const mpc::MidiEvent& b) {
            return a.sampleOffset < b.sampleOffset; });

        float* outs[2] = { l.data(), r.data() };
        mpc::ProcessContext ctx;
        ctx.outputs = outs;
        ctx.numOutputs = 2;
        ctx.numFrames = n;
        ctx.midi = midi;
        ctx.numMidiEvents = numMidi;
        ctx.transport.valid = true;
        ctx.transport.playing = playing;
        ctx.transport.recording = false;
        ctx.transport.tempoValid = true;
        ctx.transport.ppqValid = playing;
        ctx.transport.bpm = bpm;
        ctx.transport.ppqPos = (double)pos / sr * (bpm / 60.0);
        ctx.transport.samplePos = (double)pos;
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
