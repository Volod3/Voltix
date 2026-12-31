// GameOS — ліміти асистентів: скільки ще можна спитати і коли лічильник оновиться
// ──────────────────────────────────────────────────────────────────────────────
// Числа не вигадані: їх каже сам сервіс у заголовках відповіді або в тексті відмови. Чого він не каже, того й не показуємо.
#pragma once
#include <Arduino.h>
void aiLimHeader(int bot, const char* line);                 // заголовок відповіді малими літерами; можна з фонової задачі
int  aiLimHit(int bot, int retryS, const char* body);        // відмова 429: скільки секунд чекати
void aiLimDone(int bot);                                     // відповідь отримано
int  aiLimWait(int bot);                                     // скільки секунд сервіс ще відмовлятиме; 0 — можна питати
bool aiLimText(int bot, char* out, size_t n);                // «987 of 1000 left», «back at 10:00»; false — нічого не відомо
void aiLimShort(int bot, char* out, size_t n);               // те саме одним словом для списку
void aiLimSave();                                            // головний потік: записати, якщо змінилось
