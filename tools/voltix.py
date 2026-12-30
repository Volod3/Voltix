#!/usr/bin/env python3
"""GameOS — термінал приставки на ПК (USB-кабель).

  python3 tools/voltix.py                 оболонка: логотип, стан, командний рядок
  python3 tools/voltix.py ls /arduboy     одна команда і вихід
Усередині: help. Живий екран і керування стрілками: live.
"""
import os, re, shlex, sys, time
try:
    import serial                                   # noqa: F401
except ImportError:                                 # pyserial є в PlatformIO — перезапускаємось його Python-ом
    alt = os.path.expanduser("~/.platformio/penv/bin/python")
    if os.path.exists(alt) and not os.environ.get("VOLTIX_ALT"):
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
  Команди виконує сама приставка — ті самі, що в її терміналі (Other → Terminal): ls, cat, grep, find, df, ps,
  echo hi > /notes/a.txt, ls | grep vap, open Snake, wifi on, sudo reboot … Список — нижче, підказка: help <команда>.

  Лише з ПК:
  live                          екран приставки тут, у терміналі: стрілки, Enter = A, Backspace = B, q — вихід
  put <файл на ПК> [куди]       закинути файл        get <файл> [куди на ПК]   забрати файл
  shot <файл.png>               знімок екрана        fetch                     логотип і стан
  key <up|down|left|right|a|b>  натиснути кнопку     type <текст>              ввести текст у клавіатуру на екрані
  home                          головне меню         join <мережа>|<пароль>    під'єднати Wi-Fi
  pm run <файл.hex> | pause | resume | stop          гра в чипі Pro Micro
  bench  crash  power           швидкість диска, останні збої, живлення
  raw <команда прошивки>        службові команди     exit                      вийти
"""


class Shell:
    def __init__(self): self.d = usb.Dev(); self.cwd = "/"; self.sync()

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

    def sync(self):
        r = [x for x in self.d.cmd("sh pwd") if x.startswith("/")]; self.cwd = r[0].strip() if r else "/"
        r = [x for x in self.d.cmd("sh-prompt") if x.rstrip()[-1:] in "$#" and x.strip()]; self.prompt = r[0].rstrip() + " " if r else f"voltix:{self.cwd}$ "

    def sh(self, line):                              # рядок цілком — оболонці приставки
        r = self.d.cmd("sh " + line, 90)
        if r and r[-1].strip() == "PASSWORD":
            import getpass
            ok = self.d.cmd("sh-pass " + getpass.getpass("пароль sudo: "))
            if not ok or "granted" not in ok[-1]: print("sudo: неправильний пароль"); return
            r = self.d.cmd("sh " + line, 90)
        print("\n".join(r))
        if line.split()[0] in ("cd", "sudo", "su", "exit"): self.sync()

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
        line = line.strip(); k, _, rest = line.partition(" ")
        if not k: return True
        d = self.d
        if k in ("exit", "quit", "logout") and (k != "exit" or not self.prompt.startswith("root")): return False
        if k == "help" and not rest: print(HELP); self.sh("help"); return True
        if k in ("fetch", "neofetch", "fastfetch"): self.fetch(); return True
        if k == "clear": print("\x1b[2J\x1b[H", end=""); return True
        if k == "live": self.live(); return True
        if k in ("cmatrix", "sl"): print("це мультфільм — він на екрані приставки: Other → Terminal → " + k); return True
        if k in ("put", "get", "shot"):
            try: v = shlex.split(rest)
            except ValueError as e: print(e); return True
            if k == "shot" and (not v or not v[0].endswith(".png")): self.sh(line); return True     # без назви файлу на ПК — знімок на диск приставки
            if not v: print("бракує аргументів, дивись help"); return True
            if k == "shot": d.shot(v[0]); print(v[0])
            elif k == "put":
                if not os.path.isfile(v[0]): print("на ПК немає файлу", v[0]); return True
                to = v[1] if len(v) > 1 else "./"; t = self.path(to); d.put(v[0], t.rstrip("/") + "/" + os.path.basename(v[0]) if to.endswith("/") else t)
            else:
                b = self.read(self.path(v[0])); out = v[1] if len(v) > 1 else os.path.basename(v[0])
                if b is None: print("немає такого файлу")
                elif os.path.exists(out): print("на ПК вже є", out, "— вкажи іншу назву")
                else: open(out, "wb").write(b); print("збережено", out, len(b), "байт")
            return True
        if k == "off" or re.fullmatch(r"(sudo )?(reboot|poweroff)", line) and self.prompt.startswith("root"):
            d.s.write((("off" if k == "off" else "sh " + line) + "\n").encode()); print("готово; увімкнути знову — утримати A"); return False
        if k == "raw": print("\n".join(d.cmd(rest, 60)))
        elif k == "join": print("\n".join(d.cmd("wifi " + rest, 60)))
        elif k == "power": print("\n".join(d.cmd("pwr")))
        elif k in ("key", "type", "home", "bench", "crash", "pm"): print("\n".join(x for x in d.cmd(line, 60) if x))
        else: self.sh(line)
        return True


def main():
    sh = Shell()
    if len(sys.argv) > 1: sh.run(" ".join(sys.argv[1:]) if len(sys.argv) == 2 else shlex.join(sys.argv[1:])); return
    try: import readline                            # noqa: F401  історія та редагування рядка
    except ImportError: pass
    sh.fetch(); print(dim("help — список команд, exit — вийти"))
    while True:
        try: line = input(f"\x01\x1b[1;{'31' if sh.prompt.startswith('root') else '36'}m\x02{sh.prompt}\x01\x1b[0m\x02" if TTY else sh.prompt)
        except (EOFError, KeyboardInterrupt): print(); break
        try:
            if not sh.run(line): break
        except (OSError, serial.SerialException) as e: print("зв'язок із приставкою втрачено:", e); break


if __name__ == "__main__":
    main()
