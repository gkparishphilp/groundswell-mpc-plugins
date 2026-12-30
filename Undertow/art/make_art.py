#!/usr/bin/env python3
"""Cut Undertow's artwork (panel, tube, knob and logo by Groundswell) into the pictures of the banks layout.

    assets/bg.png               page backdrop: the panel's leather, lit from the right by the tube
    assets/side.png             the side panel: the tube standing upright
    assets/side_echo.png        the side panel of TIME: the screen the echo trail is drawn on
    assets/side_swirl.png       the side panel of SWIRL: the listener's head from above
    assets/tube.png             film strip, 16 heats, follows Level
    assets/echo_bar.png         film strip for one of the 64 echo bars: 3 colours x (dim, lit) x 16 widths
    assets/orbit.png            film strip, 64 positions, follows Orbit
    assets/wordmark.png         the logo, for the header
    assets/knob_uni.png, knob_bi.png, bank_seg*.png, bank_hold_*.png     in place of the kit's

Needs Pillow (on macOS /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Undertow/art/make_art.py && python3 tools/build.py plugins/Undertow
"""
import math
import os

from PIL import Image, ImageChops as C, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
SW, SH = 240, 544                       # the side panel
CREAM, CYAN, AMBER = (233, 223, 198), (63, 217, 227), (255, 176, 92)
FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"      # build-time only: baked into the PNGs


def font(size):
    return ImageFont.truetype(FONT_FILE, size, index=2)


def save(im, name):
    im.save(os.path.join(OUT, name), optimize=True)
    print("  %-22s %4d x %-5d %5d KB" % (name, im.width, im.height, os.path.getsize(os.path.join(OUT, name)) // 1024))


def supersampled(size, scale, painter):
    big = Image.new("RGBA", (size[0] * scale, size[1] * scale), (0, 0, 0, 0))
    painter(ImageDraw.Draw(big), scale)
    return big.resize(size, Image.LANCZOS)


SRC = Image.open(os.path.join(HERE, "background-src.png")).convert("RGB")


def leather(w, h):
    """The panel's texture, away from the tube, the screws and the frame."""
    return SRC.crop((70, 330, 70 + int(460 * w / h), 790)).resize((w, h), Image.LANCZOS)


def backdrop():
    im = leather(W, H)
    glow = Image.new("L", (W, H), 0)     # the tube's light falling across the panel
    ImageDraw.Draw(glow).ellipse([W - 330, 120, W + 60, H - 90], fill=120)
    glow = glow.filter(ImageFilter.GaussianBlur(110))
    tint = Image.new("RGB", (W, H), (255, 104, 24))
    return C.add(im, C.multiply(tint, Image.merge("RGB", (glow,) * 3)).point(lambda v: int(v * 0.55)))


def frame_edge(im):
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, SW - 1, SH - 1], outline=(92, 78, 62))
    d.rectangle([1, 1, SW - 2, SH - 2], outline=(20, 18, 16))
    return im


def side_tube():
    """The tube from the panel, turned a quarter so its guard rail faces the controls."""
    tube = SRC.crop((560, 62, 1230, 204)).rotate(-90, expand=True, resample=Image.BICUBIC)
    s = 520 / tube.height
    tube = tube.resize((round(tube.width * s * 1.28), 520), Image.LANCZOS)
    # The logo sits right under the rail in the original, so the glow stops dead there. Mirror the last of it outwards,
    # then fade the whole thing into the leather.
    ext = 44
    wide = Image.new("RGB", (tube.width + ext, tube.height))
    wide.paste(tube.crop((0, 0, ext, tube.height)).transpose(Image.Transpose.FLIP_LEFT_RIGHT), (0, 0))
    wide.paste(tube, (ext, 0))
    # The rail itself must not be mirrored: keep only its glow, softened.
    soft = wide.filter(ImageFilter.GaussianBlur(9))
    fade = Image.new("L", wide.size, 0)
    for x in range(ext + 16):
        fade.paste(255 if x < ext else int(255 * (1 - (x - ext) / 16)), (x, 0, x + 1, wide.height))
    wide.paste(soft, (0, 0), fade)
    tube = wide
    mask = Image.new("L", tube.size, 0)
    px = mask.load()
    for y in range(tube.height):
        v = min(1.0, y / 40.0, (tube.height - 1 - y) / 40.0)
        for x in range(tube.width):
            t = max(0.0, min(v, x / 60.0, (tube.width - 1 - x) / 30.0))
            px[x, y] = int(255 * t * t * (3 - 2 * t))
    im = leather(SW, SH)
    im.paste(tube, ((SW - tube.width) // 2 - 6, (SH - tube.height) // 2), mask)
    return im


def tube_strip(base, frames=16):
    """Frame 0 is the tube as painted; later frames add heat to its own glow."""
    r, _g, b = base.split()
    mask = C.subtract(r, b).point(lambda v: min(255, int(v * 2.2)))
    halo, core = mask.filter(ImageFilter.GaussianBlur(26)), mask.filter(ImageFilter.GaussianBlur(5))
    strip = Image.new("RGB", (SW, SH * frames))
    for i in range(frames):
        t, frame = i / (frames - 1), base.copy()
        for layer, tint, amount in ((halo, (255, 112, 30), 0.85), (core, (255, 196, 110), 0.65)):
            lit = Image.merge("RGB", (layer,) * 3).point(lambda v, k=t * amount: int(v * k))
            frame = C.add(frame, C.multiply(Image.new("RGB", base.size, tint), lit))
        strip.paste(frame_edge(frame), (0, i * SH))
    return strip


# The echo trail: 64 bars down the panel, each growing from the middle. Must match kEchoLevels / kEchoColours and
# the "art" entries on the TIME page in ui.json (see ui.json: x 1054, y 122 + 7 per bar, 180 x 6).
BAR_W, BAR_H, BAR_PITCH, BAR_TOP = 180, 6, 7, 46


def side_screen(heading):
    im = leather(SW, SH).convert("RGBA")
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([14, 38, SW - 15, BAR_TOP + 64 * BAR_PITCH + 6], radius=10, fill=(8, 10, 11), outline=(70, 60, 48))
    d.text((SW / 2, 20), heading, font=font(22), fill=CREAM, anchor="mm")
    return im


def side_echo():
    im = side_screen("ECHOES")
    d = ImageDraw.Draw(im)
    d.line([(SW / 2, BAR_TOP), (SW / 2, BAR_TOP + 64 * BAR_PITCH)], fill=(30, 44, 46))
    y = SH - 22
    d.text((66, y), "HEAD 1", font=font(22), fill=CYAN, anchor="mm")
    d.text((174, y), "HEAD 2", font=font(22), fill=AMBER, anchor="mm")
    return frame_edge(im.convert("RGB"))


def echo_bars(levels=16):
    strip = Image.new("RGBA", (BAR_W, BAR_H * 3 * 2 * levels), (0, 0, 0, 0))
    for f in range(3 * 2 * levels):
        colour, within = divmod(f, 2 * levels)
        level, lit = within % levels, within >= levels
        hue = (CYAN, AMBER, (178, 214, 190))[colour]
        body = tuple(int(c + (255 - c) * 0.55) for c in hue) if lit else hue
        half = max(1.5, level / (levels - 1) * BAR_W / 2)

        def paint(d, sc, half=half, body=body, lit=lit):
            m = BAR_W / 2
            d.rounded_rectangle([(m - half) * sc, 1 * sc, (m + half) * sc - 1, (BAR_H - 1) * sc], radius=2 * sc,
                                fill=body + (255 if lit else 185,))
        strip.alpha_composite(supersampled((BAR_W, BAR_H), 4, paint), (0, f * BAR_H))
    return strip


RING, ORBIT_W, POSITIONS = 78, 192, 32


def side_swirl():
    im = side_screen("ORBIT")
    cx, cy = SW / 2, SH / 2

    def paint(d, sc):
        def oval(x, y, rx, ry, **k):
            d.ellipse([(x - rx) * sc, (y - ry) * sc, (x + rx) * sc, (y + ry) * sc], **k)
        oval(cx, cy, RING, RING, outline=(70, 96, 98, 255), width=2 * sc)
        for s in (-1, 1):
            oval(cx + s * 33, cy, 7, 12, fill=(96, 88, 74, 255))                      # ears
        d.polygon([((cx - 9) * sc, (cy - 33) * sc), ((cx + 9) * sc, (cy - 33) * sc), (cx * sc, (cy - 50) * sc)],
                  fill=(150, 138, 116, 255))                                          # nose: straight ahead
        oval(cx, cy, 32, 38, fill=(62, 56, 48, 255), outline=(150, 138, 116, 255), width=2 * sc)
    im.alpha_composite(supersampled((SW, SH), 3, paint))
    d = ImageDraw.Draw(im)
    d.text((cx, cy - 128), "FRONT", font=font(22), fill=CREAM, anchor="mm")
    d.text((cx, cy + 128), "BEHIND", font=font(22), fill=CREAM, anchor="mm")
    return frame_edge(im.convert("RGB"))


def orbit_strip():
    """0..31: k/32 of a turn clockwise from the front, the tail behind a clockwise turn; 32..63 the other way."""
    n, c = 2 * POSITIONS, ORBIT_W / 2
    strip = Image.new("RGBA", (ORBIT_W, ORBIT_W * n), (0, 0, 0, 0))
    for f in range(n):
        k, sign = f % POSITIONS, (1 if f < POSITIONS else -1)

        def paint(d, sc, k=k, sign=sign):
            def dot(a, r, fill):
                a = 2 * math.pi * a / POSITIONS
                x, y = c + RING * math.sin(a), c - RING * math.cos(a)
                d.ellipse([(x - r) * sc, (y - r) * sc, (x + r) * sc, (y + r) * sc], fill=fill)
            for back in range(6, 0, -1):
                dot(k - sign * back * 0.3, 9 - back, CYAN + (150 - 22 * back,))
            dot(k, 10, CYAN + (255,))
            dot(k, 4.5, (225, 252, 255, 255))
        frame = supersampled((ORBIT_W, ORBIT_W), 3, paint)
        strip.alpha_composite(Image.alpha_composite(frame.filter(ImageFilter.GaussianBlur(4)), frame), (0, f * ORBIT_W))
    return strip


def wordmark():
    """The logo's letters lifted off the panel."""
    crop = SRC.crop((702, 203, 1092, 245))
    alpha = crop.convert("L").point(lambda v: max(0, min(255, int((v - 70) * 1.7))))
    im = Image.new("RGBA", crop.size, CREAM + (0,))
    im.putalpha(alpha)
    im = im.resize((248, round(248 * crop.height / crop.width)), Image.LANCZOS)
    out = Image.new("RGBA", (252, 56), CREAM + (0,))
    out.alpha_composite(im, (2, (56 - im.height) // 2 + 1))
    return out


def knob_strip(bipolar, frame=90, knob=62, arc_r=40, arc_w=4, n=127, ss=4):
    src = Image.open(os.path.join(HERE, "knob_small.webp")).convert("RGBA")
    r, g, b, a = src.split()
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


def button(w, h, on, hue, fill_on):
    """The panel's pills: a dark body, lit round the edge when on."""
    def paint(d, sc):
        d.rounded_rectangle([4 * sc, 4 * sc, (w - 4) * sc, (h - 4) * sc], radius=min(22, h // 2 - 4) * sc,
                            fill=(fill_on if on else (24, 23, 22)) + (255,),
                            outline=(hue if on else (104, 94, 78)) + (255,), width=(3 if on else 2) * sc)
    im = supersampled((w, h), 4, paint)
    return Image.alpha_composite(im.filter(ImageFilter.GaussianBlur(3)), im) if on else im


def main():
    os.makedirs(OUT, exist_ok=True)
    save(backdrop(), "bg.png")
    tube = side_tube()
    save(frame_edge(tube.copy()), "side.png")
    save(tube_strip(tube).quantize(256, dither=Image.Dither.FLOYDSTEINBERG).convert("RGB"), "tube.png")
    save(side_echo(), "side_echo.png")
    save(echo_bars(), "echo_bar.png")
    save(side_swirl(), "side_swirl.png")
    save(orbit_strip(), "orbit.png")
    save(wordmark(), "wordmark.png")
    save(knob_strip(False), "knob_uni.png")
    save(knob_strip(True), "knob_bi.png")
    for n, w in ((2, 105), (3, 68), (4, 49)):
        for on in (True, False):
            save(button(w, 56, on, CYAN, (10, 58, 64)), "bank_seg%d_%s.png" % (n, "on" if on else "off"))
    save(button(216, 80, True, (255, 176, 92), (176, 66, 8)), "bank_hold_on.png")      # a throw lights like the tube
    save(button(216, 80, False, CYAN, (0, 0, 0)), "bank_hold_off.png")


if __name__ == "__main__":
    main()
