// GameOS Ultra — справжній Arduboy: гра працює на Pro Micro (ATmega32U4), а не в емуляторі
// ──────────────────────────────────────────────────────────────────────────────
// Приставка сама записує вибраний .hex у Pro Micro (ISP, 1–2 с; та сама гра вдруге — одразу), слухає його
// екранну шину і показує кадри на OLED. Збереження гри (EEPROM) лежить поруч із .hex у файлі .eep —
// у тому ж форматі, що й у програмного емулятора, тож прогрес спільний.
#pragma once
#include <Arduino.h>
#include "../config.h"

enum PmState : uint8_t { PM_OFF, PM_BUSY, PM_RUNNING, PM_ERROR, PM_PAUSED };   // PAUSED — гра спить у чипі й чекає pmResume()

#if HAS_PROMICRO
void pmStart(const char* hexPath);        // повертається одразу: запис іде у фоні (PM_BUSY)
void pmStop();                            // зберегти прогрес гри і вимкнути Pro Micro
void pmRestart();                         // почати гру спочатку
bool pmPause();                           // приспати гру посеред кадру; false — у цій грі ядро паузи не вмістилось
void pmResume();                          // продовжити з того самого місця
bool pmCanPause();
bool pmHolds(const char* hexPath);        // саме ця гра зараз на паузі
PmState pmState();
void pmSoundSync();                       // звук гри — у буззер або слухачеві в браузері
float pmProgress();                       // 0..1
const char* pmPhase();                    // «Writing», «Checking»…
const char* pmError();
bool pmWaitFrame(uint8_t* out, uint16_t ms);   // чекає новий кадр (1024 Б, розкладка екрана)
uint8_t pmFps();
void pmMirrorKeys(uint8_t mask);          // віддалені кнопки (веб, Bluetooth) → лінії кнопок Pro Micro
bool pmInfo(char* out, size_t n);         // підпис чипа, фьюзи
#else
inline PmState pmState() { return PM_OFF; }
#endif
