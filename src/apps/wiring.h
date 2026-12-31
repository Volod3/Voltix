// GameOS — схема «який дріт до якого контакту». Вибраний дріт їздить стрілками вздовж роз'єму
#pragma once
#include <Arduino.h>
#include "../system/modpins.h"
struct WireView {
  const char* title; const char* what;                      // заголовок і рядок під ним
  const char* const* cell; uint8_t cells, fixed;            // контакти зліва направо; перші fixed — живлення, їх не рухають
  const char* const* sig; const int8_t* at; uint8_t sigs;   // підписи дротів і номери їхніх контактів (−1 — місця немає)
  uint16_t sound; bool locked; const char* hint; const char* note;   // біти контактів звуку; пересувати не можна; що робить A; чому не можна
};
enum WireEvt : uint8_t { WIRE_STAY, WIRE_BACK, WIRE_OK, WIRE_MOVE };
struct WireEvent { WireEvt e; uint8_t wire; int8_t dir; };
WireEvent wiringRun(const WireView& v);                     // кадр екрана: клавіші й малювання
void wiringMoved(bool ok);                                  // дріт пересунуто — чи нікуди
int wiringOne(const char* title, const char* what, const char* sig, const uint8_t* pins, int n, uint8_t& pin, const char* hint);   // один сигнал, будь-які GPIO: 0 — ще тут, 1 — A, −1 — B, 2 — пересунули
#if defined(BOARD_ULTRA)
int modWiring(ModGroup g, const char* hint);                // те саме для модуля EXP, сам запам'ятовує контакти: 0, 1, −1
#endif
