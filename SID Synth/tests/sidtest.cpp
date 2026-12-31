// Tests for SID Synth: pitch, waves, aliasing, sync, ring, filter, tables, play modes, state and loudness.
//
//   cd "plugins/SID Synth" && mkdir -p tests/build
//   clang++ -std=c++17 -O2 -I../../framework tests/sidtest.cpp -o tests/build/sidtest && tests/build/sidtest
//
// tests/build/sidtest levels      prints each program's loudness
// tests/build/sidtest demo FILE   writes a tour of the programs as a WAV

#include "../src/SIDSynth.cpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>

using mpc::MidiEvent;
constexpr float kSr = 48000.0f;
static int passed = 0, failed = 0;
static void check(bool ok, const char* what, double a = 0, double b = 0)
{
    ok ? ++passed : ++failed;
    if (!ok) std::printf("FAIL  %s (%.4g, %.4g)\n", what, a, b);
}

struct Rig
{
    SIDSynth s;
    std::vector<float> L, R;
    double ppq = 0, bpm = 120; bool playing = false; int block = 128;
    Rig() { s.prepare(kSr, 512); }
    void set(int i, float plain) { s.set(i, plain); }
    void program(int p) { s.setProgram(p); }
    int find(const char* name) { for (int i = 0; i < s.numPrograms(); ++i) if (std::string(s.programName(i)) == name) return i; return -1; }
    void run(int frames, std::vector<MidiEvent> ev = {})
    {
        while (frames > 0)
        {
            const int n = std::min(frames, block);
            float a[512] = {}, b[512] = {}; float* out[2] = {a, b};
            mpc::ProcessContext c; c.outputs = out; c.numOutputs = 2; c.numFrames = n; c.midi = ev.data(); c.numMidiEvents = (int)ev.size(); c.sampleRate = kSr;
            c.transport.valid = c.transport.tempoValid = c.transport.ppqValid = true; c.transport.playing = playing; c.transport.bpm = bpm; c.transport.ppqPos = ppq;
            s.process(c);
            if (playing) ppq += n * bpm / 60.0 / kSr;
            L.insert(L.end(), a, a + n); R.insert(R.end(), b, b + n);
            ev.clear(); frames -= n;
        }
    }
    void clear() { L.clear(); R.clear(); }
};
static MidiEvent on(int n, int v = 100, int at = 0) { return MidiEvent::noteOn(0, n, v, at); }
static MidiEvent off(int n, int at = 0) { return MidiEvent::noteOff(0, n, at); }

static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{ if (!b) b = x.size(); double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return std::sqrt(s / (double)std::max<size_t>(1, b - a)); }
static double peak(const std::vector<float>& x) { double p = 0; for (float v : x) p = std::max(p, (double)std::fabs(v)); return p; }
static double tone(const std::vector<float>& x, size_t a, size_t n, double hz)      // amplitude at one frequency, Hann window
{
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / n), p = 2 * M_PI * hz * i / kSr;
        re += w * x[a + i] * std::cos(p); im += w * x[a + i] * std::sin(p);
    }
    return 4.0 * std::sqrt(re * re + im * im) / n;
}
static double hzOf(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }

static void open(Rig& r)                // one plain oscillator, no filter in the way, a steady level
{
    r.set(kOsc1 + oFilter, 0); r.set(kAmpS, 100); r.set(kVelLevel, 0); r.set(kOsc1 + oLevel, 60);
}

static void testWaves()
{
    for (int w = kTri; w < kNumWaves; ++w)
    {
        Rig r; open(r); r.set(kOsc1 + oWave, (float)w); r.set(kOsc1 + oWidth, 40);
        r.run(24000, {on(69)});
        const double level = rms(r.L, 8000);
        check(level > 0.02 && level < 0.5, "every wave sounds", w, level);
        if (w != kNoise) check(tone(r.L, 8000, 16000, 440) > 0.004, "waves are at the note's pitch", w, tone(r.L, 8000, 16000, 440));
        double mean = 0; for (size_t i = 8000; i < 24000; ++i) mean += r.L[i]; mean /= 16000;
        check(std::fabs(mean) < 0.01, "waves have no DC", w, mean);
        std::printf("  wave %d  rms %.3f\n", w, level);
    }
}
static void testAliasing()
{
    for (int w : {(int)kSaw, (int)kPulse, (int)kTri})
    {
        Rig r; open(r); r.set(kOsc1 + oWave, (float)w); r.run(48000, {on(93)});       // 1760 Hz
        const double f = hzOf(93); double in = 0, all = 0;
        for (double hz = 100; hz < 12000; hz += 20)
        {
            const double a = tone(r.L, 12000, 24000, hz); const double near_ = std::fabs(hz / f - std::round(hz / f)) * f;
            all += a * a; if (near_ < 30 && hz > f / 2) in += a * a;
        }
        const double db = 10 * std::log10((all - in) / in);
        std::printf("  alias  wave %d  %.1f dB\n", w, db);
        check(db < -50, "clean waves up high", w, db);
    }
}
static void testSyncAndRing()
{
    Rig r; open(r); r.set(kOsc1 + oWave, kSaw); r.set(kOsc1 + oMod, 2); r.set(kOsc1 + oSemi, 7);
    r.run(24000, {on(57)});
    check(tone(r.L, 8000, 16000, 220) > 0.03, "sync keeps the source's pitch", tone(r.L, 8000, 16000, 220));
    check(tone(r.L, 8000, 16000, 329.63) < 0.01, "sync hides its own pitch", tone(r.L, 8000, 16000, 329.63));
    Rig q; open(q); q.set(kOsc1 + oWave, kTri); q.set(kOsc1 + oMod, 1); q.set(kOsc3 + oSemi, 7);
    q.run(24000, {on(57)});
    check(tone(q.L, 8000, 16000, 329.63 - 220) > 0.05, "ring makes the difference tone", tone(q.L, 8000, 16000, 109.63));
    check(tone(q.L, 8000, 16000, 220) < 0.02, "ring removes the note", tone(q.L, 8000, 16000, 220));
}
static void testFilter()
{
    double level[2][3];
    for (int chip = 0; chip < 2; ++chip) for (int i = 0; i < 3; ++i)
    {
        Rig r; open(r); r.set(kOsc1 + oWave, kSaw); r.set(kOsc1 + oFilter, 1); r.set(kChip, (float)chip); r.set(kKeyTrack, 0); r.set(kDrive, 0);
        r.set(kCutoff, i == 0 ? 200.f : i == 1 ? 1000.f : 12000.f); r.run(24000, {on(45)});
        double hi = 0; for (int h = 12; h < 40; ++h) hi += tone(r.L, 8000, 16000, 110.0 * h);
        level[chip][i] = hi;
    }
    for (int c = 0; c < 2; ++c) check(level[c][0] < 0.25 * level[c][1] && level[c][1] < 0.5 * level[c][2], "cutoff opens the filter", level[c][0], level[c][2]);
    for (int chip = 0; chip < 2; ++chip) for (int mode = 0; mode < 4; ++mode)          // the worst settings stay finite
    {
        Rig r; r.set(kChip, (float)chip); r.set(kFiltMode, (float)mode); r.set(kReso, 100); r.set(kDrive, 100); r.set(kFiltEnv, 100); r.set(kCutoff, 16000);
        for (int i = 0; i < 3; ++i) { r.set(osc(i, oWave), kSaw); r.set(osc(i, oLevel), 100); }
        r.run(12000, {on(36), on(60), on(84), on(108), on(127)}); r.set(kCutoff, 30); r.run(12000);
        bool fine = true; for (float v : r.L) fine = fine && std::isfinite(v) && std::fabs(v) <= 1.0f;
        check(fine, "stable at the extremes", chip, mode);
    }
    // The Old chip distorts: more harmonics on a filtered triangle.
    double third[2];
    for (int chip = 0; chip < 2; ++chip)
    {
        Rig r; open(r); r.set(kOsc1 + oWave, kTri); r.set(kOsc1 + oFilter, 1); r.set(kChip, (float)chip); r.set(kDrive, 70); r.set(kCutoff, 1500);
        r.run(24000, {on(57)}); third[chip] = tone(r.L, 8000, 16000, 440) / tone(r.L, 8000, 16000, 220);
    }
    check(third[kOld] > 4 * third[kNew], "Old growls, New is clean", third[0], third[1]);
}
static void testTables()
{
    // Major at one step a frame: 0, 4, 7, 20 ms each.
    Rig r; open(r); r.set(kOsc1 + oWave, kTri); r.set(kTable, 4); r.set(kTableSpeed, 4);        // 100 ms a step
    check(std::string(r.s.param(kTable).choices[4]) == "Major", "table names line up");
    r.run(48000, {on(60)});
    const int want[6] = {60, 64, 67, 60, 64, 67};
    for (int i = 0; i < 6; ++i)
    {
        int best = 0; double top = 0;
        for (int n = 58; n < 70; ++n) { const double a = tone(r.L, (size_t)(4800 * i + 600), 3600, hzOf(n)); if (a > top) { top = a; best = n; } }
        check(best == want[i], "a trill steps through its chord in time", i, best);
    }
    // My Table: rest on step 2, hold on step 3.
    Rig q; open(q); q.set(kTable, 1); q.set(kTableSpeed, 4); q.set(kMySteps, 3); q.set(kMyLoop, 0); q.set(kStepWave + 1, kRest); q.set(kStepNote + 2, 12); q.set(kOsc1 + oWave, kTri);
    q.run(48000, {on(60)});
    check(rms(q.L, 5400, 9000) < 0.002, "a rest is silent", rms(q.L, 5400, 9000));
    check(tone(q.L, 30000, 9000, hzOf(72)) > 0.05, "Hold stays on the last step", tone(q.L, 30000, 9000, hzOf(72)));
    // Every table plays and stops.
    for (int t = 0; t < kNumTables + 2; ++t)
    {
        Rig z; z.set(kTable, (float)t); z.run(12000, {on(48)}); check(rms(z.L) > 0.01, "every table sounds", t, rms(z.L));
        z.run(48000, {off(48)}); z.clear(); z.run(4800); check(peak(z.L) == 0.0, "silent after the note", t, peak(z.L));
    }
}
static int noteAt(const std::vector<float>& x, size_t a, size_t n)
{ int best = 0; double top = 0; for (int k = 58; k < 74; ++k) { const double v = tone(x, a, n, hzOf(k)); if (v > top) { top = v; best = k; } } return best; }
static void testTempo()
{
    const int sixteenth = kFrameSpeeds + 4;
    check(std::string(SIDSynth().param(kTableSpeed).choices[(size_t)sixteenth]) == "1/16", "speed names line up");
    // Every control drawn as a menu must be a list, or a host has nothing to show (1.0's Table Speed did nothing in grovr).
    { SIDSynth s; for (int i = 0; i < s.numParams(); ++i) { std::string t; if (s.param(i).kind == mpc::Param::Kind::Int) check(!s.formatValue(i, s.get(i), t), s.param(i).name.c_str()); } }
    for (double bpm : {90.0, 150.0}) for (int playing = 0; playing < 2; ++playing)
    {
        Rig r; open(r); r.set(kOsc1 + oWave, kTri); r.set(kTable, 4); r.set(kTableSpeed, (float)sixteenth); r.bpm = bpm; r.playing = playing != 0; r.ppq = 8.0;
        const double step = kSr * 60.0 / bpm / 4.0; r.run((int)(step * 12), {on(60)});
        const int want[3] = {60, 64, 67};
        for (int i = 0; i < 11; ++i) { const int n = noteAt(r.L, (size_t)(step * i + 400), (size_t)step - 800); check(n == want[i % 3], "a table in 1/16 follows the tempo", bpm, i); }
    }
    // A note 15 ms late or early: from the second step on, the changes are still on the song's grid.
    for (double ms : {15.0, -15.0})
    {
        Rig r; open(r); r.set(kOsc1 + oWave, kTri); r.set(kTable, 4); r.set(kTableSpeed, (float)sixteenth); r.playing = true;      // 120 bpm: 6000 samples a step
        const int late = (int)(ms * 48); r.ppq = 4.0 + late / 24000.0; r.run(30000, {on(60)});
        for (int i = 1; i < 4; ++i) check(noteAt(r.L, (size_t)(6000 * i - late + 300), 5400) == (i == 1 ? 64 : i == 2 ? 67 : 60), "a loose note still steps on the grid", ms, i);
        check(noteAt(r.L, 300, (size_t)(6000 - late - 600)) == 60, "and keeps its first step", ms);
    }
    { Rig r; open(r); r.set(kOsc1 + oWave, kTri); r.set(kPlay, kTrill); r.set(kTrillSpeed, (float)sixteenth); r.playing = true; r.run(36000, {on(60), on(64), on(67)});
      for (int i = 0; i < 6; ++i) check(noteAt(r.L, (size_t)(6000 * i + 400), 5200) == (i % 3 == 0 ? 60 : i % 3 == 1 ? 64 : 67), "a trill in 1/16", i); }
}
static void testPlay()
{
    Rig r; open(r); r.set(kOsc1 + oWave, kTri); r.run(24000, {on(60), on(64), on(67)});
    for (int n : {60, 64, 67}) check(tone(r.L, 8000, 16000, hzOf(n)) > 0.03, "Poly plays chords", n);
    Rig m; open(m); m.set(kOsc1 + oWave, kTri); m.set(kPlay, kMono); m.set(kLegato, 1);
    m.run(12000, {on(60)}); m.run(12000, {on(67)}); m.run(12000, {off(67)});
    check(tone(m.L, 14000, 9000, hzOf(67)) > 0.1 && tone(m.L, 14000, 9000, hzOf(60)) < 0.02, "Mono plays the last key");
    check(tone(m.L, 26000, 9000, hzOf(60)) > 0.1, "Mono returns to the key still held");
    Rig g; open(g); g.set(kOsc1 + oWave, kTri); g.set(kPlay, kMono); g.set(kGlide, 400); g.run(24000, {on(48)}); g.run(9600, {on(72)}); g.run(24000);
    check(tone(g.L, 24000 + 8000, 3200, hzOf(60)) > 0.05, "glide passes the middle half way", tone(g.L, 32000, 3200, hzOf(60)));
    check(tone(g.L, 48000, 9000, hzOf(72)) > 0.1, "glide arrives");
    Rig o; open(o); o.set(kOsc1 + oFilter, 1); o.set(kOsc1 + oWave, kTri); o.set(kPlay, kOneChip); o.run(24000, {on(60), on(64), on(67), on(71)});
    int heard = 0; for (int n : {60, 64, 67, 71}) heard += tone(o.L, 8000, 16000, hzOf(n)) > 0.02;
    check(heard == 3, "One Chip plays three notes", heard);
    Rig t; open(t); t.set(kOsc1 + oWave, kTri); t.set(kPlay, kTrill); t.set(kTrillSpeed, 4); t.run(28800, {on(67), on(60), on(64)});
    const int want[6] = {60, 64, 67, 60, 64, 67};
    for (int i = 0; i < 6; ++i) check(tone(t.L, (size_t)(4800 * i + 600), 3600, hzOf(want[i])) > 0.1, "Key Trill runs upwards", i, tone(t.L, 4800 * i + 600, 3600, hzOf(want[i])));
    // The pedal
    Rig p; open(p); p.run(4800, {on(60), MidiEvent::cc(0, 64, 127)}); p.run(48000, {off(60)}); check(rms(p.L, 40000) > 0.05, "the pedal holds"); p.run(48000, {MidiEvent::cc(0, 64, 0)});
    check(rms(p.L, 90000) < 1e-5, "and lets go", rms(p.L, 90000));
    // No voice hangs: a storm of notes, mode changes, then silence.
    Rig s; for (int i = 0; i < 400; ++i) { if (i % 37 == 0) s.set(kPlay, (float)(i / 37 % 4)); s.run(300, {on(36 + i * 7 % 48, 100, 5), off(36 + (i * 7 + 21) % 48, 90)}); }
    std::vector<MidiEvent> offs; for (int n = 0; n < 128; ++n) offs.push_back(off(n));
    s.run(96000, offs); s.clear(); s.run(4800); check(peak(s.L) == 0.0, "no note hangs", peak(s.L));
}
static void testClicksAndBlocks()
{
    // The same music in any block size.
    std::vector<float> ref;
    for (int block : {32, 100, 512})
    {
        Rig r; r.program(r.find("Slow Swirl Pad")); r.block = block; r.s.reset(); r.run(9600, {on(48), on(55)}); r.run(9600, {off(48)});
        if (ref.empty()) ref = r.L; else { double d = 0; for (size_t i = 0; i < ref.size(); ++i) d = std::max(d, (double)std::fabs(ref[i] - r.L[i])); check(d < 0.05, "block size does not matter", block, d); }
    }
    // Everything off is silence.
    Rig z; z.set(kOsc1 + oWave, kOff); z.run(24000, {on(60)}); check(peak(z.L) < 1e-4, "oscillators off is silence", peak(z.L));
}
static double loudness(Rig& r, int p, double* top)
{
    r.program(p); r.s.reset(); r.clear(); r.playing = true;
    const bool poly = r.s.getInt(kPlay) != kMono; const std::string n = r.s.programName(p);
    const int root = n.find("Bass") != std::string::npos || n == "Growler" || n == "Octave Runner" || n == "Triangle Sub" || n == "Table Kick" || n == "Eighth Bounce Bass" ? 36 : 60;
    const bool chord = poly && n.find("Trill") == std::string::npos && n.find("Table") == std::string::npos && n != "Laser" && n != "Init";
    std::vector<MidiEvent> a = {on(root)}, b = {off(root)};
    if (chord) for (int k : {3, 7}) { a.push_back(on(root + k)); b.push_back(off(root + k)); }
    for (int i = 0; i < 2; ++i) { r.run(48000, a); r.run(24000, b); }
    // The loudest 0.4 s, both channels
    double best = 0; std::vector<float> x(r.L.size()); for (size_t i = 0; i < x.size(); ++i) x[i] = std::sqrt(0.5f * (r.L[i] * r.L[i] + r.R[i] * r.R[i]));
    for (size_t i = 0; i + 19200 <= x.size(); i += 4800) best = std::max(best, rms(x, i, i + 19200));
    *top = std::max(peak(r.L), peak(r.R));
    return 20 * std::log10(best + 1e-9);
}
static void testPrograms(bool print)
{
    Rig r; std::map<std::string, int> names;
    for (int p = 0; p < r.s.numPrograms(); ++p)
    {
        Rig q; double top; const double db = loudness(q, p, &top); const std::string n = q.s.programName(p);
        if (print) std::printf("%2d  %-20s %6.1f dB  peak %.2f\n", p, n.c_str(), db, top);
        else { const bool drum = n.compare(0, 6, "Table ") == 0 || n == "Laser";       // short: judged by their peak
            check(drum ? top > 0.35 : db > -19 && db < -11, n.c_str(), db, top); check(top < 0.97, n.c_str(), top); check(names[n]++ == 0, "names differ"); }
    }
}
static void testCpu()
{
    Rig r; for (int i = 0; i < 3; ++i) { r.set(osc(i, oWave), kSawPulse); r.set(osc(i, oMod), 3); r.set(osc(i, oPwm), 50); }
    r.set(kChorus, 40); r.set(kDelay, 30); r.set(kReverb, 30);
    std::vector<MidiEvent> ev; for (int i = 0; i < 8; ++i) ev.push_back(on(48 + 3 * i));
    r.L.reserve(1000000); r.R.reserve(1000000);
    const auto a = std::chrono::steady_clock::now(); r.run(480000, ev);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
    std::printf("  worst case (8 notes, 3 oscillators, everything on): %.2f %% of this computer's core\n", 10.0 * s);
    check(s < 0.6, "CPU", s);
}
static void demo(const char* file)
{
    std::vector<float> L, R; Rig names;
    for (int p = 0; p < names.s.numPrograms(); ++p)
    {
        Rig r; double top; loudness(r, p, &top);
        L.insert(L.end(), r.L.begin(), r.L.end()); R.insert(R.end(), r.R.begin(), r.R.end());
    }
    FILE* f = std::fopen(file, "wb"); const uint32_t n = (uint32_t)L.size() * 4, sr = 48000, br = sr * 4, riff = 36 + n, sixteen = 16; const uint16_t h[4] = {1, 2, 4, 16};
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&sixteen, 4, 1, f); std::fwrite(h, 2, 2, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(h + 2, 2, 2, f); std::fwrite("data", 1, 4, f); std::fwrite(&n, 4, 1, f);
    for (size_t i = 0; i < L.size(); ++i) { const int16_t v[2] = {(int16_t)(L[i] * 32000), (int16_t)(R[i] * 32000)}; std::fwrite(v, 2, 2, f); }
    std::fclose(f);
}
int main(int argc, char** argv)
{
    if (argc > 1 && !std::strcmp(argv[1], "levels")) { testPrograms(true); return 0; }
    if (argc > 2 && !std::strcmp(argv[1], "demo")) { demo(argv[2]); return 0; }
    testWaves(); testAliasing(); testSyncAndRing(); testFilter(); testTables(); testTempo(); testPlay(); testClicksAndBlocks(); testPrograms(false); testCpu();
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
