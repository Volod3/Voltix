// GameOS — чат зі ШІ (див. ai.h)
#include "../voltix.h"
#include "ai.h"
#include "board.h"
#include "net.h"
#include "icons.h"

struct Msg { bool me; uint8_t bot; uint32_t t; char* text; };
static Msg* chats = nullptr;                             // AI_CHATS × AI_MSGS
static int nMsgs[AI_CHATS]; static uint8_t chatBotIdx[AI_CHATS]; static int curChat = 0;
#define nMsg nMsgs[curChat]
static inline Msg& at(int c, int i) { return chats[c * AI_MSGS + i]; }
static volatile AiState st = AI_IDLE;
static char err[48] = "";

static const AiBot BOTS[] = {
  {"Assistant", "free, no key needed",  ICON_BOT,      LOGO_BOT,      AP_FREE,    "openai"},
  {"ChatGPT",   "OpenAI, Groq key",     ICON_GPT,      LOGO_GPT,      AP_GROQ,    "openai/gpt-oss-120b"},
  {"Gemini",    "Google key",           ICON_GEMINI,   LOGO_GEMINI,   AP_GOOGLE,  "gemini-flash-latest"},
  {"DeepSeek",  "Pollinations key",     ICON_DEEPSEEK, LOGO_DEEPSEEK, AP_POLL,    "deepseek"},
  {"Llama",     "Meta, Groq key",       ICON_LLAMA,    LOGO_LLAMA,    AP_GROQ,    "llama-3.3-70b-versatile"},
  {"Mistral",   "Mistral key",          ICON_MISTRAL,  LOGO_MISTRAL,  AP_MISTRAL, "mistral-small-latest"},
  {"Qwen",      "Alibaba, Groq key",    ICON_QWEN,     LOGO_QWEN,     AP_GROQ,    "qwen/qwen3.8-27b"},
  {"Custom",    "your service + model", ICON_CHAT,     LOGO_CUSTOM,     AP_POLL,    ""},
};
int aiBotCount() { return sizeof BOTS / sizeof BOTS[0]; }
const AiBot& aiBot(int i) { return BOTS[constrain(i, 0, aiBotCount() - 1)]; }

struct Prov { const char* name; const char* file; const char* hint; const char* host; const char* path; };
static const Prov PROV[AP_COUNT] = {
  {"Pollinations", "/ai/pollinations.key", "enter.pollinations.ai", "gen.pollinations.ai", "/v1/chat/completions"},
  {"OpenRouter",   "/ai/openrouter.key",   "openrouter.ai/keys",    "openrouter.ai", "/api/v1/chat/completions"},
  {"Groq",         "/ai/groq.key",         "console.groq.com/keys", "api.groq.com", "/openai/v1/chat/completions"},
  {"Google",       "/ai/google.key",       "aistudio.google.com",   "generativelanguage.googleapis.com", "/v1beta/openai/chat/completions"},
  {"Mistral",      "/ai/mistral.key",      "console.mistral.ai",    "api.mistral.ai", "/v1/chat/completions"},
  {"Free",         "",                     "no key needed",         "text.pollinations.ai", "/openai"},
};
const char* aiProvName(AiProv p) { return PROV[p % AP_COUNT].name; }
const char* aiProvKeyHint(AiProv p) { return PROV[p % AP_COUNT].hint; }
bool aiNeedsKey(AiProv p) { return p != AP_FREE; }

// ── Ключі ────────────────────────────────────────────────────────────────────
static uint8_t keyKnown = 0, keyHas = 0;                 // біт на сервіс: раніше кожен кадр списку читав файли ключів
String aiGetKey(AiProv p) {
  String k;
  if (p >= AP_FREE) return k;
  File f = LittleFS.open(PROV[p].file, "r");
  if (f) { k = f.readStringUntil('\n'); k.trim(); f.close(); }
  if (!k.length() && p == AP_OPENROUTER) k = vs.aiKey;            // старе поле з v4.1
  if (!k.length() && p == (AiProv)vs.aiProvider && LittleFS.exists("/ai_key.txt")) { File g = LittleFS.open("/ai_key.txt", "r"); k = g.readStringUntil('\n'); k.trim(); g.close(); }
  return k;
}
bool aiHasKey(AiProv p) {
  if (!aiNeedsKey(p)) return true;
  static uint32_t t = 0; if (millis() - t > 3000) { t = millis(); keyKnown = 0; }   // ключ могли щойно залити через веб-меню
  if (!(keyKnown >> p & 1)) { keyKnown |= 1 << p; if (aiGetKey(p).length()) keyHas |= 1 << p; else keyHas &= ~(1 << p); }
  return keyHas >> p & 1;
}
void aiSetKey(AiProv p, const char* key) {
  if (p >= AP_FREE) return;
  keyKnown = 0; LittleFS.mkdir("/ai");
  if (!*key) { LittleFS.remove(PROV[p].file); return; }
  File f = LittleFS.open(PROV[p].file, "w"); if (f) { f.print(key); f.close(); }
}

// ── Розмови ──────────────────────────────────────────────────────────────────
static bool loaded = false, dirtyChats = false; static uint32_t dirtyT = 0;
static void markDirty() { dirtyChats = true; dirtyT = millis(); }
static void chatsLoad();

static char* dupText(const char* s, size_t n) { char* p = (char*)bigAlloc(n + 1); if (p) { memcpy(p, s, n); p[n] = 0; } return p; }
static void addTo(int c, bool me, uint8_t bot, uint32_t t, const char* s, size_t n) {
  int& k = nMsgs[c];
  if (k == AI_MSGS) { free(at(c, 0).text); memmove(&at(c, 0), &at(c, 1), sizeof(Msg) * (AI_MSGS - 1)); k--; }
  char* d = dupText(s, n); if (!d) return;
  at(c, k++) = {me, bot, t, d};
}
static void push(bool me, const char* s) {
  chatsLoad(); if (!chats) return;
  chatBotIdx[curChat] = vs.aiBot;
  addTo(curChat, me, vs.aiBot, millis(), s, strlen(s)); markDirty();
}

// Файл /ai/chats.txt: "V2 <поточна>", "C <розмова> <асистент>", "M <1=моє|0=відповідь> <текст>" (\n і \\ екрануються)
static void chatsLoad() {
  if (loaded) return;
  loaded = true;
  chats = (Msg*)bigCalloc(sizeof(Msg) * AI_CHATS * AI_MSGS); if (!chats) return;
  File f = LittleFS.open("/ai/chats.txt", "r"); if (!f) return;
  const size_t CAP = AI_TEXT * 2 + 64; char* l = (char*)bigAlloc(CAP); if (!l) { f.close(); return; }
  int ci = -1, cur = 0, shift = 0; uint32_t now = millis();
  while (f.available()) {
    size_t n = f.readBytesUntil('\n', l, CAP - 1); l[n] = 0;
    if (l[0] == 'V') { shift = l[1] == '1' ? 1 : 0; cur = constrain(atoi(l + 3), 0, AI_CHATS - 1); }   // V1: списку асистентів бракувало першого
    else if (l[0] == 'C') { char* e; ci = strtol(l + 2, &e, 10); if (ci < 0 || ci >= AI_CHATS) ci = -1; else chatBotIdx[ci] = constrain((int)strtol(e, nullptr, 10) + shift, 0, aiBotCount() - 1); }
    else if (l[0] == 'M' && ci >= 0 && n > 4) {
      char* o = l + 4; for (char* s = l + 4; *s; s++) { if (*s == '\\' && s[1]) { s++; *o++ = *s == 'n' ? '\n' : *s; } else if (*s != '\r') *o++ = *s; } *o = 0;
      addTo(ci, l[2] == '1', chatBotIdx[ci], now - 5000, l + 4, o - (l + 4));
    }
  }
  free(l); f.close(); curChat = cur;
  if (nMsg) vs.aiBot = chatBotIdx[curChat];
}
static void writeEsc(File& f, const char* t) {
  char b[256]; size_t n = 0;
  for (; *t; t++) {
    if (*t == '\\' || *t == '\n') { b[n++] = '\\'; b[n++] = *t == '\n' ? 'n' : '\\'; } else b[n++] = *t;
    if (n > 250) { f.write((uint8_t*)b, n); n = 0; }
  }
  f.write((uint8_t*)b, n);
}
static void chatsSave() {
  dirtyChats = false;
  if (!chats || fsFreeCached() < 12000) return;
  LittleFS.mkdir("/ai");
  File f = LittleFS.open("/ai/chats.tmp", "w"); if (!f) return;
  f.printf("V2 %d\n", curChat);
  for (int c = 0; c < AI_CHATS; c++) {
    if (!nMsgs[c]) continue;
    f.printf("C %d %d\n", c, chatBotIdx[c]);
    for (int i = 0; i < nMsgs[c]; i++) { f.print(at(c, i).me ? "M 1 " : "M 0 "); writeEsc(f, at(c, i).text); f.print('\n'); }
  }
  f.close();
  LittleFS.remove("/ai/chats.txt"); LittleFS.rename("/ai/chats.tmp", "/ai/chats.txt");
}

int aiChatCurrent() { chatsLoad(); return curChat; }
int aiChatMsgCount(int i) { chatsLoad(); return nMsgs[constrain(i, 0, AI_CHATS - 1)]; }
const char* aiChatPreview(int i) { chatsLoad(); i = constrain(i, 0, AI_CHATS - 1); return nMsgs[i] ? at(i, 0).text : ""; }
int aiChatBot(int i) { chatsLoad(); i = constrain(i, 0, AI_CHATS - 1); return nMsgs[i] ? chatBotIdx[i] : vs.aiBot; }
const char* aiError() { return err; }
int aiCount() { chatsLoad(); return nMsg; }
AiMsg aiMsg(int i) { chatsLoad(); if (!chats || i < 0 || i >= nMsg) return {false, 0, 0, ""}; const Msg& m = at(curChat, i); return {m.me, m.bot, m.t, m.text}; }
void aiClear() {
  chatsLoad(); if (st == AI_BUSY || !chats) return;
  for (int i = 0; i < nMsg; i++) { free(at(curChat, i).text); at(curChat, i).text = nullptr; }
  nMsg = 0; st = AI_IDLE; markDirty();
}
bool aiChatSwitch(int i) {
  if (st == AI_BUSY || i < 0 || i >= AI_CHATS) return false;
  chatsLoad(); curChat = i; st = AI_IDLE; err[0] = 0; markDirty();
  if (nMsg) vs.aiBot = chatBotIdx[i];          // розмова пам'ятає свого асистента
  return true;
}

// поточний асистент: сервіс і модель (Custom — з налаштувань)
static AiProv curProv() { const AiBot& b = aiBot(vs.aiBot); return b.model[0] ? b.prov : (AiProv)(vs.aiProvider % AP_COUNT); }
static const char* curModel() { const AiBot& b = aiBot(vs.aiBot); return b.model[0] ? b.model : vs.aiModel; }

// ── Відповідь, що пишеться зараз ─────────────────────────────────────────────
// Пише лише фонова задача (спершу текст, потім довжина), читає лише головний потік.
static char* live = nullptr; static volatile uint32_t liveLen = 0;
static volatile bool workDone = false, workFail = false, stopReq = false;
static bool liveInit() { if (!live) live = (char*)bigAlloc(AI_TEXT + 8); if (live) live[0] = 0; liveLen = 0; return live; }
static void liveAdd(const char* s) {
  uint32_t n = liveLen;
  while (*s && n < AI_TEXT) { if (!n && isspace((uint8_t)*s)) { s++; continue; } live[n++] = *s++; }
  while (n >= AI_TEXT && n && (live[n - 1] & 0xC0) == 0x80) n--;   // не різати літеру UTF-8 навпіл
  live[n] = 0; liveLen = n;
}
static void failMsg(const char* e) { strlcpy(err, e, sizeof err); workFail = true; }

const char* aiLive() { return st == AI_BUSY && live ? live : ""; }
void aiCancel() { if (st == AI_BUSY) stopReq = true; }

// ШІ любить розмітку Markdown — на маленькому екрані зірочки й решітки лише заважають
void aiClean(char* s) {
  char* o = s; bool bol = true;
  for (char* p = s; *p; p++) {
    if (*p == '\r') continue;
    if (*p == '*' && p[1] == '*') { p++; continue; }
    if (*p == '`') continue;
    if (bol && *p == '#') { while (*p == '#') p++; while (*p == ' ') p++; p--; continue; }
    if (bol && *p == '*' && p[1] == ' ') { *o++ = '-'; bol = false; continue; }
    if (*p == '\n' && o - s >= 2 && o[-1] == '\n' && o[-2] == '\n') continue;
    bol = *p == '\n'; *o++ = *p;
  }
  while (o > s && isspace((uint8_t)o[-1])) o--;
  *o = 0;
}

// ── Помічник: вийняти з відповіді програму й команди ─────────────────────────
static char* appCode = nullptr; static char appName[25] = ""; static char cmdQ[4][120]; static int cmdN = 0, cmdI = 0;
const char* aiPendingApp() { return appCode; }
const char* aiPendingAppName() { return appName; }
void aiPendingAppDone() { free(appCode); appCode = nullptr; }
bool aiPendingCmd(char* o, size_t n) { if (cmdI >= cmdN) return false; strlcpy(o, cmdQ[cmdI++], n); return true; }
void aiNote(const char* t) { if (st != AI_BUSY && *t) { push(false, t); if (nMsg) at(curChat, nMsg - 1).t = millis(); } }
static void takeActions(char* s) {
  aiPendingAppDone(); cmdN = cmdI = 0; if (!vs.aiAgent || !HAS_PSRAM) return;
  char* bare = strstr(s, "```") ? nullptr : strstr(s, "--[[");            // деякі моделі шлють код без огорожі ```
  for (char* a = bare ? bare : strstr(s, "```"); a; a = strstr(a, "```")) {
    char* body = bare ? bare : strchr(a, '\n'); if (!body) break; if (!bare) body++; char* e = strstr(body, "```"); size_t n = e ? e - body : strlen(body);
    if (bare) { char* last = nullptr; for (char* q = body; (q = strstr(q, "\nend")); q += 4) last = q; if (last) n = last + 4 - body; }      // після коду міг бути текст
    bool isApp = false; for (const char* k : {"function draw", "function update", "GameOS app"}) { char* f = strstr(body, k); if (f && f < body + n) isApp = true; }
    if (!isApp || appCode) { a = e ? e + 3 : body + n; if (!e) break; continue; }
    char* h = strstr(body, "--[["); if (h && h < body + n) { n -= h - body; body = h; }
    String head = "--[[ GameOS app\n";                            // шапку складаємо самі: дозволи — за функціями, які код справді кличе
    static const struct { const char* fn; const char* perm; } P[] = {{"battery(", "sensors"}, {"temperature(", "sensors"}, {"tilt(", "sensors"}, {"pin_", "pins"}, {"led(", "pins"}, {"file_", "files"}, {"http_", "net"}, {"online(", "net"}, {"function background", "background"}};
    char old = body[n]; body[n] = 0; for (auto& p : P) if (strstr(body, p.fn) && head.indexOf(p.perm) < 0) { head += "needs = "; head += p.perm; head += "\n"; } body[n] = old;
    if (h) { const char* nl = (const char*)memchr(body, '\n', n); if (nl) { n -= nl + 1 - body; body += nl + 1 - body; } } else head += "name = AI app\n]]\n";
    const size_t hn = head.length(); appCode = (char*)bigAlloc(hn + n + 2); if (!appCode) return; memcpy(appCode, head.c_str(), hn); memcpy(appCode + hn, body, n); appCode[hn + n] = 0;
    strcpy(appName, "AI app"); if (char* q = strstr(appCode, "name")) { q += 4; while (*q == ' ' || *q == '=') q++; int k = 0; while (*q && *q != '\n' && *q != '\r' && k < 24) appName[k++] = strchr("/\\:*?\"<>|", *q) ? '_' : *q, q++; while (k && appName[k - 1] == ' ') k--; appName[k] = 0; while (k && (uint8_t)appName[k - 1] >= 0xC0) appName[--k] = 0; if (!k) strcpy(appName, "AI app"); }
    char note[60]; int k = snprintf(note, sizeof note, "[app: %s]%s", appName, e || bare ? "" : " (cut off)"); char* tail = e ? e + 3 : bare ? body + n : a + strlen(a);
    if (!e && !(bare && strstr(appCode, "function draw") && strlen(s) < AI_TEXT - 8)) aiPendingAppDone();                                  // не дописав до кінця — такий код лише зламається
    size_t tl = strlen(tail); if ((size_t)(tail - a) >= (size_t)k) { memcpy(a, note, k); memmove(a + k, tail, tl + 1); a += k; } else break;
  }
  for (char* p = s; p && *p && cmdN < 4;) { char* e = strchr(p, '\n'); size_t n = e ? e - p : strlen(p); const char* c = p; while (*c == ' ' || *c == '`') c++; if (c[0] == '$' && c[1] == ' ' && n - (c - p) > 2) { size_t m = min(n - (size_t)(c - p) - 2, sizeof cmdQ[0] - 1); memcpy(cmdQ[cmdN], c + 2, m); cmdQ[cmdN][m] = 0; for (char* q = cmdQ[cmdN]; *q; q++) if (*q == '`' || *q == '\r') *q = ' '; cmdN++; } p = e ? e + 1 : nullptr; }
}
bool aiAskFix(const char* path, const char* error) {
  if (st == AI_BUSY) { uiToast("AI is busy", ICON_CHAT); return false; }
  char b[260]; snprintf(b, sizeof b, "Fix my app %s\nError: %s", path, error); aiAsk(b); return true;
}

static void finish() {                                   // головний потік: задача завершилась
  if (live) takeActions(live);
  if (live) aiClean(live);
  bool have = live && live[0];
  if (have) { push(false, live); if (nMsg) at(curChat, nMsg - 1).t = millis() - 2000; }   // бульбашка вже на екрані — вдруге не виїжджає
  st = workFail && !have ? AI_ERROR : have || stopReq ? AI_DONE : AI_ERROR;
  if (st == AI_ERROR && !err[0]) strlcpy(err, "Empty answer", sizeof err);
  if (live) live[0] = 0; liveLen = 0; workDone = false; stopReq = false;
}

#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>

struct Job { AiProv prov; char* body; size_t len; String key; };

// Рядок у JSON; b росте в PSRAM
struct Out {
  char* b = nullptr; size_t n = 0, cap = 0;
  bool room(size_t k) { if (n + k < cap) return true; size_t c = max(cap * 2, n + k + 512); char* p = (char*)bigAlloc(c); if (!p) return false; if (b) { memcpy(p, b, n); free(b); } b = p; cap = c; return true; }
  void raw(const char* s) { size_t k = strlen(s); if (room(k + 1)) { memcpy(b + n, s, k + 1); n += k; } }
  void str(const char* s) {
    raw("\"");
    for (; *s; s++) {
      if (!room(8)) return;
      uint8_t c = *s;
      if (c == '"' || c == '\\') { b[n++] = '\\'; b[n++] = c; } else if (c == '\n') { b[n++] = '\\'; b[n++] = 'n'; } else if (c >= 0x20) b[n++] = c;
    }
    raw("\"");
  }
};

static const struct { int tokens; const char* say; } STYLE[3] = {
  {260, "Answer very briefly: 1-3 short sentences, at most 250 characters."},
  {500, "Answer briefly, at most 600 characters."},
  {1300, "Answer in detail but compactly, at most 2200 characters."}};

#if HAS_PSRAM
#include "ai_guide.h"
#endif
// Мова останнього запитання: слабкі моделі плутають українську з польською чи російською, тож кажемо прямо
static const char* askLang() {
  const char* q = nullptr; for (int i = nMsg - 1; i >= 0 && !q; i--) if (at(curChat, i).me) q = at(curChat, i).text;
  bool cyr = false, ru = false; for (const uint8_t* s = (const uint8_t*)q; s && *s; s++) if (*s == 0xD0 || *s == 0xD1) { cyr = true; uint8_t n = s[1]; if (*s == 0xD1 && (n == 0x8B || n == 0x8D || n == 0x8A || n == 0x91)) ru = true; if ((*s == 0xD1 && (n == 0x96 || n == 0x97 || n == 0x94)) || (*s == 0xD0 && (n == 0x86 || n == 0x87 || n == 0x84))) return "Ukrainian"; }
  return ru ? "Russian" : cyr ? "Ukrainian" : nullptr;
}
static bool buildBody(Job& j) {
  Out o; char b[160]; const auto& sty = STYLE[vs.aiStyle > 2 ? 0 : vs.aiStyle];
  o.raw("{\"model\":"); o.str(curModel()); snprintf(b, sizeof b, ",\"stream\":true,\"max_tokens\":%d,\"messages\":[{\"role\":\"system\",\"content\":", vs.aiAgent && HAS_PSRAM ? 2600 : sty.tokens + 200); o.raw(b);
  String sys = "You are a friendly assistant inside GameOS, an OS for a tiny handheld console with a 128x64 screen. ";
  const bool agent = vs.aiAgent && HAS_PSRAM;
  sys += sty.say; if (agent) sys += " The length limit does not apply to code.";
  sys += " Plain text only (code only as described below): no markdown, no tables, no emoji. Reply in the user's language. "
         "For math write formulas in simple LaTeX without dollar signs: \\frac{a}{b}, x^{2}, x_{1}, \\sqrt{x}, \\cdot. When solving, put each step on its own line.";
  if (netTimeValid()) { time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm); static const char* const WD[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};   // strftime() важить 3 КБ швидкої пам'яті
    snprintf(b, sizeof b, " Now it is %s, %d-%02d-%02d %02d:%02d.", WD[tm.tm_wday % 7], tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min); sys += b; }
#if HAS_PSRAM
  if (agent) sys += AI_GUIDE;
#endif
  if (const char* l = askLang()) { sys += " IMPORTANT: the user writes in "; sys += l; sys += ". Write your whole answer in "; sys += l; sys += "."; }
  o.str(sys.c_str()); o.raw("}");
  for (int i = max(0, nMsg - (HAS_PSRAM ? 12 : 6)); i < nMsg; i++) { o.raw(at(curChat, i).me ? ",{\"role\":\"user\",\"content\":" : ",{\"role\":\"assistant\",\"content\":"); 
    const char* tx = at(curChat, i).text; const char* fx = i == nMsg - 1 && at(curChat, i).me && !strncmp(tx, "Fix my app /apps/", 17) ? tx + 11 : nullptr;
    if (!fx) o.str(tx);
    else {                                                 // «виправ»: до запитання додаємо сам код програми
      String s = tx, p = String(fx).substring(0, String(fx).indexOf('\n')); s += "\nReturn the whole corrected app. Its code:\n";
      File f = LittleFS.open(p.c_str()); if (f && f.size() < 9000) { char c[129]; int n; while ((n = f.read((uint8_t*)c, 128)) > 0) { c[n] = 0; s += c; } } o.str(s.c_str());
    }
    o.raw("}"); }
  o.raw("]}");
  j.body = o.b; j.len = o.n;
  return o.b && o.n + 1 <= o.cap;
}

// Читання відповіді: HTTP/1.1 із chunked-передачею, рядок за рядком
struct Reader {
  WiFiClientSecure& c; bool chunked = false; int32_t left = -1; bool end = false; uint32_t t0 = millis();
  uint8_t buf[512]; int have = 0, pos = 0;
  Reader(WiFiClientSecure& cl) : c(cl) {}
  int rawByte() {
    while (pos >= have) {
      if (stopReq || millis() - t0 > 45000) return -1;
      int a = c.available();
      if (a > 0) { have = c.read(buf, min(a, (int)sizeof buf)); pos = 0; if (have <= 0) { have = 0; return -1; } break; }
      if (!c.connected()) return -1;
      vTaskDelay(pdMS_TO_TICKS(8));
    }
    return buf[pos++];
  }
  int rawLine(char* o, int cap) { int n = 0; for (;;) { int v = rawByte(); if (v < 0) return n ? n : -1; if (v == '\n') break; if (v != '\r' && n < cap - 1) o[n++] = v; } o[n] = 0; return n; }
  int byte() {
    if (end) return -1;
    if (chunked && left <= 0) {
      char h[24]; if (left == 0) rawLine(h, sizeof h);     // кінець попереднього шматка
      if (rawLine(h, sizeof h) < 0) { end = true; return -1; }
      left = strtol(h, nullptr, 16); if (left <= 0) { end = true; return -1; }
    }
    if (!chunked && left == 0) { end = true; return -1; }
    int v = rawByte(); if (v < 0) { end = true; return -1; }
    if (left > 0) left--;
    return v;
  }
  int line(char* o, int cap) { int n = 0; for (;;) { int v = byte(); if (v < 0) { o[n] = 0; return n ? n : -1; } if (v == '\n') break; if (v != '\r' && n < cap - 1) o[n++] = v; } o[n] = 0; return n; }
};

// Повертає код HTTP; < 0 — мережа. Усі важкі об'єкти живуть лише тут і звільняються при виході.
static int request(const Job& j) {
  const Prov& p = PROV[j.prov];
  WiFiClientSecure tls; tls.setInsecure(); tls.setTimeout(15); tls.setHandshakeTimeout(15);
  if (!tls.connect(p.host, 443, 12000)) return -1;
  { String h; h.reserve(400);
    h = String("POST ") + p.path + " HTTP/1.1\r\nHost: " + p.host + "\r\nUser-Agent: GameOS\r\nAccept: text/event-stream\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + String(j.len) + "\r\n";
    if (j.key.length()) h += "Authorization: Bearer " + j.key + "\r\n";
    h += "\r\n"; tls.print(h); }
  for (size_t s = 0; s < j.len;) { int k = tls.write((const uint8_t*)j.body + s, min((size_t)1024, j.len - s)); if (k <= 0) return -2; s += k; }
  std::unique_ptr<Reader> r(new (std::nothrow) Reader(tls)); if (!r) return -3;
  const int CAP = HAS_PSRAM ? 8192 : 2048; std::unique_ptr<char, void (*)(void*)> lb((char*)bigAlloc(CAP), free); char* l = lb.get(); if (!l) return -3;
  if (r->rawLine(l, CAP) < 12) return -4;
  int code = atoi(l + 9); bool sse = false;
  while (r->rawLine(l, CAP) > 0) {
    for (char* q = l; *q && *q != ':'; q++) *q = tolower(*q);
    if (!strncmp(l, "transfer-encoding:", 18) && strstr(l, "chunked")) r->chunked = true;
    else if (!strncmp(l, "content-length:", 15)) r->left = atoi(l + 15);
    else if (!strncmp(l, "content-type:", 13) && strstr(l, "event-stream")) sse = true;
  }
  if (code != 200) return code;
  if (!sse) {                                             // сервіс не вміє потоком — уся відповідь одразу
    int n = 0; for (int v; n < CAP - 1 && (v = r->byte()) >= 0;) l[n++] = v; l[n] = 0;
    JsonDocument flt; flt["choices"][0]["message"]["content"] = true; JsonDocument d;
    if (!deserializeJson(d, (const char*)l, DeserializationOption::Filter(flt))) liveAdd(d["choices"][0]["message"]["content"] | "");
    return 200;
  }
  JsonDocument flt; flt["choices"][0]["delta"]["content"] = true; flt["error"]["message"] = true;
  while (!stopReq && r->line(l, CAP) >= 0) {
    if (strncmp(l, "data:", 5)) continue;
    const char* d = l + 5; while (*d == ' ') d++;
    if (!strncmp(d, "[DONE]", 6)) break;
    JsonDocument doc; if (deserializeJson(doc, d, DeserializationOption::Filter(flt))) continue;
    if (doc["error"]["message"].is<const char*>() && !liveLen) return 500;
    liveAdd(doc["choices"][0]["delta"]["content"] | "");
    if (liveLen >= AI_TEXT - 4) break;
  }
  return 200;
}

static void work(Job* j) {
  int code = 0;
  for (int tr = 0; tr < 3 && !stopReq; tr++) {
    code = request(*j);
    if (liveLen || code == 200 || code == 400 || code == 401 || code == 403 || code == 404) break;
    if (code == 402 || (code == 429 && j->prov != AP_FREE)) break;
    for (int k = 0; k < (code == 429 ? 25 : 8) && !stopReq; k++) vTaskDelay(pdMS_TO_TICKS(100));   // безкоштовний сервіс відповідає по одному запиту — трохи чекаємо
  }
  if (!liveLen && !stopReq && code != 200) {
    char e[48];
    switch (code) {
      case 401: case 403: strcpy(e, "Wrong key: check Keys"); break;
      case 402: strcpy(e, j->prov == AP_FREE ? "Free AI: 1 answer per 45 s, wait" : "No credits left on this key"); break;
      case 404: case 400: strcpy(e, "Model is not available"); break;
      case 429: strcpy(e, "Too many requests, wait a bit"); break;
      case -1: strcpy(e, "Can't reach the server"); break;
      case -3: strcpy(e, "Not enough memory"); break;
      default: if (code < 0) strcpy(e, "Connection was lost"); else snprintf(e, sizeof e, "Server error %d", code);
    }
    failMsg(e);
  }
}
static void worker(void* arg) {
  Job* j = (Job*)arg;
  work(j);                                                // тут живуть TLS, JSON, рядки — і зникають до видалення задачі
  free(j->body); delete j;
  workDone = true;
  vTaskDelete(nullptr);
}

// ── Голос → текст ────────────────────────────────────────────────────────────
static volatile AiState hearSt = AI_IDLE; static volatile bool hearStop = false; static char heard[320] = "";
struct Hear { uint8_t* wav; size_t n; String key; bool ua; };
static int hearReq(const Hear& h) {
  const Prov& p = PROV[AP_GROQ]; static const char B[] = "----gameosvoice";
  WiFiClientSecure tls; tls.setInsecure(); tls.setTimeout(15); tls.setHandshakeTimeout(15);
  if (!tls.connect(p.host, 443, 12000)) return -1;
  auto field = [](const char* n, const char* v) { return String("--") + B + "\r\nContent-Disposition: form-data; name=\"" + n + "\"\r\n\r\n" + v + "\r\n"; };
  String a = field("model", "whisper-large-v3-turbo") + field("response_format", "text") + (h.ua ? field("language", "uk") : String());
  a += String("--") + B + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\nContent-Type: audio/wav\r\n\r\n";
  String z = String("\r\n--") + B + "--\r\n";
  tls.print(String("POST /openai/v1/audio/transcriptions HTTP/1.1\r\nHost: ") + p.host + "\r\nUser-Agent: GameOS\r\nConnection: close\r\nAuthorization: Bearer " + h.key +
            "\r\nContent-Type: multipart/form-data; boundary=" + B + "\r\nContent-Length: " + String(a.length() + h.n + z.length()) + "\r\n\r\n" + a);
  for (size_t s = 0; s < h.n;) { if (hearStop) return 0; int k = tls.write(h.wav + s, min((size_t)1024, h.n - s)); if (k <= 0) return -2; s += k; }
  tls.print(z);
  std::unique_ptr<Reader> r(new (std::nothrow) Reader(tls)); if (!r) return -3;
  char l[256]; if (r->rawLine(l, sizeof l) < 12) return -4;
  int code = atoi(l + 9);
  while (r->rawLine(l, sizeof l) > 0) { for (char* q = l; *q && *q != ':'; q++) *q = tolower(*q); if (!strncmp(l, "transfer-encoding:", 18) && strstr(l, "chunked")) r->chunked = true; else if (!strncmp(l, "content-length:", 15)) r->left = atoi(l + 15); }
  if (code != 200) return code;
  int n = 0; for (int v; n < (int)sizeof heard - 1 && !hearStop && (v = r->byte()) >= 0;) if (v >= 32 && (n || v != ' ')) heard[n++] = v;
  while (n && (heard[n - 1] == ' ')) n--;
  while (n >= (int)sizeof heard - 4 && n && (heard[n - 1] & 0xC0) == 0x80) n--; if (n >= (int)sizeof heard - 5 && n && (uint8_t)heard[n - 1] >= 0xC0) n--;   // не різати літеру навпіл
  heard[n] = 0; return 200;
}
static void hearTask(void* arg) {
  Hear* h = (Hear*)arg; int code = hearReq(*h); free(h->wav); delete h;
  if (code != 200) strlcpy(heard, code == 401 || code == 403 ? "Wrong Groq key" : code == 429 ? "Too many requests" : code == -1 ? "Can't reach the server" : code < 0 ? "Connection was lost" : "Server error", sizeof heard);
  hearSt = hearStop ? AI_IDLE : code == 200 ? AI_DONE : AI_ERROR; vTaskDelete(nullptr);
}
bool aiHear(uint8_t* wav, size_t n, bool ukrainian) {
  if (hearSt == AI_BUSY) return false;
  Hear* h = new (std::nothrow) Hear{wav, n, aiGetKey(AP_GROQ), ukrainian}; if (!h) return false;
  heard[0] = 0; hearStop = stopReq = false; hearSt = AI_BUSY;
  if (xTaskCreatePinnedToCore(hearTask, "voice", 9216, h, 1, nullptr, 0) != pdPASS) { hearSt = AI_IDLE; delete h; return false; }
  return true;
}
AiState aiHearState() { return hearSt; }
void aiHearCancel() { hearStop = true; }
const char* aiHeard() { return heard; }

static void askNow() {
  err[0] = 0; workFail = workDone = stopReq = false;
  AiProv p = curProv();
  auto no = [](const char* e) { strlcpy(err, e, sizeof err); st = AI_ERROR; };
  if (aiNeedsKey(p) && !aiHasKey(p)) return no("Free key needed: open Keys");
  if (WiFi.status() != WL_CONNECTED) return no("Connect to Wi-Fi first");
  if (!liveInit()) return no("Not enough memory");
#if !HAS_PSRAM
  // Без PSRAM захищеному з'єднанню потрібен великий суцільний блок: якщо Bluetooth ні з чим не з'єднаний — вимикаємо його
  extern bool btEnabled(); extern bool btConnected(); extern void btSetEnabled(bool on);
  if (ESP.getMaxAllocHeap() < 52000 && btEnabled() && !btConnected()) { btSetEnabled(false); extern bool bleStackUp(); for (int i = 0; i < 75 && bleStackUp(); i++) delay(20); }   // вимкнення йде у фоні: чекаємо, поки звільниться пам'ять
  if (ESP.getMaxAllocHeap() < 40000) return no("Low memory: turn off Bluetooth");
#endif
  Job* j = new (std::nothrow) Job(); if (!j) return no("Not enough memory");
  j->prov = p; j->key = aiGetKey(p); j->body = nullptr;
  if (!buildBody(*j)) { free(j->body); delete j; return no("Not enough memory"); }
  st = AI_BUSY;
  if (xTaskCreatePinnedToCore(worker, "ai", 9216, j, 1, nullptr, 0) != pdPASS) { free(j->body); delete j; no("Not enough memory"); }
}
AiState aiState() {
  chatsLoad();
  if (st == AI_BUSY && workDone) finish();
  if (dirtyChats && st != AI_BUSY && millis() - dirtyT > 1500) chatsSave();
  return st;
}
#else
// Емулятор: «ШІ» друкує відповідь по словах
static uint32_t hearT = 0;
bool aiHear(uint8_t* wav, size_t, bool) { free(wav); hearT = millis(); return true; }
AiState aiHearState() { return !hearT ? AI_IDLE : millis() - hearT < 1500 ? AI_BUSY : AI_DONE; }
void aiHearCancel() { hearT = 0; }
const char* aiHeard() { return "hello from the microphone"; }
static uint32_t askT = 0; static char fake[900];
static void askNow() {
  err[0] = 0; workFail = workDone = stopReq = false; liveInit(); st = AI_BUSY; askT = millis();
  if (aiNeedsKey(curProv()) && !aiHasKey(curProv())) { strlcpy(err, "Free key needed: open Keys", sizeof err); st = AI_ERROR; return; }
  const char* q = nMsg ? at(curChat, nMsg - 1).text : "";
  if (strstr(q, "game")) { strcpy(fake, "Готово, лови гру!\n```lua\n--[[ GameOS app\nname = Ball\n]]\nlocal x, v = 20, 50\nfunction update(dt) x = x + v * dt; if x < 4 or x > 124 then v = -v end; if pressed(\"b\") then exit() end end\nfunction draw() header(\"Ball\"); circle(x, 40, 4, true) end\n```"); return; }
  if (strstr(q, "disk")) { strcpy(fake, "Зараз гляну.\n$ df"); return; }
  if (strstr(q, "math")) strcpy(fake, "Розв'яжемо:\nx^{2} - 5x + 6 = 0\nD = 25 - 24 = 1\nx_{1} = \\frac{5 + 1}{2} = 3\nx_{2} = \\frac{5 - 1}{2} = 2");
  else snprintf(fake, sizeof fake, "Привіт! Я %s всередині GameOS. Небо блакитне, бо повітря розсіює синє світло сильніше за червоне. Питай ще!", aiBot(vs.aiBot).name);
}
AiState aiState() {
  chatsLoad();
  if (st == AI_BUSY) {
    uint32_t e = millis() - askT; size_t n = strlen(fake), k = e < 900 ? 0 : (e - 900) / 14; if (k > n) k = n;
    while (k && (fake[k] & 0xC0) == 0x80) k--;
    memcpy(live, fake, k); live[k] = 0; liveLen = k;
    if (k >= n || stopReq) finish();
  }
  if (dirtyChats && st != AI_BUSY && millis() - dirtyT > 1500) chatsSave();
  return st;
}
#endif

void aiAsk(const char* text) { if (st == AI_BUSY || !*text) return; push(true, text); askNow(); }
void aiRetry() {
  if (st == AI_BUSY || !aiCount()) return;
  if (!at(curChat, nMsg - 1).me) { free(at(curChat, nMsg - 1).text); at(curChat, nMsg - 1).text = nullptr; nMsg--; }   // стару відповідь замінить нова
  if (nMsg) askNow();
}
