# Chromatic Sample Player

Plays recordings up and down the keyboard, by Groundswell, for Akai MPC standalone hardware and for grovr. It is the plugin
version of grovr's Abalone.

Give it one recording and it plays it at any pitch. Give it several, each named with its note, and every key plays the
nearest one. Sixteen voices, with loops, a filter, three envelopes, two LFOs, four mod slots and effects.

## New in 1.2.1

- **No more click at the loudest point of a recording.** Rounding could push that one sample over the limit, and it was then
  played as silence. The brass sounds had it, and your own recordings could too.

## New in 1.2

**100 programs instead of 24**, grouped by kind and all set to about the same loudness. The 24 old ones are all still here, with a category in front of the name. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

## New in 1.1.1

MODS, MATRIX and FX, the tabs every Groundswell synth shares, are now a group of their own on the MPC's second function
key, so this synth's own tabs fit without scrolling. The sound and saved songs are unchanged.

## New in 1.1

**The same MODS, MATRIX and FX tabs as every Groundswell synth.** The last three tabs now have the same controls in the
same places on Analog, Wavetable, Macro, FM and Bass Synth and on Chromatic Sample Player. New here: a modulation envelope, more LFO shapes and modes with a fade, and full effect controls.

The built-in programs were converted to sound as before. The random LFO shapes draw different values than they did.

**Projects saved with an earlier version:** the synth's own controls load as they were, but the LFOs, the mod envelope,
the mod slots and the effects start from their defaults, because their controls changed. Set those again, or start from the program.

## Your own sounds on the MPC

A plugin on the MPC can't open the file browser, so sounds are folders on the drive, in
`Groundswell - VST - Chromatic Sample Player/Content/Sounds`:

```
Content/Sounds/
  13 My Piano/
    My Piano C2.wav
    My Piano F#2.wav
    My Piano C3.wav
```

- The number is the position of the **Sound** knob, 1 to 32. 1 to 12 are the starter sounds.
- The note goes in the file name. **C3 is middle C** (MIDI note 60), as on the MPC. Without one, the root note stored in the
  WAV is used, or else C3, so a single file with any name works.
- One file per note, 32 files at most, mono or stereo WAV at any rate, up to 60 seconds each.
- Turn Sound away and back to load a folder you have just added. Its name shows the next time the plugin is loaded.

A tie between two recordings goes to the higher one, because pitching down sounds more natural than pitching up. One
recording every 6 to 9 semitones sounds natural; a single one stretched further turns into an effect, which can be the point.

## Pages

| Page | Rows |
| --- | --- |
| SAMPLE | Recording: Sound, Start, End, Reverse. Loop: Loop, Loop Start, Loop End, Loop Fade. Pitch: Tune, Fine, Drift, Bend Range |
| PLAY | Keys: Trigger, Voices, Glide, Wheel Vibr. Touch: Velocity, Vel>Start, Vel>Cutoff. Output: Pan, Spread, Lo-Fi, Master |
| FILTER | Filter: Filter, Cutoff, Resonance, Drive. Movement: Env Amount, Key Track |
| ENV | Amp Envelope: Amp Attack, Amp Decay, Amp Sustain, Amp Release. Filter Envelope: Filt Attack, Filt Decay, Filt Sustain, Filt Release |
| MODS | LFO 1 / LFO 2 (Shape, Rate, Mode, Fade) / Mod Envelope (ADSR) |
| MATRIX | Source / Destination / Amount, one column for each of the four slots |
| FX | Chorus (Amount, Rate, Depth, Type) / Delay (Amount, Time, Feedback, Tone) / Reverb (Amount, Size, Tone, Pre-delay) |

- **Loop:** Off plays to the end. Auto uses the loop points stored in the file, or a stretch it found by itself when the
  sound loaded. Set uses Loop Start and Loop End. Loop Fade crossfades the join (in Auto by 40 ms at most).
- **Trigger:** Gate stops when you let go. One-Shot plays to the end and ignores Loop.
- **Voices:** Poly, Mono (each note starts the recording again) or Legato (an overlapping note only changes the pitch).
  Glide works in all three.
- **Vel>Start:** soft notes skip up to this much of the start, which takes the edge off the attack.
- **Drift:** each note is out of tune by a random amount up to this.
- **Tune** changes the pitch of the recordings, so far settings change their character. To play higher or lower with the
  nearest recording, transpose the notes instead.
- **Filter:** 12 dB (gentle), Ladder (24 dB, creamy), Acid (24 dB, squelchy, driven after the peak), Growl (driven into the
  resonance). The same four as Analog Synth.
- **Lo-Fi:** an old sampler: fewer bits and a slower clock.

## Modulation and effects

- **LFO Rate** shows Hz in the Free and Retrig modes and note lengths in the synced ones.
- **LFO Mode:** Free is one LFO for all the notes. Retrig gives each note its own, from the start. Sync follows the song
  position. Sync Rtg gives each note its own, at the song's tempo. **Fade** brings an LFO in after the note starts.
- **The matrix** has four slots. Each takes a source, sends it to a destination and scales it by an amount from -100 to
  100 %. A slot adds to the knob without moving it, and several slots can share a destination.
- **Sources:** LFO 1, LFO 2, Mod Env, Filt Env, Amp Env, Velocity, Key (C3 is neutral), Random (one draw per note), Mod Wheel, Aftertouch.
- **Destinations:** Pitch, Cutoff, Resonance, Level, Pan, Chorus, Delay, Reverb, LFO 1 Rate, LFO 2 Rate, Drive, Env Amount, Start (read when the note starts), Lo-Fi.
- At 100 % Pitch moves an octave. The amount is curved for fine vibrato: 10 % is 0.12 semitone, 50 % is 3. Cutoff moves 4 octaves, and the rest the knob's full travel. Lo-Fi is shared by all the notes.
- **Delay and Reverb work as sends** when a slot points at them, so what a note throws into the echo keeps ringing. The
  effects and the LFO rates are shared by all the notes, so there the newest note counts.
- **Chorus Type:** Chorus, Ensemble, Flange or Dual (two slow voices swept against each other).

## Programs

100 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| BASS: Basses | Pluck Bass, Growl Cello, Acid Organ, Organ Floor, Marimba Sub, Dub Tine, Brass Low, Crunchy Nylon, Cello Deep, Stab Drop |
| LEAD: Leads | Solo Cello, Vibes Glider, Driven Organ Solo, Brass Solo, Choir Voice, Lo-Fi Whistle, Kalimba Echo Lead, Filtered Strings |
| KEYS: Keys | Tine Keys, Lo-Fi Keys, Drawbar Organ, Bright Tines, Tremolo Tines, Smoky Tines, Cassette Organ, Gospel Swirl, Music Box Piano, Chopped Record, Velvet Vibes, Crunchy Tines, Organ And Dust |
| PLUCK: Plucks | Nylon, Kalimba, Nylon Echo, Muted Nylon, Tiny Kalimba, Filtered Tine, String Spike, Skipping Needle, Box Arpeggio, Marimba Ticks, Choir Drops |
| BELL: Bells and mallets | Marimba, Harbour Vibes, Music Box, Scattered Box, Octave Vibes, Low Gong Box, Worn Vibes, Shimmer Bars, Deep Marimba, Kalimba Choir |
| CHORD: Chords and stabs | Minor Stab, Stab Machine, Dub Stab, Deep House Stab, Backwards Stab, Crushed Rave, Tape Stab, Gated Stab Loop |
| STRG: Strings and brass | Swell Strings, String Machine, Soft Brass, Cello Section, Octave Strings, Lo-Fi Strings, Swelling Horns, Solo Brass Swell, Dark Cellos |
| VOX: Voices | Breath Choir, High Choir, Radio Choir, Formant Sweep, Choir Swell, Lo-Fi Ooh |
| SEQ: In time with the song | Gated Choir, Sixteenth Strings, Stepped Organ, Pumping Choir, Start Scrambler, Random Mallets, Filter Bounce Brass, Choir Chopper |
| PAD: Pads | Frozen Tines, Dark Choir Pad, Frozen Vibes, Cello Fog, Organ Clouds, Brass Horizon, Stretched Box, Night Tape, Tine Halo, Nylon Mist, Choir Undertow |
| FX: Effects and atmospheres | Reverse Vibes, Backwards Cello, Radio Ghosts, Falling Box, Broken Tape |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Chromatic Sample Player"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

A program picks its Sound by number, so replacing folder 3 changes the programs that use it. Use 13 to 32 for your own.

## For a host that hands over samples (grovr)

`loadSample()` (see the SDK's `docs/host-samples.md`):

| Slot | What it takes |
| --- | --- |
| 0 to 127 | The recording whose root is that MIDI note. `numFrames` 0 removes it |
| 128 to 255 | Loop points for root (slot - 128): one channel of two values, start and end as fractions 0..1 of the recording; two zeros mean it doesn't loop. `numFrames` 0 goes back to the loop found automatically. Can come before its audio |

- After the first call only the host's recordings play. A call for one note leaves notes playing on the others alone.
- The web build can't read `Content/Sounds`, so Sound changes only its own name there: 1 to 12 read as the starter sounds, 13
  to 32 as empty. For the choice to be heard, the host hands over that folder's files: clear the old roots, then send each
  WAV to the slot of the note in its name, and leave the loop slots clear. It then sounds as it does on the MPC.
- A zone's own start and end are the host's to cut before handing it over; the loop fractions are then of the cut audio.
- Loop has to be on Auto for the host's loops to play.
- Up to 12 million samples per instance in a web build (about 4.5 minutes of mono at 44.1 kHz), inside grovr's 64 MB. More
  returns false. Before any samples arrive a plain built-in tone plays.
- Taking in a 6-second stereo recording costs several milliseconds, more than one audio block: send zones one message at a time.
- For grovr's wrapper, hoist `<map>` along with what Sample Drums needs. The namespace is `player`.

## Good to know

- Not included: velocity layers, round robin, time stretching, MPE.
- Recordings are kept at 16 bits. Notes more than half an octave above their root read half-, quarter- or eighth-rate
  copies, so one recording played high doesn't fill with aliasing.
- Files load in the background, so a change of Sound is heard a moment later, and stops the notes that were playing.
- CPU: well under 1 % of one core on a recent Mac. Not yet measured on an MPC, and not yet tried on one.
- The starter sounds are rendered from Groundswell's FM Synth, Analog Synth and Hammerhead. Nothing is sampled from elsewhere.

## Build

```
python3 "plugins/Chromatic Sample Player/tools/make_sounds.py"      # only to render the starter sounds again
/usr/bin/python3 "plugins/Chromatic Sample Player/art/make_art.py"
python3 tools/build.py "plugins/Chromatic Sample Player"
```

`tests/player_test.cpp` checks what the host simulator can't: samples from a host, pitch, zones, loops, clicks and loading
while playing.

MIT licence, no third-party code.
