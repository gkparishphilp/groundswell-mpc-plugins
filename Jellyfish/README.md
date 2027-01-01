# Jellyfish

An all-in-one modulation box for the MPC. It has two slots, A and B. Each slot can run any of twelve engines:
chorus, the four-button dimension ensemble, the 70s string-machine ensemble, a jet flanger, a through-zero
flanger, a barber-pole flanger, a 4/6/8/12-stage phaser, a barber-pole phaser, vibrato, tremolo, auto-pan or a
frequency shifter. Every engine is built as its own circuit, not as a preset on one delay line. The two slots
run in series or in parallel, and **Morph** crossfades from A to B on a Q-Link without a click.

On top of the engines:

- **Tentacles** give every voice its own slow random wobble, so a chorus becomes a living swarm.
- **Pulse** swells the modulation in time with the song.
- **Follow** lets your playing push the speed or the depth.
- **Vintage** adds analogue-chip grit.
- **Duck** keeps drums punchy.
- **Stereo:** a Spread offset between left and right, a Sides mode that keeps the centre solid, Haas Width and
  cross-feedback between the channels.

An effect, by Groundswell. MIT licence. It is good on everything, but it was made with guitar-like plucks, pads,
keys, vocals and drum loops in mind. It also runs on the MPC Sample as a Knob FX.

The rotary speaker is not here: that is [Whirlpool](../Whirlpool/).

## New in 1.3

- **55 programs** (there were 33), in groups. The 33 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## New in 1.2

- **Low Keep**: everything below a chosen frequency (up to 600 Hz) stays dry, so bass lines, whole drum loops and mixes
  keep a solid low end while the rest swirls.
- **Flip Time**: Flip glides there, and back, in 1/8 note to 2 bars instead of at once.
- **Pulse Tgt**: Pulse can move Morph instead of the depth (or both), so slots A and B swap in time with the song.
- **Five more programs** (33). All of this is off by default: the other 28 sound exactly as they did.

## New in 1.1

- **Flip**: a button that swings Morph to the other slot while your finger is on it, and back when you lift. It goes to
  whichever slot Morph is further from (from the exact middle, to B).
- **The standard layout**: four pages, a row of four controls for each set of four Q-Links, and an A-B meter under the
  jellyfish that shows where Morph really is, Flip included.
- **Fourteen more programs** (28), grouped by kind. The first fourteen sound exactly as they did, and saved songs load
  unchanged.

## How it works

```
                 +--> Slot A (any engine) --+
  in L/R -------+                          +--> Morph --> Tilt --> Haas Width --> Stereo (L/R | Sides) --+
       |        +--> Slot B (any engine) --+   (parallel)                                                |
       |          (Series: in -> A -> B; Morph sets how much of each is in the chain)                    |
       +---------------------------------------- dry ----------------> Mix (x Duck) <------------------+
                                                                         |
                                                                       Output
```

A slot produces `effect = dryC x input + wet` for each channel. `dryC` is the engine's own dry blend: 0.6–0.8
for chorus, flanger and phaser engines, whose sound depends on a dry path, and 0 for vibrato, tremolo, auto-pan
and the shifter. Mix at 100 % therefore gives each engine's classic sound. Turn Mix down to blend the untouched
input back in.

- **Parallel:** both slots hear the input. Morph crossfades their wets equal-power (cos/sin) and their dry
  parts equal-gain, so the level stays put. Two wets that are alike would still add up louder in the middle,
  so Jellyfish measures how alike they are while they play and trims the crossfade to match. A Chorus-to-
  Ensemble sweep stays within 0.3 dB of a straight line between the two.
- **Series:** A feeds B. Morph fades A out and B in, with both fully in at the centre. At 0 % only A runs;
  at 100 % only B runs.
- A slot that Morph has faded out completely **sleeps** and costs nothing. When it wakes, it starts with empty
  delay lines, waits 18 ms for them to fill, then fades in, so it never starts with a step. Changing an engine
  or its Mode does the same: the old engine fades out over 12 ms, then the new one waits and fades in. Changing
  Routing dips to dry for 10 ms each way.

Every delay read is 4-point Hermite (cubic). LFOs read a 2048-point sine table. Delay times, allpass
coefficients, windows and gains are worked out once per control tick (at most 16 samples) at the tick's end and
ramped linearly, sample by sample. There is no sin, cos, exp or tan per sample.

## The engines

Every slot has **Rate** (0.02–20 Hz, or **Sync** to a note division), **Depth**, **Feedback** (bipolar, on the
engines that have a loop), **Tone** (negative = a low-pass that darkens from 18 kHz down to 700 Hz; positive =
a high-pass that thins from 20 Hz up to 1.5 kHz; inside the feedback loop where there is one) and **Mode**.
What Mode does depends on the engine. Its value text always says what it does.

| Engine | What it is | Mode 1 / 2 / 3 / 4 |
|---|---|---|
| **Chorus** | Warm analogue-chip style: 1–3 voices on one delay line per channel, rounded-triangle LFOs spaced evenly, 7 ms centre, up to ±4 ms sweep. | 1 Voice / 2 Voices / 3 Voices / 3 Deep (8 ms, ±6 ms) |
| **Dimension** | The classic four-button studio ensemble. One slow triangle LFO moves the left and right delays in opposite directions, and each wet is fed into the other side inverted. The result is width without obvious wobble, and it sums to mono cleanly. | Dim 1–4: fixed rate (0.25–0.55 Hz), sweep (0.45–1.55 ms) and width, from subtle to wide |
| **Ensemble** | The 70s string-machine shimmer: three voices 120° apart, each swept by a slow and a fast sine together (the fast one at about 10× Rate, up to 9 Hz). The three voices are mixed differently to left and right. | Classic / Slow (slow sweep only, deeper) / Shimmer (more of the fast one) / Wide (voices panned apart) |
| **Flanger** | One swept tap, with an exponential sweep from 0.1 to 10 ms (even in octaves), plus feedback. Positive feedback with Tone up is the jet. | + Sine / − Sine / + Tri / − Tri (polarity and LFO shape) |
| **Thru-Zero** | The dry path is delayed by a fixed D0 (0.4–5 ms, set by Depth) and the wet sweeps from 0 to 2×D0, so the wet passes through the dry. With negative polarity the two cancel completely at the crossing: the deep through-zero null. | − Sine / + Sine / − Tri / + Tri |
| **Barber Flg** | A barber-pole flanger: three taps sweep in one direction forever, 120° apart. A raised-cosine window fades each tap in and out, and the windows always add up to one, so the notches rise (or fall) without end or seam. Depth sets the sweep range (2–7 octaves). | Up / Down / Up − / Down − |
| **Phaser** | First-order allpass stages swept together around 700 Hz (±3.3 octaves at full Depth), with feedback. N stages give N/2 notches. | 4 / 6 / 8 / 12 stages |
| **Barber Phs** | A barber-pole phaser: three allpass chains sweep one way from 50 Hz over 3–8 octaves, overlapped with the same windows. | Up 6 / Down 6 / Up 10 / Down 10 (direction and stages) |
| **Vibrato** | A single swept tap with no dry: pure pitch wobble. | Sine / Triangle / Drift (smooth random, a new target every cycle) / Trill (a softened square) |
| **Tremolo** | Gain modulation. Spread 180° gives a ping-pong tremolo. | Sine / Triangle / Square (softened) / Ramp |
| **Auto-Pan** | Equal-power balance modulation (Spread is not used: the two sides already move in opposite directions). | Sine / Triangle / Square / Ramp |
| **Freq Shift** | A Hilbert allpass pair feeding a complex oscillator. **Shift = Rate × 100^Depth**: Depth 0 % shifts by exactly Rate (0.02–20 Hz, or one cycle per note division when synced), Depth 100 % by 100 × Rate (up to 2 kHz). The Depth value text shows the shift in Hz. With feedback, every pass shifts again: endless spirals. | Up / Down / Split (left up, right down) / Ring (both sidebands) |

Engines without a loop (Dimension, Vibrato, Tremolo, Auto-Pan) show Feedback as `n/a`. Dimension ignores Rate,
Feedback and Spread; its Depth trims the mode (50 % = as designed).

## Global controls

- **Speed** (×0.25 to ×4) multiplies both slots' rates. When a slot is synced, Speed rounds to whole octaves
  (×0.5, ×1, ×2) so the slot stays locked to the song.
- **Intensity** (0–200 %) scales both slots' depths.
- **Tilt** is a wet-only tone tilt: ±6 dB shelves either side of 700 Hz.
- **Mix** and **Output** (parameter 0, a plain level, so the host's nudge on load does nothing audible).

## Stereo

- **Spread** (0–180°) offsets the right channel's LFOs. Where an engine has several voices or taps spaced
  evenly (Chorus, Barber Flg and Barber Phs), Spread is a fraction of that spacing, so 180° always gives the
  most different left and right. Spread 0 turns a mono input into a mono output.
- **Stereo: Sides** keeps the dry centre and adds only the wet's side signal. The centre stays solid, and the
  mono sum is exactly the dry input (tested to within 1e-7) whatever the engines, Spread or Width are doing.
- **Width** is a Haas delay (0–20 ms) on the wet right channel. In L/R mode it combs when folded to mono. In
  Sides mode it is mono-safe, because the mid is replaced by the dry signal.
- **Cross FB** feeds each channel's feedback into the other, so a left-only sound spreads and swirls across
  both sides. It applies to the engines with feedback.
- **Defaults are mono-compatible:** L/R mode, Spread 90°, Width 0. The default chorus folds to mono within
  1 dB of the stereo channels.

## The Jellyfish twists

- **Two slots, Morph and Routing:** see How it works. **Flip** is Morph under a finger.
- **Flip Time** (Instant, 1/8, 1/4, 1/2, 1 Bar, 2 Bars): how long Flip takes at the song tempo. Letting go takes as long;
  letting go halfway turns back from there.
- **Low Keep** (Off, 20–600 Hz): a 24 dB/oct crossover on the output. Below it you hear only the input, in its own stereo;
  above it, the whole effect as Mix sets it. The two halves add up flat.
- **Tentacles** (0–100 %): every voice of every engine, in each slot and channel, gets three smooth random
  wanderers. Each glides to a new random target over 1.2–5 s with a raised-cosine curve. They move the voice's
  LFO phase (up to ±0.12 cycles, which is felt as a wobble of rate), its depth (±50 %) and its delay centre
  (±1 ms). At 100 % a three-voice chorus becomes a swarm. When a slot is synced the wobble is bounded, so the
  slot stays locked to the song on average.
- **Pulse** (depth 0–100 %, **Pulse Shape**, **Pulse Div**): a tempo-locked depth pattern. There are six shapes
  over one division: Swell, Rise, Fall, Pump, Square and Breath. There are also five step patterns, one step per
  division, each step slightly accented: Tresillo `x..x..x.`, Gallop `x.xxx.xx`, Offbeat `..x.`, Clave
  `x..x..x...x.x...` and Stutter `xxx.xx.xx.x.x...`. While the song plays, Pulse follows the song position.
  When it is stopped, Pulse runs free at the song tempo. On the Freq Shift engine, Pulse moves the wet level
  rather than the shift.
  **Pulse Tgt** picks what moves: Depth, Morph or Both. On Morph, Pulse is how far each hit swings from the Morph knob to
  the slot it is further from. Holding Flip turns the pattern inside out. Both slots stay awake, so hits are on time.
- **Follow** (−100 to +100 %, **Follow Tgt**: Speed, Depth or Both): an envelope follower (8 ms attack, 250 ms
  release, over −48..0 dBFS). Positive means louder is faster or deeper (Speed up to ×5.7, Depth up to ×2.5);
  negative means louder is slower or shallower. Follow → Speed only moves free rates: synced slots stay locked.
- **Vintage** (0–100 %), on the wet, kept subtle:
  - compander-style saturation;
  - sample-and-hold "clock" grit, down to about fs/2.6 at 100 %;
  - darkening from 16 kHz to 4.5 kHz;
  - a little hiss that breathes with the signal and disappears in silence, like a compander chip's.
- **Duck** (0–100 %): a transient detector (a fast envelope rising well above a slow one) dips the effect in
  1.5 ms and lets it back in over 120 ms, so kicks and snares come through dry and punchy. At 100 % the effect
  is about 9 dB lower in the first 20 ms of each hit.

## MPC Sample (Knob FX)

Jellyfish also runs on the MPC Sample as a Knob FX (firmware 1.4.0 or later). There, six parameters are the
whole interface:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| Normal | Morph | Speed | Mix |
| SHIFT | Engine A | Depth (Intensity) | Spread |

Everything else stays at the first program's settings (**Warm Chorus**: a two-voice chorus in A, a slow
six-stage phaser in B). On the MPC Sample:

- Morph turns the chorus into the phaser.
- SHIFT + knob 1 picks any engine for slot A, so you can morph from that engine to the phaser.
- Speed and Depth are the global multipliers, so they work on both slots whatever the engines are.

Turn on **MIDI Config → Dev Enhancements (Beta) → Dev Enhancements**, then **Custom Plug-In Support**. Copy the
plugin folder to `VST2 Plugins` on the microSD card in **SD Card Access** mode, eject the card on the computer,
then leave SD Card Access. Jellyfish appears at the bottom of the FX Select list. This has **not been tried on
an MPC Sample yet**.

The mapping refers to parameters by index, so it is as permanent as the parameter order.

## Parameters

40 parameters. Their IDs and order are permanent; new ones will be appended.

| # | ID | Name | Range | Default |
|---|---|---|---|---|
| 0 | output | Output | −24..+12 dB | 0 dB |
| 1 | mix | Mix | 0–100 % | 100 % |
| 2 | morph | Morph | 0–100 % (A → B) | 0 % |
| 3 | routing | Routing | Series, Parallel | Parallel |
| 4 | speed | Speed | ×0.25..×4 | ×1 |
| 5 | intensity | Intensity | 0–200 % | 100 % |
| 6 | a_engine | Engine A | Off + 12 engines | Chorus |
| 7 | a_rate | Rate A | 0.02–20 Hz (log) | 0.8 Hz |
| 8 | a_sync | Sync A | Off/On | Off |
| 9 | a_div | Div A | 1/64 .. 2/1 (with triplets, dotted) | 1/1 |
| 10 | a_depth | Depth A | 0–100 % (Freq Shift: shown as the shift in Hz) | 50 % |
| 11 | a_feedback | Feedback A | −100..+100 % | 0 % |
| 12 | a_tone | Tone A | Dark 100 .. Flat .. Bright 100 | Flat |
| 13 | a_mode | Mode A | 1–4 (meaning per engine) | 2 |
| 14–21 | b_… | the same for slot B | | Phaser, 0.3 Hz, 60 %, 6 Stage |
| 22 | spread | Spread | 0–180° | 90° |
| 23 | stereo | Stereo | L/R, Sides | L/R |
| 24 | width | Width | 0–20 ms | 0 ms |
| 25 | crossfb | Cross FB | 0–100 % | 0 % |
| 26 | tentacles | Tentacles | 0–100 % | 0 % |
| 27 | pulse | Pulse | 0–100 % | 0 % |
| 28 | pulseshape | Pulse Shape | 6 shapes, 5 patterns | Swell |
| 29 | pulsediv | Pulse Div | 1/64 .. 2/1 | 1/4 |
| 30 | follow | Follow | −100..+100 % | 0 % |
| 31 | followtgt | Follow Tgt | Speed, Depth, Both | Depth |
| 32 | vintage | Vintage | 0–100 % | 0 % |
| 33 | duck | Duck | 0–100 % | 0 % |
| 34 | tilt | Tilt | Dark 100 .. Flat .. Bright 100 | Flat |
| 35 | flip | Flip | Off/On, momentary: automatable, never saved | Off |
| 36 | morph_now | Morph Now | display only: where Morph is, for the A-B meter | |
| 37 | lowkeep | Low Keep | Off, 20–600 Hz | Off |
| 38 | fliptime | Flip Time | Instant, 1/8, 1/4, 1/2, 1 Bar, 2 Bars | Instant |
| 39 | pulsetgt | Pulse Tgt | Depth, Morph, Both | Depth |

## The screen

| Page | Row | Controls |
|---|---|---|
| PLAY | Morph | Morph, Flip, Flip Time, Routing |
| | Amount | Speed, Intensity, Mix, Output |
| | Character | Tentacles, Vintage, Low Keep, Tilt |
| SLOT A, SLOT B | Slot | Engine, Mode, Feedback, Tone |
| | Motion | Sync, Rate (with Sync off) or Div (with Sync on), Depth |
| MOVE | Pulse | Pulse, Pulse Shape, Pulse Div, Pulse Tgt |
| | Follow | Follow, Follow Tgt, Duck |
| | Stereo | Spread, Stereo, Width, Cross FB |

`ui.json` describes the pages (the SDK's banks layout, `docs/ui-banks.md`). `art/make_art.py` cuts the pictures in
`assets/` from `art/panel-src.webp`; run it with `/usr/bin/python3` after changing the art, then build. Mode is a knob
rather than a menu, because what its four positions are called depends on the engine.

## Programs

55 programs, grouped by the word in front of the name: CHOR, TREM, VIBE, WARP, FLNG, PHAS, BEAT and BASS. The first has no group: it is what a new Jellyfish starts with.
They are written in `bank.txt`.

<!-- bank -->
| Program | What it does |
|---|---|
| Warm Chorus | 2-voice chorus, a little Vintage and Tentacles; Morph → slow 6-stage phaser |
| CHOR Clean Sparkle | 3-voice chorus blended with the widest Dimension button; Duck keeps the picking clear. For clean guitar and keys |
| CHOR Dimension Wide | Dimension button 3; B: wide Ensemble |
| CHOR String Ensemble | Classic ensemble; B: 3-voice chorus |
| CHOR Tentacle Swarm | 3-voice chorus with Tentacles 85 % blended with a wide Ensemble |
| CHOR Pulse Chorus | Deep chorus gated by the Gallop pattern on 1/16, in series into a 1/2-note auto-pan |
| CHOR Eighties Clean | Four voices, bright and very wide: clean guitars, electric pianos |
| CHOR Barely There | The gentlest width you can hear |
| CHOR Twelve String | Bright and doubled, like paired strings |
| CHOR Warped Keys | Fast, deep and out of sorts |
| TREM Surf Tremolo | 6.2 Hz sine tremolo; B: slower and deeper |
| TREM Ping-Pong Trem | Left and right take turns in 1/8 notes; B: 1/16 |
| TREM Chop Gate | A softened square gate in 1/8 notes; Flip doubles it to 1/16 |
| TREM Slow Pan | Once round the stereo field per bar; B: 1/8 notes |
| TREM Slow Harmonic | Lows and highs take turns, slowly |
| TREM Triplet Chop | A hard gate in triplets |
| TREM Circling Pan | Left and right over half a bar, dipping as it goes |
| VIBE Dusty Warble | Random slow vibrato, dark, with Vintage and Tentacles: worn tape and old records; B: a dark 1-voice chorus |
| VIBE Vintage Wobble | Fast 1-voice chorus warble, heavy Vintage, darkened; B: vibrato |
| VIBE Seasick Vibrato | Drift vibrato with Tentacles and Vintage; B: 1/8 tremolo |
| VIBE Underwater | Dark vibrato into a dark 8-stage phaser, in series |
| VIBE Pitchy Lead | Vibrato that grows as you dig in |
| VIBE Old Projector | Warble and flicker, all worn |
| WARP Shifter Spiral | Split frequency shifter with feedback (left spirals up, right down), darkened |
| WARP Drift Apart | Left shifted up and right shifted down by 0.25 Hz, half and half with the dry: a phase that never repeats; B: 2 Hz |
| WARP Ring Bell | Ring modulation at 220 Hz under the dry sound; B: 600 Hz |
| WARP Slow Sirens | Echoes of the note slide apart without end |
| WARP Broken Bell Tower | Ring modulation into a resonant flanger |
| FLNG Jet Flange | Slow flanger, strong positive feedback, Follow → Speed; B: through-zero |
| FLNG Tape Flange | Through-zero that adds as it crosses, slow, with Vintage; B: the same sweep cancelling. Morph between the two |
| FLNG Through-Zero | Negative-polarity through-zero sweep with Duck; B: feedback flanger |
| FLNG Metal Flange | Negative feedback flanger: hollow and metallic; B: a fast, shallow one |
| FLNG Barber Pole Up | Endless rising flanger; B: endless falling phaser |
| FLNG Flange-to-Phase | 2/1 flanger and 1/1 8-stage phaser in parallel, Morph at 50 % |
| FLNG Slow Metal Sea | Two very slow flangers pulling against each other |
| FLNG Hollow Pipe | Nearly still and very resonant: everything sounds through a tube |
| FLNG Falling Barber | An endless sweep that never arrives |
| PHAS Six-Stage Phase | Classic 6-stage phaser with feedback, Follow → Depth; B: 12-stage |
| PHAS Slow Four | 4-stage phaser, very slow, no feedback, a little Vintage; B: the same pedal turned up fast |
| PHAS Two-Bar Phase | 8-stage phaser locked to 2 bars, with Duck: for drum loops; B: barber-pole phaser |
| PHAS Swirl Phaser | Barber-pole phaser with Spread 180° (left and right rising out of step) |
| PHAS Soft Electric | Four soft stages for electric piano |
| PHAS Deep Eight | A strong, resonant sweep every bar |
| PHAS Played Phase | Playing harder turns it faster and deeper |
| BEAT Whole Mix Sweep | 6-stage phaser over 2 bars, dry below 180 Hz; Flip glides to a through-zero sweep over a 1/2 note |
| BEAT Flip Side | A gentle chorus; hold Flip for a jet flanger |
| BEAT Slow Build | Hold Flip: a mild chorus turns into a jet flanger over 2 bars. Dry below 150 Hz |
| BEAT Offbeat Jets | A slow phaser with a jet flanger on the offbeats. Dry below 150 Hz |
| BEAT Tresillo Swap | Dimension, with ring modulation coming in on a tresillo. Dry below 150 Hz |
| BEAT Clave Flange | A flange that opens on the clave |
| BEAT Pumping Width | Width that breathes with the kick |
| BEAT Stutter Phase | Jumps between a phaser and a chopper |
| BASS Bass Chorus | 2-voice chorus with everything below 220 Hz dry; B: a slow 4-stage phaser |
| BASS Wide Top | Lows stay in the middle, the top spreads |
| BASS Phase Walk | A resonant phaser once a bar, above 160 Hz |
<!-- /bank -->

## Demo

`build/jellyfish-demo.wav` (147 s, 100 bpm). Each source is normalised to −6 dBFS peak; the transport is
playing, so synced rates and Pulse lock to the song.

| Time | Program | Source |
|---|---|---|
| 0:00 | Warm Chorus | plucked guitar-like line |
| 0:10 | Dimension Wide | synth pad |
| 0:21 | String Ensemble | synth pad |
| 0:31 | Jet Flange | drum loop |
| 0:42 | Through-Zero | pad + drums |
| 0:52 | Barber Pole Up | synth pad |
| 1:03 | Six-Stage Phase | plucked line |
| 1:13 | Swirl Phaser | synth pad |
| 1:24 | Shifter Spiral | vocal-ish (formant synth) |
| 1:34 | Tentacle Swarm | synth pad |
| 1:45 | Pulse Chorus | plucked line |
| 1:55 | Seasick Vibrato | vocal-ish |
| 2:06 | Flange-to-Phase | drum loop, Morph swept 0 → 100 → 0 % |
| 2:16 | Vintage Wobble | plucked line |

## Testing

`tests/jellyfishtest.cpp` includes the plugin source and checks it. It makes 133 checks, and the log is
`build/jellyfishtest.log`:

```
cd plugins/Jellyfish
mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework -Isrc tests/jellyfishtest.cpp -o tests/build/jellyfishtest
tests/build/jellyfishtest
```

- **Every engine and Mode** stays within −4..+0.5 dB of the input on noise (mid sum) and gives finite output.
- **Flanger:** the first notch lands where the delay says (129 Hz expected 127 at one end of the sweep, 1970 Hz
  expected 1972 at the other), with spacing 1/d, and the comb moves.
- **Phaser:** 4/6/8/12 stages give 2/3/4/6 notches, and they sweep.
- **Freq Shift:** offsets are exact (1 kHz → 1010, 990, 1100, 1025/975, 3000 Hz). The image sideband is 55 dB
  down at 1 kHz and at least 44 dB down from 60 Hz to 12 kHz.
- **Through-zero:** −47 dB at the crossing with negative polarity, +2.6 dB (doubling) with positive.
- **Barber poles:** the notch pattern moves the chosen way at 6 of 6 points in the cycle. The level ripples
  less than 0.5 dB over three sweeps, and there are no clicks at the wraps.
- **Click-free changes:** Morph jumps 0 → 100 → 0 % (parallel and series) on a sine show no click, and nor do
  engine, Mode and Routing changes. A Morph sweep stays within 0.3 dB of a straight line.
- **Flip** is the same as turning Morph to the far end and back, bit for bit, from five Morph positions; tapped in eighths
  it leaves no hole; pressing and letting go do not click; the meter follows.
- **Low Keep:** the halves add up within 0.05 dB from 30 Hz to 15 kHz. At 200 Hz, a 50 Hz tone moves by 0.05 dB at most under
  a deep tremolo, flanger, chorus or through-zero, at Mix 100 and 50 %, while 3 kHz moves as before. Switching does not click.
- **Flip Time** arrives within 2 ms of the note length, there and back; tapping mid-glide never jumps.
- **Pulse to Morph** has the right slot on 71 of 71 steps, and the opposite one with Flip held; no clicks.
- **Tempo lock:** synced tremolo minima land on the beat grid within 0.3 ms (120 bpm 1/4, 97 bpm 1/8T from
  ppq 3.3, 140 bpm 1/2). Pulse Square gates the modulation on the beat while playing and runs free at the song
  tempo when stopped.
- **Stereo:**
  - Spread 0 gives mono out;
  - Spread 180° gives a correlation of 0.6 and still folds to mono well;
  - Sides keeps the centre equal to the dry input (error 6e-8) with Chorus, Flanger and Freq Shift;
  - Width delays the right channel by exactly 10 ms;
  - Cross FB carries a left-only input into the right.
- **Feedback:** ±100 % with cross-feed on a full-scale square stays bounded (peak below 3.8) and decays to
  silence.
- **Finite and denormal-free:** every program with the twists pushed, fed denormal bait, gives finite output,
  as does a random parameter storm.
- **Twists:** Tentacles, Follow (Depth and Speed), Duck, and Vintage (gated hiss, darkening) each do what they
  say.
- **Programs:** all 55 are between 2 dB under and 3 dB over the input (stereo power), with peak ≤ 1.19 on a pad and drums mix.

`host_sim test` passes 21 with no failures at 44.1, 48 and 96 kHz, and with blocks of 32 and 512 while playing.

## CPU

Measured on a desktop (Apple silicon), 44.1 kHz, blocks of 128:

| Setting | Desktop |
|---|---|
| Defaults (Chorus 2 voices, B asleep) | 0.10 % of a core |
| Chorus 3 + Phaser 12, parallel, Morph 50 % | 0.20 % |
| Ensemble + Barber Phs 10, series, Morph 50 % | 0.27 % |
| Barber Flg + Barber Phs 10, every twist on | 0.29 % |
| Freq Shift + Chorus 3 Deep, every twist on | 0.24 % |

The siblings put the MPC's cores at roughly 10–20× slower than this desktop. Expect about 1–2 % of one MPC core
for a single engine, and 2–6 % with both slots running heavy engines. This has **not been measured on
hardware**. The heaviest engine is the 10-stage barber-pole phaser (60 allpass stages per sample in stereo).
A slot that Morph has faded out costs nothing.

## What is not implemented, and caveats

- **Thru-Zero delays the signal** by D0 (0.4–5 ms, set by Depth), because that is how through-zero works: the
  dry must be delayed so the wet can pass it. The latency is not reported to the host. At Mix below 100 %, the
  undelayed input combs with the delayed one.
- **Follow → Speed only affects free rates.** Synced slots stay locked, and so does Speed (whole octaves only
  when synced).
- **A synced frequency shifter is synced in frequency only** (one cycle per division × 100^Depth). Its
  oscillator phase is not locked to the song.
- **Dimension** ignores Rate, Feedback and Spread by design (fixed buttons).
- **Auto-Pan on a stereo source** works as a balance control: it does not fold the input to mono first.
- **Width in L/R mode** is a Haas delay and combs when folded to mono. Use Sides if mono matters.
- **Vintage is a sketch of analogue-chip character**, not a model of any particular chip. Its clock grit is a
  fixed-ratio sample-and-hold; it does not track the delay time as a real bucket-brigade clock would.
- **Mode** is a 1–4 number whose meaning depends on the engine, so changing Engine changes what the current
  Mode value means. Its value text always names it.
- **Nothing here has been tried on an MPC or an MPC Sample yet.**

## Credits

- The Hilbert-pair allpass coefficients are Olli Niemitalo's published design (public domain).
- Everything else is original.

## Installing

Copy `build/Groundswell - VST - Jellyfish/` into a `VST2 Plugins` folder on an MPC drive. The MPC needs **MPC
OS 3.10.1 or later**, with **Preferences → Enhancements (Beta) → Enable Enhancements and External Plugin
Support** switched on. Jellyfish then appears among the External Plugins in an insert slot. For the MPC Sample,
see above.

## Build

```
/usr/bin/python3 plugins/Jellyfish/art/make_art.py      # only after changing the art
python3 tools/build.py plugins/Jellyfish
python3 tools/package.py plugins/Jellyfish
```

## Project layout

- `plugin.json`: the manifest (name, manufacturer, uid `GwHB`, which matches the C++ `MPC_FOURCC`), with the
  MPC Sample Knob FX mapping.
- `src/Jellyfish.cpp`: parameters, routing, Morph, the twists, the stereo stage and programs. The signal flow is
  described at the top.
- `src/jf_slot.h`: one slot and all twelve engines.
- `src/jf_dsp.h`: building blocks (sine table, Hermite delay line, one-poles, allpass, Hilbert pair,
  Tentacles).
- `ui.json`: the panel's pages.
- `art/`: `panel-src.webp` (the panel artwork), `knob_small.webp` (the shared knob) and `make_art.py`.
- `assets/`: the pictures `make_art.py` cuts from them.
- `tests/jellyfishtest.cpp`: the render test and demo.
- `build/`: build output, the test log and the demo.

## Licence

MIT. See the repository's LICENSE.
