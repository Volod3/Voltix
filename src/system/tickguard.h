#pragma once
// Сторож системного годинника ядра 0 (Ultra), див. tickguard.cpp
#include <stdint.h>
struct TickLoss { uint32_t n, worst, by[4], reg[10]; };      // скільки разів, найдовше, що допомогло (1 — поштовх, 2 — скид, 3 — перезапуск таймера), регістри
extern TickLoss tickLoss;
void tickGuardBegin();
void tickGuardTest(int how);
void tickGuardShow();
