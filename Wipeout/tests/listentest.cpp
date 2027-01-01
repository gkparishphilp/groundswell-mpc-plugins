// Does Wipeout cut on the grid, and cleanly? A drum loop with a bassline, transport playing, checked sample by sample.
//
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/listentest.cpp -o tests/build/listentest && tests/build/listentest [out.wav]
//   (run from plugins/Wipeout)
#include <cstdlib>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <chrono>
#include <algorithm>
#include <functional>

struct EventLog { long long sample; int type; double sliceBeats; bool half, roll, hold; };
struct RepLog   { long long sample; int index; bool rev; double len; };
static std::vector<EventLog> g_events;
static std::vector<RepLog>   g_reps;
static long long g_now = 0;          // sample at the start of the current block
#define WIPEOUT_EVENT_HOOK(off, type, sb, half, roll, hold) g_events.push_back({g_now + (off), (type), (sb), (half), (roll), (hold)})
#define WIPEOUT_REP_HOOK(off, idx, rev, len) g_reps.push_back({g_now + (off), (idx), (rev), (len)})

#define private public
#define protected public
#include "../src/Wipeout.cpp"
#undef private
#undef protected

// A program's number, by its name with or without the group in front: the order of bank.txt may change.
template <class P> static int programNamed(const P& p, const std::string& n)
{
    for (size_t i = 0; i < p.programs_.size(); ++i)
    {
        const std::string s = p.programs_[i].name;
        if (s == n || (s.size() > n.size() && s.compare(s.size() - n.size() - 1, std::string::npos, " " + n) == 0)) return (int)i;
    }
    std::printf("FAIL  no program called %s\n", n.c_str());
    std::exit(1);
}

static const double SR = 44100.0;
static const double BPM = 120.0;
static const double SPB = SR * 60.0 / BPM;     // 22050 samples per beat
static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++failures; }

static void writeWav(const char* path, const std::vector<float>& l, const std::vector<float>& r)
{
    FILE* f = std::fopen(path, "wb"); if (!f) return;
    const uint32_t n = (uint32_t)l.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32((uint32_t)SR); u32((uint32_t)SR * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        int16_t a = (int16_t)std::lround(std::fmax(-1.0, std::fmin(1.0, l[i])) * 32767.0);
        int16_t b = (int16_t)std::lround(std::fmax(-1.0, std::fmin(1.0, r[i])) * 32767.0);
        std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f);
    }
    std::fclose(f);
}

// Normalised correlation of a[i0..i0+n) with b at j0 (b index = j0 + k, or j0 - k when reversed).
static double corr(const std::vector<float>& a, long long i0, const std::vector<float>& b, long long j0, int n, bool reversed = false)
{
    double ab = 0, aa = 0, bb = 0;
    for (int k = 0; k < n; ++k)
    {
        const double x = a[(size_t)(i0 + k)], y = b[(size_t)(reversed ? j0 - k : j0 + k)];
        ab += x * y; aa += x * x; bb += y * y;
    }
    return (aa > 0 && bb > 0) ? ab / std::sqrt(aa * bb) : 0.0;
}
static double rms(const std::vector<float>& a, long long i0, long long n)
{
    double s = 0; for (long long k = 0; k < n; ++k) s += (double)a[(size_t)(i0 + k)] * a[(size_t)(i0 + k)];
    return n > 0 ? std::sqrt(s / (double)n) : 0.0;
}

static double maxAbsDiffAfter(const std::vector<float>& a, const std::vector<float>& b, long long from, long long to)
{
    double m = 0.0; for (long long i = from; i < to; ++i) m = std::fmax(m, std::fabs(a[(size_t)i] - b[(size_t)i]));
    return m;
}

// Wipeout parameters, plain values, in order.
//                               Out Chnc Slc Len Mix Rev Half Tape Gate Vary Roll Dcy Hold Grid Off Smth Pat
static void setAll(Wipeout& p, std::vector<float> v) { for (int i = 0; i < (int)v.size(); ++i) p.set(i, v[(size_t)i]); }

// A song as an older version saved it: its first n parameters, and from 1.1 the scenes. Hold was saved then.
static std::vector<uint8_t> songChunk(Wipeout& p, int n, bool scenes)
{
    std::vector<uint8_t> o;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back((uint8_t)(v >> (8 * i))); };
    auto f32 = [&](float f) { uint32_t v; std::memcpy(&v, &f, 4); u32(v); };
    for (char c : {'M', 'P', 'C', 'P'}) o.push_back((uint8_t)c);
    u32(2); u32((uint32_t)n);
    for (int i = 0; i < n; ++i)
    {
        const std::string& id = p.param(i).id;
        o.push_back((uint8_t)id.size()); for (char c : id) o.push_back((uint8_t)c);
        f32(p.get(i)); f32(p.getNormalised(i));
    }
    u32(scenes ? (uint32_t)(12 + kNumScenes * n * 4) : 0u);
    if (scenes)
    {
        for (char c : {'W', 'S', 'C', '1'}) o.push_back((uint8_t)c);
        u32((uint32_t)n); u32((uint32_t)p.scene_.load());
        for (int s = 0; s < kNumScenes; ++s) for (int i = 0; i < n; ++i) f32(p.scenes_[s][i].load());
    }
    return o;
}

int main(int argc, char** argv)
{
    const int bars = 16;
    const int total = (int)(bars * 4 * SPB);
    const double step = SPB / 4.0;
    std::vector<float> in((size_t)total, 0.0f);
    unsigned rs = 7; auto rnd = [&]() { rs = rs * 1664525u + 1013904223u; return (float)(rs >> 8) / 16777216.0f * 2.0f - 1.0f; };

    // Drum loop at 120 BPM: kick on 1, the "and" of 2, and 3; snare on 2 and 4; hats on 16ths with accents.
    for (int b = 0; b < bars; ++b)
        for (int k = 0; k < 16; ++k)
        {
            const long long t0 = (long long)((b * 16 + k) * step);
            const bool kick = (k == 0 || k == 6 || k == 8), snare = (k == 4 || k == 12);
            if (kick)
            {
                double ph = 0.0;
                for (int i = 0; i < (int)(0.3 * SR) && t0 + i < total; ++i)
                {
                    const double t = i / SR, hz = 50.0 + 120.0 * std::exp(-t * 30.0);
                    ph += hz / SR;
                    in[(size_t)(t0 + i)] += (float)(0.7 * std::sin(6.2831853 * ph) * std::exp(-t * 10.0));
                }
            }
            const double hatLen = snare ? 0.18 : 0.03;
            for (int i = 0; i < (int)(hatLen * SR) && t0 + i < total; ++i)
            {
                const double t = i / SR;
                float v = rnd() * (float)std::exp(-t * (snare ? 20.0 : 120.0)) * (snare ? 0.4f : (k % 4 == 2 ? 0.14f : 0.07f));
                if (snare) v += (float)(0.25 * std::sin(6.2831853 * 185.0 * t) * std::exp(-t * 28.0));
                in[(size_t)(t0 + i)] += v;
            }
        }
    // A saw bassline (A, A, C, G per bar) so repeats, reverses and slow-downs have pitch to hear.
    {
        const int notes[4] = {45, 45, 48, 43};
        double ph = 0.0, lp = 0.0;
        for (int i = 0; i < total; ++i)
        {
            const int beatIdx = (int)(i / SPB);
            const double hz = 440.0 * std::pow(2.0, (notes[beatIdx % 4] - 69) / 12.0);
            ph += hz / SR; ph -= std::floor(ph);
            const double inBeat = std::fmod(i / SPB, 1.0);
            const double env = std::fmin(1.0, std::fmin(inBeat * SPB / 200.0, (1.0 - inBeat) * SPB / 200.0)) * std::exp(-inBeat * 2.0);
            lp += 0.15 * ((2.0 * ph - 1.0) - lp);
            in[(size_t)i] += (float)(0.18 * lp * env);
        }
    }
    float inPk = 0.0f; for (float v : in) inPk = std::fmax(inPk, std::fabs(v));
    for (float& v : in) v *= 0.5f / inPk;                 // peak -6 dBFS

    // A plain sine for the click and pitch checks.
    std::vector<float> sine((size_t)total);
    for (int i = 0; i < total; ++i) sine[(size_t)i] = (float)(0.5 * std::sin(6.2831853 * 330.0 * i / SR));

    using BlockFn = std::function<void(Wipeout&, long long)>;
    using PpqFn = std::function<double(long long)>;
    auto render = [&](Wipeout& p, const std::vector<float>& src, int block, bool playing,
                      std::vector<float>& oL, std::vector<float>& oR, BlockFn perBlock = nullptr, PpqFn ppqAt = nullptr)
    {
        g_events.clear(); g_reps.clear();
        const int len = (int)src.size();
        oL.assign(src.size(), 0.0f); oR.assign(src.size(), 0.0f);
        std::vector<float> l(block), r(block);
        for (int pos = 0; pos < len; pos += block)
        {
            const int n = std::min(block, len - pos);
            if (perBlock) perBlock(p, pos);
            for (int i = 0; i < n; ++i) l[i] = r[i] = src[(size_t)(pos + i)];
            const float* ins[2] = {l.data(), r.data()};
            float* outs[2] = {l.data(), r.data()};
            mpc::ProcessContext ctx;
            ctx.inputs = ins; ctx.outputs = outs; ctx.numInputs = 2; ctx.numOutputs = 2; ctx.numFrames = n;
            ctx.sampleRate = SR;
            ctx.transport.valid = ctx.transport.tempoValid = true;
            ctx.transport.ppqValid = playing; ctx.transport.playing = playing; ctx.transport.bpm = BPM;
            ctx.transport.ppqPos = playing ? (ppqAt ? ppqAt(pos) : pos / SPB) : 0.0;
            ctx.transport.timeSigNumerator = 4; ctx.transport.timeSigDenominator = 4;
            g_now = pos;
            p.process(ctx);
            for (int i = 0; i < n; ++i) { oL[(size_t)(pos + i)] = l[i]; oR[(size_t)(pos + i)] = r[i]; }
        }
    };
    auto fresh = [&](Wipeout& p, std::vector<float> v) { p.prepare(SR, 512); setAll(p, v); p.reset(); };
    std::vector<float> oL, oR;
    const int F = (int)(0.003 * SR);           // default Smooth: 3 ms

    // ---- 1. Repeats land on the grid and repeat the slice ----
    {
        Wipeout p;
        //        Out Chnc Slc Len Mix Rev Half Tape Gate Vary Roll Dcy Hold Grid Off Smth Pat
        fresh(p, {0,  100, 4,  1,  100, 0,  0,   0,   0,   0,   0,   0,  0,   2,   12, 3,   0});
        render(p, in, 128, true, oL, oR);
        int onGrid = 0; double worstCorr = 1.0; int repsOnGrid = 0, reps = 0;
        const double S = 0.25 * SPB;            // 1/16 = 5512.5 samples
        for (const EventLog& e : g_events)
        {
            const double want = std::round(e.sample / (4 * SPB) - 0.75) * 4 * SPB + 3 * SPB;   // beat 4 of a bar
            if (std::fabs(e.sample - want) <= 1.0 && e.type == kTypeRepeat) ++onGrid;
            for (int k = 1; k < 4; ++k)
            {
                const long long rs0 = e.sample + (long long)std::ceil(k * S);
                for (const RepLog& r : g_reps) if (r.index == k && std::llabs(r.sample - rs0) <= 1) { ++repsOnGrid; break; }
                ++reps;
                // the repeat's middle should be the captured slice's middle
                worstCorr = std::fmin(worstCorr, corr(oL, rs0 + F + 4, in, e.sample + F + 4, (int)(S - 2 * F - 8)));
            }
        }
        std::printf("grid 1 bar, offset beat 4, 1/16 x 4: %zu events, %d on beat 4 (+/-1 sample), %d/%d repeats on the 1/16 grid, worst repeat-vs-slice correlation %.4f\n",
                    g_events.size(), onGrid, repsOnGrid, reps, worstCorr);
        check((int)g_events.size() == bars && onGrid == bars, "one event per bar, exactly on beat 4");
        check(repsOnGrid == reps, "every repeat starts on the 1/16 grid");
        check(worstCorr > 0.98, "repeats replay the captured slice");
        // the dry signal is untouched outside events (beats 1-3 of each bar)
        double maxDiff = 0.0;
        for (int b = 0; b < bars; ++b)
            for (long long i = (long long)(b * 4 * SPB) + F; i < (long long)((b * 4 + 3) * SPB) - 1; ++i)
                maxDiff = std::fmax(maxDiff, std::fabs(oL[(size_t)i] - in[(size_t)i]));
        std::printf("outside events, max |out - in| = %.2e\n", maxDiff);
        check(maxDiff < 1e-6, "dry signal passes untouched between events");
    }

    // ---- 2. Reverse ----
    {
        Wipeout p;
        fresh(p, {0, 100, 2, 2, 100, 100, 0, 0, 0, 0, 0, 0, 0, 2, 8, 3, 0});   // 1/8 slices over a half note from beat 3
        render(p, in, 128, true, oL, oR);
        const double S = 0.5 * SPB;
        int revCount = 0, revTotal = 0; double worst = 1.0;
        for (const EventLog& e : g_events)
            for (int k = 1; k < 4; ++k)
            {
                const long long rs0 = e.sample + (long long)std::ceil(k * S);
                for (const RepLog& r : g_reps) if (r.index == k && std::llabs(r.sample - rs0) <= 1) { ++revTotal; if (r.rev) ++revCount; break; }
                // reversed: out[rs0 + j] ~ in[start + S - 1 - j]
                worst = std::fmin(worst, corr(oL, rs0 + F + 4, in, e.sample + (long long)S - 1 - F - 4, (int)(S - 2 * F - 8), true));
            }
        std::printf("reverse 100%%: %d/%d repeats reversed, worst reversed correlation %.4f\n", revCount, revTotal, worst);
        check(revTotal > 0 && revCount == revTotal, "Reverse 100%: every repeat after the first is reversed");
        check(worst > 0.98, "reversed repeats are the slice played backwards");
    }

    // ---- 3. Half speed ----
    {
        Wipeout p;
        fresh(p, {0, 100, 2, 2, 100, 0, 100, 0, 0, 0, 0, 0, 0, 2, 8, 3, 0});
        render(p, in, 128, true, oL, oR);
        const double S = 0.5 * SPB;
        int halves = 0; double worst = 1.0;
        for (const EventLog& e : g_events)
        {
            if (e.half) ++halves;
            for (int k = 1; k < 4; ++k)
            {
                const long long rs0 = e.sample + (long long)std::ceil(k * S);
                // out[rs0 + j] ~ in[start + j/2]: compare against a 2x-stretched copy of the slice
                std::vector<float> st((size_t)S);
                for (int j = 0; j < (int)S; ++j) { const double x = j * 0.5; const int i0 = (int)x; const float fr = (float)(x - i0);
                    st[(size_t)j] = in[(size_t)(e.sample + i0)] + (in[(size_t)(e.sample + i0 + 1)] - in[(size_t)(e.sample + i0)]) * fr; }
                worst = std::fmin(worst, corr(oL, rs0 + F + 4, st, F + 4, (int)(S - 2 * F - 8)));
            }
        }
        std::printf("half speed 100%%: %d/%zu events at half speed, worst correlation with the slice stretched 2x %.4f\n", halves, g_events.size(), worst);
        check(halves == (int)g_events.size() && worst > 0.98, "Half Speed plays half the slice an octave down, on the same grid");
    }

    // ---- 4. Tape stop: pitch sinks, then silence, then the dry track is back on the next beat ----
    {
        Wipeout p;
        fresh(p, {0, 100, 4, 2, 100, 0, 0, 100, 0, 0, 0, 0, 0, 2, 8, 3, 0});   // half-note tape stop from beat 3
        render(p, sine, 128, true, oL, oR);
        const long long L = (long long)(2 * SPB);
        auto zcrHz = [&](long long a, long long n) { int z = 0; for (long long i = a + 1; i < a + n; ++i) if ((oL[(size_t)i - 1] < 0) != (oL[(size_t)i] < 0)) ++z; return z * 0.5 * SR / (double)n; };
        bool allTape = true; double worstMid = 0, worstEnd = 0, worstBack = 0;
        for (const EventLog& e : g_events)
        {
            if (e.type != kTypeTape) allTape = false;
            const double startHz = zcrHz(e.sample + 200, 2205);
            const double midHz = zcrHz(e.sample + L / 2 - 1102, 2205);    // speed 0.5 here
            worstMid = std::fmax(worstMid, std::fabs(midHz / 165.0 - 1.0));
            (void)startHz;
            worstEnd = std::fmax(worstEnd, rms(oL, e.sample + L - L / 25, L / 25) / rms(sine, e.sample, L));
            const long long after = e.sample + L + 2 * F;
            if (after + 2000 < total) worstBack = std::fmax(worstBack, (double)std::fabs(corr(oL, after, sine, after, 2000) - 1.0));
        }
        std::printf("tape stop: %zu events, pitch at mid-stop off from 165 Hz by %.1f%% at worst, last 4%% at %.1f dB, dry back after (corr err %.1e)\n",
                    g_events.size(), worstMid * 100.0, 20.0 * std::log10(worstEnd + 1e-9), worstBack);
        check(allTape && !g_events.empty(), "Tape Stop 100%: every event is a tape stop");
        check(worstMid < 0.06, "tape stop: half speed (an octave down) halfway through");
        check(worstEnd < 0.1, "tape stop: stopped (below -20 dB) at the end");
        check(worstBack < 1e-4, "tape stop: the dry track is back after the event");
    }

    // ---- 5. Gate rolls ----
    {
        Wipeout p;
        fresh(p, {0, 100, 4, 1, 100, 0, 0, 0, 100, 0, 0, 0, 0, 2, 12, 3, 0});
        render(p, in, 128, true, oL, oR);
        const double S = 0.25 * SPB;
        double worstOff = 0, worstOn = 1;
        for (const EventLog& e : g_events)
            for (int k = 0; k < 4; ++k)
            {
                const long long a = e.sample + (long long)std::ceil(k * S);
                worstOn = std::fmin(worstOn, corr(oL, a + F + 4, in, a + F + 4, (int)(S / 2 - 2 * F - 8)));
                worstOff = std::fmax(worstOff, rms(oL, a + (long long)(S / 2) + F + 2, (long long)(S / 2) - 2 * F - 4));
            }
        std::printf("gate 100%%: on-halves correlate with the dry %.4f at worst, off-halves at %.1f dBFS at worst\n", worstOn, 20 * std::log10(worstOff + 1e-12));
        check(worstOn > 0.999 && worstOff < 1e-5, "Gate: dry on the first half of each 1/16, silent on the second");
    }

    // ---- 6. Roll: 1/8 then 1/16 then 1/32 across a one-bar event ----
    {
        Wipeout p;
        fresh(p, {0, 100, 2, 3, 100, 0, 0, 0, 0, 0, 100, 0, 0, 3, 0, 3, 0});   // grid 2 bars, 1-bar events, 1/8 slices
        render(p, in, 128, true, oL, oR);
        int ok = 0, n = 0;
        for (const RepLog& r : g_reps)
        {
            const EventLog* e = nullptr;
            for (const EventLog& ev : g_events) if (r.sample >= ev.sample && r.sample < ev.sample + (long long)(4 * SPB)) e = &ev;
            if (!e) continue;
            const double beat = (r.sample - e->sample) / SPB;
            const double want = (beat < 4.0 / 3.0 - 0.01 ? 0.5 : beat < 8.0 / 3.0 - 0.01 ? 0.25 : 0.125) * SPB;
            ++n; if (std::fabs(r.len - want) < 1.0) ++ok;
            // and still on the 1/32 grid
            const double g = (r.sample - e->sample) / (0.125 * SPB);
            if (std::fabs(g - std::round(g)) * 0.125 * SPB > 1.01) --ok;
        }
        std::printf("roll: %d/%d repeats have the right length (1/8 -> 1/16 -> 1/32) and sit on the grid\n", ok, n);
        check(n > 0 && ok == n, "Roll halves the slice each third of the event");
    }

    // ---- 7. Clicks: a sine through everything at once ----
    double maxDin = 0.0;
    for (int i = 1; i < total; ++i) maxDin = std::fmax(maxDin, std::fabs(sine[(size_t)i] - sine[(size_t)i - 1]));
    {
        Wipeout p;
        fresh(p, {0, 80, 4, 1, 100, 50, 30, 20, 25, 60, 40, 20, 0, 0, 0, 3, 0});
        render(p, sine, 128, true, oL, oR);
        double maxD = 0.0; int over = 0;
        for (int i = 1; i < total; ++i) { const double d = std::fabs(oL[(size_t)i] - oL[(size_t)i - 1]); maxD = std::fmax(maxD, d); if (d > 2.0 * maxDin) ++over; }
        int types[3] = {0, 0, 0}; for (const EventLog& e : g_events) ++types[e.type];
        // control: the same slices cut hard (no fades) would jump by this much
        double hard = 0.0;
        for (const EventLog& e : g_events)
            for (int k = 1; k < 4 && e.type == kTypeRepeat; ++k)
            {
                const long long a = e.sample + (long long)std::ceil(k * e.sliceBeats * SPB);
                if (a < total) hard = std::fmax(hard, std::fabs(sine[(size_t)e.sample] - sine[(size_t)a - 1]));
            }
        std::printf("clicks: %zu events (%d repeat, %d tape, %d gate), max step %.4f vs the sine's own %.4f (%.2fx); a hard cut would step up to %.3f\n",
                    g_events.size(), types[0], types[1], types[2], maxD, maxDin, maxD / maxDin, hard);
        check(types[0] > 10 && types[1] > 0 && types[2] > 0, "click test exercised repeats, tape stops and gates");
        check(over == 0, "no sample step larger than 2x the sine's own: slice and event edges are faded");
    }
    {
        Wipeout p;   // the same with Hold toggled every 3/4 beat on top (overlapping events, slot hand-over)
        fresh(p, {0, 80, 5, 0, 100, 50, 30, 20, 25, 60, 40, 0, 0, 0, 0, 3, 0});
        render(p, sine, 64, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(kHold, std::fmod(pos / SPB, 1.5) < 0.75 ? 1.0f : 0.0f); });
        double maxD = 0.0;
        for (int i = 1; i < total; ++i) maxD = std::fmax(maxD, std::fabs(oL[(size_t)i] - oL[(size_t)i - 1]));
        std::printf("clicks with Hold toggling: max step %.4f (%.2fx the sine's own)\n", maxD, maxD / maxDin);
        check(maxD <= 2.0 * maxDin, "no clicks when Hold interrupts events");
    }

    // ---- 8. Hold: starts on the next slice boundary, stops when released ----
    {
        Wipeout p;
        fresh(p, {0, 0, 4, 1, 100, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 3, 0});
        const long long onAt = 128 * 700, offAt = 128 * 1100;    // beat 4.063 and 6.385
        render(p, in, 128, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(kHold, (pos >= onAt && pos < offAt) ? 1.0f : 0.0f); });
        const long long want = (long long)std::ceil(4.25 * SPB);
        const bool started = g_events.size() == 1 && g_events[0].hold && std::llabs(g_events[0].sample - want) <= 1;
        const double back = maxAbsDiffAfter(oL, in, offAt + F + 2, total);
        std::printf("hold: switched on at beat %.3f, started at beat %.4f; after release max |out - in| = %.2e\n",
                    onAt / SPB, g_events.empty() ? -1.0 : g_events[0].sample / SPB, back);
        check(started, "Hold starts a repeat on the next 1/16");
        check(back < 1e-6, "Hold off returns to the dry track");
    }

    // ---- 9. Pattern lock replays the last bar ----
    {
        Wipeout p;
        fresh(p, {0, 50, 4, 0, 100, 30, 20, 15, 15, 40, 20, 0, 0, 0, 0, 3, 0});
        const long long lockAt = (long long)(4.5 * 4 * SPB) / 128 * 128;   // in the middle of bar 5 (index 4)
        render(p, in, 128, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(kPattern, pos >= lockAt ? 1.0f : 0.0f); });
        auto barSig = [&](int bar) {
            std::string s;
            for (const EventLog& e : g_events)
            {
                const long long a = (long long)(bar * 4 * SPB), b = (long long)((bar + 1) * 4 * SPB);
                if (e.sample >= a && e.sample < b) { char buf[64]; std::snprintf(buf, sizeof buf, "%lld:%d:%.3f:%d%d|", e.sample - a, e.type, e.sliceBeats, e.half, e.roll); s += buf; }
            }
            return s;
        };
        const std::string ref = barSig(4);
        int same = 0; for (int b = 5; b < bars; ++b) if (barSig(b) == ref) ++same;
        int differ = 0; for (int b = 1; b < 4; ++b) if (barSig(b) != barSig(b - 1)) ++differ;
        std::printf("pattern: free bars differ from each other %d/3 times; after locking, %d/%d bars repeat bar 5 (%s)\n", differ, same, bars - 5, ref.c_str());
        check(!ref.empty() && same == bars - 5, "Pattern 1 Bar replays the last bar's dice exactly");
        check(differ >= 2, "Pattern Free gives a new pattern each bar");
    }

    // ---- 9b. Pattern 8 Bars replays all eight ----
    {
        Wipeout p;
        fresh(p, {0, 50, 4, 0, 100, 30, 20, 15, 15, 40, 20, 0, 0, 0, 0, 3, 0});
        const long long lockAt = (long long)(7.5 * 4 * SPB) / 128 * 128;   // during bar 8
        render(p, in, 128, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(kPattern, pos >= lockAt ? 4.0f : 0.0f); });
        auto barSig = [&](int bar) {
            std::string s;
            for (const EventLog& e : g_events)
            {
                const long long a = (long long)(bar * 4 * SPB), b = (long long)((bar + 1) * 4 * SPB);
                if (e.sample >= a && e.sample < b) { char buf[64]; std::snprintf(buf, sizeof buf, "%lld:%d:%.3f:%d%d|", e.sample - a, e.type, e.sliceBeats, e.half, e.roll); s += buf; }
            }
            return s;
        };
        int same = 0, nonEmpty = 0;
        for (int b = 0; b < 8; ++b) { if (barSig(b + 8) == barSig(b)) ++same; if (!barSig(b).empty()) ++nonEmpty; }
        std::printf("pattern 8 bars: bars 9-16 repeat bars 1-8 in %d/8 bars (%d of them have events)\n", same, nonEmpty);
        check(same == 8 && nonEmpty >= 6, "Pattern 8 Bars replays the last eight bars' dice exactly");
    }

    // ---- 10. Transport stopped: free clock that restarts on the first hit ----
    {
        Wipeout p;
        fresh(p, {0, 100, 4, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0});   // every beat
        const long long hitAt = 51234;                                           // not on any grid
        std::vector<float> late((size_t)total, 0.0f);
        for (long long i = hitAt; i < total; ++i) late[(size_t)i] = in[(size_t)(i - hitAt)];
        render(p, late, 128, false, oL, oR);
        int onClock = 0, after = 0;
        for (const EventLog& e : g_events)
        {
            if (e.sample < hitAt - 2) continue;
            ++after;
            const double b = (e.sample - hitAt) / SPB;
            if (std::fabs(b - std::round(b)) * SPB < 0.003 * SR) ++onClock;
        }
        std::printf("stopped: %d events after the first hit, %d on beats counted from that hit (within 3 ms)\n", after, onClock);
        check(after > 20 && onClock == after, "transport stopped: the grid starts on the first hit, at the host tempo");
    }

    // ---- 11. A loop jump in the transport resyncs to the new position ----
    {
        Wipeout p;
        fresh(p, {0, 100, 4, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 3, 0});   // every half note
        const long long loopLen = (long long)(3.25 * SPB) / 128 * 128;          // the sequence loops at an odd place
        render(p, in, 128, true, oL, oR, nullptr, [&](long long pos) { return (pos % loopLen) / SPB; });
        int ok = 0;
        for (const EventLog& e : g_events)
        {
            const double b = (e.sample % loopLen) / SPB;
            if (std::fabs(b / 2.0 - std::round(b / 2.0)) * 2.0 * SPB <= 1.0) ++ok;
        }
        std::printf("loop jump every %.3f beats: %d/%zu events on the half-note grid of the song position\n", loopLen / SPB, ok, g_events.size());
        check(!g_events.empty() && ok == (int)g_events.size(), "events follow the song position through loop jumps");
    }

    // ---- 12. Transitions: an 8-bar grid, a 2-bar roll into the next phrase (the "Transitions" program) ----
    {
        Wipeout p; p.prepare(SR, 512); const int transitions = programNamed(p, "Transitions"); setAll(p, p.programs_[(size_t)transitions].plainValues); p.reset();
        render(p, in, 128, true, oL, oR);
        const bool placed = g_events.size() == 2 && std::llabs(g_events[0].sample - (long long)(24 * SPB)) <= 1
                            && std::llabs(g_events[1].sample - (long long)(56 * SPB)) <= 1;
        int ok = 0, n = 0;
        for (const RepLog& r : g_reps)
        {
            if (r.sample < (long long)(24 * SPB) || r.sample >= (long long)(32 * SPB)) continue;
            const double beat = (r.sample - 24 * SPB) / SPB;
            const double want = (beat < 8.0 / 3.0 - 0.01 ? 0.5 : beat < 16.0 / 3.0 - 0.01 ? 0.25 : 0.125) * SPB;
            ++n; if (std::fabs(r.len - want) < 1.0) ++ok;
        }
        const double back = maxAbsDiffAfter(oL, in, (long long)(32 * SPB) + F + 2, (long long)(56 * SPB) - 1);
        std::printf("transitions (program \"%s\"): events at beats %.3f and %.3f (want 24 and 56); %d/%d repeats 1/8 -> 1/16 -> 1/32; dry between: max |out - in| %.1e\n",
                    p.programs_[(size_t)transitions].name.c_str(), g_events.empty() ? -1.0 : g_events[0].sample / SPB,
                    g_events.size() < 2 ? -1.0 : g_events[1].sample / SPB, ok, n, back);
        check(placed, "Grid 8 Bars + Offset 7.1.1: a 2-bar event on the last two bars of each 8");
        check(n > 20 && ok == n, "a 2-bar roll: 1/8 for its first third, then 1/16, then 1/32");
        check(back < 1e-6, "the dry track is untouched for the rest of the phrase");
    }

    // ---- 13. A 4-bar tape stop (Length 4 Bars) still slows evenly and stops ----
    {
        Wipeout p;
        fresh(p, {0, 100, 4, 5, 100, 0, 0, 100, 0, 0, 0, 0, 0, 5, 64, 3, 0});   // from bar 5, every 8 bars
        render(p, sine, 128, true, oL, oR);
        const long long L = (long long)(16 * SPB), s0 = g_events.empty() ? 0 : g_events[0].sample;
        auto zcrHz = [&](long long a, long long n) { int z = 0; for (long long i = a + 1; i < a + n; ++i) if ((oL[(size_t)i - 1] < 0) != (oL[(size_t)i] < 0)) ++z; return z * 0.5 * SR / (double)n; };
        const double q1 = zcrHz(s0 + L / 4 - 2205, 4410), mid = zcrHz(s0 + L / 2 - 2205, 4410);
        const double endLevel = rms(oL, s0 + L - L / 25, L / 25) / rms(sine, s0, L);
        const double back = maxAbsDiffAfter(oL, sine, s0 + L + F + 2, std::min<long long>(total, s0 + L + (long long)SPB));
        std::printf("4-bar tape stop at beat %.3f: %.0f Hz a quarter in (want 248), %.0f Hz halfway (want 165), last 4%% at %.1f dB, dry after %.1e\n",
                    s0 / SPB, q1, mid, 20.0 * std::log10(endLevel + 1e-9), back);
        check(g_events.size() == 2 && std::llabs(s0 - (long long)(16 * SPB)) <= 1, "Length 4 Bars: the tape stop starts on bar 5");
        check(std::fabs(q1 / 247.5 - 1.0) < 0.06 && std::fabs(mid / 165.0 - 1.0) < 0.06, "the 4-bar stop slows evenly (3/4 speed, then 1/2)");
        check(endLevel < 0.1 && back < 1e-6, "it ends stopped, and the track is back afterwards");
    }

    // ---- 14. Scenes A-D ----
    {
        Wipeout p; p.prepare(SR, 512); p.reset();
        auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
        const bool freshA = p.getInt(kScene) == 0 && near(p.get(kChance), 50) && p.getInt(kLength) == 1;
        p.set(kChance, 80.0f);                                   // edit scene A
        p.set(kScene, 1.0f);                                     // Bar Fills B: Length 1/2, Roll 50, Offset 8
        const bool recallB = near(p.get(kChance), 50) && p.getInt(kLength) == 2 && near(p.get(kRoll), 50) && p.getInt(kOffset) == 8;
        p.set(kRoll, 70.0f);                                     // edit scene B
        p.set(kScene, 0.0f);
        const bool backA = near(p.get(kChance), 80) && p.getInt(kLength) == 1 && near(p.get(kRoll), 0);
        p.set(kScene, 1.0f);
        const bool keptB = near(p.get(kRoll), 70);
        p.set(kOutput, -6.0f); p.set(kSmooth, 8.0f); p.set(kHold, 1.0f); p.set(kScene, 2.0f);
        const bool outside = near(p.get(kOutput), -6) && near(p.get(kSmooth), 8) && p.getBool(kHold);
        p.set(kHold, 0.0f);
        std::printf("scenes: fresh = Bar Fills A %d, B recalled %d, back to edited A %d, B kept its edit %d, Output/Smooth/Hold untouched %d\n",
                    freshA, recallB, backA, keptB, outside);
        check(freshA && recallB && backA && keptB && outside, "scenes: switching recalls, edits stay with their scene, Output/Smooth/Hold stay put");

        // saved with the project: the scene in play and all four scenes
        const std::vector<uint8_t> st = p.internalSaveState();
        Wipeout q; q.prepare(SR, 512); q.reset();
        q.internalLoadState(st.data(), st.size());
        bool same = q.getInt(kScene) == 2;
        for (int i = 0; i < kNumParams; ++i) same = same && near(q.get(i), p.get(i));
        for (int sc = 0; sc < kNumScenes; ++sc) for (int i : kSceneParams) same = same && near(q.scenes_[sc][i].load(), p.scenes_[sc][i].load());
        q.set(kScene, 1.0f);
        same = same && near(q.get(kRoll), 70);
        // and loading into an instance that sits on another scene does not leave that scene's values behind
        Wipeout r; r.prepare(SR, 512); r.reset(); r.set(kScene, 3.0f);
        r.internalLoadState(st.data(), st.size());
        bool same2 = r.getInt(kScene) == 2;
        for (int i = 0; i < kNumParams; ++i) same2 = same2 && near(r.get(i), p.get(i));
        check(same && same2, "scenes: saved and restored with the project, the scene in play too");

        // a 1.0 project (no Scene parameter, no scene data) loads as before
        std::vector<uint8_t> old = songChunk(p, 17, false);
        Wipeout o; o.prepare(SR, 512); o.reset();
        const bool oldOk = o.internalLoadState(old.data(), old.size()) && o.getInt(kScene) == 0 && near(o.get(kChance), p.get(kChance))
                           && near(o.scenes_[0][kChance].load(), p.getNormalised(kChance));
        check(oldOk, "scenes: a 1.0 project loads into scene A");

        // programs bring four scenes and start on A
        p.setProgram(programNamed(p, "Transitions"));
        const bool progA = p.getInt(kScene) == 0 && p.getInt(kOffset) == 96 && p.getInt(kLength) == 4 && near(p.get(kRoll), 100);
        p.set(kScene, 2.0f);
        const bool progC = near(p.get(kTape), 100) && near(p.get(kRoll), 0) && p.getInt(kLength) == 3 && p.getInt(kOffset) == 112;
        p.setProgram(0);
        const bool prog0 = p.getInt(kScene) == 0 && near(p.get(kChance), 50) && near(p.scenes_[3][kTape].load(), 1.0f);
        check(progA && progC && prog0, "scenes: a program loads its four scenes and starts on A");

        // in play: Bar Fills A for 4 bars, then D (a tape stop on beat 4.3 of every 4 bars)
        Wipeout a; a.prepare(SR, 512); a.reset();
        render(a, in, 128, true, oL, oR, [&](Wipeout& w, long long pos) { w.set(kScene, pos < (long long)(16 * SPB) ? 0.0f : 3.0f); });
        int aOk = 0, aN = 0, dOk = 0, dN = 0;
        for (const EventLog& e : g_events)
        {
            const double b = e.sample / SPB;
            if (b < 16.0) { ++aN; if (e.type == kTypeRepeat && std::fabs(std::fmod(b, 4.0) - 3.0) < 1e-3) ++aOk; }
            else          { ++dN; if (e.type == kTypeTape && std::fabs(std::fmod(b, 16.0) - 14.0) < 1e-3) ++dOk; }
        }
        std::printf("scenes in play: A %d/%d repeats on beat 4; D %d/%d tape stops on beat 4.3 of bar 4 (want 3)\n", aOk, aN, dOk, dN);
        check(aN > 0 && aOk == aN && dN == 3 && dOk == 3, "scenes: switching A -> D changes what plays from the next roll");

        // no clicks when scenes change mid-event (Glitch Storm: D changes Mix, Slice, Half, Roll)
        Wipeout c; c.prepare(SR, 512); c.setProgram(programNamed(c, "Glitch Storm")); c.reset();
        render(c, sine, 64, true, oL, oR, [&](Wipeout& w, long long pos) { w.set(kScene, (float)((pos / 9600) % 4)); });
        double maxD = 0.0;
        for (int i = 1; i < total; ++i) maxD = std::fmax(maxD, std::fabs(oL[(size_t)i] - oL[(size_t)i - 1]));
        std::printf("clicks with scenes switching every 9600 samples: max step %.4f (%.2fx the sine's own), %zu events\n", maxD, maxD / maxDin, g_events.size());
        check(maxD <= 2.0 * maxDin, "no clicks when scenes change mid-event");
    }

    // ==== 1.2 ====
    // A ramp as the input: every output sample says which sample of the song it is playing.
    std::vector<float> ramp((size_t)total);
    const double RK = 0.5 / total;
    for (int i = 0; i < total; ++i) ramp[(size_t)i] = (float)(0.25 + i * RK);
    auto posAt = [&](long long i) { return (oL[(size_t)i] - 0.25) / RK; };
    auto with = [&](Wipeout& p, std::vector<std::pair<int, float>> ch) {
        fresh(p, {0, 100, 4, 3, 100, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 3, 0});       // a bar long, every 2 bars, 1/16
        for (auto& c : ch) p.set(c.first, c.second);
        p.reset();
    };
    const double S16 = 0.25 * SPB;

    // ---- 15. Shuffle: whole slices of the last bar, on the grid, in another order ----
    {
        Wipeout p; with(p, {{kShuffle, 100}, {kOffset, 16}});                      // bars 2, 4, 6...
        render(p, ramp, 128, true, oL, oR);
        int ok = 0, n = 0, moved = 0, lags[17] = {};
        for (const EventLog& e : g_events)
            for (int k = 0; k < 16; ++k)
            {
                const long long a = e.sample + (long long)std::ceil(k * S16), m = a + (long long)(S16 / 2);
                const double lag = ((double)m - posAt(m)) / S16; const int l = (int)std::lround(lag);
                ++n; if (e.type == kTypeShuffle && l >= 1 && l <= 15 && std::fabs(lag - l) < 0.01) { ++ok; ++lags[l]; }
                if (l != 16) ++moved;
            }
        int kinds = 0; for (int l = 1; l < 16; ++l) if (lags[l]) ++kinds;
        std::printf("shuffle: %d/%d pieces are whole slices from the last bar, %d different places\n", ok, n, kinds);
        check(n >= 100 && ok == n && moved == n && kinds >= 8, "Shuffle plays whole slices of the last bar in a new order");
        render(p, in, 128, true, oL, oR);
        double diff = 0; for (const EventLog& e : g_events) diff += rms(oL, e.sample, (long long)(4 * SPB)) / rms(in, e.sample, (long long)(4 * SPB));
        std::printf("shuffle: average level %.2f of the dry track's\n", diff / (double)g_events.size());
        check(std::fabs(diff / (double)g_events.size() - 1.0) < 0.2, "Shuffle keeps the level of the track");
        Wipeout r; with(r, {{kShuffle, 100}, {kOffset, 16}, {kReverse, 100}});
        render(r, ramp, 128, true, oL, oR);
        int back = 0; n = 0;
        for (const EventLog& e : g_events) for (int k = 0; k < 16; ++k)
        { const long long m = e.sample + (long long)((k + 0.5) * S16); ++n; if (std::fabs((posAt(m + 300) - posAt(m - 300)) / 600.0 + 1.0) < 0.02) ++back; }
        check(n > 0 && back == n, "Shuffle with Reverse 100% plays its pieces backwards");
        Wipeout q; with(q, {{kShuffle, 100}, {kGrid, 2}});                         // from the very first beat
        render(q, in, 128, true, oL, oR);
        check(maxAbsDiffAfter(oL, in, 0, (long long)S16 - F - 2) < 1e-6 && rms(oL, 0, (long long)(4 * SPB)) > 0.5 * rms(in, 0, (long long)(4 * SPB)),
              "Shuffle on the song's first bar uses what there is, not silence");
    }

    // ---- 16. Scratch: around the last beat, in time, then the record thrown back ----
    {
        Wipeout p; with(p, {{kScratch, 100}, {kOffset, 16}});
        render(p, ramp, 128, true, oL, oR);
        int ok = 0, n = 0, spin = 0, spins = 0; double fwd = 0, bwd = 0;
        for (const EventLog& e : g_events)
        {
            const double B = e.sample - SPB;                                       // one beat ago
            for (long long i = e.sample + 2 * F; i < e.sample + (long long)(3 * SPB) - 2 * F; i += 50)
            {
                if (oL[(size_t)i] < 0.2499f + (float)(RK * (B - 2)) ) continue;    // inside a fade or a cut
                const double x = posAt(i) - B; ++n; if (x > -3 && x < 1.5 * S16 + 3) ++ok;
                const double v = posAt(i + 1) - posAt(i - 1); fwd = std::fmax(fwd, v / 2); bwd = std::fmin(bwd, v / 2);
            }
            ++spins; const long long m = e.sample + (long long)(3.25 * SPB);
            const double v = (posAt(m + 200) - posAt(m - 200)) / 400.0; if (v < -2.7 && v > -3.3) ++spin;
        }
        std::printf("scratch: %d/%d samples within 1.5 slices of the last beat's hit; fastest push %.1fx, pull %.1fx; %d/%d spin-backs\n", ok, n, fwd, bwd, spin, spins);
        check(n > 500 && ok >= n * 99 / 100, "Scratch rocks the last beat, a slice or so each way");
        check(fwd > 1.5 && bwd < -1.5, "Scratch goes both ways, faster than the record");
        check(spins > 0 && spin == spins, "Scratch of half a bar or more ends with a spin-back");
    }

    // ---- 17. Climb: each repeat a step higher or lower; the grid stays ----
    {
        auto zcrHz = [&](long long a, long long n) { int z = 0; for (long long i = a + 1; i < a + n; ++i) if ((oL[(size_t)i - 1] < 0) != (oL[(size_t)i] < 0)) ++z; return z * 0.5 * SR / (double)n; };
        double worst = 0; bool grid = true;
        for (float st : {2.0f, -2.0f, 7.0f})
        {
            Wipeout p; with(p, {{kClimb, st}, {kSlice, 2}});
            render(p, sine, 128, true, oL, oR);
            for (int k = 0; k < 8; ++k)
            {
                const double semis = std::fmax(-24.0, std::fmin(24.0, st * k)), want = 330.0 * std::pow(2.0, semis / 12.0);
                const double play = std::fmin(0.5 * SPB, 0.5 * SPB * 330.0 / want);        // the slice is over sooner when it is higher
                const double hz = zcrHz(g_events[0].sample + (long long)(k * 0.5 * SPB) + F, (long long)play - 2 * F);
                worst = std::fmax(worst, std::fabs(hz / want - 1.0));
            }
            for (const RepLog& r : g_reps) grid = grid && std::fabs(r.len - 0.5 * SPB) < 1.0;
        }
        std::printf("climb +2, -2, +7 st: pitch of every repeat off by %.1f%% at worst\n", worst * 100);
        check(worst < 0.04 && grid, "Climb moves every repeat by its semitones, up to two octaves, on the same grid");
    }

    // ---- 18. Sweep ----
    {
        std::vector<float> noise((size_t)total); unsigned q = 5; for (float& v : noise) { q = q * 1664525u + 1013904223u; v = ((float)(q >> 8) / 16777216.0f * 2.0f - 1.0f) * 0.3f; }
        auto level = [&](float amount, float type, double at) {
            Wipeout p; with(p, {{kSweep, amount}, {kSweepType, type}, {kGate, 100}, {kSlice, 0}});
            const std::vector<float>& src = type > 0 ? sine : noise;             // a high pass shows on a low tone
            render(p, src, 128, true, oL, oR);
            const long long a = g_events[1].sample + (long long)(at * SPB);
            return rms(oL, a + 200, 4000) / rms(src, a + 200, 4000);
        };
        const double lu0 = level(100, 0, 0), lu1 = level(100, 0, 3), ld0 = level(-100, 0, 0), ld1 = level(-100, 0, 3);
        const double hu0 = level(100, 1, 0), hu1 = level(100, 1, 3), hd0 = level(-100, 1, 0), hd1 = level(-100, 1, 3);
        std::printf("sweep, first beat -> last beat: low pass + %.2f -> %.2f, - %.2f -> %.2f; high pass + %.2f -> %.2f, - %.2f -> %.2f\n", lu0, lu1, ld0, ld1, hu0, hu1, hd0, hd1);
        check(lu0 < 0.2 && lu1 > 0.4 && ld0 > 0.7 && ld1 < 0.3, "Sweep, low pass: + opens, - closes");
        check(hu0 > 0.9 && hu1 < 0.3 && hd0 < 0.1 && hd1 > 0.7, "Sweep, high pass: + thins out, - fills back in");
    }

    // ---- 19. Rush ----
    {
        bool up = true, down = true; double first = 0, last = 0, first2 = 0, last2 = 0;
        Wipeout p; with(p, {{kRush, 100}, {kSlice, 0}});
        render(p, in, 128, true, oL, oR);
        std::vector<RepLog> a; for (const RepLog& r : g_reps) if (r.sample < (long long)(4 * SPB)) a.push_back(r);
        for (size_t i = 1; i < a.size(); ++i) up = up && a[i].len < a[i - 1].len;
        first = a.front().len; last = a.back().len;
        const double back = maxAbsDiffAfter(oL, in, (long long)(4 * SPB) + F + 2, (long long)(8 * SPB) - 1);
        Wipeout q; with(q, {{kRush, -100}, {kSlice, 0}});
        render(q, in, 128, true, oL, oR);
        std::vector<RepLog> b; for (const RepLog& r : g_reps) if (r.sample < (long long)(4 * SPB)) b.push_back(r);
        for (size_t i = 1; i < b.size(); ++i) down = down && b[i].len > b[i - 1].len;
        first2 = b.front().len; last2 = b.back().len;
        std::printf("rush +100: %zu repeats, %.0f -> %.0f ms; -100: %zu repeats, %.0f -> %.0f ms\n", a.size(), first / SR * 1e3, last / SR * 1e3, b.size(), first2 / SR * 1e3, last2 / SR * 1e3);
        check(up && last < 0.3 * first && back < 1e-6, "Rush + : every repeat shorter than the last, and the song is back on the beat");
        check(down && last2 > 3.0 * first2, "Rush - : every repeat longer than the last");
    }

    // ---- 20. The buttons ----
    {
        const long long onAt = 128 * 1400, offAt = 128 * 2300;                     // beats 8.127 and 13.35
        const long long want = (long long)std::ceil(8.25 * SPB);
        auto press = [&](int param, const std::vector<float>& src, std::vector<std::pair<int, float>> ch = {}) {
            Wipeout p; ch.push_back({kChance, 0}); with(p, ch);
            render(p, src, 128, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(param, (pos >= onAt && pos < offAt) ? 1.0f : 0.0f); });
        };
        bool onGrid = true, dryAfter = true, dryBefore = true;
        for (int m = 0; m < kNumMoves; ++m)
        {
            press(kMoveParam[m], in);
            onGrid = onGrid && g_events.size() == (m == 1 ? 2u : 1u) && std::llabs(g_events[0].sample - want) <= 1;
            const long long back = offAt + F + 2 + (m == 1 ? (long long)S16 + F : 0);
            dryBefore = dryBefore && maxAbsDiffAfter(oL, in, 0, want - 1) < 1e-6;
            dryAfter = dryAfter && maxAbsDiffAfter(oL, in, back, total) < 1e-6;
        }
        check(onGrid && dryBefore, "every button starts on the next 1/16");
        check(dryAfter, "let go of any button and the song is exactly where it should be");

        press(kNowRev, ramp);
        double w1 = 0; for (long long i = want + 2 * F; i < want + (long long)(4 * SPB) - 2 * F; i += 77) w1 = std::fmax(w1, std::fabs(posAt(i) - (double)(2 * want - i)));
        press(kNowHalf, ramp);
        double w2 = 0; for (long long i = want + 2 * F; i < want + (long long)(4 * SPB) - 2 * F; i += 77) w2 = std::fmax(w2, std::fabs(posAt(i) - (want + 0.5 * (double)(i - want))));
        std::printf("reverse button off by %.1f samples, half speed by %.1f, over a bar\n", w1, w2);
        check(w1 < 3 && w2 < 3, "Reverse Now plays the song backwards, Half Now at half speed");

        press(kNowStop, ramp, {{kStopTime, 1}});
        const long long spin = g_events.size() > 1 ? g_events[1].sample : 0;
        const double stopped = rms(oL, want + (long long)SPB + 100, offAt - want - (long long)SPB - 200);
        bool never = true; double lastPos = -1e9; bool forwards = true;
        for (long long i = spin + F * 3; i < spin + (long long)S16; ++i) { if (posAt(i) > (double)i + 3) never = false; }
        for (long long i = spin + (long long)(S16 * 0.4); i < spin + (long long)S16 + 500; ++i) { const double x = posAt(i); if (x < lastPos - 3) forwards = false; lastPos = std::fmax(lastPos, x); }
        const double joined = std::fabs(posAt(spin + (long long)(S16 * 0.97)) - (double)(spin + (long long)(S16 * 0.97)));
        std::printf("stop: silent after a beat (%.1e); spins back up, %.0f samples behind the song just before the end\n", stopped, joined);
        check(stopped < 1e-6 && std::llabs(spin - offAt) <= 1, "Stop Now stops within Stop Time and starts again when let go");
        check(never && forwards && joined < 20, "the tape runs up to speed and lands on the song");

        // Mix belongs to the dice: a button does all of its move
        press(kNowRev, in, {{kMix, 0}});
        check(maxAbsDiffAfter(oL, in, want + F, offAt) > 0.05, "the buttons ignore Mix");
        press(kNowRev, in, {{kSweep, 100}, {kClimb, 12}, {kRush, 100}, {kDecay, 0}});
        std::vector<float> plain = oL; press(kNowRev, in);
        check(maxAbsDiffAfter(oL, plain, 0, total) == 0.0, "Climb, Rush and Sweep leave the other buttons alone");

        // two at once: the last one wins, and the first is back when it is let go
        Wipeout p; with(p, {{kChance, 0}});
        render(p, in, 128, true, oL, oR, [&](Wipeout& q, long long pos) {
            q.set(kNowGate, pos >= 128 * 700 && pos < 128 * 3000 ? 1.0f : 0.0f); q.set(kNowRev, pos >= 128 * 1400 && pos < 128 * 2100 ? 1.0f : 0.0f); });
        check(g_events.size() == 3 && g_events[0].type == kTypeGate && g_events[1].type == kTypeReverse && g_events[2].type == kTypeGate
              && maxAbsDiffAfter(oL, in, 128 * 3000 + F + 2, total) < 1e-6, "two buttons: the last wins, the first takes over again");
        // held for a long time: Reverse and Scratch must not run out of recording
        double quiet = 1;
        for (int m : {kNowRev, kNowHalf, kNowScratch, kNowShuffle})
        {
            Wipeout h; with(h, {{kChance, 0}});
            render(h, sine, 128, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(m, pos >= 128 * 1400 ? 1.0f : 0.0f); });
            for (long long i = 128 * 1500; i + 22050 < total; i += 22050) quiet = std::fmin(quiet, rms(oL, i, 22050) / rms(sine, i, 22050));
        }
        std::printf("held to the end of the song: quietest half second %.2f of the track\n", quiet);
        check(quiet > 0.4, "a button can be held for as long as you like");
    }

    // ---- 21. Clicks, with everything new ----
    {
        double worst = 0; int types[8] = {};
        const float sweeps[4] = {0, 0, 60, -60};
        for (int run = 0; run < 4; ++run)
        {
            Wipeout p; with(p, {{kShuffle, 40}, {kScratch, 60}, {kReverse, 30}, {kHalf, 20}, {kVary, 60}, {kRoll, 30}, {kLength, 2}, {kGrid, 1},
                                {kClimb, run == 1 ? -3.0f : 0.0f}, {kRush, run == 2 ? 80.0f : run == 3 ? -80.0f : 0.0f}, {kSweep, sweeps[run]}, {kSweepType, run == 3 ? 1.0f : 0.0f}});
            unsigned z = 77 + (unsigned)run;
            render(p, sine, 64, true, oL, oR, [&](Wipeout& q, long long pos) {
                if (run < 1 || pos % (64 * 50)) return;
                z = z * 1664525u + 1013904223u; q.set(kMoveParam[(z >> 20) % kNumMoves], (z >> 12) % 3 == 0 ? 1.0f : 0.0f); });
            for (const EventLog& e : g_events) ++types[e.type];
            double m = 0; for (int i = 1; i < total; ++i) m = std::fmax(m, std::fabs(oL[(size_t)i] - oL[(size_t)i - 1]));
            std::printf("clicks, run %d: %zu events, max step %.4f (%.2fx the sine's own)\n", run, g_events.size(), m, m / maxDin);
            worst = std::fmax(worst, m);
        }
        int seen = 0; for (int t : types) if (t) ++seen;
        // a spin-back moves four times as fast as the song, so its own slope is four times the sine's
        check(seen == 8 && worst <= 4.3 * maxDin, "no clicks from the new events and buttons, however they are mashed");
    }

    // ---- 22. A locked pattern repeats the new dice; the old dice are the same with them ----
    {
        Wipeout p; with(p, {{kChance, 60}, {kShuffle, 40}, {kScratch, 40}, {kTape, 10}, {kReverse, 40}, {kLength, 0}, {kGrid, 0}});
        const long long bar = (long long)(4 * SPB), lockAt = (long long)(2.5 * 4 * SPB) / 128 * 128;       // bar 3 has both
        render(p, ramp, 128, true, oL, oR, [&](Wipeout& q, long long pos) { q.set(kPattern, pos >= lockAt ? 1.0f : 0.0f); });
        auto sig = [&](int b, int& n) { std::string t; for (const EventLog& e : g_events) if (e.sample >= b * bar && e.sample < (b + 1) * bar)
            { t += std::to_string(e.sample - b * bar) + ":" + std::to_string(e.type) + "|"; if (e.type >= kTypeShuffle) ++n; } return t; };
        int n = 0, m = 0; const std::string ref = sig(2, n); bool same = !ref.empty();
        for (int b = 3; b < bars; ++b) same = same && sig(b, m) == ref;
        long long off = 0, all = 0;                                                 // and the very same pieces: positions move on by a bar
        for (long long i = 4 * bar; i < 5 * bar; ++i) if (oL[(size_t)i] > 0.3f && oL[(size_t)(i + bar)] > 0.3f) { ++all; if (std::fabs(posAt(i + bar) - posAt(i) - (double)bar) > 5) ++off; }     // (inside a 3 ms fade a ramp says nothing)
        std::printf("locked bar 3: %s in every bar after it, %.1f%% of the samples from the same place in it\n", ref.c_str(), 100.0 - 100.0 * (double)off / (double)all);
        check(same && n > 0 && all > bar / 2 && off * 12 < all, "a locked pattern repeats shuffles and scratches too, piece for piece");
    }

    // ---- 23. Songs from 1.1 ----
    {
        Wipeout a; a.prepare(SR, 512); a.setProgram(0); a.set(kChance, 77); a.set(kScene, 2.0f); a.set(kHold, 1.0f);
        const std::vector<uint8_t> st = songChunk(a, 18, true);
        Wipeout b; b.prepare(SR, 512); b.setProgram(programNamed(b, "Button Deck"));         // busy with something else
        for (int i : kSceneParams) if (i >= kShuffle) b.set(i, b.param(i).max);
        const bool ok = b.internalLoadState(st.data(), st.size());
        bool off = true; for (int s2 = 0; s2 < kNumScenes; ++s2) for (int i : kSceneParams) if (i >= kShuffle) off = off && std::fabs(b.scenes_[s2][i].load() - b.param(i).toNormalised(b.param(i).def)) < 1e-6;
        for (int i : kSceneParams) if (i >= kShuffle) off = off && std::fabs(b.get(i) - b.param(i).def) < 1e-4;
        check(ok && off && b.getInt(kScene) == 2 && b.getBool(kHold), "a 1.1 song opens with the new controls off in all four scenes");
        a.set(kNowRev, 1.0f); const std::vector<uint8_t> now = a.internalSaveState();
        Wipeout c; c.prepare(SR, 512); c.internalLoadState(now.data(), now.size());
        check(!c.getBool(kHold) && !c.getBool(kNowRev), "a new song never opens with a button held");
    }

    // ---- 24. Every program, every scene, every button: peaks, and back to the song ----
    {
        std::vector<float> shortIn(in.begin(), in.begin() + (long)(12 * 4 * SPB));
        float worstPk = 0; std::string who; bool back = true, finite = true; Wipeout names;
        for (int pr = 0; pr < names.numPrograms(); ++pr) for (int sc = 0; sc < kNumScenes; ++sc)
        {
            Wipeout p; p.prepare(SR, 512); p.setProgram(pr); p.set(kScene, (float)sc); const float out = p.get(kOutput); p.set(kOutput, 0); p.reset();
            render(p, shortIn, 256, true, oL, oR, [&](Wipeout& q, long long pos) {
                const int k = (int)(pos / (long long)(2 * SPB));                    // from bar 5 a button for a beat, then a beat off; bar 12 alone
                for (int m = 0; m < kNumMoves; ++m) q.set(kMoveParam[m], k >= 8 && k < 22 && (k - 8) % 7 == m && pos % (long long)(2 * SPB) < (long long)SPB ? 1.0f : 0.0f);
                if (k >= 21) q.set(kChance, 0); });
            for (float v : oL) { if (!std::isfinite(v)) finite = false; if (std::fabs(v) > worstPk) { worstPk = std::fabs(v); who = p.programs_[(size_t)pr].name + " " + "ABCD"[sc]; } }
            const long long L = (long long)shortIn.size(); (void)out;
            if (!(p.slots_[p.cur_].active && !p.slots_[p.cur_].releasing) && maxAbsDiffAfter(oL, shortIn, L - 2000, L) > 1e-6) { back = false; std::printf("  not back: %s %d\n", p.programs_[(size_t)pr].name.c_str(), sc); }
        }
        std::printf("%d programs x 4 scenes x 7 buttons: highest peak %.2f (%s), the drums' own 0.50\n", names.numPrograms(), worstPk, who.c_str());
        check(finite && worstPk < 0.75f, "no program, scene or button is much louder than the track");
        check(back, "and every one of them comes back to the song");
    }

    // ---- CPU, roughly ----
    {
        Wipeout p;
        fresh(p, {0, 80, 4, 1, 100, 50, 30, 20, 25, 60, 40, 20, 0, 0, 0, 3, 0});
        p.set(kShuffle, 40); p.set(kScratch, 40); p.set(kClimb, 2); p.set(kRush, 60); p.set(kSweep, 60);
        const auto t0 = std::chrono::steady_clock::now();
        render(p, in, 128, true, oL, oR);
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("CPU (desktop, busy settings): %.3f%% of real time\n", 100.0 * sec / (total / SR));
    }

    // ---- the demo render: the programs, four bars each ----
    if (argc > 1)
    {
        Wipeout p; p.prepare(SR, 512); p.reset();
        const char* const progs[4] = {"Bar Fills", "Snare Rolls", "Tape Breaks", "Glitch Storm"};
        std::vector<float> dL, dR;
        render(p, in, 128, true, dL, dR, [&](Wipeout& q, long long pos) {
            const int want = programNamed(q, progs[(int)(pos / (16 * SPB)) % 4]);
            static int last = -1;
            if (want != last) { setAll(q, q.programs_[(size_t)want].plainValues); last = want; }
        });
        writeWav(argv[1], dL, dR);
        std::printf("wrote %s (bars 1-4 Bar Fills, 5-8 Snare Rolls, 9-12 Tape Breaks, 13-16 Glitch Storm)\n", argv[1]);
    }
    std::printf("%s (%d failure%s)\n", failures ? "FAILED" : "ALL PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
