#pragma once
#include "Arduino.h"
enum rf24_datarate_e { RF24_1MBPS, RF24_2MBPS, RF24_250KBPS };
enum rf24_pa_dbm_e { RF24_PA_MIN, RF24_PA_LOW, RF24_PA_HIGH, RF24_PA_MAX };
class RF24 {
 public: uint8_t ch = 0;
  RF24(int, int) {}
  bool begin() { return true; } void setAutoAck(bool) {} void disableCRC() {} void setDataRate(rf24_datarate_e) {} void setPALevel(rf24_pa_dbm_e, bool = true) {}
  void startListening() {} void stopListening() {} void setChannel(uint8_t c) { ch = c; }
  bool testRPD() { int wifi1 = abs(ch - 12), wifi6 = abs(ch - 37), wifi11 = abs(ch - 62); return (wifi1 < 11 || wifi6 < 11 || wifi11 < 11) ? rand() % 3 == 0 : rand() % 40 == 0; }
  bool testCarrier() { return testRPD(); } bool isChipConnected() { return true; }
  void startConstCarrier(rf24_pa_dbm_e, uint8_t) {} void stopConstCarrier() {} void powerDown() {} void powerUp() {}
};
