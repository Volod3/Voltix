// GameOS — бібліотека ігор Arduboy (src/apps/library.cpp): її показує екран Arduboy, поки жодна гра не йде
#pragma once
#include <Arduino.h>
#include "../config.h"
#if HAS_ARDUBOY
void libOpen(const char* path = nullptr);   // екран відкрили; path — стати на цю гру
void libClose();                            // звільнити пам'ять каталогу
enum LibDo : uint8_t { LIB_STAY, LIB_PLAY, LIB_LEAVE };
LibDo libRun(char* path);                   // щокадру; LIB_PLAY — у path (FS_PATH) гра, яку запустити
const char* shopText(size_t& n);            // каталог для веб-меню
bool shopGet(const char* name, char* err, size_t n);      // гра стає в чергу завантажень, хай там що на екрані
bool shopShowing();                         // іде слайд-шоу: заставка приставки не перебиває
// Ті самі слайди для своїх ігор (lua_app.cpp)
void libCover(const char* name, const uint8_t* icon = nullptr);      // гра без картинки: картридж із назвою або іконкою, тло — своє в кожної
void libSign(int cy, const uint8_t* ic, const char* a, const char* b, float k = 1);      // табличка: іконка, назва, пояснення
void libLift(int n);                        // намальоване — на n точок вгору
void libDim();                              // пригасити сіткою: тло під табличку
#endif
