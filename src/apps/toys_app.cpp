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

struct Toy { const char* name; const uint8_t* icon; const char* hint; const char* keys; void (*init)(); void (*run)(); };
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
};
static const int NT_ = sizeof TOYS / sizeof TOYS[0];
static UiList tl; static int cur = -1; static uint32_t hintT = 0;
bool toysPlaying() { return cur >= 0 && currentMode == MODE_TOYS; }      // заставка не вмикається, поки іграшка працює
static void item(int i, int y, bool sel, void*) { uiIconLive(4, y, TOYS[i].icon, sel); u8g2.setFont(UI_FONT); uiDrawUTF8(26, y + 8, TOYS[i].name); u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(26, y + 15, TOYS[i].hint, 92); }
static void leave() { if (cur == 4) imuEnd(); cur = -1; free(m); m = nullptr; }
void appToysRun() {
  if (navJustEntered()) { leave(); tl.cur = tl.idx; }
  if (cur >= 0) {
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); leave(); keyConsumeAll(); u8g2.startTransition(-1); return; }
    u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setBitmapMode(1); u8g2.setDrawColor(1); TOYS[cur].run();
    if (TOYS[cur].keys && millis() - hintT < 2600) { const uint32_t e = millis() - hintT; const float k = min(1.0f, min(e / 200.0f, (2600 - e) / 200.0f)); const int y = 64 - (int)(9 * k); u8g2.setDrawColor(0); u8g2.drawBox(0, y, 128, 9); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(y + 7, TOYS[cur].keys); }
    u8g2.sendBuffer(); return;
  }
  tl.count = NT_; tl.top = 13; tl.rowH = 17; tl.visible = 3; tl.two = true; uiListInput(tl);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { m = (Mem*)bigCalloc(sizeof(Mem)); if (!m) { uiToast("Not enough memory"); return; } cur = tl.idx; t0 = hintT = millis(); if (TOYS[cur].init) TOYS[cur].init(); audioEvent(SND_SELECT); keyConsumeAll(); u8g2.startTransition(1); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer(); uiHeader("Toys"); uiListDraw(tl, item); u8g2.sendBuffer();
}
#endif
