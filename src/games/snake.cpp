// GameOS — гра SNAKE (на спільному рушії games/engine)
// Поле 31×13 клітин; логіка йде кроками, а малюється змійка між клітинами — тому рух плавний за будь-яких fps.
// Режими: класика, без стін, лабіринти, проти робота, вдвох на одній приставці (хрестовина проти A/B), вдвох на двох приставках.
#include "engine.h"
#include "../system/mp.h"
#include "snake_art.h"

namespace Snake {
static const int W = 31, H = 13, X0 = 3, Y0 = 11, N = W * H, HS_ADDR = 77; static const uint8_t HS_MAGIC = 0xA9;
enum Mode : uint8_t { CLASSIC, LOOP, MAZE, ROBOT, DUEL, ONLINE, MODES };
static const char* const MNAME[MODES] = {"Classic", "No walls", "Mazes", "vs Robot", "2 players", "Online"};
static const char* const MHINT[MODES] = {"A play   B exit", "A play   B exit", "A play   B exit", "first to 3 wins", "D-pad / A,B turn", "first to 3 wins"};
static const int8_t DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};       // вгору, вправо, вниз, вліво

struct Sn { int16_t c[N + 1]; int head, len, grow; int16_t gone; uint8_t dir, q[2], nq; bool dead; int cell(int i) const { return c[(head - i + N + 1) % (N + 1)]; } };
static Sn sn[2]; static uint8_t occ[N];                                 // 0 вільно, 1/2 змійка, 9 стіна; +16 — тут проковтнули їжу
static int food, star, eaten, wins[2], level; static float foodT, starT, acc, deadT, readyT, titleT; static uint8_t mode = CLASSIC, shownMode = 0; static float slide;
static uint32_t score, best[3]; static bool record, bestOk = false; static char msg[20];
enum St : uint8_t { TITLE, READY, PLAY, DEAD, OVER, LOBBY } static st = TITLE;
static bool host = true; static uint8_t me = 0, rounds = 0; static uint16_t steps = 0;      // me — котра змійка моя: у гостя друга

// Лабіринти: прямокутники x, y, ширина, висота (клітини); рядок 6 зліва завжди вільний — там старт
struct R4 { int8_t x, y, w, h; };
static const R4 MZ[6][6] = {
  {{8, 3, 15, 1}, {8, 9, 15, 1}},
  {{4, 2, 6, 1}, {21, 2, 6, 1}, {4, 10, 6, 1}, {21, 10, 6, 1}, {15, 4, 1, 5}},
  {{15, 0, 1, 5}, {15, 8, 1, 5}, {20, 6, 8, 1}, {3, 3, 7, 1}, {3, 9, 7, 1}},
  {{6, 0, 1, 5}, {12, 8, 1, 5}, {18, 0, 1, 5}, {24, 8, 1, 5}, {17, 8, 4, 1}},
  {{4, 3, 1, 2}, {4, 8, 1, 2}, {26, 3, 1, 7}, {10, 2, 11, 1}, {10, 10, 11, 1}, {15, 5, 1, 3}},
  {{0, 3, 11, 1}, {20, 3, 11, 1}, {0, 9, 11, 1}, {20, 9, 11, 1}, {14, 5, 3, 1}, {14, 7, 3, 1}},
};
static bool two() { return mode >= ROBOT; }
static float stepT() { return max(0.065f, 0.135f * powf(0.985f, two() ? eaten / 2 : eaten + level * 4)); }
static int px(int c) { return X0 + (c % W) * 4; }
static int py(int c) { return Y0 + (c / W) * 4; }
static int go(int c, int d) {                                           // сусідня клітина або -1 за стіною
  int x = c % W + DX[d], y = c / W + DY[d];
  if (mode == LOOP) { x = (x + W) % W; y = (y + H) % H; } else if (x < 0 || y < 0 || x >= W || y >= H) return -1;
  return y * W + x;
}
static int freeCell() { int n = 0, r = -1; for (int i = 0; i < N; i++) if (!occ[i] && i != food && i != star && random(++n) == 0) r = i; return r; }
static void saveBest() { if (two() || score <= best[mode]) return; best[mode] = score; record = true; gBestSave(HS_ADDR + mode * 5, HS_MAGIC, score); }

static void place(int k, int x, int y, int dir) {
  Sn& s = sn[k]; s = Sn(); s.head = 2; s.len = 3; s.dir = dir; for (int i = 0; i < 3; i++) { s.c[2 - i] = y * W + x - DX[dir] * i; occ[s.c[2 - i]] = k + 1; } s.gone = s.c[0];
}
static void startRound() {
  memset(occ, 0, sizeof occ); food = star = -1; acc = deadT = readyT = 0; gFxClear();
  if (mode == MAZE) for (const R4& r : MZ[level % 6]) for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) occ[(r.y + y) * W + r.x + x] = 9;
  sn[1] = Sn(); sn[1].dead = true;
  if (two()) { place(0, 5, 4, 1); place(1, W - 6, 8, 3); } else place(0, 5, 6, 1);
  food = freeCell(); foodT = 0; st = READY; rounds++; steps = 0;
}
static void newGame() { score = 0; eaten = level = wins[0] = wins[1] = 0; record = false; startRound(); sndSnakeStart(); }

static void turn(Sn& s, int d) {                                        // черга на два повороти: швидка «змійка» пальцями не губиться
  uint8_t last = s.nq ? s.q[s.nq - 1] : s.dir; if (s.nq >= 2 || d == last || ((d + 2) & 3) == last) return;
  s.q[s.nq++] = d; sndSnakeTurn();
}
// Робот: найкоротший шлях до їжі, а якщо його немає — туди, де більше місця
static void robot(Sn& s) {
  static int16_t* dist = nullptr; if (!dist && !(dist = (int16_t*)malloc(N * 4))) return; int16_t* const qu = dist + N;   // береться з купи лише тоді, коли граєш із роботом
  int best = -1, bd = 9999, broom = -1;
  auto flood = [&](int from) { int a = 0, b = 0; for (int i = 0; i < N; i++) dist[i] = -1; dist[from] = 0; qu[b++] = from; while (a < b) { int c = qu[a++]; for (int d = 0; d < 4; d++) { int n = go(c, d); if (n >= 0 && dist[n] < 0 && !occ[n]) { dist[n] = dist[c] + 1; qu[b++] = n; } } } return b; };
  for (int d = 0; d < 4; d++) {
    if (((d + 2) & 3) == s.dir) continue; int n = go(s.cell(0), d); if (n < 0 || (occ[n] && n != s.cell(s.len - 1))) continue;
    int room = flood(n), f = dist[food] >= 0 && room > s.len ? dist[food] + (random(100) < 6 ? 8 : 0) : 5000 - room;
    if (f < bd || (f == bd && room > broom)) { bd = f; best = d; broom = room; }
  }
  if (best >= 0 && best != s.dir) { s.q[0] = best; s.nq = 1; }
}

static void die(int who) {                                              // who: 0/1 — хто врізався, 2 — обоє
  const bool won = mode != DUEL && two() && who == !me; st = DEAD; deadT = 0; gShake(4); vibroGame(120); ledFlash(won ? 0 : 200, won ? 200 : 0, 0, 800); if (won) sndSnakeWin(); else sndSnakeDie(); saveBest();
  for (int k = 0; k < 2; k++) if (who == 2 || who == k) sn[k].dead = true;
  if (two() && who < 2) wins[1 - who]++;
}
static void eat(Sn& s, int k, int c) {
  char b[8];
  if (c == food) {
    if (s.len < 260) s.grow++; eaten++; int add = k ? 0 : 1; score += add; food = -1; food = freeCell(); foodT = 0; sndSnakeEat(); vibroGame(20); occ[c] |= 16;
    gBurst(px(c), py(c), 8, 35, 0.4f); gPop(px(c), py(c) - 3, "+1");
    if (!two() && eaten % 5 == 0 && star < 0) { star = freeCell(); starT = 7; }
    if (mode == MAZE && eaten % 10 == 0) { level++; score += 5; saveBest(); sndSnakeWin(); startRound(); }
  } else if (c == star) {
    int v = 2 + (int)starT; score += v; star = -1; occ[c] |= 16; snprintf(b, sizeof b, "+%d", v); gPop(px(c), py(c) - 3, b); gBurst(px(c), py(c), 16, 55, 0.6f); sndSnakeWin(); vibroGame(40);
  }
}
static void step() {
  int nx[2] = {-1, -1}; bool hit[2] = {false, false}; int cnt = two() ? 2 : 1;
  if (mode == ROBOT) robot(sn[1]);
  for (int k = 0; k < cnt; k++) { Sn& s = sn[k]; if (s.nq) { s.dir = s.q[0]; s.q[0] = s.q[1]; s.nq--; } nx[k] = go(s.cell(0), s.dir); }
  for (int k = 0; k < cnt; k++) { Sn& s = sn[k]; if (!s.grow) occ[s.cell(s.len - 1)] = 0; }                      // хвости звільняють клітини першими
  for (int k = 0; k < cnt; k++) hit[k] = nx[k] < 0 || occ[nx[k]];
  if (cnt == 2 && nx[0] == nx[1]) hit[0] = hit[1] = true;
  if (hit[0] || hit[1]) { for (int k = 0; k < cnt; k++) if (!sn[k].grow) occ[sn[k].cell(sn[k].len - 1)] = k + 1; die(hit[0] && hit[1] ? 2 : hit[0] ? 0 : 1); return; }
  for (int k = 0; k < cnt; k++) {
    Sn& s = sn[k]; s.gone = s.cell(s.len - 1); s.head = (s.head + 1) % (N + 1); s.c[s.head] = nx[k]; occ[nx[k]] = k + 1;
    if (s.grow) { s.grow--; s.len++; }
  }
  steps++;
  for (int k = 0; k < cnt && st == PLAY; k++) if (nx[k] == food || nx[k] == star) eat(sn[k], k, nx[k]);
  if (food < 0 && st == PLAY) food = freeCell();
}

// ── Дві приставки ───────────────────────────────────────────────────────────
// Рахує господар, гість шле лише свої повороти. Кожен пакет несе все поле, тож загублені нічого не псують: наступний усе виправить.
struct Net { uint16_t steps, food, len[2], head[2], gone[2]; uint8_t st, rounds, eaten, phase, wins[2], dead, dir[2], way[2][66]; };      // way — куди від голови йде тіло, по 2 біти на клітину
struct NetIn { uint8_t n, turn[6], again; };                            // останні шість поворотів, n — скільки їх було всього
static NetIn mine; static uint8_t seen; static uint32_t sentT;
static void netPut() {
  Net n = {}; n.st = st; n.rounds = rounds; n.eaten = eaten; n.steps = steps; n.food = food; n.phase = (uint8_t)(constrain(acc / stepT(), 0.0f, 1.0f) * 255);
  for (int k = 0; k < 2; k++) {
    const Sn& s = sn[k]; n.wins[k] = wins[k]; n.dead |= s.dead << k; n.len[k] = s.len; n.head[k] = s.cell(0); n.gone[k] = s.gone; n.dir[k] = s.dir;
    for (int i = 0; i + 1 < s.len; i++) for (int d = 0; d < 4; d++) if (go(s.cell(i), d) == s.cell(i + 1)) { n.way[k][i >> 2] |= d << (i & 3) * 2; break; }
  }
  mpSend(&n, sizeof n); sentT = millis();
}
static void netGet(const Net& n) {                                      // гість ставить поле таким, яким його бачить господар
  const int was = food; const bool ate = n.eaten != eaten && n.rounds == rounds; if (n.steps != steps || n.st != PLAY) acc = n.phase / 255.0f * stepT();
  if (n.rounds != rounds) { rounds = n.rounds; readyT = 0; memset(occ, 0, sizeof occ); gFxClear(); st = READY; }
  for (int i = 0; i < N; i++) occ[i] &= 16; if (ate && was >= 0) occ[was] |= 16; eaten = n.eaten; steps = n.steps; food = n.food < N ? n.food : -1;
  uint8_t keep[N]; memcpy(keep, occ, N); memset(occ, 0, N);
  for (int k = 0; k < 2; k++) {
    Sn& s = sn[k]; wins[k] = n.wins[k]; s.len = min<int>(n.len[k], 264); s.head = max(0, s.len - 1); s.dir = n.dir[k] & 3; s.gone = min<int>(n.gone[k], N - 1); int c = min<int>(n.head[k], N - 1);
    for (int i = 0; i < s.len; i++) { s.c[s.head - i] = c; occ[c] = (k + 1) | keep[c]; const int to = go(c, n.way[k][i >> 2] >> (i & 3) * 2 & 3); if (to >= 0) c = to; }
  }
  if (ate && was >= 0) { foodT = 0; sndSnakeEat(); vibroGame(20); gBurst(px(was), py(was), 8, 35, 0.4f); gPop(px(was), py(was) - 3, "+1"); }
  if (n.st == DEAD && st != DEAD) { die((n.dead & 3) == 3 ? 2 : n.dead >> 1 & 1); for (int k = 0; k < 2; k++) wins[k] = n.wins[k]; } else if (n.st == PLAY) st = PLAY; else if (n.st == READY && st == OVER) st = READY;
  for (int k = 0; k < 2; k++) sn[k].dead = n.dead >> k & 1;
}
static bool online() {                                                  // false — друга приставка зникла
  if (host) {
    NetIn in; if (mpRecv(&in, sizeof in) == sizeof in) { if ((uint8_t)(in.n - seen) > 6) seen = in.n - 6; for (; seen != in.n; seen++) turn(sn[1], in.turn[seen % 6] & 3); if (st == OVER && in.again == rounds) newGame(); }
    static uint16_t last = 0; if (steps != last || millis() - sentT > 24) { last = steps; netPut(); }
  } else { Net n; if (mpRecv(&n, sizeof n) == sizeof n) netGet(n); if (millis() - sentT > 20) { mpSend(&mine, sizeof mine); sentT = millis(); } }
  if (mpLinked()) return true; uiToast("Friend left", nullptr, 1500); mpEnd(); st = TITLE; titleT = 0; return false;
}

// ── Малювання ───────────────────────────────────────────────────────────────
// Відрізок «труби» від центра клітини a до b, пройдений від k0 до k1; на переході крізь край — дві половинки
static void tube(int a, int b, float k0, float k1, int r) {
  int dx = b % W - a % W, dy = b / W - a / W; bool wrap = abs(dx) > 1 || abs(dy) > 1; if (wrap) { if (abs(dx) > 1) dx = dx > 0 ? -1 : 1; if (abs(dy) > 1) dy = dy > 0 ? -1 : 1; }
  auto seg = [&](int x, int y) { int x0 = x + (int)roundf(dx * 4 * k0), x1 = x + (int)roundf(dx * 4 * k1), y0 = y + (int)roundf(dy * 4 * k0), y1 = y + (int)roundf(dy * 4 * k1);
    u8g2.drawBox(min(x0, x1) - r, min(y0, y1) - r, abs(x1 - x0) + 2 * r + 1, abs(y1 - y0) + 2 * r + 1); };
  seg(px(a), py(a)); if (wrap) seg(px(b) - dx * 4, py(b) - dy * 4);
}
static void drawSnake(int k, float f, int from) {
  const Sn& s = sn[k]; if (!s.len) return;
  for (int pass = 0; pass < (k != me ? 2 : 1); pass++) {                // чужа змійка — порожниста, щоб не сплутати
    u8g2.setDrawColor(pass ? 0 : 1); int r = pass ? 0 : 1;
    if (from == 0) tube(s.cell(1), s.cell(0), 0, f, r);
    for (int i = max(1, from); i + 1 < s.len; i++) tube(s.cell(i), s.cell(i + 1), 0, 1, r);
    if (s.gone != s.cell(s.len - 1) && from < s.len) tube(s.cell(s.len - 1), s.gone, 0, 1 - f, r);
  }
  u8g2.setDrawColor(1);
  for (int i = max(1, from); i < s.len; i++) { int c = s.cell(i); if (occ[c] & 16) u8g2.drawRBox(px(c) - 2, py(c) - 2, 5, 5, 1); }        // проковтнуте їде до хвоста
  if (from) return;
  int a = s.cell(1), b = s.cell(0), d = s.dir; if (go(a, d) != b) for (int i = 0; i < 4; i++) if (go(a, i) == b) d = i;
  float back = (1 - f) * 4; int x = (int)roundf(px(b) - DX[d] * back), y = (int)roundf(py(b) - DY[d] * back);
  u8g2.drawBox(x - 2, y - 1, 5, 3); u8g2.drawBox(x - 1, y - 2, 3, 5);
  bool closed = s.dead || millis() % 2600 < 110; u8g2.setDrawColor(0);
  if (!closed) { if (DX[d]) { u8g2.drawPixel(x + DX[d], y - 1); u8g2.drawPixel(x + DX[d], y + 1); } else { u8g2.drawPixel(x - 1, y + DY[d]); u8g2.drawPixel(x + 1, y + DY[d]); } }
  u8g2.setDrawColor(1);
  if (!s.dead && millis() % 900 < 160) for (int i = 3; i < 5; i++) u8g2.drawPixel(x + DX[d] * i, y + DY[d] * i);                         // язик
}
static void draw(float dt) {
  float f = st == PLAY ? constrain(acc / stepT(), 0.0f, 1.0f) : 1; char b[24];
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf);
  if (two()) { snprintf(b, sizeof b, "YOU %d", wins[me]); if (mode == DUEL) b[0] = 'P', b[1] = '1', memmove(b + 2, b + 3, strlen(b + 3) + 1); u8g2.drawStr(1, 6, b); snprintf(b, sizeof b, mode == DUEL ? "%d P2" : mode == ONLINE ? "%d FRIEND" : "%d BOT", wins[!me]); u8g2.drawStr(127 - u8g2.getStrWidth(b), 6, b); uiCenterStr(6, "first to 3"); }
  else {
    snprintf(b, sizeof b, "%lu", (unsigned long)score); u8g2.drawStr(1, 6, b); snprintf(b, sizeof b, "best %lu", (unsigned long)max(best[mode], score)); u8g2.drawStr(127 - u8g2.getStrWidth(b), 6, b);
    if (star >= 0) { u8g2.drawFrame(44, 1, 40, 5); u8g2.drawBox(45, 2, max(1, (int)(38 * starT / 7)), 3); }
    else if (mode == MAZE) { snprintf(b, sizeof b, "maze %d  %d/10", level + 1, eaten % 10); uiCenterStr(6, b); }
  }
  if (mode == LOOP) { for (int x = (int)(millis() / 90) % 4; x < 128; x += 4) { u8g2.drawHLine(x, 8, 2); u8g2.drawHLine(126 - x, 63, 2); } for (int y = 10; y < 62; y += 4) { u8g2.drawVLine(0, y, 2); u8g2.drawVLine(127, y, 2); } }
  else u8g2.drawFrame(0, 8, 128, 56);
  u8g2.setClipWindow(1, 9, 127, 63);
  for (int i = 0; i < N; i++) if (occ[i] == 9) { u8g2.drawBox(px(i) - 1, py(i) - 1, i % W + 1 < W && occ[i + 1] == 9 ? 4 : 3, i + W < N && occ[i + W] == 9 ? 4 : 3); }
  foodT += dt;
  if (food >= 0) { int x = px(food), y = py(food); if (foodT < 0.12f) u8g2.drawPixel(x, y); else { bool big = (millis() / 350) & 1; u8g2.drawBox(x - 1, y - 1, 3, 3); if (big || foodT < 0.3f) { u8g2.drawHLine(x - 2, y, 5); u8g2.drawVLine(x, y - 2, 5); } else u8g2.drawPixel(x + 1, y - 2); } }
  if (star >= 0 && (starT > 2 || (millis() / 100) & 1)) { int x = px(star), y = py(star), r = 2 + ((millis() / 160) & 1); u8g2.drawLine(x - r, y, x + r, y); u8g2.drawLine(x, y - r, x, y + r); u8g2.drawPixel(x - 1, y - 1); u8g2.drawPixel(x + 1, y - 1); u8g2.drawPixel(x - 1, y + 1); u8g2.drawPixel(x + 1, y + 1); }
  for (int k = 0; k < (two() ? 2 : 1); k++) {
    int from = 0; if (st == DEAD && sn[k].dead) { static int last = 0; from = (int)(max(0.0f, deadT - 0.35f) / 0.6f * sn[k].len); if (from > last && from <= sn[k].len) { int c = sn[k].cell(from - 1); gBurst(px(c), py(c), 4, 30, 0.45f); } last = from; }
    if (from < sn[k].len) drawSnake(k, f, from);
  }
  u8g2.setMaxClipWindow(); gFxDraw(dt);
}

static void blit(int x, int y, const uint8_t* s, int w, int h) { for (int c = 0; c < w; c++) for (int r = 0; r < h; r++) if (s[(r >> 3) * w + c] >> (r & 7) & 1) { int X = x + c, Y = y + r; if (X >= 0 && X < 128 && Y >= 0 && Y < 64) u8g2.drawPixel(X, Y); } }
static void title() {
  if (navJustEntered()) { titleT = 0; gFxClear(); } float dt = min(uiDt(), 0.05f); titleT += dt; char b[20];
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1);
  int gx = (int)roundf(-60 * (1 - easeOutCubic(min(1.0f, titleT * 2.5f)))), ty = (int)roundf(-44 * (1 - easeOutBack(constrain(titleT * 2 - 0.3f, 0.0f, 1.0f))));
  blit(gx, 0, millis() % 3400 < 160 ? msTitleSprite2 : msTitleSprite1, 52, 64); blit(62, ty, msTitleSprite, 56, 40);
  if (keyPressed(BTN_RIGHT) || keyPressed(BTN_DOWN)) { mode = (mode + 1) % MODES; slide = 1; audioEvent(SND_NAV); }
  if (keyPressed(BTN_LEFT) || keyPressed(BTN_UP)) { mode = (mode + MODES - 1) % MODES; slide = -1; audioEvent(SND_NAV); }
  animTo(slide, 0, 0.3f); int cy = 41; u8g2.setFont(u8g2_font_5x7_tr);
  u8g2.setClipWindow(66, cy, 121, cy + 9); int w = u8g2.getStrWidth(MNAME[mode]); u8g2.drawStr(94 - w / 2 + (int)(slide * 56), cy + 8, MNAME[mode]); u8g2.setMaxClipWindow();
  int nd = (millis() / 400) & 1; u8g2.drawTriangle(62 - nd, cy + 4, 65 - nd, cy + 1, 65 - nd, cy + 7); u8g2.drawTriangle(125 + nd, cy + 4, 122 + nd, cy + 1, 122 + nd, cy + 7);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (!two() && best[mode]) { snprintf(b, sizeof b, "best %lu", (unsigned long)best[mode]); uiCenterFit(94, 56, b, 66); } else if (two()) uiCenterFit(94, 56, mode == ROBOT ? "beat the robot" : mode == DUEL ? "one console" : "two consoles", 66);
  uiCenterFit(94, 63, MHINT[mode], 66); u8g2.sendBuffer();
  if (keyPressed(BTN_A)) { keyConsumeAll(); host = true; me = 0; if (mode == ONLINE) { mpLobbyOpen(MPG_SNAKE); st = LOBBY; } else { newGame(); u8g2.startTransition(0, 300); } } else if (keyPressed(BTN_B)) { audioEvent(SND_BACK); currentMode = MODE_GAMES; }
}
static void leave() { saveBest(); st = TITLE; titleT = 0; currentMode = MODE_GAMES; }

void run() {
  if (!bestOk) { for (int i = 0; i < 3; i++) best[i] = gBestLoad(HS_ADDR + i * 5, HS_MAGIC); uint8_t old = EEPROM.read(22); if (!best[0] && old != 255) best[0] = old; bestOk = true; }   // рекорд зі старих версій
  float dt = gDt();
  if (st == LOBBY) { const MpLobbyResult r = mpLobbyRun("Snake online", host); if (r == MP_READY) { me = !host; mine = NetIn(); seen = 0; newGame(); rounds = host; } else if (r == MP_CANCEL) { st = TITLE; titleT = 0; } return; }
  if (mode == ONLINE && st != TITLE && !online()) return;
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) newGame(); else if (a == G_EXIT) leave(); return; }
  if (st == TITLE) { title(); return; }
  if (st == OVER) { GAct a = gOver(msg, two() ? wins[me] : score, two() ? 0 : best[mode], record, two() ? "rounds won" : nullptr); if (a == G_RESTART) { if (host) newGame(); else mine.again = rounds; } else if (a == G_EXIT) { if (mode == ONLINE) mpEnd(); st = TITLE; titleT = 0; keyConsumeAll(); } ledFlashUpdate(); return; }
  if (st == READY || st == PLAY) {
    static const uint8_t K[4] = {BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT}; for (int d = 0; d < 4; d++) if (keyPressed(K[d])) { if (host) turn(sn[0], d); else { mine.turn[mine.n++ % 6] = d; sentT = 0; sndSnakeTurn(); } }
    bool pause = keyPressed(BTN_B);
    if (mode == DUEL) { pause = keyDown(BTN_A) && keyDown(BTN_B); Sn& s = sn[1]; int cur = s.nq ? s.q[s.nq - 1] : s.dir; if (!pause) { if (keyPressed(BTN_A)) turn(s, (cur + 3) & 3); else if (keyPressed(BTN_B)) turn(s, (cur + 1) & 3); } }
    if (pause && mode == ONLINE) { mpEnd(); st = TITLE; titleT = 0; audioEvent(SND_BACK); keyConsumeAll(); return; }
    if (pause) { draw(0); saveBest(); gPauseOpen(); return; }
  }
  if (st == READY) { readyT += dt; if (host && readyT > (two() ? 1.2f : 0.7f)) { st = PLAY; acc = stepT(); } }
  else if (st == PLAY) { if (star >= 0 && (starT -= dt) <= 0) star = -1; acc += dt; const float t = stepT(); if (host && acc >= t) { acc -= t; step(); } }
  else if (st == DEAD) {
    deadT += dt;
    if (deadT > 1.35f) {
      if (two() && wins[0] < 3 && wins[1] < 3) { if (host) { eaten = 0; startRound(); } }
      else { strlcpy(msg, !two() ? "GAME OVER" : mode == DUEL ? (wins[0] > wins[1] ? "PLAYER 1 WINS" : "PLAYER 2 WINS") : wins[me] > wins[!me] ? "YOU WIN!" : mode == ONLINE ? "FRIEND WINS" : "ROBOT WINS", sizeof msg); if (record || (two() && wins[me] > wins[!me])) sndSnakeWin(); draw(dt); st = OVER; }
    }
  }
  draw(dt);
  if (st == READY && mode == DUEL && !(wins[0] + wins[1])) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.setDrawColor(0); u8g2.drawBox(40, 51, 48, 8); u8g2.setDrawColor(1); uiCenterStr(57, "A+B: pause"); }      // A і B тут повертають другу змійку, тож пауза — обидві разом
  if (st == READY) { float k = easeOutBack(min(1.0f, readyT * 4)); int h = (int)(15 * k); u8g2.setDrawColor(0); u8g2.drawBox(34, 36 - h / 2, 60, h); u8g2.setDrawColor(1); u8g2.drawRFrame(34, 36 - h / 2, 60, max(3, h), 1); if (h > 11) { char b[16]; if (mode == MAZE) snprintf(b, sizeof b, "Maze %d", level + 1); else if (two()) snprintf(b, sizeof b, "Round %d", wins[0] + wins[1] + 1); else strcpy(b, "Ready?"); u8g2.setFont(UI_FONT); uiCenterStr(40, b); } }
  gPresent(dt); ledFlashUpdate();
}
} // namespace Snake

// ── Точки входу для системи ─────────────────────────────────
void gameSnakeReset() { if (Snake::mode == Snake::ONLINE && Snake::st != Snake::TITLE) mpEnd(); Snake::st = Snake::TITLE; Snake::titleT = 0; }
void gameSnakeRun() { Snake::run(); }
