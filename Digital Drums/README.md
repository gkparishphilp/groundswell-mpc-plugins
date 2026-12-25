# Digital Drums

A digital drum synth for Akai MPC standalone hardware and the MPC desktop software, by Groundswell. Six deep
voices in the shape of the LXR-02 school of digital drum machines. Instrument, 0 in / 2 out, MIDI in.

The digital half of the Groundswell drum family: Analog Drums is the analogue 808/909 machine, with 16 shallow
voices; Digital Drums has 6 deep ones. It grew out of the LXR-style engine in grovr's built-in drum machine (Triggerfish),
rebuilt here as an instrument of its own so the two characters stop sharing one face.

## The pads

| Note | Trigger | Note | Trigger |
|---|---|---|---|
| 36 C1 | Drum 1 (a kick by default) | 40 | Clap |
| 37 | Drum 2 (a tom) | 41 | Closed Hat |
| 38 | Drum 3 (an FM zap) | 42 | Open Hat |
| 39 | Snare | 43 | Drum 1 again |

The map repeats every 8 notes. The closed and open hat are one voice, so each cuts the other off. Drums are
one-shots: note-offs are ignored. Retriggering a ringing voice fades the old hit over 3 ms.

## The voices

Every voice page has three banks. The sections are the same on every page; what is in them depends on the voice.

**Drum 1, 2, 3**
- Oscillator: Tune (±, from 55 Hz: kick to perc), Wave (Sine, Tri, Saw, Rect, Pulse, Noise), FM Amt and
  FM Ratio (a sine modulator; its depth follows the pitch envelope, so FM hits hardest at the attack).
- Envelope: Attack, Decay (the hit ends exactly here), Slope (0 % exponential, 50 % linear, 100 %
  logarithmic: holds, then drops), Pitch (the pitch drop's depth; its time follows Decay).
- Colour: Click (a few-ms pitch spike and noise tick), Filter (lowpass), Drive, Crush.

**Snare**: Tune, Wave (the body), Noise (body vs noise), Noise Frq (the noise's bandpass); Attack, Decay,
Slope, Repeat (0-6 quick bursts before the decay: a flam, or a clap); Click, Filter, Drive, Crush.

**Clap** (a 3-operator FM voice: a carrier and two sine modulators): M1 Ratio, M1 Depth, M2 Ratio, M2 Depth;
Tune, Wave, Filter (highpass), Crush; Attack, Decay, Slope, Repeat (3 by default: the clap). With Repeat at
0 and a long Decay it is a cymbal.

**Hats** (the same FM voice): the FM bank; Tune, Wave, Filter (highpass), Crush; Attack, Closed (decay of the
closed note), Open (decay of the open note), Slope.

**Kit**: Master, Drive (kit saturation), Accent (how much velocity changes the level), Kit Tune; a Level and a
Pan per voice.

Crush is sample-rate and bit reduction together: 0 % is off, 100 % is about 1 kHz and 4 bits.

Parameter order and ids are permanent: new parameters go at the end.

## Pages

Banks layout (`docs/ui-banks.md`), 8 pages, the most the MPC allows: KIT, DRUM 1, DRUM 2, DRUM 3, SNARES, CLAPS,
HATS, PAN. Each voice is one page of three Q-Link banks.

## Programs

Init Kit, Techno (long driven kick, flammed snare), Electro Zap (pitch-swept FM), Crushed, Industrial (rect
kick, heavy drive, a long metal clap), Minimal (short, dry and clicky).

## Where it comes from

The parameter set follows how the LXR-02 owner's manual describes the machine's sections (OSC, AEG, MOD, FM,
Click, FIL, Mix): names and ranges only. The firmware was not read, and no code was taken. The oscillators,
envelopes, FM and crusher are written from scratch here.

Left out, to fit the MPC's 8 pages: the per-voice LFOs and mod matrix, Morph between kits, the sample-ROM click
mode, filter type and resonance controls, and per-voice output routing.

## What is not here yet

- **Art.** No side picture yet; the tile is drawn from the controls. Drop a picture in `assets/` and point
  `"side"` and `"background"` at it (see Analog Drums's `art/make_art.py`).
- **Multi-out** and **a desktop layout**, as for Analog Drums.

## CPU

Only sounding voices run; every curve is one multiply per sample. Six voices at once measure about 0.1 % of
real time on a laptop core.

## Licence

MIT. Original code.
