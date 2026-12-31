// GameOS — гра 2048 (на спільному рушії games/engine)
// Стрілки зсувають усі плитки, однакові зливаються. Плитки справді їдуть, злиті підстрибують, нова виростає. A — крок назад, B — пауза.
#include "engine.h"
#if HAS_PSRAM

namespace G2048 {
static const int X0 = 44, TW = 20, TH = 15, HS_ADDR = 485; static const uint8_t HS_MAGIC = 0xC8;
struct Grid { uint8_t v[4][4]; uint32_t score; }; struct Mv { uint8_t v; float x, y, tx, ty; };
static Grid cur, was; static Mv mv[16]; static int nMv = 0; static float slideT, popT, overT; static uint8_t popped[4][4]; static bool canUndo, won, record, bestOk = false; static uint32_t best; static int queued = -1; static float lean = 0; static int leanD = 0;
enum St : uint8_t { TITLE, PLAY, SLIDE, OVER } static st = TITLE;

static void saveBest() { if (cur.score > best) { best = cur.score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } }
static void add() { int n = 0, r = -1; for (int i = 0; i < 16; i++) if (!cur.v[i / 4][i % 4] && random(++n) == 0) r = i; if (r >= 0) { cur.v[r / 4][r % 4] = random(10) ? 1 : 2; popped[r / 4][r % 4] = 2; } }
static void start() { memset(&cur, 0, sizeof cur); memset(popped, 0, sizeof popped); canUndo = won = record = false; queued = -1; popT = 0; gFxClear(); add(); add(); st = PLAY; sndSnakeStart(); }
static bool stuck() { for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { uint8_t v = cur.v[y][x]; if (!v || (x < 3 && cur.v[y][x + 1] == v) || (y < 3 && cur.v[y + 1][x] == v)) return false; } return true; }

static void move(int d) {                                               // 0 вгору, 1 вправо, 2 вниз, 3 вліво
  Grid old = cur; memset(popped, 0, sizeof popped); nMv = 0; bool any = false; int top = 0; uint32_t got = 0;
  for (int l = 0; l < 4; l++) {
    int to = 0; bool fused = false; auto at = [&](int k, int& x, int& y) { const int q = d == 1 || d == 2 ? 3 - k : k; if (d & 1) { x = q; y = l; } else { x = l; y = q; } };
    uint8_t line[4] = {0, 0, 0, 0};
    for (int k = 0; k < 4; k++) {
      int x, y; at(k, x, y); const uint8_t v = old.v[y][x]; if (!v) continue; int dst; if (to && line[to - 1] == v && !fused) { dst = to - 1; line[dst]++; fused = true; got += 1u << line[dst]; top = max(top, (int)line[dst]); } else { dst = to++; line[dst] = v; fused = false; }
      int tx, ty; at(dst, tx, ty); any |= tx != x || ty != y; mv[nMv++] = {v, (float)x, (float)y, (float)tx, (float)ty}; if (fused) popped[ty][tx] = 1;
    }
    for (int k = 0; k < 4; k++) { int x, y; at(k, x, y); cur.v[y][x] = line[k]; }
  }
  if (!any) { cur = old; lean = 1; leanD = d; buzTone(150, 15); return; }                       // нікуди: поле лише хитнеться
  was = old; canUndo = true; cur.score += got; slideT = 0; st = SLIDE; buzTone(330, 6);
  if (top) { audioTone(300 + top * 90, 35); if (top > 5) audioTone(400 + top * 110, 45); vibroGame(8 + top * 3); if (top >= 7) gShake(top - 5); }
}
static void landed() {
  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) if (popped[y][x] == 1) { const int v = cur.v[y][x], X = X0 + x * 21 + 10, Y = y * 16 + 7; if (v > 4) gBurst(X, Y, 3 + v, 30 + v * 4, 0.4f); if (v > 5) { char b[10]; snprintf(b, sizeof b, "+%d", 1 << v); gPop(X, Y - 6, b); } if (v == 11 && !won) { won = true; uiToast("2048! You did it", ICON_STAR, 2600); sndSnakeWin(); ledFlash(220, 180, 0, 1200); } }
  add(); popT = 0; st = PLAY; if (stuck()) { saveBest(); overT = 0.001f; }
}

static void tile(float fx, float fy, int v, float k) {                  // k — розмір: 1 звичайний
  const int w = max(2, (int)roundf(TW * k)), h = max(2, (int)roundf(TH * k)), cx = (int)roundf(X0 + fx * 21) + TW / 2, cy = (int)roundf(fy * 16) + TH / 2, x = cx - w / 2, y = max(0, cy - h / 2); const bool inv = v > 3; if (w < 7 || h < 7) { u8g2.drawBox(x, y, w, h); return; }
  u8g2.setDrawColor(0); u8g2.drawRBox(x, y, w, h, 3); u8g2.setDrawColor(1); if (inv) u8g2.drawRBox(x, y, w, h, 3); else u8g2.drawRFrame(x, y, w, h, 3);
  if (v > 7) { u8g2.setDrawColor(0); u8g2.drawRFrame(x + 1, y + 1, w - 2, h - 2, 2); u8g2.setDrawColor(1); }                              // 256 і більше — з подвійним краєм
  char b[8]; snprintf(b, sizeof b, "%d", 1 << v); const int n = strlen(b); u8g2.setFont(n < 3 && v < 8 ? u8g2_font_7x13B_tf : n < 4 && v < 8 ? u8g2_font_6x10_tf : n < 4 ? u8g2_font_5x7_tf : u8g2_font_4x6_tf); const int asc = n < 3 ? 9 : n < 4 && v < 8 ? 7 : n < 4 ? 6 : 5;
  if (w >= u8g2.getStrWidth(b) && k > 0.7f) { u8g2.setDrawColor(!inv); u8g2.drawStr(cx - (u8g2.getStrWidth(b) - 1) / 2, cy + (asc + 1) / 2, b); u8g2.setDrawColor(1); }
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); char b[12]; lean = max(0.0f, lean - dt * 6); static const int8_t LX[4] = {0, 1, 0, -1}, LY[4] = {-1, 0, 1, 0}; const float s = sinf(lean * 3.14159f) * 0.09f, ox = LX[leanD] * s, oy = max(0.0f, LY[leanD] * s);
  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) u8g2.drawPixel(X0 + x * 21 + 10, y * 16 + 7);
  if (st == SLIDE) { const float k = easeOutCubic(min(1.0f, slideT / 0.12f)); for (int i = 0; i < nMv; i++) tile(mv[i].x + (mv[i].tx - mv[i].x) * k, mv[i].y + (mv[i].ty - mv[i].y) * k, mv[i].v, 1); }
  else for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) if (cur.v[y][x]) { const float p = min(1.0f, popT / 0.16f), k = popped[y][x] == 1 ? 1 + sinf(p * 3.14159f) * 0.18f : popped[y][x] == 2 ? max(0.1f, easeOutBack(p)) : 1; tile(x + ox, y + oy, cur.v[y][x], min(1.2f, k)); }
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(1, 7, "score"); u8g2.drawStr(1, 27, "best"); if (canUndo && st == PLAY) { u8g2.drawStr(1, 47, "A: undo"); }
  static float sh = 0; if (cur.score < sh) sh = cur.score; sh += (cur.score - sh) * min(1.0f, dt * 9); if (cur.score - sh < 1) sh = cur.score;
  u8g2.setFont(u8g2_font_6x10_tf); snprintf(b, sizeof b, "%u", (unsigned)sh); u8g2.drawStr(1, 17, b); snprintf(b, sizeof b, "%u", (unsigned)max(best, cur.score)); u8g2.drawStr(1, 37, b); gFxDraw(dt);
}
static void titleBack(float t, float) {                                 // плитки спливають лише там, де немає назви, кнопки й підказки
  static const float P[10][2] = {{-2, 0}, {3, 1}, {-1.1f, 1.42f}, {2.1f, 0}, {-2, 2}, {3, 2}, {-1.1f, 0}, {2.1f, 1.42f}, {-2, 1}, {3, 0}};
  for (int k = 0; k < 5; k++) { const float c = t * 0.5f + k * 0.37f, p = fmodf(c, 1.6f); const int n = (int)(c / 1.6f), at = k * 2 + (n & 1); if (p < 1.4f) tile(P[at][0], P[at][1], 1 + (k * 3 + n) % 10, max(0.1f, p < 1.2f ? easeOutBack(min(1.0f, p * 3)) : (1.4f - p) * 5)); }
}

void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); bestOk = true; } const float dt = min(uiDt(), 0.05f);
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) start(); else if (a == G_EXIT) { saveBest(); st = TITLE; currentMode = MODE_GAMES; } return; }
  if (st == TITLE) { GAct a = gTitle("2048", "arrows: slide   A: undo", best, titleBack); if (a == G_EXIT) currentMode = MODE_GAMES; else if (a == G_PLAY) { keyConsumeAll(); start(); } return; }
  if (st == OVER) { GAct a = gOver("NO MOVES", cur.score, best, record); if (a == G_RESTART) start(); else if (a == G_EXIT) { st = TITLE; keyConsumeAll(); } ledFlashUpdate(); return; }
  if (overT > 0) { popT += dt; if ((overT += dt) > 1.2f) { draw(dt); overT = 0; st = OVER; if (record) sndSnakeWin(); return; } }
  else {
    if (keyPressed(BTN_B)) { draw(0); gPauseOpen(); return; }
    static const uint8_t K[4] = {BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT}; for (int d = 0; d < 4; d++) if (keyPressed(K[d])) queued = d;
    if (st == SLIDE) { if ((slideT += dt) > 0.12f) landed(); } else popT += dt;
    if (st == PLAY && overT <= 0 && popT > 0.03f) { if (queued >= 0) { const int d = queued; queued = -1; move(d); } else if (keyPressed(BTN_A) && canUndo) { cur = was; canUndo = false; memset(popped, 0, sizeof popped); audioEvent(SND_BACK); u8g2.startTransition(0, 180); } }
  }
  draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace G2048
void game2048Reset() { G2048::st = G2048::TITLE; G2048::overT = 0; }
void game2048Run() { G2048::run(); }
#endif
