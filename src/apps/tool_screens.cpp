// GameOS — екрани старих інструментів (логіка — у vmain.cpp, тут лише малювання)
#include "../voltix.h"

static void footer(const char* l, const char* r = nullptr) {
  u8g2.drawHLine(0, 55, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 63, l);
  if (r) u8g2.drawStr(126 - u8g2.getStrWidth(r), 63, r);
}

// ── ТВ-вимикач ───────────────────────────────────────────────────────────────
void drawTvKillerScreen(int idx, int total, bool running, bool paused) {
  u8g2.clearBuffer();
  uiHeader("TV-B-Gone", ICON_DISPLAY);
  uint32_t now = millis();
  // телевізор: екран «гасне», коли надсилаємо
  int tx = 6, ty = 17;
  u8g2.drawRFrame(tx, ty, 34, 24, 3);
  u8g2.drawLine(tx + 12, ty + 24, tx + 9, ty + 29); u8g2.drawLine(tx + 22, ty + 24, tx + 25, ty + 29); u8g2.drawHLine(tx + 7, ty + 29, 21);
  if (running && !paused) {
    int k = (now / 120) % 3;                    // «шум» на екрані ТВ
    for (int y = ty + 3; y < ty + 21; y += 2) for (int x = tx + 3 + ((y / 2 + k) & 1); x < tx + 31; x += 3) u8g2.drawPixel(x, y);
  } else {
    // символ живлення
    u8g2.drawCircle(tx + 17, ty + 12, 6, U8G2_DRAW_ALL); u8g2.setDrawColor(0); u8g2.drawBox(tx + 15, ty + 4, 5, 6); u8g2.setDrawColor(1);
    u8g2.drawVLine(tx + 17, ty + 4, 7);
  }
  // промені від приставки до ТВ
  if (running && !paused) for (int i = 0; i < 3; i++) {
    int x = 46 + (int)((now / 6 + i * 10) % 28);         // хвилі не заходять на текст справа
    u8g2.drawCircle(x, 29, 4, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_LOWER_LEFT);
  }
  u8g2.setFont(u8g2_font_6x10_tf);
  const char* st = !running ? "Ready" : paused ? "Paused" : "Sending";
  u8g2.drawStr(84, 27, st);
  char b[24]; snprintf(b, sizeof b, "%d / %d", idx, total);
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(84, 38, b);
  uiBar(4, 46, 120, 7, total ? (float)idx / total : 0);
  footer(!running ? "A: start" : paused ? "A: stop" : "A: pause", "B: back  L+R: pin");
  u8g2.sendBuffer();
}

// ── GPIO ─────────────────────────────────────────────────────────────────────
void drawGpioScreen(int pin, bool high) {
  // історія рівня — «логічний аналізатор», що біжить справа наліво
  static uint8_t hist[56]; static int hi = 0; static uint32_t histT = 0; static int lastPin = -1;
  if (pin != lastPin) { memset(hist, high, sizeof hist); lastPin = pin; }
  if (millis() - histT > 60) { histT = millis(); hist[hi++ % 56] = high; }
  u8g2.clearBuffer();
  uiHeader("GPIO");
  // вибір піна: ◀ GPIO 5 ▶  (y 14..25)
  char b[12]; snprintf(b, sizeof b, "GPIO %d", pin);
  u8g2.setFont(u8g2_font_7x13B_tf); uiCenterStr(25, b);
  int w = u8g2.getStrWidth(b);
  u8g2.drawTriangle(64 - w / 2 - 12, 20, 64 - w / 2 - 7, 15, 64 - w / 2 - 7, 25);
  u8g2.drawTriangle(64 + w / 2 + 12, 20, 64 + w / 2 + 7, 15, 64 + w / 2 + 7, 25);
  // осцилограма в рамці (y 28..43): HIGH — верхня лінія, LOW — нижня
  u8g2.drawRFrame(6, 28, 116, 16, 2);
  for (int i = 0; i < 56; i++) {
    int v = hist[(hi + i) % 56], pv = hist[(hi + i + 55) % 56];
    int x = 8 + i * 2, y = v ? 31 : 40;
    u8g2.drawHLine(x, y, 2);
    if (i && v != pv) u8g2.drawVLine(x, 31, 10);
  }
  // стан (базова лінія 53, над лінією підказок y 55)
  u8g2.setFont(UI_FONT);
  const char* st = high ? "HIGH  3.3 V" : "LOW  0 V";
  int sw = uiUTF8Width(st);
  if (high) { u8g2.drawRBox(64 - sw / 2 - 5, 45, sw + 10, 10, 3); u8g2.setDrawColor(0); }
  uiDrawUTF8(64 - sw / 2, 53, st);
  u8g2.setDrawColor(1);
  footer("A: toggle  </>: pin", "B: back");
  u8g2.sendBuffer();
}

// ── Серво: півколо зі стрілкою ───────────────────────────────────────────────
void drawServoScreen(int pin, int angle) {
  static float shown = 90;
  animTo(shown, (float)angle, 0.35f);
  u8g2.clearBuffer();
  uiHeader("Servo", ICON_SERVO);
  int cx = 64, cy = 50, r = 34;
  u8g2.drawCircle(cx, cy, r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  for (int a = 0; a <= 180; a += 30) {
    float rad = (180 - a) * 0.01745f;
    u8g2.drawLine(cx + (int)(cosf(rad) * (r - 4)), cy - (int)(sinf(rad) * (r - 4)), cx + (int)(cosf(rad) * r), cy - (int)(sinf(rad) * r));
  }
  float rad = (180 - shown) * 0.01745f;
  u8g2.drawLine(cx, cy, cx + (int)(cosf(rad) * (r - 7)), cy - (int)(sinf(rad) * (r - 7)));
  u8g2.drawLine(cx + 1, cy, cx + 1 + (int)(cosf(rad) * (r - 7)), cy - (int)(sinf(rad) * (r - 7)));
  u8g2.drawDisc(cx, cy, 3);
  char b[12]; snprintf(b, sizeof b, "%d", angle);
  u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(2, 52, b);
  int w = u8g2.getStrWidth(b); u8g2.drawCircle(4 + w, 42, 1);       // знак градуса
  u8g2.setFont(u8g2_font_4x6_tf);
  snprintf(b, sizeof b, "pin %d", pin); u8g2.drawStr(2, 20, b);
  footer("</> 5  ^v 1  A: 90", "B: back");
  u8g2.sendBuffer();
}

// ── RGB LED і світлодіод плати ───────────────────────────────────────────────
void drawLedToolScreen(bool on, const char* effect, int idx, int count, const char* d2, int d2idx, int d2count, uint32_t color) {
  u8g2.clearBuffer();
  uiHeader("LED", ICON_LED);
  // «лампочка»: світиться, коли увімкнено, промені пульсують
  int cx = 20, cy = 33;
  u8g2.drawCircle(cx, cy, 9);
  if (on) {
    u8g2.drawDisc(cx, cy, 6);
    int ph = (millis() / 150) % 3;
    for (int k = 0; k < 8; k++) { float a = k * 0.785f; int r1 = 11 + ph, r2 = 13 + ph; u8g2.drawLine(cx + (int)(cosf(a) * r1), cy + (int)(sinf(a) * r1), cx + (int)(cosf(a) * r2), cy + (int)(sinf(a) * r2)); }
  }
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(42, 20, "RGB effect");
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(42, 30, on ? effect : "off");
  for (int i = 0; i < count; i++) { int x = 42 + i * 7; if (i == idx) u8g2.drawBox(x, 33, 5, 3); else u8g2.drawPixel(x + 2, 34); }
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(42, 44, "Board LED (D2)");
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(42, 52, d2);
  (void)d2idx; (void)d2count; (void)color;
  footer("A: on/off  </>: effect", "^v: D2");
  u8g2.sendBuffer();
}

// ── Стрічка WS2812 ───────────────────────────────────────────────────────────
void drawLedStripCount(int n) {
  u8g2.clearBuffer();
  uiHeader("LED strip");
  u8g2.setFont(UI_FONT); u8g2.drawUTF8(4, 23, "How many LEDs?");
  // число праворуч у рамці зі стрілками
  char b[8]; snprintf(b, sizeof b, "%d", n);
  u8g2.setFont(u8g2_font_logisoso16_tn);
  int w = u8g2.getStrWidth(b);
  u8g2.drawStr(110 - w, 32, b);
  u8g2.drawTriangle(120, 19, 116, 23, 124, 23); u8g2.drawTriangle(120, 32, 116, 28, 124, 28);
  // стрічка окремим рядком (y 40..48): до 16 «світлодіодів», по ній біжить вогник
  int m = min(n, 16);
  int step = 7, x0 = 64 - (m * step) / 2 + 3;
  u8g2.drawRFrame(x0 - 5, 39, m * step + 3, 11, 3);          // «стрічка», на якій сидять світлодіоди
  for (int i = 0; i < m; i++) {
    int x = x0 + i * step;
    if ((millis() / 120) % m == (uint32_t)i) u8g2.drawRBox(x - 2, 42, 5, 5, 1); else u8g2.drawRFrame(x - 2, 42, 5, 5, 1);
  }
  if (n > 16) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x0 + m * step - 2, 47, "+"); }
  footer("</>: 1  ^v: 10  A: ok", "B: back");
  u8g2.sendBuffer();
}
void drawLedStripFx(const char* fx, int idx, int cnt, int brightPct, int n) {
  u8g2.clearBuffer();
  uiHeader("LED strip", ICON_LED);
  u8g2.setFont(u8g2_font_7x13B_tf); uiCenterStr(28, fx);
  char b[24]; snprintf(b, sizeof b, "%d / %d   %d LEDs", idx + 1, cnt, n);
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(37, b);
  u8g2.drawStr(4, 49, "brightness");
  uiBar(46, 43, 78, 7, brightPct / 100.0f);
  footer("</>: effect  ^v: light", "B: back");
  u8g2.sendBuffer();
}

// ── Мелодії ──────────────────────────────────────────────────────────────────
void drawMelodyScreen(const char* name, int idx, int cnt, bool playing, int vol, float progress) {
  u8g2.clearBuffer();
  uiHeader("Melodies", ICON_MUSIC);
  // ноти, що «пливуть», поки грає
  if (playing) for (int k = 0; k < 3; k++) {
    int x = 8 + k * 9, y = 30 - (int)((millis() / 70 + k * 9) % 14);
    u8g2.drawDisc(x, y, 2); u8g2.drawVLine(x + 2, y - 6, 6);
  } else { u8g2.drawDisc(14, 30, 3); u8g2.drawVLine(17, 21, 9); u8g2.drawHLine(17, 21, 4); }
  u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(36, 30, name);
  char b[12]; snprintf(b, sizeof b, "%d/%d", idx + 1, cnt);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(36, 38, b);
  uiBar(36, 41, 88, 6, progress);
  u8g2.drawStr(4, 52, "vol");
  for (int i = 0; i < 5; i++) { int h = 2 + i; if (i < vol) u8g2.drawBox(20 + i * 5, 53 - h, 3, h); else u8g2.drawPixel(21 + i * 5, 52); }
  footer(playing ? "A: stop  </>: song" : "A: play  </>: song", "^v: vol");
  u8g2.sendBuffer();
}
