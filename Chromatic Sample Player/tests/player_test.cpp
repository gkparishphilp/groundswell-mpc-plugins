// Checks of Chromatic Sample Player that host_sim cannot make: samples from the host, zones, pitch, loops, reverse, files.
//
//   mkdir -p tests/build; F="-std=c++17 -O1 -g -I../../framework tests/player_test.cpp"
//   clang++ $F -fsanitize=address,undefined -o tests/build/t && MPC_PLUGIN_FOLDER="$PWD" tests/build/t
//   clang++ $F -fsanitize=thread -o tests/build/tt && MPC_PLUGIN_FOLDER="$PWD" tests/build/tt
//
// On macOS versions whose sanitizers crash in any program, build it plain: clang++ -std=c++17 -O2 ... -o tests/build/t
//
// Exits 0 when every check passes.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <thread>
#include <vector>

#include "../src/ChromaticSamplePlayer.cpp"

using namespace player;
static int failures = 0;
static void check(bool ok, const char* what, double got = 0) { std::printf("%s  %-72s %.4g\n", ok ? "PASS" : "FAIL", what, got); if (!ok) ++failures; }
static const double SR = 48000.0;
using Buf = std::vector<float>;

struct Ev { double t; int status, a, b; };
struct Rig
{
    ChromaticSamplePlayer p;
    Rig() { set(pVelocity, 0); set(pMaster, 0); p.prepare(SR, 256); }
    void set(int i, float v) { p.set(i, v); }
    bool give(int slot, const Buf& l, const Buf* r = nullptr, double rate = SR) { const float* c[2] = {l.data(), r ? r->data() : nullptr}; return p.loadSample(slot, c, r ? 2 : 1, l.size(), rate); }
    bool clear(int slot) { return p.loadSample(slot, nullptr, 0, 0, SR); }
    bool loopAt(int root, float s, float e) { return give(128 + root, {s, e}); }
    Buf play(std::vector<Ev> evs, double seconds, Buf* right = nullptr, std::function<void(double)> every = nullptr)
    {
        if (!evs.empty()) p.reset();                        // every take starts from silence
        Buf L, R; float l[128], r[128]; float* o[2] = {l, r};
        const int n = (int)(seconds * SR);
        for (int pos = 0; pos < n; pos += 128)
        {
            if (every) every(pos / SR);
            std::vector<mpc::MidiEvent> m;
            for (const Ev& e : evs) { const int at = (int)(e.t * SR); if (at >= pos && at < pos + 128) { mpc::MidiEvent x; x.size = 3; x.data[0] = (uint8_t)e.status; x.data[1] = (uint8_t)e.a; x.data[2] = (uint8_t)e.b; x.sampleOffset = at - pos; m.push_back(x); } }
            std::memset(l, 0, sizeof l); std::memset(r, 0, sizeof r);
            mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = 128; c.sampleRate = SR; c.midi = m.data(); c.numMidiEvents = (int)m.size();
            p.process(c);
            L.insert(L.end(), l, l + 128); R.insert(R.end(), r, r + 128);
        }
        if (right) *right = R;
        return L;
    }
};
static Buf sine(double hz, double sec, double rate = SR, double decay = 0) { Buf b((size_t)(sec * rate)); for (size_t i = 0; i < b.size(); ++i) b[i] = (float)(0.8 * std::sin(6.283185307 * hz * i / rate) * std::exp(-decay * i / rate)); return b; }
static float peak(const Buf& x, double a, double b) { float m = 0; for (size_t i = (size_t)(a * SR); i < std::min(x.size(), (size_t)(b * SR)); ++i) m = std::max(m, std::fabs(x[i])); return m; }
static double hz(const Buf& x, double a, double b)          // from the first to the last rising crossing
{
    double first = -1, last = 0; int n = 0;
    for (size_t i = (size_t)(a * SR) + 1; i < (size_t)(b * SR); ++i) if (x[i - 1] < 0 && x[i] >= 0) { const double at = i - 1 + x[i - 1] / (x[i - 1] - x[i]); if (first < 0) first = at; else ++n; last = at; }
    return n > 0 ? n * SR / (last - first) : 0;
}
static double power(const Buf& x, double f, double a, double b) { double c = 0, s = 0; const size_t i0 = (size_t)(a * SR), i1 = (size_t)(b * SR); for (size_t i = i0; i < i1; ++i) { const double w = 0.5 - 0.5 * std::cos(6.283185307 * (i - i0) / (i1 - i0)), ph = 6.283185307 * f * i / SR; c += w * x[i] * std::cos(ph); s += w * x[i] * std::sin(ph); } return 4 * std::sqrt(c * c + s * s) / (i1 - i0); }
static float kink(const Buf& x, double a, double b) { float m = 0; for (size_t i = (size_t)(a * SR) + 2; i < (size_t)(b * SR); ++i) m = std::max(m, std::fabs(x[i] - 2 * x[i - 1] + x[i - 2])); return m; }
static bool near(double a, double b, double rel) { return std::fabs(a - b) <= rel * std::fabs(b); }

int main()
{
    {
        Rig r; Buf s = sine(261.6256, 1.0);
        check(r.give(60, s), "takes a sample at root C3");
        check(near(hz(r.play({{0, 0x90, 60, 100}}, 0.5), 0.05, 0.4), 261.6256, 1e-4), "plays the root at its own pitch");
        check(near(hz(r.play({{0, 0x90, 67, 100}}, 0.5), 0.05, 0.4), 391.995, 1e-4), "a fifth up");
        check(near(hz(r.play({{0, 0x90, 36, 100}}, 0.5), 0.05, 0.4), 65.4064, 3e-4), "two octaves down");
        check(near(hz(r.play({{0, 0x90, 96, 100}}, 0.1), 0.01, 0.1), 2093.0, 1e-3), "three octaves up");
        check(r.give(60, sine(261.6256, 1.0, 22050), nullptr, 22050) && near(hz(r.play({{0, 0x90, 60, 100}}, 0.5), 0.05, 0.4), 261.6256, 1e-4), "a 22 kHz recording plays in tune");
        r.set(pTune, 12); r.set(pFine, 50);
        check(near(hz(r.play({{0, 0x90, 60, 100}}, 0.9), 0.15, 0.4), 261.6256 * std::pow(2, 12.5 / 12), 3e-4), "Tune and Fine");
    }
    {
        Rig r; r.give(48, sine(300, 1)); r.give(60, sine(1000, 1));
        const auto z = [&](int note) { const double f = hz(r.play({{0, 0x90, note, 100}, {0.2, 0x80, note, 0}}, 0.9), 0.02, 0.19) / std::pow(2, (note - 60) / 12.0); return f > 800 ? 60 : 48; };
        check(z(53) == 48 && z(54) == 60 && z(70) == 60 && z(20) == 48, "nearest root plays, a tie goes to the higher");
        r.clear(60);
        check(z(70) == 48, "taking a zone away leaves the rest to cover its notes");
        r.clear(48);
        check(peak(r.play({{0, 0x90, 60, 100}}, 0.2), 0, 0.2) == 0, "no zones: silence");
        check(!r.give(300, sine(100, 1)) && !r.give(-1, sine(100, 1)) && !r.loopAt(60, 0.5f, 0.4f) && !r.loopAt(60, NAN, 0.4f), "refuses bad slots and loops");
        Buf bad = sine(440, 0.5); bad[1000] = NAN; bad[2000] = INFINITY;
        r.give(60, bad); Buf o = r.play({{0, 0x90, 60, 100}}, 0.4); bool ok = true; for (float v : o) ok = ok && std::isfinite(v);
        check(ok && peak(o, 0, 0.3) > 0.1, "NaN and infinity in a recording stay out of the output");
    }
    {   // Aliasing: a 9 kHz partial played two octaves up belongs at 36 kHz, i.e. nowhere; untreated it lands at 12 kHz.
        Rig r; Buf s = sine(500, 1); const Buf h = sine(9000, 1); for (size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * (s[i] + h[i]);
        r.give(60, s); const Buf o = r.play({{0, 0x90, 84, 100}}, 0.24);
        const double db = 20 * std::log10(power(o, 12000, 0.02, 0.2) / power(o, 2000, 0.02, 0.2) + 1e-9);
        check(db < -60, "no aliasing two octaves up (dB)", db);
    }
    for (int rev = 0; rev < 2; ++rev)
    {
        Rig r; r.set(pReverse, (float)rev); r.set(pLoop, kLoopAuto); r.give(60, sine(261.6256, 1.0));
        Buf o = r.play({{0, 0x90, 60, 100}, {3.0, 0x80, 60, 0}}, 4.5);
        float lo = 9, hi = 0; for (double t = 0.1; t < 2.9; t += 0.05) { const float k = peak(o, t, t + 0.05); lo = std::min(lo, k); hi = std::max(hi, k); }
        check(lo > 0.9 * hi, rev ? "Auto loop holds steady, reversed (lowest / highest)" : "Auto loop holds steady (lowest / highest)", lo / hi);
        check(near(hz(o, 0.1, 2.9), 261.6256, 1e-3), "  and in tune", hz(o, 0.1, 2.9));
        check(kink(o, 0.02, 2.9) < 1.15f * kink(o, 0.02, 0.2), "  without a click (kink against the plain wave)", kink(o, 0.02, 2.9) / kink(o, 0.02, 0.2));
        check(peak(o, 4.2, 4.5) < 0.001, "  and ends after the release");
    }
    {
        Rig r; r.set(pLoop, kLoopAuto); Buf s = sine(200, 0.5); const Buf b = sine(800, 0.5); s.insert(s.end(), b.begin(), b.end());
        r.loopAt(60, 0.1f, 0.4f); r.give(60, s);
        check(near(hz(r.play({{0, 0x90, 60, 100}}, 2.0), 1.0, 1.9), 200, 0.02), "the host's loop points, sent before the audio, are used");
        Buf held = r.play({}, 1.6, nullptr, [&](double t) { if (t > 0.5 && t < 0.503) r.loopAt(60, 0.6f, 0.9f); });
        check(near(hz(held, 1.2, 1.55), 800, 0.02), "and moved under a held note", hz(held, 1.2, 1.55));
        r.loopAt(60, 0, 0);
        check(peak(r.play({{0, 0x90, 60, 100}}, 1.5), 1.05, 1.5) == 0, "two zeros: this recording does not loop");
        r.set(pLoop, kLoopSet); r.set(pLoopStart, 10); r.set(pLoopEnd, 40);
        check(near(hz(r.play({{0, 0x90, 60, 100}}, 2.0), 1.0, 1.9), 200, 0.02), "Set uses the knobs");
        r.set(pTrigger, 1);
        const Buf o = r.play({{0, 0x90, 60, 100}, {0.1, 0x80, 60, 0}}, 1.5);
        check(peak(o, 0.8, 0.95) > 0.3 && peak(o, 1.05, 1.5) == 0, "One-Shot plays to the end, then stops, loop or not");
        r.set(pLoop, kLoopOff); r.set(pReverse, 1); r.set(pStart, 25);
        const Buf q = r.play({{0, 0x90, 60, 100}}, 1.0);
        check(near(hz(q, 0.05, 0.45), 800, 0.01) && near(hz(q, 0.55, 0.7), 200, 0.02) && peak(q, 0.78, 1.0) == 0, "Reverse plays End back to Start");
    }
    {   // Playing
        Rig r; r.give(60, sine(261.6256, 3.0)); r.set(pAR, 30); r.set(pVoices, kLegatoMode); r.set(pGlide, 100);
        Buf o = r.play({{0, 0x90, 60, 100}, {0.3, 0x90, 72, 100}, {0.7, 0x80, 72, 0}, {1.2, 0x80, 60, 0}}, 1.5);
        check(near(hz(o, 0.5, 0.69), 523.25, 0.002) && near(hz(o, 0.95, 1.15), 261.63, 0.002) && peak(o, 1.35, 1.5) < 0.001, "Legato slides there, back, and stops");
        r.set(pVoices, kPolyMode); r.set(pGlide, 0);
        o = r.play({{0, 0xB0, 64, 127}, {0, 0x90, 60, 100}, {0.1, 0x80, 60, 0}, {0.6, 0xB0, 64, 0}}, 1.0);
        check(peak(o, 0.5, 0.6) > 0.2 && peak(o, 0.8, 1.0) < 0.001, "the pedal holds a note");
        std::vector<Ev> many; for (int i = 0; i < 40; ++i) many.push_back({0.01 * i, 0x90, 40 + i, 100});
        o = r.play(many, 1.0); bool ok = true; for (float v : o) ok = ok && std::fabs(v) <= 1.0f;
        check(ok && peak(o, 0.5, 1.0) > 0.2, "40 held notes: the voices are shared out, the output stays inside 1");
        r.p.reset();
        std::vector<Ev> steal; for (int i = 0; i < 16; ++i) steal.push_back({0, 0x90, 30 + i, 1}); r.set(pVelocity, 100);
        o = r.play(steal, 0.2); check(peak(o, 0, 0.2) < 0.02, "Velocity 100 %: the softest notes are very soft", peak(o, 0, 0.2));
        r.set(pVelocity, 0); r.set(pPan, -100); Buf right; o = r.play({{0, 0x90, 60, 100}}, 0.3, &right);
        check(peak(o, 0.1, 0.3) > 0.3 && peak(right, 0.1, 0.3) < 1e-3, "Pan left");
        r.set(pPan, 0); const Buf quiet(48000, 0.0f), tone = sine(300, 1); r.give(60, tone, &quiet); o = r.play({{0, 0x90, 60, 100}}, 0.3, &right);
        check(peak(o, 0.1, 0.3) > 0.3 && peak(right, 0.1, 0.3) < 1e-3, "a stereo recording stays stereo");
    }
    {   // Start in the middle of a loud wave, and stealing: no clicks
        Rig r; r.give(60, sine(100, 1.0)); r.set(pStart, 10.25);
        const Buf o = r.play({{0.01, 0x90, 60, 100}}, 0.2);
        check(kink(o, 0.0, 0.2) < 0.02, "a start inside the recording does not click", kink(o, 0, 0.2));
        r.set(pVoices, kMonoMode); const Buf m = r.play({{0.01, 0x90, 60, 100}, {0.0525, 0x90, 60, 100}}, 0.2);
        check(kink(m, 0.0, 0.2) < 0.02, "nor does a mono retrigger", kink(m, 0, 0.2));
    }
    {   // Files
        check(noteInName("Piano C3") == 60 && noteInName("01 Bass F#1") == 42 && noteInName("Pad_Bb-1") == 22 && noteInName("A Big Drum") == -1 && noteInName("D4 take E2") == 52 && noteInName("Kick 120") == -1, "notes in file names");
        std::vector<uint8_t> w(12 + 8 + 60 + 1, 0); std::memcpy(w.data(), "RIFF", 4); std::memcpy(w.data() + 8, "WAVEsmpl", 8); w[16] = 60;
        w[20 + 12] = 64; w[20 + 28] = 1; w[20 + 44] = 100; w[20 + 49] = 2;
        const SamplerChunk c = readSamplerChunk(w); check(c.note == 64 && c.start == 100 && c.end == 513, "root and loop from a WAV's smpl chunk");
        Rig r; std::string text;
        r.p.formatValue(pSound, 1, text); check(text == "1 Tine Keys", "the Sound knob shows the folder's name");
        {   // The web build has the names built in: they have to be the folders' own
            bool same = true; int folders = 0;
            for (const std::string& f : listFolder(soundsFolder(), true)) { const int n = std::atoi(f.c_str()); ++folders; same = same && n >= 1 && n <= kNumStarters && f.substr(3) == kStarterNames[n - 1]; }
            check(same && folders == kNumStarters, "the names built into the web version are the folders' names", folders);
        }
        {   // A host that hands over a starter sound's files gets what the folder gives, after switching from another sound
            Rig host; int worst = 0; std::vector<int> had;
            for (int n : {1, 8, 3, 12, 5})
            {
                for (int root : had) { host.clear(root); host.clear(128 + root); }
                had.clear();
                for (const std::string& f : listFolder(soundsFolder(), true))
                {
                    if (!startsWithNumber(f, n)) continue;
                    for (const std::string& wv : listFolder(soundsFolder() + "/" + f, false))
                    {
                        std::vector<uint8_t> bytes; ::dsp::WavData wav; mpc::readFile(soundsFolder() + "/" + f + "/" + wv, bytes); ::dsp::parseWav(bytes, wav);
                        const int root = noteInName(wv.substr(0, wv.size() - 4)); had.push_back(root);
                        host.give(root, wav.channels[0], wav.numChannels() > 1 ? &wav.channels[1] : nullptr, wav.sampleRate); host.clear(128 + root);
                    }
                }
                r.set(pSound, (float)n); r.p.prepare(SR, 256); host.p.prepare(SR, 256);
                const std::vector<Ev> ev = {{0, 0x90, 45, 100}, {0.5, 0x90, 64, 100}, {1.0, 0x90, 79, 100}};
                const Buf a = r.play(ev, 4.0), b = host.play(ev, 4.0); float d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max(d, std::fabs(a[i] - b[i]));
                std::printf("      %2d: %d files, difference %.3g\n", n, (int)had.size(), d); worst += d > 1e-4f || had.empty() || peak(a, 0, 4) < 0.05f;
            }
            check(worst == 0, "a starter sound from the host sounds as it does from its folder", worst);
        }
        int looped = 0, zones = 0, steady = 0;
        for (int n = 1; n <= 12; ++n)
        {
            Sound* s = loadSound(n);
            std::printf("      %2d: ", n);
            for (const Entry& e : s->zones) { ++zones; looped += e.loopEnd > 0; std::printf(" %d(%.2f-%.2f of %.2fs r%.2f)", e.zone->root, e.loopStart / e.zone->rate, e.loopEnd / e.zone->rate, e.zone->frames / e.zone->rate, e.match); }
            // Held for 8 s with Auto: from 3 s on, the level has to stay put
            r.set(pSound, (float)n); r.set(pLoop, kLoopAuto); r.p.prepare(SR, 256);
            float worst = 1e9f;
            for (const Entry& e : s->zones)
            {
                const Buf o = r.play({{0, 0x90, e.zone->root, 100}}, 8.0); float lo = 9, hi = 0;
                for (double t = 3; t < 7.9; t += 0.1) { double p2 = 0; for (size_t i = (size_t)(t * SR); i < (size_t)((t + 0.1) * SR); ++i) p2 += o[i] * o[i]; const float v = (float)std::sqrt(p2 / (0.1 * SR)); lo = std::min(lo, v); hi = std::max(hi, v); }
                // ...as far as the recording itself does inside its loop
                const Zone& z = *e.zone; const int w = (int)(0.1 * z.rate); double a = 1e18, b = 0;
                for (double at = e.loopStart; at + w <= e.loopEnd; at += w / 8) { double p2 = 0; for (int i = 0; i < w; ++i) { const double x = z.at(0, 0)[(size_t)at + i]; p2 += x * x; } a = std::min(a, p2); b = std::max(b, p2); }
                worst = std::min(worst, lo / hi / (float)(b > 0 ? std::sqrt(a / b) : 1.0));
            }
            std::printf("\n"); check(worst > 0.7f, "    a held note is as steady as its recording", worst); steady += worst > 0.7f; delete s;
        }
        check(zones == 53 && looped == zones && steady == 12, "all 53 starter samples load, each with a loop", zones);
        r.set(pLoop, kLoopOff); r.set(pSound, 7); std::this_thread::sleep_for(std::chrono::milliseconds(400));
        check(peak(r.play({{0, 0x90, 60, 100}}, 0.3), 0, 0.3) > 0.1, "turning Sound loads another folder in the background");
        r.set(pSound, 30); std::this_thread::sleep_for(std::chrono::milliseconds(200));
        check(peak(r.play({{0.1, 0x90, 60, 100}}, 0.3), 0.1, 0.3) == 0, "an empty number is silent");
    }
    {   // Loading while playing (the thread sanitizer's turn)
        Rig r; std::atomic<bool> stop{false}; const Buf a = sine(261.6, 0.3), b = sine(440, 0.3);
        std::thread t([&] { for (int i = 0; !stop.load(); ++i) { r.give(48 + i % 3 * 12, i & 1 ? a : b); r.loopAt(60, 0.2f, 0.6f); if (i % 7 == 0) r.clear(48); } });
        std::vector<Ev> ev; for (int i = 0; i < 200; ++i) ev.push_back({i * 0.02, 0x90, 40 + i % 40, 100});
        const Buf o = r.play(ev, 4.0); stop.store(true); t.join(); bool ok = true; for (float v : o) ok = ok && std::isfinite(v);
        check(ok, "samples arriving while notes play");
    }
    std::printf("\n%s: %d failure(s)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures != 0;
}
