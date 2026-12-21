# FM Drums

An FM drum synth for Akai MPC standalone hardware and the MPC desktop software, by Groundswell. Instrument,
0 in / 2 out, MIDI in.

The FM member of the Groundswell drum family: Analog Drums is analogue (808/909), Digital Drums digital (LXR
style), FM Drums FM. Every voice is the same small FM machine, so any pad can be any sound.

## The voice

A carrier and two sine modulators, A and B, **each with its own decay**. As the modulators fade at their own
speed the tone changes through the hit: a bright knock that melts into a sine, a ring that dulls, a snap.

| Bank | Controls |
|---|---|
| Carrier | Tune (20 Hz-8 kHz), Decay, Sweep (pitch drop at the hit; falls in about a fifth of Decay), Noise (highpassed, on the carrier's envelope) |
| Mod A | Ratio (to the carrier), Level (modulation depth), Decay, Feedback (A modulates itself: growl to noise) |
| Mod B | Ratio, Level, Decay, Algo |

**Algo**
- **Stack**: B → A → carrier. The deepest, most complex.
- **Twin**: A and B both modulate the carrier.
- **Split**: A modulates the carrier; B is heard as a second sine at B Level, for bells and two-tone percussion.

**Kit page**: Master, Drive, Accent (velocity → level), Vel FM (velocity → modulation depth: harder hits are
brighter), Kit Tune, and a Level per voice. The MIX page has a Pan and a **Choke** group per voice:
voices in the same group (1-3) cut each other off, as a closed hat cuts an open one. The Metal program
puts voices 5 and 6 in group 1.

Parameter order and ids are permanent: new parameters go at the end.

## Pads

MIDI notes 36-41 play voices 1-6, and the map repeats every 6 notes. The defaults: 1 Kick, 2 Snare, 3 Tom,
4 Clave, 5 Hat, 6 Bell. Drums are one-shots; retriggering a ringing voice fades the old hit over 3 ms.

## Programs

Init Kit, Deep (long sine kick, low toms), Metal (inharmonic ratios, ringing), Wood (knocks and marimba),
Broken (feedback and drive).

## Not here yet

- **Art**: the tile is drawn from the controls; no side picture.
- Multi-out and a desktop layout.

## CPU

Three table sines and three envelope multiplies per sounding voice per sample: about 0.1-0.2 % of a laptop
core with the kit playing.

## Licence

MIT. Original code.
