// Voltix — головне меню, шторка швидких налаштувань, списки ігор і програм
// ──────────────────────────────────────────────────────────────────────────────
// Головне меню: карусель із 7 векторних іконок (←/→ або ↑/↓ без шторки).
//   ↑ — витягнути шторку (як у телефоні), A — відкрити.
// Шторка: 8 плиток (Wi-Fi, Hotspot, Ліхтар, LED, Звук, Інверсія, Сон, Налаштування)
//   і повзунок яскравості. A — перемкнути, утримати A — відкрити налаштування плитки,
//   B або ↑ з верхнього ряду — сховати.
#include "../voltix.h"
#include "../system/net.h"
#include <time.h>

extern bool invertColors;
void saveSettings();
void setInvert(bool on);   // vmain.cpp

// ═════════════════════════ Векторні іконки ══════════════════════════════════
// Малюються примітивами, тож чіткі в будь-якому розмірі (s — розмір у пікселях).
static void icoGames(int cx, int cy, int s, float t) {
  int w = s, h = s * 6 / 10;
  int x = cx - w / 2, y = cy - h / 2;
  u8g2.drawRFrame(x, y, w, h, h / 3);
  int r = max(1, s / 14);
  // хрестовина
  int dx = x + w / 4, dy = cy;
  u8g2.drawBox(dx - s / 9, dy - r, 2 * (s / 9) + 1, 2 * r + 1);
  u8g2.drawBox(dx - r, dy - s / 9, 2 * r + 1, 2 * (s / 9) + 1);
  // кнопки — одна «блимає» на вибраній іконці
  int bx = x + w * 3 / 4;
  bool blink = t > 0 && ((int)(t * 2.5f) & 1);
  if (blink) u8g2.drawCircle(bx + s / 10, cy - s / 12, r + 1); else u8g2.drawDisc(bx + s / 10, cy - s / 12, r + 1);
  u8g2.drawDisc(bx - s / 10, cy + s / 12, r + 1);
}

static void icoApps(int cx, int cy, int s, float t) {
  int c = s / 3 - 1, g = (s - 3 * c) / 2;
  int x0 = cx - s / 2, y0 = cy - s / 2;
  int hi = t > 0 ? ((int)(t * 3) % 9) : -1;    // по плитці підсвічується по черзі
  for (int i = 0; i < 9; i++) {
    int x = x0 + (i % 3) * (c + g), y = y0 + (i / 3) * (c + g);
    if (i == hi) u8g2.drawRBox(x, y, c, c, max(0, c / 4)); else u8g2.drawRFrame(x, y, c, c, max(0, c / 4));
  }
}

static void icoTools(int cx, int cy, int s, float t) {
  // гайковий ключ по діагоналі; на вибраній іконці трохи «докручує»
  float a = -0.785f + (t > 0 ? sinf(t * 3) * 0.18f : 0);
  float ca = cosf(a), sa = sinf(a);
  float L = s * 0.42f;
  int hx = cx + (int)roundf(ca * L), hy = cy + (int)roundf(sa * L);      // головка
  int ex = cx - (int)roundf(ca * L), ey = cy - (int)roundf(sa * L);      // хвіст
  int th = s >= 20 ? 2 : 1;
  for (int k = -th; k <= th; k++) {
    int ox = (int)roundf(-sa * k * 0.7f), oy = (int)roundf(ca * k * 0.7f);
    u8g2.drawLine(ex + ox, ey + oy, hx + ox, hy + oy);
  }
  int hr = max(2, s / 5);
  u8g2.drawDisc(hx, hy, hr);
  u8g2.drawDisc(ex, ey, max(1, hr - 1));
  // зів ключа — виріз у головці
  u8g2.setDrawColor(0);
  u8g2.drawDisc(hx + (int)roundf(ca * hr * 0.8f), hy + (int)roundf(sa * hr * 0.8f), max(1, hr * 2 / 3));
  u8g2.drawDisc(ex, ey, max(0, hr / 2 - 1));
  u8g2.setDrawColor(1);
}

static void icoWifi(int cx, int cy, int s, float t) {
  int by = cy + s / 3;
  int lit = t > 0 ? ((int)(t * 3) % 4) : 3;    // дуги «добігають» по черзі
  u8g2.drawDisc(cx, by, max(1, s / 12));
  for (int k = 1; k <= 3; k++) {
    if (k > lit && t > 0) continue;
    int r = k * s / 4;
    u8g2.drawCircle(cx, by, r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
    if (s > 20) u8g2.drawCircle(cx, by, r - 1, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  }
}

static void icoGlobe(int cx, int cy, int s, float t) {
  int r = s / 2 - 1;
  u8g2.drawCircle(cx, cy, r);
  u8g2.drawHLine(cx - r, cy, 2 * r + 1);
  u8g2.drawHLine(cx - r * 8 / 10, cy - r / 2, r * 16 / 10 + 1);
  u8g2.drawHLine(cx - r * 8 / 10, cy + r / 2, r * 16 / 10 + 1);
  // меридіан «обертається»
  float ph = t > 0 ? fmodf(t * 0.8f, 1.0f) : 0.25f;
  int ex = (int)(fabsf(cosf(ph * 6.283f)) * r);
  if (ex > 0) u8g2.drawEllipse(cx, cy, ex, r); else u8g2.drawVLine(cx, cy - r, 2 * r + 1);
}

static void icoFiles(int cx, int cy, int s, float t) {
  int w = s, h = s * 3 / 4, x = cx - w / 2, y = cy - h / 2 + 1;
  int open = t > 0 ? (int)((sinf(t * 4) * 0.5f + 0.5f) * s / 8) : 0;
  u8g2.drawRFrame(x, y, w, h, 2);
  u8g2.drawHLine(x + 1, y - 2, w / 3); u8g2.drawLine(x + w / 3, y - 2, x + w / 3 + 2, y);
  u8g2.drawVLine(x, y - 2, 3);
  // аркуш, що визирає з теки
  u8g2.drawFrame(x + w / 5, y + 2 - open, w * 3 / 5, h / 2);
  u8g2.drawHLine(x, y + h / 3, w);
}

static void icoSettings(int cx, int cy, int s, float t) {
  float a0 = t > 0 ? t * 1.2f : 0;
  int R = s / 2 - 1, r = s / 3;
  for (int k = 0; k < 8; k++) {
    float a = a0 + k * 0.785f;
    int x1 = cx + (int)roundf(cosf(a) * r), y1 = cy + (int)roundf(sinf(a) * r);
    int x2 = cx + (int)roundf(cosf(a) * R), y2 = cy + (int)roundf(sinf(a) * R);
    u8g2.drawLine(x1, y1, x2, y2);
    if (s > 20) { u8g2.drawLine(x1 + 1, y1, x2 + 1, y2); u8g2.drawLine(x1, y1 + 1, x2, y2 + 1); }
  }
  u8g2.drawDisc(cx, cy, r);
  u8g2.setDrawColor(0); u8g2.drawDisc(cx, cy, max(1, s / 7)); u8g2.setDrawColor(1);
}

typedef void (*IconFn)(int, int, int, float);
struct MainItem { const char* name; IconFn icon; GameMode mode; };
static const MainItem MAIN[] = {
  {"Games", icoGames, MODE_GAMES},
  {"Apps", icoApps, MODE_OTHER},
  {"Tools", icoTools, MODE_TOOLS},
  {"Wi-Fi", icoWifi, MODE_WIFI},
  {"Internet", icoGlobe, MODE_INTERNET},
  {"Files", icoFiles, MODE_FILES},
  {"Settings", icoSettings, MODE_SETTINGS},
};
static const int MAIN_N = sizeof(MAIN) / sizeof(MAIN[0]);

// ═════════════════════════ Стан ══════════════════════════════════════════════
static int mIdx = 0;
static float mPos = 0, mVel = 0;
static int labelPrev = 0; static int labelDir = 1; static uint32_t labelT = 0;
static uint32_t selT = 0;                  // коли вибрали поточну іконку
static bool qOpen = false;
static float qY = 0, qV = 0;               // 0 — сховано, 64 — повністю
static int qRow = 0, qCol = 0;
static float qcx = 0, qcy = 0, qvx = 0, qvy = 0;
static uint8_t savedVol = 3;
static bool screenOff = false;

struct Star { float x, y; uint8_t z; };
static Star stars[18];
static bool starsInit = false;

static void starsStep(float dx) {
  if (!starsInit) { for (auto& s : stars) { s.x = random(128); s.y = random(12, 52); s.z = random(1, 4); } starsInit = true; }
  float dt = uiDt();
  for (auto& s : stars) {
    s.x -= (6.0f + dx) * s.z * dt;
    if (s.x < 0) { s.x += 128; s.y = random(12, 52); }
    if (s.x >= 128) s.x -= 128;
    if (s.z == 3 && ((millis() / 180 + (int)s.y) % 7 == 0)) continue;   // мерехтіння
    u8g2.drawPixel((int)s.x, (int)s.y);
  }
}

static void drawStatusBar(int oy) {
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawStr(2, 9 + oy, "Voltix");
  if (netTimeValid()) {
    time_t now = time(nullptr); struct tm tm; localtime_r(&now, &tm);
    char b[8]; snprintf(b, sizeof b, "%02d:%02d", tm.tm_hour, tm.tm_min);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(64 - u8g2.getStrWidth(b) / 2, 8 + oy, b);
  }
  // значок мережі
  int wx = 84;
  if (netState() == NET_CONNECTED) {
    u8g2.drawCircle(wx, 8 + oy, 6, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
    u8g2.drawCircle(wx, 8 + oy, 3, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
    u8g2.drawPixel(wx, 7 + oy);
  } else if (netApOn()) {
    u8g2.drawTriangle(wx - 3, 8 + oy, wx + 3, 8 + oy, wx, 2 + oy);
  }
  if (oy == 0) drawBattery();
  // «ручка» шторки
  u8g2.drawHLine(58, 11 + oy, 12);
}

// ═════════════════════════ Карусель ══════════════════════════════════════════
static void drawCarousel(int oy) {
  starsStep(mVel * 8);
  drawStatusBar(oy);
  springTo(mPos, mVel, (float)mIdx, 170, 19);
  float t = (millis() - selT) / 1000.0f;
  // порядок: спершу дальні, потім центральна (щоб була зверху)
  int order[5]; int n = 0;
  for (int d = 2; d >= 0; d--) for (int sgn = -1; sgn <= 1; sgn += 2) {
    if (d == 0 && sgn == 1) continue;
    order[n++] = d * sgn;
  }
  int base = (int)roundf(mPos);
  for (int k = 0; k < n; k++) {
    int i = base + order[k];
    float off = i - mPos;
    if (fabsf(off) > 2.2f) continue;
    int ii = ((i % MAIN_N) + MAIN_N) % MAIN_N;
    float a = fabsf(off);
    int cx = 64 + (int)roundf(off * 42 - (off > 0 ? 1 : -1) * a * a * 4);
    int sz = (int)roundf(24 - min(a, 1.6f) * 8);
    int cy = 31 + oy + (int)(a * 3);
    // U8g2 не вміє від'ємних координат (лінія «загортається» через увесь екран) —
    // іконку, що виходить за край, не малюємо
    if (cx - sz / 2 - 1 < 0 || cx + sz / 2 + 1 > 127) continue;
    if (a < 0.5f) {
      // підкладка вибраної іконки «дихає»
      int pad = 4 + (int)roundf(sinf(t * 3.2f) * 0.8f + 0.5f);
      int hw = sz / 2 + pad;
      u8g2.setDrawColor(0); u8g2.drawRBox(cx - hw - 1, cy - hw - 1, hw * 2 + 3, hw * 2 + 3, 7); u8g2.setDrawColor(1);
      u8g2.drawRFrame(cx - hw, cy - hw, hw * 2 + 1, hw * 2 + 1, 6);
      MAIN[ii].icon(cx, cy, sz, t);
    } else {
      u8g2.setDrawColor(0); u8g2.drawBox(cx - sz / 2 - 1, cy - sz / 2 - 1, sz + 2, sz + 2); u8g2.setDrawColor(1);
      MAIN[ii].icon(cx, cy, sz, 0);
    }
  }
  // підпис: старий виїжджає, новий заїжджає
  u8g2.setFont(u8g2_font_6x10_tf);
  float lt = min(1.0f, (millis() - labelT) / 220.0f);
  float e = easeOutCubic(lt);
  const char* cur = MAIN[mIdx].name;
  const char* prv = MAIN[labelPrev].name;
  int ly = 62 + oy;
  u8g2.setClipWindow(0, 52 + oy < 0 ? 0 : 52 + oy, 127, 63);
  if (lt < 0.6f) {
    int w0 = u8g2.getStrWidth(prv);
    u8g2.drawStr(64 - w0 / 2 - (int)(e * 70 * labelDir), ly, prv);
  }
  int w1 = u8g2.getStrWidth(cur);
  u8g2.drawStr(64 - w1 / 2 + (int)((1 - e) * 70 * labelDir), ly, cur);
  u8g2.setMaxClipWindow();
  // крапки-індикатор позиції
  for (int i = 0; i < MAIN_N; i++) {
    int x = 64 - (MAIN_N - 1) * 3 + i * 6;
    if (i == mIdx) u8g2.drawBox(x - 1, 51 + oy, 3, 2); else u8g2.drawPixel(x, 52 + oy);
  }
}

// ═════════════════════════ Шторка ════════════════════════════════════════════
static const char* const Q_NAMES[8] = {"Wi-Fi", "Hotspot", "Flashlight", "LED", "Sound", "Invert", "Screen off", "Settings"};
static const uint8_t* const Q_ICONS[8] = {ICON_WIFI, ICON_RADIO, ICON_FLASH, ICON_LED, ICON_SPEAKER, ICON_INVERT, ICON_POWER, ICON_SETTINGS};

static bool qState(int i) {
  switch (i) {
    case 0: return netRadioOn();
    case 1: return netApOn();
    case 3: return ledEnabled;
    case 4: return buzVol > 0;
    case 5: return invertColors;
    default: return false;
  }
}

static void qActivate(int i, bool longPress) {
  if (longPress) {
    static const GameMode open[8] = {MODE_WIFI, MODE_WIFI, MODE_FLASHLIGHT, MODE_SETTINGS, MODE_SETTINGS, MODE_SETTINGS, MODE_SETTINGS, MODE_SETTINGS};
    qOpen = false; qY = 0; navGo(open[i]); return;
  }
  bool on;
  switch (i) {
    case 0: on = !netRadioOn(); netSetRadio(on); break;
    case 1: on = !netApOn(); if (on) netApStart(); else netApStop(); break;
    case 2: qOpen = false; qY = 0; navGo(MODE_FLASHLIGHT); return;
    case 3: on = ledEnabled = !ledEnabled; if (!on) setLed(0, 0, 0); saveSettings(); break;
    case 4: if (buzVol) { savedVol = buzVol; buzVol = 0; on = false; } else { buzVol = savedVol ? savedVol : 3; on = true; } audioSetVolume(buzVol); saveSettings(); break;
    case 5: on = !invertColors; setInvert(on); break;
    case 6: screenOff = true; u8g2.setPowerSave(1); keyConsumeAll(); return;
    case 7: qOpen = false; qY = 0; navGo(MODE_SETTINGS); return;
    default: return;
  }
  audioEvent(on ? SND_TOGGLE_ON : SND_TOGGLE_OFF);
}

static void drawPanel() {
  int y0 = (int)roundf(qY) - 64;
  // фон панелі
  u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 128, max(0, y0 + 64)); u8g2.setDrawColor(1);
  // рядок стану: назва вибраної плитки / рівень яскравості
  u8g2.setFont(u8g2_font_5x7_tf);
  const char* label = qRow < 2 ? Q_NAMES[qRow * 4 + qCol] : "Brightness";
  u8g2.drawStr(2, y0 + 7, label);
  if (qRow < 2) {
    int i = qRow * 4 + qCol;
    const char* stt = (i == 2 || i == 6 || i == 7) ? "" : qState(i) ? "on" : "off";
    u8g2.drawStr(126 - u8g2.getStrWidth(stt), y0 + 7, stt);
  }
  // плитки
  springTo(qcx, qvx, (float)qCol, 380, 28);
  springTo(qcy, qvy, (float)qRow, 380, 28);
  for (int i = 0; i < 8; i++) {
    int c = i % 4, r = i / 4;
    int x = 2 + c * 31, y = y0 + 10 + r * 21;
    bool on = qState(i);
    if (on) u8g2.drawRBox(x, y, 29, 19, 4); else u8g2.drawRFrame(x, y, 29, 19, 4);
    bool sel = (qRow == r && qCol == c);
    int bounce = sel ? (int)roundf(sinf((millis() % 800) / 800.0f * 6.283f) * 1.0f) : 0;
    u8g2.setDrawColor(on ? 0 : 1);
    u8g2.drawXBM(x + 6, y + 1 + bounce, 16, 16, Q_ICONS[i]);
    u8g2.setDrawColor(1);
  }
  // курсор — рамка у проміжку між плитками + «вушка» по кутах
  if (qcy < 1.6f) {
    int x = 2 + (int)roundf(qcx * 31), y = y0 + 10 + (int)roundf(min(qcy, 1.0f) * 21);
    u8g2.drawRFrame(x - 1, y - 1, 31, 21, 5);
    u8g2.drawHLine(x + 9, y + 19, 11); u8g2.drawHLine(x + 9, y + 20, 11);
  }
  // повзунок яскравості
  int sy = y0 + 54;
  float frac = (displayBrightness - 50) / 205.0f;
  // маленьке сонце
  u8g2.drawDisc(9, sy + 4, 2);
  for (int k = 0; k < 8; k++) { float a = k * 0.785f; u8g2.drawPixel(9 + (int)roundf(cosf(a) * 5), sy + 4 + (int)roundf(sinf(a) * 5)); }
  u8g2.drawRFrame(20, sy + 1, 104, 7, 3);
  u8g2.drawRBox(22, sy + 3, max(2, (int)(100 * frac)), 3, 1);
  if (qRow == 2) u8g2.drawRFrame(18, sy - 1, 108, 11, 4);
  // нижній край шторки
  u8g2.drawHLine(0, y0 + 63, 128);
}

static void panelInput() {
  if (keyRepeat(BTN_LEFT)) {
    if (qRow == 2) { displayBrightness = max(50, displayBrightness - 15); u8g2.setContrast(displayBrightness); }
    else qCol = (qCol + 3) % 4;
    audioEvent(SND_NAV);
  }
  if (keyRepeat(BTN_RIGHT)) {
    if (qRow == 2) { displayBrightness = min(255, displayBrightness + 15); u8g2.setContrast(displayBrightness); }
    else qCol = (qCol + 1) % 4;
    audioEvent(SND_NAV);
  }
  if (keyPressed(BTN_DOWN) && qRow < 2) { qRow++; audioEvent(SND_NAV); }
  if (keyPressed(BTN_UP)) { if (qRow > 0) { qRow--; audioEvent(SND_NAV); } else { qOpen = false; saveSettings(); audioEvent(SND_BACK); } }
  if (keyPressed(BTN_B)) { qOpen = false; saveSettings(); audioEvent(SND_BACK); }
  if (qRow < 2) {
    uint32_t h = keyHeldMs(BTN_A);
    if (h >= 600) { keyConsume(BTN_A); audioEvent(SND_SELECT); qActivate(qRow * 4 + qCol, true); }
    else if (keyTapped(BTN_A, 600)) qActivate(qRow * 4 + qCol, false);
  }
}

// Вимкнений екран: будь-яка кнопка вмикає. Повертає true, поки екран вимкнено.
bool launcherScreenOff() {
  if (!screenOff) return false;
  for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B})
    if (keyPressed(p)) { screenOff = false; u8g2.setPowerSave(0); u8g2.invalidate(); keyConsumeAll(); return false; }
  return true;
}

// ═════════════════════════ Головне меню ══════════════════════════════════════
void launcherMainRun() {
  if (navJustEntered()) { mPos = mIdx; mVel = 0; selT = millis(); }
  springTo(qY, qV, qOpen ? 64.0f : 0.0f, 220, 21);

  if (qOpen || qY > 1) {
    if (qOpen) panelInput();
  } else {
    int old = mIdx;
    if (keyRepeat(BTN_RIGHT) || keyRepeat(BTN_DOWN)) mIdx = (mIdx + 1) % MAIN_N;
    if (keyRepeat(BTN_LEFT)) mIdx = (mIdx + MAIN_N - 1) % MAIN_N;
    if (mIdx != old) {
      // шлях каруселі — найкоротший, без «прокрутки назад через усе»
      if (old == MAIN_N - 1 && mIdx == 0) mPos -= MAIN_N;
      if (old == 0 && mIdx == MAIN_N - 1) mPos += MAIN_N;
      labelPrev = old; labelT = millis(); labelDir = (mIdx == (old + 1) % MAIN_N) ? 1 : -1;
      selT = millis();
      audioEvent(SND_NAV);
    }
    if (keyPressed(BTN_UP)) { qOpen = true; qRow = 0; qCol = 0; qcx = 0; qcy = 0; audioEvent(SND_SELECT); }
    if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); navGo(MAIN[mIdx].mode); return; }
  }

  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  int oy = (int)roundf(qY * 0.35f);    // меню трохи з'їжджає вниз під шторкою
  drawCarousel(oy);
  if (qY > 0.5f) {
    // притінення меню під шторкою
    if (qY > 20) {
      uint8_t* b = u8g2.getBufferPtr();
      for (int i = 0; i < 1024; i++) b[i] &= (i & 1) ? 0x55 : 0xAA;
    }
    drawPanel();
  }
  u8g2.sendBuffer();
}

void launcherOpenPanel() { qOpen = true; qY = 64; qRow = 0; qCol = 0; }

// ═════════════════════════ Списки ════════════════════════════════════════════
struct ListItem { const char* name; const uint8_t* icon; GameMode mode; const char* hint; };

static const ListItem GAMES[] = {
  {"Snake", ICON_SNAKE, MODE_SNAKE, "classic"},
  {"Pong", ICON_PONG, MODE_PONG, "1P / 2P"},
  {"Invaders", ICON_INVADER, MODE_SPACE, "shooter"},
  {"Arkanoid", ICON_ARKANOID, MODE_ARKANOID, "15 levels"},
  {"Hopper", ICON_HOPPER, MODE_HOPPER, "3D hop"},
  {"Flappy", ICON_FLAPPY, MODE_FLAPPY, "tap tap"},
};
static const ListItem APPS[] = {
  {"Calculator", ICON_CALC, MODE_CALCULATOR, ""},
  {"Timer", ICON_TIMER, MODE_TIMER, ""},
  {"Stopwatch", ICON_STOPWATCH, MODE_STOPWATCH, ""},
  {"Flashlight", ICON_FLASH, MODE_FLASHLIGHT, ""},
  {"Battery", ICON_BATTERY, MODE_BATTERY_INFO, ""},
  {"Files", ICON_FOLDER, MODE_FILES, ""},
  {"About", ICON_INFO, MODE_INFORMATION, ""},
};

struct ListCtx { const ListItem* items; };
static void drawListItem(int i, int y, bool sel, void* ctx) {
  const ListItem& it = ((ListCtx*)ctx)->items[i];
  u8g2.drawXBM(3, y + 1, 16, 16, it.icon);
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  u8g2.drawStr(24, y + 12, it.name);
  if (it.hint[0]) {
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(120 - u8g2.getStrWidth(it.hint), y + 11, it.hint);
  }
  (void)sel;
}

static void runList(UiList& l, const ListItem* items, int n, const char* title, const uint8_t* icon) {
  l.count = n; l.rowH = 17; l.top = 12; l.visible = 3; l.wrap = true;
  if (navJustEntered()) { l.cur = l.idx; l.vel = 0; }
  uiListInput(l);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { audioEvent(SND_SELECT); navGo(items[l.idx].mode); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); currentMode = MODE_MENU; return; }
  u8g2.clearBuffer();
  uiHeader(title, icon);
  ListCtx c = {items};
  uiListDraw(l, drawListItem, &c);
  u8g2.sendBuffer();
}

static UiList gamesL, appsL;
void launcherGamesRun() {
  int before = gamesL.idx;
  runList(gamesL, GAMES, sizeof(GAMES) / sizeof(GAMES[0]), "Games", ICON_GAMES);
  if (currentMode != MODE_GAMES && currentMode != MODE_MENU && before == gamesL.idx) {
    extern bool gNeedReset; gNeedReset = true;     // свіжий старт гри
  }
}
void launcherAppsRun() { runList(appsL, APPS, sizeof(APPS) / sizeof(APPS[0]), "Apps", ICON_APPS); }
