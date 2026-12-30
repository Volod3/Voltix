"""GameOS — емулятор замість приставки для tools/voltix.py --emu (той самий набір методів, що в tools/usb.py)."""
import atexit, ctypes, os, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__)); KEYS = {"up": 0, "down": 1, "left": 2, "right": 3, "a": 4, "b": 5}
DATA = os.environ.get("EMU_DATA", os.path.join(HERE, "data"))


class Dev:
    def __init__(self):
        if not os.environ.get("NOBUILD"): subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True, stdout=subprocess.DEVNULL)
        out = os.dup(1); sys.stdout.flush(); null = os.open(os.devnull, os.O_WRONLY); err = os.dup(2); os.dup2(null, 1); os.dup2(null, 2); sys.stdout = os.fdopen(out, "w", buffering=1); sys.stderr = os.fdopen(err, "w", buffering=1)      # журнал прошивки не заважає терміналу
        L = self.L = ctypes.CDLL(os.path.join(HERE, "build", "libgameos_ultra.so"))
        L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]; L.emu_pc.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
        L.emu_frame.argtypes = [ctypes.c_char_p]; L.emu_key.argtypes = [ctypes.c_int] * 3; L.emu_type.argtypes = [ctypes.c_char_p]; L.emu_set.argtypes = [ctypes.c_char_p, ctypes.c_int]
        os.makedirs(DATA, exist_ok=True); L.emu_start(DATA.encode(), 1); atexit.register(L.emu_stop); time.sleep(1.2)
        if os.environ.get("AI"): sys.path.insert(0, HERE); import ai_bridge; ai_bridge.start(L)      # справжній ШІ


    def fs(self, p): return os.path.join(DATA, "fs", p.lstrip("/"))
    def send(self, text): self.cmd(text)

    def cmd(self, text, timeout=8.0):
        k, _, a = text.partition(" ")
        if k == "key":
            v = a.split(); n = KEYS[v[0]]; self.L.emu_key(n, 1, 0); time.sleep((int(v[1]) if len(v) > 1 else 60) / 1000); self.L.emu_key(n, 0, 0); return []
        if k == "type": self.L.emu_type(a.encode()); return []
        if k == "home": self.L.emu_set(b"home", 1); return []
        if k == "ls":
            d = self.fs(a or "/"); return [f"{'d' if os.path.isdir(os.path.join(d, n)) else 'f'} {os.path.getsize(os.path.join(d, n))} {n}" for n in sorted(os.listdir(d))] if os.path.isdir(d) else ["not a folder"]
        if k == "get":
            if not os.path.isfile(self.fs(a)): return ["no file"]
            b = open(self.fs(a), "rb").read(); return [f"size {len(b)}"] + [b[i:i + 64].hex() for i in range(0, len(b), 64)]
        if not (k in ("sh", "info") or k.startswith(("sh-", "ai-"))): return ["в емуляторі цієї команди немає"]
        b = ctypes.create_string_buffer(65536); self.L.emu_pc(text.encode(), b, 65536); r = b.value.decode("utf-8", "replace"); return r.rstrip("\n").split("\n") if r else []

    def shot(self, path=None):
        b = ctypes.create_string_buffer(1024); self.L.emu_frame(b)
        if path: sys.path.insert(0, HERE); import shoot; shoot.frame_png(b.raw).save(path)
        return b.raw

    def put(self, src, dst): os.makedirs(os.path.dirname(self.fs(dst)), exist_ok=True); shutil.copyfile(src, self.fs(dst)); print("Записано", dst); return True
