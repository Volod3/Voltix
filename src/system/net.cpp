// Voltix — мережа (див. net.h)
#include "../voltix.h"
#include "net.h"
#include "blehost.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <esp_wifi.h>
#include <esp_task_wdt.h>
#include <time.h>

extern WebServer server;
extern bool wifiEnabled;

static bool radioOn = false, apOn = false, serverOn = false, mdnsOn = false;
static volatile NetState state = NET_OFF;
static volatile NetFail fail = NETF_NONE;
static volatile uint8_t lastReason = 0, dropCount = 0;
static char curSsid[33] = "", pendPass[65] = "";
static uint32_t connT = 0;
static bool saveOnSuccess = false;
// Автоперепідключення: зв'язок зник або мережі ще не було при старті — пробуємо збережені мережі по колу, дедалі рідше
static bool keepTrying = false, again = false; static uint32_t retryAt = 0, retryGap = 0; static int retryIdx = 0;
static bool scanning = false;
static int scanPass = 0, scanRetries = 0;
static const int SCAN_PASSES = 2;
static const uint32_t SCAN_MS_PER_CH = 300;
static int scanCount = -1;
static uint32_t scanT = 0;
static NetAP aps[32];
static bool timeStarted = false;

// ── Радіо у фоні ─────────────────────────────────────────────────────────────
// Запуск драйвера Wi-Fi триває ~0.4 с, тож екран лише ставить завдання в чергу, а виконує їх по порядку
// окрема задача. Доки busy() — стан підключення не оцінюємо: драйвер ще показує старе.
static volatile bool held = false;
enum RadioOp : uint8_t { OP_MODE, OP_DISC, OP_BEGIN, OP_AP_ON, OP_AP_OFF, OP_SCAN, OP_SERVER };
static RadioOp ops[16]; static uint8_t opHead = 0, opTail = 0;
static bool opTask = false;
static portMUX_TYPE opMux = portMUX_INITIALIZER_UNLOCKED;
static bool busy() { portENTER_CRITICAL(&opMux); bool b = opTask || opHead != opTail; portEXIT_CRITICAL(&opMux); return b; }

static void applyMode() {
  wifi_mode_t m = held ? (apOn ? WIFI_AP_STA : WIFI_STA) : radioOn && apOn ? WIFI_AP_STA : radioOn ? WIFI_STA : apOn ? WIFI_AP : WIFI_OFF;
  bleCoexSync();                          // до зміни режиму: без енергозбереження веб швидший, але з Bluetooth потрібен MIN_MODEM
  if (WiFi.getMode() != m) WiFi.mode(m);
}
#if HAS_PSRAM
static void webTask(void*) { for (;;) { server.handleClient(); vTaskDelay(pdMS_TO_TICKS(state == NET_CONNECTED || apOn ? 4 : 100)); } }
#endif
static bool serverMissing() { return (!serverOn && (radioOn || apOn)) || (!mdnsOn && (state == NET_CONNECTED || apOn)); }
static void ensureServer() {
  if (!serverOn && (radioOn || apOn)) {
    server.begin(); serverOn = true;
#if HAS_PSRAM
    xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, nullptr, 0);
#endif
  }
  static uint32_t tryT = 0;
  if (!mdnsOn && (state == NET_CONNECTED || apOn) && (!tryT || millis() - tryT > 10000)) {
    tryT = millis();
    if (MDNS.begin("gameos")) { MDNS.addService("http", "tcp", 80); mdnsOn = true; }
  }
}
static void runOp(RadioOp op) {
  switch (op) {
    case OP_MODE: applyMode(); break;
    case OP_DISC: if (WiFi.getMode() & WIFI_STA) WiFi.disconnect(false, false); break;
    case OP_BEGIN: {
      char ss[33], pw[65]; strlcpy(ss, curSsid, sizeof ss); strlcpy(pw, pendPass, sizeof pw);
      WiFi.setAutoReconnect(false);       // повторами керуємо самі
      WiFi.disconnect(false, false); lastReason = 0;
      WiFi.begin(ss, pw[0] ? pw : nullptr); connT = millis(); break; }
    case OP_AP_ON: applyMode(); if (apOn) WiFi.softAP(vs.apSsid, strlen(vs.apPass) >= 8 ? vs.apPass : nullptr); break;
    case OP_AP_OFF: if (!apOn) { if (WiFi.getMode() & WIFI_AP) WiFi.softAPdisconnect(false); applyMode(); } break;
    case OP_SCAN: WiFi.scanNetworks(true, false, false, SCAN_MS_PER_CH); break;
    case OP_SERVER: ensureServer(); break;
  }
}
static void radioTask(void*) {
  for (;;) {
    portENTER_CRITICAL(&opMux);
    bool any = opHead != opTail; RadioOp op = OP_MODE;
    if (any) { op = ops[opTail]; opTail = (opTail + 1) & 15; } else opTask = false;
    portEXIT_CRITICAL(&opMux);
    if (!any) break;
    runOp(op);
  }
  vTaskDelete(nullptr);
}
static void radioInline() {                // пам'яті на задачу не вистачило — виконуємо тут, із короткою паузою екрана
  for (;;) {
    portENTER_CRITICAL(&opMux); bool any = opHead != opTail; RadioOp op = OP_MODE; if (any) { op = ops[opTail]; opTail = (opTail + 1) & 15; } else opTask = false; portEXIT_CRITICAL(&opMux);
    if (!any) return;
    runOp(op);
  }
}
static void post(RadioOp op) {
  portENTER_CRITICAL(&opMux);
  uint8_t last = (opHead + 15) & 15, next = (opHead + 1) & 15;
  if (!(opHead != opTail && ops[last] == op) && next != opTail) { ops[opHead] = op; opHead = next; }   // два однакові поспіль — одне
  bool start = !opTask; if (start) opTask = true;
  portEXIT_CRITICAL(&opMux);
  if (start && xTaskCreatePinnedToCore(radioTask, "radio", 6144, nullptr, 1, nullptr, 0) != pdPASS) radioInline();
}
static void modeChanged() { wifiEnabled = radioOn || apOn; }

static void onWifiEvent(WiFiEvent_t ev, WiFiEventInfo_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) { lastReason = info.wifi_sta_disconnected.reason; dropCount++; }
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

static void joinSaved() {                 // під'єднатись до збереженої мережі й не здаватися
  if (!vs.autoConnect || netSavedCount() <= 0) return;
  SavedNet n; netSavedGet(0, n);
  netConnect(n.ssid, n.pass);
  keepTrying = true; retryIdx = 1;
}
void netBegin() {
  WiFi.persistent(false);                 // свої паролі тримаємо в NVS самі
  WiFi.onEvent(onWifiEvent);
  if (vs.apOnBoot) netApStart();
  joinSaved();
}

static void retryLoop() {
  if (held || !keepTrying || !radioOn || scanning || state != NET_FAILED) return;
  if (!retryAt) { retryGap = constrain(retryGap * 2, 5000u, 60000u); retryAt = millis() + retryGap; return; }
  if ((int32_t)(millis() - retryAt) < 0) return;
  retryAt = 0;
  int n = netSavedCount(); if (!n) { keepTrying = false; return; }
  SavedNet s; netSavedGet(retryIdx++ % n, s);
  uint32_t gap = retryGap; netConnect(s.ssid, s.pass); keepTrying = true; retryGap = gap;
}

void netLoop() {
#if !HAS_PSRAM
  if (serverOn && !busy()) server.handleClient();
#endif
  if (busy()) return;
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
      if (++scanPass < SCAN_PASSES) post(OP_SCAN);   // ще один прохід
      else scanning = false;
    } else if (n == WIFI_SCAN_FAILED) {
      // радіо зайняте (наприклад, якраз підключаємось) — пробуємо ще раз, старий список не стираємо
      static uint32_t retryT = 0;
      if (scanRetries < 3) { if (millis() - retryT > 600) { retryT = millis(); scanRetries++; post(OP_SCAN); } }
      else { scanning = false; if (scanCount < 0) scanCount = 0; }
    }
  }

  if (state == NET_CONNECTING) {
    wl_status_t st = WiFi.status(); uint32_t el = millis() - connT;
    if (st == WL_CONNECTED) {
      state = NET_CONNECTED; fail = NETF_NONE; keepTrying = true; retryGap = 0; retryAt = 0;
      if (saveOnSuccess) netSavedPut(curSsid, pendPass);
      for (int i = 0; i < max(0, scanCount); i++) if (!strcmp(aps[i].ssid, curSsid)) aps[i].saved = true;
      startTime();
    } else {
      // Одна невдача ще нічого не означає (слабкий сигнал, роутер зайнятий) — пробуємо вдруге, і лише тоді показуємо причину
      uint8_t r = lastReason;
      bool wrong = r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_MIC_FAILURE;
      NetFail f = r == WIFI_REASON_NO_AP_FOUND ? NETF_NO_AP : wrong ? NETF_WRONG_PASS : NETF_NONE;
      if (f != NETF_NONE && !again && el > 1500) { again = true; lastReason = 0; post(OP_BEGIN); }
      else if ((f != NETF_NONE && again && el > 4000) || el > 18000) {
        fail = f == NETF_NONE ? NETF_TIMEOUT : f;
        state = NET_FAILED; retryAt = 0;
        post(OP_DISC);
      }
    }
  } else if (state == NET_CONNECTED && WiFi.status() != WL_CONNECTED) {
    // зв'язок пропав — одразу підключаємось знову
    state = NET_CONNECTING; connT = millis(); fail = NETF_NONE; saveOnSuccess = false; again = false; lastReason = 0;
    post(OP_BEGIN);
  }
  retryLoop();
  static uint32_t srvT = 0;
  if (serverMissing() && millis() - srvT > 500) { srvT = millis(); post(OP_SERVER); }
}

static void radioSet(bool on) {
  if (on == radioOn) return;
  radioOn = on;
  if (!on) { post(OP_DISC); state = NET_OFF; scanning = false; keepTrying = false; }
  else if (state == NET_OFF) state = NET_IDLE;
  modeChanged(); post(OP_MODE);
}
// Увімкнули Wi-Fi — одразу шукаємо збережену мережу, як при старті
void netSetRadio(bool on) { const bool was = radioOn; radioSet(on); if (on && !was) joinSaved(); }
bool netRadioOn() { return radioOn; }
void netHold(bool on) { if (held == on) return; held = on; post(OP_MODE); if (on) while (busy()) delay(5); }   // ESP-NOW потребує вже готового радіо

void netScanStart() {
  if (scanning) return;
  if (!radioOn) radioSet(true);
  // 300 мс на канал (роутери шлють «маячок» раз на ~100 мс) і два проходи — ~8 с, зате бачимо майже все
  scanPass = 0; scanRetries = 0;
  post(OP_SCAN);
  scanning = true;
}
bool netScanning() { return scanning; }
int netScanCount() { return scanCount; }
const NetAP* netScanResult(int i) { return (i >= 0 && i < scanCount) ? &aps[i] : nullptr; }
uint32_t netScanAgeMs() { return scanCount < 0 ? 0xFFFFFFFF : millis() - scanT; }

void netConnect(const char* ssid, const char* pass) {
  if (!radioOn) radioSet(true);
  SavedNet sn;
  if (!pass && netSavedFind(ssid, sn)) pass = sn.pass;
  strlcpy(curSsid, ssid, sizeof curSsid);
  strlcpy(pendPass, pass ? pass : "", sizeof pendPass);
  saveOnSuccess = true;
  lastReason = 0; fail = NETF_NONE; again = false; keepTrying = false; retryAt = 0; retryGap = 0;
  state = NET_CONNECTING; connT = millis();
  post(OP_BEGIN);
}

void netDisconnect() {
  post(OP_DISC);
  state = radioOn ? NET_IDLE : NET_OFF;
  fail = NETF_NONE; keepTrying = false;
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

void netApStart() { apOn = true; modeChanged(); post(OP_AP_ON); }
void netApStop() { if (!apOn) return; apOn = false; modeChanged(); post(OP_AP_OFF); }
bool netApOn() { return apOn; }
String netApIp() { return apOn ? WiFi.softAPIP().toString() : String(""); }
int netApClients() { return apOn ? WiFi.softAPgetStationNum() : 0; }

bool netWebReady() { return serverOn && !busy() && (state == NET_CONNECTED || apOn); }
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
