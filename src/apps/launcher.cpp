// GameOS — головне меню і верхнє меню (дизайн voltimeter, Lopaka) + списки ігор і програм
// ──────────────────────────────────────────────────────────────────────────────
// Головне: карусель Games / Settings / Other. ←/→ — гортати, A — відкрити,
//          ↑ — верхнє меню (виїжджає згори, як шторка в телефоні), ↓ — стан системи (виїжджає знизу).
// Верхнє:  звук (або інша функція — утримати A), ліхтарик, світлодіод, Bluetooth, Wi-Fi. ←/→ — вибір, A — дія,
//          ↑ — батарея: A — економія, утримати A — подробиці. ↓ або B — сховати.
// Нижнє:   споживання з графіком за хвилину, заряд і швидкі кнопки: економія, яскравість, звук, світлодіод, подробиці. ↑ або B — сховати.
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

// Великі значки — не картинки, а формули: за будь-якого розміру й кута краї рівні, тому центральний значок плавно росте,
// шестерня крутиться без «сходинок», а геймпад погойдується. Координати — в одиницях 24×16 для геймпада.
static bool inCapsule(float x, float y, float ax, float ay, float bx, float by, float r) { float dx = bx - ax, dy = by - ay, k = constrain(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f); x -= ax + dx * k; y -= ay + dy * k; return x * x + y * y < r * r; }
// Корпус геймпада рахується один раз у вчетверо більшій точності, далі лише читається під потрібним кутом; кнопки — формулою
static const int PAD_W = 100, PAD_H = 68; static uint8_t padBody[PAD_W * PAD_H / 8 + 1]; static bool padReady = false;
static void padMake() {
  padReady = true; for (int y = 0; y < PAD_H; y++) for (int x = 0; x < PAD_W; x++) {
    const float g = fabsf((x + 0.5f - PAD_W / 2) / 4), v = (y + 0.5f - PAD_H / 2) / 4; if (!inCapsule(g, v, 0, -2.0f, 5.9f, -2.0f, 5.7f) && !inCapsule(g, v, 7.4f, -1, 9.2f, 5.0f, 2.75f)) continue;
    if (fabsf(g - 1.3f) < 0.75f && fabsf(v + 3.6f) < 0.4f) continue; const int i = y * PAD_W + x; padBody[i >> 3] |= 1 << (i & 7);
  }
}
static inline bool padAt(float x, float y, int press, int arm) {      // press — яка з чотирьох кнопок натиснута, arm — який бік хрестовини
  const int bx = (int)(x * 4 + PAD_W / 2), by = (int)(y * 4 + PAD_H / 2); if ((unsigned)bx >= (unsigned)PAD_W || (unsigned)by >= (unsigned)PAD_H) return false; const int i = by * PAD_W + bx; if (!(padBody[i >> 3] >> (i & 7) & 1)) return false;
  const float dy = y + 2.0f; if (dy < -3.7f || dy > 3.7f) return true;
  if (x < 0) { const float dx = x + 6.1f, w = 0.95f, l = 2.75f; if (dx < -3.7f || dx > 3.7f) return true; if (dx > -w && dx < w && dy > (arm == 0 ? -l - 0.6f : -l) && dy < (arm == 2 ? l + 0.6f : l)) return false; return !(dy > -w && dy < w && dx > (arm == 3 ? -l - 0.6f : -l) && dx < (arm == 1 ? l + 0.6f : l)); }
  const float dx = x - 6.1f; if (dx < -3.7f || dx > 3.7f) return true; const float ax = fabsf(dx), ay = fabsf(dy); const bool side = ax > ay; const int k = side ? (dx > 0 ? 1 : 3) : (dy < 0 ? 0 : 2); const float ex = side ? ax - 2.15f : ax, ey = side ? ay : ay - 2.15f, r = k == press ? 1.45f : 1.0f; return ex * ex + ey * ey >= r * r;
}
static void drawItemIcon(int i, int cx, int cy, float scale, float t) {
  if (!i && !padReady) padMake();
  const bool still = t <= 0 || vs.animSpeed == 3; const int hw = (int)ceilf((i ? 8.9f : 11.8f) * scale) + 1, hh = (int)ceilf((i ? 8.9f : 7.6f) * scale) + 1;
  float a = 0; int press = -1, arm = -1; float hop[4] = {0, 0, 0, 0}, spin = 0.7854f;
  if (!still && i == 0) { a = sinf(t * 2.2f) * 0.08f * min(1.0f, t); int s = (int)(t * 3.2f); press = s % 8 < 4 ? s % 4 : -1; arm = s % 8 >= 4 ? s % 4 : -1; cy -= (int)roundf(fabsf(sinf(t * 2.2f)) * 1.0f); }
  if (!still && i == 1 && t > 0.2f) a = fmodf((t - 0.2f) * 0.55f, 0.7854f);
  if (!still && i == 2) { float c = fmodf(t, 2.6f); for (int k = 0; k < 3; k++) { float h = (c - 0.2f - k * 0.16f) / 0.36f; if (h > 0 && h < 1) hop[k] = sinf(h * 3.14159f) * 1.7f; } float s = constrain((c - 0.9f) / 0.7f, 0.0f, 1.0f); spin += easeInOutQuad(s) * 1.5708f; }
  const float c = cosf(a), s = sinf(a), inv = (i == 0 ? 1.1f : 1.05f) / scale, sc = cosf(spin), ss = sinf(spin); uint8_t* const buf = u8g2.getBufferPtr();
  for (int y = max(-hh, -cy); y < hh && cy + y < 64; y++) {
    const float py = (y + 0.5f) * inv; uint8_t* const row = buf + ((cy + y) >> 3) * 128; const uint8_t bit = 1 << ((cy + y) & 7);
    for (int x = max(-hw, -cx); x < hw && cx + x < 128; x++) {
      const float px = (x + 0.5f) * inv, u = px * c + py * s, v = py * c - px * s; bool on;
      if (i == 0) on = padAt(u, v, press, arm);
      else if (i == 1) { const float r2 = u * u + v * v; on = r2 > 8.6f && r2 < 38; if (r2 >= 38 && r2 < 70) {      // зубці: cos(8a) без тригонометрії — тричі подвоєний кут
          float C = (u * u - v * v) / r2; C = 2 * C * C - 1; C = 2 * C * C - 1; on = r2 < (C > 0.05f ? 70 : 38 + (C + 0.45f) * 40); } }
      else {                                                 // чотири плитки; права верхня — ромб, що перевертається
        const bool r = u > 0, b = v > 0; const int k = b * 2 + r; float ex = u - (r ? 4.15f : -4.15f), ey = v - (b ? 4.15f : -4.15f) + (k == 1 ? 0 : hop[k == 0 ? 1 : k == 2 ? 0 : 2]);
        if (k == 1) { const float m = ex * sc + ey * ss; ey = ey * sc - ex * ss; ex = m; } ex = fabsf(ex); ey = fabsf(ey); const float h = k == 1 ? 3.0f : 3.45f; on = ex < h && ey < h && ex + ey < 2 * h - 1.0f;
      }
      if (on) row[cx + x] |= bit;
    }
  }
}
static float iconW(int i, float scale) { return (i == 0 ? 24 : 17) * scale; }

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
  { int b = (millis() / 500) & 1, ux = vs.showFps ? 19 : 5; for (int k = 0; k < 3; k++) { u8g2.drawPixel(ux - k, 58 + k - b + oy); u8g2.drawPixel(ux + k, 58 + k - b + oy); u8g2.drawPixel(122 - k, 60 - k + b + oy); u8g2.drawPixel(122 + k, 60 - k + b + oy); } }      // ↑ і ↓: там ще є меню
  // підпис виїжджає в напрямку гортання
  u8g2.setFont(u8g2_font_6x10_tf);
  float lt = min(1.0f, (millis() - labelT) / 220.0f), e = easeOutCubic(lt);
  u8g2.setClipWindow(vs.showFps ? 24 : 10, max(0, 54 + oy), 118, 64);
  if (lt < 0.7f) u8g2.drawStr(64 - u8g2.getStrWidth(MAIN[labelPrev].name) / 2 - (int)(e * 60 * labelDir), 62 + oy, MAIN[labelPrev].name);
  u8g2.drawStr(64 - u8g2.getStrWidth(MAIN[mIdx].name) / 2 + (int)((1 - e) * 60 * labelDir), 62 + oy, MAIN[mIdx].name);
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
  if (i == 0 && vs.panelTile) { if (y >= 0) uiIconLive(x + 3, y + 3, FIRST[vs.panelTile].icon, sel); u8g2.setDrawColor(1); return; }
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
static int sIdx = 0; static float sPos = 0, sVel = 0, sFill[5]; static uint32_t shT = 0, sTouch = 0;
bool launcherSheetOpen() { return shOpen && currentMode == MODE_MENU; }
static int brightPct() { return constrain(((displayBrightness - 50) * 100 + 102) / 205, 0, 100); }
static int ledPct() { return ledEnabled ? max(1, (ledBrightness * 100 + 127) / 255) : 0; }

#if HAS_INA226
// Споживання за останню хвилину: одна точка на секунду, пишеться завжди, тож графік уже повний, коли шторку відкрито
static const int LOAD_N = 58; static int16_t loadH[LOAD_N]; static int loadN = 0, loadAt = 0; static uint32_t loadT = 0;
void launcherPowerSample() {
  const PowerInfo& pi = powerInfo(); if (!pi.meter || (loadT && millis() - loadT < 1000)) return; loadT = uiStamp();
  loadH[loadAt] = (int16_t)constrain(fabsf(pi.mA), 0.0f, 3000.0f); loadAt = (loadAt + 1) % LOAD_N; loadN = min(loadN + 1, LOAD_N);
}
static void drawLoad(int x, int y, int w, int h, float in) {      // стовпчик на секунду, над ними лінія; праворуч — «зараз»
  static float top = 200; int peak = 60; for (int k = 0; k < loadN; k++) peak = max(peak, (int)loadH[k]); animTo(top, peak * 1.15f, 0.12f);
  const float frac = loadT ? min(1.0f, (millis() - loadT) / 1000.0f) : 0; u8g2.setClipWindow(max(0, x), max(0, y), min(128, x + w), min(64, y + h + 1));
  for (int gx = x + w - 1 - (int)(frac * 1) % 8; gx > x; gx -= 8) u8g2.drawPixel(gx, y + h / 2);
  int py = -1; for (int k = 0; k < loadN && k < w; k++) {
    int v = loadH[(loadAt - 1 - k + LOAD_N * 2) % LOAD_N], hh = max(1, (int)(v / top * (h - 1) * constrain(in * 1.6f - k * 0.6f / w, 0.0f, 1.0f))), X = x + w - 1 - k, Y = y + h - hh;
    u8g2.drawPixel(X, Y); if (py >= 0 && abs(py - Y) > 1) u8g2.drawVLine(X, min(py, Y), abs(py - Y)); py = Y;
    for (int q = Y + 2; q < y + h; q++) if (((q + X) & 1) == 0 && (q > Y + h / 3 ? (q & 1) == 0 : true)) u8g2.drawPixel(X, q);
  }
  if (loadN && (millis() / 250) & 1) { int Y = y + h - max(1, (int)(loadH[(loadAt - 1 + LOAD_N) % LOAD_N] / top * (h - 1))); u8g2.drawBox(x + w - 3, Y - 1, 3, 3); }
  u8g2.setMaxClipWindow();
}
#else
void launcherPowerSample() {}
static void drawLoad(int, int, int, int, float) {}
#endif

static const uint8_t* const SHEET_IC[5] = {ICON_BATTERY, ICON_SUN, ICON_SPEAKER, ICON_LED, ICON_INFO};
static void sheetLabel(int k, char* b, size_t n) {
  switch (k) {
    case 0: snprintf(b, n, "Power saving: %s", vs.powerSave == 2 ? "on" : vs.powerSave == 1 ? "at 20%" : "off"); break;
    case 1: snprintf(b, n, "Screen light: %d%%", max(1, brightPct())); break;
    case 2: snprintf(b, n, buzVol ? "Sound: %d%%" : "Sound: off", buzVol * 20); break;
    case 3: snprintf(b, n, ledEnabled ? "LED light: %d%%" : "LED light: off", ledPct()); break;
    default: snprintf(b, n, "Battery details"); break;
  }
}
static void drawSheet(int oy) {                              // oy — верх аркуша, 0..64
  const PowerInfo& pi = powerInfo(); const bool chg = pi.state == PWR_CHARGING, plug = pi.state == PWR_PLUGGED; char b[40]; const uint32_t now = millis(), age = now - shT;
  u8g2.setDrawColor(0); u8g2.drawBox(0, oy, 128, 64 - oy); u8g2.setDrawColor(1);
  u8g2.drawHLine(0, oy, 128); u8g2.setDrawColor(0); u8g2.drawHLine(54, oy, 20); u8g2.setDrawColor(1); u8g2.drawRBox(57, oy, 14, 3, 1);      // «ручка» шторки
  const float in = easeOutCubic(constrain((age - 60.0f) / 420.0f, 0.0f, 1.0f));
  // споживання: велике число доганяє справжнє, поруч — остання хвилина
  static float num = 0; const bool amps = pi.meter && !plug; const float want = amps ? fabsf(pi.mA) : (float)getBatteryPercent(); if (age < 60) num = 0; animTo(num, want, 0.16f);
  snprintf(b, sizeof b, "%d", (int)roundf(num)); u8g2.setFont(u8g2_font_logisoso16_tn); u8g2.drawStr(3, 21 + oy, b); const int nw = u8g2.getStrWidth(b);
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(6 + nw, 21 + oy, amps ? "mA" : "%");
  if (chg && oy < 50) u8g2.drawXBM(20 + nw, 6 + oy - (int)((now / 300) & 1), 16, 16, ICON_BOLT);
  if (pi.meter) { drawLoad(68, 6 + oy, 57, 16, in); u8g2.drawHLine(68, 23 + oy, (int)(57 * in)); } else uiBattery(78, 7 + oy, 44, 16);
  // рядок подробиць: сторінки змінюються самі, кожна виїжджає знизу
  if (oy < 34) {
    static char pg[3][40]; static uint32_t pt = 0; static float tmp = 0, ram = 0, dsk = 0; if (!pt || now - pt > 700) { pt = uiStamp(); size_t tot = fsTotalCached(), heap = ESP.getHeapSize(); tmp = chipTemp(); ram = heap ? 100 - 100.0f * memFreeInternal() / heap : 0; dsk = tot ? 100.0f * fsUsedCached() / tot : 0; }
    const uint32_t up = now / 1000; if (amps) snprintf(pg[0], 40, "%.2f W  %.2f V  %d%%", pi.volts * fabsf(pi.mA) / 1000, pi.volts, getBatteryPercent()); else snprintf(pg[0], 40, plug ? "on cable  %.2f V" : "%.2f V", pi.volts);
    if (amps && pi.minutes >= 0) snprintf(pg[1], 40, chg ? "full in %dh%02d  used %.0f mAh" : "%dh%02d left  used %.0f mAh", pi.minutes / 60, pi.minutes % 60, pi.mAhUsed); else snprintf(pg[1], 40, "working for %uh%02u", (unsigned)(up / 3600), (unsigned)(up / 60 % 60));
    snprintf(pg[2], 40, "%.0fC  RAM %.0f%%  disk %.0f%%", tmp, ram, dsk);
    const uint32_t cyc = age % 9600; const int p = cyc / 3200; const float e = easeOutCubic(min(1.0f, (cyc % 3200) / 260.0f)); u8g2.setFont(u8g2_font_4x6_tf); u8g2.setClipWindow(0, max(0, 25 + oy), 128, min(64, 33 + oy));
    if (e < 1 && age > 3200) u8g2.drawStr(3, 31 + oy - (int)(e * 8), pg[(p + 2) % 3]); u8g2.drawStr(3, 31 + oy + (int)((1 - e) * 8), pg[p]); for (int k = 0; k < 3; k++) if (k == p) u8g2.drawBox(116 + k * 4, 28 + oy, 2, 2); else u8g2.drawPixel(116 + k * 4, 29 + oy); u8g2.setMaxClipWindow();
  }
  // заряд смугою; щойно курсор рушив або кнопку натиснуто — на її місці назва і значення
  if (oy < 26) {
    static float tell = 0; animTo(tell, sTouch && now - sTouch < 1800 ? 1.0f : 0.0f, 0.22f); u8g2.setClipWindow(0, 34 + oy, 128, min(64, 42 + oy)); const int dy = (int)roundf(tell * 9);
    if (tell < 0.98f) { static float bar = 0; animTo(bar, age > 150 ? getBatteryPercent() / 100.0f : 0, 0.12f); const int y = 36 + oy - dy, w = (int)roundf(118 * constrain(bar, 0.0f, 1.0f)); u8g2.drawRFrame(3, y - 1, 122, 6, 2); u8g2.drawBox(5, y + 1, w, 2); if (chg) { u8g2.setDrawColor(0); for (int x = 5 + (now / 60) % 8; x < 5 + w; x += 8) u8g2.drawVLine(x, y + 1, 2); u8g2.setDrawColor(1); } }
    if (tell > 0.02f) { sheetLabel(sIdx, b, sizeof b); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(64 - u8g2.getStrWidth(b) / 2, 41 + oy + 9 - dy, b); } u8g2.setMaxClipWindow();
  }
  // п'ять плиток, як у верхній панелі
  springTo(sPos, sVel, (float)sIdx, 330, 24);
  const float to[5] = {vs.powerSave == 2 ? 1.0f : 0.0f, brightPct() / 100.0f, buzVol / 5.0f, ledPct() / 100.0f, 0}; const int H = 18;
  for (int k = 0; k < 5; k++) {
    float f = easeOutBack(constrain((age - 90 - k * 45.0f) / 260.0f, 0.0f, 1.0f)); if (age < 90 + k * 45u) f = 0; const int x = TILE_X[k], y = 44 + oy + (int)roundf((1 - f) * 22); if (y > 63) continue;
    animTo(sFill[k], to[k], 0.25f); const bool level = k > 0 && k < 4; u8g2.drawRFrame(x, y, TILE_W, H, 4);
    if (level) { const int h = (int)roundf(sFill[k] * (H - 6)); for (int q = 0; q < H - 6; q += 2) if (y + 3 + q < 64) u8g2.drawPixel(x + 19, y + 3 + q); if (h > 0) u8g2.drawBox(x + 18, y + H - 3 - h, 2, h); }      // рівень — стовпчик праворуч від значка
    else if (sFill[k] > 0.05f) { const int h = (int)roundf(sFill[k] * (H - 2)); u8g2.drawBox(x + 1, y + H - 1 - h, TILE_W - 2, h); if (sFill[k] > 0.6f) u8g2.setDrawColor(0); }
    if (y + 1 < 64) uiIconLive(x + (level ? 1 : 3), y + 1, SHEET_IC[k], k == sIdx); u8g2.setDrawColor(1);
  }
  if (oy < 6 && age > 260) { float st = min(8.0f, fabsf(sVel) * 5); const int w = TILE_W + 4 + (int)st; u8g2.drawRFrame(constrain((int)roundf(TILE_X[0] - 2 + sPos * 25 - (sVel < 0 ? 0 : st)), 0, 128 - w), 42 + oy, w, 22, 6); }
}

static void sheetActivate(bool longPress) {
  sTouch = uiStamp();
  switch (sIdx) {
    case 0: vs.powerSave = vs.powerSave == 2 ? 1 : 2; settingsSave(); audioEvent(vs.powerSave == 2 ? SND_TOGGLE_ON : SND_TOGGLE_OFF); break;
    case 1: { int p = brightPct(); p = p < 25 ? 25 : p < 50 ? 50 : p < 75 ? 75 : p < 100 ? 100 : 5; displayBrightness = 50 + (205 * p + 50) / 100; u8g2.setContrast(displayBrightness); saveSettings(); audioEvent(SND_NAV); break; }
    case 2: buzVol = longPress ? 0 : (buzVol + 1) % 6; audioSetVolume(buzVol); saveSettings(); audioEvent(SND_TOGGLE_ON); break;
    case 3: {                                                // коротко — яскравіше по колу, утримати — вимкнути
      if (longPress || ledPct() >= 100) { ledEnabled = false; setLed(0, 0, 0); audioEvent(SND_TOGGLE_OFF); if (ledBrightness > 250) ledBrightness = 38; }
      else { static const uint8_t ST[5] = {13, 38, 89, 153, 255}; if (!ledEnabled) ledEnabled = true; else { int k = 0; while (k < 4 && ST[k] <= ledBrightness) k++; ledBrightness = ST[k]; } audioEvent(SND_TOGGLE_ON); }
      saveSettings(); break; }
    case 4: audioEvent(SND_SELECT); navGo(MODE_BATTERY_INFO); break;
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
    if (keyRepeat(BTN_RIGHT) && sIdx < 4) sIdx++;
    if (sIdx != old) { audioEvent(SND_NAV); sTouch = uiStamp(); }
    if (keyHeldMs(BTN_A) >= 600) { keyConsume(BTN_A); sheetActivate(true); } else if (keyTapped(BTN_A, 600)) sheetActivate(false);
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
    else if (keyPressed(BTN_DOWN)) { shOpen = true; shT = millis(); sIdx = 0; sPos = 0; sVel = 0; sTouch = 0; for (float& f : sFill) f = 0; audioEvent(SND_SELECT); }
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
#if HAS_PSRAM
  {"Toys", ICON_STAR, MODE_TOYS, "just for fun"},
#endif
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
