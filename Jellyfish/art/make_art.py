#!/usr/bin/env python3
"""Cut Jellyfish's artwork (the reef, logo and knob by Groundswell) into the pictures of the banks layout.

    assets/bg.png               page backdrop: the tentacles in dark water, soft enough to read over
    assets/side.png             the side panel: the jellyfish, over dark water for the A-B meter
    assets/morph.png            film strip, 25 frames, follows Morph Now: a light travelling from slot A to slot B
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*_*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Jellyfish/art/make_art.py && python3 tools/build.py plugins/Jellyfish
"""
import math
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
METER_H, FRAMES = 91, 25                # the A-B meter along its bottom
LILAC, TEAL, PINK, WHITE = (217, 162, 255), (96, 214, 226), (255, 132, 190), (250, 244, 255)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"      # build-time only: baked into the PNGs
SRC = Image.open(os.path.join(HERE, "panel-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def mix(a, b, t):
    return tuple(int(x + (y - x) * t) for x, y in zip(a, b))


def backdrop():
    im = SRC.crop((0, 299, 1390, 981)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(5))
    return C.multiply(ImageEnhance.Color(im).enhance(0.85), Image.new("RGB", (W, H), (82, 74, 104)))


def side():
    k = SW / 520.0
    im = SRC.crop((1385, 0, 1905, 981)).resize((SW, round(981 * k)), Image.LANCZOS)
    out = Image.new("RGB", (SW, SH), (6, 26, 42))
    fade = Image.new("L", im.size, 255)
    d = ImageDraw.Draw(fade)
    for i in range(46):
        d.line([0, im.height - 1 - i, SW, im.height - 1 - i], fill=round(255 * i / 46))
    out.paste(im, (0, 0), fade)
    ImageDraw.Draw(out).rectangle([0, 0, SW - 1, SH - 1], outline=(104, 84, 146))
    return out


def meter(base):
    """A (teal) to B (pink): the light sits where Morph is, and the letter it is nearer to glows."""
    strip = Image.new("RGB", (SW, METER_H * FRAMES))
    font = ImageFont.truetype(FONT_FILE, 34, index=2)
    bed = base.crop((0, SH - METER_H, SW, SH))
    x0, x1, y = 60, SW - 60, METER_H // 2 - 2
    for i in range(FRAMES):
        t = i / (FRAMES - 1)
        colour = mix(TEAL, PINK, t)

        def paint(d, s):
            for x in range(x0, x1):
                d.line([x * s, (y - 2) * s, x * s, (y + 2) * s], fill=mix(TEAL, PINK, (x - x0) / (x1 - x0)) + (150,), width=s)
            cx = (x0 + (x1 - x0) * t) * s
            d.ellipse([cx - 9 * s, (y - 9) * s, cx + 9 * s, (y + 9) * s], fill=WHITE + (255,), outline=colour + (255,), width=3 * s)
        dot = supersampled((SW, METER_H), 4, paint)
        glow = dot.filter(ImageFilter.GaussianBlur(7))
        frame = Image.alpha_composite(Image.alpha_composite(bed.convert("RGBA"), glow), dot)
        d = ImageDraw.Draw(frame)
        for x, letter, c, w in ((30, "A", TEAL, 1 - t), (SW - 30, "B", PINK, t)):
            d.text((x, y), letter, font=font, fill=mix((112, 112, 140), c, min(1.0, 0.25 + 0.9 * w)), anchor="mm")
        strip.paste(frame.convert("RGB"), (0, i * METER_H))
    return strip


def wordmark():
    """The logo lifted off the water by its brightness and warmth."""
    crop = SRC.crop((450, 24, 1352, 256))
    r, g, b = crop.split()
    alpha = r.point(lambda v: max(0, min(255, int((v - 96) * 2.0))))
    alpha.paste(0, (0, 0, 100, 70))         # glints on the surface beside the J
    im = Image.new("RGBA", crop.size, (252, 240, 226, 0))
    im.putalpha(alpha)
    k = min(236 / im.width, 56 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (252, 240, 226, 0))
    out.alpha_composite(im, (0, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (222, 206, 244))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=LILAC + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(112, 96, 150)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (26, 20, 44)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    strip = meter(base)
    base.paste(strip.crop((0, 0, SW, METER_H)), (0, SH - METER_H))
    save(base, "side.png")
    save(strip, "morph.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for n, w in ((2, 105), (3, 68)):
        for on in (True, False):
            save(button(w, 56, on, LILAC, (92, 52, 150)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, PINK, (150, 40, 104)), "bank_hold_on.png")
    save(button(216, 80, False, LILAC, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
