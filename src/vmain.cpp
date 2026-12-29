#include <Arduino.h>
#include <U8g2lib.h>
#include <EEPROM.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_task_wdt.h>
#include <esp_chip_info.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <IRremoteESP8266.h>
#include <esp_bt.h>
#include "driver/ledc.h"
#include <math.h>
#include "WORLD_IR_CODES.h"
#include <RF24.h>

// ── Температура чіпа — кешується, оновлюється раз на 10с без delay() ─────────
static float _chipTempCached = 0.0f;
static unsigned long _chipTempLastMs = 0;

static void updateChipTemp() {
  unsigned long now = millis();
  if (_chipTempCached == 0.0f || now - _chipTempLastMs >= 10000UL) {
    _chipTempCached = temperatureRead();
    _chipTempLastMs = now;
  }
}
static float readChipTemp() { return _chipTempCached; }
#include "voltix.h"
#include "system/blehost.h"
#include "system/net.h"


#if CFG_USE_NEOPIXEL
 #include <Adafruit_NeoPixel.h>
#endif

const char* ssid = "GameOS";
const char* password = "12345678";
WebServer server(80);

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
Adafruit_NeoPixel strip(NUM_LEDS, wsPin, NEO_GRB + NEO_KHZ800);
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
bool userLedLocked = false; // true = користувач вибрав ефект в TOOL_LED → тримати скрізь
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


bool isGameMode() {
 return (currentMode == MODE_SNAKE || currentMode == MODE_PONG ||
 currentMode == MODE_SPACE || currentMode == MODE_ARKANOID ||
 currentMode == MODE_HOPPER || currentMode == MODE_FLAPPY || currentMode == MODE_ARDUBOY);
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

void setLed(uint8_t r, uint8_t g, uint8_t b) {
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

void servoInit(uint8_t pin);
void servoWrite(int angle);
void servoDetach();

void applyMenuLed();
void applyWebEffect();

static float _batV = 0.0f;
static unsigned long _batT = 0;
void batteryInvalidate() { _batV = 0; _batT = 0; }   // після калібрування — переміряти одразу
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

void saveSettings() {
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
 EEPROM.write(11, 2); // lang always English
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
   extraPin = (ep >= 1 && ep <= 48) ? ep : PIN_EXTRA_DEFAULT; }
 { uint8_t sg = EEPROM.read(11);  // ми раніше писали lang=2 сюди, тепер не чіпаємо
   servoGpio = PIN_SERVO_DEFAULT; (void)sg; } // servo завжди default — безпечно

 { uint8_t irPinByte = EEPROM.read(12);
   if (irPinByte == 2 || irPinByte == 5 || irPinByte == 33 || irPinByte == IR_PIN_DEFAULT) irPin = irPinByte;
   else irPin = IR_PIN_DEFAULT; }

 { uint8_t rxb = EEPROM.read(15);
   irRxPin = (rxb == 5 || rxb == 34 || rxb == IR_RX_PIN) ? rxb : IR_RX_PIN; }

 { uint8_t bv = EEPROM.read(14);
   buzVol = (bv <= 5) ? bv : 3; }

 { uint8_t inv = EEPROM.read(16);
   invertColors = (inv == 1); }

 { uint8_t sto = EEPROM.read(17);
   ssTimeoutSec = (sto == 0xFF) ? 15 : sto; }

 { uint8_t bp = EEPROM.read(18);
   buzPin = (bp == 0 || bp == 5 || bp == 4 || bp == 15 || bp == 18 || bp == 19 || bp == BUZZER_PIN_DEFAULT) ? bp : BUZZER_PIN_DEFAULT; }
}

int getBatteryPercent() {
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

bool checkExit() {
 if(millis() < exitLockUntil) return false; // ще заблоковано
 if (digitalRead(BTN_A) == LOW && digitalRead(BTN_B) == LOW) {
  // Flash LED помаранчевим при виході
  #if CFG_USE_NEOPIXEL
  if(ledEnabled) { strip.setPixelColor(0,strip.Color(220,80,0)); strip.show(); }
  #endif
  // Чекаємо відпускання без delay() — просто скануємо
  uint32_t waitT = millis();
  while((digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) && millis()-waitT < 1000) {}
  #if CFG_USE_NEOPIXEL
  strip.setPixelColor(0,0); strip.show();
  #endif
  currentMode = MODE_MENU;
  mainMenuIndex = 0;    mainMenuPos = 0;
  gamesMenuIndex = 0;   gamesMenuPos = 0;
  settingsMenuIndex = 0; settingsMenuPos = 0;
  otherMenuIndex = 0;   otherMenuPos = 0;
  exitLockUntil = millis() + 500; // блок 500ms — не можна зразу зайти назад
  return true;
 }
 return false;
}


// ══════════════════════════════════════════════════════════════════════════════











// Ліхтарик — src/apps/flashlight_app.cpp
void appFlashlightRun();
static void irReinit(uint8_t pin);
static void irReceiverStop();
static void ssResetActivity(); // forward decl — визначена нижче в screensaver секції
static void ssForceWake();     // forward decl — примусово будить скрінсейвер
static void irReceiverDestroy();
bool irPlayFile(const char* path);

static String jsonExtractStr(const String& json, const String& key) {
 String k = "\"" + key + "\"";
 int ki = json.indexOf(k);
 if (ki < 0) return "";
 int ci = json.indexOf(":", ki + k.length());
 if (ci < 0) return "";
 ci++;
 while (ci < (int)json.length() && (json[ci] == ' ' || json[ci] == '\t')) ci++;
 if (ci >= (int)json.length() || json[ci] != '"') {
 String raw = "";
 while (ci < (int)json.length()) {
 char ch = json[ci];
 if (ch == ',' || ch == '}' || ch == ' ' || ch == '\n' || ch == '\r') break;
 raw += ch; ci++;
 }
 return raw;
 }
 ci++; // skip opening quote
 String result = "";
 bool escape = false;
 while (ci < (int)json.length()) {
 char c = json[ci++];
 if (escape) {
 if (c == '"') result += '"';
 else if (c == '\\') result += '\\';
 else if (c == 'n') result += '\n';
 else if (c == 'r') result += '\r';
 else if (c == 't') result += '\t';
 else { result += '\\'; result += c; }
 escape = false;
 } else {
 if (c == '\\') escape = true;
 else if (c == '"') break; // closing quote
 else result += c;
 }
 }
 return result;
}

static String jsonGet(const String& json, const String& key) {
 String v = jsonExtractStr(json, key);
 return v;
}

void webBegin();   // src/system/web.cpp — нове веб-меню і API
void initWebServer() {
 if (!LittleFS.begin(true)) Serial.println("[FS] LittleFS mount failed");
 webBegin();
}























static void tvb_setCarrier(uint32_t freq_hz) {
 if (freq_hz == 0) return;
 ledc_timer_config_t t = {};
 t.speed_mode = LEDC_LOW_SPEED_MODE;
 t.timer_num = LEDC_TIMER_0;
 t.duty_resolution = LEDC_TIMER_10_BIT;
 t.freq_hz = freq_hz;
 t.clk_cfg = LEDC_AUTO_CLK;
 ledc_timer_config(&t);
}

static void irReinit(uint8_t pin) {
 ledc_channel_config_t ch = {};
 ch.speed_mode = LEDC_LOW_SPEED_MODE;
 ch.channel = LEDC_CHANNEL_0;
 ch.timer_sel = LEDC_TIMER_0;
 ch.gpio_num = pin;
 ch.duty = 0; ch.hpoint = 0;
 ledc_channel_config(&ch);
 irPin = pin;
 saveSettings();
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

void tvb_xmitCodeElement(uint16_t ontime, uint16_t offtime, uint8_t PWM_code) {
 if (PWM_code) {
 irMark((uint32_t)ontime * 10);
 } else {
 ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
 ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
 digitalWrite(irPin, HIGH);
 delayMicroseconds((uint32_t)ontime * 10);
 digitalWrite(irPin, LOW);
 }
 irSpace((uint32_t)offtime * 10);
}

static uint8_t tvb_bitsleft_r = 0;
static uint8_t tvb_bits_r = 0;
static PGM_P tvb_code_ptr = nullptr;

static uint8_t tvb_read_bits(uint8_t count) {
 uint8_t tmp = 0;
 for (uint8_t i = 0; i < count; i++) {
 if (tvb_bitsleft_r == 0) {
 tvb_bits_r = pgm_read_byte(tvb_code_ptr++);
 tvb_bitsleft_r = 8;
 }
 tvb_bitsleft_r--;
 tmp |= (((tvb_bits_r >> tvb_bitsleft_r) & 1) << (count - 1 - i));
 }
 return tmp;
}

static void tvb_sendCode(const IrCode* code) {
 esp_task_wdt_reset();

 const uint8_t timer_val = code->timer_val;
 const uint8_t numpairs = code->numpairs;
 const uint8_t bitcompress = code->bitcompression;

 uint32_t freq_hz = (timer_val == 0) ? 0
 : (16000000UL / 8UL / ((uint32_t)timer_val + 1));

 const uint16_t* time_ptr = code->times;
 tvb_code_ptr = (PGM_P)code->codes;

 if (freq_hz > 0) tvb_setCarrier(freq_hz);

 tvb_bitsleft_r = 0;

 for (uint8_t k = 0; k < numpairs; k++) {
 uint16_t idx = (uint16_t)tvb_read_bits(bitcompress);
 uint16_t ontime = time_ptr[idx * 2];
 uint16_t offtime = time_ptr[idx * 2 + 1];
 tvb_xmitCodeElement(ontime, offtime, (freq_hz != 0));
 if ((k & 7) == 7) esp_task_wdt_reset();
 }

 tvb_bitsleft_r = 0;
 irSpace(0);
 if (builtinPin < 40 && !irD2Locked)
 digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW);
 esp_task_wdt_reset();
}

void irSendNEC(uint32_t code) {
 tvb_setCarrier(38000);
 irMark(9000); irSpace(4500);
 for (int i = 0; i < 32; i++) {
  irMark(560);
  irSpace((code >> i) & 1 ? 1690 : 560);
 }
 irMark(560); irSpace(8000);
 if(builtinPin<40 && !irD2Locked) digitalWrite(builtinPin, builtinLedEnabled?HIGH:LOW);
}

static void irSendRC5(uint32_t code, uint8_t bits) {
 tvb_setCarrier(36000);
 for (int i = bits - 1; i >= 0; i--) {
 bool b = (code >> i) & 1;
 if (b) { irMark(889); irSpace(889); }
 else { irSpace(889); irMark(889); }
 }
 irSpace(89000);
 if(builtinPin<40 && !irD2Locked) digitalWrite(builtinPin, builtinLedEnabled?HIGH:LOW);
}
static void irSendRC6(uint32_t code, uint8_t bits) {
 tvb_setCarrier(36000);
 irMark(2666); irSpace(889);
 for (int i = bits - 1; i >= 0; i--) {
 bool b = (code >> i) & 1;
 if (b) { irMark(444); irSpace(444); }
 else { irSpace(444); irMark(444); }
 }
 irSpace(89000);
 if(builtinPin<40 && !irD2Locked) digitalWrite(builtinPin, builtinLedEnabled?HIGH:LOW);
}
static void irSendSamsung(uint32_t code) {
 tvb_setCarrier(38000);
 irMark(4500); irSpace(4500);
 for (int i = 0; i < 32; i++) {
 irMark(560);
 irSpace((code >> i) & 1 ? 1690 : 560);
 }
 irMark(560); irSpace(40000);
 if(builtinPin<40 && !irD2Locked) digitalWrite(builtinPin, builtinLedEnabled?HIGH:LOW);
}
static void irSendSIRC(uint32_t code, uint8_t bits) {
 tvb_setCarrier(40000);
 irMark(2400); irSpace(600);
 for (int i = 0; i < bits; i++) {
 bool b = (code >> i) & 1;
 irMark(b ? 1200 : 600); irSpace(600);
 }
 irSpace(40000);
 if(builtinPin<40 && !irD2Locked) digitalWrite(builtinPin, builtinLedEnabled?HIGH:LOW);
}

// ── Нові ІЧ-екрани (system/ir.cpp) передають через те саме залізо, що й ТВ-вимикач ─────────────
// Несуча 36/38/40 кГц — апаратний LEDC (стабільна навіть під Wi-Fi, Bluetooth і звуком), а
// светодіод D2 повторює кожен імпульс (irMark/irSpace). Раніше ір.cpp модулював програмно —
// це ламалося, коли паралельно працювали Wi-Fi/BLE/звук, і пульт «не реагував».
void irTxBegin(uint32_t hz) {
 if (builtinPin < 40 && !irD2Locked && builtinPin != irPin) { ledcDetachPin(builtinPin); pinMode(builtinPin, OUTPUT); digitalWrite(builtinPin, LOW); }
 tvb_setCarrier(hz ? hz : 38000);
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
 if (toolMode == TOOL_LED2 || toolMode == TOOL_SERVO || toolMode == TOOL_LED) return;
 if (toolMode == TOOL_GPIO16 && extraPin == builtinPin) return;
 ledcDetachPin(builtinPin); pinMode(builtinPin, OUTPUT); digitalWrite(builtinPin, on ? HIGH : LOW);
}

// ── IR Receiver — один глобальний об'єкт, ніколи не видаляється ─────────────
// delete під час активного HW-переривання ESP32 = гарантований crash
// Тому: створюємо один раз, enableIRIn/disableIRIn для start/stop
static IRrecv irRxObj(IR_RX_PIN, 200, 15, true); // глобальний, фіксований
static decode_results irResults;
static bool irReceiverRunning = false;
static uint8_t irReceiverCurPin = IR_RX_PIN;

static void irReceiverStop() {
 if (irReceiverRunning) {
  irRxObj.disableIRIn();
  irReceiverRunning = false;
 }
}

// "Destroy" = просто stop; pin змінюється наступного разу при Start
// Реальне пересоздання об'єкту неможливе без reboot — тому просто stop
static void irReceiverDestroy() {
 irReceiverStop();
 // pin буде оновлено при наступному irReceiverStart якщо irRxPin змінився
 // Фактична зміна піна набуде чинності після наступного enableIRIn
}

static void irReceiverStart() {
 // Якщо пін змінився — disable, пауза, потім enable з новим піном
 if (irReceiverRunning && irReceiverCurPin != irRxPin) {
  irRxObj.disableIRIn();
  irReceiverRunning = false;
  delay(5);
 }
 if (!irReceiverRunning) {
  // IRrecv не має setPin — мусимо пересоздати об'єкт тільки якщо пін змінився
  // Робимо це через placement new — БЕЗ delete (деструктор тут безпечний бо IRIn вимкнений)
  if (irReceiverCurPin != irRxPin) {
   irReceiverCurPin = irRxPin;
   irRxObj.~IRrecv();
   new (&irRxObj) IRrecv(irRxPin, 200, 15, true);
  }
  irRxObj.enableIRIn();
  irReceiverRunning = true;
 }
}


bool gpio16State = false;
int servoAngle = 90;

static bool servoInited = false;
static uint8_t servoPin = 255; // 255 = не ініціалізовано

void servoInit(uint8_t pin) {
 if (servoInited && servoPin == pin) return;
 if (servoInited && servoPin != pin) {
 ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
 if (servoPin < 40) pinMode(servoPin, INPUT);
 }
 servoPin = pin;
 servoInited = false;
 
 ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
 
 pinMode(pin, OUTPUT);
 
 ledc_timer_config_t t = {};
 t.speed_mode = LEDC_LOW_SPEED_MODE;
 t.timer_num = LEDC_TIMER_1;
 #if defined(BOARD_ULTRA)
 t.duty_resolution = LEDC_TIMER_14_BIT; // на S3 максимум 14 біт
 #else
 t.duty_resolution = LEDC_TIMER_16_BIT; // 65535 steps
 #endif
 t.freq_hz = 50; // 50 Hz = 20ms period
 t.clk_cfg = LEDC_AUTO_CLK;
 esp_err_t err = ledc_timer_config(&t);
 if (err != ESP_OK) return;
 
 ledc_channel_config_t ch = {};
 ch.speed_mode = LEDC_LOW_SPEED_MODE;
 ch.channel = LEDC_CHANNEL_1;
 ch.timer_sel = LEDC_TIMER_1;
 ch.gpio_num = pin;
 ch.duty = 0;
 ch.hpoint = 0;
 err = ledc_channel_config(&ch);
 if (err != ESP_OK) return;
 
 servoInited = true;
}

void servoWrite(int angle) {
 servoInit(servoGpio);
 if (!servoInited) return;
 angle = constrain(angle, 0, 180);
 uint32_t us = (uint32_t)map(angle, 0, 180, 500, 2500);
 #if defined(BOARD_ULTRA)
 uint32_t duty = (uint32_t)(us * 16383UL / 20000UL);
 #else
 uint32_t duty = (uint32_t)(us * 65535UL / 20000UL);
 #endif
 ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, duty);
 ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

void servoDetach() {
 if (servoInited) {
 ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
 servoInited = false;
 servoPin = 255;
 }
}

static char irFiles[20][32];
static uint8_t irFileCnt = 0;

// ── IR RX defines ─────────────────────────────────────────────────────────────
#define IR_RX_MAX_PULSES 200

// Отримати наступний номер для signal*.ir
static int irCaptureNextIdx() {
 int maxN = 0;
 File root = LittleFS.open("/ir");
 if (!root) { LittleFS.mkdir("/ir"); root = LittleFS.open("/ir"); }
 if (!root) return 1;
 File f = root.openNextFile();
 while (f) {
  String n = String(f.name());
  if (n.endsWith(".ir")) {
   n.replace("signal",""); n.replace(".ir","");
   int v = n.toInt();
   if (v > maxN) maxN = v;
  }
  f = root.openNextFile();
 }
 root.close();
 return maxN + 1;
}

// Зберегти RAW сигнал у Flipper Zero форматі з кастомним ім'ям
static bool irSaveNamed(const decode_results* res, const char* name) {
 LittleFS.mkdir("/ir");
 char path[48]; snprintf(path, sizeof(path), "/ir/%s.ir", name);
 if (LittleFS.exists(path)) {
  for (int i = 2; i < 100; i++) {
   snprintf(path, sizeof(path), "/ir/%s_%d.ir", name, i);
   if (!LittleFS.exists(path)) break;
  }
 }
 File f = LittleFS.open(path, "w");
 if (!f) return false;

 f.println("Filetype: IR signals file");
 f.println("Version: 1");

 // Зберігаємо decoded info як коментар — для діагностики
 if (res->decode_type != decode_type_t::UNKNOWN) {
  String proto = typeToString(res->decode_type, res->repeat);
  char cmt[48]; snprintf(cmt, sizeof(cmt), "# proto:%s val:0x%08lX",
   proto.c_str(), (unsigned long)res->value);
  f.println(cmt);
 }
 f.println("#");
 f.print("name: "); f.println(name);

 // Завжди зберігаємо як RAW — точне відтворення 1 в 1
 f.println("type: raw");
 // Частота: IRremoteESP8266 не вимірює несучу — ставимо 38000 (стандарт)
 // Для LED стрічок з нестандартною частотою це не критично —
 // головне точні тайминги, а не несуча (приймачі їх ігнорують)
 f.println("frequency: 38000");
 f.println("duty_cycle: 0.330000");

 // resultToRawArray повертає тайминги в мкс, mark/space почергово
 uint16_t len = getCorrectedRawLength(res);
 uint16_t* raw = resultToRawArray(res);
 if (!raw) { f.close(); return false; }

 f.print("data:");
 for (uint16_t i = 0; i < len; i++) {
  f.print(' ');
  f.print((uint32_t)raw[i]); // uint32 щоб не обрізати великі паузи
 }
 f.println();
 delete[] raw;
 f.close();
 return true;
}

// Протокол як рядок (коротко)
static String irProtoShort(const decode_results* res) {
 if (res->decode_type == decode_type_t::UNKNOWN) return "RAW";
 String s = typeToString(res->decode_type, res->repeat);
 if (s.length() > 10) s = s.substring(0, 10);
 return s;
}

// ── IR RX — ловить сигнал, показує протокол і код ────────────────────────────

ToolMode toolMode = TOOL_MENU;

// ── IR RX — рахує сигнали, при кожному новому показує код ───────────────────
void drawTvKillerScreen(int idx, int total, bool running, bool paused);
void drawGpioScreen(int pin, bool high);
void drawServoScreen(int pin, int angle);
void drawLedToolScreen(bool on, const char* effect, int idx, int count, const char* d2, int d2idx, int d2count, uint32_t color);
void drawLedStripCount(int n);
void drawLedStripFx(const char* fx, int idx, int cnt, int brightPct, int n);
void drawMelodyScreen(const char* name, int idx, int cnt, bool playing, int vol, float progress);

void handleIrRx() {
 static unsigned long lk = 0;
 static String proto = "", line1 = "", line2 = "", line3 = "";
 static uint16_t sigCount = 0;
 static bool pinSelMode = false;
 static uint8_t rxPinSel = 0; // 0=34, 1=5
 unsigned long now = millis();

 // ── вибір піна: LEFT+RIGHT ────────────────────────────────────────────────
 if (btn(BTN_LEFT) && btn(BTN_RIGHT) && now - lk > 300) {
  pinSelMode = true;
  rxPinSel = (irRxPin == 34) ? 0 : 1;
  lk = now;
 }
 if (pinSelMode) {
  if (btn(BTN_LEFT)  && now - lk > 200) { rxPinSel = (rxPinSel+1)%2; lk = now; }
  if (btn(BTN_RIGHT) && now - lk > 200) { rxPinSel = (rxPinSel+1)%2; lk = now; }
  if (btn(BTN_A)     && now - lk > 200) {
   uint8_t newPin = (rxPinSel == 0) ? 34 : 5;
   if (newPin != irRxPin) { irRxPin = newPin; irReceiverDestroy(); sigCount = 0; proto=""; line1=""; line2=""; line3=""; }
   pinSelMode = false; lk = now; delay(150); return;
  }
  if (btn(BTN_B) && now - lk > 200) { pinSelMode = false; lk = now; delay(150); return; }
  // draw pin select
  u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(20, 8, "IR RX PIN"); u8g2.drawHLine(0, 10, 128);
  const char* opts[2] = {"GPIO 34", "GPIO 5"};
  for (uint8_t i = 0; i < 2; i++) {
   int y = 28 + i*16;
   if (i == rxPinSel) { u8g2.drawBox(10,y-9,108,11); u8g2.setDrawColor(0); }
   u8g2.drawStr(14, y, opts[i]);
   u8g2.setDrawColor(1);
   if ((i==0 && irRxPin==34)||(i==1 && irRxPin==5)) u8g2.drawStr(90, y, "<cur");
  }
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(0,63,"A:ok  B:cancel  </>:sel");
  u8g2.sendBuffer(); return;
 }

 irReceiverStart();

 if (btn(BTN_B) && now - lk > 200) {
  irReceiverDestroy(); sigCount = 0; proto=""; line1=""; line2=""; line3="";
  toolMode = TOOL_MENU; lk = now; delay(150); return;
 }

 if (irRxObj.decode(&irResults)) {
  // Ігноруємо repeat-коди (утримання кнопки) і занадто короткі RAW
  bool isRepeat = irResults.repeat;
  bool isTooShort = (irResults.decode_type == decode_type_t::UNKNOWN &&
                     getCorrectedRawLength(&irResults) < 10);
  if (!isRepeat && !isTooShort) {
   sigCount++;
   proto = irProtoShort(&irResults);
   if (irResults.decode_type != decode_type_t::UNKNOWN) {
    char v[24]; snprintf(v, sizeof(v), "Val: 0x%08lX", (unsigned long)irResults.value);
    char a[24]; snprintf(a, sizeof(a), "Adr: 0x%04X",  (unsigned)irResults.address);
    char c[24]; snprintf(c, sizeof(c), "Cmd: 0x%04X",  (unsigned)irResults.command);
    line1 = v; line2 = a; line3 = c;
   } else {
    uint16_t len = getCorrectedRawLength(&irResults);
    char b[24]; snprintf(b, sizeof(b), "RAW %u pulses", len);
    line1 = b; line2 = ""; line3 = "";
   }
  }
  irRxObj.resume();
 }

 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(22, 8, "IR RECEIVER"); u8g2.drawHLine(0, 10, 128);

 // рядок пін + лічильник
 char pinBuf[22]; snprintf(pinBuf, sizeof(pinBuf), "Pin:%d  Got:%u", irRxPin, sigCount);
 u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 18, pinBuf);

 if (sigCount == 0) {
  static uint8_t dot = 0; static unsigned long dotT = 0;
  if (now - dotT > 350) { dot = (dot+1)%4; dotT = now; }
  char wb[16]; sprintf(wb, "Waiting%.*s", dot, "..."); u8g2.drawStr(18, 36, wb);
 } else {
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(4, 30, proto.c_str());
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 40, line1.c_str());
  if (line2.length()) u8g2.drawStr(2, 49, line2.c_str());
  if (line3.length()) u8g2.drawStr(2, 58, line3.c_str());
 }
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(2, 63, "B:back  L+R:pin");
 drawBattery(); u8g2.sendBuffer();
}

// ── IR COPY — ловить один сигнал, зберігає у Flipper Zero форматі /ir/<name>.ir
void handleIrCopy() {
 // Стани: 0=чекаємо 1=зловили(Catched!) 2=вводимо ім'я 3=збережено/помилка
 static uint8_t  st    = 0;
 static bool     saveOk = false;
 static char     nm[24] = "";
 static uint8_t  nmLen  = 0;
 static char     curCh  = 'a';
 static String   proto  = "", info = "";
 static unsigned long lk = 0;
 static unsigned long navLk = 0;
 static bool pinSelMode = false;
 static uint8_t rxPinSel = 0;
 unsigned long now = millis();

 // ── вибір піна: LEFT+RIGHT (тільки зі стану 0) ───────────────────────────
 if (st == 0 && !pinSelMode && btn(BTN_LEFT) && btn(BTN_RIGHT) && now - lk > 300) {
  pinSelMode = true; rxPinSel = (irRxPin == 34) ? 0 : 1; lk = now;
 }
 if (pinSelMode) {
  if (btn(BTN_LEFT)  && now - lk > 200) { rxPinSel = (rxPinSel+1)%2; lk = now; }
  if (btn(BTN_RIGHT) && now - lk > 200) { rxPinSel = (rxPinSel+1)%2; lk = now; }
  if (btn(BTN_A)     && now - lk > 200) {
   uint8_t newPin = (rxPinSel == 0) ? 34 : 5;
   if (newPin != irRxPin) { irRxPin = newPin; irReceiverDestroy(); }
   pinSelMode = false; lk = now; delay(150); return;
  }
  if (btn(BTN_B) && now - lk > 200) { pinSelMode = false; lk = now; delay(150); return; }
  u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(20, 8, "IR RX PIN"); u8g2.drawHLine(0, 10, 128);
  const char* opts[2] = {"GPIO 34", "GPIO 5"};
  for (uint8_t i = 0; i < 2; i++) {
   int y = 28 + i*16;
   if (i == rxPinSel) { u8g2.drawBox(10,y-9,108,11); u8g2.setDrawColor(0); }
   u8g2.drawStr(14, y, opts[i]);
   u8g2.setDrawColor(1);
   if ((i==0&&irRxPin==34)||(i==1&&irRxPin==5)) u8g2.drawStr(90, y, "<cur");
  }
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(0,63,"A:ok  B:cancel  </>:sel");
  u8g2.sendBuffer(); return;
 }

 irReceiverStart();

 // B = вихід або скасування введення
 if (btn(BTN_B) && now - lk > 200) {
  if (st == 2) { st = 1; lk = now; delay(120); return; }
  st = 0; irReceiverDestroy();
  toolMode = TOOL_MENU; lk = now; delay(150); return;
 }

 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(37, 8, "IR COPY"); u8g2.drawHLine(0, 10, 128);

 // ── State 0: чекаємо сигнал ──────────────────────────────────────────────
 if (st == 0) {
  static uint8_t dot = 0; static unsigned long dotT = 0;
  if (now - dotT > 350) { dot = (dot+1)%4; dotT = now; }
  char wb[20]; sprintf(wb, "Waiting%.*s", dot, "..."); u8g2.drawStr(18, 28, wb);
  char pb[16]; snprintf(pb, sizeof(pb), "Pin: GPIO %d", irRxPin);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(18, 40, pb);
  u8g2.drawStr(0, 63, "B:back  L+R:pin");
  u8g2.sendBuffer();

  if (irRxObj.decode(&irResults)) {
   // Ігноруємо repeat та noise (занадто короткий RAW)
   bool isRepeat = irResults.repeat;
   uint16_t rawLen = getCorrectedRawLength(&irResults);
   bool isTooShort = (irResults.decode_type == decode_type_t::UNKNOWN && rawLen < 10);
   if (isRepeat || isTooShort) { irRxObj.resume(); return; }

   proto = irProtoShort(&irResults);
   if (irResults.decode_type != decode_type_t::UNKNOWN) {
    char v[32]; snprintf(v, sizeof(v), "0x%08lX", (unsigned long)irResults.value);
    info = v;
   } else {
    char b[24]; snprintf(b, sizeof(b), "%u pulses", rawLen);
    info = b;
   }
   // авто-ім'я
   int ni = irCaptureNextIdx();
   snprintf(nm, sizeof(nm), "signal%d", ni);
   nmLen = strlen(nm); curCh = nm[nmLen-1];
   st = 1; lk = millis();
  }
  return;
 }

 // ── State 1: зловили — показуємо код і "Catched!" ─────────────────────────
 if (st == 1) {
  u8g2.setFont(u8g2_font_6x10_tf); u8g2.drawStr(4, 22, "Catched!");
  u8g2.setFont(u8g2_font_5x7_tf);  u8g2.drawStr(4, 34, proto.c_str());
  u8g2.setFont(u8g2_font_4x6_tf);  u8g2.drawStr(4, 44, info.c_str());
  u8g2.drawStr(4, 54, "A:save  B:back");
  u8g2.drawStr(4, 63, "UP:try again");
  u8g2.sendBuffer();
  if (btn(BTN_A)  && now - lk > 250) { st = 2; lk = now; delay(100); return; }
  if (btn(BTN_UP) && now - lk > 250) { st = 0; irRxObj.resume(); lk = now; delay(100); return; }
  return;
 }

 // ── State 2: введення імені ───────────────────────────────────────────────
 if (st == 2) {
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(14, 20, "File name:");
  u8g2.drawRFrame(4, 24, 120, 14, 2);
  char disp[26]; snprintf(disp, sizeof(disp), "%s_", nm); u8g2.drawStr(8, 34, disp);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 50, "UP/DN:char  RT:add  LT:del");
  u8g2.drawStr(2, 60, "A:save  B:cancel");
  u8g2.sendBuffer();

  if (btn(BTN_UP) && now - navLk > 130) {
   if      (curCh=='z') curCh='0'; else if (curCh=='9') curCh='A';
   else if (curCh=='Z') curCh='a'; else curCh++;
   if (nmLen > 0) { nm[nmLen-1] = curCh; nm[nmLen] = 0; }
   navLk = now;
  }
  if (btn(BTN_DOWN) && now - navLk > 130) {
   if      (curCh=='a') curCh='Z'; else if (curCh=='A') curCh='9';
   else if (curCh=='0') curCh='z'; else curCh--;
   if (nmLen > 0) { nm[nmLen-1] = curCh; nm[nmLen] = 0; }
   navLk = now;
  }
  if (btn(BTN_RIGHT) && now - navLk > 180) {
   if (nmLen < 22) { nm[nmLen++] = 'a'; nm[nmLen] = 0; curCh = 'a'; }
   navLk = now;
  }
  if (btn(BTN_LEFT) && now - navLk > 180) {
   if (nmLen > 1) { nmLen--; nm[nmLen] = 0; curCh = nm[nmLen-1]; }
   navLk = now;
  }
  if (btn(BTN_A) && now - lk > 300) {
   saveOk = irSaveNamed(&irResults, nm);
   irReceiverStop(); st = 3; lk = now; delay(100);
  }
  return;
 }

 // ── State 3: результат ────────────────────────────────────────────────────
 if (st == 3) {
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(saveOk ? 28 : 14, 28, saveOk ? "Saved!" : "Save error!");
  u8g2.setFont(u8g2_font_4x6_tf);
  if (saveOk) { char nb[32]; snprintf(nb,sizeof(nb),"/ir/%s.ir",nm); u8g2.drawStr(4,42,nb); }
  u8g2.sendBuffer();
  if (now - lk > 2500 || (btn(BTN_A) && now - lk > 400)) {
   st = 0; irReceiverDestroy(); lk = now;
  }
 }
}

void irBuildFileList() {
 irFileCnt = 0;
 LittleFS.mkdir("/ir");
 File root = LittleFS.open("/ir");
 if (!root) return;
 File f = root.openNextFile();
 while (f && irFileCnt < 20) {
  String n = String(f.name());
  if (n.endsWith(".ir") || n.endsWith(".IR")) {
   n.toCharArray(irFiles[irFileCnt++], 32);
  }
  f = root.openNextFile();
 }
 root.close();
}


int toolsMenuIdx = 0;
float toolsMenuPos = 0;

static int toolsSection = -1; // -1 = рівень1, 0=IR, 1=OTHER, 2=NRF24(входимо напряму), 3=IR RX підменю
static int toolsSec1Idx = 0; // курсор рівня 1
static float toolsSec1Pos = 0.0f;

static int toolsSub0Idx = 0; // курсор підменю IR
static float toolsSub0Pos = 0.0f;
static int toolsSub1Idx = 0; // курсор підменю OTHER
static float toolsSub1Pos = 0.0f;
static int toolsIrRxIdx = 0; // курсор підменю IR RX
static float toolsIrRxPos = 0.0f;

void drawToolsMenu() {
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);

 if(toolsSection == -1) {
 u8g2.drawStr(47, 8, "TOOLS");
 u8g2.drawHLine(0, 10, 128);

 const char* secs[] = {"IR", "OTHER", "NRF24"};
 toolsSec1Pos += (toolsSec1Idx - toolsSec1Pos) * 0.3f;
 for(int i = 0; i < 3; i++) {
 int y = 26 + i * 15;
 u8g2.drawStr(18, y, secs[i]);
 }
 int cy = 26 + (int)(toolsSec1Pos * 15);
 u8g2.drawRFrame(7, cy - 8, 110, 11, 3);

 } else if(toolsSection == 0) {
 u8g2.drawStr(54, 8, "IR");
 u8g2.drawHLine(0, 10, 128);

 const char* items[] = {"TV KILLER", "IR TEST", "IR FILES", "IR RX"};
 const int IR_CNT = 4;
 toolsSub0Pos += (toolsSub0Idx - toolsSub0Pos) * 0.3f;
 static float sub0PageOff = 0;
 int sub0Page = (toolsSub0Idx / 4) * 4;
 sub0PageOff += (sub0Page - sub0PageOff) * 0.25f;
 u8g2.setClipWindow(0, 11, 127, 63);
 for(int i = 0; i < IR_CNT; i++) {
  int y = 24 + (int)((i - sub0PageOff) * 12.0f);
  if(y < 11 || y > 63) continue;
  u8g2.drawStr(18, y, items[i]);
 }
 int cy = 24 + (int)((toolsSub0Pos - sub0PageOff) * 12.0f);
 u8g2.drawRFrame(7, cy - 8, 110, 11, 3);
 u8g2.setMaxClipWindow();

 } else if(toolsSection == 3) {
 // IR RX підменю
 u8g2.drawStr(43, 8, "IR RX");
 u8g2.drawHLine(0, 10, 128);

 const char* rxItems[] = {"IR COPY", "IR RX TEST"};
 const int RX_CNT = 2;
 toolsIrRxPos += (toolsIrRxIdx - toolsIrRxPos) * 0.3f;
 u8g2.setClipWindow(0, 11, 127, 63);
 for(int i = 0; i < RX_CNT; i++) {
  int y = 28 + i * 16;
  u8g2.drawStr(18, y, rxItems[i]);
 }
 int rcy = 28 + (int)(toolsIrRxPos * 16.0f);
 u8g2.drawRFrame(7, rcy - 8, 110, 11, 3);
 u8g2.setMaxClipWindow();

 } else if(toolsSection == 1) {
 u8g2.drawStr(43, 8, "OTHER");
 u8g2.drawHLine(0, 10, 128);

 const char* items[] = {"GPIO", "SERVO", "LED", "LED STRIP", "BUZZER"};
 const int CNT = 5;
 const int PER_PAGE = 4;
 toolsSub1Pos += (toolsSub1Idx - toolsSub1Pos) * 0.25f;
 static float t1PageOff = 0;
 int t1Page = (toolsSub1Idx / 4) * 4;
 t1PageOff += (t1Page - t1PageOff) * 0.18f;
 u8g2.setClipWindow(0, 11, 127, 63);
 for(int i = 0; i < CNT; i++) {
  int y = 22 + (int)((i - t1PageOff) * 13.0f);
  if(y < 11 || y > 63) continue;
  u8g2.drawStr(18, y, items[i]);
 }
 int cy = 22 + (int)((toolsSub1Pos - t1PageOff) * 13.0f);
 u8g2.drawRFrame(7, cy - 8, 110, 11, 3);
 u8g2.setMaxClipWindow();
 u8g2.setFont(u8g2_font_4x6_tf);
 }

 drawBattery();
 u8g2.sendBuffer();
}

void handleToolsMenu() {
 unsigned long now = millis();

 if(toolsSection == -1) {
 if(btn(BTN_UP) && now-lastMenuPress>MENU_DEBOUNCE) { toolsSec1Idx=(toolsSec1Idx-1+3)%3; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_DOWN) && now-lastMenuPress>MENU_DEBOUNCE) { toolsSec1Idx=(toolsSec1Idx+1)%3; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_A) && now-lastMenuPress>200) {
  if(toolsSec1Idx == 2) { toolMode = TOOL_NRF24; }
  else { toolsSection = toolsSec1Idx; }
  menuSelectBeep(); vibroMenu(30); lastMenuPress=now; delay(150);
 }
 if(btn(BTN_B) && now-lastMenuPress>150) {
  currentMode=MODE_OTHER; toolMode=TOOL_MENU;
  toolsSection=-1; otherMenuIndex=8; otherMenuPos=8;
  menuBackBeep(); vibroMenu(20); lastMenuPress=now; delay(100);
 }

 } else if(toolsSection == 0) {
 const int IR_CNT = 4;
 if(btn(BTN_UP) && now-lastMenuPress>MENU_DEBOUNCE) { toolsSub0Idx=(toolsSub0Idx-1+IR_CNT)%IR_CNT; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_DOWN) && now-lastMenuPress>MENU_DEBOUNCE) { toolsSub0Idx=(toolsSub0Idx+1)%IR_CNT; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_A) && now-lastMenuPress>200) {
  if (toolsSub0Idx==0) toolMode=TOOL_TV_KILLER;
  else if(toolsSub0Idx==1) toolMode=TOOL_IR_BLINK;
  else if(toolsSub0Idx==2) { irBuildFileList(); toolMode=TOOL_IR_FILES; }
  else if(toolsSub0Idx==3) { toolsSection=3; toolsIrRxIdx=0; toolsIrRxPos=0; }
  menuSelectBeep(); vibroMenu(30); lastMenuPress=now; delay(150);
 }
 if(btn(BTN_B) && now-lastMenuPress>150) {
  toolsSection=-1; menuBackBeep(); vibroMenu(20); lastMenuPress=now; delay(300);
 }

 } else if(toolsSection == 3) {
 const int RX_CNT = 2;
 if(btn(BTN_UP) && now-lastMenuPress>MENU_DEBOUNCE) { toolsIrRxIdx=(toolsIrRxIdx-1+RX_CNT)%RX_CNT; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_DOWN) && now-lastMenuPress>MENU_DEBOUNCE) { toolsIrRxIdx=(toolsIrRxIdx+1)%RX_CNT; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_A) && now-lastMenuPress>200) {
  menuSelectBeep();
  unsigned long devT = millis();
  while(millis()-devT < 2500) {
   u8g2.clearBuffer();
   u8g2.setFont(u8g2_font_5x7_tf);
   const char* title = (toolsIrRxIdx==0) ? "IR COPY" : "IR RX TEST";
   int tw = u8g2.getStrWidth(title);
   u8g2.drawStr((128-tw)/2, 8, title);
   u8g2.drawHLine(0, 10, 128);
   u8g2.setFont(u8g2_font_4x6_tf);
   const char* l1 = "In development...";
   const char* l2 = "Coming soon";
   u8g2.drawStr((128-u8g2.getStrWidth(l1))/2, 33, l1);
   u8g2.drawStr((128-u8g2.getStrWidth(l2))/2, 43, l2);
   drawBattery(); u8g2.sendBuffer();
   esp_task_wdt_reset(); delay(20);
   if(btn(BTN_B)||btn(BTN_A)) break;
  }
  lastMenuPress=millis();
 }
 if(btn(BTN_B) && now-lastMenuPress>150) {
  toolsSection=0; menuBackBeep(); vibroMenu(20); lastMenuPress=now; delay(200);
 }

 } else if(toolsSection == 1) {
 if(btn(BTN_UP) && now-lastMenuPress>MENU_DEBOUNCE) { toolsSub1Idx=(toolsSub1Idx-1+5)%5; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_DOWN) && now-lastMenuPress>MENU_DEBOUNCE) { toolsSub1Idx=(toolsSub1Idx+1)%5; menuNavBeep(); vibroMenu(15); lastMenuPress=now; }
 if(btn(BTN_A) && now-lastMenuPress>200) {
  if (toolsSub1Idx==0) toolMode=TOOL_GPIO16;
  else if(toolsSub1Idx==1) toolMode=TOOL_SERVO;
  else if(toolsSub1Idx==2) toolMode=TOOL_LED;
  else if(toolsSub1Idx==3) toolMode=TOOL_LED2;
  else if(toolsSub1Idx==4) toolMode=TOOL_BUZZER;
  menuSelectBeep(); vibroMenu(30); lastMenuPress=now; delay(150);
 }
 if(btn(BTN_B) && now-lastMenuPress>150) {
  toolsSection=-1; menuBackBeep(); vibroMenu(20); lastMenuPress=now; delay(300);
 }
 }

 drawToolsMenu();
}

static bool handleIrPinSelect(ToolMode returnMode); // forward declaration
void handleTvKiller() {
 esp_task_wdt_reset();
 servoDetach();
 static uint16_t codeIdx = 0;
 static bool paused = false;
 static bool running = false;
 static unsigned long bHoldStart = 0;
 static unsigned long lastDraw = 0;

 static bool prevLedEnabled = true;
 static bool prevBuiltinLed = true;

 unsigned long now = millis();

 if (!running && btn(BTN_LEFT) && btn(BTN_RIGHT)) {
 handleIrPinSelect(TOOL_TV_KILLER);
 delay(200); return;
 }

 static unsigned long lastAPress = 0;
 if (btn(BTN_A) && now - lastAPress > 300) {
 if (!running) {
 running = true; paused = false; codeIdx = 0;
 prevLedEnabled = ledEnabled;
 prevBuiltinLed = builtinLedEnabled;
 } else {
 paused = !paused;
 if (!paused) { // другий раз A = стоп
 running = false; irSpace(0);
 ledEnabled = prevLedEnabled;
 builtinLedEnabled = prevBuiltinLed;
 resetLed();
 }
 }
 lastAPress = now;
 }

 if (btn(BTN_B) && now - bHoldStart > 400) {
 irSpace(0);
 toolMode = TOOL_MENU;
 ledEnabled = prevLedEnabled;
 builtinLedEnabled = prevBuiltinLed;
 resetLed();
 codeIdx = 0; paused = false; running = false;
 bHoldStart = now; delay(400); return;
 }

#if CFG_USE_NEOPIXEL
 if (running && !paused) {
 ledEffectCyan();
 } else if (running && paused) {
 ledEffectPulse(43690); // синій пульс на паузі
 }
#endif

 if (now - lastDraw > 40) {
 lastDraw = now;
 drawTvKillerScreen(codeIdx, (int)num_EUcodes + (int)num_NAcodes, running, paused);
 }

 if (running && !paused) {
 int total = (int)num_EUcodes + (int)num_NAcodes;
 if (codeIdx < total) {
 const IrCode* code;
 if (codeIdx < (int)num_EUcodes) {
 code = EUpowerCodes[codeIdx];
 } else {
 code = NApowerCodes[codeIdx - num_EUcodes];
 }
 tvb_sendCode(code);
 codeIdx++;
 unsigned long pauseT = millis();
 while (millis() - pauseT < 40) {
 ledEffectCyan();
 yield();
 }
 } else {
 running = false;
 ledEnabled = prevLedEnabled;
 builtinLedEnabled = prevBuiltinLed;
 codeIdx = 0;
 for (int f = 0; f < 8; f++) {
#if CFG_USE_NEOPIXEL
 setLed(0, 150, 200); delay(30);
 setLed(0, 0, 0);
#endif
 esp_task_wdt_reset();
 delay(180);
 }
 resetLed();
 }
 }
}

static const uint8_t IR_PIN_OPTIONS[] = {33, 2, 5};
static const uint8_t IR_PIN_OPT_COUNT = 3;

static bool handleIrPinSelect(ToolMode returnMode) {
 if (!(btn(BTN_LEFT) && btn(BTN_RIGHT))) return false;

 static unsigned long lk = 0;
 uint8_t sel = 0;
 for (uint8_t i = 0; i < IR_PIN_OPT_COUNT; i++)
 if (IR_PIN_OPTIONS[i] == irPin) { sel = i; break; }

 delay(200); // debounce входу
 while (true) {
 unsigned long now = millis();
 if (btn(BTN_LEFT) && now - lk > 200) { sel = (sel + IR_PIN_OPT_COUNT - 1) % IR_PIN_OPT_COUNT; lk = now; }
 if (btn(BTN_RIGHT) && now - lk > 200) { sel = (sel + 1) % IR_PIN_OPT_COUNT; lk = now; }
 if (btn(BTN_A) && now - lk > 200) {
 irReinit(IR_PIN_OPTIONS[sel]);
 delay(150); return true;
 }
 if (btn(BTN_B) && now - lk > 200) { delay(150); return true; }

 u8g2.clearBuffer();
 u8g2.drawBox(0,0,128,10); u8g2.setDrawColor(0);
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(15,8,"IR PIN SELECT");
 u8g2.setDrawColor(1);

 u8g2.setFont(u8g2_font_6x10_tf);
 for (uint8_t i = 0; i < IR_PIN_OPT_COUNT; i++) {
 char buf[10]; sprintf(buf, "GPIO %d", IR_PIN_OPTIONS[i]);
 int y = 25 + i * 14;
 if (i == sel) {
 u8g2.drawBox(10, y-9, 108, 12);
 u8g2.setDrawColor(0);
 }
 u8g2.drawStr(14, y, buf);
 u8g2.setDrawColor(1);
 if (IR_PIN_OPTIONS[i] == irPin) u8g2.drawStr(90, y, "<cur");
 }
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(0,63,"A:ok B:cancel </>:sel");
 u8g2.sendBuffer();
 delay(10);
 }
 return true;
}

void handleIrBlink() {
 static unsigned long lk = 0;
 static bool irOn = false;      // постійний режим
 static bool prevIrOn = false;
 unsigned long now = millis();

 // LEFT+RIGHT — вибір піна (як у TV KILLER)
 if (btn(BTN_LEFT) && btn(BTN_RIGHT) && now - lk > 300) {
  if(irOn) { ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0); ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0); irOn=false; }
  handleIrPinSelect(TOOL_IR_BLINK);
  lk = now; delay(200); return;
 }

 // B — вихід
 if (btn(BTN_B) && now - lk > 150) {
  if(irOn) { ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0); ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0); irOn=false; }
  toolMode = TOOL_MENU; lk = now; delay(150); return;
 }

 // UP/DOWN — увімкнути/вимкнути постійне ІЧ
 if ((btn(BTN_UP) || btn(BTN_DOWN)) && now - lk > 200) {
  irOn = !irOn;
  irReinit(irPin);
  tvb_setCarrier(38000);
  if(irOn) {
   ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,341);
   ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
  } else {
   ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0);
   ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
  }
  lk = now;
 }

 // A — 5 коротких спалахів (38кГц)
 if (btn(BTN_A) && now - lk > 300) {
  if(irOn) { ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0); ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0); irOn=false; }
  irReinit(irPin);
  tvb_setCarrier(38000);
  for(int b = 0; b < 5; b++) {
   ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,341);
   ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
   delay(80);
   ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,0);
   ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
   delay(80);
  }
  lk = now;
 }

 // ── Draw ──────────────────────────────────────────────────────
 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(30, 8, "IR TEST TX");
 u8g2.drawHLine(0, 10, 128);
 u8g2.setFont(u8g2_font_4x6_tf);
 char pinBuf[20]; sprintf(pinBuf, "Pin: GPIO%d  38kHz", irPin);
 u8g2.drawStr(2, 22, pinBuf);
 // Статус постійного режиму
 if(irOn) {
  u8g2.drawStr(2, 33, "Mode: CONTINUOUS ON");
  // Мигаючий індикатор
  if((now/300)%2) u8g2.drawBox(112,26,8,8);
 } else {
  u8g2.drawStr(2, 33, "Mode: OFF");
 }
 u8g2.drawStr(2, 50, "A:blink x5");
 u8g2.drawStr(2, 58, "^v:continuous  B:back");
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(90, 58, "L+R:pin");
 drawBattery();
 u8g2.sendBuffer();
}
void handleIrFiles() {
 static unsigned long lk = 0;
 unsigned long now = millis();

 // ── Заглушка: In development ──────────────────────────────────────────────
 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_tf);
 const char* title = "IR FILES";
 int tw = u8g2.getStrWidth(title);
 u8g2.drawStr((128-tw)/2, 8, title);
 u8g2.drawHLine(0, 10, 128);
 u8g2.setFont(u8g2_font_4x6_tf);
 const char* l1 = "In development...";
 const char* l2 = "Coming soon";
 int w1 = u8g2.getStrWidth(l1);
 int w2 = u8g2.getStrWidth(l2);
 u8g2.drawStr((128-w1)/2, 33, l1);
 u8g2.drawStr((128-w2)/2, 43, l2);
 u8g2.drawStr(2, 63, "B: back");
 drawBattery(); u8g2.sendBuffer();

 if (btn(BTN_B) && now - lk > 150) { toolMode = TOOL_MENU; lk = now; delay(120); }
}


void handleGpio16Tool() {
 static unsigned long lk = 0;
 unsigned long now = millis();

 static const uint8_t GPIO_PINS[] = {2, 5};
 #define TOOLS_GPIO_PIN_COUNT 2
 static int gpioSelIdx = 1; // default: 5

 // Якщо вибраний пін = D2 → блокуємо ефект D2
 if (extraPin == builtinPin) irD2Locked = true;
 else irD2Locked = false;

 if(btn(BTN_LEFT) && now-lk > 200) {
 gpio16State = false; digitalWrite(extraPin, LOW);
 gpioSelIdx = (gpioSelIdx - 1 + TOOLS_GPIO_PIN_COUNT) % TOOLS_GPIO_PIN_COUNT;
 extraPin = GPIO_PINS[gpioSelIdx];
 if (extraPin == builtinPin) irD2Locked = true; else irD2Locked = false;
 pinMode(extraPin, OUTPUT); digitalWrite(extraPin, LOW);
 lk = now;
 }
 if(btn(BTN_RIGHT) && now-lk > 200) {
 gpio16State = false; digitalWrite(extraPin, LOW);
 gpioSelIdx = (gpioSelIdx + 1) % TOOLS_GPIO_PIN_COUNT;
 extraPin = GPIO_PINS[gpioSelIdx];
 if (extraPin == builtinPin) irD2Locked = true; else irD2Locked = false;
 pinMode(extraPin, OUTPUT); digitalWrite(extraPin, LOW);
 lk = now;
 }
 if(btn(BTN_A) && now-lk > 200) {
 gpio16State = !gpio16State;
 digitalWrite(extraPin, gpio16State ? HIGH : LOW);
 lk = now;
 }
 if(btn(BTN_B) && now-lk > 150) {
 gpio16State = false; digitalWrite(extraPin, LOW);
 irD2Locked = false; // звільняємо пін
 toolMode = TOOL_MENU; lk = now; delay(400); return;
 }

 drawGpioScreen(extraPin, gpio16State);
}

void handleServoTool() {
 static unsigned long lk=0; unsigned long now=millis();
 static bool servoToolInited = false;

 if (!servoToolInited) {
 if (servoGpio == builtinPin && builtinPin < 40) {
 digitalWrite(builtinPin, LOW);
 pinMode(builtinPin, INPUT);
 }
 servoInit(servoGpio);
 servoWrite(servoAngle);
 servoToolInited = true;
 irD2Locked = true;
 }

 if(btn(BTN_LEFT)&&now-lk>80){ servoAngle=max(0,servoAngle-5); servoWrite(servoAngle); lk=now; }
 if(btn(BTN_RIGHT)&&now-lk>80){ servoAngle=min(180,servoAngle+5); servoWrite(servoAngle); lk=now; }
 if(btn(BTN_UP)&&now-lk>80){ servoAngle=min(180,servoAngle+1); servoWrite(servoAngle); lk=now; }
 if(btn(BTN_DOWN)&&now-lk>80){ servoAngle=max(0,servoAngle-1); servoWrite(servoAngle); lk=now; }
 if(btn(BTN_A)&&now-lk>200){ servoAngle=90; servoWrite(90); lk=now; }
 if(btn(BTN_B)&&now-lk>150){
 servoDetach(); // відключаємо PWM при виході — пін мовчить
 servoToolInited = false; irD2Locked = false; // скидаємо щоб наступного разу re-init
 if (servoGpio == builtinPin && builtinPin < 40) {
 pinMode(builtinPin, OUTPUT);
 digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW);
 }
 toolMode=TOOL_MENU; lk=now; delay(400); return;
 }
 drawServoScreen(servoGpio, servoAngle);
}

void handleLedTool() {
 static unsigned long lk = 0;
 unsigned long now = millis();

 static float wsFade = -1.0f; // -1 = не ініціалізовано
 static float wsTarget = 0.0f;
 static unsigned long wsFadeT = 0;
 if(wsFade < 0) { wsFade = ledEnabled ? (float)ledBrightness : 0.0f; wsTarget = wsFade; }

 uint8_t &d2Effect = d2EffectGlobal; // використовуємо глобальний стан
 const uint8_t D2_FX_COUNT = 8;
 static const char* D2_FX_NAMES[] = {"OFF","ON","BREATHE","BLINK","PULSE","SOS","HEART","FADE"};
 static unsigned long d2T = 0;
 static float d2Br = 0.0f;
 static uint8_t d2Phase = 0;
 static bool d2Inited = false;

 if(!d2Inited && builtinPin<40) {
 ledcSetup(3, 1000, 8);
 ledcAttachPin(builtinPin, 3);
 ledcWrite(3, builtinLedEnabled ? 255 : 0);
 d2Br = builtinLedEnabled ? 255.0f : 0.0f;
 d2Inited = true;
 }

 if(btn(BTN_LEFT) && now-lk>180) {
 ledColorIndex=(ledColorIndex-1+ledColorCount)%ledColorCount;
 wsTarget = ledEnabled ? (float)ledBrightness : 0.0f;
 userLedLocked = true; // тримати цей ефект скрізь
 saveSettings(); lk=now;
 }
 if(btn(BTN_RIGHT) && now-lk>180) {
 ledColorIndex=(ledColorIndex+1)%ledColorCount;
 wsTarget = ledEnabled ? (float)ledBrightness : 0.0f;
 userLedLocked = true; // тримати цей ефект скрізь
 saveSettings(); lk=now;
 }
 if(btn(BTN_A) && now-lk>200) {
 ledEnabled=!ledEnabled;
 wsTarget = ledEnabled ? (float)ledBrightness : 0.0f;
 saveSettings(); lk=now;
 }
 if(btn(BTN_UP) && now-lk>200) {
 d2Effect=(d2Effect+1)%D2_FX_COUNT;
 lk=now;
 }
 if(btn(BTN_DOWN) && now-lk>200) {
 d2Effect=(d2Effect-1+D2_FX_COUNT)%D2_FX_COUNT;
 lk=now;
 }
 if(btn(BTN_B) && now-lk>150) {
 d2Inited=false;
 // Відпускаємо LEDC — applyBuiltinLed() продовжить керувати D2 за d2EffectGlobal
 if(builtinPin<40) { ledcDetachPin(builtinPin); }
 strip.setBrightness(ledBrightness); strip.show();
 saveSettings();
 toolMode=TOOL_MENU; lk=now; delay(400); return;
 }

#if CFG_USE_NEOPIXEL
 if(now - wsFadeT >= 10) {
 wsFadeT = now;
 float step = 12.0f;
 if(wsFade < wsTarget) wsFade = min(wsTarget, wsFade+step);
 else if(wsFade > wsTarget) wsFade = max(wsTarget, wsFade-step);
 strip.setBrightness((uint8_t)wsFade);
 }
 if(ledEnabled || wsFade > 0) {
 uint32_t t = millis();
 uint32_t c = 0;
 switch(ledColorIndex) {
 case 0: { // RAINBOW
 uint16_t h=(uint16_t)(t*4);
 c=strip.gamma32(strip.ColorHSV(h,255,255)); break; }
 case 1: { // OCEAN — хвиля блакитно-синіх відтінків
 float s=0.5f+0.5f*sinf(t/800.0f);
 uint8_t b=(uint8_t)(80+s*175);
 uint8_t g=(uint8_t)(s*120);
 c=strip.Color(0,g,b); break; }
 case 2: { // FIRE — мерехтіння помаранчево-червоного
 uint8_t r=200+random(55); uint8_t g2=random(80);
 c=strip.Color(r,g2,0); break; }
 case 3: { // AURORA — зелено-фіолетове дихання
 float s=0.5f+0.5f*sinf(t/1200.0f);
 uint16_t h=(uint16_t)(38000+s*10000);
 c=strip.gamma32(strip.ColorHSV(h,255,(uint8_t)(80+s*175))); break; }
 case 4: { // PULSE — синє пульсування
 float s=0.5f+0.5f*sinf(t/500.0f);
 c=strip.Color(0,0,(uint8_t)(s*255)); break; }
 default: {
 if (ledColorIndex >= 12) { c = ledFxExtra(ledColorIndex, t); break; }
 int i=ledColorIndex-5; if(i<0)i=0;
 const uint8_t rs[]={255,0,0,255,0,255,255};
 const uint8_t gs[]={0,255,0,255,255,0,255};
 const uint8_t bs[]={0,0,255,0,255,255,255};
 c=strip.Color(rs[i%7],gs[i%7],bs[i%7]); break; }
 }
 strip.setPixelColor(0,c); strip.show();
 }
#endif

 if(builtinPin<40) {
 switch(d2Effect) {
 case 0: ledcWrite(3,0); break; // OFF
 case 1: ledcWrite(3,255); break; // ON
 case 2: { // BREATHE — синус 0..255 за ~2с
 uint8_t br=(uint8_t)(127+127*sinf(now/1000.0f));
 ledcWrite(3,br); break; }
 case 3: { // BLINK 2Гц
 ledcWrite(3,(now/250)%2 ? 255:0); break; }
 case 4: { // PULSE FAST — синус за 0.4с
 uint8_t br=(uint8_t)(127+127*sinf(now/200.0f));
 ledcWrite(3,br); break; }
 case 5: { // SOS (· · · — — — · · ·)
 static const uint8_t sosPat[]={1,0,1,0,1,0,0,1,1,0,1,1,0,1,1,0,0,1,0,1,0,1,0,0,0};
 uint8_t idx=(now/150)%25;
 ledcWrite(3, sosPat[idx]?255:0); break; }
 case 6: { // HEARTBEAT
 uint32_t tp=now%1000;
 bool on=(tp<80)||(tp>180&&tp<260);
 ledcWrite(3, on?255:0); break; }
 case 7: { // FADE SLOW — крупний синус за 4с
 uint8_t br=(uint8_t)(127+127*sinf(now/2000.0f));
 ledcWrite(3,br); break; }
 }
 }

 drawLedToolScreen(ledEnabled, ledColorNames[ledColorIndex % ledColorCount], ledColorIndex, ledColorCount, D2_FX_NAMES[d2Effect], d2Effect, D2_FX_COUNT, 0);
}
#define LED2_PIN PIN_LED2_STRIP
#define LED2_MAX 60 // максимум пікселів

static Adafruit_NeoPixel strip2(1, LED2_PIN, NEO_GRB + NEO_KHZ800);
static uint8_t led2Count = 1; // скільки пікселів (1..60)
static uint8_t led2Effect = 0; // поточний ефект
static bool led2Inited = false;
static bool led2CountSel = true; // true = вибір кількості, false = вибір ефекту/робота

static const char* LED2_FX_NAMES[] = {
  "RAINBOW","FIRE","OCEAN","POLICE","METEOR","XMAS",
  "TWINKLE","PULSE BLU","LAVA","DISCO","ICE","STROBE",
  "THEATER","COLOR WIPE","BOUNCER","SPECTRUM"
};
static const uint8_t LED2_FX_COUNT = 16;

static void led2Fill(uint32_t c) {
 for (uint8_t i = 0; i < led2Count; i++) strip2.setPixelColor(i, c);
 strip2.show();
}

static void led2RenderFx() {
 static unsigned long t = 0;
 static uint16_t hue = 0;
 static uint8_t pos = 0;
 static uint8_t wipeIdx = 0;
 static int8_t bounceDir = 1;
 static uint8_t bouncePos = 0;
 unsigned long now = millis();

 switch (led2Effect) {

 case 0: // RAINBOW — кожен піксель зі зсувом hue
 if (now - t < 8) return; t = now;
 hue += 512;
 for (uint8_t i = 0; i < led2Count; i++) {
 uint16_t h = hue + (uint16_t)(i * (65536 / (int)max((int)led2Count, 1)));
 strip2.setPixelColor(i, strip2.gamma32(strip2.ColorHSV(h, 255, 220)));
 }
 strip2.show();
 break;

 case 1: // FIRE
 if (now - t < 60) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++) {
 uint8_t r = 180 + random(75), g = random(50);
 strip2.setPixelColor(i, strip2.Color(r, g, 0));
 }
 strip2.show();
 break;

 case 2: // OCEAN
 if (now - t < 20) return; t = now;
 hue += 200;
 for (uint8_t i = 0; i < led2Count; i++) {
 uint16_t h = (uint16_t)(22000 + hue + i * 400);
 uint8_t br = (uint8_t)(80 + 80 * sinf((now / 600.0f) + i * 0.8f));
 strip2.setPixelColor(i, strip2.gamma32(strip2.ColorHSV(h, 255, br)));
 }
 strip2.show();
 break;

 case 3: // POLICE
 if (now - t < 250) return; t = now;
 pos = !pos;
 for (uint8_t i = 0; i < led2Count; i++) {
 bool left = (i < led2Count / 2);
 if (pos) strip2.setPixelColor(i, left ? strip2.Color(0,0,200) : 0);
 else strip2.setPixelColor(i, left ? 0 : strip2.Color(200,0,0));
 }
 strip2.show();
 break;

 case 4: // METEOR
 if (now - t < 40) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++) {
 uint32_t c = strip2.getPixelColor(i);
 uint8_t r = (c>>16)&0xFF, g=(c>>8)&0xFF, b=c&0xFF;
 strip2.setPixelColor(i, strip2.Color(r/2, g/2, b/2));
 }
 if (pos < led2Count) strip2.setPixelColor(pos, strip2.Color(255,220,100));
 if (pos > 0) strip2.setPixelColor(pos-1, strip2.Color(180,120,40));
 pos = (pos + 1) % (led2Count + 4);
 strip2.show();
 break;

 case 5: // XMAS
 if (now - t < 400) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++) {
 bool even = (i + pos) % 2;
 strip2.setPixelColor(i, even ? strip2.Color(0,180,0) : strip2.Color(180,0,0));
 }
 pos = !pos;
 strip2.show();
 break;

 case 6: // TWINKLE
 if (now - t < 80) return; t = now;
 strip2.setPixelColor(random(led2Count),
 strip2.gamma32(strip2.ColorHSV(random(65536), 200, random(100,255))));
 for (uint8_t i = 0; i < led2Count; i++) {
 uint32_t c = strip2.getPixelColor(i);
 uint8_t r=(c>>16)&0xFF, g=(c>>8)&0xFF, b=c&0xFF;
 if(r>8) r-=8; else r=0;
 if(g>8) g-=8; else g=0;
 if(b>8) b-=8; else b=0;
 strip2.setPixelColor(i, strip2.Color(r,g,b));
 }
 strip2.show();
 break;

 case 7: // PULSE BLUE
 if (now - t < 12) return; t = now;
 { uint8_t br = (uint8_t)(100 + 130 * sinf(now / 400.0f));
 led2Fill(strip2.gamma32(strip2.ColorHSV(43690, 255, br))); }
 break;

 case 8: // LAVA
 if (now - t < 90) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++)
 strip2.setPixelColor(i, strip2.Color(160+random(95), random(40), 0));
 strip2.show();
 break;

 case 9: // DISCO
 if (now - t < 120) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++)
 strip2.setPixelColor(i, strip2.gamma32(strip2.ColorHSV(random(65536),255,200)));
 strip2.show();
 break;

 case 10: // ICE
 if (now - t < 20) return; t = now;
 hue += 150;
 for (uint8_t i = 0; i < led2Count; i++) {
 uint16_t h = (uint16_t)(36000 + (hue % 13000) + i * 300);
 uint8_t br = (uint8_t)(80 + 100 * sinf((now/400.0f) + i * 0.6f));
 strip2.setPixelColor(i, strip2.gamma32(strip2.ColorHSV(h, 255, br)));
 }
 strip2.show();
 break;

 case 11: // STROBE
 if (now - t < 60) return; t = now;
 pos = !pos;
 led2Fill(pos ? strip2.Color(255,255,255) : 0);
 break;

 case 12: // THEATER CHASE
 if (now - t < 100) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++) {
 bool on = ((i + pos) % 3 == 0);
 strip2.setPixelColor(i, on ? strip2.gamma32(strip2.ColorHSV(hue,255,200)) : 0);
 }
 pos = (pos + 1) % 3;
 hue += 2000;
 strip2.show();
 break;

 case 13: // COLOR WIPE
 if (now - t < 50) return; t = now;
 strip2.setPixelColor(wipeIdx, strip2.gamma32(strip2.ColorHSV(hue, 255, 200)));
 strip2.show();
 wipeIdx++;
 if (wipeIdx >= led2Count) { wipeIdx = 0; hue += 8000; led2Fill(0); }
 break;

 case 14: // BOUNCER
 if (now - t < 30) return; t = now;
 led2Fill(0);
 strip2.setPixelColor(bouncePos, strip2.gamma32(strip2.ColorHSV(hue, 255, 255)));
 if (bouncePos > 0) strip2.setPixelColor(bouncePos-1, strip2.gamma32(strip2.ColorHSV(hue+8000,255,120)));
 strip2.show();
 bouncePos += bounceDir;
 if (bouncePos >= led2Count-1 || bouncePos == 0) { bounceDir = -bounceDir; hue += 5000; }
 break;

 case 15: // SPECTRUM — кожен піксель своя частота синуса
 if (now - t < 15) return; t = now;
 for (uint8_t i = 0; i < led2Count; i++) {
 float phase = (now / (200.0f + i * 30.0f)) + i * 0.7f;
 uint8_t br = (uint8_t)(110 + 110 * sinf(phase));
 uint16_t h = (uint16_t)((hue + i * (65536 / (int)max((int)led2Count, 1))));
 strip2.setPixelColor(i, strip2.gamma32(strip2.ColorHSV(h, 255, br)));
 }
 hue += 300;
 strip2.show();
 break;
 }
}

void handleLed2Tool() {
 static unsigned long lk = 0;
 unsigned long now = millis();

 if (!led2Inited) {
 if (builtinPin == LED2_PIN) {
 digitalWrite(builtinPin, LOW);
 pinMode(builtinPin, INPUT); // відпускаємо пін
 }
 strip2.updateLength(led2Count);
 strip2.setPin(LED2_PIN);
 strip2.begin();
 strip2.setBrightness(200);
 strip2.clear(); strip2.show();
 led2Inited = true;
 irD2Locked = true;
 led2CountSel = true;
 }

 if (led2CountSel) {
 if (btn(BTN_LEFT) && now-lk>150) { if(led2Count>1) led2Count--; strip2.updateLength(led2Count); lk=now; }
 if (btn(BTN_RIGHT) && now-lk>150) { if(led2Count<LED2_MAX) led2Count++; strip2.updateLength(led2Count); lk=now; }
 if (btn(BTN_DOWN) && now-lk>150) { if(led2Count>1) led2Count=max(1,led2Count-10); strip2.updateLength(led2Count); lk=now; }
 if (btn(BTN_UP) && now-lk>150) { led2Count=min(LED2_MAX,led2Count+10); strip2.updateLength(led2Count); lk=now; }
 if (btn(BTN_A) && now-lk>200) { led2CountSel=false; lk=now; }
 if (btn(BTN_B) && now-lk>200) {
 strip2.clear(); strip2.show(); led2Inited=false; irD2Locked=false;
 if (builtinPin == LED2_PIN) { pinMode(builtinPin, OUTPUT); if(builtinPin<40) digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW); }
 toolMode=TOOL_MENU; lk=now; delay(400); return;
 }

 drawLedStripCount(led2Count);
 return;
 }

 if (btn(BTN_LEFT) && now-lk>200) { led2Effect=(led2Effect+LED2_FX_COUNT-1)%LED2_FX_COUNT; strip2.clear(); strip2.show(); lk=now; }
 if (btn(BTN_RIGHT) && now-lk>200) { led2Effect=(led2Effect+1)%LED2_FX_COUNT; strip2.clear(); strip2.show(); lk=now; }
 if (btn(BTN_UP) && now-lk>200) { // яскравість +
 uint8_t br=strip2.getBrightness(); strip2.setBrightness(min(255,br+25)); lk=now; }
 if (btn(BTN_DOWN) && now-lk>200) { // яскравість -
 uint8_t br=strip2.getBrightness(); strip2.setBrightness(max(10,br-25)); lk=now; }
 if (btn(BTN_A) && now-lk>300) { led2CountSel=true; strip2.clear(); strip2.show(); lk=now; } // назад до вибору кількості
 if (btn(BTN_B) && now-lk>200) {
 strip2.clear(); strip2.show(); led2Inited=false; irD2Locked=false;
 if (builtinPin == LED2_PIN) { pinMode(builtinPin, OUTPUT); if(builtinPin<40) digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW); }
 toolMode=TOOL_MENU; lk=now; delay(400); return;
 }

 led2RenderFx();
 drawLedStripFx(LED2_FX_NAMES[led2Effect], led2Effect, LED2_FX_COUNT, strip2.getBrightness() * 100 / 255, led2Count);
}


// NRF24 spectrum: 126 каналів (2400–2525 МГц), скануємо через RF24
#define NRF_CHANNELS 126
static float nrfBars[NRF_CHANNELS] = {0};
static RF24* nrfRadio = nullptr;
static bool nrfReady = false;

// nrfInit для spectrum
static RF24  jamRadioObj(PIN_NRF_CE, PIN_NRF_CSN);
static bool  jamRadioReady = false;

// ── Статус ініціалізації модулів (заповнюється в setup()) ────────────────────
static bool  diagOledOk  = false;  // OLED дисплей
static bool  diagLfsOk   = false;  // LittleFS файлова система
static bool  diagIrOk    = false;  // IR LEDC канал
static bool  diagNeoOk   = false;  // WS2812 NeoPixel

static bool nrfInit() {
 if(!jamRadioReady) return false;
 if(nrfRadio && nrfRadio != &jamRadioObj) { delete nrfRadio; }
 nrfRadio = &jamRadioObj;
 jamRadioObj.setAutoAck(false);
 jamRadioObj.disableCRC();
 jamRadioObj.setDataRate(RF24_2MBPS);
 jamRadioObj.setPALevel(RF24_PA_MIN);
 jamRadioObj.startListening();
 return true;
}

static void nrfScanOnce() {
 if(!nrfRadio) return;
 for(int ch = 0; ch < NRF_CHANNELS; ch++) {
  nrfRadio->setChannel(ch);
  delayMicroseconds(130);
  bool rpd = nrfRadio->testRPD();
  if(rpd) nrfBars[ch] = 1.0f;
 }
}

// ── NRF24 підменю ────────────────────────────────────────────────────────────
static int nrfMenuIdx = 0;
static float nrfMenuPos = 0;

void handleNrf24Tool() {
 static unsigned long lk = 0;
 static bool inited = false;
 unsigned long now = millis();

 // Перевірка модуля при першому вході
 if(!inited) {
  if(!jamRadioReady) {
   u8g2.clearBuffer();
   u8g2.setFont(u8g2_font_5x7_tf);
   u8g2.drawStr(38, 8, "NRF24");
   u8g2.drawHLine(0, 10, 128);
   u8g2.setFont(u8g2_font_6x10_tf);
   u8g2.drawStr(22, 32, "NOT FOUND");
   u8g2.setFont(u8g2_font_4x6_tf);
   u8g2.drawStr(10, 46, "Check wiring/SPI");
   drawBattery(); u8g2.sendBuffer();
   delay(2000); toolMode = TOOL_MENU; return;
  }
  inited = true; nrfReady = true;
 }

 // Меню: тільки SPECTRUM
 const char* items[] = {"SPECTRUM"};
 const int CNT = 1;

 if(btn(BTN_UP) && now-lk > MENU_DEBOUNCE) { nrfMenuIdx=(nrfMenuIdx-1+CNT)%CNT; lk=now; }
 if(btn(BTN_DOWN) && now-lk > MENU_DEBOUNCE) { nrfMenuIdx=(nrfMenuIdx+1)%CNT; lk=now; }
 if(btn(BTN_A) && now-lk > 200) {
  if(nrfMenuIdx == 0) { toolMode = TOOL_NRF24_SPECTRUM; }
  lk=now;
 }
 if(btn(BTN_B) && now-lk > 150) {
  inited = false; nrfReady = false;
  toolMode = TOOL_MENU; lk=now; return;
 }

 nrfMenuPos += (nrfMenuIdx - nrfMenuPos) * 0.25f;

 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(38, 8, "NRF24");
 u8g2.drawHLine(0, 10, 128);

 for(int i = 0; i < CNT; i++) {
  int y = 20 + i * 13;
  u8g2.drawStr(18, y, items[i]);
 }
 int cy = 20 + (int)(nrfMenuPos * 13);
 u8g2.drawRFrame(7, cy - 8, 110, 11, 3);

 drawBattery();
 u8g2.sendBuffer();
}

void handleNrf24Spectrum() {
 static unsigned long lk = 0;
 static bool inited = false;
 // 42 групи по 3 канали = 126 каналів. Кожна група = 3px бар + 0px gap → 42*3=126px
 // Але з gap: 42 * (2bar + 1gap) = 126px — ідеально!
 static float bars[42] = {0};   // згруповані бари
 static float peaks[42] = {0};  // пікові мітки
 static unsigned long peakT[42] = {0};
 unsigned long now = millis();

 if(!inited) {
  nrfReady = nrfInit();
  inited = true;
  if(!nrfReady) { toolMode = TOOL_NRF24; inited = false; return; }
  memset(bars, 0, sizeof(bars));
  memset(peaks, 0, sizeof(peaks));
 }

 if(btn(BTN_B) && now-lk > 300) {
  if(nrfRadio) { nrfRadio->stopListening(); nrfRadio = nullptr; }
  inited = false; nrfReady = false;
  toolMode = TOOL_NRF24; lk=now; delay(300); return;
 }

 // Скануємо і групуємо по 3 канали
 if(nrfRadio) {
  for(int g = 0; g < 42; g++) {
   float maxV = 0;
   for(int c = 0; c < 3; c++) {
    int ch = g * 3 + c;
    nrfRadio->setChannel(ch);
    delayMicroseconds(130);
    if(nrfRadio->testRPD()) maxV = 1.0f;
   }
   if(maxV > bars[g]) bars[g] = maxV;
  }
 }

 // Плавне спадання + піки
 for(int g = 0; g < 42; g++) {
  if(bars[g] > peaks[g]) { peaks[g] = bars[g]; peakT[g] = now; }
  if(now - peakT[g] > 600) peaks[g] *= 0.88f;
  bars[g] *= 0.78f;
 }

 // ── Малювання ────────────────────────────────────────────────────────────
 const int GY_BOT = 54;  // базова лінія
 const int GH = 41;      // висота графіка (y=13..54)
 const int BAR_W = 2;    // ширина бара
 const int GAP = 1;      // проміжок між барами
 const int STEP = BAR_W + GAP; // 3px на групу

 u8g2.clearBuffer();

 // Заголовок
 uiHeader("2.4 GHz scan");

 // Бари
 for(int g = 0; g < 42; g++) {
  int x = g * STEP;
  int h = (int)(bars[g] * GH);
  if(h < 1 && peaks[g] < 0.05f) continue;

  // Бар — заповнений прямокутник
  if(h > 0) {
   // Нижня частина (щільна)
   int solidH = min(h, GH/3);
   u8g2.drawBox(x, GY_BOT - solidH, BAR_W, solidH);
   // Верхня частина — пунктир через 1px для ефекту градієнта
   for(int py = GY_BOT - h; py < GY_BOT - solidH; py += 2) {
    u8g2.drawHLine(x, py, BAR_W);
   }
  }

  // Пікова крапка
  if(peaks[g] > 0.05f) {
   int py = GY_BOT - (int)(peaks[g] * GH) - 1;
   if(py >= 11 && py <= GY_BOT) {
    u8g2.drawHLine(x, py, BAR_W);
   }
  }
 }

 // Базова лінія
 u8g2.drawHLine(0, GY_BOT, 128);

 // Мітки частот
 // g=0 → 2400, g=17 → 2450 (50/3≈17), g=33 → 2500 (100/3≈33)
 u8g2.drawVLine(0,  GY_BOT, 3);
 u8g2.drawVLine(50, GY_BOT, 3); // ~2450 МГц
 u8g2.drawVLine(99, GY_BOT, 3); // ~2500 МГц

 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(1,  63, "2.4");
 u8g2.drawStr(44, 63, "2.45");
 u8g2.drawStr(97, 63, "2.5");
 u8g2.drawStr(112, 63, "GHz");
 drawBattery();
 u8g2.sendBuffer();
}

#define BUZZER_PIN buzPin  // використовує глобальну змінну buzPin
#define BUZZER_CH 2
struct BzN{uint16_t f,ms;};
struct BzM{const char*n;const BzN*d;uint16_t l;};
#define BZN(f,m) {f,m}
#define BL(a) (sizeof(a)/sizeof(a[0]))

static const BzN mTetris[]={
 BZN(659,112),BZN(0,8),BZN(494,56),BZN(0,8),BZN(523,56),BZN(0,8),BZN(587,112),BZN(0,8),BZN(523,56),BZN(0,8),BZN(494,56),BZN(0,8),
 BZN(440,112),BZN(0,8),BZN(440,56),BZN(0,8),BZN(523,56),BZN(0,8),BZN(659,112),BZN(0,8),BZN(587,56),BZN(0,8),BZN(523,56),BZN(0,8),
 BZN(494,168),BZN(0,8),BZN(523,56),BZN(0,8),BZN(587,112),BZN(0,8),BZN(659,112),BZN(0,8),
 BZN(523,112),BZN(0,8),BZN(440,112),BZN(0,8),BZN(440,168),BZN(0,56),
 BZN(587,112),BZN(0,8),BZN(698,56),BZN(0,8),BZN(880,112),BZN(0,8),BZN(784,56),BZN(0,8),BZN(698,56),BZN(0,8),
 BZN(659,168),BZN(0,8),BZN(523,56),BZN(0,8),BZN(659,112),BZN(0,8),BZN(587,56),BZN(0,8),BZN(523,56),BZN(0,8),
 BZN(494,168),BZN(0,8),BZN(523,56),BZN(0,8),BZN(587,112),BZN(0,8),BZN(659,112),BZN(0,8),
 BZN(523,112),BZN(0,8),BZN(440,112),BZN(0,8),BZN(440,168),BZN(0,56),
 BZN(330,112),BZN(0,8),BZN(294,56),BZN(0,8),BZN(330,56),BZN(0,8),BZN(392,112),BZN(0,8),BZN(494,112),BZN(0,8),BZN(523,112),BZN(0,8),
 BZN(494,112),BZN(0,8),BZN(392,112),BZN(0,8),BZN(330,168),BZN(0,56),
 BZN(262,112),BZN(0,8),BZN(262,56),BZN(0,8),BZN(330,56),BZN(0,8),BZN(440,112),BZN(0,8),BZN(415,112),BZN(0,8),BZN(392,112),BZN(0,8),
 BZN(330,168),BZN(0,8),BZN(523,56),BZN(0,8),BZN(659,112),BZN(0,8),BZN(587,56),BZN(0,8),BZN(523,56),BZN(0,8),
 BZN(494,168),BZN(0,8),BZN(523,56),BZN(0,8),BZN(587,112),BZN(0,8),BZN(659,112),BZN(0,8),
 BZN(523,112),BZN(0,8),BZN(440,112),BZN(0,8),BZN(440,224),BZN(0,56)
};
static const BzN mMario[]={
 BZN(659,100),BZN(659,100),BZN(0,100),BZN(659,100),BZN(0,100),BZN(523,100),BZN(659,100),BZN(0,100),
 BZN(784,100),BZN(0,300),BZN(392,100),BZN(0,300),
 BZN(523,100),BZN(0,200),BZN(392,100),BZN(0,200),BZN(330,100),BZN(0,200),
 BZN(440,100),BZN(0,100),BZN(494,100),BZN(0,100),BZN(466,100),BZN(440,100),BZN(0,100),
 BZN(392,100),BZN(659,100),BZN(784,100),BZN(880,100),BZN(698,100),BZN(784,100),
 BZN(0,100),BZN(659,100),BZN(523,100),BZN(587,100),BZN(494,100),BZN(0,200),
 BZN(784,100),BZN(0,300),BZN(392,100),BZN(0,300),
 BZN(523,100),BZN(0,200),BZN(392,100),BZN(0,200),BZN(330,100),BZN(0,200),
 BZN(440,100),BZN(0,100),BZN(494,100),BZN(0,100),BZN(466,100),BZN(440,100),BZN(0,100),
 BZN(392,100),BZN(659,100),BZN(784,100),BZN(880,100),BZN(698,100),BZN(784,100),
 BZN(0,100),BZN(659,100),BZN(523,100),BZN(587,100),BZN(494,100),BZN(0,300)
};
static const BzN mNokia[]={
 BZN(1319,125),BZN(1175,125),BZN(740,250),BZN(831,250),BZN(1109,125),BZN(988,125),BZN(587,250),BZN(659,250),
 BZN(988,125),BZN(880,125),BZN(554,250),BZN(659,250),BZN(880,500),BZN(0,125),
 BZN(1319,125),BZN(1175,125),BZN(740,250),BZN(831,250),BZN(1109,125),BZN(988,125),BZN(587,250),BZN(659,250),
 BZN(988,125),BZN(880,125),BZN(1109,125),BZN(988,125),BZN(880,500),BZN(0,250)
};
static const BzN mPacman[]={
 BZN(494,71),BZN(988,143),BZN(494,71),BZN(988,143),BZN(494,71),BZN(988,143),
 BZN(784,143),BZN(831,143),BZN(880,143),BZN(932,71),BZN(988,71),BZN(1047,286),
 BZN(988,71),BZN(932,71),BZN(880,143),BZN(831,143),BZN(784,143),BZN(740,143),BZN(698,143),BZN(740,143),
 BZN(0,71),BZN(523,71),BZN(0,71),BZN(523,71),BZN(0,71),BZN(523,71),BZN(494,286),BZN(0,71),
 BZN(740,143),BZN(784,143),BZN(831,143),BZN(880,286),BZN(831,143),BZN(784,143),
 BZN(740,143),BZN(698,143),BZN(659,143),BZN(698,143),BZN(740,286),BZN(0,143),
 BZN(494,71),BZN(988,143),BZN(494,71),BZN(988,143),BZN(494,71),BZN(988,286),
 BZN(0,71),BZN(523,71),BZN(0,71),BZN(523,71),BZN(0,71),BZN(523,71),BZN(494,286),BZN(0,143)
};
static const BzN mDoom[]={
 // "At Doom's Gate" (E1M1) — Bobby Prince, 1993, id Software / Doom OST
 // Головний риф — перша фраза (E pentatonic minor)
 BZN(220,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(175,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(262,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(196,56),BZN(0,8),BZN(175,56),BZN(0,8),
 BZN(156,225),BZN(0,56),
 // друга фраза
 BZN(220,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(175,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(294,56),BZN(0,8),BZN(262,56),BZN(0,8),BZN(247,56),BZN(0,8),BZN(220,56),BZN(0,8),
 BZN(196,225),BZN(0,56),
 // третя фраза (підйом)
 BZN(220,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(175,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(330,56),BZN(0,8),BZN(294,56),BZN(0,8),BZN(262,56),BZN(0,8),BZN(247,56),BZN(0,8),
 BZN(220,225),BZN(0,56),
 // четверта фраза (спад)
 BZN(220,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(175,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(220,113),BZN(0,8),
 BZN(262,56),BZN(0,8),BZN(247,56),BZN(0,8),BZN(220,56),BZN(0,8),BZN(196,56),BZN(0,8),
 BZN(175,338),BZN(0,112)
};
static const BzN mBadApple[]={
 BZN(494,150),BZN(0,30),BZN(523,150),BZN(0,30),BZN(587,150),BZN(0,30),BZN(659,300),BZN(0,60),
 BZN(659,150),BZN(0,30),BZN(698,150),BZN(0,30),BZN(659,300),BZN(0,60),
 BZN(587,150),BZN(0,30),BZN(523,150),BZN(0,30),BZN(494,300),BZN(0,60),
 BZN(440,300),BZN(0,60),BZN(494,300),BZN(0,120),
 BZN(494,150),BZN(0,30),BZN(523,150),BZN(0,30),BZN(587,150),BZN(0,30),BZN(659,300),BZN(0,60),
 BZN(659,150),BZN(0,30),BZN(698,150),BZN(0,30),BZN(784,300),BZN(0,60),
 BZN(740,150),BZN(0,30),BZN(698,150),BZN(0,30),BZN(659,300),BZN(0,60),
 BZN(587,300),BZN(0,60),BZN(523,300),BZN(0,120),
 BZN(880,150),BZN(0,30),BZN(784,150),BZN(0,30),BZN(698,150),BZN(0,30),BZN(659,300),BZN(0,60),
 BZN(587,150),BZN(0,30),BZN(523,150),BZN(0,30),BZN(494,300),BZN(0,60),
 BZN(440,300),BZN(0,60),BZN(494,150),BZN(0,30),BZN(523,150),BZN(0,30),BZN(587,300),BZN(0,120)
};
static const BzN mCS2[]={
 BZN(440,120),BZN(0,30),BZN(494,120),BZN(0,30),BZN(523,240),BZN(0,60),
 BZN(440,120),BZN(0,30),BZN(415,120),BZN(0,30),BZN(440,360),BZN(0,90),
 BZN(392,120),BZN(0,30),BZN(440,120),BZN(0,30),BZN(494,240),BZN(0,60),
 BZN(392,120),BZN(0,30),BZN(370,120),BZN(0,30),BZN(392,360),BZN(0,90),
 BZN(349,120),BZN(0,30),BZN(392,120),BZN(0,30),BZN(440,240),BZN(0,60),
 BZN(349,120),BZN(0,30),BZN(330,120),BZN(0,30),BZN(349,360),BZN(0,90),
 BZN(330,120),BZN(0,30),BZN(349,120),BZN(0,30),BZN(392,120),BZN(0,30),BZN(440,120),BZN(0,30),
 BZN(494,240),BZN(0,60),BZN(440,120),BZN(0,30),BZN(392,240),BZN(0,120),
 BZN(440,120),BZN(0,30),BZN(494,120),BZN(0,30),BZN(523,240),BZN(0,60),
 BZN(587,120),BZN(0,30),BZN(659,120),BZN(0,30),BZN(587,120),BZN(0,30),BZN(523,360),BZN(0,90),
 BZN(494,120),BZN(0,30),BZN(523,120),BZN(0,30),BZN(587,240),BZN(0,60),
 BZN(659,120),BZN(0,30),BZN(698,120),BZN(0,30),BZN(659,120),BZN(0,30),BZN(587,240),BZN(0,60),
 BZN(523,120),BZN(0,30),BZN(494,120),BZN(0,30),BZN(523,480),BZN(0,200)
};
static const BzN mGetLucky[]={
 BZN(740,150),BZN(831,150),BZN(880,150),BZN(0,75),BZN(880,75),BZN(740,150),BZN(831,150),BZN(740,150),BZN(0,300),
 BZN(587,150),BZN(659,150),BZN(740,150),BZN(0,75),BZN(740,75),BZN(587,150),BZN(659,150),BZN(587,150),BZN(0,300),
 BZN(494,150),BZN(587,150),BZN(659,150),BZN(0,75),BZN(659,75),BZN(494,150),BZN(587,150),BZN(494,150),BZN(0,300),
 BZN(440,150),BZN(494,150),BZN(587,150),BZN(659,300),BZN(587,150),BZN(494,150),BZN(440,300),BZN(0,200),
 BZN(740,100),BZN(880,100),BZN(740,100),BZN(831,100),BZN(740,200),BZN(0,100),
 BZN(740,100),BZN(880,100),BZN(740,100),BZN(831,100),BZN(988,200),BZN(0,100),
 BZN(740,100),BZN(880,100),BZN(740,100),BZN(831,100),BZN(740,200),BZN(587,200),BZN(0,200),
 BZN(740,150),BZN(831,150),BZN(880,150),BZN(0,75),BZN(880,75),BZN(740,150),BZN(831,150),BZN(740,150),BZN(0,300),
 BZN(587,150),BZN(659,150),BZN(740,150),BZN(0,75),BZN(740,75),BZN(587,150),BZN(659,150),BZN(587,150),BZN(0,300),
 BZN(494,150),BZN(587,150),BZN(659,300),BZN(587,150),BZN(494,150),BZN(440,300),BZN(0,200),
 BZN(880,150),BZN(988,150),BZN(880,150),BZN(831,150),BZN(740,300),BZN(0,200)
};

static const BzM melodies[]={
 {"TETRIS",mTetris,BL(mTetris)},{"MARIO",mMario,BL(mMario)},
 {"NOKIA",mNokia,BL(mNokia)},{"PACMAN",mPacman,BL(mPacman)},
 {"DOOM",mDoom,BL(mDoom)},{"BAD APPLE",mBadApple,BL(mBadApple)},
 {"CS2",mCS2,BL(mCS2)},{"GET LUCKY",mGetLucky,BL(mGetLucky)},
};
#define MELODY_COUNT 8

static uint8_t buzMelIdx=0;
// buzVol — оголошено глобально вгорі файлу
static bool buzPlaying=false;
static uint16_t buzNoteIdx=0;
static unsigned long buzNoteT=0;

// нота тягнеться, поки не прийде наступна — через аудіосистему (буззер і AUX)
static void buzTone(uint16_t freq){ audioHold(buzVol ? freq : 0); }
static void buzStop(){ audioHold(0); }

void handleBuzzerTool(){
 static unsigned long lk=0;
 unsigned long now=millis();
 if(btn(BTN_LEFT)&&now-lk>180){if(buzPlaying){buzStop();buzPlaying=false;buzNoteIdx=0;}buzMelIdx=(buzMelIdx-1+MELODY_COUNT)%MELODY_COUNT;lk=now;}
 if(btn(BTN_RIGHT)&&now-lk>180){if(buzPlaying){buzStop();buzPlaying=false;buzNoteIdx=0;}buzMelIdx=(buzMelIdx+1)%MELODY_COUNT;lk=now;}
 if(btn(BTN_UP)&&now-lk>150){buzVol=min(5,buzVol+1);lk=now;}
 if(btn(BTN_DOWN)&&now-lk>150){buzVol=max(0,buzVol-1);lk=now;}
 if(btn(BTN_A)&&now-lk>200){
  if(buzPlaying){buzStop();buzPlaying=false;buzNoteIdx=0;}
  else{buzPlaying=true;buzNoteIdx=0;buzNoteT=now;buzTone(melodies[buzMelIdx].d[0].f);}
  lk=now;
 }
 if(btn(BTN_B)&&now-lk>150){buzStop();buzPlaying=false;buzNoteIdx=0;toolMode=TOOL_MENU;lk=now;delay(400);return;}
 if(buzPlaying){
  const BzM&m=melodies[buzMelIdx];
  if(now-buzNoteT>=m.d[buzNoteIdx].ms){buzNoteIdx=(buzNoteIdx+1)%m.l;buzNoteT=now;buzTone(m.d[buzNoteIdx].f);}
 }
 drawMelodyScreen(melodies[buzMelIdx].n, buzMelIdx, MELODY_COUNT, buzPlaying, buzVol, buzPlaying ? (float)buzNoteIdx / melodies[buzMelIdx].l : 0);
}

void handleTools();
// Новий список інструментів (apps/tools_app.cpp) запускає старі екрани через ці дві функції
void legacyToolStart(int m) {
 toolMode = (ToolMode)m;
 if (toolMode == TOOL_TV_KILLER || toolMode == TOOL_IR_BLINK) irReinit(irPin);   // ІЧ знову через LEDC
}
bool legacyToolRun() {
 handleTools();
 if (toolMode == TOOL_MENU) { audioReclaimPins(); return false; }
 return true;
}

void handleTools() {
 switch(toolMode) {

 case TOOL_MENU: handleToolsMenu(); break;
 case TOOL_TV_KILLER: handleTvKiller(); break;
 case TOOL_IR_BLINK: handleIrBlink(); break;
 case TOOL_IR_FILES: handleIrFiles(); break;
 case TOOL_IR_RX:   handleIrRx();   break;
 case TOOL_IR_COPY: handleIrCopy(); break;
 case TOOL_GPIO16: handleGpio16Tool(); break;
 case TOOL_NRF24: handleNrf24Tool(); break;
 case TOOL_NRF24_SPECTRUM: handleNrf24Spectrum(); break;
 case TOOL_SERVO: handleServoTool(); break;
 case TOOL_LED: handleLedTool(); break;
 case TOOL_LED2: handleLed2Tool(); break;
 case TOOL_BUZZER: handleBuzzerTool(); break;
 }
}





// ═══════════════════════════════════════════════════════════════════════════
// SCREENSAVER — DVD bounce + плавне затемнення
// Таймаут задається через SS_TIMEOUT_MENU_CFG вгорі файлу
#define SS_DIM_START     3000UL  // ms затемнення перед скрінсейвером
#define SS_MIN_BRIGHT    4       // мінімальна яскравість дисплею
// ═══════════════════════════════════════════════════════════════════════════

static unsigned long ssLastActivity = 0; // час останнього натискання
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

// Примусово будить скрінсейвер — відновлює яскравість і скидає стан
static void ssForceWake() {
  ssLastActivity = millis();
  if (ssActive) {
    ssActive = false;
    u8g2.setContrast(displayBrightness);
#if CFG_USE_NEOPIXEL
    strip.setBrightness(ledBrightness);
#endif
  }
}
void sysWake() { ssForceWake(); }   // веб-пульт і повідомлення будять екран

// Перевіряємо чи будь-яка кнопка натиснута
static bool ssAnyButton() {
  return (digitalRead(BTN_UP)==LOW || digitalRead(BTN_DOWN)==LOW ||
          digitalRead(BTN_LEFT)==LOW || digitalRead(BTN_RIGHT)==LOW ||
          digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW);
}

// Повертає таймаут: в іграх ЗАВЖДИ вимкнено, в меню/apps — SS_TIMEOUT_MENU_CFG
static unsigned long ssGetTimeout() {
  bool inGame = (currentMode==MODE_SNAKE || currentMode==MODE_PONG ||
                 currentMode==MODE_SPACE || currentMode==MODE_ARKANOID ||
                 currentMode==MODE_HOPPER || currentMode==MODE_FLAPPY || currentMode==MODE_ARDUBOY);
  if (inGame) return 0xFFFFFFFFUL; // в іграх скрінсейвер ніколи не активується

  uint8_t sec = ssTimeoutSec;
  if (sec == 0) return 0xFFFFFFFFUL;
  return (unsigned long)sec * 1000UL;
}

// Малює DVD-скрінсейвер (один кадр)
static void ssDraw() {
  unsigned long now = millis();
  if (now - ssLastFrame < 33) return; // ~30fps
  ssLastFrame = now;
  if (vs.ssStyle == 1) { u8g2.clearBuffer(); u8g2.sendBuffer(); return; }   // «чорний екран»
  u8g2.setFont(u8g2_font_ncenB10_tf);
  int TW = u8g2.getStrWidth("GameOS");
  const int TH = 10;
  ssBallX += ssBallDX;
  ssBallY += ssBallDY;
  if (ssBallX < 0)        { ssBallX = 0;        ssBallDX =  fabsf(ssBallDX); }
  if (ssBallX > 128 - TW) { ssBallX = 128 - TW; ssBallDX = -fabsf(ssBallDX); }
  if (ssBallY < 8)         { ssBallY = 8;         ssBallDY =  fabsf(ssBallDY); }
  if (ssBallY > 64 - TH)  { ssBallY = 64 - TH;  ssBallDY = -fabsf(ssBallDY); }
  u8g2.clearBuffer();
  u8g2.drawStr((int)ssBallX, (int)ssBallY + TH, "GameOS");
  u8g2.sendBuffer();
}

// Анімація входу в заставку: поточний кадр стискається по вертикалі в лінію, лінія — в точку
static void ssTvOff() {
  if (vs.animSpeed == 3) return;
  static uint8_t src[1024];
  memcpy(src, u8g2.getBufferPtr(), 1024);
  uint32_t t0 = millis();
  for (;;) {
    float t = (millis() - t0) / 420.0f;
    if (t >= 1) break;
    esp_task_wdt_reset();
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
}

// Головна функція скрінсейвера — викликається на початку loop()
// Повертає true якщо скрінсейвер активний (треба пропустити решту loop)
static bool ssHandle() {
  unsigned long now = millis();
  unsigned long timeout = ssGetTimeout();

  // timeout = 0xFFFFFFFF → заблоковано (гра активна, не пауза) → скидаємо і виходимо
  if (timeout == 0xFFFFFFFFUL) {
    if (ssActive) { ssActive = false; u8g2.setContrast(displayBrightness); }
    ssLastActivity = now;
    return false;
  }

  unsigned long idle = now - ssLastActivity;

  // Активуємо скрінсейвер
  if (!ssActive && idle >= timeout) {
    ssActive = true;
    ssWakeDebounce = false;
    buzOff(); // глушимо буззер при вході в режим очікування
    ssTvOff();  // «вимкнення старого телевізора»: екран стискається в лінію, потім у точку
    if (invertColors) u8g2.sendF("c", 0xA6); // вимикаємо інверсію на час сну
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
  // Нормальна яскравість в режимі сну (інверсія вже вимкнена при активації)
  u8g2.setContrast(SS_MIN_BRIGHT);

  // Пробудження будь-якою кнопкою
  if (ssAnyButton()) {
    if (!ssWakeDebounce) {
      ssWakeDebounce = true;
      ssActive = false;
      ssLastActivity = now;
      u8g2.setContrast(displayBrightness);
      if (invertColors) u8g2.sendF("c", 0xA7); // відновлюємо інверсію
      uiRevealStart();  // екран «вмикається» з лінії посередині
      unsigned long wt = millis();
      while (ssAnyButton() && millis() - wt < 800) { esp_task_wdt_reset(); delay(5); }
      delay(80);
      ssLastActivity = millis();
      return false;
    }
  } else {
    ssWakeDebounce = false;
  }

  ssDraw();
  esp_task_wdt_reset();
  delay(10);

  // Перевіряємо чи активність була скинута ззовні (напр. веб-запитом)
  if (millis() - ssLastActivity < 500) {
    ssActive = false;
    u8g2.setContrast(displayBrightness);
    if (invertColors) u8g2.sendF("c", 0xA7); // відновлюємо інверсію
#if CFG_USE_NEOPIXEL
    strip.setBrightness(ledBrightness);
#endif
    return false;
  }

  return true;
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
             fsUsedCached()/1024, LittleFS.totalBytes()/1024);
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
  if (jamRadioReady) {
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
  if (!jamRadioReady) _issues++;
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

void setup() {
 Serial.begin(115200);
 delay(100); // мінімум щоб USB-serial міст піднявся
 Serial.println("[GameOS] Boot start");
 pinMode(BTN_UP, INPUT_PULLUP);
 pinMode(BTN_DOWN, INPUT_PULLUP);
 pinMode(BTN_LEFT, INPUT_PULLUP);
 pinMode(BTN_RIGHT, INPUT_PULLUP);
 pinMode(BTN_A, INPUT_PULLUP);
 pinMode(BTN_B, INPUT_PULLUP);

 analogSetAttenuation(ADC_11db); // дозволяє вимірювати до ~3.3В на піні
 analogSetPinAttenuation(BAT_ADC, ADC_11db);

 // Перше читання температури при старті
 _chipTempCached = temperatureRead();
 _chipTempLastMs = millis();

 EEPROM.begin(512);
 loadSettings();
 settingsLoad();
 audioSetPins(buzPin, vs.auxPin);
 audioSetOutput((AudioOut)vs.audioOut);
 audioLoadTheme(vs.theme);
 audioSetVolume(buzVol);
 audioBegin();

 // nRF24 треба ініціалізувати ДО serialDiagnostics() — щоб показати статус
 #if CFG_USE_NRF24
 jamRadioReady = jamRadioObj.begin();
 #endif

 // ── LittleFS — ініціалізуємо ДО serialDiagnostics() ────────────────────────
 diagLfsOk = LittleFS.begin(true);
 crashCheckOnBoot();   // попередній запуск упав? — запис у /logs/crash.log

 // ── OLED дисплей ─────────────────────────────────────────────────────────────
 u8g2.setBusClock(displayBusHz(vs.dispSpeed)); // до begin(): 800 кГц за замовчуванням
 diagOledOk = u8g2.begin();
 u8g2.enableUTF8Print();
 bootRecoveryCheck();   // утримати B при увімкненні — меню відновлення
 bootBiosCheck();       // утримати ← і → — BIOS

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
 pinMode(extraPin, OUTPUT);
 digitalWrite(extraPin, LOW);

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

 serialDiagnostics(); // ── Красива діагностика в Serial Monitor ──
 u8g2.setContrast(displayBrightness);
 if(invertColors) u8g2.sendF("c", 0xA7); // відновлюємо інверсію після перезавантаження
 
 initWebServer();
 { extern void usbHostBegin(); if (vs.usbHost && !bootSafeMode) usbHostBegin(); }   // Ultra: USB-клавіатура
 if (!bootSafeMode) netBegin(); else audioSetVolume(0);   // безпечний режим: без мережі і звуку
 
 gameSpaceInit();
 bootIntro();
 bootLogoShow();     // стара картинка GameOS — анімована
 crashShowToast();
 { static const GameMode SS[3] = {MODE_MENU, MODE_GAMES, MODE_OTHER}; if (!bootSafeMode) currentMode = SS[vs.startScreen % 3]; }   // екран після запуску (Settings → System)
 ssLastActivity = millis(); // починаємо відлік після інтро
}

// ── WOW LED system — унікальний ефект для кожного режиму ────────────────────
// ── D2 builtin LED — ефект що продовжується фоново скрізь ────────────────────
// d2EffectGlobal: 0=OFF 1=ON 2=BREATHE 3=BLINK 4=PULSE 5=SOS 6=HEART 7=FADE
// Викликається з loop(). В TOOL_LED/LED2/SERVO — пін зайнятий, пропускаємо.
// В screensaver — гасимо (ssHandle сам керує яскравістю дисплею, а D2 гасимо).
static void applyBuiltinLed() {
  if (builtinPin >= 40) return;
  if (currentMode == MODE_FLASHLIGHT) return; // ліхтарик сам керує D2
  if (toolMode == TOOL_LED || toolMode == TOOL_LED2 || toolMode == TOOL_SERVO) return;
  if (irD2Locked) return;
  // Якщо інший інструмент використовує той самий пін — не чіпаємо
  if (toolMode == TOOL_GPIO16 && extraPin == builtinPin) return;
  if (toolMode == TOOL_TV_KILLER || toolMode == TOOL_IR_BLINK || toolMode == TOOL_IR_FILES) {
    if (irPin == builtinPin) return; // IR використовує D2 як індикатор
  }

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
 if(toolMode == TOOL_LED || toolMode == TOOL_GPIO16 || toolMode == TOOL_LED2 || toolMode == TOOL_SERVO) return;

 // LED ефект з tools (webLedMode==99) — активний тільки в меню/apps, не в іграх
 bool _inGame = (currentMode==MODE_SNAKE || currentMode==MODE_PONG ||
                 currentMode==MODE_SPACE || currentMode==MODE_ARKANOID ||
                 currentMode==MODE_HOPPER || currentMode==MODE_FLAPPY);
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
  setLed(r,g,b); return;
 }
 if(webLedMode == 0 && webLedColor == 0) { strip.setPixelColor(0,0); strip.show(); return; }

 unsigned long now = millis();
 static unsigned long _lt = 0;
 if(now - _lt < 16) return; // 60fps
 _lt = now;
 float s, t; uint8_t r,g,b; uint32_t c=0; uint16_t h;

 // userLedLocked: ефект з TOOL_LED — тільки в меню/apps, не в іграх
 bool _inGame3 = (currentMode==MODE_SNAKE || currentMode==MODE_PONG ||
                  currentMode==MODE_SPACE || currentMode==MODE_ARKANOID ||
                  currentMode==MODE_HOPPER || currentMode==MODE_FLAPPY);
 bool _forceColor = userLedLocked && !_inGame3;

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

  // ── Default: режим з ledColorIndex ──────────────────────────────────────
  default: {
   switch(ledColorIndex) {
    case 0: { static uint16_t rh=0; rh+=300;
     c=strip.gamma32(strip.ColorHSV(rh,255,(uint8_t)(60+80*fabsf(sinf(now/1000.0f))+40))); break; }
    case 1: { s=0.55f+0.45f*sinf(now/1200.0f);
     c=strip.Color(0,(uint8_t)(20+s*80),(uint8_t)(50+s*140)); break; }
    case 2: { // fire — smooth без random
     float _f1=0.55f+0.45f*sinf(now/500.0f); float _f2=0.55f+0.45f*sinf(now/270.0f+1.1f);
     c=strip.Color((uint8_t)(130+_f1*90+_f2*25),(uint8_t)(15+_f2*45),0); break; }
    case 3: { s=0.55f+0.45f*sinf(now/1800.0f); h=(uint16_t)(38000+s*10000);
     c=strip.gamma32(strip.ColorHSV(h,255,(uint8_t)(50+s*150))); break; }
    case 4: { c=strip.Color(0,0,(uint8_t)(30+100*fabsf(sinf(now/700.0f))+20)); break; }
    default: { if (ledColorIndex >= 12) { c = ledFxExtra(ledColorIndex, now); break; }
     s=0.55f+0.45f*sinf(now/1500.0f); uint8_t br=(uint8_t)(40+s*140);
     r=(uint8_t)(ledColorR[ledColorIndex]*br/255);
     g=(uint8_t)(ledColorG[ledColorIndex]*br/255);
     b=(uint8_t)(ledColorB[ledColorIndex]*br/255);
     c=strip.Color(r,g,b); break; }
   } break; }
 }
 // userLedLocked: якщо switch по режиму не виставив колір — рендеримо ledColorIndex
 if (_forceColor && c == 0) {
  switch(ledColorIndex) {
   case 0: { static uint16_t _frh=0; _frh+=300;
    c=strip.gamma32(strip.ColorHSV(_frh,255,(uint8_t)(80+80*fabsf(sinf(now/1000.0f))))); break; }
   case 1: { float _fs=0.55f+0.45f*sinf(now/1200.0f);
    c=strip.Color(0,(uint8_t)(20+_fs*80),(uint8_t)(50+_fs*140)); break; }
   case 2: { float _f1=0.55f+0.45f*sinf(now/500.0f),_f2=0.55f+0.45f*sinf(now/270.0f+1.1f);
    c=strip.Color((uint8_t)(130+_f1*90+_f2*25),(uint8_t)(15+_f2*45),0); break; }
   case 3: { float _fs=0.55f+0.45f*sinf(now/1800.0f);
    c=strip.gamma32(strip.ColorHSV((uint16_t)(38000+_fs*10000),255,(uint8_t)(50+_fs*150))); break; }
   case 4: { c=strip.Color(0,0,(uint8_t)(30+100*fabsf(sinf(now/700.0f)))); break; }
   default: { if (ledColorIndex >= 12) { c = ledFxExtra(ledColorIndex, now); break; }
    float _fs=0.55f+0.45f*sinf(now/1500.0f); uint8_t _br=(uint8_t)(40+_fs*140);
    c=strip.Color((uint8_t)(ledColorR[ledColorIndex]*_br/255),
                  (uint8_t)(ledColorG[ledColorIndex]*_br/255),
                  (uint8_t)(ledColorB[ledColorIndex]*_br/255)); break; }
  }
 }
 strip.setPixelColor(0,c); strip.show();
}

void applyWebEffect() {
#if !CFG_USE_NEOPIXEL
 return;
#endif
 if (webLedMode != 99 || !ledEnabled || webEffectStr.length() == 0) return;
 // В іграх — не перебиваємо ігрові LED ефекти
 bool _inGame2 = (currentMode==MODE_SNAKE || currentMode==MODE_PONG ||
                  currentMode==MODE_SPACE || currentMode==MODE_ARKANOID ||
                  currentMode==MODE_HOPPER || currentMode==MODE_FLAPPY);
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

void loop() {
 uiFrameBegin();
 crashTrack();
 navUpdate();

 netLoop();   // Wi-Fi, точка доступу, веб-сервер
 bhLoop();    // Bluetooth-клавіатура / миша → кнопки
 applyWebEffect();
 audioSetVolume(buzVol); // гучність могли змінити з меню або веба
 timerService();     // таймер іде у фоні і сам відкриває сигнал
 batteryService();   // історія напруги для екрана батареї
 updateChipTemp(); // оновлює кеш температури раз на 10с, без delay()

 // ── Скрінсейвер ───────────────────────────────────────────────────────────
 if (ssAnyButton()) ssResetActivity();
 bool _ssActive = ssHandle();
 if (webMsgActive) {
 bool anyBtn = (digitalRead(BTN_UP)==LOW || digitalRead(BTN_DOWN)==LOW ||
 digitalRead(BTN_LEFT)==LOW || digitalRead(BTN_RIGHT)==LOW ||
 digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW);
 if (anyBtn) {
 delay(50);
 bool confirm = (digitalRead(BTN_UP)==LOW || digitalRead(BTN_DOWN)==LOW ||
 digitalRead(BTN_LEFT)==LOW || digitalRead(BTN_RIGHT)==LOW ||
 digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW);
 if (confirm) { webMsgActive = false; delay(200); }
 }
 esp_task_wdt_reset(); delay(10); return;
 }

 if (launcherScreenOff()) { frameLimiter(); return; }   // «Screen off» зі шторки
 if (!_ssActive) {

 switch(currentMode) {
 case MODE_MENU:
 applyMenuLed();
 launcherMainRun();
 break;
 
 case MODE_GAMES:
 applyMenuLed();
 launcherGamesRun();
 break;
 
 case MODE_SETTINGS:
 applyMenuLed();
 appSettingsRun();
 break;
 
 case MODE_OTHER:
 applyMenuLed();
 launcherAppsRun();
 break;
 
 case MODE_SNAKE:
 if (gNeedReset) { gameSnakeReset(); gNeedReset = false; }
 applyMenuLed();
 gameSnakeRun();
 break;
 
 case MODE_PONG:
 if (gNeedReset) { gamePongReset(); gNeedReset = false; }
 applyMenuLed();
 gamePongRun();
 break;
 
 case MODE_SPACE:
 if (gNeedReset) { gameSpaceReset(); gNeedReset = false; }
 applyMenuLed();
 gameSpaceRun();
 break;
 
 case MODE_ARKANOID:
 if (gNeedReset) { gameArkanoidReset(); gNeedReset = false; }
 applyMenuLed();
 gameArkanoidRun();
 break;
 
 case MODE_HOPPER:
 if (gNeedReset) { gameHopperReset(); gNeedReset = false; }
 applyMenuLed();
 gameHopperRun();
 break;

 case MODE_FLAPPY:
 if (gNeedReset) { gameFlappyReset(); gNeedReset = false; }
 applyMenuLed();
 gameFlappyRun();
 break;
 
 case MODE_CALCULATOR:
 applyMenuLed();
 appCalculatorRun();
 break;
 
 case MODE_TIMER:
 applyMenuLed();
 appTimerRun();
 break;
 
 case MODE_STOPWATCH:
 applyMenuLed();
 appStopwatchRun();
 break;
 
 case MODE_BATTERY_INFO:
 applyMenuLed();
 appBatteryRun();
 break;
 
 case MODE_FLASHLIGHT:
 applyMenuLed();
 appFlashlightRun();
 break;
 
 case MODE_INFORMATION:
 applyMenuLed();
 appAboutRun();
 break;
 
 case MODE_FILES:
 applyMenuLed();
 appFilesRun();
 break;
 
 case MODE_FILES_VIEW:
 currentMode = MODE_FILES;
 break;
 
 case MODE_CONNECT:
 currentMode = MODE_WIFI;   // CONNECT з меню Other відкриває вкладку Wi-Fi
 break;

 case MODE_BLUETOOTH:
 applyMenuLed();
 appBluetoothRun();
 break;

 case MODE_ARDUBOY: { extern void appArduboyRun(); appArduboyRun(); break; }
 case MODE_AI: { extern void appAiRun(); applyMenuLed(); appAiRun(); break; }
 case MODE_RECORDER: { extern void appRecorderRun(); appRecorderRun(); break; }
 case MODE_NOTES: { extern void appNotesRun(); applyMenuLed(); appNotesRun(); break; }
 case MODE_QR: { extern void appQrRun(); applyMenuLed(); appQrRun(); break; }
 case MODE_DICE: { extern void appDiceRun(); appDiceRun(); break; }
 case MODE_MORSE: { extern void appMorseRun(); appMorseRun(); break; }

 case MODE_INTERNET:
 applyMenuLed();
 appInternetRun();
 break;

 case MODE_WIFI:
 applyMenuLed();
 appWifiRun();
 break;
#if CFG_USE_TOOLS
 case MODE_TOOLS:
 if(toolMode != TOOL_LED && toolMode != TOOL_LED2) applyMenuLed();
 appToolsRun();
 break;
#endif
 } // switch(currentMode)
 } // if (!_ssActive)

#if CFG_USE_NEOPIXEL
 strip.show();
#endif
 applyBuiltinLed(); // D2 строго за builtinLedEnabled — завжди
 esp_task_wdt_reset();
 // Pong, Space, Arkanoid рахують фізику «на кадр» — тримаємо їм звичний темп ~30 к/с
 frameLimiter(currentMode==MODE_SPACE || currentMode==MODE_ARKANOID);   // Pong має власний фіксований крок
}