// Voltix — веб-меню: сторінка і API
// ──────────────────────────────────────────────────────────────────────────────
// Сторінка — web/index.html, стиснута в src/system/web_page.h скриптом tools/build_web.py
// (запускається автоматично перед кожною збіркою). Відкривається за адресою з вкладки
// Wi-Fi або http://gameos.local.
#include "../voltix.h"
#include "net.h"
#include "ir.h"
#include "web_page.h"
#include "ai.h"
#include <WebServer.h>
#include <WiFi.h>
#include <ArduinoJson.h>

extern WebServer server;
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

static void sendJson(JsonDocument& d, int code = 200) {
  String out; serializeJson(d, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", out);
}
static void ok() { server.send(200, "application/json", "{\"ok\":true}"); }
static void fail(const char* why, int code = 400) {
  JsonDocument d; d["error"] = why; sendJson(d, code);
}
static bool safePath(const String& p) { return p.startsWith("/") && p.indexOf("..") < 0; }

// ── сторінка ─────────────────────────────────────────────────────────────────
static void hRoot() {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html", (const char*)WEB_PAGE_GZ, WEB_PAGE_GZ_LEN);
}

// ── стан ─────────────────────────────────────────────────────────────────────
static void hStatus() {
  JsonDocument d;
  d["name"] = VOLTIX_NAME; d["version"] = VOLTIX_VERSION;
  d["battery"] = getBatteryPercent(); d["voltage"] = serialized(String(readBattery(), 2));
  d["charging"] = batteryCharging();
  d["heap"] = ESP.getFreeHeap(); d["heapTotal"] = ESP.getHeapSize();
  d["uptime"] = millis() / 1000; d["fps"] = u8g2.fps();
  d["temp"] = serialized(String(temperatureRead(), 0));
  d["fsUsed"] = LittleFS.usedBytes(); d["fsTotal"] = LittleFS.totalBytes();
  d["mode"] = (int)currentMode;
  JsonObject w = d["wifi"].to<JsonObject>();
  w["radio"] = netRadioOn(); w["state"] = (int)netState(); w["ssid"] = netSsid();
  w["ip"] = netIp(); w["rssi"] = netRssi(); w["ap"] = netApOn(); w["apIp"] = netApIp();
  w["apSsid"] = vs.apSsid; w["clients"] = netApClients();
  if (netTimeValid()) { time_t t = time(nullptr); d["time"] = (uint32_t)t; }
  sendJson(d);
}

// ── екран і кнопки ───────────────────────────────────────────────────────────
static void hScreen() {
  // 1024 байти кадру (сторінки SH1106 по 128 байт) + 4 байти номера кадру
  static uint8_t buf[1028];
  memcpy(buf, u8g2.lastFrame(), 1024);
  uint32_t s = u8g2.frameSeq(); memcpy(buf + 1024, &s, 4);
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "application/octet-stream", (const char*)buf, sizeof buf);
}

static void hKey() {
  String k = server.arg("k"), a = server.arg("a");
  uint8_t pin = k == "up" ? BTN_UP : k == "down" ? BTN_DOWN : k == "left" ? BTN_LEFT : k == "right" ? BTN_RIGHT : k == "a" ? BTN_A : k == "b" ? BTN_B : 255;
  if (pin == 255) return fail("bad key");
  sysWake();
  if (a == "down") keyRemote(pin, true);
  else if (a == "up") keyRemote(pin, false);
  else keyRemote(pin, true, 90);   // коротке натискання
  ok();
}

static void hMessage() {
  String t = server.arg("text");
  if (!t.length()) return fail("empty");
  sysWake();
  uiToast(t.c_str(), ICON_WEB, 3000);
  audioEvent(SND_NOTIFY);
  ok();
}

// ── файли ────────────────────────────────────────────────────────────────────
static void hList() {
  String p = server.hasArg("path") ? server.arg("path") : "/";
  if (!safePath(p)) return fail("bad path");
  File dir = LittleFS.open(p);
  if (!dir || !dir.isDirectory()) return fail("not a folder", 404);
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
  if (!safePath(p) || !LittleFS.exists(p)) return fail("not found", 404);
  File f = LittleFS.open(p, "r");
  String type = "application/octet-stream";
  if (p.endsWith(".txt") || p.endsWith(".ir") || p.endsWith(".thm") || p.endsWith(".rtttl") || p.endsWith(".md")) type = "text/plain; charset=utf-8";
  if (server.hasArg("dl")) server.sendHeader("Content-Disposition", "attachment; filename=\"" + p.substring(p.lastIndexOf('/') + 1) + "\"");
  server.streamFile(f, type);
  f.close();
}

static File upFile;
static bool upOk = false;
static void hUploadData() {
  HTTPUpload& u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    String dir = server.hasArg("path") ? server.arg("path") : "/";
    if (!dir.endsWith("/")) dir += "/";
    String name = u.filename; name.replace("/", "_"); name.replace("..", "_");
    String full = dir + name;
    upOk = safePath(full);
    if (upOk) {
      // створюємо теки на шляху
      for (int i = 1; i < (int)dir.length(); i++) if (dir[i] == '/') LittleFS.mkdir(dir.substring(0, i));
      upFile = LittleFS.open(full, "w");
      upOk = (bool)upFile;
    }
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (upOk && upFile.write(u.buf, u.currentSize) != u.currentSize) upOk = false;   // скінчилось місце
  } else if (u.status == UPLOAD_FILE_END || u.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
  }
}
static void hUploadDone() {
  if (upOk) { uiToast("File received", ICON_FOLDER); ok(); }
  else fail("upload failed (no space?)", 500);
}

static void hDelete() {
  String p = server.arg("path");
  if (!safePath(p) || p == "/") return fail("bad path");
  File f = LittleFS.open(p);
  bool dir = f && f.isDirectory(); f.close();
  bool r = dir ? LittleFS.rmdir(p) : LittleFS.remove(p);
  r ? ok() : fail(dir ? "folder not empty" : "can't delete");
}
static void hRename() {
  String a = server.arg("from"), b = server.arg("to");
  if (!safePath(a) || !safePath(b)) return fail("bad path");
  LittleFS.rename(a, b) ? ok() : fail("can't rename");
}
static void hMkdir() {
  String p = server.arg("path");
  if (!safePath(p)) return fail("bad path");
  LittleFS.mkdir(p) ? ok() : fail("can't create");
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
  if (!s.length()) return fail("no ssid");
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
  {"ssStyle", 1, &vs.ssStyle, 0, 1}, {"batPercent", 0, &vs.batPercent, 0, 1}, {"menuStars", 0, &vs.menuStars, 0, 1},
  {"showClock", 0, &vs.showClock, 0, 1}, {"bootLogo", 0, &vs.bootLogo, 0, 1}, {"toastTime", 1, &vs.toastTime, 0, 2},
  {"startScreen", 1, &vs.startScreen, 0, 2}, {"keyClick", 0, &vs.keyClick, 0, 1}, {"gameSpeed", 1, &vs.gameSpeed, 0, 2},
  {"gameSound", 0, &vs.gameSound, 0, 1}, {"gameLed", 0, &vs.gameLed, 0, 1}, {"clock24", 0, &vs.clock24, 0, 1},
  {"lowBatWarn", 0, &vs.lowBatWarn, 0, 1}, {"aiBot", 1, &vs.aiBot, 0, 6}, {"usbHost", 0, &vs.usbHost, 0, 1},
};

static void hGetSettings() {
  JsonDocument d;
  d["brightness"] = displayBrightness; d["invert"] = invertColors;
  d["volume"] = buzVol; d["audioOut"] = vs.audioOut; d["theme"] = vs.theme; d["bootSound"] = vs.bootSound;
  d["led"] = ledEnabled; d["ledBrightness"] = ledBrightness; d["ledEffect"] = ledColorIndex; d["d2"] = builtinLedEnabled;
  d["fpsCap"] = vs.fpsCap; d["showFps"] = vs.showFps; d["animSpeed"] = vs.animSpeed; d["dispSpeed"] = vs.dispSpeed;
  d["sleep"] = ssTimeoutSec; d["keyRepeat"] = vs.keyRepeat; d["vibration"] = vibrationEnabled;
  d["apSsid"] = vs.apSsid; d["apPassSet"] = strlen(vs.apPass) > 0; d["apOnBoot"] = vs.apOnBoot; d["autoConnect"] = vs.autoConnect;
  d["city"] = vs.city; d["tz"] = vs.tzHours; d["dst"] = vs.dst; d["irFilter"] = vs.irRxFilter;
  for (const WebSet& w : WSETS) { if (w.kind == 0) d[w.key] = *(bool*)w.ptr; else if (w.kind == 1) d[w.key] = *(uint8_t*)w.ptr; else d[w.key] = *(int8_t*)w.ptr; }
  d["aiModel"] = vs.aiModel; d["aiProvider"] = vs.aiProvider;
  JsonArray bots = d["aiBots"].to<JsonArray>(); for (int i = 0; i < aiBotCount(); i++) { JsonObject b = bots.add<JsonObject>(); b["name"] = aiBot(i).name; b["by"] = aiBot(i).by; }
  JsonObject keys = d["aiKeys"].to<JsonObject>();
  for (int p = 0; p < AP_COUNT; p++) keys[aiProvName((AiProv)p)] = aiHasKey((AiProv)p);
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
  if (deserializeJson(d, server.arg("plain"))) return fail("bad json");
  if (d["brightness"].is<int>()) { displayBrightness = constrain((int)d["brightness"], 50, 255); u8g2.setContrast(displayBrightness); }
  if (d["invert"].is<bool>()) setInvert(d["invert"]);
  if (d["volume"].is<int>()) { buzVol = constrain((int)d["volume"], 0, 5); audioSetVolume(buzVol); }
  if (d["audioOut"].is<int>()) { vs.audioOut = constrain((int)d["audioOut"], 0, 2); audioSetOutput((AudioOut)vs.audioOut); }
  if (d["theme"].is<const char*>()) { strlcpy(vs.theme, d["theme"], sizeof vs.theme); audioLoadTheme(vs.theme); }
  if (d["bootSound"].is<bool>()) vs.bootSound = d["bootSound"];
  if (d["led"].is<bool>()) { ledEnabled = d["led"]; if (!ledEnabled) setLed(0, 0, 0); }
  if (d["ledBrightness"].is<int>()) ledBrightness = constrain((int)d["ledBrightness"], 5, 255);
  if (d["ledEffect"].is<int>()) ledColorIndex = constrain((int)d["ledEffect"], 0, ledColorCount - 1);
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
  static IrSignal sig[48];
  for (File f = dir ? dir.openNextFile() : File(); f; f = dir.openNextFile()) {
    if (f.isDirectory()) continue;
    String n = f.name(); int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
    if (!n.endsWith(".ir")) continue;
    String path = "/ir/" + n;
    f.close();
    int c = irLoadRemote(path.c_str(), sig, 48);
    JsonObject o = a.add<JsonObject>();
    o["file"] = n;
    JsonArray b = o["buttons"].to<JsonArray>();
    for (int i = 0; i < c; i++) { JsonObject bb = b.add<JsonObject>(); bb["name"] = sig[i].name; bb["proto"] = sig[i].raw ? "raw" : sig[i].protocol; }
  }
  sendJson(d);
}
static void hIrSend() {
  String path = "/ir/" + server.arg("file");
  int idx = server.arg("idx").toInt();
  static IrSignal sig[48];
  int c = irLoadRemote(path.c_str(), sig, 48);
  if (idx < 0 || idx >= c) return fail("no such button", 404);
  irRxStop();
  irSendSignal(path.c_str(), sig[idx]) ? ok() : fail("unsupported protocol");
}
static void hPlay() {
  String m = server.arg("plain");
  if (server.hasArg("event")) { audioEvent((SoundEvent)server.arg("event").toInt()); return ok(); }
  audioStop();
  audioPlayRtttl(m.c_str()) ? ok() : fail("bad RTTTL");
}
static void hLed() {
  // {"color":"#ff8800"} або {"effect":3} або {"off":true}
  JsonDocument d;
  if (deserializeJson(d, server.arg("plain"))) return fail("bad json");
  if (d["off"].is<bool>() && d["off"]) { webLedMode = 0; webLedColor = 0; }
  if (d["color"].is<const char*>()) { webLedColor = strtoul((const char*)d["color"] + 1, nullptr, 16); webLedMode = 1; }
  if (d["effect"].is<int>()) { webLedMode = -1; ledColorIndex = constrain((int)d["effect"], 0, ledColorCount - 1); saveSettings(); }
  ok();
}
static void hReboot() { ok(); delay(200); ESP.restart(); }

void webBegin() {
  server.on("/", HTTP_GET, hRoot);
  server.on("/api/status", HTTP_GET, hStatus);
  server.on("/api/screen", HTTP_GET, hScreen);
  server.on("/api/key", HTTP_POST, hKey);
  server.on("/api/message", HTTP_POST, hMessage);
  server.on("/api/fs/list", HTTP_GET, hList);
  server.on("/api/fs/get", HTTP_GET, hGet);
  server.on("/api/fs/upload", HTTP_POST, hUploadDone, hUploadData);
  server.on("/api/fs/delete", HTTP_POST, hDelete);
  server.on("/api/fs/rename", HTTP_POST, hRename);
  server.on("/api/fs/mkdir", HTTP_POST, hMkdir);
  server.on("/api/wifi/scan", HTTP_GET, hScan);
  server.on("/api/wifi/connect", HTTP_POST, hConnect);
  server.on("/api/wifi/disconnect", HTTP_POST, hDisconnect);
  server.on("/api/wifi/ap", HTTP_POST, hAp);
  server.on("/api/wifi/radio", HTTP_POST, hRadio);
  server.on("/api/wifi/saved", HTTP_GET, hSaved);
  server.on("/api/wifi/forget", HTTP_POST, hForget);
  server.on("/api/settings", HTTP_GET, hGetSettings);
  server.on("/api/settings", HTTP_POST, hPostSettings);
  server.on("/api/ir/list", HTTP_GET, hIrList);
  server.on("/api/ir/send", HTTP_POST, hIrSend);
  server.on("/api/sound/play", HTTP_POST, hPlay);
  server.on("/api/led", HTTP_POST, hLed);
  server.on("/api/reboot", HTTP_POST, hReboot);
  server.onNotFound([]() { fail("not found", 404); });
}
