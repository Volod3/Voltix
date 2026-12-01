#pragma once
#include "NimBLEDevice.h"
class NimBLEHIDDevice {
 public: NimBLECharacteristic k, m, p, man; NimBLEService svc;
  NimBLEHIDDevice(NimBLEServer*) {}
  NimBLECharacteristic* inputReport(uint8_t id) { return id == 1 ? &k : id == 2 ? &m : &p; }
  NimBLECharacteristic* manufacturer() { return &man; }
  void pnp(uint8_t, uint16_t, uint16_t, uint16_t) {} void hidInfo(uint8_t, uint8_t) {} void reportMap(uint8_t*, uint16_t) {}
  void startServices() {} void setBatteryLevel(uint8_t) {}
  NimBLEService* hidService() { return &svc; }
};
