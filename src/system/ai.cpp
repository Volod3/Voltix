// GameOS — чат зі ШІ (див. ai.h)
#include "../voltix.h"
#include "ai.h"

static AiMsg msgs[14]; static int nMsg = 0;
static volatile AiState st = AI_IDLE;
static char err[48] = "";

static const AiBot BOTS[] = {
  {"ChatGPT",  "OpenAI, free",        ICON_GPT,      AP_POLL,       "openai"},
  {"Gemini",   "Google, free key",    ICON_GEMINI,   AP_GOOGLE,     "gemini-2.5-flash"},
  {"DeepSeek", "DeepSeek, free",      ICON_DEEPSEEK, AP_POLL,       "deepseek"},
  {"Llama",    "Meta via Groq, key",  ICON_LLAMA,    AP_GROQ,       "llama-3.3-70b-versatile"},
  {"Mistral",  "Mistral AI, free",    ICON_MISTRAL,  AP_POLL,       "mistral"},
  {"Qwen",     "Alibaba, OpenRouter", ICON_QWEN,     AP_OPENROUTER, "qwen/qwen-2.5-72b-instruct:free"},
  {"Custom",   "your service+model",  ICON_CHAT,     AP_POLL,       ""},
};
int aiBotCount() { return sizeof BOTS / sizeof BOTS[0]; }
const AiBot& aiBot(int i) { return BOTS[constrain(i, 0, aiBotCount() - 1)]; }

static const char* const PNAME[AP_COUNT] = {"Pollinations", "OpenRouter", "Groq", "Google", "Mistral"};
static const char* const PFILE[AP_COUNT] = {"", "/ai/openrouter.key", "/ai/groq.key", "/ai/google.key", "/ai/mistral.key"};
static const char* const PHINT[AP_COUNT] = {"no key needed", "openrouter.ai/keys", "console.groq.com/keys", "aistudio.google.com", "console.mistral.ai"};
const char* aiProvName(AiProv p) { return PNAME[p % AP_COUNT]; }
const char* aiProvKeyHint(AiProv p) { return PHINT[p % AP_COUNT]; }
String aiGetKey(AiProv p) {
  if (p == AP_POLL) return "";
  String k;
  File f = LittleFS.open(PFILE[p], "r");
  if (f) { k = f.readStringUntil('\n'); k.trim(); f.close(); }
  if (!k.length() && p == AP_OPENROUTER) k = vs.aiKey;            // старе поле з v4.1
  if (!k.length() && LittleFS.exists("/ai_key.txt") && p == (AiProv)vs.aiProvider) { File g = LittleFS.open("/ai_key.txt", "r"); k = g.readStringUntil('\n'); k.trim(); g.close(); }
  return k;
}
bool aiHasKey(AiProv p) { return p == AP_POLL || aiGetKey(p).length() > 0; }
void aiSetKey(AiProv p, const char* key) {
  if (p == AP_POLL) return;
  LittleFS.mkdir("/ai");
  if (!*key) { LittleFS.remove(PFILE[p]); return; }
  File f = LittleFS.open(PFILE[p], "w"); if (f) { f.print(key); f.close(); }
}

static void push(bool me, const String& t) {
  if (nMsg == 14) { for (int i = 0; i < 13; i++) msgs[i] = msgs[i + 1]; nMsg = 13; }
  msgs[nMsg].me = me; msgs[nMsg].text = t; msgs[nMsg].t = millis(); msgs[nMsg].bot = vs.aiBot; nMsg++;
}
const char* aiError() { return err; }
int aiCount() { return nMsg; }
const AiMsg& aiMsg(int i) { return msgs[i]; }
void aiClear() { if (st != AI_BUSY) { nMsg = 0; st = AI_IDLE; } }

// поточний асистент: сервіс і модель (Custom — з налаштувань)
static AiProv curProv() { const AiBot& b = aiBot(vs.aiBot); return b.model[0] ? b.prov : (AiProv)(vs.aiProvider % AP_COUNT); }
static const char* curModel() { const AiBot& b = aiBot(vs.aiBot); return b.model[0] ? b.model : vs.aiModel; }

#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

static void fail(const char* e) { strlcpy(err, e, sizeof err); st = AI_ERROR; vTaskDelete(nullptr); }

static void worker(void*) {
  AiProv p = curProv();
  static const char* const URL[AP_COUNT] = {
    "https://text.pollinations.ai/openai",
    "https://openrouter.ai/api/v1/chat/completions",
    "https://api.groq.com/openai/v1/chat/completions",
    "https://generativelanguage.googleapis.com/v1beta/openai/chat/completions",
    "https://api.mistral.ai/v1/chat/completions"};
  String key = aiGetKey(p);
  if (p != AP_POLL && !key.length()) { fail("Need a free key (Keys)"); return; }
  JsonDocument req;
  req["model"] = curModel();
  req["max_tokens"] = 260;
  JsonArray m = req["messages"].to<JsonArray>();
  JsonObject sys = m.add<JsonObject>(); sys["role"] = "system";
  sys["content"] = "You are an assistant inside GameOS, an OS for a tiny 128x64 handheld console. "
                   "Answer briefly (max 450 characters), plain text without markdown, in the user's language.";
  for (int i = max(0, nMsg - 6); i < nMsg; i++) { JsonObject o = m.add<JsonObject>(); o["role"] = msgs[i].me ? "user" : "assistant"; o["content"] = msgs[i].text; }
  String body; serializeJson(req, body);
  WiFiClientSecure tls; tls.setInsecure();
  HTTPClient http;
  http.setTimeout(30000); http.setConnectTimeout(12000);
  if (!http.begin(tls, URL[p])) { fail("Connection failed"); return; }
  http.addHeader("Content-Type", "application/json");
  if (key.length()) http.addHeader("Authorization", "Bearer " + key);
  int code = http.POST(body);
  if (code != 200) {
    char e[48];
    snprintf(e, sizeof e, code < 0 ? "No connection" : code == 401 || code == 403 ? "Wrong key" : code == 429 ? "Too many requests, wait" : code == 404 ? "Model not found" : "Server error %d", code);
    http.end(); fail(e); return;
  }
  JsonDocument filter; filter["choices"][0]["message"]["content"] = true;
  JsonDocument resp;
  DeserializationError de = deserializeJson(resp, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  const char* ans = resp["choices"][0]["message"]["content"] | "";
  if (de || !*ans) { fail("Empty answer"); return; }
  String a = ans; a.trim();
  if (a.length() > 700) a = a.substring(0, 700) + "...";
  push(false, a);
  st = AI_DONE;
  vTaskDelete(nullptr);
}

AiState aiState() { return st; }
void aiAsk(const char* text) {
  if (st == AI_BUSY) return;
  push(true, text);
  if (WiFi.status() != WL_CONNECTED) { strlcpy(err, "Connect to Wi-Fi first", sizeof err); st = AI_ERROR; return; }
  st = AI_BUSY;
  if (xTaskCreatePinnedToCore(worker, "ai", 12288, nullptr, 1, nullptr, 0) != pdPASS) { strlcpy(err, "Out of memory", sizeof err); st = AI_ERROR; }
}
#else
// Емулятор: «ШІ» відповідає за секунду
static uint32_t askT = 0;
void aiAsk(const char* text) { push(true, text); st = AI_BUSY; askT = millis(); }
AiState aiState() {
  if (st == AI_BUSY && millis() - askT > 1200) {
    char b[200]; snprintf(b, sizeof b, "Привіт! Я %s всередині GameOS. Питай про що завгодно — відповім коротко і по суті.", aiBot(vs.aiBot).name);
    push(false, b); st = AI_DONE;
  }
  return st;
}
#endif
