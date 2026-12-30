#pragma once
#include "Arduino.h"
#define NEO_GRB 0
#define NEO_RGB 6
#define NEO_BRG 88
#define NEO_KHZ800 0
class Adafruit_NeoPixel {
 public:
  uint32_t c = 0;
  Adafruit_NeoPixel(int, int, int) {}
  void begin() {} void show() {} void clear() { c = 0; }
  uint8_t br = 255;
  void setBrightness(uint8_t b) { br = b; }
  uint8_t getBrightness() const { return br; } void setPin(int) {} void updateLength(int) {}
  void setPixelColor(int, uint32_t v) { c = v; }
  void setPixelColor(int, uint8_t r, uint8_t g, uint8_t b) { c = Color(r, g, b); }
  static uint32_t Color(uint8_t r, uint8_t g, uint8_t b) { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b; }
  static uint32_t ColorHSV(uint16_t h, uint8_t s = 255, uint8_t v = 255) { (void)h; (void)s; return Color(v, v, v); }
  static uint32_t gamma32(uint32_t x) { return x; }
  uint32_t getPixelColor(int) { return c; }
  uint16_t numPixels() const { return 1; }
  uint8_t* getPixels() const { return (uint8_t*)&c; }
};
