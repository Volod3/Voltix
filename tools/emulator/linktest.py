#!/usr/bin/env python3
"""Дві приставки в одному ПК: Ultra і світла знайомляться, пишуть одна одній і передають файли; пакети губляться, як у житті.
    LOSS=20 python3 linktest.py [аркуш.png]     BOARDS=ultra,wroom  PORT=47310
Кожна живе у своєму процесі, час в обох іде разом (кроками по 20 мс)."""
import ctypes, multiprocessing as mp, os, shutil, sys, tempfile, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); BOARDS = os.environ.get("BOARDS", "ultra,wroom").split(","); LOSS = os.environ.get("LOSS", "20"); PORT = os.environ.get("PORT", "47310")

def console(idx, board, data, pipe):
    os.environ.update(EMU_LINK=str(idx), EMU_LOSS=LOSS, EMU_PORT=PORT, BOARD=board, NOBUILD="1"); null = os.open(os.devnull, os.O_WRONLY); os.dup2(null, 1); os.dup2(null, 2)
    import shoot
    L = shoot.load(); L.emu_start(data.encode(), 0); buf = ctypes.create_string_buffer(1024)
    while True:
        c = pipe.recv()
        if c[0] == "run": L.emu_run(c[1]); pipe.send(1)
        elif c[0] == "key": L.emu_key(shoot.KEYS[c[1]], 1, 1); L.emu_key(shoot.KEYS[c[1]], 0, 60); pipe.send(1)
        elif c[0] == "hold": [L.emu_key(shoot.KEYS[k], int(c[2]), 1) for k in c[1].split("+")]; pipe.send(1)      # натиснути (1) чи відпустити (0) — час іде через run
        elif c[0] == "type": L.emu_type(c[1].encode()); L.emu_run(60); L.emu_set(b"enter", 1); pipe.send(1)
        elif c[0] == "set": L.emu_set(c[1].encode(), c[2]); pipe.send(1)
        elif c[0] == "shot": L.emu_frame(buf); pipe.send(buf.raw)
        else: os._exit(0)

class Pair:
    def __init__(self):
        self.dirs = [tempfile.mkdtemp(prefix="link%d_" % i) for i in range(2)]; self.p = []; self.shots = []
        for i, b in enumerate(BOARDS): a, c = mp.Pipe(); q = mp.Process(target=console, args=(i, b, self.dirs[i], c), daemon=True); q.start(); self.p.append(a)
        self.run(5600)
        for i in range(2): self.ask(i, "set", "ss", 0)
    def ask(self, i, *c): self.p[i].send(c); return self.p[i].recv()
    def run(self, ms, step=20):
        for _ in range(max(1, ms // step)):
            for p in self.p: p.send(("run", step))
            for p in self.p: p.recv()
    def key(self, i, *ks, wait=300):
        for k in ks: self.ask(i, "key", k); self.run(wait)
    def shot(self, name):
        for i in range(2): self.shots.append((f"{name} {'AB'[i]}", self.ask(i, "shot")))
    def path(self, i, p): return os.path.join(self.dirs[i], "fs", p.lstrip("/"))
    def put(self, i, p, d): os.makedirs(os.path.dirname(self.path(i, p)), exist_ok=True); open(self.path(i, p), "wb").write(d)
    def until(self, f, ms=30000):
        t = 0
        while t < ms:
            if f(): return t
            self.run(100); t += 100
        return None
    def app(self, i, name):
        os.environ["BOARD"] = BOARDS[i]; import importlib, scenarios; importlib.reload(scenarios)
        for s in scenarios.other(name):
            if s[0] == "set": self.ask(i, *s)
            elif s[0] == "key": self.key(i, s[1], wait=s[2] if len(s) > 2 else 260)
            else: self.run(s[1])

def main():
    ctx = Pair(); bad = 0
    def ok(name, v, more=""):
        nonlocal bad; bad += not v; print(("  так  " if v else "  НІ   ") + name, more, flush=True)
    gdir = os.path.join(HERE, "..", "..", "games"); game = next((os.path.join(gdir, f) for f in sorted(os.listdir(gdir)) if f.endswith(".vap")), None) if os.path.isdir(gdir) else None
    vap = open(game, "rb").read() if game else b"--[[ GameOS app\nname = Test\ntype = game\n]]\nfunction draw() center(20, 'hi') end\n" * 1
    big = bytes((i * 7 + i // 251) & 255 for i in range(60000)); ctx.put(0, "/arduboy/Big game.hex", big); ctx.put(1, "/games/Mine.vap", vap)
    ctx.app(0, "Friends"); ctx.shot("радар"); ctx.app(1, "Friends")
    fr = lambda i: open(ctx.path(i, "/.friends"), encoding="utf-8").read() if os.path.exists(ctx.path(i, "/.friends")) else ""
    ctx.run(6000); ctx.shot("поруч"); ctx.key(0, "a"); ctx.run(1500); ctx.shot("просить"); ctx.key(1, "a"); t = ctx.until(lambda: fr(0).count("\n") == 2 and fr(1).count("\n") == 2, 8000); ok("познайомились", t is not None, fr(0).replace("\n", " / "))
    ctx.run(2500); ctx.key(0, "a"); ctx.key(1, "a"); ctx.run(300); ctx.shot("порожньо")
    chat = lambda i: "".join(open(os.path.join(r, f), encoding="utf-8").read() for r, _, fs in os.walk(ctx.path(i, "/.chats")) for f in fs)
    for k, (i, s) in enumerate(((0, "Привіт! Я тут, а ти де?"), (1, "Поруч) Хочеш нову гру?"), (0, "Так, кидай, і я тобі одну дам, вона класна"), (1, "ok"))):
        ctx.key(i, "a"); ctx.ask(i, "type", s); t = ctx.until(lambda: s in chat(1 - i) and s in chat(i), 12000); ok(f"повідомлення {k + 1}", t is not None and chat(1 - i).count(s) == 1 and ">" in chat(i), f"{t} мс")
    ctx.run(600); ctx.shot("розмова")
    ctx.key(1, "right"); ctx.key(1, "down"); ctx.key(1, "down"); ctx.key(1, "a"); ctx.run(900); ctx.shot("махає"); ctx.run(2200)
    # гра зі світлої на Ultra: у My games, під тим самим ім'ям
    ctx.key(1, "right"); ctx.key(1, "down"); ctx.key(1, "a"); ctx.run(300); ctx.shot("що надіслати"); ctx.key(1, "a"); ctx.run(300); ctx.shot("вибір"); ctx.key(1, "a"); ctx.run(1500); ctx.shot("пропозиція"); ctx.key(0, "a")
    got = ctx.path(0, "/games/Mine.vap"); t = ctx.until(lambda: os.path.exists(got), 15000); ok("гра .vap", t is not None and open(got, "rb").read() == vap, f"{len(vap)} Б за {t} мс"); ctx.run(700); ctx.shot("готово"); ctx.key(0, "b"); ctx.key(1, "b"); ctx.run(400)
    # велика гра з Ultra на світлу
    ctx.key(0, "right"); ctx.key(0, "down"); ctx.key(0, "a"); ctx.key(0, "down"); ctx.key(0, "a"); ctx.key(0, "a"); ctx.run(1500); ctx.key(1, "a"); ctx.run(700); ctx.shot("їде")
    got = ctx.path(1, "/arduboy/Big game.hex"); t = ctx.until(lambda: os.path.exists(got), 60000); same = t is not None and open(got, "rb").read() == big; ok("гра 60 КБ", same, f"за {t} мс, {60000 / 1.024 / max(1, (t or 1) + 700):.0f} КБ/с"); ctx.run(500); ctx.shot("обидва"); ctx.key(0, "b"); ctx.key(1, "b")
    # відмова, скасування, зникнення
    def send(): ctx.key(0, "right"); ctx.key(0, "down"); ctx.key(0, "a"); ctx.key(0, "down"); ctx.key(0, "a"); ctx.key(0, "a"); ctx.run(1500)
    send(); ctx.key(1, "b"); ctx.run(1500); ctx.shot("відмова"); ctx.key(0, "b"); ctx.run(300)
    send(); ctx.key(1, "a", wait=60); ctx.key(1, "b"); ctx.run(1500); ctx.shot("скасовано"); ctx.key(0, "b"); ctx.run(300)
    parts = [i for i in range(2) if os.path.exists(ctx.path(i, "/.link.part"))]; ok("недокачане прибрано", not parts, str(parts)); ok("другої копії немає", not os.path.exists(ctx.path(1, "/arduboy/Big game 2.hex")))
    ctx.ask(1, "set", "home", 1); ctx.run(9000); ctx.key(0, "a"); ctx.ask(0, "type", "Ти ще тут?"); ctx.run(25000); ok("не дійшло — позначено", "!" in chat(0)); ctx.shot("пішов")
    for p in ctx.p: p.send(("quit",))
    if len(sys.argv) > 1:
        from PIL import Image, ImageDraw, ImageFont
        im = Image.new("RGB", (4 * 264, (len(ctx.shots) + 3) // 4 * 146), (40, 40, 48)); d = ImageDraw.Draw(im); import shoot
        for k, (nm, raw) in enumerate(ctx.shots): x, y = k % 4 * 264, k // 4 * 146; d.text((x + 2, y), nm, fill=(255, 255, 255), font=ImageFont.truetype("DejaVuSans.ttf", 10)); im.paste(shoot.frame_png(raw).resize((256, 128), Image.NEAREST), (x, y + 13))
        im.save(sys.argv[1])
    for x in ctx.dirs: shutil.rmtree(x, ignore_errors=True)
    print("усе гаразд" if not bad else f"помилок: {bad}", flush=True); os._exit(bad > 0)
if __name__ == "__main__": main()
