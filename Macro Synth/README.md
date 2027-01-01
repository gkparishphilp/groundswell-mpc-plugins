# Macro Synth

A 24-engine macro oscillator for Akai MPC standalone hardware, by Groundswell.
One voice, twenty-four ways of making it: virtual analog, phase distortion,
six-operator FM, wave terrain, a string machine, chiptune, a wavefolder,
granular, additive, wavetable, chords, speech, swarm, noise, particle, plucked
string, modal resonator, and three drum engines.

## ⚠️ Macro Synth is not an original design, and that is the point

Unlike every other plugin in this repository, **Macro Synth's DSP is not ours.** It is
[Plaits](https://github.com/pichenettes/eurorack), by **Émilie Gillet**, MIT
licensed, vendored into `src/plaits/` and `src/stmlib/` and wrapped in the
Groundswell plugin framework. Macro Synth is the wrapper: the parameter surface, the
voice pool, the gate and glide behaviour, the programs and the panel.

Every vendored file keeps its original copyright and MIT notice. See
`src/VENDORED.md` for exactly what was taken, from where, and how to refresh it.

This project is not affiliated with or endorsed by Mutable Instruments.

## New in 1.3.1

- **No more clicks when a sounding voice is struck again** (fast lines with one voice, full chords): the old level dies away
  under the new note.
- **Level and Pan routes glide** instead of moving in steps, so a square LFO chops without clicking.

## New in 1.3

**107 programs instead of 11**, grouped by kind and all set to about the same loudness. The old eleven are still here under new names. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

Three faults in the plugin itself are fixed:

- **The three 6-op FM engines were out of tune**, more than two semitones flat with every other note sharp, because they were
  handed audio in uneven pieces. They are in tune at every sample rate now.
- **A held note stopped dead when the key came up.** It now rings out for as long as **Decay** says. Turn Decay down for a
  tight stop.
- **Some engines pushed the waveform off centre**, which used up headroom. That offset is filtered out.

## New in 1.2.1

MODS, MATRIX and FX, the tabs every Groundswell synth shares, are now a group of their own on the MPC's second function
key, so this synth's own tabs fit without scrolling. The sound and saved songs are unchanged.

## New in 1.2

**The same MODS, MATRIX and FX tabs as every Groundswell synth.** The last three tabs now have the same controls in the
same places on Analog, Wavetable, Macro, FM and Bass Synth and on Chromatic Sample Player. New here: chorus, delay and reverb, which Macro Synth did not have, and a fade on each LFO.

The built-in programs were converted to sound as before. The random LFO shapes draw different values than they did.

**Projects saved with an earlier version:** the synth's own controls load as they were, but the LFOs, the mod envelope,
the mod slots and the effects start from their defaults, because their controls changed. Set those again, or start from the program.

## New in 1.1

**A new name and a new panel.** This plugin was called **Reef** until 1.1. The sound, the programs, the parameters,
their order and the uid are unchanged. The panel is now the standard Groundswell one: rows of four controls under
tabs. The custom panel it replaced is in the git history.

| Page | Rows |
|---|---|
| MAIN | Engine (Engine, Harmonics, Timbre, Morph) / Gate (Decay, LPG Colour, Hold) / Voice (Voices, Glide, Pan, Level) |
| MODS | LFO 1 / LFO 2 (Shape, Rate, Mode, Fade) / Mod Envelope (ADSR) |
| MATRIX | Source / Destination / Amount, one column for each of the four slots |
| FX | Chorus (Amount, Rate, Depth, Type) / Delay (Amount, Time, Feedback, Tone) / Reverb (Amount, Size, Tone, Pre-delay) |

`art/make_art.py` draws the backdrop and the side picture in code (`assets/`). Run it before `tools/build.py`. The
Sounds mode tile and Track Edit icon come from the side picture:
`tools/make_tile.py "plugins/Macro Synth" --background "plugins/Macro Synth/assets/side.png"`.

## The parameters

| # | Control | Range | Default | What it does |
|---|---|---|---|---|
| 0 | Level | −40…+6 dB | −3 dB | Output level. Parameter 0 is nudged by the host on every load, so it is deliberately the harmless one. |
| 1 | Engine | 24 choices | Virt Analog | Which synthesis model. A choice of instrument, not a thing to sweep. |
| 2 | Harmonics | 0…100% | 50% | Plaits' HARMONICS. Means something different in every engine — that is the instrument. |
| 3 | Timbre | 0…100% | 50% | Plaits' TIMBRE. |
| 4 | Morph | 0…100% | 50% | Plaits' MORPH. |
| 5 | Decay | 0…100% | 50% | How long a note rings after the key comes up, and how long a plucked note lasts. |
| 6 | LPG Colour | 0…100% | 20% | How much of that decay is filter rather than amplitude. Plaits exposes it; grovr never reached it. |
| 7 | Voices | 1…8 | 8 | Polyphony inside the instance. See below. |
| 8 | Glide | 0…1000 ms | 0 ms | Portamento, as a pitch ramp per voice. |
| 9 | Pan | −100…+100% | 0 | Equal-power, so centre is not 3 dB down. |
| 10 | Hold | on/off | on | On: notes sustain until released. Off: every note plucks itself on a gate that rides Decay. |

Parameters 11 to 46 are the standard MODS, MATRIX and FX tabs.

### Engines, in order

`VA + VCF` · `Phase Dist` · `6-op FM A` · `6-op FM B` · `6-op FM C` ·
`Terrain` · `Str Machine` · `Chiptune` · `Virt Analog` · `Wavefold` ·
`2-op FM` · `Granular` · `Additive` · `Wavetable` · `Chords` · `Speech` ·
`Swarm` · `Noise` · `Particle` · `String` · `Modal` · `Bass Drum` · `Snare` ·
`Hi-Hat`

**⚠️ That order is permanent.** It is Plaits' own registration order, and the
index is stored in saved patches and programs — renumbering it would silently
change what every existing patch sounds like. Append only.

### Voices defaults to 8, and lowering it saves nothing here

`process()` opens its voice loop with `if (s.idle()) continue;`, so an unused
slot costs a branch per chunk and not a voice. `Slot slots_[kMaxVoices]` is an
inline member with its 32 KB arena inside it, and the constructor initialises
all eight — so **every build commits all eight arenas whatever this parameter
says** (342 KB measured: 10.7 KB per `plaits::Voice` plus the arena).

It is a parameter for hardware's sake, not grovr's. Eight Plaits voices is real
work, and an MPC's Cortex-A53 will want 2–4 where a desktop will not care. One
binary, two sensible settings.

## Programs

107 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| BASS: Basses | Plain Saw, Round Square, Rubber Filter, Solid Sub, Struck FM, Wooden FM, Slab FM, Snap FM, Folded Growl, Fold Pulse, Wobble Fold, Phase Bite, Two-Op Thump, Plucked Upright, Hollow Terrain |
| LEAD: Leads | Bright Saw, Scanned Waves, Square Flute, Fifth Stack, Octave Blade, Fold Screamer, Glass Whistle, Phase Siren, Formant Solo, Harmonic Peak, Terrain Rider, Six-Op Brass, Pixel Octaves |
| KEYS: Keys | Electric Tines, Bright Electric, Warm Electric, Road Case, Clav Bite, Soft Organ, Church Organ, Full Drawbars, Toy Piano, Gated Poly, Phase Piano, Dusty Harpsichord |
| PLUCK: Plucks | Inharmonic String, Nylon Model, Steel Model, Bent Wire, Gate Saw, Gate Square, Folded Drop, Additive Koto, Random Waves, FM Koto, Muted Comb |
| BELL: Bells and mallets | Two-Op Bells, Modal Chime, Wooden Bars, Struck Glass, Six-Op Vibes, Tubular FM, Frozen Music Box, Deep Gong |
| CHORD: Chords and stabs | Minor Nine Organ, House Minor Seven, Major Seven Keys, Garage Stab, Sus Wash, Major Nine Strings, Minor Strings, Dub Minor, Wavetable Six Nine, Shuffled Voicings |
| PAD: Pads | Warm Swarm, Wide Analogue, Slow Filter, Drifting Terrain, Glass Additive, Wave Scanner, Six-Op Silk, Six-Op Dawn, Six-Op Glow, Long Horizon, Folded Mist, Soft Formants |
| STRG: Strings and brass | Solina Octaves, Dark Ensemble, Six-Op Section, Fifths Machine |
| VOX: Voices | Talking, Vowel Choir, Robot Phrases, Grain Singer |
| SEQ: In time with the song | Chip Minor Climb, Chip Major Climb, Stepped Waves, Gated Saws, Bar Sweep, Engine Roulette |
| DRUM: Drums | Round Kick, Hard Kick, Long Boom, Tight Snare, Noisy Snare, Closed Hat, Open Hat |
| FX: Effects and atmospheres | Wind, Dust Cloud, Broken Radio, Insect Field |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Macro Synth"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

## Modulation and effects

- **LFO Rate** shows Hz in the Free and Retrig modes and note lengths in the synced ones.
- **LFO Mode:** Free is one LFO for all the notes. Retrig gives each note its own, from the start. Sync follows the song
  position. Sync Rtg gives each note its own, at the song's tempo. **Fade** brings an LFO in after the note starts.
- **The matrix** has four slots. Each takes a source, sends it to a destination and scales it by an amount from -100 to
  100 %. A slot adds to the knob without moving it, and several slots can share a destination.
- **Sources:** LFO 1, LFO 2, Mod Env, Velocity, Key, Random (one draw per note), Mod Wheel, Aftertouch.
- **Destinations:** Pitch, Level, Pan, Chorus, Delay, Reverb, LFO 1 Rate, LFO 2 Rate, Harmonics, Timbre, Morph, Engine, Decay, LPG Colour.
- At 100 % Pitch moves an octave. The amount is curved for fine vibrato: 10 % is 0.12 semitone, 50 % is 3. There are no filter or amp envelopes here, because the engines have their own gate.
- **Delay and Reverb work as sends** when a slot points at them, so what a note throws into the echo keeps ringing. The
  effects and the LFO rates are shared by all the notes, so there the newest note counts.
- **Chorus Type:** Chorus, Ensemble, Flange or Dual (two slow voices swept against each other).

## Build

```
python tools/build.py "plugins/Macro Synth"
python tools/package.py "plugins/Macro Synth"
```

**⚠️ Macro Synth is the first plugin here that is not one translation unit.** Plaits
does not unity-build — `six_op_engine.cc` carries `using namespace fm;` while
both `plaits::Voice` and `plaits::fm::Voice` exist, and `registrations[]` is
file-scope in two different engines — so the vendored tree is compiled as 39
separate translation units, each reached through a generated one-line shim at
`src/vendor_*.cpp`. The shims are also the only files here that are ours, which
is where the two portability patches have to live: `TEST` (Plaits' own switch
for portable `Sqrt`/`Clip16` over Cortex-M assembly, which must be defined in
*every* TU that sees stmlib or it is an ODR violation rather than a compile
error) and `<cstdio>`, which `plaits/user_data.h` needs and does not include.

## Project layout

- `plugin.json` — manifest (name, manufacturer, uid). The `uid` must match the C++ `uniqueId`.
- `src/MacroSynth.cpp` — the wrapper: parameters, voice pool, MIDI. `bank.txt` holds the programs, `src/Bank.inc` is made from it.
- `src/plaits/`, `src/stmlib/` — vendored upstream DSP, unmodified. See `src/VENDORED.md`.
- `src/vendor_*.cpp` — generated shims, one per upstream source. Do not edit.
- `ui.json` — which parameters appear on the MPC screen, in which order.
- `build/`, `dist/` — build and package output (git-ignored).
