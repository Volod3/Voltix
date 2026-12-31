// GameOS — спільний рушій вбудованих ігор
// ──────────────────────────────────────────────────────────────────────────────
// Гра описує лише себе; решта — тут: час (рух однаковий за будь-якої частоти кадрів), частинки, очки, що
// спливають, трясіння екрана, титульний екран, пауза і кінець гри. Усі тексти самі вписуються в екран.
#pragma once
#include "../voltix.h"

float gDt();                                                  // секунди гри з минулого кадру: з «Game speed», без стрибків після пауз

// Частинки й написи: створити можна будь-де, малює і рухає gFxDraw()
void gFxClear();
void gSpark(float x, float y, float vx, float vy, float life = 0.5f, float grav = 60);
void gBurst(float x, float y, int n, float speed = 40, float life = 0.45f);      // розліт на всі боки
void gPop(float x, float y, const char* text);                // «+10» спливає і зникає
void gFxDraw(float dt);
void gShake(float px);                                        // поштовх екрана, сам згасає
void gPresent(float dt);                                      // трясіння + sendBuffer()

// Готові екрани
enum GAct : int8_t { G_NONE, G_PLAY, G_EXIT, G_RESTART };
GAct gTitle(const char* name, const char* hint, uint32_t best, void (*back)(float t, float dt));  // back малює тло (може бути nullptr)
GAct gOver(const char* title, uint32_t score, uint32_t best, bool record, const char* note = nullptr);   // поверх останнього кадру; note — напис замість рекорду
void gPauseOpen();
bool gPaused();
void gPauseDrop();                                            // забути паузу: запускається інша гра або зник суперник
GAct gPauseRun();                                             // меню поверх застиглого кадру: G_PLAY / G_RESTART / G_EXIT

// Рекорд: мітка + 4 байти в EEPROM (карта — config.h)
uint32_t gBestLoad(int addr, uint8_t magic);
void gBestSave(int addr, uint8_t magic, uint32_t v);
