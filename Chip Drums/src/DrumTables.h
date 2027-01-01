// DrumTables.h - how a C64 makes a drum: change one oscillator's wave and pitch every video frame.
//
// SPDX-License-Identifier: MIT
//
// Written for this plugin. art/make_art.py reads this file for the pictures, so run it again after a change here.

#ifndef CHIP_DRUMS_TABLES_H
#define CHIP_DRUMS_TABLES_H

#include "Chip.h"

namespace chipsound {

enum { kOwnWave = 0, kRest = kNumWaves };                   // in a step: 0 is the drum's own Wave, kRest is silence
struct Step { int wave, note, frames; };                    // note: semitones from the drum's pitch, scaled by Bend
struct Table { const char* name; int count, loop; Step step[8]; };      // loop: the step to go back to, -1 = stay on the last

// The hat's own pitch is two octaves above the others', so the hat tables are written lower.
// Positions in the Table choice list: permanent, add at the end. 0 is Steady and 1 is the player's own; these follow.
static const Table kTables[] = {
    {"Kick",       8, -1, {{kNoise, 40, 1}, {kPulse, 26, 1}, {0, 16, 1}, {0, 9, 1}, {0, 4, 1}, {0, 0, 2}, {0, -3, 2}, {0, -5, 1}}},
    {"Punch",      5, -1, {{kPulse, 31, 1}, {0, 17, 1}, {0, 7, 1}, {0, 2, 1}, {0, 0, 1}}},
    {"Click Kick", 4, -1, {{kNoise, 52, 1}, {0, 12, 1}, {0, 3, 1}, {0, 0, 1}}},
    {"Sub Drop",   8, -1, {{kPulse, 24, 1}, {0, 15, 1}, {0, 9, 2}, {0, 5, 2}, {0, 2, 3}, {0, 0, 4}, {0, -2, 6}, {0, -4, 1}}},
    {"Buzz Kick",  6, -1, {{kNoise, 43, 1}, {kSawPulse, 24, 1}, {kSawPulse, 12, 1}, {kPulse, 5, 1}, {0, 2, 1}, {0, 0, 1}}},
    {"Snare",      6,  4, {{kNoise, 44, 1}, {kPulse, 16, 1}, {kPulse, 11, 1}, {kNoise, 38, 1}, {kNoise, 41, 1}, {kNoise, 36, 1}}},
    {"Crack",      4, -1, {{kNoise, 56, 1}, {0, 14, 1}, {kNoise, 50, 1}, {kNoise, 46, 1}}},
    {"Fat Snare",  7,  5, {{kNoise, 40, 1}, {0, 9, 1}, {0, 5, 1}, {0, 2, 1}, {kNoise, 33, 1}, {kNoise, 36, 1}, {kNoise, 31, 1}}},
    {"Body Snare", 6,  2, {{kNoise, 46, 1}, {0, 7, 1}, {kNoise, 42, 1}, {0, 0, 1}, {kNoise, 40, 1}, {0, -1, 1}}},
    {"Clap",       8, -1, {{kNoise, 38, 1}, {kRest, 0, 1}, {kNoise, 39, 1}, {kRest, 0, 1}, {kNoise, 37, 1}, {kRest, 0, 1}, {kNoise, 38, 2}, {kNoise, 36, 1}}},
    {"Loose Clap", 8, -1, {{kNoise, 41, 1}, {kRest, 0, 2}, {kNoise, 36, 1}, {kRest, 0, 1}, {kNoise, 40, 2}, {kRest, 0, 1}, {kNoise, 35, 3}, {kNoise, 37, 1}}},
    {"Hat",        2, -1, {{kNoise, 36, 1}, {kNoise, 31, 1}}},
    {"Tick Hat",   3, -1, {{kPulse, 24, 1}, {kNoise, 34, 1}, {kNoise, 28, 1}}},
    {"Metal Hat",  4,  0, {{kNoise, 33, 1}, {0, 19, 1}, {kNoise, 36, 1}, {0, 14, 1}}},
    {"Crash",      6,  2, {{kNoise, 20, 1}, {kNoise, 34, 1}, {kNoise, 28, 2}, {kNoise, 31, 2}, {kNoise, 26, 2}, {kNoise, 30, 2}}},
    {"Tom",        8, -1, {{kNoise, 38, 1}, {0, 14, 1}, {0, 11, 1}, {0, 8, 2}, {0, 5, 2}, {0, 2, 3}, {0, 0, 4}, {0, -2, 1}}},
    {"Skin",       5, -1, {{0, 12, 1}, {0, 5, 1}, {0, 2, 1}, {0, 1, 2}, {0, 0, 1}}},
    {"Boing",      8,  4, {{kPulse, 17, 1}, {0, 9, 1}, {0, 4, 1}, {0, 0, 1}, {0, 3, 1}, {0, 0, 1}, {0, 2, 1}, {0, -1, 1}}},
    {"Bell",       4, -1, {{kPulse, 24, 1}, {0, 12, 1}, {0, 0, 2}, {0, 0, 1}}},
    {"Cowbell",    2,  0, {{kPulse, 0, 1}, {kPulse, 7, 1}}},
    {"Two Tone",   2,  0, {{0, 0, 2}, {0, 5, 2}}},
    {"Coin",       3, -1, {{kPulse, 0, 2}, {kPulse, 5, 2}, {0, 5, 1}}},
    {"Zap Down",   8, -1, {{0, 36, 1}, {0, 29, 1}, {0, 23, 1}, {0, 17, 1}, {0, 12, 1}, {0, 7, 1}, {0, 3, 1}, {0, 0, 1}}},
    {"Zap Up",     8, -1, {{0, -24, 1}, {0, -19, 1}, {0, -14, 1}, {0, -10, 1}, {0, -6, 1}, {0, -3, 1}, {0, -1, 1}, {0, 0, 1}}},
    {"Laser",      6,  0, {{0, 30, 1}, {0, 24, 1}, {0, 18, 1}, {0, 12, 1}, {0, 6, 1}, {0, 0, 1}}},
    {"Trill",      3,  0, {{0, 0, 1}, {0, 7, 1}, {0, 12, 1}}},
    {"Glitch",     8,  0, {{kPulse, 24, 1}, {kNoise, 31, 1}, {0, -5, 1}, {kRest, 0, 1}, {kSaw, 36, 1}, {kNoise, 50, 1}, {kPulse, 7, 1}, {kRest, 0, 1}}},
    {"Stutter",    4,  0, {{0, 0, 2}, {kRest, 0, 2}, {0, 12, 1}, {kRest, 0, 3}}},
};
constexpr int kNumTables = (int)(sizeof(kTables) / sizeof(kTables[0]));

} // namespace chipsound

#endif // CHIP_DRUMS_TABLES_H
