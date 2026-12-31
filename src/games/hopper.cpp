// Voltix — гра HOPPER
// Винесено з основного файлу; спільні функції системи — у voltix.h
#include "engine.h"

// ============================================================
// HOPPER - Full port from ArduboyWorks by OBONO (OBN-Y02 v0.22)
// https://github.com/obono/ArduboyWorks/tree/master/hopper — (c) OBONO, MIT License
// Логіка, числа й малювання — рядок у рядок як в оригіналі: рівно 60 кроків за секунду за будь-якої частоти кадрів,
// координати рахуються у 16 бітах (на Arduboy int 16-бітний, і гра на це спирається), платформи непрозорі.
// ============================================================
#if defined(GAMEOS_EMU)
uint32_t emuSteps = 0;
#endif
namespace Hopper {

// ============================================================
//  COMMON DEFINES & TYPES
// ============================================================

typedef unsigned char   uchar;
typedef unsigned int    uint;

// ---- game.cpp defines ----
enum {
    HOP_STATE_START = 0,
    HOP_STATE_GAME,
    HOP_STATE_CLEAR,
    HOP_STATE_OVER,
    HOP_STATE_PAUSE,
};

#define HOP_FLOORS_MANAGE   10
#define HOP_FLOORS_LEVEL    50

enum {
    HOP_FLRTYPE_NONE = 0,
    HOP_FLRTYPE_NORMAL,
    HOP_FLRTYPE_MOVE,
    HOP_FLRTYPE_VANISH,
    HOP_FLRTYPE_SMALL,
    HOP_FLRTYPE_GOAL,
};

#define HOP_FLOOR_Z_MAX     4096
#define HOP_CHIPS           64
#define HOP_CHIP_ZRANGE     1024
#define HOP_CENTER_X        64
#define HOP_CENTER_Y        32
#define HOP_PI              3.141592653589793f
#define HOP_ALIGN_LEFT      0
#define HOP_ALIGN_RIGHT     2

#define hopNextFloorIdx(i)  (((i) + 1) % HOP_FLOORS_MANAGE)
#define hopMid(a, b, c)     max(min((decltype(b))(b), (decltype(b))(c)), (decltype(b))(a))
#define hopSign(n)          (((n) > 0) - ((n) < 0))

// ---- title.cpp defines ----
enum {
    HOP_TMENU = 0,
    HOP_TRECORD,
    HOP_TCREDIT,
};
enum {
    HOP_MENU_START = 0,
    HOP_MENU_SOUND,
    HOP_MENU_RECORD,
    HOP_MENU_CREDIT,
};
#define HOP_EEPROM_ADDR     30   // uses 30..55 (safe range)
// FLAPPY_EEPROM_ADDR — у config.h
#define HOP_EEPROM_SIG      0x48504552UL  // "HPER"

// ---- logo.cpp defines ----
#define HOP_SIGNAL_PTN      0xEEE3AA3AU

// ============================================================
//  STRUCTS
// ============================================================

typedef struct {
    uint8_t type;
    uint8_t pos;
    int16_t x, y, z;
    int16_t vx, vy;
    uint8_t size, sizeBack;
} HOP_FLOOR;

typedef struct {
    int16_t x, y;
} HOP_CHIP;

// ============================================================
//  PROGMEM SPRITE DATA  (from game.cpp)
// ============================================================

PROGMEM static const uint8_t hopImgPlayers[][8] = { // 8x8 x16 rotations
    { 0x66, 0x24, 0x3C, 0xFF, 0x3C, 0x5A, 0x5A, 0x3C },
    { 0x30, 0x13, 0xFD, 0x3C, 0x5A, 0xB5, 0xF4, 0x38 },
    { 0x0C, 0x44, 0x3F, 0x5D, 0xBC, 0xF4, 0x6A, 0x30 },
    { 0x26, 0x12, 0x6C, 0x9C, 0xFF, 0xED, 0x54, 0x64 },
    { 0x08, 0x69, 0x9F, 0xFC, 0xFC, 0x9F, 0x69, 0x08 },
    { 0x64, 0x54, 0xED, 0xFF, 0x9C, 0x6C, 0x12, 0x26 },
    { 0x30, 0x6A, 0xF4, 0xBC, 0x5D, 0x3F, 0x44, 0x0C },
    { 0x38, 0xF4, 0xB5, 0x5A, 0x3C, 0xFD, 0x13, 0x30 },
    { 0x3C, 0x5A, 0x5A, 0x3C, 0xFF, 0x3C, 0x24, 0x66 },
    { 0x1C, 0x2F, 0xAD, 0x5A, 0x3C, 0xBF, 0xC8, 0x0C },
    { 0x0C, 0x56, 0x2F, 0x3D, 0xBA, 0xFC, 0x22, 0x30 },
    { 0x26, 0x2A, 0xB7, 0xFF, 0x39, 0x36, 0x48, 0x64 },
    { 0x10, 0x96, 0xF9, 0x3F, 0x3F, 0xF9, 0x96, 0x10 },
    { 0x64, 0x48, 0x36, 0x39, 0xFF, 0xB7, 0x2A, 0x26 },
    { 0x30, 0x22, 0xFC, 0xBA, 0x3D, 0x2F, 0x56, 0x0C },
    { 0x0C, 0xC8, 0xBF, 0x3C, 0x5A, 0xAD, 0x2F, 0x1C },
};

PROGMEM static const uint8_t hopPosEyesMask[16] = {
    0x24, 0x34, 0x33, 0x43, 0x42, 0x41, 0x31, 0x30,
    0x20, 0x10, 0x11, 0x01, 0x02, 0x03, 0x13, 0x14
};

PROGMEM static const uint8_t hopImgFloor[][4] = { // floor patterns 4-byte each
    { 0x55, 0xAA, 0x55, 0xAA }, // NORMAL
    { 0x33, 0x66, 0xCC, 0x99 }, // MOVE
    { 0x00, 0xAA, 0x00, 0xAA }, // VANISH
    { 0x55, 0xFF, 0x55, 0xFF }  // SMALL
};

PROGMEM static const uint8_t hopImgFigures[][16] = { // 8x12 digits 0-9
    { 0x78,0xFC,0xFE,0x86,0xFE,0xFC,0x78,0x00, 0x00,0x00,0x01,0x01,0x01,0x00,0x00,0x00 },
    { 0x8C,0x8C,0xFE,0xFE,0xFE,0x86,0x80,0x00, 0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x00 },
    { 0x0C,0x86,0xE6,0xFE,0xBE,0xDC,0xC0,0x00, 0x01,0x01,0x01,0x01,0x01,0x03,0x01,0x00 },
    { 0x04,0x26,0x36,0x3E,0xFE,0xF4,0xE0,0x00, 0x01,0x03,0x03,0x03,0x03,0x01,0x00,0x00 },
    { 0xE0,0xF0,0xD8,0xFC,0xFE,0xFE,0xC0,0x00, 0x00,0x00,0x00,0x03,0x03,0x03,0x00,0x00 },
    { 0x38,0x3E,0x36,0x76,0xF6,0xE6,0xE6,0x00, 0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x00 },
    { 0x78,0xFE,0xFF,0x9F,0xF8,0xF8,0x70,0x00, 0x00,0x00,0x01,0x01,0x01,0x00,0x00,0x00 },
    { 0x0E,0x0E,0x06,0xC6,0xF6,0x7E,0x06,0x00, 0x00,0x00,0x07,0x07,0x03,0x00,0x00,0x00 },
    { 0xEE,0xFF,0x3F,0x7D,0xF9,0xFF,0xE6,0x00, 0x00,0x01,0x01,0x01,0x01,0x01,0x00,0x00 },
    { 0x3C,0x7E,0x7E,0xE6,0xFE,0xFC,0x7C,0x00, 0x00,0x02,0x07,0x07,0x03,0x01,0x00,0x00 },
};

PROGMEM static const uint8_t hopImgStart[] = { // 50x12 "Ready?"
    0x03,0xFF,0xFF,0xFF,0x33,0xF3,0xFF,0xFF,0x8E,0x00,0x00,0xE0,0xF0,0xF8,0x48,0x78,
    0x70,0x00,0x90,0xD8,0x48,0xF8,0xF8,0xF0,0x00,0x00,0xF0,0xF8,0xF8,0x1A,0xFE,0xFE,
    0xFE,0x00,0x00,0x18,0x38,0xF8,0xF8,0xD8,0xC0,0x78,0x18,0x00,0x0E,0x8F,0xB3,0xBF,
    0x1F,0x0E,0x03,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x03,0x00,0x00,0x03,0x03,
    0x03,0x03,0x01,0x00,0x01,0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x00,0x03,0x03,0x03,
    0x03,0x03,0x03,0x02,0x00,0x06,0x0E,0x0C,0x0F,0x07,0x01,0x00,0x00,0x00,0x00,0x03,
    0x03,0x03,0x00,0x00
};

PROGMEM static const uint8_t hopImgClear[] = { // 68x10 "Excellent!"
    0x03,0xFF,0xFF,0xFF,0x33,0x7B,0x7B,0x87,0xC0,0x00,0x18,0xB8,0x78,0xF8,0xE0,0xB8,
    0x18,0x00,0xE0,0xF0,0xF8,0x18,0x38,0xB0,0x00,0xE0,0xF0,0xF8,0x48,0x78,0x70,0x00,
    0x04,0xFE,0xFE,0xFE,0x00,0x00,0x04,0xFE,0xFE,0xFE,0x00,0xE0,0xF0,0xF8,0x48,0x78,
    0x70,0x00,0x10,0xF0,0xF8,0xF8,0x10,0xF8,0xF8,0x00,0x18,0xFC,0xFC,0xFE,0x18,0x18,
    0x00,0x8F,0xBF,0x9F,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x03,0x03,
    0x00,0x03,0x03,0x03,0x03,0x00,0x00,0x01,0x03,0x03,0x03,0x01,0x00,0x00,0x03,0x03,
    0x03,0x03,0x01,0x00,0x03,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x03,0x03,0x00,
    0x03,0x03,0x03,0x03,0x01,0x00,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x00,0x01,
    0x03,0x03,0x03,0x01,0x00,0x03,0x03,0x03
};

PROGMEM static const uint8_t hopImgOver[] = { // 76x10 "Game Over"
    0x78,0xFE,0xFE,0x87,0x03,0x63,0xE7,0xEF,0xEE,0x60,0x00,0x90,0xD8,0x48,0xF8,0xF8,
    0xF0,0x00,0x00,0x10,0xF8,0xF8,0xF8,0x10,0xF8,0xF8,0xF8,0x10,0xF8,0xF8,0xF8,0x00,
    0xE0,0xF0,0xF8,0x48,0x78,0x70,0x00,0x00,0x00,0x00,0x00,0x78,0xFE,0xFE,0xC3,0x83,
    0x07,0x0F,0xFE,0xFE,0x78,0x00,0x18,0x38,0xF8,0xF8,0xD8,0xC0,0x38,0x18,0x00,0xE0,
    0xF0,0xF8,0x48,0x78,0x70,0x00,0x10,0xF8,0xF8,0xF8,0x18,0x18,0x00,0x01,0x01,0x03,
    0x03,0x03,0x03,0x01,0x00,0x00,0x00,0x01,0x03,0x03,0x03,0x03,0x03,0x01,0x00,0x03,
    0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x00,0x03,0x03,0x03,0x03,0x00,0x03,0x03,0x03,
    0x03,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x03,0x03,0x03,0x03,0x01,0x01,
    0x00,0x00,0x00,0x00,0x00,0x03,0x03,0x00,0x00,0x00,0x00,0x00,0x03,0x03,0x03,0x03,
    0x01,0x00,0x03,0x03,0x03,0x03,0x03,0x00
};

// ============================================================
//  PROGMEM SPRITE DATA  (from title.cpp)
// ============================================================

PROGMEM static const uint8_t hopImgMan[][128] = { // 32x32 x4 title screen character
    {
        0x00,0x00,0x00,0x00,0x00,0xF0,0xFC,0xFE,0x1E,0x3F,0xFF,0x8F,0x1F,0xFF,0xFE,0xFE,
        0xFC,0xF0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0xC0,0xE0,0xE0,0xF3,0xF7,0xF7,0xFE,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
        0xFF,0xFC,0x7C,0x3E,0x1E,0x1E,0x1E,0x3E,0x3C,0x38,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x03,0x07,0x07,0x03,0x01,0x00,0xE0,0xF1,0xFF,0xFF,0xFF,0x3F,0x1F,0xFF,
        0xFF,0xFF,0xFE,0xF8,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x03,0x07,0x0F,0x1F,0x1F,0x1C,0x00,
        0x07,0x1F,0x7F,0xFF,0xFF,0xFC,0x70,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    },{
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x80,0x80,0x80,0xA0,0x60,0x60,0xC0,0x80,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x80,0x80,0xC0,0xC0,0xE0,0xF0,0xF8,0xF8,0xF8,0x70,0x00,
        0x78,0xFE,0xFF,0xE5,0xE5,0xE5,0xFF,0xFF,0xFF,0xFF,0xFE,0xF9,0xFF,0xFF,0xFE,0xFE,
        0xFE,0xFE,0xFE,0xFF,0xFF,0xFF,0xFF,0xEF,0xC7,0xC3,0x83,0x81,0x80,0x80,0x00,0x00,
        0x00,0x01,0x03,0x03,0x07,0x37,0x7B,0x7D,0x3D,0x3E,0x0E,0x0F,0x07,0x03,0x01,0x01,
        0x01,0x00,0x00,0x00,0x01,0x01,0x03,0x03,0x07,0x07,0x0F,0x0F,0x1F,0x1F,0x1F,0x0F,
    },{
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF0,0xFC,0xFC,0xFC,
        0xFC,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x1C,0x3E,0x3F,0x1F,0x1F,0x3F,0x7E,0xFC,0xF8,0xF0,0xFF,0xFF,0xFF,0xFF,
        0xF8,0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x83,0x8F,0xDF,0xFF,0xFF,0xFF,0xFF,
        0xFF,0xFF,0xFF,0x7E,0xFF,0x97,0x37,0x6F,0xEE,0xDC,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x1C,0x3E,0x3F,0x1F,0x0F,0x03,0x01,0x01,0x01,0x0F,
        0x3F,0x7F,0x7F,0xFE,0xFC,0xF9,0xFF,0x7E,0x7F,0x3F,0x0F,0x00,0x00,0x00,0x00,0x00,
    },{
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x80,
        0x80,0x80,0x00,0x00,0x00,0x80,0xC0,0xC0,0xE0,0xE0,0xE0,0xE0,0xC0,0xC0,0x80,0x00,
        0x00,0x00,0x00,0x00,0x00,0x80,0x80,0x80,0xC0,0xC0,0xC0,0xBC,0x7F,0x7F,0x8F,0xF7,
        0xF7,0xFF,0xFF,0xFF,0xFE,0xFF,0xE7,0xA7,0xA7,0xBF,0xFF,0xFF,0xFF,0xFF,0x7F,0x1E,
        0x00,0x00,0x7C,0xFE,0xFF,0x7F,0x0F,0x0F,0x07,0x07,0x07,0x07,0x8F,0xFF,0xFF,0xFF,
        0xE7,0xDB,0x3B,0x7B,0x77,0x7F,0x3F,0x3F,0x0F,0x01,0x01,0x01,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x0F,0x0F,0x0F,0x0F,0x07,0x07,
        0x03,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    }
};

PROGMEM static const uint8_t hopImgLetterH[] = { // 16x16
    0x03,0xFF,0xFF,0xFF,0xFF,0xFF,0xC3,0xC0,0xC0,0xC3,0xFF,0xFF,0xFF,0xFF,0xFF,0x03,
    0xC0,0xFF,0xFF,0xFF,0xFF,0xFF,0xC1,0x01,0x01,0xC1,0xFF,0xFF,0xFF,0xFF,0xFF,0xC0,
};
PROGMEM static const uint8_t hopImgLetterO[] = { // 13x11
    0xF0,0xFC,0xFE,0xFE,0xFF,0x83,0x03,0x0F,0xFF,0xFF,0xFE,0xFC,0xF8,
    0x00,0x01,0x03,0x07,0x07,0x07,0x06,0x06,0x07,0x03,0x03,0x01,0x00,
};
PROGMEM static const uint8_t hopImgLetterP[] = { // 14x15
    0x0C,0xFE,0xFE,0xFF,0xFF,0xFF,0x02,0x03,0x07,0xFF,0xFF,0xFF,0xFE,0xF8,
    0x30,0x3F,0x7F,0x7F,0x7F,0x7F,0x62,0x06,0x07,0x07,0x07,0x03,0x01,0x00,
};
PROGMEM static const uint8_t hopImgLetterE[] = { // 11x11
    0xF8,0xFC,0xFE,0xFF,0xFF,0x33,0x33,0x3F,0x3E,0x3E,0x38,
    0x00,0x01,0x03,0x07,0x07,0x07,0x06,0x06,0x06,0x03,0x03,
};
PROGMEM static const uint8_t hopImgLetterR[] = { // 11x11
    0x06,0xFE,0xFE,0xFF,0xFF,0xFF,0x0C,0x1F,0x1F,0x1F,0x0E,
    0x06,0x07,0x07,0x07,0x07,0x07,0x06,0x06,0x00,0x00,0x00,
};

// ============================================================
//  PROGMEM SPRITE DATA  (from logo.cpp)
// ============================================================

PROGMEM static const uint8_t hopImgOBN[][96] = { // 24x32 x3 letters O B N
    {   // O
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x80,0x80,0x80,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0xE0,0xF0,0x58,0xAC,0x56,0xAB,0x55,
        0xAB,0x55,0x00,0xFF,0x01,0x01,0x01,0x02,0x02,0x04,0x08,0x10,0x60,0x80,0x00,0x00,
        0x3F,0xFF,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xA8,0x5F,0xAC,0x5C,0xAC,0x5C,
        0xAC,0x5C,0xAC,0x5C,0x0C,0xCF,0x3C,0x00,0x00,0x00,0x01,0x03,0x06,0x0D,0x1A,0x15,
        0x2A,0x25,0x2A,0x25,0x2A,0x25,0x22,0x15,0x12,0x09,0x04,0x02,0x01,0x00,0x00,0x00,
    },{  // B
        0xFF,0xFF,0x57,0xAB,0x57,0xAB,0x57,0xAB,0x57,0xAB,0x03,0xFF,0x80,0x80,0x80,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF,0xFF,0x55,0xAA,0x55,0xAA,0x55,0xAA,
        0x55,0xAA,0x00,0xFF,0x00,0x00,0x00,0x01,0x01,0x02,0x04,0x08,0x30,0xC0,0x00,0x00,
        0x1F,0x7F,0xD5,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x54,0xAF,0x56,0xAE,0x56,0xAE,
        0x56,0xAE,0x56,0x2E,0x86,0x67,0x1E,0x00,0x00,0x00,0x00,0x01,0x03,0x06,0x0D,0x0A,
        0x15,0x12,0x15,0x12,0x15,0x12,0x11,0x0A,0x09,0x04,0x02,0x01,0x00,0x00,0x00,0x00,
    },{  // N
        0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x80,0xC0,0xC0,0xC0,0xC0,0x80,0x80,0x80,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xC0,0xF0,0x78,0xAC,0x56,0xAB,0x55,0xAA,
        0x55,0xAA,0x00,0xFF,0x00,0x00,0x00,0x01,0x01,0x02,0x04,0x08,0x30,0xC0,0x00,0x00,
        0xFF,0xFF,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x00,0xFF,0xFE,0xAE,0x56,0xAE,
        0x56,0xAE,0x56,0xAE,0x56,0x07,0xFE,0x00,0x1F,0x17,0x15,0x12,0x15,0x12,0x15,0x12,
        0x15,0x12,0x10,0x1F,0x17,0x12,0x15,0x12,0x15,0x12,0x15,0x12,0x15,0x10,0x1F,0x00,
    }
};


PROGMEM static const uint8_t hopImgSoft[] = { // 32x8 "SOFT"
    0xC0, 0xC6, 0xCF, 0xDF, 0xFF, 0xFB, 0x73, 0x03, 0x7C, 0xFE, 0xFF, 0xC7, 0xE3, 0xFF, 0x7F, 0x3E,
    0x00, 0xFF, 0xFF, 0xFF, 0x1B, 0x1B, 0x1B, 0x03, 0x00, 0x03, 0x03, 0xFF, 0xFF, 0xFF, 0x03, 0x03,
};

// Шрифт 6x6 з оригіналу: по 30 біт на знак, від пробілу до «_»
PROGMEM static const uint32_t hopImgFont[] = {
    0x00000000, 0x00017000, 0x000C00C0, 0x0A7CA7CA, 0x0855F542, 0x19484253, 0x1251F55E, 0x00003000,
    0x00452700, 0x001C9440, 0x0519F314, 0x0411F104, 0x00000420, 0x04104104, 0x00000400, 0x01084210,
    0x0F45145E, 0x0001F040, 0x13555559, 0x0D5D5551, 0x087C928C, 0x0D555557, 0x0D55555E, 0x010C5251,
    0x0F55555E, 0x0F555556, 0x0000A000, 0x0000A400, 0x0028C200, 0x0028A280, 0x00086280, 0x000D5040,
    0x0018E300, 0x1F24929C, 0x0D5D555F, 0x1145149C, 0x0725145F, 0x1155555F, 0x0114515F, 0x1D55545E,
    0x1F10411F, 0x0045F440, 0x07210410, 0x1D18411F, 0x1041041F, 0x1F04F05E, 0x1F04109C, 0x0F45545E,
    0x0314925F, 0x1F45D45E, 0x1B34925F, 0x0D555556, 0x0105F041, 0x0721041F, 0x0108421F, 0x0F41E41F,
    0x1D184317, 0x0109C107, 0x114D5651, 0x0045F000, 0x0001F000, 0x0001F440, 0x000C1080, 0x10410410,
};

// ============================================================
//  STATE VARIABLES
// ============================================================

// --- game state ---
uint8_t  hopState;
static uint32_t hopGameFrames;
static int      hopCounter;
static int8_t   hopIgnoreCnt;
static uint     hopScore;
static uint     hopLevel;
static bool     hopIsHiscore;
static int16_t  hopPlayerX, hopPlayerY;
static int8_t   hopPlayerJump, hopPlayerTorque;
static uint8_t  hopPlayerRotate;
static HOP_FLOOR hopFloorAry[HOP_FLOORS_MANAGE];
static uint8_t  hopFloorIdxFirst, hopFloorIdxLast;
static uint8_t  hopFlrTypes[4], hopFlrTypesNum;
static HOP_FLOOR *hopPFloorBlur;
static HOP_CHIP hopChipAry[HOP_CHIPS];
static uint16_t hopChipBaseZ;
static bool     hopIsBlink;

// --- title state ---
static uint8_t  hopTState;
static bool     hopSound = true;
static int8_t   hopMenuPos;
static int8_t   hopManX, hopManVy, hopManType;
static int8_t   hopLetterY[6], hopLetterVy[6];
static uint16_t hopLastScore;
static uint16_t hopHiScore[10];
static uint16_t hopPlayCount;
static uint32_t hopPlayMs;             // загальний час гри, мс
static bool     hopRecordLoaded;

// --- logo state ---
static uint8_t  hopLogoCounter;
static bool     hopSignalOn;

// --- module state ---
enum { HOP_MOD_LOGO=0, HOP_MOD_TITLE, HOP_MOD_GAME };
uint8_t  hopModule;
bool     hopInitialized;

// --- кнопки: натискання копляться між кроками, щоб жодне не загубилось ---
static uint8_t hopEdge;
enum { HB_UP = 1, HB_DOWN = 2, HB_A = 4, HB_B = 8 };
static bool hopBtnDown(uint8_t m) { return hopEdge & m; }

// ============================================================
//  SOUND: ноти оригіналу; менше число — важливіший звук
// ============================================================

struct HOP_NOTE { uint16_t hz, ms, rest; };
static const HOP_NOTE hopSndStart[] = {{523,90,10},{659,90,10},{784,90,10},{1047,90,10},{784,90,10},{1047,260,0},{0,0,0}};
static const HOP_NOTE hopSndJump[] = {{392,9,0},{494,9,0},{622,9,0},{784,10,0},{988,12,0},{0,0,0}};          // «стриб»: пружина вгору. Низькі ноти оригіналу (11–87 Гц) на буззері — лише клацання
static const HOP_NOTE hopSndClear[] = {{784,70,0},{988,70,0},{1175,70,0},{1568,140,20},{1175,70,0},{1568,300,0},{0,0,0}};              // один раз: у колі це пищало до самого рівня
static const HOP_NOTE hopSndOver[] = {{784,110,15},{740,110,15},{698,110,15},{659,220,30},{523,140,20},{392,380,0},{0,0,0}};
static const HOP_NOTE hopSnd1[] = {{880,12,0},{0,0,0}};
static const HOP_NOTE hopSnd2[] = {{880,14,0},{1319,22,0},{0,0,0}};
static uint8_t hopSndPrio = 255;
static void hopPlay(const HOP_NOTE* n, uint8_t prio) {
    if (!hopSound || !vs.gameSound) return;
    if (audioBusy()) { if (prio > hopSndPrio) return; audioStop(); }
    hopSndPrio = prio;
    for (; n->ms; n++) { audioTone(n->hz, n->ms); if (n->rest) audioRest(n->rest); }
}

// ============================================================
//  EEPROM
// ============================================================

static void hopSaveRecord(void) {
    int addr = HOP_EEPROM_ADDR;
    for (int i = 0; i < 4; i++) EEPROM.write(addr++, HOP_EEPROM_SIG >> (8 * i));
    for (int i = 0; i < 10; i++) { EEPROM.write(addr++, hopHiScore[i] & 0xFF); EEPROM.write(addr++, hopHiScore[i] >> 8); }
    EEPROM.write(addr++, hopPlayCount & 0xFF); EEPROM.write(addr++, hopPlayCount >> 8);
    for (int i = 0; i < 4; i++) EEPROM.write(addr++, hopPlayMs >> (8 * i));
    EEPROM.commit();
}

static void hopLoadRecord(void) {
    int addr = HOP_EEPROM_ADDR; uint32_t sig = 0;
    for (int i = 0; i < 4; i++) sig |= (uint32_t)EEPROM.read(addr++) << (8 * i);
    memset(hopHiScore, 0, sizeof hopHiScore); hopPlayCount = 0; hopPlayMs = 0;
    if (sig == HOP_EEPROM_SIG) {
        for (int i = 0; i < 10; i++, addr += 2) hopHiScore[i] = EEPROM.read(addr) | (EEPROM.read(addr + 1) << 8);
        hopPlayCount = EEPROM.read(addr) | (EEPROM.read(addr + 1) << 8); addr += 2;
        for (int i = 0; i < 4; i++) hopPlayMs |= (uint32_t)EEPROM.read(addr++) << (8 * i);
    }
    hopRecordLoaded = true;
}

static uint8_t hopSetLastScore(uint score, uint32_t frames) {   // повертає місце (0 — найкращий)
    hopLastScore = score;
    int r = 10;
    uint16_t h;
    while (r > 0 && (h = hopHiScore[r - 1]) < score) {
        if (--r < 9) hopHiScore[r + 1] = h;
    }
    if (r < 10) hopHiScore[r] = score;
    hopPlayCount++;
    hopPlayMs += frames * 50 / 3;
    hopSaveRecord();
    return r;
}

// ============================================================
//  DRAWING: ті самі функції, що в Arduboy, прямо в буфер екрана
// ============================================================

static inline void hopPx(int x, int y, bool on) {
    if (x < 0 || x > 127 || y < 0 || y > 63) return;
    uint8_t *p = u8g2.getBufferPtr() + (y >> 3) * 128 + x;
    if (on) *p |= 1 << (y & 7); else *p &= ~(1 << (y & 7));
}
static void hopBlit(int16_t x, int16_t y, const uint8_t *bmp, uint8_t w, uint8_t h, bool on = true) {
    for (int c = 0; c < w; c++) for (int r = 0; r < h; r++) if (pgm_read_byte(bmp + (r >> 3) * w + c) >> (r & 7) & 1) hopPx(x + c, y + r, on);
}
static void hopFill(int x, int y, int w, int h, bool on) { for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) hopPx(x + c, y + r, on); }
static void hopRect(int x, int y, int w, int h) { for (int c = 0; c < w; c++) { hopPx(x + c, y, true); hopPx(x + c, y + h - 1, true); } for (int r = 1; r < h - 1; r++) { hopPx(x, y + r, true); hopPx(x + w - 1, y + r, true); } }
static void hopLine(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) { hopPx(x0, y0, true); if (x0 == x1 && y0 == y1) break; int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } }
}
// Візерунок прив'язано до екрана, а не до платформи, і він непрозорий: ближня платформа закриває дальні
static void hopFillPattern(int x, int y, int w, int h, const uint8_t *ptn) {
    for (int c = max(0, x); c < min(128, x + w); c++) { uint8_t b = pgm_read_byte(ptn + (c & 3)); for (int r = max(0, y); r < min(64, y + h); r++) hopPx(c, r, b >> (r & 7) & 1); }
}
static int hopPrint(int x, int y, const char *s) {               // повертає x після тексту
    for (; *s; s++, x += 6) {
        if (*s < ' ' || *s > '_') continue;
        uint32_t p = pgm_read_dword(hopImgFont + (*s - ' '));
        for (int c = 0; c < 6; c++) for (int r = 0; r < 6; r++, p >>= 1) hopPx(x + c, y + r, p & 1);
    }
    return x;
}
static int hopDrawFigure(int16_t x, int16_t y, int value, uint8_t align) {
    int k = (value > 9) ? hopDrawFigure(x - align * 4, y, value / 10, align) : 0;
    hopBlit(x + k, y, hopImgFigures[value % 10], 8, 16);
    return k + 8 - align * 4;
}

// ============================================================
//  LOGO MODULE  (logo.cpp)
// ============================================================

static void hopInitLogo(void) { hopLogoCounter = 120; }          // 2 секунди

static bool hopUpdateLogo(void) {
    hopLogoCounter--;
    int bit = (hopLogoCounter - 15) / 3; hopSignalOn = hopLogoCounter >= 15 && bit < 32 && (HOP_SIGNAL_PTN >> bit & 1);
    if (hopSignalOn) ledFlash(0, 0, 127, 60);
    return hopLogoCounter == 0 || hopBtnDown(HB_A | HB_B);       // кнопка — пропустити (в оригіналі не можна)
}

static void hopDrawLogo(void) {
    int shake = (120 - hopLogoCounter) / 40;
    for (int i = 0; i < 3; i++) hopBlit(28 + i * 24, 12 + (i == shake) * hopSignalOn, hopImgOBN[i], 24, 32);
    hopBlit(68, 44, hopImgSoft, 32, 8);
    hopPrint(16, 58, "OBN-Y02 VER 0.22");
}

// ============================================================
//  TITLE MODULE  (title.cpp)
// ============================================================

static void hopInitTitle(void) {
    hopTState  = HOP_TMENU;
    hopMenuPos = HOP_MENU_START;
    hopManVy = 32;
    for (int i = 0; i < 6; i++) { hopLetterY[i] = -72; hopLetterVy[i] = 0; }
    if (!hopRecordLoaded) hopLoadRecord();
}

static void hopMoveObjects(void) {
    if (hopManVy < 32) {
        hopManVy++;
    } else {
        hopManX = random(25);
        hopManVy = -random(32, 97);
        hopManType = random(4);
    }
    for (int i = 0; i < 6; i++) {
        int8_t y = hopLetterY[i], vy = hopLetterVy[i];
        y += ++vy;
        if (y >= 64) { y = 64; vy = -(int8_t)sqrtf(random(64, 196)); }
        hopLetterY[i] = y; hopLetterVy[i] = vy;
    }
}

static bool hopUpdateTitle(void) {
    if (hopTState != HOP_TMENU) {
        if (hopBtnDown(HB_A | HB_B)) { hopTState = HOP_TMENU; hopPlay(hopSnd2, 255); }
        return false;
    }
    hopMoveObjects();
    if (hopBtnDown(HB_UP))   { if (hopMenuPos-- == HOP_MENU_START)  hopMenuPos = HOP_MENU_CREDIT; hopPlay(hopSnd1, 255); }
    if (hopBtnDown(HB_DOWN)) { if (hopMenuPos++ == HOP_MENU_CREDIT) hopMenuPos = HOP_MENU_START;  hopPlay(hopSnd1, 255); }
    if (hopBtnDown(HB_A)) switch (hopMenuPos) {
        case HOP_MENU_START:  return true;
        case HOP_MENU_SOUND:  hopSound = !hopSound; hopPlay(hopSnd2, 255); break;
        case HOP_MENU_RECORD: hopTState = HOP_TRECORD; hopPlay(hopSnd2, 255); break;
        case HOP_MENU_CREDIT: hopTState = HOP_TCREDIT; hopPlay(hopSnd2, 255); break;
    }
    return false;
}

static void hopDrawTitle(void) {
    char b[28];
    if (hopTState == HOP_TMENU) {
        if (hopLastScore > 0) { hopPrint(0, 0, "SCORE"); snprintf(b, sizeof b, "%u", hopLastScore); hopPrint(0, 6, b); }
        int y = 32 + hopManVy * hopManVy / 32;
        if (y < 64) hopBlit(hopManX, y, hopImgMan[hopManType], 32, 32);
        static const struct { const uint8_t *img; uint8_t w, h; } L[] = {{hopImgLetterH,16,16},{hopImgLetterO,13,16},{hopImgLetterP,14,16},{hopImgLetterP,14,16},{hopImgLetterE,11,16},{hopImgLetterR,11,16}};
        for (int i = 0, x = 22; i < 6; i++) { hopBlit(x, hopLetterY[i] / 4 + (i > 0) * 5, L[i].img, L[i].w, L[i].h); x += L[i].w + 1; }
        const char *items[] = {"START GAME", hopSound ? "SOUND ON" : "SOUND OFF", "RECORD", "CREDIT"};
        for (int i = 0; i < 4; i++) hopPrint(68 - (i == hopMenuPos) * 4, i * 6 + 40, items[i]);
        hopFill(56, hopMenuPos * 6 + 40, 5, 5, true);
    } else if (hopTState == HOP_TRECORD) {
        hopPrint(22, 4, "BEST 10 SCORES");
        hopFill(0, 12, 128, 1, true); hopFill(0, 44, 128, 1, true);
        for (int r = 0; r < 10; r++) { snprintf(b, sizeof b, "[%d] %u", r + 1, hopHiScore[r]); hopPrint(r / 5 * 60 + 4 - (r == 9) * 6, r % 5 * 6 + 14, b); }
        snprintf(b, sizeof b, "PLAY COUNT %u", hopPlayCount); hopPrint(16, 48, b);
        snprintf(b, sizeof b, "PLAY TIME  %u'%02u\"", (unsigned)(hopPlayMs / 60000), (unsigned)(hopPlayMs / 1000 % 60)); hopPrint(16, 54, b);
    } else {
        static const char *lines[] = {"- HOPPER -", "", "NOVEMBER 2017", "PROGRAMMED BY OBONO", "", "THIS PROGRAM IS", "RELEASED UNDER", "THE MIT LICENSE."};
        for (int i = 0; i < 8; i++) hopPrint(64 - (int)strlen(lines[i]) * 3, i * 6 + 8, lines[i]);
    }
}

// ============================================================
//  GAME MODULE  (game.cpp)
// ============================================================

static void hopAddFloor(uint8_t type, uint8_t pos, int16_t x, int16_t y, int16_t z) {
    HOP_FLOOR *pf = &hopFloorAry[hopFloorIdxLast];
    pf->type = type; pf->pos = pos;
    pf->x = x; pf->y = y; pf->z = z;
    float vd = random(256) * HOP_PI / 128.0f;
    int   vr = (type == HOP_FLRTYPE_MOVE) ? 256 + hopLevel * 16 : 0;
    pf->vx = (int16_t)(cosf(vd) * vr);
    pf->vy = (int16_t)(sinf(vd) * vr);
    int size = (type == HOP_FLRTYPE_SMALL) ? 36 - (int)hopLevel : 64 - (int)hopLevel * 3;
    pf->size = pf->sizeBack = max(size, 16);
}

static inline int16_t hopRnd16() { return (int16_t)((rand() & 0x7FFF) * 2); }

static void hopInitChips(void) {
    for (int i = 0; i < HOP_CHIPS; i++) { hopChipAry[i].x = hopRnd16(); hopChipAry[i].y = hopRnd16(); }
    hopChipBaseZ = 0;
}

static void hopInitLevel(bool isStart) {
    if (isStart) {
        hopState = HOP_STATE_START;
        hopGameFrames = 0; hopScore = 0; hopLevel = 0;
        hopPlay(hopSndStart, 0);
    } else {
        hopLevel++;
        audioStop();
    }
    hopFlrTypesNum = 0;
    if (hopLevel < 6)  hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_NORMAL;
    if (hopLevel == 1) hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_NORMAL;
    if (hopLevel & 1)  hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_MOVE;
    if (hopLevel & 2)  hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_VANISH;
    if ((hopLevel & 4) || hopLevel == 8) hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_SMALL;
    if (!hopFlrTypesNum) hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_SMALL;     // 17-й рівень і далі: оригінал тут ділив на нуль
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) hopFloorAry[i].type = HOP_FLRTYPE_NONE;
    hopFloorIdxFirst = hopFloorIdxLast = 0;
    hopAddFloor(HOP_FLRTYPE_NORMAL, 0, hopPlayerX, hopPlayerY, HOP_FLOOR_Z_MAX);
}

static void hopInitGame(void) {
    hopIgnoreCnt = 0;
    hopPlayerX = hopPlayerY = 0;
    hopPlayerJump = hopPlayerTorque = 0;
    hopPlayerRotate = 196;
    hopPFloorBlur = NULL;
    hopIsBlink = false;
    hopIsHiscore = false;
    hopInitLevel(true);
    hopInitChips();
}

static void hopSpringPlayer(HOP_FLOOR *pf, int diff) {
    hopScore = max(hopScore, (uint)(hopLevel * HOP_FLOORS_LEVEL + pf->pos));
    hopPlayerTorque = (random(2) * 2 - 1) * hopMid(1, diff / 512 - 2, 8);
    hopPFloorBlur = pf;
    if (pf->type == HOP_FLRTYPE_GOAL) {
        hopPlayerJump = 96;
        hopState = HOP_STATE_CLEAR;
        ledFlash(0, 255, 120, 700);
        hopPlay(hopSndClear, 2);
    } else {
        hopPlayerJump = 64;
        if (pf->type == HOP_FLRTYPE_VANISH) { pf->size--; ledFlash(255, 80, 0, 200); }
        else if (pf->type == HOP_FLRTYPE_SMALL) ledFlash(0, 160, 255, 150);
        else if (pf->type == HOP_FLRTYPE_MOVE) ledFlash(160, 0, 255, 130);
        else ledFlash(180, 180, 255, 80);
        if (hopState == HOP_STATE_START || hopState == HOP_STATE_CLEAR) hopState = HOP_STATE_GAME;
        hopPlay(hopSndJump, 3);
    }
}

static void hopMoveFloors(int sx, int sy, int sz) {
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) {
        HOP_FLOOR *pf = &hopFloorAry[i];
        if (pf->type == HOP_FLRTYPE_NONE) continue;
        pf->x += sx + pf->vx;
        pf->y += sy + pf->vy;
        pf->z += sz;
        int z = pf->z;
        if (pf->type == HOP_FLRTYPE_VANISH) {
            if (z < 0) pf->size = pf->sizeBack;
            else if (pf->size != pf->sizeBack && pf->size > 0) pf->size--;
        }
        if (sz <= 0 && z >= 0 && z + sz - 1 < 0) {
            int diff = max(abs((int16_t)(pf->x - hopPlayerX)), abs((int16_t)(pf->y - hopPlayerY)));   // різниця теж 16-бітна: простір замкнений у кільце
            if (diff < pf->size * 128) hopSpringPlayer(pf, diff);
        }
    }
    HOP_FLOOR *pf = &hopFloorAry[hopFloorIdxFirst];
    if (pf->z > HOP_FLOOR_Z_MAX) {
        pf->type = HOP_FLRTYPE_NONE;
        hopFloorIdxFirst = hopNextFloorIdx(hopFloorIdxFirst);
    }
    pf = &hopFloorAry[hopFloorIdxLast];
    int z = pf->z;
    if (hopState == HOP_STATE_GAME && z >= 0 && pf->type != HOP_FLRTYPE_GOAL) {
        uint8_t pos  = pf->pos + 1;
        uint8_t type = (pos == HOP_FLOORS_LEVEL) ? HOP_FLRTYPE_GOAL : hopFlrTypes[random(hopFlrTypesNum)];
        hopFloorIdxLast = hopNextFloorIdx(hopFloorIdxLast);
        int16_t x = hopRnd16(), y = hopRnd16();
        hopAddFloor(type, pos, x, y, z - (512 + (int)hopLevel * 32));
    }
}

static void hopMoveChips(int sx, int sy, int sz) {
    for (int i = 0; i < HOP_CHIPS; i++) { hopChipAry[i].x += sx; hopChipAry[i].y += sy; }
    hopChipBaseZ = (uint16_t)(hopChipBaseZ + sz) % HOP_CHIP_ZRANGE;
}

static void hopMovePlayer(void) {
    int vx = (int)keyDown(BTN_RIGHT) - (int)keyDown(BTN_LEFT);
    int vy = (int)keyDown(BTN_DOWN)  - (int)keyDown(BTN_UP);
    int vr = (vx != 0 && vy != 0) ? 384 : 512;
    hopPlayerX += vx * vr;
    hopPlayerY += vy * vr;
    if (vx || vy) {
        uint8_t tgt = (uint8_t)(int)(atan2f(vy, vx) * 128.0f / HOP_PI);
        int8_t  d   = tgt - hopPlayerRotate;
        if (abs(hopPlayerTorque) >= 2) {
            if (abs(d) < 3) hopPlayerTorque -= hopSign(hopPlayerTorque);
        } else hopPlayerTorque = hopMid(-2, d, 2);
    }
}

static bool hopUpdateGame(void) {
    if (hopState == HOP_STATE_PAUSE) {
        if (hopBtnDown(HB_A | HB_B)) { hopState = HOP_STATE_GAME; hopIgnoreCnt = 30; }
        return false;
    }
    int sx = -hopPlayerX / 4, sy = -hopPlayerY / 4;
    hopPlayerX += sx; hopPlayerY += sy;
    hopPlayerRotate += hopPlayerTorque;
    if (hopPlayerJump > -64) {
        if (--hopPlayerJump == 0) {
            hopPFloorBlur = NULL;
            if (hopState == HOP_STATE_CLEAR) hopInitLevel(false);
        }
    }
    if (hopState != HOP_STATE_OVER) hopMoveFloors(sx, sy, hopPlayerJump);
    hopMoveChips(sx, sy, hopPlayerJump);

    if (hopState == HOP_STATE_GAME || hopState == HOP_STATE_OVER) {
        hopMovePlayer();
        if (hopState == HOP_STATE_GAME) {
            hopGameFrames++;
            if (hopFloorAry[hopFloorIdxFirst].z < 0) {
                hopState = HOP_STATE_OVER;
                hopIsHiscore = hopSetLastScore(hopScore, hopGameFrames) == 0;
                hopCounter   = 480;                              // 8 секунд — і назад у меню гри
                if (hopIsHiscore) ledFlash(255, 220, 0, 1200); else ledFlash(220, 0, 40, 600);
                hopPlay(hopSndOver, 1);
            } else if (hopIgnoreCnt == 0 && hopBtnDown(HB_A | HB_B)) hopState = HOP_STATE_PAUSE;
        } else {
            hopCounter--;
            if (hopIgnoreCnt == 0 && hopBtnDown(HB_A | HB_B)) hopInitLevel(true);
        }
    }
    if (hopIgnoreCnt > 0) hopIgnoreCnt--;
    return hopState == HOP_STATE_OVER && hopCounter == 0;
}

static void hopDrawPlayer(void) {
    int x = hopPlayerX / 256 + HOP_CENTER_X - 4, y = hopPlayerY / 256 + HOP_CENTER_Y - 4;
    uint8_t rot = (hopPlayerRotate + 8) / 16 % 16;
    if (hopIsBlink) {
        for (int p = 0; p < 9; p++) hopBlit(x + (p % 3) - 1, y + (p / 3) - 1, hopImgPlayers[rot], 8, 8, false);
    } else {
        uint8_t p = pgm_read_byte(hopPosEyesMask + rot);
        hopFill(x + (p % 16), y + (p / 16), 4, 4, false);
    }
    hopBlit(x, y, hopImgPlayers[rot], 8, 8);
}

static void hopDrawFloors(void) {
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) {
        HOP_FLOOR *pf = &hopFloorAry[(hopFloorIdxFirst + i) % HOP_FLOORS_MANAGE];
        if (pf->type == HOP_FLRTYPE_NONE) break;
        if (pf->z < 0 || pf->size == 0) continue;
        int q = 256 + pf->z, s = pf->size * 256 / q;
        int x = pf->x / q + HOP_CENTER_X - s / 2, y = pf->y / q + HOP_CENTER_Y - s / 2;
        if (pf == hopPFloorBlur) {
            int blur = (hopPlayerJump + 16) / 32;
            x += blur * random(-1, 2);
            y += blur * random(-1, 2);
        }
        if (s <= 0) continue;
        if (pf->type == HOP_FLRTYPE_GOAL) hopFill(x, y, s, s, hopIsBlink);
        else hopFillPattern(x, y, s, s, hopImgFloor[pf->type - 1]);
        hopRect(x, y, s, s);
    }
}

static void hopDrawChips(void) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        HOP_CHIP *pc = &hopChipAry[i];
        int q1 = 256 + (hopChipBaseZ + i * (HOP_CHIP_ZRANGE / HOP_CHIPS)) % HOP_CHIP_ZRANGE, q2 = q1 + abs(hopPlayerJump);
        hopLine(pc->x / q1 + HOP_CENTER_X, pc->y / q1 + HOP_CENTER_Y, pc->x / q2 + HOP_CENTER_X, pc->y / q2 + HOP_CENTER_Y);
    }
}

static void hopDrawStrings(void) {
    if (hopState == HOP_STATE_START) { hopBlit(39, 12, hopImgStart, 50, 12); return; }
    hopPrint(0, 0, "SCORE");
    hopDrawFigure(0, 6, hopScore, HOP_ALIGN_LEFT);
    hopPrint(98, 0, "LEVEL");
    hopDrawFigure(120, 6, hopLevel + 1, HOP_ALIGN_RIGHT);
    if (hopState == HOP_STATE_CLEAR) {
        hopBlit(30, 12, hopImgClear, 68, 12);
        hopPrint(22, 46, "TRY NEXT LEVEL");
    } else if (hopState == HOP_STATE_OVER) {
        hopBlit(random(25, 28), random(11, 14), hopImgOver, 76, 12);
        if (hopIsHiscore && hopCounter % 8 < 4) hopPrint(31, 46, "NEW RECORD!");
    } else if (hopState == HOP_STATE_PAUSE) {
        hopPrint(49, 46, "PAUSE");
        hopPrint(22, 56, "HOLD B TO EXIT");
    }
}

static void hopDrawGame(void) {
    if (hopState != HOP_STATE_PAUSE) { hopDrawChips(); hopDrawFloors(); }
    hopDrawPlayer();
    hopDrawStrings();
    hopIsBlink = !hopIsBlink;
}

// ============================================================
//  MAIN ENTRY POINT
// ============================================================

static void hopExit(void) {
    if (hopModule == HOP_MOD_GAME && hopScore > 0 && (hopState == HOP_STATE_GAME || hopState == HOP_STATE_PAUSE)) hopSetLastScore(hopScore, hopGameFrames);
    audioStop(); audioEvent(SND_BACK);
    hopInitialized = false; currentMode = MODE_GAMES;
    keyConsumeAll(); exitLockUntil = millis() + 300;
}

void run(void) {
    static float acc = 0;
    static bool  logoSeen = false;
    if (!hopInitialized) {
        hopRecordLoaded = false; hopLastScore = 0; hopEdge = 0; acc = 0;
        hopSound = buzVol > 0 || audioEar();
        srand(esp_random());
        if (logoSeen) { hopModule = HOP_MOD_TITLE; hopInitTitle(); } else { hopModule = HOP_MOD_LOGO; hopInitLogo(); logoSeen = true; }
        hopInitialized = true;
    }

    if (keyPressed(BTN_UP)) hopEdge |= HB_UP;
    if (keyPressed(BTN_DOWN)) hopEdge |= HB_DOWN;
    if (keyPressed(BTN_A)) hopEdge |= HB_A;
    if (keyPressed(BTN_B)) hopEdge |= HB_B;

    bool fired = false;
    float held = uiHold(BTN_B, 900, fired);                      // утримати B — вийти звідусіль
    if (fired) { hopExit(); return; }

    // Рівно 60 кроків за секунду. Кадр на 60 к/с трохи «пливе» навколо 16.7 мс — допуск у 3 мс не дає крокам
    // збиватись по нулю чи по два; на 120 к/с крок робиться раз на два кадри
    const float STEP = 1 / 60.0f;
    acc += gDt();
    int n = (int)((acc + 0.003f) / STEP);
    if (n <= 0) return;
    acc -= n * STEP;
#if defined(GAMEOS_EMU)
    ::emuSteps += n;                     // перевірка темпу
#endif
    for (; n > 0 && hopInitialized; n--) {
        switch (hopModule) {
            case HOP_MOD_LOGO:  if (hopUpdateLogo())  { hopModule = HOP_MOD_TITLE; hopInitTitle(); } break;
            case HOP_MOD_TITLE: if (hopUpdateTitle()) { hopModule = HOP_MOD_GAME;  hopInitGame(); u8g2.startTransition(0, 300); }  break;
            case HOP_MOD_GAME:  if (hopUpdateGame())  { hopModule = HOP_MOD_TITLE; hopInitTitle(); u8g2.startTransition(0, 300); } break;
        }
        hopEdge = 0;
    }
    u8g2.clearBuffer(); u8g2.setDrawColor(1);
    switch (hopModule) {
        case HOP_MOD_LOGO:  hopDrawLogo();  break;
        case HOP_MOD_TITLE: hopDrawTitle(); break;
        case HOP_MOD_GAME:  hopDrawGame();  break;
    }
    if (held > 0.25f) uiHoldShow(held, "Exit");
    u8g2.sendBuffer();
    ledFlashUpdate();
}

} // namespace Hopper

// ── Точки входу для системи ─────────────────────────────────
void gameHopperReset() { Hopper::hopInitialized = false; }
void gameHopperRun() { Hopper::run(); }
