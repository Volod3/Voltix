// GameOS — BLE HID host: клавіатура і миша підключаються до приставки (див. blehost.h)
#include "../voltix.h"
#include "blehost.h"
#include <Preferences.h>
#include "hidparse.h"

// ── Спільне: перетворення звітів HID на кнопки приставки ─────────────────────
// Звіти приходять у задачі Bluetooth, тому складаємо їх у маленьку чергу,
// а розбираємо в loop() — там безпечно чіпати інтерфейс.
struct Rep { uint8_t len, kind, id; uint8_t d[20]; };
static Rep rq[32]; static volatile uint8_t rqHead = 0, rqTail = 0;
static void pushReport(const uint8_t* d, size_t len, uint8_t kind = 0, uint8_t id = 0) {
  uint8_t n = (rqHead + 1) & 31;
  if (n == rqTail) return;                       // черга повна — пропускаємо
  Rep& r = rq[rqHead]; r.len = len > sizeof r.d ? sizeof r.d : len; r.kind = kind; r.id = id; memcpy(r.d, d, r.len);
  rqHead = n;
}
static HidMap hmap, umap[2]; static bool hmapOk = false, umapOk[2] = {};          // як читати звіти підключеного пристрою

static volatile BhState state = BH_IDLE;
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
      else if (d[0] & 0x11) { if (u == 6 || u == 0x1B || u == 0x19) kbCtrl(u == 6 ? 'c' : u == 0x1B ? 'x' : 'v'); }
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

static void hostWatch();
void bhLoop() {
  hostWatch();
  while (rqTail != rqHead) {
    const Rep r = rq[rqTail];
    rqTail = (rqTail + 1) & 31;
    if (!r.kind && hmapOk) {                              // пристрій сам описав свої звіти
      uint8_t b = prevBtns, k[8]; int dx, dy, w;
      if (hidMouse(hmap, r.id, r.d, r.len, b, dx, dy, w)) handleMouse(b, dx, dy, w);
      if (hidKeys(hmap, r.id, r.d, r.len, k)) handleKeyboard(k);
      continue;
    }
    if (r.kind & 0x10) {                                  // USB-пристрій з власним описом
      const int n = r.kind & 1; if (!umapOk[n]) continue; const HidMap& m = umap[n]; const int o = m.hasIds ? 1 : 0; if (r.len <= o) continue; const uint8_t id = o ? r.d[0] : 0;
      uint8_t b = prevBtns, k[8]; int dx, dy, w; if (hidMouse(m, id, r.d + o, r.len - o, b, dx, dy, w)) handleMouse(b, dx, dy, w); if (hidKeys(m, id, r.d + o, r.len - o, k)) handleKeyboard(k);
      continue;
    }
    uint8_t kind = r.kind ? r.kind : connKind;            // без опису — звичайні формати: клавіатура 8 (9) байтів, миша 3..7
    if (kind == 1 || (kind == 0 && r.len >= 8)) {
      if (r.len >= 9) handleKeyboard(r.d + 1); else if (r.len == 8) handleKeyboard(r.d);
    } else if (r.len >= 3) handleMouse(r.d[0], (int8_t)r.d[1], (int8_t)r.d[2], r.len >= 4 ? (int8_t)r.d[3] : 0);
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
void hidInjectMap(int n, const uint8_t* d, size_t len) { n &= 1; umapOk[n] = false; hidParseMap(d, len, umap[n]); umapOk[n] = umap[n].x.ok || umap[n].keys.ok || umap[n].bmp.ok; }
static const char* volatile failWhy = ""; const char* bhWhy() { return failWhy; }
const char* bhConnectedName() { return connName; }
uint8_t bhConnectedKind() { return connKind; }

#if !defined(GAMEOS_EMU)
// ═══════════════════════ Справжній Bluetooth (NimBLE) ═══════════════════════
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_coexist.h>

static const NimBLEUUID HID_SVC((uint16_t)0x1812), REPORT_CHR((uint16_t)0x2A4D), MAP_CHR((uint16_t)0x2A4B), REF_DSC((uint16_t)0x2908);
static const int MAXD = 14; static BhDevice devs[MAXD]; static NimBLEAddress addrs[MAXD]; static volatile int nDevs = 0; static volatile uint16_t nOther = 0;
static NimBLEClient* client = nullptr;
static volatile bool stackWanted = false, connBusy = false, connAbort = false;
static struct { uint16_t h; uint8_t id; } rids[10]; static int nRids = 0;

bool bleStackUp() { return stackWanted || NimBLEDevice::getInitialized(); }
// Wi-Fi і Bluetooth ділять одне радіо: з WIFI_PS_NONE система одразу перезавантажується, тому режим
// змінюємо ДО запуску стека, а не після.
void bleCoexSync() { WiFi.setSleep(bleStackUp() ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE); }
void bleInit() {
  if (NimBLEDevice::getInitialized()) { stackWanted = true; esp_coex_preference_set(ESP_COEX_PREFER_BALANCE); return; }
  stackWanted = true; bleCoexSync(); esp_coex_preference_set(ESP_COEX_PREFER_BALANCE);
  NimBLEDevice::init(VOLTIX_NAME);
  NimBLEDevice::setSecurityAuth(true, false, true);              // бонд, без PIN, Secure Connections
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setPower(ESP_PWR_LVL_P3);                        // P9 на батареї давав просідання напруги і перезавантаження
}
static void releaseKeys() { for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) keyRemote(p, false); }
void bleShutdown() {
  if (!NimBLEDevice::getInitialized()) { stackWanted = false; return; }
  bhScanStop(); bhDisconnect();
  for (int i = 0; connBusy && i < 100; i++) vTaskDelay(pdMS_TO_TICKS(20));     // фонове з'єднання має завершитись першим
  // Гасимо повністю: поки стек у пам'яті, Wi-Fi мусить дрімати між маяками роутера, і завантаження йдуть у півтора раза повільніше
  if (client) { NimBLEDevice::deleteClient(client); client = nullptr; }      // самі: бібліотека чистить список, по якому саме йде
  NimBLEDevice::deinit(true); stackWanted = false; esp_coex_preference_set(ESP_COEX_PREFER_WIFI); bleCoexSync();
  state = BH_IDLE; nDevs = 0; releaseKeys();
}

static uint8_t kindOf(uint16_t app) { return app == 0x3C1 ? 1 : app == 0x3C2 ? 2 : 0; }

static NimBLEAddress lastAddr; static bool lastOk = false, lastLoaded = false; static char lastName[24] = ""; static uint8_t lastKind = 0;
static volatile bool lastSeen = false; static bool watching = false;
static void loadLast() {
  if (lastLoaded) return;
  lastLoaded = true; Preferences p; p.begin("bhost", true);
  String a = p.getString("addr", ""); strlcpy(lastName, p.getString("name", "device").c_str(), sizeof lastName);
  uint8_t t = p.getUChar("type", 0); lastKind = p.getUChar("kind", 0); p.end();
  if (a.length()) { lastAddr = NimBLEAddress(std::string(a.c_str()), t); lastOk = true; }
}
bool bhHasLast(char* name, size_t cap) { loadLast(); if (lastOk && name) strlcpy(name, lastName, cap); return lastOk; }

class HostScanCb : public NimBLEAdvertisedDeviceCallbacks {
  NimBLEAddress lastOtherA; bool lastOther = false;
  void onResult(NimBLEAdvertisedDevice* d) override {
    if (lastOk && d->getAddress() == lastAddr) lastSeen = true;  // знайомий пристрій прокинувся
    bool hid = d->isAdvertisingService(HID_SVC) || (d->getAppearance() >= 0x3C0 && d->getAppearance() <= 0x3C4);
    if (!hid && !d->haveName()) { if (!lastOther || !(d->getAddress() == lastOtherA)) { nOther = nOther + 1; lastOtherA = d->getAddress(); lastOther = true; } return; }      // без імені — телефони й датчики: лише рахуємо
    int n = nDevs;
    for (int i = 0; i < n; i++) if (addrs[i] == d->getAddress()) {
      devs[i].rssi = d->getRSSI(); if (hid && devs[i].kind == 9) devs[i].kind = kindOf(d->getAppearance()); if (d->haveName()) strlcpy(devs[i].name, d->getName().c_str(), sizeof devs[0].name);
      return;
    }
    if (n >= MAXD) { if (!hid) return; n = -1; for (int i = 0; i < MAXD; i++) if (devs[i].kind == 9) n = i; if (n < 0) return; }      // місця немає — миша важливіша за чужі навушники
    strlcpy(devs[n].name, d->haveName() ? d->getName().c_str() : d->getAddress().toString().c_str(), sizeof devs[0].name);
    devs[n].rssi = d->getRSSI(); devs[n].kind = hid ? kindOf(d->getAppearance()) : 9;
    addrs[n] = d->getAddress(); if (n >= nDevs) nDevs = n + 1;
  }
};
static HostScanCb scanCb;

class HostClientCb : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient*) override { if (state == BH_CONNECTED) state = BH_IDLE; releaseKeys(); }
  uint32_t onPassKeyRequest() override { return 0; }
  bool onConfirmPIN(uint32_t) override { return true; }
};
static HostClientCb clientCb;

static void scanDoneCb(NimBLEScanResults) { if (state == BH_SCANNING) state = BH_IDLE; }
void bhScanStart() {
  if (!NimBLEDevice::getInitialized() || connBusy) return;
  nDevs = 0; nOther = 0; state = BH_SCANNING; watching = false;
  NimBLEScan* s = NimBLEDevice::getScan();
  s->stop();
  s->setAdvertisedDeviceCallbacks(&scanCb, true);
  s->setActiveScan(true); s->setInterval(100); s->setWindow(80); s->setMaxResults(0);
  s->start(25, scanDoneCb, false);
}
void bhScanStop() { watching = false; if (NimBLEDevice::getInitialized()) NimBLEDevice::getScan()->stop(); if (state == BH_SCANNING) state = BH_IDLE; }
int bhCount() { return nDevs; }
int bhOthers() { return nOther; }
static int ordered(int i) { const int n = nDevs; for (int pass = 0; pass < 2; pass++) for (int k = 0; k < n; k++) if ((devs[k].kind == 9) == (pass == 1) && !i--) return k; return -1; }      // миші й клавіатури — першими
const BhDevice* bhDevice(int i) { i = i < 0 ? -1 : ordered(i); return i >= 0 ? &devs[i] : nullptr; }

static void onReport(NimBLERemoteCharacteristic* c, uint8_t* d, size_t len, bool) {
  uint8_t id = 0; uint16_t h = c->getHandle(); for (int i = 0; i < nRids; i++) if (rids[i].h == h) id = rids[i].id;
  pushReport(d, len, 0, id);
}

// З'єднання триває секунди (пошук, шифрування, читання служб), тому живе у своїй задачі: екран не завмирає
static NimBLEAddress cAddr; static char cName[24]; static uint8_t cKind; static bool cQuiet;
static bool doConnect() {
  if (!client) { client = NimBLEDevice::createClient(); if (!client) return false; client->setClientCallbacks(&clientCb, false); }
  client->setConnectTimeout(cQuiet ? 4 : 8);
  failWhy = "No answer: wake it up"; if (!client->connect(cAddr)) return false;
  if (connAbort) return false; failWhy = "It refused to pair";
  client->secureConnection();                                   // клавіатури шлють звіти лише по шифрованому каналу
  if (connAbort || !client->isConnected()) return false;
  failWhy = "Not a mouse or keyboard"; NimBLERemoteService* svc = client->getService(HID_SVC); if (!svc) return false;
  std::vector<NimBLERemoteCharacteristic*>* cs = svc->getCharacteristics(true); if (!cs) return false;
  hmapOk = false; nRids = 0; int subs = 0;
  for (auto* c : *cs) if (c->getUUID() == MAP_CHR) { NimBLEAttValue v = c->readValue(); if (v.length() > 8) { hidParseMap(v.data(), v.length(), hmap); hmapOk = hmap.x.ok || hmap.keys.ok || hmap.bmp.ok; } }
  for (auto* c : *cs) {
    if (connAbort) return false;
    if (c->getUUID() != REPORT_CHR || !c->canNotify()) continue;
    if (NimBLERemoteDescriptor* r = c->getDescriptor(REF_DSC)) { NimBLEAttValue v = r->readValue(); if (v.length() >= 1 && nRids < 10) { rids[nRids].h = c->getHandle(); rids[nRids].id = v.data()[0]; nRids++; } }
    if (c->subscribe(true, onReport)) subs++;
  }
  failWhy = "Unknown device format"; if (!subs) return false;
  if (cKind == 9) cKind = 0; if (hmapOk && !cKind) cKind = hmap.x.ok ? 2 : 1;
  strlcpy(connName, cName, sizeof connName); connKind = cKind;
  memset(prevKeys, 0, 6); prevBtns = 0;
  lastAddr = cAddr; strlcpy(lastName, cName, sizeof lastName); lastKind = cKind; lastOk = true;
  Preferences p; p.begin("bhost", false); p.putString("addr", cAddr.toString().c_str()); p.putUChar("type", cAddr.getType());
  p.putString("name", connName); p.putUChar("kind", cKind); p.end();
  return true;
}
uint32_t bhConnStackLeft = 0;                                    // видно в «usb.py mem»
static void connTask(void*) {
  NimBLEDevice::getScan()->stop();
  bool ok = doConnect();
  if (!ok && client && client->isConnected()) client->disconnect();
  state = ok ? BH_CONNECTED : cQuiet || connAbort ? BH_IDLE : BH_FAILED;
  bhConnStackLeft = uxTaskGetStackHighWaterMark(nullptr);
  connBusy = false;
  vTaskDelete(nullptr);
}
static bool startConnect(const NimBLEAddress& a, const char* name, uint8_t kind, bool quiet) {
  if (connBusy || state == BH_CONNECTED || !NimBLEDevice::getInitialized()) return false;
  cAddr = a; strlcpy(cName, name, sizeof cName); cKind = kind; cQuiet = quiet;
  connBusy = true; connAbort = false; watching = false; state = BH_CONNECTING;
  if (xTaskCreatePinnedToCore(connTask, "bhconn", 8192, nullptr, 2, nullptr, 0) != pdPASS) { connBusy = false; state = BH_FAILED; return false; }
  return true;
}
bool bhConnect(int i) { i = i < 0 ? -1 : ordered(i); return i >= 0 && startConnect(addrs[i], devs[i].name, devs[i].kind, false); }
bool bhReconnectLast() { loadLast(); return lastOk && startConnect(lastAddr, lastName, lastKind, false); }
void bhDisconnect() {
  if (connBusy) { connAbort = true; ble_gap_conn_cancel(); }
  if (client && client->isConnected()) client->disconnect();
  if (state == BH_CONNECTED) state = BH_IDLE;
}

// Знайома клавіатура або миша під'єднується сама, щойно прокинеться: слухаємо ефір 5% часу
extern bool btEnabled();
static void hostWatch() {
  static uint32_t t = 0; if (millis() - t < 1000) return; t = millis();
  if (!btEnabled() || !NimBLEDevice::getInitialized() || connBusy || state != BH_IDLE) return;
  loadLast(); if (!lastOk) return;
  if (lastSeen) { lastSeen = false; startConnect(lastAddr, lastName, lastKind, true); return; }
  NimBLEScan* s = NimBLEDevice::getScan();
  if (s->isScanning()) return;
  watching = true;
  s->setAdvertisedDeviceCallbacks(&scanCb, true);
  s->setActiveScan(false); s->setInterval(600); s->setWindow(30); s->setMaxResults(0);
  s->start(0, nullptr, false);
}

#else
// ═══════════════════════ Емулятор: уявна клавіатура ═════════════════════════
#include <NimBLEDevice.h>
static BhDevice devs[3] = {{"K380 Keyboard", -55, 1}, {"MX Anywhere", -70, 2}, {"Galaxy Buds2", -62, 9}};
static uint32_t scanT = 0;
void bhScanStart() { state = BH_SCANNING; scanT = millis(); }
int bhCount() { if (state == BH_SCANNING && millis() - scanT > 1500) state = BH_IDLE; return getenv("EMU_NOBLE") ? 0 : millis() - scanT > 600 ? 3 : 0; }
int bhOthers() { return min<int>(6, (millis() - scanT) / 400); }
const BhDevice* bhDevice(int i) { return i >= 0 && i < 3 ? &devs[i] : nullptr; }
static uint32_t connT = 0;
bool bhConnect(int i) { if (i < 0 || i > 2) return false; strlcpy(connName, devs[i].name, sizeof connName); connKind = devs[i].kind; state = BH_CONNECTING; connT = millis(); return true; }
static void hostWatch() { if (state == BH_CONNECTING && millis() - connT > 1500) { failWhy = "Not a mouse or keyboard"; state = connKind == 9 ? BH_FAILED : BH_CONNECTED; } }
bool bhHasLast(char* n, size_t cap) { if (n) strlcpy(n, devs[0].name, cap); return false; }
void bhScanStop() { if (state == BH_SCANNING) state = BH_IDLE; }
void bleInit() {}
void bleShutdown() { NimBLEDevice::deinit(true); state = BH_IDLE; }
bool bhReconnectLast() { return bhConnect(0); }
void bhDisconnect() { state = BH_IDLE; }
void bhEmuReport(const uint8_t* d, int len) { pushReport(d, len); }
bool bleStackUp() { return false; }
void bleCoexSync() {}
#endif
