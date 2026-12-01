#include <Arduino.h>
#include <U8g2lib.h>
#include <FastLED.h>
#include <EEPROM.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

#define LED_PIN     26
#define VIBRO_PIN   25
#define BAT_ADC     32

#define BTN_LEFT    13
#define BTN_RIGHT   14
#define BTN_UP      15
#define BTN_DOWN    16
#define BTN_A       17
#define BTN_B       18
#define PIN_OLED_SCK    19
#define PIN_OLED_MOSI   23  
#define PIN_OLED_CS     5
#define PIN_OLED_DC     2
#define PIN_OLED_RES    4

const char* ssid = "GameOS +";
const char* password = "12345678";
WebServer server(80);

// Оптимізовано для SPI шину - максимальна швидкість
U8G2_SH1106_128X64_NONAME_F_4W_SW_SPI u8g2(U8G2_R0, PIN_OLED_SCK, PIN_OLED_MOSI, PIN_OLED_CS, PIN_OLED_DC, PIN_OLED_RES);

// Флаг для контролю WiFi - виключено за замовченням для економії енергії
bool wifiEnabled = false;
#define NUM_LEDS 1
CRGB leds[NUM_LEDS];

enum GameMode { 
  MODE_MENU, MODE_GAMES, MODE_SETTINGS, MODE_OTHER, 
  MODE_SNAKE, MODE_PONG, MODE_SPACE, MODE_ARKANOID,
  MODE_CALCULATOR, MODE_TIMER, MODE_STOPWATCH, MODE_BATTERY_INFO, MODE_FLASHLIGHT,
  MODE_FILES, MODE_FILES_VIEW, MODE_CONNECT, MODE_INFORMATION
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
  {"ARKANOID", MODE_ARKANOID}
};
const int gamesListSize = 4;

// Сторінка 1 (4 пункти) + Сторінка 2 (LED COLOR)
const char* settingNames[] = {"BRIGHTNESS", "VIBRATION", "LED ON/OFF", "BATTERY CALIB", "LED COLOR"};
const int settingsSize = 5;
// Кольори LED (індекс 0 = RAINBOW поточний)
const char* ledColorNames[] = {"RAINBOW", "RED", "GREEN", "BLUE", "YELLOW", "WHITE"};
const uint8_t ledColorR[] = {  0, 255,   0,   0, 255, 255};
const uint8_t ledColorG[] = {  0,   0, 255,   0, 255, 255};
const uint8_t ledColorB[] = {  0,   0,   0, 255,   0, 255};
const int ledColorCount = 6;
int ledColorIndex = 0; // 0=RAINBOW (поточний), 1-5 фіксовані кольори
int settingsPage = 0;  // 0=сторінка1, 1=сторінка2(LED COLOR)
// Веб LED стан
int webLedMode = -1;   // -1 = не задано з веб, 0=off, 1-6=кольори
uint32_t webLedColor = 0x000000; // hex колір з веб

const MenuItem otherMenu[] = {
  {"INFORMATION", MODE_INFORMATION},
  {"CALCULATOR", MODE_CALCULATOR},
  {"TIMER", MODE_TIMER},
  {"STOPWATCH", MODE_STOPWATCH},
  {"BATTERY", MODE_BATTERY_INFO},
  {"FLASHLIGHT", MODE_FLASHLIGHT},
  {"FILES", MODE_FILES},
  {"CONNECT", MODE_CONNECT},
};
const int otherSize = 8;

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
const unsigned long MENU_DEBOUNCE = 100;

int displayBrightness = 200;
bool vibrationEnabled = true;
bool ledEnabled = true;

// Калібровка батареї
float batteryCalibration = 1.05;  // Коефіцієнт калібровки
bool inCalibrationMenu = false;

// ================= TXT VIEWER VARIABLES =================
// === TXT VIEWER PROTOTYPES ===
static void txtDrawPageFrom(uint32_t startPos, uint32_t &outNextPos);
static void txtOpenForRead(const char *filename);
String txtViewerLines[128];  // Макс 128 рядків
int txtViewerLineCount = 0;
int txtViewerScroll = 0;
unsigned long txtViewerLastPress = 0;
String txtViewerCurrentFile = "";
const uint8_t TXT_VIEWER_FONT_HEIGHT = 8;   // Реальна висота 5x7 шрифту
const uint8_t TXT_VIEWER_TOP = 11;          // Від топу після header
const uint8_t TXT_VIEWER_BOTTOM = 63;       // До низу (більше місця для тексту)
const uint8_t TXT_VIEWER_LEFT = 2;
const uint8_t TXT_VIEWER_RIGHT = 127;       // Права межа дисплея
const uint8_t TXT_VIEWER_RIGHT_MARGIN = 5;  // Запас від краю
const uint8_t TXT_VIEWER_MAX_WIDTH = (TXT_VIEWER_RIGHT - TXT_VIEWER_RIGHT_MARGIN - TXT_VIEWER_LEFT);  // Автоматичний розрахунок
const uint16_t TXT_VIEWER_LINES_PER_PAGE = 6;  // Рядків на сторінку

// Для зберігання цілого файлу (розділено на рядки)
String txtFileLines[512];   // Макс 512 рядків
int txtFileLinesTotal = 0;
int txtViewerCurrentLine = 0;  // Поточна позиція скролу

// ===== FILES BROWSER (stable cache) =====
static const uint8_t FB_MAX_FILES = 50;
static const uint8_t FB_NAME_LEN  = 32;

static char fbNames[FB_MAX_FILES][FB_NAME_LEN];
static uint8_t fbCount = 0;
static int fbIndex = 0;
static float fbPos = 0;
static bool fbBuilt = false;

static unsigned long fbKeyT = 0;
static unsigned long fbRepeatT = 0;
static int fbRepeatDir = 0;  // -1 up, +1 down, 0 none

// ===== TXT READER (stable paging like microReader) =====
File txtFile;
bool txtFileOpen = false;

// поточна позиція початку сторінки
uint32_t txtPagePos = 0;

// стек позицій для повернення назад (UP)
static const uint16_t TXT_POS_STACK_MAX = 128;
uint32_t txtPosStack[TXT_POS_STACK_MAX];
uint16_t txtPosTop = 0;

unsigned long txtKeyT = 0;

bool btn(uint8_t pin) { 
  return digitalRead(pin) == LOW; 
}

void setLed(CRGB color) {
  // Якщо LED включена, встановлюємо колір
  if (ledEnabled) {
    leds[0] = color;
    FastLED.show();
  } else {
    // Якщо вимкнена, завжди чорна
    leds[0] = CRGB::Black;
    FastLED.show();
  }
}

void vibro(uint16_t ms) {
  // Чекаємо поки вібрація буде включена в налаштуваннях
  unsigned long waitStart = millis();
  while (!vibrationEnabled && millis() - waitStart < 50) {
    delay(10);
  }
  
  // Якщо включена, вібруємо
  if (vibrationEnabled) {
    digitalWrite(VIBRO_PIN, HIGH);
    delay(ms);
    digitalWrite(VIBRO_PIN, LOW);
  }
}

// ================= HELPER FUNCTIONS =================

// Функция для вывода русского/украинского текста через UTF-8
void drawCyrillicText(int x, int y, const char* text) {
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawUTF8(x, y, text);
}

// Оригинальная функция для совместимости
void drawRussianText(int x, int y, const char* text) {
  drawCyrillicText(x, y, text);
}

float readBattery() {
  int raw = analogRead(BAT_ADC);
  float v = (raw * 3.3 / 4095.0 * 2.0) * batteryCalibration;
  return v;
}

void saveSettings() {
  EEPROM.write(0, displayBrightness);
  EEPROM.write(1, vibrationEnabled ? 1 : 0);
  EEPROM.write(2, ledEnabled ? 1 : 0);
  
  // Зберігаємо калібровку батареї як int (помножений на 1000)
  int calibInt = (int)(batteryCalibration * 1000);
  EEPROM.write(3, (calibInt >> 8) & 0xFF);  // Старший байт
  EEPROM.write(4, calibInt & 0xFF);         // Молодший байт
  EEPROM.write(5, (uint8_t)ledColorIndex);  // LED color index
  
  EEPROM.commit();  // Синхронізація одразу
}

void loadSettings() {
  displayBrightness = EEPROM.read(0);
  if(displayBrightness < 50 || displayBrightness > 255) displayBrightness = 200;
  
  // Читаємо з EEPROM, якщо значення 0xFF (порожня), встановлюємо true за замовчуванням
  int vibrationByte = EEPROM.read(1);
  if(vibrationByte == 0xFF) {  // Порожня EEPROM - перший запуск
    vibrationEnabled = true;
    saveSettings();  // Зберігаємо
  } else {
    vibrationEnabled = vibrationByte == 1;
  }
  
  int ledByte = EEPROM.read(2);
  if(ledByte == 0xFF) {  // Порожня EEPROM - перший запуск
    ledEnabled = true;
    saveSettings();  // Зберігаємо
  } else {
    ledEnabled = ledByte == 1;
  }
  
  // Завантажуємо калібровку батареї
  int calibInt = (EEPROM.read(3) << 8) | EEPROM.read(4);
  if(calibInt > 0 && calibInt < 2000) {
    batteryCalibration = calibInt / 1000.0;
  } else {
    batteryCalibration = 1.05;  // Значення за замовчуванням
  }
  
  // Завантажуємо LED color index
  int ledColByte = EEPROM.read(5);
  if(ledColByte >= 0 && ledColByte < 6) {
    ledColorIndex = ledColByte;
  } else {
    ledColorIndex = 0;
  }
}

int getBatteryPercent() {
  float v = readBattery();
  int percent = constrain(map((int)(v * 100), 330, 420, 0, 100), 0, 100);
  return percent;
}

void drawBattery() {
  int percent = getBatteryPercent();
  
  int batteryX = 100;
  int batteryY = 1;
  int batteryW = 15;
  int batteryH = 8;
  int fillW = (percent * (batteryW - 2)) / 100;
  
  u8g2.setDrawColor(1);
  u8g2.drawFrame(batteryX, batteryY, batteryW, batteryH);
  if (fillW > 0) {
    u8g2.drawBox(batteryX + 1, batteryY + 1, fillW, batteryH - 2);
  }
}

void drawBatteryBottom() {
  // Батарейка внизу екрана для text viewer (не заходить на題top)
  int percent = getBatteryPercent();
  
  int batteryX = 100;
  int batteryY = 57;  // Внизу, над навігацією
  int batteryW = 15;
  int batteryH = 6;
  int fillW = (percent * (batteryW - 2)) / 100;
  
  u8g2.setDrawColor(1);
  u8g2.drawFrame(batteryX, batteryY, batteryW, batteryH);
  if (fillW > 0) {
    u8g2.drawBox(batteryX + 1, batteryY + 1, fillW, batteryH - 2);
  }
}

bool checkExit() {
  if (digitalRead(BTN_A) == LOW && digitalRead(BTN_B) == LOW) {
    if (vibrationEnabled) {
      digitalWrite(VIBRO_PIN, HIGH);
      delay(150);
      digitalWrite(VIBRO_PIN, LOW);
    }
    setLed(CRGB::Orange);
    delay(100);
    setLed(CRGB::Black);
    while(digitalRead(BTN_A) == LOW || digitalRead(BTN_B) == LOW) { 
      delay(10); 
    }
    currentMode = MODE_MENU;
    mainMenuIndex = 0;
    mainMenuPos = 0;
    gamesMenuIndex = 0;
    gamesMenuPos = 0;
    settingsMenuIndex = 0;
    settingsMenuPos = 0;
    otherMenuIndex = 0;
    otherMenuPos = 0;
    return true;
  }
  return false;
}



// GameOS Logo XBM - ЗБІЛЬШЕНА версія (128x64)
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
  unsigned long intro_start = millis();
  bool skipped = false;
  
  // ===== СПРОЩЕНО: ТІЛЬКИ ФАЗА 2: ФОТО З GameOS ЛОГОТИПОМ =====
  u8g2.clearBuffer();
  u8g2.setDrawColor(1);
  u8g2.drawBox(0, 0, 128, 64);  // БІЛИЙ фон
  
  // ФОТО з GameOS надписью
  u8g2.drawXBM(0, 0, 128, 64, gameosLogoBitmap);
  
  u8g2.sendBuffer();
  delay(1500);
  
  // ===== ПЛАВНЕ ЗАТУХАННЯ (FADE OUT) НА МЕНЮ =====
  unsigned long fadeStart = millis();
  const unsigned long fadeDuration = 1000;  // 800ms на затухання
  
  while(millis() - fadeStart < fadeDuration && !skipped) {
    u8g2.clearBuffer();
    u8g2.setDrawColor(1);
    
    // Малюємо логотип з прозоростю (імітація через пунктиру)
    u8g2.drawXBM(0, 0, 128, 64, gameosLogoBitmap);
    
    // Обчислюємо прогрес затухання (0.0 - 1.0)
    float fadeProgress = (float)(millis() - fadeStart) / fadeDuration;
    int fadeAlpha = (int)(255 * (1.0 - fadeProgress));  // Від 255 до 0
    
    // Малюємо випадкові білі пікселі для затухання (шумовий ефект)
    u8g2.setDrawColor(1);
    int pixelCount = (2000 * fadeProgress);  // Максимум 200 пікселів
    for(int i = 0; i < pixelCount; i++) {
      int x = random(128);
      int y = random(64);
      u8g2.drawPixel(x, y);
    }
    
    u8g2.sendBuffer();
    if(btn(BTN_A)) { skipped = true; }
    delay(5);
  }
  
  u8g2.clearBuffer();
  u8g2.setDrawColor(1);
  u8g2.sendBuffer();
  
  // Встановлюємо режим на головне меню після intro
  currentMode = MODE_MENU;
}

void drawMainMenu() {
  u8g2.clearBuffer();
  drawBattery();
  
  u8g2.setFont(u8g2_font_ncenB10_tf);
  u8g2.drawStr(22, 18, "GameOS +");  // Змінено з 10 на 18
  
  u8g2.setFont(u8g2_font_5x7_tf);
  
  mainMenuPos += (mainMenuIndex - mainMenuPos) * 0.5;
  
  for(int i = 0; i < mainMenuSize; i++) {
    int y = 32 + i * 15;  // Змінено з 26 на 32 щоб GameOS не накладався
    u8g2.drawStr(18, y, mainMenu[i].name);
  }
  
  int cursorY = 32 + (int)(mainMenuPos * 15);
  u8g2.drawRFrame(7, cursorY - 8, 110, 10, 3);
  
  u8g2.sendBuffer();
}

void drawGamesList() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(48, 8, "GAMES");
  u8g2.drawHLine(0, 12, 128);
  
  gamesMenuPos += (gamesMenuIndex - gamesMenuPos) * 0.5;
  
  int itemsPerPage = 4;
  int pageStart = (gamesMenuIndex / itemsPerPage) * itemsPerPage;
  int pageEnd = min(pageStart + itemsPerPage, gamesListSize);
  
  for(int i = pageStart; i < pageEnd; i++) {
    int displayIndex = i - pageStart;
    int y = 22 + displayIndex * 12;
    u8g2.drawStr(18, y, gamesList[i].name);
  }
  
  int relativeY = 22 + (int)((gamesMenuPos - pageStart) * 12);
  u8g2.drawRFrame(7, relativeY - 8, 110, 11, 3);
  
  drawBattery();
  u8g2.sendBuffer();
}

void drawSettings() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  
  if(settingsPage == 0) {
    // === СТОРІНКА 1: BRIGHTNESS, VIBRATION, LED ON/OFF, BATTERY CALIB ===
    u8g2.drawStr(40, 8, "SETTINGS 1/2");
    u8g2.drawHLine(0, 10, 128);
    
    settingsMenuPos += (settingsMenuIndex - settingsMenuPos) * 0.5;
    
    // Показуємо перші 4 пункти
    for(int i = 0; i < 4; i++) {
      int y = 22 + i * 11;
      u8g2.drawStr(8, y, settingNames[i]);
      
      if(i == 0) {
        char buf[4];
        sprintf(buf, "%d", displayBrightness);
        u8g2.drawStr(100, y, buf);
      } else if(i == 1) {
        u8g2.drawStr(100, y, vibrationEnabled ? "ON" : "OFF");
      } else if(i == 2) {
        u8g2.drawStr(100, y, ledEnabled ? "ON" : "OFF");
      }
    }
    
    // Стрілка вниз - є ще сторінка
    u8g2.drawStr(115, 63, "v>");
    
    int cursorY = 22 + (int)(settingsMenuPos * 11);
    u8g2.drawRFrame(3, cursorY - 8, 108, 10, 3);
    
  } else {
    // === СТОРІНКА 2: LED COLOR ===
    u8g2.drawStr(40, 8, "SETTINGS 2/2");
    u8g2.drawHLine(0, 10, 128);
    
    u8g2.drawStr(5, 22, "LED COLOR:");
    
    // Показуємо поточний вибраний колір по центру
    // Стрілка вліво
    u8g2.drawStr(5, 40, "<");
    
    // Назва кольору по центру
    const char* colorName = ledColorNames[ledColorIndex];
    int nameW = u8g2.getUTF8Width(colorName);
    u8g2.drawStr((128 - nameW) / 2, 40, colorName);
    
    // Стрілка вправо
    u8g2.drawStr(120, 40, ">");
    
    // Показуємо всі 6 кольорів як маленькі квадрати-індикатори
    for(int i = 0; i < ledColorCount; i++) {
      int x = 10 + i * 18;
      int y = 50;
      if(i == ledColorIndex) {
        u8g2.drawBox(x, y, 12, 8);   // виділений - заповнений
      } else {
        u8g2.drawFrame(x, y, 12, 8); // інші - контур
      }
    }
    
    // Підказки
    u8g2.drawStr(5, 63, "</>:color  UP:back");
  }
  
  drawBattery();
  u8g2.sendBuffer();
}

void drawOther() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(48, 8, "OTHER");
  u8g2.drawHLine(0, 12, 128);
  
  otherMenuPos += (otherMenuIndex - otherMenuPos) * 0.5;  // Анімація курсора
  
  int itemsPerPage = 4;
  int pageStart = (otherMenuIndex / itemsPerPage) * itemsPerPage;
  int pageEnd = min(pageStart + itemsPerPage, otherSize);
  
  for(int i = pageStart; i < pageEnd; i++) {
    int displayIndex = i - pageStart;
    int y = 22 + displayIndex * 13;  // Проміжки між функціями (13 замість 11)
    u8g2.drawStr(18, y, otherMenu[i].name);
  }
  
  // Плавний курсор з використанням otherMenuPos замість otherMenuIndex
  float relativePos = otherMenuPos - pageStart;
  int relativeY = 22 + (int)(relativePos * 13);
  u8g2.drawRFrame(7, relativeY - 8, 110, 11, 3);
  
  drawBattery();
  u8g2.sendBuffer();
}

void handleMainMenu() {
  unsigned long currentTime = millis();
  
  if(btn(BTN_UP) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
    mainMenuIndex = (mainMenuIndex - 1 + mainMenuSize) % mainMenuSize;
    vibro(25);
    lastMenuPress = currentTime;
  }
  if(btn(BTN_DOWN) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
    mainMenuIndex = (mainMenuIndex + 1) % mainMenuSize;
    vibro(25);
    lastMenuPress = currentTime;
  }
  if(btn(BTN_A)) {
    currentMode = mainMenu[mainMenuIndex].mode;
    vibro(60);
    delay(100);
  }
  
  drawMainMenu();
}

void handleGamesMenu() {
  unsigned long currentTime = millis();
  
  if(btn(BTN_UP) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
    gamesMenuIndex = (gamesMenuIndex - 1 + gamesListSize) % gamesListSize;
    vibro(25);
    lastMenuPress = currentTime;
  }
  if(btn(BTN_DOWN) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
    gamesMenuIndex = (gamesMenuIndex + 1) % gamesListSize;
    vibro(25);
    lastMenuPress = currentTime;
  }
  if(btn(BTN_A)) {
    currentMode = gamesList[gamesMenuIndex].mode;
    vibro(60);
    delay(100);
  }
  if(btn(BTN_B)) {
    currentMode = MODE_MENU;
    gamesMenuIndex = 0;
    gamesMenuPos = 0;
    vibro(40);
    delay(100);
  }
  
  drawGamesList();
}

void handleSettings() {
  unsigned long currentTime = millis();
  
  if(settingsPage == 0) {
    // === СТОРІНКА 1: 4 пункти (як Other - DOWN з останнього йде на стор.2) ===
    if(btn(BTN_UP) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      if(settingsMenuIndex == 0) {
        // З першого пункту UP — нікуди (або wrap на останній)
        settingsMenuIndex = 3;
      } else {
        settingsMenuIndex--;
      }
      vibro(25);
      lastMenuPress = currentTime;
    }
    if(btn(BTN_DOWN) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      if(settingsMenuIndex == 3) {
        // З останнього пункту DOWN — переходимо на сторінку 2 (як Other)
        settingsPage = 1;
        vibro(30);
      } else {
        settingsMenuIndex++;
        vibro(25);
      }
      lastMenuPress = currentTime;
    }
    
    if(btn(BTN_RIGHT) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      if(settingsMenuIndex == 0) {
        displayBrightness = min(255, displayBrightness + 5);
        u8g2.setContrast(displayBrightness);
        saveSettings(); vibro(20);
      } else if(settingsMenuIndex == 1) {
        vibrationEnabled = true;
        saveSettings(); vibro(20);
      } else if(settingsMenuIndex == 2) {
        ledEnabled = true;
        saveSettings(); vibro(20);
      }
      lastMenuPress = currentTime;
      delay(80);
    }
    if(btn(BTN_LEFT) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      if(settingsMenuIndex == 0) {
        displayBrightness = max(50, displayBrightness - 5);
        u8g2.setContrast(displayBrightness);
        saveSettings(); vibro(20);
      } else if(settingsMenuIndex == 1) {
        vibrationEnabled = false;
        saveSettings(); vibro(20);
      } else if(settingsMenuIndex == 2) {
        ledEnabled = false;
        setLed(CRGB::Black);
        saveSettings(); vibro(20);
      }
      lastMenuPress = currentTime;
      delay(80);
    }
    
    if(btn(BTN_A) && currentTime - lastMenuPress > 200) {
      if(settingsMenuIndex == 1) {
        vibrationEnabled = !vibrationEnabled;
        saveSettings(); vibro(30);
      } else if(settingsMenuIndex == 2) {
        ledEnabled = !ledEnabled;
        if(!ledEnabled) setLed(CRGB::Black);
        saveSettings(); vibro(30);
      } else if(settingsMenuIndex == 3) {
        // Калібровка батареї
        inCalibrationMenu = true;
        vibro(40);
        delay(200);
        
        while(inCalibrationMenu) {
          u8g2.clearBuffer();
          u8g2.setFont(u8g2_font_5x7_tf);
          u8g2.drawStr(2, 8, "BATTERY CALIB.");
          u8g2.drawHLine(0, 10, 128);
          u8g2.drawStr(2, 22, "1. Fully charge");
          u8g2.drawStr(2, 32, "   battery");
          u8g2.drawStr(2, 42, "2. Press A");
          float voltage = readBattery();
          u8g2.setCursor(2, 55);
          u8g2.print("Now: ");
          u8g2.print(voltage, 2);
          u8g2.print("V");
          drawBattery();
          u8g2.sendBuffer();
          
          if(btn(BTN_A)) {
            float currentVoltage = readBattery();
            float targetVoltage = 4.24;
            if(currentVoltage > 0.1) {
              batteryCalibration = batteryCalibration * (targetVoltage / currentVoltage);
              batteryCalibration = constrain(batteryCalibration, 0.8, 1.3);
              saveSettings();
              vibro(100);
              u8g2.clearBuffer();
              u8g2.setFont(u8g2_font_5x7_tf);
              u8g2.drawStr(30, 25, "Calibrated!");
              u8g2.setCursor(20, 40);
              u8g2.print("New: ");
              u8g2.print(readBattery(), 2);
              u8g2.print("V");
              u8g2.sendBuffer();
              delay(2000);
            }
            inCalibrationMenu = false;
          }
          if(btn(BTN_B)) {
            inCalibrationMenu = false;
            vibro(40);
            delay(200);
          }
          delay(10);
        }
      }
      lastMenuPress = currentTime;
      delay(150);
    }
    
    if(btn(BTN_B) && currentTime - lastMenuPress > 150) {
      currentMode = MODE_MENU;
      settingsPage = 0;
      settingsMenuIndex = 0;
      settingsMenuPos = 0;
      vibro(40);
      delay(100);
    }
    
  } else {
    // === СТОРІНКА 2: LED COLOR ===
    // UP з початку → назад на сторінку 1 (як Other навпаки)
    if(btn(BTN_UP) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      settingsPage = 0;
      settingsMenuIndex = 3;  // повертаємось на останній пункт стор.1
      vibro(25);
      lastMenuPress = currentTime;
    }
    if(btn(BTN_LEFT) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      ledColorIndex = (ledColorIndex - 1 + ledColorCount) % ledColorCount;
      webLedMode = -1;
      saveSettings();
      vibro(20);
      lastMenuPress = currentTime;
      delay(80);
    }
    if(btn(BTN_RIGHT) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
      ledColorIndex = (ledColorIndex + 1) % ledColorCount;
      webLedMode = -1;
      saveSettings();
      vibro(20);
      lastMenuPress = currentTime;
      delay(80);
    }
    if(btn(BTN_B) && currentTime - lastMenuPress > 150) {
      // B зі сторінки 2 → виходить у головне меню
      currentMode = MODE_MENU;
      settingsPage = 0;
      settingsMenuIndex = 0;
      settingsMenuPos = 0;
      vibro(40);
      delay(100);
    }
  }
  
  drawSettings();
}

void handleOther() {
  unsigned long currentTime = millis();
  
  if(btn(BTN_UP) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
    otherMenuIndex = (otherMenuIndex - 1 + otherSize) % otherSize;
    vibro(25);
    lastMenuPress = currentTime;
  }
  if(btn(BTN_DOWN) && currentTime - lastMenuPress > MENU_DEBOUNCE) {
    otherMenuIndex = (otherMenuIndex + 1) % otherSize;
    vibro(25);
    lastMenuPress = currentTime;
  }
  if(btn(BTN_A)) {
    currentMode = otherMenu[otherMenuIndex].mode;
    vibro(60);
    delay(100);
  }
  if(btn(BTN_B)) {
    currentMode = MODE_MENU;
    otherMenuIndex = 0;
    otherMenuPos = 0;
    setLed(CRGB::Black);
    FastLED.show();
    vibro(40);
    delay(100);
  }
  
  drawOther();
}

// ================= CALCULATOR WITH COMPACT KEYBOARD =================

void handleCalculator() {
  // Вихід по A+B
  if(checkExit()) {
    currentMode = MODE_OTHER;
    otherMenuIndex = 1;
    otherMenuPos = 0;
    vibro(40);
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
  
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(35, 8, "CALCULATOR");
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
  
  // Видалено лишню кому зліва
  
  int cursorDrawX = startX + cursorX * (keyW + gapX);
  int cursorDrawY = startY + cursorY * (keyH + gapY);
  u8g2.drawRFrame(cursorDrawX - 1, cursorDrawY - 1, keyW + 2, keyH + 2, 2);
  
  if(btn(BTN_LEFT) && cursorX > 0) {
    cursorX--;
    delay(150);
  }
  if(btn(BTN_RIGHT) && cursorX < 3) {
    cursorX++;
    delay(150);
  }
  if(btn(BTN_UP) && cursorY > 0) {
    cursorY--;
    delay(150);
  }
  if(btn(BTN_DOWN) && cursorY < 3) {
    cursorY++;
    delay(150);
  }
  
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
    }
    else if(keyIndex == 12) { 
      display = 0; 
      num1 = 0; 
      num2 = 0; 
      operation = 0; 
      afterDecimal = false; 
      decimalPlace = 0.1; 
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
      // КОМА - включа/вимкна дробову частину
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
    }
    
    delay(150);
  }
  
  // BTN_B = дорівнює (=)
  if(btn(BTN_B)) {
    num2 = display;
    if(operation == '+') display = num1 + num2;
    else if(operation == '-') display = num1 - num2;
    else if(operation == '*') display = num1 * num2;
    else if(operation == '/') display = (num2 != 0) ? num1 / num2 : 0;
    operation = 0;  // Скидаємо операцію
    afterDecimal = false;
    decimalPlace = 0.1;
    vibro(30);
    delay(150);
  }
  
  drawBattery();
  u8g2.sendBuffer();
}

// ================= BATTERY INFO =================

void handleBatteryInfo() {
  if(checkExit()) return;
  
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(28, 8, "BATTERY INFO");
  u8g2.drawHLine(0, 10, 128);
  
  float voltage = readBattery();
  int percent = getBatteryPercent();
  
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.setCursor(10, 28);
  u8g2.print("Voltage:");
  u8g2.setCursor(75, 28);
  u8g2.print(voltage, 2);
  u8g2.print("V");
  
  u8g2.setCursor(10, 43);
  u8g2.print("Level:");
  u8g2.setCursor(75, 43);
  u8g2.print(percent);
  u8g2.print("%");
  
  int barW = (percent * 90) / 100;
  u8g2.drawFrame(10, 52, 90, 7);
  u8g2.drawBox(10, 52, barW, 7);
  
  drawBattery();
  u8g2.sendBuffer();
  
  if(btn(BTN_B)) {
    currentMode = MODE_OTHER;
    otherMenuIndex = 4;
    otherMenuPos = 0;
    vibro(40);
    delay(200);
  }
}

// ================= TIMER =================

void handleTimer() {
  if(checkExit()) return;
  
  static unsigned long timerDuration = 0;
  static unsigned long timerStart = 0;
  static bool timerRunning = false;
  static int timerMinutes = 1;
  static int timerSeconds = 0;
  static int selectMode = 0; // 0 = minutes, 1 = seconds
  
  if(!timerRunning) {
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(48, 8, "TIMER");
    u8g2.drawHLine(0, 10, 128);
    
    u8g2.setFont(u8g2_font_ncenB14_tf);
    char buf[20];
    sprintf(buf, "%02d:%02d", timerMinutes, timerSeconds);
    u8g2.drawStr(40, 35, buf);
    
    u8g2.setFont(u8g2_font_5x7_tf);
    
    if(selectMode == 0) {
      u8g2.drawStr(20, 48, "MIN:");
      u8g2.drawStr(20, 58, "UP/DN, RIGHT");
    } else {
      u8g2.drawStr(20, 48, "SEC:");
      u8g2.drawStr(20, 58, "UP/DN, LEFT");
    }
    
    if(btn(BTN_UP)) {
      if(selectMode == 0) {
        timerMinutes = min(99, timerMinutes + 1);
      } else {
        timerSeconds = min(59, timerSeconds + 1);
      }
      delay(150);
    }
    if(btn(BTN_DOWN)) {
      if(selectMode == 0) {
        timerMinutes = max(0, timerMinutes - 1);
      } else {
        timerSeconds = max(0, timerSeconds - 1);
      }
      delay(150);
    }
    if(btn(BTN_LEFT)) {
      selectMode = 0;
      delay(150);
    }
    if(btn(BTN_RIGHT)) {
      selectMode = 1;
      delay(150);
    }
    if(btn(BTN_A)) {
      timerDuration = (timerMinutes * 60 + timerSeconds) * 1000;
      timerStart = millis();
      timerRunning = true;
      vibro(60);
    }
    if(btn(BTN_B)) {
      currentMode = MODE_OTHER;
      otherMenuIndex = 2;
      otherMenuPos = 0;
      vibro(40);
      delay(100);
    }
  } else {
    unsigned long elapsed = millis() - timerStart;
    unsigned long remaining = (timerDuration > elapsed) ? timerDuration - elapsed : 0;
    
    int mins = remaining / 60000;
    int secs = (remaining % 60000) / 1000;
    
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_ncenB14_tf);
    char buf[20];
    sprintf(buf, "%02d:%02d", mins, secs);
    u8g2.drawStr(40, 35, buf);
    
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(20, 55, "B: Stop");
    
    if(remaining == 0) {
      // Мигання дисплею, світлодіода та вібрація
      for(int i = 0; i < 6; i++) {
        u8g2.setContrast(0);
        setLed(CRGB::Red);
        if(vibrationEnabled) digitalWrite(VIBRO_PIN, HIGH);
        delay(200);
        u8g2.setContrast(displayBrightness);
        setLed(CRGB::Black);
        if(vibrationEnabled) digitalWrite(VIBRO_PIN, LOW);
        delay(200);
      }
      timerRunning = false;
    }
    
    if(btn(BTN_B)) {
      timerRunning = false;
      vibro(40);
      delay(100);
    }
  }
  
  drawBattery();
  u8g2.sendBuffer();
}

// ================= STOPWATCH =================

void handleStopwatch() {
  if(checkExit()) return;
  
  static unsigned long stopwatchStart = 0;
  static bool stopwatchRunning = false;
  static unsigned long stopwatchPaused = 0;
  
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(42, 8, "STOPWATCH");
  u8g2.drawHLine(0, 10, 128);
  
  unsigned long elapsed = 0;
  if(stopwatchRunning) {
    elapsed = millis() - stopwatchStart + stopwatchPaused;
  } else {
    elapsed = stopwatchPaused;
  }
  
  int mins = elapsed / 60000;
  int secs = (elapsed % 60000) / 1000;
  int millis_part = (elapsed % 1000) / 10;
  
  u8g2.setFont(u8g2_font_ncenB14_tf);
  char buf[20];
  sprintf(buf, "%02d:%02d.%02d", mins, secs, millis_part);
  u8g2.drawStr(25, 35, buf);
  
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(15, 50, stopwatchRunning ? "A: Pause" : "A: Start");
  u8g2.drawStr(15, 60, "LEFT: Reset  B: Back");
  
  unsigned long swNow = millis();
  static unsigned long swLastPress = 0;
  if(btn(BTN_A) && swNow - swLastPress > 100) {
    if(stopwatchRunning) {
      // ПАУЗА - миттєво без затримки
      stopwatchPaused = elapsed;
      stopwatchRunning = false;
    } else {
      stopwatchStart = millis();
      stopwatchRunning = true;
    }
    vibro(40);
    swLastPress = swNow;
    // НЕ блокуємо delay(200)
  }
  if(btn(BTN_LEFT)) {
    stopwatchRunning = false;
    stopwatchPaused = 0;
    stopwatchStart = 0;
    vibro(40);
    delay(200);
  }
  if(btn(BTN_B)) {
    currentMode = MODE_OTHER;
    otherMenuIndex = 3;
    otherMenuPos = 0;
    stopwatchRunning = false;
    stopwatchPaused = 0;
    vibro(40);
    delay(100);
  }
  
  drawBattery();
  u8g2.sendBuffer();
}

// ================= SNAKE GAME =================
namespace Snake {
  #define SNAKE_TILE_SIZE 8
  #define SNAKE_FIELD_WIDTH (128 / SNAKE_TILE_SIZE)
  #define SNAKE_FIELD_HEIGHT (64 / SNAKE_TILE_SIZE)

  #define SNAKE_DIR_UP 0
  #define SNAKE_DIR_RIGHT 1
  #define SNAKE_DIR_DOWN 2
  #define SNAKE_DIR_LEFT 3

  #define INITIAL_SNAKE_LENGTH 4
  #define INITIAL_SNAKE_X 5
  #define INITIAL_SNAKE_Y 4
  #define INITIAL_SNAKE_DIR SNAKE_DIR_RIGHT

  const int8_t DX[] = {0, 1, 0, -1};
  const int8_t DY[] = {-1, 0, 1, 0};

  const uint8_t SNAKE_BODY[] PROGMEM = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF
  };

  const uint8_t SNAKE_HEAD_SPRITES[] PROGMEM = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF
  };

  const uint8_t SNAKE_TAIL_SPRITES[] PROGMEM = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF
  };

  const uint8_t SNAKE_FOOD_SPRITES[] PROGMEM = {
    0x00, 0x00, 0x18, 0x3C, 0x3C, 0x18, 0x00, 0x00,
    0x00, 0x18, 0x3C, 0x7E, 0x7E, 0x3C, 0x18, 0x00,
    0x3C, 0x7E, 0xFF, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C
  };

  int8_t field[SNAKE_FIELD_WIDTH * SNAKE_FIELD_HEIGHT];
  uint8_t snake_head_x, snake_head_y, snake_tail_x, snake_tail_y;
  uint8_t snake_dir = 0;
  uint8_t snake_growth = 0;
  uint8_t food_x, food_y;
  bool isGameStarted = false;
  unsigned long lastUpdate = 0;
  bool gameOver = false;
  int speedDelay = 220;
  int score = 0;

  int getFieldIndex(uint8_t x, uint8_t y) {
    return y * SNAKE_FIELD_WIDTH + x;
  }
  
  void drawSprite(uint8_t x, uint8_t y, const uint8_t* spriteArray, uint8_t index) {
    u8g2.drawXBMP(x * SNAKE_TILE_SIZE, y * SNAKE_TILE_SIZE, SNAKE_TILE_SIZE, SNAKE_TILE_SIZE, &spriteArray[index * SNAKE_TILE_SIZE]);
  }
  
  void spawnFood() {
    uint8_t x, y;
    do { x = random(SNAKE_FIELD_WIDTH); y = random(SNAKE_FIELD_HEIGHT); } while (field[getFieldIndex(x, y)] != -1);
    food_x = x; food_y = y;
  }

  void init() {
    memset(field, -1, sizeof(field));
    snake_head_x = INITIAL_SNAKE_X; snake_head_y = INITIAL_SNAKE_Y;
    snake_dir = INITIAL_SNAKE_DIR;
    snake_growth = 0;
    gameOver = false; isGameStarted = true;
    speedDelay = 220;
    score = 0;
    setLed(CRGB::Green);

    uint8_t px = INITIAL_SNAKE_X; uint8_t py = INITIAL_SNAKE_Y;
    for (uint8_t i = 0; i < INITIAL_SNAKE_LENGTH; ++i) {
      field[getFieldIndex(px, py)] = INITIAL_SNAKE_DIR;
      px -= DX[INITIAL_SNAKE_DIR]; py -= DY[INITIAL_SNAKE_DIR];
    }
    snake_tail_x = px + DX[INITIAL_SNAKE_DIR];
    snake_tail_y = py + DY[INITIAL_SNAKE_DIR];
    spawnFood();
  }

  int8_t getInDir(uint8_t x, uint8_t y) {
    for (int d = 0; d < 4; d++) {
      int nx = (x - DX[d] + SNAKE_FIELD_WIDTH) % SNAKE_FIELD_WIDTH;
      int ny = (y - DY[d] + SNAKE_FIELD_HEIGHT) % SNAKE_FIELD_HEIGHT;
      if (field[getFieldIndex(nx, ny)] == d) return d;
    }
    return -1;
  }

  void drawSnakeBody(uint8_t x, uint8_t y, int8_t outDir) {
    int8_t inDir = getInDir(x, y);
    if (inDir == -1) inDir = outDir;
    uint8_t spriteIdx = 0;

    if (inDir == outDir) {
      if (outDir == SNAKE_DIR_LEFT || outDir == SNAKE_DIR_RIGHT) spriteIdx = 1; 
      else spriteIdx = 2;
    } else {
      if ((inDir == SNAKE_DIR_UP && outDir == SNAKE_DIR_RIGHT) || (inDir == SNAKE_DIR_LEFT && outDir == SNAKE_DIR_DOWN)) spriteIdx = 4;
      else if ((inDir == SNAKE_DIR_DOWN && outDir == SNAKE_DIR_RIGHT) || (inDir == SNAKE_DIR_LEFT && outDir == SNAKE_DIR_UP)) spriteIdx = 2;
      else if ((inDir == SNAKE_DIR_UP && outDir == SNAKE_DIR_LEFT) || (inDir == SNAKE_DIR_RIGHT && outDir == SNAKE_DIR_DOWN)) spriteIdx = 5;
      else if ((inDir == SNAKE_DIR_DOWN && outDir == SNAKE_DIR_LEFT) || (inDir == SNAKE_DIR_RIGHT && outDir == SNAKE_DIR_UP)) spriteIdx = 3;
    }
    drawSprite(x, y, SNAKE_BODY, spriteIdx);
  }

  void run() {
    if(checkExit()) {
      currentMode = MODE_MENU;
      return;
    }

    if (!isGameStarted) {
      u8g2.clearBuffer();
      u8g2.setFont(u8g2_font_5x7_tf);
      if(gameOver) {
        setLed(CRGB::Red);
        u8g2.drawStr(38, 20, "GAME OVER");
        u8g2.setCursor(30, 35);
        u8g2.print("Score: ");
        u8g2.print(score);
        u8g2.drawStr(30, 50, "A: RETRY");
      } else {
        init(); 
      }
      if(btn(BTN_A)) init();
      drawBattery();
      u8g2.sendBuffer();
      return;
    } else {
      setLed(CRGB::Black);
    }

    if (snake_dir != SNAKE_DIR_DOWN && btn(BTN_UP)) snake_dir = SNAKE_DIR_UP;
    else if (snake_dir != SNAKE_DIR_LEFT && btn(BTN_RIGHT)) snake_dir = SNAKE_DIR_RIGHT;
    else if (snake_dir != SNAKE_DIR_UP && btn(BTN_DOWN)) snake_dir = SNAKE_DIR_DOWN;
    else if (snake_dir != SNAKE_DIR_RIGHT && btn(BTN_LEFT)) snake_dir = SNAKE_DIR_LEFT;

    if (millis() - lastUpdate > speedDelay) { 
      lastUpdate = millis();

      if (snake_growth == 0) {
        int tail_idx = getFieldIndex(snake_tail_x, snake_tail_y);
        int8_t tail_dir = field[tail_idx];
        field[tail_idx] = -1;
        snake_tail_x = (snake_tail_x + DX[tail_dir] + SNAKE_FIELD_WIDTH) % SNAKE_FIELD_WIDTH;
        snake_tail_y = (snake_tail_y + DY[tail_dir] + SNAKE_FIELD_HEIGHT) % SNAKE_FIELD_HEIGHT;
      } else { --snake_growth; }

      field[getFieldIndex(snake_head_x, snake_head_y)] = snake_dir;
      int8_t new_head_x = (snake_head_x + DX[snake_dir] + SNAKE_FIELD_WIDTH) % SNAKE_FIELD_WIDTH;
      int8_t new_head_y = (snake_head_y + DY[snake_dir] + SNAKE_FIELD_HEIGHT) % SNAKE_FIELD_HEIGHT;

      if (field[getFieldIndex(new_head_x, new_head_y)] != -1) {
        isGameStarted = false; gameOver = true; vibro(200); return;
      }
      snake_head_x = new_head_x; snake_head_y = new_head_y;
      field[getFieldIndex(snake_head_x, snake_head_y)] = snake_dir;

      if (snake_head_x == food_x && snake_head_y == food_y) {
        snake_growth += 1; 
        score += 1;
        vibro(50); 
        spawnFood();
        setLed(CRGB::Yellow);
      }
    }

    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.setCursor(2, 7);
    u8g2.print("Score:");
    u8g2.print(score);
    
    drawSprite(food_x, food_y, SNAKE_FOOD_SPRITES, 0);
    for(int y=0; y<SNAKE_FIELD_HEIGHT; y++) {
      for(int x=0; x<SNAKE_FIELD_WIDTH; x++) {
        int idx = getFieldIndex(x, y); int dir = field[idx];
        if (dir != -1) {
          if (x == snake_head_x && y == snake_head_y) drawSprite(x, y, SNAKE_HEAD_SPRITES, dir);
          else if (x == snake_tail_x && y == snake_tail_y && snake_growth == 0) drawSprite(x, y, SNAKE_TAIL_SPRITES, dir);
          else drawSnakeBody(x, y, dir);
        }
      }
    }
    drawBattery();
    u8g2.sendBuffer();
  }
}

// ================= PONG GAME =================
namespace Pong {
  int ballX, ballY, vX, vY;
  int p1Y, p2Y, s1, s2;
  bool isTwoPlayers, inMenu = true;
  bool aiWillMiss = false;  // Чи бот вирішив промахнутися
  int lastBallDirection = 0;  // Напрямок м'яча (-1 = вліво, 1 = вправо)
  #define SUB 4
  #define RH 16

  void init(bool duo) {
    isTwoPlayers = duo; 
    s1 = 0; 
    s2 = 0;
    p1Y = 24; 
    p2Y = 24;
    ballX = 64 * SUB; 
    ballY = 32 * SUB;
    vX = 2 * SUB + 3;  // Чуть чуть швидше
    vY = 1 * SUB + 2;  // Чуть чуть швидше
    if(random(2)) vX = -vX;
    aiWillMiss = false;
    lastBallDirection = 0;
    inMenu = false;
    setLed(CRGB::Blue);
  }

  void run() {
    if(checkExit()) {
      currentMode = MODE_MENU;
      inMenu = true;
      return;
    }

    if(inMenu) {
      u8g2.clearBuffer();
      
      // Заголовок
      u8g2.setFont(u8g2_font_ncenB10_tf);
      u8g2.drawStr(30, 12, "PONG");
      u8g2.drawHLine(0, 14, 128);
      
      u8g2.setFont(u8g2_font_5x7_tf);
      
      // Опція 1 гравець
      u8g2.drawRFrame(10, 20, 108, 14, 3);
      u8g2.drawStr(30, 30, "A: 1 PLAYER (vs AI)");
      
      // Опція 2 гравці
      u8g2.drawRFrame(10, 38, 108, 14, 3);
      u8g2.drawStr(22, 48, "DOWN: 2 PLAYERS (local)");
      
      // Підказка виходу
      u8g2.drawStr(20, 62, "B: Back to menu");
      
      drawBattery();
      u8g2.sendBuffer();
      
      if(btn(BTN_A)) {
        init(false);
        vibro(50); delay(150);
      }
      if(btn(BTN_DOWN)) {
        init(true);
        vibro(50); delay(150);
      }
      if(btn(BTN_B)) {
        currentMode = MODE_MENU;
        inMenu = true;
        vibro(40); delay(100);
      }
      return;
    }

    if(btn(BTN_UP)) p1Y -= 2; 
    if(btn(BTN_DOWN)) p1Y += 2;
    p1Y = constrain(p1Y, 0, 64 - RH);

    if(isTwoPlayers) {
      if(btn(BTN_A)) p2Y += 2; 
      if(btn(BTN_B)) p2Y -= 2;
    } else {
      // Визначаємо напрямок м'яча
      int currentDirection = (vX > 0) ? 1 : -1;
      
      // Якщо м'яч змінив напрямок на правий (до бота), приймаємо рішення
      if(currentDirection == 1 && lastBallDirection != 1) {
        aiWillMiss = (random(100) < 18);  // 18% шанс промахування
      }
      lastBallDirection = currentDirection;
      
      // Бот ЗАВЖДИ рухається
      if(!aiWillMiss) {
        // Нормально слідує за мячиком
        int target = (ballY / SUB) - RH / 2;
        if(p2Y < target) p2Y += 2; 
        if(p2Y > target) p2Y -= 2;
      } else {
        // Коли вирішив промахнутися ЕЩЕ ДО прильоту мячика
        // Їде в ІНШУ сторону (неправильно передбачає позицію)
        int wrongTarget = (ballY / SUB) + 20;  // Прогнозує неправильно!
        if(p2Y < wrongTarget) p2Y += 2; 
        if(p2Y > wrongTarget) p2Y -= 2;
        
        // Потім коли мяч уже близько, він пробує визвавити але запізнюється
        // Це відбувається автоматично тому що неправильно їхав
      }
    }
    p2Y = constrain(p2Y, 0, 64 - RH);

    ballX += vX; 
    ballY += vY;
    
    // Верхня/нижня стінка
    if(ballY < 0) { 
      ballY = 0;
      vY = abs(vY);
      vibro(15); 
    }
    if(ballY > 63 * SUB) {
      ballY = 63 * SUB;
      vY = -abs(vY);
      vibro(15);
    }

    bool hit = false;
    
    // Ліва ракетка (p1) - зона X: 4..7 пікселів
    if(vX < 0 && ballX/SUB <= 7 && ballX/SUB >= 2) {
      int by = ballY / SUB;
      if(by >= p1Y && by <= p1Y + RH) {
        vX = abs(vX);
        ballX = 8 * SUB;
        // Кут: відносна позиція удару (-8..+8)
        int rel = by - (p1Y + RH/2);
        vY = rel * SUB / 3;
        // Завжди мінімальний кут - ніколи не 0
        if(vY == 0) vY = (random(2) ? SUB : -SUB);
        if(abs(vY) < SUB/2) vY = (vY > 0 ? SUB/2 : -SUB/2);
        hit = true;
      }
    }
    
    // Права ракетка (p2) - зона X: 119..122 пікселів
    if(vX > 0 && ballX/SUB >= 119 && ballX/SUB <= 124) {
      int by = ballY / SUB;
      if(by >= p2Y && by <= p2Y + RH) {
        vX = -abs(vX);
        ballX = 118 * SUB;
        int rel = by - (p2Y + RH/2);
        vY = rel * SUB / 3;
        if(vY == 0) vY = (random(2) ? SUB : -SUB);
        if(abs(vY) < SUB/2) vY = (vY > 0 ? SUB/2 : -SUB/2);
        hit = true;
      }
    }

    if(hit) { 
      vibro(30); 
      setLed(CRGB::Cyan); 
    } else { 
      setLed(CRGB::Black); 
    }

    if(ballX < 0) { 
      s2++; 
      ballX = 64 * SUB; 
      vX = 2 * SUB + 3;  // Чуть чуть швидше  // НОРМАЛЬНА швидкість без прискорення
      setLed(CRGB::Red); 
      delay(500); 
    }
    if(ballX > 128 * SUB) { 
      s1++; 
      ballX = 64 * SUB; 
      vX = -(2 * SUB + 3);  // Чуть чуть швидше без прискорення
      setLed(CRGB::Green); 
      delay(500); 
    }

    u8g2.clearBuffer();
    u8g2.drawVLine(64, 0, 64);
    u8g2.drawBox(4, p1Y, 3, RH);
    u8g2.drawBox(121, p2Y, 3, RH);
    
    // Покращена прорисовка мячика - більший і виразніший
    int ballScreenX = ballX / SUB;
    int ballScreenY = ballY / SUB;
    u8g2.drawDisc(ballScreenX, ballScreenY, 2);  // Основна куля
    u8g2.drawCircle(ballScreenX, ballScreenY, 2);  // Контур для яскравості
    
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.setCursor(50, 10); 
    u8g2.print(s1);
    u8g2.setCursor(72, 10); 
    u8g2.print(s2);
    drawBattery();
    u8g2.sendBuffer();

    if(s1 >= 5 || s2 >= 5) { 
      inMenu = true; 
      delay(1000); 
    }
  }
}

// ================= FLASHLIGHT =================

// ================= INFORMATION SCREEN =================

// Логотип VL (як на зображенні з неоновим ефектом)
const unsigned char logo_VL[] PROGMEM = {
  // V літера (ліворуч)
  0b00000000, 0b00000000,
  0b11000000, 0b00000110,
  0b01100000, 0b00001100,
  0b00110000, 0b00011000,
  0b00011000, 0b00110000,
  0b00001100, 0b01100000,
  0b00000110, 0b11000000,
  0b00000011, 0b10000000,
  0b00000001, 0b00000000,
  
  // L літера з пульсом (праворуч)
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

String infoLines[50];
int infoLineCount = 0;
int infoScroll = 0;
unsigned long infoLastPress = 0;

void buildInfoText() {
  infoLineCount = 0;
  
  // Текст інформації
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "GameOS + v3.0";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "Created by:";
  infoLines[infoLineCount++] = "voltimeter";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "=== FEATURES ===";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "GAMES:";
  infoLines[infoLineCount++] = "- Snake";
  infoLines[infoLineCount++] = "- Pong";
  infoLines[infoLineCount++] = "- Space Invaders";
  infoLines[infoLineCount++] = "- Arkanoid";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "TOOLS:";
  infoLines[infoLineCount++] = "- Calculator";
  infoLines[infoLineCount++] = "- Timer";
  infoLines[infoLineCount++] = "- Stopwatch";
  infoLines[infoLineCount++] = "- Battery Info";
  infoLines[infoLineCount++] = "- Flashlight";
  infoLines[infoLineCount++] = "- TXT File Manager";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "NETWORK:";
  infoLines[infoLineCount++] = "- WiFi Scanner";
  infoLines[infoLineCount++] = "- Bluetooth Scanner";
  infoLines[infoLineCount++] = "- Web Interface";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "SETTINGS:";
  infoLines[infoLineCount++] = "- Brightness";
  infoLines[infoLineCount++] = "- Vibration";
  infoLines[infoLineCount++] = "- LED Control";
  infoLines[infoLineCount++] = "- Battery Calib";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "LANGUAGES:";
  infoLines[infoLineCount++] = "- Ukrainian";
  infoLines[infoLineCount++] = "- Russian";
  infoLines[infoLineCount++] = "- English";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "=== HARDWARE ===";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "Display:";
  infoLines[infoLineCount++] = "SH1106 128x64 OLED";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "MCU: ESP32";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "Features:";
  infoLines[infoLineCount++] = "- WiFi & Bluetooth";
  infoLines[infoLineCount++] = "- RGB LED (WS2812)";
  infoLines[infoLineCount++] = "- Vibration Motor";
  infoLines[infoLineCount++] = "- Battery Monitor";
  infoLines[infoLineCount++] = "- 6 Buttons";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "Storage:";
  infoLines[infoLineCount++] = "LittleFS";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "=== THANKS ===";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "Thank you for";
  infoLines[infoLineCount++] = "using GameOS +!";
  infoLines[infoLineCount++] = "";
  infoLines[infoLineCount++] = "Enjoy! :)";
  infoLines[infoLineCount++] = "";
}

void drawVLLogo() {
  // Малюємо логотип VL ідентично зображенню
  int logoX = 20;
  int logoY = 15;
  
  // V літера - широкі лінії
  u8g2.drawLine(logoX, logoY, logoX + 20, logoY + 25);
  u8g2.drawLine(logoX + 1, logoY, logoX + 21, logoY + 25);
  u8g2.drawLine(logoX + 2, logoY, logoX + 22, logoY + 25);
  
  u8g2.drawLine(logoX + 40, logoY, logoX + 20, logoY + 25);
  u8g2.drawLine(logoX + 39, logoY, logoX + 19, logoY + 25);
  u8g2.drawLine(logoX + 38, logoY, logoX + 18, logoY + 25);
  
  // L літера - вертикальна частина
  int lX = logoX + 50;
  u8g2.drawLine(lX, logoY, lX, logoY + 25);
  u8g2.drawLine(lX + 1, logoY, lX + 1, logoY + 25);
  u8g2.drawLine(lX + 2, logoY, lX + 2, logoY + 25);
  
  // L - горизонтальна частина
  u8g2.drawLine(lX, logoY + 25, lX + 35, logoY + 25);
  u8g2.drawLine(lX, logoY + 24, lX + 35, logoY + 24);
  u8g2.drawLine(lX, logoY + 23, lX + 35, logoY + 23);
  
  // Пульс (кардіограма) на L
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
  
  // Прокрутка вниз
  if(btn(BTN_DOWN) && now - infoLastPress > 150) {
    if(infoScroll < infoLineCount - 1) {
      infoScroll++;
      vibro(15);
    }
    infoLastPress = now;
  }
  
  // Прокрутка вверх
  if(btn(BTN_UP) && now - infoLastPress > 150) {
    if(infoScroll > 0) {
      infoScroll--;
      vibro(15);
    }
    infoLastPress = now;
  }
  
  // Назад
  if(btn(BTN_B) && now - infoLastPress > 200) {
    currentMode = MODE_OTHER;
    otherMenuIndex = 0;
    otherMenuPos = 0;
    infoScroll = 0;
    initialized = false;
    vibro(40);
    delay(120);
    return;
  }
  
  u8g2.clearBuffer();
  
  // Якщо на початку - показуємо логотип
  if(infoScroll == 0) {
    drawVLLogo();
  }
  
  // Малюємо текст
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  
  int startY = (infoScroll == 0) ? 45 : 10;  // Якщо логотип - текст нижче
  int linesPerScreen = (infoScroll == 0) ? 2 : 5;
  int lineHeight = 10;
  
  for(int i = 0; i < linesPerScreen && (infoScroll + i) < infoLineCount; i++) {
    int y = startY + i * lineHeight;
    if(y <= 63) {
      String line = infoLines[infoScroll + i];
      
      // Перевіряємо чи рядок влізає
      int lineWidth = u8g2.getUTF8Width(line.c_str());
      if(lineWidth <= 124) {
        // Центруємо якщо це заголовок (містить ===)
        if(line.indexOf("===") >= 0) {
          int x = (128 - lineWidth) / 2;
          u8g2.drawUTF8(x, y, line.c_str());
        } else {
          u8g2.drawUTF8(2, y, line.c_str());
        }
      } else {
        // Обрізаємо якщо довгий
        u8g2.drawUTF8(2, y, line.c_str());
      }
    }
  }
  
  // Батарейка справа зверху
  drawBattery();
  
  u8g2.sendBuffer();
}

void handleFlashlight() {
  if(checkExit()) {
    // При виході - вимкнути LED і скинути дисплей до нормального режиму
    setLed(CRGB::Black);
    FastLED.show();
    u8g2.setDrawColor(1);  // Скидаємо кольори дисплея
    return;
  }
  
  static bool flashlightOn = false;
  static bool initialized = false;
  
  if(!initialized) {
    flashlightOn = false;
    setLed(CRGB::Black);
    FastLED.show();
    initialized = true;
  }
  
  if(btn(BTN_A)) {
    flashlightOn = !flashlightOn;
    if(flashlightOn) {
      leds[0] = CRGB(255, 255, 255);
      FastLED.show();
      vibro(40);
    } else {
      // ПРАВИЛЬНЕ вимкнення - LED чорний, НЕ зависає
      leds[0] = CRGB::Black;
      FastLED.show();
      vibro(30);
    }
    delay(200);
    return;  // Одразу перемальовуємо після зміни стану
  }
  
  if(btn(BTN_B)) {
    // При виході - вимкнути LED коректно
    leds[0] = CRGB::Black;
    FastLED.show();
    flashlightOn = false;
    initialized = false;
    currentMode = MODE_OTHER;
    otherMenuIndex = 5;
    otherMenuPos = 0;
    vibro(40);
    delay(100);
    return;
  }
  
  // ФЛІХТЛАЙТ: ІНВЕРТОВАНИЙ дисплей - чорний текст на білому фоні
  u8g2.clearBuffer();
  
  // Заливаємо весь екран білим (всі пікселі 1)
  u8g2.setDrawColor(1);
  u8g2.drawBox(0, 0, 128, 64);
  
  // Малюємо чорним (drawColor=0 = очищаємо пікселі)
  u8g2.setDrawColor(0);
  u8g2.setFont(u8g2_font_ncenB10_tf);
  u8g2.drawStr(20, 20, "FLASHLIGHT");
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(15, 40, flashlightOn ? "Status: ON" : "Status: OFF");
  u8g2.drawStr(10, 55, "A: Toggle   B: Back");
  
  // Батарейка теж інвертована
  int percent = getBatteryPercent();
  u8g2.drawFrame(100, 1, 15, 8);
  int fillW = (percent * 13) / 100;
  if(fillW > 0) u8g2.drawBox(101, 2, fillW, 6);
  
  u8g2.setDrawColor(1);  // Відновлюємо
  u8g2.sendBuffer();
}

// ================= SPACE INVADERS =================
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
    drawBattery();
    u8g2.sendBuffer();
  }

  void drawDifficultyMenu() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(40, 8, "DIFFICULTY");
    u8g2.drawHLine(0, 12, 128);
    
    int classicY = 32;
    if (_gamemode == GAMEMODE_CLASSIC) {
      u8g2.drawStr(25, classicY, "> CLASSIC");
    } else {
      u8g2.drawStr(30, classicY, "CLASSIC");
    }
    
    int extremeY = 48;
    if (_gamemode == GAMEMODE_EXTREME) {
      u8g2.drawStr(25, extremeY, "> EXTREME");
    } else {
      u8g2.drawStr(30, extremeY, "EXTREME");
    }
    drawBattery();
    u8g2.sendBuffer();
  }

  void resetGame() {
    _score = 0;
    _lives = 3;
    _player_x = (DISPLAY_WIDTH - PLAYER_WIDTH) / 2;
    _enemy_spawn_time = millis();
    _game_start_time = millis();
    _last_shot_time = 0;
    _enemy_speed = 0.8;
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      _bullets[i].active = false;
    }
    for (int i = 0; i < MAX_ENEMIES; i++) {
      _enemies[i].active = false;
    }
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      _enemy_bullets[i].active = false;
    }
    
    int initialEnemies = 5;
    for (int i = 0; i < initialEnemies; i++) {
      _enemies[i].x = random(10, DISPLAY_WIDTH - ENEMY_WIDTH - 10);
      _enemies[i].y = random(5, 15);
      _enemies[i].active = true;
      _enemies[i].vx = random(2) ? 0.5 : -0.5;
      _enemies[i].vy = 0.3;
      _enemies[i].last_shot_time = millis();
    }
  }

  void playerShoot() {
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (!_bullets[i].active) {
        _bullets[i].x = _player_x + PLAYER_WIDTH / 2;
        _bullets[i].y = DISPLAY_HEIGHT - PLAYER_HEIGHT - 2;
        _bullets[i].active = true;
        vibro(15);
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
    u8g2.setCursor(30, 38);
    u8g2.print("Score: ");
    u8g2.print(_score);
    u8g2.drawStr(20, 52, "A:RETRY  B:MENU");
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
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        _bullets[i].y -= 4;
        if (_bullets[i].y < 0) {
          _bullets[i].active = false;
        }
      }
    }
    
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        _enemy_bullets[i].y += 2;
        if (_enemy_bullets[i].y >= DISPLAY_HEIGHT) {
          _enemy_bullets[i].active = false;
        }
      }
    }
    
    int activeEnemies = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) activeEnemies++;
    }
    
    // CLASSIC: 1500 мс, EXTREME: 1200 мс
    int spawnDelay = (_gamemode == GAMEMODE_CLASSIC) ? 1500 : 1200;
    
    if (activeEnemies < 5 && millis() - _enemy_spawn_time > spawnDelay) {
      for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!_enemies[i].active) {
          _enemies[i].x = random(10, DISPLAY_WIDTH - ENEMY_WIDTH - 10);
          _enemies[i].y = random(5, 15);
          _enemies[i].active = true;
          _enemies[i].vx = random(2) ? 0.5 : -0.5;
          _enemies[i].vy = 0.3;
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
        
        if (millis() - _enemies[i].last_shot_time > 3000) {
          enemyShoot(i);
          _enemies[i].last_shot_time = millis();
        }
        
        if (_enemies[i].y + ENEMY_HEIGHT >= DISPLAY_HEIGHT) {
          _enemies[i].active = false;
          _lives--;
          vibro(100);
          setLed(CRGB::Red);
          
          if (_lives <= 0) {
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
              _enemies[j].active = false;
              _score += 15;
              vibro(40);
              setLed(CRGB::Orange);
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
          vibro(120);
          setLed(CRGB::Red);
          
          if (_lives <= 0) {
            _state = INVADERS_STATE_GAMEOVER;
          }
        }
      }
    }
    
    leds[0].fadeToBlackBy(15);
    if (leds[0].r < 20) {
      leds[0] = CRGB::Purple;
    }
  }

  void init() {
    _state = INVADERS_STATE_MENU;
    _last_time = millis();
    _gamemode = GAMEMODE_CLASSIC;
    initStars();
    resetGame();
    setLed(CRGB::Purple);
  }

  void run() {
    if(checkExit()) {
      currentMode = MODE_MENU;
      return;
    }

    updateStars();

    switch (_state) {
      case INVADERS_STATE_MENU:
        drawMenu();
        if (btn(BTN_A)) {
          _state = INVADERS_STATE_DIFFICULTY;
          vibro(60);
          delay(100);
        }
        break;
        
      case INVADERS_STATE_DIFFICULTY:
        drawDifficultyMenu();
        if (btn(BTN_UP) || btn(BTN_DOWN)) {
          _gamemode = (_gamemode == GAMEMODE_CLASSIC) ? GAMEMODE_EXTREME : GAMEMODE_CLASSIC;
          vibro(30);
          delay(200);
        }
        if (btn(BTN_A)) {
          resetGame();
          _state = INVADERS_STATE_PLAYING;
          vibro(80);
          delay(100);
        }
        break;
        
      case INVADERS_STATE_PLAYING:
        _last_time = millis();
        updateGame();
        renderGame();
        break;
        
      case INVADERS_STATE_GAMEOVER:
        renderGameOver();
        if (btn(BTN_A)) {
          resetGame();
          _state = INVADERS_STATE_PLAYING;
          vibro(50);
          delay(200);
        } else if (btn(BTN_B)) {
          _state = INVADERS_STATE_MENU;
          vibro(50);
          delay(200);
        }
        break;
    }
  }
}

// ================= WEB SERVER & FILES =================

// Forward declarations для веб-функцій
void handleRoot();
void handleFileList();
void handleGetFile();
void handleFileUpload();
void handleFileDelete();
void handleGetSettings();
void handlePostSettings();
void handleScanWiFi();
void handleScanBLE();
void handleGetMemory();
void handleLedControl();
void handleLedReset();
void handleLedColor();

void initWebServer() {
  if (!LittleFS.begin(true)) {
    return;
  }
  
  // Тільки реєструємо обробники
  // WiFi буде ввімкнено ТІЛЬКИ в handleConnect
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/files", HTTP_GET, handleFileList);
  server.on("/api/file", HTTP_GET, handleGetFile);
  server.on("/api/upload", HTTP_POST, handleFileUpload);
  server.on("/api/delete", HTTP_POST, handleFileDelete);
  server.on("/api/settings", HTTP_GET, handleGetSettings);
  server.on("/api/settings", HTTP_POST, handlePostSettings);
  server.on("/api/scan_wifi", HTTP_GET, handleScanWiFi);
  server.on("/api/scan_ble", HTTP_GET, handleScanBLE);
  server.on("/api/memory", HTTP_GET, handleGetMemory);
  server.on("/api/led", HTTP_POST, handleLedControl);
  server.on("/api/led_reset", HTTP_POST, handleLedReset);
  server.on("/api/led_color", HTTP_POST, handleLedColor);
}

// === LED API HANDLERS ===
void handleLedControl() {
  if(server.hasArg("plain")) {
    String json = server.arg("plain");
    // Парсимо {"mode": "0"} або {"mode": "rainbow"} тощо
    int modePos = json.indexOf("\"mode\"");
    if(modePos != -1) {
      int colonPos = json.indexOf(":", modePos);
      String afterColon = json.substring(colonPos + 1);
      afterColon.trim();
      // Видаляємо лапки
      afterColon.replace("\"", "");
      afterColon.trim();
      int modeVal = afterColon.toInt();
      webLedMode = modeVal;  // 0=off, 1+=ефекти/кольори
    }
    saveSettings();
  }
  server.send(200, "text/plain", "OK");
}

void handleLedReset() {
  webLedMode = -1;  // Скидаємо веб управління
  webLedColor = 0x000000;
  server.send(200, "text/plain", "OK");
}

void handleLedColor() {
  if(server.hasArg("plain")) {
    String json = server.arg("plain");
    // Парсимо {"color": "#ff0000"}
    int colorPos = json.indexOf("\"color\"");
    if(colorPos != -1) {
      int colonPos = json.indexOf(":", colorPos);
      String afterColon = json.substring(colonPos + 1);
      afterColon.trim();
      afterColon.replace("\"", "");
      afterColon.replace("#", "");
      afterColon.trim();
      // Конвертуємо hex string в uint32
      uint32_t colorVal = 0;
      for(int i = 0; i < afterColon.length() && i < 6; i++) {
        char c = afterColon[i];
        uint8_t nibble = 0;
        if(c >= '0' && c <= '9') nibble = c - '0';
        else if(c >= 'a' && c <= 'f') nibble = c - 'a' + 10;
        else if(c >= 'A' && c <= 'F') nibble = c - 'A' + 10;
        colorVal = (colorVal << 4) | nibble;
      }
      webLedColor = colorVal;
      webLedMode = 1;  // Активуємо веб колір
      // Застосовуємо негайно
      uint8_t r = (webLedColor >> 16) & 0xFF;
      uint8_t g = (webLedColor >> 8) & 0xFF;
      uint8_t b = webLedColor & 0xFF;
      leds[0] = CRGB(r, g, b);
      FastLED.show();
    }
  }
  server.send(200, "text/plain", "OK");
}

void handleRoot() {
  String html = R"(
<!DOCTYPE html>
<html>
<head>
  <meta charset='utf-8'>
  <meta name='viewport' content='width=device-width, initial-scale=1'>
  <title>GameOS +</title>
  <style>
    * { margin: 0; padding: 0; box-sizing: border-box; }
    body { font-family: Arial, sans-serif; background: #111; color: #eee; }
    
    /* ===== LOGO HEADER ===== */
    .logo-header {
      background: linear-gradient(135deg, #0a0a0a 0%, #1a1a1a 100%);
      padding: 18px 20px 14px;
      text-align: center;
      border-bottom: 3px solid #4CAF50;
      position: relative;
      overflow: hidden;
    }
    .logo-header::before {
      content: '';
      position: absolute;
      top: 0; left: -100%;
      width: 300%;
      height: 2px;
      background: linear-gradient(90deg, transparent, #4CAF50, #00e676, #4CAF50, transparent);
      animation: scanline 3s linear infinite;
    }
    @keyframes scanline { from { left: -100%; } to { left: 100%; } }
    
    .logo-text {
      font-size: 2em;
      font-weight: 900;
      letter-spacing: 4px;
      background: linear-gradient(135deg, #4CAF50 0%, #00e676 50%, #69f0ae 100%);
      -webkit-background-clip: text;
      -webkit-text-fill-color: transparent;
      background-clip: text;
      text-shadow: none;
      display: inline-block;
      filter: drop-shadow(0 0 8px rgba(76,175,80,0.6));
    }
    .logo-plus {
      color: #fff;
      -webkit-text-fill-color: #fff;
      font-size: 1.2em;
    }
    .logo-sub {
      font-size: 0.75em;
      color: #555;
      letter-spacing: 6px;
      margin-top: 2px;
    }
    
    /* ===== NAVBAR ===== */
    .navbar {
      background: #0d0d0d;
      padding: 10px 15px;
      display: flex;
      gap: 8px;
      overflow-x: auto;
      border-bottom: 1px solid #222;
    }
    .nav-btn {
      padding: 9px 18px;
      background: #2a2a2a;
      color: #aaa;
      border: 1px solid #333;
      cursor: pointer;
      border-radius: 6px;
      white-space: nowrap;
      font-size: 0.9em;
      transition: all 0.2s;
    }
    .nav-btn.active { background: #4CAF50; color: #fff; border-color: #4CAF50; }
    .nav-btn:hover:not(.active) { background: #333; color: #fff; }
    
    .container { max-width: 900px; margin: 0 auto; padding: 20px; }
    .section { display: none; }
    .section.active { display: block; }
    h2 { color: #4CAF50; margin: 15px 0 12px; }
    h3 { color: #81c784; margin: 12px 0 8px; }
    
    /* ===== STATUS ===== */
    .status { padding: 12px; margin: 10px 0; border-radius: 6px; display: none; font-size: 0.9em; }
    .success { background: #1b3a1b; color: #81c784; border-left: 4px solid #4CAF50; }
    .error { background: #3a1b1b; color: #ef9a9a; border-left: 4px solid #f44336; }
    .info { background: #1b2a3a; color: #80deea; border-left: 4px solid #00bcd4; }
    
    /* ===== FILES ===== */
    .file-item {
      padding: 12px 16px; background: #1e1e1e; margin: 8px 0;
      border-radius: 8px; display: flex; justify-content: space-between;
      align-items: center; gap: 10px; border-left: 4px solid #4CAF50;
      transition: all 0.2s;
    }
    .file-item:hover { background: #252525; transform: translateX(3px); }
    .file-item span { flex: 1; word-break: break-all; color: #ddd; }
    .file-item > div { display: flex; gap: 6px; }
    .file-item button { padding: 7px 12px; background: #4CAF50; color: #fff; border: none; border-radius: 5px; cursor: pointer; font-size: 0.8em; font-weight: bold; transition: all 0.2s; }
    .file-item button:hover { filter: brightness(1.2); }
    .file-item button.delete { background: #f44336; }
    
    /* ===== EDITOR MODAL ===== */
    .editor-modal { display: none; position: fixed; top: 0; left: 0; width: 100%; height: 100%; background: rgba(0,0,0,0.9); z-index: 2000; justify-content: center; align-items: center; }
    .editor-modal.active { display: flex; }
    .editor-content { background: #1a1a1a; padding: 28px; border-radius: 12px; max-width: 680px; width: 92%; max-height: 88vh; overflow-y: auto; border: 2px solid #4CAF50; }
    .editor-input { width: 100%; padding: 10px; background: #252525; color: #eee; border: 1px solid #444; border-radius: 6px; font-family: monospace; margin: 8px 0; }
    .editor-textarea { min-height: 280px; resize: vertical; line-height: 1.5; }
    .editor-buttons { display: flex; gap: 10px; margin-top: 16px; justify-content: flex-end; }
    .btn-primary { padding: 11px 22px; background: #4CAF50; color: #fff; border: none; border-radius: 6px; cursor: pointer; font-weight: bold; transition: all 0.2s; }
    .btn-primary:hover { background: #45a049; }
    .btn-secondary { padding: 11px 22px; background: #555; color: #fff; border: none; border-radius: 6px; cursor: pointer; transition: all 0.2s; }
    .btn-secondary:hover { background: #666; }
    .create-btn { padding: 12px 24px; background: #4CAF50; color: #fff; border: none; border-radius: 8px; cursor: pointer; font-size: 1em; font-weight: bold; margin-bottom: 18px; transition: all 0.2s; display: inline-block; }
    .create-btn:hover { filter: brightness(1.1); transform: translateY(-2px); }
    
    /* ===== SCANNING ===== */
    .scan-button { padding: 11px 22px; background: #4CAF50; color: #fff; border: none; border-radius: 6px; cursor: pointer; margin: 10px 0; font-size: 0.9em; transition: all 0.2s; }
    .scan-button:hover { background: #45a049; }
    .scan-button:disabled { background: #444; cursor: not-allowed; }
    .device-item { padding: 14px; background: #1e1e1e; margin: 10px 0; border-radius: 8px; cursor: pointer; border-left: 4px solid #4CAF50; transition: all 0.2s; }
    .device-item:hover { background: #252525; }
    .device-item.ble { border-left-color: #2196F3; }
    .device-name { font-weight: bold; color: #4CAF50; margin-bottom: 3px; }
    .device-item.ble .device-name { color: #64b5f6; }
    .device-address { color: #666; font-size: 0.8em; font-family: monospace; }
    .signal-rssi { color: #888; font-size: 0.85em; }
    .device-header { display: flex; justify-content: space-between; align-items: flex-start; }
    .eq-visualizer { display: flex; align-items: flex-end; gap: 2px; height: 50px; margin: 8px 0; background: #111; padding: 8px; border-radius: 4px; }
    .eq-bar { width: 5px; background: linear-gradient(to top, #4CAF50, #81c784); border-radius: 2px; min-height: 2px; }
    
    /* ===== MODAL ===== */
    .modal { display: none; position: fixed; top: 0; left: 0; width: 100%; height: 100%; background: rgba(0,0,0,0.85); z-index: 1000; }
    .modal.active { display: flex; justify-content: center; align-items: center; }
    .modal-content { background: #1a1a1a; padding: 28px; border-radius: 10px; max-width: 480px; width: 90%; border: 2px solid #4CAF50; max-height: 80vh; overflow-y: auto; }
    .close { float: right; font-size: 26px; cursor: pointer; color: #4CAF50; line-height: 1; }
    .close:hover { color: #fff; }
    .detail-row { display: flex; justify-content: space-between; padding: 9px 0; border-bottom: 1px solid #222; }
    .detail-row:last-child { border-bottom: none; }
    .detail-label { color: #888; }
    .detail-value { color: #4CAF50; font-family: monospace; font-weight: bold; }
    
    /* ===== SETTINGS ===== */
    .settings-card { background: #1e1e1e; padding: 18px; border-radius: 10px; margin: 12px 0; border: 1px solid #2a2a2a; }
    .settings-card label { display: block; margin-bottom: 8px; color: #81c784; font-weight: bold; font-size: 0.95em; }
    input[type="range"] { width: 100%; margin-bottom: 6px; accent-color: #4CAF50; }
    select { width: 100%; padding: 9px; background: #252525; color: #eee; border: 1px solid #444; border-radius: 6px; margin-bottom: 6px; }
    
    /* ===== LED CONTROL ===== */
    .led-panel { background: #1a1a1a; border: 2px solid #333; border-radius: 12px; padding: 20px; margin: 12px 0; }
    .led-panel.active-web { border-color: #4CAF50; box-shadow: 0 0 15px rgba(76,175,80,0.3); }
    .led-colors-grid { display: flex; flex-wrap: wrap; gap: 10px; margin: 14px 0; }
    .led-color-btn {
      width: 44px; height: 44px; border-radius: 50%; border: 3px solid #333;
      cursor: pointer; transition: all 0.2s; position: relative;
    }
    .led-color-btn:hover { transform: scale(1.15); border-color: #fff; }
    .led-color-btn.selected { border-color: #fff; box-shadow: 0 0 12px rgba(255,255,255,0.5); }
    .led-effect-grid { display: flex; flex-wrap: wrap; gap: 8px; margin: 10px 0; }
    .led-effect-btn { padding: 9px 16px; background: #252525; color: #aaa; border: 1px solid #333; border-radius: 20px; cursor: pointer; font-size: 0.85em; transition: all 0.2s; }
    .led-effect-btn:hover { background: #333; color: #fff; }
    .led-effect-btn.active { background: #4CAF50; color: #fff; border-color: #4CAF50; }
    .color-palette { margin: 10px 0; }
    .color-palette input[type="color"] { width: 60px; height: 40px; border: none; border-radius: 8px; cursor: pointer; background: none; padding: 0; }
    .reset-led-btn { padding: 10px 20px; background: #c62828; color: #fff; border: none; border-radius: 8px; cursor: pointer; font-weight: bold; transition: all 0.2s; }
    .reset-led-btn:hover { background: #d32f2f; }
    
    @keyframes pulseLed { 0%,100%{opacity:1} 50%{opacity:0.5} }
    .scanning { animation: pulseLed 1s infinite; }
    
    @media(max-width:480px) {
      .file-item { flex-direction: column; align-items: flex-start; }
      .logo-text { font-size: 1.5em; }
    }
  </style>
</head>
<body>

  <!-- ====== LOGO ====== -->
  <div class='logo-header'>
    <div class='logo-text'>GAME<span style='-webkit-text-fill-color:#fff;color:#fff'>OS</span><span class='logo-plus'> +</span></div>
    <div class='logo-sub'>CONSOLE INTERFACE</div>
  </div>

  <!-- ====== NAVBAR ====== -->
  <div class='navbar'>
    <button class='nav-btn active' onclick='switchSection("files",this)'>📁 Files</button>
    <button class='nav-btn' onclick='switchSection("scanning",this)'>📡 Scanning</button>
    <button class='nav-btn' onclick='switchSection("settings",this)'>⚙️ Settings</button>
  </div>

  <div class='container'>
    <div id='status' class='status'></div>

    <!-- ====== FILES ====== -->
    <div id='files' class='section active'>
      <h2>📁 Files Manager</h2>
      <button class='create-btn' onclick='openCreateModal()'>✏️ Create New TXT File</button>
      
      <div style='background:#1e1e1e;padding:16px;border-radius:10px;margin-bottom:16px;'>
        <h3>📤 Upload TXT File</h3>
        <div style='display:flex;gap:10px;margin-top:10px;flex-wrap:wrap;'>
          <input type='file' id='fileUpload' accept='.txt' style='flex:1;min-width:180px;color:#aaa;'>
          <button onclick='uploadFileToDevice()' class='scan-button' style='margin:0;'>📤 Upload</button>
        </div>
      </div>

      <div style='display:flex;justify-content:space-between;align-items:center;margin-bottom:12px;'>
        <h3 style='margin:0;'>Your Files</h3>
        <button onclick='refreshFiles()' class='scan-button' style='margin:0;padding:8px 14px;'>🔄 Refresh</button>
      </div>
      <div id='filesList'></div>
    </div>

    <!-- ====== SCANNING ====== -->
    <div id='scanning' class='section'>
      <h2>📡 Network Scanning</h2>
      <div style='margin-bottom:24px;'>
        <h3>📡 WiFi Networks</h3>
        <button onclick='scanNetworks()' class='scan-button' id='wifiScanBtn'>🔍 Scan WiFi</button>
        <div id='networksList'></div>
      </div>
      <div>
        <h3>📱 Bluetooth Devices</h3>
        <button onclick='scanBluetooth()' class='scan-button' id='bleScanBtn'>🔍 Scan Bluetooth</button>
        <div id='bluetoothList'></div>
      </div>
    </div>

    <!-- ====== SETTINGS ====== -->
    <div id='settings' class='section'>
      <h2>⚙️ Settings</h2>
      
      <div class='settings-card'>
        <label>🔆 Display Brightness</label>
        <input type='range' id='brightness' min='50' max='255' value='200'
               oninput='document.getElementById("bval").textContent=this.value'
               onchange='saveSetting("brightness",this.value)'>
        <div style='color:#666;font-size:0.85em;'>Value: <span id='bval'>200</span></div>
      </div>
      
      <div class='settings-card'>
        <label>📳 Vibration</label>
        <select id='vibration' onchange='saveSetting("vibration",this.value)'>
          <option value='true'>ON</option>
          <option value='false'>OFF</option>
        </select>
      </div>
      
      <div class='settings-card'>
        <label>💡 LED On/Off</label>
        <select id='led' onchange='saveSetting("led",this.value)'>
          <option value='true'>ON</option>
          <option value='false'>OFF</option>
        </select>
      </div>

      <!-- === LED CONTROL PANEL === -->
      <div class='led-panel' id='ledPanel'>
        <h3 style='margin-bottom:14px;'>🌈 LED Control</h3>
        
        <div style='margin-bottom:14px;'>
          <label style='color:#81c784;font-weight:bold;display:block;margin-bottom:8px;'>Pick Color (palette):</label>
          <div class='color-palette' style='display:flex;align-items:center;gap:12px;flex-wrap:wrap;'>
            <input type='color' id='colorPicker' value='#ff0000' onchange='applyPickerColor()' title='Custom color'>
            <div class='led-colors-grid' style='margin:0;'>
              <div class='led-color-btn' style='background:#ff0000;' onclick='applyLedColor("#ff0000",this)' title='Red'></div>
              <div class='led-color-btn' style='background:#00ff00;' onclick='applyLedColor("#00ff00",this)' title='Green'></div>
              <div class='led-color-btn' style='background:#0000ff;' onclick='applyLedColor("#0000ff",this)' title='Blue'></div>
              <div class='led-color-btn' style='background:#ffff00;' onclick='applyLedColor("#ffff00",this)' title='Yellow'></div>
              <div class='led-color-btn' style='background:#ff8800;' onclick='applyLedColor("#ff8800",this)' title='Orange'></div>
              <div class='led-color-btn' style='background:#ff00ff;' onclick='applyLedColor("#ff00ff",this)' title='Magenta'></div>
              <div class='led-color-btn' style='background:#00ffff;' onclick='applyLedColor("#00ffff",this)' title='Cyan'></div>
              <div class='led-color-btn' style='background:#ffffff;' onclick='applyLedColor("#ffffff",this)' title='White'></div>
              <div class='led-color-btn' style='background:#8800ff;' onclick='applyLedColor("#8800ff",this)' title='Purple'></div>
              <div class='led-color-btn' style='background:#ff0088;' onclick='applyLedColor("#ff0088",this)' title='Pink'></div>
            </div>
          </div>
        </div>
        
        <div style='margin-bottom:14px;'>
          <label style='color:#81c784;font-weight:bold;display:block;margin-bottom:8px;'>Effects:</label>
          <div class='led-effect-grid'>
            <button class='led-effect-btn' onclick='setLedEffect("rainbow")'>🌈 Rainbow</button>
            <button class='led-effect-btn' onclick='setLedEffect("pulse")'>💓 Pulse</button>
            <button class='led-effect-btn' onclick='setLedEffect("fire")'>🔥 Fire</button>
            <button class='led-effect-btn' onclick='setLedEffect("ocean")'>🌊 Ocean</button>
            <button class='led-effect-btn' onclick='setLedEffect("police")'>🚨 Police</button>
            <button class='led-effect-btn' onclick='setLedEffect("xmas")'>🎄 Xmas</button>
          </div>
        </div>
        
        <button class='reset-led-btn' onclick='resetLed()'>🔄 Reset LED (off)</button>
        <div id='ledStatus' style='margin-top:10px;color:#555;font-size:0.85em;'>LED: device default</div>
      </div>
    </div>
  </div>

  <!-- MODAL деталі -->
  <div id='deviceModal' class='modal'>
    <div class='modal-content'>
      <span class='close' onclick='closeModal()'>&times;</span>
      <h2 id='modalTitle' style='margin-top:0;color:#4CAF50;'></h2>
      <div id='deviceInfo'></div>
      <button onclick='closeModal()' class='scan-button' style='width:100%;margin-top:14px;'>Close</button>
    </div>
  </div>

  <!-- MODAL редактор файлів -->
  <div id='editorModal' class='editor-modal'>
    <div class='editor-content'>
      <h2 id='editorTitle' style='color:#4CAF50;margin-top:0;'>✏️ Edit File</h2>
      <label style='color:#81c784;font-weight:bold;display:block;margin-bottom:4px;'>File Name:</label>
      <input type='text' id='editorFileName' class='editor-input' placeholder='example.txt'>
      <label style='color:#81c784;font-weight:bold;display:block;margin:12px 0 4px;'>Content:</label>
      <textarea id='editorFileContent' class='editor-input editor-textarea' placeholder='Enter text...'></textarea>
      <div class='editor-buttons'>
        <button class='btn-secondary' onclick='closeEditor()'>Cancel</button>
        <button class='btn-primary' onclick='saveFile()'>💾 Save</button>
      </div>
    </div>
  </div>

  <script>
    // ======== SECTION SWITCH ========
    function switchSection(id, btn) {
      document.querySelectorAll('.section').forEach(s => s.classList.remove('active'));
      document.getElementById(id).classList.add('active');
      document.querySelectorAll('.nav-btn').forEach(b => b.classList.remove('active'));
      btn.classList.add('active');
    }
    
    // ======== STATUS ========
    function showStatus(msg, type='info') {
      const el = document.getElementById('status');
      el.textContent = msg;
      el.className = 'status ' + type;
      el.style.display = 'block';
      setTimeout(() => el.style.display = 'none', 3500);
    }
    
    // ======== FILES ========
    function refreshFiles() {
      fetch('/api/files')
        .then(r => r.json())
        .then(files => {
          const list = document.getElementById('filesList');
          list.innerHTML = '';
          if(!files || files.length === 0) {
            list.innerHTML = '<div style="padding:20px;text-align:center;color:#555;">📂 No files yet</div>';
            return;
          }
          files.forEach(file => {
            const item = document.createElement('div');
            item.className = 'file-item';
            item.innerHTML = `<span>📄 ${file}</span><div>
              <button onclick='editFile("${file}")'>✏️ Edit</button>
              <button class='delete' onclick='deleteFile("${file}")'>🗑️ Del</button>
            </div>`;
            list.appendChild(item);
          });
        })
        .catch(() => showStatus('Failed to load files', 'error'));
    }
    
    function openCreateModal() {
      document.getElementById('editorTitle').textContent = '✏️ Create New File';
      document.getElementById('editorFileName').value = '';
      document.getElementById('editorFileContent').value = '';
      document.getElementById('editorFileName').readOnly = false;
      document.getElementById('editorModal').classList.add('active');
    }
    
    function editFile(filename) {
      fetch('/api/file?file=' + encodeURIComponent(filename))
        .then(r => r.text())
        .then(content => {
          document.getElementById('editorTitle').textContent = '✏️ Edit: ' + filename;
          document.getElementById('editorFileName').value = filename;
          document.getElementById('editorFileContent').value = content;
          document.getElementById('editorFileName').readOnly = true;
          document.getElementById('editorModal').classList.add('active');
        })
        .catch(() => showStatus('Error loading file', 'error'));
    }
    
    function closeEditor() {
      document.getElementById('editorModal').classList.remove('active');
    }
    
    function saveFile() {
      const filename = document.getElementById('editorFileName').value.trim();
      const content = document.getElementById('editorFileContent').value;
      if(!filename) { showStatus('Enter file name!', 'error'); return; }
      const finalName = filename.endsWith('.txt') ? filename : filename + '.txt';
      
      const fd = new FormData();
      fd.append('filename', finalName);
      fd.append('file', content);
      
      fetch('/api/upload', { method: 'POST', body: fd })
        .then(r => r.json())
        .then(result => {
          if(result.success || result.file || result.ok) {
            showStatus('✅ File saved!', 'success');
            closeEditor();
            refreshFiles();
          } else {
            showStatus('❌ Error saving', 'error');
          }
        })
        .catch(() => showStatus('❌ Save error', 'error'));
    }
    
    function uploadFileToDevice() {
      const fileInput = document.getElementById('fileUpload');
      const file = fileInput.files[0];
      if(!file) { showStatus('Select file first!', 'error'); return; }
      if(!file.name.toLowerCase().endsWith('.txt')) { showStatus('Only .txt files!', 'error'); return; }
      
      const reader = new FileReader();
      reader.onload = function(e) {
        const fd = new FormData();
        fd.append('filename', file.name);
        fd.append('file', e.target.result);
        fetch('/api/upload', { method: 'POST', body: fd })
          .then(r => r.json())
          .then(result => {
            if(result.success || result.file || result.ok) {
              showStatus('✅ Uploaded!', 'success');
              document.getElementById('fileUpload').value = '';
              refreshFiles();
            } else {
              showStatus('❌ Upload error', 'error');
            }
          })
          .catch(() => showStatus('❌ Upload failed', 'error'));
      };
      reader.readAsText(file, 'UTF-8');
    }
    
    function deleteFile(name) {
      if(!confirm('Delete ' + name + '?')) return;
      fetch('/api/delete?file=' + encodeURIComponent(name), { method: 'POST' })
        .then(() => { showStatus('✅ Deleted!', 'success'); refreshFiles(); })
        .catch(() => showStatus('❌ Delete error', 'error'));
    }
    
    // ======== SCANNING ========
    function scanNetworks() {
      const btn = document.getElementById('wifiScanBtn');
      btn.disabled = true; btn.innerHTML = '<span class="scanning">🔍 Scanning...</span>';
      const list = document.getElementById('networksList');
      list.innerHTML = '<div style="color:#555;padding:16px;">Scanning WiFi...</div>';
      
      fetch('/api/scan_wifi')
        .then(r => r.json())
        .then(networks => {
          list.innerHTML = '';
          if(!networks || networks.length === 0) {
            list.innerHTML = '<div style="color:#555;padding:16px;">No networks found</div>';
          } else {
            networks.forEach(net => {
              let bars = net.rssi >= -50 ? '▂▄▆█' : net.rssi >= -60 ? '▂▄▆' : net.rssi >= -70 ? '▂▄' : '▂';
              let sp = Math.min(100, Math.max(0, (net.rssi + 100) * 2));
              let eq = '<div class="eq-visualizer">' + Array.from({length:16}, (_,i) => `<div class="eq-bar" style="height:${Math.max(3,(sp/100)*(30+Math.sin(i*0.4)*10))}px;"></div>`).join('') + '</div>';
              const item = document.createElement('div');
              item.className = 'device-item';
              item.innerHTML = `<div class="device-header"><div><div class="device-name">📡 ${net.ssid}</div><div class="device-address">${net.security}</div></div><div class="signal-rssi">${bars} ${net.rssi}dBm</div></div>${eq}`;
              item.onclick = () => showModal('📡 ' + net.ssid, [['SSID',net.ssid],['RSSI',net.rssi+' dBm'],['Security',net.security]]);
              list.appendChild(item);
            });
          }
          btn.disabled = false; btn.innerHTML = '🔍 Scan WiFi';
          showStatus('Found ' + (networks||[]).length + ' networks', 'success');
        })
        .catch(e => { list.innerHTML = '<div style="color:#f44;">Error: '+e+'</div>'; btn.disabled=false; btn.innerHTML='🔍 Scan WiFi'; });
    }
    
    function scanBluetooth() {
      const btn = document.getElementById('bleScanBtn');
      btn.disabled = true; btn.innerHTML = '<span class="scanning">🔍 Scanning...</span>';
      const list = document.getElementById('bluetoothList');
      list.innerHTML = '<div style="color:#555;padding:16px;">Scanning BLE (5s)...</div>';
      
      fetch('/api/scan_ble')
        .then(r => r.json())
        .then(devices => {
          list.innerHTML = '';
          if(!devices || devices.length === 0) {
            list.innerHTML = '<div style="color:#555;padding:16px;">No BLE devices found</div>';
          } else {
            devices.forEach(dev => {
              let sp = Math.min(100, Math.max(0, (dev.rssi + 100) * 2));
              let eq = '<div class="eq-visualizer">' + Array.from({length:16}, (_,i) => `<div class="eq-bar" style="height:${Math.max(3,(sp/100)*(28+Math.sin(i*0.4)*8))}px;background:linear-gradient(to top,#2196F3,#64b5f6);"></div>`).join('') + '</div>';
              const item = document.createElement('div');
              item.className = 'device-item ble';
              item.innerHTML = `<div class="device-header"><div><div class="device-name">📱 ${dev.name||'Unknown'}</div><div class="device-address">${dev.address}</div></div><div class="signal-rssi">${dev.rssi} dBm</div></div>${eq}`;
              item.onclick = () => showModal('📱 '+(dev.name||'Unknown'), [['Name',dev.name||'Unknown'],['MAC',dev.address],['RSSI',dev.rssi+' dBm']]);
              list.appendChild(item);
            });
          }
          btn.disabled = false; btn.innerHTML = '🔍 Scan Bluetooth';
          showStatus('Found ' + (devices||[]).length + ' devices', 'success');
        })
        .catch(e => { list.innerHTML = '<div style="color:#f44;">Error: '+e+'</div>'; btn.disabled=false; btn.innerHTML='🔍 Scan Bluetooth'; });
    }
    
    // ======== MODAL ========
    function showModal(title, rows) {
      document.getElementById('modalTitle').textContent = title;
      document.getElementById('deviceInfo').innerHTML = rows.map(([l,v]) =>
        `<div class="detail-row"><span class="detail-label">${l}</span><span class="detail-value">${v}</span></div>`
      ).join('');
      document.getElementById('deviceModal').classList.add('active');
    }
    function closeModal() { document.getElementById('deviceModal').classList.remove('active'); }
    window.onclick = e => { if(e.target.id === 'deviceModal') closeModal(); };
    
    // ======== SETTINGS ========
    function loadSettings() {
      fetch('/api/settings')
        .then(r => r.json())
        .then(data => {
          if(data.brightness !== undefined) {
            const bv = parseInt(data.brightness) || 200;
            document.getElementById('brightness').value = bv;
            document.getElementById('bval').textContent = bv;
          }
          if(data.vibration !== undefined) {
            document.getElementById('vibration').value = (data.vibration === true || data.vibration === 'true') ? 'true' : 'false';
          }
          if(data.led !== undefined) {
            document.getElementById('led').value = (data.led === true || data.led === 'true') ? 'true' : 'false';
          }
        })
        .catch(() => {}); // Тихо ігноруємо помилки синхронізації
    }
    
    function saveSetting(key, value) {
      const data = {};
      if(key === 'brightness') data[key] = parseInt(value);
      else data[key] = value;
      
      fetch('/api/settings', {
        method: 'POST',
        headers: {'Content-Type': 'application/json'},
        body: JSON.stringify(data)
      })
      .then(r => r.json())
      .then(() => showStatus('✅ Saved!', 'success'))
      .catch(() => showStatus('❌ Save failed', 'error'));
    }
    
    // ======== LED CONTROL ========
    let selectedColorBtn = null;
    let activeEffect = null;
    let ledWebActive = false;
    
    function applyLedColor(hex, btn) {
      // Відмічаємо вибраний колір
      document.querySelectorAll('.led-color-btn').forEach(b => b.classList.remove('selected'));
      if(btn) { btn.classList.add('selected'); selectedColorBtn = btn; }
      document.getElementById('colorPicker').value = hex;
      
      // Скасовуємо ефект
      document.querySelectorAll('.led-effect-btn').forEach(b => b.classList.remove('active'));
      activeEffect = null;
      
      sendLedColor(hex);
    }
    
    function applyPickerColor() {
      const hex = document.getElementById('colorPicker').value;
      document.querySelectorAll('.led-color-btn').forEach(b => b.classList.remove('selected'));
      selectedColorBtn = null;
      sendLedColor(hex);
    }
    
    function sendLedColor(hex) {
      ledWebActive = true;
      document.getElementById('ledPanel').classList.add('active-web');
      document.getElementById('ledStatus').textContent = 'LED: color ' + hex + ' (web override)';
      document.getElementById('ledStatus').style.color = hex;
      
      fetch('/api/led_color', {
        method: 'POST',
        headers: {'Content-Type': 'application/json'},
        body: JSON.stringify({color: hex})
      }).catch(() => {});
    }
    
    function setLedEffect(effect) {
      document.querySelectorAll('.led-effect-btn').forEach(b => b.classList.remove('active'));
      event.target.classList.add('active');
      activeEffect = effect;
      ledWebActive = true;
      document.getElementById('ledPanel').classList.add('active-web');
      document.getElementById('ledStatus').textContent = 'LED: effect ' + effect;
      document.getElementById('ledStatus').style.color = '#81c784';
      
      // Відправляємо ефект на пристрій
      fetch('/api/led', {
        method: 'POST',
        headers: {'Content-Type': 'application/json'},
        body: JSON.stringify({mode: effect})
      }).catch(() => {});
    }
    
    function resetLed() {
      document.querySelectorAll('.led-color-btn').forEach(b => b.classList.remove('selected'));
      document.querySelectorAll('.led-effect-btn').forEach(b => b.classList.remove('active'));
      selectedColorBtn = null;
      activeEffect = null;
      ledWebActive = false;
      document.getElementById('ledPanel').classList.remove('active-web');
      document.getElementById('ledStatus').textContent = 'LED: device default';
      document.getElementById('ledStatus').style.color = '#555';
      
      fetch('/api/led_reset', { method: 'POST' }).catch(() => {});
    }
    
    // ======== INIT ========
    window.onload = () => {
      refreshFiles();
      loadSettings();
      // Синхронізація налаштувань кожні 3 секунди
      setInterval(loadSettings, 3000);
    };
  </script>
</body>
</html>
)";
  server.send(200, "text/html; charset=utf-8", html);
}

void handleFileList() {
  String json = "[";
  File root = LittleFS.open("/");
  File file = root.openNextFile();
  bool first = true;
  
  while (file) {
    if (!file.isDirectory()) {
      String fname = String(file.name());
      // Пропускаємо системні файли
      if (!fname.endsWith(".db") && !fname.startsWith(".")) {
        if (!first) json += ",";
        json += "\"" + fname + "\"";
        first = false;
      }
    }
    file = root.openNextFile();
  }
  root.close();
  json += "]";
  
  server.send(200, "application/json", json);
}

void handleGetFile() {
  if (!server.hasArg("file")) {
    server.send(400, "text/plain", "No filename");
    return;
  }
  
  String filename = "/" + server.arg("file");
  File f = LittleFS.open(filename, "r");
  
  if (!f) {
    server.send(404, "text/plain", "File not found");
    return;
  }
  
  String content = f.readString();
  f.close();
  
  server.send(200, "text/plain; charset=utf-8", content);
}

void handleFileUpload() {
  if (!server.hasArg("filename") || !server.hasArg("file")) {
    server.send(400, "application/json", "{\"error\":\"Missing filename or file data\"}");
    return;
  }
  
  String filename = server.arg("filename");
  String content = server.arg("file");
  
  filename.trim();
  if (filename.length() == 0) {
    server.send(400, "application/json", "{\"error\":\"Empty filename\"}");
    return;
  }
  
  // Видаляємо "/" з початку якщо є
  if (filename.startsWith("/")) {
    filename = filename.substring(1);
  }
  
  // Запобігаємо системним файлам
  if (filename.endsWith(".db") || filename.startsWith(".")) {
    server.send(400, "application/json", "{\"error\":\"System file\"}");
    return;
  }
  
  // Додаємо .txt якщо немає розширення
  if (!filename.endsWith(".txt")) {
    filename += ".txt";
  }
  
  // Відкриваємо файл для запису
  File f = LittleFS.open("/" + filename, "w");
  if (!f) {
    server.send(500, "application/json", "{\"error\":\"Cannot create file\"}");
    return;
  }
  
  f.print(content);
  f.close();
  
  server.send(200, "application/json", "{\"success\":true,\"file\":\"" + filename + "\"}");
}

void handleFileDelete() {
  if (server.hasArg("file")) {
    String filename = "/" + server.arg("file");
    LittleFS.remove(filename);
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "No filename");
  }
}

void handleGetSettings() {
  String json = "{\"brightness\":" + String(displayBrightness) + ",\"vibration\":\"" + String(vibrationEnabled ? "true" : "false") + "\",\"led\":\"" + String(ledEnabled ? "true" : "false") + "\"}";
  server.send(200, "application/json", json);
}

void handlePostSettings() {
  // CORS headers для нормальної роботи з браузером
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "POST, GET, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  
  String json = "";
  if (server.hasArg("plain")) {
    json = server.arg("plain");
  }
  
  if(json.length() > 0) {
    // Парсимо brightness
    int brightnessPos = json.indexOf("\"brightness\"");
    if (brightnessPos != -1) {
      int colonPos = json.indexOf(":", brightnessPos);
      int commaPos = json.indexOf(",", colonPos);
      if (commaPos == -1) commaPos = json.indexOf("}", colonPos);
      String valueStr = json.substring(colonPos + 1, commaPos);
      valueStr.trim();
      int brightness = valueStr.toInt();
      if (brightness >= 50 && brightness <= 255) {
        displayBrightness = brightness;
        u8g2.setContrast(displayBrightness);
      }
    }
    
    // Парсимо vibration
    int vibrationPos = json.indexOf("\"vibration\"");
    if (vibrationPos != -1) {
      int colonPos = json.indexOf(":", vibrationPos);
      String afterColon = json.substring(colonPos + 1);
      afterColon.trim();
      bool isTrue = (afterColon.indexOf("true") == 0 || afterColon.indexOf("\"true\"") == 0);
      bool isFalse = (afterColon.indexOf("false") == 0 || afterColon.indexOf("\"false\"") == 0);
      if(isTrue) vibrationEnabled = true;
      else if(isFalse) vibrationEnabled = false;
    }
    
    // Парсимо LED
    int ledPos = json.indexOf("\"led\"");
    if (ledPos != -1) {
      int colonPos = json.indexOf(":", ledPos);
      String afterColon = json.substring(colonPos + 1);
      afterColon.trim();
      bool isTrue = (afterColon.indexOf("true") == 0 || afterColon.indexOf("\"true\"") == 0);
      bool isFalse = (afterColon.indexOf("false") == 0 || afterColon.indexOf("\"false\"") == 0);
      if(isTrue) ledEnabled = true;
      else if(isFalse) {
        ledEnabled = false;
        leds[0] = CRGB::Black;
        FastLED.show();
      }
    }
    
    saveSettings();
  }
  
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleConnect() {
  if(checkExit()) return;
  
  // Ввімкнемо WiFi при першому вході
  if(!wifiEnabled) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("GameOS +", "12345678");
    server.begin();
    wifiEnabled = true;
  }
  
  // Показуємо екран WiFi
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(35, 8, "WiFi ON");
  u8g2.drawHLine(0, 12, 128);
  
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(15, 24, "SSID: GameOS +");
  u8g2.drawStr(15, 34, "Pass: 12345678");
  u8g2.drawStr(15, 44, "IP: 192.168.4.1");
  u8g2.drawStr(15, 54, "Press B exit");
  
  drawBattery();
  u8g2.sendBuffer();
  
  // Вихід при натисненні B
  if(btn(BTN_B)) {
    WiFi.mode(WIFI_OFF);
    server.stop();
    wifiEnabled = false;
    
    currentMode = MODE_OTHER;
    otherMenuIndex = 6;
    otherMenuPos = 0;
    vibro(40);
    delay(100);
  }
}

// ================= WiFi & BLE SCANNING =================

void handleGetMemory() {
  String json = "{";
  
  // Heap пам'ять
  json += "\"heap_free\":" + String(ESP.getFreeHeap()) + ",";
  json += "\"heap_total\":" + String(ESP.getHeapSize()) + ",";
  json += "\"heap_percent\":" + String((ESP.getFreeHeap() * 100) / ESP.getHeapSize()) + ",";
  
  // PSRAM (якщо є)
  json += "\"psram_free\":" + String(ESP.getFreePsram()) + ",";
  json += "\"psram_total\":" + String(ESP.getPsramSize()) + ",";
  
  // Flash пам'ять
  json += "\"flash_size\":" + String(ESP.getFlashChipSize()) + ",";
  json += "\"sketch_size\":" + String(ESP.getSketchSize()) + ",";
  json += "\"sketch_free\":" + String(ESP.getFreeSketchSpace()) + ",";
  json += "\"sketch_percent\":" + String((ESP.getSketchSize() * 100) / (ESP.getSketchSize() + ESP.getFreeSketchSpace()));
  
  json += "}";
  server.send(200, "application/json", json);
}

void handleScanWiFi() {
  String json = "[";
  
  // Сканування WiFi мереж
  int n = WiFi.scanNetworks(false, false, 5000);
  
  bool first = true;
  for (int i = 0; i < n; ++i) {
    if (!first) json += ",";
    json += "{\"ssid\":\"" + WiFi.SSID(i) + "\",\"rssi\":" + String(WiFi.RSSI(i)) + ",\"security\":\"";
    
    uint8_t sec = WiFi.encryptionType(i);
    if (sec == WIFI_AUTH_OPEN) {
      json += "Open";
    } else if (sec == WIFI_AUTH_WEP) {
      json += "WEP";
    } else if (sec == WIFI_AUTH_WPA_PSK) {
      json += "WPA";
    } else if (sec == WIFI_AUTH_WPA2_PSK) {
      json += "WPA2";
    } else if (sec == WIFI_AUTH_WPA_WPA2_PSK) {
      json += "WPA/WPA2";
    } else if (sec == WIFI_AUTH_WPA3_PSK) {
      json += "WPA3";
    } else {
      json += "Unknown";
    }
    json += "\"}";
    first = false;
  }
  
  json += "]";
  server.send(200, "application/json", json);
}

void handleScanBLE() {
  String json = "[";
  
  // Запускаємо BLE сканування
  BLEDevice::init("");
  BLEScan* pBLEScan = BLEDevice::getScan();
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(100);
  
  // Сканування 5 секунд
  BLEScanResults foundDevices = pBLEScan->start(5, false);
  
  bool first = true;
  int count = foundDevices.getCount();
  
  for (int i = 0; i < count; i++) {
    BLEAdvertisedDevice device = foundDevices.getDevice(i);
    
    if (!first) json += ",";
    
    // Спочатку беремо назву з getName()
    String name = "";
    std::string deviceNameStd = device.getName();
    
    // Перевіряємо чи є назва (правильна перевірка)
    if (deviceNameStd.length() > 0) {
      // Копіюємо символи по одному
      for (int j = 0; j < deviceNameStd.length() && j < 100; j++) {
        char c = deviceNameStd[j];
        if (c >= 32 && c < 127) {  // Тільки видимі символи
          name += c;
        }
      }
    }
    
    // Якщо імені немає, шукаємо у advertisement data
    if (name.length() == 0) {
      // Спробуємо отримати з advertisement найменування
      if (device.haveManufacturerData()) {
        // Просто беремо МАК адресу як резервну назву
        name = "";
      }
      
      // Якщо все ще немає - показуємо MAC
      if (name.length() == 0) {
        std::string addr = device.getAddress().toString();
        // Форматуємо адресу як читаєму назву
        name = "Device_";
        // Беремо останні 3 байта MAC для унікальності
        if (addr.length() >= 6) {
          name += String(addr[12]);
          name += String(addr[13]);
          name += String(addr[15]);
          name += String(addr[16]);
          name += String(addr[18]);
          name += String(addr[19]);
        }
      }
    }
    
    // Отримуємо адресу
    std::string deviceAddress = device.getAddress().toString();
    String address = "";
    for (int j = 0; j < deviceAddress.length(); j++) {
      address += deviceAddress[j];
    }
    
    int rssi = device.getRSSI();
    
    // Очищуємо спеціальні символи в JSON
    String safeName = "";
    for (int j = 0; j < name.length(); j++) {
      char c = name[j];
      if (c == '"') {
        safeName += "\\\"";
      } else if (c == '\\') {
        safeName += "\\\\";
      } else if (c == '\n') {
        safeName += "\\n";
      } else if (c == '\r') {
        safeName += "\\r";
      } else if (c >= 32 && c < 127) {
        safeName += c;
      }
    }
    
    // Якщо ім'я все ще пусте - показуємо адресу коротко
    if (safeName.length() == 0) {
      safeName = "Device_" + address.substring(12);
    }
    
    json += "{\"name\":\"" + safeName + "\"";
    json += ",\"address\":\"" + address + "\"";
    json += ",\"rssi\":" + String(rssi);
    json += "}";
    
    first = false;
  }
  
  pBLEScan->clearResults();
  BLEDevice::deinit(false);
  
  json += "]";
  server.send(200, "application/json", json);
}

// ================= TXT VIEWER =================

void wrapAndStoreLine(String text) {
  u8g2.setFont(u8g2_font_5x7_tf);
  
  // Видаляємо HTML теги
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
  
  int lineCount = 0;
  int startIdx = 0;
  int maxWidth = TXT_VIEWER_MAX_WIDTH;
  
  while (startIdx < cleanText.length() && lineCount < 128) {
    int bestBreakIdx = startIdx;
    int currentWidth = 0;
    int idx = startIdx;
    
    // Пропускаємо лідуючі пробіли
    while (idx < cleanText.length() && cleanText[idx] == ' ') {
      idx++;
    }
    startIdx = idx;
    
    // Беремо слова або частини слів
    while (idx < cleanText.length() && cleanText[idx] != '\n') {
      int wordStart = idx;
      
      // Знаходимо кінець слова (пробіл або кінець тексту)
      while (idx < cleanText.length() && cleanText[idx] != ' ' && cleanText[idx] != '\n') {
        idx++;
      }
      
      String word = cleanText.substring(wordStart, idx);
      int wordWidth = u8g2.getUTF8Width(word.c_str());
      
      // ПЕРШЕ слово на рядку - беремо навіть якщо воно широше за maxWidth
      if (bestBreakIdx == startIdx) {
        // Якщо слово занадто широке, ломаємо його по символам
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
          if (charIdx == 0) charIdx = 1; // Мінімум 1 символ
          bestBreakIdx = wordStart + charIdx;
          currentWidth = accWidth;
        } else {
          bestBreakIdx = idx;
          currentWidth = wordWidth;
        }
      } else {
        // НЕ перше слово - чи воно влізає зі пробілом?
        int spaceWidth = 5; // приблизна ширина пробілу
        if (currentWidth + spaceWidth + wordWidth <= maxWidth) {
          bestBreakIdx = idx;
          currentWidth += spaceWidth + wordWidth;
        } else {
          // Не влізає - переносимо на наступний рядок
          break;
        }
      }
      
      // Пропускаємо пробіли
      while (idx < cleanText.length() && cleanText[idx] == ' ') {
        idx++;
      }
    }
    
    // Якщо натрапили на \n
    if (idx < cleanText.length() && cleanText[idx] == '\n') {
      bestBreakIdx = idx;
      idx++;
    }
    
    // Якщо нічого не взяли
    if (bestBreakIdx == startIdx && idx > startIdx) {
      bestBreakIdx = startIdx + 1;
    }
    
    String line = cleanText.substring(startIdx, bestBreakIdx);
    if (line.endsWith("\n")) {
      line.remove(line.length() - 1);
    }
    
    // Видаляємо trailing пробіли
    while (line.endsWith(" ")) {
      line = line.substring(0, line.length() - 1);
    }
    
    // Додаємо рядок
    if (line.length() > 0) {
      txtViewerLines[lineCount] = line;
      lineCount++;
    }
    
    startIdx = bestBreakIdx;
    while (startIdx < cleanText.length() && cleanText[startIdx] == '\n') {
      startIdx++;
    }
  }
  
  txtViewerLineCount = lineCount;
}

// -----------------------------------------------------------------------------
// Additional helper functions for the TXT viewer
//
// The original wrapAndStoreLine(String text) function reads an entire file
// into a single String and then processes it for word‑wrapping.  On memory
// constrained microcontrollers this can lead to heap fragmentation or
// exhaustion when the file size is large, causing the system to crash when
// entering the text viewer.  To avoid this we process the file line by line
// and append wrapped lines to the global txtViewerLines array.  This way
// memory usage stays bounded by the number of lines displayed rather than
// scaling with the file size.

// Append a single line of text to txtViewerLines, performing word wrapping.
// This function does not reset txtViewerLineCount; it simply adds one or more
// wrapped lines to the buffer.  It removes HTML tags and breaks long words
// exactly like wrapAndStoreLine(), but appends to the existing content.
void wrapAndAppendLine(String text) {
  u8g2.setFont(u8g2_font_5x7_tf);
  // Remove HTML tags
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
    // Skip leading spaces
    while (idx < cleanText.length() && cleanText[idx] == ' ') {
      idx++;
    }
    startIdx = idx;
    // Build line until reaching max width or newline
    while (idx < cleanText.length() && cleanText[idx] != '\n') {
      int wordStart = idx;
      // Find end of word
      while (idx < cleanText.length() && cleanText[idx] != ' ' && cleanText[idx] != '\n') {
        idx++;
      }
      String word = cleanText.substring(wordStart, idx);
      int wordWidth = u8g2.getUTF8Width(word.c_str());
      if (bestBreakIdx == startIdx) {
        // First word on the line; take it even if wider than maxWidth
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
        // Subsequent word; include preceding space width (~5 pixels)
        int spaceWidth = 5;
        if (currentWidth + spaceWidth + wordWidth <= maxWidth) {
          bestBreakIdx = idx;
          currentWidth += spaceWidth + wordWidth;
        } else {
          break;
        }
      }
      // Skip spaces
      while (idx < cleanText.length() && cleanText[idx] == ' ') {
        idx++;
      }
    }
    // If newline encountered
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
    // Remove trailing spaces
    while (line.endsWith(" ")) {
      line = line.substring(0, line.length() - 1);
    }
    // Append line if not empty
    if (line.length() > 0 && txtViewerLineCount < 128) {
      txtViewerLines[txtViewerLineCount] = line;
      txtViewerLineCount++;
    }
    startIdx = bestBreakIdx;
    // Skip subsequent spaces
    while (startIdx < cleanText.length() && cleanText[startIdx] == ' ') {
      startIdx++;
    }
  }
}

// Read an entire text file line by line and append wrapped lines to
// txtViewerLines.  This resets txtViewerLineCount at the beginning to
// guarantee that old content is discarded.  It processes at most 128
// logical lines (after word wrapping) to avoid overfilling the buffer.
void wrapAndStoreFile(File f) {
  txtViewerLineCount = 0;
  while (f.available() && txtViewerLineCount < 128) {
    // read a single line (up to newline) without allocating the entire file
    String raw = f.readStringUntil('\n');
    wrapAndAppendLine(raw);
  }
}

void drawTxtViewer() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_tf);
  
  // Заголовок з назвою файлу
  u8g2.drawStr(2, 8, txtViewerCurrentFile.c_str());
  u8g2.drawHLine(0, 10, 128);
  
  // Розраховуємо скільки рядків помістится на екран
  int linesPerScreen = (TXT_VIEWER_BOTTOM - TXT_VIEWER_TOP) / TXT_VIEWER_FONT_HEIGHT;
  
  // Обмежуємо скрол
  int maxScroll = max(0, txtViewerLineCount - linesPerScreen);
  txtViewerScroll = constrain(txtViewerScroll, 0, maxScroll);
  
  // Рисуємо рядки - базова лінія для drawStr
  for (int i = 0; i < linesPerScreen && (txtViewerScroll + i) < txtViewerLineCount; i++) {
    int y = TXT_VIEWER_TOP + i * TXT_VIEWER_FONT_HEIGHT + 7;  // +7 для baseline 5x7 шрифту
    String line = txtViewerLines[txtViewerScroll + i];
    
    if (line.length() > 0) {
      u8g2.drawStr(TXT_VIEWER_LEFT, y, line.c_str());
    }
  }
  
  // Одна лінія розділу перед навігацією
  u8g2.drawHLine(0, 56, 128);
  
  // Навігація внизу - чітко розподілена
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(5, 63, "<");    // LEFT - попередній
  u8g2.drawStr(20, 63, "^");   // UP - вверх
  u8g2.drawStr(35, 63, "v");   // DOWN - вниз
  u8g2.drawStr(50, 63, ">");   // RIGHT - наступний
  
  // Батарейка справа
  drawBattery();
  u8g2.sendBuffer();
}

// ================= TXT READER HELPERS =================

static void txtDrawPageFrom(uint32_t startPos, uint32_t &outNextPos) {
  outNextPos = startPos;
  if (!txtFileOpen) return;

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);

  // header
  u8g2.drawUTF8(2, 8, txtViewerCurrentFile.c_str());
  u8g2.drawHLine(0, 10, 128);

  // Малюємо рядки починаючи з txtViewerCurrentLine
  int y = TXT_VIEWER_TOP + 7; // baseline
  
  for (int i = 0; i < TXT_VIEWER_LINES_PER_PAGE && (txtViewerCurrentLine + i) < txtFileLinesTotal; i++) {
    if (y > TXT_VIEWER_BOTTOM) break;
    
    u8g2.drawUTF8(TXT_VIEWER_LEFT, y, txtFileLines[txtViewerCurrentLine + i].c_str());
    y += TXT_VIEWER_FONT_HEIGHT;
  }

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
    vibro(60);
    return;
  }

  // Встановлюємо шрифт для правильного розрахунку ширини
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);

  // Завантажуємо весь файл в масив рядків
  txtFileLinesTotal = 0;
  while (txtFile.available() && txtFileLinesTotal < 512) {
    String line = txtFile.readStringUntil('\n');
    if (line.endsWith("\r")) line.remove(line.length() - 1);
    
    // Перевіряємо чи рядок влізає
    int lineWidth = u8g2.getUTF8Width(line.c_str());
    
    if (lineWidth <= TXT_VIEWER_MAX_WIDTH) {
      // Рядок влізає повністю
      txtFileLines[txtFileLinesTotal] = line;
      txtFileLinesTotal++;
    } else {
      // Рядок не влізає - розбиваємо по символах
      int byteIdx = 0;
      int len = line.length();
      
      while (byteIdx < len && txtFileLinesTotal < 512) {
        String chunk = "";
        
        // Додаємо символи по одному поки влізають
        while (byteIdx < len) {
          // Знаходимо початок наступного UTF-8 символу
          int nextIdx = byteIdx + 1;
          
          // Якщо це багатобайтовий UTF-8 символ, пропускаємо продовження байти
          while (nextIdx < len && (line.charAt(nextIdx) & 0xC0) == 0x80) {
            nextIdx++;
          }
          
          // Пробуємо додати цей символ
          String testChunk = line.substring(byteIdx, nextIdx);
          String combined = chunk + testChunk;
          
          // Перевіряємо чи влізає
          if (u8g2.getUTF8Width(combined.c_str()) > TXT_VIEWER_MAX_WIDTH) {
            // Не влізає - зупиняємось
            if (chunk.length() == 0) {
              // Навіть один символ не влізає - все одно додаємо
              chunk = testChunk;
              byteIdx = nextIdx;
            }
            break;
          }
          
          // Влізає - додаємо
          chunk = combined;
          byteIdx = nextIdx;
        }
        
        // Зберігаємо chunk якщо він не пустий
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
  vibro(40);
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

  // Scroll DOWN - один рядок
  if (btn(BTN_DOWN) && now - txtKeyT > 140) {
    if (txtViewerCurrentLine < txtFileLinesTotal - TXT_VIEWER_LINES_PER_PAGE) {
      txtViewerCurrentLine++;
    }
    vibro(15);
    txtKeyT = now;
  }

  // Scroll UP - один рядок
  if (btn(BTN_UP) && now - txtKeyT > 140) {
    if (txtViewerCurrentLine > 0) {
      txtViewerCurrentLine--;
    }
    vibro(15);
    txtKeyT = now;
  }

  // BACK (B)
  if (btn(BTN_B) && now - txtKeyT > 160) {
    txtFileOpen = false;
    txtViewerCurrentLine = 0;

    currentMode = MODE_FILES;
    vibro(40);
    txtKeyT = now;
    delay(120);
    return;
  }

  // Малюємо сторінку
  uint32_t dummy = 0;
  txtDrawPageFrom(0, dummy);
}



// ================= FILES BROWSER HELPERS =================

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
        // пропускаємо "системне"
        if (strstr(nm, "/.") == nullptr && nm[0] != '.') {
          // Додатково пропускаємо системні файли
          const char* view = (nm[0] == '/') ? (nm + 1) : nm;
          
          // Фільтруємо системні файли (data.db, *.db, тощо)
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
  vibro(12);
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

// ================= FILES MENU =================

void handleFiles() {
  if (checkExit()) return;

  // build list once when entering
  if (!fbBuilt) {
    fbBuildList();
    fbKeyT = millis();
  }

  unsigned long now = millis();

  // navigation with debounce + repeat
  if (btn(BTN_UP) && now - fbKeyT > 130) {
    fbNavStep(-1);
    fbKeyT = now;
    fbRepeatT = now;
    fbRepeatDir = -1;
  } else if (btn(BTN_DOWN) && now - fbKeyT > 130) {
    fbNavStep(+1);
    fbKeyT = now;
    fbRepeatT = now;
    fbRepeatDir = +1;
  }

  // repeat while holding
  if (fbRepeatDir != 0) {
    if ((fbRepeatDir < 0 && !btn(BTN_UP)) || (fbRepeatDir > 0 && !btn(BTN_DOWN))) {
      fbRepeatDir = 0;
    } else if (now - fbRepeatT > 260) { // first repeat delay
      fbNavStep(fbRepeatDir);
      fbRepeatT = now - 160;            // speed up next repeats
    } else if (now - fbRepeatT > 90 && now - fbKeyT > 180) {
      fbNavStep(fbRepeatDir);
      fbRepeatT = now;
    }
  }

  // open file
  if (btn(BTN_A) && now - fbKeyT > 150) {
    if (fbCount > 0) txtOpenForRead(fbNames[fbIndex]);
    fbKeyT = now;
    delay(120);
    return;
  }

  // back
  if (btn(BTN_B) && now - fbKeyT > 150) {
    currentMode = MODE_OTHER;
    otherMenuIndex = 6;
    otherMenuPos = 0;
    vibro(40);
    fbKeyT = now;
    delay(120);
    return;
  }

  // optional refresh on RIGHT
  if (btn(BTN_RIGHT) && now - fbKeyT > 220) {
    fbBuilt = false;
    fbBuildList();
    vibro(25);
    fbKeyT = now;
    delay(120);
    return;
  }

  // draw list
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  u8g2.drawUTF8(46, 7, "FILES");
  u8g2.drawHLine(0, 9, 128);

  if (!fbBuilt) {
    u8g2.drawUTF8(32, 32, "Loading...");
  } else if (fbCount == 0) {
    u8g2.drawUTF8(35, 32, "No files");
  } else {
    fbPos += (fbIndex - fbPos) * 0.5f;

    const int itemsPerPage = 5;
    int pageStart = (fbIndex / itemsPerPage) * itemsPerPage;
    int pageEnd = min(pageStart + itemsPerPage, (int)fbCount);

    for (int i = pageStart; i < pageEnd; i++) {
      int y = 19 + (i - pageStart) * 10;
      fbDrawLineTrimmed(16, y, fbNames[i], 108);
    }

    int cursorY = 19 + (int)((fbPos - pageStart) * 10);
    u8g2.drawRFrame(6, cursorY - 7, 116, 9, 2);

    if (pageStart > 0) u8g2.drawUTF8(1, 19, "^");
    if (pageEnd < fbCount) u8g2.drawUTF8(1, 60, "v");
  }

  drawBattery();
  u8g2.sendBuffer();
}


// ================= ARKANOID GAME =================
namespace Arkanoid {
  #define PADDLE_WIDTH 20
  #define PADDLE_HEIGHT 4
  #define BALL_SIZE 3
  #define BRICK_ROWS 3
  #define BRICK_COLS 6
  #define BRICK_WIDTH 20
  #define BRICK_HEIGHT 6
  #define BRICK_SPACING 2

  int paddleX;
  int ballX, ballY;
  int ballSpeedX, ballSpeedY;
  bool bricks[BRICK_ROWS][BRICK_COLS];
  int lives;
  int score;
  bool gameRunning;
  bool showMenu = true;
  unsigned long lastBallUpdate = 0;

  void init() {
    paddleX = (128 - PADDLE_WIDTH) / 2;
    ballX = 64;
    ballY = 40;
    ballSpeedX = (random(2) ? 1 : -1);
    ballSpeedY = -2;
    lives = 1;  // Одне життя
    score = 0;
    gameRunning = true;
    lastBallUpdate = millis();

    for (int row = 0; row < BRICK_ROWS; row++) {
      for (int col = 0; col < BRICK_COLS; col++) {
        bricks[row][col] = true;
      }
    }
  }

  void drawPaddle() {
    u8g2.drawBox(paddleX, 56, PADDLE_WIDTH, PADDLE_HEIGHT);
  }

  void drawBall() {
    u8g2.drawDisc(ballX, ballY, BALL_SIZE);
  }

  void drawBricks() {
    for (int row = 0; row < BRICK_ROWS; row++) {
      for (int col = 0; col < BRICK_COLS; col++) {
        if (bricks[row][col]) {
          int x = col * (BRICK_WIDTH + BRICK_SPACING) + 2;
          int y = row * (BRICK_HEIGHT + BRICK_SPACING) + 8;
          u8g2.drawBox(x, y, BRICK_WIDTH, BRICK_HEIGHT);
        }
      }
    }
  }

  void moveBall() {
    unsigned long now = millis();
    if (now - lastBallUpdate < 30) return;
    lastBallUpdate = now;

    ballX += ballSpeedX;
    ballY += ballSpeedY;

    // Стіни - виштовхуємо м'яч щоб не застрявав
    if (ballX <= BALL_SIZE) {
      ballX = BALL_SIZE + 1;
      ballSpeedX = abs(ballSpeedX);
    }
    if (ballX >= 128 - BALL_SIZE) {
      ballX = 128 - BALL_SIZE - 1;
      ballSpeedX = -abs(ballSpeedX);
    }
    if (ballY <= BALL_SIZE) {
      ballY = BALL_SIZE + 1;
      ballSpeedY = abs(ballSpeedY);
    }

    // Зіткнення з платформою
    if (ballY + BALL_SIZE >= 56 && ballY - BALL_SIZE <= 56 + PADDLE_HEIGHT &&
        ballX + BALL_SIZE >= paddleX && ballX - BALL_SIZE <= paddleX + PADDLE_WIDTH &&
        ballSpeedY > 0) {  // тільки якщо летить вниз
      
      ballY = 56 - BALL_SIZE - 1;  // Виштовхуємо з платформи
      ballSpeedY = -2;              // Фіксована вертикальна швидкість вгору
      
      // Горизонтальний кут: від центру платформи
      // hitPos: від -PADDLE_WIDTH/2 до +PADDLE_WIDTH/2 (тобто -10..+10)
      int hitPos = ballX - (paddleX + PADDLE_WIDTH / 2);
      
      // Ділимо на 3 щоб дати діапазон -3..+3 але ЗАВЖДИ мін ±1
      ballSpeedX = hitPos / 3;
      
      // КЛЮЧОВИЙ ФІХ: якщо кут 0 (м'яч точно по центру) — рандомний напрям
      // Це виключає безкінечний вертикальний цикл
      if(ballSpeedX == 0) {
        ballSpeedX = (random(2) ? 1 : -1);
      }
      
      // Обмежуємо кут
      if(ballSpeedX > 3) ballSpeedX = 3;
      if(ballSpeedX < -3) ballSpeedX = -3;
      
      vibro(15);
    }

    // Столкновение с кирпичами
    for (int row = 0; row < BRICK_ROWS; row++) {
      for (int col = 0; col < BRICK_COLS; col++) {
        if (bricks[row][col]) {
          int x = col * (BRICK_WIDTH + BRICK_SPACING) + 2;
          int y = row * (BRICK_HEIGHT + BRICK_SPACING) + 8;

          if (ballX + BALL_SIZE > x && ballX - BALL_SIZE < x + BRICK_WIDTH &&
              ballY + BALL_SIZE > y && ballY - BALL_SIZE < y + BRICK_HEIGHT) {
            
            bricks[row][col] = false;
            score += 10;
            vibro(20);

            // Определяем сторону столкновения
            int overlapLeft = (ballX + BALL_SIZE) - x;
            int overlapRight = (x + BRICK_WIDTH) - (ballX - BALL_SIZE);
            int overlapTop = (ballY + BALL_SIZE) - y;
            int overlapBottom = (y + BRICK_HEIGHT) - (ballY - BALL_SIZE);

            int minOverlap = min(min(overlapLeft, overlapRight), min(overlapTop, overlapBottom));

            if (minOverlap == overlapLeft || minOverlap == overlapRight) {
              ballSpeedX = -ballSpeedX;
            } else {
              ballSpeedY = -ballSpeedY;
            }
            return;
          }
        }
      }
    }

    // Проигрыш жизни
    if (ballY >= 64) {
      lives--;
      if (lives > 0) {
        ballX = paddleX + PADDLE_WIDTH / 2;
        ballY = 40;
        ballSpeedX = (random(2) ? 1 : -1);
        ballSpeedY = -2;
      } else {
        gameRunning = false;
      }
    }
  }

  bool allBricksDestroyed() {
    for (int row = 0; row < BRICK_ROWS; row++) {
      for (int col = 0; col < BRICK_COLS; col++) {
        if (bricks[row][col]) return false;
      }
    }
    return true;
  }

  void run() {
    if (checkExit()) {
      currentMode = MODE_MENU;
      showMenu = true;
      return;
    }

    // Меню при входженні
    if (showMenu) {
      u8g2.clearBuffer();
      
      // Батарейка справа (першим)
      drawBattery();
      
      // Заголовок менше, щоб не накладалось
      u8g2.setFont(u8g2_font_ncenB12_tf);
      u8g2.drawStr(20, 20, "ARKANOID");
      
      u8g2.setFont(u8g2_font_5x7_tf);
      u8g2.drawHLine(0, 26, 128);
      
      u8g2.setCursor(30, 38);
      u8g2.print("A - Start");
      
      u8g2.setCursor(30, 50);
      u8g2.print("B - Exit");
      
      u8g2.sendBuffer();
      
      if (btn(BTN_A)) {
        showMenu = false;
        init();
        vibro(40);
        delay(200);
      }
      
      if (btn(BTN_B)) {
        // B = вийти з арканоїду
        currentMode = MODE_GAMES;
        gamesMenuIndex = 3;
        gamesMenuPos = 3;
        showMenu = true;
        vibro(40);
        delay(200);
        return;
      }
      
      delay(10);
      return;
    }

    if (!gameRunning && lives > 0) {
      gameRunning = true;
      init();
      return;
    }

    // Управление платформой
    if (btn(BTN_LEFT) && paddleX > 0) {
      paddleX -= 3;
    }
    if (btn(BTN_RIGHT) && paddleX < 128 - PADDLE_WIDTH) {
      paddleX += 3;
    }

    if (gameRunning) {
      moveBall();

      if (allBricksDestroyed()) {
        gameRunning = false;
        lives = -1; // Флаг победы
      }

      u8g2.clearBuffer();
      
      // Батарейка справа сверху
      u8g2.setFont(u8g2_font_5x7_tf);
      drawBattery();
      
      // Статистика зліва сверху (не перекривається з батарейкою)
      u8g2.setCursor(2, 8);
      u8g2.print("L:");
      u8g2.print(lives);
      
      u8g2.setCursor(50, 8);
      u8g2.print("Score:");
      u8g2.print(score);

      // Гра
      drawBricks();
      drawPaddle();
      drawBall();
      
      u8g2.sendBuffer();
    } else {
      // Экран окончания
      u8g2.clearBuffer();
      
      // Батарейка
      drawBattery();
      
      // Заголовок
      u8g2.setFont(u8g2_font_ncenB12_tf);
      if (lives < 0) {
        u8g2.drawStr(28, 18, "YOU WIN!");
      } else {
        u8g2.drawStr(18, 18, "GAME OVER");
      }

      // Рахунок
      u8g2.setFont(u8g2_font_5x7_tf);
      u8g2.setCursor(35, 35);
      u8g2.print("Score: ");
      u8g2.print(score);

      // Варіанти
      u8g2.setCursor(18, 50);
      u8g2.print("A:Menu");
      
      u8g2.setCursor(75, 50);
      u8g2.print("B:Play");

      u8g2.sendBuffer();

      // Ожидание выбора - A = Menu (вийти), B = Play (почати знову)
      static unsigned long gameOverTime = 0;
      if(gameOverTime == 0) gameOverTime = millis();
      
      if(millis() - gameOverTime > 300) {
        if (btn(BTN_A)) {
          // A = вийти в головне меню
          gameOverTime = 0;
          currentMode = MODE_MENU;
          showMenu = true;
          vibro(40);
          delay(200);
          return;
        }
        if (btn(BTN_B)) {
          // B = почати знову
          gameOverTime = 0;
          vibro(40);
          init();
          delay(200);
        }
      }
    }

    delay(10);
  }
}

// ================= SETUP =================
void setup() {
  pinMode(BTN_UP, INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_LEFT, INPUT_PULLUP);
  pinMode(BTN_RIGHT, INPUT_PULLUP);
  pinMode(BTN_A, INPUT_PULLUP);
  pinMode(BTN_B, INPUT_PULLUP);
  pinMode(VIBRO_PIN, OUTPUT);
  
  EEPROM.begin(512);
  loadSettings();
  
  FastLED.addLeds<WS2812, LED_PIN, GRB>(leds, NUM_LEDS);
  u8g2.begin();
  u8g2.enableUTF8Print();
  u8g2.setContrast(displayBrightness);
  
  initWebServer();
  
  Space::init();
  intro();
}

// Застосування поточного LED кольору відповідно до налаштувань
void applyMenuLed() {
  if(!ledEnabled) {
    leds[0] = CRGB::Black;
    return;
  }
  // Якщо є веб-команда - застосовуємо її
  if(webLedMode == 0) {
    leds[0] = CRGB::Black;
    return;
  }
  if(webLedMode > 0) {
    // webLedColor встановлено через веб
    uint8_t r = (webLedColor >> 16) & 0xFF;
    uint8_t g = (webLedColor >> 8) & 0xFF;
    uint8_t b = webLedColor & 0xFF;
    leds[0] = CRGB(r, g, b);
    return;
  }
  // Звичайне меню - відповідно до ledColorIndex
  if(ledColorIndex == 0) {
    // RAINBOW - плавна зміна кольору
    leds[0] = CHSV(millis() / 15, 255, 200);
  } else {
    leds[0] = CRGB(ledColorR[ledColorIndex], ledColorG[ledColorIndex], ledColorB[ledColorIndex]);
  }
}

void loop() {
  server.handleClient();
  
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
      Snake::run();
      break;
      
    case MODE_PONG:
      Pong::run();
      break;
      
    case MODE_SPACE:
      Space::run();
      break;
      
    case MODE_ARKANOID:
      Arkanoid::run();
      break;
      
    case MODE_CALCULATOR:
      handleCalculator();
      break;
      
    case MODE_TIMER:
      handleTimer();
      break;
      
    case MODE_STOPWATCH:
      handleStopwatch();
      break;
      
    case MODE_BATTERY_INFO:
      handleBatteryInfo();
      break;
      
    case MODE_FLASHLIGHT:
      handleFlashlight();
      break;
      
    case MODE_INFORMATION:
      handleInformation();
      break;
      
    case MODE_FILES:
      handleFiles();
      break;
      
    case MODE_FILES_VIEW:
      handleTxtViewer();
      break;
      
    case MODE_CONNECT:
      handleConnect();
      break;
    }

    FastLED.show();
    delay(10);
}