#!/bin/bash
# uisim — збирає екрани Voltix для ПК і запускає сценарії зі scenarios.cpp.
#   ./build.sh            — усі сценарії;   ./build.sh wifi — лише ті, де в назві є «wifi»
# Результат: tools/uisim/out/*.png і out/contact.png (аркуш усіх кадрів).
set -e
cd "$(dirname "$0")"
U8=../../.pio/libdeps/esp32dev/U8g2/src
[ -d "$U8" ] || { echo "Спершу зберіть прошивку (pio run), щоб скачалась U8g2"; exit 1; }
mkdir -p build/u8g2
if [ ! -f build/libu8g2.a ]; then
  for f in "$U8"/clib/*.c; do gcc -O1 -c -I"$U8/clib" "$f" -o build/u8g2/$(basename "$f" .c).o; done
  ar rcs build/libu8g2.a build/u8g2/*.o
fi
SRC=../../src
APPS=$(ls $SRC/apps/*.cpp 2>/dev/null || true)
g++ -std=gnu++17 -O1 -g -w -fpermissive -DARDUINO=10819 -DUISIM -Ishim -I"$U8" -I"$U8/clib" -I$SRC \
  sim.cpp scenarios.cpp stubs.cpp "$U8/U8g2lib.cpp" "$U8/U8x8lib.cpp" \
  $SRC/system/ui.cpp $SRC/system/display.cpp $SRC/system/settings.cpp $SRC/system/nav.cpp $SRC/system/weather_codes.cpp $APPS \
  build/libu8g2.a -o build/uisim
rm -f out/*.bin out/*.png
./build/uisim "$@"
python3 -I render.py
