#!/usr/bin/env python3
"""Draw Chip Synth's pictures in code: an 8-bit home computer's screen, with raster bars.

    assets/bg.png        1280 x 628   page backdrop
    assets/side.png       240 x 544   the side panel, and the picture behind the Sounds mode tile
    assets/waves.png      9 frames on each oscillator's Wave: the wave the Old chip makes
    assets/filter.png     4 frames on Filter Mode
    assets/chip.png       2 frames on Chip
    assets/tables.png     24 frames on Table: its steps, pitch upwards, coloured by wave (read from src/Chip.h)

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Chip Synth/art/make_art.py" && python3 tools/build.py "plugins/Chip Synth"
"""
import math
import os
import re

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
FONT = os.path.join(HERE, "..", "..", "..", "tools", "fonts", "TitilliumWeb-Bold.ttf")
SCREEN, SCREEN_LOW, BORDER = (44, 36, 104), (24, 19, 60), (169, 160, 255)
RASTER = [(136, 57, 50), (184, 105, 98), (191, 206, 114), (148, 224, 137), (103, 182, 189), (120, 105, 196), (139, 63, 150)]
WAVES = ["Off", "Triangle", "Saw", "Pulse", "Noise", "Tri+Saw", "Tri+Pulse", "Saw+Pulse", "All Three"]
HUES = [(110, 104, 150), (148, 224, 137), (240, 170, 110), (169, 160, 255), (235, 235, 235),
        (225, 215, 120), (120, 215, 220), (255, 140, 135), (225, 130, 235)]


def text(d, xy, s, size, fill, anchor="mm"):
    d.text(xy, s, font=ImageFont.truetype(FONT, size), fill=fill, anchor=anchor)


def raster(d, w, y, bar, bars, alpha=1.0, base=SCREEN_LOW):
    """A stack of glowing horizontal bars, bright in the middle of each."""
    for i, c in enumerate(bars):
        for k in range(bar):
            t = 1 - abs(2 * (k + .5) / bar - 1)
            d.line((0, y + i * bar + k, w, y + i * bar + k), fill=tuple(round(b + (a * (.35 + .75 * t) - b) * alpha) if a * (.35 + .75 * t) < 255 else 255 for a, b in zip(c, base)))


def screen(w, h):
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        t = y / (h - 1)
        c = [a + (b - a) * t for a, b in zip(SCREEN, SCREEN_LOW)]
        k = 1.0 if y % 4 < 2 else .9
        d.line((0, y, w, y), fill=tuple(round(v * k) for v in c))
    return im


def combined(mix):
    """As CombinedWaves::build() in src/Chip.h, for the Old chip."""
    out = []
    weight = [.66 ** n for n in range(12)]
    for x in range(0, 4096, 8):
        saw, tri = x, ((~x if x & 0x800 else x) << 1) & 0xFFF
        bits = [saw & tri, tri, saw, saw & tri][mix]
        v = 0.0
        for i in range(12):
            if bits >> i & 1:
                high = sum(weight[abs(i - j)] for j in range(12) if bits >> j & 1)
                share = high / sum(weight[abs(i - j)] for j in range(12))
                v += max(0, min(1, (share - .56 - (.06 if mix == 3 else 0)) * 6 + .5)) * (1 << i) / 4096
        out.append(v)
    return out


def wave_points(w):
    n = 512
    ph = [(i % n) / n for i in range(2 * n)]
    if w == 0:
        return [0.0] * len(ph)
    if w == 1:
        return [4 * p - 1 if p < .5 else 3 - 4 * p for p in ph]
    if w == 2:
        return [2 * p - 1 for p in ph]
    if w == 3:
        return [1.0 if p >= .5 else -1.0 for p in ph]
    if w == 4:
        reg, vals = 0x7FFFF8, []
        for _ in range(64):
            for _ in range(5):
                reg = ((reg << 1) | ((reg >> 22 ^ reg >> 17) & 1)) & 0x7FFFFF
            vals.append((reg >> 3 & 255) / 127.5 - 1)
        return [vals[i * 64 // len(ph)] for i in range(len(ph))]
    t = combined(w - 5)
    top = max(t)
    return [2 * (t[i % n] / top if w == 5 or p >= .4 else 0) - 1 for i, p in enumerate(ph)]


def glowing(size, paint, blur=5):
    w, h = size
    layer = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
    paint(ImageDraw.Draw(layer))
    out = Image.alpha_composite(layer.filter(ImageFilter.GaussianBlur(blur * 2)), layer)
    return out.resize(size, Image.LANCZOS)


def strip(name, frames):
    w, h = frames[0].size
    im = Image.new("RGBA", (w, h * len(frames)), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        im.paste(f, (0, i * h))
    im.save(os.path.join(OUT, name), optimize=True)


def wave_frame(w):
    pts, hue = wave_points(w), HUES[w]

    def paint(d):
        xy = [(28 + i * (480 - 56) / (len(pts) - 1), 200 - 82 * v) for i, v in enumerate(pts)]
        d.line(xy, fill=hue + (255,), width=7, joint="curve")
        text(d, (240, 58), WAVES[w], 48, hue + (255,))
    return glowing((240, 176), paint)


def filter_frame(mode):
    def gain(x):                                    # x: octaves from the cutoff
        f = 2.0 ** x
        den = math.hypot(1 - f * f, .45 * f)
        return [1 / den, .9 * f / den, f * f / den, abs(1 - f * f) / math.hypot(1 - f * f, 1.4 * f)][mode]

    def paint(d):
        xy = [(28 + i * 2, 312 - min(210, 88 * gain(-3.2 + 6.4 * i / 212))) for i in range(213)]
        d.polygon(xy + [(452, 318), (28, 318)], fill=BORDER + (46,))
        d.line(xy, fill=BORDER + (255,), width=7, joint="curve")
        text(d, (240, 40), ["Low-pass", "Band-pass", "High-pass", "Notch"][mode], 48, BORDER + (255,))
    return glowing((240, 176), paint)


def chip_frame(chip):
    hue, word = [((255, 176, 104), "OLD"), ((148, 224, 137), "NEW")][chip]

    def paint(d):
        for k in range(7):
            for y in (32, 200):
                d.rectangle((92 + k * 46, y, 112 + k * 46, y + 28), fill=(170, 172, 186, 255))
        d.rounded_rectangle((60, 56, 420, 204), 10, fill=(18, 17, 26, 255), outline=hue + (255,), width=4)
        d.pieslice((44, 112, 80, 148), -90, 90, fill=(44, 42, 60, 255))
        text(d, (240, 128), word, 76, hue + (255,))
    return glowing((240, 130), paint, 3)


def tables():
    src = open(os.path.join(HERE, "..", "src", "Chip.h")).read()
    names = {"0": 0, "kRest": 9, "kTri": 1, "kSaw": 2, "kPulse": 3, "kNoise": 4, "kTriSaw": 5, "kTriPulse": 6, "kSawPulse": 7}
    out = [("Off", [], -1), ("My Table", None, -1)]
    for name, _, loop, steps in re.findall(r'\{"([^"]+)",\s*(\d),\s*(-?\d), \{(\{.*?\})\}\}', src):
        out.append((name, [(names[a], int(b), int(c)) for a, b, c in re.findall(r"\{(\w+), (-?\d+), (\d+)\}", steps)], int(loop)))
    assert len(out) == 24, len(out)
    return out


def table_frame(name, steps, loop):
    def paint(d):
        text(d, (240, 56), name, 50, BORDER + (255,))
        if steps is None:
            text(d, (240, 320), "Set it on the", 40, (214, 210, 240, 255))
            text(d, (240, 372), "STEP pages", 40, (214, 210, 240, 255))
            return
        if not steps:
            text(d, (240, 320), "Pick a table to", 40, (214, 210, 240, 255))
            text(d, (240, 372), "step each note", 40, (214, 210, 240, 255))
            return
        total = sum(s[2] for s in steps)
        notes = [s[1] for s in steps if s[0] != 9]
        lo, hi = min(notes + [0]), max(notes + [0])
        wide, x = min(420 / total, 110), 0
        left = 240 - wide * total / 2
        for i, (wave, note, frames) in enumerate(steps):
            y = 520 - 370 * (note - lo) / max(12, hi - lo)
            hue = HUES[3] if wave == 0 else HUES[wave if wave < 9 else 0]
            if wave != 9:
                d.rectangle((left + x + 4, y - 24, left + x + wide * frames - 4, y), fill=hue + (255,))
                d.rectangle((left + x + 4, y, left + x + wide * frames - 4, 548), fill=hue + (42,))
            x += wide * frames
        text(d, (240, 600), "loops" if loop >= 0 else "once, then holds", 38, (214, 210, 240, 255))
    return glowing((240, 320), paint, 4)


def main():
    os.makedirs(OUT, exist_ok=True)
    bg = screen(1280, 628)
    d = ImageDraw.Draw(bg)
    raster(d, 1280, 470, 22, RASTER, .34)
    bg.save(os.path.join(OUT, "bg.png"), optimize=True)
    side = screen(240, 544)
    ImageDraw.Draw(side).rectangle((0, 0, 239, 543), outline=(108, 98, 190), width=3)
    side.save(os.path.join(OUT, "side.png"), optimize=True)
    bars = screen(240, 544)
    d = ImageDraw.Draw(bars)
    raster(d, 240, 48, 32, RASTER + RASTER[::-1], .8)
    d.rectangle((0, 0, 239, 543), outline=(108, 98, 190), width=3)
    bars.save(os.path.join(OUT, "side_bars.png"), optimize=True)
    tile = screen(270, 110)
    raster(ImageDraw.Draw(tile), 270, 6, 14, RASTER, .9)
    tile.save(os.path.join(HERE, "tile.png"), optimize=True)
    strip("waves.png", [wave_frame(w) for w in range(9)])
    strip("filter.png", [filter_frame(m) for m in range(4)])
    strip("chip.png", [chip_frame(c) for c in range(2)])
    strip("tables.png", [table_frame(*t) for t in tables()])


if __name__ == "__main__":
    main()
