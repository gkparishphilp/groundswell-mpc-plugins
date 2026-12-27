#!/usr/bin/env python3
"""Draw Macro Synth's pictures in code: twenty-four little waveforms, one for each engine.

    assets/bg.png     1280 x 628   page backdrop
    assets/side.png    240 x 544   the side panel, and the picture behind the Sounds mode tile

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Macro Synth/art/make_art.py" && python3 tools/build.py "plugins/Macro Synth"
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
SS = 2
LIME, MINT, EDGE = (166, 220, 80), (70, 214, 170), (66, 88, 48)


def vertical(w, h, top, bottom):
    im = Image.new("RGB", (1, h))
    for y in range(h):
        t = y / (h - 1)
        im.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return im.resize((w, h))


def glow(im, draw_fn, blur):
    layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
    draw_fn(ImageDraw.Draw(layer))
    im.paste(layer, (0, 0), layer.filter(ImageFilter.GaussianBlur(blur)))
    im.paste(layer, (0, 0), layer)


def engine(k, t):
    """A different made-up waveform for each of the 24 tiles."""
    s = math.sin(2 * math.pi * t)
    kind, n = k % 6, 1 + k // 6
    if kind == 0:
        return math.sin(2 * math.pi * t + 1.2 * n * math.sin(4 * math.pi * t))
    if kind == 1:
        return 1 - 2 * ((t * n) % 1)
    if kind == 2:
        return math.sin(math.pi * (1 + n) * s * .8)
    if kind == 3:
        return round(s * (1 + n)) / (1 + n)
    if kind == 4:
        return math.exp(-3 * t) * math.sin(2 * math.pi * (2 + 2 * n) * t)
    return s * math.sin(2 * math.pi * (3 + 2 * n) * t)


def scene(w, h, dim):
    im = vertical(w, h, (24, 34, 24), (12, 14, 18))
    cols, rows = (8, 3) if dim else (4, 6)
    cw, ch = w / cols, h / rows
    for k in range(cols * rows):
        x0, y0 = (k % cols) * cw, (k // cols + .5) * ch
        c = tuple(round(a + (b - a) * k / (cols * rows - 1)) for a, b in zip(LIME, MINT))
        m = cw * .14
        pts = [(x0 + m + i / 120 * (cw - 2 * m), y0 - ch * .27 * engine(k, i / 120)) for i in range(121)]
        glow(im, lambda d: d.line(pts, fill=c + (40 if dim else 240,), width=(4 if dim else 3) * SS, joint="curve"), 4 * SS)
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    scene(1280 * SS, 628 * SS, True).resize((1280, 628), Image.LANCZOS).save(os.path.join(OUT, "bg.png"), optimize=True)
    side = scene(240 * SS, 544 * SS, False)
    ImageDraw.Draw(side).rectangle((0, 0, 240 * SS - 1, 544 * SS - 1), outline=EDGE, width=SS)
    side.resize((240, 544), Image.LANCZOS).save(os.path.join(OUT, "side.png"), optimize=True)


if __name__ == "__main__":
    main()
