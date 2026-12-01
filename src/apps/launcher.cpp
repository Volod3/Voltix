// GameOS — головне меню і верхнє меню (дизайн voltimeter, Lopaka) + списки ігор і програм
// ──────────────────────────────────────────────────────────────────────────────
// Головне: карусель Games / Settings / Other. ←/→ — гортати, A — відкрити,
//          ↑ — верхнє меню (виїжджає згори, як шторка в телефоні).
// Верхнє:  контраст, ліхтарик, світлодіод, Bluetooth, Wi-Fi. ←/→ — вибір, A — дія,
//          утримати A на світлодіоді — його налаштування, ↓ або B — сховати.
#include "../voltix.h"
#include "../system/net.h"
#include "gameos_art.h"

extern bool invertColors;
void saveSettings();
void setInvert(bool on);     // vmain.cpp
bool batteryCharging();      // apps/battery_app.cpp
bool btEnabled();            // apps/bt_app.cpp

// ═══════════════════════ Шапка (однакова в обох меню) ═══════════════════════
static void drawHeader(int oy) {
  u8g2.drawXBM(1, 2 + oy, GOS_LOGO_W, GOS_LOGO_H, GOS_LOGO);
  u8g2.setFont(u8g2_font_profont11_tr);
  u8g2.drawStr(39, 9 + oy, "V" VOLTIX_VERSION);
  if (netState() == NET_CONNECTED || netApOn()) {
    u8g2.drawXBM(71, 2 + oy, GOS_WIFI_SMALL_W, GOS_WIFI_SMALL_H, GOS_WIFI_SMALL);
    if (netApOn() && netState() != NET_CONNECTED) u8g2.drawPixel(80, 2 + oy);   // крапка — це точка доступу
  }
  // батарейка як у макеті: контур 15×7 + полюс; при зарядці — блискавка, що «біжить»
  int pct = getBatteryPercent();
  u8g2.drawFrame(104, 2 + oy, 15, 7);
  u8g2.drawVLine(119, 4 + oy, 3);
  if (batteryCharging()) {
    int fw = (int)((millis() / 120) % 14);
    u8g2.drawBox(105, 3 + oy, fw, 5);
  } else {
    int fw = pct * 13 / 100;
    if (fw > 0) u8g2.drawBox(105, 3 + oy, fw, 5);
    if (pct <= 15 && (millis() / 500) & 1) { u8g2.setDrawColor(0); u8g2.drawBox(105, 3 + oy, 13, 5); u8g2.setDrawColor(1); }
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[6]; snprintf(b, sizeof b, "%d", pct);
  u8g2.drawStr(102 - u8g2.getStrWidth(b), 8 + oy, b);
  u8g2.drawLine(0, 10 + oy, 127, 10 + oy);
}

// ═══════════════════════ Метеори на фоні ════════════════════════════════════
struct Meteor { float x, y, vx, vy; uint8_t len, life, maxLife; };
static Meteor met[5];
static uint8_t bgx[14], bgy[14];
static bool skyInit = false;

static void spawnMeteor(Meteor& m, bool anywhere) {
  float sp = 22 + random(30);
  float ang = 0.45f + random(60) / 100.0f;                 // летять вліво-вниз
  m.vx = -cosf(ang) * sp; m.vy = sinf(ang) * sp;
  m.x = anywhere ? random(128) : 128 + random(30);
  m.y = anywhere ? random(12, 50) : random(5, 35);
  m.len = 3 + random(5); m.maxLife = m.life = 40 + random(80);
}

static void drawSky(int oy) {
  if (!skyInit) { for (auto& m : met) spawnMeteor(m, true); for (int i = 0; i < 14; i++) { bgx[i] = random(128); bgy[i] = random(12, 52); } skyInit = true; }
  float dt = uiDt();
  uint32_t now = millis();
  u8g2.setClipWindow(0, max(0, 11 + oy), 127, min(63, 52 + oy));
  for (int i = 0; i < 14; i++) if (((now / 160) + i * 5) % 13) u8g2.drawPixel(bgx[i], bgy[i] + oy);   // зорі мерехтять
  for (auto& m : met) {
    m.x += m.vx * dt; m.y += m.vy * dt;
    if (m.life) m.life--;
    if (m.x < -10 || m.y > 58 || !m.life) { spawnMeteor(m, false); continue; }
    // голова + хвіст, що тоншає; на початку і в кінці життя — тьмяніше
    float age = 1.0f - (float)m.life / m.maxLife;
    bool bright = age > 0.1f && age < 0.85f;
    float n = sqrtf(m.vx * m.vx + m.vy * m.vy);
    for (int t = 0; t < m.len; t++) {
      if (!bright && t > 1) break;
      if (t > 2 && (t & 1)) continue;
      int px = (int)(m.x - m.vx / n * t), py = (int)(m.y - m.vy / n * t) + oy;
      if (px >= 0 && px < 128) u8g2.drawPixel(px, py);
    }
  }
  u8g2.setMaxClipWindow();
}

// ═══════════════════════ Головне меню ═══════════════════════════════════════
struct MainItem { const char* name; GameMode mode; };
static const MainItem MAIN[] = {{"Games", MODE_GAMES}, {"Settings", MODE_SETTINGS}, {"Other", MODE_OTHER}};
static const int MAIN_N = 3;
static int mIdx = 0;
static float mPos = 0, mVel = 0;
static int labelPrev = 0, labelDir = 1; static uint32_t labelT = 0, selT = 0;

// Іконка пункту: scale 2 — центральна (чітке подвоєння пікселів), 1 — сусідні
static void drawItemIcon(int i, int cx, int cy, int scale, float t) {
  if (i == 2) {                                         // Other: три крапки, що «дихають»
    for (int k = 0; k < 3; k++) {
      float ph = t > 0 ? sinf(t * 5 - k * 0.9f) : 0;
      int r = scale == 2 ? 4 + (ph > 0.6f) : 2;
      u8g2.drawDisc(cx + (k - 1) * (scale == 2 ? 12 : 6), cy - (int)(ph > 0.6f && t > 0 ? 2 : 0), r);
    }
    return;
  }
  const uint8_t* b = i == 0 ? GOS_GAMEPAD : GOS_GEAR;
  int w = i == 0 ? GOS_GAMEPAD_W : GOS_GEAR_W, h = 16, st = (w + 7) / 8;
  int ox = cx - w * scale / 2, oy = cy - h * scale / 2;
  // геймпад на вибраній іконці ледь «підстрибує», шестерня — ні (вона й так проста)
  if (i == 0 && t > 0) oy -= (int)roundf(fabsf(sinf(t * 4)) * 1.5f);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (b[y * st + x / 8] >> (x & 7) & 1) {
        if (scale == 1) u8g2.drawPixel(ox + x, oy + y); else u8g2.drawBox(ox + x * 2, oy + y * 2, 2, 2);
      }
}

static void drawMainBody(int oy) {
  drawSky(oy);
  springTo(mPos, mVel, (float)mIdx, 190, 20);
  float t = (millis() - selT) / 1000.0f;
  for (int pass = 0; pass < 2; pass++)                 // спершу сусіди, потім центр (поверх)
    for (int k = -2; k <= 2; k++) {
      int i = (int)roundf(mPos) + k;
      float off = i - mPos;
      if (fabsf(off) > 1.6f) continue;
      bool center = fabsf(off) < 0.5f;
      if ((pass == 0) == center) continue;
      int ii = ((i % MAIN_N) + MAIN_N) % MAIN_N;
      int cx = 64 + (int)roundf(off * 44), cy = 31 + oy + (int)(fabsf(off) * 3);
      if (cx < 12 || cx > 116) continue;               // не виходимо за край (U8g2 не любить x<0)
      if (center) {
        int hw = (ii == 0 ? 26 : 19), hh = 19;
        int pad = (int)roundf(sinf(t * 3.0f) * 0.7f + 0.5f);       // рамка «дихає»
        u8g2.setDrawColor(0); u8g2.drawRBox(cx - hw - 2, cy - hh - 1, hw * 2 + 4, hh * 2 + 2, 6); u8g2.setDrawColor(1);
        u8g2.drawRFrame(cx - hw - pad, cy - hh + 1 - pad, hw * 2 + pad * 2, hh * 2 - 2 + pad * 2, 5);
        drawItemIcon(ii, cx, cy, 2, t);
      } else {
        u8g2.setDrawColor(0); u8g2.drawBox(cx - 13, cy - 9, 26, 18); u8g2.setDrawColor(1);
        drawItemIcon(ii, cx, cy, 1, 0);
      }
    }
  u8g2.drawLine(0, 53 + oy, 127, 53 + oy);
  // підпис виїжджає в напрямку гортання
  u8g2.setFont(u8g2_font_6x10_tf);
  float lt = min(1.0f, (millis() - labelT) / 220.0f), e = easeOutCubic(lt);
  u8g2.setClipWindow(14, max(0, 54 + oy), 113, 63);
  if (lt < 0.7f) u8g2.drawStr(64 - u8g2.getStrWidth(MAIN[labelPrev].name) / 2 - (int)(e * 60 * labelDir), 63 + oy, MAIN[labelPrev].name);
  u8g2.drawStr(64 - u8g2.getStrWidth(MAIN[mIdx].name) / 2 + (int)((1 - e) * 60 * labelDir), 63 + oy, MAIN[mIdx].name);
  u8g2.setMaxClipWindow();
  // підказка: ↑ — верхнє меню (стрілка ледь пульсує)
  int bob = (int)((millis() / 400) % 2);
  for (int r = 0; r < 6; r++) {                         // перевернута стрілка з макету
    uint8_t row = GOS_ARROW_DOWN[5 - r];
    for (int x = 0; x < 5; x++) if (row >> x & 1) u8g2.drawPixel(3 + x, 57 + r + oy - bob);
  }
  // точки позиції
  for (int i = 0; i < MAIN_N; i++) { int x = 118 + i * 4; if (i == mIdx) u8g2.drawBox(x - 1, 58 + oy, 3, 3); else u8g2.drawPixel(x, 59 + oy); }
}

// ═══════════════════════ Верхнє меню ════════════════════════════════════════
static bool topOpen = false;
static float topY = 0, topV = 0;          // 0 — сховане, 64 — повністю
static int tIdx = 4; static float tPos = 4, tVel = 0;
static int tLabelPrev = 4; static uint32_t tLabelT = 0; static int tLabelDir = 1;
static uint32_t flashT = 0;
static const int TILE_X[5] = {4, 30, 55, 80, 105};
static const char* const TILE_NAMES[5] = {"INVERT", "FLASHLIGHT", "LED", "BLUETOOTH", "WIFI"};

static bool tileOn(int i) {
  switch (i) {
    case 0: return invertColors;
    case 2: return ledEnabled;
    case 3: return btEnabled();
    case 4: return netRadioOn() || netApOn();
    default: return false;
  }
}

static void drawTileIcon(int i, int x, int oy, bool sel) {
  switch (i) {
    case 0: u8g2.drawXBM(x + 2, 19 + oy, 15, 16, GOS_CONTRAST); break;
    case 1:                                             // ліхтарик: на вибраній плитці промені «мерехтять»
      if (!sel || (millis() / 250) & 1) u8g2.drawXBM(x + 4, 20 + oy, 11, 8, GOS_TORCH_TOP);
      else u8g2.drawHLine(x + 5, 25 + oy, 10);
      u8g2.drawFrame(x + 7, 27 + oy, 5, 7);
      break;
    case 2:
      if (ledEnabled) u8g2.drawXBM(x + 2, 19 + oy, 15, 16, GOS_SUN);
      else u8g2.drawCircle(x + 9, 27 + oy, 4);           // вимкнений — сонце без променів
      break;
    case 3: u8g2.drawXBM(x + 3, 19 + oy, 14, 16, GOS_BT); break;
    case 4: u8g2.drawXBM(x + 2, 19 + oy, 15, 15, GOS_WIFI); break;
  }
}

static void drawTop(int oy) {
  u8g2.setDrawColor(0); u8g2.drawBox(0, max(0, oy), 128, min(64, 64 + oy)); u8g2.setDrawColor(1);
  drawHeader(oy);
  springTo(tPos, tVel, (float)tIdx, 330, 24);
  // плитки-рамки з макету
  for (int i = 0; i < 5; i++) u8g2.drawXBM(TILE_X[i], 17 + oy, GOS_TILE_W, GOS_TILE_H, GOS_TILE);
  // підсвітка вибраної плитки їде пружиною між позиціями
  float fp = constrain(tPos, 0.0f, 4.0f);
  int lo = (int)floorf(fp), hi = min(4, lo + 1);
  int hx = (int)roundf(TILE_X[lo] + (TILE_X[hi] - TILE_X[lo]) * (fp - lo));
  u8g2.drawRBox(hx + 1, 18 + oy, 17, 18, 2);
  for (int i = 0; i < 5; i++) {
    bool under = abs(hx - TILE_X[i]) < 9;
    u8g2.setDrawColor(under ? 0 : 1);
    drawTileIcon(i, TILE_X[i], oy, i == tIdx);
    u8g2.setDrawColor(1);
    if (tileOn(i)) u8g2.drawBox(TILE_X[i] + 8, 39 + oy, 3, 2);   // «увімкнено»
  }
  // підпис вибраної плитки (як «WIFI» у макеті) — виїжджає збоку
  u8g2.setFont(u8g2_font_helvB08_tr);
  float lt = min(1.0f, (millis() - tLabelT) / 200.0f), e = easeOutCubic(lt);
  u8g2.setClipWindow(0, max(0, 43 + oy), 127, max(0, 55 + oy));
  if (lt < 0.7f) u8g2.drawStr(64 - u8g2.getStrWidth(TILE_NAMES[tLabelPrev]) / 2 - (int)(e * 50 * tLabelDir), 53 + oy, TILE_NAMES[tLabelPrev]);
  u8g2.drawStr(64 - u8g2.getStrWidth(TILE_NAMES[tIdx]) / 2 + (int)((1 - e) * 50 * tLabelDir), 53 + oy, TILE_NAMES[tIdx]);
  u8g2.setMaxClipWindow();
  // низ: лінія, стрілка вниз і «Menu»
  u8g2.drawLine(0, 56 + oy, 127, 56 + oy);
  int bob = (int)((millis() / 400) % 2);
  u8g2.drawXBM(22, 58 + oy + bob, GOS_ARROW_DOWN_W, GOS_ARROW_DOWN_H, GOS_ARROW_DOWN);
  u8g2.setFont(u8g2_font_4x6_tr);
  u8g2.drawStr(2, 63 + oy, "Menu");
  // стан вибраної плитки праворуч унизу
  const char* st = tIdx == 1 ? "open" : tileOn(tIdx) ? "on" : "off";
  u8g2.drawStr(126 - u8g2.getStrWidth(st), 63 + oy, st);
}

static void topActivate(bool longPress) {
  switch (tIdx) {
    case 0: setInvert(!invertColors); flashT = millis(); audioEvent(invertColors ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
    case 1: audioEvent(SND_SELECT); navGo(MODE_FLASHLIGHT); break;
    case 2:
      if (longPress) { audioEvent(SND_SELECT); navGo(MODE_SETTINGS); break; }
      ledEnabled = !ledEnabled; if (!ledEnabled) setLed(0, 0, 0); saveSettings();
      audioEvent(ledEnabled ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
    case 3: audioEvent(SND_SELECT); navGo(MODE_BLUETOOTH); break;
    case 4: audioEvent(SND_SELECT); navGo(MODE_WIFI); break;
  }
}

// ═══════════════════════ Цикл головного екрана ══════════════════════════════
void launcherMainRun() {
  if (navJustEntered()) { mPos = mIdx; mVel = 0; selT = millis(); }
  springTo(topY, topV, topOpen ? 64.0f : 0.0f, 210, 20);

  if (topOpen) {
    int old = tIdx;
    if (keyRepeat(BTN_LEFT) && tIdx > 0) tIdx--;
    if (keyRepeat(BTN_RIGHT) && tIdx < 4) tIdx++;
    if (tIdx != old) { tLabelPrev = old; tLabelDir = tIdx > old ? 1 : -1; tLabelT = millis(); audioEvent(SND_NAV); }
    uint32_t h = keyHeldMs(BTN_A);
    if (h >= 600) { keyConsume(BTN_A); topActivate(true); }
    else if (keyTapped(BTN_A, 600)) topActivate(false);
    if (keyPressed(BTN_DOWN) || keyPressed(BTN_B)) { topOpen = false; audioEvent(SND_BACK); }
  } else if (topY < 2) {
    int old = mIdx;
    if (keyRepeat(BTN_RIGHT)) mIdx = (mIdx + 1) % MAIN_N;
    if (keyRepeat(BTN_LEFT)) mIdx = (mIdx + MAIN_N - 1) % MAIN_N;
    if (mIdx != old) {
      if (old == MAIN_N - 1 && mIdx == 0) mPos -= MAIN_N;       // найкоротший шлях каруселі
      if (old == 0 && mIdx == MAIN_N - 1) mPos += MAIN_N;
      labelPrev = old; labelT = millis(); labelDir = (mIdx == (old + 1) % MAIN_N) ? 1 : -1; selT = millis();
      audioEvent(SND_NAV);
    }
    if (keyPressed(BTN_UP)) { topOpen = true; tLabelT = 0; audioEvent(SND_SELECT); }
    if (keyPressed(BTN_A) || keyPressed(BTN_DOWN)) { audioEvent(SND_SELECT); navGo(MAIN[mIdx].mode); return; }
  }
  if (currentMode != MODE_MENU) return;

  u8g2.clearBuffer();
  u8g2.setFontMode(1); u8g2.setBitmapMode(1);
  int ty = (int)roundf(topY);
  if (ty < 63) {
    drawHeader(ty);
    drawMainBody(ty);
  }
  if (ty > 0) drawTop(ty - 64);
  // короткий спалах при перемиканні інверсії
  if (millis() - flashT < 90) { u8g2.setDrawColor(2); u8g2.drawBox(0, 0, 128, 64); u8g2.setDrawColor(1); }
  u8g2.sendBuffer();
}

// Відкрити одразу верхнє меню (повернення з Wi-Fi / ліхтарика)
void launcherOpenPanel() { topOpen = true; topY = 64; }
bool launcherScreenOff() { return false; }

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
  {"Tools", ICON_TOOLS, MODE_TOOLS, "IR, LED..."},
  {"Internet", ICON_GLOBE, MODE_INTERNET, "weather, $"},
  {"Files", ICON_FOLDER, MODE_FILES, "photo, video"},
  {"Wi-Fi", ICON_WIFI, MODE_WIFI, ""},
  {"Bluetooth", ICON_BT, MODE_BLUETOOTH, "mouse, keys"},
  {"Calculator", ICON_CALC, MODE_CALCULATOR, ""},
  {"Timer", ICON_TIMER, MODE_TIMER, ""},
  {"Stopwatch", ICON_STOPWATCH, MODE_STOPWATCH, ""},
  {"Flashlight", ICON_FLASH, MODE_FLASHLIGHT, ""},
  {"Battery", ICON_BATTERY, MODE_BATTERY_INFO, ""},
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
void launcherAppsRun() { runList(appsL, APPS, sizeof(APPS) / sizeof(APPS[0]), "Other", ICON_APPS); }

// Скинути позиції курсорів (емулятор перед кожним сценарієм)
void launcherReset() { mIdx = 0; mPos = 0; topOpen = false; topY = 0; tIdx = 4; tPos = 4; gamesL = UiList(); appsL = UiList(); }
