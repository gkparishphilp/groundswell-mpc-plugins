# Wipeout

**An audio mangler locked to the song: fills, glitches, breaks, ratchets, rolls, timewarps, reverses
and transitions, by the dice or by hand.** An MPC insert effect by Groundswell (it started out as
"Riptide").

Wipeout cuts your track up in time with the sequence. On a grid it rolls the dice, and when they
say so it grabs a slice of what is playing and repeats it (a ratchet), plays it backwards or at half
speed (a timewarp), stops it like a tape machine losing power (a break), chops it with a gate, or
rolls it faster and faster into the next bar (a fill or a transition). Every chance is a knob, so
the panel is a performance surface for the Q-Links: leave it on the dice for automatic fills,
hold a button for a **Stutter**, a tape stop or a scratch by hand, lock a pattern you like with **Pattern**, and keep four
setups in **Scenes A–D** to switch between by touch or from the sequence's automation.

Undertow does echoes; Wipeout cuts the audio up instead. Nothing is added between events: the dry
track passes through bit-for-bit.

## New in 1.3

- **40 programs** (there were 21), in groups. The 21 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## New in 1.2

- **Seven buttons to hold**: Stutter, Stop, Reverse, Half Speed, Gate, Scratch and Shuffle. Each starts in time, and
  when you let go the song is exactly where it should be. See "The buttons".
- **Shuffle**: plays pieces of the last bar in a new order, like a chopped breakbeat.
- **Scratch**: rocks the last beat back and forth like a record, with a spin-back at the end of longer events.
- **Climb**: every repeat is higher or lower than the one before.
- **Rush**: repeats that speed up or slow down smoothly, like a bouncing ball.
- **Sweep**: a filter that opens or closes over the event.
- The panel is on the standard Groundswell layout. The light at the end of the wave grows as an event runs, and the
  panel names what is playing.
- 21 programs (there were 8), each with four scenes. The 1.1 programs keep their names and sound exactly the same, but
  their numbers have changed. Songs made with 1.0 or 1.1 open and sound as they did.
- The Hold switch is now the **Stutter** button: it is on only while you hold it, and a new song never opens with it on.

| You want | Try |
|---|---|
| A fill at the end of every bar or two | Grid 1 Bar or 2 Bars, Offset 1.4.1 or 2.4.1, Length 1/4 (program **Bar Fills**) |
| Ratchets | Slice 1/16 or 1/32 with a short Length; Decay for ratchets that fade |
| Rolls | Roll 100%, Length 1/4 to 1 Bar (program **Snare Rolls**) |
| A transition into every 8-bar phrase | Grid 8 Bars, Offset 7.1.1, Length 2 Bars, Roll 100%, Chance 100% (program **Transitions**); Grid 4 Bars + Offset 4.1.1 + Length 1 Bar for 4-bar phrases |
| A long break | Tape Stop 100%, Length 2 or 4 Bars |
| Glitches | Grid 1/4, Vary and Reverse up, short Length (program **Glitch Storm**) |
| Breaks | Tape Stop up, Length 1/2 (program **Tape Breaks**) |
| A chopped break | Shuffle 100%, Slice 1/8 or 1/16, Length 1 Bar (programs **Breakbeat Chop**, **Jungle Edits**) |
| Scratching | Scratch 100%, Slice 1/16; Length 1/2 or more for a spin-back (programs **Turntable**, **Rewind**) |
| A riser | Roll 100%, Climb +0.5, Sweep +70% High Pass over 2 bars (program **Riser**) |
| A bouncing ball | Rush +80%, a little Decay (program **Bouncing Ball**) |
| Timewarps and reverses | Half Speed and Reverse (program **Reverse Wash**) |
| Only by hand | Chance 0, then play the buttons (programs **Hold To Play**, **Button Deck**) |
| Different mangling per song section | Set up Scenes A–D, then automate **Scene** in the sequence (verse A, build C, drop D) |

## How it works

- **The clock.** With the MPC playing, the grid comes from the song position, so events land
  exactly on the sequence's beats and follow loops and jumps. With the transport stopped, Wipeout
  runs its own clock at the MPC's tempo and restarts it on the first hit after a quarter-second of
  quiet, so a pad played on its own starts the grid.
- **The dice.** Every **Grid** (pushed later by **Offset**), it rolls: **Chance** decides whether
  an event starts. An event lasts **Length**; rolls that fall inside a running event are skipped.
- **What an event does**, in order of precedence:
  - **Tape Stop** (chance): playback slows from full speed to a stop over the event, pitch sinking
    with it, and fades out as it stops. The track comes back on the next grid line.
  - **Gate** (chance): the live track is switched on for the first half of every slice and off for
    the second half.
  - **Shuffle** (chance): every slice is replaced by a piece from the last bar. A third of the time it carries on from
    the piece before, and on the beat half of the picks are whole beats back, so kicks and snares keep their feel.
    Reverse applies to each piece and Half Speed to the event. In the song's first bar it uses what has played so far.
  - **Scratch** (chance): the last beat is the record. It is pushed and pulled, one Slice each way, with four
    movements picked at random (a push and pull, a push with the pull cut, two quick ones, and a pull first). An event of
    half a bar or more ends with the record thrown back, over its last beat.
  - **Repeat** (otherwise): the first slice plays through as it is captured, then repeats until the
    event ends. **Reverse** is a chance for each repeat after the first to play backwards (the
    first can't: it hasn't been recorded yet). **Half Speed** is a chance per event to play half the
    slice an octave down in the same time, so the repeats stay on the grid.
- **Shaping.** **Roll** is a chance per event that the slice halves after a third of the event and
  again after two thirds (1/8 → 1/16 → 1/32, the build-up roll). **Vary** is a chance per event to
  use a random slice size. **Decay** makes each repeat quieter than the one before. A slice is never
  longer than half the event, so there are always at least two.
- **Building.** These follow the event from its start to its end:
  - **Climb** moves each repeat up or down by up to 12 semitones, two octaves at most in all. The repeats stay on the
    grid: one that is pitched up is over sooner and leaves a gap, as a sample would. Repeats only.
  - **Rush** makes the slices steadily shorter (+) or longer (-), up to eight times. It leaves the grid on the way, and
    the event still ends on it. It works on repeats, gates, shuffles and scratches.
  - **Sweep** moves a filter. **Low Pass**: + opens it from dark, - closes it. **High Pass**: + thins the sound out,
    - fills it back in. The amount is how far it goes.
- **Pattern** freezes the dice. On **Free** every bar is new. Choose **1, 2, 4 or 8 Bars** and the
  last 1, 2, 4 or 8 complete bars of dice replay from the next bar on, until you go back to Free. The
  knobs still work while it's locked: they change what the dice mean, not the dice.
- **Scenes A–D.** Each scene is a snapshot of the controls you play: Chance, Slice, Length, Mix,
  Reverse, Half Speed, Tape Stop, Gate, Shuffle, Scratch, Vary, Roll, Decay, Climb, Rush, Sweep, Sweep Type,
  Grid, Offset and Pattern (not Output, Smooth, Stop Time or the buttons). Turning a knob edits the scene you're on; tapping another scene puts its
  values on the knobs. There's no store button and nothing to copy: the knobs always *are* the
  scene in play. Every program comes with four scenes (below), and all four are saved with the
  project. A scene change takes effect from the next roll of the dice; Mix glides over a few ms,
  so switching mid-event doesn't click.
- **No clicks.** Every slice edge and every event edge is faded over **Smooth** milliseconds (a
  smoothstep curve, 3 ms by default). Two event slots let a new event fade in while the old one fades
  out.

## The buttons

Hold one and it does its move for as long as you hold it. The dice wait. The last button pressed wins, and if you
let go of it while another is still down, that one takes over again.

| Button | While held | When you let go |
|---|---|---|
| **Stutter** | Repeats the Slice, from the next Slice. Uses Reverse, Decay, Climb, Rush, Sweep and Mix; Rush and Sweep are spread over Length and then stay there | Cuts back to the song |
| **Stop Now** | Stops the tape over **Stop Time** | Runs back up to speed in a 1/16 and lands on the song |
| **Reverse Now** | Plays the song backwards, starting again from now every bar | Cuts back |
| **Half Now** | Plays the song at half speed, an octave down, starting again from now every bar | Cuts back |
| **Gate Now** | Chops the live track by the Slice | Cuts back |
| **Scratch Now** | Scratches the last beat, one Slice each way | Cuts back |
| **Shuffle Now** | Shuffles the last bar by the Slice | Cuts back |

All but Stutter start on the next 1/16, and always at full level: Mix, Climb, Rush and Sweep do not apply to them. A tap
that is over before its 1/16 comes does nothing. The buttons can be automated, and turning one's Q-Link latches it.

## Parameters

| Page | Control | What it does |
|---|---|---|
| PLAY | Stutter, Stop Now, Reverse Now, Half Now, Gate Now, Scratch Now, Shuffle Now | Hold to play a move. See "The buttons". |
|  | Stop Time | How long Stop Now takes to stop: 1/8, 1/4, 1/2 or 1 bar. |
|  | Scene | A, B, C or D: the scene in play. |
|  | Slice | Size of the repeated piece: 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T, 1/32, 1/32T. |
|  | Length | How long an event lasts: 1/8, 1/4, 1/2, 1 bar, 2 bars or 4 bars. |
|  | Chance | Chance that an event starts at each grid point. |
| DICE | Shuffle | Chance that an event is a shuffle. |
|  | Scratch | Chance that an event is a scratch. |
|  | Tape Stop | Chance that an event is a tape stop. |
|  | Gate | Chance that an event is a gate (chops the live track per slice). |
|  | Reverse | Chance that each repeat after the first, or each shuffled piece, plays backwards. |
|  | Half Speed | Chance that a repeat or shuffle event plays an octave down at half speed. |
|  | Roll | Chance that the slice halves as the event goes on. |
|  | Vary | Chance that an event uses a random slice size. |
|  | Grid | How often the dice are rolled: every 1/4, 1/2, 1, 2, 4 or 8 bars. |
|  | Offset | Moves the roll points later, in 16ths up to 8 bars, shown as bar.beat.16th: 1.4.1 = beat 4, 7.1.1 = the start of bar 7. It wraps at the Grid (2.4.1 with a one-bar grid is the same as 1.4.1). |
|  | Pattern | Free, or replay the last 1, 2, 4 or 8 bars of dice. |
| SHAPE | Climb | Semitones each repeat is above or below the one before, -12 to +12. |
|  | Rush | Slices get shorter (+) or longer (-) over the event. |
|  | Sweep | How far the filter moves over the event: + up, - down. |
|  | Sweep Type | Low Pass or High Pass. |
|  | Decay | Each repeat quieter than the last (0% = all the same level). |
|  | Smooth | Fade time at slice and event edges, 0.5–20 ms. Short is snappier, long is softer. |
|  | Mix | Level of the effect during an event. 100% replaces the track; lower blends the repeats over it. |
|  | Output | Output level. |

## Programs

40 programs, grouped by the word in front of the name: FILL, BRK, TRAN, GLIT, TEXT and HAND (played with the buttons). The first has no group: it is what a new Wipeout starts with.
They are written in `bank.txt`.

Each program has four scenes. A is the program as listed; B, C and D are variations that go from
busier to a break or transition. A program always starts on scene A.

<!-- bank -->
| Program | What it does |
|---|---|
| Bar Fills | 1/16 repeat on beat 4 of half the bars; B: half-bar rolling fill from beat 3; C: 1/8 roll-up over the last half of every 2 bars; D: a half-bar tape stop at the end of every 4 bars |
| FILL Snare Rolls | 1/8 roll on beat 4; B: half-bar roll; C: a bar of roll every 2 bars; D: bar 4 of every 4 rolls, fading |
| FILL Bouncing Ball | half-bar repeats that speed up and fade, every 2 bars; B: a whole bar of it; C: it slows down instead; D: bouncing upwards |
| FILL Falling Fill | a half-bar 1/16 fill that sinks and darkens, every 2 bars; B: bigger steps; C: a bar, a semitone at a time; D: up instead |
| FILL Last Eighth | A short buzz on the last eighth of every two bars; B: slower; C: every bar; D: a whole beat, rolling |
| FILL Triplet Turn | Half a bar of triplets every two bars; B: faster; C: a bar of slow ones; D: climbing |
| FILL Echo Out | The last hit repeats and fades; B: quicker; C: a dark bar; D: backwards |
| FILL Dice Fill | Something different on beats 2 and 4; B: less often; C: the same two bars of luck again and again; D: tiny ones |
| BRK Tape Breaks | half-bar tape stops from beat 3; B: tape stops and rolls; C: a whole-bar stop on bar 2 of every 2; D: a 2-bar stop over the last two bars of every 8 |
| BRK Breakbeat Chop | every other bar shuffled in 1/8s; B: smaller pieces; C: the second half of every bar; D: all the time, some of it backwards |
| BRK Jungle Edits | 1/16 shuffles most of the time, some rolling; B: more of the break left alone; C: pieces that speed up; D: some of it an octave down |
| BRK Turntable | scratches on beat 4; B: slower hands; C: half a bar, with a spin-back; D: little scratches anywhere |
| BRK Rewind | half a bar of scratching and a spin-back every 4 bars; B: a bar; C: bar 8 of every 8; D: every 2 bars |
| BRK Backspin Bar | A bar of scratching every four; B: half a bar; C: backwards instead; D: scratch or tape stop |
| BRK Half Speed Turn | The end of every two bars drops an octave; B: a whole bar; C: smaller pieces; D: or stops |
| BRK Shuffled Beat | A new order that repeats every four bars; B: never the same twice; C: finer; D: only the second half of each bar |
| BRK Dropout Stops | Short tape stops on beat 4; B: on 2 and 4; C: longer; D: some chopped instead |
| TRAN Transitions | a 2-bar 1/8 → 1/16 → 1/32 roll over the last two bars of every 8; B: a 1-bar roll on bar 8; C: a 1-bar tape stop on bar 8; D: a 4-bar build from bar 5 |
| TRAN Riser | a 2-bar roll that climbs and thins out, every 8; B: one bar; C: four bars; D: speeding up smoothly |
| TRAN Under Water | 2 bars of shuffle that sink under a closing filter, every 8; B: a dark tape stop; C: sinking repeats; D: coming up for air |
| TRAN Build And Drop | 2 bars of repeats that speed up and thin out, every 8; B: shorter; C: as a roll; D: the last half bar stops |
| TRAN One Bar Lift | A rising bar at the end of every four; B: in pitch too; C: speeding up; D: a tape stop |
| TRAN Slow Sink | Four bars of falling repeats; B: two; C: slowing down; D: some backwards |
| TRAN Gate Build | The track is chopped finer and thinner into the drop; B: four bars; C: steady; D: one bar |
| GLIT Glitch Storm | busy 1/32 glitches on every beat; B: sparser; C: nearly constant, more reverse, decaying; D: triplet slices, lower, rolling, 80% mix |
| GLIT Full Mangle | every event there is, on every beat; B: less of it; C: and everything climbs; D: and everything sinks |
| GLIT Tiny Errors | Small, rare skips; B: more; C: reversed; D: gaps |
| GLIT Pitch Ladder | Repeats that jump up in fourths; B: down; C: small quick steps; D: octaves |
| GLIT Motor Failure | Repeats grind to a halt; B: or race away; C: tape stops too; D: scratching |
| TEXT Trance Gate | 1/16T gates, sometimes rolling; B: gating all the time; C: faster (1/32) chops; D: gate off: a breakdown tape stop every 4 bars |
| TEXT Opening Gate | 1/16 gate whose filter opens over every bar; B: slower; C: two bars, faster and faster; D: closing |
| TEXT Reverse Wash | backwards 1/8 washes every half bar; B: more often; C: all backwards, mostly an octave down; D: half-bar events, fading tails, 60% mix |
| TEXT Half Time | the last bar shuffled in 1/4s at half speed, all the time; B: smaller pieces; C: every other bar; D: darker, some backwards |
| TEXT Sixteenth Gate | A steady sixteenth gate all the time; B: eighths; C: changing lengths; D: closing over each bar |
| TEXT Ghost Repeats | Quiet, dull repeats behind the beat; B: more; C: an octave down; D: backwards |
| TEXT Backwards World | Every other bar runs backwards; B: all the time; C: in shorter pieces; D: and slow |
| HAND Hold To Play | Chance 0: Stutter with 1/16 repeats; B: 1/8; C: 1/32, half reversed; D: 1/8T, fading |
| HAND Button Deck | Chance 0: the buttons, with 1/16 slices; B: Stutter climbs and thins out over a bar; C: Stutter speeds up; D: Stutter sinks |
| HAND Roll Pad | Hold Stutter for a roll that gets faster; B: from quarters; C: climbing; D: fading away |
| HAND Octave Buttons | Hold Stutter to leap up by octaves; B: down; C: fifths; D: falling fourths |
<!-- /bank -->

## Tips

- Put it on a drum bus or the master. On a single drum track a repeat of silence is silence.
- For live play, start from **Hold To Play** or **Button Deck** and play the buttons, then bring
  Chance up for the variations.
- **Grid 1 Bar + Offset 1.4.1** puts all the action on the last beat of the bar, where fills belong.
  **Offset 1.3.1, Length 1/2** gives two-beat turnarounds.
- Scenes are for switching while the track plays: tap B for the build, D for the drop. To
  automate them, record the Scene changes (or draw them) in the sequence's automation.
- When the dice give you a bar you love, turn **Pattern** to 1 Bar while that bar is still playing:
  from the next bar on, it replays it.

## What is not implemented

- The first repeat of an event can't be reversed (it is being recorded as it plays).
- Reverse and Half Speed (the chances) apply to repeats and shuffles, not gates, scratches or tape stops.
- Roll doesn't apply to the buttons.
- The dice's tape stops cut back to the song at the end; only Stop Now runs back up to speed.
- A scratch uses the last beat, whatever is in it. If that beat was silent, so is the scratch.
- The buttons are at full level whatever Mix says, apart from Stutter.
- The dice state and a locked pattern are not saved with the project.
- Scenes have no copy/paste: to start scene B from scene A, set it up by hand (or start from a
  program, whose scenes are already related).
- Choosing the program you're already on resets only the scene in play to the program's values
  (the host gives no way to tell a re-pick from a normal knob change). Pick another program and
  back to reset all four.
- A project saved with Wipeout 1.0 opens on scene A with its saved settings. Scenes B–D start as
  Bar Fills' scenes.
- With the transport stopped, the grid is only as good as the MPC's tempo and the first hit.
- Odd meters: the bar lengths in Length, Grid and Pattern follow the time signature; the slice sizes
  are always note values, and Offset always counts 16 sixteenths to a bar (its bar.beat display
  assumes 4/4).
- A tape stop longer than about 20 seconds (4 bars below about 48 BPM) reaches a stop early and
  stays silent for the rest of the event: the history it reads from is 10 seconds long.

## On the MPC Sample (Knob FX)

From 1.1, Wipeout runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Wipeout** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Chance | Slice | Stutter |
| **SHIFT held** | Scene | Length | Reverse |

Chance and Slice set how often and how small; Stutter is the old Hold (turn it past halfway
to stutter from the next slice, back to let go). Scene on SHIFT is the big one: it switches
between the program's four scenes, so the knob reaches the busier variations, the rolls and the
tape-stop transition as well as scene A. The MPC Sample starts on the first program, Bar Fills;
everything not on a knob stays at its settings (Grid 1 Bar, Offset 1.4.1, Mix 100%, Smooth 3 ms)
unless a scene changes it. Knob values show without their % sign on the MPC Sample.

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## CPU

Very light: a few multiplies and one linear interpolation per sample, and a filter only while Sweep is on. On a desktop
it takes about 0.05% of real time with everything on; by comparison with Largemouth (0.35% on the desktop, 2-4% on
the MPC) that is well under 1% of one MPC core. Not yet measured on the device. Memory: 10 s of stereo history plus
two one-beat capture buffers (about 5 MB at 48 kHz), all allocated when the plugin is prepared.

## The panel

The standard Groundswell layout (`docs/ui-banks.md`), written in `ui.json`: three pages, PLAY, DICE and SHAPE. The side
panel is the barrel of the wave. The light at its end grows through each event, and the caption under it names what is
playing. `art/make_art.py` cuts the pictures from `art/plate-src.webp` (`mock-reference.webp` is the designer's
mock-up, for the look only):

```
/usr/bin/python3 plugins/Wipeout/art/make_art.py
python3 tools/build.py plugins/Wipeout
```

## Testing

`tests/listentest.cpp` plays a 120 BPM drum loop with a bassline through Wipeout, transport
playing, and checks each piece sample by sample: events land on the grid (to the sample) and
repeats on the slice grid, repeats are exact copies of the captured slice, the dry track is
untouched between events, Reverse plays the slice backwards, Half Speed plays half of it at half
speed, the tape stop is an octave down halfway and silent at the end, the gate's off-halves are
silent, Roll halves the slice on schedule, a sine through every effect at once has no step larger
than its own (no clicks, including Hold interrupting events), Hold starts on the next 1/16, Pattern
replays one bar and eight bars exactly, an 8-bar grid puts a 2-bar roll on the last two bars of the
phrase, a 4-bar tape stop slows evenly, the stopped-transport clock starts on the first hit, and loop jumps resync.
For scenes it checks that switching recalls and edits stay with their scene, that Output, Hold and
Smooth stay put, that scenes survive a save and reload (and a 1.0 project still loads), that a
program brings its four scenes, that switching A → D changes what plays from the next roll, and that
switching mid-event doesn't click.
For 1.2 a ramp goes in, so that every output sample says which moment of the song it is: shuffled pieces are whole
slices of the last bar, scratches stay around the last beat and end in a spin-back, Reverse Now and Half Now are right to
the sample, and Stop Now runs up to speed without getting ahead of the song. It also checks Climb's pitches, Rush's lengths,
Sweep's directions, that every button starts on the next 1/16 and leaves the song untouched afterwards, two buttons at
once, a button held for the whole song, clicks while buttons are mashed, a locked pattern with the new events, a 1.1 song,
and the peaks of every program, scene and button together.
It also renders a 16-bar demo (Bar Fills, Snare Rolls, Tape Breaks, Glitch Storm, four bars each):

```
mkdir -p tests/build
clang++ -std=c++17 -O2 -I../../framework tests/listentest.cpp -o tests/build/listentest
tests/build/listentest build/listen.wav
```

## Licence

MIT. Original design and code.
