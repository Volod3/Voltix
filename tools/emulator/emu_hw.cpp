// GameOS — емулятор: звук, мережа та інтернет без заліза
#include "../../src/voltix.h"
#include "../../src/system/net.h"
#include "../../src/system/inet.h"
#include "../../src/system/httpd.h"
#include <deque>
#include <mutex>

// ═══════════════ Звук: черга нот з часом (браузер грає поточну ноту) ════════════
#if !defined(REAL_AUDIO)                       // SOUND=1: грає справжній рушій, див. emu_sound.cpp
struct Note { uint32_t start, end; uint16_t f; };
static std::deque<Note> notes; static std::mutex nm;
static uint8_t vol = 3; static AudioOut out = AUDIO_OUT_BUZZER; static uint16_t hold = 0;
static uint32_t queueEnd = 0;

void audioBegin() {}
void audioSetVolume(uint8_t v) { vol = v > 5 ? 5 : v; }
uint8_t audioVolume() { return vol; }
void audioSetOutput(AudioOut o) { out = o; }
AudioOut audioOutput() { return out; }
void audioSetPins(uint8_t, uint8_t) {}
void audioReclaimPins() {}
void audioPinsHold(bool) {}
void audioLend(uint8_t, bool) {} bool audioPinLent() { return false; }
static void push(uint16_t f, uint16_t ms) {
  std::lock_guard<std::mutex> l(nm);
  uint32_t now = millis();
  uint32_t s = queueEnd > now ? queueEnd : now;
  notes.push_back({s, s + ms, f}); queueEnd = s + ms;
  while (notes.size() > 200) notes.pop_front();
}
#if HAS_PSRAM
#define OTHER if (!audioMine) audioOther();
#else
#define OTHER
#endif
static volatile uint16_t asked = 0; uint16_t audioAsked() { return asked; }
void audioTone(uint16_t f, uint16_t ms, uint8_t) { if (vol && ms) { asked++; OTHER push(f, ms); } }
void audioRest(uint16_t ms) { if (ms) push(0, ms); }
static bool wavOn = false; static uint32_t wavT = 0;
void audioStop() { std::lock_guard<std::mutex> l(nm); notes.clear(); queueEnd = 0; hold = 0; wavOn = false; }
int audioQueued() { std::lock_guard<std::mutex> l(nm); uint32_t now = millis(); int n = 0; for (auto& x : notes) if (x.end > now) n++; return n; }
bool audioWavPlaying(); bool audioBusy() { return audioQueued() > 0 || audioWavPlaying(); }
void audioHold(uint16_t f, bool) { if (f && vol) { OTHER } hold = vol ? f : 0; }
uint16_t audioCurrentFreq() {
  std::lock_guard<std::mutex> l(nm);
  uint32_t now = millis();
  while (!notes.empty() && notes.front().end <= now) notes.pop_front();
  if (!notes.empty() && notes.front().start <= now) return notes.front().f;
  return hold;
}
uint8_t audioLevel() { return audioCurrentFreq() ? 150 : 0; }
bool audioPlayWav(const char*) { OTHER wavOn = true; wavT = millis(); return true; }
bool audioPlayWavAt(const char*, uint32_t startMs, uint32_t) { OTHER wavOn = true; wavT = millis() - startMs; return true; }
bool audioWavPlaying() { if (wavOn && millis() - wavT > 30000) wavOn = false; return wavOn; }
uint32_t audioWavPosMs() { return wavOn ? millis() - wavT : 0; }
uint32_t audioWavLenMs() { return 30000; }
void audioWavStop() { wavOn = false; }
bool emuEar = false; bool audioEar() { return emuEar; } bool audioWavOk() { return out != AUDIO_OUT_BUZZER || emuEar; } void audioEarSet(bool) {} void audioEarLag(int) {} void audioEarStart(uint32_t&, uint32_t&) {} size_t audioEarTake(uint32_t&, uint32_t&, uint8_t*) { return 0; } void audioChip(uint8_t) {}
#endif

// ═══════════════ Мережа: кілька «сусідських» мереж ═════════════════════════════
static bool radio = false, ap = false, scanning = false;
static int scanCount = -1; static uint32_t scanT, connT;
static NetState st = NET_OFF; static NetFail fl = NETF_NONE;
static char ssid[33] = "", pass[65] = "";
static NetAP aps[] = {
  {"Kyivstar_5G_Home", -48, 6, 3, {0xA4, 0x2B, 0xB0, 0x11, 0x22, 0x33}, false},
  {"TP-Link_7C1A", -61, 1, 3, {0x50, 0xC7, 0xBF, 0x7C, 0x1A, 0x02}, false},
  {"Volia Free WiFi", -70, 11, 0, {0x00, 0x1D, 0x7E, 0x55, 0x10, 0x9F}, false},
  {"Дім_Олени", -79, 4, 4, {0xC8, 0x3A, 0x35, 0x01, 0x02, 0x03}, false},
  {"ASUS_RT-AX55_Office_Floor2", -84, 9, 3, {0x04, 0xD4, 0xC4, 0xAA, 0xBB, 0xCC}, false},
};
extern bool wifiEnabled;
void netBegin() {
  if (vs.apOnBoot) netApStart();
  SavedNet n; if (vs.autoConnect && netSavedGet(0, n)) netConnect(n.ssid, n.pass);
}
void netLoop() {
  static const char* port = getenv("EMU_PORT"); if (port) { static bool on = server.begin(atoi(port)); if (on) server.poll(0); }      // справжнє веб-меню: EMU_PORT=8080, далі tools/emulator/webrun.py
  if (scanning && millis() - scanT > 1600) {
    scanning = false; scanCount = 5;
    SavedNet n; for (auto& a : aps) a.saved = netSavedFind(a.ssid, n);
  }
  if (st == NET_CONNECTING && millis() - connT > 1800) {
    // пароль «wrong» або мережа «Дім_Олени» без пароля — помилка (щоб перевірити екрани невдачі)
    if (!strcmp(pass, "wrong")) { st = NET_FAILED; fl = NETF_WRONG_PASS; }
    else { st = NET_CONNECTED; netSavedPut(ssid, pass); }
  }
  wifiEnabled = radio || ap;
}
void netSetRadio(bool on) { radio = on; if (!on) st = NET_OFF; else if (st == NET_OFF) st = NET_IDLE; }
bool netRadioOn() { return radio; }
void netScanStart() { radio = true; scanning = true; scanT = millis(); if (st == NET_OFF) st = NET_IDLE; }
bool netScanning() { return scanning; }
int netScanCount() { return scanCount; }
const NetAP* netScanResult(int i) { return (i >= 0 && i < scanCount) ? &aps[i] : nullptr; }
uint32_t netScanAgeMs() { return scanCount < 0 ? 0xFFFFFFFF : millis() - scanT; }
void netConnect(const char* s, const char* p) {
  radio = true; strlcpy(ssid, s, sizeof ssid);
  SavedNet n; if (!p && netSavedFind(s, n)) p = n.pass;
  strlcpy(pass, p ? p : "", sizeof pass);
  st = NET_CONNECTING; connT = millis(); fl = NETF_NONE;
}
void netDisconnect() { st = radio ? NET_IDLE : NET_OFF; }
NetState netState() { return st; }
NetFail netFail() { return fl; }
const char* netFailText() { return fl == NETF_WRONG_PASS ? "Wrong password" : fl == NETF_NO_AP ? "Network not found" : "No response"; }
const char* netSsid() { return ssid; }
String netIp() { return st == NET_CONNECTED ? String("192.168.1.37") : String(""); }
int netRssi() { return -52; }
uint32_t netConnectStartedMs() { return connT; }
void netApStart() { ap = true; }
void netApStop() { ap = false; }
bool netApOn() { return ap; }
String netApIp() { return ap ? String("192.168.4.1") : String(""); }
int netApClients() { return ap ? 1 : 0; }
bool netWebReady() { return st == NET_CONNECTED || ap; }
String netWebUrl() { return st == NET_CONNECTED ? String("http://192.168.1.37") : String("http://192.168.4.1"); }
void netSetClock(uint32_t) {}
bool netTimeValid() { return st == NET_CONNECTED; }
const char* netEncName(uint8_t e) { static const char* n[] = {"Open", "WEP", "WPA", "WPA2", "WPA/WPA2", "WPA2-Ent", "WPA3", "WPA2/WPA3"}; return e < 8 ? n[e] : "?"; }

// ═══════════════ Інтернет: правдоподібні дані із затримкою ═════════════════════
WeatherData inetWeather; RatesData inetRates; IpData inetIp; PingData inetPing; NetTest inetTest;
static InetStatus ist[IJ_COUNT]; static uint32_t reqT[IJ_COUNT];
static void fill(InetJob j) {
  if (j == IJ_WEATHER) {
    WeatherData w; strcpy(w.city, vs.city[0] ? vs.city : "Київ"); w.temp = -3.4f; w.feels = -8; w.hum = 86; w.code = 71; w.wind = 4.2f; w.pressure = 1016;
    for (int i = 0; i < 24; i++) { w.hourly[i] = (int8_t)(-3 - 4 * sinf((i + 3) / 24.0f * 6.283f)); w.hourlyCode[i] = i < 6 ? 71 : i < 14 ? 3 : 2; }
    w.hourNow = 21;
    const char* wd[7] = {"Tod", "Wed", "Thu", "Fri", "Sat", "Sun", "Mon"};
    int8_t mx[7] = {-1, 0, 2, 4, 1, -2, -5}, mn[7] = {-6, -5, -3, 0, -4, -8, -11}, cd[7] = {71, 3, 61, 2, 0, 73, 0};
    for (int i = 0; i < 7; i++) { strcpy(w.days[i].wd, wd[i]); w.days[i].tmax = mx[i]; w.days[i].tmin = mn[i]; w.days[i].code = cd[i]; w.days[i].pop = i * 13 % 90; }
    w.nDays = 7; w.valid = true; w.fetchedAt = millis(); inetWeather = w;
  } else if (j == IJ_RATES) {
    RatesData r; strcpy(r.date, "01.12.2026");
    const char* cc[6] = {"USD", "EUR", "PLN", "GBP", "CHF", "CZK"}; const char* nmz[6] = {"US dollar", "Euro", "Polish zloty", "British pound", "Swiss franc", "Czech koruna"};
    float v[6] = {41.27f, 47.83f, 11.29f, 55.61f, 51.02f, 1.94f};
    for (int i = 0; i < 6; i++) { strcpy(r.r[i].cc, cc[i]); strcpy(r.r[i].name, nmz[i]); r.r[i].rate = v[i]; } r.n = 6; r.valid = true; inetRates = r;
  } else if (j == IJ_IPINFO) {
    strcpy(inetIp.ip, "93.175.201.44"); strcpy(inetIp.isp, "Kyivstar GSM"); strcpy(inetIp.city, "Kyiv"); strcpy(inetIp.country, "Ukraine"); strcpy(inetIp.tz, "Europe/Kyiv"); inetIp.valid = true;
  } else {
    PingData p; int ms[5] = {38, 41, 120, 35, 44}; for (int i = 0; i < 5; i++) p.ms[p.n++] = ms[i]; p.avg = 55; p.valid = true; inetPing = p;
  }
}
const char* inetDoing(InetJob j, uint32_t& ms) { ms = millis() - reqT[j]; return "Making a secure link"; }
void inetBegin() {} uint32_t inetAgeMin(InetJob) { return 0; }
void inetRequest(InetJob j) { ist[j] = IS_BUSY; reqT[j] = millis(); }
volatile uint32_t inetGot = 0, inetSize = 0; volatile bool inetAbort = false;
static int emuNetErr = 0; extern "C" void emuNetError(int code) { emuNetErr = code; }      // перевірка: усі запити зриваються з цим кодом
volatile uint32_t inetSaved = 0; static std::string saveTo; void inetSaveTo(const char* p, bool (*)(const char*, size_t)) { saveTo = p; inetSaved = 0; }
void netInfo(char* b, size_t n) { snprintf(b, n, "emulator"); }
static std::string webUrl, toFile;
InetStatus inetStatus(InetJob j) {
  if (j == IJ_TEST && ist[j] == IS_BUSY) {                   // кроки по 0,5 с; з помилкою — зрив на третьому
    static const int V[5] = {-52, 24, 63, 840, 910}; const int k = (millis() - reqT[j]) / 500; NetTest& t = inetTest; t.done = false; t.code = 0;
    for (int i = 0; i < 5; i++) { t.st[i] = i < k ? NT_OK : i == k ? NT_RUN : NT_WAIT; t.val[i] = i <= k ? V[i] : 0; }
    if (emuNetErr && k >= 3) { t.st[2] = NT_FAIL; t.st[3] = NT_WAIT; t.code = emuNetErr; } if (k >= 5 || t.code) { t.done = true; ist[j] = IS_OK; } return ist[j];
  }
  if (j == IJ_SHOP && ist[j] == IS_BUSY) { const uint32_t all = inetSize; inetGot = min<uint32_t>(all, (millis() - reqT[j]) * all / 900); }      // «завантаження» триває 0,9 с і росте
  if (ist[j] == IS_BUSY && millis() - reqT[j] > 900) {
    if (netState() != NET_CONNECTED || emuNetErr) { ist[j] = IS_ERROR; return ist[j]; }
    if (j == IJ_SHOP && saveTo.size()) { const size_t sl = saveTo.rfind('/'); if (sl && sl != std::string::npos) LittleFS.mkdir(saveTo.substr(0, sl).c_str()); File f = LittleFS.open(saveTo.c_str(), "w"); const char* b = inetBody(j); if (f) { f.write((const uint8_t*)b, strlen(b)); f.close(); } inetSaved = strlen(b); saveTo.clear(); fsInvalidate(); }
    if (j == IJ_WEB && toFile.size()) { const size_t k = webUrl.find("/main/"); std::string f = k == std::string::npos ? "" : webUrl.substr(k + 6); for (size_t i; (i = f.find("%20")) != std::string::npos;) f.replace(i, 3, " "); FILE* q = fopen(("../../" + f).c_str(), "rb"); std::string b; if (q) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, q)) > 0) b.append(t, n); fclose(q); }
      File o = LittleFS.open(toFile.c_str(), "w"); if (o) { o.write((const uint8_t*)b.data(), b.size()); o.close(); } toFile.clear(); ist[j] = q ? IS_OK : IS_ERROR; return ist[j]; }
    fill(j); ist[j] = IS_OK;
  }
  return ist[j];
}
void inetFree(InetJob) {} void inetToFile(const char* p) { toFile = p; }
String urlEncode(const char* s) { return String(s); }
bool inetFetch(const char* u, InetJob j, const char*, size_t, const char*) { if (j != IJ_APP) webUrl = u; if (j == IJ_SHOP) { inetGot = 0; inetSize = 30000; } inetRequest(j); return true; }
#if defined(BOARD_ULTRA)
extern "C" int busWrite(int, uint8_t, const uint8_t*, size_t, const uint8_t*, size_t) { return 0; }      // своя шина I2C (i2cbus.c): в емуляторі заліза немає
#endif
bool inetStore() { inetGot = inetSize = 1; inetRequest(IJ_SHOP); reqT[IJ_SHOP] = millis() - 700; return true; }
const char* inetBody(InetJob j) {
  if (j == IJ_APP) return "{\"demo\": 1}";
  if (j == IJ_SHOP) {
    static std::string b; if (webUrl.find("arduboy.txt") == std::string::npos) return ":100000000C9434000C9446000C9446000C9446006A\n:100010000C9446000C9446000C9446000C94460048\n:100020000C9446000C9446000C9446000C94460038\n:00000001FF\n";
    if (b.empty()) if (FILE* f = fopen("../../docs/arduboy.txt", "rb")) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, f)) > 0) b.append(t, n); fclose(f); } return b.c_str();
  }
  if (const size_t k = webUrl.find("/main/games/"); k != std::string::npos) { static std::string b; b.clear(); std::string f = webUrl.substr(k + 12); for (size_t i; (i = f.find("%20")) != std::string::npos;) f.replace(i, 3, " "); if (FILE* q = fopen(("../../games/" + f).c_str(), "rb")) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, q)) > 0) b.append(t, n); fclose(q); } return b.c_str(); }
  if (webUrl.find("wikipedia") != std::string::npos) return "{\"query\":{\"pages\":[{\"title\":\"Космос\",\"extract\":\"Ко́смос (дав.-гр. κόσμος — «упорядкованість») — відносно порожні ділянки Всесвіту, які лежать поза межами атмосфер небесних тіл.\\nУ космосі надзвичайно низька щільність речовини, переважно водню.\"}]}}";
  if (webUrl.find("mymemory") != std::string::npos) return "{\"responseData\":{\"translatedText\":\"\\u0414\\u043e\\u0431\\u0440\\u043e\\u0433\\u043e \\u0440\\u0430\\u043d\\u043a\\u0443, \\u0434\\u0440\\u0443\\u0436\\u0435!\"}}";
  if (webUrl.find("coingecko") != std::string::npos) return "{\"bitcoin\":{\"usd\":47980,\"usd_24h_change\":-1.82},\"ethereum\":{\"usd\":1537.7,\"usd_24h_change\":2.16},\"the-open-network\":{\"usd\":0.674201,\"usd_24h_change\":-4.98},\"solana\":{\"usd\":59.12,\"usd_24h_change\":-1.38},\"dogecoin\":{\"usd\":0.04590739,\"usd_24h_change\":0.4},\"monero\":{\"usd\":394.85,\"usd_24h_change\":0.9}}";
  return "{\"latitude\":3.6,\"longitude\":86.37,\"altitude\":412.55,\"velocity\":27602.7,\"visibility\":\"daylight\"}";
}
size_t inetBodyLen(InetJob j) { return strlen(inetBody(j)); }
const char* inetError(InetJob) { static char b[40]; return netState() != NET_CONNECTED ? "Wi-Fi is not connected" : netWhy(emuNetErr, b, sizeof b); }
