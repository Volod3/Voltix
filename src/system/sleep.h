// GameOS — вимикання приставки та економія енергії
#pragma once
#include <Arduino.h>

void sleepBoot();                       // найперше у setup(): зняти утримання пінів; від пробудження — чи справді тримають A
void powerOff(uint32_t wakeSec = 0);    // зберегти все, анімація, глибокий сон. Увімкнути — утримати A. wakeSec — збудитись самій (для перевірки)
void powerSaveLoop(uint32_t idleMs);    // з loop(): частота процесора й автовимкнення; idleMs — скільки не чіпали кнопок
bool powerSaving();                     // економія зараз діє
uint8_t powerContrast(uint8_t v);       // яскравість екрана з урахуванням економії
