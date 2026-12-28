# Sample Drums

A 16-pad sample player for Akai MPC standalone hardware and the MPC desktop software, by Groundswell.
Instrument, 0 in / 2 out, MIDI in. The sample member of the Groundswell drum family (Analog Drums, Digital
Drums, FM Drums, Sample Drums).

## Two ways to get sounds in

**From the host (grovr).** A host that runs the plugin as WebAssembly hands each pad its audio through
the SDK's `loadSample` call (slots 0-15 = pads 1-16; `docs/host-samples.md`). Importing, recording,
chopping and trimming are the host's: it sends the finished sound, and sends a pad again when you edit
it (other pads keep sounding). Once a host has handed over any audio the plugin plays only the host's
pads: an empty pad is silent, nothing repeats or slices, and the Kit knob reads **Host**. The plugin
does not keep host audio in its state; the host owns it and hands it over again after a project loads.
`tests/host_samples_test.cpp` checks this side.

**From folders (the MPC and the desktop software)**, as below. The MPC is a sampler in its own right,
so this is the lesser use; it is kept because it costs nothing and lets the plugin be tested anywhere.

## Kits

A kit is a folder of WAVs inside the plugin's own folder. Plugins on the MPC cannot open a file browser, so
this is how sounds get in: copy WAVs onto the MPC's drive.

```
Groundswell - VST - Sample Drums/Content/Kits/
  01 Analog 808/    01 Kick.wav  02 Snare.wav ...   up to 16 one-shots: pad 1 plays the first by name
  05 Break/         Break 96.wav                     ONE file: a loop, cut into Slices across the pads
```

- The **Kit** knob (1-16) picks the folder whose name starts with that number and shows its name.
- Up to 16 WAVs per folder, played across the pads in file-name order. Fewer than 16 repeat across the pads.
- A folder with exactly one WAV is a loop, cut into 4, 8 or 16 equal slices (**Slices**). Trim loops to
  whole bars.
- Mono or stereo, any sample rate, 16/24/32-bit. Files over 20 seconds are cut. `Content/Kits/README.txt`
  says the same for whoever opens the folder.
- New folders show up after the plugin is reloaded; new files in a folder load when Kit is turned to it.

**Starter kits**, rendered from our own drum plugins by `tools/make_kits.py` (nothing borrowed, 2.5 MB):
1 Analog 808 and 2 Analog 909 (Analog Drums, all 16 voices), 3 Digital (Digital Drums), 4 FM (FM Drums, with some of its Metal and Wood sounds),
5 Break (one bar of Analog Drums at 96 BPM, for slicing). Kits 6-16 are empty, for yours.

## Controls

| Page | Controls |
|---|---|
| KIT | Master, Kit, Slices, Accent (velocity → level); Kit Tune, Drive, Reverse (every sound backwards) |
| P 1-4 ... P 13-16 | per pad: Tune (±24 st), Length (how much of the sound plays; it fades over its last quarter), Level |
| PAN, MIX, CHOKE | per pad: Pan, and Choke group (pads in the same group 1-3 cut each other off) |

Pads are MIDI notes 36-51 (the map repeats every 16): the 16 standard drum pads (`docs/drum-pads.md`), which the starter
kits follow. **1.2 put the Digital and FM starter kits in that order**, so patterns written on those two play different sounds. Programs: Analog 808, Analog 909, Digital, FM (each
picks its kit; the hat pairs choke) and Break Slices.

Parameter order and ids are permanent: new parameters go at the end.

## How loading works

Files are never read on the audio thread. A background thread loads a kit when Kit is turned and the audio
swaps it in when it is ready (sounding pads stop). When a project or preset opens, its kit is loaded at once
on the MPC's UI thread, so it plays from the first note. In an offline render that runs faster than real
time, a Kit change in the middle of the render can take effect late.

## Not here yet

- Art; the tile is drawn from the controls.
- Slices are equal divisions, not detected from the transients.
- Multi-out and a desktop layout.
- In the web build there are no folders: with nothing handed over yet, every pad is silent.

## CPU

One interpolated read per sounding pad per sample: well under 0.1 % of a laptop core.

## Licence

MIT. Original code; the starter samples are renders of Groundswell's own plugins.
