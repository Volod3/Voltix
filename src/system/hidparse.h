// GameOS — розбір опису HID-звітів (Report Map) клавіатур і мишей
// ──────────────────────────────────────────────────────────────────────────────
// Кожен пристрій сам описує, де в його звіті кнопки, координати й клавіші: у старих мишей X і Y — по байту,
// у сучасних — по 12 або 16 бітів. Без цього опису курсор стрибає або не рухається.
#pragma once
#include <stdint.h>
#include <string.h>

struct HidField { uint8_t id, size; uint16_t bit; bool ok; };
struct HidMap {
  HidField x, y, wheel, btn;                     // btn — перша кнопка (далі поспіль), size — скільки їх
  HidField mod, keys;                            // модифікатори (8 бітів); keys — масив кодів, size — скільки
  HidField bmp; uint8_t bmpMin;                  // клавіші бітовою маскою (NKRO)
  bool hasIds;
};

inline void hidParseMap(const uint8_t* d, size_t n, HidMap& m) {
  memset(&m, 0, sizeof m);
  uint16_t page = 0, us[16]; uint8_t nu = 0, size = 0, cnt = 0, id = 0; uint16_t umin = 0, umax = 0; bool range = false;
  uint16_t pos[16] = {0};                        // бітова позиція окремо для кожного ID (0..15)
  for (size_t i = 0; i < n;) {
    uint8_t b = d[i++]; if (b == 0xFE) { if (i < n) i += d[i] + 2; continue; }
    uint8_t len = (b & 3) == 3 ? 4 : b & 3; if (i + len > n) break;
    uint32_t v = 0; for (int k = 0; k < len; k++) v |= (uint32_t)d[i + k] << (8 * k);
    i += len;
    switch (b & 0xFC) {
      case 0x04: page = v; break;
      case 0x74: size = v; break;
      case 0x94: cnt = v; break;
      case 0x84: id = v; m.hasIds = true; break;
      case 0x08: if (nu < 16) us[nu++] = v; break;
      case 0x18: umin = v; range = true; break;
      case 0x28: umax = v; range = true; break;
      case 0x80: {                                // Input
        uint16_t& p = pos[id & 15]; bool cst = v & 1, var = v & 2;
        if (!cst) {
          auto set = [&](HidField& f, uint16_t bit, uint8_t sz) { if (!f.ok) f = {id, sz, bit, true}; };
          if (page == 9) set(m.btn, p, cnt);
          else if (page == 7 && !var) { if (size == 8) set(m.keys, p, cnt); }
          else if (page == 7 && size == 1) {
            if (range && umin == 0xE0) set(m.mod, p, 8);
            else if (range && !m.bmp.ok) { set(m.bmp, p, cnt); m.bmpMin = umin; }
          } else if (page == 1) for (int k = 0; k < cnt; k++) {
            uint16_t u = nu ? us[k < nu ? k : nu - 1] : range ? umin + k : 0;
            HidField* f = u == 0x30 ? &m.x : u == 0x31 ? &m.y : u == 0x38 ? &m.wheel : nullptr;
            if (f) set(*f, p + k * size, size);
          }
        }
        p += (uint16_t)size * cnt; nu = 0; range = false; umin = umax = 0; break; }
      case 0x90: case 0xB0: case 0xA0: case 0xC0: nu = 0; range = false; umin = umax = 0; break;   // Output, Feature, Collection
    }
  }
}

inline int32_t hidBits(const uint8_t* d, size_t len, uint16_t bit, uint8_t size, bool sign) {
  if (!size || size > 32 || (size_t)((bit + size + 7) / 8) > len) return 0;
  uint32_t v = 0; for (int i = 0; i < size; i++) if (d[(bit + i) >> 3] >> ((bit + i) & 7) & 1) v |= 1UL << i;
  if (sign && size < 32 && (v >> (size - 1) & 1)) v |= ~0UL << size;
  return (int32_t)v;
}

// Звіт (без байта ID; id окремо) → миша. false — звіт не про мишу
inline bool hidMouse(const HidMap& m, uint8_t id, const uint8_t* d, size_t len, uint8_t& btn, int& dx, int& dy, int& wheel) {
  if (!m.x.ok || !m.y.ok) return false;
  bool any = false; dx = dy = wheel = 0;
  if (m.x.id == id) { dx = hidBits(d, len, m.x.bit, m.x.size, true); dy = hidBits(d, len, m.y.bit, m.y.size, true); any = true; }
  if (m.wheel.ok && m.wheel.id == id) { wheel = hidBits(d, len, m.wheel.bit, m.wheel.size, true); any = true; }
  if (m.btn.ok && m.btn.id == id) { btn = hidBits(d, len, m.btn.bit, m.btn.size > 8 ? 8 : m.btn.size, false); any = true; }
  return any;
}
// Звіт → клавіатура у вигляді boot-звіту (модифікатори, 0, 6 кодів)
inline bool hidKeys(const HidMap& m, uint8_t id, const uint8_t* d, size_t len, uint8_t out[8]) {
  memset(out, 0, 8); bool any = false; int n = 2;
  if (m.mod.ok && m.mod.id == id) { out[0] = hidBits(d, len, m.mod.bit, 8, false); any = true; }
  if (m.keys.ok && m.keys.id == id) { any = true; for (int k = 0; k < m.keys.size && n < 8; k++) { uint8_t u = hidBits(d, len, m.keys.bit + k * 8, 8, false); if (u > 3) out[n++] = u; } }
  if (m.bmp.ok && m.bmp.id == id) { any = true; for (int k = 0; k < m.bmp.size && n < 8; k++) if (hidBits(d, len, m.bmp.bit + k, 1, false)) out[n++] = m.bmpMin + k; }
  return any;
}
