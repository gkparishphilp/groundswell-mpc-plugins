#!/usr/bin/env python3
"""Draw Analog Synth's pictures in code: the SHAPE knob's four waves, sine to pulse, one above the other.

    assets/bg.png     1280 x 628   page backdrop
    assets/side.png    240 x 544   the side panel, and the picture behind the Sounds mode tile

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Analog Synth/art/make_art.py" && python3 tools/build.py "plugins/Analog Synth"
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
SS = 2
BLUE, WARM, EDGE = (92, 184, 240), (255, 150, 96), (44, 70, 96)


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


def wave(kind, t):
    t -= math.floor(t)
    if kind == 0:
        return math.sin(2 * math.pi * t)
    if kind == 1:
        return 1 - 4 * abs((t + .25) % 1 - .5)
    if kind == 2:
        return 1 - 2 * t
    return 1.0 if t < .5 else -1.0


def scene(w, h, dim):
    im = vertical(w, h, (16, 26, 42), (10, 12, 20))
    for k in range(4):
        y0, amp, cycles = h * (.14 + .24 * k), h * .075, (6 if dim else 1.5)
        c = tuple(round(a + (b - a) * k / 3) for a, b in zip(BLUE, WARM))
        pts = [(x, y0 - amp * wave(k, x / w * cycles)) for x in range(0, w + 4, 2)]
        glow(im, lambda d: d.line(pts, fill=c + (46 if dim else 255,), width=(4 if dim else 5) * SS, joint="curve"), 6 * SS)
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    scene(1280 * SS, 628 * SS, True).resize((1280, 628), Image.LANCZOS).save(os.path.join(OUT, "bg.png"), optimize=True)
    side = scene(240 * SS, 544 * SS, False)
    ImageDraw.Draw(side).rectangle((0, 0, 240 * SS - 1, 544 * SS - 1), outline=EDGE, width=SS)
    side.resize((240, 544), Image.LANCZOS).save(os.path.join(OUT, "side.png"), optimize=True)


if __name__ == "__main__":
    main()
