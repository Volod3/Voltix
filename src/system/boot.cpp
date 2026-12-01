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
  const uint32_t DUR = 1700;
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
    // літери падають по черзі
    u8g2.setFont(u8g2_font_logisoso18_tr);
    const char* name = "GAMEOS";
    int x = 38;
    for (int i = 0; name[i]; i++) {
      float li = easeOutBack(constrain((t - 0.3f - i * 0.07f) / 0.35f, 0.0f, 1.0f));
      char c[2] = {name[i], 0};
      if (li > 0) u8g2.drawStr(x, 34 - (int)((1 - li) * 34), c);
      x += u8g2.getStrWidth(c) + 1;
    }
    if (t > 0.8f) {
      u8g2.setFont(u8g2_font_4x6_tf);
      char v[24]; snprintf(v, sizeof v, "v%s%s", VOLTIX_VERSION, bootSafeMode ? "  SAFE MODE" : "");
      u8g2.drawStr(38, 44, v);
    }
    // смужка завантаження
    float p = easeInOutQuad(constrain((t - 0.4f) / 1.2f, 0.0f, 1.0f));
    u8g2.drawRFrame(24, 54, 80, 6, 3);
    if (p > 0.03f) u8g2.drawRBox(26, 56, (int)(76 * p), 2, 1);
    u8g2.sendBuffer();
    delay(8);
  }
}
