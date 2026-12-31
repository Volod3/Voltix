#!/usr/bin/env python3
"""GameOS — «мавпячий» тест: випадкові кнопки в усіх програмах, шукаємо падіння і зависання.

  SAN=1 LD_PRELOAD="$(gcc -print-file-name=libasan.so) $(gcc -print-file-name=libubsan.so)" ASAN_OPTIONS=detect_leaks=0 \\
    python3 tools/emulator/monkey.py [секунд=40] [процесів=6] [перше зерно=1]
Зерно друкується: з тим самим зерном тест повторюється крок у крок.
"""
import os, random, shutil, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)

def one(seed, secs):
    from shoot import load, KEYS
    import scenarios as sc
    L = load(); R = random.Random(seed)
    data = os.path.join(HERE, "build", "shoot_data_" + os.environ.get("BOARD", "ultra"), f"monkey{seed}")
    shutil.rmtree(data, ignore_errors=True); os.makedirs(os.path.dirname(data), exist_ok=True)
    for d, src in (("media", "media"), ("apps", "../../apps")):      # картинки, GIF, мелодія і програми — щоб було що відкривати
        src = os.path.join(HERE, src); to = os.path.join(data, "fs", d); os.makedirs(to, exist_ok=True)
        for x in os.listdir(src):
            if os.path.isfile(os.path.join(src, x)): shutil.copy(os.path.join(src, x), to)
    L.emu_start(data.encode(), 0); L.emu_run(5600)
    tools = [n for n in sc._names("tools_app.cpp", "TOOLS")]; apps = [n for n in sc._names("launcher.cpp", "APPS") if n != "Tools"]
    t = time.time(); n = 0
    while time.time() - t < secs:
        kind = R.random()
        name, steps = ("гра", sc.game(R.choice(sc.ALLGAMES))) if kind < .25 else (lambda a: (a, sc.other(a)))(R.choice(apps)) if kind < .65 else (lambda a: (a, sc.tool(a)))(R.choice(tools)) if kind < .9 else ("налаштування", sc.H + [("key", "right"), ("key", "a")])
        print(f"зерно {seed}: {name}", flush=True)
        for s in steps + [("rnd",)] * R.randrange(20, 90):
            if s[0] == "rnd":
                k = KEYS[R.choice("up down left right a a b".split())]; ms = R.choice([40, 60, 60, 60, 300, 900])
                L.emu_key(k, 1, 1); L.emu_key(k, 0, ms); L.emu_run(ms + R.choice([20, 40, 120, 500])); n += 1
                if R.random() < .03: L.emu_set(R.choice([b"ir", b"ble"]), R.randrange(2))
            elif s[0] == "key": L.emu_key(KEYS[s[1]], 1, 1); L.emu_key(KEYS[s[1]], 0, 60); L.emu_run(s[2] if len(s) > 2 else 200)
            elif s[0] == "set": L.emu_set(s[1].encode(), s[2])
            elif s[0] == "wait": L.emu_run(s[1])
    print(f"зерно {seed}: {n} натискань, ціле", flush=True); os._exit(0)

if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] == "--one": one(int(a[1]), float(a[2]))
    secs, procs, first = float(a[0]) if a else 40, int(a[1]) if len(a) > 1 else 6, int(a[2]) if len(a) > 2 else 1
    ps = [(s, subprocess.Popen([sys.executable, os.path.abspath(__file__), "--one", str(s), str(secs)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")) for s in range(first, first + procs)]
    import threading
    outs = {}; ths = [threading.Thread(target=lambda s=s, p=p: outs.__setitem__(s, p.communicate()[0])) for s, p in ps]
    [t.start() for t in ths]; end = time.time() + secs + 60; [t.join(max(1, end - time.time())) for t in ths]; bad = 0; texts = {}
    for s, p in ps:
        if p.poll() is None: p.kill(); time.sleep(.3); print(f"зерно {s}: ЗАВИСЛО"); bad += 1
        o = outs.get(s, ""); err = [l for l in o.split("\n") if "runtime error" in l or "ERROR: Addr" in l]
        for l in o.split("\n"):
            if l.startswith("[text]"): texts[l] = texts.get(l, 0) + 1
        L = [l for l in o.split("\n") if l.startswith("зерно")]
        print("\n".join(dict.fromkeys(err)) or "без помилок", "|", L[-1] if L else o[-800:], "| код", p.returncode)
        if p.returncode or err: bad += 1; open(os.path.join(HERE, "build", f"monkey{s}.log"), "w").write(o)
    print("\n".join(sorted(texts)))                       # з TEXTCHECK=1 — накладання тексту
    sys.exit(bad)
