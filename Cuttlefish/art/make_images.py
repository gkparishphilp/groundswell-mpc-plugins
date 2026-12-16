#!/usr/bin/env python3
"""Draw Cuttlefish's Sounds mode tile and Track Edit icon (browser_images/) from the panel art.

    /usr/bin/python3 plugins/Cuttlefish/art/make_images.py      # needs Pillow (the system python has it)

soundsmode.png  270 x 110: the cuttlefish from plate-src.webp, softened and darkened a little, with the name in
                Avenir Next Heavy (the skin's typeface), white with a soft black glow, centred. Cuttlefish is an
                MPE instrument, so the name stays clear of the MPC's MPE badge (x 214-264, y 6-36).
trackedit.png   64 x 64: a close-up of the cuttlefish's iridescent body cut to a circle, with the white arrow
                (tools/skin_art.track_edit_icon).
Run it again after changing the plate; tools/build.py copies browser_images/ into Plugin Skins/.
"""
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(PROJECT, "..", "..", "tools"))
import skin_art  # noqa: E402

FONT_FILE = "/System/Library/Fonts/Avenir Next.ttc"   # build-time only: baked into the PNG
FONT_HEAVY = 8
W, H, K = 270, 110, 2                                  # drawn at 2x, scaled down at the end
CROP = (330, 120, 1410, 559)                           # the cuttlefish, close (2.46:1)
BADGE = (214, 6, 264, 36)                              # keep the name out of the MPE badge's corner


def tile(plate):
    w, h = W * K, H * K
    bg = plate.crop(CROP).resize((w, h), Image.LANCZOS).filter(ImageFilter.GaussianBlur(0.6 * K))
    bg = Image.blend(bg, Image.new("RGB", bg.size, (0, 0, 0)), 0.08).convert("RGBA")
    # a soft dark band behind the name, so the bright body does not fight the letters
    band = Image.new("L", (w, h), 0)
    ImageDraw.Draw(band).ellipse((w * 0.04, h * 0.22, w * 0.96, h * 0.80), fill=95)
    band = band.filter(ImageFilter.GaussianBlur(18 * K))
    shade = Image.new("RGBA", (w, h), (0, 6, 12, 0))
    shade.putalpha(band)
    bg.alpha_composite(shade)

    text = "Cuttlefish"
    size = 52 * K
    font = ImageFont.truetype(FONT_FILE, size, index=FONT_HEAVY)
    while font.getlength(text) > 0.80 * w:
        size -= 1
        font = ImageFont.truetype(FONT_FILE, size, index=FONT_HEAVY)
    cx, cy = w / 2, h / 2 + 2 * K
    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).text((cx, cy), text, font=font, fill=255, anchor="mm")
    glow = mask.filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.GaussianBlur(4 * K))
    glow = glow.point(lambda v: int(v * 0.72))
    bg.alpha_composite(Image.merge("RGBA", (Image.new("L", (w, h), 0),) * 3 + (glow,)))
    bg.alpha_composite(Image.merge("RGBA", (Image.new("L", (w, h), 255),) * 3 + (mask,)))

    out = bg.resize((W, H), Image.LANCZOS)
    corners = Image.new("L", (W * 4, H * 4), 0)
    ImageDraw.Draw(corners).rounded_rectangle((0, 0, W * 4 - 1, H * 4 - 1), radius=16, fill=255)
    out.putalpha(ImageChops.multiply(out.getchannel("A"), corners.resize((W, H), Image.LANCZOS)))

    bb = mask.getbbox()
    bb = tuple(round(v / K) for v in bb)
    clear = bb[2] <= BADGE[0] or bb[1] >= BADGE[3]
    return out, bb, clear


def main():
    plate = Image.open(os.path.join(HERE, "plate-src.webp")).convert("RGB")
    out_dir = os.path.join(PROJECT, "browser_images")
    os.makedirs(out_dir, exist_ok=True)

    t, bb, clear = tile(plate)
    path = os.path.join(out_dir, "soundsmode.png")
    t.save(path, optimize=True)
    print("wrote %s (270x110, %d KB; name at x %d-%d, y %d-%d = %d%% of the width; %s the MPE badge)"
          % (path, os.path.getsize(path) // 1024, bb[0], bb[2], bb[1], bb[3], round(100 * (bb[2] - bb[0]) / W),
             "clear of" if clear else "UNDER"))

    # the icon: the iridescent body, close up
    path = os.path.join(out_dir, "trackedit.png")
    _, info = skin_art.track_edit_icon(plate, path, focus=(0.45, 0.36), zoom=2.6)
    print("wrote %s (64x64; arrow glow %s, rim %s)" % (path, info["glow"], "ok" if info["edge_ok"] else "TOO GREY"))


if __name__ == "__main__":
    main()
