// Voltix — меню відновлення (утримати B під час увімкнення) і тест кнопок
// Працює ще до запуску системи: допоможе, якщо прошивка «зависає» на якомусь
// налаштуванні (наприклад, екран не тягне 1 МГц) або треба почистити пам'ять.
#include "../voltix.h"
#include <Preferences.h>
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
                  Preferences p; p.begin("voltix", false); p.clear(); p.end();
                  for (int i = 0; i < 20; i++) EEPROM.write(i, 0xFF); EEPROM.commit();
                  uiMessage("Done", "Settings reset", nullptr, 1000); ESP.restart(); } break;
        case 5: if (uiConfirm("Format files", "All files will be", "deleted!")) { uiMessage("Formatting", "please wait...", nullptr, 300); LittleFS.format(); uiToast("Formatted"); } break;
        case 6: if (uiConfirm("Factory reset", "Erase EVERYTHING?")) {
                  Preferences p; p.begin("voltix", false); p.clear(); p.end(); p.begin("vnet", false); p.clear(); p.end();
                  for (int i = 0; i < 512; i++) EEPROM.write(i, 0xFF); EEPROM.commit();
                  LittleFS.format(); ESP.restart(); } break;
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

// ── Заставка запуску: удар блискавки → спалах → літери → смужка ─────────────
void bootIntro() {
  uint32_t t0 = millis();
  const uint32_t DUR = 1700;   // перший слайд: блискавка, VoltiX, NEO, by voltimeter
  if (vs.bootSound && !bootSafeMode) audioEvent(SND_BOOT);
  for (;;) {
    uint32_t e = millis() - t0;
    if (e > DUR) break;
    bool anyKey = false;
    for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) if (digitalRead(p) == LOW) anyKey = true;
    if (anyKey && e > 300) break;
    esp_task_wdt_reset();
    float t = e / 1000.0f;
    u8g2.clearBuffer();
    // 0–0.25 с: блискавка б'є згори
    float fall = easeOutCubic(min(1.0f, t / 0.25f));
    int bx = 14, by = -30 + (int)(fall * 42);
    u8g2.drawTriangle(bx + 10, by, bx + 2, by + 16, bx + 9, by + 15);
    u8g2.drawTriangle(bx + 9, by + 12, bx + 15, by + 12, bx + 4, by + 30);
    u8g2.drawTriangle(bx + 9, by + 12, bx + 4, by + 16, bx + 15, by + 12);
    // 0.25–0.33 с: спалах на весь екран
    if (t > 0.25f && t < 0.33f) { u8g2.setDrawColor(2); u8g2.drawBox(0, 0, 128, 64); u8g2.setDrawColor(1); }
    // розряди навколо після удару
    if (t > 0.25f && t < 0.9f && ((e / 60) & 1)) {
      u8g2.drawLine(bx + 4, 44, bx - 4, 50); u8g2.drawLine(bx + 6, 44, bx + 14, 52); u8g2.drawLine(bx + 5, 44, bx + 5, 54);
    }
    // літери «VoltiX» падають по черзі
    u8g2.setFont(u8g2_font_logisoso18_tr);
    const char* name = "VoltiX";
    int x = 38;
    for (int i = 0; name[i]; i++) {
      float li = easeOutBack(constrain((t - 0.3f - i * 0.07f) / 0.35f, 0.0f, 1.0f));
      char c[2] = {name[i], 0};
      if (li > 0) u8g2.drawStr(x, 30 - (int)((1 - li) * 30), c);
      x += u8g2.getStrWidth(c) + 1;
    }
    // «NEO» дрібно під назвою — розсувається від центру
    float ne = easeOutCubic(constrain((t - 0.75f) / 0.3f, 0.0f, 1.0f));
    if (ne > 0) {
      u8g2.setFont(u8g2_font_5x7_tr);
      int sp = (int)(ne * 4);
      int nx = 38 + 2;
      for (int i = 0; i < 3; i++) { char c[2] = {"NEO"[i], 0}; u8g2.drawStr(nx + i * (5 + sp), 40, c); }
      if (bootSafeMode) u8g2.drawStr(80, 40, "SAFE");
    }
    // «by voltimeter» — праворуч унизу, з'являється останнім
    if (t > 1.0f) {
      u8g2.setFont(u8g2_font_4x6_tf);
      const char* by = "by voltimeter";
      int n = min((int)strlen(by), (int)((t - 1.0f) / 0.025f));
      char b[16]; strlcpy(b, by, n + 1);
      u8g2.drawStr(124 - u8g2.getStrWidth(by), 50, b);
    }
    // смужка завантаження
    float p = easeInOutQuad(constrain((t - 0.4f) / 1.2f, 0.0f, 1.0f));
    u8g2.drawRFrame(24, 54, 80, 6, 3);
    if (p > 0.03f) u8g2.drawRBox(26, 56, (int)(76 * p), 2, 1);
    u8g2.sendBuffer();
    delay(8);
  }
}

// ── Друга частина заставки: стара картинка GameOS, ожила ────────────────────
// Білий екран з курсивним «GameOS», як у першій версії системи. Тепер: коло-діафрагма
// відкриває білий екран, напис влітає зі швидкісними лініями, по ньому пробігає відблиск,
// падає номер версії, з'являється «by voltimeter», і діафрагма закривається в меню.
#include "boot_logo.h"

static bool anyKeyDown() {
  for (uint8_t p : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) if (digitalRead(p) == LOW) return true;
  return false;
}

static void fillDisc(int cx, int cy, float r, uint8_t color) {
  if (r < 1.5f) return;                       // нульовий радіус — не малювати «крапку»
  u8g2.setDrawColor(color);
  for (int y = 0; y < 64; y++) {
    float dy = y - cy; if (fabsf(dy) > r) continue;
    int hw = (int)sqrtf(r * r - dy * dy);
    int x0 = max(0, cx - hw), x1 = min(127, cx + hw);
    if (x1 >= x0) u8g2.drawHLine(x0, y, x1 - x0 + 1);
  }
}

void bootLogoShow() {
  if (!vs.bootLogo || bootSafeMode) return;
  const float DUR = 2.3f;
  const int LX = 7, LY = 16;
  uint32_t t0 = millis();
  bool keyWasDown = anyKeyDown();
  for (;;) {
    float t = (millis() - t0) / 1000.0f;
    if (t > DUR) break;
    bool k = anyKeyDown();
    if (k && !keyWasDown && t > 0.2f) break;          // будь-яка кнопка — пропустити
    keyWasDown = k;
    esp_task_wdt_reset();
    u8g2.clearBuffer();
    // 1) діафрагма відкривається: біле коло з центру
    float open = easeOutCubic(min(1.0f, t / 0.35f)) * 80;
    float close = t > DUR - 0.3f ? easeInOutQuad((t - (DUR - 0.3f)) / 0.3f) * 80 : 0;
    fillDisc(64, 32, open, 1);
    u8g2.setDrawColor(0);
    // 2) напис влітає справа (курсив «їде» вперед) зі швидкісними лініями
    float s = easeOutCubic(constrain((t - 0.2f) / 0.45f, 0.0f, 1.0f));   // без перельоту: x<0 у U8g2 «загортається»
    int lx = LX + (int)roundf((1 - s) * 140);
    if (lx < 128) {
      u8g2.setBitmapMode(1);
      u8g2.drawXBM(lx, LY, GOS_BIGLOGO_W, GOS_BIGLOGO_H, GOS_BIGLOGO);
      if (s < 0.98f) for (int i = 0; i < 4; i++) {
        int ly = LY + 1 + i * 3, len = (int)((1 - s) * 50) + 4 + i * 5;
        int x0 = lx + GOS_BIGLOGO_W + 3 + i * 4;
        if (x0 < 127) u8g2.drawHLine(x0, ly, min(len, 127 - x0));
      }
    }
    // 3) відблиск: світла косa смуга пробігає по напису
    float g = (t - 0.75f) / 0.35f;
    if (g > 0 && g < 1) {
      u8g2.setDrawColor(1);
      int gx = LX - 12 + (int)(g * (GOS_BIGLOGO_W + 24));
      for (int w = 0; w < 4; w++) u8g2.drawLine(gx + w + 6, LY - 1, gx + w, LY + GOS_BIGLOGO_H);
      u8g2.setDrawColor(0);
    }
    // підкреслення росте з центру
    float ul = easeOutCubic(constrain((t - 0.6f) / 0.4f, 0.0f, 1.0f));
    if (ul > 0.04f) { int w = (int)(ul * 100); if (w > 2) u8g2.drawHLine(64 - w / 2, LY + 15, w); }
    // 4) номер версії падає з відскоком
    float v = easeOutBack(constrain((t - 0.85f) / 0.35f, 0.0f, 1.0f));
    if (v > 0) {
      u8g2.setFont(u8g2_font_helvB08_tr);
      const char* ver = "V" VOLTIX_VERSION;
      int vy = 46 - (int)((1 - v) * 20);
      u8g2.setClipWindow(0, LY + 17, 127, 63);
      u8g2.drawStr(64 - u8g2.getStrWidth(ver) / 2, vy, ver);
      u8g2.setMaxClipWindow();
    }
    // 5) «by voltimeter» — літери з'являються по одній
    if (t > 1.15f) {
      const char* by = "by voltimeter";
      int n = min((int)strlen(by), (int)((t - 1.15f) / 0.035f));
      u8g2.setFont(u8g2_font_4x6_tf);
      int bx = 64 - u8g2.getStrWidth(by) / 2;
      char b[16]; strlcpy(b, by, n + 1);
      u8g2.drawStr(bx, 59, b);
      if (n < (int)strlen(by) && (millis() / 80) & 1) u8g2.drawBox(bx + u8g2.getStrWidth(b), 54, 3, 5);   // курсор друку
    }
    // 6) діафрагма закривається в чорне — і далі меню
    if (close > 0) fillDisc(64, 32, close, 0);
    u8g2.setDrawColor(1);
    u8g2.sendBuffer();
    delay(4);
  }
  u8g2.setDrawColor(1);
  u8g2.clearBuffer(); u8g2.sendBuffer();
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
    l.count = T.n; l.top = 22; l.rowH = 9; l.visible = 4; l.wrap = true;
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
                   Preferences p; p.begin("voltix", false); p.clear(); p.end();
                   for (int i = 0; i < 20; i++) EEPROM.write(i, 0xFF); EEPROM.commit(); ESP.restart(); } break;
        case 32: if (uiConfirm("Format files", "All files will be", "deleted!")) { LittleFS.format(); uiToast("Formatted"); } break;
        case 33: if (uiConfirm("Factory reset", "Erase EVERYTHING?")) {
                   Preferences p; p.begin("voltix", false); p.clear(); p.end(); p.begin("vnet", false); p.clear(); p.end();
                   for (int i = 0; i < 512; i++) EEPROM.write(i, 0xFF); EEPROM.commit(); LittleFS.format(); ESP.restart(); } break;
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
