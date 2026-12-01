#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Generates Silvita's Vita icon and LiveArea images from the Orbit mark
# (design/logo/4-orbit-refined.svg; own artwork, not Silo's logo).
# Output: 8-bit palette PNGs at the sizes the Vita expects; icon0 has no alpha
# (docs/PLATFORM_NOTES.md "Toolchain and packaging"). Needs Pillow and resvg-py.
#   python3 tools/make_livearea.py <logo.svg> <font.ttf> <sce_sys_dir> <in_app_icon.png>
import io
import sys

import resvg_py
from PIL import Image, ImageDraw, ImageFont

svg_path, font_path, out, app_icon = sys.argv[1:5]
SVG = open(svg_path).read()
BG_RECT = '<rect width="512" height="512" fill="url(#bg)"/>'
TOP, BOTTOM = (14, 18, 40), (34, 46, 96)
WHITE, CYAN = (238, 242, 250), (150, 200, 245)


def mark(size, with_background):
    text = SVG if with_background else SVG.replace(BG_RECT, "")
    png = resvg_py.svg_to_bytes(svg_string=text, width=size, height=size)
    return Image.open(io.BytesIO(bytes(png))).convert("RGBA")


def gradient(w, h):
    img = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(img)
    for y in range(h):
        t = y / max(1, h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(TOP[i] + (BOTTOM[i] - TOP[i]) * t) for i in range(3)))
    return img


def font(size):
    return ImageFont.truetype(font_path, size)


def save_indexed(img, path):
    img.convert("RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(
        path, optimize=True)


def paste(base, img, xy):
    base.paste(img, xy, img)


# icon0.png 128x128, no alpha: the mark on its own background (the system
# draws it inside the round bubble).
save_indexed(mark(128, True), f"{out}/icon0.png")

# pic0.png 960x544: preview behind the LiveArea and in the app list.
img = gradient(960, 544)
paste(img, mark(280, False), (340, 70))
d = ImageDraw.Draw(img)
d.text((480, 410), "Silvita", font=font(64), fill=WHITE, anchor="mm")
d.text((480, 468), "a client for Silo", font=font(28), fill=CYAN, anchor="mm")
save_indexed(img, f"{out}/pic0.png")

# bg.png 840x500: LiveArea background, mark at the right.
img = gradient(840, 500)
paste(img, mark(300, False), (500, 170))
save_indexed(img, f"{out}/bg.png")

# startup.png 280x158: the start gate (mark + wordmark).
img = gradient(280, 158)
paste(img, mark(116, False), (14, 21))
d = ImageDraw.Draw(img)
d.text((138, 62), "Silvita", font=font(36), fill=WHITE, anchor="lm")
d.text((140, 100), "a client for Silo", font=font(15), fill=CYAN, anchor="lm")
save_indexed(img, f"{out}/startup.png")

# In-app icon (borealis icon/icon.png), RGBA.
mark(128, True).save(app_icon)
