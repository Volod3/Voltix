// Voltix — конфігурація заліза і модулів
// Піни, що змінюються з меню (WS2812, ІЧ, буззер, AUX), тут лише за замовчуванням.
#pragma once

#ifndef SCREEN_WIDTH
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#endif
#define PIN_NRF_CE 17    // лише WROOM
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
#define CFG_USE_NRF24     1  // nRF24L01 spectrum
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

#define AUX_PIN_DEFAULT 15   // лінійний аудіовихід (PDM) — RC-фільтр, див. system/audio.h

#if defined(BOARD_ULTRA)
// ══ GameOS Ultra — ESP32-S3 Super Mini (4 МБ флеш + 2 МБ PSRAM) + Pro Micro ATmega32U4 ═══════
// Повна розпіновка і схема: docs/ULTRA.md. Кнопки паяні паралельно до обох мікроконтролерів.
#define BTN_UP 1                // Pro Micro A0
#define BTN_DOWN 2              // Pro Micro A3
#define BTN_LEFT 4              // Pro Micro A2
#define BTN_RIGHT 5             // Pro Micro A1
#define BTN_A 6                 // Pro Micro D7
#define BTN_B 7                 // Pro Micro D8
#define PIN_I2C_SDA 8           // екран SH1106 (Wire)
#define PIN_I2C_SCL 9
#define PIN_INA_SDA 15          // INA226: напруга і струм акумулятора (Wire1)
#define PIN_INA_SCL 16
#define IR_PIN 17               // ІЧ-світлодіод через BC337 (у спокої — LOW)
#define IR_PIN_DEFAULT 17
#define PIN_WS2812_DEFAULT 48   // RGB-світлодіод плати
#define PIN_BUILTIN_DEFAULT 255 // окремого світлодіода немає
// Pro Micro: справжній процесор Arduboy
#define PIN_PM_RST 10           // LOW = скидання, INPUT = працює
#define PIN_PM_MOSI 11
#define PIN_PM_SCK 12
#define PIN_PM_MISO 13
#define PIN_PM_DC 14
#define PIN_PM_SOUND 33
#define PIN_PM_PAUSE 47         // LOW = пауза, INPUT = відпущено
#define PIN_PM_CS 42            // внутрішній CS SPI-приймача, назовні не виведений
// Зовнішній флеш 16 МБ — диск із файлами
#define PIN_XF_CS 34
#define PIN_XF_SCK 35
#define PIN_XF_MOSI 36
#define PIN_XF_MISO 37
// Вільні піни роз'єму EXP — за замовчуванням по одному на кожну додаткову річ
#define PIN_EXP1 18             // мікрофон / аналоговий вхід (єдиний EXP з АЦП)
#define PIN_EXP2 21             // звук: буззер або AUX
#define PIN_EXP3 38             // ІЧ-приймач (TSOP 38 кГц)
#define PIN_EXP4 39             // серво / LED-стрічка
#define PIN_EXP5 40             // GPIO-інструмент
#define PIN_MIC_DEFAULT PIN_EXP1
#define BUZZER_PIN_DEFAULT PIN_EXP2
#undef  AUX_PIN_DEFAULT
#define AUX_PIN_DEFAULT PIN_EXP2
#define IR_RX_PIN PIN_EXP3
#define PIN_SERVO_DEFAULT PIN_EXP4
#define PIN_LED2_STRIP PIN_EXP4
#define PIN_EXTRA_DEFAULT PIN_EXP5
#define EEPROM_MAGIC_BYTE 0xC6  // нова розпіновка — старі налаштування пінів скидаються
#undef  CFG_USE_NRF24
#define CFG_USE_NRF24 0         // модуля nRF24 на платі немає
#define HAS_INA226 1
#define HAS_PROMICRO 1
#define HAS_PSRAM 1

// Перевірка під час компіляції: жоден пін не зайнятий двічі і не заборонений
namespace pincheck {
constexpr int USED[] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B, PIN_I2C_SDA, PIN_I2C_SCL, PIN_INA_SDA, PIN_INA_SCL,
  IR_PIN, PIN_WS2812_DEFAULT, PIN_PM_RST, PIN_PM_MOSI, PIN_PM_SCK, PIN_PM_MISO, PIN_PM_DC, PIN_PM_SOUND, PIN_PM_PAUSE, PIN_PM_CS,
  PIN_XF_CS, PIN_XF_SCK, PIN_XF_MOSI, PIN_XF_MISO, PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5};
constexpr int N = sizeof(USED) / sizeof(USED[0]);
constexpr bool seen(int p, int n) { return n > 0 && (USED[n - 1] == p || seen(p, n - 1)); }
constexpr bool unique(int n) { return n <= 1 || (!seen(USED[n - 1], n - 1) && unique(n - 1)); }
constexpr bool bad(int p) { return p == 0 || p == 3 || p == 45 || p == 46 || p == 19 || p == 20 || (p >= 22 && p <= 32) || p > 48; }   // strapping, USB, флеш/PSRAM
constexpr bool allowed(int n) { return n <= 0 || (!bad(USED[n - 1]) && allowed(n - 1)); }
}
static_assert(pincheck::unique(pincheck::N), "Один GPIO призначено двічі");
static_assert(pincheck::allowed(pincheck::N), "Використано заборонений GPIO (strapping / USB / внутрішній флеш)");
#else
// ══ GameOS — ESP32 WROOM 4 МБ ══════════════════════════════════════════════
#define PIN_WS2812_DEFAULT 4
#define PIN_BUILTIN_DEFAULT 2 // GPIO2 — builtin LED (звільняється при вході в LED2)
#define BAT_ADC 35
#define IR_PIN 33
#define IR_PIN_DEFAULT 33 // дефолтний пін IR
#define IR_RX_PIN 34      // IR receiver input pin
#define BUZZER_PIN_DEFAULT 5
#define EEPROM_MAGIC_BYTE 0xB5 // bumped: D2 off by default, screen2 added
#define PIN_EXTRA_DEFAULT 5 // GPIO5 tool
#define PIN_SERVO_DEFAULT 2  // Серво на GPIO2 (той самий пін що builtin LED — звільняється при вході в TOOL_SERVO/LED2)
#define PIN_LED2_STRIP 2
#define PIN_I2C_SDA 21
#define PIN_I2C_SCL 22
#define BTN_UP 13
#define BTN_DOWN 14
#define BTN_LEFT 25
#define BTN_RIGHT 26
#define BTN_A 27
#define BTN_B 32
#define PIN_MIC_DEFAULT 36   // аналоговий мікрофон (MAX9814 / MAX4466) — VP, лише вхід
#endif


// ── Версія системи ───────────────────────────────────────────────────────────
#define VOLTIX_NAME    "GameOS"   // назва системи; пристрій/проєкт — Voltix
#define VOLTIX_VERSION "5"

// ── Карта EEPROM (512 байт) ──────────────────────────────────────────────────
//   0..19   налаштування системи (vmain.cpp: saveSettings/loadSettings)
//   22      старий рекорд Snake (лише читається)
//   30..55  рекорди Hopper                     (games/hopper.cpp, HOP_EEPROM_ADDR)
//   56..58  старий рекорд Flappy (лише читається)
//   62..66  рекорд Flappy                      (games/flappy.cpp, HS_ADDR)
//   70..72  старий рекорд Space (лише читається)
//   74..76  рекорд Arkanoid                    (games/arkanoid.cpp, ARK_HS_ADDR)
//   77..91  рекорди Snake: 3 режими × 5 байтів  (games/snake.cpp, HS_ADDR)
//   92..96  рекорд Space                       (games/space.cpp, HS_ADDR)
//   480..489 рекорди Blocks і 2048              (games/blocks.cpp, games/g2048.cpp)
//   490..504 рекорди Bunker, Nova і Marble       (games/bunker.cpp, nova.cpp, marble.cpp)
//   100..   налаштування Voltix 4 (system/settings)
#define FLAPPY_EEPROM_ADDR 56

// ── Можливості плати (для WROOM і емулятора — вимкнено) ──────────────────────
#ifndef HAS_INA226
#define HAS_INA226 0
#endif
#ifndef HAS_PROMICRO
#define HAS_PROMICRO 0
#endif
// Ігри Arduboy — лише на Ultra: там справжній чип Pro Micro; на ESP32 WROOM емуляція забирала пам'ять і йшла погано
#if defined(BOARD_ULTRA)
#define HAS_ARDUBOY 1
#else
#define HAS_ARDUBOY 0
#endif
#ifndef HAS_PSRAM
#define HAS_PSRAM 0
#endif
