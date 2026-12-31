// Voltix — ІЧ (див. ir.h)
#include "../voltix.h"
#include "ir.h"
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <memory>
#include <esp_task_wdt.h>

extern uint8_t irPin, irRxPin;
#include "modpins.h"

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


// ═══════════════════════════ Відправка ═══════════════════════════════════════
// Усе йде через апаратну несучу (irTxBegin/irMark/irSpace у vmain.cpp): сигнал стабільний під
// Wi-Fi/BLE/звуком, а світлодіод D2 (якщо він є на платі) повторює кожен імпульс.
void irTxBegin(uint32_t hz); void irTxEnd(); void irMark(uint32_t us); void irSpace(uint32_t us);
void irMirrorD2(bool on);

#define TB_MAX 1100
static uint32_t* tb = nullptr; static int tn = 0; static bool tOn = false;      // з купи, під час першої посилки
static bool tbReady() { if (!tb) tb = (uint32_t*)malloc(TB_MAX * 4); return tb; }
static void seg(bool on, uint32_t us) {              // додає рівень; сусідні однакові зливаються
  if (!us || !tbReady()) return;
  if (tn == 0 && !on) return;                        // посилка починається з імпульсу
  if (tn && tOn == on) { tb[tn - 1] += us; return; }
  if (tn < TB_MAX) { tb[tn++] = us; tOn = on; }
}
static void bitPWM(uint32_t mark, uint32_t sp0, uint32_t sp1, bool b) { seg(true, mark); seg(false, b ? sp1 : sp0); }

static void sendTimings(uint32_t hz, int reps, uint32_t framePeriodUs) {
  if (!tn) return;
  irTxBegin(hz);
  for (int r = 0; r < reps; r++) {
    uint32_t used = 0;
    for (int i = 0; i < tn; i++) { used += tb[i]; if (i & 1) irSpace(tb[i]); else irMark(tb[i]); }
    if (tn & 1) irSpace(0);                          // закінчилось імпульсом — гасимо несучу
    if (framePeriodUs > used && r + 1 < reps) irSpace(framePeriodUs - used);
    esp_task_wdt_reset();
  }
  irTxEnd();
}

static bool sendRawFromFile(const char* path, const IrSignal& s) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  f.seek(s.dataPos);
  String l = f.readStringUntil('\n'); f.close();
  int c = l.indexOf(':'); if (c < 0) return false;
  const char* p = l.c_str() + c + 1;
  tn = 0; if (!tbReady()) return false;
  while (*p && tn < TB_MAX) {
    while (*p == ' ') p++;
    if (!*p) break;
    char* e; uint32_t v = strtoul(p, &e, 10);
    if (e == p) break;
    p = e;
    if (v) tb[tn++] = v;
  }
  if (tn < 2) return false;
  sendTimings(constrain(s.freq ? s.freq : 38000, 10000u, 60000u), 1, 0);
  return true;
}

static void encNEC(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3) {
  tn = 0; seg(true, 9000); seg(false, 4500);
  uint8_t d[4] = {b0, b1, b2, b3};
  for (int i = 0; i < 32; i++) bitPWM(560, 560, 1690, (d[i >> 3] >> (i & 7)) & 1);
  seg(true, 560);
}
static void encSamsung(uint8_t a, uint8_t c) {
  tn = 0; seg(true, 4500); seg(false, 4500);
  uint8_t d[4] = {a, a, c, (uint8_t)~c};
  for (int i = 0; i < 32; i++) bitPWM(550, 550, 1650, (d[i >> 3] >> (i & 7)) & 1);
  seg(true, 550);
}
static void manch(bool b, uint32_t T) { if (b) { seg(false, T); seg(true, T); } else { seg(true, T); seg(false, T); } }   // RC5: 1 = пауза→імпульс
static void encRC5(uint8_t a, uint8_t c, bool ext) {
  tn = 0; const uint32_t T = 889;
  manch(true, T);                                    // старт
  manch(ext ? !((c >> 6) & 1) : true, T);            // RC5X: інвертований 7-й біт команди
  manch(false, T);                                   // toggle
  for (int i = 4; i >= 0; i--) manch((a >> i) & 1, T);
  for (int i = 5; i >= 0; i--) manch((c >> i) & 1, T);
}
static void m6(bool b, uint32_t T) { if (b) { seg(true, T); seg(false, T); } else { seg(false, T); seg(true, T); } }     // RC6: 1 = імпульс→пауза
static void encRC6(uint8_t a, uint8_t c) {
  tn = 0; const uint32_t T = 444;
  seg(true, 6 * T); seg(false, 2 * T);               // лідер
  m6(true, T);                                       // старт
  for (int i = 0; i < 3; i++) m6(false, T);          // режим 0
  seg(false, 2 * T); seg(true, 2 * T);               // trailer (подвійний біт 0)
  for (int i = 7; i >= 0; i--) m6((a >> i) & 1, T);
  for (int i = 7; i >= 0; i--) m6((c >> i) & 1, T);
}
static void encSIRC(uint32_t a, uint32_t c, int abits) {
  tn = 0; seg(true, 2400); seg(false, 600);
  uint32_t v = (c & 0x7F) | (a << 7); int n = 7 + abits;
  for (int i = 0; i < n; i++) { seg(true, ((v >> i) & 1) ? 1200 : 600); seg(false, 600); }
}

bool irSendSignal(const char* path, const IrSignal& s) {
  bool ok = true;
  if (s.raw) ok = sendRawFromFile(path, s);
  else {
    String p = s.protocol; p.toLowerCase();
    uint32_t a = s.address, c = s.command;
    if (p == "nec" || p == "nec42") { encNEC(a & 0xFF, ~a & 0xFF, c & 0xFF, ~c & 0xFF); sendTimings(38000, 1, 0); }
    else if (p == "necext" || p == "nec42ext") { encNEC(a & 0xFF, (a >> 8) & 0xFF, c & 0xFF, (c >> 8) & 0xFF); sendTimings(38000, 1, 0); }
    else if (p == "samsung32" || p == "samsung") { encSamsung(a & 0xFF, c & 0xFF); sendTimings(38000, 1, 0); }
    else if (p == "rc5") { encRC5(a & 0x1F, c & 0x3F, false); sendTimings(36000, 1, 0); }
    else if (p == "rc5x") { encRC5(a & 0x1F, c & 0x7F, true); sendTimings(36000, 1, 0); }
    else if (p == "rc6") { encRC6(a & 0xFF, c & 0xFF); sendTimings(36000, 1, 0); }
    else if (p == "sirc") { encSIRC(a & 0x1F, c, 5); sendTimings(40000, 3, 45000); }
    else if (p == "sirc15") { encSIRC(a & 0xFF, c, 8); sendTimings(40000, 3, 45000); }
    else if (p == "sirc20") { encSIRC(a & 0x1FFF, c, 13); sendTimings(40000, 3, 45000); }
    else ok = false;
  }
  return ok;
}

bool irPlayFile(const char* path) {
  std::unique_ptr<IrSignal[]> sig(new (std::nothrow) IrSignal[48]); if (!sig) return false;   // 2.7 КБ лише на час роботи
  int n = irLoadRemote(path, sig.get(), 48);
  bool ok = n > 0;
  for (int i = 0; i < n; i++) { ok &= irSendSignal(path, sig[i]); delay(80); esp_task_wdt_reset(); }
  return ok;
}

// ═══════════════════════════ Прийом ══════════════════════════════════════════
static IRrecv* rx = nullptr;
static uint8_t rxPin = 255;
static decode_results res;
static bool rxOn = false;
static uint32_t d2BlinkOff = 0;
static uint16_t noise = 0, noiseNow = 0; static uint32_t noiseT = 0;
static uint64_t lastVal = 0; static uint32_t lastT = 0;

void irRxStart() {
#if defined(BOARD_ULTRA)
  irRxPin = modGpio(MP_IR);
#endif
  if (rxOn && rxPin == irRxPin) return;
  // disableIRIn() звільняє таймер, а друге його вимикання поспіль — падіння (так вмирало «IR learn» → назад → «IR receiver»).
  // Деструктор вимикає сам, тож приймач лишаємо жити між екранами, а видаляємо лише ввімкненим — коли змінився пін
  if (rx && rxPin != irRxPin) { if (rxOn) audioLend(rxPin, false); else rx->enableIRIn(); delete rx; rx = nullptr; }
  if (!rx) rx = new IRrecv(irRxPin, 512, 20, true);   // буфер під довгі (кондиціонерні) посилки, пауза-кінець 20 мс
  rxPin = irRxPin; audioLend(rxPin, true);
  pinMode(irRxPin, INPUT);
  // фільтр: невідомі сигнали коротші за 18 імпульсів — шум; допуск таймінгів 30%
  rx->setUnknownThreshold(vs.irRxFilter ? 18 : 6);
  rx->setTolerance(30);
  rx->enableIRIn();
  rxOn = true;
}

void irRxStop() {
  if (rx && rxOn) { rx->disableIRIn(); audioLend(rxPin, false); }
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
  if (d2BlinkOff && (int32_t)(now - d2BlinkOff) >= 0) { d2BlinkOff = 0; irMirrorD2(false); }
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
  c.freq = (res.decode_type == RC5 || res.decode_type == RC5X || res.decode_type == RC6) ? 36000 : res.decode_type == SONY ? 40000 : 38000;
  irMirrorD2(true); d2BlinkOff = millis() + 120;       // D2 блимає, коли приймач щось почув
  uint16_t* raw = resultToRawArray(&res);
  c.rawLen = min((uint16_t)512, getCorrectedRawLength(&res));
  if (raw) { memcpy(c.raw, raw, c.rawLen * 2); delete[] raw; }
  rx->resume();
  return true;
}

bool irSaveCapture(const char* path, const char* name, const IrCapture& c, bool forceRaw) {
  bool exists = LittleFS.exists(path);
  File f = LittleFS.open(path, exists ? "a" : "w");
  if (!f) return false;
  if (!exists) f.print("Filetype: IR signals file\nVersion: 1\n");
  f.printf("#\nname: %s\n", name);
  if (c.known && !forceRaw) {
    f.printf("type: parsed\nprotocol: %s\n", c.protocol);
    f.printf("address: %02X %02X %02X %02X\n", c.address & 0xFF, (c.address >> 8) & 0xFF, (c.address >> 16) & 0xFF, c.address >> 24);
    f.printf("command: %02X %02X %02X %02X\n", c.command & 0xFF, (c.command >> 8) & 0xFF, (c.command >> 16) & 0xFF, c.command >> 24);
  } else {
    f.printf("type: raw\nfrequency: %u\nduty_cycle: 0.330000\ndata:", (unsigned)(c.freq ? c.freq : 38000));
    for (int i = 0; i < c.rawLen; i++) f.printf(" %u", c.raw[i]);
    f.print("\n");
  }
  f.close();
  return true;
}
