// GameOS — другий і третій диски
// ──────────────────────────────────────────────────────────────────────────────
// Головний диск («/») — чип 16 МБ. Внутрішній флеш видно як теку /int, карту або чип пам'яті на роз'ємі EXP — як /sd.
// Це справжні точки монтування: усі програми, термінал і веб працюють з ними звичайними шляхами.
#pragma once
#include <Arduino.h>

struct DiskInfo { const char* name; const char* path; uint32_t totalK, usedK; };
static const uint32_t DISK_COUNTING = 0xFFFFFFFF;   // usedK: ще рахуємо (велика карта)
#if HAS_PSRAM
enum ExpDisk : uint8_t { EXP_NONE, EXP_BUSY, EXP_OK, EXP_BLANK, EXP_PINS };        // нема, шукаємо, працює, треба форматувати, піни зайняті
void disksBegin();                              // після головного диска
int  disksList(DiskInfo* d, int max);           // заповнює назви й розміри (кілька мс)
void expDiskProbe();                            // пошук у фоні; наявний диск — перевірка, чи не витягли
ExpDisk expDiskState();
bool expDiskOn();                               // карта працює або саме шукається
const char* expDiskWhat();                      // «SD card 7.4 GB»
bool expDiskFormat();                           // лише після згоди людини
void expPinTaken(uint8_t pin);                  // пін забирає інструмент: диск від'єднується
bool isDiskRoot(const char* path);
#else
inline bool isDiskRoot(const char*) { return false; }
#endif
bool fileMove(const char* from, const char* to);   // як rename, але вміє й між дисками (clip.cpp)
uint32_t diskFreeFor(const char* path);            // вільно на тому диску, де лежить шлях
