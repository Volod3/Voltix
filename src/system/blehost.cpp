// GameOS — BLE HID host: клавіатура і миша підключаються до приставки (див. blehost.h)
#include "../voltix.h"
#include "blehost.h"
#include <Preferences.h>

// ── Спільне: перетворення звітів HID на кнопки приставки ─────────────────────
// Звіти приходять у задачі Bluetooth, тому складаємо їх у маленьку чергу,
// а розбираємо в loop() — там безпечно чіпати інтерфейс.
struct Rep { uint8_t len, kind; uint8_t d[10]; };
static Rep rq[16]; static volatile uint8_t rqHead = 0, rqTail = 0;
static void pushReport(const uint8_t* d, size_t len, uint8_t kind = 0) {
  uint8_t n = (rqHead + 1) & 15;
  if (n == rqTail) return;                       // черга повна — пропускаємо
  rq[rqHead].len = len > 10 ? 10 : len; rq[rqHead].kind = kind; memcpy(rq[rqHead].d, d, rq[rqHead].len);
  rqHead = n;
}

static BhState state = BH_IDLE;
static char connName[24] = "";
static uint8_t connKind = 0;
static float curX = 64, curY = 32; static uint32_t curT = 0;
static int accX = 0, accY = 0;
static uint8_t prevKeys[6] = {}, prevBtns = 0;

static uint8_t usageToPin(uint8_t u) {
  switch (u) {
    case 0x52: case 0x1A: return BTN_UP;       // ↑, W
    case 0x51: case 0x16: return BTN_DOWN;     // ↓, S
    case 0x50: case 0x04: return BTN_LEFT;     // ←, A
    case 0x4F: case 0x07: return BTN_RIGHT;    // →, D
    case 0x28: case 0x2C: case 0x1D: case 0x58: return BTN_A;   // Enter, Space, Z, Enter (цифр.)
    case 0x29: case 0x2A: case 0x1B: return BTN_B;              // Esc, Backspace, X
  }
  return 0xFF;
}
static char usageToChar(uint8_t u, bool shift) {
  if (u >= 0x04 && u <= 0x1D) return (shift ? 'A' : 'a') + (u - 0x04);
  if (u >= 0x1E && u <= 0x26) return shift ? "!@#$%^&*("[u - 0x1E] : '1' + (u - 0x1E);
  if (u == 0x27) return shift ? ')' : '0';
  if (u == 0x2C) return ' ';
  static const char N[] = "-=[]\\#;'`,./", S[] = "_+{}|~:\"~<>?";
  if (u >= 0x2D && u <= 0x38) return shift ? S[u - 0x2D] : N[u - 0x2D];
  return 0;
}

static void handleKeyboard(const uint8_t* d) {           // d: mod, 0, k1..k6
  bool shift = d[0] & 0x22;
  const uint8_t* k = d + 2;
  for (int i = 0; i < 6; i++) {
    uint8_t u = k[i]; if (!u) continue;
    bool was = false; for (int j = 0; j < 6; j++) if (prevKeys[j] == u) was = true;
    if (was) continue;
    // нова клавіша
    if (kbIsActive()) {
      if (u == 0x2A) kbInputBackspace();
      else if (u == 0x28 || u == 0x58) kbInputEnter();
      else if (char c = usageToChar(u, shift)) kbInputChar(c);
      else { uint8_t p = usageToPin(u); if (p != 0xFF) keyRemote(p, true); }
    } else { uint8_t p = usageToPin(u); if (p != 0xFF) keyRemote(p, true); }
  }
  for (int j = 0; j < 6; j++) {                           // відпущені
    uint8_t u = prevKeys[j]; if (!u) continue;
    bool still = false; for (int i = 0; i < 6; i++) if (k[i] == u) still = true;
    if (!still) { uint8_t p = usageToPin(u); if (p != 0xFF) keyRemote(p, false); }
  }
  memcpy(prevKeys, k, 6);
  sysWake();
}

static void handleMouse(uint8_t btns, int dx, int dy, int wheel) {
  if ((btns & 1) != (prevBtns & 1)) keyRemote(BTN_A, btns & 1);
  if ((btns & 2) != (prevBtns & 2)) keyRemote(BTN_B, btns & 2);
  prevBtns = btns;
  if (wheel) keyRemote(wheel > 0 ? BTN_UP : BTN_DOWN, true, 60);
  curX = constrain(curX + dx * 0.35f, 0.0f, 127.0f);
  curY = constrain(curY + dy * 0.35f, 0.0f, 63.0f);
  // рух миші «накопичується» у стрілки — як трекбол
  accX += dx; accY += dy;
  const int STEP = 40;
  if (accX > STEP) { keyRemote(BTN_RIGHT, true, 50); accX = 0; } else if (accX < -STEP) { keyRemote(BTN_LEFT, true, 50); accX = 0; }
  if (accY > STEP) { keyRemote(BTN_DOWN, true, 50); accY = 0; } else if (accY < -STEP) { keyRemote(BTN_UP, true, 50); accY = 0; }
  if (dx || dy || btns || wheel) { curT = millis(); sysWake(); }
}

void bhLoop() {
  while (rqTail != rqHead) {
    Rep& r = rq[rqTail];
    // клавіатура: 8 байт (або 9 з ID звіту); миша: 3..7 байт
    uint8_t kind = r.kind ? r.kind : connKind;
    if (kind == 1 || (kind == 0 && r.len >= 8)) {
      if (r.len >= 9) handleKeyboard(r.d + 1); else if (r.len == 8) handleKeyboard(r.d);
    } else if (r.len >= 3) {
      int8_t wheel = r.len >= 4 ? (int8_t)r.d[3] : 0;
      handleMouse(r.d[0], (int8_t)r.d[1], (int8_t)r.d[2], wheel);
    }
    rqTail = (rqTail + 1) & 15;
  }
}

// Курсор 5×7 — маленький, ховається через 2 с без руху
void bhDrawCursor() {
  if (!curT || millis() - curT > 2000) return;
  static const uint8_t C[7] = {0x01, 0x03, 0x07, 0x0f, 0x1f, 0x06, 0x0c};
  int x = (int)curX, y = (int)curY;
  for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) {
    int px = x + c, py = y + r; if (px > 127 || py > 63) continue;
    bool in = C[r] >> c & 1, edge = !in && ((c > 0 && C[r] >> (c - 1) & 1) || (r > 0 && C[r - 1] >> c & 1));
    if (in) { u8g2.setDrawColor(2); u8g2.drawPixel(px, py); }
    else if (edge) { u8g2.setDrawColor(0); u8g2.drawPixel(px, py); }
  }
  u8g2.setDrawColor(1);
}

BhState bhState() { return state; }
// USB-клавіатура / миша (Ultra) — ті самі обробники; kind: 1 — клавіатура, 2 — миша
void hidInjectReport(const uint8_t* d, size_t len, uint8_t kind) { pushReport(d, len, kind); }
const char* bhConnectedName() { return connName; }
uint8_t bhConnectedKind() { return connKind; }

#if !defined(GAMEOS_EMU)
// ═══════════════════════ Справжній Bluetooth (NimBLE) ═══════════════════════
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <esp_wifi.h>

static const NimBLEUUID HID_SVC((uint16_t)0x1812), REPORT_CHR((uint16_t)0x2A4D);
static BhDevice devs[10]; static NimBLEAddress addrs[10]; static int nDevs = 0;
static NimBLEClient* client = nullptr;

bool bleStackUp() { return NimBLEDevice::getInitialized(); }
// Wi-Fi + Bluetooth ділять одне радіо: з WIFI_PS_NONE коекзистенція ламається (зависання, перезавантаження).
void bleCoexSync() {
  if (WiFi.getMode() == WIFI_OFF) return;
  esp_wifi_set_ps(NimBLEDevice::getInitialized() ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
}
// NimBLEDevice::deinit(true) звільняє клієнта — вказівник у нас більше не дійсний (раніше → краш)
void bhOnBleDeinit() { client = nullptr; state = BH_IDLE; nDevs = 0; for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) keyRemote(p, false); }

static uint8_t kindOf(uint16_t app) { return app == 0x3C1 ? 1 : app == 0x3C2 ? 2 : 0; }

class HostScanCb : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice* d) override {
    bool hid = d->isAdvertisingService(HID_SVC) || (d->getAppearance() >= 0x3C0 && d->getAppearance() <= 0x3C4);
    if (!hid || nDevs >= 10) return;
    for (int i = 0; i < nDevs; i++) if (addrs[i] == d->getAddress()) return;
    std::string n = d->getName();
    strlcpy(devs[nDevs].name, n.empty() ? d->getAddress().toString().c_str() : n.c_str(), sizeof devs[0].name);
    devs[nDevs].rssi = d->getRSSI(); devs[nDevs].kind = kindOf(d->getAppearance());
    addrs[nDevs] = d->getAddress(); nDevs++;
  }
};
static HostScanCb scanCb;

class HostClientCb : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient*) override {
    state = BH_IDLE;
    for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) keyRemote(p, false);
  }
  uint32_t onPassKeyRequest() override { return 0; }
  bool onConfirmPIN(uint32_t) override { return true; }
};
static HostClientCb clientCb;

static void ensureInit() {
  if (!NimBLEDevice::getInitialized()) NimBLEDevice::init("GameOS");
  NimBLEDevice::setSecurityAuth(true, false, true);              // бонд, без PIN, Secure Connections
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  bleCoexSync();
}

static void scanDoneCb(NimBLEScanResults) { if (state == BH_SCANNING) state = BH_IDLE; }
void bhScanStart() {
  if (ESP.getMaxAllocHeap() < 24000 && !NimBLEDevice::getInitialized()) { state = BH_FAILED; return; }   // мало пам'яті — не ризикуємо
  ensureInit();
  nDevs = 0; state = BH_SCANNING;
  NimBLEScan* s = NimBLEDevice::getScan();
  s->stop();
  s->setAdvertisedDeviceCallbacks(&scanCb, true);
  s->setActiveScan(true); s->setInterval(100); s->setWindow(99); s->setMaxResults(0);
  s->start(12, scanDoneCb, false);
}
int bhCount() { return nDevs; }
const BhDevice* bhDevice(int i) { return i >= 0 && i < nDevs ? &devs[i] : nullptr; }

static void onReport(NimBLERemoteCharacteristic*, uint8_t* d, size_t len, bool) { pushReport(d, len); }

static bool connectAddr(const NimBLEAddress& a, const char* name, uint8_t kind) {
  ensureInit();
  NimBLEDevice::getScan()->stop();
  state = BH_CONNECTING;
  if (!client) { client = NimBLEDevice::createClient(); client->setClientCallbacks(&clientCb, false); client->setConnectTimeout(8); }
  if (!client->connect(a)) { state = BH_FAILED; return false; }
  client->secureConnection();                    // клавіатури шлють звіти лише по шифрованому каналу
  NimBLERemoteService* svc = client->getService(HID_SVC);
  if (!svc) { client->disconnect(); state = BH_FAILED; return false; }
  int subs = 0;
  for (auto* c : *svc->getCharacteristics(true))
    if (c->getUUID() == REPORT_CHR && c->canNotify() && c->subscribe(true, onReport)) subs++;
  if (!subs) { client->disconnect(); state = BH_FAILED; return false; }
  strlcpy(connName, name, sizeof connName); connKind = kind;
  memset(prevKeys, 0, 6); prevBtns = 0;
  state = BH_CONNECTED;
  Preferences p; p.begin("bhost", false); p.putString("addr", a.toString().c_str()); p.putUChar("type", a.getType());
  p.putString("name", connName); p.putUChar("kind", kind); p.end();
  return true;
}

bool bhConnect(int i) { if (i < 0 || i >= nDevs) return false; return connectAddr(addrs[i], devs[i].name, devs[i].kind); }
bool bhReconnectLast() {
  Preferences p; p.begin("bhost", true);
  String a = p.getString("addr", ""), n = p.getString("name", "device"); uint8_t t = p.getUChar("type", 0), k = p.getUChar("kind", 0);
  p.end();
  if (!a.length()) return false;
  return connectAddr(NimBLEAddress(std::string(a.c_str()), t), n.c_str(), k);
}
void bhDisconnect() { if (client && client->isConnected()) client->disconnect(); state = BH_IDLE; }

#else
// ═══════════════════════ Емулятор: уявна клавіатура ═════════════════════════
static BhDevice devs[2] = {{"K380 Keyboard", -55, 1}, {"MX Anywhere", -70, 2}};
static uint32_t scanT = 0;
void bhScanStart() { state = BH_SCANNING; scanT = millis(); }
int bhCount() { if (state == BH_SCANNING && millis() - scanT > 1500) state = BH_IDLE; return millis() - scanT > 600 ? 2 : 0; }
const BhDevice* bhDevice(int i) { return i >= 0 && i < 2 ? &devs[i] : nullptr; }
bool bhConnect(int i) { if (i < 0 || i > 1) return false; strlcpy(connName, devs[i].name, sizeof connName); connKind = devs[i].kind; state = BH_CONNECTED; return true; }
bool bhReconnectLast() { return bhConnect(0); }
void bhDisconnect() { state = BH_IDLE; }
void bhEmuReport(const uint8_t* d, int len) { pushReport(d, len); }
bool bleStackUp() { return false; }
void bleCoexSync() {}
void bhOnBleDeinit() {}
#endif
