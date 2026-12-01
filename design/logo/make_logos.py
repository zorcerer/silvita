#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Silvita logo concepts. Writes one SVG per concept and a preview sheet that
# shows each at full size and at Vita bubble sizes (round mask, 128 and 64 px).
#   python3 make_logos.py <out_dir> <font.ttf>
import io
import math
import sys

import resvg_py
from PIL import Image, ImageDraw, ImageFont

out, font_path = sys.argv[1], sys.argv[2]

DEFS = """
<defs>
  <radialGradient id="bg" cx="32%" cy="26%" r="85%">
    <stop offset="0" stop-color="#2b3d86"/>
    <stop offset="0.5" stop-color="#16204a"/>
    <stop offset="1" stop-color="#090d20"/>
  </radialGradient>
  <linearGradient id="silver" x1="0.1" y1="0" x2="0.9" y2="1">
    <stop offset="0" stop-color="#ffffff"/>
    <stop offset="0.38" stop-color="#d7dde8"/>
    <stop offset="0.52" stop-color="#9aa5b9"/>
    <stop offset="0.68" stop-color="#cfd6e2"/>
    <stop offset="1" stop-color="#f4f6fa"/>
  </linearGradient>
  <linearGradient id="cyan" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0" stop-color="#8ff0ff"/>
    <stop offset="1" stop-color="#3aa8ff"/>
  </linearGradient>
  <filter id="glow" x="-50%" y="-50%" width="200%" height="200%">
    <feGaussianBlur stdDeviation="18"/>
  </filter>
  <filter id="shadow" x="-30%" y="-30%" width="160%" height="160%">
    <feDropShadow dx="0" dy="10" stdDeviation="12" flood-color="#000000" flood-opacity="0.45"/>
  </filter>
</defs>
<rect width="512" height="512" fill="url(#bg)"/>
"""

# Rounded play triangle (vertices left-top, left-bottom, right).
PLAY = "M 212 148 Q 184 132 184 164 L 184 348 Q 184 380 212 364 L 372 272 Q 400 256 372 240 Z"


def svg(body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">{DEFS}{body}</svg>'


def silver_play():
    return svg(f"""
  <path d="{PLAY}" fill="url(#cyan)" opacity="0.55" filter="url(#glow)" transform="translate(6 14)"/>
  <path d="{PLAY}" fill="url(#silver)" filter="url(#shadow)"/>
  <path d="M 204 176 L 204 336" stroke="#ffffff" stroke-opacity="0.55" stroke-width="7" stroke-linecap="round"/>
""")


def orbit():
    cx, cy, r = 256, 256, 176

    def pt(deg):
        a = math.radians(deg)
        return cx + r * math.cos(a), cy + r * math.sin(a)

    x0, y0 = pt(-40)
    x1, y1 = pt(250)
    dx, dy = pt(-62)
    play = "M 222 186 Q 202 174 202 197 L 202 315 Q 202 338 222 326 L 330 266 Q 348 256 330 246 Z"
    return svg(f"""
  <path d="M {x0:.1f} {y0:.1f} A {r} {r} 0 1 1 {x1:.1f} {y1:.1f}" fill="none" stroke="url(#silver)"
        stroke-width="30" stroke-linecap="round" filter="url(#shadow)"/>
  <circle cx="{dx:.1f}" cy="{dy:.1f}" r="24" fill="url(#cyan)" opacity="0.6" filter="url(#glow)"/>
  <circle cx="{dx:.1f}" cy="{dy:.1f}" r="20" fill="url(#cyan)"/>
  <path d="{play}" fill="url(#silver)" filter="url(#shadow)"/>
""")


def s_ribbon():
    # Classic S from two arcs; the lower tail ends in a play arrow.
    return svg("""
  <path d="M 338 168 A 82 82 0 1 0 256 256 A 82 82 0 1 1 196 352" fill="none" stroke="url(#cyan)"
        stroke-width="56" stroke-linecap="round" opacity="0.45" filter="url(#glow)"/>
  <path d="M 338 168 A 82 82 0 1 0 256 256 A 82 82 0 1 1 196 352" fill="none" stroke="url(#silver)"
        stroke-width="52" stroke-linecap="round" filter="url(#shadow)"/>
  <path d="M 150 318 L 214 388 Q 222 398 210 402 L 128 420 Q 114 423 117 409 L 136 324 Q 140 310 150 318 Z"
        fill="url(#cyan)"/>
""")


def orbit_refined():
    cx, cy, r = 256, 256, 172

    def pt(deg, rad=r):
        a = math.radians(deg)
        return cx + rad * math.cos(a), cy + rad * math.sin(a)

    # Ring runs clockwise from -48 deg to 244 deg; the comet sits in the gap,
    # trailing three fading beads behind it along the same circle.
    x0, y0 = pt(-48)
    x1, y1 = pt(244)
    beads = ""
    for deg, size, op in [(256, 6, 0.35), (266, 9, 0.6), (277, 12, 0.85)]:
        bx, by = pt(deg)
        beads += f'<circle cx="{bx:.1f}" cy="{by:.1f}" r="{size}" fill="url(#cyan)" opacity="{op}"/>'
    hx, hy = pt(292)
    play = "M 224 178 Q 200 164 200 192 L 200 320 Q 200 348 224 334 L 342 268 Q 362 256 342 244 Z"
    return svg(f"""
  <circle cx="256" cy="256" r="{r}" fill="none" stroke="#ffffff" stroke-opacity="0.05" stroke-width="30"/>
  <path d="M {x0:.1f} {y0:.1f} A {r} {r} 0 1 1 {x1:.1f} {y1:.1f}" fill="none" stroke="url(#silver)"
        stroke-width="30" stroke-linecap="round" filter="url(#shadow)"/>
  {beads}
  <circle cx="{hx:.1f}" cy="{hy:.1f}" r="30" fill="url(#cyan)" opacity="0.7" filter="url(#glow)"/>
  <circle cx="{hx:.1f}" cy="{hy:.1f}" r="18" fill="url(#cyan)"/>
  <circle cx="{hx - 5:.1f}" cy="{hy - 5:.1f}" r="6" fill="#ffffff" opacity="0.8"/>
  <path d="{play}" fill="url(#cyan)" opacity="0.35" filter="url(#glow)" transform="translate(4 10)"/>
  <path d="{play}" fill="url(#silver)" filter="url(#shadow)"/>
""")


concepts = [("1-silver-play", "Silver Play", silver_play()), ("2-orbit", "Orbit", orbit()),
            ("3-s-ribbon", "S-ribbon", s_ribbon()), ("4-orbit-refined", "Orbit, refined", orbit_refined())]


def render(svg_text, size):
    png = resvg_py.svg_to_bytes(svg_string=svg_text, width=size, height=size)
    return Image.open(io.BytesIO(bytes(png))).convert("RGBA")


def bubble(img, size):
    small = img.resize((size, size), Image.LANCZOS)
    mask = Image.new("L", (size * 4, size * 4), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, size * 4 - 1, size * 4 - 1], fill=255)
    small.putalpha(mask.resize((size, size), Image.LANCZOS))
    return small


font = ImageFont.truetype(font_path, 26)
small_font = ImageFont.truetype(font_path, 16)
sheet = Image.new("RGB", (len(concepts) * 400 + 40, 600), (32, 34, 40))
d = ImageDraw.Draw(sheet)
for i, (slug, name, text) in enumerate(concepts):
    with open(f"{out}/{slug}.svg", "w") as f:
        f.write(text + "\n")
    big = render(text, 512)
    x = 20 + i * 400
    sheet.paste(big.resize((360, 360), Image.LANCZOS), (x + 20, 50))
    d.text((x + 20, 12), f"{i + 1}. {name}", font=font, fill=(235, 238, 245))
    b128, b64 = bubble(big, 128), bubble(big, 64)
    sheet.paste(b128, (x + 40, 440), b128)
    sheet.paste(b64, (x + 210, 472), b64)
    d.text((x + 40, 572), "128 px", font=small_font, fill=(160, 166, 180))
    d.text((x + 210, 572), "64 px", font=small_font, fill=(160, 166, 180))
sheet.save(f"{out}/concepts.png")
print(f"{out}/concepts.png")
