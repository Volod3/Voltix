// GameOS — детектор накладань тексту (лише емулятор)
// Кожен напис порівнюється з тим, що вже є на екрані: якщо він ліг на літери іншого напису, які ніхто не стер,
// або виліз за лівий чи правий край і тримається так довше ніж 20 кадрів, у stderr іде рядок «[text] …».
#include "../../src/voltix.h"
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdlib>

struct Ink { std::string s; uint8_t mask[1024], val[1024]; /* val — весь екран після напису */ int x0, y0, x1, y1; };
static std::vector<Ink> inks;
static std::map<std::string, int> seen;            // проблема → скільки кадрів поспіль
static std::set<std::string> now, told;
static bool on() { static int v = -1; if (v < 0) v = getenv("TEXTCHECK") != nullptr; return v; }

template <class F> static u8g2_uint_t traced(int x, int y, const char* s, F draw) {
  if (!on() || !s || !*s || u8g2.inTransition()) return draw();
  uint8_t* b = u8g2.getBufferPtr(); static uint8_t was[1024]; memcpy(was, b, 1024);
  u8g2_uint_t w = draw();
  Ink k; k.s = s; k.x0 = 128; k.y0 = 64; k.x1 = k.y1 = -1;
  for (int i = 0; i < 1024; i++) {
    k.mask[i] = was[i] ^ b[i]; k.val[i] = b[i];
    if (k.mask[i]) { int c = i & 127, p = i >> 7; k.x0 = min(k.x0, c); k.x1 = max(k.x1, c); for (int r = 0; r < 8; r++) if (k.mask[i] >> r & 1) { k.y0 = min(k.y0, p * 8 + r); k.y1 = max(k.y1, p * 8 + r); } }
  }
  if (k.x1 < 0) return w;                          // за вікном відсікання — нічого не намальовано
  std::string at = std::string(modeName(currentMode)) + ": ";
  const u8g2_t* g = u8g2.getU8g2(); const bool rolls = g->clip_x1 - g->clip_x0 < 128;      // довгий текст їде у власному віконці — так і задумано
  if (!rolls && (x < 0 || x + (int)w > 129)) now.insert(at + "за краєм «" + k.s + "» x=" + std::to_string(x));
  for (const Ink& o : inks) {
    if (o.x1 < k.x0 || o.x0 > k.x1 || o.y1 < k.y0 || o.y0 > k.y1) continue;
    int hit = 0, changed = 0, area = 0;
    for (int p = k.y0 >> 3; p <= k.y1 >> 3; p++) for (int c = max(k.x0, o.x0); c <= min(k.x1, o.x1); c++) {
      int i = p * 128 + c; uint8_t rows = 0; for (int r = 0; r < 8; r++) if (p * 8 + r >= k.y0 && p * 8 + r <= k.y1) rows |= 1 << r;
      changed += __builtin_popcount((o.val[i] ^ was[i]) & rows); area += __builtin_popcount(rows);
      hit += __builtin_popcount(o.mask[i] & rows & ~(o.val[i] ^ was[i]));        // чужі літери досі на місці
    }
    if (hit > 3 && changed * 8 < area && o.s != k.s) now.insert(at + "«" + k.s + "» на «" + o.s + "»");
  }
  inks.push_back(k);
  return w;
}
u8g2_uint_t VoltixDisplay::drawStr(int x, int y, const char* s) { return traced(x, y, s, [&] { return U8G2::drawStr(x, y, s); }); }
u8g2_uint_t VoltixDisplay::drawUTF8(int x, int y, const char* s) { return traced(x, y, s, [&] { return U8G2::drawUTF8(x, y, s); }); }

// Список стоїть: сусідні рядки не мають торкатися бульбашки, а вміст вибраного — її країв
void rowCheck(int cy, int h, int right, int top, int bottom) {
  if (!on() || u8g2.inTransition()) return;
  const uint8_t* b = u8g2.getBufferPtr(); std::string at = std::string(modeName(currentMode)) + ": ";
  int px = 0; auto ink = [&](int y, int x1) { int n = 0; if (y >= top && y < bottom && y < 64) for (int x = 1; x < x1; x++) if (b[(y >> 3) * 128 + x] >> (y & 7) & 1) { n++; px = x; } return n; };
  if (ink(cy - 1, right - 1)) now.insert(at + "рядок згори впритул до бульбашки y=" + std::to_string(cy) + " x=" + std::to_string(px));
  if (cy > 0 && cy - 1 < top) { int n = 0; for (int x = 1; x < right - 1; x++) n += b[((cy - 1) >> 3) * 128 + x] >> ((cy - 1) & 7) & 1; if (n > 20) now.insert(at + "бульбашка впритул до лінії над нею y=" + std::to_string(cy)); }
  if (ink(cy + h, right - 1)) now.insert(at + "рядок знизу впритул до бульбашки y=" + std::to_string(cy) + " x=" + std::to_string(px));
  if (h >= 16 && (ink(cy, right - 1) || ink(cy + h - 1, right - 1))) now.insert(at + "вміст вибраного рядка на краю бульбашки y=" + std::to_string(cy) + " x=" + std::to_string(px));
}
void textCheckReset() { inks.clear(); now.clear(); }   // після сповіщень
void textCheckFrame() {                            // з sendBuffer(): кадр готовий
  if (!on()) return;
  for (auto it = seen.begin(); it != seen.end();) if (!now.count(it->first)) it = seen.erase(it); else ++it;
  for (auto& p : now) if (++seen[p] == 20 && told.insert(p).second) fprintf(stderr, "[text] %s\n", p.c_str());
  now.clear(); inks.clear();
}
