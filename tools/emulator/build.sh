#!/bin/bash
# GameOS — збірка емулятора: уся прошивка + U8g2 для ПК → build/libgameos.so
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
# модулі, які в емуляторі замінено (залізо): звук, мережа, інтернет, веб-сервер
EXCL="system/audio.cpp system/net.cpp system/inet.cpp system/web.cpp"
FILES=""
for f in $SRC/*.cpp $SRC/system/*.cpp $SRC/apps/*.cpp $SRC/games/*.cpp; do
  rel=${f#$SRC/}; skip=0
  for e in $EXCL; do [ "$rel" = "$e" ] && skip=1; done
  [ $skip = 0 ] && FILES="$FILES $f"
done
SANF=""; OUT=build/libgameos.so; OBJD=build/obj
if [ "$SAN" = 1 ]; then SANF="-fsanitize=address,undefined -fsanitize-recover=address -fno-omit-frame-pointer"; OUT=build/libgameos_san.so; OBJD=build/obj_san; fi
mkdir -p $OBJD
QR=../../.pio/libdeps/esp32dev/QRCode/src
FLAGS="$SANF -std=gnu++17 -O1 -g -fPIC -w -fpermissive -DARDUINO=10819 -DGAMEOS_EMU -I../uisim/shim -I$U8 -I$U8/clib -I$SRC -I$QR"
# інкрементно: перезбираємо лише змінені файли
OBJS=""
for f in $FILES emu_main.cpp emu_hw.cpp "$U8/U8g2lib.cpp" "$U8/U8x8lib.cpp"; do
  o=$OBJD/$(echo "$f" | tr '/.' '__').o
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ ../uisim/shim/Arduino.h -nt "$o" ] || [ $SRC/voltix.h -nt "$o" ]; then
    echo "  $f"; g++ $FLAGS -c "$f" -o "$o"
  fi
  OBJS="$OBJS $o"
done
# бібліотека QR-кодів (C)
qo=$OBJD/qrcode.o
if [ ! -f "$qo" ] || [ "$QR/qrcode.c" -nt "$qo" ]; then gcc $SANF -std=gnu11 -O1 -g -fPIC -w -I$QR -c "$QR/qrcode.c" -o "$qo"; fi
g++ $SANF -shared -o $OUT $OBJS $qo build/libu8g2.a -lpthread
echo "Готово: tools/emulator/$OUT"
