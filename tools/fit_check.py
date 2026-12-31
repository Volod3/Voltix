"""Voltix — чи вміститься прошивка у свій розділ флешу. Підключається в platformio.ini (post:) і перевіряє готовий firmware.bin.
PlatformIO рахує не всі секції й каже «99.9 %» про образ, який уже більший за розділ, а такий завантажувач плати не запустить."""
import csv, os
Import("env")                                                                             # noqa: F821


def app_size(path):
    for r in csv.reader(l for l in open(path, encoding="utf-8") if l.strip() and not l.lstrip().startswith("#")):
        if r[1].strip() == "app": v = r[4].strip(); return int(v, 0) if v[-1] not in "KM" else int(v[:-1], 0) * (1024 if v[-1] == "K" else 1048576)
    raise SystemExit("у таблиці розділів немає app")


def check(target, source, env):
    size = os.path.getsize(target[0].get_abspath()); room = app_size(os.path.join(env.subst("$PROJECT_DIR"), env.BoardConfig().get("build.partitions")))
    print(f"Прошивка: {size} Б із {room} ({size * 100 / room:.1f} %), запас {room - size} Б")
    if size > room: print(f"\033[31mНЕ ВМІЩАЄТЬСЯ на {size - room} Б — плата з такою прошивкою не запуститься\033[0m"); os.remove(target[0].get_abspath()); env.Exit(1)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", check)                                    # noqa: F821
