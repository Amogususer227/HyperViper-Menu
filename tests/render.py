"""Draws the .tsv files written by tests.cpp, as seen when looking at the menu."""
import re, sys
from PIL import Image, ImageDraw, ImageFont

S = 1500
for path in sys.argv[1:]:
    rows = [l.rstrip("\n").split("\t") for l in open(path, encoding="utf8")]
    img = Image.new("RGB", (720, 800), (60, 75, 90))
    d = ImageDraw.Draw(img)
    for r in sorted(rows, key=lambda r: (r[0] == "1", float(r[1]))):
        x, y, z, a, b, c = map(float, r[1:7])
        col = tuple(int(255 * float(v)) for v in r[7:10])
        cx, cy = 360 - y * S, 400 - z * S
        if r[0] == "0":
            d.rectangle([cx - b * S / 2, cy - c * S / 2, cx + b * S / 2, cy + c * S / 2], fill=col)
        else:
            text = re.sub("<[^>]*>", "", r[10])
            for size in range(80, 4, -1):
                f = ImageFont.truetype("arial.ttf", size)
                l, t, rr, bb = d.textbbox((0, 0), text, font=f)
                if rr - l <= a * S and size * 1.15 <= b * S: break
            d.text((cx, cy), text, font=f, fill=col, anchor="mm")
    img.save(path[:-4] + ".png")
