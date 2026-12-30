// Перевірка протоколу карти й чипа пам'яті на ПК: змодельовані SDHC, стара SD, W25Q і порожній роз'єм.
//   g++ -std=gnu++17 -O1 -fsanitize=address,undefined tools/tests/spidisk_test.cpp -o /tmp/t && /tmp/t
#include "../../src/system/spidisk.h"
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <deque>
static uint32_t clk = 0; static bool sel = false;
struct Dev { virtual uint8_t io(uint8_t) = 0; virtual void cs(bool) {} virtual ~Dev() {} };
struct Empty : Dev { uint8_t v; Empty(uint8_t x) : v(x) {} uint8_t io(uint8_t) override { return v; } };
struct Card : Dev {                                             // SD: рахує команди так, як справжня картка
  bool hc, idle = true, app = false, writing = false; int need = 3, busy = 0, blk = 512; std::vector<uint8_t> m; std::vector<uint8_t> in; std::deque<uint8_t> out; uint32_t wAt = 0; int faults = 0;
  Card(bool h, uint32_t bytes) : hc(h), m(bytes, 0) {}
  void cs(bool low) override { if (!low) { out.clear(); in.clear(); writing = false; } }
  void push(std::initializer_list<int> l) { for (int v : l) out.push_back(v); }
  void sendBlock(const uint8_t* d, int n) { push({0xFF, 0xFF, 0xFE}); for (int i = 0; i < n; i++) out.push_back(d[i]); push({1, 2}); }
  void csd() { uint8_t c[16] = {}; if (hc) { uint32_t k = m.size() / (512 * 1024) - 1; c[0] = 0x40; c[7] = k >> 16 & 0x3F; c[8] = k >> 8; c[9] = k; } else { uint32_t sz = m.size() / (512 * 512) - 1; c[5] = 9; c[6] = sz >> 10 & 3; c[7] = sz >> 2; c[8] = sz << 6; c[9] = 3; c[10] = 0x80; } sendBlock(c, 16); }
  uint8_t io(uint8_t v) override {
    if (!sel) return 0xFF; if (busy) { busy--; return 0; }
    if (!out.empty()) { uint8_t r = out.front(); out.pop_front(); return r; }
    in.push_back(v);
    if (writing) { if (in[0] != 0xFE) { in.clear(); return 0xFF; } if (in.size() == 515) { if (faults && faults--) push({0x0D}); else { memcpy(&m[wAt], &in[1], 512); push({0x05}); busy = 0; for (int i = 0; i < 9; i++) out.push_back(0); } in.clear(); writing = false; } return 0xFF; }
    if (in[0] == 0xFF) { in.clear(); return 0xFF; }
    if (in.size() < 6) return 0xFF;
    const int c = in[0] & 0x3F; const uint32_t a = in[1] << 24 | in[2] << 16 | in[3] << 8 | in[4]; const uint8_t crc = in[5]; in.clear(); out.push_back(0xFF); const uint32_t at = hc ? a * 512 : a; const bool ac = app; app = false;
    switch (c) {
      case 0: if (crc != 0x95) { push({9}); break; } idle = true; push({1}); break;
      case 8: if (crc != 0x87) push({9}); else if (hc) push({1, 0, 0, 1, 0xAA}); else push({5}); break;
      case 55: app = true; push({idle}); break;
      case 41: if (!ac) { push({4}); break; } if (hc && !(a & 0x40000000)) { push({1}); break; } if (need-- <= 0) idle = false; push({idle}); break;
      case 58: push({idle, hc ? 0xC0 : 0x80, 0xFF, 0x80, 0}); break;
      case 16: blk = a; push({0}); break;
      case 13: push({0, 0}); break;
      case 9: push({0}); csd(); break;
      case 17: if (idle || at + 512 > m.size() || at % 512) push({0x40}); else if (faults && faults--) push({0, 0x08}); else { push({0}); sendBlock(&m[at], 512); } break;
      case 24: if (idle || at + 512 > m.size() || at % 512) push({0x40}); else { push({0}); writing = true; wAt = at; } break;
      default: push({4});
    } return 0xFF;
  }
};
struct Nor : Dev {
  std::vector<uint8_t> m; int n = 0; uint8_t c = 0; uint32_t a = 0; bool we = false, asleep = true; int busy = 0, erases = 0; Nor(uint32_t b) : m(b, 0xA5) {}
  void cs(bool low) override { if (low) { n = 0; return; } if (!n) return; if (c == 0xAB) asleep = false; if (c == 6) we = true; if (c == 0x20 && n == 4 && we) { memset(&m[a & ~4095u], 0xFF, 4096); busy = 5; we = false; erases++; } if (c == 2 && we) { we = false; busy = 3; } n = 0; }
  uint8_t io(uint8_t v) override {
    if (!sel) return 0xFF; int k = n++; if (!k) { c = v; a = 0; return 0xFF; } if (asleep) return 0xFF;
    if (c == 0x9F) { static const uint8_t id[3] = {0xEF, 0x40, 0x15}; return k <= 3 ? id[k - 1] : 0; } if (c == 5) { bool b = busy; if (busy) busy--; return b; } if (busy) return 0xFF;
    if (k <= 3) { a = a << 8 | v; return 0xFF; } if (c == 3) return m[(a + k - 4) % m.size()]; if (c == 2 && we) { uint32_t p = (a & ~255u) | ((a + k - 4) & 255); m[p] &= v; } return 0xFF;
  }
};
static Dev* dev; static SpiDisk mk(Dev* x) { dev = x; SpiDisk d; d.io = [](uint8_t v) { clk++; return dev->io(v); }; d.cs = [](bool l) { sel = l; dev->cs(l); }; d.ms = [] { return clk / 100; }; d.nap = [] { clk += 50; }; d.fast = [](bool) {}; return d; }
#define CHECK(x) do { if (!(x)) { printf("ЗБІЙ рядок %d: %s\n", __LINE__, #x); return 1; } } while (0)
static bool rw(SpiDisk& d) {
  std::vector<uint8_t> a(d.secSize * 3), b(d.secSize * 3); srand(5);
  for (int k = 0; k < 40; k++) { uint32_t s = k == 0 ? 0 : k == 1 ? d.sectors - 3 : rand() % (d.sectors - 3); for (auto& v : a) v = rand(); if (k % 5 == 0) memset(a.data(), 0xFF, d.secSize); if (!d.write(a.data(), s, 3) || !d.read(b.data(), s, 3) || a != b) return false; }
  return !d.read(b.data(), d.sectors, 1) && !d.write(a.data(), d.sectors, 1);
}
int main() {
  { Card c(true, 8 << 20); SpiDisk d = mk(&c); CHECK(d.begin()); CHECK(d.kind == SpiDisk::SD && d.block && d.sectors == 16384); CHECK(rw(d)); CHECK(d.alive()); c.faults = 2; uint8_t b[512]; CHECK(d.read(b, 3, 1)); c.faults = 2; CHECK(d.write(b, 3, 1)); c.faults = 9; CHECK(!d.read(b, 3, 1)); }
  { Card c(false, 4 << 20); SpiDisk d = mk(&c); CHECK(d.begin()); CHECK(d.kind == SpiDisk::SD && !d.block && d.sectors == 8192); CHECK(rw(d)); }
  { Nor c(2 << 20); SpiDisk d = mk(&c); CHECK(d.begin()); CHECK(d.kind == SpiDisk::NOR && d.sectors == 512 && d.secSize == 4096); CHECK(rw(d)); int e = c.erases; std::vector<uint8_t> b(4096); CHECK(d.read(b.data(), 7, 1)); CHECK(d.write(b.data(), 7, 1)); CHECK(c.erases == e); CHECK(d.alive()); }
  for (uint8_t v : {0xFF, 0x00, 0x55}) { Empty c(v); SpiDisk d = mk(&c); uint32_t t = clk; CHECK(!d.begin()); CHECK(!d.alive()); printf("порожньо 0x%02X: %u байтів\n", v, clk - t); }
  puts("усе гаразд");
}
