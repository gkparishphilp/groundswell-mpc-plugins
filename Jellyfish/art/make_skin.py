#!/usr/bin/env python3
"""Build Jellyfish's hand-made skin (plugins/Jellyfish/skins/) from the artwork in this folder.

    python3 plugins/Jellyfish/art/make_skin.py      # writes skins/ and build/skin-preview-*.png

Render BEFORE tools/build.py: the build copies skins/ as it finds it and does not re-render.

Source art:
    panel-src.webp          the user's panel: a glowing iridescent jellyfish at the right, its tentacles trailing left
                            across the middle, the "Jellyfish" script logo over "MODULATION SUITE" across the top
                            centre, kelp at the left edge and coral along the bottom (2000x981, ~the 1280:628 aspect,
                            so it scales straight on)
    knob_small.webp         black fluted knob with skirt, pointer at 12 o'clock (shared with the other Groundswell skins)
    pill_on/off.webp        button pill (shared likewise)

Layout: three tabs, four Q-Link columns each, over the darker water on the left and in the band below the logo.
The logo, the tagline and the jellyfish stay clear; each column sits in a dark scrim so names and values read over
the tentacles. Each column is one related set of four, under a heading in the style of the tagline.

    MAIN    MORPH (Morph, Routing, Speed, Intensity)   | STEREO (Spread, Stereo, Width, Cross FB)
            CHARACTER (Tentacles, Vintage, Duck, Tilt) | LEVEL (Mix, Output)
    SLOTS   SLOT A (Engine, Mode, Tone, Feedback)      | MOTION A (Sync, Rate, Div, Depth)
            SLOT B (Engine, Mode, Tone, Feedback)      | MOTION B (Sync, Rate, Div, Depth)
    PULSE   PULSE (Pulse, Shape, Div)                  | FOLLOW (Follow, Target)

Routing, Stereo and the two Syncs are single pills, lit at Parallel / Sides / On. Choice parameters are rotary
selectors with a detent dot per choice; Mode is a 4-position selector whose value text names what it does for the
current engine. Signed parameters (Speed, Tone, Feedback, Follow, Tilt) have a magenta arc from 12 o'clock.
Q-Links run in columns (bank direction Column), matching ui.json's "qlinkGroups": "columns".

The skin binds to parameter indices, so regenerate it whenever the parameter list changes (the script checks its
table against build/params.json). Drawing machinery adapted from Whirlpool's generator (deliberately not a shared
import: a plugin's artwork should not break because a sibling's did). To fall back to the plain UI-kit panel from
ui.json, delete skins/ and rebuild.
"""
import json
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
SDK = os.path.dirname(os.path.dirname(PROJECT))
sys.path.insert(0, os.path.join(SDK, "tools"))
import gen_ui as G  # noqa: E402  (TUI.json building blocks)
from gen_ui import obj, Obj  # noqa: E402

OUT = os.path.join(PROJECT, "skins")
PREVIEW_DIR = os.path.join(PROJECT, "build")

W, H = 1280, 628
CREAM = (244, 238, 224)                # the logo's lettering: names, headings
TEAL = (116, 218, 222)                 # the tagline: arcs, detent dots, outlines
COPPER = (236, 128, 232)               # the bell's magenta glow: signed (bipolar) arcs (name kept from Whirlpool)
FOCUS = "ff74dade"
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"   # build-time only: baked into the PNGs
FONT_DEMI, FONT_MEDIUM, FONT_REGULAR = 2, 5, 7        # face indices in Avenir Next.ttc

# Parameter names in index order (must match src/Jellyfish.cpp; checked against build/params.json).
NAMES = ["Output", "Mix", "Morph", "Routing", "Speed", "Intensity",
         "Engine A", "Rate A", "Sync A", "Div A", "Depth A", "Feedback A", "Tone A", "Mode A",
         "Engine B", "Rate B", "Sync B", "Div B", "Depth B", "Feedback B", "Tone B", "Mode B",
         "Spread", "Stereo", "Width", "Cross FB", "Tentacles", "Pulse", "Pulse Shape", "Pulse Div",
         "Follow", "Follow Tgt", "Vintage", "Duck", "Tilt"]
P = {n: i for i, n in enumerate(NAMES)}

ENGINES = ["Off", "Chorus", "Dimension", "Ensemble", "Flanger", "Thru-Zero", "Barber Flg", "Phaser", "Barber Phs",
           "Vibrato", "Tremolo", "Auto-Pan", "Freq Shift"]
DIVS = ["1/64", "1/32T", "1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4", "1/2T", "1/4D",
        "1/2", "1/2D", "1/1", "2/1"]
OFF_ON = ["Off", "On"]
CHOICES = {P["Routing"]: ["Series", "Parallel"], P["Engine A"]: ENGINES, P["Engine B"]: ENGINES,
           P["Sync A"]: OFF_ON, P["Sync B"]: OFF_ON, P["Div A"]: DIVS, P["Div B"]: DIVS,
           P["Stereo"]: ["L/R", "Sides"],
           P["Pulse Shape"]: ["Swell", "Rise", "Fall", "Pump", "Square", "Breath",
                              "Tresillo", "Gallop", "Offbeat", "Clave", "Stutter"],
           P["Pulse Div"]: DIVS, P["Follow Tgt"]: ["Speed", "Depth", "Both"]}
# Integer selectors whose value text depends on another parameter (no fixed choice labels): detent count only.
DETENTS = {P["Mode A"]: 4, P["Mode B"]: 4}
BIPOLAR = {P["Speed"], P["Feedback A"], P["Feedback B"], P["Tone A"], P["Tone B"], P["Follow"], P["Tilt"]}
MOMENTARY = set()


def detents(i):
    return len(CHOICES[i]) if i in CHOICES else DETENTS[i]


# The four column banks: x of each column, then the shared top, cell width and height. Two pairs over the dark
# water left of the jellyfish, under the logo; the jellyfish and the trailing tentacles nearest it stay in view.
COL_X = (26, 210, 414, 598)
TOP_Y = 236
CELL_W, CELL_H = 170, 82
HEAD_Y = 219                           # column headings, just under the tagline

# Inside a cell: the knob (or pill) in a 70 px area on the left, the name and value to its right.
KNOB = dict(src="knob_small.webp", crop=300, knob=40, arc_r=24, arc_w=3.0, frame=56, frames=100)
KNOB_CENTRE_SRC = (623.5, 625.5)
CTRL_W = 70
TEXT_X = 72
VALUE_H = 24

VALUE_COLOUR = "fff4eee0"
VALUE_FONT = "Nexa"
VALUE_SIZE = 17.0


# ------------------------------------------------------------------------------------------------
# Drawing helpers
# ------------------------------------------------------------------------------------------------
def font(size, face=FONT_DEMI):
    return ImageFont.truetype(FONT_FILE, size, index=face)


def text_width(text, f, spacing):
    return sum(f.getlength(ch) for ch in text) + spacing * (len(text) - 1)


def draw_spaced(draw, xy, text, f, fill, spacing=2.0, anchor="mm"):
    """Letter-spaced text centred on xy ('mm'), left-aligned ('lm') or right-aligned ('rm')."""
    x, y = xy
    tw = text_width(text, f, spacing)
    if anchor == "mm":
        x -= tw / 2
    elif anchor == "rm":
        x -= tw
    for ch in text:
        draw.text((x, y), ch, font=f, fill=fill, anchor="lm")
        x += f.getlength(ch) + spacing
    return tw


def shadowed_text(im, xy, text, f, fill, spacing=2.0, anchor="mm", shadow=(4, 14, 16, 230), blur=1.8):
    """Pale lettering with a soft dark shadow under it, so it reads on the painted teal and the slats."""
    sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
    draw_spaced(ImageDraw.Draw(sh), (xy[0] + 1, xy[1] + 1.5), text, f, shadow, spacing, anchor)
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(blur)))
    return draw_spaced(ImageDraw.Draw(im), xy, text, f, fill, spacing, anchor)


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def clean_alpha(im):
    r, g, b, a = im.split()
    a = a.point(lambda v: 0 if v < 16 else (255 if v > 250 else v))
    return Image.merge("RGBA", (r, g, b, a))


def load(name):
    return clean_alpha(Image.open(os.path.join(HERE, name)).convert("RGBA"))


# ------------------------------------------------------------------------------------------------
# Knob film strips: rotated knob + value arc (unipolar from 7 o'clock, bipolar from 12 o'clock, selector none)
# ------------------------------------------------------------------------------------------------
def knob_strip(spec, colour, mode="uni"):
    src = load(spec["src"])
    cx, cy = KNOB_CENTRE_SRC
    c = spec["crop"]
    body = src.crop((int(cx - c), int(cy - c), int(cx + c), int(cy + c)))
    ss = 4
    knob_px = int(spec["knob"] * ss)
    body = body.resize((knob_px, knob_px), Image.LANCZOS)
    frame, n = spec["frame"], spec["frames"]
    strip = Image.new("RGBA", (frame, frame * n), (0, 0, 0, 0))
    for i in range(n):
        v = i / (n - 1)
        angle = -135.0 + 270.0 * v                       # degrees clockwise from 12 o'clock
        big = Image.new("RGBA", (frame * ss, frame * ss), (0, 0, 0, 0))
        m = frame * ss / 2
        r = spec["arc_r"] * ss
        box = (m - r, m - r, m + r, m + r)
        w = int(spec["arc_w"] * ss)
        if mode != "sel":
            ImageDraw.Draw(big).arc(box, -135 - 90, 135 - 90, fill=(0, 10, 12, 150), width=w)      # dark track
            a0, a1 = (-135.0, angle) if mode == "uni" else (min(0.0, angle), max(0.0, angle))
            if a1 - a0 > 0.5:
                glow = Image.new("RGBA", big.size, (0, 0, 0, 0))
                ImageDraw.Draw(glow).arc(box, a0 - 90, a1 - 90, fill=colour + (150,), width=w * 2)
                big = Image.alpha_composite(big, glow.filter(ImageFilter.GaussianBlur(2.5 * ss)))
                ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=colour + (255,), width=w)
            if mode == "bi":       # a small centre tick at 12 o'clock
                ImageDraw.Draw(big).line([m, m - r - w, m, m - r + w], fill=CREAM + (200,), width=max(1, ss))
        rot = body.rotate(-angle, resample=Image.BICUBIC)
        off = int(m - knob_px / 2)
        big.alpha_composite(rot, (off, off))
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


# ------------------------------------------------------------------------------------------------
# Pills (3-slice stretch so every width keeps round ends), with a caption
# ------------------------------------------------------------------------------------------------
PILL_BODY = {"pill_on.webp": (446, 207, 1553, 465), "pill_off.webp": (427, 201, 1568, 465)}
PILL_H, PILL_MARGIN = 28, 8
PILL_W = 58
PILL_ON_INK, PILL_OFF_INK = (214, 255, 250), (160, 176, 176)


def pill_base(name, width):
    src = load(name)
    x0, y0, x1, y1 = PILL_BODY[name]
    s = PILL_H / (y1 - y0)
    scaled = src.resize((round(src.width * s), round(src.height * s)), Image.LANCZOS)
    X0, Y0, X1, Y1 = x0 * s, y0 * s, x1 * s, y1 * s
    cap = (Y1 - Y0) / 2 + 4
    m = PILL_MARGIN
    top = round(Y0 - m)
    out = Image.new("RGBA", (width + 2 * m, PILL_H + 2 * m), (0, 0, 0, 0))
    hgt = out.height
    left = scaled.crop((round(X0 - m), top, round(X0 + cap), top + hgt))
    right = scaled.crop((round(X1 - cap), top, round(X1 + m), top + hgt))
    mid_src = scaled.crop((round((X0 + X1) / 2) - 2, top, round((X0 + X1) / 2) + 2, top + hgt))
    mid_w = out.width - left.width - right.width
    out.alpha_composite(left, (0, 0))
    if mid_w > 0:
        out.alpha_composite(mid_src.resize((mid_w, hgt), Image.BILINEAR), (left.width, 0))
    out.alpha_composite(right, (out.width - right.width, 0))
    return out


def pill(state, caption, width):
    im = pill_base("pill_on.webp" if state else "pill_off.webp", width)
    d = ImageDraw.Draw(im)
    colour = PILL_ON_INK if state else PILL_OFF_INK
    text, size, spacing = caption.upper(), 12, 1.4
    while size > 8 and text_width(text, font(size, FONT_DEMI), spacing) > width - 12:
        size -= 1
    draw_spaced(d, (im.width / 2, im.height / 2 + 1), text, font(size, FONT_DEMI), colour + (255,), spacing=spacing)
    return im


# ------------------------------------------------------------------------------------------------
# Layout
# ------------------------------------------------------------------------------------------------
def knob(name, label=None):
    i = P[name]
    if i in CHOICES:
        mode = "sel"
    elif i in DETENTS:
        mode = "selk"                                   # selector look, knob overlay (value text is live)
    else:
        mode = "bi" if i in BIPOLAR else "uni"
    return dict(kind="knob", param=i, name=(label or name).upper(), mode=mode)


def toggle(name, caption, label=None):
    """One pill for a two-way switch, lit for the second choice. A tap flips it."""
    return dict(kind="toggle", param=P[name], name=(label or name).upper(), caption=caption)


def page(name, columns, headings):
    """Four columns of up to four cells: Q-Link knob columns 1-4, left to right."""
    controls, qlinks, rects, shown = [], {}, [], []
    for b, cells in enumerate(columns):
        x = COL_X[b]
        used = [s for s, c in enumerate(cells) if c is not None]
        shown.append(bool(used))
        if used:
            n = max(used) + 1
            rects.append((x - 4, TOP_Y - 2, CELL_W + 8, n * CELL_H + 4))
        for s, ctl in enumerate(cells):
            if ctl is None:
                continue
            ctl = dict(ctl, rect=(x, TOP_Y + s * CELL_H, CELL_W, CELL_H))
            controls.append(ctl)
            qlinks[13 + b - 4 * s] = ctl["param"]            # column b+1, top (13) to bottom (1)
    return dict(name=name, controls=controls, qlinks=qlinks, rects=rects, shown=shown, headings=headings)


def slot(s):
    return ([knob("Engine " + s, "Engine"), knob("Mode " + s, "Mode"), knob("Tone " + s, "Tone"),
             knob("Feedback " + s, "Feedback")],
            [toggle("Sync " + s, "Sync", "Sync"), knob("Rate " + s, "Rate"), knob("Div " + s, "Div"),
             knob("Depth " + s, "Depth")])


PAGES = [
    page("MAIN",
         [[knob("Morph"), toggle("Routing", "Parallel"), knob("Speed"), knob("Intensity")],
          [knob("Spread"), toggle("Stereo", "Sides"), knob("Width"), knob("Cross FB")],
          [knob("Tentacles"), knob("Vintage"), knob("Duck"), knob("Tilt")],
          [knob("Mix"), None, None, knob("Output")]],
         ["MORPH", "STEREO", "CHARACTER", "LEVEL"]),
    page("SLOTS", list(slot("A")) + list(slot("B")), ["SLOT A", "MOTION A", "SLOT B", "MOTION B"]),
    page("PULSE",
         [[knob("Pulse"), knob("Pulse Shape", "Shape"), knob("Pulse Div", "Div"), None],
          [knob("Follow"), knob("Follow Tgt", "Target"), None, None],
          [None, None, None, None],
          [None, None, None, None]],
         ["PULSE", "FOLLOW", "", ""]),
]
TAB_NAMES = [p["name"] for p in PAGES]


# ------------------------------------------------------------------------------------------------
# Background
# ------------------------------------------------------------------------------------------------
def base_plate():
    src = Image.open(os.path.join(HERE, "panel-src.webp")).convert("RGB")
    return src.resize((W, H), Image.LANCZOS).convert("RGBA")


def knob_centre(rect):
    x, y, w, h = rect
    return x + CTRL_W / 2, y + h / 2


def draw_background(pg):
    im = base_plate()

    # A soft dark wash under the whole control area first, so the scrims sit in calm water rather than on bright
    # tentacle edges (feathered, so it reads as deeper water, not a box).
    if pg["rects"]:
        x0 = min(r[0] for r in pg["rects"]) - 14
        x1 = max(r[0] + r[2] for r in pg["rects"]) + 14
        y0, y1 = HEAD_Y - 16, max(r[1] + r[3] for r in pg["rects"]) + 12
        wash = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        ImageDraw.Draw(wash).rounded_rectangle([x0, y0, x1, y1], radius=26, fill=(2, 10, 24, 110))
        im = Image.alpha_composite(im, wash.filter(ImageFilter.GaussianBlur(14)))

    def paint(d, sc):
        # A darkened scrim behind each column (it is also where the Q-Link focus rectangle lands).
        for (x, y, w, h) in pg["rects"]:
            d.rounded_rectangle([x * sc, y * sc, (x + w) * sc, (y + h) * sc], radius=14 * sc, fill=(3, 12, 26, 200))
            d.rounded_rectangle([(x + 1) * sc, (y + 1.5) * sc, (x + w + 1) * sc, (y + h + 1.5) * sc], radius=14 * sc,
                                outline=TEAL + (70,), width=int(1.2 * sc))
            d.rounded_rectangle([x * sc, y * sc, (x + w) * sc, (y + h) * sc], radius=14 * sc,
                                outline=(0, 4, 10, 180), width=int(1.2 * sc))
        for ctl in pg["controls"]:
            if ctl["kind"] == "knob" and ctl["mode"] in ("sel", "selk"):
                cx, cy = knob_centre(ctl["rect"])
                n = detents(ctl["param"])
                r = 2.0 if n <= 8 else (1.6 if n <= 13 else 1.3)
                for k in range(n):
                    a = math.radians(-135 + 270 * k / (n - 1))
                    px, py = cx + 25.5 * math.sin(a), cy - 25.5 * math.cos(a)
                    d.ellipse([(px - r) * sc, (py - r) * sc, (px + r) * sc, (py + r) * sc], fill=TEAL + (230,))
    im = Image.alpha_composite(im, supersampled((W, H), 3, paint))

    # Column headings, in the style of the tagline's "- MODULATION SUITE -".
    for b, text in enumerate(pg["headings"]):
        if not text or not pg["shown"][b]:
            continue
        cx = COL_X[b] + CELL_W / 2
        f = font(13, FONT_DEMI)
        tw = text_width(text, f, 3.6)
        shadowed_text(im, (cx, HEAD_Y), text, f, TEAL + (250,), spacing=3.6, shadow=(2, 8, 20, 240), blur=2.2)
        d = ImageDraw.Draw(im)
        for sgn in (-1, 1):
            x0 = cx + sgn * (tw / 2 + 8)
            d.line([x0, HEAD_Y, x0 + sgn * 14, HEAD_Y], fill=TEAL + (190,), width=1)

    for ctl in pg["controls"]:
        x, y, w, h = ctl["rect"]
        size = 14
        while size > 10 and text_width(ctl["name"], font(size, FONT_DEMI), 1.6) > w - TEXT_X - 4:
            size -= 1
        shadowed_text(im, (x + TEXT_X, y + h / 2 - 12), ctl["name"], font(size, FONT_DEMI), CREAM + (255,),
                      spacing=1.6, anchor="lm", shadow=(2, 8, 20, 230))
    return im.convert("RGB")


# ------------------------------------------------------------------------------------------------
# TUI.json
# ------------------------------------------------------------------------------------------------
def label_data(label_type, colour, height, justification, text=None, font_name=VALUE_FONT, style="Regular"):
    pairs = [("version", 1),
             ("textStyle", obj(("version", 1),
                               ("font", obj(("version", 1), ("name", font_name), ("style", style), ("height", float(height)))),
                               ("colour", colour), ("justification", justification), ("case", "Original"))),
             ("type", label_type), ("handleName", "Data")]
    if text is not None:
        pairs.append(("text", text))
    return Obj(pairs)


def focus_child(w, h):
    return G.entry("focus", "Focus", G.focus_data(FOCUS), "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def value_child(w, h):
    return G.entry("value", "Label", label_data("Value", VALUE_COLOUR, VALUE_SIZE, "left verticallyCentred"),
                   "%d %d %d %d" % (TEXT_X, h // 2 - 1, w - TEXT_X - 4, VALUE_H), "No", "Show", "Always")


def knob_component(spec, strip_file, overlay, w, h):
    """A cell: the knob on the left, its value under the printed name to the right."""
    f = spec["frame"]
    children = [focus_child(w, h),
                G.entry("knob", "Knob", G.knob_filmstrip_data(strip_file, spec["frames"]),
                        "%d %d %d %d" % ((CTRL_W - f) // 2, (h - f) // 2, f, f), "No", "Show", "Always"),
                value_child(w, h)]
    return G.component_definition(G.control_actions(overlay), children, "00000000")


def toggle_component(on_file, off_file, w, h):
    pw, ph = PILL_W + 2 * PILL_MARGIN, PILL_H + 2 * PILL_MARGIN
    px, py = (CTRL_W - pw) // 2, (h - ph) // 2
    children = [focus_child(w, h),
                G.entry("pill", "Button", G.button_data(on_file, off_file, 1, 2), "%d %d %d %d" % (px, py, pw, ph),
                        "No", "Show", "Always"),
                value_child(w, h)]
    return G.component_definition(G.control_actions("menu overlay", double_click=False), children, "00000000"), (px, py)


def check_params():
    """Refuse to render a skin that binds to the wrong parameters."""
    path = os.path.join(PROJECT, "build", "params.json")
    if not os.path.exists(path):
        print("note: build/params.json not found; parameter table not checked (run tools/build.py once)")
        return
    with open(path, encoding="utf-8") as f:
        params = json.load(f)["params"]
    errors = []
    if len(params) != len(NAMES):
        errors.append("plugin has %d parameters, the skin expects %d" % (len(params), len(NAMES)))
    for i, n in enumerate(NAMES):
        if i < len(params) and params[i]["name"] != n:
            errors.append("parameter %d is %r in the plugin, %r in the skin" % (i, params[i]["name"], n))
    for idx, n in DETENTS.items():
        kind = params[idx].get("kind") if idx < len(params) else None
        if kind not in ("int", "choice"):
            errors.append("parameter %d (%s) should be a stepped integer, the plugin reports %s" % (idx, NAMES[idx], kind))
    for idx, choices in CHOICES.items():
        got = params[idx].get("choices") if idx < len(params) else None
        if got != choices:
            errors.append("parameter %d (%s): choices %s, skin has %s" % (idx, NAMES[idx], got, choices))
    if errors:
        sys.exit("make_skin.py: parameter table out of date:\n  " + "\n  ".join(errors))


def build():
    check_params()
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        os.remove(os.path.join(OUT, f))
    images = {}

    def save(name, im):
        im.save(os.path.join(OUT, name), optimize=True)
        images[name] = im
        return name

    strips = {"uni": save("knob_teal.png", knob_strip(KNOB, TEAL, "uni")),
              "bi": save("knob_copper.png", knob_strip(KNOB, COPPER, "bi")),
              "sel": save("knob_selector.png", knob_strip(KNOB, TEAL, "sel"))}
    strips["selk"] = strips["sel"]

    defs = [("knob overlay", G.overlay_component("KnobOverlay", G.knob_overlay_data(False), "ff111111")),
            ("bipolar overlay", G.overlay_component("KnobOverlay", G.knob_overlay_data(True), "ff111111")),
            ("menu overlay", G.overlay_component("MenuOverlay", G.menu_overlay_data(), "ff111111"))]
    defs.append(("knob", knob_component(KNOB, strips["uni"], "knob overlay", CELL_W, CELL_H)))
    defs.append(("bipolar", knob_component(KNOB, strips["bi"], "bipolar overlay", CELL_W, CELL_H)))
    defs.append(("selector", knob_component(KNOB, strips["sel"], "menu overlay", CELL_W, CELL_H)))
    defs.append(("stepped", knob_component(KNOB, strips["sel"], "knob overlay", CELL_W, CELL_H)))
    kind_name = {"uni": "knob", "bi": "bipolar", "sel": "selector", "selk": "stepped"}

    toggles_done = set()
    tabs, qlink_entries, previews = [], [], []
    for ti, pg in enumerate(PAGES):
        bg_file = "bg_%s.jpg" % pg["name"].lower()
        bg = draw_background(pg)
        bg.save(os.path.join(OUT, bg_file), quality=92)
        children = [G.entry("background", "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"),
                                                           ("image", bg_file)), "0 0 %d %d" % (W, H), "No", "Show", "Always")]
        previews.append((ti, "bg", bg.convert("RGBA")))
        for ci, ctl in enumerate(pg["controls"]):
            handle = "Parameter %d" % ctl["param"]
            if ctl["param"] in MOMENTARY:
                handle = "ResetOnGestureEnd/" + handle
            x, y, w, h = ctl["rect"]
            if ctl["kind"] == "knob":
                children.append(G.entry("ctl %d" % ci, kind_name[ctl["mode"]], obj(("version", 1), ("handleName", "Data")),
                                        "%d %d %d %d" % (x, y, w, h), "Yes", "Hide", "Always", remap=[("Data", handle)]))
                previews.append((ti, "knob", (ctl, strips[ctl["mode"]])))
            else:
                slug = ctl["caption"].lower()
                on, off = "pill_on_%s.png" % slug, "pill_off_%s.png" % slug
                comp_name = "toggle %s" % slug
                comp, (px, py) = toggle_component(on, off, w, h)
                if slug not in toggles_done:
                    save(on, pill(True, ctl["caption"], PILL_W))
                    save(off, pill(False, ctl["caption"], PILL_W))
                    defs.append((comp_name, comp))
                    toggles_done.add(slug)
                children.append(G.entry("ctl %d" % ci, comp_name, obj(("version", 1), ("handleName", "Data")),
                                        "%d %d %d %d" % (x, y, w, h), "Yes", "Hide", "Always", remap=[("Data", handle)]))
                previews.append((ti, "toggle", (ctl, (x + px, y + py), on, off)))

        rects = ["%d %d %d %d" % r for r in pg["rects"]]
        tabs.append(obj(("version", 1), ("tabName", pg["name"]), ("fnKeyIndex", ti), ("fnKeySubIndex", 0),
                        ("componentDefinition", G.component_definition([], children, "ff000000")),
                        ("qlinkBoundsData", rects)))
        qlink_entries.append(obj(("Tab", ti + 1), ("SubTab", 1), ("Bank Direction", "Column"),
                                 ("Q-Links", Obj(("Q-Link %d" % q, pg["qlinks"].get(q, -1)) for q in range(1, 17)))))

    replacements = [obj(("key", "Parameter %d" % k), ("value", v)) for k, v in sorted(CHOICES.items())]
    tui = obj(("pageData", obj(
        ("version", 1),
        ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                     ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
        ("replacementStrings", replacements),
        ("info", obj(("version", 1), ("type", "CompleteDescription"))),
        ("tabs", tabs))))
    # Program-mode Q-Links: the sixteen controls you reach for most.
    favourites = ["Morph", "Speed", "Intensity", "Mix", "Engine A", "Rate A", "Depth A", "Feedback A",
                  "Engine B", "Rate B", "Depth B", "Feedback B", "Spread", "Tentacles", "Pulse", "Output"]
    program = Obj(("Q-Link %d" % (q + 1), P[n]) for q, n in enumerate(favourites))
    qlinks_json = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
                      ("Screen Mode Q-Links", obj(("version", 4), ("map", qlink_entries))),
                      ("Program Mode Q-Links", program))
    with open(os.path.join(OUT, "TUI.json"), "w", encoding="utf-8") as f:
        f.write(G.dump_json(tui) + "\n")
    with open(os.path.join(OUT, "Q-Links.json"), "w", encoding="utf-8") as f:
        f.write(G.dump_json(qlinks_json) + "\n")
    make_previews(previews, images)


# ------------------------------------------------------------------------------------------------
# Preview (approximate: Avenir Next stands in for the MPC's Nexa). Values come from build/params.json.
# ------------------------------------------------------------------------------------------------
def preview_values():
    path = os.path.join(PROJECT, "build", "params.json")
    vals = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            for p in json.load(f).get("params", []):
                text = p["display"] + ((" " + p["label"]) if p["label"] else "")
                vals[p["index"]] = (p["default"], text)
    return vals


def make_previews(previews, images):
    vals = preview_values()
    pages = {ti: data for ti, kind, data in previews if kind == "bg"}
    ink = tuple(int(VALUE_COLOUR[i:i + 2], 16) for i in (2, 4, 6))
    for ti, kind, data in previews:
        if kind == "bg":
            continue
        im = pages[ti]
        d = ImageDraw.Draw(im)
        if kind == "knob":
            ctl, strip_name = data
            x, y, w, h = ctl["rect"]
            v, text = vals.get(ctl["param"], (0.5, ""))
            f = KNOB["frame"]
            fi = round(v * (KNOB["frames"] - 1))
            im.alpha_composite(images[strip_name].crop((0, fi * f, f, (fi + 1) * f)), (x + (CTRL_W - f) // 2, y + (h - f) // 2))
        else:
            ctl, (px, py), on, off = data
            x, y, w, h = ctl["rect"]
            v, text = vals.get(ctl["param"], (0, ""))
            im.alpha_composite(images[on if v >= 0.5 else off], (px, py))
        d.text((x + TEXT_X, y + h // 2 - 1 + VALUE_H / 2), text, font=font(17, FONT_MEDIUM), fill=ink, anchor="lm")
    for ti, im in pages.items():
        full = Image.new("RGBA", (1280, 800), (24, 24, 26, 255))
        full.alpha_composite(im, (0, 110))
        fd = ImageDraw.Draw(full)
        fd.text((24, 55), "MPC header (drawn by the MPC)", font=font(18, FONT_MEDIUM), fill=(120, 120, 120), anchor="lm")
        step = 1280 / len(TAB_NAMES)
        for k, nm in enumerate(TAB_NAMES):
            fd.text((step * (k + 0.5), 770), nm, font=font(18, FONT_DEMI),
                    fill=(255, 255, 255) if k == ti else (140, 140, 140), anchor="mm")
        os.makedirs(PREVIEW_DIR, exist_ok=True)
        full.convert("RGB").save(os.path.join(PREVIEW_DIR, "skin-preview-%d.png" % (ti + 1)))


if __name__ == "__main__":
    build()
    total = sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT))
    print("wrote %s (%d files, %.1f MB)" % (OUT, len(os.listdir(OUT)), total / 1e6))
