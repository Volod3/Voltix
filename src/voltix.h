// Voltix — спільні оголошення системи
// ──────────────────────────────────────────────────────────────────────────────
// Сюди підключаються всі модулі: ігри (games/*.cpp), системні файли (system/*.cpp)
// та ядро (vmain.cpp). Визначення змінних і функцій — у vmain.cpp та system/*.cpp,
// тут лише extern-оголошення.
#pragma once

#include <Arduino.h>
#include <U8g2lib.h>
#include <EEPROM.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
void loopAlive();                              // «головний цикл живий»: crash.cpp стежить і перезапускає завислу приставку
#define esp_task_wdt_reset() loopAlive()
#include <math.h>
#include "config.h"
#include "system/audio.h"
#include "system/display.h"
#include "system/settings.h"
#include "system/ui.h"
#include "system/icons.h"
#if CFG_USE_NEOPIXEL
 #include <Adafruit_NeoPixel.h>
#endif

// ── Режими ────────────────────────────────────────────────────────────────────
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
 , MODE_INTERNET
 , MODE_BLUETOOTH
 , MODE_ARDUBOY
 , MODE_AI
 , MODE_RECORDER
 , MODE_NOTES
 , MODE_QR
 , MODE_DICE
 , MODE_MORSE
 , MODE_APPS
 , MODE_USBPC
 , MODE_TANKS
 , MODE_MUSIC
 , MODE_TERMINAL
 , MODE_TOYS
 , MODE_BLOCKS, MODE_2048
 , MODE_FRIENDS, MODE_MYGAMES
 , MODE_COUNT
};

// ── Дисплей, LED ──────────────────────────────────────────────────────────────
extern VoltixDisplay u8g2;
#if CFG_USE_NEOPIXEL
// show() просять по кілька разів за кадр, а кожна відправка заново запускає драйвер RMT.
// Шлемо лише тоді, коли колір справді змінився.
class StatusLed : public Adafruit_NeoPixel {
public:
  using Adafruit_NeoPixel::Adafruit_NeoPixel;
  void show() {
    uint16_t n = numPixels() * 3; const uint8_t* p = getPixels();
    if (p && n <= sizeof sent) { if (valid && !memcmp(sent, p, n)) return; memcpy(sent, p, n); valid = true; }
    Adafruit_NeoPixel::show();
  }
  void begin() { valid = false; Adafruit_NeoPixel::begin(); }
private:
  uint8_t sent[12]; bool valid = false;
};
extern StatusLed strip;
#endif

// ── Стан системи ─────────────────────────────────────────────────────────────
extern GameMode currentMode;
extern unsigned long exitLockUntil;
extern unsigned long lastMenuPress;
extern int gamesMenuIndex;
extern float gamesMenuPos;
extern int displayBrightness;
extern bool vibrationEnabled;
extern bool ledEnabled;
extern uint8_t ledBrightness;
extern uint8_t buzVol;
extern uint8_t buzPin;
extern uint32_t _flashDur;

// ── Кнопки, вихід ────────────────────────────────────────────────────────────
bool btn(uint8_t pin);
bool checkExit();
bool isGameMode();
void sysWake();                  // скинути таймер заставки (активність)

// ── Інтерфейс ────────────────────────────────────────────────────────────────
void drawBattery();
float readBattery();
int getBatteryPercent();
void drawPageArrows(bool canUp, bool canDown);

// ── LED ──────────────────────────────────────────────────────────────────────
void setLed(uint8_t r, uint8_t g, uint8_t b);
void resetLed();
void ledFlash(uint8_t r, uint8_t g, uint8_t b, uint16_t ms);
bool ledFlashUpdate();
void ledEffectCyan();
void ledEffectRainbow();
void ledEffectPulse(uint16_t hue);
void ledEffectStrobe(uint32_t color);
void ledEffectFire();
void ledEffectTwinkle();
void ledEffectLava();
void ledEffectAurora();
void ledEffectComet();

// ── Вібро (без мотора — коротким звуком) ─────────────────────────────────────
void vibro(uint16_t ms);
void vibroMenu(uint16_t ms);
void vibroGame(uint16_t ms);

// ── Звуки (system/sounds.cpp) ────────────────────────────────────────────────
void _menuBeep(uint16_t freq, uint8_t vol, uint8_t ms);
void menuNavBeep();
void menuSelectBeep();
void menuBackBeep();
void buzTone(uint16_t freq, uint16_t ms);
void buzOff();
void buzToneRaw(uint16_t freq);
void sndSnakeEat();   void sndSnakeDie();   void sndSnakeWin();
void sndSnakeStart(); void sndSnakeTurn();
void sndPongWall();   void sndPongPaddle(); void sndPongScore();
void sndPongLose();   void sndPongStart();
void sndSpaceShoot(); void sndSpaceKill();  void sndSpaceHit();
void sndSpaceBreak(); void sndSpaceLevel(); void sndSpaceStart(); void sndSpaceOver();
void sndArkBrick();   void sndArkBreak();   void sndArkPaddle();  void sndArkWall();
void sndArkLose();    void sndArkWin();     void sndArkPowerup(); void sndArkPause();
void sndArkStart();
void sndCalcKey();    void sndCalcOp();     void sndCalcEqual();  void sndCalcError();
void sndCalcClear();
void sndTimerStart(); void sndTimerAlarm(); void sndTimerTick();
void sndSwStart();    void sndSwStop();     void sndSwReset();
void sndFlashOn();    void sndFlashOff();
void sndBatLow();     void sndBatFull();

// ── Ігри (games/*.cpp) ───────────────────────────────────────────────────────
void gameSnakeReset();    void gameSnakeRun();
void gamePongReset();     void gamePongRun();
void gameSpaceInit();     void gameSpaceReset();    void gameSpaceRun();
void gameArkanoidReset(); void gameArkanoidRun();   int gameArkanoidLives();
void gameHopperReset();   void gameHopperRun();
void gameFlappyReset();   void gameFlappyRun();

// ── Навігація (system/nav.cpp) ───────────────────────────────────────────────
void navGo(GameMode m);          // перейти глибше (запам'ятовує, звідки)
void navBack();                  // повернутися туди, звідки прийшли
bool navSettled();               // false — режим змінили посеред кадру, вхід ще попереду
bool navJustEntered();           // перший кадр після входу в режим
void navUpdate();                // викликає loop() — переходи між екранами
GameMode navParent(GameMode m);

// ── Запуск (system/boot.cpp) ─────────────────────────────────────────────────
void bootRecoveryCheck();        // утримати B при увімкненні — меню відновлення
void bootIntro();                // заставка
void bootBiosCheck();            // BIOS: ← і → під час увімкнення
void bootButtonTest();           // тест кнопок (відновлення, режим розробника)
extern bool bootSafeMode;

void systemLoop();               // мережа, Bluetooth, живлення, збереження — також із вікон, що чекають відповіді

// ── Інструменти для заліза (apps/hw_tools.cpp) ───────────────────────────────
enum ToolMode { TOOL_MENU, TOOL_TV, TOOL_LED, TOOL_STRIP, TOOL_SERVO, TOOL_GPIO, TOOL_AIR, TOOL_MELODY };
extern ToolMode toolMode;
void hwToolStart(int m);
bool hwToolRun();                // false — інструмент закрили
void hwToolStop();               // звільнити піни і звук

// ── Чорний ящик (system/crash.cpp) ───────────────────────────────────────────
void crashTrack();
void crashCheckOnBoot();
void crashGuardBegin();
void crashShowToast();
const char* modeName(int m);
