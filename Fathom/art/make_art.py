#!/usr/bin/env python3
"""Cut Fathom's artwork (the plate and knob by Groundswell) into the pictures of the banks layout.

    assets/bg.png               page backdrop: the glowing currents, dark enough to read over
    assets/side.png             the side panel: the canyon, with a dark glass for the live curves
    assets/curve_a_*.png, curve_b_*.png     film strips, 48 frames, one per filter type: the response curve at each
                                cutoff. They follow the A Cutoff / B Cutoff meters, so the filters are seen moving.
                                Cyan is A, violet is B; ui.json shows each strip only while its type is selected.
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg2_*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Fathom/art/make_art.py && python3 tools/build.py plugins/Fathom
"""
import math
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageEnhance, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
CYAN, VIOLET, WHITE = (63, 217, 227), (198, 130, 255), (240, 250, 252)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"      # build-time only: baked into the PNGs
SRC = Image.open(os.path.join(HERE, "background-src.webp")).convert("RGB")

GRAPH = (12, 120, 216, 160)             # x y w h of the plot inside the side panel (ui.json has it at 1036, 196)
GRAPH_DB = (-36.0, 15.0)
GRAPH_FREQ = (20.0, 20000.0)            # the meters' axis: 20 Hz .. 20 kHz, log
FRAMES = 48
TYPES = ["Wah", "Lowpass", "Bandpass", "Highpass", "Notch", "Vowel"]


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


# ---- the response curves, matching the DSP (FilterSlot in src/Fathom.cpp) ----------------------------------------
FORMANTS = [(300, 870, 2240), (570, 840, 2410), (730, 1090, 2440), (530, 1840, 2480), (270, 2290, 3010)]


def vowel_formants(fc):
    """FilterSlot::set for Vowel: the cutoff picks a point on oo-oh-ah-eh-ee, 150 Hz .. 2.4 kHz."""
    t = min(4.0, max(0.0, math.log2(max(fc, 1.0)) - math.log2(150.0)))
    i = min(3, int(t))
    f = t - i
    return [a * (b / a) ** f for a, b in zip(FORMANTS[i], FORMANTS[i + 1])]


def response_db(ftype, f, fc, reso):
    """Magnitude of FilterSlot::process for one type, as the analog prototype (ignores warping)."""
    if ftype == "Vowel":
        k = 2.0 - 1.98 * (0.80 + 0.17 * reso)
        h = 0j
        for g, ff in zip((1.0, 0.5, 0.25), vowel_formants(fc)):
            s_ = 1j * f / ff
            h += g * k * s_ / (s_ * s_ + k * s_ + 1.0)
        return 20 * math.log10(max(abs(1.6 * h), 1e-6))
    r = 0.35 + 0.60 * reso if ftype == "Wah" else 0.95 * reso
    k = 2.0 - 1.98 * r
    w = f / fc
    den = math.hypot(1.0 - w * w, k * w)
    if ftype == "Wah":
        mag = math.hypot(0.2, 1.6 * k * w) / den
    elif ftype == "Lowpass":
        mag = 1.0 / den
    elif ftype == "Bandpass":
        mag = 1.4 * k * w / den
    elif ftype == "Highpass":
        mag = w * w / den
    else:
        mag = abs(1.0 - w * w) / den
    return 20 * math.log10(max(mag, 1e-6))


def graph_y(db):
    lo, hi = GRAPH_DB
    return (hi - max(lo, min(hi, db))) / (hi - lo)


def graph_x(f):
    return math.log(f / GRAPH_FREQ[0]) / math.log(GRAPH_FREQ[1] / GRAPH_FREQ[0])


def curve(ftype, fc, reso, colour):
    gw, gh = GRAPH[2:]

    def paint(d, s):
        pts = [(i, graph_y(response_db(ftype, GRAPH_FREQ[0] * 1000.0 ** (i / (gw * s)), fc, reso)) * gh * s)
               for i in range(0, gw * s + 1, 2)]
        d.polygon(pts + [(gw * s, gh * s), (0, gh * s)], fill=colour + (40,))
        d.line(pts, fill=colour + (255,), width=int(2.6 * s), joint="curve")
        mf = vowel_formants(fc)[0] if ftype == "Vowel" else fc          # Vowel: mark the first formant
        x = min(max(graph_x(mf) * gw, 7), gw - 7) * s
        y = max(7.0, min(gh - 7.0, graph_y(response_db(ftype, mf, fc, reso)) * gh)) * s
        d.ellipse([x - 5 * s, y - 5 * s, x + 5 * s, y + 5 * s], fill=WHITE + (255,), outline=colour + (255,), width=2 * s)

    im = supersampled((gw, gh), 3, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(4)), im)


def curve_strip(ftype, reso, colour):
    gw, gh = GRAPH[2:]
    strip = Image.new("RGBA", (gw, gh * FRAMES), (0, 0, 0, 0))
    for i in range(FRAMES):
        strip.paste(curve(ftype, GRAPH_FREQ[0] * 1000.0 ** (i / (FRAMES - 1)), reso, colour), (0, i * gh))
    return strip


# ---- the rest -------------------------------------------------------------------------------------------------
def backdrop():
    """The currents of the plate's outer frame. The display in its middle is covered: the banks sit there."""
    im = SRC.crop((44, 40, 1746, 840))
    im = im.resize((W, H), Image.LANCZOS)
    mask = Image.new("L", (W, H), 255)
    ImageDraw.Draw(mask).rectangle([270, 0, 1010, 628], fill=0)
    mask = mask.filter(ImageFilter.GaussianBlur(50))
    im = Image.composite(im, Image.new("RGB", (W, H), (2, 24, 32)), mask)
    return ImageEnhance.Brightness(im.filter(ImageFilter.GaussianBlur(3))).enhance(0.6)


def side():
    im = SRC.crop((1008, 206, 1248, 750))
    gx, gy, gw, gh = GRAPH
    box = [6, gy - 8, SW - 7, gy + gh + 34]
    # The painted curve goes: open water from beside it, under a dark glass.
    mask = Image.new("L", (SW, SH), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius=12, fill=255)
    im.paste(Image.blend(im.filter(ImageFilter.GaussianBlur(30)), Image.new("RGB", (SW, SH), (2, 16, 24)), 0.72), (0, 0), mask)
    d = ImageDraw.Draw(im)
    grid = (22, 66, 76)
    f = ImageFont.truetype(FONT_FILE, 20, index=2)
    for hz, name in ((100, "100"), (1000, "1k"), (10000, "10k")):
        x = gx + round(graph_x(hz) * gw)
        d.line([x, gy, x, gy + gh], fill=grid)
        d.text((x, gy + gh + 16), name, font=f, fill=(176, 204, 214), anchor="mm")
    for db in (0, -12, -24):
        y = gy + round(graph_y(db) * gh)
        d.line([gx, y, gx + gw, y], fill=grid if db else (40, 104, 116))
    d.rounded_rectangle(box, radius=12, outline=(38, 118, 130))
    d.rectangle([0, 0, SW - 1, SH - 1], outline=(38, 118, 130))
    return im


def wordmark():
    crop = SRC.crop((700, 100, 1096, 148))
    alpha = crop.convert("L").point(lambda v: max(0, min(255, int((v - 50) * 1.9))))
    im = Image.new("RGBA", crop.size, (232, 246, 248, 0))
    im.putalpha(alpha)
    im = im.crop(im.getbbox())
    k = min(236 / im.width, 40 / im.height)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), (232, 246, 248, 0))
    out.alpha_composite(im, (4, (56 - im.height) // 2))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
    grey = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.15)
    r, g, b = C.multiply(ImageEnhance.Brightness(grey).enhance(1.5), Image.new("RGB", src.size, (185, 232, 240))).split()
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


def button(w, h, on, hue, fill_on, rim_off=(70, 118, 130)):
    """Dark glass, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (8, 26, 34)) + (255,),
                            outline=(hue if on else rim_off) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    save(side(), "side.png")
    for t in TYPES:
        save(curve_strip(t, 0.6, CYAN), "curve_a_%s.png" % t.lower())
        save(curve_strip(t, 0.4, VIOLET), "curve_b_%s.png" % t.lower())
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for on in (True, False):
        save(button(105, 56, on, CYAN, (8, 86, 98)), "bank_seg2_%s.png" % ("on" if on else "off"))
    save(button(216, 80, True, VIOLET, (92, 44, 160)), "bank_hold_on.png")
    save(button(216, 80, False, CYAN, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
