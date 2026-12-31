#!/usr/bin/env python3
"""GameOS — веб-меню без приставки: прошивка в емуляторі йде в справжньому часі й роздає свою сторінку.

  bash tools/emulator/build.sh && python3 tools/emulator/webrun.py 8080      # далі http://localhost:8080
BOARD=wroom — друга плата, SAN=1 LD_PRELOAD="$(gcc -print-file-name=libasan.so)" — з перевіркою пам'яті."""
import os, shutil, signal, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); port = sys.argv[1] if len(sys.argv) > 1 else "8080"; life = float(sys.argv[2]) if len(sys.argv) > 2 else 1e9
os.environ["EMU_PORT"] = port; os.environ["NOBUILD"] = "1"; os.chdir(HERE); sys.path.insert(0, HERE)
import shoot
data = os.path.join(HERE, "build", f"web_data_{port}"); shutil.rmtree(data, ignore_errors=True)          # свій «диск» на кожен запуск: перевірки можуть іти одночасно
def bye(*_): shutil.rmtree(data, ignore_errors=True); os._exit(0)
signal.signal(signal.SIGTERM, bye); signal.signal(signal.SIGINT, bye)
os.makedirs(data + "/fs")
if os.environ.get("FILES"): shutil.copytree(os.environ["FILES"], data + "/fs", dirs_exist_ok=True)      # FILES=тека — що вже лежить на диску приставки
L = shoot.load(); L.emu_start(data.encode(), 0); L.emu_run(5600); L.emu_set(b"wifi", 1); print(f"http://localhost:{port}", flush=True)
t0 = time.monotonic(); v0 = L.emu_ms()
while time.monotonic() - t0 < life:
    lag = int((time.monotonic() - t0) * 1000) - (L.emu_ms() - v0)
    if lag > 400: v0 -= lag - 50; lag = 50                                                                # комп'ютер відволікся: не наздоганяємо ривком
    if lag > 0: L.emu_run(min(50, lag))
    else: time.sleep(.002)
bye()
