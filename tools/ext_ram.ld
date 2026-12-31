/* Voltix Ultra — статичні змінні прошивки живуть у PSRAM.
   Швидкої внутрішньої пам'яті близько 320 КБ, і лише в ній можуть працювати Wi-Fi, Bluetooth, стеки задач і захищені з'єднання.
   Раніше понад 100 КБ із неї займали буфери екранів та ігор, тому Bluetooth, ШІ й інтернет разом не вміщались («Low memory»).
   Скрипт додається до основного (INSERT) і забирає ці змінні першим. PSRAM вмикає і обнуляє src/system/board.cpp ще до конструкторів.
   У внутрішній пам'яті лишаються: емулятор Arduboy, прийом екрана Pro Micro, звук, буфер екрана (vmain) і все, що має початкове значення. */
MEMORY { vx_ext_seg (RW) : org = 0x3DE00000, len = 1M }
SECTIONS
{
  .vx_ext (NOLOAD) :
  {
    _vx_ext_start = ABSOLUTE(.);
    *(.vxext .vxext.*)
    *src/apps/*.cpp.o(EXCLUDE_FILE(*arduboy_app.cpp.o) .bss EXCLUDE_FILE(*arduboy_app.cpp.o) .bss.* EXCLUDE_FILE(*arduboy_app.cpp.o) COMMON)
    *src/games/*.cpp.o(.bss .bss.* COMMON)
    *src/system/*.cpp.o(EXCLUDE_FILE(*promicro.cpp.o *audio.cpp.o *board.cpp.o *crash.cpp.o) .bss EXCLUDE_FILE(*promicro.cpp.o *audio.cpp.o *board.cpp.o *crash.cpp.o) .bss.* EXCLUDE_FILE(*promicro.cpp.o *audio.cpp.o *board.cpp.o *crash.cpp.o) COMMON)
    /* бібліотеки, яким це дозволяє сам виробник (SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY), та USB, що працює лише з задач */
    *libnet80211.a:(.bss .bss.* COMMON)
    *liblwip.a:(.bss .bss.* COMMON)
    *libmdns.a:(.bss .bss.* COMMON)
    *libNimBLE-Arduino.a:(.bss .bss.* COMMON)
    *libarduino_tinyusb.a:(.bss .bss.* COMMON)
    . = ALIGN(16);
    _vx_ext_end = ABSOLUTE(.);
  } > vx_ext_seg
}
INSERT BEFORE .dram0.data;
