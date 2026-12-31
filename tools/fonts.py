#!/usr/bin/env python3
"""Менші шрифти для світлої приставки → src/system/fonts_lite.cpp
Запуск (після першої збірки, бібліотека U8g2 має бути в .pio): python3 tools/fonts.py [шлях/u8g2_fonts.c]
У кириличних шрифтах U8g2 половину місця займають літери, яких немає ні в українській, ні в російській
(давньослов'янські, казахські, абхазькі…). Лишаємо U+0400–045F та Ґґ, решта букв — без змін. −5 КБ прошивки.
Шрифти 5x7, 5x8, 6x12, 7x13 — X11 «misc-fixed», суспільне надбання."""
import glob, pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
LIB = sys.argv[1] if len(sys.argv) > 1 else next(iter(glob.glob(str(ROOT / ".pio/libdeps/*/U8g2/src/clib/u8g2_fonts.c"))), "")
FONTS = ("5x7", "5x8", "6x12", "7x13")
KEEP = lambda e: 0x400 <= e <= 0x45F or e in (0x490, 0x491)
src = open(LIB, encoding="latin1").read()

def load(name):                                             # рядки C → байти
    m = re.search(r"const uint8_t " + name + r'\[(\d+)\][^=]*=\s*((?:\s*"(?:[^"\\]|\\.)*")+)\s*;', src)
    text = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(2)))
    esc = {"n": 10, "t": 9, "r": 13, "a": 7, "b": 8, "f": 12, "v": 11}
    out = bytes(int(o, 8) if o else ord(c) if c else esc.get(x, ord(x)) for o, x, c in re.findall(r"\\([0-7]{1,3})|\\(.)|(.)", text, re.S)) + b"\0"
    assert len(out) == int(m.group(1)), (name, len(out), m.group(1))
    return out

def slim(b):
    u = 23 + (b[21] << 8 | b[22]); p = u                    # тут починається Unicode-частина: таблиця переходів, далі літери
    while b[p + 2:p + 4] != b"\xff\xff": p += 4
    p += 4; body = b""; cut = 0
    while b[p] << 8 | b[p + 1]:
        n = b[p + 2]
        if KEEP(b[p] << 8 | b[p + 1]): body += b[p:p + n]
        else: cut += 1
        p += n
    return bytes([b[0] - cut & 255]) + b[1:u] + b"\0\4\xff\xff" + body + b"\0\0"

out = ["// Згенеровано tools/fonts.py — не редагуйте вручну. Кириличні шрифти U8g2 (X11 misc-fixed) без зайвих літер.",
       "#if !defined(BOARD_ULTRA)", "#include <stdint.h>", '#include "display.h"']
was = now = 0
for f in FONTS:
    b = load(f"u8g2_font_{f}_t_cyrillic"); s = slim(b); was += len(b); now += len(s)
    out.append(f"extern const uint8_t font_lite_{f}[{len(s)}] = {{\n" + ",\n".join(",".join(map(str, s[i:i + 60])) for i in range(0, len(s), 60)) + "};")
(ROOT / "src/system/fonts_lite.cpp").write_text("\n".join(out + ["#endif"]) + "\n")
print(f"{was} → {now} байтів")
