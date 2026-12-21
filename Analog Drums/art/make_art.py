#!/usr/bin/env python3
"""Cut Analog Drums' page pictures from art/source.webp (the "Drum Synth Depths" painting, 1658 x 949).

    assets/bg.png        1280 x 628  the whole scene, dimmed and softened: the backdrop behind the banks
    assets/side.png      240 x 544   the right-hand reef column with the fish swimming in it
    assets/wordmark.png  at most 252 x 56, the painted TRIGGERFISH logo, keyed out of the water

Needs Pillow (on macOS the system /usr/bin/python3 has it). Run it, then build:
    /usr/bin/python3 plugins/Analog\ Drums/art/make_art.py && python3 tools/build.py plugins/Analog\ Drums --desktop
"""
import os

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets")

FISH = (612, 208, 1022, 452)          # the fish, with a little water around it
REEF_COLUMN = (1240, 0, 1658, 949)    # light rays at the top, coral at the bottom; 0.44 wide per tall, as the panel
LOGO = (490, 18, 1180, 150)           # the painted name and its swash


def cover(im, w, h, anchor_y=0.5):
    """Scale to cover w x h and crop, keeping anchor_y (0 top .. 1 bottom) in view."""
    s = max(w / im.width, h / im.height)
    im = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS)
    x = (im.width - w) // 2
    y = round((im.height - h) * anchor_y)
    return im.crop((x, y, x + w, y + h))


def feathered(size, inset):
    """An elliptical mask that fades out over `inset` pixels."""
    m = Image.new("L", size, 0)
    ImageDraw.Draw(m).ellipse((inset, inset, size[0] - inset, size[1] - inset), fill=255)
    return m.filter(ImageFilter.GaussianBlur(inset / 2))


def main():
    src = Image.open(os.path.join(HERE, "source.webp")).convert("RGB")
    os.makedirs(OUT, exist_ok=True)

    # Backdrop: the lower part of the scene (the logo stays out of the header), soft and dark so the
    # banks and their text read over it.
    bg = cover(src, 1280, 628, anchor_y=1.0)
    bg = bg.filter(ImageFilter.GaussianBlur(6))
    bg = ImageEnhance.Brightness(bg).enhance(0.42)
    bg.save(os.path.join(OUT, "bg.png"), optimize=True)

    # Side panel: the reef column, with the fish moved in where the water is empty.
    side = cover(src.crop(REEF_COLUMN), 240, 544)
    side = ImageEnhance.Brightness(side).enhance(0.9)
    fish = src.crop(FISH)
    fw = 232
    fish = fish.resize((fw, round(fish.height * fw / fish.width)), Image.LANCZOS)
    side.paste(fish, ((240 - fw) // 2, 150), feathered(fish.size, 14))
    side.save(os.path.join(OUT, "side.png"), optimize=True)

    # Wordmark: the logo is bright on dark water, so its brightness is its alpha.
    logo = src.crop(LOGO)
    s = min(252 / logo.width, 56 / logo.height)
    logo = logo.resize((round(logo.width * s), round(logo.height * s)), Image.LANCZOS)
    lum = logo.convert("L")
    alpha = lum.point(lambda v: max(0, min(255, (v - 70) * 3)))
    rgba = ImageEnhance.Brightness(logo).enhance(1.15).convert("RGBA")
    rgba.putalpha(alpha)
    mark = Image.new("RGBA", (252, 56), (0, 0, 0, 0))     # the header slot's exact size
    mark.paste(rgba, ((252 - rgba.width) // 2, (56 - rgba.height) // 2))
    mark.save(os.path.join(OUT, "wordmark.png"), optimize=True)

    print("wrote bg.png, side.png and wordmark.png (%d x %d) in %s" % (rgba.width, rgba.height, os.path.normpath(OUT)))


if __name__ == "__main__":
    main()
