#!/usr/bin/env python3
"""Cut Seaglass's artwork (the beach, logo and knob by Groundswell) into the pictures of the banks layout.

    assets/bg.png               page backdrop: the beach after dark, soft enough to read over
    assets/side.png             the side panel: the shore at dusk, no glass lit
    assets/layers.png           film strip, 7 frames, follows Layers: one more piece of sea glass lights per layer
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg2_*.png, bank_hold_*.png, bank_tap.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Seaglass/art/make_art.py && python3 tools/build.py plugins/Seaglass
"""
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
FOAM, LAVENDER, WHITE = (143, 227, 207), (201, 160, 255), (240, 250, 250)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"      # build-time only: baked into the PNGs
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")

# The six pieces of glass inside the side panel's crop, in the order they light. Outlines in plate-src pixels.
CROP_X = 1244
GLASS = [
    [(1300, 790), (1318, 745), (1365, 705), (1430, 678), (1500, 670), (1560, 685), (1585, 720), (1580, 750),
     (1545, 785), (1480, 810), (1400, 818), (1330, 815)],                                           # big violet
    [(1180, 640), (1260, 600), (1320, 582), (1355, 590), (1371, 620), (1368, 660), (1340, 710), (1300, 750),
     (1250, 768), (1180, 765)],                                                                     # green
    [(1420, 585), (1445, 550), (1500, 530), (1560, 528), (1595, 550), (1600, 572), (1570, 595), (1520, 610),
     (1450, 610), (1420, 605)],                                                                     # mint
    [(1342, 700), (1360, 675), (1410, 650), (1460, 640), (1490, 650), (1480, 668), (1430, 680), (1380, 700),
     (1350, 712)],                                                                                  # clear
    [(1545, 615), (1570, 585), (1630, 555), (1690, 548), (1710, 565), (1700, 595), (1650, 625), (1590, 638),
     (1550, 632)],                                                                                  # small violet
    [(1400, 870), (1430, 840), (1500, 815), (1560, 815), (1620, 830), (1670, 878), (1395, 878)],    # sea blue, in front
]


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def night(im, level, tint=(150, 190, 230)):
    im = ImageEnhance.Color(im).enhance(0.75)
    return C.multiply(im, Image.new("RGB", im.size, tuple(int(c * level) for c in tint)))


def backdrop():
    im = SRC.crop((0, 180, 1422, 878)).resize((W, H), Image.LANCZOS)      # below the logo
    return night(im.filter(ImageFilter.GaussianBlur(5)), 0.36)


def layer_strip():
    w = round(SRC.height * SW / SH)
    day = SRC.crop((CROP_X, 0, CROP_X + w, SRC.height)).resize((SW, SH), Image.LANCZOS)
    k = SW / w
    frame = night(day, 0.62)
    lit = ImageEnhance.Brightness(ImageEnhance.Color(day).enhance(1.2)).enhance(1.08)
    strip = Image.new("RGB", (SW, SH * (len(GLASS) + 1)))
    f = ImageFont.truetype(FONT_FILE, 22, index=2)
    big = ImageFont.truetype(FONT_FILE, 54, index=2)
    for i in range(len(GLASS) + 1):
        if i:
            mask = Image.new("L", (SW * 4, SH * 4), 0)
            ImageDraw.Draw(mask).polygon([((x - CROP_X) * k * 4, y * k * 4) for x, y in GLASS[i - 1]], fill=255)
            mask = mask.filter(ImageFilter.GaussianBlur(5)).resize((SW, SH), Image.LANCZOS)
            halo = mask.filter(ImageFilter.GaussianBlur(16)).point(lambda v: int(v * 0.55))
            frame = C.add(frame, C.multiply(day.filter(ImageFilter.GaussianBlur(14)), Image.merge("RGB", (halo,) * 3)))
            frame.paste(lit, (0, 0), mask)
        out = frame.copy()
        d = ImageDraw.Draw(out)
        if i:
            d.text((SW / 2, 52), "%d%s" % (i, "+" if i == len(GLASS) else ""), font=big, fill=WHITE, anchor="mm")
            d.text((SW / 2, 96), "LAYER" if i == 1 else "LAYERS", font=f, fill=WHITE, anchor="mm")
        d.rectangle([0, 0, SW - 1, SH - 1], outline=(92, 140, 150))
        strip.paste(out, (0, i * SH))
    return strip


def wordmark():
    """The logo lifted off the sky: how far each pixel stands above the blue around it."""
    crop = SRC.crop((468, 6, 1252, 178))
    grey = crop.split()[1]
    small = grey.resize((grey.width // 4, grey.height // 4), Image.LANCZOS)
    sky = small.filter(ImageFilter.MinFilter(15)).filter(ImageFilter.GaussianBlur(5)).resize(grey.size, Image.BICUBIC)
    alpha = C.subtract(grey, sky).point(lambda v: max(0, min(255, int((v - 34) * 2.6))))
    im = Image.new("RGBA", crop.size, (214, 250, 246, 0))
    im.putalpha(alpha)
    im = im.resize((round(56 * crop.width / crop.height), 56), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (214, 250, 246, 0))
    out.alpha_composite(im.crop((0, 0, min(252, im.width), 56)), (0, 0))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)     # its amber glints belong to Undertow
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (190, 235, 235))).split()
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
            ImageDraw.Draw(big).arc(box, a0 - 90, a1 - 90, fill=FOAM + (255,), width=w)
        big.alpha_composite(body.rotate(-angle, resample=Image.BICUBIC), (int(m - knob * ss / 2),) * 2)
        strip.alpha_composite(big.resize((frame, frame), Image.LANCZOS), (0, i * frame))
    return strip


def button(w, h, on, hue, fill_on, rim_off=(92, 122, 134)):
    """Frosted dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (14, 26, 36)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    strip = layer_strip()
    save(strip.crop((0, 0, SW, SH)), "side.png")
    save(strip, "layers.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        save(button(105, 56, on, FOAM, (18, 84, 80)), "bank_seg2_%s.png" % ("on" if on else "off"))
    save(button(216, 80, True, LAVENDER, (104, 58, 168)), "bank_hold_on.png")
    save(button(216, 80, False, FOAM, (0, 0, 0)), "bank_hold_off.png")
    save(button(216, 80, False, FOAM, (0, 0, 0), rim_off=FOAM), "bank_tap.png")


if __name__ == "__main__":
    main()
