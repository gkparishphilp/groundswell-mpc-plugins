// Analog Synth's engine, N1 — DESIGN-mpc-synth.md, "How we decide it is right",
// tests 1-5 and 7. Tests 6, 8 and 9 belong to later phases; 9 is also what
// host_sim's own suite checks on every build.
//
// EVERY TEST HERE MEASURES. The thing being asked is whether a knob reaches the
// sound at all, and an assertion about the parameter list would pass with the
// whole engine disconnected — which is how grovr's mod envelope shipped inert,
// computed into locals and never pushed to env.set. So each test renders audio
// and looks at it.
//
// It drives tests/render.cpp, a renderer that only renders: no measurement, no
// judgement, no thresholds. Every bound below was READ OFF a measurement before
// it was written down, and the measured value is in the comment beside it, so a
// later change that moves a number says how far it moved.
//
//   node --test plugins/Analog Synth/tests/analog-synth.test.mjs     (from the SDK root)
//
// It compiles the renderer itself if the binary is missing or older than the
// source, so there is no build step to forget.

import { test } from "node:test";
import assert from "node:assert";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const PLUGIN = path.dirname(HERE);                  // plugins/Analog Synth
const ROOT = path.dirname(path.dirname(PLUGIN));    // the SDK root
const SRC = path.join(HERE, "render.cpp");
const BIN = path.join(HERE, "build", "render");
const PARAMS = path.join(PLUGIN, "build", "params.json");
const TMP = fs.mkdtempSync(path.join(os.tmpdir(), "analog-synth-"));

const SR = 48000;

// ---------------------------------------------------------------------------
// THE PARAMETER INDEXES ARE READ FROM THE BUILD, NEVER HARD-CODED HERE.
// The index is the identity a saved project refers to, so a test that looked
// them up by name would keep passing through a reorder that silently rewrote
// every saved patch. Instead the names below are asserted to sit at these
// indexes, which makes the reorder a failure.
// ---------------------------------------------------------------------------
const INDEX = {
  Level: 0, Pan: 1,
  "Osc1 Shape": 2, "Osc1 PW": 3, "Osc1 Level": 4,
  "Osc2 Shape": 5, "Osc2 PW": 6, "Osc2 Level": 7,
  "Osc2 Semi": 8, "Osc2 Fine": 9, "Osc2 Fixed": 10,
  "Sub Level": 11, "Sub Wave": 12, "Noise Level": 13, "Noise Colour": 14,
  FM: 15, Ring: 16,
  Filter: 17, Cutoff: 18, Reso: 19, Drive: 20, "Filter Env": 21, "Key Track": 22,
  "Amp Attack": 23, "Amp Decay": 24, "Amp Sustain": 25, "Amp Release": 26,
  "Filt Attack": 27, "Filt Decay": 28, "Filt Sustain": 29, "Filt Release": 30,
  Voices: 31, Glide: 32,
  // The standard MODS, MATRIX and FX tabs (framework/mpc_modfx.h), since 1.3.
  "LFO 1 Shape": 33, "LFO 1 Rate": 34, "LFO 1 Mode": 35, "LFO 1 Fade": 36,
  "LFO 2 Shape": 37, "LFO 2 Rate": 38, "LFO 2 Mode": 39, "LFO 2 Fade": 40,
  "Mod Attack": 41, "Mod Decay": 42, "Mod Sustain": 43, "Mod Release": 44,
  "Source 1": 45, "Source 2": 46, "Source 3": 47, "Source 4": 48,
  "Dest 1": 49, "Dest 2": 50, "Dest 3": 51, "Dest 4": 52,
  "Amount 1": 53, "Amount 2": 54, "Amount 3": 55, "Amount 4": 56,
  Chorus: 57, "Chorus Rate": 58, "Chorus Depth": 59, "Chorus Type": 60,
  Delay: 61, "Delay Time": 62, "Delay Fdbk": 63, "Delay Tone": 64,
  Reverb: 65, "Reverb Size": 66, "Reverb Tone": 67, "Pre-delay": 68,
  // 1.4
  Unison: 69, Detune: 70, Width: 71, Drift: 72, Sync: 73, "Sync Env": 74, "Filter Mode": 75, Open: 76,
  Legato: 77, "Vel>Level": 78, Warmth: 79, "Bend Range": 80,
};
const FILTER = { "12 dB": 0, Ladder: 1, Acid: 2, Growl: 3 };
const KINDS = Object.keys(FILTER);

// The continuous SHAPE knob's four landmarks. 100/3 rather than 33.3 because
// the blend is exact only on the thirds.
const SHAPE = { sine: 0, triangle: 100 / 3, saw: 200 / 3, pulse: 100 };

function ensureBin() {
  const srcAge = fs.statSync(SRC).mtimeMs;
  const cppAge = fs.statSync(path.join(PLUGIN, "src", "AnalogSynth.cpp")).mtimeMs;
  let binAge = -1;
  try { binAge = fs.statSync(BIN).mtimeMs; } catch { /* not built yet */ }
  if (binAge >= srcAge && binAge >= cppAge) return;
  fs.mkdirSync(path.dirname(BIN), { recursive: true });
  // -I framework ONLY. Adding -I framework/dsp makes libc++'s own
  // `#include <math.h>` resolve to the SDK's dsp/math.h, and the build dies
  // inside <cmath> complaining that std::floor does not exist.
  execFileSync("c++", ["-std=c++17", "-O2", "-I", path.join(ROOT, "framework"),
                       "-o", BIN, SRC], { cwd: ROOT, stdio: "pipe" });
}

let renders = 0;
// `sets` is {name: plainValue}; `events` is [[note, vel, onFrame, offFrame]],
// offFrame < 0 meaning "never released". `ccs` is [[controller, value, frame]]
// and `ats` is [[value, frame]] — the two global mod sources. `bpm`/`playing`
// drive the transport, which is the only way to reach the synced LFO modes.
// Returns the LEFT channel, or {l, r} with `stereo`.
function render({ sets = {}, events = [[60, 110, 0, -1]], frames = 24000, prog = null,
                  ccs = [], ats = [], bends = [], bpm = null, playing = false, stereo = false } = {}) {
  ensureBin();
  const out = path.join(TMP, `r${renders++}.f32`);
  const argv = ["--out", out, "--sr", String(SR), "--frames", String(frames)];
  // `prog` may be an array: each is applied in order, which is the only way
  // a SHORT program vector is observable (see render.cpp).
  for (const p of prog === null ? [] : [].concat(prog)) argv.push("--prog", String(p));
  if (bpm !== null) argv.push("--bpm", String(bpm));
  if (playing) argv.push("--playing");
  for (const [name, value] of Object.entries(sets)) {
    const i = INDEX[name];
    assert.ok(i !== undefined, `no parameter called "${name}"`);
    argv.push("--set", `${i}=${value}`);
  }
  for (const [note, vel, on, off] of events) argv.push("--ev", `${note},${vel},${on},${off}`);
  for (const [num, val, at] of ccs) argv.push("--cc", `${num},${val},${at}`);
  for (const [val, at] of ats) argv.push("--at", `${val},${at}`);
  for (const [val, at] of bends) argv.push("--bend", `${val},${at}`);
  execFileSync(BIN, argv, { cwd: ROOT, stdio: "pipe" });
  const b = fs.readFileSync(out);
  const inter = new Float32Array(b.buffer, b.byteOffset, b.byteLength / 4);
  const l = new Float32Array(inter.length / 2);
  for (let i = 0; i < l.length; i++) l[i] = inter[i * 2];
  if (!stereo) { fs.rmSync(out); return l; }
  const r = new Float32Array(inter.length / 2);
  for (let i = 0; i < r.length; i++) r[i] = inter[i * 2 + 1];
  fs.rmSync(out);
  return { l, r };
}

// What a program actually holds, asked of the plugin rather than of a second
// copy of the bank kept here — a copy would go stale the first time somebody
// voices a patch by ear, and would then be asserting against itself.
function dumpProgram(prog) {
  ensureBin();
  const out = execFileSync(BIN, ["--dump", "--prog", String(prog)],
                           { cwd: ROOT, encoding: "utf8" });
  const v = JSON.parse(out);
  assert.equal(v.length, 81, `program ${prog} dumped ${v.length} values`);
  return v;
}
// The live routes in a dumped program, as [slot, src, dst, amt].
const liveRoutes = (v) => [1, 2, 3, 4]
  .map((k) => [k, Math.round(v[INDEX[`Source ${k}`]]), Math.round(v[INDEX[`Dest ${k}`]]),
               v[INDEX[`Amount ${k}`]]])
  .filter(([, src, dst, amt]) => src !== MOD_SRC.Off && dst !== MOD_DST.Off && amt !== 0);

// ---------------------------------------------------------------------------
// N3's own vocabulary. These are INDEXES INTO THE CHOICE LISTS, which are as
// permanent as a parameter index: the list length normalises the stored value
// and the order gives it meaning. Spelled out here rather than read from the
// build for the same reason the parameter indexes are — a test that looked
// them up would keep passing through a reorder that rewrote every saved patch.
// ---------------------------------------------------------------------------
const MOD_SRC = {
  Off: 0, "LFO 1": 1, "LFO 2": 2, "Mod Env": 3, "Filt Env": 4, "Amp Env": 5,
  Velocity: 6, Key: 7, Random: 8, "Mod Wheel": 9, Aftertouch: 10,
};
const MOD_DST = {
  Off: 0, Pitch: 1, Cutoff: 2, Reso: 3, Level: 4, Pan: 5, Chorus: 6, Delay: 7,
  Reverb: 8, "LFO 1 Rate": 9, "LFO 2 Rate": 10, FM: 11, Ring: 12, "Osc1 PW": 13,
  "Osc2 PW": 14, "Osc1 Level": 15, "Osc2 Level": 16, Sub: 17, Noise: 18,
};
const MODE = { Free: 0, Retrig: 1, Sync: 2, "Sync Rtg": 3 };
// "Saw" is the falling one, which is what these tests were written around.
const LSHAPE = { Sine: 0, Triangle: 1, Saw: 3, Square: 4, "S&H": 5 };
// One Rate knob, 0..100: 0.02..30 Hz running free, and when synced the
// divisions, slowest first. The list is repeated so a test cannot ask the
// plugin what its own tempo means.
const hz = (f) => 100 * Math.log(f / 0.02) / Math.log(1500);
const DIV_BEATS = [32, 16, 8, 4, 3, 2, 1.5, 1.33333333, 1, 0.75, 0.66666667, 0.5, 0.375, 0.33333333, 0.25, 0.16666667, 0.125, 0.08333333, 0.0625];
const beats = (b) => 100 * DIV_BEATS.indexOf(b) / (DIV_BEATS.length - 1);
const DIV = { "1 bar": beats(4), "1/2": beats(2), "1/4": beats(1), "1/8": beats(0.5) };
// The chorus this synth had before 1.3, and which its programs still use.
const DUAL = { "Chorus Type": 3 };

// One route, as a `sets` fragment. Slot 1 unless asked, so most tests read as
// "this source, to that destination, this far".
const route = (src, dst, amt, slot = 1) => ({
  [`Source ${slot}`]: MOD_SRC[src], [`Dest ${slot}`]: MOD_DST[dst], [`Amount ${slot}`]: amt,
});

// A patch with nothing in the way: one saw, the filter wide, no envelope
// movement, no drive. Tests that are about ONE thing start here and change
// only that thing, so a failure cannot be somebody else's default.
const FLAT = {
  "Osc1 Level": 100, "Osc2 Level": 0,
  Filter: FILTER["12 dB"], Cutoff: 100, Reso: 0, Drive: 0, "Filter Env": 0,
  "Amp Attack": 1, "Amp Decay": 1, "Amp Sustain": 100, "Amp Release": 5,
  "Filt Attack": 1, "Filt Decay": 1, "Filt Sustain": 100, "Filt Release": 5,
};
const flat = (extra = {}) => ({ ...FLAT, ...extra });

// --- measurement ----------------------------------------------------------
function fftInPlace(re, im) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const ang = -2 * Math.PI / len;
    for (let i = 0; i < n; i += len) {
      for (let k = 0; k < len / 2; k++) {
        const c = Math.cos(ang * k), s = Math.sin(ang * k);
        const ur = re[i + k], ui = im[i + k];
        const half = i + k + len / 2;
        const vr = re[half] * c - im[half] * s, vi = re[half] * s + im[half] * c;
        re[i + k] = ur + vr; im[i + k] = ui + vi;
        re[half] = ur - vr; im[half] = ui - vi;
      }
    }
  }
}
// Hann-windowed magnitude spectrum. binHz = SR / 2 / spectrum.length.
function spectrum(x, off = 8000, n = 8192) {
  const re = new Float64Array(n), im = new Float64Array(n);
  for (let i = 0; i < n; i++)
    re[i] = (x[off + i] || 0) * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / (n - 1)));
  fftInPlace(re, im);
  const m = new Float64Array(n / 2);
  for (let i = 0; i < n / 2; i++) m[i] = Math.hypot(re[i], im[i]);
  return m;
}
const binHz = (m) => SR / 2 / m.length;
function rms(x, a = 8000, b = 16000) {
  let s = 0;
  for (let i = a; i < b; i++) s += x[i] * x[i];
  return Math.sqrt(s / (b - a));
}
const peakAbs = (x, a = 0, b = x.length) => {
  let p = 0;
  for (let i = a; i < b; i++) p = Math.max(p, Math.abs(x[i]));
  return p;
};
// Magnitude at one frequency (Goertzel), so a pitch can be asked about without
// a whole spectrum and without the bin grid rounding it.
function magAt(x, off, n, hz) {
  const w = 2 * Math.PI * hz / SR, c = 2 * Math.cos(w);
  let s1 = 0, s2 = 0;
  for (let i = 0; i < n; i++) { const s = (x[off + i] || 0) + c * s1 - s2; s2 = s1; s1 = s; }
  return Math.hypot(s1 - s2 * Math.cos(w), s2 * Math.sin(w)) / n * 2;
}
function centroidHz(m) {
  let num = 0, den = 0;
  for (let i = 1; i < m.length; i++) { num += i * m[i]; den += m[i]; }
  return den === 0 ? 0 : num / den * binHz(m);
}
// The loudest MIDI note in a short window, to a tenth of a semitone.
function pitchNote(x, off, n = 1024, lo = 36, hi = 90) {
  let best = -1, bn = 0;
  for (let note = lo; note <= hi; note += 0.1) {
    const m = magAt(x, off, n, 440 * Math.pow(2, (note - 69) / 12));
    if (m > best) { best = m; bn = note; }
  }
  return bn;
}
// The cutoff law, repeated here on purpose: a test that asked the plugin where
// its corner was could not catch the plugin moving it.
const cutoffHz = (kind, pct) =>
  (kind === FILTER["12 dB"] ? 120 + (pct / 100) ** 2 * 7000
                            : 18 + (pct / 100) ** 2 * 7182);

// ===========================================================================

test("the parameter indexes are where every saved patch expects them", () => {
  assert.ok(fs.existsSync(PARAMS),
    `${PARAMS} is missing — run: python3 tools/build.py plugins/Analog Synth`);
  const built = JSON.parse(fs.readFileSync(PARAMS, "utf8"));
  assert.equal(built.params.length, 81, "Analog Synth declares 81 parameters");
  assert.equal(Object.keys(INDEX).length, 81);
  for (const [name, i] of Object.entries(INDEX))
    assert.equal(built.params[i].name, name,
      `parameter ${i} is "${built.params[i].name}", not "${name}" — reordering ` +
      `parameters rewrites the meaning of every patch already saved`);
  // Parameter 0 is nudged by the host on every load, so it has to be harmless.
  assert.equal(built.params[0].name, "Level");
  assert.deepEqual(built.params[17].choices, KINDS);
  // Three sub waves, in grovr's own order, so N4's migration is an index
  // lookup. A choice parameter's stored value is normalised against the
  // LENGTH of this list, so adding a fourth after release would turn every
  // saved "Triangle" into something else.
  assert.deepEqual(built.params[12].choices, ["Square", "Triangle", "Sine"]);
});

// --- 1 ---------------------------------------------------------------------
test("1: every filter character passes audio, and cutoff opens it monotonically", () => {
  // Measured, 2026-12-07 (centroid in Hz at cutoff 20/40/60/80/100 %):
  //   12 dB   450  778 1198 1644 2092
  //   Ladder  297  502  813 1180 1591
  //   Acid    295  504  856 1300 1827
  //   Growl   289  468  761 1119 1536
  for (const name of KINDS) {
    const kind = FILTER[name];
    let last = 0;
    for (const pct of [20, 40, 60, 80, 100]) {
      const x = render({ sets: flat({ Filter: kind, Cutoff: pct, Reso: 10 }) });
      assert.ok(rms(x) > 0.02,
        `${name} at cutoff ${pct}% is silent (rms ${rms(x).toFixed(5)}) — ` +
        `a filter character that passes nothing is not a character`);
      const c = centroidHz(spectrum(x));
      assert.ok(c > last * 1.1,
        `${name}: opening the cutoff to ${pct}% moved the spectral centroid to ` +
        `${c.toFixed(0)} Hz, which is not clear of ${last.toFixed(0)} Hz at the ` +
        `step before — CUTOFF is not reaching this character's corner`);
      last = c;
    }
  }
});

test("1b: the four characters are four different sounds at one setting", () => {
  // If two kinds ever render the same, one of them is a copy of the other and
  // the switch is a lie. Measured: every pair differs by at least 7 % in rms
  // or 60 Hz in centroid at cutoff 40 %.
  const at = KINDS.map(name => {
    const x = render({ sets: flat({ Filter: FILTER[name], Cutoff: 40, Reso: 70, Drive: 50 }) });
    return { name, rms: rms(x), centroid: centroidHz(spectrum(x)) };
  });
  for (let i = 0; i < at.length; i++)
    for (let j = i + 1; j < at.length; j++) {
      const a = at[i], b = at[j];
      const dRms = Math.abs(a.rms - b.rms) / Math.max(a.rms, b.rms);
      const dCen = Math.abs(a.centroid - b.centroid);
      assert.ok(dRms > 0.02 || dCen > 25,
        `${a.name} and ${b.name} render the same sound (rms ${a.rms.toFixed(4)} vs ` +
        `${b.rms.toFixed(4)}, centroid ${a.centroid.toFixed(0)} vs ${b.centroid.toFixed(0)} Hz)`);
    }
});

// --- 2 ---------------------------------------------------------------------
test("2: resonance builds a peak at the corner, and more of it builds more", () => {
  // Measured peak-in-band over the broadband average, cutoff 40 %:
  //   12 dB    r0 84   r50 123  r90 339  r100 596
  //   Ladder   r0 86   r50 132  r90 219  r100 260
  //   Acid     r0 93   r50 126  r90 283  r100 391
  //   Growl    r0 86   r50 99   r90 151  r100 181
  // Growl is the mildest because its drive broadens the peak it is building —
  // that is the character, not a weak filter, which is why the bound is a
  // RATIO against each kind's own r0 rather than one number for all four.
  for (const name of KINDS) {
    const kind = FILTER[name];
    const fc = cutoffHz(kind, 40);
    const sharpness = (reso) => {
      const m = spectrum(render({ sets: flat({ Filter: kind, Cutoff: 40, Reso: reso }) }));
      const hz = binHz(m);
      let peak = 0;
      for (let i = Math.round(fc * 0.85 / hz); i <= Math.round(fc * 1.18 / hz); i++)
        peak = Math.max(peak, m[i]);
      let sum = 0;
      for (let i = 1; i < m.length; i++) sum += m[i];
      return peak / (sum / (m.length - 1));
    };
    const s = [0, 50, 90, 100].map(sharpness);
    for (let i = 1; i < s.length; i++)
      assert.ok(s[i] > s[i - 1] * 1.02,
        `${name}: more RESO did not make a sharper peak (${s.map(v => v.toFixed(0)).join(" -> ")}) ` +
        `— RESO is not reaching this character's resonant stage`);
    assert.ok(s[3] > s[0] * 2,
      `${name}: RESO at the top only doubled... ${s[0].toFixed(0)} -> ${s[3].toFixed(0)}, ` +
      `which is not a resonant filter`);
  }
});

test("2b: the filter envelope is BIPOLAR — below zero it closes the filter", () => {
  // The doc calls this load-bearing and it is: a unipolar version cannot make
  // the downward sweep, which is how a pad blooms inward and how a bass thumps
  // shut. Nothing else in the suite sets a negative value, so clamping the
  // amount to 0..1 survived every other test.
  //
  // The envelope is a 300 ms decay to zero sustain, so the comparison is the
  // first 150 ms (the envelope at work) against the last of the note (the
  // envelope home, where all three must agree).
  const sweep = (amount) => {
    const x = render({
      sets: flat({
        Cutoff: 50, Reso: 20, "Filter Env": amount,
        "Filt Attack": 1, "Filt Decay": 300, "Filt Sustain": 0, "Filt Release": 5,
      }),
      events: [[48, 110, 0, -1]], frames: 48000,
    });
    return { early: centroidHz(spectrum(x, 0, 4096)),
             late: centroidHz(spectrum(x, 32000, 4096)) };
  };
  const up = sweep(80), off = sweep(0), down = sweep(-80);

  assert.ok(up.early > up.late * 1.15,
    `Filter Env at +80 % did not OPEN the filter at the attack ` +
    `(${up.early.toFixed(0)} Hz early vs ${up.late.toFixed(0)} Hz once the envelope is home)`);
  assert.ok(down.early < down.late * 0.87,
    `Filter Env at -80 % did not CLOSE the filter at the attack ` +
    `(${down.early.toFixed(0)} Hz early vs ${down.late.toFixed(0)} Hz later) — ` +
    `a filter envelope that can only open is half a filter envelope`);
  assert.ok(Math.abs(off.early - off.late) < off.late * 0.12,
    `Filter Env at 0 still moves the filter (${off.early.toFixed(0)} -> ${off.late.toFixed(0)} Hz)`);
  // And the three settle to the same place, so the difference above is the
  // ENVELOPE and not three different cutoffs.
  assert.ok(Math.abs(up.late - down.late) < up.late * 0.1,
    `+80 % and -80 % settle to different cutoffs (${up.late.toFixed(0)} vs ${down.late.toFixed(0)} Hz)`);
});

// --- 3 ---------------------------------------------------------------------
test("3: the amp release reaches TRUE zero, not a resting level", () => {
  // R5's measurement is why this is a named test: macro.wasm's six-op FM A sat
  // at 0.443 two seconds after release and nobody noticed until something
  // checked. A voice that never finishes also never frees its slot, so this is
  // the test that catches a synth that goes silent after eight notes.
  const x = render({
    sets: flat({ "Amp Release": 200 }),
    events: [[60, 110, 0, 12000]],
    frames: 72000,                       // 1.5 s of silence after the release
  });
  assert.ok(rms(x, 12000, 14400) > 0.02, "the release renders nothing at all");
  assert.equal(peakAbs(x, 67200, 72000), 0,
    "the tail does not reach zero — the voice is sitting at a resting level, " +
    "which both leaks a voice slot and adds a floor under everything else");
});

// --- 4 ---------------------------------------------------------------------
test("4: each oscillator shape is a different spectrum", () => {
  // Measured pairwise distance (L1 between level-normalised spectra), note 96:
  //   sine/tri 0.127  sine/saw 0.883  sine/pulse 0.419
  //   tri/saw  0.755  tri/pulse 0.291  saw/pulse 0.601
  // sine-to-triangle is the closest pair and it is the honest one: the filter
  // tops out at 7.1 kHz, so at a 2 kHz note a triangle has exactly two audible
  // partials more than a sine.
  const names = Object.keys(SHAPE);
  const specs = names.map(n => {
    const x = render({ sets: flat({ "Osc1 Shape": SHAPE[n] }), events: [[96, 110, 0, -1]] });
    assert.ok(rms(x) > 0.05, `shape "${n}" is silent`);
    return spectrum(x);
  });
  for (let i = 0; i < specs.length; i++)
    for (let j = i + 1; j < specs.length; j++) {
      const a = specs[i], b = specs[j];
      const sa = a.reduce((s, v) => s + v, 0), sb = b.reduce((s, v) => s + v, 0);
      let d = 0;
      for (let k = 0; k < a.length; k++) d += Math.abs(a[k] / sa - b[k] / sb);
      assert.ok(d > 0.05,
        `shapes "${names[i]}" and "${names[j]}" render the same spectrum (distance ` +
        `${d.toFixed(3)}) — the SHAPE knob is not reaching the oscillator, or the ` +
        `blend has collapsed onto one wave`);
    }
});

test("4b: the shapes are band-limited — nothing folds down below the fundamental", () => {
  // A naive saw at 2093 Hz folds its 23rd harmonic to 139 Hz, which is below
  // the filter's corner and so plainly audible. A band-limited one puts NOTHING
  // under its own fundamental. Measured: 0.0000 % for all four shapes.
  const f0 = 440 * Math.pow(2, (96 - 69) / 12);
  for (const [name, shape] of Object.entries(SHAPE)) {
    const m = spectrum(render({
      sets: flat({ "Osc1 Shape": shape }), events: [[96, 110, 0, -1]],
    }));
    const hz = binHz(m);
    let below = 0, total = 0;
    for (let k = 1; k < m.length; k++) {
      total += m[k] * m[k];
      if (k * hz > 40 && k * hz < f0 * 0.85) below += m[k] * m[k];
    }
    const pct = 100 * below / total;
    assert.ok(pct < 0.05,
      `shape "${name}" puts ${pct.toFixed(4)} % of its energy BELOW its own ` +
      `fundamental — that is aliasing folding down, so PolyBLEP is not working`);
  }
});

// --- 5 ---------------------------------------------------------------------
test("5: a pulse at 5 % and at 95 % is thin, not silent", () => {
  // THE WRONG MEASUREMENT HERE IS RMS, and it was the first one tried: a pulse
  // is +1 and -1 and nothing else, so its rms is 1 at every duty and the knob
  // looks inert whatever it does. The duty shows in the SPECTRUM.
  // Measured at note 60, harmonics 1-4:
  //   pw  5 %  0.058 0.058 0.056 0.054   (near-flat: a narrow pulse)
  //   pw 25 %  0.271 0.190 0.089 0.001
  //   pw 50 %  0.390 0.003 0.128 0.001   (even harmonics cancel)
  //   pw 95 %  0.058 0.058 0.056 0.054
  const f0 = 440 * Math.pow(2, (60 - 69) / 12);
  const harmonics = (pw) => {
    const x = render({ sets: flat({ "Osc1 Shape": SHAPE.pulse, "Osc1 PW": pw }) });
    assert.ok(rms(x) > 0.05, `a pulse at ${pw} % duty is silent`);
    return [1, 2, 3, 4].map(k => magAt(x, 8000, 8192, f0 * k));
  };
  const h5 = harmonics(5), h50 = harmonics(50), h95 = harmonics(95);

  for (const [pw, h] of [[5, h5], [95, h95]])
    assert.ok(h[0] > 0.02,
      `a pulse at ${pw} % duty has no fundamental (${h[0].toFixed(4)}) — thin is ` +
      `the point, silent is a bug`);

  // A 50 % square has no even harmonics; moving off 50 % is what brings them in,
  // and that is the whole audible point of the knob.
  assert.ok(h50[1] < h50[0] * 0.05,
    `at 50 % duty the second harmonic is ${h50[1].toFixed(4)} against a fundamental ` +
    `of ${h50[0].toFixed(4)} — a square should cancel its even harmonics`);
  for (const [pw, h] of [[5, h5], [95, h95]])
    assert.ok(h[1] > h[0] * 0.5,
      `at ${pw} % duty the second harmonic is still cancelled (${h[1].toFixed(4)} ` +
      `against ${h[0].toFixed(4)}) — PW is not reaching the oscillator`);
});

test("5b: the duty cycle leaves no DC offset behind", () => {
  // A 5 % pulse is -1 for nineteen twentieths of its cycle, so it carries an
  // offset of -0.9. Measured at the output before the DC blocker existed:
  // -0.2755 at 5 % and +0.2755 at 95 %. That eats headroom, clips one side
  // only, and thumps at note-on.
  for (const pw of [5, 25, 50, 75, 95]) {
    const x = render({ sets: flat({ "Osc1 Shape": SHAPE.pulse, "Osc1 PW": pw }) });
    let sum = 0;
    for (let i = 8000; i < 16000; i++) sum += x[i];
    const dc = sum / 8000;
    assert.ok(Math.abs(dc) < 0.01,
      `a pulse at ${pw} % duty leaves a DC offset of ${dc.toFixed(4)}`);
  }
});

// --- 7 ---------------------------------------------------------------------
test("7: Voices = 1 is mono and glides, in a straight line, arriving on time", () => {
  // Measured with a 400 ms glide from note 48 to note 72 (the reading lags by
  // the 21 ms analysis window, which is why each is ~0.7 semitones high):
  //   0 ms 48.1   50 ms 51.7   100 ms 54.8   200 ms 60.7   300 ms 66.6
  //   400 ms 72.0   500 ms 72.0
  const glideMs = 400, onFrame = 12000;
  const x = render({
    sets: flat({ Voices: 1, Glide: glideMs }),
    events: [[48, 110, 0, -1], [72, 110, onFrame, -1]],
    frames: 60000,
  });
  assert.equal(Math.round(pitchNote(x, 0)), 48, "the first note did not sound at its own pitch");

  const at = (ms) => pitchNote(x, onFrame + Math.round(ms * SR / 1000));
  // It LEAVES from the note that was sounding. This is the one the first
  // version failed: stealing the mono voice reset the state the glide read.
  assert.ok(at(5) < 53,
    `5 ms after the second note the pitch is already ${at(5).toFixed(1)} — the glide ` +
    `jumped, so it is starting from the new note instead of the old one`);
  // It is a straight line IN PITCH, not in hertz. A one-pole on the frequency
  // covers about five sixths of this interval in the first half of the time.
  for (const ms of [50, 100, 200, 300]) {
    const expected = 48 + 24 * ms / glideMs;
    assert.ok(Math.abs(at(ms) - expected) < 1.6,
      `at ${ms} ms the glide is at note ${at(ms).toFixed(1)}, not near ${expected.toFixed(1)} ` +
      `— a straight line in pitch is what makes a wide glide sound even`);
  }
  // And it ARRIVES. A time constant never does, which is why the parameter is
  // the time to arrive.
  assert.ok(Math.abs(at(glideMs + 60) - 72) < 0.3,
    `${glideMs} ms after the note the glide is at ${at(glideMs + 60).toFixed(1)}, not 72`);
});

test("7b: a glide needs a note to leave — the first of a phrase starts in tune", () => {
  // Gliding up from nothing, or from whatever was played a minute ago, is a
  // portamento nobody asked for. Legato is decided from what is still
  // sounding, so a note after silence has nothing to come from.
  const x = render({
    sets: flat({ Voices: 1, Glide: 400, "Amp Release": 5 }),
    events: [[48, 110, 0, 2400], [72, 110, 24000, -1]],   // released long before
    frames: 60000,
  });
  assert.ok(Math.abs(pitchNote(x, 24000 + 240) - 72) < 0.8,
    `the second note glided up from the released one (it is at ` +
    `${pitchNote(x, 24000 + 240).toFixed(1)}, not 72)`);
});

test("7: Voices caps polyphony, and every note-off still lands", () => {
  // Measured rms with four notes held: voices 1 -> 0.1701, 2 -> 0.2356,
  // 4 -> 0.3178, 8 -> 0.3178 (four notes cannot fill eight slots).
  const four = (nv) => render({
    sets: flat({ Voices: nv, Cutoff: 100, "Amp Release": 50 }),
    events: [[60, 110, 0, 24000], [64, 110, 1000, 24000],
             [67, 110, 2000, 24000], [71, 110, 3000, 24000]],
    frames: 72000,
  });
  const one = four(1), two = four(2), fourv = four(4), eight = four(8);
  assert.ok(rms(two, 12000, 20000) > rms(one, 12000, 20000) * 1.15,
    "two voices sound no fuller than one — the Voices cap is not releasing slots");
  assert.ok(rms(fourv, 12000, 20000) > rms(two, 12000, 20000) * 1.15,
    "four voices sound no fuller than two");
  assert.ok(Math.abs(rms(eight, 12000, 20000) - rms(fourv, 12000, 20000)) < 1e-6,
    "eight voices differ from four on a four-note chord — the cap is changing " +
    "the sound of a chord that fits inside it");

  // THE REAL FAILURE MODE: a stolen voice whose note-off arrives for a slot
  // that has moved on, leaving a voice held down forever.
  for (const [nv, x] of [[1, one], [2, two], [4, fourv], [8, eight]])
    assert.equal(peakAbs(x, 67200, 72000), 0,
      `with Voices = ${nv}, something is still sounding 0.9 s after every ` +
      `note-off — a note-off was dropped by the voice stealing`);
});

test("7c: stealing does not drop the note that caused it", () => {
  // One voice, eight notes, each released. If a steal loses a note-off the
  // tail never ends; if a steal eats the note that caused it, the middle of
  // the pattern goes quiet. Both are checked.
  const events = [];
  for (let i = 0; i < 8; i++) events.push([60 + i, 110, i * 3000, i * 3000 + 2500]);
  const x = render({
    sets: flat({ Voices: 1, Cutoff: 100, "Amp Release": 20 }),
    events, frames: 48000,
  });
  for (let i = 0; i < 8; i++) {
    const a = i * 3000 + 600, b = i * 3000 + 2400;
    assert.ok(rms(x, a, b) > 0.02,
      `note ${i + 1} of 8 did not sound (rms ${rms(x, a, b).toFixed(5)}) — a steal ` +
      `swallowed the note that caused it`);
  }
  assert.equal(peakAbs(x, 44000, 48000), 0, "the eighth note never released");
});

// ===========================================================================
// N2 — the rest of the signal path.
// ===========================================================================

// grovr's DESIGN-synth.md records THREE WRONG MEASUREMENTS before a right one,
// and they are the traps this section walks through: an amplitude metric said
// FM and ring did nothing (they change TIMBRE, not level); a harmonic-centroid
// metric said ring did nothing (its energy is INHARMONIC, so a metric built on
// a harmonic series cannot see it); and sub and noise read as dead because they
// were buried under a full-level osc1. The metric that settled it needs no
// theory at all: RENDER WITH AND WITHOUT AND DIFF THE SAMPLES. An unreachable
// control produces identical audio whatever the signal looks like spectrally.
const diff = (a, b) => {
  let max = 0, sum = 0;
  const n = Math.min(a.length, b.length);
  for (let i = 0; i < n; i++) { const d = Math.abs(a[i] - b[i]); if (d > max) max = d; sum += d; }
  return { max, mean: sum / n };
};
// RMS of a frequency band. THE RIGHT ESTIMATOR FOR NOISE: a single Goertzel bin
// on noise is a random variable, and reading two of them says more about luck
// than about the filter. Averaging a band is the same question asked of
// hundreds of bins at once.
function bandRms(m, lo, hi) {
  const hz = binHz(m);
  let s = 0, c = 0;
  for (let i = Math.round(lo / hz); i <= Math.round(hi / hz) && i < m.length; i++) { s += m[i] * m[i]; c++; }
  return Math.sqrt(s / Math.max(1, c));
}

test("6: every N2 feature at zero is BIT-EXACT absent, not merely quiet", () => {
  // A patch saved before a feature existed must sound unchanged. The way to be
  // sure is arithmetic that cannot do otherwise — `y + 0.0f * anything` is `y`,
  // and `y*(1-0) + (y*z)*0` is `y` — rather than a branch somebody can get
  // wrong. So this asks for ZERO difference, not a small one.
  const base = render({ sets: flat() });
  const cases = [
    ["Sub Level is 0, so the sub's WAVE cannot matter", { "Sub Wave": 2 }],
    ["Noise Level is 0, so COLOUR cannot matter", { "Noise Colour": 0 }],
    ["Osc2 Level, FM and Ring are 0, so osc2 cannot leak in",
     { "Osc2 Shape": 0, "Osc2 Semi": 7, "Osc2 Fine": 40 }],
    // ⚠️ NOT the chorus. "Chorus 0 against Chorus 0" is the same render
    // twice and passes with the wet stuck wide open; a delay line's leak is
    // CONSTANT, so no setting of its own knob reveals it. 6i asks the
    // question that can be answered instead.
  ];
  for (const [why, sets] of cases) {
    const d = diff(base, render({ sets: flat(sets) }));
    assert.equal(d.max, 0,
      `${why} — but the output moved by ${d.max.toExponential(2)} (mean ` +
      `${d.mean.toExponential(2)}). A feature at zero has to be ABSENT.`);
  }
});

test("6b: and every one of them, turned up, reaches the sound", () => {
  // The other half, and the half that catches a control wired to nothing. Each
  // is diffed against the same silent-at-zero baseline, so a mean delta of 0 is
  // a destination that was never connected — which is exactly what grovr's
  // `concat` bug looked like, and it looked like working code.
  // Measured mean sample deltas, 2026-12-07: all well clear of zero.
  const base = render({ sets: flat() });
  const on = {
    "Sub Level": { "Sub Level": 100 },
    "Noise Level": { "Noise Level": 100 },
    "Noise Colour": { "Noise Level": 100, "Noise Colour": 0 },
    FM: { "Osc2 Level": 0, FM: 40 },
    Ring: { "Osc2 Level": 0, "Osc2 Semi": 6, Ring: 60 },
    Chorus: { Chorus: 80 },
  };
  for (const [name, sets] of Object.entries(on)) {
    const ref = name === "Noise Colour"
      ? render({ sets: flat({ "Noise Level": 100, "Noise Colour": 100 }) }) : base;
    const d = diff(ref, render({ sets: flat(sets) }));
    assert.ok(d.mean > 1e-4,
      `turning ${name} up changed nothing (mean delta ${d.mean.toExponential(2)}) ` +
      `— the control is not reaching the sound`);
  }
});

test("6c: the three mixer sources are PEERS at full", () => {
  // A mixer means each source at full is comparable to the others, and noise
  // starts behind: its energy runs to Nyquist while a saw piles its own on the
  // first few harmonics, so a filter that cannot open past 7.1 kHz throws away
  // most of one and little of the other. Measured at full, filter wide:
  // saw 0.1747, sub 0.1702, noise 0.1678.
  const saw = rms(render({ sets: flat() }));
  const sub = rms(render({ sets: flat({ "Osc1 Level": 0, "Sub Level": 100 }) }));
  const noise = rms(render({ sets: flat({ "Osc1 Level": 0, "Noise Level": 100 }) }));
  for (const [name, v] of [["sub", sub], ["noise", noise]])
    assert.ok(v > saw * 0.75 && v < saw * 1.35,
      `${name} at full is ${v.toFixed(4)} against the oscillator's ${saw.toFixed(4)} ` +
      `— a source that cannot hold its own at full is not in the mixer`);
  // And all three together must not already be into the clipper.
  const all = peakAbs(render({
    sets: flat({ "Osc2 Level": 100, "Sub Level": 100, "Noise Level": 100 }) }), 8000, 16000);
  assert.ok(all < 0.95, `everything at full peaks at ${all.toFixed(3)} — into the clipper before a patch even starts`);
});

test("6d: the sub is an octave down, and a SINE sub has no third harmonic", () => {
  // grovr measured 0.000 for the sine against the square's 0.198 and called it
  // "the clean foundation under a bass that a square cannot be". Same shape of
  // result here: square 0.0746, triangle 0.0157, sine 0.0019.
  const f0 = 440 * Math.pow(2, (60 - 69) / 12);
  const h = (wave) => {
    const x = render({ sets: flat({ "Osc1 Level": 0, "Sub Level": 100, "Sub Wave": wave }) });
    return [1, 3].map(k => magAt(x, 8000, 8192, (f0 / 2) * k));
  };
  const [sq1, sq3] = h(0), [tri1, tri3] = h(1), [sin1, sin3] = h(2);
  // an octave DOWN: the sub's fundamental is at half the note
  for (const [name, f] of [["square", sq1], ["triangle", tri1], ["sine", sin1]])
    assert.ok(f > 0.05, `the ${name} sub has no fundamental an octave down (${f.toFixed(4)})`);
  assert.ok(sin3 < sin1 * 0.05,
    `the SINE sub has a third harmonic of ${sin3.toFixed(4)} against a fundamental of ` +
    `${sin1.toFixed(4)} — a sine is the one wave that must not have one`);
  assert.ok(sq3 > sin3 * 5,
    `the square sub's third harmonic (${sq3.toFixed(4)}) is not clear of the sine's ` +
    `(${sin3.toFixed(4)}) — the SUB WAVE choice is not reaching the oscillator`);
  assert.ok(tri3 > sin3 && tri3 < sq3,
    `the triangle sub's third harmonic (${tri3.toFixed(4)}) does not sit between the ` +
    `sine's (${sin3.toFixed(4)}) and the square's (${sq3.toFixed(4)})`);
});

test("6e: NOISE COLOUR sweeps dark to bright, measured by band and not by bin", () => {
  // Measured ratio of the 3-6 kHz band to the 200-600 Hz band:
  //   colour 0 -> 0.058,  25 -> 0.065,  50 -> 0.144,  75 -> 0.439,  100 -> 0.628
  let last = 0;
  for (const c of [0, 50, 75, 100]) {
    const m = spectrum(render({ sets: flat({ "Osc1 Level": 0, "Noise Level": 100, "Noise Colour": c }) }));
    const ratio = bandRms(m, 3000, 6000) / bandRms(m, 200, 600);
    assert.ok(ratio > last,
      `COLOUR at ${c} % is no brighter than the step before (high/low band ` +
      `${ratio.toFixed(3)} against ${last.toFixed(3)})`);
    last = ratio;
  }
  assert.ok(last > 0.4, `at full brightness the noise is still dark (ratio ${last.toFixed(3)})`);
});

test("6f: FM makes INHARMONIC sidebands, and changes timbre rather than level", () => {
  // Fixed osc2 at 261.6 Hz against a 220 Hz note, so the sidebands at
  // 220 +- 261.6 land nowhere near the harmonics at 440 and 660. Measured:
  //   fm   0  f0 0.3086  2f0 0.0032  481.6 0.0024
  //   fm  20  f0 0.2999  2f0 0.0030  481.6 0.0495
  // The sideband climbs twentyfold while the second harmonic does not move —
  // which is what proves the new energy is not a harmonic series.
  // THE TRAP: an amplitude metric says FM does nothing. rms is 0.2184 at fm 0
  // and 0.2179 at fm 20.
  const patch = (fm) => render({
    sets: flat({ "Osc1 Shape": SHAPE.sine, "Osc2 Shape": SHAPE.sine, "Osc2 Fixed": 1, FM: fm }),
    events: [[57, 110, 0, -1]],
  });
  const dry = patch(0), wet = patch(20);
  const side = (x) => magAt(x, 8000, 8192, 481.6);
  const h2 = (x) => magAt(x, 8000, 8192, 440);

  assert.ok(side(wet) > side(dry) * 5,
    `FM did not raise the sideband at carrier + modulator (${side(wet).toFixed(4)} ` +
    `against ${side(dry).toFixed(4)} dry)`);
  assert.ok(h2(wet) < side(wet) * 0.4,
    `the energy FM added is sitting on the second harmonic (${h2(wet).toFixed(4)} ` +
    `against the sideband's ${side(wet).toFixed(4)}) — that is a harmonic series, ` +
    `not the inharmonic spectrum a fixed modulator must produce`);
  assert.ok(Math.abs(rms(wet) - rms(dry)) < rms(dry) * 0.1,
    `FM moved the LEVEL by ${(100 * Math.abs(rms(wet) - rms(dry)) / rms(dry)).toFixed(1)} % ` +
    `— it is meant to change the timbre`);
  // And at a high index the carrier is eaten, which is the sound of real FM.
  assert.ok(magAt(patch(70), 8000, 8192, 220) < magAt(dry, 8000, 8192, 220) * 0.2,
    "at a high FM index the carrier should be scattered into sidebands");
});

test("6g: RING crossfades osc1 from dry to osc1 x osc2", () => {
  // osc2 a tritone up, so the sum and difference tones are plainly not
  // harmonics of either. Measured, ring 0 -> 100:
  //   f0   0.3088  0.2331  0.1551  0.0764  0.0016   (the dry tone, going)
  //   sum  0.0012  0.0372  0.0766  0.1163  0.1548   (the ring product, coming)
  // A CROSSFADE, not an add — which is what grovr's knob does, and why the
  // fundamental is gone at the top rather than merely accompanied.
  const f0 = 440 * Math.pow(2, (60 - 69) / 12), f2 = f0 * Math.pow(2, 6 / 12);
  const at = (r) => {
    const x = render({ sets: flat({ "Osc1 Shape": SHAPE.sine, "Osc2 Shape": SHAPE.sine,
                                    "Osc2 Semi": 6, Ring: r }) });
    return { dry: magAt(x, 8000, 8192, f0), sum: magAt(x, 8000, 8192, f0 + f2) };
  };
  const steps = [0, 25, 50, 75, 100].map(at);
  for (let i = 1; i < steps.length; i++) {
    assert.ok(steps[i].dry < steps[i - 1].dry,
      `RING did not take the dry tone further down at step ${i} ` +
      `(${steps[i].dry.toFixed(4)} against ${steps[i - 1].dry.toFixed(4)})`);
    assert.ok(steps[i].sum > steps[i - 1].sum,
      `RING did not bring the ring product further up at step ${i} ` +
      `(${steps[i].sum.toFixed(4)} against ${steps[i - 1].sum.toFixed(4)})`);
  }
  assert.ok(steps[4].dry < steps[0].dry * 0.05,
    `at RING 100 the dry fundamental is still ${steps[4].dry.toFixed(4)} against ` +
    `${steps[0].dry.toFixed(4)} — that is an ADD, not a crossfade`);
});

test("6h: CHORUS moves the sound, and its tail is not cut off", () => {
  // Two taps counter-swept drift apart and back, so the level wanders — which
  // is the simplest honest measurement of a chorus. Spread of short-window rms
  // across 1.4 s, measured: off 0.0016, 25 % 0.085, 50 % 0.138, 100 % 0.160.
  const spread = (depth) => {
    const x = render({ sets: flat({ ...DUAL, Chorus: depth }), frames: 96000 });
    const w = [];
    for (let o = 24000; o < 90000; o += 4000) w.push(rms(x, o, o + 4000));
    return Math.max(...w) - Math.min(...w);
  };
  const off = spread(0), half = spread(50), full = spread(100);
  assert.ok(off < 0.01, `with CHORUS off the level already wanders by ${off.toFixed(4)}`);
  assert.ok(half > off * 10, `CHORUS at 50 % does not move the sound (${half.toFixed(4)})`);
  assert.ok(full > half, `CHORUS at 100 % moves no more than at 50 %`);

  // THE TAIL. N1's silence short-circuit fired on the first sample with no
  // voice sounding, which was right until there was a 24 ms delay line behind
  // them — then it cut the chorus off mid-tail, a click at the end of every
  // note at exactly the setting meant to smooth the sound. Measured: the tail
  // now runs 34.1 ms past the note and ends at exact zero.
  const x = render({ sets: flat({ ...DUAL, Chorus: 100, "Amp Release": 5 }),
                     events: [[60, 110, 0, 12000]], frames: 48000 });
  let last = 0;
  for (let i = 12000; i < 48000; i++) if (x[i] !== 0) last = i;
  const ms = (last - 12000) / (SR / 1000);
  assert.ok(ms > 20, `the chorus tail is only ${ms.toFixed(1)} ms long — it is being cut off`);
  assert.ok(ms < 80, `the chorus tail runs ${ms.toFixed(1)} ms, far past the 24 ms delay`);
  assert.equal(peakAbs(x, last + 1, 48000), 0, "after the chorus has emptied the output must be exactly zero");
});

test("6i: at CHORUS 0 the delay lines cannot colour what comes after", () => {
  // A leak in the wet gain is CONSTANT, so comparing Chorus 0 against Chorus 0
  // is the same render twice and sees nothing. The question that works: play a
  // note, let it finish, and start another one inside the delay line's own
  // 24 ms memory. At Chorus 0 the second note must not know the first happened.
  //
  // Measured, largest sample difference over the second note:
  //   real 1.5e-3 · wet leaking 0.02 at zero 1.05e-2 · wet stuck at 0.5 2.4e-1
  // The 1.5e-3 floor is not the chorus: it is the DC blocker's own state,
  // which the first note moved and which has only half decayed by then. So
  // this one is a BOUND rather than bit-exactness, and says so.
  const gap = { sets: flat({ Chorus: 0 }), frames: 8000 };
  const alone = render({ ...gap, events: [[67, 110, 2000, -1]] });
  const after = render({ ...gap, events: [[48, 110, 0, 1500], [67, 110, 2000, -1]] });
  let worst = 0;
  for (let i = 2000; i < 6000; i++) worst = Math.max(worst, Math.abs(alone[i] - after[i]));
  assert.ok(worst < 4e-3,
    `with CHORUS at 0 a previous note still changes the next by ${worst.toExponential(2)} ` +
    `— the wet path is mixing in when it is turned off`);

  // And with it up, it plainly does — so the test above is measuring something
  // that was there to find.
  const onAlone = render({ sets: flat({ ...DUAL, Chorus: 60 }), frames: 8000, events: [[67, 110, 2000, -1]] });
  const onAfter = render({ sets: flat({ ...DUAL, Chorus: 60 }), frames: 8000,
                           events: [[48, 110, 0, 1500], [67, 110, 2000, -1]] });
  let on = 0;
  for (let i = 2000; i < 6000; i++) on = Math.max(on, Math.abs(onAlone[i] - onAfter[i]));
  assert.ok(on > 0.05, `with CHORUS at 60 the delay lines carry nothing across (${on.toExponential(2)})`);
});

test("6j: the chorus taps are COUNTER-swept, which is the whole trick", () => {
  // Two taps swept the same way are one detuned copy: the pair's spacing never
  // changes, so they never cancel each other and the sound just wobbles.
  // Counter-swept, the gap between them opens and closes, and on a steady sine
  // they periodically cancel — which is what makes a chorus shimmer rather
  // than warble. Measured min/max of short-window rms on a pure sine at full:
  //   counter-swept 0.026 · both taps the same way 0.655
  const x = render({ sets: flat({ "Osc1 Shape": SHAPE.sine, ...DUAL, Chorus: 100 }), frames: 96000 });
  const w = [];
  for (let o = 24000; o < 90000; o += 2000) w.push(rms(x, o, o + 2000));
  const ratio = Math.min(...w) / Math.max(...w);
  assert.ok(ratio < 0.15,
    `the two chorus taps never cancel (quietest window is ${(100 * ratio).toFixed(0)} % of ` +
    `the loudest) — they are sweeping together instead of against each other`);
});
// --- 8 ---------------------------------------------------------------------
// N3: the LFOs, the four-slot matrix and the factory bank.
//
// THE MEASUREMENT THAT SETTLES A MODULATION QUESTION IS A TRACE, not a single
// number over the whole render. A route's whole point is that the sound moves,
// and every summary statistic of a moving sound — rms, peak, centroid — is an
// average that a moving signal and a still one can share. So the tests below
// cut the render into windows, measure each, and ask about the SHAPE of what
// comes out. grovr's DESIGN-synth.md S6 records three wrong measurements of
// exactly this family; this is the fourth avoided rather than made.

// Brightness in short windows, as the spectral CENTROID of each — the same
// measurement tests 1 and 4 make of a whole render, asked of 40 slices of one.
//
// ⚠️ THE FIRST VERSION OF THIS WAS THE WRONG MEASUREMENT, and it is the fifth
// of the family grovr's DESIGN-synth.md S6 collects. It split each window into
// two bands with a one-pole and reported the high band's share, which is cheap
// and monotone in cutoff — and SATURATES. A 261 Hz saw has almost all its
// energy above the split at any cutoff from 1.5 kHz up, so a filter envelope
// sweeping 1537 -> 6170 Hz read as 1.15 against an unrouted 1.09 and the test
// concluded the filter envelope did not reach the cutoff. Measured with the
// centroid instead: 1.61 against 1.00. The lesson is S6's own — a metric that
// cannot distinguish the two cases is not evidence about either.
function centroidTrace(x, w = 1024, a = 8000, b = x.length) {
  const t = [];
  for (let i = a; i + w < b; i += w) t.push(centroidHz(spectrum(x, i, w)));
  return t;
}
// RMS in short windows — the trace for a Level or a source-level route.
function rmsTrace(x, w = 1024, a = 8000, b = x.length) {
  const t = [];
  for (let i = a; i + w < b; i += w) t.push(rms(x, i, i + w));
  return t;
}
const traceSpread = (t) => Math.max(...t) / (Math.min(...t) + 1e-12);
// The dominant period of a trace, by DFT over the trace itself. Asked of the
// BRIGHTNESS and not of the samples: the samples of a four-note chord beat
// against each other, which is what made the first version of test 8c report
// four different periods for one LFO.
function tracePeriod(t, w) {
  const N = t.length;
  const m = t.reduce((a, b) => a + b, 0) / N;
  let bestK = 0, best = 0;
  for (let k = 1; k < N / 2; k++) {
    let re = 0, im = 0;
    for (let i = 0; i < N; i++) {
      const v = t[i] - m;
      re += v * Math.cos(-2 * Math.PI * k * i / N);
      im += v * Math.sin(-2 * Math.PI * k * i / N);
    }
    const mag = Math.hypot(re, im);
    if (mag > best) { best = mag; bestK = k; }
  }
  return bestK === 0 ? NaN : N / bestK * w;
}
const chord = (n, base = 48, step = 5) =>
  Array.from({ length: n }, (_, i) => [base + i * step, 110, 0, -1]);

test("8: every N3 parameter is INERT until a slot routes it", () => {
  // The same guarantee as test 6 and asked the same way: ZERO difference, not
  // a small one. Every default patch in existence was saved before N3, and the
  // four slots default to Off, so nothing an LFO does may reach the output.
  // Changing shape, rate, division and mode must therefore be unobservable.
  const base = render({ sets: flat() });
  const cases = [
    ["LFO1's shape, with no slot routing it", { "LFO 1 Shape": LSHAPE.Square, "LFO 1 Rate": hz(20) }],
    ["LFO1's mode and division", { "LFO 1 Mode": MODE["Sync Rtg"], "LFO 1 Rate": DIV["1/8"] }],
    ["LFO2, all of it", { "LFO 2 Shape": LSHAPE["S&H"], "LFO 2 Rate": hz(15),
                          "LFO 2 Mode": MODE.Retrig }],
    // A source with no destination, and a destination with no source: BOTH
    // halves have to be Off-checked, or one of them is a half-wired route
    // whose amount silently applies to parameter zero.
    ["a source with no destination", { "Source 1": MOD_SRC["LFO 1"], "Amount 1": 100 }],
    ["a destination with no source", { "Dest 1": MOD_DST.Cutoff, "Amount 1": 100 }],
    ["a whole route at amount zero", { ...route("LFO 1", "Cutoff", 0) }],
  ];
  for (const [what, sets] of cases) {
    const d = diff(base, render({ sets: flat(sets) }));
    assert.equal(d.max, 0, `${what} changed the output by ${d.max}`);
  }
  // AND THE TWO CHANNELS ARE BIT-EQUAL AT PAN CENTRE. N3 split the output
  // chain in two — two chorus pairs, two DC blockers — because a Pan route is
  // per voice. Fed the same samples the two sides must answer the same
  // numbers, or every patch that exists moved when N3 landed. Measured: 0.
  const { l, r } = render({ sets: flat({ ...DUAL, Chorus: 40 }), stereo: true });
  let worst = 0;
  for (let i = 0; i < l.length; i++) worst = Math.max(worst, Math.abs(l[i] - r[i]));
  assert.equal(worst, 0,
    `the two output chains disagree by ${worst} with nothing panned`);
});

test("8b: every SOURCE reaches the sound, including the two gestures", () => {
  // Eleven sources, ten of them live. A source that computed into a local and
  // never reached a destination is how grovr's own mod envelope shipped inert,
  // so each is asked for audible proof rather than for a parameter readback.
  //
  // Routed to CUTOFF because every source can move it and the move is easy to
  // see. The static sources (Velocity, Key, Random, and the two gestures held
  // at one value) do not make the sound MOVE — they place it somewhere else —
  // so the measurement is a difference against the unrouted render, not a
  // trace. The LFOs and the filter envelope are asked for movement too.
  const sets = flat({ Cutoff: 45, "LFO 1 Rate": hz(3), "LFO 2 Rate": hz(4),
                      "Filt Attack": 400, "Filt Decay": 400, "Filt Sustain": 30,
                      "Mod Attack": 400, "Mod Decay": 400 });
  const base = render({ sets, frames: 48000 });
  const held = [[60, 110, 0, -1]];
  const cases = {
    "LFO 1": {}, "LFO 2": {},
    "Mod Env": {}, "Filt Env": {}, "Amp Env": {},
    Velocity: {},
    Key: { events: [[72, 110, 0, -1]] },     // 60 is the neutral key
    Random: {},
    "Mod Wheel": { ccs: [[1, 120, 0]] },
    Aftertouch: { ats: [[120, 0]] },
  };
  for (const [src, extra] of Object.entries(cases)) {
    const evs = extra.events ?? held;
    // the baseline has to use the same note and the same gestures, or the
    // difference being measured is the note rather than the route
    const off = render({ sets, frames: 48000, events: evs, ...extra });
    const on = render({ sets: { ...sets, ...route(src, "Cutoff", 80) },
                        frames: 48000, events: evs, ...extra });
    const d = diff(off, on);
    assert.ok(d.mean > 0.001,
      `${src} -> Cutoff at 80 % changed the output by only ${d.mean.toFixed(6)} ` +
      `on average — that source does not reach the sound`);
  }
  // and the three that are supposed to MOVE it, do
  for (const src of ["LFO 1", "LFO 2", "Filt Env"]) {
    const t = centroidTrace(render({ sets: { ...sets, ...route(src, "Cutoff", 80) },
                                   frames: 48000 }));
    assert.ok(traceSpread(t) > 1.3,
      `${src} -> Cutoff does not make the brightness move (spread ${traceSpread(t).toFixed(3)})`);
  }
  // Measured 2026-12-07 (centroid-trace spread): unrouted 1.00, LFO 1 5.14,
  // LFO 2 5.12, Filt Env 1.61. 1.3 sits in the gap.
  assert.ok(traceSpread(centroidTrace(base)) < 1.1,
    `an unrouted patch's brightness wandered by ${traceSpread(centroidTrace(base)).toFixed(3)}`);
});

test("8c: every DESTINATION reaches the sound, each on a patch that can show it", () => {
  // Eighteen destinations, and each needs a patch where it has something to
  // act ON. grovr's own `modWarn` is the reason this is not one loop over one
  // patch: "WIDTH needs a pulse to be the width OF. No route can conjure one
  // onto a sawtooth." A PW route on a saw is correctly silent, and a test that
  // did not know that would have read the correct behaviour as a dead knob and
  // "fixed" the engine.
  //
  // The source is the FILTER ENVELOPE at a long attack, so every destination
  // gets one slow sweep from 0 to 1 rather than a periodic wiggle — a sweep
  // has a bigger difference against its own baseline than a sine that spends
  // half its time near zero.
  const env = { "Filt Attack": 2000, "Filt Decay": 2000, "Filt Sustain": 100 };
  const patches = {
    // what each destination needs in order to be audible at all
    Pitch:        {},
    Cutoff:       { Cutoff: 40 },
    Reso:         { Cutoff: 30, Reso: 0 },
    Level:        {},
    "Osc1 PW":    { "Osc1 Shape": SHAPE.pulse, "Osc1 PW": 50 },
    "Osc2 PW":    { "Osc1 Level": 0, "Osc2 Level": 100,
                    "Osc2 Shape": SHAPE.pulse, "Osc2 PW": 50 },
    FM:           { "Osc2 Level": 0, "Osc2 Semi": 7 },
    Ring:         { "Osc2 Level": 0, "Osc2 Semi": 7 },
    "Osc1 Level": {},
    "Osc2 Level": { "Osc2 Level": 0, "Osc2 Semi": 7 },
    Sub:          { "Sub Level": 0 },
    Noise:        { "Noise Level": 0 },
    Pan:          {},
    Chorus:       {}, Delay: {}, Reverb: {},
    // a rate needs an LFO that is doing something
    "LFO 1 Rate": { ...route("LFO 1", "Cutoff", 60, 2), Cutoff: 45 },
    "LFO 2 Rate": { ...route("LFO 2", "Cutoff", 60, 2), Cutoff: 45 },
  };
  assert.equal(Object.keys(patches).length, Object.keys(MOD_DST).length - 1,
    "every destination in the choice list needs a case here");
  for (const [dst, extra] of Object.entries(patches)) {
    const sets = flat({ ...env, ...extra });
    // Pan moves energy BETWEEN the channels and leaves the left one quieter,
    // so it is the one destination that has to be asked about in stereo.
    if (dst === "Pan") {
      const off = render({ sets, stereo: true });
      const on = render({ sets: { ...sets, ...route("Filt Env", "Pan", 100) }, stereo: true });
      const dl = diff(off.l, on.l), dr = diff(off.r, on.r);
      assert.ok(dl.mean > 0.001 && dr.mean > 0.001,
        `Filt Env -> Pan moved L by ${dl.mean.toFixed(6)} and R by ${dr.mean.toFixed(6)}`);
      continue;
    }
    const off = render({ sets });
    const on = render({ sets: { ...sets, ...route("Filt Env", dst, 100) } });
    const d = diff(off, on);
    assert.ok(d.mean > 0.001,
      `Filt Env -> ${dst} at 100 % changed the output by only ${d.mean.toFixed(6)} ` +
      `on average — that destination does not reach the sound`);
  }
  // AND THE ONE THAT IS CORRECTLY SILENT. A PW route on a SAW must do nothing:
  // there is no pulse for the width to be the width of, and an engine that
  // made one would have invented a wave the SHAPE knob never asked for. This
  // is the assertion that stops the test above being "turn every knob and see
  // if anything happens".
  const sawSets = flat({ ...env, "Osc1 Shape": SHAPE.saw });
  const d = diff(render({ sets: sawSets }),
                 render({ sets: { ...sawSets, ...route("Filt Env", "Osc1 PW", 100) } }));
  assert.equal(d.max, 0,
    `a PW route changed a SAW by ${d.max} — width needs a pulse to be the width of`);
});

test("8d: PITCH is twelve semitones at full, which is what a migrated patch assumes", () => {
  // grovr's `modTarget` scales pitch by 1200 cents, and a patch carried over
  // in N4 keeps its amount number. If this scale drifts, every migrated
  // vibrato and every octave-jump arpeggio arrives at the wrong interval and
  // nothing in the port says so. Velocity 127 is exactly 1.0, so the amount
  // IS the full scale.
  // Measured 2026-12-07: 60.00 / 72.00 / 47.95.
  const at = (amt) => pitchNote(render({
    sets: flat(route("Velocity", "Pitch", amt)), events: [[60, 127, 0, -1]] }), 6000, 2048);
  assert.ok(Math.abs(at(0) - 60) < 0.2, `unrouted read ${at(0)}`);
  assert.ok(Math.abs(at(100) - 72) < 0.3, `+100 % read ${at(100)}, not 72`);
  assert.ok(Math.abs(at(-100) - 48) < 0.3, `-100 % read ${at(-100)}, not 48`);
});

test("8e: the SHARED LFO is shared, and the per-voice one is not", () => {
  // The difference between `Free` and `Retrig` is the whole reason there are
  // four modes and not two, and it is invisible on one note: a shared LFO and
  // a per-voice LFO started at phase 0 by a note at frame 0 are the same
  // signal. It takes two notes, STAGGERED, to tell them apart.
  //
  // 2 Hz is 24000 frames a cycle, so a second note half a cycle late is in
  // ANTIPHASE under Retrig and in lockstep under Free. On Level, lockstep
  // swings the sum fully and antiphase largely cancels.
  // Measured 2026-12-07: Free 2.39, Retrig 1.20.
  const sets = (mode) => flat({ "LFO 1 Rate": hz(2), "LFO 1 Mode": mode, Voices: 8,
                                ...route("LFO 1", "Level", 100) });
  const events = [[60, 110, 0, -1], [67, 110, 12000, -1]];
  const swing = (mode) => traceSpread(
    rmsTrace(render({ sets: sets(mode), events, frames: 72000 }), 1024, 24000, 72000));
  const free = swing(MODE.Free), retrig = swing(MODE.Retrig);
  assert.ok(free > 1.8, `Free swung only ${free.toFixed(3)} — the two voices are not in step`);
  assert.ok(retrig < 1.45, `Retrig swung ${retrig.toFixed(3)} — the voices are not independent`);
  assert.ok(free > retrig * 1.5,
    `Free ${free.toFixed(3)} and Retrig ${retrig.toFixed(3)} are too close to be different modes`);
});

test("8f: the shared LFO advances ONCE a sample, not once a voice", () => {
  // THE BUG THIS EXISTS FOR: advancing the shared pair inside the voice loop.
  // Nothing crashes, nothing warns, and a one-note patch is perfect — the LFO
  // simply runs at N times its rate on an N-note chord, so "shared" means
  // nothing and the rate knob is a lie on everything but a solo line.
  //
  // Asked of the BRIGHTNESS trace rather than the samples: the samples of a
  // chord beat against each other, and the first version of this read four
  // different periods for one LFO because of it.
  // Measured 2026-12-07: 0.4533 s at every voice count (2 Hz is 0.5; the trace
  // DFT's bin grid is what the 0.047 is, and it is the same grid every time —
  // which is why the test compares the counts and not the absolute value).
  const period = (nv) => tracePeriod(centroidTrace(render({
    sets: flat({ Cutoff: 40, "LFO 1 Rate": hz(2), "LFO 1 Mode": MODE.Free, Voices: 8,
                 ...route("LFO 1", "Cutoff", 100) }),
    events: chord(nv), frames: 96000 }), 1024, 8000, 96000), 1024);
  const one = period(1);
  assert.ok(one / SR > 0.35 && one / SR < 0.65, `one note reads ${(one / SR).toFixed(4)} s, not ~0.5`);
  for (const nv of [2, 4, 8])
    assert.ok(Math.abs(period(nv) - one) < 1,
      `${nv} notes made the shared LFO run at a different rate ` +
      `(${(period(nv) / SR).toFixed(4)} s against ${(one / SR).toFixed(4)} s on one note)`);
});

test("8g: Retrig restarts the LFO on each note and Free does not", () => {
  // A SAW LFO, so phase is readable from the sound: a note landing on a
  // restarted saw is bright and falling, and one landing 1.5 cycles into a
  // free-running saw is near the bottom.
  // Measured 2026-12-07: Free 0.350 of the first note, Retrig 1.000.
  const sets = (mode) => flat({ Cutoff: 50, "LFO 1 Shape": LSHAPE.Saw,
                                "LFO 1 Rate": hz(2), "LFO 1 Mode": mode, Voices: 8,
                                ...route("LFO 1", "Cutoff", 100) });
  const events = [[60, 110, 0, 8000], [60, 110, 18000, 26000]];
  const ratio = (mode) => {
    const l = render({ sets: sets(mode), events, frames: 48000 });
    return rms(l, 18500, 21000) / rms(l, 500, 3000);
  };
  const retrig = ratio(MODE.Retrig), free = ratio(MODE.Free);
  // ⚠️ THE BOUND IS 0.01, AND IT HAS TO BE. A retriggered note is identical to
  // the first in every respect — same note, same velocity, the same voice slot
  // with its filter, oscillator phases and LFO all reset — so the two windows
  // are bit-identical and the ratio is exactly 1.0000000, measured. Written
  // first at 0.08 this test passed with the note-on retrigger DELETED: the
  // per-voice LFO only advances while its voice sounds, so after a short note
  // it sits at phase 0.34 rather than 0.75, and the second note came out at
  // 0.9568 of the first. The difference was there and the bound was wider
  // than it. A measurement whose correct answer is exact should be asserted
  // exactly.
  assert.ok(Math.abs(retrig - 1) < 0.01,
    `Retrig's second note sounded ${retrig.toFixed(5)} of the first — it did not restart`);
  assert.ok(free < 0.7,
    `Free's second note sounded ${free.toFixed(3)} of the first — it restarted, and Free must not`);
});

test("8g2: Sync Rtg is synced in RATE and started by its NOTE, not by the bar", () => {
  // ⚠️ THE MODE THE syncToPpq GUARD EXISTS FOR. `Sync` locks its phase to the
  // song position every block, which is right: a shared synced LFO has to land
  // on the grid. `Sync Rtg` is synced in rate and started by each note, so
  // dragging its phase back to the bar is exactly what the retrigger was asked
  // not to do — and with the guard removed nothing crashes, nothing warns, and
  // the mode simply stops retriggering.
  //
  // ⚠️ THE MEASUREMENT WINDOW MUST BE SMALL AGAINST THE LFO CYCLE, which is
  // why this uses 1/2 (one second at 120 bpm) and not 1/8. Written first with
  // 1/8 — 12000 frames a cycle — the 2500-frame window covered a fifth of the
  // cycle INCLUDING the saw's wrap, so it averaged the bottom of one ramp with
  // the top of the next and read 0.85 for a phase that is actually near -0.8.
  // The mode difference was there; the window was too coarse to see it.
  //
  // So: a one-second cycle, a 1500-frame window, and the second note at phase
  // 0.9 — the bottom of a falling saw, where a free-running synced LFO has the
  // filter nearly shut and a retriggered one has it wide open.
  // Measured 2026-12-07: Sync 0.146, Sync Rtg 1.000.
  const OFF = 43200;      // 0.9 of a 48000-frame cycle
  const sets = (mode) => flat({ Cutoff: 50, "LFO 1 Shape": LSHAPE.Saw,
                                "LFO 1 Rate": DIV["1/2"], "LFO 1 Mode": MODE[mode],
                                Voices: 8,
                                ...route("LFO 1", "Cutoff", 100) });
  const events = [[60, 110, 0, 8000], [60, 110, OFF, OFF + 8000]];
  const ratio = (mode) => {
    const l = render({ sets: sets(mode), events, frames: OFF + 20000,
                       bpm: 120, playing: true });
    return rms(l, OFF + 300, OFF + 1800) / rms(l, 300, 1800);
  };
  const rtg = ratio("Sync Rtg"), sync = ratio("Sync");
  // 0.01 for the same reason as 8g: a retriggered note is bit-identical.
  assert.ok(Math.abs(rtg - 1) < 0.01,
    `Sync Rtg's second note sounded ${rtg.toFixed(3)} of the first — it is being pulled to the bar`);
  assert.ok(sync < 0.4,
    `Sync's second note sounded ${sync.toFixed(3)} of the first — a shared synced LFO must follow the song`);
});

test("8h: a SYNCED LFO follows the tempo, in both of the synced modes", () => {
  // ⚠️ BOTH MODES, and that is the test that would have caught Macro Synth's bug.
  // The per-voice LFOs are separate objects from the shared pair, so an LFO
  // configured in only one place runs at the CLASS's default rate under the
  // other two modes — one hertz, whatever the tempo and whatever the knob.
  // `Sync Rtg` is the mode where that shows: its rate is synced and its phase
  // is not, so only the rate can give it away.
  //
  // 1/4 is one beat, so halving the tempo doubles the period.
  // Measured 2026-12-07 (period at 120 / 60 bpm): Sync 0.491 / 0.981,
  // Sync Rtg 0.491 / 0.981 — a ratio of 1.998 in both.
  for (const mode of ["Sync", "Sync Rtg"]) {
    const at = (bpm) => tracePeriod(centroidTrace(render({
      sets: flat({ Cutoff: 40, "LFO 1 Rate": DIV["1/4"], "LFO 1 Mode": MODE[mode],
                   ...route("LFO 1", "Cutoff", 100) }),
      frames: 96000, bpm, playing: true }), 1024, 8000, 96000), 1024);
    const fast = at(120), slow = at(60);
    assert.ok(Math.abs(fast / SR - 0.5) < 0.08,
      `${mode} at 120 bpm gave ${(fast / SR).toFixed(3)} s, not ~0.5 for a 1/4 cycle`);
    assert.ok(Math.abs(slow / fast - 2) < 0.15,
      `${mode}: halving the tempo changed the period by ${(slow / fast).toFixed(3)}x, not 2x`);
  }
  // And the division means what it says: 1/2 is twice 1/4.
  const half = tracePeriod(centroidTrace(render({
    sets: flat({ Cutoff: 40, "LFO 1 Rate": DIV["1/2"], "LFO 1 Mode": MODE.Sync, ...route("LFO 1", "Cutoff", 100) }),
    frames: 192000, bpm: 120, playing: true }), 1024, 8000, 192000), 1024);
  assert.ok(Math.abs(half / SR - 1) < 0.08, `1/2 at 120 bpm gave ${(half / SR).toFixed(3)} s, not ~1`);
});

test("8i: PAN is per voice, so a chord does not pan as one thing", () => {
  // grovr's own note is the reason: "the strip's panner is ONE node shared by
  // every voice of the track, so a route there would stack — a six-note chord
  // would pan six times as far". Analog Synth's answer is a per-voice pan, which is
  // why the whole output chain after the voices is a stereo pair.
  //
  // KEY -> PAN: below middle C goes one way, above goes the other. Two notes
  // either side of 60, played together, must land in opposite channels and the
  // pair must come out centred. A shared panner CANNOT do that — one key value
  // would move the whole chord.
  // Measured 2026-12-07: note 48 L 0.228 / R 0.097; note 72 L 0.093 / R 0.219;
  // both L 0.259 / R 0.255.
  const sets = flat({ Voices: 8, ...route("Key", "Pan", 100) });
  const side = (events) => {
    const { l, r } = render({ sets, events, stereo: true });
    return { l: rms(l, 4000, 20000), r: rms(r, 4000, 20000) };
  };
  const low = side([[48, 110, 0, -1]]);
  const high = side([[72, 110, 0, -1]]);
  const both = side([[48, 110, 0, -1], [72, 110, 0, -1]]);
  assert.ok(low.l > low.r * 1.8, `note 48 sat at L ${low.l.toFixed(4)} / R ${low.r.toFixed(4)}`);
  assert.ok(high.r > high.l * 1.8, `note 72 sat at L ${high.l.toFixed(4)} / R ${high.r.toFixed(4)}`);
  assert.ok(Math.abs(both.l / both.r - 1) < 0.1,
    `the pair came out at L ${both.l.toFixed(4)} / R ${both.r.toFixed(4)} — ` +
    `two notes panned opposite ways must sum to centre`);
  // and both channels really do carry the chord, rather than one being empty
  assert.ok(both.l > low.l * 0.9 && both.r > high.r * 0.9);
});

test("8j: RANDOM is drawn once a note, and differs between notes", () => {
  // A per-note source, not noise — grovr's own rule, and the reason S&H lives
  // on the LFO where it has a clock. Two things have to hold: it is STEADY
  // within a note (or it is noise) and it DIFFERS between notes (or it is a
  // constant, and a constant source is a dead knob that still measures as
  // "reaching the sound").
  const sets = flat({ Cutoff: 45, ...route("Random", "Cutoff", 90) });
  // steady within a note: the brightness does not wander
  const held = render({ sets, frames: 48000 });
  const spread = traceSpread(centroidTrace(held, 1024, 8000, 44000));
  assert.ok(spread < 1.2, `Random wandered within one note (spread ${spread.toFixed(3)}) — that is noise`);
  // different between notes: four notes in a row, measured in their own windows
  const seq = render({ sets, frames: 48000,
    events: [[60, 110, 0, 10000], [60, 110, 12000, 22000],
             [60, 110, 24000, 34000], [60, 110, 36000, 46000]] });
  const picks = [0, 12000, 24000, 36000].map((on) =>
    rms(seq, on + 2000, on + 9000));
  const uniq = new Set(picks.map((v) => v.toFixed(3)));
  assert.ok(uniq.size >= 3,
    `four notes drew ${uniq.size} distinct values from Random (${picks.map((v) => v.toFixed(4)).join(", ")})`);
});

// ---------------------------------------------------------------------------
// THE FACTORY BANK. "Every factory program sounds, every time, and no two are
// the same sound" is test 8's own wording in DESIGN-mpc-synth.md, and it is
// the one part of N3 that a tidy-up can break without touching any code that
// looks like DSP.
// ---------------------------------------------------------------------------
const BANK = ["Init", "Fat Bass", "Acid Line", "Warm Pad", "Hollow Lead",
              "Rubber Keys", "Ring Bell", "Wind", "Sync Stab", "Sweep Drone",
              // 1.1
              "Sub Bass", "Reese Bass", "FM Bass", "Wobble Bass", "Saw Lead",
              "Robot Lead", "Hoover", "Breathy Flute", "Tine Keys", "Clav",
              "Drawbar Organ", "Soft Pluck", "Kalimba", "Glass Bell", "String Machine",
              "Soft Brass", "Breath Choir", "Night Pad", "Shimmer Pad", "Closing Pad",
              "Gated Strings", "Dotted Pulse", "Octave Bounce", "Rave Stab", "Zap",
              "Computer Talk",
              // 1.4
              "Supersaw", "Tearing Sync", "Sync Bass", "Wide Brass", "Drifting Pad", "Stacked Bass",
              "Solo Voltage", "Transistor Radio", "Thin Air", "Notch Tide", "Stadium Pluck", "Old Poly Keys"];
// How many live routes each program carries. ⚠️ A LITERAL, and it has to be.
// Test 8l reads each program's routes FROM THE PLUGIN, which is right — a
// second copy of the bank here would go stale the first time somebody voices a
// patch by ear. But it means a DELETED route is invisible: the dump reports
// three slots instead of four, the test checks three, and every one of them
// passes. Five mutations survived exactly that way. The count is the one thing
// that cannot be derived from the thing under test, so it is written down, and
// changing the bank has to acknowledge it here.
const ROUTE_COUNT = {
  Init: 0, "Fat Bass": 1, "Acid Line": 1, "Warm Pad": 2, "Hollow Lead": 2,
  "Rubber Keys": 2, "Ring Bell": 2, Wind: 3, "Sync Stab": 1, "Sweep Drone": 2,
  "Sub Bass": 2, "Reese Bass": 2, "FM Bass": 2, "Wobble Bass": 2,
  "Saw Lead": 2, "Robot Lead": 2, "Hoover": 3, "Breathy Flute": 3,
  "Tine Keys": 3, "Clav": 2, "Drawbar Organ": 3, "Soft Pluck": 3,
  "Kalimba": 3, "Glass Bell": 3, "String Machine": 2, "Soft Brass": 3,
  "Breath Choir": 3, "Night Pad": 3, "Shimmer Pad": 3, "Closing Pad": 2,
  "Gated Strings": 3, "Dotted Pulse": 3, "Octave Bounce": 2, "Rave Stab": 2,
  "Zap": 4, "Computer Talk": 3,
  "Supersaw": 2, "Tearing Sync": 2, "Sync Bass": 1, "Wide Brass": 2, "Drifting Pad": 3, "Stacked Bass": 2,
  "Solo Voltage": 2, "Transistor Radio": 2, "Thin Air": 2, "Notch Tide": 2, "Stadium Pluck": 2, "Old Poly Keys": 2,
};
// Init is deliberately the only empty one, so that it is the neutral starting
// point a first-time patch is built from.
const ROUTED = BANK.filter((n) => n !== "Init");

// IS IT PITCHED? The sharpest bin in the band against the median one: a tone
// has peaks, noise is flat. Spans five orders of magnitude across the bank, so
// it goes into the fingerprint as a log.
function peakiness(m, lo = 100, hi = 5000) {
  const w = binHz(m);
  const band = Array.from(m.slice(Math.round(lo / w), Math.round(hi / w))).sort((a, b) => a - b);
  const med = band[Math.floor(band.length / 2)];
  return band[band.length - 1] / (med + 1e-12);
}

// The spread of the spectral centroid over the held part of the note, as a
// fraction of its mean, from short windows.
function movement(l) {
  const c = [];
  for (let at = 6000; at + 2048 <= 34000; at += 1024) c.push(centroidHz(spectrum(l, at, 2048)));
  const mean = c.reduce((a, v) => a + v, 0) / c.length;
  return Math.sqrt(c.reduce((a, v) => a + (v - mean) ** 2, 0) / c.length) / mean;
}

// A program's sound in seven numbers: how fast it arrives, whether it is still
// there half a second later, how bright it is, how loud it peaks, how far off
// centre it sits, whether it is a tone or a noise, and how much it moves.
//
// ⚠️ TWO OF THESE FIELDS ARE HERE BECAUSE THE FINGERPRINT WITHOUT THEM CALLED
// REAL PAIRS DUPLICATES. Attack came first: without it a one-millisecond bass
// and a nine-hundred-millisecond pad of the same brightness and level are one
// sound, and Fat Bass / Warm Pad failed. Peakiness came second: without it a
// ring-modulated bell and a noise drone that happen to be equally quiet and
// equally bright are one sound, and Ring Bell / Wind failed at 0.212. Both
// were the measurement being wrong rather than the bank — the right response
// to a false duplicate is a fingerprint that can tell the two apart, never a
// looser threshold, which would have passed an actual copied program too.
// Measured 2026-12-07 (log10 peakiness): Wind 1.97, Sync Stab 2.19,
// Sweep Drone 2.94, Fat Bass 3.35, Init 3.58, Rubber Keys 4.11, Warm Pad 4.36,
// Hollow Lead 5.23, Acid Line 5.58, Ring Bell 7.04.
function fingerprint(prog) {
  const { l, r } = render({ prog, stereo: true, frames: 72000, bpm: 120, playing: true,
                            events: [[60, 110, 0, 36000], [64, 110, 2000, 36000]] });
  const m = spectrum(l, 14000);
  return [
    rms(l, 0, 4800),                               // the first 100 ms
    rms(l, 14000, 34000),                          // and 0.3 s later
    centroidHz(m) / 1000,
    peakAbs(l),
    Math.abs(rms(l, 4000, 34000) - rms(r, 4000, 34000)) * 10,
    Math.log10(peakiness(m) + 1) / 5,
    // HOW MUCH IT MOVES while the note is held: how far its brightness swings,
    // against its own average. Came with 1.1's bank — without it a Reese and a
    // tempo-synced wobble with the same average brightness and level are one
    // sound (0.115), and the wobble is the entire point of the second one.
    movement(l),
  ];
}

test("8k: every factory program sounds, every time, and no two are the same sound", () => {
  // Measured 2026-12-07 (peak, then rms over 0.08-0.75 s):
  //   Init 0.380/0.137  Fat Bass 0.477/0.184  Acid Line 0.322/0.079
  //   Warm Pad 0.461/0.162  Hollow Lead 0.407/0.217  Rubber Keys 0.317/0.047
  //   Ring Bell 0.332/0.024  Wind 0.227/0.044  Sync Stab 0.609/0.208
  //   Sweep Drone 0.667/0.279
  const prints = [];
  for (let p = 0; p < BANK.length; p++) {
    const f = fingerprint(p);
    prints.push(f);
    assert.ok(Number.isFinite(f[3]), `${BANK[p]} produced a non-finite sample`);
    // SOUNDS: a bank with a silent program in it reads as a broken
    // instrument, and it is the first thing anybody meets.
    assert.ok(f[3] > 0.08, `${BANK[p]} peaked at only ${f[3].toFixed(4)} — too quiet to be a program`);
    // AND DOES NOT CLIP. The master soft clip saturates at 1.5, so a program
    // over 0.95 is one that was authored into the clipper.
    assert.ok(f[3] < 0.95, `${BANK[p]} peaked at ${f[3].toFixed(4)} — authored into the clipper`);
  }
  // NO TWO THE SAME. Measured 2026-12-07: the closest real pair is Fat Bass /
  // Sweep Drone at 0.279 — they are the bank's two dark saw patches, so that
  // is the honest floor and not a flaw. The threshold sits at 0.15, a margin
  // of nearly 2x, because the mutation this guards against gives a distance of
  // exactly ZERO: one program's vector copied over another's. A threshold
  // chosen to sit just under the closest real pair would catch no more
  // mutations and would trip the next time somebody voices a patch by ear.
  let closest = Infinity, pair = "";
  for (let i = 0; i < prints.length; i++)
    for (let j = i + 1; j < prints.length; j++) {
      const d = Math.hypot(...prints[i].map((v, k) => v - prints[j][k]));
      if (d < closest) { closest = d; pair = `${BANK[i]} / ${BANK[j]}`; }
    }
  assert.ok(closest > 0.15, `${pair} are the same sound (distance ${closest.toFixed(3)})`);
});

test("8k2: every program sounds on its SECOND note, and its third", () => {
  // Macro Synth's lesson, and the shape of a real bug: a gate that is PULSED rather
  // than held, or an allocator that never frees, sounds perfect once and then
  // goes quiet. The first note is the one every careless test plays.
  for (let p = 0; p < BANK.length; p++) {
    const l = render({ prog: p, frames: 96000, bpm: 120, playing: true,
      events: [[60, 110, 0, 14000], [62, 110, 20000, 34000],
               [64, 110, 40000, 54000]] });
    const first = peakAbs(l, 0, 16000);
    const second = peakAbs(l, 20000, 36000);
    const third = peakAbs(l, 40000, 56000);
    assert.ok(second > first * 0.35,
      `${BANK[p]}'s second note peaked at ${second.toFixed(4)} against the first's ${first.toFixed(4)}`);
    assert.ok(third > first * 0.35,
      `${BANK[p]}'s third note peaked at ${third.toFixed(4)} against the first's ${first.toFixed(4)}`);
  }
});

test("8l: every route in every program reaches the sound — ONE SLOT AT A TIME", () => {
  // The mutation this exists for is "a program's matrix is zeroed": the patch
  // still sounds, still has the right name, and the thing that made it move is
  // gone. Reef shipped exactly that and its own test caught it.
  //
  // ⚠️ AND IT HAS TO BE SLOT BY SLOT. The first version of this zeroed all
  // four at once, which tests the matrix as a WHOLE — so dropping Warm Pad's
  // wheel route or Hollow Lead's PWM left slot 1 still moving, the difference
  // was still large, and both mutations survived a test whose name claimed to
  // cover every route. The slots each program uses are read from the plugin,
  // so no second copy of the bank lives here to go stale.
  let checked = 0;
  for (const name of ROUTED) {
    const p = BANK.indexOf(name);
    const routes = liveRoutes(dumpProgram(p));
    assert.equal(routes.length, ROUTE_COUNT[name],
      `"${name}" carries ${routes.length} live routes, not the ${ROUTE_COUNT[name]} ` +
      `recorded here — a route was added or deleted`);
    const args = { prog: p, frames: 72000, bpm: 120, playing: true,
                   events: [[60, 110, 0, 36000], [67, 110, 6000, 36000]],
                   ccs: [[1, 100, 3000]], ats: [[100, 3000]] };
    const live = render(args);
    for (const [slot, , , amt] of routes) {
      const d = diff(live, render({ ...args, sets: { [`Source ${slot}`]: MOD_SRC.Off } }));
      assert.ok(d.mean > 0.0002,
        `"${name}" slot ${slot} (amount ${amt}) changes its sound by only ` +
        `${d.mean.toFixed(6)} on average — that route does not reach the sound`);
      checked++;
    }
  }
  const expected = Object.values(ROUTE_COUNT).reduce((a, b) => a + b, 0);
  assert.equal(checked, expected,
    `${checked} routes were checked, not the ${expected} the bank records`);
  assert.equal(BANK.length, Object.keys(ROUTE_COUNT).length);
  // And Init really is the empty one, so the neutral starting point stays
  // neutral: it must have no live route at all.
  assert.deepEqual(liveRoutes(dumpProgram(BANK.indexOf("Init"))), [],
    "Init has a live route in it — it is meant to be the blank one");
  const args = { prog: BANK.indexOf("Init"), frames: 48000 };
  const d = diff(render(args), render({ ...args,
    sets: { "Source 1": MOD_SRC.Off, "Source 2": MOD_SRC.Off,
            "Source 3": MOD_SRC.Off, "Source 4": MOD_SRC.Off } }));
  assert.equal(d.max, 0, "turning Init's empty slots off changed its sound");
});

test("8l2: LFO 1 and LFO 2 are two different LFOs", () => {
  // ⚠️ A MUTATION THAT SURVIVED THE FIRST ROUND: wiring the LFO 2 source to
  // LFO 1's output. Both are live, both move the sound, and every test that
  // only asked "does this source reach the sound" passed. The question that
  // separates them is the RATE — so they are set to rates a factor of four
  // apart and each route's measured period has to match its own LFO.
  const rates = { "LFO 1": 4, "LFO 2": 1 };
  for (const [src, rate] of Object.entries(rates)) {
    const period = tracePeriod(centroidTrace(render({
      sets: flat({ Cutoff: 40, "LFO 1 Rate": hz(rates["LFO 1"]), "LFO 2 Rate": hz(rates["LFO 2"]),
                   "LFO 1 Mode": MODE.Free, "LFO 2 Mode": MODE.Free,
                   ...route(src, "Cutoff", 100) }),
      frames: 96000 }), 1024, 8000, 96000), 1024) / SR;
    assert.ok(Math.abs(period - 1 / rate) < 0.25 / rate,
      `a ${src} route modulated at ${(1 / period).toFixed(2)} Hz, not the ${rate} Hz on its own knob`);
  }
});

test("8m: no program's vector is short, so a program change cannot inherit", () => {
  // setProgram writes plainValues[k] only while k < size(), so a program
  // missing its tail silently KEEPS whatever the previous program left there.
  // The symptom is a patch that sounds different depending on what you played
  // before it, and one --prog can never show it: a fresh plugin's tail holds
  // the declared defaults and looks perfectly correct.
  //
  // So each program is rendered twice — alone, and after the program with the
  // most extreme tail — and the two must be identical. Sweep Drone is the
  // predecessor because it fills all of the LFO and matrix tail.
  const prev = BANK.indexOf("Sweep Drone");
  for (let p = 0; p < BANK.length; p++) {
    const args = { frames: 48000, bpm: 120, playing: true,
                   events: [[60, 110, 0, 24000]] };
    const alone = render({ ...args, prog: p });
    const after = render({ ...args, prog: [prev, p] });
    const d = diff(alone, after);
    assert.equal(d.max, 0,
      `"${BANK[p]}" sounded different after "Sweep Drone" (by ${d.max}) — ` +
      `its program vector does not cover every parameter`);
  }
});

// ---------------------------------------------------------------------------
// 1.4: unison, drift, sync, filter modes, Open, Legato, Vel>Level, Warmth, Bend Range.
// That they do nothing at their defaults is tests/oldbank.sh's job.
// ---------------------------------------------------------------------------
const NOTE = (n) => 440 * Math.pow(2, (n - 69) / 12);
const dB = (r) => 20 * Math.log10(r);
const noise = (extra) => flat({ "Osc1 Level": 0, "Noise Level": 60, "Noise Colour": 100, ...extra });

test("9a: UNISON widens the pitch by Detune, keeps the level, and Width makes it stereo", () => {
  const go = (u, det, wid) => render({ stereo: true, frames: 96000, sets: flat({ Unison: u, Detune: det, Width: wid }) });
  const one = go(1, 100, 100), mono = go(4, 100, 0), wide = go(4, 100, 100);
  assert.equal(diff(one.l, one.r).max, 0, "one copy is not in the middle");
  assert.equal(diff(mono.l, mono.r).max, 0, "Width 0 is not mono");
  assert.ok(diff(wide.l, wide.r).mean > 0.02, "Width 100 is not stereo");
  // +-50 cents of middle C is +-7.7 Hz: the copies stand there and the note itself is gone.
  const f = NOTE(60), at = (x, c) => magAt(x, 20000, 65536, f * Math.pow(2, c / 1200));
  for (const c of [-50, 50]) assert.ok(at(mono.l, c) > 5 * at(one.l, c), `no copy ${c} cents out`);
  assert.ok(at(mono.l, 0) < 0.2 * at(one.l, 0), "a copy is still on the note at full detune");
  const change = dB(rms(mono.l, 20000, 90000) / rms(one.l, 20000, 90000));
  assert.ok(Math.abs(change) < 2, `four copies changed the level by ${change.toFixed(1)} dB`);
});

test("9b: DRIFT makes every note different, stays near the pitch, and 0 repeats exactly", () => {
  const go = (d) => render({ frames: 200000, sets: flat({ Drift: d, "Amp Release": 1 }),
    events: [[57, 110, 0, 40000], [57, 110, 48000, 88000], [57, 110, 96000, 190000]] });
  const still = go(0), loose = go(100);
  // Offsets are whole 128-frame blocks apart, so without drift the two notes are the same samples.
  const same = (x) => { let m = 0; for (let i = 0; i < 38000; i++) m = Math.max(m, Math.abs(x[i] - x[48000 + i])); return m; };
  assert.ok(same(still) < 1e-3, `Drift 0: two notes differ by ${same(still)}`);
  assert.ok(same(loose) > 0.05, "Drift 100: two notes are the same");
  for (let at = 100000; at < 180000; at += 16000) {
    const p = pitchNote(loose, at, 8192, 55, 59);
    assert.ok(Math.abs(p - 57) < 0.31, `drifted to ${p.toFixed(2)}`);
  }
});

test("9c: SYNC moves the strongest harmonic up, keeps the pitch, and stays clean up high", () => {
  // The loudest tone that is NOT a multiple of the note, against the loudest that is. A synced wave is periodic at
  // the note's pitch, so a stray tone is either aliasing or the wrong pitch, wherever it lands.
  const stray = (x, f) => {
    const m = spectrum(x, 8000, 32768), w = binHz(m);
    let on = 0, off = 0;
    for (let i = Math.round(60 / w); i * w < 15000; i++) {
      const h = i * w / f;
      if (Math.abs(h - Math.round(h)) * f < 14 * w && h > 0.5) on = Math.max(on, m[i]); else off = Math.max(off, m[i]);
    }
    return dB(off / on);
  };
  // Worst stray tone allowed, by note.
  const LIMIT = { 48: -60, 72: -45, 84: -36, 96: -28 };
  const seen = [];
  for (const [name, shape] of Object.entries(SHAPE)) {
    const go = (note, sync) => render({ frames: 48000, events: [[note, 110, 0, -1]],
      sets: flat({ "Osc1 Shape": shape, Sync: sync, Open: 100 }) });
    assert.equal(strongest(go(48, 0), NOTE(48)), 1);
    assert.equal(strongest(go(48, 40), NOTE(48)), 2, `${name}: 40 % is 2.3 times the note`);
    assert.equal(strongest(go(48, 77), NOTE(48)), 5, `${name}: 77 % is 5 times the note`);
    for (const note of [48, 72, 84, 96]) {
      const got = stray(go(note, 40), NOTE(note));
      seen.push(`${name} ${note}: ${got.toFixed(0)} (unsynced ${stray(go(note, 0), NOTE(note)).toFixed(0)})`);
      if (process.env.SHOW) console.log(seen.at(-1));
      assert.ok(got < LIMIT[note], `${name}, note ${note}: a stray tone at ${got.toFixed(1)} dB`);
    }
  }
});
// Which harmonic of `f` is the loudest.
function strongest(x, f, at = 8000, n = 8192) {
  let b = 0, bh = 0;
  for (let h = 1; h < 12; h++) { const v = magAt2(x, at, n, h * f); if (v > b) { b = v; bh = h; } }
  return bh;
}
// Goertzel through a Hann window, so a loud partial does not leak into the gap beside it.
function magAt2(x, off, n, f) {
  let a = 0, b = 0;
  for (let i = 0; i < n; i++) {
    const w = (0.5 - 0.5 * Math.cos(2 * Math.PI * i / (n - 1))) * x[off + i], p = 2 * Math.PI * f * i / SR;
    a += w * Math.cos(p); b += w * Math.sin(p);
  }
  return Math.hypot(a, b) / n * 4;
}

test("9d: SYNC ENV sweeps with the mod envelope, both ways", () => {
  const go = (sync, env) => render({ frames: 60000, sets: flat({ "Osc1 Shape": 0, Sync: sync, "Sync Env": env, "Mod Attack": 1, "Mod Decay": 900 }) });
  const h = (x, at) => strongest(x, NOTE(60), at, 2048);
  const down = go(10, 80), up = go(90, -80);
  assert.ok(h(down, 1000) >= 3 && h(down, 50000) === 1, `Sync Env +80 went from harmonic ${h(down, 1000)} to ${h(down, 50000)}`);
  assert.ok(h(up, 1000) <= 3 && h(up, 50000) >= 5, `Sync Env -80 went from harmonic ${h(up, 1000)} to ${h(up, 50000)}`);
});

test("9e: FILTER MODE passes the right band in all four characters", () => {
  const MODES = { "Low-pass": 0, "Band-pass": 1, "High-pass": 2, Notch: 3 };
  for (const kind of KINDS) {
    const at = (mode) => {
      const m = spectrum(render({ frames: 80000, sets: noise({ Filter: FILTER[kind], Cutoff: 50, Reso: 20, "Filter Mode": mode }) }), 8000, 65536);
      const f = cutoffHz(FILTER[kind], 50);
      return { low: bandRms(m, 60, 200), mid: bandRms(m, f * 0.95, f * 1.05), high: bandRms(m, 9000, 14000) };
    };
    const lp = at(MODES["Low-pass"]), bp = at(MODES["Band-pass"]), hp = at(MODES["High-pass"]), no = at(MODES.Notch);
    assert.ok(lp.low > 4 * lp.high, `${kind} low-pass`);
    assert.ok(bp.mid > 2 * bp.low && bp.mid > 2 * bp.high, `${kind} band-pass: ${JSON.stringify(bp)}`);
    assert.ok(hp.high > 4 * hp.low, `${kind} high-pass: ${JSON.stringify(hp)}`);
    assert.ok(no.mid < 0.35 * no.low && no.mid < 0.35 * no.high, `${kind} notch: ${JSON.stringify(no)}`);
  }
});

test("9f: OPEN lifts the top of the cutoff and leaves the bottom alone", () => {
  const top = (cut, open) => bandRms(spectrum(render({ frames: 80000, sets: noise({ Cutoff: cut, Open: open }) }), 8000, 65536), 11000, 16000);
  assert.ok(top(100, 100) > 1.8 * top(100, 0), "Open 100 is no brighter with the filter wide open");
  assert.ok(Math.abs(dB(top(35, 100) / top(35, 0))) < 1, "Open moved a dark patch");
});

test("9g: LEGATO slides without a new attack, and goes back to the key still held", () => {
  const go = (on, events) => render({ frames: 96000, events, sets: flat({ Voices: 1, Legato: on, Glide: 30, "Osc1 Shape": 0,
    "Amp Decay": 400, "Amp Sustain": 20, "Amp Release": 60 }) });
  const over = [[57, 110, 0, 90000], [64, 110, 30000, 60000]];
  const off = go(0, over), on = go(1, over);
  assert.ok(peakAbs(off, 30000, 34000) > 2 * peakAbs(off, 27000, 29900), "Legato off no longer attacks again");
  assert.ok(peakAbs(on, 30000, 34000) < 1.2 * peakAbs(on, 27000, 29900), "Legato on attacked again");
  assert.ok(Math.abs(pitchNote(on, 45000, 4096) - 64) < 0.3, "it did not reach the new note");
  assert.ok(Math.abs(pitchNote(on, 75000, 4096) - 57) < 0.3, "it did not go back to the held key");
  assert.equal(peakAbs(on, 95500, 96000) < 1e-3, true, "the last key up did not stop it");
  const apart = go(1, [[57, 110, 0, 20000], [64, 110, 40000, 60000]]);
  assert.ok(peakAbs(apart, 40000, 44000) > 2 * peakAbs(apart, 16000, 19000), "separate notes must still attack");
});

test("9h: VEL>LEVEL runs from no difference to all of it", () => {
  const ratio = (amt) => {
    const at = (v) => rms(render({ sets: flat({ "Osc1 Shape": 0, "Vel>Level": amt }), events: [[60, v, 0, -1]] }));
    return at(32) / at(127);
  };
  assert.ok(Math.abs(ratio(0) - 1) < 0.01, `0 %: ${ratio(0)}`);
  assert.ok(ratio(80) > 0.36 && ratio(80) < 0.44, `80 %: ${ratio(80)}`);   // 0.2 + 0.8 * 32/127 = 0.40
  assert.ok(ratio(100) > 0.22 && ratio(100) < 0.29, `100 %: ${ratio(100)}`);
});

test("9i: WARMTH adds even and odd harmonics, holds the level, and leaves silence silent", () => {
  const go = (w) => render({ frames: 48000, events: [[60, 110, 0, 24000]], sets: flat({ "Osc1 Shape": 0, Warmth: w }) });
  const clean = go(0), warm = go(100), h = (x, k) => magAt2(x, 4000, 16384, k * NOTE(60));
  assert.ok(h(warm, 2) > 0.01 * h(warm, 1) && h(warm, 2) > 5 * h(clean, 2), "no second harmonic");
  assert.ok(h(warm, 3) > 0.02 * h(warm, 1) && h(warm, 3) > 3 * h(clean, 3), "no third harmonic");
  const change = dB(rms(warm) / rms(clean));
  assert.ok(Math.abs(change) < 3.5, `it changed the level by ${change.toFixed(1)} dB`);
  assert.equal(peakAbs(warm, 40000, 48000), 0, "it hums");
});

test("9j: BEND RANGE is the number on the knob", () => {
  for (const st of [0, 2, 7, 12]) {
    const x = render({ frames: 40000, bends: [[8191, 1000]], sets: flat({ "Bend Range": st }), events: [[57, 110, 0, -1]] });
    assert.ok(Math.abs(pitchNote(x, 12000, 8192, 50, 75) - 57 - st) < 0.15, `${st}: ${pitchNote(x, 12000, 8192, 50, 75) - 57}`);
  }
});

test("9k: nothing blows up with every new control at full", () => {
  for (const kind of KINDS) for (const mode of [0, 1, 2, 3]) {
    const x = render({ frames: 48000, sets: { ...flat(), Filter: FILTER[kind], "Filter Mode": mode, Reso: 100, Drive: 100, Unison: 4, Detune: 100,
      Width: 100, Drift: 100, Sync: 100, "Sync Env": 100, Open: 100, Warmth: 100, FM: 100, Ring: 50, "Osc2 Level": 100, "Sub Level": 100, "Noise Level": 100 },
      events: [[24, 127, 0, 40000], [60, 127, 0, 40000], [108, 127, 0, 40000], [127, 127, 0, 40000]] });
    assert.ok(x.every(Number.isFinite) && peakAbs(x) <= 1.01, `${kind}, mode ${mode}: peak ${peakAbs(x)}`);
  }
});
