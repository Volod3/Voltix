// Voltix — екран акумулятора
// Акумулятор з «рідиною» і обличчям: настрій залежить від заряду, при зарядці — блискавка.
// Праворуч: відсоток, навантаження, прогноз часу. З головного меню виїжджає знизу (↓), ↑ або B — сховати.
// A — економія. ←/→ — сторінки: стан, споживання за хвилину (Ultra), цифри, напруга й струм за годину.
#include "../voltix.h"
#include "../system/board.h"
#include "../system/net.h"
#include "../system/sleep.h"

float chipTemp(); bool btEnabled();
static float hist[120];            // напруга кожні 30 с (година)
static int histN = 0;
static uint32_t histT = 0;
static float fillAnim = -1;
static float amps[120];            // струм у ті самі миті, мА (лише з вимірювачем)
static int page = 0; static float pageX = 0;
static bool fromMenu = false; void batteryFromMenu() { fromMenu = true; }
void navSlide(int8_t d);

#if HAS_INA226
// Споживання за останню хвилину: одна точка на секунду, пишеться завжди, тож графік повний, щойно його відкрили
static const int LOAD_N = 74; static int16_t loadH[LOAD_N]; static int loadN = 0, loadAt = 0; static uint32_t loadT = 0;
void batteryLoadSample() {
  const PowerInfo& pi = powerInfo(); if (!pi.meter || (loadT && millis() - loadT < 1000)) return; loadT = uiStamp();
  loadH[loadAt] = (int16_t)constrain(fabsf(pi.mA), 0.0f, 3000.0f); loadAt = (loadAt + 1) % LOAD_N; loadN = min(loadN + 1, LOAD_N);
}
static void pageLoad(int ox) {
  const PowerInfo& pi = powerInfo(); char b[24]; const int x = ox + 52, y = 24, w = 74, h = 28; const bool in = pi.mA < 0;
  static float num = 0, top = 200, grow = 0; static uint32_t seen = 0; if (millis() - seen > 300) { grow = 0; num = fabsf(pi.mA); } seen = millis(); animTo(num, fabsf(pi.mA), 0.2f); animTo(grow, 1.0f, 0.1f);
  snprintf(b, sizeof b, "%d", (int)roundf(num)); u8g2.setFont(u8g2_font_logisoso16_tn); u8g2.drawStr(x, 17, b); const int nw = u8g2.getStrWidth(b);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x + nw + 3, 17, in ? "mA in" : "mA");
  snprintf(b, sizeof b, "%.2f W", pi.volts * fabsf(pi.mA) / 1000); u8g2.drawStr(ox + 126 - u8g2.getStrWidth(b), 10, b);
  int peak = 60, sum = 0; for (int k = 0; k < loadN; k++) { peak = max(peak, (int)loadH[k]); sum += loadH[k]; } animTo(top, peak * 1.15f, 0.12f);
  for (int q = 0; q < w; q += 3) u8g2.drawPixel(x + q, y + h / 2); u8g2.drawHLine(x, y + h, w);
  int py = -1; for (int k = 0; k < loadN; k++) {              // лінія, під нею — розріджена заливка; праворуч «зараз»
    const int v = loadH[(loadAt - 1 - k + LOAD_N * 2) % LOAD_N], hh = max(1, (int)(v / top * (h - 1) * constrain(grow * 1.7f - k * 0.7f / w, 0.0f, 1.0f))), X = x + w - 1 - k, Y = y + h - hh;
    u8g2.drawPixel(X, Y); if (py >= 0 && abs(py - Y) > 1) u8g2.drawVLine(X, min(py, Y), abs(py - Y)); py = Y;
    for (int q = Y + 2; q < y + h; q++) if (((q + X) & 1) == 0 && (q < Y + h / 3 || (q & 1) == 0)) u8g2.drawPixel(X, q);
  }
  if (loadN && (millis() / 250) & 1) { const int Y = y + h - max(1, (int)(loadH[(loadAt - 1 + LOAD_N) % LOAD_N] / top * (h - 1))); u8g2.drawBox(x + w - 3, Y - 1, 3, 3); }
  snprintf(b, sizeof b, "minute, avg %d", loadN ? sum / loadN : 0); u8g2.drawStr(x, 61, b);
}
#else
void batteryLoadSample() {}
static void pageLoad(int) {}
#endif

// Викликається з loop(): збирає історію напруги
void batteryService() {
  if (histN && millis() - histT < 30000) return;
  histT = millis();
  float v = readBattery();
  if (histN == 120) { memmove(hist, hist + 1, sizeof(float) * 119); memmove(amps, amps + 1, sizeof(float) * 119); histN--; }
  amps[histN] = powerInfo().mAavg; hist[histN++] = v;
}

// Заряджається, якщо напруга помітно зростає або вище порогу повного заряду
bool batteryCharging() { return powerInfo().state == PWR_CHARGING; }
bool batteryChargingByTrend() {
  if (readBattery() > 4.23f) return true;
  if (histN < 4) return false;
  return hist[histN - 1] - hist[histN - 4] > 0.025f;
}

// Хвилин до розряду (оцінка за нахилом відсотків) або -1
static int minutesLeft() {
  if (histN < 6 || batteryCharging()) return -1;
  float dv = hist[0] - hist[histN - 1];
  float dtMin = (histN - 1) * 0.5f;
  if (dv <= 0.005f) return -1;
  float vPerMin = dv / dtMin;
  float left = (readBattery() - 3.4f) / vPerMin;
  return left > 0 ? (int)left : 0;
}

// ── Репліки ──────────────────────────────────────────────────────────────────
// Акумулятор коментує те, що з ним справді відбувається: заряд, навантаження, радіо, температуру.
static char say[40] = ""; static uint32_t sayT = 0; static bool sayTalk = false;
static float loadNow() {                                 // струм, згладжений за секунду: обличчя реагує одразу, але не мерехтить
  static float v = 0; static uint32_t t = 0; const PowerInfo& p = powerInfo(); if (!p.meter || p.state != PWR_BATTERY) { v = 0; return 0; }
  uint32_t n = millis(), d = n - t; if (d > 2000 || v <= 0) v = p.mA; else if (d) v += (p.mA - v) * min(1.0f, d / 700.0f); t = n; return v;
}
#define SAY(...) do { static const char* const L[] = {__VA_ARGS__}; for (const char* x : L) if (n < 24) c[n++] = x; } while (0)
static void sayPick(int pct, bool chg) {
  const char* c[24]; int n = 0; const PowerInfo& pi = powerInfo(); float l = loadNow();
  if (chg) SAY("Mmm, fresh electrons!", "Do not unplug me, I am eating", "I feel stronger every minute", "This cable tastes great");
  else if (pi.state == PWR_PLUGGED) SAY("I am full. Thank you, human", "Living on the wire", "Holiday! The cable does my job");
  else if (pct >= 90) SAY("Ready for anything!", "Full tank. Where do we go?", "Let us play something");
  else if (pct >= 70) SAY("Life is good", "Still plenty of juice", "I can do this all day");
  else if (pct >= 45) SAY("Half full, not half empty", "Going steady", "No worries so far");
  else if (pct >= 25) SAY("I could use a snack", "A cable would be nice...", "Thinking about dinner");
  else if (pct >= 10) SAY("Please feed me soon", "I see the bottom from here", "My knees feel weak");
  else SAY("Zzz... need... power", "Save your game, quickly!", "Tell the cable I loved it");
  if (l > 200) { n = 0; SAY("Are you crazy? I am melting!", "200+ mA? Have mercy!", "Turn something off. Please.", "I did not sign up for this!"); }
  else if (l > 180) SAY("Whoa, heavy work today!", "Who is eating so much?", "Slow down, I am sweating");
  else if (l > 0 && l < 65) SAY("So quiet... I like it", "Just a light breeze");
  if (!chg && netRadioOn()) SAY("Wi-Fi is always hungry");
  if (!chg && btEnabled()) SAY("Blue teeth, big appetite");
  if (powerSaving()) SAY("Saving mode: small steps");
  if (chipTemp() > 62) SAY("The chip is hot next door");
  const char* pick = c[random(n)]; for (int k = 0; k < 4 && !strcmp(pick, say); k++) pick = c[random(n)];
  strlcpy(say, pick, sizeof say); sayT = millis();
}
#undef SAY
static void sayNow(const char* s) { strlcpy(say, s, sizeof say); sayT = millis(); }
// Хмаринка з двома рядками; літери з'являються по одній, хвостик показує на обличчя
static void drawSay(int x, int y, int w, int pct, bool chg) {
  static bool hot = false; bool h = loadNow() > (hot ? 185 : 200); if (h != hot) { hot = h; sayT = 0; }      // змінився настрій — сказати одразу
  if (!sayT || millis() - sayT > 6500) sayPick(pct, chg);
  int len = strlen(say), vis = min(len, (int)((millis() - sayT) / 45)); sayTalk = vis < len;
  int cut = len; const int COLS = (w - 6) / 4;
  if (len > COLS) { cut = COLS; while (cut > 0 && say[cut] != ' ') cut--; if (!cut) cut = COLS; }     // перенос за словами
  u8g2.drawRFrame(x, y, w, 19, 4);
  u8g2.setDrawColor(0); u8g2.drawVLine(x, y + 7, 5); u8g2.setDrawColor(1);
  u8g2.drawLine(x, y + 6, x - 4, y + 9); u8g2.drawLine(x - 4, y + 9, x, y + 12);
  u8g2.setFont(u8g2_font_4x6_tf); char b[24];
  strlcpy(b, say, min((int)sizeof b, min(vis, cut) + 1)); u8g2.drawStr(x + 4, y + (cut < len ? 8 : 12), b);
  if (cut < len && len - cut - 1 > COLS) len = cut + 1 + COLS, vis = min(vis, len);      // запобіжник: за рамку не вилізе ніщо
  if (cut < len && vis > cut) { strlcpy(b, say + cut + 1, min((int)sizeof b, vis - cut)); u8g2.drawStr(x + 4, y + 15, b); }
}

static float look = 0;
static void drawFace(int cx, int cy, int pct, bool chg, uint32_t now, bool inv) {
  u8g2.setDrawColor(inv ? 0 : 1);
  bool blink = (now % 3200) < 140;
  if (chg) {                                            // ^ ^ — радіє зарядці
    u8g2.drawLine(cx - 8, cy, cx - 6, cy - 2); u8g2.drawLine(cx - 6, cy - 2, cx - 4, cy);
    u8g2.drawLine(cx + 4, cy, cx + 6, cy - 2); u8g2.drawLine(cx + 6, cy - 2, cx + 8, cy);
  } else if (pct < 10) {                                // - - сонний
    u8g2.drawHLine(cx - 8, cy, 5); u8g2.drawHLine(cx + 4, cy, 5);
  } else if (loadNow() > 200) {                         // > < — розлючена: забагато їдять
    const int j = 0; for (int o = 0; o < 2; o++) { u8g2.drawLine(cx - 9 + j, cy - 4 + o, cx - 4 + j, cy - 2 + o); u8g2.drawLine(cx + 8 + j, cy - 4 + o, cx + 3 + j, cy - 2 + o); }
    u8g2.drawBox(cx - 7 + j, cy - 1, 3, 3); u8g2.drawBox(cx + 4 + j, cy - 1, 3, 3);
  } else if (blink) {
    u8g2.drawHLine(cx - 8, cy, 5); u8g2.drawHLine(cx + 4, cy, 5);
  } else {
    int lk = (int)roundf(look); u8g2.drawBox(cx - 7 + lk, cy - 2, 3, 4); u8g2.drawBox(cx + 5 + lk, cy - 2, 3, 4);
    if (pct >= 80) { u8g2.setDrawColor(inv ? 1 : 0); u8g2.drawPixel(cx - 6 + lk, cy - 2); u8g2.drawPixel(cx + 6 + lk, cy - 2); u8g2.setDrawColor(inv ? 0 : 1); }
  }
  int my = cy + 7;
  if (sayTalk && (now / 110) & 1) u8g2.drawRBox(cx - 3, my - 1, 7, 4, 1);          // рот рухається, поки з'являється текст
  else if (!chg && loadNow() > 200) { for (int k = 0; k < 4; k++) u8g2.drawLine(cx - 5 + k * 3, my + (k & 1 ? 0 : 2), cx - 2 + k * 3, my + (k & 1 ? 2 : 0)); }      // зуби зціплені
  else if (chg || pct >= 80) {                               // широка усмішка
    u8g2.drawLine(cx - 5, my - 1, cx - 2, my + 2); u8g2.drawHLine(cx - 2, my + 2, 5); u8g2.drawLine(cx + 2, my + 2, cx + 5, my - 1);
  } else if (pct >= 50) {
    u8g2.drawLine(cx - 4, my, cx - 2, my + 1); u8g2.drawHLine(cx - 2, my + 1, 5); u8g2.drawLine(cx + 2, my + 1, cx + 4, my);
  } else if (pct >= 25) {
    u8g2.drawHLine(cx - 3, my, 7);
  } else if (pct >= 10) {                               // сумний
    u8g2.drawLine(cx - 4, my + 1, cx - 2, my); u8g2.drawHLine(cx - 2, my, 5); u8g2.drawLine(cx + 2, my, cx + 4, my + 1);
  } else {
    u8g2.drawCircle(cx, my, 2);                         // «о» — позіхає
  }
  u8g2.setDrawColor(1);
}

static void drawBatteryBody(int pct, bool chg, uint32_t now) {
  const int x = 4, y = 7, w = 36, h = 54;
  float target = pct / 100.0f;
  if (fillAnim < 0) fillAnim = 0;
  // при вході рідина «наливається»; при зарядці — повільно хвилюється вгору-вниз
  animTo(fillAnim, chg ? min(1.0f, target + 0.06f * sinf(now / 600.0f)) : target, 0.08f);
  u8g2.drawRBox(x + 12, y - 4, 12, 5, 1);               // клема
  u8g2.drawRFrame(x, y, w, h, 5);
  u8g2.drawRFrame(x + 1, y + 1, w - 2, h - 2, 4);
  int innerTop = y + 3, innerH = h - 6;
  int level = innerTop + innerH - (int)(innerH * fillAnim);
  for (int xx = x + 3; xx < x + w - 3; xx++) {
    // поверхня — дві хвилі різної довжини
    float wave = sinf(xx * 0.45f + now / 230.0f) * 1.3f + sinf(xx * 0.21f - now / 410.0f) * 0.8f;
    int top = level + (fillAnim < 0.98f && fillAnim > 0.02f ? (int)roundf(wave) : 0);
    top = max(top, innerTop);
    if (top < innerTop + innerH) u8g2.drawVLine(xx, top, innerTop + innerH - top);
  }
  // бульбашки в рідині
  for (int k = 0; k < 3; k++) {
    uint32_t ph = (now / 25 + k * 37) % 60;
    int bx = x + 8 + k * 9, by = innerTop + innerH - ph * innerH / 60;
    if (by > level + 3) { u8g2.setDrawColor(0); u8g2.drawPixel(bx, by); u8g2.setDrawColor(1); }
  }
  // обличчя: інверсне, якщо рідина вище очей
  const int fy = y + 24, cx = x + w / 2;
  animTo(look, sayTalk || (now / 2600) % 3 == 0 ? 2.0f : (now / 2600) % 3 == 1 ? 0.0f : -2.0f, 0.18f);     // говорить — дивиться на хмаринку
  // межа рідини може пройти просто через очі: те, що над нею, світле, що під нею — темне
  if (level > innerTop) { u8g2.setClipWindow(x + 2, innerTop, x + w - 2, min(level, innerTop + innerH)); drawFace(cx, fy, pct, chg, now, false); }
  if (level < innerTop + innerH) { u8g2.setClipWindow(x + 2, max(level, innerTop), x + w - 2, innerTop + innerH); drawFace(cx, fy, pct, chg, now, true); }
  u8g2.setMaxClipWindow();
  // ефекти настрою
  if (chg) {                                            // блискавка мерехтить
    static const uint16_t B[11] = {0xf0, 0x78, 0x3c, 0x1e, 0xfe, 0x70, 0x38, 0x1c, 0x0c, 0x06, 0x02};      // під усмішкою, у самій рідині
    float p = 0.5f + 0.5f * sinf(now / 220.0f); int by = y + 37 - (int)roundf(p * 1.4f); u8g2.setDrawColor(2);
    for (int r = 0; r < 11; r++) for (int c = 0; c < 9; c++) if (B[r] >> c & 1) u8g2.drawPixel(cx - 4 + c, by + r);
    u8g2.setDrawColor(1);
    for (int k = 0; k < 3; k++) { int f = (now / 45 + k * 9) % 27; if (f < 9) u8g2.drawVLine(cx - 8 + k * 8, max(0, f - 8), 2); }       // заряд сиплеться в клему
  } else if (pct >= 90) {                               // іскорки
    for (int k = 0; k < 3; k++) {
      uint32_t ph = (now / 90 + k * 11) % 24;
      if (ph < 8) { int sx = 44, sy = 9 + k * 24 - (k == 2 ? 3 : 0), r = ph < 4 ? ph / 2 : (7 - ph) / 2; u8g2.drawHLine(sx - r, sy, 1 + r * 2); u8g2.drawVLine(sx, sy - r, 1 + r * 2); }
    }
  } else if (pct >= 10 && (pct < 25 || loadNow() > 180)) {   // піт: мало заряду або важка робота
    int dy = (now / 60) % 18;
    u8g2.setDrawColor(2); int dx = x + w - 6; u8g2.drawVLine(dx, y + 12 + dy, 4); u8g2.drawVLine(dx - 1, y + 14 + dy, 2); u8g2.drawVLine(dx + 1, y + 14 + dy, 2); u8g2.setDrawColor(1);
  } else if (pct < 10) {                                // Z-z-z
    u8g2.setFont(u8g2_font_4x6_tf);
    for (int k = 0; k < 3; k++) {             // літають над акумулятором, у межах лівої колонки
      int ph = (now / 40 + k * 20) % 60;
      u8g2.drawStr(27 + ph / 10, 27 - ph / 4, k == 1 ? "Z" : "z");
    }
  }
}

static void pageState(int ox, int pct, bool chg) {
  char b[24]; const PowerInfo& pi = powerInfo();
  static float shown = -1; if (shown < 0) shown = 0; animTo(shown, (float)pct, 0.12f);
  snprintf(b, sizeof b, "%d", (int)roundf(shown));
  u8g2.setFont(u8g2_font_logisoso16_tn); u8g2.drawStr(ox + 52, 17, b); int w = u8g2.getStrWidth(b);
  u8g2.setFont(UI_FONT); u8g2.drawStr(ox + 54 + w, 17, "%");
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* st = chg ? "charging" : pi.state == PWR_PLUGGED ? "cable" : powerSaving() ? "saving" : "battery";
  u8g2.drawStr(ox + 126 - u8g2.getStrWidth(st), 10, st);
  { const int ml = pi.meter ? pi.minutes : minutesLeft(); if (pi.state != PWR_PLUGGED && ml >= 0) { snprintf(b, sizeof b, "%dh %02dm", min(99, ml / 60), ml % 60); u8g2.drawStr(ox + 126 - u8g2.getStrWidth(b), 17, b); } }
  if (pi.meter) {                                                                  // навантаження: 300 мА — повна шкала
    static float ld = 0; animTo(ld, min(1.0f, fabsf(pi.mA) / 300.0f), 0.15f);
    snprintf(b, sizeof b, "%.0f mA", fabsf(pi.mA)); int bw = u8g2.getStrWidth("000 mA");
    u8g2.drawStr(ox + 126 - u8g2.getStrWidth(b), 27, b); uiBar(ox + 52, 21, 126 - 52 - bw - 4, 6, ld);
  } else { snprintf(b, sizeof b, "%.2f V", readBattery()); u8g2.drawStr(ox + 52, 27, b); }
  drawSay(ox + 52, 30, 75, pct, chg);
  // економія: кнопка A просто тут; увімкнено — плашка заливається зліва направо
  static float eco = -1, knob = -1; const bool on = vs.powerSave == 2; if (eco < 0) eco = on; animTo(eco, on ? 1.0f : 0.0f, 0.25f);
  const int px = ox + 52, py = 51; u8g2.drawRFrame(px, py, 75, 13, 4); u8g2.setFont(u8g2_font_5x7_tf); u8g2.setFontMode(1);
  u8g2.drawDisc(px + 7, py + 6, 4); u8g2.setDrawColor(0); u8g2.drawStr(px + 5, py + 10, "A"); u8g2.setDrawColor(1);
  u8g2.drawStr(px + 15, py + 9, "Saving"); uiToggle(px + 54, py + 2, on, knob);
  if (eco > 0.02f && eco < 0.98f) uiXorBox(px + 1, py + 1, max(3, (int)(73 * (on ? eco : 1 - eco))), 11, 3);
}

// Сторінка 2: просто цифри
static void pageInfo(int ox, int pct, bool chg) {
  extern float batteryCalibration;
  char b[24];
  float mn = 9, mx = 0;
  for (int i = 0; i < histN; i++) { mn = min(mn, hist[i]); mx = max(mx, hist[i]); }
  u8g2.setFont(u8g2_font_4x6_tf);
  const PowerInfo& pi = powerInfo();
  static const char* const KU[6] = {"Voltage", "Current", "Power", "Used", "Capacity", "3.3V line"};
  static const char* const KW[6] = {"Voltage", "Charge", "Status", "Range", "Calib.", ""};
  const char* const* K = pi.meter ? KU : KW;
  const int rows = pi.meter ? 7 : 6;
  for (int i = 0; i < rows; i++) {
    int y = (pi.meter ? 12 : 16) + i * 8;
    u8g2.drawStr(ox + 52, y, i == rows - 1 ? "Chip" : K[i]);
    if (i == rows - 1) { snprintf(b, sizeof b, "%.1f C", chipTemp()); u8g2.drawStr(ox + 126 - u8g2.getStrWidth(b), y, b); break; }
    if (pi.meter) switch (i) {
      case 0: snprintf(b, sizeof b, "%.3f V", pi.volts); break;
      case 1: snprintf(b, sizeof b, "%s%.0f mA", pi.mA < 0 ? "+" : "", fabsf(pi.mA)); break;     // «+» — заряджається
      case 2: snprintf(b, sizeof b, "%.0f mW", pi.volts * fabsf(pi.mA)); break;
      case 3: snprintf(b, sizeof b, "%.0f mAh", pi.mAhUsed); break;
      case 4: snprintf(b, sizeof b, vs.batCapKnown ? "%u mAh" : "~%u mAh", vs.batCap); break;
      case 5: if (railVolts() > 0) snprintf(b, sizeof b, "%.2f V", railVolts()); else strcpy(b, "..."); break;
    } else switch (i) {
      case 0: snprintf(b, sizeof b, "%.2f V", readBattery()); break;
      case 1: snprintf(b, sizeof b, "%d%%", pct); break;
      case 2: strlcpy(b, chg ? "charging" : "on battery", sizeof b); break;
      case 3: if (histN) snprintf(b, sizeof b, "%.2f-%.2f", mn, mx); else strcpy(b, "-"); break;
      case 4: snprintf(b, sizeof b, "x%.3f", batteryCalibration); break;
    }
    u8g2.drawStr(ox + 126 - u8g2.getStrWidth(b), y, b);
  }
}

// Сторінка 3: графік — сітка пунктиром, площа під кривою «сіточкою», точка «зараз» блимає
static void pageGraph(int ox) {
  const int gx = ox + 68, gy = 12, gw = 56, gh = 38;
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(ox + 52, 7, "volts");
  u8g2.drawStr(ox + 52, gy + 5, "4.2");
  u8g2.drawStr(ox + 52, gy + gh / 2 + 3, "3.8");
  u8g2.drawStr(ox + 52, gy + gh, "3.4");
  for (int k = 0; k <= 2; k++) { int y = gy + k * gh / 2; for (int x = gx; x < gx + gw; x += 3) u8g2.drawPixel(x, y); }
  u8g2.drawVLine(gx - 1, gy, gh + 1);
  if (histN < 2) { int my = gy + gh / 2; u8g2.setDrawColor(0); u8g2.drawBox(gx + 2, my - 8, gw - 2, 17); u8g2.setDrawColor(1); u8g2.drawStr(gx + 8, my - 1, "collecting"); u8g2.drawStr(gx + 8, my + 7, "every 30 s"); }
  else {
    int px = -1, py = 0;
    for (int i = 0; i < histN; i++) {
      int x = gx + (120 - histN + i) * (gw - 1) / 119;                      // «зараз» завжди праворуч
      int y = gy + gh - (int)((constrain(hist[i], 3.4f, 4.2f) - 3.4f) / 0.8f * gh);
      if (px >= 0) {
        u8g2.drawLine(px, py, x, y);
        for (int xx = px; xx <= x; xx++) for (int yy = y + 2; yy < gy + gh; yy++) if (((xx + yy) & 3) == 0) u8g2.drawPixel(xx, yy);
      }
      px = x; py = y;
    }
    if ((millis() / 400) & 1) u8g2.drawDisc(px, py, 2); else u8g2.drawCircle(px, py, 2);
  }
  u8g2.drawStr(gx, 60, "-60m");
  u8g2.drawStr(gx + gw - 11, 60, "now");
}

// Сторінка 4: споживання струму за годину — стовпчики, шкала підлаштовується сама
static void pageCurrent(int ox) {
  const PowerInfo& pi = powerInfo(); char b[20]; const int gx = ox + 52, gy = 24, gh = 28;
  static float shown = 0; static uint32_t seen = 0; if (millis() - seen > 300) shown = fabsf(pi.mA); seen = millis(); animTo(shown, fabsf(pi.mA), 0.2f);
  snprintf(b, sizeof b, "%.0f", shown); u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(gx, 16, b); int w = u8g2.getStrWidth(b);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(gx + w + 3, 16, pi.mA < 0 ? "mA in" : "mA");
  float top = 100; for (int i = 0; i < histN; i++) top = max(top, fabsf(amps[i]));
  top = ceilf(top / 50) * 50;
  for (int x = 0; x < 74; x += 3) { u8g2.drawPixel(gx + x, gy); u8g2.drawPixel(gx + x, gy + gh / 2); }
  u8g2.drawHLine(gx, gy + gh, 74);
  for (int i = 0; i < 37; i++) {
    int k = histN - 37 * 3 + i * 3, n = 0; float v = 0; for (int j = 0; j < 3; j++) if (k + j >= 0 && k + j < histN) { v += fabsf(amps[k + j]); n++; }
    if (n) { int h = max(1, (int)(v / n / top * gh)); u8g2.drawBox(gx + i * 2, gy + gh - h, 1, h); }
  }
  snprintf(b, sizeof b, "%.0f", top); u8g2.drawStr(gx + 74 - u8g2.getStrWidth(b), gy - 2, b);
  u8g2.drawStr(gx, 61, "-55m"); u8g2.drawStr(gx + 62, 61, "now");
}

void appBatteryRun() {
  static const uint8_t PU[5] = {0, 4, 1, 2, 3}, PW[3] = {0, 1, 2}; const bool mt = powerInfo().meter; const int PAGES = mt ? 5 : 3; const uint8_t* const P = mt ? PU : PW; static bool sliding = false; if (page >= PAGES) page = PAGES - 1;
  if (navJustEntered()) { sliding = fromMenu; fromMenu = false; fillAnim = 0; sayT = 0; page = 0; pageX = 0; batteryService(); int p0 = getBatteryPercent(); if (p0 <= 20) sndBatLow(); else if (p0 >= 95) sndBatFull(); }
  if (keyPressed(BTN_RIGHT) && page < PAGES - 1) { page++; audioEvent(SND_NAV); }
  if (keyPressed(BTN_LEFT) && page > 0) { page--; audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) {
    vs.powerSave = vs.powerSave == 2 ? 1 : 2; settingsSave(); audioEvent(vs.powerSave == 2 ? SND_TOGGLE_ON : SND_TOGGLE_OFF); page = 0;
    sayNow(vs.powerSave != 2 ? "Full speed! I save from 20%" : powerInfo().state == PWR_BATTERY ? "Small steps now. We last longer" : "Good. I will save off the cable");
  }
  if (keyPressed(BTN_B) || (sliding && keyPressed(BTN_UP))) { audioEvent(SND_BACK); if (sliding) navSlide(-2); navBack(); return; }
  // сторінка перегортається за чверть секунди і стає рівно на місце: пружина довго доїжджала, і з краю стирчав шматок сусідньої
  static int slideTo = 0; static float slideFrom = 0; static uint32_t slideT = 0;
  if (navJustEntered()) slideTo = 0;
  if (page != slideTo) { slideFrom = pageX; slideTo = page; slideT = millis(); }
  { const float k = vs.animSpeed == 3 ? 1 : min(1.0f, (millis() - slideT) / 240.0f); pageX = slideFrom + (slideTo - slideFrom) * easeOutCubic(k); if (k >= 1 || fabsf(pageX - slideTo) * 80 < 1) pageX = slideTo; }
  uint32_t now = millis();
  int pct = getBatteryPercent();
  bool chg = batteryCharging();
  u8g2.clearBuffer();
  drawBatteryBody(pct, chg, now);
  u8g2.setClipWindow(47, 0, 128, 64);
  for (int p = 0; p < PAGES; p++) {
    int ox = (int)roundf((p - pageX) * 80);
    if (abs(ox) >= 80) continue;
    switch (P[p]) { case 0: pageState(ox, pct, chg); break; case 1: pageInfo(ox, pct, chg); break; case 2: pageGraph(ox); break; case 3: pageCurrent(ox); break; default: pageLoad(ox); break; }
  }
  u8g2.setMaxClipWindow();
  u8g2.setDrawColor(0); u8g2.drawBox(126 - PAGES * 4, 0, 2 + PAGES * 4, 4); u8g2.setDrawColor(1);          // крапки сторінок на чистому тлі
  for (int p = 0; p < PAGES; p++) { if (p == page) u8g2.drawBox(128 - (PAGES - p) * 4, 0, 3, 3); else u8g2.drawPixel(129 - (PAGES - p) * 4, 1); }
  u8g2.sendBuffer();
}
