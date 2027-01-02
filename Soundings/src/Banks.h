// Banks of band-pass filters, four bands at a time (NEON on the MPC, SSE on a PC).
//   Analyser  31 third-octave bands of what comes in: the screen, Learn and Auto Level all read it
//   Tame      40 sixth-octave bands that find what rings out above its neighbours and turn only that down
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace snd {

typedef float V4 __attribute__((vector_size(16)));
inline V4 splat(float x) { return V4{x, x, x, x}; }

inline float log2Fast(float x)
{
    uint32_t i; std::memcpy(&i, &x, 4);
    const int e = (int)(i >> 23) - 127;
    i = (i & 0x7fffffu) | 0x3f800000u;
    float m; std::memcpy(&m, &i, 4);
    // the polynomial is ln(m)
    return (float)e + 1.4426950f * (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}
inline float powDb(float p) { return 3.0103f * log2Fast(p + 1e-12f); }

// Topology-preserving state-variable band-passes, 0 dB at the centre.
template <int N> struct BandBank
{
    static constexpr int V = (N + 3) / 4;
    V4 a1[V], a2[V], a3[V], k[V];

    void setup(double sr, double f0, double ratio, double q)
    {
        double f = f0;
        for (int i = 0; i < V * 4; ++i, f *= ratio)
        {
            const bool ok = i < N && f < 0.47 * sr;
            const double g = ok ? std::tan(3.14159265358979 * f / sr) : 0.0, kk = 1.0 / q, a = 1.0 / (1.0 + g * (g + kk));
            a1[i / 4][i % 4] = (float)a;
            a2[i / 4][i % 4] = (float)(g * a);
            a3[i / 4][i % 4] = (float)(g * g * a);
            k[i / 4][i % 4] = ok ? (float)kk : 0.0f;
        }
    }
    struct State
    {
        V4 c1[V], c2[V];
        void clear() { std::memset((void*)this, 0, sizeof(*this)); }
    };
    V4 tick(State& s, int v, V4 x) const
    {
        const V4 v3 = x - s.c2[v];
        const V4 v1 = a1[v] * s.c1[v] + a2[v] * v3;
        const V4 v2 = s.c2[v] + a2[v] * s.c1[v] + a3[v] * v3;
        s.c1[v] = v1 + v1 - s.c1[v];
        s.c2[v] = v2 + v2 - s.c2[v];
        return k[v] * v1;
    }
};

constexpr int kBands = 31;
inline double bandHz(int i) { return 20.0 * std::pow(10.0, i * 0.1); }       // 20 Hz .. 20 kHz

struct Analyser
{
    BandBank<kBands> bank;
    BandBank<kBands>::State l, r;
    V4 sum[BandBank<kBands>::V];

    void prepare(double sr) { bank.setup(sr, 20.0, std::pow(10.0, 0.1), 4.32); reset(); }
    void reset() { l.clear(); r.clear(); for (V4& s : sum) s = splat(0); }
    void run(const float* x, const float* y, int n)
    {
        for (int v = 0; v < bank.V; ++v)            // a band group at a time: its state stays in registers
        {
            V4 acc = sum[v];
            for (int i = 0; i < n; ++i)
            {
                const V4 a = bank.tick(l, v, splat(x[i])), b = bank.tick(r, v, splat(y[i]));
                acc += a * a + b * b;
            }
            sum[v] = acc;
        }
    }
    // mean power per band since the last take
    void take(float* p, int n)
    {
        for (int i = 0; i < kBands; ++i) p[i] = 0.5f * sum[i / 4][i % 4] / (float)n;
        for (V4& s : sum) s = splat(0);
    }
};

struct Tame
{
    static constexpr int N = 40, V = N / 4, kTick = 32;
    BandBank<N> bank;
    BandBank<N>::State l, r;
    V4 c[V], dc[V], sum[V];
    float env[N], usual[N], cut[N], hz[N], focus[4][N];
    float att = 0, rise = 0, sr = 44100, narrow = 1;     // narrow: 1 = the bands do it, 0 = Ess's shelf does
    int at = 0;

    void prepare(double rate)
    {
        sr = (float)rate;
        bank.setup(rate, 180.0, std::pow(2.0, 1.0 / 6.0), 7.0);
        att = 1.0f - std::exp(-kTick / (0.004f * sr));
        rise = 1.0f - std::exp(-kTick / (2.0f * sr));
        for (int i = 0; i < N; ++i)
        {
            hz[i] = 180.0f * std::pow(2.0f, i / 6.0f);
            auto ramp = [&](float a, float b) { return std::min(1.0f, std::max(0.0f, std::log2(hz[i] / a) / std::log2(b / a))); };
            focus[0][i] = 0.45f + 0.55f * ramp(300, 1500);
            focus[1][i] = 1.0f - ramp(600, 1000);
            focus[2][i] = ramp(1300, 2200) * (1.0f - ramp(7000, 11000));
            focus[3][i] = ramp(3500, 5000);
        }
        reset();
    }
    void reset()
    {
        l.clear(); r.clear(); at = 0;
        for (int v = 0; v < V; ++v) c[v] = dc[v] = sum[v] = splat(0);
        for (int i = 0; i < N; ++i) { env[i] = 0; usual[i] = -200; cut[i] = 0; }
    }
    // x, y in place
    void run(float* x, float* y, int n, float amount, int mode, float releaseMs)
    {
        for (int pos = 0; pos < n;)
        {
            const int m = std::min(n - pos, kTick - at);
            float ox[kTick], oy[kTick];
            V4 sx[kTick], sy[kTick];
            for (int i = 0; i < m; ++i) sx[i] = sy[i] = splat(0);
            for (int v = 0; v < V; ++v)
            {
                V4 g = c[v], acc = sum[v];
                const V4 d = dc[v];
                for (int i = 0; i < m; ++i)
                {
                    const V4 a = bank.tick(l, v, splat(x[pos + i])), b = bank.tick(r, v, splat(y[pos + i]));
                    acc += a * a + b * b;
                    g += d;
                    sx[i] += g * a; sy[i] += g * b;
                }
                c[v] = g; sum[v] = acc;
            }
            for (int i = 0; i < m; ++i)
            {
                ox[i] = sx[i][0] + sx[i][1] + sx[i][2] + sx[i][3];
                oy[i] = sy[i][0] + sy[i][1] + sy[i][2] + sy[i][3];
                x[pos + i] = x[pos + i] + ox[i];
                y[pos + i] = y[pos + i] + oy[i];
            }
            pos += m; at += m;
            if (at == kTick) { at = 0; decide(amount, mode, releaseMs); }
        }
    }
    void decide(float amount, int mode, float releaseMs)
    {
        const float rel = 1.0f - std::exp(-kTick / (releaseMs * 0.001f * sr));
        float db[N], run[N + 1], g[N];
        run[0] = 0;
        for (int i = 0; i < N; ++i)
        {
            const float p = 0.5f * sum[i / 4][i % 4] / kTick;
            env[i] += (p > env[i] ? att : rel) * (p - env[i]);
            db[i] = powDb(env[i]);
            run[i + 1] = run[i] + db[i];
        }
        for (V4& s : sum) s = splat(0);
        narrow += 0.07f * ((mode == 3 ? 0.0f : 1.0f) - narrow);
        bool sounding = false;
        for (float x : db) sounding = sounding || x > -65.0f;
        const float thr = 10.0f - 7.0f * amount, slope = 0.6f + 0.4f * amount, most = 4.0f + 14.0f * amount;
        for (int i = 0; i < N; ++i)
        {
            // A ring stands out from the octave either side of it; the two bands next to it are its own skirts.
            const int a = std::max(0, i - 7), b = std::min(N, i + 8), x = std::max(0, i - 1), y = std::min(N, i + 2);
            float around = (run[b] - run[a] - (run[y] - run[x])) / (float)((b - a) - (y - x));
            if (mode == 3)
            {
                // An "s" is too wide to stand out from its neighbours: it stands out from this band's usual level.
                // Learned while anything sounds, so that a band which is empty between the S sounds counts as empty.
                const float lv = std::max(db[i], -75.0f);
                if (sounding) usual[i] = usual[i] < -150.0f ? lv : usual[i] + rise * (lv - usual[i]);
                around = std::min(around, usual[i]) - 1.0f;
            }
            const float over = db[i] - around - thr;
            const float want = (amount > 0.0f && over > 0.0f && db[i] > -72.0f) ? std::min(most, over * slope) * focus[mode][i] : 0.0f;
            cut[i] += (want > cut[i] ? 0.35f : 0.07f) * (want - cut[i]);
            g[i] = cut[i] > 0.01f ? 1.0f - std::exp2(-cut[i] * 0.166096f) : 0.0f;
        }
        // Neighbouring bands overlap. Where several are turned down together each does its share, or a wide cut would
        // take away more than there is and come out upside down.
        static const float lap[6] = {1.0f, 0.276f, 0.085f, 0.038f, 0.022f, 0.013f};
        for (int i = 0; i < N; ++i)
        {
            float share = g[i];
            for (int d = 1; d < 6; ++d) share += lap[d] * ((i >= d ? g[i - d] : 0.0f) + (i + d < N ? g[i + d] : 0.0f));
            const float to = g[i] > 0.0f ? -narrow * g[i] * g[i] / share : 0.0f;
            dc[i / 4][i % 4] = (to - c[i / 4][i % 4]) * (1.0f / kTick);
        }
    }
    // Ess: an S fills everything above 5 kHz, so one shelf takes it down, not the bands. How far, in dB.
    float ess() const
    {
        float a = 0, n = 0;
        for (int i = 0; i < N; ++i) if (hz[i] > 5000.0f && hz[i] < 12000.0f && hz[i] < 0.47f * sr) { a += cut[i]; ++n; }
        return n > 0 ? (1.0f - narrow) * a / n : 0.0f;
    }
    float deepest() const { float m = 0; for (float x : cut) m = std::max(m, x); return m; }
};

} // namespace snd
