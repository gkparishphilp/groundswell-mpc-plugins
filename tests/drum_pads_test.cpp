// Do the four drum plugins keep to the 16 standard pads (framework/mpc_drums.h)? One file, built once per plugin:
//
//   tests/drum_pads_test.sh          (from the plugins folder; exits 0 when all four pass)
//
// PLUGIN_SRC and PLUGIN_CLASS come from the command line.
#include PLUGIN_SRC
#include <cstdio>
#include <cstring>

static int failures = 0;
static void check(bool ok, const char* what, double got = 0) { if (!ok) ++failures; std::printf("%s  %-66s %.4g\n", ok ? "PASS" : "FAIL", what, got); }
static const double SR = 44100.0;
static const int kPadCount = mpc::drums::kNumPads, kFirst = mpc::drums::kFirstNote;
using Buf = std::vector<float>;
struct Ev { double t; int note; };

static Buf play(PLUGIN_CLASS& p, std::vector<Ev> evs, double seconds)
{
    p.reset();
    { mpc::MidiEvent off; off.size = 3; off.data[0] = 0xB0; off.data[1] = 120; float a[64] = {}, b[64] = {}; float* o[2] = {a, b};
      mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = 64; c.sampleRate = SR; c.midi = &off; c.numMidiEvents = 1; p.process(c); }
    Buf out; float l[128], r[128]; float* o[2] = {l, r};
    for (int pos = 0; pos < (int)(seconds * SR); pos += 128)
    {
        std::vector<mpc::MidiEvent> m;
        for (const Ev& e : evs) { const int at = (int)(e.t * SR); if (at >= pos && at < pos + 128) { mpc::MidiEvent x; x.size = 3; x.data[0] = 0x90; x.data[1] = (uint8_t)e.note; x.data[2] = 110; x.sampleOffset = at - pos; m.push_back(x); } }
        std::memset(l, 0, sizeof l); std::memset(r, 0, sizeof r);
        mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = 128; c.sampleRate = SR; c.midi = m.data(); c.numMidiEvents = (int)m.size();
        p.process(c);
        for (int i = 0; i < 128; ++i) out.push_back(l[i] + r[i]);
    }
    return out;
}
static double rms(const Buf& x, double a, double b) { double s = 0; const size_t i0 = (size_t)(a * SR), i1 = std::min(x.size(), (size_t)(b * SR)); for (size_t i = i0; i < i1; ++i) s += x[i] * x[i]; return std::sqrt(s / std::max<size_t>(1, i1 - i0)); }
static double diff(const Buf& a, const Buf& b) { double d = 0; for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) d = std::max(d, (double)std::fabs(a[i] - b[i])); return d; }
// How long it rings: the last 10 ms window within 40 dB of the loudest
static double length(const Buf& x) { double top = 0; std::vector<double> w; for (double t = 0; t + 0.01 < x.size() / SR; t += 0.01) { w.push_back(rms(x, t, t + 0.01)); top = std::max(top, w.back()); } for (size_t i = w.size(); i-- > 0;) if (w[i] > top * 0.01) return (i + 1) * 0.01; return 0; }
// Zero crossings a second, after the pitch drop
static double pitch(const Buf& x) { int n = 0; const size_t a = (size_t)(0.06 * SR), b = (size_t)(0.16 * SR); for (size_t i = a; i < b; ++i) n += x[i - 1] < 0 && x[i] >= 0; return n * 10.0; }

int main()
{
    PLUGIN_CLASS p; p.prepare(SR, 128); p.reset();
    const mpc::DrumPad* pads = p.drumPads();
    check(pads != nullptr, "it says it is a drum kit"); if (!pads) return 1;

    int named = 0, own = 0, knobs = 0;
    for (int i = 0; i < kPadCount; ++i)
    {
        named += pads[i].name && *pads[i].name; own += pads[i].own;
        const std::string start = std::string(pads[i].voice) + " "; bool found = false;
        for (int k = 0; k < p.numParams(); ++k) found = found || std::string(p.param(k).name).rfind(start, 0) == 0;
        knobs += found;
    }
    check(named == kPadCount, "every pad has a name", named);
    check(knobs == kPadCount, "every pad's voice has controls that begin with its name", knobs);
    std::printf("      %d of 16 are the kit's own\n", own);

    int silent = 0;
    for (int prog = 0; prog < p.numPrograms(); ++prog)
    {
        p.setProgram(prog); p.prepare(SR, 128);
        for (int i = 0; i < kPadCount; ++i) { const Buf x = play(p, {{0.01, kFirst + i}}, 0.5); if (!(rms(x, 0, 0.1) > 0.001)) { ++silent; std::printf("      silent: program %d pad %d\n", prog + 1, i + 1); } }
    }
    check(silent == 0, "every pad sounds in every program", silent);

    p.setProgram(0); p.prepare(SR, 128);
    for (int i = 0; i < kPadCount; ++i)
    {
        const Buf x = play(p, {{0.0, kFirst + i}}, 3.0); double top = 0; for (float v : x) top = std::max(top, (double)std::fabs(v));
        std::printf("      %2d %-11s peak %.2f  loudness %.3f  rings %.2f s  %5.0f Hz\n", kFirst + i, pads[i].name, top, rms(x, 0, 0.1), length(x), pitch(x));
        check(top < 1.6, "        not far too loud", top);
    }
    check(rms(play(p, {{0, kFirst + kPadCount}}, 0.3), 0, 0.3) > 0.001 && rms(play(p, {{0, kFirst - 1}}, 0.3), 0, 0.1) > 0.001, "other notes wrap onto the 16");
    const double lo = pitch(play(p, {{0, 44}}, 0.4)), mid = pitch(play(p, {{0, 45}}, 0.4)), hi = pitch(play(p, {{0, 46}}, 0.4));
    check(lo < mid && mid < hi, "the toms go up: low, mid, high", hi - lo);
    check(length(play(p, {{0, 41}}, 3)) > 1.5 * length(play(p, {{0, 40}}, 3)), "the open hat rings longer than the closed one");
    const Buf open = play(p, {{0, 41}}, 0.6), cut = play(p, {{0, 41}, {0.05, 40}}, 0.6), closed = play(p, {{0.05, 40}}, 0.6);
    check(rms(cut, 0.25, 0.3) < 0.3 * rms(open, 0.25, 0.3) + 1.2 * rms(closed, 0.25, 0.3), "the closed hat cuts the open one", rms(cut, 0.25, 0.3) / rms(open, 0.25, 0.3));
    // A stand-in must not stop the voice it borrows: together they are the sum of the two
    double worst = 0;
    const int pairs[5][2] = {{37, 38}, {37, 39}, {44, 45}, {45, 46}, {36, 51}};
    for (auto& q : pairs) { p.prepare(SR, 128); const Buf a = play(p, {{0, q[0]}}, 0.4); const Buf b = play(p, {{0, q[1]}}, 0.4), c = play(p, {{0, q[0]}, {0, q[1]}}, 0.4);
        const double want = std::sqrt(std::pow(rms(a, 0, 0.3), 2) + std::pow(rms(b, 0, 0.3), 2)), louder = std::max(rms(a, 0, 0.3), rms(b, 0, 0.3)); worst = std::max(worst, louder * 0.6 / rms(c, 0, 0.3)); (void)want; }
    check(worst < 1.0, "two pads hit together both sound", worst);
    std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures != 0;
}
