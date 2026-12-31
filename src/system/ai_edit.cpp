// GameOS — правки коду, які пише ШІ (див. ai_edit.h)
#include "ai_edit.h"
#include "../config.h"
#if HAS_PSRAM
#include <ctype.h>
#include <initializer_list>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void* bigAlloc(size_t n);

// ── Рядки ────────────────────────────────────────────────────────────────────
enum : uint8_t { K_CODE, K_BLANK, K_NOTE, K_DOTS };       // код; порожній; лише коментар; «...» — тут пропущено частину коду
struct Ln { const char* p; uint16_t n; uint8_t k; uint32_t h; uint64_t g[2]; };      // h — рядок без пробілів і коментаря, g — які пари літер у ньому є
struct Lines { Ln* l = nullptr; int n = 0; ~Lines() { free(l); } };

static size_t len(const char* p, const char* e) { const char* q = (const char*)memchr(p, '\n', e - p); return (q ? q : e) - p; }
static bool word(const char* p, size_t n, const char* w) { const size_t k = strlen(w); if (n < k) return false; for (size_t i = 0; i < k; i++) if (tolower((uint8_t)p[i]) != w[i]) return false; return true; }
static void trim(const char*& p, size_t& n) { while (n && isspace((uint8_t)*p)) { p++; n--; } while (n && isspace((uint8_t)p[n - 1])) n--; }

static bool dots(const char* p, size_t n) {              // «...», «-- ...», «-- rest of the code»
  if (n >= 2 && p[0] == '-' && p[1] == '-') { p += 2; n -= 2; trim(p, n);
    for (const char* w : {"rest of", "existing code", "same as", "unchanged", "other code", "remaining", "решта", "далі без змін", "остальн"}) if (word(p, n, w)) return true; }
  if (n >= 3 && !strncmp(p, "...", 3)) return n < 60 && !memchr(p, '(', n) && !memchr(p, '=', n);
  return n >= 3 && !strncmp(p, "\xE2\x80\xA6", 3);
}
static Ln lineOf(const char* p, size_t n) {
  Ln r = {p, (uint16_t)(n > 65535 ? 65535 : n), K_CODE, 2166136261u, {0, 0}}; const char* s = p; size_t m = n; trim(s, m);
  if (!m || (m >= 3 && !strncmp(s, "```", 3))) { r.k = K_BLANK; return r; }
  if (dots(s, m)) { r.k = K_DOTS; return r; }
  const bool note = m >= 2 && s[0] == '-' && s[1] == '-'; char q = 0; uint8_t a = 0; int used = 0;
  for (size_t i = 0; i < m; i++) {
    uint8_t c = s[i];
    if (c == 0xC2 && i + 1 < m && (uint8_t)s[i + 1] == 0xA0) { i++; continue; }            // нерозривний пробіл
    if (c == 0xE2 && i + 2 < m && (uint8_t)s[i + 1] == 0x80) { const uint8_t z = s[i + 2]; if (z == 0x9C || z == 0x9D) { c = '"'; i += 2; } else if (z == 0x98 || z == 0x99) { c = '"'; i += 2; } else if (z == 0x93 || z == 0x94) { c = '-'; i += 2; } }      // «розумні» лапки й тире
    if (c == '\'') c = '"';
    if (!note && !q && c == '-' && i + 1 < m && s[i + 1] == '-') break;                     // коментар у кінці рядка
    if (c == '"' && (!i || s[i - 1] != '\\')) q = !q;
    if (isspace(c)) continue;
    if (c == ';' && !q) continue;
    r.h = (r.h ^ c) * 16777619u; used++;
    const uint32_t b = (uint32_t)(a * 31 + tolower(c)) * 2654435761u >> 25; if (a) r.g[b >> 6] |= 1ull << (b & 63); a = tolower(c);
  }
  if (note) r.k = K_NOTE; else if (!used) r.k = K_BLANK;
  return r;
}
static bool split(const char* p, const char* e, Lines& o) {
  int n = 0; for (const char* q = p; q < e; q += len(q, e) + 1) n++;
  o.l = (Ln*)bigAlloc(sizeof(Ln) * (n + 1)); if (!o.l) return false; o.n = 0;
  for (const char* q = p; q < e && o.n < n;) { const size_t k = len(q, e); o.l[o.n++] = lineOf(q, k); q += k + 1; }
  return true;
}
static int bits(uint64_t v) { return __builtin_popcountll(v); }
static float alike(const Ln& a, const Ln& b) {           // 1 — той самий рядок, 0 — нічого спільного
  if (a.h == b.h) return 1; const int x = bits(a.g[0]) + bits(a.g[1]), y = bits(b.g[0]) + bits(b.g[1]); if (!x || !y) return 0;
  return 1.98f * (bits(a.g[0] & b.g[0]) + bits(a.g[1] & b.g[1])) / (x + y);
}

// ── Один блок правки ─────────────────────────────────────────────────────────
struct Buf { char* b = nullptr; size_t n = 0, cap = 0; ~Buf() { free(b); }
  void add(const char* s, size_t k) { if (n + k + 1 > cap) { const size_t c = (n + k + 1) * 3 / 2 + 256; char* p = (char*)bigAlloc(c); if (!p) return; if (b) { memcpy(p, b, n); free(b); } b = p; cap = c; } memcpy(b + n, s, k); n += k; b[n] = 0; }
  void line(const char* s, size_t k) { while (k && s[k - 1] == '\r') k--; add(s, k); add("\n", 1); }
  char* take() { char* p = b; b = nullptr; n = cap = 0; return p; }
  const char* end() const { return b + n; } };
struct Block { Buf a, b; const char* from; const char* to; bool shut; };      // a — що шукати, b — на що замінити; shut — блок має кінець

enum : uint8_t { M_NONE, M_OPEN, M_MID, M_END, M_FENCE };
static uint8_t mark(const char* p, size_t n, bool words) {
  trim(p, n); if (n < 3) return M_NONE;
  const size_t a = strspn(p, "<"), b = strspn(p, "="), c = strspn(p, ">");
  if (a >= 3) return M_OPEN; if (b >= 3 && (b >= n || isspace((uint8_t)p[b]) || isalpha((uint8_t)p[b]))) return M_MID; if (c >= 3) return M_END;
  if (!strncmp(p, "```", 3)) return M_FENCE;
  if (!words) return M_NONE;                              // без кутових дужок: «**SEARCH:**», «REPLACE WITH»
  while (n && strchr("*#:`-_ >", *p)) { p++; n--; } while (n && strchr("*#:`-_ ", p[n - 1])) n--;
  if (n > 14) return M_NONE;
  if ((n == 6 && word(p, n, "search")) || (n == 4 && word(p, n, "find")) || (n == 8 && word(p, n, "old code"))) return M_OPEN;
  if ((n == 7 && word(p, n, "replace")) || (n == 12 && word(p, n, "replace with")) || (n == 8 && word(p, n, "new code"))) return M_MID;
  return M_NONE;
}
static bool wordy(const char* text) {                     // позначок «<<<» немає зовсім, зате є пара слів SEARCH і REPLACE
  const char* e = text + strlen(text); bool a = false, b = false;
  for (const char* p = text; p < e; p += len(p, e) + 1) { const uint8_t k = mark(p, len(p, e), true); if (k == M_OPEN) { const char* q = p; while (*q == ' ') q++; if (*q == '<') return false; a = true; } else if (k == M_MID && a) b = true; }
  return a && b;
}
// Наступний блок, починаючи з p; false — більше немає
static bool nextBlock(const char* p, const char* e, bool words, Block& o) {
  for (; p < e; p += len(p, e) + 1) if (mark(p, len(p, e), words) == M_OPEN) break;
  if (p >= e) return false;
  o.from = p; o.shut = false; o.to = e; int part = 0; bool fence = false; p += len(p, e) + 1;
  for (; p < e; p += len(p, e) + 1) {
    const size_t n = len(p, e); const uint8_t k = mark(p, n, words);
    if (k == M_OPEN) { o.shut = part == 1; o.to = p; return true; }                         // почався наступний: цей просто не закрили
    if (k == M_MID && !part) { part = 1; fence = false; continue; }
    if (k == M_END) { o.shut = part == 1; o.to = p + n < e ? p + n + 1 : e; return true; }
    if (k == M_MID) { o.shut = true; o.to = p; continue; }                                  // друга риска «===» замість «>>>»
    if (k == M_FENCE) { if (!part) continue; if (!o.b.n && !fence) { fence = true; continue; } o.shut = true; o.to = words || fence ? (p + n < e ? p + n + 1 : e) : p; return true; }
    (part ? o.b : o.a).line(p, n);
  }
  if (part == 1 && !o.shut) o.shut = false;
  return true;
}

// ── Diff ─────────────────────────────────────────────────────────────────────
static bool isDiff(const char* t, const char*& a, const char*& z) {       // ```diff … ``` або рядки @@ … @@
  const char* e = t + strlen(t); a = nullptr; int plus = 0, minus = 0; bool in = false;
  for (const char* p = t; p < e; p += len(p, e) + 1) {
    const size_t n = len(p, e);
    if (!in) { if ((n >= 7 && !strncmp(p, "```diff", 7)) || (n >= 8 && !strncmp(p, "```patch", 8))) { a = p + n + 1; in = true; } else if (n > 4 && !strncmp(p, "@@", 2)) { a = p; in = true; } continue; }
    if (n >= 3 && !strncmp(p, "```", 3)) { z = p; return a < z && (plus || minus); }
    plus += *p == '+'; minus += *p == '-';
  }
  z = e; return in && a && a < z && (plus || minus);
}

// ── Де це в коді ─────────────────────────────────────────────────────────────
struct Hit { int a = -1, b = -1; float s = 0; int16_t* at = nullptr; };   // рядки коду [a, b); at[i] — рядок коду для i-го рядка пошуку або −1
static bool skip(const Ln& l, bool notes) { return l.k == K_BLANK || (notes && l.k == K_NOTE); }

static bool exact(const Lines& c, const Lines& s, bool notes, Hit& h) {
  int need = 0; for (int i = 0; i < s.n; i++) { if (s.l[i].k == K_DOTS) return false; need += !skip(s.l[i], notes); } if (!need) return false;
  for (int st = 0; st < c.n; st++) {
    if (skip(c.l[st], notes)) continue;
    int x = st, i = 0; for (; i < s.n; i++) {
      if (skip(s.l[i], notes)) { h.at[i] = -1; continue; }
      while (x < c.n && skip(c.l[x], notes)) x++;
      if (x >= c.n || c.l[x].h != s.l[i].h || c.l[x].k != s.l[i].k) break; h.at[i] = x++;
    }
    if (i == s.n) { h.a = st; h.b = x; h.s = 1; return true; }
  }
  return false;
}
// Найсхожіше місце: рядки можна й пропускати — і зайвий рядок у пошуку, і забутий рядок коду, лише за це знімаються бали
static bool fuzzy(const Lines& c, const Lines& s, Hit& h) {
  int need = 0; for (int i = 0; i < s.n; i++) need += s.l[i].k == K_CODE; if (!need || s.n > 400 || (long)s.n * c.n > 400000) return false;
  const int W = c.n + 1; float* f = (float*)bigAlloc(sizeof(float) * W * 2); uint8_t* d = (uint8_t*)bigAlloc((size_t)W * (s.n + 1)); if (!f || !d) { free(f); free(d); return false; }
  float *u = f, *v = f + W; enum { D_NO, D_BOTH, D_CODE, D_FIND };
  for (int j = 0; j < W; j++) { u[j] = 0; d[j] = D_NO; }
  for (int i = 1; i <= s.n; i++) {
    const Ln& q = s.l[i - 1]; const bool free1 = q.k != K_CODE, gap = q.k == K_DOTS || (i > 1 && s.l[i - 2].k == K_DOTS); uint8_t* r = d + (size_t)W * i;
    v[0] = u[0] - (free1 ? 0 : 0.5f); r[0] = D_FIND;
    for (int j = 1; j < W; j++) {
      const Ln& w = c.l[j - 1]; float best = u[j] - (free1 ? 0 : 0.5f); uint8_t how = D_FIND;
      if (q.k == K_CODE && w.k == K_CODE) { const float a = alike(q, w), g = a >= 1 ? 1 : 0.7f * a; if (a >= 0.55f && u[j - 1] + g > best) { best = u[j - 1] + g; how = D_BOTH; } }      // точний збіг через рядок певніший за схожий сусідній
      const float g = v[j - 1] - (gap || w.k != K_CODE ? 0.0005f : i == s.n ? 9 : 0.25f); if (g > best) { best = g; how = D_CODE; }
      v[j] = best; r[j] = how;
    }
    float* t = u; u = v; v = t;
  }
  // кінець місця — найбільша сума; друге таке саме місце деінде означає, що вгадувати не можна
  int e = 0; for (int j = 1; j < W; j++) if (u[j] > u[e] + 0.001f) e = j;
  auto walk = [&](int j, int16_t* at) { int i = s.n, first = j; while (i > 0) { const uint8_t k = d[(size_t)W * i + j]; if (k == D_BOTH) { if (at) at[i - 1] = j - 1; first = j - 1; i--; j--; } else if (k == D_CODE) j--; else { if (at) at[i - 1] = -1; i--; } } return first; };
  const float top = u[e]; h.a = walk(e, h.at); h.b = e; bool twice = false;
  for (int j = 1; j < W && !twice; j++) if (j != e && u[j] > top - 0.04f * need - 0.02f && (j <= h.a || walk(j, nullptr) >= h.b)) twice = true;
  int same = 0, last = h.a - 1; bool gap = false;
  for (int i = 0; i < s.n; i++) {                          // наскільки місце справді схоже
    if (s.l[i].k == K_DOTS) gap = true; if (h.at[i] < 0) { h.s -= s.l[i].k == K_CODE ? 0.5f : 0; continue; }
    if (!gap) for (int j = last + 1; j < h.at[i]; j++) h.s -= c.l[j].k == K_CODE ? 0.25f : 0; gap = false; last = h.at[i];
    const float a = alike(s.l[i], c.l[h.at[i]]); h.s += a; same += a >= 1;
  }
  h.s /= need;
  free(f); free(d);
  return h.a >= 0 && h.a < h.b && !twice && h.s >= (need == 1 ? 0.78f : need == 2 ? 0.74f : same ? 0.62f : 0.72f);
}

// ── Функції ──────────────────────────────────────────────────────────────────
// Прохід по коду Lua: рядки й коментарі пропускаємо, рахуємо вкладеність блоків
struct Lex {
  const char *p, *e; int depth = 0; const char* w = nullptr; size_t n = 0;
  Lex(const char* a, const char* b) : p(a), e(b) {}
  bool longStr() { const char* q = p + 1; int k = 0; while (q < e && *q == '=') { q++; k++; } if (q >= e || *q != '[') return false; for (q++; q < e; q++) if (*q == ']') { const char* z = q + 1; int m = 0; while (z < e && *z == '=') { z++; m++; } if (m == k && z < e && *z == ']') { p = z + 1; return true; } } p = e; return true; }
  bool next() {                                           // наступне слово; глибина — вже після нього
    while (p < e) {
      const char c = *p;
      if (c == '-' && p + 1 < e && p[1] == '-') { p += 2; if (p < e && *p == '[' && longStr()) continue; while (p < e && *p != '\n') p++; continue; }
      if (c == '[' && longStr()) continue;
      if (c == '"' || c == '\'') { p++; while (p < e && *p != c && *p != '\n') p += *p == '\\' && p + 1 < e ? 2 : 1; p++; continue; }
      if (isalpha((uint8_t)c) || c == '_') {
        w = p; while (p < e && (isalnum((uint8_t)*p) || *p == '_')) p++; n = p - w;
        if (is("function") || is("if") || is("do") || is("repeat")) depth++; else if (is("end") || is("until")) depth--;
        return true;
      }
      if (isdigit((uint8_t)c)) { while (p < e && (isalnum((uint8_t)*p) || *p == '.')) p++; continue; }
      p++;
    }
    return false;
  }
  bool is(const char* k) const { return n == strlen(k) && !strncmp(w, k, n); }
};
struct Fn { char name[40]; const char* a; const char* b; };                // [a, b) — уся функція від початку рядка до кінця рядка з end
static bool nextFn(Lex& x, const char* base, Fn& o) {
  const char* was = nullptr; size_t wn = 0;                // слово перед function: «local function f» або «f = function»
  while (x.next()) {
    if (!x.is("function") || x.depth != 1) { if (!x.depth) { was = x.w; wn = x.n; } continue; }
    const char* fw = x.w; const char* q = x.p; while (q < x.e && (*q == ' ' || *q == '\t')) q++; size_t k = 0;
    if (q < x.e && (isalpha((uint8_t)*q) || *q == '_')) { while (q < x.e && k < sizeof o.name - 1 && (isalnum((uint8_t)*q) || strchr("_.:", *q))) o.name[k++] = *q++; }
    else if (was && wn < sizeof o.name) { const char* z = was + wn; while (*z == ' ') z++; if (*z == '=') { memcpy(o.name, was, wn); k = wn; } }
    o.name[k] = 0; o.a = fw; while (o.a > base && o.a[-1] != '\n') o.a--;
    while (x.depth > 0 && x.next()) {}
    if (x.depth > 0) return false;                         // функція не закінчена
    o.b = x.p; const char* nl = o.b; while (nl < x.e && *nl != '\n') nl++;
    { const char* z = o.b; while (z < nl && isspace((uint8_t)*z)) z++; if (z == nl || (z + 1 < nl && z[0] == '-' && z[1] == '-')) o.b = nl; }
    if (k) return true;
  }
  return false;
}
static bool findFn(const char* code, const char* name, Fn& o) { Lex x(code, code + strlen(code)); while (nextFn(x, code, o)) if (!strcmp(o.name, name)) return true; return false; }
static bool put(char*& code, const char* a, const char* b, const char* s, size_t n) {      // [a, b) → s
  const size_t h = a - code, z = strlen(b); char* o = (char*)bigAlloc(h + n + z + 3); if (!o) return false; size_t w = h; memcpy(o, code, h);
  if (w && o[w - 1] != '\n') o[w++] = '\n'; memcpy(o + w, s, n); w += n; if (n && o[w - 1] != '\n' && z && *b != '\n') o[w++] = '\n'; memcpy(o + w, b, z + 1); free(code); code = o; return true;
}

int aiEditParts(char*& code, const char* part, size_t n) {
  int done = 0; const char* e = part + n; Lex x(part, e); Fn f, g; const char* seen = part;
  // рядки між функціями: «local speed = 90» — змінюємо однойменний рядок або дописуємо перед першою функцією
  auto between = [&](const char* a, const char* b) {
    for (const char* p = a; p < b; p += len(p, b) + 1) {
      const size_t k = len(p, b); const Ln l = lineOf(p, k); if (l.k != K_CODE || strncmp(p, "local ", 6)) continue;
      size_t m = 6; while (m < k && (isalnum((uint8_t)p[m]) || p[m] == '_')) m++; if (m == 6) continue;
      const char* at = nullptr; size_t an = 0, first = 0; bool same = false; const char* ce = code + strlen(code);
      for (const char* c = code; c < ce; c += len(c, ce) + 1) { const size_t cn = len(c, ce); if (!first && (word(c, cn, "function ") || word(c, cn, "local function "))) first = c - code + 1; if (cn >= m && !strncmp(c, p, m) && !(isalnum((uint8_t)c[m]) || c[m] == '_')) { at = c; an = cn; same = lineOf(c, cn).h == l.h; break; } }
      if (same) continue; const char* q = at ? at : code + (first ? first - 1 : strlen(code)); Buf t; t.add(p, k); if (!at) t.add("\n", 1); if (t.b && put(code, q, q + an, t.b, t.n)) done++;
    }
  };
  while (nextFn(x, part, f)) {
    between(seen, f.a); seen = f.b; const size_t fn = f.b - f.a;
    if (findFn(code, f.name, g)) { if (put(code, g.a, g.b, f.a, fn)) done++; continue; }
    const char* at = nullptr; for (const char* k : {"init", "update", "draw"}) if (findFn(code, k, g) && (!at || g.a < at)) at = g.a;      // нова функція — перед тими, хто її кличе
    Buf t; t.add(f.a, fn); t.add("\n", 1); const char* q = at ? at : code + strlen(code); if (t.b && put(code, q, q, t.b, t.n)) done++;
  }
  between(seen, e); return done;
}

// ── Застосувати ──────────────────────────────────────────────────────────────
// Різниця «старе → нове» лягає на справжній код: рядки, які ШІ не чіпав, беруться з коду, а не з його пам'яті
static bool merge(const Lines& c, const Lines& s, const Lines& r, const Hit& h, Buf& o) {
  const int A = s.n, B = r.n; uint16_t* t = (uint16_t*)bigAlloc(sizeof(uint16_t) * (A + 1) * (B + 1)); if (!t) return false;
  auto T = [&](int i, int j) -> uint16_t& { return t[i * (B + 1) + j]; };
  auto eq = [&](const Ln& a, const Ln& b) { return a.k == b.k && (a.k == K_BLANK || a.k == K_DOTS || (a.h == b.h && !(a.k == K_CODE && a.n && b.n && (memchr(a.p, '-', a.n) != nullptr) != (memchr(b.p, '-', b.n) != nullptr)))); };
  for (int i = A; i >= 0; i--) for (int j = B; j >= 0; j--) T(i, j) = i == A || j == B ? 0 : eq(s.l[i], r.l[j]) ? T(i + 1, j + 1) + (s.l[i].k == K_BLANK ? 1 : 3) : T(i + 1, j) > T(i, j + 1) ? T(i + 1, j) : T(i, j + 1);
  int i = 0, j = 0, x = h.a; auto code = [&](int to) { for (; x < to; x++) o.line(c.l[x].p, c.l[x].n); };
  bool drop = false;                                      // старий «...» прибрали: рядки, що ховались за ним, зникають теж
  auto reach = [&](int to) { if (drop) { x = to; drop = false; } else code(to); };
  while (i < A || j < B) {
    if (i < A && j < B && eq(s.l[i], r.l[j])) { if (h.at[i] >= 0) { reach(h.at[i]); code(h.at[i] + 1); } else if (s.l[i].k == K_CODE) o.line(r.l[j].p, r.l[j].n); i++; j++; continue; }
    if (i < A && (j >= B || T(i + 1, j) >= T(i, j + 1))) { if (h.at[i] >= 0) { reach(h.at[i]); x = h.at[i] + 1; } else if (s.l[i].k == K_DOTS) drop = true; i++; continue; }
    if (r.l[j].k != K_DOTS) { if (r.l[j].k != K_BLANK || !strstr("```", "x")) { const char* p = r.l[j].p; size_t n = r.l[j].n; const char* q = p; size_t m = n; trim(q, m); if (!(m >= 3 && !strncmp(q, "```", 3))) o.line(p, n); } }
    j++;
  }
  reach(h.b); free(t); return true;
}
static bool inside(const Lines& c, const Lines& r) {      // усі нові рядки вже стоять у коді підряд
  Hit h; h.at = (int16_t*)bigAlloc(sizeof(int16_t) * (r.n + 1)); if (!h.at) return false; const bool ok = exact(c, r, true, h); free(h.at); return ok;
}
static bool place(char*& code, const Buf& a, const Buf& b) {
  Lines c, s, r; if (!split(code, code + strlen(code), c) || !split(a.b ? a.b : "", a.b ? a.end() : "", s) || !split(b.b ? b.b : "", b.b ? b.end() : "", r)) return false;
  int need = 0; for (int i = 0; i < s.n; i++) need += s.l[i].k != K_BLANK;
  if (!need) return b.n && put(code, code + strlen(code), code + strlen(code), b.b, b.n);   // шукати нічого — дописати в кінець
  Hit h; h.at = (int16_t*)bigAlloc(sizeof(int16_t) * (s.n + 1)); if (!h.at) return false;
  bool ok = exact(c, s, false, h) || exact(c, s, true, h); const bool sure = ok;
  if (!ok && r.n && inside(c, r)) { free(h.at); return true; }                               // така правка вже зроблена
  if (!ok) ok = fuzzy(c, s, h);
  if (ok) {
    Buf o; if (sure) { for (int i = 0; i < r.n; i++) if (r.l[i].k != K_DOTS && !(r.l[i].k == K_BLANK && r.l[i].n && memchr(r.l[i].p, '`', r.l[i].n))) o.line(r.l[i].p, r.l[i].n); }
    bool dotted = false; for (int i = 0; i < r.n; i++) dotted |= r.l[i].k == K_DOTS;
    if (!sure || dotted) { free(o.take()); if (!merge(c, s, r, h, o)) { free(h.at); return false; } }
    const char* p = c.l[h.a].p; const char* z = h.b < c.n ? c.l[h.b].p : code + strlen(code); ok = put(code, p, z, o.b ? o.b : "", o.n);
  }
  free(h.at); if (ok) return true;
  // місця не знайшлося, але в правці — ціла функція: міняємо її за назвою
  if (b.n) { Lex x(b.b, b.end()); Fn f, g; if (nextFn(x, b.b, f) && findFn(code, f.name, g)) { const char* q = b.b; while (q < f.a && isspace((uint8_t)*q)) q++; if (q >= f.a || !strncmp(q, "--", 2)) return aiEditParts(code, b.b, b.n) > 0; } }
  return false;
}

bool aiEditAny(const char* t) {
  const char* e = t + strlen(t); for (const char* p = t; p < e; p += len(p, e) + 1) { const char* q = p; while (*q == ' ') q++; if (strspn(q, "<") >= 3) return true; }
  const char *a, *z; return wordy(t) || isDiff(t, a, z);
}
void aiEditSpan(const char* t, const char** from, const char** to) {
  const char* e = t + strlen(t); *from = *to = nullptr; const bool words = wordy(t);
  for (const char* p = t; p < e;) { Block k; if (!nextBlock(p, e, words, k)) break; if (!*from) *from = k.from; *to = k.to; p = k.to > p ? k.to : p + 1; }
  if (!*from) { const char *a, *z; if (!isDiff(t, a, z)) return; *from = a; *to = z; }
  // разом з огорожею ``` довкола
  const char* a = *from; const char* l = a; if (l > t && l[-1] == '\n') { l--; while (l > t && l[-1] != '\n') l--; const char* q = l; while (*q == ' ') q++; if (!strncmp(q, "```", 3)) *from = l; }
  const char* z = *to; while (z < e && isspace((uint8_t)*z)) z++; if (!strncmp(z, "```", 3) && (*from != a || strcspn(z + 3, "\n") == 0)) { *to = z + strcspn(z, "\n"); }
}
AiEdit aiEditApply(char*& code, const char* t, bool cut) {
  AiEdit r; const char* e = t + strlen(t); const bool words = wordy(t); Buf lost; int blocks = 0;
  auto one = [&](Buf& a, Buf& b) {
    if (place(code, a, b)) { r.done++; return; }
    r.failed++; if (!r.why[0]) { const char* p = a.b ? a.b : ""; while (isspace((uint8_t)*p)) p++; int k = strcspn(p, "\n"); if (k > 90) { k = 90; while (k && (p[k] & 0xC0) == 0x80) k--; } snprintf(r.why, sizeof r.why, "these lines are not in the code: %.*s", k, p); }
    if (lost.n < 3000) { lost.add("<<<<<<< SEARCH\n", 15); if (a.n) lost.add(a.b, a.n); lost.add("=======\n", 8); if (b.n) lost.add(b.b, b.n); lost.add(">>>>>>> REPLACE\n", 16); }
  };
  for (const char* p = t; p < e && blocks < 60; blocks++) {
    Block k; if (!nextBlock(p, e, words, k)) break; p = k.to > p ? k.to : p + 1;
    if (!k.shut && (cut || !k.b.n)) { r.failed++; if (!r.why[0]) snprintf(r.why, sizeof r.why, cut ? "the answer was cut off in the middle of an edit" : "an edit has no ======= line"); continue; }
    one(k.a, k.b);
  }
  if (!blocks) {
    const char *a, *z; if (isDiff(t, a, z)) {              // рядки з «-» і « » — старі, з «+» і « » — нові
      Buf o, n; int ch = 0; auto flush = [&]() { if (ch) one(o, n); free(o.take()); free(n.take()); ch = 0; };
      for (const char* p = a; p < z; p += len(p, z) + 1) {
        const size_t k = len(p, z);
        if (k >= 2 && !strncmp(p, "@@", 2)) { flush(); continue; } if (k >= 4 && (!strncmp(p, "--- ", 4) || !strncmp(p, "+++ ", 4))) continue; if (k && *p == '\\') continue;
        if (k && *p == '-') { o.line(p + 1, k - 1); ch++; } else if (k && *p == '+') { n.line(p + 1, k - 1); ch++; } else { const int d = k && *p == ' '; o.line(p + d, k - d); n.line(p + d, k - d); }
      }
      flush();
    }
  }
  r.lost = lost.take(); return r;
}
#endif
