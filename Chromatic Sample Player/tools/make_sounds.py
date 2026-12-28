#!/usr/bin/env python3
"""Render Chromatic Sample Player's starter sounds from Groundswell's own plugins (nothing borrowed).

Needs FM Synth, Analog Synth and Hammerhead built for this computer first (python3 tools/build.py ...).
    python3 "plugins/Chromatic Sample Player/tools/make_sounds.py"

Writes Content/Sounds/NN Name/Name <note>.wav: 16-bit, trimmed, the notes of a sound brought half way to the same level.
"""
import array, math, os, shutil, subprocess, sys, tempfile, wave
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
OUT = os.path.join(HERE, "..", "Content", "Sounds")
HOST = os.path.join(SDK, ".sdk-tools", "host_sim")
EXT = {"win32": ".dll", "darwin": ".dylib"}.get(sys.platform, ".so")
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

# folder, plugin, program, roots, held s, kept s, channels, extra settings
SOUNDS = [
    ("01 Tine Keys",     "FM Synth",     "Tine Keys",        (36, 44, 52, 60, 68, 76, 84), 3.0, 3.0, 1, []),
    ("02 Vibes",         "Hammerhead",   "Harbour Vibes",    (48, 57, 66, 75, 84), 2.6, 2.6, 1, []),
    ("03 Marimba",       "Hammerhead",   "Rosewood Marimba", (36, 45, 54, 63, 72, 81), 1.2, 1.4, 1, []),
    ("04 Kalimba",       "Hammerhead",   "Shell Kalimba",    (48, 58, 68, 78), 1.6, 1.8, 1, []),
    ("05 Nylon Pluck",   "Hammerhead",   "Nylon Pluck",      (36, 44, 52, 60, 68, 76), 2.0, 2.2, 1, []),
    ("06 Music Box",     "FM Synth",     "Music Box",        (60, 72, 84), 1.8, 1.8, 1, []),
    ("07 Drawbar Organ", "FM Synth",     "Drawbars",         (36, 48, 60, 72, 84), 1.6, 1.6, 1, []),
    ("08 String Machine", "Analog Synth", "String Machine",  (36, 48, 60, 72), 2.4, 2.4, 2, []),
    ("09 Breath Choir",  "Analog Synth", "Breath Choir",     (48, 58, 68, 78), 2.4, 2.4, 1, []),
    ("10 Soft Brass",    "Analog Synth", "Soft Brass",       (40, 50, 60, 70), 2.0, 2.0, 1, []),
    ("11 Cello",         "Hammerhead",   "Kelp Cello",       (36, 45, 54, 63), 2.4, 2.4, 1, []),
    ("12 Minor Stab",    "Analog Synth", "Saw Lead",         (60,), 0.35, 1.2, 1, "chord"),
]


def lib(plugin):
    slug = plugin.lower().replace(" ", "-")
    return os.path.join(SDK, "plugins", plugin, "build", "native", slug + EXT)


def programs(plugin):
    import json
    return json.loads(subprocess.run([HOST, lib(plugin), "dump"], check=True, capture_output=True).stdout)["programs"]


def render(tmp, plugin, program, root, hold, keep, chord):
    path = os.path.join(tmp, "%s-%d-%d.wav" % (plugin, program, root))
    notes = ",".join("0:%d:%d:%g" % (root + i, 100, hold) for i in ((0, 3, 7, 12) if chord else (0,)))
    subprocess.run([HOST, lib(plugin), "render", "--program", str(program), "--notes", notes, "--seconds", str(keep),
                    "--sr", "44100", "--out", path], check=True, capture_output=True)
    with wave.open(path) as w:
        d = array.array("h", w.readframes(w.getnframes()))
    return d[0::2], d[1::2]


def main():
    shutil.rmtree(OUT, ignore_errors=True)
    listing = {p: programs(p) for p in {s[1] for s in SOUNDS}}
    tmp = tempfile.mkdtemp()
    sr = 44100
    for folder, plugin, name, roots, hold, keep, chans, extra in SOUNDS:
        prog = listing[plugin].index(name)
        with ThreadPoolExecutor(4) as ex:
            takes = list(ex.map(lambda r: render(tmp, plugin, prog, r, hold, keep, extra == "chord"), roots))
        d = os.path.join(OUT, folder); os.makedirs(d)
        out = []
        for L, R in takes:
            ch = [[float(x) for x in L], [float(x) for x in R]] if chans == 2 else [[(a + b) * .5 for a, b in zip(L, R)]]
            peak = max(max(abs(x) for x in c) for c in ch) or 1.0
            a = next(i for i in range(len(ch[0])) if any(abs(c[i]) > peak * .002 for c in ch))
            a = max(0, a - 32)                                              # trimmed to the attack
            b = max(i for i in range(len(ch[0])) if any(abs(c[i]) > peak * .0015 for c in ch))
            out.append(([c[a:b] for c in ch], peak))
        for root, (ch, p) in zip(roots, out):
            g = .8 * 32767 / math.sqrt(p * max(q for _, q in out))          # half way to an even level
            n = len(ch[0]); fade = int(.02 * sr)
            pcm = array.array("h", [0]) * (n * chans)
            for c, x in enumerate(ch):
                pcm[c::chans] = array.array("h", (int(round(v * g * min(1.0, (n - i) / fade))) for i, v in enumerate(x)))
            note = NAMES[root % 12] + str(root // 12 - 2)
            with wave.open(os.path.join(d, "%s %s.wav" % (folder[3:], note)), "wb") as w:
                w.setnchannels(chans); w.setsampwidth(2); w.setframerate(sr); w.writeframes(pcm.tobytes())
        print("%-18s %d samples, peaks %s" % (folder, len(roots), " ".join("%.2f" % (.8 * math.sqrt(p / max(q for _, q in out))) for _, p in out)))
    shutil.rmtree(tmp)


if __name__ == "__main__":
    main()
