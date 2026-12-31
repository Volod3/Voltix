// GameOS — який дріт модуля до якого контакту EXP (лише Ultra)
// ──────────────────────────────────────────────────────────────────────────────
// Поки людина нічого не міняла, кожен дріт іде на звичайний контакт, а якщо там звук — на найближчий вільний.
// Пересунути дріт можна просто на схемі: Modules → модуль → стрілки. Контакт буззера не чіпає жоден модуль.
#pragma once
#include <Arduino.h>
#include "../config.h"
#if defined(BOARD_ULTRA)
enum ModPin : uint8_t { MP_SDA, MP_SCL, MP_RSCK, MP_RCE, MP_RMISO, MP_RMOSI, MP_RCSN, MP_IR, MP_DSCK, MP_DMISO, MP_DMOSI, MP_DCS, MP_MIC, MP_COUNT };
enum ModGroup : uint8_t { MG_MIC, MG_GYRO, MG_RADIO, MG_IR, MG_NFC, MG_DISK, MG_COUNT };
struct ModWires { const char* title; const char* what; uint8_t first, n; const char* sig[5]; uint8_t def[5]; };
const ModWires& modWires(ModGroup g);
int     modExp(ModGroup g, int wire);              // номер контакту 1..5; 0 — вільного немає
uint8_t modGpio(ModPin p);                         // той самий контакт як номер GPIO (255 — немає)
bool    modSoundAt(int exp);                       // тут буззер або AUX
bool    modMove(ModGroup g, int wire, int dir);    // пересунути дріт праворуч (+1) чи ліворуч (−1); зайнятий сусідом — міняються
void    modAuto(ModGroup g);                       // повернути звичайні контакти
bool    modReady(ModGroup g);                      // усім дротам є місце, і жоден не на контакті звуку
#endif
