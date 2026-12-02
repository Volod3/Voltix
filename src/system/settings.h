// Voltix — розширені налаштування (NVS / Preferences)
// Старі налаштування (яскравість, звук, піни, калібрування) лишились в EEPROM 0..19,
// нові живуть тут: так оновлення прошивки не збиває збережене.
#pragma once
#include <Arduino.h>
#include "../config.h"

struct VoltixSettings {
  uint8_t dispSpeed  = 1;     // 0=400 кГц, 1=800 кГц, 2=1 МГц
  uint8_t fpsCap     = 1;     // 0=30, 1=60, 2=без обмеження
  bool    showFps    = false; // лічильник кадрів у куті
  uint8_t animSpeed  = 1;     // 0=плавно, 1=звичайно, 2=швидко, 3=без анімацій
  uint8_t audioOut   = 0;     // AudioOut
  uint8_t auxPin     = AUX_PIN_DEFAULT;
  char    theme[24]  = "default";
  bool    bootSound  = true;
  bool    autoConnect = true; // підключатись до збереженої мережі при старті
  bool    apOnBoot   = false; // точка доступу при старті
  char    apSsid[33] = "GameOS";
  char    apPass[65] = "12345678";
  char    city[32]   = "";    // для погоди; порожньо — за IP
  int8_t  tzHours    = 2;     // часовий пояс (Київ = +2, влітку +3 — див. dst)
  bool    dst        = true;  // літній час
  bool    clock24    = true;
  uint8_t keyRepeat  = 1;     // 0=повільно 1=звичайно 2=швидко
  bool    irRxFilter = true;  // відсікати шум ІЧ-приймача
  bool    eggsFound[8] = {};  // знайдені пасхалки
  bool    devMode    = false; // «режим розробника» (7 натискань на версію в About)
  // ── v4.1 (нові поля — лише в кінець, старі збереження читаються як є) ──
  uint8_t gameSpeed  = 1;     // 0=повільно 1=звичайно 2=швидко (не залежить від к/с)
  bool    gameSound  = true;  // звуки в іграх
  bool    gameLed    = true;  // світлодіод реагує на гру
  bool    showClock  = false; // годинник у шапці головного меню (коли є час з інтернету)
  bool    lowBatWarn = true;  // сповіщення «батарея сідає»
  bool    menuStars  = true;  // зорі й метеори на головному екрані
  bool    bootLogo   = true;  // анімація логотипа GameOS при старті
  bool    usbHost    = false; // Ultra: USB-C як хост для клавіатури/миші (Serial по USB вимикається)
  uint8_t aiProvider = 0;     // для асистента Custom: 0 Pollinations, 1 OpenRouter, 2 Groq, 3 Google, 4 Mistral
  char    aiModel[48] = "openai";
  char    aiKey[120] = "";   // ключ для OpenRouter / Groq (безкоштовний)
  uint8_t aiBot      = 0;     // вибраний асистент (ai.h: ChatGPT, Gemini, …)
  // ── v4.2: вигляд і поведінка ──
  bool    listAnim   = true;  // пункти списків з'являються по черзі
  uint8_t cursorStyle = 0;    // 0 — заливка, 1 — рамка
  uint8_t transStyle = 0;     // переходи між екранами: 0 ковзання, 1 розчинення, 2 без
  bool    keyClick   = true;  // звук навігації (клацання)
  uint8_t toastTime  = 1;     // сповіщення: 0 коротко, 1 звичайно, 2 довго
  uint8_t startScreen = 0;    // після запуску: 0 головне меню, 1 ігри, 2 програми
  uint8_t ssStyle    = 0;     // заставка: 0 логотип, що літає, 1 чорний екран
  bool    batPercent = true;  // відсоток батареї в рядку стану
};

extern VoltixSettings vs;
void settingsLoad();
void settingsSave();

// Збережені Wi-Fi мережі (до 5)
struct SavedNet { char ssid[33]; char pass[65]; };
int  netSavedCount();
bool netSavedGet(int i, SavedNet& out);
bool netSavedFind(const char* ssid, SavedNet& out);
void netSavedPut(const char* ssid, const char* pass);   // нова — на початок списку
void netSavedForget(const char* ssid);
