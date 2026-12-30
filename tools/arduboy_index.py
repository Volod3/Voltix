#!/usr/bin/env python3
"""GameOS — список ігор для «Get games» (Arduboy).

  git clone --depth 1 https://github.com/eried/ArduboyCollection /tmp/ac
  python3 -I tools/arduboy_index.py /tmp/ac docs/arduboy.txt

Самих ігор у нашому репозиторії немає: лише назви, автори, описи й шлях у збірці, звідки приставка їх і качає.
Рядок: назва|автор|опис|ліцензія|шлях|КБ;  «*Arcade» — розділ;  «!…» — звідки качати.
"""
import os, re, sys, unicodedata
src, out = sys.argv[1], sys.argv[2]
def clean(s, n):
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode(); s = re.sub(r"\s+", " ", s.replace("|", "/")).strip()
    return s if len(s) <= n else s[:n - 2].rsplit(" ", 1)[0] + ".."
cats = {}
for d, dirs, files in os.walk(src):
    dirs[:] = sorted(x for x in dirs if not x.startswith("."))
    hexs = [f for f in files if f.lower().endswith(".hex")]
    if not hexs: continue
    ini = {}
    p = os.path.join(d, "game.ini")
    if os.path.exists(p):
        for l in open(p, encoding="utf-8", errors="replace"):
            if "=" in l: k, v = l.split("=", 1); ini.setdefault(k.strip().lower(), v.strip())
    for h in hexs:
        full = os.path.join(d, h); rel = os.path.relpath(full, src); size = os.path.getsize(full)
        data = open(full, "rb").read()
        if not data.lstrip().startswith(b":") or size > 110_000 or "|" in rel or os.path.islink(full): print("пропущено:", rel); continue
        cat = rel.split(os.sep)[0]
        cats.setdefault(cat, []).append((clean(ini.get("title") or os.path.basename(d), 40), clean(ini.get("author", ""), 32), clean(ini.get("description", ""), 150), clean(ini.get("license", ""), 16), rel, (size + 1023) // 1024))
with open(out, "w", encoding="utf-8") as f:
    f.write("!https://raw.githubusercontent.com/eried/ArduboyCollection/master/\n")
    for c in sorted(cats, key=lambda c: -len(cats[c])):
        f.write(f"*{c}\n")
        for g in sorted(cats[c], key=lambda g: g[0].lower()): f.write("|".join(map(str, g)) + "\n")
print(sum(map(len, cats.values())), "ігор,", os.path.getsize(out), "байтів;", {c: len(v) for c, v in cats.items()})
