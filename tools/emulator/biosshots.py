#!/usr/bin/env python3
"""GameOS — знімки BIOS у емуляторі (← і → затиснуті під час старту). → shots/bios/contact.png
BIOS блокує setup(), тому всі натискання плануються заздалегідь, а кадри беруться із запису EMU_REC."""
import ctypes, os, sys, shutil, subprocess
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from shoot import frame_png, sheet, KEYS
rec = os.path.join(HERE, "build", "bios.rec")
if os.path.exists(rec): os.remove(rec)
subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True, stdout=subprocess.DEVNULL)
os.environ["EMU_REC"] = rec
L = ctypes.CDLL(os.path.join(HERE, "build", f"libgameos_{os.environ.get('BOARD', 'ultra')}.so"))
L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]; L.emu_run.argtypes = [ctypes.c_int]
L.emu_key.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
data = os.path.join(HERE, "build", "bios_data"); shutil.rmtree(data, ignore_errors=True)
L.emu_start(data.encode(), 0)
L.emu_key(KEYS["left"], 1, 0); L.emu_key(KEYS["right"], 1, 0)
L.emu_key(KEYS["left"], 0, 1700); L.emu_key(KEYS["right"], 0, 1700)
plan = [("right", 2600), ("right", 3100), ("right", 3600), ("right", 4100), ("right", 4600), ("down", 5100), ("down", 5400), ("b", 6500)]
for k, t in plan: L.emu_key(KEYS[k], 1, t); L.emu_key(KEYS[k], 0, t + 60)
L.emu_run(9000)
raw = open(rec, "rb").read(); n = len(raw) // 1028
frames = [(int.from_bytes(raw[i*1028:i*1028+4], "little"), raw[i*1028+4:(i+1)*1028]) for i in range(n)]
t0 = frames[0][0]
want = [("post", 900), ("main", 2150), ("hardware", 2700), ("boot", 3200), ("tools", 3700), ("exit", 4200), ("main_sel", 5900)]
shots = []
for name, t in want:
    best = min(frames, key=lambda f: abs(f[0] - t0 - t))
    shots.append((name, frame_png(best[1])))
out = os.path.join(HERE, "shots", "bios"); os.makedirs(out, exist_ok=True)
[im.save(os.path.join(out, f"{i:02d}_{n}.png")) for i, (n, im) in enumerate(shots)]
sheet(shots, os.path.join(out, "contact.png")); print(len(shots), "кадрів")
