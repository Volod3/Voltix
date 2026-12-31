// GameOS — «Про систему»
// ←/→ — сторінки: стара картинка GameOS, 3D-модель приставки, автор, що всередині, пристрій, мережа, кнопки, секрети, титри.
// На моделі: ↑/↓ — нахил, A — розкрутити.
// Пасхалки (сторінка Secrets рахує знайдені): код Konami (↑↑↓↓←→←→ B A) — «дощ»; 7 разів A на логотипі — режим розробника;
//           розкрутити модель до запаморочення; додивитись титри.
#include "../voltix.h"
#include "../system/net.h"
#include <WiFi.h>

#include "../system/boot_logo.h"

static int page = 0; static float pageX = 0, pageV = 0;
static const int PAGES = 9;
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
static void px(int x, int y) { if (x >= 0 && x < 128 && y >= 0 && y < 60) u8g2.drawPixel(x, y); }
static float noise(int n) { uint32_t h = (uint32_t)n * 2654435761u; h ^= h >> 15; h *= 2246822519u; return ((h ^ h >> 13) & 1023) / 1023.0f; }   // те саме число — той самий випадок
static bool egg(int i) { return vs.eggsFound[i] || (i == 1 && vs.devMode); }
static void eggFound(int i, const char* name) { if (vs.eggsFound[i]) return; vs.eggsFound[i] = true; settingsSave(); uiToast(name, ICON_STAR, 2000); audioEvent(SND_SUCCESS); }
static void title(int ox, const char* t) {
  u8g2.setFont(UI_FONT); if (ox + 3 >= 0) uiDrawUTF8(ox + 3, 9, t);
  int x0 = max(0, ox), x1 = min(127, ox + 127); if (x1 > x0) u8g2.drawHLine(x0, 11, x1 - x0);
}

// ── 1. Стара картинка GameOS: рядки напису з'їжджаються з двох боків, під ним біжить дорога; A — хвиля по літерах ──
static float ripple = 0;
static void pageLogo(int ox) {
  float t = (millis() - enterT) / 1000.0f; int x0 = max(0, ox), x1 = min(128, ox + 128);
  if (x1 > x0) u8g2.drawBox(x0, 0, x1 - x0, 60);
  ripple *= powf(0.12f, uiDt());
  for (int y = 0; y < GOS_BIGLOGO_H; y++) {
    float in = easeOutCubic(constrain((t - y * 0.025f) / 0.55f, 0.0f, 1.0f));
    blit(ox + 7 + (int)roundf((1 - in) * (y & 1 ? 130 : -130) + sinf(y * 0.75f + t * 16) * ripple * 5), 6 + y, GOS_BIGLOGO_W, 1, GOS_BIGLOGO + y * ((GOS_BIGLOGO_W + 7) / 8), 0);
  }
  float g = fmodf(t, 2.5f) / 0.45f;                                    // відблиск раз на 2,5 с
  if (g < 1 && t > 1) for (int y = 0; y < 13; y++) for (int w = 0; w < 3; w++) px(ox + 2 + (int)(g * 124) + w + (12 - y) / 2, 5 + y);
  u8g2.setDrawColor(0);
  int ul = (int)(easeOutCubic(constrain((t - 0.6f) / 0.5f, 0.0f, 1.0f)) * 50);
  for (int x = 64 - ul; x < 64 + ul; x++) px(ox + x, 19 + (int)roundf(sinf(x * 0.3f + t * 12) * ripple * 1.6f));
  u8g2.setFont(u8g2_font_helvB08_tr);
  const char* v = "V" VOLTIX_VERSION; int vx = ox + 64 - u8g2.getStrWidth(v) / 2;
  if (vx >= 0 && vx < 110) u8g2.drawStr(vx, 30, v);
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* l = vs.devMode ? "developer mode on" : "handheld console OS"; int lx = ox + 64 - u8g2.getStrWidth(l) / 2;
  if (lx >= 0 && lx < 100) u8g2.drawStr(lx, 38, l);
  // дорога-сітка: смуги біжать на нас, далі — гори
  float open = easeOutCubic(constrain((t - 0.4f) / 0.7f, 0.0f, 1.0f)); int hw = (int)(64 * open);
  for (int x = 64 - hw; x < 64 + hw; x++) { px(ox + x, 45); int m = (int)(fabsf(sinf(x * 0.13f)) * 3 + fabsf(sinf(x * 0.057f + 1)) * 3 * fabsf(x - 64) / 64); if (abs(x - 64) > 22) px(ox + x, 45 - m); }
  for (int y = 46; y < 60; y++) for (int k = -9; k <= 9; k++) { int x = 64 + (int)roundf(k * (y - 43) * 0.95f); if (abs(x - 64) < hw) px(ox + x, y); }
  for (int k = 0; k < 5; k++) { float z = (k + fmodf(t * 1.6f, 1.0f)) / 5; int y = 45 + (int)(z * z * 15); for (int x = 64 - hw; x < 64 + hw; x++) px(ox + x, y); }
  u8g2.setDrawColor(1);
}

// ── Модель приставки: суцільна, невидимі грані сховані, боки затінені; на екрані — обличчя ──
static float yaw = -0.7f, spin = 1, pitch = 0.2f, pitchT = 0.2f;
struct Pt { int x, y; };
static int area2(const Pt* q, int n) { int a = 0; for (int i = 0; i < n; i++) { const Pt &p = q[i], &r = q[(i + 1) % n]; a += p.x * r.y - r.x * p.y; } return a; }
static void seg(Pt a, Pt b) { int n = max(1, max(abs(a.x - b.x), abs(a.y - b.y))); for (int i = 0; i <= n; i++) px(a.x + (b.x - a.x) * i / n, a.y + (b.y - a.y) * i / n); }
static void ring(const Pt* q, int n) { for (int i = 0; i < n; i++) seg(q[i], q[(i + 1) % n]); }
static void shade(const Pt* q, int n, int step) {                       // опукла грань; step: 0 — чорна, 2 — шахівка, 4 — рідкі крапки
  int y0 = 99, y1 = -99; for (int i = 0; i < n; i++) { y0 = min(y0, q[i].y); y1 = max(y1, q[i].y); }
  for (int y = max(0, y0); y <= min(59, y1); y++) {
    int a = 999, b = -999;
    for (int i = 0; i < n; i++) { Pt p = q[i], r = q[(i + 1) % n]; if (p.y > r.y) { Pt s = p; p = r; r = s; } if (y < p.y || y > r.y) continue; int x = p.y == r.y ? p.x : p.x + (r.x - p.x) * (y - p.y) / (r.y - p.y); a = min(a, min(x, p.y == r.y ? r.x : x)); b = max(b, max(x, p.y == r.y ? r.x : x)); }
    for (int x = a; x <= b; x++) { bool on = step == 2 ? (x + y) & 1 : step == 4 ? !(y & 1) && !((x + y) & 3) : false; u8g2.setDrawColor(on); px(x, y); }
  }
  u8g2.setDrawColor(1);
}
static void pageModel(int ox) {
  yaw += uiDt() * spin; if (yaw > 6.2832f) yaw -= 6.2832f; animTo(spin, 1, 0.02f); animTo(pitch, pitchT, 0.15f);
  if (ox <= -100 || ox >= 100) return;
  const float t = (millis() - pageT) / 1000.0f, cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), grow = easeOutBack(min(1.0f, t / 0.5f)), bob = sinf(millis() / 600.0f) * 1.5f;
  const bool dizzy = spin > 9;
  auto prj = [&](float x, float y, float z) { float X = x * cy + z * sy, Z = -x * sy + z * cy, Y = y * cp - Z * sp; Z = y * sp + Z * cp; float k = 240 / (240 + Z) * grow; return Pt{ox + 64 + (int)roundf(X * k), 25 + (int)roundf(Y * k + bob)}; };
  for (int i = 0; i < 18; i++) { float z = fmodf(noise(i) + t * 0.12f * (1 + spin / 6), 1.0f), a = noise(i + 40) * 6.2832f; px(ox + 64 + (int)(cosf(a) * z * 80), 26 + (int)(sinf(a) * z * 46)); }   // зірки летять повз
  const int sw = (int)((8 + 32 * fabsf(cy)) * grow); for (int y = -2; y <= 2; y++) for (int x = -sw; x <= sw; x++) if (((x + y) & 1) && x * x * 9 + y * y * sw * sw < 9 * sw * sw) px(ox + 64 + x, 54 + y);   // тінь
  static const int8_t E[8][2] = {{-33, -18}, {33, -18}, {38, -13}, {38, 13}, {33, 18}, {-33, 18}, {-38, 13}, {-38, -13}};
  const float D = 6; Pt f[8], b[8], r[8]; for (int i = 0; i < 8; i++) { f[i] = prj(E[i][0], E[i][1], -D); b[i] = prj(E[i][0], E[i][1], D); }
  for (int i = 0; i < 8; i++) { int j = (i + 1) & 7; Pt q[4] = {f[j], f[i], b[i], b[j]}; if (area2(q, 4) <= 0) continue; shade(q, 4, E[i][1] + E[j][1] < 0 ? 4 : 2); ring(q, 4); }
  auto quad = [&](float x0, float y0, float x1, float y1, float z) { Pt q[4] = {prj(x0, y0, z), prj(x1, y0, z), prj(x1, y1, z), prj(x0, y1, z)}; ring(q, 4); };
  if (area2(f, 8) > 0) {
    shade(f, 8, 0); ring(f, 8); quad(-17, -13, 17, 8, -D);
    const bool blink = millis() % 2600 < 130;
    for (int s = -1; s <= 1; s += 2) {                                 // очі: кліпають, а від обертання — хрестиками
      if (dizzy) { seg(prj(s * 7 - 2.5f, -8, -D), prj(s * 7 + 2.5f, -3, -D)); seg(prj(s * 7 + 2.5f, -8, -D), prj(s * 7 - 2.5f, -3, -D)); }
      else for (int k = 0; k < 3; k++) seg(prj(s * 7 - 1 + k, blink ? -5 : -8, -D), prj(s * 7 - 1 + k, blink ? -5 : -4, -D));
    }
    Pt o = prj(-7, dizzy ? 3 : 1, -D); for (int i = 1; i <= 7; i++) { float x = -7 + i * 2; Pt n = prj(x, dizzy ? 3 + sinf(i * 1.8f) * 1.6f : 5 - x * x / 12, -D); seg(o, n); o = n; }
    for (int k = -1; k <= 1; k++) { seg(prj(-27 + k, -9, -D), prj(-27 + k, 3, -D)); seg(prj(-33, -3 + k, -D), prj(-21, -3 + k, -D)); }
    for (int k = 0; k < 2; k++) { Pt c[8]; for (int i = 0; i < 8; i++) c[i] = prj((k ? 32 : 24) + cosf(i * 0.7854f) * 3.2f, (k ? -6 : 1) + sinf(i * 0.7854f) * 3.2f, -D); ring(c, 8); }
  } else {
    for (int i = 0; i < 8; i++) r[i] = b[7 - i];
    if (area2(r, 8) > 0) { shade(r, 8, 0); ring(r, 8); quad(-28, -11, 28, 11, D); for (int i = 0; i < 4; i++) seg(prj(-20 + i * 4, 14, D), prj(-18 + i * 4, 14, D)); seg(prj(3, -8, D), prj(-4, 1, D)); seg(prj(-4, 1, D), prj(4, -1, D)); seg(prj(4, -1, D), prj(-3, 8, D)); }   // ззаду — кришка батареї з блискавкою
  }
  u8g2.setFont(u8g2_font_4x6_tf); const char* h = "^v: tilt   A: spin"; int x = ox + 64 - u8g2.getStrWidth(h) / 2;
  if (x >= 0 && x < 60 && t > 0.8f && t < 6) { u8g2.setDrawColor(0); u8g2.drawBox(x - 2, 52, u8g2.getStrWidth(h) + 4, 7); u8g2.setDrawColor(1); u8g2.drawStr(x, 58, h); }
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
  // блискавки б'ють згори то ліворуч, то праворуч: щоразу інший злам, від удару летять іскри
  const int n = (int)(t / 0.8f); const float bt = fmodf(t, 0.8f), side = n & 1 ? 113 : 14;
  if (bt < 0.2f) for (int fork = 0; fork < 2; fork++) {
    float x = side + noise(n * 31) * 8 - 4;
    for (int y = 0, k = 0; y < (fork ? 24 : 36); y += 4, k++) { float nx2 = constrain(x + (noise(n * 31 + k + 1 + (fork && k > 3 ? 50 : 0)) - 0.5f) * 11, side - 11, side + 11); if (!fork || k > 3) for (int s = 0; s < 4; s++) { int xx = ox + (int)(x + (nx2 - x) * s / 4); px(xx, y + s); if (!fork) px(xx + 1, y + s); } x = nx2; }
  }
  if (bt < 0.55f) for (int k = 0; k < 9; k++) { float a = noise(n * 17 + k) * 3.14f, v = 14 + noise(n * 13 + k) * 26; px(ox + (int)(side + cosf(a) * v * bt), 37 - (int)(sinf(a) * v * bt - 60 * bt * bt)); }
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* l1 = "Voltix console & GameOS";
  int lx = ox + 64 - u8g2.getStrWidth(l1) / 2;
  if (lx >= 0 && lx < 100) u8g2.drawStr(lx, 47, l1);
  const char* l2 = "designed, drawn & built";
  lx = ox + 64 - u8g2.getStrWidth(l2) / 2;
  if (lx >= 0 && lx < 100) u8g2.drawStr(lx, 55, l2);
}

// ── 3. Що всередині: карусель — передній значок великий, бічні меншають, задні сховані ─────
static void iconSized(int cx, int cy, int s, const uint8_t* ic) {
  for (int y = 0; y < s; y++) for (int x = 0; x < s; x++) { int u = x * 16 / s, v = y * 16 / s; if (pgm_read_byte(ic + v * 2 + u / 8) >> (u & 7) & 1) px(cx - s / 2 + x, cy - s / 2 + y); }
}
static void pageFeatures(int ox) {
  title(ox, "What's inside");
  static const uint8_t* const IC[] = {ICON_GAMES, ICON_WIFI, ICON_CHAT, ICON_MUSIC, ICON_BT, ICON_FRIENDS, ICON_REMOTE, ICON_FOLDER, ICON_APPS};
  static const char* const NM[] = {"Games", "Wi-Fi, web menu", "AI chat", "Music", "Bluetooth", "Friends", "Infrared", "Files", "Your own apps"};
  const int N = sizeof IC / sizeof IC[0]; const float t = (millis() - pageT) / 1500.0f; const int k = (int)t; const float rot = k + easeOutCubic(constrain((t - k - 0.6f) / 0.4f, 0.0f, 1.0f));
  for (int pass = 0; pass < 3; pass++) for (int i = 0; i < N; i++) {   // спершу задні
    const float a = (i - rot) * 6.2832f / N, z = cosf(a); if (z < 0.02f || (z < 0.5f ? 0 : z < 0.85f ? 1 : 2) != pass) continue;
    const int s = z < 0.5f ? 8 : z < 0.85f ? 12 : z < 0.985f ? 18 : 24, cx = ox + 64 + (int)roundf(sinf(a) * 52), cy = 26 + (int)roundf(z * 7);
    if (pass == 2) { u8g2.setDrawColor(0); for (int y = -s / 2 - 1; y <= s / 2; y++) for (int x = -s / 2 - 1; x <= s / 2; x++) px(cx + x, cy + y); u8g2.setDrawColor(1); }
    iconSized(cx, cy, s, IC[i]);
  }
  u8g2.setFont(UI_FONT); const char* n = NM[(int)(rot + 0.5f) % N]; const int x = ox + 64 - u8g2.getStrWidth(n) / 2; if (x >= 0 && x < 120) u8g2.drawStr(x, 56, n);
}

// Напис по центру точки x, лише якщо весь на екрані (сторінки їдуть за край)
static void mid(int x, int y, const char* s) { x -= u8g2.getStrWidth(s) / 2; if (x >= 0 && x + u8g2.getStrWidth(s) <= 128) u8g2.drawStr(x, y, s); }
static void ltr(int x, int y, const char* s) { if (x >= 0 && x + u8g2.getStrWidth(s) <= 129) u8g2.drawStr(x, y, s); }
static void hl(int x, int y, int w) { for (int i = 0; i < w; i++) px(x + i, y); }
static void vl(int x, int y, int h) { for (int i = 0; i < h; i++) px(x, y + i); }
static void circ(int cx, int cy, float r, float a0 = 0, float a1 = 6.2832f, float step = 0) { if (!step) step = 0.8f / max(1.0f, r); for (float a = a0; a < a1; a += step) px(cx + (int)roundf(sinf(a) * r), cy - (int)roundf(cosf(a) * r)); }
static float grow(float t, float from, float len = 0.45f) { return easeOutCubic(constrain((t - from) / len, 0.0f, 1.0f)); }

// ── 4. Пристрій: чип посередині, від нього доріжками біжать імпульси до чотирьох датчиків ──
static void pageDevice(int ox) {
  if (abs(ox) >= 126) return; const float t = (millis() - pageT) / 1000.0f; char b[24];
  const int cx = ox + 64, cy = 29, w = (int)(20 * grow(t, 0)), h = (int)(14 * grow(t, 0.05f));
  // доріжки: від ніжок до датчиків, ламані
  static const int8_t P[4][4][2] = {{{-20, -8}, {-27, -8}, {-31, -14}, {-37, -14}}, {{20, -8}, {27, -8}, {31, -14}, {37, -14}}, {{-20, 8}, {-27, 8}, {-31, 15}, {-37, 15}}, {{20, 8}, {27, 8}, {31, 15}, {37, 15}}};
  const float gt = grow(t, 0.25f, 0.4f);
  for (int k = 0; k < 4; k++) for (int s = 0, n = 0; s < 3; s++) { const int dx = P[k][s + 1][0] - P[k][s][0], dy = P[k][s + 1][1] - P[k][s][1], m = max(abs(dx), abs(dy)); for (int i = 0; i < m; i++, n++) { if (n > gt * 20) break; const int x = cx + P[k][s][0] + dx * i / m, y = cy + P[k][s][1] + dy * i / m; px(x, y); const float q = fmodf(t * 16 + k * 7, 34); if (fabsf(q - n) < 1.2f) { px(x, y - 1); px(x, y + 1); } } }
  // корпус і ніжки
  for (int i = -4; i <= 4; i++) { const int l = (int)(3 * grow(t, 0.15f + abs(i) * 0.03f, 0.2f)); vl(cx + i * 4, cy - h - l, l); vl(cx + i * 4, cy + h + 1, l); }
  for (int i = -2; i <= 2; i++) { hl(cx - w - 3, cy + i * 5, 3); hl(cx + w + 1, cy + i * 5, 3); }
  hl(cx - w + 1, cy - h, 2 * w - 1); hl(cx - w + 1, cy + h, 2 * w - 1); vl(cx - w, cy - h + 1, 2 * h - 1); vl(cx + w, cy - h + 1, 2 * h - 1); if (w > 16) circ(cx - w + 4, cy - h + 4, 1);
  if (t > 0.35f) {
#if defined(BOARD_ULTRA)
    const char* chip = "ESP32-S3";
#else
    const char* chip = "ESP32";
#endif
    u8g2.setFont(u8g2_font_4x6_tf); mid(cx + 1, cy - 2, chip); snprintf(b, sizeof b, "%u MHz", (unsigned)ESP.getCpuFreqMHz()); mid(cx + 1, cy + 5, b);
    for (int i = 0; i < 15; i++) { const int v = (int)(2 + 2 * sinf(t * 7 + i * 1.1f) * sinf(t * 2.3f + i)); vl(cx - 14 + i * 2, cy + 12 - max(1, v), max(1, v)); }      // роботу видно
  }
  // ліворуч угорі — пам'ять: кільце
  const float all = max(1u, (unsigned)ESP.getHeapSize()), used = 1 - ESP.getFreeHeap() / all; circ(ox + 11, 13, 9); { const float e = 6.2832f * used * grow(t, 0.4f, 0.8f); for (int r = 5; r < 8; r++) circ(ox + 11, 13, r, 0, e, 0.09f); }
  u8g2.setFont(u8g2_font_4x6_tf); if (t > 0.5f) { ltr(ox + 1, 29, "RAM"); snprintf(b, sizeof b, "%uK", (unsigned)(ESP.getFreeHeap() / 1024)); ltr(ox + 16, 29, b); }
  // праворуч угорі — диск: три «млинці», заповнені наскільки зайнято
  { const float f = fsTotalCached() ? (float)fsUsedCached() / fsTotalCached() : 0; const int x = ox + 116, lv = (int)(f * 18 * grow(t, 0.4f, 0.8f) + 0.5f);
    for (int e = -8; e <= 8; e++) { const int d = (int)roundf(2.6f * sqrtf(1 - e * e / 64.0f)); px(x + e, 5 - d); px(x + e, 5 + d); px(x + e, 20 + d); for (int y = 0; y < lv; y++) if ((e + y) & 1) px(x + e, 20 + d - y); } vl(x - 8, 5, 16); vl(x + 8, 5, 16);
    if (t > 0.5f) { snprintf(b, sizeof b, "%u MB", (unsigned)(ESP.getFlashChipSize() >> 20)); ltr(ox + 127 - u8g2.getStrWidth(b), 29, b); } }
  // ліворуч унизу — температура: стовпчик піднімається
  { const float c = temperatureRead(); const int x = ox + 7, lv = (int)(constrain((c - 15) / 65, 0.0f, 1.0f) * 13 * grow(t, 0.5f, 0.8f)); vl(x - 2, 35, 14); vl(x + 2, 35, 14); hl(x - 1, 34, 3); circ(x, 51, 4); for (int y = -2; y <= 2; y++) hl(x - 2, 51 + y, 5); vl(x, 48 - lv, lv + 2); for (int i = 0; i < 3; i++) hl(x + 4, 37 + i * 4, 2);
    if (t > 0.6f) { snprintf(b, sizeof b, "%.0f C", c); u8g2.setFont(u8g2_font_5x7_tf); ltr(ox + 14, 50, b); u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "%.2fV", readBattery()); ltr(ox + 14, 58, b); } }
  // праворуч унизу — скільки працює: стрілка біжить раз на хвилину
  { const uint32_t up = millis() / 1000; const int x = ox + 117; circ(x, 42, 8 * grow(t, 0.5f)); const float a = (up % 60) / 60.0f * 6.2832f; if (t > 0.6f) { for (int r = 0; r < 7; r++) px(x + (int)roundf(sinf(a) * r), 42 - (int)roundf(cosf(a) * r)); vl(x, 39, 3); for (int k = 0; k < 4; k++) px(x + (k == 1 ? 7 : k == 3 ? -7 : 0), 42 + (k == 0 ? -7 : k == 2 ? 7 : 0));
    if (up < 3600) snprintf(b, sizeof b, "%um %02us", (unsigned)(up / 60), (unsigned)(up % 60)); else snprintf(b, sizeof b, "%uh %02um", (unsigned)(up / 3600), (unsigned)(up / 60 % 60)); ltr(ox + 128 - u8g2.getStrWidth(b), 58, b); } }
}

// ── 5. Мережа: приставка перемовляється з планетою. Планета справжня й обертається ──
bool worldLand(int a, int b);
static void pageNet(int ox) {
  if (abs(ox) >= 126) return; const float t = (millis() - pageT) / 1000.0f; const NetState s = netState(); const bool on = s == NET_CONNECTED, busy = !on && netRadioOn() && s != NET_OFF;
  // планета
  const int R = 19, gx = ox + 101, gy = 21; const float rr = R * easeOutBack(min(1.0f, t / 0.5f)), turn = t * 9;
  for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) {
    const float u = x / rr, v = y / rr, q = u * u + v * v; if (q >= 1) continue; if (gx + x < 0 || gx + x > 127) continue;
    const float z = sqrtf(1 - q); const int b = (int)((78 - asinf(-v) * 57.3f) / 136 * 46); int a = (int)((atan2f(u, z) * 57.3f + 720 - turn) * 0.35556f) & 127;
    if (worldLand(a, b) ? (z > 0.42f || (x + y) & 1) : (z < 0.35f && !((x + 2 * y) & 3))) px(gx + x, gy + y);
  }
  circ(gx, gy, rr); for (int i = 0; i < 9; i++) { const int x = ox + 60 + (int)(noise(i + 5) * 66), y = 1 + (int)(noise(i + 50) * 42); const int d = (x - gx) * (x - gx) + (y - gy) * (y - gy); if (d > (R + 3) * (R + 3) && fmodf(t + noise(i) * 3, 3) > 0.4f) px(x, y); }
  { const float a = t * 1.3f, z = sinf(a); const int x = gx + (int)(cosf(a) * 26), y = gy + (int)(cosf(a) * 7 + z * 5); if (z < 0 || (x - gx) * (x - gx) + (y - gy) * (y - gy) > R * R) { px(x, y); px(x - 2, y); px(x + 2, y); px(x, y - 1); px(x, y + 1); } }      // супутник
  // приставка: очі дивляться на планету
  { const int x = ox + 4, y = 13 + (int)roundf(sinf(t * 2.2f)); hl(x + 2, y, 25); hl(x + 2, y + 17, 25); vl(x, y + 2, 14); vl(x + 28, y + 2, 14); px(x + 1, y + 1); px(x + 27, y + 1); px(x + 1, y + 16); px(x + 27, y + 16); hl(x + 8, y + 3, 13); hl(x + 8, y + 12, 13); vl(x + 7, y + 4, 8); vl(x + 21, y + 4, 8);
    const bool blink = fmodf(t, 2.8f) < 0.13f; for (int k = 0; k < 2; k++) if (blink) hl(x + 11 + k * 5, y + 7, 2); else { vl(x + 11 + k * 5, y + 6, 3); vl(x + 12 + k * 5, y + 6, 3); } if (on) { hl(x + 13, y + 10, 4); } else hl(x + 14, y + 10, 2);
    vl(x + 4, y + 6, 5); hl(x + 2, y + 8, 5); px(x + 24, y + 7); px(x + 25, y + 10); vl(x + 25, y - 4, 4); circ(x + 25, y - 6, 1); }
  // між ними: хвилі, коли зв'язок є; пошук — самі дуги від антени; вимкнено — крапки
  if (on) for (int k = 0; k < 3; k++) { const float q = fmodf(t * 0.55f + k / 3.0f, 1); const int x = ox + 36 + (int)(q * 42), y = 20 - (int)(sinf(q * 3.1416f) * 9); for (int d = -1; d <= 1; d++) { px(x + d, y); px(x, y + d); } const int x2 = ox + 78 - (int)(q * 42), y2 = 24 + (int)(sinf(q * 3.1416f) * 7); px(x2, y2); px(x2 + 1, y2); }
  if (on || busy) for (int k = 1; k < 4; k++) if (on || (int)(t * 4) % 4 >= k) circ(ox + 29, 7, k * 4, 0.7f, 2.3f); if (on) for (int x = 38; x < 78; x += 3) { px(ox + x, 20 - (int)(sinf((x - 36) / 42.0f * 3.1416f) * 9)); px(ox + x + 1, 24 + (int)(sinf((x - 36) / 42.0f * 3.1416f) * 7)); }
  if (!on && !busy) for (int x = 38; x < 76; x += 6) px(ox + x, 21);
  // унизу — назва мережі, під нею по черзі адреси
  char b[48]; u8g2.setFont(UI_FONT); snprintf(b, sizeof b, "%s", on ? netSsid() : busy ? "Looking for Wi-Fi..." : netApOn() ? vs.apSsid : "Wi-Fi is off"); if (ox + 4 >= 0) uiTextFit(ox + 4, 48, b, on ? 104 : 120);
  if (on) { const int r = WiFi.RSSI(), n = r > -55 ? 4 : r > -67 ? 3 : r > -78 ? 2 : 1; for (int i = 0; i < 4; i++) { const int h = 2 + i * 2; if (i < n) { vl(ox + 113 + i * 4, 48 - h, h); vl(ox + 114 + i * 4, 48 - h, h); } else hl(ox + 113 + i * 4, 47, 2); } }
  char l[4][40]; int n = 0; if (on) snprintf(l[n++], 40, "IP  %s", netIp().c_str()); extern const char* mdnsName(); if (netWebReady()) snprintf(l[n++], 40, "Web  %s", mdnsName()); if (netApOn()) snprintf(l[n++], 40, "Hotspot  %s", netApIp().c_str());
  { uint8_t m[6]; WiFi.macAddress(m); snprintf(l[n++], 40, "MAC  %02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); }
  const float c = t / 2.6f; const int k = (int)c % n; const float e = easeOutCubic(min(1.0f, (c - (int)c) * 2.6f / 0.3f)); u8g2.setFont(u8g2_font_4x6_tf); if (ox >= -3 && ox < 100) { u8g2.setClipWindow(0, 50, 128, 59); ltr(ox + 4, 57 + (int)((1 - e) * 8), l[k]); if (e < 1 && t > 2.6f) ltr(ox + 4, 57 - (int)(e * 8), l[(k + n - 1) % n]); u8g2.setMaxClipWindow(); }
}

// ── 6. Кнопки: приставка на весь екран. По черзі натискає їх сама й показує на своєму екранчику, що буде; натиснув ти — покаже те саме ──
static int keyShow = 0; static uint32_t keyT = 0;
static void demo(int k, int x, int y, float t) {                        // екранчик 46×26
  const float e = easeOutCubic(constrain((t - 0.35f) / 0.4f, 0.0f, 1.0f)); auto box = [&](int a, int b, int w, int h) { for (int j = 0; j < h; j++) hl(x + a, y + b + j, w); };
  switch (k) {
    case 0: { for (int i = 0; i < 3; i++) hl(x + 6, y + 9 + i * 6, 30); const int h = (int)(18 * e); u8g2.setDrawColor(0); box(0, 0, 46, h); u8g2.setDrawColor(1); if (h > 1) hl(x, y + h, 46); for (int i = 0; i < 4; i++) if (h > 13) { hl(x + 4 + i * 10, y + h - 12, 7); hl(x + 4 + i * 10, y + h - 5, 7); vl(x + 4 + i * 10, y + h - 12, 8); vl(x + 10 + i * 10, y + h - 12, 8); if (!(i & 1)) box(6 + i * 10, h - 10, 3, 4); } break; }      // верхня панель
    case 1: { for (int i = 0; i < 3; i++) hl(x + 6, y + 5 + i * 8, 24 + (i & 1) * 6); const int q = (int)(8 * e); hl(x + 3, y + 1 + q, 40); hl(x + 3, y + 9 + q, 40); vl(x + 2, y + 2 + q, 7); vl(x + 43, y + 2 + q, 7); break; }      // курсор іде вниз
    case 2: case 3: { const int d = k == 3 ? 1 : -1, o = (int)(46 * e); for (int p = 0; p < 2; p++) { const int a = d * (p * 46 - o); for (int i = 0; i < 46; i++) { const int u = a + i; if (u < 0 || u > 45) continue; for (int j = 0; j < 26; j++) { const bool on = (p ^ (k == 2)) ? (i - 23) * (i - 23) + (j - 13) * (j - 13) < 81 && ((i + j) & 1 || (i - 23) * (i - 23) + (j - 13) * (j - 13) > 58) : (j == 5 || j == 13 || j == 21) && i > 5 && i < 36; if (on) px(x + u, y + j); } } } break; }      // відкрити / назад
    case 4: { const int n = (int)(e * 17); for (int i = 0; i < n; i++) for (int j = 0; j < 3; j++) px(x + 14 + i, y + (i < 6 ? 12 + i : 23 - i) + j); if (t > 0.35f) circ(x + 23, y + 13, 4 + e * 8); break; }      // так
    case 5: { const int s = (int)(e * 9); for (int i = -s; i <= s; i++) for (int j = 0; j < 2; j++) { px(x + 23 + i + j, y + 13 + i); px(x + 23 + i + j, y + 13 - i); } break; }      // ні
    case 6: { hl(x + 4, y + 7, 22); const int h = (int)(20 * e); if (h > 2) { u8g2.setDrawColor(0); box(20, 3, 24, h); u8g2.setDrawColor(1); hl(x + 20, y + 3, 24); hl(x + 20, y + 2 + h, 24); vl(x + 20, y + 3, h); vl(x + 43, y + 3, h); for (int i = 0; i < 3; i++) if (h > 6 + i * 6) hl(x + 23, y + 7 + i * 6, 16 - i * 3); } break; }      // меню пункту
    case 7: { const float q = min(1.0f, t / 1.0f); circ(x + 23, y + 13, 10); for (int r = 7; r < 10; r++) circ(x + 23, y + 13, r, 0, 6.2832f * q, 0.1f); if (q >= 1) for (int i = -3; i <= 3; i++) { px(x + 23 + i, y + 13 + i); px(x + 23 + i, y + 13 - i); } break; }      // тримай — вихід із гри
    default: { const int n = (int)(t * 22) % 40; hl(x + 3, y + 21, 40); hl(x + 3, y + 24, 40); box(3, 22, min(40, n), 2); u8g2.setFont(u8g2_font_4x6_tf); ltr(x + 5, y + 12, k == 8 ? "RECOVERY" : "  BIOS"); }
  }
}
static void pageKeys(int ox) {
  if (abs(ox) >= 126) return; const uint32_t now = millis(); static const uint8_t HOLD = 1 << 6 | 1 << 7;
  if (pageT == now || now - pageT < 30) { keyShow = 0; keyT = now; } else if (now - keyT > 2200) { keyShow = (keyShow + 1) % 10; keyT = now; }
  const float t = (now - keyT) / 1000.0f, in = grow((now - pageT) / 1000.0f, 0, 0.5f); const int k = keyShow, x0 = ox + 2, y0 = 1 + (int)((1 - in) * 44); const bool dn = t > 0.15f && t < (HOLD >> k & 1 ? 1.5f : 0.6f);
  // корпус: подвійний контур і гвинтики
  for (int i = 0; i < 2; i++) { hl(x0 + 7, y0 + i * 43, 110); vl(x0 + i * 123, y0 + 7, 30); } circ(x0 + 7, y0 + 7, 7, 4.712f, 6.283f); circ(x0 + 116, y0 + 7, 7, 0, 1.571f); circ(x0 + 116, y0 + 36, 7, 1.571f, 3.142f); circ(x0 + 7, y0 + 36, 7, 3.142f, 4.712f);
  for (int x = 6; x < 118; x += 2) px(x0 + x, y0 + 41); for (int q = 0; q < 4; q++) px(x0 + (q & 1 ? 118 : 5), y0 + (q & 2 ? 38 : 5)); for (int i = 0; i < 4; i++) vl(x0 + 100 + i * 3, y0 + 33, 4);
  // екранчик
  const int sx = x0 + 39, sy = y0 + 7; hl(sx - 2, sy - 3, 50); hl(sx - 2, sy + 28, 50); vl(sx - 3, sy - 2, 30); vl(sx + 48, sy - 2, 30); hl(sx - 1, sy - 1, 48); hl(sx - 1, sy + 26, 48); vl(sx - 1, sy - 1, 28); vl(sx + 46, sy - 1, 28); if (ox > -40 && ox < 60) demo(k, sx, sy, t);
  // хрестовина: натиснутий промінь залитий, від нього розходиться кільце
  const int dx = x0 + 19, dy = y0 + 20; static const int8_t D[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}}; const bool both = k == 9;
  for (int i = 0; i < 4; i++) { const bool p = dn && (k == i || (both && i > 1)); const int a = D[i][0], b = D[i][1]; for (int l = 4; l <= 12; l++) for (int w = -4; w <= 4; w++) { const int x = dx + a * l + b * w, y = dy + b * l + a * w; if (p ? abs(w) < 4 && l < 12 : l == 12 ? abs(w) < 4 : abs(w) == 4) px(x, y); else if (!p && l > 6 && l < 10 && abs(w) == 9 - l) px(x, y); } }
  if (dn && (k < 4 || both)) for (int i = 0; i < 4; i++) if (k == i || (both && i > 1)) circ(dx + D[i][0] * 8, dy + D[i][1] * 8, 5 + (t - 0.15f) * 22, 0, 6.283f, 0.35f);
  // A і B
  for (int i = 0; i < 2; i++) { const int x = x0 + (i ? 98 : 112), y = y0 + (i ? 24 : 14); const bool p = dn && (i ? k == 5 || k == 7 || k == 8 : k == 4 || k == 6); circ(x, y, 6); if (p) { for (int r = 0; r < 6; r++) circ(x, y, r, 0, 6.283f, 0.12f); circ(x, y, 7 + fmodf(t - 0.15f, 0.5f) * 18, 0, 6.283f, 0.35f); u8g2.setDrawColor(0); } u8g2.setFont(u8g2_font_4x6_tf); ltr(x - 1, y + 3, i ? "B" : "A"); u8g2.setDrawColor(1); }
  // підпис: кнопка й що вона робить
  static const char* const N[10] = {"Up", "Down", "Left", "Right", "A", "B", "Hold A", "Hold B", "Boot + B", "Left + Right"}; static const char* const W[10] = {"opens the top panel", "next item", "back, or less", "open, or more", "select", "back", "menu of the item", "leave the game", "recovery menu", "BIOS at start"};
  if (ox > -100 && ox < 100) { u8g2.setFont(UI_FONT); const int w = uiUTF8Width(N[k]); u8g2.setFont(u8g2_font_4x6_tf); const int w2 = u8g2.getStrWidth(W[k]), x = ox + 64 - (w + w2 + 11) / 2, y = 55 + (int)((1 - grow(t, 0, 0.25f)) * 6); u8g2.setClipWindow(0, 46, 128, 59); if (x > 1 && x + w + w2 + 11 < 128) { u8g2.drawRBox(x - 2, y - 8, w + 5, 10, 2); u8g2.setDrawColor(0); u8g2.setFont(UI_FONT); u8g2.drawStr(x + 1, y, N[k]); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x + w + 8, y, W[k]); } u8g2.setMaxClipWindow(); }
}

// ── Секрети: чотири кубки; незнайдений — контур і натяк ─────────────────────
static void pageSecrets(int ox) {
  static const char* const NM[4] = {"The Matrix", "Developer", "Dizzy console", "To the very end"}; static const char* const HINT[4] = {"an old code of ten buttons", "knock on the logo", "spin it really hard", "watch who made it"};
  int n = 0; for (int i = 0; i < 4; i++) n += egg(i);
  char b[24]; snprintf(b, sizeof b, "Secrets  %d/4", n); title(ox, b);
  const float t = (millis() - pageT) / 1000.0f; const int cur = (int)(t / 2.2f) % 4;
  for (int i = 0; i < 4; i++) {
    const int cx = ox + 19 + i * 30, y = 17 - (i == cur ? (int)(fabsf(sinf(fmodf(t, 2.2f) * 4)) * 3 * max(0.0f, 1 - fmodf(t, 2.2f))) : 0) + (int)((1 - easeOutBack(constrain((t - i * 0.09f) / 0.4f, 0.0f, 1.0f))) * 40); if (cx < 12 || cx > 115 || y > 45) continue;
    if (egg(i)) {
      u8g2.drawBox(cx - 6, y, 13, 7); u8g2.drawBox(cx - 5, y + 7, 11, 2); u8g2.drawBox(cx - 3, y + 9, 7, 2); u8g2.drawFrame(cx - 10, y + 1, 21, 6);
      u8g2.drawBox(cx - 1, y + 11, 3, 4); u8g2.drawBox(cx - 5, y + 15, 11, 3);
      const int g = (int)(t * 26 + i * 9) % 46 - 6; u8g2.setDrawColor(0); for (int k = 0; k < 9; k++) if (abs(g - k) < 6) px(cx + g - k, y + k); u8g2.setDrawColor(1);
    } else { u8g2.drawFrame(cx - 6, y, 13, 11); u8g2.drawFrame(cx - 1, y + 10, 3, 6); u8g2.drawFrame(cx - 5, y + 15, 11, 3); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(cx - 1, y + 8, "?"); }
    if (i == cur) u8g2.drawHLine(cx - 6, 37, 13);
  }
  u8g2.setFont(UI_FONT); const char* s = egg(cur) ? NM[cur] : "???"; int x = ox + 64 - u8g2.getStrWidth(s) / 2; if (x >= 0 && x < 120) u8g2.drawStr(x, 49, s);
  u8g2.setFont(u8g2_font_4x6_tf); s = n == 4 ? "you know everything now" : egg(cur) ? "found!" : HINT[cur]; x = ox + 64 - u8g2.getStrWidth(s) / 2; if (x >= 0 && x < 120) u8g2.drawStr(x, 57, s);
}

// Титри: їдуть угору по колу, краї тануть
static void pageThanks(int ox) {
  static const char* const L[] = {"*GameOS", "voltimeter", "", "*Games", "Snake, Pong, Space,", "Arkanoid, Flappy, Tanks", "made for Voltix", "Hopper: OBONO (Arduboy)", "Snake title: MissSnake", "",
#if HAS_ARDUBOY
    "*Arduboy cartridge", "ATmega32U4 with tiny kernel", "games: TEAM a.r.g.", "and other authors", "",
#endif
    "*Libraries", "U8g2, NimBLE-Arduino,", "IRremoteESP8266, ArduinoJson,", "Lua 5.4, LittleFS, QRCode", "", "*Data", "Open-Meteo, NBU, Wiki", "FrequencyWords", "", "*Free AI", "Kilo, Pollinations", "", "Thank you for playing!", "", ""};
  const int N = sizeof L / sizeof L[0], STEP = 9;
  if (abs(ox) < 100) {
    for (int i = 0; i < 26; i++) { const float v = 0.4f + noise(i) * 1.6f; px(ox + (int)(noise(i + 60) * 127), 13 + (int)(fmodf(noise(i + 120) * 47 + 470 - fmodf((millis() - pageT) / 1000.0f * v * 6, 470.0f), 47.0f))); }   // зірки пливуть повільніше за текст
    float off = fmodf((millis() - pageT) / 55.0f, N * STEP) - 40;
    for (int i = 0; i < N; i++) {
      int y = 14 + (int)(i * STEP - off); if (y < 12) y += N * STEP; if (y > 64 || !*L[i]) continue;
      if (i == N - 3 && y > 26 && y < 50) {                            // додивились до подяки — салют
        for (int k = 0; k < 3; k++) { const float s = (millis() % 100000) / 900.0f + k / 3.0f; const int c = (int)s + k * 7; const float r = (s - (int)s); for (int j = 0; j < 14; j++) if (r < 0.7f || (j & 1)) px(ox + 18 + (int)(noise(c) * 92 + cosf(j * 0.4488f) * r * 17), 22 + (int)(noise(c + 9) * 22 + sinf(j * 0.4488f) * r * 14 + r * r * 5)); }
        if (ox == 0 && y < 40) eggFound(3, "Secret: the very end!");
      }
      bool h = L[i][0] == '*'; const char* t = L[i] + h;
      u8g2.setFont(h ? UI_FONT : u8g2_font_5x7_tf); int w = u8g2.getStrWidth(t), x = ox + 64 - w / 2; if (x < 0 || x > 127) continue;
      u8g2.setClipWindow(0, 13, 128, 59); u8g2.setDrawColor(0); u8g2.drawBox(max(0, x - 2), max(13, y - 8), w + 4, 9); u8g2.setDrawColor(1); u8g2.drawStr(x, y, t);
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
  if (navJustEntered()) { page = 0; pageX = 0; ripple = 0; yaw = -0.7f; enterT = pageT = millis(); kIdx = 0; matrix = false; tapCount = 0; }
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
        if (!vs.eggsFound[0]) { vs.eggsFound[0] = true; settingsSave(); }   // без напису: екран і так змінився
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
    if (keyPressed(BTN_A)) { spin = min(spin + 7, 22.0f); audioEvent(SND_NAV); if (spin > 20) eggFound(2, "Secret: dizzy!"); }
    if (keyDown(BTN_UP)) pitchT = min(pitchT + uiDt() * 1.6f, 0.5f);
    if (keyDown(BTN_DOWN)) pitchT = max(pitchT - uiDt() * 1.6f, -0.5f);
  }
  if (page == 6 && kIdx < 3) { const int k = keyPressed(BTN_UP) ? 0 : keyPressed(BTN_DOWN) ? 1 : keyPressed(BTN_A) ? 4 : -1; if (k >= 0) { keyShow = k; keyT = millis(); audioEvent(SND_NAV); } if (keyHeldMs(BTN_A) > 600 && keyShow == 4) { keyShow = 6; keyT = millis(); } }      // натиснув сам — показує саме її
  if (page == 0 && keyPressed(BTN_A)) {
    ripple = 1;
    if (millis() - tapT > 1500) tapCount = 0;
    tapT = millis();
    if (++tapCount >= 7 && !vs.devMode) { vs.devMode = vs.eggsFound[1] = true; settingsSave(); uiToast("You are a developer!", ICON_CHIP, 2200); audioEvent(SND_SUCCESS); }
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
                 case 4: pageDevice(ox); break; case 5: pageNet(ox); break; case 6: pageKeys(ox); break; case 7: pageSecrets(ox); break; case 8: pageThanks(ox); break; }
  }
  u8g2.setDrawColor(0); u8g2.drawBox(64 - PAGES * 3 - 2, 60, PAGES * 6 + 3, 4); u8g2.setDrawColor(1);
  for (int p = 0; p < PAGES; p++) { int x = 64 - PAGES * 3 + p * 6; if (p == page) u8g2.drawBox(x, 61, 3, 3); else u8g2.drawPixel(x + 1, 62); }
  u8g2.sendBuffer();
}
