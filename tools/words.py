#!/usr/bin/env python3
"""Словник підказок клавіатури → src/system/words.h
Запуск: python3 tools/words.py <uk_50k.txt> <en_50k.txt> <uk_UA.dic> [<uk_UA.aff>]
Частоти слів — проєкт FrequencyWords (Hermit Dave, субтитри OpenSubtitles 2018), CC BY-SA 4.0.
Українські слова перевіряються словником hunspell: у субтитрах багато чужих слів."""
import re, subprocess, sys, pathlib, os
uk, en, dic = sys.argv[1:4]
UA = "абвгґдеєжзиіїйклмнопрстуфхцчшщьюя'"
N_UA, N_EN = 2600, 1300
BAD = re.compile(r"^(бля|хуй|хуя|хуй|піз|їба|єба|сук|курв|шлюх|лайн|срат|сран|дуп|гімн|хрін|порн|секс|fuck|shit|bitch|ass$|asses|asshol|dick|cunt|whore|sex|nigg|porn|puss|bastard|damn|crap|slut|cock|rape)")
# російські слова, що випадково збігаються з рідкісними формами в українському словнику
ALIEN = set("мне его остались ему она они нет меня тебя когда где еще сейчас нужно может давайте кто чем были него ней нее ведь этого потом стал всех тогда сделать пусть своей моей всем дома должен хорошо".split()) - set("чем були всім дома".split())
def load(p):
    for l in open(p, encoding="utf-8"):
        w, _, n = l.rpartition(" ")
        yield w.lower().replace("’", "'").replace("`", "'")
def known(ws):
    d = os.path.splitext(dic)[0]
    r = subprocess.run(["hunspell", "-d", d, "-i", "utf-8", "-l"], input="\n".join(ws), capture_output=True, text=True, check=True)
    bad = set(r.stdout.split("\n"))
    return [w for w in ws if w not in bad]
ua = [w for w in dict.fromkeys(load(uk)) if 3 <= len(w) <= 14 and all(c in UA for c in w) and w[0] not in "'ь" and not BAD.match(w) and w not in ALIEN][:16000]
ua = known(ua)[:N_UA]
e = [w for w in dict.fromkeys(load(en)) if 3 <= len(w) <= 12 and re.fullmatch(r"[a-z]+", w) and not BAD.match(w)]
eng = subprocess.run(["hunspell", "-d", "en_US", "-l"], input="\n".join(e[:8000]), capture_output=True, text=True, check=True)
bad = set(eng.stdout.split("\n")); e = [w for w in e[:8000] if w not in bad][:N_EN]
enc = lambda w: bytes([len(w)]) + bytes(0x80 + UA.index(c) if c in UA and c != "'" else ord(c) for c in w)
def arr(name, ws):
    b = b"".join(enc(w) for w in ws) + b"\0"
    body = ",".join(str(x) for x in b)
    return f"static const uint8_t {name}[{len(b)}] = {{{body}}};   // {len(ws)} слів", len(b)
a, na = arr("WORDS_UA", ua); b, nb = arr("WORDS_EN", e)
p = pathlib.Path(__file__).resolve().parent.parent / "src/system/words.h"
p.write_text("// Згенеровано tools/words.py — не редагуйте вручну.\n// Частоти: FrequencyWords (Hermit Dave / OpenSubtitles), CC BY-SA 4.0.\n// Формат: [довжина][літери]…, 0 — кінець; 0x80+i — i-та літера української абетки.\n#pragma once\n#include <stdint.h>\n" + a + "\n" + b + "\n", encoding="utf-8")
print(len(ua), "UA,", len(e), "EN,", na + nb, "байтів"); print(" ".join(ua[:90])); print(" ".join(ua[-60:])); print(" ".join(e[:50]))
