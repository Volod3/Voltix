#!/bin/bash
# GameOS — збірка емулятора: уся прошивка + U8g2 для ПК → build/libgameos_<плата>.so
# Замість заліза: emu_main.cpp (час, кнопки, екран, пам'ять) і emu_hw.cpp (звук, мережа, інтернет).
set -e
cd "$(dirname "$0")"
U8=../../.pio/libdeps/esp32dev/U8g2/src
[ -d "$U8" ] || { echo "Спершу зберіть прошивку один раз (pio run), щоб скачалась U8g2"; exit 1; }
mkdir -p build/u8g2 build/obj
if [ ! -f build/libu8g2.a ]; then
  echo "Збираю U8g2..."
  for f in "$U8"/clib/*.c; do gcc -O2 -fPIC -c -I"$U8/clib" "$f" -o build/u8g2/$(basename "$f" .c).o; done
  ar rcs build/libu8g2.a build/u8g2/*.o
fi
SRC=../../src
# модулі, які в емуляторі замінено (залізо): звук, мережа, інтернет
EXCL="system/audio.cpp system/net.cpp system/inet.cpp"
FILES=""
for f in $SRC/*.cpp $SRC/system/*.cpp $SRC/apps/*.cpp $SRC/games/*.cpp; do
  rel=${f#$SRC/}; skip=0
  for e in $EXCL; do [ "$rel" = "$e" ] && skip=1; done
  [ $skip = 0 ] && FILES="$FILES $f"
done
# BOARD=ultra (типово) або BOARD=wroom — у кожної плати свої екрани, тож перевіряти треба обидві
BOARD=${BOARD:-ultra}; SANF=""; OUT=build/libgameos_$BOARD.so; OBJD=build/obj_$BOARD; DEFS=""
[ "$BOARD" = ultra ] && DEFS="-DBOARD_ULTRA"
if [ "$SAN" = 1 ]; then SANF="-fsanitize=address,undefined -fsanitize-recover=address -fno-omit-frame-pointer"; OUT=build/libgameos_${BOARD}_san.so; OBJD=build/obj_${BOARD}_san; fi
if [ "$SOUND" = 1 ]; then DEFS="$DEFS -DREAL_AUDIO"; OUT=build/libgameos_${BOARD}_snd.so; OBJD=build/obj_${BOARD}_snd; fi      # справжній звук, лише для webrun.py
mkdir -p $OBJD
QR=../../.pio/libdeps/esp32dev/QRCode/src
FLAGS="$SANF -std=gnu++17 -O1 -g -fPIC -w -fpermissive -DARDUINO=10819 -DGAMEOS_EMU $DEFS -I../uisim/shim -I$U8 -I$U8/clib -I$SRC -I$QR -I../../lib/lua/src -I../../.pio/libdeps/esp32dev/ArduinoJson/src -DARDUINOJSON_ENABLE_ARDUINO_STRING=0 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0 -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_PROGMEM=0"
# спільні заголовки — один раз (PCH): файл збирається вчетверо швидше
PCH=$OBJD/pch.h
if [ ! -f "$PCH.gch" ] || [ ! -f "$OBJD/pch.d" ] || [ -n "$(sed 's/^[^:]*://; s/\\$//' "$OBJD/pch.d" | xargs -r ls -d 2>/dev/null | xargs -r -I{} find {} -newer "$PCH.gch" 2>/dev/null | head -1)" ]; then
  echo "#include \"$(cd $SRC && pwd)/voltix.h\"" > "$PCH"; touch "$OBJD/.t0"; g++ $FLAGS -x c++-header -MMD -MF "$OBJD/pch.d" "$PCH" -o "$PCH.gch"; touch -r "$OBJD/.t0" "$PCH.gch"
fi
# інкрементно й паралельно: перезбираємо файл, якщо змінився він сам або будь-який його заголовок (.d від -MMD)
OBJS=""; TODO=""
for f in $FILES emu_main.cpp emu_hw.cpp emu_sound.cpp textcheck.cpp "$U8/U8g2lib.cpp" "$U8/U8x8lib.cpp"; do
  o=$OBJD/$(echo "$f" | tr '/.' '__').o
  if [ ! -f "$o" ] || [ ! -f "${o%.o}.d" ] || [ "$PCH.gch" -nt "$o" ] || [ -n "$(sed 's/^[^:]*://; s/\\\\$//' "${o%.o}.d" | xargs -r ls -d 2>/dev/null | xargs -r -I{} find {} -newer "$o" 2>/dev/null | head -1)" ]; then TODO="$TODO$f $o"$'\n'; fi
  OBJS="$OBJS $o"
done
export FLAGS PCH   # .o отримує час ПОЧАТКУ збірки: правка, зроблена під час компіляції, не загубиться
[ -n "$TODO" ] && printf %s "$TODO" | xargs -P "${JOBS:-8}" -n 2 sh -c 'echo "  $0"; I="-include $PCH"; case "$0" in *U8g2lib.cpp|*U8x8lib.cpp) I=;; esac; T="$1.t0"; touch "$T"; g++ $FLAGS $I -MMD -MP -c "$0" -o "$1" || exit 255; touch -r "$T" "$1"; rm -f "$T"'
# Lua (C): власні програми
mkdir -p $OBJD/lua; for f in ../../lib/lua/src/*.c; do o=$OBJD/lua/$(basename "$f" .c).o; [ -f "$o" ] && [ ! "$f" -nt "$o" ] || echo "$f $o"; done | xargs -r -P "${JOBS:-8}" -n 2 sh -c 'gcc '"$SANF"' -std=gnu11 -O1 -g -fPIC -w -DLUAI_MAXCCALLS=60 -c "$0" -o "$1" || exit 255'
# бібліотека QR-кодів (C)
qo=$OBJD/qrcode.o
if [ ! -f "$qo" ] || [ "$QR/qrcode.c" -nt "$qo" ]; then gcc $SANF -std=gnu11 -O1 -g -fPIC -w -I$QR -c "$QR/qrcode.c" -o "$qo"; fi
g++ $SANF -shared -o $OUT $OBJS $qo $OBJD/lua/*.o build/libu8g2.a -lpthread
echo "Готово: tools/emulator/$OUT"
