// GameOS — модулі на роз'ємі EXP (див. expmod.h)
#include "../voltix.h"
#include "expmod.h"
#include <Wire.h>
void audioReclaimPins(); void audioPinsHold(bool on);

#if defined(GAMEOS_EMU)
// ── Емулятор: модулі «під'єднує» змінна EMU_MOD (imu, nrf, cc) ───────────────
#include <cstdlib>
static bool emuHas(const char* m) { const char* e = getenv("EMU_MOD"); return e && strstr(e, m); }
bool imuBegin() { return emuHas("imu"); }
bool imuRead(ImuData& d) { float t = millis() / 1000.0f; d = {sinf(t) * 0.35f, cosf(t * 0.7f) * 0.3f, 0.9f, cosf(t) * 20, 0, sinf(t) * 25}; return emuHas("imu"); }
void imuEnd() {}
#if defined(BOARD_ULTRA)
RadioKind radioBegin() { return emuHas("nrf") ? RADIO_NRF24 : emuHas("cc") ? RADIO_CC1101 : RADIO_NONE; }
void radioEnd() {}
bool radioCarrier(int ch) { return abs(ch - 12) < 9 ? random(3) == 0 : abs(ch - 62) < 8 ? random(2) == 0 : random(60) == 0; }
int radioRssi(uint32_t hz) { float k = (hz % 100000000) / 1e6f; return -98 + (int)random(5) + (int)(50 * expf(-(k - 33.9f) * (k - 33.9f) * 90) * (millis() / 700 % 3 == 0)); }
#endif
#else

// ── Гіроскоп MPU6050 ─────────────────────────────────────────────────────────
enum : uint8_t { BUS_NO, BUS_SCREEN, BUS_EXP };
static uint8_t bus = BUS_NO, addr = 0x68;
#if defined(BOARD_ULTRA)
static const uint8_t SDA_P = PIN_EXP4, SCL_P = PIN_EXP5;
static inline void t2() { delayMicroseconds(2); }
static inline void lo(uint8_t p) { digitalWrite(p, LOW); }
static inline void hi(uint8_t p) { digitalWrite(p, HIGH); }           // відкритий колектор: HIGH лише відпускає лінію
static void i2cStart() { hi(SDA_P); hi(SCL_P); t2(); lo(SDA_P); t2(); lo(SCL_P); t2(); }
static void i2cStop() { lo(SDA_P); t2(); hi(SCL_P); t2(); hi(SDA_P); t2(); }
static bool i2cPut(uint8_t v) {
  for (int i = 0; i < 8; i++, v <<= 1) { v & 0x80 ? hi(SDA_P) : lo(SDA_P); t2(); hi(SCL_P); t2(); lo(SCL_P); }
  hi(SDA_P); t2(); hi(SCL_P); t2(); bool ack = !digitalRead(SDA_P); lo(SCL_P); t2(); return ack;
}
static uint8_t i2cGet(bool more) {
  uint8_t v = 0; hi(SDA_P);
  for (int i = 0; i < 8; i++) { t2(); hi(SCL_P); t2(); v = v << 1 | digitalRead(SDA_P); lo(SCL_P); }
  more ? lo(SDA_P) : hi(SDA_P); t2(); hi(SCL_P); t2(); lo(SCL_P); hi(SDA_P); return v;
}
#endif
static bool regRead(uint8_t r, uint8_t* b, int n) {
  if (bus == BUS_SCREEN) {
    Wire.beginTransmission(addr); Wire.write(r); if (Wire.endTransmission(false) || (int)Wire.requestFrom((int)addr, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = Wire.read(); return true;
  }
#if defined(BOARD_ULTRA)
  if (bus == BUS_EXP) {
    i2cStart(); bool ok = i2cPut(addr << 1) && i2cPut(r); if (ok) { i2cStart(); ok = i2cPut(addr << 1 | 1); }
    if (ok) for (int i = 0; i < n; i++) b[i] = i2cGet(i < n - 1);
    i2cStop(); return ok;
  }
#endif
  return false;
}
static bool regWrite(uint8_t r, uint8_t v) {
  if (bus == BUS_SCREEN) { Wire.beginTransmission(addr); Wire.write(r); Wire.write(v); return Wire.endTransmission() == 0; }
#if defined(BOARD_ULTRA)
  if (bus == BUS_EXP) { i2cStart(); bool ok = i2cPut(addr << 1) && i2cPut(r) && i2cPut(v); i2cStop(); return ok; }
#endif
  return false;
}
static bool probe() {
  for (uint8_t a : {0x68, 0x69}) { addr = a; if (regWrite(0x6B, 0)) { regWrite(0x1B, 0x08); regWrite(0x1C, 0); regWrite(0x1A, 3); return true; } }   // ±500°/с, ±2g, фільтр 44 Гц
  return false;
}
bool imuBegin() {
  if (bus != BUS_NO) return true;
  bus = BUS_SCREEN; if (probe()) return true;
#if defined(BOARD_ULTRA)
  bus = BUS_EXP;
  for (uint8_t p : {SDA_P, SCL_P}) { pinMode(p, INPUT_PULLUP); digitalWrite(p, HIGH); pinMode(p, OUTPUT_OPEN_DRAIN | INPUT | PULLUP); }
  if (probe()) return true;
  for (uint8_t p : {SDA_P, SCL_P}) pinMode(p, INPUT);
#endif
  bus = BUS_NO; return false;
}
void imuEnd() {
  if (bus == BUS_NO) return;
  regWrite(0x6B, 0x40);                                                // датчик теж засинає
#if defined(BOARD_ULTRA)
  if (bus == BUS_EXP) for (uint8_t p : {SDA_P, SCL_P}) pinMode(p, INPUT);
#endif
  bus = BUS_NO;
}
bool imuRead(ImuData& d) {
  uint8_t b[14]; if (!regRead(0x3B, b, 14)) return false;
  auto w = [&](int i) { return (float)(int16_t)(b[i] << 8 | b[i + 1]); };
  d = {w(0) / 16384, w(2) / 16384, w(4) / 16384, w(8) / 65.5f, w(10) / 65.5f, w(12) / 65.5f};
  return true;
}

// ── Радіоприймачі ────────────────────────────────────────────────────────────
#if defined(BOARD_ULTRA)
static const uint8_t P_SCK = PIN_EXP1, P_CE = PIN_EXP2, P_MISO = PIN_EXP3, P_MOSI = PIN_EXP4, P_CSN = PIN_EXP5;
static RadioKind kind = RADIO_NONE;
static uint8_t spiX(uint8_t v) {
  uint8_t r = 0;
  for (int i = 0; i < 8; i++, v <<= 1) { digitalWrite(P_MOSI, v >> 7); digitalWrite(P_SCK, HIGH); r = r << 1 | digitalRead(P_MISO); digitalWrite(P_SCK, LOW); }
  return r;
}
static void sel() { digitalWrite(P_CSN, LOW); if (kind == RADIO_CC1101) for (int i = 0; i < 100 && digitalRead(P_MISO); i++) delayMicroseconds(5); }   // CC1101 каже «готовий» нулем на MISO
static void unsel() { digitalWrite(P_CSN, HIGH); }
static uint8_t xfer(uint8_t cmd, uint8_t v) { sel(); spiX(cmd); uint8_t r = spiX(v); unsel(); return r; }
static void strobe(uint8_t c) { sel(); spiX(c); unsel(); }

static bool nrfInit() {
  kind = RADIO_NRF24; digitalWrite(P_CE, LOW); delay(5);
  for (uint8_t t : {0x2A, 0x15}) { xfer(0x20 | 0x05, t); if (xfer(0x05, 0xFF) != t) return false; }   // записане має прочитатись
  xfer(0x20 | 0x01, 0); xfer(0x20 | 0x06, 0x08); xfer(0x20 | 0x00, 0x03); delay(3); return true;      // без підтверджень, 2 Мбіт, прийом
}
static bool ccInit() {
  kind = RADIO_CC1101; strobe(0x30); delay(2);
  uint8_t v = xfer(0x31 | 0xC0, 0); if (v != 0x14 && v != 0x04 && v != 0x17) return false;
  static const uint8_t R[][2] = {{0x08, 0x32}, {0x0B, 0x06}, {0x10, 0xD8}, {0x12, 0x30}, {0x18, 0x18}, {0x1B, 0x07}, {0x1C, 0x00}, {0x1D, 0x91},
    {0x21, 0x56}, {0x23, 0xE9}, {0x24, 0x2A}, {0x25, 0x00}, {0x26, 0x1F}, {0x2C, 0x81}, {0x2D, 0x35}, {0x2E, 0x09}};   // смуга 81 кГц, лише вимір рівня
  for (auto& r : R) xfer(r[0], r[1]);
  return true;
}
RadioKind radioBegin() {
  audioPinsHold(true);                                                 // звук на EXP2 мовчить, доки там радіо
  pinMode(P_SCK, OUTPUT); digitalWrite(P_SCK, LOW); pinMode(P_MOSI, OUTPUT); pinMode(P_CSN, OUTPUT); digitalWrite(P_CSN, HIGH);
  pinMode(P_CE, OUTPUT); digitalWrite(P_CE, LOW); pinMode(P_MISO, INPUT_PULLUP);
  if (nrfInit() || ccInit()) return kind;
  radioEnd(); return RADIO_NONE;
}
void radioEnd() {
  if (kind == RADIO_NRF24) { digitalWrite(P_CE, LOW); xfer(0x20, 0); }
  if (kind == RADIO_CC1101) { strobe(0x36); strobe(0x39); }            // спокій і сон
  for (uint8_t p : {P_SCK, P_CE, P_MISO, P_MOSI, P_CSN}) pinMode(p, INPUT);
  kind = RADIO_NONE; audioPinsHold(false);
}
bool radioCarrier(int ch) {
  if (kind != RADIO_NRF24) return false;
  xfer(0x20 | 0x05, ch); digitalWrite(P_CE, HIGH); delayMicroseconds(175); bool hit = xfer(0x09, 0xFF) & 1; digitalWrite(P_CE, LOW); return hit;
}
int radioRssi(uint32_t hz) {
  if (kind != RADIO_CC1101) return -120;
  uint32_t f = (uint64_t)hz * 65536 / 26000000;
  strobe(0x36); xfer(0x0D, f >> 16); xfer(0x0E, f >> 8); xfer(0x0F, f); strobe(0x34);
  for (int i = 0; i < 60 && (xfer(0x35 | 0xC0, 0) & 0x1F) != 0x0D; i++) delayMicroseconds(20);   // калібрування ~0.8 мс
  delayMicroseconds(300);
  int r = xfer(0x34 | 0xC0, 0); return (r >= 128 ? r - 256 : r) / 2 - 74;
}
#endif
#endif
