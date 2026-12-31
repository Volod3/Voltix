#!/usr/bin/env python3
"""Своя гра для Voltix (.vap) з комп'ютера: обкладинка, опис, перевірка. Те саме вміє веб-меню приставки.

  tools/vap.py cover гра.vap картинка.png        вкласти обкладинку: будь-яка картинка → 128×64, дві барви (потрібен Pillow)
  tools/vap.py set гра.vap hint="hold A" about="…" author="…" version=1.0
  tools/vap.py check гра.vap …                   чи все гаразд із шапкою та розміром
  tools/vap.py show гра.vap обкладинка.png       дістати обкладинку назад"""
import base64, pathlib, re, sys
KEYS = ["name", "type", "hint", "about", "author", "version", "needs"]; CAP = {"name": 24, "hint": 32, "about": 199, "author": 24, "version": 9}      # байтів, кирилична літера — два
PERM = {"pins", "sensors", "files", "net", "background", "system"}; COVER = re.compile(r"\n*--\[\[ cover\s.*?\]\]\s*\Z", re.S)

def load(p):
    t = pathlib.Path(p).read_text(encoding="utf-8").replace("\r\n", "\n"); m = re.match(r"--\[\[ GameOS app\n(.*?)\n?\]\]\n?", t, re.S)
    if not m: sys.exit(f"{p}: немає шапки «--[[ GameOS app … ]]» — див. docs/APPS.md")
    head, icon = m[1], ""
    if "icon" in head: head, _, icon = re.split(r"^(icon *=.*)$", head, maxsplit=1, flags=re.M)
    h = {k.strip().lower(): v.strip() for k, v in (l.split("=", 1) for l in head.split("\n") if "=" in l)}; c = COVER.search(t)
    return h, [r.strip() for r in icon.strip().split("\n")] if icon else [], (t[:c.start()] if c else t)[m.end():].rstrip() + "\n", c and re.sub(r"[^A-Za-z0-9+/=]", "", c[0].split("cover", 1)[1])
def save(p, h, icon, code, cover):
    t = "--[[ GameOS app\n" + "".join(f"{k} = {h[k]}\n" for k in KEYS + [k for k in h if k not in KEYS] if h.get(k)) + ("icon =\n" + "\n".join(icon) + "\n" if icon else "") + "]]\n" + code
    if cover: t += "\n--[[ cover\n" + "\n".join(cover[i:i + 114] for i in range(0, len(cover), 114)) + "\n]]\n"
    pathlib.Path(p).write_text(t, encoding="utf-8")
def page(im):                                                  # формат екрана: 8 смуг по 128 стовпчиків, молодший біт зверху
    q = im.load(); return bytes(sum((q[x, y * 8 + b] > 127) << b for b in range(8)) for y in range(8) for x in range(128))
def picture(f):
    from PIL import Image, ImageOps
    im = Image.open(f); two = im.mode == "1" or len(im.convert("RGB").getcolors(4) or [0] * 9) <= 2; im = im.convert("RGBA"); bg = Image.new("RGBA", im.size, (0, 0, 0, 255)); im = Image.alpha_composite(bg, im).convert("L")
    if im.size != (128, 64): im = ImageOps.fit(im, (128, 64), Image.NEAREST if two and im.width % 128 == 0 else Image.LANCZOS)
    return page(im if two else ImageOps.autocontrast(im, cutoff=1).convert("1").convert("L"))
def check(p):
    h, icon, code, cover = load(p); bad = []; n = pathlib.Path(p).stat().st_size
    if not h.get("name"): bad.append("немає name")
    for k, m in CAP.items():
        if len(h.get(k, "").encode()) > m: bad.append(f"{k}: {len(h[k].encode())} Б, а влазить {m}")
    if h.get("type", "app") not in ("game", "app"): bad.append("type — game або app")
    if set(re.split(r"[,\s]+", h.get("needs", ""))) - PERM - {""}: bad.append("needs: лише " + ", ".join(sorted(PERM)))
    if icon and (len(icon) != 16 or any(len(r) != 16 or set(r) - set("#.") for r in icon)): bad.append("icon: 16 рядків по 16 знаків # і .")
    if cover and len(base64.b64decode(cover)) != 1024: bad.append("обкладинка зіпсована")
    if len(pathlib.Path(p).name.encode()) > 32: bad.append("назва файлу довша за 32 байти")
    if n > 48 * 1024: bad.append("файл більший за 48 КБ")
    print(f"{p}: " + ("; ".join(bad) if bad else f"гаразд, {n} Б{'' if cover else ', без обкладинки'}")); return not bad
if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "cover": h, i, c, _ = load(a[1]); save(a[1], h, i, c, base64.b64encode(picture(a[2])).decode()); sys.exit(not check(a[1]))
    elif len(a) == 3 and a[0] == "show":
        from PIL import Image
        c = load(a[1])[3] or sys.exit("обкладинки немає"); b = base64.b64decode(c); im = Image.new("1", (128, 64)); im.putdata([b[y // 8 * 128 + x] >> y % 8 & 1 for y in range(64) for x in range(128)]); im.save(a[2])
    elif len(a) >= 3 and a[0] == "set":
        h, i, c, v = load(a[1])
        for s in a[2:]: k, _, x = s.partition("="); h[k.strip().lower()] = x.strip()
        save(a[1], h, i, c, v); sys.exit(not check(a[1]))
    elif len(a) >= 2 and a[0] == "check": sys.exit(not all([check(p) for p in a[1:]]))
    else: sys.exit(__doc__)
