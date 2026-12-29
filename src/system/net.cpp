// Voltix — мережа (див. net.h)
#include "../voltix.h"
#include "net.h"
#include "blehost.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <esp_wifi.h>
#include <time.h>

extern WebServer server;
extern bool wifiEnabled;

static bool radioOn = false, apOn = false, serverOn = false, mdnsOn = false;
static volatile NetState state = NET_OFF;
static volatile NetFail fail = NETF_NONE;
static volatile uint8_t lastReason = 0;
static char curSsid[33] = "", pendPass[65] = "";
static uint32_t connT = 0;
static bool saveOnSuccess = false;
static bool scanning = false;
static int scanPass = 0, scanRetries = 0;
static const int SCAN_PASSES = 2;
static const uint32_t SCAN_MS_PER_CH = 300;
static int scanCount = -1;
static uint32_t scanT = 0;
static NetAP aps[32];
static bool timeStarted = false;

static void applyMode() {
  wifi_mode_t m = radioOn && apOn ? WIFI_AP_STA : radioOn ? WIFI_STA : apOn ? WIFI_AP : WIFI_OFF;
  if (WiFi.getMode() != m) WiFi.mode(m);
  if (m != WIFI_OFF) {
    // без енергозбереження веб-меню відповідає швидше, але разом з Bluetooth потрібен MIN_MODEM
    esp_wifi_set_ps(bleStackUp() ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
  }
  wifiEnabled = radioOn || apOn;
}

static void ensureServer() {
  if (!serverOn && (radioOn || apOn)) { server.begin(); serverOn = true; }
  if (!mdnsOn && (state == NET_CONNECTED || apOn)) {
    if (MDNS.begin("gameos")) { MDNS.addService("http", "tcp", 80); mdnsOn = true; }
  }
}

static void onWifiEvent(WiFiEvent_t ev, WiFiEventInfo_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) lastReason = info.wifi_sta_disconnected.reason;
  if (ev == ARDUINO_EVENT_WIFI_STA_GOT_IP) lastReason = 0;
}

static void startTime() {
  if (timeStarted) return;
  char tz[48];
  int h = vs.tzHours;
  // POSIX TZ: знак навпаки; літній час — правило ЄС (остання неділя березня/жовтня)
  if (vs.dst) snprintf(tz, sizeof tz, "STD%dDST,M3.5.0/3,M10.5.0/4", -h);
  else snprintf(tz, sizeof tz, "STD%d", -h);
  configTzTime(tz, "pool.ntp.org", "time.google.com");
  timeStarted = true;
}

void netBegin() {
  WiFi.persistent(false);                 // свої паролі тримаємо в NVS самі
  WiFi.onEvent(onWifiEvent);
  if (vs.apOnBoot) netApStart();
  if (vs.autoConnect && netSavedCount() > 0) {
    SavedNet n; netSavedGet(0, n);
    netConnect(n.ssid, n.pass);
  }
}

void netLoop() {
  if (scanning) {
    int n = WiFi.scanComplete();
    if (n >= 0) {
      // кожен прохід доповнює список: слабкі мережі, що не встигли відповісти в першому, з'являються в другому
      int k = scanPass == 0 ? 0 : max(0, scanCount);
      for (int i = 0; i < n && k < 32; i++) {
        String s = WiFi.SSID(i);
        if (!s.length()) continue;                       // приховані мережі не показуємо
        bool dup = false;                                // одна назва — один рядок (найсильніший)
        for (int j = 0; j < k; j++) if (!strcmp(aps[j].ssid, s.c_str())) { dup = true; if (WiFi.RSSI(i) > aps[j].rssi) aps[j].rssi = WiFi.RSSI(i); }
        if (dup) continue;
        NetAP& a = aps[k++];
        strlcpy(a.ssid, s.c_str(), sizeof a.ssid);
        a.rssi = WiFi.RSSI(i); a.channel = WiFi.channel(i); a.enc = WiFi.encryptionType(i);
        memcpy(a.bssid, WiFi.BSSID(i), 6);
        SavedNet sn; a.saved = netSavedFind(a.ssid, sn);
      }
      // сильніші вище
      for (int i = 1; i < k; i++) for (int j = i; j > 0 && aps[j].rssi > aps[j - 1].rssi; j--) std::swap(aps[j], aps[j - 1]);
      scanCount = k; scanT = millis();
      WiFi.scanDelete();
      if (++scanPass < SCAN_PASSES) WiFi.scanNetworks(true, false, false, SCAN_MS_PER_CH);   // ще один прохід
      else scanning = false;
    } else if (n == WIFI_SCAN_FAILED) {
      // радіо зайняте (наприклад, якраз підключаємось) — пробуємо ще раз, старий список не стираємо
      static uint32_t retryT = 0;
      if (scanRetries < 3) { if (millis() - retryT > 600) { retryT = millis(); scanRetries++; WiFi.scanNetworks(true, false, false, SCAN_MS_PER_CH); } }
      else { scanning = false; if (scanCount < 0) scanCount = 0; }
    }
  }

  if (state == NET_CONNECTING) {
    wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) {
      state = NET_CONNECTED; fail = NETF_NONE;
      if (saveOnSuccess) netSavedPut(curSsid, pendPass);
      for (int i = 0; i < max(0, scanCount); i++) if (!strcmp(aps[i].ssid, curSsid)) aps[i].saved = true;
      startTime();
    } else {
      uint8_t r = lastReason;
      bool wrong = (r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                    r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_EXPIRE ||
                    r == WIFI_REASON_MIC_FAILURE);
      if (st == WL_NO_SSID_AVAIL || r == WIFI_REASON_NO_AP_FOUND) fail = NETF_NO_AP;
      else if (wrong || st == WL_CONNECT_FAILED) fail = NETF_WRONG_PASS;
      if ((fail != NETF_NONE && millis() - connT > 3500) || millis() - connT > 15000) {
        if (fail == NETF_NONE) fail = NETF_TIMEOUT;
        state = NET_FAILED;
        WiFi.disconnect(false, false);
      }
    }
  } else if (state == NET_CONNECTED && WiFi.status() != WL_CONNECTED) {
    // зв'язок пропав — WiFi сам перепідключається; показуємо «підключення»
    state = NET_CONNECTING; connT = millis(); fail = NETF_NONE; saveOnSuccess = false;
  }
  ensureServer();
  if (serverOn) server.handleClient();
}

void netSetRadio(bool on) {
  if (on == radioOn) return;
  radioOn = on;
  if (!on) { WiFi.disconnect(false, false); state = NET_OFF; scanning = false; }
  else if (state == NET_OFF) state = NET_IDLE;
  applyMode();
}
bool netRadioOn() { return radioOn; }

void netScanStart() {
  if (scanning) return;
  if (!radioOn) netSetRadio(true);
  // 300 мс на канал (роутери шлють «маячок» раз на ~100 мс) і два проходи — ~8 с, зате бачимо майже все
  scanPass = 0; scanRetries = 0;
  WiFi.scanNetworks(true, false, false, SCAN_MS_PER_CH);
  scanning = true;
}
bool netScanning() { return scanning; }
int netScanCount() { return scanCount; }
const NetAP* netScanResult(int i) { return (i >= 0 && i < scanCount) ? &aps[i] : nullptr; }
uint32_t netScanAgeMs() { return scanCount < 0 ? 0xFFFFFFFF : millis() - scanT; }

void netConnect(const char* ssid, const char* pass) {
  if (!radioOn) netSetRadio(true);
  SavedNet sn;
  if (!pass && netSavedFind(ssid, sn)) pass = sn.pass;
  strlcpy(curSsid, ssid, sizeof curSsid);
  strlcpy(pendPass, pass ? pass : "", sizeof pendPass);
  saveOnSuccess = true;
  lastReason = 0; fail = NETF_NONE;
  WiFi.disconnect(false, false);
  WiFi.begin(curSsid, pendPass[0] ? pendPass : nullptr);
  state = NET_CONNECTING; connT = millis();
}

void netDisconnect() {
  WiFi.disconnect(false, false);
  state = radioOn ? NET_IDLE : NET_OFF;
  fail = NETF_NONE;
}

NetState netState() { return state; }
NetFail netFail() { return fail; }
const char* netFailText() {
  switch (fail) {
    case NETF_WRONG_PASS: return "Wrong password";
    case NETF_NO_AP:      return "Network not found";
    case NETF_TIMEOUT:    return "No response";
    case NETF_OTHER:      return "Connection error";
    default:              return "";
  }
}
const char* netSsid() { return curSsid; }
String netIp() { return state == NET_CONNECTED ? WiFi.localIP().toString() : String(""); }
int netRssi() { return state == NET_CONNECTED ? WiFi.RSSI() : -127; }
uint32_t netConnectStartedMs() { return connT; }

void netApStart() {
  apOn = true;
  applyMode();
  WiFi.softAP(vs.apSsid, strlen(vs.apPass) >= 8 ? vs.apPass : nullptr);
  ensureServer();
}
void netApStop() {
  if (!apOn) return;
  WiFi.softAPdisconnect(false);
  apOn = false;
  applyMode();
}
bool netApOn() { return apOn; }
String netApIp() { return apOn ? WiFi.softAPIP().toString() : String(""); }
int netApClients() { return apOn ? WiFi.softAPgetStationNum() : 0; }

bool netWebReady() { return serverOn && (state == NET_CONNECTED || apOn); }
String netWebUrl() {
  if (state == NET_CONNECTED) return String("http://") + WiFi.localIP().toString();
  if (apOn) return String("http://") + WiFi.softAPIP().toString();
  return String("");
}
bool netTimeValid() { return time(nullptr) > 1700000000; }

const char* netEncName(uint8_t enc) {
  switch (enc) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Ent";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    default: return "?";
  }
}
