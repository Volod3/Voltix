// GameOS Ultra — приставка як USB-миша і клавіатура для ПК (кабель USB-C)
#pragma once
#include <Arduino.h>
bool usbPcStart();              // USB-C стає мишею й клавіатурою; термінал по USB на цей час зникає
void usbPcStop();               // повернути термінал
bool usbPcActive();
bool usbPcReady();              // ПК побачив пристрій
void usbPcMouse(uint8_t buttons, int dx, int dy, int wheel);
void usbPcKey(uint8_t mod, uint8_t key);          // код HID; натиснути й відпустити
void usbPcMedia(uint16_t usage);
