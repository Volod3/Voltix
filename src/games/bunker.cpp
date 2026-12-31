// GameOS — гра BUNKER: стрілялка від першої особи (3D, лабіринт щоразу інший)
// ──────────────────────────────────────────────────────────────────────────────
// Стіни — кидання променів із текстурами, підлога — плитка в перспективі, вороги — тривимірні фігури з куль та циліндрів:
// вони повертаються, крокують і розсипаються, а не просто збільшуються, як картинка. Тіні — візерунок Баєра 4×4.
// ↑/↓ — іти, ←/→ — повертати, A — вогонь; утримувати B: ←/→ — боком, ↑ — інша зброя, ↓ — кругом, і видно карту; торкнути B — пауза.
// Дуель (←/→ на заставці): двоє в одному лабіринті по радіо, до семи перемог. Влучання рахує той, хто стріляв.
// Поверх: знайти ключ (з другого поверху), відчинити замкнені двері, стати в портал. Кожен четвертий поверх — бос.
#include "engine.h"
#include "../system/mp.h"

namespace Bunker {
static const int MW = 30, MH = 23, VH = 55, NE = 26, NI = 30, NB = 14, ND = 28, TX = 32, HS_ADDR = 490; static const uint8_t HS_MAGIC = 0xB3;
static const float F = 85, EYE = 0.42f;                       // фокус у пікселях і висота очей
enum Kind : uint8_t { K_GRUNT, K_IMP, K_EYE, K_BOSS, K_MED, K_SHELL, K_BUL, K_KEY, K_GUN, K_CHAIN, K_BARREL, K_PORTAL, K_FIRE };
enum Es : uint8_t { IDLE, CHASE, AIM, PAIN, DEAD };
struct En { float x, y, a, t, cd, walk; int16_t hp; uint8_t k, s; bool on; };
struct It { float x, y; uint8_t k; bool on; };
struct Ball { float x, y, vx, vy, life; bool on; };
struct Door { uint8_t x, y; float open, t; };
struct World { uint8_t map[MH][MW], dist[MH][MW], q[MH * MW][2]; uint16_t tex[5][TX * TX]; bool seen[MH][MW]; En e[NE]; It it[NI]; Ball b[NB]; Door d[ND]; float zb[128]; };
static World* w = nullptr;                                    // лише поки грають
static float px, py, pa, vx, vy, va, bob, hurt, flash, recoil, cool, faceT, fieldT, cardT, downT, playT; static int hp, shells, bullets, gun, nD, level, kills, total; static bool has[3], key, boss, bOnly;
static uint32_t score, best; static bool bestOk = false, record;
enum St : uint8_t { TITLE, CARD, PLAY, DYING, OVER, LOBBY, WAIT } static st = TITLE;
// ── Дуель ────────────────────────────────────────────────────────────────────
struct Pk { uint8_t match, st, gun, deaths, fires, shield; int8_t hp; uint8_t pad; uint16_t seed, dealt; int16_t x, y, a; uint32_t taken; };      // усе — «скільки всього», тож загублений пакет нічого не псує
static bool duel = false, host = false, duelSel = false, youOk = false; static Pk you; static uint8_t match = 0, deaths, fires, seenFires; static uint16_t seed16, dealt, seenDealt; static float backT[NI], shield, netT; static uint8_t rooms[12][2], nRooms = 0; static const int WINS = 7;
static uint32_t rs = 0; static int R(int n) { if (!duel) return random(n); if (n <= 0) return 0; rs = rs * 1664525u + 1013904223u; return (int)((rs >> 12) % (uint32_t)n); } static int R(int a, int b) { return a + R(b - a); }      // у дуелі рівень залежить лише від числа, яке вигадав хазяїн

static float rnd(float a, float b) { return a + (b - a) * (random(1000) / 1000.0f); }
static float wrap(float a) { while (a > 3.14159f) a -= 6.28318f; while (a < -3.14159f) a += 6.28318f; return a; }

// ── Точки ────────────────────────────────────────────────────────────────────
static const uint8_t BAY[4][4] = {{8, 136, 40, 168}, {200, 72, 232, 104}, {56, 184, 24, 152}, {248, 120, 216, 88}};
static uint8_t* fb;
static inline int tone(int v) { return v > 215 ? 255 : v < 20 ? 0 : ((v + 20) >> 5) << 5; }      // вісім чистих відтінків замість шуму
static inline void put(int x, int y, int v) { uint8_t& c = fb[(y >> 3) * 128 + x]; const uint8_t m = 1 << (y & 7); if (v > BAY[y & 3][x & 3]) c |= m; else c &= ~m; }

// ── Текстури: малює код, у прошивці вони не займають місця ───────────────────
static void textures() {
  for (int y = 0; y < TX; y++) for (int x = 0; x < TX; x++) {
    const int i = y * TX + x, h = (x * 7 + y * 13 + (x * y) % 11) % 23;
    { const int r = y / 8, bx = (x + (r & 1) * 8) % 16; w->tex[0][i] = y % 8 == 7 || bx == 15 ? 0 : y % 8 == 0 || bx == 0 ? 330 : (r * 5 + (x + (r & 1) * 8) / 16 * 3) % 4 == 0 ? 190 : 250; }                                     // цегла
    { const int ax = x % 16, ay = y % 16; const bool rv = (ax == 2 || ax == 13) && (ay == 2 || ay == 13); w->tex[1][i] = ax == 0 || ay == 0 ? 0 : rv ? 20 : ax == 1 || ay == 1 ? 340 : ax + ay > 22 ? 130 : 215; }      // метал із заклепками
    { const int cx = x < 20 ? x : x - 20, cw = x < 20 ? 20 : 12, ry = (y + (x < 20 ? 0 : 6)) % 16; w->tex[2][i] = cx == 0 || ry == 0 ? 0 : cx == 1 || ry == 1 ? 330 : cx == cw - 1 || ry == 15 ? 100 : h == 3 ? 90 : 235; }      // камінь
    { const int ax = x % 8; w->tex[3][i] = y < 3 || y > 28 ? (ax < 4 ? 330 : 40) : y == 3 || y == 28 ? 0 : y > 12 && y < 18 ? (y == 13 || y == 17 ? 0 : x % 16 < 11 ? 400 : 60) : ax == 0 ? 20 : ax < 3 ? 280 : 150; }      // ребристі щити зі смугою світла
    { const bool rim = x < 2 || x > 29 || y < 2 || y > 29, mid = x > 14 && x < 17, bar = y > 12 && y < 19; w->tex[4][i] = mid ? 0 : rim ? 340 : bar ? (((x + y) >> 2) & 1 ? 400 : 0) : x % 4 == 0 ? 60 : 180; }     // двері
  }
}

// ── Карта: кімнати за сіткою, коридори деревом, трохи обхідних шляхів ────────
static bool solid(int x, int y) { return x < 0 || y < 0 || x >= MW || y >= MH || (w->map[y][x] > 0 && w->map[y][x] < 8); }
static int doorAt(int x, int y) { for (int i = 0; i < nD; i++) if (w->d[i].x == x && w->d[i].y == y) return i; return -1; }
static bool blocked(float x, float y, float r) {
  for (int k = 0; k < 4; k++) { const int cx = (int)(x + (k & 1 ? r : -r)), cy = (int)(y + (k & 2 ? r : -r)); if (solid(cx, cy)) return true; if (w->map[cy][cx] >= 8 && w->d[max(0, doorAt(cx, cy))].open < 0.75f) return true; }
  return false;
}
static void item(float x, float y, uint8_t k) { for (auto& i : w->it) if (!i.on) { i.x = x; i.y = y; i.k = k; i.on = true; return; } }
static void enemy(float x, float y, uint8_t k) { static const int16_t HP[4] = {30, 60, 45, 420}; for (auto& e : w->e) if (!e.on) { memset(&e, 0, sizeof e); e.x = x; e.y = y; e.k = k; e.hp = HP[k] + (k == K_BOSS ? level * 15 : level * 2); e.a = rnd(-3, 3); e.cd = rnd(0.5f, 1.5f); e.on = true; total++; return; } }
static void field(int sx, int sy) {                            // відстань у клітинах до гравця: за нею вороги знаходять дорогу
  memset(w->dist, 255, sizeof w->dist); int h = 0, t = 0; w->dist[sy][sx] = 0; w->q[t][0] = sx; w->q[t++][1] = sy;
  while (h < t) { const int x = w->q[h][0], y = w->q[h++][1]; for (int k = 0; k < 4; k++) { const int a = x + (k == 0) - (k == 1), b = y + (k == 2) - (k == 3); if (solid(a, b) || w->dist[b][a] != 255 || w->map[b][a] == 9 || w->dist[y][x] > 250) continue; w->dist[b][a] = w->dist[y][x] + 1; w->q[t][0] = a; w->q[t++][1] = b; } }
}
static void build() {
  const int gx = level < 2 ? 3 : 4, gy = level < 4 ? 2 : 3, n = gx * gy; memset(w->map, 1, sizeof w->map); memset(w->seen, 0, sizeof w->seen); memset(w->e, 0, sizeof w->e); memset(w->it, 0, sizeof w->it); memset(w->b, 0, sizeof w->b); nD = total = kills = 0; key = false; boss = !duel && level % 4 == 0; if (duel) rs = seed16 * 2654435761u + 77;
  uint8_t x0[12], x1[12], y0[12], y1[12], par[12], dep[12], deg[12] = {0}; bool in[12] = {false};
  for (int i = 0; i < n; i++) { const int cx = 4 + i % gx * 7, cy = 4 + i / gx * 7; x0[i] = cx - R(1, 3); x1[i] = cx + R(1, 4); y0[i] = cy - R(1, 3); y1[i] = cy + R(1, 4); for (int y = y0[i]; y <= y1[i]; y++) for (int x = x0[i]; x <= x1[i]; x++) w->map[y][x] = 0; }
  const int first = R(n); in[first] = true; par[first] = first; dep[first] = 0;
  static uint8_t ea[24], eb[24]; int ne = 0;                   // випадкове дерево
  for (int left = n - 1, guard = 0; left && guard < 4000; guard++) { const int i = R(n), k = R(4), c = i % gx + (k == 0) - (k == 1), r = i / gx + (k == 2) - (k == 3); if (!in[i] || c < 0 || r < 0 || c >= gx || r >= gy) continue; const int j = r * gx + c; if (in[j]) continue; in[j] = true; par[j] = i; dep[j] = dep[i] + 1; deg[i]++; deg[j]++; ea[ne] = i; eb[ne++] = j; left--; }
  int last = first; for (int i = 0; i < n; i++) if (dep[i] > dep[last]) last = i;                  // портал — найдалі від входу; ця кімната має лише одні двері
  int kr = first; { int bestK = -1; for (int i = 0; i < n; i++) if (i != last && i != first) { const int s = (deg[i] == 1) * 10 + dep[i]; if (s > bestK) { bestK = s; kr = i; } } }
  for (int k = 0; k < 3; k++) { const int i = R(n), j = R(2) ? i + 1 : i + gx; if (j >= n || i == last || j == last || (j == i + 1 && j % gx == 0) || par[i] == j || par[j] == i || ne >= 20) continue; bool dup = false; for (int q = 0; q < ne; q++) dup |= ea[q] == i && eb[q] == j; if (!dup) { ea[ne] = i; eb[ne++] = j; } }
  for (int q = 0; q < ne; q++) {
    int a = ea[q], b = eb[q]; const bool lock = !duel && level > 1 && (a == last || b == last); if (a > b) { const int t = a; a = b; b = t; } const bool hz = b == a + 1; const int cx = 4 + a % gx * 7, cy = 4 + a / gx * 7;
    int from = hz ? x1[a] + 1 : y1[a] + 1, to = hz ? x0[b] - 1 : y0[b] - 1; for (int c = from; c <= to; c++) w->map[hz ? cy : c][hz ? c : cx] = 0;
    const int at = R(2) && !lock ? to : lock ? (b == last ? to : from) : from; if (nD < ND) { const int dx = hz ? at : cx, dy = hz ? cy : at; w->map[dy][dx] = lock ? 9 : 8; w->d[nD++] = {(uint8_t)dx, (uint8_t)dy, 0, 0}; }
  }
  for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) if (w->map[y][x] == 1) w->map[y][x] = 1 + ((x / 7) * 3 + (y / 7) * 5 + level) % 4;      // у кожної частини поверху свої стіни
  for (int i = 0; i < n; i++) if (i != first && x1[i] - x0[i] > 3 && y1[i] - y0[i] > 3 && R(3)) { w->map[y0[i] + 1][x0[i] + 1] = w->map[y1[i] - 1][x1[i] - 1] = 2; if (R(2)) w->map[y0[i] + 1][x1[i] - 1] = w->map[y1[i] - 1][x0[i] + 1] = 2; }      // колони
  px = 4.5f + first % gx * 7; py = 4.5f + first / gx * 7; vx = vy = va = 0; pa = 0;
  for (int q = 0; q < ne; q++) if (ea[q] == first || eb[q] == first) { const int o = ea[q] == first ? eb[q] : ea[q]; pa = atan2f(o / gx - first / gx, o % gx - first % gx); break; }      // дивимось на двері
  nRooms = n; for (int i = 0; i < n; i++) { rooms[i][0] = 4 + i % gx * 7; rooms[i][1] = 4 + i / gx * 7; }
  if (!duel) item(4.5f + last % gx * 7, 4.5f + last / gx * 7, K_PORTAL); if (!duel && level > 1) item(4.5f + kr % gx * 7, 4.5f + kr / gx * 7, K_KEY);
  auto spot = [&](int i, float& x, float& y) { for (int t = 0; t < 40; t++) { x = R(x0[i], x1[i] + 1) + 0.5f; y = R(y0[i], y1[i] + 1) + 0.5f; if (solid((int)x, (int)y)) continue; bool busy = false; for (auto& e : w->e) busy |= e.on && fabsf(e.x - x) + fabsf(e.y - y) < 0.8f; for (auto& t2 : w->it) busy |= t2.on && fabsf(t2.x - x) + fabsf(t2.y - y) < 0.8f; if (!busy) return true; } return false; };
  float x, y;
  if (duel) for (int i = 0; i < n; i++) { if (spot(i, x, y)) item(x, y, i % 3 == 0 ? K_GUN : i % 3 == 1 ? K_MED : K_CHAIN); if (spot(i, x, y)) item(x, y, R(3) ? K_SHELL : K_MED); if (R(2) && spot(i, x, y)) item(x, y, K_BARREL); if (R(2) && spot(i, x, y)) item(x, y, K_BUL); }
  else for (int i = 0; i < n; i++) if (i != first) {
    int m = 1 + R(1 + min(3, (level + 1) / 2)); if (i == last && boss) { m = 1; if (spot(i, x, y)) enemy(x, y, K_BOSS); }
    for (; m > 0 && total < NE - 1; m--) if (spot(i, x, y)) { const int r = R(100); enemy(x, y, level > 2 && r < 14 + level * 3 ? K_EYE : r < 25 + level * 8 ? K_IMP : K_GRUNT); }
    if (R(100) < 45 && spot(i, x, y)) item(x, y, K_MED); if (R(100) < 60 && spot(i, x, y)) item(x, y, has[2] && R(2) ? K_BUL : K_SHELL); if (R(100) < 35 && spot(i, x, y)) item(x, y, K_BARREL);
  }
  if (!duel && level > 1 && !has[1] && spot(kr, x, y)) item(x, y, K_GUN); if (!duel && level > 3 && !has[2] && spot(kr, x, y)) item(x, y, K_CHAIN);
  if (duel && !host) { px = 4.5f + last % gx * 7; py = 4.5f + last / gx * 7; }
  field((int)px, (int)py); fieldT = 0; playT = 0;
#if defined(GAMEOS_EMU)
  if (const char* s = getenv("BUNKER_SHOW")) { memset(w->map, 1, sizeof w->map); for (int y = 8; y < 15; y++) for (int x = 3; x < 14; x++) w->map[y][x] = 0; px = 4.5f; py = 11.5f; pa = 0; memset(w->e, 0, sizeof w->e); memset(w->it, 0, sizeof w->it); int i = 0; for (const char* c = s; *c; c++, i++) if (*c != ' ') { const float X = 6.1f + (i / 3) * 1.2f, Y = 10.6f + (i % 3) * 0.9f; if (*c < '4') enemy(X, Y, *c - '0'); else item(X, Y, *c - '0'); } for (auto& e : w->e) e.s = PAIN, e.t = -99, e.a = 3.14f; }
#endif
}

// ── Кидання променів ─────────────────────────────────────────────────────────
static float bobY() { return sinf(bob) * 1.4f; }
static float light(float d) { return (1.0f + flash * 0.8f) / (1 + d * d * 0.055f); }
static void walls() {
  const float ca = cosf(pa), sa = sinf(pa), hz = VH / 2.0f + bobY(), K = F * EYE; const uint32_t now = millis(); (void)now;
  float rowD[VH]; uint8_t rowB[VH]; for (int y = 0; y < VH; y++) { const float r = y - hz + 0.5f; rowD[y] = r > 0.4f ? K / r : 0; rowB[y] = rowD[y] > 0 ? (uint8_t)min(120.0f, 105 * light(rowD[y])) : 0; }
  int lastC = -1, lastS = -1;
  for (int x = 0; x < 128; x++) {
    const float cam = (x - 63.5f) / F, rx = ca - sa * cam, ry = sa + ca * cam; int mx = (int)px, my = (int)py; const float dx = fabsf(rx) < 1e-5f ? 1e5f : fabsf(1 / rx), dy = fabsf(ry) < 1e-5f ? 1e5f : fabsf(1 / ry);
    const int sx = rx < 0 ? -1 : 1, sy = ry < 0 ? -1 : 1; float tx = (rx < 0 ? px - mx : mx + 1 - px) * dx, ty = (ry < 0 ? py - my : my + 1 - py) * dy, d = 0, u = 0; int side = 0, t = 0;
    for (int k = 0; k < 60; k++) {
      if (tx < ty) { d = tx; tx += dx; mx += sx; side = 0; } else { d = ty; ty += dy; my += sy; side = 1; }
      if ((unsigned)mx >= (unsigned)MW || (unsigned)my >= (unsigned)MH) { t = 1; break; } w->seen[my][mx] = true; t = w->map[my][mx]; if (!t) continue;
      if (t < 8) break;
      const int di = doorAt(mx, my); const float o = di < 0 ? 0 : w->d[di].open, dd = d + (side ? dy : dx) * 0.5f; if (dd > (side ? tx : ty)) { t = 0; continue; }      // двері стоять посеред клітини
      float q = side ? px + rx * dd : py + ry * dd; q -= floorf(q); if (q < o) { t = 0; continue; } u = q - o; d = dd; break;
    }
    if (t < 8) { u = side ? px + rx * d : py + ry * d; u -= floorf(u); } if (d < 0.05f) d = 0.05f; w->zb[x] = d;
    const float h = K / d, top = hz - h, bot = hz + h; const int y0 = max(0, (int)ceilf(top)), y1 = min(VH, (int)ceilf(bot)), tu = (int)(u * TX) & (TX - 1); const uint16_t* tx8 = w->tex[t >= 8 ? 4 : (t - 1) & 3]; const float b = min(1.3f, light(d) * (side ? 0.72f : 1.0f)); const int bi = (int)(b * 256);
    const float dv = TX / (2 * h); float v = (y0 - top) * dv; const int cell = my * MW + mx; const bool edge = lastC >= 0 && (cell != lastC && (side != lastS || fabsf(w->zb[x - 1] - d) > 0.35f)); lastC = cell; lastS = side; const bool lockD = t == 9;
    const int bx = x & 3; uint64_t col = 0; for (int y = y0; y < y1; y++, v += dv) { int c = tx8[((int)v & (TX - 1)) * TX + tu] * bi >> 8; if (lockD && ((int)v == 6 || (int)v == 25)) c = 255; if (tone(c) > BAY[y & 3][bx]) col |= 1ull << y; }
    if (edge) col = 0;                                        // темна риска на куті: форма читається одразу
    for (int y = max(y1, (int)hz + 1); y < VH; y++) { const float fx = px + rx * rowD[y], fy = py + ry * rowD[y]; const int c = ((int)floorf(fx * 2) + (int)floorf(fy * 2)) & 1 ? rowB[y] : rowB[y] >> 3; if (c > BAY[y & 3][bx]) col |= 1ull << y; }
    uint8_t* p = fb + x; for (int g = 0; g < 7; g++, p += 128, col >>= 8) *p = col & 255;
  }
}

// ── Фігури з простих тіл ─────────────────────────────────────────────────────
enum Body : uint8_t { BALL, TUBE, BOX, GLOW, RING, CROSS };
static void body(float cx, float cy, float rx, float ry, uint8_t kind, int base, float d) {      // d — відстань: стіна ближче — не малюємо
  if (rx < 0.4f || ry < 0.4f) { rx = max(rx, 0.5f); ry = max(ry, 0.5f); }
  const int x0 = max(0, (int)floorf(cx - rx)), x1 = min(127, (int)ceilf(cx + rx)), y0 = max(0, (int)floorf(cy - ry)), y1 = min(VH - 1, (int)ceilf(cy + ry)); const float ix = 1 / rx, iy = 1 / ry, rim = min(rx, ry) > 3 ? 1 - 1.1f * max(ix, iy) : 2; const float rim2 = rim * rim;
  for (int x = x0; x <= x1; x++) {
    if (d > w->zb[x]) continue; const float nx = (x - cx) * ix; if (fabsf(nx) > 1) continue;
    for (int y = y0; y <= y1; y++) {
      const float ny = (y - cy) * iy; if (fabsf(ny) > 1) continue; int v;
      if (kind == TUBE) { v = fabsf(nx) > rim ? 0 : (int)(base * (0.25f + 0.95f * (1 - (nx + 0.35f) * (nx + 0.35f)))); if (ny < -0.86f) v = 255; }
      else if (kind == BOX || kind == CROSS) { v = fabsf(nx) > rim || fabsf(ny) > rim ? 0 : base - (int)(ny * 30); if (kind == CROSS) { const float a = fabsf(nx), b = fabsf(ny); if ((a < 0.22f && b < 0.7f) || (b < 0.25f && a < 0.6f)) v = 0; } }
      else {
        const float r = nx * nx + ny * ny; if (r > 1) continue;
        if (kind == GLOW) v = (int)(300 - r * 230); else if (kind == RING) { if (r < 0.5f) { if (r > 0.42f) put(x, y, 0); else if (((int)(atan2f(ny, nx) * 5 + r * 14 - millis() * 0.008f)) & 1) put(x, y, 120); continue; } v = 255; }
        else if (r > rim2) v = 0; else { const float l = -nx * 0.42f - ny * 0.6f + (1 - r * 0.62f) * 0.68f; v = l > 0.42f ? base * 5 / 4 : l > 0.12f ? base * 5 / 8 : base / 4; }
      }
      put(x, y, tone(v));
    }
  }
}
struct P { int8_t x, y, z; uint8_t rx, ry, kind, base, tag; };   // соті частки клітини; tag: 1/2 — ноги, 3/4 — руки, 5 — щупальце
static const P M_GRUNT[] = {{-8, 11, 0, 7, 12, BALL, 170, 1}, {8, 11, 0, 7, 12, BALL, 170, 2}, {0, 33, 0, 14, 16, BALL, 230, 0}, {0, 24, 10, 12, 2, BOX, 0, 0}, {-17, 35, 4, 6, 11, BALL, 200, 3}, {17, 35, 4, 6, 11, BALL, 200, 4}, {0, 56, 1, 11, 11, BALL, 250, 0}, {0, 63, 2, 12, 6, BALL, 120, 0}, {-4, 55, 13, 2, 3, BOX, 0, 0}, {4, 55, 13, 2, 3, BOX, 0, 0}, {0, 48, 12, 4, 1, BOX, 0, 0}, {10, 34, 20, 4, 5, BALL, 120, 4}};
static const P M_IMP[] = {{-9, 13, 0, 7, 14, BALL, 150, 1}, {9, 13, 0, 7, 14, BALL, 150, 2}, {0, 38, 0, 18, 17, BALL, 190, 0}, {0, 36, 11, 9, 9, BALL, 255, 0}, {-22, 42, 3, 6, 14, BALL, 180, 3}, {22, 42, 3, 6, 14, BALL, 180, 4}, {0, 62, 3, 13, 11, BALL, 200, 0}, {-12, 75, 1, 3, 10, BALL, 255, 0}, {12, 75, 1, 3, 10, BALL, 255, 0}, {-5, 64, 16, 3, 3, BOX, 0, 0}, {5, 64, 16, 3, 3, BOX, 0, 0}, {0, 55, 15, 7, 2, BOX, 0, 0}};
static const P M_EYE[] = {{-13, 24, 0, 5, 12, BALL, 170, 5}, {13, 24, 0, 5, 12, BALL, 170, 5}, {0, 20, 6, 5, 13, BALL, 200, 5}, {0, 20, -6, 5, 12, BALL, 140, 5}, {0, 47, 0, 23, 22, BALL, 250, 0}, {0, 47, 19, 11, 12, BALL, 130, 0}, {0, 47, 23, 5, 9, BOX, 0, 0}, {-4, 53, 25, 2, 2, GLOW, 255, 0}, {0, 67, 6, 15, 4, BALL, 110, 0}};
static const P M_MED[] = {{0, 9, 0, 11, 9, CROSS, 235, 0}}, M_SHELL[] = {{-5, 6, 0, 2, 6, TUBE, 200, 0}, {0, 6, 0, 2, 6, TUBE, 200, 0}, {5, 6, 0, 2, 6, TUBE, 200, 0}}, M_BUL[] = {{0, 7, 0, 10, 7, BOX, 90, 0}, {0, 8, 1, 7, 2, BOX, 255, 0}};
static const P M_KEY[] = {{0, 32, 0, 6, 7, RING, 255, 0}, {0, 19, 0, 2, 8, BOX, 255, 0}, {3, 14, 0, 3, 2, BOX, 255, 0}}, M_GUN[] = {{0, 12, 0, 18, 3, BOX, 220, 0}, {-12, 8, 1, 5, 4, BALL, 130, 0}}, M_CHAIN[] = {{3, 12, 0, 16, 5, BOX, 200, 0}, {-10, 9, 1, 7, 7, BALL, 130, 0}, {3, 12, 2, 13, 1, BOX, 0, 0}};
static const P M_BARREL[] = {{0, 17, 0, 12, 17, TUBE, 190, 0}, {0, 17, 3, 11, 2, BOX, 0, 0}, {0, 25, 3, 11, 1, BOX, 0, 0}}, M_PORTAL[] = {{0, 34, 0, 24, 32, RING, 255, 0}}, M_FIRE[] = {{0, 0, 0, 9, 9, GLOW, 255, 0}};
#define MDL(a) {a, sizeof a / sizeof a[0]}
static const struct { const P* p; uint8_t n; } MD[] = {MDL(M_GRUNT), MDL(M_IMP), MDL(M_EYE), MDL(M_IMP), MDL(M_MED), MDL(M_SHELL), MDL(M_BUL), MDL(M_KEY), MDL(M_GUN), MDL(M_CHAIN), MDL(M_BARREL), MDL(M_PORTAL), MDL(M_FIRE)};
// sx, fy — середина й підлога на екрані, s — пікселів на клітину, a — куди фігура повернута відносно глядача (0 — обличчям), f — скільки світла
static void model(uint8_t k, float sx, float fy, float s, float a, float d, float f, float walk, float lift, float fall, bool white) {
  const P* p = MD[k].p; const int n = MD[k].n; float z[12]; uint8_t o[12]; const float c = cosf(a), q = sinf(a), g = k == K_BOSS ? 1.22f : 1, kx = s * g / 100; const bool alive = k <= K_BOSS;
  for (int i = 0; i < n; i++) { z[i] = alive ? p[i].z * c - p[i].x * q : i; o[i] = i; int j = i; const uint8_t t = o[i]; while (j && z[o[j - 1]] > z[t]) { o[j] = o[j - 1]; j--; } o[j] = t; }
  for (int m = 0; m < n; m++) {
    const P& b = p[o[m]]; float x = b.x, y = b.y, zz = b.z; int base = (int)(b.base * f);
    if (b.tag == 1 || b.tag == 2) { const float sw = sinf(walk + (b.tag == 2 ? 3.14f : 0)); zz += sw * 9; y += max(0.0f, sw) * 5; } else if (b.tag == 5) { x += sinf(walk * 0.7f + b.x) * 3; y += cosf(walk * 0.6f + b.z) * 2; } else if (b.tag) { const float sw = sinf(walk + (b.tag == 3 ? 3.14f : 0)); zz += sw * 6 + lift * 10; y += lift * 16; }
    if (alive) y += fabsf(sinf(walk)) * 2; if (k == K_EYE) y += sinf(walk * 0.5f) * 4;
    float ry = b.ry; if (fall > 0) { const float r = fall * fall; x += (b.x + (o[m] % 3 - 1) * 8) * fall; y = max(4.0f, y * (1 - r) + sinf(fall * 3.1f) * 10); ry = max(2.5f, ry * (1 - fall * 0.7f)); }
    const float X = alive ? x * c + zz * q : x; if (b.kind == GLOW || b.kind == RING) base = 255; body(sx + X * kx, fy - y * kx, b.rx * kx, ry * kx, white && base ? (uint8_t)GLOW : b.kind, base, d - 0.05f);
  }
}
static bool project(float x, float y, float& sx, float& d) { const float dx = x - px, dy = y - py; d = dx * cosf(pa) + dy * sinf(pa); if (d < 0.15f) return false; sx = 63.5f + (dy * cosf(pa) - dx * sinf(pa)) * F / d; return sx > -60 && sx < 188; }

static void things() {                                        // усе, що не стіни: від далекого до близького
  struct R { float d, sx; uint8_t t, i; }; static R r[NE + NI + NB]; int n = 0; float sx, d; const float hz = VH / 2.0f + bobY(); const uint32_t now = millis();
  for (int i = 0; i < NE; i++) if (w->e[i].on && project(w->e[i].x, w->e[i].y, sx, d)) r[n++] = {d, sx, 0, (uint8_t)i};
  for (int i = 0; i < NI; i++) if (w->it[i].on && project(w->it[i].x, w->it[i].y, sx, d)) r[n++] = {d, sx, 1, (uint8_t)i};
  for (int i = 0; i < NB; i++) if (w->b[i].on && project(w->b[i].x, w->b[i].y, sx, d)) r[n++] = {d, sx, 2, (uint8_t)i};
  for (int i = 1; i < n; i++) { const R t = r[i]; int j = i; while (j && r[j - 1].d < t.d) { r[j] = r[j - 1]; j--; } r[j] = t; }
  for (int i = 0; i < n; i++) {
    const float s = F / r[i].d, fy = hz + s * EYE, f = min(1.15f, 0.25f + light(r[i].d));
    if (!r[i].t) { const En& e = w->e[r[i].i]; const float rel = wrap(e.a - atan2f(py - e.y, px - e.x)); model(e.k, r[i].sx, fy, s, rel, r[i].d, f, e.walk, e.s == AIM ? min(1.0f, e.t * 4) : 0, e.s == DEAD ? min(1.0f, e.t * 2.2f) : 0, (e.s == PAIN && e.t >= 0 && e.t < 0.07f) || (duel && you.shield)); }
    else if (r[i].t == 1) { const It& t = w->it[r[i].i]; const bool fl = t.k == K_KEY; model(t.k, r[i].sx, fy - (fl ? (sinf(now * 0.004f) * 4 + 5) * s / 100 : 0), s, 0, r[i].d, max(f, 0.6f), 0, 0, 0, false); }
    else { const float p = 1 + 0.25f * sinf(now * 0.03f + i); model(K_FIRE, r[i].sx, hz + s * 0.02f, s * p, 0, r[i].d, 1, 0, 0, 0, false); }
  }
}

// ── Зброя в руках ────────────────────────────────────────────────────────────
static void weapon() {
  for (float& z : w->zb) z = 9; const float x = 64 + sinf(bob * 0.5f) * 3 + va * -2, y = VH + 3 + fabsf(cosf(bob * 0.5f)) * 2 + recoil * 5 + (st == DYING ? downT * 40 : 0);
  if (flash > 0.5f) { const float k = flash * (gun == 1 ? 13 : 8); body(x, y - (gun == 1 ? 25 : 23), k, k * 0.8f, GLOW, 255, 0); }
  if (gun == 0) { body(x, y - 13, 5, 12, BOX, 215, 0); body(x, y - 24, 3, 2, BOX, 255, 0); body(x, y - 15, 1.5f, 9, BOX, 100, 0); body(x - 6, y - 3, 6, 6, BALL, 230, 0); body(x + 3, y - 1, 8, 6, BALL, 250, 0); }
  else if (gun == 1) { body(x - 4, y - 14, 4.5f, 13, TUBE, 200, 0); body(x + 4, y - 14, 4.5f, 13, TUBE, 250, 0); body(x, y - 7 + recoil * 4, 10, 5, BOX, 120, 0); body(x - 8, y - 4 + recoil * 4, 6, 6, BALL, 240, 0); body(x + 7, y + 1, 8, 6, BALL, 240, 0); }
  else { const float r = cool > 0 ? millis() * 0.03f : 0; for (int i = 0; i < 4; i++) { const float a = r + i * 1.571f; body(x + sinf(a) * 6, y - 14 + cosf(a) * 1.5f, 3, 12, TUBE, 170 + (int)(cosf(a) * 80), 0); } body(x, y - 3, 13, 7, BALL, 200, 0); body(x, y - 8, 11, 2, BOX, 255, 0); }
}
static void face(int x, int y) {                              // настрій героя: здоровий, поранений, ледь живий, щойно вдарили
  u8g2.drawRBox(x, y, 11, 9, 2); u8g2.setDrawColor(0); const uint32_t t = millis(); const int look = faceT > 0 ? 0 : (t / 900) % 5 == 1 ? -1 : (t / 900) % 5 == 3 ? 1 : 0; const bool bl = t % 3100 < 110;
  if (hp <= 0) for (int e : {2, 7}) { u8g2.drawPixel(x + e, y + 2); u8g2.drawPixel(x + e + 1, y + 3); u8g2.drawPixel(x + e + 1, y + 2); } else if (bl) { u8g2.drawHLine(x + 2, y + 3, 2); u8g2.drawHLine(x + 7, y + 3, 2); } else { u8g2.drawVLine(x + 3 + look, y + 2, faceT > 0 ? 3 : 2); u8g2.drawVLine(x + 7 + look, y + 2, faceT > 0 ? 3 : 2); }
  if (faceT > 0) u8g2.drawBox(x + 4, y + 6, 3, 2); else if (hp > 60) { u8g2.drawHLine(x + 4, y + 7, 3); u8g2.drawPixel(x + 3, y + 6); u8g2.drawPixel(x + 7, y + 6); } else if (hp > 25) u8g2.drawHLine(x + 3, y + 6, 5); else { u8g2.drawHLine(x + 4, y + 6, 3); u8g2.drawPixel(x + 3, y + 7); u8g2.drawPixel(x + 7, y + 7); }
  if (hp < 40) { u8g2.drawPixel(x + 9, y + 1); u8g2.drawPixel(x + 9, y + 2); u8g2.drawPixel(x + 1, y + 5); } u8g2.setDrawColor(1);
}
static void hud() {
  char b[12]; u8g2.setDrawColor(0); u8g2.drawBox(0, VH - 1, 128, 10); u8g2.setDrawColor(1); u8g2.drawHLine(0, VH - 1, 128); u8g2.setFont(u8g2_font_4x6_tf);
  static float sh = 100; sh += (hp - sh) * min(1.0f, uiDt() * 8); static const uint8_t HEART[] = {0x0A, 0x1F, 0x1F, 0x0E, 0x04}; if (hp > 25 || (millis() >> 7 & 1)) u8g2.drawXBM(1, 57, 5, 5, HEART); u8g2.drawFrame(8, 57, 32, 5); if (hp > 0) u8g2.drawBox(8, 57, constrain((int)(sh * 0.32f + 0.5f), 1, 32), 5);
  if (duel) snprintf(b, sizeof b, "%d:%d", you.deaths, deaths); else snprintf(b, sizeof b, "F%d", level); u8g2.drawStr(43, 62, b); face(58, 55); if (key) { u8g2.drawCircle(76, 59, 2); u8g2.drawHLine(78, 59, 6); u8g2.drawVLine(83, 59, 2); u8g2.drawVLine(81, 59, 2); }
  if (gun) snprintf(b, sizeof b, "%s %d", gun == 1 ? "SHOT" : "GUN", gun == 1 ? shells : bullets); else strcpy(b, "PISTOL"); u8g2.drawStr(127 - u8g2.getStrWidth(b), 62, b);
}
static void minimap() {
  const int X = 128 - MW * 2 - 2, Y = 2; u8g2.setDrawColor(0); u8g2.drawBox(X - 2, Y - 1, MW * 2 + 3, MH * 2 + 2); u8g2.setDrawColor(1); u8g2.drawFrame(X - 2, Y - 1, MW * 2 + 3, MH * 2 + 2);
  for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) if (w->seen[y][x] && w->map[y][x]) { if (w->map[y][x] < 8) u8g2.drawBox(X + x * 2, Y + y * 2, 2, 2); else if (w->map[y][x] == 9) { if (millis() >> 8 & 1) u8g2.drawBox(X + x * 2, Y + y * 2, 2, 2); } else u8g2.drawPixel(X + x * 2, Y + y * 2); }
  for (auto& i : w->it) if (i.on && (i.k == K_PORTAL || i.k == K_KEY) && w->seen[(int)i.y][(int)i.x] && (millis() >> 7 & 3)) u8g2.drawFrame(X + (int)(i.x * 2) - 1, Y + (int)(i.y * 2) - 1, 3, 3);
  if (duel && youOk) { const int ex = X + (int)(w->e[0].x * 2), ey = Y + (int)(w->e[0].y * 2); u8g2.drawFrame(ex - 2, ey - 2, 5, 5); }      // у дуелі карта показує й суперника
  const int mx = X + (int)(px * 2), my = Y + (int)(py * 2); u8g2.drawBox(mx - 1, my - 1, 3, 3); u8g2.drawLine(mx, my, mx + (int)roundf(cosf(pa) * 5), my + (int)roundf(sinf(pa) * 5));
}

// ── Бій ──────────────────────────────────────────────────────────────────────
static bool sees(float x, float y) { const float dx = px - x, dy = py - y, d = sqrtf(dx * dx + dy * dy); const int n = (int)(d * 6) + 1; for (int i = 1; i < n; i++) { const int cx = (int)(x + dx * i / n), cy = (int)(y + dy * i / n); if (solid(cx, cy)) return false; if (w->map[cy][cx] >= 8 && w->d[max(0, doorAt(cx, cy))].open < 0.6f) return false; } return true; }
static void damage(int n) { if (hp <= 0) return; hp -= n; hurt = 1; faceT = 0.5f; gShake(1.5f + n * 0.1f); vibroGame(20 + n); audioTone(150, 40); audioTone(110, 50); ledFlash(255, 0, 0, 160); if (hp <= 0) { hp = 0; st = DYING; downT = 0; if (duel) deaths++; else if (score > best) { best = score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } audioTone(330, 90); audioTone(220, 110); audioTone(110, 240); } }
static void boom(float x, float y);
static void hit(En& e, int n) {
  if (e.s == DEAD) return; if (duel) { if (you.shield) return; dealt += n; } else e.hp -= n; float sx, d; const bool v = project(e.x, e.y, sx, d); if (v) gBurst(sx, VH / 2.0f + 2, min(12, 3 + n / 5), 45, 0.3f);
  if (duel) { e.s = PAIN; e.t = 0; audioTone(260, 20); audioTone(520, 15); return; }
  if (e.hp <= 0) {
    static const uint16_t PT[4] = {50, 100, 150, 1500}; e.s = DEAD; e.t = 0; kills++; score += PT[e.k]; char b[8]; snprintf(b, sizeof b, "+%d", PT[e.k]); if (v) { gPop(sx, 16, b); gBurst(sx, VH / 2.0f, 16, 60, 0.5f); } audioTone(200, 30); audioTone(120, 60); ledFlash(255, 90, 0, 140);
    if (e.k == K_BOSS) { gShake(6); boss = false; for (int i = 0; i < 6; i++) audioTone(500 - i * 70, 50); item(e.x, e.y, K_MED); } else if (random(100) < 45) item(e.x, e.y, random(3) ? (has[2] && random(2) ? K_BUL : K_SHELL) : K_MED);
  } else { if (e.k != K_BOSS || random(5) == 0) e.s = PAIN; else e.s = CHASE; e.t = 0; audioTone(260, 20); }
}
static void boom(float x, float y) {
  float sx, d; if (project(x, y, sx, d)) gBurst(sx, 30, 30, 90, 0.6f); gShake(4); flash = 1; for (int i = 0; i < 4; i++) audioTone(140 - i * 25, 40); ledFlash(255, 120, 0, 220);
  for (auto& e : w->e) if (e.on && e.s != DEAD && hypotf(e.x - x, e.y - y) < 1.9f) hit(e, 70); if (hypotf(px - x, py - y) < 1.6f) damage(18);
  for (auto& i : w->it) if (i.on && i.k == K_BARREL && hypotf(i.x - x, i.y - y) < 1.6f) { i.on = false; if (duel) backT[&i - w->it] = 25; const float bx = i.x, by = i.y; boom(bx, by); }
}
static void fire(float off, int dmg) {                        // промінь у напрямку прицілу: найближчий ворог або бочка на ньому
  const int c = constrain((int)(63.5f + off), 0, 127); float bd = 99; En* be = nullptr; It* bi = nullptr; float sx, d;
  for (auto& e : w->e) if (e.on && e.s != DEAD && project(e.x, e.y, sx, d) && d < bd && d < w->zb[c] + 0.2f && fabsf(sx - 63.5f - off) < (e.k == K_BOSS ? 0.34f : 0.24f) * F / d + 2) { bd = d; be = &e; }
  for (auto& i : w->it) if (i.on && i.k == K_BARREL && project(i.x, i.y, sx, d) && d < bd && d < w->zb[c] && fabsf(sx - 63.5f - off) < 0.13f * F / d + 1) { bd = d; bi = &i; be = nullptr; }
  if (be) hit(*be, dmg); else if (bi) { bi->on = false; if (duel) backT[bi - w->it] = 25; const float x = bi->x, y = bi->y; boom(x, y); }
}
static void shoot() {
  if (cool > 0) return; if (gun == 1 && !shells) { gun = has[2] && bullets ? 2 : 0; return; } if (gun == 2 && !bullets) { gun = has[1] && shells ? 1 : 0; return; }
  flash = 1; recoil = 1; fires++; if (!duel) for (auto& e : w->e) if (e.on && e.s == IDLE && w->dist[(int)e.y][(int)e.x] < 9) e.s = CHASE;      // постріл чують поруч
  if (gun == 0) { cool = 0.32f; audioTone(900, 12); audioTone(320, 25); fire(rnd(-1, 1), 16 + random(6)); }
  else if (gun == 1) { cool = 0.85f; shells--; gShake(2.5f); vibroGame(25); audioTone(500, 15); audioTone(160, 60); for (int i = -3; i <= 3; i++) fire(i * 3.0f + rnd(-1.5f, 1.5f), 13); }
  else { cool = 0.1f; bullets--; audioTone(700 + random(80), 10); audioTone(260, 14); fire(rnd(-3, 3), 11 + random(5)); }
  ledFlash(255, 200, 60, 70);
}
static void shot(const En& e, float spread) { for (auto& b : w->b) if (!b.on) { const float a = atan2f(py - e.y, px - e.x) + spread, v = e.k == K_EYE ? 4.6f : 3.4f; b = {e.x + cosf(a) * 0.3f, e.y + sinf(a) * 0.3f, cosf(a) * v, sinf(a) * v, 5, true}; return; } }
static void enemies(float dt) {
  static const float SP[4] = {0.9f, 1.25f, 1.0f, 1.1f};
  for (auto& e : w->e) if (e.on) {
    e.t += dt; if (e.s == DEAD) { if (e.t > 14) e.on = false; continue; } const float dx = px - e.x, dy = py - e.y, d = sqrtf(dx * dx + dy * dy); const bool v = d < 11 && sees(e.x, e.y);
    if (e.s == IDLE) { if (v && (d < 6 || fabsf(wrap(atan2f(dy, dx) - e.a)) < 1.2f)) { e.s = CHASE; e.t = 0; audioTone(e.k == K_BOSS ? 90 : 300 - e.k * 60, 60); } continue; }
    if (e.s == PAIN) { if (e.t > 0.28f) { e.s = CHASE; e.t = 0; } continue; }
    const float want = atan2f(dy, dx); e.cd -= dt;
    if (e.s == AIM) { e.a += wrap(want - e.a) * min(1.0f, dt * 10); if (e.t > (e.k == K_BOSS ? 0.35f : 0.45f)) { e.s = CHASE; e.t = 0; e.cd = rnd(0.9f, 2.0f) * (e.k == K_BOSS ? 0.6f : 1) * max(0.55f, 1 - level * 0.03f);
        if (v) { if (d < 1.25f && e.k != K_GRUNT) { damage(e.k == K_BOSS ? 22 : 11); } else if (e.k == K_GRUNT) { audioTone(600, 15); if (random(100) < 78 - d * 8 - (fabsf(vx) + fabsf(vy)) * 9) damage(5 + random(4 + level / 2)); } else { audioTone(220, 30); if (e.k == K_IMP) shot(e, 0); else for (int i = -1; i <= 1; i++) shot(e, i * (e.k == K_BOSS ? 0.22f : 0.13f)); } } } continue; }
    if (v && e.cd <= 0 && d < 9) { e.s = AIM; e.t = 0; continue; }
    float tx = px, ty = py; const int cx = (int)e.x, cy = (int)e.y;
    if (!v) { int b = w->dist[cy][cx]; if (b == 255) continue; for (int k = 0; k < 4; k++) { const int a = cx + (k == 0) - (k == 1), c = cy + (k == 2) - (k == 3); if (a >= 0 && c >= 0 && a < MW && c < MH && w->dist[c][a] < b) { b = w->dist[c][a]; tx = a + 0.5f; ty = c + 0.5f; } } }      // не бачить — іде за слідом
    float a = atan2f(ty - e.y, tx - e.x); if (v && d < (e.k == K_GRUNT ? 2.5f : 1.8f)) { if (e.k == K_IMP || e.k == K_BOSS) { if (d < 1.05f) { continue; } } else a += 1.7f; } else if (v) a += sinf(millis() * 0.0013f + e.x * 3) * 0.7f;
    e.a += wrap((v ? want : a) - e.a) * min(1.0f, dt * 8); const float s = SP[e.k] * (1 + level * 0.03f) * dt, nx = e.x + cosf(a) * s, ny = e.y + sinf(a) * s, r = 0.22f; e.walk += dt * 9; bool stop = false; for (auto& o : w->e) if (&o != &e && o.on && o.s != DEAD && hypotf(o.x - nx, o.y - ny) < 0.42f && hypotf(o.x - e.x, o.y - e.y) > hypotf(o.x - nx, o.y - ny)) stop = true;
    for (int i = 0; i < nD; i++) if (w->map[w->d[i].y][w->d[i].x] == 8 && fabsf(w->d[i].x + 0.5f - e.x) + fabsf(w->d[i].y + 0.5f - e.y) < 1.2f) w->d[i].t = 1.5f;
    if (stop) continue; if (!blocked(nx, e.y, r)) e.x = nx; if (!blocked(e.x, ny, r)) e.y = ny;
  }
  for (auto& b : w->b) if (b.on) { b.x += b.vx * dt; b.y += b.vy * dt; b.life -= dt; if (b.life <= 0 || blocked(b.x, b.y, 0.05f)) { b.on = false; float sx, d; if (project(b.x, b.y, sx, d) && d < w->zb[constrain((int)sx, 0, 127)] + 0.4f) gBurst(sx, 28, 7, 30, 0.3f); } else if (hypotf(b.x - px, b.y - py) < 0.35f) { b.on = false; damage(8 + random(5) + level / 2); } }
}
static void pickup() {
  for (auto& i : w->it) if (i.on && hypotf(i.x - px, i.y - py) < (i.k == K_PORTAL ? 0.45f : 0.55f)) {
    const char* t = nullptr;
    switch (i.k) {
      case K_MED: if (hp >= 100) continue; hp = min(100, hp + 25); t = "+25 HP"; break; case K_SHELL: if (shells >= 40) continue; shells = min(40, shells + 4); t = has[1] ? "+4" : "shells"; break; case K_BUL: if (bullets >= 200) continue; bullets = min(200, bullets + 25); t = "+25"; break;
      case K_KEY: key = true; t = "KEY!"; break; case K_GUN: has[1] = true; gun = 1; shells += 8; t = "SHOTGUN"; break; case K_CHAIN: has[2] = true; gun = 2; bullets += 60; t = "CHAIN"; break;
      case K_PORTAL: { static uint32_t told; if (boss) { if (millis() - told > 2500) { told = millis(); gPop(64, 24, "BOSS!"); audioEvent(SND_ERROR); } continue; } score += 200 + max(0, 180 - (int)playT) * 2 + (kills >= total ? 300 : 0); st = CARD; cardT = 0; audioTone(520, 60); audioTone(660, 60); audioTone(880, 60); audioTone(1050, 120); ledFlash(0, 160, 255, 400); return; }
      default: continue;
    }
    i.on = false; if (duel) backT[&i - w->it] = i.k == K_GUN || i.k == K_CHAIN ? 20 : 12; if (t) gPop(64, 30, t); audioTone(880, 25); audioTone(1320, 40); ledFlash(0, 255, 90, 120);
  }
}
static void doors(float dt) {
  for (int i = 0; i < nD; i++) {
    Door& d = w->d[i]; uint8_t& m = w->map[d.y][d.x]; const float dx = d.x + 0.5f - px, dy = d.y + 0.5f - py, r = fabsf(dx) + fabsf(dy);
    if (r < 1.35f && (dx * cosf(pa) + dy * sinf(pa) > 0 || r < 0.8f)) { if (m == 9) { static uint32_t told; if (key) { m = 8; key = false; gPop(64, 24, "OPEN"); audioTone(700, 40); audioTone(1000, 60); } else if (millis() - told > 1800) { told = millis(); gPop(64, 24, "LOCKED"); audioEvent(SND_ERROR); } } if (m == 8) { if (d.t <= 0 && d.open < 0.1f) audioTone(180, 40); d.t = 2.2f; } }
    if (duel && youOk && m == 8 && fabsf(d.x + .5f - w->e[0].x) + fabsf(d.y + .5f - w->e[0].y) < 1.35f) d.t = max(d.t, .6f);
    if (d.t > 0) { d.t -= dt; d.open = min(1.0f, d.open + dt * 3); } else { bool in = fabsf(dx) < 0.85f && fabsf(dy) < 0.85f; for (auto& e : w->e) in |= e.on && e.s != DEAD && fabsf(e.x - d.x - 0.5f) < 0.8f && fabsf(e.y - d.y - 0.5f) < 0.8f; if (!in) d.open = max(0.0f, d.open - dt * 2); }
  }
}
static void player(float dt) {
  const bool b = keyDown(BTN_B); static uint32_t bT = 0; static bool used = false; if (keyPressed(BTN_B)) { bT = millis(); used = false; } const float ca = cosf(pa), sa = sinf(pa); float fw = 0, sd = 0, tr = 0;
  if (b) { sd = (keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0); if (sd) used = true; if (keyPressed(BTN_UP)) { used = true; for (int k = 1; k < 3; k++) { const int g = (gun + k) % 3; if (has[g] && (g == 0 || (g == 1 ? shells : bullets))) { gun = g; recoil = 1; audioTone(500, 15); break; } } } if (keyPressed(BTN_DOWN)) { used = true; pa = wrap(pa + 3.14159f); } if (keyDown(BTN_A)) used = true; }
  else { fw = (keyDown(BTN_UP) ? 1 : 0) - (keyDown(BTN_DOWN) ? 0.8f : 0); tr = (keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0); if (bT && !used && millis() - bT < 260) { bT = 0; gPauseOpen(); return; } bT = 0; }
  bOnly = b && millis() - bT > 260; va += (tr * 2.7f - va) * min(1.0f, dt * 12); pa = wrap(pa + va * dt); const float sp = 2.7f, k = min(1.0f, dt * 9), wx = (ca * fw - sa * sd) * sp, wy = (sa * fw + ca * sd) * sp; vx += (wx - vx) * k; vy += (wy - vy) * k;
  const float nx = px + vx * dt, ny = py + vy * dt; if (!blocked(nx, py, 0.2f)) px = nx; else vx = 0; if (!blocked(px, ny, 0.2f)) py = ny; else vy = 0; bob += sqrtf(vx * vx + vy * vy) * dt * 4.2f; if (keyDown(BTN_A)) shoot();
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fb = u8g2.getBufferPtr(); walls(); things(); static float zc[128]; memcpy(zc, w->zb, sizeof zc); weapon(); memcpy(w->zb, zc, sizeof zc);
  if (gun != 0 || flash < 0.3f) { u8g2.setDrawColor(2); u8g2.drawPixel(63, 27); u8g2.drawPixel(61, 27); u8g2.drawPixel(65, 27); u8g2.drawPixel(63, 25); u8g2.drawPixel(63, 29); u8g2.setDrawColor(1); }
  if (hurt > 0) { const int n = (int)(hurt * 6); for (int i = 0; i < n; i++) for (int x = 0; x < 128; x++) { if (((x + i) & 1) == 0) { put(x, i, 255); put(x, VH - 2 - i, 255); } if (x < VH - 1 && ((x + i) & 1)) { put(i, x, 255); put(127 - i, x, 255); } } }      // край екрана спалахує від удару
  if (bOnly) minimap(); gFxDraw(dt); hud();
}
static void card(float dt) {                                  // між поверхами
  cardT += dt; u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fb = u8g2.getBufferPtr(); for (float& z : w->zb) z = 99; const float k = easeOutCubic(min(1.0f, cardT * 1.6f)); char b[28];
  body(64, 27, 20 + k * 60, 14 + k * 34, RING, 255, 0); u8g2.setDrawColor(0); u8g2.drawRBox(22, 14, 84, 34, 5); u8g2.setDrawColor(1); u8g2.drawRFrame(23, 15, 82, 32, 4); u8g2.setFont(u8g2_font_ncenB10_tf); snprintf(b, sizeof b, "Floor %d", level + 1); uiCenterStr(30, b); u8g2.setFont(u8g2_font_4x6_tf);
  if (level) { snprintf(b, sizeof b, "kills %d/%d   %d s", kills, total, (int)playT); uiCenterStr(41, b); } else uiCenterStr(41, "find the portal"); if ((level + 1) % 4 == 0) { u8g2.setDrawColor(0); u8g2.drawBox(26, 35, 76, 8); u8g2.setDrawColor(1); uiCenterStr(41, "the boss is here"); }
  u8g2.sendBuffer(); if (cardT > 1.7f || (cardT > 0.4f && keyPressed(BTN_A))) { keyConsumeAll(); level++; build(); st = PLAY; u8g2.startTransition(0, 350); }
}
static bool start() {
  if (!w) w = (World*)bigCalloc(sizeof(World)); if (!w) { uiToast("Not enough memory"); return false; } textures(); hp = 100; shells = 0; bullets = 0; gun = 0; has[0] = true; has[1] = has[2] = key = boss = false; level = 0; score = 0; record = false; hurt = flash = recoil = cool = faceT = bob = 0; total = kills = 0; bOnly = false; gFxClear(); st = CARD; cardT = 0;
#if defined(GAMEOS_EMU)
  if (const char* f = getenv("BUNKER_FLOOR")) { level = atoi(f) - 1; has[1] = has[2] = true; shells = 20; bullets = 90; gun = level % 3; }
#endif
  return true;
}
static void leave() { if (duel) { mpEnd(); duel = false; } free(w); w = nullptr; st = TITLE; }
// Новий бій: хазяїн вигадує число — з нього обидві приставки будують однаковий лабіринт
static bool fight() {
  if (!start()) return false; level = 5 + seed16 % 4; build(); deaths = fires = seenFires = 0; dealt = seenDealt = 0; shield = 2; memset(backT, 0, sizeof backT); const uint8_t m = match; const uint16_t sd = seed16; memset(&you, 0, sizeof you); you.match = m; you.seed = sd; youOk = false;
  memset(w->e, 0, sizeof w->e); En& e = w->e[0]; e.k = K_GRUNT; e.hp = 100; e.x = 4.5f; e.y = 4.5f; st = PLAY;
#if defined(GAMEOS_EMU)
  if (getenv("BUNKER_NEAR")) { px = rooms[0][0] + (host ? -.5f : 1.5f); py = rooms[0][1] + .5f; pa = host ? 0 : 3.1416f; shield = 0; }
#endif
  u8g2.startTransition(0, 350); gPop(64, 24, "FIGHT!"); audioTone(520, 60); audioTone(780, 120); return true;
}
static void respawn() {                                       // подалі від суперника
  int b = 0; float bs = -1; for (int i = 0; i < nRooms; i++) { const float s = hypotf(rooms[i][0] + .5f - w->e[0].x, rooms[i][1] + .5f - w->e[0].y) + rnd(0, 5); if (s > bs) { bs = s; b = i; } }
  px = rooms[b][0] + .5f; py = rooms[b][1] + .5f; vx = vy = va = 0; pa = atan2f(w->e[0].y - py, w->e[0].x - px); hp = 100; gun = 0; has[1] = has[2] = false; shells = bullets = 0; hurt = 0; shield = 2; st = PLAY; u8g2.startTransition(0, 250);
#if defined(GAMEOS_EMU)
  if (const char* e = getenv("BUNKER_NEAR")) if (*e == '2') { px = rooms[0][0] + (host ? -.5f : 1.5f); py = rooms[0][1] + .5f; pa = host ? 0 : 3.1416f; shield = 0; }
#endif
}
static void net(float dt) {
  Pk p; while (mpRecv(&p, sizeof p) == sizeof p) {
    if (!host && p.match != match) { match = p.match; seed16 = p.seed; if (!fight()) return; } if (p.match != match || st == WAIT || st == LOBBY || !w) continue;
    const uint8_t was = you.deaths; const uint32_t old = you.taken; you = p; En& e = w->e[0]; if (!youOk) { youOk = e.on = true; e.x = p.x / 512.0f; e.y = p.y / 512.0f; seenFires = p.fires; }
    for (int i = 0; i < NI; i++) if ((p.taken & ~old) >> i & 1 && w->it[i].k == K_BARREL && w->it[i].on) { w->it[i].on = false; float sx, d; if (project(w->it[i].x, w->it[i].y, sx, d)) gBurst(sx, 30, 30, 90, .6f); gShake(3); audioTone(110, 60); }      // бочку підірвав він
    if (p.fires != seenFires) { seenFires = p.fires; e.s = AIM; e.t = 0; audioTone(p.gun == 1 ? 140 : 420, 22); }
    if (p.deaths != was) { gPop(64, 20, "FRAG!"); audioTone(784, 60); audioTone(1175, 120); ledFlash(0, 255, 90, 300); }
    const uint16_t n = p.dealt - seenDealt; if (n && n < 2000) { seenDealt = p.dealt; if (st == PLAY && shield <= 0) { damage(n); } }
  }
  if ((netT += dt) > .035f) { netT = 0; Pk m; memset(&m, 0, sizeof m); m.match = match; m.st = st; m.gun = gun; m.deaths = deaths; m.fires = fires; m.shield = shield > 0; m.hp = hp; m.seed = seed16; m.dealt = dealt; m.x = (int16_t)(px * 512); m.y = (int16_t)(py * 512); m.a = (int16_t)(pa * 10000); for (int i = 0; i < NI; i++) if (backT[i] > 0) m.taken |= 1ul << i; mpSend(&m, sizeof m); }
}
static void rival(float dt) {                                 // суперник: плавно між пакетами; речі повертаються на місця
  En& e = w->e[0]; e.t += dt; shield = max(0.0f, shield - dt); for (int i = 0; i < NI; i++) { backT[i] = max(0.0f, backT[i] - dt); if (w->it[i].k) w->it[i].on = backT[i] <= 0 && !(you.taken >> i & 1); } if (!youOk) return;
  const float tx = you.x / 512.0f, ty = you.y / 512.0f, dx = tx - e.x, dy = ty - e.y, d = hypotf(dx, dy); if (d > 2.5f) { e.x = tx; e.y = ty; } else { const float k = min(1.0f, dt * 13); e.x += dx * k; e.y += dy * k; e.walk += min(d * k * 7, .6f); } e.a += wrap(you.a / 10000.0f - e.a) * min(1.0f, dt * 13);
  if (you.st == DYING) { if (e.s != DEAD) { e.s = DEAD; e.t = 0; } } else if (e.s == DEAD || (e.s == AIM && e.t > .18f) || (e.s == PAIN && e.t > .2f)) { e.s = CHASE; e.t = 0; }
}
static void titleBack(float t, float) {
  if (!w) w = (World*)bigCalloc(sizeof(World)); if (!w) return; fb = u8g2.getBufferPtr(); for (float& z : w->zb) z = 99;
  model(K_IMP, 20, 58, 66, sinf(t * 0.9f) * 0.7f, 1, 1, t * 5, max(0.0f, sinf(t * 1.3f)), 0, false); model(K_EYE, 108, 56, 62, sinf(t * 1.1f + 2) * 0.6f, 1, 1, t * 5, 0, 0, false);
}
void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); bestOk = true; } const float dt = gDt();
  if (gPaused() && duel) { net(dt); if (!mpLinked()) gPauseDrop(); else { rival(dt); GAct a = gPauseRun(); if (a == G_RESTART && host) { match++; seed16 = random(1, 60000); fight(); } else if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } } return; }
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) start(); else if (a == G_EXIT) { if (score > best) { best = score; gBestSave(HS_ADDR, HS_MAGIC, best); } leave(); currentMode = MODE_GAMES; } return; }
  if (duel && st != TITLE && st != LOBBY) { net(dt); if (!mpLinked()) { uiToast("Friend left", nullptr, 1500); gPauseDrop(); leave(); return; } }
  if (st == LOBBY) { const MpLobbyResult r = mpLobbyRun("Bunker duel", host); if (r == MP_CANCEL) { duel = false; st = TITLE; } else if (r == MP_READY) { duel = true; if (host) { match++; seed16 = random(1, 60000); fight(); } else { match = 0; st = WAIT; } } return; }
  if (st == WAIT) { u8g2.clearBuffer(); u8g2.setFont(UI_FONT); uiCenterStr(30, "Building the bunker"); uiSpinner(64, 46, 6); u8g2.sendBuffer(); if (keyPressed(BTN_B)) leave(); return; }
  if (st == TITLE && (keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT))) { duelSel = !duelSel; audioEvent(SND_NAV); }
  if (st == TITLE) { GAct a = gTitle("BUNKER", duelSel ? "<  online duel  >" : "<  one player  >", duelSel ? 0 : best, titleBack); if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY) { keyConsumeAll(); if (duelSel) { mpLobbyOpen(MPG_BUNKER); st = LOBBY; } else start(); } return; }
  if (st == CARD) { card(dt); ledFlashUpdate(); return; }
  if (st == OVER && duel) { char n[26]; if (host) snprintf(n, sizeof n, "frags %d : %d", you.deaths, deaths); else strcpy(n, "the host starts again"); GAct a = gOver(you.deaths > deaths ? "YOU WIN!" : "YOU LOSE", you.deaths, 0, false, n); if (a == G_RESTART && host) { match++; seed16 = random(1, 60000); fight(); } else if (a == G_EXIT) { leave(); keyConsumeAll(); } ledFlashUpdate(); return; }
  if (st == OVER) { GAct a = gOver("GAME OVER", score, best, record); if (a == G_RESTART) start(); else if (a == G_EXIT) { leave(); keyConsumeAll(); } ledFlashUpdate(); return; }
  playT += dt; hurt = max(0.0f, hurt - dt * 3); flash = max(0.0f, flash - dt * 11); recoil = max(0.0f, recoil - dt * 6); cool = max(0.0f, cool - dt); faceT = max(0.0f, faceT - dt);
  if (duel) {
    rival(dt); if (deaths >= WINS || (youOk && you.deaths >= WINS)) { draw(dt); st = OVER; if (deaths < WINS) sndSnakeWin(); else sndSpaceOver(); return; }
    if (st == DYING) { downT += dt; pa += dt * .5f; draw(dt); const int n = min(VH, (int)(downT * 34)); for (int y = 0; y < n; y++) for (int x = 0; x < 128; x++) if ((x ^ y) & 1) put(x, y, 0); gPresent(dt); if (downT > 1.8f) respawn(); ledFlashUpdate(); return; }
    player(dt); if (gPaused()) return; doors(dt); pickup(); draw(dt); gPresent(dt); ledFlashUpdate(); return;
  }
  if (st == DYING) { downT += dt; pa += dt * 0.5f; enemies(dt * 0.3f); draw(dt); const int n = min(VH, (int)(downT * 30)); for (int y = 0; y < n; y++) for (int x = 0; x < 128; x++) if ((x ^ y) & 1) put(x, y, 0); gPresent(dt); if (downT > 1.9f) { st = OVER; if (record) sndSnakeWin(); } ledFlashUpdate(); return; }
  player(dt); if (gPaused()) return; if ((fieldT -= dt) <= 0) { fieldT = 0.3f; field((int)px, (int)py); } doors(dt); enemies(dt); if (st == PLAY) pickup(); if (st != PLAY && st != DYING) return;
  draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Bunker
void gameBunkerReset() { Bunker::leave(); }
void gameBunkerRun() { Bunker::run(); }
