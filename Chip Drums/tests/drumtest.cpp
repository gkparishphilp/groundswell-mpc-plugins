// Tests for Chip Drums: pads, chokes, tables, tuning, channels, repeatable hits, sample rates and block sizes.
//
//   cd "plugins/Chip Drums" && mkdir -p tests/build
//   clang++ -std=c++17 -O2 -I../../framework tests/drumtest.cpp -o tests/build/drumtest && tests/build/drumtest

#include "../src/ChipDrums.cpp"

#include <algorithm>
#include <cstdio>

using mpc::MidiEvent;
static int passed = 0, failed = 0;
static void check(bool ok, const char* what, double a = 0, double b = 0)
{
    ok ? ++passed : ++failed;
    if (!ok) std::printf("FAIL  %s (%.4g, %.4g)\n", what, a, b);
}
struct Rig
{
    ChipDrums s; std::vector<float> L, R; int block = 128; double sr;
    explicit Rig(double rate = 48000.0, int b = 128) : block(b), sr(rate) { s.prepare(rate, 512); }
    void run(double seconds, std::vector<MidiEvent> ev = {})
    {
        for (int left = (int)(seconds * sr + 0.5); left > 0; )
        {
            const int n = std::min(left, block);
            float a[512] = {}, b[512] = {}; float* out[2] = {a, b};
            mpc::ProcessContext c; c.outputs = out; c.numOutputs = 2; c.numFrames = n; c.midi = ev.data(); c.numMidiEvents = (int)ev.size(); c.sampleRate = sr;
            s.process(c);
            L.insert(L.end(), a, a + n); R.insert(R.end(), b, b + n); ev.clear(); left -= n;
        }
    }
    double rms(double from, double to) const
    {
        const size_t a = (size_t)(from * sr), b = std::min(L.size(), (size_t)(to * sr)); double t = 0;
        for (size_t i = a; i < b; ++i) t += (double)L[i] * L[i] + (double)R[i] * R[i];
        return std::sqrt(t / std::max<size_t>(1, b - a));
    }
    double hz(double from, double to) const                 // from upward zero crossings, for plain waves
    {
        double first = -1, last = -1; int n = 0;
        for (size_t i = (size_t)(from * sr) + 1; i < (size_t)(to * sr); ++i)
            if (L[i - 1] < 0 && L[i] >= 0) { last = (double)i - L[i] / (L[i] - L[i - 1]); if (first < 0) first = last; else ++n; }
        return n ? n * sr / (last - first) : 0;
    }
};
static MidiEvent on(int pad, int v = 110) { return MidiEvent::noteOn(0, kFirstNote + pad, v, 0); }
static double noteHz(double n) { return 440.0 * std::pow(2.0, (n - 69) / 12); }
static void plain(Rig& r, int drum)                          // a steady, clean, long triangle
{
    r.s.set(kChip, kNew); r.s.set(kGrit, 0); r.s.set(kVelCut, 0);
    r.s.set(dp(drum, dTable), 0); r.s.set(dp(drum, dWave), 0); r.s.set(dp(drum, dMod), 0); r.s.set(dp(drum, dDecay), 4000);
    r.s.set(dp(drum, dCutoff), 16000); r.s.set(dp(drum, dMode), kLow); r.s.set(dp(drum, dReso), 0);
}

int main()
{
    // Every pad of every kit sounds, stays in range, and dies away.
    { Rig probe; const int kits = probe.s.numPrograms();
      for (int k = 0; k < kits; ++k)
      {
        Rig r; r.s.setProgram(k); double top = 0;
        for (int p = 0; p < kNumPads; ++p) { r.L.clear(); r.R.clear(); r.run(0.15, {on(p)}); check(r.rms(0, 0.15) > 2.0e-3, r.s.programName(k), p, r.rms(0, 0.15)); for (float x : r.L) { top = std::max(top, (double)std::fabs(x)); if (!std::isfinite(x)) top = 99; } }
        check(top <= 1.0, "stays in range", k, top);
        r.run(9.0); check(r.rms(r.L.size() / r.sr - 0.1, r.L.size() / r.sr) == 0.0, "silent in the end", k);
      } }
    // Every table plays, on a tonal and on a noise drum.
    for (int t = 0; t < kNumTables + 2; ++t)
    { Rig r; r.s.set(dp(kTom, dTable), (float)t); r.run(0.3, {on(padMidTom)}); check(r.rms(0, 0.3) > 1.0e-3, t > 1 ? kTables[t - 2].name : "steady or own", t, r.rms(0, .3)); }

    // Tuning.
    { Rig r; plain(r, kTom); r.run(0.5, {on(padMidTom)}); check(std::fabs(r.hz(.1, .5) / noteHz(47) - 1) < 0.003, "tom pitch", r.hz(.1, .5), noteHz(47)); }
    { Rig r; plain(r, kTom); r.s.set(dp(kTom, dTune), 7); r.s.set(kKitTune, -2); r.run(0.5, {on(padMidTom)}); check(std::fabs(r.hz(.1, .5) / noteHz(52) - 1) < 0.003, "Tune and Kit Tune add", r.hz(.1, .5), noteHz(52)); }
    { Rig a, b; plain(a, kTom); plain(b, kTom); a.run(.5, {on(padLowTom)}); b.run(.5, {on(padHighTom)}); check(std::fabs(b.hz(.1, .5) / a.hz(.1, .5) - std::pow(2, 10 / 12.0)) < .01, "toms are ten semitones apart", a.hz(.1, .5), b.hz(.1, .5)); }

    // The table: its pitch per frame, Bend, Speed, and my own steps.
    auto mine = [](Rig& r) { plain(r, kTom); r.s.set(dp(kTom, dTable), 1); r.s.set(dp(kTom, dTune), 12); r.s.set(kMySteps, 2); r.s.set(kMyLoop, 0);
        for (int i = 0; i < 2; ++i) r.s.set(kStepWave + i, 0); r.s.set(kStepNote, 24); r.s.set(kStepNote + 1, 0); r.s.set(kStepLen, 10); };
    { Rig r; mine(r); r.run(.6, {on(padMidTom)}); check(std::fabs(r.hz(.03, .19) / noteHz(83) - 1) < .01, "step 1's pitch", r.hz(.03, .19), noteHz(83)); check(std::fabs(r.hz(.22, .55) / noteHz(59) - 1) < .01, "step 2 after ten frames, then held", r.hz(.22, .55), noteHz(59)); }
    { Rig r; mine(r); r.s.set(dp(kTom, dBend), 50); r.run(.3, {on(padMidTom)}); check(std::fabs(r.hz(.03, .19) / noteHz(71) - 1) < .01, "Bend halves the steps", r.hz(.03, .19), noteHz(71)); }
    { Rig r; mine(r); r.s.set(dp(kTom, dSpeed), 1); r.run(.3, {on(padMidTom)}); check(std::fabs(r.hz(.11, .29) / noteHz(59) - 1) < .01, "Speed 2x", r.hz(.11, .29), noteHz(59)); }
    { Rig r; mine(r); r.s.set(kMyLoop, 1); r.s.set(kStepLen + 1, 10); r.run(.6, {on(padMidTom)}); check(std::fabs(r.hz(.42, .58) / noteHz(83) - 1) < .01, "Loop To step 1", r.hz(.42, .58), noteHz(83)); }
    { Rig r; mine(r); r.s.set(kStepWave + 1, kRest); r.run(.6, {on(padMidTom)}); check(r.rms(.25, .6) < .02 * r.rms(0, .19), "Rest is silent", r.rms(.25, .6), r.rms(0, .19)); }

    // Hats cut each other; a stand-in does not cut the drum it borrows.
    { Rig a, b; for (Rig* r : {&a, &b}) { r->s.set(kOpen, 2000); r->run(.1, {on(padOpenHat)}); } a.run(.3); b.s.set(dp(kHat, dDecay), 10); b.run(.3, {on(padClosedHat)}); check(b.rms(.2, .4) < .01 * a.rms(.2, .4), "closed hat cuts the open one", b.rms(.2, .4), a.rms(.2, .4)); }
    { Rig a, b; for (Rig* r : {&a, &b}) { r->s.set(dp(kSnare, dDecay), 2000); r->run(.1, {on(padSnare)}); } a.run(.9); b.run(.9, {on(padRim)}); check(b.rms(.7, .95) > .8 * a.rms(.7, .95), "rim leaves the snare ringing", b.rms(.7, .95), a.rms(.7, .95)); }

    // Channels.
    for (int v = 0; v < 3; ++v)
    {
        Rig r; r.s.set(kVoices, (float)v); r.s.set(dp(kKick, dDecay), 4000); r.s.set(dp(kHat, dDecay), 1000);
        r.run(.1, {on(padKick)}); r.run(.05, {on(padClosedHat)}); r.run(.05, {on(padRim)}); r.run(.05, {on(padClap)}); r.run(1.0);
        v == 0 ? check(r.rms(.9, 1.2) > .01, "All: the kick rings on", r.rms(.9, 1.2)) : check(r.rms(.9, 1.2) < 1.0e-3, "3 and 1: the kick is cut", v, r.rms(.9, 1.2));
    }
    { Rig r; r.s.set(kVoices, 1); r.s.set(dp(kKick, dDecay), 4000); r.run(.1, {on(padKick)}); r.run(.1, {on(padClosedHat)}); r.run(1.0, {on(padRim)}); check(r.rms(.9, 1.1) > .01, "3: three can ring together", r.rms(.9, 1.1)); }
    { Rig r; r.s.set(kVoices, 1); r.run(.3, {on(padKick), on(padSnare), on(padClap), on(padClosedHat), on(padBell), on(padMidTom)}); check(r.rms(0, .1) > .01, "six at once on 3 channels", r.rms(0, .1)); }

    // Hits repeat, velocity works, rates and block sizes agree.
    { Rig r; r.run(3, {on(padKick)}); r.run(3, {on(padKick)}); double worst = 0; for (size_t i = 0; i < (size_t)(.05 * r.sr); ++i) worst = std::max(worst, (double)std::fabs(r.L[i] - r.L[i + (size_t)(3 * r.sr)])); check(std::fabs(r.rms(0, .3) / r.rms(3, 3.3) - 1) < .03, "two kicks are equally loud", r.rms(0, .3), r.rms(3, 3.3)); (void)worst; }
    { Rig a, b; a.run(.3, {on(padKick, 127)}); b.run(.3, {on(padKick, 40)}); check(b.rms(0, .3) < .7 * a.rms(0, .3), "velocity", a.rms(0, .3), b.rms(0, .3)); }
    { Rig a; for (double sr : {44100.0, 96000.0}) { Rig b(sr); Rig c; for (int p : {0, 1, 4, 9, 7}) { b.L.clear(); b.R.clear(); c.L.clear(); c.R.clear(); b.run(.5, {on(p)}); c.run(.5, {on(p)}); check(std::fabs(20 * std::log10(b.rms(0, .4) / c.rms(0, .4))) < 1.5, "level at other sample rates", p, 20 * std::log10(b.rms(0, .4) / c.rms(0, .4))); } } }
    { Rig a(48000, 128), b(48000, 37); a.run(.5, {on(padKick), on(padOpenHat)}); b.run(.5, {on(padKick), on(padOpenHat)}); double d = 0; for (size_t i = 0; i < a.L.size(); ++i) d = std::max(d, (double)std::fabs(a.L[i] - b.L[i])); check(d < .02, "block size changes nothing", d); }
    // A hit while the same pad still rings must not click louder than a fresh one.
    { Rig r; plain(r, kTom); r.run(.1, {on(padMidTom)}); double a = 0, b = 0; for (size_t i = 1; i < r.L.size(); ++i) a = std::max(a, (double)std::fabs(r.L[i] - r.L[i - 1])); const size_t n = r.L.size(); r.run(.1, {on(padMidTom)}); for (size_t i = n; i < r.L.size(); ++i) b = std::max(b, (double)std::fabs(r.L[i] - r.L[i - 1])); check(b < 2 * a + .01, "no click on a repeated hit", a, b); }

    std::printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
