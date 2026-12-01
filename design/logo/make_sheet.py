#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Presentation sheet for the chosen Silvita mark (design/logo/4-orbit-refined.svg):
# lockup with wordmark, Vita bubble sizes, LiveArea start gate, light background.
#   python3 make_sheet.py <logo.svg> <font.ttf> <out.png>
import io
import sys

import resvg_py
from PIL import Image, ImageDraw, ImageFilter, ImageFont

svg_path, font_path, out = sys.argv[1:4]
svg = open(svg_path).read()


def render(size, transparent=False):
    text = svg
    if transparent:
        text = text.replace('<rect width="512" height="512" fill="url(#bg)"/>', "")
    png = resvg_py.svg_to_bytes(svg_string=text, width=size, height=size)
    return Image.open(io.BytesIO(bytes(png))).convert("RGBA")


def round_mask(img):
    s = img.width
    m = Image.new("L", (s * 4, s * 4), 0)
    ImageDraw.Draw(m).ellipse([0, 0, s * 4 - 1, s * 4 - 1], fill=255)
    img = img.copy()
    img.putalpha(m.resize((s, s), Image.LANCZOS))
    return img


def gradient(w, h, top, bottom):
    g = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(g)
    for y in range(h):
        t = y / max(1, h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3)))
    return g


F = lambda size: ImageFont.truetype(font_path, size)
W, H = 1400, 900
sheet = gradient(W, H, (14, 18, 40), (26, 34, 72))
d = ImageDraw.Draw(sheet)

# 1. Lockup: mark + wordmark + descriptor.
mark = render(300, transparent=True)
sheet.paste(mark, (70, 60), mark)
d.text((400, 120), "Silvita", font=F(128), fill=(238, 242, 250))
d.text((408, 270), "a client for Silo", font=F(40), fill=(150, 200, 245))

# 2. App icon at Vita bubble sizes.
d.text((70, 420), "Vita bubble", font=F(24), fill=(170, 178, 196))
x = 70
for size in (128, 96, 64):
    b = round_mask(render(size))
    sheet.paste(b, (x, 470 + (128 - size) // 2), b)
    d.text((x, 610), f"{size}px", font=F(18), fill=(140, 148, 166))
    x += size + 40

# 3. LiveArea start gate (280x158), shown at 2x.
gate = gradient(280, 158, (16, 22, 52), (34, 46, 96))
gm = render(116, transparent=True)
gate.paste(gm, (14, 21), gm)
gd = ImageDraw.Draw(gate)
gd.text((138, 58), "Silvita", font=F(36), fill=(238, 242, 250), anchor="lm")
gd.text((140, 96), "a client for Silo", font=F(15), fill=(150, 200, 245), anchor="lm")
d.text((520, 420), "LiveArea start gate", font=F(24), fill=(170, 178, 196))
sheet.paste(gate.resize((560, 316), Image.LANCZOS), (520, 470))

# 4. On a light background.
light = Image.new("RGB", (260, 300), (240, 242, 246))
lm = round_mask(render(160))
shadow = Image.new("RGBA", (200, 200), (0, 0, 0, 0))
ImageDraw.Draw(shadow).ellipse([20, 28, 180, 188], fill=(0, 0, 0, 70))
shadow = shadow.filter(ImageFilter.GaussianBlur(10))
light.paste(shadow, (30, 30), shadow)
light.paste(lm, (50, 40), lm)
ImageDraw.Draw(light).text((130, 240), "Silvita", font=F(34), fill=(30, 36, 60), anchor="mm")
d.text((1110, 420), "Light background", font=F(24), fill=(170, 178, 196))
sheet.paste(light, (1110, 470))

d.text((70, 850), "Mark: open silver ring with a cyan comet entering its gap, around a play triangle. "
       "Own artwork; no Silo logo elements.", font=F(18), fill=(130, 138, 160))
sheet.save(out)
print(out)
