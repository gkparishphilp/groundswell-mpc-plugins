# Soundings

**An EQ that listens.** An MPC insert effect by Groundswell.

Sailors take soundings to learn what is under them before they steer. Put Soundings on a track, press **Learn** while it plays,
and it works out what the track has too much or too little of. **Amount** sets how much of that advice you take. Under it is a full
EQ to shape by hand, and a screen that shows the sound with your curve over it.

Stereo in, stereo out, no delay. MIT licence; original code. The filters follow M. Vicanek's "Matched Second Order Digital Filters".

## Start here

1. Choose a **Target**: what this track should sound like. **Smooth** has no ideal in mind: it only evens out bumps and holes.
2. Play the loudest part of the song and switch **Learn** on. It listens for four bars (4 to 12 seconds; 8 if the song is not playing)
   and switches itself off. Silence does not count. Switch it off yourself to stop early; it needs at least a second.
3. Turn **Amount**: 0 is no change, 100 is the whole correction. 40 to 70 is usually enough.
4. Hold **Before** to hear the sound without Soundings. With Auto Level on, both are about equally loud, so you judge the tone
   and not the volume.

Changing Target afterwards works the correction out again: there is no need to listen twice. What it heard is saved with the song, and
trying programs does not lose it. To forget it, set Amount to 0 or Learn again.

## The controls

**MAIN**
- **Learn, Target, Amount, Before**: as above. The correction is never more than +7 or -10 dB, and it does not lift a range where there is
  next to nothing, because that would only lift noise.
- **Tame**: turns down what rings or whistles, only while it does, in 40 narrow bands. It looks for what stands out from the octave either side.
  With its Focus on Ess it listens for S sounds instead and dips everything above 5 kHz while one lasts.
- **Air**: a wide, gentle lift at the very top, up to 12 dB.
- **Auto Level**: undoes the change in loudness the EQ makes, going by what your track contains. **Output** comes after it.

**ENDS**: **Low Cut** and **High Cut** (off at the ends of their travel), **Cut Slope** for both, and a low and a high shelf.

**MIDS, MID 3**: three bells with **Freq**, **Gain**, **Q** and **Dyn**. Dyn moves the gain while that range is louder than it usually is: -6 on
a harsh range dips only the harsh moments; +4 on drums lifts only the hits. There is no threshold to set. Gain and Dyn together stop at 18 dB.

**MID 3** also has **Listen**: hold it to hear only what the band in **Listen To** works on. For Tame you hear what it takes away.

**MORE**: where each band works (**Stereo**, the **Middle**, or the **Sides**), **Width**, **Mono Bass** (below it, everything is in the
middle), **Tame Focus** (All, Mud, Harsh, or Ess for the S sounds of a voice), **Tame Speed**, and **Display** to switch the screen off.

**The screen**: 31 columns, a third of an octave each. The bars are the sound after the EQ, the gold line is the curve, and the middle line is 0 dB (the
top is +15). A band that works only on the sides is not in the curve, and neither is Tame.

## MPC Sample (Knob FX)

Knobs: Amount, Tame, Air. With SHIFT: Learn, Target, Low Cut.

## Programs

Each is a starting point, and chooses a Target as well, so after Learn it also corrects. They were written and levelled by measurement, not
by ear: trust yours.

<!-- bank -->
| Program | What it does |
|---|---|
| Flat | Does nothing until you press Learn or turn something |
| MIX Gentle Polish | A little less mud, a little more air |
| MIX Learn And Match | Made for Learn: play the loudest part, then set Amount |
| MIX Warm And Wide | Rounder, wider, with the bass in the middle |
| MIX Loud Smile | More bottom, more top, less middle |
| MIX Clear The Mud | Takes the fog out, more when it gets thick |
| MIX Side Sparkle | Brightens the edges and leaves the middle alone |
| MIX Dark Room | Soft and late at night |
| VOX Clear Voice | Rumble out, words forward, no bite |
| VOX Smooth Ess | Catches each S and lets the rest through |
| VOX Close And Warm | Near the mic, never sharp |
| VOX Airy Double | Thin and silky, to sit behind a lead voice |
| VOX Rap Up Front | Every word over a busy beat |
| DRUM Punchy Kit | Weight, snap, and no cardboard |
| DRUM Live Hits | Only the hits get brighter and bigger |
| DRUM Tight Loop | A sampled loop, cleaned up |
| DRUM Dusty Kit | An old record's drums |
| DRUM Cymbal Relief | For hats and crashes that hurt |
| KICK Deep Thump | Low weight, a hole in the middle, and a click |
| KICK Beater Click | Heard on small speakers |
| KICK Leave Room | Weight at 55 Hz, a gap above it for the bass |
| SNARE Crack | Body and snap without the box |
| SNARE Fat Back | Big and round |
| SNARE Ring Out | Takes the ring off the drum and leaves the hit |
| BASS Solid Ground | Even and firm on every note |
| BASS Small Speakers | Brings up what a phone can play |
| BASS Duck The Kick | Dips at 60 Hz when that range gets loud |
| BASS Round Sub | Only the bottom |
| BASS Mono Floor | Keeps a wide synth bass centred down low |
| GTR Sit In The Mix | Out of the bass's way, still there |
| GTR Strummed Shimmer | Acoustic strings and no boom |
| GTR Tame The Fizz | For a distorted amp that is all teeth |
| GTR Solo Lift | Steps forward |
| KEYS Open Piano | Clears when you play big chords |
| KEYS Electric Warmth | Bell tones that never poke |
| KEYS Behind The Singer | Leaves the middle for a voice |
| SYNTH Silk Pad | Smooth, wide and out of the way |
| SYNTH Lead Cut | Present but not piercing |
| SYNTH Big Room | Wide and bright over a solid floor |
| FIX Hum And Rumble | Mains hum at 60 and 120 Hz. In a 50 Hz country, set Freq 1 to 100 |
| FIX Ringing Room | Turns down whatever rings, wherever it is |
| FIX Boxy Recording | Out of the cupboard |
| FIX Harsh Sample | Takes the edge off |
| FIX Thin Sample | Puts a body back |
| FX Telephone | A voice down the line |
| FX Radio Next Door | Through the wall, in mono |
| FX Underwater | Ears below the surface |
| FX Hollow Middle | Scooped and strange |
<!-- /bank -->

## Honest notes

- The targets are our own, drawn by hand from how such tracks are commonly balanced. They were not measured from records, and they know nothing about
  your style: if Full Mix makes your music too bright or too dark, use less Amount, or Smooth.
- Learn hears one track. It can't know that the bass and the kick are fighting; that needs two copies that talk to each other, which this version can't do.
- Learn corrects the overall balance in 16 wide bands. For one narrow whistle use Tame, or a Mid with a high Q.
- Tame can take a long, pure note (a flute, a sine bass above 180 Hz) for a ring. Use less, or a Focus that leaves it out.
- Bells near 16 kHz differ from the ideal curve by up to 1.6 dB at 44.1 kHz; below 10 kHz it is a small fraction of that.
- There is no limiter: a big boost with Auto Level off can go over full scale.
- The live screen sends the MPC up to about 700 small updates a second. It has not been tried on hardware yet; if anything feels slow,
  switch Display off.

## CPU

On a desktop, per copy: 0.13% of one core when flat, 0.2% with five bands, 0.34% after Learn, 0.27% with Tame, 0.65% with everything on.
With the screen and Auto Level off, 0.04%. An MPC is roughly 10 to 20 times slower, so expect 2 to 7% of one core in normal use. Not measured on hardware.

## Parameters

| # | Name | Range | Default |
|---|---|---|---|
| 0 | Output | -24..12 dB | 0 |
| 1 | Learn | Off / On, goes off by itself | Off |
| 2 | Target | Smooth, Full Mix, Drums, Kick, Snare, Bass, Vocal, Guitar, Keys, Synth | Smooth |
| 3 | Amount | 0..100 % | 60 |
| 4 | Before | hold | - |
| 5 | Tame | 0..100 % | 0 |
| 6 | Air | 0..100 % | 0 |
| 7 | Width | 0..200 % | 100 |
| 8 | Low Cut | Off, 20..500 Hz | Off |
| 9, 10 | Low Freq, Low Gain | 30..500 Hz, +-15 dB | 100, 0 |
| 11 | Cut Slope | 12 / 24 dB per octave | 12 |
| 12 | High Cut | 2..20 kHz, Off | Off |
| 13, 14 | High Freq, High Gain | 1..16 kHz, +-15 dB | 6 kHz, 0 |
| 15-18 | Freq 1, Gain 1, Q 1, Dyn 1 | 30 Hz..16 kHz, +-15 dB, 0.3..12, +-12 dB | 250 Hz, 0, 1, Off |
| 19-22 | Freq 2, Gain 2, Q 2, Dyn 2 | the same | 1 kHz, 0, 1, Off |
| 23-26 | Freq 3, Gain 3, Q 3, Dyn 3 | the same | 3.5 kHz, 0, 1, Off |
| 27, 28 | Listen, Listen To | hold; Low, Mid 1-3, High, Tame | -, Mid 1 |
| 29-33 | Low Place, Place 1-3, High Place | Stereo / Middle / Sides | Stereo |
| 34 | Mono Bass | Off, 20..400 Hz | Off |
| 35, 36 | Tame Focus, Tame Speed | All / Mud / Harsh / Ess, 0..100 % | All, 50 |
| 37, 38 | Auto Level, Display | Off / On | On |
| 39-54 | Heard 1-16 | what Learn heard; saved, not shown | - |
| 55-116 | Spec 1-31, Curve 1-31 | the screen; written by the plugin, not saved | - |

## Tests and pictures

`tests/listentest.cpp` checks the filters against the analogue curves, that a flat Soundings changes nothing at all, Learn on a known fault, Tame, Ess,
Dyn, Auto Level, the places, clicks on 22 control changes, random settings at three sample rates, the screen, every program and CPU, and renders
`build/soundings-demo.wav`. The pictures are drawn by `art/make_art.py` (it needs Pillow).
