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
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <BLEUtils.h>
#include <BLEServer.h>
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
#ifndef SCREEN_WIDTH
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#endif
#define PIN_NRF_CE 17
#define PIN_NRF_CSN 16

// ╔══════════════════════════════════════════════════════════════╗
// ║          GameOS — КОНФІГУРАЦІЯ ПРОШИВКИ                    ║
// ║  0 = вимкнути (менше flash/RAM), 1 = увімкнути             ║
// ╚══════════════════════════════════════════════════════════════╝
// ── Апаратні модулі ─────────────────────────────────────────
#define CFG_USE_NEOPIXEL  1  // WS2812 RGB LED
#define CFG_USE_VIBRO     0  // Вібромотор
#define CFG_USE_BUZZER    1  // Буззер (звук)
#define CFG_USE_TOOLS     1  // TOOLS (ІЧ, серво, TV-KILLER)
#define CFG_USE_BLE       1  // Bluetooth сканер
#define CFG_USE_WIFI      1  // WiFi AP + веб-сервер
#define CFG_USE_IR        1  // ІЧ-бластер
#define CFG_USE_NRF24     1  // nRF24L01 spectrum/jammer
// ── Ігри ─────────────────────────────────────────────────────
#define CFG_GAME_SNAKE    1
#define CFG_GAME_PONG     1
#define CFG_GAME_SPACE    1
#define CFG_GAME_ARKANOID 1
#define CFG_GAME_HOPPER   1
#define CFG_GAME_FLAPPY   1
// ── Програми ─────────────────────────────────────────────────
#define CFG_APP_CALCULATOR 1
#define CFG_APP_TIMER      1
#define CFG_APP_STOPWATCH  1
#define CFG_APP_BATTERY    1
#define CFG_APP_FLASHLIGHT 1
#define CFG_APP_FILES      1
#define CFG_APP_INFO       1
// ── Ефекти ───────────────────────────────────────────────────
#define CFG_LED_EFFECTS   1  // LED-ефекти в іграх/меню
#define CFG_VIBRO_MENU    0  // Вібро в меню
#define CFG_VIBRO_GAMES   0  // Вібро в іграх
#define CFG_SOUND_MENU    1  // Звук меню
#define CFG_SOUND_GAMES   1  // Звук ігор
// ════════════════════════════════════════════════════════════

// ╔══════════════════════════════════════════════════════════════╗
// ║           SCREENSAVER CONFIG — міняй під себе               ║
// ╚══════════════════════════════════════════════════════════════╝
#define SS_TIMEOUT_MENU_CFG  15   // сек без кнопок у меню/apps (0 = вимкнено)
//   В іграх скрінсейвер НЕ активується ніколи (включаючи паузу)
// ════════════════════════════════════════════════════════════

#define PIN_WS2812_DEFAULT 4
#define PIN_BUILTIN_DEFAULT 2 // GPIO2 — builtin LED (звільняється при вході в LED2)
#define BAT_ADC 35
#define IR_PIN 33
#define IR_PIN_DEFAULT 33 // дефолтний пін IR
#define IR_RX_PIN 34      // IR receiver input pin
#define EEPROM_MAGIC_BYTE 0xB5 // bumped: D2 off by default, screen2 added
#define PIN_EXTRA_DEFAULT 5 // GPIO5 tool
#define PIN_SERVO_DEFAULT 2  // Серво на GPIO2 (той самий пін що builtin LED — звільняється при вході в TOOL_SERVO/LED2)
#define BTN_UP 13
#define BTN_DOWN 14
#define BTN_LEFT 25
#define BTN_RIGHT 26
#define BTN_A 27
#define BTN_B 32

#if CFG_USE_NEOPIXEL
 #include <Adafruit_NeoPixel.h>
#endif

const char* ssid = "GameOS";
const char* password = "12345678";
WebServer server(80);

U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

bool wifiEnabled = false;
bool wifiJustEntered = false; // ігнорувати BTN_A одразу після входу
bool webMsgActive = false; // OLED message from web — hold until button press
bool gNeedReset = false;   // скинути стан гри при вході

uint8_t extraPin = PIN_EXTRA_DEFAULT; // GPIO tool (pin 5)
uint8_t servoGpio = PIN_SERVO_DEFAULT; // Серво (pin 2, спільний з builtin LED)
uint8_t wsPin = 4; // WS2812 default pin
uint8_t builtinPin = PIN_BUILTIN_DEFAULT;
uint8_t irPin = IR_PIN_DEFAULT; // IR LED пін (def=33, alt=2,5)
uint8_t irRxPin = IR_RX_PIN;   // IR receiver пін (def=34, alt=5)

#define NUM_LEDS 1
#if CFG_USE_NEOPIXEL
Adafruit_NeoPixel strip(NUM_LEDS, wsPin, NEO_GRB + NEO_KHZ800);
#endif

uint8_t ledBrightness = 128; // default 50%

enum GameMode { 
 MODE_MENU, MODE_GAMES, MODE_SETTINGS, MODE_OTHER, 
 MODE_SNAKE, MODE_PONG, MODE_SPACE, MODE_ARKANOID,
 MODE_HOPPER, MODE_FLAPPY,
 MODE_CALCULATOR, MODE_TIMER, MODE_STOPWATCH, MODE_BATTERY_INFO, MODE_FLASHLIGHT,
 MODE_FILES, MODE_FILES_VIEW, MODE_CONNECT, MODE_INFORMATION,
 MODE_JAMMER, MODE_WIFI
#if CFG_USE_TOOLS
 , MODE_TOOLS
#endif
};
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
const char* ledColorNames[] = {"RAINBOW","OCEAN","FIRE","AURORA","PULSE","RED","GREEN","BLUE","YELLOW","CYAN","MAGENTA","WHITE"};
const uint8_t ledColorR[] = { 0, 0,255, 0, 0,255, 0, 0,255, 0,255,255};
const uint8_t ledColorG[] = { 0,160, 60,200, 0, 0,255, 0,255,255, 0,255};
const uint8_t ledColorB[] = { 0,255, 0,180,255, 0, 0,255, 0,255,255,255};
const int ledColorCount = 12;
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

static void txtDrawPageFrom(uint32_t startPos, uint32_t &outNextPos);
static void txtOpenForRead(const char *filename);
String txtViewerLines[128]; // Макс 128 рядків
int txtViewerLineCount = 0;
int txtViewerScroll = 0;
unsigned long txtViewerLastPress = 0;
String txtViewerCurrentFile = "";
const uint8_t TXT_VIEWER_FONT_HEIGHT = 8; // Реальна висота 5x7 шрифту
const uint8_t TXT_VIEWER_TOP = 11; // Від топу після header
const uint8_t TXT_VIEWER_BOTTOM = 63; // До низу (більше місця для тексту)
const uint8_t TXT_VIEWER_LEFT = 2;
const uint8_t TXT_VIEWER_RIGHT = 127; // Права межа дисплея
const uint8_t TXT_VIEWER_RIGHT_MARGIN = 5; // Запас від краю
const uint8_t TXT_VIEWER_MAX_WIDTH = (TXT_VIEWER_RIGHT - TXT_VIEWER_RIGHT_MARGIN - TXT_VIEWER_LEFT); // Автоматичний розрахунок
const uint16_t TXT_VIEWER_LINES_PER_PAGE = 6; // Рядків на сторінку

String txtFileLines[512]; // Макс 512 рядків
int txtFileLinesTotal = 0;
int txtViewerCurrentLine = 0; // Поточна позиція скролу

static const uint8_t FB_MAX_FILES = 50;
static const uint8_t FB_NAME_LEN = 32;

static char fbNames[FB_MAX_FILES][FB_NAME_LEN];
static uint8_t fbCount = 0;
static int fbIndex = 0;
static float fbPos = 0;
static bool fbBuilt = false;

static unsigned long fbKeyT = 0;
static unsigned long fbRepeatT = 0;
static int fbRepeatDir = 0; // -1 up, +1 down, 0 none

File txtFile;
bool txtFileOpen = false;

uint32_t txtPagePos = 0;

static const uint16_t TXT_POS_STACK_MAX = 128;
uint32_t txtPosStack[TXT_POS_STACK_MAX];
uint16_t txtPosTop = 0;

unsigned long txtKeyT = 0;

bool isGameMode() {
 return (currentMode == MODE_SNAKE || currentMode == MODE_PONG ||
 currentMode == MODE_SPACE || currentMode == MODE_ARKANOID ||
 currentMode == MODE_HOPPER || currentMode == MODE_FLAPPY);
}

bool btn(uint8_t pin) {
 bool pressed = digitalRead(pin) == LOW;
 if (isGameMode()) {
 return pressed;
 }
 if (pressed) {
 delay(20); // 20 мс стабілізації
 pressed = digitalRead(pin) == LOW;
 }
 return pressed;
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
static uint32_t _flashStart=0, _flashDur=0;

void ledFlash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms) {
#if CFG_USE_NEOPIXEL
    if (!ledEnabled) return;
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
#define BUZZER_PIN_DEFAULT 5  // змінити тут або через веб/EEPROM
uint8_t buzPin = BUZZER_PIN_DEFAULT; // глобальна змінна, зберігається в EEPROM
#define MENU_BUZ_PIN buzPin   // всі старі виклики автоматично беруть buzPin
static bool _buzInited = false; // захист від ledcWrite до ledcSetup

static void _vibroBuzz(uint16_t ms) {
#if CFG_USE_BUZZER
  if (buzVol == 0) return;
  uint16_t freq = (ms < 20) ? 1000 : (ms < 60) ? 800 : 600;
  uint8_t  duty = (uint8_t[]){0,4,12,24,48,80}[min(5,(int)buzVol)];
  uint16_t dur  = (ms < 20) ? ms : (ms < 60) ? (uint16_t)(ms*3/4) : (uint16_t)(ms/2);
  ledcSetup(MENU_BUZ_CH, freq, 8);
  ledcAttachPin(MENU_BUZ_PIN, MENU_BUZ_CH);
  _buzInited = true;
  ledcWrite(MENU_BUZ_CH, duty);
  delay(dur);
  ledcWrite(MENU_BUZ_CH, 0);
#else
  (void)ms;
#endif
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
inline void vibroMenu(uint16_t ms) {
#if CFG_VIBRO_MENU
  vibro(ms);
#else
  (void)ms;
#endif
}
// Вібро ігор — тільки якщо CFG_VIBRO_GAMES=1
inline void vibroGame(uint16_t ms) {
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
  wsPin              = 4;
  builtinPin         = PIN_BUILTIN_DEFAULT;
  irPin              = IR_PIN_DEFAULT;
  irRxPin            = IR_RX_PIN;
  buzVol             = 3;
  buzPin             = BUZZER_PIN_DEFAULT;
  extraPin           = 5;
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
 wsPin = (wsPinByte == 0xFF || wsPinByte == 0 || wsPinByte >= 40) ? 4 : wsPinByte;

 { uint8_t bp = EEPROM.read(9);
   builtinPin = (bp == 2 || bp == 5 || bp == 15 || bp == 0) ? bp : PIN_BUILTIN_DEFAULT; }
 { uint8_t ep = EEPROM.read(10);
   extraPin = (ep >= 1 && ep < 40) ? ep : 5; }
 { uint8_t sg = EEPROM.read(11);  // ми раніше писали lang=2 сюди, тепер не чіпаємо
   servoGpio = PIN_SERVO_DEFAULT; (void)sg; } // servo завжди default — безпечно

 { uint8_t irPinByte = EEPROM.read(12);
   if (irPinByte == 2 || irPinByte == 5 || irPinByte == 33) irPin = irPinByte;
   else irPin = IR_PIN_DEFAULT; }

 { uint8_t rxb = EEPROM.read(15);
   irRxPin = (rxb == 5 || rxb == 34) ? rxb : IR_RX_PIN; }

 { uint8_t bv = EEPROM.read(14);
   buzVol = (bv <= 5) ? bv : 3; }

 { uint8_t inv = EEPROM.read(16);
   invertColors = (inv == 1); }

 { uint8_t sto = EEPROM.read(17);
   ssTimeoutSec = (sto == 0xFF) ? 15 : sto; }

 { uint8_t bp = EEPROM.read(18);
   buzPin = (bp == 0 || bp == 5 || bp == 4 || bp == 15 || bp == 18 || bp == 19) ? bp : BUZZER_PIN_DEFAULT; }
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
 int percent = getBatteryPercent();

 u8g2.setDrawColor(1);

 if (percent <= 10) {
  // Розряджена — порожня батарейка (без заливки) + відсоток
  u8g2.drawFrame(108, 1, 18, 8);
  u8g2.drawBox(126, 3, 2, 4);
  // fillW = 0, просто порожня рамка
  u8g2.setFont(u8g2_font_4x6_tf);
  char buf[8]; sprintf(buf, "%d%%", percent);
  int tw = strlen(buf) * 4;
  u8g2.drawStr(106 - tw, 8, buf);
 } else {
  // Батарейка: рамка 18×8 + полюс
  u8g2.drawFrame(108, 1, 18, 8);
  u8g2.drawBox(126, 3, 2, 4);
  int fw = (percent * 16) / 100;
  if(fw > 0) u8g2.drawBox(109, 2, fw, 6);
  u8g2.setFont(u8g2_font_4x6_tf);
  char buf[8]; sprintf(buf, "%d%%", percent);
  int tw = strlen(buf) * 4;
  u8g2.drawStr(106 - tw, 8, buf);
 }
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

static const unsigned char gameosLogoBitmap[1024] PROGMEM = {

	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0x7f, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x03, 0x00, 0xfc, 
	0xff, 0x3f, 0x40, 0x80, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x80, 0x00, 0x01, 0x02, 0xfc, 
	0xff, 0x1f, 0x60, 0xc0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0xc0, 0x80, 0x01, 0x03, 0xfe, 
	0xff, 0x1f, 0xf0, 0xf0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x3f, 0x60, 0x80, 0x00, 0x87, 0xff, 
	0xff, 0x0f, 0xf8, 0x3f, 0x20, 0x20, 0x00, 0x00, 0x20, 0x00, 0x10, 0x60, 0xc0, 0x00, 0xfc, 0xff, 
	0xff, 0x07, 0x0c, 0x30, 0x30, 0x10, 0x10, 0x30, 0x10, 0x10, 0x00, 0x30, 0xe0, 0x03, 0xf0, 0xff, 
	0xff, 0x03, 0x0c, 0x30, 0x18, 0x10, 0x18, 0x18, 0x08, 0x08, 0x08, 0x18, 0xe0, 0x0f, 0xc0, 0xff, 
	0xff, 0x03, 0x0e, 0x08, 0x00, 0x08, 0x0c, 0x08, 0x00, 0x00, 0x04, 0x18, 0x30, 0x38, 0xe0, 0xff, 
	0xff, 0x01, 0x07, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x06, 0x03, 0x0c, 0x18, 0x10, 0xe0, 0xff, 
	0xff, 0x00, 0x03, 0x04, 0x06, 0x02, 0x02, 0x06, 0x00, 0x02, 0x02, 0x06, 0x0c, 0x18, 0xf0, 0xff, 
	0xff, 0x00, 0x00, 0x02, 0x00, 0x02, 0x03, 0x03, 0x00, 0x00, 0x01, 0x00, 0x04, 0x00, 0xf8, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x81, 0xff, 0x0f, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xcf, 0xcf, 0x00, 0xfe, 0x03, 0xfc, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x87, 0x87, 0x00, 0xfe, 0x01, 0xf8, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x8f, 0xc3, 0x1d, 0xfe, 0xe1, 0xf0, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x0f, 0xc3, 0x03, 0xfe, 0xf0, 0xf1, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x1f, 0xe0, 0x03, 0xff, 0xf0, 0xf1, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x1f, 0xe0, 0x07, 0xfe, 0xe1, 0xf1, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x3f, 0xf0, 0x38, 0xfe, 0xc1, 0xf0, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0xf8, 0x00, 0xce, 0x03, 0xf8, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfc, 0x01, 0x87, 0x07, 0xfc, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xc7, 0xcf, 0x1f, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

void intro() {
 const unsigned long PHASE1 = 1500;
 unsigned long t0 = millis();

 while (millis() - t0 < PHASE1) {
 if (btn(BTN_B)) goto intro_skip; // пропустити інтро
 unsigned long elapsed = millis() - t0;
 float prog = (float)elapsed / PHASE1; // 0.0 → 1.0

 const int finalY = 22;
 const int startY = -10;
 float ease = 1.0f - (1.0f - prog) * (1.0f - prog); // ease-out
 float moveT = min(prog / 0.60f, 1.0f);
 float easeMove = 1.0f - (1.0f - moveT) * (1.0f - moveT);
 int textY = startY + (int)((finalY - startY) * easeMove);

 u8g2.clearBuffer();

 u8g2.setFont(u8g2_font_ncenB10_tf);
 u8g2.drawStr(8, textY, "GameOS");

 if (prog > 0.65f) {
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(34, textY + 12, "by voltimeter");
 }

 int barW = (int)(prog * 124);
 u8g2.drawFrame(2, 56, 124, 6);
 if (barW > 0) u8g2.drawBox(2, 56, barW, 6);

 u8g2.sendBuffer();

 int phase = (elapsed / 250) % 3;
 if (phase == 0) setLed(0, 200, 0);
 else if (phase == 1) setLed(200, 0, 0);
 else setLed(0, 0, 200);

 delay(16);
 }

 setLed(0, 0, 0);

 u8g2.clearBuffer();
 u8g2.setDrawColor(1);
 u8g2.drawBox(0, 0, 128, 64);
 u8g2.drawXBM(0, 0, 128, 64, gameosLogoBitmap);
 u8g2.sendBuffer();
 { unsigned long t2 = millis();
 while(millis() - t2 < 1500) {
 if(btn(BTN_B)) break; // пропустити фазу 2
 delay(16);
 }
 }

 intro_skip:
 setLed(0, 0, 0);
 // Не чистимо буфер — меню само намалює перший кадр без чорного моргання
 currentMode = MODE_MENU;
}

// ── Menu UI sounds ─────────────────────────────────────────────────────────────
// Короткі пікалки для навігації меню через BUZZER_CH
// Визначено тут — використовуються у всіх handleXxx функціях

static void _menuBeep(uint16_t freq, uint8_t vol, uint8_t ms) {
#if CFG_USE_BUZZER && CFG_SOUND_MENU
 if(buzVol == 0) return;
 uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
 duty = (uint8_t)((uint16_t)duty * vol / 255);
 ledcSetup(MENU_BUZ_CH, freq, 8);
 ledcAttachPin(MENU_BUZ_PIN, MENU_BUZ_CH);
 _buzInited = true;
 ledcWrite(MENU_BUZ_CH, duty);
 delay(ms);
 ledcWrite(MENU_BUZ_CH, 0);
#else
 (void)freq; (void)vol; (void)ms;
#endif
}
static inline void menuNavBeep()    { _menuBeep(1200, 80, 12); }
static inline void menuSelectBeep() { _menuBeep(1800, 120, 20); }
static inline void menuBackBeep()   { _menuBeep(800,  80, 15); }

// ══════════════════════════════════════════════════════════════════════════════
// ── ГЛОБАЛЬНА ЗВУКОВА БІБЛІОТЕКА — ігри та додатки ───────────────────────────
// ══════════════════════════════════════════════════════════════════════════════
static void buzTone(uint16_t freq, uint16_t ms) {
#if CFG_USE_BUZZER && CFG_SOUND_GAMES
  if (!buzVol) return;
  uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
  ledcSetup(MENU_BUZ_CH, freq, 8);
  ledcAttachPin(MENU_BUZ_PIN, MENU_BUZ_CH);
  _buzInited = true;
  ledcWrite(MENU_BUZ_CH, duty);
  delay(ms);
  ledcWrite(MENU_BUZ_CH, 0);
#else
  (void)freq; (void)ms;
#endif
}

static inline void buzOff() {
#if CFG_USE_BUZZER
  if (!_buzInited) return;
  ledcWrite(MENU_BUZ_CH, 0);
#endif
}
static inline void buzToneRaw(uint16_t freq) {
#if CFG_USE_BUZZER
  if (!buzVol) return;
  uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
  ledcSetup(MENU_BUZ_CH, freq, 8);
  ledcAttachPin(MENU_BUZ_PIN, MENU_BUZ_CH);
  _buzInited = true;
  ledcWrite(MENU_BUZ_CH, duty);
#endif
}

// ── Snake ─────────────────────────────────────────────────────────────────────
static void sndSnakeEat()   { buzTone(1047,7); buzTone(1319,10); }
static void sndSnakeDie()   { buzTone(330,60); delay(40); buzTone(220,80); delay(40); buzTone(147,150); }
static void sndSnakeWin()   { buzTone(784,30); delay(15); buzTone(988,30); delay(15); buzTone(1175,30); delay(15); buzTone(1568,80); }
static void sndSnakeStart() { buzTone(523,20); delay(10); buzTone(784,30); }
static void sndSnakeTurn()  { buzTone(1600,5); }

// ── Pong ──────────────────────────────────────────────────────────────────────
static void sndPongWall()   { buzTone(440,8); }
static void sndPongPaddle() { buzTone(880,6); }
static void sndPongScore()  { buzTone(659,20); delay(15); buzTone(784,20); delay(15); buzTone(1047,40); }
static void sndPongLose()   { buzTone(400,30); delay(20); buzTone(300,40); delay(20); buzTone(200,80); }
static void sndPongStart()  { buzTone(523,15); delay(8); buzTone(659,15); delay(8); buzTone(784,25); }

// ── Space Invaders ────────────────────────────────────────────────────────────
static void sndSpaceShoot() { buzTone(1800,5); buzTone(1200,4); }
static void sndSpaceKill()  { buzTone(523,8); buzTone(392,10); buzTone(262,12); }
static void sndSpaceHit()   { buzTone(200,30); delay(20); buzTone(150,50); }
static void sndSpaceBreak() { buzTone(330,20); delay(15); buzTone(220,30); }
static void sndSpaceLevel() { buzTone(784,25); delay(12); buzTone(988,25); delay(12); buzTone(1175,25); delay(12); buzTone(1568,50); }
static void sndSpaceStart() { buzTone(440,15); delay(8); buzTone(554,15); delay(8); buzTone(659,25); }
static void sndSpaceOver()  { buzTone(440,50); delay(30); buzTone(330,70); delay(30); buzTone(220,100); delay(30); buzTone(147,150); }

// ── Arkanoid ──────────────────────────────────────────────────────────────────
static void sndArkBrick()   { buzTone(1200,5); }
static void sndArkBreak()   { buzTone(1047,7); buzTone(1319,8); }
static void sndArkPaddle()  { buzTone(660,6); }
static void sndArkWall()    { buzTone(494,5); }
static void sndArkLose()    { buzTone(350,40); delay(25); buzTone(250,60); delay(25); buzTone(175,100); }
static void sndArkWin()     { buzTone(784,20); delay(10); buzTone(988,20); delay(10); buzTone(1175,20); delay(10); buzTone(1397,20); delay(10); buzTone(1568,60); }
static void sndArkPowerup() { buzTone(1047,10); delay(5); buzTone(1319,10); delay(5); buzTone(1568,15); }
static void sndArkPause()   { buzTone(660,12); delay(6); buzTone(523,15); }
static void sndArkStart()   { buzTone(523,18); delay(8); buzTone(659,18); delay(8); buzTone(784,30); }

// ── Калькулятор ───────────────────────────────────────────────────────────────
static void sndCalcKey()    { _menuBeep(1400,60,8); }
static void sndCalcOp()     { _menuBeep(1000,90,12); }
static void sndCalcEqual()  { buzTone(880,15); delay(8); buzTone(1047,20); }
static void sndCalcError()  { buzTone(220,40); delay(20); buzTone(165,60); }
static void sndCalcClear()  { _menuBeep(600,70,10); }

// ── Таймер ────────────────────────────────────────────────────────────────────
static void sndTimerStart() { buzTone(659,15); delay(8); buzTone(880,20); }
static void sndTimerAlarm() {
  for(int i=0;i<3;i++) { buzTone(1047,80); delay(40); buzTone(784,80); delay(40); }
  buzTone(1047,150);
}
static void sndTimerTick()  { buzTone(880,5); }

// ── Секундомір ────────────────────────────────────────────────────────────────
static void sndSwStart()    { buzTone(784,15); delay(8); buzTone(1047,20); }
static void sndSwStop()     { buzTone(1047,12); delay(8); buzTone(784,12); }
static void sndSwReset()    { _menuBeep(523,80,15); }

// ── Ліхтарик ─────────────────────────────────────────────────────────────────
static void sndFlashOn()    { buzTone(1320,12); delay(6); buzTone(1568,15); }
static void sndFlashOff()   { buzTone(1568,10); delay(6); buzTone(1047,12); }

// ── Акумулятор ────────────────────────────────────────────────────────────────
static void sndBatLow()     { buzTone(330,50); delay(30); buzTone(262,80); }
static void sndBatFull()    { buzTone(784,20); delay(10); buzTone(1047,30); }
// ══════════════════════════════════════════════════════════════════════════════

// ── Бітмапи головного меню (точно з оригіналу) ───────────────────────────────
// Рамка меню (25×27)
static const unsigned char image_Down_bits[] = {
  0xf8,0xff,0x3f,0x00,0x04,0x00,0x40,0x00,0x02,0x00,0x80,0x00,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,0x01,0x00,0x00,0x01,
  0x03,0x00,0x80,0x01,0x06,0x00,0xc0,0x00,0xfc,0xff,0x7f,0x00,
  0xf8,0xff,0x3f,0x00
};
// Геймпад (24×16) — розширено з 20×16 (+2px padding з кожного боку)
// щоб при масштабуванні до sz=18 права рукоятка не обрізалась
static const unsigned char image_game_2_bits[] = {
  0xe0,0x00,0x07,
  0xf0,0xff,0x0f,
  0x18,0x7e,0x18,
  0x8c,0x00,0x10,
  0x8c,0x01,0x36,
  0xec,0x03,0x36,
  0xec,0x03,0x30,
  0x8c,0x80,0x31,
  0x84,0x80,0x21,
  0x04,0x00,0x20,
  0x04,0x7e,0x20,
  0x04,0xff,0x20,
  0x84,0x81,0x21,
  0xcc,0x00,0x33,
  0x78,0x00,0x1e,
  0x30,0x00,0x0c
};
// Layer 18/19/22 placeholder (1×1)
static const unsigned char image_Layer_18_bits[] = {0x00};
// GameOS label (35×7)
static const unsigned char image_Layer_21_bits[] = {
  0x0e,0x00,0x00,0x8e,0x03,0x11,0x00,0x00,0x51,0x04,
  0x81,0xf7,0x38,0x51,0x00,0x59,0x54,0x45,0x91,0x03,
  0x51,0x54,0x7d,0x11,0x04,0x51,0x56,0x05,0x51,0x04,
  0x8e,0x55,0x79,0x8e,0x03
};
// Layer 23 — battery pip (1×3)
static const unsigned char image_Layer_23_bits[] = {0x01,0x01,0x01};
// Layer 9 — battery dot (1×1)
static const unsigned char image_Layer_9_bits[] = {0x01};
// Settings gear (16×16)
static const unsigned char image_menu_settings_gear_bits[] = {
  0xc0,0x03,0x48,0x12,0x34,0x2c,0x02,0x40,0xc4,0x23,
  0x24,0x24,0x13,0xc8,0x11,0x88,0x11,0x88,0x13,0xc8,
  0x24,0x24,0xc4,0x23,0x02,0x40,0x34,0x2c,0x48,0x12,
  0xc0,0x03
};
// WiFi 5 bars (10×8)
static const unsigned char image_wifi_5_bars_bits[] = {
  0x78,0x00,0x32,0x01,0xcd,0x02,0x7a,0x01,
  0x84,0x00,0x78,0x00,0x30,0x00,0x00,0x00
};

// ── Бітмапи для верхнього меню (screen2) ────────────────────────────────────
static const unsigned char image_bluetooth_bits[] = {
  0x80,0x00,0x40,0x01,0x40,0x02,0x44,0x04,0x48,0x04,
  0x50,0x02,0x60,0x01,0xc0,0x00,0x60,0x01,0x50,0x02,
  0x48,0x04,0x44,0x04,0x40,0x02,0x40,0x01,0x80,0x00,0x00,0x00
};
static const unsigned char image_display_brightness_bits[] = {
  0x80,0x00,0x84,0x10,0x08,0x08,0xc0,0x01,0x31,0x46,
  0x12,0x24,0x08,0x08,0x08,0x08,0x08,0x08,0x12,0x24,
  0x31,0x46,0xc0,0x01,0x08,0x08,0x84,0x10,0x80,0x00,0x00,0x00
};
static const unsigned char image_display_contrast_bits[] = {
  0xe0,0x03,0x38,0x0c,0xcc,0x10,0xf6,0x20,0xfa,0x20,
  0xfb,0x40,0xfd,0x40,0xfd,0x40,0xfd,0x40,0xfb,0x40,
  0xfa,0x20,0xf6,0x20,0xcc,0x10,0x38,0x0c,0xe0,0x03,0x00,0x00
};
static const unsigned char image_prev_copy_1_bits[] = {
  0xfc,0xff,0x01,0x02,0x00,0x02,0x01,0x00,0x04,0x01,0x00,0x04,
  0x01,0x00,0x04,0x01,0x00,0x04,0x01,0x00,0x04,0x01,0x00,0x04,
  0x01,0x00,0x04,0x01,0x00,0x04,0x01,0x00,0x04,0x01,0x00,0x04,
  0x01,0x00,0x04,0x01,0x00,0x04,0x01,0x00,0x04,0x01,0x00,0x04,
  0x01,0x00,0x04,0x03,0x00,0x06,0xfe,0xff,0x03,0xfc,0xff,0x01
};
static const unsigned char image_wifi_1_bits[] = {
  0xe0,0x03,0x18,0x0c,0x06,0x30,0xe1,0x43,0x19,0x4c,
  0x04,0x10,0xc2,0x21,0x32,0x26,0x08,0x08,0x88,0x08,
  0x60,0x03,0x20,0x02,0x80,0x00,0x40,0x01,0x80,0x00
};
static const unsigned char image_Layer_22_copy_1_bits[] = {0x04,0x04,0x04,0x1f,0x0e,0x04};
static const unsigned char image_Layer_34_bits[] = {
  0x20,0x00,0x21,0x04,0x22,0x02,0x24,0x01,
  0x00,0x00,0xfe,0x03,0x06,0x03,0x04,0x01
};

// ── Screen2 state ─────────────────────────────────────────────────────────────
// Позиції іконок: 0=contrast, 1=brightness, 2=wifi, 3=bluetooth, 4=LED
// Але у drawScreen_2: 4 іконки зліва направо: contrast(x=4), brightness(x=55) + ще wifi(x=80)+bt(x=105)
// Відповідно до макету: індекси 0..4, x позиції іконок {4,29,55,80,105}
static int   s2Idx     = 0;       // поточно вибрана іконка
static float s2IdxF    = 0.0f;    // плавне положення рамки
static float s2PageF   = 1.0f;    // плавне гортання сторінки
static bool  s2Active   = false;   // чи зараз на screen2
static bool  s2ExitDown = false;   // виходимо вниз (screen2→mainMenu)
static float _mReel = 0.0f;
static int   _mSlideOY = 0; // зміщення mainMenu під час слайду

// Малює іконку i (0/1/2) центрованою в точці (cx, cy) розміром sz×sz
// Використовує nearest-neighbor scaling для бітмапів
static void _drawIcon(int idx, int cx, int cy, int sz) {
  // Параметри оригінальних бітмапів
  // Games:    20×16 (image_game_2_bits,      stride=3)
  // Settings: 16×16 (image_menu_settings_gear_bits, stride=2)
  // Other:    крапки — малюємо окремо
  int ox = cx - sz / 2;
  int oy = cy - sz / 2;

  if (idx == 2) {
    // Other: 3 крапки рівномірно
    int r = sz <= 20 ? 2 : 3;
    int sp = sz / 3;
    u8g2.drawDisc(cx, oy + sp/2,       r);
    u8g2.drawDisc(cx, oy + sz/2,       r);
    u8g2.drawDisc(cx, oy + sz - sp/2,  r);
    return;
  }

  // Параметри вихідного бітмапа
  int srcW = (idx == 0) ? 24 : 16;
  int srcH = 16;
  int srcStride = (srcW + 7) / 8;
  const unsigned char* bmp = (idx == 0) ? image_game_2_bits : image_menu_settings_gear_bits;

  // Вписуємо бітмап у квадрат sz×sz зберігаючи пропорції (fit, не stretch)
  // Масштабуємо по меншому виміру щоб іконка повністю влізала і не обрізалась
  int dstW, dstH;
  if (srcW >= srcH) {
    // ширша або квадратна — обмежуємо по ширині
    dstW = sz;
    dstH = (sz * srcH) / srcW;
    if (dstH < 1) dstH = 1;
  } else {
    // вища — обмежуємо по висоті
    dstH = sz;
    dstW = (sz * srcW) / srcH;
    if (dstW < 1) dstW = 1;
  }
  // Центруємо у квадраті sz×sz по обох осях
  int dox = ox + (sz - dstW) / 2;
  int doy = oy + (sz - dstH) / 2;

  if (dstW == srcW && dstH == srcH) {
    // 1:1 — просто drawXBM
    u8g2.drawXBM(dox, doy, srcW, srcH, bmp);
    return;
  }
  // Nearest-neighbor scale
  for (int py = 0; py < dstH; py++) {
    int sy = py * srcH / dstH;
    for (int px = 0; px < dstW; px++) {
      int sx = px * srcW / dstW;
      if (pgm_read_byte(&bmp[sy * srcStride + sx / 8]) & (1 << (sx & 7)))
        u8g2.drawPixel(dox + px, doy + py);
    }
  }
}

// ── Метеороїди + фонові зірки для головного меню ─────────────────────────────
#define MENU_METEOR_COUNT 5
#define MENU_BGSTAR_COUNT 12
struct MenuStar {
  int16_t  x10;
  int16_t  y10;
  int8_t   vx;
  uint8_t  vy;
  uint8_t  size;
  uint8_t  bphase;
  uint8_t  ttl;
  uint8_t  maxttl;
};
struct BgStar {
  int16_t x10;
  int16_t y10;
  int8_t  vx;   // ×10, від'ємне (дрейф вліво)
  int8_t  vy;   // ×10, невелике (дрейф вниз або вгору)
  uint8_t phase;
};
static MenuStar _stars[MENU_METEOR_COUNT];
static BgStar   _bgStars[MENU_BGSTAR_COUNT];
static bool _starsInited = false;

static uint8_t _sRand(uint8_t &seed) {
  seed = seed * 167 + 31;
  return seed;
}

static void _spawnMeteor(int i, bool fromAny) {
  static uint8_t seed = 73;
  uint8_t spd = 4 + (_sRand(seed) % 5);
  uint8_t angle = _sRand(seed) % 3;
  if (angle == 0)      { _stars[i].vx = -(int8_t)(spd*7/10+2); _stars[i].vy = spd*3/10+1; }
  else if (angle == 1) { _stars[i].vx = -(int8_t)(spd*5/10+1); _stars[i].vy = spd*5/10+1; }
  else                 { _stars[i].vx = -(int8_t)(spd*3/10+1); _stars[i].vy = spd*7/10+2; }
  _stars[i].size = _sRand(seed) % 3;
  if (fromAny) {
    _stars[i].x10 = (_sRand(seed) % 128) * 10;
    _stars[i].y10 = (11 + _sRand(seed) % 42) * 10;
  } else {
    if (_sRand(seed) & 1) {
      _stars[i].x10 = (_sRand(seed) % 140) * 10;
      _stars[i].y10 = 11 * 10;
    } else {
      _stars[i].x10 = 130 * 10;
      _stars[i].y10 = (11 + _sRand(seed) % 42) * 10;
    }
  }
  uint8_t life = 50 + _sRand(seed) % 90;
  _stars[i].ttl = life; _stars[i].maxttl = life;
  _stars[i].bphase = _sRand(seed) & 0x07;
}

static void _initBgStar(int i, bool fromAny) {
  static uint8_t seed2 = 111;
  _bgStars[i].x10  = fromAny ? (_sRand(seed2) % 128) * 10 : 130 * 10;
  _bgStars[i].y10  = (11 + _sRand(seed2) % 42) * 10;
  // Повільний дрейф: vx від -3..-1, vy від -1..+1
  _bgStars[i].vx   = -(int8_t)(1 + _sRand(seed2) % 3);
  _bgStars[i].vy   = (int8_t)((_sRand(seed2) % 3) - 1); // -1, 0, +1
  _bgStars[i].phase = _sRand(seed2);
}

static void _initStarsAll() {
  for (int i = 0; i < MENU_METEOR_COUNT; i++) _spawnMeteor(i, true);
  for (int i = 0; i < MENU_BGSTAR_COUNT;  i++) _initBgStar(i, true);
  _starsInited = true;
}

static void _drawMeteorTail(int hx, int hy, int8_t vx, uint8_t vy, uint8_t size, uint8_t bright) {
  int tailLen = (size == 0) ? 3 : (size == 1) ? 5 : 7;
  float mag = sqrtf((float)(vx*vx + vy*vy));
  if (mag < 0.1f) return;
  float dx = (float)(-vx) / mag;
  float dy = (float)(vy)  / mag;
  for (int t = 1; t <= tailLen; t++) {
    int tx = hx + (int)(dx * t * 1.2f);
    int ty = hy - (int)(dy * t * 1.2f);
    if (tx < 0 || tx > 127 || ty < 11 || ty > 52) continue;
    if (t <= 2)                                      u8g2.drawPixel(tx, ty);
    else if (t <= 4 && (t & 1) == 0)                u8g2.drawPixel(tx, ty);
    else if (t > 4 && bright > 128 && (t & 1) == 1) u8g2.drawPixel(tx, ty);
  }
}

static void _updateDrawStars() {
  if (!_starsInited) _initStarsAll();
  unsigned long now = millis();

  // ── Фонові зірки ────────────────────────────────────────────────────────
  for (int i = 0; i < MENU_BGSTAR_COUNT; i++) {
    _bgStars[i].x10 += _bgStars[i].vx;
    _bgStars[i].y10 += _bgStars[i].vy;
    int bx = _bgStars[i].x10 / 10;
    int by = _bgStars[i].y10 / 10;
    if (bx < 0 || by < 11 || by > 52) _initBgStar(i, false);
    // Мерехтіння
    uint8_t ph = (uint8_t)((now / 150 + _bgStars[i].phase) & 0x0F);
    if (ph < 11 && bx >= 0 && bx < 128 && by >= 11 && by <= 52)
      u8g2.drawPixel(bx, by);
  }

  // ── Метеороїди ───────────────────────────────────────────────────────────
  for (int i = 0; i < MENU_METEOR_COUNT; i++) {
    _stars[i].x10 += _stars[i].vx;
    _stars[i].y10 += _stars[i].vy;
    if (_stars[i].ttl > 0) _stars[i].ttl--;
    int hx = _stars[i].x10 / 10;
    int hy = _stars[i].y10 / 10;
    if (hx < -8 || hx > 135 || hy > 54 || _stars[i].ttl == 0) {
      _spawnMeteor(i, false); continue;
    }
    if (hy < 11) continue;
    uint8_t bright;
    uint8_t age = _stars[i].maxttl - _stars[i].ttl;
    if (age < 8)               bright = age * 32;
    else if (_stars[i].ttl<12) bright = _stars[i].ttl * 21;
    else                       bright = 255;
    uint8_t phase = (uint8_t)((now / 80 + _stars[i].bphase) & 0x07);
    bool headOn = (phase < 6);
    if (bright > 60) _drawMeteorTail(hx, hy, _stars[i].vx, _stars[i].vy, _stars[i].size, bright);
    if (!headOn) continue;
    switch (_stars[i].size) {
      case 0: u8g2.drawPixel(hx, hy); break;
      case 1:
        u8g2.drawPixel(hx, hy);
        if (hx-1>=0)  u8g2.drawPixel(hx-1, hy);
        if (hx+1<128) u8g2.drawPixel(hx+1, hy);
        if (hy-1>=11) u8g2.drawPixel(hx, hy-1);
        if (hy+1<=52) u8g2.drawPixel(hx, hy+1);
        break;
      case 2:
        u8g2.drawPixel(hx, hy);
        if (hx+1<128) u8g2.drawPixel(hx+1, hy);
        if (hy+1<=52) u8g2.drawPixel(hx, hy+1);
        if (hx+1<128 && hy+1<=52) u8g2.drawPixel(hx+1, hy+1);
        if (hx-1>=0)  u8g2.drawPixel(hx-1, hy);
        if (hy-1>=11) u8g2.drawPixel(hx, hy-1);
        break;
    }
  }
}

// ── Верхня сторінка: точний макет drawScreen_2 ──────────────────────────────
// іконки: 0=contrast(x4), 1=LED(x30), 2=bluetooth(x80), 3=wifi(x105)
// (brightness прибрано — воно в налаштуваннях)
static const int S2_COUNT = 5;
static const int S2_FRAME_X[5] = {4, 30, 55, 80, 105};
static const int S2_ICON_Y = 17;
static const char* S2_NAMES[5] = {"Invert","Flashlight","LED","Bluetooth","WiFi"};
// 0=invert, 1=flashlight(layer_34 x30), 2=LED(sun x55), 3=bluetooth, 4=wifi

static float s2SlideY = 64.0f; // slide: +64=входить зверху, 0=на місці, -64=виходить вгору

static void drawScreen2(int oy = -999) {
  if (oy == -999) oy = (int)s2SlideY;
  u8g2.setFontMode(1);
  u8g2.setBitmapMode(1);

  // ── Шапка (зі зміщенням) ─────────────────────────────────────────────────
  u8g2.drawLine(0, 10-oy, 127, 10-oy);
  u8g2.setFont(u8g2_font_profont11_tr);
  u8g2.drawStr(39, 9-oy, "V3.0");
  if (wifiEnabled) u8g2.drawXBM(71, 2-oy, 10, 7, image_wifi_5_bars_bits);

  // Батарейка: та сама що і у drawBattery()
  { int pct = getBatteryPercent();
    u8g2.setDrawColor(1);
    u8g2.drawFrame(108, 1-oy, 18, 8);
    u8g2.drawBox(126, 3-oy, 2, 4);
    int fw = (pct * 16) / 100;
    if(fw > 0) u8g2.drawBox(109, 2-oy, fw, 6);
    u8g2.setFont(u8g2_font_4x6_tf);
    char bbb[8]; sprintf(bbb, "%d%%", pct);
    int btw = strlen(bbb) * 4;
    u8g2.drawStr(106-btw, 8-oy, bbb);
  }

  u8g2.drawXBM(1, 2-oy, 35, 7, image_Layer_21_bits);

  // ── Нижня лінія ───────────────────────────────────────────────────────────
  u8g2.drawLine(0, 56-oy, 127, 56-oy);
  u8g2.drawXBM(22, 58-oy, 5, 6, image_Layer_22_copy_1_bits);
  u8g2.setFont(u8g2_font_4x6_tr);
  u8g2.drawStr(2, 63-oy, "Menu");

  // ── Плавна рамка-курсор ───────────────────────────────────────────────────
  s2IdxF += ((float)s2Idx - s2IdxF) * 0.22f;
  // Snap до цілого значення коли близько — щоб рамка точно стояла на іконці
  if (fabsf(s2IdxF - (float)s2Idx) < 0.08f) s2IdxF = (float)s2Idx;
  float fi = s2IdxF;
  int fxi;
  int fiI = (int)(fi + 0.5f); // nearest integer
  if (fi <= 0)          fxi = S2_FRAME_X[0];
  else if (fi >= S2_COUNT-1) fxi = S2_FRAME_X[S2_COUNT-1];
  else {
    int lo=(int)fi, hi=lo+1;
    fxi = (int)roundf(S2_FRAME_X[lo] + (fi-lo)*(S2_FRAME_X[hi]-S2_FRAME_X[lo]));
  }
  // Курсор — рамка навколо вибраної іконки
  u8g2.drawRFrame(fxi, S2_ICON_Y-oy, 19, 20, 2);

  // ── Іконки ────────────────────────────────────────────────────────────────
  // 0: display_contrast (invert) — іконка завжди однакова, лише A перемикає hardware
  u8g2.drawXBM(6, 19-oy, 15, 16, image_display_contrast_bits);

  // 1: flashlight — layer_34 + frame (завжди так само, A переходить у flashlight)
  u8g2.drawXBM(34, 20-oy, 11, 8, image_Layer_34_bits);
  u8g2.drawFrame(37, 27-oy, 5, 7);

  // 2: LED (sun) — з проміннями якщо ON, без якщо OFF
  if (ledEnabled) {
    u8g2.drawXBM(57, 19-oy, 15, 16, image_display_brightness_bits);
  } else {
    // Тільки центральне коло без проміней
    u8g2.drawCircle(64, 27-oy, 4);
  }

  // 3: bluetooth
  u8g2.drawXBM(83, 19-oy, 14, 16, image_bluetooth_bits);

  // 4: wifi
  u8g2.drawXBM(107, 19-oy, 15, 15, image_wifi_1_bits);

  // ── Назва вибраного (як "WIFI" в оригіналі) ──────────────────────────────
  {
    u8g2.setFont(u8g2_font_helvB08_tr);
    const char* lbl = S2_NAMES[s2Idx];
    int lw = u8g2.getStrWidth(lbl);
    u8g2.drawStr((128-lw)/2, 53-oy, lbl);
  }

}

// Малює контент головного меню зі зміщенням по Y (для slide-анімації)
static void drawMainMenuContent(int oy) {
  u8g2.setFontMode(1);
  u8g2.setBitmapMode(1);
  _updateDrawStars();
  u8g2.drawLine(0, 10+oy, 127, 10+oy);
  u8g2.setFont(u8g2_font_profont11_tr);
  u8g2.drawStr(39, 9+oy, "V3.0");
  if (wifiEnabled) u8g2.drawXBM(80, 2+oy, 10, 8, image_wifi_5_bars_bits);
  u8g2.drawXBM(1, 2+oy, 35, 7, image_Layer_21_bits);
  drawBattery();
  u8g2.drawPixel(70, 3+oy);
  u8g2.drawHLine(69, 4+oy, 3);
  u8g2.drawHLine(68, 5+oy, 5);
  u8g2.drawVLine(70, 3+oy, 3);
  u8g2.drawLine(0, 53+oy, 127, 53+oy);
  const int CX = 64, CY = 31+oy, STEP = 40;
  float offsets[3];
  for (int i = 0; i < 3; i++) offsets[i] = (float)i - _mReel;
  int order[3] = {0, 1, 2};
  for (int a = 0; a < 2; a++)
    for (int b = a+1; b < 3; b++)
      if (fabsf(offsets[order[a]]) < fabsf(offsets[order[b]])) {
        int t = order[a]; order[a] = order[b]; order[b] = t;
      }
  for (int oi = 0; oi < 3; oi++) {
    int i = order[oi];
    float off = offsets[i]; float absOff = fabsf(off);
    if (absOff > 1.6f) continue;
    int screenX = CX + (int)(off * STEP);
    int sz = (int)(36.0f - absOff * 16.0f); if (sz < 10) sz = 10;
    int screenY = CY + (int)(absOff * 4.0f);
    u8g2.setDrawColor(1);
    _drawIcon(i, screenX, screenY, sz);
    if (absOff < 0.3f) {
      int hw = 18, hh = 19;
      u8g2.drawRFrame(screenX-hw, screenY-hh, hw*2, hh*2, 3);
      u8g2.drawRFrame(screenX-hw-1, screenY-hh-1, hw*2+2, hh*2+2, 4);
    }
  }
  const char* labels[3] = {"Games", "Settings", "Other"};
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawStr((128 - u8g2.getStrWidth(labels[mainMenuIndex])) / 2, 61+oy, labels[mainMenuIndex]);
}

void drawMainMenu() {
  u8g2.clearBuffer();
  _mReel += ((float)mainMenuIndex - _mReel) * 0.14f;
  drawMainMenuContent(0);
  u8g2.sendBuffer();
}

void drawGamesList() {
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(40, 8, STR_GAMES);
 u8g2.drawHLine(0, 12, 128);
 gamesMenuPos += (gamesMenuIndex - gamesMenuPos) * 0.45f;
 static float gamesPageOff = 0;
 int gamesPage = (gamesMenuIndex / 4) * 4;
 gamesPageOff += (gamesPage - gamesPageOff) * 0.35f;
 u8g2.setClipWindow(0, 13, 127, 63);
 for(int i = 0; i < gamesListSize; i++) {
  int y = 22 + (int)((i - gamesPageOff) * 12.0f);
  if(y < 13 || y > 63) continue;
  u8g2.drawStr(18, y, gamesList[i].name);
 }
 int cursorY = 22 + (int)((gamesMenuPos - gamesPageOff) * 12.0f);
 u8g2.drawRFrame(7, cursorY - 8, 110, 11, 3);
 u8g2.setMaxClipWindow();
 u8g2.setFont(u8g2_font_4x6_tf);

 drawBattery();
 u8g2.sendBuffer();
}

void drawSettings() {
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(28, 8, STR_SETTINGS);
 u8g2.drawHLine(0, 10, 128);

 #if CFG_USE_NEOPIXEL
 const int SCOUNT    = 8;
 const int LED_BR_IDX = 3;
 const int SLEEP_IDX = 7;
 #else
 const int SCOUNT    = 7;
 const int LED_BR_IDX = -1;
 const int SLEEP_IDX = 6;
 #endif

 settingsMenuPos += (settingsMenuIndex - settingsMenuPos) * 0.45f;
 static float settingsPageOff = 0;
 int settingsPage = (settingsMenuIndex / 4) * 4;
 settingsPageOff += (settingsPage - settingsPageOff) * 0.35f;
 int pageStart = max(0, settingsPage - 1);
 int pageEnd = min(SCOUNT, settingsPage + 6);

 u8g2.setClipWindow(0, 11, 127, 63);
 for(int i = pageStart; i < pageEnd; i++) {
  int y = 21 + (int)((i - settingsPageOff) * 12.0f);
  if(y < 11 || y > 63) continue;
  switch(i) {
   case 0: u8g2.drawStr(8, y, "BRIGHTNESS"); break;
   case 1: u8g2.drawStr(8, y, "VIBRATION"); break;
   case 2: u8g2.drawStr(8, y, "SOUND"); break;
#if CFG_USE_NEOPIXEL
   case 3: u8g2.drawStr(8, y, "LED BRIGHT"); break;
   case 4: u8g2.drawStr(8, y, "BAT.CALIB"); break;
   case 5: u8g2.drawStr(8, y, "SYSTEM INFO"); break;
   case 6: u8g2.drawStr(8, y, "FACTORY RST"); break;
   case 7: u8g2.drawStr(8, y, "SLEEP TMR"); break;
#else
   case 3: u8g2.drawStr(8, y, "BAT.CALIB"); break;
   case 4: u8g2.drawStr(8, y, "SYSTEM INFO"); break;
   case 5: u8g2.drawStr(8, y, "FACTORY RST"); break;
   case 6: u8g2.drawStr(8, y, "SLEEP TMR"); break;
#endif
  }
  char buf[8];
  if(i == 0) {
   int pct = map(displayBrightness, 50, 255, 1, 100);
   sprintf(buf, "%d%%", pct); u8g2.drawStr(100, y, buf);
  } else if(i == 1) {
#if CFG_USE_VIBRO
   u8g2.drawStr(100, y, vibrationEnabled ? "ON" : "OFF");
#else
   u8g2.drawStr(96, y, "N/A");
#endif
  } else if(i == 2) {
   if(buzVol == 0) u8g2.drawStr(100, y, "OFF");
   else { sprintf(buf,"%d/5",buzVol); u8g2.drawStr(100,y,buf); }
#if CFG_USE_NEOPIXEL
  } else if(i == LED_BR_IDX) {
   int pct = map(ledBrightness, 5, 255, 1, 100);
   sprintf(buf, "%d%%", pct); u8g2.drawStr(100, y, buf);
#endif
  } else if(i == SLEEP_IDX) {
   if(ssTimeoutSec == 0) u8g2.drawStr(96, y, "OFF");
   else { sprintf(buf,"%ds",ssTimeoutSec); u8g2.drawStr(100,y,buf); }
  }
 }
 int cursorY = 21 + (int)((settingsMenuPos - settingsPageOff) * 12.0f);
 u8g2.drawRFrame(3, cursorY - 9, 120, 12, 3);
 u8g2.setMaxClipWindow();

 drawBattery();
 u8g2.sendBuffer();
}


void drawOther() {
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(44, 8, STR_OTHER);
 u8g2.drawHLine(0, 12, 128);
 static const char* otherNames[] = {
  STR_INFORMATION, STR_TOOLS, STR_CALCULATOR, STR_STOPWATCH,
  STR_TIMER, STR_BATTERY_M, STR_FILES, STR_CONNECT, STR_FLASHLIGHT,
 };
 otherMenuPos += (otherMenuIndex - otherMenuPos) * 0.45f;
 static float otherPageOff = 0;
 int otherPage = (otherMenuIndex / 4) * 4;
 otherPageOff += (otherPage - otherPageOff) * 0.35f;
 u8g2.setClipWindow(0, 13, 127, 63);
 for(int i = 0; i < otherSize; i++) {
  int y = 22 + (int)((i - otherPageOff) * 13.0f);
  if(y < 13 || y > 63) continue;
  u8g2.drawUTF8(18, y, otherNames[i]);
 }
 int relY = 22 + (int)((otherMenuPos - otherPageOff) * 13.0f);
 u8g2.drawRFrame(7, relY - 8, 110, 11, 3);
 u8g2.setMaxClipWindow();
 u8g2.setFont(u8g2_font_4x6_tf);

 drawBattery();
 u8g2.sendBuffer();
}

void handleMainMenu() {
 unsigned long currentTime = millis();

 if (s2Active) {
  // Slide-in screen2 зверху: 64→0, mainMenu виїжджає вгору синхронно
  s2SlideY += (0.0f - s2SlideY) * 0.22f;

  if (btn(BTN_LEFT) && currentTime - lastMenuPress > 200) {
   s2Idx = (s2Idx - 1 + S2_COUNT) % S2_COUNT;
   menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
  }
  if (btn(BTN_RIGHT) && currentTime - lastMenuPress > 200) {
   s2Idx = (s2Idx + 1) % S2_COUNT;
   menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
  }
  if (btn(BTN_DOWN) && currentTime - lastMenuPress > 250) {
   s2SlideY = 0.0f;
   s2Active = false;
   s2ExitDown = true;
   menuBackBeep(); vibroMenu(20); lastMenuPress = currentTime;
  }
  if (btn(BTN_A) && currentTime - lastMenuPress > 250) {
   menuSelectBeep(); vibroMenu(30); lastMenuPress = currentTime;
   if (s2Idx == 0) {
    invertColors = !invertColors;
    u8g2.sendF("c", invertColors ? 0xA7 : 0xA6);
    saveSettings();
   } else if (s2Idx == 1) {
    currentMode = MODE_FLASHLIGHT;
    lastMenuPress = currentTime;
   } else if (s2Idx == 2) {
    ledEnabled = !ledEnabled;
    #if CFG_USE_NEOPIXEL
    if (!ledEnabled) { strip.setPixelColor(0,0); strip.show(); }
    #endif
    saveSettings();
   } else if (s2Idx == 4) {
    // WiFi іконка — перейти в WiFi-сторінку
    s2Active = false; s2SlideY = -64.0f;
    currentMode = MODE_WIFI;
    wifiJustEntered = true;
    lastMenuPress = currentTime;
    // _wBtnA скинеться в handleWifi через extern — замість цього скидаємо через прапор
   }
  }

  // Slide-in: mainMenu їде ВНИЗ, screen2 заходить ЗНИЗУ
  // s2SlideY: 64→0
  // mainMenu offset = +s2SlideY  → 0→+64 (виїжджає вниз)
  // screen2  offset = s2SlideY-64 → -64→0  (заходить знизу, від'ємне=зверху не те —
  //   тут drawScreen2 отримує oy як зміщення вниз від нормалі, тому знизу = +offset)
  //   але screen2 малює з -oy, тому щоб зайти знизу треба передати -(s2SlideY-64) = 64-s2SlideY
  {
   int mmoy = 64 - (int)s2SlideY;  // mainMenu: 0→+64 (іде вниз)
   int s2oy = -(int)s2SlideY;      // screen2: малює з -s2oy = +s2SlideY (заходить знизу)
   u8g2.clearBuffer();
   drawMainMenuContent(mmoy);
   drawScreen2(s2oy);
   u8g2.sendBuffer();
  }
  return;
 }

 // Slide-out: screen2 іде вниз (s2SlideY: 0→64), mainMenu приходить зверху
 if (s2ExitDown && s2SlideY < 62.0f) {
  s2SlideY += (64.0f - s2SlideY) * 0.22f;
  if (s2SlideY > 62.0f) { s2SlideY = -64.0f; s2ExitDown = false; }
  else {
   int oy = (int)s2SlideY; // 0→64
   // Slide-out: screen2 іде ВГОРУ, mainMenu заходить ЗНИЗУ
   // s2SlideY: 0→64
   // screen2 offset = -(s2SlideY) → 0→-64 (виїжджає вгору, в drawScreen2 малюється як -oy тому передаємо +s2SlideY)
   // mainMenu offset = s2SlideY-64 → -64→0... ні: має заходити знизу: 64→0
   //   mainMenu offset = 64 - s2SlideY → 64→0 (заходить знизу)
   {
    int s2oy = (int)s2SlideY;        // screen2: малює з -s2oy = -s2SlideY (іде вгору)
    int mmoy = 64 - (int)s2SlideY;   // mainMenu: +64→0 (заходить знизу)
    u8g2.clearBuffer();
    drawMainMenuContent(mmoy);
    drawScreen2(s2oy);
    u8g2.sendBuffer();
   }
   return;
  }
 }
 s2SlideY = -64.0f;

 if ((btn(BTN_UP)) && currentTime - lastMenuPress > 200) {
  s2Active = true; s2SlideY = 64.0f; s2IdxF = (float)s2Idx;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if ((btn(BTN_LEFT)) && currentTime - lastMenuPress > 200) {
  mainMenuIndex = (mainMenuIndex - 1 + mainMenuSize) % mainMenuSize;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if ((btn(BTN_DOWN) || btn(BTN_RIGHT)) && currentTime - lastMenuPress > 200) {
  mainMenuIndex = (mainMenuIndex + 1) % mainMenuSize;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if (btn(BTN_A) && currentTime - lastMenuPress > 250) {
  currentMode = mainMenu[mainMenuIndex].mode;
  menuSelectBeep(); vibroMenu(40); lastMenuPress = currentTime;
 }
 drawMainMenu();
}

void handleGamesMenu() {
 unsigned long currentTime = millis();
 // Блокуємо всі кнопки після повернення з гри (захист від фантомних натискань)
 if (currentTime < exitLockUntil) { drawGamesList(); return; }
 if(btn(BTN_UP) && currentTime - lastMenuPress > 200) {
  gamesMenuIndex = (gamesMenuIndex - 1 + gamesListSize) % gamesListSize;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if(btn(BTN_DOWN) && currentTime - lastMenuPress > 200) {
  gamesMenuIndex = (gamesMenuIndex + 1) % gamesListSize;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if(btn(BTN_A) && currentTime - lastMenuPress > 250) {
  currentMode = gamesList[gamesMenuIndex].mode;
  gNeedReset = true; // скидаємо стан гри при наступному запуску
  menuSelectBeep(); vibroMenu(40); lastMenuPress = currentTime;
 }
 if(btn(BTN_B) && currentTime - lastMenuPress > 250) {
  currentMode = MODE_MENU; gamesMenuIndex = 0; gamesMenuPos = 0;
  menuBackBeep(); vibroMenu(25); lastMenuPress = currentTime;
 }
 drawGamesList();
}

void handleSettings() {
 unsigned long currentTime = millis();
 // 0=BRIGHTNESS, 1=VIBRATION, 2=SOUND, 3=LED BRIGHT(NP),
 // 4=BAT.CALIB, 5=SYSINFO, 6=RESET, 7=SLEEP  (LED POWER і INVERT — у верхньому меню)
 #if CFG_USE_NEOPIXEL
 const int SCOUNT      = 8;
 const int LED_BR_IDX  = 3;
 const int LED_ON_IDX  = -1; // прибрано
 const int BAT_IDX     = 4;
 const int SYSINFO_IDX = 5;
 const int RESET_IDX   = 6;
 const int SLEEP_IDX   = 7;
 #else
 const int SCOUNT      = 7;
 const int LED_BR_IDX  = -1;
 const int LED_ON_IDX  = -1;
 const int BAT_IDX     = 3;
 const int SYSINFO_IDX = 4;
 const int RESET_IDX   = 5;
 const int SLEEP_IDX   = 6;
 #endif
 const int SND_IDX = 2;

 if(btn(BTN_UP) && currentTime - lastMenuPress > 200) {
  settingsMenuIndex = (settingsMenuIndex - 1 + SCOUNT) % SCOUNT;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if(btn(BTN_DOWN) && currentTime - lastMenuPress > 200) {
  settingsMenuIndex = (settingsMenuIndex + 1) % SCOUNT;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if(btn(BTN_B) && currentTime - lastMenuPress > 250) {
  currentMode = MODE_MENU;
  menuBackBeep(); vibroMenu(25); lastMenuPress = currentTime;
 }

 if(btn(BTN_RIGHT) && currentTime - lastMenuPress > 180) {
  if(settingsMenuIndex == 0) {
   int pct = min(100, (int)map(displayBrightness,50,255,1,100)+5);
   displayBrightness = map(pct,1,100,50,255);
   u8g2.setContrast(displayBrightness); saveSettings(); vibroMenu(15);
  } else if(settingsMenuIndex == 1) {
   vibrationEnabled = true; saveSettings(); vibroMenu(15);
  } else if(settingsMenuIndex == SND_IDX) {
   if(buzVol < 5) { buzVol++; menuNavBeep(); saveSettings(); vibroMenu(15); }
  } else if(settingsMenuIndex == LED_BR_IDX && LED_BR_IDX >= 0) {
   int pct = min(100, (int)map(ledBrightness,5,255,1,100)+5);
   ledBrightness = (uint8_t)map(pct,1,100,5,255);
   #if CFG_USE_NEOPIXEL
   strip.setBrightness(ledBrightness); strip.show();
   #endif
   saveSettings(); vibroMenu(15);
  } else if(settingsMenuIndex == SLEEP_IDX) {
   const uint8_t steps[] = {0,5,10,15,30,60}; const int ns=6;
   int c=0; for(int i=0;i<ns;i++) if(steps[i]==ssTimeoutSec){c=i;break;}
   ssTimeoutSec=steps[(c+1)%ns]; saveSettings(); menuNavBeep(); vibroMenu(15);
  }
  lastMenuPress = currentTime;
 }

 if(btn(BTN_LEFT) && currentTime - lastMenuPress > 180) {
  if(settingsMenuIndex == 0) {
   int pct = max(1, (int)map(displayBrightness,50,255,1,100)-5);
   displayBrightness = map(pct,1,100,50,255);
   u8g2.setContrast(displayBrightness); saveSettings(); vibroMenu(15);
  } else if(settingsMenuIndex == 1) {
   vibrationEnabled = false; saveSettings(); vibroMenu(15);
  } else if(settingsMenuIndex == SND_IDX) {
   if(buzVol > 0) { buzVol--; if(buzVol>0) menuNavBeep(); saveSettings(); vibroMenu(15); }
  } else if(settingsMenuIndex == LED_BR_IDX && LED_BR_IDX >= 0) {
   int pct = max(1, (int)map(ledBrightness,5,255,1,100)-5);
   ledBrightness = (uint8_t)map(pct,1,100,5,255);
   #if CFG_USE_NEOPIXEL
   strip.setBrightness(ledBrightness); strip.show();
   #endif
   saveSettings(); vibroMenu(15);
  } else if(settingsMenuIndex == SLEEP_IDX) {
   const uint8_t steps[] = {0,5,10,15,30,60}; const int ns=6;
   int c=0; for(int i=0;i<ns;i++) if(steps[i]==ssTimeoutSec){c=i;break;}
   ssTimeoutSec=steps[(c+ns-1)%ns]; saveSettings(); menuNavBeep(); vibroMenu(15);
  }
  lastMenuPress = currentTime;
 }

 if(btn(BTN_A) && currentTime - lastMenuPress > 200) {
  if(settingsMenuIndex == 1) {
   vibrationEnabled = !vibrationEnabled; saveSettings(); vibroMenu(30);
  } else if(settingsMenuIndex == SND_IDX) {
   buzVol = (buzVol == 0) ? 3 : 0;
   if(buzVol) menuSelectBeep(); saveSettings(); vibroMenu(20);
  } else if(settingsMenuIndex == BAT_IDX) {
   inCalibrationMenu = true; vibroMenu(40);
   // ── Debounce: чекаємо відпускання A перед входом у цикл ──────────────
   { unsigned long _ent = millis();
     while(digitalRead(BTN_A)==LOW && millis()-_ent < 800) { esp_task_wdt_reset(); delay(5); }
     delay(80); }
   unsigned long _calLastDraw = 0;
   static unsigned long _bHold = 0;
   _bHold = 0;
   uint8_t _prevPw = 255; // попереднє значення прогресу (255=ще не малювали)
   bool _bWasDown = false;
   while(inCalibrationMenu) {
    esp_task_wdt_reset();
    bool bDown = (digitalRead(BTN_B) == LOW);
    bool aDown = (digitalRead(BTN_A) == LOW);
    unsigned long now = millis();

    // ── Обрахунок утримання B ──────────────────────────────────────────
    if(bDown) {
     if(_bHold == 0) _bHold = now;
    } else {
     if(_bHold > 0 && !_bWasDown) {
      // Короткий тап B — вихід
      inCalibrationMenu = false; vibroMenu(40); _bHold = 0; break;
     }
     _bHold = 0;
     _bWasDown = false;
    }
    unsigned long held = bDown ? (now - _bHold) : 0;

    // ── Прогрес-бар утримання B (малюємо тільки коли px змінився) ──────
    if(bDown && held > 150) {
     uint8_t pw = (uint8_t)min(118UL, held * 118UL / 2000UL);
     if(pw != _prevPw) {
      _prevPw = pw;
      u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
      u8g2.drawStr(2, 8, "BAT. CALIBRATION"); u8g2.drawHLine(0, 10, 128);
      u8g2.drawStr(16, 25, "Hold B to reset");
      u8g2.drawFrame(4, 33, 120, 9);
      if(pw > 0) u8g2.drawBox(5, 34, pw, 7);
      u8g2.setFont(u8g2_font_4x6_tf);
      u8g2.drawStr(35, 52, "Release: cancel");
      u8g2.sendBuffer();
     }
     if(held >= 2000) {
      _bWasDown = true;
      // Скидаємо EEPROM
      for(int i=0;i<20;i++) EEPROM.write(i, 0xFF);
      EEPROM.commit();
      batteryCalibration = 1.067f; _batV=0; _batT=0;
      vibroMenu(150);
      u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
      u8g2.drawStr(18, 20, "EEPROM Reset!");
      u8g2.drawStr(6, 35, "All settings default");
      u8g2.setFont(u8g2_font_4x6_tf);
      u8g2.drawStr(10, 50, "Calib: x1.067 (def)");
      u8g2.sendBuffer(); delay(2500);
      loadSettings();
      inCalibrationMenu = false; _bHold = 0; break;
     }
     delay(8); continue; // не малюємо основний екран поки B утримується
    } else if(!bDown) {
     _prevPw = 255; // скидаємо щоб основний екран перемалювався
    }

    // ── Основний екран (перемальовуємо раз на 200мс) ────────────────────
    if(now - _calLastDraw >= 200) {
     _calLastDraw = now;
     float rawVpin = 0;
     for(int i=0;i<16;i++) rawVpin += analogRead(BAT_ADC);
     rawVpin = (rawVpin/16.0f / 4095.0f) * 3.3f * 2.0f;
     float curV = readBattery();
     u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
     u8g2.drawStr(2, 8, "BAT. CALIBRATION"); u8g2.drawHLine(0, 10, 128);
     u8g2.drawStr(2, 22, "Charge to 100%,");
     u8g2.drawStr(2, 32, "then press A.");
     u8g2.drawStr(2, 42, "Hold B: reset all");
     u8g2.setFont(u8g2_font_4x6_tf);
     char b1[24], b2[24];
     sprintf(b1, "Raw:  %.2fV", rawVpin);
     sprintf(b2, "Cal:  %.2fV  x%.3f", curV, batteryCalibration);
     u8g2.drawStr(2, 53, b1);
     u8g2.drawStr(2, 62, b2);
     u8g2.sendBuffer();
    }

    // ── A — калібрувати (ціль 4.22V) ────────────────────────────────────
    static bool _aPrev = false;
    bool aTap = (aDown && !_aPrev); // тільки передній фронт
    _aPrev = aDown;
    if(aTap) {
     _batV=0; _batT=0;
     uint32_t s=0;
     for(int i=0;i<128;i++) { s+=analogRead(BAT_ADC); delay(1); }
     float rawV = (s/128.0f / 4095.0f) * 3.3f * 2.0f;
     if(rawV > 1.0f) {
      batteryCalibration = 4.22f / rawV;
      if(batteryCalibration < 0.80f) batteryCalibration = 0.80f;
      if(batteryCalibration > 1.30f) batteryCalibration = 1.30f;
     }
     _batV=0; _batT=0; saveSettings(); vibroMenu(100);
     float newV = readBattery();
     u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
     u8g2.drawStr(10, 20, "Calibrated!");
     u8g2.drawStr(4, 32, "Target: 4.22V");
     char cof[24]; sprintf(cof, "Coeff: x%.4f", batteryCalibration);
     char vr[24];  sprintf(vr,  "Result: %.2fV", newV);
     u8g2.drawStr(4, 43, cof);
     u8g2.drawStr(4, 54, vr);
     u8g2.sendBuffer(); delay(3000);
     inCalibrationMenu = false; break;
    }
    delay(8);
   }
  } else if(settingsMenuIndex == SYSINFO_IDX) {
   // System Info — 2 сторінки характеристик
   int siPage = 0;
   bool siExit = false;
   // Чекаємо відпускання A перед входом щоб не вийти одразу
   unsigned long siEntry = millis();
   while((digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) && millis()-siEntry < 600)
    { esp_task_wdt_reset(); delay(5); }
   delay(30);
   unsigned long siDebounce = millis();

   while(!siExit) {
    esp_task_wdt_reset();
    unsigned long siNow = millis();
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(28, 8, "SYSTEM INFO");
    u8g2.drawHLine(0, 10, 128);
    u8g2.setFont(u8g2_font_4x6_tf);
    // Номер сторінки справа у заголовку
    char pgBuf[4]; sprintf(pgBuf, "%d/2", siPage+1);
    u8g2.drawStr(116, 8, pgBuf);

    char buf[36];
    if(siPage == 0) {
     // Сторінка 1: CPU, температура, RAM, Flash, FS
     uint32_t freeHeap  = ESP.getFreeHeap();
     uint32_t totalHeap = ESP.getHeapSize();
     uint32_t flashSize = ESP.getFlashChipSize();
     size_t fsTotal = LittleFS.totalBytes();
     size_t fsUsed  = LittleFS.usedBytes();
     // Автовизначення МК через esp_chip_info
     esp_chip_info_t chip;
     esp_chip_info(&chip);
     const char* chipName = "ESP32";
     if (chip.model == CHIP_ESP32S2)      chipName = "ESP32-S2";
     else if (chip.model == CHIP_ESP32S3) chipName = "ESP32-S3";
     else if (chip.model == CHIP_ESP32C3) chipName = "ESP32-C3";
     else if (chip.model == CHIP_ESP32H2) chipName = "ESP32-H2";
     uint32_t cpuMhz = ESP.getCpuFreqMHz();
     sprintf(buf, "MCU: %s @ %uMHz", chipName, cpuMhz);
     u8g2.drawStr(2, 19, buf);
     u8g2.drawStr(2, 29, "RAM:");
     sprintf(buf, "%uK free / %uK", freeHeap/1024, totalHeap/1024);
     u8g2.drawStr(26, 29, buf);
     u8g2.drawStr(2, 39, "Flash:");
     sprintf(buf, "%uMB", flashSize / (1024*1024));
     u8g2.drawStr(38, 39, buf);
     u8g2.drawStr(2, 49, "Files:");
     sprintf(buf, "%uK / %uK", (unsigned)(fsUsed/1024), (unsigned)(fsTotal/1024));
     u8g2.drawStr(38, 49, buf);
    } else {
     // Сторінка 2: піни / дисплей / версія
     u8g2.drawStr(2, 19, "Display: SH1106 128x64");
     sprintf(buf, "IR LED: GPIO%d", irPin);
     u8g2.drawStr(2, 29, buf);
     sprintf(buf, "WS2812: GPIO%d  Buz: GPIO%d", wsPin, MENU_BUZ_PIN);
     u8g2.drawStr(2, 39, buf);
     // Великий надпис GameOS by Voltimeter
     u8g2.setFont(u8g2_font_7x13B_tf);
     u8g2.drawStr(2, 54, "GameOS by Voltimeter");
    }
    // Підказка навігації внизу
    u8g2.sendBuffer();

    // Навігація з дебаунсом
    if(siNow - siDebounce > 180) {
     bool nb = (digitalRead(BTN_B)==LOW);
     bool nr = (digitalRead(BTN_RIGHT)==LOW);
     bool nd = (digitalRead(BTN_DOWN)==LOW);
     bool nl = (digitalRead(BTN_LEFT)==LOW);
     bool nu = (digitalRead(BTN_UP)==LOW);
     if(nb) { siExit=true; vibroMenu(30); siDebounce=siNow; delay(120); }
     else if((nr||nd) && siPage < 1) { siPage++; vibroMenu(15); siDebounce=siNow; delay(80); }
     else if((nl||nu) && siPage > 0) { siPage--; vibroMenu(15); siDebounce=siNow; delay(80); }
    }
    delay(8);
   }
   lastMenuPress = millis();
   return;
  } else if(settingsMenuIndex == RESET_IDX) {
   // Factory Reset — підтвердження
   bool confirmed = false;
   unsigned long t0 = millis();
   while(millis() - t0 < 5000 && !confirmed) {
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(14, 14, "FACTORY RESET");
    u8g2.drawHLine(0, 17, 128);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(4, 30, "Hold A to confirm");
    u8g2.drawStr(16, 41, "B to cancel");
    // прогрес-бар утримання A
    if(btn(BTN_A)) {
     uint32_t held = (uint32_t)(millis() - t0);
     uint8_t pw = (uint8_t)min((int)118, (int)(held * 118 / 2000));
     u8g2.drawFrame(4, 50, 120, 8);
     u8g2.drawBox(5, 51, pw, 6);
     if(held >= 2000) confirmed = true;
    } else { t0 = millis(); } // скидаємо якщо відпустив
    if(btn(BTN_B)) break;
    u8g2.sendBuffer();
    delay(16);
   }
   if(confirmed) {
    vibroMenu(100);
    // Скидаємо весь EEPROM
    for(int i = 0; i < 512; i++) EEPROM.write(i, 0xFF);
    EEPROM.commit();
    // Видаляємо всі файли з LittleFS
    File root = LittleFS.open("/");
    File f = root.openNextFile();
    while(f) {
     String name = "/" + String(f.name());
     f.close();
     LittleFS.remove(name);
     f = root.openNextFile();
    }
    root.close();
    // Повідомлення і перезавантаження
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(22, 28, "RESET DONE");
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(14, 44, "Restarting...");
    u8g2.sendBuffer();
    delay(2000);
    ESP.restart();
   }
  } else if(settingsMenuIndex == SLEEP_IDX) {
   // Цикл: 0 → 5 → 10 → 15 → 30 → 60 → 0
   const uint8_t steps[] = {0, 5, 10, 15, 30, 60};
   const int nSteps = 6;
   int cur = 0;
   for(int i = 0; i < nSteps; i++) if(steps[i] == ssTimeoutSec) { cur = i; break; }
   cur = (cur + 1) % nSteps;
   ssTimeoutSec = steps[cur];
   saveSettings(); menuSelectBeep(); vibroMenu(30);
  }
  lastMenuPress = currentTime;
 }

 drawSettings();
}
void handleOther() {
 unsigned long currentTime = millis();
 if(btn(BTN_UP) && currentTime - lastMenuPress > 200) {
  otherMenuIndex = (otherMenuIndex - 1 + otherSize) % otherSize;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if(btn(BTN_DOWN) && currentTime - lastMenuPress > 200) {
  otherMenuIndex = (otherMenuIndex + 1) % otherSize;
  menuNavBeep(); vibroMenu(18); lastMenuPress = currentTime;
 }
 if(btn(BTN_A) && currentTime - lastMenuPress > 250) {
  currentMode = otherMenu[otherMenuIndex].mode;
  menuSelectBeep(); vibroMenu(40); lastMenuPress = currentTime;
 }
 if(btn(BTN_B) && currentTime - lastMenuPress > 250) {
  currentMode = MODE_MENU; otherMenuIndex = 0; otherMenuPos = 0;
  setLed(0,0,0);
  #if CFG_USE_NEOPIXEL
  strip.show();
  #endif
  menuBackBeep(); vibroMenu(25); lastMenuPress = currentTime;
 }
 drawOther();
}

void handleCalculator() {
 if(checkExit()) {
 currentMode = MODE_OTHER;
 otherMenuIndex = 1;
 otherMenuPos = 0;
 vibroMenu(40);
 delay(200);
 return;
 }
 
 static float display = 0;
 static float num1 = 0;
 static float num2 = 0;
 static char operation = 0;
 static int cursorX = 0;
 static int cursorY = 0;
 static bool afterDecimal = false;
 static float decimalPlace = 0.1;
 
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(28, 8, STR_CALCULATOR);
 u8g2.drawHLine(0, 10, 128);
 
 u8g2.setFont(u8g2_font_ncenB10_tf);
 char buf[20];
 sprintf(buf, "%.2f", display);
 u8g2.drawStr(35, 22, buf);
 
 u8g2.setFont(u8g2_font_5x7_tf);
 
 const char* keys[] = {
  "1", "2", "3", "+",
  "4", "5", "6", "-",
  "7", "8", "9", "*",
  "C", "0", ",", "/"
 };
 
 int keyW = 22;
 int keyH = 8;
 int startX = 14;
 int startY = 26;
 int gapX = 3;
 int gapY = 2;
 
 for(int row = 0; row < 4; row++) {
 for(int col = 0; col < 4; col++) {
 int index = row * 4 + col;
 int x = startX + col * (keyW + gapX);
 int y = startY + row * (keyH + gapY);
 
 u8g2.drawFrame(x, y, keyW, keyH);
 
 int textX = x + 7;
 if(index == 12) textX = x + 6;
 if(index == 14) textX = x + 6;
 if(index == 15) textX = x + 6;
 
 u8g2.drawStr(textX, y + 6, keys[index]);
 }
 }
 
 
 int cursorDrawX = startX + cursorX * (keyW + gapX);
 int cursorDrawY = startY + cursorY * (keyH + gapY);
 u8g2.drawRFrame(cursorDrawX - 1, cursorDrawY - 1, keyW + 2, keyH + 2, 2);
 
 if(btn(BTN_LEFT) && cursorX > 0) { cursorX--; delay(150); }
 if(btn(BTN_RIGHT) && cursorX < 3) { cursorX++; delay(150); }
 if(btn(BTN_UP) && cursorY > 0) { cursorY--; delay(150); }
 if(btn(BTN_DOWN) && cursorY < 3) { cursorY++; delay(150); }
 
 if(btn(BTN_A)) {
 int keyIndex = cursorY * 4 + cursorX;

 if(keyIndex == 0) {
 if(afterDecimal) {
 display += 1 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 1;
 }
 }
 else if(keyIndex == 1) {
 if(afterDecimal) {
 display += 2 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 2;
 }
 }
 else if(keyIndex == 2) {
 if(afterDecimal) {
 display += 3 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 3;
 }
 }
 else if(keyIndex == 3) { 
 num1 = display; 
 operation = '+'; 
 display = 0; 
 afterDecimal = false; 
 decimalPlace = 0.1; 
 sndCalcOp();
 }
 else if(keyIndex == 4) {
 if(afterDecimal) {
 display += 4 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 4;
 }
 }
 else if(keyIndex == 5) {
 if(afterDecimal) {
 display += 5 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 5;
 }
 }
 else if(keyIndex == 6) {
 if(afterDecimal) {
 display += 6 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 6;
 }
 }
 else if(keyIndex == 7) { 
 num1 = display; 
 operation = '-'; 
 display = 0; 
 afterDecimal = false; 
 decimalPlace = 0.1; 
 sndCalcOp();
 }
 else if(keyIndex == 8) {
 if(afterDecimal) {
 display += 7 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 7;
 }
 }
 else if(keyIndex == 9) {
 if(afterDecimal) {
 display += 8 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 8;
 }
 }
 else if(keyIndex == 10) {
 if(afterDecimal) {
 display += 9 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 9;
 }
 }
 else if(keyIndex == 11) { 
 num1 = display; 
 operation = '*'; 
 display = 0; 
 afterDecimal = false; 
 decimalPlace = 0.1; 
 sndCalcOp();
 }
 else if(keyIndex == 12) { 
 display = 0; 
 num1 = 0; 
 num2 = 0; 
 operation = 0; 
 afterDecimal = false; 
 decimalPlace = 0.1; 
 sndCalcClear();
 }
 else if(keyIndex == 13) {
 if(afterDecimal) {
 display += 0 * decimalPlace;
 decimalPlace *= 0.1;
 } else {
 display = display * 10 + 0;
 }
 }
 else if(keyIndex == 14) {
 afterDecimal = !afterDecimal;
 if(afterDecimal) {
 decimalPlace = 0.1;
 }
 }
 else if(keyIndex == 15) { 
 num1 = display; 
 operation = '/'; 
 display = 0; 
 afterDecimal = false; 
 decimalPlace = 0.1; 
 sndCalcOp();
 }
 else { sndCalcKey(); } // цифри та .

 delay(150);
 }
 
 if(btn(BTN_B)) {
 num2 = display;
 bool divZero = (operation == '/' && num2 == 0);
 if(operation == '+') display = num1 + num2;
 else if(operation == '-') display = num1 - num2;
 else if(operation == '*') display = num1 * num2;
 else if(operation == '/') display = (num2 != 0) ? num1 / num2 : 0;
 operation = 0; // Скидаємо операцію
 afterDecimal = false;
 decimalPlace = 0.1;
 if(divZero) sndCalcError(); else sndCalcEqual();
 vibroMenu(30);
 delay(150);
 }
 
 drawBattery();
 u8g2.sendBuffer();
}

void handleBatteryInfo() {
 if(checkExit()) return;

 float voltage = readBattery();
 int   percent = getBatteryPercent();

 // Звукове сповіщення при відкритті (раз при вході)
 static bool _batSndPlayed = false;
 static GameMode _batPrevMode = MODE_MENU;
 if (_batPrevMode != MODE_BATTERY_INFO) { _batSndPlayed = false; _batPrevMode = MODE_BATTERY_INFO; }
 if (!_batSndPlayed) {
  _batSndPlayed = true;
  if (percent <= 20) { delay(200); sndBatLow(); }
  else if (percent >= 99) { delay(200); sndBatFull(); }
 }

 u8g2.clearBuffer();

 // ── Header ───────────────────────────────────────────────────
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(30, 8, "BATTERY INFO");
 u8g2.drawHLine(0, 10, 128);

 // ── Battery body: без заливки, тільки рамка і смайлик ────────
 const int bx=4, by=13, bw=27, bh=39;
 // Positive terminal
 u8g2.drawBox(bx+9, by-3, 9, 4);
 // Outer frame
 u8g2.drawFrame(bx, by, bw, bh);

 // ── Face — завжди білим, без заливки ──────────────────────────
 {
  int cx   = bx + bw/2;  // ≈ 17
  int eyeY = by + 13;
  int mthY = by + 25;

  u8g2.setDrawColor(1);

  // "+" — ліве oko: хрестик 5×3
  u8g2.drawHLine(cx-9, eyeY,   5);   // горизонталь
  u8g2.drawVLine(cx-7, eyeY-1, 3);   // вертикаль

  // "-" — праве oko: рискa 5px
  u8g2.drawHLine(cx+3, eyeY,   5);

  // Рот
  if(percent >= 70) {
   // Посмішка
   u8g2.drawLine(cx-4, mthY,   cx-2, mthY+2);
   u8g2.drawLine(cx-2, mthY+2, cx+2, mthY+2);
   u8g2.drawLine(cx+2, mthY+2, cx+4, mthY);
  } else if(percent >= 35) {
   // Пряма
   u8g2.drawHLine(cx-4, mthY+1, 9);
  } else {
   // Сумна
   u8g2.drawLine(cx-4, mthY+2, cx-2, mthY);
   u8g2.drawLine(cx-2, mthY,   cx+2, mthY);
   u8g2.drawLine(cx+2, mthY,   cx+4, mthY+2);
  }
 }

 // ── Speech bubble: x=35..126, y=13..50 ──────────────────────
 const int sx=35, sy=13, sw=91, sh=38;
 u8g2.drawRFrame(sx, sy, sw, sh, 3);
 // Tail arrow left
 u8g2.drawLine(sx,   sy+sh/2-3, sx-5, sy+sh/2);
 u8g2.drawLine(sx,   sy+sh/2+3, sx-5, sy+sh/2);
 u8g2.setDrawColor(0); u8g2.drawVLine(sx, sy+sh/2-2, 5); u8g2.setDrawColor(1);

 u8g2.setFont(u8g2_font_4x6_tf);
 const char *l1, *l2, *l3;
 char vb[10]; sprintf(vb, "%.2fV", voltage);
 if     (percent>=90){l1="Fully charged!"; l2="Ready to go!";  l3="";}
 else if(percent>=70){l1="Feeling great!"; l2="Plenty left.";  l3=vb;}
 else if(percent>=50){l1="Doing fine.";    l2="Half-way.";     l3=vb;}
 else if(percent>=35){l1="Getting tired."; l2="Charge soon?";  l3=vb;}
 else if(percent>=20){l1="Low battery!";   l2="Please charge"; l3="me now!";}
 else if(percent>=10){l1="CRITICAL!";      l2="Almost dead!";  l3=vb;}
 else                {l1="DYING...";       l2="Plug me in!!!"; l3=vb;}
 u8g2.drawStr(sx+5, sy+11, l1);
 u8g2.drawStr(sx+5, sy+21, l2);
 if(l3[0]) u8g2.drawStr(sx+5, sy+31, l3);

 // ── Bottom ────────────────────────────────────────────────────
 u8g2.setFont(u8g2_font_4x6_tf);
 char vbuf[20]; sprintf(vbuf, "%s  %d%%", vb, percent);
 u8g2.drawStr(3, 62, vbuf);
 u8g2.drawStr(80, 62, "B:back");

 u8g2.sendBuffer();

 if(btn(BTN_B)) {
  currentMode=MODE_OTHER; otherMenuIndex=4; otherMenuPos=0; vibroMenu(40); delay(200);
 }
}

void handleTimer() {
 if(checkExit()) return;
 static unsigned long timerDuration = 0;
 static unsigned long timerStart = 0;
 static bool timerRunning = false;
 static int timerMinutes = 1;
 static int timerSeconds = 0;
 static int selectMode = 0;
 static unsigned long timLastPress = 0;
 unsigned long timNow = millis();

 if(!timerRunning) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawUTF8(44, 8, STR_TIMER);
  u8g2.drawHLine(0, 10, 128);
  u8g2.setFont(u8g2_font_ncenB14_tf);
  char buf[20]; sprintf(buf, "%02d:%02d", timerMinutes, timerSeconds);
  // Вирахуємо реальну позицію кожної групи цифр для точного підкреслення
  char mmBuf[4]; sprintf(mmBuf, "%02d", timerMinutes);
  char sepBuf[4] = ":";
  char ssBuf[4]; sprintf(ssBuf, "%02d", timerSeconds);
  int mmW  = u8g2.getStrWidth(mmBuf);
  int sepW = u8g2.getStrWidth(sepBuf);
  int ssW  = u8g2.getStrWidth(ssBuf);
  int totalW = mmW + sepW + ssW;
  int startX = (128 - totalW) / 2;
  u8g2.drawStr(startX, 38, buf);
  // Підкреслення точно під активним полем
  if(selectMode == 0) u8g2.drawHLine(startX,            41, mmW);
  else                u8g2.drawHLine(startX + mmW + sepW, 41, ssW);
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawUTF8(4, 55, "</>:field  ^v:value");
  u8g2.drawUTF8(4, 63, "A:start  B:back");
  drawBattery();
  u8g2.sendBuffer();

  if(btn(BTN_UP) && timNow-timLastPress > 120) {
   if(selectMode==0) timerMinutes=min(99,timerMinutes+1);
   else timerSeconds=min(59,timerSeconds+1);
   menuNavBeep(); vibroMenu(15); timLastPress=timNow;
  }
  if(btn(BTN_DOWN) && timNow-timLastPress > 120) {
   if(selectMode==0) timerMinutes=max(0,timerMinutes-1);
   else timerSeconds=max(0,timerSeconds-1);
   menuNavBeep(); vibroMenu(15); timLastPress=timNow;
  }
  if(btn(BTN_LEFT) && timNow-timLastPress > 150) { selectMode=0; timLastPress=timNow; }
  if(btn(BTN_RIGHT) && timNow-timLastPress > 150) { selectMode=1; timLastPress=timNow; }
  if(btn(BTN_A) && timNow-timLastPress > 200) {
   timerDuration=(timerMinutes*60+timerSeconds)*1000;
   timerStart=millis(); timerRunning=true; sndTimerStart();
   menuSelectBeep(); vibroMenu(50); timLastPress=timNow;
  }
  if(btn(BTN_B) && timNow-timLastPress > 150) {
   currentMode=MODE_OTHER; otherMenuIndex=2; otherMenuPos=2;
   menuBackBeep(); vibroMenu(25); timLastPress=timNow;
  }
 } else {
  unsigned long elapsed = millis() - timerStart;
  unsigned long remaining = (timerDuration > elapsed) ? timerDuration - elapsed : 0;
  int mins = remaining / 60000;
  int secs = (remaining % 60000) / 1000;
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawUTF8(44, 8, STR_TIMER);
  u8g2.drawHLine(0, 10, 128);
  u8g2.setFont(u8g2_font_ncenB14_tf);
  char buf[20]; sprintf(buf, "%02d:%02d", mins, secs);
  int tw2 = u8g2.getStrWidth(buf);
  u8g2.drawStr((128 - tw2) / 2, 38, buf);
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawUTF8(20, 55, STR_TIM_STOP);
  drawBattery();
  u8g2.sendBuffer();
  if(remaining == 0) {
   // Сигнал таймера + LED пульси
   sndTimerAlarm();
   for(int i=0;i<6;i++) {
    for(int s2=0;s2<20;s2++) {
     float br = sinf(s2 * 3.14159f / 20.0f);
     setLed((uint8_t)(200*br),0,0);
     delay(15);
    }
   }
   setLed(0,0,0); timerRunning = false;
  } else if(remaining <= 3000 && remaining > 0) {
   // Тік кожну секунду в останні 3 сек
   static unsigned long _lastTick = 0;
   unsigned long _nowMs = millis();
   if(_nowMs - _lastTick >= 1000) { sndTimerTick(); _lastTick = _nowMs; }
  }
  if(btn(BTN_B) && timNow-timLastPress > 150) {
   timerRunning=false; menuBackBeep(); vibroMenu(25); timLastPress=timNow;
  }
 }
}

void handleStopwatch() {
 // checkExit (A+B) — повертаємо в OTHER
 if(checkExit()) {
  currentMode = MODE_OTHER; otherMenuIndex = 3; otherMenuPos = 3;
  return;
 }
 static unsigned long stopwatchStart = 0;
 static bool stopwatchRunning = false;
 static unsigned long stopwatchPaused = 0;
 unsigned long elapsed = stopwatchRunning ? millis() - stopwatchStart + stopwatchPaused : stopwatchPaused;
 int mins = elapsed / 60000;
 int secs = (elapsed % 60000) / 1000;
 int ms_part = (elapsed % 1000) / 10;

 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(30, 8, STR_STOPWATCH);
 u8g2.drawHLine(0, 10, 128);
 u8g2.setFont(u8g2_font_ncenB14_tf);
 char buf[20]; sprintf(buf, "%02d:%02d.%02d", mins, secs, ms_part);
 u8g2.drawStr(15, 38, buf);
 u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(8, 55, stopwatchRunning ? "A:pause  B:back" : "A:start  B:back");
 u8g2.drawUTF8(8, 63, "LEFT:reset");
 drawBattery();
 u8g2.sendBuffer();

 static unsigned long swLastPress = 0;
 unsigned long swNow = millis();
 if(btn(BTN_A) && swNow - swLastPress > 120) {
  if(stopwatchRunning) { stopwatchPaused = elapsed; stopwatchRunning = false; sndSwStop(); }
  else { stopwatchStart = millis(); stopwatchRunning = true; sndSwStart(); }
  vibroMenu(30); swLastPress = swNow;
 }
 if(btn(BTN_LEFT) && swNow - swLastPress > 200) {
  stopwatchRunning = false; stopwatchPaused = 0; stopwatchStart = 0;
  sndSwReset(); vibroMenu(30); swLastPress = swNow;
 }
 if(btn(BTN_B) && swNow - swLastPress > 150) {
  currentMode = MODE_OTHER; otherMenuIndex = 3; otherMenuPos = 3;
  stopwatchRunning = false; stopwatchPaused = 0;
  menuBackBeep(); vibroMenu(25); swLastPress = swNow;
 }
}

namespace Snake {

// ============================================================
//  MissSnake — буквальна копія коду з Arduboy MissSnake
//  Адаптація: Arduboy2/ArduboyPlaytune → ESP32/U8g2/LEDC
// ============================================================

// ---- point (point.h) ----
struct point {
  uint8_t x;
  uint8_t y;
  point() : x(0), y(0) {}
  point(int dx, int dy) : x((uint8_t)((dx+256)%256)), y((uint8_t)((dy+256)%256)) {}
  point& operator=(const point& p) { x=p.x; y=p.y; return *this; }
  point& operator+=(const point& p) { x=(x+p.x)%256; y=(y+p.y)%256; return *this; }
  bool operator==(const point& p) const { return (x==p.x)&&(y==p.y); }
  bool operator!=(const point& p) const { return (x!=p.x)||(y!=p.y); }
  bool within(const point& p1, const point& p2) const {
    return (x>p1.x)&&(x<p2.x)&&(y>p1.y)&&(y<p2.y);
  }
  void replace(const point& p1, const point& p2) {
    x = random(p1.x+1, p2.x);
    y = random(p1.y+1, p2.y);
  }
};

// ---- queue (queue.h) ----
struct queue {
  point items[256];
  uint8_t first;
  uint8_t size;
  queue() : first(0), size(0) {}
  bool full()  const { return (size==255); }
  bool empty() const { return (size==0); }
  bool contains(const point& v) const {
    for (auto i=0; i<size; i++)
      if (items[(first+i)%256]==v) return true;
    return false;
  }
  void reset() { first=0; size=0; }
  const point& operator[](uint8_t index) { return items[(first+index)%256]; }
  void insert(const point& v) {
    if (!full()) { items[(first+size)%256]=v; size++; }
  }
  const point& remove() {
    const point& v=items[first];
    if (!empty()) { first=(first+1)%256; size--; }
    return v;
  }
};

// ---- Snake struct (snake.h) ----
struct SnakeObj {
  point head;
  queue body;
  point direction;
  uint8_t grow;
  void init();
  void move();
  bool checkFood(const point& food) const;
  bool checkBody() const;
  bool checkBorder(const point& p1, const point& p2) const;
  bool checkOverlap(const point& p) const;
};

void SnakeObj::init() {
  direction = point(1, 0); // DIR_RIGHT
  grow = 3;
  head = point(18, 8);    // SNAKE_START
  body.reset();
}
void SnakeObj::move() {
  body.insert(head);
  head += direction;
  if (grow>0) grow--;
  else body.remove();
}
bool SnakeObj::checkFood(const point& food) const { return (head==food); }
bool SnakeObj::checkBorder(const point& p1, const point& p2) const { return !head.within(p1,p2); }
bool SnakeObj::checkBody() const { return body.contains(head); }
bool SnakeObj::checkOverlap(const point& p) const { return body.contains(p); }

// ---- constants (constants.h) ----
static const point DIR_UP    = point( 0,-1);
static const point DIR_DOWN  = point( 0, 1);
static const point DIR_RIGHT = point( 1, 0);
static const point DIR_LEFT  = point(-1, 0);
static const point P1 = point(0, 0);
static const point P2 = point(31,15);
static const point SNAKE_START = point(18,8);
static const uint8_t GAME_FRAME_RATE = 60;
static const uint8_t SNAKE_SPEED_START = 7;
static const uint8_t SNAKE_SPEED_END   = 4;
static const uint16_t SNAKE_SPEED_INCR_COUNTER = 60 * GAME_FRAME_RATE;
static const uint8_t STATE_MAIN_INTRO = 0;
static const uint8_t STATE_GAME_LOOP  = 1;
static const uint8_t STATE_GAME_OVER  = 2;
static const uint8_t SPRITE_SIZE = 4;
static const uint8_t MS_EEPROM_ADDR = 22;

// ---- sprites (sprites.h) ----
// foodSprite: 4 bytes, Arduboy column format (LSB=top row)
// col0=0x06 bits1,2; col1=0x0F bits0-3; col2=0x0F bits0-3; col3=0x06 bits1,2
PROGMEM static const uint8_t msFoodSprite[] = {
  0b00000110,
  0b00001111,
  0b00001111,
  0b00000110
};
// snakeSprite: суцільний 4x4
PROGMEM static const uint8_t msSnakeSprite[] = {
  0b00001111,
  0b00001111,
  0b00001111,
  0b00001111
};
// titleSprite (56x41)
PROGMEM static const uint8_t msTitleSprite[] = {
  0x00,0x00,0x00,0xc0,0xfc,0xfc,0xf0,0x00,0x00,0x00,0x00,0xf0,0xfc,0x1e,0x00,0x00,
  0xf0,0xf0,0x60,0x00,0x00,0x80,0xe0,0x60,0x60,0x60,0xe0,0x00,0x00,0x80,0x80,0x80,
  0x80,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0xff,0xff,0xff,0x07,0x0e,0x1c,0x9c,0x8e,0xbf,0xff,0xfe,0x00,0x3f,
  0xff,0xff,0xf0,0x00,0x07,0x0f,0x1f,0xfc,0xf8,0xe0,0x00,0x1c,0x3e,0x7f,0xf1,0xe1,
  0x81,0x03,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x3c,0x1f,0x0f,0x03,0xf8,0xfe,0xff,0xe7,0xc1,0x81,0x03,0x03,0x00,0x0c,
  0x0f,0x07,0x00,0x00,0x0c,0x1c,0x0e,0x0f,0x07,0x80,0x90,0x30,0x30,0x98,0x9f,0x0f,
  0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xf0,0xf0,0x00,0x00,0x80,0xc0,0x40,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x81,0x81,0xc3,0xe3,0xff,0x7f,0x3e,0x18,0x00,
  0x80,0xf0,0x3f,0xcf,0xfc,0x00,0x80,0xfc,0x7f,0x07,0x03,0x80,0xfc,0xff,0xc1,0xe7,
  0x6e,0x7c,0xf0,0xc0,0x00,0x00,0x00,0xf8,0xff,0x1f,0xf8,0xec,0x86,0x03,0x01,0xf0,
  0xf8,0x3c,0x3c,0x1c,0x0c,0x04,0x00,0x00,
  0x00,0xc0,0x60,0x70,0x3e,0x1f,0x07,0x07,0x07,0x03,0x01,0x00,0x00,0x00,0x3c,0x3e,
  0x1f,0x0f,0x00,0x0f,0x1f,0x1e,0x07,0x01,0x00,0x00,0x3c,0x3f,0x1f,0x01,0x01,0x00,
  0x00,0x00,0x07,0x07,0x00,0x38,0x1f,0x07,0x00,0x00,0x00,0x03,0x1f,0x3e,0x70,0x07,
  0x7f,0x7f,0x73,0x71,0x30,0x20,0x00,0x00,
};
// titleSprite1 (52x64)
PROGMEM static const uint8_t msTitleSprite1[] = {
  0x00,0x00,0x00,0x00,0x00,0x80,0xc0,0xc0,0xe0,0xf0,0xf0,0xf0,0xf0,0xe0,0xe0,0xc0,
  0xc0,0x80,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0xc0,0xf0,0xf8,0xfc,
  0xfc,0xfc,0xfe,0xfe,0xfe,0xfe,0xfe,0x3c,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x07,0x1f,0x1f,0x7f,0xff,0xff,0xfe,0xfc,0xf9,0xfb,0xf7,
  0xe7,0xcf,0xdf,0x1f,0x1f,0x9e,0xc8,0xe0,0xf8,0x38,0xc4,0xcf,0xef,0xff,0xff,0xff,
  0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xf8,0xf0,0xc0,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x0f,0x1f,0xff,0xdf,0x9f,0x3f,0xdf,0xdf,0xdf,0xff,0xe0,
  0xee,0xee,0xff,0xff,0xff,0xfc,0x63,0x0f,0xdf,0xef,0xe7,0xf7,0xf7,0xf7,0xf7,0xe7,
  0xef,0xef,0xff,0xdf,0xbf,0x7f,0xff,0xcf,0x00,0x80,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x40,0x40,0x80,0x00,0x00,0x00,0x5f,0xbf,0xff,0xdf,0xdf,0x3e,0xf0,0xff,0xff,
  0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xfc,0xff,0x1f,0xc7,0xfb,0x7d,0x3f,0xbf,
  0xbf,0xfe,0xde,0xdf,0xcd,0xe3,0xe9,0xcc,0x07,0xe9,0xe7,0xe5,0x86,0x86,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x7e,0x7e,0xfc,0xfd,0xff,0x3b,0x13,0x37,0x61,
  0x0f,0xff,0xff,0xff,0xff,0xff,0x7f,0x7f,0x7f,0xff,0xff,0xff,0xf0,0x03,0xfd,0xfe,
  0xff,0x87,0x87,0x03,0x01,0x01,0x01,0x03,0x83,0xcf,0x50,0x6f,0xef,0xef,0xdf,0xdf,
  0xe0,0xc0,0x00,0x00,
  0x00,0x00,0x00,0x18,0x3c,0xfc,0xfc,0xdf,0xcb,0xe7,0xe8,0xe8,0xf0,0xf8,0xe8,0xef,
  0xed,0xec,0xee,0xee,0xce,0x9f,0x3e,0x7e,0xfe,0xfc,0xfd,0xff,0xf8,0xff,0x7f,0x37,
  0x37,0x97,0xcc,0xe0,0x34,0x1b,0x09,0x0d,0x07,0x06,0x06,0x07,0x03,0x03,0x01,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x7f,0xff,0xff,0xff,0x7f,0x7c,0x3c,0x9f,0xdf,0xdf,0xdf,0x9f,
  0x3f,0x7f,0x7c,0xfc,0xfc,0xff,0xff,0xff,0x60,0x67,0x3f,0x9f,0x47,0x21,0x98,0xe6,
  0xf1,0xf1,0xfd,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x38,0x4e,0x3f,0x01,0x00,0x00,0x06,0x0c,0x08,0xc8,0x09,
  0x09,0xe9,0xe5,0xf4,0xf6,0xfa,0xf9,0xfd,0xfe,0xff,0x01,0xff,0xff,0xff,0xff,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
};
// titleSprite2 (52x64)
PROGMEM static const uint8_t msTitleSprite2[] = {
  0x00,0x00,0x00,0x00,0x00,0x80,0xc0,0xc0,0xe0,0xf0,0xf0,0xf0,0xf0,0xe0,0xe0,0xc0,
  0xc0,0x80,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0xc0,0xf0,0xf8,0xfc,
  0xfc,0xfc,0xfe,0xfe,0xfe,0xfe,0xfe,0x3c,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x07,0x1f,0x1f,0x7f,0xff,0xff,0xfe,0xfc,0xf9,0xfb,0xf7,
  0xe7,0xcf,0xdf,0x1f,0x1f,0x9e,0xc8,0xe0,0xf8,0x38,0xc4,0xcf,0xef,0xff,0xff,0xff,
  0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xf8,0xf0,0xc0,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x0f,0x1f,0xff,0xdf,0x9f,0x3f,0xdf,0xdf,0xdf,0xff,0xe0,
  0xee,0xee,0xff,0xff,0xff,0xfc,0x63,0x0f,0xdf,0xef,0xe7,0xf7,0xf7,0xf7,0xf7,0xe7,
  0xef,0xef,0xff,0xdf,0xbf,0x7f,0xff,0x0f,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x1f,0xbf,0xff,0xdf,0xdf,0x3e,0xf0,0xff,0xff,0xff,
  0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xfc,0xff,0x1f,0xc7,0xfb,0xfd,0xff,0xff,0xff,
  0xfe,0xfe,0xff,0xfd,0xfb,0xef,0xdc,0x3f,0x78,0xa0,0x20,0x80,0x80,0x20,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x20,0x20,0x40,0x10,0x20,0x5c,0x5c,0x3e,0x7f,0xff,0xff,0x7f,0xff,0x61,0x0f,
  0xff,0xff,0xff,0xff,0xff,0x7f,0x7f,0x7f,0xff,0xff,0xff,0xf0,0x0f,0xdf,0xdf,0xdf,
  0xbf,0xbf,0x3f,0x1f,0x1f,0x2f,0x2f,0xa7,0xd7,0x51,0x69,0xe2,0xe8,0xdf,0xdf,0xe0,
  0xc0,0x00,0x00,0x00,
  0x00,0x00,0x00,0x18,0x3c,0xfc,0xfc,0xdf,0xcb,0xe6,0xe8,0xe8,0xf0,0xf8,0xe8,0xef,
  0xed,0xec,0xee,0xee,0xce,0x9f,0x3e,0x7e,0xfe,0xfc,0xfd,0xff,0xf8,0xff,0x7f,0x37,
  0x37,0x97,0xcc,0x60,0x34,0x1b,0x09,0x0d,0x07,0x06,0x06,0x07,0x03,0x03,0x01,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x7f,0xff,0xff,0xff,0x7f,0x7c,0x3c,0x9f,0xdf,0xdf,0xdf,0x9f,
  0x3f,0x7f,0x7c,0xfc,0xfc,0xff,0xff,0xff,0x60,0x67,0xbf,0xdf,0xe7,0xe1,0x04,0xf2,
  0xf9,0xf9,0xfc,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0xfe,0x00,
  0x00,0xff,0xff,0xfe,0xff,0xff,0xff,0xff,0xff,0xff,0x00,0xff,0xff,0xff,0xff,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,
};
// gameoverSprite (116x16)
PROGMEM static const uint8_t msGameoverSprite[] = {
  0xf0,0xf0,0xfc,0xfc,0x0f,0x0f,0xcf,0xcf,0xcf,0xcf,0xcf,0xcf,0x00,0x00,0x00,0xf0,
  0xf0,0xfc,0xfc,0x0f,0x0f,0x0f,0x0f,0x0f,0x0f,0xfc,0xfc,0xf0,0xf0,0x00,0xfc,0xfc,
  0xff,0xff,0x3c,0x3c,0xf0,0xf0,0x3c,0x3c,0xff,0xff,0xfc,0xfc,0x00,0xfc,0xfc,0xff,
  0xff,0xcf,0xcf,0xcf,0xcf,0xcf,0xcf,0x0f,0x0f,0x00,0x00,0x00,0x00,0xf0,0xf0,0xfc,
  0xfc,0x1f,0x0f,0x0f,0x0f,0x0f,0x1f,0xfc,0xfc,0xf0,0xf0,0x00,0xff,0xff,0xfc,0xfc,
  0x00,0x00,0x00,0x00,0x00,0x00,0xfc,0xfc,0xff,0xff,0x00,0xfc,0xfc,0xff,0xff,0xcf,
  0xcf,0xcf,0xcf,0xcf,0xcf,0x0f,0x0f,0x00,0xfc,0xfc,0xff,0xff,0x0f,0x0f,0x0f,0x0f,
  0xff,0xff,0xfc,0xfc,0x0f,0x0f,0x3f,0x3f,0xf0,0xf0,0xf3,0xf3,0xf3,0xf3,0xff,0xff,
  0x3f,0x3f,
  0x00,0xff,0xff,0xff,0xff,0x0f,0x0f,0x0f,0x0f,0x0f,0x0f,0xff,0xff,0xff,0xff,0x00,
  0xff,0xff,0xff,0xff,0x00,0x00,0x03,0x03,0x00,0x00,0xff,0xff,0xff,0xff,0x00,0x3f,
  0x3f,0xff,0xff,0xf3,0xf3,0xf3,0xf3,0xf3,0xf3,0xf0,0xf0,0x00,0x00,0x00,0x00,0x0f,
  0x0f,0x3f,0x3f,0xf8,0xf0,0xf0,0xf0,0xf0,0xf8,0x3f,0x3f,0x0f,0x0f,0x00,0x03,0x03,
  0x0f,0x0f,0x3f,0x3f,0xfc,0xfc,0x3f,0x3f,0x0f,0x0f,0x03,0x03,0x00,0x3f,0x3f,0xff,
  0xff,0xf3,0xf3,0xf3,0xf3,0xf3,0xf3,0xf0,0xf0,0x00,0xff,0xff,0xff,0xff,0x0f,0x0f,
  0x0f,0x0f,0xff,0xf8,0xf8,0xf8,
};
// highscoreSprite (40x6)
PROGMEM static const uint8_t msHighscoreSprite[] = {
  0x3f,0x04,0x04,0x3f,0x00,0x3e,0x00,0x1c,0x22,0x2a,0x3a,0x00,0x3e,0x08,0x08,0x3e,
  0x00,0x00,0x26,0x29,0x29,0x10,0x00,0x1c,0x22,0x22,0x00,0x1c,0x22,0x22,0x1c,0x00,
  0x3e,0x0a,0x0a,0x34,0x00,0x3e,0x2a,0x22,
};
// newhighscoreSprite (61x6)
PROGMEM static const uint8_t msNewhighscoreSprite[] = {
  0x3f,0x02,0x04,0x3f,0x00,0x3e,0x2a,0x22,0x00,0x0e,0x30,0x08,0x30,0x0e,0x00,0x00,
  0x3f,0x04,0x04,0x3f,0x00,0x3e,0x00,0x1c,0x22,0x2a,0x3a,0x00,0x3e,0x08,0x08,0x3e,
  0x00,0x00,0x26,0x29,0x29,0x10,0x00,0x1c,0x22,0x22,0x00,0x1c,0x22,0x22,0x1c,0x00,
  0x3e,0x0a,0x0a,0x34,0x00,0x3e,0x2a,0x22,0x00,0x00,0x2f,0x00,0x2f,
};
// muteSprite (11x7)
PROGMEM static const uint8_t msMuteSprite[] = {
  0x1c,0x1c,0x22,0x41,0x7f,0x00,0x22,0x14,0x08,0x14,0x22,
};

// ---- drawBitmap (Arduboy column-format → U8g2) ----
// Arduboy drawBitmap: ширина w пікселів, висота h пікселів
// Дані: w байтів на кожні 8 рядків (pages), LSB = верхній рядок
static void msDrawBitmap(int16_t x, int16_t y, const uint8_t* bmp, uint8_t w, uint8_t h, uint8_t color) {
  uint8_t pages = (h + 7) / 8;
  for (uint8_t page = 0; page < pages; page++) {
    for (uint8_t col = 0; col < w; col++) {
      uint8_t b = pgm_read_byte(bmp + page * w + col);
      uint8_t rows = (page == pages-1 && h%8 != 0) ? h%8 : 8;
      for (uint8_t bit = 0; bit < rows; bit++) {
        if (b & (1 << bit)) {
          int16_t px = x + col, py = y + page*8 + bit;
          if (px>=0 && px<128 && py>=0 && py<64)
            u8g2.drawPixel(px, py);
        }
      }
    }
  }
}

// ---- beeps (beeps.h) ----
// ── Snake uses global snd* functions defined above ───────────────────────────
static inline void playPressTune() { sndSnakeStart(); }
static inline void playEatTune()   { sndSnakeEat(); }
static inline void playDeadTune()  { sndSnakeDie(); }
static inline void playWinTune()   { sndSnakeWin(); }

// ---- util (util.h) ----
static void printScore(uint8_t x, uint8_t y, uint8_t sc, uint8_t sz) {
  char text[4];
  sprintf(text, "%03u", sc);
  if (sz == 2) u8g2.setFont(u8g2_font_ncenB14_tf);
  else         u8g2.setFont(u8g2_font_5x7_tr);
  u8g2.drawStr(x, y, text);
}

// ---- globals (globals.h) ----
static uint8_t  msHighscore  = 0;
static uint8_t  msScore      = 0;
static uint8_t  msGameState  = STATE_MAIN_INTRO;
static bool     msToBeInit   = true;
static uint8_t  msAnimCounter= 0;
static SnakeObj msSnake;
static point    msFood;

// Їжа не спавниться у score-зоні (top-left 7x3 кліток) і поблизу
static void msFoodRespawn() {
  do {
    msFood.replace(P1, P2);
  } while (msSnake.checkOverlap(msFood) || (msFood.x < 7 && msFood.y < 3));
}
static bool     msNewHighscoreFlag = false;

// game_loop.h statics
static uint16_t msCounter = SNAKE_SPEED_INCR_COUNTER;
static uint8_t  msSpeed   = SNAKE_SPEED_START;

// run() state
bool            msBooted  = false;
static uint32_t msLastFrame = 0;
static uint32_t msFrameCount = 0;

// пауза
static bool     msPaused  = false;

// EEPROM
static void msSave() { EEPROM.write(MS_EEPROM_ADDR, msHighscore); EEPROM.commit(); }
static void msLoad() { uint8_t v=EEPROM.read(MS_EEPROM_ADDR); msHighscore=(v==255)?0:v; }

// everyXFrames (Arduboy еквівалент)
static bool msEveryXFrames(uint8_t n) { return n>0 && (msFrameCount % n)==0; }

// justPressed — edge detection зі статичними масками
static uint8_t msBtnState = 0;
static uint8_t msBtnPrev  = 0;
static void msPollButtons() {
  msBtnPrev  = msBtnState;
  msBtnState = 0;
  if (digitalRead(BTN_UP)   ==LOW) msBtnState |= 0x01;
  if (digitalRead(BTN_DOWN) ==LOW) msBtnState |= 0x02;
  if (digitalRead(BTN_LEFT) ==LOW) msBtnState |= 0x04;
  if (digitalRead(BTN_RIGHT)==LOW) msBtnState |= 0x08;
  if (digitalRead(BTN_A)    ==LOW) msBtnState |= 0x10;
  if (digitalRead(BTN_B)    ==LOW) msBtnState |= 0x20;
}
#define MS_UP    0x01
#define MS_DOWN  0x02
#define MS_LEFT  0x04
#define MS_RIGHT 0x08
#define MS_A     0x10
#define MS_B     0x20
static bool msPressed(uint8_t mask)      { return (msBtnState & mask) != 0; }
static bool msJustPressed(uint8_t mask)  { return (msBtnState & mask) && !(msBtnPrev & mask); }

// ============================================================
//  stateMainIntro (main_intro.h) — буквально
// ============================================================
static void stateMainIntro() {
  // draw title animation
  msDrawBitmap(52, 0, msTitleSprite, 56, 41, 1);

  if (msEveryXFrames(GAME_FRAME_RATE)) msAnimCounter++;

  if (msAnimCounter%4 == 0) msDrawBitmap(0, 0, msTitleSprite2, 52, 64, 1);
  else                      msDrawBitmap(0, 0, msTitleSprite1, 52, 64, 1);

  // draw highscore — label і цифри без перекриття
  msDrawBitmap(60, 43, msHighscoreSprite, 40, 6, 1);  // label спрайт (6px висота)
  u8g2.setFont(u8g2_font_5x7_tr);
  char hsBuf[4]; sprintf(hsBuf, "%03u", msHighscore);
  int hsw = u8g2.getStrWidth(hsBuf);
  u8g2.drawStr(60 + (40 - hsw)/2, 56, hsBuf);         // відцентровано під спрайтом, y=56 (baseline)

  // draw mute icon, if needed
  if (buzVol == 0) msDrawBitmap(116, 0, msMuteSprite, 11, 7, 1);

  // start game: A
  if (msJustPressed(MS_A) && !msPressed(MS_B)) {
    playPressTune();
    msGameState = STATE_GAME_LOOP;
  // reset highscore: B+DOWN (обидві одночасно)
  } else if ((msBtnState & (MS_B|MS_DOWN)) == (MS_B|MS_DOWN)) {
    if (msHighscore > 0) {
      playPressTune();
      msHighscore = 0;
      msSave();
    }
  }
}

// ============================================================
//  Snake ефекти — трейл, очі, пульс їжі, вибух
// ============================================================

// Трейл за головою — зберігаємо 3 попередніх позиції голови
static const uint8_t MS_TRAIL = 3;
static point msTrail[MS_TRAIL];
static uint8_t msTrailHead = 0;

static void msTrailAdd() {
  msTrail[msTrailHead % MS_TRAIL] = msSnake.head;
  msTrailHead++;
}

// Вибух при смерті
static bool msExploding = false;
static uint8_t msExplodeFrame = 0;
struct ExplPt { int8_t dx, dy; uint8_t life; };
static const uint8_t EXPL_PTS = 12;
static ExplPt msExplPts[EXPL_PTS];

static void msStartExplosion() {
  msExploding = true;
  msExplodeFrame = 0;
  for (uint8_t i = 0; i < EXPL_PTS; i++) {
    msExplPts[i].dx = (int8_t)(random(7) - 3);
    msExplPts[i].dy = (int8_t)(random(7) - 3);
    msExplPts[i].life = 8 + random(8);
  }
}

// Анімація +1 при їжі
static int8_t msPlusX = -1, msPlusY = -1;
static uint8_t msPlusLife = 0;

// Flash рамки при їжі
static uint8_t msBorderFlash = 0;

// ============================================================
//  drawGameField — з score, трейлом, очима, ефектами
// ============================================================
static void drawGameField() {
  // Рамка — 2px товщина для кращої видимості (в інверт режимі теж добре видно)
  u8g2.drawFrame(0, 0, 128, 64);
  u8g2.drawFrame(1, 1, 126, 62);

  // Score — лівий верхній кут
  u8g2.setFont(u8g2_font_4x6_tf);
  char sc[4]; sprintf(sc, "%02u", msScore);
  u8g2.drawStr(2, 7, sc);

  if (msBorderFlash > 0) msBorderFlash--;

  // Трейл — малюємо одиночні пікселі (центр клітинки) перед тілом
  for (uint8_t i = 0; i < MS_TRAIL && i < msSnake.body.size + 1; i++) {
    uint8_t idx = (msTrailHead - 1 - i + MS_TRAIL * 4) % MS_TRAIL;
    int tx = msTrail[idx].x * SPRITE_SIZE + SPRITE_SIZE/2;
    int ty = msTrail[idx].y * SPRITE_SIZE + SPRITE_SIZE/2;
    if (i == 0) {
      u8g2.drawPixel(tx-1, ty); u8g2.drawPixel(tx+1, ty);
      u8g2.drawPixel(tx, ty-1); u8g2.drawPixel(tx, ty+1);
    } else if (i == 1) {
      u8g2.drawPixel(tx, ty);
    }
  }

  // Тіло змійки
  for (auto i = 0; i < msSnake.body.size; i++) {
    const point& p = msSnake.body[i];
    msDrawBitmap(p.x*SPRITE_SIZE, p.y*SPRITE_SIZE, msSnakeSprite, SPRITE_SIZE, SPRITE_SIZE, 1);
  }

  // Голова — проста, без очей
  int hx = msSnake.head.x * SPRITE_SIZE;
  int hy = msSnake.head.y * SPRITE_SIZE;
  msDrawBitmap(hx, hy, msSnakeSprite, SPRITE_SIZE, SPRITE_SIZE, 1);

  // Їжа — пульсує (більша кожен парний кадр animCounter)
  int fx = msFood.x * SPRITE_SIZE;
  int fy = msFood.y * SPRITE_SIZE;
  if (msAnimCounter % 2 == 0) {
    msDrawBitmap(fx, fy, msFoodSprite, SPRITE_SIZE, SPRITE_SIZE, 1);
  } else {
    // трохи менша їжа — лише центральний disc
    u8g2.drawDisc(fx + SPRITE_SIZE/2, fy + SPRITE_SIZE/2, 1);
  }

  // +1 анімація над їжею
  if (msPlusLife > 0) {
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(msPlusX, msPlusY - (8 - msPlusLife), "+1");
    msPlusLife--;
  }
}

static void drawExplosion() {
  // draw border dim
  u8g2.drawFrame(2, 2, 124, 60);
  // Score
  u8g2.setFont(u8g2_font_4x6_tf);
  char sc[4]; sprintf(sc, "%02u", msScore);
  u8g2.drawStr(4, 9, sc);

  // Розліт точок від голови
  int cx = msSnake.head.x * SPRITE_SIZE + SPRITE_SIZE/2;
  int cy = msSnake.head.y * SPRITE_SIZE + SPRITE_SIZE/2;
  for (uint8_t i = 0; i < EXPL_PTS; i++) {
    if (msExplPts[i].life > 0) {
      int px = cx + msExplPts[i].dx * msExplodeFrame / 2;
      int py = cy + msExplPts[i].dy * msExplodeFrame / 2;
      if (msExplPts[i].life > 4) u8g2.drawDisc(px, py, 1);
      else u8g2.drawPixel(px, py);
      msExplPts[i].life--;
    }
  }
}

// ============================================================
//  stateGameLoop
// ============================================================
static void stateGameLoop() {
  if (msToBeInit) {
    msSnake.init();
    msFoodRespawn();
    msScore   = 0;
    msCounter = SNAKE_SPEED_INCR_COUNTER;
    msSpeed   = SNAKE_SPEED_START;
    msPaused  = false;
    msToBeInit = false;
    msTrailHead = 0;
    msExploding = false;
    msPlusLife = 0;
    msBorderFlash = 0;
    for (uint8_t i = 0; i < MS_TRAIL; i++) msTrail[i] = msSnake.head;
  }

  // Вибух — показуємо анімацію перед game over
  if (msExploding) {
    u8g2.clearBuffer();
    drawExplosion();
    u8g2.sendBuffer();
    msExplodeFrame++;
    if (msExplodeFrame >= 14) {
      msExploding = false;
      msToBeInit  = true;
      msGameState = STATE_GAME_OVER;
    }
    return;
  }

  // ── Пауза: B → toggle (дебаунс 350ms, JustPressed щоб не спрацьовувало кілька разів) ──
  static unsigned long _msPauseDebounce = 0;
  static bool _msBPrev = false;
  bool _msBCur = (digitalRead(BTN_B) == LOW);
  bool _msBJust = (_msBCur && !_msBPrev);
  _msBPrev = _msBCur;

  if (_msBJust && millis() - _msPauseDebounce > 350) {
    msPaused = !msPaused;
    _msPauseDebounce = millis();
  }

  if (msPaused) {
    // Малюємо екран паузи — кожен кадр (скрінсейвер НЕ активується бо в грі)
    u8g2.clearBuffer();
    drawGameField();
    // Шаховий overlay для затемнення
    for (int y = 0; y < 64; y += 2)
      for (int x = 0; x < 128; x += 2)
        { u8g2.setDrawColor(0); u8g2.drawPixel(x + (y%4==0?0:1), y); u8g2.setDrawColor(1); }
    u8g2.setDrawColor(0); u8g2.drawBox(22, 19, 84, 28); u8g2.setDrawColor(1);
    u8g2.drawRFrame(22, 19, 84, 28, 3);
    u8g2.setFont(u8g2_font_7x14B_tf);
    int pw = u8g2.getStrWidth("PAUSE");
    u8g2.drawStr((128-pw)/2, 33, "PAUSE");
    u8g2.setFont(u8g2_font_4x6_tf);
    const char* hint = "B:resume  A+B:exit";
    u8g2.drawStr((128 - u8g2.getStrWidth(hint))/2, 43, hint);
    u8g2.sendBuffer();

    // A+B = вихід до меню ігор
    bool _msA = (digitalRead(BTN_A)==LOW), _msB2 = (digitalRead(BTN_B)==LOW);
    if (_msA && _msB2) {
      msBooted = false; msPaused = false; _msBPrev = false;
      currentMode = MODE_GAMES;
      while(digitalRead(BTN_A)==LOW||digitalRead(BTN_B)==LOW) delay(10);
      exitLockUntil = millis() + 400;
    }
    return;
  }

  if (msJustPressed(MS_UP))    { if (msSnake.direction != DIR_DOWN)  { msSnake.direction = DIR_UP;    sndSnakeTurn(); } }
  if (msJustPressed(MS_DOWN))  { if (msSnake.direction != DIR_UP)    { msSnake.direction = DIR_DOWN;  sndSnakeTurn(); } }
  if (msJustPressed(MS_LEFT))  { if (msSnake.direction != DIR_RIGHT) { msSnake.direction = DIR_LEFT;  sndSnakeTurn(); } }
  if (msJustPressed(MS_RIGHT)) { if (msSnake.direction != DIR_LEFT)  { msSnake.direction = DIR_RIGHT; sndSnakeTurn(); } }

  if (msEveryXFrames(msSpeed)) {
    msTrailAdd();
    msSnake.move();
    if (msSnake.checkFood(msFood)) {
      msSnake.grow++;
      msScore++;
      do { msFoodRespawn(); } while (false);
      playEatTune();
      msPlusX = msSnake.head.x * SPRITE_SIZE;
      msPlusY = msSnake.head.y * SPRITE_SIZE + SPRITE_SIZE;
      msPlusLife = 8;
      // Автозбереження кожні 5 очок
      if (msScore > msHighscore) { msHighscore = msScore; msSave(); }
      else if (msScore % 5 == 0) { msSave(); }
    }
  }

  if (msSnake.checkBody() || msSnake.checkBorder(P1, P2)) {
    ledFlash(200, 0, 0, 800); // плавний червоний fade при смерті
    msStartExplosion();
  } else {
    if (!ledFlashUpdate()) {
      if (ledEnabled) {
        unsigned long now = millis();
        uint8_t len = msSnake.body.size;
        float t = (float)len / 25.0f;
        if (t > 1.0f) t = 1.0f;
        uint16_t hue = (uint16_t)(21845 - t * 21845);
        uint8_t sat = (uint8_t)(180 + t * 75);
        uint8_t br  = (uint8_t)(120 + 100 * (0.5f + 0.5f * sinf(now / (1200.0f - t * 600.0f))));
        strip.setBrightness(ledBrightness);
        strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, sat, br)));
        strip.show();
      }
    }
    drawGameField();
  }

  msCounter--;
  if (msCounter == 0) {
    if (msSpeed > SNAKE_SPEED_END) msSpeed--;
    msCounter = SNAKE_SPEED_INCR_COUNTER;
  }
}


// ============================================================
//  stateGameOver (game_over.h) — буквально
// ============================================================
static void stateGameOver() {
  if (msToBeInit) {
    if (msScore > msHighscore) {
      msHighscore = msScore;
      msSave();
      msNewHighscoreFlag = true;
      playWinTune();
    } else {
      msNewHighscoreFlag = false;
      playDeadTune();
    }
    msToBeInit = false;
  }

  if (msEveryXFrames(GAME_FRAME_RATE/2)) msAnimCounter++;

  // GAME OVER спрайт зверху
  msDrawBitmap((128-116)/2, 2, msGameoverSprite, 116, 16, 1);

  // бали — великий шрифт, по центру екрану
  {
    char buf[4]; sprintf(buf, "%03u", msScore);
    u8g2.setFont(u8g2_font_ncenB14_tf);
    int sw = u8g2.getStrWidth(buf);
    u8g2.drawStr((128-sw)/2, 42, buf);
  }

  // NEW HIGHSCORE — завжди видно, без мигання
  if (msNewHighscoreFlag) {
    u8g2.setFont(u8g2_font_6x10_tf);
    const char* nhs = "* NEW RECORD *";
    int nw = u8g2.getStrWidth(nhs);
    u8g2.drawStr((128-nw)/2, 62, nhs);
    ledEffectRainbow();
  } else {
    ledEffectPulse(0); // плавний червоний пульс
  }

  // A або B → назад до intro
  if (msJustPressed(MS_A|MS_B)) {
    msToBeInit  = true;
    msGameState = STATE_MAIN_INTRO;
  }
}

// ============================================================
//  run() — точка входу з loop()
// ============================================================
void run() {
  if (!msBooted) {
    msLoad();
    msGameState  = STATE_MAIN_INTRO;
    msToBeInit   = true;
    msAnimCounter = 0;
    msFrameCount  = 0;
    msLastFrame   = millis();
    msBooted      = true;
    // Чекаємо відпускання всіх кнопок (після вибору в меню ігор кнопка ще затиснута)
    unsigned long waitT = millis();
    while ((digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) && millis()-waitT < 800) delay(5);
    delay(50); // додатковий відстій щоб bouncing вщух
    // скидаємо стан кнопок щоб не було фантомного "justPressed"
    msBtnState = 0;
    msBtnPrev  = 0;
  }

  // ~60 fps
  uint32_t now = millis();
  if (now - msLastFrame < 16) return;
  msLastFrame = now;
  msFrameCount++;

  msPollButtons();

  // A+B → вихід до ігор з будь-якого екрану (обидві кнопки одночасно)
  if ((msBtnState & (MS_A|MS_B)) == (MS_A|MS_B)) {
    // Зберігаємо рекорд при виході
    if (msScore > msHighscore) { msHighscore = msScore; }
    msSave();
    msBooted    = false;
    msPaused    = false;
    currentMode = MODE_GAMES;
    while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
    exitLockUntil = millis() + 400;
    return;
  }

  u8g2.clearBuffer();

  uint8_t prevState = msGameState;
  bool msSkipSendBuffer = false;
  switch (msGameState) {
    case STATE_MAIN_INTRO: stateMainIntro(); break;
    case STATE_GAME_LOOP:  msSkipSendBuffer = (msExploding || msPaused); stateGameLoop(); break;
    case STATE_GAME_OVER:  stateGameOver();  break;
  }

  // B в intro → вихід до games, але тільки якщо стейт НЕ змінився на GAME_LOOP цей фрейм
  if (prevState == STATE_MAIN_INTRO && msGameState == STATE_MAIN_INTRO
      && msJustPressed(MS_B) && !msPressed(MS_DOWN)) {
    msBooted    = false;
    currentMode = MODE_GAMES;
    while(digitalRead(BTN_B)==LOW) delay(10);
    exitLockUntil = millis() + 400;
    return;
  }

  ledFlashUpdate(); // плавне згасання LED після спалаху
  if (!msSkipSendBuffer) u8g2.sendBuffer();
}

} // namespace Snake

namespace Pong {
  int ballX, ballY, vX, vY;
  int p1Y, p2Y, s1, s2;
  bool isTwoPlayers, inMenu = true;
  bool aiWillMiss = false;
  int lastBallDirection = 0;
  #define PONG_SUB 4
  #define PONG_RH  16

  // ── ефекти ──────────────────────────────────────────────────
  static const uint8_t TRAIL_LEN = 3;
  struct TrailPt { int x, y; bool active; };
  TrailPt trail[TRAIL_LEN];
  uint8_t trailHead = 0;
  uint8_t flashFrames = 0;
  uint8_t bounceFlash = 0;
  uint8_t bounceY = 0;
  bool bounceTop = false;

  struct BouncePt { int x, y; int8_t vx, vy; uint8_t life; };
  static const uint8_t BOUNCE_PTS = 5;
  BouncePt bouncePts[BOUNCE_PTS];
  bool bouncePtsActive = false;

  void addTrail() {
    trail[trailHead % TRAIL_LEN] = {ballX / PONG_SUB, ballY / PONG_SUB, true};
    trailHead++;
  }

  void drawTrail() {
    // Тільки 2 пікселі одразу за м'ячем — чисто і мінімально
    for (uint8_t i = 1; i <= 2; i++) {
      uint8_t tIdx = (trailHead - 1 - i + TRAIL_LEN * 4) % TRAIL_LEN;
      if (!trail[tIdx].active) continue;
      u8g2.drawPixel(trail[tIdx].x, trail[tIdx].y);
    }
  }

  // +1 анімація рахунку
  struct ScorePop { int x, y; uint8_t life; bool active; };
  ScorePop scorePopP1 = {0,0,0,false};
  ScorePop scorePopP2 = {0,0,0,false};

  // Хвиля по центральній лінії при голі
  uint8_t centerWave = 0;
  bool    centerWaveP1 = false; // true=p1 scored → хвиля вправо

  void drawCenterLine() {
    if (centerWave > 0) {
      // хвиля розходиться від центру
      uint8_t spread = (8 - centerWave) * 4;
      for (int y = 2; y < 63; y += 5) {
        // зміщення y залежно від відстані від spread
        int8_t dy = (abs(y - 32) < (int)spread) ? (centerWaveP1 ? 1 : -1) : 0;
        u8g2.drawVLine(64, y + dy, 3);
      }
      centerWave--;
    } else {
      for (int y = 2; y < 63; y += 5) u8g2.drawVLine(64, y, 3);
    }
  }

  void drawRacket(int x, int y, bool left, bool hit) {
    // Основне тіло ракетки
    u8g2.drawBox(x, y + 1, 3, PONG_RH - 2);
    // Закруглені кінці
    u8g2.drawPixel(x + 1, y);
    u8g2.drawPixel(x + 1, y + PONG_RH - 1);
    // Гайлайт при ударі — зовнішня лінія на 3 фрейми
    if (hit) {
      u8g2.drawVLine(left ? x - 1 : x + 3, y, PONG_RH);
    }
  }

  void init(bool duo) {
    isTwoPlayers = duo;
    s1 = 0; s2 = 0;
    p1Y = 24; p2Y = 24;
    ballX = 64 * PONG_SUB; ballY = 32 * PONG_SUB;
    vX = 2 * PONG_SUB;
    vY = 1 * PONG_SUB;
    if (random(2)) vX = -vX;
    aiWillMiss = false;
    lastBallDirection = 0;
    trailHead = 0;
    flashFrames = 0;
    bounceFlash = 0;
    centerWave = 0;
    scorePopP1.active = false;
    scorePopP2.active = false;
    for (uint8_t i = 0; i < TRAIL_LEN; i++) trail[i].active = false;
    bouncePtsActive = false;
    inMenu = false;
    setLed(0, 0, 180);
  }

  void run() {
    if (currentMode != MODE_PONG) return;

    // Вихід
    if (inMenu) {
      if (btn(BTN_B)) {
        currentMode = MODE_GAMES; inMenu = true;
        while(digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 400; return;
      }
    } else {
      if (btn(BTN_A) && btn(BTN_B)) {
        inMenu = true; currentMode = MODE_GAMES;
        while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 400; return;
      }
    }

    if (inMenu) {
      ledEffectCyan();
      u8g2.clearBuffer();
      u8g2.setFont(u8g2_font_ncenB10_tf);
      int tw = u8g2.getStrWidth("PONG");
      u8g2.drawStr((128-tw)/2, 13, "PONG");
      u8g2.drawHLine(0, 16, 128);
      u8g2.setFont(u8g2_font_6x10_tf);
      u8g2.drawStr(16, 33, "UP     vs Bot");
      u8g2.drawStr(16, 50, "DOWN   2 Players");
      u8g2.setFont(u8g2_font_4x6_tf);
      u8g2.drawStr(43, 62, "B: Back");
      drawBattery();
      u8g2.sendBuffer();
      if (btn(BTN_UP)) { init(false); sndPongStart(); vibroGame(50); delay(150); }
      if (btn(BTN_DOWN)) { init(true); sndPongStart(); vibroGame(50); delay(150); }
      return;
    }

    // ── управління ──────────────────────────────────────────
    if (btn(BTN_UP))   p1Y -= 2;
    if (btn(BTN_DOWN)) p1Y += 2;
    p1Y = constrain(p1Y, 0, 64 - PONG_RH);

    if (isTwoPlayers) {
      if (btn(BTN_A)) p2Y += 2;
      if (btn(BTN_B)) p2Y -= 2;
    } else {
      int currentDirection = (vX > 0) ? 1 : -1;
      if (currentDirection == 1 && lastBallDirection != 1) aiWillMiss = (random(100) < 30);
      lastBallDirection = currentDirection;
      int target = aiWillMiss
        ? (ballY / PONG_SUB) + 20
        : (ballY / PONG_SUB) - PONG_RH / 2;
      if (p2Y < target) p2Y += 3;
      if (p2Y > target) p2Y -= 3;
    }
    p2Y = constrain(p2Y, 0, 64 - PONG_RH);

    addTrail();
    ballX += vX; ballY += vY;

    // Стінки — з частинками замість flash
    if (ballY < 0) {
      ballY = 0; vY = abs(vY); vibroGame(12); sndPongWall();
      bouncePtsActive = true;
      for (uint8_t i = 0; i < BOUNCE_PTS; i++) {
        bouncePts[i] = {ballX/PONG_SUB, 0, (int8_t)(random(5)-2), (int8_t)(random(3)+1), (uint8_t)(3+random(3))};
      }
    }
    if (ballY > 63 * PONG_SUB) {
      ballY = 63 * PONG_SUB; vY = -abs(vY); vibroGame(12); sndPongWall();
      bouncePtsActive = true;
      for (uint8_t i = 0; i < BOUNCE_PTS; i++) {
        bouncePts[i] = {ballX/PONG_SUB, 63, (int8_t)(random(5)-2), (int8_t)(-(random(3)+1)), (uint8_t)(3+random(3))};
      }
    }

    bool hitLeft = false, hitRight = false;
    // Ліва ракетка
    if (vX < 0 && ballX / PONG_SUB <= 7 && ballX / PONG_SUB >= 2) {
      int by = ballY / PONG_SUB;
      if (by >= p1Y && by <= p1Y + PONG_RH) {
        vX = abs(vX); ballX = 8 * PONG_SUB;
        int rel = by - (p1Y + PONG_RH / 2);
        vY = rel * PONG_SUB / 3;
        if (vY == 0) vY = random(2) ? PONG_SUB : -PONG_SUB;
        if (abs(vY) < PONG_SUB / 2) vY = vY > 0 ? PONG_SUB/2 : -PONG_SUB/2;
        hitLeft = true; flashFrames = 5;
        sndPongPaddle();
        ledFlash(0, 220, 255, 120); vibroGame(25);
      }
    }
    // Права ракетка
    if (vX > 0 && ballX / PONG_SUB >= 119 && ballX / PONG_SUB <= 124) {
      int by = ballY / PONG_SUB;
      if (by >= p2Y && by <= p2Y + PONG_RH) {
        vX = -abs(vX); ballX = 118 * PONG_SUB;
        int rel = by - (p2Y + PONG_RH / 2);
        vY = rel * PONG_SUB / 3;
        if (vY == 0) vY = random(2) ? PONG_SUB : -PONG_SUB;
        if (abs(vY) < PONG_SUB / 2) vY = vY > 0 ? PONG_SUB/2 : -PONG_SUB/2;
        hitRight = true; flashFrames = 5;
        sndPongPaddle();
        ledFlash(255, 120, 0, 120); vibroGame(25);
      }
    }

    // Голи
    if (ballX < 0) {
      s2++; ballX = 64 * PONG_SUB; vX = 2 * PONG_SUB;
      centerWave = 8; centerWaveP1 = false;
      scorePopP2 = {90, 12, 10, true};
      sndPongScore();
      ledFlash(255, 0, 0, 500); vibroGame(60); delay(400);
    }
    if (ballX > 128 * PONG_SUB) {
      s1++; ballX = 64 * PONG_SUB; vX = -(2 * PONG_SUB);
      centerWave = 8; centerWaveP1 = true;
      scorePopP1 = {30, 12, 10, true};
      sndPongScore();
      ledFlash(0, 200, 0, 500); vibroGame(60); delay(400);
    }

    // ── малюємо ─────────────────────────────────────────────
    u8g2.clearBuffer();

    // Частинки від відбиття стінки
    if (bouncePtsActive) {
      bool anyAlive = false;
      for (uint8_t i = 0; i < BOUNCE_PTS; i++) {
        if (bouncePts[i].life > 0) {
          u8g2.drawPixel(bouncePts[i].x, bouncePts[i].y);
          bouncePts[i].x += bouncePts[i].vx;
          bouncePts[i].y += bouncePts[i].vy;
          bouncePts[i].life--;
          anyAlive = true;
        }
      }
      if (!anyAlive) bouncePtsActive = false;
    }

    drawCenterLine();

    // Рахунок із pop анімацією
    u8g2.setFont(u8g2_font_6x10_tf);
    char sb[4];
    sprintf(sb, "%d", s1); u8g2.drawStr(48, 10, sb);
    sprintf(sb, "%d", s2); u8g2.drawStr(74, 10, sb);
    // Score pop +1
    u8g2.setFont(u8g2_font_4x6_tf);
    if (scorePopP1.active) {
      u8g2.drawStr(scorePopP1.x, scorePopP1.y - (10 - scorePopP1.life), "+1");
      scorePopP1.life--; if (!scorePopP1.life) scorePopP1.active = false;
    }
    if (scorePopP2.active) {
      u8g2.drawStr(scorePopP2.x, scorePopP2.y - (10 - scorePopP2.life), "+1");
      scorePopP2.life--; if (!scorePopP2.life) scorePopP2.active = false;
    }

    // Трейл
    // Трейл прибрано

    // М'яч — заповнений диск
    int bsx = ballX / PONG_SUB, bsy = ballY / PONG_SUB;
    if (flashFrames > 0) {
      u8g2.drawDisc(bsx, bsy, 3);
      flashFrames--;
    } else {
      u8g2.drawDisc(bsx, bsy, 2);
    }

    // Ракетки
    drawRacket(4, p1Y, true, hitLeft);
    drawRacket(121, p2Y, false, hitRight);

    drawBattery();
    u8g2.sendBuffer();

    // Кінець гри
    if (s1 >= 5 || s2 >= 5) {
      delay(300);
      for (int i = 0; i < 4; i++) {
        ledFlash(255, 220, 0, 180); vibroMenu(80); delay(200);
      }
      inMenu = true;
    }

    ledFlashUpdate();
  }
} // namespace Pong



const unsigned char logo_VL[] PROGMEM = {
 0b00000000, 0b00000000,
 0b11000000, 0b00000110,
 0b01100000, 0b00001100,
 0b00110000, 0b00011000,
 0b00011000, 0b00110000,
 0b00001100, 0b01100000,
 0b00000110, 0b11000000,
 0b00000011, 0b10000000,
 0b00000001, 0b00000000,
 
 0b00000000, 0b00000000,
 0b00011111, 0b11111111,
 0b00011111, 0b11111111,
 0b00000000, 0b00000011,
 0b00000000, 0b00000011,
 0b00001100, 0b01100011,
 0b00011110, 0b11110011,
 0b00111111, 0b11111011,
 0b00000000, 0b00000011,
};

String infoLines[80];
int infoLineCount = 0;
int infoScroll = 0;
unsigned long infoLastPress = 0;

void buildInfoText() {
 infoLineCount = 0;
 const char* lines[] = {
  "",
  "  GameOS  v3.0",
  "  by voltimeter",
  "",
  "=== GAMES ===",
  "Snake  - classic snake",
  "  (port from Arduboy)",
  "Pong   - 1P vs AI / 2P",
  "Space  - Space Invaders",
  "Arkanoid  - 15 levels",
  "Hopper - 3D hop game",
  "  (port from Arduboy)",
  "Flappy - flappy ball",
  "",
  "=== APPS ===",
  "Calculator, Timer",
  "Stopwatch, Flashlight",
  "Files, Battery Info",
  "",
  "=== TOOLS ===",
  "IR TV-Killer",
  "IR Blink / IR Files",
  "LED (WS2812 + D2)",
  "Buzzer melodies",
  "Servo, GPIO, nRF24",
  "",
  "=== NETWORK ===",
  "WiFi AP: GameOS",
  "Pass: 12345678",
  "Web: 192.168.4.1",
  "BLE Scanner",
  "",
  "=== HARDWARE ===",
  "MCU: ESP32 240MHz",
  "Display: SH1106 128x64",
  "LED: WS2812 NeoPixel",
  "IR: GPIO33  BUZ: GPIO5",
  "Battery: Li-Ion 3.7V",
  "6 buttons GPIO13-32",
  "",
  "=== CONTROLS ===",
  "UP/DN - navigate",
  "LT/RT - adjust value",
  "A - confirm / action",
  "B - back / pause",
  "A+B - exit to menu",
  "",
  "=== COMBOS ===",
  "SNAKE: B=pause/resume",
  "SNAKE pause: A+B=exit",
  "PONG: A+B=exit",
  "FILES: A=open",
  "FILES: hold A=delete",
  "FILES: RIGHT=refresh",
  "STOPWATCH: A=start",
  "STOPWATCH: LEFT=reset",
  "TIMER: UP/DN=min",
  "TIMER: LT/RT=sec",
  "FLASH: A=on/off",
  "FLASH: UP=strobe",
  "SETTINGS: LT/RT=tune",
  "SETTINGS: SYS INFO",
  "",
  "=== SCREENSAVER ===",
  "Idle 15s -> screensaver",
  "Any btn = wake up",
  "Disabled in games",
  "",
  "  Enjoy GameOS! :)",
  ""
 };
 int n = sizeof(lines) / sizeof(lines[0]);
 for (int i = 0; i < n && infoLineCount < 80; i++) {
  infoLines[infoLineCount++] = lines[i];
 }
}

void drawVLLogo() {
 int logoX = 20;
 int logoY = 15;
 
 u8g2.drawLine(logoX, logoY, logoX + 20, logoY + 25);
 u8g2.drawLine(logoX + 1, logoY, logoX + 21, logoY + 25);
 u8g2.drawLine(logoX + 2, logoY, logoX + 22, logoY + 25);
 
 u8g2.drawLine(logoX + 40, logoY, logoX + 20, logoY + 25);
 u8g2.drawLine(logoX + 39, logoY, logoX + 19, logoY + 25);
 u8g2.drawLine(logoX + 38, logoY, logoX + 18, logoY + 25);
 
 int lX = logoX + 50;
 u8g2.drawLine(lX, logoY, lX, logoY + 25);
 u8g2.drawLine(lX + 1, logoY, lX + 1, logoY + 25);
 u8g2.drawLine(lX + 2, logoY, lX + 2, logoY + 25);
 
 u8g2.drawLine(lX, logoY + 25, lX + 35, logoY + 25);
 u8g2.drawLine(lX, logoY + 24, lX + 35, logoY + 24);
 u8g2.drawLine(lX, logoY + 23, lX + 35, logoY + 23);
 
 int pulseY = logoY + 12;
 int pulseX = lX + 8;
 u8g2.drawLine(pulseX, pulseY, pulseX + 4, pulseY);
 u8g2.drawLine(pulseX + 4, pulseY, pulseX + 6, pulseY - 6);
 u8g2.drawLine(pulseX + 6, pulseY - 6, pulseX + 8, pulseY + 6);
 u8g2.drawLine(pulseX + 8, pulseY + 6, pulseX + 10, pulseY);
 u8g2.drawLine(pulseX + 10, pulseY, pulseX + 20, pulseY);
}

void handleInformation() {
 if(checkExit()) {
 infoScroll = 0;
 return;
 }
 
 static bool initialized = false;
 if(!initialized) {
 buildInfoText();
 infoScroll = 0;
 initialized = true;
 }
 
 unsigned long now = millis();
 
 if(btn(BTN_DOWN) && now - infoLastPress > 150) {
 if(infoScroll < infoLineCount - 1) {
 infoScroll++;
 vibroMenu(15);
 }
 infoLastPress = now;
 }
 
 if(btn(BTN_UP) && now - infoLastPress > 150) {
 if(infoScroll > 0) {
 infoScroll--;
 vibroMenu(15);
 }
 infoLastPress = now;
 }
 
 if(btn(BTN_B) && now - infoLastPress > 200) {
 currentMode = MODE_OTHER;
 otherMenuIndex = 0;
 otherMenuPos = 0;
 infoScroll = 0;
 initialized = false;
 vibroMenu(40);
 delay(120);
 return;
 }
 
 u8g2.clearBuffer();

 if(infoScroll == 0) {
 drawVLLogo();
 }

 u8g2.setFont(u8g2_font_5x7_tf);
 const int lineH = 9;
 int startY = (infoScroll == 0) ? 46 : 10;
 int maxLines = (infoScroll == 0) ? 2 : 6;

 for(int i = 0; i < maxLines && (infoScroll + i) < infoLineCount; i++) {
 int y = startY + i * lineH;
 if(y > 63) break;
 String line = infoLines[infoScroll + i];
 if(line.length() == 0) continue;
 if(line.indexOf("===") >= 0) {
 int lw = u8g2.getUTF8Width(line.c_str());
 u8g2.drawUTF8((128 - lw) / 2, y, line.c_str());
 } else {
 u8g2.drawUTF8(2, y, line.c_str());
 }
 }


 drawBattery();
 u8g2.sendBuffer();
}

void handleFlashlight() {
 static bool initialized  = false;
 static bool flashlightOn = false;
 static bool strobeMode   = false;
 static float fadeBr   = 0.0f;
 static float strobeBr = 0.0f;
 static bool  blueSent  = false;
 static unsigned long fadeT = 0;

 auto flExit = [&]() {
  flashlightOn=false; strobeMode=false; initialized=false;
  fadeBr=0.0f; strobeBr=0.0f; blueSent=false;
#if CFG_USE_NEOPIXEL
  strip.setBrightness(ledBrightness);
  strip.setPixelColor(0,0); strip.show();
#endif
  if(builtinPin<40){ledcDetachPin(builtinPin);pinMode(builtinPin,OUTPUT);digitalWrite(builtinPin,builtinLedEnabled?HIGH:LOW);}
  u8g2.setContrast(displayBrightness); u8g2.setDrawColor(1);
 };

 if(checkExit()){ flExit(); s2Active=true; s2Idx=1; s2SlideY=0.0f; return; }

 if(!initialized){
  flashlightOn=false; strobeMode=false;
  fadeBr=0.0f; strobeBr=0.0f; blueSent=false;
  initialized=true;
  if(builtinPin<40){ledcSetup(3,1000,8);ledcAttachPin(builtinPin,3);ledcWrite(3,0);}
#if CFG_USE_NEOPIXEL
  strip.setBrightness(255);
  strip.setPixelColor(0, strip.Color(0,6,22));
  strip.show();
  blueSent=true;
#endif
 }

 if(btn(BTN_B)){flExit();currentMode=MODE_MENU;s2Active=true;s2Idx=1;s2SlideY=0.0f;vibroMenu(40);delay(100);return;}
 if(btn(BTN_A)){flashlightOn=!flashlightOn;strobeMode=false;strobeBr=0.0f;blueSent=false;if(flashlightOn)sndFlashOn();else sndFlashOff();vibroMenu(40);delay(150);}
 if(btn(BTN_UP)){strobeMode=!strobeMode;if(strobeMode){flashlightOn=false;fadeBr=0.0f;}else{strobeBr=0.0f;}blueSent=false;vibroMenu(30);delay(150);}

 // ── LED update every 8 ms ─────────────────────────────────────
 {
  unsigned long now2=millis();
  if(now2-fadeT>=8){
   fadeT=now2;
   float activeBr;
   if(strobeMode){
    // Simple 0.8s strobe: 400ms ON, 400ms OFF
    bool strobeOn = (now2 / 400) % 2 == 0;
    strobeBr = strobeOn ? 255.0f : 0.0f;
    fadeBr=0.0f; activeBr=strobeBr;
   } else {
    strobeBr=0.0f;
    float wt=flashlightOn?255.0f:0.0f, step=20.0f;
    if(fadeBr<wt) fadeBr=min(wt,fadeBr+step);
    else if(fadeBr>wt) fadeBr=max(wt,fadeBr-step);
    activeBr=fadeBr;
   }
   uint8_t wb=(uint8_t)activeBr;
#if CFG_USE_NEOPIXEL
   if(wb>2){
    blueSent=false;
    strip.setPixelColor(0,strip.gamma32(strip.Color(wb,wb,wb)));
    strip.show();
   } else if(!blueSent){
    strip.setPixelColor(0,strip.Color(0,6,22));
    strip.show();
    blueSent=true;
   }
   // blueSent==true → NO more show() calls → zero flicker
#endif
   if(builtinPin<40) ledcWrite(3,wb);
   uint8_t dispBr=(uint8_t)(displayBrightness+(255-displayBrightness)*activeBr/255.0f);
   u8g2.setContrast(dispBr);
  }
 }

 // ── Draw ──────────────────────────────────────────────────────
 u8g2.clearBuffer();

 unsigned long nowD = millis();

 // ── FLASHLIGHT title — bottom ────────────────────────────────
 u8g2.setFont(u8g2_font_7x13B_tf);
 int tw = u8g2.getStrWidth("FLASHLIGHT");
 u8g2.drawStr((128 - tw) / 2, 63, "FLASHLIGHT");

 // ── Big ON / OFF / STROBE in center ──────────────────────────
 u8g2.setFont(u8g2_font_ncenB18_tf);
 const char* label = strobeMode ? "STR" : (flashlightOn ? "ON" : "OFF");
 // For STROBE — blink the label at 0.8s (400ms on/off)
 bool showLabel = true;
 if(strobeMode) showLabel = (nowD / 400) % 2 == 0;
 if(showLabel) {
  int lw = u8g2.getStrWidth(label);
  u8g2.drawStr((128 - lw) / 2, 38, label);
 }

 // ── Side hints ───────────────────────────────────────────────
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(2, 10, "A:on/off");
 u8g2.drawStr(2, 18, "UP:strobe");
 u8g2.drawStr(2, 26, "B:back");

 drawBattery();
 u8g2.sendBuffer();
}
namespace Space {
  #define DISPLAY_WIDTH 128
  #define DISPLAY_HEIGHT 64
  #define MAX_STARS 15
  #define MAX_ENEMIES 12
  #define MAX_BULLETS 4
  #define MAX_ENEMY_BULLETS 5
  #define PLAYER_WIDTH 10
  #define PLAYER_HEIGHT 8
  #define ENEMY_WIDTH 8
  #define ENEMY_HEIGHT 6

  enum InvadersState { 
    INVADERS_STATE_MENU, 
    INVADERS_STATE_DIFFICULTY, 
    INVADERS_STATE_PLAYING, 
    INVADERS_STATE_PAUSED,
    INVADERS_STATE_GAMEOVER 
  };
  
  enum GameModeInv { 
    GAMEMODE_CLASSIC, 
    GAMEMODE_EXTREME 
  };

  struct Star { 
    int x, y, brightness; 
  };
  
  struct Bullet { 
    float x, y; 
    bool active; 
  };
  
  struct EnemyBullet { 
    float x, y; 
    bool active; 
  };
  
  struct Enemy { 
    float x, y, vx, vy; 
    bool active; 
    unsigned long last_shot_time; 
  };

  Star _stars[MAX_STARS];
  Bullet _bullets[MAX_BULLETS];
  EnemyBullet _enemy_bullets[MAX_ENEMY_BULLETS];
  Enemy _enemies[MAX_ENEMIES];
  
  int _player_x;
  int _score;
  int _lives;
  InvadersState _state;
  GameModeInv _gamemode;
  unsigned long _last_time;
  unsigned long _last_shot_time;
  unsigned long _enemy_spawn_time;
  unsigned long _game_start_time;
  float _enemy_speed;

  // ── Space highscore (EEPROM addr 70..72) ─────────────────────────────────
  #define SPACE_HS_ADDR  70
  #define SPACE_HS_MAGIC 0xA7
  static uint16_t _highScore = 0;
  static bool     _hsLoaded  = false;

  static void spaceSaveHigh() {
    EEPROM.write(SPACE_HS_ADDR,     SPACE_HS_MAGIC);
    EEPROM.write(SPACE_HS_ADDR + 1, _highScore & 0xFF);
    EEPROM.write(SPACE_HS_ADDR + 2, (_highScore >> 8) & 0xFF);
    EEPROM.commit();
  }
  static void spaceLoadHigh() {
    if (EEPROM.read(SPACE_HS_ADDR) != SPACE_HS_MAGIC) {
      _highScore = 0;
    } else {
      _highScore = (uint16_t)EEPROM.read(SPACE_HS_ADDR + 1)
                 | ((uint16_t)EEPROM.read(SPACE_HS_ADDR + 2) << 8);
    }
    _hsLoaded = true;
  }

  // ── Вибух при знищенні ворога ─────────────────────────────
  #define MAX_EXPL_PTS 8
  struct ExplPt { float x, y, vx, vy; uint8_t life; };
  ExplPt _expl[MAX_EXPL_PTS];

  void spawnExplosion(int cx, int cy) {
    for (uint8_t i = 0; i < MAX_EXPL_PTS; i++) {
      float angle = i * (6.2832f / MAX_EXPL_PTS) + random(10) * 0.1f;
      float spd = 0.6f + random(8) * 0.15f;
      _expl[i] = { (float)cx, (float)cy, cosf(angle)*spd, sinf(angle)*spd, (uint8_t)(5 + random(5)) };
    }
  }

  void updateDrawExplosions() {
    for (uint8_t i = 0; i < MAX_EXPL_PTS; i++) {
      if (_expl[i].life == 0) continue;
      _expl[i].x += _expl[i].vx;
      _expl[i].y += _expl[i].vy;
      _expl[i].life--;
      u8g2.drawPixel((int)_expl[i].x, (int)_expl[i].y);
    }
  }

  // ── Двигун гравця — трейл пікселів ───────────────────────
  #define ENGINE_TRAIL 5
  struct EnginePt { int x, y; uint8_t life; };
  EnginePt _engine[ENGINE_TRAIL];
  uint8_t _engineHead = 0;

  void updateEngineTrail() {
    int ex = _player_x + PLAYER_WIDTH / 2;
    int ey = DISPLAY_HEIGHT - 1;
    _engine[_engineHead % ENGINE_TRAIL] = { ex + (int)(random(3)) - 1, ey, (uint8_t)(3 + random(3)) };
    _engineHead++;
  }

  void drawEngineTrail() {
    for (uint8_t i = 0; i < ENGINE_TRAIL; i++) {
      if (_engine[i].life == 0) continue;
      u8g2.drawPixel(_engine[i].x, _engine[i].y);
      _engine[i].life--;
    }
  }

  // ── LED: багато кольорів, плавно залежать від стану ─────────
  static unsigned long _ledT = 0;
  static float _ledHue = 43690.0f; // стартовий hue (синій)

  void ledSpaceIdle() {
#if CFG_USE_NEOPIXEL
    if (!ledEnabled) return;
    if (ledFlashUpdate()) return;
    unsigned long now = millis();
    if (now - _ledT < 14) return;
    _ledT = now;

    // Швидкість пульсу: прискорюється зі score
    float pulseSpeed = max(220.0f, 950.0f - (_score / 10) * 25.0f);
    float pulse = 0.5f + 0.5f * sinf(now / pulseSpeed);

    uint16_t hue;
    uint8_t  sat = 255;

    if (_lives >= 3) {
      // 3 life: повільний drift по синьо-фіолетово-cyan спектру
      _ledHue += 60.0f; // ~4° за крок = повний оберт ~15 сек
      if (_ledHue > 65536.0f) _ledHue -= 65536.0f;
      hue = (uint16_t)_ledHue;
      // обмежуємо діапазон: 32768–55000 (синій→фіолетовий→cyan)
      uint16_t h2 = 32768 + (uint16_t)((uint32_t)hue % 22232);
      hue = h2;
    } else if (_lives == 2) {
      // 2 life: жовто-помаранчевий пульс
      hue = (uint16_t)(5460 + 3000 * sinf(now / 600.0f)); // жовтий±
      sat = 240;
    } else {
      // 1 life: тривожний червоний, швидший пульс
      hue = 0;
      pulseSpeed = max(150.0f, pulseSpeed * 0.5f);
      pulse = 0.5f + 0.5f * sinf(now / pulseSpeed);
    }

    uint8_t br = (uint8_t)(35 + pulse * 195);
    strip.setBrightness(ledBrightness);
    strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, sat, br)));
    strip.show();
#endif
  }

  void initStars() {
    for (int i = 0; i < MAX_STARS; i++) {
      _stars[i].x = random(0, DISPLAY_WIDTH);
      _stars[i].y = random(0, DISPLAY_HEIGHT);
      _stars[i].brightness = random(0, 3);
    }
  }

  void updateStars() {
    for (int i = 0; i < MAX_STARS; i++) {
      _stars[i].y += (_stars[i].brightness + 1);
      if (_stars[i].y >= DISPLAY_HEIGHT) {
        _stars[i].y = 0;
        _stars[i].x = random(0, DISPLAY_WIDTH);
        _stars[i].brightness = random(0, 3);
      }
    }
  }

  void drawStars() {
    for (int i = 0; i < MAX_STARS; i++) {
      if (_stars[i].brightness == 0) {
        u8g2.drawPixel(_stars[i].x, _stars[i].y);
      } else if (_stars[i].brightness == 1) {
        u8g2.drawPixel(_stars[i].x, _stars[i].y);
        u8g2.drawPixel(_stars[i].x + 1, _stars[i].y);
      } else {
        u8g2.drawBox(_stars[i].x, _stars[i].y, 2, 2);
      }
    }
  }

  void drawPlayer(int x, int y) {
    u8g2.drawTriangle(x + PLAYER_WIDTH / 2, y, x, y + PLAYER_HEIGHT, x + PLAYER_WIDTH, y + PLAYER_HEIGHT);
  }

  void drawEnemy(int x, int y) {
    u8g2.drawTriangle(x + 2, y, x, y + ENEMY_HEIGHT, x + ENEMY_WIDTH, y + ENEMY_HEIGHT);
  }

  void drawMenu() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_ncenB10_tf);
    u8g2.drawStr(20, 15, "SPACE");
    u8g2.drawStr(15, 28, "INVADERS");
    drawPlayer(DISPLAY_WIDTH / 2 - PLAYER_WIDTH / 2, 40);
    drawEnemy(20, 43);
    drawEnemy(DISPLAY_WIDTH - 25, 43);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(38, 58, "A: START");
    // HI score — лівий нижній куток, не вилазить за екран
    if (_highScore > 0) {
      u8g2.setFont(u8g2_font_4x6_tf);
      char hbuf[20];
      sprintf(hbuf, "HI:%u", _highScore);
      // обрізаємо якщо занадто широко (макс 40px зліва)
      int hw = u8g2.getStrWidth(hbuf);
      if (hw > 42) sprintf(hbuf, "HI:%.4u", _highScore); // fallback: 4 знаки
      u8g2.drawStr(0, 63, hbuf);
    }
    drawBattery();
    u8g2.sendBuffer();
  }

  void drawDifficultyMenu() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(18, 8, "DIFFICULTY");
    u8g2.drawHLine(0, 12, 128);
    
    int classicY = 32;
    if (_gamemode == GAMEMODE_CLASSIC) {
      u8g2.drawStr(25, classicY, "> EASY");
    } else {
      u8g2.drawStr(30, classicY, "EASY");
    }
    
    int extremeY = 48;
    if (_gamemode == GAMEMODE_EXTREME) {
      u8g2.drawStr(25, extremeY, "> HARDCORE");
    } else {
      u8g2.drawStr(30, extremeY, "HARDCORE");
    }
    drawBattery();
    u8g2.sendBuffer();
  }

  void resetGame() {
    _score = 0;
    _lives = (_gamemode == GAMEMODE_CLASSIC) ? 3 : 5;
    _player_x = (DISPLAY_WIDTH - PLAYER_WIDTH) / 2;
    _enemy_spawn_time = millis();
    _game_start_time = millis();
    _last_shot_time = 0;
    _enemy_speed = (_gamemode == GAMEMODE_EXTREME) ? 0.8 : 1.0;
    _engineHead = 0;
    
    for (int i = 0; i < MAX_BULLETS; i++) _bullets[i].active = false;
    for (int i = 0; i < MAX_ENEMIES; i++) _enemies[i].active = false;
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) _enemy_bullets[i].active = false;
    for (uint8_t i = 0; i < MAX_EXPL_PTS; i++) _expl[i].life = 0;
    for (uint8_t i = 0; i < ENGINE_TRAIL; i++) _engine[i].life = 0;
    _ledHue = 43690.0f;
    
    int initialEnemies = 5;
    float spd = (_gamemode == GAMEMODE_CLASSIC) ? 0.4f : 0.3f;
    float spy = (_gamemode == GAMEMODE_CLASSIC) ? 0.45f : 0.18f;
    for (int i = 0; i < initialEnemies; i++) {
      _enemies[i].x = random(10, DISPLAY_WIDTH - ENEMY_WIDTH - 10);
      _enemies[i].y = random(5, 15);
      _enemies[i].active = true;
      _enemies[i].vx = random(2) ? spd : -spd;
      _enemies[i].vy = spy;
      _enemies[i].last_shot_time = millis();
    }
  }

  void playerShoot() {
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (!_bullets[i].active) {
        _bullets[i].x = _player_x + PLAYER_WIDTH / 2;
        _bullets[i].y = DISPLAY_HEIGHT - PLAYER_HEIGHT - 2;
        _bullets[i].active = true;
        sndSpaceShoot();
        vibroGame(15);
        break;
      }
    }
  }

  void enemyShoot(int idx) {
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (!_enemy_bullets[i].active) {
        _enemy_bullets[i].x = _enemies[idx].x + ENEMY_WIDTH / 2;
        _enemy_bullets[i].y = _enemies[idx].y + ENEMY_HEIGHT;
        _enemy_bullets[i].active = true;
        break;
      }
    }
  }

  void renderGame() {
    u8g2.clearBuffer();
    drawStars();
    
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.setCursor(2, 7);
    u8g2.print("S:");
    u8g2.print(_score);
    u8g2.setCursor(70, 7);
    u8g2.print("L:");
    u8g2.print(_lives);
    
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) {
        drawEnemy((int)_enemies[i].x, (int)_enemies[i].y);
      }
    }
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        u8g2.drawBox((int)_bullets[i].x, (int)_bullets[i].y, 1, 3);
      }
    }
    
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        u8g2.drawBox((int)_enemy_bullets[i].x, (int)_enemy_bullets[i].y, 1, 2);
      }
    }

    updateDrawExplosions();
    drawEngineTrail();
    drawPlayer(_player_x, DISPLAY_HEIGHT - PLAYER_HEIGHT);
    drawBattery();
    u8g2.sendBuffer();
  }

  void renderGameOver() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_ncenB10_tf);
    u8g2.drawStr(20, 25, "GAME OVER");
    u8g2.setFont(u8g2_font_5x7_tf);
    // Score по центру
    char sbuf[20]; sprintf(sbuf, "Score: %d", _score);
    u8g2.drawStr((128 - u8g2.getStrWidth(sbuf)) / 2, 38, sbuf);
    // Рекорд
    if (_highScore > 0) {
      bool isNew = ((uint16_t)_score == _highScore && _score > 0);
      u8g2.setFont(u8g2_font_4x6_tf);
      if (isNew) {
        const char* nr = "* NEW BEST! *";
        u8g2.drawStr((128 - u8g2.getStrWidth(nr)) / 2, 48, nr);
      } else {
        char hbuf[20]; sprintf(hbuf, "Best: %u", _highScore);
        u8g2.drawStr((128 - u8g2.getStrWidth(hbuf)) / 2, 48, hbuf);
      }
    }
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr((128 - u8g2.getStrWidth("A:RETRY  B:MENU")) / 2, 60, "A:RETRY  B:MENU");
    drawBattery();
    u8g2.sendBuffer();
  }

  void updateGame() {
    if (btn(BTN_LEFT)) {
      _player_x = max(0, _player_x - 3);
    }
    if (btn(BTN_RIGHT)) {
      _player_x = min(DISPLAY_WIDTH - PLAYER_WIDTH, _player_x + 3);
    }
    
    if (btn(BTN_A) && millis() - _last_shot_time > 80) {
      playerShoot();
      _last_shot_time = millis();
    }

    updateEngineTrail();
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        _bullets[i].y -= 4;
        if (_bullets[i].y < 0) _bullets[i].active = false;
      }
    }
    
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        _enemy_bullets[i].y += 2;
        if (_enemy_bullets[i].y >= DISPLAY_HEIGHT) _enemy_bullets[i].active = false;
      }
    }
    
    int activeEnemies = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) activeEnemies++;
    }
    
    // EASY: перші 5 сек — повільний спавн (3000мс), потім частіший (900мс)
    // HARDCORE: стабільний спавн 1200мс
    int spawnDelay;
    if (_gamemode == GAMEMODE_CLASSIC) {
      bool earlyGame = (millis() - _game_start_time < 5000);
      spawnDelay = earlyGame ? 3000 : 900;
    } else {
      spawnDelay = 1200;
    }
    
    if (activeEnemies < 5 && millis() - _enemy_spawn_time > spawnDelay) {
      float spd = (_gamemode == GAMEMODE_CLASSIC) ? 0.4f : 0.3f;
      float spy = (_gamemode == GAMEMODE_CLASSIC) ? 0.45f : 0.18f;
      for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!_enemies[i].active) {
          _enemies[i].x = random(10, DISPLAY_WIDTH - ENEMY_WIDTH - 10);
          _enemies[i].y = random(5, 15);
          _enemies[i].active = true;
          _enemies[i].vx = random(2) ? spd : -spd;
          _enemies[i].vy = spy;
          _enemies[i].last_shot_time = millis();
          break;
        }
      }
      _enemy_spawn_time = millis();
    }
    
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) {
        _enemies[i].x += _enemies[i].vx;
        _enemies[i].y += _enemies[i].vy;
        
        if (_enemies[i].x <= 0 || _enemies[i].x + ENEMY_WIDTH >= DISPLAY_WIDTH) {
          _enemies[i].vx = -_enemies[i].vx;
        }
        
        // CLASSIC: вороги не стріляють, тільки рухаються вниз
        // EXTREME: стрілянина раз на ~2 секунди
        if (_gamemode == GAMEMODE_EXTREME) {
          if (millis() - _enemies[i].last_shot_time > 2000) {
            enemyShoot(i);
            _enemies[i].last_shot_time = millis();
          }
        }
        
        if (_enemies[i].y + ENEMY_HEIGHT >= DISPLAY_HEIGHT) {
          _enemies[i].active = false;
          _lives--;
          sndSpaceBreak();
          vibroGame(100);
          // яскравий червоний спалах — ворог прорвався
          ledFlash(255, 0, 0, 600);
          if (_lives <= 0) {
            sndSpaceOver();
            if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
            _state = INVADERS_STATE_GAMEOVER;
          }
        }
      }
    }
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        for (int j = 0; j < MAX_ENEMIES; j++) {
          if (_enemies[j].active) {
            if (_bullets[i].x >= _enemies[j].x && 
                _bullets[i].x <= _enemies[j].x + ENEMY_WIDTH &&
                _bullets[i].y >= _enemies[j].y && 
                _bullets[i].y <= _enemies[j].y + ENEMY_HEIGHT) {
              _bullets[i].active = false;
              spawnExplosion((int)_enemies[j].x + ENEMY_WIDTH/2, (int)_enemies[j].y + ENEMY_HEIGHT/2);
              _enemies[j].active = false;
              _score += 15;
              sndSpaceKill();
              vibroGame(40);
              // помаранчевий спалах при вбивстві → плавно гасне
              ledFlash(255, 100, 0, 350);
            }
          }
        }
      }
    }
    
    int playerY = DISPLAY_HEIGHT - PLAYER_HEIGHT;
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        if (_enemy_bullets[i].x >= _player_x && 
            _enemy_bullets[i].x <= _player_x + PLAYER_WIDTH &&
            _enemy_bullets[i].y >= playerY) {
          _enemy_bullets[i].active = false;
          _lives--;
          sndSpaceHit();
          vibroGame(120);
          // сильний червоний спалах при попаданні в гравця
          ledFlash(255, 0, 0, 700);
          if (_lives <= 0) {
            sndSpaceOver();
            if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
            _state = INVADERS_STATE_GAMEOVER;
          }
        }
      }
    }
    
    // Плавний LED між подіями — пульс що залежить від life і score
    ledSpaceIdle();
  }

  void init() {
    _state = INVADERS_STATE_MENU;
    _last_time = millis();
    _gamemode = GAMEMODE_CLASSIC;
    initStars();
    resetGame();
    setLed(100, 0, 180);
    if (!_hsLoaded) spaceLoadHigh();
  }

  void run() {
    // A+B одночасно → вихід у меню ігор (зберігаємо рекорд)
    bool _spA = (digitalRead(BTN_A) == LOW), _spB = (digitalRead(BTN_B) == LOW);
    if (_spA && _spB) {
      if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
      currentMode = MODE_GAMES;
      while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
      exitLockUntil = millis() + 400;
      return;
    }

    if(checkExit()) {
      if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; }
      spaceSaveHigh();
      currentMode = MODE_GAMES;
      exitLockUntil = millis() + 400;
      return;
    }

    updateStars();

    // Автозбереження рекорду кожні 10 секунд під час гри
    if (_state == INVADERS_STATE_PLAYING) {
      static unsigned long _spAutoSaveT = 0;
      unsigned long _spNow = millis();
      if (_spNow - _spAutoSaveT >= 10000) {
        _spAutoSaveT = _spNow;
        if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
      }
    }

    switch (_state) {
      case INVADERS_STATE_MENU:
        drawMenu();
        // ── Space меню: плавне переливання по всьому спектру ─────────────────
        {
#if CFG_USE_NEOPIXEL
          if (ledEnabled && !ledFlashUpdate()) {
            static unsigned long _spLedT = 0;
            static uint16_t _spHue = 0;
            unsigned long _t = millis();
            if (_t - _spLedT >= 14) {
              _spLedT = _t;
              _spHue += 180;
              float pulse = 0.55f + 0.45f * sinf(_t / 1100.0f);
              uint8_t br = (uint8_t)(pulse * 200.0f);
              strip.setBrightness(ledBrightness);
              strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(_spHue, 255, br)));
              strip.show();
            }
          } else if (!ledEnabled) {
            strip.setBrightness(0); strip.setPixelColor(0,0); strip.show();
          }
#endif
        }
        {
          static unsigned long _spMenuLk = 0;
          unsigned long _spNow2 = millis();
          if (btn(BTN_A) && _spNow2 - _spMenuLk > 400) {
            _state = INVADERS_STATE_DIFFICULTY;
            sndSpaceStart(); vibroGame(60);
            _spMenuLk = _spNow2; delay(100);
          }
          if (btn(BTN_B) && _spNow2 - _spMenuLk > 300) {
            // Вихід назад до списку ігор
            currentMode = MODE_GAMES;
            gamesMenuIndex = 2; gamesMenuPos = 2;
            menuBackBeep(); vibroGame(30);
            _spMenuLk = _spNow2; delay(150);
          }
        }
        break;
        
      case INVADERS_STATE_DIFFICULTY:
        drawDifficultyMenu();
        ledEffectAurora();
        {
          static unsigned long _spDiffLk = 0;
          unsigned long _spNow3 = millis();
          if ((btn(BTN_UP) || btn(BTN_DOWN)) && _spNow3 - _spDiffLk > 200) {
            _gamemode = (_gamemode == GAMEMODE_CLASSIC) ? GAMEMODE_EXTREME : GAMEMODE_CLASSIC;
            menuNavBeep(); vibroGame(30);
            _spDiffLk = _spNow3; delay(150);
          }
          if (btn(BTN_A) && _spNow3 - _spDiffLk > 300) {
            resetGame();
            _state = INVADERS_STATE_PLAYING;
            sndSpaceLevel(); vibroGame(80);
            _spDiffLk = _spNow3; delay(100);
          }
          if (btn(BTN_B) && _spNow3 - _spDiffLk > 250) {
            _state = INVADERS_STATE_MENU;
            menuBackBeep(); vibroGame(25);
            _spDiffLk = _spNow3; delay(150);
          }
        }
        break;
        
      case INVADERS_STATE_PLAYING:
        _last_time = millis();
        // B → пауза
        if (btn(BTN_B)) {
          _state = INVADERS_STATE_PAUSED;
          menuBackBeep();
          vibroGame(20);
          delay(150);
          break;
        }
        updateGame();
        renderGame();
        break;

      case INVADERS_STATE_PAUSED: {
        static bool _spPauseDrw = false;
        if (!_spPauseDrw) {
          renderGame(); // знімок поточного кадру гри
          u8g2.setDrawColor(0); u8g2.drawBox(18, 18, 92, 30); u8g2.setDrawColor(1);
          u8g2.drawRFrame(18, 18, 92, 30, 3);
          u8g2.setFont(u8g2_font_7x13B_tr);
          int _pw2 = u8g2.getStrWidth("PAUSE");
          u8g2.drawStr((128-_pw2)/2, 31, "PAUSE");
          u8g2.setFont(u8g2_font_4x6_tf);
          const char* _ph2 = "A:resume  B:menu";
          u8g2.drawStr((128-u8g2.getStrWidth(_ph2))/2, 44, _ph2);
          u8g2.sendBuffer();
          _spPauseDrw = true;
        }
        static bool _spPausePrevA = true;
        bool _spA = (digitalRead(BTN_A) == LOW);
        bool _spB = (digitalRead(BTN_B) == LOW);
        if (_spA && !_spPausePrevA) {
          _state = INVADERS_STATE_PLAYING; _spPauseDrw = false; delay(100);
        }
        if (_spB) {
          // Зберігаємо рекорд при виході з паузи
          if ((uint16_t)_score > _highScore) { _highScore=(uint16_t)_score; spaceSaveHigh(); }
          _state = INVADERS_STATE_MENU; _spPauseDrw = false; vibroMenu(20); delay(150);
        }
        _spPausePrevA = _spA;
        break;
      }
        
      case INVADERS_STATE_GAMEOVER:
        renderGameOver();
        ledEffectFire();
        if (btn(BTN_A)) {
          resetGame();
          _state = INVADERS_STATE_PLAYING;
          vibroMenu(50);
          delay(200);
        } else if (btn(BTN_B)) {
          _state = INVADERS_STATE_MENU;
          vibroMenu(50);
          delay(200);
        }
        break;
    }
  }
} // namespace Space
void handleRoot();
void handleFileList();
void handleGetFile();
void handleFileUpload();
void handleFileDelete();
void handleGetSettings();
void handlePostSettings();
void handleSysInfo();
void handleScanWiFi();
void handleScanBLE();
void handleLedControl();
void handleLedReset();
void handleLedColor();
void handleIrFileList();
void handleIrSend();
void handleDisplayMsg();
void handleReboot();
static void addCORS();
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

void initWebServer() {
 if (!LittleFS.begin(true)) {
 Serial.println("[WEB] LittleFS mount failed");
 return;
 }
 server.on("/", HTTP_GET, handleRoot);
 server.on("/api/files", HTTP_GET, handleFileList);
 server.on("/api/file", HTTP_GET, handleGetFile);
 server.on("/api/upload", HTTP_POST, handleFileUpload);
 server.on("/api/delete", HTTP_POST, handleFileDelete);
 server.on("/api/settings", HTTP_GET, handleGetSettings);
 server.on("/api/settings", HTTP_POST, handlePostSettings);
 server.on("/api/sysinfo", HTTP_GET, handleSysInfo);
 server.on("/api/scan_wifi", HTTP_GET, handleScanWiFi);
 server.on("/api/scan_ble", HTTP_GET, handleScanBLE);
 server.on("/api/led", HTTP_POST, handleLedControl);
 server.on("/api/led_reset", HTTP_POST, handleLedReset);
 server.on("/api/led_color", HTTP_POST, handleLedColor);
 server.on("/api/ir_files", HTTP_GET, handleIrFileList);
 server.on("/api/ir_send", HTTP_POST, handleIrSend);
 server.on("/api/display", HTTP_POST, handleDisplayMsg);
 server.on("/api/reboot", HTTP_POST, handleReboot);
 server.onNotFound([](){
 if (server.method() == HTTP_OPTIONS) {
 addCORS(); server.send(204);
 } else {
 server.send(404, "text/plain", "Not found");
 }
 });
 Serial.println("[WEB] Routes registered");
}

static void addCORS() {
 server.sendHeader("Access-Control-Allow-Origin",  "*");
 server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
 server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

static void sendJSON(int code, const String& body) {
 addCORS();
 server.send(code, "application/json", body);
}

void handleSysInfo() {
 unsigned long upSec = millis() / 1000;
 char upbuf[16];
 sprintf(upbuf, "%02lu:%02lu:%02lu", upSec/3600, (upSec%3600)/60, upSec%60);

 // Температура чіпа ESP32 (внутрішній датчик)
 float espTempC = readChipTemp();
 char tempBuf[8];
 dtostrf(espTempC, 4, 1, tempBuf);

 String j = "{";
 j += "\"uptime\":\""  + String(upbuf) + "\",";
 j += "\"heap_free\":"  + String(ESP.getFreeHeap()) + ",";
 j += "\"heap_total\":"  + String(ESP.getHeapSize()) + ",";
 j += "\"flash_size\":"  + String(ESP.getFlashChipSize()) + ",";
 j += "\"cpu_freq\":"  + String(ESP.getCpuFreqMHz()) + ",";
 j += "\"esp_temp\":"   + String(tempBuf) + ",";
 j += "\"battery_v\":"  + String(readBattery(), 2) + ",";
 j += "\"battery_pct\":"  + String(getBatteryPercent()) + ",";
 j += "\"fs_total\":"  + String(LittleFS.totalBytes()) + ",";
 j += "\"fs_used\":"  + String(LittleFS.usedBytes()) + ",";
 j += "\"display_br\":"  + String(displayBrightness) + ",";
 j += "\"led_enabled\":"  + String(ledEnabled ? "true":"false") + ",";
 j += "\"vibration\":"  + String(vibrationEnabled ? "true":"false");
 j += "}";
 sendJSON(200, j);
}

void handleFileList() {
 String json = "[";
 File root = LittleFS.open("/");
 File f = root.openNextFile();
 bool first = true;
 while (f) {
 if (!f.isDirectory()) {
 String n = String(f.name());
 if (!n.endsWith(".db") && !n.startsWith(".") && !n.startsWith("_")) {
 if (!first) json += ",";
 json += "{\"name\":\"" + n + "\",\"size\":" + String(f.size()) + "}";
 first = false;
 }
 }
 f = root.openNextFile();
 }
 root.close();
 json += "]";
 sendJSON(200, json);
}

void handleGetFile() {
 addCORS();
 if (!server.hasArg("file")) { sendJSON(400, "{\"error\":\"No filename\"}"); return; }
 String p = "/" + server.arg("file");
 File f = LittleFS.open(p, "r");
 if (!f) { sendJSON(404, "{\"error\":\"Not found\"}"); return; }
 server.send(200, "text/plain; charset=utf-8", f.readString());
 f.close();
}

void handleFileUpload() {
 addCORS();
 if (!server.hasArg("plain")) { sendJSON(400, "{\"error\":\"No body\"}"); return; }
 String body = server.arg("plain");

 String fname = jsonExtractStr(body, "filename");
 String content = jsonExtractStr(body, "content");

 fname.trim();
 if (fname.length() == 0) { sendJSON(400, "{\"error\":\"Empty filename\"}"); return; }
 if (fname.startsWith("/")) fname = fname.substring(1);

 if (fname.endsWith(".db") || fname.startsWith(".")) {
 sendJSON(403, "{\"error\":\"System file protected\"}"); return;
 }

 File f = LittleFS.open("/" + fname, "w");
 if (!f) { sendJSON(500, "{\"error\":\"Cannot create file\"}"); return; }
 f.print(content);
 f.close();

 Serial.printf("[WEB] Saved /%s (%u bytes)\n", fname.c_str(), content.length());
 sendJSON(200, "{\"ok\":true,\"file\":\"" + fname + "\",\"size\":" + String(content.length()) + "}");
}

void handleFileDelete() {
 addCORS();
 String fname = "";
 if (server.hasArg("file")) {
 fname = server.arg("file");
 } else if (server.hasArg("plain")) {
 fname = jsonExtractStr(server.arg("plain"), "file");
 }
 fname.trim();
 if (fname.length() == 0) { sendJSON(400, "{\"error\":\"No filename\"}"); return; }
 if (!fname.startsWith("/")) fname = "/" + fname;
 if (fname.endsWith(".db")) { sendJSON(403, "{\"error\":\"Protected\"}"); return; }
 bool ok = LittleFS.remove(fname);
 sendJSON(200, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"Not found\"}");
}

void handleGetSettings() {
 int dispPct = (int)map(displayBrightness, 50, 255, 1, 100);
 int ledPct = (int)map(ledBrightness, 5, 255, 1, 100);
 String j = "{";
 j += "\"brightness_pct\":"  + String(dispPct) + ",";
 j += "\"brightness_raw\":"  + String(displayBrightness) + ",";
 j += "\"led_bright_pct\":"  + String(ledPct) + ",";
 j += "\"led_bright_raw\":"  + String(ledBrightness) + ",";
 j += "\"vibration\":"  + String(vibrationEnabled ? "true":"false") + ",";
 j += "\"led\":"  + String(ledEnabled ? "true":"false") + ",";
 j += "\"builtin_led\":"  + String(builtinLedEnabled ? "true":"false") + ",";
 j += "\"ws_pin\":"  + String(wsPin) + ",";
 j += "\"extra_pin\":"  + String(extraPin) + ",";
 j += "\"servo_pin\":"  + String(servoGpio) + ",";
 j += "\"ir_pin\":"  + String(irPin) + ",";
 j += "\"ir_rx_pin\":"  + String(irRxPin) + ",";
 j += "\"buzzer_pin\":"  + String(buzPin) + ",";
 j += "\"lang\":"  + String(2);
 j += "}";
 sendJSON(200, j);
}

void handlePostSettings() {
 addCORS();
 if (!server.hasArg("plain")) { sendJSON(400, "{\"error\":\"No body\"}"); return; }
 String json = server.arg("plain");
 bool changed = false;

 String bpctStr = jsonExtractStr(json, "brightness_pct");
 if (bpctStr.length() > 0) {
 int pct = constrain(bpctStr.toInt(), 1, 100);
 displayBrightness = (uint8_t)map(pct, 1, 100, 50, 255);
 u8g2.setContrast(displayBrightness);
 changed = true;
 Serial.printf("[WEB] Brightness set pct=%d raw=%d\n", pct, displayBrightness);
 }
 String brawStr = jsonExtractStr(json, "brightness_raw");
 if (brawStr.length() > 0) {
 displayBrightness = (uint8_t)constrain(brawStr.toInt(), 50, 255);
 u8g2.setContrast(displayBrightness);
 changed = true;
 }

 String lbpStr = jsonExtractStr(json, "led_bright_pct");
 if (lbpStr.length() > 0) {
 int pct = constrain(lbpStr.toInt(), 1, 100);
 ledBrightness = (uint8_t)map(pct, 1, 100, 5, 255);
#if CFG_USE_NEOPIXEL
 strip.setBrightness(ledBrightness);
 strip.show();
#endif
 changed = true;
 }

 String vibStr = jsonExtractStr(json, "vibration");
 if (vibStr == "true") { vibrationEnabled = true; changed = true; }
 if (vibStr == "false") { vibrationEnabled = false; changed = true; }

 String ledStr = jsonExtractStr(json, "led");
 if (ledStr == "true") { ledEnabled = true; changed = true; }
 if (ledStr == "false") {
 ledEnabled = false;
#if CFG_USE_NEOPIXEL
 strip.setPixelColor(0, 0); strip.show();
#endif
 changed = true;
 }

 String blStr = jsonExtractStr(json, "builtin_led");
 blStr.toLowerCase();
 if (blStr == "true"  || blStr == "1") { builtinLedEnabled = true;  d2EffectGlobal = 1; if(builtinPin<40) { ledcDetachPin(builtinPin); pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,HIGH); } changed = true; }
 if (blStr == "false" || blStr == "0") { builtinLedEnabled = false; d2EffectGlobal = 0; if(builtinPin<40) { ledcDetachPin(builtinPin); pinMode(builtinPin,OUTPUT); digitalWrite(builtinPin,LOW);  } changed = true; }

 String irpStr = jsonExtractStr(json, "ir_pin");
 if (irpStr.length() > 0) {
 int pv = irpStr.toInt();
 if ((pv == 2 || pv == 5 || pv == 33) && pv != irPin) {
 irReinit((uint8_t)pv);
 changed = true;
 }
 }
 String epStr = jsonExtractStr(json, "extra_pin");
 if (epStr.length() > 0) {
 int pv = epStr.toInt();
 if (pv > 0 && pv < 40 && pv != extraPin) {
 extraPin = (uint8_t)pv;
 changed = true;
 }
 }
 String spStr = jsonExtractStr(json, "servo_pin");
 if (spStr.length() > 0) {
 int pv = spStr.toInt();
 if ((pv == 2 || pv == 5) && pv != servoGpio) {
 servoGpio = (uint8_t)pv;
 changed = true;
 Serial.printf("[WEB] Servo pin -> %d\n", pv);
 }
 }

 String irrxStr = jsonExtractStr(json, "ir_rx_pin");
 if (irrxStr.length() > 0) {
  int pv = irrxStr.toInt();
  if ((pv == 34 || pv == 5) && (uint8_t)pv != irRxPin) {
   irRxPin = (uint8_t)pv;
   irReceiverDestroy();
   changed = true;
  }
 }

 String buzPinStr = jsonExtractStr(json, "buzzer_pin");
 if (buzPinStr.length() > 0) {
  int pv = buzPinStr.toInt();
  if ((pv == 0 || pv == 5) && (uint8_t)pv != buzPin) {
   buzPin = (uint8_t)pv;
   changed = true;
  }
 }

 if (changed) saveSettings();
 ssResetActivity();
 sendJSON(200, "{\"ok\":true,\"brightness_raw\":" + String(displayBrightness) + "}");
}

void handleDisplayMsg() {
 addCORS();
 if (!server.hasArg("plain")) { sendJSON(400, "{\"error\":\"No body\"}"); return; }
 String msg = jsonExtractStr(server.arg("plain"), "msg");
 if (msg.length() == 0) { sendJSON(400, "{\"error\":\"Empty msg\"}"); return; }

 u8g2.setFont(u8g2_font_6x12_t_cyrillic);
 const int maxW = 124;
 const int lineH = 12; // висота рядка для 6x12

 String lines[5];
 int lineCount = 0;
 int startIdx = 0;
 int msgLen = msg.length();

 while (startIdx < msgLen && lineCount < 4) {
 int bestEnd = startIdx;
 int curW = 0;
 int idx = startIdx;

 while (idx < msgLen && msg[idx] == ' ') idx++;
 startIdx = idx;

 while (idx < msgLen && msg[idx] != '\n') {
 int wordStart = idx;
 while (idx < msgLen && msg[idx] != ' ' && msg[idx] != '\n') idx++;
 String word = msg.substring(wordStart, idx);
 int wordW = u8g2.getUTF8Width(word.c_str());

 if (bestEnd == startIdx) {
 if (wordW > maxW) {
 int ci = 1;
 while (ci < (int)word.length()) {
 if (u8g2.getUTF8Width(word.substring(0, ci + 1).c_str()) > maxW) break;
 ci++;
 }
 bestEnd = wordStart + ci;
 curW = u8g2.getUTF8Width(msg.substring(wordStart, bestEnd).c_str());
 } else {
 bestEnd = idx;
 curW = wordW;
 }
 } else {
 int spW = u8g2.getUTF8Width(" ");
 if (curW + spW + wordW <= maxW) {
 bestEnd = idx;
 curW += spW + wordW;
 } else {
 break;
 }
 }
 while (idx < msgLen && msg[idx] == ' ') idx++;
 }

 if (idx < msgLen && msg[idx] == '\n') { bestEnd = idx; }
 if (bestEnd == startIdx && idx > startIdx) bestEnd = startIdx + 1;

 String line = msg.substring(startIdx, bestEnd);
 while (line.endsWith(" ")) line = line.substring(0, line.length() - 1);
 if (line.length() > 0) lines[lineCount++] = line;

 startIdx = bestEnd;
 while (startIdx < msgLen && msg[startIdx] == ' ') startIdx++;
 if (startIdx < msgLen && msg[startIdx] == '\n') startIdx++;
 }

 // Спочатку будимо скрінсейвер щоб повідомлення було видно
 ssForceWake();

 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_6x12_t_cyrillic);
 u8g2.drawUTF8(2, 10, "[ WEB MSG ]");
 u8g2.drawHLine(0, 12, 128);

 for (int i = 0; i < lineCount; i++) {
 u8g2.drawUTF8(2, 24 + i * lineH, lines[i].c_str());
 }

 u8g2.sendBuffer();
 webMsgActive = true;
 sendJSON(200, "{\"ok\":true}");
}

void handleReboot() {
 addCORS();
 sendJSON(200, "{\"ok\":true}");
 delay(300);
 ESP.restart();
}

void handleIrFileList() {
 String json = "[";
 bool first = true;
 // Читаємо з /ir/ (captured signals)
 LittleFS.mkdir("/ir");
 File root = LittleFS.open("/ir");
 if (root) {
  File f = root.openNextFile();
  while (f) {
   String n = String(f.name());
   if (n.endsWith(".ir") || n.endsWith(".IR")) {
    if (!first) json += ",";
    json += "{\"name\":\"" + n + "\",\"path\":\"/ir/" + n + "\",\"size\":" + String(f.size()) + "}";
    first = false;
   }
   f = root.openNextFile();
  }
  root.close();
 }
 // Також з кореня (зворотна сумісність)
 File root2 = LittleFS.open("/");
 if (root2) {
  File f2 = root2.openNextFile();
  while (f2) {
   String n = String(f2.name());
   if ((n.endsWith(".ir") || n.endsWith(".IR")) && !n.startsWith("ir/")) {
    if (!first) json += ",";
    json += "{\"name\":\"" + n + "\",\"path\":\"/" + n + "\",\"size\":" + String(f2.size()) + "}";
    first = false;
   }
   f2 = root2.openNextFile();
  }
  root2.close();
 }
 json += "]";
 sendJSON(200, json);
}

void handleIrSend() {
 addCORS();
 if (!server.hasArg("plain")) { sendJSON(400, "{\"error\":\"No body\"}"); return; }
 String json = server.arg("plain");
 // Підтримуємо і "file" (ім'я) і "path" (повний шлях)
 String path = jsonExtractStr(json, "path");
 if (path.length() == 0) {
  String fname = jsonExtractStr(json, "file");
  fname.trim();
  if (fname.length() == 0) { sendJSON(400, "{\"error\":\"No file\"}"); return; }
  if (fname.startsWith("/")) path = fname;
  else path = fname;
 }
 bool ok = irPlayFile(path.c_str());
 sendJSON(200, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"File not found or send failed\"}");
}

void handleLedControl() {
 addCORS();
 if (!server.hasArg("plain")) { sendJSON(400, "{\"error\":\"No body\"}"); return; }
 String json = server.arg("plain");
 String modeStr = jsonGet(json, "mode");
 if (modeStr == "rainbow" || modeStr == "pulse"  || modeStr == "fire" ||
 modeStr == "ocean"  || modeStr == "police" || modeStr == "xmas" ||
 modeStr == "meteor"  || modeStr == "lava"  || modeStr == "disco" ||
 modeStr == "ice") {
 webEffectStr = modeStr; webLedMode = 99;
 } else {
 webLedMode = modeStr.toInt(); webEffectStr = "";
 }
 ssResetActivity();
 sendJSON(200, "{\"ok\":true}");
}

void handleLedReset() {
 addCORS();
 webLedMode = -1; webLedColor = 0; webEffectStr = "";
#if CFG_USE_NEOPIXEL
 strip.setPixelColor(0, 0); strip.show();
#endif
 ssResetActivity();
 sendJSON(200, "{\"ok\":true}");
}

void handleLedColor() {
 addCORS();
 if (!server.hasArg("plain")) { sendJSON(400, "{\"error\":\"No body\"}"); return; }
 String hexStr = jsonExtractStr(server.arg("plain"), "color");
 hexStr.replace("#", "");
 if (hexStr.length() == 6) {
 uint32_t c = (uint32_t)strtoul(hexStr.c_str(), nullptr, 16);
 webLedColor = c; webLedMode = 1; webEffectStr = "";
 uint8_t r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
 setLed(r, g, b);
#if CFG_USE_NEOPIXEL
 strip.show();
#endif
 ssResetActivity();
 sendJSON(200, "{\"ok\":true}");
 } else {
 sendJSON(400, "{\"error\":\"Bad color\"}");
 }
}

void handleScanWiFi() {
 addCORS();
 int n = WiFi.scanNetworks(false, false, 5000);
 String json = "[";
 for (int i = 0; i < n; i++) {
 if (i) json += ",";
 String enc;
 switch (WiFi.encryptionType(i)) {
 case WIFI_AUTH_OPEN: enc = "Open"; break;
 case WIFI_AUTH_WEP: enc = "WEP"; break;
 case WIFI_AUTH_WPA_PSK: enc = "WPA"; break;
 case WIFI_AUTH_WPA2_PSK: enc = "WPA2"; break;
 case WIFI_AUTH_WPA_WPA2_PSK: enc = "WPA/WPA2"; break;
 case WIFI_AUTH_WPA3_PSK: enc = "WPA3"; break;
 default: enc = "Unknown"; break;
 }
 String ssid = WiFi.SSID(i);
 ssid.replace("\\", "\\\\"); ssid.replace("\"", "\\\"");
 json += "{\"ssid\":\"" + ssid + "\",\"rssi\":" + String(WiFi.RSSI(i)) +
  ",\"security\":\"" + enc + "\",\"channel\":" + String(WiFi.channel(i)) + "}";
 }
 json += "]";
 sendJSON(200, json);
}

void handleScanBLE() {
 addCORS();
 String json = "[";

 BLEDevice::init("");
 BLEScan* pBLEScan = BLEDevice::getScan();
 pBLEScan->setActiveScan(true);
 pBLEScan->setInterval(100);
 pBLEScan->setWindow(100);

 BLEScanResults foundDevices = pBLEScan->start(5, false);

 bool first = true;
 int count = foundDevices.getCount();

 for (int i = 0; i < count; i++) {
 BLEAdvertisedDevice device = foundDevices.getDevice(i);
 if (!first) json += ",";

 String name = "";
 std::string deviceNameStd = device.getName();
 if (deviceNameStd.length() > 0) {
 for (int j = 0; j < (int)deviceNameStd.length() && j < 100; j++) {
 char c = deviceNameStd[j];
 if (c >= 32 && c < 127) name += c;
 }
 }

 std::string deviceAddress = device.getAddress().toString();
 String address = "";
 for (char c : deviceAddress) address += c;

 if (name.length() == 0) {
 name = "Device_" + address.substring(12);
 }

 String safeName = "";
 for (int j = 0; j < (int)name.length(); j++) {
 char c = name[j];
 if (c == '"') safeName += "\\\"";
 else if (c == '\\') safeName += "\\\\";
 else if (c == '\n') safeName += "\\n";
 else if (c == '\r') safeName += "\\r";
 else if (c >= 32 && c < 127) safeName += c;
 }

 json += "{\"name\":\"" + safeName + "\"";
 json += ",\"address\":\"" + address + "\"";
 json += ",\"rssi\":" + String(device.getRSSI());
 json += "}";
 first = false;
 }

 pBLEScan->clearResults();
 BLEDevice::deinit(false);

 json += "]";
 sendJSON(200, json);
}

void handleRoot() {
 server.setContentLength(CONTENT_LENGTH_UNKNOWN);
 server.send(200, "text/html; charset=utf-8", "");

server.sendContent(R"rawhtml(<!DOCTYPE html>
<html lang="uk">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>GameOS</title>
<style>:root{--bg:#080808;--bg2:#111;--bg3:#181818;--bg4:#202020;--bg5:#262626;--acc:#00e676;--acc2:#69f0ae;--acc3:#b9f6ca;--blue:#42a5f5;--red:#ef5350;--yellow:#ffca28;--orange:#ff8f00;--txt:#e8e8e8;--txt2:#999;--txt3:#555;--r:8px;--r2:14px;}*{margin:0;padding:0;box-sizing:border-box}body{font-family:'Segoe UI',system-ui,sans-serif;background:var(--bg);color:var(--txt);min-height:100vh}/* HEADER */
.hdr{background:linear-gradient(180deg,#0d0d0d,#080808);border-bottom:1px solid #1f1f1f;padding:12px 18px;display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:8px;position:sticky;top:0;z-index:200;}.logo{font-size:1.35em;font-weight:900;letter-spacing:4px;background:linear-gradient(90deg,var(--acc),var(--blue),var(--acc2));-webkit-background-clip:text;-webkit-text-fill-color:transparent;background-clip:text;}.hdr-right{display:flex;gap:8px;flex-wrap:wrap;align-items:center}.badge{padding:4px 11px;border-radius:20px;font-size:.73em;font-weight:700;letter-spacing:.5px;transition:all .3s;}.badge-green{background:#0d2a1a;color:var(--acc);border:1px solid #1a4a2a}.badge-red{background:#2a0d0d;color:var(--red);border:1px solid #4a1a1a}.badge-bat{background:#1a1a0d;color:var(--yellow);border:1px solid #3a3a0d}/* NAV */
.nav{background:#0e0e0e;border-bottom:1px solid #1a1a1a;display:flex;overflow-x:auto;scrollbar-width:none;}.nav::-webkit-scrollbar{display:none}.ntab{padding:12px 18px;background:none;color:var(--txt3);border:none;border-bottom:2px solid transparent;cursor:pointer;font-size:.84em;white-space:nowrap;transition:all .2s;}.ntab:hover{color:var(--txt2)}.ntab.on{color:var(--acc);border-bottom-color:var(--acc);background:rgba(0,230,118,.04)}/* TOAST */
#toast{position:fixed;bottom:20px;left:50%;transform:translateX(-50%) translateY(80px);padding:10px 24px;border-radius:24px;font-size:.84em;font-weight:700;opacity:0;transition:all .3s cubic-bezier(.34,1.56,.64,1);z-index:9999;pointer-events:none;white-space:nowrap;}#toast.show{opacity:1;transform:translateX(-50%) translateY(0)}#toast.ok{background:#0d2a1a;color:var(--acc);border:1px solid #1f5c35}#toast.err{background:#2a0d0d;color:var(--red);border:1px solid #5c1f1f}#toast.info{background:#0d1a2a;color:var(--blue);border:1px solid #1f3d5c}#toast.warn{background:#2a1a0d;color:var(--yellow);border:1px solid #5c3d1f}/* PAGES */
.page{display:none;padding:16px;max-width:900px;margin:0 auto;animation:fadein .2s}.page.on{display:block}@keyframes fadein{from{opacity:0;transform:translateY(4px)}to{opacity:1;transform:none}}/* GRID */
.g2{display:grid;grid-template-columns:1fr 1fr;gap:14px}@media(max-width:560px){.g2{grid-template-columns:1fr}}/* CARD */
.card{background:var(--bg3);border-radius:var(--r2);padding:16px;border:1px solid #1e1e1e;margin-bottom:14px;}.ctitle{font-size:.74em;text-transform:uppercase;letter-spacing:1.2px;color:var(--acc);margin-bottom:14px;display:flex;align-items:center;gap:7px;padding-bottom:10px;border-bottom:1px solid #1e1e1e;}/* BUTTONS */
.btn{display:inline-flex;align-items:center;gap:5px;padding:8px 18px;background:var(--acc);color:#000;border:none;border-radius:var(--r);cursor:pointer;font-size:.83em;font-weight:700;transition:all .18s;}.btn:hover{filter:brightness(1.12);transform:translateY(-1px);box-shadow:0 4px 12px rgba(0,230,118,.25)}.btn:active{transform:none;filter:none}.btn:disabled{background:#252525;color:#555;cursor:not-allowed;transform:none;filter:none;box-shadow:none}.btn-sm{padding:6px 13px;font-size:.78em}.btn-out{background:transparent;border:1px solid var(--acc);color:var(--acc)}.btn-out:hover{background:var(--acc);color:#000}.btn-red{background:var(--red);color:#fff}.btn-red:hover{background:#f44336}.btn-blue{background:var(--blue);color:#fff}.btn-blue:hover{background:#64b5f6}.btn-row{display:flex;gap:8px;flex-wrap:wrap;margin-top:10px}/* FORMS */
label{display:block;font-size:.78em;color:var(--acc2);margin-bottom:5px;font-weight:600}input[type=text],input[type=number],select,textarea{width:100%;padding:9px 12px;background:var(--bg5);color:var(--txt);border:1px solid #2e2e2e;border-radius:var(--r);font-size:.85em;transition:border-color .2s;outline:none;}input:focus,select:focus,textarea:focus{border-color:var(--acc)}textarea{min-height:220px;resize:vertical;font-family:'Consolas','Fira Code',monospace;line-height:1.55;font-size:.83em}/* RANGE */
.rng-wrap{display:flex;align-items:center;gap:10px;margin-top:6px}input[type=range]{flex:1;accent-color:var(--acc);cursor:pointer}.rng-val{min-width:42px;text-align:right;color:var(--acc);font-weight:700;font-size:.88em}/* TOGGLE */
.tog-row{display:flex;justify-content:space-between;align-items:center;padding:9px 0;border-bottom:1px solid #1a1a1a}.tog-row:last-child{border-bottom:none}.tog-lbl{font-size:.86em}.tog{position:relative;width:44px;height:24px;cursor:pointer;flex-shrink:0}.tog input{opacity:0;width:0;height:0;position:absolute}.tog-s{position:absolute;inset:0;background:#2a2a2a;border-radius:12px;transition:.25s}.tog-s:before{content:'';position:absolute;width:18px;height:18px;left:3px;bottom:3px;background:#555;border-radius:50%;transition:.25s}.tog input:checked+.tog-s{background:var(--acc)}.tog input:checked+.tog-s:before{transform:translateX(20px);background:#000}/* FILES */
.fitem{background:var(--bg4);border-radius:var(--r);padding:11px 14px;margin-bottom:7px;display:flex;align-items:center;gap:10px;border-left:3px solid var(--acc);transition:all .18s;}.fitem:hover{background:var(--bg5);transform:translateX(2px)}.fname{flex:1;word-break:break-all;font-size:.84em;font-family:monospace}.fsize{color:var(--txt3);font-size:.72em;white-space:nowrap}.faction{display:flex;gap:5px}/* DROP ZONE */
.drop{border:2px dashed #2a2a2a;border-radius:var(--r2);padding:28px 20px;text-align:center;cursor:pointer;transition:all .25s;color:var(--txt3);margin-bottom:14px;}.drop:hover,.drop.dov{border-color:var(--acc);color:var(--acc);background:rgba(0,230,118,.04)}.drop-ico{font-size:2em;margin-bottom:8px;display:block}.drop-sub{font-size:.78em;margin-top:5px;color:var(--txt3)}/* FILE PREVIEW */
.fprev{background:var(--bg);border-radius:var(--r);padding:12px;font-family:monospace;font-size:.78em;white-space:pre-wrap;max-height:260px;overflow-y:auto;border:1px solid #252525;line-height:1.5;display:none;margin-bottom:7px;color:var(--txt2);}.fprev.on{display:block}/* MODAL */
.mback{position:fixed;inset:0;background:rgba(0,0,0,.88);z-index:400;display:none;justify-content:center;align-items:center;padding:16px}.mback.on{display:flex}.mbox{background:var(--bg2);border-radius:var(--r2);padding:22px;max-width:660px;width:100%;max-height:92vh;overflow-y:auto;border:1px solid #252525;box-shadow:0 0 40px rgba(0,0,0,.8);}.mhdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:16px}.mtitle{color:var(--acc);font-size:.95em;font-weight:700}.mclose{background:none;border:none;color:var(--txt2);font-size:1.4em;cursor:pointer;padding:4px 8px;border-radius:6px;line-height:1}.mclose:hover{color:var(--txt);background:#2a2a2a}/* DEVICE CARDS */
.dcard{background:var(--bg4);border-radius:var(--r);padding:11px 14px;margin-bottom:7px;cursor:pointer;border-left:3px solid var(--acc);transition:all .18s;}.dcard:hover{background:var(--bg5);transform:translateX(2px)}.dcard.ble{border-left-color:var(--blue)}.dname{font-weight:700;font-size:.86em;color:var(--acc)}.dcard.ble .dname{color:var(--blue)}.dmeta{color:var(--txt3);font-size:.74em;margin-top:3px;font-family:monospace}.drssi{float:right;font-size:.77em;color:var(--txt2);display:flex;align-items:center;gap:5px}/* SIGNAL BARS */
.bars{display:inline-flex;align-items:flex-end;gap:2px;height:14px;vertical-align:middle}.bar{width:3px;border-radius:1px;background:var(--acc)}.bar.ble{background:var(--blue)}/* SYSINFO */
.sig{display:grid;grid-template-columns:repeat(auto-fill,minmax(120px,1fr));gap:10px}.sc{background:var(--bg4);border-radius:var(--r);padding:13px;text-align:center;border:1px solid #222}.sv{font-size:1.4em;font-weight:800;color:var(--acc);line-height:1.1}.sl{font-size:.68em;color:var(--txt3);text-transform:uppercase;letter-spacing:.7px;margin-top:3px}.bar-wrap{height:5px;background:#222;border-radius:3px;overflow:hidden;margin-top:7px}.bar-fill{height:100%;border-radius:3px;transition:width .5s}.bf-ok{background:var(--acc)}.bf-warn{background:var(--yellow)}.bf-bad{background:var(--red)}.mem-row{margin-bottom:11px}.mem-lbl{display:flex;justify-content:space-between;margin-bottom:4px;font-size:.78em}/* LED */
.led-circle{width:70px;height:70px;border-radius:50%;margin:0 auto 14px;border:2px solid #2a2a2a;transition:all .4s;background:#111;}.led-circle.glow{box-shadow:0 0 24px var(--lc,#00e676),0 0 8px var(--lc,#00e676)}.swatches{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0}.sw{width:34px;height:34px;border-radius:50%;border:2px solid #222;cursor:pointer;transition:all .2s}.sw:hover,.sw.sel{border-color:#fff;transform:scale(1.18);box-shadow:0 0 8px rgba(255,255,255,.3)}.chips{display:flex;flex-wrap:wrap;gap:6px;margin:10px 0}.chip{padding:7px 14px;border-radius:20px;background:var(--bg4);color:var(--txt2);border:1px solid #2a2a2a;cursor:pointer;font-size:.8em;transition:all .2s;}.chip:hover{background:var(--bg5);color:var(--txt)}.chip.on{background:var(--acc);color:#000;border-color:var(--acc)}/* IR */
.ir-row{background:var(--bg4);padding:10px 14px;border-radius:var(--r);margin-bottom:6px;display:flex;align-items:center;justify-content:space-between;gap:10px}.ir-name{font-size:.84em;font-family:monospace;color:var(--txt2);flex:1;word-break:break-all}/* SCROLLBAR */::-webkit-scrollbar{width:4px;height:4px}::-webkit-scrollbar-track{background:transparent}::-webkit-scrollbar-thumb{background:#2a2a2a;border-radius:2px}::-webkit-scrollbar-thumb:hover{background:#3a3a3a}@keyframes spin{to{transform:rotate(360deg)}}.spin{animation:spin .7s linear infinite;display:inline-block}@keyframes pulse{0%,100%{opacity:1}50%{opacity:.35}}.pulse{animation:pulse 1.2s infinite}</style>
</head><body>)rawhtml");

#if !CFG_USE_VIBRO
server.sendContent("<style>#vibRow{display:none!important}</style>");
#endif

server.sendContent(R"rawhtml(<div class="hdr">
<div class="logo">GAME<span style="-webkit-text-fill-color:#e8e8e8;color:#e8e8e8">OS</span>
<span style="-webkit-text-fill-color:#444;color:#444;font-weight:400;font-size:.55em;letter-spacing:2px"> v3.0</span>
</div>
<div class="hdr-right">
<div class="badge badge-green" id="connBadge">● ONLINE</div>
<div class="badge badge-bat"  id="batBadge">🔋 --</div>
<div class="badge" style="background:#111;color:#555;border:1px solid #222" id="uptBadge">⏱ --:--:--</div>
</div>
</div>
<div class="nav">
<button class="ntab on"  onclick="tab('files',this)">📁 Files</button>
<button class="ntab"  onclick="tab('settings',this)">⚙️ Settings</button>
<button class="ntab"  onclick="tab('led',this)">💡 LED</button>
<button class="ntab"  onclick="tab('scan',this)">📡 Scan</button>
<button class="ntab"  onclick="tab('ir',this)">📻 IR</button>
<button class="ntab"  onclick="tab('sys',this)">📊 System</button>
</div>
<div id="toast"></div>)rawhtml");

server.sendContent(R"rawhtml(<div id="p-files" class="page on">
<div class="drop" id="dropZone" onclick="document.getElementById('fInput').click()">
<span class="drop-ico">📂</span>
<b>Drop file here</b> or click to select
<div class="drop-sub">.txt and .ir files · max 128KB</div>
<input type="file" id="fInput" accept=".txt,.ir" style="display:none" multiple onchange="uploadPicked(this)">
</div>
<div class="btn-row" style="margin-bottom:14px">
<button class="btn" onclick="openEdit(null)">✏️ New file</button>
<button class="btn btn-out btn-sm" onclick="loadFiles()">↺ Refresh</button>
</div>
<div id="filesList"><div style="color:var(--txt3);padding:24px;text-align:center" class="pulse">Loading files...</div></div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div id="p-settings" class="page">
<div class="card">
<div class="ctitle">🖥️ Display</div>
<label>Brightness <span id="brLbl"></span></label>
<div class="rng-wrap">
<input type="range" id="brSlider" min="1" max="100" value="80"
oninput="brLbl.textContent=this.value+'%';brVal.textContent=this.value+'%'"
onchange="saveSetting('brightness_pct',+this.value)">
<div class="rng-val" id="brVal">80%</div>
</div>
</div>
<div class="card">
<div class="ctitle">💡 LED Strip</div>
<label>Brightness <span id="lbLbl"></span></label>
<div class="rng-wrap">
<input type="range" id="lbSlider" min="1" max="100" value="80"
oninput="lbLbl.textContent=this.value+'%';lbVal.textContent=this.value+'%'"
onchange="saveSetting('led_bright_pct',+this.value)">
<div class="rng-val" id="lbVal">80%</div>
</div>
</div>
<div class="card">
<div class="ctitle">🔧 Switches</div>
<div class="tog-row" id="vibRow">
<span class="tog-lbl">Vibration motor</span>
<label class="tog"><input type="checkbox" id="tVib" onchange="saveSetting('vibration',this.checked?'true':'false')"><span class="tog-s"></span></label>
</div>
<div class="tog-row">
<span class="tog-lbl">LED Strip power</span>
<label class="tog"><input type="checkbox" id="tLed" onchange="saveSetting('led',this.checked?'true':'false')"><span class="tog-s"></span></label>
</div>
<div class="tog-row">
<span class="tog-lbl">Built-in LED (D2)</span>
<label class="tog"><input type="checkbox" id="tBL"  onchange="saveSetting('builtin_led',this.checked?'true':'false')"><span class="tog-s"></span></label>
</div>
</div>
<div class="card">
<div class="ctitle">📍 GPIO Pins</div>
<div class="g2">
<div>
<label>IR Transmitter Pin</label>
<select id="sIrPin" onchange="saveSetting('ir_pin',+this.value)">
<option value="33">GPIO 33</option>
<option value="2">GPIO 2</option>
<option value="5">GPIO 5</option>
</select>
</div>
<div>
<label>IR Receiver Pin</label>
<select id="sIrRxPin" onchange="saveSetting('ir_rx_pin',+this.value)">
<option value="34">GPIO 34</option>
<option value="5">GPIO 5</option>
</select>
</div>
<div>
<label>Buzzer Pin</label>
<select id="sBuzPin" onchange="saveSetting('buzzer_pin',+this.value)">
<option value="5">GPIO 5</option>
<option value="0">GPIO 0</option>
</select>
</div>
<div>
<label>Servo Pin</label>
<select id="sServoPin" onchange="saveSetting('servo_pin',+this.value)">
<option value="2">GPIO 2</option>
<option value="5">GPIO 5</option>
</select>
</div>
</div>
</div>
<div class="card">
<div class="ctitle">📟 Send text to OLED</div>
<input type="text" id="oledMsg" placeholder="Message (max 60 chars)" maxlength="60">
<div class="btn-row"><button class="btn btn-sm" onclick="sendOled()">📤 Send</button></div>
</div>
<div class="card">
<div class="ctitle">🔁 Device</div>
<div class="btn-row">
<button class="btn btn-red btn-sm" onclick="reboot()">🔁 Reboot ESP32</button>
</div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div id="p-led" class="page">
<div class="card">
<div class="ctitle">🎨 Color</div>
<div class="led-circle" id="ledCircle"></div>
<div style="display:flex;align-items:center;gap:14px;flex-wrap:wrap;margin-bottom:4px">
<div>
<label>Custom</label>
<input type="color" id="cpick" value="#00ff00"
style="height:36px;width:68px;border:none;border-radius:6px;cursor:pointer;background:none;padding:0"
oninput="applyColor(this.value,null)">
</div>
<div style="flex:1">
<label>Preset</label>
<div class="swatches" id="swatches"></div>
</div>
</div>
</div>
<div class="card">
<div class="ctitle">✨ Effects</div>
<div class="chips" id="fxChips"></div>
<div class="btn-row" style="margin-top:14px">
<button class="btn btn-red btn-sm" onclick="ledOff()">⬛ Off</button>
<button class="btn btn-sm" onclick="ledReset()" style="margin-left:8px">🔄 Reset</button>
</div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div id="p-scan" class="page">
<div class="card">
<div class="ctitle">📡 WiFi Networks</div>
<button class="btn btn-sm" id="btnW" onclick="scanWifi()">🔍 Scan WiFi</button>
<div id="wList" style="margin-top:12px"></div>
</div>
<div class="card">
<div class="ctitle">📱 Bluetooth LE</div>
<button class="btn btn-blue btn-sm" id="btnB" onclick="scanBle()">🔍 Scan BLE (5s)</button>
<div id="bList" style="margin-top:12px"></div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div id="p-ir" class="page">
<div class="card" style="text-align:center;padding:40px 20px">
<div style="font-size:2.2em;margin-bottom:16px">🚧</div>
<div class="ctitle" style="margin-bottom:8px">IR Files</div>
<div style="color:var(--txt3);font-size:.92em;margin-bottom:6px">In development...</div>
<div style="color:var(--txt3);font-size:.8em">Coming soon — use the device directly to capture IR signals.</div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div id="p-sys" class="page">
<div class="card">
<div class="ctitle">📊 Live Stats <span class="spin" id="siSpin" style="opacity:.4;font-size:.9em">⟳</span></div>
<div class="sig" id="siGrid"><div style="color:var(--txt3)" class="pulse">Loading...</div></div>
</div>
<div class="card">
<div class="ctitle">💾 Memory Usage</div>
<div id="memDiv"></div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div class="mback" id="editModal">
<div class="mbox">
<div class="mhdr">
<div class="mtitle" id="edTitle">✏️ Editor</div>
<button class="mclose" onclick="closeEdit()">✕</button>
</div>
<div style="margin-bottom:10px">
<label>Filename</label>
<input type="text" id="edFname" placeholder="example.txt">
</div>
<div>
<label>Content</label>
<textarea id="edBody" placeholder="Enter text here..."></textarea>
</div>
<div class="btn-row" style="margin-top:14px;justify-content:flex-end">
<button class="btn btn-out" onclick="closeEdit()">Cancel</button>
<button class="btn" id="edSaveBtn" onclick="saveFile()">💾 Save</button>
</div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<div class="mback" id="detModal">
<div class="mbox" style="max-width:420px">
<div class="mhdr">
<div class="mtitle" id="detTitle"></div>
<button class="mclose" onclick="closeModal('detModal')">✕</button>
</div>
<div id="detBody"></div>
<div class="btn-row" style="margin-top:14px;justify-content:flex-end">
<button class="btn btn-out btn-sm" onclick="closeModal('detModal')">Close</button>
</div>
</div>
</div>)rawhtml");

server.sendContent(R"rawhtml(<script>
'use strict';let _tt;function toast(msg,type='ok'){const el = document.getElementById('toast');el.textContent = msg;el.className = 'show ' + type;clearTimeout(_tt);_tt = setTimeout(()=>el.classList.remove('show'),3200);}function tab(id,btn){document.querySelectorAll('.page').forEach(p=>p.classList.remove('on'));document.querySelectorAll('.ntab').forEach(b=>b.classList.remove('on'));document.getElementById('p-'+id).classList.add('on');btn.classList.add('on');if (id==='sys') loadSys();if (id==='settings') loadSettings();}async function api(url,method='GET',body=null){const opts ={method,headers:{}};if (body !== null){opts.headers['Content-Type'] = 'application/json';opts.body = JSON.stringify(body);}const r = await fetch(url,opts);const ct = r.headers.get('content-type')||'';const data = ct.includes('json') ? await r.json():await r.text();if (!r.ok) throw new Error((data && data.error) || 'HTTP '+r.status);return data;}async function hb(){try{const d = await api('/api/sysinfo');document.getElementById('batBadge').textContent = '🔋 '+d.battery_pct+'%  '+d.battery_v+'V';document.getElementById('uptBadge').textContent = '⏱ '+d.uptime;const cb = document.getElementById('connBadge');cb.textContent = '● ONLINE';cb.className = 'badge badge-green';}catch{const cb = document.getElementById('connBadge');cb.textContent = '○ OFFLINE';cb.className = 'badge badge-red';}}setInterval(hb,5000);hb();async function loadFiles(){const el = document.getElementById('filesList');el.innerHTML = '<div style="color:var(--txt3);padding:20px;text-align:center" class="pulse">Loading...</div>';try{const files = await api('/api/files');if (!files.length){el.innerHTML = '<div style="color:var(--txt3);padding:24px;text-align:center">📂 No files yet. Upload one above!</div>';return;}el.innerHTML = '';files.forEach(f =>{const sz = f.size < 1024 ? f.size+' B':(f.size/1024).toFixed(1)+' KB';const icon = f.name.endsWith('.ir')||f.name.endsWith('.IR') ? '📻':'📄';const row = document.createElement('div');row.className = 'fitem';row.id = 'fi-'+f.name;row.innerHTML = `
<span style="font-size:1.1em">${icon}</span>
<span class="fname">${f.name}</span>
<span class="fsize">${sz}</span>
<span class="faction">
<button class="btn btn-out btn-sm" title="Preview" onclick="prevFile('${f.name}',this)">👁</button>
<button class="btn btn-out btn-sm" title="Edit"  onclick="openEdit('${f.name}')">✏️</button>
<button class="btn btn-red btn-sm" title="Delete"  onclick="delFile('${f.name}')">🗑</button>
</span>`;el.appendChild(row);const pv = document.createElement('div');pv.className = 'fprev';pv.id = 'pv-'+f.name;el.appendChild(pv);});}catch(e){el.innerHTML = `<div style="color:var(--red);padding:16px">⚠️ ${e}</div>`;}}async function prevFile(name,btn){const el = document.getElementById('pv-'+name);const show = el.classList.toggle('on');btn.textContent = show ? '🙈':'👁';if (show && !el.dataset.loaded){el.textContent = '…loading';try{const txt = await api('/api/file?file='+encodeURIComponent(name));el.textContent = txt.substring(0,4000)+(txt.length>4000?'\n...(truncated)':'');el.dataset.loaded = '1';}catch{el.textContent = '⚠️ Error';}}}async function delFile(name){if (!confirm(`Delete "${name}"?`)) return;try{const r = await api('/api/delete?file='+encodeURIComponent(name),'POST');if(r.ok){toast('🗑 Deleted:'+name);if(navigator.vibrate)navigator.vibrate([30,20,30]);loadFiles();}else toast('❌ '+r.error,'err');}catch(e){toast('❌ '+e,'err');}}const dz = document.getElementById('dropZone');dz.addEventListener('dragover',e=>{e.preventDefault();dz.classList.add('dov')});dz.addEventListener('dragleave',()=>dz.classList.remove('dov'));dz.addEventListener('drop',e=>{e.preventDefault();dz.classList.remove('dov');[...e.dataTransfer.files].forEach(doUpload);});function uploadPicked(inp){[...inp.files].forEach(doUpload);inp.value='';}async function doUpload(file){const n = file.name.toLowerCase();if (!n.endsWith('.txt') && !n.endsWith('.ir')){toast('Only .txt / .ir files allowed','warn');return;}if (file.size > 131072){toast('File too large (max 128KB)','err');return;}const reader = new FileReader();reader.onload = async e =>{try{const r = await api('/api/upload','POST',{filename:file.name,content:e.target.result});if (r.ok){toast('✅ Uploaded:'+r.file+' ('+r.size+' B)');loadFiles();}else toast('❌ '+r.error,'err');}catch(err){toast('❌ '+err,'err');}};reader.readAsText(file,'UTF-8');}let _editName = null;async function openEdit(name){_editName = name;document.getElementById('edTitle').textContent = name ? '✏️ Edit:'+name:'✏️ New File';document.getElementById('edFname').value = name||'';document.getElementById('edFname').readOnly = !!name;document.getElementById('edBody').value = '';if (name){document.getElementById('edSaveBtn').disabled = true;document.getElementById('edSaveBtn').textContent = '⟳ Loading…';try{const txt = await api('/api/file?file='+encodeURIComponent(name));document.getElementById('edBody').value = txt;}catch{toast('Error loading file','err');return;}document.getElementById('edSaveBtn').disabled = false;document.getElementById('edSaveBtn').textContent = '💾 Save';}document.getElementById('editModal').classList.add('on');setTimeout(()=>document.getElementById('edBody').focus(),100);}function closeEdit(){document.getElementById('editModal').classList.remove('on');}async function saveFile(){let fname = document.getElementById('edFname').value.trim();const body = document.getElementById('edBody').value;if (!fname){toast('Enter a filename','err');return;}if (!fname.includes('.')) fname += '.txt';const btn = document.getElementById('edSaveBtn');btn.disabled=true;btn.textContent='⟳ Saving…';try{const r = await api('/api/upload','POST',{filename:fname,content:body});if (r.ok){toast('✅ Saved:'+r.file+' ('+r.size+' B)');closeEdit();loadFiles();}else toast('❌ '+(r.error||'Save failed'),'err');}catch(e){toast('❌ '+e,'err');}btn.disabled=false;btn.textContent='💾 Save';}async function loadSettings(){try{const d = await api('/api/settings');const bpct = d.brightness_pct ?? Math.round((d.brightness_raw-50)/(255-50)*99+1);const lpct = d.led_bright_pct ?? 80;document.getElementById('brSlider').value = bpct;document.getElementById('brVal').textContent = bpct+'%';document.getElementById('brLbl').textContent = bpct+'%';document.getElementById('lbSlider').value = lpct;document.getElementById('lbVal').textContent = lpct+'%';document.getElementById('lbLbl').textContent = lpct+'%';document.getElementById('tVib').checked = d.vibration===true||d.vibration==='true';document.getElementById('tLed').checked = d.led===true||d.led==='true';document.getElementById('tBL').checked = d.builtin_led===true||d.builtin_led==='true';selVal('sIrPin',d.ir_pin);selVal('sServoPin',d.servo_pin);selVal('sIrRxPin',d.ir_rx_pin||34);selVal('sBuzPin',d.buzzer_pin||5);}catch(e){console.error('Settings load:',e);}}function selVal(id,val){const el = document.getElementById(id);if(!el) return;for (const o of el.options) if (o.value==val){o.selected=true;break;}}async function saveSetting(key,val){try{const body={};body[key]=val;const r=await api('/api/settings','POST',body);if(r.ok){toast('✅ Saved');if(navigator.vibrate)navigator.vibrate(40);}else toast('❌ Save failed','err');}catch(e){toast('❌ '+e,'err');}}async function sendOled(){const msg = document.getElementById('oledMsg').value.trim();if (!msg){toast('Enter a message','warn');return;}try{const r = await api('/api/display','POST',{msg});if(r.ok){toast('📟 Sent to OLED');if(navigator.vibrate)navigator.vibrate(60);}else toast('❌ Error','err');}catch(e){toast('❌ '+e,'err');}}async function reboot(){if (!confirm('Reboot the ESP32?')) return;toast('🔁 Rebooting…','info');try{await api('/api/reboot','POST');}catch{}}const SWATCHES=[{c:'#ff0000',l:'Red'},{c:'#00ff00',l:'Green'},{c:'#0000ff',l:'Blue'},{c:'#ffff00',l:'Yellow'},{c:'#ff8800',l:'Orange'},{c:'#ff00ff',l:'Magenta'},{c:'#00ffff',l:'Cyan'},{c:'#ffffff',l:'White'},{c:'#8800ff',l:'Purple'},{c:'#ff007f',l:'Pink'},];const EFFECTS=[{id:'rainbow',l:'🌈 Rainbow'},{id:'pulse',l:'💓 Pulse'},{id:'fire',l:'🔥 Fire'},{id:'ocean',l:'🌊 Ocean'},{id:'police',l:'🚨 Police'},{id:'xmas',l:'🎄 Xmas'},{id:'meteor',l:'☄️ Meteor'},{id:'lava',l:'🌋 Lava'},{id:'disco',l:'🪩 Disco'},{id:'ice',l:'🧊 Ice'},];function buildLed(){const sw = document.getElementById('swatches');SWATCHES.forEach(s=>{const d=document.createElement('div');d.className='sw';d.style.background=s.c;d.title=s.l;d.onclick=()=>applyColor(s.c,d);sw.appendChild(d);});const fc=document.getElementById('fxChips');EFFECTS.forEach(e=>{const b=document.createElement('button');b.className='chip';b.textContent=e.l;b.dataset.id=e.id;b.onclick=()=>applyFx(e.id,b);fc.appendChild(b);});}async function applyColor(hex,sw){document.querySelectorAll('.sw').forEach(s=>s.classList.remove('sel'));document.querySelectorAll('.chip').forEach(c=>c.classList.remove('on'));if (sw) sw.classList.add('sel');document.getElementById('cpick').value = hex;const circ = document.getElementById('ledCircle');circ.style.background = hex;circ.style.setProperty('--lc',hex);circ.classList.add('glow');try{await api('/api/led_color','POST',{color:hex});if(navigator.vibrate)navigator.vibrate(25);}catch(e){toast('LED error:'+e,'err');}}async function applyFx(id,chip){document.querySelectorAll('.chip').forEach(c=>c.classList.remove('on'));document.querySelectorAll('.sw').forEach(s=>s.classList.remove('sel'));chip.classList.add('on');const circ = document.getElementById('ledCircle');circ.style.background='linear-gradient(90deg,#f00,#ff0,#0f0,#0ff,#00f,#f0f,#f00)';circ.style.setProperty('--lc','#fff');circ.classList.add('glow');try{await api('/api/led','POST',{mode:id});if(navigator.vibrate)navigator.vibrate(25);}catch(e){toast('FX error:'+e,'err');}}async function ledOff(){document.querySelectorAll('.sw').forEach(s=>s.classList.remove('sel'));document.querySelectorAll('.chip').forEach(c=>c.classList.remove('on'));const circ = document.getElementById('ledCircle');circ.style.background='#111';circ.classList.remove('glow');try{await api('/api/led_reset','POST');toast('LED off');}catch(e){toast('Error:'+e,'err');}}async function ledReset(){document.querySelectorAll('.sw').forEach(s=>s.classList.remove('sel'));document.querySelectorAll('.chip').forEach(c=>c.classList.remove('on'));const circ = document.getElementById('ledCircle');circ.style.background='#0a1a0a';circ.classList.remove('glow');try{await api('/api/led_reset','POST');toast('LED reset to menu mode');}catch(e){toast('Error:'+e,'err');}}function bars(rssi,cls=''){const p = Math.min(100,Math.max(0,(rssi+100)*2));const n = p>75?4:p>50?3:p>25?2:1;let s='<div class="bars">';for(let i=1;i<=4;i++) s+=`<div class="bar ${cls}" style="height:${i*3+2}px;opacity:${i<=n?1:.15}"></div>`;return s+'</div>';}async function scanWifi(){const btn=document.getElementById('btnW'),lst=document.getElementById('wList');btn.disabled=true;btn.innerHTML='<span class="spin">⟳</span> Scanning…';lst.innerHTML='<div style="color:var(--txt3);padding:12px" class="pulse">Scanning WiFi networks…</div>';try{const nets = await api('/api/scan_wifi');lst.innerHTML='';if (!nets.length){lst.innerHTML='<div style="color:var(--txt3);padding:12px">No networks found</div>';}nets.sort((a,b)=>b.rssi-a.rssi).forEach(n=>{const d=document.createElement('div');d.className='dcard';d.innerHTML=`<div class="drssi">${bars(n.rssi)}${n.rssi}dBm</div>
<div class="dname">${n.ssid||'(hidden)'}</div>
<div class="dmeta">${n.security}· CH ${n.channel||'?'}</div>`;d.onclick=()=>showDet('📡 '+(n.ssid||'(hidden)'),[['SSID',n.ssid||'(hidden)'],['RSSI',n.rssi+' dBm'],['Security',n.security],['Channel',n.channel||'?']]);lst.appendChild(d);});toast('Found '+nets.length+' WiFi networks');}catch(e){lst.innerHTML=`<div style="color:var(--red);padding:12px">⚠️ ${e}</div>`;}btn.disabled=false;btn.textContent='🔍 Scan WiFi';}async function scanBle(){const btn=document.getElementById('btnB'),lst=document.getElementById('bList');btn.disabled=true;btn.innerHTML='<span class="spin">⟳</span> Scanning 5s…';lst.innerHTML='<div style="color:var(--txt3);padding:12px" class="pulse">Scanning BLE (5 seconds)…</div>';try{const devs = await api('/api/scan_ble');lst.innerHTML='';if (!devs.length){lst.innerHTML='<div style="color:var(--txt3);padding:12px">No BLE devices found</div>';}devs.sort((a,b)=>b.rssi-a.rssi).forEach(d=>{const el=document.createElement('div');el.className='dcard ble';el.innerHTML=`<div class="drssi">${bars(d.rssi,'ble')}${d.rssi}dBm</div>
<div class="dname">${d.name||'Unknown'}</div>
<div class="dmeta">${d.address}</div>`;el.onclick=()=>showDet('📱 '+(d.name||'Unknown'),[['Name',d.name||'Unknown'],['MAC',d.address],['RSSI',d.rssi+' dBm']]);lst.appendChild(el);});toast('Found '+devs.length+' BLE device(s)');}catch(e){lst.innerHTML=`<div style="color:var(--red);padding:12px">⚠️ ${e}</div>`;}btn.disabled=false;btn.textContent='🔍 Scan BLE (5s)';}function showDet(title,rows){document.getElementById('detTitle').textContent = title;document.getElementById('detBody').innerHTML = rows.map(([l,v])=>
`<div style="display:flex;justify-content:space-between;padding:9px 0;border-bottom:1px solid #1e1e1e">
<span style="color:var(--txt3);font-size:.84em">${l}</span>
<span style="color:var(--acc);font-family:monospace;font-size:.84em">${v}</span>
</div>`).join('');document.getElementById('detModal').classList.add('on');}async function loadIr(){const el=document.getElementById('irList');try{const files=await api('/api/ir_files');if(!files.length){el.innerHTML='<div style="color:var(--txt3)">No .ir files yet. Use IR COPY on device.</div>';return;}el.innerHTML='';files.forEach(f=>{const row=document.createElement('div');row.className='ir-row';const nm=typeof f==='string'?f:f.name;const path=typeof f==='object'&&f.path?f.path:nm;const sz=typeof f==='object'?` <span style="color:var(--txt3);font-size:.75em">${f.size<1024?f.size+' B':(f.size/1024).toFixed(1)+' KB'}</span>`:'';row.innerHTML=`<span class="ir-name">📻 ${nm}${sz}</span><span class="faction"><button class="btn btn-sm" onclick="sendIr('${path}',this)">▶ Send</button><button class="btn btn-red btn-sm" onclick="delIr('${path}','${nm}',this)" style="margin-left:4px">🗑</button></span>`;el.appendChild(row);});}catch(e){el.innerHTML=`<div style="color:var(--red)">⚠️ ${e}</div>`;}}async function delIr(path,nm,btn){if(!confirm('Delete '+nm+'?'))return;btn.disabled=true;try{const r=await api('/api/delete?file='+encodeURIComponent(path),'POST');if(r.ok){toast('🗑 Deleted: '+nm);loadIr();}else toast('❌ '+(r.error||'Failed'),'err');}catch(e){toast('❌ '+e,'err');}btn.disabled=false;}async function sendIr(path,btn){btn.disabled=true;btn.innerHTML='<span class="spin">⟳</span>';try{const r=await api('/api/ir_send','POST',{path:path});if(r.ok)toast('✅ IR sent');else toast('❌ '+(r.error||'Failed'),'err');}catch(e){toast('❌ '+e,'err');}btn.disabled=false;btn.textContent='▶ Send';}async function loadSys(){try{const d=await api('/api/sysinfo');const hp=Math.round(d.heap_free/d.heap_total*100);const fp=d.fs_total>0?Math.round(d.fs_used/d.fs_total*100):0;const batCol=d.battery_pct<20?'var(--red)':d.battery_pct<40?'var(--yellow)':'var(--acc)';document.getElementById('siGrid').innerHTML=`
<div class="sc"><div class="sv">${d.uptime}</div><div class="sl">Uptime</div></div>
<div class="sc"><div class="sv">${d.cpu_freq}<span style="font-size:.55em">MHz</span></div><div class="sl">CPU</div></div>
<div class="sc"><div class="sv" style="color:${batCol}">${d.battery_pct}<span style="font-size:.55em">%</span></div><div class="sl">Battery</div><div style="font-size:.72em;color:var(--txt3);margin-top:2px">${d.battery_v}V</div></div>
<div class="sc"><div class="sv">${(d.heap_free/1024).toFixed(0)}<span style="font-size:.55em">KB</span></div><div class="sl">Free RAM</div></div>
<div class="sc"><div class="sv" style="color:${d.esp_temp>70?'var(--red)':d.esp_temp>55?'var(--yellow)':'var(--acc)'}">${d.esp_temp}<span style="font-size:.55em">°C</span></div><div class="sl">ESP32 Temp</div></div>
<div class="sc"><div class="sv">${d.display_br}</div><div class="sl">Brightness</div></div>
<div class="sc"><div class="sv">${d.led_enabled==='true'||d.led_enabled===true?'<span style="color:var(--acc)">ON</span>':'<span style="color:var(--txt3)">OFF</span>'}</div><div class="sl">LED</div></div>
`;function memBar(label,used,total,cls){const pct=total>0?Math.round(used/total*100):0;const bc=pct>80?'bf-bad':pct>60?'bf-warn':'bf-ok';return `<div class="mem-row">
<div class="mem-lbl"><span style="color:var(--txt3)">${label}</span>
<span style="color:var(--acc)">${(used/1024).toFixed(1)}/ ${(total/1024).toFixed(1)}KB (${pct}%)</span></div>
<div class="bar-wrap"><div class="bar-fill ${bc}" style="width:${pct||1}%"></div></div>
</div>`;}document.getElementById('memDiv').innerHTML=
memBar('RAM (Free)',d.heap_total-d.heap_free,d.heap_total)+

memBar('LittleFS',d.fs_used,d.fs_total);document.getElementById('siSpin').style.display='none';}catch(e){console.error(e);}}function closeModal(id){document.getElementById(id).classList.remove('on');}buildLed();loadFiles();loadSettings();</script></body></html>)rawhtml");
}

void handleConnect() {
  if(checkExit()) return;

  if(!wifiEnabled) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("GameOS", "12345678");
    server.begin();
    wifiEnabled = true;
  }

  unsigned long now = millis();

  // ── Анімація: пульсуюче кільце WiFi ─────────────────────────────────────
  static uint8_t  _cRing  = 0;   // радіус анімованого кільця
  static uint8_t  _cPhase = 0;
  static unsigned long _cT = 0;
  if (now - _cT >= 35) {
    _cT = now;
    _cRing  = (_cRing + 1) % 20;
    _cPhase = (_cPhase + 1) & 0x3F;
  }

  // ── Анімація: рядок-бігунок у рядку IP ───────────────────────────────────
  static uint8_t _cDot = 0;
  static unsigned long _cDotT = 0;
  if (now - _cDotT >= 400) { _cDotT = now; _cDot = (_cDot + 1) % 4; }

  u8g2.clearBuffer();

  // ── Шапка ─────────────────────────────────────────────────────────────────
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(2, 8, "WiFi CONNECT");
  u8g2.drawHLine(0, 10, 128);
  drawBattery();

  // ── Значок WiFi зі спалахами ──────────────────────────────────────────────
  const int WX = 20, WY = 38;
  bool dotPulse = ((_cPhase & 0x0F) < 10);
  if (dotPulse) u8g2.drawDisc(WX, WY+1, 2);

  uint8_t waveIdx = (_cPhase >> 2) % 4;
  if (waveIdx >= 1 || (_cPhase & 0x0F) > 2) {
    u8g2.drawCircle(WX, WY+1, 5);
    u8g2.setDrawColor(0); u8g2.drawBox(WX-6, WY+1, 13, 7); u8g2.setDrawColor(1);
  }
  if (waveIdx >= 2 || (_cPhase & 0x0F) > 6) {
    u8g2.drawCircle(WX, WY+1, 9);
    u8g2.setDrawColor(0); u8g2.drawBox(WX-10, WY+1, 21, 11); u8g2.setDrawColor(1);
  }
  if (waveIdx >= 3 || (_cPhase & 0x0F) > 10) {
    u8g2.drawCircle(WX, WY+1, 13);
    u8g2.setDrawColor(0); u8g2.drawBox(WX-14, WY+1, 29, 15); u8g2.setDrawColor(1);
  }
  if (dotPulse) u8g2.drawDisc(WX, WY+1, 2);

  // ── Текст справа від іконки ───────────────────────────────────────────────
  u8g2.setFont(u8g2_font_5x7_tf);

  u8g2.drawStr(40, 20, "SSID:");
  u8g2.drawStr(72, 20, "GameOS");

  u8g2.drawStr(40, 32, "PASS:");
  u8g2.drawStr(72, 32, "12345678");

  u8g2.drawStr(40, 44, "IP:");
  u8g2.drawStr(64, 44, "192.168.4.1");

  // Анімований індикатор активності
  char dotStr[5] = "    ";
  for (int d = 0; d < _cDot; d++) dotStr[d] = '.';
  u8g2.drawStr(40, 54, dotStr);

  // ── Нижня підказка ────────────────────────────────────────────────────────
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2,  62, "B:back");
  u8g2.drawStr(88, 62, "A:off WiFi");

  u8g2.sendBuffer();

  if(btn(BTN_B)) {
    currentMode = MODE_OTHER;
    otherMenuIndex = 6;
    otherMenuPos = 0;
    vibroMenu(20);
    delay(100);
    return;
  }

  if(btn(BTN_A)) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    server.stop();
    wifiEnabled = false;
    currentMode = MODE_OTHER;
    otherMenuIndex = 6;
    otherMenuPos = 0;
    vibroMenu(40);
    delay(100);
    return;
  }
}

void handleGetMemory() {
 String json = "{";
 
 json += "\"heap_free\":" + String(ESP.getFreeHeap()) + ",";
 json += "\"heap_total\":" + String(ESP.getHeapSize()) + ",";
 json += "\"heap_percent\":" + String((ESP.getFreeHeap() * 100) / ESP.getHeapSize()) + ",";
 
 json += "\"psram_free\":" + String(ESP.getFreePsram()) + ",";
 json += "\"psram_total\":" + String(ESP.getPsramSize()) + ",";
 
 json += "\"flash_size\":" + String(ESP.getFlashChipSize());
 
 json += "}";
 server.send(200, "application/json", json);
}

void wrapAndAppendLine(String text) {
 u8g2.setFont(u8g2_font_5x7_tf);
 String cleanText = "";
 bool inTag = false;
 for (int i = 0; i < text.length(); i++) {
 char c = text[i];
 if (c == '<') {
 inTag = true;
 } else if (c == '>') {
 inTag = false;
 } else if (!inTag) {
 cleanText += c;
 }
 }
 int startIdx = 0;
 int maxWidth = TXT_VIEWER_MAX_WIDTH;
 while (startIdx < cleanText.length() && txtViewerLineCount < 128) {
 int bestBreakIdx = startIdx;
 int currentWidth = 0;
 int idx = startIdx;
 while (idx < cleanText.length() && cleanText[idx] == ' ') {
 idx++;
 }
 startIdx = idx;
 while (idx < cleanText.length() && cleanText[idx] != '\n') {
 int wordStart = idx;
 while (idx < cleanText.length() && cleanText[idx] != ' ' && cleanText[idx] != '\n') {
 idx++;
 }
 String word = cleanText.substring(wordStart, idx);
 int wordWidth = u8g2.getUTF8Width(word.c_str());
 if (bestBreakIdx == startIdx) {
 if (wordWidth > maxWidth) {
 int charIdx = 0;
 int accWidth = 0;
 while (charIdx < word.length()) {
 int charWidth = u8g2.getUTF8Width(word.substring(0, charIdx + 1).c_str());
 if (accWidth + charWidth > maxWidth && charIdx > 0) {
 break;
 }
 accWidth = charWidth;
 charIdx++;
 }
 if (charIdx == 0) charIdx = 1;
 bestBreakIdx = wordStart + charIdx;
 currentWidth = accWidth;
 } else {
 bestBreakIdx = idx;
 currentWidth = wordWidth;
 }
 } else {
 int spaceWidth = 5;
 if (currentWidth + spaceWidth + wordWidth <= maxWidth) {
 bestBreakIdx = idx;
 currentWidth += spaceWidth + wordWidth;
 } else {
 break;
 }
 }
 while (idx < cleanText.length() && cleanText[idx] == ' ') {
 idx++;
 }
 }
 if (idx < cleanText.length() && cleanText[idx] == '\n') {
 bestBreakIdx = idx;
 idx++;
 }
 if (bestBreakIdx == startIdx && idx > startIdx) {
 bestBreakIdx = startIdx + 1;
 }
 String line = cleanText.substring(startIdx, bestBreakIdx);
 if (line.endsWith("\n")) {
 line.remove(line.length() - 1);
 }
 while (line.endsWith(" ")) {
 line = line.substring(0, line.length() - 1);
 }
 if (line.length() > 0 && txtViewerLineCount < 128) {
 txtViewerLines[txtViewerLineCount] = line;
 txtViewerLineCount++;
 }
 startIdx = bestBreakIdx;
 while (startIdx < cleanText.length() && cleanText[startIdx] == ' ') {
 startIdx++;
 }
 }
}

void wrapAndStoreFile(File f) {
 txtViewerLineCount = 0;
 while (f.available() && txtViewerLineCount < 128) {
 String raw = f.readStringUntil('\n');
 wrapAndAppendLine(raw);
 }
}

void drawTxtViewer() {
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_4x6_tf);
 
 u8g2.drawUTF8(2, 8, txtViewerCurrentFile.c_str());
 u8g2.drawHLine(0, 10, 128);
 
 int linesPerScreen = (TXT_VIEWER_BOTTOM - TXT_VIEWER_TOP) / TXT_VIEWER_FONT_HEIGHT;
 
 int maxScroll = max(0, txtViewerLineCount - linesPerScreen);
 txtViewerScroll = constrain(txtViewerScroll, 0, maxScroll);
 
 for (int i = 0; i < linesPerScreen && (txtViewerScroll + i) < txtViewerLineCount; i++) {
 int y = TXT_VIEWER_TOP + i * TXT_VIEWER_FONT_HEIGHT + 7; // +7 для baseline 5x7 шрифту
 String line = txtViewerLines[txtViewerScroll + i];
 
 if (line.length() > 0) {
 u8g2.drawUTF8(TXT_VIEWER_LEFT, y, line.c_str());
 }
 }
 
 u8g2.drawHLine(0, 56, 128);
 
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(5, 63, "<"); // LEFT - попередній
 u8g2.drawStr(20, 63, "^"); // UP - вверх
 u8g2.drawStr(35, 63, "v"); // DOWN - вниз
 u8g2.drawStr(50, 63, ">"); // RIGHT - наступний
 
 drawBattery();
 u8g2.sendBuffer();
}

static void txtDrawPageFrom(uint32_t startPos, uint32_t &outNextPos) {
 outNextPos = startPos;
 if (!txtFileOpen) return;

 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_6x12_t_cyrillic);

 u8g2.drawUTF8(2, 8, txtViewerCurrentFile.c_str());
 u8g2.drawHLine(0, 10, 128);

 int y = TXT_VIEWER_TOP + 7; // baseline
 
 for (int i = 0; i < TXT_VIEWER_LINES_PER_PAGE && (txtViewerCurrentLine + i) < txtFileLinesTotal; i++) {
 if (y > TXT_VIEWER_BOTTOM) break;
 
 u8g2.drawUTF8(TXT_VIEWER_LEFT, y, txtFileLines[txtViewerCurrentLine + i].c_str());
 y += TXT_VIEWER_FONT_HEIGHT;
 }

 drawBattery();
 u8g2.sendBuffer();
}

static void txtOpenForRead(const char* filename) {
 if (txtFileOpen) {
 txtFile.close();
 txtFileOpen = false;
 }

 String path = "/" + String(filename);
 txtFile = LittleFS.open(path, "r");
 if (!txtFile) {
 vibroMenu(60);
 return;
 }

 u8g2.setFont(u8g2_font_6x12_t_cyrillic);

 txtFileLinesTotal = 0;
 while (txtFile.available() && txtFileLinesTotal < 512) {
 String line = txtFile.readStringUntil('\n');
 if (line.endsWith("\r")) line.remove(line.length() - 1);
 
 int lineWidth = u8g2.getUTF8Width(line.c_str());
 
 if (lineWidth <= TXT_VIEWER_MAX_WIDTH) {
 txtFileLines[txtFileLinesTotal] = line;
 txtFileLinesTotal++;
 } else {
 int byteIdx = 0;
 int len = line.length();
 
 while (byteIdx < len && txtFileLinesTotal < 512) {
 String chunk = "";
 
 while (byteIdx < len) {
 int nextIdx = byteIdx + 1;
 
 while (nextIdx < len && (line.charAt(nextIdx) & 0xC0) == 0x80) {
 nextIdx++;
 }
 
 String testChunk = line.substring(byteIdx, nextIdx);
 String combined = chunk + testChunk;
 
 if (u8g2.getUTF8Width(combined.c_str()) > TXT_VIEWER_MAX_WIDTH) {
 if (chunk.length() == 0) {
 chunk = testChunk;
 byteIdx = nextIdx;
 }
 break;
 }
 
 chunk = combined;
 byteIdx = nextIdx;
 }
 
 if (chunk.length() > 0) {
 txtFileLines[txtFileLinesTotal] = chunk;
 txtFileLinesTotal++;
 } else {
 break;
 }
 }
 }
 }
 
 txtFile.close();
 txtFileOpen = true;
 txtViewerCurrentFile = String(filename);
 txtViewerCurrentLine = 0;
 txtKeyT = 0;

 currentMode = MODE_FILES_VIEW;
 vibroMenu(40);
}

void handleTxtViewer() {
 if (checkExit()) {
 if (txtFileOpen) { txtFile.close(); txtFileOpen = false; }
 currentMode = MODE_FILES;
 return;
 }

 if (!txtFileOpen) {
 currentMode = MODE_FILES;
 return;
 }

 unsigned long now = millis();

 if (btn(BTN_DOWN) && now - txtKeyT > 140) {
 if (txtViewerCurrentLine < txtFileLinesTotal - TXT_VIEWER_LINES_PER_PAGE) {
 txtViewerCurrentLine++;
 }
 vibroMenu(15);
 txtKeyT = now;
 }

 if (btn(BTN_UP) && now - txtKeyT > 140) {
 if (txtViewerCurrentLine > 0) {
 txtViewerCurrentLine--;
 }
 vibroMenu(15);
 txtKeyT = now;
 }

 if (btn(BTN_B) && now - txtKeyT > 160) {
 txtFileOpen = false;
 txtViewerCurrentLine = 0;

 currentMode = MODE_FILES;
 vibroMenu(40);
 txtKeyT = now;
 delay(120);
 return;
 }

 uint32_t dummy = 0;
 txtDrawPageFrom(0, dummy);
}

static void fbCopyName(char* dst, const char* src) {
 strncpy(dst, src, FB_NAME_LEN - 1);
 dst[FB_NAME_LEN - 1] = '\0';
}

static void fbBuildList() {
 fbCount = 0;

 File root = LittleFS.open("/");
 if (!root) { fbBuilt = true; return; }

 File f = root.openNextFile();
 while (f && fbCount < FB_MAX_FILES) {
 if (!f.isDirectory()) {
 const char* nm = f.name(); // часто починається з '/'
 if (nm && nm[0]) {
 if (strstr(nm, "/.") == nullptr && nm[0] != '.') {
 const char* view = (nm[0] == '/') ? (nm + 1) : nm;
 
 if (strstr(view, ".db") == nullptr && 
 strstr(view, "data.") == nullptr &&
 strstr(view, "system") == nullptr) {
 fbCopyName(fbNames[fbCount], view);
 fbCount++;
 }
 }
 }
 }
 f = root.openNextFile();
 yield();
 }
 root.close();

 if (fbIndex >= (int)fbCount) fbIndex = max(0, (int)fbCount - 1);
 if (fbIndex < 0) fbIndex = 0;

 fbBuilt = true;
}

static void fbNavStep(int dir) {
 if (fbCount == 0) return;
 fbIndex += dir;
 if (fbIndex < 0) fbIndex = 0;
 if (fbIndex > (int)fbCount - 1) fbIndex = (int)fbCount - 1;
 vibroMenu(12);
}

static void fbDrawLineTrimmed(int x, int y, const char* s, int maxW) {
 if (!s) return;
 int w = u8g2.getUTF8Width(s);
 if (w <= maxW) { u8g2.drawUTF8(x, y, s); return; }

 char buf[FB_NAME_LEN];
 fbCopyName(buf, s);
 const char* dots = "...";
 int dotsW = u8g2.getUTF8Width(dots);

 for (int i = (int)strlen(buf) - 1; i > 0; i--) {
 buf[i] = '\0';
 int ww = u8g2.getUTF8Width(buf);
 if (ww + dotsW <= maxW) {
 u8g2.drawUTF8(x, y, buf);
 u8g2.drawUTF8(x + ww, y, dots);
 return;
 }
 }
 u8g2.drawUTF8(x, y, dots);
}

void handleFiles() {
 if (checkExit()) return;

 if (!fbBuilt) {
  fbBuildList();
  fbKeyT = millis();
 }

 unsigned long now = millis();

 // ── Long-press A = delete ────────────────────────────────────────────────
 static unsigned long fbAHoldStart = 0;
 static bool fbALongHandled = false;
 bool aDown = (digitalRead(BTN_A) == LOW);
 if (aDown && fbCount > 0) {
  if (fbAHoldStart == 0) { fbAHoldStart = now; fbALongHandled = false; }
  unsigned long held = now - fbAHoldStart;
  if (held >= 800 && !fbALongHandled) {
   fbALongHandled = true;
   // ── Показуємо підтвердження видалення ────────────────────────────────
   const char* fname = fbNames[fbIndex];
   String fullPath = "/" + String(fname);
   size_t fsize = 0;
   {
    File f = LittleFS.open(fullPath, "r");
    if (f) { fsize = f.size(); f.close(); }
   }
   // Малюємо діалог і чекаємо відповіді
   bool confirmed = false;
   bool cancelled = false;
   unsigned long dlgT = millis();
   while (!confirmed && !cancelled) {
    esp_task_wdt_reset();
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_5x7_tf);
    // Заголовок
    u8g2.drawRFrame(4, 4, 120, 56, 3);
    u8g2.setDrawColor(0); u8g2.drawBox(5, 5, 118, 11); u8g2.setDrawColor(1);
    u8g2.drawStr(10, 13, "DELETE FILE?");
    u8g2.drawHLine(5, 15, 118);
    // Ім'я файлу — UTF-8 (підтримка кирилиці)
    u8g2.setFont(u8g2_font_4x6_tf);
    {
     // Обрізаємо безпечно по UTF-8 поки вміщається в 110px + "~"
     String fnStr = String(fname);
     bool trimmed = false;
     while (fnStr.length() > 0 && u8g2.getUTF8Width(fnStr.c_str()) > 110) {
      // Видаляємо останній символ (1 або 2 байти UTF-8)
      int l = (int)fnStr.length();
      if (l >= 2 && ((uint8_t)fnStr[l-1] & 0xC0) == 0x80) fnStr.remove(l-2);
      else fnStr.remove(l-1);
      trimmed = true;
     }
     if (trimmed) fnStr += "~";
     u8g2.drawUTF8(8, 25, fnStr.c_str());
    }
    // Розмір
    char szBuf[20];
    if (fsize >= 1024) sprintf(szBuf, "Size: %u KB", (unsigned)(fsize/1024));
    else               sprintf(szBuf, "Size: %u B",  (unsigned)fsize);
    u8g2.drawStr(8, 34, szBuf);
    u8g2.drawHLine(5, 38, 118);
    // Кнопки
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(10, 50, "A:YES");
    u8g2.drawStr(78, 50, "B:NO");
    u8g2.sendBuffer();
    delay(10);
    // Чекаємо відпускання A (воно ще утримується після довгого натискання)
    unsigned long wt = millis();
    while (digitalRead(BTN_A) == LOW && millis() - wt < 1000) {
     esp_task_wdt_reset(); delay(5);
    }
    delay(50); // стабілізація
    // Тепер чекаємо нового натискання
    unsigned long dlgWait = millis();
    while (!confirmed && !cancelled && millis() - dlgWait < 8000) {
     esp_task_wdt_reset();
     if (btn(BTN_A)) { confirmed = true; delay(80); break; }
     if (btn(BTN_B)) { cancelled = true; delay(80); break; }
     delay(10);
    }
    if (!confirmed && !cancelled) cancelled = true;
   }
   if (confirmed) {
    LittleFS.remove(fullPath);
    vibroMenu(60);
    fbBuilt = false;
    fbBuildList();
    if (fbIndex >= (int)fbCount && fbIndex > 0) fbIndex = (int)fbCount - 1;
    fbPos = fbIndex;
   }
   fbAHoldStart = 0;
   fbKeyT = now;
   return;
  }
  // Показуємо прогрес утримання — малюватиметься нижче в секції draw
 } else {
  fbAHoldStart = 0;
  fbALongHandled = false;
 }

 // Short tap A (відпустили раніше ніж 800мс) = відкрити файл
 static bool fbAPrev = false;
 // fbALongHandled: якщо спрацювало довге — не відкривати при відпусканні
 bool fbATap = (!aDown && fbAPrev && !fbALongHandled && now - fbKeyT > 120);
 fbAPrev = aDown;
 if (fbATap) {
  if (fbCount > 0) { txtOpenForRead(fbNames[fbIndex]); fbKeyT = now; return; }
 }

 if (btn(BTN_UP) && now - fbKeyT > 130) {
  fbNavStep(-1);
  fbKeyT = now; fbRepeatT = now; fbRepeatDir = -1;
 } else if (btn(BTN_DOWN) && now - fbKeyT > 130) {
  fbNavStep(+1);
  fbKeyT = now; fbRepeatT = now; fbRepeatDir = +1;
 }

 if (fbRepeatDir != 0) {
  if ((fbRepeatDir < 0 && !btn(BTN_UP)) || (fbRepeatDir > 0 && !btn(BTN_DOWN))) {
   fbRepeatDir = 0;
  } else if (now - fbRepeatT > 260) {
   fbNavStep(fbRepeatDir); fbRepeatT = now - 160;
  } else if (now - fbRepeatT > 90 && now - fbKeyT > 180) {
   fbNavStep(fbRepeatDir); fbRepeatT = now;
  }
 }

 if (btn(BTN_B) && now - fbKeyT > 150) {
  currentMode = MODE_OTHER;
  otherMenuIndex = 6; otherMenuPos = 6;
  vibroMenu(40); fbKeyT = now; delay(120); return;
 }

 if (btn(BTN_RIGHT) && now - fbKeyT > 220) {
  fbBuilt = false; fbBuildList();
  vibroMenu(25); fbKeyT = now; delay(120); return;
 }

 // ── Draw ─────────────────────────────────────────────────────────────────
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_t_cyrillic);
 u8g2.drawUTF8(38, 7, STR_FILES_HDR);
 u8g2.drawHLine(0, 9, 128);

 if (!fbBuilt) {
  u8g2.drawUTF8(20, 32, STR_LOADING);
 } else if (fbCount == 0) {
  u8g2.drawUTF8(25, 32, STR_NO_FILES);
 } else {
  fbPos += (fbIndex - fbPos) * 0.3f;

  const int itemsPerPage = 5;
  int pageStart = (fbIndex / itemsPerPage) * itemsPerPage;
  int pageEnd = min(pageStart + itemsPerPage, (int)fbCount);

  u8g2.setClipWindow(0, 10, 127, 63);
  for (int i = pageStart; i < pageEnd; i++) {
   int y = 19 + (i - pageStart) * 10;
   fbDrawLineTrimmed(16, y, fbNames[i], 108);
  }
  int cursorY = 19 + (int)((fbPos - pageStart) * 10);
  u8g2.drawRFrame(6, cursorY - 7, 116, 9, 2);
  u8g2.setMaxClipWindow();

  // Стрілки скролу
  u8g2.setFont(u8g2_font_4x6_tf);

  // Прогрес-бар видалення при утриманні A
  if (fbAHoldStart > 0 && !fbALongHandled && fbCount > 0) {
   unsigned long held2 = now - fbAHoldStart;
   if (held2 < 800) {
    uint8_t pw = (uint8_t)(held2 * 118 / 800);
    u8g2.drawStr(3, 63, "DEL");
    u8g2.drawFrame(22, 57, 100, 5);
    if (pw > 0) u8g2.drawBox(23, 58, pw > 98 ? 98 : pw, 3);
   }
  } else {
   u8g2.drawStr(2, 63, "A:open  hold A:del");
  }
 }

 drawBattery();
 u8g2.sendBuffer();
}

namespace Arkanoid {

#define ARK_PADDLE_W_DEFAULT 24
#define ARK_PADDLE_H         4
#define ARK_BALL_R           2
#define ARK_BRICK_ROWS       4
#define ARK_BRICK_COLS       6
#define ARK_BRICK_W          18
#define ARK_BRICK_H          5
#define ARK_BRICK_GAP        2
#define ARK_BRICK_TOP        10
#define ARK_MAX_LEVELS       15
#define ARK_MAX_POWERUPS     4
#define ARK_MAX_BALLS        4
#define ARK_BALL_SPD         2.0f   // єдина фіксована швидкість для всіх рівнів
#define ARK_SLOW_SPD         1.1f   // швидкість під slow
#define ARK_SLOW_DUR         3000   // ms тривалість slow
#define ARK_SLOW_RECOVER     4000   // ms повернення до норми
#define ARK_HS_ADDR          74
#define ARK_HS_MAGIC         0xA6

// ── EEPROM highscore ────────────────────────────────────────────────────────
static uint32_t arkHighScore = 0;
static bool     arkHsLoaded  = false;

static void arkSaveHs() {
 EEPROM.write(ARK_HS_ADDR, ARK_HS_MAGIC);
 EEPROM.write(ARK_HS_ADDR+1,  arkHighScore        & 0xFF);
 EEPROM.write(ARK_HS_ADDR+2, (arkHighScore >>  8) & 0xFF);
 EEPROM.write(ARK_HS_ADDR+3, (arkHighScore >> 16) & 0xFF);
 EEPROM.write(ARK_HS_ADDR+4, (arkHighScore >> 24) & 0xFF);
 EEPROM.commit();
}
static void arkLoadHs() {
 if (EEPROM.read(ARK_HS_ADDR) != ARK_HS_MAGIC) { arkHighScore = 0; }
 else {
  arkHighScore = (uint32_t)EEPROM.read(ARK_HS_ADDR+1)
               | ((uint32_t)EEPROM.read(ARK_HS_ADDR+2) <<  8)
               | ((uint32_t)EEPROM.read(ARK_HS_ADDR+3) << 16)
               | ((uint32_t)EEPROM.read(ARK_HS_ADDR+4) << 24);
 }
 arkHsLoaded = true;
}

// ── Типи ───────────────────────────────────────────────────────────────────
enum PUType { PU_NONE=0, PU_PADDLE_PLUS, PU_SLOW, PU_LIFE, PU_MULTIBALL };
struct PowerUp { int16_t x, y; PUType type; bool active; };
struct Ball     { float x, y, vx, vy; bool active; };

PowerUp powerups[ARK_MAX_POWERUPS];
Ball    balls[ARK_MAX_BALLS];
uint8_t bricks[ARK_BRICK_ROWS][ARK_BRICK_COLS];

int  paddleX, paddleW;
int  lives, score, arkLevel;
bool gameRunning, showMenu, levelTransition;
bool arkPaused = false; // пауза гри (доступна ззовні через Arkanoid::arkPaused)
unsigned long lastBallUpdate, transitionT;

// Плавне повернення швидкості: > 0 = slow активний, < 0 = повертається
float slowPhase;  // ARK_SLOW_DUR → 0 → -ARK_SLOW_RECOVER → (скидається)

// Анімації
static uint8_t  brickFlashR[ARK_BRICK_ROWS][ARK_BRICK_COLS]; // кадри спалаху цеглини
static int16_t  paddleBounceAnim = 0; // скільки кадрів анімація удару платформи
static bool     newRecordAnim    = false;

// ── 15 рівнів ──────────────────────────────────────────────────────────────
static const uint8_t LEVELS[ARK_MAX_LEVELS][ARK_BRICK_ROWS][ARK_BRICK_COLS] PROGMEM = {
 {{1,1,1,1,1,1},{1,1,1,1,1,1},{0,0,0,0,0,0},{0,0,0,0,0,0}}, // 1
 {{1,1,1,1,1,1},{0,1,1,1,1,0},{0,0,1,1,0,0},{0,0,0,0,0,0}}, // 2
 {{1,2,1,1,2,1},{1,1,1,1,1,1},{0,1,1,1,1,0},{0,0,0,0,0,0}}, // 3
 {{2,1,1,1,1,2},{1,2,1,1,2,1},{1,1,1,1,1,1},{0,0,0,0,0,0}}, // 4
 {{3,1,1,1,1,3},{1,2,1,1,2,1},{1,1,2,2,1,1},{0,1,1,1,1,0}}, // 5
 {{1,1,2,2,1,1},{1,2,1,1,2,1},{2,1,1,1,1,2},{1,1,1,1,1,1}}, // 6
 {{3,1,2,2,1,3},{1,2,1,1,2,1},{2,1,2,2,1,2},{1,1,1,1,1,1}}, // 7
 // 8: замість суцільної рамки — кути 3, щоб м'яч міг проходити між блоками
 {{3,2,1,1,2,3},{2,1,2,2,1,2},{2,1,3,3,1,2},{3,2,1,1,2,3}}, // 8
 {{1,2,1,1,2,1},{2,1,2,2,1,2},{1,2,1,1,2,1},{2,1,2,2,1,2}}, // 9
 {{3,2,1,1,2,3},{2,3,2,2,3,2},{1,2,2,2,2,1},{2,1,1,1,1,2}}, // 10
 // 11: замість суцільних країв — внутрішні 3 з проходами
 {{2,3,1,1,3,2},{3,2,1,1,2,3},{2,1,2,2,1,2},{3,2,1,1,2,3}}, // 11
 {{3,1,2,2,1,3},{1,3,1,1,3,1},{2,1,3,3,1,2},{1,2,1,1,2,1}}, // 12
 // 13: пом'якшено — менше 3-ів, є 2 і 1
 {{2,3,1,1,3,2},{3,2,1,1,2,3},{2,1,3,3,1,2},{3,2,1,1,2,3}}, // 13
 // 14: пом'якшено — деякі 3 замінено на 2
 {{2,2,3,2,2,3},{2,3,2,2,3,2},{3,2,2,2,2,3},{2,2,3,2,2,2}}, // 14
 // 15: фінальний — не повний ряд 3, є отвори
 {{3,2,1,1,2,3},{2,3,2,2,3,2},{3,1,2,2,1,3},{2,3,1,1,3,2}}, // 15
};

// ── Допоміжні ──────────────────────────────────────────────────────────────
void brickRect(int r, int c, int &bx, int &by) {
 bx = c * (ARK_BRICK_W + ARK_BRICK_GAP) + 2;
 by = ARK_BRICK_TOP + r * (ARK_BRICK_H + ARK_BRICK_GAP);
}

bool allClear() {
 for (int r = 0; r < ARK_BRICK_ROWS; r++)
  for (int c = 0; c < ARK_BRICK_COLS; c++)
   if (bricks[r][c] == 1 || bricks[r][c] == 2) return false;
 return true; // пройдено якщо не залишилось руйнівних блоків (3 — нерозбивні, не рахуємо)
}

void loadLevel() {
 int li = (arkLevel - 1) % ARK_MAX_LEVELS;
 for (int r = 0; r < ARK_BRICK_ROWS; r++)
  for (int c = 0; c < ARK_BRICK_COLS; c++) {
   bricks[r][c] = pgm_read_byte(&LEVELS[li][r][c]);
   brickFlashR[r][c] = 0;
  }
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) powerups[i].active = false;
}

void spawnBall(float x, float y, float vx, float vy) {
 for (int i = 0; i < ARK_MAX_BALLS; i++)
  if (!balls[i].active) { balls[i] = {x, y, vx, vy, true}; return; }
}

int activeBallCount() {
 int n = 0;
 for (int i = 0; i < ARK_MAX_BALLS; i++) if (balls[i].active) n++;
 return n;
}

// Поточна цільова швидкість
float curSpeed() {
 if (slowPhase > 0)  return ARK_SLOW_SPD;
 if (slowPhase < 0) {
  // Лінійно відновлюємо: slowPhase від -ARK_SLOW_RECOVER до 0
  float t = 1.0f + slowPhase / (float)ARK_SLOW_RECOVER; // 0→1
  return ARK_SLOW_SPD + (ARK_BALL_SPD - ARK_SLOW_SPD) * t;
 }
 return ARK_BALL_SPD;
}

void spawnPowerup(int row, int col) {
 if (random(100) >= 20) return; // 20% шанс
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) {
  if (!powerups[i].active) {
   int bx, by; brickRect(row, col, bx, by);
   powerups[i].x = bx + ARK_BRICK_W/2 - 3;
   powerups[i].y = by + ARK_BRICK_H;
   // slow рідше: 50% paddle+, 15% slow, 25% life, 10% multiball
   int rv = random(100);
   if      (rv < 50) powerups[i].type = PU_PADDLE_PLUS;
   else if (rv < 65) powerups[i].type = PU_SLOW;
   else if (rv < 90) powerups[i].type = PU_LIFE;
   else              powerups[i].type = PU_MULTIBALL;
   powerups[i].active = true;
   break;
  }
 }
}

void initLevel() {
 loadLevel();
 lives = 3; // скидаємо HP до 3 при кожному новому рівні
 paddleW = ARK_PADDLE_W_DEFAULT;
 paddleX = (128 - paddleW) / 2;
 for (int i = 0; i < ARK_MAX_BALLS; i++) balls[i].active = false;
 slowPhase = 0;
 paddleBounceAnim = 0;
 float spd = ARK_BALL_SPD;
 spawnBall(64.0f, 44.0f, (random(2) ? spd : -spd) * 0.72f, -spd * 0.92f);
 gameRunning = true;
 lastBallUpdate = millis();
}

void init() {
 score = 0;
 arkLevel = 1;
 lives = 3;
 arkPaused = false;
 newRecordAnim = false;
 if (!arkHsLoaded) arkLoadHs();
 initLevel();
}

// ── Фізика м'ячика ─────────────────────────────────────────────────────────
void updateBall(Ball &b) {
 if (!b.active) return;
 float tspd = curSpeed();

 b.x += b.vx;
 b.y += b.vy;

 // Стіни
 if (b.x <= ARK_BALL_R)       { b.x = ARK_BALL_R+1;       b.vx =  fabsf(b.vx); }
 if (b.x >= 128-ARK_BALL_R)   { b.x = 128-ARK_BALL_R-1;   b.vx = -fabsf(b.vx); }
 if (b.y <= ARK_BALL_R+8)     { b.y = ARK_BALL_R+9;        b.vy =  fabsf(b.vy); }

 // Платформа
 if (b.vy > 0 &&
     b.y+ARK_BALL_R >= 57 && b.y-ARK_BALL_R <= 61 &&
     b.x+ARK_BALL_R >= paddleX && b.x-ARK_BALL_R <= paddleX+paddleW) {
  b.y = 57 - ARK_BALL_R - 0.5f;
  b.vy = -fabsf(b.vy);
  float rel = (b.x - (paddleX + paddleW*0.5f)) / (paddleW*0.5f);
  float spd = sqrtf(b.vx*b.vx + b.vy*b.vy);
  b.vx = rel * spd * 1.1f;
  if (fabsf(b.vx) < 0.38f) b.vx = (b.vx >= 0 ? 0.38f : -0.38f);
  // Нормалізуємо до поточної швидкості
  float ns = sqrtf(b.vx*b.vx + b.vy*b.vy);
  if (ns > 0.01f) { b.vx = b.vx/ns*tspd; b.vy = b.vy/ns*tspd; }
  if (b.vy > -0.3f) b.vy = -0.3f; // vy завжди вгору після платформи
  paddleBounceAnim = 4;
  sndArkPaddle();
  vibroGame(12);
 }

 // Нормалізуємо швидкість (щоб не дрейфувала)
 {
  float ns = sqrtf(b.vx*b.vx + b.vy*b.vy);
  if (ns > 0.01f && fabsf(ns - tspd) > 0.05f) {
   b.vx = b.vx/ns*tspd;
   b.vy = b.vy/ns*tspd;
  }
 }

 // Цеглини
 bool hit = false;
 for (int r = 0; r < ARK_BRICK_ROWS && !hit; r++) {
  for (int c = 0; c < ARK_BRICK_COLS && !hit; c++) {
   if (bricks[r][c] == 0) continue;
   int bx, by; brickRect(r, c, bx, by);
   if (b.x+ARK_BALL_R > bx && b.x-ARK_BALL_R < bx+ARK_BRICK_W &&
       b.y+ARK_BALL_R > by && b.y-ARK_BALL_R < by+ARK_BRICK_H) {
    if (bricks[r][c] != 3) {
     bricks[r][c]--;
     score += (bricks[r][c] == 0) ? 10 + arkLevel*5 : 5;
     if (bricks[r][c] == 0) {
      spawnPowerup(r, c);
      brickFlashR[r][c] = 6;
      sndArkBreak();
     } else {
      brickFlashR[r][c] = 3;
      sndArkBrick();
     }
     vibroGame(15);
    } else {
     brickFlashR[r][c] = 2;
     sndArkWall();
    }
    float oL = (b.x+ARK_BALL_R) - bx;
    float oR = (bx+ARK_BRICK_W) - (b.x-ARK_BALL_R);
    float oT = (b.y+ARK_BALL_R) - by;
    float oB = (by+ARK_BRICK_H) - (b.y-ARK_BALL_R);
    float minO = min(min(oL,oR), min(oT,oB));
    if (minO == oT || minO == oB) b.vy = -b.vy;
    else                           b.vx = -b.vx;
    hit = true;
   }
  }
 }

 if (b.y > 68) b.active = false;
}

// ── Малювання ──────────────────────────────────────────────────────────────
void drawScene() {
 u8g2.clearBuffer();

 // ── HUD зверху: все на одній лінії, нічого не налазить ────────────────────
 u8g2.setFont(u8g2_font_4x6_tf);
 char buf[32];
 // Ліворуч: L:5  Sc:1234
 sprintf(buf, "L:%d", lives);
 u8g2.drawStr(2, 7, buf);
 int lx = 2 + u8g2.getStrWidth(buf) + 4;
 sprintf(buf, "Sc:%d", score);
 u8g2.drawStr(lx, 7, buf);
 // Праворуч: Lv15  B:70%
 int batPct = getBatteryPercent();
 sprintf(buf, "B:%d%%", batPct);
 int rw = u8g2.getStrWidth(buf);
 u8g2.drawStr(126 - rw, 7, buf);
 sprintf(buf, "Lv%d", arkLevel);
 int lw2 = u8g2.getStrWidth(buf);
 u8g2.drawStr(126 - rw - 4 - lw2, 7, buf);
 u8g2.drawHLine(0, 8, 128);

 // ── Цеглини з анімацією ────────────────────────────────────────────────────
 for (int r = 0; r < ARK_BRICK_ROWS; r++) {
  for (int c = 0; c < ARK_BRICK_COLS; c++) {
   uint8_t h = bricks[r][c];
   int bx, by; brickRect(r, c, bx, by);
   uint8_t fl = brickFlashR[r][c];
   if (fl > 0) brickFlashR[r][c]--;

   if (h == 0) {
    // Анімація зникнення — мигає кілька кадрів
    if (fl > 0 && (fl & 1)) {
     u8g2.drawFrame(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    }
    continue;
   }
   if (h == 3) {
    // Невразлива: рамка + діагональна лінія
    u8g2.drawFrame(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    u8g2.drawHLine(bx+1, by+2, ARK_BRICK_W-2);
    // При ударі — інвертуємо
    if (fl > 0) {
     u8g2.setDrawColor(0);
     u8g2.drawBox(bx+1, by+1, ARK_BRICK_W-2, ARK_BRICK_H-2);
     u8g2.setDrawColor(1);
    }
   } else if (h == 2) {
    u8g2.drawBox(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    u8g2.setDrawColor(0);
    if (fl > 0) {
     // Спалах — повністю заповнена (без вирізу)
    } else {
     u8g2.drawHLine(bx+1, by+1, ARK_BRICK_W-2);
    }
    u8g2.setDrawColor(1);
   } else { // h == 1
    if (fl > 0) {
     u8g2.drawFrame(bx, by, ARK_BRICK_W, ARK_BRICK_H); // спалах = рамка
    } else {
     u8g2.drawBox(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    }
   }
  }
 }

 // ── Powerups ──────────────────────────────────────────────────────────────
 u8g2.setFont(u8g2_font_4x6_tf);
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) {
  if (!powerups[i].active) continue;
  u8g2.drawRFrame(powerups[i].x, powerups[i].y, 7, 7, 1);
  const char* ch = "?";
  if (powerups[i].type == PU_PADDLE_PLUS) ch = "+";
  if (powerups[i].type == PU_SLOW)        ch = "S";
  if (powerups[i].type == PU_LIFE)        ch = "*";
  if (powerups[i].type == PU_MULTIBALL)   ch = "2";
  u8g2.drawStr(powerups[i].x+2, powerups[i].y+6, ch);
 }

 // ── Платформа з анімацією bounce ─────────────────────────────────────────
 int py = 57;
 if (paddleBounceAnim > 0) { py += 1; paddleBounceAnim--; } // платформа трохи вниз при ударі
 u8g2.drawBox(paddleX, py, paddleW, ARK_PADDLE_H);
 u8g2.setDrawColor(0);
 u8g2.drawHLine(paddleX+1, py+1, paddleW-2);
 u8g2.setDrawColor(1);

 // ── М'ячики ───────────────────────────────────────────────────────────────
 for (int i = 0; i < ARK_MAX_BALLS; i++)
  if (balls[i].active) u8g2.drawDisc((int)balls[i].x, (int)balls[i].y, ARK_BALL_R);

 // ── Slow індикатор: маленький прогрес-бар зліва ──────────────────────────
 if (slowPhase > 0) {
  // Зелений бар, зникає по мірі відновлення
  float t = slowPhase / (float)ARK_SLOW_DUR;
  uint8_t bh = (uint8_t)(t * 30);
  if (bh > 0) u8g2.drawVLine(0, 63 - bh, bh);
 }

 u8g2.sendBuffer();
}

// ── Головна функція ────────────────────────────────────────────────────────
void run() {
 if (!arkHsLoaded) arkLoadHs();
 if (checkExit()) {
  // Зберігаємо рекорд при виході
  if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
  else { arkSaveHs(); }
  currentMode = MODE_MENU; showMenu = true; return;
 }

 // ── Меню ──────────────────────────────────────────────────────────────────
 if (showMenu) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB12_tf);
  int tw = u8g2.getStrWidth("ARKANOID");
  u8g2.drawStr((128-tw)/2, 17, "ARKANOID");
  u8g2.drawHLine(0, 21, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(3, 30, "+pad  S slow  *life  2x balls");
  u8g2.drawHLine(0, 33, 128);
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr((128 - u8g2.getStrWidth("A - Start"))/2, 46, "A - Start");
  u8g2.drawStr((128 - u8g2.getStrWidth("B - Exit"))/2,  58, "B - Exit");
  // HI score — лівий нижній куток
  if (arkHighScore > 0) {
   u8g2.setFont(u8g2_font_4x6_tf);
   char hb[20]; sprintf(hb, "HI:%lu", arkHighScore);
   u8g2.drawStr(0, 63, hb);
  }
  u8g2.sendBuffer();
  if (btn(BTN_A)) { showMenu = false; init(); sndArkStart(); vibroGame(40); delay(200); }
  if (btn(BTN_B)) { currentMode = MODE_GAMES; gamesMenuIndex = 3; gamesMenuPos = 3; showMenu = true; menuBackBeep(); vibroGame(40); delay(200); }
  delay(10); return;
 }

 // ── Level transition ───────────────────────────────────────────────────────
 if (levelTransition) {
  unsigned long now = millis();
  if (now - transitionT < 1600) {
   u8g2.clearBuffer();
   u8g2.setFont(u8g2_font_ncenB10_tf);
   char buf[20]; sprintf(buf, "LEVEL %d", arkLevel);
   u8g2.drawStr((128-u8g2.getUTF8Width(buf))/2, 26, buf);
   u8g2.setFont(u8g2_font_5x7_tf);
   char buf2[20]; sprintf(buf2, "Score: %d", score);
   u8g2.drawStr((128-u8g2.getStrWidth(buf2))/2, 40, buf2);
   drawBattery();
   u8g2.sendBuffer();
   return;
  }
  levelTransition = false;
  initLevel();
  return;
 }

 // ── Game over / Win ────────────────────────────────────────────────────────
 if (!gameRunning) {
  bool won = (lives > 0);
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB10_tf);
  const char* gstr = won ? "YOU WIN!" : "GAME OVER";
  u8g2.drawStr((128-u8g2.getStrWidth(gstr))/2, 17, gstr);
  u8g2.setFont(u8g2_font_5x7_tf);
  char buf[24]; sprintf(buf, "Score: %d", score);
  u8g2.drawStr((128-u8g2.getStrWidth(buf))/2, 30, buf);
  if (newRecordAnim && (millis()/400)%2) {
   u8g2.drawStr((128-u8g2.getStrWidth("* NEW BEST! *"))/2, 42, "* NEW BEST! *");
  } else if (arkHighScore > 0) {
   char hb[24]; sprintf(hb, "Best: %lu", arkHighScore);
   u8g2.drawStr((128-u8g2.getStrWidth(hb))/2, 42, hb);
  }
  u8g2.drawStr((128-u8g2.getStrWidth("A:Play  B:Menu"))/2, 56, "A:Play  B:Menu");
  u8g2.sendBuffer();
  static unsigned long goT = 0;
  if (goT == 0) goT = millis();
  if (millis() - goT > 300) {
   if (btn(BTN_A)) { goT = 0; newRecordAnim = false; init(); vibroGame(40); delay(200); }
   if (btn(BTN_B)) { goT = 0; newRecordAnim = false; showMenu = true; currentMode = MODE_GAMES; vibroGame(40); delay(200); return; }
  }
  delay(10); return;
 }

 // ── Гра ───────────────────────────────────────────────────────────────────
 unsigned long now = millis();

 // ── Пауза: B → пауза, A → продовжити ─────────────────────────────────────
 static bool arkPausePrevB = false;
 bool arkBNow = (digitalRead(BTN_B) == LOW);
 if (!arkPaused) {
  // Вхід у паузу при натисканні B (edge detection)
  if (arkBNow && !arkPausePrevB) { arkPaused = true; sndArkPause(); vibroGame(20); }
 }
 arkPausePrevB = arkBNow;

 if (arkPaused) {
  static bool _arkDrw = false;
  if (!_arkDrw) {
   drawScene();
   u8g2.setDrawColor(0); u8g2.drawBox(18, 18, 92, 30); u8g2.setDrawColor(1);
   u8g2.drawRFrame(18, 18, 92, 30, 3);
   u8g2.setFont(u8g2_font_7x13B_tr);
   u8g2.drawStr((128-u8g2.getStrWidth("PAUSE"))/2, 31, "PAUSE");
   u8g2.setFont(u8g2_font_4x6_tf);
   u8g2.drawStr((128-u8g2.getStrWidth("A:resume  A+B:menu"))/2, 44, "A:resume  A+B:menu");
   u8g2.sendBuffer();
   _arkDrw = true;
   if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
  }
  static bool _arkPrevA = true;
  bool _arkA = (digitalRead(BTN_A) == LOW);
  bool _arkBx = (digitalRead(BTN_B) == LOW);
  // A+B = вихід до меню ігор
  if (_arkA && _arkBx) {
   arkPaused = false; _arkDrw = false;
   if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
   showMenu = true; currentMode = MODE_GAMES;
   while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
   exitLockUntil = millis() + 400;
   return;
  }
  // A alone = resume
  if (_arkA && !_arkBx && !_arkPrevA) { arkPaused = false; _arkDrw = false; lastBallUpdate = millis(); }
  _arkPrevA = _arkA;
  delay(8); return;
 }

 if (btn(BTN_LEFT)  && paddleX > 0)             paddleX -= 4;
 if (btn(BTN_RIGHT) && paddleX < 128-paddleW)   paddleX += 4;

 // Powerup падіння і збір
 static unsigned long puFallT = 0;
 bool puFallTick = (now - puFallT >= 40);
 if (puFallTick) puFallT = now;
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) {
  if (!powerups[i].active) continue;
  if (puFallTick) powerups[i].y++;
  if (powerups[i].y+7 >= 57 && powerups[i].y <= 62 &&
      powerups[i].x+7 >= paddleX && powerups[i].x <= paddleX+paddleW) {
   switch (powerups[i].type) {
    case PU_PADDLE_PLUS:
     paddleW = min(54, paddleW+10);
     vibroGame(50); break;
    case PU_SLOW:
     slowPhase = ARK_SLOW_DUR;
     for (int j = 0; j < ARK_MAX_BALLS; j++) {
      if (!balls[j].active) continue;
      float ns = sqrtf(balls[j].vx*balls[j].vx + balls[j].vy*balls[j].vy);
      if (ns > 0.01f) { balls[j].vx = balls[j].vx/ns*ARK_SLOW_SPD; balls[j].vy = balls[j].vy/ns*ARK_SLOW_SPD; }
     }
     sndArkPowerup(); vibroGame(40); break;
    case PU_LIFE:
     lives = min(9, lives+1);
     sndArkPowerup(); vibroGame(80); break;
    case PU_MULTIBALL: {
     int existing = activeBallCount();
     for (int j = 0; j < ARK_MAX_BALLS && existing > 0; j++) {
      if (!balls[j].active) continue;
      existing--;
      float spd = curSpeed();
      float nx = -balls[j].vy*0.55f + balls[j].vx*0.83f;
      float ny =  balls[j].vx*0.55f + balls[j].vy*0.83f;
      float ns = sqrtf(nx*nx+ny*ny);
      if (ns > 0.01f) { nx=nx/ns*spd; ny=ny/ns*spd; }
      spawnBall(balls[j].x, balls[j].y+1, nx, ny);
     }
     vibroGame(60); break;
    }
    default: break;
   }
   powerups[i].active = false;
  }
  if (powerups[i].y > 65) powerups[i].active = false;
 }

 // Slow таймер: спочатку рахує вниз до 0, потім переходить в -ARK_SLOW_RECOVER
 if (slowPhase > 0) {
  slowPhase -= 16.0f;
  if (slowPhase <= 0) slowPhase = -(float)ARK_SLOW_RECOVER; // починаємо відновлення
 } else if (slowPhase < 0) {
  slowPhase += 16.0f;
  if (slowPhase >= 0) slowPhase = 0; // відновлення завершено
 }

 // Оновлення м'ячиків
 if (now - lastBallUpdate >= 16) {
  lastBallUpdate = now;
  for (int i = 0; i < ARK_MAX_BALLS; i++) updateBall(balls[i]);

  if (activeBallCount() == 0) {
   lives--;
   sndArkLose();
   vibroGame(100);
   ledFlash(220,0,0,500);
   if (lives <= 0) {
    if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); newRecordAnim=true; }
    gameRunning = false;
   } else {
    paddleX = (128-paddleW)/2;
    float spd = curSpeed();
    spawnBall(64.0f, 44.0f, (random(2)?spd:-spd)*0.72f, -spd*0.92f);
   }
  }

  if (gameRunning && allClear()) {
   if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
   arkLevel++;
   if (arkLevel > ARK_MAX_LEVELS) {
    sndArkWin();
    if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); newRecordAnim=true; }
    gameRunning = false;
   } else {
    levelTransition = true;
    transitionT = millis();
    sndArkWin();
    vibroGame(100); ledFlash(0,220,0,700);
   }
  }
 }

 drawScene();
 // LED керується через applyMenuLed (MODE_ARKANOID case) — не пишемо тут
 ledFlashUpdate(); // тільки гасимо активний спалах якщо є
 delay(8);
}

} // namespace Arkanoid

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
 digitalWrite(IR_PIN, HIGH);
 delayMicroseconds((uint32_t)ontime * 10);
 digitalWrite(IR_PIN, LOW);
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

bool irPlayFile(const char* filename) {
 // Зупиняємо IRrecv перед передачею — конфлікт таймерів ESP32
 irReceiverDestroy();

 // Підтримуємо і старий формат "name.ir" і новий "/ir/name.ir"
 String path;
 if (String(filename).startsWith("/")) {
  path = String(filename);
 } else {
  path = "/ir/"; path += filename;
  if (!LittleFS.exists(path)) { path = "/"; path += filename; }
 }
 File f = LittleFS.open(path, "r");
 if (!f) return false;

 String protocol = "";
 uint8_t parsedBits = 32;
 String sigType = "";
 uint32_t flipAddr = 0xFFFFFFFF; // Flipper Zero: address field
 uint32_t flipCmd  = 0xFFFFFFFF; // Flipper Zero: command field
 uint32_t rawFreq  = 38000;

 while (f.available()) {
 String line = f.readStringUntil('\n'); line.trim();
 if (line.length() == 0 || line.startsWith("#")) continue;

 if (line.startsWith("type:")) {
  sigType = line.substring(5); sigType.trim(); sigType.toLowerCase();
  // Скидаємо поля при новому сигналі
  flipAddr = 0xFFFFFFFF; flipCmd = 0xFFFFFFFF; rawFreq = 38000;
 }
 if (line.startsWith("protocol:")) {
  protocol = line.substring(9); protocol.trim(); protocol.toLowerCase();
 }
 if (line.startsWith("bits:")) {
  String tmp = line.substring(5); tmp.trim();
  parsedBits = (uint8_t)tmp.toInt();
 }
 // Flipper Zero: address та command окремими полями
 if (line.startsWith("address:")) {
  String tmp = line.substring(8); tmp.trim();
  // Формат: "08 13 00 00" — перший байт = адреса, другий = ~адреса
  tmp.replace(" ","");
  flipAddr = strtoul(tmp.c_str(), nullptr, 16);
 }
 if (line.startsWith("command:")) {
  String tmp = line.substring(8); tmp.trim();
  tmp.replace(" ","");
  flipCmd = strtoul(tmp.c_str(), nullptr, 16);
 }

 if (sigType == "raw" && line.startsWith("frequency:")) {
  String tmp = line.substring(10); tmp.trim();
  rawFreq = (uint32_t)tmp.toInt();
  if (rawFreq < 10000 || rawFreq > 60000) rawFreq = 38000;
 }

 if (sigType == "raw" && line.startsWith("data:")) {
  String d = line.substring(5); d.trim();
  tvb_setCarrier(rawFreq);
  bool mark = true; int s = 0;
  for (int i = 0; i <= (int)d.length(); i++) {
   if (i == (int)d.length() || d[i] == ' ') {
    String ns = d.substring(s, i); ns.trim();
    if (ns.length() > 0) {
     uint32_t t2 = (uint32_t)ns.toInt();
     if (t2 > 0) {
      if (mark) {
       irMark(t2);   // точний mark 1 в 1
      } else {
       irSpace(t2);  // точний space — без обрізання! паузи між кадрами важливі
      }
     }
     mark = !mark; // завжди чергуємо незалежно від t2
    }
    s = i + 1;
   }
  }
  irSpace(0); // гасимо LED після всього сигналу
  esp_task_wdt_reset();
  sigType = ""; protocol = ""; parsedBits = 32; rawFreq = 38000;
 }

 // Parsed: або через data: hex або через address: + command: (Flipper Zero)
 bool haveAddrCmd = (flipAddr != 0xFFFFFFFF && flipCmd != 0xFFFFFFFF);
 bool readyToSend = false;
 uint32_t codeToSend = 0;

 if (sigType == "parsed" && line.startsWith("data:")) {
  String hex = line.substring(5); hex.trim();
  hex.replace("0x",""); hex.replace("0X","");
  codeToSend = strtoul(hex.c_str(), nullptr, 16);
  readyToSend = true;
 } else if (sigType == "parsed" && haveAddrCmd) {
  // Flipper Zero parsed format: address + command fields
  // address: "08 13 00 00" → byte0=0x08(addr), byte1=0x13(~addr)
  // command: "87 78 00 00" → byte0=0x87(cmd),  byte1=0x78(~cmd)
  // NEC wire order (LSB first per byte): addr, ~addr, cmd, ~cmd
  uint8_t addr    = (flipAddr >>  0) & 0xFF; // byte0 of address field
  uint8_t addrInv = (flipAddr >>  8) & 0xFF; // byte1 of address field
  uint8_t cmd     = (flipCmd  >>  0) & 0xFF; // byte0 of command field
  uint8_t cmdInv  = (flipCmd  >>  8) & 0xFF; // byte1 of command field
  // Pack as 32-bit: byte3=cmdInv, byte2=cmd, byte1=addrInv, byte0=addr
  codeToSend = ((uint32_t)cmdInv << 24) | ((uint32_t)cmd << 16) |
               ((uint32_t)addrInv << 8) | (uint32_t)addr;
  readyToSend = true;
  flipAddr = 0xFFFFFFFF; flipCmd = 0xFFFFFFFF;
 }

 if (readyToSend) {
  if (protocol == "nec" || protocol == "nec42" || protocol == "necext" || protocol == "") {
   irSendNEC(codeToSend);
  } else if (protocol == "samsung32" || protocol == "samsung") {
   irSendSamsung(codeToSend);
  } else if (protocol == "rc5" || protocol == "rc5x") {
   irSendRC5(codeToSend, parsedBits > 0 ? parsedBits : 12);
  } else if (protocol == "rc6") {
   irSendRC6(codeToSend, parsedBits > 0 ? parsedBits : 20);
  } else if (protocol.startsWith("sirc") || protocol == "sony") {
   uint8_t sb = (protocol == "sirc15") ? 15 : (protocol == "sirc20") ? 20 : 12;
   if (parsedBits > 0) sb = parsedBits;
   irSendSIRC(codeToSend, sb);
  } else {
   irSendNEC(codeToSend);
  }
  sigType = ""; protocol = ""; parsedBits = 32;
 }
 }
 f.close();
 if(builtinPin<40 && !irD2Locked)
 digitalWrite(builtinPin, builtinLedEnabled ? HIGH : LOW);
 return true;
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
 t.duty_resolution = LEDC_TIMER_16_BIT; // 65535 steps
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
 uint32_t duty = (uint32_t)(us * 65535UL / 20000UL);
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

enum ToolMode { TOOL_MENU, TOOL_TV_KILLER, TOOL_IR_BLINK, TOOL_IR_FILES,
                TOOL_IR_RX, TOOL_IR_COPY,
                TOOL_GPIO16, TOOL_NRF24, TOOL_NRF24_SPECTRUM,
                TOOL_SERVO, TOOL_LED, TOOL_LED2, TOOL_BUZZER };
ToolMode toolMode = TOOL_MENU;

// ── IR RX — рахує сигнали, при кожному новому показує код ───────────────────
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

 if (now - lastDraw > 100) {
 lastDraw = now;
 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(30, 8, "TV KILLER");
 u8g2.drawHLine(0, 10, 128);

 int total = (int)num_EUcodes + (int)num_NAcodes;
 int pct = (total > 0) ? ((int)codeIdx * 100 / total) : 0;
 int prog = (total > 0) ? ((int)codeIdx * 100 / total) : 0; // 0..100
 int barW = prog; // 100px ширина бару
 u8g2.drawFrame(2, 13, 100, 7);
 if (barW > 0) u8g2.drawBox(2, 13, barW, 7);
 char pctBuf[6];
 sprintf(pctBuf, "%d%%", pct);
 u8g2.drawStr(105, 19, pctBuf);

 u8g2.setCursor(2, 30);
 if (!running) { u8g2.print("READY  "); }
 else if (paused) { u8g2.print("PAUSED "); }
 else { u8g2.print("SENDING"); }
 u8g2.print(" ");
 u8g2.print(codeIdx);
 u8g2.print("/");
 u8g2.print(total);

 u8g2.setFont(u8g2_font_4x6_tf);
 if (!running) {
 u8g2.drawStr(5, 44, "A:start B:exit");
 } else if (paused) {
 u8g2.drawStr(5, 44, "A:pause/stop B:exit");
 } else {
 u8g2.drawStr(5, 44, "A:pause/stop B:exit");
 }
 u8g2.drawStr(5, 54, "A:stop");

 drawBattery();
 u8g2.sendBuffer();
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

 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(47, 8, "GPIO");
 u8g2.drawHLine(0, 10, 128);

 char pinBuf[8]; sprintf(pinBuf, "GPIO %d", extraPin);
 u8g2.setFont(u8g2_font_10x20_tf);
 int pw = u8g2.getStrWidth(pinBuf);
 u8g2.drawStr((128 - pw) / 2, 36, pinBuf);

 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(4, 36, "<");
 u8g2.drawStr(120, 36, ">");

 u8g2.setFont(u8g2_font_5x7_tf);
 const char* stateStr = gpio16State ? "HIGH" : "LOW";
 int sw = u8g2.getStrWidth(stateStr);
 u8g2.drawStr((128 - sw) / 2, 50, stateStr);

 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(0, 63, "A:toggle </>:pin B:back");

 drawBattery();
 u8g2.sendBuffer();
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
 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_6x10_tf);
 u8g2.drawStr(2,10,"SERVO");
 char buf[20];
 sprintf(buf,"Pin:%d Ang:%d", servoGpio, servoAngle);
 u8g2.drawStr(2,26,buf);
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(2,50,"A:center");
 u8g2.drawStr(2,58,"< > +/-1");
 drawBattery();
 u8g2.sendBuffer();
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
 wsTarget = ledEnabled ? 255.0f : 0.0f;
 userLedLocked = true; // тримати цей ефект скрізь
 saveSettings(); lk=now;
 }
 if(btn(BTN_RIGHT) && now-lk>180) {
 ledColorIndex=(ledColorIndex+1)%ledColorCount;
 wsTarget = ledEnabled ? 255.0f : 0.0f;
 userLedLocked = true; // тримати цей ефект скрізь
 saveSettings(); lk=now;
 }
 if(btn(BTN_A) && now-lk>200) {
 ledEnabled=!ledEnabled;
 wsTarget = ledEnabled ? 255.0f : 0.0f;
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

 u8g2.clearBuffer(); u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(40, 8, "LED CTRL");
 u8g2.drawHLine(0, 10, 128);

 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(2,22,"WS:");
 u8g2.drawStr(24,22, ledEnabled?"ON ":"OFF");
 const char* cname = ledColorNames[ledColorIndex % ledColorCount];
 u8g2.drawStr(50,22, cname);

 u8g2.drawStr(2,33,"D2:");
 u8g2.drawStr(24,33, D2_FX_NAMES[d2Effect]);

 u8g2.drawFrame(2,36,124,4);
 int bw=(int)(122.0f*ledColorIndex/(float)(ledColorCount-1));
 if(bw>0) u8g2.drawBox(3,37,bw,2);

 u8g2.drawFrame(2,42,124,4);
 int bw2=(int)(122.0f*d2Effect/(float)(D2_FX_COUNT-1));
 if(bw2>0) u8g2.drawBox(3,43,bw2,2);

 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(0,55,"A:ws </>:color UP/DN:d2");

 drawBattery();
 u8g2.sendBuffer();
}
#define LED2_PIN 2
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

 u8g2.clearBuffer();
 u8g2.drawBox(0,0,128,10); u8g2.setDrawColor(0);
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(20,8,"LED STRIP");
 u8g2.setDrawColor(1);

 u8g2.setFont(u8g2_font_ncenB14_tr);
 char nb[8]; sprintf(nb,"%d",led2Count);
 int nw=u8g2.getStrWidth(nb);
 u8g2.drawStr((128-nw)/2, 40, nb);

 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(28,52,"pixel(s)");

 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(0,63,"</>:1 UP/DN:10 A:ok B:back");
 u8g2.sendBuffer();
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

 u8g2.clearBuffer();
 u8g2.drawBox(0,0,128,10); u8g2.setDrawColor(0);
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(20,8,"LED STRIP");
 u8g2.setDrawColor(1);

 u8g2.setFont(u8g2_font_5x7_tf);
 const char* fn = LED2_FX_NAMES[led2Effect];
 int fw = u8g2.getStrWidth(fn);
 u8g2.drawStr((128-fw)/2, 28, fn);

 u8g2.setFont(u8g2_font_4x6_tf);
 char idx[12]; sprintf(idx,"%d/%d", led2Effect+1, LED2_FX_COUNT);
 u8g2.drawStr((128-u8g2.getStrWidth(idx))/2, 39, idx);

 char bri[16]; sprintf(bri,"Bright:%d%%", strip2.getBrightness()*100/255);
 u8g2.drawStr((128-u8g2.getStrWidth(bri))/2, 50, bri);

 u8g2.sendBuffer();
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
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(35, 8, "SPECTRUM");
 u8g2.drawHLine(0, 10, 128);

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

static void buzTone(uint16_t freq){
 if(!freq||!buzVol){if(_buzInited)ledcWriteTone(BUZZER_CH,0);return;}
 static const uint8_t D[]={0,8,32,64,128,200};
 ledcSetup(BUZZER_CH,freq,8);
 ledcAttachPin(BUZZER_PIN,BUZZER_CH);
 _buzInited=true;
 ledcWrite(BUZZER_CH,D[buzVol]);
}
static void buzStop(){if(!_buzInited)return;ledcWrite(BUZZER_CH,0);ledcWriteTone(BUZZER_CH,0);}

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
 u8g2.clearBuffer();
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(43,8,"BUZZER");
 u8g2.drawHLine(0,10,128);
 u8g2.setFont(u8g2_font_6x10_tf);
 const char*mn=melodies[buzMelIdx].n;
 u8g2.drawStr((128-u8g2.getStrWidth(mn))/2,28,mn);
 u8g2.setFont(u8g2_font_5x7_tf);
 u8g2.drawStr(4,28,"<");u8g2.drawStr(120,28,">");
 u8g2.drawStr(47,40,buzPlaying?"PLAY":"STOP");
 u8g2.drawStr(2,52,"VOL:");
 u8g2.drawFrame(26,44,62,8);
 int vw=60*buzVol/5;
 if(vw>0)u8g2.drawBox(27,45,vw,6);
 char vb[4];sprintf(vb,"%d",buzVol);u8g2.drawStr(92,52,vb);
 u8g2.setFont(u8g2_font_4x6_tf);
 u8g2.drawStr(0,63,"A:play UP/DN:vol <>:song");
 drawBattery();
 u8g2.sendBuffer();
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


// ============================================================
// HOPPER - Full port from ArduboyWorks by OBONO (OBN-Y02 v0.22)
// Files merged: game.cpp + title.cpp + logo.cpp + MyArduboy.cpp
// Ported to: ESP32 + SH1106 128x64 OLED (U8g2) + Buzzer pin 5
// ============================================================
namespace Hopper {

// ============================================================
//  COMMON DEFINES & TYPES
// ============================================================

typedef unsigned char   uchar;
typedef unsigned int    uint;

// ---- game.cpp defines ----
enum {
    HOP_STATE_START = 0,
    HOP_STATE_GAME,
    HOP_STATE_CLEAR,
    HOP_STATE_OVER,
    HOP_STATE_PAUSE,
};

#define HOP_FLOORS_MANAGE   10
#define HOP_FLOORS_LEVEL    50

enum {
    HOP_FLRTYPE_NONE = 0,
    HOP_FLRTYPE_NORMAL,
    HOP_FLRTYPE_MOVE,
    HOP_FLRTYPE_VANISH,
    HOP_FLRTYPE_SMALL,
    HOP_FLRTYPE_GOAL,
};

#define HOP_FLOOR_Z_MAX     4096
#define HOP_CHIPS           64
#define HOP_CHIP_ZRANGE     1024
#define HOP_CENTER_X        64
#define HOP_CENTER_Y        32
#define HOP_PI              3.141592653589793f
#define HOP_ALIGN_LEFT      0
#define HOP_ALIGN_RIGHT     2

#define hopNextFloorIdx(i)  (((i) + 1) % HOP_FLOORS_MANAGE)
#define hopMid(a, b, c)     max(min((decltype(b))(b), (decltype(b))(c)), (decltype(b))(a))
#define hopSign(n)          (((n) > 0) - ((n) < 0))

// ---- title.cpp defines ----
enum {
    HOP_TMENU = 0,
    HOP_TRECORD,
    HOP_TCREDIT,
};
enum {
    HOP_MENU_START = 0,
    HOP_MENU_RECORD,
    HOP_MENU_CREDIT,
};
#define HOP_EEPROM_ADDR     30   // uses 30..55 (safe range)
#define FLAPPY_EEPROM_ADDR  56   // uses 56..58 (magic + uint16_t high score)
#define HOP_EEPROM_SIG      0x48504552UL  // "HPER"

// ---- logo.cpp defines ----
#define HOP_SIGNAL_PTN      0xEEE3AA3AU

// ============================================================
//  STRUCTS
// ============================================================

typedef struct {
    uint8_t type;
    uint8_t pos;
    int16_t x, y, z;
    int16_t vx, vy;
    uint8_t size, sizeBack;
} HOP_FLOOR;

typedef struct {
    int16_t x, y;
} HOP_CHIP;

// ============================================================
//  PROGMEM SPRITE DATA  (from game.cpp)
// ============================================================

PROGMEM static const uint8_t hopImgPlayers[][8] = { // 8x8 x16 rotations
    { 0x66, 0x24, 0x3C, 0xFF, 0x3C, 0x5A, 0x5A, 0x3C },
    { 0x30, 0x13, 0xFD, 0x3C, 0x5A, 0xB5, 0xF4, 0x38 },
    { 0x0C, 0x44, 0x3F, 0x5D, 0xBC, 0xF4, 0x6A, 0x30 },
    { 0x26, 0x12, 0x6C, 0x9C, 0xFF, 0xED, 0x54, 0x64 },
    { 0x08, 0x69, 0x9F, 0xFC, 0xFC, 0x9F, 0x69, 0x08 },
    { 0x64, 0x54, 0xED, 0xFF, 0x9C, 0x6C, 0x12, 0x26 },
    { 0x30, 0x6A, 0xF4, 0xBC, 0x5D, 0x3F, 0x44, 0x0C },
    { 0x38, 0xF4, 0xB5, 0x5A, 0x3C, 0xFD, 0x13, 0x30 },
    { 0x3C, 0x5A, 0x5A, 0x3C, 0xFF, 0x3C, 0x24, 0x66 },
    { 0x1C, 0x2F, 0xAD, 0x5A, 0x3C, 0xBF, 0xC8, 0x0C },
    { 0x0C, 0x56, 0x2F, 0x3D, 0xBA, 0xFC, 0x22, 0x30 },
    { 0x26, 0x2A, 0xB7, 0xFF, 0x39, 0x36, 0x48, 0x64 },
    { 0x10, 0x96, 0xF9, 0x3F, 0x3F, 0xF9, 0x96, 0x10 },
    { 0x64, 0x48, 0x36, 0x39, 0xFF, 0xB7, 0x2A, 0x26 },
    { 0x30, 0x22, 0xFC, 0xBA, 0x3D, 0x2F, 0x56, 0x0C },
    { 0x0C, 0xC8, 0xBF, 0x3C, 0x5A, 0xAD, 0x2F, 0x1C },
};

PROGMEM static const uint8_t hopPosEyesMask[16] = {
    0x24, 0x34, 0x33, 0x43, 0x42, 0x41, 0x31, 0x30,
    0x20, 0x10, 0x11, 0x01, 0x02, 0x03, 0x13, 0x14
};

PROGMEM static const uint8_t hopImgFloor[][4] = { // floor patterns 4-byte each
    { 0x55, 0xAA, 0x55, 0xAA }, // NORMAL
    { 0x33, 0x66, 0xCC, 0x99 }, // MOVE
    { 0x00, 0xAA, 0x00, 0xAA }, // VANISH
    { 0x55, 0xFF, 0x55, 0xFF }  // SMALL
};

PROGMEM static const uint8_t hopImgFigures[][16] = { // 8x12 digits 0-9
    { 0x78,0xFC,0xFE,0x86,0xFE,0xFC,0x78,0x00, 0x00,0x00,0x01,0x01,0x01,0x00,0x00,0x00 },
    { 0x8C,0x8C,0xFE,0xFE,0xFE,0x86,0x80,0x00, 0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x00 },
    { 0x0C,0x86,0xE6,0xFE,0xBE,0xDC,0xC0,0x00, 0x01,0x01,0x01,0x01,0x01,0x03,0x01,0x00 },
    { 0x04,0x26,0x36,0x3E,0xFE,0xF4,0xE0,0x00, 0x01,0x03,0x03,0x03,0x03,0x01,0x00,0x00 },
    { 0xE0,0xF0,0xD8,0xFC,0xFE,0xFE,0xC0,0x00, 0x00,0x00,0x00,0x03,0x03,0x03,0x00,0x00 },
    { 0x38,0x3E,0x36,0x76,0xF6,0xE6,0xE6,0x00, 0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x00 },
    { 0x78,0xFE,0xFF,0x9F,0xF8,0xF8,0x70,0x00, 0x00,0x00,0x01,0x01,0x01,0x00,0x00,0x00 },
    { 0x0E,0x0E,0x06,0xC6,0xF6,0x7E,0x06,0x00, 0x00,0x00,0x07,0x07,0x03,0x00,0x00,0x00 },
    { 0xEE,0xFF,0x3F,0x7D,0xF9,0xFF,0xE6,0x00, 0x00,0x01,0x01,0x01,0x01,0x01,0x00,0x00 },
    { 0x3C,0x7E,0x7E,0xE6,0xFE,0xFC,0x7C,0x00, 0x00,0x02,0x07,0x07,0x03,0x01,0x00,0x00 },
};

PROGMEM static const uint8_t hopImgStart[] = { // 50x12 "Ready?"
    0x03,0xFF,0xFF,0xFF,0x33,0xF3,0xFF,0xFF,0x8E,0x00,0x00,0xE0,0xF0,0xF8,0x48,0x78,
    0x70,0x00,0x90,0xD8,0x48,0xF8,0xF8,0xF0,0x00,0x00,0xF0,0xF8,0xF8,0x1A,0xFE,0xFE,
    0xFE,0x00,0x00,0x18,0x38,0xF8,0xF8,0xD8,0xC0,0x78,0x18,0x00,0x0E,0x8F,0xB3,0xBF,
    0x1F,0x0E,0x03,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x03,0x00,0x00,0x03,0x03,
    0x03,0x03,0x01,0x00,0x01,0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x00,0x03,0x03,0x03,
    0x03,0x03,0x03,0x02,0x00,0x06,0x0E,0x0C,0x0F,0x07,0x01,0x00,0x00,0x00,0x00,0x03,
    0x03,0x03,0x00,0x00
};

PROGMEM static const uint8_t hopImgClear[] = { // 68x10 "Excellent!"
    0x03,0xFF,0xFF,0xFF,0x33,0x7B,0x7B,0x87,0xC0,0x00,0x18,0xB8,0x78,0xF8,0xE0,0xB8,
    0x18,0x00,0xE0,0xF0,0xF8,0x18,0x38,0xB0,0x00,0xE0,0xF0,0xF8,0x48,0x78,0x70,0x00,
    0x04,0xFE,0xFE,0xFE,0x00,0x00,0x04,0xFE,0xFE,0xFE,0x00,0xE0,0xF0,0xF8,0x48,0x78,
    0x70,0x00,0x10,0xF0,0xF8,0xF8,0x10,0xF8,0xF8,0x00,0x18,0xFC,0xFC,0xFE,0x18,0x18,
    0x00,0x8F,0xBF,0x9F,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x03,0x03,
    0x00,0x03,0x03,0x03,0x03,0x00,0x00,0x01,0x03,0x03,0x03,0x01,0x00,0x00,0x03,0x03,
    0x03,0x03,0x01,0x00,0x03,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x03,0x03,0x00,
    0x03,0x03,0x03,0x03,0x01,0x00,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x00,0x01,
    0x03,0x03,0x03,0x01,0x00,0x03,0x03,0x03
};

PROGMEM static const uint8_t hopImgOver[] = { // 76x10 "Game Over"
    0x78,0xFE,0xFE,0x87,0x03,0x63,0xE7,0xEF,0xEE,0x60,0x00,0x90,0xD8,0x48,0xF8,0xF8,
    0xF0,0x00,0x00,0x10,0xF8,0xF8,0xF8,0x10,0xF8,0xF8,0xF8,0x10,0xF8,0xF8,0xF8,0x00,
    0xE0,0xF0,0xF8,0x48,0x78,0x70,0x00,0x00,0x00,0x00,0x00,0x78,0xFE,0xFE,0xC3,0x83,
    0x07,0x0F,0xFE,0xFE,0x78,0x00,0x18,0x38,0xF8,0xF8,0xD8,0xC0,0x38,0x18,0x00,0xE0,
    0xF0,0xF8,0x48,0x78,0x70,0x00,0x10,0xF8,0xF8,0xF8,0x18,0x18,0x00,0x01,0x01,0x03,
    0x03,0x03,0x03,0x01,0x00,0x00,0x00,0x01,0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x03,
    0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,
    0x03,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x03,0x03,0x03,0x03,0x01,0x01,
    0x00,0x00,0x00,0x00,0x00,0x03,0x03,0x00,0x00,0x00,0x00,0x00,0x03,0x03,0x03,0x03,
    0x01,0x00,0x03,0x03,0x03,0x03,0x03,0x00
};

// ============================================================
//  PROGMEM SPRITE DATA  (from title.cpp)
// ============================================================

PROGMEM static const uint8_t hopImgMan[][128] = { // 32x32 x4 title screen character
    {
        0x00,0x00,0x00,0x00,0x00,0xF0,0xFC,0xFE,0x1E,0x3F,0xFF,0x8F,0x1F,0xFF,0xFE,0xFE,
        0xFC,0xF0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0xC0,0xE0,0xE0,0xF3,0xF7,0xF7,0xFE,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
        0xFF,0xFC,0x7C,0x3E,0x1E,0x1E,0x1E,0x3E,0x3C,0x38,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x03,0x07,0x07,0x03,0x01,0x00,0xE0,0xF1,0xFF,0xFF,0xFF,0x3F,0x1F,0xFF,
        0xFF,0xFF,0xFE,0xF8,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x03,0x07,0x0F,0x1F,0x1F,0x1C,0x00,
        0x07,0x1F,0x7F,0xFF,0xFF,0xFC,0x70,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    },{
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x80,0x80,0x80,0xA0,0x60,0x60,0xC0,0x80,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x80,0x80,0xC0,0xC0,0xE0,0xF0,0xF8,0xF8,0xF8,0x70,0x00,
        0x78,0xFE,0xFF,0xE5,0xE5,0xE5,0xFF,0xFF,0xFF,0xFF,0xFE,0xF9,0xFF,0xFF,0xFE,0xFE,
        0xFE,0xFE,0xFE,0xFF,0xFF,0xFF,0xFF,0xEF,0xC7,0xC3,0x83,0x81,0x80,0x80,0x00,0x00,
        0x00,0x01,0x03,0x03,0x07,0x37,0x7B,0x7D,0x3D,0x3E,0x0E,0x0F,0x07,0x03,0x01,0x01,
        0x01,0x00,0x00,0x00,0x01,0x01,0x03,0x03,0x07,0x07,0x0F,0x0F,0x1F,0x1F,0x1F,0x0F,
    },{
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF0,0xFC,0xFC,0xFC,
        0xFC,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x1C,0x3E,0x3F,0x1F,0x1F,0x3F,0x7E,0xFC,0xF8,0xF0,0xFF,0xFF,0xFF,0xFF,
        0xF8,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x83,0x8F,0xDF,0xFF,0xFF,0xFF,0xFF,
        0xFF,0xFF,0xFF,0x7E,0xFF,0x97,0x37,0x6F,0xEE,0xDC,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x1C,0x3E,0x3F,0x1F,0x0F,0x03,0x01,0x01,0x01,0x0F,
        0x3F,0x7F,0x7F,0xFE,0xFC,0xF9,0xFF,0x7E,0x7F,0x3F,0x0F,0x00,0x00,0x00,0x00,0x00,
    },{
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x80,
        0x80,0x80,0x00,0x00,0x00,0x80,0xC0,0xC0,0xE0,0xE0,0xE0,0xE0,0xC0,0xC0,0x80,0x00,
        0x00,0x00,0x00,0x00,0x00,0x80,0x80,0x80,0xC0,0xC0,0xC0,0xBC,0x7F,0x7F,0x8F,0xF7,
        0xF7,0xFF,0xFF,0xFF,0xFE,0xFF,0xE7,0xA7,0xA7,0xBF,0xFF,0xFF,0xFF,0xFF,0x7F,0x1E,
        0x00,0x00,0x7C,0xFE,0xFF,0x7F,0x0F,0x0F,0x07,0x07,0x07,0x07,0x8F,0xFF,0xFF,0xFF,
        0xE7,0xDB,0x3B,0x7B,0x77,0x7F,0x3F,0x3F,0x0F,0x01,0x01,0x01,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x0F,0x0F,0x0F,0x0F,0x07,0x07,
        0x03,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    }
};

PROGMEM static const uint8_t hopImgLetterH[] = { // 16x16
    0x03,0xFF,0xFF,0xFF,0xFF,0xFF,0xC3,0xC0,0xC0,0xC3,0xFF,0xFF,0xFF,0xFF,0xFF,0x03,
    0xC0,0xFF,0xFF,0xFF,0xFF,0xFF,0xC1,0x01,0x01,0xC1,0xFF,0xFF,0xFF,0xFF,0xFF,0xC0,
};
PROGMEM static const uint8_t hopImgLetterO[] = { // 13x11
    0xF0,0xFC,0xFE,0xFE,0xFF,0x83,0x03,0x0F,0xFF,0xFF,0xFE,0xFC,0xF8,
    0x00,0x01,0x03,0x07,0x07,0x07,0x06,0x06,0x07,0x03,0x03,0x01,0x00,
};
PROGMEM static const uint8_t hopImgLetterP[] = { // 14x15
    0x0C,0xFE,0xFE,0xFF,0xFF,0xFF,0x02,0x03,0x07,0xFF,0xFF,0xFF,0xFE,0xF8,
    0x30,0x3F,0x7F,0x7F,0x7F,0x7F,0x62,0x06,0x07,0x07,0x07,0x03,0x01,0x00,
};
PROGMEM static const uint8_t hopImgLetterE[] = { // 11x11
    0xF8,0xFC,0xFE,0xFF,0xFF,0x33,0x33,0x3F,0x3E,0x3E,0x38,
    0x00,0x01,0x03,0x07,0x07,0x07,0x06,0x06,0x06,0x03,0x03,
};
PROGMEM static const uint8_t hopImgLetterR[] = { // 11x11
    0x06,0xFE,0xFE,0xFF,0xFF,0xFF,0x0C,0x1F,0x1F,0x1F,0x0E,
    0x06,0x07,0x07,0x07,0x07,0x07,0x06,0x06,0x00,0x00,0x00,
};

// ============================================================
//  PROGMEM SPRITE DATA  (from logo.cpp)
// ============================================================

PROGMEM static const uint8_t hopImgOBN[][96] = { // 24x32 x3 letters O B N
    {   // O
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x80,0x80,0x80,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0xE0,0xF0,0x58,0xAC,0x56,0xAB,0x55,
        0xAB,0x55,0x00,0xFF,0x01,0x01,0x01,0x02,0x02,0x04,0x08,0x10,0x60,0x80,0x00,0x00,
        0x3F,0xFF,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xA8,0x5F,0xAC,0x5C,0xAC,0x5C,
        0xAC,0x5C,0xAC,0x5C,0x0C,0xCF,0x3C,0x00,0x00,0x00,0x01,0x03,0x06,0x0D,0x1A,0x15,
        0x2A,0x25,0x2A,0x25,0x2A,0x25,0x22,0x15,0x12,0x09,0x04,0x02,0x01,0x00,0x00,0x00,
    },{  // B
        0xFF,0xFF,0x57,0xAB,0x57,0xAB,0x57,0xAB,0x57,0xAB,0x03,0xFF,0x80,0x80,0x80,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0x55,0xAA,0x55,0xAA,0x55,0xAA,
        0x55,0xAA,0x00,0xFF,0x00,0x00,0x00,0x01,0x01,0x02,0x04,0x08,0x30,0xC0,0x00,0x00,
        0x1F,0x7F,0xD5,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x54,0xAF,0x56,0xAE,0x56,0xAE,
        0x56,0xAE,0x56,0x2E,0x86,0x67,0x1E,0x00,0x00,0x00,0x00,0x01,0x03,0x06,0x0D,0x0A,
        0x15,0x12,0x15,0x12,0x15,0x12,0x11,0x0A,0x09,0x04,0x02,0x01,0x00,0x00,0x00,0x00,
    },{  // N
        0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x80,0xC0,0xC0,0xC0,0xC0,0x80,0x80,0x80,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xC0,0xF0,0x78,0xAC,0x56,0xAB,0x55,0xAA,
        0x55,0xAA,0x00,0xFF,0x00,0x00,0x00,0x01,0x01,0x02,0x04,0x08,0x30,0xC0,0x00,0x00,
        0xFF,0xFF,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x00,0xFF,0xFE,0xAE,0x56,0xAE,
        0x56,0xAE,0x56,0xAE,0x56,0x07,0xFE,0x00,0x1F,0x17,0x15,0x12,0x15,0x12,0x15,0x12,
        0x15,0x12,0x10,0x1F,0x17,0x12,0x15,0x12,0x15,0x12,0x15,0x12,0x15,0x10,0x1F,0x00,
    }
};


// ============================================================
//  STATE VARIABLES
// ============================================================

// --- game state ---
uint8_t  hopState;
static bool     hopToDraw;
static uint32_t hopGameFrames;
static uint32_t hopGameStartMs; // real-time tracking for play duration
static int      hopCounter;
static int8_t   hopIgnoreCnt;
static uint     hopScore;
static uint     hopLevel;
static bool     hopIsHiscore;
static int16_t  hopPlayerX, hopPlayerY;
static int8_t   hopPlayerJump, hopPlayerTorque;
static uint8_t  hopPlayerRotate;
static HOP_FLOOR hopFloorAry[HOP_FLOORS_MANAGE];
static uint8_t  hopFloorIdxFirst, hopFloorIdxLast;
static uint8_t  hopFlrTypes[4], hopFlrTypesNum;
static HOP_FLOOR *hopPFloorBlur;
static HOP_CHIP hopChipAry[HOP_CHIPS];
static uint16_t hopChipBaseZ;
static bool     hopIsBlink;

// --- title state ---
static uint8_t  hopTState;
static bool     hopTDraw;
static bool     hopSound;
static int8_t   hopMenuPos;
static int8_t   hopManX, hopManVy, hopManType;
static int8_t   hopLetterY[6], hopLetterVy[6];
static uint16_t hopLastScore;
static uint16_t hopHiScore[10];
static uint16_t hopPlayCount;
static uint32_t hopPlayFrames;
static bool     hopRecordLoaded;

// --- logo state ---
static uint8_t  hopLogoCounter;
static bool     hopSignalOn;
static uint8_t  hopTitleInputLock; // кадри блокування кнопок після інтро

// --- module state ---
enum { HOP_MOD_LOGO=0, HOP_MOD_TITLE, HOP_MOD_GAME };
uint8_t  hopModule;
bool            hopInitialized;
static uint32_t hopLastFrame;

// ============================================================
//  SOUND (ESP32 buzzer, replaces ArduboyPlaytune)
// ============================================================

static void hopBuzTone(uint16_t freq, uint32_t ms) {
    if (buzVol == 0 || !hopSound) return; // глобальне вимкнення звуку
    uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
    ledcSetup(BUZZER_CH, freq, 8);
    ledcAttachPin(BUZZER_PIN, BUZZER_CH);
    ledcWrite(BUZZER_CH, duty);
    delay(ms);
    ledcWrite(BUZZER_CH, 0);
}

static void hopSoundStart(void) {
    // MIDI notes 72,74,76,77,79 → C5 D5 E5 F5 G5
    static const uint16_t f[] = {523,587,659,698,784};
    for (int i = 0; i < 5; i++) { hopBuzTone(f[i], 60); delay(10); }
}

static void hopSoundJump(void) {
    if (buzVol == 0) return;
    uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
    for (int f = 150; f <= 900; f += 100) {
        ledcSetup(BUZZER_CH, f, 8);
        ledcAttachPin(BUZZER_PIN, BUZZER_CH);
        ledcWrite(BUZZER_CH, duty);
        delay(7);
    }
    ledcWrite(BUZZER_CH, 0);
}

static void hopSoundClear(void) {
    // Three celebratory notes: A5 B5 C6
    static const uint16_t f[] = {880, 988, 1047};
    for (int i = 0; i < 3; i++) { hopBuzTone(f[i], 80); delay(30); }
}

static void hopSoundOver(void) {
    // Короткий звук без blocking delay
    if (buzVol == 0) return;
    hopBuzTone(330, 80);
    hopBuzTone(262, 120);
}

static void hopSoundClick(void) {
    hopBuzTone(1200, 12);
}

static void hopSoundClick2(void) {
    hopBuzTone(1480, 18);
}

// ============================================================
//  EEPROM  (replaces AVR EEPROM, uses Arduino EEPROM + commit)
// ============================================================

static void hopSaveRecord(void) {
    int addr = HOP_EEPROM_ADDR;
    // signature
    EEPROM.write(addr++, (HOP_EEPROM_SIG      ) & 0xFF);
    EEPROM.write(addr++, (HOP_EEPROM_SIG >>  8) & 0xFF);
    EEPROM.write(addr++, (HOP_EEPROM_SIG >> 16) & 0xFF);
    EEPROM.write(addr++, (HOP_EEPROM_SIG >> 24) & 0xFF);
    // top 10 scores
    for (int i = 0; i < 10; i++) {
        EEPROM.write(addr++, hopHiScore[i] & 0xFF);
        EEPROM.write(addr++, (hopHiScore[i] >> 8) & 0xFF);
    }
    // play count
    EEPROM.write(addr++, hopPlayCount & 0xFF);
    EEPROM.write(addr++, (hopPlayCount >> 8) & 0xFF);
    // play frames
    EEPROM.write(addr++, (hopPlayFrames      ) & 0xFF);
    EEPROM.write(addr++, (hopPlayFrames >>  8) & 0xFF);
    EEPROM.write(addr++, (hopPlayFrames >> 16) & 0xFF);
    EEPROM.write(addr++, (hopPlayFrames >> 24) & 0xFF);
    EEPROM.commit();
}

static void hopLoadRecord(void) {
    int addr = HOP_EEPROM_ADDR;
    uint32_t sig =  (uint32_t)EEPROM.read(addr)
                 | ((uint32_t)EEPROM.read(addr+1) << 8)
                 | ((uint32_t)EEPROM.read(addr+2) << 16)
                 | ((uint32_t)EEPROM.read(addr+3) << 24);
    addr += 4;
    if (sig == HOP_EEPROM_SIG) {
        for (int i = 0; i < 10; i++) {
            hopHiScore[i] = EEPROM.read(addr) | (EEPROM.read(addr+1) << 8);
            addr += 2;
        }
        hopPlayCount  = EEPROM.read(addr) | (EEPROM.read(addr+1) << 8); addr += 2;
        hopPlayFrames = (uint32_t)EEPROM.read(addr)
                      | ((uint32_t)EEPROM.read(addr+1) << 8)
                      | ((uint32_t)EEPROM.read(addr+2) << 16)
                      | ((uint32_t)EEPROM.read(addr+3) << 24);
    } else {
        memset(hopHiScore, 0, sizeof(hopHiScore));
        hopPlayCount  = 0;
        hopPlayFrames = 0;
    }
    hopRecordLoaded = true;
}

// setLastScore — called when game over, returns rank (0=best)
static uint8_t hopSetLastScore(uint score, uint32_t frames) {
    hopLastScore = score;
    int r = 10;
    uint16_t h;
    while (r > 0 && (h = hopHiScore[r-1]) < score) {
        if (--r < 9) hopHiScore[r+1] = h;
    }
    if (r < 10) hopHiScore[r] = score;
    hopPlayCount++;
    hopPlayFrames += frames;
    hopSaveRecord();
    return r;
}

// ============================================================
//  DRAWING HELPERS  (replaces Arduboy draw calls with U8g2)
// ============================================================

// Draw column-major 8-pixel-tall bitmap (Arduboy OLED native format)
// w columns, each byte = 8 vertical pixels LSB-top
static void hopBlit(int16_t x, int16_t y, const uint8_t *bmp, uint8_t w, uint8_t h) {
    uint8_t pages = (h + 7) / 8;
    for (uint8_t col = 0; col < w; col++) {
        for (uint8_t page = 0; page < pages; page++) {
            uint8_t b = pgm_read_byte(bmp + page * w + col);
            for (uint8_t bit = 0; bit < 8; bit++) {
                int16_t py = y + page * 8 + bit;
                if (py < 0 || py >= 64) continue;
                int16_t px = x + col;
                if (px < 0 || px >= 128) continue;
                if (b & (1 << bit)) u8g2.drawPixel(px, py);
            }
        }
    }
}

// Draw player sprite: 8x8, column bytes, single page
static void hopBlitPlayer(int16_t x, int16_t y, const uint8_t *bmp) {
    for (uint8_t col = 0; col < 8; col++) {
        uint8_t b = pgm_read_byte(bmp + col);
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (b & (1 << bit)) {
                int16_t px = x + col, py = y + bit;
                if (px >= 0 && px < 128 && py >= 0 && py < 64)
                    u8g2.drawPixel(px, py);
            }
        }
    }
}

// Draw digit figure (8x12 bitmap, 2 pages of 8 cols)
static int hopDrawFigure(int16_t x, int16_t y, int value, uint8_t align) {
    int k = (value > 9) ? hopDrawFigure(x - align * 4, y, value / 10, align) : 0;
    hopBlit(x + k, y, hopImgFigures[value % 10], 8, 12);
    return k + 8 - align * 4;
}

// Patterned filled rectangle (4-byte repeating pattern)
static void hopFillRect(int16_t x, int16_t y, uint8_t w, int8_t h, const uint8_t *ptn) {
    for (int8_t row = 0; row < h; row++) {
        int16_t py = y + row;
        if (py < 0 || py >= 64) continue;
        uint8_t rowPtn = pgm_read_byte(ptn + (row & 3));
        for (uint8_t col = 0; col < w; col++) {
            int16_t px = x + col;
            if (px < 0 || px >= 128) continue;
            if (rowPtn & (1 << (col & 7))) u8g2.drawPixel(px, py);
        }
    }
}

// ============================================================
//  LOGO MODULE  (logo.cpp)
// ============================================================

static void hopInitLogo(void) {
    hopLogoCounter = 45; // ~0.75 сек (було 1.5)
}

static bool hopUpdateLogo(void) {
    if (btn(BTN_A) || btn(BTN_B)) { hopLogoCounter = 1; }
    hopLogoCounter--;
    if (hopLogoCounter > 15)
        hopSignalOn = (HOP_SIGNAL_PTN >> (hopLogoCounter - 15) / 3) & 1;
    return (hopLogoCounter == 0);
}

static void hopDrawLogo(void) {
    u8g2.clearBuffer();
    int shake = (120 - hopLogoCounter) / 40;
    for (int i = 0; i < 3; i++) {
        int iy = 12 + (i == shake ? (int)hopSignalOn : 0);
        hopBlit(28 + i * 24, iy, hopImgOBN[i], 24, 32);
    }
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(16, 62, "OBN-Y02 VER 0.22");
    u8g2.sendBuffer();
}

// ============================================================
//  TITLE MODULE  (title.cpp)
// ============================================================

static void hopTitleInitObjects(void) {
    hopManVy = 32;
    for (int i = 0; i < 6; i++) { hopLetterY[i] = -72; hopLetterVy[i] = 0; }
}

static void hopTitleMoveObjects(void) {
    if (hopManVy < 32) {
        hopManVy++;
    } else {
        hopManX   = random(25);
        hopManVy  = -random(32, 97);
        hopManType = random(4);
    }
    for (int i = 0; i < 6; i++) {
        int8_t y = hopLetterY[i], vy = hopLetterVy[i];
        y += ++vy;
        if (y >= 64) { y = 64; vy = -(int8_t)sqrt((float)random(64,196)); }
        hopLetterY[i] = y; hopLetterVy[i] = vy;
    }
}

static bool hopTitleHandleButtons(void) {
    static bool lastUp=false,lastDown=false,lastAB=false;
    bool up  = btn(BTN_UP),   dn = btn(BTN_DOWN);
    bool ab  = btn(BTN_A);  // тільки A підтверджує вибір; B — вихід (обробляється в run())

    if (up && !lastUp) {
        if (hopMenuPos-- == HOP_MENU_START) hopMenuPos = HOP_MENU_CREDIT;
        hopSoundClick();
    }
    if (dn && !lastDown) {
        if (hopMenuPos++ == HOP_MENU_CREDIT) hopMenuPos = HOP_MENU_START;
        hopSoundClick();
    }
    lastUp = up; lastDown = dn;

    bool ret = false;
    if (ab && !lastAB) {
        switch (hopMenuPos) {
            case HOP_MENU_START:  ret = true; break;
            case HOP_MENU_RECORD: hopTState = HOP_TRECORD; hopSoundClick2(); break;
            case HOP_MENU_CREDIT: hopTState = HOP_TCREDIT; hopSoundClick2(); break;
        }
    }
    lastAB = ab;
    return ret;
}

static void hopDrawTitleLetters(void) {
    // Draw "Hopper" letters bouncing
    struct { const uint8_t *img; uint8_t w; uint8_t h; } letters[] = {
        {hopImgLetterH,16,16},{hopImgLetterO,13,11},{hopImgLetterP,14,15},
        {hopImgLetterP,14,15},{hopImgLetterE,11,11},{hopImgLetterR,11,11},
    };
    for (int i = 0, x = 22; i < 6; i++) {
        int16_t ly = hopLetterY[i] / 4 + (i > 0 ? 5 : 0);
        hopBlit(x, ly, letters[i].img, letters[i].w, letters[i].h);
        x += letters[i].w + 1;
    }
}

static void hopDrawTitleMenu(void) {
    u8g2.setFont(u8g2_font_5x7_tr);
    // last score
    if (hopLastScore > 0) {
        u8g2.drawStr(0, 7, "SCORE");
        u8g2.setCursor(0, 14); u8g2.print(hopLastScore);
    }
    // bouncing man
    int16_t my = 32 + hopManVy * hopManVy / 32;
    if (my < 64) hopBlit(hopManX, my, hopImgMan[hopManType], 32, 32);
    // letters
    hopDrawTitleLetters();
    // menu items
    static const char *items[] = {"START GAME","RECORD","CREDIT"};
    for (int i = 0; i < 3; i++) {
        int16_t mx = 68 - (i == hopMenuPos ? 4 : 0);
        u8g2.drawStr(mx, i * 7 + 40, items[i]);
    }
    // cursor
    u8g2.drawBox(57, hopMenuPos * 7 + 34, 5, 5);
}

static void hopDrawTitleRecord(void) {
    char buf[20];
    // ── Header bar ──────────────────────────────────────────────
    u8g2.drawBox(0, 0, 128, 11);
    u8g2.setDrawColor(0);
    u8g2.setFont(u8g2_font_6x10_tf);
    int hw = u8g2.getStrWidth("BEST SCORES");
    u8g2.drawStr((128 - hw) / 2, 9, "BEST SCORES");
    u8g2.setDrawColor(1);

    // ── Top 5 records ───────────────────────────────────────────
    // Row height = 10, starts at y=12, 5 rows → ends at y=62
    for (int i = 0; i < 5; i++) {
        int y = 21 + i * 10;

        // Highlight #1 row
        if (i == 0 && hopHiScore[0] > 0) {
            u8g2.drawRFrame(0, y - 9, 128, 11, 2);
        }

        // Rank badge
        u8g2.setFont(u8g2_font_5x7_tr);
        if      (i == 0) u8g2.drawStr(2, y, "#1");
        else if (i == 1) u8g2.drawStr(2, y, "#2");
        else if (i == 2) u8g2.drawStr(2, y, "#3");
        else { sprintf(buf, "#%d", i+1); u8g2.drawStr(2, y, buf); }

        // Score value — big font for top3
        if (hopHiScore[i] == 0) {
            u8g2.setFont(u8g2_font_5x7_tr);
            u8g2.drawStr(22, y, "- - -");
        } else {
            if (i < 3) u8g2.setFont(u8g2_font_6x10_tf);
            else       u8g2.setFont(u8g2_font_5x7_tr);
            sprintf(buf, "%d", hopHiScore[i]);
            u8g2.drawStr(22, y, buf);
        }

        // Medal icons (right side)
        if      (i == 0 && hopHiScore[0] > 0) { u8g2.setFont(u8g2_font_5x7_tr); u8g2.drawStr(96, y, "*BEST*"); }
        else if (i == 1 && hopHiScore[1] > 0) { u8g2.setFont(u8g2_font_5x7_tr); u8g2.drawStr(101, y, "2nd"); }
        else if (i == 2 && hopHiScore[2] > 0) { u8g2.setFont(u8g2_font_5x7_tr); u8g2.drawStr(101, y, "3rd"); }
    }

    // ── Footer bar ──────────────────────────────────────────────
    u8g2.drawBox(0, 54, 128, 10);
    u8g2.setDrawColor(0);
    u8g2.setFont(u8g2_font_4x6_tf);
    sprintf(buf, "games: %u", hopPlayCount);
    int fw2 = u8g2.getStrWidth(buf);
    u8g2.drawStr((128 - fw2) / 2, 62, buf);
    u8g2.setDrawColor(1);
}

static void hopDrawTitleCredit(void) {
    u8g2.setFont(u8g2_font_5x7_tr);
    static const char *lines[] = {
        "- HOPPER -", "", "NOVEMBER 2017",
        "PROGRAMMED BY OBONO", "", "THIS PROGRAM IS",
        "RELEASED UNDER", "THE MIT LICENSE."
    };
    for (int i = 0; i < 8; i++) {
        int16_t lx = 64 - strlen(lines[i]) * 3;
        u8g2.drawStr(lx, i * 7 + 8, lines[i]);
    }
}

static void hopInitTitle(void) {
    hopTState  = HOP_TMENU;
    hopMenuPos = HOP_MENU_START;
    hopTDraw   = true;
    hopTitleInitObjects();
    hopSound   = (buzVol > 0); // sync with global sound setting
    hopTitleInputLock = 20; // ~0.3с блокування після інтро/game over (було 45)
    if (!hopRecordLoaded) hopLoadRecord();
}

static bool hopUpdateTitle(void) {
    bool ret = false;
    if (hopTitleInputLock > 0) {
        hopTitleInputLock--;
        hopTitleMoveObjects();
        hopTDraw = true;
        randomSeed(esp_random());
        return false;
    }
    if (hopTState == HOP_TMENU) {
        hopTitleMoveObjects();
        ret = hopTitleHandleButtons();
        hopTDraw = true;
    } else {
        static bool lastA   = false;
        static bool lastB   = false;
        static uint32_t aHoldMs = 0;
        static bool aResetDone = false;
        bool aBtn = btn(BTN_A);
        bool bBtn = btn(BTN_B);
        // A: track hold start
        if (aBtn && !lastA) { aHoldMs = millis(); aResetDone = false; }
        // A held 1s → reset records (once per press)
        if (aBtn && !aResetDone && (millis() - aHoldMs > 900)) {
            memset(hopHiScore, 0, sizeof(hopHiScore));
            hopPlayCount  = 0;
            hopPlayFrames = 0;
            hopSaveRecord();
            hopTDraw = true;
            aResetDone = true;
        }
        // B → exit back to menu
        if (bBtn && !lastB) {
            hopTState = HOP_TMENU;
            hopSoundClick2();
            hopTDraw = true;
            while(digitalRead(BTN_B)==LOW) delay(10);
        }
        lastA = aBtn;
        lastB = bBtn;
    }
    randomSeed(esp_random());
    return ret;
}

static void hopDrawTitle(void) {
    if (!hopTDraw) return;
    u8g2.clearBuffer();
    switch (hopTState) {
        case HOP_TMENU:   hopDrawTitleMenu();   break;
        case HOP_TRECORD: hopDrawTitleRecord(); break;
        case HOP_TCREDIT: hopDrawTitleCredit(); break;
    }
    u8g2.sendBuffer();
    hopTDraw = false;
}

// ============================================================
//  GAME MODULE  (game.cpp)
// ============================================================

static void hopAddFloor(uint8_t type, uint8_t pos, int16_t x, int16_t y, int16_t z) {
    HOP_FLOOR *pf = &hopFloorAry[hopFloorIdxLast];
    pf->type = type; pf->pos = pos;
    pf->x = x; pf->y = y; pf->z = z;
    float vd = random(256) * HOP_PI / 128.0f;
    int   vr = (type == HOP_FLRTYPE_MOVE) ? 420 + hopLevel * 28 : 0;
    pf->vx = (int16_t)(cosf(vd) * vr);
    pf->vy = (int16_t)(sinf(vd) * vr);
    uint8_t sz = (type == HOP_FLRTYPE_SMALL)
                 ? (uint8_t)max(0, 32 - (int)hopLevel)
                 : (uint8_t)max(0, 58 - (int)hopLevel * 3);
    pf->size = pf->sizeBack = max(sz, (uint8_t)14);
}

static void hopInitChips(void) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        hopChipAry[i].x = rand() * 2;
        hopChipAry[i].y = rand() * 2;
    }
    hopChipBaseZ = 0;
}

static void hopInitLevel(bool isStart) {
    if (isStart) {
        hopState = HOP_STATE_START;
        hopGameFrames = 0; hopGameStartMs = millis(); hopScore = 0; hopLevel = 0;
        if (hopSound) hopSoundStart();
    } else {
        hopLevel++;
    }
    hopFlrTypesNum = 0;
    if (hopLevel < 6)         hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_NORMAL;
    if (hopLevel == 1)        hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_NORMAL;
    if (hopLevel & 1)         hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_MOVE;
    if (hopLevel & 2)         hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_VANISH;
    if ((hopLevel & 4) || hopLevel == 8) hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_SMALL;
    if (hopFlrTypesNum == 0)  hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_MOVE;
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) hopFloorAry[i].type = HOP_FLRTYPE_NONE;
    hopFloorIdxFirst = hopFloorIdxLast = 0;
    hopAddFloor(HOP_FLRTYPE_NORMAL, 0, hopPlayerX, hopPlayerY, HOP_FLOOR_Z_MAX);
}

static void hopInitGame(void) {
    hopPlayerX = hopPlayerY = 0;
    hopPlayerJump = hopPlayerTorque = 0;
    hopPlayerRotate = 196;
    hopPFloorBlur = NULL;
    hopIsBlink = false;
    if (!hopRecordLoaded) hopLoadRecord();
    hopIsHiscore = false;
    hopSound = (buzVol > 0); // sync with global sound setting
    hopInitLevel(true);
    hopInitChips();
}

static void hopSpringPlayer(HOP_FLOOR *pf, int diff) {
    hopScore = max(hopScore, (uint)(hopLevel * HOP_FLOORS_LEVEL + pf->pos));
    // Автозбереження кожні 15 очок
    if (hopScore > 0 && hopScore % 15 == 0) {
        if (hopScore > hopHiScore[0]) {
            hopSetLastScore(hopScore, millis() - hopGameStartMs);
            hopSaveRecord();
        }
    }
    hopPlayerTorque = (random(2)*2-1) * hopMid(1, diff/512-2, 8);
    hopPFloorBlur = pf;
    if (pf->type == HOP_FLRTYPE_GOAL) {
        hopPlayerJump = 96;
        hopState = HOP_STATE_CLEAR;
        ledFlash(0, 255, 120, 700);      // level clear — bright green
        if (hopSound) hopSoundClear();
    } else {
        hopPlayerJump = 64;
        if (pf->type == HOP_FLRTYPE_VANISH) {
            pf->size--;
            ledFlash(255, 80,  0, 200);  // vanish — orange
        } else if (pf->type == HOP_FLRTYPE_SMALL) {
            ledFlash(0, 160, 255, 150);  // small — electric blue
        } else if (pf->type == HOP_FLRTYPE_MOVE) {
            ledFlash(160, 0, 255, 130);  // moving — violet
        } else {
            ledFlash(180, 180, 255, 80); // normal — cool white
        }
        if (hopState == HOP_STATE_START || hopState == HOP_STATE_CLEAR)
            hopState = HOP_STATE_GAME;
        if (hopSound) hopSoundJump();
    }
}

static void hopMoveFloors(int sx, int sy, int sz) {
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) {
        HOP_FLOOR *pf = &hopFloorAry[i];
        if (pf->type == HOP_FLRTYPE_NONE) continue;
        pf->x += sx + pf->vx;
        pf->y += sy + pf->vy;
        pf->z += sz;
        if (pf->type == HOP_FLRTYPE_VANISH) {
            if (pf->z < 0) pf->size = pf->sizeBack;
            else if (pf->size != pf->sizeBack && pf->size > 0) pf->size--;
        }
        if (sz <= 0 && pf->z >= 0 && pf->z + sz - 1 < 0) {
            int diff = max(abs(pf->x - hopPlayerX), abs(pf->y - hopPlayerY));
            if (diff < pf->size * 128) hopSpringPlayer(pf, diff);
        }
    }
    HOP_FLOOR *pFirst = &hopFloorAry[hopFloorIdxFirst];
    if (pFirst->z > HOP_FLOOR_Z_MAX) {
        pFirst->type = HOP_FLRTYPE_NONE;
        hopFloorIdxFirst = hopNextFloorIdx(hopFloorIdxFirst);
    }
    HOP_FLOOR *pLast = &hopFloorAry[hopFloorIdxLast];
    if (hopState == HOP_STATE_GAME && pLast->z >= 0 && pLast->type != HOP_FLRTYPE_GOAL) {
        uint8_t pos  = pLast->pos + 1;
        uint8_t type = (pos == HOP_FLOORS_LEVEL) ? HOP_FLRTYPE_GOAL
                                                  : hopFlrTypes[random(hopFlrTypesNum)];
        hopFloorIdxLast = hopNextFloorIdx(hopFloorIdxLast);
        hopAddFloor(type, pos, rand()*2, rand()*2, pLast->z - (460 + hopLevel*30));
    }
}

static void hopMoveChips(int sx, int sy, int sz) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        hopChipAry[i].x += sx;
        hopChipAry[i].y += sy;
    }
    hopChipBaseZ = (hopChipBaseZ + sz) % HOP_CHIP_ZRANGE;
}

static void hopMovePlayer(void) {
    int vx = (int)btn(BTN_RIGHT) - (int)btn(BTN_LEFT);
    int vy = (int)btn(BTN_DOWN)  - (int)btn(BTN_UP);
    int vr = (vx != 0 && vy != 0) ? 820 : 1000;
    hopPlayerX += vx * vr;
    hopPlayerY += vy * vr;
    if (vx || vy) {
        uint8_t tgt = (uint8_t)(atan2f((float)vy,(float)vx) * 128.0f / HOP_PI);
        int8_t  d   = (int8_t)(tgt - hopPlayerRotate);
        if (abs(hopPlayerTorque) >= 2) {
            if (abs(d) < 3) hopPlayerTorque -= hopSign(hopPlayerTorque);
        } else {
            hopPlayerTorque = hopMid(-2, d, 2);
        }
    }
}

static bool hopUpdateGame(void) {
    if (hopState == HOP_STATE_PAUSE) {
        static bool pauseLastA = true;
        bool aNow = (digitalRead(BTN_A) == LOW);
        bool bNow = (digitalRead(BTN_B) == LOW);
        // A+B = exit to games menu
        if (aNow && bNow) {
            hopState = HOP_STATE_GAME;
            hopModule = HOP_MOD_TITLE;
            hopInitTitle();
            while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
            exitLockUntil = millis() + 400;
            pauseLastA = true;
            hopToDraw = true;
            return false;
        }
        // A alone = resume
        if (aNow && !bNow && !pauseLastA) {
            hopState = HOP_STATE_GAME;
            pauseLastA = true;
        } else {
            pauseLastA = aNow;
        }
        hopToDraw = true;
        return false;
    }
    int sx = -hopPlayerX / 3, sy = -hopPlayerY / 3;
    hopPlayerX += sx; hopPlayerY += sy;
    hopPlayerRotate += hopPlayerTorque;
    if (hopPlayerJump > -64) {
        if (--hopPlayerJump == 0) {
            hopPFloorBlur = NULL;
            if (hopState == HOP_STATE_CLEAR) hopInitLevel(false);
        }
    }
    if (hopState != HOP_STATE_OVER) hopMoveFloors(sx, sy, hopPlayerJump);
    hopMoveChips(sx, sy, hopPlayerJump);

    if (hopState == HOP_STATE_GAME || hopState == HOP_STATE_OVER) {
        hopMovePlayer();
        if (hopState == HOP_STATE_GAME) {
            hopGameFrames++;
            if (hopFloorAry[hopFloorIdxFirst].z < 0) {
                hopState = HOP_STATE_OVER;
                uint8_t r = hopSetLastScore(hopScore, millis() - hopGameStartMs);
                hopIsHiscore = (r == 0);
                hopCounter   = 180;  // ~1.5с при 120fps — достатньо щоб побачити екран
                if (hopIsHiscore) { ledFlash(255, 220, 0, 1200); } // RECORD — gold burst
                else              ledFlash(220, 0,  40, 600);  // game over — crimson
                if (hopSound) hopSoundOver();
            } else if (hopIgnoreCnt == 0) {
                static bool lastAB2 = false;
                bool ab = btn(BTN_A) && !btn(BTN_B); // A alone = pause; A+B = exit (handled in run())
                if (ab && !lastAB2) { hopState = HOP_STATE_PAUSE; }
                lastAB2 = ab;
            }
        } else {
            if (hopCounter > 0) hopCounter--;
            static bool lastAB3 = false;
            bool ab = btn(BTN_A) || btn(BTN_B);
            // A або B після того як counter дійшов до 0 — рестарт рівня
            if (hopCounter == 0 && hopIgnoreCnt == 0 && ab && !lastAB3) hopInitLevel(true);
            lastAB3 = ab;
        }
    }
    if (hopIgnoreCnt > 0) hopIgnoreCnt--;
    hopToDraw = true;
    return false; // ніколи не автовиходимо — тільки A+B exit у run()
}

static void hopDrawPlayer(void) {
    int8_t  x = hopPlayerX / 256 + HOP_CENTER_X - 4;
    int8_t  y = hopPlayerY / 256 + HOP_CENTER_Y - 4;
    uint8_t rot = (hopPlayerRotate + 8) / 16 % 16;
    const uint8_t *bmp = hopImgPlayers[rot];

    // Pass 1: чорний outline — стираємо всі 8 сусідніх пікселів
    u8g2.setDrawColor(0);
    for(int8_t dy = -1; dy <= 1; dy++) {
        for(int8_t dx = -1; dx <= 1; dx++) {
            if(dx == 0 && dy == 0) continue;
            for(uint8_t col = 0; col < 8; col++) {
                uint8_t b = pgm_read_byte(bmp + col);
                for(uint8_t bit = 0; bit < 8; bit++) {
                    if(b & (1 << bit)) {
                        int16_t px = x + col + dx, py = y + bit + dy;
                        if(px >= 0 && px < 128 && py >= 0 && py < 64)
                            u8g2.drawPixel(px, py);
                    }
                }
            }
        }
    }
    // Pass 2: малюємо спрайт білим
    u8g2.setDrawColor(1);
    hopBlitPlayer(x, y, bmp);
}

static void hopDrawFloors(void) {
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) {
        HOP_FLOOR *pf = &hopFloorAry[(hopFloorIdxFirst + i) % HOP_FLOORS_MANAGE];
        if (pf->type == HOP_FLRTYPE_NONE) break;
        if (pf->z < 0 || pf->size == 0) continue;
        int16_t q = 256 + pf->z;
        uint8_t s = (uint8_t)(pf->size * 256 / q);
        if (s == 0) continue;
        int16_t x = pf->x / q + HOP_CENTER_X - s / 2;
        int16_t y = pf->y / q + HOP_CENTER_Y - s / 2;
        if (pf == hopPFloorBlur) {
            int blur = (hopPlayerJump + 16) / 32;
            x += blur * (random(3) - 1);
            y += blur * (random(3) - 1);
        }
        if (pf->type == HOP_FLRTYPE_GOAL) {
            if (hopIsBlink) u8g2.drawBox(x, y, s, s);
            else            u8g2.drawFrame(x, y, s, s);
        } else {
            hopFillRect(x, y, s, s, hopImgFloor[pf->type - 1]);
            u8g2.drawFrame(x, y, s, s);
        }
    }
}

static void hopDrawChips(void) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        HOP_CHIP *pc = &hopChipAry[i];
        int16_t q1 = 256 + (int16_t)((hopChipBaseZ + (uint16_t)(i*(HOP_CHIP_ZRANGE/HOP_CHIPS))) % HOP_CHIP_ZRANGE);
        int16_t x1 = pc->x / q1 + HOP_CENTER_X;
        int16_t y1 = pc->y / q1 + HOP_CENTER_Y;
        int16_t q2 = q1 + abs(hopPlayerJump);
        int16_t x2 = pc->x / q2 + HOP_CENTER_X;
        int16_t y2 = pc->y / q2 + HOP_CENTER_Y;
        if (x1>=0&&x1<128&&y1>=0&&y1<64&&x2>=0&&x2<128&&y2>=0&&y2<64)
            u8g2.drawLine(x1,y1,x2,y2);
    }
}

static void hopDrawStrings(void) {
    u8g2.setFont(u8g2_font_5x7_tr);
    if (hopState == HOP_STATE_START) {
        hopBlit(39, 12, hopImgStart, 50, 12);
        return;
    }
    // Score: top-left — label then digits below
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(0, 7, "SC");
    hopDrawFigure(0, 8, hopScore, 0);
    // Level: top-right — "LV" then digit immediately to the right, same line
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(103, 7, "LV");
    hopDrawFigure(116, 2, hopLevel + 1, 0);

    if (hopState == HOP_STATE_CLEAR) {
        hopBlit(30, 12, hopImgClear, 68, 10);
        u8g2.drawStr(22, 57, "TRY NEXT LEVEL");
    } else if (hopState == HOP_STATE_OVER) {
        hopBlit(26 + random(3), 12 + random(3), hopImgOver, 76, 10);
        u8g2.drawStr(0, 50, "BEST:");
        u8g2.setCursor(36, 50); u8g2.print(hopHiScore[0]);
        if (hopIsHiscore && (hopCounter / 4) % 2 == 0)
            u8g2.drawStr(26, 60, "NEW RECORD!");
    } else if (hopState == HOP_STATE_PAUSE) {
        u8g2.setFont(u8g2_font_7x13B_tr);
        u8g2.drawStr(41, 32, "PAUSE");
        u8g2.setFont(u8g2_font_5x7_tr);
        u8g2.drawStr(17, 46, "A:resume  A+B:menu");
    }
}

static void hopDrawGame(void) {
    if (!hopToDraw) return;
    u8g2.clearBuffer();
    if (hopState != HOP_STATE_PAUSE) {
        // Normal game: draw everything
        hopDrawChips();
        hopDrawFloors();
    }
    hopDrawPlayer(); // always draw player (man stays visible on pause)
    hopDrawStrings();
    hopIsBlink = !hopIsBlink;
    hopToDraw = false;
    u8g2.sendBuffer();
}

// ============================================================
//  MAIN ENTRY POINT
// ============================================================

void run(void) {
    static uint32_t bHoldStart = 0;
    static bool hopFirstRun = true;  // logo тільки один раз за сесію

    // Initialize on first entry
    if (!hopInitialized) {
        hopRecordLoaded = false;
        hopLastScore    = 0;
        if (hopFirstRun) {
            hopModule    = HOP_MOD_LOGO;
            hopInitLogo();
            hopFirstRun  = false;
        } else {
            hopModule    = HOP_MOD_TITLE;
            hopInitTitle();
        }
        hopInitialized  = true;
        hopLastFrame    = millis();
    }

    // ~125 fps limiter (was 120fps @ 5ms) — трохи швидша гра
    uint32_t now = millis();
    if (now - hopLastFrame < 4) return;
    hopLastFrame = now;

    // A+B simultaneously → exit to games menu from anywhere (game or title)
    bool aBtn = digitalRead(BTN_A) == LOW;
    bool bBtn = digitalRead(BTN_B) == LOW;
    if (aBtn && bBtn) {
        // Зберігаємо рекорд при виході
        if (hopScore > 0) { hopSetLastScore(hopScore, millis() - hopGameStartMs); hopSaveRecord(); }
        else { hopSaveRecord(); }
        hopInitialized = false;
        currentMode = MODE_GAMES;
        // wait for buttons release
        while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 400;
        return;
    }

    // B in title/menu → return to games list після утримання 600мс
    if (hopModule == HOP_MOD_TITLE && hopTState == HOP_TMENU) {
        if (bBtn) {
            if (bHoldStart == 0) bHoldStart = now;
            if (now - bHoldStart >= 600) {
                bHoldStart = 0;
                hopInitialized = false;
                currentMode = MODE_GAMES;
                while(digitalRead(BTN_B)==LOW) delay(10);
                exitLockUntil = millis() + 300;
                return;
            }
        } else {
            bHoldStart = 0;
        }
    }

    // A+B = exit to games (обробляється в hopUpdateGame для паузи, тут для решти)
    if (hopModule == HOP_MOD_GAME && hopState != HOP_STATE_PAUSE && aBtn && bBtn) {
        hopInitialized = false;
        currentMode = MODE_GAMES;
        while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 400;
        return;
    }

    // Module dispatcher (mirrors original hopper.ino loop)
    bool done = false;
    switch (hopModule) {
        case HOP_MOD_LOGO:
            done = hopUpdateLogo();
            hopDrawLogo();
            if (done) { hopModule = HOP_MOD_TITLE; hopInitTitle(); }
            break;
        case HOP_MOD_TITLE:
            done = hopUpdateTitle();
            hopDrawTitle();
            if (done) { hopModule = HOP_MOD_GAME; hopInitGame(); }
            break;
        case HOP_MOD_GAME:
            done = hopUpdateGame();
            hopDrawGame();
            if (done) { hopModule = HOP_MOD_TITLE; hopInitTitle(); }
            break;
    }
    ledFlashUpdate(); // плавне згасання LED
}

} // namespace Hopper


// ============================================================
// FLAPPY BALL — port of FloatyBall/FlappyBall (Chris Martinez / Scott Allen)
// Adapted for ESP32 + U8g2 SH1106 128x64. No external files.
// Sound uses global buzVol. Controls: A/B/UP/DOWN = jump, B long = exit.
// ============================================================
namespace Flappy {

// ── Constants ────────────────────────────────────────────────────────────────
#define FB_FPS            30
#define FB_FRAC           6
#define FB_ACCEL          16
#define FB_JUMP_V         (-144)
#define FB_NEG_OFF        64
#define FB_PIPE_MAX       4
#define FB_PIPE_MOVE      2
#define FB_GAP_MAX        30
#define FB_GAP_MIN        18
#define FB_GAP_REDUCE     5
#define FB_PIPE_W         12
#define FB_CAP_W          2
#define FB_CAP_H          3
#define FB_PIPE_MINH      6
#define FB_GEN_FRAMES     32
#define FB_BALL_R         4
#define FB_BALL_X         32
#define FB_BALL_Y_START   31   // HEIGHT/2 - 1


// ── State ─────────────────────────────────────────────────────────────────────
static uint8_t  fbState        = 0;  // 0=wait, 1=play, 2=gameover
static uint16_t fbScore        = 0;
static uint16_t fbHighScore    = 0;
static int16_t  fbPipeX[FB_PIPE_MAX];
static int8_t   fbPipeGapY[FB_PIPE_MAX];
static uint8_t  fbPipeGap      = FB_GAP_MAX;
static uint8_t  fbReduceCnt    = FB_GAP_REDUCE;
static int8_t   fbBallY        = FB_BALL_Y_START;
static int8_t   fbBallYprev    = FB_BALL_Y_START;
static int8_t   fbBallYi       = FB_BALL_Y_START;
static int       fbBallV        = 0;
static uint8_t  fbBallFrame    = 0;
static int8_t   fbFlapper      = FB_BALL_R;
static int8_t   fbScoreX       = 0;
static int8_t   fbScoreY       = 0;
static uint8_t  fbScoreRiser   = 0;
static bool     fbInited       = false;
static uint32_t fbLastFrame    = 0;
static uint32_t fbGameOverT    = 0;  // час входу в game over
static bool     fbGoAnimDone   = false;

// ── Фонова анімація меню (демо-гра) ──────────────────────────────────────────
static int16_t  fbMenuBallX    = 28;
static int8_t   fbMenuBallY    = 31;
static int8_t   fbMenuBallYi   = 31;
static int       fbMenuBallV   = 0;
static uint8_t  fbMenuBallF    = 0;
static int16_t  fbMenuPipeX[2] = {127, 72};
static int8_t   fbMenuGapY[2]  = {12, 20};
static uint8_t  fbMenuGap      = 26;
static int8_t   fbMenuFlap     = 4;
static uint8_t  fbMenuBlink    = 0;

// ── EEPROM збереження рекорду (той самий формат що у Space/Arkanoid) ──────────
#define FB_EEPROM_MAGIC 0xF2  // bumped to force re-init if corrupted
static void fbSaveHighScore() {
  EEPROM.write(FLAPPY_EEPROM_ADDR,     FB_EEPROM_MAGIC);
  EEPROM.write(FLAPPY_EEPROM_ADDR + 1, fbHighScore & 0xFF);
  EEPROM.write(FLAPPY_EEPROM_ADDR + 2, (fbHighScore >> 8) & 0xFF);
  EEPROM.commit();
}
static void fbLoadHighScore() {
  if (EEPROM.read(FLAPPY_EEPROM_ADDR) != FB_EEPROM_MAGIC) {
    fbHighScore = 0;
    // Ініціалізуємо EEPROM з нульовим рекордом
    EEPROM.write(FLAPPY_EEPROM_ADDR,     FB_EEPROM_MAGIC);
    EEPROM.write(FLAPPY_EEPROM_ADDR + 1, 0);
    EEPROM.write(FLAPPY_EEPROM_ADDR + 2, 0);
    EEPROM.commit();
    return;
  }
  fbHighScore = (uint16_t)EEPROM.read(FLAPPY_EEPROM_ADDR + 1)
              | ((uint16_t)EEPROM.read(FLAPPY_EEPROM_ADDR + 2) << 8);
}

// ── Sound helpers ─────────────────────────────────────────────────────────────
static void fbBeep(uint16_t freq, uint16_t ms) {
#if CFG_USE_BUZZER && CFG_SOUND_GAMES
  if (buzVol == 0) return;
  uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
  ledcSetup(MENU_BUZ_CH, freq, 8);
  ledcAttachPin(MENU_BUZ_PIN, MENU_BUZ_CH);
  ledcWrite(MENU_BUZ_CH, duty);
  delay(ms);
  ledcWrite(MENU_BUZ_CH, 0);
#else
  (void)freq; (void)ms;
#endif
}
static void fbBeepAsync(uint16_t freq) {
#if CFG_USE_BUZZER && CFG_SOUND_GAMES
  if (buzVol == 0) return;
  uint8_t duty = (uint8_t[]){0,8,32,64,128,200}[min(5,(int)buzVol)];
  ledcSetup(MENU_BUZ_CH, freq, 8);
  ledcAttachPin(MENU_BUZ_PIN, MENU_BUZ_CH);
  ledcWrite(MENU_BUZ_CH, duty);
#else
  (void)freq;
#endif
}
static void fbBeepOff() {
#if CFG_USE_BUZZER && CFG_SOUND_GAMES
  if (!_buzInited) return;
  ledcWrite(MENU_BUZ_CH, 0);
#endif
}

// ── Physics ───────────────────────────────────────────────────────────────────
static void fbBeginJump() {
  fbBeepAsync(65);  // low thump
  fbBallV     = FB_JUMP_V;
  fbBallFrame = 0;
  fbBallYi    = fbBallY;
}
static void fbStartFalling() {
  fbBallFrame = 0;
  fbBallYi    = fbBallY;
  fbBallV     = 0;
}
static void fbMoveFloaty() {
  fbBallYprev = fbBallY;
  fbBallFrame++;
  fbBallV += (FB_ACCEL / 2);
  fbBallY = (int8_t)(((((int32_t)fbBallV * fbBallFrame)
            + ((int32_t)FB_NEG_OFF << FB_FRAC)
            + (1 << (FB_FRAC - 1)))
             >> FB_FRAC)
              - FB_NEG_OFF)
               + fbBallYi;
}

// ── Pipes ─────────────────────────────────────────────────────────────────────
static void fbGenPipe() {
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) {
    if (fbPipeX[x] < 0) {  // -1 = inactive
      fbPipeX[x]    = 127;
      fbPipeGapY[x] = (int8_t)random(FB_PIPE_MINH, 64 - FB_PIPE_MINH - fbPipeGap);
      return;
    }
  }
}
static bool fbCheckPipe(uint8_t x) {
  int8_t AxA = FB_BALL_X - (FB_BALL_R-1);
  int8_t AxB = FB_BALL_X + (FB_BALL_R-1);
  int8_t AyA = fbBallY   - (FB_BALL_R-1);
  int8_t AyB = fbBallY   + (FB_BALL_R-1);
  int16_t px = fbPipeX[x];
  int8_t py = fbPipeGapY[x];  // top pipe
  if (AxA < px+FB_PIPE_W && AxB > px && AyA < py && AyB > 0) return true;
  // top cap
  if (AxA < px+FB_PIPE_W+FB_CAP_W*2 && AxB > px-FB_CAP_W && AyA < py && AyB > py-FB_CAP_H) return true;
  // bottom pipe
  if (AxA < px+FB_PIPE_W && AxB > px && AyA < 63 && AyB > py+fbPipeGap) return true;
  // bottom cap
  if (AxA < px+FB_PIPE_W+FB_CAP_W*2 && AxB > px-FB_CAP_W && AyA < py+fbPipeGap+FB_CAP_H && AyB > py+fbPipeGap) return true;
  return false;
}

// ── Draw ──────────────────────────────────────────────────────────────────────
static void fbDrawFloor() {
  u8g2.drawHLine(0, 63, 128);
}
static void fbDrawBall() {
  fbFlapper--;
  if (fbFlapper < 0) fbFlapper = FB_BALL_R;
  u8g2.setDrawColor(0);
  u8g2.drawDisc(FB_BALL_X, fbBallY, FB_BALL_R);
  u8g2.setDrawColor(1);
  u8g2.drawCircle(FB_BALL_X, fbBallY, FB_BALL_R);
  u8g2.drawLine(FB_BALL_X, fbBallY, FB_BALL_X-(FB_BALL_R+1), fbBallY-fbFlapper);
  u8g2.drawPixel(FB_BALL_X-(FB_BALL_R+1), fbBallY-fbFlapper+1);
  u8g2.drawPixel(FB_BALL_X+1, fbBallY-2);
}
static void fbDrawPipes() {
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) {
    if (fbPipeX[x] < 0) continue;
    int16_t px = fbPipeX[x];
    int8_t py = fbPipeGapY[x];
    // top pipe body
    u8g2.drawFrame(px, 0, FB_PIPE_W, py);
    // bottom pipe body
    u8g2.drawFrame(px, py+fbPipeGap, FB_PIPE_W, 64-py-fbPipeGap);
    // caps
    u8g2.drawFrame(px-FB_CAP_W, py-FB_CAP_H, FB_PIPE_W+FB_CAP_W*2, FB_CAP_H);
    u8g2.drawFrame(px-FB_CAP_W, py+fbPipeGap, FB_PIPE_W+FB_CAP_W*2, FB_CAP_H);
    // detail lines
    u8g2.drawLine(px+2, 0, px+2, py-5);
    u8g2.drawLine(px+2, py+fbPipeGap+5, px+2, 61);
  }
}
static void fbDrawScore() {
  if (fbScoreRiser > 0) {
    u8g2.setFont(u8g2_font_5x7_tf);
    char buf[8]; itoa(fbScore, buf, 10);
    u8g2.drawStr(fbScoreX, fbScoreY - (8 - fbScoreRiser), buf);
    fbScoreRiser--;
  }
  // current score top-right
  u8g2.setFont(u8g2_font_5x7_tf);
  char buf[8]; itoa(fbScore, buf, 10);
  u8g2.drawStr(128 - u8g2.getStrWidth(buf) - 2, 8, buf);
}

static bool fbJumpPressed() {
  return (digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW ||
          digitalRead(BTN_UP)==LOW || digitalRead(BTN_DOWN)==LOW);
}

// ── Init / reset ──────────────────────────────────────────────────────────────
static void fbReset() {
  fbState      = 0;
  fbScore      = 0;
  fbScoreRiser = 0;
  fbBallY      = FB_BALL_Y_START;
  fbBallYprev  = FB_BALL_Y_START;
  fbBallYi     = FB_BALL_Y_START;
  fbBallV      = 0;
  fbBallFrame  = 0;
  fbFlapper    = FB_BALL_R;
  fbPipeGap    = FB_GAP_MAX;
  fbReduceCnt  = FB_GAP_REDUCE;
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) fbPipeX[x] = -1;
}

// ── Main run ──────────────────────────────────────────────────────────────────
void run() {
  static uint32_t bHoldStart = 0;
  uint32_t now = millis();

  // Ініціалізація при першому вході або після gNeedReset
  if (!fbInited) {
    fbLoadHighScore();  // завантажуємо рекорд з EEPROM
    uint16_t savedHigh = fbHighScore;
    fbReset();
    fbHighScore = savedHigh;
    fbInited     = true;
    fbLastFrame  = millis();
    // скидаємо демо-анімацію меню
    fbMenuBallX  = 28;
    fbMenuBallY  = 31; fbMenuBallYi = 31; fbMenuBallV = 0; fbMenuBallF = 0;
    fbMenuPipeX[0] = 127; fbMenuPipeX[1] = 72;
    fbMenuGapY[0]  = 12;  fbMenuGapY[1]  = 24;
    fbMenuFlap = 4; fbMenuBlink = 0;
    static bool _fbGenReset = false; _fbGenReset = true;
  }

  // B long press → вихід у меню ігор
  bool bDown = (digitalRead(BTN_B) == LOW);
  if (bDown) {
    if (bHoldStart == 0) bHoldStart = now;
    if (now - bHoldStart >= 600) {
      bHoldStart = 0;
      // Зберігаємо рекорд при виході якщо він кращий
      if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
      else { fbSaveHighScore(); } // завжди записуємо щоб не пропало
      fbInited = false;
      currentMode = MODE_GAMES;
      while(digitalRead(BTN_B)==LOW) delay(10);
      exitLockUntil = now + 300;
      return;
    }
  } else {
    bHoldStart = 0;
  }

  // 30fps limiter
  if (now - fbLastFrame < (1000 / FB_FPS)) return;
  fbLastFrame = now;

  u8g2.clearBuffer();

  // ── State 0: меню з анімованим фоном ───────────────────────────────────────
  if (fbState == 0) {
    // ── Пташка рухається по X ─────────────────────────────────────────────────
    fbMenuBallX += 2;
    if (fbMenuBallX > 132) fbMenuBallX = -6;

    // ── Фізика Y ─────────────────────────────────────────────────────────────
    fbMenuBallF++;
    fbMenuBallV += (FB_ACCEL / 2);
    fbMenuBallY = (int8_t)(((((int32_t)fbMenuBallV * fbMenuBallF)
                + ((int32_t)FB_NEG_OFF << FB_FRAC)
                + (1 << (FB_FRAC - 1))) >> FB_FRAC)
                - FB_NEG_OFF) + fbMenuBallYi;

    // Підлога/стеля — відбій
    if (fbMenuBallY >= 57 - FB_BALL_R) {
      fbMenuBallY = 57 - FB_BALL_R;
      fbMenuBallV = FB_JUMP_V;
      fbMenuBallF = 0; fbMenuBallYi = fbMenuBallY;
    }
    if (fbMenuBallY <= FB_BALL_R) {
      fbMenuBallY = FB_BALL_R;
      fbMenuBallV = 0; fbMenuBallF = 0; fbMenuBallYi = fbMenuBallY;
    }

    // ── Рандомний стрибок кожні ~20–50 фреймів ───────────────────────────────
    static uint8_t fbMenuJumpTimer = 0;
    fbMenuJumpTimer++;
    if (fbMenuJumpTimer >= (uint8_t)random(20, 50)) {
      fbMenuJumpTimer = 0;
      fbMenuBallV = FB_JUMP_V;
      fbMenuBallF = 0; fbMenuBallYi = fbMenuBallY;
    }

    fbMenuFlap--;
    if (fbMenuFlap < 0) fbMenuFlap = FB_BALL_R;
    fbMenuBlink = (fbMenuBlink + 1) % 40;

    // ── Малюємо ─────────────────────────────────────────────────────────────
    u8g2.drawHLine(0, 63, 128);

    int16_t bx = fbMenuBallX;
    // Малюємо тільки коли пташка хоча б частково видима — і НЕ малюємо disc(color=0)
    // коли вона майже зліва, бо це дає чорну смугу на краю екрану
    if (bx > FB_BALL_R && bx < 128 + FB_BALL_R) {
      u8g2.setDrawColor(1);
      u8g2.drawCircle((int)bx, fbMenuBallY, FB_BALL_R);
      u8g2.drawLine((int)bx, fbMenuBallY, (int)bx - (FB_BALL_R+1), fbMenuBallY - fbMenuFlap);
    }

    // ── Overlay ──────────────────────────────────────────────────────────────
    u8g2.setDrawColor(0);
    u8g2.drawBox(22, 13, 84, 36);
    u8g2.setDrawColor(1);
    u8g2.drawRFrame(22, 13, 84, 36, 2);

    u8g2.setFont(u8g2_font_7x13B_tr);
    const char* title = "FLAPPY";
    u8g2.drawStr((128 - u8g2.getStrWidth(title)) / 2, 27, title);

    if (fbHighScore > 0) {
      u8g2.setFont(u8g2_font_5x7_tf);
      char buf[14]; sprintf(buf, "BEST %u", fbHighScore);
      u8g2.drawStr((128 - u8g2.getStrWidth(buf)) / 2, 38, buf);
    }

    if (fbMenuBlink < 26) {
      u8g2.setFont(u8g2_font_5x7_tf);
      const char* tap = "[ TAP ]";
      u8g2.drawStr((128 - u8g2.getStrWidth(tap)) / 2, 57, tap);
    }

    {
      static unsigned long _fbMenuEnter = 0;
      if (_fbMenuEnter == 0) _fbMenuEnter = millis();
      // Затримка 400мс після входу щоб не стартувало одразу
      if (millis() - _fbMenuEnter > 400 && fbJumpPressed()) {
        _fbMenuEnter = 0;
        fbState = 1;
        fbBeginJump();
        delay(80);
      }
      // B — вихід до списку ігор без long press
      if (digitalRead(BTN_B) == LOW && millis() - _fbMenuEnter > 300) {
        _fbMenuEnter = 0;
        if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
        fbInited = false;
        currentMode = MODE_GAMES;
        gamesMenuIndex = 5; gamesMenuPos = 5;
        while(digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 300;
      }
    }
  }

  // ── State 1: гра ────────────────────────────────────────────────────────────
  if (fbState == 1) {
    if (fbBallYprev <= fbBallY && fbJumpPressed()) {
      fbBeginJump();
    }

    fbMoveFloaty();
    fbBeepOff();

    if (fbBallY < FB_BALL_R) { fbBallY = FB_BALL_R; fbStartFalling(); }

    static uint8_t fbGenCount = 0;
    fbGenCount++;
    if (fbGenCount >= FB_GEN_FRAMES) { fbGenCount = 0; fbGenPipe(); }

    bool hit = false;
    for (uint8_t x = 0; x < FB_PIPE_MAX; x++) {
      if (fbPipeX[x] < 0) continue;  // -1 = inactive
      fbPipeX[x] -= FB_PIPE_MOVE;
      if (fbPipeX[x] + FB_PIPE_W < 0) { fbPipeX[x] = -1; continue; }

      // Рахунок — куля пройшла трубу
      // Труба пройшла коли правий край труби зрівнявся з лівим краєм кулі
      if ((fbPipeX[x] + FB_PIPE_W) >= (FB_BALL_X - FB_BALL_R) &&
          (fbPipeX[x] + FB_PIPE_W) < (FB_BALL_X - FB_BALL_R + FB_PIPE_MOVE)) {
        fbScore++;
        if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
        // Автозбереження кожні 5 очок
        else if (fbScore % 5 == 0) { fbSaveHighScore(); }
        fbReduceCnt--;
        fbScoreRiser = 8;
        fbScoreX = FB_BALL_X;
        fbScoreY = max((int8_t)12, (int8_t)(fbBallY - FB_BALL_R - 8));
        if (buzVol > 0) { fbBeepAsync(1319); } // E6 — приємний звук очка
      }

      if (!hit && fbCheckPipe(x)) hit = true;
    }

    bool hitFloor = (fbBallY + FB_BALL_R >= 63);

    if (hit || hitFloor) {
      if (hitFloor) fbBallY = 63 - FB_BALL_R;
      fbState     = 2;
      fbGameOverT = now;
      fbGoAnimDone = hitFloor;
      fbStartFalling();
      fbBeepOff();
      if (buzVol > 0) { fbBeep(262,60); fbBeep(196,80); fbBeep(147,120); }
    }

    if ((fbPipeGap > FB_GAP_MIN) && (fbReduceCnt <= 0)) {
      fbPipeGap--;
      fbReduceCnt = FB_GAP_REDUCE;
    }

    fbDrawPipes();
    fbDrawFloor();
    fbDrawBall();
    fbDrawScore();
  }

  // ── State 2: game over ───────────────────────────────────────────────────────
  if (fbState == 2) {
    uint32_t elapsed = now - fbGameOverT;

    // Анімація падіння кулі на підлогу
    if (!fbGoAnimDone) {
      fbMoveFloaty();
      if (fbBallY + FB_BALL_R >= 63) {
        fbBallY      = 63 - FB_BALL_R;
        fbGoAnimDone = true;
      }
      fbDrawPipes();
      fbDrawFloor();
      fbDrawBall();
    } else {
      // Game over: гра на фоні + мінімальна overlay
      fbDrawPipes();
      fbDrawFloor();
      fbDrawBall();

      // Панель: x=18, y=10, w=92, h=42 → нижній край y=52 (з запасом)
      u8g2.setDrawColor(0);
      u8g2.drawBox(19, 11, 90, 40);
      u8g2.setDrawColor(1);
      u8g2.drawRFrame(18, 10, 92, 42, 2);

      // "GAME OVER" рядок 1 (y=21, 7px шрифт → baseline)
      u8g2.setFont(u8g2_font_5x7_tf);
      const char* go = "GAME OVER";
      u8g2.drawStr((128 - u8g2.getStrWidth(go)) / 2, 21, go);

      // Тонка лінія після заголовку
      u8g2.drawHLine(22, 23, 84);

      // Рахунок великим шрифтом (13px висота, baseline y=38)
      u8g2.setFont(u8g2_font_7x13B_tr);
      char sc[8]; sprintf(sc, "%u", fbScore);
      u8g2.drawStr((128 - u8g2.getStrWidth(sc)) / 2, 37, sc);

      // Новий рекорд або best — маленький рядок (y=48, всередині рамки до y=52)
      bool isNew = (fbScore > 0 && fbScore == fbHighScore);
      u8g2.setFont(u8g2_font_4x6_tf);
      if (isNew) {
        const char* nr = "* NEW BEST *";
        u8g2.drawStr((128 - u8g2.getStrWidth(nr)) / 2, 48, nr);
      } else if (fbHighScore > 0) {
        char bs[16]; sprintf(bs, "best: %u", fbHighScore);
        u8g2.drawStr((128 - u8g2.getStrWidth(bs)) / 2, 48, bs);
      }

      // Прийняти кнопку тільки після 700мс
      if (elapsed > 700 && fbJumpPressed() && !bDown) {
        fbBeepOff();
        delay(80);
        while (fbJumpPressed()) { esp_task_wdt_reset(); delay(10); }
        delay(60);
        uint16_t savedHigh = fbHighScore;
        fbReset();
        fbHighScore = savedHigh;
        fbState = 0;
      }
    }
  }

  u8g2.sendBuffer();
  esp_task_wdt_reset();
}

} // namespace Flappy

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
                 currentMode==MODE_HOPPER || currentMode==MODE_FLAPPY);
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
  Serial.println(SER_BCYN SER_BOLD
  " |                   BOOT DIAGNOSTICS  v1.0                        |" SER_RST);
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
             LittleFS.usedBytes()/1024, LittleFS.totalBytes()/1024);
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

 // nRF24 треба ініціалізувати ДО serialDiagnostics() — щоб показати статус
 jamRadioReady = jamRadioObj.begin();

 // ── LittleFS — ініціалізуємо ДО serialDiagnostics() ────────────────────────
 diagLfsOk = LittleFS.begin(true);

 // ── OLED дисплей ─────────────────────────────────────────────────────────────
 diagOledOk = u8g2.begin();
 u8g2.enableUTF8Print();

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
 
 Space::init();
 intro();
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
   int arkLiv = Arkanoid::lives;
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
    default: { s=0.55f+0.45f*sinf(now/1500.0f); uint8_t br=(uint8_t)(40+s*140);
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
   default: { float _fs=0.55f+0.45f*sinf(now/1500.0f); uint8_t _br=(uint8_t)(40+_fs*140);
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

// ════════════════════════════════════════════════════════════════════════════
// ║  WiFi-сторінка (відкривається з верхнього меню при натисканні на WiFi)  ║
// ════════════════════════════════════════════════════════════════════════════

// Бітмапи з макету drawScreen_2 (WiFi сторінка)
static const unsigned char image_wifi_page_frame_bits[] = {
  0xfc,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x07,0x00,0x00,0x00,0xff,0x3f,
  0x00,0x00,0x00,0x08,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x01,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,
  0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x80,0x3f,0x00,0x00,0x00,0xfc,0xff,0xff,0xff,0xff,
  0xff,0xff,0xff,0x03
};
static const unsigned char image_wifi_page_toggle_bits[] = {
  0x00,0x01,0x80,0x01,0xc0,0x00,0x40,0x00,0x60,0x00,0x21,0x00,0x33,0x02,
  0x12,0x03,0xde,0x01,0x7c,0x00,0x1c,0x00
};
static const unsigned char image_wifi_page_ap_bits[] = {
  0xfc,0xff,0x7f,0x00,0x06,0x00,0x80,0x00,0x03,0xe0,0x3f,0x01,0x01,0xf0,
  0x7f,0x03,0x01,0xf0,0xff,0x02,0x01,0xf0,0xff,0x02,0x01,0xf0,0xff,0x02,
  0x01,0xf0,0xff,0x02,0x03,0xe0,0xff,0x02,0x06,0x00,0x00,0x02,0xf8,0xff,
  0xff,0x01
};

// Стан WiFi-сторінки
static bool  wifiPageScanning    = false;  // йде скан
static bool  wifiPageScanned     = false;  // результати готові
static int   wifiPageScrollIdx   = 0;      // поточний вибраний AP у списку
static int   wifiPageFoundCount  = 0;      // кількість знайдених AP
struct WifiPageAP { char ssid[33]; int32_t rssi; };
static WifiPageAP wifiPageResults[20];     // до 20 AP

// Перемикач AP-режиму (гарний toggle як у макеті)
static bool wifiApEnabled = false;         // AP-точка включена/вимкнена (окремо від wifiEnabled у Connect)

static void wifiPageStartAP() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("GameOS", "12345678");
  wifiApEnabled = true;
  wifiEnabled = true;
}
static void wifiPageStopAP() {
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  wifiApEnabled = false;
  wifiEnabled = false;
}

// ── drawScreen_2 WiFi page — точний макет ────────────────────────────────────
static void drawWifiPage() {
  // ── Завжди очищаємо буфер на початку ─────────────────────────────────────
  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  u8g2.setBitmapMode(1);

  // ══ ЕКРАН СКАНУВАННЯ — точно як в оригіналі, весь екран ══════════════════
  if (wifiPageScanning) {
    static const unsigned char _scanBmp[] PROGMEM = {
      0x00,0x00,0x7f,0xf8,0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,
      0x03,0x80,0x07,0x80,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x0c,
      0x00,0x00,0x60,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x30,0x00,
      0x00,0x18,0x00,0x00,0x00,0x80,0x00,0x00,0x00,0x00,0x00,0x40,0x00,0x00,
      0x04,0x00,0x00,0x80,0x80,0x00,0x05,0x50,0x00,0x00,0x80,0x00,0x00,0x02,
      0x00,0x00,0x40,0x40,0x00,0x05,0x50,0x00,0x01,0x00,0x00,0x00,0x01,0x00,
      0x00,0x40,0x40,0x00,0x0f,0xf8,0x00,0x02,0x00,0x00,0x00,0x00,0x80,0x00,
      0x20,0x40,0x00,0x10,0x04,0x00,0x04,0x00,0x00,0x00,0x00,0x40,0x00,0x20,
      0x20,0x00,0x27,0xb2,0x00,0x04,0x00,0x00,0x00,0x3c,0x20,0x08,0x10,0x20,
      0x00,0xe8,0x33,0x80,0x08,0x00,0x00,0x00,0x42,0x20,0x04,0x10,0x20,0x00,
      0x28,0x02,0x00,0x08,0x00,0x00,0x00,0x81,0x10,0x04,0x10,0x20,0x00,0xe0,
      0x0b,0x80,0x10,0x60,0x00,0x01,0x18,0x90,0x04,0x10,0x20,0x00,0x28,0x0a,
      0x00,0x10,0x90,0x10,0x01,0x24,0x90,0x04,0x10,0x20,0x00,0xe0,0x0b,0x80,
      0x21,0x08,0x10,0x01,0x24,0x88,0x04,0x10,0x20,0x00,0x28,0x0a,0x00,0x23,
      0x08,0x08,0x01,0x24,0x88,0x08,0x10,0x20,0x00,0xe8,0x0b,0x80,0x22,0x08,
      0x08,0x01,0x24,0x88,0x00,0x20,0x20,0x00,0x25,0xf2,0x00,0x62,0x04,0x04,
      0x01,0x24,0x88,0x00,0x20,0x40,0x00,0x10,0x04,0x00,0x54,0x04,0x04,0x01,
      0x24,0x88,0x00,0x40,0x40,0x00,0x0f,0xf8,0x00,0x6c,0x04,0x02,0x01,0x18,
      0x88,0x00,0x40,0x40,0x00,0x05,0x50,0x00,0xd8,0x07,0x01,0x00,0x81,0x08,
      0x00,0x80,0x80,0x00,0x05,0x50,0x00,0xb0,0x07,0x00,0x80,0x42,0x08,0x00,
      0x00,0x80,0x00,0x00,0x00,0x00,0xe0,0x07,0x80,0x00,0x3c,0x18,0x00,0x01,
      0x00,0x00,0x00,0x00,0x00,0xc0,0x0f,0x80,0x00,0x00,0x28,0x00,0x01,0x00,
      0x00,0x00,0x00,0x00,0x80,0x0f,0xc0,0x00,0x00,0x50,0x00,0x02,0x00,0x00,
      0x00,0x00,0x00,0x00,0x0b,0xff,0x80,0x00,0x10,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x0b,0xff,0x80,0x00,0x30,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x18,0xff,0x00,0x00,0x70,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x10,0x3c,0x00,0xf8,0x70,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x18,0x00,0x06,0x01,0x60,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x30,
      0x00,0x10,0x00,0xa0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x28,0x00,
      0x40,0x00,0xe0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x30,0x00,0x00,
      0x00,0x60,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x60,0x00,0x00,0x00,
      0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x50,0x00,0x00,0x00,0x20,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xa0,0x00,0x00,0x00,0x10,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xd0,0x00,0x00,0x00,0x10,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x01,0xa0,0x18,0x00,0x00,0x08,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x03,0x40,0x04,0x00,0x00,0x08,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x02,0xa0,0x03,0x00,0x00,0x04,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x05,0x40,0x00,0x80,0x00,0x04,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x0a,0x80,0x00,0x60,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x0d,0x00,0x28,0x10,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x1a,
      0x00,0x56,0x0c,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x35,0x00,
      0x2b,0x82,0x00,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x2a,0x00,0x15,
      0xc1,0x80,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x54,0x00,0x0a,0xf0,
      0x40,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xa8,0x00,0x05,0x78,0x3f,
      0xfa,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xd0,0x00,0x02,0xbe,0x00,0x0c,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x00,0x05,0x5f,0x80,0x08,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xaf,0xe0,0x10,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x57,0xff,0xe0,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0b,0xfa,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x05,0x79,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x02,0xa9,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x59,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x08,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x10,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x10,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x10,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x10,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00
    };
    // Точно як в оригіналі: drawBitmap(15, 1, ..., 97, 61)
    u8g2.drawXBM(15, 1, 97, 61, _scanBmp);
    // Точно як в оригіналі: setCursor(66, 30), print("Scaning...")
    // + анімовані крапки (0..3)
    static uint8_t  _dots = 0;
    static unsigned long _dotT = 0;
    if (millis() - _dotT > 500) { _dotT = millis(); _dots = (_dots + 1) % 4; }
    u8g2.setFont(u8g2_font_helvB08_tr);
    char _sc[16]; strcpy(_sc, "Scaning");
    for (int i = 0; i < (int)_dots; i++) { _sc[7+i]='.'; _sc[8+i]='\0'; }
    u8g2.drawStr(66, 30, _sc);
    u8g2.sendBuffer();
    return; // більше нічого не малюємо
  }

  // ══ ЗАГОЛОВОК — тільки для idle і списку ═════════════════════════════════
  u8g2.drawLine(0, 16, 127, 16);
  u8g2.setFont(u8g2_font_6x13O_tr);
  u8g2.drawStr(5, 13, "Wifi");

  // ── Toggle-слайдер AP (правий верхній кут) ──────────────────────────────
  // Рамка слайдера: x=88..126, y=2..13 (38x12px) — заокруглені кути
  {
    // Зовнішня рамка з заокругленими кутами
    u8g2.drawRFrame(88, 2, 38, 12, 5);
    // Фон коли ON — заповнений прямокутник всередині
    if (wifiApEnabled) {
      u8g2.drawRBox(89, 3, 36, 10, 4);
    }
    // Кулька ковзає: OFF=x~96, ON=x~118
    static float   _kx = 96.0f;
    static unsigned long _kt = 0;
    float tgt = wifiApEnabled ? 118.0f : 96.0f;
    unsigned long now2 = millis();
    float dt = (now2 - _kt) / 1000.0f;
    if (dt > 0.1f) dt = 0.1f;
    _kt = now2;
    if (_kx < tgt) { _kx += 100.0f*dt; if (_kx > tgt) _kx = tgt; }
    else            { _kx -= 100.0f*dt; if (_kx < tgt) _kx = tgt; }
    // Кулька: колір інвертований відносно фону
    if (wifiApEnabled) u8g2.setDrawColor(0); else u8g2.setDrawColor(1);
    u8g2.drawDisc((int)_kx, 8, 4);
    u8g2.setDrawColor(1);
    u8g2.setDrawColor(1);
  }
  // "ON" / "OFF" — як було раніше, зліва від слайдера
  u8g2.setFont(u8g2_font_t0_11_tr);
  u8g2.drawStr(69, 13, wifiApEnabled ? "ON" : "OFF");

  // ── "WEB MENU" ────────────────────────────────────────────────────────────
  u8g2.setFont(u8g2_font_4x6_tr);
  u8g2.drawStr(32, 14, "WEB MENU");

  // ══ IDLE (до скану) ═══════════════════════════════════════════════════════
  if (!wifiPageScanned) {
    u8g2.setFont(u8g2_font_t0_11b_tr);
    u8g2.drawStr(7, 29, "Click here for scan");
    u8g2.setFont(u8g2_font_t0_13_tr);
    u8g2.drawStr(35, 54, "Scan Wifi");
    u8g2.drawFrame(33, 41, 67, 17);
    u8g2.drawXBM(32, 40, 69, 19, image_wifi_page_frame_bits);
    u8g2.drawXBM(17, 32, 10, 11, image_wifi_page_toggle_bits);
    u8g2.drawEllipse(12, 52, 7, 7);
    u8g2.setFont(u8g2_font_helvB08_tr);
    u8g2.drawStr(9, 56, "A");
    u8g2.sendBuffer();
    return;
  }

  // ══ СПИСОК МЕРЕЖ ══════════════════════════════════════════════════════════
  u8g2.setFont(u8g2_font_4x6_tr);
  char hdr[20]; sprintf(hdr, "Found:%d", wifiPageFoundCount);
  u8g2.drawStr(68, 14, hdr);

  const int LINE_H  = 10;
  const int VISIBLE = 4;
  // центруємо список: 4 рядки по 10px = 40px, починаємо з y=22
  for (int i = 0; i < VISIBLE; i++) {
    int idx = wifiPageScrollIdx - (VISIBLE/2) + i;
    if (idx < 0 || idx >= wifiPageFoundCount) continue;
    int yy = 26 + i * LINE_H;
    if (idx == wifiPageScrollIdx) {
      u8g2.setDrawColor(1);
      u8g2.drawBox(0, yy-8, 124, LINE_H);
      u8g2.setDrawColor(0);
    } else {
      u8g2.setDrawColor(1);
    }
    u8g2.setFont(u8g2_font_5x7_tf);
    // RSSI іконка
    int bars = 1;
    if (wifiPageResults[idx].rssi > -60) bars = 3;
    else if (wifiPageResults[idx].rssi > -75) bars = 2;
    char bs[4] = "___";
    for (int b=0;b<bars;b++) bs[b]='|';
    u8g2.drawStr(1, yy, bs);
    // SSID — обрізаємо до 19 символів щоб не виходило за екран
    char ss[20]; strncpy(ss, wifiPageResults[idx].ssid, 19); ss[19]=0;
    u8g2.drawStr(16, yy, ss);
    u8g2.setDrawColor(1);
  }
  // скрол-індикатор
  if (wifiPageFoundCount > VISIBLE) {
    int bh = max(4, 40*VISIBLE/wifiPageFoundCount);
    int by = 17 + (40*wifiPageScrollIdx)/wifiPageFoundCount;
    u8g2.drawVLine(126, 17, 40);
    u8g2.drawBox(125, by, 2, bh);
  }
  u8g2.sendBuffer();
}

void handleWifi() {
  unsigned long now = millis();
  static unsigned long _wTogT = 0;
  static unsigned long _wBtnB = 0;
  static unsigned long _wBtnA = 0;

  if (checkExit()) { wifiPageScanned = false; wifiPageScanning = false; return; }

  // BTN_B — вийти
  if (btn(BTN_B) && now - _wBtnB > 400) {
    _wBtnB = now;
    wifiPageScanned = false; wifiPageScanning = false;
    if (!wifiApEnabled) { WiFi.mode(WIFI_OFF); wifiEnabled = false; }
    currentMode = MODE_MENU;
    s2Active = true; s2Idx = 4; s2SlideY = 0.0f; s2IdxF = 4.0f;
    menuBackBeep(); vibroMenu(20);
    return;
  }

  // BTN_LEFT / BTN_RIGHT — toggle AP тільки на першому екрані (idle)
  if (!wifiPageScanned && !wifiPageScanning && (btn(BTN_LEFT) || btn(BTN_RIGHT)) && now - _wTogT > 500) {
    _wTogT = now;
    if (wifiApEnabled) wifiPageStopAP();
    else wifiPageStartAP();
    menuNavBeep(); vibroMenu(20);
  }

  // Ігноруємо BTN_A 800мс після входу (щоб не спрацьовувала кнопка якою зайшли)
  if (wifiJustEntered) { _wBtnA = now; }  // тримаємо таймер свіжим поки прапор активний
  if (wifiJustEntered && now - _wBtnB > 800) wifiJustEntered = false; // знімаємо після 800мс

  // BTN_A — запустити / повторити скан
  if (!wifiJustEntered && !wifiPageScanning && btn(BTN_A) && now - _wBtnA > 400) {
    _wBtnA = now;
    wifiPageScanned   = false;
    wifiPageScanning  = true;
    wifiPageScrollIdx = 0;
    menuSelectBeep(); vibroMenu(30);
    if (!wifiApEnabled) WiFi.mode(WIFI_STA);
    else                WiFi.mode(WIFI_AP_STA);
    WiFi.disconnect(true);
    delay(50);
    WiFi.scanNetworks(true);
  }

  // Навігація по списку
  if (wifiPageScanned && !wifiPageScanning) {
    if (btn(BTN_UP) && now - _wBtnA > 200) {
      _wBtnA = now;
      if (wifiPageScrollIdx > 0) wifiPageScrollIdx--;
      menuNavBeep(); vibroMenu(15);
    }
    if (btn(BTN_DOWN) && now - _wBtnA > 200) {
      _wBtnA = now;
      if (wifiPageScrollIdx < wifiPageFoundCount-1) wifiPageScrollIdx++;
      menuNavBeep(); vibroMenu(15);
    }
  }

  // Перевірка результату асинхронного скану
  if (wifiPageScanning) {
    int16_t n = WiFi.scanComplete();
    if (n >= 0) {
      wifiPageFoundCount = (n > 20) ? 20 : (int)n;
      for (int i = 0; i < wifiPageFoundCount; i++) {
        strncpy(wifiPageResults[i].ssid, WiFi.SSID(i).c_str(), 32);
        wifiPageResults[i].ssid[32] = 0;
        wifiPageResults[i].rssi = WiFi.RSSI(i);
      }
      WiFi.scanDelete();
      wifiPageScanning = false;
      wifiPageScanned  = true;
      if (!wifiApEnabled) WiFi.mode(WIFI_OFF);
    }
  }

  // Малюємо (clearBuffer всередині drawWifiPage, sendBuffer теж)
  drawWifiPage();
}


void loop() {

 server.handleClient();
 applyWebEffect();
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

 if (!_ssActive) {

 switch(currentMode) {
 case MODE_MENU:
 applyMenuLed();
 handleMainMenu();
 break;
 
 case MODE_GAMES:
 applyMenuLed();
 handleGamesMenu();
 break;
 
 case MODE_SETTINGS:
 applyMenuLed();
 handleSettings();
 break;
 
 case MODE_OTHER:
 applyMenuLed();
 handleOther();
 break;
 
 case MODE_SNAKE:
 if (gNeedReset) { Snake::msBooted = false; gNeedReset = false; }
 applyMenuLed();
 Snake::run();
 break;
 
 case MODE_PONG:
 if (gNeedReset) { Pong::inMenu = true; gNeedReset = false; }
 applyMenuLed();
 Pong::run();
 break;
 
 case MODE_SPACE:
 if (gNeedReset) { Space::_state = Space::INVADERS_STATE_MENU; Space::resetGame(); Space::initStars(); gNeedReset = false; }
 applyMenuLed();
 Space::run();
 break;
 
 case MODE_ARKANOID:
 if (gNeedReset) { Arkanoid::showMenu = true; gNeedReset = false; }
 applyMenuLed();
 Arkanoid::run();
 break;
 
 case MODE_HOPPER:
 if (gNeedReset) { Hopper::hopInitialized = false; gNeedReset = false; }
 applyMenuLed();
 Hopper::run();
 break;

 case MODE_FLAPPY:
 if (gNeedReset) { Flappy::fbInited = false; gNeedReset = false; }
 applyMenuLed();
 Flappy::run();
 break;
 
 case MODE_CALCULATOR:
 applyMenuLed();
 handleCalculator();
 break;
 
 case MODE_TIMER:
 applyMenuLed();
 handleTimer();
 break;
 
 case MODE_STOPWATCH:
 applyMenuLed();
 handleStopwatch();
 break;
 
 case MODE_BATTERY_INFO:
 applyMenuLed();
 handleBatteryInfo();
 break;
 
 case MODE_FLASHLIGHT:
 applyMenuLed();
 handleFlashlight();
 break;
 
 case MODE_INFORMATION:
 applyMenuLed();
 handleInformation();
 break;
 
 case MODE_FILES:
 applyMenuLed();
 handleFiles();
 break;
 
 case MODE_FILES_VIEW:
 applyMenuLed();
 handleTxtViewer();
 break;
 
 case MODE_CONNECT:
 applyMenuLed();
 handleConnect();
 break;

 case MODE_WIFI:
 applyMenuLed();
 handleWifi();
 break;
#if CFG_USE_TOOLS
 case MODE_TOOLS:
 if(toolMode != TOOL_LED && toolMode != TOOL_LED2) applyMenuLed();
 handleTools();
 break;
#endif
 } // switch(currentMode)
 } // if (!_ssActive)

#if CFG_USE_NEOPIXEL
 strip.show();
#endif
 applyBuiltinLed(); // D2 строго за builtinLedEnabled — завжди
 esp_task_wdt_reset();
 bool inGame = (currentMode==MODE_SNAKE||currentMode==MODE_PONG||
                currentMode==MODE_SPACE||currentMode==MODE_ARKANOID||
                currentMode==MODE_HOPPER);
 if(!inGame) delay(8);
}