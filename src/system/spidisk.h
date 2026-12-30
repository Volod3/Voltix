// GameOS — карта пам'яті (SD) або чип NOR-флеш (W25Q…) на звичайних пінах
// ──────────────────────────────────────────────────────────────────────────────
// Лише протокол, без заліза: байт туди-назад, CS і час дає той, хто підключає (disks.cpp на приставці,
// tools/tests/spidisk_test.cpp на ПК зі змодельованими карткою і чипом).
#pragma once
#include <stdint.h>
#include <string.h>

struct SpiDisk {
  enum Kind : uint8_t { NONE, SD, NOR };
  uint8_t (*io)(uint8_t) = nullptr;            // байт в обидва боки
  void (*cs)(bool low) = nullptr;
  uint32_t (*ms)() = nullptr;
  void (*nap)() = nullptr;                     // віддати час іншим задачам під час довгого очікування
  void (*fast)(bool on) = nullptr;             // знайомство — повільно, робота — швидко
  Kind kind = NONE; bool block = false;        // block — адреса картки в секторах, а не в байтах
  uint32_t sectors = 0; uint16_t secSize = 512;

  // ── Спільне ──
  void done() { cs(false); io(0xFF); }
  bool ready(uint32_t limit) { uint32_t t = ms(); while (io(0xFF) != 0xFF) { if (ms() - t > limit) return false; nap(); } return true; }

  // ── SD ──
  uint8_t cmd(uint8_t c, uint32_t arg, uint8_t crc = 0xFF) {
    if (c & 0x80) { c &= 0x7F; uint8_t r = cmd(55, 0); if (r > 1) return r; }      // ACMD
    done(); cs(true); if (c != 0 && !ready(300)) return 0xFF;
    io(0x40 | c); io(arg >> 24); io(arg >> 16); io(arg >> 8); io(arg); io(crc);
    uint8_t r = 0xFF; for (int i = 0; i < 10 && ((r = io(0xFF)) & 0x80); i++) {} return r;
  }
  bool data(uint8_t* b, int n) {
    uint32_t t = ms(); uint8_t k; while ((k = io(0xFF)) == 0xFF) { if (ms() - t > 200) return false; } if (k != 0xFE) return false;
    for (int i = 0; i < n; i++) b[i] = io(0xFF); io(0xFF); io(0xFF); return true;
  }
  bool sdBegin() {
    cs(false); for (int i = 0; i < 12; i++) io(0xFF);
    uint8_t r = 0xFF; for (int k = 0; k < 3 && r != 1; k++) r = cmd(0, 0, 0x95); if (r != 1) { done(); return false; }
    bool v2 = false; r = cmd(8, 0x1AA, 0x87); if (r == 1) { uint8_t q[4]; for (uint8_t& v : q) v = io(0xFF); if ((q[2] & 15) != 1 || q[3] != 0xAA) { done(); return false; } v2 = true; }
    uint32_t t = ms(); while ((r = cmd(0x80 | 41, v2 ? 0x40000000u : 0)) != 0) { if (r > 1 || ms() - t > 1200) { done(); return false; } nap(); }
    block = false; if (v2) { if (cmd(58, 0) != 0) { done(); return false; } uint8_t q[4]; for (uint8_t& v : q) v = io(0xFF); block = q[0] & 0x40; }
    if (!block && cmd(16, 512) != 0) { done(); return false; }
    uint8_t c[16]; if (cmd(9, 0) != 0 || !data(c, 16)) { done(); return false; } done();
    if (c[0] >> 6 == 1) sectors = (((uint32_t)(c[7] & 0x3F) << 16 | (uint32_t)c[8] << 8 | c[9]) + 1) * 1024;
    else { const uint32_t sz = ((uint32_t)(c[6] & 3) << 10 | (uint32_t)c[7] << 2 | c[8] >> 6) + 1; const int mul = ((c[9] & 3) << 1 | c[10] >> 7) + 2, len = c[5] & 15; sectors = sz << (mul + len - 9); }
    secSize = 512; kind = SD; return sectors > 0;
  }
  bool sdRead(uint8_t* b, uint32_t s) { bool ok = cmd(17, block ? s : s * 512) == 0 && data(b, 512); done(); return ok; }
  bool sdWrite(const uint8_t* b, uint32_t s) {
    bool ok = cmd(24, block ? s : s * 512) == 0;
    if (ok) { io(0xFF); io(0xFE); for (int i = 0; i < 512; i++) io(b[i]); io(0xFF); io(0xFF); ok = (io(0xFF) & 0x1F) == 5 && ready(600); }
    done(); return ok;
  }

  // ── NOR ──
  void norAddr(uint8_t c, uint32_t a) { cs(true); io(c); io(a >> 16); io(a >> 8); io(a); }
  bool norWait(uint32_t limit) { uint32_t t = ms(); for (;;) { cs(true); io(0x05); uint8_t s = io(0); cs(false); if (!(s & 1)) return true; if (ms() - t > limit) return false; nap(); } }
  void norEnable() { cs(true); io(0x06); cs(false); }
  uint32_t norId() { cs(true); io(0x9F); uint32_t v = io(0); v = v << 8 | io(0); v = v << 8 | io(0); cs(false); return v; }
  bool norBegin() {
    cs(true); io(0xAB); cs(false); for (int i = 0; i < 40; i++) io(0xFF);              // міг спати
    const uint32_t id = norId(), cap = id & 0xFF; if (id != norId() || id >> 16 == 0 || id >> 16 == 0xFF || cap < 0x14 || cap > 0x18) return false;      // 1…16 МБ, адреса 24 біти
    secSize = 4096; sectors = (1u << cap) / 4096; kind = NOR; return true;
  }
  bool norRead(uint8_t* b, uint32_t s) { norAddr(0x03, s * 4096); for (int i = 0; i < 4096; i++) b[i] = io(0); cs(false); return true; }
  bool norWrite(const uint8_t* b, uint32_t s) {
    const uint32_t at = s * 4096; bool same = true, clean = true;                       // стираємо лише тоді, коли без цього не можна: чип живе довше
    norAddr(0x03, at); for (int i = 0; i < 4096; i++) { uint8_t v = io(0); same &= v == b[i]; clean &= (v & b[i]) == b[i]; } cs(false); if (same) return true;
    if (!clean) { norEnable(); norAddr(0x20, at); cs(false); if (!norWait(1500)) return false; }
    for (int p = 0; p < 4096; p += 256) {
      bool blank = clean ? false : true; for (int i = 0; i < 256 && blank; i++) blank = b[p + i] == 0xFF; if (blank) continue;
      norEnable(); norAddr(0x02, at + p); for (int i = 0; i < 256; i++) io(b[p + i]); cs(false); if (!norWait(60)) return false;
    }
    norAddr(0x03, at); bool ok = true; for (int i = 0; i < 4096; i++) ok &= io(0) == b[i]; cs(false); return ok;      // записане має прочитатись
  }

  // ── Для файлової системи ──
  bool begin() { kind = NONE; sectors = 0; fast(false); bool ok = norBegin() || sdBegin(); if (ok) fast(true); return ok; }
  bool alive() { if (kind == NOR) { uint32_t id = norId(); return id >> 16 != 0 && id >> 16 != 0xFF; } if (kind == SD) { uint8_t r = cmd(13, 0); io(0xFF); done(); return r == 0; } return false; }
  bool read(uint8_t* b, uint32_t s, uint32_t n) { for (; n; n--, s++, b += secSize) { if (s >= sectors) return false; bool ok = false; for (int k = 0; k < 3 && !ok; k++) ok = kind == SD ? sdRead(b, s) : norRead(b, s); if (!ok) return false; } return true; }
  bool write(const uint8_t* b, uint32_t s, uint32_t n) { for (; n; n--, s++, b += secSize) { if (s >= sectors) return false; bool ok = false; for (int k = 0; k < 3 && !ok; k++) ok = kind == SD ? sdWrite(b, s) : norWrite(b, s); if (!ok) return false; } return true; }
};
