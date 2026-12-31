// Voltix — мишка на екрані (опис — pointer.h)
#include "../voltix.h"
#include "pointer.h"
static float px = 64, py = 32, ax = 0, ay = 0, pushY = 0, wakeX = 0, wakeY = 0; static uint32_t moveT = 0, usedT = 0, physT = 0, endT = 0;
static bool touch = false, clicked = false; static int wheel = 0; static uint8_t mbtn = 0, leftKey = 0xFF;
static struct Zone { int16_t x, y, w, h; uint8_t pin; } zs[14]; static uint8_t nz = 0;
static uint8_t q[6], qn = 0; static uint32_t qT = 0;             // стрілки, що чекають черги: між ними має бути відпускання, інакше це одне натискання

static bool known() { return usedT && millis() - usedT < 250; }  // екран розуміє вказівник
static bool shown() { return moveT && millis() - moveT < 2500; }
static void arrow(uint8_t pin) { if (qn < sizeof q) q[qn++] = pin; }

void ptrPhysical() { physT = uiStamp(); moveT = 0; ax = ay = pushY = wakeX = wakeY = 0; qn = 0; }
void ptrRelease() { mbtn = 0; leftKey = 0xFF; qn = 0; moveT = 0; ax = ay = 0; }

void ptrReport(uint8_t b, int dx, int dy, int w) {
  const uint32_t now = millis();
  if ((dx || dy) && !(physT && now - physT < 600)) {
    static const float SPEED[5] = {.045f, .075f, .12f, .19f, .30f}; const float v = sqrtf((float)dx * dx + (float)dy * dy), g = SPEED[constrain((vs.mouseSpd ? vs.mouseSpd : 3) - 1, 0, 4)] * min(2.2f, .7f + v * .03f), mx = dx * g, my = dy * g;      // повільно — точно, швидко — далеко
    if (!shown()) { if (now - endT > 400) wakeX = wakeY = 0; endT = now; wakeX += mx; wakeY += my; }                                     // мишка просто лежить на столі й тремтить — це не рух
    if (shown() || fabsf(wakeX) + fabsf(wakeY) > 1.6f) {
      const int ox = (int)px, oy = (int)py; const float ny = py + my; px = constrain(px + mx, 0.0f, 127.0f); py = constrain(ny, 0.0f, 63.0f); pushY += ny - py; if (py > 0 && py < 63) pushY = 0;      // тисне в край — список гортається далі
      if ((int)px != ox || (int)py != oy) touch = true; moveT = uiStamp(); wakeX = wakeY = 0; sysWake(); if (!known()) { ax += mx; ay += my; }
    }
  }
  if (w) { wheel += w; sysWake(); if (!known()) arrow(w > 0 ? BTN_UP : BTN_DOWN); }
  const uint8_t ch = b ^ mbtn; mbtn = b; if (!ch) return; sysWake();
  if (ch & 1) {
    if (b & 1) {
      leftKey = BTN_A; if (known() && shown()) { leftKey = 0xFF; for (int i = nz - 1; i >= 0; i--) if (px >= zs[i].x && px < zs[i].x + zs[i].w && py >= zs[i].y && py < zs[i].y + zs[i].h) { leftKey = zs[i].pin; break; } touch = clicked = true; moveT = uiStamp(); }
      if (leftKey != 0xFF) keyRemote(leftKey, true);
    } else if (leftKey != 0xFF) { keyRemote(leftKey, false); leftKey = 0xFF; }
  }
  if (ch & 0x0A) keyRemote(BTN_B, b & 0x0A);                       // права або бокова «назад»
}
void ptrBegin() { touch = clicked = false; wheel = 0; }
void ptrEnd() {
  static uint32_t t = 0; const uint32_t now = millis(); const float dt = min(.1f, (now - t) / 1000.0f); t = now;
  const bool game = modeIsGame(); const float step = game ? 7 : 15;
  if (known()) ax = ay = 0;
  else if (fabsf(ax) > step || fabsf(ay) > step) {               // переважний напрямок; залишок гаситься, щоб діагональ не сипала зайвого
    const bool h = fabsf(ax) >= fabsf(ay); const uint8_t pin = h ? ax > 0 ? BTN_RIGHT : BTN_LEFT : ay > 0 ? BTN_DOWN : BTN_UP; if (game) keyRemote(pin, true, 90); else arrow(pin); if (h) { ax = 0; ay *= .3f; } else { ay = 0; ax *= .3f; }
  } else { const float k = max(0.0f, 1 - dt * 3); ax *= k; ay *= k; }
  if (qn && now - qT > 90) { keyRemote(q[0], true, 45); qT = now; memmove(q, q + 1, --qn); }
  if (nz) usedT = uiStamp(); nz = 0;
}
int ptrWheel() { usedT = uiStamp(); const int w = wheel; wheel = 0; return w; }
void ptrZone(int x, int y, int w, int h, uint8_t pin) { if (nz < sizeof zs / sizeof *zs) zs[nz++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, pin}; }
bool ptrTouch(int x, int y, int w, int h) { return touch && shown() && px >= x && px < x + w && py >= y && py < y + h; }
bool ptrOver(int x, int y, int w, int h) { ptrZone(x, y, w, h, BTN_A); return ptrTouch(x, y, w, h); }
bool ptrList(UiList& l, int x0) {
  if (x0) ptrZone(0, 0, x0, 64, BTN_B); else if (l.top >= 9) ptrZone(0, 0, 128, l.top - 1, BTN_B);      // повз меню або по заголовку — назад
  const int rows = min(l.visible, l.count); ptrZone(x0, l.top, l.w - x0, rows * l.rowH, BTN_A); if (l.count <= 0) return false;
  const int was = l.idx, w = wheel; wheel = 0;
  if (w) l.idx = constrain(l.idx - w, 0, l.count - 1);
  else if (fabsf(pushY) > 6) { l.idx = constrain(l.idx + (pushY > 0 ? 1 : -1), 0, l.count - 1); pushY = 0; }
  else if (touch && shown() && px >= x0 && px < l.w && py >= l.top && py < l.top + rows * l.rowH && (clicked || fabsf(l.scroll - roundf(l.scroll)) < .1f)) l.idx = constrain((int)floorf(l.scroll + (py - l.top) / l.rowH), 0, l.count - 1);
  return l.idx != was;
}
// Біла стрілка з чорним краєм: видно і на чорному, і на вибраному рядку
void ptrDraw() {
  if (!shown() || !known() || modeIsGame()) return; static const uint8_t C[8] = {0x01, 0x03, 0x07, 0x0f, 0x1f, 0x3f, 0x0f, 0x19};
  auto in = [&](int c, int r) { return c >= 0 && c < 6 && r >= 0 && r < 8 && (C[r] >> c & 1); };
  for (int r = -1; r < 9; r++) for (int c = -1; c < 7; c++) { const int x = (int)px + c, y = (int)py + r; if (x < 0 || y < 0 || x > 127 || y > 63) continue; const bool on = in(c, r); if (!on && !in(c - 1, r) && !in(c + 1, r) && !in(c, r - 1) && !in(c, r + 1)) continue; u8g2.setDrawColor(on); u8g2.drawPixel(x, y); }
  u8g2.setDrawColor(1);
}
