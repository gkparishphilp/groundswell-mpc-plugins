#!/usr/bin/env python3
"""Cut Breakwater's artwork (the amp on the rocks, its logo and the knob, by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the sea at sunset, dark and out of focus
    assets/side.png             the side panel: the corner of the amp in the spray, its valves turned down
    assets/glow.png             film strip, 11 frames, follows Glow: the valves light up as the power stage works harder
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Breakwater/art/make_art.py && python3 tools/build.py plugins/Breakwater
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
CROP = (200, 0, 587, 878)              # the part of the plate it shows
GLOW_Y, GLOW_H, FRAMES = 150, 100, 11   # where the valves' strip sits on the panel, and its steps
AMBER, GOLD = (255, 172, 64), (255, 214, 120)
RIM = (120, 92, 60)
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def backdrop():
    im = SRC.crop((0, 0, 1790, 878)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(14))
    return C.multiply(ImageEnhance.Color(im).enhance(0.75), Image.new("RGB", (W, H), (92, 90, 104)))


def panel():
    """The corner of the amp. The logo's first letter reaches into it, so the sky beside it is mirrored over it."""
    src = SRC.copy()
    x, y, w, h = 505, 0, 100, 168
    sky = SRC.crop((x - w, y, x, y + h)).transpose(Image.FLIP_LEFT_RIGHT)
    mask = Image.new("L", (w, h), 255)
    ImageDraw.Draw(mask).rectangle([0, h - 8, w, h], fill=90)
    src.paste(sky, (x, y), mask.filter(ImageFilter.GaussianBlur(3)))
    return src.crop(CROP).resize((SW, SH), Image.LANCZOS)


def side():
    out = ImageEnhance.Brightness(panel()).enhance(0.72)
    ImageDraw.Draw(out).rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return out


def valves():
    """Where the picture is valve light: strongly orange and bright."""
    r, g, b = panel().split()
    hot = C.subtract(r, b).point(lambda v: max(0, min(255, int((v - 70) * 2.2))))
    return C.multiply(hot, r).filter(ImageFilter.GaussianBlur(1.5))


def glow(base):
    """Cold valves at 0, then the light grows and spills over the grille. Nothing changes at the strip's edges."""
    out = Image.new("RGB", (SW, GLOW_H * FRAMES))
    box = (0, GLOW_Y, SW, GLOW_Y + GLOW_H)
    fade = Image.new("L", (SW, SH), 0)
    ImageDraw.Draw(fade).rectangle([14, GLOW_Y + 12, SW - 1, GLOW_Y + GLOW_H - 12], fill=255)
    fade = fade.filter(ImageFilter.GaussianBlur(6))
    edge = Image.new("L", (SW, SH), 0)
    ImageDraw.Draw(edge).rectangle([1, GLOW_Y + 1, SW - 2, GLOW_Y + GLOW_H - 2], fill=255)
    mask = C.multiply(C.multiply(valves(), fade), edge)
    for i in range(FRAMES):
        t = i / (FRAMES - 1)
        cold = ImageEnhance.Brightness(base).enhance(0.38)
        im = Image.composite(Image.blend(cold, base, min(1.0, 1.4 * t)), base, mask)
        hue = tuple(round(a + (g - a) * t) for a, g in zip(AMBER, GOLD))
        light = C.multiply(Image.merge("RGB", (mask,) * 3), Image.new("RGB", (SW, SH), hue))
        for blur, gain in ((3, 1.0), (12, 1.5), (26, 1.6)):
            spill = C.multiply(light.filter(ImageFilter.GaussianBlur(blur)), Image.merge("RGB", (C.multiply(fade, edge),) * 3))
            im = C.screen(im, ImageEnhance.Brightness(spill).enhance(gain * t ** 1.4))
        out.paste(im.crop(box), (0, i * GLOW_H))
    return out


def wordmark():
    """The cream lettering lifted off the evening sky."""
    crop = SRC.crop((512, 10, 1262, 176))
    r, g, b = crop.split()
    alpha = b.point(lambda v: max(0, min(255, int((v - 128) * 3.4))))
    ImageDraw.Draw(alpha).rectangle([250, 136, 530, 166], fill=0)      # "AMP MODEL" is too small to read here
    im = ImageEnhance.Brightness(crop).enhance(1.15).convert("RGBA")
    im.putalpha(alpha)
    k = min(244 / im.width, 52 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (240, 230, 214, 0))
    out.alpha_composite(im, (4, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (250, 236, 214))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=AMBER + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(150, 112, 66)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (30, 22, 16)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    save(base, "side.png")
    save(glow(base), "glow.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        for n, w in ((2, 105), (3, 68), (4, 49)):
            save(button(w, 56, on, AMBER, (132, 74, 14)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, GOLD, (150, 80, 14)), "bank_hold_on.png")
    save(button(216, 80, False, AMBER, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
