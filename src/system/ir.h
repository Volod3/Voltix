// Voltix — ІЧ: файли Flipper Zero, відправка, прийом з фільтром шуму, навчання
#pragma once
#include <Arduino.h>

struct IrSignal {
  char name[24];
  bool raw;
  char protocol[12];          // NEC, NECext, Samsung32, RC5, RC5X, RC6, SIRC, SIRC15, SIRC20...
  uint32_t address, command;  // для parsed (байти з файлу, little-endian)
  uint32_t freq;              // для raw
  uint32_t dataPos;           // для raw: зсув рядка data: у файлі
};

// Файл-пульт: читає список кнопок (до 48)
int  irLoadRemote(const char* path, IrSignal* out, int max);
bool irSendSignal(const char* path, const IrSignal& s);
bool irPlayFile(const char* path);                 // відправити всі сигнали файлу (старий інтерфейс)

// Прийом
struct IrCapture {
  bool valid;
  bool known;                 // протокол розпізнано
  char protocol[12];
  uint32_t address, command;
  uint64_t value;
  uint16_t bits;
  uint16_t rawLen;
  uint32_t freq;              // несуча, Гц (для raw)
  uint16_t raw[512];          // тайминги, мкс (mark, space, ...)
};
void irRxStart();
void irRxStop();
bool irRxPoll(IrCapture& out);   // true — новий чистий сигнал
uint16_t irRxNoise();            // скільки сміттєвих спрацювань за останню секунду
bool irSaveCapture(const char* path, const char* name, const IrCapture& c, bool forceRaw = false); // дописати кнопку у файл
