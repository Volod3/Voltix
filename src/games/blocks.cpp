// GameOS — гра BLOCKS (на спільному рушії games/engine)
// Поле 10×20 клітин по 3 пікселі. Логіка йде по клітинах, а фігура на екрані доганяє її плавно, тож рух рівний за будь-яких fps.
// ←/→ — рух, A — повернути, ↓ — швидше, ↑ — скинути, B — пауза.
#include "engine.h"
#if HAS_PSRAM

namespace Blocks {
static const int W = 10, H = 20, C = 3, X0 = 49, Y0 = 2, HS_ADDR = 480; static const uint8_t HS_MAGIC = 0xB7;
static const uint16_t SH[7][4] = {{0x0F00, 0x2222, 0x00F0, 0x4444}, {0x8E00, 0x6440, 0x0E20, 0x44C0}, {0x2E00, 0x4460, 0x0E80, 0xC440}, {0x6600, 0x6600, 0x6600, 0x6600},
  {0x6C00, 0x4620, 0x06C0, 0x8C40}, {0x4E00, 0x4640, 0x0E40, 0x4C40}, {0xC600, 0x2640, 0x0C60, 0x4C80}};
static uint8_t g[H][W], bag[14]; static int bagN, id, rot, px, py, lines, level; static float vx, vy, rowOff[H], fallT, lockT, clearT, overT, dasT; static int dasD; static uint32_t score, best; static bool bestOk = false, record, full[H];
enum St : uint8_t { TITLE, PLAY, CLEAR, FILL, OVER } static st = TITLE;

static inline bool cell(int i, int r, int row, int col) { return SH[i][r & 3] >> (15 - row * 4 - col) & 1; }
static bool fits(int r, int x, int y) { for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) if (cell(id, r, a, b)) { int cx = x + b, cy = y + a; if (cx < 0 || cx >= W || cy >= H || (cy >= 0 && g[cy][cx])) return false; } return true; }
static void refill() { while (bagN <= 7) { uint8_t b[7] = {0, 1, 2, 3, 4, 5, 6}; for (int i = 6; i > 0; i--) { int j = random(i + 1); uint8_t t = b[i]; b[i] = b[j]; b[j] = t; } memcpy(bag + bagN, b, 7); bagN += 7; } }      // «мішок»: кожна фігура раз на сім
static void saveBest() { if (score > best) { best = score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } }
static void spawn() {
  refill(); id = bag[0]; memmove(bag, bag + 1, --bagN); rot = 0; px = 3; py = id ? 0 : -1; vx = px; vy = py - 1.5f; fallT = lockT = 0;
  if (!fits(rot, px, py)) { st = FILL; overT = 0; saveBest(); vibroGame(150); audioTone(262, 80); audioTone(196, 100); audioTone(147, 160); }
}
static void start() { memset(g, 0, sizeof g); memset(rowOff, 0, sizeof rowOff); memset(full, 0, sizeof full); bagN = 0; score = 0; lines = level = 0; record = false; gFxClear(); st = PLAY; spawn(); sndSnakeStart(); }
static int ghost() { int y = py; while (fits(rot, px, y + 1)) y++; return y; }
static float stepT() { return max(0.045f, 0.75f * powf(0.83f, level)); }

static void lock() {
  int n = 0; for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) if (cell(id, rot, a, b) && py + a >= 0) g[py + a][px + b] = id + 1;
  for (int y = 0; y < H; y++) { full[y] = true; for (int x = 0; x < W; x++) if (!g[y][x]) full[y] = false; n += full[y]; }
  buzTone(180, 12); if (!n) { spawn(); return; }
  static const int PT[5] = {0, 100, 300, 500, 800}; const int add = PT[n] * (level + 1); score += add; lines += n; char t[12]; snprintf(t, sizeof t, "+%d", add); int y = 0; while (!full[y]) y++; gPop(X0 + 15, Y0 + y * C - 4, t);
  for (int q = 0; q < H; q++) if (full[q]) gBurst(X0 + 15, Y0 + q * C + 1, 9, 70, 0.5f);
  if (lines / 10 > level) { level = lines / 10; gPop(X0 + 15, 30, "Level up"); sndSnakeWin(); } else { audioTone(660, 40); audioTone(880, 40); if (n > 1) audioTone(1100, 50); if (n > 3) audioTone(1320, 90); }
  if (n == 4) { gShake(5); ledFlash(200, 80, 220, 500); } else ledFlash(0, 160, 120, 200); vibroGame(20 + n * 20); st = CLEAR; clearT = 0;
}
static void collapse() {
  int to = H - 1; for (int y = H - 1; y >= 0; y--) if (!full[y]) { if (to != y) memcpy(g[to], g[y], W); rowOff[to] = to != y ? (to - y) * C : 0; to--; }
  while (to >= 0) { memset(g[to], 0, W); rowOff[to--] = 0; } memset(full, 0, sizeof full); st = PLAY; spawn();
}
static bool shift(int d) { if (!fits(rot, px + d, py)) return false; px += d; lockT = 0; buzTone(420, 4); return true; }
static void turn() {
  static const int8_t K[7][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {-2, 0}, {2, 0}, {0, 1}};      // біля стіни фігура трохи відсувається
  for (auto& k : K) if (fits(rot + 1, px + k[0], py + k[1])) { rot = (rot + 1) & 3; px += k[0]; py += k[1]; lockT = 0; buzTone(620, 6); return; }
}

static void block(int x, int y, int i, int r, bool solid) {
  for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) if (cell(i, r, a, b)) { const int X = x + b * C, Y = y + a * C; if (Y < Y0 - 2) continue; if (solid) u8g2.drawBox(X, Y, C, C); else u8g2.drawPixel(X + 1, Y + 1); }
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); char b[16];
  u8g2.drawVLine(X0 - 2, 0, 64); u8g2.drawVLine(X0 + W * C + 1, 0, 64); u8g2.drawHLine(X0 - 2, 63, W * C + 4);
  for (int y = 0; y < H; y++) {
    if (rowOff[y] > 0) rowOff[y] = max(0.0f, rowOff[y] - dt * 70); const int Y = Y0 + y * C - (int)roundf(rowOff[y]); const float gone = full[y] ? min(1.0f, clearT / 0.26f) : 0;
    for (int x = 0; x < W; x++) if (g[y][x]) {
      if (full[y] && fabsf(x - 4.5f) < gone * 5.5f) continue;                                  // повний ряд тане від середини до країв
      if (st == FILL && H - y < overT * 32) { if ((x + y) & 1) u8g2.drawBox(X0 + x * C, Y, 2, 2); continue; }
      const int X = X0 + x * C; u8g2.drawBox(X, Y, 2, 2); if (x < W - 1 && g[y][x + 1] == g[y][x]) u8g2.drawVLine(X + 2, Y, 2); if (y < H - 1 && g[y + 1][x] == g[y][x] && rowOff[y] <= 0) u8g2.drawHLine(X, Y + 2, 2);
    }
  }
  if (st == PLAY) { const int gy = ghost(); if (gy > py) block(X0 + px * C, Y0 + gy * C, id, rot, false); block(X0 + (int)roundf(vx * C), Y0 + (int)roundf(vy * C), id, rot, true); }
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 7, "score"); u8g2.drawStr(2, 27, "level"); u8g2.drawStr(25, 27, "lines"); u8g2.drawStr(2, 47, "best");
  static float sh = 0; if (score < sh) sh = 0; sh += (score - sh) * min(1.0f, dt * 8); if (score - sh < 1) sh = score;
  u8g2.setFont(u8g2_font_6x10_tf); snprintf(b, sizeof b, "%u", (unsigned)sh); u8g2.drawStr(2, 17, b); snprintf(b, sizeof b, "%d", level + 1); u8g2.drawStr(2, 37, b); snprintf(b, sizeof b, "%d", lines); u8g2.drawStr(25, 37, b); snprintf(b, sizeof b, "%u", (unsigned)max(best, score)); u8g2.drawStr(2, 57, b);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(98, 7, "next");
  static uint32_t seen = 0; static float slide = 0; const uint32_t key = bag[0] * 64 + bag[1] * 8 + bag[2]; if (key != seen) { seen = key; slide = 1; } slide = max(0.0f, slide - dt * 6);      // черга під'їжджає знизу
  u8g2.setClipWindow(84, 10, 128, 64); for (int k = 0; k < 3; k++) { const int n = bag[k]; block(99 + (n == 0 || n == 3 ? -1 : 0), 13 + k * 16 + (int)(slide * 16) + (n ? 0 : -2), n, 0, true); } u8g2.setMaxClipWindow(); u8g2.drawRFrame(93, 9, 24, 13, 3);
  gFxDraw(dt);
}
static void titleBack(float t, float) {                                 // обабіч назви падають фігури: чотири доріжки, по дві в кожній
  static const uint8_t LANE[4] = {1, 13, 104, 116}; u8g2.setClipWindow(0, 0, 128, 54);
  for (int k = 0; k < 8; k++) { const int l = k & 3; const float y = fmodf(t * (15 + l * 4) + l * 19 + (k >> 2) * 36, 72) - 14; for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) if (cell(k % 7, (int)(t * 0.7f + k), a, b)) u8g2.drawBox(LANE[l] + b * 3, (int)y + a * 3, 2, 2); }
  u8g2.setMaxClipWindow();
}

void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); bestOk = true; } const float dt = gDt();
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) start(); else if (a == G_EXIT) { saveBest(); st = TITLE; currentMode = MODE_GAMES; } return; }
  if (st == TITLE) { GAct a = gTitle("BLOCKS", "A turn   ^ drop   B pause", best, titleBack); if (a == G_EXIT) currentMode = MODE_GAMES; else if (a == G_PLAY) { keyConsumeAll(); start(); } return; }
  if (st == OVER) { GAct a = gOver("GAME OVER", score, best, record); if (a == G_RESTART) start(); else if (a == G_EXIT) { st = TITLE; keyConsumeAll(); } ledFlashUpdate(); return; }
  if (keyPressed(BTN_B) && st == PLAY) { draw(0); gPauseOpen(); return; }
  if (st == CLEAR) { if ((clearT += dt) > 0.3f) collapse(); }
  else if (st == FILL) { if ((overT += dt) > 1.1f) { draw(dt); st = OVER; if (record) sndSnakeWin(); } }
  else {
    const int d = keyDown(BTN_LEFT) ? -1 : keyDown(BTN_RIGHT) ? 1 : 0; if (keyPressed(BTN_LEFT)) shift(-1); if (keyPressed(BTN_RIGHT)) shift(1);
    if (d != dasD) { dasD = d; dasT = 0; } else if (d && (dasT += uiDt()) > 0.17f) { dasT -= 0.045f; shift(d); }
    if (keyPressed(BTN_A)) turn();
    if (keyPressed(BTN_UP)) { const int y = ghost(); score += (y - py) * 2; for (int k = 0; k < 6; k++) gSpark(X0 + px * C + 2 + k * 2, Y0 + y * C + 8, random(-20, 20), -random(10, 40), 0.3f); py = y; vy = y; gShake(2); vibroGame(15); lock(); }
    else {
      fallT += dt * (keyDown(BTN_DOWN) ? max(1.0f, stepT() / 0.045f) : 1); while (st == PLAY && fallT >= stepT()) { fallT -= stepT(); if (!fits(rot, px, py + 1)) { fallT = 0; break; } py++; if (keyDown(BTN_DOWN)) score++; }
      if (!fits(rot, px, py + 1)) { if ((lockT += dt) > (keyDown(BTN_DOWN) ? 0.12f : 0.45f)) lock(); } else lockT = 0;
    }
    vx += (px - vx) * min(1.0f, uiDt() * 28); vy += (py - vy) * min(1.0f, uiDt() * 24);
  }
  if (st == TITLE) return; draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Blocks
void gameBlocksReset() { Blocks::st = Blocks::TITLE; }
void gameBlocksRun() { Blocks::run(); }
#endif
