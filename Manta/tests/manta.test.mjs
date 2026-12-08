// Manta's engine, N1 — DESIGN-mpc-synth.md, "How we decide it is right",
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
//   node --test plugins/Manta/tests/manta.test.mjs     (from the SDK root)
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
const PLUGIN = path.dirname(HERE);                  // plugins/Manta
const ROOT = path.dirname(path.dirname(PLUGIN));    // the SDK root
const SRC = path.join(HERE, "render.cpp");
const BIN = path.join(HERE, "build", "render");
const PARAMS = path.join(PLUGIN, "build", "params.json");
const TMP = fs.mkdtempSync(path.join(os.tmpdir(), "manta-"));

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
  "LFO1 Shape": 31, "LFO1 Rate": 32, "LFO1 Div": 33, "LFO1 Mode": 34,
  "LFO2 Shape": 35, "LFO2 Rate": 36, "LFO2 Div": 37, "LFO2 Mode": 38,
  Voices: 39, Glide: 40, Chorus: 41,
  "Src 1": 42, "Dst 1": 43, "Amt 1": 44,
  "Src 2": 45, "Dst 2": 46, "Amt 2": 47,
  "Src 3": 48, "Dst 3": 49, "Amt 3": 50,
  "Src 4": 51, "Dst 4": 52, "Amt 4": 53,
};
const FILTER = { "12 dB": 0, Ladder: 1, Acid: 2, Growl: 3 };
const KINDS = Object.keys(FILTER);

// The continuous SHAPE knob's four landmarks. 100/3 rather than 33.3 because
// the blend is exact only on the thirds.
const SHAPE = { sine: 0, triangle: 100 / 3, saw: 200 / 3, pulse: 100 };

function ensureBin() {
  const srcAge = fs.statSync(SRC).mtimeMs;
  const cppAge = fs.statSync(path.join(PLUGIN, "src", "Manta.cpp")).mtimeMs;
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
// offFrame < 0 meaning "never released". Returns the LEFT channel.
function render({ sets = {}, events = [[60, 110, 0, -1]], frames = 24000, prog = null } = {}) {
  ensureBin();
  const out = path.join(TMP, `r${renders++}.f32`);
  const argv = ["--out", out, "--sr", String(SR), "--frames", String(frames)];
  if (prog !== null) argv.push("--prog", String(prog));
  for (const [name, value] of Object.entries(sets)) {
    const i = INDEX[name];
    assert.ok(i !== undefined, `no parameter called "${name}"`);
    argv.push("--set", `${i}=${value}`);
  }
  for (const [note, vel, on, off] of events) argv.push("--ev", `${note},${vel},${on},${off}`);
  execFileSync(BIN, argv, { cwd: ROOT, stdio: "pipe" });
  const b = fs.readFileSync(out);
  const inter = new Float32Array(b.buffer, b.byteOffset, b.byteLength / 4);
  const l = new Float32Array(inter.length / 2);
  for (let i = 0; i < l.length; i++) l[i] = inter[i * 2];
  fs.rmSync(out);
  return l;
}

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
    `${PARAMS} is missing — run: python3 tools/build.py plugins/Manta`);
  const built = JSON.parse(fs.readFileSync(PARAMS, "utf8"));
  assert.equal(built.params.length, 54, "Manta declares 54 parameters");
  assert.equal(Object.keys(INDEX).length, 54);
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
    const x = render({ sets: flat({ Chorus: depth }), frames: 96000 });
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
  const x = render({ sets: flat({ Chorus: 100, "Amp Release": 5 }),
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
  const onAlone = render({ sets: flat({ Chorus: 60 }), frames: 8000, events: [[67, 110, 2000, -1]] });
  const onAfter = render({ sets: flat({ Chorus: 60 }), frames: 8000,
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
  const x = render({ sets: flat({ "Osc1 Shape": SHAPE.sine, Chorus: 100 }), frames: 96000 });
  const w = [];
  for (let o = 24000; o < 90000; o += 2000) w.push(rms(x, o, o + 2000));
  const ratio = Math.min(...w) / Math.max(...w);
  assert.ok(ratio < 0.15,
    `the two chorus taps never cancel (quietest window is ${(100 * ratio).toFixed(0)} % of ` +
    `the loudest) — they are sweeping together instead of against each other`);
});
