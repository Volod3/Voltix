// Voltix — конфігурація заліза і модулів
// Піни, що змінюються з меню (WS2812, ІЧ, буззер, AUX), тут лише за замовчуванням.
#pragma once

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

#define AUX_PIN_DEFAULT 15   // лінійний аудіовихід (PDM) — RC-фільтр, див. system/audio.h

#if defined(BOARD_ULTRA)
// ══ GameOS Ultra — ESP32-S3 SuperMini (розпіновка: docs/ULTRA.md) ══════════
// У корпусі: кнопки, екран, RGB, ІЧ, акумулятор, звук. Назовні — 3 універсальні піни U1..U3.
#define PIN_WS2812_DEFAULT 48   // вбудований RGB-світлодіод плати
#define PIN_BUILTIN_DEFAULT 255 // окремого світлодіода немає
#define BAT_ADC 1               // дільник 100к/100к від акумулятора (ADC1)
#define PIN_U1 2                // універсальний 1: аналоговий (АЦП1) — мікрофон, датчики, цифровий, ШІМ
#define IR_RX_PIN 3             // ІЧ-приймач (TSOP 38 кГц)
#define IR_PIN 4
#define IR_PIN_DEFAULT 4        // ІЧ-світлодіод через транзистор
#define BUZZER_PIN_DEFAULT 5    // звук: буззер АБО AUX на одному піні (вибір у Settings → Sound)
#undef  AUX_PIN_DEFAULT
#define AUX_PIN_DEFAULT 5
#define PIN_I2C_SDA 6           // екран + будь-які I2C-модулі на тій самій шині
#define PIN_I2C_SCL 7
#define BTN_UP 8
#define BTN_DOWN 9
#define BTN_LEFT 10
#define BTN_RIGHT 11
#define BTN_A 12
#define BTN_B 13
#define PIN_U2 43               // універсальний 2: TX — UART, LED-стрічка, серво, цифровий
#define PIN_U3 44               // універсальний 3: RX — UART, цифровий, кнопка/датчик
#define PIN_MIC_DEFAULT PIN_U1
#define EEPROM_MAGIC_BYTE 0xC2  // нова розпіновка
#define PIN_EXTRA_DEFAULT PIN_U3
#define PIN_SERVO_DEFAULT PIN_U2
#define PIN_LED2_STRIP PIN_U2
#undef  CFG_USE_NRF24
#define CFG_USE_NRF24 0         // nRF24 (SPI) не підключається — замість нього ESP-NOW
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
#define VOLTIX_VERSION "4.1"

// ── Карта EEPROM (512 байт) ──────────────────────────────────────────────────
//   0..19   налаштування системи (vmain.cpp: saveSettings/loadSettings)
//   22      рекорд Snake                       (games/snake.cpp, MS_EEPROM_ADDR)
//   30..55  рекорди Hopper                     (games/hopper.cpp, HOP_EEPROM_ADDR)
//   56..58  рекорд Flappy (magic + uint16)
//   70..73  рекорд Space                       (games/space.cpp, SPACE_HS_ADDR)
//   74..76  рекорд Arkanoid                    (games/arkanoid.cpp, ARK_HS_ADDR)
//   100..   налаштування Voltix 4 (system/settings)
#define FLAPPY_EEPROM_ADDR 56
