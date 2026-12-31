// GameOS Ultra — перевірка приймача кадрів (src/system/oledtap.h) на ПК, на справжніх іграх.
//   g++ -O3 -o /tmp/tap tools/oledtap_test.cpp && /tmp/tap гра.hex [секунд] [зерно]
// Незалежний емулятор ATmega32U4 виконує гру і записує, коли який байт пішов на екран. Далі той самий код, що й на приставці,
// «слухає» ці байти у віртуальному часі: із затримками переривань, підготовки запису й DMA. Правильна картинка відома, бо в емуляторі
// видно лінію D/C, — порівнюємо кожен кадр. Друкує: кадрів, з них точних, байтів різниці, найгірший кадр, загублено, чи збігся останній.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../src/system/oledtap.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;

// ═══ Довідковий емулятор: написаний окремо від ядра приставки, за описом команд Atmel ═══
static u8 F[32768], M[0x10000], E[1024]; static u16 PC, SP; static bool C, Z, N, V, Sf, H, T, I; static u64 cy, last, spiAt;
struct Ev { u64 t; u8 v; bool data; }; static std::vector<Ev> ev;      // байт до екрана: такт, значення, D/C
static u8 kE = 0xFF, kB = 0xFF, kF = 0xFF; static u32 t0, t1, t3;
static u8 sregR() { return C | Z << 1 | N << 2 | V << 3 | Sf << 4 | H << 5 | T << 6 | I << 7; }
static void sregW(u8 v) { C = v & 1; Z = v >> 1 & 1; N = v >> 2 & 1; V = v >> 3 & 1; Sf = v >> 4 & 1; H = v >> 5 & 1; T = v >> 6 & 1; I = v >> 7 & 1; }
static u32 pre(u8 c) { static const u32 p[8] = {0, 1, 8, 64, 256, 1024, 0, 0}; return p[c & 7]; }
static u32 per1() { return (M[0x81] & 0x18) == 8 ? ((M[0x88] | M[0x89] << 8) + 1) * pre(M[0x81]) : 0; } static u32 per3() { return (M[0x91] & 0x18) == 8 ? ((M[0x98] | M[0x99] << 8) + 1) * pre(M[0x91]) : 0; }
static void timers() { const u32 d = cy - last; last = cy; u32 p;
  if ((p = 256 * pre(M[0x45])) && (t0 += d) >= p) { t0 %= p; M[0x35] |= 1; }
  if ((p = per1()) && (t1 += d) >= p) { t1 %= p; M[0x36] |= 2; }
  if ((p = per3()) && (t3 += d) >= p) { t3 %= p; M[0x38] |= 2; } }
static u8 rd(u16 a) {
  if (a >= 0x100) return a < 0xB00 ? M[a] : 0; if (a < 0x20) return M[a];
  switch (a) { case 0x23: return kB; case 0x2C: return kE; case 0x2F: return kF; case 0x46: { timers(); u32 p = pre(M[0x45]); return p ? t0 / p : M[a]; } case 0x4D: return cy >= spiAt ? 0x80 : 0; case 0x49: return M[a] | 1; case 0x5D: return SP; case 0x5E: return SP >> 8;
    case 0x5F: return sregR(); case 0x78: return rand(); case 0x79: return rand() & 3; case 0x7A: return M[a] & ~0x40; case 0xD8: return 0x20; } return M[a]; }
static void wr(u16 a, u8 v) {
  if (a >= 0x100) { if (a < 0xB00) M[a] = v; return; } if (a < 0x20) { M[a] = v; return; }
  switch (a) { case 0x26: M[0x28] ^= v; return; case 0x35: case 0x36: case 0x38: M[a] &= ~v; return;
    case 0x3F: { u16 e = (M[0x41] | M[0x42] << 8) & 1023; if (v & 1) M[0x40] = E[e]; if ((v & 2) && (M[0x3F] & 4)) E[e] = M[0x40]; M[a] = v & ~3; return; }
    case 0x4E: M[a] = v; spiAt = std::max(cy, spiAt) + 16; ev.push_back({spiAt, v, (M[0x2B] & 0x10) != 0}); return;
    case 0x5D: SP = (SP & 0xFF00) | v; return; case 0x5E: SP = (SP & 0xFF) | v << 8; return; case 0x5F: sregW(v); return; case 0x46: M[a] = v; t0 = v * pre(M[0x45]); return; } M[a] = v; }
static void push(u8 v) { if (SP < 0xB00) M[SP] = v; SP--; } static u8 pop() { SP++; return SP < 0xB00 ? M[SP] : 0; }
static u16 fw(u16 a) { a &= 0x3FFF; return F[a * 2] | F[a * 2 + 1] << 8; } static bool two(u16 w) { return (w & 0xFE0E) == 0x940C || (w & 0xFE0E) == 0x940E || (w & 0xFC0F) == 0x9000; }
static void zns(u8 r) { Z = !r; N = r >> 7; Sf = N ^ V; }
static u8 add(u8 a, u8 b, bool c) { int r = a + b + c; H = (a & 15) + (b & 15) + c > 15; C = r > 255; u8 x = r; V = (int8_t)a + (int8_t)b + c != (int8_t)x; zns(x); return x; }
static u8 sub(u8 a, u8 b, bool c, bool k) { int r = a - b - c; bool oz = Z; H = (a & 15) - (b & 15) - c < 0; C = r < 0; u8 x = r; V = (int8_t)a - (int8_t)b - c != (int8_t)x; zns(x); if (k) Z = Z && oz; return x; }
static u8 lg(u8 r) { V = 0; zns(r); return r; }
static void step() {
  const u16 w = fw(PC++); u8* R = M; const int d = w >> 4 & 31, r = (w & 15) | (w >> 5 & 16), h = 16 + (w >> 4 & 15); const u8 K = (w >> 4 & 0xF0) | (w & 15); cy++;
  auto P = [&](int i) { return u16(R[i] | R[i + 1] << 8); }; auto set = [&](int i, u16 v) { R[i] = v; R[i + 1] = v >> 8; }; auto skip = [&] { PC += two(fw(PC)) ? 2 : 1; cy++; };
  switch (w >> 12) {
    case 0: if (!w) return; if (w >> 8 == 1) { set((w >> 4 & 15) * 2, P((w & 15) * 2)); return; }
      if (w >> 8 == 2) { int m = (int8_t)R[h] * (int8_t)R[16 + (w & 15)]; set(0, m); C = m >> 15 & 1; Z = !(u16)m; cy++; return; }
      if (w >> 8 == 3) { u8 a = R[16 + (w >> 4 & 7)], b = R[16 + (w & 7)]; int m = (w & 0x88) == 8 ? a * b : (w & 0x88) == 0x80 ? (int8_t)a * (int8_t)b : (int8_t)a * b; C = m >> 15 & 1; if (w & 0x88) m <<= 1; set(0, m); Z = !(u16)m; cy++; return; }
      switch (w >> 10 & 3) { case 1: sub(R[d], R[r], C, true); return; case 2: R[d] = sub(R[d], R[r], C, true); return; case 3: R[d] = add(R[d], R[r], 0); return; } return;
    case 1: switch (w >> 10 & 3) { case 0: if (R[d] == R[r]) skip(); return; case 1: sub(R[d], R[r], 0, false); return; case 2: R[d] = sub(R[d], R[r], 0, false); return; default: R[d] = add(R[d], R[r], C); return; }
    case 2: switch (w >> 10 & 3) { case 0: R[d] = lg(R[d] & R[r]); return; case 1: R[d] = lg(R[d] ^ R[r]); return; case 2: R[d] = lg(R[d] | R[r]); return; default: R[d] = R[r]; return; }
    case 3: sub(R[h], K, 0, false); return; case 4: R[h] = sub(R[h], K, C, true); return; case 5: R[h] = sub(R[h], K, 0, false); return; case 6: R[h] = lg(R[h] | K); return; case 7: R[h] = lg(R[h] & K); return;
    case 8: case 10: { u16 a = P(w & 8 ? 28 : 30) + ((w & 7) | (w >> 7 & 0x18) | (w >> 8 & 0x20)); if (w & 0x200) wr(a, R[d]); else R[d] = rd(a); cy++; return; }
    case 11: { int A = 32 + ((w & 15) | (w >> 5 & 0x30)); if (w & 0x800) wr(A, R[d]); else R[d] = rd(A); return; }
    case 12: case 13: { int k = w & 0xFFF; if (k & 0x800) k -= 0x1000; if (w >> 12 == 13) { push(PC); push(PC >> 8); cy++; } PC += k; cy++; return; }
    case 14: R[h] = K; return;
    case 15: { const int b = w & 7; if (!(w & 0x800)) { if ((sregR() >> b & 1) == !(w & 0x400)) { int k = w >> 3 & 127; if (k & 64) k -= 128; PC += k; cy++; } return; }
      switch (w >> 9 & 3) { case 0: R[d] = T ? R[d] | 1 << b : R[d] & ~(1 << b); return; case 1: T = R[d] >> b & 1; return; case 2: if (!(R[d] >> b & 1)) skip(); return; default: if (R[d] >> b & 1) skip(); return; } }
  }
  if ((w & 0xFC00) == 0x9000) { const bool st = w & 0x200; cy++; auto go = [&](u16 a) { if (st) wr(a, R[d]); else R[d] = rd(a); }; auto inc = [&](int i) { u16 a = P(i); go(a); set(i, a + 1); }; auto dec = [&](int i) { u16 a = P(i) - 1; set(i, a); go(a); };
    switch (w & 15) { case 0: go(fw(PC++)); return; case 1: inc(30); return; case 2: dec(30); return; case 4: R[d] = F[P(30) & 0x7FFF]; cy++; return; case 5: { u16 a = P(30); R[d] = F[a & 0x7FFF]; set(30, a + 1); cy++; return; }
      case 9: inc(28); return; case 10: dec(28); return; case 12: go(P(26)); return; case 13: inc(26); return; case 14: dec(26); return; case 15: if (st) push(R[d]); else R[d] = pop(); return; } return; }
  if ((w & 0xFE00) == 0x9400) { u8 v = R[d];
    switch (w & 15) { case 0: R[d] = lg(~v); C = 1; return; case 1: { u8 x = -v; H = (x | v) >> 3 & 1; C = x != 0; V = x == 0x80; zns(x); R[d] = x; return; } case 2: R[d] = v << 4 | v >> 4; return; case 3: V = v == 0x7F; R[d] = v + 1; zns(R[d]); return;
      case 5: C = v & 1; v = v >> 1 | (v & 0x80); V = (v >> 7) ^ C; zns(v); R[d] = v; return; case 6: C = v & 1; v >>= 1; V = C; zns(v); R[d] = v; return; case 7: { bool c = C; C = v & 1; v = v >> 1 | c << 7; V = c ^ C; zns(v); R[d] = v; return; }
      case 10: V = v == 0x80; R[d] = v - 1; zns(R[d]); return; case 12: case 13: PC = fw(PC); cy += 2; return; case 14: case 15: { u16 a = fw(PC++); push(PC); push(PC >> 8); PC = a; cy += 3; return; }
      case 8: if (!(w & 0x100)) { u8 s = sregR(); int b = w >> 4 & 7; if (w & 0x80) s &= ~(1 << b); else s |= 1 << b; sregW(s); return; }
        if (w == 0x9508 || w == 0x9518) { u16 a = pop() << 8; a |= pop(); PC = a; if (w & 0x10) I = 1; cy += 3; } else if (w == 0x95C8) { R[0] = F[P(30) & 0x7FFF]; cy += 2; }
        else if (w == 0x9588) { timers(); u32 m = 20000, p; if ((p = 256 * pre(M[0x45]))) m = std::min(m, p - t0); if ((p = per1())) m = std::min(m, p - t1); if ((p = per3())) m = std::min(m, p - t3); cy += m; timers(); } return;      // сон — одразу до події таймера
      case 9: if (w == 0x9409) { PC = P(30); cy++; } else if (w == 0x9509) { push(PC); push(PC >> 8); PC = P(30); cy += 2; } return; } return; }
  const int A = (w >> 3 & 31) + 32, b = w & 7;
  switch (w >> 8 & 15) { case 6: case 7: { const int i = 24 + (w >> 4 & 3) * 2, k = (w >> 2 & 0x30) | (w & 15); const u16 a = P(i), x = w & 0x100 ? a - k : a + k; const bool as = a >> 15, xs = x >> 15; if (w & 0x100) { V = as && !xs; C = xs && !as; } else { V = !as && xs; C = !xs && as; } Z = !x; N = xs; Sf = N ^ V; set(i, x); cy++; return; }
    case 8: wr(A, rd(A) & ~(1 << b)); cy++; return; case 10: wr(A, rd(A) | 1 << b); cy++; return; case 9: if (!(rd(A) >> b & 1)) skip(); return; case 11: if (rd(A) >> b & 1) skip(); return;
    default: { u16 m = R[d] * R[r]; set(0, m); C = m >> 15; Z = !m; cy++; } }
}
static bool load(const char* path) {                         // .hex або сирий .bin
  FILE* f = fopen(path, "rb"); if (!f) return false; memset(F, 0xFF, sizeof F); const std::string p = path;
  if (p.size() > 4 && p.substr(p.size() - 4) == ".bin") { size_t n = fread(F, 1, sizeof F, f); fclose(f); return n > 0; }
  char l[600]; while (fgets(l, sizeof l, f)) { unsigned n, a, t; if (sscanf(l, ":%2x%4x%2x", &n, &a, &t) != 3 || t) continue; for (unsigned i = 0, v; i < n && sscanf(l + 9 + i * 2, "%2x", &v) == 1; i++) if (a + i < 32768) F[a + i] = v; } fclose(f); return true;
}
static void play(double sec) {                               // кнопки: раз на 0.6 с — A, з третьої секунди ще й управо
  memset(E, 0xFF, 1024); SP = 0xAFF; const u64 stop = sec * 16e6;
  while (cy < stop) {
    const u32 ph = cy / 1600000 % 6, s = cy / 16000000; kE = s >= 2 && !ph ? 0xBF : 0xFF; kF = cy < 6400000 || (s >= 3 && ph == 3) ? 0xBF : 0xFF;
    step(); if (cy - last > 200) timers();
    if (I) { int q = -1; if (M[0x36] & M[0x6F] & 2) { M[0x36] &= ~2; q = 17; } else if (M[0x35] & M[0x6E] & 1) { M[0x35] &= ~1; q = 23; } else if (M[0x38] & M[0x71] & 2) { M[0x38] &= ~2; q = 32; } if (q >= 0) { push(PC); push(PC >> 8); I = false; PC = q * 2; cy += 5; } }
  }
}

// ═══ Залізо приставки у віртуальному часі (мкс) ═══
struct Sim {
  std::vector<u8> buf; u8* rx; double t = 0, from = -1; size_t done = 0; u64 base = 0, first = 0; double stopAt; bool rec = false; u64 edgeSeen = 0; int frames = 0, exact = 0, worst = 0, bad = 0; double diff = 0;
  OledTap<Sim>* tap = nullptr; OledStream* os = nullptr; OledStream truth; size_t tp = 0; u8 a[1024], b[1024];
  Sim() : buf(OledTap<Sim>::RXN + 64), rx(buf.data()) { truth.reset(); }
  static double rnd(double lo, double hi) { return lo + (hi - lo) * (rand() / (double)RAND_MAX); }
  double at(size_t i) const { return ev[i].t / 16.0; }       // кінець байта i
  u64 bitsAt(double x) {                                     // скільки тактів SCK пройшло до миті x
    static size_t i = 0; while (i < ev.size() && at(i) <= x) i++; while (i && at(i - 1) > x) i--;
    u64 n = (u64)i * 8; if (i < ev.size() && at(i) - x < 1.0) n += (u64)((1.0 - (at(i) - x)) * 8); return n; }
  void fill(bool all) {                                      // DMA: останні 32 байти ще не в пам'яті, доки запис не закінчено
    if (!rec) return; const u64 n = bitsAt(t); u64 got = n > first ? (n - first) / 8 : 0; if (!all) got = got > 32 ? got - 32 : 0;
    for (; done < got && done < buf.size() - 64; done++) { const u64 b0 = first + done * 8; const int s = b0 & 7; const size_t k = b0 / 8; rx[done] = s ? ev[k].v << s | (k + 1 < ev.size() ? ev[k + 1].v >> (8 - s) : 0) : ev[k].v; } }
  // — те, що бачить OledTap —
  bool on() { return t < stopAt; }
  uint32_t us() { t += 0.2; return (uint32_t)(u64)t; }
  uint32_t pos() { t += 0.4; const u64 n = bitsAt(t); fill(false); return (uint32_t)(n - base); }
  void zero() { t += 1; base = bitsAt(t); edgeSeen = 0; }
  void arm() { t += rand() % 40 ? rnd(35, 70) : rnd(100, 300); }
  void start() { t += rnd(0.3, 0.8); rec = true; first = bitsAt(t); done = 0; memset(rx, 0xEE, buf.size()); }
  int stop(uint32_t& at) { t += 0.5; fill(true); const u64 n = bitsAt(t); rec = false; at = pos(); t += rnd(15, 40); return (int)std::min<u64>(n - first, OledTap<Sim>::RXN * 8); }
  double edgeTime(u64 k) const { const u64 bit = base + k * 8192; const size_t i = bit / 8; if (!i || i > ev.size()) return 1e18; return at(i - 1); }      // коли SCK натикав k-й кадр (база кратна байту)
  bool edge(int ms) {
    const u64 k = edgeSeen + 1; const double e = edgeTime(k) + lat(), tick = (floor_(t / 1000) + ms) * 1000 + 3;
    if (e <= t || e < tick) { t = std::max(t, e) + rnd(4, 9); edgeSeen = std::max<u64>(k, (bitsAt(t) - base) / 8192); return true; } t = tick; return false; }
  static double floor_(double x) { return (double)(long long)x; }
  static double lat() { return rand() % 50 ? rnd(1.5, 4) : rnd(8, 40); }                 // переривання: зазвичай 2–4 мкс, інколи заважає Wi-Fi
  uint32_t startAtEdge() {
    const u64 k = (bitsAt(t) - base) / 8192 + 1; const double e = edgeTime(k); if (e > t + 40000) { t += 1500; return ~0u; }
    t = std::max(t, e + lat()); const u64 a = bitsAt(t); start(); const u64 b = bitsAt(t + 0.05); t += 8; edgeSeen = k; if (a == b) return (uint32_t)(a - base); uint32_t x; stop(x); arm(); return ~0u; }
  void frame() {
    const u64 upto = (base + tap->seen) / 8; for (; tp < upto && tp < ev.size(); tp++) { if (ev[tp].data) truth.put(&ev[tp].v, 1); else feed(ev[tp].v); }
    os->show(a); truth.show(b); int d = 0; for (int i = 0; i < 1024; i++) d += a[i] != b[i]; frames++; exact += !d; diff += d; bad += d > 24; worst = std::max(worst, d); t += rnd(15, 30); if (getenv("VERBOSE") && d) printf("  кадр %d на %.2f мс: різниця %d\n", frames, t / 1000, d); }
  std::vector<u8> pend; void feed(u8 v) { pend.push_back(v); if (OledStream::cmd(pend.data(), pend.size(), truth.s) || OledStream::args(pend[0]) < 0) pend.clear(); }      // справжній екран знає, що це команда
};
int main(int c, char** v) {
  if (c < 2 || !load(v[1])) { fprintf(stderr, "oledtap_test гра.hex [секунд] [зерно]\n"); return 1; }
  play(c > 2 ? atof(v[2]) : 6); srand(c > 3 ? atoi(v[3]) : 1); if (ev.size() < 1100) { printf("нічого не малює\n"); return 0; }
  static OledStream os; os.reset(); Sim hw; OledTap<Sim> tap(hw, os); hw.tap = &tap; hw.os = &os; hw.stopAt = ev.back().t / 16.0 + 20000; if (hw.stopAt < 1) return 0;
  while (hw.on()) tap.pass();
  hw.tap->seen = ev.size() * 8 - hw.base; const int f0 = hw.frames, e0 = hw.exact, b0 = hw.bad, w0 = hw.worst; const double d0 = hw.diff; hw.frame(); const bool same = hw.exact > e0;
  printf("кадрів %5d  точних %6.2f%%  з помітним сміттям %5d  середня різниця %6.2f Б  найгірший %4d  повз %u  незрозумілих %u  останній %s\n", f0, 100.0 * e0 / std::max(1, f0), b0, d0 / std::max(1, f0), w0, (unsigned)tap.lost, (unsigned)os.odd, same ? "той самий" : "ІНШИЙ");
}
