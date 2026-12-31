// Voltix — гра рідним кодом у файлі (.vgm): лежить на диску поруч з іграми Lua, а пам'ять займає, лише поки в неї грають
// ──────────────────────────────────────────────────────────────────────────────
// Файл робить tools/modules.py з тієї самої гри, що лежить у src/games: шапка, обкладинка, код, дані і список місць,
// куди вписати справжні адреси. Функції прошивки гра кличе за номером у таблиці abi_*.S; номери ніколи не міняються,
// нові дописуються в кінець — тож стара гра працює на новій прошивці. VGM_GEN росте, лише коли міняються самі структури.
// Ultra виконує код просто з PSRAM, легка — із внутрішньої пам'яті. У прошивку, у флеш, нічого не дописується.
#pragma once
#include <Arduino.h>
static const uint8_t VGM_GEN = 1;
struct VgmHead {
  char magic[4]; uint8_t chip, gen; uint16_t imports;          // chip: 0 — ESP32, 1 — ESP32-S3; imports — скільки номерів таблиці гра хоче мати
  uint32_t text, data, bss, reset, run, ctors, nCtors, relText, relData, crc, stamp;      // crc — усього, що після шапки
  char id[12], name[25], hint[33], ver[10], about[200]; uint8_t icon[32];
};
static_assert(sizeof(VgmHead) == 364, "шапка .vgm має фіксований розмір: її пише tools/modules.py");
static const size_t VGM_COVER = 1024;                          // одразу за шапкою — картинка 128×64 у форматі екрана
bool vgmIs(const char* path);                                  // …/щось.vgm
bool vgmHead(File& f, VgmHead& h);                             // прочитати й перевірити: наша, для цього чипа, для цієї прошивки
const char* vgmBad(const char* path);                          // чому гра не піде; nullptr — усе гаразд (рахує CRC усього файлу)
const char* vgmOpen(const char* path);                         // завантажити й відкрити; nullptr — гаразд
const char* vgmPath();                                         // що зараз завантажено; "" — нічого
void vgmRun();                                                 // кадр (MODE_NATIVE)
void vgmClose();
