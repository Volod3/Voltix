// GameOS — оболонка: команди як у Linux. Одна на всіх: термінал на приставці, термінал ПК (USB) і ШІ-помічник.
// ──────────────────────────────────────────────────────────────────────────────
//   ls -l /apps | grep vap      echo привіт > /notes/a.txt      sudo reboot      lua print(2^10)
// Системні місця (/ai, /logs, приховані файли) і небезпечні команди — лише через sudo: підтвердження на екрані
// або пароль, якщо його задано командою passwd. Дозвіл діє 5 хвилин.
#pragma once
#include <Arduino.h>

enum ShellAct : uint8_t { SA_NONE, SA_CLEAR, SA_EXIT, SA_SUDO, SA_MATRIX, SA_TRAIN, SA_PASSWD, SA_AI };   // що екран має зробити після команди
enum ShellWho : uint8_t { SW_USER, SW_AI };            // ШІ: ключі /ai недоступні навіть із sudo, бо відповідь іде в інтернет

String shellRun(const char* line, ShellWho who = SW_USER);   // виконати рядок, повернути текст
ShellAct shellAct();                 // дія останньої команди (читання скидає)
const char* shellPrompt();           // "player@voltix:/apps$ "
bool shellNeedPass();                // sudo питає пароль (інакше досить підтвердження)
bool shellAuth(const char* pass);    // правильний пароль (або його немає) — root на 5 хвилин
void shellDeauth();
bool shellIsRoot();
const char* const* shellNames(int& n);        // назви всіх команд (меню, підказки)
bool shellSafe(const char* line);    // команда нічого не змінює — ШІ може виконати без питання
