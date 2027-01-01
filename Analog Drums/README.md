# Analog Drums

An analogue drum machine for Akai MPC standalone hardware and the MPC desktop software, by Groundswell.
Sixteen synthesized drum voices in the 808 / 909 lineage, one per pad. Instrument, 0 in / 2 out, MIDI in.

It started as Triggerfish, grovr's built-in drum machine. This is a fresh plugin, the first of a planned family
(analogue here; an LXR-style digital one, an FM one and a sample player to follow), so that each engine gets its
own controls instead of one engine switching between characters.

## New in 1.1

**35 kits instead of 7**, grouped by kind and set to about the same loudness. The 7 old ones sound as they did apart from
their level (and 808 Trap's closed hat, which was hard to hear and is louder now), with a group in front of the name. They have moved, so a project that picked one by number now finds another kit
there. The parameters are unchanged.

## The pads

| Note | Drum | Note | Drum | Note | Drum | Note | Drum |
|---|---|---|---|---|---|---|---|
| 36 C1 | Kick | 37 | Snare | 38 | Clap | 39 | Rim |
| 40 | Closed Hat | 41 | Open Hat | 42 | Cymbal | 43 | Cowbell |
| 44 | Low Tom | 45 | Mid Tom | 46 | High Tom | 47 | Clave |
| 48 | Low Conga | 49 | High Conga | 50 | Maracas | 51 | Boom |

These are the 16 standard drum pads every Groundswell kit shares (`docs/drum-pads.md`). Every other note wraps onto them, so any pad bank or keyboard octave plays the kit. Drums are one-shots:
note-offs are ignored. The closed hat chokes the open hat. Retriggering a drum while it rings fades the old hit
over 3 ms instead of clicking.

## Parameters

**Kit**: Master (dB), Drive (tanh saturation that brings up the body and tails while the peaks stay put),
Accent (how much velocity changes the level; 0 % = every hit at full level), Width (the kit's stereo spread; 0 % =
mono).

**808 / 909**: a Model switch for the Kick, Snare, Clap and Hats (the hat switch covers the closed hat, open hat
and cymbal).

| | 808 | 909 |
|---|---|---|
| Kick | near-pure sine, gentle pitch drop, long and round | shaped sine, hard fast sweep, noisy beater click |
| Snare | two bodies an octave apart, highpassed noise | two bodies with a pitch drop, brighter and longer noise |
| Clap | three bursts, a warmer band | four tighter bursts, brighter |
| Hats | six detuned squares, filtered | the same metal with noise sizzle mixed in |

**Kick Pitch**: Kick Sweep (how far the pitch drops) and Kick Bend (how long the drop takes, ms).

**Each drum**: Tune (±12 st), Decay, Tone and Level. What Tone does:

| Drum | Tone |
|---|---|
| Kick | the attack click |
| Boom | drive: a clean sub at 0 %, a distorted 808 at 100 % |
| Snare | snappy: more noise, less body |
| Clap, Cowbell | the filter's centre |
| Rim, Clave | brightness |
| Hats, Cymbal, Maracas | brightness (the highpass) |
| Toms, Congas | the stick click |

Parameter order and ids are permanent: new parameters go at the end.

## Pages

Banks layout (`docs/ui-banks.md`): KIT (Kit, 808/909, Kick Pitch), KICKS (Kick, Boom), SNARES (Snare, Clap, Rim),
HATS (Closed Hat, Open Hat, Cymbal), TOMS, PERCS (Cowbell, Clave, Maracas), CONGAS. Each drum is one bank of four,
which is one Q-Link bank. Seven pages, so the tab strip scrolls.

## Programs

35 kits, in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Kits |
|---|---|
| BASIC: Everyday | 808 Classic, 909 Classic, Hybrid, 808 Tight, Dry Studio |
| CLUB: House, techno, garage | 909 House, Deep House, Warehouse, Minimal Tech, Two-Step Garage, Trance Ride, Detroit Steel |
| HIP: Hip-hop and trap | 808 Trap, Long Slide Sub, Boom Bap, Drill, Crunk Clap, Pocket Beat |
| ELEC: Electro and eighties | Electro, Planet Cowbell, Synthpop 84, Miami Bass, Freestyle |
| DIRT: Driven and broken | Crunch, Red Line, Gabber, Blown Speaker |
| SOFT: Quiet and round | Felt Kit, Night Bus, Bossa Box |
| PERC: Percussion | Conga Room, Rolling Toms, Wood And Bone |
| ODD: Strange | Tiny Robots, Slow Giants |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Analog Drums"`, then `tools/build.py`. They
were written and levelled by measurement, so some will want adjusting by ear.

## Files

- `src/AnalogDrums.cpp`: the plugin; the signal flow and every voice's recipe are commented at the top.
- `ui.json`: the banks layout.
- `art/make_art.py`: cuts `assets/bg.png`, `assets/side.png` and `assets/wordmark.png` from `art/source.webp` (the
  "Drum Synth Depths" painting). Run it with a Python that has Pillow before building.
- `browser_images/`: the Sounds mode tile and Track Edit icon (`tools/make_tile.py` with the painting).

## What is not here yet

- **Multi-out.** Everything comes out of outputs 1-2. Separate outputs per drum group are a later version.
- **A desktop layout.** The MPC desktop software and FL Studio show the touch pages side by side, scaled down.
  A desktop window built from the same banks is the next step for the banks layout as a whole.
- **Per-drum pan.** Each drum sits at a fixed place in the stereo field; Width scales all of them.

## CPU

Only sounding voices run, and filters are set once per hit. All sixteen ringing at once measures about 0.1 % of
real time on a laptop core; expect roughly ten times that on an MPC.

## Licence

MIT. Original design: the recipes follow how the 808 and 909 are widely described (sines with a pitch drop,
filtered noise, six detuned squares). No samples, circuits or firmware were copied.
