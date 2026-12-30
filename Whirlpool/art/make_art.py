#!/usr/bin/env python3
"""Cut Whirlpool's artwork (the painted cabinet by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the cabinet's green board, dark and out of focus
    assets/side.png             the side panel: the grille with its horn, and a porthole under it
    assets/swirl.png            film strip, 24 frames, follows Turn: the painted whirlpool turning in the porthole
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Whirlpool/art/make_art.py && python3 tools/build.py plugins/Whirlpool
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
TOP = 312                               # the grille's share of it; the porthole has the rest
FRAMES = 24                             # == kTurnFrames in the code
EYE = (838, 522)                        # the middle of the painted whirlpool
REACH = (352, 168)                      # how far it spreads: painted in perspective, so it is squashed
DISC = 208
TEAL, COPPER = (116, 212, 204), (240, 158, 84)
RIM = (92, 116, 112)
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def backdrop():
    im = SRC.crop((420, 330, 1300, 762)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(12))
    return C.multiply(ImageEnhance.Color(im).enhance(0.7), Image.new("RGB", (W, H), (92, 92, 88)))


def side():
    out = Image.new("RGB", (SW, SH))
    k = SW / 430.0
    grille = SRC.crop((84, 96, 514, 96 + round(TOP / k))).resize((SW, TOP), Image.LANCZOS)
    out.paste(ImageEnhance.Brightness(grille).enhance(0.92), (0, 0))
    wood = SRC.crop((420, 730, 660, 782)).resize((SW, SH - TOP), Image.BICUBIC)
    out.paste(ImageEnhance.Brightness(wood).enhance(0.5), (0, TOP))
    d = ImageDraw.Draw(out)
    d.line([0, TOP, SW, TOP], fill=(20, 14, 10), width=3)
    d.rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return out


def swirl(base):
    """The whirlpool seen from above: stretched back to a circle, turned, and set behind a brass ring."""
    ss = 2
    big = DISC * ss
    x, y = EYE
    rx, ry = REACH
    top = SRC.crop((x - rx, y - ry, x + rx, y + ry)).resize((big, big), Image.LANCZOS)
    top = ImageEnhance.Contrast(ImageEnhance.Color(top).enhance(1.15)).enhance(1.1)
    fh = SH - TOP
    cx, cy = SW * ss // 2, fh * ss // 2
    hole = Image.new("L", (big, big), 0)
    ImageDraw.Draw(hole).ellipse([0, 0, big - 1, big - 1], fill=255)
    shade = Image.new("L", (big, big), 90)                       # darker at the rim, and in the eye
    ImageDraw.Draw(shade).ellipse([big * .08, big * .08, big * .92, big * .92], fill=255)
    shade = shade.filter(ImageFilter.GaussianBlur(big * .06))
    out = Image.new("RGB", (SW, fh * FRAMES))
    foot = base.crop((0, TOP, SW, SH)).resize((SW * ss, fh * ss), Image.LANCZOS)
    for i in range(FRAMES):
        im = foot.copy()
        disc = C.multiply(top.rotate(-360.0 * i / FRAMES, resample=Image.BICUBIC), Image.merge("RGB", (shade,) * 3))
        im.paste(disc, (cx - big // 2, cy - big // 2), hole)
        d = ImageDraw.Draw(im)
        for w, col in ((9, (46, 30, 16)), (6, (150, 104, 56)), (2, (232, 190, 124))):
            r = big // 2 + 4
            d.ellipse([cx - r - w, cy - r - w, cx + r + w, cy + r + w], outline=col, width=w * 2)
        im = im.resize((SW, fh), Image.LANCZOS)
        edge = ImageDraw.Draw(im)
        edge.line([0, 0, 0, fh], fill=RIM); edge.line([SW - 1, 0, SW - 1, fh], fill=RIM); edge.line([0, fh - 1, SW, fh - 1], fill=RIM)
        out.paste(im, (0, i * fh))
    return out


def wordmark():
    """The cream lettering lifted off the green board: only the letters are both bright and warm."""
    crop = SRC.crop((496, 56, 1264, 306))
    r, g, b = crop.split()
    warm = C.subtract(r, b).point(lambda v: 255 if v > 14 else max(0, (v - 6) * 32))
    light = r.point(lambda v: max(0, min(255, int((v - 118) * 5))))
    keep = Image.new("L", crop.size, 255)
    ImageDraw.Draw(keep).ellipse([-12, 28, 44, 84], fill=0)                       # the screw beside the W
    alpha = C.multiply(C.multiply(warm, light), keep).filter(ImageFilter.GaussianBlur(0.8))
    im = ImageEnhance.Brightness(crop).enhance(1.1).convert("RGBA")
    im.putalpha(alpha)
    k = 56 / im.height
    im = im.resize((round(im.width * k), 56), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (236, 226, 198, 0))
    out.alpha_composite(im, (10, 0))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (236, 232, 216))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=TEAL + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(84, 128, 124)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (12, 30, 32)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    strip = swirl(base)
    base.paste(strip.crop((0, 0, SW, SH - TOP)), (0, TOP))
    save(base, "side.png")
    save(strip, "swirl.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        for n, w in ((2, 105), (3, 68), (4, 49)):
            save(button(w, 56, on, TEAL, (22, 104, 104)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, COPPER, (142, 66, 20)), "bank_hold_on.png")
    save(button(216, 80, False, TEAL, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
