#!/usr/bin/env python3
"""Build Fiddler's touch skin (plugins/Fiddler/skins/): the UI-kit page from ui.json, plus an XY pad.

    python3 plugins/Fiddler/skin/make_skin.py     # after one build (it needs build/params.json); then build again

Render BEFORE tools/build.py: the build copies skins/ as it finds it and does not re-render.

gen_ui.py does not make XYPads, so this script runs it on ui.json (the eight kit controls in columns 3 and 4) and
then adds, in columns 1 and 2:
    * a plain panel for the pad, with the cut zone (the bottom 30 %, where the Fader closes) a shade darker,
    * an XYPad (docs/ui-reference.md 6.14, "less tested") bound to Platter (X) and Fader (Y), with a puck,
    * three captions in the MPC's font.
No artwork: plain colours, the UI kit, and a generated circle for the puck.

Q-Links (Bank Direction Column): column 1 is the performance bank: Platter, Fader, Hold, Mix (top to bottom), so a
4-knob MPC's first bank plays the whole scratch. Column 2 is left empty (the pad is two columns wide); columns 3
and 4 are the controls beside them. Program mode: Platter, Fader, Hold, Mix, then the rest.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
SDK = os.path.dirname(os.path.dirname(PROJECT))
OUT = os.path.join(PROJECT, "skins")
PARAMS = os.path.join(PROJECT, "build", "params.json")

# Parameter indices (src/Fiddler.cpp ParamIndex; checked against build/params.json below).
NAMES = ["Output", "Mix", "Platter", "Fader", "Hold", "Length", "Motor", "Let Go", "Curve", "Tone"]
P = {n: i for i, n in enumerate(NAMES)}

BG = "ff1e1d1e"          # gen_ui's default page background
PAD = "ff2b2a2c"         # the pad: one step up from the page
CUT = "ff161517"         # the cut zone: darker than the page
PAD_X, PAD_Y, PAD_W, PAD_H = 23, 45, 598, 559     # columns 1-2, rows 1-4 of the slot grid
CUT_EDGE = 0.30          # scratch_core.h CutGate::kEdge
PUCK = 72                # puck diameter, px
AMBER = (255, 162, 26)   # the amber kit's accent


def comp(name, ctype, data, bounds, focus="No", remap=None):
    return {"version": 2,
            "componentData": {"version": 1, "name": name, "type": ctype, "data": data},
            "handle remapping": {"version": 1, "map": remap or []},
            "bounds": {"version": 1, "acceptsHWFocus": focus, "showWhenDataModelInvalid": "Show",
                       "whenVisible": "Always", "boundsType": "Absolute", "bounds": bounds}}


def rect(name, colour, x, y, w, h):
    return comp(name, "Image", {"version": 2, "imageType": "Regular", "colour": colour, "image": "Invalid"},
                "%d %d %d %d" % (x, y, w, h))


def caption(name, text, x, y, w, h, colour="ff9a9a9e", height=22.0, just="left"):
    style = {"version": 1, "font": {"version": 1, "name": "Titillium Web", "style": "Regular", "height": height},
             "colour": colour, "justification": just, "case": "Original"}
    return comp(name, "Label", {"version": 1, "textStyle": style, "type": "Text", "handleName": "Data", "text": text},
                "%d %d %d %d" % (x, y, w, h), remap=[{"key": "Data", "value": "Parameter 0"}])   # valid handle, or blank


def make_puck(path):
    s = 4  # supersample
    im = Image.new("RGBA", (PUCK * s, PUCK * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([2 * s, 2 * s, (PUCK - 2) * s, (PUCK - 2) * s], fill=AMBER + (255,))
    d.ellipse([14 * s, 14 * s, (PUCK - 14) * s, (PUCK - 14) * s], fill=(30, 29, 30, 255))
    d.ellipse([30 * s, 30 * s, (PUCK - 30) * s, (PUCK - 30) * s], fill=AMBER + (255,))   # the spindle
    im.resize((PUCK, PUCK), Image.LANCZOS).save(path)


def main():
    if not os.path.isfile(PARAMS):
        sys.exit("make_skin: build/params.json is missing; run tools/build.py plugins/Fiddler once first")
    names = [p["name"] for p in json.load(open(PARAMS))["params"]]
    if names[:len(NAMES)] != NAMES:
        sys.exit("make_skin: parameter list changed (%s); update NAMES" % names)

    tmp = tempfile.mkdtemp()
    try:
        subprocess.check_call([sys.executable, os.path.join(SDK, "tools", "gen_ui.py"), "--params", PARAMS,
                               "--ui", os.path.join(PROJECT, "ui.json"), "--out", tmp,
                               "--kit-cache", os.path.join(PROJECT, "build"), "--quiet"])
        tui = json.load(open(os.path.join(tmp, "TUI.json")))
        tab = tui["pageData"]["tabs"][0]
        comps = tab["componentDefinition"]["componentsData"]

        cut_h = int(round(PAD_H * CUT_EDGE))
        pad = [
            rect("pad", PAD, PAD_X, PAD_Y, PAD_W, PAD_H),
            rect("cut zone", CUT, PAD_X, PAD_Y + PAD_H - cut_h, PAD_W, cut_h),
            caption("pad title", "PLATTER  ← drag →", PAD_X + 16, PAD_Y + 10, 400, 34),
            caption("pad open", "FADER open ↑", PAD_X + PAD_W - 276, PAD_Y + 10, 260, 34, just="right"),
            caption("pad cut", "cut ↓", PAD_X + 16, PAD_Y + PAD_H - 44, 200, 34),
            comp("xy", "XYPad", {"version": 1, "xPositionHandle": "Parameter %d" % P["Platter"],
                                 "yPositionHandle": "Parameter %d" % P["Fader"], "image": "puck.png"},
                 "%d %d %d %d" % (PAD_X, PAD_Y, PAD_W, PAD_H)),
        ]
        tab["componentDefinition"]["componentsData"] = pad + comps
        rects = tab.get("qlinkBoundsData", [])
        padrect = "%d %d %d %d" % (PAD_X - 10, PAD_Y - 10, PAD_W + 20, PAD_H + 20)
        tab["qlinkBoundsData"] = [padrect, padrect] + rects[-2:]

        ql = json.load(open(os.path.join(tmp, "Q-Links.json")))
        m = ql["Screen Mode Q-Links"]["map"][0]["Q-Links"]
        for knob, name in ((13, "Platter"), (9, "Fader"), (5, "Hold"), (1, "Mix")):
            m["Q-Link %d" % knob] = P[name]
        for knob in (14, 10, 6, 2):
            m["Q-Link %d" % knob] = -1
        order = ["Platter", "Fader", "Hold", "Mix", "Motor", "Let Go", "Curve", "Tone", "Length", "Output"]
        ql["Program Mode Q-Links"] = {"Q-Link %d" % (i + 1): (P[order[i]] if i < len(order) else -1)
                                      for i in range(16)}

        if os.path.isdir(OUT):
            shutil.rmtree(OUT)
        shutil.copytree(tmp, OUT)
        with open(os.path.join(OUT, "TUI.json"), "w") as f:
            json.dump(tui, f, indent=1)
        with open(os.path.join(OUT, "Q-Links.json"), "w") as f:
            json.dump(ql, f, indent=4)
        make_puck(os.path.join(OUT, "puck.png"))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("make_skin: wrote %s" % os.path.relpath(OUT, os.getcwd()))


if __name__ == "__main__":
    main()
