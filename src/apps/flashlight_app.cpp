// Voltix — ліхтарик
// A — увімк/вимк, ↑/↓ — режим, ←/→ — яскравість (5 рівнів), B — назад.
// Режими: Light, Strobe, SOS, Candle, Color, Screen (екран як лампа).
// Світять WS2812 і світлодіод на builtinPin; при виході все повертається як було.
#include "../voltix.h"

extern uint8_t builtinPin;
extern bool builtinLedEnabled;

static const char* const MODES[6] = {"Light", "Strobe", "SOS", "Candle", "Color", "Screen"};
static int mode = 0, level = 5;
static bool on = false;
static float br = 0;                 // поточна яскравість 0..1 (плавно)
static float modeX = 0, modeV = 0;
static uint32_t onT = 0;

struct Mote { float x, y, v; };
static Mote motes[10];

static float targetBrightness(uint32_t now) {
  if (!on) return 0;
  float lv = level / 5.0f;
  switch (mode) {
    case 1: return ((now - onT) % 160) < 60 ? lv : 0;                 // строб ~6 Гц
    case 2: {                                                         // ··· ——— ···
      static const uint8_t pat[] = {1,0,1,0,1,0,0,0,1,1,1,0,1,1,1,0,1,1,1,0,0,0,1,0,1,0,1,0,0,0,0,0,0,0};
      return pat[((now - onT) / 180) % sizeof(pat)] ? lv : 0;
    }
    case 3: {                                                         // свічка: шум із кількох синусів
      float n = 0.62f + 0.18f * sinf(now / 97.0f) + 0.12f * sinf(now / 41.0f + 1.7f) + 0.08f * sinf(now / 23.0f);
      return lv * constrain(n, 0.2f, 1.0f);
    }
    default: return lv;
  }
}

static void applyOutputs(float b, uint32_t now) {
#if CFG_USE_NEOPIXEL
  uint8_t v = (uint8_t)(b * 255);
  strip.setBrightness(255);
  if (mode == 4 && on) strip.setPixelColor(0, strip.gamma32(strip.ColorHSV((now * 12) & 0xFFFF, 255, v)));
  else if (mode == 3) strip.setPixelColor(0, strip.gamma32(strip.Color(v, (uint8_t)(v * 0.55f), (uint8_t)(v * 0.12f))));
  else strip.setPixelColor(0, strip.gamma32(strip.Color(v, v, v)));
  strip.show();
#endif
  if (builtinPin < 40) ledcWrite(3, (uint8_t)(b * 255));
  // у режимі Screen екран світить на повну, в інших — трохи яскравішає разом зі світлом
  uint8_t c = mode == 5 && on ? 255 : (uint8_t)(displayBrightness + (255 - displayBrightness) * b * 0.5f);
  u8g2.setContrast(c);
}

static void flashlightEnter() {
  on = false; br = 0; modeX = mode; modeV = 0;
  if (builtinPin < 40) { ledcSetup(3, 5000, 8); ledcAttachPin(builtinPin, 3); ledcWrite(3, 0); }
  for (auto& m : motes) { m.x = 60 + random(68); m.y = random(14, 50); m.v = 4 + random(10); }
}

// Вихід: гасимо все і повертаємо LED, D2 та контраст у звичний стан
static void flashlightExit() {
  on = false; br = 0;
#if CFG_USE_NEOPIXEL
  strip.setBrightness(ledBrightness); strip.setPixelColor(0, 0); strip.show();
#endif
  if (builtinPin < 40) { ledcWrite(3, 0); ledcDetachPin(builtinPin); pinMode(builtinPin, OUTPUT); digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW); }
  u8g2.setContrast(displayBrightness);
}

static void drawTorch(float b, uint32_t now) {
  // промінь: конус від лінзи (x=46) направо, з растровим загасанням
  if (b > 0.02f) {
    static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    for (int x = 47; x < 128; x++) {
      float d = (x - 47) / 81.0f;
      int half = 6 + (int)(d * 26);
      float inten = b * (1.0f - d * 0.75f);
      // легке мерехтіння «променів»
      for (int y = 32 - half; y <= 32 + half; y++) {
        if (y < 12 || y > 52) continue;
        float edge = 1.0f - fabsf(y - 32) / (float)(half + 1);
        float v = inten * (0.35f + 0.65f * edge) + 0.06f * sinf(y * 0.9f + now / 140.0f);
        if (v * 16 > bayer[(y & 3) * 4 + (x & 3)]) u8g2.drawPixel(x, y);
      }
    }
    // пилинки у промені — темні цятки, що повільно пливуть
    u8g2.setDrawColor(0);
    for (auto& m : motes) {
      m.x += m.v * uiDt(); m.y += sinf(now / 600.0f + m.v) * 0.05f;
      if (m.x > 127) { m.x = 50; m.y = random(20, 44); }
      u8g2.drawPixel((int)m.x, (int)m.y);
    }
    u8g2.setDrawColor(1);
  }
  // корпус ліхтарика
  u8g2.setDrawColor(0); u8g2.drawBox(0, 20, 48, 25); u8g2.setDrawColor(1);
  u8g2.drawRFrame(4, 27, 28, 11, 3);                      // ручка
  for (int x = 9; x < 29; x += 4) u8g2.drawVLine(x, 29, 7); // рифлення
  u8g2.drawLine(31, 27, 40, 22); u8g2.drawLine(31, 37, 40, 42);   // розтруб
  u8g2.drawVLine(40, 22, 21);
  u8g2.drawBox(41, 22, 4, 21);                            // скло
  if (b < 0.05f) { u8g2.setDrawColor(0); u8g2.drawBox(42, 24, 2, 17); u8g2.setDrawColor(1); }
  // кнопка на корпусі «натискається»
  int press = (now - onT < 150) ? 1 : 0;
  u8g2.drawBox(14, 25 + press, 6, 2 - press);
}

void appFlashlightRun() {
  if (navJustEntered()) flashlightEnter();
  uint32_t now = millis();
  if (keyPressed(BTN_A)) { on = !on; onT = now; if (on) sndFlashOn(); else sndFlashOff(); }
  if (keyPressed(BTN_DOWN)) { mode = (mode + 1) % 6; onT = now; audioEvent(SND_NAV); }
  if (keyPressed(BTN_UP)) { mode = (mode + 5) % 6; onT = now; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_RIGHT) && level < 5) { level++; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_LEFT) && level > 1) { level--; audioEvent(SND_NAV); }
  if (keyPressed(BTN_B)) { flashlightExit(); audioEvent(SND_BACK); navBack(); return; }

  float t = targetBrightness(now);
  // строб і SOS — різко, решта — плавно
  if (mode == 1 || mode == 2) br = t; else animTo(br, t, 0.35f);
  applyOutputs(br, now);
  springTo(modeX, modeV, (float)mode, 280, 24);

  u8g2.clearBuffer();
  if (mode == 5 && on) {
    // екран-лампа: суцільне світло, підпис ледь видно
    u8g2.drawBox(0, 0, 128, 64);
    u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 63, "A: off   B: back"); u8g2.setDrawColor(1);
    u8g2.sendBuffer();
    return;
  }
  drawTorch(mode == 5 ? 0 : br, now);
  // шапка: назва режиму їде каруселлю
  u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 128, 12); u8g2.drawBox(0, 53, 128, 11); u8g2.setDrawColor(1);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.setClipWindow(0, 0, 84, 11);
  for (int i = 0; i < 6; i++) {
    float off = i - modeX;
    if (fabsf(off) > 1.2f) continue;
    int x = 4 + (int)roundf(off * 90);
    if (x < 0) continue;
    u8g2.drawStr(x, 9, MODES[i]);
  }
  u8g2.setMaxClipWindow();
  drawBattery();
  // низ: стан і рівень
  u8g2.setFont(u8g2_font_7x13B_tf);
  u8g2.drawStr(3, vs.showFps ? 56 : 63, on ? "ON" : "OFF");
  for (int i = 0; i < 5; i++) {
    int h = 3 + i * 2, x = 34 + i * 6;
    if (i < level) u8g2.drawBox(x, 62 - h, 4, h); else u8g2.drawFrame(x, 62 - h, 4, h);
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(72, 57, "A:on  <>:level");
  u8g2.drawStr(72, 63, "^v:mode B:back");
  u8g2.sendBuffer();
}
