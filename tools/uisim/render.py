#!/usr/bin/env python3
"""Перетворює out/*.bin (буфер SH1106 1024 байти) у PNG і складає аркуш contact.png."""
import sys, glob, os
from PIL import Image, ImageDraw
S = 3
files = sorted(glob.glob("out/*.bin"), key=os.path.getmtime)
if len(sys.argv) > 1:
    files = [f for f in files if any(k in os.path.basename(f) for k in sys.argv[1:])]
imgs = []
for fn in files:
    b = open(fn, "rb").read()
    im = Image.new("RGB", (128, 64), (0, 0, 0))
    px = im.load()
    for page in range(8):
        for x in range(128):
            v = b[page * 128 + x]
            for bit in range(8):
                if v >> bit & 1:
                    px[x, page * 8 + bit] = (140, 230, 255)
    im = im.resize((128 * S, 64 * S), Image.NEAREST)
    im.save(fn[:-4] + ".png")
    imgs.append((os.path.basename(fn)[:-4], im))
cols = 3
rows = (len(imgs) + cols - 1) // cols
sheet = Image.new("RGB", (cols * (128 * S + 8), rows * (64 * S + 20)), (40, 40, 48))
d = ImageDraw.Draw(sheet)
for i, (n, im) in enumerate(imgs):
    x, y = (i % cols) * (128 * S + 8), (i // cols) * (64 * S + 20)
    sheet.paste(im, (x, y + 16)); d.text((x + 2, y + 2), n, fill=(255, 255, 255))
sheet.save("out/contact.png")
print(len(imgs), "frames -> out/contact.png")
