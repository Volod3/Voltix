#pragma once
#include "IRremoteESP8266.h"
struct decode_results { decode_type_t decode_type = UNKNOWN; uint64_t value = 0; uint32_t address = 0, command = 0; uint16_t bits = 0; volatile uint16_t* rawbuf = nullptr; uint16_t rawlen = 0; bool overflow = false, repeat = false; };
bool emuIrPoll(decode_results* r);
class IRrecv {
 public: IRrecv(uint16_t, uint16_t = 100, uint8_t = 15, bool = false) {}
  void enableIRIn(bool = false) {} void disableIRIn() {} void resume() {}
  bool decode(decode_results* r) { return emuIrPoll(r); }
  void setUnknownThreshold(uint16_t) {} void setTolerance(uint8_t = 25) {}
};
