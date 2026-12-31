// GameOS — завантаження у фоні
// ──────────────────────────────────────────────────────────────────────────────
// Ігри стають у чергу й приїжджають одна за одною, поки можна гортати далі, слухати музику чи вийти куди завгодно.
// Прийом іде в окремій задачі (inet.cpp), а на диск файл лягає шматками по 2 КБ за кадр — екран не завмирає.
#pragma once
#include <Arduino.h>
#include "../config.h"
enum DlState : uint8_t { DL_NONE, DL_WAIT, DL_LOAD, DL_SAVE, DL_FAIL };
#if HAS_ARDUBOY
bool    dlAdd(const char* name, const char* url, const char* path, uint32_t size);   // false — черга повна
void    dlPeek(const char* url, const char* path);    // сторінку гри відкрито: качаємо її наперед у пам'ять. Натиснуть «Download» — вона вже тут, підуть далі — забудемо
DlState dlState(const char* path);                    // що з цим файлом зараз
bool    dlItem(int i, char* name, size_t n, DlState& st);   // i-та в черзі; false — далі немає
const char* dlItemWhy(int i);
void    dlCancel(const char* path);
const char* dlWhy(const char* path);                  // чому не вийшло («Server doesn't answer»); "" — усе гаразд
void    dlList(const char* url);                      // свіжий список ігор: поза чергою, без слів, якщо не вийшло
bool    dlListTake(const char*& text, size_t& n);     // список приїхав (раз); текст живе до наступного кадру
bool    dlListBusy();
float   dlProgress();                                 // 0..1 — та гра, що їде зараз
int     dlCount();                                    // скільки ще не доїхало
void    dlService();                                  // щокадру з loop()
extern uint32_t dlGen;                                // зростає, коли щось доїхало або зірвалось
#else
inline int dlCount() { return 0; }
inline float dlProgress() { return 0; }
inline void dlService() {}
#endif
