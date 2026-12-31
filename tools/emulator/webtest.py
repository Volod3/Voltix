#!/usr/bin/env python3
"""GameOS — перевірка веб-сервера приставки (src/system/httpd.cpp) в емуляторі: python3 tools/emulator/webtest.py
Запускає прошивку, ходить до неї справжніми з'єднаннями і шукає зависання, обриви й зіпсовані відповіді. BOARD=wroom, SAN=1 — як усюди."""
import base64, gzip, hashlib, json, os, random, socket, struct, subprocess, sys, threading, time
from urllib.parse import quote
HERE = os.path.dirname(os.path.abspath(__file__)); PORT = int(os.environ.get("PORT", random.randint(20000, 40000))); bad = []
p = subprocess.Popen([sys.executable, os.path.join(HERE, "webrun.py"), str(PORT), "100"], stdout=subprocess.PIPE, stderr=open(os.environ.get("LOG", os.devnull), "w"), text=True); p.stdout.readline(); time.sleep(.5)
def ok(name, good, info=""): print(("  " if good else "✗ ") + name, info, flush=True); bad.append(name) if not good else None
class C:
    def __init__(s, t=8): s.s = socket.create_connection(("127.0.0.1", PORT), t); s.b = b""
    def send(s, d): s.s.sendall(d)
    def more(s):
        d = s.s.recv(65536)
        if not d: raise EOFError("закрито")
        s.b += d
    def answer(s, slow=0):
        while b"\r\n\r\n" not in s.b: s.more()
        h, s.b = s.b.split(b"\r\n\r\n", 1); l = h.decode().split("\r\n"); hd = {x.split(":", 1)[0].lower(): x.split(":", 1)[1].strip() for x in l[1:]}; n = int(hd.get("content-length", 0))
        while len(s.b) < n: s.more(); time.sleep(slow)
        r, s.b = s.b[:n], s.b[n:]; return int(l[0].split()[1]), hd, r
    def req(s, path, method="GET", body=b"", head="", slow=0):
        s.send(f"{method} {path} HTTP/1.1\r\nHost: x\r\n{head}{'Content-Length: %d' % len(body) + chr(13) + chr(10) if method == 'POST' else ''}\r\n".encode() + body); return s.answer(slow)
    def close(s): s.s.close()
def one(*a, **k): c = C(); r = c.req(*a, **k); c.close(); return r
J = lambda r: json.loads(r[2])

c = C(); r = c.req("/"); ok("сторінка", r[0] == 200 and b"</html>" in gzip.decompress(r[2]), f"{len(r[2])} Б")
t = time.time(); n = 60
for _ in range(n): r = c.req("/api/status"); assert r[0] == 200
ok("60 запитів одним з'єднанням", J(r)["name"], f"{(time.time() - t) / n * 1000:.1f} мс кожен"); r = c.req("/api/nothing"); ok("невідома адреса", r[0] == 404); r = c.req("/api/status"); ok("після помилки з'єднання живе", r[0] == 200)
idle = [C() for _ in range(5)]; time.sleep(.1); t = time.time(); r = one("/api/status"); dt = time.time() - t; ok("порожні з'єднання про запас не заважають", r[0] == 200 and dt < .5, f"{dt * 1000:.0f} мс")
many = [C() for _ in range(20)]; time.sleep(.1); t = time.time(); r = one("/api/status"); dt = time.time() - t; ok("двадцять зайвих з'єднань", r[0] == 200 and dt < .5, f"{dt * 1000:.0f} мс"); [x.close() for x in idle + many]
for path in ("/api/settings", "/api/fs/list?path=/", "/api/ir/list", "/api/wifi/scan", "/api/wifi/saved", "/api/kb", "/api/ai", "/kb"): r = one(path); ok(path, r[0] == 200, f"{len(r[2])} Б")
if os.environ.get("BOARD") != "wroom":
    r = one("/api/games/list"); ok("каталог ігор", r[0] == 200 and gzip.decompress(r[2]).count(b"\n") > 300, f"{len(r[2])} Б"); r = one("/api/games/pics"); ok("картинки ігор", r[2][:4] == b"VPIC", f"{len(r[2])} Б"); r = one("/api/games/state"); ok("стан ігор", "have" in J(r))
    slow = C(30); th = threading.Thread(target=lambda: slow.req("/api/games/pics", slow=.02)); slow.s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096); th.start(); t = time.time(); w = []
    for _ in range(20): a = time.time(); one("/api/status"); w.append(time.time() - a)
    ok("поки повільний клієнт качає велике", max(w) < .5, f"найдовше {max(w) * 1000:.0f} мс"); th.join()
# файли
d = os.urandom(150_000); r = one("/api/fs/upload?path=/t%20est/&name=%D0%B9%D1%86%D1%83.bin", "POST", d); ok("завантажити файл", r[0] == 200, r[2].decode()[:80]); g = "/api/fs/get?path=/t%20est/%D0%B9%D1%86%D1%83.bin"; r = one(g); ok("той самий назад", r[2] == d)
r = one(g, head="Range: bytes=1000-1999\r\n"); ok("шматок файлу", r[0] == 206 and r[2] == d[1000:2000], r[1].get("content-range", "")); r = one(g, head="Range: bytes=149990-\r\n"); ok("хвіст файлу", r[0] == 206 and r[2] == d[-10:]); r = one(g, head="Range: bytes=999999-\r\n"); ok("шматок поза файлом", r[0] == 416)
x = C(); x.send(b"POST /api/fs/upload?path=/t%20est/&name=%D0%B9%D1%86%D1%83.bin HTTP/1.1\r\nHost: x\r\nContent-Length: 100000\r\n\r\n" + b"z" * 30000); time.sleep(.2); x.close(); time.sleep(.3); ok("обірване завантаження старого не зіпсувало", one(g)[2] == d); r = one("/api/fs/list?path=/t%20est"); ok("і сміття не лишило", len(J(r)) == 1, str(J(r)))
r = one("/api/fs/upload?path=/&name=../../etc/x", "POST", b"1"); ok("назва зі скісною", r[0] in (200, 400), r[2].decode()[:60]); r = one("/api/fs/get?path=/../../../../etc/passwd"); ok("вихід за межі диска", r[0] == 404)
r = one("/api/settings", "POST", b'{"keyClick":true,"toastTime":2}'); ok("налаштування", r[0] == 200 and J(one("/api/settings"))["toastTime"] == 2); r = one("/api/settings", "POST", b"{bad"); ok("зіпсований JSON", r[0] == 400)
r = one("/api/settings", "POST", b"{}", head="Origin: http://evil.example\r\n"); ok("чужий сайт не керує", r[0] == 403); r = one("/api/settings", "POST", b"{}", head="Origin: http://x\r\n"); ok("а своя сторінка — так", r[0] == 200)
r = one("/api/clip", "POST", "Привіт із телефона".encode()); c1 = J(one("/api/clip")); one("/api/clip", "POST", b"second"); c2 = J(one("/api/clip")); one("/api/clip?pick=1", "POST", b""); c3 = J(one("/api/clip")); one("/api/clip", "POST", b""); c4 = J(one("/api/clip")); ok("спільне копіювання", r[0] == 200 and c1["text"] == "Привіт із телефона" and c2["text"] == "second" and "Привіт" in str(c2["old"]) and c3["text"] == "Привіт із телефона" and c4["text"] != c3["text"], str(c4)[:60])
r = one("/api/settings", "POST", b" " * 40000); ok("завелике тіло", r[0] == 413)
# меню, відкрити, музика
r = one("/api/menu"); m = J(r); ok("усе меню приставки", len(m) > 20 and all(len(x["i"]) == 64 and x["n"] for x in m), f"{len(m)} пунктів, {len(r[2])} Б"); seen = set()
for x in m:
    if x["n"] in ("Turn off", "Power off", "Sleep") or not one("/api/open?app=" + quote(x["n"]), "POST")[0] == 200: seen.add(x["n"]); continue
    time.sleep(.12); a = one("/api/status"); assert a[0] == 200, x["n"]; one("/api/screen"); seen.add((x["n"], J(a)["mode"]))
ok("відкриває кожен пункт", sum(isinstance(x, tuple) for x in seen) >= len(m) - 1 and p.poll() is None, f"не відкрились: {[x for x in seen if isinstance(x, str)]}")
r = one("/api/open?app=%D0%BD%D0%B5%D0%BC%D0%B0", "POST"); ok("невідомий додаток", r[0] == 404); r = one("/api/open?file=/nope.txt", "POST"); ok("невідомий файл", r[0] == 404); r = one("/api/open?file=/../x", "POST"); ok("шлях угору", r[0] == 404)
one("/api/fs/upload?path=/docs/&name=a.txt", "POST", b"hello\n" * 50); r = one("/api/open?file=/docs/a.txt", "POST"); time.sleep(.3); ok("відкрити текст", r[0] == 200 and J(one("/api/status"))["mode"] is not None)
if os.environ.get("BOARD") != "wroom":
    one("/api/fs/upload?path=/music/&name=t.rtttl", "POST", b"T:d=4,o=5,b=60:" + b",".join([b"c", b"e", b"g"] * 30)); r = one("/api/music?file=/music/t.rtttl", "POST"); time.sleep(1.2); a = J(one("/api/status")).get("music") or {}
    ok("музика грає", r[0] == 200 and a.get("play") and a.get("pos", 0) > 300, str(a)); one("/api/music?do=play", "POST"); time.sleep(.3); a = J(one("/api/status"))["music"]; time.sleep(.5); b = J(one("/api/status"))["music"]; ok("пауза", not a["play"] and a["pos"] == b["pos"], str(b))
    one("/api/music?do=stop", "POST"); time.sleep(.3); ok("стоп", "music" not in J(one("/api/status"))); r = one("/api/music?file=/music/none.rtttl", "POST"); ok("немає такої пісні", r[0] == 404); r = one("/api/music?file=/docs/a.txt", "POST"); ok("текст — не пісня", r[0] == 404)
# свої ігри: список із шапками, обкладинки, запуск, перенесення, видалення
cave = open(os.path.join(HERE, "../../games/Cave.vap"), "rb").read(); one("/api/fs/upload?path=/games/&name=Cave.vap", "POST", cave); one("/api/fs/upload?path=/apps/&name=%D0%9F%D1%80%D0%BE.vap", "POST", "--[[ GameOS app\nname = Проба\nneeds = net, pins\n]]\nfunction draw() text(1, 1, 'x') end\n".encode()); one("/api/fs/upload?path=/apps/&name=bad.vap", "POST", b"function draw( end")
r = one("/api/apps"); a = J(r); m = {x["f"]: x for x in a}; g = m.get("/games/Cave.vap", {}); q = m.get("/apps/Про.vap", {}); ok("список своїх ігор", g.get("n") == "Cave" and g.get("by") == "Voltix" and len(g.get("i", "")) == 64 and g.get("s") == len(cave) and q.get("n") == "Проба" and q.get("w") == 9 and "c" not in q and "bad" in m["/apps/bad.vap"]["n"], f"{len(a)} шт., {len(r[2])} Б"); ok("список не змінився — 304", one("/api/apps", head=f"If-None-Match: {r[1]['etag']}\r\n")[0] == 304)
r = one("/api/apps/cover?file=/games/Cave.vap&v=" + g.get("c", "")); want = base64.b64decode(cave.split(b"--[[ cover\n")[1].split(b"]]")[0]); ok("обкладинка", r[0] == 200 and r[2] == want and "immutable" in r[1]["cache-control"]); ok("обкладинки немає", one("/api/apps/cover?file=/apps/%D0%9F%D1%80%D0%BE.vap")[0] == 404)
r = one("/api/app/run?file=/games/Cave.vap", "POST"); time.sleep(.6); a = J(one("/api/app/state")); ok("запустити гру", r[0] == 200 and a["run"] == "/games/Cave.vap" and "bad" not in a, str(a)); one("/api/app/run?file=bad.vap", "POST"); time.sleep(.6); a = J(one("/api/app/state")); ok("помилка в програмі", a.get("bad") == "/apps/bad.vap" and "1" in a.get("err", ""), str(a)); one("/api/app/run?file=/apps/%D0%9F%D1%80%D0%BE.vap", "POST"); time.sleep(.6); a = J(one("/api/app/state")); ok("питає дозвіл", a.get("asks") == 1, str(a)); one("/api/open?home=1", "POST")
r = one("/api/app/move?file=/games/Cave.vap&to=apps", "POST"); m = {x["f"] for x in J(one("/api/apps"))}; ok("перенести в програми", r[0] == 200 and "/apps/Cave.vap" in m and "/games/Cave.vap" not in m); one("/api/fs/upload?path=/games/&name=Cave.vap", "POST", cave); r = one("/api/app/move?file=/apps/Cave.vap&to=games", "POST"); ok("назва зайнята", r[0] == 409, r[2].decode())
for f in ("/apps/Cave.vap", "/games/Cave.vap", "/apps/%D0%9F%D1%80%D0%BE.vap", "/apps/bad.vap"): assert one("/api/app/delete?file=" + f, "POST")[0] == 200, f
m = {x["f"] for x in J(one("/api/apps"))}; ok("видалено", not m & {"/apps/Cave.vap", "/games/Cave.vap", "/apps/Про.vap", "/apps/bad.vap"}); ok("чужого не видаляє", [one("/api/app/delete?file=" + f, "POST")[0] for f in ("/config.ini", "/apps/../config.ini", "/apps/.perms", "/games/none.vap")] == [404] * 4)
# сміття
for name, raw in (("сміття", b"\x00\xff\x13garbage\r\n\r\n"), ("без версії", b"GET /\r\n\r\n"), ("довжелезний заголовок", b"GET / HTTP/1.1\r\nX: " + b"a" * 9000 + b"\r\n\r\n"), ("від'ємна довжина", b"POST /api/settings HTTP/1.1\r\nContent-Length: -5\r\n\r\n"), ("порожньо", b"\r\n\r\n"), ("проценти", b"GET /%%%2%zz?%=%&&&=&a=%4 HTTP/1.1\r\n\r\n")):
    x = C(3); x.send(raw)
    try: a = x.answer()[0]
    except (EOFError, ConnectionResetError, BrokenPipeError): a = "закрито"
    except socket.timeout: a = "мовчить"
    x.close(); ok("приймає " + name, a != "мовчить", str(a))
rnd = random.Random(1); base = b"POST /api/fs/upload?path=/f&name=a.bin HTTP/1.1\r\nHost: x\r\nContent-Length: 300\r\nConnection: keep-alive\r\n\r\n" + b"q" * 300
for k in range(120):
    m = bytearray(base); [m.__setitem__(rnd.randrange(len(m)), rnd.randrange(256)) for _ in range(rnd.randrange(1, 9))]; m = m[:rnd.randrange(1, len(m) + 1)]; x = C(3); i = rnd.randrange(len(m) + 1); x.send(bytes(m[:i])); x.send(bytes(m[i:])) if i < len(m) else None; x.close()
r = one("/api/status"); ok("живий після 120 зіпсованих запитів", r[0] == 200)
# живе з'єднання
def ws():
    x = C(); k = base64.b64encode(os.urandom(16)).decode(); x.send(f"GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: {k}\r\n\r\n".encode())
    while b"\r\n\r\n" not in x.b: x.more()
    h, x.b = x.b.split(b"\r\n\r\n", 1); want = base64.b64encode(hashlib.sha1((k + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()); assert want in h, h; return x
def frame(x):
    while len(x.b) < 4: x.more()
    n = x.b[1] & 127; h = 2
    if n == 126: n = x.b[2] << 8 | x.b[3]; h = 4
    while len(x.b) < h + n: x.more()
    f = x.b[0] & 15, x.b[h:h + n]; x.b = x.b[h + n:]; return f
def say(x, t, op=1): m = os.urandom(4); d = t.encode(); x.send(bytes([0x80 | op, 0x80 | len(d)]) + m + bytes(b ^ m[i % 4] for i, b in enumerate(d)))
r = one("/api/open?home=1", "POST"); time.sleep(.4); ok("кнопка «Меню»", r[0] == 200 and J(one("/api/status"))["mode"] == 0)
# Кадр: [1 — зміни | 2 — цілий][номер][мс, 2 байти], далі 1024 байти або маска клітинок 8×8 і змінені стовпчики; на кожен відповідаємо «k<номер>»
x = ws(); op, f = frame(x); ok("живий екран: перший кадр цілий", op == 2 and f[0] == 2 and len(f) == 1028); fb = bytearray(f[4:]); say(x, "k%d" % f[1])
def apply(f, back=True):
    if f[0] == 2: assert len(f) == 1028; fb[:] = f[4:]
    else:
        n = 20
        for c in range(128):
            if f[4 + (c >> 3)] >> (c & 7) & 1:
                m = f[n]; n += 1
                for i in range(8):
                    if m >> i & 1: fb[c * 8 + i] = f[n]; n += 1
        assert n == len(f), (n, len(f))
    if back: say(x, "k%d" % f[1])
t = time.time(); cnt = size = 0; say(x, "+right"); say(x, "-right")
while time.time() - t < 2:
    op, f = frame(x)
    if op == 2: cnt += 1; size += len(f); apply(f)
ok("кадри йдуть", cnt > 20, f"{cnt / 2:.0f} за секунду, {size / cnt:.0f} Б кожен"); say(x, "привіт", 9); got = False
for _ in range(60):
    op, f = frame(x)
    if op == 10: got = f.decode() == "привіт"; break
    if op == 2: apply(f)
ok("відповідає на ping", got); same = False
for _ in range(25):                                             # складена зі шматочків картинка має збігтися зі знімком: беремо знімок посеред потоку й шукаємо його серед показаних кадрів
    shot = []; th = threading.Thread(target=lambda: shot.append(one("/api/screen")[2][:1024])); seen = {bytes(fb)}; e = time.time() + .15; th.start()
    while time.time() < e:
        op, f = frame(x)
        if op == 2: apply(f); seen.add(bytes(fb))
    th.join()
    if shot[0] in seen: same = True; break
ok("картинка зі шматочків точна", same); t = time.time(); n = 0
try:
    x.s.settimeout(.5)
    while time.time() - t < .5: op, f = frame(x); n += op == 2                     # не підтверджуємо — потік має спинитись, а не затопити повільний телефон
except socket.timeout: pass
x.s.settimeout(8); ok("без підтверджень чекає", n <= 14, f"{n} кадрів"); views = [ws() for _ in range(3)]; r = one("/api/status"); ok("три глядачі одразу", r[0] == 200 and all(len(frame(v)[1]) == 1028 for v in views)); [v.close() for v in views]
say(x, "+down"); time.sleep(.1); x.close(); time.sleep(.3); r = one("/api/status"); ok("після обриву з натиснутою кнопкою живий", r[0] == 200)
# усі разом
res = []; err = []
def worker(k):
    try:
        c = C(10)
        for i in range(25):
            a = time.time(); r = c.req(("/api/status", "/api/settings", "/", "/api/screen", "/api/fs/list?path=/", "/api/apps")[(i + k) % 6]); res.append(time.time() - a)
            if r[0] != 200: err.append(r[0])
        c.close()
    except Exception as e: err.append(repr(e))
th = [threading.Thread(target=worker, args=(k,)) for k in range(6)]; [t.start() for t in th]; [t.join() for t in th]; res.sort(); ok("шість клієнтів по 25 запитів", not err, f"середина {res[len(res) // 2] * 1000:.0f} мс, найдовше {res[-1] * 1000:.0f} мс {err[:3]}")
ok("прошивка не впала", p.poll() is None); p.kill(); print("ПОМИЛКИ: " + ", ".join(bad) if bad else "усе гаразд"); sys.exit(len(bad))
