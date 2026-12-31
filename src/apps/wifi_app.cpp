// Voltix — вкладка Wi-Fi
// ──────────────────────────────────────────────────────────────────────────────
// Головна:  Wi-Fi [перемикач] · кнопка «Scan Wi-Fi» · Hotspot [перемикач] · стан
// Список:   A — інформація про мережу, утримати A — підключитися (смуга під рядком),
//           ← — пересканувати, B — назад
// Мережа:   сила сигналу, канал, захист, BSSID; кнопки Connect / Forget / Disconnect
// Пароль:   екранна клавіатура (B — стерти, утримати B — скасувати)
// Стан:     IP, адреса веб-меню, точка доступу; кнопка Disconnect
#include "../voltix.h"
#include "../system/net.h"
#include "wifi_art.h"
#include "gameos_art.h"

enum WState : uint8_t { W_MAIN, W_SCAN, W_LIST, W_INFO, W_KB, W_CONNECTING, W_RESULT, W_STATUS };
static WState st = W_MAIN;
static uint32_t stT = 0;                 // коли увійшли в поточний стан
static void go(WState s) { if (s != st && s != W_KB && st != W_KB) u8g2.startTransition(s > st ? 1 : -1); st = s; stT = millis(); keyConsumeAll(); }      // клавіатура виїжджає сама

// ── головна ──────────────────────────────────────────────────────────────────
static int focus = 0;                    // 0 Wi-Fi, 1 Scan, 2 Hotspot, 3 Стан
static float fx = 0, fy = 13, fw = 128, fh = 12, fvx, fvy, fvw, fvh;
static float knobWifi = 0, knobAp = 0;

// ── список / інформація ──────────────────────────────────────────────────────
static UiList list;
static int infoIdx = 0;                  // індекс у результатах скану
static int infoBtn = 0; static float infoBtnX = 0, infoBtnV = 0;
static char pass[65];
static char target[33];                  // куди підключаємось
static bool connectAfterKb = false;
static bool lastOk = false;
static int statusPage = 0;


static bool focusAvailable(int f) {
  if (f == 3) return netState() == NET_CONNECTED || netApOn();
  return true;
}

static void startConnect(const char* ssid, bool askPassIfNeeded, bool newPass = false) {
  strlcpy(target, ssid, sizeof target);
  const NetAP* a = nullptr;
  for (int i = 0; i < netScanCount(); i++) if (!strcmp(netScanResult(i)->ssid, ssid)) a = netScanResult(i);
  SavedNet sn;
  bool open = a && a->enc == 0;
  if (open) { netConnect(ssid, ""); go(W_CONNECTING); return; }
  if (!newPass && netSavedFind(ssid, sn)) { netConnect(ssid, nullptr); go(W_CONNECTING); return; }
  if (askPassIfNeeded) {
    pass[0] = 0;
    char title[40]; snprintf(title, sizeof title, "Password: %s", ssid);
    kbOpen(title, pass, sizeof pass, true);
    connectAfterKb = true;
    go(W_KB);
  }
}

// ═════════════════════════════════════════════════════════════════════════════
static void drawLock(int x, int y) {      // замочок 5×6
  u8g2.drawFrame(x, y + 2, 5, 4);
  u8g2.drawPixel(x + 1, y + 1); u8g2.drawPixel(x + 3, y + 1);
  u8g2.drawHLine(x + 1, y, 3);
}

static void drawSearchGlyph(int x, int y, bool scanning) {
  if (scanning) {                        // радар, що крутиться
    u8g2.drawCircle(x + 5, y + 5, 5);
    float a = millis() / 160.0f;
    u8g2.drawLine(x + 5, y + 5, x + 5 + (int)roundf(cosf(a) * 5), y + 5 + (int)roundf(sinf(a) * 5));
  } else {                               // лупа
    u8g2.drawCircle(x + 4, y + 4, 4);
    u8g2.drawLine(x + 7, y + 7, x + 10, y + 10);
    u8g2.drawLine(x + 8, y + 7, x + 10, y + 9);
  }
}

// Головна — за макетом voltimeter (Lopaka): «Wifi» + WEB MENU [перемикач], «Click here
// for scan», кнопка Scan Wifi. Фокус: 0 — перемикач точки доступу, 1 — кнопка, 2 — стан.
static void drawMain() {
  u8g2.clearBuffer();
  u8g2.setFontMode(1); u8g2.setBitmapMode(1);
  uint32_t now = millis();
  bool ap = netApOn(), conn = netState() == NET_CONNECTED;
  // шапка
  u8g2.setFont(u8g2_font_6x13O_tr); u8g2.drawStr(5, 13, "Wifi");
  u8g2.setFont(u8g2_font_4x6_tr); u8g2.drawStr(32, 14, "WEB MENU");
  u8g2.setFont(u8g2_font_t0_11_tr); u8g2.drawStr(ap ? 79 : 74, 14, ap ? "ON" : "OFF");
  // перемикач 26×11 як у макеті: заливка росте за кулькою
  static float knobV = 0; springTo(knobAp, knobV, ap ? 1.0f : 0.0f, 300, 20); knobAp = constrain(knobAp, 0.0f, 1.0f);
  int tx = 97, ty = 3;
  u8g2.drawRFrame(tx, ty, 26, 11, 5);
  int kx = tx + 2 + (int)roundf(knobAp * 15);
  if (knobAp > 0.05f) u8g2.drawRBox(tx + 1, ty + 1, (int)(9 + knobAp * 15), 9, 4);
  u8g2.setDrawColor(knobAp > 0.5f ? 0 : 1); u8g2.drawRBox(kx, ty + 2, 7, 7, 3); u8g2.setDrawColor(1);
  if (focus == 0) u8g2.drawRFrame(tx - 2, ty - 2, 30, 15, 6);
  u8g2.drawLine(0, 16, 127, 16);
  // рядок стану / підказки
  if (conn || ap) {
    // підсвітка рядка виїжджає збоку, коли він у фокусі
    static float sel = 0; animTo(sel, focus == 2 ? 1.0f : 0.0f, 0.35f);
    if (sel > 0.02f) u8g2.drawRBox(0, 19, (int)(128 * sel), 13, 3);
    u8g2.setDrawColor(sel > 0.5f ? 0 : 1);
    if (conn) uiSignal(3, 21, netRssi());
    else { u8g2.drawCircle(7, 25, 3); u8g2.drawPixel(7, 25); if ((now / 500) & 1) u8g2.drawCircle(7, 25, 5, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); }
    char ip[20]; strlcpy(ip, conn ? netIp().c_str() : netApIp().c_str(), sizeof ip);
    u8g2.setFont(u8g2_font_4x6_tf);
    int iw = u8g2.getStrWidth(ip);
    u8g2.drawStr(116 - iw, 29, ip);
    u8g2.setFont(UI_FONT);
    uiTextFit(16, 29, conn ? netSsid() : vs.apSsid, 116 - iw - 20);
    u8g2.drawLine(120, 22, 123, 25); u8g2.drawLine(123, 25, 120, 28);   // шеврон
    u8g2.setDrawColor(1);
  } else {
    u8g2.setFont(u8g2_font_t0_11b_tr);
    if (netState() == NET_CONNECTING) { u8g2.drawStr(7, 29, "Connecting"); for (int i = 0; i < 3; i++) if ((now / 250) % 4 > (uint32_t)i) u8g2.drawBox(72 + i * 4, 27, 2, 2); }
    else u8g2.drawStr(7, 29, "Click here for scan");
  }
  // вказівник «тицяє» в кнопку
  int bob = (int)roundf(sinf(now / 220.0f) * 1.5f);
  if (netState() != NET_CONNECTED && netState() != NET_CONNECTING && !netApOn()) u8g2.drawXBM(17 + bob, 29 + bob, GOS_POINTER_W, GOS_POINTER_H, GOS_POINTER);
  // кнопка Scan Wifi: у фокусі — заливається; при скануванні — біжить смужка
  bool bf = focus == 1;
  uiButton(30, 41, 92, 16, netScanning() ? "Scanning..." : "Scan Wi-Fi", bf, bf && keyDown(BTN_A));
  if (netScanning()) { int sx = 36 + (int)((now / 12) % 72); u8g2.setDrawColor(bf ? 0 : 1); u8g2.drawHLine(sx, 54, 8); u8g2.setDrawColor(1); }
  // «A» — суцільне коло з інверсною літерою, по центру висоти кнопки
  u8g2.drawDisc(14, 49, 7);
  u8g2.setFont(u8g2_font_helvB08_tr); u8g2.setDrawColor(0); u8g2.drawStr(11, 53, "A"); u8g2.setDrawColor(1);
  if (bf && (now / 400) & 1) u8g2.drawCircle(14, 49, 9);
  u8g2.sendBuffer();
}

static void mainInput() {
  bool hasStatus = netState() == NET_CONNECTED || netApOn();
  if (keyPressed(BTN_UP)) { focus = focus == 1 ? 0 : focus == 2 ? 1 : 0; audioEvent(SND_NAV); }
  if (keyPressed(BTN_DOWN)) { focus = focus == 0 ? 1 : (hasStatus ? 2 : 1); audioEvent(SND_NAV); }
  if (focus == 2 && !hasStatus) focus = 1;
  bool a = keyPressed(BTN_A), l = keyPressed(BTN_LEFT), r = keyPressed(BTN_RIGHT);
  if ((focus == 0 && a) || l || r) {
    bool on = (l || r) ? r : !netApOn();
    if (on != netApOn()) {
      if (on) { netApStart(); uiToast("Web menu: 192.168.4.1", ICON_WEB); } else netApStop();
      audioEvent(on ? SND_TOGGLE_ON : SND_TOGGLE_OFF);
    }
  } else if (focus == 1 && a) { netScanStart(); audioEvent(SND_SELECT); go(W_SCAN); }
  else if (focus == 2 && a) { statusPage = netState() == NET_CONNECTED ? 0 : 1; audioEvent(SND_SELECT); go(W_STATUS); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); }
}

// ═════════════════════════════════════════════════════════════════════════════
static void drawScan() {
  u8g2.clearBuffer();
  u8g2.drawXBM(0, 2, WIFI_SCAN_ART_W, WIFI_SCAN_ART_H, WIFI_SCAN_ART);
  // хвилі на малюнку (x≈50..68, y≈2..24) з'являються по черзі
  dolphinWaves(0, 2, (millis() / 220) % 4);
  // текст і нескінченний індикатор праворуч унизу
  u8g2.setFont(u8g2_font_6x10_tf);
  char t[16] = "Scanning";
  int dots = (millis() / 300) % 4;
  for (int i = 0; i < dots; i++) strcat(t, ".");
  u8g2.drawStr(61, 46, t);
  float p = (millis() % 1200) / 1200.0f;
  int seg = 18, w = 58;
  int sx = (int)(easeInOutQuad(p < 0.5f ? p * 2 : 2 - p * 2) * (w - seg));
  u8g2.drawRFrame(64, 51, w + 4, 7, 3);
  u8g2.drawRBox(66 + sx, 53, seg, 3, 1);
  // скільки вже знайдено (після першого проходу)
  if (netScanCount() > 0) { char f[16]; snprintf(f, sizeof f, "%d found", netScanCount()); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(64, 36, f); }
  u8g2.sendBuffer();
}

// ═════════════════════════════════════════════════════════════════════════════
static void listItem(int i, int y, bool sel, void*) {
  const NetAP* a = netScanResult(i);
  if (!a) return;
  uiSignal(3, y + 2, a->rssi);
  u8g2.setFont(UI_FONT);
  bool cur = netState() == NET_CONNECTED && !strcmp(netSsid(), a->ssid);
  int rx = 116;
  uiTextRow(18, y + 9, a->ssid, rx + 4 - (a->enc ? 8 : 0) - (a->saved ? 8 : 0) - (cur ? 20 : 0) - 20, sel);   // стільки, скільки лишають значки праворуч
  if (a->enc) { drawLock(rx, y + 3); rx -= 8; }
  if (a->saved) { u8g2.drawPixel(rx + 2, y + 6); u8g2.drawCircle(rx + 2, y + 6, 2); rx -= 8; }
  if (cur) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(rx - 18, y + 8, "conn"); }
}

static void drawList() {
  u8g2.clearBuffer();
  char h[24]; snprintf(h, sizeof h, "Networks %d", max(0, netScanCount()));
  uiHeader(h, ICON_WIFI);
  list.count = max(0, netScanCount());
  list.top = 13; list.rowH = 12; list.visible = 4;
  if (list.count == 0) {
    u8g2.setFont(u8g2_font_6x10_tf);
    uiCenterStr(34, "No networks found");
    u8g2.setFont(u8g2_font_4x6_tf);
    uiCenterStr(50, "LEFT: scan again   B: back");
  } else {
    uiListDraw(list, listItem);
  }
  u8g2.sendBuffer();
}

static void listInput() {
  uiListInput(list);
  // утримання A: смуга росте після 150 мс, на 900 мс — підключення
  uint32_t h = keyHeldMs(BTN_A);
  list.hold = h > 150 ? min(1.0f, (h - 150) / 750.0f) : 0;
  if (list.count > 0 && h >= 900) {
    keyConsume(BTN_A); list.hold = 0;
    audioEvent(SND_SELECT);
    startConnect(netScanResult(list.idx)->ssid, true);
    return;
  }
  if (list.count > 0 && (keyTapped(BTN_A) || keyPressed(BTN_RIGHT))) {
    infoIdx = list.idx; infoBtn = 0; infoBtnX = 0; audioEvent(SND_SELECT); go(W_INFO); return;
  }
  if (keyPressed(BTN_LEFT)) { netScanStart(); audioEvent(SND_SELECT); go(W_SCAN); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); go(W_MAIN); }
}

// ═════════════════════════════════════════════════════════════════════════════
static int infoButtons(const NetAP* a, const char** names) {
  bool cur = netState() == NET_CONNECTED && !strcmp(netSsid(), a->ssid);
  int n = 0;
  names[n++] = cur ? "Disconnect" : "Connect";
  if (a->saved) names[n++] = "Forget";
  return n;
}

static void drawInfo() {
  const NetAP* a = netScanResult(infoIdx);
  u8g2.clearBuffer();
  if (!a) { go(W_LIST); return; }
  // назва — біжучий рядок, якщо довга
  u8g2.setFont(u8g2_font_7x13_t_cyrillic);
  int w = uiUTF8Width(a->ssid);
  int off = 0;
  if (w > 118) { int span = w - 118 + 20; int t = (millis() - stT) / 40 % (span * 2 + 60); off = t < 30 ? 0 : t < 30 + span ? t - 30 : t < 60 + span ? span : max(0, span - (t - 60 - span)); off = min(off, w - 118); }
  u8g2.setClipWindow(0, 0, 127, 13);
  uiDrawUTF8(5 - off, 11, a->ssid);
  u8g2.setMaxClipWindow();
  u8g2.drawHLine(0, 13, 128);

  u8g2.setFont(u8g2_font_5x7_tf);
  char b[40];
  int q = constrain(2 * (a->rssi + 100), 0, 100);
  snprintf(b, sizeof b, "%d dBm  %d%%", a->rssi, q);
  u8g2.drawStr(2, 22, "Signal"); u8g2.drawStr(46, 22, b); uiSignal(112, 15, a->rssi);
  snprintf(b, sizeof b, "%d  (%d MHz)", a->channel, 2407 + 5 * a->channel);
  u8g2.drawStr(2, 30, "Channel"); u8g2.drawStr(46, 30, b);
  u8g2.drawStr(2, 38, "Security"); u8g2.drawStr(46, 38, netEncName(a->enc));
  if (a->enc) drawLock(46 + u8g2.getStrWidth(netEncName(a->enc)) + 3, 32);
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", a->bssid[0], a->bssid[1], a->bssid[2], a->bssid[3], a->bssid[4], a->bssid[5]);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 45, "BSSID"); u8g2.drawStr(46, 45, b);

  const char* names[2]; int n = infoButtons(a, names);
  if (infoBtn >= n) infoBtn = 0;
  springTo(infoBtnX, infoBtnV, (float)infoBtn, 320, 26);
  int bw = n == 1 ? 80 : 58;
  int x0 = n == 1 ? 24 : 4;
  u8g2.setFont(u8g2_font_helvB08_tr);
  int hx = x0 + (int)roundf(infoBtnX * (bw + 4));
  u8g2.drawRBox(hx, 50, bw, 13, 3);
  for (int i = 0; i < n; i++) {
    int x = x0 + i * (bw + 4);
    if (fabsf(infoBtnX - i) > 0.5f) u8g2.drawRFrame(x, 50, bw, 13, 3);
    u8g2.setDrawColor(fabsf(infoBtnX - i) < 0.5f ? 0 : 1);
    u8g2.drawStr(x + (bw - u8g2.getStrWidth(names[i])) / 2, 60, names[i]);
    u8g2.setDrawColor(1);
  }
  if (list.hold > 0) uiHoldShow(list.hold, "Hold A: Connect");
  u8g2.sendBuffer();
}

static void infoInput() {
  const NetAP* a = netScanResult(infoIdx);
  if (!a) return;
  const char* names[2]; int n = infoButtons(a, names);
  if (keyPressed(BTN_LEFT) && infoBtn > 0) { infoBtn--; audioEvent(SND_NAV); }
  if (keyPressed(BTN_RIGHT) && infoBtn < n - 1) { infoBtn++; audioEvent(SND_NAV); }
  uint32_t h = keyHeldMs(BTN_A);
  list.hold = h > 150 ? min(1.0f, (h - 150) / 750.0f) : 0;
  if (h >= 900) { keyConsume(BTN_A); list.hold = 0; audioEvent(SND_SELECT); startConnect(a->ssid, true); return; }
  if (keyTapped(BTN_A)) {
    if (!strcmp(names[infoBtn], "Connect")) { audioEvent(SND_SELECT); startConnect(a->ssid, true); }
    else if (!strcmp(names[infoBtn], "Disconnect")) {
      if (uiConfirm("Disconnect", a->ssid)) { netDisconnect(); uiToast("Disconnected", ICON_WIFI); }
    } else if (!strcmp(names[infoBtn], "Forget")) {
      if (uiConfirm("Forget network?", a->ssid, "Password will be deleted")) {
        netSavedForget(a->ssid);
        ((NetAP*)a)->saved = false;
        uiToast("Forgotten", ICON_WIFI);
      }
    }
  }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); list.hold = 0; go(W_LIST); }
}

// ═════════════════════════════════════════════════════════════════════════════
static void drawConnecting() {
  u8g2.clearBuffer();
  // антена: хвилі розходяться від точки
  int cx = 64, cy = 30;
  float t = (millis() % 1200) / 1200.0f;
  for (int k = 0; k < 3; k++) {
    float r = fmodf(t + k / 3.0f, 1.0f) * 18 + 3;
    if (r < 20) {
      u8g2.drawCircle(cx, cy, (int)r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
    }
  }
  u8g2.drawDisc(cx, cy, 2);
  u8g2.setFont(u8g2_font_6x10_tf);
  uiCenterStr(44, "Connecting");
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.setFont(u8g2_font_5x8_t_cyrillic);
  uiCenterStr(53, target);
  float p = min(1.0f, (millis() - netConnectStartedMs()) / 15000.0f);
  uiBar(14, 57, 100, 6, easeOutCubic(p));
  u8g2.sendBuffer();
}

static void drawResult() {
  u8g2.clearBuffer();
  float t = min(1.0f, (millis() - stT) / 500.0f);
  int cx = 64, cy = 24;
  // коло малюється «пером», потім галочка або хрестик
  float a = easeOutCubic(t) * 6.283f;
  for (float x = 0; x < a; x += 0.08f) u8g2.drawPixel(cx + (int)roundf(cosf(x - 1.57f) * 14), cy + (int)roundf(sinf(x - 1.57f) * 14));
  if (t >= 1.0f) {
    float t2 = min(1.0f, (millis() - stT - 500) / 300.0f);
    if (lastOk) {
      int x1 = cx - 7, y1 = cy, x2 = cx - 2, y2 = cy + 5, x3 = cx + 8, y3 = cy - 6;
      float s1 = min(1.0f, t2 * 2), s2 = max(0.0f, t2 * 2 - 1);
      u8g2.drawLine(x1, y1, x1 + (int)((x2 - x1) * s1), y1 + (int)((y2 - y1) * s1));
      u8g2.drawLine(x1, y1 + 1, x1 + (int)((x2 - x1) * s1), y1 + 1 + (int)((y2 - y1) * s1));
      if (s2 > 0) {
        u8g2.drawLine(x2, y2, x2 + (int)((x3 - x2) * s2), y2 + (int)((y3 - y2) * s2));
        u8g2.drawLine(x2, y2 + 1, x2 + (int)((x3 - x2) * s2), y2 + 1 + (int)((y3 - y2) * s2));
      }
    } else {
      int d = (int)(6 * t2);
      u8g2.drawLine(cx - d, cy - d, cx + d, cy + d); u8g2.drawLine(cx - d + 1, cy - d, cx + d + 1, cy + d);
      u8g2.drawLine(cx + d, cy - d, cx - d, cy + d); u8g2.drawLine(cx + d + 1, cy - d, cx - d + 1, cy + d);
    }
  }
  u8g2.setFont(u8g2_font_6x10_tf);
  uiCenterStr(50, lastOk ? "Connected" : netFailText());
  u8g2.setFont(u8g2_font_4x6_tf);
  if (lastOk) uiCenterStr(60, netIp().c_str());
  else uiCenterStr(60, netFail() == NETF_WRONG_PASS ? "A: try again   B: back" : "A: retry   B: back");
  u8g2.sendBuffer();
}

static void drawStatus() {
  u8g2.clearBuffer();
  bool sta = netState() == NET_CONNECTED, ap = netApOn();
  if (statusPage == 0 && !sta) statusPage = 1;
  if (statusPage == 1 && !ap) statusPage = 0;
  char b[48];
  if (statusPage == 0) {
    uiHeader(netSsid(), ICON_WIFI);
    // рядок 1: підказка ліворуч, сила сигналу праворуч; далі IP великим; кнопка внизу — без накладань
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(2, 20, "Web menu in a browser:");
    snprintf(b, sizeof b, "%d", netRssi());
    u8g2.drawStr(112 - u8g2.getStrWidth(b), 20, b);
    uiSignal(115, 13, netRssi());
    u8g2.setFont(u8g2_font_7x13B_tf);
    String ip = netIp();
    uiCenterStr(34, ip.c_str());
    u8g2.setFont(u8g2_font_5x7_tf);
    extern const char* mdnsName(); snprintf(b, sizeof b, "or %s", mdnsName()); uiCenterStr(44, b);
  } else {
    uiHeader("Hotspot", ICON_RADIO);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(2, 21, "Name"); u8g2.drawStr(34, 21, vs.apSsid);
    u8g2.drawStr(2, 30, "Pass"); u8g2.drawStr(34, 30, strlen(vs.apPass) ? vs.apPass : "(open)");
    u8g2.drawStr(2, 39, "Web"); snprintf(b, sizeof b, "http://%s", netApIp().c_str()); u8g2.drawStr(34, 39, b);
    snprintf(b, sizeof b, "%d device(s) connected", netApClients());
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(2, 47, b);
  }
  // кнопка внизу
  const char* btnText = statusPage == 0 ? "Disconnect" : "Turn off";
  u8g2.setFont(u8g2_font_helvB08_tr);
  int w = u8g2.getStrWidth(btnText) + 18;
  uiButton(64 - w / 2, 51, w, 13, btnText, true, keyDown(BTN_A));
  if (sta && ap) {   // дві сторінки (Wi-Fi / точка доступу): ←/→, поточна — заповнена
    for (int p = 0; p < 2; p++) { int x = 4 + p * 7; if (p == statusPage) u8g2.drawBox(x, 56, 4, 4); else u8g2.drawFrame(x, 56, 4, 4); }
  }
  u8g2.sendBuffer();
}

static void statusInput() {
  bool sta = netState() == NET_CONNECTED, ap = netApOn();
  if (sta && ap && (keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT))) { statusPage ^= 1; audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) {
    if (statusPage == 0 && sta) {
      if (uiConfirm("Disconnect", netSsid())) { netDisconnect(); audioEvent(SND_TOGGLE_OFF); uiToast("Disconnected", ICON_WIFI); }
    } else if (statusPage == 1 && ap) {
      netApStop(); audioEvent(SND_TOGGLE_OFF); uiToast("Hotspot is off", ICON_RADIO);
    }
    if (netState() != NET_CONNECTED && !netApOn()) go(W_MAIN);
  }
  if (!sta && !ap) go(W_MAIN);
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); go(W_MAIN); }
}

// ═════════════════════════════════════════════════════════════════════════════
void appWifiEnter() {
  st = W_MAIN; stT = millis(); focus = 1;
  fx = 10; fy = 27; fw = 108; fh = 15; fvx = fvy = fvw = fvh = 0;
  knobWifi = netRadioOn() ? 1 : 0; knobAp = netApOn() ? 1 : 0;
  keyConsumeAll();
}

void appWifiRun() {
  if (navJustEntered()) appWifiEnter();
  if (st == W_SCAN || netState() == NET_CONNECTING) mood(128, 176, 6); else if (netState() == NET_CONNECTED) mood(100, 140, 28);
  switch (st) {
    case W_MAIN: mainInput(); if (st == W_MAIN) drawMain(); break;
    case W_SCAN:
      if (keyPressed(BTN_B)) { audioEvent(SND_BACK); go(W_MAIN); break; }
      if (!netScanning() && millis() - stT > 1400) { list.idx = 0; list.cur = 0; list.scroll = 0; audioEvent(SND_NOTIFY); go(W_LIST); }
      drawScan();
      break;
    case W_LIST: listInput(); if (st == W_LIST) drawList(); break;
    case W_INFO: infoInput(); if (st == W_INFO) drawInfo(); break;
    case W_KB: {
      KbResult r = kbRun();
      if (r == KB_DONE) { netConnect(target, pass); go(W_CONNECTING); }
      else if (r == KB_CANCEL) go(W_LIST);
      break;
    }
    case W_CONNECTING:
      if (keyPressed(BTN_B)) { netDisconnect(); audioEvent(SND_BACK); go(W_LIST); break; }
      if (netState() == NET_CONNECTED) { lastOk = true; audioEvent(SND_SUCCESS); go(W_RESULT); }
      else if (netState() == NET_FAILED) {
        lastOk = false; audioEvent(SND_ERROR);
        // збережений пароль лишаємо: «неправильний пароль» буває і через слабкий сигнал
        go(W_RESULT);
      }
      drawConnecting();
      break;
    case W_RESULT:
      if (lastOk) {
        if (millis() - stT > 1800 || keyPressed(BTN_A) || keyPressed(BTN_B)) { statusPage = 0; go(W_STATUS); }
      } else {
        if (keyPressed(BTN_A)) {
          if (netFail() == NETF_WRONG_PASS) startConnect(target, true, true);
          else { netConnect(target, pass[0] ? pass : nullptr); go(W_CONNECTING); }
        }
        if (keyPressed(BTN_B)) go(W_LIST);
      }
      if (st == W_RESULT) drawResult();
      break;
    case W_STATUS: statusInput(); if (st == W_STATUS) drawStatus(); break;
  }
}
