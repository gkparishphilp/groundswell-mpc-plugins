// Soundings' filters: second-order sections whose response follows the analogue curve all the way up.
// The usual digital EQ squeezes its bells and shelves together near the top of the range ("cramping"). These
// place the poles by impulse invariance and then choose the zeros so that the gain is right at 0 Hz, at the
// band's own frequency and at the very top (after M. Vicanek, "Matched Second Order Digital Filters").
// No delay, and no oversampling needed.
#pragma once
#include <algorithm>
#include <cmath>

namespace snd {

constexpr double kPiD = 3.14159265358979323846;

struct Coef
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    // |H|^2 at w, through p = sin^2(w/2): cheap enough to draw the curve with.
    double mag2(double p) const
    {
        const double p0 = 1.0 - p, p2 = 4.0 * p0 * p;
        const double B0 = (b0 + b1 + b2) * (b0 + b1 + b2), B1 = (b0 - b1 + b2) * (b0 - b1 + b2), B2 = -4.0 * b0 * b2;
        const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4.0 * a2;
        return std::max(0.0, B0 * p0 + B1 * p + B2 * p2) / std::max(1e-30, A0 * p0 + A1 * p + A2 * p2);
    }
};

// Poles at wp with damping z (1 / 2Q); |H|^2 is h0 at DC, hm at wm and h1 at the top.
inline Coef matched(double wp, double z, double h0, double wm, double hm, double h1)
{
    Coef c;
    const double e = std::exp(-z * wp);
    c.a1 = -2.0 * e * (z <= 1.0 ? std::cos(std::sqrt(1.0 - z * z) * wp) : std::cosh(std::sqrt(z * z - 1.0) * wp));
    c.a2 = e * e;
    const double A0 = (1 + c.a1 + c.a2) * (1 + c.a1 + c.a2), A1 = (1 - c.a1 + c.a2) * (1 - c.a1 + c.a2), A2 = -4.0 * c.a2;
    const double s = std::sin(0.5 * wm), p = s * s, p0 = 1.0 - p, p2 = 4.0 * p0 * p;
    const double B0 = A0 * h0, B1 = A1 * h1;
    const double B2 = (hm * (A0 * p0 + A1 * p + A2 * p2) - B0 * p0 - B1 * p) / p2;
    const double r0 = std::sqrt(B0), r1 = std::sqrt(B1), W = 0.5 * (r0 + r1);
    c.b0 = 0.5 * (W + std::sqrt(std::max(0.0, W * W + B2)));
    c.b1 = 0.5 * (r0 - r1);
    c.b2 = c.b0 > 1e-12 ? -B2 / (4.0 * c.b0) : 0.0;
    return c;
}

// The same filter upside down. Ours always have their zeros inside the circle, so this is stable.
inline Coef inverse(const Coef& c)
{
    const double g = 1.0 / c.b0;
    return {g, c.a1 * g, c.a2 * g, c.b1 * g, c.b2 * g};
}

inline double analogBell2(double r, double A, double q)        // r = w / w0, gain A^2
{
    const double a = (1 - r * r) * (1 - r * r), n = r * A / q, d = r / (A * q);
    return (a + n * n) / (a + d * d);
}
inline Coef bell(double w0, double db, double q)
{
    if (std::fabs(db) < 1e-4) return {};
    const double A = std::pow(10.0, std::fabs(db) / 40.0);
    const Coef c = matched(w0, 0.5 / (A * q), 1.0, w0, A * A * A * A, analogBell2(kPiD / w0, A, q));
    return db > 0 ? c : inverse(c);
}
// Designed as the cut, whose poles sit below w0 and so never pass the top of the range; a boost is its inverse.
inline Coef highShelf(double w0, double db, double q)
{
    if (std::fabs(db) < 1e-4) return {};
    const double A = std::pow(10.0, -std::fabs(db) / 40.0), k = std::sqrt(A) / q;
    auto h2 = [&](double w) {
        const double r = w / w0, r2 = r * r, n = 1 - A * r2, d = A - r2;
        return A * A * (n * n + k * k * r2) / (d * d + k * k * r2);
    };
    const double wp = w0 * std::sqrt(A);
    const Coef c = matched(wp, 0.5 / q, 1.0, wp, h2(wp), h2(kPiD));
    return db < 0 ? c : inverse(c);
}
inline Coef lowShelf(double w0, double db, double q)
{
    if (std::fabs(db) < 1e-4) return {};
    const double A = std::pow(10.0, std::fabs(db) / 40.0), k = std::sqrt(A) / q;
    auto h2 = [&](double w) {
        const double r = w / w0, r2 = r * r, n = A - r2, d = 1 - A * r2;
        return A * A * (n * n + k * k * r2) / (d * d + k * k * r2);
    };
    const double wp = w0 / std::sqrt(A);
    const Coef c = matched(wp, 0.5 / q, A * A * A * A, wp, h2(wp), h2(kPiD));
    return db > 0 ? c : inverse(c);
}
inline Coef highPass(double w0, double q)
{
    auto h2 = [&](double w) { const double r = w / w0, r2 = r * r; return r2 * r2 / ((1 - r2) * (1 - r2) + r2 / (q * q)); };
    return matched(w0, 0.5 / q, 0.0, w0, q * q, h2(kPiD));
}
inline Coef lowPass(double w0, double q)
{
    auto h2 = [&](double w) { const double r = w / w0, r2 = r * r; return 1.0 / ((1 - r2) * (1 - r2) + r2 / (q * q)); };
    return matched(w0, 0.5 / q, 1.0, w0, q * q, h2(kPiD));
}

// The same filter as a state-variable one (trapezoidal integrators). What it remembers does not depend on its settings,
// so they can move while it sounds without a zipper.
struct Svf
{
    double a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;

    static Svf from(const Coef& c)
    {
        const double lo = 1 + c.a1 + c.a2, hi = 1 - c.a1 + c.a2;
        if (lo < 1e-14 || hi < 1e-14) return {};
        const double g = std::sqrt(lo / hi), D = 4.0 / hi, k = (1 - c.a2) * D / (2 * g);
        const double mh = (c.b0 - c.b1 + c.b2) * D * 0.25, mb = (c.b0 - c.b2) * D * 0.5 / g, ml = (c.b0 + c.b1 + c.b2) * D * 0.25 / (g * g);
        Svf s;
        s.a1 = 1.0 / D; s.a2 = g * s.a1; s.a3 = g * s.a2;
        s.m0 = mh; s.m1 = mb - mh * k; s.m2 = ml - mh;
        return s;
    }
};

// One section on two channels (mid and side). Doubles, because a 24-bit float is noisy at 30 Hz.
struct Section
{
    Coef c;                     // what it is heading for: the curve on the screen
    Svf now, next;
    bool moving = false, on = false;
    double c1[2] = {0, 0}, c2[2] = {0, 0};

    void clear() { c1[0] = c1[1] = c2[0] = c2[1] = 0; }
    void jump(const Coef& k) { c = k; now = next = Svf::from(k); moving = false; }
    void glide(const Coef& k) { c = k; next = Svf::from(k); moving = true; }      // over the next block
    void arrived() { now = next; moving = false; }                               // after both channels have run
    void run(double* x, int n, int ch)
    {
        Svf s = now;
        double i1 = c1[ch], i2 = c2[ch];
        if (!moving)
            for (int i = 0; i < n; ++i) x[i] = tick(s, x[i], i1, i2);
        else
        {
            const double r = 1.0 / n;
            const Svf d = {(next.a1 - s.a1) * r, (next.a2 - s.a2) * r, (next.a3 - s.a3) * r, (next.m0 - s.m0) * r, (next.m1 - s.m1) * r, (next.m2 - s.m2) * r};
            for (int i = 0; i < n; ++i)
            {
                s.a1 += d.a1; s.a2 += d.a2; s.a3 += d.a3; s.m0 += d.m0; s.m1 += d.m1; s.m2 += d.m2;
                x[i] = tick(s, x[i], i1, i2);
            }
        }
        c1[ch] = std::fabs(i1) < 1e-20 ? 0 : i1;
        c2[ch] = std::fabs(i2) < 1e-20 ? 0 : i2;
    }
    static double tick(const Svf& s, double x, double& i1, double& i2)
    {
        const double v3 = x - i2, v1 = s.a1 * i1 + s.a2 * v3, v2 = i2 + s.a2 * i1 + s.a3 * v3;
        i1 = 2 * v1 - i1; i2 = 2 * v2 - i2;
        return s.m0 * x + s.m1 * v1 + s.m2 * v2;
    }
};

} // namespace snd
