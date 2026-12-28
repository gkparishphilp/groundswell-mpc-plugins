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

The 16 standard drum pads every Groundswell kit shares (`docs/drum-pads.md`). Six are the voices; the others, in *italics*,
are stand-ins made from a voice's current settings with the pitch, decay or noise moved, so they follow its knobs.

| Note | Pad | Note | Pad | Note | Pad | Note | Pad |
|---|---|---|---|---|---|---|---|
| 36 C1 | Kick (V1) | 37 | Snare (V2) | 38 | *Clap (V2)* | 39 | *Rim (V4)* |
| 40 | Closed Hat (V5) | 41 | *Open Hat (V5)* | 42 | *Crash (V5)* | 43 | Bell (V6) |
| 44 | *Low Tom (V3)* | 45 | Mid Tom (V3) | 46 | *High Tom (V3)* | 47 | Clave (V4) |
| 48 | *Low Conga (V3)* | 49 | *High Conga (V3)* | 50 | *Shaker (V5)* | 51 | *Low Kick (V1)* |

**New in 1.1.** Before, notes 36-41 were voices 1-6 in order, so patterns written then play different drums. The voices and
programs sound as they did.

Every other note wraps onto these 16. The closed and open hat cut each other off; a stand-in never cuts off the voice it
borrows, unless you put that voice in a Choke group. Drums are one-shots; retriggering a pad fades its old hit over 3 ms.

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
