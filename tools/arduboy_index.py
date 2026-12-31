#!/usr/bin/env python3
"""GameOS — список ігор для «Get games» (Arduboy).

  git clone --depth 1 https://github.com/eried/ArduboyCollection /tmp/ac
  python3 -I tools/arduboy_index.py /tmp/ac docs/arduboy.txt

Самих ігор у нашому репозиторії немає: лише назви, автори, описи й шлях у збірці, звідки приставка їх і качає.
Першим іде розділ TEAM a.r.g. (tools/teamarg.txt, ті самі рядки): його ігри лежать не у збірці, а в музеї команди
(github.com/Team-ARG-Museum), тож замість шляху там повна адреса архіву.
Рядок: назва|автор|опис|ліцензія|шлях або адреса|КБ;  «*Arcade» — розділ;  «!…» — звідки качати;  «#20261231» — дата списку: приставка бере новіший із двох.
"""
import os, re, sys, time, unicodedata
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
        cats.setdefault(cat, []).append((clean(ini.get("title") or os.path.basename(d), 40), clean(ini.get("author", ""), 32), clean(ini.get("description", ""), 600), clean(ini.get("license", ""), 16), rel, (size + 1023) // 1024))
# Назва гри — це і назва її файлу на приставці, і ключ до картинки: двом різним «Snake» потрібні різні назви.
# Різні автори — ім'я автора в дужках; той самий автор — номер
key = lambda t: re.sub(r"[^a-z0-9]", "", t.lower())
same = {}
for c in sorted(cats, key=lambda c: -len(cats[c])):
    for i, g in enumerate(cats[c]): same.setdefault(key(g[0]), []).append((c, i))
for places in same.values():
    if len(places) < 2: continue
    who = [re.split(r"[ ,&(]", cats[c][i][1])[0] for c, i in places]; by_author = all(who) and len(set(map(key, who))) == len(who)
    for k, (c, i) in enumerate(places):
        g = cats[c][i]; first = cats[places[0][0]][places[0][1]][0]
        cats[c][i] = (f"{g[0]} ({who[k]})" if by_author else g[0] if not k else f"{first} {k + 1}",) + g[1:]
arg = [l for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "teamarg.txt"), encoding="utf-8") if l.strip()]; mine = {key(l.split("|")[0]) for l in arg}
for c in cats: cats[c] = [g for g in cats[c] if key(g[0]) not in mine]                # одна назва — одна гра
with open(out, "w", encoding="utf-8") as f:
    f.write(time.strftime("!https://raw.githubusercontent.com/eried/ArduboyCollection/master/\n#%Y%m%d\n"))
    f.write("*TEAM a.r.g.\n" + "".join(arg))
    for c in sorted(cats, key=lambda c: -len(cats[c])):
        f.write(f"*{c}\n")
        for g in sorted(cats[c], key=lambda g: g[0].lower()): f.write("|".join(map(str, g)) + "\n")
print(len(arg) + sum(map(len, cats.values())), "ігор,", os.path.getsize(out), "байтів;", {c: len(v) for c, v in cats.items()})
