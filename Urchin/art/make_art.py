#!/usr/bin/env python3
"""Cut Urchin's artwork (the reef plate, logo and knob by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the green water, dark and out of focus
    assets/side.png             the side panel: the urchin, its light turned down
    assets/heat.png             film strip, 11 frames, follows Heat: the spines glow as the circuit is hit harder
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Urchin/art/make_art.py && python3 tools/build.py plugins/Urchin
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
CROP = (1966, 318, 2366, 1225)          # the part of the plate it shows
HEAT_Y, HEAT_H, FRAMES = 0, 440, 11     # where the glow's strip sits on the panel, and its steps
BODY = (118, 318)                       # the middle of the urchin, on the panel
PINK, GOLD = (240, 120, 200), (255, 176, 64)
RIM = (112, 84, 108)
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def backdrop():
    im = SRC.crop((560, 370, 1460, 812)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(7))
    return C.multiply(ImageEnhance.Color(im).enhance(0.7), Image.new("RGB", (W, H), (104, 92, 108)))


def panel():
    return SRC.crop(CROP).resize((SW, SH), Image.LANCZOS)


def side():
    out = ImageEnhance.Color(ImageEnhance.Brightness(panel()).enhance(0.62)).enhance(0.8)
    ImageDraw.Draw(out).rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return out


def spines():
    """Where the spines are: redder than they are green (the water is the other way round), brightest on their lit edges."""
    r, g, b = panel().split()
    return C.subtract(r, g).point(lambda v: max(0, min(255, int((v - 8) * 4.2))))


def heat(base):
    """The glow climbs from the body to the tips. It is gone by the strip's foot, so the strip never shows."""
    out = Image.new("RGB", (SW, HEAT_H * FRAMES))
    full, where = panel(), spines()
    grey = full.convert("L")
    edge = Image.new("L", (SW, SH), 255)
    d = ImageDraw.Draw(edge)
    for y in range(SH):
        d.line([0, y, SW, y], fill=max(0, min(255, (HEAT_Y + HEAT_H - 1 - y) * 4)))
    d.rectangle([0, 0, SW - 1, SH - 1], outline=0)
    for i in range(FRAMES):
        t = i / (FRAMES - 1)
        reach = Image.new("L", (SW, SH), 0)
        rad = 30 + 330 * t
        ImageDraw.Draw(reach).ellipse([BODY[0] - rad, BODY[1] - rad, BODY[0] + rad, BODY[1] + rad], fill=255)
        reach = reach.filter(ImageFilter.GaussianBlur(40))
        mask = C.multiply(C.multiply(where, reach), edge).point(lambda v: int(v * min(1.0, 1.5 * t)))
        # pink when warm, gold when hot; the photograph's own light and shade stays in it
        hue = [round(p + (g - p) * t ** 1.5) for p, g in zip(PINK, GOLD)]
        lum = grey.point(lambda v: min(255, int(70 + v * 1.7)))
        lit = C.multiply(Image.merge("RGB", (lum,) * 3), Image.new("RGB", (SW, SH), tuple(hue)))
        im = Image.composite(lit, base, mask)
        bloom = Image.composite(lit, Image.new("RGB", (SW, SH)), mask).filter(ImageFilter.GaussianBlur(7))
        bloom = C.multiply(bloom, Image.merge("RGB", (edge,) * 3))
        im = C.screen(im, ImageEnhance.Brightness(bloom).enhance(0.9 * t))
        out.paste(im.crop((0, HEAT_Y, SW, HEAT_Y + HEAT_H)), (0, i * HEAT_H))
    return out


def wordmark():
    """The cream lettering lifted off the dark water."""
    crop = SRC.crop((846, 176, 1732, 284))
    alpha = crop.convert("L").point(lambda v: max(0, min(255, int((v - 84) * 3))))
    im = ImageEnhance.Brightness(crop).enhance(1.1).convert("RGBA")
    im.putalpha(alpha)
    k = min(236 / im.width, 40 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (240, 230, 214, 0))
    out.alpha_composite(im, (4, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (244, 226, 240))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=PINK + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(136, 92, 128)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (30, 16, 34)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    save(base, "side.png")
    save(heat(base), "heat.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        for n, w in ((2, 105), (3, 68), (4, 49)):
            save(button(w, 56, on, PINK, (122, 36, 92)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, GOLD, (150, 62, 14)), "bank_hold_on.png")
    save(button(216, 80, False, PINK, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
