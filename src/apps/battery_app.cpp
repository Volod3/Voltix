// Voltix — екран акумулятора
// Акумулятор з «рідиною» і обличчям: настрій залежить від заряду, при зарядці — блискавка.
// Праворуч: відсоток, напруга, прогноз часу, графік напруги за останню годину.
// ←/→ — сторінки (стан / цифри / графік), B — назад.
#include "../voltix.h"

static float hist[120];            // напруга кожні 30 с (година)
static int histN = 0;
static uint32_t histT = 0;
static float fillAnim = -1;
static int page = 0; static float pageX = 0, pageV = 0;

// Викликається з loop(): збирає історію напруги
void batteryService() {
  if (histN && millis() - histT < 30000) return;
  histT = millis();
  float v = readBattery();
  if (histN < 120) hist[histN++] = v;
  else { memmove(hist, hist + 1, sizeof(float) * 119); hist[119] = v; }
}

// Заряджається, якщо напруга помітно зростає або вище порогу повного заряду
bool batteryCharging() {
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

static void drawFace(int cx, int cy, int pct, bool chg, uint32_t now, bool inv) {
  u8g2.setDrawColor(inv ? 0 : 1);
  bool blink = (now % 3200) < 140;
  if (chg) {                                            // ^ ^ — радіє зарядці
    u8g2.drawLine(cx - 8, cy, cx - 6, cy - 2); u8g2.drawLine(cx - 6, cy - 2, cx - 4, cy);
    u8g2.drawLine(cx + 4, cy, cx + 6, cy - 2); u8g2.drawLine(cx + 6, cy - 2, cx + 8, cy);
  } else if (pct < 10) {                                // - - сонний
    u8g2.drawHLine(cx - 8, cy, 5); u8g2.drawHLine(cx + 4, cy, 5);
  } else if (blink) {
    u8g2.drawHLine(cx - 8, cy, 5); u8g2.drawHLine(cx + 4, cy, 5);
  } else {
    u8g2.drawBox(cx - 7, cy - 2, 3, 4); u8g2.drawBox(cx + 5, cy - 2, 3, 4);
    if (pct >= 80) { u8g2.setDrawColor(inv ? 1 : 0); u8g2.drawPixel(cx - 6, cy - 2); u8g2.drawPixel(cx + 6, cy - 2); u8g2.setDrawColor(inv ? 0 : 1); }
  }
  int my = cy + 7;
  if (chg || pct >= 80) {                               // широка усмішка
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
  int fy = y + 24;
  drawFace(x + w / 2, fy, pct, chg, now, level < fy - 2);
  // ефекти настрою
  if (chg) {                                            // блискавка мерехтить
    if ((now / 300) & 1) {
      int bx = 44, by = 8;
      u8g2.drawTriangle(bx + 4, by, bx, by + 7, bx + 4, by + 6);
      u8g2.drawTriangle(bx + 3, by + 5, bx + 7, by + 5, bx + 2, by + 12);
    }
  } else if (pct >= 90) {                               // іскорки
    for (int k = 0; k < 3; k++) {
      uint32_t ph = (now / 90 + k * 11) % 24;
      if (ph < 8) { int sx = 42 + k * 3, sy = 10 + k * 14; u8g2.drawHLine(sx - ph / 3, sy, 1 + ph / 3 * 2); u8g2.drawVLine(sx, sy - ph / 3, 1 + ph / 3 * 2); }
    }
  } else if (pct < 25 && pct >= 10) {                   // крапля поту стікає
    int dy = (now / 60) % 18;
    u8g2.drawDisc(x + w - 6, y + 14 + dy, 1); u8g2.drawPixel(x + w - 6, y + 12 + dy);
  } else if (pct < 10) {                                // Z-z-z
    u8g2.setFont(u8g2_font_4x6_tf);
    for (int k = 0; k < 3; k++) {             // літають над акумулятором, у межах лівої колонки
      int ph = (now / 40 + k * 20) % 60;
      u8g2.drawStr(30 + ph / 8, 34 - ph / 2, "z");
    }
  }
}

static const char* timeLeftText(bool chg) {
  static char b[24];
  int ml = minutesLeft();
  if (chg) return "plugged in";
  if (ml >= 0) { snprintf(b, sizeof b, "~%dh %02dm left", ml / 60, ml % 60); return b; }
  if (histN < 6) return "estimating...";        // перші ~3 хвилини
  return "holding steady";                       // напруга не падає — прогноз не потрібен
}

static void pageState(int ox, int pct, bool chg) {
  char b[24];
  u8g2.setFont(u8g2_font_logisoso22_tn);
  snprintf(b, sizeof b, "%d", pct);
  u8g2.drawStr(ox + 52, 30, b);
  int w = u8g2.getStrWidth(b);
  u8g2.setFont(u8g2_font_7x13B_tf);
  u8g2.drawStr(ox + 54 + w, 30, "%");
  const char* mood = chg ? "Charging..." : pct >= 90 ? "Full of energy!" : pct >= 70 ? "Feeling great" :
                     pct >= 45 ? "Doing fine" : pct >= 25 ? "Getting tired" : pct >= 10 ? "Low! Charge me" : "Sleeping soon...";
  u8g2.setFont(UI_FONT);
  u8g2.drawUTF8(ox + 52, 43, mood);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(ox + 52, 55, timeLeftText(chg));
}

// Сторінка 2: просто цифри
static void pageInfo(int ox, int pct, bool chg) {
  extern float batteryCalibration;
  char b[24];
  float mn = 9, mx = 0;
  for (int i = 0; i < histN; i++) { mn = min(mn, hist[i]); mx = max(mx, hist[i]); }
  u8g2.setFont(UI_FONT);
  u8g2.drawUTF8(ox + 52, 12, "Info");
  u8g2.setFont(u8g2_font_4x6_tf);
  struct { const char* k; } K[5] = {{"Voltage"}, {"Charge"}, {"Status"}, {"Range"}, {"Calib."}};
  for (int i = 0; i < 5; i++) {
    int y = 23 + i * 8;
    u8g2.drawStr(ox + 52, y, K[i].k);
    switch (i) {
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
  const int gx = ox + 68, gy = 10, gw = 58, gh = 40;
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(ox + 52, gy + 5, "4.2");
  u8g2.drawStr(ox + 52, gy + gh / 2 + 3, "3.8");
  u8g2.drawStr(ox + 52, gy + gh, "3.4");
  for (int k = 0; k <= 2; k++) { int y = gy + k * gh / 2; for (int x = gx; x < gx + gw; x += 3) u8g2.drawPixel(x, y); }
  u8g2.drawVLine(gx - 1, gy, gh + 1);
  if (histN < 2) { u8g2.drawStr(gx + 4, gy + gh / 2 - 4, "collecting"); u8g2.drawStr(gx + 4, gy + gh / 2 + 4, "every 30 s"); }
  else {
    int px = -1, py = 0;
    for (int i = 0; i < histN; i++) {
      int x = gx + i * (gw - 1) / 119;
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
  u8g2.drawStr(gx + gw - 12, 60, "now");
}

void appBatteryRun() {
  if (navJustEntered()) { fillAnim = 0; page = 0; pageX = 0; batteryService(); int p0 = getBatteryPercent(); if (p0 <= 20) sndBatLow(); else if (p0 >= 95) sndBatFull(); }
  if (keyPressed(BTN_RIGHT) && page < 2) { page++; audioEvent(SND_NAV); }
  if (keyPressed(BTN_LEFT) && page > 0) { page--; audioEvent(SND_NAV); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
  springTo(pageX, pageV, (float)page, 260, 24);
  uint32_t now = millis();
  int pct = getBatteryPercent();
  bool chg = batteryCharging();
  u8g2.clearBuffer();
  drawBatteryBody(pct, chg, now);
  u8g2.setClipWindow(48, 0, 127, 63);
  for (int p = 0; p < 3; p++) {
    int ox = (int)roundf((p - pageX) * 80);
    if (abs(ox) >= 80) continue;
    if (p == 0) pageState(ox, pct, chg); else if (p == 1) pageInfo(ox, pct, chg); else pageGraph(ox);
  }
  u8g2.setMaxClipWindow();
  for (int p = 0; p < 3; p++) { if (p == page) u8g2.drawBox(116 + p * 4, 0, 3, 3); else u8g2.drawPixel(117 + p * 4, 1); }
  u8g2.sendBuffer();
}
