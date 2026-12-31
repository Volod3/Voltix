// GameOS — Bluetooth (BLE HID): миша, медіапульт, клавіатура, сканер
// ──────────────────────────────────────────────────────────────────────────────
// Приставка стає Bluetooth-пристроєм «GameOS» (миша + клавіатура + медіаклавіші).
// Підключення: на ПК / телефоні — Bluetooth → Додати пристрій → GameOS.
// Air Mouse: стрілки — курсор (з прискоренням), A — лівий клік (утримати — тягнути),
//            B — правий клік, A+B — вихід. Є MPU6050 на I2C — курсор за нахилом.
// Примітка: ESP32 вміє і класичний Bluetooth (навушники), ESP32-S3 — лише BLE.
#include "../voltix.h"
#include <mutex>
#include "../system/pointer.h"
#include "../system/blehost.h"
#include "../system/net.h"
#include "../system/usbdev.h"
#include "../system/expmod.h"
#include "../system/clip.h"
#include "wifi_art.h"
#include "bt_art.h"
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <Wire.h>

#define BT_NAME VOLTIX_NAME

// ── HID: звіт 1 — клавіатура, 2 — медіа, 3 — миша ───────────────────────────
static const uint8_t REPORT_MAP[] = {
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,             // клавіатура
  0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
  0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
  0xC0,
  0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x02,             // медіа (біти)
  0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,
  0x09, 0xB5, 0x09, 0xB6, 0x09, 0xCD, 0x09, 0xE2, 0x09, 0xE9, 0x09, 0xEA, 0x09, 0xB7, 0x09, 0x30,
  0x81, 0x02, 0xC0,
  0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x01, 0xA1, 0x00,   // миша
  0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x05, 0x81, 0x03,
  0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
  0xC0, 0xC0,
};
enum : uint8_t { MEDIA_NEXT = 1, MEDIA_PREV = 2, MEDIA_PLAY = 4, MEDIA_MUTE = 8, MEDIA_VOLUP = 16, MEDIA_VOLDN = 32, MEDIA_STOP = 64, MEDIA_POWER = 128 };

// Увімкнення триває пів секунди (запуск радіо), тому йде у фоновій задачі; BT_STARTING — показуємо анімацію
enum BtPower : uint8_t { BT_OFF, BT_STARTING, BT_ON };
static volatile BtPower power = BT_OFF;
#define started (power == BT_ON)
static volatile bool connected = false;
static char peer[20] = "";
static NimBLEServer* srv = nullptr;
static NimBLEHIDDevice* hid = nullptr;
static NimBLECharacteristic *inKb = nullptr, *inMedia = nullptr, *inMouse = nullptr;

static bool btWanted();
class SrvCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, ble_gap_conn_desc* d) override {
    connected = true;
    snprintf(peer, sizeof peer, "%s", NimBLEAddress(d->peer_id_addr).toString().c_str());
  }
  void onDisconnect(NimBLEServer*) override { connected = false; if (btWanted()) NimBLEDevice::startAdvertising(); }
};

static SrvCb srvCb;                      // один на весь час (раніше new на кожне вмикання — витік пам'яті)
static void hidBuild() {                                    // служби створюються один раз на запуск стека
  srv = NimBLEDevice::createServer();
  srv->setCallbacks(&srvCb, false);         // без false бібліотека при вимкненні видаляла цей об'єкт, хоч він не з купи, — і приставка перезавантажувалась
  hid = new NimBLEHIDDevice(srv);
  inKb = hid->inputReport(1); inMedia = hid->inputReport(2); inMouse = hid->inputReport(3);
  hid->manufacturer()->setValue("GameOS");
  hid->pnp(0x02, 0xe502, 0xa111, 0x0210);
  hid->hidInfo(0x00, 0x01);
  hid->reportMap((uint8_t*)REPORT_MAP, sizeof REPORT_MAP);
  hid->startServices();
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setAppearance(0x03C0);                                // HID generic
  adv->addServiceUUID(hid->hidService()->getUUID());
  adv->setScanResponse(true);
}
static void powerUp() {
  bleInit();
  if (!srv) hidBuild();
  hid->setBatteryLevel(getBatteryPercent());
  NimBLEDevice::getAdvertising()->start();
  power = BT_ON;
}
static void powerDown() {
  connected = false;                       // спершу екран перестає слати звіти, потім прибираємо з'єднання
  inKb = inMedia = inMouse = nullptr;
  bhScanStop();
  delete hid; hid = nullptr;               // обгортка (служби належать серверу й звільняються разом зі стеком)
  bleShutdown();
  srv = nullptr;
  power = BT_OFF;
}
// Увімкнення й вимкнення йдуть по черзі в одній фоновій задачі: екран не завмирає, а швидкі
// перемикання не накладаються. wantOn — чого хоче користувач, power — що є насправді.
static volatile bool wantOn = false;
#if defined(GAMEOS_EMU)
static void applyPower() { if (wantOn && power == BT_OFF) powerUp(); else if (!wantOn && power == BT_ON) powerDown(); }
#else
static volatile bool workerOn = false;
static portMUX_TYPE workerMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t btWorkerStackLeft = 0;            // видно в «usb.py mem»
static void powerRun() {
  for (;;) {
    portENTER_CRITICAL(&workerMux);
    bool done = wantOn == (power == BT_ON); if (done) workerOn = false;
    portEXIT_CRITICAL(&workerMux);
    if (done) return;
    if (wantOn) { power = BT_STARTING; powerUp(); } else powerDown();
  }
}
static void powerWorker(void*) { powerRun(); btWorkerStackLeft = uxTaskGetStackHighWaterMark(nullptr); vTaskDelete(nullptr); }
static void applyPower() {
  portENTER_CRITICAL(&workerMux);
  bool start = !workerOn && wantOn != (power == BT_ON); if (start) workerOn = true;
  portEXIT_CRITICAL(&workerMux);
  if (!start) return;
  if (wantOn) power = BT_STARTING;
  // на задачу не вистачило пам'яті — робимо тут: екран постоїть пів секунди, зате вимкнути Bluetooth можна завжди
  if (xTaskCreatePinnedToCore(powerWorker, "btpower", 4608, nullptr, 2, nullptr, 0) != pdPASS) powerRun();
}
#endif
// Лайт-приставці Bluetooth і Wi-Fi разом бувають завеликі. Замість «Low memory» вона сама відпускає Wi-Fi, а коли Bluetooth вимкнуть — вмикає його назад
static bool wifiParked = false;
static bool roomForBt() {
#if defined(GAMEOS_EMU)
  return true;
#else
  if (bleStackUp() || ESP.getMaxAllocHeap() >= 45000) return true;
  if (netRadioOn()) { netSetRadio(false); for (int i = 0; i < 100 && ESP.getMaxAllocHeap() < 45000; i++) delay(20); if (ESP.getMaxAllocHeap() >= 45000) { wifiParked = true; uiToast("Wi-Fi off for Bluetooth", ICON_BT, 2600); return true; } netSetRadio(true); }
  if (uiConfirm("Restart?", "Bluetooth will be on", "right after it")) { vs.btOnBoot = true; settingsSave(); settingsFlush(); delay(60); ESP.restart(); }      // пам'ять у клаптиках: після перезапуску місця вистачить
  return false;
#endif
}
static void hidStart() {
  if (wantOn || !roomForBt()) return;
  wantOn = true; applyPower();
}
static void hidStop() { if (wantOn) { wantOn = false; applyPower(); } }

bool btEnabled() { return wantOn; }
static bool btWanted() { return wantOn; }
bool btConnected() { return started && connected; }
static void rememberPower(bool on) { if (vs.btOnBoot != on) { vs.btOnBoot = on; settingsSave(); } }   // після перезапуску — як було
void btSetEnabled(bool on) { if (on) hidStart(); else hidStop(); }
void btUserSet(bool on) { btSetEnabled(on); rememberPower(on); }

static bool linked() { return usbPcActive() ? usbPcReady() : connected; }     // хто слухає пульт: ПК по кабелю чи телефон по Bluetooth
static void sendMouse(uint8_t btns, int dx, int dy, int wheel = 0) {
  if (usbPcActive()) { usbPcMouse(btns, dx, dy, wheel); return; }
  if (!connected || !inMouse) return;
  uint8_t r[4] = {btns, (uint8_t)(int8_t)constrain(dx, -127, 127), (uint8_t)(int8_t)constrain(dy, -127, 127), (uint8_t)(int8_t)wheel};
  inMouse->setValue(r, 4); inMouse->notify();
}
static void sendKey(uint8_t mod, uint8_t key) {
  if (usbPcActive()) { usbPcKey(mod, key); return; }
  if (!connected || !inKb) return;
  uint8_t r[8] = {mod, 0, key, 0, 0, 0, 0, 0};
  inKb->setValue(r, 8); inKb->notify();
  delay(8);
  memset(r, 0, 8); inKb->setValue(r, 8); inKb->notify();
}
static void sendMedia(uint8_t bits) {
  if (usbPcActive()) { static const uint16_t U[8] = {0xB5, 0xB6, 0xCD, 0xE2, 0xE9, 0xEA, 0xB7, 0x30}; for (int i = 0; i < 8; i++) if (bits >> i & 1) usbPcMedia(U[i]); return; }
  if (!connected || !inMedia) return;
  uint8_t r[1] = {bits}; inMedia->setValue(r, 1); inMedia->notify();
  delay(8);
  r[0] = 0; inMedia->setValue(r, 1); inMedia->notify();
}

// ASCII → код HID (+ Shift)
static bool asciiToHid(char c, uint8_t& key, uint8_t& mod) {
  mod = 0;
  if (c >= 'a' && c <= 'z') { key = 4 + c - 'a'; return true; }
  if (c >= 'A' && c <= 'Z') { key = 4 + c - 'A'; mod = 2; return true; }
  if (c >= '1' && c <= '9') { key = 30 + c - '1'; return true; }
  if (c == '0') { key = 39; return true; }
  static const char* SHIFT_NUM = "!@#$%^&*()";
  const char* p = strchr(SHIFT_NUM, c); if (p && c) { key = 30 + (p - SHIFT_NUM); mod = 2; return true; }
  static const struct { char c; uint8_t k; uint8_t m; } T[] = {
    {' ', 44, 0}, {'\n', 40, 0}, {'-', 45, 0}, {'_', 45, 2}, {'=', 46, 0}, {'+', 46, 2}, {'[', 47, 0}, {'{', 47, 2}, {']', 48, 0}, {'}', 48, 2},
    {'\\', 49, 0}, {'|', 49, 2}, {';', 51, 0}, {':', 51, 2}, {'\'', 52, 0}, {'"', 52, 2}, {'`', 53, 0}, {'~', 53, 2}, {',', 54, 0}, {'<', 54, 2},
    {'.', 55, 0}, {'>', 55, 2}, {'/', 56, 0}, {'?', 56, 2}};
  for (auto& t : T) if (t.c == c) { key = t.k; mod = t.m; return true; }
  return false;
}

// ── Гіроскоп (необов'язковий, expmod.h): нахил приставки рухає курсор ─────────
static bool imu = false, imuChecked = false; static float offX = 0, offZ = 0;
static bool tilt(float& gx, float& gz) {
  ImuData d; if (!imuRead(d)) return false;
  if (fabsf(d.gx - offX) < 3 && fabsf(d.gz - offZ) < 3) { offX += (d.gx - offX) * 0.03f; offZ += (d.gz - offZ) * 0.03f; }   // приставка лежить — запам'ятати «нуль» датчика, щоб курсор не повз
  gx = d.gx - offX; gz = d.gz - offZ; if (fabsf(gx) < 0.8f) gx = 0; if (fabsf(gz) < 0.8f) gz = 0; return true;
}

// ═════════════════════════ Екрани ════════════════════════════════════════════
enum BtScreen : uint8_t { BS_MENU, BS_MOUSE, BS_MEDIA, BS_KEYS, BS_TYPE, BS_PHRASES, BS_SCAN, BS_HOST, BS_WIRE, BS_PHONES };
static BtScreen scr = BS_MENU;
static UiList menuL;

// очікування підключення — малюнок дельфіна з макету
static void drawWaiting(const char* what) {
  // та сама композиція, що й «Scanning» у Wi-Fi: дельфін ліворуч, текст праворуч
  u8g2.clearBuffer();
  u8g2.drawXBM(0, 2, WIFI_SCAN_ART_W, WIFI_SCAN_ART_H, WIFI_SCAN_ART);
  dolphinWaves(0, 2, (millis() / 260) % 4);
  u8g2.setFont(UI_FONT);
  u8g2.drawUTF8(64, 37, "Waiting to");
  char d[16] = "connect"; int n = (millis() / 350) % 4; for (int i = 0; i < n; i++) strcat(d, ".");
  u8g2.drawUTF8(64, 47, d);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(64, 56, usbPcActive() ? "USB cable" : BT_NAME);
  u8g2.drawStr(64, 63, what);
  u8g2.sendBuffer();
}

// ── Air Mouse ────────────────────────────────────────────────────────────────
static float accel = 0;
static uint32_t lastRep = 0, clickT = 0;
static bool dragging = false, airMode = false;
static float curX = 0, curY = 0;

static void runMouse() {
  if (!imuChecked) { imuChecked = true; imu = imuBegin(); airMode = imu; offX = offZ = 0; }
  if (keyDown(BTN_A) && keyDown(BTN_B)) { if (dragging) sendMouse(0, 0, 0); dragging = false; keyConsumeAll(); scr = BS_MENU; audioEvent(SND_BACK); return; }
  if (!linked()) { if (keyPressed(BTN_B)) { scr = BS_MENU; return; } drawWaiting("B: back"); return; }

  int dx = 0, dy = 0;
  bool any = keyDown(BTN_UP) || keyDown(BTN_DOWN) || keyDown(BTN_LEFT) || keyDown(BTN_RIGHT);
  accel = any ? min(accel + uiDt() * 2.2f, 1.0f) : 0;
  int sp = 2 + (int)(accel * accel * 14);
  if (keyDown(BTN_UP)) dy -= sp; if (keyDown(BTN_DOWN)) dy += sp;
  if (keyDown(BTN_LEFT)) dx -= sp; if (keyDown(BTN_RIGHT)) dx += sp;
  if (imu && airMode && millis() - lastRep >= 15) { float gx, gz; static float rx = 0, ry = 0; if (tilt(gx, gz)) { rx += -gz * uiDt() * 11; ry += -gx * uiDt() * 11; int ix = (int)rx, iy = (int)ry; rx -= ix; ry -= iy; dx += ix; dy += iy; } }
  // A: короткий — клік, довгий — тягнути
  if (keyHeldMs(BTN_A) > 350 && !dragging) { dragging = true; sendMouse(1, 0, 0); audioEvent(SND_KEY); }
  if (keyReleased(BTN_A)) { if (dragging) { dragging = false; sendMouse(0, 0, 0); } else { sendMouse(1, 0, 0); delay(10); sendMouse(0, 0, 0); clickT = millis(); audioEvent(SND_KEY); } }
  if (keyTapped(BTN_B, 400)) { sendMouse(2, 0, 0); delay(10); sendMouse(0, 0, 0); clickT = uiStamp(); audioEvent(SND_KEY); }
  if (keyHeldMs(BTN_B) > 600 && imu) { airMode = !airMode; keyConsume(BTN_B); uiToast(airMode ? "Air mode on" : "Air mode off", ICON_BT); }
  if ((dx || dy) && millis() - lastRep >= 15) { sendMouse(dragging ? 1 : 0, dx, dy); lastRep = millis(); }
  // іконка курсора «їде» в бік руху і повертається пружинкою
  animTo(curX, constrain(dx, -6, 6), 0.4f); animTo(curY, constrain(dy, -6, 6), 0.4f);

  u8g2.clearBuffer();
  uiHeader(imu ? (airMode ? "Air Mouse: tilt" : "Air Mouse: keys") : "Air Mouse");
  // стрілки: натиснута — заливається
  struct { int x, y, w, h; const uint8_t* b; uint8_t pin; } arr[4] = {
    {34, 15, BT_UP_W, BT_UP_H, BT_UP, BTN_UP}, {34, 34, BT_DOWN_W, BT_DOWN_H, BT_DOWN, BTN_DOWN},
    {17, 25, BT_LEFT_W, BT_LEFT_H, BT_LEFT, BTN_LEFT}, {50, 25, BT_RIGHT_W, BT_RIGHT_H, BT_RIGHT, BTN_RIGHT}};
  for (auto& a : arr) {
    bool d = keyDown(a.pin);
    if (d) { u8g2.drawRBox(a.x, a.y, a.w, a.h, 3); u8g2.setDrawColor(0); }
    u8g2.drawXBM(a.x, a.y, a.w, a.h, a.b);
    u8g2.setDrawColor(1);
  }
  // кнопки миші
  bool lDown = dragging || millis() - clickT < 150 && !(clickT & 1), rDown = millis() - clickT < 150 && (clickT & 1);
  if (lDown) { u8g2.drawRBox(70, 15, BT_MOUSE_L_W, BT_MOUSE_L_H, 3); u8g2.setDrawColor(0); }
  u8g2.drawXBM(70, 15, BT_MOUSE_L_W, BT_MOUSE_L_H, BT_MOUSE_L); u8g2.setDrawColor(1);
  if (rDown) { u8g2.drawRBox(70, 34, BT_MOUSE_R_W, BT_MOUSE_R_H, 3); u8g2.setDrawColor(0); }
  u8g2.drawXBM(70, 34, BT_MOUSE_R_W, BT_MOUSE_R_H, BT_MOUSE_R); u8g2.setDrawColor(1);
  u8g2.drawXBM(110 + (int)curX, 14 + (int)curY, BT_CURSOR_W, BT_CURSOR_H, BT_CURSOR);
  if (dragging) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(90, 34, "drag"); }
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[32]; if (usbPcActive()) strcpy(b, "USB cable"); else snprintf(b, sizeof b, "linked ..%s", peer + (strlen(peer) > 8 ? strlen(peer) - 8 : 0));   // кінець адреси — щоб не налізало на «A+B: exit»
  u8g2.drawStr(2, 62, b);
  u8g2.drawStr(126 - u8g2.getStrWidth("A+B: exit"), 62, "A+B: exit");
  u8g2.sendBuffer();
}

// ── Медіапульт ───────────────────────────────────────────────────────────────
static uint32_t mediaT = 0; static uint8_t mediaLast = 0;
static void runMedia() {
  bool exitF; float h = uiHold(BTN_B, 600, exitF);
  if (exitF) { scr = BS_MENU; audioEvent(SND_BACK); return; }
  if (!linked()) { drawWaiting("hold B: back"); return; }
  uint8_t m = 0;
  if (keyRepeat(BTN_UP)) m = MEDIA_VOLUP; else if (keyRepeat(BTN_DOWN)) m = MEDIA_VOLDN;
  else if (keyPressed(BTN_LEFT)) m = MEDIA_PREV; else if (keyPressed(BTN_RIGHT)) m = MEDIA_NEXT;
  else if (keyPressed(BTN_A)) m = MEDIA_PLAY; else if (keyTapped(BTN_B, 400)) m = MEDIA_MUTE;
  if (m) { sendMedia(m); mediaT = millis(); mediaLast = m; audioEvent(SND_KEY); }
  bool fl = millis() - mediaT < 160;
  u8g2.clearBuffer();
  uiHeader("Media", ICON_MUSIC);
  // хрестовина з функціями
  auto box = [&](int x, int y, uint8_t code, void (*draw)(int, int)) {
    bool on = fl && mediaLast == code;
    if (on) u8g2.drawRBox(x, y, 22, 15, 3); else u8g2.drawRFrame(x, y, 22, 15, 3);
    u8g2.setDrawColor(on ? 0 : 1); draw(x + 11, y + 7); u8g2.setDrawColor(1);
  };
  box(53, 14, MEDIA_VOLUP, [](int cx, int cy) { u8g2.drawBox(cx - 4, cy - 1, 9, 3); u8g2.drawBox(cx - 1, cy - 4, 3, 9); });
  box(53, 46, MEDIA_VOLDN, [](int cx, int cy) { u8g2.drawBox(cx - 4, cy - 1, 9, 3); });
  box(29, 30, MEDIA_PREV, [](int cx, int cy) { u8g2.drawTriangle(cx + 1, cy - 4, cx + 1, cy + 4, cx - 4, cy); u8g2.drawBox(cx - 6, cy - 4, 2, 9); u8g2.drawTriangle(cx + 6, cy - 4, cx + 6, cy + 4, cx + 1, cy); });
  box(77, 30, MEDIA_NEXT, [](int cx, int cy) { u8g2.drawTriangle(cx - 1, cy - 4, cx - 1, cy + 4, cx + 4, cy); u8g2.drawBox(cx + 5, cy - 4, 2, 9); u8g2.drawTriangle(cx - 6, cy - 4, cx - 6, cy + 4, cx - 1, cy); });
  box(53, 30, MEDIA_PLAY, [](int cx, int cy) { u8g2.drawTriangle(cx - 4, cy - 4, cx - 4, cy + 4, cx + 1, cy); u8g2.drawBox(cx + 2, cy - 4, 2, 9); u8g2.drawBox(cx + 5, cy - 4, 2, 9); });
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 22, "A play"); u8g2.drawStr(2, 30, "B mute"); u8g2.drawStr(104, 22, "^ vol"); u8g2.drawStr(104, 30, "v vol");
  u8g2.drawStr(2, 63, "hold B: back");
  u8g2.sendBuffer();
}

// ── Клавіатура: стрілки / набір тексту ───────────────────────────────────────
static char typeBuf[96];
static void runKeys() {
  bool exitF; float h = uiHold(BTN_B, 600, exitF);
  if (exitF) { scr = BS_MENU; audioEvent(SND_BACK); return; }
  if (!linked()) { drawWaiting("hold B: back"); return; }
  static uint8_t lastK = 0; static uint32_t kT = 0;
  uint8_t k = 0;
  if (keyRepeat(BTN_UP)) k = 82; else if (keyRepeat(BTN_DOWN)) k = 81;
  else if (keyRepeat(BTN_LEFT)) k = 80; else if (keyRepeat(BTN_RIGHT)) k = 79;
  else if (keyTapped(BTN_A, 500)) k = 40; else if (keyTapped(BTN_B, 400)) k = 42;
  if (keyHeldMs(BTN_A) > 500) { keyConsume(BTN_A); typeBuf[0] = 0; kbOpen("Type on computer", typeBuf, sizeof typeBuf); scr = BS_TYPE; return; }
  if (k) { sendKey(0, k); lastK = k; kT = millis(); audioEvent(SND_KEY); }
  u8g2.clearBuffer();
  uiHeader("Keyboard", ICON_KEYBOARD);
  const char* name = lastK == 82 ? "UP" : lastK == 81 ? "DOWN" : lastK == 80 ? "LEFT" : lastK == 79 ? "RIGHT" : lastK == 40 ? "ENTER" : lastK == 42 ? "BACKSPACE" : "";
  if (millis() - kT < 600) { u8g2.setFont(u8g2_font_7x13B_tf); uiCenterStr(34, name); }
  else {                                         // клавіатура зі «стрілками», що підсвічуються по колу
    int hl = (millis() / 300) % 4;
    static const int KX[4] = {57, 57, 44, 70}, KY[4] = {16, 28, 28, 28};
    for (int i = 0; i < 4; i++) { if (i == hl) u8g2.drawRBox(KX[i], KY[i], 12, 10, 2); else u8g2.drawRFrame(KX[i], KY[i], 12, 10, 2); }
    u8g2.drawRFrame(20, 20, 20, 18, 2); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(22, 31, "ENT");
    u8g2.drawRFrame(88, 20, 20, 18, 2); u8g2.drawStr(91, 31, "DEL");
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 46, "arrows: arrow keys (slides)");
  u8g2.drawStr(2, 53, "A: Enter   B: Backspace");
  u8g2.drawStr(2, 60, "hold A: type text  hold B: back");
  u8g2.sendBuffer();
}

// Текст → натискання клавіш. Українські літери — за місцем на клавіатурі ЙЦУКЕН, тож на ПК має стояти українська розкладка.
static bool isUa(const char* s) { for (; *s; s++) if ((uint8_t)*s >= 0xD0 && (uint8_t)*s <= 0xD2) return true; return false; }
static int typeText(const char* s) {
  static const char* const UA_L = "йцукенгшщзхїфівапролджєячсмитьбю", * const UA_U = "ЙЦУКЕНГШЩЗХЇФІВАПРОЛДЖЄЯЧСМИТЬБЮ"; static const char* const POS = "qwertyuiop[]asdfghjkl;'zxcvbnm,.";
  static const struct { char c; uint8_t k, m; } UA[] = {{'.', 56, 0}, {',', 56, 2}, {'?', 36, 2}, {':', 35, 2}, {';', 33, 2}, {'"', 31, 2}, {'\'', 53, 0}};
  const bool ua = isUa(s); int sent = 0; uint8_t k, m;
  while (*s) {
    esp_task_wdt_reset(); bool ok = false; uint8_t c = *s;
    if (c < 0x80) { if (ua) for (auto& u : UA) if (u.c == *s) { k = u.k; m = u.m; ok = true; } if (!ok) ok = asciiToHid(*s, k, m); s++; }
    else {
      int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2; char q[5] = {0}; for (int i = 0; i < n && s[i]; i++) q[i] = s[i]; s += strlen(q);
      if (n == 2) { const char* p = strstr(UA_L, q); bool up = false; if (!p) { p = strstr(UA_U, q); up = p; } if (p) { ok = asciiToHid(POS[(p - (up ? UA_U : UA_L)) / 2], k, m); m = up ? 2 : 0; } else if (!strcmp(q, "ґ") || !strcmp(q, "Ґ")) { k = 49; m = !strcmp(q, "Ґ") ? 2 : 0; ok = true; } }
    }
    if (ok) { sendKey(m, k); sent++; }
  }
  return sent;
}

// ── Фрази: готовий рядок із /templates.txt одним натисканням; ← → — комбінації клавіш ───────────────
struct Hot { const char* name; const char* keys; uint8_t mod, key; };
static const Hot HOT[] = {{"Copy", "Ctrl+C", 1, 6}, {"Paste", "Ctrl+V", 1, 25}, {"Cut", "Ctrl+X", 1, 27}, {"Undo", "Ctrl+Z", 1, 29}, {"Select all", "Ctrl+A", 1, 4}, {"Save", "Ctrl+S", 1, 22}, {"Find", "Ctrl+F", 1, 9}, {"New tab", "Ctrl+T", 1, 23}, {"Close tab", "Ctrl+W", 1, 26}, {"Next window", "Alt+Tab", 4, 43}, {"Full screen", "F11", 0, 68}, {"Screenshot", "PrtSc", 0, 70}, {"Escape", "Esc", 0, 41}, {"Tab", "Tab", 0, 43}, {"Enter", "Enter", 0, 40}};
static const int NHOT = sizeof HOT / sizeof HOT[0];
static UiList phL, hotL; static const char** phr = nullptr; static int nPhr = -1; static bool hotTab = false; static uint32_t sentT = 0; static int sentI = -1;
static void phItem(int i, int y, bool, void*) { u8g2.setFont(UI_FONT); int w = 112; if (sentI == i && !hotTab && millis() - sentT < 900) { u8g2.drawXBM(104, y - 2, 16, 16, ICON_CHECK); w = 96; } uiTextFit(6, y + 9, i < nPhr ? phr[i] : "+ New phrase", w); }
static void hotItem(int i, int y, bool, void*) { u8g2.setFont(UI_FONT); uiTextFit(6, y + 9, HOT[i].name, 70); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(HOT[i].keys), y + 8, HOT[i].keys); }
static bool phTyping = false;
static void runPhrases() {
  if (phTyping) {
    KbResult r = kbRun(); if (r == KB_RUNNING) return; phTyping = false; keyConsumeAll();
    if (r == KB_DONE && typeBuf[0]) { File f = LittleFS.open("/templates.txt", "a"); if (f) { f.print(typeBuf); f.print("\n"); f.close(); fsInvalidate(); } clipTemplatesFree(); nPhr = -1; }
    return;
  }
  if (keyPressed(BTN_B)) { clipTemplatesFree(); nPhr = -1; scr = BS_MENU; audioEvent(SND_BACK); keyConsumeAll(); return; }
  if (!linked()) { drawWaiting("B: back"); return; }
  if (nPhr < 0) nPhr = clipTemplates(&phr);
  if (keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT)) { hotTab = !hotTab; audioEvent(SND_NAV); u8g2.startTransition(hotTab ? 1 : -1); }
  UiList& l = hotTab ? hotL : phL; l.count = hotTab ? NHOT : nPhr + (nPhr < 16); l.top = 13; l.rowH = 12; l.visible = 3; uiListInput(l);
  if (keyPressed(BTN_A)) {
    if (hotTab) { sendKey(HOT[l.idx].mod, HOT[l.idx].key); audioEvent(SND_KEY); uiToast(HOT[l.idx].keys, ICON_KEYBOARD, 700); }
    else if (l.idx >= nPhr) { typeBuf[0] = 0; kbOpen("New phrase", typeBuf, sizeof typeBuf); phTyping = true; keyConsumeAll(); return; }
    else { typeText(phr[l.idx]); sentI = l.idx; sentT = millis(); audioEvent(SND_SUCCESS); }
    keyConsumeAll();
  }
  u8g2.clearBuffer(); uiHeader(hotTab ? "Shortcuts" : "Phrases", ICON_PHRASE); uiListDraw(l, hotTab ? hotItem : phItem);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.setDrawColor(0); u8g2.drawBox(0, 55, 128, 9); u8g2.setDrawColor(1); u8g2.drawHLine(0, 55, 128);
  uiFooter(!hotTab && l.idx < nPhr && isUa(phr[l.idx]) ? "PC layout: UA" : hotTab ? "A: press" : l.idx < nPhr ? "A: type it" : "A: add", hotTab ? "<: phrases" : ">: shortcuts"); u8g2.sendBuffer();
}

static void runType() {
  KbResult r = kbRun();
  if (r == KB_DONE) {
    int sent = typeText(typeBuf);
    char b[32]; snprintf(b, sizeof b, "Typed %d chars", sent); uiToast(b, ICON_KEYBOARD);
  }
  if (r != KB_RUNNING) scr = BS_KEYS;
}

// ── Сканер BLE ───────────────────────────────────────────────────────────────
struct BleDev { char name[20]; char addr[18]; int rssi; bool named; };
static BleDev devs[24]; static volatile int nDevs = 0; static volatile bool scanning = false;
static UiList scanL;
static std::mutex devMu;                 // колбек Bluetooth пише з іншої задачі — без замка список «б'ється»

static void onNear(const NimBLEAddress& ad, const Air& d) {
  const std::string a = ad.toString(); std::lock_guard<std::mutex> l(devMu);
  for (int i = 0; i < nDevs; i++) if (!strcmp(devs[i].addr, a.c_str())) {
    devs[i].rssi = (devs[i].rssi * 3 + d.rssi) / 4;                             // згладжений сигнал
    if (!devs[i].named && d.name[0]) { strlcpy(devs[i].name, d.name, sizeof devs[i].name); devs[i].named = true; }   // ім'я часто приходить пізніше
    return;
  }
  if (nDevs >= 24) return;
  BleDev& b = devs[nDevs]; strlcpy(b.addr, a.c_str(), sizeof b.addr); b.named = d.name[0];
  strlcpy(b.name, b.named ? d.name : a.c_str() + 9, sizeof b.name);              // без імені — кінець адреси
  b.rssi = d.rssi; nDevs = nDevs + 1;
}
static void startNearbyScan() { { std::lock_guard<std::mutex> l(devMu); nDevs = 0; } scanning = airStart(onNear, true, 10000, [] { scanning = false; }); }

static void scanItem(int i, int y, bool, void*) {
  uiSignal(4, y + 2, devs[i].rssi);                     // 4 стовпчики, 11 px
  char b[8]; snprintf(b, sizeof b, "%d", devs[i].rssi);
  u8g2.setFont(u8g2_font_4x6_tf);
  int rx = 120 - u8g2.getStrWidth(b);
  u8g2.drawStr(rx, y + 9, b);
  u8g2.setFont(UI_FONT); uiTextFit(20, y + 10, devs[i].name, rx - 24);
}

static void runScan() {
  if (!NimBLEDevice::getInitialized()) { scanning = false; scr = BS_MENU; return; }   // стек вимкнули під час пошуку
  if (keyPressed(BTN_B)) { airStop(); scanning = false; scr = BS_MENU; audioEvent(SND_BACK); return; }
  if (keyPressed(BTN_A) && !scanning) { startNearbyScan(); audioEvent(SND_SELECT); }
  // сильніші зверху (під замком — колбек може дописувати в цей момент)
  { std::lock_guard<std::mutex> l(devMu);
    for (int i = 1; i < nDevs; i++) for (int j = i; j > 0 && devs[j].rssi > devs[j - 1].rssi; j--) std::swap(devs[j], devs[j - 1]); }
  scanL.count = nDevs; scanL.top = 13; scanL.rowH = 12; scanL.visible = 4;
  uiListInput(scanL);
  u8g2.clearBuffer();
  char t[24]; snprintf(t, sizeof t, scanning ? "Searching... %d" : "Nearby: %d", nDevs);
  uiHeader(t);
  if (!nDevs) { if (scanning) uiSpinner(64, 34, 8); u8g2.setFont(UI_FONT); uiCenterStr(56, scanning ? "Looking for devices" : "Nothing found. A: again"); }
  else uiListDraw(scanL, scanItem);
  u8g2.sendBuffer();
}

// ── Меню ─────────────────────────────────────────────────────────────────────
// ── Клавіатура / миша → приставка ───────────────────────────────────────────
static UiList hostL;
#if defined(BOARD_ULTRA)
static const int HAS_USB_HOST = 1;
#else
static const int HAS_USB_HOST = 0;
#endif
static const uint8_t* kindIcon(uint8_t k) { return k == 2 ? ICON_MOUSE : k >= 8 ? ICON_BT : ICON_KEYBOARD; }
static void hostItem(int i, int y, bool sel, void*) {
  if (i == bhCount()) { uiIconLive(4, y, ICON_USB, sel); u8g2.setFont(UI_FONT); uiDrawUTF8(26, y + 11, "By USB cable"); return; }
  const BhDevice* d = bhDevice(i); if (!d) return;
  uiIconLive(4, y, kindIcon(d->kind), sel);
  u8g2.setFont(UI_FONT); uiTextFit(26, y + (d->kind >= 8 ? 8 : 11), d->name, 78);
  if (d->kind >= 8) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(26, y + 15, d->kind == 8 ? "very close: try it" : "other device"); }
  uiSignal(108, y + 4, d->rssi);
}
// Порожньо — не «нічого немає», а підказка, що зробити: вони змінюються самі
static uint32_t tipT = 0;
static void hostTips(bool scanning) {
  static const struct { const char *a, *b; } T[] = {{"Hold its BT button 5 s", "until the light blinks fast"}, {"Switch it to BT, not 2.4G", "the switch is on its bottom"}, {"Turn it off on the PC", "a mouse talks to one device"}, {"Only a USB stick?", "then use it by USB: press >"}};
  const uint32_t now = millis() - tipT; const int k = now / 3500 % (sizeof T / sizeof *T), f = now % 3500; const int slide = f < 260 ? (int)(10 * (1 - easeOutCubic(f / 260.0f))) : 0;
  const int cx = 64, cy = 25; const bool lit = now / 160 & 1;            // мишка з лампочкою, що блимає, і хвилі від неї
  u8g2.drawRFrame(cx - 7, cy - 9, 15, 20, 6); u8g2.drawHLine(cx - 6, cy - 1, 13); u8g2.drawVLine(cx, cy - 8, 7); if (lit) u8g2.drawBox(cx - 1, cy + 4, 3, 3); else u8g2.drawPixel(cx, cy + 5);
  if (scanning) for (int w = 0; w < 3; w++) { const int r = 13 + (now / 60 + w * 8) % 24; if (r < 34) for (int s = -1; s <= 1; s += 2) for (int j = -4; j <= 4; j++) { const float an = j * .1f; u8g2.drawPixel(cx + s * (int)lroundf(r * cosf(an)), cy + (int)lroundf(r * sinf(an))); } }
  u8g2.setFont(UI_FONT); uiCenterStr(46 + slide / 3, T[k].a); u8g2.setFont(u8g2_font_4x6_tf); if (f > 120) uiCenterStr(54, T[k].b);
#if defined(BOARD_ULTRA)
  uiCenterStr(63, scanning ? ">: by USB cable   B: back" : "A: again  >: by USB  B: back");
#else
  uiCenterStr(63, scanning ? "B: back" : "A: search again   B: back");
#endif
}
// Провідна миша чи клавіатура (або з радіоприймачем-«свистком»): роз'єм USB-C стає господарем
static void runWire() {
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); scr = BS_HOST; keyConsumeAll(); return; }
  char nm[24]; const UsbHostState u = usbHostState(nm, sizeof nm); const bool want = vs.usbHost, restart = want != (u != UH_OFF);
  if (keyPressed(BTN_A)) {
    audioEvent(SND_SELECT);
    if (uiConfirm("USB-C port", want ? "Give it back to the PC?" : "Use it for a mouse?", "The console restarts")) { vs.usbHost = !want; settingsSave(); settingsFlush(); delay(100); ESP.restart(); }
    keyConsumeAll(); return;
  }
  const uint32_t now = millis(); u8g2.clearBuffer(); uiHeader("USB mouse, keys"); const int in = u == UH_READY ? 0 : 6 + (int)lroundf(4 * sinf(now / 350.0f));
  u8g2.drawRFrame(12, 15, 34, 20, 3); u8g2.drawFrame(18, 18, 22, 11); u8g2.drawBox(46, 22, 3, 7); if (u == UH_READY) u8g2.drawBox(26, 21, 6, 5);      // приставка з гніздом
  u8g2.drawBox(50 + in, 23, 6, 5); u8g2.drawBox(56 + in, 21, 9, 9); u8g2.drawHLine(65 + in, 25, 100 - 65 - in); u8g2.drawRFrame(100, 16, 15, 19, 6); u8g2.drawHLine(101, 24, 13); u8g2.drawVLine(107, 17, 7);
  if (u == UH_READY) for (int k = 0; k < 4; k++) { const int x = 98 - (now / 40 + k * 10) % 36; u8g2.setDrawColor(0); u8g2.drawVLine(x, 24, 3); u8g2.setDrawColor(1); }
  u8g2.setFont(UI_FONT); uiCenterStr(47, u == UH_READY ? nm[0] ? nm : "Connected" : u == UH_STRANGE ? "Not a mouse or keyboard" : u == UH_WAIT ? "Plug it in now" : restart ? "Restart to finish" : "Port works with a PC now");
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(55, u == UH_READY ? "works everywhere" : u == UH_OFF ? "USB-C adapter with power needed" : "adapter must give it 5 V"); uiCenterStr(63, want ? "A: back to PC mode   B: back" : "A: use for a mouse   B: back");
  u8g2.sendBuffer();
}
static void connectingScreen() {                          // приставка ◦◦◦ клавіатура: крапки біжать назустріч
  uint32_t t = millis();
  uiHeader("Connecting");
  u8g2.drawXBM(20, 20, 16, 16, ICON_EMU);
  u8g2.drawXBM(92, 20, 16, 16, kindIcon(bhConnectedKind()));
  for (int k = 0; k < 6; k++) { int x = 44 + k * 8; float w = sinf(t / 160.0f - k * 0.8f); if (w > 0.2f) u8g2.drawDisc(x, 28, w > 0.8f ? 2 : 1); else u8g2.drawPixel(x, 28); }
  u8g2.setFont(UI_FONT); uiCenterStr(49, "Pairing...");
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(61, "B: cancel");
}
static BhState hostPrev = BH_IDLE;
static void runHost() {
  BhState s = bhState(); if (s == BH_SCANNING || s == BH_CONNECTING) { extern void sysWake(); sysWake(); }      // руки зайняті мишкою, а не приставкою: заставка не заважає
  if (s != hostPrev) {
    if (s == BH_CONNECTED) { audioEvent(SND_SUCCESS); uiToast(bhConnectedKind() == 2 ? "Mouse connected" : "Keyboard connected", ICON_KEYBOARD); keyConsumeAll(); }
    else if (s == BH_FAILED) { audioEvent(SND_ERROR); uiToast(bhWhy()[0] ? bhWhy() : "Could not connect", ICON_BT, 2600); }
    if (s == BH_CONNECTING || hostPrev == BH_CONNECTING) u8g2.startTransition(s == BH_CONNECTING || s == BH_CONNECTED ? 1 : -1);
    hostPrev = s;
  }
  if (s == BH_CONNECTED) {
    // з'єднано: усі кнопки йдуть від клавіатури; «відключити» — утримати B на приставці
    bool f; float h = uiHold(BTN_B, 900, f);
    if (h > 0.2f) uiHoldShow(h, "Hold B: Disconnect");
    if (f) { bhDisconnect(); uiToast("Disconnected", ICON_BT); scr = BS_MENU; return; }
    if (keyTapped(BTN_B, 300)) { scr = BS_MENU; audioEvent(SND_BACK); return; }
    const bool ms = bhConnectedKind() == 2; int sp = vs.mouseSpd ? vs.mouseSpd : 3; const int ds = !ms ? 0 : keyPressed(BTN_RIGHT) ? 1 : keyPressed(BTN_LEFT) ? -1 : 0;
    if (ds && sp + ds >= 1 && sp + ds <= 5) { sp += ds; vs.mouseSpd = sp; settingsSave(); audioEvent(SND_NAV); }
    ptrZone(0, 0, 128, 11, BTN_B); ptrZone(24, 44, 26, 12, BTN_LEFT); ptrZone(78, 44, 26, 12, BTN_RIGHT);
    u8g2.clearBuffer();
    uiHeader("Connected");
    u8g2.drawXBM(56, 15, 16, 16, kindIcon(bhConnectedKind()));
    for (int k = 0; k < 2; k++) if (((millis() / 300) + k) & 1) u8g2.drawCircle(64, 23, 12 + k * 4, U8G2_DRAW_UPPER_RIGHT | U8G2_DRAW_LOWER_RIGHT);
    u8g2.setFont(UI_FONT); uiCenterStr(42, bhConnectedName());
    u8g2.setFont(u8g2_font_4x6_tf);
    if (ms) { uiCenterStr(52, "speed"); u8g2.drawStr(34, 52, "<"); u8g2.drawStr(90, 52, ">"); for (int k = 0; k < 5; k++) { if (k < sp) u8g2.drawBox(50 + k * 6, 54, 4, 2); else u8g2.drawPixel(51 + k * 6, 55); } }
    else uiCenterStr(51, "arrows/WASD, Enter = A, Esc = B");
    uiCenterStr(63, ms ? "right click: back   hold B: off" : "works everywhere  |  hold B: off");
    u8g2.sendBuffer();
    return;
  }
  if (s == BH_CONNECTING) {
    if (keyPressed(BTN_B)) { bhDisconnect(); audioEvent(SND_BACK); keyConsumeAll(); }
    u8g2.clearBuffer(); connectingScreen(); u8g2.sendBuffer();
    return;
  }
  if (keyPressed(BTN_B)) { bhScanStop(); scr = BS_MENU; audioEvent(SND_BACK); keyConsumeAll(); return; }
  const int found = bhCount(); hostL.count = found ? found + HAS_USB_HOST : 0; hostL.top = 13; hostL.rowH = 17; hostL.visible = 3; hostL.wrap = false;
  uiListInput(hostL);
  if (keyPressed(BTN_A)) {
    audioEvent(SND_SELECT);
    if (hostL.count && hostL.idx >= found) { bhScanStop(); scr = BS_WIRE; } else if (hostL.count) bhConnect(hostL.idx); else if (s != BH_SCANNING) bhScanStart();
    keyConsumeAll(); return;
  }
  if (keyPressed(BTN_RIGHT)) { if (HAS_USB_HOST && !found) { audioEvent(SND_SELECT); bhScanStop(); scr = BS_WIRE; keyConsumeAll(); return; } if (s != BH_SCANNING) { audioEvent(SND_SELECT); bhScanStart(); } }
  u8g2.clearBuffer();
  char hd[28]; if (s == BH_SCANNING) snprintf(hd, sizeof hd, bhOthers() ? "Searching... +%d" : "Searching...", bhOthers()); else strcpy(hd, found ? "Keyboard & mouse" : "Nothing found");
  uiHeader(hd);
  if (!hostL.count) {
    hostTips(s == BH_SCANNING);
  } else uiListDraw(hostL, hostItem);
  u8g2.sendBuffer();
}

// ── Навушники ────────────────────────────────────────────────────────────────
// Bluetooth цього чипа звуку не передає (в Ultra — лише BLE), тож навушники під'єднують до телефона чи ноутбука, а сторінка приставки грає там
// усе, що звучить на ній: див. /ws у web.cpp і «Слухати тут» у веб-меню. Другий шлях — дротом: вихід AUX і маленький передавач.
int uiQrSize(const char* data, int maxPx);
static int phPage = 0; static float phX = 0, phQr = 0; static bool phWas = false; static uint32_t phT = 0;
static void phones(int cx, int cy, int r, float beat) {                 // самі навушники: дуга й дві чашки, що дихають у такт
  for (int k = 0; k < 2; k++) for (float a = -1.75f; a <= 1.75f; a += 0.6f / r) u8g2.drawPixel(cx + (int)roundf(sinf(a) * (r - k)), cy - (int)roundf(cosf(a) * (r - k)));
  const int w = 5 + (int)(beat * 2); for (int s = -1; s <= 1; s += 2) { u8g2.drawRBox(cx + s * r - w / 2 - (s < 0), cy - 1, w + 1, 11, 2); }
}
static void runPhones() {
  if (keyPressed(BTN_B) || (keyPressed(BTN_LEFT) && !phPage)) { scr = BS_MENU; audioEvent(SND_BACK); keyConsumeAll(); return; }
  if (keyPressed(BTN_RIGHT) && !phPage) { phPage = 1; audioEvent(SND_NAV); } else if (keyPressed(BTN_LEFT) && phPage) { phPage = 0; audioEvent(SND_NAV); }
  const bool on = audioEar(); const uint32_t now = millis(); if (on != phWas) { phWas = on; phT = now; phQr = 0; if (on) { phPage = 0; audioPlayRtttl("hi:d=16,o=5,b=170:c,e,g,8c6,p,g,2c6"); } } if (on) mood(200, 230, 20);
  if (keyPressed(BTN_A)) { if (on) { static int n = 0; static const char* const F[] = {"coin:d=16,o=5,b=240:b,2e6", "laser:d=32,o=5,b=600:e7,c7,a6,f6,d6,b,g,e,c,a4", "level:d=16,o=5,b=200:c,e,g,c6,e6,g6,e6,4g6", "robot:d=32,o=6,b=380:c,e7,g,a7,d,f7,b,16c7,p,g7,e,a,16d7,f,8b7", "ring:d=32,o=6,b=230:e,g,e,g,e,g,e,g,4p,e,g,e,g,e,g,e,g"}; audioStop(); audioPlayRtttl(F[n++ % 5]); } else if (!phPage && netState() != NET_CONNECTED && !netApOn()) { audioEvent(SND_SELECT); navGo(MODE_WIFI); keyConsumeAll(); return; } }
  animTo(phX, phPage * 128.0f, 0.28f); animTo(phQr, 1, 0.12f); u8g2.clearBuffer(); u8g2.setFontMode(1); const int o = (int)roundf(phX); char url[48] = "";
  if (netState() == NET_CONNECTED) snprintf(url, sizeof url, "http://%s/#sound", netIp().c_str()); else if (netApOn()) snprintf(url, sizeof url, "http://%s/#sound", netApIp().c_str());
  if (o < 100 && on) {                                                  // слухають: навушники в такт, під ними смуги звуку
    const float t = (now - phT) / 1000.0f, lv = audioLevel() / 255.0f; static float beat = 0; animTo(beat, lv, lv > beat ? 0.6f : 0.12f);
    phones(64, 27 - (int)roundf(beat * 2), 14 + (int)roundf(beat * 2), beat); for (int s = -1; s <= 1; s += 2) for (int k = 0; k < 3; k++) { const float q = fmodf(t * 0.9f + k / 3.0f, 1); const int r = 6 + (int)(q * 20); if (beat > 0.08f) for (float a = -0.6f; a <= 0.6f; a += 1.6f / r) if (q < 0.6f || ((int)(a * 20) & 1)) { const int x = 64 + s * (17 + (int)(cosf(a) * r)), y = 28 + (int)(sinf(a) * r); if (x >= 0 && x < 128) u8g2.drawPixel(x, y); } }
    for (int i = 0; i < 40; i++) { const int h = 1 + (int)(beat * 7 * (0.5f + 0.5f * sinf(t * 11 + i * 0.9f) * sinf(t * 4 + i * 0.37f))); u8g2.drawVLine(5 + i * 3, 50 - h, h); }
    u8g2.setFont(UI_FONT); uiCenterStr(61, "Playing in your browser"); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 6, "A: fun sound");
  } else if (o < 128) {
    if (url[0]) { const int q = uiQrSize(url, 62); uiQr(url, 1, (64 - q) / 2, 62, phQr); if (o) { u8g2.setDrawColor(0); u8g2.drawBox(0, 0, min(127, o), 64); u8g2.setDrawColor(1); } } else if (o < 60) phones(30 - o / 2, 30, 14, 0.5f + 0.5f * sinf(now / 300.0f));
    if (o < 60) { u8g2.setFont(UI_FONT); u8g2.drawStr(66, 10, "Headphones"); u8g2.setFont(u8g2_font_4x6_tf); static const char* const A[] = {"1 pair them to", "  your phone", "2 scan the code", "3 tap the ear"}; static const char* const B[] = {"pair them to", "a phone, and it", "plays my sound", "A: Wi-Fi on"}; for (int i = 0; i < 4; i++) if (now - phT > 120u * i) uiTextFit(66, 22 + i * 8, (url[0] ? A : B)[i], 62); }
  }
  if (o > 20) {                                                         // дротом: приставка → передавач → навушники
    const int x = 128 - o; u8g2.setClipWindow(max(0, x), 0, 128, 64); auto fr = [&](int a, int y, int w, int h) { if (x + a >= 0 && x + a + w <= 128) u8g2.drawRFrame(x + a, y, w, h, 2); }; u8g2.setFont(UI_FONT); if (x + 3 < 118) u8g2.drawStr(x + 3, 10, "Or by wire");
    fr(4, 19, 26, 16); fr(9, 22, 12, 9); fr(52, 21, 18, 12); if (x < 60) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x + 57, 29, "BT"); if (x + 104 < 128) phones(x + 104, 27, 9, 0); }
    for (int a = 30; a < 52; a++) { const int y = 27 + (int)roundf(sinf((a - 30) * 0.43f) * 2); if (x + a < 128) { u8g2.drawPixel(x + a, y); if ((a + now / 40) % 11 == 0) u8g2.drawBox(x + a - 1, y - 1, 3, 3); } } for (int k = 0; k < 3; k++) if ((now / 200) % 4 > (uint32_t)k && x + 88 < 128) for (float a = -0.7f; a <= 0.7f; a += 0.2f) u8g2.drawPixel(x + 72 + (int)(cosf(a) * (4 + k * 4)), 27 + (int)(sinf(a) * (4 + k * 4)));
    if (x < 8) { u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(x + 3, 45, "Any AUX Bluetooth transmitter", 124 - x); uiTextFit(x + 3, 53, "plugs into the AUX output.", 124 - x); uiTextFit(x + 3, 61, "Settings > Sound > Output", 100); }
    u8g2.setMaxClipWindow();
  }
  if (!on) for (int i = 0; i < 2; i++) { const int x = 117 + i * 6; if (i == phPage) u8g2.drawBox(x, 60, 3, 3); else u8g2.drawPixel(x + 1, 61); }
  u8g2.sendBuffer();
}

// Перший рядок — перемикач Bluetooth (як у телефоні), далі — режими
static const char* const ITEMS[] = {"Bluetooth", "Air Mouse", "Media remote", "Keyboard", "Phrases", "Nearby devices", "Mouse, keyboard", "Headphones"};
static float btKnob = -1;
static void menuItem(int i, int y, bool sel, void*) {
  static const uint8_t* const IC[] = {ICON_BT, ICON_CURSOR, ICON_MUSIC, ICON_KEYBOARD, ICON_PHRASE, ICON_RADIO, ICON_KEYBOARD, ICON_PHONES};
  if (i == 0) {
    u8g2.setFont(UI_FONT); uiDrawUTF8(6, y + 8, "Bluetooth");
    u8g2.setFont(u8g2_font_4x6_tf);
    char nm[24]; const char* t = !btEnabled() ? "off" : power == BT_STARTING ? "starting..." : connected ? "connected" : "visible as " BT_NAME;
    if (bhState() == BH_CONNECTED) { snprintf(nm, sizeof nm, "%.20s", bhConnectedName()); t = nm; }
    u8g2.drawStr(6, y + 15, t);
    uiToggle(103, y + 4, btEnabled(), btKnob);
    return;
  }
  uiIconLive(4, y, IC[i], sel);
  u8g2.setFont(UI_FONT); uiDrawUTF8(26, y + 11, ITEMS[i]);
  u8g2.drawLine(116, y + 5, 119, y + 8); u8g2.drawLine(119, y + 8, 116, y + 11);
}

// ── Пульт по USB: ті самі екрани, але приставка для ПК — звичайна дротова миша й клавіатура ─────────────
static void usbItem(int i, int y, bool sel, void*) {
  static const uint8_t* const IC[] = {ICON_CURSOR, ICON_MUSIC, ICON_KEYBOARD, ICON_PHRASE}; static const char* const N[] = {"Mouse", "Media remote", "Keyboard", "Phrases"};
  uiIconLive(4, y, IC[i], sel); u8g2.setFont(UI_FONT); uiDrawUTF8(26, y + 11, N[i]);
}
void appUsbPcRun() {
  static UiList ul;
  if (navJustEntered()) {
    scr = BS_MENU; ul = UiList();
    if (!usbPcStart()) { uiMessage("USB to PC", "Port is busy: turn off", "Controls > USB keyboard", 1800); navBack(); return; }
  }
  switch (scr) { case BS_MOUSE: runMouse(); return; case BS_MEDIA: runMedia(); return; case BS_KEYS: runKeys(); return; case BS_TYPE: runType(); return; case BS_PHRASES: runPhrases(); return; default: break; }
  ul.count = 4; ul.top = 13; ul.rowH = 17; ul.visible = 3; uiListInput(ul);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { static const BtScreen S[4] = {BS_MOUSE, BS_MEDIA, BS_KEYS, BS_PHRASES}; scr = S[ul.idx]; audioEvent(SND_SELECT); keyConsumeAll(); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer(); uiHeader("USB to PC"); uiListDraw(ul, usbItem); u8g2.sendBuffer();
}
uint32_t usbPcUntil = 0;                                        // перевірка з термінала: коли вийти самому
// Забутий пульт тримав би роз'єм: ні термінала, ні прошивання. Без кнопок (хвилина в меню, 10 хв на екрані миші чи клавіатури) виходимо самі
extern unsigned long ssLastActivity;
void usbPcService() {
  if (currentMode == MODE_USBPC && usbPcActive() && millis() - ssLastActivity > (scr == BS_MENU ? 60000UL : 600000UL)) { uiToast("USB: terminal again", ICON_TERM); navBack(); }
  if (usbPcUntil && (int32_t)(millis() - usbPcUntil) > 0) { usbPcUntil = 0; if (currentMode == MODE_USBPC) navBack(); } if (usbPcActive() && currentMode != MODE_USBPC) usbPcStop(); }          // екран покинули — роз'єм знову термінал

void appBluetoothRun() {
  if (navJustEntered()) { scr = BS_MENU; menuL.cur = menuL.idx; }
  static BtScreen inited = BS_MENU;                       // що запустити, коли радіо буде готове
  { const BhState s = bhState(); if (s == BH_SCANNING || s == BH_CONNECTING) mood(150, 186, 6); else if (s == BH_CONNECTED) mood(140, 170, 30); }
  { static int was = BS_MENU; uiScreenMove(was, scr, BS_MENU); }
  if (scr == BS_PHONES) { runPhones(); return; }                       // радіо Bluetooth тут не потрібне
  if (scr != BS_MENU && !started) {
    if (!wantOn) hidStart();
    if (!wantOn) { scr = BS_MENU; return; }        // не запустилось (мало пам'яті) — назад у меню
    if (!started) {
      if (keyPressed(BTN_B)) { scr = BS_MENU; audioEvent(SND_BACK); return; }
      u8g2.clearBuffer(); uiHeader("Bluetooth");
      int r = (millis() / 60) % 24;
      u8g2.drawXBM(56, 24, 16, 16, ICON_BT); if (r > 10) u8g2.drawCircle(64, 32, r); if (r > 16) u8g2.drawCircle(64, 32, r - 6);
      u8g2.setFont(UI_FONT); uiCenterStr(63, "Starting...");
      u8g2.sendBuffer(); inited = BS_MENU; return;
    }
  }
  if (inited != scr) {
    const bool back = inited == BS_WIRE; inited = scr;
    if (scr == BS_SCAN) startNearbyScan();
    if (scr == BS_HOST) { tipT = millis(); if (!back || !bhCount()) hostL = UiList(); hostPrev = bhState(); if (bhState() != BH_CONNECTED) bhScanStart(); }
  }
  switch (scr) {
    case BS_MOUSE: runMouse(); return;
    case BS_MEDIA: runMedia(); return;
    case BS_KEYS: runKeys(); return;
    case BS_TYPE: runType(); return;
    case BS_PHRASES: runPhrases(); return;
    case BS_SCAN: runScan(); return;
    case BS_HOST: runHost(); return;
    case BS_WIRE: runWire(); return;
    default: break;
  }
  menuL.count = 8; menuL.top = 13; menuL.rowH = 17; menuL.visible = 3;
  uiListInput(menuL);
  bool a = keyPressed(BTN_A);
  if (menuL.idx == 0 && (a || keyPressed(BTN_RIGHT) || (keyPressed(BTN_LEFT) && btEnabled()))) {
    btUserSet(!btEnabled()); audioEvent(btEnabled() ? SND_TOGGLE_ON : SND_TOGGLE_OFF);
    keyConsumeAll();
    return;
  }
  if (menuL.idx > 0 && (a || keyPressed(BTN_RIGHT))) {
    audioEvent(SND_SELECT);
    switch (menuL.idx) {
      case 1: scr = BS_MOUSE; break;
      case 2: scr = BS_MEDIA; break;
      case 3: scr = BS_KEYS; break;
      case 4: scr = BS_PHRASES; break;
      case 5: scr = BS_SCAN; { std::lock_guard<std::mutex> l(devMu); nDevs = 0; } break;
      case 6: scr = BS_HOST; break;
      case 7: scr = BS_PHONES; phPage = 0; phX = phQr = 0; phWas = audioEar(); phT = millis(); break;
    }
    keyConsumeAll();
    return;
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer();
  uiHeader("Bluetooth");
  uiListDraw(menuL, menuItem);
  u8g2.sendBuffer();
}
// Після перезапуску — як було; якщо попередній запуск упав, Bluetooth сам не вмикається
// Екран миші закрили — гіроскоп спить, піни EXP вільні
void btGyroService() { if (wifiParked && !wantOn && power == BT_OFF) { wifiParked = false; if (!netRadioOn()) netSetRadio(true); } if (imuChecked && ((currentMode != MODE_BLUETOOTH && currentMode != MODE_USBPC) || scr != BS_MOUSE)) { imuEnd(); imu = imuChecked = false; } }
void btBoot() { extern bool crashedLastTime(); if (vs.btOnBoot && !crashedLastTime()) hidStart(); }
void btReset() { menuL = UiList(); scr = BS_MENU; }
