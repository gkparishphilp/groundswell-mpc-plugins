#!/usr/bin/env python3
"""Render Sample Drums' starter kits from Groundswell's own drum plugins (nothing borrowed).

Needs the three drum plugins built for this computer first:
    python3 tools/build.py "plugins/Analog Drums"; ... "plugins/Digital Drums"; ... "plugins/FM Drums"
Then, from the SDK root:
    python3 "plugins/Sample Drums/tools/make_kits.py"

Writes Content/Kits/01 Analog 808 ... 05 Break. One-shots are mono, trimmed and peak-normalised to
-3 dBFS; the break is one stereo bar at 96 BPM (16 sixteenths, so 16 slices land on the steps).
"""
import array, os, shutil, subprocess, sys, tempfile, wave

SDK = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUT = os.path.join(SDK, "plugins", "Sample Drums", "Content", "Kits")
HOST = os.path.join(SDK, ".sdk-tools", "host_sim")
EXT = ".dll" if sys.platform == "win32" else (".dylib" if sys.platform == "darwin" else ".so")
LIB = {
    "analog": os.path.join(SDK, "plugins", "Analog Drums", "build", "native", "analog-drums" + EXT),
    "digital": os.path.join(SDK, "plugins", "Digital Drums", "build", "native", "digital-drums" + EXT),
    "fm": os.path.join(SDK, "plugins", "FM Drums", "build", "native", "fm-drums" + EXT),
}
TMP = tempfile.mkdtemp()

def render(lib, program, notes, seconds):
    path = os.path.join(TMP, "r.wav")
    subprocess.run([HOST, LIB[lib], "render", "--program", str(program), "--notes", notes,
                    "--seconds", str(seconds), "--out", path], check=True, capture_output=True)
    w = wave.open(path)
    assert w.getsampwidth() == 2 and w.getnchannels() == 2
    data = array.array("h", w.readframes(w.getnframes()))
    return data[0::2], data[1::2], w.getframerate()

def write(path, chans, sr):
    w = wave.open(path, "wb")
    w.setnchannels(len(chans)); w.setsampwidth(2); w.setframerate(sr)
    inter = array.array("h", [0]) * (len(chans[0]) * len(chans))
    for c, ch in enumerate(chans):
        inter[c::len(chans)] = array.array("h", (max(-32767, min(32767, int(round(x)))) for x in ch))
    w.writeframes(inter.tobytes()); w.close()

def one_shot(lib, program, note, path, vel=110):
    L, R, sr = render(lib, program, "0:%d:%d:0.1" % (note, vel), 4.0)
    mono = [(a + b) * 0.5 for a, b in zip(L, R)]
    peak = max(abs(x) for x in mono) or 1.0
    end = max(i for i, x in enumerate(mono) if abs(x) > peak * 0.001) + int(0.005 * sr)
    mono = mono[:end]
    g = 0.708 * 32767 / peak
    fade = int(0.005 * sr)
    out = [x * g * (min(1.0, (len(mono) - i) / fade)) for i, x in enumerate(mono)]
    write(path, [out], sr)

def kit(folder, items):
    d = os.path.join(OUT, folder); os.makedirs(d, exist_ok=True)
    for i, (lib, prog, note, name) in enumerate(items):
        one_shot(lib, prog, note, os.path.join(d, "%02d %s.wav" % (i + 1, name)))
    print("wrote", folder, "(%d sounds)" % len(items))

def main():
    for f in LIB.values():
        if not os.path.exists(f): sys.exit("build this first: " + f)
    if os.path.isdir(OUT): shutil.rmtree(OUT)
    os.makedirs(OUT)
    names = ["Kick", "Snare", "Clap", "Rim", "Closed Hat", "Open Hat", "Cymbal", "Cowbell",
             "Low Tom", "Mid Tom", "High Tom", "Clave", "Low Conga", "High Conga", "Maracas", "Boom"]
    kit("01 Analog 808", [("analog", 0, 36 + i, n) for i, n in enumerate(names)])
    kit("02 Analog 909", [("analog", 1, 36 + i, n) for i, n in enumerate(names)])
    dn = ["Drum 1", "Drum 2", "Drum 3", "Snare", "Clap", "Closed Hat", "Open Hat"]
    kit("03 Digital", [("digital", 0, 36 + i, n) for i, n in enumerate(dn)] +
                      [("digital", 1, 36 + i, "Techno " + n) for i, n in enumerate(dn)] +
                      [("digital", 2, 36, "Zap Kick"), ("digital", 2, 37, "Zap Tom")])
    fn = ["Kick", "Snare", "Tom", "Clave", "Hat", "Bell"]
    kit("04 FM", [("fm", 0, 36 + i, n) for i, n in enumerate(fn)] +
                 [("fm", 2, 36 + i, "Metal " + n) for i, n in enumerate(fn)] +
                 [("fm", 3, 36, "Wood Kick"), ("fm", 3, 38, "Wood Tom"), ("fm", 3, 39, "Wood Clave"),
                  ("fm", 3, 41, "Marimba")])

    # The break: Analog Drums' Hybrid kit, one bar at 96 BPM. Two bars are rendered and the second
    # kept, so the first bar's tails ring into its start as they would in a loop.
    step = 60.0 / 96 / 4
    pat = {36: [(0, 120), (3, 90), (8, 115), (10, 100)], 37: [(4, 115), (12, 115), (7, 45), (15, 50), (13, 40)],
           38: [(12, 90)], 40: [(s, 85 if s % 2 == 0 else 55) for s in range(16) if s not in (6, 14)],
           41: [(6, 90), (14, 90)], 47: [(11, 80)]}
    ev = []
    for bar in range(2):
        for note, hits in pat.items():
            for s, v in hits: ev.append("%.4f:%d:%d:0.05" % ((bar * 16 + s) * step, note, v))
    L, R, sr = render("analog", 4, ",".join(ev), 16 * step * 2 + 0.5)
    n = int(round(16 * step * sr))
    L, R = L[n:2 * n], R[n:2 * n]
    peak = max(max(abs(x) for x in L), max(abs(x) for x in R)) or 1
    g = 0.89 * 32767 / peak
    d = os.path.join(OUT, "05 Break"); os.makedirs(d)
    write(os.path.join(d, "Break 96.wav"), [[x * g for x in L], [x * g for x in R]], sr)
    print("wrote 05 Break (one bar, %d frames)" % n)
    shutil.rmtree(TMP)

main()
