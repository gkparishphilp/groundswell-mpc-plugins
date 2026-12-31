#!/usr/bin/env python3
"""Cut Plankton's artwork (the painted deep by Groundswell) into the banks layout's pictures.

    assets/bg.png               page backdrop: the green water, dark and out of focus
    assets/side.png             the side panel: krill, a radiolarian and the reef
    assets/swarm.png            film strip, 30 frames, follows Swarm: 5 brightnesses x 6 steps of the drifting swarm
    assets/turn.png, heard.png  film strips under it: whose turn it is (4 frames) and the note it hears (13)
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Plankton/art/make_art.py && python3 tools/build.py plugins/Plankton
"""
import math
import os
import random

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
SWARM = 300                             # the part of it that moves, from the top
LEVELS, PHASES = 5, 6                   # == kSwarmLevels, kSwarmPhases in the code
TEAL, ORANGE = (98, 236, 196), (255, 176, 96)
RIM = (70, 128, 116)
FONT = os.path.join(HERE, "..", "..", "..", "tools", "fonts", "TitilliumWeb-Bold.ttf")
SRC = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


def backdrop():
    im = SRC.crop((380, 180, 1340, 651)).resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(12))
    return C.multiply(ImageEnhance.Color(im).enhance(0.8), Image.new("RGB", (W, H), (96, 96, 96)))


def side():
    return SRC.crop((1126, 146, 1449, 878)).resize((SW, SH), Image.LANCZOS)


def swarm(base):
    """Glowing specks drifting up a winding current. Each one goes round once in PHASES steps, so the loop is seamless."""
    top = base.crop((0, 0, SW, SWARM))
    rnd = random.Random(7)
    ss = 2
    specks = []
    for i in range(210):
        lane = rnd.gauss(0, 1)
        specks.append((rnd.random(), lane, rnd.choice((1.0, 1.0, 1.4, 2.2)), rnd.random(), rnd.random() < 0.28, i / 210.0))
    out = Image.new("RGB", (SW, SWARM * LEVELS * PHASES))
    for lv in range(LEVELS):
        lit = lv / (LEVELS - 1)
        # dimmer when the water is quiet, but always meeting the still picture underneath without an edge
        fall = Image.linear_gradient("L").resize((SW, SWARM)).point(lambda v: max(0, min(255, int((v - 110) * 1.9))))
        ground = Image.composite(top, ImageEnhance.Brightness(top).enhance(0.62 + 0.38 * lit), fall)
        for ph in range(PHASES):
            hot = Image.new("RGB", (SW * ss, SWARM * ss))
            d = ImageDraw.Draw(hot)
            for u0, lane, size, tw, warm, order in specks:
                if order > lit:                                 # more grains sounding: more specks alight
                    continue
                # each speck covers a sixth of the current in a loop, then takes the place of the next one
                q = (tw + ph / PHASES) % 1.0                    # lights up, drifts and fades, once per loop
                u = u0 * 0.8 + q * 0.2
                y = SWARM * (1.04 - 1.08 * u)
                x = SW * (0.5 + 0.24 * math.sin(u * 5.2 + 0.6)) + lane * (16 + 20 * u)
                fade = min(1.0, 6 * u, 6 * (1 - u)) * math.sin(math.pi * q)
                col = ORANGE if warm else TEAL
                c = tuple(int(v * max(0.0, fade)) for v in col)
                r = size * ss
                d.ellipse([x * ss - r, y * ss - r, x * ss + r, y * ss + r], fill=c)
            halo = hot.filter(ImageFilter.GaussianBlur(5 * ss)).point(lambda v: min(255, int(v * 3.2)))
            glow = C.add(hot.filter(ImageFilter.GaussianBlur(0.7 * ss)), halo).resize((SW, SWARM), Image.LANCZOS)
            im = C.screen(ground, glow)
            e = ImageDraw.Draw(im)
            e.line([0, 0, 0, SWARM], fill=RIM); e.line([SW - 1, 0, SW - 1, SWARM], fill=RIM); e.line([0, 0, SW, 0], fill=RIM)
            out.paste(im, (0, (lv * PHASES + ph) * SWARM))
    return out


def lamps(words):
    """A pill per frame: dark for the first one (nothing going on), lit for the rest."""
    w, h, ss = 220, 48, 3
    font = ImageFont.truetype(FONT, 24 * ss)
    out = Image.new("RGBA", (w, h * len(words)), (0, 0, 0, 0))
    for i, (word, hue) in enumerate(words):
        im = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        fill = tuple(v // 4 for v in hue) if hue else (6, 26, 24)
        d.rounded_rectangle([2 * ss, 2 * ss, (w - 2) * ss, (h - 2) * ss], radius=22 * ss, fill=fill + (235,), outline=(hue or RIM) + (255,), width=2 * ss)
        d.text((w * ss / 2, h * ss / 2), word, font=font, fill=(255, 255, 255, 255) if hue else (168, 200, 188, 255), anchor="mm")
        out.alpha_composite(im.resize((w, h), Image.LANCZOS), (0, i * h))
    return out


def wordmark():
    """The glowing logo keeps its own light: how bright it is over the water is how solid it is."""
    crop = SRC.crop((636, 0, 1156, 108))
    # (the letters are near white; the sunbeams behind them are green, with little red)
    grey = C.darker(crop.getchannel("G"), crop.getchannel("R").point(lambda v: min(255, int(v * 1.5))))
    alpha = grey.point(lambda v: max(0, min(255, int((v - 128) * 2.8))))
    ImageDraw.Draw(alpha).rectangle([0, 0, crop.width, 11], fill=0)
    im = ImageEnhance.Brightness(crop).enhance(1.1).convert("RGBA")
    im.putalpha(alpha)
    k = min(56 / im.height, 236 / im.width)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (190, 250, 230, 0))
    out.alpha_composite(im, (6, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (224, 246, 236))).split()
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


def button(w, h, on, hue, fill_on, rim_off=(70, 130, 116)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (8, 32, 30)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    base = side()
    strip = swarm(base)
    # the still part picks up where the strip leaves off
    d = ImageDraw.Draw(base)
    d.rectangle([0, 0, SW - 1, SH - 1], outline=RIM)
    base.paste(strip.crop((0, 0, SW, SWARM)), (0, 0))
    save(base, "side.png")
    save(strip, "swarm.png")
    save(lamps([("NO PHRASE", None), ("HEARING YOU", TEAL), ("WAITING", (120, 190, 255)), ("ANSWERING", ORANGE)]), "turn.png")
    save(lamps([("NO NOTE", None)] + [("HEARS " + n, TEAL) for n in "C C# D D# E F F# G G# A A# B".split()]), "heard.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        for n, w in ((2, 105), (3, 68), (4, 49)):
            save(button(w, 56, on, TEAL, (14, 108, 92)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, ORANGE, (150, 74, 20)), "bank_hold_on.png")
    save(button(216, 80, False, TEAL, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
