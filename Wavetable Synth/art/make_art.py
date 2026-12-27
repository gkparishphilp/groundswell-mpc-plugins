#!/usr/bin/env python3
"""Draw Wavetable Synth's pictures in code: a wavetable's frames receding, a sine at the front, a saw at the back.

    assets/bg.png     1280 x 628   page backdrop
    assets/side.png    240 x 544   the side panel, and the picture behind the Sounds mode tile

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Wavetable Synth/art/make_art.py" && python3 tools/build.py "plugins/Wavetable Synth"
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
SS = 2
TEAL, VIOLET, EDGE = (64, 224, 208), (178, 122, 255), (40, 84, 92)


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


def frame(t, m):
    """One frame of the table: a sine (m = 0) growing the harmonics of a saw (m = 1)."""
    return sum(math.sin(2 * math.pi * n * t) / n * (1 if n == 1 else m) for n in range(1, 10)) * .8


def scene(w, h, dim):
    im = vertical(w, h, (12, 26, 38), (10, 10, 22))
    n = 14
    for k in range(n):                          # back to front, so each frame hides what is behind it
        m = 1 - k / (n - 1)
        y0, amp, inset = h * (.16 + .058 * k), h * .062, w * .16 * m
        c = tuple(round(a + (b - a) * m) for a, b in zip(TEAL, VIOLET))
        xs = range(0, w + 4, 4)
        pts = [(inset + x / w * (w - 2 * inset), y0 - amp * frame(x / w * (4 if dim else 1), m)) for x in xs]
        ImageDraw.Draw(im).polygon(pts + [(pts[-1][0], y0 + amp * 1.6), (pts[0][0], y0 + amp * 1.6)], fill=im.getpixel((2, min(h - 1, int(y0)))))
        glow(im, lambda d: d.line(pts, fill=c + (40 if dim else 235,), width=3 * SS, joint="curve"), 4 * SS)
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    scene(1280 * SS, 628 * SS, True).resize((1280, 628), Image.LANCZOS).save(os.path.join(OUT, "bg.png"), optimize=True)
    side = scene(240 * SS, 544 * SS, False)
    ImageDraw.Draw(side).rectangle((0, 0, 240 * SS - 1, 544 * SS - 1), outline=EDGE, width=SS)
    side.resize((240, 544), Image.LANCZOS).save(os.path.join(OUT, "side.png"), optimize=True)


if __name__ == "__main__":
    main()
