// Voltix — меню відновлення (утримати B під час увімкнення) і тест кнопок
// Працює ще до запуску системи: допоможе, якщо прошивка «зависає» на якомусь
// налаштуванні (наприклад, екран не тягне 1 МГц) або треба почистити пам'ять.
#include "../voltix.h"
#include "board.h"
#include <esp_system.h>

bool bootSafeMode = false;

static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "low voltage";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "other";
  }
}

// Тест кнопок: малює хрестовину і A/B, натиснуті — зафарбовані. Вихід — утримати B 1.5 с.
void bootButtonTest() {
  keyConsumeAll();
  uint32_t counts[6] = {};
  static const uint8_t P[6] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
  for (;;) {
    uiFrameBegin();
    esp_task_wdt_reset();
    for (int i = 0; i < 6; i++) if (keyPressed(P[i])) { counts[i]++; audioTone(600 + i * 150, 30); }
    if (keyHeldMs(BTN_B) > 1500) { keyConsumeAll(); return; }
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(2, 9, "Button test");
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(70, 8, "hold B: exit");
    struct { int x, y, w, h; } r[6] = {{22, 16, 12, 12}, {22, 40, 12, 12}, {10, 28, 12, 12}, {34, 28, 12, 12}, {96, 24, 14, 14}, {76, 36, 14, 14}};
    for (int i = 0; i < 6; i++) {
      bool d = digitalRead(P[i]) == LOW;
      if (i < 4) { if (d) u8g2.drawRBox(r[i].x, r[i].y, r[i].w, r[i].h, 2); else u8g2.drawRFrame(r[i].x, r[i].y, r[i].w, r[i].h, 2); }
      else { int cx = r[i].x + 7, cy = r[i].y + 7; if (d) u8g2.drawDisc(cx, cy, 7); else u8g2.drawCircle(cx, cy, 7);
             u8g2.setDrawColor(d ? 0 : 1); u8g2.drawStr(cx - 1, cy + 3, i == 4 ? "A" : "B"); u8g2.setDrawColor(1); }
    }
    char b[48];
    snprintf(b, sizeof b, "U%u D%u L%u R%u A%u B%u", counts[0], counts[1], counts[2], counts[3], counts[4], counts[5]);
    u8g2.drawStr(2, 62, b);
    u8g2.sendBuffer();
    frameLimiter();
  }
}

static const char* const ITEMS[] = {
  "Continue boot", "Safe mode", "Button test", "Display: 400 kHz",
  "Reset settings", "Format files", "Factory reset", "Restart"};
static const int N = 8;

static void item(int i, int y, bool, void*) {
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawStr(4, y + 9, ITEMS[i]);
}

// Викликається з setup() одразу після запуску екрана
void bootRecoveryCheck() {
  pinMode(BTN_B, INPUT_PULLUP);
  delay(5);
  if (digitalRead(BTN_B) != LOW) return;
  UiList l; l.count = N; l.top = 20; l.rowH = 11; l.visible = 4;
  // чекаємо, поки відпустять B
  while (digitalRead(BTN_B) == LOW) {
    u8g2.clearBuffer(); u8g2.setFont(u8g2_font_6x10_tf);
    uiCenterStr(30, "Recovery menu"); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(44, "release B");
    u8g2.sendBuffer(); delay(20);
  }
  keyConsumeAll();
  for (;;) {
    uiFrameBegin();
    esp_task_wdt_reset();
    uiListInput(l);
    if (keyPressed(BTN_A)) {
      switch (l.idx) {
        case 0: keyConsumeAll(); return;
        case 1: bootSafeMode = true; keyConsumeAll(); return;
        case 2: bootButtonTest(); break;
        case 3: vs.dispSpeed = 0; settingsSave(); displaySetSpeed(0); uiToast("Display: 400 kHz"); break;
        case 4: if (uiConfirm("Reset settings", "Wi-Fi passwords", "and files stay")) {
                  settingsWipe(false);
                  uiMessage("Done", "Settings reset", nullptr, 1000); ESP.restart(); } break;
        case 5: if (uiConfirm("Format files", "All files will be", "deleted!")) { uiMessage("Formatting", "please wait...", nullptr, 300); boardDiskFormat(); uiToast("Formatted"); } break;
        case 6: if (uiConfirm("Factory reset", "Erase EVERYTHING?")) {
                  settingsWipe(true); boardDiskFormat(); ESP.restart(); } break;
        case 7: ESP.restart(); break;
      }
    }
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(2, 9, "Recovery");
    u8g2.setFont(u8g2_font_4x6_tf);
    char b[40]; snprintf(b, sizeof b, "last reset: %s", resetReason());
    u8g2.drawStr(2, 17, b);
    snprintf(b, sizeof b, "v%s", VOLTIX_VERSION); u8g2.drawStr(126 - u8g2.getStrWidth(b), 8, b);
    uiListDraw(l, item);
    u8g2.sendBuffer();
    frameLimiter();
  }
}

// ── Заставка запуску ────────────────────────────────────────────────────────
// Політ крізь зорі, що розганяється → блискавка й ударна хвиля → іскри складаються у VOLTIX → ті самі іскри
// перетікають у GameOS → відблиск, версія, автор → камера пролітає крізь напис у меню.
// Будь-яка кнопка — пропустити. «Boot animation» вимкнено — лише коротка перша половина без польоту.
#include "boot_logo.h"

static bool anyKeyDown() {
  for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) if (digitalRead(p) == LOW) return true;
  return false;
}
static float seg(float t, float from, float len) { return constrain((t - from) / len, 0.0f, 1.0f); }

struct Spark { uint8_t ax, ay, bx, by; int8_t vx, vy; uint8_t d; };       // з VOLTIX (a) у GameOS (b), розліт, затримка
static const int SPARKS = 900;
static int grab(uint8_t (*out)[2]) {                                     // світлі точки буфера — стовпчик за стовпчиком
  int n = 0; const uint8_t* b = u8g2.getBufferPtr();
  for (int x = 0; x < 128; x++) for (int y = 0; y < 64; y++) if (b[(y >> 3) * 128 + x] >> (y & 7) & 1 && n < SPARKS) { out[n][0] = x; out[n][1] = y; n++; }
  return n;
}
void drawVoltix(int base = 41) { u8g2.setFont(u8g2_font_logisoso24_tr); const char* s = "VOLTIX"; int w = 0; for (const char* c = s; *c; c++) { char k[2] = {*c, 0}; w += u8g2.getStrWidth(k) + 2; } int x = 65 - w / 2; for (const char* c = s; *c; c++) { char k[2] = {*c, 0}; u8g2.drawStr(x, base, k); x += u8g2.getStrWidth(k) + 2; } }
static const int LX = 7, LY = 18;
static void drawGameos(int dx = 0) { u8g2.setBitmapMode(1); u8g2.drawXBM(LX + dx, LY, GOS_BIGLOGO_W, GOS_BIGLOGO_H, GOS_BIGLOGO); }
static void bolt(int x0, int y0, int x1, int y1, int wild, int thick, uint32_t seed) {        // ламана блискавка; seed — форма
  uint32_t r = seed * 2654435761u; auto rnd = [&](int n) { r = r * 1664525u + 1013904223u; return (int)((r >> 16) % (2 * n + 1)) - n; };
  int px = x0, py = y0; for (int i = 1; i <= 7; i++) { int x = x0 + (x1 - x0) * i / 7 + (i < 7 ? rnd(wild) : 0), y = y0 + (y1 - y0) * i / 7; for (int k = 0; k < thick; k++) u8g2.drawLine(constrain(px + k, 0, 127), py, constrain(x + k, 0, 127), y);
    if (thick > 1 && (i == 3 || i == 5)) u8g2.drawLine(constrain(x, 0, 127), y, constrain(x + (i == 3 ? 16 : -18), 0, 127), min(63, y + 9)); px = x; py = y; }
}
void glint(int x, int y0, int y1) { u8g2.setDrawColor(0); for (int w = 0; w < 5; w++) if (w != 2) u8g2.drawLine(constrain(x + w + 7, 0, 127), y0, constrain(x + w, 0, 127), y1); u8g2.setDrawColor(1); }

// Найдовші паузи між кадрами вступу — видно командою jank
void jankIntro(uint32_t ms, uint32_t at);
void bootIntro() {
  const bool full = vs.bootLogo && !bootSafeMode;
  const float HIT = full ? 1.25f : 0.2f, WORD = HIT + 0.15f, MORPH = WORD + 1.45f, OUT = full ? MORPH + 1.9f : WORD + 1.15f, END = OUT + 0.38f;
  Spark* sp = (Spark*)malloc(sizeof(Spark) * SPARKS); uint8_t (*pt)[2] = (uint8_t(*)[2])malloc(SPARKS * 2); int n = 0;
  if (sp && pt) {
    u8g2.clearBuffer(); u8g2.setDrawColor(1); drawVoltix(); n = grab(pt); for (int i = 0; i < n; i++) { sp[i].ax = pt[i][0]; sp[i].ay = pt[i][1]; }
    u8g2.clearBuffer(); drawGameos(); int m = grab(pt);
    for (int i = 0; i < n; i++) { int j = (long)i * m / max(1, n); sp[i].bx = pt[j][0]; sp[i].by = pt[j][1]; float a = random(628) / 100.0f, v = 30 + random(90); sp[i].vx = (int8_t)(cosf(a) * v); sp[i].vy = (int8_t)(sinf(a) * v * 0.6f); sp[i].d = random(100); }
  }
  free(pt);
  struct Star { float x, y, z; } st[46]; auto seedStar = [](Star& s, float z) { float a = random(628) / 100.0f, r = 5 + random(60); s = {cosf(a) * r, sinf(a) * r * 0.7f, z}; };
  for (Star& s : st) seedStar(s, 0.15f + random(85) / 100.0f);
  uint32_t t0 = millis(); float last = 0; bool down = anyKeyDown(), boom = false, chord = false; const bool snd = vs.bootSound && !bootSafeMode;
  for (;;) {
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
    { static uint32_t p = 0; const uint32_t n = millis(); if (p && n - p > 24 && n > t0) jankIntro(n - p, p - t0); p = n; }
#endif
    float t = (millis() - t0) / 1000.0f, dt = min(0.05f, t - last); last = t; if (t > END) break;
    bool k = anyKeyDown(); if (k && !down && t > 0.15f) break; down = k; esp_task_wdt_reset();
    if (snd && full && t < HIT) audioBootHum(t / HIT);
    if (!boom && t >= HIT) { boom = true; if (snd) audioBootHit(); }
    if (!chord && t >= (full ? MORPH + 0.3f : WORD + 0.75f)) { chord = true; if (snd) audioBootLogo(); }
    u8g2.clearBuffer(); u8g2.setDrawColor(1); u8g2.setFontMode(1);
    const float out = easeInOutQuad(seg(t, OUT, END - OUT)); const int sh = t > HIT && t < HIT + 0.3f ? (int)roundf(sinf(t * 95) * 3 * (1 - seg(t, HIT, 0.3f))) : 0;
    // зорі: до удару — розгін, після — спокійне тло, на виході — знову ривок
    float speed = t < HIT ? (full ? 0.12f + 1.7f * powf(t / HIT, 3) : 0.4f) : 0.10f + out * 2.6f;
    for (Star& s : st) {
      float z0 = s.z; s.z -= speed * dt; if (s.z < 0.05f) { seedStar(s, 1); continue; }
      float zt = min(1.0f, z0 + speed * 0.05f); int x1 = 64 + (int)(s.x / s.z), y1 = 32 + (int)(s.y / s.z), x0 = 64 + (int)(s.x / zt), y0 = 32 + (int)(s.y / zt);
      if (x1 < 0 || x1 > 127 || y1 < 0 || y1 > 63) { seedStar(s, 0.8f + random(20) / 100.0f); continue; }
      if (boom && out <= 0 && y1 > 13 && y1 < 60 && t > WORD + 0.3f) continue;             // за написом темно — літери лишаються чистими
      if (abs(x1 - x0) + abs(y1 - y0) > 2) u8g2.drawLine(x0, y0, x1, y1); else u8g2.drawPixel(x1, y1); if (s.z < 0.3f && x1 < 127) u8g2.drawPixel(x1 + 1, y1);
    }
    if (full && t < HIT) {                                                 // енергія стягується в точку
      for (int j = 0; j < 2; j++) { float f = fmodf(t * 1.6f + j * 0.5f, 1.0f); int r = (int)((1 - f) * 34); if (t > 0.35f && r > 2) u8g2.drawCircle(64, 32, r); }
      int r = (int)(seg(t, 0.3f, HIT - 0.3f) * 5 + (sinf(t * 40) > 0 ? 1 : 0)); if (t > 0.3f) u8g2.drawDisc(64, 32, r);
    }
    if (t > HIT - 0.12f && t < HIT + 0.22f) bolt(58 + (int)(millis() / 50 % 3) * 6, 0, 64, 32, 10, 3, millis() / 55);
    // ударна хвиля
    float w = seg(t, HIT, 0.6f); if (w > 0 && w < 1) { int r = (int)(easeOutCubic(w) * 84); u8g2.drawCircle(64 + sh, 32, r); if (w < 0.6f) u8g2.drawCircle(64 + sh, 32, max(1, r - 2)); if (r > 14) u8g2.drawCircle(64 + sh, 32, r - 12); }
    // іскри → VOLTIX → GameOS → повз камеру
    const float mo = full ? seg(t, MORPH, 0.65f) : 0;
    if (boom) {
      const bool solidA = t > WORD + 0.95f && mo <= 0, solidB = mo >= 1;
      if (out <= 0 && solidA) { drawVoltix(); float g = seg(t, WORD + 0.98f, 0.35f); if (g > 0 && g < 1) glint(4 + (int)(g * 114), 15, 44); }
      else if (out <= 0 && solidB) { drawGameos(); float g = seg(t, MORPH + 0.75f, 0.45f); if (g > 0 && g < 1) glint((int)(g * 118), LY - 1, LY + GOS_BIGLOGO_H); }
      else for (int i = 0; i < n; i++) {
        const Spark& s = sp[i]; float x, y;
        if (mo > 0) { float f = easeInOutQuad(constrain(mo * 1.5f - s.d / 200.0f, 0.0f, 1.0f)); x = s.ax + (s.bx - s.ax) * f + s.vx * 0.16f * sinf(f * 3.1416f); y = s.ay + (s.by - s.ay) * f + s.vy * 0.34f * sinf(f * 3.1416f); }
        else { float f = easeOutCubic(constrain((t - HIT) / 0.95f * 1.25f - s.d / 400.0f, 0.0f, 1.0f)), b = min(1.0f, (t - HIT) / 0.18f), q = 1 - f; float cx = 64 + s.vx * b, cy = 32 + s.vy * b; x = cx * q + s.ax * f - (s.ay - 32) * sinf(f * 3.1416f) * 0.5f; y = cy * q + s.ay * f + (s.ax - 64) * sinf(f * 3.1416f) * 0.12f; }
        if (out > 0) { float z = 1 + out * (2.5f + s.d / 14.0f); x = 64 + (x - 64) * z; y = 32 + (y - 32) * z; }
        int xi = (int)roundf(x) + sh, yi = (int)roundf(y); if (xi >= 0 && xi < 128 && yi >= 0 && yi < 64) { u8g2.drawPixel(xi, yi); if (out > 0.35f && xi < 127) u8g2.drawPixel(xi + 1, yi); }
      }
      // розряди по літерах одразу після складання
      if (mo <= 0 && out <= 0 && t > WORD + 0.55f && t < WORD + 1.0f && (millis() / 45) % 3) { int s = millis() / 90; bolt(14 + s * 37 % 90, 46, 24 + s * 53 % 90, 10, 7, 1, s); }
      if (out <= 0 && !full && bootSafeMode) { u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(57, "SAFE MODE"); }
      if (mo >= 1 && out <= 0) {
        float ul = easeOutCubic(seg(t, MORPH + 0.65f, 0.35f)); int uw = (int)(ul * 100); if (uw > 3) u8g2.drawHLine(64 - uw / 2, LY + 15, uw);
        float v = easeOutBack(seg(t, MORPH + 0.8f, 0.35f)); if (v > 0) { u8g2.setFont(u8g2_font_helvB08_tr); const char* ver = "V" VOLTIX_VERSION; u8g2.setClipWindow(0, LY + 17, 128, 64); u8g2.drawStr(64 - u8g2.getStrWidth(ver) / 2, 46 - (int)((1 - v) * 14), ver); u8g2.setMaxClipWindow(); }
        const char* by = "by voltimeter"; int c = (int)((t - MORPH - 0.95f) / 0.028f); if (c > 0) { u8g2.setFont(u8g2_font_4x6_tf); char b[16]; strlcpy(b, by, min(c, 13) + 1); int bx = 64 - u8g2.getStrWidth(by) / 2; u8g2.drawStr(bx, 58, b); if (c < 13) u8g2.drawBox(bx + u8g2.getStrWidth(b), 53, 3, 5); }
      }
    }
    if (t > HIT && t < HIT + 0.07f) { u8g2.setDrawColor(1); u8g2.drawBox(0, 0, 128, 64); u8g2.setDrawColor(0); bolt(64, 0, 64, 63, 12, 3, 7); u8g2.setDrawColor(1); }     // спалах
    u8g2.sendBuffer(); delay(4);
  }
  free(sp); keyConsumeAll(); u8g2.setDrawColor(1); audioBootHum(-1);
  extern void launcherEnter(); launcherEnter();              // останній кадр лишається на екрані: політ підхоплює головне меню
}

// ══ BIOS: утримати ← і → під час увімкнення ═════════════════════════════════
// Екран POST (перевірка заліза рядками), далі налаштування з вкладками, як у справжнього BIOS.
// ←/→ — вкладки, ↑/↓ — пункт, A — змінити / виконати, B — вийти й завантажитись.
enum BiosKind : uint8_t { BK_INFO, BK_TOGGLE, BK_CHOICE, BK_ACTION };
struct BiosItem { const char* name; BiosKind kind; };
static const BiosItem B_MAIN[] = {{"System", BK_INFO}, {"Board", BK_INFO}, {"CPU", BK_INFO}, {"Flash", BK_INFO}, {"Free RAM", BK_INFO}, {"Last reset", BK_INFO}};
static const BiosItem B_HW[] = {{"Display bus", BK_CHOICE}, {"Battery calib.", BK_INFO}, {"Button test", BK_ACTION}, {"Btn pins", BK_INFO}};
static const BiosItem B_BOOT[] = {{"Boot animation", BK_TOGGLE}, {"Boot sound", BK_TOGGLE}, {"Hotspot at boot", BK_TOGGLE}, {"Wi-Fi auto-connect", BK_TOGGLE}, {"Safe mode (once)", BK_ACTION}};
static const BiosItem B_TOOLS[] = {{"Crash log", BK_ACTION}, {"Reset settings", BK_ACTION}, {"Format files", BK_ACTION}, {"Factory reset", BK_ACTION}};
static const BiosItem B_EXIT[] = {{"Save & boot", BK_ACTION}, {"Restart", BK_ACTION}};
struct BiosTab { const char* name; const BiosItem* items; int n; };
static const BiosTab TABS[] = {{"Main", B_MAIN, 6}, {"Hardware", B_HW, 4}, {"Boot", B_BOOT, 5}, {"Tools", B_TOOLS, 4}, {"Exit", B_EXIT, 2}};
static const int NTABS = 5;

static const char* biosValue(int tab, int i) {
  static char b[28];
  b[0] = 0;
  switch (tab * 10 + i) {
    case 0: return "GameOS " VOLTIX_VERSION;
#if defined(BOARD_ULTRA)
    case 1: return "Ultra (ESP32-S3)";
#else
    case 1: return "ESP32 WROOM";
#endif
    case 2: snprintf(b, sizeof b, "%u MHz", (unsigned)ESP.getCpuFreqMHz()); break;
    case 3: snprintf(b, sizeof b, "%u MB", (unsigned)(ESP.getFlashChipSize() >> 20)); break;
    case 4: snprintf(b, sizeof b, "%u KB", (unsigned)(ESP.getFreeHeap() / 1024)); break;
    case 5: return resetReason();
    case 10: { static const char* n[] = {"400 kHz", "800 kHz", "1 MHz"}; return n[vs.dispSpeed > 2 ? 1 : vs.dispSpeed]; }
    case 11: { extern float batteryCalibration; snprintf(b, sizeof b, "x%.3f", batteryCalibration); break; }
    case 13: snprintf(b, sizeof b, "%d,%d,%d,%d,%d,%d", BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B); break;
    case 20: return vs.bootLogo ? "[On]" : "[Off]";
    case 21: return vs.bootSound ? "[On]" : "[Off]";
    case 22: return vs.apOnBoot ? "[On]" : "[Off]";
    case 23: return vs.autoConnect ? "[On]" : "[Off]";
    default: if (TABS[tab].items[i].kind == BK_ACTION) return "Enter";
  }
  return b;
}

static void biosCrashLog() {
  char lines[5][40] = {}; int n = 0;
  File f = LittleFS.open("/logs/crash.log", "r");
  if (f) { while (f.available()) { String s = f.readStringUntil('\n'); strlcpy(lines[n % 5], s.c_str(), 40); n++; } f.close(); }
  keyConsumeAll();
  for (;;) {
    uiFrameBegin(); esp_task_wdt_reset();
    if (keyPressed(BTN_A) || keyPressed(BTN_B)) { keyConsumeAll(); return; }
    u8g2.clearBuffer();
    u8g2.drawBox(0, 0, 128, 10); u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(3, 8, "Crash log"); u8g2.setDrawColor(1);
    u8g2.setFont(u8g2_font_4x6_tf);
    if (!n) u8g2.drawStr(3, 24, "No crashes recorded. Good!");
    for (int k = 0; k < min(n, 5); k++) u8g2.drawStr(2, 19 + k * 8, lines[(n - min(n, 5) + k) % 5]);
    u8g2.drawStr(3, 63, "A/B: back");
    u8g2.sendBuffer(); frameLimiter();
  }
}

// POST: рядки перевірки друкуються один за одним
static void biosPost() {
  const char* L[6];
  char l1[32], l2[32], l3[32];
  snprintf(l1, sizeof l1, "CPU %u MHz ......... OK", (unsigned)ESP.getCpuFreqMHz());
  snprintf(l2, sizeof l2, "RAM %u KB .......... OK", (unsigned)(ESP.getHeapSize() / 1024));
  snprintf(l3, sizeof l3, "Flash %u MB ........ OK", (unsigned)(ESP.getFlashChipSize() >> 20));
  L[0] = "GameOS BIOS v" VOLTIX_VERSION; L[1] = l1; L[2] = l2; L[3] = l3; L[4] = "Display SH1106 .... OK"; L[5] = "Files LittleFS .... OK";
  uint32_t t0 = millis();
  while (millis() - t0 < 1300) {
    esp_task_wdt_reset();
    int shown = (millis() - t0) / 170;
    u8g2.clearBuffer(); u8g2.setFont(u8g2_font_4x6_tf);
    for (int i = 0; i < 6 && i <= shown; i++) {
      if (i == 0) { u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(2, 8, L[0]); u8g2.setFont(u8g2_font_4x6_tf); continue; }
      int ch = i == shown ? (int)(((millis() - t0) % 170) / 6) : 40;
      char b[40]; strlcpy(b, L[i], min(ch, 39) + 1);
      u8g2.drawStr(2, 10 + i * 8, b);
    }
    if ((millis() / 250) & 1) u8g2.drawBox(2, 58, 4, 5);
    u8g2.sendBuffer(); delay(10);
  }
}

void bootBiosCheck() {
  pinMode(BTN_LEFT, INPUT_PULLUP); pinMode(BTN_RIGHT, INPUT_PULLUP);
  delay(5);
  if (!(digitalRead(BTN_LEFT) == LOW && digitalRead(BTN_RIGHT) == LOW)) return;
  biosPost();
  while (digitalRead(BTN_LEFT) == LOW || digitalRead(BTN_RIGHT) == LOW) { esp_task_wdt_reset(); delay(10); }
  keyConsumeAll();
  int tab = 0; float tabX = 0, tabV = 0;
  UiList l;
  for (;;) {
    uiFrameBegin(); esp_task_wdt_reset();
    const BiosTab& T = TABS[tab];
    l.count = T.n; l.top = 21; l.rowH = 9; l.visible = 4; l.wrap = true;
    uiListInput(l);
    if (keyPressed(BTN_RIGHT)) { tab = (tab + 1) % NTABS; l = UiList(); audioTone(900, 15); }
    if (keyPressed(BTN_LEFT)) { tab = (tab + NTABS - 1) % NTABS; l = UiList(); audioTone(900, 15); }
    if (keyPressed(BTN_B)) { settingsSave(); keyConsumeAll(); return; }
    if (keyPressed(BTN_A)) {
      audioTone(1200, 20);
      switch (tab * 10 + l.idx) {
        case 10: vs.dispSpeed = (vs.dispSpeed + 1) % 3; displaySetSpeed(vs.dispSpeed); break;
        case 12: bootButtonTest(); break;
        case 20: vs.bootLogo = !vs.bootLogo; break;
        case 21: vs.bootSound = !vs.bootSound; break;
        case 22: vs.apOnBoot = !vs.apOnBoot; break;
        case 23: vs.autoConnect = !vs.autoConnect; break;
        case 24: bootSafeMode = true; settingsSave(); keyConsumeAll(); return;
        case 30: biosCrashLog(); break;
        case 31: if (uiConfirm("Reset settings", "Wi-Fi passwords", "and files stay")) {
                   settingsWipe(false); ESP.restart(); } break;
        case 32: if (uiConfirm("Format files", "All files will be", "deleted!")) { boardDiskFormat(); uiToast("Formatted"); } break;
        case 33: if (uiConfirm("Factory reset", "Erase EVERYTHING?")) {
                   settingsWipe(true); boardDiskFormat(); ESP.restart(); } break;
        case 40: settingsSave(); keyConsumeAll(); return;
        case 41: settingsSave(); ESP.restart(); break;
      }
    }
    springTo(tabX, tabV, (float)tab, 300, 24);
    // ── малювання: інверсний заголовок, вкладки, список «назва ..... значення», підказки
    u8g2.clearBuffer();
    u8g2.drawBox(0, 0, 128, 9);
    u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(2, 7, "GameOS BIOS Setup Utility");
    u8g2.setDrawColor(1);
    int x = 1, tx[NTABS], tw[NTABS];
    for (int i = 0; i < NTABS; i++) { tw[i] = u8g2.getStrWidth(TABS[i].name) + 4; tx[i] = x; x += tw[i] + 1; }
    float tf = constrain(tabX, 0.0f, (float)(NTABS - 1));     // пружина може перелетіти за край
    int lo = (int)floorf(tf), hi = min(NTABS - 1, lo + 1); float f = tf - lo;
    int hx = tx[lo] + (int)((tx[hi] - tx[lo]) * f), hw = tw[lo] + (int)((tw[hi] - tw[lo]) * f);
    u8g2.drawBox(hx, 11, hw, 8);
    for (int i = 0; i < NTABS; i++) { u8g2.setDrawColor(i == tab ? 0 : 1); u8g2.drawStr(tx[i] + 2, 17, TABS[i].name); }
    u8g2.setDrawColor(1);
    u8g2.drawHLine(0, 20, 128);
    struct Ctx { int tab; } c = {tab};
    uiListDraw(l, [](int i, int y, bool, void* p) {
      int tb = ((Ctx*)p)->tab;
      u8g2.setFont(u8g2_font_4x6_tf);
      u8g2.drawStr(3, y + 7, TABS[tb].items[i].name);
      const char* v = biosValue(tb, i);
      u8g2.drawStr(120 - u8g2.getStrWidth(v), y + 7, v);
    }, &c);
    u8g2.drawHLine(0, 57, 128);
    u8g2.drawStr(2, 63, "</>tab ^v item A set B boot");
    u8g2.sendBuffer();
    frameLimiter();
  }
}
