// uisim/emulator — заглушка NimBLE: «хост» підключається через emuBleConnected
#pragma once
#include <vector>
#include "Arduino.h"
#include <string>
typedef int esp_power_level_t;
#define ESP_PWR_LVL_P9 9
#define ESP_PWR_LVL_P3 3
extern volatile bool emuBleConnected;
struct ble_gap_conn_desc { uint8_t peer_id_addr[7]; };
class NimBLEAddress { public: NimBLEAddress() {} NimBLEAddress(const uint8_t*) {} std::string toString() const { return "4c:8d:79:12:34:56"; } };
class NimBLEServer;
class NimBLEServerCallbacks { public: virtual ~NimBLEServerCallbacks() {} virtual void onConnect(NimBLEServer*, ble_gap_conn_desc*) {} virtual void onDisconnect(NimBLEServer*) {} };
class NimBLEUUID { public: NimBLEUUID(uint16_t = 0) {} };
class NimBLECharacteristic { public: void setValue(const uint8_t*, size_t) {} void setValue(const char*) {} void notify() {} };
class NimBLEService { public: NimBLEUUID getUUID() { return NimBLEUUID(0x1812); } };
class NimBLEServer {
 public: NimBLEServerCallbacks* cb = nullptr; bool was = false;
  void setCallbacks(NimBLEServerCallbacks* c, bool = true) { cb = c; }
  std::vector<uint16_t> getPeerDevices() { return {}; } int disconnect(uint16_t) { return 0; }
  void poll() { if (emuBleConnected != was) { was = emuBleConnected; ble_gap_conn_desc d{}; if (was) cb->onConnect(this, &d); else cb->onDisconnect(this); } }
};
class NimBLEAdvertisedDevice { public: NimBLEAddress getAddress() { return NimBLEAddress(); } int getRSSI() { return -60; } bool haveName() { return true; } std::string getName() { return "Galaxy Buds"; } };
class NimBLEAdvertisedDeviceCallbacks { public: virtual ~NimBLEAdvertisedDeviceCallbacks() {} virtual void onResult(NimBLEAdvertisedDevice*) {} };
class NimBLEScanResults {};
class NimBLEScan {
 public: NimBLEAdvertisedDeviceCallbacks* cb = nullptr;
  void setAdvertisedDeviceCallbacks(NimBLEAdvertisedDeviceCallbacks* c, bool = false) { cb = c; }
  void setActiveScan(bool) {}
  void setInterval(uint16_t) {}
  void setWindow(uint16_t) {}
  void setMaxResults(uint8_t) {}
  bool start(uint32_t, void (*done)(NimBLEScanResults), bool = false) { NimBLEAdvertisedDevice d; if (cb) cb->onResult(&d); if (done) done(NimBLEScanResults()); return true; }
  void stop() {}
};
class NimBLEAdvertising { public: void setAppearance(uint16_t) {} void addServiceUUID(NimBLEUUID) {} void setScanResponse(bool) {} void start() {} };
class NimBLEDevice {
 public:
  static NimBLEServer*& srv() { static NimBLEServer* s = nullptr; return s; }
  static void init(const std::string&) {}
  static void deinit(bool = false) { srv() = nullptr; }
  static void setSecurityAuth(bool, bool, bool) {}
  static void setPower(int) {}
  static NimBLEServer* createServer() { srv() = new NimBLEServer(); return srv(); }
  static NimBLEAdvertising* getAdvertising() { static NimBLEAdvertising a; return &a; }
  static NimBLEScan* getScan() { static NimBLEScan s; return &s; }
  static void startAdvertising() {}
  static bool getInitialized() { return srv() != nullptr; }
};
