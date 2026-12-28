# Chromatic Sample Player

Plays recordings up and down the keyboard, by Groundswell, for Akai MPC standalone hardware and for grovr. It is the plugin
version of grovr's Abalone.

Give it one recording and it plays it at any pitch. Give it several, each named with its note, and every key plays the
nearest one. Sixteen voices, with loops, a filter, two envelopes, two LFOs, four mod slots and effects.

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
| SAMPLE | Recording: Sound, Start, End, Reverse. Loop: Loop, Loop Start, Loop End, Loop Fade. Pitch and Level: Tune, Fine, Drift, Master |
| PLAY | Keys: Trigger, Voices, Glide, Bend Range. Touch: Velocity, Vel>Start, Wheel Vibr. Amp Envelope: ADSR |
| FILTER | Filter: Filter, Cutoff, Resonance, Drive. Movement: Env Amount, Key Track, Vel>Cutoff. Filter Envelope: ADSR |
| LFO | LFO 1 and LFO 2, each: Rate, Sync, Shape, Retrig |
| MOD | Four slots, one per column: Source, Destination, Amount |
| FX | Colour and Space: Lo-Fi, Chorus, Reverb, Reverb Size. Delay: Delay, Delay Time, Delay Fdbk. Stereo: Pan, Spread |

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

## Modulation

A slot adds to its knob without moving it, and several can share a destination.

**Sources:** LFO 1, LFO 2, Filt Env, Amp Env, Velocity, Key (C3 is neutral), Random (one draw per note), Mod Wheel, Aftertouch.

**Destinations:** Pitch, Cutoff, Resonance, Drive, Env Amount, Level, Pan, Start (read when the note starts), Lo-Fi, Chorus,
Delay, Reverb, LFO 1 Rate, LFO 2 Rate. At 100 % a source moves the knob its full travel, except Pitch (12 semitones) and
Cutoff (4 octaves). Lo-Fi, the effects and the LFO rates are shared by all voices, so there the newest note counts. Delay and
Reverb work as sends when a slot points at them.

## Programs

Init, Tine Keys, Harbour Vibes, Marimba, Kalimba, Nylon, Music Box, Drawbar Organ, String Machine, Breath Choir, Soft Brass,
Solo Cello, Minor Stab.

What a sampler does to them: Lo-Fi Keys, Reverse Vibes, Frozen Tines, Dark Choir Pad, Swell Strings, Acid Organ, Growl Cello,
Pluck Bass, Stab Machine, Gated Choir, Scattered Box.

A program picks its Sound by number, so replacing folder 3 changes the programs that use it. Use 13 to 32 for your own.

## For a host that hands over samples (grovr)

`loadSample()` (see the SDK's `docs/host-samples.md`):

| Slot | What it takes |
| --- | --- |
| 0 to 127 | The recording whose root is that MIDI note. `numFrames` 0 removes it |
| 128 to 255 | Loop points for root (slot - 128): one channel of two values, start and end as fractions 0..1 of the recording; two zeros mean it doesn't loop. `numFrames` 0 goes back to the loop found automatically. Can come before its audio |

- After the first call only the host's recordings play, and Sound reads "Host". A call for one note leaves notes playing on
  the others alone.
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
