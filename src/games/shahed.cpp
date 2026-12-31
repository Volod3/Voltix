// Voltix — SHAHED: тривимірна жартівлива аркада про шахеди
#ifdef BOARD_ULTRA
#pragma GCC optimize("O2")      // швидкість; на старій платі гра вантажиться в малу пам'ять, там важливіший розмір
#endif
// ──────────────────────────────────────────────────────────────────────────────
// Оборона: пікап у полі, кулемет, прожектор, а навколо — лелека, гуси, пес, бабуся з помідорами, трактор і дядько Василь на мопеді. Хвилі, боси, гараж.
// Політ: РЕБ перехопив дрон, і тепер його треба повернути на власну пускову. Дерева, дроти, гуси, кулі, млини, прожектори — усе проти.
// Удвох по радіо: один летить, другий обороняє, потім міняються; у кого більше очок, той і молодець. Поступ — /games/data/shahed.sav.
// Стрілки — цілитись або летіти, A — вогонь або газ, B — пауза. Нікого не поранено: лелека лише ображається, а на людей кулемет не стріляє.
#include "r3d.h"
#include "../system/mp.h"
#include "../system/expmod.h"

namespace Shahed {
#define CNT(a) (int)(sizeof a / sizeof a[0])
enum { L0 = 0, L1 = 24, L2 = 56, L3 = 120, L4 = 184, L5 = 255, HALF = 235, WHITE = 900 };      // чисті візерунки: 0, 2, 4, 8, 12 і 16 точок із 16; для моделей — лише чорне, HALF (8 точок у тіні) і WHITE: обриси дає рушій
static const int ND = 12, NB = 26, NF = 84, NO = 44, NS = 64, FR = ND - 1; static const float FAR_ = 95, VB = 105, EYE = 2.5f, ROAD = 15;      // FR — місце друга
enum Kind : uint8_t { STD, JET, DECOY, TYRES, DOLL, FLOWER };
struct Type { int16_t hp, pts; float sp, s; uint8_t scrap; };
static const Type TY[] = {{4, 100, 11, 1.6f, 8}, {3, 150, 18, 1.4f, 10}, {2, 30, 9, 1.6f, 3}, {11, 200, 8.5f, 1.8f, 15}, {46, 500, 6.5f, 3.3f, 20}, {150, 1500, 5.5f, 4.2f, 90}};
enum Life : uint8_t { OFF, FLYING, DROPPING, WRECK, TOWED };
struct Dr { V3 p, v; float hd, yaw, roll, pit, t, lit, hit, s, sp, wob, wide, gy, puff; int16_t hp, full; uint8_t k, st, gen, petals; };      // hd — курс, gy — бажана висота
struct Shot { V3 p, v; float t; bool on; };
enum Puff : uint8_t { SMOKE, FIRE, SPARK, CHIP, FEATHER, JUICE };
struct Bit { V3 p, v; float t, life, r; uint8_t k; };
enum Thing : uint8_t { TREE, PINE, PYLON, BALLOON, GEESE, MILL, LAMP, HAY, STAMP, ANTENNA, TAPE };
struct Ob { V3 p; float s, a, t; uint8_t k; bool on, hit; };
#if defined(GAMEOS_EMU)
#define DBG(...) do { if (getenv("SHAHED_LOG")) { fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#else
#define DBG(...) do {} while (0)
#endif
struct Mem { Dr d[ND]; Shot b[NB]; Bit f[NF]; Ob o[NO]; V3 star[NS]; };
static Mem* m = nullptr;

struct Save { uint8_t ver, up[5], from, sends; uint16_t wave, dist; uint32_t scrap, bestDef, bestFly, downed; };      // up — ствол, прожектор, радар, кава, бабуся; from — скільки босів збито
static Save s; static bool loaded = false; enum Up : uint8_t { BARREL, LIGHT, RADAR, COFFEE, GRANNY, NUP };
static void save() { gSave("shahed", &s, sizeof s); }
static void load() { if (loaded) return; loaded = true; if (gLoad("shahed", &s, sizeof s) && s.ver == 1) return; memset(&s, 0, sizeof s); s.ver = 1; }

enum St : uint8_t { TITLE, GARAGE, DEF, FLY, HOME, OVER, LOBBY, NET, RESULT } static st = TITLE; enum Mode : uint8_t { M_DEF, M_FLY, M_NET, MODES }; static uint8_t mode = 0;
static float T = 0, jolt = 0, prop = 0, flash = 0; static const char* say = nullptr; static float sayT = 0; static uint32_t score, best; static bool record, dusk, online = false, host = false, youOk = false;
#if defined(GAMEOS_EMU)
static bool bot = false;                                      // автопілот: перевіряти хвилі й дуель без рук
#endif
static UiList gl; static bool shift = false; static int fromK = 0; static float shownScrap = 0;      // гараж; shift — зміна триває
static uint32_t seed = 2463534242u; static uint32_t roll32() { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }      // random() повільний, а уламків багато
static float rnd(float a, float b) { return a + (b - a) * ((roll32() >> 8 & 0xFFFF) / 65536.0f); } static int dice(int n) { return (roll32() >> 8) % n; }
static V3 any(float k) { const float x = rnd(-k, k), y = rnd(-k, k); return {x, y, rnd(-k, k)}; }
static float ease(float dt, float k) { return min(1.0f, dt * k); } static float wrap(float a) { while (a > 3.1416f) a -= 6.2832f; while (a < -3.1416f) a += 6.2832f; return a; }
static void talk(const char* t, float sec = 2.8f) { say = t; sayT = sec; }
static void netHit(); static int up(int i);
static int key(uint8_t k) { return keyDown(k) ? 1 : 0; }

// ── Камера, промінь і небо ───────────────────────────────────────────────────
static V3 cam, cR, cU, cF; static float cZ = 75;               // камера і її осі
static void look(const V3& at, float yaw, float pitch, float roll, float zoom) { cam = at; cZ = zoom; r3::camera(at, yaw, pitch, roll, zoom); const M3 q = r3::rot(yaw, -pitch, roll); cR = {q.m[0], q.m[3], q.m[6]}; cU = {q.m[1], q.m[4], q.m[7]}; cF = {q.m[2], q.m[5], q.m[8]}; }
static bool beamOn = false, moonOn = false; static float bx, by, br, lx, ly, bax, bay, blen; static float halo[4][3]; static int haloN = 0; static V3 moon = {-.42f, .40f, .82f}, sunset = {.55f, .02f, .83f};
static void beam(float x0, float y0, float x1, float y1, float r) { lx = x0; ly = y0; bx = x1; by = y1; br = r; bax = x1 - x0; bay = y1 - y0; blen = max(1.0f, sqrtf(bax * bax + bay * bay)); bax /= blen; bay /= blen; beamOn = true; }
static uint8_t beamTone(float x, float y, uint8_t base) {      // клин світла від лампи до плями
  const float dx = x - bx, dy = y - by, q = dx * dx + dy * dy; if (q < br * br) { for (int i = 0; i < haloN; i++) { const float a = x - halo[i][0], b = y - halo[i][1]; if (a * a + b * b < halo[i][2]) return L0; } return L1; }
  const float w = (x - lx) * bax + (y - ly) * bay; if (w < 0 || w > blen) return base; const float side = fabsf((x - lx) * bay - (y - ly) * bax), h = br * w / blen + .5f; return side < h ? L1 : base;
}
static uint8_t skyTone(const V3& d) {
  if (d.y < 0) { if (!beamOn) return L0; const float x = 64 + dot(d, cR) * cZ - bx, y = 32 - dot(d, cU) * cZ - by; return x * x + y * y < br * br ? L1 : L0; }      // земля чорна, світиться лише пляма прожектора
  uint8_t t = L0; const float q = dot(d, d);
  if (dusk) {                                                 // велике смугасте сонце і тонкі смуги світла над обрієм; решта неба чорна — дрони видно
    const float c = dot(d, sunset); if (c > 0 && c * c > q * .957f) { const float e = d.y / c; return e < .15f && (e * 38 - floorf(e * 38)) < .55f - e * 3 ? L0 : L5; }
    if (d.y > 0) { const float e = d.y * d.y / q; t = e < .0006f ? L3 : e < .0024f ? L2 : e < .0060f ? L1 : L0; } }
  else if (moonOn) { const float c = dot(d, moon); if (c > 0 && c * c > q * .9945f) { const V3 n = {moon.x + .045f, moon.y + .03f, moon.z}; const float k = dot(d, n); return k * k > q * .9945f * dot(n, n) ? L0 : L5; } }
  return beamOn ? beamTone(64 + dot(d, cR) * cZ, 32 - dot(d, cU) * cZ, t) : t;
}
static void stars() { if (dusk) return; for (int i = 0; i < NS; i++) if ((int)(T * 1.5f + i * 7) % 23) r3::dot(cam + m->star[i] * 260, i % 9 ? 1 : 2, L5); }
static void rim(float cx, float cz, int kind) {                // чорний ліс на обрії: обриси дає рушій
  const int N = 72; V3 a0, a1; bool have = false; for (int i = 0; i <= N; i++) { const float a = i * 6.2832f / N, x = gSin(a), z = gCos(a); if (x * cF.x + z * cF.z < .45f) { have = false; continue; }
    const float h = kind ? 1.5f + 4 * r3::noise(i * .31f, 5) : 2.2f + 3.2f * r3::noise(i * .23f, 1) + (i & 1 ? 1.9f * r3::hash(i, 4) : 0); const V3 b0 = {cx + x * 88, 0, cz + z * 88}, b1 = {b0.x, h, b0.z}; if (have) r3::quad(a0, a1, b1, b0, 0, 1, false); a0 = b0; a1 = b1; have = true; }
}

// ── Частинки ─────────────────────────────────────────────────────────────────
static void mote(uint8_t k, const V3& p, const V3& v, float life, float r) { Bit* b = m->f; for (auto& q : m->f) { if (q.t >= q.life) { b = &q; break; } if (q.life - q.t < b->life - b->t) b = &q; } *b = {p, v, 0, life, r, k}; }
static void bitsRun(float dt) {
  for (auto& q : m->f) if (q.t < q.life) { q.t += dt; if (q.k == SMOKE) { q.v = q.v * (1 - ease(dt, 1.4f)); q.v.y += 1.6f * dt; } else if (q.k == FEATHER) { q.v = q.v * (1 - ease(dt, 2.5f)); q.v.y -= 2.4f * dt; q.p.x += gSin(q.t * 6 + q.r * 90) * dt * 1.6f; } else if (q.k != FIRE) q.v.y -= 15 * dt; q.p = q.p + q.v * dt; if (q.p.y < .08f) { q.p.y = .08f; q.v = {q.v.x * .5f, fabsf(q.v.y) * .35f, q.v.z * .5f}; } }
}
static void bitsDraw() {
  for (auto& q : m->f) if (q.t < q.life) { const float u = q.t / q.life; switch (q.k) {
    case SMOKE: r3::ball(q.p, q.r * (.45f + 1.1f * u), u < .25f ? L4 : u < .6f ? L3 : L2, 0); break; case FIRE: r3::ball(q.p, q.r * (1.1f - u) * (u < .15f ? .5f + u * 4 : 1), WHITE, 0); break; case SPARK: r3::line(q.p, q.p - q.v * .05f, L5); break; case JUICE: r3::ball(q.p, q.r * (1 - u * .5f), L5, 0); break;
    case CHIP: { const float a = q.t * 11 + q.r * 40, r = q.r; const V3 e = {gSin(a) * r, gCos(a) * r, gSin(a * .7f) * r}; r3::tri(q.p - e, q.p + e, q.p + V3{e.y, -e.x, r * .6f}, L5, 7, false); break; } case FEATHER: { const float a = gSin(q.t * 6 + q.r * 90); r3::line(q.p - V3{q.r, a * q.r, 0}, q.p + V3{q.r, a * q.r, 0}, L5); break; } } }
}
static void boom(const V3& p, float k) {
  for (int i = 0; i < 6; i++) mote(FIRE, p + any(.8f * k), any(3 * k), rnd(.25f, .5f), rnd(.9f, 1.8f) * k); for (int i = 0; i < 6; i++) mote(SMOKE, p + any(k), any(3.5f * k) + V3{0, 1.5f, 0}, rnd(.8f, 1.7f), rnd(.8f, 1.5f) * k);
  for (int i = 0; i < 11; i++) { V3 v = any(13); v.y = fabsf(v.y) + 2; mote(SPARK, p, v, rnd(.4f, .9f), .1f); } for (int i = 0; i < 8; i++) { V3 v = any(9); v.y = fabsf(v.y) * 1.3f; mote(CHIP, p, v, rnd(.9f, 1.8f), rnd(.18f, .4f) * k); }
  const float d = len(p - cam); jolt = max(jolt, min(1.0f, 14 * k / (d + 6))); audioTone(210, 25); audioTone(120, 45); audioTone(70, 70); ledFlash(255, 130, 0, 130);
}

// ── Моделі ───────────────────────────────────────────────────────────────────
struct Loc { V3 p; float c, n; Loc(const V3& at, float yaw) : p(at), c(gCos(yaw)), n(gSin(yaw)) {} V3 operator()(float x, float y, float z) const { return {p.x + x * c + z * n, p.y + y, p.z - x * n + z * c}; } };      // x — праворуч, z — уперед
static const int8_t DV[] = {0, 1, 24, -5, 0, 9, 5, 0, 9, 0, 6, 3, -26, 0, -13, 26, 0, -13, -23, 0, -5, 23, 0, -5, -5, 0, -16, 5, 0, -16, 0, 5, -15, 0, -4, 0, -26, 10, -17, 26, 10, -17, -25, -4, -14, 25, -4, -14};
static const Face3 DF[] = {{1, 6, 4, 2, 2}, {1, 4, 8, 2, 2}, {2, 5, 7, 2, 2}, {2, 9, 5, 2, 2}, {0, 1, 3, 2, 3}, {0, 3, 2, 2, 3}, {1, 8, 3, 2, 3}, {8, 10, 3, 2, 3}, {2, 3, 9, 2, 3}, {9, 3, 10, 2, 3}, {8, 9, 10, 0, 3},
  {0, 11, 1, 1, 5}, {0, 2, 11, 1, 5}, {1, 11, 8, 1, 5}, {2, 9, 11, 1, 5}, {8, 11, 9, 0, 5}, {4, 12, 6, 2, 4}, {4, 14, 6, 2, 4}, {5, 13, 7, 2, 4}, {5, 15, 7, 2, 4}};      // тон: 0 чорне, 1 напівтінь, 2 біле
static void body(const V3& p, const M3& r, float s, bool inv) {
  V3 q[16]; s *= .1f; for (int i = 0; i < 16; i++) q[i] = p + r * V3{DV[i * 3] * s, DV[i * 3 + 1] * s, DV[i * 3 + 2] * s}; for (const Face3& f : DF) r3::tri(q[f.a], q[f.b], q[f.c], inv ? (f.tone ? 0 : L5) : f.tone == 2 ? L5 : f.tone ? L3 : 0, f.id, false); static const uint8_t E[4][2] = {{1, 6}, {8, 4}, {2, 7}, {9, 5}}; for (auto& e : E) r3::line(q[e[0]], q[e[1]], L5);      // краї крил — щоб їх було видно й з ребра
 
}
static void shade(const V3& p, const M3& r, float s) {          // чорний двійник трохи позаду: силует не губиться на тлі дерев
  const float D = max(1.0f, len(p - cam)), o = 4.5f * s; const V3 q = p + (p - cam) * (o / D); s *= 1.18f * (D + o) / D; auto at = [&](float x, float y, float w) { return q + r * V3{x * s, y * s, w * s}; }; r3::quad(at(0, .2f, 2.5f), at(-2.8f, 0, -.4f), at(0, .1f, -2.1f), at(2.8f, 0, -.4f), 0, 0, false); for (int e = -1; e <= 1; e++) { const float c = e * 2.6f, w = e ? .5f : 2.9f, y = e ? 1.2f : .8f; r3::quad(at(c - w, -.55f, -1.5f), at(c - w, y, -1.6f), at(c + w, y, -1.6f), at(c + w, -.55f, -1.5f), 0, 0, false); }
}
static void eyes(const V3& p, const M3& r, float s, float open) {      // очі: добрі, трохи здивовані, у світлі мружаться
  for (int e = -1; e <= 1; e += 2) { r3::ball(p + r * V3{e * .30f * s, .52f * s, 1.05f * s}, .27f * s, WHITE, 6); if (open > .5f) r3::ball(p + r * V3{(e * .29f + gSin(T * 1.3f) * .05f) * s, .50f * s, 1.33f * s}, .095f * s, 0, 0); else r3::line(p + r * V3{(e * .3f - .2f) * s, .5f * s, 1.4f * s}, p + r * V3{(e * .3f + .2f) * s, .5f * s, 1.4f * s}, 0); }
}
static void propeller(const V3& p, const M3& r, float s, float y, float z, float R) {
  const V3 h = p + r * V3{0, y * s, z * s}; for (int k = 2; k >= 0; k--) { const float a = prop - k * .5f; const V3 e = r * V3{gCos(a) * R * s, gSin(a) * R * s, 0}; if (k) r3::line(h - e, h + e, k == 1 ? L3 : L2); else { const V3 w = r * V3{-gSin(a) * .07f * s, gCos(a) * .07f * s, 0}; r3::quad(h - e - w, h - e + w, h + e + w, h + e - w, L5, 7, false); } }
}
static void drone(const Dr& q, bool face) {
  const float D = len(q.p - cam); if (D > 46 && q.k != DOLL && q.k != FLOWER) { const M3 r = r3::rot(q.yaw, q.pit, q.roll); const float z = q.s * 1.15f; auto at = [&](float x, float y, float w) { return q.p + r * V3{x * z, y * z, w * z}; }; r3::quad(at(0, .1f, 2), at(-2.6f, 0, -1.3f), at(0, .5f, -1.5f), at(2.6f, 0, -1.3f), WHITE, 2, false); r3::limb(at(0, .1f, 2), at(0, .2f, -1.5f), .2f, .55f * z, WHITE, 2); return; }      // далеко досить силуету
  const M3 r = r3::rot(q.yaw, q.pit, q.roll); const float z = q.s; const int add = q.hit > 0 ? 255 : 0; auto at = [&](float x, float y, float w) { return q.p + r * V3{x * z, y * z, w * z}; };
  if (q.k == DOLL) {                                          // матрьошка з крилами
    r3::tri(at(0, 0, .8f), at(-2.6f, 0, -1), at(0, 0, -1), L5, 2, false); r3::tri(at(0, 0, .8f), at(2.6f, 0, -1), at(0, 0, -1), L5, 2, false); r3::ball(at(0, -.1f, 0), 1.05f * z, add ? 0 : WHITE, 3); r3::ball(at(0, .95f, .1f), .72f * z, add ? WHITE : 0, 4); r3::ball(at(0, 1.0f, .50f), .50f * z, WHITE, 5); for (int i = 0; i < 5; i++) { const float a = i * 1.257f + .3f; r3::ball(at(gCos(a) * .42f, -.05f + gSin(a) * .42f, 1.0f), .15f * z, 0, 0); }
    for (int e = -1; e <= 1; e += 2) r3::ball(at(e * .19f, 1.08f, .93f), .085f * z, 0, 0); r3::line(at(-.16f, .8f, .98f), at(.16f, .8f, .98f), 0); propeller(q.p, r, z, 0, -1.3f, 1); return; }
  if (q.k == DECOY) {                                         // картонна коробка на крилах, скотч і напис «крихке»
    r3::quad(at(-2.4f, .1f, .5f), at(2.4f, .1f, .5f), at(2.4f, .1f, -.6f), at(-2.4f, .1f, -.6f), L5, 2, false); const V3 A = at(-.6f, -.5f, 1.4f), B = at(.6f, -.5f, 1.4f), C = at(.6f, .7f, 1.4f), D = at(-.6f, .7f, 1.4f), E = at(-.6f, -.5f, -1.4f), F = at(.6f, -.5f, -1.4f), G = at(.6f, .7f, -1.4f), H = at(-.6f, .7f, -1.4f);
    r3::quad(A, B, C, D, add ? 0 : L5, 3, false); r3::quad(E, F, G, H, 0, 3, false); r3::quad(D, C, G, H, L5, 4, false); r3::quad(A, B, F, E, L3, 4, false); r3::quad(A, D, H, E, L3, 5, false); r3::quad(B, C, G, F, L3, 5, false); if (face) { r3::line(at(-.35f, .3f, 1.45f), at(-.15f, .3f, 1.45f), 0); r3::line(at(.15f, .3f, 1.45f), at(.35f, .3f, 1.45f), 0); r3::line(at(-.25f, -.15f, 1.45f), at(.25f, -.15f, 1.45f), 0); } propeller(q.p, r, z, .1f, -1.55f, .7f); return; }
  body(q.p, r, z, q.hit > 0);
  if (q.k == JET) { const float f = 1.2f + .5f * gSin(T * 60 + q.wob); r3::limb(at(0, .15f, -1.6f), at(0, .15f, -1.6f - f), .28f * z, .03f, WHITE, 0); } else propeller(q.p, r, z, .1f, -1.78f, .85f);
  if (q.k == TYRES) for (int e = -1; e <= 1; e += 2) for (int i = 0; i < 2; i++) { const V3 a = at(e * (.95f + i * .75f), .02f, -.35f - i * .45f), b = at(e * (.95f + i * .75f), .32f, -.35f - i * .45f); r3::limb(a, b, .42f * z, .42f * z, 0, 6); r3::ball(b, .15f * z, WHITE, 0); }      // шини «від дощу»
  if (q.k == FLOWER) {                                        // герань: пелюстки навколо обличчя, позаду горщик
    for (int i = 0; i < 8; i++) if (i < q.petals) { const float a = i * .7854f + T * .35f, c = gCos(a), n = gSin(a); const float R = 2.05f + .12f * gSin(T * 3 + i); r3::quad(at(c * .5f, .3f + n * .5f, 1.5f), at((c * R - n * .82f) * .78f, .3f + (n * R + c * .82f) * .78f, 1.7f), at(c * R, .3f + n * R, 1.6f), at((c * R + n * .82f) * .78f, .3f + (n * R - c * .82f) * .78f, 1.7f), 255, 6 + (i & 1), false); }
    r3::ball(at(0, .3f, 1.55f), .62f * z, add ? WHITE : 0, 4); for (int e = -1; e <= 1; e += 2) { r3::ball(at(e * .24f, .46f, 2.02f), .17f * z, WHITE, 5); r3::ball(at(e * .22f, .45f, 2.2f), .08f * z, 0, 0); } r3::line(at(-.24f, .12f, 2.2f), at(.0f, 0, 2.22f), L5); r3::line(at(0, 0, 2.22f), at(.24f, .12f, 2.2f), L5); r3::limb(at(0, -.35f, -.2f), at(0, -.6f, -.2f), .85f * z, .85f * z, WHITE, 5); r3::limb(at(0, -.6f, -.2f), at(0, -1.6f, -.2f), .72f * z, .46f * z, HALF, 6); return; }
  if (face) eyes(q.p, r, z, q.lit > .5f && !dusk ? 0 : 1);
}
static void wheel(const V3& c, float r) { r3::ball(c, r, 0, 7); r3::ball(c, r * .4f, L5, 0); }
static void pickup(const V3& p, float yaw, float ay, float ap, float rec) {      // пікап із кулеметом і прожектором
  const Loc q(p, yaw); for (int i = -1; i <= 1; i += 2) { wheel(q(i * .95f, .42f, 1.5f), .45f); wheel(q(i * .95f, .42f, -1.5f), .45f); } r3::box(q(0, .85f, 0), {.95f, .35f, 2.5f}, yaw, WHITE, 1); r3::box(q(0, 1.55f, .75f), {.85f, .42f, .8f}, yaw, WHITE, 1); r3::box(q(0, 1.6f, .75f), {.88f, .2f, .6f}, yaw, 0, 4);
  const V3 g = q(0, 2.1f, -1.2f), d = {gSin(ay) * gCos(ap), gSin(ap), gCos(ay) * gCos(ap)}; r3::limb(q(0, 1.2f, -1.2f), g, .12f, .1f, WHITE, 5); r3::limb(g - d * (.6f + rec * .3f), g + d * (1.9f - rec * .3f), .14f, .07f, WHITE, 6); const V3 l = q(.75f, 1.75f, -2); r3::limb(l - d * .3f, l + d * .25f, .2f, .42f, WHITE, 7);
  r3::ball(g + V3{-d.x * .9f, -.2f, -d.z * .9f}, .3f, HALF, 2); r3::ball(g + V3{-d.x * .9f, .3f, -d.z * .9f}, .24f, WHITE, 3);      // стрілець
}
static void carrier(const V3& p, float yaw, float squat, bool burnt) {      // пускова: кабіна, довга рама і напрямна
  const Loc q(p, yaw); const int k = burnt ? 0 : 1; if (!burnt) for (int i = 0; i < 4; i++) for (int e = -1; e <= 1; e += 2) wheel(q(e * 1.15f, .55f, i < 1 ? 3.6f : -.2f - i * 1.5f), .6f); r3::box(q(0, 1.2f - squat, 0), {1.15f, .25f, 5}, yaw, k * HALF, 1); r3::box(q(0, 2.3f - squat, 3.9f), {1.1f, .9f, 1}, yaw, k * WHITE, 1); r3::box(q(0, 2.6f - squat, 4.4f), {1.12f, .4f, .55f}, yaw, 0, 4);
  r3::limb(q(-.55f, 1.6f - squat, -4.6f), q(-.55f, 2.6f - squat, 2.4f), .13f, .13f, k * WHITE, 6); r3::limb(q(.55f, 1.6f - squat, -4.6f), q(.55f, 2.6f - squat, 2.4f), .13f, .13f, k * WHITE, 6); r3::limb(q(0, 1.4f - squat, 1.6f), q(0, 2.5f - squat, 1.6f), .16f, .16f, k * WHITE, 5);
}
static void tree(const V3& p, float h, bool pine, bool solid = false) {      // біле — перешкода, чорне з обрисом — краєвид
  const int a = solid ? WHITE : 0; r3::limb(p, p + V3{0, h * .45f, 0}, .035f * h, .02f * h, solid ? 0 : WHITE, 1); if (pine) { for (int i = 0; i < 3; i++) r3::limb(p + V3{0, h * (.2f + i * .24f), 0}, p + V3{0, h * (.55f + i * .24f), 0}, h * (.25f - i * .055f), .02f, a, 2 + i); return; }
  r3::ball(p + V3{0, h * .72f, 0}, h * .27f, a, 2); r3::ball(p + V3{-h * .18f, h * .56f, -.1f}, h * .19f, a, 3); r3::ball(p + V3{h * .17f, h * .58f, -.2f}, h * .2f, a, 4);
  if ((p.x - cam.x) * cF.x + (p.z - cam.z) * cF.z < 40) for (int i = 0; i < 9; i++) { const float b = r3::hash(i, 3) * 6.28f, r = h * .24f * sqrtf(r3::hash(i, 8)); const V3 c = p + cR * (gCos(b) * r) + V3{0, h * .66f + gSin(b) * r * .8f, 0} - cF * (h * .27f); r3::line(c, c + cR * (h * .04f) + V3{0, h * .025f, 0}, solid ? 0 : L5); }      // листя видно зблизька
}
static void mill(const V3& p, float yaw, float a, float k) {      // вітряк: конус, шапка, чотири крила
  const Loc q(p, yaw); r3::limb(p, q(0, 7 * k, 0), 2.1f * k, 1.2f * k, 0, 1); r3::limb(q(0, 7 * k, 0), q(0, 8.8f * k, 0), 1.6f * k, .1f, WHITE, 2); for (int i = 0; i < 4; i++) { const float b = a + i * 1.5708f, c = gCos(b), n = gSin(b); auto w = [&](float r, float o) { return q((c * r - n * o) * k, 7.2f * k + (n * r + c * o) * k, -1.8f * k); }; r3::line(w(0, 0), w(6, 0), L5); r3::quad(w(1.4f, 0), w(6, 0), w(6, 1.25f), w(1.4f, 1.0f), L5, 3 + (i & 1), false); } r3::ball(q(0, 7.2f * k, -1.9f * k), .4f * k, 0, 5);
}
static void pylon(const V3& p, float h) { const float w = h * .13f; for (int e = -1; e <= 1; e += 2) { r3::line(p + V3{e * w, 0, 0}, p + V3{e * .25f, h, 0}, L5); r3::line(p + V3{-h * .3f, h * .74f, 0}, p + V3{h * .3f, h * .74f, 0}, L5); r3::line(p + V3{-h * .2f, h * .9f, 0}, p + V3{h * .2f, h * .9f, 0}, L5); } for (int i = 0; i < 4; i++) { const float y0 = h * i * .22f, y1 = y0 + h * .22f, a = w * (1 - i * .22f) + .1f, b = w * (.78f - i * .22f) + .1f; r3::line(p + V3{i & 1 ? a : -a, y0, 0}, p + V3{i & 1 ? -b : b, y1, 0}, L4); } }
static void bird(const V3& p, float yaw, float flap, float z, bool stork) {
  const Loc q(p, yaw); const float f = gSin(flap); r3::limb(q(0, 0, -.55f * z), q(0, .08f * z, .5f * z), .16f * z, .2f * z, WHITE, 1); r3::line(q(0, .1f * z, .5f * z), q(0, .3f * z, 1.25f * z), L5); r3::ball(q(0, .32f * z, 1.3f * z), .13f * z, WHITE, 2);
  for (int e = -1; e <= 1; e += 2) { const V3 a = q(e * .1f * z, .1f * z, .35f * z), b = q(e * .1f * z, .1f * z, -.35f * z), c = q(e * 1.0f * z, (.1f + f * .45f) * z, .1f * z), d = q(e * 1.0f * z, (.1f + f * .45f) * z, -.45f * z), t = q(e * 1.9f * z, (.1f + f * 1.0f) * z, -.45f * z); r3::quad(a, c, d, b, L5, 3, false); r3::tri(c, t, d, stork ? 0 : L5, 4, false); }
  if (stork) { r3::line(q(0, .3f * z, 1.35f * z), q(0, .2f * z, 2.1f * z), L5); for (int e = -1; e <= 1; e += 2) r3::line(q(e * .1f * z, 0, -.5f * z), q(e * .1f * z, -.1f * z, -1.5f * z), L5); r3::line(q(0, .2f * z, 2.0f * z), q(0, -.3f * z, 2.0f * z), L5); r3::ball(q(0, -.6f * z, 2.0f * z), .36f * z, WHITE, 5); }      // несе вузлик
}
static void hay(const V3& p, float z) { r3::limb(p, p + V3{0, 1.1f * z, 0}, 1.5f * z, 1.25f * z, HALF, 1); r3::limb(p + V3{0, 1.1f * z, 0}, p + V3{0, 2.4f * z, 0}, 1.25f * z, .1f, WHITE, 2); }
static void granny(const V3& p, float yaw, float arm, bool jar) {
  const Loc q(p, yaw); r3::limb(p, q(0, 1.0f, 0), .62f, .34f, 0, 1); for (int i = 0; i < 5; i++) r3::ball(q(-.3f + (i * 7 % 5) * .15f, .2f + i * .15f, .5f - i * .04f), .05f, WHITE, 0); r3::limb(q(0, .95f, 0), q(0, 1.55f, 0), .36f, .26f, WHITE, 2); r3::ball(q(0, 1.86f, 0), .33f, 0, 3); r3::ball(q(0, 1.83f, .16f), .23f, WHITE, 4); for (int e = -1; e <= 1; e += 2) r3::ball(q(e * .08f, 1.87f, .4f), .035f, 0, 0);      // спідниця в горошок, хустка, обличчя
  const V3 a = q(.32f, 1.45f, 0), h = q(.45f, 1.45f + .75f * gSin(arm), .75f * gCos(arm)); r3::limb(a, h, .1f, .08f, WHITE, 5); r3::limb(q(-.3f, 1.4f, 0), q(-.45f, 1.0f, .35f), .1f, .08f, WHITE, 5); if (jar) { r3::limb(h, h + V3{0, .42f, 0}, .19f, .19f, HALF, 6); r3::limb(h + V3{0, .42f, 0}, h + V3{0, .54f, 0}, .2f, .2f, WHITE, 7); }
}
static void moped(const V3& p, float yaw) {                    // дядько Василь: шолом, вуса за вітром, фара
  const Loc q(p, yaw); wheel(q(0, .38f, .85f), .4f); wheel(q(0, .38f, -.8f), .4f); r3::limb(q(0, .55f, -.9f), q(0, .6f, .5f), .22f, .16f, WHITE, 1); r3::limb(q(0, .5f, .7f), q(0, 1.25f, .45f), .07f, .07f, WHITE, 2); r3::limb(q(0, .75f, -.35f), q(0, 1.5f, -.2f), .27f, .3f, 0, 3); r3::ball(q(0, 1.82f, -.12f), .3f, WHITE, 4); r3::ball(q(0, 1.78f, .1f), .2f, 0, 0); r3::limb(q(0, 1.4f, -.1f), q(0, 1.2f, .45f), .1f, .07f, 0, 3); r3::box(q(0, .95f, -1.05f), {.3f, .25f, .25f}, yaw, WHITE, 5); r3::ball(q(0, 1.05f, .75f), .15f, WHITE, 0);
}
static void tractor(const V3& p, float yaw, float z) {
  const Loc q(p, yaw); for (int e = -1; e <= 1; e += 2) { wheel(q(e * .85f * z, .85f * z, -.7f * z), .85f * z); wheel(q(e * .7f * z, .45f * z, 1.35f * z), .45f * z); } r3::box(q(0, 1.15f * z, .85f * z), {.45f * z, .42f * z, 1.0f * z}, yaw, WHITE, 1); r3::box(q(0, 1.8f * z, -.65f * z), {.65f * z, .85f * z, .65f * z}, yaw, WHITE, 1); r3::box(q(0, 2.05f * z, -.65f * z), {.68f * z, .36f * z, .45f * z}, yaw, 0, 4); r3::box(q(0, 2.05f * z, -.65f * z), {.45f * z, .36f * z, .68f * z}, yaw, 0, 4); r3::limb(q(.2f * z, 1.5f * z, 1.2f * z), q(.2f * z, 2.4f * z, 1.2f * z), .08f * z, .08f * z, WHITE, 5); r3::ball(q(0, 1.2f * z, 1.9f * z), .16f * z, WHITE, 0);
}

// ── Поле, де стоїть пікап ────────────────────────────────────────────────────
struct Side { V3 p, v; float t, hd; bool on, done; }; static Side stork, geese, vasyl; static struct { V3 p; float t, dir; int8_t w; bool hook, on; } tow; static struct { V3 p, a; float t; int8_t w; bool on; } jar; static float armT = 9, jarN;
static const V3 GRAN = {7.5f, 0, 10.5f};
static void lane(float z, float x0, float x1) {              // дорога впоперек: два узбіччя і риски посередині (лінії чистіші за малюнок на землі — і швидші)
  for (int e = -1; e <= 1; e += 2) r3::line({x0, 0, z + e * 1.7f}, {x1, 0, z + e * 1.7f}, L5); for (float x = x0; x < x1; x += 5) r3::line({x, 0, z}, {x + 2.4f, 0, z}, L5);
}
static void grass(float gx, float gz, float R, float road) {  // кущики трави навколо камери: завжди на тих самих місцях
  const int c = 5, n = (int)(R / c), x0 = (int)floorf(gx / c), z0 = (int)floorf(gz / c); for (int i = x0 - n; i <= x0 + n; i++) for (int j = z0 - n; j <= z0 + n; j++) { const float h = r3::hash(i, j); if (h < .35f) continue; const V3 p = {(i + r3::hash(i, j + 99)) * c, 0, (j + h) * c}; const float d = (p.x - cam.x) * cF.x + (p.z - cam.z) * cF.z; if (d < 3 || d > R || (road > 0 && fabsf(p.z - road) < 2.6f)) continue; const float w = gSin(T * 1.6f + p.x) * .08f, q = .35f + h * .35f; r3::line(p, p + V3{w, q, 0}, L5); if (d < R * .6f) { r3::line(p, p + V3{w - .22f, q * .7f, 0}, L5); r3::line(p, p + V3{w + .22f, q * .7f, 0}, L5); } }
}
static void field() {                                         // усе, що стоїть у полі
  grass(cam.x, cam.z, 30, ROAD); lane(ROAD, -70, 70);
  mill({-24, 0, 58}, .35f, T * .7f, 1.25f); hay({17, 0, 30}, 1.2f); hay({21, 0, 33}, 1); hay({-15, 0, 33}, 1.1f); hay({-52, 0, 14}, 1.4f); hay({49, 0, -6}, 1.4f); tree({34, 0, 44}, 10, false); tree({41, 0, 40}, 8, false); tree({-58, 0, 30}, 11, false); tree({62, 0, 12}, 10, true); tree({57, 0, 18}, 8, true);
  pylon({27, 0, 76}, 15); pylon({64, 0, 58}, 15); for (int e = -1; e <= 1; e += 2) r3::line({27 + e * 4.f, 11, 76}, {64 + e * 4.f, 11, 58}, L3);
  for (int i = 0; i < 6; i++) { const V3 p = {GRAN.x - 1.4f + i * .75f, 0, GRAN.z - 1.0f}; r3::limb(p, p + V3{0, .95f, 0}, .13f, .1f, WHITE, 1); } r3::line({GRAN.x - 1.6f, .6f, GRAN.z - 1}, {GRAN.x + 2.6f, .6f, GRAN.z - 1}, L5); r3::box({GRAN.x + 1.6f, .55f, GRAN.z}, {.7f, .5f, .4f}, 0, HALF, 4); for (int i = 0; i < 3; i++) r3::limb({GRAN.x + 1.15f + i * .42f, 1.05f, GRAN.z}, {GRAN.x + 1.15f + i * .42f, 1.4f, GRAN.z}, .15f, .15f, WHITE, 2);
  for (int i = 0; i < 7; i++) { const float x = -11.f - i * 1.0f - (i & 1) * .4f, z = 8.5f + (i % 3) * 1.3f, h = 1.7f + .5f * r3::hash(i, 9), w = gSin(T * 1.4f + i) * .1f; r3::line({x, 0, z}, {x + w, h, z}, L4); r3::ball({x + w, h, z}, .42f, WHITE, 2); r3::ball({x + w, h, z - .25f}, .2f, 0, 0); }      // соняхи
}
static void actors() {                                        // усе, що рухається
  const float A = armT < .8f ? -.6f + 2.6f * min(1.0f, armT * 4) : .5f + .2f * gSin(T * 2); granny(GRAN, 3.3f, A, armT > 1.6f); if (jar.on) { r3::limb(jar.p - V3{gSin(T * 14) * .25f, gCos(T * 14) * .25f, 0}, jar.p + V3{gSin(T * 14) * .25f, gCos(T * 14) * .25f, 0}, .24f, .24f, WHITE, 6); }
  if (vasyl.on) moped(vasyl.p, vasyl.hd); if (tow.on) { tractor(tow.p, tow.dir > 0 ? 1.5708f : -1.5708f, 1.35f); if (tow.hook && tow.w >= 0) r3::line(tow.p + V3{-tow.dir * 1.2f, 1, 0}, m->d[tow.w].p + V3{0, .4f, 0}, L5); }
  if (stork.on) bird(stork.p, stork.hd, T * 7, 1.5f, true); if (geese.on) for (int i = 0; i < 5; i++) { const int k = (i + 1) / 2, e = i & 1 ? 1 : -1; const Loc q(geese.p, geese.hd); bird(q(e * k * 2.3f, 0, -k * 1.9f), geese.hd, T * 11 + i * .7f, 1.15f, false); }
}
static void sideRun(float dt) {
  if (stork.on) { stork.p = stork.p + stork.v * dt; stork.p.y += gSin(T * 1.7f) * dt; if ((stork.t -= dt) < 0) stork.on = false; } if (geese.on) { geese.p = geese.p + geese.v * dt; if ((geese.t -= dt) < 0) geese.on = false; if (fmodf(geese.t, .5f) < dt && geese.t > 1.4f) { audioTone(640, 25, 150); audioTone(480, 35, 150); } }
  if (vasyl.on) { vasyl.p = vasyl.p + vasyl.v * dt; vasyl.p.y = fabsf(gSin(T * 13)) * .07f; if ((vasyl.t -= dt) < 0) vasyl.on = false; if (fmodf(T, .22f) < dt) mote(SMOKE, vasyl.p + V3{vasyl.v.x > 0 ? -1.3f : 1.3f, .5f, 0}, {0, .5f, 0}, .7f, .35f); } armT += dt;
}

// ── Оборона: дрони, кулі, хвилі ──────────────────────────────────────────────
static float aYaw, aPit, vYaw, vPit, hold, cYaw, cPit, heat, rec, fireT, combo, waveT, grpT, cardT, engT, clearT, dogA; static int wave, lives, chain, toGo, grpN, bossLeft; static bool hot, bossWave, warned, near_; static float grpA; static V3 np_, nv_; static float age_; static int myPts;      // друг у небі: останнє місце, швидкість і вік даних
static uint8_t grpK, barrelN; static float beltN; static bool fireNow; static char card[24], card2[34];
static int up(int i) { return online ? 1 : s.up[i]; }                 // удвох — рівні умови
static float coneOf() { return .15f + .045f * up(LIGHT); }
static V3 aim() { return {gSin(aYaw) * gCos(aPit), gSin(aPit), gCos(aYaw) * gCos(aPit)}; }
static Dr* launch(int k, float a, float dist, float h, float off, float gy) {
  for (int i = 0; i < ND - 1; i++) { Dr& q = m->d[i]; if (q.st) continue; memset(&q, 0, sizeof q); const Type& y = TY[k]; q.k = k; q.st = FLYING; q.p = {gSin(a) * dist, h, gCos(a) * dist}; const float tx = gCos(a) * off, tz = -gSin(a) * off; q.hd = atan2f(tx - q.p.x, tz - q.p.z); q.yaw = q.hd; q.s = y.s; const float hard = 1 + min(1.0f, (wave - 1) * .035f); q.sp = y.sp * hard * rnd(.92f, 1.1f); q.hp = q.full = (int)(y.hp * (k >= DOLL ? 1 + wave * .06f : 1 + wave * .025f)); q.wob = rnd(0, 6); q.wide = k == JET ? 1 : k >= DOLL ? 2.5f : rnd(1, 3.2f); q.gy = gy; q.petals = 8; q.lit = 0; return &q; } return nullptr;
}
static bool leadOf(const Dr& q, V3& o) { o = q.p; for (int i = 0; i < 2; i++) o = q.p + q.v * (len(o - cam) / VB); return len(q.p - cam) < 32 + 24 * up(RADAR); }
struct Pop { int8_t x, y; float t; char s[8]; }; static Pop pops[3];      // очки біля цілі: на чорному, щоб читались і в промені
static void pop(int n, const V3& p) {
  float x, y, z; if (!r3::project(p, x, y, z) || x < 0 || x > 127 || y < 8 || y > 60) return; Pop* q = pops; for (auto& o : pops) if (o.t < q->t) q = &o; q->t = 0; int px = constrain((int)x + 8, 2, 104), py = constrain((int)y - 5, 26, 50);
  for (int i = 0; i < 3; i++) for (auto& o : pops) if (o.t > 0 && abs(o.x - px) < 24 && abs(o.y - py) < 8) py = o.y + 8 > 54 ? 26 : o.y + 8; q->x = px; q->y = py; q->t = .8f; snprintf(q->s, sizeof q->s, "%+d", n);
}
static void addScore(int n, const V3& p) { if (n < 0 && score < (uint32_t)-n) score = 0; else score += n; pop(n, p); }
static void down(Dr& q, bool byJar) {                          // збито
  if (online) { myPts++; pop(1, q.p); q.st = DROPPING; q.t = 0; q.v = q.v * .85f; q.v.y = 2.5f; q.wob = 1; q.hit = 0; boom(q.p, .8f); return; }
  const Type& y = TY[q.k]; chain = min(chain + 1, 5); combo = 5; s.downed++; addScore(y.pts / (q.gen ? q.gen * 2 : 1) * chain, q.p); s.scrap += y.scrap >> q.gen; jarN += 11 + 7 * up(GRANNY);
  if (q.k == DOLL) { bossLeft--; for (int i = 0; i < 12; i++) mote(CHIP, q.p, any(11), rnd(.6f, 1.4f), .5f); boom(q.p, .8f + q.s * .2f); const Dr o = q; q.st = OFF; if (o.gen < 2) for (int e = -1; e <= 1; e += 2) if (Dr* c = launch(DOLL, 0, 50, 10, 0, o.gy + e * 1.5f)) { const V3 l = {gCos(o.hd), 0, -gSin(o.hd)}; c->p = o.p + l * (e * 3.5f); c->hd = c->yaw = o.hd; c->gen = o.gen + 1; c->s = o.s * .66f; c->sp = o.sp * 1.12f; c->hp = c->full = max(4, (int)(o.full * .42f)); c->wob = o.wob + e; c->lit = 1; } if (o.gen == 0) talk("There is another one inside!"); else if (!bossLeft) talk("And the last one is empty"); return; }
  if (q.k == FLOWER) { bossLeft = 0; for (int i = 0; i < 4; i++) boom(q.p + any(5), 1.5f); talk("The geranium has wilted", 4); }
  q.st = DROPPING; q.t = 0; q.v = q.v * .85f; q.v.y = 2.5f; q.wob = dice(2) ? 1 : -1; q.hit = 0; boom(q.p, q.s * .5f); if (byJar) for (int i = 0; i < 16; i++) mote(JUICE, q.p, any(8), rnd(.6f, 1.3f), rnd(.2f, .5f));
  if (q.k == DECOY && !byJar) talk("It was a cardboard one"); else if (q.k == TYRES) talk("Winter tyres. In summer!"); else if (chain == 3) talk("Three in a row!"); else if (chain == 5) { talk("The geese applaud"); audioTone(784, 40); audioTone(1047, 60); }
}
static void hurt(Dr& q, float n) {
  if (q.st != FLYING) return; q.hit = .07f; q.lit = 1.6f; q.hp -= (int)n; if (q.k == FLOWER) { const int c = constrain((int)ceilf((q.hp - q.full * .3f) / (q.full * .7f) * 8), 0, 8); while (q.petals > c) { q.petals--; for (int i = 0; i < 3; i++) mote(FEATHER, q.p + any(4), any(5), 2.4f, .9f); talk(q.petals ? q.petals & 1 ? "It loves me..." : "It loves me not..." : "All petals gone: finish it!"); audioTone(900 - q.petals * 40, 50); } } if (q.hp <= 0) down(q, false);
}
static void gone(Dr& q) {                                      // пролетів над нами
  if (online) { q.st = OFF; return; }
  const bool boss = q.k == FLOWER || (q.k == DOLL && !q.gen); if (q.k == DECOY) { q.st = OFF; talk("Only cardboard flew by"); return; } chain = 0; if (boss) { q.p = {-q.p.x + rnd(-30, 30), 20, FAR_}; q.hd = atan2f(-q.p.x, -q.p.z); } else { q.st = OFF; if (q.k == DOLL) bossLeft -= q.gen == 1 ? 3 : 1; } lives -= boss ? 2 : 1;      // бос розвернеться і прилетить ще раз; мала матрьошка забирає з собою і своїх
  if (lives < 0) lives = 0;
  static const char* const J[] = {"It got past us!", "Missed. The coffee is cold", "It waved. How rude", "The next crew gets it"}; talk(J[dice(4)]); jolt = 1; audioTone(330, 60); audioTone(220, 80); audioTone(150, 140); ledFlash(255, 0, 0, 300); vibroGame(80);
}
static void dronesRun(float dt) {
  const V3 A = aim(); const float c = coneOf(); near_ = false; for (int i = 0; i < ND; i++) { Dr& q = m->d[i]; if (!q.st) continue; q.t += dt; q.hit = max(0.0f, q.hit - dt);
    if (q.st == FLYING) {
      const V3 dir = {gSin(q.hd), 0, gCos(q.hd)}, side = {dir.z, 0, -dir.x}, o = q.p; if (i != FR) { const float w = q.t * 1.5f + q.wob; q.p = q.p + dir * (q.sp * dt) + side * (gCos(w) * q.wide * 1.5f * dt); const float d = sqrtf(q.p.x * q.p.x + q.p.z * q.p.z); q.p.y += ((q.gy - q.p.y) * constrain(1.2f - d / 70, .08f, 1.0f) + gSin(w * 1.4f) * 1.1f) * dt; q.v = (q.p - o) * (1 / max(dt, .001f)); q.roll = gSin(w) * q.wide * .13f; q.pit = -q.v.y * .02f; q.yaw = q.hd + gCos(w) * .07f * q.wide; if (q.p.x * dir.x + q.p.z * dir.z > 13) { gone(q); continue; } }
      else { q.v = nv_; q.p = mix(q.p + nv_ * dt, np_ + nv_ * min(age_, .3f), ease(dt, 12)); }
      const V3 e = q.p - cam; const float l = len(e), k = dot(e, A), off = sqrtf(max(0.0f, l * l - k * k)); if (dusk || (k > 0 && off < k * c + q.s * .8f)) q.lit = min(1.6f, q.lit + dt * 7); else q.lit = max(0.0f, q.lit - dt * 1.3f); if (q.hp < q.full * .5f && (q.puff -= dt) < 0) { q.puff = .16f; mote(SMOKE, q.p - dir * q.s, {0, .5f, 0}, .8f, .6f); }
      V3 f; if (q.lit > .3f && leadOf(q, f)) { f = f - cam; if (dot(f, A) > len(f) * .99f) near_ = true; }
    } else if (q.st == DROPPING) { q.v.y -= 13 * dt; q.p = q.p + q.v * dt; q.roll += q.wob * 5 * dt; q.pit += (1.1f - q.pit) * ease(dt, 1.2f); q.yaw += q.wob * 2 * dt; if ((q.puff -= dt) < 0) { q.puff = .05f; mote(SMOKE, q.p, any(.8f), 1.1f, .8f); if (dice(2)) mote(FIRE, q.p, any(1), .3f, .7f); }
      if (q.p.y < .5f) { q.p.y = .35f; boom(q.p, .7f + q.s * .25f); q.st = WRECK; q.t = 0; q.roll = q.wob * .35f; q.pit = .5f; if (i == FR) q.st = OFF; const float d = sqrtf(q.p.x * q.p.x + q.p.z * q.p.z); if (d > 70 || d < 15) q.st = OFF; } }
    else if (q.st == WRECK) { if ((q.puff -= dt) < 0) { q.puff = .35f; mote(SMOKE, q.p + V3{0, .5f, 0}, {.4f, 1.4f, 0}, 1.6f, .7f); } if (q.t > 25 && tow.w != i) q.st = OFF; }
  }
}
static void towRun(float dt) {                                 // трактор забирає збите
  if (!tow.on) { for (int i = 0; i < ND - 1; i++) if (m->d[i].st == WRECK && m->d[i].t > .8f) { tow.on = true; tow.w = i; tow.hook = false; tow.dir = m->d[i].p.x > 0 ? -1 : 1; tow.p = {-tow.dir * 62, 0, m->d[i].p.z + .01f}; break; } return; }
  Dr& w = m->d[tow.w]; tow.p.x += tow.dir * (tow.hook ? 9 : 16) * dt; tow.p.y = fabsf(gSin(T * 9)) * .06f; if (fmodf(T, .15f) < dt) mote(SMOKE, tow.p + V3{tow.dir * 1.6f, 3.3f, 0}, {-tow.dir * 1.f, 1.5f, 0}, .7f, .4f);
  if (!tow.hook) { if (w.st != WRECK) { if (fabsf(tow.p.x) > 70) tow.on = false; } else if ((tow.p.x - w.p.x) * tow.dir > 5) { tow.hook = true; w.st = TOWED; static const char* const J[] = {"Tractor: finders keepers!", "Tractor: a new fence!", "Tractor: fits my shed", "Tractor: nobody saw this"}; if (dice(2)) talk(J[dice(4)]); } }
  else { w.p.x = tow.p.x - tow.dir * 5; w.yaw = tow.dir > 0 ? 1.57f : -1.57f; w.roll = .12f; w.pit = -.1f; w.p.y = .5f; if (fabsf(tow.p.x) > 68) { w.st = OFF; tow.on = false; if (!online) s.scrap += 5; audioTone(1200, 20, 120); audioTone(1600, 30, 120); } }
}
static void shotsRun(float dt, bool mine) {
  for (auto& b : m->b) if (b.on) {
    const V3 o = b.p; b.p = b.p + b.v * dt; if ((b.t += dt) > 1.05f || b.p.y < 0) { if (b.p.y < 0) mote(SMOKE, {b.p.x, .2f, b.p.z}, {0, 1, 0}, .4f, .4f); b.on = false; continue; } if (!mine) continue;
    const V3 e = b.p - o; const float ee = max(.001f, dot(e, e)); auto hit = [&](const V3& c, float r) { const float k = constrain(dot(c - o, e) / ee, 0.0f, 1.0f); const V3 q = o + e * k - c; return dot(q, q) < r * r; };
    if (stork.on && !stork.done && hit(stork.p, 1.7f)) { b.on = false; stork.done = true; for (int i = 0; i < 9; i++) mote(FEATHER, stork.p, any(3), 2, .3f); stork.v = stork.v * 1.6f; addScore(-200, stork.p); chain = 0; talk("Stork: I WILL complain!", 3.5f); audioTone(900, 40); audioTone(500, 60); audioTone(300, 90); continue; }
    for (int i = 0; i < ND; i++) { Dr& q = m->d[i]; if (q.st == FLYING && hit(q.p, q.s * (q.k >= DOLL ? 1.25f : 1.45f) + .35f)) { b.on = false; for (int k = 0; k < 3; k++) mote(SPARK, b.p, any(8), .25f, .1f); audioTone(1500, 6, 140); if (i == FR) { netHit();  q.hit = .07f; q.lit = 1.6f; } else hurt(q, 1 + .3f * up(BARREL) + (dice(10) < 3 * up(BARREL) ? 1 : 0)); break; } }
  }
}
static bool fire(const V3& from, float yaw, float pit) { for (auto& b : m->b) if (!b.on) { const V3 d = {gSin(yaw) * gCos(pit), gSin(pit), gCos(yaw) * gCos(pit)}; b.on = true; b.t = 0; b.p = from + d * 1.8f; b.v = d * VB; return true; } return false; }
#if defined(GAMEOS_EMU)
// стрілець для перевірок: тисне ті самі стрілки, що й людина, і трохи запізнюється
static void robot(int& ix, int& iy, bool& go) {
  static int kx = 0, ky = 0; static float wait = 0; const Dr* b = nullptr; float bd = 1e9f; for (auto& q : m->d) if (q.st == FLYING) { const float d = len(q.p - cam) + 40 * fabsf(wrap(atan2f(q.p.x, q.p.z) - aYaw)); if (d < bd) { bd = d; b = &q; } } ix = iy = 0; go = false; if (!b) return; V3 o; leadOf(*b, o); o = o - cam;
  const float ex = wrap(atan2f(o.x, o.z) - aYaw - vYaw * .1f), ey = atan2f(o.y, sqrtf(o.x * o.x + o.z * o.z)) - aPit - vPit * .1f, d = max(.02f, 1.2f / len(o)); if (T > wait) { wait = T + .1f; kx = ex > d ? 1 : ex < -d ? -1 : 0; ky = ey > d ? 1 : ey < -d ? -1 : 0; } ix = kx; iy = ky; go = fabsf(ex) < 3 * d + .02f && fabsf(ey) < 3 * d + .02f && len(o) < 75 && heat < .9f;
}
#endif
static void gunRun(float dt) {                                 // приціл, вогонь, перегрів
  int ix = key(BTN_RIGHT) - key(BTN_LEFT), iy = key(BTN_UP) - key(BTN_DOWN); bool go = keyDown(BTN_A);
#if defined(GAMEOS_EMU)
  if (bot) robot(ix, iy, go);
#endif
  hold = ix || iy ? min(1.0f, hold + dt * 2.4f) : 0; const float top = 1.25f * (1 + .17f * up(COFFEE)) * (.26f + .74f * hold) * (near_ ? .6f : 1);      // спершу поволі — для точності; біля цілі теж
  vYaw += (ix * top - vYaw) * ease(dt, 13); vPit += (iy * top * .8f - vPit) * ease(dt, 13); aYaw = constrain(aYaw + vYaw * dt, -1.9f, 1.9f); aPit = constrain(aPit + vPit * dt, -.06f, 1.15f); cYaw += (aYaw - cYaw) * ease(dt, 12); cPit += (aPit - cPit) * ease(dt, 12);
  rec = max(0.0f, rec - dt * 9); flash = max(0.0f, flash - dt); heat = max(0.0f, heat - dt * (hot ? .55f : .3f)); if (hot && heat < .15f) hot = false; fireNow = false; if ((fireT -= dt) > 0 || !go || hot) return;
  if (vasyl.on) { const V3 e = vasyl.p + V3{0, 1, 0} - cam; if (dot(e, aim()) > len(e) * .985f) { if (keyPressed(BTN_A) || !vasyl.done) { talk("STOP! It is uncle Vasyl!"); if (!vasyl.done) { vasyl.done = true; addScore(-50, vasyl.p); audioEvent(SND_ERROR); } } fireT = .3f; return; } }
  { const V3 e = GRAN + V3{0, 1, 0} - cam; if (dot(e, aim()) > len(e) * .985f) { talk("Granny: watch your aim!"); fireT = .5f; return; } }
  fireT = .145f - .016f * up(BARREL); heat += .050f - .005f * up(BARREL); rec = 1; flash = .06f; fireNow = true; barrelN = up(BARREL) > 2 ? barrelN ^ 1 : 0; beltN += .5f; if (beltN > 8) beltN = 0; fire(cam + cR * (barrelN ? .05f : .20f) + cU * -.48f, aYaw, aPit); gSpark(84, 60, rnd(20, 45), rnd(-50, -25), .6f, 160); aPit += .0035f; aYaw += rnd(-.003f, .003f); buzTone(dice(2) ? 330 : 290, 9); if (heat >= 1) { heat = 1; hot = true; talk("Too hot! Pour some coffee"); audioTone(1900, 30); audioTone(1500, 60); }
}
static void grannyRun(float dt) {
  if (jar.on) { Dr& q = m->d[jar.w]; jar.t += dt * 1.15f; const float k = min(1.0f, jar.t); jar.p = mix(jar.a, q.p, k); jar.p.y += 5 * 4 * k * (1 - k) * .5f; if (q.st != FLYING) jar.on = false; else if (k >= 1) { jar.on = false; audioTone(1300, 20); audioTone(700, 30); if (q.k >= DOLL) { for (int i = 0; i < 16; i++) mote(JUICE, q.p, any(9), 1.1f, .5f); hurt(q, 14 + 6 * up(GRANNY)); } else down(q, true); } return; }
  if (jarN < 100 || armT < 2) return; int b = -1; float bd = 62; for (int i = 0; i < ND - 1; i++) if (m->d[i].st == FLYING && m->d[i].k != DECOY) { const float d = len(m->d[i].p - GRAN); if (d < bd) { bd = d; b = i; } } if (b < 0) return;
  jarN = 0; jar.on = true; jar.w = b; jar.t = 0; jar.a = GRAN + V3{.4f, 2.3f, 0}; armT = 0; static const char* const J[] = {"Granny: for my onions!", "Granny: pickled, 2019!", "Granny: catch, dear!"}; talk(J[dice(3)]); audioTone(500, 40); audioTone(800, 40);
}
static void geeseUp(float a) { geese.on = true; geese.t = 5.5f; const float b = a + .35f; geese.p = {gSin(b) * 48, 9, gCos(b) * 48}; geese.v = {-gCos(a) * 9 - gSin(a) * 3, .7f, gSin(a) * 9 - gCos(a) * 3}; geese.hd = atan2f(geese.v.x, geese.v.z); const float d = wrap(a - aYaw); talk(d < -.5f ? "Geese: HONK! On the left!" : d > .5f ? "Geese: HONK! On the right!" : "Geese: HONK! Straight ahead!"); }
static void setCard(const char* a, const char* b) { strlcpy(card, a, sizeof card); strlcpy(card2, b, sizeof card2); cardT = 2.4f; }
static void waveOn(int n) {
  wave = n; dusk = (n - 1) % 5 < 2; bossWave = n % 5 == 0; toGo = bossWave ? 1 : 4 + n + n / 3; bossLeft = 0; grpT = 2.8f; grpN = 0; warned = false; clearT = 0; waveT = 0; heat = 0; hot = false; memset(m->d, 0, sizeof m->d); memset(m->b, 0, sizeof m->b); memset(m->f, 0, sizeof m->f); stork.on = geese.on = vasyl.on = tow.on = jar.on = false; stork.t = rnd(6, 14); vasyl.t = rnd(9, 20); stork.done = vasyl.done = false; combo = 0; chain = 0;
  static const char* const N[] = {"calm evening. too calm", "the dog is listening", "the stork is on duty", "Vasyl got his moped fixed", "granny opened a new jar", "bring more coffee"}; char b[24]; snprintf(b, sizeof b, bossWave ? "BOSS" : "WAVE %d", n); setCard(b, bossWave ? n % 10 ? "a wooden doll with wings" : "a geranium from hell" : N[(n - 1) % 6]); st = DEF; sayT = 0; if (!online && n > s.wave) s.wave = n; u8g2.startTransition(0, 300); keyConsumeAll();
}
static void defStart(int w) { score = 0; record = false; best = s.bestDef; lives = 5; aYaw = cYaw = 0; aPit = cPit = .2f; vYaw = vPit = 0; jarN = 40; seed ^= millis() * 2654435761u; if (!seed) seed = 7; gFxClear(); memset(pops, 0, sizeof pops); waveOn(w); }
static void spawnRun(float dt) {
  int fly = 0; for (int i = 0; i < ND - 1; i++) fly += m->d[i].st == FLYING || m->d[i].st == DROPPING; waveT += dt;
  if (!stork.on && !stork.done && !bossWave && waveT > stork.t && stork.t > 0) { stork.on = true; const float e = dice(2) ? 1 : -1, a = aYaw + rnd(-.3f, .3f); stork.v = {gCos(a) * 6.5f * e, 0, -gSin(a) * 6.5f * e}; stork.p = {gSin(a) * 27, rnd(8, 13), gCos(a) * 27}; stork.p = stork.p - stork.v * 5; stork.hd = atan2f(stork.v.x, stork.v.z); stork.t = 11; stork.done = false; }
  if (!vasyl.on && !vasyl.done && wave > 1 && waveT > vasyl.t && vasyl.t > 0) { vasyl.on = true; const float e = dice(2) ? 1 : -1; vasyl.p = {-e * 58, 0, ROAD - .6f}; vasyl.v = {e * 8.5f, 0, 0}; vasyl.hd = e * 1.5708f; vasyl.t = 13; }
  if (toGo > 0) { if (!grpN) { grpN = bossWave ? 1 : min(toGo, 1 + dice(min(4, 1 + wave / 2))); const float lim = min(1.35f, .5f + wave * .16f); grpA = rnd(-lim, lim); const int r = dice(100); grpK = wave > 3 && r < 14 + wave ? JET : wave > 5 && r > 88 - wave ? TYRES : wave > 1 && r > 62 ? DECOY : STD; if (bossWave) grpK = wave % 10 ? DOLL : FLOWER, grpA = 0; }
    grpT -= dt; if (!fly && grpT > 2.6f && waveT > 3) grpT = 2.6f; if (grpT < 2.5f && !warned) { warned = true; if (!bossWave && dice(100) < 55) geeseUp(grpA); }
    if (grpT <= 0) { for (int i = 0; i < grpN; i++) { const float o = (i - (grpN - 1) * .5f); if (Dr* q = launch(grpK, grpA + o * .10f, FAR_ + fabsf(o) * 6, rnd(15, 25), o * 9 + rnd(-4, 4), rnd(9, 13))) { if (bossWave) { q->p.y = 27; q->gy = 15; q->hd = atan2f(-q->p.x, -q->p.z); bossLeft = grpK == DOLL ? 7 : 1; if (grpK == DOLL) q->sp *= .8f; } } } toGo -= grpN; grpN = 0; warned = false; grpT = max(3.0f, 7.0f - wave * .22f); if (bossWave) { for (int i = 0; i < 3; i++) { audioTone(180, 90); audioTone(140, 90); } talk(grpK == DOLL ? "Shoot: smaller ones inside" : "Shoot the petals off!", 3.5f); } } }
  else if (bossWave && bossLeft > 0 && (grpT -= dt) <= 0 && fly < 6) { grpT = 7; launch(dice(2) ? DECOY : STD, rnd(-1, 1), FAR_, 18, rnd(-8, 8), 8); }
  else if (!fly && (!bossWave || bossLeft <= 0) && clearT <= 0) { clearT = .01f; const int b = 15 + wave * 4 + (bossWave ? 60 : 0); s.scrap += b; score += wave * 50; if (bossWave && s.from < wave / 5) s.from = min(20, wave / 5); setCard(bossWave ? "BOSS DOWN" : "ALL CLEAR", ""); DBG("хвиля %d: %.0f с, лишилось %d, очок %u, брухту %u", wave, waveT, lives, (unsigned)score, (unsigned)s.scrap); snprintf(card2, sizeof card2, "+%d scrap for the garage", b); audioTone(523, 60); audioTone(659, 60); audioTone(784, 60); audioTone(1047, 140); ledFlash(0, 255, 120, 400); }
}

// ── Написи і прилади ─────────────────────────────────────────────────────────
static void label(int x, int y, const char* t, int al = 0) { u8g2.setFont(u8g2_font_4x6_tf); const int w = u8g2.getStrWidth(t); x -= al == 2 ? w : al == 1 ? w / 2 : 0; u8g2.setDrawColor(0); u8g2.drawBox(x - 1, y - 6, w + 2, 7); u8g2.setDrawColor(1); u8g2.drawStr(x, y, t); }
static void cardDraw(float dt) {                               // великий напис виїжджає зліва й зникає праворуч
  if (cardT <= 0) return; cardT -= dt; const float a = 2.4f - cardT, k = powf(max(0.0f, 1 - a * 3), 2) - powf(max(0.0f, (a - 1.9f) * 2.2f), 2); const int o = (int)(130 * k); u8g2.setClipWindow(0, 0, 128, 64); u8g2.setFont(u8g2_font_ncenB10_tf); int w = u8g2.getStrWidth(card), x = 64 - w / 2 + o, l = max(0, x - 4), r = min(128, x + w + 4); u8g2.setDrawColor(0); if (r > l) u8g2.drawBox(l, 15, r - l, 15); u8g2.setDrawColor(1); u8g2.drawStr(x, 27, card);
  u8g2.setFont(u8g2_font_4x6_tf); w = u8g2.getStrWidth(card2); x = 64 - w / 2 - o; l = max(0, x - 2); r = min(128, x + w + 2); u8g2.setDrawColor(0); if (r > l) u8g2.drawBox(l, 31, r - l, 8); u8g2.setDrawColor(1); if (w) u8g2.drawStr(x, 37, card2); u8g2.setMaxClipWindow();
}
static void popsDraw(float dt) { for (auto& o : pops) if (o.t > 0) { o.t -= dt; label(o.x, o.y, o.s); } }
static void saying() { if (say && sayT > 0 && cardT <= 0) label(64, 16, say, 1); }
static const uint32_t DOG[3][13] = {{0x3c0, 0x7e0, 0x3db0, 0x3fb0, 0x1fb0, 0x7a0, 0x3c0, 0x3e0, 0x13f0, 0x23f8, 0x23f8, 0x33dc, 0x3fbc}, {0x30002, 0xf8006, 0x1d800c, 0x1fc018, 0xdfff0, 0xfff0, 0xfff0, 0xfff0, 0x1b070, 0x33030, 0x3050, 0x3050, 0x7030}, {0xc00, 0xf00, 0x7c0, 0x360, 0x3b0, 0x1b0, 0x1e0, 0x3e0, 0x13f0, 0x23f8, 0x23f8, 0x33dc, 0x3fbc}};      // сидить, вказує вбік, дивиться вгору
static void cup(int x, int y, bool full) { if (full) u8g2.drawBox(x, y, 4, 5); else u8g2.drawFrame(x, y, 4, 5); u8g2.drawPixel(x + 4, y + 1); u8g2.drawPixel(x + 5, y + 2); u8g2.drawPixel(x + 4, y + 3); }
static void dogDraw() {                                        // пес показує носом на найближчий дрон; картон і мопед його не обдурять
  const Dr* b = nullptr; float bd = 1e9f; for (auto& q : m->d) if (q.st == FLYING && q.k != DECOY) { const float d = q.p.x * q.p.x + q.p.z * q.p.z; if (d < bd) { bd = d; b = &q; } } const float a = b ? wrap(atan2f(b->p.x, b->p.z) - aYaw) : 0; static int side = 0; if (!b) side = 0; else if (fabsf(a) > .42f) side = a > 0 ? 1 : -1; else if (fabsf(a) < .32f || !side) side = 2;
  const int pose = !side ? 0 : side == 2 ? 2 : 1, w = pose == 1 ? 21 : 15, bark = b && fmodf(T, 1.6f) < .22f ? 1 : 0; u8g2.setDrawColor(0); u8g2.drawBox(0, 50, w + 1, 14); u8g2.setDrawColor(1);
  for (int y = 0; y < 13; y++) { uint32_t r = DOG[pose][y]; if (pose == 0 && y > 7 && ((int)(T * 5) & 1)) r = (r & 0x7FF) | (r >> 12 & 7) << 11; for (int x = 0; x < w; x++) if (r >> x & 1) u8g2.drawPixel(side == -1 ? w - 1 - x : x, 51 + y - (y < 6 ? bark : 0)); }
}
static void cues() {                                          // звук збоку: що гучніше, то більше дужок
  float loud[2] = {0, 0}; auto hear = [&](const V3& p) { const float a = wrap(atan2f(p.x, p.z) - cYaw), d = sqrtf(p.x * p.x + p.z * p.z); if (fabsf(a) > .66f) { float& l = loud[a > 0]; l = max(l, 1.05f - d / 100); } }; for (auto& q : m->d) if (q.st == FLYING) hear(q.p); if (vasyl.on) hear(vasyl.p);
  for (int e = 0; e < 2; e++) if (loud[e] > 0) { const int n = loud[e] > .62f ? 3 : loud[e] > .33f ? 2 : 1, sg = e ? 1 : -1, xc = e ? 111 : 16; for (int i = 0; i < n; i++) for (int k = -(3 + i * 2); k <= 3 + i * 2; k++) { const int r = 5 + i * 4, x = xc + sg * (int)roundf(sqrtf((float)(r * r - k * k * .55f))); u8g2.setDrawColor(0); u8g2.drawPixel(x - 1, 32 + k); u8g2.drawPixel(x + 1, 32 + k); u8g2.setDrawColor(1); u8g2.drawPixel(x, 32 + k); } }
}
static void radarDraw() {
  const int X = 114, Y = 63, R = 13; u8g2.setDrawColor(0); u8g2.drawDisc(X, Y, R + 1, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); u8g2.setDrawColor(1); u8g2.drawCircle(X, Y, R, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); const float w = 3.1416f * (.5f + .5f * gSin(T * 1.6f)); u8g2.drawLine(X, Y, (int)(X - gCos(w) * (R - 3)), (int)(Y - gSin(w) * (R - 3))); for (auto& q : m->d) if (q.st == FLYING) { const float a = wrap(atan2f(q.p.x, q.p.z) - aYaw), d = min(1.0f, sqrtf(q.p.x * q.p.x + q.p.z * q.p.z) / FAR_) * (R - 2); if (fabsf(a) < 1.6f) { const int x = (int)(X + gSin(a) * d), y = (int)(Y - gCos(a) * d); u8g2.setDrawColor(0); u8g2.drawBox(x - 1, y - 1, 4, 4); u8g2.setDrawColor(1); u8g2.drawBox(x, y, 2, 2); } }
}
static void defHud() {
  char b[24]; snprintf(b, sizeof b, chain > 1 ? "%u x%d" : "%u", (unsigned)score, chain); label(2, 7, b); if (!online) { u8g2.setDrawColor(0); u8g2.drawBox(127 - 5 * 7, 0, 36, 7); u8g2.setDrawColor(1); for (int i = 0; i < 5; i++) cup(93 + i * 7, 1, i < lives); }
  if (heat > .05f) { u8g2.setDrawColor(0); u8g2.drawBox(51, 59, 26, 5); u8g2.setDrawColor(1); u8g2.drawFrame(52, 60, 24, 3); u8g2.drawBox(52, 60, (int)(24 * heat), 3); }
  if (bossWave && bossLeft > 0 && !online) { int h = 0, f = 0; for (auto& q : m->d) if (q.st == FLYING && q.k >= DOLL) { h += q.hp; f += q.full; } if (f) { u8g2.setDrawColor(0); u8g2.drawBox(39, 0, 50, 6); u8g2.setDrawColor(1); u8g2.drawFrame(40, 1, 48, 4); u8g2.drawBox(40, 1, 48 * max(0, h) / f, 4); } }
  if (up(RADAR) || online) radarDraw(); dogDraw(); cues(); saying();
}

// ── Кадр із пікапа ───────────────────────────────────────────────────────────
static V3 muzzle(int e) { return V3{.20f - e * .15f, -.50f, 2.4f}; }
static void gunDraw() {                                       // кожух із дірками, коробка, стрічка їде з набоями; третє поліпшення додає другий ствол
  const M3 g = r3::rot(aYaw, -aPit, 0); const V3 c = cam; auto q = [&](float x, float y, float z) { return c + g * V3{x, y, z - rec * .15f}; };
  for (int e = 0; e <= (up(BARREL) > 2); e++) { const float o = e * -.15f; r3::limb(q(.30f + o, -.60f, 1.2f), q(.21f + o, -.51f, 2.25f), .062f, .044f, WHITE, 6); r3::limb(q(.21f + o, -.51f, 2.25f), q(.20f + o, -.50f, 2.42f), .06f, .075f, hot ? WHITE : 0, 7); for (int i = 0; i < 3; i++) { const float k = .2f + i * .25f; r3::ball(q(.30f + o - .09f * k, -.545f + .09f * k, 1.2f + 1.05f * k), .02f, 0, 0); } }
  r3::limb(q(.38f, -.74f, .6f), q(.30f, -.60f, 1.22f), .19f, .15f, 0, 5); r3::limb(q(.37f, -.56f, .66f), q(.30f, -.47f, 1.15f), .045f, .04f, WHITE, 4); r3::line(q(.208f, -.48f, 2.2f), q(.208f, -.42f, 2.2f), L5);
  const float o = beltN * .5f; for (int i = 0; i < 7; i++) { const float u = i - o + floorf(o), x = .16f - u * .085f, y = -.66f - u * u * .010f; r3::limb(c + g * V3{x, y, .95f}, c + g * V3{x + .02f, y + .085f, .97f}, .024f, .012f, WHITE, 1 + (i + (int)o & 1)); }
  if (flash > 0) r3::ball(c + g * muzzle(barrelN), .13f, WHITE, 0);
}
static void flashStar() { if (flash <= 0) return; float x, y, z; if (!r3::project(cam + r3::rot(aYaw, -aPit, 0) * muzzle(barrelN), x, y, z)) return; u8g2.setDrawColor(1); for (int i = 0; i < 7; i++) { const float a = i * .9f + T * 40, r = 4 + dice(6); u8g2.drawLine((int)x, (int)y, (int)(x + gCos(a) * r), (int)(y + gSin(a) * r)); } }
static void dronesDraw(int skip) {
  for (int i = 0; i < ND; i++) { const Dr& q = m->d[i]; if (!q.st || i == skip) continue; if (q.st != FLYING || q.lit > .3f || q.k >= DOLL || skip >= 0) drone(q, q.st == FLYING); else { const V3 d = {gSin(q.hd), 0, gCos(q.hd)}; r3::dot(q.p, (int)(T * 9 + q.wob) & 1 ? 1 : 2, L5); (void)d; } }      // у темряві видно лише вогник
}
static void halos() { haloN = 0; float x, y, z; for (auto& q : m->d) if (haloN < 4 && q.st == FLYING && q.lit > .3f && r3::project(q.p, x, y, z)) { const float r = q.s * 1.7f * cZ / z + 2; halo[haloN][0] = x; halo[haloN][1] = y; halo[haloN++][2] = r * r; } }      // дрон у світлі — на чорному, інакше губиться у візерунку
static void shotsDraw() { for (auto& b : m->b) if (b.on) { r3::line(b.p - b.v * .028f, b.p, L5); r3::dot(b.p, len(b.p - cam) < 40 ? 2 : 1, L5); } }
static void lights() { if (dusk) r3::light({-.5f, -.6f, .2f}, .42f, .7f); else r3::light({.42f, -.6f, .5f}, .5f, .6f); r3::fog(60, 125, 0); }
static void defView(float dt) {
  jolt = max(0.0f, jolt - dt * 2.2f); const float j = jolt * jolt * .05f; look({0, EYE, 0}, cYaw + gSin(T * 47) * j, cPit + gSin(T * 61) * j, 0, 75); lights(); beamOn = false; const V3 A = aim(); float x, y, z; if (!dusk && r3::project(cam + A * 60, x, y, z)) { beam(150, 96, x, y, coneOf() * 75); } moonOn = dot(moon, cF) > .3f; halos();
  r3::begin(); gunDraw(); field(); actors(); dronesDraw(-1); shotsDraw(); bitsDraw(); rim(0, 0, 0); stars(); r3::sky(skyTone); r3::show(); flashStar();
  if (r3::project(cam + A * 60, x, y, z)) { const int X = (int)x, Y = (int)y; for (int k = 0; k < 2; k++) { u8g2.setDrawColor(k); const int w = 1 - k; for (int e = -1; e <= 1; e += 2) { u8g2.drawBox((e > 0 ? X + 4 : X - 7) - w, Y - w, 4 + 2 * w, 1 + 2 * w); u8g2.drawBox(X - w, (e > 0 ? Y + 4 : Y - 7) - w, 1 + 2 * w, 4 + 2 * w); } } u8g2.drawPixel(X, Y); }
  for (auto& q : m->d) if (q.st == FLYING && q.lit > .3f) { V3 o; if (leadOf(q, o) && r3::project(o, x, y, z) && x > 2 && x < 125 && y > 2 && y < 61) { const int X = (int)x, Y = (int)y; u8g2.setDrawColor(0); u8g2.drawBox(X - 2, Y - 2, 5, 5); u8g2.setDrawColor(1); u8g2.drawFrame(X - 1, Y - 1, 3, 3); } }      // куди стріляти, щоб влучити
}
static void engine(float dt) {                                 // дзижчання найближчого: чути, коли звук вільний
  if ((engT -= dt) > 0 || audioBusy()) return; engT = .11f; float bd = 85; int k = -1; for (auto& q : m->d) if (q.st == FLYING) { const float d = len(q.p); if (d < bd) { bd = d; k = q.k; } } if (vasyl.on) { const float d = len(vasyl.p); if (d < bd) { bd = d; k = 9; } } if (k >= 0) audioTone((k == JET ? 190 : k >= DOLL && k < 9 ? 62 : 92) + dice(9), 60, (uint8_t)(20 + 90 * (1 - bd / 85)));
}

static void defRun(float dt) {
  if (keyPressed(BTN_B)) { gPauseOpen(); return; } if (combo > 0 && (combo -= dt) <= 0) chain = 0; gunRun(dt); spawnRun(dt); dronesRun(dt); shotsRun(dt, true); grannyRun(dt); towRun(dt); sideRun(dt); bitsRun(dt); defView(dt); popsDraw(dt); defHud(); cardDraw(dt); gFxDraw(dt); u8g2.sendBuffer(); engine(dt);
  if (lives <= 0) { if (score > s.bestDef) { s.bestDef = score; record = true; } best = s.bestDef; save(); st = OVER; DBG("кінець зміни на хвилі %d, очок %u", wave, (unsigned)score); } else if (clearT > 0 && (clearT += dt) > 2.6f) { save(); st = GARAGE; gl = UiList(); shownScrap = s.scrap; u8g2.startTransition(1); keyConsumeAll(); }
}
// ── Гараж ────────────────────────────────────────────────────────────────────
struct Good { const char* name; const char* note; uint16_t price[4]; };
static const Good GOOD[NUP] = {{"Barrel", "faster and cooler", {60, 150, 320, 600}}, {"Searchlight", "borrowed from a disco", {50, 130, 280, 0}}, {"Radar", "sees farther than the dog", {80, 220, 420, 0}}, {"Coffee", "you turn faster", {40, 110, 240, 450}}, {"Granny's jars", "pickled, fast, on target", {90, 230, 480, 0}}};
static int levels(int i) { int n = 0; while (n < 4 && GOOD[i].price[n]) n++; return n; }
static void garageRow(int i, int y, bool sel, void*) {
  char r[16] = "", b[40]; if (!i) { if (shift) snprintf(b, sizeof b, (wave + 1) % 5 ? "Next: wave %d" : "Next: BOSS, wave %d", wave + 1); else snprintf(b, sizeof b, fromK || s.from ? "Start: wave %d" : "Start the shift", 1 + fromK * 5); uiTextRow(4, y + 8, b, 96, sel); if (!shift && s.from) strcpy(r, "< >"); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(120 - u8g2.getStrWidth(r), y + 7, r); uiTextRow(4, y + 15, shift ? "break is over, coffee too" : s.from ? "left, right: where from" : "geese are already on duty", 114, sel); return; }
  const Good& g = GOOD[i - 1]; const int n = levels(i - 1), l = s.up[i - 1]; uiTextRow(4, y + 8, g.name, 66, sel); if (l >= n) strcpy(r, "max"); else snprintf(r, sizeof r, "%d", g.price[l]); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(120 - u8g2.getStrWidth(r), y + 7, r); for (int k = 0; k < n; k++) if (k < l) u8g2.drawBox(74 + k * 7, y + 2, 5, 5); else u8g2.drawFrame(74 + k * 7, y + 2, 5, 5); u8g2.setFont(u8g2_font_4x6_tf); uiTextRow(4, y + 15, g.note, 114, sel);
}
static void garage() {
  if (keyPressed(BTN_B)) { if (shift) gPauseOpen(); else { audioEvent(SND_BACK); st = TITLE; u8g2.startTransition(-1); } return; }
  gl.count = NUP + 1; gl.top = 13; gl.rowH = 17; gl.visible = 3; gl.two = true; uiListInput(gl); const int i = gl.idx;
  if (!i && !shift && s.from) { const int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (d) { fromK = constrain(fromK + d, 0, (int)s.from); audioEvent(SND_NAV); } }
  if (keyPressed(BTN_A)) { keyConsume(BTN_A); if (!i) { audioEvent(SND_SELECT); if (shift) { if (lives < 5) lives++; waveOn(wave + 1); } else { shift = true; defStart(1 + fromK * 5); } return; }
    const int l = s.up[i - 1]; if (l >= levels(i - 1)) { audioEvent(SND_ERROR); uiToast("It is perfect already"); } else if (s.scrap < GOOD[i - 1].price[l]) { audioEvent(SND_ERROR); uiToast("Not enough scrap"); } else { s.scrap -= GOOD[i - 1].price[l]; s.up[i - 1]++; save(); audioEvent(SND_SUCCESS); uiToast(i == 1 && l == 2 ? "Two barrels now!" : "Bolted on!", ICON_CHECK); } }
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(3, 9, shift ? "COFFEE BREAK" : "GARAGE"); shownScrap += (s.scrap - shownScrap) * .2f; if (fabsf(s.scrap - shownScrap) < 1) shownScrap = s.scrap; char b[20]; snprintf(b, sizeof b, "%u", (unsigned)shownScrap); u8g2.drawStr(112 - u8g2.getStrWidth(b), 9, b);
  { const int x = 120, y = 5; for (int k = 0; k < 6; k++) { const float a = k * 1.0472f + T * .6f; u8g2.drawLine(x, y, (int)roundf(x + gCos(a) * 5), (int)roundf(y + gSin(a) * 5)); } u8g2.drawDisc(x, y, 3); u8g2.setDrawColor(0); u8g2.drawDisc(x, y, 1); u8g2.setDrawColor(1); } u8g2.drawHLine(0, 11, 128); uiListDraw(gl, garageRow); u8g2.sendBuffer();
}

// ── Політ ────────────────────────────────────────────────────────────────────
static float fx, fy, fd, vx, vy, spd, inv, turbo, goal, nextZ, antZ, jokeT, sig, deadT, total, homeT; static int hull, lvl, stamps, why; static bool imu = false, lit; static const float NETD = 118;
enum Why : uint8_t { W_TREE, W_WIRE, W_BALLOON, W_GOOSE, W_MILL, W_HAY, W_LAMP, W_SIGNAL };
static const char* const BUMP[] = {"Tree: I was here first", "Bzzt! 220 volts", "Sheep: mind the gap!", "Goose: HONK YOU!", "Miller: my flour!", "Hay in the engine", "Smile! You are on air", ""}; static const char* const END[] = {"the tree did not move", "wires 1, shahed 0", "the sheep is fine", "geese 1, shahed 0", "Don Quixote approves", "a needle in a haystack", "too much limelight", "they took it back"};
static void gyroOn() { imu = vs.imuAxis && imuBegin() && tiltZero(); }      // напрямок датчика вже відомий із Marble чи іграшок
static Ob* put(uint8_t k, float x, float y, float z, float sz) { for (auto& o : m->o) if (!o.on) { o = {{x, y, z}, sz, rnd(0, 6), 0, k, true, false}; return &o; } return nullptr; }
static void row(float z) {                                     // черговий ряд перешкод
  const int r = dice(100); if (lvl > 1 && r < 15) put(PYLON, 0, rnd(6.5f, 9), z, 0); else if (lvl > 2 && r < 29) put(MILL, rnd(-9, 9), 0, z, 1.15f); else if (lvl > 1 && r < 43) put(LAMP, rnd(-9, 9), 0, z, 0); else if (r < 58) { const float e = dice(2) ? 1 : -1; if (Ob* o = put(GEESE, e * rnd(9, 17), rnd(4, 10), z, 1.1f)) o->t = -e * rnd(2, 4.5f); } else if (r < 74) put(BALLOON, rnd(-11, 11), rnd(6, 11), z, 2.6f);
  else { const float a = rnd(-14, -7); for (int i = 0; i < 2 + (lvl > 1) + (lvl > 4); i++) put(dice(3) ? TREE : PINE, a + i * rnd(6.5f, 10), 0, z + rnd(-3, 3), rnd(7, 12)); }
  if (dice(100) < 25) put(HAY, rnd(-12, 12), 0, z + 7, 1.1f); if (dice(100) < 60) { float x = rnd(-9, 9), y = rnd(3, 10); const float dx = rnd(-1.4f, 1.4f), dy = rnd(-.9f, .9f); for (int i = 0; i < 5; i++) put(STAMP, constrain(x + dx * i, -13.0f, 13.0f), constrain(y + dy * i, 2.5f, 12.0f), z + 4.5f + i * 2.2f, .8f); }
  if (z > antZ) { antZ = z + 190; put(ANTENNA, rnd(-9, 9), rnd(3.5f, 9), z + 9, 1); } else if (hull < 3 && dice(100) < 16) put(TAPE, rnd(-9, 9), rnd(3.5f, 9), z + 9, 1);
}
static void craftReset() { fx = 0; fy = 6; fd = 0; vx = vy = 0; inv = 1.5f; deadT = 0; lit = false; turbo = 1; }
static void levelOn(int n) {
  lvl = n; dusk = n % 4 == 1; goal = 700 + n * 250; spd = 21 + min(13.0f, n * 1.7f); craftReset(); memset(m->o, 0, sizeof m->o); memset(m->b, 0, sizeof m->b); memset(m->f, 0, sizeof m->f); memset(m->d, 0, sizeof m->d); nextZ = 70; antZ = 150; sig = 1; jokeT = 5; char b[24]; snprintf(b, sizeof b, "PARCEL %d", n); setCard(b, "bring it back to the sender"); st = FLY; u8g2.startTransition(0, 300); keyConsumeAll();
}
static void flyStart(int n) { score = 0; record = false; best = s.bestFly; stamps = 0; total = 0; hull = 3; seed ^= millis() * 2654435761u; if (!seed) seed = 7; if (!imu) gyroOn(); gFxClear(); levelOn(n); talk("EW crew: gotcha! It is ours", 3.5f); }
static void bump(int w) {
  if (inv > 0 || deadT > 0) return; why = w; DBG("удар: %s на %.0f м", END[w], total); hull--; inv = 1.7f; sig = max(.05f, sig - .08f); boom({fx, fy, fd + .5f}, .55f); jolt = 1; vibroGame(70); talk(BUMP[w]); if (hull <= 0) { deadT = .001f; audioTone(300, 80); audioTone(180, 120); audioTone(80, 260); ledFlash(255, 0, 0, 500); }
}
static void take(Ob& o) { o.on = false; float x, y, z; const bool on = r3::project(o.p, x, y, z); if (o.k == STAMP) { stamps++; score += 10; audioTone(1319 + (stamps % 5) * 120, 18); } else if (o.k == ANTENNA) { sig = min(1.0f, sig + .55f); talk("Signal: five bars. Hello!"); audioTone(880, 40); audioTone(1175, 60); } else { hull = min(3, hull + 1); talk("Duct tape: good as new"); audioTone(300, 60); audioTone(500, 60); } if (on) gBurst(x, y, 5, 30, .3f); }
static void thingsRun(float dt, float step) {
  for (auto& o : m->o) if (o.on) {
    o.a += dt * (o.k == MILL ? 1.1f : 1.6f); if (o.k == GEESE) o.p.x += o.t * dt; if (o.p.z < fd - 9) { o.on = false; continue; } const float dz = o.p.z - fd, dx = fx - o.p.x, dy = fy - o.p.y; if (dz < -step - 1.2f || dz > 1.6f) continue; const bool edge = dz < .6f; bool h = false; int w = W_TREE;
    switch (o.k) {
      case TREE: case PINE: h = fabsf(dx) < 1.0f + o.s * (o.k == PINE ? .10f : .22f) && fy < o.s * .92f && (o.k == PINE || fy > o.s * .36f || fabsf(dx) < 1.2f); break; case PYLON: { const float sag = o.p.y - .9f * (1 - fx * fx / 170); h = !o.hit && (fabsf(fy - sag) < .85f || (fabsf(fabsf(fx) - 13) < 1.8f && fy < 12)); w = W_WIRE; break; } case BALLOON: h = dx * dx + dy * dy < (o.s + .9f) * (o.s + .9f) || (fabsf(dx) < 1.5f && dy < 0 && dy > -5); w = W_BALLOON; break;
      case GEESE: h = !o.hit && fabsf(dy) < 1.3f && fabsf(dx) < 3.6f; w = W_GOOSE; break; case MILL: { const float k = o.s, by_ = fy - 7.2f * k; h = fabsf(dx) < 2.0f * k && fy < 8 * k; if (!h && dx * dx + by_ * by_ < 40 * k * k) { const float a = wrap((atan2f(by_, dx) - o.a) * 4) / 4; h = fabsf(a) < .20f; } w = W_MILL; break; } case HAY: h = fabsf(dx) < 2.3f && fy < 3; w = W_HAY; break;
      case LAMP: { const float a = .75f * gSin(o.a), along = dx * gSin(a) + fy * gCos(a), off = fabsf(dx * gCos(a) - fy * gSin(a)); if (edge && !o.hit && along > 0 && off < 1.0f + along * .11f) { o.hit = true; if (inv <= 0) { lit = true; sig = max(.02f, sig - .28f); talk(BUMP[W_LAMP]); why = W_LAMP; audioTone(1700, 40); audioTone(1300, 60); ledFlash(255, 255, 255, 250); } } h = fabsf(dx) < 1.6f && fy < 2.4f; w = W_LAMP; break; }
      default: if (dx * dx + dy * dy < (o.k == STAMP ? 4.2f : 7)) take(o); continue; }
    if (h && edge && !(o.hit && o.k != LAMP)) { o.hit = true; bump(w); if (o.k == GEESE || o.k == TREE) for (int i = 0; i < 9; i++) mote(FEATHER, o.p + V3{rnd(-2, 2), o.k == TREE ? o.s * .7f : 0, 0}, any(4), 1.6f, .3f); }
  }
}
static void stampDraw(const V3& p, float a, float z) { const float c = gCos(a) * z, n = gSin(a) * z; const V3 X = {c, 0, n}, Y = {0, z * .8f, 0}; r3::quad(p - X - Y, p + X - Y, p + X + Y, p - X + Y, L5, 6, false); if (fabsf(c) > z * .4f) { const V3 q = p + V3{0, 0, -.12f}; r3::ball(q, z * .42f, 0, 0); } }
static void thingsDraw() {
  for (const Ob& o : m->o) if (o.on) { const V3& p = o.p; if (p.z < fd - 1 && (o.k == LAMP || fabsf(p.x - fx * .9f) < 4 + (o.k == MILL ? 4 : 0))) continue;      // те, що вже позаду, не затуляє дрон
    const float dz = p.z - fd, g = min(1.0f, (66 - dz) / 14); if (g <= 0 || (dz > 40 && (o.k == STAMP || o.k == TAPE || o.k == ANTENNA))) continue; const bool far = dz > 34; switch (o.k) {      // виростають здалеку, дрібне видно лише зблизька — інакше обрій у каші
    case TREE: case PINE: tree(p, o.s * g, o.k == PINE, true); break; case MILL: mill(p, 0, o.a, o.s * g); break; case HAY: hay(p, 1.2f); break; case STAMP: stampDraw(p, o.a, o.s * .75f); break;
    case PYLON: for (int e = -1; e <= 1; e += 2) pylon(p + V3{e * 13.f, -p.y, 0}, 12); if (o.hit) for (int e = -1; e <= 1; e += 2) r3::line(p + V3{e * 13.f, 0, 0}, p + V3{e * 11.f, -p.y, 0}, L5); else for (int k = 0; k < 2; k++) { V3 a = p + V3{-13, k * .5f, 0}; for (int i = 1; i <= 8; i++) { const float x = -13 + i * 3.25f; const V3 b = p + V3{x, k * .5f - .9f * (1 - x * x / 170), 0}; r3::line(a, b, L5); a = b; } } break;
    case BALLOON: { const float z = o.s * g, w = gSin(o.a) * .25f; const V3 c = p + V3{w, 0, 0}; r3::ball(c, z, WHITE, 2); if (far) { r3::ball(c - V3{0, z + 1.6f, 0}, .7f, WHITE, 2); break; } for (int e = -1; e <= 1; e++) { V3 a = c + V3{0, z, 0}; for (int i = 1; i <= 6; i++) { const float u = i * .5236f, r = gSin(u) * z; const V3 b = c + V3{e * r * .55f, gCos(u) * z, -r * .84f - .1f}; r3::line(a, b, 0); a = b; } } const V3 q = c + V3{0, -z - 2, 0}; for (int e = -1; e <= 1; e += 2) r3::line(q + V3{e * .6f, .5f, 0}, c + V3{e * z * .6f, -z * .75f, 0}, L5); r3::box(q, {.7f, .5f, .6f}, 0, HALF, 4); r3::ball(q + V3{0, .75f, -.1f}, .42f, WHITE, 5); r3::ball(q + V3{.1f, .85f, -.5f}, .2f, 0, 6); break; }      // у кошику вівця
    case GEESE: for (int i = 0; i < (far ? 3 : 5); i++) { const int k = (i + 1) / 2, e = i & 1 ? 1 : -1; bird(p + V3{e * k * 1.6f, o.hit ? -.4f * k : gSin(o.a * 2 + i) * .15f, k * 1.1f}, o.t > 0 ? 1.1f : -1.1f, T * 12 + i, o.s, false); } break;
    case LAMP: { const float a = .75f * gSin(o.a); const V3 b = p + V3{0, 1.5f, 0}, d = {gSin(a), gCos(a), 0}, n = {gCos(a), -gSin(a), 0}; r3::quad(b - n * .4f, b + n * .4f, b + d * 22 + n * 2.9f, b + d * 22 - n * 2.9f, L1, 0, false); r3::line(b - n * .4f, b + d * 22 - n * 2.9f, L5); r3::line(b + n * .4f, b + d * 22 + n * 2.9f, L5); r3::box(p + V3{0, .6f, 0}, {1.2f, .6f, .9f}, 0, WHITE, 1); r3::ball(b, .6f, WHITE, 4); break; }
    case ANTENNA: { r3::limb(p - V3{0, 1.3f, 0}, p, .12f, .12f, WHITE, 5); r3::ball(p, .32f, WHITE, 6); for (int k = 1; k < 3; k++) for (int e = -1; e <= 1; e += 2) { const float r = .35f + k * .42f; V3 a = p + V3{e * r * .72f, -r * .7f, 0}; for (int i = 1; i <= 4; i++) { const float u = -.78f + i * .39f; const V3 b = p + V3{e * r * gCos(u), r * gSin(u), 0}; r3::line(a, b, L5); a = b; } } break; }
    case TAPE: r3::limb(p - V3{0, 0, .35f}, p + V3{0, 0, .35f}, .95f, .95f, WHITE, 5); r3::ball(p - V3{0, 0, .4f}, .45f, 0, 0); break; } }
}
static void roads(float z, float end) {                       // шосе додому, риски і межі полів — з них видно швидкість
  const float z1 = min(z + 75, end); for (int e = -1; e <= 1; e += 2) r3::line({e * 2.2f, 0, z - 6}, {e * 2.2f, 0, z1}, L5); for (int i = (int)(z / 6) - 1; i < (int)(z / 6) + 9; i++) if (i * 6 < end) r3::line({0, 0, i * 6.0f}, {0, 0, i * 6 + 2.6f}, L5);
  for (int i = (int)(z / 24); i < (int)(z / 24) + 3; i++) for (int e = -1; e <= 1; e += 2) r3::line({e * 4.f, 0, i * 24 + e * 2.f}, {e * 70.f, 0, i * 24 + e * 2.f}, L5);
}
static void wood(float z) { const int j0 = (int)floorf(z / 11); for (int j = j0; j < j0 + 6; j++) for (int e = -1; e <= 1; e += 2) { const float h = r3::hash(j, e * 7); if (h < .25f) continue; tree({e * (19 + h * 13), 0, (j + r3::hash(j, e)) * 11}, 7 + 6 * r3::hash(j, e * 3), h > .6f); } }      // дерева обабіч — лише краєвид
static void me(Dr& q, const V3& p, float yaw) { memset(&q, 0, sizeof q); q.k = STD; q.st = FLYING; q.s = 1.02f; q.p = p; q.yaw = yaw + vx * .025f; q.roll = -vx * .036f; q.pit = -vy * .03f - .14f; q.hit = 0; }
#if defined(GAMEOS_EMU)
static void pilot(float& ix, float& iy) {                      // пілот для перевірок: шукає найвільнішу точку попереду
  static float tx = 0, ty = 6, wait = 0; if (online) { ix = gSin(T * 1.3f) > 0 ? 1 : -1; iy = gSin(T * .9f + 1) > 0 ? 1 : -1; return; } if (T > wait) { wait = T + .15f; float bs = 1e9f; for (int i = 0; i < 9; i++) for (int j = 0; j < 5; j++) { const float x = -11 + i * 2.75f, y = 2.7f + j * 2.3f; float c = fabsf(x - fx) * .12f + fabsf(y - fy) * .15f + fabsf(x) * .02f; for (auto& o : m->o) if (o.on && o.p.z > fd && o.p.z < fd + 42) { const float dx = x - o.p.x - (o.k == GEESE ? o.t * (o.p.z - fd) / spd : 0), dy = y - o.p.y, near = 6 / (4 + o.p.z - fd); switch (o.k) { case TREE: case PINE: if (fabsf(dx) < o.s * .24f + 2 && y < o.s + 1) c += 40 * near; break; case PYLON: if (fabsf(y - o.p.y + .6f) < 2.2f) c += 40 * near; break; case BALLOON: if (fabsf(dx) < 4.6f && dy < 4.6f && dy > -6.5f) c += 40 * near; break; case GEESE: if (fabsf(dx) < 5.5f && fabsf(dy) < 2.6f) c += 40 * near; break; case MILL: if (fabsf(dx) < 8) c += (fabsf(dx) < 4 ? 40 : 12) * near; break; case LAMP: if (fabsf(dx) < 9) c += 12 * near; break; case HAY: if (fabsf(dx) < 3.5f && y < 4) c += 30 * near; break; default: if (dx * dx + dy * dy < 4) c -= (o.k == STAMP ? 1 : 6) * near; } } if (c < bs) { bs = c; tx = x; ty = y; } } }
  ix = tx > fx + .5f ? 1 : tx < fx - .5f ? -1 : 0; iy = ty > fy + .4f ? 1 : ty < fy - .4f ? -1 : 0;
}
#endif
static void steer(float dt, float top) {
  float ix = key(BTN_RIGHT) - key(BTN_LEFT), iy = key(BTN_UP) - key(BTN_DOWN); if (imu) { float x, y; if (tiltRead(x, y)) { ix = constrain(ix + x * 2.6f, -1.0f, 1.0f); iy = constrain(iy + y * 2.6f, -1.0f, 1.0f); } else imu = false; }      // на себе — вгору
#if defined(GAMEOS_EMU)
  if (bot) pilot(ix, iy);
#endif
  vx += (ix * top - vx) * ease(dt, 6); vy += (iy * top * .78f - vy) * ease(dt, 6); fx += vx * dt; fy += vy * dt; if (fabsf(fx) > 14.5f) { fx = constrain(fx, -14.5f, 14.5f); vx *= .5f; } if (fy > 13) { fy = 13; vy = min(vy, 0.0f); } if (fy < 1.5f) { fy = 1.5f; vy = max(vy, 0.0f); if (fmodf(T, .1f) < dt) mote(SMOKE, {online ? -fx : fx, .3f, online ? NETD - fd : fd}, {0, 1, 0}, .5f, .5f); }
}
static void flyHud() {
  char b[20]; snprintf(b, sizeof b, "%u", (unsigned)score); label(2, 7, b); u8g2.setDrawColor(0); u8g2.drawBox(40, 0, 48, 8); u8g2.drawBox(106, 0, 22, 8); u8g2.setDrawColor(1); u8g2.drawHLine(42, 4, 38); const int k = (int)(38 * min(1.0f, fd / goal)); u8g2.drawBox(41 + k, 2, 3, 5); u8g2.drawBox(81, 2, 5, 4); u8g2.drawPixel(82, 6); u8g2.drawPixel(85, 6);      // скільки лишилось до пускової
  for (int i = 0; i < 3; i++) { const int x = 108 + i * 7; u8g2.drawHLine(x, 4, 5); if (i < hull) { u8g2.drawTriangle(x, 5, x + 4, 5, x + 2, 1); } u8g2.drawPixel(x + 2, 1); }
  u8g2.setDrawColor(0); u8g2.drawBox(0, 57, 38, 7); u8g2.setDrawColor(1); u8g2.drawPixel(3, 58); u8g2.drawVLine(3, 60, 3); u8g2.drawPixel(1, 58); u8g2.drawPixel(5, 58); u8g2.drawPixel(2, 60); u8g2.drawPixel(4, 60); u8g2.drawFrame(8, 58, 29, 5); u8g2.drawBox(8, 58, (int)(29 * sig), 5); snprintf(b, sizeof b, "%d", stamps); label(118, 63, b, 2); u8g2.setDrawColor(0); u8g2.drawBox(119, 57, 9, 7); u8g2.setDrawColor(1); u8g2.drawFrame(120, 58, 7, 5); u8g2.drawPixel(123, 60); saying();      // зв'язок і марки
}
static void flyView(float dt) {
  jolt = max(0.0f, jolt - dt * 2.4f); const float j = jolt * jolt * .06f; static float z = 75; z += ((turbo > 1 ? 60 : 75) - z) * ease(dt, 5); look({fx * .80f, fy * .88f + 3.3f, fd - 8.6f}, fx * .012f + gSin(T * 47) * j, -.13f + gSin(T * 61) * j, -vx * .010f, z); lights(); beamOn = false; haloN = 0; moonOn = dot(moon, cF) > .3f;
  r3::begin(); Dr q; if (deadT <= 0) { me(q, {fx, fy, fd}, 0); q.lit = 0; if (inv <= 0 || (int)(inv * 14) & 1) { shade(q.p, r3::rot(q.yaw, q.pit, q.roll), q.s); drone(q, false); } } thingsDraw(); wood(fd); roads(fd, goal + 40); grass(cam.x, fd, 28, 0); if (goal - fd < 90) carrier({0, 0, goal + 12}, 3.1416f, 0, false); shotsDraw(); bitsDraw(); rim(cam.x, cam.z, 1); stars(); r3::sky(skyTone); r3::show();
  if (turbo > 1) { u8g2.setDrawColor(1); for (int i = 0; i < 9; i++) { const float a = r3::hash(i, (int)(T * 12)) * 6.28f, r = 40 + 30 * r3::hash(i, (int)(T * 12) + 50); u8g2.drawLine((int)(64 + gCos(a) * r), (int)(32 + gSin(a) * r * .6f), (int)(64 + gCos(a) * (r + 14)), (int)(32 + gSin(a) * (r + 14) * .6f)); } }      // газ: смужки вітру
}
static void flyRun(float dt) {
  if (keyPressed(BTN_B)) { gPauseOpen(); return; } static const char* const JOKE[] = {"GPS: you are in Antarctica", "GPS: turn around. Again", "Operator: why does it wave?", "Operator: come back! No...", "Radio: polka hour, enjoy", "Autopilot: I want my mum", "Propeller: are we there yet", "Geese: this is OUR airspace", "GPS: recalculating karma", "Operator: is it the wifi?", "Cloud: do not poke me", "Warranty void since takeoff"};
  bool gas = keyDown(BTN_A) && deadT <= 0;
#if defined(GAMEOS_EMU)
  if (bot) gas = false;
#endif
  turbo = gas ? 1.55f : 1; const float step = deadT > 0 ? spd * dt * .35f : spd * turbo * dt; fd += step; total += step; score += (int)(total) - (int)(total - step); inv = max(0.0f, inv - dt); if (deadT <= 0) { steer(dt, 13.5f); sig -= dt * (gas ? .042f : .020f); if (goal - fd > 95 && fd > nextZ - 95) { row(nextZ); nextZ += 17 - min(5.0f, lvl * .8f); } }
  if (sig <= 0 && deadT <= 0) { sig = 0; why = W_SIGNAL; deadT = .001f; talk("Signal lost: it turned around"); audioTone(900, 80); audioTone(600, 120); audioTone(300, 200); } if (sig < .22f && sig > 0 && fmodf(T, .7f) < dt) audioTone(1900, 30, 140); if ((jokeT -= dt) < 0 && sayT <= 0) { jokeT = rnd(6, 10); talk(JOKE[dice(CNT(JOKE))]); audioTone(700, 12, 120); audioTone(900, 12, 120); }
  thingsRun(dt, step); shotsRun(dt, false); if (lit) { lit = false; for (int i = 0; i < 9; i++) fire({fx + rnd(-14, 14), 0, fd + 26 + rnd(-4, 4)}, rnd(-.4f, .4f) + 3.14f, rnd(.3f, .6f)); } bitsRun(dt); if (hull == 1 && fmodf(T, .12f) < dt) mote(SMOKE, {fx, fy, fd - 1.2f}, {0, .5f, 0}, .6f, .35f);
  flyView(dt); flyHud(); cardDraw(dt); gFxDraw(dt); u8g2.sendBuffer(); if ((engT -= dt) < 0 && !audioBusy()) { engT = .12f; audioTone((gas ? 125 : 88) + (int)(vy * 2) + dice(7), 60, 60); }
  if (deadT > 0) { if ((deadT += dt) > 1.6f) { s.dist = max<uint32_t>(s.dist, min(65000.0f, total)); if (score > s.bestFly) { s.bestFly = score; record = true; } best = s.bestFly; save(); st = OVER; DBG("впав: %s, посилка %d, %.0f м, марок %d", END[why], lvl, total, stamps); } } else if (fd >= goal) { st = HOME; homeT = 0; memset(m->f, 0, sizeof m->f); u8g2.startTransition(0, 250); }
}
// Доставлено: посилка сідає на власну пускову, і та цього не переживає (усередині нікого — обід)
static void homeRun(float dt) {
  static float roll[4]; static bool done; const float t0 = homeT; homeT += dt; const float t = homeT; if (t0 == 0) { done = false; talk("Crew: gone for lunch", 2.4f); setCard("", ""); cardT = 0; } dusk = lvl % 4 == 1; jolt = max(0.0f, jolt - dt * 1.4f); const float j = jolt * jolt * .05f; look({gSin(t * .12f) * 4 - 1, 3.4f, -13.5f}, -gSin(t * .12f) * .28f + gSin(T * 47) * j, .03f + gSin(T * 61) * j, 0, 75); lights(); beamOn = false; haloN = 0; moonOn = dot(moon, cF) > .3f;
  if (t > 2.5f && !done) { done = true; boom({0, 2.5f, 0}, 1.7f); boom({2.5f, 2, -.5f}, 1.2f); boom({-2.5f, 2, -.5f}, 1.2f); jolt = 1; for (float& r : roll) r = 0; vibroGame(200); audioTone(60, 260); score += 500; s.scrap += 25 + lvl * 10; if (lvl > s.sends) s.sends = min(250, lvl); if (hull < 3) hull++; save(); }
  const float sq = t > 1.5f && t < 2.5f ? .30f * fabsf(gSin((t - 1.5f) * 9)) * (2.5f - t) : 0; r3::begin(); carrier({0, 0, 0}, 1.5708f, done ? .75f : sq, done); if (t < 2.5f) { Dr q; const float k = min(1.0f, t / 1.5f), e = 1 - (1 - k) * (1 - k); vx = vy = 0; me(q, {-24 + 23 * e, 11 - 7.6f * e + (k >= 1 ? -sq : 0), 0}, 1.5708f); q.pit = k < 1 ? .28f : -.10f; q.s = 1.3f; drone(q, true); }
  if (done) { for (int i = 0; i < 4; i++) { const float v = (i - 1.5f) * 4.2f, u = t - 2.5f, x = (i - 1.5f) * 2 + v * u * (1.2f - min(.8f, u * .2f)); wheel({x, .6f + fabsf(gSin(u * 5 + i)) * max(0.0f, 1.6f - u) * 1.2f, -2.5f - i * .5f}, .6f); } if (fmodf(t, .12f) < dt) mote(SMOKE, {rnd(-3, 3), 2, 0}, {.5f, 2.5f, 0}, 1.6f, .9f); }
  hay({-13, 0, 14}, 1.3f); tree({14, 0, 12}, 9, false); tree({19, 0, 16}, 11, true); grass(0, 0, 30, 0); r3::line({-60, 0, 3.4f}, {60, 0, 3.4f}, L5); r3::line({-60, 0, -5.6f}, {60, 0, -5.6f}, L5); bitsRun(dt); bitsDraw(); rim(cam.x, cam.z, 1); stars(); r3::sky(skyTone); r3::show(); gFxDraw(dt);
  if (t > 3.1f) { const float k = min(1.0f, (t - 3.1f) * 5); const int o = (int)((1 - k) * 26), w = 116 + o, h = 17 + o / 2; if (t0 <= 3.3f && t > 3.3f) { audioTone(110, 60); audioTone(80, 90); jolt = .5f; } u8g2.setDrawColor(0); u8g2.drawBox(64 - w / 2 - 1, 14 - o / 4 - 1, w + 2, h + 2); u8g2.setDrawColor(1); u8g2.drawFrame(64 - w / 2, 14 - o / 4, w, h); u8g2.drawFrame(64 - w / 2 + 2, 16 - o / 4, w - 4, h - 4); if (k >= 1) { u8g2.setFont(u8g2_font_helvB08_tr); uiCenterFit(64, 26, "RETURN TO SENDER", 110); } char b[34]; if (t > 3.9f) { snprintf(b, sizeof b, "+500   scrap +%d", 25 + lvl * 10); label(64, 41, b, 1); } if (t > 4.6f) label(64, 62, "A: next parcel", 1); } else saying();      // штамп із розмаху
  u8g2.sendBuffer(); if (keyPressed(BTN_B)) { gPauseOpen(); return; } if ((t > 4.2f && keyPressed(BTN_A)) || t > 14) { keyConsume(BTN_A); levelOn(lvl + 1); }
}

// ── Удвох: один летить, другий обороняє, потім міняються ─────────────────────
struct Net { uint8_t round, flags, hitN, downN, passN, pad; int16_t left, pts, x, y, z, ay, ap; int8_t v[3], yaw, roll; uint8_t kinds; struct { int16_t x, y, z; } bot[3]; int8_t byaw[3], pad2; };      // flags: 1 живий, 2 стріляє, 4 газ
static Net you; static int rnd_, yourPts; static float left_, netT, netHp, botT, shotT; static uint8_t hitN, downN, passN, seenHit, seenDown, seenPass; static float yYaw, yPit;
static bool iDefend() { return host == (rnd_ == 0); }
static void netRound(bool fresh) {
  if (rnd_ > 1) { DBG("дуель: я %d, друг %d", myPts, yourPts); u8g2.startTransition(0, 300); st = RESULT; audioEvent(SND_SUCCESS); return; } if (fresh) myPts = yourPts = 0; wave = 3; waveOn(3); toGo = 0; stork.done = vasyl.done = true; left_ = 64; craftReset(); hitN = downN = passN = seenHit = seenDown = seenPass = 0; netHp = 4; botT = 5; aYaw = cYaw = 0; aPit = cPit = .2f; score = 0; chain = 0; dusk = false; hull = 3; setCard(iDefend() ? "YOU DEFEND" : "YOU FLY", iDefend() ? "stop your friend. 60 seconds" : "get past the truck. 60 seconds"); cardT = 3.6f; st = NET;
}
static void netStart() { rnd_ = 0; youOk = false; memset(&you, 0, sizeof you); netT = age_ = 0; seed ^= millis() * 2654435761u; if (!seed) seed = 7; gFxClear(); memset(pops, 0, sizeof pops); netRound(true); }
static V3 wpos() { return {-fx, fy, NETD - fd}; }
static int16_t q16(float v, float k) { return (int16_t)constrain(v * k, -32000.0f, 32000.0f); } static int8_t q8(float v, float k) { return (int8_t)constrain(v * k, -127.0f, 127.0f); }
static void netSend() {
  Net n; memset(&n, 0, sizeof n); n.round = rnd_; n.left = q16(max(0.0f, left_), 100); n.pts = myPts; n.hitN = hitN; n.downN = downN; n.passN = passN; if (rnd_ < 2) { if (iDefend()) { n.ay = q16(aYaw, 5000); n.ap = q16(aPit, 5000); n.flags = keyDown(BTN_A) && !hot && !gPaused() ? 2 : 0; for (int i = 0; i < 3; i++) { const Dr& q = m->d[i]; if (q.st == FLYING) { n.kinds |= 1 << i; n.bot[i].x = q16(q.p.x, 100); n.bot[i].y = q16(q.p.y, 100); n.bot[i].z = q16(q.p.z, 100); n.byaw[i] = q8(wrap(q.yaw), 40); } } }
    else { const V3 p = wpos(); n.flags = (deadT <= 0 ? 1 : 0) | (turbo > 1 ? 4 : 0); n.x = q16(p.x, 100); n.y = q16(p.y, 100); n.z = q16(p.z, 100); n.v[0] = q8(-vx, 4); n.v[1] = q8(vy, 4); n.v[2] = q8(-spd * turbo, 4); n.yaw = q8(vx, 6); n.roll = q8(vx, 6); } } mpSend(&n, sizeof n);
}
static void netTake(const Net& n) {
  if (!host && n.round != rnd_) { const bool again = n.round == 0; rnd_ = n.round; netRound(again); } if (!host && rnd_ < 2) left_ = n.left / 100.0f; yourPts = n.pts; if (n.round == rnd_ && rnd_ < 2) {
    if (iDefend()) { Dr& q = m->d[FR]; np_ = {n.x / 100.0f, n.y / 100.0f, n.z / 100.0f}; nv_ = {n.v[0] / 4.0f, n.v[1] / 4.0f, n.v[2] / 4.0f}; age_ = 0; const bool alive = n.flags & 1; if (alive && (q.st != FLYING || len(q.p - np_) > 25)) { memset(&q, 0, sizeof q); q.k = STD; q.st = FLYING; q.s = 1.6f; q.p = np_; q.hp = q.full = 5; q.hd = 3.1416f; } if (!alive && q.st == FLYING) { q.st = DROPPING; q.t = 0; q.wob = 1; boom(q.p, 1); } q.yaw = 3.1416f + n.yaw / 6.0f * .025f; q.roll = -n.roll / 6.0f * .05f; q.pit = -nv_.y * .045f;
      if (n.downN != seenDown) { myPts += 2 * (uint8_t)(n.downN - seenDown); seenDown = n.downN; talk("Got your friend! +2"); audioTone(784, 40); audioTone(1047, 80); } if (n.passN != seenPass) { seenPass = n.passN; talk("Your friend got through"); audioTone(330, 60); audioTone(220, 120); } }
    else { if (n.hitN != seenHit) { const int k = (uint8_t)(n.hitN - seenHit); seenHit = n.hitN; if (deadT <= 0 && inv <= 0) { netHp -= k; jolt = max(jolt, .6f); audioTone(500, 15); audioTone(250, 25); ledFlash(255, 60, 0, 80); for (int i = 0; i < 4; i++) mote(SPARK, wpos(), any(7), .4f, .1f); if (netHp <= 0) { deadT = .001f; downN++; boom(wpos(), .9f); talk("Shot down! New parcel coming"); audioTone(300, 80); audioTone(180, 120); vibroGame(80); } } }
      for (int i = 0; i < 3; i++) { Dr& q = m->d[i]; const V3 p = {n.bot[i].x / 100.0f, n.bot[i].y / 100.0f, n.bot[i].z / 100.0f}; if (n.kinds >> i & 1) { if (q.st != FLYING) { memset(&q, 0, sizeof q); q.st = FLYING; q.k = STD; q.s = 1.6f; q.p = p; q.hp = q.full = 4; } q.v = p; q.yaw = n.byaw[i] / 40.0f; } else if (q.st == FLYING) { if (len(q.p) > 22) boom(q.p, .8f); q.st = OFF; } } } } you = n; youOk = true;
}
static void netStep(float dt) {
  if (!online) return; left_ -= dt; age_ += dt; Net n; while (mpRecv(&n, sizeof n) == (int)sizeof n) netTake(n); if (left_ <= 0 && rnd_ < 2 && (host || !youOk)) { rnd_++; netRound(false); } if ((netT += dt) > .045f) { netT = 0; netSend(); }
  if (!mpLinked()) { uiToast("Friend left", nullptr, 1500); online = false; mpEnd(); gPauseDrop(); st = TITLE; keyConsumeAll(); }
}
static void netHit() { if (m->d[FR].st == FLYING && inv <= 0) hitN++; }
static void netHud() {
  char b[24]; const int t = (int)constrain(ceilf(left_), 0.0f, 60.0f); snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60); label(2, 7, b); snprintf(b, sizeof b, "you %d : %d", myPts, yourPts); label(126, 7, b, 2);
}
static void beamFrom(const V3& l, const V3& d, float cone) { float x, y, z, x1, y1; const float a = dot(l - cam, cF), k = dot(d, cF); float t = 70; if (k < 0) t = min(t, (a - 2) / -k); if (t < 1 || !r3::project(l, x, y, z) || !r3::project(l + d * t, x1, y1, z)) return; beam(x, y, x1, y1, min(60.0f, cone * t * cZ / z)); }
static void netFly(float dt) {
  inv = max(0.0f, inv - dt); const bool gas = keyDown(BTN_A) && !gPaused(); turbo = gas ? 1.6f : 1; spd = 12.5f; if (deadT > 0) { if ((deadT += dt) > 2.2f) { craftReset(); netHp = 4; fx = rnd(-10, 10); fy = rnd(5, 10); } } else if (cardT <= .4f) { steer(dt, 13.5f); fd += spd * turbo * dt; if (fd > NETD + 7) { passN++; myPts += 3; talk("Broke through! +3"); audioTone(784, 50); audioTone(1047, 50); audioTone(1319, 90); ledFlash(0, 255, 120, 250); craftReset(); netHp = 4; fx = rnd(-10, 10); } }
  if (youOk) { yYaw += wrap(you.ay / 5000.0f - yYaw) * ease(dt, 14); yPit += (you.ap / 5000.0f - yPit) * ease(dt, 14); if ((shotT -= dt) <= 0 && you.flags & 2) { shotT = .13f; fire({0, 2.1f, 0}, yYaw, yPit); rec = 1; } } rec = max(0.0f, rec - dt * 9); for (int i = 0; i < 3; i++) { Dr& q = m->d[i]; if (q.st == FLYING) q.p = mix(q.p, q.v, ease(dt, 10)); } shotsRun(dt, false); bitsRun(dt); sideRun(dt);
  const V3 A = {gSin(yYaw) * gCos(yPit), gSin(yPit), gCos(yYaw) * gCos(yPit)}, w = wpos(), l = {-.75f, 1.8f, .4f}; jolt = max(0.0f, jolt - dt * 2.4f); const float j = jolt * jolt * .06f; look({w.x * .86f, w.y * .90f + 3.0f, w.z + 8.6f}, 3.1416f + fx * .010f + gSin(T * 47) * j, -.12f + gSin(T * 61) * j, -vx * .010f, gas ? 64 : 75); lights(); beamOn = false; haloN = 0; moonOn = dot(moon, cF) > .3f; const V3 e = w - l; const float k = dot(e, A); lit = youOk && k > 0 && len(e - A * k) < k * coneOf() + 1.5f; if (youOk) beamFrom(l, A, coneOf());
  r3::begin(); if (deadT <= 0) { Dr q; me(q, w, 3.1416f); if (inv <= 0 || (int)(inv * 14) & 1) { shade(q.p, r3::rot(q.yaw, q.pit, q.roll), q.s); drone(q, false); } } if (w.z > -2) pickup({0, 0, 0}, 0, yYaw, yPit, rec); field(); actors(); for (int i = 0; i < 3; i++) if (m->d[i].st == FLYING) drone(m->d[i], false); if (lit) r3::ball(l, .5f + 16 / max(8.0f, len(cam - l)), WHITE, 0); shotsDraw(); bitsDraw(); rim(cam.x, cam.z, 0); stars(); r3::sky(skyTone); r3::show();
  netHud(); u8g2.setDrawColor(0); u8g2.drawBox(0, 57, 31, 7); u8g2.setDrawColor(1); for (int i = 0; i < 4; i++) if (i < netHp) u8g2.drawBox(2 + i * 7, 58, 5, 5); else u8g2.drawFrame(2 + i * 7, 58, 5, 5); if (lit && deadT <= 0) label(126, 63, "LIT! DODGE!", 2); else { char b[14]; snprintf(b, sizeof b, "%d m", (int)max(0.0f, NETD - fd) * 5); label(126, 63, b, 2); } saying();
}
static void netRun(float dt) {
  if (keyPressed(BTN_B) && !gPaused()) { gPauseOpen(); return; } if (iDefend()) { gunRun(dt); if ((botT -= dt) < 0 && left_ > 4) { botT = rnd(3.5f, 6); int n = 0; for (int i = 0; i < 3; i++) n += m->d[i].st == FLYING; if (n < 3) launch(STD, rnd(-.35f, .35f), FAR_, rnd(8, 15), rnd(-9, 9), rnd(6, 10)); } dronesRun(dt); shotsRun(dt, true); towRun(dt); sideRun(dt); bitsRun(dt); defView(dt); defHud(); netHud(); engine(dt); }
  else netFly(dt); popsDraw(dt); cardDraw(dt); gFxDraw(dt); u8g2.sendBuffer();
}
static void resultRun() {
  char n[30]; snprintf(n, sizeof n, "you %d, friend %d", myPts, yourPts); GAct a = gOver(myPts > yourPts ? "YOU WIN!" : myPts < yourPts ? "FRIEND WINS" : "DRAW", myPts, 0, false, n); if (a == G_RESTART) { if (host || !youOk) netStart(); else uiToast("Host starts again"); } else if (a == G_EXIT) { online = false; mpEnd(); st = TITLE; keyConsumeAll(); }
}

static void titleBack(float t, float dt) {                    // пікап світить у небо, а «герой» літає колами й озирається
  T += dt; prop += dt * 22; if (!m || !r3::open()) return; dusk = false; look({0, 2.2f, -9}, 0, .16f, 0, 75); lights(); moonOn = false; beamOn = false; haloN = 0; const float a = .62f + .22f * gSin(t * .6f), p = .55f + .1f * gSin(t * .9f); const V3 d = {gSin(a) * gCos(p), gSin(p), gCos(a) * gCos(p)}; beamFrom({-5.6f, 1.8f, 1.5f}, d, .15f);
  r3::begin(); if (mode != M_FLY) pickup({-6.2f, 0, 3.5f}, .5f, a, p, fmodf(t, 1.4f) < .3f ? .5f : 0); else { beamOn = false; carrier({-9.5f, 0, 9}, .9f, 0, false); } Dr q; memset(&q, 0, sizeof q); q.k = STD; q.st = FLYING; q.s = 1.05f; q.p = {5.7f + gSin(t * .7f) * .5f, 3.1f + gSin(t * 1.3f) * .3f, 1.5f}; q.yaw = 3.1416f + (mode == M_FLY ? -2.2f : .55f) + gSin(t * .7f) * .25f; q.roll = gSin(t * .9f) * .3f; q.pit = -.15f; drone(q, true); if (mode == M_NET) { q.p = {4.0f + gSin(t * .7f + 1) * .4f, 7.6f, 12}; drone(q, true); } rim(0, 0, 0); stars(); r3::sky(skyTone); r3::show(); u8g2.setFontMode(1);
}
#if defined(GAMEOS_EMU)
static bool scene(int k) {                                    // одразу до потрібної сценки
  static bool did = false; if (did) return true; did = true; defStart(k == 44 ? 1 : 3); toGo = 1; grpN = 1; grpT = 30; stork.done = vasyl.done = true;
  if (k == 40) { lvl = 1; hull = 2; st = HOME; homeT = 0; } else if (k == 41) { vasyl.on = true; vasyl.done = false; vasyl.p = {-12, 0, ROAD - .6f}; vasyl.v = {8.5f, 0, 0}; vasyl.hd = 1.5708f; vasyl.t = 9; } else if (k == 42) { stork.on = true; stork.done = false; stork.v = {6, 0, 0}; stork.hd = 1.5708f; stork.p = {-8, 7, 22}; stork.t = 9; } else if (k == 43 || k == 44) { if (Dr* q = launch(STD, -.15f, 28, 7, 0, 9)) { q->lit = 1.5f; if (k == 43) down(*q, false); else { jarN = 200; armT = 9; aYaw = cYaw = .35f; } } } else geeseUp(.1f);
  return true;
}
static void zoo(int k, float dt) {                             // перегляд моделей — лише в емуляторі
  dusk = false; beamOn = moonOn = false; look({0, 2.2f, -9}, 0, 0, 0, 75); lights(); r3::begin(); const float y = T * .8f; Dr q; memset(&q, 0, sizeof q); q.st = FLYING; q.p = {0, 2.2f, 0}; q.s = k == 15 ? 1.3f : 1.7f; q.yaw = 3.14f + gSin(T) * .9f; q.pit = -.2f; q.roll = gSin(T * .7f) * .3f; q.petals = 8; q.k = k % 10;
  switch (k) { case 20: tree({-3, 0, 0}, 4, false); tree({3, 0, 0}, 4, true); break; case 21: mill({0, 0, 6}, .3f, y, 1); break; case 22: pylon({0, 0, 3}, 6); break; case 23: bird({-2.5f, 2.6f, 0}, y, T * 6, 1, true); bird({3, 2.6f, 0}, y, T * 6, 1, false); break; case 24: granny({-2, .8f, -2}, 3.4f + gSin(T), gSin(T * 3), true); hay({4, 0, 2}, 1); break; case 25: moped({0, 1, -3}, y); break; case 26: tractor({0, .5f, 0}, y, 1); break; case 27: pickup({0, .5f, -1}, y, y * 2, .4f, 0); break; case 28: carrier({0, .5f, 4}, y, 0, false); break; case 29: if (fmodf(T, 2) < dt) boom({0, 2, 2}, 1); break; default: drone(q, true); } bitsRun(dt); bitsDraw(); stars(); r3::show(); u8g2.sendBuffer();
}
#endif
static bool world(bool loud) {                                // пам'ять під гру; loud — сказати, якщо її не вистачило
  if (!m && (m = (Mem*)bigCalloc(sizeof(Mem)))) for (int i = 0; i < NS; i++) { const float a = r3::hash(i, 1) * 6.2832f, e = .12f + .95f * r3::hash(i, 2) * r3::hash(i, 3) + .25f * r3::hash(i, 7); m->star[i] = {sinf(a) * cosf(e), sinf(e), cosf(a) * cosf(e)}; } if (m && r3::open()) return true; if (loud) { uiToast("Not enough memory"); audioEvent(SND_ERROR); } return false;
}
static void leave() { if (online) { online = false; mpEnd(); } if (st == LOBBY) mpEnd(); shift = false; if (imu) { imuEnd(); imu = false; } if (loaded && m) save(); r3::close(); free(m); m = nullptr; st = TITLE; }
static void stop() { shift = false; if (online) { online = false; mpEnd(); } if (imu) { imuEnd(); imu = false; } save(); st = TITLE; }
void run() {
  load(); const float dt = online ? min(uiDt(), .05f) : gDt(); if (st != TITLE) { T += dt; prop += dt * 22; } sayT -= dt;
  if (st == LOBBY) { const MpLobbyResult r = mpLobbyRun("Shahed duel", host); if (r == MP_CANCEL) st = TITLE; else if (r == MP_READY) { online = true; netStart(); } return; }
  if (online) { netStep(dt); if (!online) { ledFlashUpdate(); return; } }      // і під час паузи: інакше друг подумає, що ми пішли
  if (gPaused()) { const GAct a = gPauseRun(); if (a == G_RESTART && !online) { if (st == FLY || st == HOME) flyStart(1); else { shift = true; defStart(1 + fromK * 5); } } else if (a == G_EXIT) { if (st == DEF || st == GARAGE) { if (score > s.bestDef) s.bestDef = score; } else if ((st == FLY || st == HOME) && score > s.bestFly) s.bestFly = score; stop(); } return; }
#if defined(GAMEOS_EMU)
  if (const char* z = getenv("SHAHED_ZOO")) if (st != TITLE && !(atoi(z) >= 40 && scene(atoi(z)))) { zoo(atoi(z), dt); return; }
#endif
  switch (st) {
    case TITLE: {
      world(false); const int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (d) { mode = (mode + d + MODES) % MODES; audioEvent(SND_NAV); } static const char* const HINT[MODES] = {"< air defence >", "< fly it back home >", "< duel with a friend >"}; const GAct a = gTitle("SHAHED", HINT[mode], mode == M_DEF ? s.bestDef : mode == M_FLY ? s.bestFly : 0, titleBack);
      if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY && world(true)) { keyConsumeAll(); int from = 0;
#if defined(GAMEOS_EMU)
        if (const char* e = getenv("SHAHED_STAGE")) from = atoi(e); bot = getenv("SHAHED_BOT"); if (const char* e = getenv("SHAHED_UP")) memset(s.up, atoi(e), sizeof s.up);
#endif
        if (mode == M_NET) { mpLobbyOpen(MPG_SHAHED); st = LOBBY; } else if (mode == M_FLY) flyStart(max(1, from)); else if (from) { shift = true; defStart(from); } else { st = GARAGE; gl = UiList(); shownScrap = s.scrap; fromK = s.from; } } return; }
    case GARAGE: garage(); break; case DEF: defRun(dt); break; case FLY: flyRun(dt); break; case HOME: homeRun(dt); break; case NET: netRun(dt); break; case RESULT: resultRun(); break;
    case OVER: { const bool f = mode == M_FLY; const GAct a = gOver(f ? "CRASHED" : "SHIFT OVER", score, best, record, f && !record ? END[why] : nullptr); if (a == G_RESTART) { if (f) flyStart(1); else { shift = false; st = GARAGE; gl = UiList(); fromK = min(fromK, (int)s.from); } } else if (a == G_EXIT) { stop(); keyConsumeAll(); } break; }
    default: st = TITLE; }
  ledFlashUpdate();
}
} // namespace Shahed
void gameShahedReset() { Shahed::leave(); }
void gameShahedRun() { Shahed::run(); }
