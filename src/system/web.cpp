// Voltix — веб-меню: сторінка і API
// ──────────────────────────────────────────────────────────────────────────────
// Сторінка — web/index.html, стиснута в src/system/web_page.h скриптом tools/build_web.py
// (запускається автоматично перед кожною збіркою). Відкривається за адресою з вкладки
// Wi-Fi або http://gameos.local.
#include "../voltix.h"
#include "clip.h"
#include "net.h"
#include "disks.h"
#include "ir.h"
#include "web_page.h"
#include "ai.h"
#include "httpd.h"
#include "downloads.h"
#include "pics.h"
#include "inet.h"
#include "board.h"
#include <memory>
#if defined(GAMEOS_EMU)                                       // у прошивці для ПК рядки Arduino — підробка, і JSON треба про них сказати
#undef ARDUINOJSON_ENABLE_ARDUINO_STRING
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 1
#endif
#include <ArduinoJson.h>
#include "savers.h"

extern bool invertColors, builtinLedEnabled;
extern uint8_t ssTimeoutSec;
extern int ledColorIndex;
extern const char* ledColorNames[];
extern const int ledColorCount;
extern int webLedMode;
extern uint32_t webLedColor;
void saveSettings();
void setInvert(bool on);
bool batteryCharging();
void sysWake();

#if HAS_PSRAM && !defined(GAMEOS_EMU)
static void uiWant(bool w) { uiWanted = w; }
#else
static void uiWant(bool) {}
#endif
// Обробник лише готує відповідь; у мережу вона йде вже після того, як інтерфейс відпущено, —
// повільний телефон не зупиняє екран.
static String resp; static int respCode = 0;
#if defined(GAMEOS_EMU)
static void sendJson(JsonDocument& d, int code = 200) { std::string t; serializeJson(d, t); resp = String(t); respCode = code; }
#else
static void sendJson(JsonDocument& d, int code = 200) { resp = ""; serializeJson(d, resp); respCode = code; }
#endif
static DeserializationError readJson(JsonDocument& d) { const String b = server.arg("plain"); return deserializeJson(d, b.c_str(), b.length()); }
static void ok() { resp = "{\"ok\":true}"; respCode = 200; }
static void fail(const char* why, int code = 400) {
  JsonDocument d; d["error"] = why; sendJson(d, code);
}
static void flushResp() {
  if (!respCode) return;
  int c = respCode; respCode = 0;
  server.sendHeader("Cache-Control", "no-store");
  server.send(c, "application/json", resp);
  resp = String();
}
template <void (*H)()> static void ui() {                 // дія, що торкається екрана чи налаштувань
  uiWant(true); bool got = uiLock(4000); uiWant(false);
  if (got) { H(); uiUnlock(); } else fail("приставка зайнята, спробуй ще раз", 503);
  flushResp();
}
template <void (*H)()> static void io() { H(); flushResp(); }   // файли: можуть тривати довго, екран не чіпають

static bool safePath(const String& p) { return p.startsWith("/") && p.indexOf("..") < 0; }

// ── набір тексту з телефона: сторінка /kb із QR-коду — та сама головна, вона сама відкриє потрібне ──────────
static void hKbGet() { JsonDocument d; kbRemoteSeen(); d["open"] = kbIsActive(); d["title"] = kbTitle(); d["text"] = kbText(); sendJson(d); }
static void hClipGet() { JsonDocument d; d["text"] = clipText(); JsonArray a = d["old"].to<JsonArray>(); char b[64]; for (int i = 1, n = clipCount(); i < n; i++) if (clipPeek(i, b, sizeof b)) a.add(b); sendJson(d); }
static void hClipSet() { if (server.hasArg("pick")) clipPick(server.arg("pick").toInt()); else { const String t = server.arg("plain"); if (t.length()) clipSetText(t.c_str()); else clipForget(); } uiToast("Text from phone\nis copied", ICON_CHECK, 1600); ok(); }
static void hKbSet() { kbRemoteSeen(); sysWake(); if (!kbIsActive()) return fail("на приставці немає поля вводу", 409); kbRemoteSet(server.arg("plain").c_str(), server.hasArg("done")); ok(); }

// ── сторінка ─────────────────────────────────────────────────────────────────
static void hRoot() {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", "no-cache");
  server.sendMem(200, "text/html", WEB_PAGE_GZ, WEB_PAGE_GZ_LEN);
}

#if HAS_PSRAM
const char* musicNow(uint32_t* pos, uint32_t* len, bool* playing); bool musicStart(const char* p); void musicCmd(char c); bool viewerIsMusic(const char* p);
#endif
// ── стан ─────────────────────────────────────────────────────────────────────
static void hStatus() {
  JsonDocument d;
  d["name"] = VOLTIX_NAME; d["version"] = VOLTIX_VERSION;
  d["battery"] = getBatteryPercent(); d["voltage"] = serialized(String(readBattery(), 2));
  d["charging"] = batteryCharging();
  d["heap"] = ESP.getFreeHeap(); d["heapTotal"] = ESP.getHeapSize();
  d["uptime"] = millis() / 1000; d["fps"] = u8g2.fps();
  d["temp"] = serialized(String(temperatureRead(), 0));
  d["arduboy"] = (bool)HAS_ARDUBOY; d["fsUsed"] = fsUsedCached(); d["fsTotal"] = fsTotalCached();
  d["mode"] = (int)currentMode;
  JsonObject w = d["wifi"].to<JsonObject>();
  w["radio"] = netRadioOn(); w["state"] = (int)netState(); w["ssid"] = netSsid();
  w["ip"] = netIp(); w["rssi"] = netRssi(); w["ap"] = netApOn(); w["apIp"] = netApIp();
  w["apSsid"] = vs.apSsid; w["clients"] = netApClients();
  if (netTimeValid()) { time_t t = time(nullptr); d["time"] = (uint32_t)t; }
#if HAS_PSRAM
  uint32_t pos, len; bool play; if (const char* t = musicNow(&pos, &len, &play)) { JsonObject m = d["music"].to<JsonObject>(); m["name"] = String(t); m["play"] = play; m["pos"] = pos; m["len"] = len; }
#endif
  sendJson(d);
}

// ── екран і кнопки ───────────────────────────────────────────────────────────
static uint8_t scr[1028];                                     // 1024 байти кадру (сторінки SH1106 по 128 байтів) + 4 байти номера кадру
static void hScreen() {                                       // одним знімком — для скриптів; сторінка дивиться живе з'єднання нижче
  memcpy(scr, u8g2.lastFrame(), 1024); uint32_t s = u8g2.frameSeq(); memcpy(scr + 1024, &s, 4); server.sendHeader("Cache-Control", "no-store"); server.sendMem(200, "application/octet-stream", scr, sizeof scr);
}
static uint8_t keyPin(const char* k) { static const struct { const char* n; uint8_t pin; } K[] = {{"up", BTN_UP}, {"down", BTN_DOWN}, {"left", BTN_LEFT}, {"right", BTN_RIGHT}, {"a", BTN_A}, {"b", BTN_B}}; for (auto& x : K) if (!strcmp(x.n, k)) return x.pin; return 255; }

// Живе з'єднання /ws. До браузера — лише ті смужки екрана, що змінились: байт-маска і по 128 байтів на кожну.
// Від браузера — кнопки: «+up» натиснули, «-up» відпустили. Зв'язок зник — усе, що він тримав, відпускається.
struct Viewer { uint8_t last[1024]; bool first; uint8_t held; uint32_t seq, t; };
static Viewer* vw[16];
static void wsOpen(int id) { if (id < 0 || id >= 16) return; if (!vw[id]) vw[id] = (Viewer*)bigCalloc(sizeof(Viewer)); if (vw[id]) { memset(vw[id], 0, sizeof(Viewer)); vw[id]->first = true; } }
static const char* const WKEYS[6] = {"up", "down", "left", "right", "a", "b"};
static void wsKey(Viewer& v, int k, bool down) { uiWant(true); const bool got = uiLock(400); uiWant(false); if (down) { sysWake(); v.held |= 1 << k; } else v.held &= ~(1 << k); keyRemote(keyPin(WKEYS[k]), down); if (got) uiUnlock(); }
static void wsMsg(int id, char* m, size_t n) { if (id < 0 || id >= 16 || !vw[id] || n < 2) return; for (int k = 0; k < 6; k++) if (!strcmp(m + 1, WKEYS[k])) wsKey(*vw[id], k, *m == '+'); }
static void wsBye(int id) { if (id < 0 || id >= 16 || !vw[id]) return; for (int k = 0; k < 6; k++) if (vw[id]->held >> k & 1) wsKey(*vw[id], k, false); free(vw[id]); vw[id] = nullptr; }
static void wsIdle(int id) {
  Viewer* v = id >= 0 && id < 16 ? vw[id] : nullptr; if (!v) return; const uint32_t s = u8g2.frameSeq(), now = millis(); if (!v->first && (s == v->seq || now - v->t < 24)) return;      // до 40 кадрів за секунду
  static uint8_t* f = nullptr; if (!f && !(f = (uint8_t*)malloc(2049))) return; uint8_t* const out = f + 1024; memcpy(f, u8g2.lastFrame(), 1024); v->seq = s; v->t = now; size_t n = 1; out[0] = 0;
  for (int p = 0; p < 8; p++) if (v->first || memcmp(f + p * 128, v->last + p * 128, 128)) { out[0] |= 1 << p; memcpy(out + n, f + p * 128, 128); n += 128; }
  if (n > 1 && server.socketSend(id, out, n)) { memcpy(v->last, f, 1024); v->first = false; }
}

static void hKey() {
  String k = server.arg("k"), a = server.arg("a"); const uint8_t pin = keyPin(k.c_str());
  if (pin == 255) return fail("невідома кнопка");
  sysWake();
  if (a == "down") keyRemote(pin, true);
  else if (a == "up") keyRemote(pin, false);
  else keyRemote(pin, true, 90);   // коротке натискання
  ok();
}

bool webBusy() { if (server.lastMs && millis() - server.lastMs < 15000) return true; for (Viewer* v : vw) if (v) return true; return false; }      // сторінку відкрито: радіо й процесор на повну
static void hMessage() {
  String t = server.arg("text");
  if (!t.length()) return fail("порожньо");
  audioEvent(SND_NOTIFY);
  uiNotify(t.c_str(), ICON_WEB, 0x00C0FF, nullptr, 4000);
  ok();
}

// ── файли ────────────────────────────────────────────────────────────────────
static void hList() {
  String p = server.hasArg("path") ? server.arg("path") : "/";
  if (!safePath(p)) return fail("такий шлях не підійде");
  File dir = LittleFS.open(p);
  if (!dir || !dir.isDirectory()) return fail("такої теки немає", 404);
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    JsonObject o = a.add<JsonObject>();
    const char* n = f.name(); const char* s = strrchr(n, '/');
    o["name"] = s ? s + 1 : n; o["dir"] = f.isDirectory(); o["size"] = f.size();
  }
  sendJson(d);
}

static void hGet() {
  String p = server.arg("path");
  if (!safePath(p) || !LittleFS.exists(p)) return fail("файлу немає", 404);
  File f = LittleFS.open(p, "r");
  String type = "application/octet-stream";
  if (p.endsWith(".txt") || p.endsWith(".ir") || p.endsWith(".thm") || p.endsWith(".rtttl") || p.endsWith(".md")) type = "text/plain; charset=utf-8";
  if (p.endsWith(".wav")) type = "audio/wav"; if (p.endsWith(".jpg")) type = "image/jpeg"; if (p.endsWith(".bmp")) type = "image/bmp"; if (p.endsWith(".png")) type = "image/png";
  if (server.hasArg("dl")) { server.sendHeader("Content-Disposition", "attachment; filename*=UTF-8''" + urlEncode(p.substring(p.lastIndexOf('/') + 1).c_str())); server.sendHeader("X-Content-Type-Options", "nosniff"); }
  server.sendHeader("Cache-Control", "no-store"); server.sendFile(f, type.c_str());
}

// Файл приходить тілом запиту: ?path=/тека&name=назва. Стара версія зникає лише тоді, коли нова записалась уся
static String upWhere(size_t size) {
  String dir = server.arg("path"), name = server.arg("name"); if (!dir.endsWith("/")) dir += "/"; name.replace("/", "_"); name.replace("\\", "_"); const String full = dir + name;
  if (!name.length() || name.length() >= FS_NAME || full.length() >= FS_PATH || !safePath(full)) { fail("така назва не підійде"); flushResp(); return String(); }
  if (diskFreeFor(dir.c_str()) < size + 8192) { fail("не вистачає місця", 507); flushResp(); return String(); }
  for (int i = 1; i < (int)dir.length(); i++) if (dir[i] == '/') LittleFS.mkdir(dir.substring(0, i).c_str());      // теки на шляху
  return full;
}
static void upDone(bool good) { if (good) { if (uiLock(1000)) { uiToast("File received", ICON_FOLDER); uiUnlock(); } ok(); } else fail("не записалось: місце скінчилось?", 507); flushResp(); }

static void hDelete() {
  String p = server.arg("path");
  if (!safePath(p) || p == "/") return fail("такий шлях не підійде");
  File f = LittleFS.open(p);
  bool dir = f && f.isDirectory(); f.close();
  bool r = dir ? LittleFS.rmdir(p.c_str()) : LittleFS.remove(p.c_str()); fsInvalidate();
  r ? ok() : fail(dir ? "спершу спорожни теку" : "не видаляється");
}
static void hRename() {
  String a = server.arg("from"), b = server.arg("to");
  if (!safePath(a) || !safePath(b)) return fail("такий шлях не підійде");
  fileMove(a.c_str(), b.c_str()) ? ok() : fail("не перейменовується: назва зайнята?"); fsInvalidate();
}
static void hMkdir() {
  String p = server.arg("path");
  if (!safePath(p)) return fail("такий шлях не підійде");
  LittleFS.mkdir(p.c_str()) ? ok() : fail("тека не створилась"); fsInvalidate();
}

// ── Wi-Fi ────────────────────────────────────────────────────────────────────
static void hScan() {
  if (server.hasArg("start") || netScanCount() < 0) netScanStart();
  JsonDocument d;
  d["scanning"] = netScanning();
  JsonArray a = d["nets"].to<JsonArray>();
  for (int i = 0; i < netScanCount(); i++) {
    const NetAP* n = netScanResult(i);
    JsonObject o = a.add<JsonObject>();
    o["ssid"] = n->ssid; o["rssi"] = n->rssi; o["ch"] = n->channel; o["enc"] = netEncName(n->enc);
    o["open"] = n->enc == 0; o["saved"] = n->saved;
  }
  sendJson(d);
}
static void hConnect() {
  String s = server.arg("ssid"), p = server.arg("pass");
  if (!s.length()) return fail("немає назви мережі");
  netConnect(s.c_str(), server.hasArg("pass") ? p.c_str() : nullptr);
  ok();
}
static void hDisconnect() { netDisconnect(); ok(); }
static void hAp() { if (server.arg("on") == "1") netApStart(); else netApStop(); ok(); }
static void hRadio() { netSetRadio(server.arg("on") == "1"); ok(); }
static void hSaved() {
  JsonDocument d; JsonArray a = d.to<JsonArray>();
  SavedNet n; for (int i = 0; netSavedGet(i, n); i++) a.add(n.ssid);
  sendJson(d);
}
static void hForget() { netSavedForget(server.arg("ssid").c_str()); ok(); }

// ── налаштування ─────────────────────────────────────────────────────────────
// Налаштування VoltixSettings, які веб-меню читає й пише напряму (решта — нижче вручну)
struct WebSet { const char* key; uint8_t kind; void* ptr; int lo, hi; };   // kind: 0 bool, 1 uint8, 2 int8
static const WebSet WSETS[] = {
  {"listAnim", 0, &vs.listAnim, 0, 1}, {"cursorStyle", 1, &vs.cursorStyle, 0, 1}, {"transStyle", 1, &vs.transStyle, 0, 2},
  {"ssStyle", 1, &vs.ssStyle, 0, SV_ALL}, {"batPercent", 0, &vs.batPercent, 0, 1}, {"menuStars", 0, &vs.menuStars, 0, 1},
  {"showClock", 0, &vs.showClock, 0, 1}, {"bootLogo", 0, &vs.bootLogo, 0, 1}, {"toastTime", 1, &vs.toastTime, 0, 2},
  {"startScreen", 1, &vs.startScreen, 0, 2}, {"keyClick", 0, &vs.keyClick, 0, 1}, {"gameSpeed", 1, &vs.gameSpeed, 0, 2},
  {"gameSound", 0, &vs.gameSound, 0, 1}, {"gameLed", 0, &vs.gameLed, 0, 1}, {"clock24", 0, &vs.clock24, 0, 1},
  {"lowBatWarn", 0, &vs.lowBatWarn, 0, 1}, {"aiBot", 1, &vs.aiBot, 0, 10}, {"aiStyle", 1, &vs.aiStyle, 0, 2}, {"kbdHints", 0, &vs.kbdHints, 0, 1}, {"padMode", 1, &vs.padMode, 0, 1}, {"abLogo", 0, &vs.abLogo, 0, 1}, {"ledCalm", 1, &vs.ledCalm, 0, 1}, {"ssDark", 1, &vs.ssDark, 0, 3}, {"abView", 1, &vs.abView, 0, 1}, {"usbHost", 0, &vs.usbHost, 0, 1},
  {"panelTile", 1, &vs.panelTile, 0, 4}, {"powerSave", 1, &vs.powerSave, 0, 2}, {"autoOff", 1, &vs.autoOff, 0, 4}, {"hogWarn", 0, &vs.hogWarn, 0, 1},
};

static void hGetSettings() {
  JsonDocument d;
  d["brightness"] = displayBrightness; d["invert"] = invertColors;
  d["volume"] = buzVol; d["audioOut"] = vs.audioOut; d["theme"] = vs.theme; d["bootSound"] = vs.bootSound;
  d["led"] = ledEnabled; d["ledBrightness"] = ledBrightness; d["ledEffect"] = vs.ledFixed ? ledColorIndex : -1; d["d2"] = builtinLedEnabled;
  d["fpsCap"] = vs.fpsCap; d["showFps"] = vs.showFps; d["animSpeed"] = vs.animSpeed; d["dispSpeed"] = vs.dispSpeed;
  d["sleep"] = ssTimeoutSec; d["keyRepeat"] = vs.keyRepeat; d["vibration"] = vibrationEnabled;
  d["apSsid"] = vs.apSsid; d["apPassSet"] = strlen(vs.apPass) > 0; d["apOnBoot"] = vs.apOnBoot; d["autoConnect"] = vs.autoConnect;
  d["city"] = vs.city; d["tz"] = vs.tzHours; d["dst"] = vs.dst; d["irFilter"] = vs.irRxFilter;
  for (const WebSet& w : WSETS) { if (w.kind == 0) d[w.key] = *(bool*)w.ptr; else if (w.kind == 1) d[w.key] = *(uint8_t*)w.ptr; else d[w.key] = *(int8_t*)w.ptr; }
  d["aiModel"] = vs.aiModel; d["aiProvider"] = vs.aiProvider;
  JsonArray bots = d["aiBots"].to<JsonArray>(); for (int i = 0; i < aiBotCount(); i++) { JsonObject b = bots.add<JsonObject>(); b["name"] = aiBot(i).name; b["by"] = aiBot(i).by; }
  JsonObject keys = d["aiKeys"].to<JsonObject>();
  for (int p = 0; p < AP_COUNT; p++) if (aiNeedsKey((AiProv)p)) keys[aiProvName((AiProv)p)] = aiHasKey((AiProv)p);
#if defined(BOARD_ULTRA)
  d["ultra"] = true;
#endif
  JsonArray fx = d["ledEffects"].to<JsonArray>(); for (int i = 0; i < ledColorCount; i++) fx.add(ledColorNames[i]);
  char th[8][24]; int n = audioListThemes(th, 8);
  JsonArray ta = d["themes"].to<JsonArray>(); for (int i = 0; i < n; i++) ta.add(th[i]);
  sendJson(d);
}

static void hPostSettings() {
  JsonDocument d;
  if (readJson(d)) return fail("зіпсований запит");
  if (d["brightness"].is<int>()) { displayBrightness = constrain((int)d["brightness"], 50, 255); u8g2.setContrast(displayBrightness); }
  if (d["invert"].is<bool>()) setInvert(d["invert"]);
  if (d["volume"].is<int>()) { buzVol = constrain((int)d["volume"], 0, 5); audioSetVolume(buzVol); }
  if (d["audioOut"].is<int>()) { vs.audioOut = constrain((int)d["audioOut"], 0, 2); audioSetOutput((AudioOut)vs.audioOut); }
  if (d["theme"].is<const char*>()) { strlcpy(vs.theme, d["theme"], sizeof vs.theme); audioLoadTheme(vs.theme); }
  if (d["bootSound"].is<bool>()) vs.bootSound = d["bootSound"];
  if (d["led"].is<bool>()) { ledEnabled = d["led"]; if (!ledEnabled) setLed(0, 0, 0); }
  if (d["ledBrightness"].is<int>()) ledBrightness = constrain((int)d["ledBrightness"], 5, 255);
  if (d["ledEffect"].is<int>()) { const int k = d["ledEffect"]; vs.ledFixed = k >= 0; if (k >= 0) ledColorIndex = min(k, ledColorCount - 1); }      // -1 — у кожного екрана свій
  if (d["d2"].is<bool>()) builtinLedEnabled = d["d2"];
  if (d["fpsCap"].is<int>()) vs.fpsCap = constrain((int)d["fpsCap"], 0, 2);
  if (d["showFps"].is<bool>()) vs.showFps = d["showFps"];
  if (d["animSpeed"].is<int>()) vs.animSpeed = constrain((int)d["animSpeed"], 0, 3);
  if (d["dispSpeed"].is<int>()) { vs.dispSpeed = constrain((int)d["dispSpeed"], 0, 2); displaySetSpeed(vs.dispSpeed); }
  if (d["sleep"].is<int>()) ssTimeoutSec = constrain((int)d["sleep"], 0, 240);
  if (d["keyRepeat"].is<int>()) vs.keyRepeat = constrain((int)d["keyRepeat"], 0, 2);
  if (d["vibration"].is<bool>()) vibrationEnabled = d["vibration"];
  if (d["apSsid"].is<const char*>() && strlen(d["apSsid"])) strlcpy(vs.apSsid, d["apSsid"], sizeof vs.apSsid);
  if (d["apPass"].is<const char*>()) { const char* p = d["apPass"]; if (!*p || strlen(p) >= 8) strlcpy(vs.apPass, p, sizeof vs.apPass); }
  if (d["apOnBoot"].is<bool>()) vs.apOnBoot = d["apOnBoot"];
  if (d["autoConnect"].is<bool>()) vs.autoConnect = d["autoConnect"];
  if (d["city"].is<const char*>()) strlcpy(vs.city, d["city"], sizeof vs.city);
  if (d["tz"].is<int>()) vs.tzHours = constrain((int)d["tz"], -12, 14);
  if (d["dst"].is<bool>()) vs.dst = d["dst"];
  if (d["irFilter"].is<bool>()) vs.irRxFilter = d["irFilter"];
  if (d["clock24"].is<bool>()) vs.clock24 = d["clock24"];
  for (const WebSet& w : WSETS) {
    if (!d[w.key].is<int>() && !d[w.key].is<bool>()) continue;
    int v = constrain(d[w.key].is<bool>() ? (int)(bool)d[w.key] : (int)d[w.key], w.lo, w.hi);
    if (w.kind == 0) *(bool*)w.ptr = v; else if (w.kind == 1) *(uint8_t*)w.ptr = v; else *(int8_t*)w.ptr = v;
  }
  if (d["aiModel"].is<const char*>()) strlcpy(vs.aiModel, d["aiModel"], sizeof vs.aiModel);
  if (d["aiProvider"].is<int>()) vs.aiProvider = constrain((int)d["aiProvider"], 0, AP_COUNT - 1);
  // ключі ШІ: {"aiKey": {"Google": "..."}}
  if (d["aiKey"].is<JsonObject>()) for (JsonPair kv : d["aiKey"].as<JsonObject>())
    for (int p = 0; p < AP_COUNT; p++) if (!strcmp(kv.key().c_str(), aiProvName((AiProv)p))) aiSetKey((AiProv)p, kv.value() | "");
  saveSettings(); settingsSave();
  ok();
}

// ── ІЧ, звук, LED, система ───────────────────────────────────────────────────
static void hIrList() {
  JsonDocument d; JsonArray a = d.to<JsonArray>();
  File dir = LittleFS.open("/ir");
  std::unique_ptr<IrSignal[]> sig(new (std::nothrow) IrSignal[48]); if (!sig) return fail("забракло пам'яті", 503);
  for (File f = dir ? dir.openNextFile() : File(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) continue;
    String n = f.name(); int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
    if (!n.endsWith(".ir")) continue;
    String path = "/ir/" + n;
    f.close();
    int c = irLoadRemote(path.c_str(), sig.get(), 48);
    JsonObject o = a.add<JsonObject>();
    o["file"] = n;
    JsonArray b = o["buttons"].to<JsonArray>();
    for (int i = 0; i < c; i++) { JsonObject bb = b.add<JsonObject>(); bb["name"] = sig[i].name; bb["proto"] = sig[i].raw ? "raw" : sig[i].protocol; }
  }
  sendJson(d);
}
static void hAppRun() {                                         // запустити свою програму з /apps просто з браузера
  extern void luaAppOpen(const char* path); String p = "/apps/" + server.arg("file");
  if (server.arg("file").indexOf('/') >= 0 || !p.endsWith(".vap") || !LittleFS.exists(p)) return fail("такої програми немає", 404);
  sysWake(); luaAppOpen(p.c_str()); ok();
}
// Меню приставки з іконками 16×16 (32 байти шістнадцятковим рядком) — щоб запускати все з телефона
bool launcherItem(int i, const char*& name, const uint8_t*& icon, const char*& hint, int& mode, bool& game);
static void hMenu() {
  JsonDocument d; JsonArray a = d.to<JsonArray>(); const char *n, *h; const uint8_t* ic; int m; bool g; char hex[65];
  for (int i = 0; launcherItem(i, n, ic, h, m, g); i++) { JsonObject o = a.add<JsonObject>(); o["n"] = n; if (*h) o["h"] = h; if (g) o["g"] = 1; for (int k = 0; k < 32; k++) snprintf(hex + k * 2, 3, "%02x", pgm_read_byte(ic + k)); o["i"] = String(hex); }
  sendJson(d);
}
static void hOpen() {                                           // ?app=назва з меню, ?file=шлях до файлу або ?home — головне меню
  if (server.hasArg("home")) { extern void goHome(); sysWake(); goHome(); return ok(); }
  const String app = server.arg("app"), p = server.arg("file"); const char *n, *h; const uint8_t* ic; int m; bool g;
  if (app.length()) { for (int i = 0; launcherItem(i, n, ic, h, m, g); i++) if (app == n) { extern bool gNeedReset; if (g) gNeedReset = true; sysWake(); navGo((GameMode)m); return ok(); } return fail("такого додатка немає", 404); }
  if (!safePath(p) || !LittleFS.exists(p)) return fail("файлу немає", 404); extern void filesOpen(const char*), luaAppOpen(const char*); sysWake();
#if HAS_ARDUBOY
  extern void arduboyOpen(const char*); if (p.startsWith("/arduboy/") && p.endsWith(".hex")) { arduboyOpen(p.c_str()); return ok(); }
#endif
  if ((p.startsWith("/apps/") || p.startsWith("/games/")) && p.endsWith(".vap")) luaAppOpen(p.c_str()); else filesOpen(p.c_str()); ok();
}
// Чат з телефона: {"q": "питання", "pic": "/photos/a.jpg"} — розмова відкривається й на екрані приставки
static void hAiGet() {
  JsonDocument d; AiState s = aiState(); d["busy"] = s == AI_BUSY; if (s == AI_ERROR) d["error"] = aiError(); d["bot"] = aiBot(vs.aiBot).name; d["eyes"] = aiSees();
  if (s == AI_BUSY) { String l = aiLive(); d["live"] = l.substring(0, 6000); static const char* const PH[] = {"link", "send", "think", "write", "pause", "hear", "done"}; d["phase"] = PH[aiPhase()]; d["secs"] = aiSecs(); d["left"] = aiWaitLeft(); const int w = aiWho(); if (w >= 0) d["who"] = aiBot(w).name; }
  JsonArray a = d["msgs"].to<JsonArray>(); for (int i = max(0, aiCount() - 12); i < aiCount(); i++) { AiMsg m = aiMsg(i); JsonObject o = a.add<JsonObject>(); o["who"] = m.me ? "me" : m.tool ? "tool" : "ai"; String t = m.text; o["text"] = t.substring(0, 6000); }
  sendJson(d);
}
static void hAiAsk() {
  JsonDocument d; if (readJson(d)) return fail("зіпсований запит"); if (aiState() == AI_BUSY) return fail("ШІ ще відповідає", 409);
  const char* q = d["q"] | ""; aiAttClear(); const char* why = nullptr; const char* one = d["pic"] | ""; if (*one) why = aiAttach(one);
  for (JsonVariant f : d["files"].as<JsonArray>()) if (!why) { const char* p = f | ""; why = safePath(p) ? aiAttach(p) : "Bad path"; }
  if (why) { aiAttClear(); return fail(why, 413); } if (!*q && !aiAttCount()) return fail("порожнє питання");
  sysWake(); extern void aiChatSend(const char*); aiChatSend(q); ok();
}
static void hIrSend() {
  String path = "/ir/" + server.arg("file");
  int idx = server.arg("idx").toInt();
  std::unique_ptr<IrSignal[]> sig(new (std::nothrow) IrSignal[48]); if (!sig) return fail("забракло пам'яті", 503);
  int c = irLoadRemote(path.c_str(), sig.get(), 48);
  if (idx < 0 || idx >= c) return fail("такої кнопки немає", 404);
  irRxStop();
  irSendSignal(path.c_str(), sig[idx]) ? ok() : fail("цей протокол не підтримується");
}
static void hPlay() {
  String m = server.arg("plain"); if (server.hasArg("stop")) { audioStop(); return ok(); }
  if (server.hasArg("event")) { audioEvent((SoundEvent)server.arg("event").toInt()); return ok(); }
  audioStop();
  audioPlayRtttl(m.c_str()) ? ok() : fail("це не схоже на RTTTL");
}
#if HAS_PSRAM
static void hMusic() {                                          // ?file=/music/a.rtttl — грати у фоні; ?do=play|next|back|stop
  const String p = server.arg("file"); if (server.hasArg("do")) { musicCmd(server.arg("do")[0]); return ok(); }
  if (!safePath(p) || !viewerIsMusic(p.c_str()) || !LittleFS.exists(p)) return fail("такої пісні немає", 404);
  if (p.endsWith(".wav") && audioOutput() == AUDIO_OUT_BUZZER) return fail("WAV грає лише через AUX: зміни вихід звуку в налаштуваннях", 409);
  musicStart(p.c_str()) ? ok() : fail("файл не читається");
}
#endif
static void hLed() {
  // {"color":"#ff8800"} або {"effect":3} або {"off":true}
  JsonDocument d;
  if (readJson(d)) return fail("зіпсований запит");
  if (d["off"].is<bool>() && d["off"]) { webLedMode = 0; webLedColor = 0; }
  if (d["color"].is<const char*>()) { webLedColor = strtoul((const char*)d["color"] + 1, nullptr, 16); webLedMode = 1; }
  if (d["effect"].is<int>()) { const int k = d["effect"]; webLedMode = -1; vs.ledFixed = k >= 0; if (k >= 0) ledColorIndex = min(k, ledColorCount - 1); saveSettings(); settingsSave(); }
  ok();
}
static void hReboot() { ok(); flushResp(); server.flush(); delay(300); ESP.restart(); }

// ── ігри Arduboy з інтернету: каталог і картинки вшито в прошивку, качає сама приставка ──────────────────────
#if HAS_ARDUBOY
bool shopGet(const char* name, char* err, size_t n); const char* shopText(size_t& n); void arduboyOpen(const char* path);
static void hGamesList() { server.sendHeader("Cache-Control", "no-cache"); size_t n; const char* t = shopText(n); server.sendMem(200, "text/plain; charset=utf-8", t, n); }
static void hGamesPics() { server.sendHeader("Cache-Control", "max-age=86400"); size_t n; const uint8_t* p = picPack(n); server.sendMem(200, "application/octet-stream", p, n); }
static void hGamesState() {                                   // що вже на приставці і що зараз їде
  JsonDocument d; JsonArray h = d["have"].to<JsonArray>(); fsList("/arduboy", [](const char* n, bool dir, void* a) { const size_t l = strlen(n); if (!dir && l > 4 && !strcasecmp(n + l - 4, ".hex")) ((JsonArray*)a)->add(String(n).substring(0, l - 4).c_str()); return true; }, &h);
  JsonArray q = d["queue"].to<JsonArray>(); char name[48]; DlState st; for (int i = 0; dlItem(i, name, sizeof name, st); i++) { JsonObject o = q.add<JsonObject>(); o["name"] = String(name).c_str(); o["state"] = st == DL_WAIT ? "wait" : st == DL_FAIL ? "fail" : "load"; if (st == DL_LOAD || st == DL_SAVE) o["part"] = dlProgress(); if (st == DL_FAIL) o["why"] = dlItemWhy(i); }
  sendJson(d);
}
static void hGamesGet() { char e[48]; if (shopGet(server.arg("name").c_str(), e, sizeof e)) ok(); else fail(e, 409); }
static void hGamesPlay() { const String p = "/arduboy/" + server.arg("name") + ".hex"; if (!safePath(p) || !LittleFS.exists(p)) return fail("немає такої гри", 404); sysWake(); arduboyOpen(p.c_str()); ok(); }
#endif

void webBegin() {
  server.on("/", WEB_GET, io<hRoot>);
  server.on("/kb", WEB_GET, io<hRoot>);
  server.on("/api/kb", WEB_GET, ui<hKbGet>);
  server.on("/api/kb", WEB_POST, ui<hKbSet>); server.on("/api/clip", WEB_GET, ui<hClipGet>); server.on("/api/clip", WEB_POST, ui<hClipSet>);
  server.on("/api/status", WEB_GET, ui<hStatus>);
  server.on("/api/screen", WEB_GET, io<hScreen>);
  server.on("/api/key", WEB_POST, ui<hKey>);
  server.on("/api/message", WEB_POST, ui<hMessage>);
  server.on("/api/fs/list", WEB_GET, io<hList>);
  server.on("/api/fs/get", WEB_GET, io<hGet>);
  server.onUpload("/api/fs/upload", upWhere, upDone); server.onSocket("/ws", wsOpen, wsMsg, wsIdle, wsBye);
  server.on("/api/fs/delete", WEB_POST, io<hDelete>);
  server.on("/api/fs/rename", WEB_POST, io<hRename>);
  server.on("/api/fs/mkdir", WEB_POST, io<hMkdir>);
  server.on("/api/wifi/scan", WEB_GET, ui<hScan>);
  server.on("/api/wifi/connect", WEB_POST, ui<hConnect>);
  server.on("/api/wifi/disconnect", WEB_POST, ui<hDisconnect>);
  server.on("/api/wifi/ap", WEB_POST, ui<hAp>);
  server.on("/api/wifi/radio", WEB_POST, ui<hRadio>);
  server.on("/api/wifi/saved", WEB_GET, ui<hSaved>);
  server.on("/api/wifi/forget", WEB_POST, ui<hForget>);
  server.on("/api/settings", WEB_GET, ui<hGetSettings>);
  server.on("/api/settings", WEB_POST, ui<hPostSettings>);
  server.on("/api/ir/list", WEB_GET, ui<hIrList>);
  server.on("/api/ir/send", WEB_POST, ui<hIrSend>);
  server.on("/api/sound/play", WEB_POST, ui<hPlay>);
  server.on("/api/led", WEB_POST, ui<hLed>);
#if HAS_PSRAM
  server.on("/api/music", WEB_POST, ui<hMusic>);
#endif
  server.on("/api/app/run", WEB_POST, ui<hAppRun>);
  server.on("/api/menu", WEB_GET, io<hMenu>); server.on("/api/open", WEB_POST, ui<hOpen>);
  server.on("/api/ai", WEB_GET, ui<hAiGet>);
  server.on("/api/ai", WEB_POST, ui<hAiAsk>);
  server.on("/api/reboot", WEB_POST, io<hReboot>);
#if HAS_ARDUBOY
  server.on("/api/games/list", WEB_GET, io<hGamesList>);
  server.on("/api/games/pics", WEB_GET, io<hGamesPics>);
  server.on("/api/games/state", WEB_GET, ui<hGamesState>);
  server.on("/api/games/get", WEB_POST, ui<hGamesGet>);
  server.on("/api/games/play", WEB_POST, ui<hGamesPlay>);
#endif
  server.onNotFound([]() { fail("такої сторінки немає", 404); flushResp(); });
}
