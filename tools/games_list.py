#!/usr/bin/env python3
"""games/*.vap → games/list.txt: каталог «Get games» на приставці. Рядок: файл|назва|про що|байтів. Запускати після кожної зміни гри."""
import pathlib, re
d = pathlib.Path(__file__).resolve().parent.parent / "games"; out = []
for p in sorted(d.glob("*.vap")):
    b = p.read_bytes(); h = b.decode("utf-8").split("]]")[0]; g = lambda k: (re.search(rf"^{k} *= *(.+)$", h, re.M) or [0, ""])[1].strip()
    assert b.startswith(b"--[[ GameOS app") and g("type") == "game" and g("name") and len(p.name) <= 32 and len(g("name")) <= 24 and len(g("about")) <= 32, p.name
    out.append(f"{p.name}|{g('name')}|{g('about')}|{len(b)}")
(d / "list.txt").write_text("\n".join(out) + "\n", encoding="utf-8"); print("\n".join(out))
