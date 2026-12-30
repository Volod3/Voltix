#!/usr/bin/env python3
"""GameOS — термінал приставки на ПК (USB-кабель).

  python3 tools/voltix.py                 оболонка: логотип, стан, командний рядок
  python3 tools/voltix.py ls /arduboy     одна команда і вихід
  python3 tools/voltix.py --emu           те саме без приставки: з емулятором (tools/emulator)
Усередині: help. Живий екран і керування стрілками: live. Питання до ШІ: ai <текст>.
"""
import os, re, shlex, shutil, sys, time
EMU = "--emu" in sys.argv[1:2]
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
if EMU:                                             # емулятор: до USB-порту не звертаємось узагалі
    del sys.argv[1]
    from emulator import pcdev
    LOST = (OSError,)
else:
    try: import serial
    except ImportError:                             # pyserial є в PlatformIO — перезапускаємось його Python-ом
        alt = os.path.expanduser("~/.platformio/penv/bin/python")
        if os.path.exists(alt) and not os.environ.get("VOLTIX_ALT"):
            os.environ["VOLTIX_ALT"] = "1"; os.execv(alt, [alt] + sys.argv)
        sys.exit("Потрібен pyserial: pip install pyserial")
    import usb
    LOST = (OSError, serial.SerialException)

TTY = sys.stdout.isatty()
def c(n, s): return f"\x1b[{n}m{s}\x1b[0m" if TTY else s
def cyan(s): return c("1;36", s)
def dim(s): return c("2", s)

ART = """
  ╭──────────────────────────────────╮
 ╭╯ ╭──────────────────────────────╮ ╰╮
 │  │  ▄▀▀ ▄▀▄ █▄ ▄█ █▀▀ ▄▀▄ ▄▀▀   │  │
 │  │  █ █ █▀█ █ ▀ █ █▀  █ █ ▀▀▄   │  │
 │  │   ▀▀ ▀ ▀ ▀   ▀ ▀▀▀  ▀  ▀▀    │  │
 │  ╰──────────────────────────────╯  │
 │     ▄                              │
 │   ▄▄█▄▄                   ╭───╮    │
 │   ▀▀█▀▀            ╭───╮  │ B │    │
 │     ▀              │ A │  ╰───╯    │
 │                    ╰───╯           │
 ╰╮           ━━━━    ━━━━           ╭╯
  ╰──────────────────────────────────╯""".strip("\n").split("\n")
LOGO = """
██╗   ██╗ ██████╗ ██╗  ████████╗██╗██╗  ██╗
██║   ██║██╔═══██╗██║  ╚══██╔══╝██║╚██╗██╔╝
██║   ██║██║   ██║██║     ██║   ██║ ╚███╔╝
╚██╗ ██╔╝██║   ██║██║     ██║   ██║ ██╔██╗
 ╚████╔╝ ╚██████╔╝███████╗██║   ██║██╔╝ ██╗
  ╚═══╝   ╚═════╝ ╚══════╝╚═╝   ╚═╝╚═╝  ╚═╝""".strip("\n").split("\n")


def logo(anim=False):                                # VOLTIX: блакить → фіолет → рожевий; перший раз літери запалює блискавка
    if not TTY: print("\n".join(LOGO)); return
    if shutil.get_terminal_size((100, 30)).columns < 46: print(c("1;96", " V O L T I X")); return
    def col(x): t = x / 43; a, b, k = ((0, 229, 255), (124, 92, 255), t * 2) if t < .5 else ((124, 92, 255), (255, 92, 200), t * 2 - 1); return [round(p + (q - p) * k) for p, q in zip(a, b)]
    def frame(edge):
        o = []
        for y, l in enumerate(LOGO):
            r = "  "
            for x, ch in enumerate(l):
                d = edge - x - y * .8; rgb = col(x) if d > 5 else [255, 255, 255] if d > 0 else None
                r += f"\x1b[38;2;{rgb[0]};{rgb[1]};{rgb[2]}m{ch}" if rgb and ch != " " else " "
            o.append(r + "\x1b[0m\x1b[K")
        return "\n".join(o)
    print()
    if anim:
        for e in range(0, 54, 3): sys.stdout.write(frame(e) + "\x1b[5A\r"); sys.stdout.flush(); time.sleep(.018)
    print(frame(99))

GRAD = [51, 51, 45, 45, 39, 39, 75, 75, 111, 111, 147, 147, 183, 183, 219, 219, 219, 219, 219]
ICONS = {"OS": "◆", "Host": "▣", "Kernel": "⚙", "Uptime": "◷", "Screen": "▤", "CPU": "◼", "Memory": "▦", "PSRAM": "▦", "Disk": "◉", "Battery": "▮", "Network": "≋", "Bluetooth": "ᛒ", "Mode": "☾"}
ANSI = re.compile(r"\x1b\[[0-9;]*m")
def width(s): return len(ANSI.sub("", s))


def bar(part, good_low=True, n=12):                  # смужка: зелена, жовта, червона
    part = min(1, max(0, part)); bad = part if good_low else 1 - part
    k = round(part * n); return c("32" if bad < .6 else "33" if bad < .85 else "31", "━" * k) + dim("━" * (n - k))


def braille(raw, step=1):                            # екран 128×64 → 64×16 знаків
    px = lambda x, y: raw[y // 8 * 128 + x] >> (y & 7) & 1
    D = ((0, 0, 1), (0, 1, 2), (0, 2, 4), (1, 0, 8), (1, 1, 16), (1, 2, 32), (0, 3, 64), (1, 3, 128))
    return ["".join(chr(0x2800 + sum(b for dx, dy, b in D if px(x + dx, y + dy))) for x in range(0, 128, 2)) for y in range(0, 64, 4)]


def device(raw):                                     # корпус приставки з тим, що зараз справді на екрані
    w = 64; o = ["╭" + "─" * (w + 4) + "╮", "│ ╭" + "─" * w + "╮ │"]
    o += ["│ │" + "\x1b[0;96m" + l + "\x1b[0m\0│ │" for l in braille(raw)]
    pad = lambda s: "│ " + s.ljust(w + 2) + " │"
    return o + ["│ ╰" + "─" * w + "╯ │", pad("     ▄"), pad("   ▄▄█▄▄" + " " * 34 + "╭───╮   ╭───╮"), pad("   ▀▀█▀▀" + " " * 34 + "│ B │   │ A │"), pad("     ▀" + " " * 36 + "╰───╯   ╰───╯"), "╰" + "─" * (w + 4) + "╯"]

HELP = """
  Команди виконує сама приставка — ті самі, що в її терміналі (Other → Terminal): ls, cat, grep, find, df, ps,
  echo hi > /notes/a.txt, ls | grep vap, open Snake, wifi on, sudo reboot … Список — нижче, підказка: help <команда>.

  Лише з ПК:
  live                          екран приставки тут, у терміналі: стрілки, Enter = A, Backspace = B, q — вихід
  ai <питання>                  спитати ШІ приставки; він може й виконувати команди. Ctrl+C — зупинити
  dmesg | ai поясни             вихід команди — до ШІ         watch <команда>   повторювати щосекунди
  put <файл на ПК> [куди]       закинути файл        get <файл> [куди на ПК]   забрати файл
  shot <файл.png>               знімок екрана        fetch                     логотип і стан
  key <up|down|left|right|a|b>  натиснути кнопку     type <текст>              ввести текст у клавіатуру на екрані
  home                          головне меню         join <мережа>|<пароль>    під'єднати Wi-Fi
  pm run <файл.hex> | pause | resume | stop          гра в чипі Pro Micro
  bench  crash  power           швидкість диска, останні збої, живлення
  raw <команда прошивки>        службові команди     exit                      вийти
  Tab доповнює команди й файли, ↑ — попередні команди (пам'ятаються між запусками).
"""


class Shell:
    def __init__(self): self.d = pcdev.Dev() if EMU else usb.Dev(); self.words = []; self.cwd = "/"; self.sync()

    def path(self, p):
        p = p if p.startswith("/") else self.cwd.rstrip("/") + "/" + p
        return os.path.normpath(p)

    def info(self): return dict(l.split("\t", 1) for l in self.d.cmd("info") if "\t" in l)

    def fetch(self, anim=False):
        logo(anim)
        i = self.info(); cols = shutil.get_terminal_size((100, 30)).columns
        rows = [cyan("player") + "@" + cyan("voltix"), dim("─" * 30)]
        for k, v in i.items():
            m = re.match(r"(\d+) / (\d+) KB", v); b = re.match(r"(\d+)%", v)
            if m: v = f"{bar(int(m[1]) / max(1, int(m[2])))} {v}"
            elif b: v = f"{bar(int(b[1]) / 100, False)} {v}"
            rows.append(f"{c('36', ICONS.get(k, '·'))} {c('1', k.ljust(10))} {v}")
        rows += ["", "".join(f"\x1b[4{n}m   " for n in range(8)) + "\x1b[0m" if TTY else ""]
        raw = self.d.shot() if TTY and cols >= 72 + max(map(width, rows)) else None
        art = device(raw) if raw else ART; w = max(width(a.replace("\0", "")) for a in art) + 3; print()
        for k in range(max(len(art), len(rows))):
            a = art[k] if k < len(art) else ""; g = f"38;5;{GRAD[min(k, len(GRAD) - 1)]}"
            print(" ".join(["", "".join(c(g, x) if n != 1 or "\0" not in a else x for n, x in enumerate(self.cutart(a)))]) + " " * (w - width(a.replace("\0", ""))) + (rows[k - (1 if raw else 0)] if 0 <= k - (1 if raw else 0) < len(rows) else ""))
        print()

    @staticmethod
    def cutart(a):                                   # рамка | екран | рамка
        m = re.match(r"(.*?)(\x1b\[0;96m.*?\x1b\[0m)\0(.*)", a); return [m[1], m[2], m[3]] if m else [a]

    # ── ШІ: відповідь друкується, команди виконує приставка, небезпечні — лише після «так»
    def ai(self):
        spin = "⠋⠙⠹⠸⠼⠴⠦⠧⠇⠏"; n = 0; line = lambda s: TTY and (sys.stdout.write("\r\x1b[K" + s), sys.stdout.flush())
        try:
            while True:
                r = self.d.cmd("ai-poll", 90); ev, body = (r[0], "\n".join(r[1:])) if r else ("idle", "")
                if ev == "wait":
                    got, pause = (body.split() + ["0", "0"])[:2]; n += 1
                    line(cyan(spin[n % 10]) + dim(" чекаю паузу сервісу, %s с" % pause if pause != "0" else " пише… %s знаків" % got if got != "0" else " думає…")); time.sleep(0.12); continue
                line("")
                if ev == "text":
                    for w in re.findall(r"\s*\S+|\s+$", body): sys.stdout.write(w); sys.stdout.flush(); TTY and time.sleep(0.012)
                    print()
                elif ev == "ask":
                    try: ok = input(f"{c('33', 'ШІ хоче виконати:')} {body.strip()}  [y/N] ").strip().lower() in ("y", "yes", "т", "так")
                    except EOFError: print(); ok = False
                    print("\n".join(self.d.cmd("ai-answer " + ("y" if ok else "n"), 60)))
                else: return
        except KeyboardInterrupt: line(""); print("^C"); self.d.cmd("ai-stop")

    # ── Tab
    def complete(self, text, state):
        import readline
        if state == 0:
            head = readline.get_line_buffer()[:readline.get_begidx()]; first = not head.strip() or head.rstrip().endswith("|") or head.strip() == "sudo"
            if first:
                if not self.words: self.words = [w for l in self.d.cmd("sh help")[:-1] for w in l.split()]
                own = "live put get shot fetch key type home join pm bench crash power raw watch exit ai".split()
                self.found = sorted({w + " " for w in self.words + own if w.startswith(text)})
            else:
                d, _, f = text.rpartition("/"); base = self.path((d + "/") if d or text.startswith("/") else ".")
                try: ls = [l.split(" ", 2) for l in self.d.cmd("ls " + base)]
                except (OSError, ValueError): ls = []
                pre = text[:len(text) - len(f)]; self.found = sorted(pre + x[2] + ("/" if x[0] == "d" else " ") for x in ls if len(x) == 3 and x[0] in "df" and x[2].startswith(f))
        return self.found[state] if state < len(self.found) else None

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
        ask = bool(r) and r[-1].strip() == "AI"
        if ask: r = r[:-1]
        if r: print("\n".join(re.sub(r"\S+/(?=\s|$)", lambda m: c("1;34", m[0]), l) if line.split()[0] in ("ls", "ll", "tree") else l for l in r))
        if ask: self.ai(); return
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
                    px = lambda x, y: raw[y // 8 * 128 + x] >> (y & 7) & 1; tc, tr = shutil.get_terminal_size()
                    if tc < 130 or tr < 36: sys.stdout.write("\x1b[H" + "\r\n".join(["╭" + "─" * 64 + "╮"] + [f"│\x1b[96m{l}\x1b[0m│" for l in braille(raw)] + ["╰" + "─" * 64 + "╯", " стрілки · Enter = A · Backspace = B · q — вихід"])); sys.stdout.flush()
                    else: out = ["\x1b[H" + "┌" + "─" * 128 + "┐"]
                    if tc >= 130 and tr >= 36:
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
        if k == "watch" and rest:
            try:
                while True:
                    r = d.cmd("sh " + rest, 60); print("\x1b[2J\x1b[H" + dim(f"щосекунди: {rest}   Ctrl+C — досить") + "\n" + "\n".join(r)); time.sleep(1)
            except KeyboardInterrupt: print(); return True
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
            d.send("off" if k == "off" else "sh " + line); print("готово; увімкнути знову — утримати A"); return False
        if k == "raw": print("\n".join(d.cmd(rest, 60)))
        elif k == "join": print("\n".join(d.cmd("wifi " + rest, 60)))
        elif k == "power": print("\n".join(d.cmd("pwr")))
        elif k in ("key", "type", "home", "bench", "crash", "pm"): print("\n".join(x for x in d.cmd(line, 60) if x))
        else: self.sh(line)
        return True


def main():
    sh = Shell()
    if len(sys.argv) > 1: sh.run(" ".join(sys.argv[1:]) if len(sys.argv) == 2 else shlex.join(sys.argv[1:])); return
    try:                                            # історія, стрілки, Tab
        import readline; hist = os.path.expanduser("~/.cache/voltix/history"); os.makedirs(os.path.dirname(hist), exist_ok=True)
        if os.path.exists(hist): readline.read_history_file(hist)
        readline.set_history_length(500); readline.set_completer_delims(" |>"); readline.set_completer(sh.complete); readline.set_completion_append_character("") if hasattr(readline, "set_completion_append_character") else None; readline.parse_and_bind("tab: complete")
        import atexit; atexit.register(readline.write_history_file, hist)
    except (ImportError, OSError): pass
    sh.fetch(True); print(dim("help — список команд, exit — вийти"))
    while True:
        try: line = input(f"\x01\x1b[1;{'31' if sh.prompt.startswith('root') else '36'}m\x02{sh.prompt}\x01\x1b[0m\x02" if TTY else sh.prompt)
        except (EOFError, KeyboardInterrupt): print(); break
        try:
            if not sh.run(line): break
        except LOST as e: print("зв'язок із приставкою втрачено:", e); break


if __name__ == "__main__":
    main()
