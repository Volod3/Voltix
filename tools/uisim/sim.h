// uisim — стенд для перевірки екранів Voltix на ПК (див. README у build.sh)
#pragma once
#include "../../src/voltix.h"

void simFrame(void (*screen)(), int frames = 1);          // N кадрів по 16 мс
void simPress(uint8_t pin, void (*screen)(), int holdFrames = 2);
void simHold(uint8_t pin, void (*screen)(), int frames);
void simSnap(const char* name);                           // зберегти останній кадр
extern int simBattery;
