# Bearings

Places a sound around your head and moves it there. **Made for headphones**, with a mode for speakers. Put one on a track (or on a pad, if
your MPC offers External Plugins in a pad's insert slots) and it sets where that sound is: in front, beside you or
behind you, close up or far away, a little above or below. It can also send the sound round a path, locked to the
song: an orbit round your head, a figure 8, a pendulum, a ping-pong, a slow drift, a tide that comes towards you
and goes back, a fly-by, or a step or scatter that jumps on every hit. Its echoes can travel too: each repeat
comes back from a new direction.

New in 2.1: real **places** with walls, a **Speakers** mode, two buttons to hold (**Whirl** and **Send Away**),
**Dance** patterns, a **Flock** of up to four copies, and a panel with a height scale beside the globe. Songs made
with 2.0 sound exactly the same.

An effect, by Groundswell. MIT licence.

On speakers with **Listen On** at Phones, you still get the left/right placement, distance and room, but the sense
of a sound behind you or above you mostly disappears. Speakers mode (below) brings back the width, not the behind.

## New in 2.2

- **65 programs** (there were 36), in groups. The 36 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## How it works

Bearings renders the sound through a model of a listener's head. No recordings of real ears are used, so it needs
no data files and costs little CPU. These cues tell your ears where a sound is:

- **Timing.** The far ear hears the sound later, up to about 1 ms at the side.
- **Head shadow.** The ear facing the sound hears it brighter, and the far ear hears it darker.
- **Outer ear and shoulder.** Five very short echoes off the outer ear, plus one off the shoulder, colour the
  sound differently depending on where it comes from.
- **Behind.** A sound behind you loses some treble, because the outer ear faces forwards. Front and back
  otherwise sound almost the same, so this cue and the next one are what separate them.
- **Direction colour.** A sound in front gets a little more presence around 3 kHz. A sound above gets more
  sparkle around 8 kHz, and a sound below gets less.
- **Close up.** Closer than 1 m, the difference between the ears grows the way it does for a real whisper.

**Intensity** (60 % by default) exaggerates all of these: a bigger head, a deeper shadow, stronger ear echoes.
Real cues are subtle and easy to lose in a mix. At 0 % you get a natural head. The overall level stays the same at
any setting.

Distance has its own cues, set by **Depth** and **Doppler**:

- **Level.** It gets quieter with distance: 20 dB per tenfold distance beyond 1 m at Depth 100. Closer than 1 m
  it gets up to 6 dB louder.
- **Air.** The treble falls away, up to 3 octaves of high cut at 10 m.
- **Arrival time.** Sound takes distance / 343 seconds to arrive. With Doppler at 100, a sound moving towards
  you or away from you bends in pitch as it would in real life. The bend is capped at about 4.4 %, so a sudden
  jump cannot chirp. A sound circling at a steady distance has no Doppler at all.
- **Room.** The farther away the sound, the more of it reaches the built-in room, and the less pre-delay the room
  has: 25 ms close, 3 ms far. Use the room as a hint of space and keep your main reverb on a send.

**Width** keeps stereo sources stereo. The left input sits a little to the left of the position and the right
input a little to the right, up to 45° each way at 100 %. At 0 the input is summed to mono, so it becomes one
point.

**Mono Safe** turns off the ear timing and the ear echoes, the two cues that comb when summed to mono. Placement
then comes from level and tone only. Use it if the mix will be heard on one speaker.

### Paths

Every path is centred on **Azimuth**, **Distance** and **Height**. **Sweep** sets how far round it goes (100 %
reaches all the way behind you), and **Reach** sets how far in and out it moves (100 % is four times nearer or
farther). **Tilt** tips the path, so it rises on one side and falls on the other.

| Path | Movement |
|---|---|
| **Fixed** | Stays put |
| **Orbit** | Round your head: front, right, behind, left (Counter: left first). Reach makes it an ellipse |
| **Figure 8** | Side to side, moving in and out twice as fast |
| **Pendulum** | A swing that comes nearest in the middle |
| **Ping-Pong** | Jumps side to side; Glide rounds off the jumps |
| **Drift** | A smooth random wander |
| **Tide** | Straight towards you and away again |
| **Fly-by** | Passes along a straight line, nearest at Distance, and back; Sweep sets how far it travels (1–10 m each way). With Doppler up, the pitch drops as it passes |
| **Step** | Moves Step Angle further round on every hit |
| **Scatter** | Jumps to a new random spot within Sweep and Reach on every hit |

With **Sync** on, the position comes from the song position. Every Bearings instance with the same Rate and
Phase is in the same place on the same beat, however late it started. Give three tracks Phase 0, 120 and 240 and
they circle you in formation (programs *Formation A/B/C*).

Step and Scatter ignore the clock and react to hits instead. The hit detector listens to the input, and
**Hit Sens** sets how readily it fires.

### Whirl and Send Away: hold them

- **Whirl** spirals the sound in to about half a metre and spins it round you, faster and faster, up to **Whirl
  Speed** turns a second after **Whirl Time**. Let go and it slows down and stops exactly where it began, over
  **Return**.
- **Send Away** makes the sound fly off to 10 m and dissolve until only the room is left, over **Away Time** (it
  borrows some Room if yours is turned down). Let go and it rushes back over **Return**, with a rise in pitch. Set
  Away Time long and Return short for a drop.

Both work on top of any path. A song never saves a held button.

### Dance

Steps the sound round you in a sixteen-step pattern, in time with the song, in place of the Path: *Answer* (left,
then right), *Corners*, *Front-Back*, *Stairs* (once round, moving away), *Ripple* (front to back on both sides),
*Gallop* (three, three, two), *Near-Far* and *Shuffle*. **Dance Step** is the length of a step, **Dance Size** how far
round it goes, Reach how far in and out, and Glide how sharp the jumps are. Sync does not matter: Dance always keeps
the song's time.

### Flock

Two to four copies of the sound, each on the path at its own place, so a pad or a voice surrounds you instead of
moving as one dot. **Fan** sets how far apart they are (100 % is evenly all round) and **Stray** lets the copies
wander off by themselves. Each copy arrives 11 to 23 ms after the first so they do not comb. With Width up, they
lean to the input's left and right in turn. In Split the three bands already are a flock, so Flock does nothing.

### Places

**Place** puts walls round you. Each place is a box of a real size, and each of its surfaces sends back one
reflection from the direction of the sound's mirror image, so the walls move as the sound does. The place also sets
the length and tone of the room's tail. **Walls** is the level of the reflections, **Room** the level of the tail,
and **Room Size** scales both the box and the tail.

| Place | |
|---|---|
| **Room** | The room of 2.0: a tail and no walls |
| **Studio** | Small, dry and close |
| **Hall** | Wide, two seconds or so |
| **Cave** | Dark stone, over four seconds |
| **Street** | Hard walls left and right, far ends, open sky |
| **Underwater** | Dull and drifting, and hard to place, as it is under water |
| **Next Door** | The party through the wall: mostly bass |

### Listen On: speakers

On speakers each ear also hears the other side's speaker, which pulls everything in between them. **Speakers** takes
part of that away for a pair standing 30° either side of you; **Small** is for speakers close together, such as a
laptop's or an MPC's own. Sit in the middle: it only works there. It widens the sides past the speakers. It does not
make "behind you" work, because your own ears hear that the speakers are in front.

### Echo

A delay whose repeats travel round your head. The delay stores the sound together with the direction it came
from. On every trip round the feedback loop that direction turns by **Echo Step**. With Echo Step at R 90, the
first repeat comes from your right, the next from behind, then from the left, then from the front again. At
**Back** (180°) the repeats bounce front to back. At **None** each repeat stays where the sound was when it
played, so a moving sound leaves a trail behind it (program *Comet Trail*).

**Damping** darkens each repeat, so later ones also sound farther away. **Echo Duck** lowers the echoes while the
input is loud and lets them through in the gaps. It uses the loudness follower on the REACT page. Echo Time runs
from 20 ms to 2 s; with **Echo Sync** on, **Echo Div** runs from 1/32 to 1 bar, including dotted and triplet
values. At Echo 0 the echo uses no CPU once its tail has died away.

### React

A loudness follower (**Fol Attack**, **Fol Release**, **Fol Gain**) can change three things:
- **Fol>Size:** louder playing makes the path bigger (or smaller, if negative).
- **Fol>Rate:** louder playing moves it faster (or slower, or backwards).
- **Fol>Push:** louder playing pushes it farther away (or pulls it closer).

In Sync, Fol>Rate moves the sound ahead of the beat, so it stops landing on the same spot every bar.

**Throw** is meant for a Q-Link. Turning it up flings the sound outward and back over about 30 ms. When you turn
it down, the sound drifts home over about 1.5 s.

### Split

**Split** cuts the sound into three bands at **Low Xover** and **High Xover**. The crossovers are Linkwitz-Riley,
phase-aligned so the bands add back up flat (the test suite checks this within 0.03 dB). Each band follows the
same path, offset by **Mid Phase** and **High Phase**. A band's **Size** draws its path in towards the set
position. **Low Size** starts at 0, so the bass stays still; turn it up to let the bass move too.

## Parameters

| # | Name | Range | Default | |
|---|---|---|---|---|
| 0 | Output | -24..+12 dB | 0 | |
| 1 | Mix | 0..100 % | 100 | Dry is your original stereo signal |
| 2 | Azimuth | L 180..Front..R 180 | Front | Direction round your head; ±180 is behind |
| 3 | Distance | 0.2..10 m | 1.0 m | |
| 4 | Height | Down 90..Up 90 | Level | |
| 5 | Width | 0..100 % | 30 | Spread of the input's left and right |
| 6 | Intensity | 0..100 % | 60 | How strongly the head cues are exaggerated |
| 7 | Depth | 0..100 % | 60 | How much distance changes level and tone |
| 8 | Doppler | 0..100 % | 25 | Pitch bend from moving towards or away (100 = real) |
| 9 | Room | 0..100 % | 20 | Room send; more of it the farther away the sound is |
| 10 | Room Size | 0..100 % | 40 | Booth to hall (about 0.35 to 2.75 s) |
| 11 | Mono Safe | Off/On | Off | No ear timing or ear echoes |
| 12 | Path | see above | Orbit | |
| 13 | Sync | Free/Sync | Sync | |
| 14 | Rate | 16 bars..1/16, or 0.01..10 Hz | 2 bars | |
| 15 | Direction | Clockwise/Counter | Clockwise | |
| 16 | Sweep | 0..100 % | 50 | How far round (100 % = to behind you) |
| 17 | Reach | 0..100 % | 30 | How far in and out |
| 18 | Tilt | L up 45..Level..R up 45 | Level | The path rises on one side |
| 19 | Phase | 0..360° | 0 | Where on the path this instance is |
| 20 | Glide | 5 ms..2 s | 40 ms | Smoothing on every move |
| 21 | Step Angle | 15..180° | 90 | Step: degrees moved per hit |
| 22 | Hit Sens | 0..100 % | 50 | Step / Scatter |
| 23 | Fol Attack | 1..1000 ms | 20 | |
| 24 | Fol Release | 10..5000 ms | 400 | |
| 25 | Fol Gain | -12..+36 dB | 12 | Raise for quiet sources |
| 26 | Fol>Size | ±100 % | 0 | |
| 27 | Fol>Rate | ±100 % | 0 | |
| 28 | Fol>Push | ±100 % | 0 | |
| 29 | Throw | 0..100 % | 0 | For a Q-Link |
| 30 | Split | Off/On | Off | Three-band mode |
| 31 | Low Xover | 60..1000 Hz | 200 | |
| 32 | High Xover | 1..10 kHz | 2.5 kHz | |
| 33–35 | Low / Mid / High Size | 0..100 % | 0 / 100 / 100 | Each band's share of the path (0 = still) |
| 36–37 | Mid / High Phase | 0..360° | 120 / 240 | Each band's offset along the path |
| 38 | Echo | 0..100 % | 0 | Echo level (0 = off) |
| 39 | Echo Time | 20 ms..2 s | 375 ms | Echo Sync Free |
| 40 | Echo Sync | Free/Sync | Sync | |
| 41 | Echo Div | 1/32..1 bar | 1/8D | Echo Sync Sync |
| 42 | Feedback | 0..95 % | 50 | |
| 43 | Echo Step | L 180..None..R 180 | R 90 | How far each repeat turns |
| 44 | Damping | 0..100 % | 40 | How fast repeats darken |
| 45 | Echo Duck | 0..100 % | 0 | Echoes dip under a loud input |
| 46–47 | Az Now / Dist Now | | | Display only: where the sound is right now (the mid band in Split) |
| 48–63 | Dot 1..16 | | | Display only: drive the dot on the globe (see below) |
| 64 | Listen On | Phones / Speakers / Small | Phones | |
| 65 | Place | see above | Room | |
| 66 | Walls | 0..100 % | 60 | Level of a place's reflections (none in Room) |
| 67 | Whirl | hold | | Not saved |
| 68 | Whirl Time | 0.2..8 s | 2 | |
| 69 | Whirl Speed | 0.5..8 /s | 4 | Turns a second |
| 70 | Send Away | hold | | Not saved |
| 71 | Away Time | 0.2..8 s | 2 | |
| 72 | Return | 0.1..8 s | 0.7 | For both held moves |
| 73 | Dance | Off, 8 patterns | Off | In place of the Path |
| 74 | Dance Step | 1/2..1/32 | 1/16 | |
| 75 | Dance Size | 0..100 % | 100 | |
| 76 | Flock | Off, 2, 3, 4 | Off | Not in Split |
| 77 | Fan | 0..100 % | 100 | |
| 78 | Stray | 0..100 % | 20 | |
| 79 | El Now | | | Display only: height |

Bearings 2.0 reordered the parameters of 1.0. That was possible because no one had saved projects with 1.0. From
2.0 on, new parameters are only ever added at the end.

## The panel

The standard Groundswell layout (`ui.json`, `"layout": "banks"`): rows of four, matching the Q-Links, with the globe
in the side panel on every page.

| Page | |
|---|---|
| **WHERE** | Azimuth, Distance, Height, Width / Path, Rate, Sweep, Reach / Whirl, Send Away, Return, Mix |
| **MOTION** | Sync, Direction, Phase, Glide / Tilt, Step Angle, Hit Sens, Throw / Whirl Time, Whirl Speed, Away Time |
| **DANCE** | Dance, Dance Step, Dance Size / Flock, Fan, Stray |
| **SPACE** | Place, Walls, Room, Room Size / Listen On, Intensity, Depth, Doppler / Mono Safe, Output |
| **ECHO** | Echo, Feedback, Echo Step, Damping / Echo Sync, Echo Time, Echo Div, Echo Duck |
| **REACT** | Fol Attack, Fol Release, Fol Gain / Fol>Size, Fol>Rate, Fol>Push |
| **BANDS** | Split, Low Xover, High Xover / Low, Mid, High Size / Mid Phase, High Phase |

Some controls only matter with others: Step Angle with the Step path, Hit Sens with Step and Scatter, Echo Time with
Echo Sync at Free and Echo Div with it at Sync, Walls with any Place but Room, and everything on BANDS with Split on.

**The globe shows where the sound is, live**, held moves and Dance included. You look at the listener from behind and
a little above. In front of them is up the screen, and behind them is down over their shoulders. The farther away the
sound, the farther the dot sits from the head; it also gets smaller and turns from cyan to violet. The scale under the
globe shows the height, from straight below to straight above. In Split the dot follows the mid band, and with Flock
the first copy.

The pictures are cut from the Bearings plate by `art/make_art.py`, which also explains how the dot is drawn. Run it
before building if the art changes:

```
/usr/bin/python3 plugins/Bearings/art/make_art.py
python3 tools/build.py plugins/Bearings
```

## Presets

65 programs, grouped by the word in front of the name: ORBIT, PATH, PERC, STAY, ROOM, ECHO, PAD and HAND (hold Whirl or Send Away). The first has no group: it is what a new Bearings starts with.
They are written in `bank.txt`.

<!-- bank -->
| Program | What it does |
|---|---|
| Slow Orbit | The default: round your head every 2 bars, a little nearer in front and behind |
| ORBIT Halo | A slow 4-bar orbit above you, tilted, with more room |
| ORBIT Hall Orbit | A 4-bar orbit in a hall |
| ORBIT Speaker Orbit | The orbit for a pair of speakers |
| ORBIT Formation A | Put A, B and C on three tracks: three sounds evenly spaced on one ring, turning together |
| ORBIT Formation B | The second of the three, a third of a turn on |
| ORBIT Formation C | The third, two thirds on |
| ORBIT Lazy Eight Bars | So slow you only notice it has moved |
| ORBIT Counter Clock | The other way round, once a bar |
| ORBIT Tilted Ring | Passes over your head on one side and under on the other |
| ORBIT Close Spin | Tight and quick, right at your ears |
| PATH Pendulum Keys | A 2-bar swing from ear to ear through the front, wide stereo |
| PATH Ping-Pong | Ear to ear, a jump every beat |
| PATH Drift Away | Free, slow random wandering all round you, set back in the room |
| PATH Tide | Breathes towards you and away every 2 bars |
| PATH Fly-by | Passes in front from left to right and back, with the Doppler drop |
| PATH Swell Swing | A small swing that widens when the part gets louder |
| PATH Slow Figure Eight | Crosses in front of you and loops out each side |
| PATH Quick Pendulum | A short swing, twice a bar |
| PATH Nearer And Further | Comes and goes over four bars without turning |
| PATH Half Bar Passes | Something rushes past every half bar |
| PERC Hat Orbit | Close, once a bar; for hats and shakers |
| PERC Kick Push | Stays still, but each loud hit pushes it back into the room |
| PERC Step Around | A quarter turn round you per hit |
| PERC Scatter Percs | A new spot anywhere round you per hit, with a short glide |
| PERC Dancing Hats | Gallop in 1/16s, sharp jumps |
| PERC Four Corners | A corner of the room every 1/8 |
| PERC Steps In Thirds | Each hit jumps a third of the way round |
| PERC Shaker Ripple | Sixteenths ripple from side to side |
| PERC Stair Climb | Hits climb round you in eighth-note steps |
| PERC Kick Stays Home | Lows stay in the middle while the top turns round them |
| PERC Near And Far Hits | Every other beat is across the room |
| STAY Front & Centre | Still, in front at 1 m: just the head and room |
| STAY Behind You | Still, behind you |
| STAY Overhead | Still, above you |
| STAY Whisper | Very close, at your left ear (Output -8 dB: the near ear gets nearly all of it) |
| STAY Far Away | Still, far off and roomy |
| STAY Left Shoulder | Just behind you on the left |
| STAY Wide In Front | Stretched right across the front |
| STAY Under The Floor | From somewhere below |
| STAY Across The Street | Small, off to the right, outdoors |
| ROOM Cave Call | Swings in a cave, with echoes that turn away into the dark |
| ROOM Street Pass | Drives past between the houses, with full Doppler |
| ROOM Deep End | Drifts about under water |
| ROOM Party Next Door | Still, through the wall to your left |
| ROOM Dry Studio | A small treated room round the sound |
| ROOM Back Of The Hall | The cheap seats |
| ROOM Flooded Cave | Wandering in a very large cave |
| ROOM Diving Bell | Everything through the water |
| ECHO Comet Trail | Orbits once a bar, trailing 1/16 echoes that stay where they were played |
| ECHO Echo Circle | Still in front; the 1/4 echoes walk round you |
| ECHO Front-Back | Dotted-1/8 echoes that bounce behind you and back |
| ECHO Swirl Echo | Orbits one way while the 1/8 echoes turn the other way |
| ECHO Slow Creep | Free 450 ms echoes that creep round a little at a time |
| ECHO Triplet Ring | Triplet repeats in a ring round you |
| ECHO Left Right Answer | Said on the left, answered on the right |
| ECHO Ducked Trail | The trail waits until you stop playing |
| PAD Prism Pad | Split: mids and highs orbit 120° apart, bass stays put |
| PAD Flock Pad | Four copies circling slowly in a hall; for pads and voices |
| PAD Slow Swarm | Three copies wandering apart |
| PAD Split Currents | Lows, mids and highs each on their own slow course |
| PAD Ceiling | A wide pad swaying overhead |
| HAND Vanishing Act | Still, set up for the buttons: hold Send Away for four seconds, let go on the drop |
| HAND Dizzy Spell | Hold Whirl: spinning fast within a second |
| HAND Long Goodbye | Hold Send Away: eight seconds to vanish into a cave |
<!-- /bank -->

2.1 also evened out the levels: thirteen of the 2.0 programs were quiet and now carry a little Output. Saved songs keep
their own settings, so they do not change.

## Tips

- On drums, put it on individual pads or on separate tracks: Hat Orbit on the hats, Scatter Percs on the
  shakers and congas, kick and snare left in front.
- A source panned hard to one side before it reaches Bearings comes in 6 dB quieter with Width at 0. Raise Width
  to keep it. Mix below 100 blends the original stereo back in.
- Sustained, tonal sounds heard on their own (a solo piano, a held pad) can sound a little wobbly while they
  move, because the timing between the ears keeps changing. In a mix this reads as space. If a solo part bothers
  you, slow the Rate, lower Intensity, or turn on Mono Safe. Doppler only matters when the distance changes
  (Tide, Fly-by, Reach), not on a steady orbit.
- Front and back are the hardest directions for any binaural render with a generic head, and Width 0 makes it
  harder still. Movement helps a lot: an orbit is unmistakable even when a still sound behind you is not.
- Short Glide with Ping-Pong, Step or Scatter jumps. Long Glide (200 ms or more) makes the same paths float.

## On the computer

```
python tools/build.py plugins/Bearings --target desktop
```

builds `build/desktop/Bearings.vst` for VST2 hosts (FL Studio, Reaper, MPC Software). It draws the same skin
as the MPC, and the globe animates there too. For where to put it, and FL Studio's search-path catch, see the
same section in Undertow's README. After replacing a build, quit the host completely: a host keeps the old
binary loaded until then.

## Tests

`tests/placetest.cpp` holds the plugin to what this README claims, in 152 checks, by reading the emitters directly
and measuring the audio:
- A source in front at 1 m keeps its level at any Intensity.
- The level stays within 2 dB all the way round the head.
- At the side, the near ear is louder and the far ear is 43 samples later (Woodworth's formula). Mono Safe
  removes that delay and the ear echoes.
- Behind is darker than in front, and above is brighter than below.
- 10 m is 20 dB down and 29 ms late.
- Width keeps stereo, and Split adds back up flat.
- Synced paths are where the song position says, at any block size and whatever bar they started on.
- A fly-by passes at the set distance and bends the pitch.
- Step and Scatter move on hits.
- Echo repeats come back right, behind, then left, and get darker.
- The globe lights exactly one cell.
- In front of two simulated speakers, a sound at the side is 4 to 6 dB clearer in its own ear with Speakers or Small.
- The walls answer when their mirror images say, from the right side; every place is within 3 dB of Room.
- Whirl always ends at home, however long it was held; Send Away comes back as it was.
- Every step of every Dance pattern lands where it should, also after a late start.
- Flock keeps its level and spreads evenly.
- Changing the place, the copies or the speakers mode makes no click.
- Every program is finite, audible and under full scale, also with Whirl and Send Away held.

```
cd plugins/Bearings/tests
clang++ -std=c++17 -O2 -I../../../framework -o build/placetest placetest.cpp && build/placetest
clang++ -std=c++17 -O2 -I../../../framework -o build/render tools/render.cpp && build/render ../build
```

`tools/render.cpp` writes demo WAVs (hats, percussion, a stereo pad, through the programs) to `build/`, and prints
which way each one leans and whether it is in front, at the side or behind, half a beat at a time. Listen on
headphones.

## What's not here (yet)

- The globe shows one dot: the mid band in Split, the first copy with Flock.
- A place reflects the first copy (or the mid band), not every copy by itself.
- The head is a generic model, not your own ears. Some front/back confusion is normal, especially for a still
  sound with Width at 0.
- Echoes turn round the head at ear level. They keep where the sound was left/right and front/back, but not
  its height.
- Speakers mode was tested against a simulated head, not yet by ear in a real room.
- Not yet confirmed on the MPC: whether drum pad insert slots offer External Plugins, and the CPU cost per
  instance.

## On the MPC Sample (Knob FX)

From 2.0, Bearings runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Bearings** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Path | Rate | Sweep |
| **SHIFT held** | Azimuth | Distance | Room |

Path picks the motion (Fixed holds the sound still), Rate sets its speed in note values (Sync stays
on), and Sweep sets how far round it goes. On SHIFT, Azimuth and Distance move the point the path is
centred on, and Room adds the room. Everything else stays at the first program, Slow Orbit: Mix
100%, Height level, Width 30%, Doppler 25%, no echo, no split, no place, Dance or Flock. Bearings is made for headphones, so
listen on headphones while you set it.

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## CPU

Per source:
- a short delay read at two points, plus six ear-echo taps per ear (none with Mono Safe)
- three first-order filters per ear and two peaking EQs

Width above 0 doubles the sources, and Split triples them. The room is four delay lines and four allpasses. The
echo is three delay lines and four light virtual speakers, and it is skipped once Echo is at 0 and its tail has
died. Position maths runs every 16 samples.

On this Mac, Width 0 with no Split and no echo costs about 0.2 % of real time. Width, Split and Echo all on cost
about 0.75 %. A place adds 0.06 %, a Flock of four 0.18 %, Speakers 0.02 %. On the MPC, expect roughly 10–20 times that: a few percent of a core for a plain instance, and more with
Split and Width. Measure before putting one on all 16 pads.

## Credits and licence

Original design, MIT. The head model is Brown and Duda's structural model ("A Structural Model for Binaural
Sound Synthesis", IEEE Transactions on Speech and Audio Processing, 1998). It covers the spherical-head shadow
filter, Woodworth's interaural delay, and the outer-ear and shoulder echoes. The code follows Lightlike's
[Binaural Echo](https://github.com/lightlikemusic/binaural-echo) (MIT, © Lightlike), which also gave Bearings the
idea of echoes that turn round the head on a first-order sound field, the direction colour, and the Intensity
control. The four-line room comes from Groundswell's own Tidepools.
