#!/usr/bin/env python3
"""Cut Conch's artwork (the plate by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the plate's sea, dark and out of focus
    assets/side.png             the side panel: the shell, unlit, over two places for words
    assets/shell.png            film strip, 12 frames, on Ring: the shell lights up as the notes ring
    assets/chord.png            film strip, 169 frames, on Ringing: the chord the notes are tuned to
    assets/tuned.png            film strip, 6 frames, on Tuned By: where that chord comes from
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

The words must match kNoteNames, kQualities and the Tuned By choices in src/.

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Conch/art/make_art.py && python3 tools/build.py plugins/Conch
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
FONT = os.path.join(HERE, "..", "..", "..", "tools", "fonts", "TitilliumWeb-Bold.ttf")
W, H = 1280, 628
SW, SH = 240, 544                           # the side panel, at 1024, 76 on the page
GOLD, TEAL, CREAM = (255, 190, 110), (92, 214, 200), (246, 228, 200)
RIM = (44, 104, 100)
SHELL = (662, 180, 1100, 700)               # the shell on the plate
SHELL_H = 285                               # and its height on the panel
FRAMES = 12
CHORD_H, TUNED_H = 64, 44
NOTES = "C C# D D# E F F# G G# A A# B".split()
SUFFIX = ["", "m", "sus2", "sus4", "5", "dim", "aug", "maj7", "m7", "7", "m7b5", "maj9", "m9", "9"]
TUNED = ['Key/Scale', 'Key (unsure)', 'Heard', 'Chord', 'Prog', 'Frozen']
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def backdrop():
    im = SRC.crop((40, 180, 460, 386)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(10))
    glow = SRC.crop((500, 150, 1300, 542)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(40))
    return C.multiply(Image.blend(im, glow, 0.35), Image.new("RGB", (W, H), (120, 120, 120)))


def shell_picture():
    return SRC.crop(SHELL).resize((SW, SHELL_H), Image.LANCZOS)


def side():
    """The shell with its light out, melting into dark water where the words go."""
    im = Image.new("RGB", (SW, SH), (4, 20, 24))
    dim = C.multiply(ImageEnhance.Color(shell_picture()).enhance(0.75), Image.new("RGB", (SW, SHELL_H), (120, 132, 140)))
    fade = Image.new("L", dim.size, 255)
    d = ImageDraw.Draw(fade)
    for y in range(36):
        d.line([0, SHELL_H - 1 - y, SW, SHELL_H - 1 - y], fill=round(255 * y / 36))
        d.line([0, y, SW, y], fill=round(255 * y / 36))
    im.paste(dim, (0, 40), fade)
    d = ImageDraw.Draw(im)
    small = ImageFont.truetype(FONT, 22)
    for y, word in ((354, "RINGING"), (454, "TUNED BY")):
        d.text((SW / 2, y), word, font=small, fill=(150, 196, 188), anchor="mm")
    d.rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return im


def shell_strip():
    """The same picture with its light on, let through round the mouth and spreading as it grows."""
    lit = ImageEnhance.Brightness(shell_picture()).enhance(1.18)
    kx, ky = SW / (SHELL[2] - SHELL[0]), SHELL_H / (SHELL[3] - SHELL[1])
    cx, cy = (968 - SHELL[0]) * kx, (455 - SHELL[1]) * ky
    strip = Image.new("RGBA", (SW, SHELL_H * FRAMES), (0, 0, 0, 0))
    edge = Image.new("L", (SW, SHELL_H), 0)
    ImageDraw.Draw(edge).rectangle([10, 30, SW - 11, SHELL_H - 32], fill=255)
    edge = edge.filter(ImageFilter.GaussianBlur(9))
    for i in range(1, FRAMES):
        t = i / (FRAMES - 1)
        rx, ry = 34 + 100 * t, 46 + 110 * t
        mask = Image.new("L", (SW, SHELL_H), 0)
        ImageDraw.Draw(mask).ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=round(255 * min(1.0, 0.35 + 0.65 * t)))
        mask = C.multiply(mask.filter(ImageFilter.GaussianBlur(12 + 14 * t)), edge)
        frame = lit.convert("RGBA")
        frame.putalpha(mask)
        strip.alpha_composite(frame, (0, i * SHELL_H))
    return strip


def words(items, w, h, size, colours):
    """One word per frame, shrunk to fit."""
    ss = 3
    out = Image.new("RGBA", (w, h * len(items)), (0, 0, 0, 0))
    for i, word in enumerate(items):
        px = size * ss
        while ImageFont.truetype(FONT, px).getlength(word) > (w - 12) * ss:
            px -= ss
        im = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0))
        ImageDraw.Draw(im).text((w * ss / 2, h * ss / 2), word, font=ImageFont.truetype(FONT, px), fill=colours(i) + (255,), anchor="mm")
        out.paste(im.resize((w, h), Image.LANCZOS), (0, i * h))
    return out


def wordmark():
    crop = SRC.crop((712, 2, 1092, 114))
    grey = crop.getchannel("R")          # the letters are cream; the sea behind them has no red
    alpha = grey.point(lambda v: max(0, min(255, int((v - 118) * 2.6))))
    im = ImageEnhance.Brightness(crop).enhance(1.12).convert("RGBA")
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
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (250, 240, 226))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=GOLD + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(58, 120, 114)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (8, 34, 36)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    save(side(), "side.png")
    save(shell_strip(), "shell.png")
    save(words(["--"] + [n + s for n in NOTES for s in SUFFIX], 228, CHORD_H, 52, lambda i: GOLD if i else RIM), "chord.png")
    save(words(TUNED, 228, TUNED_H, 32, lambda i: CREAM), "tuned.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        for n, w in ((2, 105), (3, 68), (4, 49)):
            save(button(w, 56, on, GOLD, (136, 78, 34)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, GOLD, (150, 84, 30)), "bank_hold_on.png")
    save(button(216, 80, False, TEAL, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
