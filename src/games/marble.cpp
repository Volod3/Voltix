// GameOS — гра MARBLE: лабіринт із кулькою, який нахиляють руками (є в меню, лише коли під'єднано гіроскоп)
// ──────────────────────────────────────────────────────────────────────────────
// Дошка справді нахиляється в перспективі, кулька котиться за законами фізики: розганяється, стукається об борти, падає в дірки.
// Дірки ніколи не лежать на найкоротшому шляху, тож пройти можна завжди; зірочки — в найдальших кутках. A — «зараз рівно», B — пауза.
#include "engine.h"
#include "../system/expmod.h"
#include "g3d.h"
#if HAS_PSRAM

namespace Marble {
using namespace g3d;
static const int W = 11, H = 6, NHOLE = 14, NSTAR = 4, HS_ADDR = 500; static const uint8_t HS_MAGIC = 0xB5; static const float R = 0.27f, HOLE = 0.36f, WH = 0.5f, CAM = 15, F = 134, TH = 0.07f;
static uint8_t rw[H][W], bw[H][W], pathTo[H][W]; static struct { float x, y; } hole[NHOLE], star[NSTAR]; static bool got[NSTAR]; static int nh, ns, level, lives; static float bx, by, vx, vy, tx, ty, sinkT, winT, timeL, rollX, rollY, knock, fx, fy; static uint32_t score, best; static bool bestOk = false, record, live = false;
enum St : uint8_t { TITLE, INTRO, PLAY, SINK, WIN, OVER } static st = TITLE; static float t0;
static float csx, csy, snx, sny;                              // нахил дошки

static bool open(int x, int y, int k) { return k == 0 ? x < W - 1 && !rw[y][x] : k == 1 ? x > 0 && !rw[y][x - 1] : k == 2 ? y < H - 1 && !bw[y][x] : y > 0 && !bw[y - 1][x]; }
static const int8_t DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
static int flood(int sx, int sy, uint8_t d[H][W], int& ex, int& ey) {      // відстані від клітини; найдальша — в ex, ey
  static uint8_t q[H * W][2]; memset(d, 255, H * W); int h = 0, t = 0; d[sy][sx] = 0; q[t][0] = sx; q[t++][1] = sy; while (h < t) { const int x = q[h][0], y = q[h++][1]; ex = x; ey = y; for (int k = 0; k < 4; k++) if (open(x, y, k)) { const int a = x + DX[k], b = y + DY[k]; if (d[b][a] == 255) { d[b][a] = d[y][x] + 1; q[t][0] = a; q[t++][1] = b; } } } return d[ey][ex];
}
static void build() {
  memset(rw, 1, sizeof rw); memset(bw, 1, sizeof bw); static uint8_t seen[H][W], stk[H * W][2]; memset(seen, 0, sizeof seen); int n = 0, x = random(W), y = random(H); seen[y][x] = 1; stk[n][0] = x; stk[n++][1] = y;
  while (n) { x = stk[n - 1][0]; y = stk[n - 1][1]; int c[4], m = 0; for (int k = 0; k < 4; k++) { const int a = x + DX[k], b = y + DY[k]; if (a >= 0 && b >= 0 && a < W && b < H && !seen[b][a]) c[m++] = k; } if (!m) { n--; continue; } const int k = c[random(m)], a = x + DX[k], b = y + DY[k]; if (k == 0) rw[y][x] = 0; else if (k == 1) rw[y][a] = 0; else if (k == 2) bw[y][x] = 0; else bw[b][x] = 0; seen[b][a] = 1; stk[n][0] = a; stk[n++][1] = b; }
  for (int i = 0; i < max(6, 22 - level * 2); i++) if (random(2)) rw[random(H)][random(W - 1)] = 0; else bw[random(H - 1)][random(W)] = 0;      // на перших рівнях просторіше
  static uint8_t d[H][W], e[H][W]; int ax, ay, fx_, fy_, sx, sy; flood(W / 2, H / 2, d, ax, ay); flood(ax, ay, d, fx_, fy_); sx = ax; sy = ay; fx = fx_ + 0.5f; fy = fy_ + 0.5f; bx = sx + 0.5f; by = sy + 0.5f; vx = vy = 0; int q1, q2; flood(fx_, fy_, e, q1, q2);
  memset(pathTo, 0, sizeof pathTo); for (x = fx_, y = fy_; x != sx || y != sy;) { pathTo[y][x] = 1; for (int k = 0; k < 4; k++) if (open(x, y, k) && d[y + DY[k]][x + DX[k]] + 1 == d[y][x]) { x += DX[k]; y += DY[k]; break; } } pathTo[sy][sx] = 1;
  nh = ns = 0; const int want = min(NHOLE, 1 + level); static uint8_t used[H][W]; memcpy(used, pathTo, sizeof used);
  for (int t = 0; t < 300 && nh < want; t++) { x = random(W); y = random(H); if (used[y][x] || abs(x - sx) + abs(y - sy) < 2) continue; used[y][x] = 1; hole[nh].x = x + 0.5f; hole[nh++].y = y + 0.5f; }
  for (int t = 0; t < 300 && ns < NSTAR; t++) { x = random(W); y = random(H); if (used[y][x] == 1 && !(pathTo[y][x] && t > 200)) continue; bool shut = true; for (int k = 0; k < 4; k++) if (open(x, y, k)) { const int a = x + DX[k], b = y + DY[k]; bool hl = false; for (int i = 0; i < nh; i++) hl |= (int)hole[i].x == a && (int)hole[i].y == b; if (!hl) shut = false; } if (shut || (x == sx && y == sy) || (x == fx_ && y == fy_)) continue; bool dup = false; for (int i = 0; i < ns; i++) dup |= (int)star[i].x == x && (int)star[i].y == y; if (dup) continue; used[y][x] = 2; star[ns].x = x + 0.5f; star[ns].y = y + 0.5f; got[ns++] = false; }
  timeL = 45 + d[fy_][fx_] * 2.0f; tx = ty = 0;
}
// ── Перспектива ──────────────────────────────────────────────────────────────
static V turn(float x, float y, float z) { x -= W / 2.0f; y -= H / 2.0f; const float X = x * csx + z * snx, z1 = z * csx - x * snx; const float Y = y * csy + z1 * sny, Z = z1 * csy - y * sny; return {X, Y, CAM - Z}; }
static void pt(const V& v, float& x, float& y) { x = 64 + v.x * F / v.z; y = 32 + v.y * F / v.z; }
static void quad(const V& a, const V& b, const V& c, const V& d, int col, bool cull) {
  float x[4], y[4]; pt(a, x[0], y[0]); pt(b, x[1], y[1]); pt(c, x[2], y[2]); pt(d, x[3], y[3]); if (cull && (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]) <= 0) return;
  Tri t; t.c = col; for (int i = 0; i < 3; i++) { t.x[i] = (int16_t)lroundf(x[i]); t.y[i] = (int16_t)lroundf(y[i]); } fill(t); t.x[1] = t.x[2]; t.y[1] = t.y[2]; t.x[2] = (int16_t)lroundf(x[3]); t.y[2] = (int16_t)lroundf(y[3]); fill(t);
}
static void block(float x0, float y0, float x1, float y1, bool top) {
  const V a = turn(x0, y0, WH), b = turn(x1, y0, WH), c = turn(x1, y1, WH), d = turn(x0, y1, WH); if (top) { quad(a, b, c, d, 255, false); return; }
  const V A = turn(x0, y0, 0), B = turn(x1, y0, 0), C = turn(x1, y1, 0), D = turn(x0, y1, 0); quad(b, a, A, B, 120, true); quad(d, c, C, D, 120, true); quad(a, d, D, A, 70, true); quad(c, b, B, C, 70, true);
}
static void walls(bool top) {                                 // сусідні перегородки — одним довгим брусом
  block(-TH, -TH, W + TH, 0, top); block(-TH, H, W + TH, H + TH, top); block(-TH, 0, 0, H, top); block(W, 0, W + TH, H, top);
  for (int y = 0; y < H - 1; y++) for (int x = 0; x < W; x++) if (bw[y][x]) { int e = x; while (e + 1 < W && bw[y][e + 1]) e++; block(x - TH, y + 1 - TH, e + 1 + TH, y + 1 + TH, top); x = e; }
  for (int x = 0; x < W - 1; x++) for (int y = 0; y < H; y++) if (rw[y][x]) { int e = y; while (e + 1 < H && rw[e + 1][x]) e++; block(x + 1 - TH, y - TH, x + 1 + TH, e + 1 + TH, top); y = e; }
}
static void disc(float X, float Y, float r, int in, bool rim) {      // коло, що лежить на дошці
  float x, y, px = 0, py = 0, cx, cy; pt(turn(X, Y, 0), cx, cy); for (int i = 0; i <= 12; i++) { const float a = i * 0.5236f; pt(turn(X + cosf(a) * r, Y + sinf(a) * r, 0), x, y); if (i) { Tri t; t.c = in; t.x[0] = lroundf(cx); t.y[0] = lroundf(cy); t.x[1] = lroundf(px); t.y[1] = lroundf(py); t.x[2] = lroundf(x); t.y[2] = lroundf(y); fill(t); if (rim) u8g2.drawLine(lroundf(px), lroundf(py), lroundf(x), lroundf(y)); } px = x; py = y; }
}
static void ball(float X, float Y, float z, float r) {
  float x, y; const V v = turn(X, Y, z); pt(v, x, y); const float s = r * F / v.z; for (int j = (int)floorf(-s); j <= (int)ceilf(s); j++) for (int i = (int)floorf(-s); i <= (int)ceilf(s); i++) {
    const float u = i / s, w = j / s, q = u * u + w * w; if (q > 1.15f) continue; const int px = (int)lroundf(x) + i, py = (int)lroundf(y) + j; if ((unsigned)px > 127 || (unsigned)py > 63) continue; const float l = -u * 0.5f - w * 0.6f + (1 - q * 0.6f) * 0.6f; const bool band = fabsf(sinf((u * cosf(0.5f) + rollX * 3)) + cosf(w + rollY * 3)) < 0.16f; const int c = q > 0.98f ? 0 : l > 0.35f ? 255 : l > 0 ? 170 : 90; uint8_t& p = fb[(py >> 3) * 128 + px]; if ((band ? c / 3 : c) > BAY[py & 3][px & 3]) p |= 1 << (py & 7); else p &= ~(1 << (py & 7)); }
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fb = u8g2.getBufferPtr(); csx = cosf(tx * 0.42f); snx = sinf(-tx * 0.42f); csy = cosf(ty * 0.42f); sny = sinf(-ty * 0.42f); float x, y;
  for (int j = 0; j <= H * 2; j++) for (int i = 0; i <= W * 2; i++) { pt(turn(i * 0.5f, j * 0.5f, 0), x, y); u8g2.drawPixel(lroundf(x), lroundf(y)); }      // дошка в крапку: видно, куди вона хилиться
  for (int i = 0; i < nh; i++) { disc(hole[i].x, hole[i].y, HOLE, 0, true); }
  disc(fx, fy, 0.4f, 0, false); disc(fx, fy, 0.3f + 0.08f * sinf(millis() * 0.006f), 110, false); { float X, Y; pt(turn(fx, fy, 0), x, y); pt(turn(fx, fy, 0.9f), X, Y); const int u = lroundf(X), v = lroundf(Y - 6); u8g2.drawLine(lroundf(x), lroundf(y), u, v); for (int k = 0; k < 6; k++) u8g2.drawVLine(u + 1 + k, v + (int)roundf(sinf(millis() * 0.01f - k)), 4); }      // фініш — прапорець
  for (int i = 0; i < ns; i++) if (!got[i]) { pt(turn(star[i].x, star[i].y, 0.25f), x, y); const int X = lroundf(x), Y = lroundf(y), k = (millis() / 160 + i) % 4; u8g2.drawVLine(X, Y - 2, 5); u8g2.drawHLine(X - 2, Y, 5); if (k == 1 || k == 3) u8g2.drawFrame(X - 1, Y - 1, 3, 3); }
  walls(false); if (st != WIN && st != OVER) { const float k = st == SINK ? max(0.0f, 1 - sinkT * 1.8f) : 1; if (st != SINK) { pt(turn(bx + 0.1f, by + 0.1f, 0), x, y); u8g2.setDrawColor(0); u8g2.drawDisc(lroundf(x), lroundf(y), 3); u8g2.setDrawColor(1); } if (k > 0) ball(bx, by, st == SINK ? -sinkT : R, R * (0.4f + 0.6f * k)); } walls(true);
  gFxDraw(dt); u8g2.setFont(u8g2_font_4x6_tf); u8g2.setFontMode(0); char b[14]; snprintf(b, sizeof b, "%d", level); u8g2.drawStr(0, 6, b); snprintf(b, sizeof b, "%d", max(0, (int)ceilf(timeL))); if (timeL > 10 || (millis() >> 8 & 1)) u8g2.drawStr(128 - u8g2.getStrWidth(b), 6, b); u8g2.setFontMode(1); for (int i = 0; i < lives; i++) u8g2.drawBox(0, 60 - i * 4, 3, 3);
}
// ── Рух ──────────────────────────────────────────────────────────────────────
static void wall(float x0, float y0, float x1, float y1) {     // коло проти прямокутника
  const float cx = constrain(bx, x0, x1), cy = constrain(by, y0, y1), dx = bx - cx, dy = by - cy, d = dx * dx + dy * dy; if (d >= R * R || d < 1e-9f) return; const float l = sqrtf(d), nx = dx / l, ny = dy / l, vn = vx * nx + vy * ny; bx = cx + nx * R; by = cy + ny * R;
  if (vn < 0) { vx -= nx * vn * 1.35f; vy -= ny * vn * 1.35f; if (vn < -1.2f && knock <= 0) { knock = 0.09f; buzTone(180 + (int)min(400.0f, -vn * 60), 6); if (vn < -3) vibroGame(12); } }
}
static bool tilt(float& x, float& y) {
  if (!live || !tiltRead(x, y)) return false; x = constrain(x * 2.1f, -1.0f, 1.0f); y = constrain(y * 2.1f, -1.0f, 1.0f); return true;
}
static void level0() { if (live) tiltZero(); }
static void step(float dt) {
  float x, y; if (!tilt(x, y)) { imuEnd(); live = false; uiToast("Gyroscope is gone"); st = TITLE; currentMode = MODE_GAMES; return; }
  x = constrain(x + ((keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0)) * 0.6f, -1.0f, 1.0f); y = constrain(y + ((keyDown(BTN_DOWN) ? 1 : 0) - (keyDown(BTN_UP) ? 1 : 0)) * 0.6f, -1.0f, 1.0f); tx += (x - tx) * min(1.0f, dt * 14); ty += (y - ty) * min(1.0f, dt * 14); knock -= dt; timeL -= dt;
  for (int s = 0; s < 4; s++) { const float h = dt / 4; vx += tx * 11 * h; vy += ty * 11 * h; const float f = 1 - 0.7f * h; vx *= f; vy *= f; bx += vx * h; by += vy * h; rollX += vx * h; rollY += vy * h; wall(-1, -1, W + 1, 0); wall(-1, H, W + 1, H + 1); wall(-1, -1, 0, H + 1); wall(W, -1, W + 1, H + 1);
    const int cx = constrain((int)bx, 0, W - 1), cy = constrain((int)by, 0, H - 1); for (int j = max(0, cy - 1); j <= min(H - 1, cy + 1); j++) for (int i = max(0, cx - 1); i <= min(W - 1, cx + 1); i++) { if (i < W - 1 && rw[j][i]) wall(i + 1 - TH, j - TH, i + 1 + TH, j + 1 + TH); if (j < H - 1 && bw[j][i]) wall(i - TH, j + 1 - TH, i + 1 + TH, j + 1 + TH); }
    for (int i = 0; i < nh; i++) { const float dx = hole[i].x - bx, dy = hole[i].y - by, d = sqrtf(dx * dx + dy * dy); if (d < HOLE) { vx += dx * 26 * h; vy += dy * 26 * h; if (d < 0.17f) { bx = hole[i].x; by = hole[i].y; st = SINK; sinkT = 0; lives--; audioTone(500, 60); audioTone(330, 80); audioTone(200, 140); vibroGame(90); ledFlash(255, 40, 0, 300); return; } } } }
  float sx, sy; for (int i = 0; i < ns; i++) if (!got[i] && hypotf(star[i].x - bx, star[i].y - by) < 0.5f) { got[i] = true; score += 50; pt(turn(star[i].x, star[i].y, 0.3f), sx, sy); gBurst(sx, sy, 10, 40); gPop(sx, sy - 4, "+50"); audioTone(988, 40); audioTone(1319, 70); ledFlash(255, 200, 0, 160); }
  if (hypotf(fx - bx, fy - by) < 0.3f) { st = WIN; winT = 0; const int add = 100 + level * 20 + (int)timeL * 3; score += add; char b[10]; snprintf(b, sizeof b, "+%d", add); pt(turn(fx, fy, 0), sx, sy); gPop(sx, sy - 6, b); for (int i = 0; i < 3; i++) gBurst(sx, sy, 16, 40 + i * 25, 0.8f); sndSnakeWin(); ledFlash(0, 255, 100, 500); return; }
  if (timeL <= 0) { lives--; st = SINK; sinkT = 0; audioEvent(SND_ERROR); gPop(64, 30, "TIME"); }
}
static void start() { level = 1; lives = 3; score = 0; record = false; gFxClear(); build(); st = INTRO; t0 = 0; level0(); }
static void leave() { if (live) imuEnd(); live = false; st = TITLE; }
static void titleBack(float t, float) {
  static bool made = false; if (!made || t < 0.05f) { made = true; level = 5; build(); } fb = u8g2.getBufferPtr(); tx = sinf(t * 0.9f); ty = cosf(t * 0.7f); csx = cosf(tx * 0.42f); snx = sinf(-tx * 0.42f); csy = cosf(ty * 0.42f); sny = sinf(-ty * 0.42f); walls(false); walls(true); for (int i = 0; i < 1024; i++) fb[i] &= i & 1 ? 0x55 : 0xAA;
}
void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); bestOk = true; } const float dt = gDt();
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) start(); else if (a == G_EXIT) { if (score > best) { best = score; gBestSave(HS_ADDR, HS_MAGIC, best); } leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY) level0(); return; }
  if (st == TITLE) { GAct a = gTitle("MARBLE", "tilt it   A level   B pause", best, titleBack); if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY) { keyConsumeAll(); live = tiltStart(); if (!live) return; start(); } return; }
  if (st == OVER) { char n[20]; snprintf(n, sizeof n, "level %d", level); GAct a = gOver("GAME OVER", score, best, record, record ? nullptr : n); if (a == G_RESTART) start(); else if (a == G_EXIT) { leave(); keyConsumeAll(); } ledFlashUpdate(); return; }
  if (keyPressed(BTN_B)) { gPauseOpen(); return; } if (keyPressed(BTN_A) && st == PLAY) { level0(); gPop(64, 30, "level"); buzTone(900, 12); }
  if (st == INTRO) { t0 += dt; tx = sinf(t0 * 5) * max(0.0f, 0.8f - t0); ty = cosf(t0 * 5) * max(0.0f, 0.8f - t0); if (t0 > 0.9f) { st = PLAY; level0(); } } else if (st == PLAY) step(dt); else if (st == SINK) { if ((sinkT += dt) > 0.9f) { if (lives <= 0) { draw(0); st = OVER; if (score > best) { best = score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); sndSnakeWin(); } return; } build(); st = INTRO; t0 = 0; u8g2.startTransition(0, 300); } } else if (st == WIN) { tx *= 0.9f; ty *= 0.9f; if ((winT += dt) > 1.3f) { level++; build(); st = INTRO; t0 = 0; u8g2.startTransition(1, 300); } }
  if (st == TITLE) return; draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Marble
void gameMarbleReset() { Marble::leave(); }
void gameMarbleRun() { Marble::run(); }
#endif
