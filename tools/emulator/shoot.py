#!/usr/bin/env python3
"""GameOS — знімки екранів у віртуальному часі (для перевірки інтерфейсу без заліза).

  python3 tools/emulator/shoot.py                 # усі сценарії
  python3 tools/emulator/shoot.py menu games      # лише вибрані
Результат: tools/emulator/shots/<сценарій>/*.png і contact.png (аркуш усіх кадрів).
Сценарії йдуть паралельно (JOBS=6), кожен у власному процесі. SAN=1 LD_PRELOAD="$(gcc -print-file-name=libasan.so)" — з ASan/UBSan.
Сценарій — список кроків: ("key", "a") натиснути, ("hold", "b" або "a+b", мс), ("wait", мс), ("shot", "назва").
"""
import ctypes, os, sys, shutil, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
from PIL import Image, ImageDraw

KEYS = {"up": 0, "down": 1, "left": 2, "right": 3, "a": 4, "b": 5}
S = 3
BOARD = os.environ.get("BOARD", "ultra")       # ultra або wroom

def build():
    if os.environ.get("NOBUILD"): return       # уже зібрано (кілька перевірок ідуть одночасно)
    subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True, stdout=subprocess.DEVNULL)

def lib():
    build(); return load()

def load():
    san = "_san" if os.environ.get("SAN") == "1" else "_snd" if os.environ.get("SOUND") == "1" else ""
    L = ctypes.CDLL(os.path.join(HERE, "build", f"libgameos_{BOARD}{san}.so"))
    L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]
    L.emu_run.argtypes = [ctypes.c_int]
    L.emu_key.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
    L.emu_frame.argtypes = [ctypes.c_char_p]; L.emu_frame.restype = ctypes.c_uint32
    L.emu_type.argtypes = [ctypes.c_char_p]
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
            ks = [KEYS[x] for x in st[1].split("+")]          # "a+b" — кілька кнопок разом
            for x in ks: L.emu_key(x, 1, 1)
            for x in ks: L.emu_key(x, 0, st[2])
            L.emu_run(st[2] + 200)
        elif k == "press": L.emu_key(KEYS[st[1]], 1, 1); L.emu_run(20)          # натиснути й не відпускати (до "release")
        elif k == "release": L.emu_key(KEYS[st[1]], 0, 1); L.emu_run(20)
        elif k == "wait":
            L.emu_run(st[1])
        elif k == "mouse":                                    # ("mouse", кнопки, dx, dy, коліщатко, скільки звітів) — звіти кожні 8 мс
            for _ in range(st[5] if len(st) > 5 else 1): L.emu_mouse(st[1], st[2], st[3], st[4] if len(st) > 4 else 0); L.emu_run(8)
        elif k == "env":
            ctypes.CDLL(None).setenv(st[1].encode(), st[2].encode(), 1)
        elif k == "set":
            L.emu_set(st[1].encode(), st[2])
        elif k == "type":                                     # ("type", "текст") — ввести у відкриту клавіатуру й підтвердити
            L.emu_type(st[1].encode()); L.emu_run(120)
            if len(st) < 3: L.emu_set(b"enter", 1); L.emu_run(500)
        elif k == "file":                                     # ("file", "/тека/назва", "вміст" або байти) — покласти файл на диск приставки
            p = os.path.join(DATA, "fs", st[1].lstrip("/")); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(st[2] if isinstance(st[2], bytes) else st[2].encode())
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

def one(name):
    global DATA                             # один сценарій у власному процесі: своя копія прошивки і свій «диск»
    from scenarios import SCENARIOS
    L = load()
    data = os.path.join(HERE, "build", "shoot_data_" + BOARD, name)
    shutil.rmtree(data, ignore_errors=True); os.makedirs(os.path.dirname(data), exist_ok=True)
    DATA = data; L.emu_start(data.encode(), 0)
    if name != "boot": L.emu_run(5600)    # заставка
    out = os.path.join(HERE, "shots" if BOARD == "ultra" else "shots_" + BOARD, name)
    os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):                                  # старі кадри цього сценарію не змішуємо з новими
        if f[:2].isdigit() and f.endswith(".png"): os.remove(os.path.join(out, f))
    shots = run(L, name, dict((n, s) for n, s in SCENARIOS)[name], out)
    sheet(shots, os.path.join(out, "contact.png"))
    print(name, len(shots), "кадрів →", os.path.relpath(out), flush=True)
    os._exit(0)                           # без деструкторів: потоки прошивки ще живі

if __name__ == "__main__":
    sys.path.insert(0, HERE)
    if len(sys.argv) == 3 and sys.argv[1] == "--one": one(sys.argv[2])
    from scenarios import SCENARIOS
    from concurrent.futures import ThreadPoolExecutor
    want = sys.argv[1:]
    build()
    names = [n for n, sc in SCENARIOS if sc and ( not want or n in want)]
    def job(n):
        r = subprocess.run([sys.executable, os.path.abspath(__file__), "--one", n], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        return n, r.returncode, r.stdout
    bad = 0
    with ThreadPoolExecutor(int(os.environ.get("JOBS", 6))) as ex:
        for n, code, text in ex.map(job, names):
            print(text.rstrip() if not code else f"{n}: ЗБІЙ (код {code})\n{text[-3000:]}", flush=True); bad += code != 0
    sys.exit(bad)
