#!/usr/bin/env python3
"""Cut Bearings' artwork (the plate by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the plate's deep space and light waves, dark and out of focus
    assets/side.png             the side panel: the globe round the listener, and a height scale under it
    assets/dot_row_1..16.png    film strips, 33 frames each, on Dot 1..16: where the sound is, live
    assets/height.png           film strip, 37 frames, on El Now: how high the sound is
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

The globe: we are behind and a little above the listener. In front of them is up, behind them is down over their
shoulders, and the farther the sound, the farther the dot from the head; it shrinks and turns from cyan to violet
as it goes. A film strip cannot hold a two-dimensional position (strips stay under about 11,400 px tall), so the
ring is cut into 16 rows from front to back. The row the sound is in holds (column + 1) / 32, the others 0, a blank
frame. dotCell() in src/Bearings.cpp uses the same grid and ring.

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Bearings/art/make_art.py && python3 tools/build.py plugins/Bearings
"""
import math
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                           # the side panel, at 1024, 76 on the page
CYAN, VIOLET, GOLD = (63, 217, 227), (178, 112, 255), (246, 196, 120)
RIM = (40, 104, 122)
ROWS, COLS, INNER = 16, 32, 0.28            # == kDotRows, kDotCols, kRingInner in the code
GLOBE = (120, 158)                          # the head, on the panel
RX, RY = 98, 92                             # the ring at 10 m
PAD = 20                                    # half a dot's picture
SCALE_Y, SCALE_H, HSTEPS = 392, 128, 37     # the height scale
SRC = Image.open(os.path.join(HERE, "background-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def backdrop():
    im = SRC.crop((40, 30, 1750, 850)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(14))
    return C.multiply(im, Image.new("RGB", (W, H), (104, 104, 104)))


def side():
    """The globe, 236 px across, then the plate's own floor of light, then the dark for the height scale."""
    k = 236 / 580.0
    top, x0 = 176, 895 - 290 - 5
    piece = SRC.crop((x0, top, x0 + 590, 862)).resize((SW, round(686 * SW / 590)), Image.LANCZOS)
    im = Image.new("RGB", (SW, SH), (3, 8, 16))
    fade = Image.new("L", piece.size, 255)
    d = ImageDraw.Draw(fade)
    for y in range(40):
        d.line([0, piece.height - 1 - y, SW, piece.height - 1 - y], fill=round(255 * y / 40))
    im.paste(piece, (0, 26), fade)
    # the scale: overhead, ear level, below
    big = Image.new("RGBA", (SW * 4, SH * 4), (0, 0, 0, 0))
    e = ImageDraw.Draw(big)
    cx = SW // 2
    for i in range(13):
        y = SCALE_Y + 10 + (SCALE_H - 20) * i / 12
        half = 34 if i in (0, 6, 12) else (16 if i % 3 == 0 else 9)
        col = CYAN + ((210,) if i == 6 else (120,))
        e.line([(cx - half) * 4, y * 4, (cx - 5) * 4, y * 4], fill=col, width=6)
        e.line([(cx + 5) * 4, y * 4, (cx + half) * 4, y * 4], fill=col, width=6)
    e.line([cx * 4, (SCALE_Y + 6) * 4, cx * 4, (SCALE_Y + SCALE_H - 6) * 4], fill=CYAN + (90,), width=5)
    # what the ends mean: a small head, with the sound over it or under it
    for y, up in ((SCALE_Y + 10, True), (SCALE_Y + SCALE_H - 10, False)):
        for x in (cx - 62, cx + 62):
            r = 9
            e.ellipse([(x - r) * 4, (y - r) * 4, (x + r) * 4, (y + r) * 4], outline=CYAN + (170,), width=7)
            s = -1 if up else 1
            e.polygon([(x * 4, (y + s * 21) * 4), ((x - 6) * 4, (y + s * 13) * 4), ((x + 6) * 4, (y + s * 13) * 4)], fill=GOLD + (230,))
    im = im.convert("RGBA")
    im.alpha_composite(big.resize((SW, SH), Image.LANCZOS))
    ImageDraw.Draw(im).rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return im.convert("RGB")


def orb(size, centre, t):
    """The dot: a white-hot core in a coloured glow, in a thin ring; smaller and violet when far (t = 1)."""
    colour = mix(CYAN, VIOLET, t)
    core = 7.6 - 2.6 * t
    cx, cy = centre
    ss = 4

    def halo(d, s):
        d.ellipse([(cx - core * 1.5) * s, (cy - core * 1.5) * s, (cx + core * 1.5) * s, (cy + core * 1.5) * s], fill=colour + (200,))
    glow = supersampled(size, ss, halo).filter(ImageFilter.GaussianBlur(3))

    def paint(d, s):
        for k in range(8, 0, -1):
            r = core * k / 8 * s
            d.ellipse([cx * s - r, cy * s - r, cx * s + r, cy * s + r], fill=mix((255, 255, 255), colour, (k / 8) ** 1.8) + (255,))
        r = core * 1.7 * s
        d.ellipse([cx * s - r, cy * s - r, cx * s + r, cy * s + r], outline=colour + (230,), width=round(1.3 * s))
    out = Image.new("RGBA", size, (0, 0, 0, 0))
    out.alpha_composite(glow)
    out.alpha_composite(glow)
    out.alpha_composite(supersampled(size, ss, paint))
    return out


def row_y(r):
    sf = 1.0 - 2.0 * (r + 0.5) / ROWS
    return GLOBE[1] - RY * sf, sf


def dot_strip(r):
    y, sf = row_y(r)
    strip = Image.new("RGBA", (SW, 2 * PAD * (COLS + 1)), (0, 0, 0, 0))
    for c in range(COLS):
        sx = 2.0 * c / (COLS - 1) - 1.0
        t = min(1.0, max(0.0, (math.hypot(sx, sf) - INNER) / (1.0 - INNER)))
        strip.alpha_composite(orb((SW, 2 * PAD), (GLOBE[0] + RX * sx, PAD), t), (0, (c + 1) * 2 * PAD))
    return strip


def height_strip():
    """A gold pointer on the scale: the top frame is overhead's opposite, so frame 0 is straight down."""
    w = 96
    strip = Image.new("RGBA", (w, SCALE_H * HSTEPS), (0, 0, 0, 0))
    for i in range(HSTEPS):
        y = SCALE_H - 10 - (SCALE_H - 20) * i / (HSTEPS - 1)

        def paint(d, s):
            for x0, tip in ((w / 2 - 22, w / 2 - 4), (w / 2 + 22, w / 2 + 4)):
                d.polygon([(x0 * s, (y - 8) * s), (tip * s, y * s), (x0 * s, (y + 8) * s)], fill=GOLD + (255,))
        im = supersampled((w, SCALE_H), 4, paint)
        out = im.filter(ImageFilter.GaussianBlur(4))
        out.alpha_composite(im)
        strip.alpha_composite(out, (0, i * SCALE_H))
    return strip


def wordmark():
    crop = SRC.crop((652, 12, 1138, 150))
    grey = C.lighter(C.lighter(*crop.split()[:2]), crop.getchannel("B"))
    alpha = grey.point(lambda v: max(0, min(255, int((v - 46) * 1.9))))
    im = ImageEnhance.Brightness(crop).enhance(1.2).convert("RGBA")
    im.putalpha(alpha)
    k = min(56 / im.height, 244 / im.width)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (240, 220, 180, 0))
    out.alpha_composite(im, ((252 - im.width) // 2, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (222, 240, 250))).split()
    src = Image.merge("RGBA", (r, g, b, a.point(lambda v: 0 if v < 16 else (255 if v > 250 else v))))
    body = src.crop((323, 325, 923, 925)).resize((knob * ss, knob * ss), Image.LANCZOS)
    strip = Image.new("RGBA", (frame, frame * n), (0, 0, 0, 0))
    m, rad, w = frame * ss / 2, arc_r * ss, arc_w * ss
    box = (m - rad, m - rad, m + rad, m + rad)
    for i in range(n):
        angle = -135.0 + 270.0 * i / (n - 1)
        big = Image.new("RGBA", (frame * ss, frame * ss), (0, 0, 0, 0))
        ImageDraw.Draw(big).arc(box, -225, 45, fill=(255, 255, 255, 48), width=w)
        a0, a1 = sorted((0.0 if bipolar else -135.0, angle))
        if a1 - a0 > 0.5:
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=CYAN + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(48, 116, 134)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (8, 24, 36)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    save(side(), "side.png")
    for r in range(ROWS):
        save(dot_strip(r), "dot_row_%d.png" % (r + 1))
    save(height_strip(), "height.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        for n, w in ((2, 105), (3, 68), (4, 49)):
            save(button(w, 56, on, CYAN, (12, 96, 112)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, GOLD, (140, 78, 20)), "bank_hold_on.png")
    save(button(216, 80, False, CYAN, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
