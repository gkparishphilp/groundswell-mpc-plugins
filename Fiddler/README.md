# Fiddler

An XY-pad scratch effect for Akai MPC standalone hardware, by Groundswell.

Put it on a track. It keeps recording the last bar of whatever plays through it. Drag across the pad and you grab
that bar like a record: **X** is the record under your hand and **Y** is the crossfader. Scratch it, cut it with Y,
and let go: it spins back up to speed and then hands back to the live track. Press **Hold** and the needle stays
on the bar instead: it loops, on the grid, for as long as you like.

Fiddler is also the prototype of the scratch engine for **Cutbox**, a standalone scratch instrument (a Daisy Seed
with a fader and a platter). `src/scratch_core.h` has no MPC code in it and is written to move to the Daisy.

## How it works

```
track in ──┬──────────────────────────────────────────────── dry ─────────────┐
           └─► capture (the last 1/2, 1 or 2 bars, locked to the song)        │
                   │ moving X (or Hold) freezes it                            │
 Platter (X) ─► servo ─► rate ─► Hermite read of the loop ─► Tone ─► cut (Fader, Y) ─► Mix ─► Output
```

- **Capture.** Fiddler always records into a buffer sized from the song's tempo and time signature. When you
  grab the record, or press Hold, the loop is the last Length of audio before that moment. It starts playing at normal speed from
  its own start, which is exactly one Length behind "now", so the loop stays on the beat until you scratch it.
  The loop's join is crossfaded with the audio just before it, so playing through the end (forwards or
  backwards) does not click. Going from the live track onto the loop and back is a 10 ms crossfade.
- **Hold off: auto-grab.** Until you move X, you hear the live track, and the Fader cuts it, so it doubles as a
  transformer for anything. Move X more than 3 % of the pad and Fiddler grabs the last Length, at its start, and
  hands it your movement. Let go, and once the motor has the record back at normal speed it crossfades back to the
  live track. That puts you back where the song is now, the way a DJ's track carries on after a scratch. A tap
  somewhere else on the pad, and the small sideways drift of a finger cutting with Y, do not grab.
- **Hold on.** The loop stays frozen after you let go and keeps playing, for scratching over a beat. Pressing
  Hold during an auto-grab keeps the record where your hand has it.
- **The platter, not a needle.** X does not jump the playhead to a spot in the bar. The first movement grabs the
  record wherever it is, and only the movement from there counts, the way a hand lands on a spinning record. The
  whole pad width is one beat of record. If X jumps more than 20 % in one step (your finger lands somewhere
  else), that is a new grab, not a fast scratch.
- **The servo.** The touch screen reports the pad 30 to 60 times a second, in steps. Writing those steps
  straight into a read position would click on every one. Instead (the SC1000 recipe from Cutbox's
  `DESIGN.md`), each step is spread over the time since the last one, and the hand's position becomes a target.
  The distance to it becomes a playback rate, and the rate is smoothed. The servo runs every 32 samples
  whatever the MPC's block size, and the rate is interpolated across each tick, so the pitch never steps. Its
  stiffness follows how often the steps arrive: tight for the pad, gentler for a slowly turned knob.
- **Letting go.** The pad does not report a lifted finger, so Fiddler counts the hand as gone when X has not
  moved for **Let Go** ms. Until then a still hand holds the record still, as it would on vinyl. After that, a
  motor brings it back to normal speed in **Motor** ms (constant torque: from a standstill in Motor ms, from a
  backwards spin in longer). Set Let Go to its maximum (**Never**) for the Hold-style alternative: the record stays
  where your hand left it until you move it again. To play on from there, turn Hold off and on. With Hold off,
  Never counts as 2 s, so an auto-grab always goes back to the live track.
- **The cut.** Y is a gate, not a volume control. It is open at the top of the pad and cut in the bottom 30 %
  (the darker band). **Curve** shapes the edge, from a long fade (0 %) to a switch with a 2 % cut-in (100 %).
  The switch closes in about 4 ms and never clicks: it is slew-limited, then smoothed.

## Controls

| # | Name | Range | What it does |
|---|---|---|---|
| 0 | Output | −24 to +6 dB | Output level. |
| 1 | Mix | 0–100 % | Dry track against the scratch. At 100 % (the default) you hear only the scratch and its cuts. |
| 2 | Platter | 0–100 % | X: the record under your hand. Also on the Q-Links and the MPC Sample's knob 1. |
| 3 | Fader | 0–100 % | Y: the crossfader. 100 % is open; below about 30 % is cut. |
| 4 | Hold | Off / On | On: freeze the captured bar and keep playing it. Off: the live track, until you move the Platter, which grabs the bar until you let go. |
| 5 | Length | 1/2 Bar, 1 Bar, 2 Bars | How much is captured, from the song's tempo and time signature (120 BPM 4/4 if the MPC gives none). Changing it while held re-slices what was captured. |
| 6 | Motor | 20–3000 ms | Time for a released record to get from a standstill back to normal speed. |
| 7 | Let Go | 30 ms – Never | How long X must stay still before your hand counts as gone. Raise it for knob scratching; Never keeps the record stopped under your hand. |
| 8 | Curve | 0–100 % | Crossfader curve: long fade to sharp switch. |
| 9 | Tone | 400 Hz – Open | Lowpass on the scratch, for a duller, dustier record. |

**Programs:** Baby Scratch, Chirps, Transformer (1/2 bar), Slow Motor, Knob Platter (Let Go 600 ms, for the
Q-Links), Hand Brake (Let Go Never), Dusty Vinyl (2 bars, Tone 4.5 kHz, a softer curve). Every program leaves Hold
off, so loading one never freezes anything.

## Playing it

- **Baby scratch:** rub the pad left and right near the top. Let go and the track carries on. Turn Hold on
  first to stay on the loop.
- **Chirps:** drag across and dip into the dark band at each end of the stroke.
- **Forward scratch:** drag right with the Fader open, then drag back through the dark band so only the push
  is heard.
- **Transformer:** with Length at 1/2 Bar, drag slowly right while tapping into and out of the dark band. (One
  finger does both, so X moves a little with each tap. On a knob or the Q-Links the two are separate.)
- **Spin-backs:** a quick flick left, then let go. The record runs backwards and the motor pulls it round.
- **On a knob:** use the Knob Platter program. A knob reports less often than a finger, so the servo is softer
  and Let Go is longer, which makes a Q-Link a slower, heavier platter.

## Touch screen and Q-Links

One page, **SCRATCH**. The left half is the XY pad; the right half has two columns of four:

- Record: Hold, Length, Motor, Let Go
- Cut and level: Curve, Tone, Mix, Output

Q-Links (Bank Direction Column): the first column is the performance bank, **Platter, Fader, Hold, Mix**, so a
4-knob MPC's first bank plays the whole scratch. The second column is empty (the pad is two columns wide), and the
third and fourth match the controls beside them. Program-mode Q-Links: Platter, Fader, Hold, Mix, Motor, Let Go,
Curve, Tone, Length, Output.

⚠️ **The XY pad is untested on hardware.** Akai documents the full-format `XYPad` widget as "less tested"
(`docs/ui-reference.md` 6.14), and the SDK's previewer draws it as a placeholder. Fiddler's pad is bound to Platter
(X) and Fader (Y) with a round puck. What only an MPC can show: which way its Y runs (Fiddler assumes up is 100 %),
how often it reports a moving finger, and whether it jumps to a new touch or drags from the puck. If Y runs the
other way, the fix is one line in `skin/make_skin.py`. If the pad does not draw at all, the knobs and Q-Links still
play it.

There is no artwork, by design: plain panel colours, the UI kit's amber knobs, switches and faders, and a
generated puck. `skin/make_skin.py` builds `skins/` from `ui.json` (through the SDK's `gen_ui.py`) and adds the pad.
Run it before `tools/build.py` whenever the parameter list or layout changes:

```
python3 plugins/Fiddler/skin/make_skin.py     # needs Pillow and one earlier build (build/params.json)
python3 tools/build.py plugins/Fiddler
```

## MPC Sample (Knob FX)

| Knob | Knob | SHIFT + knob |
|---|---|---|
| 1 | Platter | Hold |
| 2 | Fader | Motor |
| 3 | Mix | Length |

It's a rough scratch on knobs: rock knob 1 to scratch and use knob 2 as the cut. SHIFT + knob 1 turns Hold on, to
stay on the loop. The MPC Sample has no screen for Let Go, so you get the default 120 ms. Stop turning for longer than that and
the record spins back up.

## FL Studio (desktop VST2)

`python3 tools/build.py plugins/Fiddler --target desktop` builds `build/desktop/Fiddler.vst`. The fork's AppKit
editor draws the knobs, switches, faders and captions, but **not the XY pad**. It has no XYPad widget (nor the
plain colour panels), so the left half of the window is empty. To scratch in FL, automate or MIDI-learn Platter and
Fader, or map them to FL's own XY controller. The audio is identical.

## Tests

```
mkdir -p tests/build && clang++ -std=c++17 -O2 -I../../framework tests/fiddlertest.cpp -o tests/build/fiddlertest
tests/build/fiddlertest           # run from plugins/Fiddler; writes build/scratch-demo.wav
python3 plugins/Fiddler/tests/render_demo.py   # the same script through host_sim: build/scratch-demo-hostsim.wav
```

`fiddlertest` checks:

- thru is bit-exact;
- Hold plays exactly the previous bar, sample for sample, on the grid;
- with Hold off, moving the Platter grabs the record, and Fiddler goes back to the live track (bit-exact again)
  after Let Go and Motor, with no click either way. Fader cuts with sideways drift and a tap far away do not grab,
  and Hold during a grab keeps the record where it is;
- the loop join does not click;
- 60 Hz pad steps give a smooth rate (the largest change per 0.73 ms tick is about 1 % of the peak), with about
  28 ms from hand to record. 20 Hz knob steps are smooth too, at about 80 ms;
- scratching a sine through four reversals a second gives no clicks;
- the feel is the same at 32- and 512-sample host blocks;
- a still hand holds the record, and the motor is half way at half the Motor time and back to 1x by the end of it;
- Never keeps the record stopped;
- a 40 % jump re-grabs instead of whipping the record;
- the cut does not click at either curve, is silent when closed, and the switch closes in about 4 ms;
- the captured length is right at 90 BPM;
- a project loaded with Hold on waits for a whole bar before freezing.

The demo is 4 s of drums, then Hold: the held bar plays on, then baby scratches, a let-go, chirps, and
transformer cuts on forward pushes, all from a hand sampled at 60 Hz.

## Limits

- With Hold on, after scratching, the loop is wherever you left it, not back on the beat. There is no re-cue to
  the grid yet; toggle Hold to re-capture. With Hold off, the return to the live track puts you back on the beat
  but jumps to it.
- Auto-grab needs a whole Length recorded first: in the first bar after loading, moving X does nothing.
- Fast scratches are not band-limited: above about 4× speed the Hermite read aliases, as a cheap sampler would.
  Tone tames it.
- Capture is the last Length before Hold, not the last whole bar line to bar line. It is on the beat because it is
  exactly one Length behind.
- A project saved with Hold on comes back playing the live track until a whole Length has been recorded, then
  freezes that.
- One finger drives both axes on the pad, so X and Y always move together a little. On the Q-Links or knobs they
  are independent.
- No hysteresis on the cut. A touch pad is not noisy; Cutbox's real fader will want it (`faderopenpoint` /
  `faderclosepoint`).
- The longest loop is 12 s (2 bars of 4/4 at 40 BPM). Longer bars are clamped.

## CPU and memory

Two Hermite reads per sample (four during the last 6 ms of the loop), a gate and a one-pole. The servo costs
nothing per sample. It measures 0.03–0.04 % of one desktop core. On an MPC expect well under 1 % of a core. The
capture buffer is 12 s of stereo float, allocated in `prepare()`: about 4.3 MB at 44.1 kHz.

## For Cutbox

`src/scratch_core.h` is plain C++17 with no MPC types:

- `CaptureBuffer`: the ring, the freeze, and the seamless loop read.
- `ScratchServo`: hand to rate. Call `hand(x)` with a fader position, or `setTouched()` from a platter's touch
  sensor; `tick(n)` once per Daisy block.
- `CutGate`: the crossfader.

Its `hermite()` is the same polynomial as `daisysp::DelayLine::ReadHermite`. Values to retune by ear on hardware,
as `DESIGN.md` says:

- `stiffness`, `gainMin` and `gainMax`: with a fader read every block, the gain sits at `gainMax`;
- the 2 ms cut ramp (the SC1000 uses 20 ms);
- the cut edge at 30 %.

## Build

```
python3 plugins/Fiddler/skin/make_skin.py
python3 tools/build.py plugins/Fiddler
.sdk-tools/host_sim plugins/Fiddler/build/native/fiddler.dylib test --wav plugins/Fiddler/build/test.wav
```

## Licence

MIT. Original design. The position-error servo follows the SC1000's published approach as described in Cutbox's
`DESIGN.md`; no code was taken from it.
