// Voltix — мережа: Wi-Fi клієнт, точка доступу, веб-сервер, час
// ──────────────────────────────────────────────────────────────────────────────
// Радіо (підключення до роутера) і точка доступу вмикаються незалежно.
// Веб-меню працює, коли є хоч одне з двох: http://<IP> або http://gameos.local.
#pragma once
#include <Arduino.h>

enum NetState : uint8_t { NET_OFF, NET_IDLE, NET_CONNECTING, NET_CONNECTED, NET_FAILED };
enum NetFail  : uint8_t { NETF_NONE, NETF_WRONG_PASS, NETF_NO_AP, NETF_TIMEOUT, NETF_OTHER };

struct NetAP {
  char ssid[33];
  int8_t rssi;
  uint8_t channel;
  uint8_t enc;        // wifi_auth_mode_t
  uint8_t bssid[6];
  bool saved;         // є збережений пароль
  uint32_t seen;      // коли чули востаннє (millis)
};

void netBegin();                    // у setup(): автопідключення, точка доступу за налаштуваннями
void netLoop();                     // у loop(): стан підключення, веб-сервер

// Радіо
void netSetRadio(bool on);
bool netRadioOn();

// Сканування
void netScanStart();
bool netScanning();
int  netScanCount();                // -1 = ще не сканували
const NetAP* netScanResult(int i);
uint32_t netScanAgeMs();

// Підключення
void netConnect(const char* ssid, const char* pass);  // pass=nullptr — взяти збережений
void netDisconnect();
NetState netState();
NetFail netFail();
const char* netFailText();
const char* netSsid();              // поточна / остання мережа
String netIp();
int  netRssi();
uint32_t netConnectStartedMs();

// Точка доступу
void netApStart();
void netApStop();
bool netApOn();
String netApIp();
int  netApClients();

// Гра удвох (ESP-NOW) позичає радіо: доки hold, автопідключення не перемикає канал
void netHold(bool on);

// Загальне
bool netWebReady();                 // веб-сервер слухає
String netWebUrl();                 // найзручніша адреса для показу
void netSetClock(uint32_t unixTime);  // час із телефона (0 — лише оновити часовий пояс)
bool netTimeValid();                // NTP вже синхронізував годинник
const char* netEncName(uint8_t enc);
void netInfo(char* b, size_t n);    // стан підключення рядком — команда wifi
