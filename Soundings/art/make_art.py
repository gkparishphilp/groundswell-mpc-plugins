#!/usr/bin/env python3
"""Draw Soundings' pictures: a sea chart at night. Everything is made here; there is no source picture.

    assets/bg.png         page backdrop: depth contours, dark
    assets/side.png       the side panel: the chart itself, with its soundings and a lead line going down
    assets/wordmark.png   the name, for the header
    assets/screen.png     the live screen's glass: frequencies along the bottom, 0 dB across the middle
    assets/spec.png       film strip, 30 frames: one column of the spectrum (31 of them stand side by side)
    assets/curve.png      film strip, 41 frames, -15 to +15 dB: one column of the EQ curve

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Soundings/art/make_art.py && python3 tools/build.py plugins/Soundings
"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H, SW, SH = 1280, 628, 240, 544
CW, CH, COLS = 32, 176, 31               # one column of the screen
TOP, BOTTOM = 10, 142                    # the part of it that bars and curve use; the scale is below
SEA, CYAN, SAND = (111, 227, 208), (96, 190, 214), (247, 200, 120)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"          # build-time only: baked into the PNGs
SERIF = "/System/Library/Fonts/Supplemental/Baskerville.ttc"


def font(path, size, index=0):
    return ImageFont.truetype(path, size, index=index)


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-14s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def depths(w, h, seed, cell):
    """Smooth hills and hollows, 0..1, as rows of floats."""
    rnd = random.Random(seed)
    waves = []
    for k in range(9):
        f = (1.0 + k * 0.7) / cell
        a = rnd.uniform(0, 2 * math.pi)
        waves.append((f * math.cos(a), f * math.sin(a), rnd.uniform(0, 6.28), 1.0 / (1 + k * 0.8)))
    rows = [[sum(g * math.sin(x * fx + y * fy + p + 0.9 * math.sin(y * fx * 0.7 + p)) for fx, fy, p, g in waves) for x in range(w)] for y in range(h)]
    lo, hi = min(map(min, rows)), max(map(max, rows))
    return [[(v - lo) / (hi - lo) for v in r] for r in rows]


def chart(w, h, seed, cell, levels, shallow, deep, line, strong):
    """Tinted depths with a contour between each, every fourth one heavier."""
    d = depths(w, h, seed, cell)
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            v = d[y][x] * levels
            n = int(v)
            t = n / levels
            c = [a + (b - a) * t for a, b in zip(shallow, deep)]
            gx = (d[y][min(w - 1, x + 1)] - d[y][max(0, x - 1)]) * levels / 2
            gy = (d[min(h - 1, y + 1)][x] - d[max(0, y - 1)][x]) * levels / 2
            near = abs(v - round(v)) / max(1e-4, math.hypot(gx, gy))
            heavy = round(v) % 4 == 0
            a = max(0.0, min(1.0, (1.5 if heavy else 1.0) - near)) * (strong if heavy else line)
            px[x, y] = tuple(int(round(u + (l - u) * a)) for u, l in zip(c, SEA))
    return im, d


def backdrop():
    im, _ = chart(W // 2, H // 2, 7, 90, 14, (15, 42, 54), (5, 14, 24), 0.13, 0.22)
    return im.resize((W, H), Image.LANCZOS)


def side():
    im, d = chart(SW * 2, SH * 2, 21, 130, 12, (30, 82, 96), (6, 20, 36), 0.45, 0.85)
    dr = ImageDraw.Draw(im)
    rnd = random.Random(4)
    f = font(SERIF, 30, 2)
    for gy in range(7):
        for gx in range(4):
            x, y = 36 + gx * 118 + rnd.randint(-16, 16), 44 + gy * 156 + rnd.randint(-28, 28)
            if 180 < x < 300 or y > SH * 2 - 60:
                continue
            fathoms = 3 + int(d[min(SH * 2 - 1, y)][min(SW * 2 - 1, x)] * 58)
            dr.text((x, y), str(fathoms), font=f, fill=(196, 226, 224), anchor="mm")
    # the lead line: cord, marks at the fathoms, and the lead
    glow = Image.new("RGB", im.size)
    g = ImageDraw.Draw(glow)
    x, end = SW, SH * 2 - 250
    g.line([(x, 0), (x, end)], fill=SAND, width=8)
    g.polygon([(x - 18, end), (x + 18, end), (x + 30, end + 104), (x - 30, end + 104)], fill=SAND)
    for r in (70, 118, 166):
        g.arc([x - r * 1.5, end + 120 - r * 0.45, x + r * 1.5, end + 120 + r * 0.45], 0, 360, fill=SEA, width=4)
    from PIL import ImageChops
    im = ImageChops.screen(im, glow.filter(ImageFilter.GaussianBlur(14)))
    dr = ImageDraw.Draw(im)
    for k, r in enumerate((70, 118, 166)):
        c = tuple(int(v * (1 - 0.25 * k)) for v in SEA)
        dr.arc([x - r * 1.5, end + 120 - r * 0.45, x + r * 1.5, end + 120 + r * 0.45], 0, 360, fill=c, width=3)
    dr.line([(x, 0), (x, end)], fill=(250, 222, 170), width=5)
    for k in range(1, 9):
        y = k * end // 9
        w = 26 if k % 3 == 0 else 14
        dr.line([(x - w, y), (x + w, y)], fill=(232, 96, 72) if k % 3 == 0 else (250, 222, 170), width=6)
    dr.polygon([(x - 16, end), (x + 16, end), (x + 28, end + 104), (x - 28, end + 104)], fill=(206, 178, 128), outline=(255, 236, 196))
    dr.polygon([(x - 10, end + 6), (x - 2, end + 6), (x - 6, end + 98), (x - 20, end + 98)], fill=(250, 228, 184))
    im = im.resize((SW, SH), Image.LANCZOS)
    ImageDraw.Draw(im).rectangle([0, 0, SW - 1, SH - 1], outline=(74, 130, 134))
    return im


def wordmark():
    big = Image.new("RGBA", (252 * 3, 56 * 3), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    f = font(SERIF, 150, 2)
    box = d.textbbox((0, 0), "Soundings", font=f)
    f = font(SERIF, int(150 * min(1.0, 690 / (box[2] - box[0]))), 2)
    d.text((14, 82), "Soundings", font=f, fill=(238, 246, 240, 255), anchor="lm")
    d.line([(18, 150), (700, 150)], fill=SAND + (255,), width=4)
    for k in range(13):
        x = 18 + k * 682 / 12
        d.line([(x, 150 - (14 if k % 3 == 0 else 7)), (x, 150)], fill=SAND + (255,), width=4)
    return big.resize((252, 56), Image.LANCZOS)


def y_of_db(db):
    return (TOP + BOTTOM) / 2 - db / 15.0 * (BOTTOM - TOP) / 2


def screen():
    s = 2
    w = CW * COLS
    im = Image.new("RGB", (w * s, CH * s), (4, 13, 20))
    d = ImageDraw.Draw(im)
    f = font(FONT_FILE, 22 * s, 2)
    for db in (-10, 10):
        d.line([(0, y_of_db(db) * s), (w * s, y_of_db(db) * s)], fill=(18, 44, 54), width=s)
    d.line([(0, y_of_db(0) * s), (w * s, y_of_db(0) * s)], fill=(46, 92, 98), width=s)
    for hz, name in ((50, "50"), (100, "100"), (200, "200"), (500, "500"), (1000, "1k"), (2000, "2k"), (5000, "5k"), (10000, "10k")):
        x = (10 * math.log10(hz / 20.0) + 0.5) * CW * s
        d.line([(x, TOP * s), (x, BOTTOM * s)], fill=(20, 48, 58), width=s)
        d.text((x, 159 * s), name, font=f, fill=(150, 190, 190), anchor="mm")
    d.rounded_rectangle([0, 0, w * s - 1, CH * s - 1], radius=10 * s, outline=(60, 112, 118), width=s)
    return im.resize((w, CH), Image.LANCZOS)


def spec(frames=30):
    out = Image.new("RGBA", (CW, CH * frames), (0, 0, 0, 0))
    for i in range(frames):
        h = round((BOTTOM - TOP) * i / (frames - 1))
        for y in range(BOTTOM - h, BOTTOM):
            t = (BOTTOM - y) / (BOTTOM - TOP)
            c = tuple(round(a + (b - a) * t) for a, b in zip((24, 84, 110), SEA))
            a = 235 if y < BOTTOM - h + 3 else 150
            for x in range(3, CW - 3):
                out.putpixel((x, i * CH + y), c + (a,))
    return out


def curve(frames=41):
    s = 4
    out = Image.new("RGBA", (CW, CH * frames), (0, 0, 0, 0))
    for i in range(frames):
        y = y_of_db(-15 + 30 * i / (frames - 1))
        big = Image.new("RGBA", (CW * s, CH * s), SAND + (0,))
        d = ImageDraw.Draw(big)
        zero = y_of_db(0)
        d.rectangle([0, min(y, zero) * s, CW * s, max(y, zero) * s], fill=SAND + (46,))
        d.rectangle([0, (y - 2.5) * s, CW * s, (y + 2.5) * s], fill=SAND + (255,))
        out.paste(big.resize((CW, CH), Image.LANCZOS), (0, i * CH))
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    save(side(), "side.png")
    save(wordmark(), "wordmark.png")
    save(screen(), "screen.png")
    save(spec(), "spec.png")
    save(curve(), "curve.png")


if __name__ == "__main__":
    main()
