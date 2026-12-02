#!/usr/bin/env python3
"""GameOS — знімки екранів у віртуальному часі (для перевірки інтерфейсу без заліза).

  python3 tools/emulator/shoot.py                 # усі сценарії
  python3 tools/emulator/shoot.py menu games      # лише вибрані
Результат: tools/emulator/shots/<сценарій>/*.png і contact.png (аркуш усіх кадрів).
Сценарій — список кроків: ("key", "a") натиснути, ("hold", "b", мс), ("wait", мс), ("shot", "назва").
"""
import ctypes, os, sys, shutil, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
from PIL import Image, ImageDraw

KEYS = {"up": 0, "down": 1, "left": 2, "right": 3, "a": 4, "b": 5}
S = 3

def lib():
    san = os.environ.get("SAN") == "1"
    subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True, stdout=subprocess.DEVNULL)
    L = ctypes.CDLL(os.path.join(HERE, "build", "libgameos_san.so" if san else "libgameos.so"))
    L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]
    L.emu_run.argtypes = [ctypes.c_int]
    L.emu_key.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
    L.emu_frame.argtypes = [ctypes.c_char_p]; L.emu_frame.restype = ctypes.c_uint32
    L.emu_set.argtypes = [ctypes.c_char_p, ctypes.c_int]
    return L

def frame_png(buf):
    im = Image.new("RGB", (128, 64)); px = im.load()
    for p in range(8):
        for x in range(128):
            v = buf[p * 128 + x]
            for b in range(8):
                px[x, p * 8 + b] = (140, 230, 255) if v >> b & 1 else (0, 0, 0)
    return im.resize((128 * S, 64 * S), Image.NEAREST)

def run(L, name, steps, outdir):
    shots = []
    buf = ctypes.create_string_buffer(1024)
    for st in steps:
        k = st[0]
        if k == "key":
            L.emu_key(KEYS[st[1]], 1, 1); L.emu_key(KEYS[st[1]], 0, 60); L.emu_run(st[2] if len(st) > 2 else 260)
        elif k == "hold":
            L.emu_key(KEYS[st[1]], 1, 1); L.emu_key(KEYS[st[1]], 0, st[2]); L.emu_run(st[2] + 200)
        elif k == "wait":
            L.emu_run(st[1])
        elif k == "set":
            L.emu_set(st[1].encode(), st[2])
        elif k == "shot":
            L.emu_frame(buf); im = frame_png(buf.raw)
            p = os.path.join(outdir, f"{len(shots):02d}_{st[1]}.png"); im.save(p); shots.append((st[1], im))
    return shots

def sheet(shots, path):
    cols = 3; rows = (len(shots) + cols - 1) // cols
    sh = Image.new("RGB", (cols * (128 * S + 8), rows * (64 * S + 18)), (40, 40, 48)); d = ImageDraw.Draw(sh)
    for i, (n, im) in enumerate(shots):
        x, y = (i % cols) * (128 * S + 8), (i // cols) * (64 * S + 18)
        sh.paste(im, (x, y + 16)); d.text((x + 2, y + 2), n, fill=(255, 255, 255))
    sh.save(path)

if __name__ == "__main__":
    sys.path.insert(0, HERE)
    from scenarios import SCENARIOS
    want = sys.argv[1:]
    L = lib()
    data = os.path.join(HERE, "build", "shoot_data")
    shutil.rmtree(data, ignore_errors=True)
    L.emu_start(data.encode(), 0)
    L.emu_run(2600)                       # заставка
    for name, steps in SCENARIOS:
        if want and name not in want:
            continue
        out = os.path.join(HERE, "shots", name)
        os.makedirs(out, exist_ok=True)
        shots = run(L, name, steps, out)
        sheet(shots, os.path.join(out, "contact.png"))
        print(name, len(shots), "кадрів →", os.path.relpath(out))
