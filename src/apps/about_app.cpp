// GameOS — «Про систему»
// ←/→ — сторінки: стара картинка GameOS, 3D-модель приставки, автор, що всередині, пристрій, мережа, кнопки, титри.
// На моделі: ↑/↓ — нахил, A — розкрутити.
// Пасхалки: код Konami (↑↑↓↓←→←→ B A) — секретний екран;
//           7 разів A на першій сторінці — режим розробника.
#include "../voltix.h"
#include "../system/net.h"
#include <WiFi.h>

#include "../system/boot_logo.h"

static int page = 0; static float pageX = 0, pageV = 0;
static const int PAGES = 8;
static int tapCount = 0; static uint32_t tapT = 0;
static uint8_t konami[10]; static int kIdx = 0;
static bool matrix = false; static uint32_t enterT = 0, pageT = 0;

// Бітмап із перевіркою меж (сторінки їдуть за край; у U8g2 x<0 «загортається»)
static void blit(int x, int y, int w, int h, const uint8_t* bits, uint8_t color) {
  u8g2.setDrawColor(color);
  int st = (w + 7) / 8;
  for (int yy = 0; yy < h; yy++) {
    int py = y + yy; if (py < 0 || py > 63) continue;
    for (int xx = 0; xx < w; xx++) {
      int px = x + xx; if (px < 0 || px > 127) continue;
      if (pgm_read_byte(bits + yy * st + xx / 8) >> (xx & 7) & 1) u8g2.drawPixel(px, py);
    }
  }
  u8g2.setDrawColor(1);
}
static bool vis(int ox) { return ox > -128 && ox < 128; }
static void title(int ox, const char* t) {
  u8g2.setFont(UI_FONT); if (ox + 3 >= 0) uiDrawUTF8(ox + 3, 9, t);
  int x0 = max(0, ox), x1 = min(127, ox + 127); if (x1 > x0) u8g2.drawHLine(x0, 11, x1 - x0);
}

// ── 1. Стара картинка GameOS: білий екран, курсивний напис, відблиск ────────
static void pageLogo(int ox) {
  float t = (millis() - enterT) / 1000.0f;
  int x0 = max(0, ox), x1 = min(128, ox + 128);
  if (x1 > x0) u8g2.drawBox(x0, 0, x1 - x0, 60);
  float in = easeOutCubic(min(1.0f, t / 0.5f));
  int lx = ox + 7 + (int)((1 - in) * 120);
  blit(lx, 12, GOS_BIGLOGO_W, GOS_BIGLOGO_H, GOS_BIGLOGO, 0);
  // відблиск раз на 2.5 с
  float g = fmodf(t, 2.5f) / 0.45f;
  if (g < 1 && t > 0.5f) {
    int gx = ox + 2 + (int)(g * 124);
    for (int w = 0; w < 3; w++) { int a = gx + w + 5, b = gx + w; if (a >= 0 && a < 128 && b >= 0 && b < 128) u8g2.drawLine(a, 11, b, 23); }
  }
  u8g2.setDrawColor(0);
  int ul = (int)(easeOutCubic(constrain((t - 0.3f) / 0.5f, 0.0f, 1.0f)) * 100);
  for (int x = 64 - ul / 2; x < 64 + ul / 2; x++) if (ox + x - 64 + 64 >= 0 && ox + x < 128 && ox + x >= 0) u8g2.drawPixel(ox + x, 27);
  u8g2.setFont(u8g2_font_helvB08_tr);
  const char* v = "V" VOLTIX_VERSION;
  int vx = ox + 64 - u8g2.getStrWidth(v) / 2;
  if (vx >= 0 && vx < 110) u8g2.drawStr(vx, 41, v);
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* l = vs.devMode ? "developer mode on" : "handheld console OS";
  int lx2 = ox + 64 - u8g2.getStrWidth(l) / 2;
  if (lx2 >= 0 && lx2 < 100) u8g2.drawStr(lx2, 53, l);
  u8g2.setDrawColor(1);
}

// ── Модель приставки: дротяна коробка, що крутиться; задні ребра — крапками ──
static float yaw = 0, spin = 1, pitch = 0.2f, pitchT = 0.2f;
static void pageModel(int ox) {
  yaw += uiDt() * spin; if (yaw > 6.2832f) yaw -= 6.2832f; animTo(spin, 1, 0.02f); animTo(pitch, pitchT, 0.15f);
  if (ox <= -100 || ox >= 100) return;
  float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), grow = easeOutBack(min(1.0f, (millis() - pageT) / 500.0f));
  struct P { int x, y; };
  auto prj = [&](float x, float y, float z) { float X = x * cy + z * sy, Z = -x * sy + z * cy, Y = y * cp - Z * sp; Z = y * sp + Z * cp; float k = 260 / (260 + Z) * grow; return P{ox + 64 + (int)roundf(X * k), 24 + (int)roundf(Y * k)}; };
  auto ln = [&](P a, P b, bool dots) {
    u8g2.setClipWindow(max(0, ox), 0, min(128, ox + 128), 60);
    int n = max(1, max(abs(a.x - b.x), abs(a.y - b.y)));
    for (int i = 0; i <= n; i++) { if (dots && i % 3) continue; int x = a.x + (b.x - a.x) * i / n, y = a.y + (b.y - a.y) * i / n; if (x >= 0 && x < 128 && y >= 0 && y < 60) u8g2.drawPixel(x, y); }
    u8g2.setMaxClipWindow();
  };
  bool front = cy * cp > 0;                                            // яким боком повернута до нас
  const float W = 38, H = 18, D = 5; static const int8_t C[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  auto quad = [&](float x0, float y0, float x1, float y1, float z, bool dots) { P q[4] = {prj(x0, y0, z), prj(x1, y0, z), prj(x1, y1, z), prj(x0, y1, z)}; for (int i = 0; i < 4; i++) ln(q[i], q[(i + 1) & 3], dots); };
  quad(-W, -H, W, H, -D, !front); quad(-W, -H, W, H, D, front);
  for (auto& c : C) ln(prj(c[0] * W, c[1] * H, -D), prj(c[0] * W, c[1] * H, D), false);
  if (front) {                                                         // екран із хвилею, хрестовина, дві кнопки
    quad(-17, -13, 17, 5, -D, false);
    P o = prj(-15, 0, -D); for (int i = 1; i <= 15; i++) { P n = prj(-16 + i * 2, -4 + sinf(i * 0.7f + millis() / 180.0f) * 5, -D); if (i > 1) ln(o, n, false); o = n; }
    ln(prj(-27, -9, -D), prj(-27, 3, -D), false); ln(prj(-33, -3, -D), prj(-21, -3, -D), false);
    quad(21, -1, 26, 4, -D, false); quad(29, -7, 34, -2, -D, false);
  } else { quad(-30, -12, 30, 12, D, false); quad(-6, -3, 6, 3, D, false); }   // позаду — батарея
  u8g2.setFont(u8g2_font_4x6_tf); const char* t = "^v: tilt   A: spin"; int x = ox + 64 - u8g2.getStrWidth(t) / 2; if (x >= 0 && x < 60 && fabsf(pitch) < 0.32f) { u8g2.setDrawColor(0); u8g2.drawBox(x - 2, 52, u8g2.getStrWidth(t) + 4, 7); u8g2.setDrawColor(1); u8g2.drawStr(x, 58, t); }
}

// ── 2. By voltimeter: підпис «пишеться» пером, навколо — блискавки ────────────
static void pageAuthor(int ox) {
  float t = (millis() - pageT) / 1000.0f;
  u8g2.setFont(u8g2_font_4x6_tf);
  if (ox + 44 >= 0) u8g2.drawStr(ox + 44, 14, "created by");
  u8g2.setFont(u8g2_font_helvB10_tr);
  const char* name = "voltimeter";
  int w = u8g2.getStrWidth(name), nx = ox + 64 - w / 2;
  float wr = constrain(t / 1.1f, 0.0f, 1.0f);          // перо проходить зліва направо
  int cut = nx + (int)(wr * (w + 2));
  if (cut > 0 && nx < 128) {
    u8g2.setClipWindow(max(0, nx), 18, min(127, cut), 34);
    if (nx >= 0) u8g2.drawStr(nx, 31, name);
    else { /* частково за краєм — не малюємо, щоб не «загорталось» */ }
    u8g2.setMaxClipWindow();
  }
  if (wr < 1 && cut >= 0 && cut < 126) { u8g2.drawLine(cut, 31, cut + 4, 22); u8g2.drawPixel(cut, 32); }   // перо
  // хвиляста лінія-підпис під іменем
  if (wr >= 1) for (int x = 0; x < w; x++) {
    int px = nx + x, py = 35 + (int)roundf(sinf(x * 0.35f + t * 6) * 1.2f);
    if (px >= 0 && px < 128) u8g2.drawPixel(px, py);
  }
  // дві блискавки по боках «б'ють» по черзі
  for (int k = 0; k < 2; k++) {
    int bx = ox + (k ? 112 : 6), by = 18;
    if (bx < 0 || bx > 118) continue;
    bool on = ((millis() / 350) + k) % 3 != 0;
    if (on) { u8g2.drawLine(bx + 5, by, bx, by + 7); u8g2.drawLine(bx, by + 7, bx + 6, by + 7); u8g2.drawLine(bx + 6, by + 7, bx + 1, by + 15); }
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* l1 = "Voltix console & GameOS";
  int lx = ox + 64 - u8g2.getStrWidth(l1) / 2;
  if (lx >= 0 && lx < 100) u8g2.drawStr(lx, 47, l1);
  const char* l2 = "designed, drawn & built";
  lx = ox + 64 - u8g2.getStrWidth(l2) / 2;
  if (lx >= 0 && lx < 100) u8g2.drawStr(lx, 55, l2);
}

// ── 3. Що всередині: сітка іконок, що по черзі підстрибують ─────────────────
static void pageFeatures(int ox) {
  title(ox, "What's inside");
  static const uint8_t* const IC[8] = {ICON_GAMES, ICON_WIFI, ICON_BT, ICON_REMOTE, ICON_FOLDER, ICON_CHAT, ICON_MUSIC, ICON_APPS};
  static const char* const NM[8] = {"Games", "Wi-Fi", "BT", "IR", "Files", "AI", "Music", "Apps"};
  float t = (millis() - pageT) / 1000.0f;
  u8g2.setFont(u8g2_font_4x6_tf);
  for (int i = 0; i < 8; i++) {
    int cx = ox + 16 + (i % 4) * 32, cy = 14 + (i / 4) * 24;
    int hop = ((int)(t * 4) % 8 == i) ? -2 : 0;
    if (cx - 8 < 0 || cx + 8 > 127) continue;
    u8g2.drawXBM(cx - 8, cy + hop, 16, 16, IC[i]);
    u8g2.drawStr(cx - u8g2.getStrWidth(NM[i]) / 2, cy + 22, NM[i]);
  }
}

static void row(int ox, int y, const char* k, const char* v) {
  if (ox + 3 < 0) return;
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(ox + 3, y, k);
  u8g2.setFont(u8g2_font_5x7_tf); uiTextFit(ox + 40, y, v, 86);
}

static void pageDevice(int ox) {
  char b[40];
  title(ox, "Device");
#if defined(BOARD_ULTRA)
  const char* chip = "ESP32-S3";
#else
  const char* chip = "ESP32";
#endif
  snprintf(b, sizeof b, "%s, %u MHz", chip, (unsigned)ESP.getCpuFreqMHz()); row(ox, 20, "CPU", b);
  snprintf(b, sizeof b, "%uK free / %uK", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getHeapSize() / 1024)); row(ox, 28, "RAM", b);
  snprintf(b, sizeof b, "%u MB, files %uK", (unsigned)(ESP.getFlashChipSize() >> 20), (unsigned)(LittleFS.totalBytes() / 1024)); row(ox, 36, "Flash", b);
  uint32_t up = millis() / 1000;
  snprintf(b, sizeof b, "%uh %02um %02us", up / 3600, (up / 60) % 60, up % 60); row(ox, 44, "Uptime", b);
  snprintf(b, sizeof b, "%.2f V, %.0f C", readBattery(), temperatureRead()); row(ox, 52, "Power", b);
}

static void pageNet(int ox) {
  char b[40];
  title(ox, "Network");
  NetState s = netState();
  row(ox, 20, "Wi-Fi", s == NET_CONNECTED ? netSsid() : netRadioOn() ? "on, not connected" : "off");
  row(ox, 28, "IP", s == NET_CONNECTED ? netIp().c_str() : "-");
  row(ox, 36, "Hotspot", netApOn() ? netApIp().c_str() : "off");
  row(ox, 44, "Web", netWebReady() ? "gameos.local" : "-");
  uint8_t m[6]; WiFi.macAddress(m);
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); row(ox, 52, "MAC", b);
}

// ── Кнопки: намальована приставка, кнопки по черзі «натискаються» ───────────
static void pageKeys(int ox) {
  title(ox, "Controls");
  if (ox < 0 || ox > 60) return;
  int x = ox + 3, y = 15;
  int k = (millis() / 500) % 6;                // 0..5: ↑ ↓ ← → A B
  u8g2.drawRFrame(x, y, 52, 34, 5);
  u8g2.drawFrame(x + 14, y + 4, 24, 13);       // екран
  u8g2.drawBox(x + 16, y + 6, 8, 2);
  // хрестовина
  int dx = x + 9, dy = y + 24;
  u8g2.drawFrame(dx - 2, dy - 6, 5, 13); u8g2.drawFrame(dx - 6, dy - 2, 13, 5);
  if (k == 0) u8g2.drawBox(dx - 1, dy - 5, 3, 4);
  if (k == 1) u8g2.drawBox(dx - 1, dy + 2, 3, 4);
  if (k == 2) u8g2.drawBox(dx - 5, dy - 1, 4, 3);
  if (k == 3) u8g2.drawBox(dx + 2, dy - 1, 4, 3);
  if (k == 4) u8g2.drawDisc(x + 43, y + 22, 3); else u8g2.drawCircle(x + 43, y + 22, 3);
  if (k == 5) u8g2.drawDisc(x + 36, y + 27, 3); else u8g2.drawCircle(x + 36, y + 27, 3);
  static const char* const D[6] = {"Up: top panel", "Down: next item", "Left: back, less", "Right: open, more", "A: select", "B: back, hold=quit"};
  u8g2.setFont(u8g2_font_4x6_tf);
  // підказка до «натиснутої» кнопки — праворуч, переноситься на 2 рядки
  const char* d = D[k]; const char* c = strchr(d, ':');
  char a[12]; int n = c ? c - d : 0; strlcpy(a, d, n + 1);
  u8g2.drawStr(x + 57, 24, a);
  if (c) uiTextFit(x + 57, 33, c + 2, 64);
  u8g2.drawStr(x, 58, "Boot+B recovery  L+R BIOS");
}

// Титри: їдуть угору по колу, краї тануть
static void pageThanks(int ox) {
  static const char* const L[] = {"*GameOS", "voltimeter", "", "*Games", "Snake, Pong, Space,", "Arkanoid, Flappy, Tanks", "made for Voltix", "Hopper: OBONO (Arduboy)", "Snake title: MissSnake", "",
#if HAS_ARDUBOY
    "*Arduboy cartridge", "ATmega32U4 with tiny kernel", "",
#endif
    "*Libraries", "U8g2, NimBLE-Arduino,", "IRremoteESP8266, ArduinoJson,", "Lua 5.4, LittleFS, QRCode", "", "*Data", "Open-Meteo, NBU, Wikipedia", "FrequencyWords, Pollinations", "", "Thank you for playing!", "", ""};
  const int N = sizeof L / sizeof L[0], STEP = 9;
  if (abs(ox) < 100) {
    float off = fmodf((millis() - pageT) / 55.0f, N * STEP) - 40;
    for (int i = 0; i < N; i++) {
      int y = 14 + (int)(i * STEP - off); if (y < 12) y += N * STEP; if (y > 64 || !*L[i]) continue;
      bool h = L[i][0] == '*'; const char* t = L[i] + h;
      u8g2.setFont(h ? UI_FONT : u8g2_font_5x7_tf); int w = u8g2.getStrWidth(t), x = ox + 64 - w / 2; if (x < 0 || x > 127) continue;
      u8g2.setClipWindow(0, 13, 128, 59); u8g2.drawStr(x, y, t);
      if (h) { u8g2.drawHLine(max(0, x - 12), min(58, y - 4), 8); if (x + w + 3 < 120) u8g2.drawHLine(x + w + 3, min(58, y - 4), 8); }
      u8g2.setMaxClipWindow();
    }
    u8g2.setDrawColor(0); for (int y : {13, 14, 57, 58}) for (int x = y & 1; x < 128; x += 2) u8g2.drawPixel(x, y); u8g2.setDrawColor(1);
  }
  title(ox, "Credits");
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
  if (navJustEntered()) { page = 0; pageX = 0; enterT = pageT = millis(); kIdx = 0; matrix = false; tapCount = 0; }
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
    if (keyPressed(BTN_RIGHT) && page < PAGES - 1) { page++; pageT = millis(); audioEvent(SND_NAV); }
    if (keyPressed(BTN_LEFT) && page > 0) { page--; pageT = millis(); audioEvent(SND_NAV); }
  }
  if (keyPressed(BTN_B) && kIdx != 9) { audioEvent(SND_BACK); navBack(); return; }
  if (page == 1 && kIdx < 3) {
    if (keyPressed(BTN_A)) { spin = min(spin + 7, 22.0f); audioEvent(SND_NAV); }
    if (keyDown(BTN_UP)) pitchT = min(pitchT + uiDt() * 1.6f, 0.5f);
    if (keyDown(BTN_DOWN)) pitchT = max(pitchT - uiDt() * 1.6f, -0.5f);
  }
  if (page == 0 && keyPressed(BTN_A)) {
    if (millis() - tapT > 1500) tapCount = 0;
    tapT = millis();
    if (++tapCount >= 7 && !vs.devMode) { vs.devMode = true; settingsSave(); uiToast("You are a developer!", ICON_CHIP, 2200); audioEvent(SND_SUCCESS); }
    else if (tapCount >= 3 && !vs.devMode) { char b[32]; snprintf(b, sizeof b, "%d more taps", 7 - tapCount); uiToast(b, nullptr, 700); }
  }
  springTo(pageX, pageV, (float)page, 260, 24);
  if (fabsf(pageX - page) < 0.012f && fabsf(pageV) < 0.2f) { pageX = page; pageV = 0; }   // інакше край сусідньої сторінки світиться крапками
  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  for (int p = 0; p < PAGES; p++) {
    int ox = uiPageX(p, pageX);
    if (ox <= -128 || ox >= 128) continue;
    switch (p) { case 0: pageLogo(ox); break; case 1: pageModel(ox); break; case 2: pageAuthor(ox); break; case 3: pageFeatures(ox); break;
                 case 4: pageDevice(ox); break; case 5: pageNet(ox); break; case 6: pageKeys(ox); break; case 7: pageThanks(ox); break; }
  }
  u8g2.setDrawColor(0); u8g2.drawBox(64 - PAGES * 3 - 2, 60, PAGES * 6 + 3, 4); u8g2.setDrawColor(1);
  for (int p = 0; p < PAGES; p++) { int x = 64 - PAGES * 3 + p * 6; if (p == page) u8g2.drawBox(x, 61, 3, 3); else u8g2.drawPixel(x + 1, 62); }
  u8g2.sendBuffer();
}
