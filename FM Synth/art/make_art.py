#!/usr/bin/env python3
"""Draw FM Synth's page pictures, all of them in code (no source image):

    assets/bg.png           1280 x 628     dark backdrop with faint FM waveforms
    art/tile.png            240 x 544      one FM waveform, upright: the picture behind the Sounds mode tile
    assets/algo_strip.png   240 x 4352     8 frames of 240 x 544: the algorithm diagram, following the Algorithm knob

Needs Pillow (on macOS the system /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/FM Synth/art/make_art.py" && python3 tools/build.py "plugins/FM Synth"
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
FONT = os.path.join(HERE, "..", "..", "..", "tools", "fonts")
SS = 2

NIGHT = (13, 14, 26)
CARRIER = (111, 211, 232)      # the accent: heard
MODULATOR = (166, 120, 246)    # shapes the ones below it
TEXT = (238, 240, 250)
MUTED = (170, 174, 200)

# name, box centres (column 0..2 in half steps, row 0 top .. 3 bottom), links (from, to). Op 4 carries the feedback loop.
ALGOS = [
    ("Stack",  {4: (1, 0), 3: (1, 1), 2: (1, 2), 1: (1, 3)},         [(4, 3), (3, 2), (2, 1)]),
    ("Merge",  {3: (.4, 1), 4: (1.6, 1), 2: (1, 2), 1: (1, 3)},      [(3, 2), (4, 2), (2, 1)]),
    ("Branch", {3: (.4, 1), 2: (.4, 2), 4: (1.6, 2), 1: (1, 3)},     [(3, 2), (2, 1), (4, 1)]),
    ("Split",  {4: (1.6, 1), 3: (1.6, 2), 2: (.4, 2), 1: (1, 3)},    [(4, 3), (3, 1), (2, 1)]),
    ("Pairs",  {2: (.4, 2), 1: (.4, 3), 4: (1.6, 2), 3: (1.6, 3)},   [(2, 1), (4, 3)]),
    ("Fan",    {4: (1, 2), 1: (0, 3), 2: (1, 3), 3: (2, 3)},         [(4, 1), (4, 2), (4, 3)]),
    ("Trio",   {4: (2, 2), 1: (0, 3), 2: (1, 3), 3: (2, 3)},         [(4, 3)]),
    ("Organ",  {1: (-.05, 3), 2: (.65, 3), 3: (1.35, 3), 4: (2.05, 3)},  []),
]


def font(size):
    names = sorted(n for n in os.listdir(FONT) if n.lower().endswith(".ttf"))
    best = next((n for n in names if "SemiBold" in n or "Bold" in n), names[0])
    return ImageFont.truetype(os.path.join(FONT, best), size * SS)


def fm(x, ratio, index):
    return math.sin(2 * math.pi * x + index * math.sin(2 * math.pi * ratio * x))


def vertical(w, h, top, bottom):
    im = Image.new("RGB", (1, h))
    for y in range(h):
        t = y / (h - 1)
        im.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return im.resize((w, h))


def glow(im, draw_fn, blur):
    """Draw once blurred, once sharp."""
    layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
    draw_fn(ImageDraw.Draw(layer))
    im.paste(layer, (0, 0), layer.filter(ImageFilter.GaussianBlur(blur)))
    im.paste(layer, (0, 0), layer)


def backdrop():
    w, h = 1280 * SS, 628 * SS
    im = vertical(w, h, (20, 18, 40), (10, 14, 24))
    for k in range(7):
        y0, amp, a = h * (0.12 + 0.13 * k), h * 0.05, 34 + 8 * (k % 3)
        c = MODULATOR if k % 2 else CARRIER
        pts = [(x, y0 + amp * fm(x / w * (2 + k * .5), 2 + k % 3, .6 + .7 * k)) for x in range(0, w + 8, 4)]
        glow(im, lambda d: d.line(pts, fill=c + (a,), width=3 * SS), 5 * SS)
    im.resize((1280, 628), Image.LANCZOS).save(os.path.join(OUT, "bg.png"), optimize=True)


def panel():
    w, h = 240 * SS, 544 * SS
    im = vertical(w, h, (24, 21, 46), NIGHT)
    ImageDraw.Draw(im).rectangle((0, 0, w - 1, h - 1), outline=(58, 54, 92), width=SS)
    return im


def tile():
    im = panel()
    w, h = im.size
    for index, c, a in ((0.6, MODULATOR, 110), (2.2, CARRIER, 230)):
        pts = [(w / 2 + w * .34 * fm(y / h * 3, 2, index), y) for y in range(0, h + 4, 3)]
        glow(im, lambda d: d.line(pts, fill=c + (a,), width=3 * SS, joint="curve"), 5 * SS)
    im.resize((240, 544), Image.LANCZOS).save(os.path.join(HERE, "tile.png"), optimize=True)


def diagram(number, name, boxes, links):
    im = panel()
    d = ImageDraw.Draw(im)
    big, small, num = font(30), font(22), font(28)
    d.text((im.width / 2, 34 * SS), "%d  %s" % (number, name), font=big, fill=TEXT, anchor="mm")

    modulators = {a for a, _ in links}
    half = (22 if number != 8 else 21) * SS
    at = {o: ((48 + 72 * cx) * SS, (118 + 92 * cy) * SS) for o, (cx, cy) in boxes.items()}
    out_y = 456 * SS

    for a, b in links:                                   # wires first, boxes over them
        (xa, ya), (xb, yb) = at[a], at[b]
        mid = (ya + yb) / 2
        pts = [(xa, ya + half), (xa, mid), (xb, mid), (xb, yb - half)]
        glow(im, lambda q: q.line(pts, fill=MODULATOR + (255,), width=3 * SS), 4 * SS)
    heard = [o for o in at if o not in modulators]
    xs = [at[o][0] for o in heard]

    def output(q):
        for o in heard:
            q.line([(at[o][0], at[o][1] + half), (at[o][0], out_y)], fill=CARRIER + (255,), width=3 * SS)
        if len(xs) > 1:
            q.line([(min(xs), out_y), (max(xs), out_y)], fill=CARRIER + (255,), width=3 * SS)
    glow(im, output, 4 * SS)

    x4, y4 = at[4]                                       # feedback: a loop up the right side of op 4
    r = 9 * SS
    loop = [(x4 + half * .35, y4 + half), (x4 + half * .35, y4 + half + r), (x4 + half + r, y4 + half + r),
            (x4 + half + r, y4 - half - r), (x4 + half * .35, y4 - half - r), (x4 + half * .35, y4 - half)]
    colour4 = MODULATOR if 4 in modulators else CARRIER
    d.line(loop, fill=colour4, width=2 * SS, joint="curve")

    d = ImageDraw.Draw(im)
    for o, (x, y) in at.items():
        c = MODULATOR if o in modulators else CARRIER
        d.rounded_rectangle((x - half, y - half, x + half, y + half), radius=9 * SS, fill=c)
        d.text((x, y), str(o), font=num, fill=NIGHT, anchor="mm")
    d.text((im.width / 2, 498 * SS), "OUT", font=small, fill=MUTED, anchor="mm")
    return im.resize((240, 544), Image.LANCZOS)


def main():
    os.makedirs(OUT, exist_ok=True)
    backdrop()
    tile()
    strip = Image.new("RGB", (240, 544 * len(ALGOS)))
    for i, (name, boxes, links) in enumerate(ALGOS):
        strip.paste(diagram(i + 1, name, boxes, links), (0, 544 * i))
    strip.save(os.path.join(OUT, "algo_strip.png"), optimize=True)
    print("wrote bg.png and algo_strip.png in", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
