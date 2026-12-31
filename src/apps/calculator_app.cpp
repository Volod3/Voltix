// Voltix — калькулятор
// Стрілки — клавіші, A — натиснути, B — стерти символ, утримати B — вихід.
// Вираз рахується з пріоритетом операцій: 2+3×4 = 14.
#include "../voltix.h"

static const char* const KEYS[4][5] = {
  {"7", "8", "9", "/", "C"},
  {"4", "5", "6", "x", "<"},
  {"1", "2", "3", "-", "%"},
  {"0", ".", "+/-", "+", "="},
};

static char expr[40] = "";
static char result[24] = "0";
static bool justEval = false, err = false;
static int kr = 3, kc = 4;
static float cx = 4, cy = 3, vx = 0, vy = 0;
static uint32_t pressT = 0; static int pressR = -1, pressC = -1;
static float resultPop = 0;

// ── обчислення: рекурсивний спуск ────────────────────────────────────────────
static const char* p;
static bool perr;
static double parseExpr();
static double parseNum() {
  while (*p == ' ') p++;
  if (*p == '-') { p++; return -parseNum(); }
  if (*p == '(') { p++; double v = parseExpr(); if (*p == ')') p++; return v; }
  // своє читання числа: strtod бачить «0x5» як шістнадцяткове, і 0 x 5 давало 5
  char n[32]; int k = 0; bool digit = false; const char* q = p;
  while (k < 31 && (isdigit((unsigned char)*q) || *q == '.' || ((*q == 'e' || *q == 'E') && digit) || ((*q == '+' || *q == '-') && k && (n[k - 1] == 'e' || n[k - 1] == 'E')))) { digit |= isdigit((unsigned char)*q) != 0; n[k++] = *q++; }
  n[k] = 0;
  if (!digit) { perr = true; return 0; }
  double v = strtod(n, nullptr); p = q;
  if (*p == '%') { p++; v /= 100.0; }
  return v;
}
static double parseTerm() {
  double v = parseNum();
  while (*p == 'x' || *p == '/') {
    char op = *p++;
    double r = parseNum();
    if (op == 'x') v *= r; else { if (r == 0) { perr = true; return 0; } v /= r; }
  }
  return v;
}
static double parseExpr() {
  double v = parseTerm();
  while (*p == '+' || (*p == '-' && p[1] != 0)) { char op = *p++; double r = parseTerm(); v = op == '+' ? v + r : v - r; }
  return v;
}

static void fmtNum(double v, char* out, size_t n) {
  if (!isfinite(v)) { strlcpy(out, "Error", n); return; }
  if (fabs(v) >= 1e12 || (fabs(v) < 1e-6 && v != 0)) { snprintf(out, n, "%.4e", v); return; }
  snprintf(out, n, "%.10f", v);
  char* d = strchr(out, '.');
  if (d) { char* e = out + strlen(out) - 1; while (e > d && *e == '0') *e-- = 0; if (e == d) *e = 0; }
  // не більше 12 значущих символів
  if (strlen(out) > 13) out[13] = 0;
  if (!strcmp(out, "-0")) strlcpy(out, "0", n);
}

static bool evaluate(char* out, size_t n) {
  if (!expr[0]) { strlcpy(out, "0", n); return true; }
  p = expr; perr = false;
  double v = parseExpr();
  if (perr || *p) { strlcpy(out, "Error", n); return false; }
  fmtNum(v, out, n);
  return true;
}

static bool lastIsOp() { size_t l = strlen(expr); return l && strchr("+-x/", expr[l - 1]); }

static void press(const char* k) {
  size_t l = strlen(expr);
  if (!strcmp(k, "C")) { expr[0] = 0; strcpy(result, "0"); err = false; justEval = false; sndCalcClear(); return; }
  if (!strcmp(k, "<")) { if (l) expr[l - 1] = 0; justEval = false; sndCalcKey(); }
  else if (!strcmp(k, "=")) {
    err = !evaluate(result, sizeof result);
    if (err) sndCalcError(); else { sndCalcEqual(); resultPop = 1; }
    justEval = true;
    return;
  }
  else if (!strcmp(k, "+/-")) {
    // міняємо знак останнього числа
    int i = (int)l - 1; while (i >= 0 && (isdigit((unsigned char)expr[i]) || expr[i] == '.' || expr[i] == '%')) i--;
    if (i >= 0 && expr[i] == '-' && (i == 0 || strchr("+-x/", expr[i - 1]))) memmove(expr + i, expr + i + 1, l - i);
    else if (l + 1 < sizeof expr) { memmove(expr + i + 2, expr + i + 1, l - i); expr[i + 1] = '-'; }
    sndCalcKey();
  }
  else if (strchr("+-x/", k[0]) && !k[1]) {
    if (justEval && !err) { strlcpy(expr, result, sizeof expr); l = strlen(expr); }
    if (!l && k[0] != '-') return;
    if (lastIsOp()) expr[l - 1] = k[0];
    else if (l + 1 < sizeof expr) { expr[l] = k[0]; expr[l + 1] = 0; }
    sndCalcOp();
    justEval = false;
  }
  else {
    if (k[0] == '%' && (!l || !isdigit((unsigned char)expr[l - 1]))) { sndCalcError(); return; }   // відсоток — лише після числа
    if (justEval) { if (k[0] == '%' && !err) strlcpy(expr, result, sizeof expr); else expr[0] = 0; l = strlen(expr); justEval = false; }
    if (k[0] == '.') {                       // одна крапка на число
      int i = (int)l - 1; while (i >= 0 && isdigit((unsigned char)expr[i])) i--;
      if (i >= 0 && expr[i] == '.') return;
      if (!l || lastIsOp()) { if (l + 2 < sizeof expr) strcat(expr, "0"); l = strlen(expr); }
    }
    if (l + 1 < sizeof expr) { expr[l] = k[0]; expr[l + 1] = 0; }
    sndCalcKey();
  }
  // живий результат під виразом
  char tmp[24];
  if (!lastIsOp() && evaluate(tmp, sizeof tmp)) strlcpy(result, tmp, sizeof result);
  err = false;
}

void appCalculatorRun() {
  if (navJustEntered()) { cx = kc; cy = kr; }
  if (keyRepeat(BTN_LEFT))  { kc = (kc + 4) % 5; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_RIGHT)) { kc = (kc + 1) % 5; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_UP))    { kr = (kr + 3) % 4; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_DOWN))  { kr = (kr + 1) % 4; audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) { press(KEYS[kr][kc]); pressT = millis(); pressR = kr; pressC = kc; }
  bool exitFired;
  float hold = uiHold(BTN_B, 600, exitFired);
  if (exitFired) { audioEvent(SND_BACK); navBack(); return; }
  static uint32_t delT = 0;                              // стирати вже нічого — B виходить; але не тоді, коли щойно швидко стирали
  if (keyTapped(BTN_B, 250)) { if (!expr[0] && millis() - delT > 700) { audioEvent(SND_BACK); navBack(); return; } delT = millis(); press("<"); }

  springTo(cx, vx, (float)kc, 420, 28);
  springTo(cy, vy, (float)kr, 420, 28);
  animTo(resultPop, 0, 0.25f);

  u8g2.clearBuffer();
  // дисплей калькулятора
  u8g2.drawRFrame(0, 0, 128, 22, 3);
  u8g2.setFont(u8g2_font_5x7_tf);
  const char* e = expr;
  while (u8g2.getStrWidth(e) > 122) e++;
  u8g2.drawStr(124 - u8g2.getStrWidth(e), 8, e);
  u8g2.setFont(resultPop > 0.3f ? u8g2_font_8x13B_tf : u8g2_font_7x13B_tf);
  const char* r = err ? "Error" : result;
  u8g2.drawStr(124 - u8g2.getStrWidth(r), 20, r);

  // клавіші
  const int KW = 25, KH = 10, X0 = 1, Y0 = 23;
  int sx = X0 + (int)roundf(cx * KW), sy = Y0 + (int)roundf(cy * KH);
  u8g2.setFont(u8g2_font_6x10_tf);
  for (int rr = 0; rr < 4; rr++)
    for (int c = 0; c < 5; c++) {
      int x = X0 + c * KW, y = Y0 + rr * KH;
      bool sel = (rr == kr && c == kc);
      bool op = c >= 3 || (rr == 3 && c == 2);
      // натиснута клавіша на мить «проминається»
      bool pressed = (rr == pressR && c == pressC && millis() - pressT < 120);
      if (!sel && op) u8g2.drawRFrame(x, y, KW - 1, KH, 2);
      const char* k = KEYS[rr][c];
      const char* lbl = !strcmp(k, "<") ? "DEL" : !strcmp(k, "x") ? "*" : k;
      if (!strcmp(k, "<") || !strcmp(k, "+/-")) u8g2.setFont(u8g2_font_4x6_tf); else u8g2.setFont(u8g2_font_6x10_tf);
      int w = u8g2.getStrWidth(lbl);
      u8g2.drawStr(x + (KW - 1 - w) / 2, y + 8 + (pressed ? 1 : 0), lbl);
    }
  uiXorBox(sx, sy, KW - 1, KH, 2);          // інверсія поверх написів: під час руху рамки нічого не зникає
  u8g2.sendBuffer();
}
