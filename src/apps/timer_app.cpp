// Voltix — таймер
// Налаштування: ←/→ — поле (год/хв/с), ↑/↓ — значення, A — старт.
// Відлік: A — пауза/продовжити, утримати B — скасувати, B — у меню (таймер іде далі).
// Коли час вийшов — з будь-якого екрана відкривається сигнал: миготить екран і LED.
#include "../voltix.h"

static int hh = 0, mm = 5, ss = 0, field = 1;
static float fieldX = 1, fieldV = 0;
static float roll[3] = {0, 0, 0};          // прокрутка цифр (±1 → 0)
static bool running = false, paused = false, ringing = false;
static uint32_t durMs = 0, endMs = 0, pauseLeft = 0, ringT = 0;
static GameMode modeBeforeRing = MODE_MENU;

static uint32_t leftMs() {
  if (!running) return 0;
  if (paused) return pauseLeft;
  int32_t l = (int32_t)(endMs - millis());
  return l > 0 ? l : 0;
}

// Викликається з loop() у будь-якому режимі: коли час вийшов — сигнал
void timerService() {
  if (running && !paused && !ringing && leftMs() == 0) {
    running = false; ringing = true; ringT = millis();
    if (currentMode != MODE_TIMER) { modeBeforeRing = currentMode; currentMode = MODE_TIMER; }
    else modeBeforeRing = MODE_OTHER;
  }
}
bool timerRunning() { return running; }

static void drawDigits2(int x, int y, int v, float r, bool sel) {
  // дві цифри з «барабанною» прокруткою: r>0 — нове число заїжджає згори
  char a[4], b[4];
  snprintf(a, sizeof a, "%02d", v);
  int prev = r > 0 ? v - 1 : v + 1;
  snprintf(b, sizeof b, "%02d", (prev + 100) % 100);
  int off = (int)roundf(r * 22);
  u8g2.setClipWindow(x - 2, y - 24, x + 32, y + 2);
  if (sel) { u8g2.drawRBox(x - 2, y - 24, 34, 27, 4); u8g2.setDrawColor(0); }
  u8g2.drawStr(x, y - off, a);
  if (off) u8g2.drawStr(x, y - off + (r > 0 ? 24 : -24), b);
  u8g2.setDrawColor(1);
  u8g2.setMaxClipWindow();
}

static void drawSetup() {
  u8g2.clearBuffer();
  uiHeader("Timer", ICON_TIMER);
  springTo(fieldX, fieldV, (float)field, 340, 26);
  for (auto& r : roll) animTo(r, 0, 0.35f);
  u8g2.setFont(u8g2_font_logisoso22_tn);
  int xs[3] = {8, 48, 88};
  int vals[3] = {hh, mm, ss};
  for (int i = 0; i < 3; i++) drawDigits2(xs[i], 44, vals[i], roll[i], i == field);
  u8g2.drawStr(40, 42, ":"); u8g2.drawStr(80, 42, ":");
  // підписи під полями і «бігунок» під вибраним
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* lb[3] = {"hours", "min", "sec"};
  for (int i = 0; i < 3; i++) u8g2.drawStr(xs[i] + 15 - u8g2.getStrWidth(lb[i]) / 2, 54, lb[i]);
  u8g2.drawStr(2, 63, "^v value  <> field  A start");
  u8g2.sendBuffer();
}

static void drawHourglass(int x, int y, float frac, uint32_t now) {
  // пісковий годинник 13×20: зверху пісок зменшується, знизу росте, посередині тече струмінь
  u8g2.drawHLine(x, y, 13); u8g2.drawHLine(x, y + 19, 13);
  u8g2.drawLine(x + 1, y + 1, x + 6, y + 9); u8g2.drawLine(x + 11, y + 1, x + 6, y + 9);
  u8g2.drawLine(x + 6, y + 10, x + 1, y + 18); u8g2.drawLine(x + 6, y + 10, x + 11, y + 18);
  int top = (int)roundf(8 * (1 - frac)), bot = (int)roundf(8 * frac);
  for (int r = 0; r < 8; r++) {            // верхня колба: пісок лежить унизу, тане зверху
    int hw = 4 - r * 4 / 8;
    if (r >= 8 - top) u8g2.drawHLine(x + 6 - hw, y + 1 + r, 2 * hw + 1);
  }
  for (int k = 0; k < bot; k++) {          // нижня колба: гірка росте від дна
    int hw = 4 - k * 4 / 8;
    u8g2.drawHLine(x + 6 - hw, y + 18 - k, 2 * hw + 1);
  }
  if (frac < 1 && ((now / 120) & 1)) u8g2.drawVLine(x + 6, y + 10, 18 - bot - 10);
}

static void drawRunning() {
  uint32_t l = leftMs(), now = millis();
  u8g2.clearBuffer();
  uiHeader(paused ? "Paused" : "Timer", ICON_TIMER);
  char b[16];
  uint32_t s = (l + 999) / 1000;
  if (s >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", s / 3600, (s / 60) % 60, s % 60);
  else snprintf(b, sizeof b, "%02u:%02u", s / 60, s % 60);
  u8g2.setFont(s >= 3600 ? u8g2_font_logisoso22_tn : u8g2_font_logisoso28_tn);
  int w = u8g2.getStrWidth(b);
  bool show = !paused || ((now / 450) & 1);   // на паузі цифри блимають
  if (show) u8g2.drawStr(22 + (106 - w) / 2, 46, b);
  float frac = durMs ? 1.0f - (float)l / durMs : 1;
  drawHourglass(4, 20, frac, now);
  uiBar(2, 52, 124, 6, frac);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 64, paused ? "A resume  hold B cancel" : "A pause  hold B cancel  B menu");
  u8g2.sendBuffer();
}

static void drawRing() {
  uint32_t e = millis() - ringT;
  bool flash = (e / 180) & 1;
  // увесь екран миготить, контраст «дихає», LED червоний
  u8g2.setContrast(flash ? 255 : 40);
  setLed(flash ? 255 : 30, 0, 0);
  if ((e % 1600) < 20 || e < 30) sndTimerAlarm();
  u8g2.clearBuffer();
  if (flash) u8g2.drawBox(0, 0, 128, 64);
  u8g2.setDrawColor(flash ? 0 : 1);
  // дзвіночок, що хитається
  float a = sinf(e / 70.0f) * 0.4f;
  int cx = 64 + (int)roundf(sinf(a) * 4), cy = 18;
  // дзвіночок: купол, розширені боки, обідок, язичок хитається сильніше
  u8g2.drawDisc(64, cy - 13, 1);
  u8g2.drawCircle(cx, cy - 4, 7, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  u8g2.drawLine(cx - 7, cy - 4, cx - 9, cy + 9); u8g2.drawLine(cx + 7, cy - 4, cx + 9, cy + 9);
  u8g2.drawLine(cx - 6, cy - 4, cx - 8, cy + 9); u8g2.drawLine(cx + 6, cy - 4, cx + 8, cy + 9);
  u8g2.drawHLine(cx - 11, cy + 10, 23);
  u8g2.drawDisc(cx + (int)roundf(sinf(a) * 6), cy + 13, 2);
  // хвилі звуку по боках
  if ((e / 150) & 1) { u8g2.drawCircle(64, cy, 16, U8G2_DRAW_UPPER_RIGHT); u8g2.drawCircle(64, cy, 16, U8G2_DRAW_UPPER_LEFT); }
  u8g2.setFont(u8g2_font_7x13B_tf);
  uiCenterStr(48, "Time is up!");
  u8g2.setFont(u8g2_font_4x6_tf);
  uiCenterStr(60, "press any button");
  u8g2.setDrawColor(1);
  u8g2.sendBuffer();
}

void appTimerRun() {
  if (ringing) {
    for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B})
      if (keyPressed(p) && millis() - ringT > 400) {
        ringing = false; audioStop(); setLed(0, 0, 0); u8g2.setContrast(displayBrightness);
        keyConsumeAll();
        currentMode = modeBeforeRing;
        return;
      }
    drawRing();
    return;
  }
  if (running) {
    if (keyPressed(BTN_A)) {
      if (paused) { endMs = millis() + pauseLeft; paused = false; sndTimerStart(); }
      else { pauseLeft = leftMs(); paused = true; audioEvent(SND_BACK); }
    }
    bool cancel; float h = uiHold(BTN_B, 700, cancel);
    if (cancel) { running = false; paused = false; audioEvent(SND_TOGGLE_OFF); return; }
    if (keyTapped(BTN_B, 300)) { audioEvent(SND_BACK); navBack(); return; }
    uint32_t l = leftMs();
    static uint32_t lastTick = 0;
    if (l <= 3000 && l > 0 && l / 1000 != lastTick) { lastTick = l / 1000; sndTimerTick(); }
    drawRunning();
    if (h > 0.05f) { u8g2.drawBox(0, 11, (int)(128 * h), 2); u8g2.sendBuffer(); }
    return;
  }
  int vals[3] = {hh, mm, ss}, lim[3] = {23, 59, 59};
  if (keyRepeat(BTN_LEFT)) { field = (field + 2) % 3; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_RIGHT)) { field = (field + 1) % 3; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_UP)) { vals[field] = (vals[field] + 1) % (lim[field] + 1); roll[field] = 1; audioEvent(SND_KEY); }
  if (keyRepeat(BTN_DOWN)) { vals[field] = (vals[field] + lim[field]) % (lim[field] + 1); roll[field] = -1; audioEvent(SND_KEY); }
  hh = vals[0]; mm = vals[1]; ss = vals[2];
  if (keyPressed(BTN_A)) {
    durMs = ((uint32_t)hh * 3600 + mm * 60 + ss) * 1000;
    if (durMs) { endMs = millis() + durMs; running = true; paused = false; sndTimerStart(); }
    else audioEvent(SND_ERROR);
  }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
  drawSetup();
}
