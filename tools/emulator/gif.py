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
    "games": (sc.game("Snake") + [("wait", 300), ("key", "a"), ("wait", 900), ("rec", 1200), ("key", "down"), ("rec", 900), ("key", "right"), ("rec", 900)]
              + [("cut",)] + sc.game("Invaders") + [("key", "a"), ("wait", 1500)] + sum([[("key", "a"), ("rec", 160), ("key", "left" if i % 3 else "right"), ("rec", 160)] for i in range(9)], [])
              + [("cut",)] + sc.game("Arkanoid") + [("key", "a"), ("wait", 900), ("key", "a"), ("rec", 3200)]
              + [("cut",)] + sc.game("Tanks") + [("wait", 500), ("key", "a"), ("wait", 900), ("rec", 900), ("key", "right"), ("rec", 500), ("key", "a"), ("rec", 1800)]),
    "boot": [("rec", 4600)],
    "terminal": [("file", "/apps/%s.vap" % n, open(os.path.join(HERE, "../../apps/%s.vap" % n), encoding="utf-8").read()) for n in ("Hello", "Cube", "Dodge")] + sc.other("Terminal") + [("rec", 1300)]
                + sum([[("key", "a"), ("wait", 250), ("say", c), ("rec", ms)] for c, ms in (("ls -l /apps", 1300), ("ls /apps | grep C", 1200), ("lua print(2^10)", 1100), ("cat /ai/groq.key", 1400), ("cowsay privit", 1800), ("cmatrix", 2200))], []),
    "aiapp": [("set", "wifi", 1), ("wait", 2200), ("file", "/ai/claude.key", "demo"), ("set", "bot", 8)] + sc.other("AI chat") + [("rec", 700), ("key", "a"), ("wait", 300), ("say", "make a catch game"), ("rec", 31000), ("key", "right"), ("rec", 300), ("key", "a"), ("rec", 700), ("key", "right"), ("rec", 500), ("key", "left"), ("rec", 1500)],
    "battery": sc.H + [("rec", 700), ("key", "down"), ("rec", 1500), ("key", "a"), ("rec", 1300), ("key", "right"), ("rec", 1300), ("key", "right"), ("rec", 1100), ("key", "left"), ("rec", 500), ("key", "left"), ("rec", 500), ("key", "a"), ("rec", 900), ("key", "up"), ("rec", 1200)],
    "toys": sc.other("Toys") + [("rec", 600)] + sum([[("key", "a"), ("rec", ms), ("key", "b"), ("wait", 350), ("key", "down"), ("wait", 150)] for ms in (1500, 2600, 1800, 1500)], []) + [("key", "down"), ("wait", 150)] * 2 + [("key", "a"), ("wait", 1500), ("rec", 1500), ("key", "b"), ("wait", 350), ("key", "down"), ("wait", 150), ("key", "a"), ("rec", 900), ("key", "a"), ("rec", 1300)],
    "aidraw": [("set", "wifi", 1), ("wait", 2200)] + sc.other("AI chat") + [("rec", 500), ("key", "a"), ("wait", 300), ("say", "draw a cat"), ("rec", 14500), ("key", "b"), ("wait", 700), ("key", "a"), ("wait", 300), ("say", "melody please"), ("rec", 7500)],
    "cube": [("file", "/apps/Cube.vap", open(os.path.join(HERE, "../../apps/Cube.vap"), encoding="utf-8").read())] + sc.other("My apps") + [("key", "a"), ("wait", 500), ("rec", 2500), ("key", "a"), ("rec", 2500)],
    "about": [("set", "wifi", 1), ("wait", 2200)] + sc.other("About") + [("rec", 1700), ("key", "right"), ("rec", 1900), ("key", "a"), ("rec", 900), ("key", "right"), ("wait", 200), ("key", "right"), ("rec", 1500), ("key", "right"), ("rec", 2000), ("key", "right"), ("rec", 2400), ("key", "right"), ("rec", 8200)],
    "library": [("set", "wifi", 1), ("wait", 2200)] + sc.game("Arduboy") + [("rec", 2600)] + [("key", "right"), ("rec", 1500)] * 3 + [("key", "a"), ("rec", 2300), ("key", "a"), ("rec", 3600), ("key", "b"), ("rec", 700), ("key", "down"), ("rec", 1900), ("key", "right"), ("rec", 1300)],
    "savers": sum([[("set", "saver", k), ("set", "ss", 1), ("wait", 5200 if k == 2 else 1500), ("rec", 2600), ("cut",)] for k in (2, 3, 6, 4)], []),
    "mygames": [("file", "/games/%s.vap" % n, open(os.path.join(HERE, "../../games/%s.vap" % n), encoding="utf-8").read()) for n in ("Cave", "Moon lander", "Night road")] + sc.game("Arduboy")[:0] + sc.H + [("key", "a"), ("wait", 300), ("key", "down"), ("rec", 400), ("key", "a"), ("rec", 700)]
               + sum([[("key", "a"), ("rec", 600), ("key", "a")] + [("rec", 300), ("key", b)] * 7 + [("rec", 300), ("cut",), ("key", "b"), ("wait", 500), ("key", "down"), ("wait", 300)] for b in ("a", "a", "right")], []),
    "music": [("file", "/music/Ode to Joy.rtttl", ODE)] + sc.other("Music") + [("key", "down"), ("rec", 900), ("key", "a"), ("rec", 5000)],
}


def main(name):
    L = load(); data = os.path.join(HERE, "build", "gif_data", name); shutil.rmtree(data, ignore_errors=True); os.makedirs(data)
    L.emu_start(data.encode(), 0); L.emu_run(100 if name == "boot" else 5600); buf = ctypes.create_string_buffer(1024); fr = []; on = False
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
        elif k == "say":                              # літера за літерою, як набирає людина
            for ch in st[1]: L.emu_type(ch.encode()); L.emu_run(20); L.emu_frame(buf); fr.append(frame_png(buf.raw).resize((384, 192), 0))
            L.emu_set(b"enter", 1); grab(180)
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
