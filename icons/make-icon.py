#!/usr/bin/env python3
"""Draws the launcher icon: a camera lens under a crescent moon on a night-blue
rounded square.

    python3 icons/make-icon.py      # -> icons/icon-80.png, icons/icon-64.png

The shape is the one the N9 stock icons share, measured from them: a
superellipse |x|^n + |y|^n = 1 with n = 2.75, 78 px wide on the 80 px canvas.
It is computed here, not copied from Nokia's theme.
"""
from PIL import Image, ImageDraw, ImageFilter

HERE = __file__.rsplit("/", 1)[0] if "/" in __file__ else "."
S = 4            # supersampling
N = 80 * S


def squircle_mask(size, width, n=2.75):
    m = Image.new("L", (size, size), 0)
    px = m.load()
    c = (size - 1) / 2.0
    a = width / 2.0
    for y in range(size):
        for x in range(size):
            u = abs(x - c) / a
            v = abs(y - c) / a
            px[x, y] = 255 if u ** n + v ** n <= 1.0 else 0
    return m


def main():
    bild = Image.new("RGBA", (N, N))
    d = ImageDraw.Draw(bild)
    # vertical gradient, deep blue to night violet
    for y in range(N):
        t = y / (N - 1)
        r = int(18 + 30 * t)
        g = int(30 + 10 * t)
        b = int(78 + 40 * t)
        d.line([(0, y), (N, y)], fill=(r, g, b, 255))
    # a few stars
    for (x, y, r) in [(16, 14, 1.2), (60, 12, 1.0), (68, 30, 1.3), (12, 34, 0.9), (40, 9, 0.8)]:
        d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=(255, 255, 240, 255))
    # crescent moon top left
    mond = Image.new("L", (N, N), 0)
    md = ImageDraw.Draw(mond)
    md.ellipse([16 * S, 15 * S, 36 * S, 35 * S], fill=255)
    md.ellipse([22 * S, 11 * S, 42 * S, 31 * S], fill=0)
    bild.paste((255, 226, 140, 255), (0, 0), mond)
    # lens: outer ring, dark glass, red highlight ring like the shutter
    cx, cy = 46 * S, 47 * S
    def kreis(r, **kw):
        d.ellipse([cx - r * S, cy - r * S, cx + r * S, cy + r * S], **kw)
    kreis(22, fill=(236, 238, 245, 255))
    kreis(18.5, fill=(232, 65, 47, 255))
    kreis(15, fill=(20, 22, 34, 255))
    kreis(9, fill=(40, 52, 96, 255))
    kreis(4.5, fill=(12, 14, 22, 255))
    d.ellipse([cx - 7 * S, cy - 9 * S, cx - 2 * S, cy - 4 * S], fill=(200, 215, 255, 200))

    maske = squircle_mask(N, 78 * S)
    bild.putalpha(maske)
    klein = bild.resize((80, 80), Image.LANCZOS)
    klein.save(HERE + "/icon-80.png")
    klein.resize((64, 64), Image.LANCZOS).save(HERE + "/icon-64.png")
    print("icon-80.png and icon-64.png written")


if __name__ == "__main__":
    main()
