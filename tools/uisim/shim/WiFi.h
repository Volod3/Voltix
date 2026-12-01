#pragma once
#include "Arduino.h"
class WiFiClass { public: void macAddress(uint8_t* m) { uint8_t d[6] = {0x24, 0x6F, 0x28, 0xA1, 0xB2, 0xC3}; memcpy(m, d, 6); } };
extern WiFiClass WiFi;
