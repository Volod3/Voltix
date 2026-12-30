"""GameOS — міст до справжнього ШІ для емулятора.

Емулятор складає той самий запит, що й приставка, а цей модуль надсилає його сервісу й повертає відповідь.
Увімкнути: AI=1 python3 tools/emulator/emulator.py  або  AI=1 python3 tools/voltix.py --emu
Без AI=1 відповіді вигадані (для знімків і перевірок) і в інтернет нічого не йде. Ключі — у data/fs/ai/*.key.
"""
import ctypes, json, threading, time, urllib.error, urllib.request

CLAUDE, FREE = 6, 5


def ask(host, path, prov, key, body, log=lambda s: None):
    h = {"Content-Type": "application/json", "Accept": "text/event-stream", "User-Agent": "emulator"}
    if prov == CLAUDE: h |= {"x-api-key": key, "anthropic-version": "2026-10-21", "anthropic-beta": "server-side-fallback-2026-07-01"}
    elif key: h["Authorization"] = "Bearer " + key
    for tr in range(3):
        try:
            out = ""
            with urllib.request.urlopen(urllib.request.Request(f"https://{host}{path}", body, h), timeout=120) as r:
                for l in r:
                    if not l.startswith(b"data:") or l[5:].strip() == b"[DONE]": continue
                    try: d = json.loads(l[5:])
                    except ValueError: continue
                    if prov == CLAUDE: x = d.get("delta") or {}; out += x.get("text", "") if x.get("type") == "text_delta" else ""
                    else: out += ((d.get("choices") or [{}])[0].get("delta") or {}).get("content") or ""
            return out, "" if out else "Empty answer"
        except urllib.error.HTTPError as e:
            log(f"HTTP {e.code}")
            if e.code in (402, 429) and prov == FREE and tr < 2: time.sleep(int(e.headers.get("Retry-After") or 45) + 1); continue      # безкоштовний сервіс сам каже, скільки чекати
            return "", f"Server error {e.code}"
        except OSError as e: return "", str(e)[:90]
    return "", "Too many requests, wait a bit"


def once(L, log=lambda s: None):                       # True — був запит, відповідь передано
    b = ctypes.create_string_buffer(1 << 20); n = L.emu_ai_poll(b, 1 << 20)
    if not n: return False
    host, path, prov, key, body = b.raw[:n].split(b"\n", 4); t = time.time()
    text, err = ask(host.decode(), path.decode(), int(prov), key.decode(), body, log)
    log(f"{host.decode()}: {len(body)} байт → {len(text)} знаків за {time.time() - t:.1f} с {err}")
    L.emu_ai_answer(text.encode()[:13900], err.encode()); return True


def start(L, log=lambda s: None):
    L.emu_ai_poll.argtypes = [ctypes.c_char_p, ctypes.c_int]; L.emu_ai_answer.argtypes = [ctypes.c_char_p] * 2; L.emu_ai_ext(1)
    def loop():
        while True:
            if not once(L, log): time.sleep(0.1)
    threading.Thread(target=loop, daemon=True).start()
