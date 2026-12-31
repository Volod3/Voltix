#!/usr/bin/env python3
"""Словник підказок клавіатури → src/system/words.h
Запуск: python3 tools/words.py <uk_50k.txt> <en_50k.txt> <uk_UA.dic> [<uk_UA.aff>]
Частоти слів — проєкт FrequencyWords (Hermit Dave, субтитри OpenSubtitles 2018), CC BY-SA 4.0.
Українські слова перевіряються словником hunspell: у субтитрах багато чужих слів."""
import collections, heapq, re, subprocess, sys, pathlib, os
UA = "абвгґдеєжзиіїйклмнопрстуфхцчшщьюя'"
N_UA, N_EN = 2600, 1300
BAD = re.compile(r"^(бля|хуй|хуя|хуй|піз|їба|єба|сук|курв|шлюх|лайн|срат|сран|дуп|гімн|хрін|порн|секс|fuck|shit|bitch|ass$|asses|asshol|dick|cunt|whore|sex|nigg|porn|puss|bastard|damn|crap|slut|cock|rape)")
# російські слова, що випадково збігаються з рідкісними формами в українському словнику
ALIEN = set("мне его остались ему она они нет меня тебя когда где еще сейчас нужно может давайте кто чем были него ней нее ведь этого потом стал всех тогда сделать пусть своей моей всем дома должен хорошо".split()) - set("чем були всім дома".split())
HEAD = """// Згенеровано tools/words.py — не редагуйте вручну.
// Частоти: FrequencyWords (Hermit Dave / OpenSubtitles), CC BY-SA 4.0.
"""
def load(p):
    for l in open(p, encoding="utf-8"):
        w, _, n = l.rpartition(" ")
        yield w.lower().replace("’", "'").replace("`", "'")
def known(ws):
    d = os.path.splitext(dic)[0]
    r = subprocess.run(["hunspell", "-d", d, "-i", "utf-8", "-l"], input="\n".join(ws), capture_output=True, text=True, check=True)
    bad = set(r.stdout.split("\n"))
    return [w for w in ws if w not in bad]
enc = lambda w: bytes(0x80 + UA.index(c) if c in UA and c != "'" else ord(c) for c in w)

# Стиснення: канонічний код Гаффмана з п'ятьма таблицями — початок слова та «після голосної / приголосної» на
# початку й далі в слові. Розпаковує words.h → WordRd, буква за буквою, без оперативної пам'яті.
VOW = {0x80 + UA.index(c) for c in "аеєиіїоуюя"} | set(b"aeiouy")
ctx = lambda prev, i: 0 if not i else 1 + (prev in VOW) + 2 * (i > 3)
def lens(fr):
    if len(fr) == 1: return {k: 1 for k in fr}
    h = [(f, i, [s]) for i, (s, f) in enumerate(sorted(fr.items()))]; heapq.heapify(h); L = collections.Counter(); n = len(h)
    while len(h) > 1:
        a, b = heapq.heappop(h), heapq.heappop(h)
        for s in a[2] + b[2]: L[s] += 1
        heapq.heappush(h, (a[0] + b[0], n, a[2] + b[2])); n += 1
    return L
def pack(ws):
    C = [collections.Counter() for _ in range(5)]
    seq = []
    for w in [*ws, b""]:                                  # порожнє слово — кінець словника
        p = 0
        for i, c in enumerate(w + b"\0"): C[ctx(p, i)][c] += 1; seq.append((ctx(p, i), c)); p = c
    out, code = bytearray(), []
    for f in C:
        L = lens(f) if f else {0: 1}; mx = max(L.values()); assert mx <= 16
        syms = sorted(L, key=lambda s: (L[s], s)); c = 0; k = {}; prev = 0
        for s in syms: c <<= L[s] - prev; prev = L[s]; k[s] = format(c, f"0{prev}b"); c += 1
        out += bytes([mx] + [sum(L[s] == n for s in L) for n in range(1, mx + 1)] + syms); code.append(k)
    bits = "".join(code[c][s] for c, s in seq); bits += "0" * (-len(bits) % 8)
    return bytes(out) + bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))
def arr(name, ws):
    b = pack([enc(w) for w in ws]); rows = [",".join(map(str, b[i:i + 60])) for i in range(0, len(b), 60)]
    return f"static const uint8_t {name}[] = {{   // {len(ws)} слів\n" + ",\n".join(rows) + "};", len(b)
READER = """// Стиснуто кодом Гаффмана (див. tools/words.py). Літери: ASCII або 0x80+i — i-та літера української абетки.
#pragma once
#include <stdint.h>
#include <string.h>

struct WordRd {
  const uint8_t *tab[5], *p; uint8_t bit = 0;
  explicit WordRd(const uint8_t* d) {
    for (auto& t : tab) { t = d; int n = *d++, sum = 0; while (n--) sum += *d++; d += sum; }
    p = d;
  }
  uint8_t sym(const uint8_t* t) {
    int n = *t++, code = 0, first = 0; const uint8_t* s = t + n;
    while (n--) {
      code = code << 1 | (*p >> (7 - bit) & 1); if (++bit == 8) { bit = 0; p++; }
      int c = *t++; if (code - first < c) return s[code - first];
      s += c; first = (first + c) << 1;
    }
    return 0;
  }
  // Наступне слово в w (місця досить на 16 байтів); 0 — словник скінчився
  int next(uint8_t* w) {
    int n = 0;
    while (uint8_t c = sym(tab[!n ? 0 : 1 + (strchr("aeiouy@VOW@", w[n - 1]) != nullptr) + (n > 3 ? 2 : 0)])) { w[n++] = c; if (n == 15) break; }
    return n;
  }
};
""".replace("@VOW@", "".join(f"\\{v:03o}" for v in sorted(VOW) if v > 127))

if __name__ == "__main__":
    uk, en, dic = sys.argv[1:4]
    ua = [w for w in dict.fromkeys(load(uk)) if 3 <= len(w) <= 14 and all(c in UA for c in w) and w[0] not in "'ь" and not BAD.match(w) and w not in ALIEN][:16000]
    ua = known(ua)[:N_UA]
    e = [w for w in dict.fromkeys(load(en)) if 3 <= len(w) <= 12 and re.fullmatch(r"[a-z]+", w) and not BAD.match(w)]
    eng = subprocess.run(["hunspell", "-d", "en_US", "-l"], input="\n".join(e[:8000]), capture_output=True, text=True, check=True)
    bad = set(eng.stdout.split("\n")); e = [w for w in e[:8000] if w not in bad][:N_EN]
    a, na = arr("WORDS_UA", ua); b, nb = arr("WORDS_EN", e)
    p = pathlib.Path(__file__).resolve().parent.parent / "src/system/words.h"
    p.write_text(HEAD + READER + "\n" + a + "\n" + b + "\n")
    print(len(ua), "UA,", len(e), "EN,", na + nb, "байтів"); print(" ".join(ua[:90])); print(" ".join(ua[-60:])); print(" ".join(e[:50]))
