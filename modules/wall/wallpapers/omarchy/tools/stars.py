#!/usr/bin/env python3
"""Packs the Yale Bright Star Catalog into stars.png, the Omarchy wallpaper's star data.

    tools/stars.py <bsc5.dat or bsc5.dat.gz> <out.png>

The catalog (Hoffleit and Warren, 5th revised edition, 1991; public domain) comes from
http://tdc-www.harvard.edu/catalogs/bsc5.html (bsc5.dat.gz). Every star with a visual
magnitude, brightest first, two texels a star, 128 stars a row of a 256-wide RGB PNG:

    texel 2k:     R, G = right ascension (J2000) * 65535 / 360, high and low byte
                  B    = declination (J2000) + 90, * 65535 / 180, high byte
    texel 2k + 1: R    = declination, low byte
                  G    = (V magnitude + 2) * 25    (255: no star)
                  B    = (B-V color + 0.5) * 100

The engine loads it like any picture (its rows bottom up); the wallpaper reads it with
texelFetch. Needs Python with Pillow."""
import gzip
import math
import sys

from PIL import Image


def stars(path):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rt", encoding="latin-1") as f:
        for line in f:
            line = line.rstrip("\n").ljust(197)
            vmag, rah = line[102:107].strip(), line[75:77].strip()
            if not vmag or not rah:
                continue  # (a few entries are novae or galaxies with no position or brightness)
            ra = (int(rah) + int(line[77:79]) / 60 + float(line[79:83]) / 3600) * 15
            dec = int(line[84:86]) + int(line[86:88]) / 60 + int(line[88:90]) / 3600
            if line[83] == "-":
                dec = -dec
            bv = line[109:114].strip()
            yield float(vmag), ra, dec, float(bv) if bv else 0.6


def main(src, out):
    found = sorted(stars(src))
    per_row = 128
    rows = math.ceil(len(found) / per_row)
    img = Image.new("RGB", (per_row * 2, rows), (0, 255, 0))  # (magnitude 255: no star)
    px = img.load()
    for k, (mag, ra, dec, bv) in enumerate(found):
        r = round(ra / 360 * 65535) % 65536
        d = round((dec + 90) / 180 * 65535)
        x, y = (k % per_row) * 2, k // per_row
        px[x, y] = (r >> 8, r & 255, d >> 8)
        px[x + 1, y] = (d & 255, max(0, min(254, round((mag + 2) * 25))), max(0, min(255, round((bv + 0.5) * 100))))
    img.save(out, optimize=True)
    print(f"{len(found)} stars, {img.width}x{img.height}: {out}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__.split("\n\n")[1])
    main(sys.argv[1], sys.argv[2])
