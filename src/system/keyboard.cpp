// GameOS — екранна клавіатура (див. ui.h)
// ──────────────────────────────────────────────────────────────────────────────
// Зверху вниз: поле вводу, підказки слів, чотири ряди літер, службовий ряд.
// Підказки — зі словника (words.h) і зі слів, які вже набирали (/kb_words.txt); перше слово — найчастіше.
// Набір з телефона: QR веде на сторінку /kb приставки, текст з'являється тут під час набору.
#include "../voltix.h"
#include "net.h"
#include "words.h"
#include "clip.h"
#include "voice.h"
#include "pointer.h"

// Сторінки: 0 — англ. малі, 1 — англ. великі, 2 — символи, 3 — укр. малі, 4 — укр. великі.
static const char* const KB_EN[3][4] = {
  {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@"},
  {"1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM._@"},
  {"1234567890", ".#$%&*-+()", "!\"':;/?=^~", ",`<>[]{}\\|"},
};
static const uint16_t KB_UA[2][4][10] = {
  {{0x439,0x446,0x443,0x43A,0x435,0x43D,0x433,0x448,0x449,0x437}, {0x445,0x457,0x444,0x456,0x432,0x430,0x43F,0x440,0x43E,0x43B},
   {0x434,0x436,0x454,0x44F,0x447,0x441,0x43C,0x438,0x442,0x44C}, {0x431,0x44E,0x491,'\'','.',',','-','?','!',':'}},
  {{0x419,0x426,0x423,0x41A,0x415,0x41D,0x413,0x428,0x429,0x417}, {0x425,0x407,0x424,0x406,0x412,0x410,0x41F,0x420,0x41E,0x41B},
   {0x414,0x416,0x404,0x42F,0x427,0x421,0x41C,0x418,0x422,0x42C}, {0x411,0x42E,0x490,'\'','.',',','-','?','!',':'}},
};
// нижній ряд: Aa, #+, мова, телефон, пробіл, ⌫, OK — ширина в клітинках
enum { S_SHIFT, S_SYM, S_LANG, S_PHONE, S_SPACE, S_DEL, S_OK, NSPEC };
static const uint8_t SPECIAL_W[NSPEC] = {1, 1, 1, 1, 3, 1, 2};
enum { ROW_TEXT = -2, ROW_SUG = -1, ROW_SPEC = 4 };

static struct {
  char* buf; size_t cap; uint8_t flags; char title[24];
  int row, col, page, sel; uint8_t menu; bool mic; float cx, cy, vx, vy, cw, vw;
  size_t cur;                                             // курсор у тексті (байти)
  bool active, ua, lock, held, phone;
  uint32_t lastTypeT, phoneT;
} kb;
static volatile bool enterPending = false;

// ══ Підказки ══════════════════════════════════════════════════════════════════
#define NUSER 80
static char sug[3][28]; static int nSug = 0; static bool sugDirty = true;
static char* userW = nullptr; static int nUser = 0; static bool userLoaded = false;   // NUSER × 24 байти, найсвіжіше — перше
static inline char* uw(int i) { return userW + i * 24; }

static uint16_t nextCp(const char*& p) {
  uint8_t c = *p++; if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && (*p & 0xC0) == 0x80) return ((c & 0x1F) << 6) | (*p++ & 0x3F);
  while ((*p & 0xC0) == 0x80) p++;
  return '?';
}
static int enc(uint16_t cp, char* o) { if (cp < 0x80) { o[0] = cp; return 1; } o[0] = 0xC0 | (cp >> 6); o[1] = 0x80 | (cp & 0x3F); return 2; }
static uint16_t lower(uint16_t c) {
  if (c >= 'A' && c <= 'Z') return c + 32;
  if (c >= 0x410 && c <= 0x42F) return c + 32;
  if (c >= 0x400 && c <= 0x40F) return c + 80;
  return c == 0x490 ? 0x491 : c;
}
static uint16_t upper(uint16_t c) {
  if (c >= 'a' && c <= 'z') return c - 32;
  if (c >= 0x430 && c <= 0x44F) return c - 32;
  if (c >= 0x450 && c <= 0x45F) return c - 80;
  return c == 0x491 ? 0x490 : c;
}
static bool isLetter(uint16_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0x400 && c < 0x500) || c == '\''; }

// літера ↔ байт словника: 0x80 + номер в абетці
static const uint16_t ABC[33] = {0x430,0x431,0x432,0x433,0x491,0x434,0x435,0x454,0x436,0x437,0x438,0x456,0x457,0x439,0x43A,0x43B,0x43C,
                                 0x43D,0x43E,0x43F,0x440,0x441,0x442,0x443,0x444,0x445,0x446,0x447,0x448,0x449,0x44C,0x44E,0x44F};
static uint8_t toDict(uint16_t c) { if (c < 0x80) return c; for (int i = 0; i < 33; i++) if (ABC[i] == c) return 0x80 + i; return 1; }

static size_t wordStart() {
  size_t i = kb.cur;
  while (i) {
    size_t j = i - 1; while (j && (kb.buf[j] & 0xC0) == 0x80) j--;
    const char* p = kb.buf + j; if (!isLetter(nextCp(p))) break;
    i = j;
  }
  return i;
}
static void addSug(const char* s) { if (nSug >= 3) return; for (int i = 0; i < nSug; i++) if (!strcmp(sug[i], s)) return; strlcpy(sug[nSug++], s, sizeof sug[0]); }

static void userLoad() {
  if (userLoaded) return;
  userLoaded = true; userW = (char*)calloc(NUSER, 24); if (!userW) return;
  File f = LittleFS.open("/kb_words.txt", "r"); if (!f) return;
  while (f.available() && nUser < NUSER) { int n = f.readBytesUntil('\n', uw(nUser), 23); uw(nUser)[n] = 0; if (n > 4) nUser++; }
  f.close();
}
// Запам'ятати слова готового тексту: свіже — на початок
static void learn(const char* t) {
  userLoad(); if (!userW) return;
  bool changed = false;
  for (const char* p = t; *p;) {
    char w[24]; int n = 0, letters = 0; bool over = false;
    while (*p) { const char* q = p; uint16_t c = lower(nextCp(q)); if (!isLetter(c)) { p = q; break; } p = q; letters++; char e[3]; int k = enc(c, e); if (n + k < 23) { memcpy(w + n, e, k); n += k; } else over = true; }
    w[n] = 0;
    if (letters < 4 || over) continue;
    int at = -1; for (int i = 0; i < nUser; i++) if (!strcmp(uw(i), w)) { at = i; break; }
    if (at == 0) continue;
    if (at < 0) { at = nUser < NUSER ? nUser++ : NUSER - 1; }
    memmove(uw(1), uw(0), at * 24); strcpy(uw(0), w); changed = true;
  }
  if (!changed || fsFreeCached() < 8000) return;
  File f = LittleFS.open("/kb_words.txt", "w"); if (!f) return;
  for (int i = 0; i < nUser; i++) { f.print(uw(i)); f.print('\n'); }
  f.close();
}

static void suggest() {
  sugDirty = false; nSug = 0;
  if (!(kb.flags & KB_SMART) || !vs.kbdHints || kb.phone) return;
  userLoad();
  size_t s = wordStart();
  uint8_t pre[24]; int np = 0; bool cap1 = false, ua = false; char low[48]; int nl = 0;
  for (const char* p = kb.buf + s; p < kb.buf + kb.cur && np < 23;) {
    uint16_t c = nextCp(p), l = lower(c); if (!np) cap1 = c != l;
    if (l >= 0x400) ua = true;
    pre[np++] = toDict(l); nl += enc(l, low + nl);
  }
  low[nl] = 0;
  auto cased = [&](const char* w) {                       // велика перша літера, якщо так почали
    static char o[28]; if (!cap1) return w;
    const char* p = w; int n = enc(upper(nextCp(p)), o); strlcpy(o + n, p, sizeof o - n); return (const char*)o;
  };
  if (!np) {
    if (!kb.cur) { if (kb.ua) { addSug("Привіт"); addSug("Що таке"); addSug("Як"); } else { addSug("Hello"); addSug("What is"); addSug("How"); } }
    else if (kb.buf[kb.cur - 1] == ' ' && kb.cur > 1 && !strchr(".,!?:;-(", kb.buf[kb.cur - 2])) { addSug("."); addSug(","); addSug("?"); }
    return;
  }
  for (int i = 0; i < nUser && nSug < 2; i++) if (!strncmp(uw(i), low, nl) && strlen(uw(i)) > (size_t)nl) addSug(cased(uw(i)));
  WordRd rd(ua ? WORDS_UA : WORDS_EN); uint8_t d[16];
  while (nSug < 3) {
    int l = rd.next(d); if (!l) break;
    if (l <= np || memcmp(d, pre, np)) continue;
    char w[32]; int n = 0; for (int i = 0; i < l; i++) n += enc(d[i] >= 0x80 ? ABC[d[i] - 0x80] : d[i], w + n);
    w[n] = 0; addSug(cased(w));
  }
}

// ══ Текст ═════════════════════════════════════════════════════════════════════
static void touched() { kb.lastTypeT = millis(); sugDirty = true; }
static void insertN(const char* e, size_t n) {
  size_t len = strlen(kb.buf);
  if (len + n >= kb.cap) { audioEvent(SND_ERROR); return; }
  memmove(kb.buf + kb.cur + n, kb.buf + kb.cur, len - kb.cur + 1);
  memcpy(kb.buf + kb.cur, e, n); kb.cur += n; touched();
}
static void insertCp(uint16_t cp) { char e[3]; insertN(e, enc(cp, e)); }
static size_t prevPos(size_t i) { if (i) i--; while (i && (kb.buf[i] & 0xC0) == 0x80) i--; return i; }
static void eraseTo(size_t from) { memmove(kb.buf + from, kb.buf + kb.cur, strlen(kb.buf + kb.cur) + 1); kb.cur = from; touched(); }

// Велика літера на початку речення (лише в «розумних» полях)
static bool wantCap() {
  if (!(kb.flags & KB_SMART)) return false;
  size_t i = kb.cur; if (!i) return true;
  if (kb.buf[i - 1] != ' ' && kb.buf[i - 1] != '\n') return false;
  while (i && kb.buf[i - 1] == ' ') i--;
  return !i || strchr(".!?\n", kb.buf[i - 1]);
}
static void setPage() { if (kb.page == 2) return; bool up = kb.lock || wantCap(); kb.page = (kb.ua ? 3 : 0) + (up ? 1 : 0); }
static uint16_t keyAt(int page, int r, int c) { return page >= 3 ? KB_UA[page - 3][r][c] : (uint8_t)KB_EN[page][r][c]; }

void kbOpen(const char* title, char* buf, size_t cap, uint8_t flags) {
  bool ua = kb.ua;
  memset(&kb, 0, sizeof kb);
  kb.buf = buf; kb.cap = cap; kb.flags = flags; kb.ua = ua && !(flags & KB_PASS); kb.active = true;
  kb.cur = strlen(buf); kb.row = 1; kb.cy = 1; kb.cw = 1; kb.page = kb.ua ? 3 : 0;
  strlcpy(kb.title, title, sizeof kb.title);
  setPage(); sugDirty = true; enterPending = false; uiMenuCancel();
  keyConsumeAll(); u8g2.startTransition(2, 240);                   // клавіатура виїжджає знизу
}

bool kbIsActive() { return kb.active; }
const char* kbTitle() { return kb.title; }
const char* kbText() { return kb.active && !(kb.flags & KB_PASS) ? kb.buf : ""; }
void kbInputText(const char* s) { if (!kb.active) return; insertN(s, strlen(s)); if (kb.page != 2) setPage(); audioEvent(SND_KEY); }
void kbInputChar(char c) { char s[2] = {c, 0}; kbInputText(s); }
void kbInputBackspace() { if (kb.active && kb.cur) { eraseTo(prevPos(kb.cur)); setPage(); audioEvent(SND_KEY); } }
void kbInputEnter() { if (kb.active) enterPending = true; }
void kbRemoteSeen() { kb.phoneT = uiStamp(); }
void kbRemoteSet(const char* s, bool done) {
  if (!kb.active) return;
  size_t n = min(strlen(s), kb.cap - 1); while (n && n < strlen(s) && (s[n] & 0xC0) == 0x80) n--;
  memcpy(kb.buf, s, n); kb.buf[n] = 0; for (char* c = kb.buf; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
  kb.cur = n; touched(); if (done) enterPending = true;
}

static KbResult finish(KbResult r) {
  kb.active = false; keyConsumeAll(); u8g2.startTransition(-2, 200);
  audioEvent(r == KB_DONE ? SND_SELECT : SND_BACK);
  if (r == KB_DONE && (kb.flags & KB_SMART)) learn(kb.buf);
  return r;
}

static int specStart(int k) { int s = 0; for (int i = 0; i < k; i++) s += SPECIAL_W[i]; return s; }
static int specAt(int col) { int s = 0; for (int i = 0; i < NSPEC; i++) { s += SPECIAL_W[i]; if (col < s) return i; } return NSPEC - 1; }

static void acceptSug(int i) {
  if (i >= nSug) return;
  bool punct = strchr(".,?", sug[i][0]) && !sug[i][1];
  if (punct) { eraseTo(prevPos(kb.cur)); insertN(sug[i], 1); }
  else { eraseTo(wordStart()); insertN(sug[i], strlen(sug[i])); }
  if (kb.buf[kb.cur] != ' ') insertN(" ", 1); else kb.cur++;
  if (kb.page != 2) setPage();
  audioEvent(SND_KEY);
}

// ══ Набір з телефона ══════════════════════════════════════════════════════════
static float qrShow = 0;
static KbResult phoneRun() {
  if (keyPressed(BTN_B) || keyPressed(BTN_A)) { kb.phone = false; sugDirty = true; audioEvent(SND_BACK); u8g2.startTransition(-1); return KB_RUNNING; }
  bool seen = kb.phoneT && millis() - kb.phoneT < 4000;
  u8g2.clearBuffer(); u8g2.setFontMode(1);
  if (seen) {
    uiHeader(kb.title);
    u8g2.setFont(UI_FONT);
    int n = uiWrapCount(kb.buf, 118);
    if (!kb.buf[0]) {
      u8g2.drawXBM(56, 19 + (int)roundf(sinf(millis() / 300.0f) * 1.5f), 16, 16, ICON_PHONE);
      uiCenterStr(50, "Type on the phone");
    } else {
      int y = 23 - max(0, n - 4) * 10;
      u8g2.setClipWindow(0, 13, 128, 55);
      uiDrawWrapped(4, y, 118, 10, kb.buf, 12, 55);
      u8g2.setMaxClipWindow();
    }
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(63, "Send on the phone = done");
  } else {
    bool ready = netWebReady(), wifiQr = netState() != NET_CONNECTED && netApOn() && !netApClients();
    animTo(qrShow, 1, 0.2f);
    char q[130]; const char *l1, *l2, *l3;
    if (wifiQr) { snprintf(q, sizeof q, strlen(vs.apPass) >= 8 ? "WIFI:T:WPA;S:%s;P:%s;;" : "WIFI:T:nopass;S:%s;;", vs.apSsid, vs.apPass); l1 = "1. Join the"; l2 = "console Wi-Fi"; l3 = vs.apSsid; }
    else { snprintf(q, sizeof q, "%s/kb", netWebUrl().c_str()); l1 = "Scan and type"; l2 = "on the phone"; l3 = q + 7; }
    if (ready) uiQr(q, 0, 0, 64, qrShow); else uiSpinner(32, 32, 8);
    u8g2.setFont(UI_FONT);
    uiTextFit(68, 16, l1, 60); uiTextFit(68, 27, l2, 60);
    u8g2.setFont(u8g2_font_4x6_tf);
    if (ready) uiTextFit(68, 40, l3, 60);
    u8g2.drawStr(68, 63, "B: back");
  }
  u8g2.sendBuffer();
  return KB_RUNNING;
}

// ══ Меню тексту: буфер обміну і заготовки ═════════════════════════════════════
static void menuRun() {                                   // малюється поверх клавіатури, перед sendBuffer()
  static const char** tp; static int nt = 0; static char (*old)[30] = nullptr; enum { T_COPY, T_PASTE, T_OLD, T_TPL, T_CLEAR, T_MIC, T_N }; static const char* const CTL[T_N] = {"Copy all", "Paste", "Copied before", "Templates", "Clear", "Dictate"};
  int r;
  if (kb.menu == 1) {
    const bool pass = kb.flags & KB_PASS; UiMenuItem m[T_N]; for (int i = 0; i < T_N; i++) m[i] = {CTL[i], ""}; static char pv[10]; strlcpy(pv, "empty", sizeof pv); if (clipText()[0]) { strlcpy(pv, clipText(), 8); int k = strlen(pv); while (k && ((uint8_t)pv[k - 1] & 0xC0) == 0x80) k--; if (k && (uint8_t)pv[k - 1] >= 0xC0) k--; pv[k] = 0; for (char* c = pv; *c; c++) if ((uint8_t)*c < 32) *c = ' '; } m[T_PASTE].value = pv; if (pass) m[T_COPY].value = "hidden";
    r = uiMenuRun(m, kb.mic ? T_N : T_MIC);
    if (r == T_COPY) { if (pass || !kb.buf[0]) audioEvent(SND_ERROR); else { clipSetText(kb.buf); uiToast("Copied", ICON_CHECK, 900); } }
    if (r == T_PASTE) { if (clipText()[0]) { insertN(clipText(), strlen(clipText())); setPage(); } else { audioEvent(SND_ERROR); uiToast("Nothing is copied yet", ICON_TEXT, 1400); } }
    if (r == T_OLD) { nt = clipCount(); if (nt && (old || (old = (char(*)[30])calloc(8, 30)))) { nt = min(nt, 8); for (int i = 0; i < nt; i++) clipPeek(i, old[i], 30); kb.menu = 3; uiMenuCancel(); uiMenuOpen(0, "Copied"); return; } audioEvent(SND_ERROR); uiToast("Nothing is copied yet", ICON_TEXT, 1400); }
    if (r == T_TPL) { nt = clipTemplates(&tp); if (nt) { kb.menu = 2; uiMenuCancel(); uiMenuOpen(0, "Templates"); return; } }
    if (r == T_CLEAR) { kb.cur = strlen(kb.buf); eraseTo(0); setPage(); }
#if HAS_PSRAM
    if (r == T_MIC) voiceOpen(kb.ua);
#endif
  } else {
    UiMenuItem m[16]; const bool his = kb.menu == 3; for (int i = 0; i < nt; i++) m[i] = {his ? old[i] : tp[i], nullptr}; r = uiMenuRun(m, nt);
    if (r >= 0) { if (his) { clipPick(r); insertN(clipText(), strlen(clipText())); } else insertN(tp[r], strlen(tp[r])); setPage(); }
  }
  if (r != -1) uiMenuClose();
  if (!uiMenuActive()) { if (kb.menu == 2) clipTemplatesFree(); if (kb.menu == 3) { free(old); old = nullptr; } kb.menu = 0; keyConsumeAll(); }
}
void kbCtrl(char c) {                                     // Ctrl+C / X / V / A справжньої клавіатури
  if (!kb.active) return; bool pass = kb.flags & KB_PASS;
  if (c == 'v') { insertN(clipText(), strlen(clipText())); setPage(); }
  else if ((c == 'c' || c == 'x') && !pass && kb.buf[0]) { clipSetText(kb.buf); if (c == 'x') { kb.cur = strlen(kb.buf); eraseTo(0); setPage(); } }
  audioEvent(SND_KEY);
}

// ══ Кнопки ════════════════════════════════════════════════════════════════════
static int sgX[4];                                         // де починається кожна підказка
static void point() {                                      // мишка: клавіша під курсором вибирається сама, клік друкує
  const int was = kb.row * 100 + kb.col, X0 = 4, Y0 = 23, KW = 12, KH = 8;
  for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++) if (ptrTouch(X0 + c * KW, Y0 + r * KH, KW, KH)) { kb.row = r; kb.col = c; }
  for (int k = 0; k < NSPEC; k++) if (ptrTouch(X0 + specStart(k) * KW, Y0 + 4 * KH, SPECIAL_W[k] * KW, KH + 1)) { kb.row = ROW_SPEC; kb.col = specStart(k); }
  if (kb.row != ROW_TEXT) for (int i = 0; i < nSug; i++) if (ptrTouch(sgX[i], 14, sgX[i + 1] - sgX[i], 8)) { kb.row = ROW_SUG; kb.sel = i; }
  if (ptrTouch(0, 0, 128, 13)) kb.row = ROW_TEXT;
  ptrZone(0, 0, 128, 64, BTN_A); if (kb.row * 100 + kb.col != was) audioEvent(SND_NAV);
}
static KbResult input() {
  point();
  if (kb.row == ROW_TEXT) {                               // курсор у тексті
    if (keyRepeat(BTN_LEFT) && kb.cur) { kb.cur = prevPos(kb.cur); touched(); audioEvent(SND_NAV); }
    if (keyRepeat(BTN_RIGHT) && kb.buf[kb.cur]) { do kb.cur++; while ((kb.buf[kb.cur] & 0xC0) == 0x80); touched(); audioEvent(SND_NAV); }
    if (keyHeldMs(BTN_A) > 450) { keyConsume(BTN_A); kb.mic = HAS_PSRAM && !(kb.flags & KB_PASS) && micPresent(); kb.menu = 1; uiMenuOpen(0, "Text"); }        // утримати A — копіювати, вставити, заготовки
    else if (keyTapped(BTN_A, 450)) { kb.row = 1; setPage(); audioEvent(SND_SELECT); keyConsume(BTN_A); }
  } else if (kb.row == ROW_SUG) {
    int n = max(1, nSug);
    if (kb.sel >= n) kb.sel = n - 1;
    if (keyRepeat(BTN_LEFT))  { kb.sel = (kb.sel + n - 1) % n; audioEvent(SND_NAV); }
    if (keyRepeat(BTN_RIGHT)) { kb.sel = (kb.sel + 1) % n; audioEvent(SND_NAV); }
    kb.col = kb.sel * 3 + 1;
  } else {
    int step = kb.row == ROW_SPEC ? SPECIAL_W[specAt(kb.col)] : 1;   // у службовому ряді крок — ціла клавіша
    if (keyRepeat(BTN_LEFT))  { kb.col = kb.row == ROW_SPEC ? (specStart(specAt(kb.col)) + 9) % 10 : (kb.col + 9) % 10; audioEvent(SND_NAV); }
    if (keyRepeat(BTN_RIGHT)) { kb.col = kb.row == ROW_SPEC ? (specStart(specAt(kb.col)) + step) % 10 : (kb.col + 1) % 10; audioEvent(SND_NAV); }
  }
  if (keyRepeat(BTN_UP)) {
    if (kb.row == 0) { if (nSug) { kb.row = ROW_SUG; kb.sel = min(nSug - 1, kb.col * 3 / 10); } else kb.row = ROW_TEXT; }
    else if (kb.row == ROW_TEXT) kb.row = ROW_SPEC; else kb.row--;
    audioEvent(SND_NAV);
  }
  if (keyRepeat(BTN_DOWN)) {
    if (kb.row == ROW_SPEC) kb.row = 0; else if (kb.row == ROW_TEXT) kb.row = nSug ? ROW_SUG : 0; else kb.row++;
    audioEvent(SND_NAV);
  }

  bool cancelFired;
  float holdB = uiHold(BTN_B, 800, cancelFired);
  if (cancelFired) return finish(KB_CANCEL);
  if (holdB > 0.3f) uiHoldShow(holdB, "Hold B: Cancel");
  if (keyPressed(BTN_B)) {                                // B — стерти; у порожньому полі — вихід
    if (!kb.buf[0]) return finish(KB_CANCEL);
    if (kb.cur) { eraseTo(prevPos(kb.cur)); setPage(); audioEvent(SND_KEY); }
  }
  if (kb.row >= 0 && kb.row < 4) {
    if (keyPressed(BTN_A)) {
      insertCp(keyAt(kb.page, kb.row, kb.col)); kb.held = false;
      if (kb.page != 2) setPage();
      audioEvent(SND_KEY);
    }
    if (!kb.held && kb.page != 2 && kb.cur && keyHeldMs(BTN_A) > 420) {     // довго тримають — велика літера
      kb.held = true; size_t p = prevPos(kb.cur); const char* q = kb.buf + p; uint16_t c = nextCp(q), u = upper(c);
      if (u != c) { eraseTo(p); insertCp(u); audioEvent(SND_KEY); }
    }
  } else if (kb.row == ROW_SUG) {
    if (keyPressed(BTN_A)) acceptSug(kb.sel);
  } else if (kb.row == ROW_SPEC) {
    int k = specAt(kb.col);
    if (k == S_DEL) { if (keyRepeat(BTN_A) && kb.cur) { eraseTo(prevPos(kb.cur)); setPage(); audioEvent(SND_KEY); } }
    else if (k == S_SPACE) { if (keyRepeat(BTN_A)) { insertCp(' '); if (kb.page == 2) kb.page = 0; setPage(); audioEvent(SND_KEY); } }
    else if (keyPressed(BTN_A)) {
      switch (k) {
        case S_SHIFT: if (kb.page == 2) { kb.page = 0; setPage(); } else { bool up = kb.page == 1 || kb.page == 4; if (up && !kb.lock) kb.lock = true; else { kb.lock = false; kb.page += up ? -1 : 1; } } break;
        case S_SYM: if (kb.page == 2) { kb.page = 0; setPage(); } else kb.page = 2; break;
        case S_LANG: kb.ua = !kb.ua; kb.page = 0; setPage(); sugDirty = true; break;
        case S_PHONE: if (!netWebReady()) netApStart(); kb.phone = true; kb.phoneT = 0; qrShow = 0; u8g2.startTransition(1); break;
        case S_OK: return finish(KB_DONE);
      }
      audioEvent(SND_KEY);
    }
  }
  return KB_RUNNING;
}

// ══ Кадр ══════════════════════════════════════════════════════════════════════
static const uint8_t PH[7] = {0x1f, 0x11, 0x11, 0x11, 0x11, 0x1f, 0x1b};      // телефон 5×7
static uint32_t kbT = 0;
bool kbShown() { return kbT && millis() - kbT < 60; }
KbResult kbRun() {
  kbT = uiStamp();
  if (!kb.active) return KB_CANCEL;
  if (enterPending) { enterPending = false; return finish(KB_DONE); }
  if (kb.phone) return phoneRun();
#if HAS_PSRAM
  if (voiceActive()) { char t[321]; if (voiceRun(t, sizeof t) > 0) { if (kb.cur && kb.buf[kb.cur - 1] != ' ') insertN(" ", 1); insertN(t, strlen(t)); setPage(); } return KB_RUNNING; }
#endif
  const int KW = 12, KH = 8, X0 = 4, Y0 = 23;
  if (sugDirty) suggest();

  bool menu = kb.menu || uiMenuActive();
  if (!menu) { KbResult r = input(); if (r != KB_RUNNING) return r; }
  if (sugDirty) suggest();
  if (kb.row == ROW_SUG && !nSug) kb.row = 0;

  // ── малювання ──────────────────────────────────────────────────────────────
  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  u8g2.setDrawColor(1);
  uint32_t now = millis();
  // поле вводу: текст прокручується так, щоб курсор був видно; у порожньому — назва поля
  u8g2.drawRFrame(0, 0, 128, 13, 3);
  if (kb.row == ROW_TEXT) u8g2.drawRFrame(1, 1, 126, 11, 2);
  u8g2.setFont(UI_FONT);
  static char shown[300]; size_t si = 0, sc = 0;
  for (const char* p = kb.buf; *p && si < sizeof shown - 3;) {
    if (p == kb.buf + kb.cur) sc = si;
    const char* q = p; nextCp(q); bool last = q == kb.buf + kb.cur;
    if ((kb.flags & KB_PASS) && !(last && now - kb.lastTypeT < 900)) shown[si++] = '*'; else while (p < q) shown[si++] = *p++;
    p = q;
  }
  if (!kb.buf[kb.cur]) sc = si;
  shown[si] = 0;
  bool blink = now - kb.lastTypeT < 400 || (now / 450) & 1;
  if (!si) {
    if (blink) u8g2.drawVLine(4, 2, 9);
    u8g2.setFont(u8g2_font_5x7_tf); uiTextFit(8, 9, kb.title, 116);
  } else {
    const char* vis = shown; char sv = shown[sc]; shown[sc] = 0;
    while (uiUTF8Width(vis) > (sv ? 100 : 116)) nextCp(vis);
    int cx = 4 + uiUTF8Width(vis); shown[sc] = sv;
    u8g2.setClipWindow(2, 1, 126, 12); uiDrawUTF8(4, 10, vis); u8g2.setMaxClipWindow();
    if (blink) u8g2.drawVLine(cx, 2, 9);
  }
  // підказки (ширина комірки — за довжиною слова) або назва поля
  const int SY = 14;
  if (kb.row == ROW_TEXT) { u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(SY + 6, "hold A: copy, paste, phrases"); }
  else if (nSug) {
    u8g2.setFont(UI_FONT);
    int w[3], sum = 0; for (int i = 0; i < nSug; i++) { w[i] = min(110, uiUTF8Width(sug[i])) + 7; sum += w[i]; }
    while (nSug > 1 && sum > 128) sum -= w[--nSug];       // найрідше слово не влізло — його не показуємо
    int extra = (128 - sum) / nSug; sgX[0] = 0;
    for (int i = 0; i < nSug; i++) {
      sgX[i + 1] = i == nSug - 1 ? 128 : sgX[i] + w[i] + extra;
      int tw = w[i] - 7, x = sgX[i] + (sgX[i + 1] - sgX[i] - tw) / 2;
      uiTextFit(max(0, x), SY + 7, sug[i], 112);
      if (i < nSug - 1) u8g2.drawVLine(sgX[i + 1], SY + 2, 5);
    }
    if (kb.sel >= nSug) kb.sel = nSug - 1;
  } else if (si) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, SY + 6, kb.title); }
  if (kb.row != ROW_TEXT && (!nSug || !(kb.flags & KB_SMART))) { u8g2.setFont(u8g2_font_4x6_tf); const char* m = kb.lock ? "CAPS" : kb.ua ? "UA" : "EN"; u8g2.drawStr(126 - u8g2.getStrWidth(m), SY + 6, m); }
  // клавіші
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 10; c++) { char s[3] = {0}; enc(keyAt(kb.page, r, c), s); uiDrawUTF8(X0 + c * KW + 3, Y0 + r * KH + 7, s); }
  static const char* const SP[NSPEC] = {"Aa", "#+", "UA", "", "space", "<", "OK"};
  u8g2.setFont(u8g2_font_4x6_tf);
  for (int k = 0; k < NSPEC; k++) {
    int x = X0 + specStart(k) * KW, w = SPECIAL_W[k] * KW, y = Y0 + 4 * KH;
    const char* l = k == S_LANG ? (kb.ua ? "EN" : "UA") : k == S_SYM && kb.page == 2 ? "ab" : k == S_SHIFT && kb.lock ? "AA" : SP[k];
    if (k == S_PHONE) u8g2.drawXBM(x + 3, y, 5, 7, PH); else u8g2.drawStr(x + (w - u8g2.getStrWidth(l)) / 2, y + 6, l);
    if (k < NSPEC - 1) u8g2.drawVLine(x + w - 1, y + 1, KH - 2);
  }
  // курсор — пружина; XOR поверх, тому літера під ним завжди читається
  if (kb.row != ROW_TEXT) {
    float tx, tw = 1, ty = kb.row;
    if (kb.row == ROW_SUG) { int a = sgX[kb.sel] + 1, b = sgX[kb.sel + 1]; tx = (a - X0 + 1) / (float)KW; tw = (b - a - 1) / (float)KW; ty = (SY - Y0) / (float)KH; }
    else if (kb.row == ROW_SPEC) { int k = specAt(kb.col); tx = specStart(k); tw = SPECIAL_W[k]; }
    else tx = kb.col;
    springTo(kb.cx, kb.vx, tx, 520, 36);
    springTo(kb.cy, kb.vy, ty, 520, 36);
    springTo(kb.cw, kb.vw, tw, 520, 36);
    int x = X0 + (int)roundf(kb.cx * KW) - 1, y = Y0 + (int)roundf(kb.cy * KH) - 1, w = (int)roundf(kb.cw * KW) + 1;
    bool press = keyDown(BTN_A);
    uiXorBox(x + press, y + press, min(127 - x, w) - 2 * press, KH + 1 - 2 * press);
  }
  if (menu) menuRun();
  u8g2.sendBuffer();
  return KB_RUNNING;
}
