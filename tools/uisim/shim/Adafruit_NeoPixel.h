#pragma once
#include "Arduino.h"
#define NEO_GRB 0
#define NEO_RGB 6
#define NEO_BRG 88
#define NEO_KHZ800 0
// Один світлодіод: як у справжній бібліотеці, яскравість множиться вже на записаний колір, а видно його лише після show()
class Adafruit_NeoPixel {
 public:
  uint8_t px[4] = {}, rOffset = 1, gOffset = 0, bOffset = 2, br = 255; uint32_t shown = 0;
  Adafruit_NeoPixel(int, int, int) {}
  void begin() {} void clear() { memset(px, 0, 4); }
  void show() { shown = Color(px[rOffset], px[gOffset], px[bOffset]); }
  void setBrightness(uint8_t b) { if (b == br) return; for (int i = 0; i < 3; i++) px[i] = br ? px[i] * b / br : 0; br = b; }
  uint8_t getBrightness() const { return br; } void setPin(int) {} void updateLength(int) {}
  void setPixelColor(int n, uint32_t v) { setPixelColor(n, v >> 16, v >> 8, v); }
  void setPixelColor(int, uint8_t r, uint8_t g, uint8_t b) { px[rOffset] = r * br / 255; px[gOffset] = g * br / 255; px[bOffset] = b * br / 255; }
  static uint32_t Color(uint8_t r, uint8_t g, uint8_t b) { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b; }
  static uint32_t ColorHSV(uint16_t h, uint8_t s = 255, uint8_t v = 255) {
    const float x = h / 65536.0f * 6, f = x - (int)x; float r, g, b;
    switch ((int)x) { case 0: r = 1; g = f; b = 0; break; case 1: r = 1 - f; g = 1; b = 0; break; case 2: r = 0; g = 1; b = f; break; case 3: r = 0; g = 1 - f; b = 1; break; case 4: r = f; g = 0; b = 1; break; default: r = 1; g = 0; b = 1 - f; }
    auto k = [&](float q) { return (uint8_t)((q * s / 255 + (1 - s / 255.0f)) * v); }; return Color(k(r), k(g), k(b));
  }
  static uint32_t gamma32(uint32_t x) { auto g = [](uint8_t v) { return (uint8_t)(powf(v / 255.0f, 2.6f) * 255 + .5f); }; return Color(g(x >> 16), g(x >> 8), g(x)); }
  uint32_t getPixelColor(int) { return Color(px[rOffset], px[gOffset], px[bOffset]); }
  uint16_t numPixels() const { return 1; }
  uint8_t* getPixels() const { return (uint8_t*)px; }
};
