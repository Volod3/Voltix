#!/usr/bin/env python3
"""Voltix — конвертер файлів для приставки (консольний; є і веб-версія в tools/converter.html).

  python3 tools/convert.py image фото.jpg -o фото.vxi [--dither fs|atkinson|bayer|none] [--invert]
  python3 tools/convert.py video кліп.gif -o кліп.vxv [--fps 15]        (GIF / анімований WebP)
  python3 tools/convert.py frames кадри/*.png -o кліп.vxv [--fps 15]    (для відео: ffmpeg -i in.mp4 -vf fps=15 кадри/%04d.png)

Потрібен Pillow (pip install pillow). Формати описані в docs/FORMATS.md.
"""
import argparse, struct, sys

try:
    from PIL import Image, ImageOps, ImageSequence
except ImportError:
    sys.exit("Потрібен Pillow: pip install pillow")

W, H = 128, 64
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def fit(img, w=W, h=H, mode="fit"):
    img = img.convert("L")
    if mode == "stretch":
        return img.resize((w, h), Image.LANCZOS)
    if mode == "fill":
        return ImageOps.fit(img, (w, h), Image.LANCZOS)
    img.thumbnail((w, h), Image.LANCZOS)
    return img


def dither(img, method="fs", invert=False):
    w, h = img.size
    px = [[float(img.getpixel((x, y))) for x in range(w)] for y in range(h)]
    if invert:
        px = [[255 - v for v in r] for r in px]
    out = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            o = px[y][x]
            if method == "bayer":
                n = 255 if o > (BAYER[y & 3][x & 3] + 0.5) * 16 else 0
            elif method == "none":
                n = 255 if o > 127 else 0
            else:
                n = 255 if o > 127 else 0
                e = o - n
                if method == "atkinson":
                    for dx, dy in ((1, 0), (2, 0), (-1, 1), (0, 1), (1, 1), (0, 2)):
                        if 0 <= x + dx < w and y + dy < h:
                            px[y + dy][x + dx] += e / 8
                else:  # Floyd–Steinberg
                    for dx, dy, k in ((1, 0, 7), (-1, 1, 3), (0, 1, 5), (1, 1, 1)):
                        if 0 <= x + dx < w and y + dy < h:
                            px[y + dy][x + dx] += e * k / 16
            out[y][x] = 1 if n else 0
    return out


def pack_rows(bits):
    """1 = світиться; рядки, молодший біт — лівіший піксель (як XBM)."""
    h, w = len(bits), len(bits[0])
    rb = (w + 7) // 8
    data = bytearray(rb * h)
    for y in range(h):
        for x in range(w):
            if bits[y][x]:
                data[y * rb + x // 8] |= 1 << (x & 7)
    return bytes(data)


def vxi(img, method="fs", invert=False, mode="fit"):
    g = fit(img, mode=mode)
    bits = dither(g, method, invert)
    return b"VXI1" + struct.pack("<HH", g.size[0], g.size[1]) + pack_rows(bits)


def rle_xor(prev, cur):
    x = bytes(a ^ b for a, b in zip(prev, cur))
    if not any(x):
        return 2, b""
    out = bytearray()
    i = 0
    while i < len(x):
        v, n = x[i], 1
        while i + n < len(x) and x[i + n] == v and n < 255:
            n += 1
        out += bytes((n, v))
        i += n
    return 1, bytes(out)


def vxv(frames, fps=15, method="bayer", invert=False, keyframe_every=30):
    """Кадри: тип 0 — повний, 1 — XOR з попереднім + RLE, 2 — без змін.
    Повний кадр щонайменше кожні keyframe_every кадрів (для швидкої перемотки)."""
    out = bytearray()
    prev = None
    w = h = None
    n = 0
    for i, fr in enumerate(frames):
        g = fit(fr, mode="fill")
        w, h = g.size
        cur = pack_rows(dither(g, method, invert))
        if prev is None or i % keyframe_every == 0:
            t, d = 0, cur
        else:
            t, d = rle_xor(prev, cur)
            if len(d) >= len(cur):
                t, d = 0, cur
        out += struct.pack("<BH", t, len(d)) + d
        prev = cur
        n += 1
    return b"VXV1" + struct.pack("<HHBBI", w, h, fps, 0, n) + bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("kind", choices=["image", "video", "frames"])
    ap.add_argument("inputs", nargs="+")
    ap.add_argument("-o", "--out", required=True)
    ap.add_argument("--dither", default=None, choices=["fs", "atkinson", "bayer", "none"])
    ap.add_argument("--invert", action="store_true")
    ap.add_argument("--fps", type=int, default=15)
    ap.add_argument("--mode", default="fit", choices=["fit", "fill", "stretch"])
    a = ap.parse_args()
    if a.kind == "image":
        data = vxi(Image.open(a.inputs[0]), a.dither or "fs", a.invert, a.mode)
    elif a.kind == "video":
        im = Image.open(a.inputs[0])
        frames = [f.copy() for f in ImageSequence.Iterator(im)]
        data = vxv(frames, a.fps, a.dither or "bayer", a.invert)
    else:
        frames = [Image.open(p) for p in sorted(a.inputs)]
        data = vxv(frames, a.fps, a.dither or "bayer", a.invert)
    open(a.out, "wb").write(data)
    print(f"{a.out}: {len(data)} байт")


if __name__ == "__main__":
    main()
