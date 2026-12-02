// GameOS — чат зі ШІ (див. ai.h)
#include "../voltix.h"
#include "ai.h"

static AiMsg msgs[12]; static int nMsg = 0;
static volatile AiState st = AI_IDLE;
static char err[48] = "";

static const char* const PROV[3] = {"Pollinations", "OpenRouter", "Groq"};
// Безкоштовні моделі (списки сервісів змінюються — у налаштуваннях можна вписати свою)
static const char* const M_POLL[] = {"openai", "mistral", "deepseek", "qwen-coder"};
static const char* const M_OR[] = {"meta-llama/llama-3.3-70b-instruct:free", "deepseek/deepseek-chat-v3-0324:free", "google/gemma-3-27b-it:free", "mistralai/mistral-small-3.2-24b-instruct:free"};
static const char* const M_GROQ[] = {"llama-3.1-8b-instant", "llama-3.3-70b-versatile", "gemma2-9b-it"};
const char* aiProviderName(int p) { return PROV[p % 3]; }
int aiModelCount(int p) { return p == 0 ? 4 : p == 1 ? 4 : 3; }
const char* aiModelName(int p, int i) { return p == 0 ? M_POLL[i % 4] : p == 1 ? M_OR[i % 4] : M_GROQ[i % 3]; }

static void push(bool me, const String& t) {
  if (nMsg == 12) { for (int i = 0; i < 11; i++) msgs[i] = msgs[i + 1]; nMsg = 11; }
  msgs[nMsg].me = me; msgs[nMsg].text = t; nMsg++;
}
const char* aiError() { return err; }
int aiCount() { return nMsg; }
const AiMsg& aiMsg(int i) { return msgs[i]; }
void aiClear() { if (st != AI_BUSY) { nMsg = 0; st = AI_IDLE; } }

#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

static void worker(void*) {
  const char* url = vs.aiProvider == 1 ? "https://openrouter.ai/api/v1/chat/completions"
                  : vs.aiProvider == 2 ? "https://api.groq.com/openai/v1/chat/completions"
                  : "https://text.pollinations.ai/openai";
  String key = vs.aiKey;
  if (!key.length() && LittleFS.exists("/ai_key.txt")) { File f = LittleFS.open("/ai_key.txt", "r"); key = f.readStringUntil('\n'); key.trim(); f.close(); }
  if (vs.aiProvider && !key.length()) { strlcpy(err, "Need a free API key", sizeof err); st = AI_ERROR; vTaskDelete(nullptr); return; }
  // запит у форматі OpenAI: системна підказка + останні повідомлення
  JsonDocument req;
  req["model"] = vs.aiModel;
  req["max_tokens"] = 220;
  JsonArray m = req["messages"].to<JsonArray>();
  JsonObject sys = m.add<JsonObject>(); sys["role"] = "system";
  sys["content"] = "You are the assistant inside GameOS on a tiny 128x64 handheld console. Answer short (max 400 characters), plain text without markdown, in the user's language.";
  int from = max(0, nMsg - 6);
  for (int i = from; i < nMsg; i++) { JsonObject o = m.add<JsonObject>(); o["role"] = msgs[i].me ? "user" : "assistant"; o["content"] = msgs[i].text; }
  String body; serializeJson(req, body);
  WiFiClientSecure tls; tls.setInsecure();
  HTTPClient http;
  http.setTimeout(30000); http.setConnectTimeout(12000);
  if (!http.begin(tls, url)) { strlcpy(err, "Connection failed", sizeof err); st = AI_ERROR; vTaskDelete(nullptr); return; }
  http.addHeader("Content-Type", "application/json");
  if (key.length()) http.addHeader("Authorization", "Bearer " + key);
  int code = http.POST(body);
  if (code != 200) {
    snprintf(err, sizeof err, code < 0 ? "No connection" : code == 401 ? "Wrong API key" : code == 429 ? "Too many requests, wait" : "Server error %d", code);
    http.end(); st = AI_ERROR; vTaskDelete(nullptr); return;
  }
  JsonDocument filter; filter["choices"][0]["message"]["content"] = true;
  JsonDocument resp;
  DeserializationError de = deserializeJson(resp, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  const char* ans = resp["choices"][0]["message"]["content"] | "";
  if (de || !*ans) { strlcpy(err, "Empty answer", sizeof err); st = AI_ERROR; vTaskDelete(nullptr); return; }
  String a = ans; a.trim();
  if (a.length() > 600) a = a.substring(0, 600) + "...";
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
  if (st == AI_BUSY && millis() - askT > 1200) { push(false, "Привіт! Я ШІ всередині GameOS. Питай про що завгодно — відповім коротко."); st = AI_DONE; }
  return st;
}
#endif
