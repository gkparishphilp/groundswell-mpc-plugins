// BearingsParts.h - what Bearings 2.1 adds to the head model: places, speakers, dance patterns, held moves.
//
// SPDX-License-Identifier: MIT
//
//   PlaceSpec / Walls  a place is a box of a given size round the listener. Each of its six surfaces gives one
//                      reflection (the image-source method): it arrives later, quieter and duller, from the
//                      direction of the mirrored sound, so the walls move as the sound does. The place also sets
//                      the room tail's length and colour, and what the sound travels through (water, a wall).
//   Crosstalk          for listening on speakers. Each ear also hears the other side's speaker; this takes that
//                      leak away by sending an opposite copy from the near speaker, recursively (the copy leaks
//                      too). It is held back at the very bottom and top, where it would cost level or be fragile.
//   DancePattern       sixteen steps of direction and near / far.
//   Whirl, Away        the two held moves: how far along each is, and how it comes home.

#ifndef BEARINGS_PARTS_H
#define BEARINGS_PARTS_H

#include "dsp/math.h"

#include <cmath>
#include <vector>

namespace bearings {

using mpc::dsp::clamp;
using mpc::dsp::flushDenormal;

// ---- places ----------------------------------------------------------------------------------------------------
struct PlaceSpec
{
    const char* name;
    float w, d, h;               // metres: across, front to back, floor to ceiling
    float side, ends, updown;    // how much of the sound each pair of surfaces gives back
    float wallHz;                // ...and how dull it comes back
    float rt, damp, tail;        // the tail: seconds at Room Size 40, its treble limit in Hz, its level
    float mediumHz, mediumQ, mediumGain;   // what the sound comes through (0 Hz = air)
    float itd;                   // sound travels over four times faster in water, so the ears agree more
    float wobble;                // slow drift in arrival time, seconds
};
enum PlaceIndex { kPlaceRoom = 0, kPlaceStudio, kPlaceHall, kPlaceCave, kPlaceStreet, kPlaceWater, kPlaceNextDoor, kNumPlaces };
constexpr PlaceSpec kPlaces[kNumPlaces] = {
    {"Room",       0.0f,  0.0f, 0.0f, 0.0f,  0.0f,  0.0f,  0.0f,    0.0f, 0.0f,    1.0f,  0.0f,   0.7f, 1.0f, 1.0f,  0.0f},   // Bearings 2.0's room
    {"Studio",     5.0f,  6.0f, 3.0f, 0.60f, 0.55f, 0.45f, 5000.0f, 0.38f, 5000.0f, 1.0f, 0.0f,   0.7f, 1.0f, 1.0f,  0.0f},
    {"Hall",      22.0f, 34.0f, 13.0f, 0.80f, 0.75f, 0.60f, 5500.0f, 2.40f, 5000.0f, 0.75f, 0.0f,  0.7f, 1.0f, 1.0f,  0.0f},
    {"Cave",      14.0f, 30.0f, 9.0f, 0.90f, 0.85f, 0.75f, 2600.0f, 4.80f, 2400.0f, 0.70f, 0.0f,  0.7f, 1.0f, 1.0f,  0.0f},
    {"Street",    13.0f, 60.0f, 9.0f, 0.90f, 0.70f, 0.0f,  4200.0f, 0.90f, 3500.0f, 0.45f, 0.0f,  0.7f, 1.0f, 1.0f,  0.0f},
    {"Underwater", 9.0f,  9.0f, 5.0f, 0.60f, 0.60f, 0.70f, 1000.0f, 2.20f, 900.0f,  0.90f, 650.0f, 0.8f, 1.2f, 0.35f, 0.0007f},
    {"Next Door",  4.5f,  5.0f, 2.6f, 0.50f, 0.50f, 0.40f, 800.0f,  0.50f, 1200.0f, 0.90f, 330.0f, 1.0f, 1.35f, 1.0f,  0.0f},
};

class Walls
{
public:
    static constexpr int kImages = 6;
    void prepare(double sampleRate)
    {
        sr_ = (float)sampleRate;
        int n = 16;
        while (n < (int)(0.42f * sr_)) n <<= 1;
        buf_.assign((size_t)n, 0.0f);
        mask_ = n - 1;
        reset();
    }
    void reset()
    {
        for (float& b : buf_) b = 0.0f;
        pos_ = 0; lp_[0] = lp_[1] = 0.0f; fresh_ = true;
    }
    void restart() { fresh_ = true; }   // a new place: jump to its walls (its level is at 0 when this happens)

    // The sound at x (right), y (up), f (front), r metres away. `direct` = how late it is already, samples.
    // `size` scales the box. Targets are reached over the next `steps` samples.
    void aim(const PlaceSpec& p, float x, float y, float f, float r, float direct, float size, float level, int steps)
    {
        const float hw = 0.5f * p.w * size, hd = 0.5f * p.d * size, hh = 0.5f * p.h * size;
        // The listener stands a little off centre, or opposite walls would answer at exactly the same moment.
        const float ox = 0.17f * hw, of = -0.11f * hd, oy = -0.2f * hh;
        const float sx = clamp(ox + x * r, -0.92f * hw, 0.92f * hw);
        const float sf = clamp(of + f * r, -0.92f * hd, 0.92f * hd);
        const float sy = clamp(oy + y * r, -0.92f * hh, 0.92f * hh);
        const float ix[kImages] = { -2.0f * hw - sx, 2.0f * hw - sx, sx, sx, sx, sx };
        const float jf[kImages] = { sf, sf, 2.0f * hd - sf, -2.0f * hd - sf, sf, sf };
        const float iy[kImages] = { sy, sy, sy, sy, 2.0f * hh - sy, -2.0f * hh - sy };
        const float rho[kImages] = { p.side, p.side, p.ends, p.ends, p.updown, p.updown };
        const float ref = 0.9f * std::fmin(p.w, p.d) * size, inv = 1.0f / (float)steps;
        const float ear = 0.0875f / 343.0f * sr_, maxStep = 0.06f * (float)steps, maxTap = (float)(mask_ - 3);
        for (int i = 0; i < kImages; ++i)
        {
            const float dx = ix[i] - ox, df = jf[i] - of, dy = iy[i] - oy;
            const float dist = std::sqrt(dx * dx + df * df + dy * dy) + 0.01f;
            const float lateral = dx / dist;
            const float late = direct + std::fmax(0.0f, dist - r) / 343.0f * sr_;
            const float g = 0.5f * level * rho[i] * std::fmin(1.0f, std::pow(ref / dist, 0.7f));
            const float th = std::asin(clamp(std::fabs(lateral), 0.0f, 1.0f));
            const float itd = ear * (th + std::sin(th));
            for (int e = 0; e < 2; ++e)
            {
                const float to = e == 0 ? -lateral : lateral;          // 1 = straight at this ear
                const float d = clamp(1.0f + late + (to < 0.0f ? itd : 0.0f), 1.0f, maxTap);
                const float a = g * (1.0f + 0.45f * to);
                Tap& t = tap_[i][e];
                if (fresh_) { t.d = d; t.g = a; t.dInc = t.gInc = 0.0f; }
                else { t.dInc = clamp(d - t.d, -maxStep, maxStep) * inv; t.gInc = (a - t.g) * inv; }
            }
        }
        c_ = 1.0f - std::exp(-6.2831853f * std::fmin(p.wallHz, 0.45f * sr_) / sr_);
        fresh_ = false;
    }
    void process(float in, float amount, float& l, float& r)
    {
        pos_ = (pos_ + 1) & mask_;
        buf_[(size_t)pos_] = in;
        float s[2] = { 0.0f, 0.0f };
        for (int i = 0; i < kImages; ++i)
            for (int e = 0; e < 2; ++e)
            {
                Tap& t = tap_[i][e];
                t.d += t.dInc; t.g += t.gInc;
                const int k = (int)t.d;
                const float fr = t.d - (float)k;
                const float a = buf_[(size_t)((pos_ - k) & mask_)], b = buf_[(size_t)((pos_ - k - 1) & mask_)];
                s[e] += t.g * (a + (b - a) * fr);
            }
        for (int e = 0; e < 2; ++e) lp_[e] = flushDenormal(lp_[e] + c_ * (s[e] - lp_[e]));
        l += amount * lp_[0];
        r += amount * lp_[1];
    }
    float delayOf(int image, int ear) const { return tap_[image][ear].d; }   // for the tests
    float gainOf(int image, int ear) const { return tap_[image][ear].g; }

private:
    struct Tap { float d = 1.0f, dInc = 0.0f, g = 0.0f, gInc = 0.0f; };
    Tap tap_[kImages][2];
    std::vector<float> buf_;
    int mask_ = 0, pos_ = 0;
    float lp_[2] = {}, c_ = 1.0f, sr_ = 44100.0f;
    bool fresh_ = true;
};

// ---- speakers --------------------------------------------------------------------------------------------------
class Crosstalk
{
public:
    static constexpr float kStrength = 0.70f;   // of the leak: all of it would boost the sides far too much
    static constexpr float kMakeup = 1.12f;
    // The leak: how much later and duller the far ear hears a speaker than the near one, as a first-order filter.
    void set(float delaySamples, float b0, float b1, float a1, double sampleRate)
    {
        delay_ = clamp(delaySamples, 1.0f, 250.0f);
        b0_ = b0; b1_ = b1; a1_ = a1;
        hp_ = 1.0f - std::exp(-6.2831853f * 220.0f / (float)sampleRate);
        lpc_ = 1.0f - std::exp(-6.2831853f * std::fmin(9000.0f, 0.45f * (float)sampleRate) / (float)sampleRate);
    }
    void reset()
    {
        for (auto& b : buf_) for (float& v : b) v = 0.0f;
        for (int e = 0; e < 2; ++e) x1_[e] = y1_[e] = low_[e] = lp_[e] = 0.0f;
        pos_ = 0;
    }
    void process(float& l, float& r)
    {
        const float in[2] = { l, r };
        float out[2];
        const int k = (int)delay_;
        const float fr = delay_ - (float)k;
        for (int e = 0; e < 2; ++e)
        {
            const float* other = buf_[1 - e];                    // what the other speaker played a moment ago
            const float a = other[(pos_ - k + 256) & 255], b = other[(pos_ - k - 1 + 256) & 255];
            const float x = a + (b - a) * fr;
            const float y = flushDenormal(b0_ * x + b1_ * x1_[e] - a1_ * y1_[e]);
            x1_[e] = x; y1_[e] = y;
            low_[e] = flushDenormal(low_[e] + hp_ * (y - low_[e]));
            lp_[e] = flushDenormal(lp_[e] + lpc_ * (y - low_[e] - lp_[e]));
            out[e] = in[e] - kStrength * lp_[e];
        }
        buf_[0][pos_] = out[0]; buf_[1][pos_] = out[1];
        pos_ = (pos_ + 1) & 255;
        l = kMakeup * out[0]; r = kMakeup * out[1];
    }

private:
    float buf_[2][256] = {};
    int pos_ = 0;
    float delay_ = 12.0f, b0_ = 1.0f, b1_ = 0.0f, a1_ = 0.0f, hp_ = 0.03f, lpc_ = 1.0f;
    float x1_[2] = {}, y1_[2] = {}, low_[2] = {}, lp_[2] = {};
};

// ---- dance -----------------------------------------------------------------------------------------------------
struct DanceSpot { float az, inout; };           // degrees (+ = right), and -1 near .. +1 far
struct DancePattern { const char* name; DanceSpot step[16]; };
constexpr int kNumDances = 8;
constexpr DancePattern kDances[kNumDances] = {
    {"Answer",   {{-70,0},{-70,0},{-70,0},{-70,0}, {70,0},{70,0},{70,0},{70,0}, {-70,0},{-70,0},{70,0},{70,0}, {-70,0},{70,0},{-70,0},{70,0}}},
    {"Corners",  {{-45,0},{45,0},{135,0},{-135,0}, {-45,0},{45,0},{135,0},{-135,0}, {-45,0},{45,0},{135,0},{-135,0}, {-45,0},{135,0},{45,0},{-135,0}}},
    {"Front-Back", {{0,-.5f},{0,-.5f},{180,.5f},{0,-.5f}, {0,-.5f},{180,.5f},{0,-.5f},{180,.5f}, {0,-.5f},{0,-.5f},{180,.5f},{0,-.5f}, {0,-.5f},{180,.5f},{180,.5f},{180,.5f}}},
    {"Stairs",   {{0,-1},{22.5f,-.87f},{45,-.73f},{67.5f,-.6f}, {90,-.47f},{112.5f,-.33f},{135,-.2f},{157.5f,-.07f},
                  {180,.07f},{-157.5f,.2f},{-135,.33f},{-112.5f,.47f}, {-90,.6f},{-67.5f,.73f},{-45,.87f},{-22.5f,1}}},
    {"Ripple",   {{0,-1},{35,-.8f},{-35,-.8f},{70,-.5f}, {-70,-.5f},{105,-.1f},{-105,-.1f},{140,.3f}, {-140,.3f},{180,.7f},{180,1},{140,.3f}, {-140,.3f},{70,-.5f},{-70,-.5f},{0,-1}}},
    {"Gallop",   {{-80,-.4f},{0,.4f},{0,.4f},{80,-.4f}, {0,.4f},{0,.4f},{-80,-.4f},{0,.4f}, {80,-.4f},{0,.4f},{0,.4f},{-80,-.4f}, {0,.4f},{0,.4f},{80,-.4f},{0,.4f}}},
    {"Near-Far", {{-30,-1},{30,1},{-30,-.6f},{30,1}, {30,-1},{-30,1},{30,-.6f},{-30,1}, {-30,-1},{30,1},{-30,-.6f},{30,1}, {30,-1},{-30,1},{-90,-1},{90,-1}}},
    {"Shuffle",  {{20,-.3f},{-110,.4f},{75,-.8f},{160,.2f}, {-40,-.5f},{95,.7f},{-150,0},{-15,-1}, {125,.3f},{-85,-.6f},{40,.9f},{-170,.1f}, {60,-.2f},{-60,-.9f},{145,.5f},{-100,-.4f}}},
};

// ---- the held moves --------------------------------------------------------------------------------------------
// Whirl: winds up while held; on release it slows down over `home` seconds and stops exactly where it began.
struct Whirl
{
    float amount = 0.0f;      // 0..1: how far in the spiral is
    double turns = 0.0;       // how far round it has gone (whole turns are home)
    void reset() { amount = 0.0f; turns = 0.0; from_ = 0.0f; left_ = 0.0; s_ = 1.0f; held_ = false; }
    bool active() const { return held_ || s_ < 1.0f; }
    void tick(bool hold, float dt, float windUp, float topSpeed, float home)
    {
        if (hold)
        {
            if (!held_) { turns -= std::floor(turns); held_ = true; }
            amount = std::fmin(1.0f, amount + dt / std::fmax(windUp, 0.05f));
            speed_ = topSpeed * (0.08f + 0.92f * amount * amount);
            turns += (double)(speed_ * dt);
            if (turns > 1.0e6) turns -= 1.0e6;
            return;
        }
        if (held_)
        {
            // An ease-out that starts at the present speed covers speed x time / 3; round that to end at home.
            held_ = false;
            const float frac = (float)(turns - std::floor(turns));
            left_ = (double)(std::floor(speed_ * home / 3.0f + frac + 0.5f) - frac);
            from_ = amount;
            s_ = 0.0f;
        }
        if (s_ < 1.0f)
        {
            s_ = std::fmin(1.0f, s_ + dt / std::fmax(home, 0.05f));
            const float q = 1.0f - s_;
            turns = -left_ * (double)(q * q * q);
            amount = from_ * q * q;
            if (s_ >= 1.0f) { turns = 0.0; amount = 0.0f; }
        }
    }

private:
    float from_ = 0.0f, s_ = 1.0f, speed_ = 0.0f;
    double left_ = 0.0;
    bool held_ = false;
};

// Send Away: 0 = here .. 1 = gone, eased at both ends.
struct Away
{
    float pos = 0.0f;
    void reset() { pos = 0.0f; }
    void tick(bool hold, float dt, float out, float home)
    {
        pos = hold ? std::fmin(1.0f, pos + dt / std::fmax(out, 0.05f)) : std::fmax(0.0f, pos - dt / std::fmax(home, 0.05f));
    }
    float amount() const { return pos * pos * (3.0f - 2.0f * pos); }
};

} // namespace bearings

#endif
