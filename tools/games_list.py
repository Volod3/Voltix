#!/usr/bin/env python3
"""games/*.vap → games/list.txt: каталог «Get games» на приставці й у веб-меню. Рядок: файл|назва|коротко|байтів|опис. Запускати після кожної зміни гри."""
import pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent)); import vap
d = pathlib.Path(__file__).resolve().parent.parent / "games"; out = []
for p in sorted(d.glob("*.vap")):
    if p.name == "template.vap": continue
    h, _, _, cover = vap.load(p); hint = h.get("hint") or h.get("about", "")[:32]
    assert vap.check(p) and h.get("type") == "game" and cover and hint and "|" not in "".join(h.values()), p.name
    out.append(f"{p.name}|{h['name']}|{hint}|{p.stat().st_size}|{h.get('about', '')}")
(d / "list.txt").write_text("\n".join(out) + "\n", encoding="utf-8"); print("\n".join(out))
