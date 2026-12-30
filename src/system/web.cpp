// Voltix — веб-меню: сторінка і API
// ──────────────────────────────────────────────────────────────────────────────
// Сторінка — web/index.html, стиснута в src/system/web_page.h скриптом tools/build_web.py
// (запускається автоматично перед кожною збіркою). Відкривається за адресою з вкладки
// Wi-Fi або http://gameos.local.
#include "../voltix.h"
#include "net.h"
#include "disks.h"
#include "ir.h"
#include "web_page.h"
#include "ai.h"
#include <WebServer.h>
#include <memory>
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

#if HAS_PSRAM
static void uiWant(bool w) { uiWanted = w; }
#else
static void uiWant(bool) {}
#endif
// Обробник лише готує відповідь; у мережу вона йде вже після того, як інтерфейс відпущено, —
// повільний телефон не зупиняє екран.
static String resp; static int respCode = 0;
static void sendJson(JsonDocument& d, int code = 200) { resp = ""; serializeJson(d, resp); respCode = code; }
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
  if (got) { H(); uiUnlock(); } else fail("busy", 503);
  flushResp();
}
template <void (*H)()> static void io() { H(); flushResp(); }   // файли: можуть тривати довго, екран не чіпають

static bool safePath(const String& p) { return p.startsWith("/") && p.indexOf("..") < 0; }

// ── набір тексту з телефона ──────────────────────────────────────────────────
static const char KB_PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="uk"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>GameOS</title>
<style>*{box-sizing:border-box}body{margin:0;min-height:100vh;background:#0b0f14;color:#e8f3f7;font:17px system-ui;display:flex;flex-direction:column;gap:14px;padding:20px;max-width:560px;margin:auto}
h1{font-size:20px;margin:0;font-weight:600}p{margin:0;color:#8fa3ad;font-size:15px}textarea{width:100%;height:38vh;border-radius:16px;border:1px solid #2a3a44;background:#121a21;color:#fff;font:19px/1.4 system-ui;padding:14px;outline:none}
textarea:focus{border-color:#8ce6ff}button{border:0;border-radius:16px;padding:16px;font:600 18px system-ui;background:#8ce6ff;color:#062029}button:active{transform:scale(.98)}button:disabled,textarea:disabled{opacity:.4}</style>
<h1 id=t>GameOS</h1><textarea id=x placeholder="Текст одразу з'являється на приставці" autofocus></textarea><button id=b>Надіслати</button><p id=s></p>
<script>let x=document.getElementById('x'),b=document.getElementById('b'),t=document.getElementById('t'),s=document.getElementById('s'),open=0,dirty=0,busy=0,first=1;
async function push(done){busy=1;dirty=0;try{await fetch('/api/kb'+(done?'?done=1':''),{method:'POST',headers:{'Content-Type':'text/plain'},body:x.value})}catch(e){dirty=1}busy=0;if(done){x.value='';first=1}}
x.oninput=()=>{dirty=1};b.onclick=()=>push(1);
async function poll(){if(busy)return;if(dirty&&open)return push(0);try{let r=await(await fetch('/api/kb')).json();open=r.open;t.textContent=open?r.title:'GameOS';if(open&&first){x.value=r.text;first=0;x.focus()}if(!open)first=1;x.disabled=b.disabled=!open;s.textContent=open?'':'Відкрий на приставці поле вводу — і можна писати звідси.'}catch(e){s.textContent='Немає зв\'язку з приставкою'}}
setInterval(poll,350);poll()</script></html>)HTML";
static void hKbPage() { server.send_P(200, "text/html; charset=utf-8", KB_PAGE); }
static void hKbGet() { JsonDocument d; kbRemoteSeen(); d["open"] = kbIsActive(); d["title"] = kbTitle(); d["text"] = kbText(); sendJson(d); }
static void hKbSet() { kbRemoteSeen(); sysWake(); if (!kbIsActive()) return fail("closed", 409); kbRemoteSet(server.arg("plain").c_str(), server.hasArg("done")); ok(); }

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
  d["arduboy"] = (bool)HAS_ARDUBOY; d["fsUsed"] = fsUsedCached(); d["fsTotal"] = fsTotalCached();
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
  fsInvalidate();
  if (upOk) { uiToast("File received", ICON_FOLDER); ok(); }
  else fail("upload failed (no space?)", 500);
}

static void hDelete() {
  String p = server.arg("path");
  if (!safePath(p) || p == "/") return fail("bad path");
  File f = LittleFS.open(p);
  bool dir = f && f.isDirectory(); f.close();
  bool r = dir ? LittleFS.rmdir(p) : LittleFS.remove(p); fsInvalidate();
  r ? ok() : fail(dir ? "folder not empty" : "can't delete");
}
static void hRename() {
  String a = server.arg("from"), b = server.arg("to");
  if (!safePath(a) || !safePath(b)) return fail("bad path");
  fileMove(a.c_str(), b.c_str()) ? ok() : fail("can't rename"); fsInvalidate();
}
static void hMkdir() {
  String p = server.arg("path");
  if (!safePath(p)) return fail("bad path");
  LittleFS.mkdir(p) ? ok() : fail("can't create"); fsInvalidate();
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
  {"lowBatWarn", 0, &vs.lowBatWarn, 0, 1}, {"aiBot", 1, &vs.aiBot, 0, 8}, {"aiStyle", 1, &vs.aiStyle, 0, 2}, {"kbdHints", 0, &vs.kbdHints, 0, 1}, {"padMode", 1, &vs.padMode, 0, 1}, {"usbHost", 0, &vs.usbHost, 0, 1},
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
  std::unique_ptr<IrSignal[]> sig(new (std::nothrow) IrSignal[48]); if (!sig) return fail("out of memory", 503);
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
  if (server.arg("file").indexOf('/') >= 0 || !p.endsWith(".vap") || !LittleFS.exists(p)) return fail("no such app", 404);
  sysWake(); luaAppOpen(p.c_str()); ok();
}
// Чат з телефона: {"q": "питання", "pic": "/photos/a.jpg"} — розмова відкривається й на екрані приставки
static void hAiGet() {
  JsonDocument d; AiState s = aiState(); d["busy"] = s == AI_BUSY; if (s == AI_ERROR) d["error"] = aiError(); d["bot"] = aiBot(vs.aiBot).name; d["eyes"] = aiSees();
  if (s == AI_BUSY) { String l = aiLive(); d["live"] = l.substring(0, 6000); }
  JsonArray a = d["msgs"].to<JsonArray>(); for (int i = max(0, aiCount() - 12); i < aiCount(); i++) { AiMsg m = aiMsg(i); JsonObject o = a.add<JsonObject>(); o["who"] = m.me ? "me" : m.tool ? "tool" : "ai"; String t = m.text; o["text"] = t.substring(0, 6000); }
  sendJson(d);
}
static void hAiAsk() {
  JsonDocument d; if (deserializeJson(d, server.arg("plain"))) return fail("bad json"); if (aiState() == AI_BUSY) return fail("ШІ ще відповідає", 409);
  const char* pic = d["pic"] | ""; const char* q = d["q"] | ""; if (*pic && !aiAttach(pic)) return fail("картинка завелика", 413); if (!*pic) aiAttach(nullptr); if (!*q && !*pic) return fail("порожнє питання");
  sysWake(); extern void aiChatSend(const char*); aiChatSend(q); ok();
}
static void hIrSend() {
  String path = "/ir/" + server.arg("file");
  int idx = server.arg("idx").toInt();
  std::unique_ptr<IrSignal[]> sig(new (std::nothrow) IrSignal[48]); if (!sig) return fail("out of memory", 503);
  int c = irLoadRemote(path.c_str(), sig.get(), 48);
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
static void hReboot() { ok(); flushResp(); delay(300); ESP.restart(); }

void webBegin() {
  server.on("/", HTTP_GET, io<hRoot>);
  server.on("/kb", HTTP_GET, io<hKbPage>);
  server.on("/api/kb", HTTP_GET, ui<hKbGet>);
  server.on("/api/kb", HTTP_POST, ui<hKbSet>);
  server.on("/api/status", HTTP_GET, ui<hStatus>);
  server.on("/api/screen", HTTP_GET, io<hScreen>);
  server.on("/api/key", HTTP_POST, ui<hKey>);
  server.on("/api/message", HTTP_POST, ui<hMessage>);
  server.on("/api/fs/list", HTTP_GET, io<hList>);
  server.on("/api/fs/get", HTTP_GET, io<hGet>);
  server.on("/api/fs/upload", HTTP_POST, ui<hUploadDone>, hUploadData);
  server.on("/api/fs/delete", HTTP_POST, io<hDelete>);
  server.on("/api/fs/rename", HTTP_POST, io<hRename>);
  server.on("/api/fs/mkdir", HTTP_POST, io<hMkdir>);
  server.on("/api/wifi/scan", HTTP_GET, ui<hScan>);
  server.on("/api/wifi/connect", HTTP_POST, ui<hConnect>);
  server.on("/api/wifi/disconnect", HTTP_POST, ui<hDisconnect>);
  server.on("/api/wifi/ap", HTTP_POST, ui<hAp>);
  server.on("/api/wifi/radio", HTTP_POST, ui<hRadio>);
  server.on("/api/wifi/saved", HTTP_GET, ui<hSaved>);
  server.on("/api/wifi/forget", HTTP_POST, ui<hForget>);
  server.on("/api/settings", HTTP_GET, ui<hGetSettings>);
  server.on("/api/settings", HTTP_POST, ui<hPostSettings>);
  server.on("/api/ir/list", HTTP_GET, ui<hIrList>);
  server.on("/api/ir/send", HTTP_POST, ui<hIrSend>);
  server.on("/api/sound/play", HTTP_POST, ui<hPlay>);
  server.on("/api/led", HTTP_POST, ui<hLed>);
  server.on("/api/app/run", HTTP_POST, ui<hAppRun>);
  server.on("/api/ai", HTTP_GET, ui<hAiGet>);
  server.on("/api/ai", HTTP_POST, ui<hAiAsk>);
  server.on("/api/reboot", HTTP_POST, io<hReboot>);
  server.onNotFound([]() { fail("not found", 404); flushResp(); });
}
