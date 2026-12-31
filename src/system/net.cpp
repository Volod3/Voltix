// Voltix — мережа (див. net.h)
#include "../voltix.h"
#include "net.h"
#include "now.h"
#include "blehost.h"
#include <WiFi.h>
#include <Preferences.h>
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/netif.h>
#include "httpd.h"
#include <esp_wifi.h>
#include <esp_task_wdt.h>
#include <time.h>

extern bool wifiEnabled;

static bool radioOn = false, apOn = false, serverOn = false;
static volatile NetState state = NET_OFF;
static volatile NetFail fail = NETF_NONE;
static volatile uint8_t lastReason = 0, dropCount = 0; static volatile bool linked = false;      // linked — точка прийняла нас, чекаємо лише адресу
static char curSsid[33] = "", pendPass[65] = "";
static uint32_t connT = 0;
static bool saveOnSuccess = false;
// Автопідключення. Спершу — та сама точка, що й минулого разу: канал і адреса відомі, це ~1 с. Не вийшло — швидкий пошук (~1.7 с)
// і одразу до найсильнішої зі збережених, яку справді видно. Раніше збережені мережі перебирались наосліп: до 18 с на кожну
// і дедалі довші паузи — до телефонної точки доступу черга могла дійти за кілька хвилин.
static bool keepTrying = false, again = false, looking = false; static uint32_t retryAt = 0, retryGap = 0, lookT = 0, joinMs = 0; static uint8_t lookTry = 0, hunts = 0;
static uint8_t pendCh = 0, pendMac[6];                 // куди саме йти; канал 0 — драйвер шукає сам
struct LastAp { uint32_t id; uint8_t ch, mac[6]; };    // id — хеш назви мережі
static uint32_t hashOf(const char* t) { uint32_t h = 2166136261u; while (*t) h = (h ^ (uint8_t)*t++) * 16777619u; return h; }
static bool scanning = false;
static int scanPass = 0, scanRetries = 0;
static const int SCAN_PASSES = 2;
static const uint32_t SCAN_MS_PER_CH = 180;
static int scanCount = -1;
static uint32_t scanT = 0;
static NetAP aps[32];
static bool timeStarted = false;

// ── Радіо у фоні ─────────────────────────────────────────────────────────────
// Запуск драйвера Wi-Fi триває ~0.4 с, тож екран лише ставить завдання в чергу, а виконує їх по порядку
// окрема задача. Доки busy() — стан підключення не оцінюємо: драйвер ще показує старе.
static volatile bool held = false;
enum RadioOp : uint8_t { OP_MODE, OP_DISC, OP_BEGIN, OP_AP_ON, OP_AP_OFF, OP_SCAN, OP_LOOK, OP_SERVER };
static RadioOp ops[16]; static uint8_t opHead = 0, opTail = 0;
static bool opTask = false;
static portMUX_TYPE opMux = portMUX_INITIALIZER_UNLOCKED;
static bool busy() { portENTER_CRITICAL(&opMux); bool b = opTask || opHead != opTail; portEXIT_CRITICAL(&opMux); return b; }

static void applyMode() {
  wifi_mode_t m = held ? (apOn ? WIFI_AP_STA : WIFI_STA) : radioOn && apOn ? WIFI_AP_STA : radioOn ? WIFI_STA : apOn ? WIFI_AP : WIFI_OFF;
  bleCoexSync();                          // до зміни режиму: без енергозбереження веб швидший, але з Bluetooth потрібен MIN_MODEM
  if (!(m & WIFI_STA)) nowDrop();         // ESP-NOW живе на цьому ж інтерфейсі: спершу його
  if (WiFi.getMode() != m) WiFi.mode(m);
  // Без країни драйвер слухає канали 12–14 пасивно, по 1.3 с кожен: пошук тривав 5.6 с і не вкладався у свій час — бібліотека вважала його невдалим.
  // Тепер 1–13 однаково швидко; після підключення діють правила самого роутера (AUTO).
  if (m != WIFI_OFF) { wifi_country_t c = {"EU", 1, 13, 20, WIFI_COUNTRY_POLICY_AUTO}; esp_wifi_set_country(&c); }
}
static void nameSelf() { extern void mdnsPoll(uint32_t, uint32_t); mdnsPoll(state == NET_CONNECTED ? (uint32_t)WiFi.localIP() : 0, apOn ? (uint32_t)WiFi.softAPIP() : 0); }      // gameos.local — mdns.cpp
#if HAS_PSRAM
static void webTask(void*) { extern int webViewers(); for (;;) { if (state == NET_CONNECTED || apOn) { server.poll(webViewers() ? 3 : 12); nameSelf(); } else vTaskDelay(pdMS_TO_TICKS(100)); } }      // спить, доки хтось не звернеться
#endif
static bool serverMissing() { return !serverOn && (radioOn || apOn); }
static void ensureServer() {
  if (!serverOn && (radioOn || apOn)) {
    if (!server.begin(80)) return; serverOn = true;
#if HAS_PSRAM
    xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, nullptr, 0);
#endif
  }
}
// Бібліотека оголошує пошук невдалим через «час на канал × 20» і кидає його, хоча радіо ще слухає: поруч із Bluetooth чи під час з'єднання прохід
// довший — і список лишався порожнім. Тому, якщо пошук справді почався, чекаємо на справжній кінець.
static volatile bool scanGo = false; static volatile uint32_t scanGoT = 0;
static void airScan(uint32_t ms) { scanGo = false; const bool ok = WiFi.scanNetworks(true, false, false, ms) == WIFI_SCAN_RUNNING; scanGoT = millis(); scanGo = ok; }
static int airDone() { const int n = WiFi.scanComplete(); return n == WIFI_SCAN_FAILED && scanGo && millis() - scanGoT < 14000 ? WIFI_SCAN_RUNNING : n; }
static void runOp(RadioOp op) {
  switch (op) {
    case OP_MODE: applyMode(); break;
    case OP_DISC: if (WiFi.getMode() & WIFI_STA) WiFi.disconnect(false, false); break;
    case OP_BEGIN: {
      char ss[33], pw[65]; strlcpy(ss, curSsid, sizeof ss); strlcpy(pw, pendPass, sizeof pw);
      if (!(WiFi.getMode() & WIFI_STA)) applyMode(); WiFi.setAutoReconnect(false);       // повторами керуємо самі
      WiFi.disconnect(false, false); lastReason = 0; linked = false;
      WiFi.begin(ss, pw[0] ? pw : nullptr, pendCh, pendCh ? pendMac : nullptr); connT = millis(); break; }
    case OP_AP_ON: applyMode(); if (apOn) WiFi.softAP(vs.apSsid, strlen(vs.apPass) >= 8 ? vs.apPass : nullptr); break;
    case OP_AP_OFF: if (!apOn) { if (WiFi.getMode() & WIFI_AP) WiFi.softAPdisconnect(false); applyMode(); } break;
    case OP_SCAN: airScan(SCAN_MS_PER_CH); break;
    case OP_LOOK: WiFi.disconnect(false, false); airScan(120); break;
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
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) { lastReason = info.wifi_sta_disconnected.reason; dropCount++; linked = false; }
  if (ev == ARDUINO_EVENT_WIFI_STA_CONNECTED) linked = true;
  if (ev == ARDUINO_EVENT_WIFI_STA_GOT_IP) lastReason = 0;
}

static void zone(char* tz, size_t n) {

  int h = vs.tzHours;
  // POSIX TZ: знак навпаки; літній час — правило ЄС (остання неділя березня/жовтня)
  if (vs.dst) snprintf(tz, n, "STD%dDST,M3.5.0/3,M10.5.0/4", -h);
  else snprintf(tz, n, "STD%d", -h);
}
static void startTime() {
  if (timeStarted) return;
  char tz[48]; zone(tz, sizeof tz); configTzTime(tz, "pool.ntp.org", "time.google.com"); timeStarted = true;
}
void netSetClock(uint32_t t) {
#if !defined(GAMEOS_EMU)
  if (t > 1700000000) { const timeval tv = {(time_t)t, 0}; settimeofday(&tv, nullptr); }
  char tz[48]; zone(tz, sizeof tz); setenv("TZ", tz, 1); tzset();
#endif
}

static void radioSet(bool on);
static void connectTo(const char* ssid, const char* pass, uint8_t ch = 0, const uint8_t* mac = nullptr) {
  strlcpy(curSsid, ssid, sizeof curSsid); strlcpy(pendPass, pass ? pass : "", sizeof pendPass); pendCh = mac ? ch : 0; if (mac) memcpy(pendMac, mac, 6);
  saveOnSuccess = true; lastReason = 0; fail = NETF_NONE; again = false; state = NET_CONNECTING; connT = millis(); post(OP_BEGIN);
}
static void look() { looking = true; lookT = millis(); lookTry = 0; state = NET_CONNECTING; fail = NETF_NONE; hunts++; post(OP_LOOK); }
static void joinSaved() {                 // під'єднатись до збереженої мережі й не здаватися
  if (!vs.autoConnect || netSavedCount() <= 0) return;
  if (!radioOn) radioSet(true); keepTrying = true; retryGap = 0; retryAt = 0; hunts = 0; joinMs = millis();
  Preferences pr; LastAp l = {}; pr.begin("lastap", true); pr.getBytes("ap", &l, sizeof l); pr.end();
  SavedNet n; for (int i = 0; l.ch && netSavedGet(i, n); i++) if (hashOf(n.ssid) == l.id) { connectTo(n.ssid, n.pass, l.ch, l.mac); return; }
  look();
}
static uint32_t lookMs = 0;
static void lookDone(int n) {             // що видно → до кого йти
  int best = -1, score = -999; SavedNet sn, pick; for (int i = 0; i < n; i++) for (int k = 0; netSavedGet(k, sn); k++) if (WiFi.SSID(i) == sn.ssid) { const int v = WiFi.RSSI(i) + (k ? 0 : 12); if (v > score) { score = v; best = i; pick = sn; } }      // остання вдала — трохи попереду
  looking = false; lookMs = millis() - lookT; if (best >= 0) { uint8_t mac[6]; memcpy(mac, WiFi.BSSID(best), 6); const uint8_t ch = WiFi.channel(best); WiFi.scanDelete(); connectTo(pick.ssid, pick.pass, ch, mac); return; }
  WiFi.scanDelete(); state = NET_FAILED; fail = NETF_NO_AP; retryAt = 0;
}
static void joined() {                    // запам'ятати точку для швидкого старту; запасні DNS — телефонна точка доступу іноді не відповідає на запити імен
  LastAp l = {}, was = {}; l.id = hashOf(curSsid); l.ch = WiFi.channel(); if (const uint8_t* m = WiFi.BSSID()) memcpy(l.mac, m, 6);
  Preferences pr; pr.begin("lastap", false); pr.getBytes("ap", &was, sizeof was); if (memcmp(&l, &was, sizeof l)) pr.putBytes("ap", &l, sizeof l); pr.end();
  if (esp_netif_t* nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) { esp_netif_dns_info_t d = {}; d.ip.type = ESP_IPADDR_TYPE_V4; d.ip.u_addr.ip4.addr = (uint32_t)IPAddress(1, 1, 1, 1); esp_netif_set_dns_info(nif, ESP_NETIF_DNS_BACKUP, &d); d.ip.u_addr.ip4.addr = (uint32_t)IPAddress(8, 8, 8, 8); esp_netif_set_dns_info(nif, ESP_NETIF_DNS_FALLBACK, &d);
    // Мобільна мережа часто не пропускає повних пакетів (стандарт 3GPP радить 1358 байтів, а телефон дописує своє) — «інтернет є, а нічого не вантажиться». Просимо менші: на швидкості це не позначається
    if (netif* n = (netif*)esp_netif_get_netif_impl(nif)) n->mtu = 1320; }
}
void netBegin() {
  WiFi.persistent(false);                 // свої паролі тримаємо в NVS самі
  WiFi.onEvent(onWifiEvent);
  if (vs.apOnBoot) netApStart();
  joinSaved();
}

static void retryLoop() {
  if (held || !keepTrying || !radioOn || scanning || looking || state != NET_FAILED) return;
  if (!retryAt) { retryGap = bhState() == BH_CONNECTED ? 90000u : constrain(retryGap + 4000, 4000u, 25000u); retryAt = millis() + retryGap; return; }
  if ((int32_t)(millis() - retryAt) < 0) return;
  retryAt = 0; if (!netSavedCount()) { keepTrying = false; return; }
  look();
}

void netLoop() {
#if !HAS_PSRAM
  if (serverOn && !busy()) { server.poll(0); nameSelf(); }
#endif
  if (busy()) return;
  if (looking) {
    const int n = airDone(); const bool cut = !n && millis() - lookT < 1200;      // порожньо надто швидко — пошук обірвали, а не «мереж немає»
    if (n >= 0 && !cut) lookDone(n); else if (n != WIFI_SCAN_RUNNING && millis() - lookT > 900) { lookT = millis(); if (++lookTry < 3) post(OP_LOOK); else lookDone(0); } else if (millis() - lookT > 14000) lookDone(0);
    if (looking || busy()) return;
  }
  if (scanning) {
    int n = airDone(); if (!n && millis() - scanGoT < 1200) n = WIFI_SCAN_FAILED;      // обірваний пошук: повторити, список не стирати
    if (n >= 0) {
      // кожен прохід доповнює список: слабкі мережі, що не встигли відповісти в першому, з'являються в другому
      // Щойно бачені мережі з попереднього пошуку теж лишаються: інакше список щоразу коротшав і ріс наново
      const uint32_t now = millis(); int k = 0; for (int i = 0; i < max(0, scanCount); i++) if (now - aps[i].seen < 40000) { if (k != i) aps[k] = aps[i]; if (!scanPass) { SavedNet sn; aps[k].saved = netSavedFind(aps[k].ssid, sn); } k++; }
      for (int i = 0; i < n && k < 32; i++) {
        String s = WiFi.SSID(i);
        if (!s.length()) continue;                       // приховані мережі не показуємо
        bool dup = false;                                // одна назва — один рядок (найсильніший)
        for (int j = 0; j < k; j++) if (!strcmp(aps[j].ssid, s.c_str())) { dup = true; NetAP& o = aps[j]; if ((!scanPass && now != o.seen) || WiFi.RSSI(i) > o.rssi) { o.rssi = WiFi.RSSI(i); o.channel = WiFi.channel(i); memcpy(o.bssid, WiFi.BSSID(i), 6); } o.seen = now; }
        if (dup) continue;
        NetAP& a = aps[k++];
        strlcpy(a.ssid, s.c_str(), sizeof a.ssid);
        a.rssi = WiFi.RSSI(i); a.channel = WiFi.channel(i); a.enc = WiFi.encryptionType(i); a.seen = now;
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
      state = NET_CONNECTED; fail = NETF_NONE; keepTrying = true; retryGap = 0; retryAt = 0; if (joinMs) joinMs = millis() - joinMs;
      if (saveOnSuccess) netSavedPut(curSsid, pendPass);
      joined();
      for (int i = 0; i < max(0, scanCount); i++) if (!strcmp(aps[i].ssid, curSsid)) aps[i].saved = true;
      startTime();
    } else {
      // Одна невдача ще нічого не означає (слабкий сигнал, роутер зайнятий) — пробуємо вдруге, і лише тоді показуємо причину
      uint8_t r = lastReason;
      bool wrong = r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_MIC_FAILURE;
      NetFail f = r == WIFI_REASON_NO_AP_FOUND ? NETF_NO_AP : wrong ? NETF_WRONG_PASS : NETF_NONE;
      if (pendCh && (r || (!linked && el > 5000)) && el > 300) { pendCh = 0; if (keepTrying && !hunts) look(); else { again = true; lastReason = 0; post(OP_BEGIN); } }      // точка переїхала на інший канал або мовчить — шукаємо
      else if (f != NETF_NONE && !again && el > 1500) { again = true; lastReason = 0; post(OP_BEGIN); }
      else if ((f != NETF_NONE && again && el > 4000) || el > 18000) {
        fail = f == NETF_NONE ? NETF_TIMEOUT : f;
        state = NET_FAILED; retryAt = 0;
        post(OP_DISC);
      }
    }
  } else if (state == NET_CONNECTED && WiFi.status() != WL_CONNECTED) {
    // зв'язок пропав — одразу підключаємось знову
    state = NET_CONNECTING; connT = millis(); fail = NETF_NONE; saveOnSuccess = false; again = false; lastReason = 0; hunts = 0; joinMs = millis();
    post(OP_BEGIN);
  }
  retryLoop();
  static uint32_t srvT = 0;
  if (serverMissing() && millis() - srvT > 500) { srvT = millis(); post(OP_SERVER); }
}

static void radioSet(bool on) {
  if (on == radioOn) return;
  radioOn = on;
  if (!on) { post(OP_DISC); state = NET_OFF; scanning = looking = false; keepTrying = false; }
  else if (state == NET_OFF) state = NET_IDLE;
  modeChanged(); post(OP_MODE);
}
// Увімкнули Wi-Fi — одразу шукаємо збережену мережу, як при старті
void netSetRadio(bool on) { const bool was = radioOn; radioSet(on); if (on && !was) joinSaved(); }
bool netRadioOn() { return radioOn; }
void netHold(bool on) { if (held == on) return; held = on; post(OP_MODE); if (on) while (busy()) delay(5); }   // ESP-NOW потребує вже готового радіо

void netScanStart() {
  if (scanning) return; if (looking) { looking = false; state = NET_FAILED; retryAt = 0; }      // той самий пошук, лише з показом
  if (!radioOn) radioSet(true);
  // 180 мс на канал (роутери шлють «маячок» раз на ~100 мс) і два проходи — ~5 с, зате бачимо майже все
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
  looking = false; keepTrying = false; retryAt = 0; retryGap = 0; joinMs = millis(); hunts = 1; const uint8_t* mac = nullptr; uint8_t ch = 0;
  if (scanCount > 0 && millis() - scanT < 60000) for (int i = 0; i < scanCount; i++) if (!strcmp(aps[i].ssid, ssid)) { mac = aps[i].bssid; ch = aps[i].channel; break; }      // щойно бачили в списку — йдемо прямо туди
  connectTo(ssid, pass, ch, mac);
}

void netDisconnect() {
  post(OP_DISC);
  state = radioOn ? NET_IDLE : NET_OFF;
  fail = NETF_NONE; keepTrying = looking = false;
}
void netInfo(char* b, size_t n) {         // для діагностики: команда wifi
  static const char* const ST[] = {"off", "idle", "connecting", "connected", "failed"};
  snprintf(b, n, "%s%s, network '%s', saved %d, tries %u, reason %u, next try in %d s, joined in %u ms, look %u ms, channel %d, %d dBm", ST[state], looking ? " (looking around)" : "", curSsid, netSavedCount(), hunts, lastReason, retryAt ? (int)((int32_t)(retryAt - millis()) / 1000) : 0, state == NET_CONNECTED ? (unsigned)joinMs : 0, (unsigned)lookMs, (int)WiFi.channel(), netRssi());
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
