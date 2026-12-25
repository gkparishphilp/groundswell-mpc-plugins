// Fiddler render test: does thru pass the track untouched, does Hold capture exactly the last bar and play it on the
// grid, does the loop join without a click, does the servo turn UI-rate pad steps into a smooth rate (no zipper, no
// click, clean through reversals, the same at any host block size), does a let-go spin back up in Motor time, does a
// jump re-grab instead of whipping the record, is the cut sharp but click-free, and is it cheap?
// Also renders build/scratch-demo.wav: a drum loop, held and scratched from a scripted hand at 60 Hz UI steps.
//
//   mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/fiddlertest.cpp -o tests/build/fiddlertest
//   tests/build/fiddlertest [demo.wav]          (run from plugins/Fiddler; log goes to stdout)
#include <vector>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cstdarg>
#include <string>
#include <chrono>
#include <algorithm>
#include <functional>

#define private public
#define protected public
#include "../src/Fiddler.cpp"
#undef private
#undef protected

static const double SR = 44100.0;
static int failures = 0, passes = 0;
static void check(bool ok, const char* fmt, ...)
{
    char buf[512];
    va_list a; va_start(a, fmt); std::vsnprintf(buf, sizeof(buf), fmt, a); va_end(a);
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", buf);
    if (ok) ++passes; else ++failures;
}
static void info(const char* fmt, ...)
{
    char buf[512];
    va_list a; va_start(a, fmt); std::vsnprintf(buf, sizeof(buf), fmt, a); va_end(a);
    std::printf("INFO  %s\n", buf);
}

typedef std::vector<float> Buf;
static const double TWO_PI = 6.283185307179586;

static void writeWav(const char* path, const Buf& l, const Buf& r)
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

// --- inputs ------------------------------------------------------------------------------------------------------
static Buf sine(int n, double hz, double amp = 0.5)
{
    Buf b((size_t)n);
    for (int i = 0; i < n; ++i) b[(size_t)i] = (float)(amp * std::sin(TWO_PI * hz * i / SR));
    return b;
}
// A small synthetic drum loop at `bpm`: kick on 1 and 3, snare on 2 and 4, hats on eighths, plus a bass note per
// beat so a scratch has pitch to bend.
static void drums(int n, double bpm, Buf& l, Buf& r)
{
    l.assign((size_t)n, 0.0f); r.assign((size_t)n, 0.0f);
    const double beat = 60.0 / bpm * SR;
    uint32_t rng = 12345;
    auto noise = [&]() { rng = rng * 1664525u + 1013904223u; return (float)((int32_t)rng) / 2147483648.0f; };
    const double bass[4] = {55.0, 55.0, 65.4, 49.0};
    for (int i = 0; i < n; ++i)
    {
        const double inBeat = std::fmod((double)i, beat);
        const int beatNo = (int)((double)i / beat);
        const double t = inBeat / SR;
        float s = 0.0f;
        if (beatNo % 2 == 0) s += (float)(0.9 * std::exp(-t * 18.0) * std::sin(TWO_PI * (50.0 + 120.0 * std::exp(-t * 40.0)) * t));
        else s += 0.45f * (float)std::exp(-t * 22.0) * noise() + (float)(0.3 * std::exp(-t * 30.0) * std::sin(TWO_PI * 190.0 * t));
        const double inEighth = std::fmod((double)i, beat * 0.5) / SR;
        s += 0.12f * (float)std::exp(-inEighth * 90.0) * noise();
        s += (float)(0.25 * std::exp(-t * 3.0) * std::sin(TWO_PI * bass[beatNo % 4] * 2.0 * (double)i / SR));
        l[(size_t)i] = s * 0.8f; r[(size_t)i] = s * 0.8f;
    }
}

// --- a tiny host -------------------------------------------------------------------------------------------------
struct Host
{
    Fiddler fx;
    int block = 128;
    double bpm = 120.0;
    long frame = 0;
    // called at each block start with the frame number: change parameters here (UI-rate automation)
    std::function<void(long)> automation;
    std::vector<double>* rateLog = nullptr;   // the servo's rate at each block start (optional)

    Host(int blk = 128, double tempo = 120.0) : block(blk), bpm(tempo) { fx.prepare(SR, 512); }

    void run(const Buf& inL, const Buf& inR, Buf& outL, Buf& outR)
    {
        const int n = (int)inL.size();
        outL.assign((size_t)n, 0.0f); outR.assign((size_t)n, 0.0f);
        std::vector<float> bl(512), br(512);
        for (int i = 0; i < n; i += block)
        {
            const int m = std::min(block, n - i);
            if (automation) automation(frame);
            std::memcpy(bl.data(), &inL[(size_t)i], (size_t)m * 4);
            std::memcpy(br.data(), &inR[(size_t)i], (size_t)m * 4);
            float* ch[2] = {bl.data(), br.data()};     // in place, as on the MPC
            mpc::ProcessContext ctx;
            ctx.inputs = ch; ctx.outputs = ch; ctx.numInputs = 2; ctx.numOutputs = 2; ctx.numFrames = m;
            ctx.sampleRate = SR;
            ctx.transport.valid = true; ctx.transport.tempoValid = true; ctx.transport.playing = true;
            ctx.transport.bpm = bpm; ctx.transport.ppqValid = true;
            ctx.transport.ppqPos = (double)frame / SR * bpm / 60.0;
            fx.process(ctx);
            if (rateLog) rateLog->push_back(fx.servo_.rate());
            std::memcpy(&outL[(size_t)i], bl.data(), (size_t)m * 4);
            std::memcpy(&outR[(size_t)i], br.data(), (size_t)m * 4);
            frame += m;
        }
    }
};

static double maxAbs(const Buf& b, int from = 0, int to = -1)
{
    if (to < 0) to = (int)b.size();
    double m = 0; for (int i = from; i < to; ++i) m = std::max(m, (double)std::fabs(b[(size_t)i])); return m;
}
static double maxSecondDiff(const Buf& b, int from, int to)
{
    double m = 0;
    for (int i = std::max(from, 2); i < to; ++i)
        m = std::max(m, (double)std::fabs(b[(size_t)i] - 2.0f * b[(size_t)i - 1] + b[(size_t)i - 2]));
    return m;
}

// A scripted hand: X as a function of time, sampled at UI rate (uiHz), held between samples like a touch screen.
struct Hand
{
    double uiHz = 60.0;
    std::function<double(double)> x;     // seconds since Hold -> X 0..1
    std::function<double(double)> y;     // seconds since Hold -> Y 0..1 (optional)
};

// ======================================================================================================================
int main(int argc, char** argv)
{
    const double bpm = 120.0;
    const int bar = (int)std::lround(4.0 * 60.0 / bpm * SR);   // 88200

    // --- 1. thru -------------------------------------------------------------------------------------------------
    {
        Host h; Buf l, r, ol, orr; drums((int)SR * 2, bpm, l, r);
        h.run(l, r, ol, orr);
        double d = 0; for (size_t i = 0; i < l.size(); ++i) d = std::max(d, (double)std::fabs(ol[i] - l[i]));
        check(d < 1e-5, "Hold off, Fader open, Mix 100: output is the input (max diff %.2g)", d);
    }

    // --- 2. capture: Hold plays exactly the last bar, on the grid ----------------------------------------------------
    {
        Host h; Buf l, r, ol, orr; drums(bar * 3, bpm, l, r);
        const long holdAt = (long)bar * 3 / 2 + 777;   // mid-bar, off any block edge on purpose
        long heldFrame = -1;
        h.automation = [&](long f) { if (heldFrame < 0 && f >= holdAt) { h.fx.set(kHold, 1); heldFrame = f; } };
        h.run(l, r, ol, orr);
        check(h.fx.capture_.length() == bar, "1 Bar at 120 BPM captures %d samples (want %d)", h.fx.capture_.length(), bar);
        // Once the hold fade is over, out[t] must be in[t - bar] (the bar before, playing at 1x: same beat phase).
        double d = 0; const int from = (int)heldFrame + 1000, to = (int)heldFrame + bar - scratch::CaptureBuffer::kSeam - 10;
        for (int i = from; i < to; ++i) d = std::max(d, (double)std::fabs(ol[(size_t)i] - l[(size_t)(i - bar)]));
        check(d < 1e-4, "held loop plays the previous bar sample-for-sample, on the grid (max diff %.2g)", d);
    }

    // --- 3. seam: the loop joins without a click -------------------------------------------------------------------
    {
        Host h; Buf ol, orr; Buf l = sine(bar * 4, 217.3), r = l;
        long heldFrame = -1;
        h.automation = [&](long f) { if (heldFrame < 0 && f >= bar + 5000) { h.fx.set(kHold, 1); heldFrame = f; } };
        h.run(l, r, ol, orr);
        const int seam1 = (int)heldFrame + bar;         // the first time the playhead wraps
        const double atSeam = maxSecondDiff(ol, seam1 - 400, seam1 + 400);
        const double away = maxSecondDiff(ol, seam1 + 2000, seam1 + 20000);
        const double ideal = 0.5 * std::pow(TWO_PI * 217.3 / SR, 2.0);
        info("loop seam: max 2nd difference %.5f at the join, %.5f elsewhere, %.5f for the sine itself", atSeam, away, ideal);
        check(atSeam < ideal * 3.0, "the loop join (217.3 Hz sine, not a whole number of cycles) has no click");
    }

    // --- 4. servo: UI-rate steps become a smooth rate (baby scratches, reversals) ------------------------------------
    auto scratchRun = [&](double uiHz, int block, Buf& ol, std::vector<double>& rates, double& posErrRms,
                          double& lagMs) -> void {
        Host h(block); h.rateLog = &rates;
        Buf l = sine(bar * 3, 220.0), r = l, orr;
        const long holdAt = bar + 512 * 3;
        const double scratchStart = 0.2;                 // s after Hold
        const double f = 2.0, amp = 0.12;                // two baby strokes a second, 12 % of the pad each way
        auto handX = [&](double t) { return t < scratchStart ? 0.5 : 0.5 + amp * std::sin(TWO_PI * f * (t - scratchStart)); };
        long lastUi = -1000000;
        std::vector<std::pair<double, double>> ideal;    // (time, ideal playhead)
        double sumE = 0; int nE = 0; double offset = 0; bool haveOffset = false;
        h.automation = [&](long fr) {
            if (fr < holdAt) return;
            if (!h.fx.held_) { h.fx.set(kHold, 1); return; }
            const double t = (double)(fr - holdAt) / SR;
            if ((double)(fr - lastUi) >= SR / uiHz) { h.fx.set(kPlatter, (float)(handX(t) * 100.0)); lastUi = fr; }
            // ideal: the hand's own continuous position, in record samples
            if (t > scratchStart + 0.5 && t < scratchStart + 2.5)
            {
                const double want = handX(t) * h.fx.servo_.s.span;
                if (!haveOffset) { offset = h.fx.servo_.position() - want; haveOffset = true; }
                const double e = (h.fx.servo_.position() - offset - want) / SR * 1000.0;   // ms of record
                sumE += e * e; ++nE;
            }
        };
        h.run(l, r, ol, orr);
        posErrRms = nE ? std::sqrt(sumE / nE) : 0.0;
        // lag: the delay that best aligns the servo's rate with the hand's true velocity
        const double span = h.fx.servo_.s.span;
        double best = 1e18; lagMs = 0;
        for (double lag = 0; lag <= 0.08; lag += 0.001)
        {
            double s = 0; int k = 0;
            for (size_t b = 0; b < rates.size(); ++b)
            {
                const double t = (double)((long)b * block - holdAt) / SR - lag;
                if (t < scratchStart + 0.5 || t > scratchStart + 2.5) continue;
                const double v = amp * TWO_PI * f * std::cos(TWO_PI * f * (t - scratchStart)) * span / SR;
                s += (rates[b] - v) * (rates[b] - v); ++k;
            }
            if (k && s / k < best) { best = s / k; lagMs = lag * 1000.0; }
        }
    };
    {
        Buf ol60, ol20, ol512; std::vector<double> r60, r20, r512; double e60, e20, e512, lag60, lag20, lag512;
        scratchRun(60.0, 32, ol60, r60, e60, lag60);
        scratchRun(20.0, 32, ol20, r20, e20, lag20);
        scratchRun(60.0, 512, ol512, r512, e512, lag512);
        // smoothness: the largest change of rate between 32-sample blocks (0.73 ms) during the scratch
        auto maxJump = [](const std::vector<double>& r, size_t from) {
            double m = 0; for (size_t i = from + 1; i < r.size(); ++i) m = std::max(m, std::fabs(r[i] - r[i - 1])); return m; };
        const size_t from = (size_t)((bar + 512 * 3) / 32) + 400;
        double peak = 0; for (size_t i = from; i < r60.size(); ++i) peak = std::max(peak, std::fabs(r60[i]));
        info("baby scratch, 60 Hz UI: peak rate %.2fx, largest rate change per 0.73 ms %.4f, record lag %.1f ms, "
             "position error %.2f ms rms", peak, maxJump(r60, from), lag60, e60);
        info("baby scratch, 20 Hz UI (a slow knob): largest rate change %.4f, lag %.1f ms, position error %.2f ms rms",
             maxJump(r20, from), lag20, e20);
        check(lag60 < 32.0, "60 Hz steps get a stiff servo (lag %.1f ms)", lag60);
        check(maxJump(r60, from) < 0.05 * peak, "60 Hz pad steps give a smooth rate (no step above 5 %% of the peak)");
        check(maxJump(r20, from) < 0.08 * peak, "20 Hz steps still give a smooth rate (no step above 8 %% of the peak)");
        check(lag60 < 45.0, "the record follows the hand within 45 ms (%.1f ms)", lag60);
        // a reversal through a 220 Hz sine: output second differences bounded by the pitch it reaches
        const int a = bar + 512 * 3 + (int)(0.5 * SR), b = a + (int)(2.0 * SR);
        const double bound = 0.5 * std::pow(TWO_PI * 220.0 * (peak + 0.2) / SR, 2.0) * 1.5;
        const double sd = maxSecondDiff(ol60, a, b);
        info("scratching a 220 Hz sine: max 2nd difference %.5f (a clean sine at the peak rate: %.5f)", sd, bound / 1.5);
        check(sd < bound, "no clicks through four reversals a second");
        // block size: the servo ticks every 32 samples whatever the host block
        double diff = 0; int nd = 0;
        for (int i = a; i < b; ++i) { diff += std::pow(ol60[(size_t)i] - ol512[(size_t)i], 2.0); ++nd; }
        diff = std::sqrt(diff / nd);
        (void)diff;
        info("the same scratch at 512-sample host blocks: lag %.1f ms", lag512);
        check(std::fabs(lag512 - lag60) < 8.0, "the feel does not depend on the host's block size (lag %.1f vs %.1f ms)", lag512, lag60);
    }

    // --- 5. let go: the motor spins the record back up -----------------------------------------------------------
    {
        Host h; std::vector<double> rates; h.rateLog = &rates; h.block = 32;
        Buf l = sine(bar * 3, 220.0), r = l, ol, orr;
        const long holdAt = bar + 1024; const double motor = 0.5, letGo = 0.12;
        h.fx.set(kMotor, (float)(motor * 1000)); h.fx.set(kLetGo, (float)(letGo * 1000));
        long stopAt = -1;
        h.automation = [&](long f) {
            if (f < holdAt) return;
            if (!h.fx.held_) { h.fx.set(kHold, 1); return; }
            const double t = (double)(f - holdAt) / SR;
            if (t < 0.4 && (f % 735) < 32) h.fx.set(kPlatter, (float)(50.0 + 30.0 * std::sin(TWO_PI * 2.5 * t)));
            if (t >= 0.4 && stopAt < 0) stopAt = f;   // the hand stops (X stays where it is)
        };
        h.run(l, r, ol, orr);
        auto rateAt = [&](double secondsAfterStop) { return rates[(size_t)((stopAt + (long)(secondsAfterStop * SR)) / 32)]; };
        info("let go: rate %.3f just before Let Go, %.3f half a Motor later, %.3f a Motor later, %.3f after",
             rateAt(letGo - 0.01), rateAt(letGo + motor * 0.5), rateAt(letGo + motor + 0.03), rateAt(letGo + motor + 0.2));
        check(std::fabs(rateAt(letGo - 0.01)) < 0.05, "a still hand holds the record still until Let Go");
        check(std::fabs(rateAt(letGo + motor * 0.5) - 0.5) < 0.15, "the motor is half way after half the Motor time");
        check(std::fabs(rateAt(letGo + motor + 0.05) - 1.0) < 0.02, "back to normal speed by Motor time");
    }

    // --- 6. Let Go = Never: a still hand keeps the record stopped ------------------------------------------------
    {
        Host h; std::vector<double> rates; h.rateLog = &rates;
        Buf l = sine(bar * 3, 220.0), r = l, ol, orr;
        h.fx.set(kLetGo, kLetGoNever);
        const long holdAt = bar + 1024;
        h.automation = [&](long f) {
            if (f < holdAt) return;
            if (!h.fx.held_) { h.fx.set(kHold, 1); return; }
            if (f - holdAt < (long)(0.2 * SR) && (f % 735) < 128) h.fx.set(kPlatter, (float)(50.0 + (f - holdAt) * 0.0005));
        };
        h.run(l, r, ol, orr);
        check(std::fabs(rates.back()) < 0.01 && h.fx.servo_.touched(), "Let Go at Never: the record stays under the hand (rate %.4f)", rates.back());
    }

    // --- 7. a jump is a re-grab, not a whip ----------------------------------------------------------------------
    {
        Host h; std::vector<double> rates; h.rateLog = &rates; h.block = 32;
        Buf l = sine(bar * 3, 220.0), r = l, ol, orr;
        const long holdAt = bar + 1024; const long jumpAt = holdAt + (long)(0.5 * SR);
        h.automation = [&](long f) {
            if (f < holdAt) return;
            if (!h.fx.held_) { h.fx.set(kHold, 1); return; }
            if (f >= jumpAt && f < jumpAt + 32) h.fx.set(kPlatter, 90.0f);   // the finger goes down far away
        };
        h.run(l, r, ol, orr);
        double peak = 0; for (size_t i = (size_t)(jumpAt / 32); i < rates.size(); ++i) peak = std::max(peak, std::fabs(rates[i]));
        check(peak <= 1.001, "X jumping 40 %% in one step grabs the record instead of whipping it (peak rate %.3f)", peak);
    }

    // --- 7b. auto-grab: with Hold off, moving the Platter grabs the last bar; let go and it goes back to live ------
    {
        Host h(32); std::vector<double> rates; h.rateLog = &rates;
        Buf l = sine(bar * 4, 217.3), r = l, ol, orr;   // not a whole number of cycles per bar: the grab has a phase jump
        const long moveAt = bar + 3001; const double motor = 0.3, letGo = 0.12;
        h.fx.set(kMotor, (float)(motor * 1000)); h.fx.set(kLetGo, (float)(letGo * 1000));
        long grabbedAt = -1, liveAt = -1, lastUi = -100000; bool grabbedEarly = false;
        h.automation = [&](long f) {
            if (h.fx.grab_ && grabbedAt < 0) grabbedAt = f - h.block;             // it happened in the block before
            if (grabbedAt >= 0 && !h.fx.grab_ && liveAt < 0) liveAt = f - h.block;
            const double t = (double)(f - moveAt) / SR;
            if (f < moveAt)
            {   // before: Fader cuts with a little sideways drift, and a tap far away; neither may grab
                if (f - lastUi >= 735) { lastUi = f; h.fx.set(kPlatter, (float)(50.0 + 1.2 * std::sin(f * 0.001)));
                                         h.fx.set(kFader, (f / 4000) % 2 ? 100.0f : 10.0f); }
                if (f > bar / 2 && f < bar / 2 + 32) h.fx.set(kPlatter, 90.0f);
                if (f > bar / 2 + 5000 && f < bar / 2 + 5032) h.fx.set(kPlatter, 50.0f);
                if (h.fx.grab_) grabbedEarly = true;
                return;
            }
            h.fx.set(kFader, 100.0f);
            if (t < 0.4 && f - lastUi >= 735) { lastUi = f; h.fx.set(kPlatter, (float)(50.0 - 15.0 * std::sin(TWO_PI * 2.5 * t))); }
        };
        h.run(l, r, ol, orr);
        check(!grabbedEarly, "Hold off: cutting with sideways drift, and a tap far away, do not grab the record");
        check(grabbedAt >= moveAt && grabbedAt < moveAt + (long)(0.05 * SR), "Hold off: moving the Platter grabs the record (%.0f ms after the move)",
              (grabbedAt - moveAt) / SR * 1000.0);
        double moved = 0; for (long i = grabbedAt + 2000; i < grabbedAt + (long)(0.35 * SR); ++i)
            moved = std::max(moved, (double)std::fabs(ol[(size_t)i] - l[(size_t)i]));
        check(moved > 0.3, "the grabbed record is scratched, not the live track (differs by %.2f)", moved);
        const double expectLive = 0.4 + letGo + motor;
        check(liveAt > 0 && std::fabs((liveAt - moveAt) / SR - expectLive) < 0.12, "after let go and Motor it is back to live (%.2f s after the move, expect ~%.2f)",
              liveAt > 0 ? (liveAt - moveAt) / SR : -1.0, expectLive);
        double d = 0; for (long i = liveAt + 1000; i < liveAt + 20000; ++i) d = std::max(d, (double)std::fabs(ol[(size_t)i] - l[(size_t)i]));
        check(liveAt > 0 && d < 1e-5, "once back, the output is the live track again (max diff %.2g)", d);
        const double ideal = maxSecondDiff(l, 0, 20000);
        const double sdIn = maxSecondDiff(ol, (int)grabbedAt - 200, (int)grabbedAt + 1200);
        const double sdOut = maxSecondDiff(ol, (int)liveAt - 200, (int)liveAt + 1200);
        info("auto-grab: max 2nd difference %.5f at the grab, %.5f going back to live (the sine alone %.5f)", sdIn, sdOut, ideal);
        check(sdIn < ideal * 3.0 && sdOut < ideal * 3.0, "no click going onto the record or back to live");
    }
    {   // Hold pressed during an auto-grab keeps the record where the hand has it
        Host h(32); Buf l = sine(bar * 3, 220.0), r = l, ol, orr;
        const long moveAt = bar + 3001, holdAt = moveAt + (long)(0.2 * SR); long lastUi = -100000; double posBefore = 0;
        bool posJump = false;
        h.automation = [&](long f) {
            if (f < moveAt) return;
            const double t = (double)(f - moveAt) / SR;
            if (t < 0.4 && f - lastUi >= 735) { lastUi = f; h.fx.set(kPlatter, (float)(50.0 + 10.0 * t / 0.4)); }
            if (f >= holdAt && f < holdAt + 32) { posBefore = h.fx.servo_.position(); h.fx.set(kHold, 1); }
            if (f >= holdAt + 32 && f < holdAt + 64 && std::fabs(h.fx.servo_.position() - posBefore) > 200.0) posJump = true;
        };
        h.run(l, r, ol, orr);
        check(h.fx.held_ && !h.fx.grab_ && !posJump, "Hold during an auto-grab keeps the grabbed record, no jump");
    }

    // --- 8. the cut: sharp but click-free, and silent when closed -------------------------------------------------
    {
        for (int curve : {100, 0})
        {
            Host h(32); Buf l = sine((int)SR * 2, 440.0), r = l, ol, orr;
            h.fx.set(kCurve, (float)curve);
            h.automation = [&](long f) {
                const long p = f % 8820;                      // 5 cuts a second, 100 ms each half
                h.fx.set(kFader, p < 4410 ? 100.0f : 0.0f);
            };
            h.run(l, r, ol, orr);
            const double sd = maxSecondDiff(ol, 4410, (int)SR * 2);
            const double ideal = 0.5 * std::pow(TWO_PI * 440.0 / SR, 2.0);
            // how fast does it close? samples from the step to -40 dB
            int closeAt = -1;
            for (int i = 8820 + 4410; i < 8820 + 8820; ++i) if (maxAbs(ol, i, i + 100) < 0.005) { closeAt = i - (8820 + 4410); break; }
            info("cut, Curve %d %%: closes to -40 dB in %.1f ms; max 2nd difference %.5f (the sine itself %.5f)",
                 curve, closeAt / SR * 1000.0, sd, ideal);
            check(sd < ideal * 2.5, "Curve %d %%: cutting a 440 Hz sine 5 times a second does not click", curve);
            check(maxAbs(ol, 8820 + 8000, 8820 + 8800) < 1e-4, "Curve %d %%: closed is silent", curve);
            if (curve == 100) check(closeAt > 0 && closeAt < SR * 0.006, "Curve 100 %%: the cut is sharp (closed in %.1f ms)", closeAt / SR * 1000.0);
        }
        const float half = scratch::CutGate::shape(0.29f, 1.0f), open = scratch::CutGate::shape(0.32f, 1.0f);
        check(half < 0.6f && open > 0.999f, "Curve 100 %%: the switch's cut-in is 2 %% of the travel (%.2f at 29 %%, %.3f at 32 %%)", half, open);
    }

    // --- 9. tempo and length -------------------------------------------------------------------------------------
    {
        Host h(128, 90.0); Buf l, r, ol, orr; drums((int)(SR * 7), 90.0, l, r);
        h.fx.set(kLength, 2);   // 2 bars
        h.automation = [&](long f) { if (f > (long)(SR * 6)) h.fx.set(kHold, 1); };
        h.run(l, r, ol, orr);
        const int want = (int)std::lround(2 * 4 * 60.0 / 90.0 * SR);
        check(h.fx.capture_.length() == want, "2 Bars at 90 BPM captures %d samples (want %d)", h.fx.capture_.length(), want);
    }
    {
        Host h; Buf l, r, ol, orr; drums(bar / 2, bpm, l, r);
        h.fx.set(kHold, 1);
        h.run(l, r, ol, orr);
        check(!h.fx.held_, "Hold on before a whole bar is captured waits (a project loaded with Hold on stays thru)");
    }

    // --- 10. CPU ----------------------------------------------------------------------------------------------------
    {
        Host h(128); Buf l, r, ol, orr; drums((int)(SR * 20), bpm, l, r);
        long lastUi = 0;
        h.automation = [&](long f) {
            if (f > bar + 1000 && !h.fx.held_) h.fx.set(kHold, 1);
            if (f - lastUi >= 735) { lastUi = f; h.fx.set(kPlatter, (float)(50 + 20 * std::sin(f / SR * 9.0)));
                                     h.fx.set(kFader, (f / 3000) % 2 ? 100.0f : 10.0f); }
        };
        h.fx.set(kTone, 3000.0f);
        auto t0 = std::chrono::steady_clock::now();
        h.run(l, r, ol, orr);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        info("CPU (this computer, native): %.3f %% of one core while scratching, 20 s of audio in %.1f ms",
             secs / 20.0 * 100.0, secs * 1000.0);
        bool finite = true; for (float v : ol) if (!std::isfinite(v)) finite = false;
        check(finite, "output stays finite through 20 s of scratching and cutting");
    }

    // --- demo --------------------------------------------------------------------------------------------------------
    {
        const char* path = argc > 1 ? argv[1] : "build/scratch-demo.wav";
        const double seconds = 22.0;
        Host h(128); Buf l, r, ol, orr; drums((int)(SR * seconds), bpm, l, r);
        const double holdT = 4.0;
        // the script: (start, end) in seconds after Hold, what the hand does
        auto handX = [&](double t) -> double {
            if (t < 2.0) return 0.5;                                                         // plays on: the held bar
            if (t < 6.0) return 0.5 + 0.10 * std::sin(TWO_PI * 2.0 * (t - 2.0));             // baby scratches
            if (t < 6.8) return 0.5;                                                         // let go: motor
            if (t < 10.8) return 0.45 + 0.12 * std::sin(TWO_PI * 2.0 * (t - 6.8));           // chirps (with Y)
            if (t < 11.6) return 0.45;                                                       // let go
            if (t < 14.0) return 0.3 + 0.3 * std::fmin(1.0, std::fmod(t - 11.6, 0.25) / 0.12);  // forward pushes (re-grabs)
            return 0.55;                                                                     // let go, plays out
        };
        auto handY = [&](double t) -> double {
            if (t >= 6.8 && t < 10.8) { const double ph = std::fmod((t - 6.8) * 2.0, 1.0);  // closed at each stroke's ends
                                        return (ph < 0.08 || (ph > 0.42 && ph < 0.58) || ph > 0.92) ? 0.0 : 1.0; }
            if (t >= 11.6 && t < 14.0) return std::fmod(t * 12.0, 1.0) < 0.5 ? 1.0 : 0.0;   // transformer while pushing
            return 1.0;
        };
        long lastUi = -100000;
        h.automation = [&](long f) {
            const double t = (double)f / SR - holdT;
            if (t < 0) return;
            if (!h.fx.held_) h.fx.set(kHold, 1);
            if ((double)(f - lastUi) >= SR / 60.0) { lastUi = f; h.fx.set(kPlatter, (float)(handX(t) * 100.0));
                                                    h.fx.set(kFader, (float)(handY(t) * 100.0)); }
        };
        h.run(l, r, ol, orr);
        writeWav(path, ol, orr);
        info("demo: %s (%.0f s: 4 s of drums, Hold, 2 s of the held bar, baby scratches, a let-go, chirps, transformer pushes)", path, seconds);
        check(maxAbs(ol) < 1.0, "demo peak %.2f (no clipping)", maxAbs(ol));
    }

    std::printf("\n%d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
