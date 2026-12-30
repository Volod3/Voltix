// GameOS — плата: диск, живлення, пам'ять
// ──────────────────────────────────────────────────────────────────────────────
// Ultra: файли на зовнішньому чипі 16 МБ, напруга і струм акумулятора з INA226, великі буфери у PSRAM.
// WROOM і емулятор: диск у внутрішньому флеші, напруга з АЦП, PSRAM немає — ті самі функції, простіша начинка.
#pragma once
#include <Arduino.h>

// Перші рядки setup(): безпечні рівні на пінах, пам'ять TLS → PSRAM
void boardEarly();

// ── Диск (LittleFS) ──────────────────────────────────────────────────────────
enum DiskState : uint8_t {
  DISK_OK,          // головний диск працює
  DISK_FALLBACK,    // зовнішній чип не відповідає — маленький внутрішній диск
  DISK_FOREIGN,     // на зовнішньому чипі чужі дані: форматувати лише з дозволу
  DISK_FAIL
};
bool boardDiskBegin();              // підключає диск; порожній чип форматує сама
DiskState boardDiskState();
bool boardDiskFormatExternal();     // стерти зовнішній чип і зробити на ньому диск
bool boardDiskFormat();             // стерти файли на тому диску, що зараз працює
const char* boardDiskName();        // «16 MB flash», «internal»…

// ── Живлення ─────────────────────────────────────────────────────────────────
enum PowerState : int8_t { PWR_BATTERY = -1, PWR_PLUGGED = 0, PWR_CHARGING = 1 };
struct PowerInfo {
  bool  meter;        // є вимірювач струму (INA226); інакше лише напруга
  float volts;
  float mA;           // + розряд, − заряд
  float mAavg;        // згладжений за ~хвилину
  PowerState state;
  int   percent;
  int   minutes;      // до розряду або до повного заряду; -1 — ще невідомо
  float mAhUsed;      // витрачено, відколи працюємо від акумулятора
};
const PowerInfo& powerInfo();
void powerLoop();                   // з loop(): опитує вимірювач кілька разів на секунду
// Лінія 3.3 В: вільний пін, підтягнутий одночасно вгору і вниз, тримає її половину, а АЦП міряє від власної опори 1.1 В
float railVolts();                  // 0 — плата не вміє або ще не мірялось
float railMin();                    // найглибша просадка від увімкнення
bool  railCalibrate(float real);    // мультиметр показує real — далі рахувати від нього

// ── Пам'ять ──────────────────────────────────────────────────────────────────
void* bigAlloc(size_t n);           // спершу PSRAM, потім звичайна (звільняти free())
void* bigCalloc(size_t n);
uint32_t memFreeInternal();         // вільна швидка пам'ять
uint32_t memFreePsram();            // 0 — PSRAM немає
uint32_t memPsramSize();
