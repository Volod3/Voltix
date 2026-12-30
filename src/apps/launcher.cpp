// GameOS — головне меню і верхнє меню (дизайн voltimeter, Lopaka) + списки ігор і програм
// ──────────────────────────────────────────────────────────────────────────────
// Головне: карусель Games / Settings / Other. ←/→ — гортати, A — відкрити,
//          ↑ — верхнє меню (виїжджає згори, як шторка в телефоні).
// Верхнє:  звук (або інша функція — утримати A), ліхтарик, світлодіод, Bluetooth, Wi-Fi. ←/→ — вибір, A — дія,
//          ↑ — батарея: A — економія, утримати A — подробиці. ↓ або B — сховати.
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
  int pct = getBatteryPercent();
  uiBattery(108, oy, 20, 9);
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

// Іконка довільного розміру: малюнок один раз згладжено збільшується вчетверо (Scale2x двічі — діагоналі
// стають рівними, а не сходинками), далі з нього береться будь-який масштаб. Тому центральна іконка плавно росте.
struct BigIcon { int w = 0, h = 0; uint8_t px[4 * 24 * 4 * 16 / 8]; bool at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && px[(y * w + x) >> 3] >> ((y * w + x) & 7) & 1; } };
static void scale2x(const BigIcon& s, BigIcon& d) {
  d.w = s.w * 2; d.h = s.h * 2; memset(d.px, 0, sizeof d.px);
  auto put = [&](int x, int y, bool v) { if (v) d.px[(y * d.w + x) >> 3] |= 1 << ((y * d.w + x) & 7); };
  for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
    bool p = s.at(x, y), u = s.at(x, y - 1), r = s.at(x + 1, y), l = s.at(x - 1, y), n = s.at(x, y + 1);
    bool a = p, b = p, c = p, e = p;
    if (u != n && l != r) { if (l == u) a = l; if (u == r) b = r; if (l == n) c = l; if (n == r) e = r; }
    put(2 * x, 2 * y, a); put(2 * x + 1, 2 * y, b); put(2 * x, 2 * y + 1, c); put(2 * x + 1, 2 * y + 1, e);
  }
}
static const BigIcon& bigIcon(int i) {
  static BigIcon big[2];
  if (!big[i].w) {
    const uint8_t* b = i == 0 ? GOS_GAMEPAD : GOS_GEAR; int w = i == 0 ? GOS_GAMEPAD_W : GOS_GEAR_W, st = (w + 7) / 8;
    static_assert(GOS_GAMEPAD_W <= 24 && GOS_GEAR_W <= 24, "BigIcon.px розрахований на ширину до 24");
    static BigIcon one, two; one.w = w; one.h = 16; memset(one.px, 0, sizeof one.px);
    for (int y = 0; y < 16; y++) for (int x = 0; x < w; x++) if (b[y * st + x / 8] >> (x & 7) & 1 && !(i == 0 && y > 2 && y < 9 && x > 3 && x < 20)) one.px[(y * w + x) >> 3] |= 1 << ((y * w + x) & 7);
    scale2x(one, two); scale2x(two, big[i]);
    if (i == 0) {                                          // хрестовина і чотири круглі кнопки — одразу у великому розмірі, строго симетрично
      BigIcon& g = big[0]; auto on = [&](int x, int y) { g.px[(y * g.w + x) >> 3] |= 1 << ((y * g.w + x) & 7); };
      for (int y = -13; y < 13; y++) for (int x = -13; x < 13; x++) {
        if ((x >= -4 && x < 4) || (y >= -4 && y < 4)) on(28 + x, 24 + y);
        for (int k = 0; k < 4; k++) { float dx = x + 0.5f - (k == 0 ? -9 : k == 1 ? 9 : 0), dy = y + 0.5f - (k == 2 ? -9 : k == 3 ? 9 : 0); if (dx * dx + dy * dy < 18) on(68 + x, 24 + y); }
      }
    }
  }
  return big[i];
}
static inline void menuPixel(int x, int y) { if (x >= 0 && x < 128 && y >= 0 && y < 64) u8g2.drawPixel(x, y); }
static void drawItemIcon(int i, int cx, int cy, float scale, float t) {
  if (i == 2) {                                         // Other: три крапки, по черзі підстрибують
    float r = 2 * scale + 0.4f, sp = 6.5f * scale;
    for (int k = 0; k < 3; k++) {
      int dx = cx + (int)roundf((k - 1) * sp), dy = cy; if (t > 0) dy -= (int)roundf(max(0.0f, sinf(t * 5 - k * 0.9f) - 0.5f) * 5);
      for (int y = -5; y <= 5; y++) for (int x = -5; x <= 5; x++) if (x * x + y * y <= r * r) menuPixel(dx + x, dy + y);
    }
    return;
  }
  const BigIcon& b = bigIcon(i);
  if (i == 0 && t > 0) cy -= (int)roundf(fabsf(sinf(t * 4)) * 1.2f);   // геймпад ледь підстрибує
  int w = (int)roundf(b.w / 4 * scale), h = (int)roundf(b.h / 4 * scale); float k = 4 / scale;
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (b.at((int)((x + 0.5f) * k), (int)((y + 0.5f) * k))) menuPixel(cx - w / 2 + x, cy - h / 2 + y);
}
static float iconW(int i, float scale) { return i == 2 ? 17 * scale : (i == 0 ? GOS_GAMEPAD_W : GOS_GEAR_W) * scale; }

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
      float sc = 1 + easeInOutQuad(max(0.0f, 1 - fabsf(off)));       // 1 — збоку, 2 — у центрі; росте плавно
      int hw = (int)(iconW(ii, sc) / 2) + 2, hh = (int)(8 * sc) + 2;
      // чорна «підкладка»: метеори пролітають позаду іконок
      u8g2.setDrawColor(0); { int x0 = max(0, cx - hw), x1 = min(128, cx + hw); if (x1 > x0) u8g2.drawBox(x0, cy - hh, x1 - x0, hh * 2); }
      if (center) {                                    // навколо рамки чисто: зоря впритул до неї виглядала брудом
        int fw = (int)roundf(frameW) + 6; u8g2.drawBox(cx - fw / 2, 11 + oy, fw, 42);
      }
      u8g2.setDrawColor(1);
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
static bool tBat = false; static float batA = 0;            // курсор на батареї вгорі
static const int TILE_X[5] = {4, 30, 55, 80, 105};
struct FirstTile { const char* name; const uint8_t* icon; };
static const FirstTile FIRST[5] = {{"SOUND", ICON_SPEAKER}, {"TERMINAL", ICON_TERM}, {"AI CHAT", ICON_BOT}, {"MY APPS", ICON_APPS}, {"INVERT", ICON_INVERT}};      // Settings → Display → Panel button
static const char* tileName(int i) { static const char* const N[5] = {"", "FLASHLIGHT", "LED", "BLUETOOTH", "WIFI"}; return i < 0 ? "BATTERY" : i ? N[i] : FIRST[vs.panelTile].name; }

static bool tileOn(int i) {
  switch (i) {
    case 0: return vs.panelTile == 0 ? buzVol > 0 : vs.panelTile == 4 && invertColors;
    case 2: return ledEnabled;
    case 3: return btEnabled();
    case 4: return netRadioOn() || netApOn();
    default: return false;
  }
}

// Значки панелі намальовано навколо однієї точки (cx, cy): вмикання й вимикання нічого не зсуває
static float glow[5];                                        // 0 — вимкнено, 1 — увімкнено, плавно
static void drawTileIcon(int i, int x, int oy, bool sel) {
  const int cx = x + 9, cy = 26 + oy; float t = millis() / 1000.0f; bool live = sel && vs.animSpeed != 3;
  animTo(glow[i], tileOn(i) ? 1.0f : 0.0f, 0.25f); float g = glow[i];
  switch (i) {
    case 0:
      if (vs.panelTile == 0) {                               // динамік: хвилі розходяться; без звуку — хрестик
        u8g2.drawBox(cx - 8, cy - 2, 4, 5); for (int k = 0; k < 4; k++) u8g2.drawVLine(cx - 4 + k, cy - 3 - k, 7 + 2 * k);
        if (g > 0.5f) for (int k = 0; k < 3; k++) { if (live && (int)(t * 6) % 4 < k) break; int r = 3 + k * 3; for (int a = -3; a <= 3; a++) { float f = a * 0.24f; u8g2.drawPixel(cx + (int)roundf(cosf(f) * r) , cy + (int)roundf(sinf(f) * r)); } }
        else { u8g2.drawLine(cx + 3, cy - 2, cx + 7, cy + 2); u8g2.drawLine(cx + 3, cy + 2, cx + 7, cy - 2); }
      } else uiIconLive(cx - 8, cy - 8, FIRST[vs.panelTile].icon, sel && oy == 0);
      break;
    case 1:                                                  // ліхтарик: промені по черзі
      u8g2.drawXBM(x + 4, 20 + oy, 11, 8, GOS_TORCH_TOP);
      u8g2.drawFrame(x + 7, 27 + oy, 5, 7);
      if (live && fmodf(t, 1.2f) < 0.15f) { u8g2.setDrawColor(0); u8g2.drawBox(x + 4, 20 + oy, 11, 4); u8g2.setDrawColor(1); }
      break;
    case 2: {                                                // сонце: промені виростають із диска, диск стоїть на місці
      u8g2.drawCircle(cx, cy, 4); if (g > 0.5f) u8g2.drawDisc(cx, cy, 2);
      float spin = live && g > 0.9f ? t * 0.8f : 0;
      if (g > 0.08f) for (int k = 0; k < 8; k++) { float a = k * 0.7854f + spin, c = cosf(a), s = sinf(a), r1 = 6, r2 = 6 + 2.4f * g; u8g2.drawLine(cx + (int)roundf(c * r1), cy + (int)roundf(s * r1), cx + (int)roundf(c * r2), cy + (int)roundf(s * r2)); }
      break; }
    case 3: {                                                // руна в «краплі»; коли працює — залита, від неї йдуть хвилі
      if (g > 0.5f) { u8g2.drawRBox(cx - 6, cy - 8, 13, 17, 5); u8g2.setDrawColor(0); } else u8g2.drawRFrame(cx - 6, cy - 8, 13, 17, 5);
      u8g2.drawXBM(cx - 4, cy - 6, GOS_BT_W, GOS_BT_H, GOS_BT); u8g2.setDrawColor(1);
      if (g > 0.5f && live) { int k = (int)(t * 4) % 3; if (k) for (int s : {-1, 1}) u8g2.drawVLine(cx + s * (6 + k * 2) + (s > 0 ? 0 : 0), cy - 3 + k, 7 - 2 * k); }
      break; }
    case 4: {                                                // Wi-Fi: дуги з'являються знизу вгору
      int arcs = live ? 1 + (int)(t * 4) % 5 : 9;
      u8g2.drawDisc(cx, cy + 6, 1);
      for (int k = 0; k < 3; k++) { if (g > 0.5f && k + 1 > arcs) break; int r = 5 + k * 4; for (int a = -14; a <= 14; a++) { float f = a * 0.056f; int px = cx + (int)roundf(sinf(f) * r), py = cy + 7 - (int)roundf(cosf(f) * r); if (g > 0.5f || (a & 3) == 0) u8g2.drawPixel(px, py); if (g > 0.5f) u8g2.drawPixel(px, py + 1); } }
      break; }
  }
}

static void drawTop(int oy) {
  u8g2.setDrawColor(0); u8g2.drawBox(0, max(0, oy), 128, min(64, 64 + oy)); u8g2.setDrawColor(1);
  drawHeader(oy);
  springTo(tPos, tVel, (float)tIdx, 330, 24);
  animTo(batA, tBat ? 1.0f : 0.0f, 0.3f);
  // один курсор, що їде між іконками пружиною і в русі трохи «розтягується» в бік руху; до батареї — підлітає вгору
  float fp = constrain(tPos, 0.0f, 4.0f);
  int lo = (int)floorf(fp), hi = min(4, lo + 1);
  float cx = TILE_X[lo] + (TILE_X[hi] - TILE_X[lo]) * (fp - lo) + 9.5f;
  float stretch = min(10.0f, fabsf(tVel) * 6.0f);
  float k = batA; int cw = 23 + (int)roundf(stretch * (1 - k)), chh = 23;
  int cxl = constrain((int)roundf(cx - cw / 2.0f - (tVel > 0 ? stretch / 2 : -stretch / 2)), 1, 127 - cw), cyt = 15;
  if (k < 0.98f) {
    int xx = cxl + (int)((103 - cxl) * k), yy = cyt + (int)((0 - cyt) * k) + oy, ww = cw + (int)((25 - cw) * k), hh = chh + (int)((13 - chh) * k);
    if (yy >= 0) { u8g2.drawRFrame(xx, yy, ww, hh, 4); u8g2.drawRFrame(xx + 1, yy + 1, ww - 2, hh - 2, 3); }
  } else if (oy == 0) { int y = 12 + ((millis() / 300) & 1); for (int i = 0; i < 4; i++) u8g2.drawHLine(118 - i, y + i, 1 + 2 * i); }      // стрілка під батареєю
  for (int i = 0; i < 5; i++) drawTileIcon(i, TILE_X[i], oy, !tBat && i == tIdx);
  // підпис вибраної плитки (як «WIFI» у макеті) — виїжджає збоку
  u8g2.setFont(u8g2_font_helvB08_tr);
  int now_ = tBat ? -1 : tIdx; const char *nw = tileName(now_), *pv = tileName(tLabelPrev);
  float lt = min(1.0f, (millis() - tLabelT) / 200.0f), e = easeOutCubic(lt);
  u8g2.setClipWindow(0, max(0, 43 + oy), 127, max(0, 55 + oy));
  if (lt < 0.7f) u8g2.drawStr(64 - u8g2.getStrWidth(pv) / 2 - (int)(e * 50 * tLabelDir), 53 + oy, pv);
  u8g2.drawStr(64 - u8g2.getStrWidth(nw) / 2 + (int)((1 - e) * 50 * tLabelDir), 53 + oy, nw);
  u8g2.setMaxClipWindow();
  // низ: лінія, стрілка вниз і «Menu»
  u8g2.drawLine(0, 56 + oy, 127, 56 + oy);
  int bob = (int)((millis() / 400) % 2);
  u8g2.drawXBM(22, 57 + oy + bob, GOS_ARROW_DOWN_W, GOS_ARROW_DOWN_H, GOS_ARROW_DOWN);
  u8g2.setFont(u8g2_font_4x6_tr);
  u8g2.drawStr(2, 63 + oy, "Menu");
  // стан вибраної плитки праворуч унизу
  const char* st = tBat ? (vs.powerSave == 2 ? "saving on, hold A: more" : "A: save, hold A: more") : tIdx == 1 || (tIdx == 0 && vs.panelTile && vs.panelTile != 4) ? "open" : tileOn(tIdx) ? "on" : "off";
  u8g2.drawStr(126 - u8g2.getStrWidth(st), 63 + oy, st);
}

static void topActivate(bool longPress) {
  static uint8_t volWas = 3;
  if (tBat) {                                                // дотик — економія, утримання — сторінка батареї
    if (longPress) { audioEvent(SND_SELECT); navGo(MODE_BATTERY_INFO); return; }
    vs.powerSave = vs.powerSave == 2 ? 1 : 2; settingsSave();
    audioEvent(vs.powerSave == 2 ? SND_TOGGLE_ON : SND_TOGGLE_OFF); uiToast(vs.powerSave == 2 ? "Power saving: always" : "Power saving: at 20%", ICON_BATTERY); return;
  }
  switch (tIdx) {
    case 0:
      if (longPress) { vs.panelTile = (vs.panelTile + 1) % 5; settingsSave(); glow[0] = 0; tLabelT = millis(); audioEvent(SND_SELECT); uiToast("Panel button changed"); break; }
      switch (vs.panelTile) {
        case 0: if (buzVol) { volWas = buzVol; buzVol = 0; } else buzVol = volWas; audioSetVolume(buzVol); saveSettings(); audioEvent(SND_TOGGLE_ON); break;
        case 1: audioEvent(SND_SELECT); navGo(MODE_TERMINAL); break;
        case 2: audioEvent(SND_SELECT); navGo(MODE_AI); break;
        case 3: audioEvent(SND_SELECT); navGo(MODE_APPS); break;
        case 4: setInvert(!invertColors); uiInvertAnimate(invertColors, TILE_X[0] + 9, 26); audioEvent(invertColors ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
      }
      break;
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
    if (!tBat && keyRepeat(BTN_LEFT) && tIdx > 0) tIdx--;
    if (!tBat && keyRepeat(BTN_RIGHT) && tIdx < 4) tIdx++;
    if (keyPressed(BTN_UP) && !tBat) { tBat = true; tLabelPrev = tIdx; tLabelDir = 1; tLabelT = millis(); audioEvent(SND_NAV); }
    else if (tBat && (keyPressed(BTN_DOWN) || keyPressed(BTN_LEFT))) { tBat = false; tLabelPrev = -1; tLabelDir = -1; tLabelT = millis(); audioEvent(SND_NAV); keyConsume(BTN_DOWN); }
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
    if (keyPressed(BTN_UP)) { topOpen = true; tBat = false; tLabelT = 0; audioEvent(SND_SELECT); }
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
#if HAS_ARDUBOY
  {"Arduboy", ICON_FOLDER, MODE_ARDUBOY, "folder"},          // тека з іграми Arduboy (.hex)
#endif
  {"Snake", ICON_SNAKE, MODE_SNAKE, "5 modes"},
  {"Pong", ICON_PONG, MODE_PONG, "bot, online"},
  {"Invaders", ICON_INVADER, MODE_SPACE, "shooter"},
  {"Arkanoid", ICON_ARKANOID, MODE_ARKANOID, "20 levels"},
  {"Hopper", ICON_HOPPER, MODE_HOPPER, "3D hop"},
  {"Flappy", ICON_FLAPPY, MODE_FLAPPY, "race, online"},
  {"Tanks", ICON_TANK, MODE_TANKS, "bot, online"},
};
static const ListItem APPS[] = {
  {"Tools", ICON_TOOLS, MODE_TOOLS, "IR, LED..."},
  {"My apps", ICON_APPS, MODE_APPS, "your own"},
  {"AI chat", ICON_CHAT, MODE_AI, "ask anything"},
  {"Terminal", ICON_TERM, MODE_TERMINAL, "ls, sudo..."},
  {"Internet", ICON_GLOBE, MODE_INTERNET, "weather, $"},
  {"Music", ICON_MUSIC, MODE_MUSIC, "player"},
  {"Files", ICON_FOLDER, MODE_FILES, "edit, create"},
  {"Wi-Fi", ICON_WIFI, MODE_WIFI, ""},
  {"Bluetooth", ICON_BT, MODE_BLUETOOTH, "mouse, keys"},
#if defined(BOARD_ULTRA)
  {"USB to PC", ICON_MOUSE, MODE_USBPC, "mouse, keys"},
#endif
  {"Calculator", ICON_CALC, MODE_CALCULATOR, ""},
  {"Timer", ICON_TIMER, MODE_TIMER, ""},
  {"Stopwatch", ICON_STOPWATCH, MODE_STOPWATCH, ""},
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
  uiIconLive(4, y, it.icon, sel);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(26, y + 11, it.name);
  if (it.hint[0]) {
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(119 - u8g2.getStrWidth(it.hint), y + 10, it.hint);
  }
}

static void runList(UiList& l, const ListItem* items, int n, const char* title, const uint8_t* icon) {
  l.count = n; l.rowH = 17; l.top = 12; l.visible = 3; l.wrap = true;   // 3 × 17 = до самого низу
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
void launcherReset() { extern void luaAppsReset(); luaAppsReset(); mIdx = 0; mPos = 0; topOpen = false; topY = 0; tIdx = 4; tPos = 4; tBat = false; gamesL = UiList(); appsL = UiList(); }
