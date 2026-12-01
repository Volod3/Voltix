// Voltix — «Про систему»
// ←/→ — сторінки: логотип, пристрій, мережа, кнопки, подяки. B — назад.
// Пасхалки: код Konami (↑↑↓↓←→←→ B A) — секретний екран;
//           7 разів A на першій сторінці — режим розробника.
#include "../voltix.h"
#include "../system/net.h"
#include <WiFi.h>

static int page = 0; static float pageX = 0, pageV = 0;
static const int PAGES = 5;
static int tapCount = 0; static uint32_t tapT = 0;
static uint8_t konami[10]; static int kIdx = 0;
static bool matrix = false; static uint32_t enterT = 0;

// ── логотип: блискавка з іскрами + напис із відблиском ───────────────────────
static void drawBolt(int x, int y, float glow) {
  // зигзаг блискавки, заповнений
  u8g2.drawTriangle(x + 10, y, x + 2, y + 16, x + 9, y + 15);
  u8g2.drawTriangle(x + 9, y + 12, x + 15, y + 12, x + 4, y + 30);
  u8g2.drawTriangle(x + 9, y + 12, x + 4, y + 16, x + 15, y + 12);
  // іскри по контуру
  uint32_t now = millis();
  for (int k = 0; k < 4; k++) {
    uint32_t ph = (now / 70 + k * 7) % 20;
    if (ph < 6 && glow > 0.5f) {
      int sx = x + (k & 1 ? 18 : -2), sy = y + 4 + k * 7;
      u8g2.drawLine(sx, sy, sx + (k & 1 ? 3 : -3), sy - 2);
      u8g2.drawPixel(sx + (k & 1 ? 4 : -4), sy + 1);
    }
  }
}

static void pageLogo(int ox) {
  float t = (millis() - enterT) / 1000.0f;
  float in = easeOutBack(min(1.0f, t / 0.6f));
  drawBolt(ox + 10, 12 + (int)((1 - in) * -40), in);
  u8g2.setFont(u8g2_font_logisoso18_tr);
  const char* name = "GAMEOS";
  int x = ox + 34;
  // літери «падають» по черзі
  for (int i = 0; name[i]; i++) {
    float li = easeOutBack(constrain((t - 0.15f - i * 0.07f) / 0.4f, 0.0f, 1.0f));
    char c[2] = {name[i], 0};
    int y = 34 - (int)((1 - li) * 30);
    if (li > 0) u8g2.drawStr(x, y, c);
    x += u8g2.getStrWidth(c) + 1;
  }
  // відблиск, що пробігає по напису раз на 3 с
  int ph = (int)(fmodf(t, 3.0f) * 70) - 20;
  // відблиск: тонкі «прорізи» кольором фону — видно лише на літерах
  if (ph > 0 && ph < 90) { u8g2.setDrawColor(0); u8g2.drawLine(ox + 34 + ph, 34, ox + 40 + ph, 14); u8g2.drawLine(ox + 37 + ph, 34, ox + 43 + ph, 14); u8g2.setDrawColor(1); }
  u8g2.setFont(u8g2_font_5x7_tf);
  char v[32]; snprintf(v, sizeof v, "v%s  by voltimeter", VOLTIX_VERSION);
  u8g2.drawStr(ox + 34, 46, v);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(ox + 34, 56, vs.devMode ? "developer mode on" : "handheld console OS");
}

static void row(int ox, int y, const char* k, const char* v) {
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(ox + 3, y, k);
  u8g2.setFont(u8g2_font_5x7_tf); uiTextFit(ox + 44, y, v, 82);
}

static void pageDevice(int ox) {
  char b[40];
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(ox + 3, 9, "Device");
  snprintf(b, sizeof b, "ESP32 @ %u MHz", (unsigned)ESP.getCpuFreqMHz()); row(ox, 18, "CPU", b);
  snprintf(b, sizeof b, "%uK free / %uK", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getHeapSize() / 1024)); row(ox, 26, "RAM", b);
  snprintf(b, sizeof b, "%u MB", (unsigned)(ESP.getFlashChipSize() >> 20)); row(ox, 34, "Flash", b);
  snprintf(b, sizeof b, "%uK / %uK", (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024)); row(ox, 42, "Files", b);
  uint32_t up = millis() / 1000;
  snprintf(b, sizeof b, "%uh %02um %02us", up / 3600, (up / 60) % 60, up % 60); row(ox, 50, "Uptime", b);
  snprintf(b, sizeof b, "%u fps  %.0fC", u8g2.fps(), temperatureRead()); row(ox, 58, "Screen", b);
}

static void pageNet(int ox) {
  char b[40];
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(ox + 3, 9, "Network");
  NetState s = netState();
  row(ox, 18, "Wi-Fi", s == NET_CONNECTED ? netSsid() : netRadioOn() ? "on, not connected" : "off");
  row(ox, 26, "IP", s == NET_CONNECTED ? netIp().c_str() : "-");
  row(ox, 34, "Hotspot", netApOn() ? netApIp().c_str() : "off");
  row(ox, 42, "Web", netWebReady() ? "http://gameos.local" : "-");
  uint8_t m[6]; WiFi.macAddress(m);
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); row(ox, 50, "MAC", b);
}

static void pageKeys(int ox) {
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(ox + 3, 9, "Controls");
  row(ox, 18, "A", "select / action");
  row(ox, 26, "B", "back (hold=quit)");
  row(ox, 34, "Arrows", "move (hold=fast)");
  row(ox, 42, "Menu UP", "quick settings");
  row(ox, 50, "A + B", "exit any game");
  row(ox, 58, "Boot + B", "recovery menu");
}

static void pageThanks(int ox) {
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(ox + 3, 9, "Thanks");
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(ox + 3, 20, "Made in Ukraine");
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(ox + 3, 30, "Games ported from Arduboy:");
  u8g2.drawStr(ox + 3, 37, "MissSnake, Hopper (OBONO),");
  u8g2.drawStr(ox + 3, 44, "FloatyBall. Libraries: U8g2,");
  u8g2.drawStr(ox + 3, 51, "IRremoteESP8266, ArduinoJson,");
  u8g2.drawStr(ox + 3, 58, "Open-Meteo, NBU API.");
  // прапор у куті: дві смуги, що «мають»
  for (int x = 0; x < 20; x++) {
    int w = (int)roundf(sinf(x * 0.5f - millis() / 180.0f) * 1.2f);
    u8g2.drawVLine(ox + 104 + x, 12 + w, 5);
    for (int y = 17; y < 22; y += 2) u8g2.drawPixel(ox + 104 + x, y + w + (x & 1));
  }
}

// ── секретний екран: «цифровий дощ» ──────────────────────────────────────────
static void drawMatrix() {
  static int8_t head[21]; static uint8_t spd[21]; static bool init = false;
  if (!init) { for (int i = 0; i < 21; i++) { head[i] = random(-20, 8); spd[i] = random(1, 4); } init = true; }
  static uint32_t stepT = 0;
  bool step = millis() - stepT > 60; if (step) stepT = millis();
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_4x6_tf);
  for (int c = 0; c < 21; c++) {
    if (step && (millis() / 60 + c) % spd[c] == 0) { head[c]++; if (head[c] > 14) head[c] = random(-10, 0); }
    for (int k = 0; k < 6; k++) {
      int r = head[c] - k;
      if (r < 0 || r > 10) continue;
      char ch[2] = {(char)('!' + ((c * 7 + r * 13 + millis() / (k ? 400 : 90)) % 90)), 0};
      if (k > 3 && ((c + r) & 1)) continue;          // хвіст рідшає
      u8g2.drawStr(c * 6 + 1, r * 6 + 6, ch);
    }
  }
  u8g2.setDrawColor(0); u8g2.drawBox(30, 26, 68, 12); u8g2.setDrawColor(1);
  u8g2.drawFrame(30, 26, 68, 12);
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(35, 35, "WAKE UP, NEO");
  u8g2.sendBuffer();
}

void appAboutRun() {
  if (navJustEntered()) { page = 0; pageX = 0; enterT = millis(); kIdx = 0; matrix = false; tapCount = 0; }
  if (matrix) {
    setLed(0, (millis() / 4) % 120, 0);
    if (keyPressed(BTN_B) || keyPressed(BTN_A)) { matrix = false; setLed(0, 0, 0); }
    drawMatrix();
    return;
  }
  // код Konami
  static const uint8_t CODE[10] = {BTN_UP, BTN_UP, BTN_DOWN, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_LEFT, BTN_RIGHT, BTN_B, BTN_A};
  for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B})
    if (keyPressed(p)) {
      if (p == CODE[kIdx]) kIdx++; else kIdx = (p == CODE[0]) ? 1 : 0;
      if (kIdx == 10) {
        kIdx = 0; matrix = true; keyConsumeAll();
        if (!vs.eggsFound[0]) { vs.eggsFound[0] = true; settingsSave(); }
        audioPlayRtttl("egg:d=16,o=6,b=200:e,g,e7,c7,d7,g7");
        return;
      }
    }
  bool konamiInProgress = kIdx >= 4;   // на ←/→ всередині коду сторінки не гортаємо
  if (!konamiInProgress) {
    if (keyPressed(BTN_RIGHT) && page < PAGES - 1) { page++; audioEvent(SND_NAV); }
    if (keyPressed(BTN_LEFT) && page > 0) { page--; audioEvent(SND_NAV); }
  }
  if (keyPressed(BTN_B) && kIdx != 9) { audioEvent(SND_BACK); navBack(); return; }
  if (page == 0 && keyPressed(BTN_A)) {
    if (millis() - tapT > 1500) tapCount = 0;
    tapT = millis();
    if (++tapCount >= 7 && !vs.devMode) { vs.devMode = true; settingsSave(); uiToast("You are a developer!", ICON_CHIP, 2200); audioEvent(SND_SUCCESS); }
    else if (tapCount >= 3 && !vs.devMode) { char b[32]; snprintf(b, sizeof b, "%d more taps", 7 - tapCount); uiToast(b, nullptr, 700); }
  }
  springTo(pageX, pageV, (float)page, 260, 24);
  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  for (int p = 0; p < PAGES; p++) {
    int ox = (int)roundf((p - pageX) * 128);
    if (ox <= -128 || ox >= 128) continue;
    switch (p) { case 0: pageLogo(ox); break; case 1: pageDevice(ox); break; case 2: pageNet(ox); break; case 3: pageKeys(ox); break; case 4: pageThanks(ox); break; }
  }
  for (int p = 0; p < PAGES; p++) { int x = 64 - PAGES * 3 + p * 6; if (p == page) u8g2.drawBox(x, 61, 3, 3); else u8g2.drawPixel(x + 1, 62); }
  u8g2.sendBuffer();
}
