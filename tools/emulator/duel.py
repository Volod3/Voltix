#!/usr/bin/env python3
"""Дуель у Shahed між двома приставками (два процеси, радіо з утратами — як у linktest.py); на обох грає автопілот.
    LOSS=20 python3 duel.py [аркуш.png]     BOARDS=ultra,ultra  LEAVE=1 — гість посеред гри виходить, господар має це побачити
Наприкінці обидві мають показати той самий рахунок (навхрест)."""
import ctypes, multiprocessing as mp, os, re, shutil, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); BOARDS = os.environ.get("BOARDS", "ultra,ultra").split(","); LEAVE = os.environ.get("LEAVE") == "1"

def console(idx, board, data, log, pipe):
    os.environ.update(EMU_LINK=str(idx), EMU_LOSS=os.environ.get("LOSS", "20"), EMU_PORT=os.environ.get("PORT", "47330"), BOARD=board, NOBUILD="1", SHAHED_BOT="1", SHAHED_LOG="1"); os.dup2(os.open(os.devnull, os.O_WRONLY), 1); os.dup2(os.open(log, os.O_WRONLY | os.O_CREAT), 2)
    import scenarios, shoot
    L = shoot.load(); L.emu_start(data.encode(), 0); buf = ctypes.create_string_buffer(1024); shoot.DATA = data
    while True:
        c = pipe.recv()
        if c[0] == "run": L.emu_run(c[1])
        elif c[0] == "steps": shoot.run(L, "d", c[1], data)
        elif c[0] == "game": shoot.run(L, "d", scenarios.game("Shahed") + ([("key", "a"), ("wait", 900)] if board == "wroom" else []) + [("wait", 700), ("key", "left"), ("key", "a"), ("wait", 500)], data)
        elif c[0] == "shot": L.emu_frame(buf); pipe.send(buf.raw); continue
        else: os._exit(0)
        pipe.send(1)

def main():
    dirs = [tempfile.mkdtemp(prefix="duel%d_" % i) for i in range(2)]; logs = [d + "/log" for d in dirs]; P = []; shots = []; bad = 0
    for i, b in enumerate(BOARDS): a, c = mp.Pipe(); mp.Process(target=console, args=(i, b, dirs[i], logs[i], c), daemon=True).start(); P.append(a)
    def both(*c): [p.send(c) for p in P]; return [p.recv() for p in P]
    def one(i, *c): P[i].send(c); return P[i].recv()
    def run(ms): [both("run", 20) for _ in range(ms // 20)]
    def shot(name): [shots.append((name + " " + "AB"[i], r)) for i, r in enumerate(both("shot"))]
    def ok(name, v, more=""): nonlocal bad; bad += not v; print(("  так  " if v else "  НІ   ") + name, more, flush=True)
    run(5600); both("game"); shot("лобі"); one(1, "steps", [("key", "down"), ("key", "a")]); one(0, "steps", [("key", "a")]); run(2500); shot("з'єднались")
    for k in range(6): run(9000); shot("перший %d" % k)
    if LEAVE:
        one(1, "steps", [("key", "b"), ("wait", 400)]); run(2000); shot("гість на паузі"); one(1, "steps", [("key", "up"), ("key", "a"), ("wait", 200)]); shot("гість виходить"); [(run(200), shot("гість вийшов +%d" % (k * 200 + 200))) for k in range(7)]; run(3000); shot("потім")
    else:
        run(9000); shot("міняємось")
        for k in range(6): run(9000); shot("другий %d" % k)
        run(12000); shot("рахунок"); r = [re.findall(r"дуель: я (\d+), друг (\d+)", open(l, encoding="utf-8", errors="replace").read()) for l in logs]; ok("матч дограно на обох", len(r[0]) == 1 == len(r[1]), str(r)); ok("рахунок однаковий", bool(r[0] and r[1]) and r[0][0] == r[1][0][::-1])
        one(0, "steps", [("key", "a")]); run(3500); shot("ще раз")
    for p in P: p.send(("quit",))
    if len(sys.argv) > 1:
        from PIL import Image, ImageDraw, ImageFont; import shoot
        im = Image.new("RGB", (4 * 264, (len(shots) + 3) // 4 * 146), (40, 40, 48)); d = ImageDraw.Draw(im)
        for k, (nm, raw) in enumerate(shots): x, y = k % 4 * 264, k // 4 * 146; d.text((x + 2, y), nm, fill=(255, 255, 255), font=ImageFont.truetype("DejaVuSans.ttf", 10)); im.paste(shoot.frame_png(raw).resize((256, 128), Image.NEAREST), (x, y + 13))
        im.save(sys.argv[1])
    for x in dirs: shutil.rmtree(x, ignore_errors=True)
    os._exit(bad > 0)
if __name__ == "__main__": main()
