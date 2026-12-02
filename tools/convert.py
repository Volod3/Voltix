#!/usr/bin/env python3
"""GameOS — конвертер картинок і відео для приставки Voltix (є і веб-версія: tools/converter.html).

  python3 tools/convert.py фото.jpg                    → фото.vxi (картинка 128×64, 1 біт)
  python3 tools/convert.py кліп.mp4 --fps 12           → кліп.vxv (відео; mp4/mov/avi/mkv/webm — через ffmpeg)
  python3 tools/convert.py анімація.gif                → анімація.vxv
  python3 tools/convert.py *.jpg *.png                 → кілька файлів одразу
  python3 tools/convert.py кліп.mp4 --send 192.168.1.37  → одразу залити на приставку (Wi-Fi, веб-меню)

  --dither fs|atkinson|bayer|none   візерунок відтінків (за замовчуванням: фото — fs, відео — bayer)
  --mode fit|fill|stretch           вписати / заповнити (обрізати) / розтягнути
  --invert                          інвертувати;  --start 5 --len 20  уривок відео (секунди)

Потрібен Pillow (pip install pillow); для mp4 тощо — ffmpeg. Формати: docs/FORMATS.md.
"""
import argparse, os, shutil, struct, subprocess, sys, tempfile, uuid, urllib.request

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


VIDEO_EXT = {".mp4", ".mov", ".avi", ".mkv", ".webm", ".m4v", ".flv", ".wmv", ".mpg", ".mpeg", ".3gp"}


def video_frames_ffmpeg(path, fps, start=None, length=None):
    """Кадри відео через ffmpeg (вже зменшені до 128×64 з полями чи обрізкою робить fit)."""
    if not shutil.which("ffmpeg"):
        sys.exit("Для відео потрібен ffmpeg (Arch: sudo pacman -S ffmpeg; Ubuntu: sudo apt install ffmpeg)")
    tmp = tempfile.mkdtemp(prefix="gameos_")
    cmd = ["ffmpeg", "-loglevel", "error"]
    if start: cmd += ["-ss", str(start)]
    cmd += ["-i", path]
    if length: cmd += ["-t", str(length)]
    cmd += ["-vf", f"fps={fps},scale=256:-1", os.path.join(tmp, "%05d.png")]
    subprocess.run(cmd, check=True)
    names = sorted(os.listdir(tmp))
    frames = [Image.open(os.path.join(tmp, n)).copy() for n in names]
    shutil.rmtree(tmp, ignore_errors=True)
    return frames


def send(host, path, folder):
    """Залити файл на приставку через веб-меню (POST /api/fs/upload)."""
    b = uuid.uuid4().hex
    data = open(path, "rb").read()
    body = (f"--{b}\r\nContent-Disposition: form-data; name=\"file\"; filename=\"{os.path.basename(path)}\"\r\n"
            f"Content-Type: application/octet-stream\r\n\r\n").encode() + data + f"\r\n--{b}--\r\n".encode()
    url = f"http://{host}/api/fs/upload?path={folder}"
    req = urllib.request.Request(url, data=body, headers={"Content-Type": f"multipart/form-data; boundary={b}"})
    with urllib.request.urlopen(req, timeout=60) as r:
        print(f"  → {host}{folder}/{os.path.basename(path)} ({r.status})")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inputs", nargs="+", help="файли (або старий синтаксис: image|video|frames файли)")
    ap.add_argument("-o", "--out", help="вихідний файл (для одного входу)")
    ap.add_argument("--dither", default=None, choices=["fs", "atkinson", "bayer", "none"])
    ap.add_argument("--invert", action="store_true")
    ap.add_argument("--fps", type=int, default=12)
    ap.add_argument("--mode", default=None, choices=["fit", "fill", "stretch"])
    ap.add_argument("--start", type=float, default=None)
    ap.add_argument("--len", type=float, default=None)
    ap.add_argument("--send", metavar="IP", help="IP приставки або gameos.local — залити одразу")
    a = ap.parse_args()
    ins = a.inputs
    kind = None
    if ins[0] in ("image", "video", "frames"):
        kind, ins = ins[0], ins[1:]
    if kind == "frames":
        frames = [Image.open(p) for p in sorted(ins)]
        out = a.out or "video.vxv"
        open(out, "wb").write(vxv(frames, a.fps, a.dither or "bayer", a.invert))
        print(out); return
    for path in ins:
        ext = os.path.splitext(path)[1].lower()
        is_video = kind == "video" or ext in VIDEO_EXT
        if not is_video and ext in (".gif", ".webp"):
            try: is_video = getattr(Image.open(path), "n_frames", 1) > 1
            except Exception: pass
        out = a.out if (a.out and len(ins) == 1) else os.path.splitext(path)[0] + (".vxv" if is_video else ".vxi")
        if is_video:
            if ext in VIDEO_EXT:
                frames = video_frames_ffmpeg(path, a.fps, a.start, a.len)
            else:
                frames = [f.copy() for f in ImageSequence.Iterator(Image.open(path))]
            data = vxv(frames, a.fps, a.dither or "bayer", a.invert)
            folder = "/video"
        else:
            data = vxi(Image.open(path), a.dither or "fs", a.invert, a.mode or "fit")
            folder = "/images"
        open(out, "wb").write(data)
        print(f"{path} → {out}: {len(data) // 1024} КБ" + (f", {len(frames)} кадрів" if is_video else ""))
        if a.send:
            send(a.send, out, folder)


if __name__ == "__main__":
    main()
