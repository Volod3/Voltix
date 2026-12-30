// GameOS — декодери зображень і MIDI (див. media.h)
#include "../voltix.h"
#include "media.h"
#include "board.h"
#include "ui.h"
#include <memory>
#include <algorithm>
#include <new>
#if HAS_PSRAM

// ── Читання файлу шматками ───────────────────────────────────────────────────
struct Src {
  File f; uint8_t b[1024]; int n = 0, p = 0; bool eof = false; uint32_t base = 0;
  bool open(const char* path) { f = LittleFS.open(path, "r"); n = p = 0; eof = false; base = 0; return f && !f.isDirectory(); }
  int get() { if (p >= n) { if (eof) return -1; base += n; n = f.read(b, sizeof b); p = 0; if (n <= 0) { n = 0; eof = true; return -1; } } return b[p++]; }
  uint32_t pos() const { return base + p; }
  void seek(uint32_t at) { f.seek(at); base = at; n = p = 0; eof = false; }
  void skip(uint32_t k) { if (k <= (uint32_t)(n - p)) p += k; else seek(pos() + k); }
  int be16() { int a = get(), c = get(); return a < 0 || c < 0 ? -1 : a << 8 | c; }
  uint32_t be32() { uint32_t v = 0; for (int i = 0; i < 4; i++) v = v << 8 | (get() & 255); return v; }
  int le16() { int a = get(), c = get(); return a < 0 || c < 0 ? -1 : c << 8 | a; }
};

// ── Зменшення до екрана ──────────────────────────────────────────────────────
// Кожна точка екрана — середнє всіх точок оригіналу, що на неї припали. rot — поворот з EXIF (1, 3, 6, 8)
struct Fit {
  int sw = 0, sh = 0, w = 0, h = 0, rot = 1, up = 1; uint32_t* sum = nullptr; uint32_t* al = nullptr; uint32_t* cnt = nullptr; uint16_t* mx = nullptr; uint16_t* my = nullptr; bool alpha = false;
  ~Fit() { free(sum); free(al); free(cnt); free(mx); free(my); }
  bool begin(int W, int H, int r = 1) {
    if (W < 1 || H < 1 || W > 16384 || H > 16384) return false; sw = W; sh = H; rot = r; const bool turn = r == 6 || r == 8; const int dw = turn ? H : W, dh = turn ? W : H;
    float k = min(128.0f / dw, 64.0f / dh); if (k > 1) { up = max(1, min(4, (int)k)); k = up; } w = constrain((int)(dw * k + 0.5f), 1, 128); h = constrain((int)(dh * k + 0.5f), 1, 64);
    sum = (uint32_t*)bigCalloc(w * h * 4); al = (uint32_t*)bigCalloc(w * h * 4); cnt = (uint32_t*)bigCalloc(w * h * 4); mx = (uint16_t*)bigAlloc(W * 2); my = (uint16_t*)bigAlloc(H * 2); if (!sum || !al || !cnt || !mx || !my) return false;
    const int ax = turn ? h : w, ay = turn ? w : h; for (int x = 0; x < W; x++) mx[x] = min(ax - 1, (int)((int64_t)x * ax / W)); for (int y = 0; y < H; y++) my[y] = min(ay - 1, (int)((int64_t)y * ay / H)); return true;
  }
  void clear() { memset(sum, 0, w * h * 4); memset(al, 0, w * h * 4); memset(cnt, 0, w * h * 4); }
  inline int cell(int x, int y) const { int a = mx[x], b = my[y]; switch (rot) { case 3: return (h - 1 - b) * w + (w - 1 - a); case 6: return a * w + (w - 1 - b); case 8: return (h - 1 - a) * w + b; default: return b * w + a; } }
  inline void add(int x, int y, uint8_t g) { int c = cell(x, y); sum[c] += g; al[c] += 255; cnt[c]++; }
  inline void add(int x, int y, uint8_t g, uint8_t a) { int c = cell(x, y); sum[c] += g * a / 255; al[c] += a; cnt[c]++; if (a < 255) alpha = true; }
  // сірі значення 0…255; збільшена картинка малюється повтором точок (up)
  bool gray(uint8_t* o, int lo = -1, int hi = -1, int* pl = nullptr, int* ph = nullptr) {
    uint8_t bg = 0; if (alpha) { uint64_t s = 0, a = 0; for (int i = 0; i < w * h; i++) { s += sum[i]; a += al[i]; } bg = a && s * 255 / a < 128 ? 255 : 0; }      // темний малюнок на прозорому — на світлому тлі
    uint32_t hist[256] = {0};
    for (int i = 0; i < w * h; i++) { uint32_t n = cnt[i]; if (!n) { int x = i % w, y = i / w; o[i] = x % up ? o[i - 1] : y % up ? o[i - w] : 0; } else { uint32_t v = (sum[i] + (uint64_t)(n * 255 - al[i]) * bg / 255) / n; o[i] = min(255u, v); } hist[o[i]]++; }
    if (lo < 0) { int t = w * h / 50 + 1, k = 0; for (lo = 0; lo < 255 && (k += hist[lo]) < t;) lo++; for (hi = 255, k = 0; hi > 0 && (k += hist[hi]) < t;) hi--; if (hi - lo < 40) { lo = max(0, lo - 20); hi = min(255, hi + 20); } }      // розтягуємо контраст: на однобітному екрані бліде фото — суцільна сіра каша
    if (pl) { *pl = lo; *ph = hi; } const int d = max(1, hi - lo); for (int i = 0; i < w * h; i++) o[i] = constrain((o[i] - lo) * 255 / d, 0, 255); return true;
  }
};
static uint8_t* ditherFS(const uint8_t* g, int w, int h) {               // Флойд–Стейнберг, змійкою
  const int rb = (w + 7) / 8; uint8_t* o = (uint8_t*)bigCalloc(rb * h); int16_t* e = (int16_t*)calloc((w + 2) * 2, 2); if (!o || !e) { free(o); free(e); return nullptr; }
  for (int y = 0; y < h; y++) { int16_t* a = e + (y & 1) * (w + 2); int16_t* b = e + (~y & 1) * (w + 2); memset(b, 0, (w + 2) * 2); const bool r = y & 1;
    for (int k = 0; k < w; k++) { int x = r ? w - 1 - k : k, s = r ? -1 : 1, v = g[y * w + x] + a[x + 1] / 16, n = v > 127 ? 255 : 0, d = v - n; if (n) o[y * rb + (x >> 3)] |= 1 << (x & 7); a[x + 1 + s] += d * 7; b[x + 1 - s] += d * 3; b[x + 1] += d * 5; b[x + 1 + s] += d; } }
  free(e); return o;
}
static void ditherBayer(const uint8_t* g, int w, int h, uint8_t* o) {    // для анімації: сітка стоїть на місці, картинка не «кипить»
  static const uint8_t B[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; const int rb = (w + 7) / 8; memset(o, 0, rb * h);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (g[y * w + x] > 8 + B[(y & 3) * 4 + (x & 3)] * 15) o[y * rb + (x >> 3)] |= 1 << (x & 7);
}
static inline uint8_t lum(int r, int g, int b) { return (r * 77 + g * 150 + b * 29) >> 8; }

// ═══════════ PNG ═════════════════════════════════════════════════════════════
struct Png {
  Src& s; Fit& fit; char* err; size_t en;
  int w = 0, h = 0, depth = 0, type = 0, bpp = 0; uint32_t rowLen = 0; uint8_t pal[256], pa[256]; int trns = -1, trnG = 0, trnB = 0; uint8_t *cur = nullptr, *prev = nullptr; uint32_t fill = 0; int filter = -1, y = 0;
  uint32_t idat = 0; bool bad = false, done = false; uint32_t acc = 0; int nb = 0; uint8_t* win = nullptr; uint32_t wp = 0;
  struct Huf { uint16_t cnt[16], sym[288]; };
  Png(Src& a, Fit& f, char* e, size_t n) : s(a), fit(f), err(e), en(n) { memset(pa, 255, sizeof pa); memset(pal, 0, sizeof pal); }
  ~Png() { free(cur); free(prev); free(win); }
  int byte() {                                             // наступний байт стиснених даних, через межі шматків IDAT
    while (!idat) { s.skip(4); uint32_t n = s.be32(); char t[4]; for (char& c : t) c = s.get(); if (s.eof || memcmp(t, "IDAT", 4)) { bad = true; return 0; } idat = n; }
    idat--; int c = s.get(); if (c < 0) { bad = true; return 0; } return c;
  }
  uint32_t bits(int n) { while (nb < n) { acc |= (uint32_t)byte() << nb; nb += 8; if (bad) return 0; } uint32_t v = acc & ((1u << n) - 1); acc >>= n; nb -= n; return v; }
  static void build(Huf& h, const uint8_t* len, int n) { uint16_t off[16]; memset(h.cnt, 0, sizeof h.cnt); for (int i = 0; i < n; i++) h.cnt[len[i]]++; h.cnt[0] = 0; off[0] = off[1] = 0; for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h.cnt[i]; for (int i = 0; i < n; i++) if (len[i]) h.sym[off[len[i]]++] = i; }
  int sym(const Huf& h) { int code = 0, first = 0, idx = 0; for (int l = 1; l < 16; l++) { code |= bits(1); if (bad) return -1; int c = h.cnt[l]; if (code - c < first) return h.sym[idx + code - first]; idx += c; first = (first + c) << 1; code <<= 1; } bad = true; return -1; }
  void row() {
    const int n = bpp; uint8_t* c = cur; const uint8_t* u = prev;
    for (uint32_t i = 0; i < rowLen; i++) { int a = i >= (uint32_t)n ? c[i - n] : 0, b = u[i], d = i >= (uint32_t)n ? u[i - n] : 0, v = 0; switch (filter) { case 1: v = a; break; case 2: v = b; break; case 3: v = (a + b) >> 1; break; case 4: { int p = a + b - d, x = abs(p - a), q = abs(p - b), z = abs(p - d); v = x <= q && x <= z ? a : q <= z ? b : d; break; } } c[i] += v; }
    const int st = depth / 8;
    for (int x = 0; x < w; x++) {
      if (type == 3 || (type == 0 && depth < 8)) { int v = depth == 8 ? c[x] : c[x * depth >> 3] >> (8 - depth - (x * depth & 7)) & ((1 << depth) - 1); if (type == 3) fit.add(x, y, pal[v], pa[v]); else fit.add(x, y, v * 255 / ((1 << depth) - 1), v == trns ? 0 : 255); }
      else { const uint8_t* p = c + x * n; if (type == 0) fit.add(x, y, p[0], p[0] == trns ? 0 : 255); else if (type == 4) fit.add(x, y, p[0], p[st]); else { bool t = type == 2 && p[0] == trns && p[st] == trnG && p[2 * st] == trnB; fit.add(x, y, lum(p[0], p[st], p[2 * st]), type == 6 ? p[3 * st] : t ? 0 : 255); } }
    }
    std::swap(cur, prev); if (++y >= h) done = true; if (!(y & 15)) esp_task_wdt_reset();
  }
  void out(uint8_t c) { win[wp++ & 32767] = c; if (done) return; if (filter < 0) { filter = c; if (c > 4) bad = true; fill = 0; return; } cur[fill++] = c; if (fill == rowLen) { row(); filter = -1; } }
  bool inflate() {
    static Huf L, D; bits(16); static const uint16_t LB[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}, DB[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t LE[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    for (bool last = false; !last && !bad && !done;) {
      last = bits(1); int t = bits(2); uint8_t len[320];
      if (t == 0) { bits(nb & 7); uint32_t n = bits(16); bits(16); while (n-- && !bad) out(bits(8)); continue; }
      if (t == 1) { for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; build(L, len, 288); for (int i = 0; i < 30; i++) len[i] = 5; build(D, len, 30); }
      else if (t == 2) {
        int nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4; static const uint8_t O[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15}; memset(len, 0, 19); for (int i = 0; i < nc; i++) len[O[i]] = bits(3); if (bad || nl > 286 || nd > 30) return false; build(L, len, 19);
        uint8_t all[320]; int i = 0; while (i < nl + nd) { int c = sym(L); if (c < 0) return false; if (c < 16) { all[i++] = c; continue; } int v = 0, r; if (c == 16) { if (!i) return false; v = all[i - 1]; r = 3 + bits(2); } else r = c == 17 ? 3 + bits(3) : 11 + bits(7); if (i + r > nl + nd) return false; while (r--) all[i++] = v; }
        build(L, all, nl); build(D, all + nl, nd);
      } else return false;
      while (!bad && !done) { int c = sym(L); if (c < 0) return false; if (c < 256) { out(c); continue; } if (c == 256) break; c -= 257; if (c > 28) return false; int n = LB[c] + bits(LE[c]), d = sym(D); if (d < 0 || d > 29) return false; uint32_t ds = DB[d] + bits(d < 4 ? 0 : (d - 2) >> 1); if (ds > wp) return false; while (n--) out(win[(wp - ds) & 32767]); }
    }
    return y > 0;
  }
  bool run() {
    auto fail = [&](const char* m) { strlcpy(err, m, en); return false; }; s.skip(8);
    for (;;) {
      uint32_t n = s.be32(); char t[4]; for (char& c : t) c = s.get(); if (s.eof) return fail("Broken PNG");
      if (!memcmp(t, "IHDR", 4)) { w = s.be32(); h = s.be32(); depth = s.get(); type = s.get(); s.skip(2); if (s.get()) return fail("Interlaced PNG"); s.skip(4);
        const int ch = type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 1; if (w < 1 || h < 1 || w > 8192 || h > 8192 || (type != 0 && type != 2 && type != 3 && type != 4 && type != 6) || !(depth == 8 || (depth == 16 && type != 3) || (depth < 8 && depth && !(depth & (depth - 1)) && (type == 0 || type == 3)))) return fail("Unsupported PNG");
        rowLen = ((uint64_t)w * ch * depth + 7) / 8; bpp = max(1, ch * depth / 8); cur = (uint8_t*)bigCalloc(rowLen); prev = (uint8_t*)bigCalloc(rowLen); win = (uint8_t*)bigAlloc(32768); if (!cur || !prev || !win || !fit.begin(w, h)) return fail("Not enough memory"); }
      else if (!memcmp(t, "PLTE", 4)) { for (uint32_t i = 0; i < n / 3; i++) { int r = s.get(), g = s.get(), b = s.get(); if (i < 256) pal[i] = lum(r, g, b); } s.skip(n % 3 + 4); }
      else if (!memcmp(t, "tRNS", 4)) { if (type == 3) { for (uint32_t i = 0; i < n; i++) { int a = s.get(); if (i < 256) pa[i] = a; } } else if (type == 0 && n == 2) { int v = s.be16(); trns = depth == 16 ? v >> 8 : v & 255; } else if (type == 2 && n == 6) { int a = s.be16(), b = s.be16(), c = s.be16(), q = depth == 16 ? 8 : 0; trns = a >> q & 255; trnG = b >> q & 255; trnB = c >> q & 255; } else s.skip(n); s.skip(4); }
      else if (!memcmp(t, "IDAT", 4)) { if (!cur) return fail("Broken PNG"); idat = n; if (!inflate()) return fail("Broken PNG"); return true; }
      else if (!memcmp(t, "IEND", 4)) return fail("Empty PNG"); else s.skip(n + 4);
    }
  }
};

// ═══════════ JPEG ════════════════════════════════════════════════════════════
// Потрібна лише яскравість, тож кольорові складові розбираються, але не обчислюються. Якщо фото зменшується щонайменше
// увосьмеро, вистачає середнього кожного блоку 8×8 (DC): швидко і без втрати якості. Прогресивні файли — так само, за DC.
struct Jpg {
  Src& s; Fit& fit; char* err; size_t en; int w = 0, h = 0, nc = 0, rst = 0, orient = 1; bool prog = false;
  struct Cmp { uint8_t id, hs, vs, q, dc, ac; int pred; } c[4]; uint16_t qt[4][64]; struct Huf { uint8_t cnt[17], sym[256]; bool ok; } hf[2][4]; uint32_t acc = 0; int nb = 0; bool mark = false; int16_t* dcs = nullptr; int bw = 0, bh = 0;
  Jpg(Src& a, Fit& f, char* e, size_t n) : s(a), fit(f), err(e), en(n) { memset(hf, 0, sizeof hf); memset(qt, 0, sizeof qt); memset(c, 0, sizeof c); }
  ~Jpg() { free(dcs); }
  int rbit() { if (!nb) { int v = mark ? 0 : s.get(); if (v < 0) { v = 0; mark = true; } if (v == 0xFF) { int m = s.get(); while (m == 0xFF) m = s.get(); if (m) { mark = true; lastM = m; v = 0; } } acc = v; nb = 8; } return acc >> --nb & 1; }
  int lastM = 0; int bitsN(int n) { int v = 0; while (n--) v = v << 1 | rbit(); return v; }
  int ext(int n) { if (!n) return 0; int v = bitsN(n); return v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }
  int sym(const Huf& t) { int code = 0, first = 0, idx = 0; for (int l = 1; l <= 16; l++) { code |= rbit(); int k = t.cnt[l]; if (code - k < first) return t.sym[(idx + code - first) & 255]; idx += k; first = (first + k) << 1; code <<= 1; } return 0; }
  void restart() { nb = 0; if (!mark) { int a = s.get(); while (a >= 0) { if (a == 0xFF) { int m = s.get(); if (m >= 0xD0 && m <= 0xD7) break; if (m == 0xD9 || m < 0) { mark = true; lastM = 0xD9; return; } } a = s.get(); } } else if (lastM >= 0xD0 && lastM <= 0xD7) mark = false; for (Cmp& k : c) k.pred = 0; }
  static void idct(int32_t* b, uint8_t* o) {                 // цілочисельне перетворення, коефіцієнти ×2048
    static const int W1 = 2841, W2 = 2676, W3 = 2408, W5 = 1609, W6 = 1108, W7 = 565;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 8; i++) {
      int32_t* p = pass ? b + i : b + i * 8; const int k = pass ? 8 : 1, sh = pass ? 14 : 8, add = pass ? 8192 : 128, pre = pass ? 8 : 11; int64_t x0, x1, x2, x3, x4, x5, x6, x7, x8;
      x0 = (int64_t)p[0] * (1 << pre) + add; x1 = (int64_t)p[4 * k] * (1 << pre); x2 = p[6 * k]; x3 = p[2 * k]; x4 = p[k]; x5 = p[7 * k]; x6 = p[5 * k]; x7 = p[3 * k];
      x8 = W7 * (x4 + x5) + (pass ? 4 : 0); x4 = x8 + (W1 - W7) * x4; x5 = x8 - (W1 + W7) * x5; x8 = W3 * (x6 + x7) + (pass ? 4 : 0); x6 = x8 - (W3 - W5) * x6; x7 = x8 - (W3 + W5) * x7; if (pass) { x4 >>= 3; x5 >>= 3; x6 >>= 3; x7 >>= 3; }
      x8 = x0 + x1; x0 -= x1; x1 = W6 * (x3 + x2) + (pass ? 4 : 0); x2 = x1 - (W2 + W6) * x2; x3 = x1 + (W2 - W6) * x3; if (pass) { x2 >>= 3; x3 >>= 3; }
      x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7; x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2; x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
      const int64_t r[8] = {x7 + x1, x3 + x2, x0 + x4, x8 + x6, x8 - x6, x0 - x4, x3 - x2, x7 - x1}; for (int q = 0; q < 8; q++) { int v = r[q] >> sh; if (pass) o[q * 8 + i] = constrain(v + 128, 0, 255); else p[q * k] = v; }
    }
  }
  bool scan() {
    static const uint8_t Z[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
    s.be16(); int n = s.get(), ix[4]; if (n < 1 || n > 4) return false; for (int i = 0; i < n; i++) { int id = s.get(), t = s.get(); ix[i] = -1; for (int k = 0; k < nc; k++) if (c[k].id == id) ix[i] = k; if (ix[i] < 0) return false; c[ix[i]].dc = t >> 4 & 3; c[ix[i]].ac = t & 3; }
    int ss = s.get(), se = s.get(), a = s.get(); const int ah = a >> 4, sl = a & 15; (void)se; acc = nb = 0; mark = false; for (Cmp& k : c) k.pred = 0;
    if (prog && ss) return true;                             // уточнення деталей у прогресивному файлі пропускаємо
    const int hm = maxH(), vm = maxV(); const bool one = n == 1; const Cmp& f = c[ix[0]]; const int mw = one ? (((w * f.hs + hm - 1) / hm) + 7) / 8 : (w + 8 * hm - 1) / (8 * hm), mh = one ? (((h * f.vs + vm - 1) / vm) + 7) / 8 : (h + 8 * vm - 1) / (8 * vm); const bool full = !prog && w * 1 < 128 * 8 && h < 64 * 8 * 2; int left = rst;
    for (int my = 0; my < mh; my++) { esp_task_wdt_reset(); for (int mx = 0; mx < mw; mx++) {
      if (rst && !left) { restart(); left = rst; } left--; if (mark && lastM == 0xD9) return true;
      for (int i = 0; i < n; i++) { Cmp& k = c[ix[i]]; for (int v = 0; v < (one ? 1 : k.vs); v++) for (int u = 0; u < (one ? 1 : k.hs); u++) {
        const bool Y = !ix[i]; const int bx = one ? mx : mx * k.hs + u, by = one ? my : my * k.vs + v; int32_t b[64];
        if (prog && ah) { int z = rbit(); if (Y && bx < bw && by < bh && z) dcs[by * bw + bx] |= 1 << sl; continue; }
        k.pred += ext(sym(hf[0][k.dc]) & 15); const int dc = k.pred;
        if (prog) { if (Y && bx < bw && by < bh) dcs[by * bw + bx] = dc * (1 << sl); continue; }
        if (Y && full) memset(b, 0, sizeof b); for (int z = 1; z < 64; z++) { int r = sym(hf[1][k.ac]), sz = r & 15; r >>= 4; if (!sz) { if (r < 15) break; z += 15; continue; } z += r; int val = ext(sz); if (z > 63) break; if (Y && full) b[Z[z]] = val * qt[k.q][z]; }
        if (!Y) continue; if (!full) { flat(bx, by, dc * qt[k.q][0] / 8 + 128); continue; }
        b[0] = dc * qt[k.q][0]; uint8_t o[64]; idct(b, o); const int fx = hm / k.hs, fy = vm / k.vs;
        for (int q = 0; q < 8; q++) { int py = (by * 8 + q) * fy; if (py >= h) break; for (int p = 0; p < 8; p++) { int px = (bx * 8 + p) * fx; if (px < w) fit.add(px, py, o[q * 8 + p]); } }
      } }
    } }
    return true;
  }
  void flat(int bx, int by, int v) { const int fx = maxH() / c[0].hs, fy = maxV() / c[0].vs; v = constrain(v, 0, 255); for (int q = 0; q < 8; q += 2) for (int p = 0; p < 8; p += 2) { int x = (bx * 8 + p) * fx, y = (by * 8 + q) * fy; if (x < w && y < h) fit.add(x, y, v); } }
  int maxH() { int m = 1; for (int i = 0; i < nc; i++) m = max(m, (int)c[i].hs); return m; } int maxV() { int m = 1; for (int i = 0; i < nc; i++) m = max(m, (int)c[i].vs); return m; }
  bool run() {
    auto fail = [&](const char* m) { strlcpy(err, m, en); return false; }; bool any = false; s.skip(2);
    for (;;) {
      int m; if (mark && lastM) { m = lastM; mark = false; lastM = 0; } else { int a = s.get(); while (a >= 0 && a != 0xFF) a = s.get(); do m = s.get(); while (m == 0xFF); if (a < 0 || m < 0) break; }
      if (m == 0 || (m >= 0xD0 && m <= 0xD8)) continue; if (m == 0xD9) break;
      if (m == 0xDA) { if (!nc || !fit.sum) return fail("Broken JPG"); if (!scan()) { if (!any) return fail("Broken JPG"); break; } any = true; if (!prog && nc == 1) break; continue; }
      const uint32_t at = s.pos(); int len = s.be16(); if (len < 2) break; const uint32_t next = at + len;
      if (m == 0xDB) while (s.pos() < next) { int t = s.get(); if (t < 0) break; for (int i = 0; i < 64; i++) qt[t & 3][i] = t >> 4 ? s.be16() : s.get(); }
      else if (m == 0xC4) while (s.pos() < next) { int t = s.get(), n = 0; if (t < 0) break; Huf& k = hf[t >> 4 & 1][t & 3]; for (int i = 1; i <= 16; i++) n += k.cnt[i] = s.get(); if (n > 256) return fail("Broken JPG"); for (int i = 0; i < n; i++) k.sym[i] = s.get(); k.ok = true; }
      else if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
        if (fit.sum) return fail("Broken JPG"); prog = m == 0xC2; s.get(); h = s.be16(); w = s.be16(); nc = s.get(); if (nc < 1 || nc > 4 || w < 1 || h < 1) return fail("Broken JPG");
        for (int i = 0; i < nc; i++) { c[i].id = s.get(); int v = s.get(); c[i].hs = v >> 4; c[i].vs = v & 15; c[i].q = s.get() & 3; if (c[i].hs < 1 || c[i].hs > 4 || c[i].vs < 1 || c[i].vs > 4) return fail("Broken JPG"); }
        if (!fit.begin(w, h, orient)) return fail("Not enough memory"); if (prog) { bw = (w + 8 * maxH() - 1) / (8 * maxH()) * c[0].hs; bh = (h + 8 * maxV() - 1) / (8 * maxV()) * c[0].vs; dcs = (int16_t*)bigCalloc(bw * bh * 2); if (!dcs) return fail("Not enough memory"); }
      } else if (m == 0xC3 || (m > 0xC4 && m < 0xD0 && m != 0xC8 && m != 0xCC)) return fail("Unsupported JPG");
      else if (m == 0xDD) rst = s.be16();
      else if (m == 0xE1 && len > 20) {                      // EXIF: як тримали телефон
        uint8_t x[14]; for (uint8_t& v : x) v = s.get(); if (!memcmp(x, "Exif", 4)) { const bool le = x[6] == 'I'; auto r16 = [&] { return le ? s.le16() : s.be16(); }; uint32_t off = le ? x[10] | x[11] << 8 : x[12] << 8 | x[13]; s.seek(at + 2 + 6 + off); int n = r16(); for (int i = 0; i < n && i < 64 && s.pos() < next; i++) { int tag = r16(); s.skip(6); int v = r16(); s.skip(2); if (tag == 0x112) { if (v == 3 || v == 6 || v == 8) orient = v; break; } } }
      }
      s.seek(next);
    }
    if (!any) return fail("Broken JPG"); if (prog) for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) flat(x, y, dcs[y * bw + x] * qt[c[0].q][0] / 8 + 128);
    return true;
  }
};

bool mediaLoadImage(const char* path, MediaPic& out, char* err, size_t en) {
  std::unique_ptr<Src> s(new (std::nothrow) Src()); std::unique_ptr<Fit> f(new (std::nothrow) Fit()); if (!s || !f) { strlcpy(err, "Not enough memory", en); return false; }
  if (!s->open(path)) { strlcpy(err, "Can't open", en); return false; } int a = s->get(), b = s->get(); s->seek(0); bool ok = false;      // формат — за вмістом, а не за назвою
  if (a == 0x89 && b == 'P') { std::unique_ptr<Png> p(new (std::nothrow) Png(*s, *f, err, en)); ok = p && p->run(); }
  else if (a == 0xFF && b == 0xD8) { std::unique_ptr<Jpg> p(new (std::nothrow) Jpg(*s, *f, err, en)); ok = p && p->run(); }
  else { strlcpy(err, "Unknown picture", en); return false; }
  if (!ok) return false; uint8_t* g = (uint8_t*)bigAlloc(f->w * f->h); if (!g) { strlcpy(err, "Not enough memory", en); return false; }
  f->gray(g); out.bits = ditherFS(g, f->w, f->h); free(g); out.w = f->w; out.h = f->h; return out.bits;
}

// ═══════════ GIF ═════════════════════════════════════════════════════════════
// Кадр розкодовується порціями: великий GIF грає повільніше, але меню й кнопки живі.
struct Gif {
  Src s; Fit fit; int w = 0, h = 0; uint8_t gpal[256], lpal[256]; uint8_t* cv = nullptr; uint8_t* seen = nullptr; uint32_t start = 0;      // cv — полотно у сірих, seen — чи точку вже намальовано
  int fx, fy, fw, fh, lace, px, py, passN, trans = -1, disp = 0, delay = 10; bool useL = false; int ox = 0, oy = 0, ow = 0, oh = 0, odisp = 0;
  uint16_t pre[4096]; uint8_t suf[4096], stk[4097]; int minc, size, clear, next, prev, first, sp; uint32_t acc; int nb, blk; bool endLzw;
  enum { HEAD, PIX, SCALE, READY, FAIL } st = HEAD; int sy = 0, lo = -1, hi = 0; uint8_t img[2][1024]; int show = 0; uint32_t due = 0, idx = 0, shown = 0; bool any = false; int frames = 0; uint8_t g[128 * 64];
  ~Gif() { free(cv); free(seen); }
  bool open(const char* p, char* err, size_t en) {
    uint8_t m[6]; if (!s.open(p)) { strlcpy(err, "Can't open", en); return false; } for (uint8_t& v : m) v = s.get(); if (memcmp(m, "GIF8", 4)) { strlcpy(err, "Not a GIF", en); return false; }
    w = s.le16(); h = s.le16(); int f = s.get(); s.skip(2); memset(gpal, 0, 256); if (f & 0x80) pal(gpal, 2 << (f & 7)); start = s.pos();
    if (w < 1 || h < 1 || (uint32_t)w * h > 700000) { strlcpy(err, "GIF is too big", en); return false; } cv = (uint8_t*)bigCalloc(w * h); seen = (uint8_t*)bigCalloc((w * h + 7) / 8); if (!cv || !seen || !fit.begin(w, h)) { strlcpy(err, "Not enough memory", en); return false; }
    memset(img, 0, sizeof img); return true;
  }
  void pal(uint8_t* p, int n) { for (int i = 0; i < n; i++) { int r = s.get(), a = s.get(), b = s.get(); p[i] = lum(r, a, b); } }
  void erase(int x0, int y0, int ww, int hh) { for (int y = y0; y < y0 + hh && y < h; y++) for (int x = x0; x < x0 + ww && x < w; x++) { int i = y * w + x; cv[i] = 0; seen[i >> 3] &= ~(1 << (i & 7)); } }
  void header() {                                          // до наступного кадру
    trans = -1; delay = 10; disp = 0;
    for (int guard = 0; guard < 4000; guard++) {
      int b = s.get();
      if (b == 0x21) { int t = s.get(); if (t == 0xF9) { s.get(); int f = s.get(); delay = s.le16(); int x = s.get(); disp = f >> 2 & 7; trans = f & 1 ? x : -1; s.get(); } else for (int n; (n = s.get()) > 0;) s.skip(n); continue; }
      if (b == 0x2C) {
        if (any && odisp == 2) erase(ox, oy, ow, oh); fx = s.le16(); fy = s.le16(); fw = s.le16(); fh = s.le16(); int f = s.get(); if (f < 0 || fw < 1 || fh < 1) break; lace = f & 0x40; useL = f & 0x80; if (useL) { memset(lpal, 0, 256); pal(lpal, 2 << (f & 7)); }
        minc = s.get(); if (minc < 2 || minc > 8) break; clear = 1 << minc; size = minc + 1; next = clear + 2; prev = -1; sp = 0; acc = nb = blk = 0; endLzw = false; px = py = passN = 0; ox = fx; oy = fy; ow = fw; oh = fh; odisp = disp; st = PIX; return;
      }
      if (b == 0x3B || b < 0) { if (!frames) break; if (!total) total = frames; if (frames == 1) { single = true; st = READY; due = 0xFFFFFFFF; return; } s.seek(start); frames = 0; erase(0, 0, w, h); any = false; continue; }      // по колу
      break;                                               // сміття
    }
    st = FAIL;
  }
  int total = 0; bool single = false;
  int code() { while (nb < size) { if (!blk) { blk = s.get(); if (blk <= 0) { blk = 0; return -1; } } int b = s.get(); if (b < 0) return -1; blk--; acc |= (uint32_t)b << nb; nb += 8; } int c = acc & ((1 << size) - 1); acc >>= size; nb -= size; return c; }
  void put(uint8_t v) {
    if (py < fh) { int x = fx + px, y = fy + py; if (v != trans && x < w && y < h) { int i = y * w + x; cv[i] = (useL ? lpal : gpal)[v]; seen[i >> 3] |= 1 << (i & 7); } }
    if (++px >= fw) { px = 0; if (!lace) py++; else { static const uint8_t ST[4] = {8, 8, 4, 2}, B[4] = {0, 4, 2, 1}; py += ST[passN & 3]; while (py >= fh && passN < 3) py = B[++passN]; } }
  }
  void pixels(int budget) {
    while (budget > 0 && !endLzw) {
      int c = code(); if (c < 0 || c == clear + 1) { endLzw = true; break; } if (c == clear) { size = minc + 1; next = clear + 2; prev = -1; continue; }
      int in = c; if (prev < 0) { if (c >= clear) { endLzw = true; break; } first = c; prev = c; put(c); budget--; continue; }
      if (c >= next) { if (c > next) { endLzw = true; break; } stk[sp++] = first; c = prev; }
      while (c >= clear && sp < 4096) { stk[sp++] = suf[c]; c = pre[c]; } first = c; stk[sp++] = first; if (next < 4096) { pre[next] = prev; suf[next] = first; if (++next == 1 << size && size < 12) size++; } prev = in;
      budget -= sp; while (sp) put(stk[--sp]);
    }
    if (endLzw) { s.skip(blk); blk = 0; if (!s.eof) for (int n; (n = s.get()) > 0;) s.skip(n); any = true; frames++; fit.clear(); sy = 0; st = SCALE; }
  }
  void scale(int budget) {
    for (; sy < h && budget > 0; sy++, budget -= w / 2) for (int x = 0; x < w; x++) { int i = sy * w + x; fit.add(x, sy, cv[i], seen[i >> 3] >> (i & 7) & 1 ? 255 : 0); }
    if (sy < h) return; int a, b; fit.gray(g, lo, hi, &a, &b); if (lo < 0) { lo = a; hi = b; } if (total == 1 || single) { } ditherBayer(g, fit.w, fit.h, img[show ^ 1]); st = READY;
  }
  const uint8_t* frame(bool paused) {
    if (!paused) { uint32_t t0 = micros(); while (micros() - t0 < 5000 && st != READY && st != FAIL) { if (st == HEAD) header(); else if (st == PIX) pixels(3000); else scale(6000); }      // не більше 5 мс на кадр інтерфейсу
      if (st == READY && !single && (int32_t)(millis() - due) >= 0) { show ^= 1; shown = frames; due = millis() + (delay < 2 ? 100 : delay * 10); st = HEAD; } }
    return img[show];
  }
};
static Gif* gif = nullptr;
bool gifOpen(const char* p, char* err, size_t en) { gifClose(); void* m = bigAlloc(sizeof(Gif)); if (!m) { strlcpy(err, "Not enough memory", en); return false; } gif = new (m) Gif(); if (gif->open(p, err, en)) { gif->due = millis(); return true; } gifClose(); return false; }
void gifClose() { if (gif) { gif->~Gif(); free(gif); gif = nullptr; } }
const uint8_t* gifFrame(int& w, int& h, bool paused) { if (!gif) return nullptr; const uint8_t* b = gif->frame(paused); w = gif->fit.w; h = gif->fit.h; return gif->shown ? b : nullptr; }
uint32_t gifIndex() { return gif ? gif->shown : 0; }

// ═══════════ MIDI ════════════════════════════════════════════════════════════
// Бузер грає одну ноту за раз: беремо найвищу з тих, що звучать (зазвичай це мелодія). Ударні (канал 10) пропускаємо.
struct MEv { uint32_t t; uint32_t v; };                     // v: 0x1000000 | темп мкс/чверть, або нота | увімк << 8
int midiLoad(const char* path, MidiNote*& out) {
  out = nullptr; std::unique_ptr<Src> s(new (std::nothrow) Src()); if (!s || !s->open(path)) return 0; if (s->be32() != 0x4D546864) return 0; uint32_t hl = s->be32(); s->be16(); int tr = s->be16(), div = s->be16(); if (div < 1 || div & 0x8000) return 0; s->skip(hl - 6);
  const int MAXE = 24000; MEv* ev = (MEv*)bigAlloc(MAXE * sizeof(MEv)); if (!ev) return 0; int n = 0;
  auto var = [&] { uint32_t v = 0; for (int i = 0; i < 4; i++) { int c = s->get(); if (c < 0) break; v = v << 7 | (c & 127); if (!(c & 128)) break; } return v; };
  for (int k = 0; k < tr && !s->eof; k++) {
    uint32_t id = s->be32(), len = s->be32(), end = s->pos() + len, t = 0; if (id != 0x4D54726B) { s->seek(end); continue; } int run = 0; esp_task_wdt_reset();
    while (s->pos() < end && !s->eof && n < MAXE) {
      t += var(); int c = s->get(); if (c < 0) break; int d1;
      if (c == 0xFF) { int ty = s->get(); uint32_t l = var(); if (ty == 0x51 && l == 3) { uint32_t v = s->get() << 16; v |= s->get() << 8; v |= s->get(); ev[n++] = {t, 0x1000000 | (v & 0xFFFFFF)}; } else s->skip(l); if (ty == 0x2F) break; continue; }
      if (c == 0xF0 || c == 0xF7) { s->skip(var()); continue; } if (c & 0x80) { run = c; d1 = s->get(); } else d1 = c; const int hiN = run >> 4; if (hiN < 8) break;
      if (hiN == 0xC || hiN == 0xD) continue; int d2 = s->get(); if ((hiN == 9 || hiN == 8) && (run & 15) != 9) ev[n++] = {t, (uint32_t)(d1 & 127) | (hiN == 9 && d2 > 0 ? 256u : 0u)};
    }
    s->seek(end);
  }
  std::stable_sort(ev, ev + n, [](const MEv& a, const MEv& b) { return a.t < b.t || (a.t == b.t && (a.v & 256) < (b.v & 256) && !((a.v | b.v) >> 24)); });
  const int MAXN = 6000; out = (MidiNote*)bigAlloc(MAXN * sizeof(MidiNote)); int m = 0; uint8_t on[128] = {0}; uint32_t tempo = 500000, last = 0; double ms = 0, begun = 0; int cur = 0; bool started = false;
  for (int i = 0; out && i <= n && m < MAXN; i++) {
    uint32_t t = i < n ? ev[i].t : last; ms += (double)(t - last) * tempo / div / 1000; last = t; if (i < n) { if (ev[i].v >> 24) tempo = max(1u, ev[i].v & 0xFFFFFF); else { uint8_t& q = on[ev[i].v & 127]; if (ev[i].v & 256) q++; else if (q) q--; } if (i + 1 < n && ev[i + 1].t == t) continue; }
    int top = 0; for (int k = 127; k > 0 && !top; k--) if (on[k]) top = k; const bool again = i < n && !(ev[i].v >> 24) && ev[i].v & 256 && (int)(ev[i].v & 127) == top; if (top == cur && !again && i < n) continue;
    int d = (int)(ms - begun); if (d > 0 && (started || cur)) { while (d > 0 && m < MAXN) { int p = min(d, 1500); out[m++] = {(uint16_t)(cur ? 440 * powf(2, (cur - 69) / 12.0f) : 0), (uint16_t)p}; d -= p; } started = true; } begun = ms; cur = top;
  }
  free(ev); if (!m) { free(out); out = nullptr; } return m;
}
#endif
