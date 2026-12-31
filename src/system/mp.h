// GameOS — мультиплеєр між двома приставками (ESP-NOW, без роутера)
// ──────────────────────────────────────────────────────────────────────────────
// Як користуватись у своїй грі:
//
//   mpLobbyOpen(MY_GAME_ID);                               // один раз — відкрити лобі
//   ...щокадру, доки лобі відкрите:
//   bool host; MpLobbyResult r = mpLobbyRun("My game", host); // сам малює екран «Host / Join»
//   if (r == MP_READY) { ...гра почалась... } else if (r == MP_CANCEL) { ...назад у меню... }
//   ...у кожному кадрі гри:
//   mpSend(&myState, sizeof myState);                      // до 200 байт, без гарантії доставки
//   MyState other; if (mpRecv(&other, sizeof other) > 0) { ... }   // найсвіжіший пакет суперника
//   if (!mpLinked()) { ... суперник зник (нічого не чули 3 с) ... }
//   mpEnd();                                               // на виході з гри
//
// Хост — «головний»: зазвичай він рахує фізику і шле стан, гість шле лише свої кнопки.
// Працює і на WROOM, і на Ultra; приставки можуть бути з Wi-Fi або без нього.
#pragma once
#include <Arduino.h>

enum MpLobbyResult : uint8_t { MP_WAITING, MP_READY, MP_CANCEL };
void mpLobbyOpen(uint8_t gameId);
MpLobbyResult mpLobbyRun(const char* title, bool& isHost);
void mpSend(const void* data, uint8_t len);
int  mpRecv(void* buf, int maxLen);   // 0 — нових пакетів немає
bool mpLinked();                      // суперник на зв'язку
void mpKeep();                   // гра на паузі: підтримувати зв'язок
uint32_t mpPingMs();                  // приблизна затримка
void mpEnd();

// Номери ігор (щоб приставки в різних іграх не плутали пакети)
enum : uint8_t { MPG_PONG = 1, MPG_SNAKE = 2, MPG_FLAPPY = 3, MPG_TANKS = 4, MPG_BUNKER = 5, MPG_SHAHED = 6, MPG_FISHING = 7, MPG_PARKOUR = 8, MPG_USER = 100 };
