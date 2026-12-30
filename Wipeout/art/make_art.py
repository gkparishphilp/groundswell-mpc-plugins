#!/usr/bin/env python3
"""Cut Wipeout's artwork (the wave plate, logo and knob by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the water around the wave
    assets/side.png             the side panel: the barrel of the wave, its light turned down
    assets/eye.png              film strip, 11 frames, follows Ride: the light at the end of the barrel grows as an event runs
    assets/now.png              film strip, 8 frames, follows Now: what is playing
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg2_*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Wipeout/art/make_art.py && python3 tools/build.py plugins/Wipeout
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
CROP = (1030, 208, 1326, 878)              # the part of the plate it shows
NOW_H, FRAMES = 80, 11                  # the caption at its foot; steps of the light
EYE_Y, EYE_H = 110, 240                 # where the light's strip sits on the panel
EYE = (122, 229)                        # the end of the barrel
CYAN, VIOLET, WHITE, DIM = (64, 224, 232), (176, 96, 255), (240, 250, 252), (150, 178, 184)
RIM = (84, 104, 112)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"      # build-time only: baked into the PNGs
NAMES = ["DRY", "REPEAT", "TAPE STOP", "GATE", "SHUFFLE", "SCRATCH", "REVERSE", "HALF SPEED"]
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def backdrop():
    im = SRC.crop((330, 300, 1386, 818)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(5))
    return C.multiply(ImageEnhance.Color(im).enhance(0.8), Image.new("RGB", (W, H), (84, 88, 96)))


def panel():
    return SRC.crop(CROP).resize((SW, SH), Image.LANCZOS)


def halo(radius, blur):
    m = Image.new("L", (SW, SH), 0)
    ImageDraw.Draw(m).ellipse([EYE[0] - radius, EYE[1] - radius, EYE[0] + radius, EYE[1] + radius], fill=255)
    return m.filter(ImageFilter.GaussianBlur(blur))


def side():
    full = panel()
    low = ImageEnhance.Color(ImageEnhance.Brightness(full).enhance(0.42)).enhance(0.6)
    out = Image.composite(low, ImageEnhance.Brightness(full).enhance(0.85), halo(80, 34))
    foot = Image.new("L", (SW, SH), 0)
    d = ImageDraw.Draw(foot)
    for y in range(SH - NOW_H - 40, SH):
        d.line([0, y, SW, y], fill=min(228, round(228 * (y - (SH - NOW_H - 40)) / 40)))
    out.paste(Image.new("RGB", (SW, SH), (4, 14, 22)), (0, 0), foot)
    ImageDraw.Draw(out).rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return out


def eye(base):
    """The light grows; it is gone by the strip's top and bottom edges, so the strip never shows."""
    full = panel()
    out = Image.new("RGB", (SW, EYE_H * FRAMES))
    edge = Image.new("L", (SW, SH), 0)
    d = ImageDraw.Draw(edge)
    for y in range(EYE_H):
        d.line([0, EYE_Y + y, SW, EYE_Y + y], fill=min(255, y * 6, (EYE_H - 1 - y) * 6))
    d.line([0, 0, 0, SH], fill=0)
    d.line([SW - 1, 0, SW - 1, SH], fill=0)
    for i in range(FRAMES):
        t = i / (FRAMES - 1)
        m = C.multiply(C.lighter(halo(30 + int(50 * t), 16), halo(60 + int(50 * t), 34)), edge)
        lit = ImageEnhance.Brightness(full).enhance(1.0 + 0.55 * t)
        im = Image.composite(lit, base, m.point(lambda v: int(v * min(1.0, 0.25 + t) if i else 0)))
        out.paste(im.crop((0, EYE_Y, SW, EYE_Y + EYE_H)), (0, i * EYE_H))
    return out


def now(base):
    out = Image.new("RGB", (SW, NOW_H * len(NAMES)))
    font = ImageFont.truetype(FONT_FILE, 27, index=2)
    for i, name in enumerate(NAMES):
        im = base.crop((0, SH - NOW_H, SW, SH))
        d = ImageDraw.Draw(im)
        d.text((SW // 2, 34), name, font=font, fill=WHITE if i else DIM, anchor="mm")
        for k in range(8):                                  # the tail of light under it: one bar per kind of event
            x = 24 + 24 * k
            d.rectangle([x, 60, x + 23 - 4, 64], fill=(CYAN if k < 5 else VIOLET) if i and k == i else (40, 58, 66))
        out.paste(im, (0, i * NOW_H))
    return out


def wordmark():
    """The bronze logo lifted off the black water: only the letters are warmer than the sea."""
    crop = SRC.crop((660, 90, 1140, 148))
    r, g, b = crop.split()
    alpha = C.lighter(r, C.lighter(g, b)).point(lambda v: max(0, min(255, int((v - 70) * 4))))
    ImageDraw.Draw(alpha).rectangle([0, 0, 480, 5], fill=0)                      # a wisp of the wave above
    im = ImageEnhance.Brightness(crop).enhance(1.25).convert("RGBA")
    im.putalpha(alpha)
    k = min(240 / im.width, 56 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (210, 190, 176, 0))
    out.alpha_composite(im, (4, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (214, 236, 242))).split()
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


def button(w, h, on, hue, fill_on, rim_off=(70, 124, 136)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (10, 26, 36)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    save(base, "side.png")
    save(eye(base), "eye.png")
    save(now(base), "now.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        save(button(105, 56, on, CYAN, (10, 104, 120)), "bank_seg2_%s.png" % ("on" if on else "off"))
        save(button(49, 56, on, CYAN, (10, 104, 120)), "bank_seg4_%s.png" % ("on" if on else "off"))
    save(button(216, 80, True, VIOLET, (92, 36, 160)), "bank_hold_on.png")
    save(button(216, 80, False, CYAN, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
