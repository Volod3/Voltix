// GameOS — чат зі ШІ (див. ai.h)
#include "../voltix.h"
#include "ai.h"
#include "board.h"
#include "net.h"
#include "inet.h"
#include "icons.h"
#include "clip.h"
#include "ai_limit.h"

struct Msg { bool me; uint8_t bot; uint32_t t; char* text; bool tool; };      // tool — написала приставка: вивід команди, результат перевірки
static Msg* chats = nullptr;                             // AI_CHATS × AI_MSGS
static int nMsgs[AI_CHATS]; static uint8_t chatBotIdx[AI_CHATS]; static int curChat = 0;
#define nMsg nMsgs[curChat]
static inline Msg& at(int c, int i) { return chats[c * AI_MSGS + i]; }
static volatile AiState st = AI_IDLE;
static char err[96] = "";

static const AiBot BOTS[] = {
  {"Assistant", "picks the best free AI",  ICON_BOT,      LOGO_BOT,      AP_FREE,    "openai", false},
  {"GPT-OSS",   "open GPT, Groq key",   ICON_GPT,      LOGO_GPT,      AP_GROQ,    "openai/gpt-oss-120b", false},
  {"Gemini",    "Google key",           ICON_GEMINI,   LOGO_GEMINI,   AP_GOOGLE,  "gemini-flash-latest", true},
  {"DeepSeek",  "Pollinations, paid",   ICON_DEEPSEEK, LOGO_DEEPSEEK, AP_POLL,    "deepseek", false},
  {"ChatGPT",   "real GPT, paid key",   ICON_GPT,      LOGO_GPT,      AP_OPENAI,  "gpt-6-luna", true},              // тут була Llama: Groq вимкнув її 16.08.2026. Номери асистентів збережені в налаштуваннях, тож нові — лише в кінець
  {"Mistral",   "Mistral key",          ICON_MISTRAL,  LOGO_MISTRAL,  AP_MISTRAL, "mistral-small-latest", true},
  {"Qwen",      "Alibaba, Groq key",    ICON_QWEN,     LOGO_QWEN,     AP_GROQ,    "qwen/qwen3.8-27b", true},
  {"Custom",    "your service + model", ICON_CHAT,     LOGO_CUSTOM,     AP_POLL,    "", true},
  {"Claude",    "strongest, paid key",  ICON_CLAUDE,   LOGO_CLAUDE,   AP_CLAUDE,  "claude-opus-5-6", true},
  {"GLM",       "Z.ai, OpenRouter key", ICON_CHAT,     LOGO_CUSTOM,   AP_OPENROUTER, "~z-ai/glm-latest:free", false},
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
  {"Claude",       "/ai/claude.key",       "platform.claude.com",   "api.anthropic.com", "/v1/messages"},
  {"OpenAI",       "/ai/openai.key",       "platform.openai.com",   "api.openai.com", "/v1/chat/completions"},
};
const char* aiProvName(AiProv p) { return PROV[p % AP_COUNT].name; }
const char* aiProvKeyHint(AiProv p) { return PROV[p % AP_COUNT].hint; }
bool aiNeedsKey(AiProv p) { return p != AP_FREE; }
bool aiPaid(AiProv p) { return p == AP_CLAUDE || p == AP_OPENAI || p == AP_POLL; }

// ── Ключі ────────────────────────────────────────────────────────────────────
static uint8_t keyKnown = 0, keyHas = 0;                 // біт на сервіс: раніше кожен кадр списку читав файли ключів
String aiGetKey(AiProv p) {
  String k;
  if (p == AP_FREE || p >= AP_COUNT) return k;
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
  if (p == AP_FREE || p >= AP_COUNT) return;
  keyKnown = 0; LittleFS.mkdir("/ai");
  if (!*key) { LittleFS.remove(PROV[p].file); return; }
  File f = LittleFS.open(PROV[p].file, "w"); if (f) { f.print(key); f.close(); }
}

// ── Розмови ──────────────────────────────────────────────────────────────────
static bool loaded = false, dirtyChats = false; static uint32_t dirtyT = 0;
static void draftDrop(); static int botNow();
static void markDirty() { dirtyChats = true; dirtyT = millis(); }
static void chatsLoad();

static char* dupText(const char* s, size_t n) { char* p = (char*)bigAlloc(n + 1); if (p) { memcpy(p, s, n); p[n] = 0; } return p; }
static void addTo(int c, bool me, uint8_t bot, uint32_t t, const char* s, size_t n, bool tool = false) {
  int& k = nMsgs[c];
  if (k == AI_MSGS) { free(at(c, 0).text); memmove(&at(c, 0), &at(c, 1), sizeof(Msg) * (AI_MSGS - 1)); k--; }
  char* d = dupText(s, n); if (!d) return;
  at(c, k++) = {me, bot, t, d, tool};
}
static void push(bool me, const char* s, bool tool = false) {
  chatsLoad(); if (!chats) return;
  chatBotIdx[curChat] = vs.aiBot;
  addTo(curChat, me, me ? vs.aiBot : botNow(), millis(), s, strlen(s), tool); markDirty();
}

// Файл /ai/chats.txt: "V2 <поточна>", "C <розмова> <асистент>", "M <1=моє|0=відповідь|2=приставка> <текст>" (\n і \\ екрануються)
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
      addTo(ci, l[2] == '1', chatBotIdx[ci], now - 5000, l + 4, o - (l + 4), l[2] == '2');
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
    for (int i = 0; i < nMsgs[c]; i++) { f.print(at(c, i).me ? "M 1 " : at(c, i).tool ? "M 2 " : "M 0 "); writeEsc(f, at(c, i).text); f.print('\n'); }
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
AiMsg aiMsg(int i) { chatsLoad(); if (!chats || i < 0 || i >= nMsg) return {false, 0, 0, "", false}; const Msg& m = at(curChat, i); return {m.me, m.bot, m.t, m.text, m.tool}; }
void aiClear() {
  chatsLoad(); if (st == AI_BUSY || !chats) return;
  for (int i = 0; i < nMsg; i++) { free(at(curChat, i).text); at(curChat, i).text = nullptr; }
  nMsg = 0; st = AI_IDLE; draftDrop(); markDirty();
}
bool aiChatSwitch(int i) {
  if (st == AI_BUSY || i < 0 || i >= AI_CHATS) return false;
  chatsLoad(); if (i != curChat) draftDrop(); curChat = i; st = AI_IDLE; err[0] = 0; markDirty();
  if (nMsg) vs.aiBot = chatBotIdx[i];          // розмова пам'ятає свого асистента
  return true;
}

// поточний асистент: сервіс і модель (Custom — з налаштувань)
// Відповідає не завжди той, кого вибрали: Assistant сам бере найкращого з тих, на кого є ключ, а коли в когось вичерпався ліміт — питання йде наступному.
static int useBot = -1; static uint32_t tried = 0; static bool switched = false, forceGuide = false, plainAsk = false;
static int botNow() { return useBot >= 0 ? useBot : vs.aiBot; }
int aiWho() { return botNow(); }
static int nextBot(bool eyes) {
  static const uint8_t BEST[] = {2, 1, 5, 6, 9, 0};       // Gemini, GPT-OSS, Mistral, Qwen, GLM, безкоштовний без ключа
  for (int pass = eyes ? 0 : 1; pass < 2; pass++) for (uint8_t b : BEST) { const AiBot& q = aiBot(b); if ((tried >> b & 1) || (!pass && !q.eyes) || !aiHasKey(q.prov) || (b && aiLimWait(b))) continue; return b; }
  return -1;
}
static AiProv curProv() { const AiBot& b = aiBot(botNow()); return b.model[0] ? b.prov : (AiProv)(vs.aiProvider % AP_COUNT); }
static const char* curModel() { const AiBot& b = aiBot(botNow()); return b.model[0] ? b.model : vs.aiModel; }

static uint8_t* shots = nullptr; static bool haveShots = false;      // кадри перевірки програми для ШІ зі зором
#define AI_PIC_MAX 400000                                             // найбільша картинка, байтів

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
static volatile bool workLimited = false;                    // сервіс відмовив, але може відповісти інший
static void startJob();
static void failMsg(const char* e) { strlcpy(err, e, sizeof err); workFail = true; }

// Слабкі моделі помітно розумніші, якщо спершу міркують уголос. Людині ці міркування не показуємо: <think> … </think>
static const char* afterThink(const char* s) {
  if (strncmp(s, "<think>", 7)) return *s == '<' && !strncmp("<think>", s, strlen(s)) ? "" : s;      // тег ще не дійшов цілком
  const char* e = strstr(s, "</think>"); if (!e) return ""; e += 8; while (isspace((uint8_t)*e)) e++; return e;
}
// Безкоштовний сервіс вирізає теги <think>, тож там роздуми від відповіді відділяє рядок «===» (не плутати з «=======» у правках коду)
static bool twoParts = false;
static const char* partTwo(const char* s) {
  for (const char* p = s; (p = strstr(p, "===")); p += strspn(p, "=")) if ((p == s || p[-1] == '\n') && p[3] != '=') { p += 3; while (isspace((uint8_t)*p)) p++; return p; }
  return nullptr;
}
static void dropThink(char* s) {
  if (twoParts) if (const char* a = partTwo(s)) { if (*a) memmove(s, a, strlen(a) + 1); else if (char* e = strstr(s, "===")) *e = 0; return; }
  if (strncmp(s, "<think>", 7)) return; const char* a = afterThink(s);
  if (!*a) { a = s + 7; for (const char* p = a; (p = strstr(p, "\n\n")); p += 2) if (p[2]) a = p + 2; if (const char* e = strstr(a, "</think>")) *(char*)e = 0; }      // обірвалось на думці — лишаємо останній абзац
  memmove(s, a, strlen(a) + 1);
}
const char* aiLive() { if (st != AI_BUSY || !live || (plainAsk && !strncmp("GUIDE", live, max<size_t>(1, min<size_t>(5, strlen(live)))))) return ""; if (twoParts) { const char* a = partTwo(live); return a ? a : ""; } return afterThink(live); }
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

// ── Помічник: вийняти з відповіді програму, правки, малюнок, мелодію й команди ───
// Кожна розмова має «поточну програму»: чернетку в пам'яті (draft) або файл у /apps. ШІ змінює саме її — блоками правок,
// а не пише щоразу заново: швидше, дешевше і не губиться те, що вже працювало.
static bool appNew = false, appOffer = false; static char* appCode = nullptr; static char appName[25] = "", appPath[FS_PATH] = "", baseFile[FS_PATH] = "", editErr[160] = ""; static char cmdQ[4][120]; static int cmdN = 0, cmdI = 0;
static int editFails = 0; static char* artBody = nullptr; static char artKind = 0, artName[41] = "";
const char* aiPendingApp() { return appOffer ? appCode : nullptr; }
const char* aiPendingAppName() { return appName; }
const char* aiPendingAppPath() { return appPath; }
const char* aiEditError() { return editErr; }
void aiPendingAppDone() { appOffer = appNew = false; }                                  // чернетка лишається: «ні, зроби інакше» має з чого починати
void aiReoffer() { if (appCode) appOffer = true; }
static void draftDrop() { free(appCode); appCode = nullptr; appOffer = appNew = false; baseFile[0] = editErr[0] = 0; free(artBody); artBody = nullptr; artKind = 0; }
void aiAppInstalled() { strlcpy(baseFile, appPath, sizeof baseFile); free(appCode); appCode = nullptr; appOffer = appNew = false; }
bool aiPendingAppNew() { bool n = appNew; appNew = false; return n; }
char aiPendingArt(const char** name, const char** body) { *name = artName; *body = artBody; return artBody ? artKind : 0; }
void aiPendingArtDone() { free(artBody); artBody = nullptr; }
bool aiPendingCmd(char* o, size_t n) { if (cmdI >= cmdN) return false; strlcpy(o, cmdQ[cmdI++], n); return true; }
void aiNote(const char* t) { if (st != AI_BUSY && *t) { push(false, t, true); if (nMsg) at(curChat, nMsg - 1).t = millis(); } }

#if HAS_PSRAM
char* luaFixSyntax(const char* s);                       // apps/lua_check.cpp
static char* readAll(const char* path, size_t max = 60000) { File f = LittleFS.open(path); size_t n = f && !f.isDirectory() ? f.size() : 0; if (!n || n > max) return nullptr; char* b = (char*)bigAlloc(n + 1); if (b) b[f.read((uint8_t*)b, n)] = 0; return b; }
// Файл програми, про яку йде розмова: щойно встановлена, та, яку просили виправити, або остання згадана [app: …]
static const char* curFile() {
  if (baseFile[0] && LittleFS.exists(baseFile)) return baseFile; baseFile[0] = 0;
  for (int i = nMsg - 1; i >= 0; i--) {
    const char* x = at(curChat, i).text; char p[FS_PATH] = "";
    if (!strncmp(x, "Fix my app /apps/", 17)) { size_t n = strcspn(x + 11, "\n"); if (n < sizeof p) { memcpy(p, x + 11, n); p[n] = 0; } }
    else if (!at(curChat, i).me && (x = strstr(x, "[app: "))) { size_t n = strcspn(x + 6, "]\n"); if (n < 30) snprintf(p, sizeof p, "/apps/%.*s.vap", (int)n, x + 6); }
    if (p[0] && LittleFS.exists(p)) { strlcpy(baseFile, p, sizeof baseFile); return baseFile; }
  }
  return nullptr;
}
static void headerName(const char* code, char* o, size_t cap) {      // «name = …» із шапки; символи, яких не може бути у файлі, — на _
  strlcpy(o, "AI app", cap); const char* z = strstr(code, "]]"); const char* q = code; size_t k = 0;
  while ((q = strstr(q, "name"))) { const char* e = q + 4; while (*e == ' ') e++; if (*e == '=' && (q == code || q[-1] == '\n' || q[-1] == ' ')) { q = e + 1; break; } q += 4; }
  if (!q || (z && q > z)) return; while (*q == ' ') q++;
  while (*q && *q != '\n' && *q != '\r' && k < cap - 1) { o[k++] = strchr("/\\:*?\"<>|[]", *q) ? '_' : *q; q++; }
  while (k && o[k - 1] == ' ') k--; while (k && (uint8_t)o[k - 1] >= 0xC0) k--; o[k] = 0; if (!k) strlcpy(o, "AI app", cap);
}
// Код → готовий файл: шапку складаємо самі, дозволи — за функціями, які код справді кличе
static char* wrapApp(const char* body, size_t n) {
  char* c = (char*)bigAlloc(n + 1); if (!c) return nullptr; memcpy(c, body, n); c[n] = 0; if (char* f = luaFixSyntax(c)) { free(c); c = f; }
  const char* b = strstr(c, "--[["); const char* z = b ? strstr(b, "]]") : nullptr; if (b && (!z || b - c > 200)) b = nullptr;      // коментар десь у коді — не шапка
  static const struct { const char* fn; const char* perm; } P[] = {{"battery(", "sensors"}, {"temperature(", "sensors"}, {"tilt(", "sensors"}, {"pin_", "pins"}, {"led(", "pins"}, {"file_", "files"}, {"http_", "net"}, {"online(", "net"}, {"wifi", "net"}, {"shell(", "system"}, {"function background", "background"}};
  String need; for (auto& p : P) if (strstr(c, p.fn) && need.indexOf(p.perm) < 0) { if (need.length()) need += ", "; need += p.perm; }
  char* o = (char*)bigAlloc(strlen(c) + need.length() + 60); if (!o) { free(c); return nullptr; } char* w = o; w += sprintf(w, "--[[ GameOS app\n"); if (need.length()) w += sprintf(w, "needs = %s\n", need.c_str());
  if (b) { const char* l = strchr(b, '\n'); while (l && ++l < z) { size_t k = strcspn(l, "\n"); const char* s = l; while (*s == ' ') s++; if (strncmp(s, "needs", 5) && l + k <= z) { memcpy(w, l, k); w += k; *w++ = '\n'; } l = l[k] ? l + k : nullptr; } strcpy(w, z); }
  else { w += sprintf(w, "name = AI app\n]]\n"); strcpy(w, c); }
  free(c); return o;
}

// ── Правки ───────────────────────────────────────────────────────────────────
//   <<<<<<< SEARCH / старі рядки / ======= / нові рядки / >>>>>>> REPLACE
static size_t lineLen(const char* p) { return strcspn(p, "\n"); }
static bool sameLine(const char* a, size_t an, const char* b, size_t bn) {      // без огляду на пробіли: моделі гублять відступи
  size_t i = 0, k = 0; for (;;) { while (i < an && isspace((uint8_t)a[i])) i++; while (k < bn && isspace((uint8_t)b[k])) k++; if (i == an || k == bn) return i == an && k == bn; if (a[i++] != b[k++]) return false; }
}
static bool blankLine(const char* p, size_t n) { while (n && isspace((uint8_t)*p)) { p++; n--; } return !n || !strncmp(p, "```", 3); }
static const char* marker(const char* p, const char* m) { for (; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : nullptr) { const char* q = p; while (*q == ' ') q++; if (!strncmp(q, m, strlen(m))) return p; } return nullptr; }
static int applyEdits(char*& code, char* s) {            // скільки правок застосовано; причина невдачі — в editErr
  int done = 0; const char* p = s;
  while ((p = marker(p, "<<<<<<<"))) {
    const char* a = strchr(p, '\n'); const char* m = a ? marker(a + 1, "=======") : nullptr; const char* e = m ? marker(m, ">>>>>>>") : nullptr;
    if (!e) { if (!editErr[0]) strcpy(editErr, "an edit block is not finished (no >>>>>>> line)"); break; }
    a++; const char* n0 = m + lineLen(m) + 1; if (n0 > e) n0 = e;
    while (a < m && blankLine(a, lineLen(a))) a += lineLen(a) + 1;
    size_t nn = e - n0; const char* at0 = nullptr; const char* at1 = nullptr;
    if (a >= m) at0 = at1 = code + strlen(code);                               // порожній SEARCH — дописати в кінець
    else for (const char* c = code; c && *c; c = strchr(c, '\n') ? strchr(c, '\n') + 1 : nullptr) {
      const char* x = c; const char* o = a; bool ok = true;
      while (o < m) { size_t ol = lineLen(o); if (blankLine(o, ol)) { o += ol + 1; continue; } while (*x && blankLine(x, lineLen(x))) x += lineLen(x) + (x[lineLen(x)] ? 1 : 0); if (!*x) { ok = false; break; } size_t xl = lineLen(x); if (!sameLine(o, ol, x, xl)) { ok = false; break; } o += ol + 1; x += xl + (x[xl] ? 1 : 0); }
      if (ok) { at0 = c; at1 = x; break; }
    }
    if (!at0) { if (!editErr[0]) snprintf(editErr, sizeof editErr, "these lines are not in the code: %.*s", (int)min((size_t)90, lineLen(a)), a); }
    else {
      size_t h = at0 - code, z = strlen(at1); char* o = (char*)bigAlloc(h + nn + z + 3); if (!o) return done; memcpy(o, code, h); if (h && o[h - 1] != '\n') o[h++] = '\n';
      memcpy(o + h, n0, nn); h += nn; memcpy(o + h, at1, z + 1); free(code); code = o; done++;
    }
    p = e + 1;
  }
  return done;
}
// Вирізати [a, b) і вставити позначку
static char* cut(char* a, char* b, const char* note) { size_t k = strlen(note), t = strlen(b); if ((size_t)(b - a) < k) k = b - a; memmove(a + k, b, t + 1); memcpy(a, note, k); return a + k; }
static bool fixing() {                                    // питали саме про поточну програму
  const char* x = nMsg ? at(curChat, nMsg - 1).text : ""; for (const char* k : {"Fix my app ", "TEST FAILED", "EDIT FAILED", "LOOKS WRONG", "The console tested", "There was no code"}) if (!strncmp(x, k, strlen(k))) return true; return false;
}
static void setApp(char* code, bool same) {
  free(appCode); appCode = code; appNew = appOffer = true; editErr[0] = 0; headerName(code, appName, sizeof appName); const char* base = curFile(); char was[25] = "";
  if (base) { if (char* b = readAll(base)) { headerName(b, was, sizeof was); free(b); } }
  if (base && (same || !strcasecmp(was, appName))) strlcpy(appPath, base, sizeof appPath); else snprintf(appPath, sizeof appPath, "/apps/%s.vap", appName);
}
static void takeActions(char* s) {
  cmdN = cmdI = 0; editErr[0] = 0; if (!vs.aiAgent) { draftDrop(); return; }
  appOffer = false; char note[80];
  // 1. правки поточної програми
  if (char* first = (char*)marker(s, "<<<<<<<")) {
    char* code = nullptr; if (appCode) { code = (char*)bigAlloc(strlen(appCode) + 1); if (code) strcpy(code, appCode); } else if (const char* f = curFile()) code = readAll(f);
    if (!code) strcpy(editErr, "there is no app to edit yet: send a complete app in a ```lua block");
    else { int n = applyEdits(code, s); if (n && !editErr[0]) { char* w = wrapApp(code, strlen(code)); if (w) setApp(w, true); } free(code);
      snprintf(note, sizeof note, editErr[0] ? "(an edit did not fit)" : n == 1 ? "[app: %s] 1 edit" : "[app: %s] %d edits", appName, n); }
    if (editErr[0]) strcpy(note, "(an edit did not fit)");
    char* z = first; for (char* q = first; (q = (char*)marker(q, ">>>>>>>"));) { q += lineLen(q); z = q; } if (z == first) z = s + strlen(s);
    if (first - s >= 4) { char* l = first - 1; while (l > s && l[-1] != '\n') l--; if (!strncmp(l, "```", 3)) first = l; } while (*z == '\n' || *z == ' ') z++; if (!strncmp(z, "```", 3)) z += lineLen(z);
    cut(first, z, note);
  }
  // 2. блоки ```: програма, малюнок, мелодія
  char* bare = strstr(s, "```") ? nullptr : strstr(s, "--[[");            // деякі моделі шлють код без огорожі ```
  for (char* a = bare ? bare : strstr(s, "```"); a; a = strstr(a, "```")) {
    char* body = bare ? bare : strchr(a, '\n'); if (!body) break; if (!bare) body++; char* e = strstr(body, "```"); size_t n = e ? e - body : strlen(body);
    if (bare) { char* last = nullptr; for (char* q = body; (q = strstr(q, "\nend")); q += 4) last = q; if (last) n = last + 4 - body; }      // після коду міг бути текст
    char tag[40] = ""; if (!bare) { size_t k = min((size_t)(body - a - 4), sizeof tag - 1); memcpy(tag, a + 3, k); tag[k] = 0; } char* tail = e ? e + 3 : bare ? body + n : a + strlen(a);
    const bool draw = !strncmp(tag, "draw", 4), tune = !strncmp(tag, "music", 5) || !strncmp(tag, "rtttl", 5);
    if ((draw || tune) && !artBody) {
      char* nm = tag + (draw ? 4 : 5); while (*nm == ' ') nm++; if (!strncmp(nm, "name=", 5)) nm += 5; int k = 0; for (; *nm && *nm != '\r' && k < 40; nm++) artName[k++] = strchr("/\\:*?\"<>|[].", *nm) ? '_' : *nm; while (k && ((uint8_t)artName[k - 1] >= 0xC0 || artName[k - 1] == ' ')) k--; artName[k] = 0; if (!k) strcpy(artName, draw ? "Picture" : "Melody");
      artBody = (char*)bigAlloc(n + 1); if (!artBody) return; memcpy(artBody, body, n); artBody[n] = 0; artKind = draw ? 'D' : 'M'; if (draw) if (char* f = luaFixSyntax(artBody)) { free(artBody); artBody = f; }
      snprintf(note, sizeof note, draw ? "[picture: %s]" : "[music: %s]", artName); a = cut(a, tail, note); continue;
    }
    bool isApp = false; for (const char* k : {"function draw", "function update", "GameOS app"}) { char* f = strstr(body, k); if (f && f < body + n) isApp = true; }
    if (!isApp || appOffer) { a = e ? e + 3 : body + n; if (!e) break; continue; }
    char* w = wrapApp(body, n); if (!w) return;
    if (!e && !(bare && strstr(w, "function draw") && strlen(s) < AI_TEXT - 8)) { free(w); strcpy(editErr, "your answer was cut off: the app is too long, make it shorter"); a = cut(a, tail, "(cut off)"); break; }      // такий код лише зламається
    setApp(w, fixing()); snprintf(note, sizeof note, "[app: %s]", appName); a = cut(a, tail, note); if (bare) break;
  }
  for (char* p = s; p && *p && cmdN < 4;) { char* e = strchr(p, '\n'); size_t n = e ? e - p : strlen(p); const char* c = p; while (*c == ' ' || *c == '`') c++; if (c[0] == '$' && c[1] == ' ' && n - (c - p) > 2) { size_t m = min(n - (size_t)(c - p) - 2, sizeof cmdQ[0] - 1); memcpy(cmdQ[cmdN], c + 2, m); cmdQ[cmdN][m] = 0; for (char* q = cmdQ[cmdN]; *q; q++) if (*q == '`' || *q == '\r') *q = ' '; cmdN++; } p = e ? e + 1 : nullptr; }
}
#else
static void takeActions(char*) {}
#endif
// «Зміни мою програму»: наступне повідомлення — про неї
static char about[FS_PATH] = "";
const char* aiAboutApp() { return about; }
void aiAboutDone() { about[0] = 0; }
#if HAS_PSRAM
void aiAskAbout(const char* path) { if (st == AI_BUSY) return; if (!curFile() || strcmp(baseFile, path)) draftDrop(); strlcpy(baseFile, path, sizeof baseFile); strlcpy(about, path, sizeof about); }
#else
void aiAskAbout(const char*) {}
#endif
bool aiAskFix(const char* path, const char* error) {
  if (st == AI_BUSY) { uiToast("AI is busy", ICON_CHAT); return false; }
  draftDrop(); strlcpy(baseFile, path, sizeof baseFile);
  static char b[420]; snprintf(b, sizeof b, "Fix my app %s\nError: %s", path, error); aiAsk(b); return true;
}

static void finish() {                                   // головний потік: задача завершилась
  const bool some = live && live[0];
  if (some && plainAsk && !stopReq && strlen(live) < 12 && !strncmp(live, "GUIDE", 5)) { forceGuide = true; workDone = false; startJob(); return; }      // просить довідку про приставку — питаємо вдруге, вже з нею
  if (workLimited && !some && !stopReq) {
    const int was = botNow(); tried |= 1u << was; const Msg* q = nMsg ? &at(curChat, nMsg - 1) : nullptr; const int n = nextBot(q && (haveShots || !strncmp(q->text, "[pic /", 6)));
    if (n >= 0) { char t[64]; snprintf(t, sizeof t, "%s is busy or at its limit\n%s answers now", aiBot(was).name, aiBot(n).name); useBot = n; switched = true; workDone = workFail = false; err[0] = 0; uiToast(t, ICON_CHAT, 2600); startJob(); return; }
  }
  if (some && !workFail) aiLimDone(botNow());
  if (live) dropThink(live);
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
#endif
#include <time.h>

struct Job { AiProv prov; int bot; char* body; size_t len; String key; };

// Рядок у JSON; b росте в PSRAM
struct Out {
  char* b = nullptr; size_t n = 0, cap = 0;
  bool room(size_t k) { if (n + k < cap) return true; size_t c = max(min(cap * 2, cap + 65536), n + k + 512); char* p = (char*)bigAlloc(c); if (!p) return false; if (b) { memcpy(p, b, n); free(b); } b = p; cap = c; return true; }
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
  void b64(const uint8_t* s, size_t len) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!room((len + 2) / 3 * 4 + 1)) return;
    for (size_t i = 0; i < len; i += 3) {
      uint32_t v = s[i] << 16 | (i + 1 < len ? s[i + 1] << 8 : 0) | (i + 2 < len ? s[i + 2] : 0);
      b[n++] = T[v >> 18]; b[n++] = T[v >> 12 & 63]; b[n++] = i + 1 < len ? T[v >> 6 & 63] : '='; b[n++] = i + 2 < len ? T[v & 63] : '=';
    }
    b[n] = 0;
  }
};

#if HAS_PSRAM
// ── Картинки ─────────────────────────────────────────────────────────────────
// Кадри 128×64 → PNG, збільшений учетверо: дрібні пікселі моделі розрізняють погано. Без стиснення: 17 КБ на кадр
struct Pic { uint8_t* d = nullptr; size_t n = 0; const char* mime = "image/png"; ~Pic() { free(d); } };
static uint32_t crcOf(const uint8_t* p, size_t n) { uint32_t c = 0xFFFFFFFF; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); } return ~c; }
static bool framesPng(const uint8_t* fb, int frames, Pic& o) {          // fb — буфери екрана один за одним; між кадрами сіра смуга
  const int K = 4, W = 128 * K, H = (64 * frames + 4 * (frames - 1)) * K, row = W / 8 + 1; const size_t raw = (size_t)row * H, blocks = (raw + 65534) / 65535;
  o.d = (uint8_t*)bigAlloc(raw + blocks * 5 + 80); if (!o.d) return false; uint8_t* p = o.d;
  auto be = [&](uint32_t v) { for (int s = 24; s >= 0; s -= 8) *p++ = v >> s; };
  static const uint8_t SIG[] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}; memcpy(p, SIG, 8); p += 8;
  be(13); uint8_t* c = p; memcpy(p, "IHDR", 4); p += 4; be(W); be(H); *p++ = 1; *p++ = 0; *p++ = 0; *p++ = 0; *p++ = 0; be(crcOf(c, p - c));
  be(raw + blocks * 5 + 6); c = p; memcpy(p, "IDAT", 4); p += 4; *p++ = 0x78; *p++ = 1; uint32_t a = 1, b = 0; size_t left = raw, inBlk = 0;
  auto put = [&](uint8_t v) { if (!inBlk) { inBlk = min(left, (size_t)65535); *p++ = left == inBlk; *p++ = inBlk; *p++ = inBlk >> 8; *p++ = ~inBlk; *p++ = ~inBlk >> 8; } *p++ = v; a += v; if (a >= 65521) a -= 65521; b += a; if (b >= 65521) b -= 65521; inBlk--; left--; };
  for (int y = 0; y < H; y++) {
    int sy = y / K, f = sy / 68, ly = sy % 68; put(0);
    for (int x = 0; x < W; x += 8) { uint8_t v = 0; if (ly < 64) { const uint8_t* s = fb + f * 1024 + (ly >> 3) * 128 + x / K; if (s[0] >> (ly & 7) & 1) v |= 0xF0; if (s[1] >> (ly & 7) & 1) v |= 0x0F; } else v = y & 1 ? 0xAA : 0x55; put(v); }
  }
  be(b << 16 | a); be(crcOf(c, p - c)); be(0); c = p; memcpy(p, "IEND", 4); p += 4; be(crcOf(c, 4)); o.n = p - o.d; return true;
}
static bool vxiFrame(const char* path, uint8_t* fb) {                    // знімок 128×64 → буфер екрана
  File f = LittleFS.open(path); uint8_t h[8]; if (!f || f.read(h, 8) != 8 || memcmp(h, "VXI", 3)) return false; int w = h[4] | h[5] << 8, hh = h[6] | h[7] << 8; if (w < 1 || w > 512 || hh < 1 || hh > 512) return false;
  uint8_t r[64]; memset(fb, 0, 1024); for (int y = 0; y < min(hh, 64); y++) { if (f.read(r, (w + 7) / 8) != (size_t)(w + 7) / 8) break; for (int x = 0; x < min(w, 128); x++) if (r[x >> 3] >> (x & 7) & 1) fb[(y >> 3) * 128 + x] |= 1 << (y & 7); }
  return true;
}
static bool extIs(const char* p, const char* e) { size_t a = strlen(p), b = strlen(e); return a > b && !strcasecmp(p + a - b, e); }
static bool loadPic(const char* path, Pic& o) {
  if (extIs(path, ".vxi")) { uint8_t* fb = (uint8_t*)bigAlloc(1024); bool ok = fb && vxiFrame(path, fb) && framesPng(fb, 1, o); free(fb); return ok; }
  File f = LittleFS.open(path); size_t n = f ? f.size() : 0; if (!n || n > AI_PIC_MAX || !(o.d = (uint8_t*)bigAlloc(n))) return false;
  o.n = f.read(o.d, n); o.mime = extIs(path, ".png") ? "image/png" : extIs(path, ".webp") ? "image/webp" : "image/jpeg"; return o.n == n;
}
// Для асистентів без зору: кадр буквами, дві точки на знак по висоті й по ширині
static void frameText(const uint8_t* fb, String& s) { s.reserve(s.length() + 2200); for (int y = 0; y < 64; y += 2) { for (int x = 0; x < 128; x += 2) { int k = 0; for (int q = 0; q < 4; q++) k += fb[((y + q / 2) >> 3) * 128 + x + q % 2] >> ((y + q / 2) & 7) & 1; s += k > 2 ? '#' : k ? '+' : '.'; } s += '\n'; } }
#endif

static const struct { int tokens; const char* say; } STYLE[3] = {
  {260, "Answer very briefly: 1-3 short sentences, at most 250 characters."},
  {500, "Answer briefly, at most 600 characters."},
  {1300, "Answer in detail but compactly, at most 2200 characters."}};

#if HAS_PSRAM
#include "ai_guide.h"
#include "ai_samples.h"
#endif
// Мова останнього запитання: слабкі моделі плутають українську з польською чи російською, тож кажемо прямо
static const char* askLang() {
  const char* q = nullptr; for (int i = nMsg - 1; i >= 0 && !q; i--) if (at(curChat, i).me) q = at(curChat, i).text;
  bool cyr = false, ru = false; for (const uint8_t* s = (const uint8_t*)q; s && *s; s++) if (*s == 0xD0 || *s == 0xD1) { cyr = true; uint8_t n = s[1]; if (*s == 0xD1 && (n == 0x8B || n == 0x8D || n == 0x8A || n == 0x91)) ru = true; if ((*s == 0xD1 && (n == 0x96 || n == 0x97 || n == 0x94)) || (*s == 0xD0 && (n == 0x86 || n == 0x87 || n == 0x84))) return "Ukrainian"; }
  return ru ? "Russian" : cyr ? "Ukrainian" : nullptr;
}
static void addFile(String& s, const char* path) { File f = LittleFS.open(path); if (f && f.size() < AI_TEXT) { char c[257]; int n; while ((n = f.read((uint8_t*)c, 256)) > 0) { c[n] = 0; s += c; } } }
static int tokensFor(AiProv p) { return p == AP_CLAUDE || p == AP_GOOGLE || p == AP_OPENAI ? 16000 : p == AP_FREE || p == AP_POLL ? 2600 : p == AP_GROQ ? 4000 : 6000; }      // у Gemini, GPT і Claude сюди входять і роздуми
// Слова шукаємо від початку слова, великі літери — і кирилиця теж — без різниці
static bool hasWord(const char* t, const char* w, size_t n) { for (const char* p = t; (p = strchr(p, *w)); p++) if (!strncmp(p, w, n) && (p == t || !((uint8_t)p[-1] >= 0x80 || isalnum((uint8_t)p[-1])))) return true; return false; }
static bool anyWord(const char* t, const char* list) { while (*list) { size_t n = strcspn(list, " "); if (hasWord(t, list, n)) return true; list += n; while (*list == ' ') list++; } return false; }
static void lowerUa(const char* q, char (&t)[400]) {
  size_t n = 0; for (; *q && n < sizeof t - 2; q++) { uint8_t a = *q, b = q[1]; if (a == 0xD0 && b) { if (b >= 0x90 && b <= 0x9F) b += 0x20; else if (b >= 0xA0 && b <= 0xAF) { a = 0xD1; b -= 0x20; } else if (b >= 0x80 && b <= 0x8F) { a = 0xD1; b += 0x10; } t[n++] = a; t[n++] = b; q++; } else t[n++] = tolower(a); } t[n] = 0;
}
// «Переклади скопійоване»: скопійований текст іде разом із запитанням
static bool wantsClip(const char* q) { char t[400]; lowerUa(q, t); return anyWord(t, "скопій скопиров скопіюв копіюв буфер вставле clipboard copied"); }
#if HAS_PSRAM
// Просте запитання чи щось про приставку й програми? Довга довідка про програми на звичайних запитаннях збиває слабку модель
static bool aboutConsole(const char* q) {
  char t[400]; lowerUa(q, t);
  return anyWord(t, "гру гра ігр игр game app програм додат зроб сдела напиш створ make creat writ build code код намал малюн картин draw pictur paint мелод музик music melod tune song пісн склад файл file тек folder папк диск disk пам memor батар batter wifi wi-fi вайф bluetooth блют увімк вимк включ виключ turn відкр open запуст run видал delet remov перевір check стан status термінал terminal команд command приставк console яскрав гучн volume змін change edit виправ fix додай знайд find");
}
static const char* sampleFor(const char* q) {
  char t[400]; lowerUa(q, t);
  if (!anyWord(t, "гру гра ігр игр game app програм додат зроб сдела напиш створ make creat writ build code")) return nullptr;
  for (const AiSample& s : AI_SAMPLES) if (anyWord(t, s.words)) return s.code; return nullptr;
}
#endif
static bool buildBody(Job& j) {
  const bool cl = j.prov == AP_CLAUDE;
  Out o; char b[160]; const auto& sty = STYLE[vs.aiStyle > 2 ? 0 : vs.aiStyle];
  o.raw("{\"model\":"); o.str(curModel()); snprintf(b, sizeof b, ",\"stream\":true,\"%s\":%d,", j.prov == AP_OPENAI ? "max_completion_tokens" : "max_tokens", vs.aiAgent && HAS_PSRAM ? tokensFor(j.prov) : cl ? 4000 : sty.tokens + (j.prov == AP_GOOGLE || j.prov == AP_OPENAI ? 2000 : 200)); o.raw(b);
  o.raw(cl ? "\"output_config\":{\"effort\":\"medium\"},\"fallbacks\":\"default\",\"system\":" : "\"messages\":[{\"role\":\"system\",\"content\":");
  String sys = "You are a friendly assistant inside GameOS, an OS for a tiny handheld console with a 128x64 screen. ";
  const bool agent = vs.aiAgent && HAS_PSRAM;
  sys += sty.say; if (agent) sys += " The length limit does not apply to code.";
  sys += " Plain text only (code only as described below): no markdown, no tables, no emoji. Reply in the user's language. "
         "For math write formulas in simple LaTeX without dollar signs: \\frac{a}{b}, x^{2}, x_{1}, \\sqrt{x}, \\cdot. When solving, put each step on its own line.";
  if (netTimeValid()) { time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm); static const char* const WD[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};   // strftime() важить 3 КБ швидкої пам'яті
    snprintf(b, sizeof b, " Now it is %s, %d-%02d-%02d %02d:%02d.", WD[tm.tm_wday % 7], tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min); sys += b; }
#if HAS_PSRAM
  const bool think = j.prov == AP_FREE && agent && nMsg && at(curChat, nMsg - 1).me && !fixing() && !appCode && !aboutConsole(at(curChat, nMsg - 1).text);
  bool acted = false; for (int i = max(0, nMsg - 6); i < nMsg; i++) { const Msg& m = at(curChat, i); acted = acted || m.tool || strstr(m.text, "[app: ") || strstr(m.text, "[picture: ") || strstr(m.text, "[music: "); }
  plainAsk = agent && !think && !forceGuide && !acted && !appCode && !curFile() && nMsg && at(curChat, nMsg - 1).me && !fixing() && !aboutConsole(at(curChat, nMsg - 1).text);
  if (plainAsk) sys += " You can also write apps and games for this console, draw pictures, compose melodies and run console commands. If the user asks for any of that, answer with the single word GUIDE: you will get the instructions. Otherwise just answer.";      // без довідки запитання втричі дешевше — ліміту вистачає надовше
  else if (agent && (!think || curFile())) { sys += AI_GUIDE;       // розмова про програму: довідка потрібна, але подумати все одно варто
    if (j.prov != AP_FREE) sys += "You may write up to 220 lines if the task needs it. Make it look polished: animations, sound, a title and a game over screen.\n"; }
  twoParts = think;
  if (think) sys += " Work in two parts. Part 1: solve the question step by step in the user's language, at most 100 words, check numbers and look for a trap. Then write a line with only ===. Part 2, after that line: one or two complete sentences for the user that state the result itself (the number, name or time). The length limit applies to part 2.";
#endif
#if HAS_PSRAM
  if (agent && !cl && nMsg && at(curChat, nMsg - 1).me && !fixing()) if (const char* ex = sampleFor(at(curChat, nMsg - 1).text)) { sys += "Here is a complete tested app of the kind the user asks for. Start from it: keep its working mechanics, controls and speeds, change the theme and add what the user wants, give it another name and an icon of 16 rows.\n```lua\n"; sys += ex; sys += "\n```\n"; }
#endif
  if (const char* l = askLang()) { sys += " IMPORTANT: the user writes in "; sys += l; sys += ". Write your whole answer in "; sys += l; sys += "."; }
  o.str(sys.c_str()); o.raw(cl ? ",\"messages\":[" : "}");
  int first = max(0, nMsg - (HAS_PSRAM ? 14 : 6)); while (first < nMsg - 1 && !at(curChat, first).me) first++;      // розмова має починатися із запитання
  int lastPic = -1; for (int i = first; i < nMsg; i++) if (!strncmp(at(curChat, i).text, "[pic /", 6)) lastPic = i;
#if HAS_PSRAM
  String s; Pic pic; const bool eyes = aiSees(); bool any = false;
#endif
  for (int i = first; i < nMsg; i++) {
    const Msg& m = at(curChat, i); const char* tx = m.text; const bool user = m.me || m.tool, last = i == nMsg - 1;
#if HAS_PSRAM
    if (!user && !last && at(curChat, i + 1).tool && (strstr(tx, "[app: ") || strstr(tx, "did not fit)") || strstr(tx, "[picture: ") || strstr(tx, "[music: "))) continue;      // невдалу спробу модель побачить у самому коді, позначка її лише плутає
    if (s.length()) s += "\n\n"; if (m.tool) s += "[message from the console, not from the user]\n";
    if (user) { s += tx; if (last && m.me && !strstr(tx, "[copied text]") && wantsClip(tx)) { if (clipText()[0]) { s += "\n[copied text]\n"; s += clipText(); } else s += "\n(Nothing is copied on the console yet. Tell the user how: Copy answer in the chat menu, or hold A on the text line of the keyboard.)"; } } else { String x = tx; for (const char* k : {"[app: ", "[picture: ", "[music: "}) { int q = x.indexOf(k), z = q < 0 ? -1 : x.indexOf('\n', q); if (q >= 0) x = x.substring(0, q) + (z < 0 ? String() : x.substring(z)); } x.trim(); s += x.length() ? x : String("Done."); }
    if (last) {
      const char* f = appCode ? nullptr : curFile(); char* code = f ? readAll(f, 24000) : nullptr; const char* c = appCode ? appCode : code;
      if (c && agent && (m.me || fixing())) {
        const bool must = fixing(); s += must ? "\nThe code of the app now:\n```lua\n" : "\n\n(For you: this conversation is about the app below. If the request is about it, answer with edit blocks. If the user wants a different new app, send a complete new app.)\n```lua\n"; s += c; s += "\n```";
        if (must) s += editFails > 1 ? "\nSend the whole corrected app in one ```lua block." : "\nDo not send the whole app. Send only edit blocks:\n<<<<<<< SEARCH\nlines copied from the code above\n=======\nnew lines\n>>>>>>> REPLACE";
      }
      free(code);
      for (int q = nMsg - 1; q >= 0 && q > nMsg - 4 && agent; q--) if (!at(curChat, q).me && !at(curChat, q).tool) {      // «зроби кота більшим»: код малюнка чи ноти, про які щойно йшлося
        const char* k = strstr(at(curChat, q).text, "[picture: "); const bool pc = k; if (!k) k = strstr(at(curChat, q).text, "[music: "); if (!k) break; k = strchr(k, ' ') + 1; char p[FS_PATH]; snprintf(p, sizeof p, pc ? "/images/.src/%.*s.lua" : "/music/%.*s.rtttl", (int)min(strcspn(k, "]"), (size_t)30), k);
        if (char* b = strncmp(tx, "TEST", 4) && strncmp(tx, "EDIT", 4) && strncmp(tx, "LOOKS", 5) ? readAll(p, 9000) : nullptr) { s += pc ? "\n\n(For you: the code of the last picture)\n```draw\n" : "\n\n(For you: the last melody)\n```music\n"; s += b; s += "\n```"; free(b); } break; }
    }
    if (i == lastPic) {
      const char* e = strchr(tx, ']'); String p = String(tx + 5).substring(0, e ? e - tx - 5 : 0);
      if (eyes) loadPic(p.c_str(), pic);
      else { uint8_t* fb = extIs(p.c_str(), ".vxi") ? (uint8_t*)bigAlloc(1024) : nullptr; if (fb && vxiFrame(p.c_str(), fb)) { s += "\nThe picture as text, one character is 2x2 pixels:\n"; frameText(fb, s); } else s += "\n(you cannot see pictures: tell the user to choose Gemini, Qwen, Mistral, ChatGPT or Claude in the chat menu)"; free(fb); }
    }
    if (last && m.tool && haveShots && eyes && !pic.d) framesPng(shots, 2, pic);
    if (user && !last) { int q = i + 1; while (q < nMsg - 1 && !at(curChat, q).me && !at(curChat, q).tool && at(curChat, q + 1).tool && (strstr(at(curChat, q).text, "[app: ") || strstr(at(curChat, q).text, "did not fit)") || strstr(at(curChat, q).text, "[picture: ") || strstr(at(curChat, q).text, "[music: "))) q++; if (at(curChat, q).me || at(curChat, q).tool) continue; }      // далі знову користувач: одне повідомлення
    if (any || !cl) o.raw(","); any = true;
    o.raw(user ? "{\"role\":\"user\",\"content\":" : "{\"role\":\"assistant\",\"content\":");
    if (pic.d) {
      if (cl) { o.raw("[{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\""); o.raw(pic.mime); o.raw("\",\"data\":\""); o.b64(pic.d, pic.n); o.raw("\"}},{\"type\":\"text\",\"text\":"); o.str(s.c_str()); o.raw("}]"); }
      else { o.raw("[{\"type\":\"text\",\"text\":"); o.str(s.c_str()); o.raw("},{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:"); o.raw(pic.mime); o.raw(";base64,"); o.b64(pic.d, pic.n); o.raw("\"}}]"); }
      free(pic.d); pic.d = nullptr; pic.n = 0;
    } else o.str(s.c_str());
    s = String();
#else
    (void)last; (void)lastPic; if (i > first || !cl) o.raw(",");
    o.raw(user ? "{\"role\":\"user\",\"content\":" : "{\"role\":\"assistant\",\"content\":");
    if (last && m.me && !strstr(tx, "[copied text]") && wantsClip(tx)) { String z(tx); z += clipText()[0] ? "\n[copied text]\n" : "\n(Nothing is copied on the console yet: tell the user.)"; z += clipText(); o.str(z.c_str()); } else o.str(tx);
#endif
    o.raw("}");
  }
  o.raw("]}");
  j.body = o.b; j.len = o.n;
  return o.b && o.n + 1 <= o.cap;
}

#if !defined(GAMEOS_EMU)
// Читання відповіді: HTTP/1.1 із chunked-передачею, рядок за рядком
struct Reader {
  WiFiClientSecure& c; bool chunked = false; int32_t left = -1; bool end = false; uint32_t t0 = millis();
  uint8_t buf[512]; int have = 0, pos = 0;
  Reader(WiFiClientSecure& cl) : c(cl) {}
  int rawByte() {
    while (pos >= have) {
      if (stopReq || millis() - t0 > (HAS_PSRAM ? 120000 : 60000)) return -1;
      int a = c.available();
      if (a > 0) { have = c.read(buf, min(a, (int)sizeof buf)); pos = 0; if (have <= 0) { have = 0; return -1; } t0 = millis(); break; }      // межа — на мовчання, а не на всю відповідь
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

static char why[96] = ""; static int retryS = 0, limitS = 0;         // Retry-After: скільки секунд сервіс просить зачекати
// Повертає код HTTP; < 0 — мережа. Усі важкі об'єкти живуть лише тут і звільняються при виході.
static int request(const Job& j) {
  const Prov& p = PROV[j.prov];
  WiFiClientSecure tls; tls.setInsecure(); tls.setTimeout(15); tls.setHandshakeTimeout(15);
  { uint32_t dns = 0, link = 0; int te = 0; if (const int e = netLink(&tls, nullptr, p.host, 443, 12000, &dns, &link, &te)) { netNote(p.host, e, dns, link, dns + link, 0, te); return e; } }
  { String h; h.reserve(400);
    h = String("POST ") + p.path + " HTTP/1.1\r\nHost: " + p.host + "\r\nUser-Agent: GameOS\r\nAccept: text/event-stream\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + String(j.len) + "\r\n";
    if (j.prov == AP_CLAUDE) h += "x-api-key: " + j.key + "\r\nanthropic-version: 2026-10-21\r\nanthropic-beta: server-side-fallback-2026-07-01\r\n";
    else if (j.key.length()) h += "Authorization: Bearer " + j.key + "\r\n";
    h += "\r\n"; tls.print(h); }
  for (size_t s = 0; s < j.len;) { int k = tls.write((const uint8_t*)j.body + s, min((size_t)1024, j.len - s)); if (k <= 0) return -2; s += k; }
  std::unique_ptr<Reader> r(new (std::nothrow) Reader(tls)); if (!r) return -3;
  const int CAP = HAS_PSRAM ? 8192 : 2048; std::unique_ptr<char, void (*)(void*)> lb((char*)bigAlloc(CAP), free); char* l = lb.get(); if (!l) return -3;
  if (r->rawLine(l, CAP) < 12) return -4;
  int code = atoi(l + 9); bool sse = false; retryS = 0;
  while (r->rawLine(l, CAP) > 0) {
    for (char* q = l; *q && *q != ':'; q++) *q = tolower(*q);
    if (!strncmp(l, "transfer-encoding:", 18) && strstr(l, "chunked")) r->chunked = true;
    else if (!strncmp(l, "content-length:", 15)) r->left = atoi(l + 15);
    else if (!strncmp(l, "content-type:", 13) && strstr(l, "event-stream")) sse = true;
    else if (!strncmp(l, "retry-after:", 12)) retryS = atoi(l + 12);
    else if (strstr(l, "ratelimit")) aiLimHeader(j.bot, l);
  }
  if (code != 200) {                                        // сервіс сам пояснює, що не так: «credit balance is too low», «model not found»
    int n = 0; for (int v; n < CAP - 1 && (v = r->byte()) >= 0;) l[n++] = v; l[n] = 0; why[0] = 0; limitS = code == 429 ? aiLimHit(j.bot, retryS, l) : 0;
    if (const char* m = strstr(l, "\"message\"")) { m = strchr(m + 9, '"'); if (m) { m++; size_t k = 0; while (*m && *m != '"' && k < sizeof why - 1) { if (*m == '\\') m++; if (!*m) break; why[k++] = *m++; } why[k] = 0; } }
    return code;
  }
  if (!sse) {                                             // сервіс не вміє потоком — уся відповідь одразу
    int n = 0; for (int v; n < CAP - 1 && (v = r->byte()) >= 0;) l[n++] = v; l[n] = 0;
    JsonDocument flt; flt["choices"][0]["message"]["content"] = true; JsonDocument d;
    if (!deserializeJson(d, (const char*)l, DeserializationOption::Filter(flt))) liveAdd(d["choices"][0]["message"]["content"] | "");
    return 200;
  }
  JsonDocument flt; flt["choices"][0]["delta"]["content"] = true; flt["error"]["message"] = true;
  if (j.prov == AP_CLAUDE) { flt["type"] = true; flt["delta"]["type"] = true; flt["delta"]["text"] = true; flt["delta"]["stop_reason"] = true; }
  while (!stopReq && r->line(l, CAP) >= 0) {
    if (strncmp(l, "data:", 5)) continue;
    const char* d = l + 5; while (*d == ' ') d++;
    if (!strncmp(d, "[DONE]", 6)) break;
    JsonDocument doc; if (deserializeJson(doc, d, DeserializationOption::Filter(flt))) continue;
    if (doc["error"]["message"].is<const char*>() && !liveLen) return 500;
    if (j.prov == AP_CLAUDE) {                              // події content_block_delta; роздуми приходять окремим типом і не показуються
      if (!strcmp(doc["delta"]["type"] | "", "text_delta")) liveAdd(doc["delta"]["text"] | "");
      if (!strcmp(doc["delta"]["stop_reason"] | "", "refusal") && !liveLen) return 451;
      if (!strcmp(doc["type"] | "", "message_stop")) break;
    } else liveAdd(doc["choices"][0]["delta"]["content"] | "");
    if (liveLen >= AI_TEXT - 4) break;
  }
  return 200;
}

static uint32_t freeAt = 0;                               // коли безкоштовний сервіс відповів востаннє
static volatile uint32_t waitTill = 0; static int waitAll = 1;      // пауза, яку просить безкоштовний сервіс
static char trace[160] = ""; const char* aiTrace() { return trace; }      // спроби останнього запиту: «402/5 0.4s, 200 3.1s» — команда dmesg
static void work(Job* j) {
  int code = 0, limited = 0; trace[0] = 0;
  // Сервіс зазвичай не відмовляє, а мовчки тримає запит до кінця своєї паузи: показуємо, скільки її лишилось
  if (j->prov == AP_FREE && freeAt && millis() - freeAt < 43000) { waitAll = (45000 - (millis() - freeAt)) / 1000; waitTill = (freeAt + 45000) | 1; }
  for (int tr = 0; tr < 3 && !stopReq; tr++) {
    uint32_t t0 = millis(); why[0] = 0; code = request(*j); { size_t n = strlen(trace); snprintf(trace + n, sizeof trace - n, "%s%d/%d %.1fs", n ? ", " : "", code, retryS, (millis() - t0) / 1000.0f); }
    if (j->prov == AP_FREE && code == 200) { freeAt = millis(); if (!freeAt) freeAt = 1; }
    waitTill = 0;
    if (liveLen || code == 200 || code == 400 || code == 401 || code == 403 || code == 404) break;
    if (code == 402 && j->prov == AP_FREE && limited < 4 && retryS < 120) {      // одна відповідь на 45 с на всю мережу Wi-Fi: чекаємо самі й рівно стільки, скільки каже сервіс
      limited++; tr--; waitAll = constrain(retryS > 0 ? retryS : 45, 1, 60) + 1; waitTill = (millis() + waitAll * 1000) | 1;
      while ((int32_t)(waitTill - millis()) > 0 && !stopReq) vTaskDelay(pdMS_TO_TICKS(100)); waitTill = 0; continue;
    }
    if (code == 429 && j->prov != AP_FREE && tr < 2 && limitS <= 12) {            // ліміт «за хвилину» майже минув: дочекатись швидше, ніж міняти асистента
      waitAll = limitS + 1; waitTill = (millis() + waitAll * 1000) | 1; while ((int32_t)(waitTill - millis()) > 0 && !stopReq) vTaskDelay(pdMS_TO_TICKS(100)); waitTill = 0; continue;
    }
    if (code == 402 || code == 413 || code == 451 || (code == 429 && j->prov != AP_FREE)) break;
    for (int k = 0; k < (code == 429 ? 25 : 8) && !stopReq; k++) vTaskDelay(pdMS_TO_TICKS(100));   // безкоштовний сервіс відповідає по одному запиту — трохи чекаємо
  }
  if (!liveLen && !stopReq && code != 200) {
    char e[96]; workLimited = !aiPaid(j->prov) && (code == 404 || code == 413 || code == 429 || code >= 500 || (!vs.aiBot && code >= 400));
    switch (code) {
      case 401: case 403: strcpy(e, "Wrong key: check Keys"); break;
      case 402: if (j->prov == AP_FREE && retryS >= 120) snprintf(e, sizeof e, "Free limit is used up. Wait %d h or add a free key", (retryS + 3599) / 3600); else strcpy(e, j->prov == AP_FREE ? "Free AI: 1 answer per 45 s, wait" : "No credits left on this key"); break;
      case 451: strcpy(e, "The AI declined to answer this"); break;
      case 413: strcpy(e, j->prov == AP_GROQ ? "Too long for free Groq: start a new chat" : "The picture is too big"); break;
      case 404: case 400: strlcpy(e, why[0] ? why : "Model is not available", sizeof e); break;
      case 429: if (j->prov == AP_OPENAI && strstr(why, "quota")) strcpy(e, "No money on the OpenAI account"); else { char t[48]; aiLimText(j->bot, t, sizeof t); snprintf(e, sizeof e, "%s %s", aiBot(j->bot).name, t); } break;
      case -3: code = NE_MEM;
      default: netWhy(code, e, sizeof e);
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
  if (const int e = netLink(&tls, nullptr, p.host, 443, 12000)) return e;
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
  if (code == 401 || code == 403) strcpy(heard, "Wrong Groq key"); else if (code != 200) netWhy(code == -3 ? NE_MEM : code, heard, sizeof heard);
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

static void startJob() {
  err[0] = 0; workFail = workDone = stopReq = workLimited = false;
  AiProv p = curProv();
  auto no = [](const char* e) { strlcpy(err, e, sizeof err); st = AI_ERROR; };
  if (aiNeedsKey(p) && !aiHasKey(p)) return no(aiPaid(curProv()) ? "Paid key needed: open Keys" : "Free key needed: open Keys");
  if (WiFi.status() != WL_CONNECTED) return no("Connect to Wi-Fi first");
  if (!liveInit()) return no("Not enough memory");
#if !HAS_PSRAM
  // Без PSRAM захищеному з'єднанню потрібен великий суцільний блок: якщо Bluetooth ні з чим не з'єднаний — вимикаємо його
  extern bool btEnabled(); extern bool btConnected(); extern void btSetEnabled(bool on);
  if (ESP.getMaxAllocHeap() < 52000 && btEnabled() && !btConnected()) { btSetEnabled(false); extern bool bleStackUp(); for (int i = 0; i < 75 && bleStackUp(); i++) delay(20); }   // вимкнення йде у фоні: чекаємо, поки звільниться пам'ять
  if (ESP.getMaxAllocHeap() < 40000) return no("Low memory: turn off Bluetooth");
#endif
  Job* j = new (std::nothrow) Job(); if (!j) return no("Not enough memory");
  j->prov = p; j->bot = botNow(); j->key = aiGetKey(p); j->body = nullptr;
  if (!buildBody(*j)) { free(j->body); delete j; return no("Not enough memory"); }
  st = AI_BUSY;
  if (xTaskCreatePinnedToCore(worker, "ai", 9216, j, 1, nullptr, 0) != pdPASS) { free(j->body); delete j; no("Not enough memory"); }
}
int aiWaitAll() { return waitAll; }
int aiWaitLeft() { uint32_t w = waitTill; int l = w ? (int)((int32_t)(w - millis()) / 1000) + 1 : 0; return st == AI_BUSY && !liveLen && l > 0 ? l : 0; }
AiState aiState() {
  chatsLoad();
  if (st == AI_BUSY && workDone) finish();
  if (st != AI_BUSY) aiLimSave();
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
static uint32_t askT = 0; static char fake[AI_TEXT];
static bool fakeWait() { return nMsg && strstr(at(curChat, nMsg - 1).text, "wait demo"); }      // показати паузу безкоштовного сервісу
int aiWaitLeft() { int l = 20 - (int)((millis() - askT) / 1000); return st == AI_BUSY && fakeWait() && l > 0 ? l : 0; }
int aiWaitAll() { return 20; }
const char* aiTrace() { return ""; }
static bool ext = false; static volatile int extSt = 0;       // міст до справжнього ШІ (tools/emulator/ai_bridge.py): 1 — запит чекає, 2 — забрали
extern "C" void emu_ai_ext(int on) { ext = on; }
extern "C" int emu_ai_poll(char* out, int n) {              // рядки: сервер, шлях, номер сервісу, ключ; далі тіло запиту
  if (!ext || extSt != 1) return 0; Job j{curProv(), botNow(), nullptr, 0, aiGetKey(curProv())}; if (!buildBody(j)) return 0; extSt = 2; const Prov& p = PROV[j.prov];
  int k = snprintf(out, n, "%s\n%s\n%d\n%s\n", p.host, p.path, (int)j.prov, j.key.c_str()); k += snprintf(out + k, n - k, "%s", j.body); free(j.body); return k;
}
extern "C" void emu_ai_answer(const char* text, const char* error) { if (extSt != 2) return; strlcpy(fake, text, sizeof fake); if (*error) { strlcpy(err, error, sizeof err); workFail = true; } askT = millis(); extSt = 0; }
extern "C" int emu_ai_body(char* out, int n) { Job j{curProv(), botNow(), nullptr, 0, ""}; if (!buildBody(j)) return 0; int k = min(n, (int)j.len); memcpy(out, j.body, k); free(j.body); return j.len; }      // тіло справжнього запиту — для перевірки
static void startJob() {
  err[0] = 0; workFail = workDone = stopReq = workLimited = false; liveInit(); st = AI_BUSY; askT = millis();
  if (aiNeedsKey(curProv()) && !aiHasKey(curProv())) { strlcpy(err, aiPaid(curProv()) ? "Paid key needed: open Keys" : "Free key needed: open Keys", sizeof err); st = AI_ERROR; return; }
  if (ext) { fake[0] = 0; extSt = 1; return; }
  const char* q = nMsg ? at(curChat, nMsg - 1).text : "";
  if (strstr(q, "limit demo") && botNow()) { aiLimHit(botNow(), 0, botNow() == 2 ? "\"quotaId\": \"GenerateRequestsPerDayPerProjectPerModel-FreeTier\" limit: 20, model" : "Rate limit reached: Limit 1000. Please try again in 7m12.5s."); workLimited = true; return; }
  if (strstr(q, "TEST FAILED")) { strcpy(fake, "Знайшов помилку: забув задати швидкість.\n<<<<<<< SEARCH\n  by = by + speed * dt\n=======\n  by = by + (40 + n * 4) * dt\n>>>>>>> REPLACE"); return; }
  if (strstr(q, "faster")) { strcpy(fake, "Зробив швидшою.\n```edit\n<<<<<<< SEARCH\nby = by + (40 + n * 4) * dt\n=======\n  by = by + (70 + n * 8) * dt\n>>>>>>> REPLACE\n```"); return; }
  if (strstr(q, "wrong edit")) { strcpy(fake, "<<<<<<< SEARCH\nno such line\n=======\nx\n>>>>>>> REPLACE"); return; }
  if (strstr(q, "EDIT FAILED")) { strcpy(fake, "Тепер точно.\n<<<<<<< SEARCH\n  header(\"Catch\")\n=======\n  header(\"Catch it\")\n>>>>>>> REPLACE"); return; }
  if (strstr(q, "draw")) { strcpy(fake, "Ось котик.\n```draw Cat\ncircle(64, 34, 20, true)\ntriangle(46, 24, 50, 4, 62, 16)\ntriangle(82, 24, 78, 4, 66, 16)\ncolor(0)\ncircle(56, 30, 3, true) circle(72, 30, 3, true)\nbox(62, 38, 5, 3)\ncolor(1)\nline(30, 36, 44, 38) line(98, 36, 84, 38)\npixel(56 + sin(T), 30)\n```"); return; }
  if (strstr(q, "DRAW FAILED")) { strcpy(fake, "Виправив.\n```draw Cat\ncircle(64, 34, 20, true)\ntriangle(46, 24, 50, 4, 62, 16)\ntriangle(82, 24, 78, 4, 66, 16)\ncolor(0)\nif T < 0.8 then circle(56, 30, 3, true) circle(72, 30, 3, true) else box(53, 30, 7, 1) box(69, 30, 7, 1) end\nbox(62, 38, 5, 3)\ncolor(1)\nlocal w = math.sin(T * 6.28) * 3\nline(30, 36 + w, 44, 38) line(98, 36 - w, 84, 38)\n```"); return; }
  if (strstr(q, "melody")) { strcpy(fake, "Лови мелодію.\n```music Happy\nHappy:d=8,o=5,b=150:c,e,g,c6,g,e,4c,d,f,a,d6,a,f,4d,e,g,b,e6,b,g,4e,c6,b,a,g,f,e,d,2c\n```"); return; }
  if (strstr(q, "tested it")) { strcpy(fake, "OK"); return; }
  if (strstr(q, "buggy") || strstr(q, "catch")) { strcpy(fake, "Зараз напишу гру.\n```lua\n--[[ GameOS app\nname = Catch\n]]\nlocal px, bx, by, n = 50, 64, 14, 0\nfunction update(dt)\n  if key(\"left\") then px = px - 90 * dt end\n  if key(\"right\") then px = px + 90 * dt end\n  px = math.max(0, math.min(100, px))\n  by = by + speed * dt\n  if by > 56 then\n    if bx > px and bx < px + 28 then n = n + 1; burst(bx, 56, 12); tone(900, 40) end\n    by = 14; bx = 10 + (bx * 7) % 108\n  end\n  if pressed(\"b\") then exit() end\nend\nfunction draw()\n  header(\"Catch\")\n  text(3, 22, n)\n  circle(bx, by, 4, true)\n  box(px, 59, 28, 4)\nend\n```"); return; }
  twoParts = strstr(q, "think demo"); if (twoParts) { strcpy(fake, "Марія має 3 братів і 2 сестер. Брат бачить Марію та двох її сестер: 3.\n===\nТри: сама Марія і дві її сестри."); return; }
  if (strstr(q, "[pic")) { strcpy(fake, "Бачу головне меню приставки: у рамці геймпад, ліворуч три крапки, праворуч шестерня."); return; }
  if (strstr(q, "$ mkdir")) { strcpy(fake, "Готово, теку створено."); return; }
  if (strstr(q, "folder")) { strcpy(fake, "Створю теку.\n$ mkdir /notes/ai"); return; }
  if (strstr(q, "$ df")) { strcpy(fake, "Диск майже порожній: зайнято 1%."); return; }
  if (strstr(q, "game")) { strcpy(fake, "Готово, лови гру!\n```lua\n--[[ GameOS app\nname = Ball\n]]\nlocal x, v = 20, 50\nfunction update(dt) x = x + v * dt; if x < 4 or x > 124 then v = -v end; if pressed(\"b\") then exit() end end\nfunction draw() header(\"Ball\"); circle(x, 40, 4, true) end\n```"); return; }
  if (strstr(q, "disk")) { strcpy(fake, "Зараз гляну.\n$ df"); return; }
  if (strstr(q, "math")) strcpy(fake, "Розв'яжемо:\nx^{2} - 5x + 6 = 0\nD = 25 - 24 = 1\nx_{1} = \\frac{5 + 1}{2} = 3\nx_{2} = \\frac{5 - 1}{2} = 2");
  else snprintf(fake, sizeof fake, "Привіт! Я %s всередині GameOS. Небо блакитне, бо повітря розсіює синє світло сильніше за червоне. Питай ще!", aiBot(vs.aiBot).name);
}
AiState aiState() {
  chatsLoad();
  if (st == AI_BUSY && workLimited) { workFail = true; snprintf(err, sizeof err, "%s: limit", aiBot(botNow()).name); finish(); return st; }
  if (st == AI_BUSY && ext && extSt) { if (!stopReq) return st; extSt = 0; }
  if (st == AI_BUSY) {
    uint32_t e = aiWaitLeft() ? 0 : millis() - askT; size_t n = strlen(fake), k = ext ? e * 2 : e < 900 ? 0 : (e - 900) / 14; if (k > n) k = n; if (workFail) { workFail = false; st = AI_ERROR; return st; }
    while (k && (fake[k] & 0xC0) == 0x80) k--;
    memcpy(live, fake, k); live[k] = 0; liveLen = k;
    if (k >= n || stopReq) finish();
  }
  if (dirtyChats && st != AI_BUSY && millis() - dirtyT > 1500) chatsSave();
  return st;
}
#endif

static void askNow() {                                   // нове запитання: хто відповідатиме
  tried = 0; useBot = -1; switched = forceGuide = false; const Msg* q = nMsg ? &at(curChat, nMsg - 1) : nullptr; const bool eyes = q && (haveShots || !strncmp(q->text, "[pic /", 6));
  if (!vs.aiBot || (!aiPaid(curProv()) && aiLimWait(vs.aiBot) > 12)) { const int n = nextBot(eyes); if (n >= 0) { switched = vs.aiBot && n != vs.aiBot; useBot = n; } }
  startJob();
}
static char attach[FS_PATH] = "";
const char* aiAttached() { return attach; }
bool aiAttach(const char* p) {
  attach[0] = 0; if (!p || !*p) return false; File f = LittleFS.open(p); if (!f || f.isDirectory() || f.size() > AI_PIC_MAX) return false;
  strlcpy(attach, p, sizeof attach); return true;
}
bool aiSees() { return aiBot(st == AI_BUSY || vs.aiBot ? botNow() : max(0, nextBot(true))).eyes; }
void aiAsk(const char* text) {
  if (st == AI_BUSY || (!*text && !attach[0])) return;
#if HAS_PSRAM
  haveShots = false; aiPendingAppDone(); aiPendingArtDone(); editFails = 0;
  if (attach[0]) { String s = String("[pic ") + attach + "] " + (*text ? text : "?"); attach[0] = 0; push(true, s.c_str()); askNow(); return; }
#endif
  push(true, text); askNow();
}
bool aiContinue(const char* r, const uint8_t* sh) {
#if HAS_PSRAM
  if (st == AI_BUSY) return false;
  if (!shots) shots = (uint8_t*)bigAlloc(2048);
  haveShots = sh && shots; if (haveShots) memcpy(shots, sh, 2048);
  if (!strncmp(r, "EDIT FAILED", 11)) editFails++;
  push(false, r, true); askNow(); return st == AI_BUSY;
#else
  return false;
#endif
}
void aiRetry() {
  if (st == AI_BUSY || !aiCount()) return;
  if (!at(curChat, nMsg - 1).me) { free(at(curChat, nMsg - 1).text); at(curChat, nMsg - 1).text = nullptr; nMsg--; }   // стару відповідь замінить нова
  if (nMsg) askNow();
}
