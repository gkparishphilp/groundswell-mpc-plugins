# Whirlpool

A rotary speaker cabinet for the MPC, plus some things a real one can't do. A horn and a drum spin at their own
speeds behind a crossover. Two mics pick them up in stereo, and the Slow/Fast switch speeds the rotors up and
slows them down with real inertia. There is a Brake that parks the rotors where you choose and a valve drive in
front. On top of that: speeds locked to the song, a three-band Spiral mode, a Vortex control that spins far past
anything mechanical, Surge (play harder and it spins up), Submerge (the cabinet sinks underwater) and Orbit (the
whole sound circles you).

An effect, by Groundswell. MIT licence. Made for organ first, and just as useful on keys, guitar, pads, drums
and loops.

**New in 1.1:** three **Cabinets** besides the bare rotors (Wood, Small, Torn); a smooth **Tube** drive; a **Stereo**
input; **Plunge**, a button to hold that winds the rotors up into the vortex; a **Tape** brake that drags the pitch down
to a stop; 24 programs; and the standard layout, with the painted whirlpool turning as the horn does. Songs made with 1.0
sound exactly the same. The old programs do too, apart from the level of seven of them, which were too loud or too quiet.

Pairs with Driftwood's organ voice (Driftwood has no rotary speaker of its own) and Breakwater's clean amp.

## New in 1.2

- **52 programs** (there were 24), in groups. The 24 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## How it works

```
in L+R -> mono -> Drive -> Cabinet -> crossover -+-> DRUM rotor (bass) ---+-> two mics -> room -> Orbit -> Submerge -> Mix -> Output
                 (optional) (optional) (LR4, 800 Hz)+-> [MID rotor: Spiral]+    (Mic Angle,
                                             +-> HORN rotor (treble) +     Distance)
```

The cabinet takes a mono input, as a real one does: left and right are summed before the drive. The dry signal
stays stereo for the Mix control. With **Input** on Stereo, left and right each go through the drive, cabinet and rotors, and
each mic hears its own side; a mono track sounds exactly the same either way.

Each rotor is a short delay line. Each mic reads it with a delay and a gain worked out from the rotor's angle
relative to that mic:

- **Doppler.** As the horn mouth swings towards a mic and away again, the path gets shorter and longer
  (0.16 m radius for the horn, 0.09 m for the drum). The pitch really bends, by about a third of a semitone at
  tremolo, because it is a modulated delay line and not a chorus imitation.
- **Beaming.** A horn pointed at the mic is loud and bright. Pointed away, it is quieter and darker. Gain and a
  low-pass filter both follow the angle: the horn's filter sweeps about 2.6 octaves, the drum's beam is broader
  and softer.
- **Horn reflection.** The sound the horn throws away from the mic comes back off the cabinet and the room about
  a millisecond later, with the opposite Doppler. This second path makes the classic swirl dense rather than a
  plain vibrato.
- **Two mics.** Mic Angle places them around the cabinet. At 0° both mics are at the front and the output is
  mono. At 180° they are on opposite sides, so one hears the horn approach while the other hears it leave.
  **Distance** pulls the mics back: the throb gets shallower, the direct sound a little quieter, and a small
  room of early reflections comes up.

**Inertia.** The horn is light and the drum is heavy. Each rotor approaches its target speed smoothly, and
**Accel** and **Decel** set the time it takes to get 95 % of the way there. With the defaults (horn 0.9 s up and
1.6 s down; drum 4.5 s and 5.5 s), the drum is still under halfway when the horn is already up to speed. That
overlap is the sound of a real cabinet changing gear. Rotor motion is computed every 16 samples and every value
is ramped sample by sample in between, so speed changes are phase-continuous, with no clicks or jumps.

**Brake.** The rotors coast down, the horn in about 2–3 s from tremolo and the drum in 7–9 s. Near the end they
glide to a stop exactly at the **Park** angle, never turning backwards. Park 0° stops the horn facing the mics
(open and bright), 180° facing away (dark and boxy), and in between are different filtered colours. Move Park
while the rotors are stopped and they turn slowly to the new angle, which works as a tone control. Release the
Brake and they spin back up with their Accel times.

**Valve drive.** A tightened low end, an asymmetric soft clip and an amp-like top roll-off. Low settings add
warmth when you dig in, high settings growl. At 0 the drive stage is bypassed completely.

**Tube** (Drive Type). A second kind of drive: a softer, lopsided clip that sags when you dig in and swells back. It is
oversampled and anti-aliased, so it stays free of the digital fizz the Valve drive has on bright sounds when pushed (on a
5 kHz tone at full Drive the worst fold-back is 55 dB down, against 19 dB). Valve is the 1.0 drive, unchanged.

**Cabinet.** **Open** is the bare rotors of 1.0. **Wood** is a big box: chesty, scooped and closed on top. **Small** is a
little combo: all middle, no lows (drums lose their kick, about 10 dB). **Torn** is a tired cone that rattles when it is
played hard and stays fairly clean when it isn't. They are filters and a little cone behaviour voiced by ear and
measurement, not copies of real cabinets.

## Plunge and the Tape brake

**Plunge** (hold) takes the rotors from wherever they are, even stopped or braked, down to **Plunge To** (2 to 80 rev/s, on the
same scale as Vortex's Spin) over **Plunge Time** (Instant, 1/4 note to 4 bars). The climb is even to the ear, and the Mix
and the throb go to full with it. Let go and the rotors slow down again, the drum within a couple of seconds. It works in
every mode; in Spiral a band that turns backwards plunges backwards.

**Brake Type: Tape.** The Brake (and Brake Hold) also slows the whole sound down, dry part included, until it stops, over
**Tape Time** (0.1 to 4 s). Let go and it winds back up in the same time and lands exactly on the song, to the sample,
whenever you let go. **Rotor** is the 1.0 brake: only the rotors stop.

## Modes

| Mode | What spins |
|---|---|
| **Classic** | Horn and drum, as above. |
| **Spiral** | Three bands, split at Crossover ÷ 2.5 and × 2.5 (320 Hz and 2 kHz by default). Each band spins at a ratio to the others, and the fastest band runs at the horn's current speed. Ratios: 2:3:4, 1:2:3, 3:4:5, 1:2:4, 2:3:5, 3:5:7, 4:3:2 (the bass fastest) and 2:-3:4 (the mid band turns the other way). Slow/Fast, inertia, Brake, Surge and Sync all still apply. Good on pads, drums and loops. |
| **Vortex** | One **Spin** control from 0.05 Hz (a 20-second seasick lurch) through chorale (about 38 %) and tremolo (about 67 %) up to 80 rev/s. Above about 20 rev/s, the throb and Doppler stop sounding like movement and turn into sidebands: a ring-mod growl and a metallic shimmer. Spin moves on a log curve with the rotors' inertia, so sweeping it on a Q-Link pulls the sound into the whirlpool and back out. Doppler depth is eased off above 20 rev/s so that 80 stays musical. Slow/Fast and Sync do nothing in Vortex; Brake still works. |

## Sync and Quantise

**Sync** turns the speeds into note values: one revolution per **Slow Div** at Slow and per **Fast Div** at
Fast (2 bars, 1 bar, 1/2, 1/4, 1/8T, 1/8, 1/16T, 1/16, 1/32). The default half note and 1/16 give 1 and
8 rev/s at 120 BPM. Once a rotor is at speed, a gentle phase lock lines it up with the song, so the horn faces
the front on every division. The lock trims the speed by at most 30 % and stays off during a speed change, so
it never fights the inertia. The drum locks at 7/8 of the horn's rate, so the two keep drifting apart and
coming back together, repeating every 8 horn turns.

In **Spiral** with Sync on, each band turns a whole number of times per cycle. For example, 3:5:7 at 1 Bar
gives 3, 5 and 7 turns every 7 bars: a polyrhythm against the beat that always comes back round.

**Quantise** (Off, Beat, Bar) holds a Slow↔Fast change until the next beat or bar line, accurate to the sample.
Hit Fast anywhere in the bar and the speed-up starts on the downbeat. Quantise applies to the Speed switch, Fast
Hold and Auto. The Brake always acts at once.

With the transport stopped, Sync runs free at the song tempo (120 BPM if the MPC gives none) and Quantise
switches at once.

**Orbit** also follows Sync: Orbit Div (8 bars to 1/4) replaces Orbit Rate.

## Surge and Auto

**Surge** makes the speed follow how hard you play. The input level is followed over the **Response** time
(faster going up than coming down). A level of about −45 dBFS (rectified average) means Slow, and about
−15 dBFS means Fast, scaled by Surge. The rotors then follow that speed with their own inertia, so swells spin
the rotors up and quiet passages let them coast down. Surge works on top of Slow. When the switch is at Fast,
the cabinet stays fast.

**Auto** decides Slow and Fast for you, at bar lines:

- **Wander:** a 35 % chance of changing at each bar.
- **1 Bar**, **2 Bars**, **4 Bars:** alternates, that many bars Slow, then that many Fast.

Auto replaces the Speed switch, but Fast Hold and the Brake still work on top of it. With the transport stopped,
Auto runs on its own clock at the song tempo.

## Submerge and Orbit

**Submerge** sinks the whole cabinet underwater, gradually:

- a low-pass that falls from 18 kHz to about 380 Hz, a little resonant, and breathes with the wobble;
- a slow, chaotic pitch wobble (a smoothed random delay swing, up to about ±4 ms);
- softened transients (the attack is held down to the body of the sound, with the wobble delay as look-ahead);
- loudness makeup of up to 5 dB, so it sinks rather than just getting quieter.

**Bubbles** adds a faint texture inside Submerge: little rising chirps (the sound a real bubble makes) and
random level dips. The bubbles follow the input level, so silence stays silent, and they do nothing while
Submerge is at 0.

**Orbit** sends the whole sound round the listener in a circle, by level and arrival-time panning. It is darker
behind you and slightly off-centre, so it comes a little nearer as it passes in front, which gives a slight
Doppler bend. Orbit sets how much of the sound circles; at 100 % it replaces the mic image. Orbit is the
speaker-friendly version. **Bearings** does real binaural placement and orbits for headphones (head shadow,
ear timing and outer-ear cues), so use Bearings when you want the sound truly behind you on headphones.
Orbit works on speakers.

## The panel

The standard Groundswell layout (`docs/ui-banks.md`), written in `ui.json`. The side panel is the cabinet's grille with the
painted whirlpool in a porthole under it. It turns with the horn, at the horn's real speed up to about 3 turns a second; above
that it levels off at about 4, because a screen could only show it flicker. It stops when the rotors do.

| Page | Q-Link banks |
|---|---|
| **PLAY** | Rotor: Speed, Brake, Mode, Mix. Hold: Fast Hold, Brake Hold, Plunge, Plunge Time. Feel: Surge, Response, Submerge, Bubbles |
| **SPEED** | Horn: Slow, Fast, Accel, Decel. Drum: the same. Vortex and spiral: Spin, Plunge To, Spiral, Park |
| **CAB** | Cabinet: Cabinet, Drive, Drive Type, Input. Mics: Mic Angle, Distance, Crossover, Balance. Motion: Doppler, AM Depth, Brake Type, Tape Time |
| **SYNC** | Song: Sync, Slow Div, Fast Div, Quantise. Orbit: Orbit, Orbit Rate, Orbit Div, Auto. Level: Output |

The three hold buttons work while your finger is on them, are never saved as held, and can be automated. Effects get no MIDI
on the MPC, so a pad can't press them.

`art/make_art.py` cuts the pictures from `art/plate-src.webp` (your cabinet painting):

```
/usr/bin/python3 plugins/Whirlpool/art/make_art.py
python3 tools/build.py plugins/Whirlpool
```

## MPC Sample (Knob FX)

Whirlpool also runs on the MPC Sample as a Knob FX (firmware 1.4.0 or later). There, six parameters are the
whole interface:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| Normal | Speed (Slow/Fast) | Brake | Mix |
| SHIFT | Drive | Surge | Submerge |

Everything else stays at the first program's settings (Classic Chorale), so Spin, which needs Vortex mode, is
not on a knob. Turn on **MIDI Config → Dev Enhancements (Beta) → Dev Enhancements** and then **Custom Plug-In
Support**. Copy the plugin folder to `VST2 Plugins` on the microSD card in **SD Card Access** mode, eject the
card on the computer, then leave SD Card Access. Whirlpool appears at the bottom of the FX Select list. This has
**not been tried on an MPC Sample yet**.

## Parameters

| # | Name | Range (default) | What it does |
|---|---|---|---|
| 0 | Output | −24..+12 dB (0) | Final level |
| 1 | Mix | 0–100 % (100) | Dry/wet. At 0 the output is the input, bit for bit |
| 2 | Speed | Slow / Fast (Slow) | The chorale/tremolo switch |
| 3 | Fast Hold | Off / On | Fast while held (momentary on screen) |
| 4 | Brake | Off / On | Rotors coast to a stop at Park |
| 5 | Brake Hold | Off / On | Brake while held (momentary on screen) |
| 6 | Park | 0–360° (0) | Where the rotors stop: 0 = horn facing the mics, 180 = facing away |
| 7 | Mode | Classic / Spiral / Vortex | See Modes |
| 8–11 | Horn Slow / Fast / Accel / Decel | 0.1–3 Hz (0.80), 2–12 Hz (6.8), 0.1–10 s (0.9), 0.1–10 s (1.6) | Horn speeds and time to 95 % |
| 12–15 | Drum Slow / Fast / Accel / Decel | 0.1–3 Hz (0.67), 2–12 Hz (5.8), 0.2–20 s (4.5), 0.2–20 s (5.5) | Drum speeds and time to 95 % |
| 16 | Crossover | 200–3000 Hz (800) | Horn/drum split (Spiral: ÷2.5 and ×2.5) |
| 17 | Balance | Drum 100 .. Horn 100 (Even) | Horn against drum |
| 18 | Drive | 0–100 % (0) | Valve drive before the speaker |
| 19 | Doppler | 0–200 % (100) | Pitch movement; 100 = the real radius |
| 20 | AM Depth | 0–150 % (100) | Throb and beaming filter depth |
| 21 | Mic Angle | 0–180° (120) | Angle between the two mics |
| 22 | Distance | 0–100 % (25) | Mics farther back: less throb, more room |
| 23 | Sync | Off / On | Speeds (and Orbit) lock to the song |
| 24 | Slow Div | 2 Bars .. 1/32 (1/2) | One revolution per this, at Slow |
| 25 | Fast Div | 2 Bars .. 1/32 (1/16) | One revolution per this, at Fast |
| 26 | Quantise | Off / Beat / Bar (Off) | When a Slow/Fast change lands |
| 27 | Spiral | 2:3:4 .. 2:-3:4 (2:3:4) | Spiral band ratio |
| 28 | Spin | 0.05–80 Hz (2 Hz) | Vortex speed |
| 29 | Surge | 0–100 % (0) | Playing harder spins it up |
| 30 | Response | 20–2000 ms (300) | Surge follower time |
| 31 | Auto | Off / Wander / 1 / 2 / 4 Bars | Automatic Slow/Fast |
| 32 | Submerge | 0–100 % (0) | Underwater macro |
| 33 | Bubbles | 0–100 % (30) | Bubble texture inside Submerge |
| 34 | Orbit | 0–100 % (0) | How much of the sound circles the listener |
| 35 | Orbit Rate | 0.05–4 Hz (0.25) | Circles per second (Sync off) |
| 36 | Orbit Div | 8 Bars .. 1/4 (1 Bar) | One circle per this (Sync on) |
| 37 | Cabinet | Open / Wood / Small / Torn (Open) | The box and cone |
| 38 | Drive Type | Valve / Tube (Valve) | Which drive |
| 39 | Input | Mono / Stereo (Mono) | Keep left and right apart while they spin |
| 40 | Brake Type | Rotor / Tape (Rotor) | Tape drags the pitch down too |
| 41 | Tape Time | 0.1–4 s (0.8) | How long the tape takes to stop, and to wind back up |
| 42 | Plunge | hold | Wind up into the vortex. Not saved |
| 43 | Plunge Time | Instant .. 4 Bars (1 Bar) | How long the wind-up takes |
| 44 | Plunge To | 2–80 Hz (28.5 Hz) | The speed at the bottom |
| 45 | Turn | display | The angle of the whirlpool on the panel |

## Programs

52 programs, grouped by the word in front of the name: ORGN, VORT, AMP, KEYS, SYNC, LOOP, DEEP (under water), DIVE (hold Plunge) and STOP (hold Brake). The first has no group: it is what a new Whirlpool starts with.
They are written in `bank.txt`.

<!-- bank -->
| Program | What it does |
|---|---|
| Classic Chorale | The defaults: slow, 120° mics, a little room |
| ORGN Classic Tremolo | The same at Fast |
| ORGN Gospel Swell | Surge 85 % with a little drive: swells spin it up, soft passages coast down |
| ORGN Wooden Box | Wood cabinet, a little Tube: warm chorale |
| ORGN Submerged Organ | Submerge 70 % with bubbles |
| ORGN Ballad Slow | Slower than standard, mics well back |
| ORGN Percussive Jazz | Close, woody and quick to spin up |
| ORGN Full Scream | Fast and overdriven, horn up front |
| ORGN Heavy Drum | The bass rotor does most of the work |
| ORGN Church Distance | Heard from the far end of the room |
| VORT Vortex Shimmer | Vortex at about 33 rev/s with extra Doppler, 70 % wet: metallic shimmer |
| VORT Seasick | Vortex at 0.12 rev/s, Doppler 200 %, a touch of Submerge: a slow, queasy lurch |
| VORT Rising Whirl | A sound that seems to climb for ever |
| VORT Falling Whirl | The same, sinking |
| VORT Counter Spiral | Three rotors, one of them the wrong way round |
| AMP Tube Growl | Wood, Tube 65 %, tremolo |
| AMP Growl Cabinet | Drive 62 %, tremolo, a little more horn, close mics |
| AMP Little Combo | Small cabinet, Tube: guitars and leads |
| AMP Broken Speaker | Torn cabinet, Tube |
| AMP Guitar Swirl | A small cabinet, turning a bit faster than an organ's |
| AMP Bluesy Throb | A slow tremolo with tube grit |
| AMP Shredded Horn | Mostly horn, pushed until it tears |
| KEYS Electric Keys | Stereo, 65 % wet, playing harder spins it up a little |
| KEYS Wide Pad | Stereo, very slow, wide mics |
| KEYS Soft Suitcase | A light turn for electric piano |
| KEYS Touch Spin | Play harder and it speeds up at once |
| KEYS Glass Bells | A quick, bright shimmer for bells |
| SYNC Synced Spin | Sync, half note / 1/16, Quantise to the bar |
| SYNC Spiral Pad | Spiral 3:5:7 locked to the bar, wide mics, more room, a quarter of Orbit over 4 bars |
| SYNC Wandering Rotor | Auto Wander on the beat grid, a little drive |
| SYNC Quarter Turns | One turn a beat |
| SYNC Two Bar Drift | One slow turn every two bars |
| SYNC Auto Two Bars | Slow and fast by turns, two bars of each |
| SYNC Spiral Steps | Three rotors at one, two and four turns a bar |
| LOOP Whole Mix | Stereo, under half wet, gentle: for a whole beat |
| LOOP Worn Loop | Torn, Stereo, one turn a bar |
| LOOP Orbiting Loop | One circle per bar round the listener, gentle synced rotor underneath |
| LOOP Gentle Lift | Barely there: a little air round a whole loop |
| LOOP Eighth Chop | Deep tremolo on the eighth notes |
| LOOP Round The Room | The whole loop walks round you every two bars |
| DEEP Shipwreck | Torn, half underwater, bands turning against each other |
| DEEP Under The Pier | Half under: dulled and swaying |
| DEEP Sea Floor | As deep as it goes |
| DEEP Bubble Bath | More bubbles than water |
| DIVE Down The Drain | Hold Plunge: two bars down to 43 rev/s |
| DIVE Quick Plunge | Hold Plunge: under in half a bar |
| DIVE Four Bar Sink | Hold Plunge: four bars to the very bottom |
| STOP Brake Stop | Loads with the Brake on, parked at 150°: a static, filtered cabinet tone |
| STOP Tape Stop | Hold the Brake: a 0.8 s tape-stop, and back in time |
| STOP Power Cut | Tremolo in a Wood box; the Brake takes two seconds to die |
| STOP Slow Reel | Hold Brake: a three-second tape stop |
| STOP Front Parked | Hold Brake: both rotors stop facing you |
<!-- /bank -->

## Demo

`build/whirlpool-demo.wav` (193 s, normalised to −1 dBFS), rendered by the test from a synthesised drawbar
organ (nine sine footages, key click), a drum loop and a pad:

| Time | Section |
|---|---|
| 0:00 | Classic: chorale, Fast at 6 s, Slow at 15 s, Brake from 20 s (parks), released at 26 s |
| 0:31 | Growl Cabinet: Drive 62 %, tremolo |
| 0:43 | Synced Spin: drums and organ at 110 BPM, Fast pressed mid-bar lands on the bar, every 2 bars |
| 1:01 | Spiral Pad: 3:5:7 locked to the bar at 90 BPM, a little Orbit |
| 1:24 | Spiral on drums: 2:3:4 at a quarter note, then an eighth |
| 1:44 | Vortex: Spin from a 0.1 Hz wobble up through tremolo to about 70 rev/s shimmer and back |
| 2:08 | Gospel Swell (Surge): the swells spin the rotors up, the soft parts let them coast |
| 2:31 | Submerge: the organ sinks to 85 %, surfaces, then drums go under with bubbles |
| 2:54 | Orbiting Loop: drums and pad, one circle per bar |

## Testing

`tests/whirlpooltest.cpp` includes the plugin source directly and checks it (107 checks; the log is
`build/whirlpooltest.log`):

```
cd plugins/Whirlpool && mkdir -p tests/build
clang++ -std=c++17 -O2 -I../../framework tests/whirlpooltest.cpp -o tests/build/whirlpooltest
tests/build/whirlpooltest
```

- **Rates:** Slow and Fast speeds exact, and the horn and drum rates heard in the audio (6.80 and 5.7 Hz).
- **Inertia:** time to 95 % matches Accel and Decel within 10 % (0.90, 4.49, 1.60 and 5.48 s for the defaults);
  the drum is at 45 % when the horn arrives.
- **Brake:** every rotor parks within 0.1° of Park (90°, 0° and 237° tried) without turning backwards; moving
  Park while parked glides there; Brake Hold works too. Parked facing the mics is 10 dB brighter at 5 kHz than
  facing away.
- **Sync:** exact rates at 120 and 93 BPM, phase lock within a fraction of a degree, free when stopped.
- **Quantise:** a press at beat 1.3 switches at beat 4.000000 (0 samples off); Beat and stopped behaviour; Auto
  1 Bar alternates; Wander changes 17 times in 40 bars.
- **Spiral:** 2:3:4 ratios exact, counter-rotation, 3:5:7 phase-locked polyrhythm.
- **Vortex:** 80 rev/s stable (peak 1.1, level within 2 dB of dry), a 0–100–0 sweep with Doppler 200 % and AM 150 %
  stays finite and bounded.
- **Surge:** −50 dBFS stays at chorale, −6 dBFS reaches tremolo, it coasts back down smoothly.
- **No clicks:** a two-tone signal through 26 changes (speed, hold, brake, park, sync, quantise, mode, Spiral,
  Vortex, mics, Orbit, Submerge). The worst energy above 6 kHz is −64 dBFS, at the Classic-to-Spiral switch.
- **Finite and denormal-free:** 1e-30 noise, impulses and silence through every stage at once; exact silence
  from bubbles on silence; 300 random settings with random block sizes, playing and stopped.
- **Levels:** every program within 3 dB of dry on organ chords (Classic exactly 0 dB); Mix 0 is bit-exact; Mic
  Angle 0 is mono; Submerge takes 54 dB off above 4 kHz; Orbit swings ±33 dB left to right.

- **1.1:** every cabinet as loud as Open on organ and pad, with its own response, and Torn's rattle only when loud; Tube within
  4 dB of clean at any Drive, and its fold-back; a mono track identical on Stereo, and left staying left; the tape's pitch on
  the way down and up, silence when stopped, and landing to the sample from any moment; Plunge's speeds and timing, and its level
  and landing on every program with organ, drums and pad; no clicks while Plunge, Brake, Cabinet, Drive Type and Input are
  switched; no button saved as held; the picture's speed.

The SDK host simulator passes too (`host_sim test`, with one expected warning: Turn is a display, so it is not saved; at 44.1, 48 and 96 kHz and with
blocks of 32 and 512 while playing).

## CPU

Measured on a desktop (Apple silicon), 44.1 kHz, blocks of 128:

| Setting | Desktop |
|---|---|
| Classic | 0.14 % of a core |
| Spiral | 0.15 % |
| Vortex at 80 rev/s | 0.13 % |
| Everything (Spiral, drive, room, Orbit, Submerge, bubbles, Sync) | 0.20 % |
| Tube and a Wood cabinet | 0.21 % |
| All of that with Tube, Torn and a Stereo input | 0.40 % |

The siblings' measurements put the MPC's cores at roughly ten times slower than the desktop, so expect about
1–2 % of one MPC core for the 1.0 sounds, and up to about 4 % with everything on. This has **not been measured on hardware**. All sin/cos comes from a table, all exp/pow
runs at control rate (every 16 samples), and Orbit and Submerge cost nothing while they are at 0.

## What is not modelled

- **The cabinets are voicings, not measurements** of real boxes, and Open has no box at all.
- **The Valve drive is not oversampled**, so that 1.0 songs stay the same. High Drive on bright material aliases; use Tube.
- **Mono input by default.** Left and right are summed into the cabinet, as with the real thing. Set Input to Stereo to keep
  them apart. Orbit still sums what it circles.
- **One horn.** A real horn assembly has a dummy horn on the back for balance. Here the cabinet reflection
  stands in for everything the horn sends away from the mics.
- **The rotors' acceleration is a smooth exponential curve**, not a motor-and-belt model. There is no slipping
  belt and no motor noise.
- **The synced drum ratio (7/8) is fixed.** Changing modes (Classic/Spiral/Vortex) dips the wet signal for
  about 12 ms to hide the restructure.
- **Not tried on hardware yet:** the hold buttons, the CPU figures and the MPC Sample mapping.

## Installing

Copy `build/Groundswell - VST - Whirlpool/` into a `VST2 Plugins` folder on an MPC drive. The MPC needs **MPC
OS 3.10.1 or later**, with **Preferences → Enhancements (Beta) → Enable Enhancements and External Plugin
Support** switched on. Whirlpool then appears among the External Plugins in an insert slot.

## Build

```
/usr/bin/python3 plugins/Whirlpool/art/make_art.py   # only after changing the artwork
python3 tools/build.py plugins/Whirlpool
python3 tools/package.py plugins/Whirlpool
```

## Project layout

- `plugin.json`: the manifest (name, manufacturer, uid `GB7F`, which matches the C++ `MPC_FOURCC`).
- `src/Whirlpool.cpp`: the parameters and the main DSP, with the signal flow described at the top.
- `src/WhirlpoolParts.h`: the 1.1 parts: Tube drive, cabinets, tape brake.
- `art/`: your cabinet painting (`plate-src.webp`), the shared knob, and `make_art.py`, which cuts `assets/` from them.
- `ui.json`: the layout.
- `tests/whirlpooltest.cpp`: the render test and demo.
- `build/`: build output, the log and the demo. `dist/`: zips from `package.py`.

## Licence

MIT. All DSP is original; nothing is borrowed.
