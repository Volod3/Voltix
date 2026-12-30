#!/usr/bin/env python3
"""Збирає ядро паузи для Pro Micro → src/system/avrkernel.h (потрібен toolchain-atmelavr з PlatformIO)."""
import os, re, subprocess, tempfile
H = os.path.dirname(os.path.abspath(__file__)); B = os.path.expanduser("~/.platformio/packages/toolchain-atmelavr/bin/avr-"); BASE = 0x7F00
with tempfile.TemporaryDirectory() as t:
    e, b = t + "/k.elf", t + "/k.bin"
    subprocess.run([B + "gcc", "-mmcu=atmega32u4", "-nostdlib", "-nostartfiles", f"-Wl,-Ttext={BASE:#x}", "-o", e, H + "/kernel.S"], check=True)
    subprocess.run([B + "objcopy", "-O", "binary", "-j", ".text", e, b], check=True)
    sym = {n: int(a, 16) for a, n in re.findall(r"^(\w+) \w (k_\w+)$", subprocess.run([B + "nm", e], capture_output=True, text=True, check=True).stdout, re.M)}
    d = open(b, "rb").read()
assert len(d) <= 256, len(d)
open(H + "/../../src/system/avrkernel.h", "w").write(
    "// Згенеровано tools/avrkernel/build.py з kernel.S — не редагуйте вручну\n#pragma once\n#include <stdint.h>\n"
    f"static const uint16_t AVRK_BASE = {BASE:#06x}, AVRK_RESET = {sym['k_reset']:#06x}, AVRK_INT0 = {sym['k_int0']:#06x}, AVRK_JUMP = {sym['k_jump']:#06x};   // адреси в байтах\n"
    f"static const uint8_t AVRK_CODE[{len(d)}] = {{" + ",".join(f"0x{x:02x}" for x in d) + "};\n")
print(len(d), "байтів", sym)
