# Manta

A two-oscillator subtractive synth for the Akai MPC — the instrument grovr's
native synth voice becomes once it lives on the hardware.

`DESIGN-mpc-synth.md` in the grovr repo is the design record: what Manta is, why
the sound is allowed to drift from grovr's own synth, and what each phase builds.
This file says what the code in front of you actually does today.

* **uid `GV3d`** — pinned in `plugin.json` and in `src/Manta.cpp`'s `makeInfo()`.
  The host identifies a plugin by it; it must not change for Manta's life.
* **54 parameters, and the INDEX IS THE IDENTITY.** A saved MPC project stores
  parameter *numbers*, so the order in `ParamIndex` is permanent — append only,
  never reorder. `plugins/Manta/tests/manta.test.mjs` asserts every name against
  its index so a reorder is a test failure rather than a silent rewrite of
  everybody's patches.
* **Parameter 0 is Level**, because the MPC nudges parameter 0 from 0 to 1 and
  back on every load. Anything with a side effect there fires on load.

## What is built, and what is declared but inert

N1 is "it makes a sound". Every parameter is **declared** — so the panel, the
skin and a saved patch are complete from the first release and nothing has to be
appended later — but only some are **wired**.

| | parameters | state |
|---|---|---|
| Level, Pan | 0, 1 | wired |
| Two oscillators, continuous SHAPE, PW, tuning | 2–10 | wired |
| Filter: four characters, cutoff, reso, drive, bipolar env, key track | 17–22 | wired |
| Amp and filter envelopes | 23–30 | wired |
| Voices, Glide | 39, 40 | wired |
| Sub, noise, FM, ring | 11–16 | **declared, silent at its defaults** (N2) |
| Chorus | 41 | **declared, silent** (N2) |
| Two LFOs | 31–38 | **declared, inert** (N3) |
| Four-slot mod matrix | 42–53 | **declared, every slot Off** (N3) |

Every inert parameter's default is the value that makes it do nothing, so a
patch saved today sounds the same once they are wired.

## The parts worth knowing about

**The SHAPE knob is a position, not a wave name.** 0 is a sine, 100 a pulse, and
everything between blends the two it sits between. The framework's oscillator
takes a discrete wave, so each oscillator is two phase-locked `PolyBlepOsc`
instances crossfaded — which works only because `mpc::dsp::Wave`'s enum order
(Sine, Triangle, Saw, Square) is already grovr's own `SHAPE_PATH` order.

**The cutoff law carries over from grovr unchanged**, even though the timbre is
allowed to drift. `12 dB` keeps `120 + c² · 7000` exactly, because every synth
ever saved in grovr was made through it. The three four-pole characters use a law
reaching 18 Hz, which is what "closed" ought to mean. Note the consequence: the
filter tops out near 7.1 kHz, so it never opens fully on a bright patch. That is
grovr's number, not a slip — but it is the first thing to listen for.

**The four filter characters are four topologies, not one filter with a label.**
`12 dB` is one SVF stage; `Ladder` spreads the resonance across two so neither
peaks alone; `Acid` piles nearly all the Q on one stage and drives the squelch
after it; `Growl` drives *into* the resonance with a gain that rises with RESO.
`runFilter()` quotes grovr's `FILTER_DESC` so the code and the sentence a user
reads cannot drift apart.

**Glide is log-linear in pitch and arrives on time.** A one-pole on the frequency
was the first version and it swoops — over two octaves the first half of the time
covers five sixths of the distance in pitch. An analog synth glided a control
voltage, and CV is volts per octave. One multiply per sample, the exp paid once
per note, and `Glide` means the time to arrive rather than a time constant that
never does.

**Gain staging suits ONE note, and the master is soft-clipped.** Scaling so that
eight voices with both oscillators at full cannot clip puts a single note 26 dB
down — measured — and nobody reaches for the quiet synth twice.

**A DC blocker, because of the pulse width.** A 5 % pulse carries an offset of
-0.9; measured at the output it was -0.28 before the blocker existed, eating
headroom and clipping one side only.

## Building and testing

```
python3 tools/build.py plugins/Manta
.sdk-tools/host_sim "plugins/Manta/build/native/manta.dylib" test --wav plugins/Manta/build/test.wav
node --test plugins/Manta/tests/manta.test.mjs
```

The third is Manta's own suite — tests 1–5 and 7 of the design doc's acceptance
list. **Every test measures**: it renders audio and looks at it, because an
assertion about the parameter list passes with the whole engine disconnected.
`tests/render.cpp` only renders; every threshold and every judgement is in the
`.mjs`, and each bound was read off a measurement that is quoted beside it.

The suite is mutation-checked: 17 of 18 deliberate defects are caught. The one
survivor is noted in the source as unobservable rather than left looking covered.

## Licence

MIT, as the rest of the SDK.
