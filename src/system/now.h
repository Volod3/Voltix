// Voltix — радіо «приставка ↔ приставка» (ESP-NOW): одне на всіх, хто ним користується
// ──────────────────────────────────────────────────────────────────────────────
// Ігри удвох (mp.cpp) і друзі поруч (link.cpp) працюють одночасно й не заважають одне одному:
// вхідні пакети розходяться за третім байтом ('G','O',номер,тип…). Роутер не потрібен.
#pragma once
#include <Arduino.h>

static const uint8_t NOW_LINK = 0xF0;                              // третій байт пакетів «друзів»; решта — номери ігор
enum : uint8_t { NOW_GAME = 1, NOW_APP = 2, NOW_BACK = 4 };         // хто тримає радіо; NOW_BACK лише слухає там, де Wi-Fi і так працює
bool nowOpen(uint8_t who);
void nowClose(uint8_t who);
bool nowReady();
void nowDrop();                                                    // Wi-Fi зараз вимкнуть (викликає net.cpp)
bool nowSend(const uint8_t* mac, const uint8_t* b, int n);         // mac = nullptr — усім; false — черга радіо повна, спробуйте згодом; n ≤ 250
bool nowCanHop();                                                  // без роутера канал можна міняти
void nowChannel(uint8_t ch);
const uint8_t* nowMac();
typedef void (*NowCb)(const uint8_t* mac, const uint8_t* data, int len);      // з задачі Wi-Fi: лише покласти в чергу
void nowOnRx(bool link, NowCb cb);
bool nowPretend();                                                 // емулятор без другого екземпляра: суперник уявний
void nowPoll();                                                    // емулятор: забрати пакети із сокета
