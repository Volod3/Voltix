#!/usr/bin/env python3
"""GameOS — чи завжди можна вийти. Після випадкових натискань (і видалень усього підряд) кнопка B має довести до головного меню.

  BOARD=ultra python3 tools/emulator/stuck.py [секунд=40] [процесів=4] [перше зерно=1]
Екран, з якого не вийшли, і що далі робить B — у build/stuck_<зерно>_<номер>.png; з тим самим зерном тест повторюється крок у крок.
"""
import ctypes, json, os, random, shutil, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)

def one(seed, secs):
    from shoot import load, KEYS
    import scenarios as sc
    L = load(); R = random.Random(seed); BOARD = os.environ.get("BOARD", "ultra")
    data = os.path.join(HERE, "build", "shoot_data_" + BOARD, f"stuck{seed}"); shutil.rmtree(data, ignore_errors=True); fs = os.path.join(data, "fs")
    for d, src in (("media", "media"), ("apps", "../../apps")):
        src = os.path.join(HERE, src); to = os.path.join(fs, d); os.makedirs(to, exist_ok=True)
        for x in sorted(os.listdir(src)):
            if os.path.isfile(os.path.join(src, x)): shutil.copy(os.path.join(src, x), to)
    def put(p, b):
        p = os.path.join(fs, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(b)
    def fill():                                              # щоб завжди було що видаляти
        for i in range(2): put(f"notes/note{i}.txt", b"hello"); put(f"rec/rec{i}.wav", b"RIFF" + bytes(60)); put(f"one/file{i}.txt", b"x"); put(f"arduboy/Game{i}.hex", b":00000001FF\n")
        put("deep/a/b/c.txt", b"x"); os.makedirs(os.path.join(fs, "empty"), exist_ok=True)
    fill(); L.emu_start(data.encode(), 0); L.emu_run(5600); L.emu_set(b"wifi", R.randrange(2))
    buf = ctypes.create_string_buffer(600)
    def state(): L.emu_state(buf, 600); return json.loads(buf.value.decode("utf-8", "replace"))["name"]
    def key(k, ms=60, wait=300):
        for x in k.split("+"): L.emu_key(KEYS[x], 1, 1); L.emu_key(KEYS[x], 0, ms)
        L.emu_run(ms + wait)
    apps = [n for n in sc._names("launcher.cpp", "APPS") if n != "Tools"]; tools = list(sc._names("tools_app.cpp", "TOOLS")); t = time.time(); n = 0; bad = 0
    while time.time() - t < secs:
        if n % 6 == 0: fill()
        kind = R.random(); name, steps = ("гра", sc.game(R.choice(sc.ALLGAMES))) if kind < .15 else (lambda a: (a, sc.other(a)))(R.choice(apps + ["Files"] * 6 + ["Notes", "My apps"] * 2)) if kind < .8 else (lambda a: (a, sc.tool(a)))(R.choice(tools))
        log = []
        for s in steps:
            if s[0] == "key": key(s[1], 60, s[2] if len(s) > 2 else 140)
            elif s[0] == "wait": L.emu_run(s[1])
        for _ in range(R.randrange(2, 9)):
            a = R.random()
            if a < .35:                                      # видалення: меню дій → один із пунктів → «Yes»
                key("a", 900, 300)
                for _ in range(R.randrange(0, 9)): key("down", 60, 60)
                log.append("меню"); key("a"); key("right"); key("a", 60, 900)
            elif a < .45: key("a", 900, 300); log.append("A…")
            else: k = R.choice("up down down left right a a a b".split()); key(k, 60, R.choice([60, 200, 700])); log.append(k)
        where = state()
        for step in ("b b b last b b b last b left last b b hold b last b b ab b b b left last b ab b left last b b ab b b hold b b b b b b yes b b yes b b b last b yes b last b b b yes b b last b".split()):
            if state() == "Main menu": break
            if step == "hold": key("b", 1500, 400)
            elif step == "last": key("up", 60, 250); key("a", 60, 700)      # меню паузи: останній пункт — «Exit»
            elif step == "yes":
                if state() in ("My apps", "My games", "Files", "Notes"): key("right", 60, 300); key("a", 60, 700)   # «Вийти, не зберігши?» — «Yes»
            elif step == "left": key("left", 60, 400)                      # гра на двох: B — ракетка, пауза — ←
            elif step == "ab": key("a+b", 1900, 500); key("up"); key("a", 60, 900)
            else: key("b", 60, 420)
        else:
            if state() != "Main menu":
                bad += 1; print(f"зерно {seed}: НЕ ВИЙТИ з {state()} ({name}, був {where}) після: {' '.join(log)}", flush=True); fr = ctypes.create_string_buffer(1024); L.emu_frame(fr); fr = fr.raw
                from PIL import Image
                def pic(b):
                    im = Image.new("L", (128, 64)); [im.putpixel((x, p * 8 + k), 255) for p in range(8) for x in range(128) for k in range(8) if b[p * 128 + x] >> k & 1]; return im.resize((256, 128), 0)
                sheet = Image.new("L", (6 * 260, 3 * 132), 90); sheet.paste(pic(fr), (0, 0))      # перший кадр — де застрягли, далі — що дає кожне наступне B
                for i in range(1, 18):
                    b2 = ctypes.create_string_buffer(1024); key("b", 60, 420); L.emu_frame(b2); sheet.paste(pic(b2.raw), (i % 6 * 260, i // 6 * 132))
                sheet.save(os.path.join(HERE, "build", f"stuck_{seed}_{bad}.png"))
                L.emu_set(b"home", 0); L.emu_run(500)
        n += 1
    print(f"зерно {seed}: {n} заходів, не вийшли {bad} разів", flush=True); os._exit(1 if bad else 0)

if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] == "--one": one(int(a[1]), float(a[2]))
    secs, procs, first = float(a[0]) if a else 40, int(a[1]) if len(a) > 1 else 4, int(a[2]) if len(a) > 2 else 1
    ps = [subprocess.Popen([sys.executable, os.path.abspath(__file__), "--one", str(s), str(secs)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace") for s in range(first, first + procs)]; rc = 0; end = time.time() + secs + 45
    for s, p in enumerate(ps, first):
        try: o = p.communicate(timeout=max(1, end - time.time()))[0]
        except subprocess.TimeoutExpired: p.kill(); o = p.communicate()[0] + f"\nзерно {s}: ПРОГРАМА ЗАВИСЛА"; rc += 1
        print("\n".join(l for l in o.split("\n") if l.startswith("зерно") or "runtime error" in l or "ERROR: Addr" in l or "Traceback" in l or "Error:" in l) or o[-600:]); rc += bool(p.returncode)
    sys.exit(rc)
