#pragma once
#include "Arduino.h"
class EEPROMClass {
 public:
  uint8_t d[512];
  EEPROMClass() { memset(d, 0xFF, sizeof d); }
  bool begin(size_t) { return true; }
  uint8_t read(int a) { return d[a & 511]; }
  void write(int a, uint8_t v) { d[a & 511] = v; }
  bool commit();
};
extern EEPROMClass EEPROM;
inline bool EEPROMClass::commit() { extern void emuEepromCommit(); emuEepromCommit(); return true; }
