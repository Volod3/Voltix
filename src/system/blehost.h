// GameOS — Bluetooth-клавіатура і миша, підключені ДО приставки (BLE HID host)
// ──────────────────────────────────────────────────────────────────────────────
// Клавіатура: стрілки / WASD — хрестовина, Enter / Space / Z — A, Esc / Backspace / X — B;
//             коли відкрита екранна клавіатура — літери друкуються прямо в поле.
// Миша:      рух — маленький курсор і стрілки, ліва кнопка — A, права — B, коліщатко — ↑/↓.
#pragma once
#include <Arduino.h>

struct BhDevice { char name[24]; int8_t rssi; uint8_t kind; };   // kind: 0 — невідомо яке з двох, 1 — клавіатура, 2 — миша, 9 — щось інше з іменем, 8 — зовсім поруч, але без імені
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
int bhOthers();                  // скільки ще пристроїв поруч (без імені, не миші)
const char* bhWhy();             // чому не з'єдналось
const char* bhConnectedName();
uint8_t bhConnectedKind();
bool bleStackUp();               // NimBLE запущено або саме запускається (Wi-Fi тоді не можна без енергозбереження)
void bleInit();                  // запустити стек (≈0,5 с, з фонової задачі)
void bleShutdown();              // вимкнути: Ultra — усе зупинити, стек лишити; WROOM — звільнити пам'ять
// Слухати ефір самим (бібліотека мовчить про пристрої, що не відповіли на запит): колбек — з задачі Bluetooth, на кожен почутий пакет
struct Air { char name[24]; int8_t rssi; bool hid, direct; uint16_t look; };
class NimBLEAddress; typedef void (*AirCb)(const NimBLEAddress& a, const Air& d);
bool airStart(AirCb cb, bool active, uint32_t ms, void (*end)());      // ms = 0 — без кінця
void airStop();
void bleCoexSync();              // підігнати режим живлення Wi-Fi під стан Bluetooth
void bhLoop();                   // у loop(): переводить натискання в кнопки приставки
void bhDrawCursor();             // курсор миші поверх екрана (з uiOverlay)
void hidInjectReport(const uint8_t* d, size_t len, uint8_t kind);   // для USB-хоста (Ultra); kind 0x10|n — за описом n
void hidInjectMap(int n, const uint8_t* map, size_t len);           // опис звітів USB-пристрою (n = 0, 1)
enum UsbHostState : uint8_t { UH_OFF, UH_WAIT, UH_READY, UH_STRANGE };   // вимкнено · чекаємо пристрій · працює · пристрій є, та він не миша й не клавіатура
UsbHostState usbHostState(char* name, size_t n);
