#!/usr/bin/env python3
"""Draw Chromatic Sample Player's pictures in code: one recording, again and again, shorter each time as it climbs the keys.

    assets/bg.png     1280 x 628   page backdrop
    assets/side.png    240 x 544   the side panel, and the picture behind the Sounds mode tile

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Chromatic Sample Player/art/make_art.py" && python3 tools/build.py "plugins/Chromatic Sample Player"
"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
SS = 2
LOW, HIGH = (122, 92, 255), (255, 122, 168)
BLACK_KEYS = {1, 3, 6, 8, 10}


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def vertical(w, h, top, bottom):
    im = Image.new("RGB", (1, h))
    for y in range(h):
        im.putpixel((0, y), mix(top, bottom, y / (h - 1)))
    return im.resize((w, h))


def recording(n=64):
    """The envelope of one plucked note, as n bars."""
    rnd = random.Random(7)
    return [min(1, i / 2.5) * math.exp(-2.6 * i / n) * (.62 + .38 * rnd.random()) for i in range(n)]


def scene(w, h, notes, longest, bar, dim):
    """Lowest note at the bottom and longest; each semitone up is 2^(1/12) shorter."""
    im = vertical(w, h, (30, 17, 36), (13, 11, 19))
    layer = Image.new("RGBA", im.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    env, row = recording(), h / notes
    for k in range(notes):
        y, length = h - row * (k + .5), longest * w * 2 ** (-k / 12)
        c = mix(LOW, HIGH, k / (notes - 1))
        black = k % 12 in BLACK_KEYS
        a = (34 if black else 60) if dim else (120 if black else 255)
        step = bar * SS
        for i in range(max(3, int(length / step))):
            x = i * step + 10 * SS
            v = env[min(len(env) - 1, int(i * step / length * len(env)))]
            half = max(1.5 * SS, v * row * .47)
            d.rounded_rectangle((x, y - half, x + step * .56, y + half), radius=step * .28, fill=c + (a,))
    im.paste(layer, (0, 0), layer.filter(ImageFilter.GaussianBlur(6 * SS)))
    im.paste(layer, (0, 0), layer)
    return im


def main():
    os.makedirs(OUT, exist_ok=True)
    scene(1280 * SS, 628 * SS, 13, .97, 11, True).resize((1280, 628), Image.LANCZOS).save(os.path.join(OUT, "bg.png"), optimize=True)
    side = scene(240 * SS, 544 * SS, 13, .92, 7, False)
    ImageDraw.Draw(side).rectangle((0, 0, 240 * SS - 1, 544 * SS - 1), outline=(88, 52, 84), width=SS)
    side.resize((240, 544), Image.LANCZOS).save(os.path.join(OUT, "side.png"), optimize=True)


if __name__ == "__main__":
    main()
