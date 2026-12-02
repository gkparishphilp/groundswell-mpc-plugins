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

- **Two slots, Morph and Routing:** see How it works.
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

35 parameters. Their IDs and order are permanent; new ones will be appended.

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

## The screen

The panel is a custom skin built from the user's artwork (`art/panel-src.webp`): a glowing jellyfish at the
right, with its tentacles trailing left, under the "Jellyfish" logo and its "Modulation Suite" tagline. The
controls sit over the darker water on the left, below the logo. Each column of four has its own dark scrim, so
names and values read over the tentacles, and the jellyfish stays in view. Q-Link groups are columns of four,
and each column is one set:

- **MAIN**:
  - MORPH: Morph, Routing, Speed, Intensity;
  - STEREO: Spread, Stereo, Width, Cross FB;
  - CHARACTER: Tentacles, Vintage, Duck, Tilt;
  - LEVEL: Mix and Output.
- **SLOTS**: two columns for A, then two for B:
  - SLOT: Engine, Mode, Tone, Feedback;
  - MOTION: Sync, Rate, Div, Depth.
- **PULSE**:
  - PULSE: Pulse, Shape, Div;
  - FOLLOW: Follow, Target.

How the controls look:

- **Pills:** Routing, Stereo and the two Syncs are single pills, lit at Parallel, Sides and On; a tap flips them.
- **Selectors:** choice parameters are rotary selectors with a detent dot per choice. Mode is a 4-position
  selector, and its value text names what it does for the current engine.
- **Signed arcs:** signed parameters (Speed, Tone, Feedback, Follow, Tilt) draw a magenta arc from 12 o'clock.
- **Rate and Div:** both are always shown, unlike in the plain `ui.json` screen, where only the one in use
  appears. Rate is used when Sync is off, Div when it is on.

When Program mode is on, the 16 Q-Links are:

- Morph, Speed, Intensity, Mix;
- Engine, Rate, Depth and Feedback for slot A;
- the same four for slot B;
- Spread, Tentacles, Pulse, Output.

**Regenerating the skin:** `art/make_skin.py` renders the skin into `skins/`, along with previews in
`build/skin-preview-1..3.png`. Run it before `tools/build.py`, because the build copies `skins/` as it is. The
script checks its parameter table against `build/params.json`, so re-run it if the parameters ever change. To
fall back to the plain UI-kit screen from `ui.json`, delete `skins/` and rebuild.

## Programs

| # | Program | What it does |
|---|---|---|
| 0 | Warm Chorus | 2-voice chorus, a little Vintage and Tentacles; Morph → slow 6-stage phaser |
| 1 | Dimension Wide | Dimension button 3; B: wide Ensemble |
| 2 | String Ensemble | Classic ensemble; B: 3-voice chorus |
| 3 | Jet Flange | Slow flanger, strong positive feedback, Follow → Speed; B: through-zero |
| 4 | Through-Zero | Negative-polarity through-zero sweep with Duck; B: feedback flanger |
| 5 | Barber Pole Up | Endless rising flanger; B: endless falling phaser |
| 6 | Six-Stage Phase | Classic 6-stage phaser with feedback, Follow → Depth; B: 12-stage |
| 7 | Swirl Phaser | Barber-pole phaser with Spread 180° (left and right rising out of step) |
| 8 | Shifter Spiral | Split frequency shifter with feedback (left spirals up, right down), darkened |
| 9 | Tentacle Swarm | 3-voice chorus with Tentacles 85 % blended with a wide Ensemble |
| 10 | Pulse Chorus | Deep chorus gated by the Gallop pattern on 1/16, in series into a 1/2-note auto-pan |
| 11 | Seasick Vibrato | Drift vibrato with Tentacles and Vintage; B: 1/8 tremolo |
| 12 | Morph Flange-to-Phase | 2/1 flanger and 1/1 8-stage phaser in parallel, Morph at 50 % |
| 13 | Vintage Wobble | Fast 1-voice chorus warble, heavy Vintage, darkened; B: vibrato |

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
| 2:06 | Morph Flange-to-Phase | drum loop, Morph swept 0 → 100 → 0 % |
| 2:16 | Vintage Wobble | plucked line |

## Testing

`tests/jellyfishtest.cpp` includes the plugin source and checks it. It makes 87 checks, and the log is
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
- **Programs:** all 14 are within ±1 dB of the input (stereo power), with peak ≤ 1.19 on a pad and drums mix.

`host_sim test` passes 20/0/0 at 44.1, 48 and 96 kHz, and with blocks of 32 and 512 while playing.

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
- **The skin's previews are approximate**: they use Avenir Next where the MPC draws value text in its own font.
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
python3 plugins/Jellyfish/art/make_skin.py      # only after changing the art or the parameters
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
- `ui.json`: the UI-kit layout (used only if `skins/` is removed).
- `art/`:
  - `panel-src.webp` is the panel artwork;
  - `knob_small.webp` and `pill_on/off.webp` are the shared knob and pill;
  - `make_skin.py` is the skin generator.
- `skins/`: the rendered custom skin (TUI.json, Q-Links.json, backgrounds, knob strips and pills), which the
  build copies to `Plugin Skins/`.
- `tests/jellyfishtest.cpp`: the render test and demo.
- `build/`: build output, the test log and the demo.

## Licence

MIT. See the repository's LICENSE.
