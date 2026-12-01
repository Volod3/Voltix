#pragma once
#include "IRremoteESP8266.h"
void emuIrSent(const char* what);
class IRsend {
 public: IRsend(uint16_t) {}
  void begin() {}
  void sendRaw(const uint16_t*, uint16_t, uint16_t) { emuIrSent("raw"); }
  uint32_t encodeNEC(uint16_t a, uint16_t c) { return a << 16 | c; } void sendNEC(uint64_t, uint16_t = 32, uint16_t = 0) { emuIrSent("NEC"); }
  uint32_t encodeSAMSUNG(uint8_t a, uint8_t c) { return a << 8 | c; } void sendSAMSUNG(uint64_t, uint16_t = 32, uint16_t = 0) { emuIrSent("Samsung"); }
  uint16_t encodeRC5(uint8_t a, uint8_t c, bool = false) { return a << 6 | c; } uint16_t encodeRC5X(uint8_t a, uint8_t c, bool = false) { return a << 6 | c; }
  void sendRC5(uint64_t, uint16_t = 13, uint16_t = 0) { emuIrSent("RC5"); }
  uint64_t encodeRC6(uint32_t a, uint8_t c, uint16_t = 20) { return a << 8 | c; } void sendRC6(uint64_t, uint16_t = 20, uint16_t = 0) { emuIrSent("RC6"); }
  uint32_t encodeSony(uint16_t, uint16_t c, uint16_t a, uint16_t = 0) { return a << 7 | c; } void sendSony(uint64_t, uint16_t = 20, uint16_t = 2) { emuIrSent("Sony"); }
};
