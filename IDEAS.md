# Groundswell plugin ideas

A backlog of plugins to build. Move an idea to "Started" when a project folder exists.

## Started

- **Largemouth** (was "Pilot Fish"): listens to your drums and plays a bassline that locks to the
  kick, in the key it hears. Its own sub/808 voice, with controls for how busy it plays, octave
  jumps and glide. Whalesong for the low end.
- **Wipeout** (was "Riptide"): an audio mangler locked to tempo, for fills, glitches, breaks,
  ratchets, rolls, timewarps, reverses and transitions, by chance or by hand: repeats (1/4 to 1/32
  and triplets), reverse, half speed, tape stop and gate rolls, plus Roll, Hold and a pattern lock.
  Built for playing live on the Q-Links. Undertow handles echoes; this cuts the audio up. 1.2: seven
  buttons to hold, Shuffle, Scratch, Climb, Rush and Sweep, the standard layout, 21 programs.
- **Krill**: tiny, everywhere, and chirpy. An old-school home-computer / game-console instrument:
  stepped pulse, 4-bit triangle and LFSR noise, ring mod and sync, bit and sample-rate crunch, a
  lo-fi talking voice, the frame-rate chord arpeggio plus tempo arps, 16 pitch-sweep drums on the
  pads, and tracker-style vibrato and glide. Still to come: duty sweeps and drawable tracker tables.
- **Chip Synth**: a second go at a chip instrument, because Krill never satisfied: it has no resonant filter and its
  pulse widths stand still, the two things that make the C64 sound like a synth. Three linked oscillators, combined waves,
  PWM, an Old and a New filter, step tables and key trills. In-house, so a plain name. Still to come: MPC CPU figures.
- **Abyss**: hold one note and it slowly evolves into a drone or pad. Additive: 24 drifting sine
  partials per voice open from a sine into a deep pad over an Evolve time, with a wandering
  spectral bloom, detuned twins, sub, fifth and shimmer layers, air, a slow motion cycle (free or
  synced) and a built-in FDN reverb. For ambient beds and intros. 1.1 added Orbit (each note's
  halves circling each other), Stretch, Hollow, interval choices, motion shapes and Sink. Still to
  come: a reverb freeze and a true shimmer tail (shared ground with Sea Glass).
- **Seaglass**: a lush reverb you can freeze. Freeze holds the tail as an endless pad and lets it
  go without a click; Shimmer pitch-shifts the tail in the feedback loop (octave, fifth, two
  octaves or an octave down) so it rises and sparkles; Swell ducks the tail while you play and
  lets it bloom back in the gaps, the way Tidepools waits for you. Built on Abyss's FDN reverb.
  1.1 added Add (layer note after note onto the frozen pad: a frozen chord) and Live (the normal
  reverb keeps playing beside the pad). 1.2 added Shift (the shimmer by any interval up to two
  octaves either way, or by cents for a drifting wash). 1.4 added Hold (freeze while a finger is
  down) and the standard layout. 1.5 added Space (Room, Plate, Hall, Cathedral) and
  Tail FX (chorus, flange, phaser). Still to come: a filter on the pad, undo layer, synced pre-delay.
- **Hammerhead** (was "Kelp"): struck and plucked physical modelling, built to be percussive:
  marimba, vibes, xylophone and glock bars, kalimba, bell, glass, steel pan (8-mode resonator bank
  plus a tuned tube) and plucked or hammered strings (waveguide). Mallet hardness, strike position,
  click, decay/damping, mute and pedal, a pitch drop for log drums and toms, motor, body and room.
  16 voices, cheap enough for chords. Custom shark panel. 1.1 added Bow and Blow
  exciters on every model (pressure, aftertouch, swell, vibrato); 1.2 added Buzz, an LFO on
  position, hardness, stretch and pressure, and per-hit randomness.
- **Low Tide**: tape with a memory and a lifespan: lo-fi that moves in time with the song, unlike a
  static colour box. A tape loop of 1-8 bars is dubbed again on every pass (each generation duller,
  hissier, softer and wobblier, up to a cap; Fresh snaps it back; Memory re-records old passes), a
  Wear macro swept by a Tide cycle of 1-32 bars, gentle tape accidents on the beat (dropouts, drag,
  slips, crinkle, channel cuts), an old-sampler resample crunch that follows the record pitch,
  print-through, azimuth drift, breathing hiss, wow and flutter. Custom cassette panel. 1.2: Sink
  (hold to wreck it and drag the pitch down), the standard layout, 19 programs.
- **Soundings**: an EQ that listens. Learn and Amount towards a target, Tame for ringing, moving mids, Middle and
  Sides, Auto Level and a live spectrum. Covers grovr's wish for an air band and for a width control that keeps the
  bass centred. Still to come: Make Room, two copies that talk, so one track dips where another needs the space
  (test on an MPC first that copies can see each other).
- **Breakwater**: a guitar amp, from glassy cleans to singing leads, voiced to follow Fathom. American, British,
  Boutique, Tweed and Lead voices; the classic passive tone stack (the knobs interact); Bright, Chime, Sag and
  Master; six filter cabs with Mic, Distance and Cone breakup; a drippy two-spring reverb; a tremolo locked to
  the song. 1.2: Gate, a Boost pedal (Clean, Screamer, Treble), Two Amps side by side, Room, pitch Vibrato,
  Swell to hold, the standard layout. 1.3: Spread (one amp doubled across the sides), 60 programs. Meant for pedlr as much as for the MPC.
- **Pressure**: a compressor and saturator with a lot of character. One Depth macro squeezes
  threshold, ratio, saturation and density together, loudness-matched; four Hulls (Glass optical,
  Bite transistor, Valve variable-mu, Bus console glue); Implode for crushed, exploding drum rooms;
  Tape/Tube/Iron saturation that growls harder as it compresses; Tide release in ms or note values
  with Bloom; Blend for parallel smash, a sidechain high-pass, Link, Mid/Side and a Breath noise
  floor. Custom porthole panel; the caged lamp burns brighter with the gain reduction. 1.2:
  Dive (hold to plunge into a full crush, let go for the drop), the standard layout, 21 programs.
- **Driftwood**: one pad, one chord. Set a key and scale and each note plays the chord on that
  degree (triad to 9th, sus, add9; close, open or spread; voice leading near a register; bass), on
  a Keys map or a 16-pad degree map. Strum with direction, velocity speed and humanize, or let a
  tempo-locked rhythm-guitar Pattern re-strum it (down/up strokes, mutes, chops, swing), or
  arpeggiate it (up, down, up-down, random, fingerpicked thumb; 1-3 octaves, gate). Its own voices:
  FM keys, pad, plucked string, organ; tape warmth, wobble, dust, chorus and a small room; Hold.
  Custom driftwood-guitar panel. Still to come: per-degree chord overrides, a pattern editor, 3/4.
- **Conch** (was "Echolocation"): a bank of tuned resonators, like sympathetic strings, that rings
  at the chord or the key: drum hits come out as pitched, in-key tones, a mix gets a singing halo.
  String, Bell and Pipe (odd-harmonic, hollow) materials, up to 16 notes; Hits rings them from
  transients only so held notes don't wash them out; Duck, Drive, In HPF. Notes from Listen (hears
  the key and chord, Largemouth's analysis; Key/Scale until sure), Key, a hand-set Chord or a
  progression locked to the song. Click-free chord changes (three banks, old chords ring out),
  Freeze, Shimmer, Tune. 1.2: Strum, Pattern, Follow Hits, Kalimba/Bowl/Skin/Voice, Sing and Bend to
  hold, My Chords (up to eight), the standard layout with the shell glowing, 24 programs. Still to come:
  capturing new input into a frozen chord.
- **Plankton**: a granular texture engine for live input. Catches the track in tiny grains (up to 48)
  and drifts them into clouds: Size, Density, Position, Spray, Pitch, Scatter snapped to octaves,
  fifths or a scale, Reverse, window Shape and Spread; Freeze plus a hold-to-Catch button with a
  Linger release; an automatic Tail that keeps the cloud playing after you stop; Drift, guarded
  Feedback, an allpass Smear and Tone; grains and Drift locked to the song with Sync. 1.2: Scan,
  Chords, Hits, Shuffle, Glow, Bloom, Clean quality, the standard layout with a glowing swarm,24 programs.
  1.3 took over Tidepools' ideas: Answer (plays your phrase back on the beat or bar), Key/Scale/Prog (chords and
  pitches that belong), a ringing, tuned Glow, and Glide; 35 programs.
- **Urchin**: the nasty one, a spiky fuzz and distortion box (Breakwater is clean, Low Tide crunchy).
  Six Spines, each its own circuit: a starved, sputtering Gated Fuzz, an Octave Fuzz, a Torn
  Speaker that bottoms out and buzzes, a half/full-wave folding Rectifier, a West Coast Wavefolder
  and a sane Overdrive; Bias is each one's character control. Spike takes everything from mild to
  ruined on one Q-Link; Bloom sag, a Gate that chops, Focus pre-emphasis, a Tone tilt, Blend and Low
  Keep for bass and kicks. 2x oversampled with anti-aliased (ADAA) shapers and an automatic level
  match; Mono core option. Custom panel from the user's urchin art. 1.1 added Split (a different
  Spine on each side, like two amps panned apart) with Width, and made Starve properly audible.
  1.3: Sting and Howl buttons, the Wall and Chainsaw Spines, Pulse, Auto input, the standard layout, 22 programs.
- **Wavetable Synth** (was Cuttlefish, renamed 2026-12-27): the everyday wavetable synth: two
  oscillators morphing through 17 generated, band-limited tables (analog shapes, PWM, sync, resonant
  sweep, vowels, formant, organ drawbars, EP tine, glass, metal, FM, fold, digital, hollow, brass,
  random spectra, comb), each warped by Bend, Squash (phase distortion), Sync or FM; unison, sub and
  noise; a morph envelope, two LFOs (free or locked to the song, smooth random), a 4-slot matrix,
  Drift and one Colour macro for the Q-Links; multimode filter with drive; poly, mono and legato
  glide; light chorus, ping-pong delay and reverb. 16 voices. Banks layout.
  1.1 added 25 programs (41: leads, pads, keys, basses, textures). Still to come: drawn or user
  tables, per-oscillator unison.
- **Whirlpool**: a rotary speaker cabinet, done properly. Horn and drum rotors behind a crossover,
  each with its own speeds and inertia (the horn spins up faster, so the changes overlap), Doppler
  from modulated delays, beaming and a cabinet reflection, two mics with angle and distance, Brake
  that parks at a chosen angle, and a valve drive. Twists: song-locked speeds with a phase lock and
  Slow/Fast quantised to the beat or bar; Spiral (three bands at ratios like 3:5:7, a polyrhythm
  when synced); Vortex (one Spin control from 0.05 to 80 rev/s, into ring-mod shimmer); Surge (input
  level spins it up) and Auto; Submerge (underwater, with bubbles); Orbit (speaker-friendly circling,
  simpler than Bearings). Momentary Fast/Brake on screen. Pairs with Driftwood's organ. Custom
  panel from the user's cabinet art; MPC Sample Knob FX mapping. 1.1: cabinets, Tube drive, Stereo input,
  Plunge, a Tape brake, the standard layout, 24 programs.
- **Jellyfish**: the all-in-one modulation box. Two slots, each any of twelve engines built
  properly (chorus 1-3 voices, four-button dimension, string-machine ensemble, jet, through-zero and
  barber-pole flangers, 4/6/8/12-stage and barber-pole phasers, vibrato, tremolo, auto-pan and a
  Hilbert frequency shifter with feedback spirals), in series or parallel, with an equal-power Morph
  from A to B on a Q-Link. Rates free or synced; global Speed and Intensity. Stereo: Spread, a Sides
  mode that keeps the centre dry, Haas Width, cross-feedback. Twists: Tentacles (each voice drifts
  on its own), Pulse (tempo-locked depth shapes and step patterns), Follow, Vintage, Duck. Rotary
  left to Whirlpool. 14 programs; custom panel from the user's jellyfish art; MPC Sample
  Knob FX mapping. 1.1: Flip (hold for the other slot), the standard layout, 28 programs. 1.2: Low Keep,
  Flip Time, Pulse to Morph, 33 programs.
- **Fiddler**: an XY-pad scratch effect, and the prototype of Cutbox's scratch engine (its
  `scratch_core.h` is written to move to the Daisy). It keeps recording the last 1/2, 1 or 2 bars;
  Hold freezes them; X is a record under your hand (a servo turns the pad's UI-rate steps into a
  smooth rate, the record spins back up on a motor when you let go) and Y is the crossfader cut,
  from a long fade to a switch. Still to come: an on-screen pad in the FL editor, re-cue to the
  grid after scratching, a hamster (reversed fader) switch, and hardware feel tests.
- **Analog Drums**: the analogue drum machine, first of the drum family (below). Sixteen synthesized
  808/909-style voices, one per pad (kick, snare, clap, rim, hats, cymbal, cowbell, three toms,
  clave, two congas, maracas, a long 808 Boom), each with Tune, Decay, Tone and Level; 808/909
  Model switches for kick, snare, clap and hats; Drive, Accent, Width; 7 programs; the first
  plugin on the banks layout, with the "Drum Synth Depths" art. Replaces grovr's built-in
  Triggerfish once grovr can load it. Still to come: multi-out, a desktop layout.
- **Digital Drums**: the digital drum synth, second of the drum family. Six deep voices in the LXR
  shape (chosen over 16 shallow ones, since the banks layout fits 96 controls): Drum 1-3 (FM osc,
  pitch and click, curved Slope envelope, filter, drive, crush), a noise/body snare with Repeat, a
  3-operator FM clap/cymbal and an FM hat with open and closed decays. 8 pages, 6 programs. Still
  to come: art, and maybe LFOs, the mod matrix and kit Morph if a page can be found for them.
- **FM Drums**: the FM drum synth, third of the drum family. Six identical voices (any pad any
  sound): carrier + two modulators, each with its own decay, Stack/Twin/Split algorithms, feedback,
  pitch sweep, noise; Vel FM on the kit page. 8 pages, 5 programs. Choke groups added (1-3 per voice).
  No art yet.
- **Sample Drums**: the sample player, fourth of the drum family. 16 pads playing kit folders of WAVs
  in Content/Kits (the Kit knob shows the folder name); a folder with one loop is cut into 4/8/16
  slices. Per pad Tune, Length, Level, Pan, Choke; Reverse, Drive. Kits load on a background
  thread, and on project load from the UI thread. Starter kits rendered from our own drum plugins
  (tools/make_kits.py). Still to come: art, transient slicing, a way for grovr to hand it samples.
- **Chip Drums**: the chip member of the drum family, because Chip Synth's percussion presets were too good to be stuck on a
  keyboard. Seven drums on Chip Synth's oscillators and filter, each stepping through a drum table at frame rate. In-house, so a
  plain name. Still to come: MPC CPU figures.
- **FM Synth**: the melodic FM synth, made for grovr. Four operators with their own waveform, ratio,
  level and envelope, eight algorithms with a live diagram, feedback, FM Amount and Env Time macros,
  a filter, LFO, pitch envelope, unison, and chorus, delay and reverb. MPE with fixed targets. 9 pages
  plus MPE, 28 programs. 1.1 added Shift: the modulators step up the harmonics while the pitch holds, by knob,
  velocity, chance or a per-note cycle. 1.3 added the shared MODS, MATRIX and FX tabs. Still to come: maybe
  DX/TX patch import.
- **Bass Synth** (was "Moray"): the bass voice, made for grovr. Two layers: an acid top (saw to pulse, a detuned pair,
  three filters, accents that build, constant-time slide, four drives at 2x oversampling) over a clean mono sub with its
  own envelope, Punch and Warmth. 7 pages, 30 programs, no MPE. The step sequencer was left out: grovr and the MPC have one.
- **Chromatic Sample Player** (grovr's "Abalone"): the keygroup sampler. Folders of WAVs in Content/Sounds, nearest root plays,
  loops found by itself, four filters, mod slots, light effects. grovr hands it zones through loadSample (slot = root note,
  128 + root = loop points). 7 pages, 24 programs, 12 starter sounds, no MPE. Still to come: maybe velocity layers.

## Up next (the user's favourites)

Nothing queued; pick from the sections below.

## Mixing and character effects

- **Swell**: a volume shaper locked to tempo, with pumping, gating and trance-chop shapes. The
  "ducked by the kick" sound without sidechain routing. (Needs a new name: Seaglass already has a
  Swell control.)
- **Octopus**: an octaver and harmonizer with up to eight arms. Sub-octaves for bass, an
  octave-up shimmer, and fixed harmonies in a key you set (effects get no MIDI). Each arm can be
  detuned, panned and delayed a little, for a huge chorus of voices.
- **Snapper**: a transient shaper for drums, after the snapping shrimp. Attack and sustain, a snap
  click enhancer and saturation on each hit. One knob makes a loop punchier or softer.
- **Manta**: a stereo widener and imager. Mono below a cutoff so the bass stays centred, width
  above it, a mid/side tilt and a Haas spread.

## Instruments

- **Current**: a generative sequencer that plays its own synth. Play a note to set the key and it
  improvises patterns that change step by step. (Plugins can't send MIDI to the MPC, so a
  sequencer has to be an instrument that makes its own sound.)
- **Siren**: a choir and vowel pad. Formant synthesis singing aah, ooh and mmm, with ensemble
  width: a vocal pad with no samples.
- **Coral**: a vintage string-ensemble machine. Divide-down strings through a thick ensemble chorus:
  the warm 70s pad, cheap on CPU.
- **The drum family** (decided 2026-12-20): separate drum plugins, one engine each, rather than one
  engine switching characters. grovr lists them as percussion voices with its own drum sequencer.
  Named generically (decided 2026-12-21): in-house and grovr plugins get plain names; ocean names
  are kept for plugins meant for distribution. Renamed from Triggerfish, Pistol Shrimp and Pufferfish.
  1. **Analog Drums**: analogue 808/909 (started, above). The kit Morph between two kits from the
     old "Reef drum machine" idea could come to it later (the Plaits wrapper took the Reef name, and is now Macro Synth).
  2. **Digital Drums**: the digital, LXR-style drum synth (started, above). Rebuilt from the
     LXR-02's manual, never its GPL firmware, as grovr's `DESIGN-lxr.md` did.
  3. **FM Drums**: FM drums (started, above).
  4. **Sample Drums**: a sample player whose voices are one-shots or slices of a break (started, above).

## Utilities

- **Lighthouse**: a tuner and meter suite on the MPC screen: tuner, LUFS, peak and RMS, stereo
  correlation and a simple spectrum.
- **Ballast**: low-end control: a sub enhancer, mono bass, saturation that helps bass speak on
  small speakers, and a "what do phones hear" check.
