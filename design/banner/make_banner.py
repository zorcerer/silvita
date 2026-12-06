#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Silvita GitHub banner: logo + wordmark from banner.svg, with the player scene
# from banner.svg warped onto the screen of a real PS Vita photo.
#   python3 make_banner.py banner.svg <vita.png> <font.ttf> <out.png>
# Photo: "PlayStation-Vita-1101-FL.png" by Evan-Amos, public domain, Wikimedia Commons
#   https://commons.wikimedia.org/wiki/File:PlayStation-Vita-1101-FL.png
# The screen corners below are for that file at its full 5310x3240 size.
import io, sys
import numpy as np, resvg_py
from PIL import Image, ImageFilter

svg_path, photo_path, font, out = sys.argv[1:5]
svg = open(svg_path).read()
W, H = 2560, 1280

def render(text, w, h):
    png = resvg_py.svg_to_bytes(svg_string=text, width=w, height=h, font_files=[font], skip_system_fonts=True)
    return Image.open(io.BytesIO(bytes(png))).convert("RGBA")

head, rest = svg.split("<!-- vita -->", 1)
head = head.rsplit('<g transform="translate(145 38) scale(0.83)">', 1)[0]
scene = rest.split('<g clip-path="url(#screen)">', 1)[1].split("<!-- left controls -->", 1)[0]
scene = scene.rsplit("</g>", 1)[0]
defs = svg.split("<defs>", 1)[1].split("</defs>", 1)[0]

bg = render(head + "</svg>", W, H)
screen_svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="742 232 384 216" width="1920" height="1080" '
              f'preserveAspectRatio="none"><defs>{defs}</defs>{scene}</svg>')
screen = render(screen_svg, 1920, 1080)

photo = Image.open(photo_path).convert("RGBA")
quad = [(1450, 345), (4360, 1000), (3835, 2660), (900, 1970)]  # TL TR BR BL, screen corners in photo

def coeffs(dst, src):
    A, b = [], []
    for (x, y), (u, v) in zip(dst, src):
        A += [[x, y, 1, 0, 0, 0, -u * x, -u * y], [0, 0, 0, x, y, 1, -v * x, -v * y]]
        b += [u, v]
    return np.linalg.solve(np.array(A, float), np.array(b, float)).tolist()

sw, sh = screen.size
warped = screen.transform(photo.size, Image.PERSPECTIVE,
                          coeffs(quad, [(0, 0), (sw, 0), (sw, sh), (0, sh)]), Image.BICUBIC)
mask = Image.new("L", photo.size, 0)
from PIL import ImageDraw
ImageDraw.Draw(mask).polygon(quad, fill=255)
mask = mask.filter(ImageFilter.GaussianBlur(2))
warped.putalpha(mask)
dev = photo.copy()
dev.alpha_composite(warped)
# soft diagonal glare across the glass
yy, xx = np.mgrid[0:photo.height, 0:photo.width]
t = (xx / photo.width + yy / photo.height)
glare = np.clip((0.9 - t) * 90, 0, 34) * (np.asarray(mask) / 255)
g = np.zeros((photo.height, photo.width, 4), "uint8"); g[..., :3] = 255; g[..., 3] = glare.astype("uint8")
dev.alpha_composite(Image.fromarray(g, "RGBA"))

dw = 1320
dh = round(dev.height * dw / dev.width)
dev = dev.resize((dw, dh), Image.LANCZOS)
x, y = W - dw - 90, (H - dh) // 2 + 10
shadow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
sh_a = dev.getchannel("A").point(lambda a: int(a * 0.55))
blk = Image.new("RGBA", dev.size, (0, 0, 0, 255)); blk.putalpha(sh_a)
shadow.alpha_composite(blk, (x, y + 40))
shadow = shadow.filter(ImageFilter.GaussianBlur(36))
bg.alpha_composite(shadow)
bg.alpha_composite(dev, (x, y))
bg.convert("RGB").save(out, optimize=True)
