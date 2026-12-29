// GameOS — Bluetooth-клавіатура і миша, підключені ДО приставки (BLE HID host)
// ──────────────────────────────────────────────────────────────────────────────
// Клавіатура: стрілки / WASD — хрестовина, Enter / Space / Z — A, Esc / Backspace / X — B;
//             коли відкрита екранна клавіатура — літери друкуються прямо в поле.
// Миша:      рух — маленький курсор і стрілки, ліва кнопка — A, права — B, коліщатко — ↑/↓.
#pragma once
#include <Arduino.h>

struct BhDevice { char name[24]; int8_t rssi; uint8_t kind; };   // kind: 0 — інше, 1 — клавіатура, 2 — миша
enum BhState : uint8_t { BH_IDLE, BH_SCANNING, BH_CONNECTING, BH_CONNECTED, BH_FAILED };

void bhScanStart();
int  bhCount();
const BhDevice* bhDevice(int i);
bool bhConnect(int i);           // блокує до ~10 с (з'єднання + шифрування)
bool bhReconnectLast();          // до останнього пристрою (адреса збережена)
void bhDisconnect();
BhState bhState();
const char* bhConnectedName();
uint8_t bhConnectedKind();
bool bleStackUp();               // NimBLE запущено (Wi-Fi тоді не можна без енергозбереження)
void bleCoexSync();              // підігнати режим живлення Wi-Fi під стан Bluetooth
void bhOnBleDeinit();            // викликати перед NimBLEDevice::deinit: забути клієнта
void bhLoop();                   // у loop(): переводить натискання в кнопки приставки
void bhDrawCursor();             // курсор миші поверх екрана (з uiOverlay)
void hidInjectReport(const uint8_t* d, size_t len, uint8_t kind);   // для USB-хоста (Ultra)
