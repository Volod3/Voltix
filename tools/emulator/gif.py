#!/usr/bin/env python3
"""GameOS — анімація для README: емулятор проходить маршрут, кадри складаються у docs/img/<назва>.gif
Запуск: python3 tools/emulator/gif.py [назва…]   (без назв — усі)"""
import os, sys, ctypes, shutil
from shoot import load, build, frame_png, KEYS, HERE
import scenarios as sc

T = 60                                               # мс між кадрами
K = lambda *k: [("key", x) for x in k]
ODE = "Ode:d=4,o=5,b=140:" + ",".join(["e,e,f,g,g,f,e,d,c,c,d,e,e.,8d,2d", "e,e,f,g,g,f,e,d,c,c,d,e,d.,8c,2c"] * 3)
TOURS = {
    "tour": (sc.H + [("rec", 900)] + [("key", "right"), ("rec", 700)] * 3 + [("key", "a"), ("rec", 500)] + [("key", "down"), ("rec", 260)] * 4
             + [("cut",)] + sc.other("About") + [("rec", 1400), ("key", "right"), ("rec", 1500), ("key", "a"), ("rec", 1800)]
             + [("cut",), ("set", "wifi", 1), ("wait", 2200)] + sc.web("Space station") + [("wait", 1400), ("rec", 1500)]),
    "games": (sc.game(1) + [("wait", 300), ("key", "a"), ("wait", 900), ("rec", 1200), ("key", "down"), ("rec", 900), ("key", "right"), ("rec", 900)]
              + [("cut",)] + sc.game(3) + [("key", "a"), ("wait", 1500)] + sum([[("key", "a"), ("rec", 160), ("key", "left" if i % 3 else "right"), ("rec", 160)] for i in range(9)], [])
              + [("cut",)] + sc.game(4) + [("key", "a"), ("wait", 900), ("key", "a"), ("rec", 3200)]
              + [("cut",)] + sc.game(7) + [("wait", 500), ("key", "a"), ("wait", 900), ("rec", 900), ("key", "right"), ("rec", 500), ("key", "a"), ("rec", 1800)]),
    "music": [("file", "/music/Ode to Joy.rtttl", ODE)] + sc.other("Music") + [("key", "down"), ("rec", 900), ("key", "a"), ("rec", 5000)],
}


def main(name):
    L = load(); data = os.path.join(HERE, "build", "gif_data", name); shutil.rmtree(data, ignore_errors=True); os.makedirs(data)
    L.emu_start(data.encode(), 0); L.emu_run(2600); buf = ctypes.create_string_buffer(1024); fr = []; on = False
    def grab(ms):
        for _ in range(max(1, ms // T)):
            L.emu_run(T); L.emu_frame(buf); fr.append(frame_png(buf.raw).resize((384, 192), 0))
    for st in TOURS[name]:
        k = st[0]
        if k == "rec": on = True; grab(st[1])
        elif k == "cut": on = False
        elif k == "key":
            L.emu_key(KEYS[st[1]], 1, 1); L.emu_key(KEYS[st[1]], 0, 60)
            if on: grab(120)
            else: L.emu_run(st[2] if len(st) > 2 else 260)
        elif k == "wait": L.emu_run(st[1])
        elif k == "set": L.emu_set(st[1].encode(), st[2])
        elif k == "file":
            p = os.path.join(data, "fs", st[1].lstrip("/")); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "w").write(st[2])
    out = os.path.join(HERE, "../../docs/img", name + ".gif"); fr = [f.quantize(4) for f in fr]
    fr[0].save(out, save_all=True, append_images=fr[1:], duration=T, loop=0, optimize=True); print(name, len(fr), "кадрів", os.path.getsize(out) // 1024, "КБ", flush=True); os._exit(0)


if __name__ == "__main__":
    names = sys.argv[1:] or list(TOURS)
    if len(names) == 1: main(names[0])
    build()
    for n in names: os.system(f'NOBUILD=1 "{sys.executable}" "{os.path.abspath(__file__)}" {n}')
