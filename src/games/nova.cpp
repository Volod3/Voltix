// GameOS — гра NOVA: політ на винищувачі (3D, залиті трикутники з тінню)
// ──────────────────────────────────────────────────────────────────────────────
// Усе справді тривимірне: моделі з трикутників повертаються, освітлюються й сортуються за глибиною; далеке тане в темряві.
// Стрілки — летіти, A — вогонь (тримати), B — пауза. Під'єднано гіроскоп — можна просто нахиляти приставку.
// Етапи по колу: планета з вежами → пояс астероїдів → каньйон; у кінці кожного — бос. Кільця лікують, поспіль — дають більше очок.
#include "engine.h"
#include "../system/expmod.h"
#include "g3d.h"

namespace Nova {
using namespace g3d;
static const int NO = 34, NS = 12, NT = 200, HS_ADDR = 495; static const uint8_t HS_MAGIC = 0xB4; static const float F = 70, FAR_ = 60, HX = 7.5f, HY = 4.2f;
enum Kind : uint8_t { TOWER, ROCK, SHIP, RING, BOSS, WALL, BOLT, CORE };
struct Ob { V p, v; float r, s, t, hit; int16_t hp; uint8_t k; bool on; };
struct Shot { V p; bool on; };
struct Mem { Ob o[NO]; Shot s[NS]; Tri t[NT]; uint16_t ord[NT]; V star[46]; };
static Mem* m = nullptr; static int nt;
static V sh, cam, vel; static float roll, pitch, dist, spawnT, fireT, hurt, bossT, stageT, wave, deadT, combo; static int hp, stage, lap, chain; static uint32_t score, best; static bool bestOk = false, record, imu = false, bossOn;
enum St : uint8_t { TITLE, INTRO, PLAY, DEAD, OVER } static st = TITLE;
static float rnd(float a, float b) { return a + (b - a) * (random(1000) / 1000.0f); }

// ── Трикутники ───────────────────────────────────────────────────────────────
static bool proj(const V& p, float& x, float& y) { const float z = p.z; if (z < 0.6f) return false; x = 64 + (p.x - cam.x) * F / z; y = 32 - (p.y - cam.y) * F / z; return true; }
static void tri(const V& a, const V& b, const V& c, int base, bool two = false) {
  if (nt >= NT) return; float x[3], y[3]; if (!proj(a, x[0], y[0]) || !proj(b, x[1], y[1]) || !proj(c, x[2], y[2])) return;
  const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]); if (area >= 0 && !two) return;                                                      // грань відвернута
  if (max(x[0], max(x[1], x[2])) < 0 || min(x[0], min(x[1], x[2])) > 127 || max(y[0], max(y[1], y[2])) < 0 || min(y[0], min(y[1], y[2])) > 63) return;
  const V u = {b.x - a.x, b.y - a.y, b.z - a.z}, w = {c.x - a.x, c.y - a.y, c.z - a.z}; V n = {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x}; float l = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z); if (l < 1e-6f) return; if (n.x * (a.x - cam.x) + n.y * (a.y - cam.y) + n.z * a.z > 0) l = -l;      // нормаль — до нас
  const float li = (n.x * -0.45f + n.y * 0.7f + n.z * -0.55f) / l, z = (a.z + b.z + c.z) / 3, fog = max(0.0f, 1 - z / FAR_); int v = (int)(base * (0.32f + 1.25f * max(0.0f, li)) * (0.3f + fog)); v = v > 220 ? 255 : (v + 16) >> 5 << 5;
  Tri& t = m->t[nt]; for (int i = 0; i < 3; i++) { t.x[i] = (int16_t)constrain(x[i], -900.0f, 900.0f); t.y[i] = (int16_t)constrain(y[i], -900.0f, 900.0f); } t.c = (uint8_t)min(v, 255); t.z = z; m->ord[nt] = nt; nt++;
}
static void flush(bool rim = true) {                                         // далекі — першими; сортування Шелла: масив щокадру майже впорядкований
  for (int g = nt / 2; g > 0; g /= 2) for (int i = g; i < nt; i++) { const uint16_t t = m->ord[i]; int j = i; while (j >= g && m->t[m->ord[j - g]].z < m->t[t].z) { m->ord[j] = m->ord[j - g]; j -= g; } m->ord[j] = t; }
  if (rim) for (int i = 0; i < nt; i++) { const Tri& t = m->t[i]; fill(t, 1, 0, 0); fill(t, -1, 0, 0); fill(t, 0, 1, 0); fill(t, 0, -1, 0); }
  for (int i = 0; i < nt; i++) fill(m->t[m->ord[i]]); nt = 0;
}
// ── Моделі ───────────────────────────────────────────────────────────────────
struct Face { uint8_t a, b, c, col; };
static const int8_t SV[][3] = {{0, 0, 14}, {-3, 0, -6}, {3, 0, -6}, {0, 4, -5}, {0, -2, -5}, {-14, -2, -7}, {14, -2, -7}, {-4, 0, 3}, {4, 0, 3}, {-13, 5, -8}, {13, 5, -8}, {-10, -1, -5}, {10, -1, -5}};
static const Face SF[] = {{0, 7, 3, 255}, {0, 3, 8, 200}, {7, 1, 3, 230}, {8, 3, 2, 170}, {1, 4, 3, 90}, {4, 2, 3, 90}, {0, 4, 7, 90}, {0, 8, 4, 90}, {7, 5, 1, 255}, {8, 2, 6, 220}, {11, 5, 9, 255}, {12, 10, 6, 180}};      // винищувач
static const int8_t EV[][3] = {{0, 0, -12}, {-12, 0, 4}, {12, 0, 4}, {0, 5, 3}, {0, -5, 3}, {0, 0, 9}, {-14, 7, 0}, {14, 7, 0}, {-9, 0, 6}, {9, 0, 6}};
static const Face EF[] = {{0, 3, 1, 255}, {0, 2, 3, 200}, {0, 1, 4, 120}, {0, 4, 2, 100}, {1, 3, 5, 180}, {3, 2, 5, 140}, {1, 5, 4, 80}, {4, 5, 2, 80}, {1, 6, 8, 230}, {2, 9, 7, 230}};      // ворог: носом до нас
static const int8_t RV[][3] = {{0, 11, 0}, {9, 3, 5}, {-2, 2, 11}, {-11, 4, 1}, {-3, 3, -10}, {8, 2, -7}, {4, -10, 2}, {-6, -8, 1}};
static const Face RF[] = {{0, 2, 1, 210}, {0, 3, 2, 210}, {0, 4, 3, 210}, {0, 5, 4, 210}, {0, 1, 5, 210}, {6, 1, 2, 200}, {6, 5, 1, 200}, {7, 2, 3, 200}, {7, 3, 4, 200}, {6, 2, 7, 200}, {6, 7, 4, 200}, {6, 4, 5, 200}};      // камінь
static const int8_t BV[][3] = {{-10, 6, -8}, {10, 6, -8}, {10, -6, -8}, {-10, -6, -8}, {-7, 9, 8}, {7, 9, 8}, {7, -9, 8}, {-7, -9, 8}, {-22, 2, 0}, {22, 2, 0}, {-22, -12, -6}, {22, -12, -6}, {-22, 13, -6}, {22, 13, -6}};
static const Face BF[] = {{0, 1, 2, 220}, {0, 2, 3, 200}, {4, 5, 1, 255}, {4, 1, 0, 255}, {3, 2, 6, 90}, {3, 6, 7, 90}, {4, 0, 3, 170}, {4, 3, 7, 170}, {1, 5, 6, 130}, {1, 6, 2, 130}, {0, 8, 3, 220}, {1, 2, 9, 180}, {8, 10, 3, 255}, {9, 2, 11, 255}, {8, 0, 12, 230}, {9, 13, 1, 230}};      // бос
#define MDL(v, f) (const int8_t*)v, sizeof v / 3, f, sizeof f / sizeof f[0]
static void mesh(const int8_t* v, int nv, const Face* f, int nf, V p, float s, float rx, float ry, float rz, bool white) {
  V q[16]; const float cx = cosf(rx), sx = sinf(rx), cy = cosf(ry), sy = sinf(ry), cz = cosf(rz), sz = sinf(rz); s /= 10;
  for (int i = 0; i < nv; i++) { float x = v[i * 3] * s, y = v[i * 3 + 1] * s, z = v[i * 3 + 2] * s, t; t = x * cz - y * sz; y = x * sz + y * cz; x = t; t = y * cx - z * sx; z = y * sx + z * cx; y = t; t = x * cy + z * sy; z = z * cy - x * sy; x = t; q[i] = {p.x + x, p.y + y, p.z + z}; }
  for (int i = 0; i < nf; i++) tri(q[f[i].a], q[f[i].b], q[f[i].c], white ? 900 : f[i].col, true);
}
static void box(V p, float w, float h, float d, int col) {    // стовп або брила каньйону: видно лише перед, боки й верх
  const float x0 = p.x - w, x1 = p.x + w, y0 = p.y, y1 = p.y + h, z0 = max(p.z - d, 0.7f), z1 = p.z + d; if (z1 <= z0) return; const V a = {x0, y1, z0}, b = {x1, y1, z0}, c = {x1, y0, z0}, e = {x0, y0, z0}, A = {x0, y1, z1}, B = {x1, y1, z1}, C = {x1, y0, z1}, E = {x0, y0, z1};
  tri(a, b, c, col, true); tri(a, c, e, col, true); if (cam.x < x0) { tri(A, a, e, col * 3 / 5, true); tri(A, e, E, col * 3 / 5, true); } if (cam.x > x1) { tri(b, B, C, col * 2 / 5, true); tri(b, C, c, col * 2 / 5, true); } if (cam.y > y1) { tri(A, B, b, col, true); tri(A, b, a, col, true); }
}

// ── Світ ─────────────────────────────────────────────────────────────────────
static Ob* add(uint8_t k, V p, float s, int h) { for (auto& o : m->o) if (!o.on) { o = {p, {0, 0, 0}, rnd(0, 6), s, 0, 0, (int16_t)h, k, true}; return &o; } return nullptr; }
static float speed() { return 15 + min(9.0f, lap * 2.0f + stage * 0.7f); }
static float ground() { return -HY - 1.4f; }
static void stars(bool fresh) { for (auto& s : m->star) if (fresh || s.z < 1) s = {rnd(-40, 40), rnd(-22, 26), fresh ? rnd(4, FAR_) : FAR_}; }
static void begin(int n) { stage = n; stageT = 0; bossT = 0; bossOn = false; wave = 0; spawnT = 0.5f; st = INTRO; for (auto& o : m->o) o.on = false; for (auto& s : m->s) s.on = false; stars(true); }
static void gyroOn() { imu = vs.imuAxis && imuBegin() && tiltZero(); }      // напрямок датчика вже відомий із Marble чи іграшок
static bool start() {
  if (!m) m = (Mem*)bigCalloc(sizeof(Mem)); if (!m) { uiToast("Not enough memory"); return false; } hp = 100; score = 0; lap = 0; chain = 0; record = false; sh = {0, 0, 5}; vel = {0, 0, 0}; cam = {0, 0, 0}; roll = pitch = hurt = fireT = combo = dist = 0; gFxClear(); if (!imu) gyroOn(); begin(0);
#if defined(GAMEOS_EMU)
  if (const char* f = getenv("NOVA_STAGE")) { begin(atoi(f) % 3); if (atoi(f) > 2) { hp = 30000; stageT = -1; bossT = -99; } }
#endif
  return true;
}
static void leave() { free(m); m = nullptr; if (imu) imuEnd(); imu = false; st = TITLE; }
static void lose() { if (score > best) { best = score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } }
static void ouch(int n) { if (hurt > 0.4f || st != PLAY) return; hp -= n; hurt = 1; chain = 0; gShake(4); vibroGame(60); audioTone(160, 50); audioTone(100, 80); ledFlash(255, 0, 0, 200); if (hp <= 0) { hp = 0; st = DEAD; deadT = 0; lose(); float x, y; if (proj(sh, x, y)) gBurst(x, y, 40, 80, 0.9f); audioTone(300, 80); audioTone(180, 120); audioTone(80, 260); } }
static void blast(const V& p, int n, int pts) { float x, y; if (proj(p, x, y)) { gBurst(x, y, n, 20 + 300 / max(3.0f, p.z), 0.5f); if (pts) { char b[8]; snprintf(b, sizeof b, "+%d", pts); gPop(x, y - 4, b); } } score += pts; audioTone(240, 25); audioTone(120, 45); ledFlash(255, 130, 0, 110); }
static void spawn(float dt) {
  spawnT -= dt; if (spawnT > 0 || bossOn) return; const int k = stage % 3; const float hard = min(1.0f, 0.35f + lap * 0.2f + stageT * 0.008f); spawnT = rnd(0.5f, 0.95f) / (0.7f + hard);
  if (k == 0) { const float h = rnd(3, 8.5f); add(TOWER, {rnd(-HX, HX) + sh.x * 0.4f, ground(), FAR_}, rnd(0.7f, 1.5f), 0)->t = h; }
  else if (k == 1) { Ob* o = add(ROCK, {rnd(-HX, HX) * 1.1f + sh.x * 0.3f, rnd(-HY, HY), FAR_}, rnd(0.8f, 2.1f), 3); if (o) { o->v = {rnd(-1, 1), rnd(-0.6f, 0.6f), 0}; o->hp = 1 + (int)(o->s * 2); } }
  else { wave += 0.55f; const float c = sinf(wave) * 3.4f, g = 4.4f - hard * 0.9f; add(WALL, {c - g - 5, ground(), FAR_}, 5, 0); add(WALL, {c + g + 5, ground(), FAR_}, 5, 0); if (random(4) == 0) { Ob* o = add(WALL, {c, random(2) ? ground() : 1.2f, FAR_}, g, 1); if (o) o->t = rnd(2.4f, 3.6f); } spawnT = 0.24f; }
  if (random(100) < (k == 2 ? 16 : 50)) { Ob* o = add(SHIP, {rnd(-HX, HX), rnd(-HY + 1, HY), FAR_}, 1.0f, 2 + lap); if (o) o->t = rnd(1.2f, 2.4f); }
  if (random(100) < (k == 2 ? 5 : 16)) add(RING, {k == 2 ? sinf(wave) * 3.4f : rnd(-HX, HX) * 0.8f, rnd(-HY, HY) * 0.7f, FAR_}, 1.7f, 0);
}
static void enemyFire(const Ob& o, float sp, float ox = 0) { Ob* b = add(BOLT, {o.p.x + ox, o.p.y, o.p.z - 1}, 0.4f, 1); if (!b) return; const float t = max(0.3f, (o.p.z - sh.z) / sp); b->v = {(sh.x + vel.x * 0.25f - b->p.x) / t, (sh.y + vel.y * 0.2f - b->p.y) / t, -sp}; }
static void update(float dt) {
  const float sp = speed(); dist += sp * dt; stageT += dt; combo = max(0.0f, combo - dt); hurt = max(0.0f, hurt - dt * 1.6f);
  float ix = (keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0), iy = (keyDown(BTN_UP) ? 1 : 0) - (keyDown(BTN_DOWN) ? 1 : 0);
  if (imu) { float x, y; if (tiltRead(x, y)) { ix = constrain(ix + x * 2.6f, -1.0f, 1.0f); iy = constrain(iy + y * 2.6f, -1.0f, 1.0f); } else imu = false; }      // на себе — вгору, як у літаку
  vel.x += (ix * 9.5f - vel.x) * min(1.0f, dt * 7); vel.y += (iy * 7.5f - vel.y) * min(1.0f, dt * 7); sh.x = constrain(sh.x + vel.x * dt, -HX, HX); sh.y = constrain(sh.y + vel.y * dt, -3.3f, HY); roll += (-vel.x * 0.075f - roll) * min(1.0f, dt * 8); pitch += (vel.y * 0.05f - pitch) * min(1.0f, dt * 8);
  cam.x += (sh.x * 0.82f - cam.x) * min(1.0f, dt * 6); cam.y += (sh.y * 0.8f + 0.75f - cam.y) * min(1.0f, dt * 6); for (auto& s : m->star) { s.z -= sp * dt * (stage % 3 == 1 ? 1 : 0.25f); } stars(false);
  if ((fireT -= dt) <= 0 && keyDown(BTN_A)) { fireT = 0.13f; for (auto& s : m->s) if (!s.on) { static int side = 1; side = -side; s.p = {sh.x + side * 0.45f, sh.y, sh.z + 1}; s.on = true; buzTone(1500, 8); break; } }
  for (auto& s : m->s) if (s.on) { s.p.z += 62 * dt; if (s.p.z > FAR_) { s.on = false; continue; }
    Ob* near = nullptr; float bz = 99; for (auto& o : m->o) if (o.on && (o.k == SHIP || o.k == ROCK || o.k == BOSS || o.k == TOWER || o.k == WALL)) {
      const float dz = fabsf(o.p.z - s.p.z); bool h; if (o.k == TOWER) h = dz < 1.6f && fabsf(o.p.x - s.p.x) < o.s && s.p.y < o.p.y + o.t; else if (o.k == WALL) h = dz < 2.5f && fabsf(o.p.x - s.p.x) < o.s && (!o.hp || (s.p.y > o.p.y && s.p.y < o.p.y + o.t)); else { const float r = (o.k == BOSS ? 2.6f : o.k == ROCK ? o.s * 1.1f : 1.5f) + 0.3f, ex = o.p.x - s.p.x, ey = o.p.y - s.p.y; h = dz < 2 && ex * ex + ey * ey < r * r; }      // трохи допомоги прицілу
      if (h && o.p.z < bz) { bz = o.p.z; near = &o; } }
    if (near) { s.on = false; Ob& o = *near; float x, y; if (o.k == TOWER || o.k == WALL) { if (proj(s.p, x, y)) gBurst(x, y, 3, 20, 0.2f); continue; } o.hp--; o.hit = 0.08f; if (proj(s.p, x, y)) gBurst(x, y, 4, 30, 0.25f); if (o.hp <= 0) { o.on = false; if (o.k == BOSS) { for (int i = 0; i < 5; i++) blast({o.p.x + rnd(-3, 3), o.p.y + rnd(-2, 2), o.p.z}, 14, i ? 0 : 1000 + lap * 500); gShake(7); ledFlash(255, 255, 255, 500); hp = min(100, hp + 30); score += stage % 3 == 2 ? 500 : 0; if (stage % 3 == 2) lap++; begin((stage + 1) % 3); audioTone(523, 80); audioTone(659, 80); audioTone(784, 80); audioTone(1047, 160); return; } combo = 2.5f; chain = min(chain + 1, 9); blast(o.p, 12, (o.k == SHIP ? 100 : 40) + (chain > 1 ? chain * 10 : 0)); if (o.k == SHIP && random(6) == 0) add(RING, o.p, 1.7f, 0); } } }
  if (combo <= 0) chain = 0;
  for (auto& o : m->o) if (o.on) {
    o.r += dt * (o.k == ROCK ? 1.4f : 2); o.hit = max(0.0f, o.hit - dt); if (o.k == BOSS) {
      bossT += dt; const float tz = 24 + sinf(bossT * 0.6f) * 5; o.p.z += (tz - o.p.z) * min(1.0f, dt * 1.4f); o.p.x += (sinf(bossT * 0.9f) * 5 - o.p.x) * min(1.0f, dt * 2); o.p.y += (cosf(bossT * 1.3f) * 2 - o.p.y) * min(1.0f, dt * 2);
      if ((o.t -= dt) <= 0 && bossT > 1.5f) { static int n; const bool burst = ++n % 4 != 0; o.t = burst ? 0.28f : 1.5f; enemyFire(o, 22 + lap * 2, (n & 1 ? 2.6f : -2.6f)); audioTone(420, 15); } continue; }
    o.p.x += o.v.x * dt; o.p.y += o.v.y * dt; o.p.z += (o.k == BOLT ? o.v.z : o.k == SHIP ? -sp * 0.72f : -sp) * dt; if (o.k == SHIP) { o.p.x += sinf(o.r * 1.2f) * 3 * dt; if ((o.t -= dt) <= 0 && o.p.z > 14 && o.p.z < 48) { o.t = rnd(1.4f, 2.6f); enemyFire(o, 24 + lap * 2); } }
    if (o.p.z < 0.8f) { o.on = false; continue; } const float dz = fabsf(o.p.z - sh.z), dx = fabsf(o.p.x - sh.x), dy = fabsf(o.p.y - sh.y); if (dz > 2.5f) continue;
    if (o.k == TOWER) { if (dz < 1.2f && dx < o.s + 0.7f && sh.y < o.p.y + o.t + 0.2f) ouch(18); } else if (o.k == WALL) { if (dz < 2.5f && dx < o.s + 0.5f && (!o.hp || (sh.y > o.p.y - 0.3f && sh.y < o.p.y + o.t + 0.3f))) { ouch(15); if (!o.hp) vel.x = o.p.x > sh.x ? -9 : 9; } }
    else if (o.k == RING) { if (dz < 0.8f) { o.on = false; if (dx * dx + dy * dy < 4) { hp = min(100, hp + 12); score += 50; float x, y; if (proj(sh, x, y)) gPop(x, y - 10, "+12 HP"); audioTone(880, 40); audioTone(1175, 40); audioTone(1568, 70); ledFlash(0, 255, 120, 180); } } }
    else if (o.k == BOLT) { if (dz < 0.7f && dx < 0.95f && dy < 0.6f) { o.on = false; ouch(10); } } else if (dz < 1.2f && dx * dx + dy * dy < (o.s + 0.9f) * (o.s + 0.9f)) { o.on = false; blast(o.p, 14, 0); ouch(20); }
  }
  if (!bossOn && (stageT > 28 + lap * 4 || bossT < -9)) { bossOn = true; bossT = 0; for (auto& o : m->o) if (o.k != BOLT && o.p.z > 30) o.on = false; Ob* b = add(BOSS, {0, 3, FAR_ + 10}, 1.9f, 45 + lap * 20 + stage * 8); if (b) b->t = 2; else bossOn = false; for (int i = 0; i < 3; i++) { audioTone(220, 120); audioTone(180, 120); } gPop(64, 24, "WARNING"); }
  spawn(dt);
}

// ── Кадр ─────────────────────────────────────────────────────────────────────
static void dot3(const V& p, int v) { float x, y; if (!proj(p, x, y) || x < 0 || x > 127 || y < 0 || y > 63) return; const int X = (int)x, Y = (int)y; if (v > BAY[Y & 3][X & 3]) fb[(Y >> 3) * 128 + X] |= 1 << (Y & 7); }
static void backdrop() {
  const int k = stage % 3; for (auto& s : m->star) if (k == 1 || s.y > 2) dot3(s, 255); if (k == 1) return;
  const float hz = 32 + (cam.y) * F / 400; if (k == 0) { const float sx = 92 - cam.x * 1.5f; for (int y = -9; y <= 9; y++) { const int w = (int)sqrtf(81 - y * y); if (((int)hz - 12 + y) < (int)hz) for (int x = -w; x <= w; x++) { const int X = (int)sx + x, Y = (int)hz - 12 + y; if ((unsigned)X < 128 && (unsigned)Y < 64 && !(y > 0 && (y & 1))) fb[(Y >> 3) * 128 + X] |= 1 << (Y & 7); } } }      // сонце в смужку
  for (int x = 0; x < 128; x++) { const float u = (x + cam.x * 2) * 0.09f; const int h = (int)(4 + 3 * sinf(u) + 2 * sinf(u * 2.3f + 1) + (k == 2 ? 3 : 0)); for (int y = (int)hz - h; y <= (int)hz; y++) if ((unsigned)y < 64) { const uint8_t q = 1 << (y & 7); uint8_t& c = fb[(y >> 3) * 128 + x]; if (y == (int)hz - h) c |= q; else c &= ~q; } }      // гори
  const float g = ground(), step = 4, off = fmodf(dist, step); for (float z = step - off; z < 34; z += step) { const int y = (int)(32 - (g - cam.y) * F / max(z, 0.7f)); if (y > (int)hz && y < 64) for (int x = z > 20 ? y & 1 : 0; x < 128; x += z > 20 ? 4 : z > 10 ? 2 : 1) fb[(y >> 3) * 128 + x] |= 1 << (y & 7); }      // сітка поверхні
  const float cx = floorf(cam.x / step) * step; for (int i = -9; i <= 9; i++) { const float X = cx + i * step; float x0, y0, x1, y1; if (proj({X, g, FAR_}, x0, y0) && proj({X, g, 6}, x1, y1)) { const int n = 64 - (int)y0; for (int s = 9; s < n; s++) { const float t = s / (y1 - y0); const int x = (int)(x0 + (x1 - x0) * t), y = (int)y0 + s; if ((unsigned)x < 128 && (unsigned)y < 64 && (s > 22 || (s & 1))) fb[(y >> 3) * 128 + x] |= 1 << (y & 7); } } }
}
static void ringShape(const V& p, float r) { for (int i = 0; i < 10; i++) { const float a = i * 0.628f, b = a + 0.628f, q = r * 0.76f; const V A = {p.x + cosf(a) * r, p.y + sinf(a) * r, p.z}, B = {p.x + cosf(b) * r, p.y + sinf(b) * r, p.z}, C = {p.x + cosf(b) * q, p.y + sinf(b) * q, p.z}, D = {p.x + cosf(a) * q, p.y + sinf(a) * q, p.z}; const int c = (i + (int)(millis() / 90)) % 5 ? 420 : 100; tri(A, B, C, c, true); tri(A, C, D, c, true); } }
static void ship() {
  if (st == DEAD) return; if (hurt > 0 && ((int)(hurt * 20) & 1)) return; mesh(MDL(SV, SF), sh, 1.2f, -pitch - 0.12f, -vel.x * 0.02f, roll, false); flush();
  float x, y; const float l = 0.7f + rnd(0, 0.9f), c = cosf(roll), s = sinf(roll); for (int k = -1; k <= 1; k += 2) { V p = {sh.x + k * 0.22f * c, sh.y + k * 0.22f * s + 0.08f, sh.z - 0.7f}; if (proj(p, x, y)) { const float r = 0.6f + l * 1.2f; u8g2.setDrawColor(1); u8g2.drawDisc((int)x, (int)y, (int)r); } }      // вогонь двигунів
}
static void windows(const Ob& o) {                            // вежа зблизька — з вікнами
  const float z = o.p.z - o.s; if (z < 1 || z > 26) return; u8g2.setDrawColor(0); const int w = max(1, (int)(0.26f * F / z)), h = max(1, (int)(0.34f * F / z));
  for (float yy = 0.7f; yy < o.t - 0.6f; yy += 1.1f) for (int k = -1; k <= 1; k++) { float x, y; if (((int)(yy * 7) + k + (int)(o.r * 9)) % 5 == 0 || !proj({o.p.x + k * o.s * 0.58f - 0.13f, o.p.y + yy + 0.34f, z}, x, y)) continue; if (x > -20 && x < 128 && y > -20 && y < 64) { const int X = max(0, (int)x), Y = max(0, (int)y), W = (int)x + w - X, H = (int)y + h - Y; if (W > 0 && H > 0) u8g2.drawBox(X, Y, W, H); } }
  u8g2.setDrawColor(1);
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fb = u8g2.getBufferPtr(); nt = 0; backdrop();
  static uint8_t q[NO]; int n = 0; for (int i = 0; i < NO; i++) if (m->o[i].on && m->o[i].k != BOLT) { int j = n++; while (j && m->o[q[j - 1]].p.z < m->o[i].p.z) { q[j] = q[j - 1]; j--; } q[j] = i; }      // від далеких до близьких, кожен — окремо й з обвідкою
  float x, y;
  for (int i = 0; i < n; i++) { const Ob& o = m->o[q[i]]; const bool wh = o.hit > 0; switch (o.k) {
    case TOWER: box(o.p, o.s, o.t, o.s, 230); flush(); windows(o); break; case WALL: box(o.p, o.s, o.hp ? o.t : 11, 2.6f, o.hp ? 255 : 210); flush(); break; case ROCK: mesh(MDL(RV, RF), o.p, o.s, o.r, o.r * 0.7f, 0, wh); flush(); break;
    case SHIP: mesh(MDL(EV, EF), o.p, 1.15f, 0, 0, sinf(o.r * 1.2f) * 0.5f, wh); flush(); break; case BOSS: mesh(MDL(BV, BF), o.p, 1.9f, sinf(o.r * 0.3f) * 0.15f, sinf(o.r * 0.4f) * 0.35f, sinf(o.r * 0.25f) * 0.2f, wh); flush(); if (((millis() >> 6) & 7) && proj({o.p.x, o.p.y, o.p.z - 1.6f}, x, y)) { u8g2.setDrawColor(0); u8g2.drawDisc((int)x, (int)y, 3); u8g2.setDrawColor(1); u8g2.drawDisc((int)x, (int)y, 1 + (o.t < 0.3f)); } break; case RING: ringShape(o.p, o.s); flush(false); break; default: break; } }
  for (auto& o : m->o) if (o.on && o.k == BOLT && proj(o.p, x, y) && x > -9 && x < 137 && y > -9 && y < 73) { const int r = max(1, (int)(24 / o.p.z)); u8g2.setDrawColor(0); u8g2.drawDisc((int)x, (int)y, r + 1); u8g2.setDrawColor(1); if ((millis() >> 5) & 1) u8g2.drawDisc((int)x, (int)y, r); else u8g2.drawCircle((int)x, (int)y, r); }
  for (auto& s : m->s) if (s.on) { float x2, y2; if (proj(s.p, x, y) && proj({s.p.x, s.p.y, s.p.z + 2.5f}, x2, y2)) u8g2.drawLine((int)x, (int)y, (int)x2, (int)y2); }
  if (st == PLAY) { if (proj({sh.x + vel.x * 0.1f, sh.y + vel.y * 0.1f, 26}, x, y)) { u8g2.setDrawColor(2); const int X = (int)x, Y = (int)y; u8g2.drawFrame(X - 4, Y - 4, 9, 9); u8g2.drawHLine(X - 1, Y - 4, 3); u8g2.drawHLine(X - 1, Y + 4, 3); u8g2.drawVLine(X - 4, Y - 1, 3); u8g2.drawVLine(X + 4, Y - 1, 3); u8g2.setDrawColor(1); } } ship();
  gFxDraw(dt); u8g2.setFont(u8g2_font_4x6_tf); char b[16]; static float shp = 100; shp += (hp - shp) * min(1.0f, uiDt() * 8); u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 38, 7); snprintf(b, sizeof b, "%u", (unsigned)score); const int w = u8g2.getStrWidth(b); u8g2.drawBox(126 - w, 0, w + 2, 7); u8g2.setDrawColor(1); u8g2.drawFrame(1, 1, 36, 5); if (hp > 0) u8g2.drawBox(2, 2, max(1, (int)(shp * 0.34f)), 3); u8g2.drawStr(127 - w, 6, b);
  if (bossOn) for (auto& o : m->o) if (o.on && o.k == BOSS) { const int full = 45 + lap * 20 + stage * 8; u8g2.setDrawColor(0); u8g2.drawBox(31, 58, 66, 6); u8g2.setDrawColor(1); u8g2.drawFrame(32, 59, 64, 4); u8g2.drawBox(32, 59, 64 * o.hp / full, 4); }
}
static void titleBack(float t, float dt) {
  if (!m) { m = (Mem*)bigCalloc(sizeof(Mem)); if (!m) return; stars(true); } fb = u8g2.getBufferPtr(); nt = 0; cam = {0, 0, 0}; for (auto& s : m->star) { s.z -= dt * 14; dot3(s, 255); } stars(false);
  mesh(MDL(SV, SF), {-3.9f, -0.5f + sinf(t) * 0.3f, 6}, 1.35f, -0.7f, 0.5f + sinf(t * 0.7f) * 0.4f, sinf(t * 0.9f) * 0.5f, false); flush(); mesh(MDL(EV, EF), {4.1f, -0.6f + sinf(t + 2) * 0.3f, 6}, 1.35f, -0.7f, sinf(t * 0.8f) * 0.6f, 0, false); flush();
}
void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); bestOk = true; } const float dt = gDt();
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) start(); else if (a == G_EXIT) { lose(); leave(); currentMode = MODE_GAMES; } return; }
  if (st == TITLE) { GAct a = gTitle("NOVA", "arrows fly   A fire   B pause", best, titleBack); if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY) { keyConsumeAll(); start(); } return; }
  if (st == OVER) { GAct a = gOver("SHOT DOWN", score, best, record); if (a == G_RESTART) start(); else if (a == G_EXIT) { leave(); keyConsumeAll(); } ledFlashUpdate(); return; }
  if (keyPressed(BTN_B)) { gPauseOpen(); return; }
  if (st == DEAD) { deadT += dt; for (auto& o : m->o) if (o.on && o.k != BOSS) o.p.z -= speed() * dt * 0.4f; draw(dt); gPresent(dt); if (deadT > 1.4f) { st = OVER; if (record) sndSnakeWin(); } ledFlashUpdate(); return; }
  if (st == INTRO) {
    static const char* const N[3] = {"Planet", "Asteroids", "Canyon"}; stageT += dt; const float k = stageT; sh.z = 5 - 9 * powf(max(0.0f, 1 - k / 1.3f), 2); dist += speed() * dt; draw(dt); char b[24]; snprintf(b, sizeof b, "%s", N[stage % 3]); const int x = (int)(64 + 140 * powf(max(0.0f, 1 - k * 2.2f), 2) - 140 * powf(max(0.0f, (k - 1.4f) * 2.5f), 2)); u8g2.setFont(u8g2_font_ncenB10_tf); const int w = u8g2.getStrWidth(b);
    u8g2.setClipWindow(0, 0, 128, 64); u8g2.setDrawColor(0); if (x - w / 2 - 5 < 128 && x + w / 2 + 5 > 0) { const int l = max(0, x - w / 2 - 5), r = min(127, x + w / 2 + 5); u8g2.drawBox(l, 14, r - l, 17); } u8g2.setDrawColor(1); if (x - w / 2 >= 0) u8g2.drawStr(x - w / 2, 27, b); u8g2.setMaxClipWindow(); gPresent(dt); if (k > 1.8f) { st = PLAY; stageT = 0; sh.z = 5; } ledFlashUpdate(); return;
  }
  update(dt); draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Nova
void gameNovaReset() { Nova::leave(); }
void gameNovaRun() { Nova::run(); }
