#include <Arduino.h>
#include <U8g2lib.h>
#include <EEPROM.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_task_wdt.h>
#include <esp_chip_info.h>
#include <esp_bt.h>
#include "driver/ledc.h"
#include "system/savers.h"
#include <math.h>
#include <memory>
#include <new>

// ── Температура чіпа — датчик у самому кристалі, раз на секунду ─────────
static float _chipTempCached = 0.0f;
static unsigned long _chipTempLastMs = 0;

static void updateChipTemp() {
  unsigned long now = millis();
  if (_chipTempCached == 0.0f || now - _chipTempLastMs >= 1000UL) {
    float v = temperatureRead(); if (v > -30 && v < 130) _chipTempCached = _chipTempCached == 0.0f ? v : _chipTempCached + (v - _chipTempCached) * 0.35f;   // датчик тремтить на пів градуса
    _chipTempLastMs = now;
  }
}
static float readChipTemp() { return _chipTempCached; }
float chipTemp() { return _chipTempCached; }
#include "voltix.h"
#include <esp_system.h>
#include "system/sleep.h"
#include "system/blehost.h"
#include "system/net.h"
#include "system/board.h"
#include "system/downloads.h"
#include "system/promicro.h"


#if CFG_USE_NEOPIXEL
 #include <Adafruit_NeoPixel.h>
#endif

const char* ssid = "GameOS";
const char* password = "12345678";

VoltixDisplay u8g2(U8G2_R0, U8X8_PIN_NONE, PIN_I2C_SCL, PIN_I2C_SDA);   // піни I2C — з профілю плати

bool wifiEnabled = false;
bool wifiJustEntered = false; // ігнорувати BTN_A одразу після входу
bool webMsgActive = false; // OLED message from web — hold until button press
bool gNeedReset = false;   // скинути стан гри при вході

uint8_t extraPin = PIN_EXTRA_DEFAULT; // GPIO tool (pin 5)
uint8_t servoGpio = PIN_SERVO_DEFAULT; // Серво (pin 2, спільний з builtin LED)
uint8_t wsPin = PIN_WS2812_DEFAULT; // WS2812
uint8_t builtinPin = PIN_BUILTIN_DEFAULT;
uint8_t irPin = IR_PIN_DEFAULT; // IR LED пін (def=33, alt=2,5)
uint8_t irRxPin = IR_RX_PIN;   // IR receiver пін (def=34, alt=5)

#define NUM_LEDS 1
#if CFG_USE_NEOPIXEL
StatusLed strip(NUM_LEDS, wsPin, NEO_GRB + NEO_KHZ800);
#endif

uint8_t ledBrightness = 128; // default 50%

GameMode currentMode = MODE_MENU;

struct MenuItem {
 const char* name;
 GameMode mode;
};

const MenuItem mainMenu[] = {
 {"GAMES", MODE_GAMES},
 {"SETTINGS", MODE_SETTINGS},
 {"OTHER", MODE_OTHER}
};
const int mainMenuSize = 3;

const MenuItem gamesList[] = {
 {"SNAKE", MODE_SNAKE},
 {"PONG", MODE_PONG},
 {"SPACE", MODE_SPACE},
 {"ARKANOID", MODE_ARKANOID},
 {"HOPPER", MODE_HOPPER},
 {"FLAPPY", MODE_FLAPPY}
};
const int gamesListSize = 6;

#define STR_ARK_EXIT "B - Exit"
#define STR_ARK_PLAY "A:Play B:Exit"
#define STR_ARK_START "A - Start"
#define STR_BACK "B:back"
#define STR_BATTERY_M "BATTERY"
#define STR_BAT_CALIB "BAT.CALIB"
#define STR_BAT_INFO "BATTERY INFO"
#define STR_BAT_LVL "Level:"
#define STR_BAT_VOLT "Voltage:"

#define STR_BEST "Best:"
#define STR_BRIGHTNESS "BRIGHTNESS"
#define STR_SOUND      "SOUND"
#define STR_CALCULATOR "CALCULATOR"
#define STR_CAL_CANCEL "B: cancel"
#define STR_CAL_DONE "Calibrated!"
#define STR_CAL_HINT1 "Fully charge battery"
#define STR_CAL_HINT2 "then press A."
#define STR_CAL_NEW "New:"
#define STR_CAL_NOW "Now:"
#define STR_CLASSIC "CLASSIC"
#define STR_CONNECT "CONNECT"
#define STR_DIFFICULTY "DIFFICULTY"
#define STR_EXTREME "EXTREME"
#define STR_FILES "FILES"
#define STR_FILES_HDR "FILES"
#define STR_FLASHLIGHT "FLASHLIGHT"
#define STR_FL_HINT "A:Toggle B:Back"
#define STR_FL_OFF "Status: OFF"
#define STR_FL_ON "Status: ON"
#define STR_GAMES "GAMES"
#define STR_GAME_OVER "GAME OVER"
#define STR_INFORMATION "INFORMATION"
#define STR_INFO_HDR "INFORMATION"
#define STR_LANGUAGE "LANGUAGE"
#define STR_LANG_NAME "ENG"
#define STR_LED_BRIGHT "LED BRIGHT"
#define STR_LED_ON "LED ON"
#define STR_LEVEL "Level:"
#define STR_LINES "Lines:"
#define STR_LIVES "Lives:"
#define STR_LOADING "Loading..."
#define STR_MENU "B:menu"
#define STR_NEW_RECORD "NEW RECORD!"
#define STR_NO_FILES "No files"
#define STR_OFF "OFF"
#define STR_ON "ON"
#define STR_OTHER "OTHER"
#define STR_PONG_1EASY "1P EASY"
#define STR_PONG_1HARD "1P HARD"
#define STR_PONG_2P "2 PLAYER"
#define STR_RETRY "A:retry"
#define STR_SCORE "Score:"
#define STR_SELECT "A:select"
#define STR_SETTINGS "SETTINGS"
#define STR_SETTINGS_M "SETTINGS"
#define STR_SNAKE_SCORE "Score:"
#define STR_SP_START "A: START"
#define STR_START "A:start"
#define STR_STOPWATCH "STOPWATCH"
#define STR_SW_PAUSE "A: Pause"
#define STR_SW_RESET "LEFT:Reset B:Back"
#define STR_SW_START "A: Start"
#define STR_TET_CONFIRM "A:confirm </> sel"
#define STR_TET_DOWN "DOWN-level sel"
#define STR_TET_EXIT "B - Exit"
#define STR_TET_HI "HI"
#define STR_TET_LNS "LNS"
#define STR_TET_LVL "LVL"
#define STR_TET_LVLSEL "START LEVEL"
#define STR_TET_SCR "SCR"
#define STR_TET_START "A - Start"
#define STR_TIMER "TIMER"
#define STR_TIM_MIN "MIN:"
#define STR_TIM_SEC "SEC:"
#define STR_TIM_STOP "B: Stop"
#define STR_TOOLS "TOOLS"
#define STR_VIBRATION "VIBRATION"
#define STR_WIFI_EXIT "B: exit"
#define STR_WIFI_ON "WiFi ON"
#define STR_YOU_WIN "YOU WIN!"
#define STR_TIM_HINT1 "UP/DN, RIGHT"
#define STR_TIM_HINT2 "UP/DN, LEFT"

#if CFG_USE_NEOPIXEL
const char* settingNames[] = {"BRIGHTNESS", "VIBRATION", "LED BRIGHT", "BATTERY CALIB"};
const int settingsSize = 4;
#else
const char* settingNames[] = {"BRIGHTNESS", "VIBRATION", "BATTERY CALIB"};
const int settingsSize = 3;
#endif
const char* ledColorNames[] = {"RAINBOW","OCEAN","FIRE","AURORA","PULSE","RED","GREEN","BLUE","YELLOW","CYAN","MAGENTA","WHITE",
  "PLASMA","POLICE","STORM","CANDLE","DISCO","HEART","SUNSET","MATRIX","ICE","STROBE"};
const uint8_t ledColorR[] = { 0, 0,255, 0, 0,255, 0, 0,255, 0,255,255, 0,0,0,0,0,0,0,0,0,0};
const uint8_t ledColorG[] = { 0,160, 60,200, 0, 0,255, 0,255,255, 0,255, 0,0,0,0,0,0,0,0,0,0};
const uint8_t ledColorB[] = { 0,255, 0,180,255, 0, 0,255, 0,255,255,255, 0,0,0,0,0,0,0,0,0,0};
extern const int ledColorCount;   // без цього const мав би внутрішнє зв'язування і web.cpp/settings не побачили б його
const int ledColorCount = 22;

// ── Нові ефекти RGB-світлодіода (індекси 12..21) ─────────────────────────────
// Кожен рахується від часу now, тож не залежить від частоти кадрів. Яскравістю керує
// strip.setBrightness(ledBrightness) — повзунок у Settings → LED працює на всі ефекти.
static inline uint8_t _fxHash8(uint32_t x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; x *= 2654435761u; return (uint8_t)(x >> 24); }
extern int ledColorIndex;
// Колір ефекту idx у мить now — спільне для меню, інструмента «RGB LED» і екранів без власного кольору
uint32_t ledFxExtra(int idx, uint32_t now);
uint32_t ledFx(int idx, uint32_t now) {
#if CFG_USE_NEOPIXEL
  auto wave = [now](float ms) { return 0.55f + 0.45f * sinf(now / ms); };
  switch (idx) {
    case 0: return strip.gamma32(strip.ColorHSV((uint16_t)(now * 18), 255, (uint8_t)(100 + 80 * fabsf(sinf(now / 1000.0f)))));
    case 1: { float s = wave(1200); return strip.Color(0, (uint8_t)(20 + s * 80), (uint8_t)(50 + s * 140)); }
    case 2: { float a = wave(500), b = 0.55f + 0.45f * sinf(now / 270.0f + 1.1f); return strip.Color((uint8_t)(130 + a * 90 + b * 25), (uint8_t)(15 + b * 45), 0); }
    case 3: { float s = wave(1800); return strip.gamma32(strip.ColorHSV((uint16_t)(38000 + s * 10000), 255, (uint8_t)(50 + s * 150))); }
    case 4: return strip.Color(0, 0, (uint8_t)(50 + 100 * fabsf(sinf(now / 700.0f))));
  }
  if (idx >= 12) return ledFxExtra(idx, now);
  int br = 40 + (int)(wave(1500) * 140);
  return strip.Color(ledColorR[idx] * br / 255, ledColorG[idx] * br / 255, ledColorB[idx] * br / 255);
#else
  return 0;
#endif
}
uint32_t ledFxExtra(int idx, uint32_t now) {
#if CFG_USE_NEOPIXEL
  switch (idx) {
    case 12: {   // PLASMA — три хвилі, що перетікають кольором
      float a = sinf(now / 900.0f), b = sinf(now / 1400.0f + 2.0f), c = sinf(now / 2300.0f + 4.0f);
      uint16_t h = (uint16_t)((a + b + c + 3.0f) * 7800.0f);
      return strip.gamma32(strip.ColorHSV(h, 255, (uint8_t)(150 + 100 * sinf(now / 450.0f))));
    }
    case 13: {   // POLICE — подвійний червоний і подвійний синій спалах
      uint8_t p = (now / 70) % 16;
      if (p == 0 || p == 2) return strip.Color(255, 0, 0);
      if (p == 8 || p == 10) return strip.Color(0, 0, 255);
      return 0;
    }
    case 14: {   // STORM — темна хмара і блискавки
      uint32_t slot = now / 55; uint8_t h = _fxHash8(slot / 9);
      bool bolt = h < 40 && (slot % 9) < 3 + (h & 3) && ((slot % 9) & 1) == 0;
      if (bolt) return strip.Color(235, 235, 255);
      float t = 0.5f + 0.5f * sinf(now / 700.0f);
      return strip.gamma32(strip.Color(10 + t * 20, 0, 40 + t * 70));
    }
    case 15: {   // CANDLE — тепле живе мерехтіння
      uint8_t n = _fxHash8(now / 70);
      float f = 0.55f + 0.25f * sinf(now / 330.0f) + n / 900.0f;
      return strip.gamma32(strip.Color((uint8_t)constrain(255 * f, 0, 255), (uint8_t)constrain(95 * f, 0, 255), (uint8_t)(8 * f)));
    }
    case 16: {   // DISCO — різкі зміни кольору в ритм
      uint32_t beat = now / 130;
      uint16_t h = (uint16_t)(_fxHash8(beat) * 257);
      float k = 1.0f - ((now % 130) / 130.0f) * 0.7f;
      return strip.gamma32(strip.ColorHSV(h, 255, (uint8_t)(255 * k)));
    }
    case 17: {   // HEART — серцебиття: два удари і пауза
      uint32_t tp = now % 1100; float v = 0;
      if (tp < 140) v = sinf(tp / 140.0f * 3.1416f);
      else if (tp > 220 && tp < 400) v = 0.7f * sinf((tp - 220) / 180.0f * 3.1416f);
      return strip.gamma32(strip.Color((uint8_t)(255 * v), (uint8_t)(10 * v), (uint8_t)(25 * v)));
    }
    case 18: {   // SUNSET — повільний перехід червоний → помаранчевий → рожевий → фіолетовий
      float t = 0.5f + 0.5f * sinf(now / 2600.0f);
      uint16_t h = (uint16_t)(t < 0.5f ? t * 2 * 4500 : 4500 + (t - 0.5f) * 2 * 50000);
      if (t > 0.5f) h = (uint16_t)(60000 + (t - 0.5f) * 2 * 5000);
      return strip.gamma32(strip.ColorHSV(h, 235, (uint8_t)(120 + 120 * t)));
    }
    case 19: {   // MATRIX — зелений дощ з яскравими краплями
      uint8_t n = _fxHash8(now / 60);
      if (n > 225) return strip.Color(190, 255, 190);
      float t = 0.4f + 0.3f * sinf(now / 260.0f);
      return strip.gamma32(strip.Color(0, (uint8_t)(255 * t), (uint8_t)(30 * t)));
    }
    case 20: {   // ICE — холодне мерехтіння
      uint8_t n = _fxHash8(now / 90);
      float t = 0.45f + 0.35f * sinf(now / 600.0f);
      uint8_t w = n > 215 ? 200 : 0;
      return strip.gamma32(strip.Color(w, (uint8_t)(120 * t) + w / 2, (uint8_t)(255 * t) + w / 4));
    }
    case 21: {   // STROBE — швидкий стробоскоп із кольором, що крутиться
      if ((now / 40) & 1) return 0;
      return strip.gamma32(strip.ColorHSV((uint16_t)(now * 20), 200, 255));
    }
  }
#endif
  return 0;
}
int ledColorIndex = 1; // 0=RAINBOW, 1=OCEAN за замовч.
int settingsPage = 0; // 0=сторінка1, 1=сторінка2(LED COLOR)
int webLedMode = -1;
uint32_t webLedColor = 0x000000;
String webEffectStr = "";
uint8_t d2EffectGlobal = 0;  // ефект D2 що продовжується після виходу з TOOL_LED
// 0=OFF 1=ON 2=BREATHE 3=BLINK 4=PULSE 5=SOS 6=HEART 7=FADE

const MenuItem otherMenu[] = {
 {"INFORMATION", MODE_INFORMATION},
 {"TOOLS", MODE_TOOLS},
 {"CALCULATOR", MODE_CALCULATOR},
 {"STOPWATCH", MODE_STOPWATCH},
 {"TIMER", MODE_TIMER},
 {"BATTERY", MODE_BATTERY_INFO},
 {"FILES", MODE_FILES},
 {"CONNECT", MODE_CONNECT},
 {"FLASHLIGHT", MODE_FLASHLIGHT},
};
const int otherSize = 9;

int mainMenuIndex = 0;
int gamesMenuIndex = 0;
int settingsMenuIndex = 0;
int otherMenuIndex = 0;
int gamesPage = 0;

float mainMenuPos = 0.0;
float gamesMenuPos = 0.0;
float settingsMenuPos = 0.0;
float otherMenuPos = 0.0;

unsigned long lastMenuPress = 0;
unsigned long exitLockUntil = 0;   // блокування кнопок після виходу з гри/меню
const unsigned long MENU_DEBOUNCE = 220;

int displayBrightness = 255; // max by default
bool vibrationEnabled = true;
bool ledEnabled = true;
bool builtinLedEnabled = false; // D2 вимкнений за замовчуванням
bool irD2Locked = false;
uint8_t buzVol = 3; // гучність пищалки 0=вимк, 1-5 (глобальна)
bool invertColors = false;   // інверсія кольорів дисплею
uint8_t ssTimeoutSec = 15;   // таймаут сну в секундах (0=вимкнено)

float batteryCalibration = 1.067f; // Коефіцієнт калібровки (4.0/3.75 = 1.067 за реальним відхиленням АЦП)
bool inCalibrationMenu = false;


// Єдиний список ігрових екранів: нову гру дописуйте тут і в navParent()
bool modeIsGame() {
 switch (currentMode) { case MODE_SNAKE: case MODE_PONG: case MODE_SPACE: case MODE_ARKANOID: case MODE_HOPPER: case MODE_FLAPPY: case MODE_ARDUBOY: case MODE_TANKS: case MODE_BLOCKS: case MODE_2048: case MODE_BUNKER: case MODE_NOVA: case MODE_MARBLE: return true; default: return false; }
}
bool isGameMode() {
 return modeIsGame();
}

// Антидребезг без затримок: стан вважається стабільним, якщо пін не змінювався 6 мс.
// Раніше тут був delay(20) на кожну перевірку — інтерфейс підвисав при натисканні.
bool btn(uint8_t pin) {
 bool raw = keyRawDown(pin);   // фізична кнопка або веб-пульт
 if (raw && keyIsConsumed(pin)) return false;   // кнопка, якою відкрили екран, не спрацює вдруге
 if (isGameMode()) return raw;          // в іграх — миттєва реакція
 static const uint8_t pins[6] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
 static bool bRaw[6], bStable[6];
 static uint32_t bT[6];
 int i = 0; while (i < 6 && pins[i] != pin) i++;
 if (i == 6) return raw;
 uint32_t now = millis();
 if (raw != bRaw[i]) { bRaw[i] = raw; bT[i] = now; }
 if (now - bT[i] >= 6) bStable[i] = raw;
 // A і B — одне спрацювання на одне натискання: утримання більше не відкриває пункти один за одним
 static bool fired[6];
 if (!bStable[i]) { fired[i] = false; return false; }
 if (pin == BTN_A || pin == BTN_B) {
  if (fired[i]) return false;
  fired[i] = true; keyConsume(pin);
 }
 return true;
}

uint32_t ledOwnT = 0;                    // додаток сам керує світлодіодом: настрій екрана поки не втручається
void setLed(uint8_t r, uint8_t g, uint8_t b) {
 ledOwnT = r | g | b ? uiStamp() : 0;
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) {
  static bool _ledWasOff = false;
  if (!_ledWasOff) { strip.setBrightness(0); strip.setPixelColor(0,0); strip.show(); _ledWasOff = true; }
  return;
 }
 static bool _ledWasOff2 = false; _ledWasOff2 = false;
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.Color(r, g, b));
 strip.show();
#endif
}

void resetLed() {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) { strip.setBrightness(0); strip.setPixelColor(0,0); strip.show(); return; }
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.Color(0, 20, 0));
 strip.show();
#endif
}

void ledEffectCyan() {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) return;
 unsigned long now = millis();
 uint8_t br = (uint8_t)(120 + 80 * sinf(now / 1200.0f));
 float t = 0.5f + 0.5f * sinf(now / 1800.0f);
 uint8_t r = 0, g = (uint8_t)(120 + t*60), b = (uint8_t)(180 + t*55);
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.gamma32(strip.Color(
   (uint8_t)(r*br/255), (uint8_t)(g*br/255), (uint8_t)(b*br/255))));
 strip.show();
#endif
}

void ledEffectRainbow() {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) return;
 unsigned long now = millis();
 uint16_t hue = (uint16_t)((now * 8) & 0xFFFF);
 uint8_t br = (uint8_t)(160 + 60 * sinf(now / 1000.0f));
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, 220, br)));
 strip.show();
#endif
}

void ledEffectPulse(uint16_t hue) {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) return;
 unsigned long now = millis();
 uint8_t br = (uint8_t)(40 + 160 * (0.5f + 0.5f * sinf(now / 900.0f)));
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, 255, br)));
 strip.show();
#endif
}

void ledEffectStrobe(uint32_t color) {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) return;
 unsigned long now = millis();
 uint8_t br = (uint8_t)(60 + 160 * (0.5f + 0.5f * sinf(now / 700.0f)));
 uint8_t r = (color>>16)&0xFF, g = (color>>8)&0xFF, b = color&0xFF;
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.gamma32(strip.Color(
   (uint8_t)(r*br/255), (uint8_t)(g*br/255), (uint8_t)(b*br/255))));
 strip.show();
#endif
}

void ledEffectFire() {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) return;
 unsigned long now = millis();
 float s1 = 0.5f + 0.5f * sinf(now / 500.0f);
 float s2 = 0.5f + 0.5f * sinf(now / 270.0f + 1.1f);
 uint8_t r = (uint8_t)(140 + s1*90 + s2*25), g = (uint8_t)(20 + s2*55), b = 0;
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.gamma32(strip.Color(r, g, b)));
 strip.show();
#endif
}

void ledEffectTwinkle() {
#if CFG_USE_NEOPIXEL
 if (!ledEnabled) return;
 unsigned long now = millis();
 uint16_t hue = (uint16_t)((now * 12) & 0xFFFF);
 uint8_t br = (uint8_t)(100 + 120 * (0.5f + 0.5f * sinf(now / 800.0f)));
 strip.setBrightness(ledBrightness);
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, 200, br)));
 strip.show();
#endif
}

void ledEffectLava() {
#if CFG_USE_NEOPIXEL
  if (!ledEnabled) return;
  unsigned long now = millis();
  float s1 = 0.5f + 0.5f * sinf(now / 800.0f);
  float s2 = 0.5f + 0.5f * sinf(now / 430.0f + 1.3f);
  uint8_t r = (uint8_t)(80 + s1*120 + s2*55), g = (uint8_t)(s2*30), b = 0;
  strip.setBrightness(ledBrightness);
  strip.setPixelColor(0, strip.gamma32(strip.Color(r, g, b)));
  strip.show();
#endif
}

void ledEffectAurora() {
#if CFG_USE_NEOPIXEL
  if (!ledEnabled) return;
  unsigned long now = millis();
  float s1 = 0.5f + 0.5f * sinf(now / 1100.0f);
  float s2 = 0.5f + 0.5f * sinf(now / 530.0f + 2.1f);
  uint8_t r = (uint8_t)(s2*15), g = (uint8_t)(30 + s1*110 + s2*55), b = (uint8_t)(70 + s1*130);
  strip.setBrightness(ledBrightness);
  strip.setPixelColor(0, strip.gamma32(strip.Color(r, g, b)));
  strip.show();
#endif
}

void ledEffectComet() {
#if CFG_USE_NEOPIXEL
  if (!ledEnabled) return;
  unsigned long now = millis();
  uint16_t hue = (uint16_t)((now * 10) & 0xFFFF);
  uint8_t br = (uint8_t)(90 + 140 * (0.5f + 0.5f * sinf(now / 600.0f)));
  strip.setBrightness(ledBrightness);
  strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, 255, br)));
  strip.show();
#endif
}

// ── Smooth LED event flash — квадратичне згасання ─────────────────────────────
static uint8_t  _flashPeakR=0, _flashPeakG=0, _flashPeakB=0;
static uint32_t _flashStart=0;
uint32_t _flashDur=0;

void ledFlash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms) {
#if CFG_USE_NEOPIXEL
    if (!ledEnabled || (!vs.gameLed && isGameMode())) return;
    _flashPeakR=r; _flashPeakG=g; _flashPeakB=b;
    _flashStart=millis(); _flashDur=ms;
    strip.setBrightness(ledBrightness);
    strip.setPixelColor(0, strip.gamma32(strip.Color(r,g,b)));
    strip.show();
#endif
}

// Викликати кожен кадр — плавно гасить LED після спалаху
bool ledFlashUpdate() {
#if CFG_USE_NEOPIXEL
    if (_flashDur == 0) return false;
    if (!ledEnabled) { _flashDur = 0; return false; }
    uint32_t elapsed = millis() - _flashStart;
    if (elapsed >= _flashDur) {
        _flashDur = 0;
        strip.setPixelColor(0, 0);
        strip.show();
        return false;
    }
    float t = 1.0f - (float)elapsed / (float)_flashDur;
    t = t * t;
    strip.setBrightness(ledBrightness);
    strip.setPixelColor(0, strip.gamma32(strip.Color(
        (uint8_t)(_flashPeakR*t),
        (uint8_t)(_flashPeakG*t),
        (uint8_t)(_flashPeakB*t))));
    strip.show();
    return true;
#else
    return false;
#endif
}

// ── vibro() / vibroMenu() / vibroGame() ─────────────────────────────────────
// Якщо CFG_USE_VIBRO=1 → фізичний мотор (TODO: PWM)
// Якщо CFG_USE_VIBRO=0 але CFG_USE_BUZZER=1 → імітація буззером (низький buzz)
// Тривалість ms визначає «силу»: <20=легкий клік, 20-60=середній, >60=сильний

// Піни буззера — визначаємо тут щоб _vibroBuzz міг їх використовувати
#define MENU_BUZ_CH  2
uint8_t buzPin = BUZZER_PIN_DEFAULT; // глобальна змінна, зберігається в EEPROM
#define MENU_BUZ_PIN buzPin   // всі старі виклики автоматично беруть buzPin
static bool _buzInited = false; // захист від ledcWrite до ledcSetup

static void _vibroBuzz(uint16_t ms) {
  // без мотора — короткий «тактильний» звук; сила за тривалістю
  uint16_t freq = (ms < 20) ? 1000 : (ms < 60) ? 800 : 600;
  uint16_t dur  = (ms < 20) ? ms : (ms < 60) ? (uint16_t)(ms*3/4) : (uint16_t)(ms/2);
  audioTone(freq, dur);
}

#if CFG_USE_VIBRO
void vibro(uint16_t ms) {
  if (!vibrationEnabled) return;
  /* TODO: PWM motor on vibro pin */
  (void)ms;
}
#else
// Без мотора — імітуємо буззером
void vibro(uint16_t ms) {
  if (!vibrationEnabled) return;
  _vibroBuzz(ms);
}
#endif

// Вібро меню — тільки якщо CFG_VIBRO_MENU=1
void vibroMenu(uint16_t ms) {
#if CFG_VIBRO_MENU
  vibro(ms);
#else
  (void)ms;
#endif
}
// Вібро ігор — тільки якщо CFG_VIBRO_GAMES=1
void vibroGame(uint16_t ms) {
#if CFG_VIBRO_GAMES
  vibro(ms);
#else
  (void)ms;
#endif
}


void applyMenuLed();
void applyWebEffect();

static float _batV = 0.0f;
static unsigned long _batT = 0;
void batteryInvalidate() { _batV = 0; _batT = 0; }   // після калібрування — переміряти одразу
#if HAS_INA226
float readBattery() { powerLoop(); return powerInfo().volts; }   // Ultra: точно, з вимірювача INA226
#else
float readBattery() {
 // ESP32 ADC на GPIO35 (BAT_ADC) читає напругу через дільник R1=R2=100kΩ.
 // Vpin = Vbat / 2  →  Vbat = Vpin * 2 * batteryCalibration
 // batteryCalibration=1.0 — ідеал; підстроюй через BAT.CALIB у Settings.
 // Оновлення кожні 5 с, з ковзним середнім (alpha=0.2) для стабільності.
 static float _smooth = -1.0f;
 if (_batV < 1.0f || millis() - _batT > 5000) {
  analogRead(BAT_ADC); // warm-up
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) {
   sum += analogRead(BAT_ADC);
  }
  float raw  = sum / 16.0f;
  float vPin = (raw / 4095.0f) * 3.3f;
  float meas = vPin * 2.0f * batteryCalibration;
  // Санітарна перевірка — ESP32 АЦП іноді дає сміття
  if (meas < 2.5f || meas > 5.5f) meas = (_smooth > 0 ? _smooth : 3.7f);
  // Ковзне середнє
  if (_smooth < 1.0f) _smooth = meas; // перший запуск
  else _smooth = _smooth * 0.8f + meas * 0.2f;
  _batV = _smooth;
  _batT = millis();
 }
 return _batV;
}
#endif

// Зміни накопичуються і йдуть у флеш одним записом (див. settings.cpp) — повзунки не смикають екран
static bool _eeDirty = false; static uint32_t _eeDirtyT = 0;
static void saveSettingsNow();
void saveSettings() { _eeDirty = true; _eeDirtyT = millis(); }
void eepromSettingsForget() { _eeDirty = false; }
void eepromSettingsLoop(bool now) { if (_eeDirty && (now || millis() - _eeDirtyT > 900)) { _eeDirty = false; saveSettingsNow(); } }
static void saveSettingsNow() {
 int dispPct = map(displayBrightness, 50, 255, 1, 100);
 EEPROM.write(0, (uint8_t)constrain(dispPct, 1, 100));
 EEPROM.write(1, vibrationEnabled ? 1 : 0);
 EEPROM.write(2, ledEnabled ? 1 : 0);
 int calibInt = (int)(batteryCalibration * 1000);
 EEPROM.write(3, (calibInt >> 8) & 0xFF);
 EEPROM.write(4, calibInt & 0xFF);
 EEPROM.write(5, (uint8_t)ledColorIndex);
 EEPROM.write(6, builtinLedEnabled ? 1 : 0);
 int ledPct = map(ledBrightness, 5, 255, 1, 100);
 EEPROM.write(7, (uint8_t)constrain(ledPct, 1, 100));
 EEPROM.write(8, wsPin);
 EEPROM.write(9, builtinPin);
 EEPROM.write(10, extraPin);
 EEPROM.write(11, servoGpio);
 EEPROM.write(12, irPin);
 EEPROM.write(13, EEPROM_MAGIC_BYTE);
 EEPROM.write(14, buzVol);
 EEPROM.write(15, irRxPin);
 EEPROM.write(16, invertColors ? 1 : 0);
 EEPROM.write(17, ssTimeoutSec);
 EEPROM.write(18, buzPin);
 EEPROM.commit();
}

void loadSettings() {
 // ── Перевіряємо magic byte ПЕРШИМ — якщо не збігається, скидаємо все ──────
 uint8_t magic = EEPROM.read(13);
 if (magic != EEPROM_MAGIC_BYTE) {
  // Перша прошивка або зміна MAGIC_BYTE → reset всього EEPROM
  for (int i = 0; i < 20; i++) EEPROM.write(i, 0xFF);
  EEPROM.write(13, EEPROM_MAGIC_BYTE);
  EEPROM.commit();
  // Виставляємо безпечні defaults і виходимо
  displayBrightness  = 255;
  vibrationEnabled   = true;
  ledEnabled         = true;
  batteryCalibration = 1.067f;
  ledColorIndex      = 1;
  builtinLedEnabled  = false;
  d2EffectGlobal     = 0;
  ledBrightness      = 128;
  wsPin              = PIN_WS2812_DEFAULT;
  builtinPin         = PIN_BUILTIN_DEFAULT;
  irPin              = IR_PIN_DEFAULT;
  irRxPin            = IR_RX_PIN;
  buzVol             = 3;
  buzPin             = BUZZER_PIN_DEFAULT;
  extraPin           = PIN_EXTRA_DEFAULT;
  servoGpio          = PIN_SERVO_DEFAULT;
  ssTimeoutSec       = 15;
  invertColors       = false;
  return;
 }

 // ── Magic OK — читаємо збережені налаштування ────────────────────────────
 uint8_t dispPct = EEPROM.read(0);
 if(dispPct == 0xFF || dispPct == 0) {
  displayBrightness = 255;
 } else if(dispPct > 100) {
  displayBrightness = (int)dispPct;
  if(displayBrightness < 50) displayBrightness = 50;
 } else {
  displayBrightness = map(dispPct, 1, 100, 50, 255);
 }

 int vibrationByte = EEPROM.read(1);
 vibrationEnabled = (vibrationByte == 0xFF) ? true : (vibrationByte == 1);

 int ledByte = EEPROM.read(2);
 ledEnabled = (ledByte == 0xFF) ? true : (ledByte == 1);

 // ── Калібровка батареї з EEPROM (байти 3+4) ─────────────────────────────
 // Формат: int16 = calib * 1000, діапазон 800..1300 (0.800..1.300)
 uint8_t calHi = EEPROM.read(3);
 uint8_t calLo = EEPROM.read(4);
 if(calHi == 0xFF && calLo == 0xFF) {
  batteryCalibration = 1.067f; // ще не було калібровки
 } else {
  int calibInt = ((int)calHi << 8) | (int)calLo;
  float c = calibInt / 1000.0f;
  // Санітарна перевірка: допустимий діапазон 0.80..1.30
  if(c >= 0.80f && c <= 1.30f) batteryCalibration = c;
  else batteryCalibration = 1.067f; // занадто дивне значення — reset
 }

 int ledColByte = EEPROM.read(5);
 ledColorIndex = (ledColByte < ledColorCount) ? ledColByte : 1;

 int blByte = EEPROM.read(6);
 // 0xFF = незаписаний EEPROM → вимкнено. 1 = увімкнено. 0 = вимкнено.
 builtinLedEnabled = (blByte == 1);
 // D2 ефект відновлюємо тільки якщо явно збережено true
 if (builtinLedEnabled) d2EffectGlobal = 1; else d2EffectGlobal = 0;

 int brightByte = EEPROM.read(7);
 if(brightByte == 0xFF || brightByte == 0) {
  ledBrightness = 128;
 } else if(brightByte > 100) {
  ledBrightness = (uint8_t)brightByte;
 } else {
  ledBrightness = (uint8_t)map(brightByte, 1, 100, 5, 255);
 }

 int wsPinByte = EEPROM.read(8);
 wsPin = (wsPinByte == 0xFF || wsPinByte == 0 || wsPinByte > 48) ? PIN_WS2812_DEFAULT : wsPinByte;

 { uint8_t bp = EEPROM.read(9);
#if defined(BOARD_ULTRA)
   builtinPin = PIN_BUILTIN_DEFAULT; (void)bp; }
#else
   builtinPin = (bp == 2 || bp == 5 || bp == 15 || bp == 0) ? bp : PIN_BUILTIN_DEFAULT; }
#endif
 { uint8_t ep = EEPROM.read(10);
#if defined(BOARD_ULTRA)
   extraPin = (ep == PIN_EXP1 || ep == PIN_EXP2 || ep == PIN_EXP3 || ep == PIN_EXP4) ? ep : PIN_EXTRA_DEFAULT; }   // лише вільні піни роз'єму
#else
   extraPin = (ep >= 1 && ep <= 48) ? ep : PIN_EXTRA_DEFAULT; }
#endif
 servoGpio = PIN_SERVO_DEFAULT;
#if defined(BOARD_ULTRA)
 for (uint8_t p : {PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5}) if (EEPROM.read(11) == p) servoGpio = p;      // лише вільні піни роз'єму (раніше тут лежала двійка — мова)
#else
 for (uint8_t p : {2, 5, 15, 18, 19, 23, PIN_NRF_CE, PIN_NRF_CSN}) if (EEPROM.read(11) == p) servoGpio = p;
#endif

 { uint8_t irPinByte = EEPROM.read(12);
   if (HAS_PROMICRO) irPin = IR_PIN_DEFAULT;                  // Ultra: ІЧ припаяно назавжди
   else if (irPinByte == 2 || irPinByte == 5 || irPinByte == 33 || irPinByte == IR_PIN_DEFAULT) irPin = irPinByte;
   else irPin = IR_PIN_DEFAULT; }

 { uint8_t rxb = EEPROM.read(15);
   irRxPin = HAS_PROMICRO ? IR_RX_PIN : (rxb == 5 || rxb == 15 || rxb == 34 || rxb == 36) ? rxb : IR_RX_PIN; }

 { uint8_t bv = EEPROM.read(14);
   buzVol = (bv <= 5) ? bv : 3; }

 { uint8_t inv = EEPROM.read(16);
   invertColors = (inv == 1); }

 { uint8_t sto = EEPROM.read(17);
   ssTimeoutSec = (sto == 0xFF) ? 15 : sto; }

 { uint8_t bp = EEPROM.read(18);
   #if defined(BOARD_ULTRA)
   buzPin = (bp == PIN_EXP1 || bp == PIN_EXP3 || bp == PIN_EXP4 || bp == PIN_EXP5) ? bp : BUZZER_PIN_DEFAULT; }
#else
   buzPin = (bp == 0 || bp == 5 || bp == 4 || bp == 15 || bp == 18 || bp == 19 || bp == BUZZER_PIN_DEFAULT) ? bp : BUZZER_PIN_DEFAULT; }
#endif
}

int getBatteryPercent() {
#if HAS_INA226
 if (powerInfo().percent >= 0) return powerInfo().percent;
#endif
 float v = readBattery();
 int percent;
 if (v >= 4.20f) percent = 100;
 else if (v >= 4.00f) percent = 80 + (int)((v - 4.00f) / 0.20f * 20);
 else if (v >= 3.80f) percent = 60 + (int)((v - 3.80f) / 0.20f * 20);
 else if (v >= 3.60f) percent = 30 + (int)((v - 3.60f) / 0.20f * 30);
 else if (v >= 3.40f) percent = 10 + (int)((v - 3.40f) / 0.20f * 20);
 else percent = 0; // нижче 3.4V = розряджена
 return constrain(percent, 0, 100);
}

void drawBattery() {
 // єдиний рядок стану для всіх екранів (старих теж): BT, Wi-Fi, відсоток, батарея
 u8g2.setDrawColor(0); u8g2.drawBox(84, 0, 44, 10); u8g2.setDrawColor(1);
 uiStatus(127);
}

static const unsigned char image_Layer_25_bits[] PROGMEM = {0xe0,0x00,0xf0,0x07,0xff,0x00,0xf0,0x07,0xe0,0x00};

void drawBatteryBottom() {
 int percent = getBatteryPercent();
 
 int batteryX = 100;
 int batteryY = 57;
 int batteryW = 15;
 int batteryH = 6;
 int fillW = (percent * (batteryW - 2)) / 100;
 
 u8g2.setDrawColor(1);
 u8g2.drawFrame(batteryX, batteryY, batteryW, batteryH);
 if (fillW > 0) {
  u8g2.drawBox(batteryX + 1, batteryY + 1, fillW, batteryH - 2);
 }
}

// ── Стрілки навігації сторінок — справа, красиво ────────────────────────────
// canUp/canDown = чи є куди листати. Малює трикутники збоку праворуч.
void drawPageArrows(bool canUp, bool canDown) {
 if (!canUp && !canDown) return;
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.setDrawColor(1);
 const int ax = 123; // X правого краю стрілки
 if (canUp && canDown) {
  // Обидві: вгору у верхній зоні, вниз у нижній
  // Стрілка вгору
  u8g2.drawPixel(ax+1, 13);
  u8g2.drawPixel(ax, 14); u8g2.drawPixel(ax+1, 14); u8g2.drawPixel(ax+2, 14);
  u8g2.drawPixel(ax-1,15); u8g2.drawPixel(ax,15); u8g2.drawPixel(ax+1,15); u8g2.drawPixel(ax+2,15); u8g2.drawPixel(ax+3,15);
  // Стрілка вниз
  u8g2.drawPixel(ax-1,49); u8g2.drawPixel(ax,49); u8g2.drawPixel(ax+1,49); u8g2.drawPixel(ax+2,49); u8g2.drawPixel(ax+3,49);
  u8g2.drawPixel(ax,50); u8g2.drawPixel(ax+1,50); u8g2.drawPixel(ax+2,50);
  u8g2.drawPixel(ax+1,51);
 } else if (canUp) {
  // Тільки вгору — центрована
  u8g2.drawPixel(ax+1, 29);
  u8g2.drawPixel(ax, 30); u8g2.drawPixel(ax+1, 30); u8g2.drawPixel(ax+2, 30);
  u8g2.drawPixel(ax-1,31); u8g2.drawPixel(ax,31); u8g2.drawPixel(ax+1,31); u8g2.drawPixel(ax+2,31); u8g2.drawPixel(ax+3,31);
 } else {
  // Тільки вниз — центрована
  u8g2.drawPixel(ax-1,32); u8g2.drawPixel(ax,32); u8g2.drawPixel(ax+1,32); u8g2.drawPixel(ax+2,32); u8g2.drawPixel(ax+3,32);
  u8g2.drawPixel(ax,33); u8g2.drawPixel(ax+1,33); u8g2.drawPixel(ax+2,33);
  u8g2.drawPixel(ax+1,34);
 }
}

// A+B у грі — вийти в меню. Далі кнопки «з'їдаються», доки їх не відпустять: чекати в циклі не треба
bool checkExit() {
 if (millis() < exitLockUntil || !keyRawDown(BTN_A) || !keyRawDown(BTN_B) || keyIsConsumed(BTN_A)) return false;
 if (ledEnabled) ledFlash(220, 80, 0, 180);
 keyConsumeAll(); currentMode = MODE_MENU; exitLockUntil = millis() + 300;
 return true;
}

// ══════════════════════════════════════════════════════════════════════════════

// Ліхтарик — src/apps/flashlight_app.cpp
void appFlashlightRun();
static void ssResetActivity(); // forward decl — визначена нижче в screensaver секції
static void ssForceWake();     // forward decl — примусово будить скрінсейвер
bool irPlayFile(const char* path);

void webBegin();   // src/system/web.cpp — нове веб-меню і API
void initWebServer() {
 webBegin();
}

static void irCarrier(uint32_t freq_hz) {
 if (freq_hz == 0) return;
 ledc_timer_config_t t = {};
 t.speed_mode = LEDC_LOW_SPEED_MODE;
 t.timer_num = LEDC_TIMER_0;
 t.duty_resolution = LEDC_TIMER_10_BIT;
 t.freq_hz = freq_hz;
 t.clk_cfg = LEDC_AUTO_CLK;
 ledc_timer_config(&t);
}


static inline void irD2Mark() {
 if (builtinPin < 40 && !irD2Locked)
 digitalWrite(builtinPin, HIGH);
}
static inline void irD2Space() {
 if (builtinPin < 40 && !irD2Locked)
 digitalWrite(builtinPin, LOW);
}

void irMark(uint32_t us) {
 ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 341);
 ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
 irD2Mark(); // D2 ON — точна копія IR mark
 if (us == 0) return;
 if (us <= 100000UL) {
 delayMicroseconds(us);
 } else {
 uint32_t sent = 0;
 while (sent < us) {
 uint32_t u = (us - sent > 50000UL) ? 50000UL : (us - sent);
 delayMicroseconds(u);
 sent += u;
 esp_task_wdt_reset();
 }
 }
}

void irSpace(uint32_t us) {
 ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
 ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
 irD2Space(); // D2 OFF — точна копія IR space
 if (us == 0) return;
 if (us <= 100000UL) {
 delayMicroseconds(us);
 } else {
 uint32_t sent = 0;
 while (sent < us) {
 uint32_t u = (us - sent > 50000UL) ? 50000UL : (us - sent);
 delayMicroseconds(u);
 sent += u;
 esp_task_wdt_reset();
 }
 }
}

// ── Нові ІЧ-екрани (system/ir.cpp) передають через те саме залізо, що й ТВ-вимикач ─────────────
// Несуча 36/38/40 кГц — апаратний LEDC (стабільна навіть під Wi-Fi, Bluetooth і звуком), а
// светодіод D2 повторює кожен імпульс (irMark/irSpace). Раніше ір.cpp модулював програмно —
// це ламалося, коли паралельно працювали Wi-Fi/BLE/звук, і пульт «не реагував».
void irTxBegin(uint32_t hz) {
 if (builtinPin < 40 && !irD2Locked && builtinPin != irPin) { ledcDetachPin(builtinPin); pinMode(builtinPin, OUTPUT); digitalWrite(builtinPin, LOW); }
 irCarrier(hz ? hz : 38000);
 ledc_channel_config_t ch = {};
 ch.speed_mode = LEDC_LOW_SPEED_MODE; ch.channel = LEDC_CHANNEL_0; ch.timer_sel = LEDC_TIMER_0;
 ch.gpio_num = irPin; ch.duty = 0; ch.hpoint = 0;
 ledc_channel_config(&ch);
}
void irTxEnd() {
 ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
 ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
 if (builtinPin < 40 && !irD2Locked && builtinPin != irPin) digitalWrite(builtinPin, LOW);   // далі ефект D2 продовжить applyBuiltinLed()
}
// Короткий спалах D2 (приймач: «щось ухопив»)
void irMirrorD2(bool on) {
 if (builtinPin >= 40 || irD2Locked || builtinPin == irPin) return;
 if (toolMode == TOOL_LED) return;
 ledcDetachPin(builtinPin); pinMode(builtinPin, OUTPUT); digitalWrite(builtinPin, on ? HIGH : LOW);
}

// Інструменти для заліза — src/apps/hw_tools.cpp
// ── Стан модулів для діагностики в Serial (заповнює setup()) ──
static bool  diagOledOk  = false;  // OLED дисплей
static bool  diagLfsOk   = false;  // LittleFS файлова система
static bool  diagIrOk    = false;  // IR LEDC канал
static bool  diagNeoOk   = false;  // WS2812 NeoPixel

// ═══════════════════════════════════════════════════════════════════════════
// SCREENSAVER — DVD bounce + плавне затемнення
// Таймаут задається через SS_TIMEOUT_MENU_CFG вгорі файлу
#define SS_DIM_START     3000UL  // ms затемнення перед скрінсейвером
#define SS_MIN_BRIGHT    4       // мінімальна яскравість дисплею
// ═══════════════════════════════════════════════════════════════════════════

unsigned long ssLastActivity = 0; // час останнього натискання
static bool ssActive = false;            // скрінсейвер активний
static bool ssWakeDebounce = false;      // блокування після пробудження

// Позиція і напрямок «GameOS» логотипу
static float ssBallX = 20.0f, ssBallY = 20.0f;
static float ssBallDX = 1.1f, ssBallDY = 0.7f;
static unsigned long ssLastFrame = 0;

// Скидаємо таймер активності при будь-якому натисканні
static void ssResetActivity() {
  ssLastActivity = millis();
}

static void ssWake();
// Примусово будить скрінсейвер — відновлює яскравість і скидає стан
static void ssForceWake() {
  ssLastActivity = millis();
  if (ssActive) ssWake();
}
void sysWake() { ssForceWake(); }   // веб-пульт і повідомлення будять екран

// Перевіряємо чи будь-яка кнопка натиснута
static bool ssAnyButton() {   // фізичні кнопки, веб-пульт, Bluetooth- і USB-клавіатура
  static const uint8_t K[] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
  for (uint8_t k : K) if (keyRawDown(k)) return true;
  return false;
}

// Повертає таймаут: в іграх ЗАВЖДИ вимкнено, в меню/apps — SS_TIMEOUT_MENU_CFG
static unsigned long ssGetTimeout() {
#if HAS_PSRAM
#if HAS_ARDUBOY
  extern bool shopShowing(); if (shopShowing()) return 0xFFFFFFFFUL;      // показ картинок ігор іде сам
#endif
  extern bool toysPlaying(); if (toysPlaying()) return 0xFFFFFFFFUL;
#endif
  extern bool friendsBusy(); if (friendsBusy()) return 0xFFFFFFFFUL;       // їде файл від друга або до нього
  if (modeIsGame()) return 0xFFFFFFFFUL; // в іграх скрінсейвер ніколи не активується

  uint8_t sec = ssTimeoutSec;
  if (sec == 0) return 0xFFFFFFFFUL;
  // де читають або чекають на відповідь, заставка за 15 с лише заважає
  switch (currentMode) { case MODE_AI: case MODE_TERMINAL: case MODE_NOTES: case MODE_FILES: case MODE_FILES_VIEW: case MODE_INTERNET: case MODE_QR: case MODE_RECORDER: if (sec < 60) sec = 60; break; default: break; }
  return (unsigned long)sec * 1000UL;
}

// Проста заставка: логотип відбивається від країв, крізь екран летять зорі
static void ssLogo(float dt) {
  struct Star { float x, y, z; };
  static Star st[26]; static bool made = false;
  for (Star& p : st) {
    if (!made || p.z <= 0.06f) { p.x = random(-100, 101) / 100.0f; p.y = random(-100, 101) / 100.0f; p.z = made ? 1.0f : random(10, 101) / 100.0f; }
    float oz = p.z; p.z -= 0.22f * dt;
    int x = 64 + (int)(p.x * 14 / p.z), y = 32 + (int)(p.y * 9 / p.z);
    if (p.z < 0.06f || x < 0 || x > 127 || y < 0 || y > 63) { p.z = 0; continue; }
    if (oz < 0.3f) u8g2.drawLine(64 + (int)(p.x * 14 / (oz + 0.02f)), 32 + (int)(p.y * 9 / (oz + 0.02f)), x, y); else u8g2.drawPixel(x, y);
  }
  made = true;
  u8g2.setFont(u8g2_font_ncenB10_tf);
  const int TW = u8g2.getStrWidth("GameOS"), TH = 10;
  ssBallX += ssBallDX * 22 * dt; ssBallY += ssBallDY * 22 * dt;            // 22 пкс/с по діагоналі
  if (ssBallX < 0)        { ssBallX = 0;        ssBallDX =  fabsf(ssBallDX); }
  if (ssBallX > 128 - TW) { ssBallX = 128 - TW; ssBallDX = -fabsf(ssBallDX); }
  if (ssBallY < 2)        { ssBallY = 2;        ssBallDY =  fabsf(ssBallDY); }
  const float low = 62 - TH - saverLow; if (ssBallY > low) { ssBallY = low; ssBallDY = -fabsf(ssBallDY); }
  int x = (int)ssBallX, y = (int)ssBallY;
  u8g2.setDrawColor(0); u8g2.drawBox(x - 2, y - 1, TW + 4, TH + 3); u8g2.setDrawColor(1);
  u8g2.drawStr(x, y + TH, "GameOS");
}

// Анімація входу в заставку: поточний кадр стискається по вертикалі в лінію, лінія — в точку
static bool ssTvOff() {                                   // false — натиснули кнопку: екран одразу повертається
  if (vs.animSpeed == 3) return true;
  std::unique_ptr<uint8_t[]> hold(new (std::nothrow) uint8_t[1024]); if (!hold) return true; uint8_t* const src = hold.get();
  memcpy(src, u8g2.getBufferPtr(), 1024);
  uint32_t t0 = millis();
  for (;;) {
    float t = (millis() - t0) / 420.0f;
    if (t >= 1) break;
    esp_task_wdt_reset(); if (ssAnyButton()) return false;
    u8g2.clearBuffer();
    if (t < 0.55f) {
      float k = 1 - easeInOutQuad(t / 0.55f);            // 1 → 0: висота
      int h = max(1, (int)(64 * k));
      int y0 = 32 - h / 2;
      for (int y = 0; y < h; y++) {
        int sy = y * 64 / h;
        for (int x = 0; x < 128; x++)
          if (src[(sy >> 3) * 128 + x] >> (sy & 7) & 1) u8g2.drawPixel(x, y0 + y);
      }
      if (h <= 3) u8g2.drawHLine(0, 31, 128);
    } else {
      float k = 1 - easeInOutQuad((t - 0.55f) / 0.45f);  // лінія стискається в точку
      int w = (int)(128 * k);
      if (w > 2) u8g2.drawHLine(64 - w / 2, 31, w); else u8g2.drawDisc(64, 31, 1);
    }
    u8g2.sendBuffer();
    delay(5);
  }
  jankMark(nullptr);                                      // це анімація, а не затримка
  return true;
}

void sysScreenOffAnim() { u8g2.setContrast(displayBrightness); ssTvOff(); u8g2.clearBuffer(); u8g2.sendBuffer(); }

// Головна функція скрінсейвера — викликається на початку loop()
// Повертає true якщо скрінсейвер активний (треба пропустити решту loop)
static bool ssSwallow = false, ssAsked = false; static uint32_t ssSince = 0; static float ssLum = SS_MIN_BRIGHT;
bool ssOn() { return ssActive; }
void ssShow() { ssAsked = true; }
// Погасити зовсім: від акумулятора, коли заставку вже давно ніхто не бачить
static bool ssDark(uint32_t now) { static const uint8_t MIN[4] = {5, 1, 15, 0}; const uint8_t m = MIN[vs.ssDark & 3]; return m && powerInfo().state == PWR_BATTERY && now - ssSince > m * 60000UL; }
static void ssWake() {
  ssActive = false; saverEnd(); u8g2.setContrast(displayBrightness); u8g2.setInvert(invertColors);
#if CFG_USE_NEOPIXEL
  strip.setBrightness(ledBrightness);
#endif
}
static bool ssHandle() {
  unsigned long now = millis();
  if (ssSwallow) { if (ssAnyButton()) keyConsumeAll(); else ssSwallow = false; }
  unsigned long timeout = ssGetTimeout();
  if (ssAsked) { if (ssAnyButton()) return false; ssAsked = false; timeout = 1; ssLastActivity = now - 10; }      // «показати зараз»: щойно відпустять кнопку

  // timeout = 0xFFFFFFFF → заблоковано (гра активна, не пауза) → скидаємо і виходимо
  if (timeout == 0xFFFFFFFFUL && !(ssActive && ssSince && !modeIsGame() && ssLastActivity < ssSince)) {
    if (ssActive) ssWake();
    ssLastActivity = now;
    return false;
  }

  unsigned long idle = now - ssLastActivity;

  // Активуємо скрінсейвер
  if (!ssActive && idle >= timeout) {
    if (!audioWavPlaying()) buzOff(); // глушимо буззер при вході в режим очікування
    if (!ssTvOff()) { ssResetActivity(); u8g2.setContrast(displayBrightness); return false; }
    ssActive = true; ssSince = now ? now : 1; ssLum = SS_MIN_BRIGHT; ssLastFrame = millis();
    ssWakeDebounce = false;
    u8g2.setInvert(false); // вимикаємо інверсію на час сну
#if CFG_USE_NEOPIXEL
    strip.setBrightness(0); strip.setPixelColor(0,0); strip.show();
#endif
  }

  if (!ssActive) {
    // Плавне затемнення перед скрінсейвером
    if (idle + SS_DIM_START >= timeout) {
      float t = 1.0f - (float)(timeout - idle) / (float)SS_DIM_START;
      int dimBr = displayBrightness - (int)(t * (displayBrightness - SS_MIN_BRIGHT));
      u8g2.setContrast((uint8_t)max(SS_MIN_BRIGHT, dimBr));
    } else {
      u8g2.setContrast(displayBrightness);
    }
    return false;
  }

  // === Скрінсейвер активний ===
  // Пробудження будь-якою кнопкою; A, поки видно сповіщення, ще й відкриває його
  if (ssAnyButton()) {
    if (!ssWakeDebounce) {
      ssWakeDebounce = true; const bool a = keyRawDown(BTN_A); ssWake(); ssLastActivity = now;
      if (!(a && uiNotifyOpen())) uiRevealStart();  // екран «вмикається» з лінії посередині
      ssSwallow = true;   // кнопка, що розбудила екран, більше нічого не робить, але й нікого не чекає
      keyConsumeAll();
      return false;
    }
  } else {
    ssWakeDebounce = false;
  }

  // Кадр: зазвичай тьмяний і нечастий; сповіщення повертає яскравість і плавність, доки його видно
  const bool lit = uiLit(), dark = ssDark(now) || vs.ssStyle == SV_BLACK;
  animTo(ssLum, lit ? displayBrightness : SS_MIN_BRIGHT, lit ? 0.5f : 0.2f); u8g2.setContrast((uint8_t)max((float)SS_MIN_BRIGHT, ssLum));
  const float dt = min(0.12f, (now - ssLastFrame) / 1000.0f); ssLastFrame = now;
  u8g2.clearBuffer(); u8g2.setDrawColor(1);
  if (dark) saverEnd(); else if (!saverDraw(vs.ssStyle, dt)) ssLogo(dt);
  saverInfo(now); u8g2.setDrawColor(1); u8g2.sendBuffer();
  esp_task_wdt_reset();
  // Чекаємо на наступний кадр, але кнопку чуємо одразу
  const uint32_t step = lit || ssLum > SS_MIN_BRIGHT + 1 ? 16 : 1000 / (dark ? 4 : saverFps(vs.ssStyle));
  extern uint32_t displayWaitUs; const uint32_t us = micros(); jankMark("screen saver"); uiUnlock();
  for (uint32_t e; (e = millis() - now) < step && !ssAnyButton() && ssActive;) { lightsLoop(); delay(min<uint32_t>(10, step - e)); }
  uiLock(); jankMark(nullptr); displayWaitUs += micros() - us;      // це сон, а не робота

  // Перевіряємо чи активність була скинута ззовні (напр. веб-запитом)
  if (ssActive && millis() - ssLastActivity < 500) { ssWake(); return false; }
  return ssActive;
}

// ╔══════════════════════════════════════════════════════════════════════════════╗
// ║               SERIAL BOOT DIAGNOSTICS — викликається з setup()             ║
// ╚══════════════════════════════════════════════════════════════════════════════╝
// ANSI кольори — працюють у будь-якому терміналі (Arduino Serial Monitor ≥2.0,
// PuTTY, screen, minicom, VS Code Serial Monitor з плагіном тощо)
#define SER_RST   "\033[0m"
#define SER_BOLD  "\033[1m"
#define SER_DIM   "\033[2m"
#define SER_RED   "\033[31m"
#define SER_GRN   "\033[32m"
#define SER_YLW   "\033[33m"
#define SER_BLU   "\033[34m"
#define SER_MAG   "\033[35m"
#define SER_CYN   "\033[36m"
#define SER_WHT   "\033[37m"
#define SER_BRED  "\033[91m"
#define SER_BGRN  "\033[92m"
#define SER_BYLW  "\033[93m"
#define SER_BBLU  "\033[94m"
#define SER_BMAG  "\033[95m"
#define SER_BCYN  "\033[96m"
#define SER_BWHT  "\033[97m"
#define SER_BGBLK "\033[40m"

static void _serLine(char c = '-', int n = 72) {
  for (int i = 0; i < n; i++) Serial.print(c);
  Serial.println();
}

static void _serOk(const char* label, const char* val = nullptr) {
  Serial.print("  " SER_BGRN "✔" SER_RST "  " SER_WHT);
  Serial.print(label);
  Serial.print(SER_RST);
  if (val) { Serial.print(" " SER_BCYN); Serial.print(val); Serial.print(SER_RST); }
  Serial.println();
}

static void _serWarn(const char* label, const char* val = nullptr) {
  Serial.print("  " SER_BYLW "⚠" SER_RST "  " SER_YLW);
  Serial.print(label);
  Serial.print(SER_RST);
  if (val) { Serial.print(" " SER_BYLW); Serial.print(val); Serial.print(SER_RST); }
  Serial.println();
}

static void _serFail(const char* label, const char* val = nullptr) {
  Serial.print("  " SER_BRED "✘" SER_RST "  " SER_RED);
  Serial.print(label);
  Serial.print(SER_RST);
  if (val) { Serial.print(" " SER_BRED); Serial.print(val); Serial.print(SER_RST); }
  Serial.println();
}

static void _serKV(const char* key, const char* val, const char* col = SER_BCYN) {
  Serial.print("     " SER_DIM);
  Serial.print(key);
  Serial.print(": " SER_RST);
  Serial.print(col);
  Serial.print(val);
  Serial.println(SER_RST);
}

static void _serKVi(const char* key, int val, const char* unit = "", const char* col = SER_BCYN) {
  char buf[24]; snprintf(buf, sizeof(buf), "%d", val);
  Serial.print("     " SER_DIM);
  Serial.print(key);
  Serial.print(": " SER_RST);
  Serial.print(col);
  Serial.print(buf);
  if (unit[0]) { Serial.print(SER_DIM " "); Serial.print(unit); }
  Serial.println(SER_RST);
}

static void _serKVf(const char* key, float val, uint8_t dec = 2, const char* unit = "", const char* col = SER_BCYN) {
  char buf[24]; dtostrf(val, 6, dec, buf);
  Serial.print("     " SER_DIM);
  Serial.print(key);
  Serial.print(": " SER_RST);
  Serial.print(col);
  Serial.print(buf);
  if (unit[0]) { Serial.print(SER_DIM " "); Serial.print(unit); }
  Serial.println(SER_RST);
}

static void _serSection(const char* title) {
  Serial.println();
  Serial.print(SER_BBLU SER_BOLD "  >> ");
  Serial.print(title);
  Serial.println(SER_RST);
}

#if !defined(BOARD_ULTRA)   // Ultra: замість стіни тексту при старті — команди tools/usb.py
#if CFG_USE_NRF24
extern bool nrfPresent;
#endif
static void serialDiagnostics() {
  delay(80);
  Serial.print("\033[2J\033[H");

  // ── LOGO ────────────────────────────────────────────────────────────────────
  Serial.println();
  Serial.println(SER_BCYN
  " $$$$$$\\                                     $$$$$$\\   $$$$$$\\  " SER_RST);
  Serial.println(SER_BCYN
  " $$  __$$\\                                   $$  __$$\\ $$  __$$\\ " SER_RST);
  Serial.println(SER_BCYN
  " $$ /  \\__| $$$$$$\\  $$$$$$\\$$$$\\   $$$$$$\\  $$ /  $$ |$$ /  \\__|" SER_RST);
  Serial.println(SER_BWHT SER_BOLD
  " $$ |$$$$\\  \\____$$\\ $$  _$$  _$$\\ $$  __$$\\ $$ |  $$ |\\$$$$$$\\  " SER_RST);
  Serial.println(SER_BCYN
  " $$ |\\_$$ | $$$$$$$ |$$ / $$ / $$ |$$$$$$$$ |$$ |  $$ | \\____$$\\ " SER_RST);
  Serial.println(SER_BCYN
  " $$ |  $$ |$$  __$$ |$$ | $$ | $$ |$$   ____|$$ |  $$ |$$\\   $$ |" SER_RST);
  Serial.println(SER_BBLU SER_BOLD
  " \\$$$$$$  |\\$$$$$$$ |$$ | $$ | $$ |\\$$$$$$$\\  $$$$$$  |\\$$$$$$  |" SER_RST);
  Serial.println(SER_DIM
  "  \\______/  \\_______|\\__| \\__| \\__| \\_______| \\______/  \\______/ " SER_RST);
  Serial.println();
  Serial.println(SER_DIM "                                                   by "
                 SER_BMAG SER_BOLD "voltimeter" SER_RST);
  Serial.println();

  // ── HEADER ──────────────────────────────────────────────────────────────────
  Serial.println(SER_BCYN SER_BOLD
  " +==================================================================+" SER_RST);
  Serial.printf(SER_BCYN SER_BOLD " |%s|\n" SER_RST, "          GameOS " VOLTIX_VERSION "  -  boot diagnostics  (hold L+R: BIOS)       ");
  Serial.println(SER_BCYN SER_BOLD
  " +==================================================================+" SER_RST);
  Serial.println();

  // ── SYSTEM ──────────────────────────────────────────────────────────────────
  Serial.println(SER_BBLU SER_BOLD " [ SYSTEM ]" SER_RST);
  Serial.println(SER_DIM " +------------------+------------------------------------------+" SER_RST);

  esp_chip_info_t chip; esp_chip_info(&chip);
  char val[64];
  snprintf(val, sizeof(val), "ESP32 rev%d  %d cores  %d MHz", chip.revision, chip.cores, getCpuFrequencyMhz());
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "CPU", val);

  float t = temperatureRead();
  snprintf(val, sizeof(val), "%.1f C  %s", t, t < 60 ? "OK" : t < 75 ? "WARM" : "HOT!");
  const char* tcol = t < 60 ? SER_BGRN : t < 75 ? SER_BYLW : SER_BRED;
  Serial.printf(SER_WHT " | %-16s | " SER_RST, "Temperature");
  Serial.printf("%s%-40s" SER_WHT " |\n" SER_RST, tcol, val);

  uint32_t hf = ESP.getFreeHeap(), ht = ESP.getHeapSize();
  snprintf(val, sizeof(val), "%lu KB free / %lu KB total", hf/1024, ht/1024);
  const char* mcol = hf > 50000 ? SER_BGRN : hf > 20000 ? SER_BYLW : SER_BRED;
  Serial.printf(SER_WHT " | %-16s | " SER_RST, "RAM");
  Serial.printf("%s%-40s" SER_WHT " |\n" SER_RST, mcol, val);

  snprintf(val, sizeof(val), "%lu KB used / %lu KB free", ESP.getSketchSize()/1024, ESP.getFreeSketchSpace()/1024);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "Flash", val);

  Serial.println(SER_DIM " +------------------+------------------------------------------+" SER_RST);
  Serial.println();

  // ── HARDWARE ────────────────────────────────────────────────────────────────
  Serial.println(SER_BBLU SER_BOLD " [ HARDWARE ]" SER_RST);
  Serial.println(SER_DIM " +------------------+------------------------------------------+" SER_RST);

  snprintf(val, sizeof(val), "UP=%d DN=%d LT=%d RT=%d A=%d B=%d", BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "Buttons", val);

  snprintf(val, sizeof(val), "TX=GPIO%-2d  RX=GPIO%d", irPin, irRxPin);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "IR Blaster", val);

  snprintf(val, sizeof(val), "GPIO%-2d  volume=%d/5  %s", buzPin, buzVol, buzVol>0?"ACTIVE":"MUTED");
  const char* bcol = buzVol > 0 ? SER_BGRN : SER_BYLW;
  Serial.printf(SER_WHT " | %-16s | " SER_RST, "Buzzer");
  Serial.printf("%s%-40s" SER_WHT " |\n" SER_RST, bcol, val);

  snprintf(val, sizeof(val), "CE=GPIO%-2d  CSN=GPIO%d  (SCK=18 MISO=19 MOSI=23)", PIN_NRF_CE, PIN_NRF_CSN);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "nRF24L01", val);

  snprintf(val, sizeof(val), "GPIO%d  brightness=%d/255", wsPin, ledBrightness);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "WS2812 LED", val);

  snprintf(val, sizeof(val), "GPIO%d  calib=%.3f", BAT_ADC, batteryCalibration);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "Battery ADC", val);

  Serial.println(SER_DIM " +------------------+------------------------------------------+" SER_RST);

  // Conflicts
  if (buzPin == extraPin) {
    Serial.println(SER_BYLW " | !! WARN  Buzzer == Extra/Tool GPIO (GPIO" + String(buzPin) + ")                  |" SER_RST);
  }
  if (irPin == buzPin) {
    Serial.println(SER_BRED " | !! ERROR IR-TX == Buzzer -- LEDC conflict, will NOT work!         |" SER_RST);
  }
  Serial.println();

  // ── MODULES — перевірка кожного модуля ──────────────────────────────────────
  Serial.println(SER_BBLU SER_BOLD " [ MODULES ]" SER_RST);
  Serial.println(SER_DIM " +--------------------+------------------------------------------+" SER_RST);
  Serial.println(SER_DIM " | Module             | Status                                   |" SER_RST);
  Serial.println(SER_DIM " +--------------------+------------------------------------------+" SER_RST);

  // Лямбда: OK / WARN / FAIL рядок
  auto _modOk = [](const char* name, const char* note="") {
    Serial.printf(" | " SER_BGRN "✔" SER_RST " %-18s| " SER_BGRN "OK" SER_RST "  %-38s|\n", name, note);
  };
  auto _modWarn = [](const char* name, const char* note) {
    Serial.printf(" | " SER_BYLW "⚠" SER_RST " %-18s| " SER_BYLW "WARN" SER_RST " %-36s|\n", name, note);
  };
  auto _modFail = [](const char* name, const char* note) {
    Serial.printf(" | " SER_BRED "✘" SER_RST " %-18s| " SER_BRED "FAIL" SER_RST " %-36s|\n", name, note);
  };
  auto _modOff = [](const char* name) {
    Serial.printf(" | " SER_DIM "- %-18s| disabled%-33s" SER_RST "|\n", name, "");
  };

  // ── OLED Display ───────────────────────────────────────────────────────────
  if (diagOledOk) _modOk("OLED SH1106", "128x64  I2C");
  else            _modFail("OLED SH1106", "I2C not responding!");

  // ── LittleFS ───────────────────────────────────────────────────────────────
  if (diagLfsOk) {
    snprintf(val, sizeof(val), "%lu KB used / %lu KB total",
             fsUsedCached()/1024, fsTotalCached()/1024);
    _modOk("LittleFS", val);
  } else {
    _modFail("LittleFS", "mount failed — flash error?");
  }

  // ── NeoPixel ───────────────────────────────────────────────────────────────
#if CFG_USE_NEOPIXEL
  if (diagNeoOk) {
    snprintf(val, sizeof(val), "GPIO%d  bright=%d/255", wsPin, ledBrightness);
    _modOk("WS2812 LED", val);
  } else {
    _modFail("WS2812 LED", "init error");
  }
#else
  _modOff("WS2812 LED");
#endif

  // ── Buzzer ─────────────────────────────────────────────────────────────────
#if CFG_USE_BUZZER
  if (buzVol > 0) {
    snprintf(val, sizeof(val), "GPIO%d  vol=%d/5", buzPin, buzVol);
    _modOk("Buzzer", val);
  } else {
    snprintf(val, sizeof(val), "GPIO%d  MUTED (vol=0)", buzPin);
    _modWarn("Buzzer", val);
  }
#else
  _modOff("Buzzer");
#endif

  // ── IR Blaster ─────────────────────────────────────────────────────────────
#if CFG_USE_IR
  if (diagIrOk) {
    snprintf(val, sizeof(val), "TX=GPIO%d  RX=GPIO%d  TV-B-Gone", irPin, irRxPin);
    _modOk("IR Blaster", val);
  } else {
    snprintf(val, sizeof(val), "GPIO%d  LEDC init failed!", irPin);
    _modFail("IR Blaster", val);
  }
  if (irPin == buzPin) {
    Serial.println(SER_BRED " |   !! IR-TX == Buzzer pin — LEDC conflict!                         |" SER_RST);
  }
#else
  _modOff("IR Blaster");
#endif

  // ── nRF24 Radio ────────────────────────────────────────────────────────────
#if CFG_USE_NRF24
  if (nrfPresent) {
    snprintf(val, sizeof(val), "CE=GPIO%d  CSN=GPIO%d  SPI OK", PIN_NRF_CE, PIN_NRF_CSN);
    _modOk("nRF24L01", val);
  } else {
    snprintf(val, sizeof(val), "CE=GPIO%d  CSN=GPIO%d  no resp!", PIN_NRF_CE, PIN_NRF_CSN);
    _modFail("nRF24L01", val);
    Serial.println(SER_BRED " |   Hint: check SPI wiring (MISO=19 MOSI=23 SCK=18)                 |" SER_RST);
  }
#else
  _modOff("nRF24L01");
#endif

  // ── BLE Scanner ────────────────────────────────────────────────────────────
#if CFG_USE_BLE
  _modOk("BLE Scanner", "ready");
#else
  _modOff("BLE Scanner");
#endif

  // ── WiFi AP ────────────────────────────────────────────────────────────────
#if CFG_USE_WIFI
  snprintf(val, sizeof(val), "SSID: %s  pw: %s", ssid, password);
  _modOk("WiFi AP", val);
#else
  _modOff("WiFi AP");
#endif

  // ── Tools Menu ─────────────────────────────────────────────────────────────
#if CFG_USE_TOOLS
  _modOk("Tools Menu", "IR / Servo / TV-Killer / GPIO");
#else
  _modOff("Tools Menu");
#endif

  Serial.println(SER_DIM " +--------------------+------------------------------------------+" SER_RST);
  Serial.println();

  // ── SETTINGS ────────────────────────────────────────────────────────────────
  Serial.println(SER_BBLU SER_BOLD " [ SETTINGS ]" SER_RST);
  Serial.println(SER_DIM " +------------------+------------------------------------------+" SER_RST);

  snprintf(val, sizeof(val), "%d/255  invert=%s  screensaver=%ds", displayBrightness, invertColors?"ON":"OFF", ssTimeoutSec);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "Display", val);

  snprintf(val, sizeof(val), "%.3f", batteryCalibration);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "Bat. Calib", val);

#if CFG_USE_NEOPIXEL
  snprintf(val, sizeof(val), "%s  bright=%d/255", ledColorNames[ledColorIndex], ledBrightness);
  Serial.printf(SER_WHT " | %-16s | " SER_BCYN "%-40s" SER_WHT " |\n" SER_RST, "LED Color", val);
#endif

  Serial.println(SER_DIM " +------------------+------------------------------------------+" SER_RST);
  Serial.println();

  // ── FOOTER ──────────────────────────────────────────────────────────────────
  // Підрахуємо кількість проблем
  int _issues = 0;
  if (!diagOledOk)    _issues++;
  if (!diagLfsOk)     _issues++;
#if CFG_USE_IR
  if (!diagIrOk)      _issues++;
#endif
#if CFG_USE_NRF24
  if (!nrfPresent) _issues++;
#endif

  if (_issues == 0) {
    Serial.println(SER_BGRN SER_BOLD
    " +==================================================================+" SER_RST);
    Serial.println(SER_BGRN SER_BOLD
    " |         ALL MODULES OK  --  booting GameOS...                   |" SER_RST);
    Serial.println(SER_BGRN SER_BOLD
    " +==================================================================+" SER_RST);
  } else {
    Serial.println(SER_BRED SER_BOLD
    " +==================================================================+" SER_RST);
    Serial.printf(SER_BRED SER_BOLD
    " |  WARNING: %d module(s) FAILED — check wiring!%-19s|\n" SER_RST, _issues, "");
    Serial.println(SER_BRED SER_BOLD
    " +==================================================================+" SER_RST);
  }
  Serial.println();
}
#endif

void usbConsoleBegin(); void usbConsoleLoop(); void usbFrameStat(float ms);
static void diskAsk();
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
SET_LOOP_TASK_STACK_SIZE(16 * 1024);   // запас стеку для програм: пам'яті тут досить, а переповнення стеку — це раптовий перезапуск
#endif
void setup() {
 sleepBoot();
 boardEarly();
 usbConsoleBegin();
#if !defined(BOARD_ULTRA)
 delay(100); // мінімум щоб USB-serial міст піднявся
#endif
 Serial.println("[GameOS] Boot start");
 pinMode(BTN_UP, INPUT_PULLUP);
 pinMode(BTN_DOWN, INPUT_PULLUP);
 pinMode(BTN_LEFT, INPUT_PULLUP);
 pinMode(BTN_RIGHT, INPUT_PULLUP);
 pinMode(BTN_A, INPUT_PULLUP);
 pinMode(BTN_B, INPUT_PULLUP);

 analogSetAttenuation(ADC_11db); // дозволяє вимірювати до ~3.3В на піні
#if !HAS_INA226
 analogSetPinAttenuation(BAT_ADC, ADC_11db);
#endif

 // Перше читання температури при старті
 _chipTempCached = temperatureRead();
 _chipTempLastMs = millis();

 EEPROM.begin(512);
 loadSettings();
 settingsLoad();
 esp_register_shutdown_handler([] { settingsFlush(); eepromSettingsLoop(true); });   // перезапуск не губить останні зміни
 audioSetPins(buzPin, vs.auxPin);
 audioSetOutput((AudioOut)vs.audioOut);
 audioLoadTheme(vs.theme);
 audioSetVolume(buzVol);
 audioBegin();

 // nRF24 треба ініціалізувати ДО serialDiagnostics() — щоб показати статус
 #if CFG_USE_NRF24
 { extern void hwToolsBegin(); hwToolsBegin(); }
 #endif

 // ── LittleFS — ініціалізуємо ДО serialDiagnostics() ────────────────────────
 diagLfsOk = boardDiskBegin();
#if HAS_PSRAM
 { extern void disksBegin(); disksBegin(); }          // внутрішній диск /int, карта пам'яті /sd
#endif
 fsInvalidate(); fsUsedCached();   // скільки зайнято — рахується у фоні, поки йде заставка
 crashCheckOnBoot();   // попередній запуск упав? — запис у /logs/crash.log

 // ── OLED дисплей ─────────────────────────────────────────────────────────────
 u8g2.setBusClock(displayBusHz(vs.dispSpeed)); // до begin(): 800 кГц за замовчуванням
 diagOledOk = u8g2.begin();
 u8g2.enableUTF8Print();
 bootRecoveryCheck();   // утримати B при увімкненні — меню відновлення
 bootBiosCheck();       // утримати ← і → — BIOS
 diskAsk();             // на зовнішньому чипі чужі дані — спитати, чи форматувати

 // ── NeoPixel ─────────────────────────────────────────────────────────────────
#if CFG_USE_NEOPIXEL
 strip.updateLength(NUM_LEDS);
 strip.setPin(wsPin);
 strip.begin();
 strip.setBrightness(ledBrightness);
 strip.clear(); strip.show();
 diagNeoOk = true; // begin() не повертає bool; якщо дійшли сюди — ОК
#endif

 // ── IR LEDC ───────────────────────────────────────────────────────────────────

 ledc_timer_config_t irTimer = {};
 irTimer.speed_mode = LEDC_LOW_SPEED_MODE;
 irTimer.timer_num = LEDC_TIMER_0;
 irTimer.duty_resolution = LEDC_TIMER_10_BIT;
 irTimer.freq_hz = 38000;
 irTimer.clk_cfg = LEDC_AUTO_CLK;
 esp_err_t irTimErr = ledc_timer_config(&irTimer);
 ledc_channel_config_t irCh = {};
 irCh.speed_mode = LEDC_LOW_SPEED_MODE;
 irCh.channel = LEDC_CHANNEL_0;
 irCh.timer_sel = LEDC_TIMER_0;
 irCh.gpio_num = irPin;
 irCh.duty = 0; irCh.hpoint = 0;
 esp_err_t irChErr = ledc_channel_config(&irCh);
 diagIrOk = (irTimErr == ESP_OK && irChErr == ESP_OK);

 if(builtinPin<40) pinMode(builtinPin, OUTPUT);
 if(builtinPin<40) digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW);

#if !defined(BOARD_ULTRA)
 serialDiagnostics(); // ── Красива діагностика в Serial Monitor ──
#endif
 u8g2.setContrast(displayBrightness);
 u8g2.setInvert(invertColors); // відновлюємо інверсію після перезавантаження
 
 initWebServer();
 { extern void usbHostBegin(); if (vs.usbHost && !bootSafeMode) usbHostBegin(); }   // Ultra: USB-клавіатура
 if (!bootSafeMode) netBegin(); else audioSetVolume(0);   // безпечний режим: без мережі і звуку
 { extern void btBoot(); if (!bootSafeMode) btBoot(); }
 
 gameSpaceInit();
 bootIntro();
 crashShowToast();
 crashGuardBegin(); { extern void tickGuardBegin(); tickGuardBegin(); }
 { static const GameMode SS[3] = {MODE_MENU, MODE_GAMES, MODE_OTHER}; if (!bootSafeMode) currentMode = SS[vs.startScreen % 3]; }   // екран після запуску (Settings → System)
 ssLastActivity = millis(); // починаємо відлік після інтро
 { extern void timerBoot(); timerBoot(); }      // вимкнули з таймером: продовжити відлік
}

// Зовнішній чип читається, але там не наша файлова система: чужих даних мовчки не стираємо
static void diskAsk() {
 if (boardDiskState() != DISK_FOREIGN) return;
 if (uiConfirm("Format disk?", "16 MB chip has other data", "A: erase it   B: not now")) {
  uiMessage("Formatting...", "about 10 seconds", nullptr, 50);
  uiToast(boardDiskFormatExternal() ? "Disk is ready" : "Disk error", ICON_FOLDER);
 }
}

// ── WOW LED system — унікальний ефект для кожного режиму ────────────────────
// ── D2 builtin LED — ефект що продовжується фоново скрізь ────────────────────
// d2EffectGlobal: 0=OFF 1=ON 2=BREATHE 3=BLINK 4=PULSE 5=SOS 6=HEART 7=FADE
// Викликається з loop(). В TOOL_LED/LED2/SERVO — пін зайнятий, пропускаємо.
// В screensaver — гасимо (ssHandle сам керує яскравістю дисплею, а D2 гасимо).
static void applyBuiltinLed() {
  if (builtinPin >= 40) return;
  if (currentMode == MODE_FLASHLIGHT) return; // ліхтарик сам керує D2
  if (irD2Locked) return;          // пін зайняли серво, стрічка або GPIO
  if (toolMode == TOOL_TV && irPin == builtinPin) return;   // ІЧ використовує D2

  // Скрінсейвер активний → D2 вимкнути
  if (ssActive) {
    pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,LOW);
    return;
  }

  unsigned long now = millis();
  static uint8_t _prevFx = 255; // для відстеження зміни ефекту
  uint8_t fx = d2EffectGlobal;

  // При зміні ефекту — відключаємо LEDC щоб не заважав
  if (fx != _prevFx) {
    ledcDetachPin(builtinPin);
    _prevFx = fx;
  }

  switch(fx) {
    case 0: // OFF — строго вимкнено
      pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,LOW);
      break;
    case 1: // ON
      pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,HIGH); break;
    case 2: { // BREATHE ~2s
      ledcSetup(3,1000,8); ledcAttachPin(builtinPin,3);
      ledcWrite(3,(uint8_t)(127+127*sinf(now/1000.0f))); break; }
    case 3: // BLINK 2Hz
      pinMode(builtinPin,OUTPUT);
      digitalWrite(builtinPin,(now/250)%2?HIGH:LOW); break;
    case 4: { // PULSE FAST
      ledcSetup(3,1000,8); ledcAttachPin(builtinPin,3);
      ledcWrite(3,(uint8_t)(127+127*sinf(now/200.0f))); break; }
    case 5: { // SOS
      static const uint8_t sosPat[]={1,0,1,0,1,0,0,1,1,0,1,1,0,1,1,0,0,1,0,1,0,1,0,0,0};
      pinMode(builtinPin,OUTPUT);
      digitalWrite(builtinPin, sosPat[(now/150)%25]?HIGH:LOW); break; }
    case 6: { // HEARTBEAT
      uint32_t tp=now%1000; bool on=(tp<80)||(tp>180&&tp<260);
      pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,on?HIGH:LOW); break; }
    case 7: { // FADE SLOW ~4s
      ledcSetup(3,1000,8); ledcAttachPin(builtinPin,3);
      ledcWrite(3,(uint8_t)(127+127*sinf(now/2000.0f))); break; }
    default:
      pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,LOW); break;
  }
}
static void applyBuiltinLedForce() { applyBuiltinLed(); }

void applyMenuLed() {
#if !CFG_USE_NEOPIXEL
 return;
#endif
 if (toolMode == TOOL_LED || (toolMode == TOOL_TV && currentMode == MODE_TOOLS)) return;

 // LED ефект з tools (webLedMode==99) — активний тільки в меню/apps, не в іграх
 bool _inGame = modeIsGame();
 if (!_inGame && webLedMode == 99 && webEffectStr.length() > 0 && ledEnabled) return;
 if(!ledEnabled) {
  strip.setBrightness(0); strip.setPixelColor(0,0); strip.show();
  return;
 }
 // Синхронізуємо глобальну яскравість; мінімум 20 щоб дихання ніколи не гасло
 uint8_t effectBright = (ledBrightness < 20) ? 20 : ledBrightness;
 strip.setBrightness(effectBright);
 // Веб-команда — має пріоритет
 if(webLedMode > 0) {
  uint8_t r=(webLedColor>>16)&0xFF, g=(webLedColor>>8)&0xFF, b=webLedColor&0xFF;
  strip.setPixelColor(0, strip.Color(r, g, b)); strip.show(); return;
 }
 if (ledOwned()) return;
 if(webLedMode == 0 && webLedColor == 0) { strip.setPixelColor(0,0); strip.show(); return; }

 unsigned long now = millis();
 static unsigned long _lt = 0;
 if(now - _lt < 16) return; // 60fps
 _lt = now;
 float s, t; uint8_t r,g,b; uint32_t c=0; uint16_t h;

 // вибраний ефект — тільки в меню й додатках, не в іграх
 bool _inGame3 = modeIsGame();
 bool _forceColor = vs.ledFixed && !_inGame3;
 if (_inGame3 && !vs.gameLed) { strip.setPixelColor(0, 0); strip.show(); return; }

 if (!_forceColor) switch(currentMode) {
  // ── Головне меню: м'який золотисто-білий дихаючий пульс ─────────────────
  case MODE_MENU: {
   t = 0.55f+0.45f*sinf(now/900.0f);
   r=(uint8_t)(30+t*150); g=(uint8_t)(25+t*125); b=(uint8_t)(10+t*50);
   c=strip.gamma32(strip.Color(r,g,b)); break; }

  // ── Список ігор: веселка що крутиться швидко ────────────────────────────
  case MODE_GAMES: {
   static uint16_t gh=0; gh+=700;
   uint8_t br=(uint8_t)(80+80*sinf(now/600.0f)+40);  // min ~40, max ~200
   c=strip.gamma32(strip.ColorHSV(gh,255,br)); break; }

  // ── Налаштування: холодний синьо-білий ──────────────────────────────────
  case MODE_SETTINGS: {
   t=0.55f+0.45f*sinf(now/1100.0f);
   r=(uint8_t)(t*60); g=(uint8_t)(t*80); b=(uint8_t)(60+t*140);
   c=strip.gamma32(strip.Color(r,g,b)); break; }

  // ── Other/Apps: м'ята-зелений пульс ─────────────────────────────────────
  case MODE_OTHER: {
   t=0.55f+0.45f*sinf(now/800.0f);
   r=(uint8_t)(t*40); g=(uint8_t)(40+t*140); b=(uint8_t)(t*70);
   c=strip.Color(r,g,b); break; }

  // ── Snake: колір залежить від довжини змійки — зелений→жовтий→червоний ──
  case MODE_SNAKE: {
   if(_flashDur > 0) return;
   extern uint8_t msSnake_len; // не маємо прямого доступу — використовуємо синусоїду
   float sn1 = 0.55f + 0.45f * sinf(now / 800.0f);
   float sn2 = 0.55f + 0.45f * sinf(now / 320.0f + 1.3f);
   // Зелений→жовтий→помаранчевий переливний ефект
   uint16_t snH = (uint16_t)(22000 + (uint16_t)(sn1 * 8000));
   uint8_t  snBr = (uint8_t)(80 + sn2 * 140);
   c = strip.gamma32(strip.ColorHSV(snH, 240, snBr)); break; }

  // ── Pong: плавна хвиля синій↔червоний, двостороннє "м'яч летить" ────────
  case MODE_PONG: {
   if(_flashDur > 0) return;
   float pf1 = 0.55f + 0.45f * sinf(now / 650.0f);
   float pf2 = 0.55f + 0.45f * sinf(now / 280.0f + 1.6f);
   r=(uint8_t)(pf1 * 200); g=(uint8_t)(pf2 * 20); b=(uint8_t)((1.1f-pf1) * 200);
   c=strip.gamma32(strip.Color(r,g,b)); break; }

  // ── Space: LED повністю керується всередині namespace Space ─────────────
  case MODE_SPACE: return;

  // ── Arkanoid: динамічний ефект залежно від рівня і HP ────────────────────
  case MODE_ARKANOID: {
   if(_flashDur > 0) return; // ledFlash обробляє — не перебиваємо спалах
   // Колір залежить від HP: 3=зелено-синій, 2=жовтий, 1=червоний
   float aBr = 0.5f + 0.5f * sinf(now / 300.0f);
   float aBr2 = 0.5f + 0.5f * sinf(now / 190.0f + 1.1f);
   int arkLiv = gameArkanoidLives();
   if (arkLiv >= 3) {
     // 3 HP — веселковий sweep по синьо-зеленому діапазону
     static uint16_t arkHue = 16384;
     arkHue += 400;
     uint8_t aBrV = (uint8_t)(100 + aBr * 140);
     c = strip.gamma32(strip.ColorHSV(arkHue, 230, aBrV));
   } else if (arkLiv == 2) {
     // 2 HP — жовто-помаранчевий пульс
     r=(uint8_t)(170+aBr*85); g=(uint8_t)(60+aBr2*80); b=0;
     c=strip.gamma32(strip.Color(r,g,b));
   } else {
     // 1 HP — тривожний швидкий червоний
     float aFast = 0.5f + 0.5f * sinf(now / 140.0f);
     r=(uint8_t)(140+aFast*115); g=(uint8_t)(aFast*20); b=0;
     c=strip.gamma32(strip.Color(r,g,b));
   }
   break; }

  // ── Hopper: aurora teal-cyan-green — двошарове переливання ──────────────
  case MODE_HOPPER: {
   if(_flashDur > 0) return;
   float ha1 = 0.55f+0.45f*sinf(now/900.0f);
   float ha2 = 0.55f+0.45f*sinf(now/380.0f+1.7f);
   r=(uint8_t)(ha2*12); g=(uint8_t)(35+ha1*130+ha2*40); b=(uint8_t)(60+ha1*140);
   c=strip.gamma32(strip.Color(r,g,b)); break; }

  // ── Calculator: фіолетовий пульс ─────────────────────────────────────────
  case MODE_CALCULATOR: {
   t=0.55f+0.45f*sinf(now/900.0f);
   r=(uint8_t)(30+t*130); g=0; b=(uint8_t)(50+t*150);
   c=strip.Color(r,g,b); break; }

  // ── Stopwatch: зелений = йде, жовтий = пауза — (зовнішній код setLed()) ─
  // ── Timer: мигає червоним коли 0 (зовнішній код) ────────────────────────

  // ── Flashlight: LED керується самою handleFlashlight() — не чіпаємо ──────
  case MODE_FLASHLIGHT: return; // handleFlashlight сам пише LED

  // ── Battery info: колір по рівню (зелений→жовтий→червоний) ──────────────
  case MODE_BATTERY_INFO: {
   extern float readBattery();
   float v=readBattery();
   if(v>3.7f) { r=0; g=180; b=0; }
   else if(v>3.4f) { r=180; g=120; b=0; }
   else { r=200; g=0; b=0; }
   t=0.65f+0.35f*sinf(now/600.0f);
   c=strip.Color((uint8_t)(r*t),(uint8_t)(g*t),(uint8_t)(b*t)); break; }

  // ── Information: спокійний cyan ──────────────────────────────────────────
  case MODE_INFORMATION: {
   t=0.5f+0.4f*sinf(now/1300.0f);
   c=strip.Color(0,(uint8_t)(t*130),(uint8_t)(60+t*120)); break; }

  // ── Files: теплий білий ───────────────────────────────────────────────────
  case MODE_FILES: case MODE_FILES_VIEW: {
   t=0.55f+0.35f*sinf(now/1500.0f);
   c=strip.Color((uint8_t)(50+t*110),(uint8_t)(45+t*95),(uint8_t)(20+t*60)); break; }

  // ── Connect/WiFi: синя хвиля ─────────────────────────────────────────────
  case MODE_CONNECT: {
   t=0.55f+0.45f*sinf(now/400.0f);
   c=strip.Color(0,(uint8_t)(20+t*60),(uint8_t)(60+t*170)); break; }

  // ── Гра Arduboy: у справжньої приставки є кольоровий світлодіод, і чимало ігор ним грають ──
  case MODE_ARDUBOY: { extern bool arduboyLed(uint8_t*); uint8_t g[3]; c = arduboyLed(g) ? strip.Color(g[0], g[1], g[2]) : moodColor(now); break; }

  // ── Решта екранів: у кожного свій настрій (system/lights.cpp) ───────────
  default: c = moodColor(now); break;
 }
 // «Menu effect» вибрано: він світить у всіх меню, хоч би який був екран
 if (_forceColor && c == 0) c = ledFx(ledColorIndex, now);
 strip.setPixelColor(0,c); strip.show();
}

void applyWebEffect() {
#if !CFG_USE_NEOPIXEL
 return;
#endif
 if (webLedMode != 99 || !ledEnabled || webEffectStr.length() == 0) return;
 // В іграх — не перебиваємо ігрові LED ефекти
 bool _inGame2 = modeIsGame();
 if (_inGame2) return;
 strip.setBrightness(ledBrightness);
 unsigned long now = millis();
 static unsigned long webEffT = 0;
 if (webEffectStr == "rainbow") {
 static unsigned long rainT=0;
 static uint16_t webHue=0;
 if(now - rainT >= 20) {
 rainT = now;
 webHue += 300;
 uint8_t br = (uint8_t)(160 + 80*sinf(now/700.0f));
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(webHue, 255, br)));
 strip.show();
 }
 } else if (webEffectStr == "pulse") {
 uint8_t br = (uint8_t)(127 + 127*sinf(now/600.0f));
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(43690, 255, br)));
 strip.show();
 } else if (webEffectStr == "fire") {
 if(now - webEffT >= 80) {
 webEffT = now;
 strip.setPixelColor(0, strip.Color(200+random(55), random(60), 0));
 strip.show();
 }
 } else if (webEffectStr == "ocean") {
 if(now - webEffT >= 30) {
 webEffT = now;
 uint8_t br = (uint8_t)(80 + 80*sinf(now/800.0f));
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(((now/10)+22000)&0xFFFF, 255, br)));
 strip.show();
 }
 } else if (webEffectStr == "police") {
 bool bl = (now/500)%2;
 strip.setPixelColor(0, bl ? strip.Color(0,0,200) : strip.Color(200,0,0)); strip.show();
 } else if (webEffectStr == "xmas") {
 bool xg = (now/500)%2;
 strip.setPixelColor(0, xg ? strip.Color(0,180,0) : strip.Color(180,0,0)); strip.show();
 } else if (webEffectStr == "meteor") {
 if(now - webEffT >= 60) {
 webEffT = now;
 static uint8_t phase = 0;
 phase++;
 if (phase < 3) { strip.setPixelColor(0, strip.Color(255, 220, 100)); }
 else if (phase < 6) { strip.setPixelColor(0, strip.Color(100, 80, 20)); }
 else { strip.setPixelColor(0, 0); if(phase>9) phase=0; }
 strip.show();
 }
 } else if (webEffectStr == "lava") {
 if(now - webEffT >= 100) {
 webEffT = now;
 uint8_t r = 180 + random(75);
 uint8_t g = random(40);
 strip.setPixelColor(0, strip.Color(r, g, 0));
 strip.show();
 }
 } else if (webEffectStr == "disco") {
 if(now - webEffT >= 150) {
 webEffT = now;
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(random(65536), 255, 200)));
 strip.show();
 }
 } else if (webEffectStr == "ice") {
 if(now - webEffT >= 30) {
 webEffT = now;
 uint16_t h = (uint16_t)(36000 + (uint16_t)((now/15) % 13000));
 uint8_t br = (uint8_t)(100 + 120*sinf(now/500.0f));
 strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(h, 255, br)));
 strip.show();
 }
 }
}

// Вкладка Wi-Fi — src/apps/wifi_app.cpp
void appWifiRun();

// Інверсія кольорів екрана (шторка, налаштування)
void setInvert(bool on) {
  if (on == invertColors) return;
  invertColors = on;
  uiInvertAnimate(on);     // плавна хвиля замість різкого блимання
  saveSettings();
}

// Лаунчер — src/apps/launcher.cpp
void launcherMainRun(); void launcherGamesRun(); void launcherAppsRun(); bool launcherScreenOff();
void appInternetRun();
void appBluetoothRun();
void appToolsRun();
void appFilesRun();
void appAboutRun();

void appSettingsRun();
void appCalculatorRun(); void appTimerRun(); void appStopwatchRun(); void appBatteryRun();
void timerService(); void batteryService();

// Усе, що має жити завжди: мережа, Bluetooth, живлення, збереження. Викликається і з вікон,
// які чекають на відповідь (uiConfirm, uiMessage), — веб-пульт і клавіатура там теж працюють.
void systemLoop() {
 jankMark(nullptr);
 netLoop();          // Wi-Fi, точка доступу, веб-сервер
 { extern void linkLoop(); linkLoop(); }      // друзі поруч: повідомлення й файли між приставками
 jankMark("network");
 bhLoop();           // Bluetooth-клавіатура / миша → кнопки
 jankMark("bluetooth");
 powerLoop(); { extern void railLoop(); railLoop(); } jankMark("power");
 settingsLoop(); jankMark("saving settings");
 usbConsoleLoop();   // керування з ПК по USB
 timerService();     // таймер іде у фоні; сигнал лягає поверх будь-чого, навіть вікна, що чекає на відповідь
 lightsLoop();
 jankMark(nullptr);
 esp_task_wdt_reset();
}

void loop() {
 UiGuard guard; jankMark("waiting for the web page");
 uint32_t frameUs = micros();
 uiFrameBegin();
 crashTrack();
 navUpdate();

 systemLoop();
 applyWebEffect();
 audioSetVolume(buzVol); // гучність могли змінити з меню або веба
#if HAS_PROMICRO && !defined(GAMEOS_EMU)
 pmSoundSync();
#endif
{ extern void arduboyService(); arduboyService(); extern void musicService(); musicService(); extern void luaAppsService(); extern void usbPcService(); usbPcService(); extern void btGyroService(); btGyroService(); luaAppsService(); dlService(); { extern void friendsService(), aiNotice(); friendsService(); aiNotice(); } }
 jankMark("background apps");
 batteryService();   // історія напруги для екрана батареї
 updateChipTemp(); // оновлює кеш температури раз на 10с, без delay()

 jankMark("timer, battery");
 // ── Скрінсейвер ───────────────────────────────────────────────────────────
 if (ssAnyButton()) ssResetActivity();
 { static uint32_t pass = 0; if (millis() - pass > 1000 && !ssActive) ssResetActivity(); pass = millis(); }   // щойно було вікно або довга робота (видалення, копіювання): заставка не має вискочити одразу після них
 powerSaveLoop(millis() - ssLastActivity);
 bool _ssActive = ssHandle(); jankMark("screen saver");
 if (webMsgActive) {
 if (ssAnyButton()) { webMsgActive = false; keyConsumeAll(); }
 esp_task_wdt_reset(); delay(10); return;
 }

 { extern void toolsLeave(); static bool inTools = false; bool t = currentMode == MODE_TOOLS; if (inTools && !t) toolsLeave(); inTools = t; extern void musicLeave(); static bool inMusic = false; t = currentMode == MODE_MUSIC; if (inMusic && !t) musicLeave(); inMusic = t; }   // інструмент закрили ззовні (веб, USB) — звільнити піни

 if (launcherScreenOff()) { frameLimiter(); return; }   // «Screen off» зі шторки
 if (!_ssActive) {

 applyMenuLed();
 if (gNeedReset) { extern void gPauseDrop(); gPauseDrop(); }      // меню паузи попередньої гри нову не стосується
 switch(currentMode) {
 case MODE_MENU:
 launcherMainRun();
 break;
 
 case MODE_GAMES:
 launcherGamesRun();
 break;
 
 case MODE_SETTINGS:
 appSettingsRun();
 break;
 
 case MODE_OTHER:
 launcherAppsRun();
 break;
 
 case MODE_SNAKE:
 if (gNeedReset) { gameSnakeReset(); gNeedReset = false; }
 gameSnakeRun();
 break;
 
 case MODE_PONG:
 if (gNeedReset) { gamePongReset(); gNeedReset = false; }
 gamePongRun();
 break;
 
 case MODE_SPACE:
 if (gNeedReset) { gameSpaceReset(); gNeedReset = false; }
 gameSpaceRun();
 break;
 
 case MODE_ARKANOID:
 if (gNeedReset) { gameArkanoidReset(); gNeedReset = false; }
 gameArkanoidRun();
 break;
 
 case MODE_HOPPER:
 if (gNeedReset) { gameHopperReset(); gNeedReset = false; }
 gameHopperRun();
 break;

 case MODE_FLAPPY:
 if (gNeedReset) { gameFlappyReset(); gNeedReset = false; }
 gameFlappyRun();
 break;

 case MODE_TANKS: { extern void gameTanksReset(), gameTanksRun(); if (gNeedReset) { gameTanksReset(); gNeedReset = false; } gameTanksRun(); break; }
 
 case MODE_CALCULATOR:
 appCalculatorRun();
 break;
 
 case MODE_TIMER:
 appTimerRun();
 break;
 
 case MODE_STOPWATCH:
 appStopwatchRun();
 break;
 
 case MODE_BATTERY_INFO:
 appBatteryRun();
 break;
 
 case MODE_FLASHLIGHT:
 appFlashlightRun();
 break;
 
 case MODE_INFORMATION:
 appAboutRun();
 break;
 
 case MODE_FILES:
 appFilesRun();
 break;
 
 case MODE_FILES_VIEW:
 currentMode = MODE_FILES;
 break;
 
 case MODE_CONNECT:
 currentMode = MODE_WIFI;   // CONNECT з меню Other відкриває вкладку Wi-Fi
 break;

 case MODE_BLUETOOTH:
 appBluetoothRun();
 break;

 case MODE_ARDUBOY: { extern void appArduboyRun(); appArduboyRun(); break; }
 case MODE_AI: { extern void appAiRun(); appAiRun(); break; }
 case MODE_RECORDER: { extern void appRecorderRun(); appRecorderRun(); break; }
 case MODE_NOTES: { extern void appNotesRun(); appNotesRun(); break; }
 case MODE_QR: { extern void appQrRun(); appQrRun(); break; }
 case MODE_NOVA: { extern void gameNovaReset(), gameNovaRun(); if (gNeedReset) { gameNovaReset(); gNeedReset = false; } gameNovaRun(); break; }
 case MODE_BUNKER: { extern void gameBunkerReset(), gameBunkerRun(); if (gNeedReset) { gameBunkerReset(); gNeedReset = false; } gameBunkerRun(); break; }
#if HAS_PSRAM
 case MODE_MARBLE: { extern void gameMarbleReset(), gameMarbleRun(); if (gNeedReset) { gameMarbleReset(); gNeedReset = false; } gameMarbleRun(); break; }
 case MODE_BLOCKS: { extern void gameBlocksReset(), gameBlocksRun(); if (gNeedReset) { gameBlocksReset(); gNeedReset = false; } gameBlocksRun(); break; }
 case MODE_2048: { extern void game2048Reset(), game2048Run(); if (gNeedReset) { game2048Reset(); gNeedReset = false; } game2048Run(); break; }
 case MODE_TOYS: { extern void appToysRun(); appToysRun(); break; }
#endif
 case MODE_DICE: { extern void appDiceRun(); appDiceRun(); break; }
 case MODE_USBPC: { extern void appUsbPcRun(); appUsbPcRun(); break; }
 case MODE_MUSIC: { extern void appMusicRun(); appMusicRun(); break; }
 case MODE_TERMINAL: { extern void appTerminalRun(); appTerminalRun(); break; }
 case MODE_APPS: case MODE_MYGAMES: { extern void appLuaRun(); appLuaRun(); break; }
 case MODE_FRIENDS: { extern void appFriendsRun(); appFriendsRun(); break; }
 case MODE_MORSE: { extern void appMorseRun(); appMorseRun(); break; }

 case MODE_INTERNET:
 appInternetRun();
 break;

 case MODE_WIFI:
 appWifiRun();
 break;
#if CFG_USE_TOOLS
 case MODE_TOOLS:
 appToolsRun();
 break;
#endif
 } // switch(currentMode)
 } // if (!_ssActive)

#if CFG_USE_NEOPIXEL
 strip.show();
#endif
 applyBuiltinLed(); // D2 строго за builtinLedEnabled — завжди
 { extern uint32_t displayWaitUs; void powerFrame(float); const uint32_t all = micros() - frameUs; const float ms = (all - min(all, displayWaitUs)) / 1000.0f; displayWaitUs = 0; jankMark("screen"); usbFrameStat(ms); powerFrame(ms); }
 // Ці ігри рахують рух «на кадр», тож крок задає обмежувач. Pong і Hopper мають власний фіксований крок
 frameLimiter();   // усі ігри рахують час самі: частота кадрів швидкості не міняє
}