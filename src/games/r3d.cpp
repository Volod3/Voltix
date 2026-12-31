// Voltix — тривимірний рушій з буфером глибини (опис — r3d.h)
#pragma GCC optimize("O2")      // тривимірні ігри: швидкість важливіша за кілька кілобайтів (решта прошивки — -Os)
#include "r3d.h"
#if !defined(GAMEOS_EMU)
#include <esp_heap_caps.h>
#endif
namespace r3 {
static const int W = 128, H = 64; static const float NEAR_ = 0.3f, DEEP = 19000;      // глибина зберігається як DEEP / z: ближче — точніше
static uint16_t* zb = nullptr; static uint8_t* gb = nullptr;
static V3 sun = {-0.4f, -0.8f, 0.45f}, at; static float amb = 0.45f, dif = 0.65f, fogA = 30, fogB = 60, F = 75; static int fogT = 0;
static V3 ax, ay, az;                                         // осі камери у світі

bool open() {
  if (zb) return true;
#if defined(GAMEOS_EMU)
  zb = (uint16_t*)malloc(W * H * 2); gb = (uint8_t*)malloc(W * H);
#else
  zb = (uint16_t*)heap_caps_malloc(W * H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); gb = (uint8_t*)heap_caps_malloc(W * H, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#endif
  if (zb && gb) return true; close(); return false;
}
void close() { free(zb); free(gb); zb = nullptr; gb = nullptr; }
void light(V3 d, float a, float k) { sun = d * (1 / max(0.001f, len(d))); amb = a; dif = k; }
void fog(float a, float b, uint8_t t) { fogA = a; fogB = b; fogT = t; }
M3 rot(float yaw, float pitch, float roll) {
  const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), cr = cosf(roll), sr = sinf(roll);
  return {{cy * cr + sy * sp * sr, -cy * sr + sy * sp * cr, sy * cp, cp * sr, cp * cr, -sp, -sy * cr + cy * sp * sr, sy * sr + cy * sp * cr, cy * cp}};
}
void camera(V3 p, float yaw, float pitch, float roll, float zoom) { at = p; F = zoom; const M3 m = rot(yaw, -pitch, roll); ax = {m.m[0], m.m[3], m.m[6]}; ay = {m.m[1], m.m[4], m.m[7]}; az = {m.m[2], m.m[5], m.m[8]}; }      // pitch > 0 — дивимось угору
void begin() { memset(zb, 0, W * H * 2); memset(gb, 0, W * H); }
static V3 view(const V3& p) { const V3 d = p - at; return {dot(d, ax), dot(d, ay), dot(d, az)}; }
bool project(const V3& p, float& x, float& y, float& z) { const V3 v = view(p); z = v.z; if (z < NEAR_) return false; x = W / 2 + v.x * F / z; y = H / 2 - v.y * F / z; return true; }
bool visible(const V3& p) { float x, y, z; if (!project(p, x, y, z) || x < 0 || x >= W || y < 0 || y >= H) return false; return DEEP / z * 1.06f + 8 >= zb[(int)y * W + (int)x]; }
static uint8_t shade(int tone, float z, uint8_t id) { float t = tone; if (z > fogA) t += (fogT - t) * min(1.0f, (z - fogA) / (fogB - fogA)); const int g = constrain((int)t, 0, 255) >> 3; return g << 3 | (id & 7); }

struct P { float x, y, w; };
static void raster(const P& p0, const P& p1, const P& p2, uint8_t val) {
  const P *a = &p0, *b = &p1, *c = &p2; if (a->y > b->y) std::swap(a, b); if (b->y > c->y) std::swap(b, c); if (a->y > b->y) std::swap(a, b);
  if (c->y <= 0 || a->y >= H) return; const float d = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y); if (fabsf(d) < 0.02f) return;
  const float wx = ((b->w - a->w) * (c->y - a->y) - (c->w - a->w) * (b->y - a->y)) / d, wy = ((c->w - a->w) * (b->x - a->x) - (b->w - a->w) * (c->x - a->x)) / d;
  const int y0 = max(0, (int)ceilf(max(a->y, -1.0f) - 0.5f)), y1 = min(H - 1, (int)ceilf(min(c->y, 65.0f) - 0.5f) - 1); const float kac = (c->x - a->x) / (c->y - a->y), kab = b->y > a->y ? (b->x - a->x) / (b->y - a->y) : 0, kbc = c->y > b->y ? (c->x - b->x) / (c->y - b->y) : 0; const uint32_t step = (uint32_t)(int32_t)constrain(wx * 4096, -2e9f, 2e9f);      // майже ребром до нас нахил глибини величезний: без знаку переповнення не страшне
  for (int y = y0; y <= y1; y++) {
    const float yc = y + 0.5f; float l = a->x + kac * (yc - a->y), r = yc < b->y ? a->x + kab * (yc - a->y) : b->x + kbc * (yc - b->y); if (l > r) std::swap(l, r); if (r <= 0 || l >= W) continue;
    const int x0 = l <= 0.5f ? 0 : (int)ceilf(l - 0.5f), x1 = r >= W ? W - 1 : (int)ceilf(r - 0.5f) - 1; if (x0 > x1) continue;
    uint32_t w = (uint32_t)(constrain(a->w + (x0 + 0.5f - a->x) * wx + (yc - a->y) * wy, 0.0f, 65000.0f) * 4096); uint16_t* z = zb + y * W; uint8_t* g = gb + y * W;
    for (int x = x0; x <= x1; x++, w += step) { const int32_t q = (int32_t)w >> 12; if (q > z[x]) { z[x] = q; g[x] = val; } }
  }
}
static P scr(const V3& v) { const float k = 1 / v.z; return {W / 2 + v.x * F * k, H / 2 - v.y * F * k, DEEP * k}; }
static void poly(const V3* v, int n, uint8_t val) {           // опуклий многокутник у координатах камери; усе ближче за NEAR_ відтинається
  V3 o[8]; int m = 0; for (int i = 0; i < n; i++) { const V3 &a = v[i], &b = v[(i + 1) % n]; const bool ia = a.z >= NEAR_, ib = b.z >= NEAR_; if (ia) o[m++] = a; if (ia != ib) o[m++] = mix(a, b, (NEAR_ - a.z) / (b.z - a.z)); }
  if (m < 3) return; P p[8]; float lx = 1e9f, hx = -1e9f, ly = 1e9f, hy = -1e9f; for (int i = 0; i < m; i++) { p[i] = scr(o[i]); lx = min(lx, p[i].x); hx = max(hx, p[i].x); ly = min(ly, p[i].y); hy = max(hy, p[i].y); }
  if (hx <= 0 || lx >= W || hy <= 0 || ly >= H) return; for (int i = 1; i + 1 < m; i++) raster(p[0], p[i], p[i + 1], val);
}
static void face(const V3* w, int n, int tone, uint8_t id, bool lit) {      // w — у світі
  V3 v[4]; float z = 0; bool any = false; for (int i = 0; i < n; i++) { v[i] = view(w[i]); z += v[i].z; any |= v[i].z >= NEAR_; } if (!any) return; z /= n; if (z > fogB && fogT == 0) return;
  if (lit) { V3 q = cross(w[1] - w[0], w[2] - w[0]); const float l = len(q); if (l < 1e-9f) return; q = q * (1 / l); if (dot(q, w[0] - at) > 0) q = q * -1; tone = (int)(tone * (amb + dif * max(0.0f, -dot(q, sun)))); }      // нормаль — до нас
  poly(v, n, shade(tone, z, id));
}
void tri(const V3& a, const V3& b, const V3& c, int t, uint8_t id, bool lit) { const V3 w[3] = {a, b, c}; face(w, 3, t, id, lit); }
void quad(const V3& a, const V3& b, const V3& c, const V3& d, int t, uint8_t id, bool lit) { const V3 w[4] = {a, b, c, d}; face(w, 4, t, id, lit); }
void box(const V3& c, const V3& h, float yaw, int tone, uint8_t id) {
  const float cy = cosf(yaw), sy = sinf(yaw); const V3 X = {cy * h.x, 0, -sy * h.x}, Z = {sy * h.z, 0, cy * h.z}, Y = {0, h.y, 0}, d = at - c; const float px = d.x * cy - d.z * sy, pz = d.x * sy + d.z * cy;      // малюємо лише три грані, повернуті до нас
  if (d.y > h.y) quad(c + Y - X - Z, c + Y + X - Z, c + Y + X + Z, c + Y - X + Z, tone, id); else if (d.y < -h.y) quad(c - Y - X - Z, c - Y + X - Z, c - Y + X + Z, c - Y - X + Z, tone, id);
  if (fabsf(px) > h.x) { const V3 s = px > 0 ? X : X * -1; quad(c + s - Y - Z, c + s + Y - Z, c + s + Y + Z, c + s - Y + Z, tone, id + 1); }
  if (fabsf(pz) > h.z) { const V3 s = pz > 0 ? Z : Z * -1; quad(c + s - Y - X, c + s + Y - X, c + s + Y + X, c + s - Y + X, tone, id + 2); }
}
void mesh(const int8_t* v, int nv, const Face3* f, int nf, const V3& p, const M3& r, float s, int add) {
  V3 q[40]; nv = min(nv, 40); s /= 10; for (int i = 0; i < nv; i++) q[i] = p + r * V3{v[i * 3] * s, v[i * 3 + 1] * s, v[i * 3 + 2] * s};
  for (int i = 0; i < nf; i++) tri(q[f[i].a], q[f[i].b], q[f[i].c], f[i].tone + add, f[i].id);
}
void limb(const V3& a, const V3& b, float ra, float rb, int tone, uint8_t id) {
  V3 d = b - a; const float l = len(d); if (l < 1e-4f) return; d = d * (1 / l); V3 u = cross(d, fabsf(d.y) > 0.9f ? V3{1, 0, 0} : V3{0, 1, 0}); u = u * (1 / max(0.001f, len(u))); const V3 w = cross(d, u);
  V3 p[4], q[4]; for (int i = 0; i < 4; i++) { const V3 k = i == 0 ? u : i == 1 ? w : i == 2 ? u * -1 : w * -1; p[i] = a + k * ra; q[i] = b + k * rb; }
  for (int i = 0; i < 4; i++) { const int j = (i + 1) & 3; const V3 n = (p[i] + p[j]) * 0.5f - a; if (dot(n, p[i] - at) < 0) quad(p[i], p[j], q[j], q[i], tone, id); }
  if (ra > 0.02f && dot(d, at - a) < 0) quad(p[0], p[1], p[2], p[3], tone, id); if (rb > 0.02f && dot(d, at - b) > 0) quad(q[0], q[1], q[2], q[3], tone, id);
}
void ball(const V3& c, float r, int tone, uint8_t id) {
  float x, y, z; if (!project(c, x, y, z)) return; const float R = r * F / z; if (R > 90 || x + R < 0 || x - R > W || y + R < 0 || y - R > H) return; const uint16_t w = (uint16_t)min(65000.0f, DEEP / max(NEAR_, z - r * 0.6f)); const V3 s = {-dot(sun, ax), -dot(sun, ay), -dot(sun, az)};
  for (int j = max(0, (int)(y - R)); j <= min(H - 1, (int)(y + R)); j++) for (int i = max(0, (int)(x - R)); i <= min(W - 1, (int)(x + R)); i++) {
    const float u = (i + 0.5f - x) / max(R, 0.5f), v = (y - j - 0.5f) / max(R, 0.5f), q = u * u + v * v; if (q > 1) continue; const int k = j * W + i; if (w <= zb[k]) continue; const float n = u * s.x + v * s.y - sqrtf(1 - q) * s.z; zb[k] = w; gb[k] = shade((int)(tone * (amb + dif * max(0.0f, n))), z, id);
  }
}
void line(const V3& a, const V3& b, int tone) {
  V3 p = view(a), q = view(b); if (p.z < NEAR_ && q.z < NEAR_) return; if (p.z < NEAR_) p = mix(p, q, (NEAR_ - p.z) / (q.z - p.z)); else if (q.z < NEAR_) q = mix(q, p, (NEAR_ - q.z) / (p.z - q.z)); const P s = scr(p), e = scr(q);
  float t0 = 0, t1 = 1; const float dx = e.x - s.x, dy = e.y - s.y; for (int k = 0; k < 4; k++) { const float d = k < 2 ? dx : dy, o = k < 2 ? s.x : s.y, lim = k == 0 || k == 2 ? 0 : k == 1 ? W - 0.01f : H - 0.01f; if (fabsf(d) < 1e-6f) { if ((k & 1) ? o > lim : o < lim) return; continue; } const float t = (lim - o) / d; if ((d > 0) == !(k & 1)) t0 = max(t0, t); else t1 = min(t1, t); } if (t0 >= t1) return;      // лише видима частина
  const int n = max(1, (int)(max(fabsf(dx), fabsf(dy)) * (t1 - t0)) + 1); for (int i = 0; i <= n; i++) { const float t = t0 + (t1 - t0) * i / n; const int x = (int)(s.x + dx * t), y = (int)(s.y + dy * t); if ((unsigned)x >= W || (unsigned)y >= H) continue; const uint16_t w = (uint16_t)min(65000.0f, (s.w + (e.w - s.w) * t) * 1.02f + 3); const int k = y * W + x; if (w >= zb[k]) { zb[k] = w; gb[k] = (constrain(tone, 0, 255) >> 3) << 3; } }
}
void dot(const V3& p, int size, int tone) {
  float x, y, z; if (!project(p, x, y, z)) return; const uint16_t w = (uint16_t)min(65000.0f, DEEP / z * 1.02f + 3); const int r = size / 2; for (int j = (int)y - r; j < (int)y - r + size; j++) for (int i = (int)x - r; i < (int)x - r + size; i++) if ((unsigned)i < W && (unsigned)j < H) { const int k = j * W + i; if (w >= zb[k]) { zb[k] = w; gb[k] = (constrain(tone, 0, 255) >> 3) << 3; } }
}
static V3 ray(int x, int y) { return az + ax * ((x + 0.5f - W / 2) / F) + ay * ((H / 2 - y - 0.5f) / F); }
void floor(float fy, uint8_t (*tone)(float, float, float), uint8_t id) {
  const V3 sx = ax * (1 / F); const float h = fy - at.y; const bool flat = fabsf(sx.y * W) < 1e-4f;      // камера не нахилена набік: відстань однакова в усьому рядку
  for (int y = 0; y < H; y++) { V3 d = ray(0, y); uint16_t* z = zb + y * W; uint8_t* g = gb + y * W; const V3 e = ray(W - 1, y); if (d.y * h <= 0 && e.y * h <= 0) continue;
    if (flat) { const float t = h / d.y; if (t > fogB * 1.6f || t < NEAR_) continue; const uint16_t w = (uint16_t)(DEEP / t); const float X = at.x + d.x * t, Z = at.z + d.z * t, dx = sx.x * t, dz = sx.z * t; for (int x = 0; x < W; x++) if (w > z[x]) { z[x] = w; g[x] = shade(tone(X + dx * x, Z + dz * x, t), t, id); } continue; }
    for (int x = 0; x < W; x++, d = d + sx) { if (d.y * h <= 0) continue; const float t = h / d.y; if (t > fogB * 1.6f || t < NEAR_) continue; const uint16_t w = (uint16_t)(DEEP / t); if (w <= z[x]) continue; z[x] = w; g[x] = shade(tone(at.x + d.x * t, at.z + d.z * t, t), t, id); } }
}
void sky(uint8_t (*tone)(const V3&)) { const V3 sx = ax * (1 / F); for (int y = 0; y < H; y++) { V3 d = ray(0, y); const uint16_t* z = zb + y * W; uint8_t* g = gb + y * W; for (int x = 0; x < W; x++, d = d + sx) if (!z[x]) g[x] = (tone(d) >> 3) << 3; } }
void floorRows(float fy, void (*row)(float, float, float, float, float, int, uint8_t*), uint8_t id) {
  const V3 sx = ax * (1 / F); const float h = fy - at.y; uint8_t tn[W];
  for (int y = 0; y < H; y++) {
    const V3 d = ray(0, y); if (d.y * h <= 0) continue; const float t = h / d.y; if (t > fogB * 1.6f || t < NEAR_) continue; const uint16_t w = (uint16_t)(DEEP / t); uint16_t* z = zb + y * W; uint8_t* g = gb + y * W;
    int x0 = 0, x1 = W - 1; while (x0 < W && w <= z[x0]) x0++; if (x0 == W) continue; while (w <= z[x1]) x1--;
    row(at.x + (d.x + sx.x * x0) * t, at.z + (d.z + sx.z * x0) * t, sx.x * t, sx.z * t, t, x1 - x0 + 1, tn + x0); const int fk = t > fogA ? (int)(256 * min(1.0f, (t - fogA) / (fogB - fogA))) : 0; id &= 7;
    for (int x = x0; x <= x1; x++) if (w > z[x]) { z[x] = w; const int v = tn[x]; g[x] = ((v + ((fogT - v) * fk >> 8)) & 0xF8) | id; }
  }
}
void skyRows(void (*row)(V3, const V3&, int, uint8_t*)) {
  const V3 sx = ax * (1 / F); uint8_t tn[W];
  for (int y = 0; y < H; y++) { const uint16_t* z = zb + y * W; uint8_t* g = gb + y * W; int x0 = 0, x1 = W - 1; while (x0 < W && z[x0]) x0++; if (x0 == W) continue; while (z[x1]) x1--; row(ray(0, y) + sx * (float)x0, sx, x1 - x0 + 1, tn + x0); for (int x = x0; x <= x1; x++) if (!z[x]) g[x] = tn[x] & 0xF8; }
}
void show(bool edges) {
  static const uint8_t B[4][4] = {{8, 136, 40, 168}, {200, 72, 232, 104}, {56, 184, 24, 152}, {248, 120, 216, 88}}; uint8_t* fb = u8g2.getBufferPtr(); memset(fb, 0, 1024);      // пороги Баєра, вже помножені на 8
  for (int y = 0; y < H; y++) { const uint8_t *g = gb + y * W, *t = B[y & 3], t0 = t[0], t1 = t[1], t2 = t[2], t3 = t[3]; uint8_t* o = fb + (y >> 3) * W; const uint8_t q = 1 << (y & 7); for (int x = 0; x < W; x += 4, g += 4, o += 4) { if (g[0] >= t0) o[0] |= q; if (g[1] >= t1) o[1] |= q; if (g[2] >= t2) o[2] |= q; if (g[3] >= t3) o[3] |= q; } }
  if (!edges) return;
  // Лінія там, де сусідні точки належать різним поверхням або одна різко далі; вона контрастна до того, що позаду
  auto pair = [&](const uint8_t* ga, const uint8_t* gc, const uint16_t* za, const uint16_t* zc) {
    const int a = *za, c = *zc; if (!((*ga ^ *gc) & 7)) { const int d = a > c ? a - c : c - a; if (d * 7 < (a > c ? a : c)) return; }
    const uint8_t *n = a >= c ? ga : gc, *f = a >= c ? gc : ga; if (!(*n & 7)) return; const int k = n - gb, y = k >> 7; uint8_t& o = fb[(y >> 3) * W + (k & 127)]; if (*f >= 72) o &= ~(1 << (y & 7)); else o |= 1 << (y & 7);
  };
  for (int y = 0; y < H; y++) {
    const uint8_t* g = gb + y * W; const uint16_t* z = zb + y * W; const uint8_t* e = g + W;
    if (y) for (int left = 1; g < e; g++, z++, left = 0) { const uint8_t v = g[0] & 7; if (!v && !(g[-W] & 7) && (left || !(g[-1] & 7))) continue; if (!left) pair(g, g - 1, z, z - 1); pair(g, g - W, z, z - W); }      // земля поруч із землею — найчастіший випадок, пропускаємо одразу
    else for (g++, z++; g < e; g++, z++) if ((g[0] | g[-1]) & 7) pair(g, g - 1, z, z - 1);
  }
}
float hash(int x, int y) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xFFFF) / 65536.0f; }
float noise(float x, float y) { const float fx = floorf(x), fy = floorf(y); float u = x - fx, v = y - fy; const int i = (int)fx, j = (int)fy; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v); const float a = hash(i, j), b = hash(i + 1, j), c = hash(i, j + 1), d = hash(i + 1, j + 1); return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v; }
}
