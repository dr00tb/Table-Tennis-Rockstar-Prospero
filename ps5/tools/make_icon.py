#!/usr/bin/env python3
"""Draw the title's 512x512 home-screen icon (sce_sys/icon0.png).

Original artwork made of plain shapes (a bat, a ball and a table edge), drawn
here so the repository carries no image taken from the game. Standard library
only.
"""
from pathlib import Path
import struct
import sys
import zlib

SIZE = 512
SCALE = 3  # supersampling per axis


def colour(x, y):
    """Colour of one sample point, x and y in 0..1."""
    # Background: dark blue, slightly lighter towards the top.
    r, g, b = 10 + 18 * (1 - y), 24 + 30 * (1 - y), 58 + 50 * (1 - y)
    # Table: green band with a white edge line.
    if y > 0.80:
        r, g, b = 22, 110, 72
    if 0.80 < y < 0.815:
        r, g, b = 240, 240, 240
    # Bat handle (drawn before the blade so the blade overlaps it).
    hx, hy = x - 0.40, y - 0.47
    along = (hx * -0.55 + hy * 0.835)       # axis pointing down-left
    across = (hx * 0.835 + hy * 0.55)
    if 0.20 < along < 0.42 and abs(across) < 0.045:
        r, g, b = 196, 148, 92
    # Bat blade.
    if (x - 0.43) ** 2 + ((y - 0.40) * 1.05) ** 2 < 0.235 ** 2:
        r, g, b = 200, 38, 44
    # Ball.
    if (x - 0.76) ** 2 + (y - 0.27) ** 2 < 0.062 ** 2:
        r, g, b = 250, 250, 245
    return r, g, b


def main():
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else \
        Path(__file__).resolve().parents[1] / 'sce_sys/icon0.png'
    rows = bytearray()
    step = 1.0 / (SIZE * SCALE)
    for py in range(SIZE):
        rows.append(0)  # filter: none
        for px in range(SIZE):
            total = [0.0, 0.0, 0.0]
            for sy in range(SCALE):
                for sx in range(SCALE):
                    sample = colour((px * SCALE + sx + 0.5) * step, (py * SCALE + sy + 0.5) * step)
                    for i in range(3):
                        total[i] += sample[i]
            rows += bytes(int(v / (SCALE * SCALE) + 0.5) for v in total) + b'\xff'

    def chunk(kind, data):
        body = kind + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body))

    png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', SIZE, SIZE, 8, 6, 0, 0, 0))
           + chunk(b'IDAT', zlib.compress(bytes(rows), 9)) + chunk(b'IEND', b''))
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(png)
    print(f'Wrote {output} ({len(png)} bytes)')


if __name__ == '__main__':
    main()
