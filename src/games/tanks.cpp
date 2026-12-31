// GameOS — гра TANKS (на спільному рушії games/engine)
// Дуель на арені 16×7 клітин: цегла ламається з двох пострілів, сталь — ні. До 5 перемог.
// Проти бота (3 рівні) або онлайн: хост рахує все, гість шле лише кнопки й отримує готовий стан.
#include "engine.h"
#include "../system/mp.h"

namespace Tanks {
static const int W = 16, H = 7, Y0 = 8, NB = 6, WIN = 5;                // клітина 8×8, танк 7×7, поле під рядком рахунку
static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
enum Mode : uint8_t { EASY, NORMAL, HARD, ONLINE, MODES };
static const char* const HINT[MODES] = {"< bot: easy >", "< bot: normal >", "< bot: hard >", "< online duel >"};
static const char* const MAP[][H] = {                                   // . порожньо, b цегла, # сталь; танки стартують у лівому нижньому й правому верхньому кутах
  {"......bb......#.", ".bb.b....b.bb...", ".b..b.##.b..b...", "....b.##.b......", "...b..##..b...b.", "...bb.b..b.bb...", ".#......bb......"},
  {"....b......b....", ".b#.b.bbbb.b.#b.", ".b..............", "...##.b##b.##...", "..............b.", ".b#.b.bbbb.b.#b.", "....b......b...."},
  {"...b...bb...b...", ".b.b.b....b.b.b.", ".b...b.##.b...b.", ".#.bbb.##.bbb.#.", ".b...b.##.b...b.", ".b.b.b....b.b.b.", "...b...bb...b..."},
  {".......b........", ".bbb#bb.bb#bbb..", ".b...........b..", "...bb.#..#.bb...", "..b...........b.", "..bbb#bb.bb#bbb.", "........b......."},
  {"..b..........b..", "..b.##....##.b..", ".....b....b.....", "bb.#...bb...#.bb", ".....b....b.....", "..b.##....##.b..", "..b..........b.."},
};
struct Tank { float x, y, load, dead; uint8_t dir; bool moving; };
struct Shell { float x, y; uint8_t dir, who; bool on; };
struct Net { int16_t x[2], y[2]; uint8_t dir[2], cell[W * H / 4]; struct { int16_t x, y; uint8_t dir; } b[NB]; uint8_t s[2], ev, round, over, map; };
struct NetIn { uint8_t dir, fire, round; };
static Tank tk[2]; static Shell sh[NB]; static uint8_t cell[H][W]; static int wins[2], mapN; static uint8_t mode = NORMAL, ev, roundN, fireN, fireSeen, inDir = 4; static bool host = true; static float roundT, endT, track;
enum St : uint8_t { TITLE, LOBBY, PLAY, OVER } static st = TITLE;
static uint8_t botDir = 4; static float botT, botSees; static bool botFire;      // botSees — скільки секунд ціль уже на прицільній лінії

static int me() { return mode == ONLINE && !host ? 1 : 0; }
static uint8_t at(int cx, int cy) { return cx < 0 || cy < 0 || cx >= W || cy >= H ? 3 : cell[cy][cx]; }      // 0 порожньо, 1 тріснута цегла, 2 ціла, 3 сталь
static void loadMap() { for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { char c = MAP[mapN % 5][y][x]; cell[y][x] = c == 'b' ? 2 : c == '#' ? 3 : 0; } }
static void startRound() {
  loadMap(); for (Shell& s : sh) s.on = false; tk[0] = {0, (H - 1) * 8.0f, 0.6f, 0, 1, false}; tk[1] = {(W - 1) * 8.0f, 0, 0.6f, 0, 3, false}; roundT = endT = botSees = 0; botDir = 4; botT = 0.35f + random(35) / 100.0f; roundN++;
  for (int i = 0; i < 2; i++) cell[(int)tk[i].y / 8][(int)tk[i].x / 8] = 0; gFxClear();
}
static void newGame() { wins[0] = wins[1] = 0; mapN = random(5); startRound(); st = PLAY; sndSpaceStart(); }
static bool blocked(float x, float y, int self) {
  int x0 = (int)floorf(x) >> 3, x1 = (int)floorf(x + 6) >> 3, y0 = (int)floorf(y) >> 3, y1 = (int)floorf(y + 6) >> 3;
  for (int cy = y0; cy <= y1; cy++) for (int cx = x0; cx <= x1; cx++) if (at(cx, cy)) return true;
  const Tank& o = tk[1 - self]; return !o.dead && fabsf(o.x - x) < 7 && fabsf(o.y - y) < 7;
}
static void drive(int k, int d, float dt) {                             // d = 4 — стоїмо
  Tank& t = tk[k]; t.moving = false; if (t.dead || d > 3) return; t.dir = d; float v = 30 * dt;
  float& side = DX[d] ? t.y : t.x; float grid = k && mode != ONLINE ? 8 : 4, want = roundf(side / grid) * grid, nx = DX[d] ? t.x : want, ny = DX[d] ? want : t.y;      // саме стає в «колію», щоб легко заїжджати в проходи
  if (!blocked(nx, ny, k)) side += constrain(want - side, -v, v);
  float x = t.x + DX[d] * v, y = t.y + DY[d] * v; if (x < 0 || y < 0 || x > W * 8 - 7 || y > H * 8 - 7) return;
  if (!blocked(x, y, k)) { t.x = x; t.y = y; t.moving = true; }
  else { float s2 = roundf(side / 8) * 8; float bx = DX[d] ? x : s2, by = DX[d] ? s2 : y; if (fabsf(s2 - side) <= 3 && !blocked(bx, by, k)) side += constrain(s2 - side, -v, v); }      // зачепили кут — обминаємо
}
static void shoot(int k) {
  Tank& t = tk[k]; if (t.dead || t.load > 0) return; int n = 0; for (Shell& s : sh) n += s.on && s.who == k; if (n >= 2) return;
  for (Shell& s : sh) if (!s.on) { s = {t.x + 3 + DX[t.dir] * 4, t.y + 3 + DY[t.dir] * 4, t.dir, (uint8_t)k, true}; t.load = 0.45f; ev |= 1; if (k == me()) vibroGame(15); buzTone(900, 8); buzTone(500, 10); return; }
}
static void shells(float dt) {
  for (int i = 0; i < NB; i++) if (sh[i].on) {
    Shell& s = sh[i]; float left = 88 * dt;
    while (left > 0 && s.on) {
      float h = min(left, 2.0f); left -= h; s.x += DX[s.dir] * h; s.y += DY[s.dir] * h; int cx = (int)floorf(s.x) >> 3, cy = (int)floorf(s.y) >> 3; uint8_t c = at(cx, cy);
      if (c) { s.on = false; gBurst(s.x, s.y + Y0, c == 3 ? 3 : 7, c == 3 ? 20 : 35, 0.35f); if (c < 3) { cell[cy][cx]--; ev |= 2; buzTone(260, 10); } else buzTone(1500, 4); break; }
      for (int j = 0; j < NB; j++) if (j != i && sh[j].on && fabsf(sh[j].x - s.x) < 3 && fabsf(sh[j].y - s.y) < 3) { sh[j].on = s.on = false; gBurst(s.x, s.y + Y0, 6, 30, 0.3f); break; }
      for (int k = 0; k < 2 && s.on; k++) if (k != s.who && !tk[k].dead && s.x >= tk[k].x - 1 && s.x <= tk[k].x + 7 && s.y >= tk[k].y - 1 && s.y <= tk[k].y + 7) {
        s.on = false; tk[k].dead = 0.01f; wins[1 - k]++; ev |= 4;
      }
    }
  }
}
static void boom(int k) { gBurst(tk[k].x + 3, tk[k].y + 3 + Y0, 26, 60, 0.8f); gShake(5); vibroGame(160); ledFlash(255, 60, 0, 700); sndSpaceHit(); }

// Бот: шлях у клітинах (через цеглу — дорожче, бо треба прострілити); на одній лінії з ціллю — вогонь.
// Помічає ціль не миттєво, а легкий інколи вагається чи пізно ухиляється: програє, бо не встиг, а не тому, що стояв і чекав
static void bot(float dt) {
  Tank &t = tk[1], &o = tk[0]; botT -= dt; if (t.dead) return;
  int cx = (int)(t.x + 3) >> 3, cy = (int)(t.y + 3) >> 3, ox = (int)(o.x + 3) >> 3, oy = (int)(o.y + 3) >> 3; botSees = cx == ox || cy == oy ? botSees + dt : 0;
  if (botT <= 0) {
    botT = mode == EASY ? 0.5f : mode == NORMAL ? 0.28f : 0.14f; botFire = false; botDir = 4;
    int aim = -1; if (cx == ox && cy != oy) aim = oy < cy ? 0 : 2; else if (cy == oy && cx != ox) aim = ox > cx ? 1 : 3;
    if (aim >= 0) for (int x = cx + DX[aim], y = cy + DY[aim]; x != ox || y != oy; x += DX[aim], y += DY[aim]) if (at(x, y) == 3) { aim = -1; break; }
    int dodge = -1; for (Shell& s : sh) if (s.on && s.who == 0) {                                                         // снаряд летить у нас — убік (легкий бот помічає це рідко)
      bool hor = DX[s.dir]; float off = hor ? s.y - (t.y + 3) : s.x - (t.x + 3), dist = hor ? (t.x + 3 - s.x) * DX[s.dir] : (t.y + 3 - s.y) * DY[s.dir];
      if (fabsf(off) < 5 && dist > 0 && dist < 60 && random(100) < (mode == HARD ? 85 : mode == NORMAL ? 45 : 18)) { int a = hor ? 0 : 1, b = hor ? 2 : 3; dodge = !at(cx + DX[a], cy + DY[a]) ? a : !at(cx + DX[b], cy + DY[b]) ? b : -1; }
    }
    if (dodge >= 0) botDir = dodge;
    else if (aim >= 0 && botSees < (mode == EASY ? 0.42f : mode == NORMAL ? 0.24f : 0.10f)) botT = 0.08f;                    // щойно помітив — мить на реакцію
    else if (aim >= 0 && random(100) < (mode == EASY ? 55 : mode == NORMAL ? 78 : 95)) { botDir = aim; botFire = true; }
    else if (random(100) < (mode == EASY ? 24 : 6)) { botDir = t.dir; if (at(cx + DX[botDir], cy + DY[botDir])) for (int i = 0, d = random(4); i < 4; i++, d = (d + 1) & 3) if (!at(cx + DX[d], cy + DY[d])) { botDir = d; break; } }      // задумався: їде, куди їхав, чи звертає у вільний бік
    else {
      static uint8_t cost[H][W]; memset(cost, 255, sizeof cost); cost[oy][ox] = 0;
      for (int pass = 0; pass < 24; pass++) { bool ch = false; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { uint8_t c = at(x, y); if (c == 3) continue; int best = 255; for (int d = 0; d < 4; d++) { int ax = x + DX[d], ay = y + DY[d]; if (ax >= 0 && ay >= 0 && ax < W && ay < H) best = min(best, (int)cost[ay][ax]); } int v = best + 1 + c * 2; if (v < cost[y][x] && v < 255) { cost[y][x] = v; ch = true; } } if (!ch) break; }
      int b = 255; for (int d = 0; d < 4; d++) { int ax = cx + DX[d], ay = cy + DY[d]; if (at(ax, ay) != 3 && cost[ay][ax] < b) { b = cost[ay][ax]; botDir = d; } }
      if (botDir < 4 && at(cx + DX[botDir], cy + DY[botDir])) botFire = true;                                            // дорогу перекрила цегла
    }
  }
  drive(1, botDir, dt * (mode == EASY ? 0.75f : 1)); if (botFire && t.dir == botDir) shoot(1);
}

static int myDir() { static const uint8_t K[4] = {BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT}; static int last = 4; for (int d = 0; d < 4; d++) if (keyPressed(K[d])) last = d; if (last < 4 && keyDown(K[last])) return last; for (int d = 0; d < 4; d++) if (keyDown(K[d])) return last = d; return last = 4; }
static void netSend() {
  if (!host) { NetIn n = {(uint8_t)myDir(), fireN, roundN}; mpSend(&n, sizeof n); return; }
  Net n = {}; for (int k = 0; k < 2; k++) { n.x[k] = tk[k].x * 16; n.y[k] = tk[k].y * 16; n.dir[k] = tk[k].dir | (tk[k].dead ? 8 : 0) | (tk[k].moving ? 16 : 0); n.s[k] = wins[k]; }
  for (int i = 0; i < W * H; i++) n.cell[i / 4] |= cell[i / W][i % W] << (i % 4 * 2); for (int i = 0; i < NB; i++) { n.b[i].x = sh[i].x * 16; n.b[i].y = sh[i].y * 16; n.b[i].dir = sh[i].on ? sh[i].dir : 9; }
  n.ev = ev; n.round = roundN; n.over = st == OVER; n.map = mapN; mpSend(&n, sizeof n);
}
static void netGet() {
  if (host) { NetIn n; if (mpRecv(&n, sizeof n) == sizeof n) { inDir = min((int)n.dir, 4); if (n.fire != fireSeen) { fireSeen = n.fire; shoot(1); } } return; }
  Net n; if (mpRecv(&n, sizeof n) != sizeof n) return;
  if (n.round != roundN) { roundN = n.round; roundT = endT = 0; gFxClear(); for (Tank& t : tk) t.dead = 0; if (st == OVER && !n.over) st = PLAY; }
  for (int k = 0; k < 2; k++) { tk[k].x = n.x[k] / 16.0f; tk[k].y = n.y[k] / 16.0f; tk[k].dir = n.dir[k] & 3; tk[k].moving = n.dir[k] & 16; bool d = n.dir[k] & 8; if (d && !tk[k].dead) { tk[k].dead = 0.01f; boom(k); } wins[k] = n.s[k]; }
  for (int i = 0; i < W * H; i++) { uint8_t c = n.cell[i / 4] >> (i % 4 * 2) & 3; uint8_t& o = cell[i / W][i % W]; if (o && c < o && o < 3 && n.round == roundN && roundT > 0.3f) gBurst(i % W * 8 + 4, i / W * 8 + 4 + Y0, 6, 35, 0.35f); o = c; }
  for (int i = 0; i < NB; i++) { bool on = n.b[i].dir < 4; if (on && !sh[i].on) { buzTone(900, 8); buzTone(500, 10); } sh[i].on = on; sh[i].x = n.b[i].x / 16.0f; sh[i].y = n.b[i].y / 16.0f; sh[i].dir = n.b[i].dir & 3; }
}

// ── Малювання ───────────────────────────────────────────────────────────────
static void tank(int x, int y, int d, bool mine, int tr) {              // 7×7: гусениці біжать, корпус, башта, дуло; свій — суцільний, чужий — порожнистий
  bool hor = DX[d]; int fw = DX[d] + DY[d]; auto px = [&](int a, int b) { u8g2.drawPixel(hor ? x + a : x + b, hor ? y + b : y + a); };       // a — уздовж руху, b — упоперек
  for (int i = 0; i < 7; i++) if ((i + (fw > 0 ? 3 - tr : tr)) % 3) { px(i, 0); px(i, 6); }
  if (mine) u8g2.drawBox(hor ? x : x + 1, hor ? y + 1 : y, hor ? 7 : 5, hor ? 5 : 7); else u8g2.drawFrame(hor ? x : x + 1, hor ? y + 1 : y, hor ? 7 : 5, hor ? 5 : 7);
  if (mine) u8g2.setDrawColor(0); for (int i = 1; i < 4; i++) px(3 + fw * i, 3); px(3, 3); if (mine) { px(2, 2); px(2, 4); px(4, 2); px(4, 4); px(3 - fw, 3); } u8g2.setDrawColor(1);
  px(3 + fw * 4, 3); px(3 + fw * 5, 3);
}
static void arena() {
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int X = x * 8, Y = Y0 + y * 8; switch (cell[y][x]) {
    case 3: u8g2.drawFrame(X, Y, 8, 8); u8g2.drawFrame(X + 2, Y + 2, 4, 4); break;
    case 2: u8g2.drawBox(X, Y, 8, 7); u8g2.setDrawColor(0); u8g2.drawHLine(X, Y + 3, 8); u8g2.drawVLine(X + 3, Y, 3); u8g2.drawVLine(X + 6, Y + 4, 3); u8g2.setDrawColor(1); break;
    case 1: u8g2.drawBox(X + 1, Y, 2, 3); u8g2.drawBox(X + 5, Y + 1, 2, 2); u8g2.drawBox(X, Y + 4, 4, 3); u8g2.drawPixel(X + 6, Y + 5); break; } }
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); track += dt * 24; arena();
  for (int k = 0; k < 2; k++) if (!tk[k].dead) tank((int)roundf(tk[k].x), Y0 + (int)roundf(tk[k].y), tk[k].dir, k == me(), tk[k].moving ? (int)track % 3 : 0);
  if (roundT < 1.5f && (millis() / 150) & 1 && !tk[me()].dead) u8g2.drawRFrame((int)tk[me()].x - 2, Y0 + (int)tk[me()].y - 2, 11, 11, 2);                          // «це ти»
  for (Shell& s : sh) if (s.on) { u8g2.drawBox((int)s.x - (DX[s.dir] ? 1 : 0), Y0 + (int)s.y - (DY[s.dir] ? 1 : 0), DX[s.dir] ? 3 : 2, DY[s.dir] ? 3 : 2); }
  gFxDraw(dt); u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 128, 7); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(1, 6, "YOU"); const char* o = mode == ONLINE ? "FRIEND" : "BOT"; u8g2.drawStr(127 - u8g2.getStrWidth(o), 6, o);
  for (int i = 0; i < WIN; i++) { int a = wins[me()], b = wins[1 - me()]; if (i < a) u8g2.drawBox(17 + i * 6, 1, 4, 4); else u8g2.drawFrame(17 + i * 6, 1, 4, 4); int x = 122 - u8g2.getStrWidth(o) - i * 6; if (i < b) u8g2.drawBox(x - 1, 1, 4, 4); else u8g2.drawFrame(x - 1, 1, 4, 4); }
}
static void titleBack(float t, float dt) {
  if (t < 0.05f) { mapN = 0; loadMap(); } u8g2.drawHLine(0, 55, 128); int x = (int)fmodf(t * 26, 160) - 16; tank(x, 48, 1, true, (int)(t * 20) % 3); tank(x + 46 - (int)(sinf(t) * 8), 48, 1, false, (int)(t * 20) % 3);
  float b = fmodf(t, 1.6f); if (b < 0.35f) u8g2.drawBox(x + 9 + (int)(b * 90), 50, 3, 2); (void)dt;
}
static void stop() { if (mode == ONLINE) mpEnd(); st = TITLE; }

void run() {
  float dt = mode == ONLINE ? min(uiDt(), 0.05f) : gDt();
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) newGame(); else if (a == G_EXIT) { stop(); currentMode = MODE_GAMES; } return; }
  if (st == TITLE) {
    if (keyPressed(BTN_RIGHT)) { mode = (mode + 1) % MODES; audioEvent(SND_NAV); } if (keyPressed(BTN_LEFT)) { mode = (mode + MODES - 1) % MODES; audioEvent(SND_NAV); }
    GAct a = gTitle("TANKS", HINT[mode], 0, titleBack); if (a == G_EXIT) currentMode = MODE_GAMES; else if (a == G_PLAY) { keyConsumeAll(); if (mode == ONLINE) { mpLobbyOpen(MPG_TANKS); st = LOBBY; } else newGame(); }
    return;
  }
  if (st == LOBBY) { MpLobbyResult r = mpLobbyRun("Tanks online", host); if (r == MP_READY) { roundN = fireN = fireSeen = 0; inDir = 4; newGame(); if (!host) roundN = 0; } else if (r == MP_CANCEL) st = TITLE; return; }
  if (mode == ONLINE) { ev = 0; netGet(); if (!mpLinked()) { uiToast("Opponent left", nullptr, 1500); stop(); return; } }
  if (st == OVER) {
    if (mode == ONLINE) netSend(); int m = wins[me()], o = wins[1 - me()]; char n[24]; if (mode == ONLINE && !host) strcpy(n, "host starts again"); else snprintf(n, sizeof n, "score %d : %d", m, o);
    GAct a = gOver(m > o ? "YOU WIN!" : "YOU LOSE", m, 0, false, n); if (a == G_RESTART) { if (mode == ONLINE && !host) return; newGame(); } else if (a == G_EXIT) { stop(); keyConsumeAll(); } ledFlashUpdate(); return;
  }
  if (keyPressed(BTN_B)) { if (mode == ONLINE) { stop(); audioEvent(SND_BACK); } else { draw(0); gPauseOpen(); } return; }
  roundT += dt; for (Tank& t : tk) t.load -= dt;
  if (host || mode != ONLINE) {
    drive(0, myDir(), dt); if (keyDown(BTN_A)) shoot(0); if (mode == ONLINE) drive(1, inDir, dt); else bot(dt);
    bool d0 = tk[0].dead, d1 = tk[1].dead; shells(dt); if (tk[0].dead && !d0) boom(0); if (tk[1].dead && !d1) boom(1);
    if (tk[0].dead || tk[1].dead) { endT += dt; if (endT > 1.5f) { if (wins[0] >= WIN || wins[1] >= WIN) { draw(dt); st = OVER; if (wins[0] >= WIN) sndSpaceLevel(); else sndSpaceOver(); } else { mapN++; startRound(); } } }
  } else {
    static float fr = 0; fr -= dt; if (keyPressed(BTN_A) || (keyDown(BTN_A) && fr <= 0)) { fireN++; fr = 0.46f; }
    if (wins[0] >= WIN || wins[1] >= WIN) { endT += dt; if (endT > 1.5f) { draw(dt); st = OVER; if (wins[1] >= WIN) sndSpaceLevel(); else sndSpaceOver(); } }
  }
  if (mode == ONLINE) netSend();
  draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Tanks

// ── Точки входу для системи ─────────────────────────────────
void gameTanksReset() { if (Tanks::st != Tanks::TITLE) Tanks::stop(); Tanks::st = Tanks::TITLE; }
void gameTanksRun() { Tanks::run(); }
