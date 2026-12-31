// Voltix — секундомір з колами
// A — старт/стоп, → — коло, ← — скинути (на зупиненому), ↑/↓ — список кіл, B — назад.
// Секундомір іде у фоні, поки не скинеш.
#include "../voltix.h"

static bool run = false;
static uint32_t startMs = 0, accMs = 0;
static uint32_t laps[30]; static int nLaps = 0;
static UiList lapL;
static float lapFlash = 0;

static uint32_t elapsed() { return accMs + (run ? millis() - startMs : 0); }

static void fmt(uint32_t ms, char* b, size_t n, bool centi = true) {
  uint32_t m = ms / 60000, s = (ms / 1000) % 60, c = (ms / 10) % 100;
  if (m >= 60) snprintf(b, n, "%u:%02u:%02u", m / 60, m % 60, s);
  else if (centi) snprintf(b, n, "%02u:%02u.%02u", m, s, c);
  else snprintf(b, n, "%02u:%02u", m, s);
}

static void lapItem(int i, int y, bool, void*) {
  int li = nLaps - 1 - i;                    // найновіші зверху
  uint32_t lt = laps[li] - (li ? laps[li - 1] : 0);
  uint32_t best = UINT32_MAX, worst = 0;
  for (int k = 0; k < nLaps; k++) { uint32_t d = laps[k] - (k ? laps[k - 1] : 0); best = min(best, d); worst = max(worst, d); }
  char b[16];
  u8g2.setFont(u8g2_font_5x7_tf);
  snprintf(b, sizeof b, "#%d", li + 1); u8g2.drawStr(3, y + 7, b);
  fmt(lt, b, sizeof b); u8g2.drawStr(22, y + 7, b);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (nLaps > 1 && lt == best) u8g2.drawStr(84, y + 7, "best");
  else if (nLaps > 1 && lt == worst) u8g2.drawStr(84, y + 7, "slow");
  fmt(laps[li], b, sizeof b, false); u8g2.drawStr(122 - u8g2.getStrWidth(b), y + 7, b);
}

void appStopwatchRun() {
  if (keyPressed(BTN_A)) {
    if (run) { accMs += millis() - startMs; run = false; sndSwStop(); }
    else { startMs = millis(); run = true; sndSwStart(); }
  }
  if (keyPressed(BTN_RIGHT) && run && nLaps < 30) { laps[nLaps++] = elapsed(); lapFlash = 1; lapL.idx = 0; audioEvent(SND_SHUTTER); }
  if (keyPressed(BTN_LEFT) && !run) { accMs = 0; nLaps = 0; lapL.idx = 0; sndSwReset(); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
  if (nLaps) { lapL.count = nLaps; lapL.top = 39; lapL.rowH = 8; lapL.visible = 3; lapL.wrap = false; uiListInput(lapL); }
  animTo(lapFlash, 0, 0.2f);

  uint32_t e = elapsed(); if (run) mood(85, 118, 10);
  u8g2.clearBuffer();
  // маленький циферблат: стрілка секунд обертається плавно
  int cx = 13, cy = 22;
  u8g2.drawCircle(cx, cy, 10);
  for (int k = 0; k < 12; k++) { float a = k * 0.5236f; u8g2.drawPixel(cx + (int)roundf(cosf(a) * 8), cy + (int)roundf(sinf(a) * 8)); }
  float a = (e % 60000) / 60000.0f * 6.2832f - 1.5708f;
  u8g2.drawLine(cx, cy, cx + (int)roundf(cosf(a) * 8), cy + (int)roundf(sinf(a) * 8));
  u8g2.drawDisc(cx, cy, 1);
  u8g2.drawBox(cx - 1, cy - 13, 3, 2);
  // великий час
  char b[16];
  uint32_t m = e / 60000, s = (e / 1000) % 60, c = (e / 10) % 100;
  if (m >= 60) snprintf(b, sizeof b, "%u:%02u:%02u", m / 60, m % 60, s); else snprintf(b, sizeof b, "%02u:%02u", m, s);
  u8g2.setFont(u8g2_font_logisoso22_tn);
  u8g2.drawStr(28, 33, b);
  int w = u8g2.getStrWidth(b);
  snprintf(b, sizeof b, "%02u", c);
  u8g2.setFont(u8g2_font_7x13B_tf);
  u8g2.drawStr(30 + w, 33, m >= 60 ? "" : b);
  if (!run && e && ((millis() / 500) & 1)) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(100, 9, "PAUSE"); }
  if (lapFlash > 0.1f) u8g2.drawRFrame(26, 6, 101, 31, 4);
  u8g2.drawHLine(0, 37, 128);
  if (nLaps) uiListDraw(lapL, lapItem);
  else {
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(4, 47, run ? "> lap   A stop" : "A start   < reset");
    u8g2.drawStr(4, 56, "B back (keeps running)");
  }
  u8g2.sendBuffer();
}
