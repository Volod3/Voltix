#!/usr/bin/env python3
"""GameOS — кадри заставки запуску (емулятор). python3 tools/emulator/bootshots.py → shots/boot/contact.png"""
import ctypes, os, sys, shutil, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from shoot import frame_png, sheet
out = os.path.join(HERE, "shots", "boot"); os.makedirs(out, exist_ok=True)
rec = os.path.join(HERE, "build", "boot.rec")
if os.path.exists(rec): os.remove(rec)
subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True, stdout=subprocess.DEVNULL)
os.environ["EMU_REC"] = rec
L = ctypes.CDLL(os.path.join(HERE, "build", f"libgameos_{os.environ.get('BOARD', 'ultra')}.so"))
L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]; L.emu_run.argtypes = [ctypes.c_int]
data = os.path.join(HERE, "build", "boot_data"); shutil.rmtree(data, ignore_errors=True)
L.emu_start(data.encode(), 0); L.emu_run(500)
raw = open(rec, "rb").read(); n = len(raw) // 1028
step = max(1, n // 24)
shots = []
for i in range(0, n, step):
    ms = int.from_bytes(raw[i * 1028:i * 1028 + 4], "little")
    shots.append((f"{ms} ms", frame_png(raw[i * 1028 + 4:(i + 1) * 1028])))
sheet(shots, os.path.join(out, "contact.png"))
print(n, "кадрів, у аркуші", len(shots))
