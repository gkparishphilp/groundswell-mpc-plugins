# Breakwater

**A guitar amp, from glassy cleans to singing leads.** An MPC insert effect by Groundswell.

Plug a guitar into the MPC, put Breakwater on the track, and play. It stays clean when you play softly and hairs up when
you dig in, the way a good valve amp does. In front of the amp there is a noise gate and a boost pedal; behind it there are
six cabinets, a room, a drippy spring, a tremolo and a real pitch vibrato. A second amp can stand on the other side. It is
also voiced to sit after [Fathom](../Fathom/), the auto-wah: put Fathom first in the track's inserts and Breakwater second.

Insert effect, stereo in / stereo out. One guitar goes in (left and right are summed); Two Amps, Spread, Room and the spring make
it stereo. MIT licence.

## New in 1.3

- **Spread**: a delay of up to 25 ms between the two sides, so that one amp sounds like two takes panned apart. Off on one amp
  and Auto with Two Amps until you turn it, so every sound made in 1.2 stays as it was.
- Six **WIDE** programs, at the end of the list: no other program number has moved.

## New in 1.2

- **Gate**: quiets hum and hiss between phrases, and lets notes ring out.
- **Boost**: a pedal in front of the amp (Clean, Screamer or Treble), with Drive, Tone and Level, on one switch.
- **Two voices**: **Tweed**, raw and early to break up, and **Lead**, with a third gain stage for sustain. Above Gain 7 every
  voice is smoother: the faint off-key tones a hard-driven high note used to make are about 20 dB lower on Boutique.
- **Two Amps**: a second voice, gain and cabinet on the other side, with Width and Balance.
- **Speakers**: a 1x10 and a 2x12 with alnico speakers, **Cone** (the speaker itself breaking up) and **Room**.
- **Vibrato** (real pitch), and **Swell**: hold it to rise to full gain, let go to drop back.
- **54 programs** in groups (there were 8), and the standard layout.
- Flipping Bright while a note rings no longer clicks.

Everything new starts switched off, so songs from 1.1 sound the same (identical up to Gain 7; above that, only the smoothing
differs). The eight old programs are all here, but their **numbers have moved** and their names now start with their group.
Automation of **Voice** or **Cab** recorded before 1.2 may land on a neighbouring one, because the lists grew; saved songs are right.

## How it works

```
in L+R ─► Gate ─► Input ─► Comp ─► Vibrato ─► Boost pedal (2x) ─┬─► amp A ─┐
                                                                └─► amp B ─┴─► Width, Balance, Spread ─► + Room ─► + Spring ─► Output

an amp:  Bright ─► [ 2x oversampled: stage 1 ─► (Lead: one more) ─► Gain ─► stage 2 ─► tone stack ─► Chime ─► Master
                     ─► power stage (Sag) ] ─► Tremolo ─► Cone ─► Cabinet (Mic, Distance)
```

- **One guitar in.** The left and right inputs are summed, (L + R) / 2. That costs half the CPU of a stereo
  amp. A guitar recorded on one side only arrives 6 dB quieter: turn **Input** up by 6 dB. Fathom's
  Parallel mode pans two filters apart; the amp folds them back to the centre, so use Fathom in Series
  (or keep its stereo for after the amp by putting a second Fathom later in the chain).
- **Gate.** An expander on the guitar itself, before any gain: below its threshold (-74 dBFS at 1% up to -26 at 100%) every dB
  a note falls is stretched to 4.5, so it fades out instead of being chopped. It does not listen below 90 Hz, where mains hum is
  strongest. Around 35 to 45 suits most guitars; higher is for noisy pickups and tight, chopped riffs. Input does not move it.
- **Input and Comp.** **Input** sets where your playing sits against the breakup point. **Comp** is a
  gentle peak compressor before the preamp, from a light touch to about 4:1. It evens out pick strokes
  so a wah's peaks and a strummed chord drive the amp more consistently. 0% bypasses it.
- **Boost.** **Clean** is a loud, nearly clean lift. **Screamer** clips only what is above 720 Hz and keeps the clean signal
  underneath, with a hump at 760 Hz: it tightens a loud amp and pushes its mids. **Treble** thins the lows out first, then
  clips lopsidedly, like one germanium transistor: for waking up a dark amp. More Drive is more dirt rather than more level;
  **Boost Level** sets how hard the amp is hit. The switch is on the first page, and fades over 12 ms.
- **Preamp.** Two triode-like stages, oversampled 2x. Each is a smooth tanh curve that clips at +1 on
  the positive swing but later on the negative one. Around zero the curve is almost straight and
  symmetrical, so soft playing is clean (well under 1% distortion). The asymmetry, which makes the
  even harmonics of a valve stage, only appears as you play harder. **Gain** sets how hard stage 2 is
  pushed. The output is partly compensated, so the level rises with Gain, but gently.
- **Bright.** A bright cap across the volume pot, modelled as a treble shelf. Its boost is biggest with
  Gain low (+7 dB at Gain 1) and gone at full Gain, as on the real thing.
- **Tone stack.** The classic passive bass/middle/treble circuit, computed from its component values
  (see Credits). Because it is the circuit and not three EQ bands, the knobs interact. Middle changes
  how much the Bass and Treble can do: the Bass range changes by 3–5 dB between Middle 0 and 10.
  Everything at 0 is nearly silent, as on a real amp. Bass uses an audio-taper pot. Coefficients are
  recomputed only when a knob moves (it glides over ~30 ms).
- **Chime.** A presence peak in the upper mids, plus a little even-harmonic "shimmer": the upper mids are
  squared and added back. That is the sparkle of a class-A power amp, and it grows with level.
- **Power stage and Sag.** **Master** drives a soft push-pull clip; the level is roughly compensated, so
  Master changes the feel more than the volume. **Sag** makes the supply rail drop as the output gets
  loud (8 ms) and recover over about 220 ms. Hard playing is squeezed and clips earlier, then blooms
  back as the note rings.
- **Voice** (and **Voice B**) sets the character of the whole amp: the tone-stack component values, how hard stage 1 is
  pushed, each stage's asymmetry, the interstage brightness, where Chime sits and how much the supply
  sags.

| Voice | Character |
|---|---|
| **American** | American clean. A scooped stack, big headroom and a stiff supply: glassy, deep, hard to break up |
| **British** | British chime. A mid-forward stack, brighter between the stages, breaks up earlier, with class-A asymmetry in the power stage. The default |
| **Boutique** | Boutique edge. A fat-mid stack, warmer between the stages, very touch-sensitive breakup and plenty of sag |
| **Tweed** | A small, old, raw amp. A hot first stage, lopsided clipping, a darker top and a supply that gives way. Clean only at low Gain and a soft touch |
| **Lead** | A third gain stage, with the lows trimmed before it so they stay tight. Crunch at Gain 3, long singing sustain from 6 up |

- **Cabinet.** A handful of filters instead of a long impulse response, to save CPU: a resonant
  low-end roll-off, low-mid body, the cone's mid dip, the speaker's presence peak and three low-pass
  sections. No cab "fizz": 10 kHz sits 25–29 dB further down than with **Direct**. Two short reflections
  are added, one from the floor and, on open-back cabs, one from the wall behind.

| Cab | Character |
|---|---|
| **1x12** (open back) | Lighter lows, a boxy upper-mid honk, the brightest top |
| **2x12** (open back) | Fuller lows, a scooped lower mid, a broad presence hump |
| **4x12** (closed back) | The tight resonant thump around 100 Hz, the deepest mid scoop, a sharp presence peak |
| **Direct** | No cabinet: for an external speaker or your own impulse response |
| **1x10** (open back) | A little practice amp: hardly any lows, all nose |
| **2x12 Alnico** (open back) | Smoother lower mids, a bell-like upper peak, an airier top |

  **Mic** moves the microphone from the centre of the cone (strong presence, extended top) to the edge
  (darker, rounder, more low mids): about 10 dB of tilt. **Distance** runs from 2 cm to 1 m. Up close
  you get the proximity effect, up to +7 dB of low end. Further back the floor bounce combs the sound,
  the top softens, and on open backs the room comes in.
- **Cone.** A paper cone that runs out of travel: what the lows and mids can't do comes back as a papery rasp. Quiet playing
  passes almost untouched; the harder you hit it, the more it tears.
- **Two Amps.** Amp B has its own Voice, Gain and Cab; every other knob is shared. **Width** moves the two apart. Two amps playing
  the same guitar still sound like one, so past Width 50 amp B's mids and highs also arrive a little later (9 ms at 100), while
  its lows stay in time. Summed to mono, a wide pair loses about 3 dB. **Balance** leans towards A or B.
- **Spread.** With one amp, a late copy of it goes to the other side, as far apart as **Width** says: stereo without the cost of a
  second amp. With Two Amps it sets amp B's delay, in place of the one Width gives it at **Auto**. 5 to 12 ms is tight; 15 to 25 ms
  is more like a second take. The delay wanders by about 5%, a few cents of pitch, so the copy is never quite the same. Lows
  stay in time. In mono the level drops by about 2.5 to 3 dB and some hollowness remains, as with any doubling by delay:
  check it if the track will be heard in mono. The room and the spring hear a single amp without its copy.
- **Room.** Six early reflections a side and a short, dark tail (about half a second) round the cabinets.
- **Vibrato.** Moves the pitch, by up to half a semitone either way at 100, at the same depth whatever the rate. Free (0.5 to 12 Hz)
  or locked to the song. Switched off it adds no delay; switched on it adds up to a few milliseconds at slow rates.
- **Swell.** Hold it: Gain rises to 10, Master to at least 8 and the level into the amp by 6 dB, over Swell Time (at once, or a beat
  to four bars). Let go and it drops back in about a tenth of a second. It is never saved held down.
- **Spring reverb.** Two springs, left and right, for a stereo tail. Each is a feedback loop (34 / 41
  ms, with a slow wobble) around a chain of 40 *stretched* allpass filters. These delay the upper
  frequencies more than the lower ones, so each echo comes back as a chirp. In the first echo, 4 kHz
  arrives about 7 ms after 500 Hz, and every pass round the loop smears it further: the drip. **Dwell**
  pushes the tank's driver harder (big hits splash and compress) and lengthens the decay from 0.7 s to
  4 s. **Rev Tone** is the tail's brightness. **Rev Mix** adds the tail on top of the amp, with the dry
  level easing back a little at high settings. At Rev Mix 0 the spring is switched off.
- **Tremolo.** **Smooth** is a sine. **Opto** is the squarer, lamp-and-light-cell throb, quick to switch
  on and slow to let go. **Harmonic** splits the signal at about 650 Hz and swells the lows and highs in
  opposite phase: the level hardly moves, but the tone swirls. **Trem Sync: Sync** locks the tremolo to
  the song while the MPC plays: full volume on the beat, at 2 bars down to 1/32, including dotted and
  triplet values. **Free** runs from 0.5 to 12 Hz. Trem Depth 0 switches it off.

## Parameters

| # | Name | Range | Default | What it does |
|---|---|---|---|---|
| 0 | Output | −24..+12 dB | −2 | Level after everything (the host nudges parameter 0 on load; it does nothing else) |
| 1 | Input | −12..+18 dB | 0 | Level into the amp |
| 2 | Comp | 0..100 % | 15 | Gentle compression before the preamp |
| 3 | Voice | American / British / Boutique / Tweed / Lead | British | The amp's character |
| 4 | Gain | 0..10 | 6 | Preamp drive |
| 5 | Bright | Off / On | On | Treble boost, strongest at low Gain |
| 6–8 | Bass, Middle, Treble | 0..10 | 4.5, 6, 6 | The tone stack |
| 9 | Chime | 0..10 | 6 | Upper-mid presence and class-A shimmer |
| 10 | Sag | 0..10 | 5 | Supply sag: compression and bloom |
| 11 | Master | 0..10 | 6 | Drive into the power stage |
| 12 | Cab | 1x12 / 2x12 / 4x12 / Direct / 1x10 / 2x12 Alnico | 2x12 | |
| 13 | Mic | Centre..Edge | 30 % | Where the mic points on the cone |
| 14 | Distance | 2..100 cm | 15 cm | How far the mic is from the grille |
| 15 | Dwell | 0..10 | 3 | Spring drive and decay |
| 16 | Rev Tone | 0..10 | 5 | Spring brightness |
| 17 | Rev Mix | 0..100 % | 12 | Spring level |
| 18 | Trem Mode | Smooth / Opto / Harmonic | Smooth | |
| 19 | Trem Depth | 0..100 % | 0 | 0 = off |
| 20 | Trem Sync | Free / Sync | Sync | |
| 21 | Trem Rate | 0.5..12 Hz, or 2 bars..1/32 | 1/8 | One control; the display follows Trem Sync |
| 22 | Gate | Off, 1..100 % | Off | Quiets hum and hiss between notes |
| 23 | Boost | Off / On | Off | The pedal's switch |
| 24 | Boost Type | Clean / Screamer / Treble | Screamer | |
| 25 | Boost Drive | 0..10 | 4 | Its dirt |
| 26 | Boost Tone | 0..10 | 5 | Its brightness; 5 leaves it alone |
| 27 | Boost Level | −12..+18 dB | +3 | How hard it hits the amp |
| 28 | Two Amps | Off / On | Off | A second amp |
| 29–31 | Voice B, Gain B, Cab B | as Voice, Gain, Cab | American, 4, 1x12 | The second amp's own settings |
| 32 | Width | 0..100 % | 80 | How far apart the two stand |
| 33 | Balance | A..B | Equal | |
| 34 | Room | 0..100 % | 0 | The space round the cabinets |
| 35 | Cone | 0..100 % | 0 | Speaker breakup |
| 36 | Vibrato | 0..100 % | 0 | Pitch movement, 0 = off |
| 37 | Vib Sync | Free / Sync | Free | |
| 38 | Vib Rate | as Trem Rate | 5 Hz | |
| 39 | Swell | hold | – | Everything up while held |
| 40 | Swell Time | Instant..4 Bars | 1 Bar | How long the way up takes |
| 41 | Glow | display | – | Lights the valves in the picture |
| 42 | Spread | Off / Auto, 0.1..25 ms | Off / Auto | How late the second side is |

## The panel

The standard Groundswell layout: rows of four, one row for each set of Q-Links. The valves in the picture light up as the
power stage works harder.

- **AMP**: Voice, Gain, Master, Sag | Bass, Middle, Treble, Chime | Boost, Swell, Swell Time, Output
- **FRONT**: Input, Comp, Gate, Bright | Boost Type, Boost Drive, Boost Tone, Boost Level
- **SPEAKERS**: Cab, Mic, Distance, Cone | Two Amps, Voice B, Gain B, Cab B | Width, Balance, Room, Spread
- **FX**: Dwell, Rev Tone, Rev Mix | Trem Depth, Trem Rate, Trem Mode, Trem Sync | Vibrato, Vib Rate, Vib Sync

The pictures are cut from `art/plate-src.webp` by `art/make_art.py` (run it with a Python that has Pillow, then build).

## Programs

Written in `bank.txt` and levelled by `tools/bank.py` on a plucked phrase, then trimmed on a riff with soft and hard playing, so
that changing program does not jump much. They were measured, not chosen by ear: trust yours.

<!-- bank -->
| Program | What it does |
|---|---|
| Edge of Breakup | British voice, 2x12: glassy when you pick lightly, crunchy when you dig in |
| CLEAN Clean Tremolo | A deep, smooth tremolo on eighth notes, locked to the song |
| CLEAN Jazz Warm | Round and dark, the mic towards the edge of the cone |
| CLEAN Sparkle Arps | Chime and a bright spring for ringing arpeggios |
| CLEAN Morning Glass | Clear and bell-like, a little air round it |
| CLEAN Studio Stereo | Two clean amps side by side: wide from one guitar |
| CLEAN Ballad Wash | Soft edges and a long spring |
| CLEAN Small Hours | A little amp, late at night, turned down |
| CLEAN Vibrato King | Real pitch vibrato, slow and sweet |
| CLEAN Country Snap | Squeezed and bright: every pick stroke jumps out |
| EDGE Harmonic Swirl | The tremolo that swaps lows and highs, on quarter notes |
| EDGE Chime Jangle | The jangle: bright strings that bite when strummed |
| EDGE Tweed Whisper | Cleans up when you play softly, growls when you don't |
| EDGE Touch Sensitive | Lots of sag and no compressor: all in the fingers |
| EDGE Pushed Glass | A clean amp pushed just past its limit by a clean boost |
| EDGE Two Small Amps | Two little amps across the room from each other |
| EDGE Porch Blues | Warm, woody and a little worn |
| EDGE Opto Throb | A breaking-up amp pulsing on eighth notes |
| CRUNCH Boutique Push | Fat breakup that still cleans up when you play softly |
| CRUNCH Top Boost | Bright British crunch for chords |
| CRUNCH Tweed Cranked | A small amp with everything up: it sags, spits and blooms |
| CRUNCH Green Stack | A Screamer into a British amp and a 4x12 |
| CRUNCH Power Chords | Tight and punchy |
| CRUNCH Wall Of Two | A different amp on each side: double-tracked width from one take |
| CRUNCH Garage Radio | A tiny speaker giving everything it has |
| CRUNCH Treble Rasp | A treble booster into a fat amp: vintage British rock |
| CRUNCH Sagging Riff | The supply gives way under every hit |
| LEAD Singing Sustain | Smooth and long: hold a note and it stays |
| LEAD Glass Cutter | Bright and vocal, cuts through a full mix |
| LEAD Creamy Neck | The top rolled off: thick and flute-like |
| LEAD Blues Solo | A hot little amp, a pedal and some spring |
| LEAD Arena Twins | Two amps, a big room, one solo |
| LEAD Swell To Scream | Hold Swell: from edge to full howl over a bar, and straight back |
| LEAD Violin Tone | Bowed more than picked, with a slow shake |
| FUNK Funk Glass | Made to follow Fathom's wah: even strokes, no breakup |
| FUNK Tight Chops | Short, dry and snappy |
| FUNK Stereo Chank | Muted sixteenths bouncing between two amps |
| FUNK Dirty Strut | The same part with dirt under the nails |
| FUNK Sixteenth Gate | Hold a chord and the tremolo plays the rhythm |
| SURF Surf Spring | Drip on every pick |
| SURF Big Wave | The whole tank, soaking wet |
| SURF Spy Theme | Low strings, tremolo and trouble |
| SURF Bent Shore | Seasick vibrato and a splashing spring |
| AMB Slow Tide | Wide, far away and always moving |
| AMB Empty Hall | The mic at the far end of the room |
| AMB Breathing Chords | Chords that swell and fade in half notes |
| AMB Warped Tape | An old recording drifting in and out of tune |
| BASS Round Bottom | Deep and even, a clean bass amp |
| BASS Old Tube Bass | Warm valve hair round every note |
| BASS Pick Grind | Rock bass with a growl on top |
| BASS Torn Cone | The speaker itself is breaking up |
| KEYS Suitcase Tremolo | For electric piano: soft drive, wide and pulsing |
| KEYS Dirty Organ | Overdriven, with a fast shimmer |
| KEYS Synth Reamp | Puts a flat synth into a real room, in stereo |
| WIDE Glass Double | A clean part played twice, one on each side |
| WIDE Chime Sides | Ringing chords that open out, tight enough for rhythm |
| WIDE Edge Twice | Edge of breakup, doubled: play softly and it stays clean |
| WIDE Double Track | Crunch rhythm, like two takes panned hard |
| WIDE Loose Solo | A singing lead with a second player just behind |
| WIDE Four Walls | Two different amps and two takes: the widest one here |
<!-- /bank -->

## With Fathom

Fathom goes first, then Breakwater. Start from **Funk Glass**, or any program, and:

- Put Fathom's **Drive** low: Breakwater's preamp adds the grit, and it reacts to the wah's peaks.
- If the wah's peaks break the amp up too much, lower **Gain** or **Input**, or raise **Comp**.
- Fathom's stereo (Parallel, Spread) folds to mono in the amp; see "One guitar in" above.

## Tips

- **Set Input first.** On Edge of Breakup, raise Input until your hardest strums just crunch and your
  light ones stay clean. Then shape the sound with Gain.
- **Playing live**, put Gate at 35 to 45, set Boost up as your solo sound, and keep a finger near its switch.
- **For width from one take**, turn Spread to about 15 ms with Width at 100; or use Two Amps and pick two voices that differ (Lead and British, say), Width 100, and a different cab each.
- **Boost into a clean amp** is a pedal sound; into a loud one it mostly adds sustain.
- **Bright** is mostly for low Gain settings: with Gain above 7 it does almost nothing.
- **Middle** is the most interactive knob. Turning it down scoops the mids and also changes what Bass and
  Treble do. If Bass seems to do little, raise Middle.
- **Mic and Distance** are the quickest way to brighten or darken a sound without touching the amp.
- **Sag** is felt more than heard: it changes how notes swell after you pick. Try it with Master at 7 or
  more.
- A synced tremolo locks to the bar only while the MPC plays; stopped, it runs at the tempo's rate.

## What's not modelled

- The preamp and power stage are shaped curves, not circuit simulations: no grid current, no blocking
  distortion, no coupling-cap bias shift beyond what the DC blockers do, no output transformer and no
  speaker impedance pulling on the power stage. Sag follows the output level, not a model of a supply.
- The cabinets are filter sets, not impulse responses: no cone break-up detail, no room. Choose Direct to
  use your own impulse response after Breakwater.
- Amp B shares the tone stack's knobs, Master, Sag, Mic and Distance with amp A.
- The Tweed and Lead voices, like the others, are characters of their own and not copies of a particular amp.
- The spring models the low "chirp" region only (up to about 4.3 kHz). There is no separate high-
  frequency splash path, and the springs don't rattle when the amp is bumped.
- No hum or hiss of its own.
- No tuner, and it can't load your own impulse responses: a plugin has no file browser on the MPC.
- Latency: 23 samples (0.5 ms at 44.1 kHz), from the oversampling filters, whatever is switched on except Vibrato. It is reported to the host.

## On the MPC Sample (Knob FX)

From 1.1, Breakwater runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Breakwater** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Gain | Treble | Reverb |
| **SHIFT held** | Voice | Cab | Tremolo |

Gain sets how far into breakup it goes, Treble shapes the top, and Reverb sets the spring's level.
On SHIFT, Voice picks one of the five amps, Cab picks the cabinet (or Direct), and Tremolo
sets its depth (0 is off; the rate stays synced at 1/8). Everything else stays at the first program,
Edge of Breakup: Input 0 dB, Comp 15%, Bright on, Bass 4.5, Middle 6, Chime 6, Sag 5, Master 6.

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## CPU

On a desktop, per instance: the amp and cab 0.23% of one core; Gain above 7 or Tweed about 0.38%; Lead 0.5%; the spring adds
0.17%, the Boost 0.09%, Room 0.03%, and the Gate, Cone and Vibrato next to nothing. **Two Amps doubles the amp.** The heaviest
program (Arena Twins) takes about 1.1%, and two Leads with everything on 1.3%. An MPC is roughly 10 to 20 times slower, so
expect 2 to 5% of one core for a plain amp, and 10 to 25% for the heaviest: fine on a Live III or XL, worth watching on an older
32-bit MPC. This has not been measured on hardware. What is off costs nothing. Per-sample work uses only rational shapers (no
exp, log or tanh), and coefficients are recomputed per block, only when a knob has moved.

## Tests

`tests/listentest.cpp` renders a synthetic plucked guitar (Karplus-Strong) and test tones through the
plugin, and checks:
- the eight programs from 1.1 still hold the same values, with everything new off;
- soft playing stays clean in those eight (worst: 1.2% distortion at −32 dBFS), while hard playing
  breaks up (Edge of Breakup: 23% at −8 dBFS);
- distortion rises with Gain, and even harmonics appear;
- the tone stack's knobs have real ranges and interact;
- Bright fades out with Gain, and Chime lifts the upper mids;
- the cabs differ from one another, and none of them fizz;
- Mic and Distance do what they say;
- the synced tremolo lands within 1 ms of the beat (started off the grid, with varying block sizes),
  dotted and long divisions have the right period, and the harmonic mode swaps lows and highs;
- Sag and Comp squeeze hard playing;
- the spring's decay, stereo and chirp;
- the programs' levels, and that nothing clips;
- 48 and 96 kHz;
- the Gate (the note rings on, the hum behind it drops 30 dB), each Boost type's tone, Tweed's and Lead's breakup, and nothing
  off-key above -47 dB at Gain 10 in any voice;
- Spread's width, drift and mono fold, with one amp and two;
- the two amps' width and how they fold to mono, Room, Cone, the Vibrato's depth in cents, Swell's rise and return;
- that no switch clicks when it is flipped while a note plays;
- the whole bank's levels on one riff;
- CPU.

It also writes the demo, `build/breakwater-demo.wav`: 19 programs, each on a riff that suits it, at 96 BPM, then the
funk riff through Fathom's own build (Classic Quack) into Funk Glass.

```
cd plugins/Breakwater
mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/listentest.cpp -o tests/build/listentest
tests/build/listentest
```

## On the computer

```
python3 tools/build.py plugins/Breakwater --target desktop
cp -R plugins/Breakwater/build/desktop/Breakwater.vst ~/Library/Audio/Plug-Ins/VST/
```

After a rebuild, quit FL Studio completely before trying the new version: a running host keeps the old
binary loaded.

## Credits and licence

MIT. Everything is written from scratch for this plugin:

- **Tone stack**: the transfer function of the classic passive bass/middle/treble circuit, from D. T. Yeh
  and J. O. Smith's paper on discretising the guitar amp tone stack, Proc. DAFx-06 (Montreal, 2006),
  discretised with the bilinear transform as the paper describes. The three voices use three well-known
  sets of component values for that circuit.
- **Spring reverb**: the stretched-allpass dispersion structure follows V. Välimäki, J. Parker and
  J. S. Abel, "Parametric spring reverberation effect", JAES 58(7/8), 2010. Only the structure is used; the
  code and tuning are original.
- **Oversampling**: a Kaiser-windowed halfband FIR, the textbook design.
- **Biquads**: the SDK's RBJ "Audio EQ Cookbook" filters (MIT).
