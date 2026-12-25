# Bass Synth

An acid bass with a separate, clean sub underneath, by Groundswell, for grovr and for Akai MPC standalone hardware.

It plays one note at a time on two layers. The **top** squelches: a saw or pulse through a resonant filter, then drive and
effects. The **sub** is a plain, solid wave with its own envelope. It never goes through the filter, the drive or the
effects, and it is always mono, so the low end holds still however wild the top gets.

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
| PLAY | Accent: Accent Build, Accent>Drive, Accent At. Keys: Slide When, Top Octave, Bend Range, Wheel>Cutoff. LFO: LFO Rate, LFO Sync, LFO Shape, LFO>Cutoff |
| FX | Top Effects: Tone, Chorus, Reverb. Delay: Delay, Delay Time, Delay Fdbk. These touch only the top layer |

**Filter:** Acid is a diode ladder (squelchy, darker at the same Cutoff), Ladder a transistor ladder (round, can whistle),
Clean a 12 dB filter (brighter, polite).

**Drive Type:** Warm (tube-like), Fuzz (hard clipping), Fold (wavefolding), Bits (fewer steps as it goes up).

## Tips

- **Split** takes the lows out of the top to leave room for the sub. With Sub Level at 0, turn it down to Off.
- **Warmth** adds harmonics to the sub so that it is heard on phones and small speakers.
- For an 808, turn Top Level down, set Sub Sustain to 0 with a long Sub Decay, and use Punch for the knock.
- A sub note that would fall below about 31 Hz plays an octave higher instead of disappearing.

## Programs

Init Acid, Silver Box, Square Acid, Screamer, Climbing Acid, Folded Acid, Deep Sub, Warm Sub, Long 808, Dirty 808,
House Organ, Round Pluck, Model Bass, Funk Squelch, Rubber Band, Reese, Wide Reese, Wobble, Triplet Growl, Fuzz Bass,
Crushed, Rolling Offbeat.

## Good to know

- Written for notes around C1 to C3 (MIDI 24 to 48). If your part is written higher, use Top Octave and Sub Octave.
- The top layer runs at twice the sample rate up to the drive. Heavy Fuzz on very high notes still aliases a little.
- No sequencer of its own: use the MPC's or grovr's. No MPE.
- CPU: about 0.3 % of one core on a recent Mac. Not yet measured on an MPC.
- The filters are written from the circuit equations. The effects are Cuttlefish's, simplified.

## Build

```
/usr/bin/python3 "plugins/Bass Synth/art/make_art.py"
python3 tools/build.py "plugins/Bass Synth"
```

MIT licence, no third-party code.
