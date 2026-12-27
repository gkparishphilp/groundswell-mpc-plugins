# FM Synth

A four-operator FM synthesizer by Groundswell, for grovr and for Akai MPC standalone hardware.

Four operators, each with its own waveform, ratio, level and envelope, wired together by one of eight algorithms.
Operators that reach the output (blue in the diagram) are heard. Operators that feed another one (violet) shape its
tone: turn a violet operator's Level up and the sound gets brighter, and its envelope makes that brightness move.

## Pages

| Page | Rows |
| --- | --- |
| MAIN | Voice: Algorithm, Feedback, FM Amount, Env Time. Shift and Drive: Shift, Shift By, Shift Steps, Drive. Unison and Output: Unison, Detune, Width, Master |
| OP 1 to OP 4 | Pitch: Ratio, Fine, Tuning (Ratio or Fixed), Fixed. Level and Wave: Level, Velocity, Key Scale, Wave. Envelope: Attack, Decay, Sustain, Release |
| TONE | Filter: Filter, Cutoff, Resonance, Filter Env. Filter Envelope: ADSR. Effects: Chorus, Delay, Delay Time, Reverb |
| MOD | LFO: Shape, Rate, Sync, Fade. LFO To: Pitch, Level, FM, Cutoff. Pitch: Play Mode, Glide, Pitch Env, Pitch Time |
| MPE | The standard MPE settings |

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
- With LFO Sync on, LFO Rate steps through note values.

## Programs

Init EP, Tine Keys, Reed Keys, Snap Clav, Drawbars, House Organ, Glass Bell, Tower Bell, Music Box, Marimba, Vibes,
Solid Bass, Growl Bass, Log Drum, Acid FM, Saw Lead, Whistle, Brass, Flute, Glass Pad, Ensemble, Deep Drift,
Pluck Stab, Circuit Talk. With Shift: Vowel Bass and Five Colours (Cycle), Touch Keys (Velocity), Dice Mallet (Random).

## Good to know

- Polyphony: 12 notes; 8 with Unison 2; 5 with Unison 4.
- Modulation depth is limited automatically on very high notes with high ratios, to keep aliasing down.
- MPE has fixed targets: Press adds FM and a little level, Slide moves the FM amount and the cutoff.
- CPU: under 1 % of one core on a recent Mac with 12 notes held, or with Unison 4 and all effects on. Not yet measured on
  an MPC.
- The algorithms are the ones common to four-operator synths. It does not load DX or TX patches.
- The effects are Wavetable Synth's, simplified.

## Build

```
/usr/bin/python3 "plugins/FM Synth/art/make_art.py"
python3 tools/build.py "plugins/FM Synth"
```

MIT licence, no third-party code.
