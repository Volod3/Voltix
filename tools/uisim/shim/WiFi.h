#pragma once
#include "Arduino.h"
class IPAddress { public: uint8_t b[4] = {0, 0, 0, 0}; IPAddress() {} IPAddress(uint8_t a, uint8_t c, uint8_t d, uint8_t e) : b{a, c, d, e} {} String toString() const { char s[16]; snprintf(s, 16, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]); return String(s); } };
typedef enum { WIFI_OFF, WIFI_STA, WIFI_AP, WIFI_AP_STA } wifi_mode_t;
typedef enum { WIFI_AUTH_OPEN, WIFI_AUTH_WEP, WIFI_AUTH_WPA_PSK, WIFI_AUTH_WPA2_PSK, WIFI_AUTH_WPA_WPA2_PSK, WIFI_AUTH_WPA2_ENTERPRISE, WIFI_AUTH_WPA3_PSK, WIFI_AUTH_WPA2_WPA3_PSK } wifi_auth_mode_t;
class WiFiClass {
 public: wifi_mode_t m = WIFI_OFF;
  void macAddress(uint8_t* x) { uint8_t d[6] = {0x24, 0x6F, 0x28, 0xA1, 0xB2, 0xC3}; memcpy(x, d, 6); }
  bool mode(wifi_mode_t v) { m = v; return true; } wifi_mode_t getMode() { return m; }
  bool softAP(const char*, const char* = nullptr) { return true; } bool softAPdisconnect(bool = false) { return true; }
  IPAddress softAPIP() { return IPAddress(192, 168, 4, 1); } int softAPgetStationNum() { return 1; }
  int scanNetworks(bool = false, bool = false, bool = false, uint32_t = 300) { return -1; } int scanComplete() { return -1; } void scanDelete() {}
  String SSID(int = 0) { return String("Emu"); } int32_t RSSI(int = 0) { return -50; }
  void disconnect(bool = false, bool = false) {} int status() { return 0; }
  IPAddress localIP() { return IPAddress(192, 168, 1, 37); } void setSleep(bool) {}
};
extern WiFiClass WiFi;
