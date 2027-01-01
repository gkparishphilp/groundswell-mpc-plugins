# Chip Drums

A drum kit in the spirit of the Commodore 64's sound chip, for Akai MPC standalone hardware and the MPC desktop software, by
Groundswell. Instrument, 0 in / 2 out, MIDI in.

The C64 had no drums. Its composers made them from one plain oscillator by changing its wave and pitch on every video frame:
a burst of noise, a square high up, then a triangle falling away is a kick. Chip Synth's percussion presets do that on a
keyboard; this is the same chip as a kit, on the 16 pads every Groundswell drum plugin shares.

## A drum

Seven drums have a page each: Kick, Snare, Clap, Hat, Tom, Bell and Zap. All seven are the same machine.

| Bank | Controls |
|---|---|
| Table | **Table** (which waves and pitches, frame by frame; the side panel draws it), Tune, **Bend** (how far the table's pitch moves go: 0 % is flat, 200 % is double), Speed (a frame is 1/50 s; 4x is a tight modern hit, 1/8 a slow slide) |
| Oscillator | **Wave** (what plays wherever the table doesn't name a wave), Pulse (the pulse width), Mod (ring, sync or both, from a second oscillator), Mod Tune (how far away that one is) |
| Decay and filter | Decay, Cutoff, Reso, Filter (LP, BP, HP, notch) |

There are 28 tables, Steady (no movement) and My Table, whose 8 steps are on the STEP pages. Every drum set to My Table plays the same steps.

## The kit

- **Chip**: Old growls and never quite closes; New is clean. **Grit** pushes the drums into the filter.
- **Crunch** lowers the bit depth, **Drive** saturates the whole kit.
- **Voices**: All lets every pad ring. 3 and 1 share that many channels, so a new hit cuts the oldest off, as in a game.
- Accent is velocity to level, Vel>Cutoff velocity to brightness. Width scales the seven Pans (50 % is as set).
- Open Decay and Crash Decay belong to those two pads, which otherwise follow the Hat page.

Parameter order and ids are permanent: new parameters go at the end.

## Pads

The 16 standard drum pads (`docs/drum-pads.md`). Those in *italics* are stand-ins: a drum's own settings with the pitch and decay
moved, so they follow its knobs.

| Note | Pad | Note | Pad | Note | Pad | Note | Pad |
|---|---|---|---|---|---|---|---|
| 36 C1 | Kick | 37 | Snare | 38 | Clap | 39 | *Rim (Snare)* |
| 40 | Closed Hat | 41 | Open Hat | 42 | *Crash (Hat)* | 43 | Bell |
| 44 | *Low Tom* | 45 | Mid Tom | 46 | *High Tom* | 47 | Zap |
| 48 | *Low Conga (Tom)* | 49 | *High Conga (Tom)* | 50 | *Shaker (Hat)* | 51 | *Low Kick* |

Every other note wraps onto these. The closed and open hat cut each other off; a stand-in never cuts off the drum it borrows.
Drums are one-shots: letting go of the pad changes nothing.

## Programs

36 kits, Init Kit and then these groups.

| Group | Kits |
|---|---|
| BASIC: Everyday | Chip Percussion, Clean Chip, Tracker Kit |
| GAME: Arcade and console | Arcade Floor, Coin Slot, Space Battle, Jump And Run, Loading Screen |
| CLUB: House, techno, rave | Chip House, Techno Chip, Minimal Bits, Rave Board, Acid Basement |
| HIP: Hip-hop and trap | Eight Bit Boom, Trap Console, Dusty Cartridge, Head Nod |
| ELEC: Electro | Robot Workshop, Electro Sixty-Four, Ring Cycle, Sync City |
| DIRT: Driven and broken | Burnt Chip, Four Bit, Short Circuit, Tape Deck Fault |
| SOFT: Quiet and round | Pocket Lullaby, Warm Triangle, Night Mode |
| PERC: Percussion | Chip Congas, Tin Gamelan, Wood Blocks |
| ODD: Strange | Broken Modem, One Channel, My Table Kit, Slow Motion |

**Chip Percussion** holds Chip Synth's drum presets: Table Kick, Table Snare, Noise Clap, Table Hat, Table Tom and Laser. Measured
against the originals, pitch and decay follow them closely. The clap has no reverb here, and the levels are set for a kit.

`bank.txt` holds the kits as text. After changing it: `python3 tools/bank.py build "plugins/Chip Drums"`, then `tools/build.py`. They
were written and levelled by measurement, so some will want adjusting by ear.

## Not here

- Reverb and delay: use the MPC's.
- Separate outputs, and a Choke setting (only the hats choke, or use Voices).
- CPU on an MPC has not been measured. On a desktop, all 16 pads at once take about 0.5 % of a core.

## Files and licence

`src/Chip.h` is Chip Synth's oscillators and filter, `src/DrumTables.h` the tables, `tests/drumtest.cpp` the tests, `art/make_art.py` draws
the pictures. Written from published descriptions of the chip; no emulator code or ROM data. MIT.
