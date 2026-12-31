// Voltix — PARKOUR: тривимірний паркур від третьої особи
#ifdef BOARD_ULTRA
#pragma GCC optimize("O2")      // швидкість; на старій платі гра вантажиться в малу пам'ять, там важливіший розмір
#endif
// ──────────────────────────────────────────────────────────────────────────────
// Шість рівнів (дахи, будова, порт, нічний потяг, бабусина кухня, вежа), контрольні точки, монети, медалі, привид найкращого забігу, вбрання
// за монети й перегони вдвох по радіо. Рівень — короткий список команд (платформа, бар'єр, стіна…): з нього «черепаха» будує коробки, маршрут
// і декорації. Тим самим маршрутом бігає бот — він показує рівень у меню й перевіряє в емуляторі, що кожен рівень можна пройти.
// ↑ — бігти, ←/→ — повертати, A — стрибок (біля перешкоди — перескок, біля краю — підтягування, уздовж стіни тримати — біг по стіні), ↓ — підкат або перекид, B — пауза.
#include "r3d.h"
#include "../system/mp.h"

namespace Parkour {
static const float PI_ = 3.1415927f, HP = 1.5707963f;
enum { L0 = 0, L1 = 24, L2 = 56, L3 = 120, L4 = 184, L5 = 255 };      // чисті рівні сірого: 0, 2, 4, 8, 12 і 16 точок із 16
static float wrap(float a) { while (a > PI_) a -= 2 * PI_; while (a < -PI_) a += 2 * PI_; return a; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float ease(float k) { return k * k * (3 - 2 * k); }

// ── Рівні ────────────────────────────────────────────────────────────────────
// Довжина й ширина — у півметрах, проміжок і висота — у дециметрах. Проміжок рахується від краю попередньої платформи.
enum : uint8_t { PLAT, VLT, BAR, WRUN, TURN, SETM, MOVE, CRMB, PAD, FLAG, GOAL, COIN, ARC, TEXT, SWEEP, PROP };
struct Op { uint8_t op; int8_t a, b, c, d, e; };
// PLAT довжина, проміжок, вище на, ширина, вбік · VLT де, висота, товщина · BAR де, просвіт, висота, товщина · WRUN як PLAT, e — з якого боку стіна · TURN бік · SETM розмах (дм), період (0,1 с)
// MOVE довжина, проміжок, вище на, ширина, вид (1 вбік, 2 уперед, 3 угору) · CRMB скільки, проміжок, вище на, розмір · PAD де · FLAG/GOAL де · COIN де, скільки, висота, крок (дм), вбік · SWEEP скільки, просвіт, швидкість · PROP де, вбік, розмір (дм), висота, вигляд
static const Op ROOFS[] = {
  {PLAT, 40, 0, 0, 14, 0}, {TEXT, 2, 0}, {COIN, 10, 3, 10, 14, 0}, {TEXT, 14, 1}, {VLT, 24, 9, 5}, {PROP, 33, 4, 14, 12, 0}, {TEXT, 32, 2}, {ARC}, {PLAT, 30, 26, -3, 14, 0}, {TEXT, 5, 3}, {BAR, 15, 10, 7, 6}, {COIN, 22, 3, 10, 12, 0},
  {TEXT, 24, 4}, {PLAT, 24, 30, 17, 14, 0}, {FLAG, 6}, {PROP, 5, -5, 16, 9, 0}, {TURN, 1}, {ARC}, {PLAT, 34, 28, -4, 12, 0}, {VLT, 11, 8, 12}, {COIN, 12, 2, 18, 8, 0}, {VLT, 22, 11, 5}, {TURN, -1}, {ARC}, {PLAT, 24, 32, -3, 12, 0}, {TEXT, 6, 5}, {COIN, 8, 3, 10, 14, 1},
  {WRUN, 24, 78, 0, 12, 1}, {FLAG, 6}, {TEXT, 8, 6}, {ARC}, {PLAT, 28, 26, -36, 14, 0}, {BAR, 17, 10, 7, 6}, {PROP, 6, 5, 12, 10, 0}, {PLAT, 22, 34, 6, 12, 0}, {TURN, -1}, {PLAT, 24, 28, 15, 12, 0}, {VLT, 12, 9, 5}, {COIN, 16, 3, 10, 12, 0}, {ARC}, {PLAT, 10, 32, -4, 8, 0}, {ARC}, {PLAT, 10, 34, 4, 8, 2}, {PLAT, 34, 30, -10, 14, 0}, {GOAL, 20}};
static const Op SITE[] = {
  {PLAT, 30, 0, 0, 14, 0}, {VLT, 14, 9, 10}, {COIN, 20, 3, 10, 12, 0}, {PLAT, 26, 14, 0, 2, 0}, {COIN, 6, 5, 10, 18, 0}, {PLAT, 26, 18, 5, 14, 0}, {BAR, 12, 10, 6, 5}, {TURN, 1}, {ARC}, {PLAT, 28, 30, 14, 12, 0}, {VLT, 9, 10, 5}, {FLAG, 14}, {SETM, 44, 62}, {TEXT, 18, 7}, {MOVE, 7, 12, -2, 7, 3}, {PLAT, 24, 14, 0, 12, 0}, {TURN, -1},
  {PLAT, 22, 18, 0, 2, 0}, {COIN, 5, 4, 10, 18, 0}, {PLAT, 20, 20, -4, 12, 0}, {VLT, 11, 9, 5}, {TEXT, 8, 8}, {CRMB, 3, 22, 0, 6}, {PLAT, 32, 24, 0, 14, 0}, {FLAG, 6}, {BAR, 14, 10, 6, 5}, {TURN, -1}, {WRUN, 32, 82, 0, 12, -1}, {VLT, 16, 10, 5}, {TURN, 1}, {SETM, 34, 52}, {MOVE, 8, 26, 0, 8, 1}, {PLAT, 28, 26, 4, 12, 0}, {FLAG, 5},
  {VLT, 13, 9, 14}, {PAD, 23}, {PLAT, 24, 26, 32, 14, 0}, {COIN, 5, 3, 10, 12, 0}, {BAR, 14, 10, 6, 5}, {PLAT, 24, 16, -6, 2, 0}, {COIN, 6, 5, 10, 18, 0}, {PLAT, 34, 24, -30, 14, 0}, {VLT, 13, 9, 5}, {GOAL, 24}};
static const Op PORT[] = {
  {PLAT, 24, 0, 0, 10, 0}, {VLT, 14, 10, 6}, {ARC}, {PLAT, 24, 30, 0, 5, 0}, {COIN, 8, 4, 10, 14, 0}, {PLAT, 24, 24, 26, 5, 0}, {ARC}, {PLAT, 28, 34, -26, 14, 0}, {BAR, 13, 10, 7, 6}, {FLAG, 18}, {TURN, -1}, {WRUN, 30, 84, 0, 10, 1}, {VLT, 17, 9, 5}, {PLAT, 24, 26, 26, 5, 0}, {PLAT, 24, 0, 26, 5, 0}, {COIN, 6, 5, 10, 14, 0}, {ARC}, {PLAT, 24, 40, -26, 10, 0},
  {FLAG, 6}, {TURN, 1}, {SETM, 27, 56}, {MOVE, 12, 24, 0, 7, 1}, {ARC}, {PLAT, 24, 26, 0, 10, 0}, {BAR, 12, 10, 7, 6}, {TURN, 1}, {CRMB, 4, 24, 0, 5}, {PLAT, 24, 24, 0, 10, 0}, {FLAG, 6}, {VLT, 13, 11, 5}, {WRUN, 16, 80, 0, 10, -1}, {PAD, 12}, {PLAT, 24, 26, 26, 10, 0}, {COIN, 6, 4, 10, 14, 0}, {TURN, -1}, {SETM, 90, 80}, {MOVE, 12, 14, 0, 5, 2}, {PLAT, 24, 16, 0, 10, 0},
  {FLAG, 5}, {BAR, 13, 10, 7, 6}, {ARC}, {PLAT, 24, 42, -26, 5, 0}, {VLT, 13, 9, 5}, {ARC}, {PLAT, 34, 40, 0, 10, 0}, {GOAL, 24}};
static const Op TRAIN[] = {
  {PLAT, 30, 0, 0, 6, 0}, {TEXT, 6, 9}, {COIN, 10, 4, 10, 16, 0}, {ARC}, {PLAT, 30, 14, 0, 6, 0}, {VLT, 16, 9, 6}, {PLAT, 30, 14, 0, 6, 0}, {COIN, 8, 5, 5, 16, 0}, {PLAT, 36, 14, -14, 6, 0}, {VLT, 13, 9, 14}, {FLAG, 20}, {VLT, 27, 9, 14}, {PLAT, 30, 14, 14, 6, 0}, {ARC}, {PLAT, 24, 36, 0, 6, 0}, {VLT, 13, 10, 5},
  {WRUN, 30, 82, 0, 6, 1}, {FLAG, 6}, {COIN, 12, 4, 5, 14, 0}, {PLAT, 26, 14, -14, 6, 0}, {VLT, 14, 13, 20}, {PLAT, 30, 16, 14, 6, 0}, {VLT, 16, 9, 6}, {CRMB, 3, 20, 0, 6}, {PLAT, 28, 20, 0, 6, 0}, {FLAG, 6}, {VLT, 17, 9, 6}, {WRUN, 26, 84, 0, 6, -1}, {COIN, 10, 4, 5, 14, 0}, {ARC}, {PLAT, 30, 38, 0, 6, 0}, {VLT, 15, 11, 6}, {PLAT, 36, 14, 0, 6, 0}, {GOAL, 26}, {SWEEP, 5, 12, 15}};
static const Op KITCHEN[] = {
  {PLAT, 30, 0, 0, 14, 0}, {VLT, 14, 8, 14}, {TEXT, 4, 10}, {COIN, 20, 3, 10, 12, 0}, {ARC}, {PLAT, 20, 28, 6, 10, 0}, {BAR, 11, 10, 9, 9}, {PLAT, 26, 26, 20, 12, 0}, {FLAG, 5}, {VLT, 14, 9, 9}, {TURN, 1}, {CRMB, 4, 22, 2, 5}, {PLAT, 20, 24, -10, 12, 0}, {TEXT, 6, 11}, {PAD, 15}, {PLAT, 24, 26, 34, 12, 0}, {COIN, 6, 4, 10, 12, 0}, {TURN, -1}, {ARC}, {PLAT, 24, 30, -34, 14, 0},
  {FLAG, 6}, {BAR, 14, 10, 9, 9}, {WRUN, 32, 84, 0, 12, 1}, {VLT, 17, 10, 9}, {SETM, 80, 76}, {MOVE, 8, 14, 0, 8, 2}, {PLAT, 24, 16, 4, 12, 0}, {FLAG, 5}, {VLT, 12, 9, 5}, {COIN, 14, 3, 10, 12, 0}, {TURN, 1}, {PLAT, 24, 20, 0, 2, 0}, {COIN, 6, 5, 10, 18, 0}, {PLAT, 20, 22, 14, 10, 0}, {PAD, 15}, {PLAT, 24, 24, 34, 14, 0}, {TURN, -1}, {WRUN, 24, 84, -4, 12, -1}, {FLAG, 6}, {CRMB, 3, 24, -3, 6}, {PLAT, 34, 26, -24, 14, 0}, {BAR, 13, 10, 9, 9}, {GOAL, 24}};
static const Op TOWER[] = {
  {PLAT, 28, 0, 0, 12, 0}, {VLT, 14, 10, 5}, {TEXT, 5, 12}, {WRUN, 30, 80, 4, 10, -1}, {BAR, 16, 10, 6, 5}, {PLAT, 20, 26, 22, 10, 0}, {FLAG, 5}, {COIN, 9, 3, 10, 12, 0}, {TURN, 1}, {SETM, 60, 66}, {MOVE, 7, 12, -2, 7, 3}, {PLAT, 28, 14, 0, 10, 0}, {VLT, 13, 11, 5}, {TURN, -1}, {CRMB, 4, 28, 3, 5}, {PLAT, 22, 28, 4, 10, 0}, {FLAG, 5}, {PAD, 17}, {PLAT, 22, 26, 36, 10, 0},
  {TURN, -1}, {PLAT, 24, 18, 0, 2, 0}, {COIN, 6, 5, 10, 18, 0}, {PLAT, 28, 22, 12, 14, 0}, {FLAG, 5}, {VLT, 11, 9, 14}, {TURN, 1}, {WRUN, 14, 86, 0, 10, 1}, {WRUN, 32, 84, 2, 10, -1}, {FLAG, 6}, {BAR, 16, 10, 6, 5}, {COIN, 21, 3, 10, 10, 0}, {SETM, 40, 48}, {MOVE, 7, 26, 0, 7, 1}, {CRMB, 2, 28, 6, 5}, {PLAT, 22, 26, 14, 10, 0}, {FLAG, 5}, {TURN, 1}, {PLAT, 22, 24, 0, 10, 0}, {PAD, 15}, {PLAT, 28, 26, 34, 10, 0}, {VLT, 13, 10, 5}, {TURN, -1},
  {ARC}, {PLAT, 20, 44, -6, 10, 0}, {WRUN, 32, 86, 0, 12, 1}, {FLAG, 5}, {VLT, 17, 9, 5}, {ARC}, {PLAT, 34, 42, -28, 14, 0}, {GOAL, 22}};
#define OPS(a) a, sizeof a / sizeof a[0]
struct Lvl { const char* name; const char* note; const Op* op; uint8_t n; uint16_t gold, silver; };      // медалі — у десятих секунди
static const Lvl LV[] = {{"Rooftops", "mind the pigeons", OPS(ROOFS), 320, 450}, {"Building site", "helmet? what helmet?", OPS(SITE), 460, 640}, {"Container port", "all boxes, no cats", OPS(PORT), 560, 780}, {"Night train", "no ticket needed up here", OPS(TRAIN), 470, 660}, {"Granny's kitchen", "you are 5 cm tall today", OPS(KITCHEN), 580, 800}, {"Voltix tower", "the lift is broken", OPS(TOWER), 660, 920}};
static const int NL = 6;
static const char* const HINT[] = {"UP: run    < >: turn", "A by a box: vault", "A: jump the gap", "DOWN: slide under", "Too high? Jump, you'll climb", "Hold A along a wall: wall-run", "Hold DOWN when you land: roll", "This lift works. Rare thing", "Planks are tired. Do not stand", "Bridges! DOWN: slide under them", "Do not wake the cat", "Jelly bounces. Science!", "Release A: jump off the wall"};
static const char* const FELL[] = {"Gravity: still works", "Down is also a way", "The pigeons gave it 3/10", "Mind the gap!", "Nice view, wrong speed", "That was not a shortcut", "The floor says hello", "Insurance said no"};

// ── Світ ─────────────────────────────────────────────────────────────────────
enum Kind : uint8_t { SOLID, MOVER, CRUMB, BOUNCE, SWEEPER, DECO };
enum Sty : uint8_t { S_PLAT, S_VAULT, S_BAR, S_WALL, S_MOVE, S_CRUMB, S_PAD, S_SWEEP, S_POST, S_FAR, S_PROP };
struct Bx { float x0, x1, y0, y1, z0, z1, off, d, a, per, t; Kind k; Sty s; uint8_t ax, seed; };      // ax: 0 x, 1 y, 2 z; off — зсув зараз, d — за останній крок
enum : uint8_t { W_JUMP = 1, W_SLIDE = 2, W_WALL = 4, W_REL = 8, W_ROLL = 16, W_CP = 32, W_FIN = 64, W_WAIT = 128 };
struct Wp { V3 p; float cum; uint8_t act; int8_t box; };
struct Coin { V3 p; bool got; };
struct Tip { float x, z; uint8_t i; bool on; };
struct Gs { int16_t x, y, z; uint8_t yaw, an; };              // точка привида: 1/32 м
static const int NB = 118, NW = 120, NC = 56, NT = 6, NG = HAS_PSRAM ? 620 : 310; static const float GHZ = HAS_PSRAM ? 6 : 3;      // легка плата пише привид удвічі рідше: пам'яті обмаль
struct Track { uint16_t n, cs; Gs s[NG]; }; struct Puff { V3 p, v; float t; uint8_t tone, size; };
struct World { Bx b[NB]; Wp w[NW]; Coin c[NC]; Tip t[NT]; uint8_t sky[256]; Track rec, gh; Puff puff[40]; };
static World* W = nullptr; static int nb, nw, nc, nt, lvl, theme; static float wt, total, lowY;
static bool night() { return theme == 3 || theme == 5; }
static float rnd(float a, float b) { return a + (b - a) * (random(10000) / 10000.0f); }

static struct { float x, y, z, len, w, blen, amp; int d, box, mode; bool pad, arc; } tu;      // «черепаха»: лівий нижній кут не потрібен — лише початок платформи й напрямок
static V3 at(float s, float q, float y = 0) { static const int8_t FX[4] = {0, 1, 0, -1}, FZ[4] = {1, 0, -1, 0}; const int fx = FX[tu.d], fz = FZ[tu.d]; return {tu.x + fx * s + fz * q, tu.y + y, tu.z + fz * s - fx * q}; }
static Bx* addBox(float s0, float s1, float q0, float q1, float y1, float h, Kind k, Sty st) {
  if (nb >= NB) return &W->b[NB - 1]; const V3 a = at(s0, q0), b = at(s1, q1); Bx& o = W->b[nb++]; memset(&o, 0, sizeof o); o.x0 = min(a.x, b.x); o.x1 = max(a.x, b.x); o.z0 = min(a.z, b.z); o.z1 = max(a.z, b.z); o.y1 = tu.y + y1; o.y0 = o.y1 - h; o.k = k; o.s = st; o.seed = nb * 37; return &o;
}
static void addWp(const V3& p, uint8_t act, int box = -1) { if (nw < NW) W->w[nw++] = {p, 0, act, (int8_t)box}; }
static void addCoin(const V3& p) { if (nc < NC) W->c[nc++] = {p, false}; }
static float thick() { return theme == 0 ? 30 : theme == 1 ? .5f : theme == 5 ? 40 : tu.y + (theme == 2 ? 4 : theme == 3 ? 3 : 14); }      // будинок, плита, контейнери до води, вагон, стос до столу
static void plat(float len, float gap, float dy, float w, float q, int wall, Kind k, Sty st) {      // наступна платформа разом із точками маршруту
  const float edge = tu.blen - .5f, by = tu.mode == 3 ? -tu.amp : 0; const int from = tu.mode ? tu.box : -1; const V3 a = at(tu.len, clampf(q, -tu.w / 2, tu.w / 2));
  if (!tu.pad) { if (wall) { addBox(tu.len - 2, tu.len + gap + .8f, wall * 1.3f, wall * 1.9f, 4.2f, theme == 3 ? 4.6f : 9, SOLID, S_WALL); addWp(at(tu.blen - 3.5f, wall * .7f), 0, from); addWp(at(edge, wall * .75f), W_WALL, from); addWp(at(tu.len + gap - 1.8f, wall * .95f), W_REL); }
    else if (gap > .5f || dy > .35f) addWp(at(gap > .5f ? edge : edge - .5f, clampf(q, -tu.w / 2 + .6f, tu.w / 2 - .6f), by), W_JUMP | (dy < -2.2f ? W_ROLL : 0) | (tu.mode > 1 ? W_WAIT : 0), from); }
  const V3 o = at(tu.len + gap, q, dy); tu.x = o.x; tu.y = o.y; tu.z = o.z; tu.len = tu.blen = len; tu.w = w; tu.mode = 0; tu.pad = false; tu.box = nb; addBox(0, len, -w / 2, w / 2, 0, thick(), k, st);
  if (theme == 1 && k == SOLID && len > 4) for (int i = 0; i < 2; i++) { const float c = len * (i ? .8f : .2f); addBox(c - .25f, c + .25f, -.25f, .25f, -.5f, 14, DECO, S_POST); }      // плита тримається на колонах
  if (tu.arc) { const V3 b = at(.6f, 0); for (int i = 1; i < 4; i++) { const float f = i / 4.0f; addCoin(mix(a, b, f) + V3{0, 1 + 4.6f * f * (1 - f), 0}); } tu.arc = false; }
  addWp(at(min(1.4f, len / 2), 0), 0, k == MOVER ? tu.box : -1); lowY = min(lowY, tu.y);
}
static bool hits(const Bx& o, float m) { for (int i = 0; i < nb; i++) { const Bx& b = W->b[i]; if (&b != &o && b.x0 < o.x1 + m && b.x1 > o.x0 - m && b.z0 < o.z1 + m && b.z1 > o.z0 - m) return true; } return false; }
static void around() {                                        // декорації обабіч маршруту: не торкаються ні платформ, ні стрибків
  const int path = nw; for (int i = 0; i + 1 < path && nb < NB - 2; i++) {
    const V3 a = W->w[i].p, d = W->w[i + 1].p - a; const float l = sqrtf(d.x * d.x + d.z * d.z); if (l < 3) continue; const float ux = d.x / l, uz = d.z / l;
    for (int side = -1; side <= 1; side += 2) {
      const float r0 = r3::hash(i * 7 + side, lvl), r1 = r3::hash(i, lvl * 5 + side), r2 = r3::hash(side + 9, i * 3); if (theme == 3 || (theme == 1 && r2 > .5f)) continue; const float far_ = 11 + r0 * 9, hx = (theme == 4 ? 1.6f : 3) + r1 * 3, hz = (theme == 4 ? 1.6f : 3) + r2 * 3.5f, cx = a.x + d.x * .5f + uz * far_ * side, cz = a.z + d.z * .5f - ux * far_ * side;
      Bx o; memset(&o, 0, sizeof o); o.x0 = cx - hx; o.x1 = cx + hx; o.z0 = cz - hz; o.z1 = cz + hz; o.y1 = a.y + (theme == 2 ? (int)(r2 * 4) * 2.6f - 5.2f : -9 + r2 * (theme == 5 ? 26 : 15)); o.y0 = theme == 2 ? -14 : o.y1 - 45; o.k = DECO; o.s = S_FAR; o.seed = i * 31 + side + 9; if (!hits(o, 3.2f) && nb < NB) W->b[nb++] = o;
    }
  }
}
static void skyMap() {                                        // обрій на всі боки: 256 висот
  for (int i = 0; i < 256; i++) { const float a = i / 32.0f; float h; switch (theme) {
    case 0: h = 10 + 46 * r3::hash(i / 5, 3) * r3::hash(i / 5, 4); break; case 1: h = 6 + 22 * r3::hash(i / 9, 5) * r3::hash(i / 9, 8); break; case 2: h = 2; break;
    case 3: h = 8 + 16 * (.5f + .5f * gSin(a * PI_ / 4 * 3)) + 9 * (.5f + .5f * gSin(a * PI_ / 4 * 7 + 1)); break; case 4: h = 0; break; default: h = 6 + 40 * r3::hash(i / 4, 9) * r3::hash(i / 4, 2); } W->sky[i] = (uint8_t)h; }
}
static void build(int n) {
  lvl = n; theme = n; nb = nw = nc = nt = 0; wt = 0; lowY = 0; memset(&tu, 0, sizeof tu); W->gh.n = W->rec.n = 0; float amp = 4, per = 5; const Lvl& L = LV[n]; bool first = true; int sweeps = 0; float clr = 0, spd = 0;
  for (int i = 0; i < L.n; i++) { const Op& o = L.op[i]; const float A = o.a * .5f; switch (o.op) {
    case PLAT: if (first) { first = false; tu.x = 0; tu.z = -3; tu.len = tu.blen = A; tu.w = o.d * .5f; tu.box = nb; addBox(0, A, -tu.w / 2, tu.w / 2, 0, thick(), SOLID, S_PLAT); addWp(at(3, 0), W_CP); } else plat(A, o.b * .1f, o.c * .1f, o.d * .5f, o.e * .5f, 0, SOLID, S_PLAT); break;
    case WRUN: plat(A, o.b * .1f, o.c * .1f, o.d * .5f, 0, o.e, SOLID, S_PLAT); break;
    case VLT: addWp(at(A - 1.1f, 0), W_JUMP); addBox(A, A + o.c * .1f, -tu.w / 2 + .15f, tu.w / 2 - .15f, o.b * .1f, o.b * .1f, SOLID, S_VAULT); addWp(at(A + o.c * .1f + 1.3f, 0), 0); break;
    case BAR: { const float y = o.b * .1f, q = tu.w / 2; addWp(at(A - 1.5f, 0), W_SLIDE); addBox(A, A + o.d * .1f, -q - .1f, q + .1f, y + o.c * .1f, o.c * .1f, SOLID, S_BAR); addBox(A, A + o.d * .1f, -q - .1f, -q + .15f, y, y, SOLID, S_POST); addBox(A, A + o.d * .1f, q - .15f, q + .1f, y, y, SOLID, S_POST); addWp(at(A + 2.2f, 0), 0); break; }
    case TURN: { const float s = tu.len - tu.w / 2; addWp(at(s, -o.a * tu.w * .2f), 0); const V3 p = at(s, o.a * tu.w / 2); tu.x = p.x; tu.z = p.z; tu.d = (tu.d + o.a + 4) & 3; tu.len = tu.blen = 0; break; }
    case SETM: amp = o.a * .1f; per = o.b * .1f; break;
    case MOVE: { plat(A, o.b * .1f, o.c * .1f, o.d * .5f, 0, 0, MOVER, S_MOVE); W->w[nw - 2].act |= W_WAIT; Bx& b = W->b[tu.box]; b.a = amp; b.per = per; b.ax = o.e == 3 ? 1 : (o.e == 1) == !(tu.d & 1) ? 0 : 2; if (o.e == 2 && tu.d >= 2) b.a = -amp; b.t = o.e == 1; if (theme != 2) b.y0 = b.y1 - .5f; tu.mode = o.e; tu.amp = amp; if (o.e == 2) tu.len += amp; if (o.e == 3) tu.y += amp; break; }
    case CRMB: for (int k = 0; k < o.a; k++) { plat(o.d * .5f, o.b * .1f, o.c * .1f, o.d * .5f, 0, 0, CRUMB, S_CRUMB); Bx& b = W->b[tu.box]; b.y0 = b.y1 - .35f; } break;
    case PAD: addWp(at(A - .2f, 0), 0); addBox(A, A + 1.8f, -1.2f, 1.2f, .35f, .35f, BOUNCE, S_PAD); tu.pad = true; break;
    case FLAG: addWp(at(A, 0), W_CP); break; case GOAL: addWp(at(A, 0), W_FIN); break;
    case COIN: for (int k = 0; k < o.b; k++) addCoin(at(A + k * o.d * .1f, o.e * .5f, o.c * .1f)); break;
    case ARC: tu.arc = true; break; case TEXT: if (nt < NT) { const V3 p = at(A, 0); W->t[nt++] = {p.x, p.z, (uint8_t)o.b, false}; } break;
    case SWEEP: sweeps = o.a; clr = o.b * .1f; spd = o.c; break;
    case PROP: { const float s = o.c * .05f; addBox(A - s, A + s, o.b * .5f - s, o.b * .5f + s, o.d * .1f, o.d * .1f, SOLID, S_PROP); break; } } }
  W->w[0].cum = 0; for (int i = 1; i < nw; i++) W->w[i].cum = W->w[i - 1].cum + len(W->w[i].p - W->w[i - 1].p); total = max(1.0f, W->w[nw - 1].cum); around();
  for (int i = 0; i < sweeps && nb < NB; i++) { Bx& b = W->b[nb++]; memset(&b, 0, sizeof b); b.x0 = -5; b.x1 = 5; b.z0 = 0; b.z1 = .7f; b.y0 = clr; b.y1 = clr + .8f; b.k = SWEEPER; b.s = S_SWEEP; b.ax = 2; b.a = spd; b.per = W->w[nw - 1].p.z + 100; b.t = i * b.per / sweeps; } skyMap();
}
static float moveOff(const Bx& b, float t) { return b.t > 0 ? b.a * gSin(t * 2 * PI_ / b.per) : b.a * (.5f - .5f * gCos(t * 2 * PI_ / b.per)); }      // убік — від середини, уперед і вгору — від початку
static void worldStep(float h) {
  wt += h; for (int i = 0; i < nb; i++) { Bx& b = W->b[i]; b.d = 0; if (b.k == MOVER) { const float o = moveOff(b, wt); b.d = o - b.off; b.off = o; (b.ax == 0 ? b.x0 : b.ax == 1 ? b.y0 : b.z0) += b.d; (b.ax == 0 ? b.x1 : b.ax == 1 ? b.y1 : b.z1) += b.d; }
    else if (b.k == CRUMB && b.t > 0) { b.t += h; const float o = b.t < .6f ? 0 : b.t < 3.2f ? -min(40.0f, (b.t - .6f) * (b.t - .6f) * 11) : 0; b.y0 += o - b.off; b.y1 += o - b.off; b.off = o; if (b.t > 3.2f) b.t = 0; }
    else if (b.k == SWEEPER) { const float z = W->w[nw - 1].p.z + 60 - fmodf(b.t + b.a * (wt + 40), b.per); b.d = z - b.z0; b.z0 = z; b.z1 = z + .7f; } }
}
static V3 wpAt(int i) { const Wp& w = W->w[i]; V3 p = w.p; if (w.box >= 0) { const Bx& b = W->b[w.box]; (b.ax == 0 ? p.x : b.ax == 1 ? p.y : p.z) += b.off; } return p; }

// ── Бігун: рух і зіткнення ───────────────────────────────────────────────────
enum RSt : uint8_t { GROUND, AIR, SLIDE, ROLL, VAULT, HANG, CLIMB, WALL, HURT, WON };
enum : uint16_t { E_JUMP = 1, E_LAND = 2, E_HARD = 4, E_ROLL = 8, E_VAULT = 16, E_GRAB = 32, E_WALL = 64, E_PAD = 128, E_HIT = 256, E_SLIDE = 512 };
struct Inp { bool up, down, left, right, a, aP, downP; };
struct Run { V3 p, v, from, to, n; float yaw, tv, spd, t, dur, air, buf, db, coy, noG, flow, turn, peak, stun, kb, prog, holdA, holdD, stuck, inv; int8_t box, lastW; uint8_t st, near[28], nn; bool flip, go; int16_t wp, cp; uint16_t ev; };
static const float RUN = 7.2f, RAD = .28f, TALL = 1.75f, DUCK = .85f, REACH = 1.95f;
static Run me, coach;
static void setSt(Run& r, uint8_t st, float dur = 0) { r.st = st; r.t = 0; r.dur = dur; }
static bool solid(const Bx& b) { return b.k != DECO && b.k != SWEEPER && !(b.k == CRUMB && b.t > .85f); }
static bool over(const Bx& b, float x, float z, float r) { return x > b.x0 - r && x < b.x1 + r && z > b.z0 - r && z < b.z1 + r; }
static void findNear(Run& r) { r.nn = 0; for (int i = 0; i < nb && r.nn < 28; i++) { const Bx& b = W->b[i]; if (b.k != DECO && over(b, r.p.x, r.p.z, 4.5f)) r.near[r.nn++] = i; } }
#define NEAR(r, it) for (int q_ = 0; q_ < (r).nn; q_++) for (Bx* it = &W->b[(r).near[q_]]; it; it = nullptr)      // коробки поруч із бігуном
static float high(const Run& r) { return r.st == SLIDE || r.st == ROLL ? DUCK : TALL; }
static bool blockedAt(const Run& r, float x, float z, float y0, float y1, float rad) { NEAR(r, b) if (solid(*b) && over(*b, x, z, rad) && b->y0 < y1 && b->y1 > y0) return true; return false; }
static float groundAt(const Run& r, float x, float z, float top, float rad = .2f) { float g = -1e3f; NEAR(r, b) if (solid(*b) && over(*b, x, z, rad) && b->y1 <= top) g = max(g, b->y1); return g; }
static void respawn(Run& r) {
  const Wp& c = W->w[r.cp]; const V3 p = c.p, d = W->w[min(r.cp + 1, nw - 1)].p - p; const float keep = r.prog; const int16_t cp = r.cp; memset(&r, 0, sizeof r); r.cp = r.wp = cp; r.prog = keep; r.p = p; r.yaw = roundf(atan2f(d.x, d.z) / HP) * HP; r.box = r.lastW = -1; findNear(r);
}
static void jump(Run& r, float vy) { r.v.y = vy; setSt(r, AIR); r.air = .1f; r.buf = r.coy = 0; r.box = -1; r.flip = false; r.ev |= E_JUMP; }
static bool vaultTry(Run& r) {                                // перешкода просто перед нами: по пояс — перескочити, глибока — вискочити зверху
  const float sx = gSin(r.yaw), sz = gCos(r.yaw), reach = .55f + r.spd * .16f; NEAR(r, b) {
    const float ty = b->y1 - r.p.y; if (!solid(*b) || b->k == BOUNCE || ty < .36f || ty > 1.4f || b->y0 > r.p.y + .8f) continue;
    float t0 = 0, t1 = 9; const float ox[2] = {r.p.x, r.p.z}, dir[2] = {sx, sz}, lo[2] = {b->x0 - .12f, b->z0 - .12f}, hi[2] = {b->x1 + .12f, b->z1 + .12f}; bool hit = true;
    for (int k = 0; k < 2 && hit; k++) { if (fabsf(dir[k]) < 1e-4f) { hit = ox[k] > lo[k] && ox[k] < hi[k]; continue; } float a = (lo[k] - ox[k]) / dir[k], c = (hi[k] - ox[k]) / dir[k]; if (a > c) std::swap(a, c); t0 = max(t0, a); t1 = min(t1, c); } if (!hit || t0 >= t1 || t0 > reach || t0 < .01f) continue;
    const float mx = r.p.x + sx * (t0 + .3f), mz = r.p.z + sz * (t0 + .3f); if (blockedAt(r, mx, mz, b->y1 + .05f, b->y1 + 1.0f, .1f)) continue;
    r.from = r.p; r.buf = 0; r.box = (int8_t)(b - W->b); r.ev |= E_VAULT; r.peak = b->y1 + .06f;
    if (t1 - t0 > 2.1f) { r.to = {r.p.x + sx * (t0 + .5f), b->y1, r.p.z + sz * (t0 + .5f)}; setSt(r, CLIMB, .30f + ty * .12f); return true; }
    r.to = {r.p.x + sx * (t1 + .5f), 0, r.p.z + sz * (t1 + .5f)}; if (blockedAt(r, r.to.x, r.to.z, r.p.y + .4f, r.p.y + 1.2f, .2f)) { r.to = {mx, b->y1, mz}; setSt(r, CLIMB, .4f); return true; }
    const float g = groundAt(r, r.to.x, r.to.z, b->y1 + .1f); r.to.y = max(g, r.p.y - .7f); setSt(r, VAULT, max(.40f, (t1 + .5f) / (max(r.spd, 4.0f) + .9f))); return true;
  }
  return false;
}
static int slideX(Run& r, float h, V3& n) {                   // рух убік із зупинкою об стіни; повертає коробку, в яку вперлись
  int hit = -1; const float up = r.st == GROUND ? .36f : r.v.y <= 0 ? .42f : .1f, H = high(r);
  for (int k = 0; k < 2; k++) { float& c = k ? r.p.z : r.p.x; const float v = k ? r.v.z : r.v.x; c += v * h; NEAR(r, b) { if (!solid(*b) || !over(*b, r.p.x, r.p.z, RAD) || b->y1 <= r.p.y + up || b->y0 >= r.p.y + H) continue; const float lo = (k ? b->z0 : b->x0) - RAD, hi = (k ? b->z1 : b->x1) + RAD; const bool low = c - lo < hi - c; if ((low ? c - lo : hi - c) > .5f + fabsf(v) * h) continue; c = low ? lo : hi; hit = (int)(b - W->b); n = k ? V3{0, 0, low ? -1.0f : 1.0f} : V3{low ? -1.0f : 1.0f, 0, 0}; } }
  return hit;
}
static void land(Run& r, const Inp& i) {
  const float hit = -r.v.y; r.v.y = 0; r.air = 0; r.lastW = -1; const bool dn = i.down || r.db > 0; r.flip = false; Bx& b = W->b[r.box]; if (b.k == CRUMB && b.t == 0 && &r == &me) b.t = .01f;
  if (b.k == BOUNCE) { jump(r, 12.8f); r.flip = true; r.ev = (r.ev & ~E_JUMP) | E_PAD; r.box = -1; r.spd = max(r.spd, 6.6f); return; }
  if (hit > 12.6f) { if (dn) { setSt(r, ROLL, .52f); r.spd = max(r.spd, 7.0f); r.flow = min(1.0f, r.flow + .3f); r.ev |= E_ROLL; } else { r.ev |= E_HARD; r.spd *= .25f; r.flow = 0; if (hit > 21) setSt(r, HURT, 1.0f); else { setSt(r, GROUND); r.stun = .38f; } } return; }
  r.ev |= E_LAND; if (dn && r.spd > 3.5f) { setSt(r, SLIDE); r.ev |= E_SLIDE; } else setSt(r, GROUND);
}
static void step(Run& r, Inp& i, float h) {
  r.t += h; r.inv -= h; r.noG -= h; r.coy -= h; r.stun -= h; r.buf = i.aP ? .17f : r.buf - h; r.db = i.downP ? .3f : r.db - h; const bool dP = i.downP; i.aP = i.downP = false; const float sx = gSin(r.yaw), sz = gCos(r.yaw);
  if (r.box >= 0 && r.st != WALL) { const Bx& b = W->b[r.box]; if (b.k == MOVER && b.d) { float V3::*m = b.ax == 0 ? &V3::x : b.ax == 1 ? &V3::y : &V3::z; r.p.*m += b.d; r.from.*m += b.d; r.to.*m += b.d; } }      // платформа везе
  if (r.st != VAULT && r.st != CLIMB && r.st != HANG && r.st != HURT && r.st != WON) {
    const float w = r.st == WALL ? 0 : ((i.right ? 1 : 0) - (i.left ? 1 : 0)) * (r.st == GROUND ? 3.2f : r.st == AIR ? 2.2f : 1.4f); r.tv += (w - r.tv) * min(1.0f, h * 13); r.yaw += r.tv * h;
    if (r.turn > 0) { const float q = min(r.turn, h * 13); r.yaw += q; r.turn -= q; } else if (!i.left && !i.right && i.up) { const float q = roundf(r.yaw / HP) * HP - r.yaw; if (fabsf(q) < .34f) r.yaw += clampf(q, -h * 1.1f, h * 1.1f); }      // майже рівно — далі рівно: рівні стоять по сторонах світу
  }
  switch (r.st) {
    case GROUND: case SLIDE: case ROLL: {
      const bool lowRoof = r.st != GROUND && blockedAt(r, r.p.x, r.p.z, r.p.y + .5f, r.p.y + 1.6f, .2f);
      if (r.st == GROUND) { const float to = i.up && r.stun <= 0 && r.turn <= 0 ? RUN + r.flow * 1.3f : 0; r.spd += clampf(to - r.spd, -h * 20, h * 17); r.flow = r.spd > 6.5f ? min(1.0f, r.flow + h * .10f) : max(0.0f, r.flow - h * 1.5f); if (r.spd < .02f && r.flow <= 0) r.spd = 0; }
      else if (r.st == SLIDE) { r.spd = r.t < .1f ? max(r.spd, 8.3f) : r.spd - h * 3.2f; if (lowRoof) r.spd = max(r.spd, 5.0f); else if ((r.t > .42f && !i.down) || r.t > .95f || r.spd < 3) { setSt(r, GROUND); r.flow = min(1.0f, r.flow + .12f); } }
      else if (r.t > r.dur && !lowRoof) setSt(r, GROUND);
      const float k = min(1.0f, h * 13); r.v.x += (sx * r.spd - r.v.x) * k; r.v.z += (sz * r.spd - r.v.z) * k; r.v.y = 0;
      if (r.buf > 0 && !lowRoof && r.stun <= .1f) { if (vaultTry(r)) return; if (i.up) r.spd = max(r.spd, 4.4f); r.v.x = sx * r.spd; r.v.z = sz * r.spd; jump(r, 7.6f); return; }
      if (r.st == GROUND && r.db > 0 && r.spd > 3.5f) { setSt(r, SLIDE); r.db = 0; r.ev |= E_SLIDE; } else if (r.st == GROUND && dP && r.spd < 1 && r.turn <= 0) { r.turn = PI_; r.db = 0; }
      if (r.box >= 0) { const Bx& b = W->b[r.box]; const bool az = fabsf(sz) > .95f, ax = fabsf(sx) > .95f; if (az && b.x1 - b.x0 < 1.4f) r.p.x += clampf((b.x0 + b.x1) / 2 - r.p.x, -h * 1.5f, h * 1.5f); if (ax && b.z1 - b.z0 < 1.4f) r.p.z += clampf((b.z0 + b.z1) / 2 - r.p.z, -h * 1.5f, h * 1.5f); }      // на вузькій балці ноги самі шукають середину
      V3 n; const int hb = slideX(r, h, n); if (hb >= 0 && sx * n.x + sz * n.z < -.6f) { if (r.spd > 5) r.ev |= E_LAND; r.spd = min(r.spd, 1.4f); r.flow = 0; }
      const float g = groundAt(r, r.p.x, r.p.z, r.p.y + .45f); if (g > r.p.y - .4f) { r.p.y += (g - r.p.y) * (fabsf(g - r.p.y) < .06f ? 1 : min(1.0f, h * 22)); int8_t nbx = -1; NEAR(r, b) if (solid(*b) && over(*b, r.p.x, r.p.z, .2f) && fabsf(b->y1 - g) < .01f) nbx = (int8_t)(b - W->b); if (nbx != r.box) { r.box = nbx; if (nbx >= 0 && W->b[nbx].k == BOUNCE) { r.v.y = -5; land(r, i); return; } if (nbx >= 0 && W->b[nbx].k == CRUMB && W->b[nbx].t == 0 && &r == &me) W->b[nbx].t = .01f; } }
      else { setSt(r, AIR); r.air = 0; r.coy = .13f; r.box = -1; r.v.y = 0; } break;
    }
    case AIR: {
      r.air += h; if (r.coy > 0 && r.buf > 0) { jump(r, 7.6f); return; }
      if (i.up) r.spd += clampf(RUN - r.spd, -h, h * 8); else r.spd = max(0.0f, r.spd - h * 9); const float k = min(1.0f, h * 4); r.v.x += (sx * r.spd - r.v.x) * k; r.v.z += (sz * r.spd - r.v.z) * k;
      r.v.y = max(-27.0f, r.v.y - h * (r.v.y > 0 ? (i.a || r.flip ? 19 : 29) : 25)); V3 n; const int hb = slideX(r, h, n); const float y0 = r.p.y; r.p.y += r.v.y * h;
      if (hb >= 0) { const Bx& b = W->b[hb]; const float ty = b.y1 - r.p.y; if (r.noG <= 0 && b.k != BOUNCE && ty > .3f && ty < REACH + .1f && r.v.y < 3 && (i.up || i.a) && sx * n.x + sz * n.z < -.35f && !blockedAt(r, r.p.x - n.x * .6f, r.p.z - n.z * .6f, b.y1 + .05f, b.y1 + 1.2f, .15f)) {
          r.box = hb; r.n = n; r.from = r.p; r.to = {r.p.x - n.x * .62f, b.y1, r.p.z - n.z * .62f}; r.yaw = r.yaw + wrap(atan2f(-n.x, -n.z) - r.yaw); r.v = {0, 0, 0}; r.lastW = -1; r.ev |= E_GRAB; r.db = 0; if (ty < 1.0f) setSt(r, CLIMB, .34f); else { r.p.y = b.y1 - REACH; setSt(r, HANG); } return; }      // не долетіли, але дістали
        if (sx * n.x + sz * n.z < -.7f) { r.v.x = n.x * .2f; r.v.z = n.z * .2f; } }
      if (r.v.y > 0) { if (blockedAt(r, r.p.x, r.p.z, r.p.y + 1.2f, r.p.y + TALL, .15f)) { r.v.y = 0; } }
      else { const float g = groundAt(r, r.p.x, r.p.z, y0 + .43f, .24f); if (r.p.y <= g) { r.p.y = g; NEAR(r, b) if (solid(*b) && over(*b, r.p.x, r.p.z, .24f) && fabsf(b->y1 - g) < .01f) r.box = (int8_t)(b - W->b); if (r.box >= 0) land(r, i); return; } }
      if (i.a && r.air > .06f && r.spd > 4 && r.v.y > -10 && r.v.y < 6.5f) NEAR(r, b) {      // стіна збоку
        const int bi = (int)(b - W->b); if (!solid(*b) || bi == r.lastW || b->y1 < r.p.y + 1.6f || b->y0 > r.p.y + .3f) continue; V3 m = {0, 0, 0}; const float G = RAD + .42f;
        if (r.p.z > b->z0 && r.p.z < b->z1 - .2f + .2f * (sz < 0)) { if (r.p.x >= b->x1 && r.p.x < b->x1 + G) m.x = 1; else if (r.p.x <= b->x0 && r.p.x > b->x0 - G) m.x = -1; } if (!m.x && r.p.x > b->x0 && r.p.x < b->x1) { if (r.p.z >= b->z1 && r.p.z < b->z1 + G) m.z = 1; else if (r.p.z <= b->z0 && r.p.z > b->z0 - G) m.z = -1; } if (!m.x && !m.z) continue;
        const float in = -(sx * m.x + sz * m.z); if (in < -.35f || in > .75f) continue; const float along = m.x ? sz : sx; if (fabsf(along) < .6f) continue;
        r.n = m; r.box = r.lastW = bi; r.to = m.x ? V3{0, 0, along > 0 ? 1.0f : -1.0f} : V3{along > 0 ? 1.0f : -1.0f, 0, 0}; r.v.y = max(r.v.y * .35f, 0.0f) + 2.5f; r.spd = max(r.spd, 7.4f); setSt(r, WALL, 1.1f); r.ev |= E_WALL; return; }
      break;
    }
    case WALL: {
      const Bx& b = W->b[r.box]; r.yaw += wrap(atan2f(r.to.x, r.to.z) - r.yaw) * min(1.0f, h * 12); r.v.x = r.to.x * r.spd; r.v.z = r.to.z * r.spd; r.v.y -= h * 5.0f; if (b.k == MOVER && b.d) (b.ax == 0 ? r.p.x : b.ax == 1 ? r.p.y : r.p.z) += b.d;
      if (r.n.x) r.p.x += ((r.n.x > 0 ? b.x1 : b.x0) + r.n.x * RAD - r.p.x) * min(1.0f, h * 14); else r.p.z += ((r.n.z > 0 ? b.z1 : b.z0) + r.n.z * RAD - r.p.z) * min(1.0f, h * 14); r.p = r.p + r.v * h;
      const float g = groundAt(r, r.p.x, r.p.z, r.p.y + .3f); if (r.v.y < 0 && g > r.p.y) { r.p.y = g; NEAR(r, q) if (solid(*q) && over(*q, r.p.x, r.p.z, .24f) && fabsf(q->y1 - g) < .01f) r.box = (int8_t)(q - W->b); land(r, i); return; }
      const bool end = r.n.x ? (r.to.z > 0 ? r.p.z > b.z1 : r.p.z < b.z0) : (r.to.x > 0 ? r.p.x > b.x1 : r.p.x < b.x0), off = blockedAt(r, r.p.x + r.to.x * .3f, r.p.z + r.to.z * .3f, r.p.y + .5f, r.p.y + 1.4f, .1f);
      if (!i.a && r.t > .12f) { const float away = r.n.x * r.to.z - r.n.z * r.to.x > 0 ? 1 : -1; const bool wide = away > 0 ? i.right : i.left; r.flow = min(1.0f, r.flow + .2f); jump(r, 7.0f); r.v = r.v + r.n * (wide ? 4.6f : 2.0f); r.yaw += away * (wide ? .5f : .12f); r.noG = .05f; return; }      // відпустили A — відштовхнулись; зі стрілкою від стіни — далі
      if (end || off || r.t > r.dur) { const float vy = r.v.y; jump(r, end ? 4.4f : 0.5f); r.ev &= ~E_JUMP; if (!end) r.v.y = min(vy, 0.5f); r.coy = .16f; r.v = r.v + r.n * .6f; } break;
    }
    case VAULT: { const float k = min(1.0f, r.t / r.dur), y = r.from.y + (r.to.y - r.from.y) * k; r.p = mix(r.from, r.to, k); r.p.y = y + max(0.0f, r.peak - (r.from.y + r.to.y) / 2) * 4 * k * (1 - k) * .82f; if (k >= 1) { r.box = -1; r.v = V3{sx, 0, sz} * r.spd; r.flow = min(1.0f, r.flow + .25f); r.spd = max(r.spd, 6.5f); setSt(r, AIR); r.air = .1f; r.v.y = -.5f; r.coy = .1f; } break; }
    case HANG: r.p.y = W->b[r.box].y1 - REACH; if (r.db > 0 && r.t > .15f) { r.db = 0; r.noG = .45f; setSt(r, AIR); r.air = .2f; r.box = -1; } else if (r.t > .16f && (i.up || i.a || r.buf > 0)) { r.from = r.p; setSt(r, CLIMB, .50f); } break;
    case CLIMB: { const float k = min(1.0f, r.t / r.dur), u = ease(min(1.0f, k * 1.35f)), f = ease(clampf(k * 1.9f - .9f, 0, 1)); r.p = {r.from.x + (r.to.x - r.from.x) * f, r.from.y + (r.to.y - r.from.y) * u, r.from.z + (r.to.z - r.from.z) * f}; if (k >= 1) { r.p.y = r.to.y; r.spd = i.up ? 4.5f : 0; r.v = V3{sx, 0, sz} * r.spd; setSt(r, GROUND); if (W->b[r.box].k == CRUMB && W->b[r.box].t == 0 && &r == &me) W->b[r.box].t = .01f; } break; }
    case HURT: { r.v.x *= 1 - min(1.0f, h * 4); r.v.z *= 1 - min(1.0f, h * 4); r.spd = 0; V3 n; slideX(r, h, n); r.v.y -= h * 25; r.p.y += r.v.y * h; const float g = groundAt(r, r.p.x, r.p.z, r.p.y + .6f, .3f); if (r.p.y <= g) { r.p.y = g; r.v.y = 0; } if (r.t > r.dur) { setSt(r, g > r.p.y - .1f ? GROUND : AIR); r.box = -1; r.noG = 0; } break; }
    case WON: r.v = r.v * (1 - min(1.0f, h * 5)); { V3 n; slideX(r, h, n); } r.p.y = max(r.p.y + min(0.0f, r.v.y) * h, groundAt(r, r.p.x, r.p.z, r.p.y + .5f)); break;
  }
  if (r.st == GROUND || r.st == AIR) NEAR(r, b) if (b->k == SWEEPER && wt > .5f && over(*b, r.p.x, r.p.z, RAD) && b->y0 < r.p.y + TALL && b->y1 > r.p.y) { if (r.inv > 0) continue; r.inv = 1; r.flow = 0; r.ev |= E_HIT; if (r.st == AIR) { r.v.y = min(r.v.y, -1.0f); r.spd *= .7f; } else { setSt(r, HURT, 1.0f); r.v = {0, 0, -4}; } }
}
static bool advance(Run& r) {                                 // де ми на маршруті; true — нова контрольна точка
  bool cp = false; for (int i = min(r.wp + 3, nw - 1); i > r.wp; i--) { const V3 d = r.p - wpAt(i); if (d.x * d.x + d.z * d.z > 10 || fabsf(d.y) > 2.6f || (i > r.wp + 1 && r.st == AIR)) continue; for (int k = r.wp + 1; k <= i; k++) if (W->w[k].act & W_CP && k > r.cp) { r.cp = k; cp = true; } r.wp = i; break; }
  const Wp& a = W->w[r.wp]; float q = a.cum; if (r.wp + 1 < nw) { const V3 d = W->w[r.wp + 1].p - a.p; const float l = max(.1f, len(d)); q += clampf(dot(r.p - a.p, d) / l, 0, l); } r.prog = max(r.prog, min(1.0f, q / total)); return cp;
}
static float floorOf(const Run& r) { float y = 1e3f; for (int i = max(0, r.wp - 1); i <= min(nw - 1, r.wp + 2); i++) y = min(y, wpAt(i).y); return y - (theme == 2 || theme == 3 ? 3.0f : 9.0f); }      // нижче — вже не вилізти

// ── Бот: тисне ті самі кнопки, що й людина ───────────────────────────────────
static bool ready(const Run& r, int k) {                      // чи досить близько рухома платформа, щоб стрибати
  const int bi = W->w[min(k + 1, nw - 1)].box; const V3 to = W->w[min(k + 1, nw - 1)].p; const V3 e = wpAt(k); float x0 = to.x - 1, x1 = to.x + 1, z0 = to.z - 1, z1 = to.z + 1, y = to.y;
  if (bi >= 0) { const Bx& b = W->b[bi]; const float m = moveOff(b, wt + .75f) - b.off; x0 = b.x0; x1 = b.x1; z0 = b.z0; z1 = b.z1; y = b.y1; if (b.ax == 0) { x0 += m; x1 += m; } else if (b.ax == 1) y += m; else { z0 += m; z1 += m; } }
  const float dx = max(max(x0 + .5f - e.x, e.x - x1 + .5f), 0.0f), dz = max(max(z0 + .5f - e.z, e.z - z1 + .5f), 0.0f); return dx * dx + dz * dz < 4.6f * 4.6f && min(dx, dz) < .7f && y - e.y < 1.2f && y - e.y > -3;
}
static Inp bot(Run& r, float dt) {                            // тримається лінії маршруту: цілиться в точку на два метри попереду. r.wp не чіпає, своя — r.kb
  Inp i = {false, false, false, false, false, false, false}; int k = (int)r.kb; if (k < r.wp - 3 || k > r.wp + 6 || k < 1) k = min(r.wp + 1, nw - 1); const bool free_ = r.st == GROUND || r.st == AIR || r.st == SLIDE || r.st == ROLL || r.st == WALL; V3 a, s, w; float l, t;
  for (int guard = 0;; guard++) {
    a = wpAt(k - 1); w = wpAt(k); s = w - a; s.y = 0; l = max(.05f, len(s)); s = s * (1 / l); V3 d = r.p - a; d.y = 0; t = dot(d, s); const uint8_t act = W->w[k].act; if (guard > 3 || k >= nw - 1 || !free_ || t < l - .12f || (act & W_WAIT && !r.go) || (act & (W_JUMP | W_WALL) && r.st == AIR && fabsf(r.p.y - w.y) > .6f)) break;      // дійшли: виконуємо, що написано
    if (act & W_JUMP) { const V3 q = wpAt(k + 1) - r.p; r.holdA = q.x * q.x + q.z * q.z < 18 && q.y < .3f ? .07f : .42f; i.aP = true; } if (act & W_WALL) { r.holdA = 3; i.aP = true; } if (act & W_REL) r.holdA = 0; if (act & W_SLIDE) { r.holdD = .45f; i.downP = true; } if (act & W_ROLL) r.holdD = 1.6f; r.go = false; k++;
  }
  V3 c; const float ahead = min(2.0f, l * .5f + 1), u = max(t, -1.0f) + ahead; float bend = 0; if (u > l && k + 1 < nw) { V3 e = wpAt(k + 1) - w; e.y = 0; const float m = max(.05f, len(e)); e = e * (1 / m); c = w + e * min(m, u - l); bend = fabsf(wrap(atan2f(e.x, e.z) - r.yaw)); } else c = a + s * min(u, l + .5f);
  const uint8_t act = W->w[k].act; const float left = l - t, q = wrap(atan2f(c.x - r.p.x, c.z - r.p.z) - r.yaw); if (act & W_WAIT && !r.go && left < 2.4f && r.st == GROUND) r.go = ready(r, k); const bool wait = act & W_WAIT && !r.go && left < 1.9f, slow = r.st == GROUND && r.spd > 2.2f && (fabsf(q) > .55f || (act & (W_JUMP | W_WALL) && left < 1.6f && bend > .28f));
  i.left = q < -.05f && r.st != WALL; i.right = q > .05f && r.st != WALL; i.up = !wait && !slow && (fabsf(q) < .7f || r.st == AIR); r.holdA -= dt; r.holdD -= dt; if (r.holdA > 0) i.a = true; if (r.st == ROLL) r.holdD = min(r.holdD, .1f); if (r.holdD > 0) i.down = true;
  if (r.st == GROUND) for (int n = 0; n < nb; n++) { const Bx& b = W->b[n]; if (b.k != SWEEPER) continue; if (act & (W_JUMP | W_WALL) && left < 4 && b.z0 > r.p.z && b.z0 - r.p.z < 21) i.up = false; if (b.z0 > r.p.z && b.z0 - r.p.z < 7.5f && b.y0 < r.p.y + TALL && b.y1 > r.p.y + .5f) { if (r.holdD <= 0) i.downP = true; r.holdD = .55f; i.down = true; } }      // міст насувається — вниз
  r.stuck = r.st == GROUND && r.stun <= 0 && i.up && r.spd < 1.6f ? r.stuck + dt : 0; if (r.stuck > .45f) { i.aP = true; r.holdA = .4f; r.stuck = 0; }      // вперся — стрибай
  r.kb = k; return i;
}

// ── Фігура: кістяк із шістнадцяти кутів, пози плавно перетікають одна в одну ──
enum { PY, LEAN, SIDE, TWIST, SPIN, HL, KL, HR, KR, AL, EL, AR, ER, SP, LS, GND, NP };      // PY — таз вище/нижче, LEAN — нахил корпусу, H/K — стегно й коліно, A/E — плече й лікоть, SP/LS — руки й ноги в боки, GND — 1: найнижча точка тіла стоїть на землі
struct Pose { float f[NP]; };
enum An : uint8_t { A_IDLE, A_RUN, A_JUMP, A_FALL, A_LAND, A_SLIDE, A_ROLL, A_VAULT, A_HANG, A_CLIMB, A_WALLL, A_WALLR, A_HURT, A_PANIC, A_WIN, A_FLIP, A_STRETCH, A_HOP, NAN_ };
static const float ADUR[NAN_] = {1, 1, .4f, .5f, .3f, .5f, .52f, .45f, .5f, .5f, 1, 1, 1.1f, 1, 1, .72f, 1, .34f}, BLEND[NAN_] = {.22f, .13f, .09f, .22f, .07f, .10f, .07f, .08f, .08f, .12f, .10f, .10f, .10f, .2f, .16f, .08f, .3f, .07f};
static void poseFor(uint8_t an, float t, float k, float ph, float v, Pose& o) {      // t — секунди в позі, k — її частка 0…1, ph — фаза бігу, v — швидкість
  auto set = [&](float y, float lean, float side, float tw, float spin, float hl, float kl, float hr, float kr, float al, float el, float ar, float er, float sp, float ls, float g) { const float q[NP] = {y, lean, side, tw, spin, hl, kl, hr, kr, al, el, ar, er, sp, ls, g}; memcpy(o.f, q, sizeof q); };
  const float s = gSin(ph), c = gCos(ph), e = ease(clampf(k, 0, 1));
  switch (an) {
    case A_IDLE: { const float b = gSin(t * 2.2f), look = gSin(t * .7f); set(-.01f, .05f + b * .02f, look * .03f, look * .22f, 0, .06f, .12f, -.04f, .06f, .10f + b * .05f, .35f, -.05f - b * .05f, .35f, .24f + b * .03f, .10f, 1); break; }
    case A_STRETCH: { const float q = .5f - .5f * gCos(t * 2.4f), side = gSin(t * 1.2f) > 0 ? 1 : -1; set(-.02f, .05f + .1f * q, side * .28f * q, 0, 0, .1f, .2f, -.1f, .1f, side > 0 ? 2.9f * q : .2f, .4f, side > 0 ? .2f : 2.9f * q, .4f, .25f, .22f, 1); break; }
    case A_RUN: { const float m = min(1.0f, v / 7), A = .25f + .78f * m; set(.09f * m * fabsf(gSin(ph + .6f)), .10f + .24f * m, s * .09f * m, s * -.34f * m, 0, .22f * m + A * s, .22f + 1.5f * m * max(0.0f, gCos(ph - .25f)), .22f * m - A * s, .22f + 1.5f * m * max(0.0f, -gCos(ph - .25f)), -1.05f * m * s + .1f, .5f + 1.0f * m, 1.05f * m * s + .1f, .5f + 1.0f * m, .20f + .22f * m, .05f, 1); break; }
    case A_JUMP: { const bool l = c > 0; const float q = 1 - .3f * e; set(0, .20f, 0, l ? -.3f : .3f, 0, l ? 1.45f * q : -.75f, l ? 1.15f : .55f, l ? -.75f : 1.45f * q, l ? .55f : 1.15f, l ? -.9f : 2.3f, .5f, l ? 2.3f : -.9f, .5f, .28f, .06f, 0); break; }
    case A_FALL: { const float w = gSin(t * 9) * .12f; set(0, .12f, 0, 0, 0, .85f, 1.0f, .25f, .75f, 1.1f + w, .4f, 1.1f - w, .4f, 1.0f, .16f, 0); break; }
    case A_LAND: { const float q = gSin(min(1.0f, k) * PI_); set(0, .25f + .55f * q, 0, 0, 0, .5f + .9f * q, .5f + 1.5f * q, .2f + .9f * q, .4f + 1.5f * q, .2f - .5f * q, .4f, .2f - .5f * q, .4f, .3f + .4f * q, .14f, 1); break; }
    case A_SLIDE: { const float j = gSin(t * 40) * .02f; set(j, -.95f, .10f, .25f, 0, 1.72f, .12f, 1.35f, 1.9f, -.9f, .3f, 1.2f, .5f, .35f, .12f, 1); break; }
    case A_ROLL: set(0, .75f, 0, 0, e * 2 * PI_, 1.9f, 2.2f, 1.9f, 2.2f, 1.5f, 1.5f, 1.5f, 1.5f, .2f, .1f, 1); break;
    case A_VAULT: { const float a = clampf(k * 2, 0, 1), z = clampf(k * 2 - 1, 0, 1); set(.05f, 1.0f - z * .7f, .42f * gSin(k * PI_), -.3f, 0, 1.2f + .4f * a - z * .9f, 1.7f - z * 1.0f, 1.0f + .6f * a - z * 1.7f, 1.8f - z * 1.2f, .6f - z * 1.4f, .1f + z * .5f, 1.4f - z * 1.0f, .3f, .3f, .10f, 0); break; }      // рука на перешкоді, ноги підібгані збоку
    case A_HANG: { const float w = gSin(t * 5) * .22f * max(0.0f, 1 - t * .6f); set(0, -.05f, 0, 0, 0, .15f + w, .5f, -.05f + w, .3f, 3.05f, .08f, 3.05f, .08f, .10f, .06f, 0); break; }
    case A_CLIMB: { const float a = ease(clampf(k * 1.6f, 0, 1)); set(0, .1f + .75f * gSin(k * PI_), 0, 0, 0, .2f + 1.7f * gSin(k * PI_), .5f + 1.6f * gSin(k * PI_), -.1f, .3f + .8f * a, 3.0f - 2.9f * a, .1f + .9f * gSin(k * PI_), 3.0f - 2.9f * a, .1f + .9f * gSin(k * PI_), .22f, .1f, 0); break; }
    case A_WALLL: case A_WALLR: { const float q = an == A_WALLL ? 1 : -1; const bool l = q > 0; set(.05f, .22f, -.48f * q, 0, 0, .3f + .95f * s, .35f + 1.3f * max(0.0f, c), .3f - .95f * s, .35f + 1.3f * max(0.0f, -c), l ? .4f : -.9f * s, l ? .1f : 1.3f, l ? .9f * s : .4f, l ? 1.3f : .1f, .45f, .05f, 0); break; }      // тіло відхиляється від стіни
    case A_HURT: { const float up = ease(clampf((k - .62f) / .38f, 0, 1)), dn = ease(clampf(k * 5, 0, 1)); set(0, .2f * up, 0, 0, -1.45f * dn * (1 - up), .3f + 1.1f * up * (1 - up) * 4, .5f, .1f, .3f + up * (1 - up) * 5, 1.4f * (1 - up), .3f, 1.2f * (1 - up), .3f, 1.0f * (1 - up) + .1f, .28f, 1); break; }
    case A_PANIC: { const float w = t * 15; set(0, .25f + .2f * gSin(t * 5), gSin(t * 7) * .15f, 0, 0, .5f + .8f * gSin(w), 1.0f, .5f - .8f * gSin(w), 1.0f, w, .3f, w + PI_, .3f, .5f, .15f, 0); break; }      // лопатить руками повітря
    case A_WIN: { const int n = (int)(t / 2.4f) % 3; const float q = fmodf(t, 2.4f), b = fabsf(gSin(t * 6.5f)); if (n == 0) set(.10f * b, 0, 0, 0, 0, .1f + .3f * b, .2f + .5f * b, -.05f, .1f + .5f * b, 2.7f + .3f * b, .3f, 2.7f + .3f * b, .3f, .45f, .16f, 1); else if (n == 1) { const float z = gSin(t * 6.5f); set(0, .1f, z * .16f, z * .5f, 0, .25f + z * .25f, .5f + z * .3f, .25f - z * .25f, .5f - z * .3f, 1.3f + z * .8f, 1.5f, 1.3f - z * .8f, 1.5f, .3f, .2f, 1); } else { const float z = min(1.0f, q * 3); set(0, .25f * z, .22f * z, -.5f * z, 0, .2f, .35f, -.1f, .15f, 2.0f * z, .1f, 1.9f * z, 1.9f * z, .7f * z, .2f, 1); } break; }      // кулаки вгору, танець, «деб»
    case A_FLIP: set(0, .5f, 0, 0, ease(clampf(k * 1.1f, 0, 1)) * 2 * PI_, 1.7f, 2.1f, 1.7f, 2.1f, 1.2f, 1.6f, 1.2f, 1.6f, .2f, .1f, 0); break;
    default: { const float q = gSin(k * PI_); set(.0f, .35f + .3f * q, 0, 0, 0, .9f, 1.2f, .3f, .6f + .5f * q, .7f, .4f, -.5f, .5f, .5f, .1f, 1); } }
}
struct Fig { Pose cur, from; uint8_t an; float t, b, ph; V3 ch[6]; uint8_t chain; };
static Fig figMe, figCo, figGh, figYou; static V3 cam; static float camY, camP, camD = 1, camF, camZ = 72, camR;      // камера: де, куди дивиться, наскільки притиснута стіною, висота погляду, збільшення, нахил
static void animate(Fig& f, uint8_t an, float v, float dt, float k = -1) {
  if (an != f.an) { f.from = f.cur; f.from.f[SPIN] = wrap(f.from.f[SPIN]); if (an == A_HURT) f.from.f[SPIN] = min(0.0f, f.from.f[SPIN]); f.an = an; f.t = f.b = 0; } f.t += dt; f.ph += v * dt * 1.55f; if (f.ph > 2 * PI_) f.ph -= 2 * PI_; f.b = min(1.0f, f.b + dt / BLEND[an]);
  Pose q; poseFor(an, f.t, k >= 0 ? k : f.t / ADUR[an], f.ph, v, q); const float b = ease(f.b); for (int i = 0; i < NP; i++) f.cur.f[i] = f.from.f[i] + (q.f[i] - f.from.f[i]) * b;
}
static uint8_t animOf(const Run& r, float& k) {
  k = -1; switch (r.st) { case GROUND: return r.stun > 0 ? A_LAND : r.spd > .6f || r.turn > 0 ? A_RUN : A_IDLE; case SLIDE: return A_SLIDE; case ROLL: k = r.t / r.dur; return A_ROLL; case VAULT: k = r.t / r.dur; return A_VAULT; case HANG: return A_HANG; case CLIMB: k = r.t / r.dur; return A_CLIMB; case WALL: return r.n.x * r.to.z - r.n.z * r.to.x < 0 ? A_WALLR : A_WALLL; case HURT: k = r.t / r.dur; return A_HURT; case WON: return A_WIN;
    default: return r.flip && r.t < .74f ? A_FLIP : r.v.y > -1.5f && r.t < .5f ? A_JUMP : r.v.y < -16 ? A_PANIC : A_FALL; }
}
// Вбрання: тон корпусу, ніг, рук, голови, взуття; річ на голові й на спині
enum { H_NONE, H_CAP, H_CONE, H_PHONES, H_CHICK, H_TOP, H_CROWN }; enum { K_NONE, K_SCARF, K_PACK, K_CAPE, K_TAIL };
struct Look { const char* name; const char* note; uint16_t price; uint8_t torso, legs, arms, head, shoe, hat, back; };
static const Look LOOK[] = {{"Just you", "free, one size fits you", 0, L0, L0, L0, L0, L5, H_NONE, K_NONE}, {"Red scarf", "red. trust us, it is red", 30, L0, L0, L0, L0, L5, H_NONE, K_SCARF}, {"Courier", "your soup is on the way", 70, L5, L0, L5, L0, L5, H_CAP, K_PACK}, {"DJ", "hears only the beat", 110, L3, L0, L0, L5, L5, H_PHONES, K_NONE},
  {"Traffic cone", "borrowed at level 2", 160, L0, L0, L0, L5, L5, H_CONE, K_NONE}, {"Super cape", "does not fly. we checked", 220, L0, L5, L0, L0, L5, H_NONE, K_CAPE}, {"Gentleman", "late for tea since 1890", 280, L0, L0, L0, L5, L0, H_TOP, K_TAIL}, {"Chicken", "crossed more than a road", 350, L5, L3, L5, L5, L5, H_CHICK, K_TAIL}, {"Champion", "gold on every level", 0, L5, L0, L5, L0, L5, H_CROWN, K_CAPE}};
static const int NLOOK = 9;
static void quadU(const V3& a, const V3& b, const V3& c, const V3& d, int t, uint8_t id) { r3::quad(a, b, c, d, t, id, false); }
static void figure(const V3& p, float yaw, Fig& g, const Look& lk, float dt, int only = -1) {      // only ≥ 0 — привид: самий обрис, без тіла
  const float* f = g.cur.f; const M3 B = r3::rot(yaw, f[SPIN], f[SIDE]), C = r3::rot(yaw + f[TWIST], f[SPIN] + f[LEAN], f[SIDE]); V3 hip[2], kn[2], ft[2], toe[2]; float low = -.14f;
  for (int i = 0; i < 2; i++) { const float s = i ? 1 : -1, a = f[HL + i * 2], b = a - f[KL + i * 2]; hip[i] = B * V3{s * .115f, 0, 0}; kn[i] = hip[i] + B * V3{s * f[LS] * .4f, -gCos(a) * .43f, gSin(a) * .43f}; ft[i] = kn[i] + B * V3{s * f[LS] * .2f, -gCos(b) * .43f, gSin(b) * .43f}; toe[i] = ft[i] + B * V3{0, gSin(b) * .19f, gCos(b) * .19f}; low = min(low, min(min(ft[i].y - .06f, toe[i].y - .04f), kn[i].y - .07f)); }
  const V3 neck0 = C * V3{0, .50f, 0}, up = C * V3{0, 1, 0}, fw = C * V3{0, 0, 1}, rt = C * V3{1, 0, 0}; low = min(low, neck0.y - .2f); const V3 o = p + V3{0, f[GND] * -low + (1 - f[GND]) * .90f + f[PY], 0}, neck = o + neck0, hd = neck + up * .23f + fw * .03f; const bool gh = only >= 0;
  const V3 away = o - cam; const V3 bk0 = away * (.45f / max(.5f, len(away))); const int halo = night() ? L0 : L5; auto T = [&](int t) { return gh ? only : night() ? 255 - t : t; }; auto part = [&](const V3& a, const V3& b, float ra, float rb, int t, uint8_t id) { r3::limb(a, b, ra, rb, T(t), id); if (!gh) r3::limb(a + bk0, b + bk0, ra + .075f, rb + .075f, halo, 0); }; auto I = [&](int id) { return (uint8_t)(gh ? 7 : id); };
  for (int i = 0; i < 2; i++) { const float s = i ? 1 : -1, a = f[AL + i * 2], b = a + f[EL + i * 2], sp = f[SP]; const uint8_t id = I(4 + i); part(o + hip[i], o + kn[i], .13f, .105f, lk.legs, id); part(o + kn[i], o + ft[i], .105f, .08f, lk.legs, id); part(o + ft[i], o + toe[i], .10f, .08f, lk.shoe, id);
    const V3 sh = neck + rt * (s * .25f) - up * .05f, el = sh + C * V3{s * sp * .27f, -gCos(a) * .28f * (1 - sp * .25f), gSin(a) * .28f}, ha = el + C * V3{s * sp * .16f, -gCos(b) * .27f, gSin(b) * .27f}; part(sh, el, .09f, .08f, lk.arms, I(7)); part(el, ha, .08f, .07f, lk.arms, I(7)); if (!gh) r3::ball(ha, .065f, L5, 7); }
  part(o - up * .08f, neck, .18f, .27f, lk.torso, I(6)); if (!gh) r3::ball(hd + bk0, .26f, halo, 0); r3::ball(hd, .18f, T(lk.head), I(3)); if (gh) return;
  if (dot(fw, cam - hd) > .05f) { for (int s = -1; s <= 1; s += 2) r3::dot(hd + fw * .17f + rt * (s * .07f) + up * .03f, 1, lk.head < 90 ? L5 : L0); }      // очі, коли дивиться на нас
  const V3 top = hd + up * .12f; switch (lk.hat) {
    case H_CAP: r3::limb(hd + up * .02f, hd + up * .15f, .19f, .13f, L5, 2); quadU(hd + up * .06f - fw * .12f - rt * .12f, hd + up * .06f - fw * .12f + rt * .12f, hd + up * .02f - fw * .32f + rt * .10f, hd + up * .02f - fw * .32f - rt * .10f, L5, 1); break;      // козирком назад
    case H_CONE: r3::limb(top - up * .06f, top + up * .02f, .25f, .22f, L5, 1); r3::limb(top, top + up * .16f, .17f, .115f, L5, 2); r3::limb(top + up * .16f, top + up * .28f, .115f, .075f, L0, 1); r3::limb(top + up * .28f, top + up * .42f, .075f, .03f, L5, 2); break;
    case H_PHONES: for (int s = -1; s <= 1; s += 2) r3::ball(hd + rt * (s * .17f), .085f, L0, 1); r3::limb(hd + rt * .15f + up * .10f, hd - rt * .15f + up * .10f, .05f, .05f, L0, 1); r3::limb(hd + up * .17f - rt * .1f, hd + up * .17f + rt * .1f, .04f, .04f, L0, 1); break;
    case H_CHICK: for (int k = -1; k <= 1; k++) r3::ball(top + fw * (k * .10f) + up * (.05f - .02f * abs(k)), .065f, L0, 2); r3::limb(hd + fw * .14f, hd + fw * .30f, .06f, .01f, L3, 1); break;
    case H_TOP: r3::limb(top - up * .03f, top, .24f, .24f, L0, 1); r3::limb(top, top + up * .28f, .15f, .17f, L0, 2); r3::limb(top + up * .03f, top + up * .08f, .165f, .165f, L5, 1); break;
    case H_CROWN: r3::limb(top - up * .02f, top + up * .08f, .17f, .19f, L5, 2); for (int k = 0; k < 4; k++) { const V3 q = top + up * .08f + rt * (gCos(k * HP + .8f) * .14f) + fw * (gSin(k * HP + .8f) * .14f); r3::limb(q, q + up * .12f, .05f, .01f, L5, 2); } break; }
  const V3 bk = neck - fw * .16f; if (lk.back == K_PACK) { r3::limb(o + up * .06f - fw * .27f, o + up * .46f - fw * .27f, .24f, .24f, L5, 2); r3::limb(o + up * .30f - fw * .28f, o + up * .34f - fw * .28f, .26f, .26f, L0, 1); } else if (lk.back == K_TAIL) { if (lk.hat == H_CHICK) for (int s = -1; s <= 1; s++) r3::limb(o - fw * .12f, o - fw * .38f + up * .22f + rt * (s * .13f), .08f, .03f, L5, 2); else for (int s = -1; s <= 1; s += 2) r3::limb(o - fw * .15f + rt * (s * .08f), o - fw * .24f - up * .34f + rt * (s * .10f), .08f, .03f, L0, 2); }
  if (lk.back == K_SCARF || lk.back == K_CAPE) {              // тканина: ланцюжок точок, що відстає від шиї
    const bool cape = lk.back == K_CAPE; const int n = cape ? 5 : 6; const float L = cape ? .21f : .17f; if (g.chain != 1 + cape || len(g.ch[0] - bk) > 3) { for (int i = 0; i < n; i++) g.ch[i] = bk - V3{0, L * i, 0}; g.chain = 1 + cape; } g.ch[0] = bk; const float w = wt * 7;
    for (int i = 1; i < n; i++) { V3& q = g.ch[i]; q = q + V3{gSin(w + i) * .5f, -2.6f + gSin(w * 1.3f + i * 1.1f) * .6f, gCos(w * .8f + i) * .4f} * dt; const V3 d = q - g.ch[i - 1]; const float l = max(.01f, len(d)); q = g.ch[i - 1] + d * (L / l); const V3 e = q - (o - fw * .16f); const float in = dot(e, fw); if (in > -.05f && fabsf(dot(e, rt)) < .3f) q = q - fw * (in + .05f); q.y = max(q.y, p.y + .04f); }
    for (int i = 0; i + 1 < n; i++) if (cape) { const float a = .17f + i * .035f, b = .17f + (i + 1) * .035f; quadU(g.ch[i] - rt * a, g.ch[i] + rt * a, g.ch[i + 1] + rt * b, g.ch[i + 1] - rt * b, L5, 2); } else r3::limb(g.ch[i], g.ch[i + 1], .075f, .07f, i & 1 ? L5 : L3, 2); if (!cape) r3::limb(neck - up * .02f, neck + up * .07f, .16f, .15f, L5, 2); }
}

// ── Краєвид: на однотонному екрані кожен рівень упізнають за візерунком ──────
static bool cloud(float a, float e, float y0) { if (e < y0 - .012f || e > y0 + .22f) return false; const float u = a + wt * .012f, f = u - floorf(u); const int c = (int)floorf(u); const float q = r3::hash(c & 63, 5), y = e - y0 - .14f * q, w = .035f + .03f * r3::hash(c & 63, 9), t = 1 - fabsf(f - .5f) * 2.3f; return t > 0 && y > -.012f && y < w * t * (1.2f - .6f * fabsf(gSin(f * 14))); }      // пласка знизу, горбата згори
static uint8_t skyTone(const V3& d) {
  const float ax = fabsf(d.x), az = fabsf(d.z); float a, m; if (az >= ax) { m = 1 / max(az, .001f); a = d.x * (d.z > 0 ? m : -m) + (d.z > 0 ? 0 : 4); } else { m = 1 / ax; a = -d.z * (d.x > 0 ? m : -m) + (d.x > 0 ? 2 : 6); } if (a < 0) a += 8; const float e = d.y * m, h = W->sky[(int)(a * 32) & 255] / 256.0f;      // a — напрямок 0…8, e — висота над обрієм
  switch (theme) {
    case 0: { if (e < h) return L4; const float sx = a - .62f, sy = e - .40f, r = sx * sx + sy * sy; if (r < .012f) return r < .0085f ? L5 : L0; return cloud(a * 3.2f, e, .30f) ? L3 : L5; }
    case 1: { if (e < h) return h - e < .014f ? L0 : L4; const float sx = a - .05f, sy = e - .16f; if (sx * sx + sy * sy < .034f) return (int)(e * 34) % 3 ? L0 : L5; return L5; }      // смугасте сонце в тумані
    case 2: { if (e < h) return L0; return cloud(a * 2.3f + 5, e, .26f) || cloud(a * 3.1f, e, .5f) ? L5 : L4; }
    case 3: { if (e < h) return L0; const float sx = a - .62f, sy = e - .34f, r = sx * sx + sy * sy; if (r < .016f) { const float qx = sx + .05f, qy = sy - .02f; return qx * qx + qy * qy < .0105f ? L0 : L5; } const float u = a * 26, v = e * 26; const int i = (int)u, j = (int)v; return r3::hash(i, j) > .955f && u - i < .5f && v - j < .5f ? L5 : e < h + .02f ? L2 : L0; }      // місяць і зорі
    case 4: { const float u = a * 5, v = e * 5 + .3f, fu = u - floorf(u), fv = v - floorf(v); if (a > .1f && a < .95f && e > .06f && e < .72f) { const float wx = (a - .1f) / .85f, wy = (e - .06f) / .66f; if (wx < .06f || wx > .94f || wy < .06f || wy > .94f || fabsf(wx - .5f) < .025f || fabsf(wy - .62f) < .02f) return L5; const float q = (wx - .72f) * (wx - .72f) + (wy - .8f) * (wy - .8f); return q < .008f ? L5 : wy < .22f + .08f * gSin(wx * 9) ? L0 : L3; } return fu < .07f || fv < .07f ? L0 : L5; }      // кахлі й вікно в сад
    default: { if (e < h) { const float u = a * 40, v = e * 60; const int i = (int)u, j = (int)v; return r3::hash(i, j) > .72f && u - i < .6f && v - j < .6f ? L5 : L0; } const float sx = a - 6.9f, sy = e - .45f; return sx * sx + sy * sy < .012f ? L5 : e < h + .05f ? L2 : L0; } }
}
static float groundY() { static const float G[6] = {-27, -13, -4, -3.7f, -14, -44}; return G[theme]; }
static uint8_t groundTone(float x, float z, float d) {
  switch (theme) {
    case 0: { const float u = x * .05f, v = z * .05f, fu = u - floorf(u), fv = v - floorf(v); if (fu < .22f) return fabsf(fu - .11f) < .012f && fmodf(fabsf(z), 5) < 2.4f ? L5 : L0; if (fv < .22f) return fabsf(fv - .11f) < .012f && fmodf(fabsf(x), 5) < 2.4f ? L5 : L0; return d > 110 ? L4 : ((int)floorf(u) + (int)floorf(v) * 3) & 3 ? L2 : L1; }
    case 1: return L4;      // унизу туман
    case 2: { const float q = z * .45f + gSin(x * .35f + wt * .8f) * .7f + wt * .5f, f = q - floorf(q); const int c = (int)floorf(q); const float u = x * .22f + r3::hash(c, 3) * 9 + wt * .1f, g = u - floorf(u); return f < .16f + d * .004f && g < .55f && d < 40 ? L5 : d > 48 ? L4 : L0; }
    case 3: { const float s = z + wt * 17, a = fabsf(x); if (a < 1.6f) return fmodf(fabsf(s), 1.6f) < .5f ? L3 : L0; if (a < 2.6f) return L2; if (a < 7) return L1; const float v = s * .06f; const int j = (int)floorf(v); return r3::hash((int)(x * .12f), j) > .7f ? L0 : L1; }      // насип, шпали й поля біжать назустріч
    case 4: { const float u = x * .11f, v = z * .11f, w = .025f + d * .0006f; return d < 75 && (u - floorf(u) < w || v - floorf(v) < w) ? L5 : L1; }      // плитка
    default: { const float u = x * .06f, v = z * .06f, fu = u - floorf(u), fv = v - floorf(v); if (fu < .07f) return fmodf(fabsf(z + wt * 9), 6) < 2.2f ? L5 : L0; if (fv < .07f) return fmodf(fabsf(x - wt * 7), 7) < 2.2f ? L5 : L0; return r3::hash((int)(x * .5f) + 99, (int)(z * .5f)) > .93f ? L4 : L0; } }      // вогні машин унизу
}
struct Tn { uint8_t top, side, front; };
static Tn tones(uint8_t s) {
  static const Tn T[6][11] = {      // платформа, перешкода, балка, стіна, рухома, ламка, батут, міст, стовп, декорація, реквізит
    {{L5, L4, L5}, {L5, L3, L0}, {L5, L0, L0}, {L5, L4, L4}, {L5, L0, L0}, {L4, L0, L0}, {L0, L5, L5}, {L5, L0, L0}, {L0, L0, L0}, {L5, L4, L5}, {L5, L3, L0}},
    {{L5, L0, L0}, {L5, L3, L0}, {L5, L0, L0}, {L5, L4, L4}, {L5, L0, L0}, {L4, L0, L0}, {L0, L5, L5}, {L5, L0, L0}, {L0, L0, L0}, {L5, L4, L5}, {L5, L3, L0}},
    {{L5, L2, L3}, {L5, L3, L0}, {L5, L0, L0}, {L5, L4, L4}, {L5, L3, L4}, {L4, L0, L0}, {L0, L5, L5}, {L5, L0, L0}, {L0, L0, L0}, {L5, L3, L4}, {L5, L3, L0}},
    {{L1, L0, L0}, {L5, L3, L0}, {L5, L5, L0}, {L3, L0, L0}, {L3, L0, L0}, {L2, L0, L0}, {L5, L3, L3}, {L5, L5, L0}, {L5, L3, L3}, {L0, L0, L0}, {L5, L2, L3}},
    {{L5, L4, L3}, {L5, L4, L3}, {L5, L0, L0}, {L5, L3, L3}, {L5, L0, L0}, {L4, L3, L3}, {L0, L4, L4}, {L5, L0, L0}, {L0, L0, L0}, {L5, L3, L4}, {L5, L3, L0}},
    {{L1, L0, L0}, {L5, L3, L0}, {L5, L5, L0}, {L3, L0, L0}, {L3, L0, L0}, {L2, L0, L0}, {L5, L3, L3}, {L5, L5, L0}, {L5, L3, L3}, {L0, L0, L0}, {L5, L2, L3}}}; return T[theme][s];
}
static V3 camT;                                             // на що дивиться камера
static float cut(const Bx& b, const V3& f, const V3& w, float m) {      // де відрізок f…f+w входить у коробку: 0…1; 2 — повз
  const float o[3] = {f.x, f.y, f.z}, d[3] = {w.x, w.y, w.z}, lo[3] = {b.x0 - m, b.y0 - m, b.z0 - m}, hi[3] = {b.x1 + m, b.y1 + m, b.z1 + m}; float t0 = 0, t1 = 1;
  for (int q = 0; q < 3; q++) { if (fabsf(d[q]) < 1e-4f) { if (o[q] <= lo[q] || o[q] >= hi[q]) return 2; continue; } float a = (lo[q] - o[q]) / d[q], c = (hi[q] - o[q]) / d[q]; if (a > c) std::swap(a, c); t0 = max(t0, a); t1 = min(t1, c); if (t0 >= t1) return 2; } return t0;
}
static float far2(const Bx& b) { const float x = max(max(b.x0 - cam.x, cam.x - b.x1), 0.0f), z = max(max(b.z0 - cam.z, cam.z - b.z1), 0.0f); return x * x + z * z; }
// Бічна грань коробки: o — верхній лівий кут, u — уздовж; усе малюється трохи попереду стіни
struct Side { V3 o, u, n; float l, h; V3 at(float a, float b) const { return o + u * a - V3{0, b, 0} + n * .02f; } };
static void strip(const Side& s, float a0, float a1, float b0, float b1, int tone, uint8_t id = 0) { quadU(s.at(a0, b0), s.at(a1, b0), s.at(a1, b1), s.at(a0, b1), tone, id); }
static void hazard(const Side& s, int tone) { const float w = .42f; for (float a = 0; a < s.l; a += w * 2) { const float a1 = min(a + w, s.l), k = min(s.h * .6f, s.l - a1); quadU(s.at(a, s.h), s.at(a1, s.h), s.at(a1 + k, 0), s.at(a + k, 0), tone, 0); } }
static void dress(const Bx& b, const Side& s, float d2, bool front) {      // візерунок грані
  const int lit = night() ? L5 : L0; switch (b.s) {
    case S_BAR: case S_SWEEP: if (d2 < 900) hazard(s, L5); break;
    case S_WALL: { if (d2 > 700) break; const float dir = dot(s.u, V3{gSin(camY), 0, gCos(camY)}) >= 0 ? 1 : -1; if (theme == 2) { for (float a = .8f; a < s.l; a += .8f) r3::line(s.at(a, 0), s.at(a, s.h), L0); } else for (float y = 1.0f; y < 5; y += 1.0f) r3::line(s.at(0, y), s.at(s.l, y), night() ? L0 : L5); if (s.l > 3) for (float a = 1.2f; a < s.l - .8f; a += 2.4f) for (int k = -1; k <= 1; k += 2) { const float m = a + .25f * dir; quadU(s.at(m - .35f * dir, 2.8f + k * .75f), s.at(m + .10f * dir, 2.8f + k * .75f), s.at(m + .75f * dir, 2.8f), s.at(m + .30f * dir, 2.8f), night() ? L5 : L0, 0); } break; }      // стрілки: сюди бігти
    case S_FAR: case S_PLAT: { if (d2 > 2500) break; if (theme == 2) { float st = .7f; while (st * st * 5600 < d2 * 22) st *= 2; for (float a = st; a < s.l; a += st) r3::line(s.at(a, 0), s.at(a, s.h), L0); for (float y = 2.6f; y < s.h; y += 2.6f) strip(s, 0, s.l, y - .08f, y + .08f, L0); }
      else if (theme == 0) { if (d2 < 1500) for (int i = 0; i < 3; i++) { const float y = 1.6f + i * 3.4f; if (front) for (float a = .8f; a + 1.2f < s.l; a += 2.2f) strip(s, a, a + 1.2f, y, y + 1.4f, L0); else strip(s, .6f, s.l - .6f, y, y + 1.2f, L0); } }
      else if (theme == 1) { if (b.s == S_FAR && d2 < 1600) for (int i = 0; i < 3; i++) { const float y = .5f + i * 3.2f; strip(s, .4f, s.l / 2 - .2f, y, y + 2.6f, L0); strip(s, s.l / 2 + .2f, s.l - .4f, y, y + 2.6f, L0); } }
      else if (theme == 5) { if (d2 < 1600) for (int i = 0; i < 5; i++) for (int k = 0; k * 2.0f + 1.2f < s.l && k < 7; k++) if (r3::hash(b.seed + i * 13, k * 7) > .55f) strip(s, .6f + k * 2.0f, 1.6f + k * 2.0f, 1.2f + i * 2.8f, 2.5f + i * 2.8f, L5); }
      else if (theme == 3) { if (s.h > 2 && d2 < 700) { if (!front) for (float a = 1.0f; a + 1.1f < s.l; a += 2.0f) strip(s, a, a + 1.1f, .6f, 1.5f, L5); } }
      else if (theme == 4 && b.s == S_PLAT) for (int i = 1; i < 8; i++) { const float y = i * .9f; if (y < s.h) strip(s, 0, s.l, y - .06f, y + .06f, L0); if (i & 1) strip(s, s.l * .12f, s.l * .2f, y, y + .9f, L5); } break; }      // стос книжок
    case S_VAULT: case S_PROP: if (d2 < 500) { strip(s, .06f, s.l - .06f, .08f, .2f, L5); if (theme == 0 || theme == 5) for (float y = .4f; y < s.h - .1f; y += .22f) r3::line(s.at(.15f, y), s.at(s.l - .15f, y), front && !night() ? L5 : L0); else if (theme != 4) { r3::line(s.at(0, 0), s.at(min(s.l, 1.4f), s.h), L5); r3::line(s.at(s.l, 0), s.at(max(0.0f, s.l - 1.4f), s.h), L5); } } break;
    default: break; }
}
static void topLines(const Bx& b, int tone, float st) {       // шви на покрівлі: без них не видно швидкості
  const float R = 13, y = b.y1 + .012f, x0 = max(b.x0, cam.x - R), x1 = min(b.x1, cam.x + R), z0 = max(b.z0, cam.z - R), z1 = min(b.z1, cam.z + R); if (x0 >= x1 || z0 >= z1) return;
  for (float x = ceilf(x0 / st) * st; x < x1; x += st) if (x > b.x0 + .3f && x < b.x1 - .3f) r3::line({x, y, z0}, {x, y, z1}, tone); for (float z = ceilf(z0 / st) * st; z < z1; z += st) if (z > b.z0 + .3f && z < b.z1 - .3f) r3::line({x0, y, z}, {x1, y, z}, tone);
}
static void block(const Bx& q) {
  Bx b = q; const float d2 = far2(b); if (d2 > 80 * 80) return; const float fx = gSin(camY), fz = gCos(camY); if (fx * ((fx > 0 ? b.x1 : b.x0) - cam.x) + fz * ((fz > 0 ? b.z1 : b.z0) - cam.z) < (camP < -.6f ? -30 : 0)) return;
  if (b.k == CRUMB && b.t > 0 && b.t < .6f) { const float j = gSin(b.t * 70) * .05f; b.x0 += j; b.x1 += j; } if (d2 < 30 && b.s != S_PLAT && b.s != S_WALL && b.s != S_FAR && b.s != S_CRUMB && b.s != S_PAD && cut(b, camT, cam - camT, .3f) < 1) {      // затуляє бігуна — лишається тільки обрис
    const int t = night() ? L5 : L0; for (int k = 0; k < 2; k++) { const float y = k ? b.y1 : b.y0; r3::line({b.x0, y, b.z0}, {b.x1, y, b.z0}, t); r3::line({b.x1, y, b.z0}, {b.x1, y, b.z1}, t); r3::line({b.x1, y, b.z1}, {b.x0, y, b.z1}, t); r3::line({b.x0, y, b.z1}, {b.x0, y, b.z0}, t); } return; }
  Tn t = tones(b.s); if (theme == 2 && (b.s == S_PLAT || b.s == S_FAR || b.s == S_MOVE)) { static const uint8_t K[4] = {L5, L0, L4, L0}; t.front = t.side = K[b.seed & 3]; if (t.side == L5) t.side = L4; }
  if (cam.y > b.y1) { quadU({b.x0, b.y1, b.z0}, {b.x1, b.y1, b.z0}, {b.x1, b.y1, b.z1}, {b.x0, b.y1, b.z1}, t.top, 1);
    if (d2 < 260) switch (b.s) { case S_PLAT: case S_MOVE: topLines(b, night() ? L3 : L0, theme == 2 ? 2.6f : theme == 4 ? 3 : 2); break; case S_CRUMB: { const float y = b.y1 + .012f; r3::line({b.x0, y, b.z0}, {b.x1, y, b.z1}, night() ? L5 : L0); r3::line({b.x0, y, b.z1}, {b.x1, y, b.z0}, night() ? L5 : L0); break; }
      case S_PAD: { const float x = (b.x0 + b.x1) / 2, z = (b.z0 + b.z1) / 2, y = b.y1 + .02f, s = .55f + .12f * gSin(wt * 6); quadU({x - s, y, z}, {x, y, z - s}, {x + s, y, z}, {x, y, z + s}, night() ? L0 : L5, 0); break; } default: break; } }
  else if (cam.y < b.y0) quadU({b.x0, b.y0, b.z0}, {b.x1, b.y0, b.z0}, {b.x1, b.y0, b.z1}, {b.x0, b.y0, b.z1}, night() ? L2 : L0, 1);
  const float h = b.y1 - b.y0; if (cam.x > b.x1 || cam.x < b.x0) { const bool p = cam.x > b.x1; const Side s = {{p ? b.x1 : b.x0, b.y1, b.z0}, {0, 0, 1}, {p ? 1.0f : -1.0f, 0, 0}, b.z1 - b.z0, h}; quadU({s.o.x, b.y1, b.z0}, {s.o.x, b.y1, b.z1}, {s.o.x, b.y0, b.z1}, {s.o.x, b.y0, b.z0}, t.side, 2); dress(b, s, d2, false); }
  if (cam.z > b.z1 || cam.z < b.z0) { const bool p = cam.z > b.z1; const Side s = {{b.x0, b.y1, p ? b.z1 : b.z0}, {1, 0, 0}, {0, 0, p ? 1.0f : -1.0f}, b.x1 - b.x0, h}; quadU({b.x0, b.y1, s.o.z}, {b.x1, b.y1, s.o.z}, {b.x1, b.y0, s.o.z}, {b.x0, b.y0, s.o.z}, t.front, 3); dress(b, s, d2, true); }
}
static void shadowAt(const Run& r) { const float g = groundAt(r, r.p.x, r.p.z, r.p.y + .3f); if (g < r.p.y - 12) return; const float k = 1 - min(.6f, (r.p.y - g) * .12f), y = g + .03f; V3 c[6]; for (int i = 0; i < 6; i++) c[i] = {r.p.x + gCos(i * 1.047f) * .38f * k, y, r.p.z + gSin(i * 1.047f) * .38f * k}; const int t = night() ? L0 : L0; quadU(c[0], c[1], c[2], c[3], t, 0); quadU(c[0], c[3], c[4], c[5], t, 0); if (night()) for (int i = 0; i < 6; i++) r3::line(c[i] + V3{0, .01f, 0}, c[(i + 1) % 6] + V3{0, .01f, 0}, L5); }
static void flag(const V3& p, const V3& along, bool up, float t) {      // прапорець контрольної точки збоку від маршруту
  const V3 s = {along.z, 0, -along.x}, o = p + s * 1.7f; const int a = night() ? L5 : L0; r3::limb(o, o + V3{0, 2.3f, 0}, .06f, .05f, a, 5); const float y = up ? 2.25f : 1.0f; V3 q = o + V3{0, y, 0}; for (int i = 0; i < 3; i++) { const float w = gSin(t * 7 - i * 1.2f) * .12f * (up ? 1 : .2f); const V3 n = q + s * -.36f + along * w + V3{0, up ? 0 : -.18f, 0}; quadU(q, n, n - V3{0, .6f, 0}, q - V3{0, .6f, 0}, up ? (i & 1 ? L5 : L0) : L2, 6); q = n; }
}
static void gate(const V3& p, const V3& along, float t) {     // фініш: арка з шаховим полотном
  const V3 s = {along.z, 0, -along.x}; for (int k = -1; k <= 1; k += 2) r3::limb(p + s * (k * 2.1f), p + s * (k * 2.1f) + V3{0, 3.2f, 0}, .11f, .11f, L5, 5); for (int i = 0; i < 8; i++) for (int j = 0; j < 2; j++) { auto q = [&](int a, int b) { const float u = a / 4.0f - 1; return p + s * (u * 2.1f) + V3{0, 3.25f - b * .5f, 0} + along * (gSin(t * 4 + a) * .10f * b); }; quadU(q(i, j), q(i + 1, j), q(i + 1, j + 1), q(i, j + 1), (i + j) & 1 ? L5 : L0, 6); }
}
static uint8_t puffN = 0;
static void dust(const V3& p, int n, float sp, float up, int tone = -1) { while (n--) { Puff& q = W->puff[puffN++ % 40]; q = {p + V3{rnd(-.15f, .15f), .05f, rnd(-.15f, .15f)}, {rnd(-sp, sp), rnd(.2f, 1) * up, rnd(-sp, sp)}, rnd(.25f, .55f), (uint8_t)(tone >= 0 ? tone : night() ? L5 : L0), (uint8_t)(random(3) ? 1 : 2)}; } }
static bool noGate = false;
static void drawWorld(const Run& r, float dt) {              // без фігур: їх додає той, хто кличе
  for (int i = 0; i < nb; i++) block(W->b[i]); for (int i = 0; i < nc; i++) { const Coin& c = W->c[i]; const V3 d = c.p - cam; if (c.got || dot(d, d) > 1100) continue; const float a = wt * 3.4f + i * .5f; const V3 u = {gCos(a) * .24f, 0, gSin(a) * .24f}, p = c.p + V3{0, .05f * gSin(wt * 3 + i), 0}, y = {0, .3f, 0}; quadU(p - u, p + y, p + u, p - y, L5, 5); if (dot(d, d) < 150) quadU(p - u * .4f, p + y * .4f, p + u * .4f, p - y * .4f, L0, 0); }
  for (int i = max(1, r.wp - 2); i < min(nw, r.wp + 14); i++) { const Wp& w = W->w[i]; const V3 q = W->w[min(i + 1, nw - 1)].p - W->w[i - (i == nw - 1)].p; const bool ax = fabsf(q.x) > fabsf(q.z); const V3 al = ax ? V3{q.x > 0 ? 1.0f : -1.0f, 0, 0} : V3{0, 0, q.z > 0 ? 1.0f : -1.0f}; if (w.act & W_CP) flag(w.p, al, i <= r.cp, wt); if (w.act & W_FIN && !noGate) gate(w.p, al, wt);
    if (w.act & (W_JUMP | W_WALL) && i > r.wp && i < r.wp + 6) { const V3 c = wpAt(i) + V3{0, .02f, 0} - al * .2f, s = {al.z, 0, -al.x}; for (int k = 0; k < 2; k++) { const V3 o = c - al * (.55f * k); for (int m = -1; m <= 1; m += 2) quadU(o + al * .25f, o + al * -.05f, o + s * (m * .6f) - al * .55f, o + s * (m * .6f) - al * .25f, night() ? L5 : L0, 0); } } }      // стрілки на підлозі там, де час стрибати
  for (auto& p : W->puff) if (p.t > 0) { p.t -= dt; p.v.y -= dt * 5; p.p = p.p + p.v * dt; r3::dot(p.p, p.size, p.tone); }
  if (theme == 3) { for (int i = 0; i < 4; i++) { const float z = cam.z + 70 - fmodf(wt * 17 + i * 20 + cam.z, 80); r3::limb({-6.5f, -3.7f, z}, {-6.5f, 3.6f, z}, .12f, .10f, L5, 5); r3::limb({-6.5f, 3.2f, z}, {-3.6f, 3.4f, z}, .07f, .05f, L5, 5); } for (int k = 0; k < 2; k++) r3::line({-3.7f, 4.4f - k * .8f, cam.z - 2}, {-3.7f, 4.4f - k * .8f, cam.z + 60}, L4); }      // стовпи вздовж колії
  if (theme == 2 || theme == 0) for (int i = 0; i < 3; i++) { const float a = wt * .22f + i * 2.1f; const V3 c = {r.p.x + gSin(a) * 15, 6.5f + i + r.p.y * .5f, r.p.z + 16 + gCos(a) * 9}; const float f = gSin(wt * 8 + i) * .45f; r3::line(c, c + V3{-.8f, f, 0}, L0); r3::line(c, c + V3{.8f, f, 0}, L0); r3::line(c + V3{0, .06f, 0}, c + V3{-.8f, f + .06f, 0}, L0); r3::line(c + V3{0, .06f, 0}, c + V3{.8f, f + .06f, 0}, L0); }      // птахи
}
static void finish3d() { r3::fog(150, 151, night() ? L0 : theme == 4 ? L1 : L4); r3::floor(groundY(), groundTone); r3::sky(skyTone); r3::show(); }
static void aim(const V3& eye, float yaw, float pitch, float roll, float zoom) { cam = eye; camY = yaw; camP = pitch; r3::light({0, -1, 0}, 1, 0); r3::fog(62, 63, night() ? L0 : L4); r3::camera(cam, yaw, pitch, roll, zoom); r3::begin(); }
static float room(const V3& f, const V3& w) { float k = 1; for (int i = 0; i < nb; i++) { const Bx& b = W->b[i]; if (b.s == S_PLAT || b.s == S_WALL || b.s == S_FAR) k = min(k, cut(b, f, w, .25f)); } return k; }      // яка частка штанги камери вільна
static const float SIDE_ = .17f;                              // камера трохи збоку: видно крок, а не саму спину
static void follow(const Run& r, float dt, float off, float dist) {      // камера за спиною; коли там стіна — заходить збоку або згори, і лише потім наближається
  static const float CY[6] = {0, .5f, -.5f, 1.0f, -1.0f, 0}, CH[6] = {1.5f, 1.8f, 1.8f, 2.2f, 2.2f, 4.2f}; static float yaw, yo, hi; static int8_t cw; const bool cutTo = dt < 0;
  if (cutTo) { yaw = r.yaw + off; camF = r.p.y; camD = 1; camR = yo = 0; hi = CH[0]; cw = 0; dt = 1; } const float side = r.st == WALL ? (r.n.x * r.to.z - r.n.z * r.to.x > 0 ? 1 : -1) : 0; yaw += wrap(r.yaw + off + side * .16f - yaw) * min(1.0f, dt * 5.5f); camF += (r.p.y - camF) * min(1.0f, dt * (r.p.y < camF ? 9 : 6)); camR += (side * -.12f - r.tv * .018f - camR) * min(1.0f, dt * 6); camZ += (74 - r.flow * 7 - (r.st == SLIDE ? 5 : 0) - camZ) * min(1.0f, dt * 4);
  const V3 f = {r.p.x, camF + 1.25f, r.p.z}; auto arm = [&](float a, float h) { return V3{-gSin(yaw + a) * dist, h, -gCos(yaw + a) * dist}; }; if (cw && room(f, arm(0, CH[0])) > .95f) cw = 0; else if (room(f, arm(CY[cw], CH[cw])) < .7f) { float best = -1; for (int i = 0; i < 6; i++) { const float q = min(.95f, room(f, arm(CY[i], CH[i]))); if (q > best + .02f) { best = q; cw = (int8_t)i; } } }
  yo += (CY[cw] - yo) * min(1.0f, dt * 5); hi += (CH[cw] - hi) * min(1.0f, dt * 5); const V3 w = arm(yo, hi); const float k = max(room(f, w), .3f); camD += (k - camD) * min(1.0f, dt * (k < camD ? 16 : 2.5f)); const V3 e = f + w * camD + V3{0, (1 - camD) * 1.1f, 0}; const float hd = max(.4f, sqrtf((f.x - e.x) * (f.x - e.x) + (f.z - e.z) * (f.z - e.z))); camT = f; aim(e, yaw + yo, atan2f(f.y - .02f - e.y, hd) + .105f, camR, camZ);
}

// ── Гра: стани, збереження, зв'язок ──────────────────────────────────────────
struct Save { uint8_t ver, look, open, stars[6]; uint8_t coins[6]; uint16_t looks, falls, wins, races, best[6]; uint32_t purse; };      // best — соті секунди
static Save s; static bool loaded = false;
static void save() { gSave("parkour", &s, sizeof s); }
static void load() { if (loaded) return; loaded = true; if (gLoad("parkour", &s, sizeof s) && s.ver == 1) return; memset(&s, 0, sizeof s); s.ver = 1; s.open = 1; s.looks = 1; }
enum St : uint8_t { TITLE, MENU, LOOKS, PLAY, DONE, LOBBY, PICK } static st = TITLE;
static int sel = 0, menuAt = 0, got, medal, round_ = 0, runFalls; static float stT, sayT, tipT, dead, demoT, newBest, lookPop; static bool coachOn, rec, waitMsg; static const char *say = nullptr, *tip = nullptr; static uint16_t myFin;
static void go(St n) { st = n; stT = 0; }
static void talk(const char* t, float time = 1.8f) { say = t; sayT = time; }
static void label(int x, int y, const char* t, int al = 0) { u8g2.setFont(u8g2_font_4x6_tf); const int w = u8g2.getStrWidth(t); x -= al == 2 ? w : al == 1 ? w / 2 : 0; u8g2.setDrawColor(0); u8g2.drawBox(x - 1, y - 6, w + 2, 7); u8g2.setDrawColor(1); u8g2.drawStr(x, y, t); }
static void clock_(char* b, size_t n, float t) { const int c = (int)(max(0.0f, t) * 100 + .5f); snprintf(b, n, "%d:%02d.%d", c / 6000, c / 100 % 60, c / 10 % 10); }
static bool world() { if (!W && (W = (World*)bigAlloc(sizeof(World)))) memset(W, 0, sizeof(World)); if (W && r3::open()) return true; r3::close(); free(W); W = nullptr; uiToast("Not enough memory"); audioEvent(SND_ERROR); return false; }
static void ghostName(char* b, size_t n) { snprintf(b, n, "parkour_g%d", lvl); }

struct Net { uint8_t kind, lvl, round, look, an, yaw, prog, ph, coins; int8_t vx, vy, vz; int16_t x, y, z, clk; uint16_t fin; }; static Net you; static bool online = false, host = false, youOk = false, youNew; static float netT, youAge, endT; static V3 youP; static float youYaw; static uint8_t myAn, winsMe, winsYou;      // kind: 0 обирає рівень, 1 біжить
static void start(int n, float from);
static void leaveNet() { if (online) { online = false; mpEnd(); } }
static bool netStep(float dt) {                               // false — друг зник
  Net n; youAge += dt; if (mpRecv(&n, sizeof n) == sizeof n && n.lvl < NL && n.look < NLOOK) { you = n; youAge = 0; youNew = true; youOk = true;
    if (!host && n.kind == 1 && n.round != round_) { round_ = n.round; start(n.lvl, n.clk / 100.0f); }      // господар почав забіг
    else if (!host && n.kind == 0 && st == DONE) { go(PICK); u8g2.startTransition(0, 260); }
    if (!host && st == PLAY && n.kind == 1 && n.round == round_) { const float e = n.clk / 100.0f + .02f - wt; if (fabsf(e) > .4f) wt += e; else wt += e * .08f; } }      // годинник забігу — господарів
  if ((netT += dt) > .045f) { netT = 0; Net m = {(uint8_t)(st == PLAY || st == DONE), (uint8_t)(st == PICK ? min(sel, NL - 1) : lvl), (uint8_t)round_, s.look, myAn, (uint8_t)(int)(me.yaw * 40.7437f), (uint8_t)(me.prog * 250), (uint8_t)(int)(figMe.ph * 40), (uint8_t)got, (int8_t)clampf(me.v.x * 8, -127, 127), (int8_t)clampf(me.v.y * 4, -127, 127), (int8_t)clampf(me.v.z * 8, -127, 127), (int16_t)(me.p.x * 64), (int16_t)(me.p.y * 64), (int16_t)(me.p.z * 64), (int16_t)clampf(wt * 100, -30000, 30000), myFin}; mpSend(&m, sizeof m); }
  if (mpLinked()) return true; gPauseDrop(); uiToast("Friend left", nullptr, 1500); online = false; mpEnd(); go(MENU); sel = 7; build(0); respawn(coach); u8g2.startTransition(-1); return false;
}
static void start(int n, float from) {
  build(n); wt = from; memset(&me, 0, sizeof me); respawn(me); memset(&coach, 0, sizeof coach); respawn(coach); coach.p = coach.p + V3{0, 0, 2.6f}; if (online) me.p.x += host ? -.8f : .8f; got = runFalls = 0; dead = 0; myFin = 0; endT = 0; tip = say = nullptr; tipT = 0; for (auto& p : W->puff) p.t = 0; figMe.chain = figYou.chain = 0; youP = W->w[0].p + V3{host ? .8f : -.8f, 0, 0}; youYaw = 0; you.fin = 0; you.kind = 0; W->rec.n = 0;
  if (!online) { char b[16]; ghostName(b, sizeof b); if (!s.best[n] || !gLoad(b, &W->gh, sizeof(Track)) || W->gh.n > NG) W->gh.n = 0; } coachOn = !online && !s.best[n]; go(PLAY); follow(me, -1, SIDE_, 4.5f); keyConsumeAll(); u8g2.startTransition(0, 300);
}
static uint8_t rollTip = 0;                                  // підказка про перекид: тричі й лише доки не навчились
static void snd(uint16_t ev) {                                // звук, вібро й пил на кожну подію
  if (ev & E_JUMP) { audioTone(420, 18, 120); audioTone(640, 24, 120); dust(me.p, 3, 1, .8f); } if (ev & E_LAND) { audioTone(170, 14, 130); dust(me.p, 4, 1.8f, .7f); } if (ev & E_HARD) { audioTone(120, 40); audioTone(80, 60); dust(me.p, 12, 3, 1.4f); gShake(3); vibroGame(70); if (rollTip < 3) { rollTip++; talk(me.st == HURT ? "Ouch. Hold DOWN to roll" : "Heavy. DOWN = roll"); } } if (ev & E_ROLL) { rollTip = 3; audioTone(260, 24, 140); audioTone(330, 24, 140); dust(me.p, 8, 2.4f, 1); vibroGame(25); }
  if (ev & E_VAULT) { audioTone(520, 16, 130); audioTone(700, 20, 130); } if (ev & E_GRAB) { audioTone(300, 18, 140); vibroGame(20); dust(me.p + V3{0, REACH, 0}, 3, .8f, .3f); } if (ev & E_WALL) { audioTone(600, 14, 120); audioTone(760, 14, 120); } if (ev & E_PAD) { for (int i = 0; i < 5; i++) audioTone(300 + i * 130, 22, 170); dust(me.p, 8, 2, 2); vibroGame(30); } if (ev & E_HIT) { audioTone(90, 90); gShake(5); vibroGame(120); ledFlash(255, 40, 0, 300); talk("BONK! That was a bridge"); } if (ev & E_SLIDE) audioTone(210, 40, 100);
}
static void finishRun() {
  setSt(me, WON); myFin = (uint16_t)clampf(wt * 100, 1, 65000); audioTone(659, 80); audioTone(784, 80); audioTone(1047, 80); audioTone(1319, 200); ledFlash(0, 255, 120, 600); medal = wt * 10 <= LV[lvl].gold ? 3 : wt * 10 <= LV[lvl].silver ? 2 : 1; newBest = 0; rec = false; me.wp = nw - 1; me.prog = 1;
  s.purse += got; s.coins[lvl] = max(s.coins[lvl], (uint8_t)got); s.falls += runFalls; { rec = !s.best[lvl] || myFin < s.best[lvl]; if (rec) { newBest = s.best[lvl] ? (s.best[lvl] - myFin) / 100.0f : 0; s.best[lvl] = myFin; if (W->rec.n && W->rec.n < NG) { W->rec.cs = myFin; char b[16]; ghostName(b, sizeof b); gSave(b, &W->rec, sizeof(Track)); } } s.stars[lvl] = max(s.stars[lvl], (uint8_t)medal); }
  if (lvl + 2 > s.open && lvl + 1 < NL) s.open = lvl + 2; bool all = true; for (int i = 0; i < NL; i++) all &= s.stars[i] == 3; if (all) s.looks |= 1 << (NLOOK - 1); save(); if (!online) go(DONE);
}
static void fell() {
  dead = .75f; runFalls++; audioTone(500, 60); audioTone(380, 60); audioTone(260, 60); audioTone(150, 120); vibroGame(60); talk(theme == 4 && random(2) ? "Straight into the soup" : theme == 2 && random(2) ? "Splash! The crabs are upset" : theme == 3 && random(2) ? "Mind the closing doors" : FELL[random(8)], 2.4f);
}
static Inp keys() { const Inp i = {keyDown(BTN_UP), keyDown(BTN_DOWN), keyDown(BTN_LEFT), keyDown(BTN_RIGHT), keyDown(BTN_A), keyPressed(BTN_A), keyPressed(BTN_DOWN)}; return i; }
#if defined(GAMEOS_EMU)
static bool botPlays() { const char* e = getenv("PARK_BOT"); return e && *e == '1'; }      // перевірка рівнів: замість людини біжить бот
static void relay(float dt) { const char* e = getenv("PARK_BOT"); if (!e || *e != '2') return; const Inp i = bot(me, dt); char b[8]; int n = 0; if (i.up) b[n++] = 'u'; if (i.down) b[n++] = 'd'; if (i.left) b[n++] = 'l'; if (i.right) b[n++] = 'r'; if (i.a) b[n++] = 'a'; b[n] = 0; setenv("PARK_KEYS", b, 1); }      // бот підказує, а кнопки тисне скрипт — перевірка справжнього керування
static void trace(const char* what) { if (getenv("PARK_LOG")) fprintf(stderr, "[park] %s lvl=%d t=%.2f p=(%.1f %.1f %.1f) yaw=%.2f st=%d wp=%d/%d kb=%d spd=%.1f vy=%.1f\n", what, lvl, wt, me.p.x, me.p.y, me.p.z, me.yaw, me.st, me.wp, nw, (int)me.kb, me.spd, me.v.y); }
static void tracePath(float w0) { static const float every = getenv("PARK_STEP") ? atof(getenv("PARK_STEP")) : 3; if ((int)(wt / every) != (int)(w0 / every)) trace("at"); }
#else
static bool botPlays() { return false; }
static void relay(float) {}
static void trace(const char*) {}
static void tracePath(float) {}
#endif
static void simulate(float dt, bool playing) {               // один кадр світу: дрібними однаковими кроками, тож рух не залежить від кадрів
  const int n = max(1, (int)ceilf(dt / .0125f)); const float h = dt / n; Inp i = keys(), c = {false, false, false, false, false, false, false}; if (botPlays()) i = bot(me, dt); relay(dt); if (!playing || dead > 0) i = c; const bool run = wt >= 0; if (!run && !botPlays()) { i.aP = i.a = i.down = i.downP = false; i.up = false; } if (!run) i = c;
  me.ev = 0; findNear(me); if (coachOn) { findNear(coach); if (run && !(coach.st == GROUND && coach.prog - me.prog > 13 / total && coach.wp > 1)) c = bot(coach, dt); }
  for (int k = 0; k < n; k++) { worldStep(h); if (dead <= 0 || me.p.y > groundY()) step(me, i, h); if (coachOn) step(coach, c, h); }
}
static void drawFigs(float dt) {
  float k; const uint8_t a = animOf(me, k); myAn = a == A_IDLE && stT > 9 && fmodf(stT, 9) < 5 && me.st == GROUND ? A_STRETCH : a; if (wt < 0) myAn = A_STRETCH; const uint8_t was = figMe.ph > PI_; if (dead > 0) myAn = A_PANIC; animate(figMe, myAn, me.st == WALL ? 9 : me.spd, dt, k); if (me.st == GROUND && me.spd > 4 && was != (figMe.ph > PI_)) { audioTone(was ? 118 : 104, 7, 45); if (me.flow > .5f) dust(me.p, 1, .6f, .5f); } if (me.st == WALL && was != (figMe.ph > PI_)) audioTone(300, 8, 60); if (me.st == SLIDE && random(3) == 0) dust(me.p, 1, 1.2f, .8f);
  shadowAt(me); figure(me.p, me.yaw, figMe, LOOK[s.look], dt);
  if (coachOn && len(coach.p - cam) > 1.2f && len(coach.p - me.p) > .8f) { const uint8_t q = animOf(coach, k); animate(figCo, q == A_IDLE && wt > 1 ? A_WIN : q, coach.st == WALL ? 9 : coach.spd, dt, k); static const Look CO = {"", "", 0, L5, L5, L5, L5, L5, H_CAP, K_NONE}; figure(coach.p, coach.yaw, figCo, CO, dt); }
  if (!online && W->gh.n > 2 && wt > 0) { const float q = wt * GHZ; const int i = (int)q; if (i + 1 < W->gh.n) { const Gs *g = W->gh.s + i, *p0 = i ? g - 1 : g, *p3 = i + 2 < W->gh.n ? g + 2 : g + 1; const float u = q - i; auto cr = [&](int a, int b, int c, int d) { return (b + .5f * u * (c - a + u * (2 * a - 5 * b + 4 * c - d + u * (3 * (b - c) + d - a)))) / 32.0f; }; const V3 p = {cr(p0->x, g->x, g[1].x, p3->x), cr(p0->y, g->y, g[1].y, p3->y), cr(p0->z, g->z, g[1].z, p3->z)}; const float yw = g->yaw / 40.7437f + wrap((int8_t)(g[1].yaw - g->yaw) / 40.7437f) * u; animate(figGh, g->an < NAN_ ? g->an : A_RUN, 7, dt); if (len(p - me.p) > .9f && len(p - cam) > 1.5f) figure(p, yw, figGh, LOOK[0], dt, night() ? L0 : L5); } }
  if (online && youOk && you.round == round_ && you.kind == 1) { const V3 v = {you.vx / 8.0f, you.vy / 4.0f, you.vz / 8.0f}, e = V3{you.x / 64.0f, you.y / 64.0f, you.z / 64.0f} + v * min(youAge + .03f, .25f); youP = len(e - youP) > 4 ? e : mix(youP, e, min(1.0f, dt * 14)); youYaw += wrap(you.yaw / 40.7437f - youYaw) * min(1.0f, dt * 12); if (youNew && you.an == A_RUN) figYou.ph += wrap(you.ph / 40.0f - figYou.ph) * .3f; youNew = false; animate(figYou, you.an < NAN_ ? you.an : A_RUN, sqrtf(v.x * v.x + v.z * v.z), dt); if (len(youP - cam) > 1.4f) figure(youP, youYaw, figYou, LOOK[you.look], dt); }
}
static void timeline() {                                      // смужка маршруту: я — квадрат, привид чи друг — рамка
  const int X = 44, L = 40; u8g2.setDrawColor(0); u8g2.drawBox(X - 3, 0, L + 7, 7); u8g2.setDrawColor(1); u8g2.drawHLine(X, 3, L + 1); u8g2.drawVLine(X + L, 1, 5); float o = -1; if (online && youOk) o = you.prog / 250.0f; else if (coachOn) o = coach.prog; else if (W->gh.n && W->gh.cs) o = min(1.0f, wt * 100 / W->gh.cs); if (o >= 0) { const int x = X + (int)(max(0.0f, o) * L); u8g2.setDrawColor(0); u8g2.drawBox(x - 1, 2, 3, 3); u8g2.setDrawColor(1); u8g2.drawFrame(x - 1, 2, 3, 3); } const int x = X + (int)(me.prog * L); u8g2.drawBox(x - 1, 1, 3, 5);
}
static void hud(float dt) {
  char b[36]; clock_(b, sizeof b, myFin ? myFin / 100.0f : wt); label(2, 7, b); snprintf(b, sizeof b, "%d/%d", got, nc); label(126, 7, b, 2); timeline(); if (say && sayT > 0) label(64, 16, say, 1); if (tip && tipT > 0) label(64, 63, tip, 1);
  if (me.wp + 1 < nw && me.st == GROUND && wt > 1) { static float lost = 0; const V3 d = wpAt(me.wp + 1) - me.p; const float q = wrap(atan2f(d.x, d.z) - camY); lost = fabsf(q) > .9f ? lost + dt : 0; if (lost > 1.1f) { const int k = q > 0 ? 1 : -1, x = k > 0 ? 119 : 9; u8g2.setDrawColor(0); u8g2.drawBox(x - 7, 26, 14, 13); u8g2.setDrawColor(1); u8g2.drawTriangle(x - k * 4, 27, x - k * 4, 37, x + k * 5, 32); } }      // загубились — стрілка до наступної точки
  if (wt < 0) { static const char* const N[4] = {"GO!", "1", "2", "3"}; if (online && wt > -3) { const char* c = N[min(3, (int)ceilf(-wt))]; u8g2.setFont(u8g2_font_ncenB12_tf); const int w = u8g2.getStrWidth(c); u8g2.setDrawColor(0); u8g2.drawRBox(56 - w / 2, 20, w + 16, 20, 4); u8g2.setDrawColor(1); u8g2.drawRFrame(56 - w / 2, 20, w + 16, 20, 4); u8g2.drawStr(64 - w / 2, 36, c); } else if (!online && tipT <= 0) label(64, 63, LV[lvl].note, 1); }
  else if (wt < .8f && !tipT) label(64, 24, "GO!", 1);
}
static void streaks() { if (me.flow < .55f || me.st == HANG || me.st == CLIMB) return; u8g2.setDrawColor(2); for (int i = 0; i < 7; i++) { const float q = wt * 1.9f + r3::hash(i, 1), f = q - floorf(q), a = r3::hash(i, (int)floorf(q)) * 2 * PI_, r = 44 + f * 40, x = 64 + gCos(a) * r * 1.2f, y = 30 + gSin(a) * r * .7f; if (y > 9 && y < 56) u8g2.drawLine((int)x, (int)y, (int)(x + gCos(a) * 7), (int)(y + gSin(a) * 4)); } u8g2.setDrawColor(1); }      // вітер по краях, коли розігнались
static void playRun(float dt) {
  if (keyPressed(BTN_B)) { gPauseOpen(); return; } const float w0 = wt; if (online && host && wt < -3 && !(youOk && you.round == round_ && you.kind == 1)) wt = -3.6f; if (w0 < 0 && !online && keyPressed(BTN_A)) wt = -.001f;      // господар чекає, доки друг теж відкриє рівень
  simulate(dt, st == PLAY && me.st != WON); if (w0 < 0 && wt >= 0) { audioTone(1047, 160); stT = 0; } else if (online && wt < 0 && ceilf(w0) != ceilf(wt)) audioTone(523, 60);
  tracePath(w0); snd(me.ev); if (me.st != WON) { if (advance(me)) { talk(runFalls ? "Checkpoint!" : "Checkpoint! No falls yet"); audioTone(784, 40); audioTone(1175, 70); for (int i = 0; i < 6; i++) dust(me.p + V3{0, 1, 0}, 1, 2, 2); } if (coachOn) { advance(coach); if (coach.wp == nw - 1 && coach.st != WON) setSt(coach, WON); if (coach.p.y < floorOf(coach)) { const int cp = coach.cp; respawn(coach); coach.cp = cp; } }
    for (int i = 0; i < nc; i++) { Coin& c = W->c[i]; if (c.got) continue; const V3 d = c.p - me.p - V3{0, high(me) * .5f, 0}; if (d.x * d.x + d.z * d.z < .7f && fabsf(d.y) < 1.25f) { c.got = true; got++; audioTone(1319, 24, 170); audioTone(1976, 40, 170); dust(c.p, 3, 1.4f, 1.4f, night() ? L5 : L0); } }
    for (int i = 0; i < nt; i++) { Tip& t = W->t[i]; const float dx = t.x - me.p.x, dz = t.z - me.p.z; if (!t.on && wt > .3f && dx * dx + dz * dz < 12) { t.on = true; tip = HINT[t.i]; tipT = 4.2f; } }
    if (!online && wt >= 0 && W->rec.n < NG && wt * GHZ >= W->rec.n) W->rec.s[W->rec.n++] = {(int16_t)(me.p.x * 32), (int16_t)(me.p.y * 32), (int16_t)(me.p.z * 32), (uint8_t)(int)(me.yaw * 40.7437f), myAn};
    if (dead > 0) { if ((dead -= dt) <= 0) { trace("respawn"); respawn(me); figMe.chain = 0; follow(me, -1, SIDE_, 4.5f); u8g2.startTransition(0, 240); } } else if (me.p.y < floorOf(me)) { trace("fell"); fell(); } else if (me.wp == nw - 1) { trace("finish"); finishRun(); } }
  if (st == DONE) return; if (dead > 0) { const V3 d = me.p + V3{0, 1, 0} - cam; camY += wrap(atan2f(d.x, d.z) - camY) * min(1.0f, dt * 8); camP += (atan2f(d.y, max(.5f, sqrtf(d.x * d.x + d.z * d.z))) - camP) * min(1.0f, dt * 8); aim(cam, camY, camP, 0, camZ); }      // камера лишається вгорі й дивиться, як ми зменшуємось
  else if (me.st == WON) follow(me, dt, PI_ + gSin(stT * .5f) * .5f, 4.2f); else follow(me, dt, SIDE_ + (wt < 0 ? min(1.0f, -wt / 1.5f) * 2.6f : 0), 4.5f);
  noGate = me.st == WON; drawWorld(me, dt); noGate = false; drawFigs(dt); finish3d(); streaks(); hud(dt); if (online && me.st == WON) label(64, 24, "Waiting for friend...", 1); gFxDraw(dt); gPresent(dt); ledFlashUpdate();
  if (online) { if (you.fin && !myFin && you.round == round_) { endT += dt; static char q[30]; snprintf(q, sizeof q, "Friend is there! %d s left", max(0, 30 - (int)endT)); tip = nullptr; talk(q, .2f); if (endT > 30) { myFin = 65535; setSt(me, WON); } } if (myFin && you.fin && you.round == round_ && stT > .5f) { s.races++; const bool win = myFin < you.fin; if (win) { s.wins++; winsMe++; } else if (you.fin < myFin) winsYou++; save(); audioEvent(win ? SND_SUCCESS : SND_ERROR); go(DONE); } }
}
static void star(int x, int y, bool on, float pop, float size = 1) { static const int8_t P[10][2] = {{0, -6}, {2, -2}, {6, -2}, {3, 1}, {4, 5}, {0, 3}, {-4, 5}, {-3, 1}, {-6, -2}, {-2, -2}}; const float k = (on ? pop : 1) * size; for (int i = 0; i < 10; i++) { const int j = (i + 1) % 10, x0 = x + (int)roundf(P[i][0] * k), y0 = y + (int)roundf(P[i][1] * k), x1 = x + (int)roundf(P[j][0] * k), y1 = y + (int)roundf(P[j][1] * k); if (on) u8g2.drawTriangle(x, y, x0, y0, x1, y1); u8g2.drawLine(x0, y0, x1, y1); } }
static void doneRun(float dt) {                               // підсумок: ліворуч танцює бігун, праворуч — час і зірки
  worldStep(dt); findNear(me); Inp i = {false, false, false, false, false, false, false}; me.ev = 0; step(me, i, dt); follow(me, dt, PI_ - .30f + gSin(stT * .4f) * .25f, 3.7f); { const float a = camY + .44f; aim(cam, a, camP, 0, 74); } noGate = true; drawWorld(me, dt); noGate = false; drawFigs(dt); finish3d(); if (random(5) == 0 && medal > 1 && stT < 6) dust(me.p + V3{rnd(-1, 1), 2.6f, rnd(-1, 1)}, 3, 2, 1.5f, random(2) ? L5 : L0);
  const float in = easeOutBack(min(1.0f, stT * 2.4f)); const int X = 128 - (int)(74 * in); u8g2.setDrawColor(0); u8g2.drawBox(X, 0, 90, 64); u8g2.setDrawColor(1); u8g2.drawVLine(X, 0, 64); char b[40]; const int C = X + 37; auto mid = [&](int y, const char* t) { u8g2.drawStr(C - u8g2.getStrWidth(t) / 2, y, t); };
  u8g2.setFont(UI_FONT); if (online) { const bool win = myFin < you.fin; mid(11, myFin == you.fin ? "Draw!" : win ? "You win!" : "Friend wins"); u8g2.setFont(u8g2_font_4x6_tf); clock_(b, sizeof b, myFin / 100.0f); const int L = X + 6, R = X + 68; u8g2.drawStr(L, 24, "you"); if (myFin == 65535) strcpy(b, "not there"); u8g2.drawStr(R - u8g2.getStrWidth(b), 24, b); clock_(b, sizeof b, you.fin / 100.0f); if (you.fin == 65535) strcpy(b, "not there"); u8g2.drawStr(L, 33, "friend"); u8g2.drawStr(R - u8g2.getStrWidth(b), 33, b); snprintf(b, sizeof b, "races won %d : %d", winsMe, winsYou); mid(45, b); mid(61, host ? "A next   B leave" : "B leave"); if (!host) mid(54, "friend picks next"); }
  else { mid(10, LV[lvl].name); for (int k = 0; k < 3; k++) { const float p = clampf(stT * 2.5f - 1 - k * .7f, 0, 1); star(C - 18 + k * 18, 21, k < medal && p > 0, easeOutBack(p)); static float lt = 0; if (k < medal && p > 0 && lt * 2.5f - 1 - k * .7f <= 0) audioTone(880 + k * 220, 60); if (k == 2) lt = stT; } clock_(b, sizeof b, myFin / 100.0f * min(1.0f, stT * 1.6f)); u8g2.setFont(u8g2_font_7x13B_tf); mid(41, b); u8g2.setFont(u8g2_font_4x6_tf); if (rec && newBest > 0) snprintf(b, sizeof b, "new best, -%.2f s", newBest); else if (rec) strcpy(b, "first time here!"); else { char c[12]; clock_(c, sizeof c, s.best[lvl] / 100.0f); snprintf(b, sizeof b, "best %s", c); } mid(48, b); if (medal < 3) snprintf(b, sizeof b, "%s star: %d.%d s", medal == 1 ? "2nd" : "3rd", (medal == 1 ? LV[lvl].silver : LV[lvl].gold) / 10, (medal == 1 ? LV[lvl].silver : LV[lvl].gold) % 10); else snprintf(b, sizeof b, "%d coins, %d falls", got, runFalls); mid(55, b); mid(63, "A next   < again"); }
  u8g2.sendBuffer(); ledFlashUpdate(); if (stT < .8f) return;
  if (online) { if (keyPressed(BTN_B)) { leaveNet(); go(MENU); sel = 7; build(0); respawn(coach); audioEvent(SND_BACK); u8g2.startTransition(-1); } else if (host && keyPressed(BTN_A)) { sel = (lvl + 1) % NL; go(PICK); audioEvent(SND_SELECT); u8g2.startTransition(0, 260); } return; }
  if (keyPressed(BTN_LEFT)) { audioEvent(SND_SELECT); start(lvl, -1.2f); } else if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); if (lvl + 1 < NL) start(lvl + 1, -2.2f); else { sel = lvl; go(MENU); build(sel); respawn(coach); u8g2.startTransition(-1); } } else if (keyPressed(BTN_B)) { audioEvent(SND_BACK); sel = lvl; go(MENU); build(sel); respawn(coach); u8g2.startTransition(-1); }
}

// ── Меню: за карткою рівня його саме зараз пробігає бот ─────────────────────
static void demo(float dt) {
  demoT += dt; findNear(coach); Inp c = bot(coach, dt); const int n = max(1, (int)ceilf(dt / .0125f)); for (int k = 0; k < n; k++) { worldStep(dt / n); step(coach, c, dt / n); } advance(coach); if (coach.wp >= nw - 1 || coach.p.y < floorOf(coach) - 4) { coach.cp = coach.wp = 0; coach.prog = 0; respawn(coach); follow(coach, -1, 0, 5.4f); }
  follow(coach, dt, gSin(demoT * .35f) * .7f, 5.4f); if (st == MENU || st == PICK) aim(cam, camY, camP - .17f, 0, 70); drawWorld(coach, dt); float k; const uint8_t a = animOf(coach, k); animate(figMe, a, coach.st == WALL ? 9 : coach.spd, dt, k); shadowAt(coach); figure(coach.p, coach.yaw, figMe, LOOK[s.look], dt); finish3d();
}
static void titleBack(float t, float dt) { if (!world()) return; static float lt = 9; if (t < lt) { build(0); memset(&coach, 0, sizeof coach); respawn(coach); follow(coach, -1, 0, 5.4f); } lt = t; demo(dt); }
static void stage(int look, float dt, uint8_t an, bool two) {      // подіум для вбрання; two — двоє біжать поруч
  theme = 5; const float a = stT * .7f; aim(two ? V3{0, 1.5f, 5.2f} : V3{gSin(a) * 3.2f, 1.45f, gCos(a) * 3.2f}, two ? PI_ : a + PI_, two ? -.20f : -.22f, 0, 72); wt += dt; animate(figMe, an, 7, dt); if (two) { figYou.ph = figMe.ph + 2; animate(figYou, an, 7, dt); figure({-1.0f, 0, 0}, gSin(stT) * .1f, figMe, LOOK[look], dt); figure({1.0f, 0, gSin(stT * .9f) * .6f}, 0, figYou, LOOK[(look + 2) % NLOOK], dt); for (int i = 0; i < 9; i++) { const float z = 4 - fmodf(stT * 7 + i * 1.6f, 14.4f); r3::line({-2.2f, 0, z}, {2.2f, 0, z}, L3); } r3::line({-2.2f, 0, -11}, {-2.2f, 0, 5}, L5); r3::line({2.2f, 0, -11}, {2.2f, 0, 5}, L5); r3::line({0, 0, -11}, {0, 0, 5}, L3); }
  else { figure({0, 0, 0}, 0, figMe, LOOK[look], dt); for (int i = 0; i < 12; i++) { const float p = i * .5236f, q = p + .5236f; quadU({0, 0, 0}, {gSin(p) * .9f, 0, gCos(p) * .9f}, {gSin(q) * .9f, 0, gCos(q) * .9f}, {0, 0, 0}, L2, 1); quadU({gSin(p) * .9f, 0, gCos(p) * .9f}, {gSin(q) * .9f, 0, gCos(q) * .9f}, {gSin(q) * .9f, -.35f, gCos(q) * .9f}, {gSin(p) * .9f, -.35f, gCos(p) * .9f}, i & 1 ? L5 : L0, 2); } }
  r3::show();
}
static void strip2(const char* a, const char* b) { u8g2.setDrawColor(0); u8g2.drawBox(0, 43, 128, 21); u8g2.setDrawColor(1); u8g2.drawHLine(0, 43, 128); u8g2.setFont(UI_FONT); uiTextFit(10, 54, a, 70); u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(10, 62, b, 108); u8g2.drawTriangle(2, 55, 5, 51, 5, 59); u8g2.drawTriangle(125, 55, 122, 51, 122, 59); }
static void menuRun(float dt) {
  const bool pick = st == PICK, mine = !pick || host; const int N = pick ? NL : NL + 2; if (pick && !host && youOk && you.kind == 0 && you.lvl != sel) { sel = you.lvl; build(sel); respawn(coach); follow(coach, -1, 0, 5.4f); u8g2.startTransition(1, 200); }
  if (mine) { const int d = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT); if (d) { sel = (sel + d + N) % N; stT = 0; audioEvent(SND_NAV); u8g2.startTransition(d, 200); if (sel < NL) { build(sel); coach.cp = 0; respawn(coach); follow(coach, -1, 0, 5.4f); } figMe.chain = 0; } }
  char a[30], b[44]; const bool lock = !pick && sel < NL && sel >= s.open;
  if (sel < NL) { if (theme != sel) { build(sel); coach.cp = 0; respawn(coach); follow(coach, -1, 0, 5.4f); } demo(dt); strcpy(a, LV[sel].name); if (lock) snprintf(b, sizeof b, "after %s", LV[sel - 1].name); else if (s.best[sel]) { char c[12]; clock_(c, sizeof c, s.best[sel] / 100.0f); snprintf(b, sizeof b, "best %s, %d coins", c, s.coins[sel]); } else strcpy(b, LV[sel].note); }
  else if (sel == NL) { stage(s.look, dt, A_WIN, false); strcpy(a, "Wardrobe"); snprintf(b, sizeof b, "%s, %u coins", LOOK[s.look].name, (unsigned)s.purse); } else { stage(s.look, dt, A_RUN, true); strcpy(a, "Race a friend"); snprintf(b, sizeof b, "2 consoles, %d of %d won", s.wins, s.races); }
  if (pick) strcpy(b, host ? "A: race here!  B: leave" : "friend is choosing..."); strip2(a, b); if (sel < NL && !lock) for (int k = 0; k < 3; k++) star(92 + k * 12, 50, k < s.stars[sel], 1, .84f);
  if (lock) { u8g2.setDrawColor(0); u8g2.drawRBox(52, 12, 24, 22, 3); u8g2.setDrawColor(1); u8g2.drawRFrame(52, 12, 24, 22, 3); uiIcon(56, 15, ICON_LOCK); } if (sel < NL) { snprintf(b, sizeof b, "%d/%d", sel + 1, NL); label(126, 7, b, 2); } if (pick) { snprintf(b, sizeof b, "%d : %d", winsMe, winsYou); label(2, 7, b); } gFxDraw(dt); u8g2.sendBuffer();
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); if (pick) { leaveNet(); go(MENU); sel = 7; } else go(TITLE); u8g2.startTransition(-1); return; } if (!keyPressed(BTN_A) || !mine) return; keyConsume(BTN_A);
  if (lock) { audioEvent(SND_ERROR); uiToast("Still locked"); return; } audioEvent(SND_SELECT); if (pick) { round_++; if (!round_ || round_ > 250) round_ = 1; start(sel, -3.6f); } else if (sel < NL) start(sel, -2.2f); else if (sel == NL) { menuAt = s.look; go(LOOKS); } else { mpLobbyOpen(MPG_PARKOUR); go(LOBBY); }
}
static void looksRun(float dt) {
  const int d = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT); if (d) { menuAt = (menuAt + d + NLOOK) % NLOOK; lookPop = 0; figMe.chain = 0; audioEvent(SND_NAV); } const Look& l = LOOK[menuAt]; const bool have = s.looks >> menuAt & 1, champ = menuAt == NLOOK - 1; stage(menuAt, dt, have ? A_WIN : A_IDLE, false);
  strip2(l.name, champ && !have ? "3 stars on every level" : l.note); char b[20]; if (menuAt == s.look) strcpy(b, "wearing"); else if (have) strcpy(b, "A: wear"); else if (champ) strcpy(b, "locked"); else snprintf(b, sizeof b, "A: buy %d", l.price); u8g2.drawStr(118 - u8g2.getStrWidth(b), 54, b); snprintf(b, sizeof b, "%u coins", (unsigned)s.purse); label(126, 7, b, 2); u8g2.sendBuffer();
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); go(MENU); return; } if (!keyPressed(BTN_A)) return; if (have) { s.look = menuAt; audioEvent(SND_SELECT); } else if (champ || s.purse < l.price) { audioEvent(SND_ERROR); uiToast(champ ? "Collect all the stars" : "Not enough coins"); return; } else { s.purse -= l.price; s.looks |= 1 << menuAt; s.look = menuAt; audioEvent(SND_SUCCESS); uiToast("Looking good!", ICON_CHECK); } save();
}
static void leave() { leaveNet(); if (W) { r3::close(); free(W); W = nullptr; } st = TITLE; }
void run() {
  load(); const float dt = online ? min(uiDt(), .05f) : gDt(); stT += dt; sayT -= dt; tipT = max(0.0f, tipT - dt); lookPop += dt;
  if (st == TITLE) { const GAct a = gTitle("PARKOUR", "6 levels, 0 stairs", 0, titleBack); if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY) { keyConsumeAll(); if (!world()) return; sel = min((int)s.open - 1, NL - 1); go(MENU); build(sel); memset(&coach, 0, sizeof coach); respawn(coach); follow(coach, -1, 0, 5.4f); } return; }
  if (!W && !world()) { st = TITLE; return; }
  if (online && !netStep(dt)) return;
  if (gPaused()) { const GAct a = gPauseRun(); if (a == G_RESTART) { if (online) { respawn(me); follow(me, -1, SIDE_, 4.5f); } else start(lvl, -1.2f); } else if (a == G_EXIT) { leaveNet(); sel = lvl; go(MENU); build(sel); respawn(coach); } return; }
  if (st == MENU || st == PICK) menuRun(dt); else if (st == LOOKS) looksRun(dt); else if (st == PLAY) playRun(dt); else if (st == DONE) doneRun(dt);
  else if (st == LOBBY) { const MpLobbyResult r = mpLobbyRun("Parkour race", host); if (r == MP_CANCEL) go(MENU); else if (r == MP_READY) { online = true; youOk = false; memset(&you, 0, sizeof you); round_ = 0; winsMe = winsYou = 0; sel = 0; go(PICK); build(0); memset(&coach, 0, sizeof coach); respawn(coach); follow(coach, -1, 0, 5.4f); } }
}
} // namespace Parkour
void gameParkourReset() { Parkour::leave(); }
void gameParkourRun() { Parkour::run(); }
