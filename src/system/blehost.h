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
bool bhConnect(int i);           // почати у фоні; далі — bhState(): CONNECTING → CONNECTED / FAILED
bool bhReconnectLast();          // те саме до останнього пристрою (адреса збережена)
bool bhHasLast(char* name, size_t cap);   // чи є збережений пристрій
void bhDisconnect();             // також скасовує з'єднання, що триває
void bhScanStop();
BhState bhState();
const char* bhConnectedName();
uint8_t bhConnectedKind();
bool bleStackUp();               // NimBLE запущено або саме запускається (Wi-Fi тоді не можна без енергозбереження)
void bleInit();                  // запустити стек (≈0,5 с, з фонової задачі)
void bleShutdown();              // вимкнути: Ultra — усе зупинити, стек лишити; WROOM — звільнити пам'ять
void bleCoexSync();              // підігнати режим живлення Wi-Fi під стан Bluetooth
void bhLoop();                   // у loop(): переводить натискання в кнопки приставки
void bhDrawCursor();             // курсор миші поверх екрана (з uiOverlay)
void hidInjectReport(const uint8_t* d, size_t len, uint8_t kind);   // для USB-хоста (Ultra)
