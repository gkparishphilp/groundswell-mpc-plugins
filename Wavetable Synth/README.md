# Wavetable Synth

A morphing wavetable synth for Akai MPC standalone hardware, by Groundswell.

Each of its two oscillators plays a **wavetable**: 32
single-cycle waveforms in a row. **Morph** slides through them, blending neighbouring frames so the sound
changes smoothly, for example from a sine to a saw to a narrow pulse, or through the vowels A-E-I-O-U. **Warp**
then bends, squashes, syncs or frequency-modulates the cycle. A morph envelope, two LFOs (free or locked to the
song), a small mod matrix and **Drift** keep it moving. One **Colour** knob moves both morphs and the filter
together, so a single Q-Link sweeps the whole sound. It is meant to be an everyday synth: leads,
pads, plucks, basses, keys and evolving textures.

## New in 1.7.1

- **Warp glides** between control steps, so a fast envelope or a square LFO on Warp no longer clicks (FM Thump).

## New in 1.7

**101 programs instead of 53**, grouped by kind and all set to about the same loudness. The 53 old ones are all still here, with a category in front of the name. The
programs have moved and been renamed, so a project that picked one of the old ones by number now finds another sound there.
They are written in `bank.txt`; `tools/bank.py` turns that into code, measures every program and can record them all in one
WAV (`docs/bank.md` in the SDK).

A warped table could push the waveform off centre, which used up headroom. That offset is filtered out now.

## New in 1.6.1

MODS, MATRIX and FX, the tabs every Groundswell synth shares, are now a group of their own on the MPC's second function
key, so this synth's own tabs fit without scrolling. **Unison** and **Bend Range** are knobs now: as dropdowns they did nothing in grovr. The sound and saved songs are unchanged.

## New in 1.6

**Four programs that keep evolving across notes**, for patterns and loops: **Slow Dawn Free**, **Sinking Light Free**,
**Deep Drone Free** and **Bowed Bowls Free**. The 1.5 originals start their slow movement again with every note, so they
need long held ones. In these, LFO 1 runs free: the movement carries on through short notes and across the loop point,
and every note of a chord moves together. They also speak faster and ring for less time. The movement keeps running while
the song is stopped, so it does not start from the same place each time. The 49 older programs are unchanged.

## New in 1.5

**Eight slow, evolving programs** for ambient beds, intros and long held chords, added after the others, so projects
that use a program number still get the same sound. Hold a chord and leave it:

- **Slow Dawn**: nearly a sine that opens into a warm pad over 25 seconds, then closes again.
- **Sinking Light**: the reverse. Bright glass that sinks into the dark, then slowly comes back up.
- **Deep Drone**: a hollow low drone with a fifth inside it that fades in and out. One note is enough.
- **Endless Choir**: a far-off choir whose vowels never settle.
- **Glint Field**: a soft bed with glassy glints above it, each note's at its own moment and place.
- **Eight Bar Tide**: locked to the song. The filter swells over four bars, the tone turns over eight.
- **Cold Breath**: gusts of filtered noise over a faint organ note.
- **Bowed Bowls**: metal bowls with slow beating partials.

The 25-second movements are LFO 1 on the MODS tab (triangle, Retrig, 0.02 Hz); turn its Rate up to make them faster.
Nothing else changed.

## New in 1.4

**The same MODS, MATRIX and FX tabs as every Groundswell synth.** The last three tabs now have the same controls in the
same places on Analog, Wavetable, Macro, FM and Bass Synth and on Chromatic Sample Player. New here: a fade on LFO 2, the effects and LFO rates as destinations, and the Dual chorus. The morph envelope is now the Mod Envelope.

The built-in programs were converted to sound as before. The random LFO shapes draw different values than they did.

**Projects saved with an earlier version:** the synth's own controls load as they were, but the LFOs, the mod envelope,
the mod slots and the effects start from their defaults, because their controls changed. Set those again, or start from the program.

## New in 1.3

**A new name and a new panel.** This plugin was called **Cuttlefish** until 1.3. The sound, the 41 programs, the
parameters, their order and the uid are unchanged. The panel is now the standard Groundswell one: rows of four
controls under tabs. The custom panel it replaced is in the git history. The MPE page has its own function key.

## New in 1.2

- **MPE.** Each note can have its own pitch bend, **Press** and **Slide**, from the MPC's pads or an MPE
  controller: Slide moves that note's Morph, Press makes it louder and brighter. See [MPE](#mpe) below. MPE is
  off until you turn it on, so older projects and ordinary MIDI play exactly as before.
- **A Sounds mode tile and Track Edit icon** (`browser_images/`). Sounds mode marks it **MPE**.

The 41 programs, the parameters and their order are unchanged. The MPE settings are new parameters added
after the old ones, so 1.0 and 1.1 projects load as they were.

## New in 1.1

**25 more programs (41 in all)**, appended after the original 16, so projects that use a program number still
get the same sound:

- **Leads:** Sepia Sync Lead, Squid Ink Square, Mantle Talk Lead (mod wheel opens the mouth), Glass Whistle,
  Fold Screamer (aftertouch folds harder).
- **Pads:** Abyssal Choir, Warm Current Pad, Spectral Tide (four-bar tide locked to the song), Frozen Organ
  Pad, Nautilus Sweep (hold a chord: it opens over four seconds).
- **Plucks, keys and bells:** Cuttlebone Mallets, Harp Strand, Tine FM Piano (velocity barks), Coral Koto,
  Chime Drops, Siphon Brass Stab.
- **Basses:** Reese Abyss, Sync Snap Bass, FM Thump Bass, Acid Morph (overlap notes to slide), Benthic Sub.
- **Textures:** Bioluminescence (sparkles on the sixteenths), Sonar Ping, Ripple Chords (triplet pulse
  locked to the song), Ink Storm (stepped glitch storm on the grid).

Nothing else changed. 1.0 projects load unchanged.

## Install

1. Copy the `Groundswell - VST - Wavetable Synth` folder (in `build/` after building) into a folder named
   `VST2 Plugins` on a drive the MPC can see. The internal drive is the safest place.
2. The MPC needs **MPC OS 3.10.1 or later**.
3. Turn on **Preferences → Enhancements (Beta) → Enable Enhancements** and **External Plugin Support**.
4. Restart the MPC. Wavetable Synth is listed under External Plugins.

## Architecture

```
  OSC 1 ─┐  Table + Morph (32 frames, read between neighbours) ─ Warp (Bend / Squash / Sync / FM)
  OSC 2 ─┤  Oct / Semi / Fine / Level; Unison 1-4 detuned copies spread across the stereo field
  SUB   ─┤  sine (-1 or -2 oct), triangle or square under oscillator 1
  NOISE ─┘  white noise through a tone control
         ─> FILTER  LP12 / LP24 / BP / HP / Notch state-variable filter with Drive
         ─> AMP     ADSR, velocity, pan
  all voices ─> CHORUS (chorus / ensemble / flange) ─> PING-PONG DELAY ─> REVERB ─> Output ─> soft limiter
```

- **Wavetables are generated in code** the first time Wavetable Synth loads (about 65 ms on a desktop, probably
  0.3–1 s on the MPC; once per session, shared by every instance, about 14 MB of memory). Each frame is
  described as a harmonic spectrum, either directly or by drawing the waveform and taking its FFT, and then
  stored at **nine band-limited levels**, one per octave of pitch. The oscillator reads the level whose
  highest harmonic stays below the sample rate minus 19 kHz, so anything that folds back lands above 19 kHz.
  Every frame is normalised to the same loudness, so Morph changes the tone, not the volume.
- **Morph** is smoothed (about 15 ms for knob moves) and interpolated every sample, so sweeping it, even with a
  fast LFO, does not zipper.
- **Warp** comes after the table. The oscillator picks a darker table level when a warp speeds part of the
  cycle up, so warps stay mostly alias-free too.
- **Colour** adds Col>Morph 1, Col>Morph 2 and Col>Filter (5 octaves at 100 %) as you turn it up. Set those
  three amounts per sound, then play Colour. It is also a source in the mod matrix.
- **Drift** gives each voice slow random wander: each oscillator's pitch (up to ±12 cents, independently,
  so the two beat against each other), both morphs (±5 %) and the cutoff (±1.5 semitones).
- **Control rate**: envelopes (except the amp), LFOs, the matrix, pitch, filter coefficients and the table
  level are worked out every 16 samples, using fast polynomial exp and tan approximations. Morph, gain and pan
  ramp smoothly in between, and the amp envelope runs every sample.
- **Voices**: up to 16 (the Voices knob, default 12), plus 4 spare slots. A stolen voice fades out over 5 ms
  in a spare slot while the new note starts, so stealing and repeated notes don't click. Mono and Legato use
  one voice with a note stack (last note wins; releasing returns to the held note).

## The tables (17, 32 frames each)

| Table | Morph 0 % → 100 % |
|---|---|
| Basic | sine → triangle → saw → square → narrow pulse (50 % = saw) |
| PWM | square → 4 % pulse |
| Sync | hard-synced saw, slave ratio 1 → 7 |
| Reso | saw through a resonant low pass sweeping up from the fundamental |
| Vowel | A → E → I → O → U (formants of a 130 Hz voice) |
| Formant | one talking formant from 250 Hz to 4 kHz |
| Organ | drawbar registrations: flute → full organ |
| Tine | electric-piano tine: soft → bark → bell |
| Glass | a sine gaining sparse high partials |
| Metal | clangorous sparse partials, more and brighter |
| FM | 2-operator FM, 1:1, index 0 → 7 |
| Fold | a sine into a wavefolder, more and more folds |
| Digital | a sine with fewer steps per cycle and fewer levels |
| Hollow | odd harmonics → saw → fundamental plus even harmonics |
| Brass | a saw opening up, with a brassy bump |
| Spectra | five random spectra, blended |
| Comb | a saw through a moving comb (phaser and flanger colours) |

Wavetables play their frames at the note's pitch, so formants (Vowel, Formant, Brass) move with the note
rather than staying put like a real voice. Keep them around the middle of the keyboard for the most natural
vowels.

## The panel

Eight pages of up to three rows, four controls to a row; each row is one bank of four Q-Links. The first five are on the
first function key, and MODS, MATRIX and FX on the second. The MPE button in the header opens the MPE settings.

`art/make_art.py` draws the backdrop and the side picture in code (`assets/`). Run it before `tools/build.py`. The
Sounds mode tile and Track Edit icon come from the side picture:
`tools/make_tile.py "plugins/Wavetable Synth" --background "plugins/Wavetable Synth/assets/side.png"`.

## Parameters and pages

**OSC**: Oscillator 1 (Table 1, Morph 1, Warp Mode 1, Warp 1) / the same for oscillator 2 / Sub and Noise (Sub,
Sub Type: Sine −1, Sine −2, Tri −1, Sqr −1; Noise, Noise Tone).
- **Warp modes**:
  - **Bend** pushes the cycle's phase with a smooth curve, a gentle brightening lean.
  - **Squash** is Casio-style phase distortion: the first half of the cycle is squeezed in, which gives a
    resonant sweep on a sine. Its corners are rounded so it aliases far less.
  - **Sync** is a hard-sync sweep (slave up to 8×, windowed at the reset).
  - **FM**: on oscillator 1, phase modulation by oscillator 2's output, which keeps running for this even at
    Level 2 = 0. On oscillator 2, phase modulation by a sine at oscillator 1's pitch.

**TUNE**: Oct, Semi, Fine and Level for each oscillator / Unison (1–4), Detune (up to ±60 cents), Width, Drift.

**PLAY**: Colour, Col>Morph 1, Col>Morph 2, Col>Filter / Play Mode (Poly, Mono, Legato), Glide (constant time; in
Legato only between overlapping notes; in Poly each new note glides from the last one), Bend Range, Voices /
Output, Phase (Free: random start each note; Reset: fixed start for tight attacks).

**FILTER**: Cutoff, Reso, Drive, Filter (mode) / Env Amt (±5 octaves), Key Track, Vel>Filter, Vel>Level /
F Attack, F Decay, F Sustain, F Release.

**ENV**: the amp envelope (Attack, Decay, Sustain, Release) / Env>Morph (the Mod Envelope's depth on both morphs).

**MODS**: LFO 1 and LFO 2 (Shape, Rate, Mode, Fade) / Mod Envelope (Attack, Decay, Sustain, Release).
- **Shapes**: Sine, Triangle, Saw Up, Saw Down, Square, S&H, Smooth Rnd. In Sync the random ones repeat with the song.
- Bar lengths assume 4/4.

**MATRIX**: Source 1–4 / Dest 1–4 / Amount 1–4. Slot 1 starts as LFO1 x MW → Pitch at 15 %, so the mod wheel gives
vibrato.

**FX**: Chorus, Chorus Rate, Chorus Depth, Chorus Type / Delay, Delay Time, Delay Fdbk, Delay Tone / Reverb, Reverb Size,
Reverb Tone, Pre-delay. These are deliberately light. Seaglass, Undertow and Whirlpool are the real ones.

Mod wheel (CC1), sustain pedal (CC64), pitch bend, channel and poly aftertouch, and all-notes-off are
handled.

**MPE** (the MPE button in the header): MIDI Settings (MPE On, Zone, Channels, Bend
Range +/-, Param Lock) and MPE Performance (Press, Slide, Param Lock). See below.

## Modulation and effects

- **LFO Rate** shows Hz in the Free and Retrig modes and note lengths in the synced ones.
- **LFO Mode:** Free is one LFO for all the notes. Retrig gives each note its own, from the start. Sync follows the song
  position. Sync Rtg gives each note its own, at the song's tempo. **Fade** brings an LFO in after the note starts.
- **The matrix** has four slots. Each takes a source, sends it to a destination and scales it by an amount from -100 to
  100 %. A slot adds to the knob without moving it, and several slots can share a destination.
- **Sources:** LFO 1, LFO 2, Mod Env, Filt Env, Amp Env, Velocity, Key, Random (one draw per note), Mod Wheel, Aftertouch, LFO1 x MW (vibrato on the wheel), Colour.
- **Destinations:** Pitch, Cutoff, Resonance, Level, Pan, Chorus, Delay, Reverb, LFO 1 Rate, LFO 2 Rate, Pitch 2 (oscillator 2 only), Morph 1, Morph 2, Morph 1+2, Warp 1, Warp 2, Osc Mix, Detune, Noise.
- At 100 % Pitch moves an octave. The amount is curved for fine vibrato: 10 % is 0.12 semitone, 50 % is 3. Cutoff moves 5 octaves.
- **Delay and Reverb work as sends** when a slot points at them, so what a note throws into the echo keeps ringing. The
  effects and the LFO rates are shared by all the notes, so there the newest note counts.
- **Chorus Type:** Chorus, Ensemble, Flange or Dual (two slow voices swept against each other).

## MPE

With MPE on, every note gets a MIDI channel of its own, so each note in a chord can be bent, pressed and
slid on its own while the others stay put:

- **Per-note pitch bend**: bends only that note, by up to **Bend Range +/-** on the MPE page (48 semitones by
  default, as the MPC sends it). The normal pitch bend (Bend Range on PLAY) still bends everything.
- **Slide** (CC 74: from the pads on MPCs whose pads sense position, or from an MPE controller): moves that note's **Morph 1 and Morph 2**
  together, up to ±50 % from where the knobs, Colour and the matrix put them. The centre (64) leaves the
  sound as it is, so a note that never gets Slide sounds the same as without MPE.
- **Press** (pressure on the pad or key): makes that note **louder (up to +3.5 dB) and brighter (its filter
  opens up to two octaves)**. Press also drives the matrix's **Aftertouch** source for that note, so programs
  that route Aftertouch (Fold Screamer folds harder, for example) respond note by note.
- The **Press** and **Slide** switches on the MPE page turn each one off. Where they go is fixed: there are no
  destination menus.
- Pressure and pitch bend on the zone's master channel (channel 1 in the Lower Zone) work as ordinary channel
  aftertouch and pitch bend. The mod wheel and sustain pedal work as always.
- Mono and Legato work with MPE too: the voice follows the newest note's bend, Press and Slide, and goes back
  to the held note's when you let go.

**Turning it on.** MPE must be on for the **track** on the MPC, so that the MPC sends each note on its own
channel. When you put Wavetable Synth on a track whose MPE is on, the MPC switches Wavetable Synth's MPE on and sets its
zone, channels and bend range to match. If you turn the track's MPE on later, or load a project from before
1.2, open the **MPE** page (the MPE button in the header) and switch **MPE On** yourself. Use the
same zone as the track. **Param Lock** keeps these settings when you change programs. The programs never
change them anyway, because they only hold the synth's own settings.

With MPE off (the default), Wavetable Synth plays ordinary MIDI exactly as 1.1 did, on any channel.

## Programs

101 programs: a starting point, then the rest in groups. Each name starts with its group, so the flat list on the MPC stays in order.

| Group | Programs |
|---|---|
| BASS: Basses | Deep Ink, Wobble Deep, Reese Abyss, Sync Snap, FM Thump, Acid Morph, Benthic Sub, Vowel Growl, Digital Crush, Comb Slap, Organ Bump, Warp Talker, Hollow Fifth |
| LEAD: Leads | Chromatophore, Sepia Sync, Squid Ink Square, Mantle Talk, Glass Whistle, Fold Screamer, Brass Runner, Comb Flute, Digital Hero, Spectral Wire, Organ Solo |
| KEYS: Keys | Tidal Keys, Sunken Organ, Inkjet Funk, Tine FM Piano, Soft Hollow, Glass Electric, Vowel Clav, Full Organ, Digital Ballad, Toy Digital |
| PLUCK: Plucks | Reef Pluck, Pixel Pluck, Harp Strand, Coral Koto, Chime Drops, Vowel Drops, Comb String, Trance Stack, Muted Fold, Formant Guitar |
| BELL: Bells and mallets | Glass Bells, Cuttlebone Mallets, Sonar Ping, Metal Garden, Wooden Tine, FM Carillon, Frosted Box |
| CHORD: Chords and stabs | Siphon Brass Stab, Ripple Chords, Fifth Pulse Stab, Dub Fourth |
| PAD: Pads | Ink Cloud, Colour Shift, Phaser Haze, Warm Current, Spectral Tide, Frozen Organ, Nautilus Sweep, Slow Dawn, Sinking Light, Deep Drone, Glint Field, Eight Bar Tide, Cold Breath, Bowed Bowls, Slow Dawn Free, Sinking Light Free, Deep Drone Free, Bowed Bowls Free, Folded Silk, Resonant Cave |
| STRG: Strings and brass | PWM Strings, Kelp Brass, Bowed Comb, Octave Machine, Synth Horns, Low Bows |
| VOX: Voices | Siren Vowels, Abyssal Choir, Endless Choir, Talking Chords, Formant Robot, Breathy Ooh |
| SEQ: In time with the song | Bioluminescence, Ink Storm, Table Steps, Gated Brass, Ramp Morph, Glass Random, Warp Pump |
| DRUM: Drums | Warp Kick, Static Snare, Digital Tick |
| FX: Effects and atmospheres | Deep Signal, Falling Glass, Warp Riser |

`bank.txt` holds them as text. After changing it: `python3 tools/bank.py build "plugins/Wavetable Synth"`, then `tools/build.py`. They were
written and levelled by measurement, so some will want adjusting by ear.

Turn **Colour** on any of them.

## Demos

`tests/rendertest` writes them, and prints what starts when: the bank in two halves (the first ends with a slow Colour sweep),
MPE playing, the eight ambient pads with one held chord each, and the four free-running ones under short chords. For a quick
tour of every program use `python3 tools/bank.py demo "plugins/Wavetable Synth"`.

## CPU

Measured on a desktop (Apple Silicon), 16 voices held, 128-sample blocks:

| Patch | Desktop core | Per voice |
|---|---|---|
| one oscillator, unison off, no effects (like Init) | 0.78 % | 0.05 % |
| two oscillators + sub + noise + sync warp + drive, all effects | 0.96 % | 0.06 % |
| same, unison 2 | 1.3 % | 0.08 % |
| same, unison 4 (the worst case) | 1.8 % | 0.11 % |

MPE adds a few multiplications per voice per 16-sample control tick: nothing measurable.

The MPC is roughly 10–20 times slower than this desktop, **so expect about 0.5–1 % of an MPC core per voice at
unison 1, and up to 2 % at unison 4**. That means a few percent for typical playing, 8–18 % with all 16
voices sounding, and up to about 30 % for 16 voices of 4-way unison. These are estimates: Wavetable Synth has not
been timed on the hardware yet. If the MPC struggles, lower **Voices** (pads with unison 3 ship at 10) or
Unison. The effects cost about as much as one voice.

## Tests

`tests/rendertest.cpp` drives the plugin directly and checks (337 checks, all passing):

- **Tables**: finite, loudness-matched, no DC, each level holds only its harmonics.
- **Morph**:
  - a 4 s knob sweep adds no between-harmonic (zipper) energy beyond what still frames have;
  - a 7 Hz LFO on Morph would put a −34 to −42 dB zipper at the control rate if the morph were stepped, and
    the per-sample ramp removes it;
  - a 0 → 100 % knob jump does not click.
- **Aliasing**:
  - every table, C6–C8, morph 0/50/100: at or below −68 dB (a naive saw: −12 dB);
  - warps on C5/C6 at 30–100 %: Bend ≤ −52 dB, Squash ≤ −45 dB, Sync ≤ −55 dB, FM (sine on sine) ≤ −60 dB.
- **Tempo sync**: phase within 0.001 beat of the song position, follows relocation, correct period when
  stopped, Sync Rtg restarts per note.
- **Voices**: the voice limit holds; stealing, repeated keys and mono retriggers don't click (with a
  self-test that an injected step is caught).
- **Glide**: legato and mono timing (200 ms), no glide on detached legato notes, return to the held note,
  poly glide.
- **Motion**: Colour, Drift, velocity → morph, the morph envelope, mod wheel → pitch, pitch bend.
- **Safety**: no NaN/Inf or denormals on any program, under random knob moves on every block, or in 40 s
  feedback tails.
- **Levels**: every program's single-note peak is between −32 and −0.5 dBFS (`tools/bank.py` sets the levels); a velocity-127 four-note chord
  pushes the soft limiter by at most 4 dB past full scale.
- **CPU**, as in the table above.
- **MPE**:
  - the MPE parameters come after the 88 old ones, and loading a program leaves them alone;
  - per-note bend sent before the note-on, and two voices on two channels each with their own bend;
  - the same key on two channels plays two voices, and a note-off stops only its own channel's note;
  - Slide brightens the note through Morph, and Press lifts it 3.5 dB and opens its filter, each only while
    its switch is on;
  - master-channel bend uses the normal Bend Range;
  - with MPE off, any channel bends everything and note-offs ignore the channel, as before;
  - Legato returns to the held note's channel and bend.

```
mkdir -p tests/build
clang++ -std=c++17 -O2 -I../../framework tests/rendertest.cpp -o tests/build/rendertest
tests/build/rendertest build/wavetable-synth-demo.wav build/wavetable-synth-demo-1.1.wav build/wavetable-synth-mpe-demo.wav
```

Also run the SDK's host simulator: `.sdk-tools/host_sim "plugins/Wavetable Synth/build/native/wavetable-synth.dylib" test`
(29 passed, 0 warnings, 0 failures, including its MPE check, at 44.1, 48 and 96 kHz and with 32-sample
blocks).

## Not implemented (yet)

- You can't draw or load your own wavetables. The 17 tables are fixed (generated in code).
- Unison applies to both oscillators together, and the sub and noise are never unisoned.
- **Aliasing limits:**
  - FM with a bright modulator (oscillator 2 on a saw) at high depth aliases audibly on high notes, like any
    digital FM. Use a sine-like table on oscillator 2 for clean FM.
  - Squash and Sync at full depth on notes above C6 can alias a little (around −45 dB).
- Formant tables move with the pitch (see above).
- Mono note priority is last-note only.
- MPE Press and Slide have fixed jobs; there are no destination menus or depth controls for them.
- MPE has been tested only in the SDK's simulator and the render test, not yet with the MPC's pads or an MPE
  controller.

## Project layout

- `plugin.json`: manifest (uid GqJ3; must match the code).
- `src/WavetableSynth.cpp`: parameters, voices, modulation, filter, rendering.
- `src/Wavetables.h`: table generation (FFT, band-limited mip levels).
- `bank.txt`: the built-in programs. `src/Bank.inc` is made from it.
- The LFOs, mod envelope, matrix and effects are the SDK's `framework/mpc_modfx.h`.
- `art/make_art.py`: draws `assets/` (the page backdrop and the side picture).
- `browser_images/`: the Sounds mode tile (270 × 110) and Track Edit icon (64 × 64).
- `ui.json`: the pages (banks layout).
- `tests/rendertest.cpp`: the render test and demo.

## Licence

MIT. All DSP is original. The state-variable filter is the well-known trapezoidal (Cytomic/Simper) topology,
written fresh here. The formant frequencies are textbook averages for adult voices.
