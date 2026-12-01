#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Generates Silvita's icon and LiveArea images (own artwork, not Silo's logo).
# Output: 8-bit palette PNGs at the sizes the Vita expects; icon0 has no alpha
# (docs/PLATFORM_NOTES.md "Toolchain and packaging").
#   python3 tools/make_livearea.py <font.ttf> <out_dir>
import sys

from PIL import Image, ImageDraw, ImageFont

font_path, out = sys.argv[1], sys.argv[2]
BG_TOP = (24, 28, 38)
BG_BOTTOM = (44, 52, 70)
SILVER = (214, 220, 230)
ACCENT = (110, 190, 255)


def gradient(w, h):
    w, h = w * SS, h * SS
    img = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(img)
    for y in range(h):
        t = y / max(1, h - 1)
        c = tuple(int(BG_TOP[i] + (BG_BOTTOM[i] - BG_TOP[i]) * t) for i in range(3))
        d.line([(0, y), (w, y)], fill=c)
    return img


def mark(d, cx, cy, r):
    """A silver ring with a play triangle: a media player, nothing more."""
    cx, cy, r = cx * SS, cy * SS, r * SS
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=SILVER, width=max(2, r // 7))
    s = r * 0.55
    d.polygon([(cx - s * 0.45, cy - s * 0.75), (cx - s * 0.45, cy + s * 0.75), (cx + s * 0.85, cy)], fill=ACCENT)


SS = 4  # draw at 4x, downscale for smooth edges


def save(img, path):
    img = img.resize((img.width // SS, img.height // SS), Image.LANCZOS)
    img.convert("RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(
        path, optimize=True)


def text(d, xy, s, size, fill, anchor="la"):
    d.text((xy[0] * SS, xy[1] * SS), s, font=ImageFont.truetype(font_path, size * SS), fill=fill, anchor=anchor)


# icon0.png 128x128
img = gradient(128, 128)
mark(ImageDraw.Draw(img), 64, 64, 44)
save(img, f"{out}/icon0.png")

# pic0.png 960x544 (shown behind the LiveArea and in the app list preview)
img = gradient(960, 544)
d = ImageDraw.Draw(img)
mark(d, 480, 230, 110)
text(d, (480, 400), "Silvita", 56, SILVER, "mm")
text(d, (480, 450), "a client for Silo", 26, (160, 170, 185), "mm")
save(img, f"{out}/pic0.png")

# bg.png 840x500 (LiveArea background)
img = gradient(840, 500)
d = ImageDraw.Draw(img)
mark(d, 700, 360, 90)
save(img, f"{out}/bg.png")

# startup.png 280x158 (the "Start" gate)
img = gradient(280, 158)
d = ImageDraw.Draw(img)
mark(d, 60, 79, 38)
text(d, (115, 62), "Silvita", 34, SILVER, "lm")
text(d, (117, 98), "a client for Silo", 15, (160, 170, 185), "lm")
save(img, f"{out}/startup.png")

# In-app icon (borealis uses icon/icon.png)
img = gradient(128, 128)
mark(ImageDraw.Draw(img), 64, 64, 44)
img.resize((128, 128), Image.LANCZOS).save(f"{out}/icon.png")
