// uisim — фальшива мережа для перевірки вкладки Wi-Fi
#include "sim.h"
#include "../../src/system/net.h"

static bool radio = false, ap = false, scanning = false;
static int scanCount = -1; static uint32_t scanT;
static NetState st = NET_OFF; static NetFail fl = NETF_NONE;
static char ssid[33] = ""; static uint32_t connT;
static NetAP aps[] = {
  {"Kyivstar_5G_Home", -48, 6, 3, {0xA4, 0x2B, 0xB0, 0x11, 0x22, 0x33}, true},
  {"TP-Link_7C1A", -61, 1, 3, {0x50, 0xC7, 0xBF, 0x7C, 0x1A, 0x02}, false},
  {"Volia Free WiFi", -70, 11, 0, {0x00, 0x1D, 0x7E, 0x55, 0x10, 0x9F}, false},
  {"Дім_Олени", -79, 4, 4, {0xC8, 0x3A, 0x35, 0x01, 0x02, 0x03}, false},
  {"ASUS_RT-AX55_with_a_very_long_name", -84, 9, 3, {0x04, 0xD4, 0xC4, 0xAA, 0xBB, 0xCC}, false},
  {"Neighbour", -91, 13, 3, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66}, false},
};
bool simWrongPass = false;

void netBegin() {} void netLoop() {
  if (scanning && millis() - scanT > 900) { scanning = false; scanCount = 6; }
  if (st == NET_CONNECTING && millis() - connT > 1500) {
    if (simWrongPass) { st = NET_FAILED; fl = NETF_WRONG_PASS; } else st = NET_CONNECTED;
  }
}
void netSetRadio(bool on) { radio = on; st = on ? NET_IDLE : NET_OFF; }
bool netRadioOn() { return radio; }
void netScanStart() { radio = true; scanning = true; scanT = millis(); if (st == NET_OFF) st = NET_IDLE; }
bool netScanning() { return scanning; }
int netScanCount() { return scanCount; }
const NetAP* netScanResult(int i) { return (i >= 0 && i < scanCount) ? &aps[i] : nullptr; }
uint32_t netScanAgeMs() { return 0; }
void netConnect(const char* s, const char*) { strlcpy(ssid, s, 33); st = NET_CONNECTING; connT = millis(); fl = NETF_NONE; }
void netDisconnect() { st = NET_IDLE; }
NetState netState() { return st; }
NetFail netFail() { return fl; }
const char* netFailText() { return fl == NETF_WRONG_PASS ? "Wrong password" : "No response"; }
const char* netSsid() { return ssid; }
String netIp() { return st == NET_CONNECTED ? String("192.168.1.37") : String(""); }
int netRssi() { return -52; }
uint32_t netConnectStartedMs() { return connT; }
void netApStart() { ap = true; } void netApStop() { ap = false; }
bool netApOn() { return ap; }
String netApIp() { return String("192.168.4.1"); }
int netApClients() { return 1; }
bool netWebReady() { return st == NET_CONNECTED || ap; }
String netWebUrl() { return String("http://192.168.1.37"); }
bool netTimeValid() { return true; }
const char* netEncName(uint8_t e) { return e == 0 ? "Open" : e == 3 ? "WPA2" : e == 4 ? "WPA/WPA2" : "WPA3"; }
void menuReturnToTop(int) { currentMode = MODE_MENU; }
