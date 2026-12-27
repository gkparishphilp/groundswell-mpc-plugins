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

## New in 1.1

**A new name and a new panel.** This plugin was called **Reef** until 1.1. The sound, the programs, the parameters,
their order and the uid are unchanged. The panel is now the standard Groundswell one: rows of four controls under
tabs. The custom panel it replaced is in the git history.

| Page | Rows |
|---|---|
| MAIN | Engine (Engine, Harmonics, Timbre, Morph) / Gate (Decay, LPG Colour, Hold) / Voice (Voices, Glide, Pan, Level) |
| MOTION | Mod Envelope / LFO 1 / LFO 2 |
| MOD | Source / Destination / Amount, one column for each of the four slots |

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
| 5 | Decay | 0…100% | 50% | How long the internal low-pass gate rings, and how long a plucked note lasts. |
| 6 | LPG Colour | 0…100% | 20% | How much of that decay is filter rather than amplitude. Plaits exposes it; grovr never reached it. |
| 7 | Voices | 1…8 | 8 | Polyphony inside the instance. See below. |
| 8 | Glide | 0…1000 ms | 0 ms | Portamento, as a pitch ramp per voice. |
| 9 | Pan | −100…+100% | 0 | Equal-power, so centre is not 3 dB down. |
| 10 | Hold | on/off | on | On: notes sustain until released. Off: every note plucks itself on a gate that rides Decay. |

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
- `src/MacroSynth.cpp` — the wrapper: parameters, voice pool, MIDI, programs.
- `src/plaits/`, `src/stmlib/` — vendored upstream DSP, unmodified. See `src/VENDORED.md`.
- `src/vendor_*.cpp` — generated shims, one per upstream source. Do not edit.
- `ui.json` — which parameters appear on the MPC screen, in which order.
- `build/`, `dist/` — build and package output (git-ignored).
