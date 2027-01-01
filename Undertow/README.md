# Undertow

A dub delay for Akai MPC standalone hardware, by Groundswell. The feedback loop is an effects chain: every
repeat goes back through a resonant filter, a pitch or frequency shifter, a selectable effect and a tube-style
drive stage, so the repeats change as they decay. Reverse plays every repeat backwards. Push the feedback past 100% and the resonance towards the top and it self-oscillates; a
limiter on the repeats keeps that loud but under control.

Undertow is an original design, inspired by the idea of desktop dub delays with filters in the feedback path.
It contains no code from any commercial product.

```
in ─┬──────────────────────────────────────────────────────────────────────────────────────────────┐ dry
    └► Input ─► delay ─► CHARACTER ─► FILTER ─► [PITCH ─► FX] ─► (SPRING) ─► DRIVE ─┬─► REVERSE ─► SWIRL ─► (SPRING) ─► WET LIMITER ─► mix ┴─► Output ─► out
         ▲      (Digital/Tape/BBD)          level-matched    In Loop          │                           After
         └─────────────────────────────── x Feedback (or Freeze) ◄───────────────┘     (Ping-Pong: left and right swap on every repeat)
```

## New in 2.4

- **56 programs** (there were 32), in groups. The 32 from before sound exactly the same, but their numbers have moved and
  their names now start with their group, so a MIDI program change or a note of a number needs checking. Saved songs keep
  their own settings.

## The screen

Six pages in the standard Groundswell layout: **PLAY**, **TIME**, **LOOP**, **MOD**, **TEXTURE** and **SWIRL**. Each
has up to three rows of four controls, and each row is one bank of Q-Links. PLAY holds what you reach for while the
track runs. The tube in the side panel glows with the repeats; TIME shows the echo trail there and SWIRL the orbit.

### PLAY

| Control | Range | Default | What it does |
|---|---|---|---|
| Time | 10–5000 ms, or 1/64–2/1 | 1/8D | Delay time. In Sync (Time Mode, on TIME) the knob snaps to note divisions of the MPC tempo (with dotted and triplet values); in Free it is in milliseconds. Changing it glides like tape, so turning it warps the repeats' pitch — Glide sets how slowly. |
| Feedback | 0–120 % | 60 % | How much of each repeat comes back. Below 100% repeats die away; above 100% they grow until the drive stage saturates them. High Resonance lowers that point. |
| Cutoff | 40 Hz–16 kHz | 1.8 kHz | Filter cutoff, smoothed so fast sweeps sound like sweeps. |
| Mix | 0–100 % | 35 % | Dry stays at full level up to 50% while the repeats fade in; from 50% the dry fades out. |
| Send | Always / Throws | Always | **Always**: everything on the track goes into the delay. **Throws**: nothing does until you hold Throw. |
| Throw | hold | Off | The dub throw. Hold it and whatever plays goes into the echo; let go and the send shuts, while the repeats already going round carry on. Shown while Send is on Throws. On the screen it is on only while touched; turning its Q-Link latches it, and it can be automated. It is never saved, so a project cannot load with it held. The send opens in 2 ms, to keep the front of a snare, and shuts in 15 ms. |
| Freeze | Off / On | Off | Holds the loop: what is in the delay (one delay time, or two in Ping-Pong) repeats forever at exactly the same level and new input is kept out. Filter, pitch, FX, drive and the MOD page then shape only what you hear, so you can sweep them over a frozen loop without wearing it away. Feedback is ignored while frozen; changing Time warps the frozen loop's pitch. |
| Reverse | Off / On | Off | On plays every repeat backwards, in chunks as long as the delay time (up to 2 s). The loop itself runs forwards, so filter, pitch and FX still compound normally. Expect the first reversed repeat to arrive up to one delay time later. |
| Input | −∞, −30…+12 dB | 0 dB | Level into the delay (the dry signal is not affected). Push it to drive the loop harder. |
| Duck | 0–100 % | 0 % | Turns the repeats down while you play and lets them swell back in the gaps. About −10 dB at 50%; at 100% loud input (−6 dBFS) silences them. Env Speed, on MOD, sets how fast they come back. |
| Limit | 0–100 % | 30 % | **Not a threshold — a drive.** The limiter's ceiling is fixed at −3 dBFS; this knob is how hard the repeats are pushed into it (0 to +18 dB). On quiet repeats it is simply volume. On loud ones it flattens the tail, so the echoes hang instead of dying away. See "How the limiting works". |
| Output | −30…0 dB | 0 dB | Final level. |

### TIME

When the repeats land, where, and what they are recorded on.

| Control | Range | Default | What it does |
|---|---|---|---|
| Time Mode | Sync / Free | Sync | Sync: Time follows the MPC tempo. Free: milliseconds. |
| Glide | Instant–2000 ms | 150 ms | How long the delay time takes to reach a new setting. At Instant it jumps, which clicks, the way a digital delay does; turned up, the tape has to spin up to speed and the repeats warp on the way. 150 ms is what Undertow always did before this control existed, so older projects sound the same. It applies to every way the time changes: the knob, the tempo, a program, automation. |
| Ping-Pong | Off / On | On | On: repeats bounce left and right (the input is summed to mono and starts on the left). How far across they bounce is Cross. |
| Cross | Straight–Ping-Pong | Ping-Pong | How much of each side's repeat lands on the other one. At Ping-Pong (100%) a repeat swaps sides every pass — the classic bounce, and what Undertow has always done. Wind it down and the repeats lean across instead of jumping, so the pattern drifts between the speakers; at Straight the two sides are independent delays. The two shares always add up to one, so the decay is the same at every setting — only where each repeat lands changes. With Ping-Pong off this knob does nothing. |
| Head 2 | 0–100 % | 0 % | A second playback head on the same tape. How much of the loop the second head takes over. 0 switches it off; 50 gives two equally loud taps; 100 replaces head 1. Both heads feed the same electronics and the same feedback path, as on a multi-head tape echo, and their levels always add up to one, so a second head never makes the loop louder or less stable. |
| Head Ratio | 1/4 … 2/1 | 2/3 | Where head 2 sits, as a fraction of the delay time. With a dotted-eighth delay, 2/3 gives a straight eighth against it; 1/2 and 1/3 give even subdivisions; above 1/1 head 2 lands after head 1. |
| Head 2 Pan | ±100 % | 0 % | Which side head 2 leans to. At full left or right with Head 2 at 100%, one head plays on each side. |
| Character | Digital / Tape / BBD | Digital | The delay medium, applied to every repeat, so each one carries more of it. **Digital**: clean. **Tape**: high frequencies roll off more on every pass (12 kHz at Age 0, 3 kHz at 100), a little bass loss, soft tape compression, hiss and extra wow. **BBD**: a bucket-brigade chip of 4096 to 900 stages (Age), so its bandwidth follows the delay time: short delays are clear, long ones dark and gritty with sample-and-hold grain; harder saturation. Tape loses a little level per repeat, as the real thing does. Neither mode adds noise of its own any more: that is the Noise knob on TEXTURE, which works in every mode, Digital included. |
| Age | 0–100 % | 50 % | How worn the Tape and BBD models are, and how rough the Hum noise sounds. |
| Wobble | 0–100 % | 15 % | Tape wow (slow) and flutter (fast) on the delay time. |

### LOOP

What each repeat goes through. All of it compounds, repeat after repeat.

| Control | Range | Default | What it does |
|---|---|---|---|
| Filter | Off / LP / BP / HP | LP | Filter inside the loop. Each repeat is filtered again, so they get darker (LP), thinner (HP) or more nasal (BP) as they decay. |
| Resonance | 0–100 % | 35 % | Makes the repeats ring at the cutoff. At full Resonance the loop self-oscillates from about 67–75% Feedback. |
| Drive | 0–100 % | 25 % | Tube-style saturation (slightly asymmetric). Always in the loop; this is what keeps runaway feedback musical. |
| FX Type | see below | Off | The effect inside the loop. |
| FX Amount | 0–100 % | 50 % | How much of the effect. |
| FX Rate | 0–100 % | 30 % | The effect's second control. |
| Pitch | ±24 st, or ±1000 Hz | 0 | How far each repeat is shifted. It is inside the loop, so it compounds: +12 climbs an octave per repeat, −5 walks down in fourths. In Hz mode the knob is finest near the centre (±1 Hz to ±10 Hz gives slow phasing spirals). 0 switches the shifter off cleanly. |
| Pitch Mode | Semitones / Hz | Semitones | **Semitones**: a pitch shifter in whole semitones (musical intervals). **Hz**: a frequency shifter that moves every partial by the same number of Hz, so harmonics go inharmonic: metallic, clangorous, barber-pole. |
| Pitch Mix | 0–100 % | 100 % | Shifted vs unshifted repeat. Around 50% each repeat keeps its pitch and adds the shifted copy, so intervals stack into chords. |

### MOD

One LFO and an envelope follower, wired to fixed destinations. Every depth knob is centred on zero (off) and
works in both directions. The knobs show where you set them, not where the modulation has moved things to.

| Control | Range | Default | What it does |
|---|---|---|---|
| LFO Shape | Sine, Triangle, Saw Up, Saw Down, Square, Random, Drift | Sine | Random = sample & hold (a new value each cycle); Drift = smooth random wandering. |
| LFO Rate | 0.02–20 Hz, or 8 bars–1/32 | 1 bar | In Sync the LFO locks to the song position while the MPC plays, so a 1-bar sweep starts on the bar. |
| LFO Mode | Sync / Free | Sync |  |
| Spread | 0–180° | 90° | The right channel's LFO runs this far ahead of the left, so Cutoff and Time move differently on each side. |
| LFO › Cutoff | ±4 oct | 0 | Filter sweep. |
| LFO › Pitch | ±12 st (or ±200 Hz in Hz mode) | 0 | Continuous, not snapped: small amounts give a seasick wobble, large ones sirens. Inside the loop, so each repeat is caught at a different point. |
| LFO › FX | ±100 % | 0 | Added to FX Amount: the chorus breathes, the crush pumps. |
| LFO › Time | ±100 % | 0 | 100% = ±20% of the delay time: a slow, deep tape warp (Wobble is the small, fast one). |
| Env › Cutoff | ±4 oct | 0 | Play harder, the filter opens (or closes, below zero): envelope-filter repeats. |
| Env › FX | ±100 % | 0 | Added to FX Amount as you play harder. |
| Env Speed | 0–100 % | 30 % | How fast the envelope follower reacts: attack 1–30 ms, release 60 ms–1 s. |

### TEXTURE

A spring reverb, and the noise the machine makes.

| Control | Range | Default | What it does |
|---|---|---|---|
| Space | 0–100 % | 0 % | How much spring. 0 switches it off (and saves the CPU). |
| Spring Decay | 0.3–6 s | 1.8 s | Spring decay time. |
| Spring Tone | 0–100 % | 50 % | Darker to brighter (a 1.5–9 kHz low-pass inside the spring). |
| Drip | 0–100 % | 50 % | How much the spring "chirps": the lows arrive later than the highs, the drip of a real spring tank. |
| Space Position | After / In Loop | After | **After**: the spring sits on the repeats, like a tank on the echo's output. **In Loop**: inside the feedback loop, so every repeat is smeared a little more, into a wash. In Loop the spring is built so it cannot add gain at any frequency: the trail lasts longer, but Feedback still decides whether it dies away. |
| Noise | 0–100 % | 0 % | A noise bed poured into the loop just after the heads, so it is filtered, aged, driven and repeated exactly like a repeat — each crackle echoes. The knob is square-law, so the bottom half is a whisper and the top is openly lo-fi (about −30 dBFS at 100%). Two things keep it civil: the level that goes in is scaled against Feedback, so the bed sits where you put it instead of building up pass after pass, and it is gated by what is actually going round, so a track that is not playing stays silent (it fades about 3 s after the last sound). |
| Noise Type | Hiss / Air / Crackle / Hum / Rain | Hiss | **Hiss**: white, the tape-machine floor. **Air**: pink, a softer and wider wash. **Crackle**: sparse clicks, like a worn record — each one echoes with the repeats. **Hum**: mains. A transformer drone of the fundamental and two harmonics, with the rectifier ripple — a sharp spike twice a cycle, so 120 Hz on 60 Hz mains — buzzing on top of it. **Age** trades one for the other: low is a clean drone, high is the badly grounded buzz, and there is always a little of it. The frequency wanders slightly, as real mains does, and a little hiss sits underneath so it is not a test tone. **Rain**: dense fine clicks, a shower behind the music. |
| LFO › Noise | ±100 % | 0 | Added to Noise, so the bed can breathe or arrive in waves. With a slow synced LFO it is the easiest way to make a part sound like it is surfacing out of something. |
| Mains | 60 Hz / 50 Hz | 60 Hz | Which mains frequency Hum runs at: 60 Hz for the Americas and Japan, 50 Hz for most of the rest of the world. Shown while Noise Type is Hum, the only one that uses it. |

### SWIRL

Swirl sends the repeats round your head: on headphones they circle from in front, to your right, behind you, to
your left and back. It works on the repeats only, after Reverse and before the spring, so the spring's room
stays put while the echoes move, and it leaves the feedback loop alone: Feedback, Freeze and everything inside
the loop behave exactly as before. It works over a frozen loop too.

| Control | Range | Default | What it does |
|---|---|---|---|
| Swirl | 0–100 % | 0 % (Off) | How much of the circling to hear, blended with the normal stereo repeats. 0 switches it off and costs nothing. |
| Swirl Mode | Echo / Sync / Free | Echo | **Echo**: each repeat lands a fixed step further round, so the trail spirals. The speed follows the delay time, even while it glides. **Sync**: one turn per note length, locked to the song when the MPC is playing. **Free**: a speed in Hz. |
| Swirl Rate | see Mode | 1/8 turn | One knob for all three modes. Echo: 1/24 to 3/8 of a turn per repeat (1/8 = once round every 8 echoes). Sync: 16 bars to 1/8 per turn. Free: 0.02–4 Hz. |
| Swirl Dir | Clockwise / Counter | Clockwise | Seen from above: front, right, behind, left, or the other way round. |
| Swirl Width | 0–180° | 0° | How far apart the left and right repeats sit on the circle. At 0 they travel together as one source: the clearest swirl. Turn it up with Ping-Pong on and the bouncing pair circles you, at 180° as a ping-pong whose axis rotates. With a mono (Ping-Pong off) echo keep it low: two copies opposite each other just sound centred. |
| Swirl Depth | 0–100 % | 70 % | The headphone cues. The far ear hears each echo up to 0.66 ms later and duller (your head is in the way), and echoes behind you are darker and a little quieter. At 0 it is a plain auto-pan with no delays, which is the setting for speakers or anything that ends up in mono. |
| Display | Off / On | On | Animates the tube, the echo trail and the orbit from the audio (see "The animated display" below). |

Turning Swirl up keeps the level within about 1.5 dB: a centred mono echo comes out slightly louder, a one-sided
ping-pong echo slightly quieter. Front and back over headphones is a suggestion, as it is for any binaural trick.
Left and right carry the motion, and the "behind you" darkening helps it along, but some listeners hear the back of
the circle as inside their head. On speakers you get an auto-pan with a gentle tone change; set Depth to 0 there.

### FX types

| FX Type | FX Amount | FX Rate |
|---|---|---|
| Chorus | depth | speed (0.05–3 Hz) |
| Flanger | depth and resonance | speed (0.03–2 Hz) |
| Phaser | depth and feedback | speed (0.03–4 Hz) |
| Bitcrush | bit reduction (16 → 2 bits) | sample-rate reduction (1×–8×) |
| Downsample | sample-rate reduction (1×–48×) | smoothing (0 = raw aliasing, 100 = muffled) |
| Ring Mod | mix | carrier frequency (20 Hz–2 kHz) |
| Fuzz | clipping (1×–40×, level-compensated) | tone (600 Hz–15 kHz) |

Because the effect is inside the loop, it compounds: each repeat is chorused, crushed or ring-modulated again.
Pitch and FX are wrapped in an automatic level match, so an effect changes the colour of the repeats but not
how long they last: Feedback still decides that (see "Level matching" below).

## Programs

56 programs, grouped by the word in front of the name: SLAP, DUB, TAPE, WIDE, WILD, BEAT and HAND (hold Throw). The first has no group: it is what a new Undertow starts with.
They are written in `bank.txt`.

<!-- bank -->
| Program | What it does |
|---|---|
| Dub Echo | Dotted-eighth ping-pong, darkening repeats |
| DUB Spring Dub | Dub echo into a drippy spring |
| DUB Ducked Dub | Dub echo that ducks out of the way while you play |
| DUB Twin Heads | Two tape heads: a dotted eighth and a straight eighth, head 2 to the right |
| DUB Reverse Dub | Quarter-note repeats played backwards |
| DUB Washout | Chorused repeats smeared by a spring inside the loop |
| DUB Orbit Dub | Dub echo that spirals round your head, 1/8 of a turn per repeat (headphones) |
| DUB Steppers | Straight quarter notes, dark and driven, under a moving bass |
| DUB Melodica Hall | Long dotted quarters in a big dark spring |
| DUB Siren Tail | A band-pass that rises and falls over two bars of repeats |
| SLAP Rockabilly | One tape slap at 115 ms, in the middle |
| SLAP Thin Doubler | A 34 ms double on the other side: widens a mono part |
| SLAP Tin Alley | Short, boxy repeats, like a metal walkway |
| SLAP Spring Slap | A surf slap into a dripping spring |
| TAPE Tape Echo | Dotted-eighth tape echo, darkening and wobbling |
| TAPE Lo-Fi Tape | Heavy wobble and downsampling on worn tape |
| TAPE Seasick Tape | Drifting pitch and time, light downsampling |
| TAPE Slow Tide | A 900 ms glide: move the delay time and the repeats take a second to get there, warping on the way |
| TAPE Dusty 45 | Worn tape with vinyl crackle echoing along with the repeats |
| TAPE Bucket Brigade | Quarter-note analog-style repeats, no filter: the BBD does the darkening |
| TAPE Bad Ground | Worn gear with 60 Hz mains buzzing in the loop (turn Age down for a cleaner drone) |
| TAPE Rain on the Roof | A shower of fine noise behind the echoes, swelling on a four-bar LFO |
| TAPE Four Track | Eighth notes off a worn home recorder |
| TAPE Cold BBD | Dull, slightly chorused analogue repeats |
| TAPE Night Radio | Narrow repeats with air drifting in and out behind them |
| WIDE Half Crossed | Cross at 55%, so the repeats lean across the stereo instead of snapping side to side |
| WIDE Slow Halo | Chorused quarter notes circling slowly (about 8 s a turn) in a still spring room |
| WIDE Chorus Wash | Quarter-note repeats that widen and smear |
| WIDE Flange Spiral | Repeats spiral into a jet flange |
| WIDE Breathing Flange | Flanger depth swelling over 2 bars |
| WIDE Phase Garden | Each repeat is phased a little more than the last |
| WIDE Satellite | Repeats on a four-bar orbit round your head (headphones) |
| WIDE Tape Curtain | Half notes on two heads, wide apart, softly chorused |
| WILD Octave Climb | Each repeat adds an octave above (50% Pitch Mix) |
| WILD Down the Well | Each repeat drops an octave |
| WILD Backwards Fifths | Reverse with a fifth stacked on each repeat and a touch of chorus |
| WILD Spiral Staircase | Every repeat an octave up and a sixth of a turn round, counter-clockwise |
| WILD Barber Pole | +25 Hz frequency shift at high feedback: endlessly rising |
| WILD Siren Sweep | Ringing band-pass repeats that decay slowly: sweep Cutoff |
| WILD Self-Oscillation | 110% feedback into a ringing band-pass: play Cutoff like an instrument |
| WILD Ring Machine | Every repeat rings a little further from the note |
| WILD Octave Cellar | Repeats that sink by octaves into a spring |
| WILD Reverse Halo | Backwards half notes with a shimmer of the octave above |
| WILD Fourths Ladder | Each repeat is a fourth higher, for single notes |
| BEAT Triplet Machine | A quarter note against its triplet, heads spread across the stereo |
| BEAT Auto-Wah Echo | Ringing band-pass that opens the harder you play |
| BEAT Sample & Hold | Random filter steps every 1/16, different on each side |
| BEAT Crushed Repeats | High-passed, bit-crushed dotted-sixteenths |
| BEAT Sixteenth Ghosts | Light sixteenths in the gaps of a beat |
| BEAT Three Over Four | Triplets and straight eighths at once |
| BEAT Hat Scatter | Fast high repeats whose tone jumps about |
| BEAT Gated Fuzz Room | Fuzzy dotted sixteenths that duck under the hits |
| HAND Dub Throws | Silent until you hold Throw, then a long tape-and-spring tail that tucks under the track |
| HAND Spring Throws | Hold Throw: a quarter-note tail drenched in spring |
| HAND Octave Throws | Hold Throw: what you catch climbs away by octaves |
| HAND Crushed Throws | Hold Throw: a rattling crushed sixteenth |
<!-- /bank -->

2.3 balanced the 32 programs it had: only the repeats were changed (Mix
and Limit), so the track itself stays put as you flip through. Ducked Dub is quieter by design, because its repeats wait
for a gap, and Self-Oscillation and Dub Throws are a little louder than the rest. A song made before 2.3 keeps its own
settings.

Every program sets the Swirl controls (off, apart from Orbit Dub, Slow Halo, Satellite and Spiral Staircase), so changing program never leaves one
spinning.

(The programs do not set Display; it stays as you leave it.)

## Tips

- **Dub throws:** Send on Throws, then hold Throw over a snare or the last word of a line. Load Dub Throws to start. With Duck up, the tail stays out of the way of the track and rises in the gaps.
- **Throw and hold:** throw a hit, then switch Freeze on while it is still ringing. That one hit loops for as long as you like.
- **Self-oscillation:** Feedback above 100%, or Resonance near full with Feedback above ~75%, then ride Cutoff. Drive and Limit shape how it sounds when it takes off; Feedback back below 100% lets it die away.
- **Pitch warps:** in Free mode, sweep Time while repeats are playing.
- Changing FX Type (or Pitch Mode) restarts that stage from silence, so the switch is clean but its tail is cut.
- **Shimmer:** Pitch +12, Pitch Mix 40–60%, Feedback 70%+, LP filter around 6–8 kHz to stop the climb at the top.
- **Make it old:** Noise 30–50% with Hiss, Character on Tape, Age 60+, Cutoff down around 2.5 kHz. The bed goes through the filter with the repeats, so closing the filter darkens the hiss too.
- **Crackle that plays in time:** Noise Type Crackle with Feedback 60%+ — each click lands in the delay and comes back round, so the noise picks up the tempo.
- **Noise as an effect, not a floor:** LFO › Noise at +60% with a synced LFO on 2 or 4 bars, Noise itself near 0: silence between swells, a wash on top of them.
- **Tape stop:** Glide up around 1.5 s, then drop Time a long way while repeats are playing. The pitch slides down over a second instead of jumping.
- **Dub throws that land in time:** Glide at Instant with Time Mode on Sync. Changing division is then a clean cut, not a warp, so a throw stays on the grid.
- **Stereo that moves:** Cross around 40–60% with Feedback 70%+. Each repeat only half swaps, so the pattern walks across the image over several passes instead of flipping.
- **Echoes that walk round you:** Swirl 100%, Mode Echo, Rate 1/8 turn, Width 0, on headphones. Small steps (1/24, 1/16) make a slow spiral; 1/3 and 3/8 scatter the repeats round the circle.
- **A rotating ping-pong:** Ping-Pong on, Swirl 100%, Width 180°, Mode Sync at 2 or 4 bars.
- **Two delays in one:** Ping-Pong off with Head 2 up and Head 2 Pan hard over. The sides stop talking to each other, so you get two independent rhythms, one per speaker.

## The animated display

Nothing in an MPC skin can animate on its own, so anything that moves with the audio has to arrive as a parameter
value. Undertow uses 65 parameters for that: "Level" for the tube and "Echo 1".."Echo 64" for the echo trail in
the side panel of the TIME page. The plugin writes them and tells the host, which is what makes the screen follow
the sound.

The trail is 64 bars running down the panel, each as wide as the loudest repeat in one slice of time. The window is
**two delay times** long, so a steady pattern of echoes stands still and shrinks in place as it decays. The brightest
bar is the newest one, sweeping down like a scope.

Each bar is also **coloured by which head fed it**: cyan for head 1, amber for head 2, pale green where both
land together. The two heads' contributions are measured separately as they come off the tape, so turning Head
Ratio slides the amber peaks between the cyan ones while you watch. Freeze stops the pattern shrinking; Reverse, Wobble and pitch modulation all show up in it. The
bars show the repeats before Mix, so you can watch an echo build with the mix down and then throw it in.

Those host calls happen on the audio thread, so they are kept cheap: the tube is sent at most 25 times a second
and only when its brightness step changes, and the trail sends two bars per slice (the finished one and the
newly lit one), about 15 to 20 a second. All 65 are marked not automatable and are left out of saved state, so
they should not reach automation lanes or projects.

The SWIRL page's orbit is one more parameter, "Orbit": the dot's position round the listener (32 steps, and a
second set of 32 with the tail the other way for Counter). It is sent at most 25 times a second and only when the
dot moves, and not at all while Swirl is 0.

The **Display** switch (on SWIRL) turns all of it off: no host calls at all, the tube is drawn as
painted, and the bars and the orbit dot are hidden.

## Level matching

Effects that cancel or notch frequencies (chorus, flanger, phaser, ring mod, and the pitch shifter's crossfades)
remove energy from tones on every pass: measured on a sustained chord, they lost an extra 4–9 dB per repeat.
Undertow measures the signal going into the pitch and FX stages and coming out of them (40 ms, stereo-linked)
and makes up the difference, within ±12 dB, so trails last as long with an effect as without one. The filter is
not level-matched: a low-pass darkening the repeats as they decay is part of the sound. While LFO › Pitch is in use
the level match averages over 150 ms instead of 40 ms: the moving shifter's changing latency would otherwise
make it boost the start of every repeat, enough to keep the loop going on its own.

## How the limiting works

Every stage inside the loop is held to about unity gain (the filter's resonant peak may reach +3.5 dB at full
Resonance), so Feedback behaves predictably whatever filter and effect you pick.

The drive stage is always in the loop and its output is bounded, so even at 120% feedback the repeats cannot grow
without limit. The repeats then pass a stereo-linked limiter (0.3 ms attack, 80 ms release) with a −3 dBFS ceiling
and a soft knee, and the final output has a soft knee from −1 dBFS that never passes −0.1 dBFS. The dry signal is
not limited, so quiet repeats sound natural and only loud ones are clamped. Nothing adds latency.

### What the Limit knob actually does

The ceiling never moves. **Limit is the gain going in, not the level coming out** — 0 to +18 dB ahead of a
limiter that is always set to −3 dBFS. In compressor terms, turning it up lowers the threshold and adds makeup
gain in the same gesture, which is why it reads as a volume control until the repeats reach the ceiling and then
turns into a sustain control.

With a quiet source, where nothing comes near −3 dBFS, it is pure gain and the tail decays exactly as it would
have (250 ms delay, Feedback 65%, peak of each repeat):

| Limit | repeat 1 | repeat 5 | decay |
|---|---|---|---|
| 0 % | −22.2 dB | −37.2 dB | 15.0 dB |
| 30 % | −16.8 dB | −31.8 dB | 15.0 dB |
| 60 % | −11.4 dB | −26.4 dB | 15.0 dB |
| 100 % | −4.2 dB | −19.2 dB | 15.0 dB |

With a loud source the ceiling bites, and the same knob flattens the tail instead:

| Limit | repeat 1 | repeat 2 | repeat 3 | repeat 5 |
|---|---|---|---|---|
| 0 % | −3.7 dB | −6.9 dB | −10.3 dB | −17.3 dB |
| 30 % | −3.0 dB | −3.2 dB | −4.9 dB | −11.9 dB |
| 60 % | −3.0 dB | −3.0 dB | −3.0 dB | −6.5 dB |
| 100 % | −3.0 dB | −3.0 dB | −3.0 dB | −3.0 dB |

At 100% the first five repeats are all pinned at the ceiling: 13.6 dB of decay flattened to nothing, so the
echoes hang rather than fade.

Three things worth knowing. It is the safety net above 100% Feedback — the ceiling is what the growing repeats
run into. It works on the wet signal only, so turning it up shifts the balance against the dry even though you
have not touched Mix. And the 80 ms release is slow enough that percussive material at high settings will
audibly breathe, which is either the point or a reason to back off.

## Not implemented yet

- A noise bed with its own filter, independent of the loop filter
- A VST3 or AU build for desktop DAWs (the code is portable; only the plugin wrapper is MPC-specific)

## On the MPC Sample (Knob FX)

From 2.2, Undertow runs on the MPC Sample (firmware 1.4 or later) as a Knob FX, listed as
**Undertow** at the bottom of FX Select. The MPC Sample has no plugin screen, so six parameters
sit on its three knobs:

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Time | Feedback | Mix |
| **SHIFT held** | Cutoff | Space | FX Type |

Time steps through note values, because Time Mode stays on Sync; push Feedback past 100% for
dub self-oscillation (the limiter keeps it in check). On SHIFT, Cutoff sweeps the low-pass filter
in the loop, Space adds the spring reverb, and FX Type picks what lives in the feedback loop
(chorus, flanger, phaser, bitcrush, downsample, ring mod, fuzz) at FX Amount 50%. Everything else
stays at the first program, Dub Echo: ping-pong, LP filter at Resonance 35%, Drive 25%, Digital
character, no pitch shift. Since 2.2 Cutoff's value text carries its unit ("1.8 kHz") so the
knob shows it; Feedback, Mix and Space show without their % sign on the MPC Sample.

To install, copy the plugin folder into `VST2 Plugins` on the MPC Sample's microSD card in SD
Card Access mode, and turn on MIDI Config → Dev Enhancements (Beta) → Custom Plug-In Support.

## CPU

Per sample: one delay read per channel, a state-variable filter, the pitch stage (two interpolated taps, or an
8-section allpass Hilbert transformer), the selected effect, two saturators, the reverser and the limiter.
Filter, phaser, level-match and modulation updates (cutoff, FX Amount, pitch) run every 16 samples; the LFO, envelope
follower, ducking and time modulation run per sample with no transcendental functions.
The spring reverb costs about three times the rest of the plugin while Space is above 0 (36 allpass stages per side);
at 0 it is skipped. Head 2 is one extra read per sample, and the display four comparisons, which is nothing. Noise costs a few percent more than the rest of the plugin put together while it is above 0, except Hum, which costs about 20% more (four polynomial sines a sample, per channel); all of them are free at 0. Glide and Cross cost nothing measurable - a one-pole re-timing and two multiply-adds a sample. Swirl adds about a quarter to the plugin's base cost while it is above 0 (measured on the desktop: 0.17% → 0.21% of one core). That is four short interpolated delays, four one-pole filters and some ramps a sample; its sines, cosines and exponentials are worked out every 16 samples. At 0 it is skipped. Memory is about 2.5 MB per instance (5 s delay and 2 s reverse buffer, stereo, at 44.1 kHz).

## Skin

`ui.json` lays the pages out in the SDK's banks layout, and the build generates the skin from it. The pictures in
`assets/` are cut from the artwork in `art/` (panel, tube, logo and knob by Groundswell) by `art/make_art.py`. After
changing either, run `/usr/bin/python3 plugins/Undertow/art/make_art.py` and build. The panel up to 2.2 is in the git
history.

## Licence

MIT. See the repository's LICENSE. Uses the MPC Plugin SDK framework (MIT).

## Build

```
python tools/build.py plugins/Undertow
python tools/package.py plugins/Undertow
```

### On the computer

```
python tools/build.py plugins/Undertow --target desktop
```

builds `build/desktop/Undertow.vst`, a universal (arm64 + x86_64) ad-hoc-signed VST2 bundle, for a VST2 host
— FL Studio, Reaper, MPC Software. Logic will not load it: Logic takes Audio Units only, and there is no AU
build.

Where to put it is the part that catches people out. The two standard macOS VST2 folders are
`/Library/Audio/Plug-Ins/VST/` (all users, needs `sudo` to write) and `~/Library/Audio/Plug-Ins/VST/` (just
you). **Hosts do not necessarily search both.** FL Studio 2026, for instance, searches the system folder and
its own, but not the user one, even though it does search the user VST3 folder — so a plugin dropped in
`~/Library/Audio/Plug-Ins/VST/` is simply never looked at, and the rescan reports nothing rather than an error.
Either install system-wide:

```
sudo cp -R plugins/Undertow/build/desktop/Undertow.vst /Library/Audio/Plug-Ins/VST/
```

or add `~/Library/Audio/Plug-Ins/VST` to the host's plugin search paths (in FL Studio: Options → Manage
plugins → Plugin search paths), which needs no password and lets later rebuilds be a plain `cp`.

If a host does not list the plugin after a rescan, check its scan log before suspecting the build. FL Studio
writes one per run to `~/Documents/Image-Line/FL Studio/Support/Logs/`, and the `search path:` lines in it say
exactly which folders were looked at.

The DSP is identical to the MPC build, and **so is the panel**: the plugin draws the same six pages, from the
same `Plugin Skins/TUI.json` the MPC renders. Knobs turn on a drag (hold shift for fine, or use the scroll
wheel), switches take a click, Throw is on while the mouse is held down on it, and the tabs change page.
Two things do not come across: the MPC's fonts are not on a desktop machine, so labels are drawn in the system
face at the same size, and the big edit view you get from double-tapping a knob on the MPC is not drawn.

The echo trail, the tube and the swirl orbit animate on the computer too. The 66 display parameters (Level, Echo 1–64 and Orbit) are
reported as not automatable, so a well-behaved host keeps them out of its automation lists, and the panel will
not let you drag them.

Sync mode reads the host's tempo. If a host does not report one, Undertow falls back to 120 BPM rather than
failing, so a Sync patch that sounds like it is at the wrong tempo means the host is not sending it.
