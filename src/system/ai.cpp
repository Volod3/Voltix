// GameOS — чат зі ШІ (див. ai.h)
#include "../voltix.h"
#include "ai.h"

// AI_CHATS розмов по 14 повідомлень; msgs/nMsg — це завжди поточна розмова
static AiMsg chats[AI_CHATS][14]; static int nMsgs[AI_CHATS]; static uint8_t chatBotIdx[AI_CHATS]; static int curChat = 0;
#define msgs chats[curChat]
#define nMsg nMsgs[curChat]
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
static void chatsLoad();
int aiChatCurrent() { chatsLoad(); return curChat; }
int aiChatMsgCount(int i) { chatsLoad(); return nMsgs[constrain(i, 0, AI_CHATS - 1)]; }
const char* aiChatPreview(int i) { chatsLoad(); i = constrain(i, 0, AI_CHATS - 1); return nMsgs[i] ? chats[i][nMsgs[i] - 1].text.c_str() : ""; }
int aiChatBot(int i) { chatsLoad(); i = constrain(i, 0, AI_CHATS - 1); return nMsgs[i] ? chatBotIdx[i] : vs.aiBot; }
int aiBotCount() { return sizeof BOTS / sizeof BOTS[0]; }
const AiBot& aiBot(int i) { return BOTS[constrain(i, 0, aiBotCount() - 1)]; }

static const char* const PNAME[AP_COUNT] = {"Pollinations", "OpenRouter", "Groq", "Google", "Mistral"};
static const char* const PFILE[AP_COUNT] = {"/ai/pollinations.key", "/ai/openrouter.key", "/ai/groq.key", "/ai/google.key", "/ai/mistral.key"};
static const char* const PHINT[AP_COUNT] = {"enter.pollinations.ai", "openrouter.ai/keys", "console.groq.com/keys", "aistudio.google.com", "console.mistral.ai"};
const char* aiProvName(AiProv p) { return PNAME[p % AP_COUNT]; }
const char* aiProvKeyHint(AiProv p) { return PHINT[p % AP_COUNT]; }
String aiGetKey(AiProv p) {
  String k;
  File f = LittleFS.open(PFILE[p], "r");
  if (f) { k = f.readStringUntil('\n'); k.trim(); f.close(); }
  if (!k.length() && p == AP_OPENROUTER) k = vs.aiKey;            // старе поле з v4.1
  if (!k.length() && LittleFS.exists("/ai_key.txt") && p == (AiProv)vs.aiProvider) { File g = LittleFS.open("/ai_key.txt", "r"); k = g.readStringUntil('\n'); k.trim(); g.close(); }
  return k;
}
bool aiHasKey(AiProv p) { return aiGetKey(p).length() > 0; }
void aiSetKey(AiProv p, const char* key) {
  LittleFS.mkdir("/ai");
  if (!*key) { LittleFS.remove(PFILE[p]); return; }
  File f = LittleFS.open(PFILE[p], "w"); if (f) { f.print(key); f.close(); }
}


// ── Збереження розмов: /ai/chats.txt ─────────────────────────────────────────
// Рядки: "V1 <поточна розмова>", "C <розмова> <асистент>", "M <1=моє|0=відповідь> <текст>" (\n і \\ екрануються).
// Пишемо з головного потоку, коли ШІ не відповідає (через прапорець), через тимчасовий файл.
static bool loaded = false, dirtyChats = false;
static void markDirty() { dirtyChats = true; }
static String esc(const String& t) { String o; o.reserve(t.length() + 8); for (unsigned i = 0; i < t.length(); i++) { char c = t[i]; if (c == '\\') o += "\\\\"; else if (c == '\n') o += "\\n"; else if (c != '\r') o += c; } return o; }
static String unesc(const char* t) { String o; for (; *t; t++) { if (*t == '\\' && t[1]) { t++; o += (*t == 'n') ? '\n' : *t; } else o += *t; } return o; }
static void chatsLoad() {
  if (loaded) return;
  loaded = true;
  File f = LittleFS.open("/ai/chats.txt", "r");
  if (!f) return;
  int ci = -1; int cur = 0;
  while (f.available()) {
    String l = f.readStringUntil('\n'); l.trim();
    if (l.startsWith("V1 ")) cur = constrain(l.substring(3).toInt(), 0, AI_CHATS - 1);
    else if (l.startsWith("C ")) {
      ci = l.substring(2).toInt(); if (ci < 0 || ci >= AI_CHATS) ci = -1;
      int sp = l.indexOf(' ', 2); if (ci >= 0 && sp > 0) chatBotIdx[ci] = constrain(l.substring(sp + 1).toInt(), 0, aiBotCount() - 1);
    } else if (l.startsWith("M ") && ci >= 0 && nMsgs[ci] < 14 && l.length() > 4) {
      AiMsg& m = chats[ci][nMsgs[ci]++];
      m.me = l[2] == '1'; m.text = unesc(l.c_str() + 4); m.t = millis() - 2000; m.bot = chatBotIdx[ci];
    }
  }
  f.close();
  curChat = cur;
  if (nMsgs[curChat]) vs.aiBot = chatBotIdx[curChat];
}
static void chatsSave() {
  dirtyChats = false;
  if (LittleFS.totalBytes() - LittleFS.usedBytes() < 12000) return;
  LittleFS.mkdir("/ai");
  File f = LittleFS.open("/ai/chats.tmp", "w");
  if (!f) return;
  f.printf("V1 %d\n", curChat);
  for (int c = 0; c < AI_CHATS; c++) {
    if (!nMsgs[c]) continue;
    f.printf("C %d %d\n", c, chatBotIdx[c]);
    for (int i = 0; i < nMsgs[c]; i++) { f.print(chats[c][i].me ? "M 1 " : "M 0 "); f.print(esc(chats[c][i].text)); f.print('\n'); }
  }
  f.close();
  LittleFS.remove("/ai/chats.txt");
  LittleFS.rename("/ai/chats.tmp", "/ai/chats.txt");
}
static void persistTick() { chatsLoad(); if (dirtyChats && st != AI_BUSY) chatsSave(); }

static void push(bool me, const String& t) {
  chatsLoad();
  if (nMsg == 14) { for (int i = 0; i < 13; i++) msgs[i] = msgs[i + 1]; nMsg = 13; }
  msgs[nMsg].me = me; msgs[nMsg].text = t; msgs[nMsg].t = millis(); msgs[nMsg].bot = vs.aiBot; chatBotIdx[curChat] = vs.aiBot; nMsg++;
  markDirty();
}
const char* aiError() { return err; }
int aiCount() { chatsLoad(); return nMsg; }
const AiMsg& aiMsg(int i) { chatsLoad(); return msgs[i]; }
void aiClear() { chatsLoad(); if (st != AI_BUSY) { nMsg = 0; st = AI_IDLE; markDirty(); } }
bool aiChatSwitch(int i) {
  if (st == AI_BUSY || i < 0 || i >= AI_CHATS) return false;
  chatsLoad(); curChat = i; st = AI_IDLE; err[0] = 0; markDirty();
  if (nMsg) vs.aiBot = chatBotIdx[i];          // розмова пам'ятає свого асистента
  return true;
}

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
    "https://gen.pollinations.ai/v1/chat/completions",
    "https://openrouter.ai/api/v1/chat/completions",
    "https://api.groq.com/openai/v1/chat/completions",
    "https://generativelanguage.googleapis.com/v1beta/openai/chat/completions",
    "https://api.mistral.ai/v1/chat/completions"};
  String key = aiGetKey(p);
  if (!key.length()) { fail(p == AP_POLL ? "Pollinations needs a key (Keys)" : "Need a free key (Keys)"); return; }
  JsonDocument req;
  req["model"] = curModel();
  req["max_tokens"] = 360;
  JsonArray m = req["messages"].to<JsonArray>();
  JsonObject sys = m.add<JsonObject>(); sys["role"] = "system";
  sys["content"] = "You are an assistant inside GameOS, an OS for a tiny 128x64 handheld console. "
                   "Answer briefly (max 500 characters), plain text without markdown, in the user's language. "
                   "For math write formulas in simple LaTeX without dollar signs: \\frac{a}{b}, x^{2}, x_{1}, \\sqrt{x}, \\cdot. "
                   "When solving, put each step on its own line.";
  for (int i = max(0, nMsg - 6); i < nMsg; i++) { JsonObject o = m.add<JsonObject>(); o["role"] = msgs[i].me ? "user" : "assistant"; o["content"] = msgs[i].text; }
  String body; serializeJson(req, body);
  if (ESP.getMaxAllocHeap() < 30000) { fail("Low memory: close Bluetooth"); return; }
  WiFiClientSecure tls; tls.setInsecure();
  HTTPClient http;
  http.setTimeout(30000); http.setConnectTimeout(12000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setReuse(false);
  if (!http.begin(tls, URL[p])) { fail("Connection failed"); return; }
  http.addHeader("Content-Type", "application/json");
  if (key.length()) http.addHeader("Authorization", "Bearer " + key);
  int code = http.POST(body);
  if (code != 200) {
    char e[48];
    snprintf(e, sizeof e, code < 0 ? "Net error %d, heap %uK" : code == 401 || code == 403 ? "Wrong key" : code == 429 ? "Too many requests, wait" : code == 404 ? "Model not found" : "Server error %d", code, (unsigned)(ESP.getMaxAllocHeap() / 1024));
    http.end(); fail(e); return;
  }
  JsonDocument filter; filter["choices"][0]["message"]["content"] = true;
  JsonDocument resp;
  DeserializationError de = deserializeJson(resp, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  const char* ans = resp["choices"][0]["message"]["content"] | "";
  if (de || !*ans) { fail("Empty answer"); return; }
  String a = ans; a.trim();
  if (a.length() > 900) a = a.substring(0, 900) + "...";
  push(false, a);
  st = AI_DONE;
  vTaskDelete(nullptr);
}

AiState aiState() { persistTick(); return st; }
void aiAsk(const char* text) {
  if (st == AI_BUSY) return;
  push(true, text);
  if (WiFi.status() != WL_CONNECTED) { strlcpy(err, "Connect to Wi-Fi first", sizeof err); st = AI_ERROR; return; }
  st = AI_BUSY;
  // TLS потребує великих суцільних блоків пам'яті. Якщо їх мало, а Bluetooth увімкнений і ні з чим
  // не з'єднаний — вимикаємо його (звільняє десятки КБ) і пробуємо ще раз.
  extern bool btEnabled(); extern bool btConnected(); extern void btSetEnabled(bool on);
  if (ESP.getMaxAllocHeap() < 52000 && btEnabled() && !btConnected()) btSetEnabled(false);
  BaseType_t ok = xTaskCreatePinnedToCore(worker, "ai", 12288, nullptr, 1, nullptr, 0);
  if (ok != pdPASS && btEnabled() && !btConnected()) { btSetEnabled(false); ok = xTaskCreatePinnedToCore(worker, "ai", 12288, nullptr, 1, nullptr, 0); }
  if (ok != pdPASS) { snprintf(err, sizeof err, "Low memory (%uK free)", (unsigned)(ESP.getMaxAllocHeap() / 1024)); st = AI_ERROR; }
}
#else
// Емулятор: «ШІ» відповідає за секунду
static uint32_t askT = 0;
void aiAsk(const char* text) { push(true, text); st = AI_BUSY; askT = millis(); }
AiState aiState() {
  persistTick();
  if (st == AI_BUSY && millis() - askT > 1200) {
    char b[200]; snprintf(b, sizeof b, "Привіт! Я %s всередині GameOS. Питай про що завгодно — відповім коротко і по суті.", aiBot(vs.aiBot).name);
    push(false, b); st = AI_DONE;
  }
  return st;
}
#endif
