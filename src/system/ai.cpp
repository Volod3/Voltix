// GameOS — чат зі ШІ (див. ai.h)
#include "../voltix.h"
#include "ai.h"
#include "board.h"
#include "net.h"
#include "inet.h"
#include "icons.h"
#include "clip.h"
#include "ai_limit.h"
#include "ai_edit.h"
#include "vap.h"

struct Msg { bool me; uint8_t bot; uint32_t t; char* text; bool tool; };      // tool — написала приставка: вивід команди, результат перевірки
static Msg* chats = nullptr;                             // AI_CHATS × AI_MSGS
static int nMsgs[AI_CHATS]; static uint8_t chatBotIdx[AI_CHATS]; static int curChat = 0;
#define nMsg nMsgs[curChat]
static inline Msg& at(int c, int i) { return chats[c * AI_MSGS + i]; }
static volatile AiState st = AI_IDLE;
static char err[96] = "";

static const AiBot BOTS[] = {
  {"Assistant", "free, no key needed",  ICON_BOT,      LOGO_BOT,      AP_KILO,    "auto", true},              // модель — з FREE_M
  {"GPT-OSS",   "open GPT, Groq key",   ICON_GPT,      LOGO_GPT,      AP_GROQ,    "openai/gpt-oss-120b", false},
  {"Gemini",    "Google key",           ICON_GEMINI,   LOGO_GEMINI,   AP_GOOGLE,  "gemini-flash-latest", true},
  {"DeepSeek",  "Pollinations, paid",   ICON_DEEPSEEK, LOGO_DEEPSEEK, AP_POLL,    "deepseek", false},
  {"ChatGPT",   "real GPT, paid key",   ICON_GPT,      LOGO_GPT,      AP_OPENAI,  "gpt-6-luna", true},              // тут була Llama: Groq вимкнув її 16.08.2026. Номери асистентів збережені в налаштуваннях, тож нові — лише в кінець
  {"Mistral",   "Mistral key",          ICON_MISTRAL,  LOGO_MISTRAL,  AP_MISTRAL, "mistral-small-latest", true},
  {"Qwen",      "Alibaba, Groq key",    ICON_QWEN,     LOGO_QWEN,     AP_GROQ,    "qwen/qwen3.8-27b", true},
  {"Custom",    "your service + model", ICON_CHAT,     LOGO_CUSTOM,     AP_POLL,    "", true},
  {"Claude",    "strongest, paid key",  ICON_CLAUDE,   LOGO_CLAUDE,   AP_CLAUDE,  "claude-opus-5-6", true},
  {"GLM",       "Z.ai, OpenRouter key", ICON_CHAT,     LOGO_CUSTOM,   AP_OPENROUTER, "~z-ai/glm-latest:free", false},
  {"Reserve",   "no key, 1 per 45 s",   ICON_CHAT,     LOGO_CUSTOM,   AP_FREE,    "openai", false},
};
// Шлюз Kilo офіційно відповідає без ключа, якщо просити безкоштовну модель (kilo.ai/docs/gateway/authentication, «Anonymous access»); межа — на адресу в інтернеті.
// Безкоштовні моделі з'являються і зникають, тож їх кілька: не відповіла одна — питання тут же йде наступній. Остання — «на розсуд Kilo», вона є завжди.
static const char* const FREE_M[] = {"particle-ai/particle-1:free", "nvidia/nemotron-3.5-super-vl:free", "kilo-auto/free"}; static const int FREE_N = 3, FREE_EYES = 2; static volatile uint8_t freeM = 0; static volatile uint32_t freeMT = 0;      // перші дві бачать картинки; freeMT — коли перейшли на запасну: за 10 хвилин знову пробуємо першу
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
  {"Kilo",         "",                     "no key needed",         "api.kilo.ai", "/api/gateway/chat/completions"},
};
const char* aiProvName(AiProv p) { return PROV[p % AP_COUNT].name; }
const char* aiProvKeyHint(AiProv p) { return PROV[p % AP_COUNT].hint; }
bool aiNeedsKey(AiProv p) { return p != AP_FREE && p != AP_KILO; }
bool aiPaid(AiProv p) { return p == AP_CLAUDE || p == AP_OPENAI || p == AP_POLL; }

// ── Ключі ────────────────────────────────────────────────────────────────────
static uint16_t keyKnown = 0, keyHas = 0;                 // біт на сервіс: раніше кожен кадр списку читав файли ключів
String aiGetKey(AiProv p) {
  String k;
  if (!aiNeedsKey(p) || p >= AP_COUNT) return k;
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
  if (!aiNeedsKey(p) || p >= AP_COUNT) return;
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
  static const uint8_t BEST[] = {2, 1, 5, 6, 9, 0, 10};       // Gemini, GPT-OSS, Mistral, Qwen, GLM, безкоштовні без ключа, запасний
  for (int pass = eyes ? 0 : 1; pass < 2; pass++) for (uint8_t b : BEST) { const AiBot& q = aiBot(b); if ((tried >> b & 1) || (!pass && !q.eyes) || !aiHasKey(q.prov) || (b != 10 && aiLimWait(b))) continue; return b; }
  return -1;
}
static AiProv curProv() { const AiBot& b = aiBot(botNow()); return b.model[0] ? b.prov : (AiProv)(vs.aiProvider % AP_COUNT); }
static const char* curModel() { const AiBot& b = aiBot(botNow()); if (freeM && millis() - freeMT > 600000) freeM = 0; return b.prov == AP_KILO ? FREE_M[freeM % FREE_N] : b.model[0] ? b.model : vs.aiModel; }

static uint8_t* shots = nullptr; static bool haveShots = false;      // кадри перевірки програми для ШІ зі зором
#define AI_PIC_MAX 400000                                             // найбільша картинка, байтів

// ── Відповідь, що пишеться зараз ─────────────────────────────────────────────
// Усе про один запит — в одному об'єкті: пише в нього лише фонова задача (спершу текст, потім довжина), читає головний потік.
// Зупинений запит лишається сам по собі й прибирає за собою: раніше «стоп» чекав, доки відповість сервер.
struct Job {
  AiProv prov; int bot; char* body = nullptr; size_t len = 0; String key, hear;            // hear — звук, який спершу треба розшифрувати
  bool code = false, alone = true;                       // code — чекаємо на програму; alone — передати питання більше нікому
  char* out = nullptr; volatile uint32_t n = 0;
  volatile bool stop = false, done = false, stray = false, fail = false, limited = false, silent = false, cut = false; volatile uint8_t ph = PH_LINK, pct = 0;
  volatile uint32_t waitTill = 0; int waitAll = 1, retryS = 0, limitS = 0; uint32_t t0 = millis(); char err[96] = "", why[96] = "", trace[160] = "";
};
static Job* job = nullptr; static portMUX_TYPE jobMux = portMUX_INITIALIZER_UNLOCKED; static volatile int strays = 0;
static char trace[160] = ""; const char* aiTrace() { return trace; }      // спроби останнього запиту: «402/5 0.4s, 200 3.1s» — команда dmesg
static uint32_t askT0 = 0, stopT = 0;                    // коли спитали; коли натиснули «стоп»
static void jobFree(Job* j) { if (!j) return; free(j->body); free(j->out); delete j; }
static void jobDrop() { jobFree(job); job = nullptr; }
static void liveAdd(Job& j, const char* s) {
  uint32_t n = j.n; char* o = j.out; if (!o) return;
  while (*s && n < AI_TEXT) { if (!n && isspace((uint8_t)*s)) { s++; continue; } o[n++] = *s++; }
  if (n >= AI_TEXT) j.cut = true; while (n >= AI_TEXT && n && (o[n - 1] & 0xC0) == 0x80) n--;   // не різати літеру UTF-8 навпіл
  o[n] = 0; j.n = n;
}
static void startJob(); static bool needEyes();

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
const char* aiLive() {
  if (st != AI_BUSY || !job || !job->out || job->hear.length()) return ""; const char* s = job->out;
  if (plainAsk && !strncmp("GUIDE", s, max<size_t>(1, min<size_t>(5, strlen(s))))) return "";
  if (twoParts) { const char* a = partTwo(s); return a ? a : ""; } return afterThink(s);
}
void aiCancel() { if (st == AI_BUSY && job && !job->stop) { job->stop = true; stopT = millis(); } }
AiPhase aiPhase() { return st == AI_BUSY && job ? (AiPhase)job->ph : PH_LINK; }
int aiSecs() { return st == AI_BUSY ? (millis() - askT0) / 1000 : 0; }
int aiSentPct() { return st == AI_BUSY && job ? job->pct : 0; }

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
static char* lostEdits = nullptr; static char* half = nullptr; static char* partCode = nullptr; static char* artBody = nullptr; static char artKind = 0, artName[41] = "";
const char* aiPendingApp() { return appOffer ? appCode : nullptr; }
const char* aiPendingAppName() { return appName; }
const char* aiPendingAppPath() { return appPath; }
const char* aiEditError() { return editErr; }
void aiEditDone() { editErr[0] = 0; }
void aiPendingAppDone() { appOffer = appNew = false; }                                  // чернетка лишається: «ні, зроби інакше» має з чого починати
void aiReoffer() { if (appCode) appOffer = true; }
static void draftDrop() { free(lostEdits); free(half); free(partCode); lostEdits = half = partCode = nullptr; free(appCode); appCode = nullptr; appOffer = appNew = false; baseFile[0] = editErr[0] = 0; free(artBody); artBody = nullptr; artKind = 0; }
void aiAppInstalled() { strlcpy(baseFile, appPath, sizeof baseFile); free(appCode); appCode = nullptr; appOffer = appNew = false; }
bool aiPendingAppNew() { bool n = appNew; appNew = false; return n; }
char aiPendingArt(const char** name, const char** body) { *name = artName; *body = artBody; return artBody ? artKind : 0; }
void aiPendingArtDone() { free(artBody); artBody = nullptr; }
bool aiPendingCmd(char* o, size_t n) { if (cmdI >= cmdN) return false; strlcpy(o, cmdQ[cmdI++], n); return true; }
void aiNote(const char* t) { if (st != AI_BUSY && *t) { push(false, t, true); if (nMsg) at(curChat, nMsg - 1).t = millis(); } }

#if HAS_PSRAM
char* luaFixSyntax(const char* s);                       // apps/lua_check.cpp
static char* readAll(const char* path, size_t max = 60000) { File f = LittleFS.open(path); size_t n = f && !f.isDirectory() ? f.size() : 0; if (!n || n > max) return nullptr; char* b = (char*)bigAlloc(n + 1); if (b) { b[f.read((uint8_t*)b, n)] = 0; vapCut(b); } return b; }      // обкладинку гри ШІ не читає
// Файл програми, про яку йде розмова: щойно встановлена, та, яку просили виправити, або остання згадана [app: …]
static const char* curFile() {
  if (baseFile[0] && LittleFS.exists(baseFile)) return baseFile; baseFile[0] = 0;
  for (int i = nMsg - 1; i >= 0; i--) {
    const char* x = at(curChat, i).text; char p[FS_PATH] = "";
    if (!strncmp(x, "Fix my app /apps/", 17) || !strncmp(x, "Fix my app /games/", 18)) { size_t n = strcspn(x + 11, "\n"); if (n < sizeof p) { memcpy(p, x + 11, n); p[n] = 0; } }
    else if (!at(curChat, i).me && (x = strstr(x, "[app: "))) { size_t n = strcspn(x + 6, "]\n"); if (n < 30) { snprintf(p, sizeof p, "/games/%.*s.vap", (int)n, x + 6); if (!LittleFS.exists(p)) snprintf(p, sizeof p, "/apps/%.*s.vap", (int)n, x + 6); } }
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
  free(c); vapCut(o); return o;
}

static size_t lineLen(const char* p) { return strcspn(p, "\n"); }
// Вирізати [a, b) і вставити позначку
static char* cut(char* a, char* b, const char* note) { size_t k = strlen(note), t = strlen(b); if ((size_t)(b - a) < k) k = b - a; memmove(a + k, b, t + 1); memcpy(a, note, k); return a + k; }
static bool fixing() {                                    // питали саме про поточну програму
  const char* x = nMsg ? at(curChat, nMsg - 1).text : ""; for (const char* k : {"Fix my app ", "TEST FAILED", "EDIT FAILED", "LOOKS WRONG", "The console tested", "There was no code"}) if (!strncmp(x, k, strlen(k))) return true; return false;
}
// Гра чи програма: рядок «type = …» у шапці, а як його немає — чи ведеться в ній рахунок
static bool isGame(const char* c) {
  const char* z = strstr(c, "]]"); for (const char* q = c; (q = strstr(q, "\ntype")) && z && q < z; q += 5) { const char* e = q + 5; while (*e == ' ') e++; if (*e == '=') { while (*++e == ' ') {} return !strncmp(e, "game", 4); } }
  return strcasestr(c, "game over") || (strcasestr(c, "score") && strstr(c, "save("));
}
static void setApp(char* code, bool same) {
  free(appCode); appCode = code; appNew = appOffer = true; editErr[0] = 0; headerName(code, appName, sizeof appName); const char* base = curFile(); char was[25] = "";
  if (base) { if (char* b = readAll(base)) { headerName(b, was, sizeof was); free(b); } }
  if (base && (same || !strcasecmp(was, appName))) strlcpy(appPath, base, sizeof appPath); else snprintf(appPath, sizeof appPath, "%s/%s.vap", isGame(code) ? "/games" : "/apps", appName);
}
// Код без шапки, у якому бракує update чи draw, хоча в поточній програмі вони є, — це не нова програма, а зміни до неї
static bool partOf(const char* body, size_t n) {
  auto has = [](const char* b, size_t k, const char* w) { const char* f = strstr(b, w); return f && f + strlen(w) <= b + k; };
  if (has(body, n, "GameOS app") || (has(body, n, "function draw") && has(body, n, "function update"))) return false;
  if (!appCode && !curFile()) return false; char* f = appCode ? nullptr : readAll(curFile()); const char* c = appCode ? appCode : f; const bool ok = c && strstr(c, "function draw"); free(f); return ok;
}
// Перша половина + дописане. Модель інколи повторює кілька останніх рядків — повтор викидаємо
static char* joinHalf(const char* a, const char* b, bool cutOff) {
  if (cutOff) return nullptr; const char* f = strstr(b, "```"); if (f) { const char* nl = strchr(f, '\n'); if (nl && nl - f < 12 && f - b < 200) b = nl + 1; }
  if (strstr(b, "GameOS app")) { const char* z = strstr(b, "\n```"); return wrapApp(b, z ? z - b : strlen(b)); }      // надіслали програму спочатку
  size_t bn = strlen(b); if (const char* z = strstr(b, "\n```")) bn = z - b; const size_t an = strlen(a); size_t over = 0;
  for (size_t k = min(min(an, bn), (size_t)400); k >= 4 && !over; k--) if (!memcmp(a + an - k, b, k)) over = k;
  if (!over) { size_t l = an; while (l && a[l - 1] != '\n') l--; const size_t t = an - l; if (t > 3 && t < bn && !memcmp(a + l, b, t)) over = t; }      // почала з початку обірваного рядка
  char* o = (char*)bigAlloc(an + bn - over + 2); if (!o) return nullptr; memcpy(o, a, an); memcpy(o + an, b + over, bn - over); o[an + bn - over] = 0; char* w = wrapApp(o, strlen(o)); free(o); return w;
}
static void takeActions(char* s, bool cutOff) {
  cmdN = cmdI = 0; editErr[0] = 0; if (!vs.aiAgent) { draftDrop(); return; }
  appOffer = false; char note[80]; free(lostEdits); free(partCode); lostEdits = partCode = nullptr;
  // 0. це друга половина програми, яка першого разу обірвалась
  if (half) {
    char* w = joinHalf(half, s, cutOff); free(half); half = nullptr; if (w) { setApp(w, false); snprintf(note, sizeof note, "[app: %s]", appName); } else { strcpy(editErr, "the app is too long: make it shorter, at most 90 lines"); strcpy(note, "(cut off)"); }
    cut(s, s + strlen(s), note); return;
  }
  // 1. правки поточної програми
  if (aiEditAny(s)) {
    char* code = nullptr; if (appCode) { code = (char*)bigAlloc(strlen(appCode) + 1); if (code) strcpy(code, appCode); } else if (const char* f = curFile()) code = readAll(f);
    if (!code) strcpy(editErr, "there is no app to edit yet: send a complete app in a ```lua block");
    else {
      AiEdit r = aiEditApply(code, s, cutOff);
      if (r.failed) { strlcpy(editErr, r.why, sizeof editErr); lostEdits = r.lost; partCode = code; code = nullptr; }      // що лягло — те лягло: решту ШІ внесе, коли надсилатиме програму цілою
      else { free(r.lost); if (char* w = wrapApp(code, strlen(code))) setApp(w, true); snprintf(note, sizeof note, r.done == 1 ? "[app: %s] 1 edit" : "[app: %s] %d edits", appName, r.done); }
      free(code);
    }
    if (editErr[0]) strcpy(note, "(an edit did not fit)");
    const char *a, *z; aiEditSpan(s, &a, &z); if (a) cut((char*)a, (char*)z, note);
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
    if (isApp && !appOffer && e && partOf(body, n)) {      // прислали лише змінені функції — ставимо їх на місце старих
      char* code = nullptr; if (appCode) { code = (char*)bigAlloc(strlen(appCode) + 1); if (code) strcpy(code, appCode); } else if (const char* f = curFile()) code = readAll(f);
      const int k = code ? aiEditParts(code, body, n) : 0; char* w = k ? wrapApp(code, strlen(code)) : nullptr; free(code);
      if (w) { setApp(w, true); snprintf(note, sizeof note, k == 1 ? "[app: %s] 1 edit" : "[app: %s] %d edits", appName, k); a = cut(a, tail, note); continue; }
    }
    if (!isApp || appOffer) { a = e ? e + 3 : body + n; if (!e) break; continue; }
    char* w = wrapApp(body, n); if (!w) return;
    if (!e && !(bare && strstr(w, "function draw") && strlen(s) < AI_TEXT - 8)) {      // обірвалось посередині: просимо дописати з того самого місця
      free(w); strcpy(editErr, "your answer was cut off"); half = dupText(body, n); a = cut(a, tail, "(cut off)"); break; }
    setApp(w, fixing()); snprintf(note, sizeof note, "[app: %s]", appName); a = cut(a, tail, note); if (bare) break;
  }
  for (char* p = s; p && *p && cmdN < 4;) { char* e = strchr(p, '\n'); size_t n = e ? e - p : strlen(p); const char* c = p; while (*c == ' ' || *c == '`') c++; if (c[0] == '$' && c[1] == ' ' && n - (c - p) > 2) { size_t m = min(n - (size_t)(c - p) - 2, sizeof cmdQ[0] - 1); memcpy(cmdQ[cmdN], c + 2, m); cmdQ[cmdN][m] = 0; for (char* q = cmdQ[cmdN]; *q; q++) if (*q == '`' || *q == '\r') *q = ' '; cmdN++; } p = e ? e + 1 : nullptr; }
}
#else
static void takeActions(char*, bool) {}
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

// ── Додатки до запитання ─────────────────────────────────────────────────────
// У тексті повідомлення вони стоять на початку: «[pic /photos/cat.jpg] [file /notes/plan.txt] саме запитання»
static const char* const HEARD = "\n[words from the sound]\n";
static bool extIs(const char* p, const char* e) { size_t a = strlen(p), b = strlen(e); return a > b && !strcasecmp(p + a - b, e); }
static bool extAny(const char* p, std::initializer_list<const char*> l) { for (const char* e : l) if (extIs(p, e)) return true; return false; }
char aiFileKind(const char* p) {
  if (extAny(p, {".vxi", ".png", ".jpg", ".jpeg", ".webp"})) return 'p'; if (extIs(p, ".vxv")) return 'v';
  if (extAny(p, {".wav", ".mp3", ".m4a", ".ogg", ".opus", ".webm", ".flac", ".mp4"})) return 's'; if (extIs(p, ".pdf")) return 'd';
  if (extAny(p, {".hex", ".eep", ".bin", ".zip", ".gz", ".vxa", ".key", ".tmp"})) return 0; return 'f';
}
bool aiAtt(const char*& p, char& kind, char* path, size_t n) {
  const char* q = p; while (*q == ' ' || *q == '\n') q++; const bool pic = !strncmp(q, "[pic /", 6); if (!pic && strncmp(q, "[file /", 7)) return false;
  q += pic ? 5 : 6; const size_t k = strcspn(q, "]\n"); if (q[k] != ']') return false; snprintf(path, n, "%.*s", (int)k, q); kind = aiFileKind(path); if (!kind) kind = 'f'; p = q + k + 1; while (*p == ' ') p++; return true;
}
static int lastAtt() { for (int i = nMsg - 1; i >= 0; i--) { const char* x = at(curChat, i).text; if (at(curChat, i).me && (!strncmp(x, "[pic /", 6) || !strncmp(x, "[file /", 7))) return i; } return -1; }
#if HAS_PSRAM
static bool needEyes() {                                  // у запитанні є картинка або кадри перевірки
  if (haveShots) return true; const int i = lastAtt(); if (i < 0 || i != nMsg - 1) return false; const char* p = at(curChat, i).text; char k, f[FS_PATH]; while (aiAtt(p, k, f, sizeof f)) if (k == 'p' || k == 'v') return true; return false;
}
#else
static bool needEyes() { return false; }
#endif

static void finish() {                                   // головний потік: запит завершився
  char* s = job->out; const bool some = s && s[0], stop = job->stop;
  strlcpy(trace, job->trace, sizeof trace);
  if (some && plainAsk && !stop && strlen(s) < 12 && !strncmp(s, "GUIDE", 5)) { forceGuide = true; jobDrop(); startJob(); return; }      // просить довідку про приставку — питаємо вдруге, вже з нею
#if HAS_PSRAM
  if (job->hear.length() && !stop) {                      // звук розшифровано: його слова стають частиною запитання
    if (some && nMsg) { Msg& m = at(curChat, nMsg - 1); String t = m.text; t += HEARD; t += s; if (char* d = dupText(t.c_str(), t.length())) { free(m.text); m.text = d; markDirty(); } jobDrop(); startJob(); return; }
    if (!job->err[0]) strcpy(job->err, "No words heard in this sound"); job->fail = true; job->limited = false;
  }
#endif
  if (job->limited && !some && !stop) {
    const int was = botNow(); tried |= 1u << was; const int n = nextBot(needEyes());
    if (n >= 0) { char t[72]; snprintf(t, sizeof t, job->silent ? "%s is silent\n%s answers" : "%s is at its limit\n%s answers", aiBot(was).name, aiBot(n).name); useBot = n; switched = true; uiToast(t, ICON_CHAT, 2600); jobDrop(); startJob(); return; }
  }
  if (some && !job->fail) aiLimDone(botNow());
  const bool broke = some && job->fail && !stop;
  if (s) { dropThink(s); takeActions(s, job->cut); aiClean(s); if (job->cut && !stop && !editErr[0] && s[0] && strlen(s) < AI_TEXT - 4) strcat(s, "..."); }
  const bool have = s && s[0];
  if (have) { push(false, s); if (nMsg) at(curChat, nMsg - 1).t = millis() - 2000; }   // бульбашка вже на екрані — вдруге не виїжджає
  st = have || stop ? AI_DONE : AI_ERROR; err[0] = 0;
  if (st == AI_ERROR) strlcpy(err, job->err[0] ? job->err : "Empty answer: ask again", sizeof err);
  if (broke && have) { char t[128]; snprintf(t, sizeof t, "The answer broke off: %s. Menu: Ask again", job->err[0] ? job->err : "no connection"); push(false, t, true); }
  jobDrop();
}

#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#endif
#include <time.h>

// Рядок у JSON; b росте в PSRAM
struct Out {
  char* b = nullptr; size_t n = 0, cap = 0; bool bad = false;
  bool room(size_t k) { if (n + k < cap) return true; size_t c = max(min(cap * 2, cap + 65536), n + k + 512); char* p = (char*)bigAlloc(c); if (!p) { bad = true; return false; } if (b) { memcpy(p, b, n); free(b); } b = p; cap = c; return true; }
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
    b[n] = 0; img += (len + 2) / 3 * 4;
  }
  size_t img = 0;                                         // скільки з цього — картинки: словами вони не рахуються
  int words() const { size_t a = 0, z = 0; for (size_t i = 0; i < n; i++) (uint8_t)b[i] < 0x80 ? a++ : z++; return (int)((a - img) / 3.5f + z / 4.6f) + (img ? 1300 : 0); }      // приблизно, у токенах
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
static bool loadPic(const char* path, Pic& o) {
  if (extIs(path, ".vxi")) { uint8_t* fb = (uint8_t*)bigAlloc(1024); bool ok = fb && vxiFrame(path, fb) && framesPng(fb, 1, o); free(fb); return ok; }
  if (extIs(path, ".vxv")) {                              // відео: два кадри, на чверті й на трьох чвертях
    File f = LittleFS.open(path); uint8_t h[14]; if (!f || f.read(h, 14) != 14 || memcmp(h, "VXV", 3) || h[4] != 128 || h[6] != 64) return false; const uint32_t fr = h[10] | h[11] << 8 | h[12] << 16; uint8_t* fb = (uint8_t*)bigCalloc(3072); if (!fr || !fb) { free(fb); return false; }
    for (int k = 0; k < 2; k++) { f.seek(14 + 1027 * (fr * (k ? 3 : 1) / 4) + 3); uint8_t* r = fb + 2048; if (f.read(r, 1024) != 1024) break; for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) if (r[y * 16 + (x >> 3)] >> (x & 7) & 1) fb[k * 1024 + (y >> 3) * 128 + x] |= 1 << (y & 7); }
    const bool ok = framesPng(fb, 2, o); free(fb); return ok;
  }
  File f = LittleFS.open(path); size_t n = f ? f.size() : 0; if (!n || n > AI_PIC_MAX || !(o.d = (uint8_t*)bigAlloc(n))) return false;
  o.n = f.read(o.d, n); o.mime = extIs(path, ".png") ? "image/png" : extIs(path, ".webp") ? "image/webp" : "image/jpeg"; return o.n == n;
}
// Текстовий файл → у запитання. Старі файли з Windows бувають у кодуванні 1251 — перетворюємо на UTF-8
static bool isUtf8(const uint8_t* p, size_t n) { for (size_t i = 0; i < n;) { const uint8_t c = p[i]; const int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1; if (k < 0) return false; for (int j = 1; j <= k; j++) if (i + j < n && (p[i + j] & 0xC0) != 0x80) return false; i += k + 1; } return true; }
static void put1251(String& s, uint8_t c) {
  static const struct { uint8_t c; const char* u; } T[] = {{0xA8, "Ё"}, {0xB8, "ё"}, {0xAA, "Є"}, {0xBA, "є"}, {0xAF, "Ї"}, {0xBF, "ї"}, {0xB2, "І"}, {0xB3, "і"}, {0xA5, "Ґ"}, {0xB4, "ґ"}, {0x96, "-"}, {0x97, "-"}, {0x91, "'"}, {0x92, "'"}, {0x93, "\""}, {0x94, "\""}, {0xAB, "\""}, {0xBB, "\""}, {0xB9, "No"}, {0x85, "..."}, {0xB0, "o"}, {0xA0, " "}};
  if (c < 0x80) { s += (char)c; return; } if (c >= 0xC0) { s += (char)(c < 0xF0 ? 0xD0 : 0xD1); s += (char)(c < 0xF0 ? c - 0xC0 + 0x90 : c - 0xF0 + 0x80); return; } for (auto& t : T) if (t.c == c) { s += t.u; return; } s += '?';
}
static void fileText(const char* path, String& s, size_t max) {
  File f = LittleFS.open(path); const char* nm = strrchr(path, '/'); nm = nm ? nm + 1 : path; char b[96]; if (!f || f.isDirectory()) { s += "\n(The file "; s += nm; s += " is not on the console any more)"; return; }
  const size_t all = f.size(), n = min(all, max); uint8_t* t = (uint8_t*)bigAlloc(n + 1); if (!t) return; const size_t got = f.read(t, n); f.close(); t[got] = 0;
  s += "\n\nThe file "; s += nm; if (n < all) { snprintf(b, sizeof b, " (only its first %u of %u bytes fit here, say so if it matters)", (unsigned)n, (unsigned)all); s += b; } s += ":\n```\n"; s.reserve(s.length() + got + 300);
  if (isUtf8(t, got > 3 && n < all ? got - 3 : got)) { size_t e = got; while (n < all && e && (t[e] & 0xC0) == 0x80) e--; for (size_t i = got >= 3 && t[0] == 0xEF && t[1] == 0xBB ? 3 : 0; i < e; i++) if (t[i]) s += (char)t[i]; } else for (size_t i = 0; i < got; i++) if (t[i]) put1251(s, t[i]);
  s += "\n```"; free(t);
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
static const char* plainQ(const char* t) { char k, f[FS_PATH]; while (aiAtt(t, k, f, sizeof f)) {} return t; }      // запитання без додатків
// hist — скільки останніх повідомлень узяти. Повертає приблизний розмір запиту в токенах; −1 — забракло пам'яті
static int buildBody(Job& j, int hist, bool lean) {
  const bool cl = j.prov == AP_CLAUDE;
  Out o; char b[160]; const auto& sty = STYLE[vs.aiStyle > 2 ? 0 : vs.aiStyle];
  o.raw("{\"model\":"); o.str(curModel()); o.raw(",\"stream\":true,"); const size_t effortAt = o.n;
  o.raw(cl ? "\"fallbacks\":\"default\",\"system\":" : "\"messages\":[{\"role\":\"system\",\"content\":");
  String sys = "You are a friendly assistant inside GameOS, an OS for a tiny handheld console with a 128x64 screen. ";
  const bool agent = vs.aiAgent && HAS_PSRAM;
  sys += sty.say; if (agent) sys += " The length limit does not apply to code.";
  sys += " Plain text only (code only as described below): no markdown, no tables, no emoji. Reply in the user's language. "
         "For math write formulas in simple LaTeX without dollar signs: \\frac{a}{b}, x^{2}, x_{1}, \\sqrt{x}, \\cdot. When solving, put each step on its own line.";
  if (netTimeValid()) { time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm); static const char* const WD[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};   // strftime() важить 3 КБ швидкої пам'яті
    snprintf(b, sizeof b, " Now it is %s, %d-%02d-%02d %02d:%02d.", WD[tm.tm_wday % 7], tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min); sys += b; }
#if HAS_PSRAM
  const char* const ask = nMsg ? plainQ(at(curChat, nMsg - 1).text) : "";
  const bool think = j.prov == AP_FREE && agent && nMsg && at(curChat, nMsg - 1).me && !fixing() && !appCode && !aboutConsole(ask);
  bool acted = false; for (int i = max(0, nMsg - 6); i < nMsg; i++) { const Msg& m = at(curChat, i); acted = acted || m.tool || strstr(m.text, "[app: ") || strstr(m.text, "[picture: ") || strstr(m.text, "[music: "); }
  plainAsk = agent && !think && !forceGuide && !acted && !appCode && !curFile() && nMsg && at(curChat, nMsg - 1).me && !fixing() && !aboutConsole(ask); j.code = agent && !think && !plainAsk;
  if (plainAsk) sys += " You can also write apps and games for this console, draw pictures, compose melodies and run console commands. If the user asks for any of that, answer with the single word GUIDE: you will get the instructions. Otherwise just answer.";      // без довідки запитання втричі дешевше — ліміту вистачає надовше
  else if (agent && (!think || curFile())) { sys += AI_GUIDE;       // розмова про програму: довідка потрібна, але подумати все одно варто
    if (j.prov != AP_FREE) sys += "You may write up to 220 lines if the task needs it. Make it look polished: animations, sound, a title and a game over screen.\n"; }
  twoParts = think;
  if (think) sys += " Work in two parts. Part 1: solve the question step by step in the user's language, at most 100 words, check numbers and look for a trap. Then write a line with only ===. Part 2, after that line: one or two complete sentences for the user that state the result itself (the number, name or time). The length limit applies to part 2.";
#endif
#if HAS_PSRAM
  if (agent && !cl && nMsg && at(curChat, nMsg - 1).me && !fixing()) if (const char* ex = lean ? nullptr : sampleFor(ask)) { sys += "Here is a complete tested app of the kind the user asks for. Start from it: keep its working mechanics, controls and speeds, change the theme and add what the user wants, give it another name and an icon of 16 rows.\n```lua\n"; sys += ex; sys += "\n```\n"; }
#endif
  if (const char* l = askLang()) { sys += " IMPORTANT: the user writes in "; sys += l; sys += ". Write your whole answer in "; sys += l; sys += "."; }
  o.str(sys.c_str()); o.raw(cl ? ",\"messages\":[" : "}");
  int first = max(0, nMsg - hist); while (first < nMsg - 1 && !at(curChat, first).me) first++;      // розмова має починатися із запитання
#if HAS_PSRAM
  String s; Pic pic[AI_ATT]; int pics = 0; const int att = lastAtt(); const bool eyes = aiBot(j.bot).eyes; bool any = false; size_t room = j.prov == AP_FREE ? 5000 : j.prov == AP_GROQ ? (lean ? 5000 : 9000) : 48000;      // стільки тексту з файлів влізе в один запит
#endif
  for (int i = first; i < nMsg; i++) {
    const Msg& m = at(curChat, i); const char* tx = m.text; const bool user = m.me || m.tool, last = i == nMsg - 1;
#if HAS_PSRAM
    if (!user && !last && at(curChat, i + 1).tool && (strstr(tx, "[app: ") || strstr(tx, "did not fit)") || strstr(tx, "[picture: ") || strstr(tx, "[music: "))) continue;      // невдалу спробу модель побачить у самому коді, позначка її лише плутає
    if (s.length()) s += "\n\n"; if (m.tool) s += "[message from the console, not from the user]\n";
    if (!user && half && i == nMsg - 2) { s += "```lua\n"; s += half; }
    else if (user) { s += m.me ? plainQ(tx) : tx; if (last && m.me && !strstr(tx, "[copied text]") && wantsClip(tx)) { if (clipText()[0]) { s += "\n[copied text]\n"; s += clipText(); } else s += "\n(Nothing is copied on the console yet. Tell the user how: Copy answer in the chat menu, or hold A on the text line of the keyboard.)"; } } else { String x = tx; for (const char* k : {"[app: ", "[picture: ", "[music: "}) { int q = x.indexOf(k), z = q < 0 ? -1 : x.indexOf('\n', q); if (q >= 0) x = x.substring(0, q) + (z < 0 ? String() : x.substring(z)); } x.trim(); s += x.length() ? x : String("Done."); }
    if (last) {
      const char* f = partCode || appCode ? nullptr : curFile(); char* code = f ? readAll(f, 24000) : nullptr; const char* c = partCode ? partCode : appCode ? appCode : code;
      if (c && agent && !half && (m.me || fixing())) {
        const bool must = fixing(), whole = must && !strncmp(tx, "EDIT FAILED", 11);
        s += must ? "\nThe code of the app now:\n```lua\n" : "\n\n(For you: this conversation is about the app below. If the request is about it, answer with edit blocks. If the user wants a different new app, send a complete new app.)\n```lua\n"; s += c; s += "\n```";
        if (whole) { s += "\nSend the whole corrected app in one ```lua block, no edit blocks."; if (lostEdits) { s += " These changes are not in the code above yet, include them:\n"; s += lostEdits; } }      // друга спроба «знайди рядки» рідко краща за першу: одразу просимо програму цілком
        else if (must) s += "\nDo not send the whole app. Send only edit blocks:\n<<<<<<< SEARCH\nlines copied from the code above\n=======\nnew lines\n>>>>>>> REPLACE";
      }
      free(code);
      for (int q = nMsg - 1; q >= 0 && q > nMsg - 4 && agent; q--) if (!at(curChat, q).me && !at(curChat, q).tool) {      // «зроби кота більшим»: код малюнка чи ноти, про які щойно йшлося
        const char* k = strstr(at(curChat, q).text, "[picture: "); const bool pc = k; if (!k) k = strstr(at(curChat, q).text, "[music: "); if (!k) break; k = strchr(k, ' ') + 1; char p[FS_PATH]; snprintf(p, sizeof p, pc ? "/images/.src/%.*s.lua" : "/music/%.*s.rtttl", (int)min(strcspn(k, "]"), (size_t)30), k);
        if (char* b = strncmp(tx, "TEST", 4) && strncmp(tx, "EDIT", 4) && strncmp(tx, "LOOKS", 5) ? readAll(p, 9000) : nullptr) { s += pc ? "\n\n(For you: the code of the last picture)\n```draw\n" : "\n\n(For you: the last melody)\n```music\n"; s += b; s += "\n```"; free(b); } break; }
    }
    if (i == att) {                                       // додатки: текст файла — у запитання, картинка — поруч
      const char* p = tx; char k, f[FS_PATH];
      while (aiAtt(p, k, f, sizeof f)) {
        if (k == 's') continue;                           // слова зі звуку вже в тексті
        if (k == 'f') { const size_t was = s.length(); if (room > 200) fileText(f, s, room); room -= min(room, s.length() - was); }
        else if (k == 'd') s += "\n(The user added a PDF. You cannot read it here: ask to open it in the web menu chat, it takes the text out of a PDF.)";
        else if (eyes && pics < AI_ATT) pics += loadPic(f, pic[pics]);
        else { uint8_t* fb = extIs(f, ".vxi") ? (uint8_t*)bigAlloc(1024) : nullptr; if (fb && vxiFrame(f, fb)) { s += "\nThe picture as text, one character is 2x2 pixels:\n"; frameText(fb, s); } else s += "\n(you cannot see pictures: tell the user to choose Gemini, Qwen, Mistral, ChatGPT or Claude in the chat menu)"; free(fb); }
      }
    }
    if (last && m.tool && haveShots && eyes && !pics) pics += framesPng(shots, 2, pic[0]);
    if (user && !last) { int q = i + 1; while (q < nMsg - 1 && !at(curChat, q).me && !at(curChat, q).tool && at(curChat, q + 1).tool && (strstr(at(curChat, q).text, "[app: ") || strstr(at(curChat, q).text, "did not fit)") || strstr(at(curChat, q).text, "[picture: ") || strstr(at(curChat, q).text, "[music: "))) q++; if (at(curChat, q).me || at(curChat, q).tool) continue; }      // далі знову користувач: одне повідомлення
    if (any || !cl) o.raw(","); any = true;
    o.raw(user ? "{\"role\":\"user\",\"content\":" : "{\"role\":\"assistant\",\"content\":");
    if (pics) {
      o.raw("["); if (!cl) { o.raw("{\"type\":\"text\",\"text\":"); o.str(s.c_str()); o.raw("}"); }
      for (int k = 0; k < pics; k++) {
        Pic& q = pic[k]; if (cl) { o.raw(k ? ",{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"" : "{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\""); o.raw(q.mime); o.raw("\",\"data\":\""); o.b64(q.d, q.n); o.raw("\"}}"); }
        else { o.raw(",{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:"); o.raw(q.mime); o.raw(";base64,"); o.b64(q.d, q.n); o.raw("\"}}"); }
        free(q.d); q.d = nullptr; q.n = 0;
      }
      if (cl) { o.raw(",{\"type\":\"text\",\"text\":"); o.str(s.c_str()); o.raw("}"); } o.raw("]"); pics = 0;
    } else o.str(s.c_str());
    s = String();
#else
    (void)last; if (i > first || !cl) o.raw(",");
    o.raw(user ? "{\"role\":\"user\",\"content\":" : "{\"role\":\"assistant\",\"content\":");
    if (last && m.me && !strstr(tx, "[copied text]") && wantsClip(tx)) { String z(tx); z += clipText()[0] ? "\n[copied text]\n" : "\n(Nothing is copied on the console yet: tell the user.)"; z += clipText(); o.str(z.c_str()); } else o.str(tx);
#endif
    o.raw("}");
  }
  o.raw("]"); const int est = o.words();
  // скільки можна написати у відповідь: у Groq запит і відповідь разом мають влізти у 8000 токенів на хвилину
  int tok = agent ? tokensFor(j.prov) : cl ? 4000 : sty.tokens + (j.prov == AP_GOOGLE || j.prov == AP_OPENAI ? 2000 : 200); if (agent && j.prov == AP_GROQ) tok = constrain(7600 - est, 1000, 5000);
  snprintf(b, sizeof b, ",\"%s\":%d}", j.prov == AP_OPENAI ? "max_completion_tokens" : "max_tokens", tok); o.raw(b);
  // скільки думати: на звичайне запитання — трохи (відповідь приходить утричі швидше), над програмою — більше
  const char* e = j.code ? "medium" : "low"; b[0] = 0;
  if (cl) snprintf(b, sizeof b, "\"output_config\":{\"effort\":\"%s\"},", e); else if (j.prov == AP_GROQ && strstr(curModel(), "gpt-oss")) snprintf(b, sizeof b, "\"reasoning_effort\":\"%s\",\"include_reasoning\":false,", e);
  else if (j.prov == AP_GOOGLE || j.prov == AP_OPENAI) snprintf(b, sizeof b, "\"reasoning_effort\":\"%s\",", e); else if (j.prov == AP_OPENROUTER) snprintf(b, sizeof b, "\"reasoning\":{\"effort\":\"%s\",\"exclude\":true},", e); else if (j.prov == AP_KILO) strcpy(b, "\"reasoning\":{\"effort\":\"low\",\"exclude\":true},");      // самі роздуми не потрібні: це 600 КБ трафіку замість 60
  const size_t k = strlen(b); if (!o.b || !o.room(k + 1) || o.bad) { free(o.b); return -1; } memmove(o.b + effortAt + k, o.b + effortAt, o.n - effortAt + 1); memcpy(o.b + effortAt, b, k); o.n += k;
  free(j.body); j.body = o.b; j.len = o.n; return est;
}
// Довга розмова не має закінчуватись помилкою «too long»: якщо запит завеликий, беремо менше старих повідомлень
static bool makeBody(Job& j) {
#if HAS_PSRAM
  static const uint8_t HIST[] = {14, 6, 2, 1}; const int most = j.prov == AP_GROQ ? 5600 : j.prov == AP_FREE ? 9000 : 100000;
  for (int k = 0; k < 4; k++) { const int est = buildBody(j, HIST[k], k > 1); if (est < 0) return false; if (est < most) break; }
  return true;
#else
  return buildBody(j, 6, false) >= 0;
#endif
}

#if !defined(GAMEOS_EMU)
// Читання відповіді: HTTP/1.1 із chunked-передачею, рядок за рядком
struct Reader {
  WiFiClientSecure& c; volatile bool& stop; uint32_t lim; bool chunked = false; int32_t left = -1; bool end = false, clean = false, silent = false; uint32_t t0 = millis();      // clean — відповідь дочитано до кінця; silent — сервер замовк
  uint8_t buf[512]; int have = 0, pos = 0;
  Reader(WiFiClientSecure& cl, volatile bool& st, uint32_t ms) : c(cl), stop(st), lim(ms) {}
  int rawByte() {
    while (pos >= have) {
      if (stop) return -1;
      int a = c.available();
      if (a > 0) { have = c.read(buf, min(a, (int)sizeof buf)); pos = 0; if (have <= 0) { have = 0; return -1; } t0 = millis(); break; }      // межа — на мовчання, а не на всю відповідь
      if (!c.connected()) return -1;
      if (millis() - t0 > lim) { silent = true; return -1; }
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
      left = strtol(h, nullptr, 16); if (left <= 0) { end = true; clean = !silent && !stop; if (clean) rawLine(h, sizeof h); return -1; }
    }
    if (!chunked && left == 0) { end = clean = true; return -1; }
    int v = rawByte(); if (v < 0) { end = true; clean = !chunked && left < 0 && !silent && !stop; return -1; }
    if (left > 0) left--;
    return v;
  }
  int line(char* o, int cap) { int n = 0; for (;;) { int v = byte(); if (v < 0) { o[n] = 0; return n ? n : -1; } if (v == '\n') break; if (v != '\r' && n < cap - 1) o[n++] = v; } o[n] = 0; return n; }
};

static WiFiClientSecure* newTls() { WiFiClientSecure* c = new (std::nothrow) WiFiClientSecure(); if (c) { c->setInsecure(); c->setTimeout(12); c->setHandshakeTimeout(12); } return c; }
#if HAS_PSRAM
// З'єднання наперед: рукостискання TLS триває близько секунди. Поки людина пише запитання, воно вже зроблене; після відповіді — чекає на наступне
static struct { WiFiClientSecure* c; AiProv p; uint32_t t; } idle = {nullptr, AP_FREE, 0}; static volatile bool warming = false;
static WiFiClientSecure* idleSwap(WiFiClientSecure* c, AiProv p, bool& same) { portENTER_CRITICAL(&jobMux); WiFiClientSecure* was = idle.c; same = was && idle.p == p && millis() - idle.t < 50000; idle.c = c; idle.p = p; idle.t = millis(); portEXIT_CRITICAL(&jobMux); return was; }
static WiFiClientSecure* idleTake(AiProv p) { bool same; WiFiClientSecure* c = idleSwap(nullptr, p, same); if (c && (!same || !c->connected())) { delete c; c = nullptr; } return c; }
static void idlePut(AiProv p, WiFiClientSecure* c) { bool same; delete idleSwap(c, p, same); }
static void warmTask(void* a) { const AiProv p = (AiProv)(uintptr_t)a; { WiFiClientSecure* c = newTls(); if (c && !netLink(c, nullptr, PROV[p].host, 443, 9000)) idlePut(p, c); else delete c; } warming = false; vTaskDelete(nullptr); }
void aiWarm() {
  if (st == AI_BUSY || warming || WiFi.status() != WL_CONNECTED) return; tried = 0; const int n = vs.aiBot ? vs.aiBot : nextBot(false); if (n < 0) return;
  const AiBot& b = aiBot(n); const AiProv p = b.model[0] ? b.prov : (AiProv)(vs.aiProvider % AP_COUNT); if (!aiHasKey(p)) return;
  portENTER_CRITICAL(&jobMux); const bool have = idle.c && idle.p == p && millis() - idle.t < 40000; portEXIT_CRITICAL(&jobMux); if (have) return;
  warming = true; if (xTaskCreatePinnedToCore(warmTask, "ailink", 7168, (void*)(uintptr_t)p, 1, nullptr, 0) != pdPASS) warming = false;
}
#else
static WiFiClientSecure* idleTake(AiProv) { return nullptr; }
static void idlePut(AiProv, WiFiClientSecure* c) { delete c; }
void aiWarm() {}
#endif

// Скільки чекати на сервер, що мовчить: спершу він думає, а коли вже почав писати — паузи короткі
static uint32_t patience(const Job& j) { return j.prov == AP_KILO ? (j.code ? 45000 : 20000) : j.prov == AP_FREE || j.code ? 75000 : HAS_PSRAM ? 35000 : 45000; }
static const uint32_t PAUSE_MAX = 25000, ALL_MAX = 240000;
enum : int { NE_SILENT = -40 };
// Повертає код HTTP; < 0 — мережа. Усі важкі об'єкти живуть лише тут і звільняються при виході.
static int request(Job& j) {
  const Prov& p = PROV[j.prov]; std::unique_ptr<WiFiClientSecure> tls(idleTake(j.prov)); bool warm = (bool)tls;
  const int CAP = HAS_PSRAM ? 8192 : 2048; std::unique_ptr<char, void (*)(void*)> lb((char*)bigAlloc(CAP), free); char* l = lb.get(); if (!l) return NE_MEM;
  std::unique_ptr<Reader> r; uint32_t dns = 0, link = 0; const uint32_t t0 = millis(); j.retryS = 0; j.pct = 0;
  for (;;) {
    if (!tls) {
      j.ph = PH_LINK; tls.reset(newTls()); if (!tls) return NE_MEM; int te = 0;
      if (const int e = netLink(tls.get(), nullptr, p.host, 443, 10000, &dns, &link, &te)) { netNote(p.host, e, dns, link, dns + link, 0, te); return e; }
    }
    if (j.stop) return 0;
    j.ph = PH_SEND; bool sent;
    { String h; h.reserve(420);
      h = String("POST ") + p.path + " HTTP/1.1\r\nHost: " + p.host + "\r\nUser-Agent: GameOS\r\nAccept: text/event-stream\r\nContent-Type: application/json\r\nConnection: " + (HAS_PSRAM ? "keep-alive" : "close") + "\r\nContent-Length: " + String(j.len) + "\r\n";
      if (j.prov == AP_CLAUDE) h += "x-api-key: " + j.key + "\r\nanthropic-version: 2026-10-21\r\nanthropic-beta: server-side-fallback-2026-07-01\r\n";
      else if (j.key.length()) h += "Authorization: Bearer " + j.key + "\r\n";
      h += "\r\n"; sent = tls->write((const uint8_t*)h.c_str(), h.length()) > 0; }
    for (size_t k = 0; sent && k < j.len;) { const int w = tls->write((const uint8_t*)j.body + k, min((size_t)(HAS_PSRAM ? 4096 : 1024), j.len - k)); if (w <= 0 || j.stop) { sent = false; break; } k += w; j.pct = k * 100 / j.len; }
    if (j.stop) return 0;
    if (sent) { j.ph = PH_THINK; r.reset(new (std::nothrow) Reader(*tls, j.stop, patience(j))); if (!r) return NE_MEM; if (r->rawLine(l, CAP) >= 12) break; if (j.stop) return 0; if (r->silent) { netNote(p.host, NE_SILENT, dns, link, millis() - t0, 0); return NE_SILENT; } }
    if (!warm) { netNote(p.host, NE_CUT, dns, link, millis() - t0, 0); return NE_CUT; }
    warm = false; r.reset(); tls.reset();                 // сервер уже закрив це з'єднання: починаємо з нового, для людини це не помилка
  }
  int code = atoi(l + 9); bool sse = false, keep = HAS_PSRAM;
  while (r->rawLine(l, CAP) > 0) {
    for (char* q = l; *q && *q != ':'; q++) *q = tolower(*q);
    if (!strncmp(l, "transfer-encoding:", 18) && strstr(l, "chunked")) r->chunked = true;
    else if (!strncmp(l, "content-length:", 15)) r->left = atoi(l + 15);
    else if (!strncmp(l, "content-type:", 13) && strstr(l, "event-stream")) sse = true;
    else if (!strncmp(l, "connection:", 11) && strstr(l, "close")) keep = false;
    else if (!strncmp(l, "retry-after:", 12)) j.retryS = atoi(l + 12);
    else if (strstr(l, "ratelimit")) aiLimHeader(j.bot, l);
  }
  auto done = [&](int v) {                                // повністю дочитане з'єднання лишаємо на наступне запитання
    netNote(p.host, v, dns, link, millis() - t0, j.n, 0, warm); if (keep && !r->end && !j.stop) { r->lim = 500; r->t0 = millis(); while (r->byte() >= 0) {} } if (keep && r->clean && (r->chunked || r->left == 0) && !j.stop) idlePut(j.prov, tls.release()); return v;
  };
  if (code != 200) {                                        // сервіс сам пояснює, що не так: «credit balance is too low», «model not found»
    r->lim = 8000; int n = 0; for (int v; n < CAP - 1 && (v = r->byte()) >= 0;) l[n++] = v; l[n] = 0; j.why[0] = 0; const bool all = strstr(l, "PROMOTION_MODEL_LIMIT"); j.limitS = code == 429 && (j.prov != AP_KILO || all) ? aiLimHit(j.bot, all && !j.retryS ? 1800 : j.retryS, l) : 0;
    if (const char* m = strstr(l, "\"message\"")) { m = strchr(m + 9, '"'); if (m) { m++; size_t k = 0; while (*m && *m != '"' && k < sizeof j.why - 1) { if (*m == '\\') m++; if (!*m) break; j.why[k++] = *m++; } j.why[k] = 0; } } if (all) strcpy(j.why, "PROMOTION");
    return done(code);
  }
  if (!sse) {                                             // сервіс не вміє потоком — уся відповідь одразу
    int n = 0; for (int v; n < CAP - 1 && (v = r->byte()) >= 0;) l[n++] = v; l[n] = 0;
    JsonDocument flt; flt["choices"][0]["message"]["content"] = true; JsonDocument d;
    if (!deserializeJson(d, (const char*)l, DeserializationOption::Filter(flt))) liveAdd(j, d["choices"][0]["message"]["content"] | "");
    return done(200);
  }
  JsonDocument flt; flt["choices"][0]["delta"]["content"] = true; flt["choices"][0]["finish_reason"] = true; flt["error"]["message"] = true;
  if (j.prov == AP_CLAUDE) { flt["type"] = true; flt["delta"]["type"] = true; flt["delta"]["text"] = true; flt["delta"]["stop_reason"] = true; }
  bool fin = false; const uint32_t wait = j.prov == AP_KILO ? (j.code ? 60000 : 25000) : j.code ? 130000 : 50000;      // fin — сервіс сказав, що це кінець
  while (!j.stop && !fin && r->line(l, CAP) >= 0) {
    if (millis() - t0 > ALL_MAX || (!j.n && millis() - t0 > wait)) { r->silent = true; break; }      // шлюзи шлють «ще працюю» й тоді, коли відповіді вже не буде
    if (strncmp(l, "data:", 5)) continue;
    const char* d = l + 5; while (*d == ' ') d++;
    if (!strncmp(d, "[DONE]", 6)) { fin = true; break; }
    JsonDocument doc; if (deserializeJson(doc, d, DeserializationOption::Filter(flt))) continue;
    if (doc["error"]["message"].is<const char*>() && !j.n) { strlcpy(j.why, doc["error"]["message"] | "", sizeof j.why); return 500; }
    const uint32_t was = j.n;
    if (j.prov == AP_CLAUDE) {                              // події content_block_delta; роздуми приходять окремим типом і не показуються
      if (!strcmp(doc["delta"]["type"] | "", "text_delta")) liveAdd(j, doc["delta"]["text"] | "");
      const char* why = doc["delta"]["stop_reason"] | ""; if (!strcmp(why, "refusal") && !j.n) return 451; if (!strcmp(why, "max_tokens")) j.cut = true;
      if (!strcmp(doc["type"] | "", "message_stop")) fin = true;
    } else { liveAdd(j, doc["choices"][0]["delta"]["content"] | ""); const char* why = doc["choices"][0]["finish_reason"] | ""; if (!strcmp(why, "length")) j.cut = true; if (*why && r->clean) fin = true; if (*why) j.ph = PH_DONE; }
    if (j.n && !was) { j.ph = PH_WRITE; r->lim = PAUSE_MAX; }
    if (j.n >= AI_TEXT - 4) { j.cut = true; break; }
  }
  if (j.stop || fin || r->clean || j.ph == PH_DONE || j.cut) return done(200);
  j.cut = true; const int e = r->silent ? NE_SILENT : NE_CUT; netNote(p.host, e, dns, link, millis() - t0, j.n); return e;      // обірвалось посередині
}

static uint32_t freeAt = 0;                               // коли безкоштовний сервіс відповів востаннє
static void nap(Job& j, int s) { j.waitAll = s; j.ph = PH_PAUSE; uint32_t t = millis() + s * 1000u; j.waitTill = t ? t : 1; while ((int32_t)(j.waitTill - millis()) > 0 && !j.stop) vTaskDelay(pdMS_TO_TICKS(100)); j.waitTill = 0; }
static int hearFile(Job& j);
// Та сама розмова — іншій безкоштовній моделі: у запиті міняється лише її назва на самому початку
static bool nextFree(Job& j) {
  const char* z = strchr(j.body, ','); if (!z) return false; const uint8_t m = (freeM + 1) % (strstr(j.body, "\"image_url\"") ? FREE_EYES : FREE_N); char h[80]; const size_t k = snprintf(h, sizeof h, "{\"model\":\"%s\"", FREE_M[m]), rest = j.len - (z - j.body);
  char* b = (char*)bigAlloc(k + rest + 1); if (!b) return false; memcpy(b, h, k); memcpy(b + k, z, rest + 1); free(j.body); j.body = b; j.len = k + rest; freeM = m; freeMT = millis(); j.cut = false; return true;
}
static void work(Job& j) {
  int code = 0, limited = 0, models = 0, busy = 0;
  // Сервіс зазвичай не відмовляє, а мовчки тримає запит до кінця своєї паузи: показуємо, скільки її лишилось
  if (j.prov == AP_FREE && freeAt && millis() - freeAt < 43000) { j.waitAll = (45000 - (millis() - freeAt)) / 1000; const uint32_t t = freeAt + 45000; j.waitTill = t ? t : 1; }
  const bool hear = HAS_PSRAM && j.hear.length();
  for (int tr = 0; tr < 3 && !j.stop; tr++) {
    const uint32_t t0 = millis(); j.why[0] = 0; code = hear ? hearFile(j) : request(j); { size_t n = strlen(j.trace); snprintf(j.trace + n, sizeof j.trace - n, "%s%d/%d %.1fs", n ? ", " : "", code, j.retryS, (millis() - t0) / 1000.0f); }
    if (j.prov == AP_FREE && code == 200) { freeAt = millis(); if (!freeAt) freeAt = 1; }
    j.waitTill = 0;
    if (code == 400 && strstr(j.why, "reasoning")) {      // модель не знає цього поля — питаємо без нього
      char* a = strstr(j.body, "\"reasoning"); char* z = a ? strstr(a, a[10] == '"' ? "}," : ",") : nullptr; if (z && a - j.body < 300) { z += a[10] == '"' ? 2 : 1; memmove(a, z, j.body + j.len - z + 1); j.len -= z - a; continue; }
    }
    if (j.prov == AP_KILO && code == 429 && j.retryS > 0 && j.retryS < 4 && !strstr(j.why, "PROMOTION") && !busy++) { tr--; for (int k = 0; k < j.retryS * 10 + 5 && !j.stop; k++) vTaskDelay(pdMS_TO_TICKS(100)); continue; }      // «зайнята, спробуйте за секунду»
    if (j.prov == AP_KILO && !j.n && !j.stop && code != NE_MEM && !(code <= NE_DNS && code >= NE_TLS) && !strstr(j.why, "PROMOTION") && ++models < FREE_N && nextFree(j)) { tr--; continue; }      // ця модель зайнята чи зникла — відповість сусідня
    if (j.n || code == 200 || code == 400 || code == 401 || code == 403 || code == 404) break;
    if (code == 402 && j.prov == AP_FREE && limited < 4 && j.retryS < 120) { limited++; tr--; nap(j, constrain(j.retryS > 0 ? j.retryS : 45, 1, 60) + 1); continue; }      // одна відповідь на 45 с на всю мережу Wi-Fi: чекаємо самі й рівно стільки, скільки каже сервіс
    if (code == 429 && j.prov != AP_FREE && tr < 2 && j.limitS <= (j.alone ? 62 : 6)) { nap(j, j.limitS + 1); continue; }      // ліміт «за хвилину» майже минув: дочекатись швидше, ніж міняти асистента
    if (code == 402 || code == 413 || code == 451 || (code == 429 && j.prov != AP_FREE)) break;
    if (tr && !j.alone) break; if (code == NE_SILENT && (tr || !j.alone)) break;                    // мовчить: краще спитати іншого, ніж чекати ще стільки ж
    for (int k = 0; k < (code == 429 ? 25 : 6) && !j.stop; k++) vTaskDelay(pdMS_TO_TICKS(100));      // безкоштовний сервіс відповідає по одному запиту — трохи чекаємо
  }
  if (j.stop || code == 200) { if (!j.stop && !j.n) { j.fail = true; j.limited = !aiPaid(j.prov) && !hear; strcpy(j.err, j.cut ? "Thought too long: ask shorter" : "Empty answer: ask again"); } return; }
  char e[96]; const bool net = code < 0; if (net && code != NE_MEM) { const int b = netBlame(code); if (b == NE_NONET || b == NE_LOGIN) code = b; }      // цей сервіс чи весь інтернет?
  j.silent = code == NE_SILENT; j.fail = true;
  j.limited = !hear && !aiPaid(j.prov) && code != NE_NONET && code != NE_LOGIN && code != NE_MEM && (net || code == 404 || code == 413 || code == 429 || code >= 500 || (!vs.aiBot && code >= 400));
  switch (code) {
    case 401: case 403: strcpy(e, "Wrong key: check Keys"); break;
    case 402: if (j.prov == AP_FREE && j.retryS >= 120) snprintf(e, sizeof e, "Free limit is used up. Wait %d h or add a free key", (j.retryS + 3599) / 3600); else strcpy(e, j.prov == AP_FREE ? "Free AI: 1 answer per 45 s, wait" : "No credits left on this key"); break;
    case 451: strcpy(e, "The AI declined to answer this"); break;
    case 413: strcpy(e, j.prov == AP_GROQ ? "Too long for free Groq: start a new chat" : "The file is too big for this AI"); break;
    case 404: case 400: strlcpy(e, j.why[0] ? j.why : "Model is not available", sizeof e); break;
    case 429: if (j.prov == AP_OPENAI && strstr(j.why, "quota")) strcpy(e, "No money on the OpenAI account"); else { char t[48]; aiLimText(j.bot, t, sizeof t); snprintf(e, sizeof e, "%s %s", aiBot(j.bot).name, t); } break;
    case NE_SILENT: snprintf(e, sizeof e, "%s does not answer", aiBot(j.bot).name); break;
    default: netWhy(code, e, sizeof e);
  }
  strlcpy(j.err, e, sizeof j.err);
}
static void worker(void* arg) {
  Job* j = (Job*)arg; work(*j);                           // тут живуть TLS, JSON, рядки — і зникають до видалення задачі
  portENTER_CRITICAL(&jobMux); const bool mine = j->stray; if (mine) strays = strays - 1; j->done = true; portEXIT_CRITICAL(&jobMux);
  if (mine) jobFree(j);                                   // людина вже натиснула «стоп» і пішла далі
  vTaskDelete(nullptr);
}

// ── Голос → текст ────────────────────────────────────────────────────────────
static volatile AiState hearSt = AI_IDLE; static volatile bool hearStop = false; static char heard[320] = "";
struct Hear {
  uint8_t* wav; size_t n; String key; bool ua; const char* path = nullptr; volatile bool* stop = &hearStop; char* out = heard; size_t cap = sizeof heard; Job* j = nullptr;
  Hear(uint8_t* w, size_t k, const String& s, bool u) : wav(w), n(k), key(s), ua(u) {}
};      // wav у пам'яті або файл path
static int hearReq(const Hear& h) {
  volatile bool& hearStop = *h.stop; char* const heard = h.out; File src; if (h.path) { src = LittleFS.open(h.path); if (!src) return NE_FILE; } const size_t len = h.path ? src.size() : h.n; const char* nm = h.path ? strrchr(h.path, '/') + 1 : "voice.wav"; const char* ext = strrchr(nm, '.');
  const Prov& p = PROV[AP_GROQ]; static const char B[] = "----gameosvoice";
  std::unique_ptr<WiFiClientSecure> own(idleTake(AP_GROQ)); if (!own) { own.reset(newTls()); if (!own) return NE_MEM; if (const int e = netLink(own.get(), nullptr, p.host, 443, 10000)) return e; } WiFiClientSecure& tls = *own;
  auto field = [](const char* n, const char* v) { return String("--") + B + "\r\nContent-Disposition: form-data; name=\"" + n + "\"\r\n\r\n" + v + "\r\n"; };
  String a = field("model", "whisper-large-v3-turbo") + field("response_format", "text") + (h.ua ? field("language", "uk") : String());
  a += String("--") + B + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice" + (ext ? ext : ".wav") + "\"\r\nContent-Type: application/octet-stream\r\n\r\n";
  String z = String("\r\n--") + B + "--\r\n";
  tls.print(String("POST /openai/v1/audio/transcriptions HTTP/1.1\r\nHost: ") + p.host + "\r\nUser-Agent: GameOS\r\nConnection: close\r\nAuthorization: Bearer " + h.key +
            "\r\nContent-Type: multipart/form-data; boundary=" + B + "\r\nContent-Length: " + String(a.length() + len + z.length()) + "\r\n\r\n" + a);
  { const size_t PART = h.path ? 4096 : 1024; std::unique_ptr<uint8_t, void (*)(void*)> t(h.path ? (uint8_t*)bigAlloc(PART) : nullptr, free); if (h.path && !t) return NE_MEM;
    for (size_t s = 0; s < len;) { if (hearStop) return 0; const uint8_t* q = h.path ? t.get() : h.wav + s; size_t m = min(PART, len - s); if (h.path && src.read(t.get(), m) != m) return NE_FILE; for (size_t d = 0; d < m;) { const int k = tls.write(q + d, m - d); if (k <= 0) return NE_CUT; d += k; } s += m; if (h.j) h.j->pct = (uint64_t)s * 100 / len; } }
  if (h.j) h.j->ph = PH_HEAR;
  tls.print(z);
  std::unique_ptr<Reader> r(new (std::nothrow) Reader(tls, hearStop, h.path ? 60000 : 20000)); if (!r) return NE_MEM;
  char l[256]; if (r->rawLine(l, sizeof l) < 12) return r->silent ? NE_SILENT : NE_CUT;
  int code = atoi(l + 9);
  while (r->rawLine(l, sizeof l) > 0) { for (char* q = l; *q && *q != ':'; q++) *q = tolower(*q); if (!strncmp(l, "transfer-encoding:", 18) && strstr(l, "chunked")) r->chunked = true; else if (!strncmp(l, "content-length:", 15)) r->left = atoi(l + 15); }
  if (code != 200) return code;
  int n = 0; for (int v; n < (int)h.cap - 1 && !hearStop && (v = r->byte()) >= 0;) if (v >= 32 && (n || v != ' ')) heard[n++] = v;
  while (n && (heard[n - 1] == ' ')) n--;
  while (n >= (int)h.cap - 4 && n && (heard[n - 1] & 0xC0) == 0x80) n--; if (n >= (int)h.cap - 5 && n && (uint8_t)heard[n - 1] >= 0xC0) n--;   // не різати літеру навпіл
  heard[n] = 0; return 200;
}
static void hearTask(void* arg) {
  Hear* h = (Hear*)arg; int code = hearReq(*h); free(h->wav); delete h;
  if (code == 401 || code == 403) strcpy(heard, "Wrong Groq key"); else if (code == NE_SILENT) strcpy(heard, "The server is silent, try again"); else if (code != 200) netWhy(code, heard, sizeof heard);
  hearSt = hearStop ? AI_IDLE : code == 200 ? AI_DONE : AI_ERROR; vTaskDelete(nullptr);
}
// Звуковий файл, доданий до запитання: слова з нього потрапляють у саме запитання
static int hearFile(Job& j) { j.ph = PH_SEND; Hear h(nullptr, 0, aiGetKey(AP_GROQ), false); h.path = j.hear.c_str(); h.stop = &j.stop; h.out = j.out; h.cap = 6000; h.j = &j; const int c = hearReq(h); if (c == 200) j.n = strlen(j.out); else j.out[0] = 0; return c; }
bool aiHear(uint8_t* wav, size_t n, bool ukrainian) {
  if (hearSt == AI_BUSY) return false;
  Hear* h = new (std::nothrow) Hear(wav, n, aiGetKey(AP_GROQ), ukrainian); if (!h) return false;
  heard[0] = 0; hearStop = false; hearSt = AI_BUSY;
  if (xTaskCreatePinnedToCore(hearTask, "voice", 9216, h, 1, nullptr, 0) != pdPASS) { hearSt = AI_IDLE; delete h; return false; }
  return true;
}
AiState aiHearState() { return hearSt; }
void aiHearCancel() { hearStop = true; }
const char* aiHeard() { return heard; }

#endif
// Підготовка запиту, спільна для приставки й емулятора: ключ, звук, тіло
static Job* newJob() {
  err[0] = 0; const AiProv p = curProv(); auto no = [](const char* e) -> Job* { strlcpy(err, e, sizeof err); st = AI_ERROR; return nullptr; };
  if (aiNeedsKey(p) && !aiHasKey(p)) return no(aiPaid(p) ? "Paid key needed: open Keys" : "Free key needed: open Keys");
  Job* j = new (std::nothrow) Job(); if (!j) return no("Not enough memory");
  j->prov = p; j->bot = botNow(); j->key = aiGetKey(p); j->out = (char*)bigAlloc(AI_TEXT + 8); if (!j->out) { jobFree(j); return no("Not enough memory"); } j->out[0] = 0;
  { const uint32_t was = tried; tried |= 1u << j->bot; j->alone = aiPaid(p) || nextBot(needEyes()) < 0; tried = was; }
#if HAS_PSRAM
  const int a = lastAtt(); if (a >= 0 && a == nMsg - 1 && !strstr(at(curChat, a).text, HEARD)) {
    const char* q = at(curChat, a).text; char k, f[FS_PATH]; while (aiAtt(q, k, f, sizeof f)) if (k == 's') { if (!aiHasKey(AP_GROQ)) { jobFree(j); return no("Sound needs a free Groq key: open Keys"); } j->hear = f; j->ph = PH_SEND; return j; }
  }
#endif
  if (!makeBody(*j)) { jobFree(j); return no("Not enough memory"); }
  return j;
}
#if !defined(GAMEOS_EMU)
static void startJob() {
  auto no = [](const char* e) { strlcpy(err, e, sizeof err); st = AI_ERROR; };
  if (WiFi.status() != WL_CONNECTED) return no("Connect to Wi-Fi first");
#if !HAS_PSRAM
  // Без PSRAM захищеному з'єднанню потрібен великий суцільний блок: якщо Bluetooth ні з чим не з'єднаний — вимикаємо його
  extern bool btEnabled(); extern bool btConnected(); extern void btSetEnabled(bool on);
  if (ESP.getMaxAllocHeap() < 52000 && btEnabled() && !btConnected()) { btSetEnabled(false); extern bool bleStackUp(); for (int i = 0; i < 75 && bleStackUp(); i++) delay(20); }   // вимкнення йде у фоні: чекаємо, поки звільниться пам'ять
  if (ESP.getMaxAllocHeap() < 40000) return no("Bluetooth holds the memory");
#endif
  Job* j = newJob(); if (!j) return;
  job = j; st = AI_BUSY; if (xTaskCreatePinnedToCore(worker, "ai", 9216, j, 1, nullptr, 0) != pdPASS) { jobDrop(); no("Not enough memory"); }
}
int aiWaitAll() { return job ? job->waitAll : 1; }
int aiWaitLeft() { const uint32_t w = st == AI_BUSY && job && !job->n ? job->waitTill : 0; const int l = w ? (int)((int32_t)(w - millis()) / 1000) + 1 : 0; return max(l, 0); }
AiState aiState() {
  chatsLoad();
  if (st == AI_BUSY && job) {
    if (job->done) finish();
#if HAS_PSRAM
    else if (job->stop && strays < 3 && millis() - stopT > 150) {      // сервер ще мовчить, але «стоп» — це стоп: запит докінчить себе сам
      Job* z = new (std::nothrow) Job(); char* t = z ? dupText(job->out, job->n) : nullptr;
      if (t) { z->prov = job->prov; z->bot = job->bot; z->out = t; z->n = job->n; z->stop = true; portENTER_CRITICAL(&jobMux); const bool late = job->done; if (!late) { job->stray = true; strays = strays + 1; } portEXIT_CRITICAL(&jobMux); if (late) jobFree(z); else job = z; finish(); } else delete z;
    }
#endif
  }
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
void aiWarm() {}
int aiWaitAll() { return 20; }
static bool ext = false; static volatile int extSt = 0;       // міст до справжнього ШІ (tools/emulator/ai_bridge.py): 1 — запит чекає, 2 — забрали
extern "C" void emu_ai_ext(int on) { ext = on; }
extern "C" int emu_ai_poll(char* out, int n) {              // рядки: сервер, шлях, номер сервісу, ключ; далі тіло запиту
  if (!ext || extSt != 1 || !job) return 0; Job& j = *job; extSt = 2; const Prov& p = PROV[j.prov];
  int k = snprintf(out, n, "%s\n%s\n%d\n%s\n", p.host, p.path, (int)j.prov, j.key.c_str()); k += snprintf(out + k, n - k, "%s", j.body); return k;
}
extern "C" void emu_ai_answer(const char* text, const char* error) { if (extSt != 2) return; strlcpy(fake, text, sizeof fake); if (*error && job) { strlcpy(job->err, error, sizeof job->err); job->fail = true; } askT = millis(); extSt = 0; }
extern "C" int emu_ai_body(char* out, int n) { Job j; j.prov = curProv(); j.bot = botNow(); if (!makeBody(j)) return 0; int k = min(n, (int)j.len); memcpy(out, j.body, k); free(j.body); return j.len; }      // тіло справжнього запиту — для перевірки
static void startJob() {
  Job* j = newJob(); if (!j) return; job = j; st = AI_BUSY; askT = millis(); if (j->hear.length()) { strcpy(fake, "сьогодні ввечері о сьомій репетиція"); return; }
  if (ext) { fake[0] = 0; extSt = 1; return; }
  const char* q = nMsg ? at(curChat, nMsg - 1).text : "";
  if (strstr(q, "limit demo") && botNow()) { aiLimHit(botNow(), 0, botNow() == 2 ? "\"quotaId\": \"GenerateRequestsPerDayPerProjectPerModel-FreeTier\" limit: 20, model" : "Rate limit reached: Limit 100. Please try again in 7m12.5s."); j->limited = j->fail = true; snprintf(j->err, sizeof j->err, "%s: limit", aiBot(j->bot).name); return; }
  if (strstr(q, "silent demo")) { fake[0] = 0; j->silent = j->fail = true; j->limited = botNow() > 0; snprintf(j->err, sizeof j->err, "%s does not answer", aiBot(j->bot).name); return; }
  if (strstr(q, "TEST FAILED")) { strcpy(fake, "Знайшов помилку: забув задати швидкість.\n<<<<<<< SEARCH\n  by = by + speed * dt\n=======\n  by = by + (40 + n * 4) * dt\n>>>>>>> REPLACE"); return; }
  if (strstr(q, "faster")) { strcpy(fake, "Зробив швидшою.\n```edit\n<<<<<<< SEARCH\nby = by + (40 + n * 4) * dt\n=======\n  by = by + (70 + n * 8) * dt\n>>>>>>> REPLACE\n```"); return; }
  if (strstr(q, "wrong edit")) { strcpy(fake, "<<<<<<< SEARCH\nno such line\n=======\nx\n>>>>>>> REPLACE"); return; }
  if (strstr(q, "half demo")) { strcpy(fake, "Лови.\n```lua\n--[[ GameOS app\nname = Halves\n]]\nlocal x = 20\nfunction update(dt) x = x + 30 * dt; if x > 124 then x = 4 end; if pressed(\"b\") then exit() end end\nfunction draw() header(\"Hal"); j->cut = true; return; }
  if (strstr(q, "CUT OFF")) { strcpy(fake, "function draw() header(\"Halves\"); circle(x, 40, 4, true) end\n```"); return; }
  if (strstr(q, "EDIT FAILED")) { strcpy(fake, "Тепер цілком.\n```lua\n--[[ GameOS app\nname = Catch\n]]\nlocal x, v = 20, 50\nfunction update(dt) x = x + v * dt; if x < 4 or x > 124 then v = -v end; if pressed(\"b\") then exit() end end\nfunction draw() header(\"Catch it\"); circle(x, 40, 4, true) end\n```"); return; }
  if (strstr(q, "draw")) { strcpy(fake, "Ось котик.\n```draw Cat\ncircle(64, 34, 20, true)\ntriangle(46, 24, 50, 4, 62, 16)\ntriangle(82, 24, 78, 4, 66, 16)\ncolor(0)\ncircle(56, 30, 3, true) circle(72, 30, 3, true)\nbox(62, 38, 5, 3)\ncolor(1)\nline(30, 36, 44, 38) line(98, 36, 84, 38)\npixel(56 + sin(T), 30)\n```"); return; }
  if (strstr(q, "DRAW FAILED")) { strcpy(fake, "Виправив.\n```draw Cat\ncircle(64, 34, 20, true)\ntriangle(46, 24, 50, 4, 62, 16)\ntriangle(82, 24, 78, 4, 66, 16)\ncolor(0)\nif T < 0.8 then circle(56, 30, 3, true) circle(72, 30, 3, true) else box(53, 30, 7, 1) box(69, 30, 7, 1) end\nbox(62, 38, 5, 3)\ncolor(1)\nlocal w = math.sin(T * 6.28) * 3\nline(30, 36 + w, 44, 38) line(98, 36 - w, 84, 38)\n```"); return; }
  if (strstr(q, "melody")) { strcpy(fake, "Лови мелодію.\n```music Happy\nHappy:d=8,o=5,b=150:c,e,g,c6,g,e,4c,d,f,a,d6,a,f,4d,e,g,b,e6,b,g,4e,c6,b,a,g,f,e,d,2c\n```"); return; }
  if (strstr(q, "tested it")) { strcpy(fake, "OK"); return; }
  if (strstr(q, "buggy") || strstr(q, "catch")) { strcpy(fake, "Зараз напишу гру.\n```lua\n--[[ GameOS app\nname = Catch\n]]\nlocal px, bx, by, n = 50, 64, 14, 0\nfunction update(dt)\n  if key(\"left\") then px = px - 90 * dt end\n  if key(\"right\") then px = px + 90 * dt end\n  px = math.max(0, math.min(100, px))\n  by = by + speed * dt\n  if by > 56 then\n    if bx > px and bx < px + 28 then n = n + 1; burst(bx, 56, 12); tone(900, 40) end\n    by = 14; bx = 10 + (bx * 7) % 108\n  end\n  if pressed(\"b\") then exit() end\nend\nfunction draw()\n  header(\"Catch\")\n  text(3, 22, n)\n  circle(bx, by, 4, true)\n  box(px, 59, 28, 4)\nend\n```"); return; }
  twoParts = strstr(q, "think demo"); if (twoParts) { strcpy(fake, "Марія має 3 братів і 2 сестер. Брат бачить Марію та двох її сестер: 3.\n===\nТри: сама Марія і дві її сестри."); return; }
  if (strstr(q, "[file")) { strcpy(fake, "У файлі список справ на вихідні: полагодити корпус, дописати гру і виспатись."); return; }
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
  if (st == AI_BUSY && job && job->limited) { finish(); return st; }
  if (st == AI_BUSY && ext && extSt) { if (!job->stop) return st; extSt = 0; }
  if (st == AI_BUSY && job) {
    uint32_t e = aiWaitLeft() ? 0 : millis() - askT; size_t n = strlen(fake), k = ext ? e * 2 : e < 900 ? 0 : (e - 900) / 14; if (k > n) k = n; if (job->fail) k = 0; job->ph = job->hear.length() ? PH_HEAR : aiWaitLeft() ? PH_PAUSE : e < 250 ? PH_LINK : e < 400 ? PH_SEND : k ? PH_WRITE : PH_THINK;
    while (k && (fake[k] & 0xC0) == 0x80) k--;
    memcpy(job->out, fake, k); job->out[k] = 0; job->n = k;
    if (k >= n || job->stop || job->fail) finish();
  }
  if (dirtyChats && st != AI_BUSY && millis() - dirtyT > 1500) chatsSave();
  return st;
}
#endif

static uint32_t avoid = 0; static uint8_t misses = 0;      // «Assistant» сам міняє того, кому тричі не вдалося
static void askNow() {                                   // нове запитання: хто відповідатиме
  tried = avoid; useBot = -1; switched = forceGuide = false; askT0 = millis(); const bool eyes = needEyes();
  if (!vs.aiBot || (!aiPaid(curProv()) && aiLimWait(vs.aiBot) > 12)) { int n = nextBot(eyes); if (n < 0 && avoid) { tried = avoid = 0; n = nextBot(eyes); } if (n >= 0) { switched = vs.aiBot && n != vs.aiBot; useBot = n; } }
  startJob();
}
static char attach[AI_ATT][FS_PATH];
int aiAttCount() { int n = 0; while (n < AI_ATT && attach[n][0]) n++; return n; }
const char* aiAttached(int i) { return i >= 0 && i < AI_ATT ? attach[i] : ""; }
void aiAttClear() { for (auto& a : attach) a[0] = 0; }
const char* aiAttach(const char* p) {
#if HAS_PSRAM
  const int n = aiAttCount(); File f = LittleFS.open(p); const size_t z = f && !f.isDirectory() ? f.size() : 0; if (!z) return "The file is empty";
  for (int i = 0; i < n; i++) if (!strcmp(attach[i], p)) return nullptr; if (n >= AI_ATT) return "Four files at most";
  const char k = aiFileKind(p); if (!k) return "AI can not read this"; if ((k == 'p' && z > AI_PIC_MAX) || (k == 's' && z > 20000000)) return "Too big for AI";
  if (k == 'f') { uint8_t b[256]; const int m = f.read(b, sizeof b); if (m > 0 && memchr(b, 0, m)) return "AI can not read this"; }      // не текст
  strlcpy(attach[n], p, FS_PATH); return nullptr;
#else
  return "Only on Ultra";
#endif
}
bool aiSees() { return aiBot(st == AI_BUSY || vs.aiBot ? botNow() : max(0, nextBot(true))).eyes; }
void aiAsk(const char* text) {
  if (st == AI_BUSY || (!*text && !aiAttCount())) return;
#if HAS_PSRAM
  avoid = misses = 0; haveShots = false; aiPendingAppDone(); aiPendingArtDone(); free(half); half = nullptr;
  if (aiAttCount()) { String s; for (auto& a : attach) if (a[0]) { const char k = aiFileKind(a); s += k == 'p' || k == 'v' ? "[pic " : "[file "; s += a; s += "] "; } s += *text ? text : "Що тут?"; aiAttClear(); push(true, s.c_str()); askNow(); return; }
#endif
  push(true, text); askNow();
}
bool aiContinue(const char* r, const uint8_t* sh) {
#if HAS_PSRAM
  if (st == AI_BUSY) return false;
  if (!shots) shots = (uint8_t*)bigAlloc(2048);
  haveShots = sh && shots; if (haveShots) memcpy(shots, sh, 2048);
  for (const char* k : {"EDIT FAILED", "TEST FAILED", "DRAW FAILED", "There was no code"}) if (!strncmp(r, k, strlen(k)) && ++misses >= 3) { misses = 0; avoid |= 1u << botNow(); }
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
