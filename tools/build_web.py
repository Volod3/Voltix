#!/usr/bin/env python3
"""Збирає веб-меню: web/index.html + web/converter_ui.html + web/converter.js
   → src/system/web_page.h (gzip у PROGMEM) і tools/converter.html (окремий конвертер, працює офлайн).
Запускається PlatformIO автоматично перед збіркою (extra_scripts) або вручну: python3 tools/build_web.py"""
import gzip, os, re

try:
    Import("env")  # noqa: F821 — під PlatformIO
    ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def rd(p):
    return open(os.path.join(ROOT, p), encoding="utf-8").read()


def minify(html):
    # обережно: лише зайві пробіли на початку рядків і порожні рядки
    return "\n".join(l.strip() for l in html.splitlines() if l.strip())


page = rd("web/index.html")
ui = rd("web/converter_ui.html")
js = rd("web/converter.js")
page = page.replace("<!--CONVERTER-->", ui.replace("<!--SEND-->", '<button class="btn pri" id="cvSend" disabled>Надіслати на Voltix</button>'))
page = page.replace("/*CONVERTER_JS*/", js)
data = gzip.compress(minify(page).encode("utf-8"), 9)

out = ["// Згенеровано tools/build_web.py з web/*.html|js — не редагуйте вручну", "#pragma once", "#include <Arduino.h>",
       f"static const size_t WEB_PAGE_GZ_LEN = {len(data)};", "static const uint8_t WEB_PAGE_GZ[] PROGMEM = {"]
for i in range(0, len(data), 24):
    out.append("  " + ",".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",")
out.append("};")
hp = os.path.join(ROOT, "src/system/web_page.h")
new = "\n".join(out) + "\n"
if not os.path.exists(hp) or open(hp, encoding="utf-8").read() != new:
    open(hp, "w", encoding="utf-8").write(new)

# окремий конвертер: стилі з index.html + інтерфейс + скрипт, без звернень до приставки
style = re.search(r"<style>.*?</style>", page, re.S).group(0)
alone = f"""<!doctype html><html lang="uk"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Voltix — конвертер</title>{style}</head><body><main style="margin:auto">
<h1>⚡ Voltix — конвертер файлів</h1><p class="sub">Працює без інтернету. Готові файли закинь на приставку через веб-меню → «Файли»
(картинки в /images, відео в /video, музику в /music).</p>
{ui.replace("<!--SEND-->", "")}
</main><script>{js}
initConverter(document, null);</script></body></html>"""
open(os.path.join(ROOT, "tools/converter.html"), "w", encoding="utf-8").write(alone)
print(f"web: {len(page)} → {len(data)} байт gzip")
