# FM Synth

A four-operator FM synthesizer by Groundswell, for grovr and for Akai MPC standalone hardware.

Four operators, each with its own waveform, ratio, level and envelope, wired together by one of eight algorithms.
Operators that reach the output (blue in the diagram) are heard. Operators that feed another one (violet) shape its
tone: turn a violet operator's Level up and the sound gets brighter, and its envelope makes that brightness move.

## New in 1.4

**100 programs instead of 28**, grouped by kind and all set to about the same loudness. The 28 old ones are all still here, with a category in front of the name. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

## New in 1.3

**The same MODS, MATRIX and FX tabs as every Groundswell synth.** The last three tabs now have the same controls in the
same places on Analog, Wavetable, Macro, FM and Bass Synth and on Chromatic Sample Player. New here: a second LFO, a modulation envelope, a four-slot matrix in place of the four fixed LFO amounts, and full effect controls.

The built-in programs were converted to sound as before. The random LFO shapes draw different values than they did.

**Projects saved with an earlier version:** the synth's own controls load as they were, but the LFOs, the mod envelope,
the mod slots and the effects start from their defaults, because their controls changed. Set those again, or start from the program.

## Pages

| Page | Rows |
| --- | --- |
| MAIN | Voice: Algorithm, Feedback, FM Amount, Env Time. Shift and Drive: Shift, Shift By, Shift Steps, Drive. Unison and Output: Unison, Detune, Width, Master |
| OP 1 to OP 4 | Pitch: Ratio, Fine, Tuning (Ratio or Fixed), Fixed. Level and Wave: Level, Velocity, Key Scale, Wave. Envelope: Attack, Decay, Sustain, Release |
| TONE | Filter: Filter, Cutoff, Resonance, Filter Env. Filter Envelope: ADSR. Playing and Pitch: Play Mode, Glide, Pitch Env, Pitch Time |
| MODS | LFO 1 / LFO 2 (Shape, Rate, Mode, Fade) / Mod Envelope (ADSR) |
| MATRIX | Source / Destination / Amount, one column for each of the four slots |
| FX | Chorus (Amount, Rate, Depth, Type) / Delay (Amount, Time, Feedback, Tone) / Reverb (Amount, Size, Tone, Pre-delay) |
| MPE | The standard MPE settings |

MAIN to TONE are on the MPC's first function key, with the MPE button. **MODS, MATRIX and FX are on the second one**,
because a key holds eight pages at most.

The diagram beside the controls follows the Algorithm knob.

Bend Range (2 semitones), Wheel>Vib and Wheel>FM are on no page, because all the pages are full. They are still saved,
set by the programs and open to automation.

## Shift

Shift moves every modulator up by whole steps of its carrier's frequency, from 0 to 8. The note stays in tune while the
tone steps through related colours, a little like vowels. **Shift By** adds movement on top, chosen as each note starts:

| Shift By | Each note |
| --- | --- |
| Knob | stays where the Shift knob puts it |
| Velocity | goes further up the harder it is played |
| Random | picks a step by chance |
| Cycle | takes the next step, then goes back to the first. A chord counts as one note, and the cycle starts again when the song does |

**Shift Steps** (2 to 8) is how many positions that movement covers. The movement reaches 4 to 8 harmonics up whatever the
number, so few steps leap (four harmonics at a time with 2 or 3, two with 4 or 5) and many steps walk (one at a time). For a
gentler change, use more steps or turn FM Amount down. Three or five steps against a sixteen-step pattern
keep changing where the accents of colour fall.

From 1.2, a shifted modulator also keeps a least depth for as long as its carrier sounds, so the colour is clear on soft
sounds and through the whole note. FM Amount still scales it, and a modulator at Level 0 stays silent.

Shift moves only modulators that follow the keyboard, so it does nothing in 8 Organ, where every operator is heard, or
to an operator set to Fixed.

## Algorithms

| | |
| --- | --- |
| 1 Stack | 4 > 3 > 2 > 1 |
| 2 Merge | (3 + 4) > 2 > 1 |
| 3 Branch | 3 > 2 > 1, 4 > 1 |
| 4 Split | 2 > 1, 4 > 3 > 1 |
| 5 Pairs | 2 > 1, 4 > 3 (two sounds side by side) |
| 6 Fan | 4 > 1, 4 > 2, 4 > 3 |
| 7 Trio | 1, 2, 4 > 3 |
| 8 Organ | all four heard |

## Tips

- **FM Amount** scales every modulator at once, so it is the one brightness knob for any program. Aftertouch, and Press
  with MPE, add to it.
- **Env Time** stretches or shortens all four operator envelopes together: from pluck to pad on one knob.
- **Feedback** is operator 4 onto itself: a sine at 0, a saw around 70 %, breaking into noise above about 85 %.
- Whole-number ratios sound harmonic. 1.41, 2.82, 3.46 and the like sound like bells and metal.
- **Tuning: Fixed** stops an operator following the keyboard: clicks, thumps, formants.
- **Key Scale** below zero turns an operator down as you play higher, which keeps bright sounds from getting shrill.

## Modulation and effects

- **LFO Rate** shows Hz in the Free and Retrig modes and note lengths in the synced ones.
- **LFO Mode:** Free is one LFO for all the notes. Retrig gives each note its own, from the start. Sync follows the song
  position. Sync Rtg gives each note its own, at the song's tempo. **Fade** brings an LFO in after the note starts.
- **The matrix** has four slots. Each takes a source, sends it to a destination and scales it by an amount from -100 to
  100 %. A slot adds to the knob without moving it, and several slots can share a destination.
- **Sources:** LFO 1, LFO 2, Mod Env, Filt Env, Amp Env, Velocity, Key, Random (one draw per note), Mod Wheel, Aftertouch.
- **Destinations:** Pitch, Cutoff, Resonance, Level, Pan, Chorus, Delay, Reverb, LFO 1 Rate, LFO 2 Rate, FM Amount, Feedback, Op1 Level to Op4 Level, Detune.
- At 100 % Pitch moves an octave. The amount is curved for fine vibrato: 10 % is 0.12 semitone, 50 % is 3. The rest move the knob a large part of its travel.
- **Delay and Reverb work as sends** when a slot points at them, so what a note throws into the echo keeps ringing. The
  effects and the LFO rates are shared by all the notes, so there the newest note counts.
- **Chorus Type:** Chorus, Ensemble, Flange or Dual (two slow voices swept against each other).

## Programs

100 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| BASS: Basses | Solid Bass, Growl Bass, Log Drum, Acid FM, Vowel Bass, Lately, Round Finger, Slap Plate, Wood Thud, Glass Floor, Hollow Square, Reese Ratio, Feedback Snarl, Wheel Grinder |
| LEAD: Leads | Saw Lead, Whistle, Talking Wire, Soft Square, Metal Edge, Octave Flute, Detuned Brass Solo, Sync Like, Reed Pipe, Wheel Talker, Ducks And Drakes |
| KEYS: Keys | Tine Keys, Reed Keys, Snap Clav, Drawbars, House Organ, Touch Keys, Full Tines, Ballad Electric, Dark Electric, Glass Upright, Toy Celeste, Harpsichord, Percussive Organ, Cathedral Stops, Hollow Reed Organ, Tremolo Reeds |
| PLUCK: Plucks | Pluck Stab, Steel Harp, Nylon Ratio, Koto Bend, Trance Glass, Clock Spring, Banjo Wire, Bubble, Rain Stick |
| BELL: Bells and mallets | Glass Bell, Tower Bell, Music Box, Marimba, Vibes, Dice Mallet, Five Colours, Crystal Cloud, Gamelan, Celestial Chime, Steel Pan, Cow Metal, Singing Bowl |
| STRG: Strings and brass | Brass, Ensemble, Soft Horns, Brass Section, Slow Bows, Tape Strings, Solo Fiddle |
| VOX: Voices | Flute, Glass Choir, Ooh Ahh, Low Monks |
| PAD: Pads | Glass Pad, Deep Drift, Warm Velvet, Ice Field, Slow Bloom, Fifth Air, Breathing Metal, Dust And Tape, Hollow Moon, Octave Halo |
| SEQ: In time with the song | Sample Hold Glass, Gated Pad, Triplet Pulse, Ratio Climb, Duck And Ring, Opening Brass |
| DRUM: Drums | FM Kick, FM Snare, FM Tom, Metal Tick, Wood Block |
| FX: Effects and atmospheres | Circuit Talk, Falling Star, Alarm Ratio, Deep Machine |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/FM Synth"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

With Shift: BASS Vowel Bass and BELL Five Colours (Cycle), KEYS Touch Keys (Velocity), BELL Dice Mallet (Random).

## Good to know

- Polyphony: 12 notes; 8 with Unison 2; 5 with Unison 4.
- Modulation depth is limited automatically on very high notes with high ratios, to keep aliasing down.
- MPE has fixed targets: Press adds FM and a little level, Slide moves the FM amount and the cutoff.
- CPU: under 1 % of one core on a recent Mac with 12 notes held, or with Unison 4 and all effects on. Not yet measured on
  an MPC.
- The algorithms are the ones common to four-operator synths. It does not load DX or TX patches.
- The effects are the ones every Groundswell synth shares.

## Build

```
/usr/bin/python3 "plugins/FM Synth/art/make_art.py"
python3 tools/build.py "plugins/FM Synth"
```

MIT licence, no third-party code.
