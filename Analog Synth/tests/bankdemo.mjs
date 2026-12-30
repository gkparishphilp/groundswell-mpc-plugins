// Renders the whole factory bank as one WAV, so the bank can be judged by ear
// before anybody installs the plugin — which is the acceptance gate
// DESIGN-mpc-synth.md names: "GK plays the factory bank."
//
// Not a test. It asserts nothing and it decides nothing; it exists so that
// "here is what it sounds like" is a command rather than a session of mine
// that has scrolled away. Each program plays a phrase chosen to show what the
// patch is for.
//
//   node plugins/Analog Synth/tests/bankdemo.mjs        (from the SDK root)
//   -> plugins/Analog Synth/build/analog-synth-bank.wav
// FROM=36 renders only the programs from that number on (1.4's), to analog-synth-new-programs.wav.
//
// It needs tests/build/render, which `node --test plugins/Analog Synth/tests/analog-synth.test.mjs`
// builds for you.
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
const BIN = "plugins/Analog Synth/tests/build/render", SR = 48000;
const SCR = fs.mkdtempSync(path.join(os.tmpdir(), "analog-synth-bank-"));
const s = (sec) => Math.round(sec * SR);

// A phrase per program, chosen to show what the patch is for.
// [note, vel, onSec, offSec]
const chord = (notes, on, dur, vel = 100) => notes.map((n) => [n, vel, on, on + dur]);
const seq = (notes, start, step, dur, vel = 105) =>
  notes.map((n, i) => [n, vel, start + i * step, start + i * step + dur]);

const PHRASES = {
  "Init":        seq([60, 64, 67, 72], 0.1, 0.45, 0.4),
  "Fat Bass":    [...seq([36, 36, 43, 36, 48, 36], 0.1, 0.3, 0.22, 118)],
  "Acid Line":   seq([40, 52, 40, 43, 47, 40, 52, 51], 0.1, 0.19, 0.16, 120),
  "Warm Pad":    [...chord([53, 57, 60, 64], 0.1, 2.3, 85), ...chord([51, 55, 58, 63], 2.5, 2.4, 85)],
  "Hollow Lead": seq([64, 67, 71, 72, 71, 67], 0.1, 0.33, 0.3, 112),
  "Rubber Keys": [...chord([60, 64, 67], 0.1, 0.8, 95), ...chord([57, 60, 64], 1.1, 0.8, 80),
                  ...chord([55, 59, 62, 66], 2.1, 1.6, 105)],
  "Ring Bell":   seq([72, 79, 76, 84], 0.1, 0.7, 0.5, 110),
  "Wind":        chord([48], 0.1, 4.2, 100),
  "Sync Stab":   [...chord([40, 47, 52], 0.1, 1.9, 115), ...chord([38, 45, 50], 2.1, 1.9, 115)],
  "Sweep Drone": [...chord([36, 48, 55], 0.1, 3.9, 105)],
  "Sub Bass":    seq([33, 33, 36, 31], 0.1, 0.54, 0.5, 105),
  "Reese Bass":  seq([33, 36, 31, 33], 0.1, 0.8, 0.85, 105),
  "FM Bass":     seq([33, 45, 33, 36, 40, 33, 43, 45], 0.1, 0.268, 0.2, 112),
  "Wobble Bass": seq([33, 36], 0.1, 1.6, 1.5, 110),
  "Saw Lead":    seq([69, 72, 76, 74, 72, 67, 69], 0.1, 0.4, 0.42, 108),
  "Robot Lead":  seq([57, 60, 57, 64, 62, 60], 0.1, 0.27, 0.25, 112),
  "Hoover":      seq([57, 60, 55, 57], 0.1, 0.7, 0.72, 112),
  "Breathy Flute": seq([72, 74, 76, 79, 76, 74], 0.1, 0.42, 0.4, 96),
  "Tine Keys":   [...chord([53, 60, 64, 69], 0.1, 1.2, 92), ...chord([52, 59, 62, 67], 1.5, 1.6, 100)],
  "Clav":        seq([45, 57, 45, 48, 57, 45, 50, 52, 45, 57], 0.1, 0.2, 0.13, 112),
  "Drawbar Organ": [...chord([57, 60, 64], 0.1, 0.9, 100), ...chord([55, 59, 62], 1.15, 0.9, 100), ...chord([57, 60, 65], 2.2, 1.0, 100)],
  "Soft Pluck":  seq([57, 64, 69, 72, 76, 72, 69, 64], 0.1, 0.268, 0.2, 100),
  "Kalimba":     seq([72, 76, 79, 84, 79, 81, 76, 72], 0.1, 0.268, 0.2, 100),
  "Glass Bell":  seq([72, 79, 83], 0.1, 0.8, 0.5, 95),
  "String Machine": [...chord([57, 64, 69, 72], 0.1, 1.9, 95), ...chord([53, 60, 69, 72], 2.1, 1.9, 95)],
  "Soft Brass":  [...chord([53, 57, 60, 65], 0.1, 0.45, 112), ...chord([55, 59, 62, 67], 0.75, 0.45, 100), ...chord([57, 60, 64, 69], 1.4, 1.5, 116)],
  "Breath Choir": [...chord([57, 60, 64, 69], 0.1, 2.0, 95), ...chord([55, 59, 62, 67], 2.2, 2.0, 95)],
  "Night Pad":   chord([45, 57, 60, 64], 0.1, 4.0, 95),
  "Shimmer Pad": chord([57, 60, 64, 71], 0.1, 4.2, 95),
  "Closing Pad": chord([48, 55, 60, 64], 0.1, 3.6, 95),
  "Gated Strings": [...chord([57, 60, 64, 69], 0.1, 2.0, 105), ...chord([53, 57, 60, 65], 2.2, 2.0, 105)],
  "Dotted Pulse": [...chord([45, 57, 64], 0.1, 3.8, 105)],
  "Octave Bounce": seq([57, 60, 64, 62], 0.1, 0.8, 0.7, 108),
  "Rave Stab":   seq([57, 57, 60, 55, 57], 0.1, 0.402, 0.2, 118),
  "Zap":         seq([48, 60, 43, 55], 0.1, 0.5, 0.2, 115),
  "Computer Talk": seq([60, 67], 0.1, 1.3, 1.1, 105),
  // 1.4
  "Supersaw":    [...chord([45, 57, 60, 64, 69], 0.1, 1.5, 105), ...chord([41, 57, 60, 65, 69], 1.7, 1.5, 105), ...chord([43, 55, 59, 62, 67], 3.3, 2.0, 112)],
  "Tearing Sync": seq([57, 64, 69, 67, 64, 72, 69], 0.1, 0.5, 0.52, 112),
  "Sync Bass":   seq([33, 33, 45, 33, 36, 40, 33, 43], 0.1, 0.268, 0.22, 115),
  "Wide Brass":  [...chord([53, 60, 65, 69], 0.1, 0.4, 115), ...chord([55, 62, 67, 71], 0.7, 0.4, 100), ...chord([57, 64, 69, 72], 1.3, 1.8, 120)],
  "Drifting Pad": [...chord([45, 57, 64, 67, 71], 0.1, 4.5, 95), ...chord([41, 57, 60, 64, 67], 4.8, 4.5, 95)],
  "Stacked Bass": seq([33, 33, 36, 33, 40, 38, 36, 31], 0.1, 0.4, 0.42, 112),
  "Solo Voltage": seq([57, 60, 64, 69, 67, 64, 65, 62, 64], 0.1, 0.42, 0.46, 105),
  "Transistor Radio": [...chord([57, 60, 64], 0.1, 0.5, 105), ...chord([57, 60, 65], 0.8, 0.5, 90), ...chord([55, 59, 62], 1.5, 1.0, 110)],
  "Thin Air":    [...chord([57, 64, 69, 72], 0.1, 3.0, 100), ...chord([53, 60, 69, 72], 3.2, 3.0, 100)],
  "Notch Tide":  chord([45, 57, 60, 64, 67], 0.1, 8.0, 100),
  "Stadium Pluck": seq([57, 64, 69, 72, 71, 64, 67, 60, 57, 64, 69, 76], 0.1, 0.268, 0.2, 110),
  "Old Poly Keys": [...chord([48, 60, 64, 67, 71], 0.1, 1.2, 95), ...chord([45, 60, 64, 67], 1.5, 1.2, 80), ...chord([50, 60, 65, 69], 2.9, 1.8, 105)],
};
const BANK = Object.keys(PHRASES);
// EACH PROGRAM'S LENGTH IS ITS OWN. Fixed lengths left up to a second of dead
// air in front of every gap, which on a bank demo reads as the patch having
// stopped working. So: the last note-off, plus that patch's own Amp
// Release (parameter 26, read from the plugin), plus a little for the chorus
// tail. A pad with a 1.6 s release gets the time it needs and a bass does not.
const dump = (prog) => JSON.parse(
  execFileSync(BIN, ["--dump", "--prog", String(prog)], { encoding: "utf8" }));

const parts = [];
const FROM = Number(process.env.FROM || 0);
const OUT = `plugins/Analog Synth/build/${FROM ? "analog-synth-new-programs" : "analog-synth-bank"}.wav`;
for (let p = FROM; p < BANK.length; p++) {
  const name = BANK[p];
  const release = dump(p)[26] / 1000;
  const lastOff = Math.max(...PHRASES[name].map(([, , , off]) => off));
  const secs = lastOff + release * 1.05 + 0.1;
  const out = `${SCR}/demo${p}.f32`;
  const argv = ["--out", out, "--sr", String(SR), "--frames", String(s(secs)),
                "--prog", String(p), "--bpm", "112", "--playing"];
  if (process.env.TRIM) argv.push("--set", `0=${process.env.TRIM}`);   // peaks with the clipper out of the way
  for (const [n, v, on, off] of PHRASES[name]) argv.push("--ev", `${n},${v},${s(on)},${s(off)}`);
  execFileSync(BIN, argv, { stdio: "pipe" });
  const b = fs.readFileSync(out);
  const x = new Float32Array(b.buffer, b.byteOffset, b.byteLength / 4);
  parts.push(x);
  fs.rmSync(out);
  console.log(`${String(p).padStart(2)} ${name.padEnd(13)} ${secs.toFixed(2)}s  (release ${(release*1000).toFixed(0)} ms)  peak ${x.reduce((m, v) => Math.max(m, Math.abs(v)), 0).toFixed(3)}  rms ${Math.sqrt(x.reduce((a, v) => a + v * v, 0) / x.length).toFixed(3)}`);
}

const GAP = s(0.25) * 2;   // 0.25 s between programs
const total = parts.reduce((a, x) => a + x.length, 0) + GAP * (parts.length - 1);
const all = new Float32Array(total);
let at = 0;
for (const [i, x] of parts.entries()) { all.set(x, at); at += x.length + (i < parts.length - 1 ? GAP : 0); }

// 16-bit WAV, so it opens anywhere.
const frames = all.length / 2;
const buf = Buffer.alloc(44 + frames * 4);
buf.write("RIFF", 0); buf.writeUInt32LE(36 + frames * 4, 4); buf.write("WAVE", 8);
buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20);
buf.writeUInt16LE(2, 22); buf.writeUInt32LE(SR, 24); buf.writeUInt32LE(SR * 4, 28);
buf.writeUInt16LE(4, 32); buf.writeUInt16LE(16, 34);
buf.write("data", 36); buf.writeUInt32LE(frames * 4, 40);
let peak = 0;
for (const v of all) peak = Math.max(peak, Math.abs(v));
for (let i = 0; i < all.length; i++) {
  const v = Math.max(-1, Math.min(1, all[i]));
  buf.writeInt16LE(Math.round(v * 32767), 44 + i * 2);
}
fs.writeFileSync(OUT, buf);
console.log(`\n${(frames / SR).toFixed(1)}s, peak ${peak.toFixed(3)} -> ${OUT}`);
fs.rmSync(SCR, { recursive: true, force: true });
