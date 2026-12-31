#!/usr/bin/env python3
"""Збирає веб-меню: web/index.html + web/converter_ui.html + web/converter.js
   → src/system/web_page.h (gzip у PROGMEM) і tools/converter.html (окремий конвертер, працює офлайн).
Запускається PlatformIO автоматично перед збіркою (extra_scripts) або вручну: python3 tools/build_web.py
Рядки між «//#ultra» і «//#end» потрапляють лише у версію для Ultra: у старої плати мало місця.
Пробіли й коментарі зі скриптів і стилів викидаються тут же, без сторонніх програм."""
import gzip, json, os, re, shutil, subprocess, tempfile, zlib

try:
    Import("env")  # noqa: F821 — під PlatformIO
    ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def rd(p):
    return open(os.path.join(ROOT, p), encoding="utf-8").read()


WORD = re.compile(r"[\w$\u0080-\uffff]+")
REGEX = re.compile(r"/(?:\\.|\[(?:\\.|[^\]\\\n])*\]|[^/\\\[\n])+/[a-z]*")
BEFORE_REGEX = {"return", "typeof", "case", "in", "of", "void", "delete", "do", "else", "await"}


def js_tokens(s, i=0, inside=False):
    """Лексеми скрипта: (вид, текст). Рядки, шаблони й регулярні вирази лишаються цілими; у шаблонах стискається лише ${…}."""
    out, depth, nl = [], 0, False
    def put(kind, text):
        nonlocal nl
        out.append((kind, text, nl)); nl = False
    while i < len(s):
        c = s[i]
        if c == "\n": nl = True; i += 1; continue
        if c.isspace(): i += 1; continue
        if s.startswith("//", i): j = s.find("\n", i); i = len(s) if j < 0 else j; continue
        if s.startswith("/*", i): i = s.index("*/", i) + 2; continue
        if c in "'\"":
            j = i + 1
            while s[j] != c: j += 2 if s[j] == "\\" else 1
            put("s", s[i:j + 1]); i = j + 1; continue
        if c == "`":
            t, i = "`", i + 1
            while s[i] != "`":
                if s[i] == "\\": t += s[i:i + 2]; i += 2
                elif s.startswith("${", i): inner, i = js_tokens(s, i + 2, True); t += "${" + js_join(inner) + "}"
                else: t += s[i]; i += 1
            put("s", t + "`"); i += 1; continue
        m = WORD.match(s, i)
        if m: put("w", m.group()); i = m.end(); continue
        if c == "/":
            p = out[-1] if out else ("p", "(", False)
            if (p[0] == "p" and p[1] not in ")]") or (p[0] == "w" and p[1] in BEFORE_REGEX):
                m = REGEX.match(s, i); put("w", m.group()); i = m.end(); continue
        if inside:
            if c == "{": depth += 1
            if c == "}":
                if not depth: return out, i + 1
                depth -= 1
        n = 2 if s[i:i + 2] in ("++", "--") else 1
        put("p", s[i:i + n]); i += n
    return out


def js_join(toks):
    r, prev = "", None
    for t in toks:
        kind, text, nl = t
        if prev:
            a, b = prev[1][-1], text[0]
            if kind == prev[0] == "w": r += "\n" if nl else " "
            elif a in "+-" and b == a: r += " "
            # новий рядок може замінювати «;»: лишаємо його там, де вираз міг закінчитись і новий — початись
            elif nl and (prev[0] in "ws" or a in ")]}+-") and (kind in "ws" or b in "([{+-!~"): r += "\n"
        if text == "}" and prev and prev[1] == ";": r = r[:-1]
        r += text; prev = t
    return r


def minify(html):
    html = re.sub(r"<script>(.*?)</script>", lambda m: "<script>" + js_join(js_tokens(m.group(1))) + "</script>", html, flags=re.S)
    def css(m):
        t = re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S); t = re.sub(r"\s+", " ", t)
        return "<style>" + re.sub(r"\s*([{};,>])\s*", r"\1", t).replace(";}", "}").strip() + "</style>"
    html = re.sub(r"<style>(.*?)</style>", css, html, flags=re.S)
    return "\n".join(l.strip() for l in html.splitlines() if l.strip())


source = rd("web/index.html")
ui = rd("web/converter_ui.html")
js = rd("web/converter.js")
page = source.replace("<!--CONVERTER-->", ui.replace("<!--SEND-->", '<button class="btn pri" id="cvSend" disabled>Надіслати на Voltix</button>'))
page = page.replace("/*CONVERTER_JS*/", js)
# Шаблон гри для редактора — той самий файл, що й у games/, лише без обкладинки: сторінка намалює її сама
tpl = re.sub(r"\n--\[\[ cover\s.*?\]\]\s*$", "\n", rd("games/template.vap"), flags=re.S)
assert "/*TEMPLATE*/''" in page
page = page.replace("/*TEMPLATE*/''", json.dumps(tpl, ensure_ascii=False).replace("</", "<\\/"))

# Версії в адресах списку й картинок ігор: браузер тримає їх у себе, доки прошивка не принесе інші
tag = lambda b: f"{zlib.crc32(b):08x}"
def blob(name, data): return [f"static const size_t {name}_LEN = {len(data)};", f"static const uint8_t {name}[] PROGMEM = {{"] + ["  " + ",".join(f"0x{b:02x}" for b in data[i:i + 24]) + "," for i in range(0, len(data), 24)] + ["};"]
hp = os.path.join(ROOT, "src/system/web_page.h")
old = open(hp, encoding="utf-8").read() if os.path.exists(hp) else ""
def pack(small):
    """gzip; якщо є 7z — він пакує той самий формат на ~3 % щільніше, а на світлій приставці важить кожен кілобайт"""
    best = gzip.compress(small, 9, mtime=0); z = shutil.which("7z")
    if z:
        with tempfile.TemporaryDirectory() as d:
            src, dst = os.path.join(d, "p"), os.path.join(d, "p.gz"); open(src, "wb").write(small)
            if not subprocess.run([z, "a", "-tgzip", "-mx9", "-mfb=258", "-mpass=15", dst, src], capture_output=True).returncode:
                b = bytearray(open(dst, "rb").read()); b[4:8] = b"\0" * 4
                if b[3] == 8: b = b[:3] + b"\0" + b[4:10] + b[b.index(0, 10) + 1:]     # назва файла в заголовку не потрібна
                if len(b) < len(best) and gzip.decompress(bytes(b)) == small: best = bytes(b)
    return best
games = open(os.path.join(ROOT, "docs/arduboy.txt"), "rb").read(); pics = open(os.path.join(ROOT, "docs/arduboy.pic"), "rb").read()
page = page.replace("%LIST%", tag(games)).replace("%PICS%", tag(pics))

out = ["// Згенеровано tools/build_web.py з web/*.html|js — не редагуйте вручну", "#pragma once", "#include <Arduino.h>"]
info = []
for name, cond, text in (("Ultra", "#if defined(BOARD_ULTRA)", page), ("WROOM", "#else", re.sub(r"[ \t]*//#ultra.*?//#end[^\n]*\n", "", page, flags=re.S))):
    small = minify(text).encode("utf-8")
    data = pack(small)
    out += [cond, f'#define WEB_PAGE_TAG "{tag(small)}"'] + blob("WEB_PAGE_GZ", data)
    if name == "Ultra": out += blob("WEB_LIST_GZ", pack(games))
    info.append(f"{name}: {len(text)} → {len(small)} → {len(data)}")
out.append("#endif")
new = "\n".join(out) + "\n"
# та сама сторінка, лише без 7z під рукою, — лишаємо щільніше запакований файл із репозиторію
sig = lambda t: re.findall(r'WEB_PAGE_TAG "\w+"', t)              # мітка Ultra охоплює і список ігор
if old != new and not (sig(old) == sig(new) and len(old) < len(new)):
    open(hp, "w", encoding="utf-8").write(new)

# окремий конвертер: стилі з index.html + інтерфейс + скрипт, без звернень до приставки
style = re.search(r"<style>.*?</style>", page, re.S).group(0)
alone = f"""<!doctype html><html lang="uk"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Voltix — конвертер</title>{style}</head><body style="display:block"><main>
<h1>Voltix — конвертер файлів</h1><p class="sub">Працює без інтернету. Готові файли закинь на приставку через веб-меню → «Файли»
(картинки в /images, відео в /video, музику в /music).</p>
{ui.replace("<!--SEND-->", "")}
</main><script>{js}
initConverter(document, null);</script></body></html>"""
open(os.path.join(ROOT, "tools/converter.html"), "w", encoding="utf-8").write(alone)
print("web:", "; ".join(info), "байт gzip")
