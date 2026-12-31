// Voltix — мишка на екрані: курсор, що справді показує й натискає
// ──────────────────────────────────────────────────────────────────────────────
// Екран щокадру каже, де що лежить: ptrList() — список (його викликає uiListInput), ptrOver() — щось, що вибирається наведенням,
// ptrZone() — місце, клік по якому дорівнює кнопці. На такому екрані мишка — вказівник: ліва — натиснути те, що під ним, права — B, коліщатко — гортати.
// Де нічого не названо (ігри, старі екрани), рух мишки перетворюється на стрілки.
#pragma once
#include <Arduino.h>
struct UiList;
void ptrReport(uint8_t buttons, int dx, int dy, int wheel);      // звіт мишки (з bhLoop)
void ptrBegin(); void ptrEnd();                                  // до і після розбору звітів, раз на кадр
void ptrRelease();                                               // мишку від'єднано
void ptrPhysical();                                              // натиснули кнопку приставки: вона головна, мишка на мить замовкає
bool ptrList(UiList& l, int x0 = 0);                             // true — вибрали інший рядок
bool ptrOver(int x, int y, int w, int h);                        // мишка щойно наїхала сюди; клік тут — A
bool ptrTouch(int x, int y, int w, int h);                       // лише «щойно наїхала сюди» — клік описує ptrZone
void ptrZone(int x, int y, int w, int h, uint8_t pin);           // клік тут — кнопка pin
int  ptrWheel();                                                 // на скільки крутнули коліщатко (+ — від себе)
void ptrDraw();                                                  // курсор поверх кадру
