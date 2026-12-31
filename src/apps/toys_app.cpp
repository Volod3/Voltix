// GameOS — «іграшки»: просто подивитись і потішитись (лише Ultra)
// ──────────────────────────────────────────────────────────────────────────────
// Matrix, Fireworks, Donut, Life, Fire, Aquarium, 8-ball, Plasma, Sketch, Fortune.
// ↑/↓ — вибір, A — відкрити; усередині A — головна дія, стрілки — своє для кожної, B — назад.
#include "../voltix.h"
#include "../system/board.h"
#include "../system/expmod.h"
#include "../system/audio.h"
#if HAS_PSRAM

static uint8_t* fb() { return u8g2.getBufferPtr(); }          // сторінки по 8 рядків: байт x + (y/8)·128, біт y&7
static inline void dot(int x, int y) { if ((unsigned)x < 128 && (unsigned)y < 64) fb()[(y >> 3) * 128 + x] |= 1 << (y & 7); }
static inline void undot(int x, int y) { if ((unsigned)x < 128 && (unsigned)y < 64) fb()[(y >> 3) * 128 + x] &= ~(1 << (y & 7)); }
static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
static inline void shade(int x, int y, int v) { if (v > BAYER[(y & 3) * 4 + (x & 3)] * 16 + 8) dot(x, y); }      // v 0…255
static float rnd(float a, float b) { return a + (b - a) * (random(10000) / 10000.0f); }
static uint32_t t0 = 0;                                        // коли іграшку відкрито
static float T() { return (millis() - t0) / 1000.0f; }

// Уся пам'ять іграшок — в одному блоці PSRAM, який живе, лише поки щось відкрито
struct Spark { float x, y, vx, vy, life; };
struct Fish { float x, y, v, ph; uint8_t kind; bool left; };
struct Mem {
  struct { float y, v; uint8_t len; } col[32]; uint8_t glyph[32][11];          // Matrix
  Spark sp[260]; struct { float x, y, vy, top; bool on; } rk[6];               // Fireworks
  float z[64 * 64]; uint8_t lum[64 * 64];                                      // Donut
  uint32_t a[64][4], b[64][4]; uint16_t age;                                   // Life
  uint8_t heat[66 * 66];                                                       // Fire
  Fish fish[7]; struct { float x, y, v; } bub[14]; struct { float x, y; bool on; } food[10];      // Aquarium
  uint8_t pic[1024];                                                           // Sketch
  uint8_t gr[1500][2], occ[1024], wal[1024]; Spark fl[110];                    // Sand, Snow globe
  uint8_t au[256]; float bnd[24], pk[24];                                      // Sound
};
static Mem* m = nullptr;

// ── Matrix ───────────────────────────────────────────────────────────────────
static float mSpeed = 1;
static void matrixInit() { for (auto& c : m->col) { c.y = rnd(-14, 8); c.v = rnd(5, 15); c.len = random(4, 10); } for (auto& r : m->glyph) for (uint8_t& g : r) g = random(33, 91); }
static void matrixRun() {
  if (keyPressed(BTN_UP)) mSpeed = min(3.0f, mSpeed * 1.4f); if (keyPressed(BTN_DOWN)) mSpeed = max(0.3f, mSpeed / 1.4f);
  if (keyPressed(BTN_A)) for (auto& c : m->col) { c.y = rnd(-6, 0); audioEvent(SND_KEY); }
  const float dt = uiDt(); u8g2.setFont(u8g2_font_4x6_tf); if (random(3) == 0) m->glyph[random(32)][random(11)] = random(33, 91);
  for (int x = 0; x < 32; x++) {
    auto& c = m->col[x]; int was = (int)floorf(c.y); c.y += c.v * mSpeed * dt; int head = (int)floorf(c.y); if (head != was && head >= 0 && head < 11) m->glyph[x][head] = random(33, 91); if (c.y - c.len > 11) { c.y = rnd(-8, -1); c.v = rnd(5, 15); c.len = random(4, 10); }
    for (int r = max(0, head - c.len); r <= head && r < 11; r++) {
      char s[2] = {(char)m->glyph[x][r], 0}; const int px = x * 4, py = r * 6; u8g2.drawStr(px, py + 5, s); const int d = head - r;
      if (!d) { u8g2.setDrawColor(2); u8g2.drawBox(px, py, 4, 6); u8g2.setDrawColor(1); }                      // голова — яскравий прямокутник
      else if (d > c.len / 2) for (int yy = 0; yy < 6; yy++) for (int xx = 0; xx < 4; xx++) if ((xx + yy + (d > c.len * 3 / 4 ? yy : 0)) & 1) undot(px + xx, py + yy);      // хвіст тане
    }
  }
}

// ── Fireworks ────────────────────────────────────────────────────────────────
static void launch() { for (auto& r : m->rk) if (!r.on) { r = {rnd(14, 114), 64, -rnd(62, 80), rnd(10, 30), true}; audioTone(300 + random(200), 30); return; } }
static void boom(float x, float y) {
  const int kind = random(4), n = kind == 0 ? 90 : 60; int k = 0;
  for (auto& s : m->sp) { if (s.life > 0) continue; float a = k * 6.283f / n, v = kind == 0 ? rnd(8, 34) : kind == 1 ? 28 : kind == 2 ? (k & 1 ? 32 : 17) : 26 * (0.55f + 0.45f * fabsf(sinf(a * 2.5f))); s = {x, y, cosf(a) * v, sinf(a) * v * 0.9f, rnd(1.1f, 2.0f)}; if (++k >= n) break; }
  audioTone(90 + random(60), 70); static const uint8_t C[5][3] = {{255, 60, 0}, {0, 200, 255}, {255, 0, 160}, {80, 255, 0}, {255, 200, 0}}; const uint8_t* c = C[random(5)]; ledFlash(c[0], c[1], c[2], 160);
}
static void fireworksInit() { for (auto& s : m->sp) s.life = 0; for (auto& r : m->rk) r.on = false; }
static void fireworksRun() {
  static float next = 0; const float dt = uiDt(); if (keyPressed(BTN_A)) launch(); next -= dt; if (next < 0) { next = rnd(0.35f, 1.1f); launch(); }
  for (auto& r : m->rk) if (r.on) { r.y += r.vy * dt; r.vy += 22 * dt; dot((int)r.x, (int)r.y); dot((int)r.x, (int)r.y + 1); if (random(2)) dot((int)r.x + random(-1, 2), (int)r.y + 3 + random(3)); if (r.y < r.top || r.vy > -8) { r.on = false; boom(r.x, r.y); } }
  for (auto& s : m->sp) if (s.life > 0) { s.life -= dt; const float drag = 1 - 1.3f * dt; s.vx *= drag; s.vy = s.vy * drag + 16 * dt; s.x += s.vx * dt; s.y += s.vy * dt; if (s.life < 0.45f && random(3)) continue; dot((int)s.x, (int)s.y); if (s.life > 0.6f) for (int q = 1; q < 4; q++) dot((int)(s.x - s.vx * 0.035f * q), (int)(s.y - s.vy * 0.035f * q)); }
  for (int x = 0; x < 128; x++) { int h = 3 + ((x / 9 * 37) % 7) + (x % 9 == 0 ? -2 : 0); for (int y = 64 - h; y < 64; y++) dot(x, y); if (x % 9 == 4 && h > 6) undot(x, 64 - h + 2 + (x / 9 & 1)); }      // нічне місто
}

// ── Donut ────────────────────────────────────────────────────────────────────
static float dA = 1, dB = 0, dvA = 0.9f, dvB = 0.5f; static int dShape = 0;
static void donutInit() { dA = 1; dB = 0; dvA = 0.9f; dvB = 0.5f; }
static void donutRun() {
  const float dt = uiDt(); if (keyDown(BTN_UP)) dvA -= 4 * dt; if (keyDown(BTN_DOWN)) dvA += 4 * dt; if (keyDown(BTN_LEFT)) dvB -= 4 * dt; if (keyDown(BTN_RIGHT)) dvB += 4 * dt; if (keyPressed(BTN_A)) { dShape = (dShape + 1) % 3; audioEvent(SND_SELECT); }
  dvA += (copysignf(0.9f, dvA) - dvA) * 0.6f * dt; dvB += (copysignf(0.5f, dvB) - dvB) * 0.6f * dt; dA += dvA * dt; dB += dvB * dt; memset(m->z, 0, sizeof m->z); memset(m->lum, 0, sizeof m->lum);
  const float cA = cosf(dA), sA = sinf(dA), cB = cosf(dB), sB = sinf(dB); const int NT = 44, NP = 168; static float ct[44], st[44], cp[168], sp[168]; static bool ok = false; if (!ok) { ok = true; for (int i = 0; i < NT; i++) { ct[i] = cosf(i * 6.2832f / NT); st[i] = sinf(i * 6.2832f / NT); } for (int i = 0; i < NP; i++) { cp[i] = cosf(i * 6.2832f / NP); sp[i] = sinf(i * 6.2832f / NP); } }
  for (int i = 0; i < NT; i++) for (int j = 0; j < NP; j++) {
    float R = 2.0f, r = 0.95f, nx = ct[i], ny = st[i]; if (dShape == 1) { R = 1.85f + 0.55f * cp[(j * 3) % NP]; r = 0.62f; } else if (dShape == 2) r = 0.62f + 0.32f * fabsf(sp[(j * 2 + j / 2) % NP]);      // бублик, трилисник, намисто
    const float cx = R + r * nx, cy = r * ny + (dShape == 1 ? 0.7f * sp[(j * 3) % NP] : 0), x = cx * (cB * cp[j] + sA * sB * sp[j]) - cy * cA * sB, y = cx * (sB * cp[j] - sA * cB * sp[j]) + cy * cA * cB, zi = 1 / (7.0f + cA * cx * sp[j] + cy * sA);
    const int X = 32 + (int)(66 * zi * x), Y = 32 - (int)(66 * zi * y); if ((unsigned)X > 63 || (unsigned)Y > 63) continue; const int q = Y * 64 + X; if (zi <= m->z[q]) continue; m->z[q] = zi;
    const float L = cp[j] * nx * sB - cA * nx * sp[j] - sA * ny + cB * (cA * ny - nx * sA * sp[j]); m->lum[q] = (uint8_t)constrain(40 + L * 150, 26.0f, 255.0f);
  }
  for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { int v = m->lum[y * 64 + x]; if (!v && x && x < 63 && m->lum[y * 64 + x - 1] && m->lum[y * 64 + x + 1]) v = m->lum[y * 64 + x - 1]; if (v) shade(x + 32, y, v); }
  for (int i = 0; i < 14; i++) { int x = (i * 53 + 11) % 128, y = (i * 29 + 7) % 64; if ((x < 30 || x > 98) && ((millis() / 300 + i * 3) & 7)) dot(x, y); }
}

// ── Life ─────────────────────────────────────────────────────────────────────
// Гра «Життя» на всіх 8192 клітинках: рядок — чотири 32-бітні слова, сусіди додаються порозрядно, 32 клітинки за раз
static uint32_t lifeT = 0; static int lifeGap = 60; static bool lifeStop = false;
static void lifeInit() { for (auto& r : m->a) for (uint32_t& w : r) w = esp_random() & esp_random(); m->age = 0; lifeStop = false; }
static void lifeStep() {
  for (int y = 0; y < 64; y++) { const uint32_t *u = m->a[(y + 63) & 63], *c = m->a[y], *d = m->a[(y + 1) & 63];
    for (int k = 0; k < 4; k++) {
      auto L = [&](const uint32_t* r) { return r[k] << 1 | r[(k + 3) & 3] >> 31; }; auto R = [&](const uint32_t* r) { return r[k] >> 1 | r[(k + 1) & 3] << 31; };
      const uint32_t n[8] = {L(u), u[k], R(u), L(c), R(c), L(d), d[k], R(d)}; uint32_t s0 = 0, s1 = 0, s2 = 0; for (uint32_t v : n) { uint32_t c0 = s0 & v; s0 ^= v; uint32_t c1 = s1 & c0; s1 ^= c0; s2 |= c1; } m->b[y][k] = s1 & ~s2 & (s0 | c[k]);
    } }
  memcpy(m->a, m->b, sizeof m->a); m->age++;
}
static void lifeRun() {
  if (keyPressed(BTN_A)) { lifeInit(); audioEvent(SND_SELECT); } if (keyPressed(BTN_UP)) lifeGap = max(15, lifeGap / 2); if (keyPressed(BTN_DOWN)) lifeGap = min(500, lifeGap * 2); if (keyPressed(BTN_LEFT)) lifeStop = !lifeStop; if (keyPressed(BTN_RIGHT)) { lifeStop = true; lifeStep(); }
  if (!lifeStop && millis() - lifeT > (uint32_t)lifeGap) { lifeT = millis(); lifeStep(); if (m->age % 400 == 0) for (int i = 0; i < 40; i++) m->a[random(64)][random(4)] ^= 1u << random(32); }      // щоб ніколи не завмирало зовсім
  uint8_t* o = fb(); for (int p = 0; p < 8; p++) for (int x = 0; x < 128; x++) { uint8_t v = 0; for (int b = 0; b < 8; b++) v |= (m->a[p * 8 + b][x >> 5] >> (x & 31) & 1) << b; o[p * 128 + x] = v; }
}

// ── Fire ─────────────────────────────────────────────────────────────────────
static float wind = 0, blow = 0; static uint32_t fireT = 0;
static uint32_t fseed = 2463534242u; static inline uint32_t fr() { fseed ^= fseed << 13; fseed ^= fseed >> 17; fseed ^= fseed << 5; return fseed; }
static void fireInit() { memset(m->heat, 0, sizeof m->heat); wind = blow = 0; }
static void fireRun() {
  const float dt = uiDt(); if (keyPressed(BTN_A)) { blow = 1; audioEvent(SND_KEY); } blow = max(0.0f, blow - 0.6f * dt); float want = keyDown(BTN_LEFT) ? -1.6f : keyDown(BTN_RIGHT) ? 1.6f : sinf(T() * 0.7f) * 0.16f; animTo(wind, want, 0.06f);
  if (millis() - fireT > 28) { fireT = millis(); uint8_t* h = m->heat; const int W = 66;
    for (int x = 0; x < W; x++) { const float e = min(1.0f, min(x, W - 1 - x) / 14.0f); h[64 * W + x] = h[65 * W + x] = (uint8_t)((110 + fr() % 146) * e * (0.8f + 0.2f * sinf(x * 0.5f + T() * 4))); }
    const int wq = (int)((wind + 8) * 256) + 128 - 154, cool = blow > 0 ? 3 : 6;      // зсув вітру в 1/256 точки: без дробових чисел і без повільного апаратного random()
    for (int y = 0; y < 64; y++) for (int x = 1; x < W - 1; x++) { const uint32_t q = fr(); const int sx = constrain(x - (((wq + (int)((q & 1023) * 308 >> 10)) >> 8) - 8), 1, W - 2); int v = (h[(y + 1) * W + sx - 1] + h[(y + 1) * W + sx] * 2 + h[(y + 1) * W + sx + 1] + h[(y + 2 > 65 ? 65 : y + 2) * W + sx] * 2) / 6 - (int)((q >> 10 & 1023) * cool >> 10); h[y * W + x] = max(0, v); } }
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) { int v = m->heat[y * 66 + 1 + x / 2]; v = v * v / 110; shade(x, y, min(255, v)); }
  u8g2.setDrawColor(0); u8g2.drawBox(30, 60, 68, 4); u8g2.setDrawColor(1); u8g2.drawRBox(34, 59, 34, 5, 2); u8g2.drawRBox(58, 60, 36, 4, 1);
}

// ── Aquarium ─────────────────────────────────────────────────────────────────
static const char* const FISH[4][7] = {
  {"......###...", "#...######..", "##.######.#.", "############", "##.########.", "#...######..", "......##...."},
  {"..........", ".....###..", "#..####.#.", "#########.", "#..#####..", ".....##...", ".........."},
  {"....##.....", "#..#.#.##..", "##.#.#.#.#.", "###.#.#.###", "##.#.#.###.", "#..#.#.##..", "....##....."},
  {"......", "......", "#.###.", "###.##", "#.###.", "......", "......"}};
static void aquaInit() { for (auto& f : m->fish) f = {rnd(5, 110), rnd(8, 46), rnd(6, 16), rnd(0, 6), (uint8_t)random(4), (bool)random(2)}; for (auto& b : m->bub) b = {rnd(0, 128), rnd(0, 64), rnd(8, 20)}; for (auto& f : m->food) f.on = false; }
static void aquaRun() {
  const float dt = uiDt(), t = T(); if (keyPressed(BTN_A)) { float x = rnd(25, 100); int n = 0; for (auto& f : m->food) if (!f.on && n++ < 4) f = {x + rnd(-10, 10), 3, true}; audioTone(1200, 20); }
  for (int x = 0; x < 128; x++) { int y = 2 + (int)roundf(sinf(x * 0.12f + t * 1.7f) * 1.2f); dot(x, y); if ((x + (int)(t * 6)) % 11 < 3) dot(x, y + 2); int g = 61 - (int)(1.6f * sinf(x * 0.09f) + 1.2f * sinf(x * 0.23f)); dot(x, g); for (int q = g + 1; q < 64; q++) if ((x * 7 + q * 3) % 5 == 0) dot(x, q); }
  for (int k = 0; k < 5; k++) { const int x0 = 9 + k * 27, h = 14 + k * 7 % 12; for (int q = 0; q < h; q++) { int x = x0 + (int)roundf(sinf(t * 1.4f + q * 0.28f + k) * q * 0.16f); dot(x, 61 - q); if (q % 4 == 2) dot(x + (q % 8 == 2 ? 1 : -1), 60 - q); if (q % 4 == 2) dot(x + (q % 8 == 2 ? 2 : -2), 59 - q); } }
  for (auto& b : m->bub) { b.y -= b.v * dt; if (b.y < 4) { b.y = 62; b.x = random(3) ? 100 + rnd(-2, 2) : rnd(4, 124); b.v = rnd(8, 20); } const int x = (int)(b.x + sinf(b.y * 0.3f) * 1.5f), y = (int)b.y; if (b.v > 15) { dot(x, y - 1); dot(x - 1, y); dot(x + 1, y); dot(x, y + 1); } else dot(x, y); }
  for (auto& f : m->food) if (f.on) { f.y += 7 * dt; f.x += sinf(t * 3 + f.y) * 3 * dt; if (f.y > 59) f.on = false; dot((int)f.x, (int)f.y); dot((int)f.x + 1, (int)f.y); }
  for (auto& f : m->fish) {
    int best = -1; float bd = 1e9f; for (int i = 0; i < 10; i++) if (m->food[i].on) { float dx = m->food[i].x - f.x, dy = m->food[i].y - f.y, d = dx * dx + dy * dy; if (d < bd) { bd = d; best = i; } }
    float v = f.v; if (best >= 0) { const float dx = m->food[best].x - f.x, dy = m->food[best].y - f.y; if (fabsf(dx) > 4) f.left = dx < 0; f.y += constrain(dy, -14.0f, 14.0f) * dt * 1.6f; v *= 1.9f; if (fabsf(dx) < 6 && fabsf(dy) < 5) { m->food[best].on = false; audioTone(1700, 15); } } else { f.y += sinf(t * 0.8f + f.ph) * 3 * dt; if (random(900) == 0) f.left = !f.left; }
    f.x += (f.left ? -v : v) * dt; f.y = constrain(f.y, 9.0f, 53.0f); if (f.x < -14) { f.left = false; f.y = rnd(10, 48); } if (f.x > 142) { f.left = true; f.y = rnd(10, 48); }
    const char* const* a = FISH[f.kind]; const int w = strlen(a[0]); for (int r = 0; r < 7; r++) for (int c = 0; c < w; c++) { const int X = (int)f.x + (f.left ? w - 1 - c : c) - w / 2, Y = (int)f.y + r - 3 + (c < 2 ? (int)roundf(sinf(t * 9 + f.ph)) : 0); if (a[r][c] == '#') dot(X, Y); else if (c && a[r][c - 1] == '#') undot(X, Y); }
  }
}

// ── 8-ball ───────────────────────────────────────────────────────────────────
static const char* const ANS[] = {"YES|for sure", "NO|no way", "MAYBE|ask again", "SURE|go for it", "HMM...|I doubt it", "100%|yes!", "LATER|not now", "WOW|of course", "NOPE|forget it", "TRUST|yourself", "SLEEP|then decide", "PIZZA|always helps", "ASK|your mom", "LUCKY|today: yes", "404|no answer", "DO IT|now!"};
static int ans = -1; static uint32_t shakeT = 0; static bool ballImu = false;
static void ballInit() { ans = -1; shakeT = 0; ballImu = imuBegin(); }
static void ballRun() {
  bool go = keyPressed(BTN_A); ImuData d; if (ballImu && imuRead(d) && fabsf(d.gx) + fabsf(d.gy) + fabsf(d.gz) > 500 && !shakeT) go = true; if (go) { shakeT = uiStamp(); ans = -1; audioEvent(SND_SELECT); }
  float k = 0; if (shakeT) { uint32_t e = millis() - shakeT; k = max(0.0f, 1 - e / 900.0f); if (e > 1100) { shakeT = 0; ans = random(sizeof ANS / sizeof ANS[0]); t0 = millis(); audioEvent(SND_SUCCESS); ledFlash(60, 0, 255, 300); } else if (random(4) == 0) audioTone(200 + random(300), 8); }
  const int cx = 64 + (int)(k * sinf(millis() / 23.0f) * 8), cy = 32 + (int)(k * cosf(millis() / 31.0f) * 4 + (k ? 0 : sinf(millis() / 700.0f) * 1.2f)); for (int y = -31; y <= 31; y++) for (int x = -31; x <= 31; x++) { const int r2 = x * x + y * y; if (r2 > 950) continue; const float l = 1 - sqrtf((x + 11) * (x + 11) + (y + 13) * (y + 13)) / 46.0f; if (r2 > 880) dot(cx + x, cy + y); else if (r2 > 380) shade(cx + x, cy + y, (int)(max(0.0f, l) * 190)); }
  u8g2.drawCircle(cx, cy, 19);
  if (ans < 0) { if (!shakeT) { u8g2.setFont(u8g2_font_logisoso22_tn); u8g2.drawStr(cx - 7, cy + 11, "8"); u8g2.setFont(u8g2_font_4x6_tf); if ((millis() / 600) & 1) { u8g2.drawStr(1, 6, "Ask"); u8g2.drawStr(1, 13, "me any"); u8g2.drawStr(1, 20, "thing"); u8g2.drawStr(127 - u8g2.getStrWidth(ballImu ? "shake me" : "press A"), 62, ballImu ? "shake me" : "press A"); } } return; }
  const float e = min(1.0f, T() / 0.6f); const int R = (int)(18 * easeOutBack(e)); u8g2.drawTriangle(cx - R, cy - R * 5 / 9, cx + R, cy - R * 5 / 9, cx, cy + R); if (e < 0.7f) return; char b[32]; strlcpy(b, ANS[ans], sizeof b); char* s = strchr(b, '|'); *s++ = 0; u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(cx - u8g2.getStrWidth(b) / 2, cy - 1, b); u8g2.setDrawColor(1); u8g2.drawStr(127 - u8g2.getStrWidth(s), 62, s);
}

// ── Plasma ───────────────────────────────────────────────────────────────────
static int plKind = 0;
static void plasmaRun() {
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { plKind = (plKind + 1) % 4; audioEvent(SND_NAV); u8g2.startTransition(0, 320); } if (keyPressed(BTN_LEFT)) { plKind = (plKind + 3) % 4; audioEvent(SND_NAV); u8g2.startTransition(0, 320); }
  const float t = T(); static int8_t S[256]; static bool ok = false; if (!ok) { ok = true; for (int i = 0; i < 256; i++) S[i] = (int8_t)(sinf(i * 6.2832f / 256) * 127); } static uint8_t dist[32][64], angl[32][64]; static bool ok2 = false; if (!ok2) { ok2 = true; for (int y = 0; y < 32; y++) for (int x = 0; x < 64; x++) { float dx = x + 0.5f, dy = y + 0.5f; dist[y][x] = (uint8_t)min(255.0f, sqrtf(dx * dx + dy * dy) * 3); angl[y][x] = (uint8_t)(atan2f(dy, dx) * 40.743f); } }
  const int a = (int)(t * 60), b = (int)(t * 43), c = (int)(t * 31); const float bx[3] = {64 + 40 * sinf(t * 0.9f), 64 + 46 * sinf(t * 0.6f + 2), 64 + 34 * cosf(t * 1.1f)}, by[3] = {32 + 20 * cosf(t * 0.7f), 32 + 22 * sinf(t * 1.0f + 1), 32 + 18 * sinf(t * 0.8f + 4)};
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) {
    const int qx = x < 64 ? 63 - x : x - 64, qy = y < 32 ? 31 - y : y - 32; const uint8_t r = dist[qy][qx]; uint8_t g = angl[qy][qx]; if (x < 64) g = 128 - g; if (y < 32) g = -g; int v = 0;
    if (plKind == 0) v = 128 + (S[(uint8_t)(x * 3 + a)] + S[(uint8_t)(y * 5 - b)] + S[(uint8_t)((x + y) * 2 + c)] + S[(uint8_t)(r * 2 - a)]) / 4;
    else if (plKind == 1) v = 128 + S[(uint8_t)(6400 / (r + 6) * 3 + a * 2)] * S[(uint8_t)(g * 4 + c)] / 127 * min<int>(r, 60) / 60;      // тунель
    else if (plKind == 2) { float s = 0; for (int k = 0; k < 3; k++) { float dx = x - bx[k], dy = y - by[k]; s += 150 / (dx * dx + dy * dy + 1); } v = s > 1 ? 255 : s > 0.86f ? 0 : (int)(s * 130); }      // краплі ртуті
    else v = 128 + S[(uint8_t)(g * 3 + r * 2 - a * 2)];                         // спіраль
    shade(x, y, v);
  }
}

// ── Sketch ───────────────────────────────────────────────────────────────────
static float skX = 64, skY = 32; static bool pen = true; static int skErase = 0; static uint32_t skBack = 0;
static void sketchInit() { memset(m->pic, 0, 1024); skX = 64; skY = 32; pen = true; skErase = 0; }
static void sketchRun() {
  const float sp = 34 * uiDt(); float ox = skX, oy = skY; skX = constrain(skX + (keyDown(BTN_RIGHT) - keyDown(BTN_LEFT)) * sp, 0.0f, 127.0f); skY = constrain(skY + (keyDown(BTN_DOWN) - keyDown(BTN_UP)) * sp, 0.0f, 63.0f);
  if (keyTapped(BTN_A, 600)) { pen = !pen; audioEvent(pen ? SND_TOGGLE_ON : SND_TOGGLE_OFF); } if (keyHeldMs(BTN_A) >= 600) { keyConsume(BTN_A); memcpy(fb(), m->pic, 1024); uiToast(uiScreenshot("sketch", m->pic) ? "Saved to /shots" : "Can't save", ICON_IMAGE); }
  if (pen) for (int k = 0; k <= 4; k++) { const int x = (int)(ox + (skX - ox) * k / 4), y = (int)(oy + (skY - oy) * k / 4); m->pic[(y >> 3) * 128 + x] |= 1 << (y & 7); }
  uint8_t* o = fb(); for (int i = 0; i < 1024; i++) o[i] = m->pic[i]; const int x = (int)skX, y = (int)skY; const int g = (millis() / 200) & 1; u8g2.setDrawColor(2); for (int k = 2 + g; k < 5 + g; k++) { if (x - k >= 0) u8g2.drawPixel(x - k, y); if (x + k < 128) u8g2.drawPixel(x + k, y); if (y - k >= 0) u8g2.drawPixel(x, y - k); if (y + k < 64) u8g2.drawPixel(x, y + k); } if (!pen) u8g2.drawPixel(x, y); u8g2.setDrawColor(1);
}

// ── Fortune ──────────────────────────────────────────────────────────────────
static const char* const FORT[] = {
  "A bug you fix today will not come back tomorrow. Two new ones will.", "Someone nearby wants to play Pong with you.", "You will find a pixel you lost long ago.", "Charge the battery and then yourself.", "Today is a good day to solder something.", "There are 10 types of people: those who know binary and those who don't.",
  "Your next high score is closer than you think.", "The smoke that left the chip never goes back.", "A capacitor a day keeps the reset away.", "Do not trust a resistor that says trust me.", "Great things start with a blinking LED.", "You will soon press the A button.", "It works. Do not ask why.", "The cable you need is in the other drawer.", "Sleep is just a power saving mode.",
  "Be like a diode: go in one direction.", "Your code will compile on the first try. Once.", "Ground yourself before touching big ideas.", "Someone will ask: did you really build it yourself? Say yes.", "The answer is 42. The question is still loading.", "Beware of the USB plug: it has three sides.", "Good luck comes to those who save often."};
static int fort = 0; static uint32_t crackT = 0;
static void fortuneInit() { crackT = 0; }
static void fortuneRun() {
  if (keyPressed(BTN_A)) { if (crackT) crackT = 0; else { crackT = uiStamp(); fort = random(sizeof FORT / sizeof FORT[0]); audioTone(500, 25); audioTone(180, 60); shakeT = 0; } }
  const float k = crackT ? min(1.0f, (millis() - crackT) / 500.0f) : 0, e = easeOutCubic(k); const int cy = crackT ? 15 : 34 + (int)roundf(sinf(millis() / 400.0f) * 1.5f);
  for (int side = -1; side <= 1; side += 2) {                 // дві половинки печива
    const float ox = 64 + side * (e * 32), a = side * e * 0.5f, ca = cosf(a), sa = sinf(a); const float s = crackT ? 1 - 0.35f * e : 1;
    for (int y = -20; y < 20; y++) for (int x = -34; x < 34; x++) { float u = (x * ca + y * sa) / s * side, v = (y * ca - x * sa) / s; if (u < 0 || u > 26) continue; const float top = -13 * sqrtf(max(0.0f, 1 - u * u / 676)), bot = 11 * sqrtf(max(0.0f, 1 - u * u / 676)) - 7 * max(0.0f, 1 - u / 9); const float jag = crackT && u < 2.5f + 1.5f * sinf(v * 1.7f) ? 1 : 0; if (jag || v < top || v > bot) continue; const bool edge = v < top + 1.3f || v > bot - 1.3f || u > 24.6f || (!crackT && u < 0.8f && v > -4); if (edge) dot((int)ox + x, cy + y); else shade((int)ox + x, cy + y, (int)(150 - v * 9 - u * 3)); }
  }
  if (!crackT) { u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(62, "A: crack the cookie"); return; }
  if (k < 1) return; u8g2.setFont(u8g2_font_5x7_tf); const float o = min(1.0f, (millis() - crackT - 500) / 350.0f); const int n = uiWrapCount(FORT[fort], 116), h = n * 8 + 5, w = (int)(122 * easeOutCubic(o)), y0 = min(29, 63 - h);
  u8g2.setDrawColor(0); u8g2.drawBox(64 - w / 2, y0, w, h); u8g2.setDrawColor(1); u8g2.drawFrame(64 - w / 2, y0, w, h); u8g2.setClipWindow(65 - w / 2, 0, 63 + w / 2, 64); uiDrawWrapped(6, y0 + 9, 116, 8, FORT[fort]); u8g2.setMaxClipWindow();
}

// ═══════════ Іграшки для гіроскопа ═══════════════════════════════════════════
// ── Sand: півтори тисячі піщинок сиплються туди, куди нахилили ───────────────
static int sdKind = 0, nGr = 0; static float sdX = 0, sdY = 1;
static inline bool bit_(const uint8_t* b, int x, int y) { return b[(y >> 3) * 128 + x] >> (y & 7) & 1; }
static void sandInit() {
  tiltZero(); memset(m->occ, 0, 1024); memset(m->wal, 0, 1024); nGr = sdKind == 2 ? 760 : 1400; auto wl = [](int x, int y) { if ((unsigned)x < 128 && (unsigned)y < 64) m->wal[(y >> 3) * 128 + x] |= 1 << (y & 7); };
  if (sdKind == 2) for (int x = 0; x < 128; x++) { const int g = min(27, 2 + abs(x - 64) / 2); for (int y = 0; y < 64; y++) if (abs(y - 32) > g || x < 3 || x > 124) wl(x, y); }      // пісочний годинник лежить на боці
  for (int i = 0; i < nGr; i++) for (int t = 0; t < 400; t++) { const int x = sdKind == 2 ? 3 + random(56) : random(128), y = sdKind == 2 ? random(64) : random(64); if (bit_(m->occ, x, y) || bit_(m->wal, x, y)) continue; m->gr[i][0] = x; m->gr[i][1] = y; m->occ[(y >> 3) * 128 + x] |= 1 << (y & 7); break; }
}
static void sandRun() {
  if (keyPressed(BTN_A)) { sdKind = (sdKind + 1) % 3; audioEvent(SND_SELECT); sandInit(); u8g2.startTransition(0, 260); } float x = 0, y = 0, sp = 0; tiltRead(x, y, &sp); x += (keyDown(BTN_RIGHT) ? 1 : 0) - (keyDown(BTN_LEFT) ? 1 : 0); y += (keyDown(BTN_DOWN) ? 1 : 0) - (keyDown(BTN_UP) ? 1 : 0); sdX += (x - sdX) * 0.25f; sdY += (y - sdY) * 0.25f;
  const float g = sqrtf(sdX * sdX + sdY * sdY); const bool shake = sp > 420; int moved = 0; if (g > 0.05f || shake) {
    const int a = (int)lroundf(atan2f(sdY, sdX) / 0.7854f) & 7; static const int8_t DX[8] = {1, 1, 0, -1, -1, -1, 0, 1}, DY[8] = {0, 1, 1, 1, 0, -1, -1, -1}; const int steps = shake ? 2 : 1 + (int)min(3.0f, g * 5); uint32_t r = esp_random() | 1;
    for (int s = 0; s < steps; s++) { const int off = random(nGr); for (int k = 0; k < nGr; k++) { const int i = (k * 7 + off) % nGr; r ^= r << 13; r ^= r >> 17; r ^= r << 5; const int X = m->gr[i][0], Y = m->gr[i][1], sd = r & 1 ? 1 : -1; const int n = sdKind == 1 ? 5 : 3; for (int t = 0; t < n; t++) { const int d = shake ? (r >> 4) & 7 : (a + (t == 0 ? 0 : t < 3 ? (t == 1 ? sd : -sd) : (t == 3 ? 2 * sd : -2 * sd))) & 7, nx = X + DX[d], ny = Y + DY[d]; if ((unsigned)nx > 127 || (unsigned)ny > 63 || bit_(m->occ, nx, ny) || bit_(m->wal, nx, ny)) continue; m->occ[(Y >> 3) * 128 + X] &= ~(1 << (Y & 7)); m->occ[(ny >> 3) * 128 + nx] |= 1 << (ny & 7); m->gr[i][0] = nx; m->gr[i][1] = ny; moved++; break; } } }
  }
  for (int i = 0; i < 1024; i++) fb()[i] = m->occ[i]; if (sdKind == 2) for (int yy = 0; yy < 64; yy++) for (int xx = 1; xx < 127; xx++) if (bit_(m->wal, xx, yy) && yy > 0 && yy < 63 && (!bit_(m->wal, xx, yy - 1) || !bit_(m->wal, xx, yy + 1) || !bit_(m->wal, xx - 1, yy) || !bit_(m->wal, xx + 1, yy))) dot(xx, yy);
  if (moved > 150 && random(3) == 0) audioTone(2200 + random(1500), 2); mood(20, 34, 20);
}
// ── Snow globe: хатинка в кулі, струснеш — заметіль ──────────────────────────
static float stir = 0; static void globeInit() { tiltZero(); stir = 1; for (auto& f : m->fl) f = {rnd(40, 88), rnd(8, 50), 0, 0, rnd(0, 6)}; }
static void globeRun() {
  float x = 0, y = 0, sp = 0; tiltRead(x, y, &sp); const float dt = uiDt(); if (sp > 260 || keyPressed(BTN_A)) { if (stir < 0.4f) audioEvent(SND_SELECT); stir = 1; } stir = max(0.0f, stir - dt * 0.22f); const int cx = 64, cy = 28;
  u8g2.drawCircle(cx, cy, 27); u8g2.drawBox(45, 53, 38, 4); u8g2.drawBox(41, 57, 46, 7); u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(63, "VOLTIX"); u8g2.setDrawColor(1);
  for (int xx = -25; xx <= 25; xx++) { const int h = (int)(cy + 17 + 2 * sinf(xx * 0.2f)), b = cy + (int)sqrtf(676 - xx * xx); for (int yy = h; yy < b; yy++) dot(cx + xx, yy); }      // замет
  u8g2.drawFrame(58, 33, 15, 13); u8g2.setDrawColor(0); u8g2.drawBox(59, 34, 13, 12); u8g2.setDrawColor(1); u8g2.drawTriangle(55, 34, 76, 34, 65, 25); u8g2.drawBox(69, 25, 2, 5); if ((millis() / 700) % 5) u8g2.drawFrame(61, 37, 4, 4); u8g2.drawBox(67, 39, 3, 7); for (int i = 0; i < 3; i++) u8g2.drawTriangle(48 - i - 1, 45 - i * 5 + 0, 48 + i * 0 + 5 - i, 45 - i * 5, 49, 38 - i * 5);      // хатинка й ялинка
  { const float t = millis() * 0.001f; for (int i = 0; i < 3; i++) { const float k = fmodf(t * 0.6f + i * 0.33f, 1); if ((i + (int)(t * 6)) & 1) dot(70 + (int)(sinf(k * 5) * 2 + x * 6), 24 - (int)(k * 9)); } }      // дим
  for (auto& f : m->fl) { f.life += dt; f.vx += (x * 30 + sinf(f.life * 2.1f) * 5 + (stir > 0 ? rnd(-260, 260) * stir : 0) - f.vx * 1.6f) * dt; f.vy += (7 + y * 22 + (stir > 0 ? rnd(-300, 240) * stir : 0) - f.vy * 1.6f) * dt; float nx = f.x + f.vx * dt, ny = f.y + f.vy * dt; const float dx = nx - cx, dy = ny - cy, r = sqrtf(dx * dx + dy * dy); if (r > 25) { nx = cx + dx / r * 25; ny = cy + dy / r * 25; f.vx *= 0.3f; f.vy *= 0.3f; } if (ny > cy + 16 + 2 * sinf((nx - cx) * 0.2f)) { ny = cy + 16 + 2 * sinf((nx - cx) * 0.2f); f.vx *= 0.8f; f.vy = 0; if (stir <= 0 && random(260) == 0) { nx = cx + rnd(-14, 14); ny = cy - 22; } } f.x = nx; f.y = ny; dot((int)nx, (int)ny); }
  mood(140, 170, 40, 90);
}
// ── Saber: гуде, коли ним махають, і дзвенить від удару ──────────────────────
static int sbCol = 0; static float sbOn = 0, sbSp = 0, sbHit = 0; static void saberInit() { tiltZero(); sbOn = 0; sbSp = sbHit = 0; for (int f = 200; f < 900; f += 90) audioTone(f, 14); }
static void saberRun() {
  static const uint8_t C[5][3] = {{0, 60, 255}, {255, 0, 0}, {0, 255, 30}, {190, 0, 255}, {255, 170, 0}}; float x = 0, y = 0, sp = 0; tiltRead(x, y, &sp); const float dt = uiDt(); if (keyPressed(BTN_LEFT)) sbCol = (sbCol + 4) % 5; if (keyPressed(BTN_RIGHT)) sbCol = (sbCol + 1) % 5; sbOn = min(1.0f, sbOn + dt * 2.5f); const float was = sbSp; sbSp += (sp - sbSp) * min(1.0f, dt * 14);
  if (keyPressed(BTN_A) || (was > 380 && sp < was * 0.35f && sbHit <= 0)) { sbHit = 0.4f; for (int i = 0; i < 26; i++) { const float a = rnd(0, 6.28f), v = rnd(20, 90); m->sp[i] = {64, rnd(8, 40), cosf(a) * v, sinf(a) * v, rnd(0.2f, 0.6f)}; } for (int f : {1900, 1200, 1600, 700}) audioTone(f, 22); vibroGame(40); }
  sbHit = max(0.0f, sbHit - dt); audioHold((uint16_t)(92 + min(520.0f, sbSp * 0.9f) + 6 * sinf(millis() * 0.05f))); const float b = min(1.0f, 0.35f + sbSp / 500 + sbHit * 2); setLed(C[sbCol][0] * b, C[sbCol][1] * b, C[sbCol][2] * b);
  const float an = constrain(x, -1.0f, 1.0f) * 0.9f, sx = sinf(an), cy = cosf(an); const int L = (int)(46 * easeOutCubic(sbOn)); const int bx = 64, by = 50; const int glow = 5 + (int)(min(1.0f, sbSp / 400) * 7);
  for (int yy = 0; yy < 64; yy++) for (int xx = 0; xx < 128; xx++) { const float dx = xx - bx, dy = by - yy, u = dx * sx + dy * cy, v = fabsf(dx * cy - dy * sx); if (u < 0 || u > L + glow) continue; const float e = v + max(0.0f, u - L); if (e < 2) dot(xx, yy); else if (e < 3) continue; else if (e < glow) shade(xx, yy, (int)(200 * (1 - (e - 2) / glow))); }
  for (int k = -3; k <= 3; k++) u8g2.drawLine(bx + (int)(k * cy), by + (int)(k * sx) + 1, bx + (int)(k * cy - sx * 13), by + (int)(k * sx + cy * 13)); u8g2.setDrawColor(0); for (int i = 3; i < 12; i += 3) u8g2.drawLine(bx - (int)(3 * cy + sx * i), by + (int)(cy * i - 3 * sx), bx + (int)(3 * cy - sx * i), by + (int)(cy * i + 3 * sx)); u8g2.setDrawColor(1);
  for (int i = 0; i < 26; i++) { Spark& s = m->sp[i]; if (s.life > 0) { s.life -= dt; s.x += s.vx * dt; s.y += s.vy * dt; s.vy += 90 * dt; u8g2.drawLine((int)s.x, (int)s.y, (int)(s.x - s.vx * 0.04f), (int)(s.y - s.vy * 0.04f)); } }
}
// ── Cube: гральний кубик крутиться разом із приставкою, а підкинутий — котиться
static float cbR[9]; static float cbV[3]; static void cubeInit() { static const float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; memcpy(cbR, I, sizeof I); tiltZero(); cbV[0] = 2; cbV[1] = 3; cbV[2] = 1; }
static void spin3(float ax, float ay, float az) { const float w = sqrtf(ax * ax + ay * ay + az * az); if (w < 1e-5f) return; const float x = ax / w, y = ay / w, z = az / w, c = cosf(w), s = sinf(w), t = 1 - c; const float q[9] = {t * x * x + c, t * x * y - s * z, t * x * z + s * y, t * x * y + s * z, t * y * y + c, t * y * z - s * x, t * x * z - s * y, t * y * z + s * x, t * z * z + c}; float r[9]; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r[i * 3 + j] = q[i * 3] * cbR[j] + q[i * 3 + 1] * cbR[3 + j] + q[i * 3 + 2] * cbR[6 + j]; memcpy(cbR, r, sizeof r); }
static void cubeRun() {
  float x = 0, y = 0, sp = 0; tiltRead(x, y, &sp); const float dt = uiDt(); if (sp > 450 || keyPressed(BTN_A)) { for (float& v : cbV) v = rnd(-16, 16); audioTone(300 + random(300), 10); vibroGame(8); } cbV[0] += (y * 9 - cbV[0]) * min(1.0f, dt * 1.6f); cbV[1] += (-x * 9 - cbV[1]) * min(1.0f, dt * 1.6f); cbV[2] *= 1 - min(1.0f, dt * 1.6f); spin3(cbV[0] * dt, cbV[1] * dt, cbV[2] * dt);
  static const int8_t N[6][3] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}}; int seen = 0;
  for (int f = 0; f < 6; f++) { float n[3], a[3], b[3]; const int8_t* q = N[f]; const float ua[3] = {(float)(q[0] == 0), (float)(q[0] != 0), 0}, ub[3] = {q[1] * ua[2] - q[2] * ua[1], q[2] * ua[0] - q[0] * ua[2], q[0] * ua[1] - q[1] * ua[0]}; for (int i = 0; i < 3; i++) { n[i] = cbR[i * 3] * q[0] + cbR[i * 3 + 1] * q[1] + cbR[i * 3 + 2] * q[2]; a[i] = cbR[i * 3] * ua[0] + cbR[i * 3 + 1] * ua[1] + cbR[i * 3 + 2] * ua[2]; b[i] = cbR[i * 3] * ub[0] + cbR[i * 3 + 1] * ub[1] + cbR[i * 3 + 2] * ub[2]; }
    const float D = 5; auto P = [&](float u, float v, int& X, int& Y) { const float z = D + n[2] + a[2] * u + b[2] * v; X = 64 + (int)lroundf((n[0] + a[0] * u + b[0] * v) * 82 / z); Y = 32 + (int)lroundf((n[1] + a[1] * u + b[1] * v) * 82 / z); }; if (n[0] * n[0] + n[1] * n[1] + n[2] * (n[2] + D) >= 0) continue; seen++;
    int X[4], Y[4]; P(-1, -1, X[0], Y[0]); P(1, -1, X[1], Y[1]); P(1, 1, X[2], Y[2]); P(-1, 1, X[3], Y[3]); const int l = (int)(255 * constrain(0.35f - n[2] * 0.45f - n[1] * 0.4f - n[0] * 0.25f, 0.12f, 1.0f)); int y0 = 63, y1 = 0; for (int i = 0; i < 4; i++) { y0 = min(y0, Y[i]); y1 = max(y1, Y[i]); }
    for (int yy = max(0, y0); yy <= min(63, y1); yy++) { float lo = 200, hi = -200; for (int i = 0; i < 4; i++) { const int j = (i + 1) & 3; if ((Y[i] <= yy && Y[j] > yy) || (Y[j] <= yy && Y[i] > yy)) { const float xx = X[i] + (float)(X[j] - X[i]) * (yy - Y[i]) / (Y[j] - Y[i]); lo = min(lo, xx); hi = max(hi, xx); } } for (int xx = (int)ceilf(lo); xx <= (int)hi; xx++) shade(xx, yy, l); }
    for (int i = 0; i < 4; i++) u8g2.drawLine(X[i], Y[i], X[(i + 1) & 3], Y[(i + 1) & 3]); const int num = f == 0 ? 0 : f == 1 ? 5 : f == 2 ? 1 : f == 3 ? 4 : f == 4 ? 2 : 3; static const uint16_t PP[6] = {0x010, 0x101, 0x111, 0x145, 0x155, 0x16D}; for (int k = 0; k < 9; k++) if (PP[num] >> k & 1) { int cx, cy; P((k % 3 - 1) * 0.55f, (k / 3 - 1) * 0.55f, cx, cy); u8g2.setDrawColor(l > 120 ? 0 : 1); u8g2.drawDisc(cx, cy, 2); u8g2.setDrawColor(1); } }
}
// ═══════════ Іграшки для мікрофона ═══════════════════════════════════════════
static float mcLv = 0, mcMax = 12; static bool mcOn = false; static int mcN = 0; bool micStart(); void micStop(); int micRead(uint8_t* b, int n); bool micPresent();
static float micLevel() { uint8_t b[256]; int n, lo = 255, hi = 0; while ((n = micRead(b, 256)) > 0) { mcN = n; if (n > 128) memcpy(m->au, b, 256); for (int i = 0; i < n; i++) { lo = min<int>(lo, b[i]); hi = max<int>(hi, b[i]); } } if (hi > lo) { const float v = hi - lo; mcMax = max(mcMax * 0.999f, max(v, 14.0f)); const float t = constrain((v - 5) / mcMax, 0.0f, 1.0f); mcLv += (t - mcLv) * (t > mcLv ? 0.6f : 0.2f); } return mcLv; }
static void micInit() { mcOn = micStart(); mcLv = 0; mcMax = 12; for (int i = 0; i < 24; i++) m->bnd[i] = m->pk[i] = 0; }
// ── Loud pet: звірятко слухає, відкриває рота разом із тобою, а в тиші засинає
static void petRun() {
  const float v = micLevel(); static float hush = 0, jump = 0, gape = 0; const float dt = uiDt(); if (v > 0.12f) hush = 0; else hush += dt; if (v > 0.85f && jump <= 0) { jump = 1; vibroGame(10); } jump = max(0.0f, jump - dt * 2); gape += (v - gape) * min(1.0f, dt * 25); const bool zz = hush > 5; const int cx = 64, cy = 36 - (int)(sinf(jump * 3.14f) * 9) + (zz ? (int)(sinf(millis() * 0.002f) * 1.5f) : 0); const int w = 26 + (int)(gape * 5), h = 20 + (int)(gape * 5);
  for (int i = -4; i <= 4; i++) { const float a = i * 0.24f + sinf(millis() * 0.004f + i) * 0.05f, l = 7 + gape * 11 + (i & 1) * 2; const int x0 = cx + (int)(sinf(a) * w), y0 = cy - (int)(cosf(a) * h); u8g2.drawLine(x0, y0, x0 + (int)(sinf(a) * l), y0 - (int)(cosf(a) * l)); }      // шерсть стає дибки
  u8g2.drawFilledEllipse(cx, cy, w, h); u8g2.setDrawColor(0); const bool bl = millis() % 3300 < 120; if (zz || bl) { u8g2.drawHLine(cx - 14, cy - 5, 9); u8g2.drawHLine(cx + 6, cy - 5, 9); } else { const int e = 5 + (int)(gape * 2); u8g2.drawDisc(cx - 10, cy - 5, e); u8g2.drawDisc(cx + 10, cy - 5, e); u8g2.setDrawColor(1); const int lx = (int)(sinf(millis() * 0.0011f) * 2); u8g2.drawDisc(cx - 10 + lx, cy - 5, 2); u8g2.drawDisc(cx + 10 + lx, cy - 5, 2); u8g2.setDrawColor(0); }
  const int mh = 1 + (int)(gape * 9); u8g2.drawFilledEllipse(cx, cy + 8, 6 + (int)(gape * 5), mh); if (mh > 5) { u8g2.setDrawColor(1); u8g2.drawBox(cx - 4, cy + 8 - mh + 1, 3, 2); u8g2.drawBox(cx + 2, cy + 8 - mh + 1, 3, 2); u8g2.drawFilledEllipse(cx, cy + 8 + mh - 2, 4, 2); } u8g2.setDrawColor(1);
  if (zz) { u8g2.setFont(u8g2_font_6x10_tf); for (int i = 0; i < 3; i++) { const float k = fmodf(millis() * 0.0004f + i * 0.33f, 1); u8g2.drawStr(96 + (int)(k * 18 + sinf(k * 9) * 3), 28 - (int)(k * 20), i ? "z" : "Z"); } } mood((uint8_t)(90 - gape * 90), (uint8_t)(120 - gape * 110), 12);
}
// ── Sound: стовпчики частот і коло хвилі ─────────────────────────────────────
static void soundRun() {
  static bool ring_ = false; if (keyPressed(BTN_A)) { ring_ = !ring_; audioTone(900, 10); u8g2.startTransition(0, 200); } const float v = micLevel(), dt = uiDt(); float mean = 0; for (int i = 0; i < 256; i++) mean += m->au[i]; mean /= 256;
  for (int b = 0; b < 24; b++) { const float f = 2.2f * powf(1.19f, b), k = 2 * cosf(6.28318f * f / 256); float s1 = 0, s2 = 0; for (int i = 0; i < 256; i++) { const float s = m->au[i] - mean + k * s1 - s2; s2 = s1; s1 = s; } const float p = sqrtf(max(0.0f, s1 * s1 + s2 * s2 - k * s1 * s2)) / 128, t = min(1.0f, p * (1 + b * 0.09f) * 1.6f / max(6.0f, mcMax * 0.5f)); m->bnd[b] += (t - m->bnd[b]) * min(1.0f, dt * (t > m->bnd[b] ? 30 : 9)); m->pk[b] = max(m->bnd[b], m->pk[b] - dt * 0.35f); }
  if (!ring_) { for (int b = 0; b < 24; b++) { const int h = (int)(m->bnd[b] * 58), x = 5 + b * 5; for (int yy = 0; yy < h; yy += 3) u8g2.drawBox(x, 61 - yy, 4, 2); u8g2.drawHLine(x, 60 - (int)(m->pk[b] * 58), 4); } }
  else { int lx = 0, ly = 0, fx = 0, fy = 0; for (int i = 0; i <= 96; i++) { const float a = i * 0.0654498f, r = 17 + v * 5 + (m->au[(i % 96) * 2] - mean) * 16 / max(10.0f, mcMax) * (i > 88 ? (96 - i) / 8.0f : 1); const int x = 64 + (int)(sinf(a) * r * 1.25f), y = 32 - (int)(cosf(a) * r); if (i) u8g2.drawLine(lx, ly, x, y); else { fx = x; fy = y; } lx = x; ly = y; } (void)fx; (void)fy; u8g2.drawDisc(64, 32, 3 + (int)(v * 10)); }
  int bi = 0; for (int b = 1; b < 24; b++) if (m->bnd[b] > m->bnd[bi]) bi = b; setLed((uint8_t)(v * (bi < 8 ? 255 : 60)), (uint8_t)(v * (bi >= 8 && bi < 16 ? 255 : 40)), (uint8_t)(v * (bi >= 16 ? 255 : 80)));
}

enum : uint8_t { TN_ANY, TN_IMU, TN_MIC };                     // чого потребує іграшка: без датчика її в списку немає
struct Toy { const char* name; const uint8_t* icon; const char* hint; const char* keys; void (*init)(); void (*run)(); uint8_t need; };
static const Toy TOYS[] = {
  {"Matrix", ICON_TERM, "falling code", "^v speed", matrixInit, matrixRun},
  {"Fireworks", ICON_STAR, "over the night city", "A: launch", fireworksInit, fireworksRun},
  {"Donut", ICON_DICE, "3D, spin it", "arrows: spin  A: shape", donutInit, donutRun},
  {"Aquarium", ICON_DEEPSEEK, "feed the fish", "A: food", aquaInit, aquaRun},
  {"Magic 8-ball", ICON_INFO, "knows everything", nullptr, ballInit, ballRun},
  {"Cookie", ICON_PALETTE, "with a prediction", nullptr, fortuneInit, fortuneRun},
  {"Fire", ICON_BOLT, "warm evening", "<> wind  A: more", fireInit, fireRun},
  {"Plasma", ICON_GLOBE, "four patterns", "A: next pattern", nullptr, plasmaRun},
  {"Game of Life", ICON_QR, "8192 cells", "A: new  ^v speed  < stop", lifeInit, lifeRun},
  {"Sketch", ICON_IMAGE, "draw with arrows", "A: pen  hold A: save", sketchInit, sketchRun},
  {"Sand", ICON_TIMER, "tilt: sand, water", "A: sand, water, glass", sandInit, sandRun, TN_IMU},
  {"Snow globe", ICON_STAR, "shake it", nullptr, globeInit, globeRun, TN_IMU},
  {"Saber", ICON_FLASH, "swing it", "<> color  A: clash", saberInit, saberRun, TN_IMU},
  {"Cube", ICON_DICE, "tilt and shake", nullptr, cubeInit, cubeRun, TN_IMU},
  {"Loud pet", ICON_INVADER, "talk to it", nullptr, micInit, petRun, TN_MIC},
  {"Sound", ICON_MUSIC, "sees the music", "A: view", micInit, soundRun, TN_MIC},
};
static const int NT_ = sizeof TOYS / sizeof TOYS[0];
static uint8_t shown[NT_]; static int nShown = 0;
static void sensors() { const bool im = imuHere(true), mc = micPresent(); nShown = 0; for (int i = 0; i < NT_; i++) if (TOYS[i].need != TN_ANY && (TOYS[i].need == TN_IMU ? im : mc)) shown[nShown++] = i; for (int i = 0; i < NT_; i++) if (TOYS[i].need == TN_ANY) shown[nShown++] = i; }      // нові — зверху
static UiList tl; static int cur = -1; static uint32_t hintT = 0;
bool toysPlaying() { return cur >= 0 && currentMode == MODE_TOYS; }      // заставка не вмикається, поки іграшка працює
static void item(int k, int y, bool sel, void*) { const int i = shown[k]; uiIconLive(4, y, TOYS[i].icon, sel); u8g2.setFont(UI_FONT); uiDrawUTF8(26, y + 8, TOYS[i].name); u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(26, y + 15, TOYS[i].hint, 92); }
static void leave() { if (cur >= 0) { if (cur == 4 || TOYS[cur].need == TN_IMU) imuEnd(); if (TOYS[cur].need == TN_MIC && mcOn) { micStop(); mcOn = false; } if (TOYS[cur].need) { audioHold(0); setLed(0, 0, 0); } } cur = -1; free(m); m = nullptr; }
void appToysRun() {
  if (navJustEntered()) { leave(); sensors(); if (tl.idx >= nShown) tl = UiList(); tl.cur = tl.idx; }
  if (cur >= 0) {
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); leave(); keyConsumeAll(); u8g2.startTransition(-1); return; }
    u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setBitmapMode(1); u8g2.setDrawColor(1); TOYS[cur].run();
    if (TOYS[cur].keys && millis() - hintT < 2600) { const uint32_t e = millis() - hintT; const float k = min(1.0f, min(e / 200.0f, (2600 - e) / 200.0f)); const int y = 64 - (int)(9 * k); u8g2.setDrawColor(0); u8g2.drawBox(0, y, 128, 9); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(y + 7, TOYS[cur].keys); }
    u8g2.sendBuffer(); return;
  }
  tl.count = nShown; tl.top = 13; tl.rowH = 17; tl.visible = 3; tl.two = true; uiListInput(tl);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { m = (Mem*)bigCalloc(sizeof(Mem)); if (!m) { uiToast("Not enough memory"); return; } const int c = shown[tl.idx]; if (TOYS[c].need == TN_IMU && !tiltStart()) { free(m); m = nullptr; return; } cur = c; t0 = hintT = millis(); if (TOYS[cur].init) TOYS[cur].init(); audioEvent(SND_SELECT); keyConsumeAll(); u8g2.startTransition(1); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer(); uiHeader("Toys"); uiListDraw(tl, item); u8g2.sendBuffer();
}
#endif
