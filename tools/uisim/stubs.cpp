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

bool invertColors = false; bool gNeedReset = false;
void saveSettings() {}
void setInvert(bool on) { invertColors = on; }

// ── фальшивий інтернет ──────────────────────────────────────────────────────
#include "../../src/system/inet.h"
WeatherData inetWeather; RatesData inetRates; IpData inetIp; PingData inetPing;
static InetStatus ist[IJ_COUNT];
void inetRequest(InetJob j) {
  ist[j] = IS_OK;
  if (j == IJ_WEATHER) {
    WeatherData w; strcpy(w.city, "Київ"); w.temp = -3.4f; w.feels = -8; w.hum = 86; w.code = 71; w.wind = 4.2f; w.pressure = 1016; w.isDay = true;
    for (int i = 0; i < 24; i++) { w.hourly[i] = (int8_t)(-3 - 4 * sinf((i + 3) / 24.0f * 6.283f)); w.hourlyCode[i] = i < 6 ? 71 : i < 14 ? 3 : 2; }
    w.hourNow = 21;
    const char* wd[7] = {"Tod", "Wed", "Thu", "Fri", "Sat", "Sun", "Mon"};
    int8_t mx[7] = {-1, 0, 2, 4, 1, -2, -5}, mn[7] = {-6, -5, -3, 0, -4, -8, -11}; int8_t cd[7] = {71, 3, 61, 2, 0, 73, 0};
    for (int i = 0; i < 7; i++) { strcpy(w.days[i].wd, wd[i]); w.days[i].tmax = mx[i]; w.days[i].tmin = mn[i]; w.days[i].code = cd[i]; w.days[i].pop = i * 13 % 90; }
    w.nDays = 7; w.valid = true; w.fetchedAt = millis(); inetWeather = w;
  }
  if (j == IJ_RATES) {
    RatesData r; strcpy(r.date, "01.12.2026");
    const char* cc[6] = {"USD", "EUR", "PLN", "GBP", "CHF", "CZK"}; const char* nm[6] = {"US dollar", "Euro", "Polish zloty", "British pound", "Swiss franc", "Czech koruna"};
    float v[6] = {41.27f, 47.83f, 11.29f, 55.61f, 51.02f, 1.94f};
    for (int i = 0; i < 6; i++) { strcpy(r.r[i].cc, cc[i]); strcpy(r.r[i].name, nm[i]); r.r[i].rate = v[i]; } r.n = 6; r.valid = true; inetRates = r;
  }
  if (j == IJ_IPINFO) { strcpy(inetIp.ip, "93.175.201.44"); strcpy(inetIp.isp, "Kyivstar GSM"); strcpy(inetIp.city, "Kyiv"); strcpy(inetIp.country, "Ukraine"); strcpy(inetIp.tz, "Europe/Kyiv"); inetIp.valid = true; }
  if (j == IJ_PING) { PingData p; int ms[5] = {38, 41, 120, 35, 44}; for (int i = 0; i < 5; i++) p.ms[p.n++] = ms[i]; p.avg = 55; p.valid = true; inetPing = p; }
}
InetStatus inetStatus(InetJob j) { return ist[j]; }
const char* inetError(InetJob) { return "No connection"; }
uint8_t builtinPin = 2; bool builtinLedEnabled = false;
void sndFlashOn() {} void sndFlashOff() {}
void sndCalcKey() {} void sndCalcOp() {} void sndCalcEqual() {} void sndCalcError() {} void sndCalcClear() {}
void sndTimerStart() {} void sndTimerAlarm() {} void sndTimerTick() {}
void sndSwStart() {} void sndSwStop() {} void sndSwReset() {}
void sndBatLow() {} void sndBatFull() {}
EspClass ESP;
uint8_t ssTimeoutSec = 30; int ledColorIndex = 1; float batteryCalibration = 1.067f; uint8_t d2EffectGlobal = 0;
const char* ledColorNames[] = {"RAINBOW","OCEAN","FIRE","AURORA","PULSE","RED","GREEN","BLUE","YELLOW","CYAN","MAGENTA","WHITE"};
const int ledColorCount = 12;
void batteryInvalidate() {}
int audioListThemes(char n[][24], int) { strcpy(n[0], "default"); strcpy(n[1], "retro"); strcpy(n[2], "soft"); return 3; }
bool audioLoadTheme(const char*) { return true; }
void audioSetPins(uint8_t, uint8_t) {}
#include <WiFi.h>
WiFiClass WiFi;
float temperatureRead() { return 47.0f; }
bool irPlayFile(const char*) { return true; }
bool audioPlayWav(const char*) { return true; } bool audioWavPlaying() { return true; }
uint32_t audioWavPosMs() { return 63000; } uint32_t audioWavLenMs() { return 182000; }
uint8_t audioLevel() { return 180; } uint16_t audioCurrentFreq() { return 880; } void audioWavStop() {}
#include "../../src/system/ir.h"
#include <IRrecv.h>
int irLoadRemote(const char*, IrSignal* o, int) {
  const char* n[4] = {"Power", "Vol +", "Vol -", "Канал +"}; const char* p[4] = {"NEC", "NEC", "NEC", "Samsung32"};
  for (int i = 0; i < 4; i++) { memset(&o[i], 0, sizeof(IrSignal)); strcpy(o[i].name, n[i]); strcpy(o[i].protocol, p[i]); }
  o[2].raw = true; return 4;
}
bool irSendSignal(const char*, const IrSignal&) { return true; }
void irRxStart() {} void irRxStop() {} uint16_t irRxNoise() { return 0; }
static int rxCount = 0;
bool irRxPoll(IrCapture& c) {
  if (++rxCount % 90) return false;
  memset(&c, 0, sizeof c); c.valid = true; c.known = rxCount % 180 == 0; strcpy(c.protocol, c.known ? "NEC" : "RAW");
  c.address = 0x04; c.command = 0x08; c.rawLen = 67;
  c.raw[0] = 9000; c.raw[1] = 4500; for (int i = 2; i < 67; i++) c.raw[i] = (i & 1) ? ((i * 7) % 3 ? 560 : 1690) : 560;
  return true;
}
bool irSaveCapture(const char*, const char*, const IrCapture&) { return true; }
ToolMode toolMode = TOOL_MENU; void legacyToolStart(int) {} bool legacyToolRun() { return false; } void bootButtonTest() {}
volatile bool emuBleConnected = false;
void emuIrCarrier(bool) {}
bool emuIrPoll(decode_results*) { return false; }
void emuIrSent(const char*) {}
void emuWireTx(uint8_t, const uint8_t*, size_t) {}
bool emuWirePresent(uint8_t a) { return a == 0x3C; }
void emuEepromCommit() {}
