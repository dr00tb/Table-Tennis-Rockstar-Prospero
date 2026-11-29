#!/usr/bin/env python3
"""Draw the title's 512x512 home-screen icon (sce_sys/icon0.png).

Original artwork: a 1970s sports-badge take on a table tennis ball emblem
(arched title banner, crossed bats, three stars) over swooping stripes.
It carries no image, logo or trademark taken from the game or its publisher.

    ps5/tools/make_icon.py [OUTPUT.png]

Needs `rsvg-convert` (librsvg) and Pillow, and looks best with the Inter and
Departure Mono fonts installed; other sans-serif and monospace fonts are used
when they are missing. The PNG is committed, so this only has to run when the
artwork changes.
"""
from pathlib import Path
import math
import subprocess
import sys

from PIL import ImageFont

NAVY, CREAM, RED = '#172443', '#f6eedb', '#e4572e'
WOOD, GRIP = '#dba867', '#2b3a5c'
STRIPES = ['#e4572e', '#f3a712', '#f1e3c0', '#2a9d8f', '#1f6f8b']
TITLE_FONT = ('Inter Display, Inter, DejaVu Sans, sans-serif', 900,
              ['/usr/share/fonts/inter/InterVariable.ttf', '/usr/share/fonts/TTF/DejaVuSans-Bold.ttf'])
LEGEND_FONT = ('Departure Mono, DejaVu Sans Mono, monospace', 400,
               ['/usr/share/fonts/OTF/DepartureMono-Regular.otf', '/usr/share/fonts/TTF/DejaVuSansMono.ttf'])


def advances(text, font, size):
    """Width of each character, for spacing letters along an arc."""
    for path in font[2]:
        try:
            face = ImageFont.truetype(path, 200)
            if font[1] >= 900:
                try:
                    face.set_variation_by_name('Black')
                except (OSError, ValueError):
                    pass
            return [face.getlength(c) * size / 200 for c in text]
        except OSError:
            continue
    return [size * 0.62] * len(text)


def arc_text(text, cx, cy, radius, font, size, spacing, fill):
    """Letters set upright along the top of a circle, centred on 12 o'clock.

    Placed one by one: librsvg does not lay text out on a path.
    """
    widths = advances(text, font, size)
    total = sum(widths) + spacing * (len(text) - 1)
    at = -total / 2
    out = []
    for char, width in zip(text, widths):
        angle = (at + width / 2) / radius  # radians from 12 o'clock
        x = cx + radius * math.sin(angle)
        y = cy - radius * math.cos(angle)
        if char != ' ':
            out.append(
                f'<text x="{x:.2f}" y="{y:.2f}" transform="rotate({math.degrees(angle):.2f} {x:.2f} {y:.2f})" '
                f'font-family="{font[0]}" font-weight="{font[1]}" font-size="{size}" fill="{fill}" '
                f'text-anchor="middle">{char}</text>')
        at += width + spacing
    return '\n    '.join(out)


def arc(cx, cy, radius, degrees):
    """Path of an arc centred on 12 o'clock spanning `degrees`."""
    half = math.radians(degrees / 2)
    x0, x1 = cx - radius * math.sin(half), cx + radius * math.sin(half)
    y = cy - radius * math.cos(half)
    return f'M {x0:.2f} {y:.2f} A {radius} {radius} 0 {1 if degrees > 180 else 0} 1 {x1:.2f} {y:.2f}'


def bat(x, y, degrees, rubber):
    """A bat with its blade centred on x,y, handle pointing down before rotation.

    One piece of wood from the top of the blade to the end of the handle; the
    rubber covers the blade down to a shallow curve above the neck, and the
    grip is a dark sleeve with a small window cut out near its end (where a
    real handle has its lens), showing the wood.
    """
    # Proportions of a real bat: the blade is about as wide as it is tall, the
    # rubber covers nearly all of it, and the handle is slim and shorter than
    # the blade. Only a small wedge of wood shows between rubber and grip.
    wood = ('M -9 90 Q -9 94 -5.5 94 L 5.5 94 Q 9 94 9 90 L 6.5 57 C 6.5 50, 13 45, 19 39.5 '
            'A 41 44 0 1 0 -19 39.5 C -13 45, -6.5 50, -6.5 57 Z')
    sheet = 'M 22.6 36.7 A 41 44 0 1 0 -22.6 36.7 Q 0 44.5 22.6 36.7 Z'
    grip = ('M -9 90 Q -9 94 -5.5 94 L 5.5 94 Q 9 94 9 90 L 6.6 57.5 Q 0 54.5 -6.6 57.5 Z '
            'M -2.9 79 L -2.9 84 A 2.9 2.9 0 0 0 2.9 84 L 2.9 79 A 2.9 2.9 0 0 0 -2.9 79 Z')
    return (f'<g transform="translate({x} {y}) rotate({degrees}) scale(1.12)" stroke="{NAVY}" stroke-width="3.2" '
            f'stroke-linejoin="round">\n'
            f'      <path d="{wood}" fill="{WOOD}"/>\n'
            f'      <path d="{sheet}" fill="{rubber}"/>\n'
            f'      <path d="{grip}" fill="{GRIP}" fill-rule="evenodd" stroke-width="2.5"/>\n'
            f'    </g>')


def svg():
    cx, cy = 256, 272  # emblem centre; the ball sits a little higher
    stripes = '\n      '.join(
        f'<path d="M -40 {486 - 44 * i} C 120 {316 - 44 * i}, 300 {536 - 44 * i}, 560 {316 - 44 * i}" '
        f'stroke="{colour}" stroke-width="45"/>' for i, colour in enumerate(STRIPES))
    star = 'M0,-13 L3.8,-4.2 13,-4 5.9,2 8.2,11.5 0,6.4 -8.2,11.5 -5.9,2 -13,-4 -3.8,-4.2Z'
    stars = '\n      '.join(f'<path d="{star}" transform="translate({x} {y}) scale(0.85)"/>'
                            for x, y in ((210, 368), (256, 377), (302, 368)))
    return f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <defs>
    <pattern id="dots" width="9" height="9" patternUnits="userSpaceOnUse" patternTransform="rotate(45)">
      <circle cx="4.5" cy="4.5" r="1.7" fill="#0d1526"/>
    </pattern>
    <radialGradient id="ball" cx="38%" cy="30%" r="80%">
      <stop offset="0" stop-color="#fffaf0"/>
      <stop offset="0.62" stop-color="#f4ead3"/>
      <stop offset="1" stop-color="#d9c9a6"/>
    </radialGradient>
    <clipPath id="frame"><rect width="512" height="512"/></clipPath>
  </defs>
  <g clip-path="url(#frame)">
    <rect width="512" height="512" fill="{NAVY}"/>
    <g fill="none">
      {stripes}
    </g>
    <rect width="512" height="512" fill="url(#dots)" opacity="0.16"/>

    <circle cx="268" cy="270" r="206" fill="#0d1526" opacity="0.55"/>
    <circle cx="256" cy="256" r="206" fill="url(#ball)"/>
    <circle cx="256" cy="256" r="206" fill="none" stroke="#0d1526" stroke-width="5"/>

    {arc_text('RECOMPILED', cx, cy, 168, LEGEND_FONT, 21, 9, NAVY)}

    <circle cx="{cx}" cy="{cy}" r="124" fill="none" stroke="{NAVY}" stroke-width="7"/>

    <path d="{arc(cx, cy, 128, 176)}" fill="none" stroke="{NAVY}" stroke-width="50" stroke-linecap="round"/>
    {arc_text('TABLE TENNIS', cx, cy, 115, TITLE_FONT, 38, 3, CREAM)}

    {bat(223, 250, -34, NAVY)}
    {bat(289, 250, 34, RED)}

    <g fill="{NAVY}">
      {stars}
    </g>
  </g>
</svg>
'''


def main():
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else \
        Path(__file__).resolve().parents[1] / 'sce_sys' / 'icon0.png'
    subprocess.run(['rsvg-convert', '-w', '512', '-h', '512', '-o', str(output)],
                   input=svg().encode(), check=True)
    print(f'Wrote {output}')


if __name__ == '__main__':
    main()
