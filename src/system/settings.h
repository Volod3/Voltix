// Voltix — розширені налаштування (NVS / Preferences)
// Старі налаштування (яскравість, звук, піни, калібрування) лишились в EEPROM 0..19,
// нові живуть тут: так оновлення прошивки не збиває збережене.
#pragma once
#include <Arduino.h>
#include "../config.h"

struct VoltixSettings {
#if defined(BOARD_ULTRA)
  uint8_t dispSpeed  = 2;     // 0=400 кГц, 1=800 кГц, 2=1 МГц
#else
  uint8_t dispSpeed  = 1;
#endif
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
  uint8_t ssStyle    = 8;     // заставка: SV_* із savers.h (8 — усі по черзі)
  bool    batPercent = true;  // відсоток батареї в рядку стану
  // ── v5.0 ──
  uint16_t batCap    = 360;   // місткість акумулятора, мА·год (Ultra уточнює сама)
  bool    batCapKnown = false; // місткість уже виміряна (або введена вручну)
  uint8_t padMode    = 0;     // Arduboy: 0 — справжній чип Pro Micro, 1 — емулятор
  bool    btOnBoot   = false; // вмикати Bluetooth при старті
  uint8_t verSeen    = 0;     // яку версію «Що нового» вже показали
  uint8_t aiStyle    = 0;     // відповіді ШІ: 0 коротко, 1 звичайно, 2 докладно
  bool    kbdHints   = true;  // підказки слів на клавіатурі
  uint8_t stripN     = 16;    // LED-стрічка: скільки світлодіодів, ефект, яскравість %
  uint8_t stripFx    = 0;
  uint8_t stripBr    = 35;
  // ── v5.1: живлення ──
  uint8_t powerSave  = 1;     // економія: 0 вимкнено, 1 сама при 20% заряду, 2 завжди від акумулятора
  uint8_t autoOff    = 3;     // автовимкнення без діла: 0 ніколи, 1 5 хв, 2 10, 3 30, 4 60
  // ── v5.2 ──
  uint8_t panelTile  = 0;     // перша кнопка верхньої панелі: 0 звук, 1 термінал, 2 ШІ, 3 свої програми, 4 інверсія
  bool    hogWarn    = true;  // «Are you crazy?» — коли споживання понад HOG_MA[hogAt]
  bool    aiAgent    = true;  // ШІ може писати програми й виконувати команди (питає дозволу)
  char    rootPass[24] = "";  // пароль sudo; порожньо — лише підтвердження
  // ── v5, грудень 2026 ──
  uint16_t v33Half   = 0;     // лінія 3.3 В: скільки мВ показує вільний пін, коли на лінії рівно 3.30 (0 — ще не мірялось)
  uint8_t stripPin   = HAS_PSRAM ? 3 : 1;     // LED-стрічка / зовнішній світлодіод: номер у списку пінів інструмента
  bool    expDisk    = false; // минулого разу на EXP була карта пам'яті — шукати її вже при старті
  uint8_t stripOrder = 0;     // порядок кольорів: 0 GRB, 1 RGB, 2 BRG
  bool    abLogo     = false; // ігри Arduboy на чипі: показувати напис ARDUBOY при старті гри (без нього гра починається на ~2 с раніше)
  uint8_t modPin[16] = {};    // дроти модулів на EXP (modpins.h): 0 — звичайний контакт, 1–5 — вибраний людиною
  // ── v5, 31 грудня 2026 (нове поле має означати «за замовчуванням» нулем: на його місці міг бути вирівнювальний байт) ──
  uint16_t tips      = 0;     // підказки, які показуємо лише раз (біт на кожну): 0 — «безкоштовний ШІ може зберігати запитання», 1–2 — бібліотека Arduboy
  uint8_t abView     = 0;     // меню ігор Arduboy: 0 — слайди на весь екран, 1 — простий список
  uint8_t ledCalm    = 0;     // 1 — світлодіод не відгукується на події (повідомлення, перемоги, завантаження)
  uint8_t ssDark     = 0;     // від акумулятора заставка гасне зовсім: 0 через 5 хв, 1 через хвилину, 2 через 15, 3 ніколи
  uint8_t ledFixed   = 0;     // 0 — у кожного екрана свій настрій світла, 1 — скрізь у меню вибраний ефект (ledColorIndex)
  uint8_t imuAxis    = 0;     // куди дивиться гіроскоп: 0 — ще не питали, 1–6 — яка його вісь праворуч (x, −x, y, −y, z, −z)
  uint8_t hogAt      = 0;     // з якого струму обурюється персонаж: 0 — 300 мА, далі HOG_MA
  uint8_t mouseSpd   = 0;     // швидкість курсора мишки 1–5; 0 — звичайна (3)
};
static const uint16_t HOG_MA[7] = {300, 200, 250, 300, 350, 400, 500};

extern VoltixSettings vs;
void settingsLoad();
void settingsSave();      // позначити зміну; у флеш запише settingsLoop() за мить
void settingsFlush();     // записати негайно (перед перезапуском, сном)
void settingsLoop();      // з loop()
void settingsWipe(bool everything);   // до заводських; everything — разом із паролями Wi-Fi, рекордами і ключами

// Збережені Wi-Fi мережі (до 5)
struct SavedNet { char ssid[33]; char pass[65]; };
int  netSavedCount();
bool netSavedGet(int i, SavedNet& out);
bool netSavedFind(const char* ssid, SavedNet& out);
void netSavedPut(const char* ssid, const char* pass);   // нова — на початок списку
void netSavedForget(const char* ssid);
