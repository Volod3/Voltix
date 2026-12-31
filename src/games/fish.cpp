// Voltix — FISHING: тривимірна риболовля на прісній воді
#ifdef BOARD_ULTRA
#pragma GCC optimize("O2")      // швидкість; на старій платі гра вантажиться в малу пам'ять, там важливіший розмір
#endif
// ──────────────────────────────────────────────────────────────────────────────
// Карта з п'ятьма місцями, магазин (вудочки, котушки, волосінь, наживка), 13 риб зі своїм клюванням, боєм і виглядом, рівні, знос і ремонт,
// час доби й погода, книга рекордів, змагання вдвох по радіо. Усе зароблене лежить у /games/data/fishing.sav.
// Берег: ←/→ — куди кидати, утримати A — розмахнутись. Поплавок пірнув — A. Бій: A — крутити, ←/→ — вести вудку проти риби, ↓ — дати волосіні.
#include "r3d.h"
#include "../system/mp.h"

namespace Fishing {
// ── Риби, місця, снасті ──────────────────────────────────────────────────────
enum Bait : uint8_t { BREAD, WORM, MAGGOT, CORN, BOILIE, SPINNER, NBAIT };
enum Bite : uint8_t { PECK, LIFT, DRAG, GRAB, SINK };
struct Kind { const char* name; float lo, hi, price, pull, run; uint8_t baits, places, level; Bite bite; uint8_t night; float h, w, hx; uint8_t look; const char* note; };      // baits, places — біти; look: 1 смуги, 2 луска, 4 вуса, 8 довгий спинний, 16 хижа паща, 32 крапки, 64 шипи
static const Kind FISH[] = {
  {"Bleak", .01f, .07f, 60, .5f, 1.6f, 0b000111, 0b10111, 1, PECK, 0, .20f, .5f, .8f, 0, "Small, silver and always hungry."},
  {"Roach", .06f, .9f, 14, .7f, 1.2f, 0b000111, 0b11111, 1, PECK, 0, .30f, .45f, .75f, 2, "Red eyes. Did not sleep either."},
  {"Crucian", .1f, 2.2f, 16, .8f, .8f, 0b001111, 0b10101, 1, PECK, 1, .46f, .42f, .72f, 10, "Lives in any puddle. Respect."},
  {"Perch", .08f, 1.9f, 18, 1.f, 1.3f, 0b100110, 0b11111, 2, GRAB, 0, .33f, .5f, .7f, 65, "Striped like a sailor."},
  {"Bream", .3f, 5, 12, .7f, .6f, 0b001110, 0b11010, 3, LIFT, 1, .48f, .34f, .7f, 2, "Flat. Fits in an envelope."},
  {"Tench", .3f, 3.6f, 22, 1.1f, .8f, 0b001010, 0b10101, 4, LIFT, 1, .36f, .55f, .8f, 0, "Green doctor of the pond."},
  {"Carp", 1, 19, 13, 1.2f, 1.f, 0b011011, 0b11011, 3, DRAG, 1, .38f, .55f, .72f, 14, "Thinks before it bites."},
  {"Grass carp", 2, 26, 11, 1.4f, 1.5f, 0b011000, 0b11000, 6, DRAG, 0, .26f, .7f, .85f, 2, "Mows the lawn under water."},
  {"Zander", .6f, 10, 24, 1.f, 1.1f, 0b100000, 0b11010, 5, GRAB, 1, .23f, .7f, .85f, 81, "Works the night shift."},
  {"Pike", .8f, 15, 15, 1.4f, 1.9f, 0b100000, 0b11110, 4, GRAB, 0, .19f, .75f, 1.f, 48, "Grants wishes, but bites first."},
  {"Catfish", 3, 74, 9, 1.6f, .9f, 0b010010, 0b11010, 8, SINK, 1, .24f, .9f, .45f, 36, "Older than the bridge."},
  {"Sturgeon", 4, 60, 0, 1.7f, 1.3f, 0b000110, 0b11000, 10, SINK, 1, .20f, .8f, .7f, 100, "Red Book. Goes home at once."},
  {"Goldfish", .3f, .4f, 1500, .8f, 1.4f, 0b111111, 0b11111, 2, PECK, 0, .44f, .5f, .72f, 10, "One wish. Coins? As usual."},
};
static const int NF = sizeof FISH / sizeof FISH[0], GOLD = 12, STURGEON = 11;
static const char* const JUNK[] = {"Old boot", "Tin can", "Somebody's phone", "Tractor tyre", "Shahed's wing"}; static const char* const JUNKN[] = {"Size 43. The left one.", "Sprats, 1987.", "3% battery. No signal.", "The tractor is near.", "Our geese got it."};
struct Place { const char* name; const char* note; uint8_t level; uint16_t ticket; int8_t mx, my; uint8_t type; };
static const Place PLACE[] = {{"Village pond", "quiet, frogs", 1, 0, 51, 45, 0}, {"River bend", "current, a train", 3, 15, 74, 28, 1}, {"Forest lake", "pike in the mist", 4, 30, 44, 18, 2}, {"Reservoir", "deep, big carp", 6, 60, 100, 21, 3}, {"Delta", "reeds and giants", 9, 120, 106, 47, 4}};
static const int NP = 5;
struct Gear { const char* name; float v; uint16_t price; uint8_t level; const char* note; };
static const Gear ROD[] = {{"Hazel stick", 2.5f, 0, 1, "free, grows outside"}, {"Grandpa's pole", 5, 140, 2, "smells of the shed"}, {"Telescope", 9, 480, 4, "folds into a boot"}, {"Carp Master", 18, 1300, 6, "bends, never cries"}, {"Voltix Pro", 34, 3200, 8, "has more pixels"}, {"Excalibur", 80, 9000, 11, "was in a stone"}};
static const Gear REEL[] = {{"Old rattle", 1.0f, 0, 1, "heard two ponds away"}, {"Quiet one", 1.35f, 220, 3, "does not wake frogs"}, {"Big drum", 1.7f, 900, 5, "ball bearings!"}, {"Turbo 9000", 2.3f, 3800, 9, "sucks the lake in"}};
static const Gear LINE[] = {{"Sewing thread", 2, 0, 1, "holds 2 kg, or not"}, {"Mono 5 kg", 5, 90, 2, "sees no knots"}, {"Mono 10 kg", 10, 300, 4, "for serious carp"}, {"Braid 20 kg", 20, 950, 6, "cuts the grass"}, {"Braid 40 kg", 40, 2600, 8, "for a catfish"}, {"Ship rope", 85, 7000, 11, "tows the boat back"}};
static const Gear BAIT[] = {{"Bread", 0, 0, 1, "free, from lunch"}, {"Worms x10", 0, 10, 1, "fresh, they argue"}, {"Maggots x10", 0, 15, 2, "do not ask"}, {"Corn x10", 0, 20, 3, "carp's sweets"}, {"Boilies x10", 0, 60, 5, "smell of strawberry"}, {"Spinner", 0, 45, 2, "reel it: pike, perch"}};
#define CNT(a) (int)(sizeof a / sizeof a[0])

struct Save { uint8_t ver, rods, reels, lines, rod, reel, line, bait, place, netN; uint8_t rodC[6], reelC[4], lineC[6]; uint16_t baits[NBAIT]; uint32_t coins, xp, caught; float hour; uint16_t best[NF], cnt[NF]; struct { uint8_t k; float w; } net[12]; };
static Save s; static bool loaded = false;
static void save() { gSave("fishing", &s, sizeof s); }
static void load() { if (loaded) return; loaded = true; if (gLoad("fishing", &s, sizeof s) && s.ver == 1) return; memset(&s, 0, sizeof s); s.ver = 1; s.rods = s.reels = s.lines = 1; memset(s.rodC, 100, sizeof s.rodC); memset(s.reelC, 100, sizeof s.reelC); memset(s.lineC, 100, sizeof s.lineC); s.coins = 25; s.baits[WORM] = 15; s.bait = WORM; s.hour = 6.5f; }
static uint32_t xpFor(int l) { return 30 * (l - 1) * (l + 1); }      // рівень 2 — 90, 5 — 720, 10 — 2970
static int level() { int l = 1; while (l < 30 && s.xp >= xpFor(l + 1)) l++; return l; }

enum St : uint8_t { TITLE, MAP, SHOP, BOOK, AIM, POWER, FLY, WAIT, FIGHT, LAND, LOBBY, RESULT } static st = TITLE;
static float T = 0, stT, yaw, yawTo, zoom, power, castD, castYaw, flyT, dipY, dipV, tilt, tiltTo, bend, swing, tens, over, slack, dist, fAng, stam, phaseT, jumpT, crank, retr, shownCoins; static V3 fl;
static int fishK, junk, phase, side, got, mapAt = 0; static float fishW, biteT, stepT; static int biteStep; static bool hooked, rec, isNew, lvUp; static uint8_t failWhy; static const char* say = nullptr; static float sayT = 0;
static float rnd(float a, float b) { return a + (b - a) * (random(10000) / 10000.0f); }
static void go(St n) { st = n; stT = 0; }

// ── Погода, час і краєвид ────────────────────────────────────────────────────
static uint8_t weather = 0, scene = 0; static float day, sunA, sunE, wx = 0; static uint8_t* line = nullptr;      // weather: 0 ясно, 1 хмари, 2 дощ, 3 туман; line — обрій: 256 висот дерев на напрямок
struct Ring { float x, z, t, k; }; static Ring ring[6];
static void splash(float x, float z, float k) { Ring* b = ring; for (auto& r : ring) if (r.t > b->t) b = &r; *b = {x, z, 0, k}; }
static uint8_t* cl; static void clouds(int rows);
static float skyline(float a) { const float q = constrain((a + 2) * 63.75f, 0.0f, 254.0f); const int i = (int)q; return (line[i] + (line[i + 1] - line[i]) * (q - i)) / 512.0f; }
static void sceneOn(int p) {
  scene = PLACE[p].type; if (!line) line = (uint8_t*)malloc(256 + 8192); if (!line) return; cl = line + 256; clouds(64);
  for (int i = 0; i < 256; i++) { const float a = i * 0.05f; float h; switch (scene) {
    case 0: h = 14 + 26 * r3::noise(a * 1.6f, 1) + 10 * r3::noise(a * 7, 2); break; case 1: h = 9 + 16 * r3::noise(a * .7f, 3) + 5 * r3::noise(a * 6, 4); break;
    case 2: { const float f = a * 3.1f, u = fabsf(f - floorf(f) - .5f) * 2; h = 24 + 30 * r3::hash((int)floorf(f), 7) * (1 - u) + 14 * (1 - u) + 8 * r3::noise(a, 5); break; }      // ялини
    case 3: h = 5 + 7 * r3::noise(a * .8f, 6); break; default: h = 5 + 9 * r3::noise(a * 9, 8) * r3::noise(a * .9f, 9); } line[i] = (uint8_t)constrain(h, 2.0f, 120.0f); }
  for (auto& r : ring) r.t = 9;
}
static void sunSet() { const float h = s.hour; day = constrain(gSin((h - 5) / 16 * 3.1416f) * 2.2f, 0.0f, 1.0f); if (h < 5 || h > 21) day = 0; const float k = day > 0 ? (h - 5) / 16 : fmodf(h + 3, 24) / 8; sunA = -0.85f + k * 1.7f; sunE = 0.10f + 0.42f * gSin(k * 3.1416f); }
// Чисті візерунки замість випадкової сірості: на 128×64 око читає лише кілька рівнів (2, 4, 8, 12 і 16 точок із 16)
enum { L0 = 0, L1 = 24, L2 = 56, L3 = 120, L4 = 184, L5 = 255 };
// Хмари живуть у маленькій карті 128×64 напрямків: кожного кадру свіжими стають два рядки, решта — готова
                                                              // карта cl лежить у тому ж шматку пам'яті, що й line
static void clouds(int rows) { static int j = 0; while (rows--) { j = (j + 1) & 63; const float e = j / 84.0f; for (int i = 0; i < 128; i++) { const float a = (i - 64) / 32.0f; cl[j * 128 + i] = (uint8_t)(255 * (r3::noise(a * 3.2f + T * .02f, e * 11 + 3) * .75f + r3::noise(a * 9 + T * .02f, e * 26) * .25f)); } } }
static inline int cloud(float a, float e) { const int u = constrain((int)((a + 2) * 512), 0, 126 * 16), v = constrain((int)(e * 1344), 0, 62 * 16), fu = u & 15, fv = v & 15; const uint8_t* p = cl + (v >> 4) * 128 + (u >> 4); return (p[0] * (16 - fu) + p[1] * fu) * (16 - fv) + (p[128] * (16 - fu) + p[129] * fu) * fv; }      // 0…65280
static void skyRow(V3 d, const V3& st, int n, uint8_t* o) {
  const bool night = day < .15f; const int lim = (int)(65280 * (weather == 2 ? .34f : weather ? .46f : .60f)); const uint8_t plain = day < .8f ? L3 : L4;
  for (; n--; o++, d = d + st) {
    if (d.z < .05f) { *o = L0; continue; } const float k = 1 / d.z, a = d.x * k, e = d.y * k; if (e < 0) { *o = L0; continue; } const float h = skyline(a);
    if (e < h) { *o = weather == 3 ? L2 : e < .010f ? L5 : h - e < .014f && night ? L4 : L0; continue; }      // світла смужка берега відділяє ліс від його відображення
    if (weather == 3) { *o = L4; continue; }
    if (weather != 2) { const float da = a - sunA, de = e - sunE, r = da * da + de * de; if (r < .0042f) { *o = night && (da + .026f) * (da + .026f) + (de - .014f) * (de - .014f) < .0034f ? L0 : L5; continue; } if (r < .0075f && !night) { *o = day < .8f ? L4 : L0; continue; } }      // сонце з обідком або місяць
    if (night) { if (weather) { *o = cloud(a, e) > 39000 ? L1 : L0; continue; } const float u = a * 45 + 300, v = e * 45; const int i = (int)u, j = (int)v; *o = r3::hash(i, j) > .965f && fabsf(u - i - .5f) < .3f && fabsf(v - j - .5f) < .3f && (int)(T * 2 + i) % 9 ? L5 : L0; continue; }
    const int c = cloud(a, e); *o = c <= lim ? plain : weather == 2 ? (c > 36557 ? L2 : L3) : c < lim + 3264 || (e > .03f && cloud(a, e - .03f) > lim) ? L5 : L3;      // хмара: світлий верх, тінь знизу
  }
}
// Хвилі — короткі риски, що йдуть до берега: смуги за логарифмом відстані, у кожній свій розклад гребенів
static void waterRow(float x, float z, float dx, float dz, float d, int n, uint8_t* o) {
  memset(o, L0, n);
  if (d < 34) {
    const float q = logf(max(d, .5f)) * 4.6f + T * .32f; const int band = (int)floorf(q); const float bf = q - band, th = max(.10f, 4.6f * d / 250), cw = 1 / (.06f + .75f / d), off = r3::hash(band, 3) * 17 + (scene == 1 ? T * .5f : 0) + gSin(T * .5f + band) * .25f + 104, base = min(1.0f, 11 / d);
    const bool night = day < .15f, dull = weather == 3 || weather == 2; const float den0 = (night ? .20f : .42f) * base, denS = .10f * base;
    for (int s0 = 0; s0 < n; s0 += 16) {                      // відрізок із 16 точок вважаємо прямим; у ньому переглядаємо не точки, а клітинки хвиль — більшість порожні
      const int e = min(n, s0 + 16); const float X = x + dx * s0, Z = z + dz * s0, i0 = 1 / max(Z, .1f), i1 = 1 / max(Z + dz * 16, .1f), a0 = X * i0, dA = ((X + dx * 16) * i1 - a0) * .0625f; if (dA < 1e-5f) continue; const float inv = 1 / dA, iz = (i0 + i1) * .5f, gw = .07f + iz * .272f; const bool shade = 1.7f * iz < skyline(a0 + dA * 8) * .95f;
      const int g0 = dull ? e : s0 + constrain((int)((sunA - gw - a0) * inv) + 1, 0, e - s0), g1 = dull ? e : s0 + constrain((int)((sunA + gw - a0) * inv) + 1, 0, e - s0);      // доріжка від сонця чи місяця
      for (int part = 0; part < 3; part++) {
        int i = part == 0 ? s0 : part == 1 ? g0 : g1; const int to = part == 0 ? g0 : part == 1 ? g1 : e; const bool gl = part == 1; const float k = gl ? cw * 2 : cw, du = dA * k, step = 1 / du; float u = (a0 + dA * (i - s0)) * k + off;
        while (i < to) {
          const int c = (int)u, end = min(to, i + 1 + (int)((c + 1 - u) * step)); const float h1 = r3::hash(c, band);
          if (h1 < (gl ? .75f : shade ? denS : den0)) { const float h2 = bf - .30f - .35f * r3::hash(c, band + 77); float f = u - c; for (int j = i; j < end && f < .82f; j++, f += du) if (fabsf(h2 - 1.32f * f * (.82f - f)) < th && (!gl || h1 < .75f - fabsf(a0 + dA * (j - s0) - sunA) / gw * .45f)) o[j] = shade && !gl ? L3 : L5; }
          u += du * (end - i); i = end;
        }
      }
    }
    if (weather == 2 && d < 20) for (int k = 0; k < 2; k++) { const float h = r3::hash((int)(T * 6) * 7 + k * 31, (int)(d * 97)); if (h < .55f) o[(int)(h * 1.81f * n)] = L5; }      // краплі дощу
  }
  for (auto& r : ring) if (r.t < 3) {                         // кола на воді: рядок перетинає коло на одному відрізку
    const float R = r.t * 1.5f + .25f, ex = x - r.x, ez = z - r.z, A = dx * dx + dz * dz, B = ex * dx + ez * dz, D = B * B - A * (ex * ex + ez * ez - R * R); if (D <= 0) continue; const float sq = sqrtf(D);
    for (int i = max(0, (int)ceilf((-B - sq) / A)), e = min(n - 1, (int)floorf((-B + sq) / A)); i <= e; i++) { const float u = sqrtf((ex + dx * i) * (ex + dx * i) + (ez + dz * i) * (ez + dz * i)); o[i] = gCos((u - r.t * 1.5f) * 8) * r.k * (1.2f - r.t / 3) > .32f ? L5 : L0; }
  }
}
// ── Предмети на березі ───────────────────────────────────────────────────────
static void tree(float x, float z, float h, bool pine) { r3::limb({x, 0, z}, {x, h * .45f, z}, .12f * h * .25f, .06f * h * .25f, 60, 1); if (pine) for (int i = 0; i < 3; i++) r3::limb({x, h * (.22f + i * .24f), z}, {x, h * (.55f + i * .24f), z}, h * (.24f - i * .055f), .02f, 60, 2 + i); else { r3::ball({x, h * .68f, z}, h * .3f, 66, 2); r3::ball({x - h * .2f, h * .55f, z + .1f}, h * .2f, 30, 2); r3::ball({x + h * .19f, h * .57f, z - .1f}, h * .22f, 90, 2); } }
static void reeds(float x, float z, int n, int seed) { for (int i = 0; i < n; i++) { const float a = r3::hash(i, seed), b = r3::hash(i, seed + 9), h = 1.0f + b * 1.1f, sw = gSin(T * 1.3f + i + x) * .12f, X = x + (a - .5f) * 2.2f, Z = z + (b - .5f) * 1.5f; r3::line({X, 0, Z}, {X + sw, h, Z}, 200); if (i & 1) r3::limb({X + sw * .8f, h * .82f, Z}, {X + sw, h * 1.02f, Z}, .06f, .05f, 90, 1); } }
static void duck(float x, float z, float dir) { const V3 b = {x, .12f + gSin(T * 2 + x) * .03f, z}; r3::ball(b, .3f, 190, 1); r3::ball(b + V3{dir * .3f, .3f, 0}, .16f, 90, 2); r3::limb(b + V3{dir * .42f, .3f, 0}, b + V3{dir * .62f, .26f, 0}, .05f, .03f, 255, 3); }
static void boat(float x, float z, bool sail) { const float r = gSin(T * .9f + x) * .05f; const V3 a = {x - 1.3f, .35f + r, z}, b = {x + 1.3f, .35f - r, z}, c = {x + .9f, -.1f, z}, d = {x - .9f, -.1f, z}; r3::quad(a, b, c, d, 170, 1); r3::quad(a, b, b + V3{-.3f, 0, .7f}, a + V3{.3f, 0, .7f}, 80, 2); if (sail) { r3::limb({x, .3f, z}, {x - r * 9, 4.2f, z}, .05f, .03f, 60, 3); r3::tri({x + .1f, .7f, z}, {x - r * 9, 4, z}, {x + 1.6f, .8f, z}, 255, 4, false); r3::tri({x - .1f, .8f, z}, {x - r * 9, 3.6f, z}, {x - 1.1f, .8f, z}, 200, 5, false); } }
static void man(V3 p, float face, float rodUp, int tone) {      // сусід із вудкою
  const float cy = gCos(face), sy = gSin(face); auto at = [&](float x, float y, float z) { return V3{p.x + x * cy + z * sy, p.y + y, p.z - x * sy + z * cy}; };
  r3::limb(at(-.12f, 0, 0), at(-.1f, .85f, 0), .08f, .1f, 70, 1); r3::limb(at(.12f, 0, 0), at(.1f, .85f, 0), .08f, .1f, 70, 1); r3::limb(at(0, .8f, 0), at(0, 1.4f, 0), .2f, .24f, tone, 2); r3::ball(at(0, 1.66f, 0), .17f, 230, 3); r3::limb(at(0, 1.74f, -.02f), at(0, 1.8f, 0), .27f, .24f, 90, 4); r3::limb(at(0, 1.8f, 0), at(0, 1.95f, 0), .15f, .12f, 90, 4);      // крислатий капелюх
  const V3 h = at(.12f, 1.1f, .42f); r3::limb(at(.22f, 1.35f, 0), h, .07f, .05f, tone, 5); r3::limb(at(-.22f, 1.35f, 0), h, .07f, .05f, tone, 5); r3::line(h, at(.1f, 1.1f + 2.4f * gSin(rodUp), .4f + 2.4f * gCos(rodUp)), 255);
}
static void scenery(bool pierOn) {
  if (pierOn) { r3::box({0, .32f, .4f}, {.85f, .06f, 1.1f}, 0, 190, 1); for (int i = 0; i < 4; i++) r3::line({-.85f, .39f, -.4f + i * .5f}, {.85f, .39f, -.4f + i * .5f}, 60); r3::limb({-.8f, -.2f, 1.4f}, {-.8f, .85f, 1.4f}, .08f, .08f, 120, 4); r3::limb({.8f, -.2f, 1.4f}, {.8f, .85f, 1.4f}, .08f, .08f, 120, 4); }
  switch (scene) {
    case 0: tree(-13, 21, 7, false); tree(16, 26, 8, false); reeds(-5.5f, 7, 7, 1); reeds(7, 9, 7, 2); { const float a = T * .11f; duck(gSin(a) * 9 + 3, 17 + gCos(a) * 3, gCos(a) > 0 ? 1 : -1); duck(gSin(a - .12f) * 9 + 3, 17.6f + gCos(a - .12f) * 3, gCos(a) > 0 ? 1 : -1); } r3::box({-21, 1.2f, 38}, {3, 1.6f, 2}, .3f, 220, 1); r3::limb({-21, 2.7f, 38}, {-21, 4.8f, 38}, 4.2f, .1f, 100, 4); break;
    case 1: { reeds(-6, 8, 10, 3); tree(19, 24, 7, false); for (int i = -2; i <= 2; i++) r3::box({i * 11.0f, 1.6f, 47}, {.8f, 2.6f, 1}, 0, 170, 1); r3::box({0, 4.6f, 47}, {36, .5f, 1.2f}, 0, 200, 1); const float t = fmodf(T, 46); if (t < 16) for (int i = 0; i < 6; i++) { const float X = -52 + t * 7.5f - i * 5.4f; if (fabsf(X) < 38) { r3::box({X, 6.5f, 47}, {2.5f, 1.2f, .9f}, 0, i ? 150 : 240, 1); if (i) for (int w = -1; w <= 1; w++) r3::dot({X + w * 1.5f, 6.8f, 46}, 1, 255); } } break; }      // потяг мостом
    case 2: tree(-9, 13, 9, true); tree(-13, 17, 11, true); tree(12, 16, 10, true); tree(17, 21, 12, true); r3::limb({4, -.1f, 11}, {8, .8f, 12}, .22f, .12f, 90, 1); break;
    case 3: boat(gSin(T * .03f) * 22, 40, true); boat(14, 26, false); r3::box({-30, 1.5f, 56}, {22, 3, 2}, .15f, 180, 1); break;
    default: reeds(-7, 8, 14, 5); reeds(8, 7, 14, 6); reeds(-2, 21, 14, 7); reeds(11, 19, 14, 8); for (int i = 0; i < 3; i++) { const float a = T * .16f + i * .25f, X = gSin(a) * 16, f = gSin(T * 7 + i) * .7f; const V3 c = {X, 8 + i * .8f, 34}; r3::line(c, c + V3{-1.4f, f, 0}, 40); r3::line(c, c + V3{1.4f, f, 0}, 40); } }      // чаплі
}
static void rain() { if (weather != 2) return; u8g2.setDrawColor(2); for (int i = 0; i < 26; i++) { const int x = (int)(r3::hash(i, 1) * 150 - T * 20 * (1 + (i & 1))) % 128, y = (int)(r3::hash(i, 2) * 64 + T * (150 + (i & 3) * 30)) % 64; u8g2.drawLine((x + 128) & 127, y, ((x + 128) & 127) - 1, y + 4); } u8g2.setDrawColor(1); }

// ── Риба: вісім кілець перетину, плавники, візерунок ─────────────────────────
static void fishDraw(int k, const V3& at, const M3& r, float L, float wag, float amp) {
  const Kind& f = FISH[k]; const int N = 9; V3 p[N][6]; float hs[N]; auto place = [&](float x, float y, float u) { return at + r * V3{x + gSin(wag - u * 3.2f) * amp * (0.02f + u * u) * L, y, (.5f - u) * L}; };
  for (int i = 0; i < N; i++) { const float u = i / (N - 1.0f), q = powf(u * .9f + .035f, f.hx), h = hs[i] = f.h * L * .5f * max(.1f, gSin(q * 3.1416f)) * (i == N - 1 ? .8f : 1), w = h * f.w; static const float A[6][2] = {{0, 1}, {.9f, .42f}, {.85f, -.45f}, {0, -.92f}, {-.85f, -.45f}, {-.9f, .42f}}; for (int j = 0; j < 6; j++) p[i][j] = place(A[j][0] * w, A[j][1] * h, u * .84f); }
  for (int i = 0; i + 1 < N; i++) for (int j = 0; j < 6; j++) { const int m = (j + 1) % 6; const bool top = j == 0 || j == 5, bel = j == 2 || j == 3; int t = top ? (f.look & 32 ? 60 : 105) : bel ? 255 : 205; if (!bel && (f.look & 1) && (i & 1) && i < 8) t = 50; if (!bel && (f.look & 2) && ((i + j) & 1)) t -= 45; if (k == GOLD) t = 255; r3::quad(p[i][j], p[i][m], p[i + 1][m], p[i + 1][j], t, top ? 1 : bel ? 3 : 2); }
  r3::quad(p[0][0], p[0][1], p[0][2], p[0][3], 150, 2); r3::quad(p[0][0], p[0][5], p[0][4], p[0][3], 150, 2);
  const float th = f.h * L * (k == 10 ? .25f : .55f) + .06f * L; const V3 a = place(0, 0, .80f), up = place(0, th, 1.02f), dn = place(0, -th, 1.02f), md = place(0, 0, k == 10 ? 1.0f : .93f); r3::tri(a, up, md, 170, 4); r3::tri(a, dn, md, 150, 4);      // хвіст
  const float d0 = f.look & 64 ? .3f : f.look & 16 ? .62f : .36f, d1 = f.look & 8 ? .72f : d0 + .2f; const int m0 = (int)(d0 / .84f * 8), m1 = min(7, (int)(d1 / .84f * 8)); r3::quad(place(0, hs[m0] * .95f, d0), place(0, hs[m0] + f.h * L * .24f, d0 + .06f), place(0, hs[m1] + f.h * L * .13f, d1), place(0, hs[m1] * .95f, d1), 185, 5);
  r3::tri(place(hs[2] * f.w * .8f, -hs[2] * .4f, .25f), place(hs[2] * f.w * 1.9f, -hs[2] * 1.0f, .36f), place(hs[2] * f.w * .8f, -hs[2] * .5f, .34f), 190, 6); r3::tri(place(-hs[2] * f.w * .8f, -hs[2] * .4f, .25f), place(-hs[2] * f.w * 1.9f, -hs[2] * 1.0f, .36f), place(-hs[2] * f.w * .8f, -hs[2] * .5f, .34f), 190, 6); r3::tri(place(0, -hs[5] * .9f, .5f), place(0, -hs[5] - f.h * L * .2f, .6f), place(0, -hs[6] * .9f, .62f), 170, 6);
  for (int e = -1; e <= 1; e += 2) { r3::ball(place(e * hs[1] * f.w * .92f, hs[1] * .28f, .095f), .021f * L, 255, 7); r3::ball(place(e * hs[1] * f.w * 1.05f, hs[1] * .28f, .092f), .011f * L, 0, 0); }
  if (f.look & 4) for (int e = -1; e <= 1; e += 2) r3::line(place(e * .02f * L, -hs[0], .01f), place(e * (k == 10 ? .16f : .07f) * L, -hs[0] - (k == 10 ? .02f : .06f) * L, k == 10 ? .12f : .03f), 255);
}

// ── 2D поверх сцени: вудка, волосінь, поплавок ───────────────────────────────
static float rx, ry;                                          // кінчик вудки
static void rodDraw(float tx, float ty, bool lineOn, float sag) {
  const float a = -.30f + tilt * .55f + swing, L = 62; const float bx = 100 + tilt * 5, by = 70, ux = gSin(a), uy = -gCos(a); float dx = tx - (bx + ux * L), dy = ty - (by + uy * L); const float q = max(1.0f, sqrtf(dx * dx + dy * dy)); dx /= q; dy /= q; const float b = min(1.0f, bend);
  auto pt = [&](float t, float& x, float& y) { const float w = t * t * b * L * .62f; x = bx + ux * L * t * (1 - .22f * b * t) + dx * w; y = by + uy * L * t * (1 - .22f * b * t) + dy * w; };
  pt(1, rx, ry); if (lineOn) { u8g2.setDrawColor(2); float x0 = rx, y0 = ry; for (int i = 1; i <= 14; i++) { const float t = i / 14.0f, x = rx + (tx - rx) * t, y = ry + (ty - ry) * t + 4 * t * (1 - t) * sag; if (i & 1 || q < 60) u8g2.drawLine((int)x0, (int)y0, (int)x, (int)y); x0 = x; y0 = y; } }
  for (int pass = 0; pass < 2; pass++) { u8g2.setDrawColor(pass); float x0, y0; pt(0, x0, y0); for (int i = 1; i <= 18; i++) { float x, y; pt(i / 18.0f, x, y); const int w = i < 6 ? 2 : i < 12 ? 1 : 0; for (int k = -w - !pass; k <= w + !pass; k++) u8g2.drawLine((int)x0 + k, (int)y0, (int)x + k, (int)y); if (pass && (i == 8 || i == 12 || i == 16)) u8g2.drawPixel((int)x + w + 1, (int)y); x0 = x; y0 = y; } }
  float cx, cy; pt(.17f, cx, cy); cx -= 6; u8g2.setDrawColor(0); u8g2.drawDisc((int)cx, (int)cy, 6); u8g2.setDrawColor(1); u8g2.drawCircle((int)cx, (int)cy, 5); u8g2.drawDisc((int)cx, (int)cy, 2); u8g2.drawLine((int)cx, (int)cy, (int)(cx + gCos(crank) * 7), (int)(cy + gSin(crank) * 7)); u8g2.drawBox((int)(cx + gCos(crank) * 7) - 1, (int)(cy + gSin(crank) * 7) - 1, 3, 3);      // котушка крутиться разом із ручкою
}
static void floatDraw(float x, float y, float sink, float lie, int sz) {      // sink 0 — стирчить, 1 — під водою; lie — ліг набік
  if (sink > .96f) return; const int h = max(1, (int)(sz * (1 - sink))), X = (int)x, Y = (int)y; const float dx = lie * sz, dy = h * (1 - lie * .8f); u8g2.setDrawColor(0); for (int k = -2; k <= 2; k++) u8g2.drawLine(X + k, Y, (int)(X + k + dx), (int)(Y - dy - 1)); u8g2.setDrawColor(1); for (int k = -1; k <= 1; k++) u8g2.drawLine(X + k, Y, (int)(X + k + dx * .45f), (int)(Y - dy * .45f)); u8g2.drawLine(X, Y, (int)(X + dx), (int)(Y - dy)); u8g2.drawBox((int)(X + dx) - 1, (int)(Y - dy) - 1, 3, 2);
}
static void label(int x, int y, const char* t, int al = 0) { u8g2.setFont(u8g2_font_4x6_tf); const int w = u8g2.getStrWidth(t); x -= al == 2 ? w : al == 1 ? w / 2 : 0; u8g2.setDrawColor(0); u8g2.drawBox(x - 1, y - 6, w + 2, 7); u8g2.setDrawColor(1); u8g2.drawStr(x, y, t); }
static void talk(const char* t) { say = t; sayT = 3.4f; }
static void hud() {
  char b[28]; snprintf(b, sizeof b, "%02d:%02d", (int)s.hour, (int)(fmodf(s.hour, 1) * 60)); label(2, 7, b); static const char* const W[4] = {"clear", "clouds", "rain", "fog"}; label(25, 7, W[weather]);
  if (s.bait == BREAD) strcpy(b, "Bread"); else { char n[12]; strlcpy(n, BAIT[s.bait].name, sizeof n); if (char* c = strstr(n, " x")) *c = 0; snprintf(b, sizeof b, "%s %d", n, s.baits[s.bait]); } label(126, 7, b, 2); if (say && sayT > 0) label(64, 16, say, 1);
}

// ── Онлайн ───────────────────────────────────────────────────────────────────
struct Net { uint8_t seed, st, n, last, evt; int8_t yawQ; uint8_t distQ, bendQ; uint16_t grams10, left, lastW; }; static Net you; static bool online = false, host = false, youOk = false; static float left, netT; static int myN, youEvt; static float myW; static uint8_t myEvt, myLast, seed; static uint16_t myLastW;
static void netStep(float dt) {
  if (!online) return; if (host || !youOk) left -= dt; else left -= dt; Net n; while (mpRecv(&n, sizeof n) == sizeof n) { if (!host) { left = n.left / 10.0f; if (!youOk) { seed = n.seed; weather = seed % 3; s.hour = 7 + (seed >> 2) % 11; } } if (youOk && n.evt != you.evt) { static char b[40]; snprintf(b, sizeof b, "Friend: %s %.2f kg", FISH[min<int>(n.last, NF - 1)].name, n.lastW / 100.0f); talk(b); audioEvent(SND_NOTIFY); } you = n; youOk = true; }
  if ((netT += dt) > .1f) { netT = 0; Net m = {seed, (uint8_t)st, (uint8_t)myN, myLast, myEvt, (int8_t)(yaw * 100), (uint8_t)min(255.0f, (st == FIGHT ? dist : castD) * 3), (uint8_t)(min(1.0f, bend) * 255), (uint16_t)min(65000.0f, myW * 100), (uint16_t)max(0.0f, left * 10), myLastW}; mpSend(&m, sizeof m); }
  if (left <= 0 && st != FIGHT && st != LAND) { go(RESULT); audioEvent(SND_SUCCESS); } else if (!mpLinked()) { uiToast("Friend left", nullptr, 1500); online = false; mpEnd(); go(MAP); }
}

// ── Клювання і бій ───────────────────────────────────────────────────────────
static float grip() { return min(ROD[s.rod].v * (.45f + .55f * s.rodC[s.rod] / 100), LINE[s.line].v * (.45f + .55f * s.lineC[s.line] / 100)); }
static void chooseFish() {
  const int lv = level(); float w[NF], sum = 0; const float dusk = fabsf(s.hour - 6) < 2 || fabsf(s.hour - 20) < 2 ? 1.5f : 1;
  for (int i = 0; i < NF; i++) { const Kind& f = FISH[i]; w[i] = (f.places >> s.place & 1) && (f.baits >> s.bait & 1) && lv + 1 >= f.level ? 10.0f / (1 + f.level * .28f) : 0; if (f.night && day < .3f) w[i] *= 1.8f; if (weather == 2 && f.look & 16) w[i] *= 1.4f; if (i >= 6 && castD < 14) w[i] *= .45f; if (i == 0) w[i] *= .8f; if (s.bait == BREAD) w[i] *= i < 3 ? 1 : .4f; if (i == GOLD) w[i] = .05f; if (i == STURGEON) w[i] *= .4f; sum += w[i]; }
  junk = -1; fishK = 1; if (random(100) < 5 && s.bait != SPINNER) { junk = random(5); fishK = 2; fishW = .4f; } else { float r = rnd(0, sum); for (int i = 0; i < NF; i++) if ((r -= w[i]) <= 0 && w[i] > 0) { fishK = i; break; } const Kind& f = FISH[fishK]; const float q = min(1.0f, powf(rnd(0, 1), 2.6f - min(1.0f, lv * .08f)) + min(.12f, castD * .002f)); fishW = f.lo + (f.hi - f.lo) * q; }
  biteT = rnd(3.5f, 11) / (dusk * (weather == 1 || weather == 2 ? 1.3f : 1)) * (s.bait == BREAD ? 1.5f : 1); if (online) biteT *= .7f; biteStep = 0; stepT = 0; hooked = false;
}
static void cast() { castD = 5 + power * (13 + s.rod * 8.5f); if (castD > 58) castD = 58; castYaw = yaw; fl = {gSin(castYaw) * castD, 0, gCos(castYaw) * castD}; flyT = 0; go(FLY); swing = -.5f; audioTone(900, 20); audioTone(1300, 30); audioTone(1700, 40); if (!online) s.hour = fmodf(s.hour + .12f, 24); }
static void spendBait() { if (s.bait != BREAD && s.baits[s.bait]) { s.baits[s.bait]--; if (!s.baits[s.bait]) { talk("No more bait. Bread then."); s.bait = BREAD; } } }
static void backToAim() { go(AIM); hooked = false; dipY = dipV = tens = over = slack = 0; zoom = 75; }
static void strike() {                                        // підсікли
  if (biteStep >= 2) { hooked = true; dist = castD; fAng = castYaw; stam = 1; tens = .3f; over = slack = 0; phase = 1; phaseT = 1.4f; side = random(2) ? 1 : -1; jumpT = 0; go(FIGHT); splash(fl.x, fl.z, 1); audioTone(520, 40); audioTone(780, 60); vibroGame(60); gShake(2); }
  else if (biteStep == 1 && random(100) < 25) { biteStep = 2; strike(); } else { const bool early = biteStep == 1; spendBait(); talk(early ? "Too early! It ran away" : "Nothing there"); splash(fl.x, fl.z, .5f); buzTone(200, 40); backToAim(); }
}
static void fail(int why) { failWhy = why; got = 0; hooked = false; gShake(5); vibroGame(90); ledFlash(255, 0, 0, 200); if (why == 0) { s.lineC[s.line] = max(5, s.lineC[s.line] - 14); spendBait(); talk("SNAP! The line is gone"); audioTone(1800, 25); audioTone(300, 90); } else if (why == 1) { s.rodC[s.rod] = s.rod ? max(0, s.rodC[s.rod] - 45) : 100; spendBait(); talk(s.rod ? "CRACK! The rod broke" : "Crack. Cut a new stick"); audioTone(160, 60); audioTone(90, 160); } else { talk("Slack line: it got off"); audioTone(400, 40); audioTone(250, 80); } save(); backToAim(); }
static void landed() {
  got = 1; isNew = rec = lvUp = false; const int l0 = level(); if (junk >= 0) { s.xp += 3; } else { const uint16_t w = (uint16_t)max(1.0f, fishW * 100); isNew = !s.cnt[fishK]; if (s.cnt[fishK] < 65000) s.cnt[fishK]++; if (w > s.best[fishK]) { rec = !isNew; s.best[fishK] = w; } s.caught++; s.xp += (uint32_t)(6 + 9 * sqrtf(fishW) * (1 + FISH[fishK].level * .18f)) + (isNew ? 25 : 0) + (fishK == STURGEON ? 120 : 0); if (online) { myN++; myW += fishW; myEvt++; myLast = fishK; myLastW = w; } }
  lvUp = level() > l0; s.rodC[s.rod] = max(0, s.rodC[s.rod] - 1 - (int)(fishW / ROD[s.rod].v * 4)); s.reelC[s.reel] = max(5, s.reelC[s.reel] - 1); s.lineC[s.line] = max(5, s.lineC[s.line] - 1 - (int)(fishW / LINE[s.line].v * 5)); if (!s.rod) s.rodC[0] = 100; spendBait(); save(); go(LAND);
  audioTone(523, 70); audioTone(659, 70); audioTone(784, 70); audioTone(1047, 160); if (rec || isNew) { audioTone(1319, 90); audioTone(1568, 200); } ledFlash(0, 255, 120, 500);
}
static int coinsFor(int k, float w) { return k == STURGEON ? 0 : max(1, (int)(w * FISH[k].price + .5f)); }
static void waiting(float dt) {
  static const float DEEPC[5] = {.35f, .1f, .15f, 1, .8f}; const Kind& f = FISH[fishK]; float to = 0, lie = 0; stepT += dt;
  if (s.bait == SPINNER) {                                    // блешня: риба береться лише за рухому
    const bool r = keyDown(BTN_A); retr += ((r ? 1 : 0) - retr) * min(1.0f, dt * 5); crank += retr * dt * 11; const float v = retr * (2.0f + REEL[s.reel].v * 1.1f); castD -= v * dt; fl = {gSin(castYaw) * castD, 0, gCos(castYaw) * castD}; if (r && fmodf(stT, .16f) < dt) buzTone(700, 3); if (fmodf(stT, .5f) < dt && retr > .3f) splash(fl.x, fl.z, .25f); if (r && biteStep == 0) biteT -= dt * 1.7f;
    if (castD < 3.5f) { talk("Empty. Cast again"); backToAim(); return; } if (biteT <= 0 && biteStep == 0) { biteStep = 2; stepT = 0; audioTone(300, 30); vibroGame(40); splash(fl.x, fl.z, .8f); } if (biteStep == 2) { to = 1; bend = .5f; if (keyPressed(BTN_A) || keyPressed(BTN_UP)) { strike(); return; } if (stepT > 1.1f) { talk("It spat the spinner out"); biteStep = 0; biteT = rnd(3, 7); } } else bend = retr * .25f; dipY += (to - dipY) * min(1.0f, dt * 12); return;
  }
  if (biteStep == 0) { if ((biteT -= dt) <= 0) { biteStep = 1; stepT = 0; phase = 2 + random(4); } else if (fmodf(stT, 9) < dt && stT > 5 && random(3) == 0) { static const char* const J[] = {"The float looks at you", "A frog disagrees", "It bit here yesterday", "Somebody grills nearby", "Mosquitoes: 7, you: 0", "Shh... they can hear", "The worm waves goodbye", "Perfect weather to wait"}; talk(J[random(8)]); } }
  else if (biteStep == 1) {                                   // проба: кожна риба по-своєму
    const float q = stepT; if (f.bite == PECK) to = gSin(q * 17) > .2f ? .45f : 0; else if (f.bite == LIFT) lie = min(1.0f, q); else if (f.bite == DRAG) { to = .2f * fabsf(gSin(q * 5)); castYaw += side * dt * .02f; } else to = gSin(q * 8) > .6f ? .3f : 0; if (fmodf(q, .37f) < dt) { splash(fl.x, fl.z, .35f); buzTone(420, 6); }
    if (q > .5f + phase * .22f) { biteStep = 2; stepT = 0; side = random(2) ? 1 : -1; vibroGame(30); audioTone(260, 25); splash(fl.x, fl.z, .7f); }
  } else { const float win = f.bite == GRAB ? .95f : f.bite == PECK ? 1.05f : 1.5f; if (f.bite == DRAG) { castYaw += side * dt * .05f; to = min(1.0f, stepT * 1.6f); } else if (f.bite == LIFT) lie = 1; else if (f.bite == SINK) to = min(1.0f, stepT * 1.1f); else to = 1; if (stepT > win) { spendBait(); talk("It ate the bait and left"); backToAim(); return; } }
  fl = {gSin(castYaw) * castD, 0, gCos(castYaw) * castD}; (void)DEEPC; dipV += ((to - dipY) * 160 - dipV * 15) * dt; dipY += dipV * dt; slack = lie; bend += (0 - bend) * min(1.0f, dt * 5);
  if (keyPressed(BTN_A)) strike(); else if (keyPressed(BTN_B)) { backToAim(); audioEvent(SND_BACK); }
}
static void fight(float dt) {
  const Kind& f = FISH[fishK]; const float g = grip(), power_ = junk >= 0 ? .25f : (.45f + powf(fishW, .82f)) * f.pull / g; const bool reel = keyDown(BTN_A), give = keyDown(BTN_DOWN); tiltTo = (keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0); tilt += (tiltTo - tilt) * min(1.0f, dt * 7);
  if ((phaseT -= dt) <= 0) { const int r = random(100); const float tired = 1 - stam; if (phase == 1) { phase = 0; phaseT = rnd(.9f, 1.8f) + tired * 1.6f; } else if (r < 18 && fishW > .25f && junk < 0 && (f.look & 16 || fishK >= 6 || fishK == 3)) { phase = 2; phaseT = 1.1f; jumpT = .001f; audioTone(200, 20); splash(gSin(fAng) * dist, gCos(fAng) * dist, 1); } else { phase = 1; phaseT = rnd(.8f, 2.2f) * (.4f + stam); side = random(2) ? 1 : -1; audioTone(330, 12); } }      // 0 відпочиває, 1 тікає, 2 стрибає
  const float vigor = .25f + .75f * stam, force = junk >= 0 ? .5f : phase == 1 ? 1.15f : phase == 2 ? .8f : .35f, wrong = phase == 1 ? (tiltTo == side ? .35f : tiltTo == -side ? -.18f : .08f) : 0;
  float to = power_ * vigor * force * (1 + wrong) + (reel ? .24f + power_ * .32f * vigor : 0) + (phase == 2 && reel ? .55f : 0); if (give) to *= .3f; else if (!reel) to *= .72f; tens += (to - tens) * min(1.0f, dt * 4.5f);
  if (reel) { const float v = REEL[s.reel].v * (.5f + .5f * s.reelC[s.reel] / 100) * 3.1f * max(.06f, 1.05f - tens); dist -= v * dt; crank += v * dt * 5; if (fmodf(stT, .11f) < dt) buzTone(tens > .85f ? 1500 : 800, 4); } if (!reel || tens > .8f || give) { const float out = (phase == 1 ? f.run * 2.6f : phase == 2 ? 1 : .15f) * vigor * (give ? 1.6f : reel ? .35f : 1); dist += out * dt; if (phase == 1 && fmodf(stT, .07f) < dt) buzTone(1100, 3); }
  dist = min(dist, 75.0f); fAng = constrain(fAng + (phase == 1 ? side * f.run * .16f : 0) * vigor * dt - tilt * .1f * dt, -.95f, .95f); stam = max(0.0f, stam - dt * (.018f + tens * .055f + (wrong < 0 ? .06f : 0)) * (junk >= 0 ? 4 : 1.7f / (1 + power_ * .8f)));
  if (jumpT > 0) { jumpT += dt; if (jumpT > .85f) { jumpT = 0; splash(gSin(fAng) * dist, gCos(fAng) * dist, 1.2f); audioTone(140, 40); audioTone(90, 50); } } if (fmodf(stT, .45f) < dt) splash(gSin(fAng) * dist, gCos(fAng) * dist, .3f + .5f * vigor * (phase == 1));
  over = tens > 1 ? over + dt * (1 + (tens - 1) * 3) : max(0.0f, over - dt * 1.5f); slack = tens < .07f ? slack + dt : 0; bend += (min(1.0f, tens * .9f) - bend) * min(1.0f, dt * 9); if (tens > .9f) ledFlash(255, 60, 0, 60);
  if (over > 1.1f) { const float r = ROD[s.rod].v * (.45f + .55f * s.rodC[s.rod] / 100), l = LINE[s.line].v * (.45f + .55f * s.lineC[s.line] / 100); fail(r < l * .9f ? 1 : 0); return; } if (slack > 2.4f) { fail(2); return; } if (dist > 74) { fail(0); return; }
  if (dist < 2.6f) landed();
}

// ── Кадр на березі ───────────────────────────────────────────────────────────
static void view(float dt) {
  const float want = st == FIGHT ? fAng * .85f : st == WAIT || st == FLY ? castYaw : yaw, far_ = st == FIGHT ? dist : st == WAIT ? castD : st == FLY ? castD * flyT : 8, z = 75 * (1 + constrain((far_ - 9) / 26, 0.0f, 1.7f)); static float vy = 0; vy += (want - vy) * min(1.0f, dt * 6); if (st == AIM || st == POWER) vy = yaw; zoom += (z - zoom) * min(1.0f, dt * 3);
  const float pitch = -.13f - .10f * (75 / zoom) + (st == FIGHT ? .03f : 0); r3::fog(weather == 3 ? 5 : 60, weather == 3 ? 40 : 95, weather == 3 ? 130 : (int)(30 + 90 * day)); r3::light({-sunA, -.8f, day > .1f ? .5f : -.3f}, .3f + .25f * day, .3f + .4f * day); clouds(2); r3::camera({0, 1.7f, -.3f}, vy, pitch, 0, zoom); r3::begin(); scenery(true);
  if (online && youOk) { r3::box({-3.1f, .3f, 5.6f}, {.8f, .06f, 1}, 0, 255, 1); man({-3.1f, .36f, 5.6f}, you.yawQ / 100.0f, .9f - you.bendQ / 700.0f, 255); const float d = you.distQ / 3.0f, a = you.yawQ / 100.0f; if (you.st >= FLY && you.st <= FIGHT) r3::ball({-3.1f + gSin(a) * d, .1f, 5.6f + gCos(a) * d}, .18f, 255, 6); }
  const V3 fp = {gSin(fAng) * dist, 0, gCos(fAng) * dist}; if (st == FIGHT && junk < 0) { const float L = powf(fishW, .333f) * .42f / max(.3f, powf(FISH[fishK].h, .5f)) * 1.35f; if (jumpT > 0) { const float q = jumpT / .85f; fishDraw(fishK, fp + V3{0, 4 * q * (1 - q) * (1.0f + L * .5f), 0}, r3::rot(side * 1.4f, 1.0f - q * 2.1f, .5f), L * 1.3f, T * 24, .5f); } else if (dist < 14 || phase == 1) fishDraw(fishK, fp + V3{0, -.16f * L, 0}, r3::rot(side * (phase == 1 ? 1.2f : 2.6f), 0, .15f), L * 1.2f, T * (phase == 1 ? 18 : 8), .35f); }
  r3::floorRows(0, waterRow); r3::skyRows(skyRow); r3::show(); rain();
  float x = 64, y = 64, zz; const float bob = gSin(T * 2.1f) * .02f; if (st == FLY) { const float k = min(1.0f, flyT), H = 1.5f + castD * .16f; const V3 p = {fl.x * k, 1.7f * (1 - k) + 4 * k * (1 - k) * H, fl.z * k}; r3::project(p, x, y, zz); rodDraw(x, y, true, -6); u8g2.setDrawColor(1); u8g2.drawDisc((int)x, (int)y, 1); }
  else if (st == WAIT) { r3::project({fl.x, bob, fl.z}, x, y, zz); rodDraw(x, y - 3, true, 9 * (1 - min(1.0f, bend * 2))); if (s.bait == SPINNER) { if (biteStep < 2) { u8g2.setDrawColor(2); u8g2.drawBox((int)x - 1, (int)y - 1, 3, 2); u8g2.setDrawColor(1); } } else floatDraw(x, y, constrain(dipY, 0.0f, 1.0f), slack, max(5, (int)(zoom * .9f / zz * 3.2f))); if (biteStep == 2 && s.bait == SPINNER) { const int r = (int)(stepT * 20) % 8; u8g2.setDrawColor(2); u8g2.drawCircle((int)x, (int)y, r + 2); u8g2.setDrawColor(1); } }
  else if (st == FIGHT) {
    r3::project(fp, x, y, zz); { const int X = (int)x, Y = (int)y, r = max(3, (int)(zoom * .8f / zz)) + (phase == 1 ? 2 : 0); u8g2.setDrawColor(1); for (int k = 0; k < 2; k++) { const int q = r + ((int)(T * (phase == 1 ? 14 : 6)) + k * 3) % 6; u8g2.drawHLine(X - q, Y + k, 3); u8g2.drawHLine(X + q - 2, Y + k, 3); } if (phase == 1) for (int k = 0; k < 7; k++) { const float t = fmodf(T * 2.2f + k * .29f, 1), v = (r3::hash(k, (int)(T * 2.2f + k * .29f)) - .5f) * 2; u8g2.drawPixel(X + (int)(v * r * (1 + t) * 1.2f), Y - (int)(t * (1 - t) * 4 * (r + 5))); } }      // бурун там, де риба
    r3::project(fp + V3{0, jumpT > 0 ? 3.4f * (jumpT / .85f) * (1 - jumpT / .85f) : .02f, 0}, x, y, zz); rodDraw(x, y, true, max(0.0f, 10 * (1 - tens * 1.6f))); }
  else { rodDraw(rx + 1, ry + 14, false, 0); u8g2.setDrawColor(2); const float sw = gSin(T * 2) * 2; u8g2.drawLine((int)rx, (int)ry, (int)(rx + sw), (int)ry + 13); u8g2.setDrawColor(1); u8g2.drawBox((int)(rx + sw) - 1, (int)ry + 13, 3, 4); }
}
static void meter() {                                         // натяг дугою, сили риби, відстань
  const int X = 18, Y = 60, R = 15; u8g2.setDrawColor(0); u8g2.drawDisc(X, Y, R + 3, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); u8g2.drawBox(X - R - 3, Y, 2 * R + 7, 4); u8g2.setDrawColor(1); for (int i = 0; i <= 24; i++) { const float a = 3.1416f * (1 - i / 24.0f), c = gCos(a), q = gSin(a); const bool red = i > 18; for (int r = R - (red ? 3 : 1); r <= R; r++) if (!red || ((int)(T * 10) & 1) || tens < .9f) u8g2.drawPixel((int)roundf(X + c * r), (int)roundf(Y - q * r)); }
  const float a = 3.1416f * (1 - constrain(tens * .77f + gSin(T * 40) * (tens > .85f ? .02f : 0), 0.0f, 1.0f)); u8g2.drawLine(X, Y, (int)roundf(X + gCos(a) * (R - 3)), (int)roundf(Y - gSin(a) * (R - 3))); u8g2.drawDisc(X, Y, 1); u8g2.setDrawColor(0); u8g2.drawBox(37, 55, 44, 9); u8g2.setDrawColor(1); u8g2.drawFrame(38, 59, 30, 4); u8g2.drawBox(38, 59, (int)(30 * stam), 4); char b[14]; snprintf(b, sizeof b, "%dm", (int)dist); label(70, 63, b);
  if (phase == 1) { const int d = side, x = (d > 0 ? 114 : 14) + d * ((int)(T * 9) % 4); u8g2.setDrawColor(0); u8g2.drawBox(d > 0 ? 112 : 1, 25, 15, 13); u8g2.setDrawColor(1); u8g2.drawTriangle(x, 27, x, 36, x + d * 8, 31); }      // куди тягне
}
static void landScreen(float dt) {
  static float spin = 0; spin += dt; r3::camera({0, .1f, -3.3f}, 0, .02f, 0, 100); r3::light({-.5f, -.7f, .6f}, .42f, .72f); r3::fog(50, 90, 0); r3::begin(); const float in = easeOutBack(min(1.0f, stT * 1.8f));
  if (junk < 0) fishDraw(fishK, {-.05f, .52f + (1 - in) * -3, 0}, r3::rot(1.5708f + gSin(spin * .8f) * .55f, gSin(spin * 1.7f) * .10f, .05f), min(2.4f, .74f / FISH[fishK].h), spin * 9, .3f + .4f * max(0.0f, 1 - stT * .5f)); else { const V3 c = {0, .6f + (1 - in) * -3, 0}; if (junk == 0) { r3::box(c + V3{0, .1f, 0}, {.25f, .55f, .25f}, spin, 170, 1); r3::box(c + V3{gSin(spin + 1.57f) * .3f, -.45f, gCos(spin + 1.57f) * .3f}, {.55f, .16f, .25f}, spin, 120, 4); } else if (junk == 1) r3::limb(c + V3{gSin(spin) * .3f, -.45f, 0}, c + V3{-gSin(spin) * .3f, .45f, 0}, .42f, .42f, 220, 1); else if (junk == 2) { r3::box(c, {.35f, .65f, .07f}, spin, 90, 1); r3::box(c + V3{gSin(spin) * -.08f, .05f, gCos(spin) * -.08f}, {.28f, .5f, .01f}, spin, 255, 4); } else if (junk == 3) for (int i = 0; i < 12; i++) { const float a = i * .5236f, b = a + .5236f; auto q = [&](float t) { return c + V3{gCos(t) * .55f * gCos(spin), gSin(t) * .55f, gCos(t) * .55f * gSin(spin)}; }; r3::limb(q(a), q(b), .17f, .17f, i & 1 ? 150 : 90, 1 + (i & 1)); } else { r3::tri(c + V3{-.9f * gCos(spin), -.3f, .5f * gSin(spin)}, c + V3{.8f * gCos(spin), -.4f, -.4f * gSin(spin)}, c + V3{.3f * gCos(spin), .5f, 0}, 230, 1); } }
  r3::show(); for (int i = 0; i < 14; i++) { const float a = i * .449f + spin * .25f; if ((int)(T * 4 + i) % 3) u8g2.drawLine((int)(64 + gCos(a) * 58), (int)(20 + gSin(a) * 30), (int)(64 + gCos(a) * 66), (int)(20 + gSin(a) * 35)); }
  u8g2.setDrawColor(0); u8g2.drawBox(0, 38, 128, 26); u8g2.setDrawColor(1); u8g2.drawHLine(0, 38, 128); char b[40]; u8g2.setFont(UI_FONT); uiTextFit(3, 49, junk < 0 ? FISH[fishK].name : JUNK[junk], 74); u8g2.setFont(u8g2_font_4x6_tf);
  if (junk < 0) { if (fishW < 1) snprintf(b, sizeof b, "%d g", (int)(fishW * 1000)); else snprintf(b, sizeof b, "%.2f kg", fishW); u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(125 - u8g2.getStrWidth(b), 48, b); u8g2.setFont(u8g2_font_4x6_tf); if (isNew || rec) label(64, 7, isNew ? "NEW FISH!" : "NEW RECORD!", 1); if (lvUp) { snprintf(b, sizeof b, "LEVEL %d!", level()); label(125, 36, b, 2); } } uiTextRow(3, 56, junk < 0 ? FISH[fishK].note : JUNKN[junk], 122, true);
  if (junk >= 0) strcpy(b, "A: throw it back"); else if (fishK == STURGEON) strcpy(b, "A: let it go (Red Book)"); else snprintf(b, sizeof b, s.netN < 12 ? "A: keep, %d coins  B: let go" : "A: sell for %d  B: let go", coinsFor(fishK, fishW)); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(3, 63, b);
  if (stT > .7f && (keyPressed(BTN_A) || keyPressed(BTN_B))) { const bool keep = keyPressed(BTN_A) && junk < 0 && fishK != STURGEON; if (keep) { if (s.netN < 12) { s.net[s.netN].k = fishK; s.net[s.netN++].w = fishW; talk("Into the keepnet"); } else { s.coins += coinsFor(fishK, fishW); talk("Sold to a neighbour"); } } else if (junk < 0) { s.xp += 4 + (int)(fishW * 2); talk(fishK == STURGEON ? "Swim, dear" : "It says thanks"); } audioEvent(keep ? SND_SUCCESS : SND_BACK); keyConsumeAll(); save(); backToAim(); u8g2.startTransition(0, 260); }
}

// ── Карта ────────────────────────────────────────────────────────────────────
enum { N_SHOP = NP, N_BOOK, N_ONLINE, NODES }; static const int8_t NX[NODES] = {51, 74, 44, 100, 106, 19, 22, 78}, NY[NODES] = {45, 28, 18, 21, 47, 40, 21, 49}; static float mx = 51, my = 45;
static void river(int dr) { static const uint8_t P[][2] = {{40, 11}, {52, 22}, {66, 25}, {76, 33}, {88, 34}, {94, 44}, {112, 52}, {127, 58}}; for (int i = 0; i + 1 < 8; i++) for (int k = -dr; k <= dr; k++) { u8g2.drawLine(P[i][0], P[i][1] + k, P[i + 1][0], P[i + 1][1] + k); u8g2.drawLine(P[i][0] + k, P[i][1], P[i + 1][0] + k, P[i + 1][1]); } }
static void mapDraw() {
  char b[40]; u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); river(3); u8g2.setDrawColor(0); river(2); u8g2.setDrawColor(1); struct { int8_t x, y, a, b; } L[4] = {{51, 45, 8, 5}, {44, 16, 9, 5}, {101, 20, 15, 7}, {107, 49, 12, 5}}; for (auto& l : L) { u8g2.setDrawColor(0); u8g2.drawFilledEllipse(l.x, l.y, l.a, l.b); u8g2.setDrawColor(1); u8g2.drawEllipse(l.x, l.y, l.a, l.b); }
  for (int i = 0; i < 13; i++) { const float q = fmodf(T * 5 + i * 9.8f, 127); const int y = 12 + (int)(r3::hash(i, 3) * 44); (void)q; for (auto& l : L) { const int x = l.x - l.a + 3 + (int)fmodf(T * 3 + i * 7, l.a * 2 - 8), yy = l.y - 2 + i % 4; if (i < 4) u8g2.drawHLine(x, yy, 3); } (void)y; }      // брижі
  for (int i = 0; i < 26; i++) { const int x = 4 + (int)(r3::hash(i, 11) * 118), y = 13 + (int)(r3::hash(i, 12) * 40); bool wet = false; for (auto& l : L) wet |= abs(x - l.x) < l.a + 4 && abs(y - l.y) < l.b + 6; for (int k = 0; k < NODES; k++) wet |= abs(x - NX[k]) < 10 && abs(y - NY[k]) < 10; if (wet || (x > 48 && abs(y - (12 + (x - 40) * .52f)) < 9)) continue; u8g2.drawTriangle(x - 2, y + 2, x + 3, y + 2, x, y - 4); u8g2.drawPixel(x, y + 3); }      // ліс
  { const int x = 14, y = 35; u8g2.drawFrame(x, y, 11, 8); u8g2.drawTriangle(x - 2, y, x + 13, y, x + 5, y - 6); u8g2.setDrawColor(0); u8g2.drawBox(x + 4, y + 3, 3, 5); u8g2.setDrawColor(1); u8g2.drawFrame(x + 4, y + 3, 3, 5); } { const int x = 17, y = 17; u8g2.drawFrame(x, y, 11, 9); u8g2.drawVLine(x + 5, y, 9); u8g2.drawHLine(x + 2, y + 3, 2); u8g2.drawHLine(x + 7, y + 3, 2); u8g2.drawHLine(x + 2, y + 5, 2); u8g2.drawHLine(x + 7, y + 5, 2); } { const int x = 78, y = 49; u8g2.drawDisc(x - 4, y - 3, 1); u8g2.drawVLine(x - 4, y - 1, 5); u8g2.drawDisc(x + 4, y - 3, 1); u8g2.drawVLine(x + 4, y - 1, 5); const int r = 2 + (int)(T * 3) % 3; u8g2.drawCircle(x, y - 3, r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); }
  const int lv = level(); for (int i = 0; i < NP; i++) if (lv < PLACE[i].level) { u8g2.setDrawColor(0); u8g2.drawBox(NX[i] - 4, NY[i] - 4, 9, 9); u8g2.setDrawColor(1); u8g2.drawFrame(NX[i] - 3, NY[i] - 1, 7, 5); u8g2.drawCircle(NX[i], NY[i] - 1, 2, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); }
  const int bob = (int)(fabsf(gSin(T * 4)) * 3), X = (int)mx, Y = (int)my - 9 - bob; u8g2.setDrawColor(0); u8g2.drawDisc(X, Y, 5); u8g2.drawTriangle(X - 5, Y + 1, X + 5, Y + 1, X, Y + 9); u8g2.setDrawColor(1); u8g2.drawDisc(X, Y, 4); u8g2.drawTriangle(X - 3, Y + 2, X + 4, Y + 2, X, Y + 7); u8g2.setDrawColor(0); u8g2.drawDisc(X, Y, 1); u8g2.setDrawColor(1);
  u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 128, 9); u8g2.drawBox(0, 56, 128, 8); u8g2.setDrawColor(1); u8g2.drawHLine(0, 9, 128); u8g2.drawHLine(0, 56, 128); u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "Lv %d", lv); u8g2.drawStr(2, 7, b); const float q = (float)(s.xp - xpFor(lv)) / max<uint32_t>(1, xpFor(lv + 1) - xpFor(lv)); u8g2.drawFrame(26, 2, 40, 5); u8g2.drawBox(26, 2, (int)(40 * min(1.0f, q)), 5); shownCoins += (s.coins - shownCoins) * .15f; if (fabsf(s.coins - shownCoins) < 1) shownCoins = s.coins; snprintf(b, sizeof b, "%d", (int)shownCoins); u8g2.drawStr(118 - u8g2.getStrWidth(b), 7, b); u8g2.drawDisc(123, 4, 3); u8g2.setDrawColor(0); u8g2.drawVLine(123, 3, 3); u8g2.setDrawColor(1); if (s.netN) { snprintf(b, sizeof b, "net %d", s.netN); u8g2.drawStr(70, 7, b); }
  const char* n; char h[34] = ""; if (mapAt < NP) { n = PLACE[mapAt].name; if (lv < PLACE[mapAt].level) snprintf(h, sizeof h, "needs level %d", PLACE[mapAt].level); else if (PLACE[mapAt].ticket) snprintf(h, sizeof h, "ticket %d", PLACE[mapAt].ticket); else strlcpy(h, PLACE[mapAt].note, sizeof h); } else if (mapAt == N_SHOP) { n = "Fishing shop"; strcpy(h, "gear and repairs"); } else if (mapAt == N_BOOK) { n = "Fish book"; snprintf(h, sizeof h, "%u caught", (unsigned)s.caught); } else { n = "With a friend"; strcpy(h, "3 minute match"); } u8g2.drawStr(2, 63, n); u8g2.drawStr(126 - u8g2.getStrWidth(h), 63, h);
}
static bool pay(uint32_t c) { if (s.coins < c) { uiToast("Not enough coins"); audioEvent(SND_ERROR); return false; } s.coins -= c; return true; }
static bool world() { if (r3::open()) return true; uiToast("Not enough memory"); audioEvent(SND_ERROR); return false; }
static void arrive(int p) { s.place = p; sceneOn(p); weather = random(100) < 45 ? 0 : 1 + random(3); yaw = 0; backToAim(); u8g2.startTransition(0, 400); talk(PLACE[p].note); }
static void mapRun(float dt) {
  int d = -1; if (keyPressed(BTN_LEFT)) d = 0; else if (keyPressed(BTN_RIGHT)) d = 1; else if (keyPressed(BTN_UP)) d = 2; else if (keyPressed(BTN_DOWN)) d = 3;
  if (d >= 0) { int b = -1; float bs = 1e9f; for (int i = 0; i < NODES; i++) if (i != mapAt) { const float dx = NX[i] - NX[mapAt], dy = NY[i] - NY[mapAt], a = d == 0 ? -dx : d == 1 ? dx : d == 2 ? -dy : dy, c = d < 2 ? fabsf(dy) : fabsf(dx); if (a < 3) continue; const float k = a + c * 1.8f; if (k < bs) { bs = k; b = i; } } if (b >= 0) { mapAt = b; audioEvent(SND_NAV); } }      // найближчий у той бік
  mx += (NX[mapAt] - mx) * min(1.0f, dt * 9); my += (NY[mapAt] - my) * min(1.0f, dt * 9); mapDraw(); u8g2.sendBuffer(); if (keyPressed(BTN_B)) { audioEvent(SND_BACK); save(); r3::close(); go(TITLE); return; } if (!keyPressed(BTN_A)) return; keyConsume(BTN_A);
  if (mapAt < NP) { if (level() < PLACE[mapAt].level) { audioEvent(SND_ERROR); uiToast("Catch more fish first"); return; } if (!world() || (PLACE[mapAt].ticket && !pay(PLACE[mapAt].ticket))) return; audioEvent(SND_SELECT); arrive(mapAt); } else if (mapAt == N_SHOP) { audioEvent(SND_SELECT); u8g2.startTransition(1); go(SHOP); } else if (mapAt == N_BOOK) { if (!world()) return; audioEvent(SND_SELECT); u8g2.startTransition(1); go(BOOK); } else if (world()) { mpLobbyOpen(MPG_FISHING); go(LOBBY); }
}

// ── Магазин ──────────────────────────────────────────────────────────────────
static int tab = 0; static UiList sl; static const char* const TABS[] = {"Rods", "Reels", "Lines", "Bait", "Sell", "Repair"}; static const Gear* const G[4] = {ROD, REEL, LINE, BAIT}; static const uint8_t GN[4] = {6, 4, 6, 6};
static uint8_t& owned(int t) { return t == 0 ? s.rods : t == 1 ? s.reels : s.lines; } static uint8_t& inUse(int t) { return t == 0 ? s.rod : t == 1 ? s.reel : t == 2 ? s.line : s.bait; } static uint8_t& cond(int t) { return t == 0 ? s.rodC[s.rod] : t == 1 ? s.reelC[s.reel] : s.lineC[s.line]; }
static int fixCost(int t) { return t == 0 && !s.rod ? 0 : (int)ceilf((G[t][inUse(t)].price * .35f + 6) * (100 - cond(t)) / 100.0f); }
static void shopRow(int i, int y, bool sel, void*) {
  char r[16] = "", n2[34] = ""; const char* n = ""; u8g2.setFont(UI_FONT);
  if (tab < 4) { const Gear& g = G[tab][i]; n = g.name; const bool have = tab < 3 ? owned(tab) >> i & 1 : i == 0; if (tab == 3) { if (i == s.bait) strcpy(r, "on hook"); else if (i) snprintf(r, sizeof r, "%d", g.price); else strcpy(r, "free"); if (i) snprintf(n2, sizeof n2, "you have %d, %s", s.baits[i], g.note); else strlcpy(n2, g.note, sizeof n2); } else { if (have) strcpy(r, inUse(tab) == i ? "in use" : "yours"); else if (level() < g.level) snprintf(r, sizeof r, "Lv %d", g.level); else snprintf(r, sizeof r, "%d", g.price); if (tab == 1) snprintf(n2, sizeof n2, "speed x%.1f, %s", g.v, g.note); else if (tab == 0) snprintf(n2, sizeof n2, "%d kg, %s", (int)g.v, g.note); else strlcpy(n2, g.note, sizeof n2); } }
  else if (tab == 4) { if (i == 0) { int sum = 0; for (int k = 0; k < s.netN; k++) sum += coinsFor(s.net[k].k, s.net[k].w); n = s.netN ? "Sell everything" : "The net is empty"; snprintf(r, sizeof r, "%d", sum); strcpy(n2, s.netN ? "the cat is watching" : "bring some fish first"); } else { n = FISH[s.net[i - 1].k].name; snprintf(r, sizeof r, "%d", coinsFor(s.net[i - 1].k, s.net[i - 1].w)); snprintf(n2, sizeof n2, "%.2f kg", s.net[i - 1].w); } }
  else { static const char* const P[3] = {"Rod", "Reel", "Line"}; n = P[i]; snprintf(r, sizeof r, cond(i) < 100 ? "%d" : "fine", fixCost(i)); snprintf(n2, sizeof n2, "%s", G[i][inUse(i)].name); }
  uiTextRow(4, y + 8, n, tab == 5 ? 34 : 82, sel); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(r), y + 7, r); if (tab == 5) { u8g2.setDrawColor(sel ? 1 : 1); u8g2.drawFrame(42, y + 2, 50, 6); u8g2.drawBox(42, y + 2, cond(i) / 2, 6); } uiTextRow(4, y + 15, n2, 114, sel);
}
static void shopRun() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); save(); u8g2.startTransition(-1); go(MAP); return; } const int t = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (t) { tab = (tab + t + 6) % 6; sl = UiList(); audioEvent(SND_NAV); u8g2.startTransition(t, 200); }
  sl.count = tab < 4 ? GN[tab] : tab == 4 ? s.netN + 1 : 3; sl.top = 13; sl.rowH = 17; sl.visible = 3; sl.two = true; uiListInput(sl); const int i = sl.idx;
  if (keyPressed(BTN_A)) { keyConsume(BTN_A);
    if (tab < 3) { if (owned(tab) >> i & 1) { inUse(tab) = i; audioEvent(SND_SELECT); } else if (level() < G[tab][i].level) { audioEvent(SND_ERROR); uiToast("Your level is too low"); } else if (pay(G[tab][i].price)) { owned(tab) |= 1 << i; inUse(tab) = i; cond(tab) = 100; audioEvent(SND_SUCCESS); uiToast("Nice choice!", ICON_CHECK); } }
    else if (tab == 3) { if (i == BREAD || (s.baits[i] && s.bait != i)) { s.bait = i; audioEvent(SND_SELECT); } else if (level() < BAIT[i].level) { audioEvent(SND_ERROR); uiToast("Your level is too low"); } else if (pay(BAIT[i].price)) { s.baits[i] = min(990, s.baits[i] + (i == SPINNER ? 1 : 10)); s.bait = i; audioEvent(SND_SUCCESS); } }
    else if (tab == 4 && s.netN) { int sum = 0; for (int k = 0; k < s.netN; k++) if (!i || k == i - 1) sum += coinsFor(s.net[k].k, s.net[k].w); if (!i) s.netN = 0; else { for (int k = i - 1; k + 1 < s.netN; k++) s.net[k] = s.net[k + 1]; s.netN--; } s.coins += sum; char b[20]; snprintf(b, sizeof b, "+%d coins", sum); uiToast(b, ICON_CHECK); audioTone(1047, 50); audioTone(1319, 50); audioTone(1568, 90); }
    else if (tab == 5 && cond(i) < 100 && pay(fixCost(i))) { cond(i) = 100; audioEvent(SND_SUCCESS); uiToast("Good as new", ICON_CHECK); } save(); }
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_5x7_tf); char b[14]; snprintf(b, sizeof b, "< %s >", TABS[tab]); u8g2.drawStr(3, 9, b); snprintf(b, sizeof b, "%u", (unsigned)s.coins); u8g2.drawStr(116 - u8g2.getStrWidth(b), 9, b); u8g2.drawDisc(122, 5, 4); u8g2.setDrawColor(0); u8g2.drawVLine(122, 3, 5); u8g2.setDrawColor(1); u8g2.drawHLine(0, 11, 128); uiListDraw(sl, shopRow); u8g2.sendBuffer();
}
static void bookRun(float dt) {
  static int k = 0; static float a = 0, pop = 1; a += dt; pop = min(1.0f, pop + dt * 4); if (keyPressed(BTN_B)) { audioEvent(SND_BACK); u8g2.startTransition(-1); go(MAP); return; } const int d = keyRepeat(BTN_RIGHT) + keyRepeat(BTN_DOWN) - keyRepeat(BTN_LEFT) - keyRepeat(BTN_UP); if (d) { k = (k + d + NF) % NF; pop = .4f; audioEvent(SND_NAV); }
  const bool known = s.cnt[k]; r3::camera({0, .15f, -3.4f}, 0, .02f, 0, 100); r3::light({-.5f, -.7f, .6f}, known ? .42f : .16f, known ? .72f : .1f); r3::fog(50, 90, 0); r3::begin(); fishDraw(k, {0, .52f, 0}, r3::rot(1.5708f + gSin(a * .7f) * .7f, 0, 0), min(2.4f, .80f / FISH[k].h) * easeOutBack(pop), a * 7, .3f); r3::show(); char b[40]; u8g2.setDrawColor(0); u8g2.drawBox(0, 40, 128, 24); u8g2.setDrawColor(1); u8g2.drawHLine(0, 40, 128); u8g2.setFont(UI_FONT); u8g2.drawStr(3, 51, known ? FISH[k].name : "???"); u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "%d/%d", k + 1, NF); u8g2.drawStr(126 - u8g2.getStrWidth(b), 7, b);
  if (known) { snprintf(b, sizeof b, "best %.2f kg, x%d", s.best[k] / 100.0f, s.cnt[k]); u8g2.drawStr(126 - u8g2.getStrWidth(b), 50, b); } char p[60] = "lives in: "; for (int i = 0; i < NP; i++) if (FISH[k].places >> i & 1) { if (strlen(p) > 10) strlcat(p, ", ", sizeof p); static const char* const SH[NP] = {"pond", "river", "lake", "reservoir", "delta"}; strlcat(p, SH[i], sizeof p); } uiTextRow(3, 57, known ? FISH[k].note : "Not caught yet", 122, true); uiTextRow(3, 63, p, 122, true); u8g2.sendBuffer();
}
static void titleBack(float t, float) {
  T += .016f; if (!r3::open()) return; s.hour = 6.4f; sunSet(); if (!line || scene != 0) sceneOn(0); weather = 0; const float q = fmodf(t, 5.2f); static float lt = 0; if (q < lt) splash(2.4f, 9, 1.2f); lt = q; for (auto& r : ring) r.t += .016f; r3::fog(60, 95, 60); r3::light({.5f, -.8f, .5f}, .5f, .5f); r3::camera({0, 1.6f, 0}, gSin(t * .15f) * .1f, -.02f, 0, 80); r3::begin(); scenery(false); if (q < 1.1f) { const float k = q / 1.1f; fishDraw(6, {2.4f + k * .6f, 5.2f * k * (1 - k) - .3f, 9}, r3::rot(1.3f, 1.1f - k * 2.2f, .3f), 1.9f, t * 22, .5f); } r3::floorRows(0, waterRow); r3::skyRows(skyRow); r3::show();
}
static void leave() { if (online) { online = false; mpEnd(); } if (loaded) save(); r3::close(); free(line); line = nullptr; st = TITLE; }
static void resultRun() { const float yw = you.grams10 / 100.0f; char n[34]; snprintf(n, sizeof n, "you %.2f kg, friend %.2f kg", myW, yw); GAct a = gOver(myW > yw ? "YOU WIN" : myW < yw ? "FRIEND WINS" : "DRAW", (uint32_t)(myW * 1000), 0, false, n); if (a != G_NONE) { online = false; mpEnd(); s.hour = 7; save(); go(MAP); keyConsumeAll(); } }
void run() {
  load(); const float dt = gDt(); T += dt; stT += dt; sayT -= dt; swing += (0 - swing) * min(1.0f, dt * 6); for (auto& r : ring) r.t += dt;
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) backToAim(); else if (a == G_EXIT) { save(); if (online) { online = false; mpEnd(); } go(MAP); } return; }
  if (st == TITLE) { const float h = s.hour; GAct a = gTitle("FISHING", "13 fish, 5 places, 1 worm", 0, titleBack); s.hour = h; if (a == G_EXIT) { leave(); currentMode = MODE_GAMES; } else if (a == G_PLAY) { keyConsumeAll(); mapAt = s.place; mx = NX[mapAt]; my = NY[mapAt]; shownCoins = s.coins; go(MAP); } return; }
  if (st == MAP) { mapRun(dt); return; } if (st == SHOP) { shopRun(); return; } if (st == BOOK) { bookRun(dt); return; } if (st == RESULT) { resultRun(); return; }
  if (st == LOBBY) { const MpLobbyResult r = mpLobbyRun("Fishing match", host); if (r == MP_CANCEL) go(MAP); else if (r == MP_READY) { online = true; youOk = false; left = 180; myN = 0; myW = 0; myEvt = 0; memset(&you, 0, sizeof you); seed = random(256); s.place = 0; arrive(0); weather = seed % 3; s.hour = 7 + (seed >> 2) % 11; talk("3 minutes. Most kilos wins"); } return; }
  if (!online) s.hour = fmodf(s.hour + dt * .02f, 24); sunSet(); netStep(dt); if (st == MAP || st == RESULT) return;
#if defined(GAMEOS_EMU)
  if (st == AIM) if (const char* e = getenv("FISH_SHOW")) { junk = -1; fishK = atoi(e) % NF; fishW = (FISH[fishK].lo + FISH[fishK].hi) * .4f; if (const char* w = getenv("FISH_WX")) weather = atoi(w); if (const char* h = getenv("FISH_HOUR")) s.hour = atof(h); castD = 11; castYaw = 0; biteStep = 2; s.rod = 5; s.line = 5; s.rodC[5] = s.lineC[5] = 100; strike(); }
#endif
  if (st == LAND) { landScreen(dt); u8g2.sendBuffer(); ledFlashUpdate(); return; }
  if (st == AIM || st == POWER) {
    const float d = (keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0); yawTo += (d * .9f - yawTo) * min(1.0f, dt * 8); yaw = constrain(yaw + yawTo * dt, -.75f, .75f); tilt += (0 - tilt) * min(1.0f, dt * 6); bend += (.12f - bend) * min(1.0f, dt * 5);
    if (st == AIM) { if (keyPressed(BTN_B)) { if (online) { gPauseOpen(); return; } audioEvent(SND_BACK); save(); u8g2.startTransition(0, 300); go(MAP); return; } if (keyPressed(BTN_DOWN) || keyPressed(BTN_UP)) { const int q = keyPressed(BTN_DOWN) ? 1 : -1; for (int k = 0; k < NBAIT; k++) { s.bait = (s.bait + q + NBAIT) % NBAIT; if (s.bait == BREAD || s.baits[s.bait]) break; } audioEvent(SND_NAV); } if (keyPressed(BTN_A)) { if (s.rodC[s.rod] < 6) { talk("The rod is broken: shop"); audioEvent(SND_ERROR); } else { go(POWER); power = 0; } } }
    else { power = .5f - .5f * gCos(stT * 2.6f); swing = power * .5f; if (!keyDown(BTN_A)) { cast(); } }
  } else if (st == FLY) { flyT += dt / (.55f + castD * .013f); if (flyT >= 1) { splash(fl.x, fl.z, 1); audioTone(500, 15); audioTone(250, 25); dipY = 1; dipV = 0; chooseFish(); retr = 0; go(WAIT); } }
  else if (st == WAIT) waiting(dt); else if (st == FIGHT) { if (keyPressed(BTN_B)) { gPauseOpen(); return; } fight(dt); }
  if (st == LAND) return; view(dt); hud(); if (st == FIGHT) meter(); else if (st == POWER) { u8g2.setDrawColor(0); u8g2.drawBox(2, 24, 8, 36); u8g2.setDrawColor(1); u8g2.drawFrame(3, 25, 6, 34); const int h = (int)(32 * power); u8g2.drawBox(4, 58 - h, 4, h); } else if (st == AIM && stT > .6f) label(2, 62, sayT > 0 ? "hold A: cast" : "hold A: cast   v: bait   B: map"); else if (st == WAIT && s.bait == SPINNER && biteStep == 0) label(2, 62, "hold A: reel slowly");
  if (online) { char b[30]; snprintf(b, sizeof b, "%d:%02d  %.1f : %.1f kg", (int)max(0.0f, left) / 60, (int)max(0.0f, left) % 60, myW, you.grams10 / 100.0f); label(126, 62, b, 2); }
  gFxDraw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Fishing
void gameFishingReset() { Fishing::leave(); }
void gameFishingRun() { Fishing::run(); }
