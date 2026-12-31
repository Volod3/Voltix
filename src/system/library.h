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
#endif
