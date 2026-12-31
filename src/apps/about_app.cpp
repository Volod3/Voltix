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

static void row(int ox, int y, const char* k, const char* v) {
  if (ox + 3 < 0) return;
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(ox + 3, y, k);
  char b[40]; strlcpy(b, v, sizeof b); const int open = (int)(millis() - pageT) / 22 - y / 4;   // значення «розшифровується» зліва направо
  for (int i = max(0, open), n = strlen(b); i < n; i++) if (b[i] > ' ' && b[i] < 127) b[i] = '!' + (i * 31 + y * 7 + millis() / 45 * 13) % 90;
  u8g2.setFont(u8g2_font_5x7_tf); uiTextFit(ox + 40, y, b, 86);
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
  snprintf(b, sizeof b, "%u MB, files %uK", (unsigned)(ESP.getFlashChipSize() >> 20), (unsigned)(fsTotalCached() / 1024)); row(ox, 36, "Flash", b);
  uint32_t up = millis() / 1000;
  snprintf(b, sizeof b, "%uh %02um %02us", up / 3600, (up / 60) % 60, up % 60); row(ox, 44, "Uptime", b);
  snprintf(b, sizeof b, "%.2f V, %.0f C", readBattery(), temperatureRead()); row(ox, 52, "Power", b);
  const int head = (millis() / 14) % 150;                              // пульс
  for (int x = 0, py = 57; x < 128; x++) { static const int8_t P[] = {0, -1, 0, 2, -3, 2, 0, -1, -1, 0}; const int k = x % 42, y = 57 + (k < 10 ? P[k] : 0), age = (head - x + 150) % 150; if (x && age < 110) for (int s = min(y, py); s <= max(y, py); s++) if (age < 60 || (x & 1)) px(ox + x, s); py = y; }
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
    "*Arduboy cartridge", "ATmega32U4 with tiny kernel", "",
#endif
    "*Libraries", "U8g2, NimBLE-Arduino,", "IRremoteESP8266, ArduinoJson,", "Lua 5.4, LittleFS, QRCode", "", "*Data", "Open-Meteo, NBU, Wiki", "FrequencyWords, Pollinations", "", "Thank you for playing!", "", ""};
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
