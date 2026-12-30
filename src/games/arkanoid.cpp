// GameOS — гра ARKANOID (на спільному рушії games/engine)
// Рівні — малюнки 9×6 у текстовому вигляді: додати свій можна, просто намалювавши його символами.
//   1 — цегла, 2 — міцна (два удари), # — сталь, * — бомба (підриває сусідів), ? — з неї завжди падає бонус
#include "engine.h"

namespace Arkanoid {
static const int COLS = 9, ROWS = 6, BW = 13, BH = 4, TOP = 11, PY = 58, NB = 6, NC = 4, NL = 4;
static const int HS_ADDR = 74; static const uint8_t HS_MAGIC = 0xA6;
struct Level { const char* name; const char* r[ROWS]; };
static const Level LV[] = {
  {"WARM UP",   {".........", ".1111111.", ".1111111.", ".11?1?11.", ".........", "........."}},
  {"PYRAMID",   {"....1....", "...1?1...", "..11111..", ".1111111.", "1111?1111", "........."}},
  {"HEART",     {".11...11.", "1121.1211", "1111?1111", ".1111111.", "..11111..", "....1...."}},
  {"INVADER",   {"..1...1..", "...111...", "..1?1?1..", ".1111111.", ".1.111.1.", "...1.1..."}},
  {"SMILE",     {"..11111..", ".1.....1.", "1..2.2..1", "1.?...?.1", "1..222..1", ".1111111."}},
  {"STRIPES",   {"111111111", ".........", "222?2?222", ".........", "111111111", "........."}},
  {"CHESS",     {"1.2.1.2.1", ".1.?.1.1.", "2.1.*.1.2", ".1.1.?.1.", "1.2.1.2.1", "........."}},
  {"GHOST",     {"..11111..", ".1111111.", ".1#1.1#1.", ".111?111.", ".1111111.", ".1.1.1.1."}},
  {"TARGET",    {"..22222..", ".2.....2.", ".2.1*1.2.", ".2.111.2.", ".2..?..2.", "..2...2.."}},
  {"ZIGZAG",    {"11.....11", ".11...11.", "..11?11..", "2..111..2", "22..1..22", ".22...22."}},
  {"CASTLE",    {"1.1.1.1.1", "111111111", "11#1?1#11", "111***111", "1.1...1.1", "........."}},
  {"CAT",       {"1.......1", "11.....11", "111111111", "1#1111#1.", "111?*?111", ".1112111."}},
  {"ROCKET",    {"....2....", "...222...", "...2?2...", "..12*21..", ".1122211.", "1..*.*..1"}},
  {"COLUMNS",   {"2.2.2.2.2", "1.1.1.1.1", "1.?.1.?.1", "1.1.*.1.1", "1.1.1.1.1", "#.2.#.2.#"}},
  {"DIAMOND",   {"....2....", "...212...", "..21?12..", ".21?*?12.", "..21112..", "...222..."}},
  {"MINES",     {"1*1.1.1*1", "111*?*111", "22.....22", "111*1*111", "1*1.?.1*1", "........."}},
  {"SKULL",     {".2222222.", "22#222#22", "222222222", ".222*222.", "..2.2.2..", "..?...?.."}},
  {"SNAKE",     {"2222222..", "......2..", "..22222..", "..2......", "..22222?.", "......1*1"}},
  {"FORTRESS",  {"#2222222#", "2..???..2", "2.22222.2", "2.2*.*2.2", "2.22.22.2", "#...#...#"}},
  {"THE KING",  {"2..2.2..2", "22.222.22", "222222222", "2#2*?*2#2", "222222222", ".#..?..#."}},
};
static const int NLV = sizeof LV / sizeof LV[0];

enum Bonus : uint8_t { B_WIDE, B_SLOW, B_LIFE, B_MULTI, B_LASER, B_SHIELD, B_N };
struct Ball { float x, y, vx, vy; bool on, stuck; float tx[4], ty[4]; };
struct Cap { float x, y; Bonus b; bool on; };
struct Shot { float x, y; bool on; };
static Ball ball[NB]; static Cap cap[NC]; static Shot shot[NL];
static char br[ROWS][COLS]; static float hitT[ROWS][COLS], dropT;      // спалах після удару; dropT — цегла на старті рівня падає згори
static float px, pw, pwTo, pv, slowT, laserT, shieldT, stuckT, idleT, bounce, nextT, reload, trailT; static int lives = 3, level, combo; static uint32_t score, best; static bool bestOk = false, record;
enum St : uint8_t { TITLE, PLAY, NEXT, OVER, WON } static st = TITLE;

static float speed() { float s = 64 + min(level, 20) * 1.6f; return slowT > 0 ? s * (slowT > 1 ? 0.55f : 1 - 0.45f * slowT) : s; }
static void rectOf(int r, int c, int& x, int& y) { x = 1 + c * (BW + 1); y = TOP + r * (BH + 1); }
static void aim(Ball& b, float dx, float dy) {                         // довжина = поточна швидкість; надто пологий кут виправляємо
  float s = speed(), n = sqrtf(dx * dx + dy * dy); if (n < 0.001f) { dx = 0.4f; dy = -1; n = 1.08f; }
  dx /= n; dy /= n; if (fabsf(dy) < 0.32f) { dy = dy < 0 ? -0.32f : 0.32f; dx = dx < 0 ? -0.947f : 0.947f; }
  if (fabsf(dx) < 0.06f) dx = dx < 0 ? -0.06f : 0.06f;
  b.vx = dx * s; b.vy = dy * s;
}
static void serve() {
  for (Ball& b : ball) b.on = false;
  ball[0] = Ball(); ball[0].on = ball[0].stuck = true; ball[0].x = px + pw / 2 + 3; ball[0].y = PY - 3; stuckT = 0;
  for (int i = 0; i < 4; i++) { ball[0].tx[i] = ball[0].x; ball[0].ty[i] = ball[0].y; }
}
static void startLevel() {
  for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) { br[r][c] = LV[level % NLV].r[r][c]; hitT[r][c] = 0; }
  for (Cap& c : cap) c.on = false; for (Shot& s : shot) s.on = false;
  pwTo = pw = 24; px = 52; pv = 0; slowT = laserT = shieldT = idleT = bounce = 0; dropT = 0; combo = 0; lives = max(lives, 3); st = PLAY; serve();
}
static void newGame() { score = 0; level = 0; lives = 3; record = false; gFxClear(); startLevel(); sndArkStart(); vibroGame(40); }
static void saveBest() { if (score > best) { best = score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } }

static void giveBonus(int x, int y, bool sure) {
  if (!sure && random(100) >= 14) return;
  static const uint8_t W[B_N] = {26, 16, 10, 20, 16, 12}; int v = random(100), k = 0; while (k < B_N - 1 && v >= W[k]) v -= W[k++];
  for (Cap& c : cap) if (!c.on) { c = {(float)x, (float)y, (Bonus)k, true}; return; }
}
static void breakBrick(int r, int c);
static void hitBrick(int r, int c) {
  char& b = br[r][c]; hitT[r][c] = 0.16f;
  if (b == '#') { sndArkWall(); return; }
  idleT = 0;
  if (b == '2') { b = '1'; score += 5; sndArkBrick(); int x, y; rectOf(r, c, x, y); gBurst(x + BW / 2, y + 2, 3, 25, 0.25f); return; }
  breakBrick(r, c);
}
static void breakBrick(int r, int c) {
  char was = br[r][c]; if (was == '.' || was == '#') return; br[r][c] = '.';
  int x, y; rectOf(r, c, x, y); combo++; int pts = 10 + min(combo, 10) * 2; score += pts;
  gBurst(x + BW / 2, y + 2, 8, 45); if (combo > 2) { char t[8]; snprintf(t, sizeof t, "+%d", pts); gPop(x + BW / 2, y, t); }
  giveBonus(x + 2, y, was == '?'); vibroGame(12); sndArkBreak();
  if (was == '*') {                                                    // вибух забирає сусідів, і бомби підривають одна одну
    gShake(3); gBurst(x + BW / 2, y + 2, 16, 80, 0.5f); ledFlash(220, 90, 0, 180);
    for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) if ((i || j) && r + i >= 0 && r + i < ROWS && c + j >= 0 && c + j < COLS) breakBrick(r + i, c + j);
  }
}
static bool touch(float x, float y, int& hr, int& hc) {                // чи торкається м'яч (радіус 2) якоїсь цегли
  for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) if (br[r][c] != '.') {
    int bx, by; rectOf(r, c, bx, by); if (x + 1.8f > bx && x - 1.8f < bx + BW && y + 1.8f > by && y - 1.8f < by + BH) { hr = r; hc = c; return true; }
  }
  return false;
}
static void moveBall(Ball& b, float dt) {
  int n = max(1, (int)ceilf(speed() * dt)); float h = dt / n; int r, c;                     // кроками до 1 пікселя: крізь цеглу не проскочить
  while (n--) {
    b.x += b.vx * h; if (touch(b.x, b.y, r, c)) { b.x -= b.vx * h; b.vx = -b.vx; hitBrick(r, c); }
    b.y += b.vy * h; if (touch(b.x, b.y, r, c)) { b.y -= b.vy * h; b.vy = -b.vy; hitBrick(r, c); }
    if (b.x < 2) { b.x = 2; b.vx = fabsf(b.vx); sndArkWall(); } else if (b.x > 125) { b.x = 125; b.vx = -fabsf(b.vx); sndArkWall(); }
    if (b.y < 11) { b.y = 11; b.vy = fabsf(b.vy); sndArkWall(); }
    if (b.vy > 0 && b.y + 2 >= PY && b.y < PY + 3 && b.x + 2 >= px && b.x - 2 <= px + pw) {
      b.y = PY - 2; combo = 0; bounce = 1; sndArkPaddle(); vibroGame(10);
      float rel = constrain((b.x - px - pw / 2) / (pw / 2), -1.0f, 1.0f); aim(b, rel * 1.15f + pv * 0.0025f, -1);          // кут — від місця удару й руху платформи
      gSpark(b.x, PY - 1, -20, -20, 0.2f); gSpark(b.x, PY - 1, 20, -20, 0.2f);
    }
    if (shieldT > 0 && b.vy > 0 && b.y >= 61) { b.vy = -fabsf(b.vy); shieldT = max(0.0f, shieldT - 3); sndArkWall(); gBurst(b.x, 61, 6, 30, 0.3f); }
    if (b.y > 67) { b.on = false; return; }
  }
}
static void takeBonus(Bonus b) {
  static const char* const N[B_N] = {"WIDE", "SLOW", "+LIFE", "MULTI", "LASER", "SHIELD"};
  gPop(px + pw / 2, PY - 6, N[b]); sndArkPowerup(); vibroGame(40); score += 15;
  switch (b) {
    case B_WIDE: pwTo = min(46.0f, pwTo + 9); break;
    case B_SLOW: slowT = 7; break;
    case B_LIFE: lives = min(9, lives + 1); break;
    case B_LASER: laserT = 9; break;
    case B_SHIELD: shieldT = 12; break;
    case B_MULTI: { Ball s[NB]; memcpy(s, ball, sizeof s); for (Ball& o : s) if (o.on && !o.stuck) for (int k = -1; k <= 1; k += 2) for (Ball& f : ball) if (!f.on) { f = o; float a = atan2f(o.vy, o.vx) + k * 0.45f; aim(f, cosf(a), sinf(a)); break; } } break;
    default: break;
  }
}

static void icon(int x, int y, Bonus b) {                              // 7×7
  static const uint8_t I[B_N][5] = {{0x00, 0x0A, 0x1F, 0x0A, 0x00}, {0x0E, 0x15, 0x17, 0x11, 0x0E}, {0x0A, 0x1F, 0x1F, 0x0E, 0x04}, {0x02, 0x02, 0x00, 0x14, 0x14}, {0x04, 0x04, 0x04, 0x0E, 0x1F}, {0x1F, 0x11, 0x11, 0x0A, 0x04}};
  u8g2.setDrawColor(0); u8g2.drawBox(x - 1, y - 1, 11, 9); u8g2.setDrawColor(1); u8g2.drawRFrame(x, y, 9, 7, 2);
  for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++) if (I[b][r] >> c & 1) u8g2.drawPixel(x + 2 + c, y + 1 + r);
}
static void drawBrick(int x, int y, char b, float fl) {
  if (y < 9) return;
  if (fl > 0) { u8g2.drawFrame(x - 1, y - 1, BW + 2, BH + 2); if (b != '#') return; }
  switch (b) {
    case '1': u8g2.drawBox(x, y, BW, BH); break;
    case '2': u8g2.drawBox(x, y, BW, BH); u8g2.setDrawColor(0); for (int k = 2; k < BW - 1; k += 2) u8g2.drawPixel(x + k, y + 1 + (k / 2 & 1)); u8g2.setDrawColor(1); break;
    case '#': u8g2.drawFrame(x, y, BW, BH); { int k = (int)(millis() / 60) % 46; if (k < BW - 2) u8g2.drawVLine(x + 1 + k, y, BH); } break;   // відблиск біжить по сталі
    case '*': u8g2.drawFrame(x, y, BW, BH); if ((millis() / 220) & 1) u8g2.drawBox(x + 5, y + 1, 3, 2); else u8g2.drawBox(x + 4, y + 1, 5, 2); break;
    case '?': u8g2.drawBox(x, y, BW, BH); u8g2.setDrawColor(0); u8g2.drawBox(x + 3 + (int)(millis() / 130) % 6, y + 1, 2, 2); u8g2.setDrawColor(1); break;
  }
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); char b[16];
  for (int i = 0; i < lives; i++) { if (lives > 5 && i) break; int x = 1 + i * 7; u8g2.drawBox(x, 2, 2, 2); u8g2.drawBox(x + 3, 2, 2, 2); u8g2.drawHLine(x, 4, 5); u8g2.drawHLine(x + 1, 5, 3); u8g2.drawPixel(x + 2, 6); }
  if (lives > 5) { snprintf(b, sizeof b, "x%d", lives); u8g2.drawStr(8, 7, b); }
  static float shown = 0; if (shown > score) shown = score; animTo(shown, (float)score, 0.25f); if (score - shown < 1) shown = score;
  snprintf(b, sizeof b, "%lu", (unsigned long)shown); uiCenterStr(7, b);
  snprintf(b, sizeof b, "LV %d", level + 1); u8g2.drawStr(127 - u8g2.getStrWidth(b), 7, b); u8g2.drawHLine(0, 8, 128);
  for (int r = 0; r < ROWS; r++) for (int c = 0; c < COLS; c++) {
    if (hitT[r][c] > 0) hitT[r][c] -= dt; if (br[r][c] == '.') continue;
    int x, y; rectOf(r, c, x, y); float k = constrain(dropT * 2.4f - (ROWS - r) * 0.14f - c * 0.05f, 0.0f, 1.0f); drawBrick(x, y - (int)((1 - easeOutBack(k)) * 50), br[r][c], hitT[r][c]);
  }
  for (Cap& c : cap) if (c.on) icon((int)c.x, (int)c.y, c.b);
  for (Shot& s : shot) if (s.on) u8g2.drawVLine((int)s.x, (int)s.y, 4);
  bounce = max(0.0f, bounce - dt * 7); int x = (int)roundf(px), w = (int)roundf(pw), y = PY + (bounce > 0.4f ? 1 : 0);
  if (st != NEXT || dropT > 0) {
    u8g2.drawRBox(x, y, w, 4, 1); u8g2.setDrawColor(0); u8g2.drawHLine(x + 4, y + 1, w - 8); u8g2.setDrawColor(1);
    if (laserT > 0) { u8g2.drawVLine(x + 1, y - 2, 3); u8g2.drawVLine(x + w - 2, y - 2, 3); }
  }
  if (shieldT > 0 && (shieldT > 3 || (millis() / 120) & 1)) for (int k = (int)(millis() / 60) % 4; k < 128; k += 4) u8g2.drawHLine(k, 63, 2);
  for (Ball& o : ball) if (o.on) { u8g2.drawDisc((int)roundf(o.x), (int)roundf(o.y), 2); if (!o.stuck) for (int i = 1; i < 4; i++) u8g2.drawPixel((int)o.tx[i], (int)o.ty[i]); }
  if (ball[0].on && ball[0].stuck && dropT > 1) for (int k = 2; k < 8; k++) if ((k + millis() / 90) % 3 == 0) u8g2.drawPixel((int)(ball[0].x + k * 1.6f), (int)(ball[0].y - k * 3));   // куди полетить
  gFxDraw(dt);
}

static void step(float dt) {
  dropT += dt;
  bool L = keyDown(BTN_LEFT), R = keyDown(BTN_RIGHT); float want = ((int)R - (int)L) * 135.0f; pv += (want - pv) * min(1.0f, dt * (want ? 16 : 24));     // розгін і гальмування замість ривків
  px = constrain(px + pv * dt, 0.0f, 128 - pw); if (px <= 0 || px >= 128 - pw) pv = 0;
  float opw = pw; pw += (pwTo - pw) * min(1.0f, dt * 9); px = constrain(px - (pw - opw) / 2, 0.0f, 128 - pw);
  float was = slowT; slowT = max(0.0f, slowT - dt); laserT = max(0.0f, laserT - dt); shieldT = max(0.0f, shieldT - dt); reload -= dt; idleT += dt;
  if (dropT < 0.9f) { ball[0].x = px + pw / 2 + 3; return; }
  if (was > 0 && was < 1.2f) for (Ball& b : ball) if (b.on && !b.stuck) aim(b, b.vx, b.vy);
  trailT += dt; bool tr = trailT > 0.025f; if (tr) trailT = 0;
  int alive = 0;
  for (Ball& b : ball) if (b.on) {
    if (b.stuck) { b.x = px + pw / 2 + 3; b.y = PY - 2.5f; stuckT += dt; if (keyPressed(BTN_A) || keyPressed(BTN_UP) || stuckT > 6) { b.stuck = false; aim(b, 0.45f + pv * 0.003f, -1); sndArkPaddle(); keyConsume(BTN_A); } }
    else { if (tr) { for (int i = 3; i; i--) { b.tx[i] = b.tx[i - 1]; b.ty[i] = b.ty[i - 1]; } b.tx[0] = b.x; b.ty[0] = b.y; } moveBall(b, dt); }
    alive += b.on;
  }
  if (idleT > 14) { idleT = 6; for (Ball& b : ball) if (b.on && !b.stuck) aim(b, b.vx + random(-40, 41), b.vy + random(-30, 31)); }       // м'яч зациклився — трохи збити
  if (laserT > 0 && keyDown(BTN_A) && reload <= 0) {
    reload = 0.28f; float gx[2] = {px + 1, px + pw - 2}; for (float g : gx) for (Shot& s : shot) if (!s.on) { s = {g, PY - 5.0f, true}; break; }
    buzTone(1700, 6);
  }
  for (Shot& s : shot) if (s.on) { int n = max(1, (int)ceilf(150 * dt / 2)); float h = 150 * dt / n; while (n-- && s.on) { s.y -= h; int r, c; if (touch(s.x, s.y, r, c)) { s.on = false; hitBrick(r, c); } else if (s.y < 10) s.on = false; } }
  for (Cap& c : cap) if (c.on) { c.y += 24 * dt; if (c.y + 7 >= PY && c.y < PY + 4 && c.x + 9 >= px && c.x <= px + pw) { c.on = false; takeBonus(c.b); } else if (c.y > 64) c.on = false; }
  bool left = false; for (auto& r : br) for (char c : r) left |= c != '.' && c != '#';
  if (!left) { saveBest(); st = level + 1 >= NLV ? WON : NEXT; nextT = 0; sndArkWin(); vibroGame(100); ledFlash(0, 220, 0, 700); score += lives * 50; for (int i = 0; i < 5; i++) gBurst(random(20, 108), random(14, 44), 9, 60, 0.8f); return; }
  if (!alive) {
    lives--; sndArkLose(); vibroGame(100); ledFlash(220, 0, 0, 500); gShake(4); gBurst(px + pw / 2, PY, 20, 60, 0.7f); pwTo = 24; laserT = 0;
    if (lives <= 0) { saveBest(); st = OVER; } else serve();
  }
}

static void titleBack(float t, float dt) {                             // за назвою м'яч сам розбиває стіну
  static float x = 20, y = 50, vx = 47, vy = -39; x += vx * dt; y += vy * dt;
  if (x < 3) vx = fabsf(vx); if (x > 124) vx = -fabsf(vx); if (y < 3) vy = fabsf(vy); if (y > 53) { vy = -fabsf(vy); gBurst(x, 54, 4, 25, 0.3f); }
  u8g2.drawDisc((int)x, (int)y, 2); int p = constrain((int)x - 10, 0, 107); u8g2.drawRBox(p, 55, 20, 3, 1);
  (void)t;
}
static void leave() { saveBest(); st = TITLE; currentMode = MODE_GAMES; }

void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); bestOk = true; }
  float dt = gDt();
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) newGame(); else if (a == G_EXIT) leave(); return; }
  switch (st) {
    case TITLE: { GAct a = gTitle("ARKANOID", "20 levels, 6 bonuses", best, titleBack); if (a == G_PLAY) newGame(); else if (a == G_EXIT) currentMode = MODE_GAMES; return; }
    case PLAY: if (keyPressed(BTN_B)) { sndArkPause(); draw(0); saveBest(); gPauseOpen(); return; } step(dt); break;
    case NEXT: {
      nextT += dt; dropT = nextT < 1.0f ? 3 : 0; draw(dt);
      float k = nextT < 0.35f ? easeOutBack(nextT / 0.35f) : nextT > 1.5f ? 1 - easeOutCubic(min(1.0f, (nextT - 1.5f) / 0.3f)) : 1; int h = (int)(k * 24);
      if (h > 2) { u8g2.setDrawColor(0); u8g2.drawBox(0, 34 - h / 2, 128, h + 2); u8g2.setDrawColor(1); u8g2.drawHLine(0, 34 - h / 2, 128); u8g2.drawHLine(0, 35 + h / 2, 128); }
      if (h > 20) { char b[24]; u8g2.setFont(u8g2_font_ncenB10_tf); uiCenterFit(64, 36, LV[level + 1].name, 124); snprintf(b, sizeof b, "level %d of %d", level + 2, NLV); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(44, b); }
      gPresent(dt); if (nextT > 1.8f) { level++; gFxClear(); startLevel(); } ledFlashUpdate(); return;
    }
    case OVER: case WON: { static bool shownOnce = false; if (!shownOnce) { draw(dt); shownOnce = true; } GAct a = gOver(st == WON ? "YOU WIN!" : "GAME OVER", score, best, record); if (a != G_NONE) shownOnce = false; if (a == G_RESTART) newGame(); else if (a == G_EXIT) leave(); ledFlashUpdate(); return; }
  }
  draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Arkanoid

// ── Точки входу для системи ─────────────────────────────────
void gameArkanoidReset() { Arkanoid::st = Arkanoid::TITLE; }
void gameArkanoidRun() { Arkanoid::run(); }
int gameArkanoidLives() { return Arkanoid::lives; }
