#!/usr/bin/env python3
"""GameOS — термінал приставки на ПК (USB-кабель).

  python3 tools/voltix.py                 оболонка: логотип, стан, командний рядок
  python3 tools/voltix.py ls /arduboy     одна команда і вихід
Усередині: help. Живий екран і керування стрілками: live.
"""
import os, shlex, sys, time
try:
    import serial                                   # noqa: F401
except ImportError:                                 # pyserial є в PlatformIO — перезапускаємось його Python-ом
    alt = os.path.expanduser("~/.platformio/penv/bin/python")
    if os.path.exists(alt) and os.path.realpath(sys.executable) != os.path.realpath(alt) and not os.environ.get("VOLTIX_ALT"):
        os.environ["VOLTIX_ALT"] = "1"; os.execv(alt, [alt] + sys.argv)
    sys.exit("Потрібен pyserial: pip install pyserial")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import usb

TTY = sys.stdout.isatty()
def c(n, s): return f"\x1b[{n}m{s}\x1b[0m" if TTY else s
def cyan(s): return c("1;36", s)
def dim(s): return c("2", s)

ART = r"""
   .--------------------------------.
  /  .----------------------------.  \
 |   |   ___                ___  _ |   |
 |   |  / __|__ _ _ __  ___/ _ \/ \|   |
 |   | | (_ / _` | '  \/ -_) (_) \_ \  |
 |   |  \___\__,_|_|_|_\___|\___/|__/  |
 |   '----------------------------'    |
 |      _                              |
 |    _| |_                    ___     |
 |   |_   _|             ___  ( B )    |
 |     |_|              ( A )  '-'     |
 |                       '-'           |
  \        ====      ====             /
   '--------------------------------'""".strip("\n").split("\n")

HELP = """
  файли       ls [тека]  cd  pwd  cat  cp  mv  rm  mkdir  df
              put <файл на ПК> [куди]      get <файл> [куди на ПК]
  система     fetch  free  ps  uptime  power  wifi <мережа>|<пароль>
              off  reboot  bench  crash
  програми    apps  open <назва>  home
  керування   live  (екран у терміналі, стрілки, Enter = A, Backspace = B, q = вихід)
              key <up|down|left|right|a|b>  type <текст>  shot <файл.png>
  гра в чипі  pm run <файл.hex> | pm pause | pm resume | pm stop | pm
  інше        raw <команда прошивки>  clear  exit"""


class Shell:
    def __init__(self): self.d = usb.Dev(); self.cwd = "/"

    def path(self, p):
        p = p if p.startswith("/") else self.cwd.rstrip("/") + "/" + p
        return os.path.normpath(p)

    def info(self): return dict(l.split("\t", 1) for l in self.d.cmd("info") if "\t" in l)

    def fetch(self):
        i = self.info(); rows = [cyan("player") + "@" + cyan("voltix"), "-" * 13]
        rows += [cyan(k) + ": " + v for k, v in i.items()] + ["", "".join(f"\x1b[4{n}m   " for n in range(8)) + "\x1b[0m" if TTY else ""]
        w = max(map(len, ART)) + 3; print()
        for k in range(max(len(ART), len(rows))):
            a = ART[k] if k < len(ART) else ""
            print(cyan(a) + " " * (w - len(a)) + (rows[k] if k < len(rows) else ""))
        print()

    def ls(self, p):
        r = [l.split(" ", 2) for l in self.d.cmd("ls " + p) if l[:2] in ("d ", "f ")]
        if not r: print(dim("порожньо або немає такої теки")); return
        for k, size, name in sorted(r, key=lambda x: (x[0] != "d", x[2].lower())):
            print(f"  {size if k == 'f' else '-':>9}  " + (cyan(name + "/") if k == "d" else name))

    def read(self, p):
        r = self.d.cmd("get " + p, 120)
        return b"".join(bytes.fromhex(x) for x in r[1:]) if r and r[0].startswith("size") else None

    def live(self):
        import select, termios, tty
        if not (TTY and sys.stdin.isatty()): print("потрібен справжній термінал"); return
        K = {"\x1b[A": "up", "\x1b[B": "down", "\x1b[D": "left", "\x1b[C": "right", "\r": "a", "\n": "a", "a": "a", "\x7f": "b", "b": "b", "w": "up", "s": "down"}
        old = termios.tcgetattr(0); print("\x1b[?1049h\x1b[?25l", end="")
        try:
            tty.setcbreak(0)
            while True:
                raw = self.d.shot()
                if raw:
                    px = lambda x, y: raw[y // 8 * 128 + x] >> (y & 7) & 1
                    out = ["\x1b[H" + "┌" + "─" * 128 + "┐"]
                    for y in range(0, 64, 2): out.append("│\x1b[96m" + "".join(" ▀▄█"[px(x, y) | px(x, y + 1) << 1] for x in range(128)) + "\x1b[0m│")
                    out.append("└" + "─" * 128 + "┘\r\n стрілки · Enter = A · Backspace = B · q — вихід"); sys.stdout.write("\r\n".join(out)); sys.stdout.flush()
                if select.select([0], [], [], 0.02)[0]:
                    k = os.read(0, 8).decode("utf-8", "replace")
                    if k in ("q", "\x1b"): break
                    if k in K: self.d.cmd(f"key {K[k]} 70")
        finally:
            termios.tcsetattr(0, termios.TCSADRAIN, old); print("\x1b[?25h\x1b[?1049l", end="")

    def run(self, line):
        try: a = shlex.split(line)
        except ValueError as e: print(e); return True
        if not a: return True
        k, v = a[0], a[1:]; d = self.d
        need = {"cat": 1, "cp": 2, "mv": 2, "rm": 1, "mkdir": 1, "put": 1, "get": 1, "open": 1, "key": 1, "type": 1, "shot": 1}
        if len(v) < need.get(k, 0): print("бракує аргументів, дивись help"); return True
        if k in ("exit", "quit", "logout"): return False
        elif k == "help": print(HELP)
        elif k in ("fetch", "neofetch", "fastfetch"): self.fetch()
        elif k == "clear": print("\x1b[2J\x1b[H", end="")
        elif k == "pwd": print(self.cwd)
        elif k == "cd":
            p = self.path(v[0] if v else "/")
            if "not a folder" in d.cmd("ls " + p): print("немає такої теки:", p)
            else: self.cwd = p
        elif k == "ls": self.ls(self.path(v[0]) if v else self.cwd)
        elif k == "cat":
            b = self.read(self.path(v[0])); print("немає такого файлу" if b is None else b.decode("utf-8", "replace"))
        elif k in ("cp", "mv"): print("\n".join(d.cmd(f"{k} {self.path(v[0])}|{self.path(v[1])}", 60)))
        elif k == "rm":
            for p in v: print("\n".join(d.cmd("rm " + self.path(p))))
        elif k == "mkdir": print("\n".join(d.cmd("mkdir " + self.path(v[0]))))
        elif k == "put":
            if not os.path.isfile(v[0]): print("на ПК немає файлу", v[0]); return True
            t = self.path(v[1]) if len(v) > 1 else self.path(os.path.basename(v[0]))
            d.put(v[0], t + os.path.basename(v[0]) if len(v) > 1 and v[1].endswith("/") and t.endswith("/") else t + "/" + os.path.basename(v[0]) if len(v) > 1 and v[1].endswith("/") else t)
        elif k == "get":
            b = self.read(self.path(v[0])); out = v[1] if len(v) > 1 else os.path.basename(v[0])
            if b is None: print("немає такого файлу")
            elif os.path.exists(out): print("на ПК вже є", out, "— вкажи іншу назву")
            else: open(out, "wb").write(b); print("збережено", out, len(b), "байт")
        elif k in ("df", "free", "uptime"):
            i = self.info(); print(i.get({"df": "Disk", "free": "Memory", "uptime": "Uptime"}[k], "?"))
        elif k in ("ps", "top"): print("\n".join(d.cmd("mem")))
        elif k == "power": print("\n".join(d.cmd("pwr")))
        elif k == "apps": print("  " + "\n  ".join(d.cmd("apps")))
        elif k == "open": print("\n".join(d.cmd("mode " + " ".join(v))))
        elif k == "live": self.live()
        elif k == "shot": d.shot(v[0]); print(v[0])
        elif k in ("off", "reboot"):
            d.s.write((" ".join(a) + "\n").encode()); print("вимикається — увімкнути: утримати A" if k == "off" else "перезапускається"); return False
        elif k == "raw": print("\n".join(d.cmd(" ".join(v), 60)))
        elif k in ("key", "type", "home", "wifi", "bench", "crash", "pm"): print("\n".join(x for x in d.cmd(line.strip(), 60) if x))
        else: print(f"{k}: немає такої команди, дивись help")
        return True


def main():
    sh = Shell()
    if len(sys.argv) > 1: sh.run(shlex.join(sys.argv[1:])); return
    try: import readline                            # noqa: F401  історія та редагування рядка
    except ImportError: pass
    sh.fetch(); print(dim("help — список команд, exit — вийти"))
    while True:
        try: line = input(f"\x01\x1b[1;36m\x02voltix\x01\x1b[0m\x02:{sh.cwd}$ " if TTY else f"voltix:{sh.cwd}$ ")
        except (EOFError, KeyboardInterrupt): print(); break
        try:
            if not sh.run(line): break
        except (OSError, serial.SerialException) as e: print("зв'язок із приставкою втрачено:", e); break


if __name__ == "__main__":
    main()
