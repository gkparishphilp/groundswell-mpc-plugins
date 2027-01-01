# Pressure

**A compressor and saturator with a lot of character.** An MPC insert effect by Groundswell.

There are plenty of clean, transparent compressors. Pressure is not one of them. One big **Depth** knob
squeezes harder the deeper you go, and the output stays at the same loudness, so turning it up makes the
sound thicker, denser and dirtier, not just louder. Four **Hulls** give it four personalities, **Implode**
blows a drum loop apart, and the saturation **growls** harder the more it compresses.

Insert effect, stereo in / stereo out. MIT licence.

## New in 1.3

- **43 programs** (there were 21), in groups. The 21 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## New in 1.2

- **Dive**, a button to hold: the sound plunges into a full Implode crush, and comes up exactly where it was when
  you let go. **Dive Time** makes the way down last from an instant to 4 bars. See "Dive" below.
- The panel is on the standard Groundswell layout, with the caged lamp in the side panel still burning with the squeeze.
- 21 programs (there were 8), grouped by use. The 1.1 programs keep their names and sound exactly the same, but their
  numbers have changed. Songs made with 1.1 open and sound as they did.

## How it works

```
in ─┬──────────────────────────────────────────────────── dry (delayed 23 samples) ──┐
    │                                                                                │
    ├─► [Mid/Side] ─► gain element ─► [back to L/R] ─► makeup ─► saturator (2x) ──── wet
    │        ▲                                                Tape / Tube / Iron     │
    │   detector: SC HPF ─► peak or RMS ─► Link ─► curve ─► attack / release ─► Bloom   │
    │   (Bite, Bus listen to the input; Glass, Valve listen to their own output)        │
    │                                                                                ▼
    └─► level tracker (sets the reference)                Blend ─► loudness match ─► + Breath ─► Output
```

- **The reference.** Pressure has no threshold or input knob. It follows the level of what you feed it (a
  slow peak envelope and a slow RMS, a few seconds long, pulled a little towards -14 dBFS) and sets the
  threshold relative to that. So Depth does about the same amount of squeezing on a quiet single sound,
  a hot drum bus or a full mix. Loud and quiet sections of a song keep most of their difference; loud
  passages are squeezed slightly more. The saturator is scaled to the same reference, so how dirty it gets
  does not depend on how hot the track arrives either.
- **Depth** moves everything together along a tuned curve: the threshold drops (from a few dB under the
  programme's peaks down to 25–30 dB under them), the ratio rises (each Hull has its own range), the
  saturation builds, and in Auto timing the attack and release get quicker, so it gets denser.
- **Loudness match.** Two parts. Most of the gain the compressor takes away comes straight back
  (predicted from the curve), so a Depth move is roughly level at once; then a slow measurement of input
  against output (a 100 Hz high-passed RMS, settling over about 1.5 s, at most ±9 dB) trims the rest. In
  the tests, every Hull at every Depth stays within 0.3 dB of the input on drums, bass and a mix, and every
  program within 0.1 dB. The measurement makes the match honest for A/B comparisons, but it is a slow
  automatic gain: after a big jump you may hear the level settle for a second or so. **Output** comes after
  it, for when you actually want it louder.

## The Hulls

Measured at Depth 60 with a -6 dBFS tone burst (attack: time to 63 % of the gain reduction; release: time
to recover 90 %).

| Hull | Character | Detector | Curve | Attack | Release |
|---|---|---|---|---|---|
| **Glass** | Slow, smooth optical. Gentle on peaks, glues vocals and pads | RMS (12 ms), feedback | Very soft knee (14 dB), 2:1 → 6:1 | ~10 ms | Two-stage: ~350 ms after a short hit, ~1.5 s after a long squeeze |
| **Bite** | Fast, aggressive transistor grab, slightly dirty: the gain element adds even harmonics the harder it grabs | Instantaneous peak, feed-forward | Hard knee (3 dB), 4:1 → 14:1 | ~0.5 ms | ~150 ms, no memory |
| **Valve** | Variable-mu tube style: soft at the threshold, firmer the harder you push, warm glue | RMS (20 ms), feedback | The ratio rises with level, up to 3:1 → 10:1 | ~15 ms | ~0.8 s; about 1.6 s after a long squeeze |
| **Bus** | Tight, punchy console/VCA glue for drum buses and the master | RMS (3 ms), feed-forward | Medium knee (6 dB), 2:1 → 6:1 | ~6 ms | ~450 ms auto release: slower after a long squeeze, so it does not pump by accident |

- **Feedback Hulls** (Glass, Valve) listen to their own output, the way the old optical and tube designs
  do. That makes them rounder and more programme-dependent, and it makes them react two to three times
  faster than their attack setting, because the loop speeds them up (Glass's Auto attack at Depth 60 is
  set to 28 ms and reaches 63 % in 10 ms). Bear that in mind with a manual Attack.
- **Slow attacks let transients through.** On drums, Glass and Valve at medium Depth leave the hits alone
  and squeeze what is between them, so at the same loudness the peaks come out a few dB hotter (+3.5 dB in
  the demo). That is the punch of a slow compressor; mind your headroom when using them on the master.
- **Implode** is the all-buttons-in trick taken further. It works on every Hull (always with Bite's peak
  detector) and is most at home on Bite and drums. The curve is close to a limiter, and past 6 dB over it
  folds back: the louder the hit, the quieter it comes out, so the room and the tails explode around it.
  The attack is fast, the Auto release shortens and overshoots (extra Bloom), and the saturator is driven
  about 10 dB harder with extra asymmetry, reacting to each hit the moment it arrives. On the test drums
  it more than doubles the gain reduction and takes a 110 Hz tone from 3 % to 20 % distortion.

## Dive

Hold **Dive** and, over the **Dive Time**, Depth goes to at least 80 %, Growl to at least 70 %, Blend to 100 % and
Implode's curve is faded in over the Hull's own. The knobs do not move. Let go and it surfaces in 80 ms.

- **Dive Time**: Instant (80 ms), 1/2, 1 Bar, 2 Bars or 4 Bars at the song's tempo. The way up is always quick.
- **Level**: Dive makes it denser, not louder. Held, every program stays within about 2 dB of its normal level on
  drums and a mix. In the first second it can be up to 5 dB away (nearly 7 dB down on Deep Trench), while the
  loudness match learns the new sound.
- **Letting go** is made for a drop. The squeeze lets go quickly however slow the Hull or the Release is, down to
  where it was before the dive, so the next hit lands at close to full strength: at most 2.5 dB down over the first
  half second, and within about 0.5 dB a second later. Deep Trench is the exception: on bare drums it lands about
  8 dB loud. A held pure tone can jump up to about 5 dB for a few hundredths of a second.
- With **Implode already on**, Dive takes Depth to 100 % and Blend to fully crushed, so it does most on the parallel
  programs (Drum Smash, Exploding Room).
- It can be automated. It is never saved, so a song cannot open with it stuck down.

## Saturation: Colour and Growl

The saturator runs after the gain element and makeup, oversampled 2x (a 47-tap halfband, 23 samples of
latency, reported to the host; the dry path is delayed to match). The shaper is a rational tanh with
separate limits for the positive and negative swings, so quiet signals pass almost untouched and
asymmetry (even harmonics) appears as it is pushed.

- **Growl** sets how much it saturates, and how strongly the drive follows the gain reduction: about
  0.75 dB more drive per dB of gain reduction at 100 %. The harder it compresses, the more it growls. At
  Growl 60 on a Valve, a 110 Hz tone goes from 0.6 % distortion at Depth 10 to 4 % at Depth 90 (Tape).
  Growl 0 still leaves a little colour that builds with Depth.

| Colour | What it does |
|---|---|
| **Tape** | Symmetric. Pre-emphasis before the shaper and matching de-emphasis after, so the highs saturate first and the top softens as you push |
| **Tube** | Asymmetric: second harmonic, warmth |
| **Iron** | A transformer core: the band under ~150 Hz is driven harder than the rest, for weight and low-end grit |

Bite (and Implode) add asymmetry in proportion to the gain reduction: a dirty gain element.

## Timing: Attack, Tide and Bloom

- **Attack**: fully left is **Auto** (from the Hull and Depth); turn it up for 0.05–120 ms by hand.
- **Tide** picks where the release comes from: **Auto** (the Hull's own release, getting quicker with
  Depth), **Free** (the **Release** knob, 20 ms to 3 s) or **Sync** (the **Release** knob picks a note value,
  1/32 to 2 bars, locked to the song's tempo). Release times are recovery times: a synced 1/4 has let go
  (90 %) by about three quarters of a beat, ready for the next one. In Sync, the Hull's two-stage memory is
  bypassed so the pumping stays exactly in time. The tests check that the release scales exactly with tempo.
- **Bloom** lets the release overshoot: as the gain recovers it swells above unity (up to 6 dB) and then
  settles back, a breathing, blooming pump. At 100 % after a 10 dB squeeze, the overshoot is about 2 dB.

## Mix, sidechain and stereo

- **Blend**: 0 % is dry, 50 % is the full dry signal with the full compressed signal under it (New York
  style parallel smash), 100 % is compressed only. The loudness match covers the blend too.
- **SC HPF**: a 12 dB/octave high-pass on the detector only, Off or 60–250 Hz, so the kick does not yank
  the whole mix. On a kick-heavy mix at Depth 60 (Bus), 250 Hz cuts the mean gain reduction from 4.4 dB to
  0.7 dB.
- **Link**: 100 % gives both sides one gain (the louder side decides); 0 % lets each compress on its own.
- **Stereo**: **L/R** or **Mid/Side**. In Mid/Side the gain element works on mid and side (with Link
  between them), then converts back to left and right before the saturator. With Link down, a wide mix's
  sides can breathe separately from the centre.
- **Breath**: an old-gear noise floor, pink hiss through a 7 kHz low-pass, about 60 dB under the programme,
  rising 1 dB per dB of gain reduction, so the harder it works the more you hear the machine.

## Parameters

| # | Name | Range | What it does |
|---|---|---|---|
| 0 | Output | -18..+12 dB | Level after everything (the host nudges parameter 0 on load; it does nothing else) |
| 1 | Depth | 0..100 % | The macro: threshold, ratio, saturation, density and Auto timing |
| 2 | Hull | Glass / Bite / Valve / Bus | The compressor's personality |
| 3 | Implode | Off / On | The all-buttons-in drum crush |
| 4 | Colour | Tape / Tube / Iron | The saturator's flavour |
| 5 | Growl | 0..100 % | How much saturation, and how hard it follows the gain reduction |
| 6 | Attack | Auto, 0.05..120 ms | Auto follows Hull and Depth |
| 7 | Tide | Auto / Free / Sync | Where the release comes from |
| 8 | Release | 20 ms..3 s, or 1/32..2 bars | Used in Free and Sync; shows "Auto" in Auto |
| 9 | Bloom | 0..100 % | Release overshoot and swell |
| 10 | Blend | 0..100 % | Dry / parallel / compressed |
| 11 | SC HPF | Off, 60..250 Hz | Sidechain high-pass |
| 12 | Link | 0..100 % | Stereo link |
| 13 | Stereo | L/R / Mid/Side | Which pair is compressed |
| 14 | Breath | 0..100 % | Noise floor that rises as it compresses |
| 15 | GR | 0..20 dB | Meter: gain reduction (not saved, not automatable) |
| 16 | Dive | Off / On | Hold it to plunge (not saved) |
| 17 | Dive Time | Instant / 1/2 / 1 Bar / 2 Bars / 4 Bars | How long the way down takes |

The parameter IDs and order are permanent; new parameters will be appended.

### The GR meter

The plugin writes the gain reduction (the louder side, or mid/side) about 25 times a second, only when it
changes, with `setNormalised` and a host notification. It has VU-like ballistics (90 ms) and is quantised
to 1/128 of its 0–20 dB scale, so any film strip up to 129 frames can follow it (frame = normalised value ×
(frames − 1); 0 = no gain reduction). The panel's lamp and its dB readout use 21 frames.

## The panel

| Page | Row 1 | Row 2 | Row 3 |
|---|---|---|---|
| **PLAY** | Depth, Dive, Dive Time, Growl | Hull, Colour, Implode, Breath | Blend, Output |
| **TIDE** | Tide, Release, Attack, Bloom | SC HPF, Link, Stereo | |

**The caged lamp is the gain-reduction meter**, in the side panel of both pages: an ember at rest, burning brighter
the harder Pressure squeezes, with the value in dB under it (it tops out at 20 dB, which a Dive goes past).

`ui.json` describes the pages (the SDK's banks layout, `docs/ui-banks.md`). `art/make_art.py` cuts the pictures in
`assets/` from `art/plate-src.webp`; run it before `tools/build.py` if you change the art.

## Programs

43 programs, grouped by the word in front of the name: GLUE, DRUM, PUMP, VOICE, BASS, TONE and HAND (hold Dive). The first has no group: it is what a new Pressure starts with.
They are written in `bank.txt`.

All within about 1 dB of the dry sound on drums, plucks and pads.

<!-- bank -->
| Program | What it does |
|---|---|
| Gentle Glue | The master: Bus, Depth 38, Iron, SC HPF 90 Hz, about 1.5 dB of glue |
| GLUE Master Warmth | Valve, Depth 28, Tape: rounder and softer |
| GLUE Console Punch | Bus with a 25 ms attack, so hits jump out |
| GLUE Clear Water | As clean as it goes: just holds things together |
| GLUE Mid Side Master | Middle and sides held separately, so the width stays alive |
| GLUE Loud And Proud | Pushed hard for a finished, forward mix |
| GLUE Parallel Bus | Heavy compression under the untouched mix |
| DRUM Drum Smash | Bite + Implode, half in parallel |
| DRUM Loop Crush | Bite + Implode, Tape, 1/8 release |
| DRUM Snap Back | Bite with an 18 ms attack: hard snap, short body |
| DRUM Exploding Room | Depth 100 + Implode, lots of Bloom, 40 % in parallel |
| DRUM Dirt Underneath | Clean drums with a filthy Iron crush under them |
| DRUM Dusty Break | Valve, Tape, hiss: an old record |
| DRUM Slow Hands | A slow attack lets every hit through, then clamps |
| DRUM Flat Iron | Fast and hard: the hits are pressed flat |
| DRUM Room Mic | The crushed room mic behind the kit |
| DRUM Snare Spit | Crack and dirt, ignoring the kick |
| DRUM Cardboard Kit | Thick, soft and boxy |
| PUMP Pumping Bus | Bus, 1/4 release, sidechain open so the kick drives it |
| PUMP Eighth Breather | Bus, 1/8 release, deep Bloom |
| PUMP Nervous Sixteens | Bite, Tube, 1/16 release |
| PUMP Half Note Swell | Bus, 1/2 release, deep Bloom: slow swells |
| PUMP Four On The Floor | Ducks on the kick and is back by the next one |
| PUMP Dotted Breath | Comes back on the dotted eighth: a lilt |
| PUMP Bar Swell | One long swell a bar |
| VOICE Vocal Glass | Glass, Tube, SC HPF 120 Hz |
| VOICE Vocal Up Front | Bite in parallel: every word at the front |
| VOICE Soft Hand | Gentle levelling for a part that jumps about |
| VOICE Close Mic | Every small detail pulled forward |
| VOICE Pinned Keys | Dead level, for pads and stabs that must not move |
| BASS Bass Grip | Bite, 3 ms attack, Iron |
| BASS Rusty Bass | Valve, Iron, Growl 85 |
| BASS Steady Floor | Every note the same size, clean |
| BASS Tube Chest | Warm and thick, with harmonics small speakers can play |
| TONE Warm Valve Tape | Valve, Tape, a little hiss: pads, keys, a soft master |
| TONE Deep Trench | Glass at Depth 100, Growl 85, 1/2 release, Mid/Side |
| TONE Hot Tape | Tape pushed until it softens, with a light hold on the level |
| TONE Iron Edge | Transformer bite with little squeeze |
| TONE Blown Tube | As dirty as the tube goes |
| HAND Two Bar Plunge | Almost clean until you hold Dive, which sinks over 2 bars |
| HAND Crush Depth | Bite, Tube, 1/8 release; Dive drops at once |
| HAND Slow Dive | Hold Dive: four bars down to the sea bed |
| HAND Snap Crush | Hold Dive: crushed at once, back when you let go |
<!-- /bank -->

## On the MPC Sample (Knob FX)

From 1.1, Pressure runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Pressure** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Depth | Growl | Blend |
| **SHIFT held** | Hull | Colour | Implode |

The amounts are on the knobs you play; the character switches (Hull, Colour, Implode) are on
SHIFT. Everything else stays at Gentle Glue's settings: Output 0 dB, auto attack and release,
no Bloom, SC HPF 90 Hz, full Link, L/R, no Breath. Depth is loudness-matched, so Output is not
needed on a knob. This makes it a good effect to resample through: set the squeeze, bake it in
with the Resample Pad, then layer another effect on top.

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## CPU

About 0.22 % of one desktop core with the defaults and 0.26 % with everything on (a feedback Hull, Iron,
Mid/Side, the sidechain filter, Bloom, Breath and Blend); holding Dive adds nothing measurable. By the usual 15–30x
factor, that is roughly 3–8 % of one core on an older 32-bit MPC and less on newer units. Not yet measured on hardware. Most of
the cost is the 2x oversampled saturator. There are no per-sample transcendental functions: levels and
gains use fast log2/exp2 polynomials, and coefficients are computed once per block.

## Tests

`tests/listentest.cpp` renders synthetic drums, bass and a mix and checks 56 things, including:
- gain reduction grows with Depth on every Hull and source, from under 3 dB at Depth 0 to over 6 dB at
  Depth 100;
- the loudness match (worst 0.3 dB across all Hulls, Depths and sources);
- each Hull's attack and release, with every pair differing by 1.4x or more, and Glass's programme-dependent
  release;
- the synced release scaling exactly with tempo;
- Blend 0 nulling against the dry signal;
- the SC HPF, Link, Mid/Side, Implode, Growl, Bloom, Breath and the meter;
- no NaN or denormals for every program at 44.1, 48 and 96 kHz and under random settings;
- Dive: the squeeze, the level going down, held and after, every Dive Time, no clicks and no burst on letting go;
- the CPU.

```
mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework -o tests/build/listentest tests/listentest.cpp
tests/build/listentest build/pressure-demo.wav
```

The second line also renders `build/pressure-demo.wav` (2 min 35 s at 100 BPM). It plays drums, then bass,
then a mix, each dry and then through Glass, Bite, Valve and Bus at Depth 65 and Bite + Implode. Then a
Depth sweep from 0 to 100 % over 8 bars, and all the programs on the mix.

## Not implemented / honest notes

- No threshold, ratio or input knobs: Depth and the reference tracker decide them. If you want a fixed
  threshold that responds to how hot you drive it, this is not that compressor.
- The level tracker needs a moment: right after silence, the first second may compress a little
  differently while it finds the level.
- The loudness match is an automatic gain with a slow measurement. It is not an LUFS meter, and it will
  gently counter deliberate level changes inside the plugin (Blend, Bloom) over a second or two.
- No lookahead and no true-peak limiting: Pressure is not a brickwall limiter.
- The sidechain is internal only (MPC effects get no external sidechain input).
- The Hulls are generic personalities voiced by ear and by measurement, not models of particular units.

## Credits

Original design and code, MIT licence. The 2x halfband oversampler is the one from Groundswell's
Breakwater (Kaiser-windowed, written for these plugins). No third-party code.
