#!/usr/bin/env python3
"""Voltix — ігри рідним кодом окремими файлами (.vgm). Беруться з готової збірки PlatformIO, тож спершу `pio run -e ultra -e esp32dev`.

  python3 tools/modules.py abi            дописати в src/system/abi_*.txt функції, яких іграм ще бракує (потім перезібрати прошивки)
  python3 tools/modules.py build [куди]   зібрати games/native/<чип>/*.vgm і list.txt

Опис ігор — games/native/games.txt, картинка 128×64 — games/native/<id>.pic (1024 байти у форматі екрана).
Як знаходимо місця з адресами: гру зв'язуємо чотири рази з різними адресами коду, даних і функцій прошивки. Слово, що змінилось
рівно на зсув, — адреса. Так не треба розбирати формати переміщень компілятора, і помилитись важко: будь-яка інша різниця зупиняє збірку.
"""
import os, pathlib, re, struct, subprocess, sys, tempfile, zlib
ROOT = pathlib.Path(__file__).resolve().parent.parent; NAT = ROOT / "games/native"; GEN = 1
HOME = pathlib.Path.home() / ".platformio/packages"
CHIPS = {"s3": ("ultra", "toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-", 1), "esp32": ("esp32dev", "toolchain-xtensa-esp32/bin/xtensa-esp32-elf-", 0)}
BUILD = {k: pathlib.Path(os.environ.get("BUILD_" + k.upper(), ROOT / ".pio/build" / v[0])) for k, v in CHIPS.items()}
T, D, I = 0x40400000, 0x3F000000, 0x60000000; STEP = 0x100000; ROOM, BIAS, ISTEP = 1 << 18, 1 << 15, 1 << 28      # кожній функції чи змінній прошивки — своє вікно 256 КБ: гра бере й адреси всередині неї (поле структури, елемент масиву)


def games():
    for ln in (NAT / "games.txt").read_text(encoding="utf-8").splitlines():
        if ln.strip() and ln[0] != "#": yield dict(zip(("id", "src", "name", "hint", "icon", "fn", "ver", "for", "about"), [x.strip() for x in ln.split("|")]))


def run(tool, *a): return subprocess.run([str(tool), *map(str, a)], check=True, capture_output=True, text=True).stdout
def abi_file(chip): return ROOT / f"src/system/abi_{chip}.txt"
def abi(chip): return [l for l in abi_file(chip).read_text().split("\n") if l] if abi_file(chip).exists() else []


def link(pre, obj, reset, runf, syms, t, d, i, out):
    ld = f"""ENTRY({runf})
SECTIONS {{
  .text {t:#x} : {{ *(.literal .literal.*) *(.text .text.*) . = ALIGN(4); }}
  .data {d:#x} : {{ *(.rodata .rodata.* .gnu.linkonce.r.*) . = ALIGN(4); _ctors = .; KEEP(*(.ctors .ctors.* .init_array .init_array.*)) _ctorsEnd = .; *(.data .data.*) . = ALIGN(4); }}
  .bss : {{ *(.bss .bss.* COMMON) . = ALIGN(4); }}
  /DISCARD/ : {{ *(.xt.* .xtensa.* .comment .eh_frame .debug*) }}
}}
""" + "".join(f"{s} = {i + n * ROOM:#x};\n" for n, s in enumerate(syms))
    p = out + ".ld"; open(p, "w").write(ld)
    run(pre + "ld", "--gc-sections", "-u", reset, "-u", runf, "-T", p, "-o", out, obj)
    r = {}
    for l in run(pre + "nm", out).split("\n"):
        f = l.split()
        if len(f) == 3: r[f[2]] = int(f[0], 16)
    b = {}
    for l in run(pre + "size", "-A", out).split("\n"):
        f = l.split()
        if len(f) == 3 and f[0].startswith("."): b[f[0]] = int(f[1])
    for s in (".text", ".data"): run(pre + "objcopy", "-O", "binary", "--only-section=" + s, out, out + s)
    return pathlib.Path(out + ".text").read_bytes(), pathlib.Path(out + ".data").read_bytes() if b.get(".data") else b"", b.get(".bss", 0), r


def undef(pre, obj): return [l.split()[-1] for l in run(pre + "nm", "-u", obj).split("\n") if l.strip() and l.split()[0] == "U"]
def mangled(g): f = [f"game{g['fn']}Reset", f"game{g['fn']}Run"]; return [f"_Z{len(x)}{x}v" for x in f]


def module(chip, g, tmp):
    env, tc, num = CHIPS[chip]; pre = str(HOME / tc); obj = BUILD[chip] / "src/games" / (g["src"] + ".o"); syms = abi(chip); reset, runf = mangled(g)
    miss = [s for s in undef(pre, obj) if s not in syms]
    if miss: raise SystemExit(f"{chip}/{g['id']}: у таблиці немає {' '.join(miss)} — спершу `modules.py abi` і нова збірка прошивки")
    L = [link(pre, obj, reset, runf, syms, *a, f"{tmp}/{chip}_{g['id']}_{k}") for k, a in enumerate(((T, D, I), (T + STEP, D, I), (T, D + STEP, I), (T, D, I + ISTEP)))]
    t0, d0, bss, sym = L[0]; out, rel = [], []; top = 0
    for part in (0, 1):
        w = [struct.unpack(f"<{len(x[part]) // 4}I", x[part]) for x in L]; assert len({len(x) for x in w}) == 1, "довжина гри залежить від адреси"
        res, at = list(w[0]), []
        for k, (a, b, c, e) in enumerate(zip(*w)):
            if a == b == c == e: continue
            if b - a == STEP and c == a == e: v, kind = a - T, 1
            elif c - a == STEP and b == a == e: v, kind = a - D, 2
            elif e - a == ISTEP and b == a == c: v, kind = a - I + BIAS, 3; assert v // ROOM < len(syms); top = max(top, v // ROOM + 1)
            else: raise SystemExit(f"{chip}/{g['id']}: незрозуміле слово {k}: {a:x} {b:x} {c:x} {e:x}")
            assert 0 <= v < 1 << 30; res[k] = kind << 30 | v; at.append(k)
        r = bytearray(); p = 0
        for k in at:
            s = k - p; p = k
            while s >= 255: r.append(255); s -= 255
            r.append(s)
        out.append(struct.pack(f"<{len(res)}I", *res)); rel.append(bytes(r))
    pic = NAT / (g["id"] + ".pic"); pic = pic.read_bytes() if pic.exists() else bytes(1024); assert len(pic) == 1024
    icon = re.search(rf"ICON_{g['icon']}\[32\] = \{{([^}}]*)", (ROOT / "src/system/icons.h").read_text()); icon = bytes(int(x, 16) for x in icon[1].split(","))
    body = pic + out[0] + out[1] + rel[0] + rel[1]; s = lambda k, n: g[k].encode()[:n - 1]
    head = struct.pack("<4sBBH11I12s25s33s10s200s32s", b"VGM1", num, GEN, top, len(out[0]), len(out[1]), bss, sym[reset] - T, sym[runf] - T, sym["_ctors"] - D, (sym["_ctorsEnd"] - sym["_ctors"]) // 4,
                       len(rel[0]), len(rel[1]), zlib.crc32(body), 0, s("id", 12), s("name", 25), s("hint", 33), s("ver", 10), s("about", 200), icon)
    head += bytes(364 - len(head)); assert len(head) == 364
    return head + body, (len(out[0]), len(out[1]), bss, top)


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else "build"; only = os.environ.get("CHIP", "s3 esp32").split()
    if what == "abi":
        for chip in only:
            pre = str(HOME / CHIPS[chip][1]); have = abi(chip); extra = [l.strip() for l in (NAT / "abi_extra.txt").read_text().split("\n") if l.strip() and l[0] != "#"] if (NAT / "abi_extra.txt").exists() else []
            new = sorted({s for g in games() if g["for"] != "light" or chip == "esp32" for s in undef(pre, BUILD[chip] / "src/games" / (g["src"] + ".o"))} | set(extra)) ; new = [s for s in new if s not in have]
            abi_file(chip).write_text("\n".join(have + new) + "\n"); print(f"{chip}: було {len(have)}, додано {len(new)}: {' '.join(new)[:600]}")
        s = "// Згенеровано tools/modules.py abi: функції прошивки, доступні скачаним іграм. Номери сталі — нові лише в кінець.\n#if !defined(GAMEOS_EMU)\n"
        for k, chip in enumerate(("s3", "esp32")): s += ("#if defined(BOARD_ULTRA)\n" if not k else "#else\n") + "  .section .rodata.voltixAbi, \"a\"\n  .align 4\n  .global voltixAbi\n  .global voltixAbiN\nvoltixAbi:\n" + "".join(f"  .long {x}\n" for x in abi(chip)) + f"voltixAbiN:\n  .long {len(abi(chip))}\n"
        (ROOT / "src/system/abi.S").write_text(s + "#endif\n#endif\n"); return
    out = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else NAT
    with tempfile.TemporaryDirectory() as tmp:
        for chip in only:
            d = out / chip; d.mkdir(parents=True, exist_ok=True); L = []
            for g in games():
                if g["for"] == "light" and chip != "esp32": continue
                b, n = module(chip, g, tmp); f = g["name"] + ".vgm"; (d / f).write_bytes(b); L.append(f"{f}|{g['name']}|{g['hint']}|{len(b)}|{g['about']}"); print(f"{chip:5} {f:14} {len(b):6} Б: код {n[0]}, дані {n[1]}, bss {n[2]}, номерів {n[3]}")
            (d / "list.txt").write_text("\n".join(L) + "\n", encoding="utf-8")


main()
