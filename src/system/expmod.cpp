// GameOS — модулі на роз'ємі EXP (див. expmod.h)
#include "../voltix.h"
#include "expmod.h"
#include "nfc.h"
#include "modpins.h"
#include <Wire.h>
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include "i2cbus.h"
#define OWN_BUS 1
#endif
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
static bool imuBusy() { return false; }
#else

// ── Гіроскоп MPU6050 ─────────────────────────────────────────────────────────
enum : uint8_t { BUS_NO, BUS_SCREEN, BUS_EXP };
static uint8_t bus = BUS_NO, addr = 0x68;
#if defined(BOARD_ULTRA)
static uint8_t SDA_P = PIN_EXP4, SCL_P = PIN_EXP5;                     // справжні номери дає modpins.h
static inline void t2() { delayMicroseconds(2); }
static inline void lo(uint8_t p) { digitalWrite(p, LOW); }
static inline void hi(uint8_t p) { digitalWrite(p, HIGH); }           // відкритий колектор: HIGH лише відпускає лінію
static void sclUp() { hi(SCL_P); for (int i = 0; i < 1500 && !digitalRead(SCL_P); i++) delayMicroseconds(2); t2(); }   // модуль може притримати такт (до 3 мс)
static void i2cStart() { hi(SDA_P); hi(SCL_P); t2(); lo(SDA_P); t2(); lo(SCL_P); t2(); }
static void i2cStop() { lo(SDA_P); t2(); hi(SCL_P); t2(); hi(SDA_P); t2(); }
static bool i2cPut(uint8_t v) {
  for (int i = 0; i < 8; i++, v <<= 1) { v & 0x80 ? hi(SDA_P) : lo(SDA_P); t2(); sclUp(); lo(SCL_P); }
  hi(SDA_P); t2(); sclUp(); bool ack = !digitalRead(SDA_P); lo(SCL_P); t2(); return ack;
}
static uint8_t i2cGet(bool more) {
  uint8_t v = 0; hi(SDA_P);
  for (int i = 0; i < 8; i++) { t2(); sclUp(); v = v << 1 | digitalRead(SDA_P); lo(SCL_P); }
  more ? lo(SDA_P) : hi(SDA_P); t2(); sclUp(); lo(SCL_P); hi(SDA_P); return v;
}
#endif
#if defined(BOARD_ULTRA)
// Узяти два контакти під I2C. Лінії, які щось тягне до нуля (буззер, замикання), — не I2C: віддаємо назад і не чіпаємо
static void busOff() { for (uint8_t p : {SDA_P, SCL_P}) { pinMode(p, INPUT); audioLend(p, false); } }
static bool busOn() {
  if (!modReady(MG_GYRO)) return false; SDA_P = modGpio(MP_SDA); SCL_P = modGpio(MP_SCL);
  for (uint8_t p : {SDA_P, SCL_P}) { audioLend(p, true); pinMode(p, INPUT_PULLUP); } delayMicroseconds(60);
  if (!digitalRead(SDA_P) || !digitalRead(SCL_P)) { busOff(); return false; }
  for (uint8_t p : {SDA_P, SCL_P}) { digitalWrite(p, HIGH); pinMode(p, OUTPUT_OPEN_DRAIN | INPUT | PULLUP); } return true;
}
#endif
static bool regRead(uint8_t r, uint8_t* b, int n) {
#if defined(OWN_BUS)
  if (bus == BUS_SCREEN) return busRead(0, addr, &r, 1, b, n) == BUS_OK;
#else
  if (bus == BUS_SCREEN) {
    Wire.beginTransmission(addr); Wire.write(r); if (Wire.endTransmission(false) || (int)Wire.requestFrom((int)addr, n) != n) return false;
    for (int i = 0; i < n; i++) b[i] = Wire.read(); return true;
  }
#endif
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
#if defined(OWN_BUS)
  if (bus == BUS_SCREEN) { const uint8_t b[2] = {r, v}; return busWrite(0, addr, b, 2, nullptr, 0) == BUS_OK; }
#else
  if (bus == BUS_SCREEN) { Wire.beginTransmission(addr); Wire.write(r); Wire.write(v); return Wire.endTransmission() == 0; }
#endif
#if defined(BOARD_ULTRA)
  if (bus == BUS_EXP) { i2cStart(); bool ok = i2cPut(addr << 1) && i2cPut(r) && i2cPut(v); i2cStop(); return ok; }
#endif
  return false;
}
// Датчик має назвати свій номер і запам'ятати записане. Самої лише відповіді на адресу мало: її дає будь-що, що тягне лінію
static bool probe() {
  for (uint8_t a : {0x68, 0x69}) {
    addr = a; uint8_t id = 0, v = 0; if (!regWrite(0x6B, 0) || !regRead(0x75, &id, 1) || !id || id == 0xFF) continue;
    bool real = true; for (uint8_t t : {0x10, 0x08}) real = real && regWrite(0x1B, t) && regRead(0x1B, &v, 1) && v == t;      // лишається ±500°/с
    if (real) { regWrite(0x1C, 0); regWrite(0x1A, 3); return true; }                                                              // ±2g, фільтр 44 Гц
  }
  return false;
}
static bool imuBusy() { return bus != BUS_NO; }
bool imuBegin() {
  if (bus != BUS_NO) return true;
  bus = BUS_SCREEN; if (probe()) return true;
#if defined(BOARD_ULTRA)
  if (busOn()) { bus = BUS_EXP; if (probe()) return true; busOff(); }
#endif
  bus = BUS_NO; return false;
}
void imuEnd() {
  if (bus == BUS_NO) return;
  regWrite(0x6B, 0x40);                                                // датчик теж засинає
#if defined(BOARD_ULTRA)
  if (bus == BUS_EXP) busOff();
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
static uint8_t P_SCK = PIN_EXP1, P_CE = PIN_EXP2, P_MISO = PIN_EXP3, P_MOSI = PIN_EXP4, P_CSN = PIN_EXP5;      // справжні номери дає modpins.h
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
  P_SCK = modGpio(MP_RSCK); P_CE = modGpio(MP_RCE); P_MISO = modGpio(MP_RMISO); P_MOSI = modGpio(MP_RMOSI); P_CSN = modGpio(MP_RCSN);
  audioPinsHold(true);                                                 // звук мовчить, доки радіо займає і його контакт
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

// ═════════════════════════ NFC: PN532 (nfc.h) ═══════════════════════════════
#if defined(BOARD_ULTRA)
static const uint8_t TAG_MAX_PAGE = 231;
static bool tagRead4(uint8_t page, uint8_t* b16);          // 4 сторінки по 4 байти
static bool tagWrite(uint8_t page, const uint8_t* b4);
static bool tagHere(bool& type2);                           // чи лежить мітка просто зараз

#if defined(GAMEOS_EMU)
static uint8_t emuTag[45 * 4] = {4, 1, 2, 3, 4, 5, 6, 7, 8, 0x48, 0, 0, 0xE1, 0x10, 0x12, 0, 3, 0, 0xFE, 0}; static bool nfcOn = false; static uint32_t nfcT = 0;
static bool tagRead4(uint8_t p, uint8_t* b) { for (int i = 0; i < 16; i++) b[i] = emuTag[(p * 4 + i) % sizeof emuTag]; return true; }
static bool tagWrite(uint8_t p, const uint8_t* b) { if (p < 4 || p > 39) return false; memcpy(emuTag + p * 4, b, 4); return true; }
static bool tagHere(bool& t2) { t2 = true; return emuHas("nfc"); }
bool nfcBegin() { nfcT = millis(); return nfcOn = emuHas("nfc"); }
void nfcEnd() { nfcOn = false; }
static bool pollStep(bool& has, bool& type2) { if (millis() - nfcT < 300) return false; has = millis() / 6000 % 3 != 0; type2 = true; nfcT = millis(); return true; }
#else
static bool nfcOn = false, asked = false; static uint32_t nfcT = 0;
static const uint8_t PN = 0x24;
static bool pnReady() { i2cStart(); bool ok = i2cPut(PN << 1 | 1); uint8_t s = ok ? i2cGet(false) : 0; i2cStop(); return ok && (s & 1); }
static bool pnWait(uint32_t ms) { uint32_t t = millis(); while (millis() - t < ms) { if (pnReady()) return true; delay(1); } return false; }
static bool pnSend(const uint8_t* c, uint8_t n) {           // кадр: 00 00 FF LEN LCS D4 … DCS 00, далі модуль підтверджує
  i2cStart(); bool ok = i2cPut(PN << 1); uint8_t len = n + 1, sum = 0xD4;
  for (uint8_t v : {(uint8_t)0, (uint8_t)0, (uint8_t)0xFF, len, (uint8_t)(~len + 1), (uint8_t)0xD4}) ok = ok && i2cPut(v);
  for (int i = 0; i < n; i++) { ok = ok && i2cPut(c[i]); sum += c[i]; }
  ok = ok && i2cPut(~sum + 1) && i2cPut(0); i2cStop(); if (!ok || !pnWait(15)) return false;
  static const uint8_t ACK[6] = {0, 0, 0xFF, 0, 0xFF, 0}; bool good = true; i2cStart(); if (!i2cPut(PN << 1 | 1)) { i2cStop(); return false; } i2cGet(true);
  for (int i = 0; i < 6; i++) good &= i2cGet(i < 5) == ACK[i]; i2cStop(); return good;
}
static int pnRecv(uint8_t cmd, uint8_t* b, int cap) {       // повертає довжину даних після D5 cmd+1, −1 — помилка
  i2cStart(); if (!i2cPut(PN << 1 | 1)) { i2cStop(); return -1; } i2cGet(true); uint8_t h[5]; for (auto& v : h) v = i2cGet(true);
  uint8_t len = h[3]; if (h[0] || h[1] || h[2] != 0xFF || (uint8_t)(len + h[4]) || len < 2) { i2cGet(false); i2cStop(); return -1; }
  uint8_t sum = 0; int n = 0; bool ok = true;
  for (int i = 0; i < len; i++) { uint8_t v = i2cGet(true); sum += v; if (i == 0) ok &= v == 0xD5; else if (i == 1) ok &= v == cmd + 1; else if (n < cap) b[n++] = v; }
  sum += i2cGet(true); i2cGet(false); i2cStop(); return ok && !sum ? n : -1;
}
static int pnCmd(const uint8_t* c, uint8_t n, uint8_t* b, int cap, uint32_t ms = 60) { return pnSend(c, n) && pnWait(ms) ? pnRecv(c[0], b, cap) : -1; }
static bool gotTag(const uint8_t* b, int n, bool& type2) { if (n < 6 || !b[0]) return false; type2 = b[4] == 0x00; return true; }   // SAK 0 — мітка без паролів
bool nfcBegin() {
  if (bus != BUS_NO) return false;                          // ті самі піни зайняв гіроскоп
  if (!busOn()) return nfcOn = false;
  uint8_t b[8]; const uint8_t ver[] = {0x02}, sam[] = {0x14, 1, 0x14, 1}, retry[] = {0x32, 5, 0xFF, 1, 2}; bool ok = false;
  for (int i = 0; i < 3 && !ok; i++) { ok = pnCmd(sam, 4, b, 8) >= 0 && pnCmd(ver, 1, b, 8) >= 4 && b[0] == 0x32; if (!ok) delay(5); }   // перша команда після сну може загубитись
  if (ok) pnCmd(retry, 5, b, 8);                            // не чекати мітку вічно
  if (!ok) busOff();
  asked = false; nfcT = 0; return nfcOn = ok;
}
void nfcEnd() { if (!nfcOn) return; const uint8_t sleep[] = {0x16, 0x20}; uint8_t b[4]; pnCmd(sleep, 2, b, 4, 20); busOff(); nfcOn = asked = false; }
static const uint8_t FIND[] = {0x4A, 1, 0};
static bool pollStep(bool& has, bool& type2) {              // запитали — і малюємо далі, відповідь заберемо потім
  if (!asked) { if (millis() - nfcT < 200) return false; nfcT = millis(); if (!pnSend(FIND, 3)) { has = false; return true; } asked = true; return false; }
  if (!pnReady()) { if (millis() - nfcT > 600) { asked = false; has = false; return true; } return false; }
  uint8_t b[24]; int n = pnRecv(0x4A, b, sizeof b); asked = false; nfcT = millis(); has = gotTag(b, n, type2); return true;
}
static bool tagHere(bool& type2) { if (asked) { pnWait(200); uint8_t x[24]; pnRecv(0x4A, x, sizeof x); asked = false; } uint8_t b[24]; return gotTag(b, pnCmd(FIND, 3, b, sizeof b, 200), type2); }
static bool tagRead4(uint8_t p, uint8_t* b16) { uint8_t c[] = {0x40, 1, 0x30, p}, b[20]; int n = pnCmd(c, 4, b, sizeof b); if (n < 17 || b[0] & 0x3F) return false; memcpy(b16, b + 1, 16); return true; }
static bool tagWrite(uint8_t p, const uint8_t* d) { uint8_t c[] = {0x40, 1, 0xA2, p, d[0], d[1], d[2], d[3]}, b[4]; return pnCmd(c, 8, b, sizeof b, 100) >= 1 && !(b[0] & 0x3F); }
#endif

static const char* const URI[] = {"", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:"};
static bool tagLoad(NfcTag& t) {
  uint8_t h[16]; if (!tagRead4(0, h)) return false;
  t.kind = NFC_NTAG; uint8_t cc = h[14]; t.bytes = cc * 8; strcpy(t.type, cc == 0x12 ? "NTAG213" : cc == 0x3E ? "NTAG215" : cc == 0x6D ? "NTAG216" : "Ultralight");
  t.readOnly = h[12] != 0xE1 || (h[15] & 0x0F) || h[10] || h[11]; t.blank = true; t.link = false; t.data[0] = 0;
  if (h[12] != 0xE1) return true;                           // не розмічена під NDEF — показати, але не чіпати
  uint8_t m[208]; for (int i = 0; i < 208; i += 16) if (i >= t.bytes || !tagRead4(4 + i / 4, m + i)) { if (!i) return false; memset(m + i, 0, 208 - i); break; }
  int p = 0; while (p < 190 && m[p] != 3) { if (m[p] == 0) p++; else if (m[p] == 0xFE) return true; else p += 2 + m[p + 1]; }
  if (p >= 190 || !m[p + 1]) return true;
  t.blank = false; const uint8_t* r = m + p + 2; int room = 208 - (p + 2);
  if (!(r[0] & 0x10) || r[1] != 1) { strcpy(t.data, "(other data)"); return true; }
  int n = min((int)r[2], room - 4), at = 0; const uint8_t* d = r + 4;
  if (r[3] == 'U' && n > 0) { t.link = true; at = strlcpy(t.data, d[0] < 7 ? URI[d[0]] : "", sizeof t.data); d++; n--; }
  else if (r[3] == 'T' && n > 0) { int l = (d[0] & 0x3F) + 1; if (l > n) l = n; d += l; n -= l; }
  else { strcpy(t.data, "(other data)"); return true; }
  for (int i = 0; i < n && at < (int)sizeof t.data - 1; i++) t.data[at++] = d[i]; t.data[at] = 0; return true;
}
bool nfcPoll(NfcTag& t) {
  if (!nfcOn) return false; bool has = false, type2 = false; if (!pollStep(has, type2)) return false;
  memset(&t, 0, sizeof t); if (!has) return true; if (!type2) { t.kind = NFC_OTHER; return true; }
  if (!tagLoad(t)) t.kind = NFC_NOTAG; return true;         // забрали посеред читання
}
bool nfcWrite(const char* data, bool link, char* err, size_t en) {
  auto fail = [&](const char* e) { strlcpy(err, e, en); return false; }; bool type2; NfcTag t{};
  if (!nfcOn || !tagHere(type2)) return fail("Tag moved away"); if (!type2) return fail("Not an NTAG tag"); if (!tagLoad(t)) return fail("Tag moved away"); if (t.readOnly) return fail("Tag is read-only");
  uint8_t m[208] = {0}; int n = 2; m[0] = 3; size_t len = strlen(data);
  if (len) {
    int pre = 0; if (link) for (int i = 1; i < 7; i++) if (!strncmp(data, URI[i], strlen(URI[i]))) { pre = i; break; }
    if (link) { data += strlen(URI[pre]); len = strlen(data); }
    size_t pl = len + (link ? 1 : 3); if (pl > 190 || pl + 7 > t.bytes) return fail("Too long for this tag");
    m[1] = pl + 4; m[2] = 0xD1; m[3] = 1; m[4] = pl; m[5] = link ? 'U' : 'T'; if (link) m[6] = pre; else { m[6] = 2; m[7] = 'e'; m[8] = 'n'; }
    n = link ? 7 : 9; memcpy(m + n, data, len); n += len;
  }
  m[n++] = 0xFE; uint8_t first[4] = {3, 0, m[2], m[3]};
  if (!tagWrite(4, first)) return fail("Tag moved away");   // довжину пишемо останньою: обірваний запис лишить порожню мітку, а не сміття
  for (int i = 4; i < n; i += 4) if (!tagWrite(4 + i / 4, m + i)) return fail("Hold it still, try again");
  if (!tagWrite(4, m)) return fail("Hold it still, try again");
  for (int i = 0; i < n; i += 16) { uint8_t b[16]; if (!tagRead4(4 + i / 4, b) || memcmp(b, m + i, min(16, n - i))) return fail("Check failed, try again"); }
  return true;
}
#endif

// Ігри та іграшки для гіроскопа з'являються в меню, лише коли він є. Поки ним хтось користується, він точно на місці
static volatile bool imuFound = false;
bool imuHere(bool look) { if (look) { const bool was = imuBusy(); imuFound = imuBegin(); if (!was) imuEnd(); } return imuFound; }

static float g0[3] = {0, 0, 1}; static bool gGet(float* g, float* spin = nullptr) { ImuData d; if (!imuRead(d)) return false; g[0] = d.ax; g[1] = d.ay; g[2] = d.az; if (spin) *spin = sqrtf(d.gx * d.gx + d.gy * d.gy + d.gz * d.gz); return true; }
bool tiltZero() { float s[3] = {0, 0, 0}, g[3]; for (int i = 0; i < 6; i++) { if (!gGet(g)) return false; for (int k = 0; k < 3; k++) s[k] += g[k]; delay(2); } const float l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); if (l < 0.5f) return true; for (int k = 0; k < 3; k++) g0[k] = s[k] / l; return true; }
bool tiltRead(float& x, float& y, float* spin) {              // вниз по схилу — туди, куди покотилася б кулька
  float g[3]; if (!gGet(g, spin)) return false; float r[3] = {0, 0, 0}; const int a = max(1, (int)vs.imuAxis) - 1; r[a >> 1] = a & 1 ? -1 : 1;
  const float d[3] = {g[0] - g0[0], g[1] - g0[1], g[2] - g0[2]}, u[3] = {g0[1] * r[2] - g0[2] * r[1], g0[2] * r[0] - g0[0] * r[2], g0[0] * r[1] - g0[1] * r[0]}; x = -(d[0] * r[0] + d[1] * r[1] + d[2] * r[2]); y = d[0] * u[0] + d[1] * u[1] + d[2] * u[2]; return true;
}
bool tiltStart() {
  if (!imuBegin()) { uiToast("No gyroscope there", nullptr, 1500); return false; } delay(30); if (!tiltZero()) { imuEnd(); return false; } if (vs.imuAxis >= 1 && vs.imuAxis <= 6) return true;
  const uint32_t t0 = millis(); keyConsumeAll(); int held = 0; for (;;) {                  // один раз: яка вісь датчика дивиться праворуч
    uiFrameBegin(); systemLoop(); float g[3]; if (!gGet(g) || keyPressed(BTN_B)) { imuEnd(); keyConsumeAll(); u8g2.startTransition(-1); return false; }
    int a = 0; float m = 0; for (int k = 0; k < 3; k++) { const float d = g[k] - g0[k]; if (fabsf(d) > fabsf(m)) { m = d; a = k; } } held = fabsf(m) > 0.3f && millis() - t0 > 900 ? held + 1 : 0;
    u8g2.clearBuffer(); uiHeader("Gyroscope"); const float k = 0.5f - 0.5f * cosf(millis() * 0.0025f), s = sinf(k * 0.5f), c = cosf(k * 0.5f); auto X = [&](float x, float y) { return 64 + (int)roundf(x * c - y * s); }; auto Y = [&](float x, float y) { return 32 + (int)roundf(x * s + y * c); };
    const float q[8] = {-24, -9, 24, -9, 24, 9, -24, 9}; for (int i = 0; i < 4; i++) { const int j = (i + 1) & 3; u8g2.drawLine(X(q[i * 2], q[i * 2 + 1]), Y(q[i * 2], q[i * 2 + 1]), X(q[j * 2], q[j * 2 + 1]), Y(q[j * 2], q[j * 2 + 1])); } u8g2.drawLine(X(-10, -6), Y(-10, -6), X(10, -6), Y(10, -6)); u8g2.drawLine(X(-10, 6), Y(-10, 6), X(10, 6), Y(10, 6)); u8g2.drawLine(X(-10, -6), Y(-10, -6), X(-10, 6), Y(-10, 6)); u8g2.drawLine(X(10, -6), Y(10, -6), X(10, 6), Y(10, 6)); u8g2.drawDisc(X(17, 0), Y(17, 0), 2); u8g2.drawDisc(X(-17, 0), Y(-17, 0), 2);
    u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(60, "Tilt it to the right"); u8g2.sendBuffer();
    if (held > 12) { vs.imuAxis = a * 2 + (m > 0 ? 1 : 0) + 1; settingsSave(); audioEvent(SND_SUCCESS); for (int i = 0; i < 70; i++) { uiFrameBegin(); systemLoop(); u8g2.clearBuffer(); uiHeader("Gyroscope"); u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(60, "Now hold it level"); u8g2.drawRFrame(40, 23, 49, 19, 2); u8g2.drawFrame(54, 26, 21, 13); u8g2.sendBuffer(); frameLimiter(); } keyConsumeAll(); u8g2.startTransition(1); return tiltZero(); }
    frameLimiter();
  }
}
