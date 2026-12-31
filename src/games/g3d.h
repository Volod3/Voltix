// GameOS — залиті трикутники з візерунком Баєра: спільне для тривимірних ігор
#pragma once
#include "engine.h"
namespace g3d {
struct V { float x, y, z; };
struct Tri { int16_t x[3], y[3]; uint8_t c; float z; };
static const uint8_t BAY[4][4] = {{8, 136, 40, 168}, {200, 72, 232, 104}, {56, 184, 24, 152}, {248, 120, 216, 88}};
static uint8_t* fb;                                           // буфер кадру: сторінки по 8 рядків
static void span(int y, int a, int b, int c) {
  if ((unsigned)y > 63) return; if (a > b) { const int t = a; a = b; b = t; } a = max(a, 0); b = min(b, 127); uint8_t* p = fb + (y >> 3) * 128; const uint8_t q = 1 << (y & 7); const uint8_t* r = BAY[y & 3]; for (int x = a; x <= b; x++) if (c > r[x & 3]) p[x] |= q; else p[x] &= ~q;
}
static void fill(const Tri& t, int ox = 0, int oy = 0, int col = -1) {      // ox, oy, col — чорна тінь довкола: фігура не губиться на тлі
  if (col < 0) col = t.c; int a = 0, b = 1, c = 2; if (t.y[a] > t.y[b]) { const int q = a; a = b; b = q; } if (t.y[b] > t.y[c]) { const int q = b; b = c; c = q; } if (t.y[a] > t.y[b]) { const int q = a; a = b; b = q; }
  const int ya = t.y[a] + oy, yb = t.y[b] + oy, yc = t.y[c] + oy; if (yc < 0 || ya > 63) return; const float k = yc > ya ? (float)(t.x[c] - t.x[a]) / (yc - ya) : 0;
  for (int y = max(ya, 0); y <= min(yc, 63); y++) { const float e = t.x[a] + k * (y - ya), f = y < yb ? t.x[a] + (float)(t.x[b] - t.x[a]) * (y - ya) / (yb - ya) : yc > yb ? t.x[b] + (float)(t.x[c] - t.x[b]) * (y - yb) / (yc - yb) : t.x[b]; span(y, (int)lroundf(e) + ox, (int)lroundf(f) + ox, col); }
}
}
