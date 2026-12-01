#pragma once
#include "Arduino.h"
// Записи по I2C передаються середовищу: емулятор розбирає команди SH1106
// (контраст, інверсія, сон), а неіснуючі пристрої відповідають помилкою.
void emuWireTx(uint8_t addr, const uint8_t* buf, size_t n);
bool emuWirePresent(uint8_t addr);
class TwoWire {
 public: uint8_t addr = 0, buf[260]; size_t n = 0;
  bool begin(int = -1, int = -1, uint32_t = 0) { return true; }
  void setClock(uint32_t) {}
  void beginTransmission(uint8_t a) { addr = a; n = 0; }
  uint8_t endTransmission(bool = true) { emuWireTx(addr, buf, n); return emuWirePresent(addr) ? 0 : 2; }
  size_t write(uint8_t v) { if (n < sizeof buf) buf[n++] = v; return 1; }
  size_t write(const uint8_t* d, size_t k) { for (size_t i = 0; i < k; i++) write(d[i]); return k; }
  uint8_t requestFrom(int, int) { return 0; }
  int read() { return 0; }
  int available() { return 0; }
};
extern TwoWire Wire;
