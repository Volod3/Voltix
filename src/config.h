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

// ── Нові модулі ──────────────────────────────────────────────────────────────
#define AUX_PIN_DEFAULT 15   // лінійний аудіовихід (PDM) — RC-фільтр, див. system/audio.h

// ── Версія системи ───────────────────────────────────────────────────────────
#define VOLTIX_NAME    "GameOS"   // назва системи; пристрій/проєкт — Voltix
#define VOLTIX_VERSION "4.0"

// ── Карта EEPROM (512 байт) ──────────────────────────────────────────────────
//   0..19   налаштування системи (vmain.cpp: saveSettings/loadSettings)
//   22      рекорд Snake                       (games/snake.cpp, MS_EEPROM_ADDR)
//   30..55  рекорди Hopper                     (games/hopper.cpp, HOP_EEPROM_ADDR)
//   56..58  рекорд Flappy (magic + uint16)
//   70..73  рекорд Space                       (games/space.cpp, SPACE_HS_ADDR)
//   74..76  рекорд Arkanoid                    (games/arkanoid.cpp, ARK_HS_ADDR)
//   100..   налаштування Voltix 4 (system/settings)
#define FLAPPY_EEPROM_ADDR 56
