// GameOS — термінал приставки (команди — system/shell.cpp)
// ──────────────────────────────────────────────────────────────────────────────
// A — набрати команду, → — готові команди й історія, ↑/↓ — гортати, утримати A — повторити останню, B — вийти.
#include "../voltix.h"
#include "../system/shell.h"
#include "../system/board.h"
#include "../system/pcterm.h"
#include "../system/ai.h"
extern bool shellScreen; void drawVoltix(int base); void glint(int x, int y0, int y1);
static String runHere(const char* c) { shellScreen = true; String r = shellRun(c); shellScreen = false; return r; }

static const int COLS = 32, VIS = 9, LH = 7, MAXL = HAS_PSRAM ? 160 : 50;
struct TLine { char s[COLS * 2 + 2]; };
static TLine* ln = nullptr; static int nL = 0;                 // кільце рядків
static float shown = 0, scroll = 0; static int back = 0;       // shown — скільки рядків уже «надруковано», back — відгорнуто вгору
static char cmd[128] = "", last[128] = "", pass[24], pendingSudo[128] = ""; static bool started = false;
enum : uint8_t { T_SHOW, T_TYPE, T_PASS, T_NEWPASS, T_MATRIX, T_TRAIN, T_AI }; static uint8_t mode = T_SHOW; static uint32_t fxT = 0;

static void addLine(const char* s, int n) { if (!ln) return; TLine& l = ln[nL % MAXL]; n = min(n, (int)sizeof l.s - 1); memcpy(l.s, s, n); l.s[n] = 0; nL++; }
static void add(const char* t) {                               // переносить по 32 знаки, кирилиця не ріжеться
  const char* s = t; int col = 0;
  for (const char* p = t;; ) {
    if (!*p) { if (p > s) addLine(s, p - s); break; }
    if (*p == '\n') { addLine(s, p - s); s = ++p; col = 0; continue; }
    if (col == COLS) { addLine(s, p - s); s = p; col = 0; }
    p++; while ((*p & 0xC0) == 0x80) p++; col++;
  }
}
static void execute(const char* c);
static void finish(const char* c, const String& r) {
  add(r.c_str()); back = 0;
  switch (shellAct()) {
    case SA_CLEAR: nL = 0; shown = scroll = 0; break;
    case SA_EXIT: audioEvent(SND_BACK); navBack(); break;
    case SA_MATRIX: mode = T_MATRIX; fxT = millis(); break;
    case SA_AI: mode = T_AI; fxT = millis(); break;
    case SA_TRAIN: mode = T_TRAIN; fxT = millis(); break;
    case SA_PASSWD:
      if (shellNeedPass() && !shellIsRoot()) { add("passwd: use sudo passwd\n"); break; }
      pass[0] = 0; mode = T_NEWPASS; kbOpen("New sudo password", pass, sizeof pass, KB_PASS); break;
    case SA_SUDO:
      strlcpy(pendingSudo, c, sizeof pendingSudo);
      if (shellNeedPass()) { pass[0] = 0; mode = T_PASS; kbOpen("Password for sudo", pass, sizeof pass, KB_PASS); }
      else if (uiConfirm("sudo", c, "Run as root?")) { shellAuth(""); execute(nullptr); } else { add("sudo: cancelled\n"); pendingSudo[0] = 0; }
      break;
    default: break;
  }
}
static void execute(const char* c) {
  if (c) { char e[200]; snprintf(e, sizeof e, "%s%s", shellPrompt(), c); add(e); strlcpy(last, c, sizeof last); finish(c, runHere(c)); return; }
  char p[128]; strlcpy(p, pendingSudo, sizeof p); pendingSudo[0] = 0; bool su = !strcmp(p, "su"); finish(p, su ? shellRun("sudo -s") : shellRun(p));       // після дозволу
}

static void drawMatrix() {
  static uint8_t y[32], sp[32]; static bool init = false; if (!init) { for (int i = 0; i < 32; i++) { y[i] = random(90); sp[i] = 1 + random(3); } init = true; }
  uint32_t t = (millis() - fxT) / 45; static uint32_t pt = 0;
  if (t != pt) { pt = t; for (int i = 0; i < 32; i++) { y[i] += sp[i]; if (y[i] > 64 + 42) { y[i] = 0; sp[i] = 1 + random(3); } } }
  u8g2.clearBuffer(); u8g2.setFont(u8g2_font_4x6_tf);
  for (int i = 0; i < 32; i++) for (int k = 0; k < 7; k++) { int yy = y[i] - k * 6; if (yy < 6 || yy > 63 || (k > 3 && (k + i) & 1)) continue; char c[2] = {(char)(33 + (i * 31 + yy / 6 * 17 + (k ? 0 : t)) % 90), 0}; u8g2.drawStr(i * 4, yy, c); }
  u8g2.sendBuffer();
}
static void drawTrain() {
  int x = 128 - (int)((millis() - fxT) / 14); if (x < -150) { mode = T_SHOW; return; }
  static const char* const S[] = {"      ====        ________ ", "  _D _|  |_______/        \\__I_", "   |(_)---  |   H\\________/ | ", "   /     |  |   H  |  |     | ", "  |      |  |   H  |__------- ", "  | ________|___H__/__|_____/[]", "  |/ |   |-----------I_____I []", "__/ =| o |=-~~\\  /~~\\  /~~\\ __", " |/-=|___|=   ||    ||    ||  "};
  u8g2.clearBuffer(); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawHLine(0, 63, 128);
  for (int r = 0; r < 9; r++) for (int i = 0; S[r][i]; i++) { int px = x + i * 4; if (px < 0 || px > 124) continue; char c[2] = {S[r][i], 0}; u8g2.drawStr(px, 13 + r * 6, c); }
  for (int k = 0; k < 6; k++) { int px = x + 26 + k * 11 + (millis() / 90) % 11, py = 6 - k / 2 + (int)(sinf(millis() / 200.0f + k) * 1.5f); if (px >= 4 && px < 124 && py > 0) u8g2.drawCircle(px, max(2, py), 1 + k / 3); }
  u8g2.sendBuffer();
}

void appTerminalRun() {
  if (!ln) { ln = (TLine*)bigCalloc(sizeof(TLine) * MAXL); if (!ln) { uiToast("Not enough memory"); navBack(); return; } }
  if (navJustEntered()) { mode = T_SHOW; uiMenuClose(); if (!started) { started = true; add(runHere("fastfetch").c_str()); shellAct(); add("A: type  >: commands  B: back\n"); } }
  if (mode == T_MATRIX || mode == T_TRAIN) { if (keyPressed(BTN_A) || keyPressed(BTN_B)) { mode = T_SHOW; keyConsumeAll(); } else if (mode == T_MATRIX) drawMatrix(); else drawTrain(); return; }
  if (mode == T_AI) {                                        // ШІ пише відповідь: B — зупинити
    { const uint8_t h = millis() >> 4; mood(h, h + 60, 7); }
    sysWake(); String o; if (keyPressed(BTN_B)) { aiTermStop(); mode = T_SHOW; add("^C\n"); keyConsumeAll(); }
    else switch (aiTermStep(o)) {
      case AT_TEXT: add(o.c_str()); fxT = millis(); break;
      case AT_ASK: { add(aiTermAnswer(uiConfirm("AI wants to run", o.c_str())).c_str()); break; }
      case AT_IDLE: mode = T_SHOW; audioEvent(SND_SUCCESS); break;
      default: break;
    }
    if (currentMode != MODE_TERMINAL) { mode = T_SHOW; return; }
  } else if (mode != T_SHOW) {
    KbResult r = kbRun(); if (r == KB_RUNNING) return;
    uint8_t m = mode; mode = T_SHOW; keyConsumeAll();
    if (m == T_TYPE) { if (r == KB_DONE && cmd[0]) execute(cmd); }
    else if (m == T_NEWPASS) { if (r == KB_DONE) { strlcpy(vs.rootPass, pass, sizeof vs.rootPass); settingsSave(); add(pass[0] ? "password updated\n" : "password removed\n"); } }
    else { if (r != KB_DONE) { add("sudo: cancelled\n"); pendingSudo[0] = 0; } else if (shellAuth(pass)) execute(nullptr); else { audioEvent(SND_ERROR); add("Sorry, wrong password.\n"); pendingSudo[0] = 0; } memset(pass, 0, sizeof pass); }
    if (mode != T_SHOW || currentMode != MODE_TERMINAL) return;
  }
  static const char* const Q[] = {"ai ...", "ls -l", "fastfetch", "help", "tree", "uptime", "df", "free", "ps", "dmesg", "cmatrix", "sl", "fortune | cowsay", "apps", "clear"}; const int NQ = sizeof Q / sizeof Q[0];
  bool menu = uiMenuActive(); int cnt = min(nL, MAXL), maxBack = max(0, cnt + 1 - VIS);
  if (!menu && mode == T_SHOW) {
    if (keyRepeat(BTN_UP) && back < maxBack) back++;
    if (keyRepeat(BTN_DOWN) && back) back--;
    uint32_t h = keyHeldMs(BTN_A);
    if (h > 300 && last[0]) uiHoldShow((h - 300) / 500.0f, "Repeat");
    if (h > 800 && last[0]) { keyConsume(BTN_A); audioEvent(SND_SELECT); char c[128]; strlcpy(c, last, sizeof c); execute(c); }
    else if (keyTapped(BTN_A, 600)) { audioEvent(SND_SELECT); cmd[0] = 0; mode = T_TYPE; kbOpen(shellPrompt(), cmd, sizeof cmd); return; }
    if (keyPressed(BTN_RIGHT)) uiMenuOpen(0, "Commands");
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  }
  if ((mode != T_SHOW && mode != T_AI) || currentMode != MODE_TERMINAL) return;
  cnt = min(nL, MAXL); if (shown > nL) shown = nL; if (shown < nL - VIS * 2) shown = nL - VIS * 2;
  shown = min((float)nL, shown + uiDt() * 45);                 // рядки друкуються швидко, але видно, що друкуються
  int vis = (int)shown, first = nL - cnt; bool done = vis >= nL;
  float want = max((float)first, (float)(vis + (done ? 1 : 0) - VIS - back)); if (scroll < first) scroll = first; animTo(scroll, want, 0.5f);
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_t_cyrillic);
  int y0 = (int)roundf(-(scroll - floorf(scroll)) * LH);
  for (int k = 0; k <= VIS + 1; k++) {
    int i = (int)floorf(scroll) + k, y = y0 + (k + 1) * LH - 1; if (i < first || y < 5 || y > 69) continue;
    if (i < vis && ln[i % MAXL].s[0] == 2) {                // логотип на чотири рядки; раз на кілька секунд по ньому пробігає блик
      const int row = ln[i % MAXL].s[1] - '0', base = y - row * LH + 20; if (k && row) continue; drawVoltix(base); u8g2.setFont(u8g2_font_4x6_t_cyrillic);
      const uint32_t g = millis() % 3600; if (g < 520 && vs.animSpeed != 3 && base < 64) glint(4 + (int)(g * 114 / 520), max(0, base - 25), base);
    } else if (i < vis) uiDrawUTF8(0, y, ln[i % MAXL].s);
    else if (i == vis && done && mode == T_AI) {            // «думає»: зірочка крутиться, поруч — скільки знаків уже є
      static const char S[] = "|/-\\"; char b[40]; int w = aiWaitLeft(), n = strlen(aiLive()); if (w) snprintf(b, sizeof b, "%c free AI: wait %d s", S[(millis() / 110) & 3], w); else if (n) snprintf(b, sizeof b, "%c writing, %d", S[(millis() / 110) & 3], n); else snprintf(b, sizeof b, "%c thinking", S[(millis() / 110) & 3]);
      u8g2.drawStr(0, y, b);
    } else if (i == vis && done) { const char* p = shellPrompt(); uiDrawUTF8(0, y, p); if ((millis() / 450) & 1) u8g2.drawBox(uiUTF8Width(p) + 1, y - 5, 3, 6); }
  }
  if (back) { int h = max(6, 64 * VIS / (cnt + 1)); u8g2.drawVLine(127, (64 - h) * (maxBack - back) / max(1, maxBack), h); }
  UiMenuItem it[NQ]; for (int i = 0; i < NQ; i++) it[i] = {Q[i], ""};
  int r = uiMenuRun(it, NQ); if (r == 0) { uiMenuClose(); strcpy(cmd, "ai "); mode = T_TYPE; kbOpen("Ask AI", cmd, sizeof cmd); return; }
  if (r > 0) { uiMenuClose(); execute(Q[r]); if (currentMode != MODE_TERMINAL || mode != T_SHOW) return; }
  u8g2.sendBuffer();
}
