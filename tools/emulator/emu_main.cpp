// GameOS — емулятор: справжня прошивка, зібрана для ПК (build.sh → build/libgameos_<плата>.so)
// ──────────────────────────────────────────────────────────────────────────────
// Керує нею Python (emulator.py — вікно в браузері, shoot.py — знімки за сценарієм)
// через C-функції emu_* нижче. Два режими часу:
//   реальний  — прошивка крутиться у своєму потоці, як на залізі;
//   віртуальний — час іде лише в emu_run(), натискання розкладені за часом заздалегідь
//                 (кадри однакові при кожному запуску — зручно для перевірок).
#include "../../src/voltix.h"
#include "../../src/system/net.h"
#include <Wire.h>
#include <SPI.h>
#include <WiFi.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <IRrecv.h>
#include <thread>
#include <atomic>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <fstream>
#include <sstream>

void setup();
void loop();
extern uint8_t builtinPin;

// ── глобальні об'єкти «заліза» ───────────────────────────────────────────────
HardwareSerial Serial;
TwoWire Wire;
SPIClass SPI;
EEPROMClass EEPROM;
FSClass LittleFS;
EspClass ESP;
WiFiClass WiFi;
std::string simFsRoot = "fs";
volatile bool emuBleConnected = false;

static std::string dataDir;
static bool realtime = true;
static std::atomic<bool> running{false};
static std::thread fw;
static const auto T0 = std::chrono::steady_clock::now();
static std::atomic<uint64_t> vus{0};           // віртуальний час, мкс
static std::atomic<uint8_t> keys{0};           // біт на кнопку: ↑ ↓ ← → A B
static const uint8_t PINS[6] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
struct KeyEv { uint64_t at; uint8_t idx; bool down; };
static std::vector<KeyEv> sched; static std::mutex schedMu;
static std::atomic<int> battery{76};
static std::atomic<int> contrast{255};
static std::atomic<bool> inverted{false}, sleeping{false}, d2{false};
static std::atomic<bool> irCarrier{false};
static char irLast[16] = "";
static std::atomic<uint32_t> irSentAt{0};
struct EmuRestart {};
struct EmuHome {};                             // «home» посеред вікна з власним циклом (uiConfirm, тест кнопок…)

// Віртуальний режим: прошивка у своєму потоці, але хід завжди лише в когось одного — у неї або в тесту.
// Так вікна з власним циклом теж отримують кнопки. Об'єкти навмисно не знищуються: потік чекає до кінця процесу.
static std::mutex& turnMu = *new std::mutex;
static std::condition_variable& turnCv = *new std::condition_variable;
static bool fwTurn = false, homeReq = false, inLoop = false;
static std::atomic<uint64_t> untilUs{0};
static void giveTurn() {                       // з потоку прошивки: віддати хід і чекати наступного emu_run
  std::unique_lock<std::mutex> l(turnMu);
  fwTurn = false; turnCv.notify_all(); turnCv.wait(l, [] { return fwTurn; });
}

// ── час ──────────────────────────────────────────────────────────────────────
static uint64_t nowUs() {
  if (realtime) return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - T0).count() + 1000000;
  return vus += 3;                              // кожен запит часу — «кроки процесора», цикли не зависають
}
uint32_t simMillis() { return (uint32_t)(nowUs() / 1000); }
uint32_t simMicros() { return (uint32_t)nowUs(); }
// EMU_REC=файл — записувати кадри (раз на ~60 мс віртуального часу), щоб побачити заставку
static void recFrame() {
  static FILE* f = nullptr; static bool tried = false; static uint64_t lastT = 0; static uint32_t lastSeq = 0;
  if (!tried) { tried = true; const char* p = getenv("EMU_REC"); if (p) f = fopen(p, "wb"); }
  if (!f || vus - lastT < 60000 || u8g2.frameSeq() == lastSeq) return;
  lastT = vus; lastSeq = u8g2.frameSeq();
  uint32_t ms = (uint32_t)(vus / 1000); fwrite(&ms, 4, 1, f); fwrite(u8g2.lastFrame(), 1, 1024, f); fflush(f);
}
void simDelay(uint32_t ms) {
  if (!running) throw EmuRestart();             // зупинка емулятора посеред довгої дії
  if (!realtime) recFrame();
  if (realtime) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
  else {
    vus += (uint64_t)ms * 1000;
    // звичайний loop() дороблює кадр сам; сюди потрапляють лише ті, хто з loop() довго не виходить
    if (inLoop && vus > untilUs + 60000) { giveTurn(); if (homeReq) { homeReq = false; throw EmuHome(); } }
  }
}

// ── піни ─────────────────────────────────────────────────────────────────────
static void applySched() {
  if (realtime || sched.empty()) return;
  std::lock_guard<std::mutex> l(schedMu);
  uint64_t t = vus;
  for (auto it = sched.begin(); it != sched.end();) {
    if (it->at <= t) { if (it->down) keys |= 1 << it->idx; else keys &= ~(1 << it->idx); it = sched.erase(it); }
    else ++it;
  }
}
int simDigitalRead(int pin) {
  applySched();
  for (int i = 0; i < 6; i++) if (PINS[i] == pin) return (keys >> i & 1) ? LOW : HIGH;
  return HIGH;
}
void simDigitalWrite(int pin, int v) { if (pin == builtinPin) d2 = v; }
static float emuCellVolts() {                    // напруга акумулятора за рівнем заряду з панелі
  float pct = battery / 100.0f;
  return pct >= 0.8f ? 4.0f + (pct - 0.8f) : pct >= 0.6f ? 3.8f + (pct - 0.6f) : pct >= 0.3f ? 3.6f + (pct - 0.3f) * 0.667f : 3.4f + pct * 0.667f;
}
int simAnalogRead(int pin) {
#if defined(BAT_ADC)
  if (pin == BAT_ADC) return (int)(emuCellVolts() / (3.3f * 2 * 1.067f) * 4095);
#endif
  return 1800 + rand() % 20;
}
static int charge = 0;
static int emuLoad = 0;
float emuBatVolts() { return emuCellVolts(); }
int emuCharge() { return charge; }
int emuLoadMa() { return emuLoad; }
void simRestart() { throw EmuRestart(); }
float temperatureRead() { return 46.5f + (rand() % 20) / 10.0f; }

// ── I2C: розбір команд SH1106 ────────────────────────────────────────────────
void emuWireTx(uint8_t addr, const uint8_t* b, size_t n) {
  if (addr != 0x3C || n < 2) return;
  if (b[0] != 0x00 && b[0] != 0x80) return;     // 0x40 — дані кадру
  for (size_t i = 1; i < n; i++) {
    uint8_t c = b[i];
    if (c == 0x81 && i + 1 < n) contrast = b[++i];
    else if (c == 0xA6) inverted = false;
    else if (c == 0xA7) inverted = true;
    else if (c == 0xAE) sleeping = true;
    else if (c == 0xAF) sleeping = false;
  }
}
bool emuWirePresent(uint8_t a) { return a == 0x3C; }

// ── ІЧ ───────────────────────────────────────────────────────────────────────
void emuIrCarrier(bool on) { irCarrier = on; if (on) irSentAt = simMillis(); }
void emuIrSent(const char* what) { strlcpy(irLast, what, sizeof irLast); irSentAt = simMillis(); }
static std::atomic<int> irPending{0};
bool emuIrPoll(decode_results* r) {
  int k = irPending.exchange(0);
  if (!k) return false;
  *r = decode_results();
  if (k == 1) { r->decode_type = NEC; r->value = 0x20DF10EF; r->address = 0x04; r->command = 0x08; r->bits = 32; r->rawlen = 67; }
  else { r->decode_type = UNKNOWN; r->rawlen = 99; }
  return true;
}

// ── збереження між запусками ─────────────────────────────────────────────────
static std::string path(const char* f) { return dataDir + "/" + f; }
void emuEepromCommit() { std::ofstream o(path("eeprom.bin"), std::ios::binary); o.write((const char*)EEPROM.d, sizeof EEPROM.d); }
static void loadState() {
  std::ifstream e(path("eeprom.bin"), std::ios::binary); if (e) e.read((char*)EEPROM.d, sizeof EEPROM.d);
  std::ifstream p(path("prefs.txt"));
  std::string k, hex;
  while (p >> k >> hex) { std::vector<uint8_t> v; for (size_t i = 0; i + 1 < hex.size(); i += 2) v.push_back(std::stoi(hex.substr(i, 2), nullptr, 16)); Preferences::db()[k] = v; }
}
static void savePrefs() {
  std::ofstream o(path("prefs.txt"));
  for (auto& kv : Preferences::db()) { o << kv.first << ' '; char h[3]; for (uint8_t b : kv.second) { snprintf(h, 3, "%02x", b); o << h; } if (kv.second.empty()) o << "00"; o << '\n'; }
}

// Термінал ПК (tools/voltix.py --emu, сторінка емулятора): рядок виконує потік прошивки між кадрами
#include "../../src/system/pcterm.h"
static std::mutex pcMu; static std::string pcIn, pcOut; static std::atomic<int> pcSt{0};            // 1 — просять, 2 — готово
static void pcPoll() { if (pcSt != 1) return; pcOut = HAS_PSRAM ? pcCommand(pcIn.c_str()).c_str() : "only for Ultra\n"; pcSt = 2; }

// ── потік прошивки ───────────────────────────────────────────────────────────
static void firmware() {
  while (running) {
    try {
      setup();
      while (running) {
        pcPoll(); loop();
        if (NimBLEDevice::srv()) NimBLEDevice::srv()->poll();
        static uint32_t saveT = 0;
        if (simMillis() - saveT > 2000) { saveT = simMillis(); savePrefs(); }
      }
    } catch (EmuRestart&) {
      savePrefs();
      if (running) fprintf(stderr, "[emu] restart\n");
    }
  }
}

void launcherReset(); void toolsReset(); void btReset(); void settingsReset();

extern uint32_t emuSteps; static uint32_t emuSteps_() { return emuSteps; }
void timerStart(uint32_t ms);
void bhEmuReport(const uint8_t* d, int len);
extern "C" {
void emu_mouse(int b, int dx, int dy, int w) { const uint8_t r[4] = {(uint8_t)b, (uint8_t)(int8_t)dx, (uint8_t)(int8_t)dy, (uint8_t)(int8_t)w}; bhEmuReport(r, 4); }      // звіт мишки
int emu_start(const char* dir, int rt) {
  if (running) return 0;
  dataDir = dir; realtime = rt;
  simFsRoot = dataDir + "/fs";
  mkdir(dataDir.c_str(), 0755); mkdir(simFsRoot.c_str(), 0755);
  loadState();
  running = true;
  if (realtime) fw = std::thread(firmware);
  return 1;
}
void emu_stop() { running = false; if (fw.joinable()) fw.join(); savePrefs(); }

// Віртуальний режим: прокрутити прошивку на ms мілісекунд
static void virtualFw() {
  bool started = false;
  { std::unique_lock<std::mutex> l(turnMu); turnCv.wait(l, [] { return fwTurn; }); }
  for (;;) {
    try {
      inLoop = true;
      if (!started) { started = true; setup(); }
      while (vus < untilUs) { pcPoll(); loop(); if (NimBLEDevice::srv()) NimBLEDevice::srv()->poll(); }
    } catch (EmuRestart&) { started = false; }
    catch (EmuHome&) { u8g2.setMaxClipWindow(); u8g2.setDrawColor(1); u8g2.setFontMode(0); continue; }
    inLoop = false; homeReq = false;
    giveTurn();
  }
}
void emu_run(int ms) {
  static bool made = false;
  if (!made) { made = true; std::thread(virtualFw).detach(); }
  std::unique_lock<std::mutex> l(turnMu);
  untilUs = vus + (uint64_t)ms * 1000;
  fwTurn = true; turnCv.notify_all(); turnCv.wait(l, [] { return !fwTurn; });
}
// Натиснути/відпустити кнопку: idx 0..5 = ↑ ↓ ← → A B; delayMs — через скільки (віртуальний режим)
void emu_key(int idx, int down, int delayMs) {
  if (idx < 0 || idx > 5) return;
  if (realtime || delayMs <= 0) { if (down) keys |= 1 << idx; else keys &= ~(1 << idx); return; }
  std::lock_guard<std::mutex> l(schedMu);
  sched.push_back({vus + (uint64_t)delayMs * 1000, (uint8_t)idx, (bool)down});
}
int emu_pc(const char* line, char* out, int n) {
  std::lock_guard<std::mutex> l(pcMu); pcIn = line; pcSt = 1;
  for (int i = 0; i < 3000 && pcSt != 2; i++) { if (realtime) std::this_thread::sleep_for(std::chrono::milliseconds(2)); else emu_run(10); }
  bool ok = pcSt == 2; pcSt = 0; return snprintf(out, n, "%s", ok ? pcOut.c_str() : "(no answer)");
}
uint32_t emu_steps() { return emuSteps_(); }
uint32_t emu_ms() { return (uint32_t)(vus / 1000); }            // віртуальний час: кадр довший за крок, тож кроки самі по собі годинником не є
uint32_t emu_frame(uint8_t* out) { memcpy(out, u8g2.lastFrame(), 1024); return u8g2.frameSeq(); }
void emu_type(const char* s) { kbInputText(s); }              // текст у відкриту клавіатуру
void emu_set(const char* what, int v) {
  if (!strcmp(what, "battery")) battery = v;
  if (!strcmp(what, "buz")) { extern uint8_t buzPin; extern void audioSetPins(uint8_t, uint8_t); buzPin = v; audioSetPins(v, vs.auxPin); }      // буззер на іншому контакті
  else if (!strcmp(what, "enter")) kbInputEnter();
  else if (!strcmp(what, "saver")) vs.ssStyle = v;
  else if (!strcmp(what, "ss")) { extern uint8_t ssTimeoutSec; ssTimeoutSec = v; }      // заставка через v с, 0 — ніколи
  else if (!strcmp(what, "fps")) { extern int emuFrameUs; emuFrameUs = v ? 1000000 / v : 0; }
  else if (!strcmp(what, "cap")) vs.fpsCap = v;                                  // 0 — 30, 1 — 60, 2 — 120 кадрів
  else if (!strcmp(what, "showfps")) vs.showFps = v;
  else if (!strcmp(what, "oops")) uiHogSay("Ouch! I crashed in Files. I am back, sorry!");
  else if (!strcmp(what, "save")) vs.powerSave = v;
  else if (!strcmp(what, "timer")) timerStart(v * 1000);
#if !defined(REAL_AUDIO)
  else if (!strcmp(what, "ear")) { extern bool emuEar; emuEar = v; }      // телефон слухає звук приставки
#endif
  else if (!strcmp(what, "notify")) uiNotify("Danylo: where are you?", ICON_CHAT, 0x8040FF, [] { extern void navGo(GameMode); navGo(MODE_CALCULATOR); });
  else if (!strcmp(what, "pad")) vs.padMode = v;
  else if (!strcmp(what, "charge")) charge = v;
  else if (!strcmp(what, "load")) emuLoad = v;              // навантаження батареї, мА (0 — звичайне)
  else if (!strcmp(what, "ble")) emuBleConnected = v;
  else if (!strcmp(what, "ir")) irPending = v;
  else if (!strcmp(what, "bot")) vs.aiBot = v;                                   // номер ШІ
  else if (!strcmp(what, "neterr")) { extern void emuNetError(int); emuNetError(v); }
  else if (!strcmp(what, "wifi")) { v ? netConnect("Home", "12345678") : netDisconnect(); }
  else if (!strcmp(what, "home")) {
    currentMode = MODE_MENU; keys = 0; homeReq = inLoop;
    { std::lock_guard<std::mutex> l(schedMu); sched.clear(); }
    launcherReset(); toolsReset(); btReset(); settingsReset();
  }
}
int emu_state(char* out, int n) {
  uint32_t c = 0;
#if CFG_USE_NEOPIXEL
  c = strip.shown;
#endif
  return snprintf(out, n,
    "{\"led\":[%u,%u,%u],\"contrast\":%d,\"invert\":%d,\"sleep\":%d,\"tone\":%u,\"d2\":%d,\"mode\":%d,\"name\":\"%s\",\"fps\":%u,\"battery\":%d,\"ble\":%d,\"ir\":%d,\"irLast\":\"%s\",\"t\":%u}",
    (unsigned)(c >> 16 & 255), (unsigned)(c >> 8 & 255), (unsigned)(c & 255), (int)contrast, (int)inverted, (int)sleeping,
    audioCurrentFreq(), (int)d2, (int)currentMode, modeName(currentMode), u8g2.fps(), (int)battery, (int)emuBleConnected,
    (int)(simMillis() - irSentAt < 300), irLast, simMillis());
}
}
