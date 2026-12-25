#!/usr/bin/env python3
"""Draw Bass Synth's pictures in code: a jagged acid wave riding over one big, clean sub wave.

    assets/bg.png     1280 x 628   page backdrop
    assets/side.png    240 x 544   the side panel, and the picture behind the Sounds mode tile

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Bass Synth/art/make_art.py" && python3 tools/build.py "plugins/Bass Synth"
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
SS = 2
ACID, SUB = (255, 179, 71), (232, 84, 60)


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


def squelch(t, ring):
    """One saw cycle through a resonant filter: a jump, then a ripple that dies away."""
    t -= math.floor(t)
    return (1 - 2 * t) * .55 + .75 * math.exp(-4.5 * t) * math.cos(2 * math.pi * ring * t)


def scene(w, h, cycles, scale, dim):
    im = vertical(w, h, (34, 20, 18), (14, 11, 16))
    for k in range(4 if dim else 5):
        y0, a = h * (.14 + .115 * k), (46 if dim else 235 - 45 * k)
        pts = [(x, y0 - h * scale * squelch(x / w * cycles, 3 + 1.5 * k)) for x in range(0, w + 4, 2)]
        glow(im, lambda d: d.line(pts, fill=ACID + (a,), width=(3 if dim else 4) * SS, joint="curve"), 5 * SS)
    y0, amp = h * .8, h * .09
    pts = [(x, y0 - amp * math.sin(2 * math.pi * x / w * cycles / 2)) for x in range(0, w + 4, 2)]
    glow(im, lambda d: d.polygon(pts + [(w, h), (0, h)], fill=SUB + (30 if dim else 90,)), 4 * SS)
    glow(im, lambda d: d.line(pts, fill=SUB + (80 if dim else 255,), width=(5 if dim else 8) * SS, joint="curve"), 7 * SS)
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    scene(1280 * SS, 628 * SS, 8, .05, True).resize((1280, 628), Image.LANCZOS).save(os.path.join(OUT, "bg.png"), optimize=True)
    side = scene(240 * SS, 544 * SS, 2, .05, False)
    ImageDraw.Draw(side).rectangle((0, 0, 240 * SS - 1, 544 * SS - 1), outline=(96, 58, 44), width=SS)
    side.resize((240, 544), Image.LANCZOS).save(os.path.join(OUT, "side.png"), optimize=True)


if __name__ == "__main__":
    main()
