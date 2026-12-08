// Renders the whole factory bank as one WAV, so the bank can be judged by ear
// before anybody installs the plugin — which is the acceptance gate
// DESIGN-mpc-synth.md names: "GK plays the factory bank."
//
// Not a test. It asserts nothing and it decides nothing; it exists so that
// "here is what it sounds like" is a command rather than a session of mine
// that has scrolled away. Each program plays a phrase chosen to show what the
// patch is for.
//
//   node plugins/Manta/tests/bankdemo.mjs        (from the SDK root)
//   -> plugins/Manta/build/manta-bank.wav
//
// It needs tests/build/render, which `node --test plugins/Manta/tests/manta.test.mjs`
// builds for you.
import { execFileSync } from "node:child_process";
import fs from "node:fs";
const BIN = "plugins/Manta/tests/build/render", SR = 48000;
const SCR = "/private/tmp/claude-501/-Users-gk-Projects-lobebo/0bfac2a8-aa20-4248-9eca-25d5ec97d948/scratchpad";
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
for (let p = 0; p < BANK.length; p++) {
  const name = BANK[p];
  const release = dump(p)[26] / 1000;
  const lastOff = Math.max(...PHRASES[name].map(([, , , off]) => off));
  const secs = lastOff + release * 1.05 + 0.1;
  const out = `${SCR}/demo${p}.f32`;
  const argv = ["--out", out, "--sr", String(SR), "--frames", String(s(secs)),
                "--prog", String(p), "--bpm", "112", "--playing"];
  for (const [n, v, on, off] of PHRASES[name]) argv.push("--ev", `${n},${v},${s(on)},${s(off)}`);
  execFileSync(BIN, argv, { stdio: "pipe" });
  const b = fs.readFileSync(out);
  parts.push(new Float32Array(b.buffer, b.byteOffset, b.byteLength / 4));
  fs.rmSync(out);
  console.log(`${String(p).padStart(2)} ${name.padEnd(13)} ${secs.toFixed(2)}s  (release ${(release*1000).toFixed(0)} ms)`);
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
fs.writeFileSync("plugins/Manta/build/manta-bank.wav", buf);
console.log(`\n${(frames / SR).toFixed(1)}s, peak ${peak.toFixed(3)} -> plugins/Manta/build/manta-bank.wav`);
