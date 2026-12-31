#!/usr/bin/env python3
"""GameOS — картинки ігор Arduboy для «Get games» і для екрана запуску гри.

  git clone --depth 1 https://github.com/eried/ArduboyCollection /tmp/ac
  python3 -I tools/arduboy_index.py /tmp/ac docs/arduboy.txt
  BOARD=ultra bash tools/emulator/build.sh
  python3 -I tools/arduboy_pics.py /tmp/ac                 # → docs/arduboy.pic, близько двох хвилин
  python3 -I tools/arduboy_pics.py /tmp/ac --sheet аркуш   # ще й аркуші, щоб переглянути очима

Жодної чужої картинки тут немає: кожну гру запускає емулятор прошивки і знімає два її справжні кадри —
заставку і саму гру. Файл читає src/system/pics.cpp, там же описано формат.
"""
import ctypes, math, os, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
SO = os.environ.get("SO") or os.path.join(HERE, "emulator", "build", "libgameos_ultra.so"); INDEX = os.path.join(ROOT, "docs", "arduboy.txt"); OUT = os.path.join(ROOT, "docs", "arduboy.pic")
POP = [bin(i).count("1") for i in range(256)]
# Де вибір на око кращий за автоматичний. "swap" — заставка й гра навпаки, "rich" — найдетальніший нерухомий екран замість останнього,
# "=Назва" — картинки іншої гри, (a, b) — секунди від запуску для заставки і для гри (None — лишити як є, 0 — без другого кадру)
FIX = {"Harambe's Revenge": "swap", "Lasers": "swap", "IDOUDO": "swap", "Evade": (15.5, 23.3), "Ardumania": (18.9, 22.8), "Breakout-V": (11.2, None), "Roo Run": (16.1, 18.1), "Unicorn Dash": (None, 0),
       "Blocks": (None, 17.0), "Pyoro!": (12.5, 12.8), "Siege": (11.3, 0), "101 Starships": (15.9, 16.3), "BigBlackBox": (17.6, 0), "Gilbert in the Downland": (11.9, 13.2), "Fanboat": (None, 4.8),
       "Chrome Dino": (None, 11.4), "Chrome Dino - Halloween": (None, 11.7), "Dominoes 'All Fives'": (12.5, 22.5), "Coder's Toolbox": (14.0, 15.8), "Minesweeper": (14.0, 18.1), "Love Tester": (12.5, 14.0),
       "Leanna the Lion": (14.8, 16.9), "Nohzdyve": (4.8, 13.8), "Space Battle - Trench Run": (5.3, 14.9), "ZooEscape": (8.0, 16.6)}
FIX.update({f"Lode Runner (Level {x})": "=Lode Runner (Level 1 to 40)" for x in ("41 to 80", "81 to 120", "120 to 154")})
FIX.update(dict.fromkeys(("Joustish", "Orbs", "Picovaders", "Tackle Box", "Jet Pac", "The Quest for Truth", "The Quest for Truth 2", "Space Knife", "CosmicPods", "TiMiNoo", "Sudoku-NBP", "Magic 8 Arduball",
       "Epic Mini Games!", "ArduSaver", "Oh, You're Gunna Die"), "rich"))

# ── Знімання: один процес — одна гра ─────────────────────────────────────────
STEP, IDLE = 50, 11000                                # знімок кожні 50 мс; стільки мс гру не чіпаємо — вийде заставка
KEYS = [(4, 1500), (4, 1500), (3, 1500), (4, 1500), (4, 1100), (1, 1100), (4, 1100), (3, 1100), (4, 1100), (5, 1100)]      # далі тиснемо: A, A, вправо, A…
def one(hexf, out):
    L = ctypes.CDLL(SO); L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]; L.emu_frame.argtypes = [ctypes.c_char_p]; L.emu_set.argtypes = [ctypes.c_char_p, ctypes.c_int]; L.emu_pc.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
    data = tempfile.mkdtemp(prefix="abpic"); os.makedirs(data + "/fs/arduboy"); shutil.copy(hexf, data + "/fs/arduboy/g.hex")
    def tap(k, ms): L.emu_key(k, 1, 1); L.emu_key(k, 0, ms)
    b = ctypes.create_string_buffer(65536); fb = ctypes.create_string_buffer(1024); fr = []
    L.emu_start(data.encode(), 0); L.emu_run(1200); L.emu_set(b"pad", 1); L.emu_pc(b"mode arduboy", b, 65536); L.emu_run(600)
    for wait in (700, 700, 120): tap(4, 90); L.emu_run(wait)
    def run(ms, phase):
        for _ in range(ms // STEP):
            L.emu_run(STEP); L.emu_frame(fb); f = fb.raw
            if fr and fr[-1][2] == f and fr[-1][0] == phase: fr[-1][1] += 1
            else: fr.append([phase, 1, f])
    run(IDLE, 0)
    for i, (k, ms) in enumerate(KEYS): tap(k, 140); run(ms, i + 1)
    with open(out, "wb") as o:
        for ph, c, f in fr: o.write(bytes([ph]) + c.to_bytes(2, "little") + f)
    shutil.rmtree(data, ignore_errors=True); os._exit(0)            # без деструкторів: потоки прошивки ще живі
def frames(path):
    d = open(path, "rb").read(); return [(d[o], int.from_bytes(d[o + 1:o + 3], "little"), d[o + 3:o + 1027]) for o in range(0, len(d), 1027)]

# ── Вибір двох кадрів ────────────────────────────────────────────────────────
def lit(f): return sum(POP[b] for b in f)
def detail(f): return sum(sum(POP[a ^ b] for a, b in zip(r, r[1:])) + sum(POP[(a ^ a >> 1) & 127] for a in r) for r in (f[p * 128:p * 128 + 128] for p in range(8)))
def at(fr, sec):
    t = 0
    for _, c, f in fr:
        t += c
        if t * STEP >= sec * 1000: return f
    return fr[-1][2]
def kinds(path): return {hash(f) for _, c, f in frames(path) if lit(f) >= 40}
def other_scene(a, b):                                # інший екран, а не той самий із рухом
    return sum(POP[x ^ y] for x, y in zip(a, b)) > 0.62 * max(1, sum(POP[x | y] for x, y in zip(a, b)))
def scenes(fr):                                       # [(скільки тривала, [(кадр, скільки)])]
    r = []
    for _, c, f in fr:
        if r and not other_scene(r[-1][1][-1][0], f): r[-1][0] += c; r[-1][1].append((f, c))
        else: r.append([c, [(f, c)]])
    return r
def best(sc): return max(sc[1], key=lambda x: min(x[1], 20) * 25 + min(detail(x[0]), 2600))[0]
def idle_seen(fr):
    seen = {}
    for ph, c, f in fr:
        if not ph: seen[f] = seen.get(f, 0) + c
    return seen.items()
def choose(job):
    path, fix, common = job; fr = frames(path); title = None
    good = lambda sc: sc[0] * STEP >= 1400 and lit(best(sc)) >= 60 and hash(best(sc)) not in common
    # гра показує логотип студії, а потім стоїть на заставці й чекає: беремо останній довгий екран до першого натискання
    idle = [f for f in fr if not f[0]]
    for part in (idle, [f for f in fr if f[0] <= 2]):
        ok = [sc for sc in scenes(part) if good(sc)]
        if ok: title = best(ok[-1]); break
    if title is None:
        ok = [f for _, c, f in idle if lit(f) >= 60 and hash(f) not in common]
        if ok: title = max(ok, key=detail)
    if fix == "rich": title = max((x for x in idle_seen(fr) if hash(x[0]) not in common and lit(x[0]) >= 60), key=lambda x: min(x[1], 30) * 30 + min(detail(x[0]), 2600), default=(title,))[0]
    if type(fix) is tuple and fix[0] is not None: title = at(fr, fix[0])
    seen = {}
    for ph, c, f in fr:
        if ph >= 3: seen[f] = seen.get(f, 0) + c
    ok = [f for f in seen if lit(f) >= 60 and hash(f) not in common and (not title or sum(POP[a ^ b] for a, b in zip(f, title)) >= 500)]
    game = max(ok, key=lambda f: min(detail(f), 2400) + min(seen[f], 10) * 20, default=None)
    if type(fix) is tuple and fix[1] is not None: game = at(fr, fix[1]) if fix[1] else None
    if title is None or fix == "swap" and game: title, game = game, title
    return title, game

# ── Стиснення ────────────────────────────────────────────────────────────────
def contexts(f):                                      # (контекст із 12 сусідів, точка) зліва направо, згори вниз
    r = [[0] * 136 for _ in range(66)]; o = []
    for y in range(64):
        c, u, v = r[y + 2], r[y + 1], r[y]
        for x in range(128):
            i = x + 4; b = f[(y >> 3) * 128 + x] >> (y & 7) & 1
            o.append((c[i-1] | c[i-2] << 1 | c[i-3] << 2 | c[i-4] << 3 | u[i-2] << 4 | u[i-1] << 5 | u[i] << 6 | u[i+1] << 7 | u[i+2] << 8 | v[i-1] << 9 | v[i] << 10 | v[i+1] << 11, b)); c[i] = b
    return o
def encode(cx, prob):
    x1, x2, o = 0, 0xFFFFFFFF, bytearray()
    for c, b in cx:
        mid = x1 + ((x2 - x1) >> 8) * prob[c]
        if b: x2 = mid
        else: x1 = mid + 1
        while not (x1 ^ x2) & 0xFF000000: o.append(x2 >> 24); x1 = x1 << 8 & 0xFFFFFFFF; x2 = (x2 << 8 & 0xFFFFFFFF) | 255
    o += x2.to_bytes(4, "big")                          # будь-яке число з [x1, x2]; хвіст із 0x00 декодер додумає сам
    for n in range(1, 5):                               # найкоротший хвіст, що лишається в межах
        v = (x1 + (1 << (32 - 8 * n)) - 1) >> (32 - 8 * n) << (32 - 8 * n)
        if v <= x2: return bytes(o[:-4]) + v.to_bytes(4, "big")[:n]
    return bytes(o)
def name_hash(s):
    h = 2166136261
    for ch in s.lower():
        if ch.isascii() and ch.isalnum(): h = (h ^ ord(ch)) * 16777619 & 0xFFFFFFFF
    return h

def main():
    if not os.environ.get("PYTHONHASHSEED"): os.environ["PYTHONHASHSEED"] = "0"; os.execv(sys.executable, [sys.executable] + sys.argv)      # hash() має бути однаковий у всіх процесах
    src = sys.argv[1]; games = []
    for l in open(INDEX, encoding="utf-8"):
        if l.strip() and l[0] not in "!*#": f = l.rstrip("\n").split("|"); games.append((f[0], f[4]))
    work = os.environ.get("KEEP") or tempfile.mkdtemp(prefix="abpics"); os.makedirs(work, exist_ok=True); path = lambda i: os.path.join(work, f"{i:03d}.bin")
    def shoot(i):
        if os.path.exists(path(i)): return
        try: r = subprocess.run([sys.executable, "-I", os.path.abspath(__file__), "--one", os.path.join(src, games[i][1]), path(i)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=90)
        except subprocess.TimeoutExpired: print("не запустилась:", games[i][0])
    jobs = int(os.environ.get("JOBS", 6))
    with ThreadPoolExecutor(jobs) as ex: list(ex.map(shoot, range(len(games))))
    with ProcessPoolExecutor(jobs) as ex:
        count = {}
        for k in ex.map(kinds, [path(i) for i in range(len(games))], chunksize=8):
            for h in k: count[h] = count.get(h, 0) + 1
        common = {h for h, n in count.items() if n >= 3}              # однакове в кількох іграх — логотип студії чи бібліотеки, а не гра
        pics = list(ex.map(choose, [(path(i), FIX.get(games[i][0]), common) for i in range(len(games))], chunksize=8)); at_name = {g[0]: i for i, g in enumerate(games)}
    for i, g in enumerate(games):
        f = FIX.get(g[0], "")
        if f[:1] == "=": pics[i] = (pics[at_name[f[1:]]][0], pics[i][1] or pics[at_name[f[1:]]][1])
    flat = [f for p in pics for f in p]
    with ProcessPoolExecutor(jobs) as ex: cx = list(ex.map(contexts, [f for f in flat if f], chunksize=16))
    n = [[1, 1] for _ in range(4096)]
    for l in cx:
        for c, b in l: n[c][b] += 1
    prob = bytes(max(1, min(255, round(256 * o / (z + o)))) for z, o in n); data = bytearray(); off = [0]; it = iter(cx)
    for f in flat:
        if f: data += encode(next(it), prob)
        off.append(len(data))
    with open(OUT, "wb") as o:
        o.write(b"VPIC" + len(games).to_bytes(2, "little") + (2).to_bytes(2, "little") + prob)
        for t, p in games: o.write(name_hash(t).to_bytes(4, "little") + name_hash(re.sub(r"\.hex$", "", os.path.basename(p), flags=re.I)).to_bytes(4, "little"))
        for v in off: o.write(v.to_bytes(3, "little"))
        o.write(data)
    print(len(games), "ігор,", sum(1 for f in flat if f), "кадрів,", os.path.getsize(OUT), "байтів")
    if "--sheet" in sys.argv: sheets(games, pics, sys.argv[sys.argv.index("--sheet") + 1])
    if not os.environ.get("KEEP"): shutil.rmtree(work)

def sheets(games, pics, out, per=66):
    from PIL import Image, ImageDraw
    def img(f): return Image.frombytes("1", (128, 64), bytes(sum((f[(y >> 3) * 128 + x * 8 + b] >> (y & 7) & 1) << (7 - b) for b in range(8)) for y in range(64) for x in range(16)))
    for k in range(0, len(games), per):
        part = range(k, min(k + per, len(games))); sh = Image.new("RGB", (6 * 264, (len(part) + 5) // 6 * 80), (50, 50, 80)); d = ImageDraw.Draw(sh)
        for j, i in enumerate(part):
            x, y = j % 6 * 264 + 2, j // 6 * 80 + 1
            for q in (0, 1):
                if pics[i][q]: sh.paste(img(pics[i][q]).convert("RGB"), (x + 130 * q, y))
            d.text((x, y + 65), f"{i} {games[i][0][:36]}", fill=(255, 255, 120))
        sh.save(f"{out}{k // per}.png")

if __name__ == "__main__":
    if sys.argv[1] == "--one": one(sys.argv[2], sys.argv[3])
    main()
