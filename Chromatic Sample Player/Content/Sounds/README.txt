Chromatic Sample Player sounds
==============================

Each folder here is one sound. The Sound knob (1-32) picks the folder whose name starts with that number, so
"13 My Piano" is Sound 13. 1-12 are the starter sounds; the built-in programs use them.

- Put the note each file was recorded at in its name: "My Piano C2.wav", "My Piano F#3.wav". C3 is middle C (MIDI
  note 60), as on the MPC. The last note name in the file name counts.
- No note in the name: the root note stored in the WAV is used, or else C3. So a single file with any name works, and
  plays at its own pitch on C3.
- Every key plays the file with the nearest note. One file is enough; one every 6 to 9 semitones sounds more natural.
- One file per note (no velocity layers), 32 files at most.
- Mono or stereo, any sample rate, 16, 24 or 32-bit WAV. Files longer than 60 seconds are cut.
- Loop points stored in the WAV are used when Loop is on Auto.

Copy folders in on the MPC's drive, inside "Groundswell - VST - Chromatic Sample Player/Content/Sounds", then turn the
Sound knob away and back to load them. The knob shows the names of new folders the next time the plugin is loaded.
