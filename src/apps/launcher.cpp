// GameOS — головне меню і верхнє меню (дизайн voltimeter, Lopaka) + списки ігор і програм
// ──────────────────────────────────────────────────────────────────────────────
// Головне: карусель Games / Settings / Other. ←/→ — гортати, A — відкрити,
//          ↑ — верхнє меню (виїжджає згори, як шторка в телефоні).
// Верхнє:  контраст, ліхтарик, світлодіод, Bluetooth, Wi-Fi. ←/→ — вибір, A — дія,
//          утримати A на світлодіоді — його налаштування, ↓ або B — сховати.
#include "../voltix.h"
#include "../system/net.h"
#include "gameos_art.h"
#include <time.h>

extern bool invertColors;
void saveSettings();
void setInvert(bool on);     // vmain.cpp
bool batteryCharging();      // apps/battery_app.cpp
bool btEnabled();            // apps/bt_app.cpp

// ═══════════════════════ Шапка (однакова в обох меню) ═══════════════════════
static void drawHeader(int oy) {
  u8g2.drawXBM(1, 2 + oy, GOS_LOGO_W, GOS_LOGO_H, GOS_LOGO);
  u8g2.setFont(u8g2_font_profont11_tr);
  // годинник (якщо ввімкнено в налаштуваннях і час уже відомий) замість номера версії
  char clk[8] = "";
  if (vs.showClock && netTimeValid()) {
    time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm);
    int h = vs.clock24 ? tm.tm_hour : (tm.tm_hour % 12 ? tm.tm_hour % 12 : 12);
    snprintf(clk, sizeof clk, (millis() / 1000) & 1 ? "%d:%02d" : "%d %02d", h, tm.tm_min);
  }
  u8g2.drawStr(39, 9 + oy, clk[0] ? clk : "V" VOLTIX_VERSION);
  int wx = 71;                           // значки стану праворуч від версії
  if (netState() == NET_CONNECTED || netApOn()) {
    u8g2.drawXBM(wx, 2 + oy, GOS_WIFI_SMALL_W, GOS_WIFI_SMALL_H, GOS_WIFI_SMALL);
    if (netApOn() && netState() != NET_CONNECTED) u8g2.drawPixel(wx + 9, 2 + oy);   // крапка — точка доступу
    wx += 12;
  }
  if (btEnabled()) {                     // маленька руна Bluetooth 5×7
    static const uint8_t B[7] = {0x06, 0x0d, 0x16, 0x0c, 0x16, 0x0d, 0x06};
    int bx = wx;                          // праворуч від Wi-Fi (або на його місці)
    for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (B[r] >> c & 1) u8g2.drawPixel(bx + c, 2 + r + oy);
  }
  // батарея як в оригіналі: рамка 18×8 + полюс, відсоток ліворуч
  int pct = getBatteryPercent();
  u8g2.drawFrame(108, 1 + oy, 18, 8);
  u8g2.drawBox(126, 3 + oy, 2, 4);
  if (batteryCharging()) {
    int fw = (int)((millis() / 110) % 17);
    if (fw) u8g2.drawBox(109, 2 + oy, fw, 6);
  } else {
    int fw = pct * 16 / 100;
    if (fw > 0) u8g2.drawBox(109, 2 + oy, fw, 6);
    if (pct <= 15 && (millis() / 500) & 1) { u8g2.setDrawColor(0); u8g2.drawBox(109, 2 + oy, 16, 6); u8g2.setDrawColor(1); }
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[6]; snprintf(b, sizeof b, "%d%%", pct);
  if (vs.batPercent) u8g2.drawStr(106 - u8g2.getStrWidth(b), 8 + oy, b);
  u8g2.drawLine(0, 10 + oy, 127, 10 + oy);
}

// ═══════════════════════ Космос на фоні (як в оригіналі) ═════════════════════
// Фонові зорі повільно дрейфують і мерехтять, метеори трьох розмірів з хвостом.
// Рух — у пікселях за секунду, тож швидкість однакова при будь-якій частоті кадрів.
struct Meteor { float x, y, vx, vy; float life, maxLife; uint8_t size, ph; };
struct BgStar { float x, y, vx, vy; uint8_t ph; };
static Meteor met[5];
static BgStar bgs[12];
static bool skyInit = false;

static void spawnMeteor(Meteor& m, bool anywhere) {
  float spd = 4 + random(5);
  int a = random(3);
  float vx = a == 0 ? spd * 0.7f + 2 : a == 1 ? spd * 0.5f + 1 : spd * 0.3f + 1;
  float vy = a == 0 ? spd * 0.3f + 1 : a == 1 ? spd * 0.5f + 1 : spd * 0.7f + 2;
  m.vx = -vx * 3.2f; m.vy = vy * 3.2f;          // оригінал: ×0.1 px за кадр при ~32 к/с
  m.size = random(3); m.ph = random(8);
  if (anywhere) { m.x = random(128); m.y = random(11, 53); }
  else if (random(2)) { m.x = random(140); m.y = 11; }
  else { m.x = 130; m.y = random(11, 53); }
  m.maxLife = m.life = (50 + random(90)) / 32.0f;
}
static void spawnBg(BgStar& s, bool anywhere) {
  s.x = anywhere ? random(128) : 130; s.y = random(11, 53);
  s.vx = -(1 + random(3)) * 3.2f; s.vy = (random(3) - 1) * 3.2f; s.ph = random(256);
}

static inline void skyPixel(int x, int y, int oy) { if (x >= 0 && x < 128 && y >= 11 && y <= 52) u8g2.drawPixel(x, y + oy); }

static void drawSky(int oy) {
  if (!vs.menuStars) return;
  if (!skyInit) { for (auto& m : met) spawnMeteor(m, true); for (auto& s : bgs) spawnBg(s, true); skyInit = true; }
  float dt = uiDt();
  uint32_t now = millis();
  for (auto& s : bgs) {
    s.x += s.vx * dt; s.y += s.vy * dt;
    if (s.x < 0 || s.y < 11 || s.y > 52) spawnBg(s, false);
    if (((now / 150 + s.ph) & 0x0F) < 11) skyPixel((int)s.x, (int)s.y, oy);
  }
  for (auto& m : met) {
    m.x += m.vx * dt; m.y += m.vy * dt; m.life -= dt;
    int hx = (int)m.x, hy = (int)m.y;
    if (hx < -8 || hx > 135 || hy > 54 || m.life <= 0) { spawnMeteor(m, false); continue; }
    if (hy < 11) continue;
    float age = m.maxLife - m.life;
    int bright = age < 0.25f ? (int)(age * 1024) : m.life < 0.37f ? (int)(m.life * 690) : 255;
    // хвіст
    if (bright > 60) {
      int tl = m.size == 0 ? 3 : m.size == 1 ? 5 : 7;
      float n = sqrtf(m.vx * m.vx + m.vy * m.vy), dx = -m.vx / n, dy = m.vy / n;
      for (int t = 1; t <= tl; t++) {
        int tx = hx + (int)(dx * t * 1.2f), ty = hy - (int)(dy * t * 1.2f);
        if (t <= 2 || (t <= 4 && !(t & 1)) || (t > 4 && bright > 128 && (t & 1))) skyPixel(tx, ty, oy);
      }
    }
    if (((now / 80 + m.ph) & 7) >= 6) continue;         // голова ледь мерехтить
    skyPixel(hx, hy, oy);
    if (m.size >= 1) { skyPixel(hx - 1, hy, oy); skyPixel(hx + 1, hy, oy); skyPixel(hx, hy - 1, oy); skyPixel(hx, hy + 1, oy); }
    if (m.size == 2) skyPixel(hx + 1, hy + 1, oy);
  }
}

// ═══════════════════════ Головне меню ═══════════════════════════════════════
struct MainItem { const char* name; GameMode mode; };
static const MainItem MAIN[] = {{"Games", MODE_GAMES}, {"Settings", MODE_SETTINGS}, {"Other", MODE_OTHER}};
static const int MAIN_N = 3;
static int mIdx = 0;
static float mPos = 0, mVel = 0;
static int labelPrev = 0, labelDir = 1; static uint32_t labelT = 0, selT = 0;

// Іконка: scale 1 — оригінал (сусіди), 2 — рівно вдвічі (кожен піксель 2×2, без «рваних» країв)
static void drawItemIcon(int i, int cx, int cy, int scale, float t) {
  if (i == 2) {                                         // Other: три крапки, по черзі підстрибують
    int r = scale == 2 ? 4 : 2, sp = scale == 2 ? 13 : 6;
    for (int k = 0; k < 3; k++) {
      int dy = (t > 0 && sinf(t * 5 - k * 0.9f) > 0.75f) ? -2 : 0;
      u8g2.drawDisc(cx + (k - 1) * sp, cy + dy, r);
    }
    return;
  }
  const uint8_t* b = i == 0 ? GOS_GAMEPAD : GOS_GEAR;
  int w = i == 0 ? GOS_GAMEPAD_W : GOS_GEAR_W, h = 16, st = (w + 7) / 8;
  int ox = cx - w * scale / 2, oy = cy - h * scale / 2;
  if (i == 0 && t > 0) oy -= (int)roundf(fabsf(sinf(t * 4)) * 1.2f);   // геймпад ледь підстрибує
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (b[y * st + x / 8] >> (x & 7) & 1) {
        if (scale == 1) u8g2.drawPixel(ox + x, oy + y); else u8g2.drawBox(ox + x * 2, oy + y * 2, 2, 2);
      }
}
static int iconW(int i, int scale) { if (i == 2) return scale == 2 ? 34 : 16; return (i == 0 ? GOS_GAMEPAD_W : GOS_GEAR_W) * scale; }

static float frameW = 58, frameWV = 0, frameH = 38, frameHV = 0;
static void drawMainBody(int oy) {
  drawSky(oy);
  springTo(mPos, mVel, (float)mIdx, 190, 20);
  float t = (millis() - selT) / 1000.0f;
  const int CX = 64, CY = 31 + oy, STEP = 44;
  // рамка пружинно підлаштовується під ширину центральної іконки (геймпад ширший)
  int ci = ((mIdx % MAIN_N) + MAIN_N) % MAIN_N;
  springTo(frameW, frameWV, (float)(iconW(ci, 2) + 10), 260, 18);
  springTo(frameH, frameHV, 38.0f, 260, 18);
  for (int pass = 0; pass < 2; pass++)                 // спершу сусіди, потім центр (поверх)
    for (int k = -2; k <= 2; k++) {
      int i = (int)roundf(mPos) + k;
      float off = i - mPos;
      if (fabsf(off) > 1.6f) continue;
      bool center = fabsf(off) < 0.5f;
      if ((pass == 0) == center) continue;
      int ii = ((i % MAIN_N) + MAIN_N) % MAIN_N;
      int cx = CX + (int)roundf(off * STEP), cy = CY + (int)roundf(fabsf(off) * 3);
      int sc = center ? 2 : 1;
      int hw = iconW(ii, sc) / 2 + 2;
      if (cx - hw < 1 || cx + hw > 126) continue;      // не за край (U8g2 не любить x<0)
      // чорна «підкладка»: метеори пролітають позаду іконок
      u8g2.setDrawColor(0); u8g2.drawBox(cx - hw, cy - (center ? 18 : 10), hw * 2, center ? 36 : 20); u8g2.setDrawColor(1);
      drawItemIcon(ii, cx, cy, sc, center ? t : 0);
      if (center) {
        int fw = (int)roundf(frameW), fh = (int)roundf(frameH);
        int fx = cx - fw / 2, fy = CY - fh / 2;       // y 12..49 — з відступом від ліній шапки (10) і підпису (53)
        u8g2.drawRFrame(fx, fy, fw, fh, 4);
        u8g2.drawRFrame(fx + 1, fy + 1, fw - 2, fh - 2, 3);   // рамка товщиною 2 px — більше «повітря» навколо іконки
      }
    }
  u8g2.drawLine(0, 53 + oy, 127, 53 + oy);
  // підпис виїжджає в напрямку гортання
  u8g2.setFont(u8g2_font_6x10_tf);
  float lt = min(1.0f, (millis() - labelT) / 220.0f), e = easeOutCubic(lt);
  u8g2.setClipWindow(0, max(0, 54 + oy), 127, 63);
  if (lt < 0.7f) u8g2.drawStr(64 - u8g2.getStrWidth(MAIN[labelPrev].name) / 2 - (int)(e * 60 * labelDir), 63 + oy, MAIN[labelPrev].name);
  u8g2.drawStr(64 - u8g2.getStrWidth(MAIN[mIdx].name) / 2 + (int)((1 - e) * 60 * labelDir), 63 + oy, MAIN[mIdx].name);
  u8g2.setMaxClipWindow();
}

// ═══════════════════════ Верхнє меню ════════════════════════════════════════
static bool topOpen = false;
static float topY = 0, topV = 0;          // 0 — сховане, 64 — повністю
static int tIdx = 4; static float tPos = 4, tVel = 0;
static int tLabelPrev = 4; static uint32_t tLabelT = 0; static int tLabelDir = 1;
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
    case 1:                                             // ліхтарик
      u8g2.drawXBM(x + 4, 20 + oy, 11, 8, GOS_TORCH_TOP);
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
  // один курсор, що їде між іконками пружиною і в русі трохи «розтягується» в бік руху
  float fp = constrain(tPos, 0.0f, 4.0f);
  int lo = (int)floorf(fp), hi = min(4, lo + 1);
  float cx = TILE_X[lo] + (TILE_X[hi] - TILE_X[lo]) * (fp - lo) + 9.5f;
  float stretch = min(10.0f, fabsf(tVel) * 6.0f);
  int cw = 23 + (int)roundf(stretch), chh = 23;
  int cxl = (int)roundf(cx - cw / 2.0f - (tVel > 0 ? stretch / 2 : -stretch / 2));
  cxl = constrain(cxl, 1, 127 - cw);
  u8g2.drawRFrame(cxl, 15 + oy, cw, chh, 5);
  u8g2.drawRFrame(cxl + 1, 16 + oy, cw - 2, chh - 2, 4);
  for (int i = 0; i < 5; i++) drawTileIcon(i, TILE_X[i], oy, i == tIdx);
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
    case 0: setInvert(!invertColors); uiInvertAnimate(invertColors, TILE_X[0] + 9, 27); audioEvent(invertColors ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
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
  u8g2.sendBuffer();
}

// Відкрити одразу верхнє меню (повернення з Wi-Fi / ліхтарика)
void launcherOpenPanel() { topOpen = true; topY = 64; }
bool launcherScreenOff() { return false; }

// ═════════════════════════ Списки ════════════════════════════════════════════
struct ListItem { const char* name; const uint8_t* icon; GameMode mode; const char* hint; };

static const ListItem GAMES[] = {
  {"Arduboy", ICON_FOLDER, MODE_ARDUBOY, "folder"},          // тека з іграми Arduboy (.hex)
  {"Snake", ICON_SNAKE, MODE_SNAKE, "classic"},
  {"Pong", ICON_PONG, MODE_PONG, "bot, online"},
  {"Invaders", ICON_INVADER, MODE_SPACE, "shooter"},
  {"Arkanoid", ICON_ARKANOID, MODE_ARKANOID, "15 levels"},
  {"Hopper", ICON_HOPPER, MODE_HOPPER, "3D hop"},
  {"Flappy", ICON_FLAPPY, MODE_FLAPPY, "tap tap"},
};
static const ListItem APPS[] = {
  {"Tools", ICON_TOOLS, MODE_TOOLS, "IR, LED..."},
  {"AI chat", ICON_CHAT, MODE_AI, "ask anything"},
  {"Internet", ICON_GLOBE, MODE_INTERNET, "weather, $"},
  {"Files", ICON_FOLDER, MODE_FILES, "photo, video"},
  {"Wi-Fi", ICON_WIFI, MODE_WIFI, ""},
  {"Bluetooth", ICON_BT, MODE_BLUETOOTH, "mouse, keys"},
  {"Calculator", ICON_CALC, MODE_CALCULATOR, ""},
  {"Timer", ICON_TIMER, MODE_TIMER, ""},
  {"Stopwatch", ICON_STOPWATCH, MODE_STOPWATCH, ""},
  {"Dictaphone", ICON_MIC, MODE_RECORDER, "mic"},
  {"Notes", ICON_TEXT, MODE_NOTES, ""},
  {"QR codes", ICON_QR, MODE_QR, "share"},
  {"Dice", ICON_DICE, MODE_DICE, "coin, random"},
  {"Morse", ICON_MORSE, MODE_MORSE, "sound, LED"},
  {"Flashlight", ICON_FLASH, MODE_FLASHLIGHT, ""},
  {"Battery", ICON_BATTERY, MODE_BATTERY_INFO, ""},
  {"About", ICON_INFO, MODE_INFORMATION, ""},
};

struct ListCtx { const ListItem* items; };
static void drawListItem(int i, int y, bool sel, void* ctx) {
  const ListItem& it = ((ListCtx*)ctx)->items[i];
  u8g2.drawXBM(4, y, 16, 16, it.icon);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(26, y + 11, it.name);
  if (it.hint[0]) {
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(119 - u8g2.getStrWidth(it.hint), y + 10, it.hint);
  }
  (void)sel;
}

static void runList(UiList& l, const ListItem* items, int n, const char* title, const uint8_t* icon) {
  l.count = n; l.rowH = 17; l.top = 12; l.visible = 3;   // 3 × 17 = до самого низу l.wrap = true;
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
