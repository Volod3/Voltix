// GameOS — головне меню і верхнє меню (дизайн voltimeter, Lopaka) + списки ігор і програм
// ──────────────────────────────────────────────────────────────────────────────
// Головне: карусель Games / Settings / Other. ←/→ — гортати, A — відкрити,
//          ↑ — верхнє меню (виїжджає згори, як шторка в телефоні), ↓ — стан системи (виїжджає знизу).
// Верхнє:  звук (або інша функція — утримати A), ліхтарик, світлодіод, Bluetooth, Wi-Fi. ←/→ — вибір, A — дія,
//          ↑ — батарея: A — економія, утримати A — подробиці. ↓ або B — сховати.
// Нижнє:   батарея, температура, пам'ять, диск і швидкі кнопки: економія, яскравість, звук, подробиці. ↑ або B — сховати.
#include "../voltix.h"
#include "../system/net.h"
#include "../system/board.h"
#include "../system/sleep.h"
#include "gameos_art.h"
#include <time.h>

extern bool invertColors;
void saveSettings();
void setInvert(bool on);     // vmain.cpp
bool batteryCharging();      // apps/battery_app.cpp
bool btEnabled();            // apps/bt_app.cpp
float chipTemp();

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
static int mIdx = 0;
static float mPos = 0, mVel = 0;                 // карусель
static uint32_t enterT = 0, launchT = 0;         // поява після заставки; відкриття пункту
static float phase(uint32_t t0, float from, float len) { return constrain((millis() - t0 - from) / len, 0.0f, 1.0f); }

// Політ крізь зорі, яким закінчується заставка, тут плавно гальмує: заставка перетікає в меню
static void drawWarp() {
  float k = phase(enterT, 0, 750); if (k >= 1) return;
  static struct { float x, y, z; } w[26]; static uint32_t seeded = 0;
  auto seed = [](int i, float z) { float a = random(628) / 100.0f, r = 14 + random(50); w[i].x = cosf(a) * r; w[i].y = sinf(a) * r * 0.6f; w[i].z = z; };
  if (seeded != enterT) { seeded = enterT; for (int i = 0; i < 26; i++) seed(i, 0.25f + random(75) / 100.0f); }
  float v = 2.7f * (1 - k) * (1 - k), dt = uiDt();
  for (int i = 0; i < 26; i++) {
    float z0 = w[i].z; w[i].z -= v * dt; if (w[i].z < 0.12f) { if (k < 0.5f) seed(i, 0.9f); else w[i].z = 0.01f; continue; }
    float zt = z0 + v * 0.045f; int x1 = 64 + (int)(w[i].x / w[i].z), y1 = 32 + (int)(w[i].y / w[i].z), x0 = 64 + (int)(w[i].x / zt), y0 = 32 + (int)(w[i].y / zt);
    if (x1 < 0 || x1 > 127 || y1 < 0 || y1 > 63) continue;
    if (k > 0.6f && ((i * 7 + (int)(k * 40)) & 3)) continue;                       // наприкінці рідшають і тануть
    u8g2.drawLine(x0, y0, x1, y1);
  }
}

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
  float dt = uiDt(), pan = constrain(mVel, -8.0f, 8.0f) * dt;      // небо зсувається разом із каруселлю: далекі зорі повільніше
  uint32_t now = millis();
  for (auto& s : bgs) {
    s.x += s.vx * dt - pan * 9; s.y += s.vy * dt;
    if (s.x < 0 || s.y < 11 || s.y > 52) spawnBg(s, false);
    if (((now / 150 + s.ph) & 0x0F) < 11) skyPixel((int)s.x, (int)s.y, oy);
  }
  for (auto& m : met) {
    m.x += m.vx * dt - pan * 18; m.y += m.vy * dt; m.life -= dt;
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
      const int m = (int)r + 1; for (int y = -m; y <= m; y++) for (int x = -m; x <= m; x++) if (x * x + y * y <= r * r) menuPixel(dx + x, dy + y);
    }
    return;
  }
  const BigIcon& b = bigIcon(i);
  if (i == 0 && t > 0) cy -= (int)roundf(fabsf(sinf(t * 4)) * 1.2f);   // геймпад ледь підстрибує
  int w = (int)roundf(b.w / 4 * scale), h = (int)roundf(b.h / 4 * scale); float k = 4 / scale;
  if (i == 1 && t > 0.35f && vs.animSpeed != 3) {                      // шестерня повільно обертається (зуби повторюються кожні 45°)
    float a = fmodf((t - 0.35f) * 0.5f, 0.7854f), c = cosf(a), s = sinf(a);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float dx = x + 0.5f - w / 2.0f, dy = y + 0.5f - h / 2.0f; if (b.at((int)floorf((dx * c + dy * s) * k + b.w / 2.0f), (int)floorf((dy * c - dx * s) * k + b.h / 2.0f))) menuPixel(cx - w / 2 + x, cy - h / 2 + y); }
    return;
  }
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (b.at((int)((x + 0.5f) * k), (int)((y + 0.5f) * k))) menuPixel(cx - w / 2 + x, cy - h / 2 + y);
}
static float iconW(int i, float scale) { return i == 2 ? 17 * scale : (i == 0 ? GOS_GAMEPAD_W : GOS_GEAR_W) * scale; }

static float frameW = 58, frameWV = 0, frameH = 38, frameHV = 0;
static void drawMainBody(int oy) {
  const float en = enterT ? phase(enterT, 120, 480) : 1, born = en >= 1 ? 1 : max(0.02f, easeOutBack(en)), lz = launchT ? phase(launchT, 0, 170) : 0, zoom = lz * lz;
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
      int cx = CX + (int)roundf(off * STEP * (1 + zoom * 2 + (1 - min(1.0f, born)) * 1.6f)), cy = CY + (int)roundf(fabsf(off) * 3);
      float sc = (1 + easeInOutQuad(max(0.0f, 1 - fabsf(off)))) * (center ? born + zoom * 0.9f : min(1.0f, born));       // 1 — збоку, 2 — у центрі; росте плавно
      int hw = (int)(iconW(ii, sc) / 2) + 2, hh = (int)(8 * sc) + 2;
      // чорна «підкладка»: метеори пролітають позаду іконок
      u8g2.setDrawColor(0); { int x0 = max(0, cx - hw), x1 = min(128, cx + hw); if (x1 > x0) u8g2.drawBox(x0, cy - hh, x1 - x0, hh * 2); }
      if (center) {                                    // навколо рамки чисто: зоря впритул до неї виглядала брудом
        int fw = min(128, (int)roundf(frameW * born + (128 - frameW) * zoom) + 6); u8g2.drawBox(max(0, cx - fw / 2), 11 + oy, fw, 42);
      }
      u8g2.setDrawColor(1);
      drawItemIcon(ii, cx, cy, sc, center ? t : 0);
      if (center) {
        int fw = max(8, (int)roundf(frameW * born + (128 - frameW) * zoom)), fh = max(8, (int)roundf(min(40.0f, frameH * born) + (64 - frameH) * zoom));
        int fx = cx - fw / 2, fy = CY - fh / 2 + (int)(zoom * 1);       // y 12..49 — з відступом від ліній шапки (10) і підпису (53)
        u8g2.drawRFrame(fx, fy, fw, fh, 4);
        u8g2.drawRFrame(fx + 1, fy + 1, fw - 2, fh - 2, 3);   // рамка товщиною 2 px — більше «повітря» навколо іконки
      }
    }
  oy += (int)roundf((1 - easeOutCubic(enterT ? phase(enterT, 200, 380) : 1)) * 12 + zoom * 14);        // нижня смуга виїжджає знизу і ховається, коли пункт відкривається
  if (oy > 0 && (zoom > 0 || enterT) && oy >= 11) return;
  u8g2.drawLine(0, 53 + oy, 127, 53 + oy);
  { int b = (millis() / 500) & 1; for (int k = 0; k < 3; k++) { u8g2.drawPixel(5 - k, 58 + k - b + oy); u8g2.drawPixel(5 + k, 58 + k - b + oy); u8g2.drawPixel(122 - k, 60 - k + b + oy); u8g2.drawPixel(122 + k, 60 - k + b + oy); } }      // ↑ і ↓: там ще є меню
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
static const int TILE_X[5] = {3, 28, 53, 78, 103}, TILE_W = 22, TILE_Y = 14;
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

// ── Значки панелі ────────────────────────────────────────────────────────────
// Плитки як у швидких налаштуваннях телефона: вимкнено — рамка, увімкнено — плитка заливається знизу вгору,
// а значок на ній сам стає темним. Малюнки двопіксельні й відцентровані; цифра — шар, що оживає у вибраної плитки.
static const char* const A_SPEAKER[] = {"......#.......", ".....##....2..", "....###.....2.", "...####..1...2", "#######...1..2", "#######...1..2", "#######...1..2", "#######...1..2", "#######...1..2", "...####..1...2", "....###.....2.", ".....##....2..", "......#......."};
static const char* const A_MUTE[]    = {"......#.......", ".....##.......", "....###.......", "...####.......", "#######.##..##", "#######..####.", "#######...##..", "#######..####.", "#######.##..##", "...####.......", "....###.......", ".....##.......", "......#......."};
static const char* const A_TORCH[]   = {".1....1....1.", "..1...1...1..", ".............", "..#########..", "..#########..", "...#######...", "....#####....", "....##.##....", "....##.##....", "....#####....", "....#####....", "....#####....", ".....###....."};
static const char* const A_BULB[]    = {"....#####....", "..##.....##..", ".##.......##.", ".#...1.1...#.", ".#..1.1.1..#.", ".#..1.1.1..#.", ".##..1.1..##.", "..##.1.1.##..", "...#.1.1.#...", "...#######...", ".............", "...#######...", "....#####...."};
static const char* const A_BT[]      = {"....##...", "....###..", "#...#.##.", "##..#..##", ".##.#.##.", "..#####..", "...###...", "..#####..", ".##.#.##.", "##..#..##", "#...#.##.", "....###..", "....##..."};
static const char* const A_WIFI[]    = {"....3333333....", "..33333333333..", ".3333.....3333.", "333....2....333", ".3..2222222..3.", "...222222222...", "..222.....222..", "...2..###..2...", ".....#####.....", "......###......", ".......#......."};
struct TileArt { const char* const* rows; uint8_t n; };
static float glow[5];                                        // 0 — вимкнено, 1 — увімкнено, плавно
static void drawTileIcon(int i, int oy, bool sel) {
  const int x = TILE_X[i], hop = sel && vs.animSpeed != 3 && millis() - tLabelT < 240 ? (int)roundf(sinf((millis() - tLabelT) / 240.0f * 3.14159f) * 2) : 0, y = TILE_Y + oy - hop;
  animTo(glow[i], tileOn(i) ? 1.0f : 0.0f, 0.22f); const float g = glow[i];
  const bool live = sel && vs.animSpeed != 3; const uint32_t now = millis();
  if (y + TILE_W <= 0) return;
  u8g2.drawRFrame(x, max(y, 0), TILE_W, y < 0 ? TILE_W + y : TILE_W, y < 0 && TILE_W + y < 12 ? 0 : 5);
  const int fill = g > 0.98f ? TILE_W : g < 0.02f ? 0 : (int)roundf(g * TILE_W);
  if (fill) uiXorFill(x, y, TILE_W, fill, now);
  u8g2.setDrawColor(2);                                      // значок інвертує те, що під ним
  if (i == 0 && vs.panelTile) { if (y >= 0) u8g2.drawXBM(x + 3, y + 3, 16, 16, FIRST[vs.panelTile].icon); u8g2.setDrawColor(1); return; }
  static const TileArt ART[5] = {{A_SPEAKER, 13}, {A_TORCH, 13}, {A_BULB, 13}, {A_BT, 13}, {A_WIFI, 11}};
  TileArt a = i == 0 && !tileOn(0) ? TileArt{A_MUTE, 13} : ART[i];
  const int w = strlen(a.rows[0]), x0 = x + (TILE_W - w + 1) / 2, y0 = y + (TILE_W - a.n + 1) / 2;
  int layers = 3;
  if (live) layers = i == 4 || i == 0 ? (now / 260) % (i ? 4 : 3) + (i ? 1 : 0) : i == 1 ? (now / 300) % 3 > 0 : (now / 90) % 13 != 3;       // хвилі розходяться, промені блимають, нитка лампи мерехтить
  if (i == 2 && g < 0.5f) layers = 0;                        // вимкнена лампочка — без нитки
  for (int r = 0; r < a.n; r++) for (int c = 0; c < w; c++) { char ch = a.rows[r][c]; if (ch == '.' || (ch != '#' && ch - '0' > layers)) continue; if (y0 + r >= 0) u8g2.drawPixel(x0 + c, y0 + r); }
  u8g2.setDrawColor(1);
}

static void drawTop(int oy) {
  u8g2.setDrawColor(0); u8g2.drawBox(0, max(0, oy), 128, min(64, 64 + oy)); u8g2.setDrawColor(1);
  drawHeader(oy);
  springTo(tPos, tVel, (float)tIdx, 330, 24);
  animTo(batA, tBat ? 1.0f : 0.0f, 0.3f);
  // один курсор, що їде між іконками пружиною і в русі трохи «розтягується» в бік руху; до батареї — підлітає вгору
  float fp = constrain(tPos, 0.0f, 4.0f), k = batA, stretch = min(8.0f, fabsf(tVel) * 5.0f) * (1 - k);
  float cx = TILE_X[0] + (TILE_X[1] - TILE_X[0]) * fp + TILE_W / 2.0f;
  int cw = TILE_W + 4 + (int)roundf(stretch), cxl = constrain((int)roundf(cx - cw / 2.0f - (tVel > 0 ? stretch / 2 : -stretch / 2)), 0, 128 - cw);
  for (int i = 0; i < 5; i++) drawTileIcon(i, oy, !tBat && i == tIdx);
  if (k < 0.6f) {                                            // до батареї кільце стискається і гасне, а не їде поверх цифр
    int in = (int)(k * 18), yy = TILE_Y - 2 + oy + in; if (yy >= 0 && cw - 2 * in > 10) u8g2.drawRFrame(cxl + in, yy, cw - 2 * in, TILE_W + 4 - 2 * in, 6);
  }
  if (k > 0.5f && oy == 0) { int y = 12 + ((millis() / 300) & 1); for (int i = 0; i < 4; i++) u8g2.drawHLine(118 - i, y + i, 1 + 2 * i); }      // стрілка під батареєю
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
        case 4: setInvert(!invertColors); uiInvertAnimate(invertColors, TILE_X[0] + 11, 25); audioEvent(invertColors ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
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

// ═══════════════════════ Нижнє меню: стан системи ═══════════════════════════
static bool shOpen = false; static float shY = 0, shV = 0;   // 0 — сховане, 64 — повністю
static int sIdx = 0; static float sPos = 0, sVel = 0, sFill[4], sBar[3]; static uint32_t shT = 0;
bool launcherSheetOpen() { return shOpen && currentMode == MODE_MENU; }
static int brightPct() { return constrain(((displayBrightness - 50) * 100 + 102) / 205, 0, 100); }

static void drawSheet(int oy) {                              // oy — верх аркуша, 0..64
  const PowerInfo& pi = powerInfo(); const bool chg = pi.state == PWR_CHARGING; char b[24];
  u8g2.setDrawColor(0); u8g2.drawBox(0, oy, 128, 64 - oy); u8g2.setDrawColor(1);
  u8g2.setClipWindow(0, oy, 128, 64);
  u8g2.drawHLine(0, oy, 128); u8g2.setDrawColor(0); u8g2.drawHLine(54, oy, 20); u8g2.setDrawColor(1); u8g2.drawRBox(57, oy, 14, 3, 1);      // «ручка» шторки
  // батарея
  static float pct = 0; animTo(pct, (float)getBatteryPercent(), 0.15f);
  uiBattery(3, 5 + oy, 38, 16);
  snprintf(b, sizeof b, "%d", (int)roundf(pct)); u8g2.setFont(u8g2_font_logisoso16_tn); u8g2.drawStr(45, 21 + oy, b); int w = u8g2.getStrWidth(b);
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(47 + w, 21 + oy, "%");
  u8g2.setFont(u8g2_font_4x6_tf);
  auto right = [&](int y, const char* s) { u8g2.drawStr(126 - u8g2.getStrWidth(s), y + oy, s); };
  if (pi.meter && pi.state != PWR_PLUGGED) { snprintf(b, sizeof b, "%s%.0f mA", chg ? "+" : "", fabsf(pi.mA)); right(11, b); } else if (pi.state == PWR_PLUGGED) right(11, "on cable"); else { snprintf(b, sizeof b, "%.2f V", pi.volts); right(11, b); }
  uint32_t up = millis() / 1000;
  if (pi.meter && pi.minutes >= 0 && (up / 4) % 2 == 0 && pi.state != PWR_PLUGGED) snprintf(b, sizeof b, chg ? "full %dh%02d" : "%dh%02d left", pi.minutes / 60, pi.minutes % 60);
  else snprintf(b, sizeof b, up < 360000 ? "up %uh%02u" : "up %uh", (unsigned)(up / 3600), (unsigned)(up / 60 % 60));
  right(20, b);
  // шкали
  static const char* const G[3] = {"CPU", "RAM", "DISK"}; float v[3]; static float ram = 0, dsk = 0, tmp = 0; static uint32_t gt = 0;
  if (!gt || millis() - gt > 700) { gt = uiStamp(); size_t tot = fsTotalCached(), heap = ESP.getHeapSize(); tmp = chipTemp(); ram = heap ? 1 - (float)memFreeInternal() / heap : 0; dsk = tot ? (float)fsUsedCached() / tot : 0; }
  v[0] = tmp / 90; v[1] = ram; v[2] = dsk;
  for (int k = 0; k < 3; k++) {
    int x = 2 + k * 43; animTo(sBar[k], millis() - shT > 120u + k * 90 ? constrain(v[k], 0.0f, 1.0f) : 0, 0.16f);
    if (k == 0) snprintf(b, sizeof b, "%.0fC", tmp); else snprintf(b, sizeof b, "%d%%", (int)roundf(v[k] * 100));
    u8g2.drawStr(x, 31 + oy, G[k]); u8g2.drawStr(x + 38 - u8g2.getStrWidth(b), 31 + oy, b); uiBar(x, 33 + oy, 38, 5, sBar[k]);
  }
  // кнопки
  springTo(sPos, sVel, (float)sIdx, 330, 24);
  static const char* const N[4] = {"SAVE", "LIGHT", "SOUND", "MORE"};
  const float to[4] = {vs.powerSave == 2 ? 1.0f : 0.0f, brightPct() / 100.0f, buzVol / 5.0f, 0};
  for (int k = 0; k < 4; k++) {
    float in = easeOutBack(constrain((millis() - shT - 90 - k * 55.0f) / 260.0f, 0.0f, 1.0f)); int x = 3 + k * 32, y = 45 + oy + (int)roundf((1 - in) * 22);
    if (y > 63) continue;
    animTo(sFill[k], to[k], 0.25f); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawRFrame(x, y, 26, 15, 3);
    snprintf(b, sizeof b, k == 0 ? (vs.powerSave == 2 ? "on" : "auto") : k == 3 ? "info" : k == 2 && !buzVol ? "off" : "%d%%", k == 1 ? max(1, brightPct()) : buzVol * 20);
    if (k == 1 || k == 2) {                                  // яскравість і гучність — повзунок; вибрана кнопка показує число
      const char* s = k == sIdx ? b : N[k]; u8g2.drawStr(x + 13 - u8g2.getStrWidth(s) / 2, y + 7, s);
      u8g2.drawHLine(x + 4, y + 11, 18); u8g2.drawBox(x + 4, y + 10, (int)roundf(18 * sFill[k]), 3); continue;
    }
    u8g2.drawStr(x + 13 - u8g2.getStrWidth(N[k]) / 2, y + 7, N[k]); u8g2.drawStr(x + 13 - u8g2.getStrWidth(b) / 2, y + 13, b);
    int fw = (int)roundf(24 * sFill[k]); if (fw > 0) { u8g2.setDrawColor(2); u8g2.drawBox(x + 1, y + 1, fw, 13); u8g2.setDrawColor(1); }
  }
  if (oy < 8) { float st = min(6.0f, fabsf(sVel) * 4); u8g2.drawRFrame((int)roundf(1 + sPos * 32 - (sVel < 0 ? 0 : st)), 43 + oy, 30 + (int)st, 19, 5); }
  u8g2.setMaxClipWindow();
}

static void sheetActivate() {
  switch (sIdx) {
    case 0: vs.powerSave = vs.powerSave == 2 ? 1 : 2; settingsSave(); audioEvent(vs.powerSave == 2 ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
    case 1: { int p = brightPct(); p = p < 25 ? 25 : p < 50 ? 50 : p < 75 ? 75 : p < 100 ? 100 : 5; displayBrightness = 50 + (205 * p + 50) / 100; u8g2.setContrast(displayBrightness); saveSettings(); audioEvent(SND_NAV); break; }
    case 2: buzVol = (buzVol + 1) % 6; audioSetVolume(buzVol); saveSettings(); audioEvent(SND_TOGGLE_ON); break;
    case 3: audioEvent(SND_SELECT); navGo(MODE_BATTERY_INFO); break;
  }
}

// ═══════════════════════ Цикл головного екрана ══════════════════════════════
void launcherMainRun() {
  if (navJustEntered()) { mPos = mIdx; mVel = 0; selT = millis(); }
  springTo(topY, topV, topOpen ? 64.0f : 0.0f, 210, 20);
  springTo(shY, shV, shOpen ? 64.0f : 0.0f, 230, 25);
  if (enterT && millis() - enterT > 900) enterT = 0;
  if (launchT && millis() - launchT > 170) { launchT = 0; navGo(MAIN[mIdx].mode); return; }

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
  } else if (shOpen) {
    int old = sIdx;
    if (keyRepeat(BTN_LEFT) && sIdx > 0) sIdx--;
    if (keyRepeat(BTN_RIGHT) && sIdx < 3) sIdx++;
    if (sIdx != old) audioEvent(SND_NAV);
    if (keyPressed(BTN_A)) sheetActivate();
    if (keyPressed(BTN_UP) || keyPressed(BTN_B)) { shOpen = false; audioEvent(SND_BACK); }
  } else if (topY < 2 && shY < 2 && !launchT) {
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
    else if (keyPressed(BTN_DOWN)) { shOpen = true; shT = millis(); sIdx = 0; sPos = 0; for (float& f : sBar) f = 0; audioEvent(SND_SELECT); }
    else if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); if (vs.animSpeed == 3) { navGo(MAIN[mIdx].mode); return; } launchT = uiStamp(); enterT = 0; }
  }
  if (currentMode != MODE_MENU) return;

  u8g2.clearBuffer();
  u8g2.setFontMode(1); u8g2.setBitmapMode(1);
  int ty = (int)roundf(topY);
  const int sy = constrain((int)roundf(shY), 0, 64);
  if (ty < 63 && sy < 64) {
    if (enterT) drawWarp();
    int hy = ty - (int)roundf((1 - easeOutCubic(enterT ? phase(enterT, 200, 380) : 1)) * 12 + (launchT ? phase(launchT, 0, 170) : 0) * 12);     // шапка виїжджає після заставки, ховається при відкритті
    if (hy > -11) drawHeader(hy);
    drawMainBody(ty);
  }
  if (ty > 0) drawTop(ty - 64);
  if (sy > 0) drawSheet(64 - sy);
  u8g2.sendBuffer();
}

// Відкрити одразу верхнє меню (повернення з Wi-Fi / ліхтарика)
void launcherOpenPanel() { topOpen = true; topY = 64; }
void launcherEnter() { if (vs.animSpeed != 3) { enterT = uiStamp(); skyInit = false; } }      // одразу після заставки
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
void launcherReset() { extern void luaAppsReset(); luaAppsReset(); mIdx = 0; mPos = 0; topOpen = false; topY = 0; shOpen = false; shY = 0; launchT = 0; enterT = 0; tIdx = 4; tPos = 4; tBat = false; gamesL = UiList(); appsL = UiList(); }
