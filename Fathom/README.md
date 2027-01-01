# Fathom

A filter that breathes with the music. Fathom started as an auto-wah for guitar that doesn't just quack on each
pick stroke: a slow envelope follower opens the filter as you dig in and lets it sink back as you ease off, the
way a player might rock a wah pedal slowly with the song. It grew into two filters moved by three sources, so
it also covers tempo-synced wobbles, vowel sounds, random steps and slow sweeps.

Insert effect, stereo in / stereo out. Groundswell, MIT licence.

## New in 1.8

- **51 programs** (there were 33), in groups. The 33 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## New in 1.7

- **Warble**: the slow, uneven pitch waver of worn tape, on the whole sound. Off by default, and used in Night Warble and
  Smoke Rings.

## New in 1.6

- **Wah Voice**: Vintage, Modern and Bass pedals beside Fathom's own open-ended wah (the default, unchanged).
- **Four LFO shapes that move like a foot**: Foot, Toe-Toe, Off-Beat and Funk.
- **Nine programs**: Cry, Yow, Lead Lift, Wacka, Half-Time Rock, Strut, Long Climb, and two gentle warbles, Night Warble
  and Smoke Rings.
- Changing a filter's type, the wah voice or the routing while sound plays no longer clicks: the filtered sound dips for
  a few milliseconds.

## New in 1.5

- **Push**: a button that swings the wah pedal to its toe while your finger is on it, and lets it back when you lift.
- **The standard layout**: four pages instead of six, a row of four controls for each set of four Q-Links, and every
  control in one place. The live curves are in the panel at the side.
- **Programs** are grouped by what they do and closer to each other, and to the dry sound, in level. Only their Output
  changed. New: Push to Open. Songs saved with earlier versions load with every setting as it was.

## How it works

```
in ─┬──────────────────────────────────────────────────────────────────┐ dry
    └─► Drive ─► Filter A ─► Filter B (Series) ──────► soft knee ─► Mix ┴─► Warble ─► Output ─► out
                 └──────── Filter B (Parallel: A and B side by side) ─┘
```

Three sources move the two filters. All of them listen to the dry input and work the same on both channels:

- **Follower**: how loud you're playing (RMS, in dB) with its own attack and release. Slow settings make the
  filter breathe; fast settings give the classic auto-wah.
- **LFO A and LFO B**: eleven shapes each. They run free in Hz or lock to the MPC's tempo and bar line, so a
  synced LFO has the filter closed on the downbeat. LFO A moves filter A, and LFO B moves filter B. With LFO B
  set to **Link A** (the default), B simply follows LFO A. Set it to **Own** to give B its own shape and rhythm.
  **Fol>LFO** lets the follower set both LFOs' depth: with a positive value, the harder you play, the more the
  filters move.
- **Envelope**: fires on each new note (a transient detector), rises and decays. With a short **Env Swell**
  it snaps open: the quack. With a long one (a few hundred ms) the filter swells open after each note and sinks
  back, like a foot rocking the pedal for you.
- **Pedal**: not a source that moves by itself. It is a manual wah pedal for a Q-Link or for automation:
  0% is the heel and changes nothing; **Pedal>A** and **Pedal>B** set how far the toe opens each filter.
  Hold **Push** and the pedal is at its toe until you let go. It travels at the speed Breathe sets, both ways.

Each filter's cutoff, in octaves, is `Freq + Follower × Fol>X + LFO X × LFO>X + Envelope × Env>X + Pedal × Pedal>X`.

**Fol>Reso** lets the follower move the resonance of both filters too: with a positive value, the harder you
play, the more the filters sing (or howl); with a negative value, they smooth out as you dig in.

In **Parallel**, **A Pan** and **B Pan** place each filter in the stereo field. Even a mono guitar becomes two
moving voices, one on each side. In Series there is only one output, so the pans do nothing and are not
shown.

**Breathe** doesn't move the filters itself. It adds *inertia*: every filter movement glides (5 ms at 0%,
about 600 ms at 100%), so movements swell instead of snapping. It also adds a slow *drift* (a smooth random
wander, up to ±0.8 octave, roughly every 11 seconds), so the filter keeps moving even on a held chord.

**Warble** is separate from the filters: it moves the *pitch* of everything, dry signal included, as a worn tape would. A
slow wave, an irregular drift and a trace of flutter: about ±7 cents at 35 %, ±12 at 50 % and ±35 at 100 %. It works by
moving a short delay, so the track also sits a little late: 1–2 ms on average up to 50 %, about 5 ms at 100 %. At 0 there
is no delay at all.

### Filter types

| Type | Sound |
|---|---|
| Wah | A resonant band-pass with some low end kept underneath, louder at the peak: the shape of a pedal wah. Never fully flat, even at 0% resonance |
| Lowpass | 12 dB/oct, resonant |
| Bandpass | Unity gain at the peak; two in parallel make vowel sounds |
| Highpass | 12 dB/oct, resonant |
| Notch | A moving dip, like a one-stage phaser |
| Vowel | Three formant band-passes, so it talks. Here the frequency picks the vowel: 150 Hz and below is "oo", then "oh", "ah", "eh", up to "ee" at 2.4 kHz, blending in between. The Freq knob and the display show the vowel. Reso sets how sharp the formants are |

### Wah voices

Wah Voice applies to every filter set to Wah, A and B.

| Voice | Heel to toe | The peak | Sound |
|---|---|---|---|
| Fathom | no stops | the same all the way | The wah Fathom always had: the sources can push it anywhere |
| Vintage | 450 Hz to 2.2 kHz | Q 8 at the heel, 2 at the toe | The classic inductor pedal: vocal and sharp at the heel, broad at the toe, little bass |
| Modern | 350 Hz to 2.6 kHz | Q 4 to 3 | Longer travel, smoother and even, a little more body |
| Bass | 180 Hz to 1.5 kHz | about 2.5 | The low end stays while the peak moves over it |

The last three have a pedal's end stops: however far the sources push, the filter waits at the heel or the toe. Freq is
where the pedal rests, and Reso scales the sharpness (60 % is the pedal as built).

### Foot shapes

All start at the heel on the downbeat. **Foot** rocks once per cycle and rests at each end. The other three are rhythms of
eight steps, meant for a rate of 1 bar (steps are eighth notes) or 1/2 (sixteenths): **Toe-Toe** is heel, toe, toe, back;
**Off-Beat** pushes on the "and" of 2 and on 4; **Funk** is busy. The foot arrives on the beat. Keep Breathe low, or it
smooths the rhythm away.

## Parameters

| # | Name | Range | Default | What it does |
|---|---|---|---|---|
| 0 | Output | −24..+12 dB | 0 | Level after everything |
| 1 | Mix | 0..100 % | 100 | Dry ↔ filtered |
| 2 | Drive | 0..100 % | 15 | Soft saturation before the filters: grit, and it evens out dynamics |
| 3 | Breathe | 0..100 % | 40 | Inertia and slow drift on the filter movement |
| 4 | A Type | Wah / Lowpass / Bandpass / Highpass / Notch / Vowel | Wah | |
| 5 | A Freq | 60 Hz..8 kHz | 380 Hz | Filter A's resting cutoff; the sources push it up and down from here |
| 6 | A Reso | 0..100 % | 60 | |
| 7 | Routing | Series / Parallel | Series | Series: A then B. Parallel: A and B side by side |
| 8 | B Type | Off / Wah / Lowpass / Bandpass / Highpass / Notch / Vowel | Off | |
| 9 | B Freq | 60 Hz..12 kHz | 1.5 kHz | |
| 10 | B Reso | 0..100 % | 40 | |
| 11 | Fol Attack | 1..1000 ms | 150 | How quickly the follower rises as you play louder |
| 12 | Fol Release | 10..5000 ms | 1500 | How slowly it sinks back when you play softer |
| 13 | Fol Gain | −12..+36 dB | +12 | Input gain into the follower. Raise it for quiet sources, lower it for hot drum buses |
| 14 | Fol>LFO | −100..+100 % | +60 | +: louder playing means a deeper LFO. −: quieter playing means a deeper LFO. 0: fixed depth |
| 15 | LFO A Shape | Sine / Triangle / Ramp Up / Ramp Down / Square / Steps / Drift / Foot / Toe-Toe / Off-Beat / Funk | Sine | Steps = sample & hold, Drift = smooth random, the last four: see Foot shapes |
| 16 | LFO A Sync | Free / Sync | Sync | |
| 17 | LFO A Rate | 0.02..20 Hz, or 8 bars..1/32 | 2 bars | One control; the display follows LFO Sync |
| 18 | Spread | 0..180° | 20 | Puts the right channel's LFO and drift out of phase with the left, for stereo movement |
| 19 | Env Sens | 0..100 % | 50 | How easily a new note fires the envelope |
| 20 | Env Decay | 20..3000 ms | 300 | How long the envelope takes to fall back |
| 21–23 | Fol>A, LFO>A, Env>A | −4..+4 oct | +2.5, +0.6, 0 | How far each source moves filter A. Negative values move it down |
| 24–26 | Fol>B, LFO>B, Env>B | −4..+4 oct | 0, 0, 0 | The same for filter B |
| 27–28 | A Cutoff, B Cutoff | 20 Hz..20 kHz | — | Meters: where each filter is right now. The plugin writes them (at most ~33 times a second); they aren't saved or automatable |
| 29 | A Pan | L 100..C..R 100 | C | Parallel only. A balance that folds the far side in, so a mono source keeps its level |
| 30 | B Pan | L 100..C..R 100 | C | Parallel only |
| 31 | LFO B | Link A / Own | Link A | Link A: filter B follows LFO A. Own: LFO B's own settings below |
| 32–34 | LFO B Shape, Sync, Rate | as LFO A | Sine, Sync, 1 bar | |
| 35 | Env Swell | 1 ms..2 s | 1.5 ms | How long the envelope takes to rise after a note. Short: a snap (the quack). Long: a swell that eases in and out |
| 36 | Fol>Reso | −100..+100 % | 0 | +: playing harder raises both filters' resonance. −: lowers it |
| 37 | Pedal | 0..100 % | 0 | A manual wah pedal: 0 is the heel and changes nothing. Put it on a Q-Link |
| 38–39 | Pedal>A, Pedal>B | −4..+4 oct | +2.5, +2.5 | How far the Pedal's toe moves each filter |
| 40 | Push | off / on | off | The pedal at its toe while held. Automatable, but not saved: a song never loads with it down |
| 41 | Wah Voice | Fathom / Vintage / Modern / Bass | Fathom | Which pedal a Wah filter is |
| 42 | Warble | 0..100 % | 0 | Pitch waver of worn tape on the whole sound |

## The panel

| Page | Row | Controls |
|---|---|---|
| FILTER A | Filter A | A Type, A Freq, A Reso, A Pan (in Parallel) |
| | What moves filter A | Fol>A, LFO>A, Env>A, Pedal>A |
| | Play | Pedal, Push, Breathe, Mix |
| FILTER B | Filter B | B Type, B Freq, B Reso, B Pan (in Parallel) |
| | What moves filter B | Fol>B, LFO>B, Env>B, Pedal>B |
| | Both filters | Routing, Wah Voice, Drive, Output |
| MOTION | Follower | Fol Attack, Fol Release, Fol Gain, Fol>Reso |
| | Envelope | Env Sens, Env Swell, Env Decay |
| | Tape | Warble |
| LFO | LFO A | LFO A Shape, LFO A Sync, LFO A Rate |
| | LFO B | LFO B, and with it on Own: LFO B Shape, LFO B Sync, LFO B Rate |
| | Both LFOs | Spread, Fol>LFO |

The panel at the side draws both filters' response curves live, on every page: cyan for A, violet for B (hidden while
it is Off). You see the filter breathe.

`ui.json` describes the pages (the SDK's banks layout, `docs/ui-banks.md`). `art/make_art.py` cuts the pictures in
`assets/` from `art/background-src.webp`. After changing the art:

```
/usr/bin/python3 plugins/Fathom/art/make_art.py
python3 tools/build.py plugins/Fathom
```

## On the computer

```
python3 tools/build.py plugins/Fathom --target desktop
cp -R plugins/Fathom/build/desktop/Fathom.vst ~/Library/Audio/Plug-Ins/VST/
```

The result is a VST2 for FL Studio, Reaper and similar hosts, with the same DSP and the same panel as on the MPC.
FL Studio doesn't search the user VST folder by default: see Undertow's README, "On the computer". After a
rebuild, quit FL completely before trying the new version; a running host keeps the old binary loaded.

## Presets

51 programs, grouped by the word in front of the name: WAH, VOWEL, BASS, BEAT, SWEEP and PHASE. The first has no group: it is what a new Fathom starts with.
They are written in `bank.txt`.

<!-- bank -->
| Program | What it does |
|---|---|
| Breathing Wah | The original idea. A slow follower (150 ms up, 1.5 s down) opens a wah as you dig in. A 2-bar LFO sways underneath, and it moves more the harder you play |
| WAH Classic Quack | A fast transient envelope: the usual funk auto-wah, for comparison |
| WAH Cry | Each note opens a Vintage wah and closes it again: "wah" |
| WAH Yow | Each note starts bright and closes slowly: "yow" |
| WAH Foot Rock | Each note swells the wah open over about 350 ms, and it rocks back over about a second: the pedal, without the foot |
| WAH Howl | A driven wah whose resonance climbs with your playing (Fol>Reso +70%): it sings when you dig in |
| WAH Parked Wah | The wah left half-open with high resonance: a honky, nasal lead tone. Only a little slow drift moves it |
| WAH Hand Wah | A plain wah that moves only with the Pedal (set to 40%). Put Pedal on a Q-Link and play it by hand |
| WAH Lead Lift | A Vintage wah parked in the middle. Hold Push to lean into the big notes |
| WAH Wacka | Heel on the beat, toe on the "and": muted funk strumming |
| WAH Half-Time Rock | One slow rock every half bar, a little deeper as you play harder |
| WAH Smoky Room | A driven wah into a gentle lowpass, slow drifting LFO, lots of Breathe |
| WAH Night Warble | A shallow, quick (about 4.5 Hz) waver on a dark tone with some dry left in and a little tape Warble. Play softly for less |
| WAH Smoke Rings | The slow one: a Vintage wah rocked gently once a bar, dark and hazy, on a more worn tape |
| WAH Clav Snap | Very short and sharp: clavs and muted guitar |
| WAH Backwards Quack | Each note dips the wah and lets it back up |
| WAH Lazy Foot | One slow rock of the pedal per bar |
| WAH Off-Beat Chank | The pedal opens between the beats: for chords and skanks |
| VOWEL Ping-Pong Talk | Two band-passes panned hard left and right, moving against each other at 1/4 and dotted 1/8 |
| VOWEL Vowel Talk | Two band-passes in parallel at vowel frequencies, moving in opposite directions on a drifting LFO |
| VOWEL Talk Box | The Vowel filter on the follower: soft playing says "oo", digging in opens it to "ah" and "ee", with a short swell on each note and a little more resonance when you play hard |
| VOWEL Babble | The Vowel filter jumping to a random vowel every 1/8 note |
| VOWEL Oh To Ee | One slow vowel change a bar |
| VOWEL Robot Choir | Two vowels by turns, opposite on each side |
| VOWEL Startled | Every note says "wow" |
| BASS Strut | The Bass voice on the Toe-Toe rhythm |
| BASS Funk Bass | A quick, low lowpass envelope for bass |
| BASS Deep Squelch | A resonant low-pass snapping open on every note |
| BASS Slow Growl | A bass wah turning over once a bar, lows kept |
| BASS Half Wobble | Triplet wobble |
| BEAT Tempo Wobble | Resonant lowpass on a 1/8-note sine, with some drive |
| BEAT Filter Pump | A lowpass that snaps shut on every beat and opens through it, like sidechain pumping. Made for drum loops |
| BEAT Chop | A lowpass jumping open and shut every 1/16: stuttering pads and chords |
| BEAT Random Steps | A band-pass jumping to a new random spot every 1/16 note |
| BEAT Push to Open | A dark lowpass that opens four octaves while you hold Push. Tap it in time, or hold it into a chorus |
| BEAT Ramp Chop | Opens with a snap on every eighth note and closes |
| BEAT Thin Stutter | The lows drop out on every other eighth |
| BEAT Two Speed Steps | Two random filters, one each side, at different speeds |
| SWEEP Slow Tide | Lowpass, an 8-bar sine, heavy Breathe, wide stereo spread |
| SWEEP Long Climb | Heel to toe over 4 bars, then back to the heel: for builds |
| SWEEP Duck & Glow | Playing hard turns the tone darker, and easing off lets it brighten again. Lovely on arpeggios left to ring |
| SWEEP Bloom | A reverse wah: each pick snaps a lowpass shut, and it opens again as the note rings |
| SWEEP Deep Water | Two dark lowpasses in series, drifting slowly with Breathe at maximum and wide stereo: the amp is underwater |
| SWEEP Four Bar Opening | Opens over four bars, then starts again: builds |
| SWEEP Low Tide Out | The bottom drains away over four bars |
| SWEEP Crossing Currents | A low-pass and a high-pass swing opposite ways, left and right |
| PHASE Notch Sweep | A 1-bar triangle sweeping a notch; phaser-like |
| PHASE Wide Phase | Two notches panned apart, each on its own slow, unsynced LFO, so the stereo phasing never repeats |
| PHASE Twin Tides | Two wahs in parallel, panned left and right. LFO A runs at 1 bar and LFO B at a dotted half, so the two sides breathe out of step |
| PHASE Slow Comb | Two notches in a row over four bars: a gentle phaser |
| PHASE Touch Notch | Notches that climb as you play harder |
<!-- /bank -->

## Tips

- **For the breathing sound**, raise Fol Attack and Fol Release before reaching for anything else. 100–300 ms
  attack and 1–3 s release is the sweet spot. Then use Fol>A to set how far it opens.
- If the filter is always wide open or never moves, adjust **Fol Gain**: it sets where your playing sits in
  the follower's 36 dB window.
- A negative Fol>A closes the filter as you play harder: a darker, ducking feel.
- For a swell on every note, raise **Env Swell** to 200–500 ms and set Env Decay a little longer than that.
  A negative Env>A with a long decay does the reverse: the pick closes the filter and the note opens it.
- A synced LFO only locks to the bar while the MPC is playing; stopped, it runs free at the tempo's rate.
- Turning **Mix** to about 50% keeps the attack of the dry signal under a moving filter.
- Most wah and vowel programs have Output raised (up to +6 dB) to make up for what the filter takes away. If the track
  going in already peaks near 0 dBFS, turn Output down: otherwise the result can go up to about 2 dB over.
- **Pedal by hand**: Pedal and Push are in the bottom row of FILTER A. With the movers' depths at 0 (as in Hand Wah) it
  is a plain wah pedal under your fingers; with them on, it shifts the whole movement up or down. Breathe
  smooths the Q-Link's steps.
- **Vowel** responds best to bright, harmonically rich sounds (a driven guitar, a saw synth). Set Freq to the
  resting vowel and let the follower or the LFO carry it to another.

## What's not here (yet)

- No sidechain: the movers always follow the track's own audio.
- MPC effects get no MIDI, so nothing is triggered by notes; the Envelope listens for attacks instead.
- The vowels are fixed adult-voice averages; there is no gender/size control yet.
- Warble has one knob: no separate speed, and no tape hiss or crackle.
- Automation recorded on **LFO A Shape** or **LFO B Shape** before 1.6 may land on another shape, because the list grew
  (saved songs are fine).
- Automation already recorded on **A Type** or **B Type** before 1.3 may land on a neighbouring type,
  because the menus grew by one (saved projects are fine: they store the type itself).
- The display's curves are drawn at each filter's default resonance: their position is live, but their
  shape doesn't follow the Reso knob, Fol>Reso or Wah Voice. In Series mode it shows A and B separately, not their combined response.

## On the MPC Sample (Knob FX)

From 1.4, Fathom runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Fathom** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Freq | Reso | Mix |
| **SHIFT held** | Type | Follow | LFO Rate |

Freq is the filter's resting point and Reso its peak; Mix blends it with the dry sound. On SHIFT,
Type picks the filter (Wah, Lowpass, Bandpass, Highpass, Notch, Vowel), Follow sets how far your
playing opens it (Fol>A, ±4 oct), and LFO Rate sets how fast the sway moves in note values (LFO>A
stays at +0.6 oct, synced). Everything else stays at the first program, Breathing Wah: filter B off,
Drive 15%, Breathe 40%, the slow follower (150 ms up, 1.5 s down).

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## Tests

`tests/wahtest.cpp` checks the wah voices (where the peak is, how sharp, the end stops), the foot shapes (on the beat, no
jumps), that changing a voice, type or routing does not click, how far Warble moves the pitch, and stability at 44.1, 48 and 96 kHz.

## CPU

Four state-variable filters per sample (two per channel), plus one `tan()` / `exp2()` / `log10()` per filter every 16 samples.
A Vowel filter uses three state-variable filters instead of one.
On a desktop it takes about 0.05% of a core; expect a low single-digit percentage of one core on an MPC.

## Credits and licence

MIT. The filters are the SDK's implementation of Andy Simper's (Cytomic) topology-preserving state-variable
filter, also MIT. Everything else is original.
