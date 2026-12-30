#!/usr/bin/env python3
"""GameOS Ultra — керування приставкою з ПК по USB.

  python3 tools/usb.py shot екран.png            знімок екрана
  python3 tools/usb.py key down key a wait 500 shot 1.png      кілька дій поспіль
  python3 tools/usb.py put гра.hex /arduboy/гра.hex            записати файл на приставку
  python3 tools/usb.py get /logs/crash.log                     показати файл
  python3 tools/usb.py ls / | mem | pwr | bench | crash | reboot | type привіт | cmd "pm info"
Порт знаходиться сам (Espressif 303a:1001) або задається змінною PORT=/dev/ttyACM1.
"""
import os, struct, sys, time, zlib
import serial
from serial.tools import list_ports


def find():
    if os.environ.get("PORT"): return os.environ["PORT"]
    for p in list_ports.comports():
        if p.vid == 0x303A: return p.device
    sys.exit("Приставку не знайдено: перевір USB-кабель")


class Dev:
    def __init__(self):
        self.s = serial.Serial()
        self.s.port = find(); self.s.baudrate = 115200; self.s.timeout = 0.2; self.s.write_timeout = 5
        self.s.rts = False; self.s.dsrdtr = True                     # DTR не чіпаємо: DTR=0 разом з RTS=1 перезапускає плату
        self.s.open(); time.sleep(0.05); self.s.reset_input_buffer()

    def line(self, until):
        b = b""
        while time.time() < until:
            c = self.s.readline(); b += c
            if b.endswith(b"\n"): return b.decode("utf-8", "replace").rstrip()
        return None

    def send(self, text): self.s.write(text.encode() + b"\n")

    def cmd(self, text, timeout=8.0):
        self.s.write(text.encode() + b"\n")
        if text.strip() == "reboot": time.sleep(0.3); self.s.close(); return ["перезапуск"]      # відповіді вже не буде
        out, end, head = [], time.time() + timeout, "> " + text.split(" ")[0]
        seen = False
        while True:
            l = self.line(end)
            if l is None: out.append("(немає відповіді)"); break
            if not seen: seen = l == head; continue
            if l == "ok": break
            out.append(l)
        return out

    def shot(self, path=None):
        for _ in range(3):                                           # рядок по USB інколи губиться — питаємо ще раз
            raw = b"".join(bytes.fromhex(l) for l in self.cmd("shot") if len(l) == 128)
            if len(raw) == 1024: break
        if len(raw) != 1024: print("знімок не вдався:", len(raw)); return None
        S = 4; rows = []
        for y in range(64):
            row = b"".join((b"\x8c\xe6\xff" if raw[y // 8 * 128 + x] >> (y & 7) & 1 else b"\x00\x00\x00") * S for x in range(128))
            rows += [b"\x00" + row] * S
        chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
        png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 128 * S, 64 * S, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b"")
        if path: open(path, "wb").write(png)
        return raw

    def put(self, src, dst):
        data = open(src, "rb").read(); t = time.time()
        self.s.write(f"put {dst} {len(data)}\n".encode())
        end = time.time() + 8
        while (l := self.line(end)) != "send":
            if l is None or l == "cannot create": sys.exit("Приставка не прийняла файл")
        self.s.timeout = 4; n = (len(data) + 511) // 512; sent = acked = 0
        while acked < n:                                            # до 3 шматків у дорозі: буфер USB на приставці — 2 КБ, більше він губить
            while sent < n and sent - acked < 3: self.s.write(data[sent * 512:sent * 512 + 512]); sent += 1
            if self.s.read(1) != b".": sys.exit(f"Обрив на {acked * 512} байті")
            acked += 1
        self.s.timeout = 0.2; crc = 0
        for b in data: crc = (crc * 31 + b) & 0xFFFFFFFF
        end = time.time() + 5
        while (l := self.line(end)) is not None and not l.startswith(("saved", "failed")): pass
        ok = l is not None and l.startswith("saved") and int(l.split()[2], 16) == crc
        print(("Записано" if ok else "ПОМИЛКА"), dst, len(data), "байт,", round(len(data) / 1024 / (time.time() - t), 1), "КБ/с")
        return ok


ONE = {"key": 1, "type": 1, "ls": 1, "rm": 1, "mkdir": 1, "mode": 1, "wifi": 1, "wait": 1, "shot": 1, "cmd": 1, "hold": 2, "put": 2, "get": 1}


def main():
    a = sys.argv[1:]
    if not a: sys.exit(__doc__)
    d = Dev()
    while a:
        c = a.pop(0); n = ONE.get(c, 0); v = [a.pop(0) for _ in range(min(n, len(a)))]
        if c == "wait": time.sleep(int(v[0]) / 1000)
        elif c == "shot": d.shot(v[0]); print(v[0])
        elif c == "key": d.cmd("key " + v[0]); time.sleep(0.16)
        elif c == "hold": d.cmd(f"key {v[0]} {v[1]}"); time.sleep(int(v[1]) / 1000 + 0.1)
        elif c == "put": d.put(*v)
        elif c == "get":
            r = d.cmd("get " + v[0], 60)
            if r and r[0].startswith("size"): sys.stdout.buffer.write(b"".join(bytes.fromhex(x) for x in r[1:])); print()
            else: print("\n".join(r))
        else: print("\n".join(d.cmd(v[0] if c == "cmd" else " ".join([c] + v), 60)))


if __name__ == "__main__":
    main()
