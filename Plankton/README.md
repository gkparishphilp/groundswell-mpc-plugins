# Plankton

**A granular texture engine for live input.** A stereo effect for Akai MPC standalone hardware, by Groundswell.

Plankton keeps the last few seconds of the track in a buffer and plays them back as a cloud of tiny grains:
short, softly windowed slices from somewhere back in time, each at its own pitch and direction and in its own
place in the stereo field. Few, short grains stutter and sparkle; many long ones blur into a pad. **Freeze**
stops the buffer recording, so the cloud plays from the moment you caught for as long as you like, and lets go
without a click. **Catch** does the same while you hold it. **Linger** is their release: let go and the caught
cloud stays a while, then gives way to the live one. **Tail** needs no button: when you stop playing, the cloud
keeps playing what you just played and fades out over the time you set. **Drift** keeps a frozen cloud wandering, so it never
sits still. **Feedback** writes the cloud back into the buffer for textures that grow and smear, and **Smear**
melts the grains into a wash. With **Sync** on, grains land on the song's grid for rhythmic stutters instead of
free clouds.

**New in 1.3:** **Answer** waits until you finish a phrase and plays it back as grains, on the beat or the bar. **Scale** keeps
chords, pitches and the glow in your key, and **Prog** moves them through a progression. **Glow Ring** and **Glow Hold** turn
the glow into riffs. **Glide** slides the whole cloud. 35 programs. All of it starts switched off, and songs made with 1.2
sound exactly the same. Most of these ideas come from Tidepools.

**New in 1.2:** **Scan** (granular time-stretch), **Chords**, **Hits** (bursts thrown off by what you play), **Shuffle**
(beat slices), **Glow** (a filter on every grain), **Bloom** (a button to hold), a **Clean** quality for grains pitched
up, 24 programs, and the standard layout with a glowing swarm. All of it starts switched off: songs made with 1.1 sound
exactly the same, and four of the old programs are 1 to 2 dB louder.

## Install

1. Copy the folder `Groundswell - VST - Plankton` (in `build/` after building) into a folder named
   `VST2 Plugins` on a drive the MPC can see. The internal drive is the safest choice.
2. The MPC needs **MPC OS 3.10.1 or later**.
3. Turn on **Preferences → Enhancements (Beta) → Enable Enhancements** and **External Plugin Support**.
4. Restart the MPC. Plankton appears under **External Plugins** in the effect browser. Put it on a track or
   program insert, or on a return with Mix at 100 %.

## How it works

```
in ─┬──────────────────────────────────────────────────────────────────────────── dry ──┐
    │                                                                                    │
    └─► (+ Feedback × the cloud, DC-blocked, level-guarded) ─► soft ceiling ─►            │
        RING BUFFER (stereo, ~22–24 s; Freeze / Catch stop it recording)                 │
          │                                                                              │
          ├─► SCHEDULER: Density grains per second (±20 % timing jitter), or one grain   │
          │   per Division on the song's grid when Sync is on                            │
          │                                                                              │
          └─► up to 48 GRAINS. Each one, at birth:                                       │
                where:  Position + Spray × random + Drift back from now                  │
                pitch:  Pitch + Scatter × random (Free / Oct / 5th / Scale) + Drift      │
                        reversed with probability Reverse                                │
                window: Shape (smooth Hann → flat top → struck)                          │
                stereo: Spread (narrowed and panned at random)                           │
              read with 4-point Hermite interpolation                                    │
                │                                                                        │
                └─► level normalised to the overlap ─► SMEAR (6 allpasses per side) ─►    │
                    TONE (low-pass left of centre, high-pass right) ──────── wet ────────┴─► Mix ─► Output ─► ceiling
```

- **Position** is the delay at a grain's centre. At 500 ms a forward grain at normal pitch plays exactly what
  happened 500 ms ago (tested to the sample). A pitched grain reads faster or slower, but its centre is still
  Position back, so changing Pitch doesn't move the cloud in time. Spray and Drift only ever push grains
  further back, so Position is always the freshest the cloud gets (the minimum is about 8 ms).
- **Freeze without clicks.** The buffer's write head is a seam: the newest sample sits next to the oldest. When
  you freeze, the 8 ms either side of the seam fade to silence, so a grain that reaches it dips quietly instead
  of jumping. Grains already sounding that would run through the seam stop inside that silent stretch. On
  release, recording comes back with an 8 ms fade-in, and frozen grains never read the oldest 0.6 s (the part
  the recorder overwrites first), so nothing is overwritten under a grain that is playing.
- **Tail** follows the input level. The input counts as playing while it is within 20 dB of its recent peak
  and above -55 dBFS. When it goes quiet, the live grains keep reading the last thing you played until they run
  past it (Position back). Then Tail grains take over: each one picks the loudest of four random spots inside
  that last event (from where it got loud to where it got quiet, at most its last second), using a loudness
  map of the buffer, so the tail is a cloud of the body of the note, not its fading end. Each new grain starts
  a little quieter, reaching -60 dB after Tail. Below that no grain starts, so the cloud ends in true silence.
  Play again and the grains move to the new sound at full level. On drums the gaps between hits fill with the
  last hit. Tail doesn't apply while frozen (Freeze already holds the cloud).
- **Linger** is a release for Freeze and Catch. When you let go, each new grain comes from the caught moment
  with a chance that starts at 100 % and falls to 0 over the Linger time, along a raised-cosine curve: it stays
  near 100 % for a while, then drops smoothly. Every other new grain comes from the live buffer. So the caught
  cloud gives way to the live one grain by grain, with no fade dip in between (the level holds within 1 dB
  in the test). Meanwhile the recorder is running again and overwrites the caught moment from its oldest end.
  Each lingering grain stays clear of that, and when nothing of the moment is left at the depth a grain wants,
  that grain comes from the live buffer instead. Freeze or Catch again during a linger and the new catch
  replaces it.
- **Level.** The cloud is scaled by the expected overlap (Density × Size, weighted by the window's power), so
  sparse grains play at about input level and dense clouds don't pile up.
- **Feedback** sums the cloud (after Smear and Tone) back into what is recorded. A DC blocker and a soft ceiling
  on the recorded signal keep it in range, and a guard eases the feedback off when the cloud's peaks pass about
  -7 dBFS. At 100 % with an octave shimmer it builds into a dense, rising wash that holds its level, and
  dies away once the input stops. Feedback does nothing while frozen, because nothing is being recorded.
- **Sync** fires a grain on every Division of the song position, on the nearest sample, whatever the block
  size. While the transport is stopped, it runs free at the song tempo. Drift's wander follows the song
  position too, so a loop drifts the same way every time round.

## New in 1.4

- **67 programs** (there were 35), in groups. The 35 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## New in 1.3

- **Answer** (Now, Beat, Bar) turns the cloud into a conversation. It is silent while you play. Once you have been quiet for
  **Gap**, it plays the phrase back in order as grains, starting at once, on the next beat or on the next bar. **Repeats** sets how
  much is left each time round (0 is one reply); on Beat and Bar the repeats stay in time too. **Trade** ducks the reply when
  you play again. **Listen** is how readily it decides you have stopped: turn it up for pads, strings and long releases. A
  phrase lasts at most 6 s (1.2 s with Listen at 100 %), and a note that never stops is answered at that point. Even with
  Repeats at 100 % the reply ends after about 20 s, when the phrase would be recorded over. Position and Tail don't apply. **Shuffle**
  (with Sync) rearranges the phrase, and **Scan** changes its speed: -100 % with Reverse at 100 % plays it backwards.
- **Scale and Key** listen for the note you play and transpose it by steps of the scale. A triad is then major or minor
  as the key has it, and Pitch +4 is the third that belongs there. Pitch, Scatter, Chord, Bloom Rise and Glide all follow. It hears
  **single notes**: on a chord it picks one note or none, and a sound without a note (drums) is treated as the key note. The KEY page shows
  what it hears. Scatter up to 1 st stays a free detune.
- **Prog** moves the cloud through a progression, one step per **Prog Length**, in time with the song. With Scale off it counts from the
  note you play, as if that were the 1 of a major key.
- **Glow Ring** makes the glow filters ring like struck glass, and **Glow Hold** gives several grains in a row the same one, so a shimmer
  becomes a riff. With a Scale on, every colour is a note of the key.
- **Glide** slides the whole cloud by up to **Glide Depth**: Down and Up go out over one **Glide Time** and back over the next. Mixed
  picks a new interval each time and slides there from the last one.

## New in 1.2

- **Scan** sends a playhead through the sound at its own speed, without changing the pitch. Freeze a chord or a voice and
  crawl through it at 10 %, stand still at 0, or run backwards below 0. It covers **Scan Length** (0.1 to 8 s, or 1/8 to 4
  bars with Sync), then starts again. Live, a Scan Speed below 100 % falls behind the music until it has used up Scan Length,
  then jumps back to now. Long overlapping grains (150 ms and up) and little Spray make the smoothest stretch.
- **Chord** deals each grain a note of a chord above what you play: Octave, 5th, Sus 2, Sus 4, Minor, Major, Minor 7, Major 7,
  Dom 7, Minor 9 or Major 9, over one to three **Octaves**. It transposes the sound as it is, so feed it single notes, or the
  chords pile up. **Order** Up or Down with Sync on is an arpeggio.
- **Hits** listens for the start of a drum hit or a note and throws off a burst of **Hit Grains** over **Hit Length**, each
  replaying the hit: **Scatter** at random, **Bounce** closer and closer like a dropped ball, **Slow** further and further apart.
  They fade by 14 dB. **Hit Sense** sets how small a hit counts. Turn **Cloud** down to 0 to hear only the hits. Frozen, your
  hits play the frozen moment instead.
- **Shuffle** needs Sync. The last bar is cut on the Divisions. At low settings the loop simply runs on, one bar late, with
  the odd slice swapped; at 100 % every slice is drawn from anywhere in the bar, and past half way some repeat in halves or
  quarters. Slices play at full length, so Size, Shape, Spray and Scan don't apply to them. Use Mix 100 %, as the dry sound is
  a bar ahead. Frozen, it becomes a beat repeat of the caught bar. The first bar has nothing to cut up, so it plays grains.
- **Glow** gives every grain its own resonant filter, within an octave and a half of **Glow Tone**, and matches the level of
  what went in. At 100 % a little (15 %) of the plain grain stays.
- **Bloom** (hold) brings in 2.5 times as many extra grains, spreads and smears the cloud, raises Mix towards 75 % and sends up
  to 85 % of the grains to **Bloom Rise** (an octave up by default) over **Bloom Time**. Let go and it settles within a couple
  of seconds.
- **Quality Clean** reads grains pitched up by more than 3 semitones from band-limited copies of the buffer, so nothing folds
  back: a 9 kHz tone two octaves up is gone (-90 dB) instead of landing at -9 dB in the wrong place. Normal is the 1.1 sound.

## Parameters

Ids and order are permanent: projects remember parameters by them.

| # | Name | Range | What it does |
|---|---|---|---|
| 0 | Output | -24 … +6 dB | Level after the mix (the MPC nudges parameter 0 on load: harmless here) |
| 1 | Mix | 0 … 100 % | Dry / cloud, equal power |
| 2 | Freeze | Off / On | Stop recording: the cloud plays from the captured moment. A toggle |
| 3 | Catch | Off / On | The same, held: frozen while Catch is on. On the panel it springs back when you let go |
| 4 | Size | 5 … 500 ms | Grain length |
| 5 | Density | 1 … 200 /s | Grains per second (free mode) |
| 6 | Position | 0 … 3 s | How far back the grains play from |
| 7 | Spray | 0 … 1 s | Random extra distance back, per grain |
| 8 | Pitch | ±24 st | Transposition of every grain |
| 9 | Scatter | 0 … 24 st | Random transposition per grain, up to this far either way |
| 10 | Snap | Free / Oct / 5th / Scale | Scatter free, or snapped to octaves, to fifths and octaves, or to a minor pentatonic scale |
| 11 | Reverse | 0 … 100 % | Chance that a grain plays backwards |
| 12 | Shape | 0 … 100 % | Window: 0 smooth (Hann), 50 flat-topped, 100 struck (sharp attack, decaying) |
| 13 | Spread | 0 … 100 % | Random stereo placement per grain |
| 14 | Drift | 0 … 100 % | Slow wander of position (up to 750 ms further back) and pitch (up to ±1 st) |
| 15 | Drift Rate | 0.05 … 4 Hz | How fast Drift wanders. With Sync on it shows a period from 8 bars to 1/16 |
| 16 | Feedback | 0 … 100 % | The cloud written back into the buffer |
| 17 | Smear | 0 … 100 % | Allpass blur after the grains: crisp to a wash |
| 18 | Tone | Dark 100 … Flat … Thin 100 | Left: low-pass from 18 kHz down to 300 Hz. Right: high-pass from 20 Hz up to 2 kHz |
| 19 | Sync | Off / On | Grains and Drift locked to the song |
| 20 | Division | 1/64 … 2/1 (with triplets and dotted) | One grain per Division when Sync is on |
| 21 | Linger | Off … 10 s | Release for Freeze and Catch: how long the caught cloud stays after you let go, giving way to the live cloud grain by grain |
| 22 | Tail | Off … 10 s | When the input goes quiet, the cloud keeps playing what you just played and fades out, -60 dB after this long |

| 23 | Scan | Off / On | The playhead moves by itself |
| 24 | Scan Speed | -200 … 200 % (25) | 100 as recorded, 0 still, below 0 backwards |
| 25 | Scan Length | 0.1 … 8 s (2) | How much it covers; 1/8 to 4 bars with Sync |
| 26 | Chord | Off, Octave … Major 9 | Deal the grains out across a chord |
| 27 | Order | Rand / Up / Down | Which note comes next |
| 28 | Octaves | 1 / 2 / 3 | How far the chord spreads |
| 29 | Hits | Off / Scatter / Bounce / Slow | A burst of grains from every hit |
| 30 | Hit Grains | 2 … 24 (8) | How many |
| 31 | Hit Length | 50 ms … 2 s (500 ms) | Over how long |
| 32 | Hit Sense | 0 … 100 % (50) | How small a hit counts |
| 33 | Cloud | 0 … 100 % (100) | Level of the ordinary grains and slices |
| 34 | Shuffle | Off … 100 % | Beat slices, swapped this often (needs Sync) |
| 35 | Glow | Off … 100 % | A resonant filter on every grain |
| 36 | Glow Tone | 200 … 6000 Hz (1400) | Around here |
| 37 | Bloom | hold | Thicken, spread and climb. Not saved |
| 38 | Bloom Time | Instant … 4 Bars (1 Bar) | How long it takes |
| 39 | Bloom Rise | ±24 st (+12) | How far it climbs |
| 40 | Quality | Normal / Clean | Clean: no fold-back on grains pitched up |
| 41 | Swarm | display | The swarm on the panel |
| 42 | Answer | Off / Now / Beat / Bar | Wait until you stop, then play the phrase back |
| 43 | Gap | 40 ms … 1.5 s (220 ms) | How long you must be quiet |
| 44 | Repeats | 0 … 100 % (40) | How much is left each time round |
| 45 | Trade | 0 … 100 % (60) | How far the answer ducks while you play |
| 46 | Listen | 0 … 100 % (50) | How readily it decides you have stopped |
| 47 | Key | C … B | The key of the song |
| 48 | Scale | Off, Major, Minor, Dorian, Mixolydian, Phrygian, Harm Minor, Penta Maj, Penta Min | Everything keeps to it |
| 49 | Prog | Off, 1-6-4-5 … 1-4-6-5 | Move through a progression |
| 50 | Prog Length | ½, 1, 2, 4 bars (1) | How long each step lasts |
| 51 | Glow Ring | 0 … 100 % (0) | How long the glow filters ring |
| 52 | Glow Hold | 1 … 12 (1) | How many grains share one colour |
| 53 | Glide | Off / Down / Up / Mixed | The whole cloud slides |
| 54 | Glide Depth | 1 … 24 st (12) | How far |
| 55 | Glide Time | 1/4 … 8 bars (1 bar) | How long each slide takes |
| 56 | Turn | display | Whose turn it is, on the ANSWER page |
| 57 | Heard | display | The note it hears, on the KEY page |

Pitch, Scatter, Reverse, Size, Spread and position are fixed when a grain is born, so moving a knob changes the
grains that follow, not the ones already sounding. That keeps knob moves smooth.

## The panel

The standard Groundswell layout (`docs/ui-banks.md`), written in `ui.json`. The side panel is cut from the plankton painting.
Its swarm lights up with the number of grains sounding, drifts while the cloud is live, and stands still while it is frozen.

| Page | Q-Link banks |
|---|---|
| **CLOUD** | Hold: Catch, Bloom, Freeze, Bloom Time. Grains: Size, Density, Position, Spray. Cloud: Tail, Linger, Smear, Mix |
| **ANSWER** | Answer: Answer, Repeats, Trade, Gap. Listening: Listen |
| **PITCH** | Pitch: Pitch, Scatter, Snap, Reverse. Chord: Chord, Order, Octaves, Bloom Rise. Glide: Glide, Glide Depth, Glide Time |
| **KEY** | Key: Key, Scale, Prog, Prog Length |
| **GLOW** | Glow: Glow, Glow Tone, Glow Ring, Glow Hold. Colour: Tone, Quality |
| **MOVE** | Scan: Scan, Scan Speed, Scan Length, Feedback. Drift: Drift, Drift Rate, Shape, Spread |
| **RHYTHM** | Beat: Sync, Division, Shuffle, Cloud. Hits: Hits, Hit Grains, Hit Length, Hit Sense. Level: Output |

- **Catch** and **Bloom** work while your finger is on them and are never saved as held. They have not been tried on hardware yet.
- **Catch and Linger together** work like an envelope: Catch is the gate and Linger the release.
- `art/make_art.py` cuts the pictures. After changing the artwork, run `/usr/bin/python3 plugins/Plankton/art/make_art.py`,
  then `python3 tools/build.py plugins/Plankton`.

## Programs

67 programs, grouped by the word in front of the name: CLOUD, CHORD, SHIM, PITCH, BEAT, SLICE, GLOW, SCAN, REPLY, HOLD (press Freeze) and RISE (hold Bloom). The first has no group: it is what a new Plankton starts with.
They are written in `bank.txt`.

All programs load with Freeze off (a program with Freeze on would catch silence). Hit Freeze or hold Catch
while something is playing.

<!-- bank -->
| Program | What it does |
|---|---|
| Soft Cloud | 120 ms grains, a little spray and drift, gently smeared: the everyday cloud |
| CLOUD Smear Wash | Long dense grains, full smear and 40 % feedback: a dark wash |
| CLOUD Reverse Swarm | Every grain backwards, sprayed over half a second |
| CLOUD Deep Sea | An octave down with fifth scatter, dark tone, smear and feedback |
| CLOUD Thin Mist | Light, high and out of the way |
| CLOUD Warm Blanket | Slow, dark and close |
| CLOUD Endless Fog | Ten seconds of fog behind every note |
| CLOUD Pollen | Hundreds of tiny specks |
| CHORD Open Fifths | Fifths over two octaves |
| CHORD Minor Haze | A minor 7th from every note |
| CHORD Major Haze | A major 9th from every note |
| CHORD Arp Cloud | A minor 7th running up two octaves in 1/16s |
| CHORD One Finger | Play single notes in C major, get 7th chords |
| CHORD Arp Changes | An arpeggio following 1-6-7-1 in C minor |
| CHORD Sus Veil | Every note becomes an open suspended chord |
| CHORD Ninth Choir | Dark minor ninths that stay in the key |
| CHORD Falling Arp | Triplets running down a major seventh |
| CHORD Changes In Major | The cloud moves through four chords while you hold one note |
| SHIM Shimmer Dust | +12 st with octave scatter (unison, +12, +24), feedback and smear: sparkle |
| SHIM Octave Halo | A smooth octave above the note |
| SHIM Fifth Dust | Sparkling octaves and fifths |
| SHIM Dark Undertone | An octave below, long and soft |
| PITCH Octave Diver | Down an octave over a bar, and back |
| PITCH Wandering | A new interval every bar |
| PITCH Slow Climb | Every grain slides up an octave over two bars |
| PITCH Detuned Crowd | A crowd of slightly wrong copies |
| PITCH Sinking Fifth | Falls a fifth every bar |
| BEAT Rhythmic Grains | Synced 1/16 grains, struck window, octave scatter, a quarter reversed: stutters on the grid |
| BEAT Bounce | Every hit bounces like a dropped ball |
| BEAT Drum Dust | Every hit bursts into sparkles, an octave or two up |
| BEAT Slow Drip | Glowing echoes of each hit, further and further apart |
| BEAT Glitch Plankton | 14 ms struck grains sprayed over a second, pentatonic scatter, half reversed: lets go at once |
| BEAT Dotted Specks | Dotted eighths round the beat |
| BEAT Ratchet | A fast mechanical rattle after each hit |
| BEAT Wide Scatter | Each hit bursts into twenty pieces |
| BEAT Low Bounce | A ball an octave down, bouncing to rest |
| SLICE Loop Shuffle | 1/8 slices, 40 % swapped |
| SLICE Slice Chaos | 1/16 slices, all swapped, a quarter reversed |
| SLICE Half Shuffle | Whole beats change places now and then |
| SLICE Backwards Pieces | More than half of the slices run backwards |
| SLICE Ghost Copy | A shuffled copy an octave up behind the beat |
| GLOW Fireflies | Short, bright, glowing grains |
| GLOW Glow Worms | Long, low, glowing grains |
| GLOW Riff Machine | Four ringing 1/16s to a note, C minor pentatonic |
| GLOW Glass Harmonica | Long, slow, ringing notes in C major pentatonic |
| GLOW Embers | A low warm ring from every hit |
| GLOW Ice Crystals | High, glassy notes from a pentatonic scale |
| GLOW Slow Bells | Long notes picked out of the beat, a few at a time |
| SCAN Slow Motion | Scan at 40 % over a bar, live: everything in slow motion |
| SCAN Crawl | Scan at 10 %: made for Freeze or Catch |
| SCAN Rewind | The last bar running backwards |
| SCAN Double Time | The last second again at twice the speed, same pitch |
| SCAN Frozen River | Time almost stops |
| SCAN Slow Backwards | The last two seconds, backwards and slow |
| REPLY Call and Answer | Your phrase comes back on the next beat |
| REPLY Trading Bars | Bar for bar: it fills every gap and stops when you play |
| REPLY Chopped Reply | Your phrase, cut into 1/16s and rearranged |
| REPLY Ebb Tide | Your phrase backwards, at 60 % speed |
| REPLY Backing Part | One phrase becomes a C minor 1-6-4-5 that goes on behind you |
| REPLY Octave Echo | Answers each phrase an octave up |
| REPLY Dark Answer | The reply comes back low, on the next bar |
| HOLD Frozen Pad | Long smooth grains spread wide with lots of spray: freeze a chord and it becomes a pad |
| HOLD Glass Drone | Freeze a note: a wide, bright drone |
| HOLD Grain Motor | Freeze anything: it ticks along in sixteenths |
| RISE Rising Tide | Gentle until you hold Bloom: four bars up an octave |
| RISE Undertow Pull | Hold Bloom to sink an octave over a bar |
| RISE Fifth Lift | Hold Bloom: up a fifth over two bars |
<!-- /bank -->

The programs with a key are all in C: set **Key** and **Scale** to your song.

## Tips

- **Live cloud vs frozen cloud.** Unfrozen, the cloud follows what you play, Position behind. Frozen, Position and
  Spray move you around inside the caught moment. Turn Position while frozen to scrub through it.
- **Scrub on a Q-Link.** Freeze, Spray 0, Size about 80 ms, Density 40, then play Position.
- **Pads and drums.** For a frozen pad from drums, use long grains (300 ms+), Spray of a beat or more and
  Smear above 50 %. For rhythm, Sync on, a struck Shape, Spray 0 and a Position of one beat.
- **Tail on single notes and stabs.** Play short chords or notes with gaps: each one blooms into a cloud that
  hangs and fades. Shimmer Dust and Deep Sea are set up for it. Turn Tail off for tight, rhythmic material.
- **Catch with a long Linger** is a swell you play by hand. Hold, let go, and the moment fades back into the
  live cloud over the Linger time.
- **Feedback with Pitch +12 or Scatter on Oct** climbs: every pass goes up another octave.

## On the MPC Sample (Knob FX)

From 1.1, Plankton runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Plankton** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Size | Pitch | Mix |
| **SHIFT held** | Density | Position | Freeze |

Size sets the grain length, Pitch transposes every grain (±24 st), and Mix blends the cloud with the
dry sound. On SHIFT, Density sets grains per second, Position sets how far back they play from, and
Freeze stops recording: turn it to On to hold the moment, back to Off to let it go (Linger 1.5 s).
Everything else stays at the first program, Soft Cloud: Sync off, Spray 120 ms, Smear 35%, Tail 3 s.

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## CPU

Measured on a desktop (Apple silicon) by `tests/planktontest.cpp`, 44.1 kHz, block 128, with Feedback, Smear,
Tone and full Spread on:

| Load | Desktop | Grains at once |
|---|---|---|
| Default (16/s, 90 ms) | 0.09 % of a core | 2 |
| Busy (50/s, 200 ms, scatter) | 0.19 % | 12 |
| Maximum (200/s, 500 ms, +24 st, scatter 24) | 0.63 % | 48 (capped; extra triggers skipped) |

The MPC's ARM cores are roughly ten times slower than the desktop by the siblings' measurements, so estimate
about 1 % of one MPC core at the default, 2 % busy and 6–8 % at the absolute maximum. These estimates have
**not been measured on hardware**. With everything new switched on and 48 glowing grains sounding, it takes 1.1 % of the
desktop core, so perhaps 11 % of an MPC core (1.4 % and 14 % with 1.3's additions on top). Listening for the note (Scale on) takes 0.13 %. The cost grows with the number of grains sounding at once (Density × Size),
up to the cap of 48. Above that, triggers are skipped, so nothing is cut off and the cloud just stops getting
denser. Every pow, exp and cos runs once per grain at its birth, and filter coefficients once per block. The
per-sample work is a window-table lookup, two Hermite reads and a 2×2 pan per grain. Tail adds a level
follower and a loudness map (a few operations per sample). The buffer and its
Clean copies take 15 MB at 44.1/48 kHz (30 MB at 96 kHz).

## What is not in this version

- **Normal quality folds back on big upward shifts**, as it always did, so that 1.1 songs stay the same. Use Clean.
- **Scale hears one note at a time.** It doesn't work out the chords in a mix, or the key of your song; Conch does that.
- **Hits needs a clear start.** Soft swells don't trigger it, and hits closer than 70 ms count as one.
- **Free timing jitter is fixed at ±20 %**, so dense clouds don't buzz at the grain rate. There is no control
  for perfectly regular free grains (use Sync for those).
- **Density is ignored while Sync is on** (Division sets the rate).
- **Feedback is inactive while frozen** (nothing is recorded).
- **Linger is a handover, not a volume envelope.** The cloud's level stays the same and only where the grains
  come from changes. For the cloud to fade to silence after you let go, lower Mix (or let the input stop).
- **Tail's idea of "quiet" is fixed**: 20 dB below the recent peak, or below -55 dBFS. There is no threshold
  control. A note that sustains without dropping 20 dB counts as still playing, so its tail starts when it
  finally does. A noisy input that never drops below -55 dBFS never tails off.
- **Tail draws from at most the last second of what you played**, so the tail of a long phrase is a cloud of
  its end.
- **The Drift Rate readout changes between Hz and bars when you touch it** after switching Sync. The MPC caches
  value text until a control is touched.
- **The frozen moment is up to about 21–23 s** (the buffer, less the 0.6 s guard). Position reaches 3 s, and Spray
  and Drift add up to 1.75 s more.
- **No per-grain level randomisation, no MIDI** (effects receive no MIDI on the MPC).

## Testing

`tests/planktontest.cpp` renders through the plugin offline and checks it sample by sample (124 checks; log in
`build/planktontest.log`):

```
cd plugins/Plankton
mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/planktontest.cpp -o tests/build/planktontest
tests/build/planktontest            # also writes build/plankton-demo.wav
```

- **Positions**: every grain starts at Position, and its output equals the window × the input from exactly
  500 ms earlier (correlation > 0.999, and no match 10 ms off). Spray keeps grains inside
  [Position, Position + Spray]. Reversed grains are the input backwards, centred on Position.
- **Pitch**: each grain's frequency, from zero crossings, is within 1 cent of the target at 0, +3.5, +7, ±12,
  ±24 and -0.3 st. Every scattered grain lands on the Oct, 5th or Scale grid. Shimmer Dust's grains are only
  ever unison, +12 or +24.
- **Freeze and Catch**: the frozen cloud keeps a captured A minor while the input moves to G major (level steady
  within 1 dB), follows the input again after release, and shows no click on either edge (peak second
  difference below steady playing). Freeze toggled every 37 ms with Linger 2 s and pitched, reversed, sprayed
  grains is no rougher than never toggling.
- **Linger**: with Linger off, 0.9 s after letting go the cloud is the new chord. With 3 s, the caught chord
  still leads at 0.9 s, both sound halfway through, and only the new chord remains after it, with no level dip
  and no click. A 10 s linger from a full buffer at the deepest reach is click-free.
- **Tail**: with Tail off, the cloud is gone 0.8 s after a note. With 3 s, it still plays that note (not
  anything else) 0.6–1 s later, fades about 20 dB a second (-60 dB over 3 s), and is digital silence once the tail
  has run out. A new note takes over at full level, with no clicks anywhere. On hits every 0.5 s, the gaps stay
  filled with the last hit.
- **Tempo**: synced grains at 1/8 at 120, 1/16T at 93, 1/16 at 174 and 1/4 at 60 BPM, with blocks of 37 to
  512 frames, come out in the expected number and within half a sample of the grid. Stopped, they run free at
  the song tempo. Free grains average Density per second, within ±20 %. Synced Drift follows the bar.
- **Feedback** at 100 % with an octave shimmer, +6 dB output and loud noise: output ≤ 0 dBFS, the buffer never
  above full scale, the level steady over 15 s, and the tail gone 12 s after the input stops.
- **Safety**: no NaN or denormals over all 8 programs with random parameter jumps and 1e-30-level input; every
  parameter at its minimum and at its maximum; 44.1, 48 and 96 kHz.
- **CPU and the cap** (above).

- **1.2**: Scan's speed, frozen and live; every chord in tune over 1 to 3 octaves; each burst's count, timing and source; slices
  on the beat, the loop running on at low Shuffle, the frozen bar repeating; Glow's level; Clean's fold-back; Bloom's level and
  landing on every program with drums and pad; no clicks; no button saved as held; the swarm; random settings.

- **1.3**: when an answer starts and ends, at three tempos and block sizes; that it only uses the phrase; repeats, Trade, Shuffle
  and Scan inside it; every note from E1 to C6 heard correctly on three waveforms; the right triad on every step of the key; the
  progression on the bar lines; the glow's notes and groups; Glide's intervals and landings; no clicks with Freeze pressed throughout.

The SDK's host simulator passes (with one expected warning: Swarm, Turn and Heard are displays, so they are not saved) at 44.1, 48 and 96 kHz, with blocks of 32 and 512, and with the
transport playing.

### Demo

`build/plankton-demo.wav` (180 s): a synthesised drum loop at 96 BPM, a chord pad, a vowel-ish voice and chord stabs, each
first dry and then through the programs:

| Time | Section |
|---|---|
| 0:00 | Drums, dry |
| 0:12 | Rhythmic Grains on the drums (synced) |
| 0:24 | Glitch Plankton on the drums |
| 0:36 | Smear Wash on the drums |
| 0:48 | Pad, dry |
| 1:00 | Soft Cloud on the pad |
| 1:12 | Frozen Pad: Freeze at 1:15, the pad stops at 1:16, release at 1:19 into a 4 s Linger |
| 1:24 | Shimmer Dust on the pad |
| 1:36 | Voice, dry |
| 1:48 | Reverse Swarm on the voice |
| 2:00 | Deep Sea on the voice |
| 2:12 | Soft Cloud on the voice, Catch held 2:16–2:20 while the voice carries on, then a 1.5 s Linger |
| 2:24 | Chord stabs, dry (0.3 s every 2 s) |
| 2:36 | Shimmer Dust on the stabs: each one blooms and fades (Tail 5 s) |
| 2:48 | Deep Sea on the stabs (Tail 6 s) |

## Project layout

| Path | What |
|---|---|
| `plugin.json` | Name, manufacturer, uid `G3Dd`, version |
| `src/Plankton.cpp`, `src/PlanktonParts.h` | The DSP, parameters and programs; chords, hit detector and Clean copies |
| `art/` | Your plate (`plate-src.webp`), the shared knob, and `make_art.py`, which cuts `assets/` from them |
| `ui.json` | The layout |
| `tests/planktontest.cpp` | The render test and the demo |

## Licence

MIT, like the rest of the Groundswell plugins. Original code. Granular synthesis with windowed grains,
Hermite interpolation, Schroeder allpasses and the state-variable filter (from the SDK) are textbook
techniques; no code was copied from elsewhere.
