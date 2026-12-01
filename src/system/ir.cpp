// Voltix — ІЧ (див. ir.h)
#include "../voltix.h"
#include "ir.h"
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRrecv.h>
#include <IRutils.h>

extern uint8_t irPin, irRxPin;

// ═══════════════════════════ Відправка ═══════════════════════════════════════
static IRsend* tx = nullptr;
static uint8_t txPin = 255;

static IRsend& sender() {
  if (!tx || txPin != irPin) {
    delete tx;
    tx = new IRsend(irPin);
    txPin = irPin;
  }
  ledcDetachPin(irPin);          // пін міг бути прив'язаний до LEDC (ТВ-вимикач)
  tx->begin();
  return *tx;
}

static uint32_t parseHexBytes(String v) {
  // "04 00 00 00" → 0x00000004 (байти у файлі йдуть від молодшого)
  v.trim();
  uint32_t r = 0; int shift = 0;
  int i = 0;
  while (i < (int)v.length() && shift < 32) {
    while (i < (int)v.length() && v[i] == ' ') i++;
    if (i >= (int)v.length()) break;
    r |= (uint32_t)strtoul(v.substring(i, i + 2).c_str(), nullptr, 16) << shift;
    shift += 8; i += 2;
  }
  return r;
}

int irLoadRemote(const char* path, IrSignal* out, int max) {
  File f = LittleFS.open(path, "r");
  if (!f) return 0;
  int n = -1;
  while (f.available()) {
    uint32_t lineStart = f.position();
    String l = f.readStringUntil('\n'); l.trim();
    if (!l.length() || l[0] == '#') continue;
    int c = l.indexOf(':'); if (c < 0) continue;
    String k = l.substring(0, c); k.trim(); k.toLowerCase();
    String v = l.substring(c + 1); v.trim();
    if (k == "name") {
      if (n + 1 >= max) break;
      n++;
      memset(&out[n], 0, sizeof(IrSignal));
      strlcpy(out[n].name, v.c_str(), sizeof out[n].name);
      out[n].freq = 38000;
    } else if (n < 0) continue;
    else if (k == "type") out[n].raw = (v == "raw");
    else if (k == "protocol") strlcpy(out[n].protocol, v.c_str(), sizeof out[n].protocol);
    else if (k == "address") out[n].address = parseHexBytes(v);
    else if (k == "command") out[n].command = parseHexBytes(v);
    else if (k == "frequency") out[n].freq = v.toInt();
    else if (k == "data") out[n].dataPos = lineStart;
  }
  f.close();
  return n + 1;
}

static bool sendRawFromFile(const char* path, const IrSignal& s) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  f.seek(s.dataPos);
  String l = f.readStringUntil('\n'); f.close();
  int c = l.indexOf(':'); if (c < 0) return false;
  const char* p = l.c_str() + c + 1;
  static uint16_t buf[1024];
  uint16_t n = 0;
  uint16_t khz = constrain(s.freq ? s.freq / 1000 : 38, 10, 60);
  IRsend& t = sender();
  while (*p) {
    while (*p == ' ') p++;
    if (!*p) break;
    uint32_t v = strtoul(p, (char**)&p, 10);
    // пауза довша за 65 мс не влазить у uint16 — відправляємо накопичене і чекаємо
    if (v > 65000 && (n & 1)) { t.sendRaw(buf, n, khz); delay(v / 1000); n = 0; esp_task_wdt_reset(); continue; }
    if (n < 1024) buf[n++] = (uint16_t)min(v, (uint32_t)65000);
  }
  if (n) t.sendRaw(buf, n, khz);
  return true;
}

bool irSendSignal(const char* path, const IrSignal& s) {
  if (s.raw) return sendRawFromFile(path, s);
  IRsend& t = sender();
  String p = s.protocol; p.toLowerCase();
  uint32_t a = s.address, c = s.command;
  if (p == "nec" || p == "nec42") t.sendNEC(t.encodeNEC(a & 0xFF, c & 0xFF));
  else if (p == "necext" || p == "nec42ext") t.sendNEC(t.encodeNEC(a & 0xFFFF, c & 0xFF));
  else if (p == "samsung32" || p == "samsung") t.sendSAMSUNG(t.encodeSAMSUNG(a & 0xFF, c & 0xFF));
  else if (p == "rc5") t.sendRC5(t.encodeRC5(a & 0x1F, c & 0x3F), kRC5Bits);
  else if (p == "rc5x") t.sendRC5(t.encodeRC5X(a & 0x1F, c & 0x7F), kRC5XBits);
  else if (p == "rc6") t.sendRC6(t.encodeRC6(a & 0xFF, c & 0xFF), kRC6Mode0Bits);
  else if (p == "sirc") t.sendSony(t.encodeSony(kSony12Bits, c, a), kSony12Bits, 2);
  else if (p == "sirc15") t.sendSony(t.encodeSony(kSony15Bits, c, a), kSony15Bits, 2);
  else if (p == "sirc20") t.sendSony(t.encodeSony(kSony20Bits, c, a & 0x1F, a >> 5), kSony20Bits, 2);
  else return false;
  return true;
}

bool irPlayFile(const char* path) {
  static IrSignal sig[48];
  int n = irLoadRemote(path, sig, 48);
  bool ok = n > 0;
  for (int i = 0; i < n; i++) { ok &= irSendSignal(path, sig[i]); delay(80); esp_task_wdt_reset(); }
  return ok;
}

// ═══════════════════════════ Прийом ══════════════════════════════════════════
static IRrecv* rx = nullptr;
static uint8_t rxPin = 255;
static decode_results res;
static bool rxOn = false;
static uint16_t noise = 0, noiseNow = 0; static uint32_t noiseT = 0;
static uint64_t lastVal = 0; static uint32_t lastT = 0;

void irRxStart() {
  if (rxOn && rxPin == irRxPin) return;
  if (rx) { rx->disableIRIn(); delete rx; rx = nullptr; }
  rx = new IRrecv(irRxPin, 300, 15, true);
  rxPin = irRxPin;
  pinMode(irRxPin, INPUT);
  // фільтр: невідомі сигнали коротші за 18 імпульсів — шум; допуск таймінгів 30%
  rx->setUnknownThreshold(vs.irRxFilter ? 18 : 6);
  rx->setTolerance(30);
  rx->enableIRIn();
  rxOn = true;
}

void irRxStop() {
  if (rx && rxOn) rx->disableIRIn();
  rxOn = false;
}

uint16_t irRxNoise() { return noise; }

static void mapProtocol(IrCapture& c) {
  c.known = true;
  switch (res.decode_type) {
    case NEC:
      if (res.address > 0xFF) { strcpy(c.protocol, "NECext"); c.address = res.address; c.command = (res.command & 0xFF) | ((~res.command & 0xFF) << 8); }
      else { strcpy(c.protocol, "NEC"); c.address = res.address; c.command = res.command; }
      break;
    case SAMSUNG: strcpy(c.protocol, "Samsung32"); c.address = res.address & 0xFF; c.command = res.command & 0xFF; break;
    case RC5: case RC5X:
      strcpy(c.protocol, res.command > 63 ? "RC5X" : "RC5"); c.address = res.address; c.command = res.command; break;
    case RC6: strcpy(c.protocol, "RC6"); c.address = res.address; c.command = res.command; break;
    case SONY:
      if (res.bits == 12) { strcpy(c.protocol, "SIRC"); c.address = res.address; c.command = res.command; }
      else if (res.bits == 15) { strcpy(c.protocol, "SIRC15"); c.address = res.address; c.command = res.command; }
      else { strcpy(c.protocol, "SIRC20"); c.address = res.address | ((res.command >> 7) << 5); c.command = res.command & 0x7F; }
      break;
    default:
      c.known = false;
      strlcpy(c.protocol, res.decode_type == UNKNOWN ? "RAW" : typeToString(res.decode_type).c_str(), sizeof c.protocol);
  }
}

bool irRxPoll(IrCapture& c) {
  uint32_t now = millis();
  if (now - noiseT > 1000) { noise = noiseNow; noiseNow = 0; noiseT = now; }
  if (!rxOn || !rx->decode(&res)) return false;
  bool garbage = res.overflow ? false : (res.decode_type == UNKNOWN && getCorrectedRawLength(&res) < (vs.irRxFilter ? 24u : 8u));
  bool repeat = res.repeat || (res.decode_type != UNKNOWN && res.value == lastVal && now - lastT < 300);
  if (!garbage && res.decode_type != UNKNOWN) { lastVal = res.value; lastT = now; }
  if (garbage) noiseNow++;
  if (garbage || repeat) { rx->resume(); return false; }
  memset(&c, 0, sizeof c);
  c.valid = true;
  c.value = res.value; c.bits = res.bits;
  mapProtocol(c);
  uint16_t* raw = resultToRawArray(&res);
  c.rawLen = min((uint16_t)200, getCorrectedRawLength(&res));
  if (raw) { memcpy(c.raw, raw, c.rawLen * 2); delete[] raw; }
  rx->resume();
  return true;
}

bool irSaveCapture(const char* path, const char* name, const IrCapture& c) {
  bool exists = LittleFS.exists(path);
  File f = LittleFS.open(path, exists ? "a" : "w");
  if (!f) return false;
  if (!exists) f.print("Filetype: IR signals file\nVersion: 1\n");
  f.printf("#\nname: %s\n", name);
  if (c.known) {
    f.printf("type: parsed\nprotocol: %s\n", c.protocol);
    f.printf("address: %02X %02X %02X %02X\n", c.address & 0xFF, (c.address >> 8) & 0xFF, (c.address >> 16) & 0xFF, c.address >> 24);
    f.printf("command: %02X %02X %02X %02X\n", c.command & 0xFF, (c.command >> 8) & 0xFF, (c.command >> 16) & 0xFF, c.command >> 24);
  } else {
    f.print("type: raw\nfrequency: 38000\nduty_cycle: 0.330000\ndata:");
    for (int i = 0; i < c.rawLen; i++) f.printf(" %u", c.raw[i]);
    f.print("\n");
  }
  f.close();
  return true;
}
