#!/usr/bin/env python3
"""Cut Pressure's artwork (the porthole plate, logo and knob by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the water behind the porthole glass
    assets/side.png             the side panel: the caged lamp turned down, rope and brass
    assets/lamp.png             film strip, 21 frames, follows GR: the lamp burns brighter the harder it squeezes
    assets/squeeze.png          film strip, 21 frames, follows GR: the gain reduction in dB
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, bank_seg*_*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Pressure/art/make_art.py && python3 tools/build.py plugins/Pressure
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
LAMP_H, SQ_H, FRAMES = 240, 80, 21      # the lamp at its top, the meter at its bottom; 1 dB per frame
LAMP = (134, 82)                        # the middle of the lamp's glass
AMBER, RED, WHITE, DIM = (255, 184, 92), (255, 96, 52), (250, 246, 238), (170, 164, 146)
RIM = (128, 100, 62)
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


def backdrop():
    im = SRC.crop((330, 400, 1286, 869)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(4))
    return C.multiply(ImageEnhance.Color(im).enhance(0.8), Image.new("RGB", (W, H), (104, 104, 108)))


def lit():
    """The panel with the lamp as bright as it was painted."""
    return SRC.crop((1376, 0, 1767, 886)).resize((SW, SH), Image.LANCZOS)


def halo(size, radius, blur):
    m = Image.new("L", size, 0)
    ImageDraw.Draw(m).ellipse([LAMP[0] - radius, LAMP[1] - radius, LAMP[0] + radius, LAMP[1] + radius], fill=255)
    return m.filter(ImageFilter.GaussianBlur(blur))


def side():
    """The lamp turned down to an ember: the warm light goes, on the glass and on the brass around it."""
    full = lit()
    low = ImageEnhance.Color(ImageEnhance.Brightness(full).enhance(0.26)).enhance(0.55)
    out = Image.composite(low, ImageEnhance.Brightness(full).enhance(0.72), halo((SW, SH), 96, 26))
    foot = Image.new("L", (SW, SH), 0)
    d = ImageDraw.Draw(foot)
    for y in range(SH - SQ_H - 60, SH):
        d.line([0, y, SW, y], fill=min(232, round(232 * (y - (SH - SQ_H - 60)) / 60)))
    out.paste(Image.new("RGB", (SW, SH), (8, 18, 22)), (0, 0), foot)
    ImageDraw.Draw(out).rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    return out


def lamp(base):
    full, dark = lit().crop((0, 0, SW, LAMP_H)), base.crop((0, 0, SW, LAMP_H))
    out = Image.new("RGB", (SW, LAMP_H * FRAMES))
    for i in range(FRAMES):
        t = (i / (FRAMES - 1)) ** 0.7
        m = C.lighter(halo((SW, LAMP_H), 74, 14), halo((SW, LAMP_H), 100, 34))
        for y in range(30):                                 # the glow is gone by the strip's lower edge
            row = m.crop((0, LAMP_H - 1 - y, SW, LAMP_H - y)).point(lambda v, y=y: v * y // 30)
            m.paste(row, (0, LAMP_H - 1 - y))
        im = Image.composite(ImageEnhance.Brightness(full).enhance(0.9 + 0.35 * t), dark, m.point(lambda v: int(v * t)))
        ImageDraw.Draw(im).line([0, 0, SW, 0], fill=RIM)
        ImageDraw.Draw(im).line([0, 0, 0, LAMP_H], fill=RIM)
        ImageDraw.Draw(im).line([SW - 1, 0, SW - 1, LAMP_H], fill=RIM)
        out.paste(im, (0, i * LAMP_H))
    return out


def squeeze(base):
    out = Image.new("RGB", (SW, SQ_H * FRAMES))
    big, small = ImageFont.truetype(FONT_FILE, 24, index=2), ImageFont.truetype(FONT_FILE, 20, index=2)
    for i in range(FRAMES):
        im = base.crop((0, SH - SQ_H, SW, SH))
        d = ImageDraw.Draw(im)
        d.text((20, 20), "SQUEEZE", font=small, fill=DIM, anchor="lm")
        d.text((SW - 20, 20), "%d dB" % i, font=big, fill=WHITE, anchor="rm")
        for k in range(20):
            x = 20 + (SW - 40) * k / 20
            d.rectangle([x, 42, x + 7, 62], fill=mix(AMBER, RED, k / 19) if k < i else (44, 44, 42))
        out.paste(im, (0, i * SQ_H))
    return out


def wordmark():
    """The brass logo lifted off the water: warm and bright, where the sea is blue."""
    crop = SRC.crop((544, 18, 1224, 246))
    r, g, b = crop.split()
    alpha = C.subtract(r, b).point(lambda v: max(0, min(255, int((v - 18) * 5))))
    ImageDraw.Draw(alpha).polygon([(110, 228), (200, 200), (680, 170), (680, 228)], fill=0)      # the porthole's rim
    im = ImageEnhance.Brightness(crop).enhance(1.15).convert("RGBA")
    im.putalpha(alpha.filter(ImageFilter.MedianFilter(5)))
    k = min(236 / im.width, 56 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (232, 200, 140, 0))
    out.alpha_composite(im, (4, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (236, 226, 206))).split()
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


def button(w, h, on, hue, fill_on, rim_off=(128, 108, 76)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (16, 28, 32)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    save(base, "side.png")
    save(lamp(base), "lamp.png")
    save(squeeze(base), "squeeze.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    for n, w in ((2, 105), (3, 68)):
        for on in (True, False):
            save(button(w, 56, on, AMBER, (134, 80, 22)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, RED, (156, 48, 22)), "bank_hold_on.png")
    save(button(216, 80, False, AMBER, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
