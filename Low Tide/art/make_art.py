#!/usr/bin/env python3
"""Cut Low Tide's artwork (the rock-pool cassette plate, logo and knob by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the pool at dusk, soft and dark enough to read over
    assets/side.png             the side panel: the cassette, over dark water for the three meters
    assets/wear.png             film strip, 25 frames, follows Wear Now
    assets/gen.png              film strip, 17 frames, follows Gen: the number of dubs
    assets/accident.png         film strip, 7 frames, follows Accident: its name lights up
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, bank_seg*_*.png, bank_hold_*.png, bank_tap.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 "plugins/Low Tide/art/make_art.py" && python3 tools/build.py "plugins/Low Tide"
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH, ART_H = 240, 544, 340           # the side panel, and how much of it is the cassette
MINT, SUNSET, WHITE, DIM = (124, 240, 210), (255, 138, 92), (244, 250, 246), (142, 164, 160)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"      # build-time only: baked into the PNGs
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def mix(a, b, t):
    return tuple(int(x + (y - x) * t) for x, y in zip(a, b))


def font(size, bold=True):
    return ImageFont.truetype(FONT_FILE, size, index=2 if bold else 5)


def backdrop():
    im = SRC.crop((560, 476, 1376, 876)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(4))
    return C.multiply(ImageEnhance.Color(im).enhance(0.8), Image.new("RGB", (W, H), (92, 96, 104)))


def side():
    out = Image.new("RGB", (SW, SH), (10, 22, 26))
    im = SRC.crop((524, 128, 1088, 878))
    im = im.resize((SW, round(im.height * SW / im.width)), Image.LANCZOS)
    fade = Image.new("L", im.size, 255)
    d = ImageDraw.Draw(fade)
    for i in range(70):
        d.line([0, im.height - 1 - i, SW, im.height - 1 - i], fill=round(255 * i / 70))
    out.paste(im, (0, 0), fade)
    ImageDraw.Draw(out).rectangle([0, 0, SW - 1, SH - 1], outline=(62, 104, 98))
    return out


def strip(base, top, h, frames, painter):
    """`frames` pictures of `painter(draw, frame)` over the panel's own background at `top`."""
    out = Image.new("RGB", (SW, h * frames))
    bed = base.crop((0, top, SW, top + h))
    for i in range(frames):
        im = bed.copy()
        painter(ImageDraw.Draw(im), i)
        out.paste(im, (0, i * h))
    return out


def wear(d, i):
    t = i / 24.0
    d.text((20, 18), "WEAR", font=font(20), fill=DIM, anchor="lm")
    d.text((SW - 20, 18), "%d %%" % round(100 * t), font=font(20), fill=WHITE, anchor="rm")
    x0, x1, n = 20, SW - 20, 25
    for k in range(n):
        x = x0 + (x1 - x0 + 3) * k / n
        lit = k < round(t * n)
        d.rectangle([x, 38, x + (x1 - x0 + 3) / n - 4, 58], fill=mix(MINT, SUNSET, k / (n - 1)) if lit else (30, 48, 50))


def gen(d, i):
    d.text((20, 24), "DUBS", font=font(20), fill=DIM, anchor="lm")
    d.text((SW - 20, 24), "fresh" if i == 0 else str(i), font=font(28), fill=MINT if i == 0 else mix(MINT, SUNSET, i / 16.0), anchor="rm")
    for k in range(16):
        x = 20 + (SW - 40) * (k + 0.5) / 16
        d.ellipse([x - 4, 50, x + 4, 58], fill=mix(MINT, SUNSET, k / 15.0) if k < i else (30, 48, 50))


def accident(d, i):
    name = ("steady", "DROPOUT", "DRAG", "SLIP", "CRINKLE", "CUT LEFT", "CUT RIGHT")[i]
    if i:
        d.rounded_rectangle([20, 8, SW - 20, 46], radius=12, fill=(112, 44, 26), outline=SUNSET, width=2)
    d.text((SW / 2, 27), name, font=font(22), fill=WHITE if i else DIM, anchor="mm")


def wordmark():
    """The glowing logo lifted off the sky by its green."""
    crop = SRC.crop((670, 2, 1100, 110))
    r, g, b = crop.split()
    alpha = C.subtract(g, r).point(lambda v: max(0, min(255, int((v - 24) * 4.2))))
    im = Image.new("RGBA", crop.size, (160, 250, 224, 0))
    im.putalpha(alpha)
    k = min(236 / im.width, 56 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (160, 250, 224, 0))
    out.alpha_composite(im, (0, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (226, 232, 226))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=MINT + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(86, 122, 116)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (14, 28, 30)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    top = ART_H
    for name, h, frames, painter in (("wear", 74, 25, wear), ("gen", 74, 17, gen), ("accident", 56, 7, accident)):
        s = strip(base, top, h, frames, painter)
        if name == "accident":          # the panel's bottom edge
            for i in range(frames):
                ImageDraw.Draw(s).line([0, (i + 1) * h - 1, SW, (i + 1) * h - 1], fill=(62, 104, 98))
        save(s, name + ".png")
        base.paste(s.crop((0, 0, SW, h)), (0, top))
        top += h
    save(base, "side.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    for n, w in ((2, 105), (3, 68)):
        for on in (True, False):
            save(button(w, 56, on, MINT, (24, 104, 92)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, SUNSET, (160, 62, 34)), "bank_hold_on.png")
    save(button(216, 80, False, MINT, (0, 0, 0)), "bank_hold_off.png")
    save(button(216, 80, False, MINT, (0, 0, 0)), "bank_tap.png")


if __name__ == "__main__":
    main()
