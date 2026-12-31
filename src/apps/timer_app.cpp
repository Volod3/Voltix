// Voltix — таймер
// Налаштування: ←/→ — поле (год/хв/с), ↑/↓ — значення, A — старт.
// Відлік: A — пауза/продовжити, утримати B — скасувати, B — у меню (таймер іде далі).
// Коли час вийшов — сигнал лягає поверх будь-чого: заставки, вікна, гри. Гра на цей час завмирає, потім усе вертається, як було.
// Вимкнули приставку з таймером — вона прокинеться сама й подзвонить.
#include <memory>
#include "../voltix.h"
#include "../system/link.h"
#include "../system/mp.h"
#if !defined(GAMEOS_EMU)
#include <esp_sleep.h>
#include <sys/time.h>
#endif

static int hh = 0, mm = 5, ss = 0, field = 1;
static float fieldX = 1, fieldV = 0;
static float roll[3] = {0, 0, 0};          // прокрутка цифр (±1 → 0)
static bool running = false, paused = false, ringing = false;
static uint32_t durMs = 0, endMs = 0, pauseLeft = 0, ringT = 0;
static const uint32_t RING_MS = 90000, RING_MAX = 600000;      // скільки дзвонити; далі тихо чекати на людину

static uint32_t leftMs() {
  if (!running) return 0;
  if (paused) return pauseLeft;
  int32_t l = (int32_t)(endMs - millis());
  return l > 0 ? l : 0;
}

bool timerRunning() { return running; }
bool timerText(char* o, size_t n) {                       // скільки лишилось — для заставки
  if (!running) return false; const uint32_t s = (leftMs() + 999) / 1000; if (s >= 3600) snprintf(o, n, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60); else snprintf(o, n, "%u:%02u", s / 60, s % 60); return true;
}
// Годинник чипа йде й уві сні: пам'ятаємо, о котрій дзвонити
#if !defined(GAMEOS_EMU)
static RTC_DATA_ATTR int64_t wakeUs = 0; static int64_t clockUs() { timeval t; gettimeofday(&t, nullptr); return t.tv_sec * 1000000LL + t.tv_usec; }
uint32_t timerSleep() { wakeUs = running && !paused ? clockUs() + leftMs() * 1000LL : 0; return wakeUs ? max<uint32_t>(1, leftMs() / 1000 - min<uint32_t>(6, leftMs() / 1000)) : 0; }      // прокидаємось трохи раніше: запуск теж триває
void timerBoot() { const int64_t left = wakeUs ? wakeUs - clockUs() : 0; if (wakeUs && left > -600000000LL && left < 90000000000LL) { running = true; durMs = max<int64_t>(left / 1000, 1); endMs = millis() + max<int64_t>(left / 1000, 0); } wakeUs = 0; }
#else
uint32_t timerSleep() { return 0; }
void timerBoot() {}
#endif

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
  if (paused) mood(30, 42, 14); else { const uint8_t h = durMs ? (uint64_t)leftMs() * 85 / durMs : 0; mood(h, h, 10); }      // зелений → жовтий → червоний, і цокає щосекунди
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

void timerStart(uint32_t ms) { durMs = ms; endMs = millis() + ms; running = true; paused = false; sndTimerStart(); }
static void drawRing(uint32_t e, bool loud) {
  const bool flash = loud && ((e / 180) & 1);
  u8g2.setContrast(loud ? flash ? 255 : 40 : 8); lightsCut(); if (loud) setLed(flash ? 255 : 30, 0, 0); else setLed((e / 1000) % 5 ? 0 : 60, 0, 0);
  static uint32_t rang = 0; if (loud && (e < 30 || e - rang > 1600)) { rang = e; sndTimerAlarm(); }
  const float in = easeOutBack(min(1.0f, e / 320.0f)); const int dy = (int)roundf((1 - in) * -44);      // дзвіночок падає згори
  u8g2.clearBuffer(); u8g2.setFontMode(1);
  if (flash) { u8g2.drawBox(0, 0, 128, 64); u8g2.setDrawColor(0); }
  const float a = loud ? sinf(e / 70.0f) * .4f : 0; const int cx = 64 + (int)roundf(sinf(a) * 4), cy = 17 + dy;
  u8g2.setClipWindow(0, 0, 128, 64);
  if (cy > 14) u8g2.drawDisc(64, cy - 13, 1);
  if (cy > 11) u8g2.drawCircle(cx, cy - 4, 7, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  u8g2.drawLine(cx - 7, cy - 4, cx - 9, cy + 9); u8g2.drawLine(cx + 7, cy - 4, cx + 9, cy + 9); u8g2.drawLine(cx - 6, cy - 4, cx - 8, cy + 9); u8g2.drawLine(cx + 6, cy - 4, cx + 8, cy + 9);
  if (cy > -10) { u8g2.drawHLine(cx - 11, cy + 10, 23); u8g2.drawDisc(cx + (int)roundf(sinf(a) * 6), cy + 13, 2); }
  if (loud) for (int k = 0; k < 3; k++) { const int r = 15 + ((e / 22 + k * 9) % 27); for (int d = -4; d <= 4; d++) { const float an = d * .13f; const int x = (int)(r * cosf(an)), y = cy + (int)(r * sinf(an)); if (y >= 0) { u8g2.drawPixel(64 + x, y); u8g2.drawPixel(64 - x, y); } } }      // хвилі звуку
  u8g2.setMaxClipWindow();
  u8g2.setFont(u8g2_font_7x13B_tf); uiCenterStr(46, "Time is up!");
  char b[32]; const uint32_t s = e / 1000; u8g2.setFont(u8g2_font_4x6_tf); if (s >= 5) { snprintf(b, sizeof b, "%u:%02u ago", (unsigned)(s / 60), (unsigned)(s % 60)); uiCenterStr(54, b); }
  u8g2.drawStr(2, 63, "A: stop"); u8g2.drawStr(126 - u8g2.getStrWidth(">: 1 min more"), 63, ">: 1 min more");
  u8g2.setDrawColor(1); u8g2.sendBuffer();
}
// Гра стояла, доки дзвонило: дати взяти приставку в руки
static void countBack(const uint8_t* keep) {
  for (uint32_t t0 = millis(), e; (e = millis() - t0) < 1500;) {
    uiFrameBegin(); systemLoop(); memcpy(u8g2.getBufferPtr(), keep, 1024); const float k = (e % 500) / 500.0f; const int r = 15 - (int)(k * 4); char c[2] = {(char)('3' - e / 500), 0};
    u8g2.setDrawColor(0); u8g2.drawDisc(64, 32, r + 2); u8g2.setDrawColor(1); u8g2.drawCircle(64, 32, r); u8g2.setFontMode(1); u8g2.setFont(u8g2_font_logisoso16_tn); u8g2.drawStr(64 - u8g2.getStrWidth(c) / 2, 40, c); u8g2.sendBuffer(); frameLimiter();
  }
}
static void ring() {
  running = false; if (mpLinked()) { audioEvent(SND_NOTIFY); uiNotify("Time is up!", ICON_TIMER, 0xFF2000, nullptr, 5000); sndTimerAlarm(); return; }      // матч із другом не обриваємо
  ringing = true; ringT = millis(); { extern void arduboyHold(); arduboyHold(); } std::unique_ptr<uint8_t[]> keep(new (std::nothrow) uint8_t[1024]); if (keep) memcpy(keep.get(), u8g2.getBufferPtr(), 1024);
  const bool dark = ssOn(); audioHold(0); keyConsumeAll(); bool more = false;
  for (uint32_t e = 0; ringing; e = millis() - ringT) {
    uiFrameBegin(); systemLoop();
    if (e > 600) { if (keyPressed(BTN_RIGHT)) { more = true; ringing = false; } for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_A, BTN_B}) if (keyPressed(p)) ringing = false; }      // грали й тиснули — сигнал не зникне від випадкового натискання
    if (e > RING_MAX) ringing = false; else if (ringing) drawRing(e, e < RING_MS); frameLimiter();
  }
  audioStop(); setLed(0, 0, 0); u8g2.setContrast(displayBrightness); keyConsumeAll(); if (more) { timerStart(60000); uiToast("One more minute", ICON_TIMER, 1200); }
  if (keep) { memcpy(u8g2.getBufferPtr(), keep.get(), 1024); if (modeIsGame() && currentMode != MODE_ARDUBOY) countBack(keep.get()); else if (!dark) u8g2.startTransition(0, 260); }
  if (millis() - ringT < RING_MAX) sysWake();
  { extern uint32_t displayWaitUs; displayWaitUs += (millis() - ringT) * 1000; }      // вікно сигналу — не один довгий кадр
}
// Кличе systemLoop(): таймер спливає і з вікон, що чекають на відповідь
void timerService() { if (running && !paused && !ringing && !leftMs()) ring(); }

void appTimerRun() {
  if (running) {
    if (keyPressed(BTN_A)) {
      if (paused) { endMs = millis() + pauseLeft; paused = false; sndTimerStart(); }
      else { pauseLeft = leftMs(); paused = true; audioEvent(SND_BACK); }
    }
    bool cancel; float h = uiHold(BTN_B, 700, cancel);
    if (h > 0.2f) uiHoldShow(h, "Hold B: Stop");
    if (cancel) { running = false; paused = false; audioEvent(SND_TOGGLE_OFF); return; }
    if (keyTapped(BTN_B, 300)) { audioEvent(SND_BACK); navBack(); return; }
    uint32_t l = leftMs();
    static uint32_t lastTick = 0;
    if (l <= 3000 && l > 0 && l / 1000 != lastTick) { lastTick = l / 1000; sndTimerTick(); }
    drawRunning();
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
    if (durMs) timerStart(durMs);
    else audioEvent(SND_ERROR);
  }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
  drawSetup();
}
