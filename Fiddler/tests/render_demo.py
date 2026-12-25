#!/usr/bin/env python3
"""Render Fiddler's scratch demo through host_sim: the MPC host's drums, held at 4 s, scratched by a scripted hand.

    python3 plugins/Fiddler/tests/render_demo.py      # writes plugins/Fiddler/build/scratch-demo-hostsim.wav

The hand is sampled at 60 Hz and sent as host_sim --at steps (setParameter between blocks), exactly the UI-rate
stepping a touch screen gives the plugin, so the demo is also the servo's listening test.
"""
import math
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
SDK = os.path.dirname(os.path.dirname(PROJECT))
ext = {"darwin": "dylib", "win32": "dll"}.get(sys.platform, "so")
LIB = os.path.join(PROJECT, "build", "native", "fiddler." + ext)
OUT = os.path.join(PROJECT, "build", "scratch-demo-hostsim.wav")

HOLD, SECONDS, UI_HZ = 4.0, 22.0, 60.0


def hand_x(t):
    if t < 2.0: return 0.5                                                   # the held bar plays on
    if t < 6.0: return 0.5 + 0.10 * math.sin(2 * math.pi * 2.0 * (t - 2.0))  # baby scratches
    if t < 6.8: return 0.5                                                   # let go: the motor spins it up
    if t < 10.8: return 0.45 + 0.12 * math.sin(2 * math.pi * 2.0 * (t - 6.8))  # chirps (with the fader)
    if t < 11.6: return 0.45                                                 # let go
    if t < 14.0: return 0.3 + 0.3 * min(1.0, math.fmod(t - 11.6, 0.25) / 0.12)  # forward pushes: 1/8 notes,
                                                                             # finger lifted and put back (a re-grab)
    return 0.55                                                              # let go, plays out


def hand_y(t):
    if 6.8 <= t < 10.8:
        ph = math.fmod((t - 6.8) * 2.0, 1.0)                                 # closed at each stroke's ends
        return 0.0 if (ph < 0.08 or 0.42 < ph < 0.58 or ph > 0.92) else 1.0
    if 11.6 <= t < 14.0:
        return 1.0 if math.fmod(t * 12.0, 1.0) < 0.5 else 0.0                # transformer while pushing
    return 1.0


args = [os.path.join(SDK, ".sdk-tools", "host_sim"), LIB, "render", "--out", OUT, "--input", "drums",
        "--seconds", str(SECONDS), "--bpm", "120", "--at", "%.3f:Hold=On" % HOLD]
last = (None, None)
k = 0
while HOLD + k / UI_HZ < SECONDS:
    t = k / UI_HZ
    x, y = round(hand_x(t) * 100, 1), round(hand_y(t) * 100, 1)
    if x != last[0]: args += ["--at", "%.4f:Platter=%g" % (HOLD + t, x)]
    if y != last[1]: args += ["--at", "%.4f:Fader=%g" % (HOLD + t, y)]
    last = (x, y)
    k += 1
sys.exit(subprocess.call(args))
