// GameOS — картинки ігор Arduboy (див. pics.h)
#include "../voltix.h"
#include "pics.h"
#include "board.h"
#if HAS_ARDUBOY
#if defined(GAMEOS_EMU)
#include <string>
static std::string packS;
static const uint8_t* pack() { std::string& s = packS; if (s.empty()) { FILE* f = fopen("../../docs/arduboy.pic", "rb"); if (f) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, f)) > 0) s.append(t, n); fclose(f); } } return s.size() > 5000 ? (const uint8_t*)s.data() : nullptr; }
const uint8_t* picPack(size_t& n) { const uint8_t* p = pack(); n = packS.size(); return p; }
#else
extern const uint8_t PICS[] asm("_binary_docs_arduboy_pic_start"), PICS_END[] asm("_binary_docs_arduboy_pic_end");
static const uint8_t* pack() { return PICS; }
const uint8_t* picPack(size_t& n) { n = PICS_END - PICS; return PICS; }
#endif
// Файл: «VPIC», кількість ігор (u16), кадрів на гру (u16), таблиця імовірностей 4096 Б, хеші (назва, файл) по 4 Б, зміщення кадрів по 3 Б, дані
static const int HEAD = 8, PROB = 4096;
static uint32_t rd(const uint8_t* p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static uint32_t nameHash(const char* s) {               // лише латинські літери й цифри, без великих: «Hopper.hex» = «hopper»
  const char* e = strrchr(s, '.'); if (!e || strcasecmp(e, ".hex")) e = s + strlen(s); const char* b = strrchr(s, '/'); if (b) s = b + 1;
  uint32_t h = 2166136261u; for (; s < e; s++) if (isalnum((uint8_t)*s)) h = (h ^ (uint8_t)tolower((uint8_t)*s)) * 16777619u; return h;
}
int picFind(const char* name) {
  const uint8_t* p = pack(); if (!p) return -1; const int n = rd(p + 4, 2); const uint32_t h = nameHash(name); const uint8_t* t = p + HEAD + PROB;
  for (int k = 0; k < 2; k++) for (int i = 0; i < n; i++) if (rd(t + i * 8 + k * 4, 4) == h) return i;      // спершу за назвами, потім за файлами
  return -1;
}
bool picGet(int i, int frame, uint8_t* out) {
  const uint8_t* p = pack(); if (!p || i < 0 || !out) return false; const int n = rd(p + 4, 2), fr = rd(p + 6, 2); if (i >= n || frame >= fr) return false;
  const uint8_t *prob = p + HEAD, *off = prob + PROB + n * 8, *data = off + (n * fr + 1) * 3; const int k = i * fr + frame; const uint32_t a = rd(off + k * 3, 3), b = rd(off + k * 3 + 3, 3); if (a >= b) return false;
  const uint8_t *d = data + a, *end = data + b; auto next = [&]() -> uint32_t { return d < end ? *d++ : 0; };
  uint32_t x1 = 0, x2 = 0xFFFFFFFFu, x = 0; for (int q = 0; q < 4; q++) x = x << 8 | next();
  uint8_t rows[3][136]; memset(rows, 0, sizeof rows); memset(out, 0, 1024);
  for (int y = 0; y < 64; y++) {
    uint8_t *r0 = rows[y % 3] + 4, *r1 = rows[(y + 2) % 3] + 4, *r2 = rows[(y + 1) % 3] + 4; memset(r0 - 4, 0, 136); uint8_t* o = out + (y >> 3) * 128; const uint8_t bit = 1 << (y & 7);
    for (int c = 0; c < 128; c++) {
      const int cx = r0[c - 1] | r0[c - 2] << 1 | r0[c - 3] << 2 | r0[c - 4] << 3 | r1[c - 2] << 4 | r1[c - 1] << 5 | r1[c] << 6 | r1[c + 1] << 7 | r1[c + 2] << 8 | r2[c - 1] << 9 | r2[c] << 10 | r2[c + 1] << 11;
      const uint32_t mid = x1 + (x2 - x1 >> 8) * prob[cx];
      if (x <= mid) { x2 = mid; r0[c] = 1; o[c] |= bit; } else x1 = mid + 1;
      while (!((x1 ^ x2) & 0xFF000000u)) { x1 <<= 8; x2 = x2 << 8 | 255; x = x << 8 | next(); }
    }
  }
  return true;
}
// Чотири точки в одну; дві з чотирьох — через шахівницю, щоб сірі поля лишались сірими
static void half(const uint8_t* pic, uint8_t* o) {
  memset(o, 0, 256);
  for (int y = 0; y < 32; y++) { const uint8_t* s = pic + (y >> 2) * 128; const int sh = (y & 3) * 2;
    for (int x = 0; x < 64; x++) { const uint8_t l = s[x * 2] >> sh & 3, r = s[x * 2 + 1] >> sh & 3; const int n = (l & 1) + (l >> 1) + (r & 1) + (r >> 1); if (n > 2 || (n == 2 && ((x + y) & 1 || l == 3 || r == 3 || (l & r)))) o[(y >> 3) * 64 + x] |= 1 << (y & 7); } }
}
// Гра, яку зараз видно: обидва кадри цілими і зменшеними; old — те, що було на її місці до того
struct Live { uint32_t name; int id; bool has[2], got2; uint8_t full[2][1024], th[2][256], old[256]; uint32_t t0; };
static Live* lv = nullptr; static const uint32_t TURN = 2600, WIPE = 260;
static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
static uint32_t say(const char* s) { uint32_t h = 2166136261u; for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u; return h | 1; }
static bool mix(int x, int y, float edge) { return x + (BAYER[(y & 3) * 4 + (x & 3)] - 8) * 0.7f < edge; }      // ліворуч від межі, що сиплеться
static int turnAt(uint32_t e, float& edge) { const uint32_t c = e % TURN; edge = c < WIPE ? c * 76.0f / WIPE - 6 : 99; return e / TURN & 1; }
static bool open(const char* name) {
  if (!lv) { lv = (Live*)bigCalloc(sizeof(Live)); if (!lv) return false; } const uint32_t h = say(name);
  if (lv->name != h) {
    if (lv->name) { float e; const int k = turnAt(millis() - lv->t0, e); memcpy(lv->old, lv->th[lv->has[k] ? k : 0], 256); } lv->name = h; lv->id = picFind(name); lv->t0 = millis(); lv->got2 = false; lv->has[1] = false;
    lv->has[0] = picGet(lv->id, 0, lv->full[0]); if (lv->has[0]) half(lv->full[0], lv->th[0]);
    else {                                               // картинки немає (своя гра): картридж на сітці
      memset(lv->th[0], 0, 256); for (int y = 0; y < 32; y++) for (int x = 0; x < 64; x++) { const bool e = !y || y == 31 || !x || x == 63, in = x > 21 && x < 42 && y > 5 && y < 26; bool on = e || (!in && x % 4 == 2 && y % 4 == 2); if (x >= 24 && x < 40 && y >= 8 && y < 24) on = pgm_read_byte(ICON_ARDUBOY + (y - 8) * 2 + (x - 24 >> 3)) >> (x - 24 & 7) & 1; if (on) lv->th[0][(y >> 3) * 64 + x] |= 1 << (y & 7); }
    }
  } else if (!lv->got2) { lv->got2 = true; lv->has[1] = picGet(lv->id, 1, lv->full[1]); if (lv->has[1]) half(lv->full[1], lv->th[1]); }      // другий кадр — уже наступним кадром екрана
  return lv->has[0];
}
void picTitle(const char* name) { if (open(name)) { lv->t0 = millis() - WIPE; } }
bool picLive(const char* name, int x0, int y0, int top, int bottom) {
  const bool ok = open(name); if (!lv) return false; const uint32_t e = millis() - lv->t0; float edge; int k = turnAt(e, edge); const uint8_t *cur, *was;
  if (e < WIPE) { cur = lv->th[0]; was = lv->old; } else { cur = lv->th[lv->has[k] ? k : 0]; was = lv->th[lv->has[!k] ? !k : 0]; } if (vs.animSpeed == 3) edge = 99;
  uint8_t* b = u8g2.getBufferPtr();
  for (int y = 0; y < 32; y++) { const int yy = y0 + y; if (yy < max(0, top) || yy >= min(64, bottom)) continue; const uint8_t m = 1 << (yy & 7);
    for (int x = 0; x < 64; x++) { const int xx = x0 + x; if (xx < 0 || xx > 127) continue; const uint8_t* s = mix(x, y, edge) ? cur : was; const bool corner = (x < 1 || x > 62) && (y < 1 || y > 30);
      uint8_t& d = b[(yy >> 3) * 128 + xx]; if (s[(y >> 3) * 64 + x] >> (y & 7) & 1 && !corner) d |= m; else d &= ~m; } }
  return ok;
}
bool picZoom(const char* name, int x0, int y0, float k) {
  if (!open(name)) return false; const uint32_t e = millis() - lv->t0; float edge; int c = turnAt(e, edge); if (e < WIPE) { c = 0; edge = 99; } const uint8_t *cur = lv->full[lv->has[c] ? c : 0], *was = lv->full[lv->has[!c] ? !c : 0]; uint8_t* b = u8g2.getBufferPtr();
  if (k > 0.995f) { if (edge > 98 || cur == was) memcpy(b, cur, 1024); else for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) { const uint8_t* s = mix(x / 2, y, edge) ? cur : was; uint8_t &d = b[(y >> 3) * 128 + x], m = 1 << (y & 7); if (s[(y >> 3) * 128 + x] & m) d |= m; else d &= ~m; } return true; }
  const float w = 64 + 64 * k, l = x0 * (1 - k), t = y0 * (1 - k); const int step = (int)(128 * 65536 / w), X0 = (int)roundf(l), Y0 = (int)roundf(t), W = (int)w, H = (int)(w / 2);
  for (int y = 0; y < H; y++) { const int yy = Y0 + y; if (yy < 0 || yy > 63) continue; const int sy = min(63, (int)((int64_t)y * step >> 16)); const uint8_t m = 1 << (yy & 7);
    for (int x = 0; x < W; x++) { const int xx = X0 + x; if (xx < 0 || xx > 127) continue; const int sx = min(127, (int)((int64_t)x * step >> 16)); uint8_t& d = b[(yy >> 3) * 128 + xx]; if (cur[(sy >> 3) * 128 + sx] >> (sy & 7) & 1) d |= m; else d &= ~m; } }
  u8g2.setDrawColor(1); u8g2.drawFrame(max(0, X0 - 1), max(0, Y0 - 1), min(128, W + 2), min(64, H + 2)); return true;
}
#endif
