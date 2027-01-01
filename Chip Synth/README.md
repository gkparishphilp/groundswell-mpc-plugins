# Chip Synth

A synth in the spirit of the Commodore 64's sound chip, for Akai MPC standalone hardware and the MPC software, by
Groundswell. Three linked oscillators, pulse widths that never sit still, a resonant filter with grit, and the
fifty-times-a-second tricks C64 composers used to make one voice do the work of three.

It is written from published descriptions of the chip and aims at its character. It is **not an emulator**: it doesn't
play C64 music files, and it won't match a real chip sample for sample.

## New in 1.2.1

**Renamed: this was SID Synth.** SID is the name of the real chip, so the plugin no longer uses it. The sound, the programs, the
parameters and the plugin's id are unchanged. Remove the old `Groundswell - VST - SID Synth` folder when you install this one.

## New in 1.2

**100 programs instead of 34**, grouped by kind and all set to about the same loudness. The 34 old ones are all still here, with a category in front of the name. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

## Start here

1. Load **LEAD Swirl** or **BASS Filter Bass** and turn **Cutoff** and **Reso** (FILTER).
2. Turn **Chip** from Old to New on the same sound. Old is dark and growls when **Drive** is up. New is clean and bright.
3. Load **SEQ Hold A Chord** and hold three keys: one voice races through them.
4. On any sound, go to TABLE and step through **Table**. The picture shows what each one does to a note.

## The pages

The first seven tabs are on the first function key. MODS, MATRIX and FX, the same on every Groundswell synth, are on the
second.

| Tab | Controls |
|---|---|
| OSC | For each oscillator: **Wave**, **Width** (pulse width), **Level**, **Mod** (Off, Ring, Sync, Both) |
| TUNE | For each oscillator: **Semi**, **Fine**, **PWM** (how far its width sweeps), **Filter** (through the filter, or around it) |
| FILTER | **Cutoff**, **Reso**, **Filter Mode** (low, band, high, notch), **Chip**; **Filter Env**, **Key Track**, **Drive**, **Stepped**; the filter envelope |
| AMP | The amp envelope; **Play**, **Glide**, **Legato**, **Vel>Level**; **Volume**, **Spread**, **Crunch**, **Bend Range** |
| TABLE | **Table**, **Table Speed**, **Table Osc**, **Frame Rate**; **My Steps**, **Loop To**, **Trill Speed**, **Trill Octaves**; **PWM Rate**, **PWM Spread**, **PWM Retrig** |
| STEP 1-4, STEP 5-8 | My Table: a **Wave**, a **Note** and a **Length** for each step |
| MODS, MATRIX, FX | Two LFOs and a mod envelope; four routes; chorus, delay and reverb |

### Oscillators

- **Two waves at once** (Tri+Saw, Tri+Pulse, Saw+Pulse, All Three) give the chip's hollow, spiky mixtures. They differ
  between Old and New. All Three is very thin, as it was on the chip.
- **Mod** listens to the oscillator before: 1 listens to 3, 2 to 1, and 3 to 2. The other one can be set to Off and
  still drive it. For a sync lead, set Osc1 Mod to Sync and raise Osc1's Semi or modulate **Pitch Osc1**. For bells, set
  it to Ring and tune Osc 3. (On the chip ring modulation only worked with the triangle. Here it works on any wave.)
- **Noise** has a pitch: play higher for hiss, lower for rumble.

### Step tables

C64 music players updated the chip once per video frame, 50 times a second. A table changes the oscillator's wave and
pitch on each of those frames: a noise click, then a thump, then the bass note. **Table Speed** sets how long a step
is, **Frame Rate** how fast frames go by, and **Table Osc** how many oscillators follow.

Table Speed runs from 1 to 16 frames, which is the C64 way and ignores the song, and then from 1/64 to 1/4, which **follows
the song's tempo**. While the song plays, those steps land on its grid even if a note is a little early or late.
**Trill Speed** has the same choices. In My Table a step of Length 2 lasts twice as long.

For your own, set Table to **My Table** and fill in the STEP pages. **Loop To** says which step to return to after the
last; Hold stays on the last one. The wave **Own** keeps the oscillator's wave, and **Rest** is silence.

**Stepped** makes the filter, the pulse width and every pitch movement jump once per frame too, instead of gliding.

### Play

| Play | What it does |
|---|---|
| Poly | Eight notes, each with its own chip and filter. |
| Mono | One voice, last key first. **Glide** slides between notes; **Legato** keeps the envelopes running while keys overlap. |
| One Chip | Three notes share one filter, which follows the newest note, as on a real machine. |
| Key Trill | One voice runs upwards through the keys you hold, one at each **Trill Speed** step, over **Trill Octaves**. |

**Spread** places Poly notes left and right. It does nothing in the other modes. **Crunch** lowers the bit depth, down to
about 3 bits.

## Programs

100 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| BASS: Basses | Filter Bass, Kick Bass, Growler, Octave Runner, Triangle Sub, Metal Bass, Eighth Bounce, Thin Pulse, Saw Square Stack, Ring Mod Bottom, Sync Chewer, Acid Chip, Wobble Chip, Half And Half |
| LEAD: Leads | Swirl, Sync Scream, Ring, Hollow Whistle, Clean Eighty-Five, Frame Stepper, Title Screen, Saw Hero, Fifth Organ Lead, Octave Flicker, Nasal Reed, Metal Bite, Soft Triangle |
| KEYS: Keys | Pulse Keys, Tape Harpsichord, Chip Organ, Soft Chip Piano, Eight Bit Clav, Saw Electric, Cheap Reed, Dual Chip Grand, Ring Piano |
| PLUCK: Plucks | Glass Pluck, Pulse Harp, Tick Tock, Sync Ping, Triangle Drop, Muted Chip, Resonant Coin, Wide Chip Stab |
| BELL: Bells and mallets | Ring Bells, Chip Chime, Game Coin, Gong Ring, Toy Triangle, Metal Mallet |
| ARP: Chords from one key | Major Trill, Minor Trill, Seventh Heaven, Sus Shimmer, Diminished Alarm, Major Seven Glass, Slow Minor Steps, Slow Major Steps, Fifth Engine, Dub Minor Chord, Seventh Pad |
| SEQ: In time with the song | Hold A Chord, Bar Sweep Stab, My Table Riff, Sixteenth Trill, Wave Flipper, Buzz Gate, Chopped Chords, Random Filter Steps, Walking Bass Line, Stutter Lead |
| PAD: Pads | Slow Swirl, Saw Curtain, Triangle Glass, Ring Fog, Notch Drift, Distant Chip |
| STRG: Strings and brass | Cold Strings, Chip Ensemble, Pulse Section, Chip Brass |
| VOX: Voices | One-Chip Choir, Chip Talk, Filter Ahh, Chip Robot |
| DRUM: Drums | Table Kick, Table Snare, Table Hat, Table Tom, Game Kick, Noise Clap, Open Hiss |
| FX: Effects and atmospheres | Laser, Broken Transmission, Engine Room, Power Up, Police Chip, Explosion, Random Computer |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Chip Synth"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

Play DRUM Table Kick around C1, Table Snare and Table Hat around C3. On many leads and basses the mod wheel opens the filter.

## Install

1. Copy `build/Groundswell - VST - Chip Synth` into a folder named `VST2 Plugins` on a drive the MPC can see. The internal
   drive is the safest choice.
2. The MPC needs **MPC OS 3.10.1 or later**, with **Preferences → Enhancements (Beta) → Enable Enhancements** and
   **External Plugin Support** on.
3. Restart the MPC. It is listed under **External Plugins**. It is an instrument, so it doesn't run on the MPC Sample.

## CPU

On the development Mac, four notes take about 0.4 % of a core. The worst case (eight notes, all oscillators on mixed waves
with ring and sync, all effects on) takes about 1.3 %. An MPC core is many times slower, so expect the worst case to be
noticeable there. **It has not been measured on an MPC yet.** Mono, One Chip and unused oscillators cost least.

## What it does not do

- No C64 music file playback, and no digitised samples through the volume register.
- The envelopes are smooth, with free times, not the chip's 16 fixed rates. Its envelope bugs aren't imitated.
- No MPE. Pitch bend, mod wheel, aftertouch and the sustain pedal work.
- Notes start on a grid of 8 samples, so up to 0.2 ms late.

## Building and testing

```
/usr/bin/python3 "plugins/Chip Synth/art/make_art.py"      # the pictures
python3 tools/build.py "plugins/Chip Synth" --desktop
cd "plugins/Chip Synth" && mkdir -p tests/build
clang++ -std=c++17 -O2 -I../../framework tests/chiptest.cpp -o tests/build/chiptest && tests/build/chiptest
```

`tests/build/chiptest levels` prints each program's loudness, and `tests/build/chiptest demo tour.wav` records them all.

- `src/Chip.h`: oscillators, combined waves, filter, step tables. `src/ChipSynth.cpp`: parameters, voices, the frame clock.
  `bank.txt`: the programs; `src/Bank.inc` is made from it.
- `art/make_art.py` reads the tables from `src/Chip.h`, so run it again after changing one.

## Licence

MIT. Original design and code. No emulator code, ROMs or samples were used.
