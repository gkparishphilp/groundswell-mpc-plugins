#!/usr/bin/env python3
"""Build Reef's skin (plugins/Reef/skins/) from the artwork in this folder.

    python3 plugins/Reef/art/make_skin.py      # writes skins/ and build/skin-preview-*.png

Render BEFORE tools/build.py: the build copies skins/ as it finds it and does not re-render.

See grovr's DESIGN-mpc-skins.md, S5. This is the first Groundswell skin authored because
a BROWSER wanted one rather than because the MPC did, which is why its layout is written
down in a design document instead of only here.

Source art:
    plate-src.webp          the user's plate: the Reef / 24-ENGINE MACRO OSCILLATOR title, a
                            bioluminescent coral head with waveform ribbons either side, dark
                            water down both edges and a dark seabed along the bottom (1790x878,
                            the 1280:628 aspect, so it scales straight onto the MPC's tab area)
    knob_small.webp         black fluted knob with skirt, pointer at 12 o'clock (shared with the
                            other Groundswell skins)
    pill_on/off.webp        button pill (shared likewise)

Layout: THREE banks a page, not Cuttlefish's four. A column of four in the dark water left, a
column of four right, and ONE row of four on the seabed -- because Reef has 35 parameters where
Cuttlefish has 88, and because this plate has one calm seabed band rather than two. The coral
head, the title and the ribbons stay clear.

    MAIN    left ENGINE (Engine, Harmonics, Timbre, Morph)   right GATE (Decay, LPG Colour, Hold)
            row VOICE & OUT (Voices, Glide, Level, Pan)
    MOTION  left MOD ENV (Attack, Decay, Sustain, Release)   right LFO 1   row LFO 2
    MOD     left SOURCE 1-4   right DESTINATION 1-4   row AMOUNT 1-4

Mode leads each LFO bank because it decides whether Rate or Div is the live parameter. The one
empty cell is in GATE and stays empty: the low-pass gate has three controls, and padding the
bank would put a stranger in a group whose heading is a claim about what is in it.

Q-Links (bank direction Column): knob column 1 = the left column top to bottom, column 2 = the
right column, column 3 = the seabed row. Column 4 is unbound on every page. Choice parameters
are rotary selectors (detent dots; the value text names the choice); signed parameters have
violet arcs that grow from 12 o'clock. The skin binds to parameter indices, so regenerate it
whenever the parameter list changes (the script checks its table against build/params.json).
Drawing machinery adapted from Cuttlefish's generator (deliberately not a shared import: a
plugin's artwork should not break because a sibling's did).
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
PALE = (214, 242, 240)                 # the title's glow: names, headings
TEAL = (53, 201, 192)                  # Reef's own declared accent #35c9c0: unipolar arcs, detents
VIOLET = (190, 146, 255)               # the coral's violet: signed (bipolar) arcs
FOCUS = "ff35c9c0"
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"   # build-time only: baked into the PNGs
FONT_DEMI, FONT_MEDIUM, FONT_REGULAR = 2, 5, 7        # face indices in Avenir Next.ttc

# Parameter names in index order (must match src/Reef.cpp; checked against build/params.json).
# ⚠️ "Level" is index 0 because the host nudges parameter 0 on every load and it has to be
# harmless -- that is why the output level, of all things, leads the list (SDK hard rule).
NAMES = ["Level", "Engine", "Harmonics", "Timbre", "Morph", "Decay", "LPG Colour",
         "Voices", "Glide", "Pan", "Hold",
         "LFO1 Shape", "LFO1 Rate", "LFO1 Div", "LFO1 Mode",
         "LFO2 Shape", "LFO2 Rate", "LFO2 Div", "LFO2 Mode",
         "M Attack", "M Decay", "M Sustain", "M Release"]
for _k in range(1, 5):
    NAMES += ["Src %d" % _k, "Dst %d" % _k, "Amt %d" % _k]
P = {n: i for i, n in enumerate(NAMES)}

# Plaits' own engine order. The names are the only surviving record of what a saved
# `model: 7` meant in grovr's deleted macro track -- see grovr's DESIGN-mpc-reef.md, R5.
ENGINES = ["VA + VCF", "Phase Dist", "6-op FM A", "6-op FM B", "6-op FM C", "Terrain",
           "Str Machine", "Chiptune", "Virt Analog", "Wavefold", "2-op FM", "Granular",
           "Additive", "Wavetable", "Chords", "Speech", "Swarm", "Noise", "Particle",
           "String", "Modal", "Bass Drum", "Snare", "Hi-Hat"]
SHAPES = ["Sine", "Triangle", "Saw", "Square", "S&H"]
LDIVS = ["4 bars", "2 bars", "1 bar", "1/2.", "1/2", "1/4.", "1/4", "1/8.", "1/8", "1/16.",
         "1/16", "1/32"]
LMODES = ["Free", "Retrig", "Sync", "Sync Rtg"]
SRCS = ["Off", "LFO 1", "LFO 2", "Env", "Velocity", "Key", "Random", "Mod Wheel", "Aftertouch"]
DSTS = ["Off", "Harmonics", "Timbre", "Morph", "Pitch", "Level", "Engine", "Decay",
        "LPG Colour", "Pan"]
CHOICES = {P["Engine"]: ENGINES,
           P["LFO1 Shape"]: SHAPES, P["LFO1 Div"]: LDIVS, P["LFO1 Mode"]: LMODES,
           P["LFO2 Shape"]: SHAPES, P["LFO2 Div"]: LDIVS, P["LFO2 Mode"]: LMODES}
for _k in range(1, 5):
    CHOICES[P["Src %d" % _k]] = SRCS
    CHOICES[P["Dst %d" % _k]] = DSTS
DETENTS = {P["Voices"]: 8}                 # integer parameters drawn as selectors
BIPOLAR = {P[n] for n in ["Pan", "Amt 1", "Amt 2", "Amt 3", "Amt 4"]}


# Where the banks go on the 1280x628 picture: (x, y, cell width, cell height, direction).
# Measured against the plate: its dark columns run y 154-613 and its calm seabed band
# y 640-861 in plate pixels, which are these boxes once 1790x878 is scaled to 1280x628.
COL_L = (16, 110, 226, 82, "col")      # dark water left of the coral head
COL_R = (1040, 110, 226, 82, "col")    # dark water right of it
ROW = (128, 498, 256, 80, "row")       # the seabed. ONE row, centred in the band -- the
                                       # second one Cuttlefish has is a fact about Cuttlefish
                                       # having sixteen controls to place, not about the art.
HEAD_Y = 94                            # column headings
ROW_HEAD_X = 120                       # row headings, right-aligned left of each row

# Inside a cell: the knob (or pill) in a 76 px wide area on the left, the name and value to its right.
KNOB = dict(src="knob_small.webp", crop=300, knob=42, arc_r=25, arc_w=3.2, frame=58, frames=100)
KNOB_CENTRE_SRC = (623.5, 625.5)
CTRL_W = 76
TEXT_X = 80
VALUE_H = 24

VALUE_COLOUR = "ffd6f2f0"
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


def shadowed_text(im, xy, text, f, fill, spacing=2.0, anchor="mm", shadow=(0, 6, 12, 220), blur=1.8):
    """Pale lettering with a soft dark shadow under it, so it reads on the bright water and caustics."""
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
            ImageDraw.Draw(big).arc(box, -135 - 90, 135 - 90, fill=(0, 8, 14, 140), width=w)      # dark track
            a0, a1 = (-135.0, angle) if mode == "uni" else (min(0.0, angle), max(0.0, angle))
            if a1 - a0 > 0.5:
                glow = Image.new("RGBA", big.size, (0, 0, 0, 0))
                ImageDraw.Draw(glow).arc(box, a0 - 90, a1 - 90, fill=colour + (150,), width=w * 2)
                big = Image.alpha_composite(big, glow.filter(ImageFilter.GaussianBlur(2.5 * ss)))
                ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=colour + (255,), width=w)
            if mode == "bi":       # a small centre tick at 12 o'clock
                ImageDraw.Draw(big).line([m, m - r - w, m, m - r + w], fill=PALE + (200,), width=max(1, ss))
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
PILL_ON_INK, PILL_OFF_INK = (214, 255, 250), (150, 170, 176)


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
    mode = "sel" if (i in CHOICES or i in DETENTS) else ("bi" if i in BIPOLAR else "uni")
    return dict(kind="knob", param=i, name=(label or name).upper(), mode=mode)


def toggle(name, caption, label=None):
    """One pill for a two-way switch, lit for the second choice. A lone button toggles."""
    return dict(kind="toggle", param=P[name], name=(label or name).upper(), caption=caption)


def cell_rect(bank, s):
    x, y, w, h, direction = bank
    return (x, y + s * h, w, h) if direction == "col" else (x + s * w, y, w, h)


def page(name, left, right, row, headings):
    """Three banks: left column (Q-Link column 1), right column (2), seabed row (3).

    Column 4 is left unbound. Three banks is the shape of this plugin, not a gap."""
    controls, qlinks, rects = [], {}, []
    for b, (bank, cells) in enumerate(((COL_L, left), (COL_R, right), (ROW, row))):
        x, y, w, h, direction = bank
        used = [s for s, c in enumerate(cells) if c is not None]
        n = (max(used) + 1) if used else 4
        # ⚠️ THE RECESS IS AS BIG AS THE CELLS IT HOLDS, in both directions. Cuttlefish
        # drew every column at the full four because every one of its columns is full;
        # GATE has three controls, and the fourth cell of empty card under HOLD reads as
        # a knob that failed to draw rather than as a bank that has three of them.
        if direction == "col":
            rects.append((x - 4, y - 2, w + 8, n * h + 4))
        else:
            rects.append((x - 4, y - 2, n * w + 8, h + 4))
        for s, ctl in enumerate(cells):
            if ctl is None:
                continue
            ctl = dict(ctl, rect=cell_rect(bank, s), bank=b, slot=s)
            controls.append(ctl)
            qlinks[13 + b - 4 * s] = ctl["param"]            # column b+1, top (13) to bottom (1)
    shown = [bool(c) and any(x is not None for x in c) for c in (left, right, row)]
    return dict(name=name, controls=controls, qlinks=qlinks, rects=rects, shown=shown, headings=headings)


PAGES = [
    page("MAIN",
         [knob("Engine"), knob("Harmonics"), knob("Timbre"), knob("Morph")],
         [knob("Decay"), knob("LPG Colour", "Colour"), toggle("Hold", "On"), None],
         [knob("Voices"), knob("Glide"), knob("Level"), knob("Pan")],
         ["ENGINE", "GATE", "VOICE & OUT"]),
    page("MOTION",
         [knob("M Attack", "Attack"), knob("M Decay", "Decay"), knob("M Sustain", "Sustain"),
          knob("M Release", "Release")],
         [knob("LFO1 Mode", "Mode"), knob("LFO1 Shape", "Shape"), knob("LFO1 Rate", "Rate"),
          knob("LFO1 Div", "Division")],
         [knob("LFO2 Mode", "Mode"), knob("LFO2 Shape", "Shape"), knob("LFO2 Rate", "Rate"),
          knob("LFO2 Div", "Division")],
         ["MOD ENV", "LFO 1", "LFO 2"]),
    page("MOD",
         [knob("Src %d" % k, "Source %d" % k) for k in range(1, 5)],
         [knob("Dst %d" % k, "Dest %d" % k) for k in range(1, 5)],
         [knob("Amt %d" % k, "Amount %d" % k) for k in range(1, 5)],
         ["SOURCE", "DESTINATION", "AMOUNT"]),
]
TAB_NAMES = [p["name"] for p in PAGES]


# ------------------------------------------------------------------------------------------------
# Background
# ------------------------------------------------------------------------------------------------
def base_plate():
    src = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")
    return src.resize((W, H), Image.LANCZOS).convert("RGBA")


def knob_centre(rect):
    x, y, w, h = rect
    return x + CTRL_W / 2, y + h / 2


def draw_background(pg):
    im = base_plate()

    def paint(d, sc):
        # A darkened recess behind each bank (it is also where the Q-Link focus rectangle lands).
        for (x, y, w, h), shown in zip(pg["rects"], pg["shown"]):
            if not shown:
                continue
            d.rounded_rectangle([x * sc, y * sc, (x + w) * sc, (y + h) * sc], radius=14 * sc, fill=(0, 8, 14, 150))
            d.rounded_rectangle([(x + 1) * sc, (y + 1.5) * sc, (x + w + 1) * sc, (y + h + 1.5) * sc], radius=14 * sc,
                                outline=TEAL + (60,), width=int(1.2 * sc))
            d.rounded_rectangle([x * sc, y * sc, (x + w) * sc, (y + h) * sc], radius=14 * sc,
                                outline=(0, 4, 8, 170), width=int(1.2 * sc))
        for ctl in pg["controls"]:
            if ctl["kind"] == "knob" and ctl["mode"] == "sel":
                # detent dots round a selector, one per choice
                cx, cy = knob_centre(ctl["rect"])
                n = len(CHOICES[ctl["param"]]) if ctl["param"] in CHOICES else DETENTS[ctl["param"]]
                r = 2.1 if n <= 8 else 1.7
                for k in range(n):
                    a = math.radians(-135 + 270 * k / (n - 1))
                    px, py = cx + 26.5 * math.sin(a), cy - 26.5 * math.cos(a)
                    d.ellipse([(px - r) * sc, (py - r) * sc, (px + r) * sc, (py + r) * sc], fill=TEAL + (225,))
    im = Image.alpha_composite(im, supersampled((W, H), 3, paint))

    # Column headings above the columns, in the style of the title's "— 24-ENGINE MACRO OSCILLATOR —".
    for bank, text in zip((COL_L, COL_R), pg["headings"][:2]):
        x, y, w, h, _ = bank
        cx = x + w / 2
        f = font(14, FONT_DEMI)
        tw = text_width(text, f, 4.0)
        shadowed_text(im, (cx, HEAD_Y), text, f, PALE + (250,), spacing=4.0)
        d = ImageDraw.Draw(im)
        for sgn in (-1, 1):
            x0 = cx + sgn * (tw / 2 + 10)
            d.line([x0, HEAD_Y, x0 + sgn * 18, HEAD_Y], fill=PALE + (190,), width=1)
    # Row heading at the far left of the seabed row.
    for bank, text, shown in zip((ROW,), pg["headings"][2:], pg["shown"][2:]):
        if not shown or not text:
            continue
        x, y, w, h, _ = bank
        size = 13
        while size > 9 and text_width(text, font(size, FONT_DEMI), 2.5) > ROW_HEAD_X - 22:
            size -= 1
        shadowed_text(im, (ROW_HEAD_X - 10, y + h / 2), text, font(size, FONT_DEMI), PALE + (250,), spacing=2.5, anchor="rm")

    for ctl in pg["controls"]:
        x, y, w, h = ctl["rect"]
        size = 14
        while size > 10 and text_width(ctl["name"], font(size, FONT_DEMI), 1.8) > w - TEXT_X - 6:
            size -= 1
        shadowed_text(im, (x + TEXT_X, y + h / 2 - 12), ctl["name"], font(size, FONT_DEMI), PALE + (255,),
                      spacing=1.8, anchor="lm")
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
    for idx, choices in CHOICES.items():
        got = params[idx].get("choices") if idx < len(params) else None
        if got != choices:
            errors.append("parameter %d (%s): choices %s, skin has %s" % (idx, NAMES[idx], got, choices))
    for idx, n in DETENTS.items():
        p = params[idx]
        if p.get("kind") not in ("int", "choice") or (p.get("kind") == "choice" and len(p.get("choices", [])) != n):
            errors.append("parameter %d (%s) should be an integer for its %d detents" % (idx, NAMES[idx], n))
    # ⚠️ AND THAT EVERY PARAMETER IS ON A PAGE, EXACTLY ONCE. The table above checks
    # that the skin's NAMES agree with the plugin; this checks that PAGES agrees with NAMES,
    # which is the half a rendered picture cannot answer -- a dropped control leaves a gap
    # that reads as a deliberately empty cell, and a duplicated one looks entirely normal on
    # both pages. Ported from Manta's generator (DESIGN-mpc-skins.md, S6).
    placed = {}
    for pg in PAGES:
        for c in pg["controls"]:
            placed[c["param"]] = placed.get(c["param"], 0) + 1
    for i, n in enumerate(NAMES):
        if placed.get(i, 0) != 1:
            errors.append("%r (parameter %d) is on %d cells, not 1" % (n, i, placed.get(i, 0)))
    if errors:
        sys.exit("make_skin.py: parameter table out of date:\n  " + "\n  ".join(errors))


def check_ui_json():
    """⚠️ THE TWO CONSUMERS MUST AGREE, and this is where they are made to.

    `ui.json` feeds the MPC's GENERIC panel (and grovr's, through `tools/mpc/ui_data.h`)
    and this script feeds the SKIN. Both are written from the layout in grovr's
    DESIGN-mpc-skins.md S5, and the only moment they are guaranteed to agree is the
    sitting they are written in -- that document's oldest warning is Undertow's two files
    drifting years apart with nobody noticing until a panel was wrong. Ported from Manta
    (S6), which is where this check was first written.

    ⚠️ REEF GROUPS BY ROWS, NOT COLUMNS, and that is the whole reason this is not a
    copy of Manta's. `ui.json`'s `qlinkGroups` says whether a Q-Link group of four is a
    column of the 4x4 grid (controls n, n+4, n+8, n+12) or a row (four consecutive). It
    DEFAULTS TO COLUMNS, and Reef's pages are laid out as rows of four -- ENGINE across
    the top, GATE under it, VOICE & OUT under that -- each of which is one of this skin's
    banks. Porting the check is what found that: Reef shipped without the key, so the MPC
    was being told to draw its focus rectangle round a column of Engine / Decay / Voices,
    three controls from three different sections."""
    path = os.path.join(PROJECT, "ui.json")
    if not os.path.exists(path):
        print("note: ui.json not found; the generic panel was not cross-checked")
        return
    with open(path, encoding="utf-8") as f:
        ui = json.load(f)
    errors = []
    if ui.get("qlinkGroups") != "rows":
        errors.append("ui.json groups Q-Links by %r; this layout is rows of four"
                      % ui.get("qlinkGroups", "columns (the default, unstated)"))
    ours, theirs = [p["name"] for p in PAGES], [p["name"] for p in ui["pages"]]
    if ours != theirs:
        errors.append("pages differ: skin %s, ui.json %s" % (ours, theirs))
    else:
        for pg, up in zip(PAGES, ui["pages"]):
            cells = up["controls"]
            bi = set()
            for c in cells:
                if not isinstance(c, str) and c.get("polarity") == "bipolar":
                    bi.add(P[c["param"]])
            for b in range(3):
                mine = [None] * 4
                for c in pg["controls"]:
                    if c["bank"] == b:
                        mine[c["slot"]] = NAMES[c["param"]]
                yours = [None if isinstance(c, str) else c["param"]
                         for c in cells[4 * b:4 * b + 4]]
                while len(yours) < 4:
                    yours.append(None)
                if mine != yours:
                    errors.append("%s bank %d (%s): skin %s, ui.json %s"
                                  % (pg["name"], b + 1, pg["headings"][b], mine, yours))
            for c in pg["controls"]:
                want, got = c["param"] in BIPOLAR, c["param"] in bi
                if want != got:
                    errors.append("%s: %r is signed in %s and not in %s"
                                  % (pg["name"], NAMES[c["param"]],
                                     "the skin" if want else "ui.json",
                                     "ui.json" if want else "the skin"))
    if errors:
        sys.exit("make_skin.py: the skin and ui.json disagree:\n  " + "\n  ".join(errors))


def build():
    check_params()
    check_ui_json()
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        os.remove(os.path.join(OUT, f))
    images = {}

    def save(name, im):
        im.save(os.path.join(OUT, name), optimize=True)
        images[name] = im
        return name

    strips = {"uni": save("knob_teal.png", knob_strip(KNOB, TEAL, "uni")),
              "bi": save("knob_violet.png", knob_strip(KNOB, VIOLET, "bi")),
              "sel": save("knob_selector.png", knob_strip(KNOB, TEAL, "sel"))}

    defs = [("knob overlay", G.overlay_component("KnobOverlay", G.knob_overlay_data(False), "ff111111")),
            ("bipolar overlay", G.overlay_component("KnobOverlay", G.knob_overlay_data(True), "ff111111")),
            ("menu overlay", G.overlay_component("MenuOverlay", G.menu_overlay_data(), "ff111111"))]
    sizes = sorted({(c["rect"][2], c["rect"][3]) for pg in PAGES for c in pg["controls"]})
    for (w, h) in sizes:
        defs.append(("knob %dx%d" % (w, h), knob_component(KNOB, strips["uni"], "knob overlay", w, h)))
        defs.append(("bipolar %dx%d" % (w, h), knob_component(KNOB, strips["bi"], "bipolar overlay", w, h)))
        defs.append(("selector %dx%d" % (w, h), knob_component(KNOB, strips["sel"], "menu overlay", w, h)))

    toggles_done = set()
    tabs, qlink_entries, previews = [], [], []
    kind_name = {"uni": "knob", "bi": "bipolar", "sel": "selector"}
    for ti, pg in enumerate(PAGES):
        bg_file = "bg_%s.jpg" % pg["name"].lower().replace("/", "_")
        bg = draw_background(pg)
        bg.save(os.path.join(OUT, bg_file), quality=92)
        children = [G.entry("background", "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"),
                                                           ("image", bg_file)), "0 0 %d %d" % (W, H), "No", "Show", "Always")]
        previews.append((ti, "bg", bg.convert("RGBA")))
        for ci, ctl in enumerate(pg["controls"]):
            handle = "Parameter %d" % ctl["param"]
            x, y, w, h = ctl["rect"]
            if ctl["kind"] == "knob":
                key = "%s %dx%d" % (kind_name[ctl["mode"]], w, h)
                children.append(G.entry("ctl %d" % ci, key, obj(("version", 1), ("handleName", "Data")),
                                        "%d %d %d %d" % (x, y, w, h), "Yes", "Hide", "Always", remap=[("Data", handle)]))
                previews.append((ti, "knob", (ctl, strips[ctl["mode"]])))
            else:
                slug = ctl["caption"].lower()
                on = "pill_on_%s.png" % slug
                off = "pill_off_%s.png" % slug
                if slug not in toggles_done:
                    save(on, pill(True, ctl["caption"], PILL_W))
                    save(off, pill(False, ctl["caption"], PILL_W))
                comp, (px, py) = toggle_component(on, off, w, h)
                comp_name = "toggle %s %dx%d" % (slug, w, h)
                if slug not in toggles_done:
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
    favourites = ["Engine", "Harmonics", "Timbre", "Morph", "Decay", "LPG Colour", "Level", "Pan",
                  "Voices", "Glide", "Hold", "LFO1 Rate", "LFO2 Rate", "M Attack", "M Decay",
                  "M Release"]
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
