// SampleSet.h - the recordings Chromatic Sample Player plays: zones, their loop points, and loading them.
//
// SPDX-License-Identifier: MIT
//
//   Zone    one recording and the note it was recorded at (its root). Kept as 16-bit audio with its own peak scale, plus
//           three copies at half, quarter and eighth rate. Notes far above the root read a slower copy, so playing one
//           sample all the way up the keyboard does not fill with aliasing.
//   Sound   the zones of one instrument. No ranges are stored: a note plays the zone with the nearest root, and a tie goes
//           to the higher one (pitching down sounds more natural than up). Adding a sample can only improve the map.
//
// Everything here allocates or reads files: never call it from process(), except Sound::nearest().

#ifndef CHROMATIC_PLAYER_SAMPLE_SET_H
#define CHROMATIC_PLAYER_SAMPLE_SET_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#if defined(__EMSCRIPTEN__)
  #define CSP_NO_FILES 1         // the web build has no Content folder and no threads: the host hands over the audio
#else
  #include "dsp/wav.h"
  #if defined(_WIN32)
    #include <windows.h>
  #else
    #include <dirent.h>
    #include <sys/stat.h>
  #endif
#endif

namespace player {

constexpr int kLevels = 4, kPad = 4;
constexpr int kMaxZones = 32, kMaxSeconds = 60;
#if defined(CSP_NO_FILES)
constexpr size_t kMaxSamples = 12000000;     // per instance, all channels: about 45 MB with the slower copies
#else
constexpr size_t kMaxSamples = 24000000;     // about 90 MB
#endif

// The folders in Content/Sounds, in order from 1. The web build can't list them, so the Sound knob reads its names here and
// the host hands over the recordings (README, "For a host that hands over samples").
constexpr const char* kStarterNames[] = {"Tine Keys", "Vibes", "Marimba", "Kalimba", "Nylon Pluck", "Music Box", "Drawbar Organ",
                                         "String Machine", "Breath Choir", "Soft Brass", "Cello", "Minor Stab"};
constexpr int kNumStarters = 12;

constexpr double kAutoFade = 0.04;          // s: the longest crossfade in an Auto loop, inside the stretch that was compared
constexpr float kMatchGuess = 0.6f;          // for loop points somebody else chose

struct Zone
{
    int root = 60;
    double rate = 44100.0;
    float scale = 1.0f;                       // int16 -> float
    size_t frames = 0;
    int channels = 1;
    std::vector<int16_t> data[2][kLevels];    // kPad guard samples at each end
    double loopStart = 0.0, loopEnd = 0.0;    // from the file, or found by findLoop(); end 0: none
    float match = kMatchGuess;                // how alike the two ends of the loop are, 0..1: sets the crossfade's shape

    const int16_t* at(int ch, int level) const { return data[ch][level].data() + kPad; }
    size_t samples() const { return frames * (size_t)channels; }
};
using ZonePtr = std::shared_ptr<const Zone>;

struct Entry { ZonePtr zone; double loopStart = 0.0, loopEnd = 0.0; float match = kMatchGuess; };

constexpr int kHostSound = 0;                 // Sound::number of samples the host handed over

struct Sound
{
    int number = 0;                           // 1..32 a folder, kHostSound the host's
    std::vector<Entry> zones;
    const Entry* nearest(int note) const
    {
        const Entry* best = nullptr;
        int bd = 1000;
        for (const Entry& e : zones)
        {
            const int d = std::abs(note - e.zone->root);
            if (d < bd || (d == bd && e.zone->root > best->zone->root)) { bd = d; best = &e; }
        }
        return best;
    }
};

// ----- building a zone ------------------------------------------------------------------------------
// Halves the rate with a 31-tap half-band low-pass (its even taps are zero, so it costs 8 multiplies).
inline std::vector<int16_t> halve(const std::vector<int16_t>& in)
{
    static const std::vector<float> c = []
    {
        std::vector<float> h; float sum = 0.0f;
        for (int k = 1; k <= 15; k += 2)
        {
            const float x = (float)k, w = 0.42f + 0.5f * std::cos(3.14159265f * x / 16.0f) + 0.08f * std::cos(6.2831853f * x / 16.0f);
            h.push_back(((k & 2) != 0 ? -1.0f : 1.0f) / (3.14159265f * x) * w); sum += 2.0f * h.back();
        }
        for (float& v : h) v *= 0.5f / sum;
        return h;
    }();
    const long n = (long)in.size() - 2 * kPad, m = (n + 1) / 2;
    std::vector<int16_t> out((size_t)(m + 2 * kPad), 0);
    const int16_t* p = in.data() + kPad;
    const auto x = [&](long i) { return i < 0 || i >= n ? 0.0f : (float)p[i]; };
    for (long i = 0; i < m; ++i)
    {
        const long j = 2 * i;
        float y = 0.5f * x(j);
        for (int t = 0; t < 8; ++t) y += c[(size_t)t] * (x(j - (2 * t + 1)) + x(j + (2 * t + 1)));
        out[(size_t)(i + kPad)] = (int16_t)std::lround(std::max(-32767.0f, std::min(32767.0f, y)));
    }
    return out;
}

// Looks for a stretch that can repeat without being noticed: two places that match in shape and in loudness, near the end
// of the part that is still loud. Longer is better, because a sound that moves (strings, a choir) goes dead in a short loop,
// so length can outweigh a poorer match; but not a difference in level, which would make a decaying sound pump. Searches
// the eighth-rate copy, then lines the join up to the sample at the full rate.
inline void findLoop(Zone& z)
{
    z.loopStart = z.loopEnd = 0.0;
    const double r8 = z.rate / 8.0;
    const long n = (long)z.data[0][3].size() - 2 * kPad;
    if ((double)n < 0.12 * r8) return;
    std::vector<float> x((size_t)n);
    std::vector<double> e((size_t)n + 1, 0.0);
    for (long i = 0; i < n; ++i)
    {
        x[(size_t)i] = (float)z.at(0, 3)[i] + (z.channels > 1 ? (float)z.at(1, 3)[i] : 0.0f);
        e[(size_t)i + 1] = e[(size_t)i] + (double)x[(size_t)i] * x[(size_t)i];
    }
    const long half = std::max(8L, (long)(0.03 * r8)), w = 2 * half;       // compares 60 ms around each point
    const auto energy = [&](long c) { return e[(size_t)(c + half)] - e[(size_t)(c - half)]; };
    double top = 0.0;
    for (long c = half; c + half <= n; c += half) top = std::max(top, energy(c));
    if (top < 1.0) return;
    long attack = half;                                                     // over once half the full power is there
    while (energy(attack) < 0.5 * top && attack + 2 * half <= n) attack += half;
    long end = half;
    for (long c = half; c + half <= n; c += half) if (energy(c) > 0.04 * top) end = c;                // -14 dB
    end = std::min(end, std::min(n - half, (long)(0.94 * (double)n)));
    const long minLag = std::max(8L, (long)(0.012 * r8));
    end = std::max(end, std::min(n - half, attack + 4 * minLag));                                    // clear of the attack
    const long maxLag = std::min((long)(1.2 * r8), end - half);
    double best = -1.0e9, match = 0.0; long bestLag = 0;
    const double eEnd = energy(end) + 1.0e-9;
    for (long lag = minLag; lag <= maxLag; ++lag)
    {
        const long s = end - lag;
        if (s < attack && lag > minLag) break;                          // not back into the attack
        double c = 0.0;
        for (long i = 0; i < w; ++i) c += (double)x[(size_t)(end - half + i)] * x[(size_t)(s - half + i)];
        const double es = energy(s) + 1.0e-9;
        const double r = c / std::sqrt(eEnd * es);
        const double score = r - 0.3 * std::fabs(std::log(es / eEnd)) + 0.4 * std::min(1.0, (double)lag / (0.7 * r8));
        if (score > best) { best = score; bestLag = lag; match = r; }
    }
    if (bestLag == 0) return;
    // Full rate: the lag to the sample
    const long E = end * 8, lag0 = bestLag * 8, W = (long)(0.012 * z.rate);
    const int16_t* p = z.at(0, 0);
    const long N = (long)z.frames;
    double bestR = -1.0e18; long lag = lag0;
    for (long l = lag0 - 10; l <= lag0 + 10; ++l)
    {
        double c = 0.0, a = 1.0e-9;
        for (long i = -W; i < W; ++i)
        {
            const long i1 = E + i, i0 = E + i - l;
            if (i0 < 0 || i1 >= N) continue;
            c += (double)p[i1] * p[i0]; a += (double)p[i0] * p[i0];
        }
        const double r = c / std::sqrt(a);
        if (r > bestR) { bestR = r; lag = l; }
    }
    if (E - lag < 0 || E > N) return;
    z.loopStart = (double)(E - lag); z.loopEnd = (double)E; z.match = (float)std::max(0.0, std::min(1.0, match));
}

// Copies planar float audio into a new zone. Null when there is nothing to play.
inline std::shared_ptr<Zone> makeZone(const float* const* ch, int channels, size_t frames, double rate, int root)
{
    auto z = std::make_shared<Zone>();
    z->rate = std::max(1000.0, std::min(384000.0, rate));
    z->frames = std::min(frames, (size_t)(z->rate * kMaxSeconds));
    z->channels = channels > 1 && ch[1] != nullptr ? 2 : 1;
    z->root = root;
    if (z->frames < 16) return nullptr;
    float peak = 0.0f;
    for (int c = 0; c < z->channels; ++c)
        for (size_t i = 0; i < z->frames; ++i) { const float a = std::fabs(ch[c][i]); if (a > peak && a < 1.0e6f) peak = a; }   // a NaN fails the test
    if (peak < 1.0e-9f) peak = 1.0f;
    const float g = 32000.0f / peak;                                        // room for the half-band filter to overshoot
    z->scale = 1.0f / g;
    for (int c = 0; c < z->channels; ++c)
    {
        std::vector<int16_t>& d = z->data[c][0];
        d.assign(z->frames + 2 * kPad, 0);
        for (size_t i = 0; i < z->frames; ++i)
        {
            const float v = ch[c][i] * g;
            // The loudest sample lands on 32000 give or take the rounding: leave room for it, or it turns into a click.
            d[i + kPad] = v > -32001.0f && v < 32001.0f ? (int16_t)std::lround(v) : (int16_t)0;     // 0: not a number, or absurd
        }
        for (int l = 1; l < kLevels; ++l) z->data[c][l] = halve(z->data[c][l - 1]);
    }
    return z;
}

// What plays when there are no samples at all: two seconds of a plain, slowly darkening tone at C3.
inline Sound* fallbackSound(int number)
{
    const double rate = 32000.0;
    std::vector<float> x((size_t)(2.0 * rate));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double)i / rate; double y = 0.0;
        for (int h = 1; h <= 8; ++h) y += std::sin(6.283185307 * 261.6256 * h * t) * std::exp(-t * (0.5 + 0.9 * h)) / (h * h);
        x[i] = (float)(0.6 * y * std::min(1.0, t * 500.0) * std::min(1.0, (2.0 - t) * 20.0));
    }
    const float* ch[1] = { x.data() };
    auto z = makeZone(ch, 1, x.size(), rate, 60);
    findLoop(*z);
    Sound* s = new Sound();
    s->number = number;
    s->zones.push_back({z, z->loopStart, z->loopEnd, z->match});
    return s;
}

// The last note name in a file name, as a MIDI note, or -1: "Piano C#4.wav" is 73. C3 is 60, as on the MPC.
inline int noteInName(const std::string& name)
{
    static const int semis[7] = {9, 11, 0, 2, 4, 5, 7};                     // A..G
    int found = -1;
    const auto word = [&](size_t i) { return i < name.size() && std::isalnum((unsigned char)name[i]); };
    for (size_t i = 0; i < name.size(); ++i)
    {
        const int l = std::toupper((unsigned char)name[i]) - 'A';
        if (l < 0 || l > 6 || (i > 0 && word(i - 1))) continue;
        size_t j = i + 1; int n = semis[l];
        if (j < name.size() && (name[j] == '#' || name[j] == 's')) { ++n; ++j; }
        else if (j < name.size() && name[j] == 'b') { --n; ++j; }
        const bool minus = j + 1 < name.size() && name[j] == '-' && std::isdigit((unsigned char)name[j + 1]);
        if (minus) ++j;
        if (j >= name.size() || !std::isdigit((unsigned char)name[j]) || word(j + 1)) continue;
        const int oct = (name[j] - '0') * (minus ? -1 : 1), note = (oct + 2) * 12 + n;
        if (note >= 0 && note <= 127) found = note;
    }
    return found;
}

// ----- files ----------------------------------------------------------------------------------------
#if !defined(CSP_NO_FILES)
inline std::vector<std::string> listFolder(const std::string& dir, bool folders)
{
    std::vector<std::string> out;
#if defined(_WIN32)
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "/*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::string n = fd.cFileName;
        if (n.empty() || n[0] == '.') continue;
        if (((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == folders) out.push_back(n);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR* d = opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = readdir(d))
    {
        const std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;                             // also skips macOS "._" files
        struct stat st;
        if (stat((dir + "/" + n).c_str(), &st) != 0) continue;
        if ((S_ISDIR(st.st_mode) != 0) == folders) out.push_back(n);
    }
    closedir(d);
#endif
    std::sort(out.begin(), out.end());
    return out;
}

// The root note and the first loop a WAV can carry in its "smpl" chunk.
struct SamplerChunk { int note = -1; double start = 0.0, end = 0.0; };
inline SamplerChunk readSamplerChunk(const std::vector<uint8_t>& d)
{
    SamplerChunk s;
    const auto u32 = [&](size_t p) { return (uint32_t)d[p] | (uint32_t)d[p + 1] << 8 | (uint32_t)d[p + 2] << 16 | (uint32_t)d[p + 3] << 24; };
    for (size_t p = 12; p + 8 <= d.size();)
    {
        const size_t len = u32(p + 4), body = p + 8;
        if (len > d.size() - body) break;
        if (std::memcmp(d.data() + p, "smpl", 4) == 0 && len >= 36)
        {
            if (u32(body + 12) <= 127) s.note = (int)u32(body + 12);
            if (u32(body + 28) > 0 && len >= 60) { s.start = u32(body + 44); s.end = (double)u32(body + 48) + 1.0; }   // the end frame is played
            break;
        }
        p = body + len + (len & 1u);
    }
    return s;
}

inline bool isWav(const std::string& n)
{
    if (n.size() < 5) return false;
    std::string e = n.substr(n.size() - 4);
    for (char& c : e) c = (char)std::tolower((unsigned char)c);
    return e == ".wav";
}
inline bool startsWithNumber(const std::string& f, int number) { return std::isdigit((unsigned char)f[0]) && std::atoi(f.c_str()) == number; }
inline std::string soundsFolder() { return mpc::contentPath("Sounds"); }

inline Sound* loadSound(int number)
{
    const std::string rootDir = soundsFolder();
    const std::vector<std::string> folders = listFolder(rootDir, true);
    if (folders.empty()) return fallbackSound(number);
    Sound* s = new Sound();
    s->number = number;
    size_t total = 0;
    for (const std::string& f : folders)
    {
        if (!startsWithNumber(f, number)) continue;
        for (const std::string& w : listFolder(rootDir + "/" + f, false))
        {
            if (!isWav(w) || (int)s->zones.size() >= kMaxZones) continue;
            std::vector<uint8_t> bytes;
            ::dsp::WavData wav;
            if (!mpc::readFile(rootDir + "/" + f + "/" + w, bytes) || !::dsp::parseWav(bytes, wav) || wav.numFrames() == 0) continue;
            const SamplerChunk chunk = readSamplerChunk(bytes);
            int note = noteInName(w.substr(0, w.size() - 4));
            if (note < 0) note = chunk.note >= 0 ? chunk.note : 60;
            bool taken = false;
            for (const Entry& e : s->zones) taken = taken || e.zone->root == note;
            if (taken) continue;                                            // one recording per note: the first by name
            const float* ch[2] = { wav.channels[0].data(), wav.numChannels() > 1 ? wav.channels[1].data() : nullptr };
            auto z = makeZone(ch, wav.numChannels(), wav.numFrames(), wav.sampleRate, note);
            if (!z || total + z->samples() > kMaxSamples) continue;
            total += z->samples();
            if (chunk.end > chunk.start + 1.0 && chunk.end <= (double)z->frames) { z->loopStart = chunk.start; z->loopEnd = chunk.end; }
            else findLoop(*z);
            s->zones.push_back({z, z->loopStart, z->loopEnd, z->match});
        }
        break;
    }
    return s;
}
#else
inline Sound* loadSound(int number) { return fallbackSound(number); }
#endif

} // namespace player

#endif
