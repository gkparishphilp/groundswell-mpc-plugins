# Analog Synth

A two-oscillator subtractive synth for the Akai MPC — the instrument grovr's
native synth voice becomes once it lives on the hardware.

`DESIGN-mpc-synth.md` in the grovr repo is the design record (under the old name, Manta): what Analog Synth is, why
the sound is allowed to drift from grovr's own synth, and what each phase builds.
This file says what the code in front of you actually does today.

* **uid `GV3d`** — pinned in `plugin.json` and in `src/AnalogSynth.cpp`'s `makeInfo()`.
  The host identifies a plugin by it; it must not change for Analog Synth's life.
* **81 parameters, and the INDEX IS THE IDENTITY.** A saved MPC project stores
  parameter *numbers*, so the order in `ParamIndex` is permanent — append only,
  never reorder. `plugins/Analog Synth/tests/analog-synth.test.mjs` asserts every name against
  its index so a reorder is a test failure rather than a silent rewrite of
  everybody's patches.
* **Parameter 0 is Level**, because the MPC nudges parameter 0 from 0 to 1 and
  back on every load. Anything with a side effect there fires on load.

## New in 1.5.1

- **No more clicks when a new note takes over an old one's voice**, which with Voices at 1 was every new note. The old note
  now fades out over 5 ms.

## New in 1.5

**105 programs instead of 48**, grouped by kind and all set to about the same loudness. The 48 old ones are all still here, with a category in front of the name. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

## New in 1.4.1

MODS, MATRIX and FX, the tabs every Groundswell synth shares, are now a group of their own on the MPC's second function
key, so this synth's own tabs fit without scrolling. The sound and saved songs are unchanged.

## New in 1.4

**Twelve new controls and twelve programs.** They fill empty places on the MIX, FILTER and AMP tabs, come after the older
parameters, and do nothing at their defaults: the 36 older programs are the same to the last sample
(`tests/oldbank.sh` checks that against 1.3).

| Control | What it does |
|---|---|
| Unison, Detune, Width | One to four copies of both oscillators, up to 50 cents apart, spread across the stereo picture |
| Drift | Pitch and cutoff wander slowly and separately in each note, and no two notes start alike |
| Sync, Sync Env | Oscillator 1 restarts at the note's pitch while it runs up to three octaves faster. Sync Env adds the Mod Envelope to it, either way |
| Filter Mode | Low-pass, band-pass, high-pass or notch, in all four filter characters |
| Open | Lifts the top of the Cutoff knob from 7 to 18 kHz. The lower half hardly moves |
| Legato | With Voices at 1, overlapping notes slide on without a new attack, and lifting a key goes back to one still held |
| Vel>Level | How much velocity sets the level. 80 % is what it always was |
| Warmth | Soft saturation of the whole sound, before the effects |
| Bend Range | 0 to 24 semitones |

The new programs: **Supersaw, Tearing Sync, Sync Bass, Wide Brass, Drifting Pad, Stacked Bass, Solo Voltage** (play it
overlapped), **Transistor Radio, Thin Air, Notch Tide** (its notch crosses in eight beats), **Stadium Pluck, Old Poly Keys**.

None of the twelve is a matrix destination. A longer destination list would change what a saved Dest number means.

Processor load, eight held notes on an Apple Silicon Mac: 0.7 to 0.9 % of a core without unison (1.3: 0.9 %), 1.2 to 1.7 % with
four wide copies. It has not been measured on an MPC. If a chord crackles there, lower Unison or Voices first.

## New in 1.3

**The same MODS, MATRIX and FX tabs as every Groundswell synth.** The last three tabs now have the same controls in the
same places on Analog, Wavetable, Macro, FM and Bass Synth and on Chromatic Sample Player. New here: a modulation envelope, a fade on each LFO, delay, reverb, and more to route.

The built-in programs were converted to sound as before. The random LFO shapes draw different values than they did.

**Projects saved with an earlier version:** the synth's own controls load as they were, but the LFOs, the mod envelope,
the mod slots and the effects start from their defaults, because their controls changed. Set those again, or start from the program.

## New in 1.2

**A new name and a new panel.** This plugin was called **Manta** until 1.2. The sound, the 36 programs, the
parameters, their order and the uid are unchanged. The panel is now the standard Groundswell one: rows of four
controls under tabs. The custom panel it replaced is in the git history.

| Page | Rows |
|---|---|
| OSC | Oscillator 1 / Oscillator 2 / Oscillator 2 Tuning |
| MIX | Sub And Noise / FM, Ring And Sync / Unison (Unison, Detune, Width, Drift) |
| FILTER | Filter / Movement And Mode (Filter Env, Key Track, Filter Mode, Open) / Filter Envelope |
| AMP | Amp Envelope / Voice (Voices, Glide, Legato, Vel>Level) / Output (Level, Pan, Warmth, Bend Range) |
| MODS | LFO 1 / LFO 2 (Shape, Rate, Mode, Fade) / Mod Envelope (ADSR) |
| MATRIX | Source / Destination / Amount, one column for each of the four slots |
| FX | Chorus (Amount, Rate, Depth, Type) / Delay (Amount, Time, Feedback, Tone) / Reverb (Amount, Size, Tone, Pre-delay) |

`art/make_art.py` draws the backdrop and the side picture in code (`assets/`). Run it before `tools/build.py`. The
Sounds mode tile and Track Edit icon come from the side picture:
`tools/make_tile.py "plugins/Analog Synth" --background "plugins/Analog Synth/assets/side.png"`.

## What is built, and what is declared but inert

Every parameter is **declared** — so the panel and a saved patch are
complete from the first release and nothing has to be appended later — but they
are **wired** a phase at a time. N1 was "it makes a sound"; N2 added the rest of
the signal path; N3 added the modulation and the factory bank. **All of them are
wired**, and what remains is the grovr side (N4).

| | parameters | state |
|---|---|---|
| Level, Pan | 0, 1 | wired |
| Two oscillators, continuous SHAPE, PW, tuning | 2–10 | wired |
| Filter: four characters, cutoff, reso, drive, bipolar env, key track | 17–22 | wired |
| Amp and filter envelopes | 23–30 | wired |
| Voices, Glide | 31, 32 | wired |
| Sub and its wave, noise and its colour | 11–14 | wired (N2) |
| FM, ring | 15, 16 | wired (N2) |
| Two LFOs, mod envelope | 33–44 | wired (the shared `mpc_modfx.h`, since 1.3) |
| Four-slot mod matrix | 45–56 | wired, every slot Off by default |
| Chorus, delay, reverb | 57–68 | wired, every amount 0 by default |
| Unison to Bend Range | 69–80 | wired (1.4), no effect at their defaults |

Everything N2 and N3 added is **bit-exact absent at its default**, by arithmetic
rather than by a branch — `y + 0.0f * anything` is `y`, `y*(1-0) + (y*z)*0` is
`y`, and `x * 1.0f` is exact for every finite float. A patch saved before a
feature existed has to sound unchanged, and the way to be sure of that is
arithmetic that cannot do otherwise rather than an `if` somebody can get wrong.
The two exceptions are *calls* and not arithmetic — a PW route issues
`setPulseWidth`, a pan route computes a pan law — and both are guarded on the
offset being non-zero.

## Modulation and effects

- **LFO Rate** shows Hz in the Free and Retrig modes and note lengths in the synced ones.
- **LFO Mode:** Free is one LFO for all the notes. Retrig gives each note its own, from the start. Sync follows the song
  position. Sync Rtg gives each note its own, at the song's tempo. **Fade** brings an LFO in after the note starts.
- **The matrix** has four slots. Each takes a source, sends it to a destination and scales it by an amount from -100 to
  100 %. A slot adds to the knob without moving it, and several slots can share a destination.
- **Sources:** LFO 1, LFO 2, Mod Env, Filt Env, Amp Env, Velocity, Key, Random (one draw per note), Mod Wheel, Aftertouch.
- **Destinations:** Pitch, Cutoff, Resonance, Level, Pan, Chorus, Delay, Reverb, LFO 1 Rate, LFO 2 Rate, FM, Ring, Osc1 PW, Osc2 PW, Osc1 Level, Osc2 Level, Sub, Noise.
- At 100 % Pitch moves an octave. The amount is curved for fine vibrato: 10 % is 0.12 semitone, 50 % is 3. What 100 % means elsewhere is listed below.
- **Delay and Reverb work as sends** when a slot points at them, so what a note throws into the echo keeps ringing. The
  effects and the LFO rates are shared by all the notes, so there the newest note counts.
- **Chorus Type:** Chorus, Ensemble, Flange or Dual (two slow voices swept against each other).

## The parts worth knowing about

**The SHAPE knob is a position, not a wave name.** 0 is a sine, 100 a pulse, and
everything between blends the two it sits between. The framework's oscillator
takes a discrete wave, so each oscillator here is two neighbouring waves on one
phase, crossfaded — which works only because `mpc::dsp::Wave`'s enum order
(Sine, Triangle, Saw, Square) is already grovr's own `SHAPE_PATH` order.

**The cutoff law carries over from grovr unchanged**, even though the timbre is
allowed to drift. `12 dB` keeps `120 + c² · 7000` exactly, because every synth
ever saved in grovr was made through it. The three four-pole characters use a law
reaching 18 Hz, which is what "closed" ought to mean. Note the consequence: the
filter tops out near 7.1 kHz, so it never opens fully on a bright patch, unless **Open** (1.4) is turned up. That is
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

**Three sources, and they are peers at full.** Measured with the filter wide:
oscillator 0.1747, sub 0.1702, noise 0.1678. Noise starts behind — its energy
runs to Nyquist while a saw piles its own on the first few harmonics, so a
filter that cannot open past 7.1 kHz throws away most of one and little of the
other — which is why its level carries a 2.0 scale and the sub carries grovr's
own 0.55. Without it a pure-noise patch sat 12 dB down and grovr's *Wind* — no
oscillators at all, noise through a drifting filter — was not reachable.

**Osc 2 is computed first, because it is the modulator.** FM aims its raw
output at osc1's frequency (deviation in hertz, quadratic on the knob, scaled
by the note) and RING crossfades osc1 from dry to osc1 × osc2. Osc 2 therefore
has to exist while inaudible: the classic two-operator FM patch is a silent
modulator and an audible carrier, and a synth that skipped a source at zero
level could not make it.

**The Dual chorus type is grovr's chorus.** Two delays at 18 and 24 ms, one
0.55 Hz sine sweeping them in *opposite* directions by up to 4 ms, one knob
used to drive both the sweep width and the wet level (now Depth and Amount), dry untouched. Counter-swept is
the whole trick: the gap between the taps opens and closes, so on a steady sine
they periodically cancel and the sound shimmers instead of warbling.

**Gain staging suits ONE note, and the master is soft-clipped.** Scaling so that
eight voices with both oscillators at full cannot clip puts a single note 26 dB
down — measured — and nobody reaches for the quiet synth twice.

**A DC blocker, because of the pulse width.** A 5 % pulse carries an offset of
-0.9; measured at the output it was -0.28 before the blocker existed, eating
headroom and clipping one side only.

**The four LFO modes are two questions, not four settings.** Is the rate in
hertz or in note divisions, and does the phase restart on each note. `Free` and
`Sync` use **one shared LFO** for the whole instrument; `Retrig` and `Sync Rtg`
give **every voice its own**. A pad should breathe as a chord and a pluck should
breathe per note, and no amount of one-object-with-a-flag gets both. Two
consequences the code carries ⚠️ comments about, because Macro Synth shipped the first
of them wrong:

* **Both sets are configured every block.** The per-voice LFOs are separate
  objects from the shared pair, so an LFO configured in only one place runs at
  the class's own default shape and rate in the other two modes — four knobs
  with no effect, no crash, no warning, and no difference for a test to see.
* **Only the shared *synced* LFO re-locks to the song position.** `Sync Rtg` is
  synced in rate and started by its note; dragging its phase back to the bar
  every block is exactly what the retrigger was asked not to do.

And the shared pair advances **once per step of eight samples, outside the voice loop**. Inside
it, an eight-note chord would run them at eight times the rate and "shared"
would mean nothing.

**The matrix scales are grovr's own numbers**, so a patch carried over in N4
feels the same: pitch 12 semitones (curved since 1.3), level 0.4, ring 0.8, the four source levels
0.8, pan 1. Three could not be carried straight and the code says so where it
departs — Cutoff modulates the knob **position** rather than ±4000 Hz absolute
(converted from grovr's own number: at a mid knob ±0.57 of position *is*
±4000 Hz, and modulating the position means a sweep sounds like the same sweep
wherever it starts); PW is the pulse's own width, where grovr's `1/f` was a Web
Audio delay time; and FM is in the knob's units, which are quadratic.

**A ring route is stronger here than in grovr, deliberately.** grovr modulated
the wet gain only, because its graph had two gain nodes and one of them was
reachable. Analog Synth's ring is one crossfade value and a route moves all of it, so a
migrated ring route will be more ring-modulated than it was. That is the one
place N4 should expect to re-voice.

**Pan is PER VOICE, which is why the whole chain after the voices is stereo.**
grovr's own note is the reason: a shared panner would make a six-note chord pan
six times as far. So each voice gets its own pan multiplier, the sum arrives as
two channels, and the chorus and DC blocker are two of each. The centre is
exactly `{1, 1}` **by branch and not by arithmetic**: `cos(π/4) × 1.41421356f`
is 0.99999994, which moves every sample of every patch that exists by about
-132 dB for a feature none of them use.

**Random is one draw per note.** A per-note source, not noise — which is why
`S&H` lives on the LFO, where it has a clock.

## Programs

105 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| BASS: Basses | Fat Bass, Acid Line, Sub Bass, Reese Bass, FM Bass, Wobble Bass, Sync Bass, Stacked Bass, Three Osc Classic, Hollow Pluck, Squelch Pulse, Ring Growl, Triangle Dub, Brass Bottom, Pulse Mover |
| LEAD: Leads | Hollow Lead, Saw Lead, Robot Lead, Hoover, Breathy Flute, Tearing Sync, Solo Voltage, Sine Glider, Whistling Filter, Octave Pulse, Fifth Runner, Fuzzy Square, FM Edge, Stacked Unison |
| KEYS: Keys | Rubber Keys, Tine Keys, Clav, Drawbar Organ, Transistor Radio, Old Poly Keys, Soft Square Piano, Wah Electric, Bell Organ, Pulse Harpsichord, Dusty Felt, Reed Combo |
| PLUCK: Plucks | Soft Pluck, Stadium Pluck, Glass Drop, Trance Needle, Hollow Reed, Resonant Drip, Funk Mute, Harp Saw |
| BELL: Bells and mallets | Ring Bell, Kalimba, Glass Bell, Ring Chimes, Soft Mallet, Toy Box |
| CHORD: Chords and stabs | Rave Stab, Sync Stab, Fifth Stab, Fourth Stab Dub |
| PAD: Pads | Warm Pad, Night Pad, Shimmer Pad, Closing Pad, Drifting Pad, Thin Air, Notch Tide, Supersaw, Hollow Square, Resonant Dawn, Fifth Fog, Ringing Ice, Tape Haze, Bandpass Breath |
| STRG: Strings and brass | String Machine, Soft Brass, Wide Brass, Solo Bow, High Ensemble, Eighties Horns, Low Section |
| VOX: Voices | Breath Choir, Formant Ahh, Talking Wah, Hum |
| SEQ: In time with the song | Gated Strings, Dotted Pulse, Octave Bounce, Sample Hold Filter, Sixteenth Saws, Triplet Chop, Fifth Flip, Ducking Chord Bed |
| DRUM: Drums | Analog Kick, Analog Snare, Analog Tom, Noise Hat, Ring Cowbell |
| FX: Effects and atmospheres | Wind, Sweep Drone, Zap, Computer Talk, Riser, Siren, Dive Bomb |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Analog Synth"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

## Building and testing

```
python3 tools/build.py "plugins/Analog Synth"
.sdk-tools/host_sim "plugins/Analog Synth/build/native/analog-synth.dylib" test --wav "plugins/Analog Synth/build/test.wav"
node --test "plugins/Analog Synth/tests/analog-synth.test.mjs"
python3 tools/bank.py demo "plugins/Analog Synth"
"plugins/Analog Synth/tests/oldbank.sh"
```

`tools/bank.py demo` records every program to `build/bank-demo.wav`, so the bank can be judged by ear.

The third is Analog Synth's own suite — 51 tests, covering the whole of the design
doc's acceptance list except 9, which is what `host_sim` checks on every build.
**Every test measures**: it renders audio and looks at it, because an assertion
about the parameter list passes with the whole engine disconnected.
`tests/render.cpp` only renders; every threshold and every judgement is in the
`.mjs`, and each bound was read off a measurement that is quoted beside it.

The suite is mutation-checked, and each round has sent a test back to be
rewritten:

* **N2's round catches 18 of 18**, including two that needed tests written for
  them: a chorus swept the wrong way, and a wet gain that leaks when the knob is
  at zero. That second one is why there is a test 6i — a delay line's leak is
  *constant*, so comparing "Chorus 0" against "Chorus 0" is the same render
  twice and sees nothing. The question that works is whether a note can tell
  that another note happened 20 ms ago.
* **N3's round** — three passes, 67 mutations — covers the four LFO modes,
  every source, every destination, the per-voice pan, and the bank. Three of its
  tests failed first on code that was *right*, each time because the measurement
  was wrong rather than the engine: a two-band brightness ratio that saturates
  (fixed with a spectral centroid), a window that covered a fifth of an LFO
  cycle including the wrap (fixed with a longer division), and a program
  fingerprint that could not tell a short bass from a slow pad, or a pitched
  bell from noise (fixed by adding the fields it was missing — never by
  loosening the threshold, which would pass a real copied program too).
  `DESIGN-synth.md` S6 in the grovr repo collects the same family of mistake;
  these are the fourth, fifth and sixth.

  It also found three things reading could not. `Retrig` **worked by accident**
  — the per-voice LFO reset lived in the voice's own `reset()`, every freed slot
  goes through that, so the explicit retrigger at note-on was unreachable and
  deleting it changed nothing. A **0.08 bound was wider than the bug** it was
  meant to catch: a retriggered note is bit-identical to the first, so the right
  answer is exactly 1.0000000 and the bound is now 0.01. And — the one worth
  carrying to other tests — **a test that derives its expectation from the thing
  under test cannot see a deletion.** Test 8l reads each program's routes from
  the plugin, which is right; but a deleted route made the dump report three
  slots instead of four, the test checked three, and five mutations survived
  under a test whose name claimed to cover every route. The fix is a
  count it cannot derive: each program's routes, counted in `bank.txt`.

  **One survivor is recorded rather than closed**, in a comment beside the code:
  making the per-voice pan centre arithmetic instead of a branch moves every
  sample by about -132 dB, and seeing that needs a golden reference the suite
  deliberately does not keep.

## Licence

MIT, as the rest of the SDK.
