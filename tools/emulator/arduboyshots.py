#!/usr/bin/env python3
"""GameOS — перевірка емулятора Arduboy: python3 tools/emulator/arduboyshots.py гра.hex → shots/arduboy/contact.png"""
import ctypes, os, sys, shutil
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from shoot import lib, frame_png, sheet, KEYS
hexfile = sys.argv[1]
L = lib()
data = os.path.join(HERE, "build", "ab_data"); shutil.rmtree(data, ignore_errors=True)
os.makedirs(os.path.join(data, "fs", "arduboy"))
shutil.copy(hexfile, os.path.join(data, "fs", "arduboy", "test.hex"))
L.emu_start(data.encode(), 0); L.emu_run(4500)
buf = ctypes.create_string_buffer(1024); shots = []
def shot(n): L.emu_frame(buf); shots.append((n, frame_png(buf.raw)))
def key(k, wait=300): L.emu_key(KEYS[k], 1, 1); L.emu_key(KEYS[k], 0, 60); L.emu_run(wait)
def hold(k, ms): L.emu_key(KEYS[k], 1, 1); L.emu_key(KEYS[k], 0, ms); L.emu_run(ms + 100)
key("a", 500)                               # Games
for _ in range(6): key("down", 200)
shot("games_list"); key("a", 600); shot("arduboy_list")
key("a", 300); shot("boot_0.3s")
L.emu_run(3000); shot("after_3s")
hold("right", 600); shot("moved_right")
key("a", 200); shot("pressed_a")
L.emu_run(2000); shot("after_5s")
L.emu_key(KEYS["a"], 1, 1); L.emu_key(KEYS["b"], 1, 1); L.emu_key(KEYS["a"], 0, 1700); L.emu_key(KEYS["b"], 0, 1700); L.emu_run(1900)
shot("pause_menu")
out = os.path.join(HERE, "shots", "arduboy"); os.makedirs(out, exist_ok=True)
sheet(shots, os.path.join(out, "contact.png")); print(len(shots), "кадрів")
