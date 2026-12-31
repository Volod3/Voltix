// GameOS — заставки екрана: акваріум, місто під дощем, вогнище, «Життя», тунель, годинник і всі по черзі.
// Пам'ять (сітка вогню чи клітин) береться з купи на вході й віддається, коли приставка прокидається.
#include "../voltix.h"
#include "net.h"
#include "savers.h"
#include "link.h"
#include <time.h>

const char* const SAVER_NAME[SV_COUNT] = {"Logo", "Black", "Aquarium", "Rainy city", "Campfire", "Life", "Tunnel", "Clock", "All in turn"};

static uint8_t* mem = nullptr; static int memFor = -1; static float T = 0;                 // T — секунд від початку сценки
static void px(int x, int y) { if (x >= 0 && x < 128 && y >= 0 && y < 64) u8g2.drawPixel(x, y); }
static void vline(int x, int y0, int y1) { if (x < 0 || x > 127) return; y0 = max(0, y0); y1 = min(63, y1); if (y1 >= y0) u8g2.drawVLine(x, y0, y1 - y0 + 1); }
static void hline(int x0, int x1, int y) { if (y < 0 || y > 63) return; x0 = max(0, x0); x1 = min(127, x1); if (x1 >= x0) u8g2.drawHLine(x0, y, x1 - x0 + 1); }
static void seg(int x0, int y0, int x1, int y1) { int n = max(1, max(abs(x1 - x0), abs(y1 - y0))); for (int i = 0; i <= n; i++) px(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n); }
static float rnd(int n) { uint32_t h = (uint32_t)n * 2654435761u; h ^= h >> 15; h *= 2246822519u; return ((h ^ h >> 13) & 4095) / 4095.0f; }   // те саме число — той самий випадок

// ── Акваріум: рибки трьох статур, водорості гнуться, бульбашки ростуть, по дну ходить краб ──
static void fish(float x, int y, int L, int H, int dir, float t, int look) {
  for (int d = -L; d <= L; d++) { const float k = (float)d / L; const int h = (int)roundf((1 - k * k) * H); const int cx = (int)x + d * dir; u8g2.setDrawColor(0); vline(cx, y - h - 1, y + h + 1); u8g2.setDrawColor(1); if (look == 1 && (d + L) % 4 == 1 && d < L / 2) { px(cx, y - h); px(cx, y + h); } else if (look == 2) { px(cx, y - h); px(cx, y + h); if (d < L / 3 && !((d + y) & 1)) vline(cx, y, y); } else vline(cx, y - h, y + h); }
  const float wag = sinf(t * 9) * 0.6f; const int tail = L * 3 / 4 + 1;
  for (int k = 0; k <= tail; k++) { const int cx = (int)x - (L + k - 1) * dir, m = y + (int)roundf(wag * k), h = k * H / tail; if (look == 2) { px(cx, m - h); px(cx, m + h); if (k == tail) vline(cx, m - h, m + h); } else vline(cx, m - h, m + h); }
  const int ex = (int)x + L / 2 * dir; u8g2.setDrawColor(look == 2); px(ex, y - 1); if (L > 8) { px(ex + dir, y - 1); px(ex, y); px(ex + dir, y); } u8g2.setDrawColor(1);
  if (look != 2 && L > 7) { u8g2.setDrawColor(0); for (int k = 0; k < 3; k++) px((int)x - k * dir, y + 1 + (k ? 1 : 0)); u8g2.setDrawColor(1); }                       // плавець
}
static void aqua() {
  for (int k = 0; k < 4; k++) for (int y = 2; y < 52; y += 3) { const int x = 20 + k * 30 + (int)(sinf(T * 0.25f + k) * 8) - y / 3; if ((y + k) % 2) px(x, y); }                       // промені
  for (int x = 0; x < 128; x++) { px(x, (int)roundf(1 + sinf(x * 0.16f + T * 1.7f) * 1.2f)); const int g = 60 + (int)roundf(sinf(x * 0.07f) * 1.5f); px(x, g); for (int y = g + 1; y < 64; y++) if (rnd(x * 3 + y * 401) < 0.22f) px(x, y); }
  static const uint8_t W[] = {8, 14, 19, 47, 88, 94, 117, 122};
  for (int k = 0; k < 8; k++) { const int h = 12 + (int)(rnd(k) * 22); float x = W[k]; for (int i = 0; i < h; i++) { const float b = sinf(T * 1.3f + k + i * 0.17f) * i * 0.09f; px((int)(x + b), 60 - i); if (i % 4 == 1) px((int)(x + b) + (i % 8 == 1 ? 1 : -1), 60 - i - 1); if (i % 4 == 2) px((int)(x + b) + (i % 8 == 2 ? 2 : -2), 60 - i - 1); } }
  for (int i = 0; i < 7; i++) {                                         // рибка живе «колами»: щоразу інша глибина, бік і швидкість
    const float v = 7 + rnd(i * 5) * 15, span = 128 + 60, s = T * v + rnd(i * 9) * span + 60; const int lap = (int)(s / span), id = i * 37 + lap * 101, dir = rnd(id) < 0.5f ? 1 : -1, L = i < 2 ? 10 + (int)(rnd(id + 1) * 4) : 4 + (int)(rnd(id + 1) * 4);
    const float p = s - lap * span - 30; fish(dir > 0 ? p : 128 - p, 10 + (int)(rnd(id + 2) * 38) + (int)roundf(sinf(T * 1.2f + i * 2) * 2), L, max(2, L / (rnd(id + 3) < 0.5f ? 2 : 3)), dir, T + i, (int)(rnd(id + 4) * 3));
  }
  for (int i = 0; i < 12; i++) { const float s = T * (9 + rnd(i) * 9) + rnd(i + 20) * 70; const int lap = (int)(s / 70), y = 60 - (int)(s - lap * 70), x = (int)((i < 7 ? 34 : 104) + rnd(i * 3 + lap) * 6 + sinf(T * 4 + i) * 1.5f); if (y < 3) continue; if (y > 36) px(x, y); else if (y > 18) { px(x, y); px(x + 1, y); px(x, y + 1); px(x + 1, y + 1); } else { px(x, y - 1); px(x - 1, y); px(x + 1, y); px(x, y + 1); } }
  const float c = fmodf(T * 5, 280); const int cx = (int)(c < 140 ? c : 280 - c) - 6, leg = (int)(T * 7) & 1;                                                                     // краб
  u8g2.setDrawColor(0); for (int y = 53; y < 60; y++) hline(cx - 6, cx + 6, y); u8g2.setDrawColor(1); for (int y = 56; y < 59; y++) hline(cx - (y == 56 ? 2 : 4), cx + (y == 56 ? 2 : 4), y); for (int s = -1; s <= 1; s += 2) { px(cx + s * 2, 54); px(cx + s * 2, 55); px(cx + s * (3 + leg), 60 - 1); px(cx + s * (5 - leg), 59); px(cx + s * 5, 56); px(cx + s * 6, 55 - leg); px(cx + s * 5, 54); }
}

// ── Місто вночі: вікна вмикаються й гаснуть, дощ навскоси, калюжі, блискавка, машини ──
static void city() {
  const float fl = fmodf(T, 9.0f); const bool flash = T > 4 && (fl < 0.07f || (fl > 0.14f && fl < 0.24f));
  if (flash) { for (int y = 0; y < 50; y++) for (int x = y & 1; x < 128; x += 2) px(x, y); float x = 20 + rnd((int)(T / 9)) * 88; u8g2.setDrawColor(0); for (int y = 0, k = 0; y < 34; y += 5, k++) { float n = x + (rnd((int)(T / 9) * 50 + k) - 0.5f) * 14; for (int w = -1; w < 3; w++) seg((int)x + w, y, (int)n + w, y + 5); x = n; } u8g2.setDrawColor(1); }
  else { for (int y = -7; y <= 7; y++) for (int x = -7; x <= 7; x++) if (x * x + y * y < 50 && (x - 3) * (x - 3) + (y + 2) * (y + 2) > 38) px(104 + x, 11 + y); for (int i = 0; i < 14; i++) if ((int)(T * 2 + i) % 9) px((int)(rnd(i) * 127), (int)(rnd(i + 30) * 18)); }
  for (int layer = 0; layer < 2; layer++) {                              // далекі будинки — контуром, ближчі — з вікнами
    int x = layer ? -4 : -9; for (int i = 0; x < 128; i++) {
      const int id = i * 17 + layer * 300, w = (layer ? 15 : 11) + (int)(rnd(id) * 9), top = (layer ? 25 : 14) + (int)(rnd(id + 1) * 15);
      u8g2.setDrawColor(0); for (int y = top; y < 52; y++) hline(x, x + w - 1, y); u8g2.setDrawColor(1); hline(x, x + w - 1, top); vline(x, top, 51); vline(x + w - 1, top, 51);
      if (!layer) { if (rnd(id + 2) < 0.4f) { vline(x + w / 2, top - 6, top); if (fmodf(T + i, 1.6f) < 0.5f) { px(x + w / 2 - 1, top - 6); px(x + w / 2 + 1, top - 6); } } }
      else for (int wy = top + 4, r = 0; wy < 49; wy += 5, r++) for (int wx = x + 3, c = 0; wx < x + w - 3; wx += 4, c++) { const int wid = id * 7 + r * 13 + c * 29; if (rnd(wid + (int)(T / (5 + rnd(wid) * 14))) < 0.45f) { hline(wx, wx + 1, wy); hline(wx, wx + 1, wy + 1); } }
      x += w + (layer ? 2 : 0);
    }
  }
  u8g2.setDrawColor(0); for (int y = 52; y < 64; y++) hline(0, 127, y); u8g2.setDrawColor(1); hline(0, 127, 52); for (int x = 0; x < 128; x++) if ((x / 7) & 1) px(x, 62);
  for (int k = 0; k < 2; k++) {                                          // машини: світло фар попереду, відблиск під ними
    const float p = fmodf(T * (k ? 27 : 38) + k * 90, 230) - 50; const int d = k ? -1 : 1, x = (int)(k ? 128 - p : p), y = k ? 56 : 60;
    u8g2.setDrawColor(0); for (int yy = y - 6; yy <= y; yy++) hline(x - 8, x + 8, yy); u8g2.setDrawColor(1); for (int yy = y - 3; yy < y; yy++) hline(x - 7, x + 7, yy); hline(x - 4, x + 3, y - 6); px(x - 5, y - 5); px(x + 4, y - 5); px(x - 5, y - 4); px(x + 4, y - 4); px(x, y - 5); px(x, y - 4); for (int s = -1; s <= 1; s += 2) { px(x + s * 4, y); px(x + s * 4 + 1, y); }
    for (int i = 0; i < 22; i++) for (int j = -i / 6; j <= i / 5; j++) if (((i + j) & 1) && i % 3) px(x + d * (9 + i), y - 2 + j);
  }
  for (int i = 0; i < 46; i++) { const float s = T * (70 + rnd(i) * 40) + rnd(i + 70) * 64; const int lap = (int)(s / 64), y = (int)(s - lap * 64), x = (int)(rnd(i * 5 + lap) * 150) - y / 4; const int land = 53 + i % 11; if (y < land - 3) { px(x, y); px(x, y + 1); px(x - 1, y + 3); } else if (y < land + 5) { px(x - 2 - (y - land) / 2, land - 1); px(x + 2 + (y - land) / 2, land - 1); } }
}

// ── Вогнище: сітка 64×36 «розжарена» знизу; відтінки — сіткою Баєра ─────────
static const int FW = 64, FH = 36;
static inline uint32_t quick() { static uint32_t s = 2463534242u; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s >> 8; }   // random() тут апаратний і надто повільний: 7000 чисел на кадр давали 1 кадр/с
static void fire(float dt) {
  static float acc = 0; acc = min(acc + dt, 0.1f);
  while (acc > 0.028f) {
    acc -= 0.028f; const float gust = sinf(T * 0.7f) * 0.5f + sinf(T * 1.9f) * 0.3f; const int lean = (int)(fabsf(gust) * 77), side = gust > 0 ? -1 : 1;
    for (int x = 0; x < FW; x++) { const float d = fabsf(x - 31.5f) / 15; mem[(FH - 1) * FW + x] = d < 1 ? (uint8_t)(255 * (1 - d * d * 0.7f) * (quick() % 100 < 82 ? 1 : 0.4f)) : 0; }
    // межі — через if, не constrain: це макрос, він обчислив би випадкове число тричі й вийшов би за край
    for (int y = 0; y < FH - 1; y++) for (int x = 0; x < FW; x++) { int sx = x + (int)(quick() % 3) - 1 + ((int)(quick() & 127) < lean ? side : 0); if (sx < 0) sx = 0; if (sx >= FW) sx = FW - 1; const int v = (mem[(y + 1) * FW + sx] * 3 + mem[(y + 1) * FW + x]) / 4 - (int)(quick() % 9) - 1; mem[y * FW + x] = max(0, v); }
  }
  static const uint8_t BY[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  for (int i = 0; i < 26; i++) if ((int)(T * 1.5f + i * 3) % 13) px((int)(rnd(i) * 127), (int)(rnd(i + 50) * 34));
  for (int y = 0; y < 50; y++) for (int x = 8; x < 120; x++) { const int v = mem[min(FH - 1, y * FH / 52) * FW + x / 2]; if (v > 24 + BY[y & 3][x & 3] * 12) px(x, y + 5); }
  for (int i = 0; i < 9; i++) { const float s = fmodf(T * (0.35f + rnd(i) * 0.4f) + rnd(i + 9), 1.0f); const int lap = (int)(T * (0.35f + rnd(i) * 0.4f) + rnd(i + 9)); px((int)(64 + (rnd(lap * 7 + i) - 0.5f) * 30 + sinf(T * 5 + i) * 4 * s), (int)(38 - s * 40)); }   // іскри
  for (int k = 0; k < 2; k++) for (int w = -2; w <= 2; w++) { u8g2.setDrawColor(abs(w) == 2 || abs(w) == 1); seg(k ? 38 : 90, 54 + w, k ? 86 : 42, 60 + w); } u8g2.setDrawColor(1);
  for (int x = 0; x < 128; x++) if (x < 38 || x > 90) px(x, 62 - (int)(rnd(x) * 1.4f)); else px(x, 63);
}

// ── «Життя» Конвея: 64×32 клітини на торі; де клітина щойно вмерла, лишається крапка-слід ──
static const int LW = 64, LH = 32;
static void life(float dt) {
  static float acc = 0, born = 0; static int same = 0, lastN = -1;
  if (T < dt * 1.5f || same > 24 || T - born > 50) { same = 0; lastN = -1; born = T; for (int i = 0; i < LW * LH; i++) mem[i] = random(100) < 27; }
  acc = min(acc + dt, 0.3f);
  if (acc > 0.11f) {
    acc -= 0.11f; int n = 0;                                              // біт 0 — жива, біт 1 — буде живою, старші — згасання
    for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) { int c = 0; for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (dx || dy) c += mem[((y + dy + LH) % LH) * LW + (x + dx + LW) % LW] & 1; uint8_t& m = mem[y * LW + x]; if (c == 3 || (c == 2 && (m & 1))) m |= 2; }
    for (int i = 0; i < LW * LH; i++) { const bool was = mem[i] & 1, is = mem[i] & 2; const int fade = mem[i] >> 2; mem[i] = is | (is ? 0 : was ? 4 : fade ? fade - 1 : 0) << 2; n += is; }
    same = abs(n - lastN) <= 1 ? same + 1 : 0; lastN = n;
  }
  for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) { const uint8_t m = mem[y * LW + x]; if (m & 1) { px(x * 2, y * 2); px(x * 2 + 1, y * 2); px(x * 2, y * 2 + 1); px(x * 2 + 1, y * 2 + 1); } else if (m >> 2) px(x * 2, y * 2); }
}

// ── Тунель: кільця летять на нас, труба звивається ──────────────────────────
static void tunnel() {
  const int N = 9, M = 16; int ox[M], oy[M]; bool have = false; const float mv = fmodf(T * 5, 1.0f); const int seq = (int)(T * 5);
  for (int k = N; k >= 0; k--) {
    const float z = (k + 1 - mv) * 0.32f + 0.12f, r = 15 / z, far = min(1.0f, z * 0.24f), a0 = (seq + k) * 0.16f + T * 0.25f; const float cx = 64 + sinf(T * 0.8f + z * 0.5f) * 26 * far, cy = 32 + cosf(T * 0.6f + z * 0.6f) * 15 * far;
    int nx[M], ny[M]; for (int i = 0; i < M; i++) { const float a = a0 + i * 6.2832f / M; nx[i] = (int)(cx + cosf(a) * r * 1.35f); ny[i] = (int)(cy + sinf(a) * r); }
    if (r < 130) for (int i = 0; i < M; i++) { const int j = (i + 1) % M; if ((seq + k) % 5 == 0 || k < 4) seg(nx[i], ny[i], nx[j], ny[j]); else { px(nx[i], ny[i]); px((nx[i] + nx[j]) / 2, (ny[i] + ny[j]) / 2); } if (have && !(i & 3)) seg(ox[i], oy[i], nx[i], ny[i]); }
    memcpy(ox, nx, sizeof ox); memcpy(oy, ny, sizeof oy); have = true;
  }
}

// ── Годинник: великі сегментні цифри плавають, навколо — секунди; часу немає — скільки працює ──
static void digit(int x, int y, int d, int w, int h) {
  static const uint8_t SG[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F}; const int m = SG[d], q = h / 2;
  for (int t = 0; t < 3; t++) { if (m & 1) hline(x + 1 + t, x + w - 2 - t, y + t); if (m & 64) hline(x + 2 + (t == 1 ? -1 : 0), x + w - 3 + (t == 1), y + q - 1 + t); if (m & 8) hline(x + 1 + t, x + w - 2 - t, y + h - 1 - t);
    if (m & 32) vline(x + t, y + 1 + t, y + q - 1 - t / 2); if (m & 2) vline(x + w - 1 - t, y + 1 + t, y + q - 1 - t / 2); if (m & 16) vline(x + t, y + q + 1 + t / 2, y + h - 2 - t); if (m & 4) vline(x + w - 1 - t, y + q + 1 + t / 2, y + h - 2 - t); }
}
static void bigClock() {
  int h, m, s; char date[24] = "uptime"; const bool ok = netTimeValid(); const float fr = (millis() % 1000) / 1000.0f;
  if (ok) { time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm); h = tm.tm_hour; m = tm.tm_min; s = tm.tm_sec; if (!vs.clock24) h = (h + 11) % 12 + 1; strftime(date, sizeof date, "%a, %d %b", &tm);
    const bool eve = tm.tm_mon == 11 && tm.tm_mday == 31, first = tm.tm_mon == 0 && tm.tm_mday == 1;                        // свята: сніг, останню годину року — відлік, перший день — салют
    if ((tm.tm_mon == 11 && tm.tm_mday > 23) || (tm.tm_mon == 0 && tm.tm_mday < 8)) for (int i = 0; i < 34; i++) { const float v = T * (5 + rnd(i) * 9) + rnd(i + 40) * 64; const int lap = (int)(v / 64), sy = (int)(v - lap * 64), sx = (int)(rnd(i * 7 + lap) * 128 + sinf(T + i) * 4); px(sx, sy); if (i % 4 == 0) { px(sx + 1, sy); px(sx, sy + 1); px(sx + 1, sy + 1); } }
    if (eve && tm.tm_hour == 23) snprintf(date, sizeof date, "New Year in %d:%02d", 59 - tm.tm_min, 59 - tm.tm_sec);
    if (first) { snprintf(date, sizeof date, "Happy New Year %d!", tm.tm_year + 1900); for (int k = 0; k < 4; k++) { const float b = T * 0.8f + k * 0.25f; const int n = (int)b * 4 + k; const float r = b - (int)b; for (int j = 0; j < 18; j++) if (r < 0.6f || (j & 1)) px((int)(10 + rnd(n) * 108 + cosf(j * 0.349f) * r * 24), (int)(6 + rnd(n + 77) * 34 + sinf(j * 0.349f) * r * 20 + r * r * 8)); } }
  } else { const uint32_t u = millis() / 1000; h = u / 3600 % 100; m = u / 60 % 60; s = u % 60; }
  const int x = 23 + (int)roundf(sinf(T * 0.11f) * 7), y = 13 + (int)roundf(cosf(T * 0.083f) * 5 - saverLow * .5f); const int D[4] = {h / 10, h % 10, m / 10, m % 10};
  for (int i = 0; i < 4; i++) digit(x + i * 19 + (i > 1 ? 8 : 0), y, D[i], 16, 28);
  if (s & 1) for (int k = 0; k < 2; k++) for (int j = 0; j < 3; j++) hline(x + 38, x + 40, y + 8 + k * 10 + j);
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(x + 41 - u8g2.getStrWidth(date) / 2, y + 38, date);
  const int P = 2 * (127 + 63); const float at = (s + fr) / 60 * P;       // рамкою біжить секундна «комета»
  for (int i = 0; i < 60; i++) { const float q = at - i * 1.4f; if (i > 24 && i % 3) continue; int p = ((int)q % P + P) % P, xx, yy; if (p < 127) { xx = p; yy = 0; } else if (p < 190) { xx = 127; yy = p - 127; } else if (p < 317) { xx = 127 - (p - 190); yy = 63; } else { xx = 0; yy = 63 - (p - 317); } px(xx, yy); }
}

void saverEnd() { free(mem); mem = nullptr; memFor = -1; }
uint8_t saverFps(int style) {
  const int st = style == SV_ALL && memFor >= 0 ? memFor : style;
  switch (st) { case SV_BLACK: return 4; case SV_LIFE: return 10; case SV_CLOCK: return 16; case SV_CITY: case SV_AQUA: return 24; default: return 30; }
}
float saverLow = 0;
void saverInfo(uint32_t now) {
  extern bool timerText(char*, size_t); char t[14] = "", m[8] = ""; if (!timerText(t, sizeof t)) t[0] = 0; const int n = linkUnread(); if (n) snprintf(m, sizeof m, "%d", min(n, 99)); const bool any = t[0] || n; animTo(saverLow, any ? 12 : 0, 0.12f); if (!any) return;
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.setFontMode(1); const int tw = t[0] ? u8g2.getStrWidth(t) + 10 : 0, mw = n ? u8g2.getStrWidth(m) + 13 : 0, w = tw + mw + (tw && mw ? 6 : 0) + 8;
  const float k = now / 60000.0f; int x = (int)((128 - w) * (.5f + .5f * sinf(k * 1.7f))); const int y = 65 - (int)roundf(saverLow);      // повільно пливе: пікселі не вигоряють
  if (y > 60) return; u8g2.setDrawColor(0); u8g2.drawRBox(x, y - 1, w, 12, 3); u8g2.setDrawColor(1); u8g2.drawRFrame(x + 1, y, w - 2, 11, 3); x += 5;
  if (t[0]) { const int f = now / 500 % 4; u8g2.drawHLine(x, y + 2, 5); u8g2.drawHLine(x, y + 8, 5); u8g2.drawPixel(x + (f & 1), y + 3); u8g2.drawLine(x, y + 3, x + 4, y + 7); u8g2.drawLine(x + 4, y + 3, x, y + 7); u8g2.drawHLine(x + 1, y + (f < 2 ? 3 : 7), 3); u8g2.drawStr(x + 8, y + 9, t); x += tw + 6; }
  if (n) { u8g2.drawFrame(x, y + 2, 9, 7); u8g2.drawLine(x, y + 2, x + 4, y + 6); u8g2.drawLine(x + 4, y + 6, x + 8, y + 2); if (now / 600 & 1) u8g2.drawBox(x + 7, y + 1, 3, 3); u8g2.drawStr(x + 12, y + 9, m); }
}

bool saverDraw(int style, float dt) {
  static int scene = -1; static float left = 0; int st = style; float edge = 1;
  if (style == SV_ALL) {                                                  // сценка 25 с, між ними екран розсипається
    static const uint8_t SEQ[] = {SV_AQUA, SV_CITY, SV_TUNNEL, SV_FIRE, SV_CLOCK, SV_LIFE};
    if (memFor < 0) { scene = random(sizeof SEQ); left = 25; } else if ((left -= dt) <= 0) { scene = (scene + 1) % sizeof SEQ; left = 25; }
    st = SEQ[scene]; edge = min(1.0f, min(left, 25 - left) / 0.7f);
  }
  if (st <= SV_BLACK || st >= SV_ALL) return st == SV_BLACK;
  if (st != memFor) { free(mem); mem = nullptr; memFor = st; T = 0; if (st == SV_FIRE || st == SV_LIFE) mem = (uint8_t*)calloc(FW * FH, 1); }
  T += dt;
  switch (st) {
    case SV_CITY: city(); break; case SV_TUNNEL: tunnel(); break; case SV_CLOCK: bigClock(); break;
    case SV_FIRE: if (mem) fire(dt); else tunnel(); break; case SV_LIFE: if (mem) life(dt); else tunnel(); break;   // пам'яті мало — те, що її не просить
    default: aqua();
  }
  if (edge < 1) { uint8_t* b = u8g2.getBufferPtr(); const int cut = (int)(edge * 256); for (int i = 0; i < 1024; i++) for (int k = 0; k < 8; k++) if ((int)((i * 8 + k) * 2654435761u >> 24) >= cut) b[i] &= ~(1 << k); }
  return true;
}
