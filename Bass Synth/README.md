# Bass Synth

An acid bass with a separate, clean sub underneath, by Groundswell, for grovr and for Akai MPC standalone hardware.

It plays one note at a time on two layers. The **top** squelches: a saw or pulse through a resonant filter, then drive and
effects. The **sub** is a plain, solid wave with its own envelope. It never goes through the filter, the drive or the
effects, and it is always mono, so the low end holds still however wild the top gets.

## New in 1.3.1

- **No more clicks when a note ends.** With a short release, Silver Box above all, the low-cut behind the filter was stopped
  while it still held something. It now runs on until it is silent.

## New in 1.3

**100 programs instead of 30**, grouped by kind and all set to about the same loudness. The 30 old ones are all still here, with a category in front of the name. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

## New in 1.2.1

MODS, MATRIX and FX, the tabs every Groundswell synth shares, are now a group of their own on the MPC's second function
key, so this synth's own tabs fit without scrolling. The sound and saved songs are unchanged.

## New in 1.2

**The same MODS, MATRIX and FX tabs as every Groundswell synth.** The last three tabs now have the same controls in the
same places on Analog, Wavetable, Macro, FM and Bass Synth and on Chromatic Sample Player. New here: a modulation envelope, more LFO shapes and modes with a fade, and full chorus, delay and reverb controls. LFO>Cutoff is gone: use a slot.

The built-in programs were converted to sound as before. The random LFO shapes draw different values than they did.

**Projects saved with an earlier version:** the synth's own controls load as they were, but the LFOs, the mod envelope,
the mod slots and the effects start from their defaults, because their controls changed. Set those again, or start from the program.

## Playing it

- **Accent:** notes at velocity 100 or more (Accent At) are accented: louder, with a short bright bite.
- **Accent Build:** accents close together push the filter further open each time. At 0 every accent is the same; near 100
  a run of them climbs well over an octave.
- **Slide:** start a note before letting go of the last one and it slides there without a new attack. The slide takes the
  same time over any interval. Let go of the second note while still holding the first and it slides back. Slide at 0
  turns this off, and overlapping notes get a new attack.
- **Slide When: Always** slides between separate notes too, each with its own attack.
- The mod wheel and aftertouch open the filter (Wheel>Cutoff).

## Pages

| Page | Rows |
| --- | --- |
| MAIN | Filter: Cutoff, Resonance, Env Mod, Decay. Feel: Accent, Slide, Drive, Drive Type. Layers: Top Level, Sub Level, Split, Master |
| TOP | Oscillator: Shape (saw to pulse), Pulse Width, Fat (adds two detuned oscillators), Detune. Filter Response: Filter, Key Track, Vel>Cutoff, Filt Attack. Amp Envelope: ADSR |
| SUB | Sub: Sub Wave, Sub Octave, Warmth. Sub Envelope: ADSR. Punch: Punch (starts this many semitones above), Punch Time |
| PLAY | Accent and Tone: Accent Build, Accent>Drive, Accent At, Tone. Keys: Slide When, Top Octave, Bend Range, Wheel>Cutoff |
| MODS | LFO 1 / LFO 2 (Shape, Rate, Mode, Fade) / Mod Envelope (ADSR) |
| MATRIX | Source / Destination / Amount, one column for each of the four slots |
| FX | Chorus (Amount, Rate, Depth, Type) / Delay (Amount, Time, Feedback, Tone) / Reverb (Amount, Size, Tone, Pre-delay) |

**Filter:** Acid is a diode ladder (squelchy, darker at the same Cutoff), Ladder a transistor ladder (round, can whistle),
Clean a 12 dB filter (brighter, polite).

**Drive Type:** Warm (tube-like), Fuzz (hard clipping), Fold (wavefolding), Bits (fewer steps as it goes up).

## Modulation and effects

- **LFO Rate** shows Hz in the Free and Retrig modes and note lengths in the synced ones.
- **LFO Mode:** Free is one LFO for all the notes. Retrig gives each note its own, from the start. Sync follows the song
  position. Sync Rtg gives each note its own, at the song's tempo. **Fade** brings an LFO in after the note starts.
- **The matrix** has four slots. Each takes a source, sends it to a destination and scales it by an amount from -100 to
  100 %. A slot adds to the knob without moving it, and several slots can share a destination.
- **Sources:** LFO 1, LFO 2, Mod Env, Filt Env, Amp Env, Velocity, Key, Random (one draw per note), Mod Wheel, Aftertouch, Accent (the short bite of an accented note), Acc Build (climbs while accents keep coming).
- **Destinations:** Pitch, Cutoff, Resonance, Chorus, Delay, Reverb, LFO 1 Rate, LFO 2 Rate, Env Mod, Decay, Drive, Shape, Pulse Width, Fat, Detune, Top Level, Sub Level, Warmth, Tone.
- At 100 % Pitch moves an octave. The amount is curved for fine vibrato: 10 % is 0.12 semitone, 50 % is 3. Cutoff moves 4 octaves, Decay 3 octaves of time, and the rest the knob's full travel.
- **Delay and Reverb work as sends** when a slot points at them, so what a note throws into the echo keeps ringing. The
  effects and the LFO rates are shared by all the notes, so there the newest note counts.
- **Chorus Type:** Chorus, Ensemble, Flange or Dual (two slow voices swept against each other).
- Accent to Delay gives echoes on the accents only.
- Retrig restarts an LFO on each new attack. Slides don't restart it.
- Only Pitch, Sub Level and Warmth reach the sub, and the effects touch only the top layer.

## Tips

- **Split** takes the lows out of the top to leave room for the sub. With Sub Level at 0, turn it down to Off.
- **Warmth** adds harmonics to the sub so that it is heard on phones and small speakers.
- For an 808, turn Top Level down, set Sub Sustain to 0 with a long Sub Decay, and use Punch for the knock.
- A sub note that would fall below about 31 Hz plays an octave higher instead of disappearing.

## Programs

100 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| ACID: Acid | Silver Box, Square Acid, Screamer, Climbing Acid, Folded Acid, Echo Throws, Living Acid, Soft Liquid, Rubber Square, Narrow Pulse, Ladder Acid, Bit Box, Long Tail, Tight Ticks, Hot Fuzz Line, Dub Acid, Octave Up, Detuned Acid, Two Bar Sweep |
| SUB: Subs | Deep Sub, Warm Sub, Pure Sine, Triangle Floor, Square Floor, Sub And Air, Short Dot, Sliding Floor, Breathing Sub, Two Octaves Down, Octave Shadow |
| 808: 808s | Long 808, Dirty 808, Short Knock, Clicky Long, Driven Tail, Gliding Boom, Folded Boom, Pitch Diver |
| PLUCK: Plucks | Round Pluck, Rubber Band, Funk Squelch, House Organ, Upright Thumb, Muted Pick, Slap Pop, Picked Octave, Hollow Wood, Garage Bump, Chorus Fingers |
| SYNTH: Synth basses | Model Bass, Fuzz Bass, Crushed, Two Saw Classic, Brassy Low, Simple Square, Eighties Pulse, Tape Warm, Glide Lead Bass, Power Fifth Grit, Velvet Triangle |
| REESE: Reeses | Reese, Wide Reese, Pumping Reese, Dark Water, Neuro Steps, Square Reese, Notched Drift, Rising Anger |
| WOB: Wobbles | Wobble, Triplet Growl, Wheel Wobble, Talk Box, Slow Yawn, Sixteenth Chew, Saw Down Saws, Square Switch, Dotted Lurch, Vowel Crawl |
| DIRT: Dirt | Garage Amp, Broken Speaker, Eight Bit Floor, Chainsaw, Folded Metal, Velocity Crunch |
| PULSE: Pulses | Rolling Offbeat, Trance Gate, Robot Steps, Triplet Roller, Gallop, Sidechained Saw, Tech Stab, Offbeat Organ |
| MOVE: On the move | Moving Pulse, Eight Bar Opening, Random Shapes, Slow Drift, Harder You Play, Flanged Crawl, Triplet Drift |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Bass Synth"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

Turn the mod wheel on WOB Wheel Wobble.

## Good to know

- Written for notes around C1 to C3 (MIDI 24 to 48). If your part is written higher, use Top Octave and Sub Octave.
- The top layer runs at twice the sample rate up to the drive. Heavy Fuzz on very high notes still aliases a little.
- No sequencer of its own: use the MPC's or grovr's. No MPE.
- CPU: about 0.3 % of one core on a recent Mac. Not yet measured on an MPC.
- The filters are written from the circuit equations. The effects are the ones every Groundswell synth shares.

## Build

```
/usr/bin/python3 "plugins/Bass Synth/art/make_art.py"
python3 tools/build.py "plugins/Bass Synth"
```

MIT licence, no third-party code.
