// GameOS — заставки екрана
#pragma once
#include <Arduino.h>

enum { SV_LOGO, SV_BLACK, SV_AQUA, SV_CITY, SV_FIRE, SV_LIFE, SV_TUNNEL, SV_CLOCK, SV_ALL, SV_COUNT };   // номер лежить у налаштуваннях: нові додавати лише в кінець
extern const char* const SAVER_NAME[SV_COUNT];
bool saverDraw(int style, float dt);     // намалювати кадр у буфер; false — цей стиль малює vmain (логотип)
void saverEnd();                         // прокинулись: віддати пам'ять
