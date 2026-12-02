// Voltix — гра HOPPER
// Винесено з основного файлу; спільні функції системи — у voltix.h
#include "../voltix.h"

// ============================================================
// HOPPER - Full port from ArduboyWorks by OBONO (OBN-Y02 v0.22)
// Files merged: game.cpp + title.cpp + logo.cpp + MyArduboy.cpp
// Ported to: ESP32 + SH1106 128x64 OLED (U8g2) + Buzzer pin 5
// ============================================================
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


// ============================================================
//  STATE VARIABLES
// ============================================================

// --- game state ---
uint8_t  hopState;
static bool     hopToDraw;
static uint32_t hopGameFrames;
static uint32_t hopGameStartMs; // real-time tracking for play duration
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
static bool     hopTDraw;
static bool     hopSound;
static int8_t   hopMenuPos;
static int8_t   hopManX, hopManVy, hopManType;
static int8_t   hopLetterY[6], hopLetterVy[6];
static uint16_t hopLastScore;
static uint16_t hopHiScore[10];
static uint16_t hopPlayCount;
static uint32_t hopPlayFrames;
static bool     hopRecordLoaded;

// --- logo state ---
static uint8_t  hopLogoCounter;
static bool     hopSignalOn;
static uint8_t  hopTitleInputLock; // кадри блокування кнопок після інтро

// --- module state ---
enum { HOP_MOD_LOGO=0, HOP_MOD_TITLE, HOP_MOD_GAME };
uint8_t  hopModule;
bool            hopInitialized;
static uint32_t hopLastFrame;

// ============================================================
//  SOUND (ESP32 buzzer, replaces ArduboyPlaytune)
// ============================================================

static void hopBuzTone(uint16_t freq, uint32_t ms) {
    if (!hopSound) return;
    audioTone(freq, (uint16_t)ms);
}

static void hopSoundStart(void) {
    // MIDI notes 72,74,76,77,79 → C5 D5 E5 F5 G5
    static const uint16_t f[] = {523,587,659,698,784};
    for (int i = 0; i < 5; i++) { hopBuzTone(f[i], 60); audioRest(10); }
}

static void hopSoundJump(void) {
    if (!hopSound) return;
    for (int f = 150; f <= 900; f += 100) audioTone(f, 7);
}

static void hopSoundClear(void) {
    // Three celebratory notes: A5 B5 C6
    static const uint16_t f[] = {880, 988, 1047};
    for (int i = 0; i < 3; i++) { hopBuzTone(f[i], 80); audioRest(30); }
}

static void hopSoundOver(void) {
    hopBuzTone(330, 80);
    hopBuzTone(262, 120);
}

static void hopSoundClick(void) {
    hopBuzTone(1200, 12);
}

static void hopSoundClick2(void) {
    hopBuzTone(1480, 18);
}

// ============================================================
//  EEPROM  (replaces AVR EEPROM, uses Arduino EEPROM + commit)
// ============================================================

static void hopSaveRecord(void) {
    int addr = HOP_EEPROM_ADDR;
    // signature
    EEPROM.write(addr++, (HOP_EEPROM_SIG      ) & 0xFF);
    EEPROM.write(addr++, (HOP_EEPROM_SIG >>  8) & 0xFF);
    EEPROM.write(addr++, (HOP_EEPROM_SIG >> 16) & 0xFF);
    EEPROM.write(addr++, (HOP_EEPROM_SIG >> 24) & 0xFF);
    // top 10 scores
    for (int i = 0; i < 10; i++) {
        EEPROM.write(addr++, hopHiScore[i] & 0xFF);
        EEPROM.write(addr++, (hopHiScore[i] >> 8) & 0xFF);
    }
    // play count
    EEPROM.write(addr++, hopPlayCount & 0xFF);
    EEPROM.write(addr++, (hopPlayCount >> 8) & 0xFF);
    // play frames
    EEPROM.write(addr++, (hopPlayFrames      ) & 0xFF);
    EEPROM.write(addr++, (hopPlayFrames >>  8) & 0xFF);
    EEPROM.write(addr++, (hopPlayFrames >> 16) & 0xFF);
    EEPROM.write(addr++, (hopPlayFrames >> 24) & 0xFF);
    EEPROM.commit();
}

static void hopLoadRecord(void) {
    int addr = HOP_EEPROM_ADDR;
    uint32_t sig =  (uint32_t)EEPROM.read(addr)
                 | ((uint32_t)EEPROM.read(addr+1) << 8)
                 | ((uint32_t)EEPROM.read(addr+2) << 16)
                 | ((uint32_t)EEPROM.read(addr+3) << 24);
    addr += 4;
    if (sig == HOP_EEPROM_SIG) {
        for (int i = 0; i < 10; i++) {
            hopHiScore[i] = EEPROM.read(addr) | (EEPROM.read(addr+1) << 8);
            addr += 2;
        }
        hopPlayCount  = EEPROM.read(addr) | (EEPROM.read(addr+1) << 8); addr += 2;
        hopPlayFrames = (uint32_t)EEPROM.read(addr)
                      | ((uint32_t)EEPROM.read(addr+1) << 8)
                      | ((uint32_t)EEPROM.read(addr+2) << 16)
                      | ((uint32_t)EEPROM.read(addr+3) << 24);
    } else {
        memset(hopHiScore, 0, sizeof(hopHiScore));
        hopPlayCount  = 0;
        hopPlayFrames = 0;
    }
    hopRecordLoaded = true;
}

// setLastScore — called when game over, returns rank (0=best)
static uint8_t hopSetLastScore(uint score, uint32_t frames) {
    hopLastScore = score;
    int r = 10;
    uint16_t h;
    while (r > 0 && (h = hopHiScore[r-1]) < score) {
        if (--r < 9) hopHiScore[r+1] = h;
    }
    if (r < 10) hopHiScore[r] = score;
    hopPlayCount++;
    hopPlayFrames += frames;
    hopSaveRecord();
    return r;
}

// ============================================================
//  DRAWING HELPERS  (replaces Arduboy draw calls with U8g2)
// ============================================================

// Draw column-major 8-pixel-tall bitmap (Arduboy OLED native format)
// w columns, each byte = 8 vertical pixels LSB-top
static void hopBlit(int16_t x, int16_t y, const uint8_t *bmp, uint8_t w, uint8_t h) {
    uint8_t pages = (h + 7) / 8;
    for (uint8_t col = 0; col < w; col++) {
        for (uint8_t page = 0; page < pages; page++) {
            uint8_t b = pgm_read_byte(bmp + page * w + col);
            for (uint8_t bit = 0; bit < 8; bit++) {
                int16_t py = y + page * 8 + bit;
                if (py < 0 || py >= 64) continue;
                int16_t px = x + col;
                if (px < 0 || px >= 128) continue;
                if (b & (1 << bit)) u8g2.drawPixel(px, py);
            }
        }
    }
}

// Draw player sprite: 8x8, column bytes, single page
static void hopBlitPlayer(int16_t x, int16_t y, const uint8_t *bmp) {
    for (uint8_t col = 0; col < 8; col++) {
        uint8_t b = pgm_read_byte(bmp + col);
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (b & (1 << bit)) {
                int16_t px = x + col, py = y + bit;
                if (px >= 0 && px < 128 && py >= 0 && py < 64)
                    u8g2.drawPixel(px, py);
            }
        }
    }
}

// Draw digit figure (8x12 bitmap, 2 pages of 8 cols)
static int hopDrawFigure(int16_t x, int16_t y, int value, uint8_t align) {
    int k = (value > 9) ? hopDrawFigure(x - align * 4, y, value / 10, align) : 0;
    hopBlit(x + k, y, hopImgFigures[value % 10], 8, 12);
    return k + 8 - align * 4;
}

// Patterned filled rectangle (4-byte repeating pattern)
static void hopFillRect(int16_t x, int16_t y, uint8_t w, int8_t h, const uint8_t *ptn) {
    for (int8_t row = 0; row < h; row++) {
        int16_t py = y + row;
        if (py < 0 || py >= 64) continue;
        uint8_t rowPtn = pgm_read_byte(ptn + (row & 3));
        for (uint8_t col = 0; col < w; col++) {
            int16_t px = x + col;
            if (px < 0 || px >= 128) continue;
            if (rowPtn & (1 << (col & 7))) u8g2.drawPixel(px, py);
        }
    }
}

// ============================================================
//  LOGO MODULE  (logo.cpp)
// ============================================================

static void hopInitLogo(void) {
    hopLogoCounter = 45; // ~0.75 сек (було 1.5)
}

static bool hopUpdateLogo(void) {
    if (btn(BTN_A) || btn(BTN_B)) { hopLogoCounter = 1; }
    hopLogoCounter--;
    if (hopLogoCounter > 15)
        hopSignalOn = (HOP_SIGNAL_PTN >> (hopLogoCounter - 15) / 3) & 1;
    return (hopLogoCounter == 0);
}

static void hopDrawLogo(void) {
    u8g2.clearBuffer();
    int shake = (120 - hopLogoCounter) / 40;
    for (int i = 0; i < 3; i++) {
        int iy = 12 + (i == shake ? (int)hopSignalOn : 0);
        hopBlit(28 + i * 24, iy, hopImgOBN[i], 24, 32);
    }
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(16, 62, "OBN-Y02 VER 0.22");
    u8g2.sendBuffer();
}

// ============================================================
//  TITLE MODULE  (title.cpp)
// ============================================================

static void hopTitleInitObjects(void) {
    hopManVy = 32;
    for (int i = 0; i < 6; i++) { hopLetterY[i] = -72; hopLetterVy[i] = 0; }
}

static void hopTitleMoveObjects(void) {
    if (hopManVy < 32) {
        hopManVy++;
    } else {
        hopManX   = random(25);
        hopManVy  = -random(32, 97);
        hopManType = random(4);
    }
    for (int i = 0; i < 6; i++) {
        int8_t y = hopLetterY[i], vy = hopLetterVy[i];
        y += ++vy;
        if (y >= 64) { y = 64; vy = -(int8_t)sqrt((float)random(64,196)); }
        hopLetterY[i] = y; hopLetterVy[i] = vy;
    }
}

static bool hopTitleHandleButtons(void) {
    static bool lastUp=false,lastDown=false,lastAB=false;
    bool up  = btn(BTN_UP),   dn = btn(BTN_DOWN);
    bool ab  = btn(BTN_A);  // тільки A підтверджує вибір; B — вихід (обробляється в run())

    if (up && !lastUp) {
        if (hopMenuPos-- == HOP_MENU_START) hopMenuPos = HOP_MENU_CREDIT;
        hopSoundClick();
    }
    if (dn && !lastDown) {
        if (hopMenuPos++ == HOP_MENU_CREDIT) hopMenuPos = HOP_MENU_START;
        hopSoundClick();
    }
    lastUp = up; lastDown = dn;

    bool ret = false;
    if (ab && !lastAB) {
        switch (hopMenuPos) {
            case HOP_MENU_START:  ret = true; break;
            case HOP_MENU_RECORD: hopTState = HOP_TRECORD; hopSoundClick2(); break;
            case HOP_MENU_CREDIT: hopTState = HOP_TCREDIT; hopSoundClick2(); break;
        }
    }
    lastAB = ab;
    return ret;
}

static void hopDrawTitleLetters(void) {
    // Draw "Hopper" letters bouncing
    struct { const uint8_t *img; uint8_t w; uint8_t h; } letters[] = {
        {hopImgLetterH,16,16},{hopImgLetterO,13,11},{hopImgLetterP,14,15},
        {hopImgLetterP,14,15},{hopImgLetterE,11,11},{hopImgLetterR,11,11},
    };
    for (int i = 0, x = 22; i < 6; i++) {
        int16_t ly = hopLetterY[i] / 4 + (i > 0 ? 5 : 0);
        hopBlit(x, ly, letters[i].img, letters[i].w, letters[i].h);
        x += letters[i].w + 1;
    }
}

static void hopDrawTitleMenu(void) {
    u8g2.setFont(u8g2_font_5x7_tr);
    // last score
    if (hopLastScore > 0) {
        u8g2.drawStr(0, 7, "SCORE");
        u8g2.setCursor(0, 14); u8g2.print(hopLastScore);
    }
    // bouncing man
    int16_t my = 32 + hopManVy * hopManVy / 32;
    if (my < 64) hopBlit(hopManX, my, hopImgMan[hopManType], 32, 32);
    // letters
    hopDrawTitleLetters();
    // menu items
    static const char *items[] = {"START GAME","RECORD","CREDIT"};
    for (int i = 0; i < 3; i++) {
        int16_t mx = 68 - (i == hopMenuPos ? 4 : 0);
        u8g2.drawStr(mx, i * 7 + 40, items[i]);
    }
    // cursor
    u8g2.drawBox(57, hopMenuPos * 7 + 34, 5, 5);
}

static void hopDrawTitleRecord(void) {
    char buf[20];
    // ── Header bar ──────────────────────────────────────────────
    u8g2.drawBox(0, 0, 128, 11);
    u8g2.setDrawColor(0);
    u8g2.setFont(u8g2_font_6x10_tf);
    int hw = u8g2.getStrWidth("BEST SCORES");
    u8g2.drawStr((128 - hw) / 2, 9, "BEST SCORES");
    u8g2.setDrawColor(1);

    // ── Top 5 records ───────────────────────────────────────────
    // Row height = 10, starts at y=12, 5 rows → ends at y=62
    for (int i = 0; i < 5; i++) {
        int y = 21 + i * 10;

        // Highlight #1 row
        if (i == 0 && hopHiScore[0] > 0) {
            u8g2.drawRFrame(0, y - 9, 128, 11, 2);
        }

        // Rank badge
        u8g2.setFont(u8g2_font_5x7_tr);
        if      (i == 0) u8g2.drawStr(2, y, "#1");
        else if (i == 1) u8g2.drawStr(2, y, "#2");
        else if (i == 2) u8g2.drawStr(2, y, "#3");
        else { sprintf(buf, "#%d", i+1); u8g2.drawStr(2, y, buf); }

        // Score value — big font for top3
        if (hopHiScore[i] == 0) {
            u8g2.setFont(u8g2_font_5x7_tr);
            u8g2.drawStr(22, y, "- - -");
        } else {
            if (i < 3) u8g2.setFont(u8g2_font_6x10_tf);
            else       u8g2.setFont(u8g2_font_5x7_tr);
            sprintf(buf, "%d", hopHiScore[i]);
            u8g2.drawStr(22, y, buf);
        }

        // Medal icons (right side)
        if      (i == 0 && hopHiScore[0] > 0) { u8g2.setFont(u8g2_font_5x7_tr); u8g2.drawStr(96, y, "*BEST*"); }
        else if (i == 1 && hopHiScore[1] > 0) { u8g2.setFont(u8g2_font_5x7_tr); u8g2.drawStr(101, y, "2nd"); }
        else if (i == 2 && hopHiScore[2] > 0) { u8g2.setFont(u8g2_font_5x7_tr); u8g2.drawStr(101, y, "3rd"); }
    }

    // ── Footer bar ──────────────────────────────────────────────
    u8g2.drawBox(0, 54, 128, 10);
    u8g2.setDrawColor(0);
    u8g2.setFont(u8g2_font_4x6_tf);
    sprintf(buf, "games: %u", hopPlayCount);
    int fw2 = u8g2.getStrWidth(buf);
    u8g2.drawStr((128 - fw2) / 2, 62, buf);
    u8g2.setDrawColor(1);
}

static void hopDrawTitleCredit(void) {
    u8g2.setFont(u8g2_font_5x7_tr);
    static const char *lines[] = {
        "- HOPPER -", "", "NOVEMBER 2017",
        "PROGRAMMED BY OBONO", "", "THIS PROGRAM IS",
        "RELEASED UNDER", "THE MIT LICENSE."
    };
    for (int i = 0; i < 8; i++) {
        int16_t lx = 64 - strlen(lines[i]) * 3;
        u8g2.drawStr(lx, i * 7 + 8, lines[i]);
    }
}

static void hopInitTitle(void) {
    hopTState  = HOP_TMENU;
    hopMenuPos = HOP_MENU_START;
    hopTDraw   = true;
    hopTitleInitObjects();
    hopSound   = (buzVol > 0); // sync with global sound setting
    hopTitleInputLock = 20; // ~0.3с блокування після інтро/game over (було 45)
    if (!hopRecordLoaded) hopLoadRecord();
}

static bool hopUpdateTitle(void) {
    bool ret = false;
    if (hopTitleInputLock > 0) {
        hopTitleInputLock--;
        hopTitleMoveObjects();
        hopTDraw = true;
        randomSeed(esp_random());
        return false;
    }
    if (hopTState == HOP_TMENU) {
        hopTitleMoveObjects();
        ret = hopTitleHandleButtons();
        hopTDraw = true;
    } else {
        static bool lastA   = false;
        static bool lastB   = false;
        static uint32_t aHoldMs = 0;
        static bool aResetDone = false;
        bool aBtn = btn(BTN_A);
        bool bBtn = btn(BTN_B);
        // A: track hold start
        if (aBtn && !lastA) { aHoldMs = millis(); aResetDone = false; }
        // A held 1s → reset records (once per press)
        if (aBtn && !aResetDone && (millis() - aHoldMs > 900)) {
            memset(hopHiScore, 0, sizeof(hopHiScore));
            hopPlayCount  = 0;
            hopPlayFrames = 0;
            hopSaveRecord();
            hopTDraw = true;
            aResetDone = true;
        }
        // B → exit back to menu
        if (bBtn && !lastB) {
            hopTState = HOP_TMENU;
            hopSoundClick2();
            hopTDraw = true;
            while(keyRawDown(BTN_B)) delay(10);
        }
        lastA = aBtn;
        lastB = bBtn;
    }
    randomSeed(esp_random());
    return ret;
}

static void hopDrawTitle(void) {
    if (!hopTDraw) return;
    u8g2.clearBuffer();
    switch (hopTState) {
        case HOP_TMENU:   hopDrawTitleMenu();   break;
        case HOP_TRECORD: hopDrawTitleRecord(); break;
        case HOP_TCREDIT: hopDrawTitleCredit(); break;
    }
    u8g2.sendBuffer();
    hopTDraw = false;
}

// ============================================================
//  GAME MODULE  (game.cpp)
// ============================================================

static void hopAddFloor(uint8_t type, uint8_t pos, int16_t x, int16_t y, int16_t z) {
    HOP_FLOOR *pf = &hopFloorAry[hopFloorIdxLast];
    pf->type = type; pf->pos = pos;
    pf->x = x; pf->y = y; pf->z = z;
    float vd = random(256) * HOP_PI / 128.0f;
    int   vr = (type == HOP_FLRTYPE_MOVE) ? 420 + hopLevel * 28 : 0;
    pf->vx = (int16_t)(cosf(vd) * vr);
    pf->vy = (int16_t)(sinf(vd) * vr);
    uint8_t sz = (type == HOP_FLRTYPE_SMALL)
                 ? (uint8_t)max(0, 32 - (int)hopLevel)
                 : (uint8_t)max(0, 58 - (int)hopLevel * 3);
    pf->size = pf->sizeBack = max(sz, (uint8_t)14);
}

static void hopInitChips(void) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        hopChipAry[i].x = (rand() & 0x7FFF) * 2;
        hopChipAry[i].y = (rand() & 0x7FFF) * 2;
    }
    hopChipBaseZ = 0;
}

static void hopInitLevel(bool isStart) {
    if (isStart) {
        hopState = HOP_STATE_START;
        hopGameFrames = 0; hopGameStartMs = millis(); hopScore = 0; hopLevel = 0;
        if (hopSound) hopSoundStart();
    } else {
        hopLevel++;
    }
    hopFlrTypesNum = 0;
    if (hopLevel < 6)         hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_NORMAL;
    if (hopLevel == 1)        hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_NORMAL;
    if (hopLevel & 1)         hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_MOVE;
    if (hopLevel & 2)         hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_VANISH;
    if ((hopLevel & 4) || hopLevel == 8) hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_SMALL;
    if (hopFlrTypesNum == 0)  hopFlrTypes[hopFlrTypesNum++] = HOP_FLRTYPE_MOVE;
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) hopFloorAry[i].type = HOP_FLRTYPE_NONE;
    hopFloorIdxFirst = hopFloorIdxLast = 0;
    hopAddFloor(HOP_FLRTYPE_NORMAL, 0, hopPlayerX, hopPlayerY, HOP_FLOOR_Z_MAX);
}

static void hopInitGame(void) {
    hopPlayerX = hopPlayerY = 0;
    hopPlayerJump = hopPlayerTorque = 0;
    hopPlayerRotate = 196;
    hopPFloorBlur = NULL;
    hopIsBlink = false;
    if (!hopRecordLoaded) hopLoadRecord();
    hopIsHiscore = false;
    hopSound = (buzVol > 0); // sync with global sound setting
    hopInitLevel(true);
    hopInitChips();
}

static void hopSpringPlayer(HOP_FLOOR *pf, int diff) {
    hopScore = max(hopScore, (uint)(hopLevel * HOP_FLOORS_LEVEL + pf->pos));
    // Автозбереження кожні 15 очок
    if (hopScore > 0 && hopScore % 15 == 0) {
        if (hopScore > hopHiScore[0]) {
            hopSetLastScore(hopScore, millis() - hopGameStartMs);
            hopSaveRecord();
        }
    }
    hopPlayerTorque = (random(2)*2-1) * hopMid(1, diff/512-2, 8);
    hopPFloorBlur = pf;
    if (pf->type == HOP_FLRTYPE_GOAL) {
        hopPlayerJump = 96;
        hopState = HOP_STATE_CLEAR;
        ledFlash(0, 255, 120, 700);      // level clear — bright green
        if (hopSound) hopSoundClear();
    } else {
        hopPlayerJump = 64;
        if (pf->type == HOP_FLRTYPE_VANISH) {
            pf->size--;
            ledFlash(255, 80,  0, 200);  // vanish — orange
        } else if (pf->type == HOP_FLRTYPE_SMALL) {
            ledFlash(0, 160, 255, 150);  // small — electric blue
        } else if (pf->type == HOP_FLRTYPE_MOVE) {
            ledFlash(160, 0, 255, 130);  // moving — violet
        } else {
            ledFlash(180, 180, 255, 80); // normal — cool white
        }
        if (hopState == HOP_STATE_START || hopState == HOP_STATE_CLEAR)
            hopState = HOP_STATE_GAME;
        if (hopSound) hopSoundJump();
    }
}

static void hopMoveFloors(int sx, int sy, int sz) {
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) {
        HOP_FLOOR *pf = &hopFloorAry[i];
        if (pf->type == HOP_FLRTYPE_NONE) continue;
        pf->x += sx + pf->vx;
        pf->y += sy + pf->vy;
        pf->z += sz;
        if (pf->type == HOP_FLRTYPE_VANISH) {
            if (pf->z < 0) pf->size = pf->sizeBack;
            else if (pf->size != pf->sizeBack && pf->size > 0) pf->size--;
        }
        if (sz <= 0 && pf->z >= 0 && pf->z + sz - 1 < 0) {
            int diff = max(abs(pf->x - hopPlayerX), abs(pf->y - hopPlayerY));
            if (diff < pf->size * 128) hopSpringPlayer(pf, diff);
        }
    }
    HOP_FLOOR *pFirst = &hopFloorAry[hopFloorIdxFirst];
    if (pFirst->z > HOP_FLOOR_Z_MAX) {
        pFirst->type = HOP_FLRTYPE_NONE;
        hopFloorIdxFirst = hopNextFloorIdx(hopFloorIdxFirst);
    }
    HOP_FLOOR *pLast = &hopFloorAry[hopFloorIdxLast];
    if (hopState == HOP_STATE_GAME && pLast->z >= 0 && pLast->type != HOP_FLRTYPE_GOAL) {
        uint8_t pos  = pLast->pos + 1;
        uint8_t type = (pos == HOP_FLOORS_LEVEL) ? HOP_FLRTYPE_GOAL
                                                  : hopFlrTypes[random(hopFlrTypesNum)];
        hopFloorIdxLast = hopNextFloorIdx(hopFloorIdxLast);
        hopAddFloor(type, pos, (rand() & 0x7FFF)*2, (rand() & 0x7FFF)*2, pLast->z - (460 + hopLevel*30));
    }
}

static void hopMoveChips(int sx, int sy, int sz) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        hopChipAry[i].x += sx;
        hopChipAry[i].y += sy;
    }
    hopChipBaseZ = (hopChipBaseZ + sz) % HOP_CHIP_ZRANGE;
}

static void hopMovePlayer(void) {
    int vx = (int)btn(BTN_RIGHT) - (int)btn(BTN_LEFT);
    int vy = (int)btn(BTN_DOWN)  - (int)btn(BTN_UP);
    int vr = (vx != 0 && vy != 0) ? 820 : 1000;
    hopPlayerX += vx * vr;
    hopPlayerY += vy * vr;
    if (vx || vy) {
        uint8_t tgt = (uint8_t)(atan2f((float)vy,(float)vx) * 128.0f / HOP_PI);
        int8_t  d   = (int8_t)(tgt - hopPlayerRotate);
        if (abs(hopPlayerTorque) >= 2) {
            if (abs(d) < 3) hopPlayerTorque -= hopSign(hopPlayerTorque);
        } else {
            hopPlayerTorque = hopMid(-2, d, 2);
        }
    }
}

static bool hopUpdateGame(void) {
    if (hopState == HOP_STATE_PAUSE) {
        static bool pauseLastA = true;
        bool aNow = (keyDown(BTN_A));
        bool bNow = (keyDown(BTN_B));
        // A+B = exit to games menu
        if (aNow && bNow) {
            hopState = HOP_STATE_GAME;
            hopModule = HOP_MOD_TITLE;
            hopInitTitle();
            while(keyRawDown(BTN_A) || keyRawDown(BTN_B)) delay(10);
            exitLockUntil = millis() + 400;
            pauseLastA = true;
            hopToDraw = true;
            return false;
        }
        // A alone = resume
        if (aNow && !bNow && !pauseLastA) {
            hopState = HOP_STATE_GAME;
            pauseLastA = true;
        } else {
            pauseLastA = aNow;
        }
        hopToDraw = true;
        return false;
    }
    int sx = -hopPlayerX / 3, sy = -hopPlayerY / 3;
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
                uint8_t r = hopSetLastScore(hopScore, millis() - hopGameStartMs);
                hopIsHiscore = (r == 0);
                hopCounter   = 180;  // ~1.5с при 120fps — достатньо щоб побачити екран
                if (hopIsHiscore) { ledFlash(255, 220, 0, 1200); } // RECORD — gold burst
                else              ledFlash(220, 0,  40, 600);  // game over — crimson
                if (hopSound) hopSoundOver();
            } else if (hopIgnoreCnt == 0) {
                static bool lastAB2 = false;
                bool ab = btn(BTN_A) && !btn(BTN_B); // A alone = pause; A+B = exit (handled in run())
                if (ab && !lastAB2) { hopState = HOP_STATE_PAUSE; }
                lastAB2 = ab;
            }
        } else {
            if (hopCounter > 0) hopCounter--;
            static bool lastAB3 = false;
            bool ab = btn(BTN_A) || btn(BTN_B);
            // A або B після того як counter дійшов до 0 — рестарт рівня
            if (hopCounter == 0 && hopIgnoreCnt == 0 && ab && !lastAB3) hopInitLevel(true);
            lastAB3 = ab;
        }
    }
    if (hopIgnoreCnt > 0) hopIgnoreCnt--;
    hopToDraw = true;
    return false; // ніколи не автовиходимо — тільки A+B exit у run()
}

static void hopDrawPlayer(void) {
    int8_t  x = hopPlayerX / 256 + HOP_CENTER_X - 4;
    int8_t  y = hopPlayerY / 256 + HOP_CENTER_Y - 4;
    uint8_t rot = (hopPlayerRotate + 8) / 16 % 16;
    const uint8_t *bmp = hopImgPlayers[rot];

    // Pass 1: чорний outline — стираємо всі 8 сусідніх пікселів
    u8g2.setDrawColor(0);
    for(int8_t dy = -1; dy <= 1; dy++) {
        for(int8_t dx = -1; dx <= 1; dx++) {
            if(dx == 0 && dy == 0) continue;
            for(uint8_t col = 0; col < 8; col++) {
                uint8_t b = pgm_read_byte(bmp + col);
                for(uint8_t bit = 0; bit < 8; bit++) {
                    if(b & (1 << bit)) {
                        int16_t px = x + col + dx, py = y + bit + dy;
                        if(px >= 0 && px < 128 && py >= 0 && py < 64)
                            u8g2.drawPixel(px, py);
                    }
                }
            }
        }
    }
    // Pass 2: малюємо спрайт білим
    u8g2.setDrawColor(1);
    hopBlitPlayer(x, y, bmp);
}

static void hopDrawFloors(void) {
    for (int i = 0; i < HOP_FLOORS_MANAGE; i++) {
        HOP_FLOOR *pf = &hopFloorAry[(hopFloorIdxFirst + i) % HOP_FLOORS_MANAGE];
        if (pf->type == HOP_FLRTYPE_NONE) break;
        if (pf->z < 0 || pf->size == 0) continue;
        int16_t q = 256 + pf->z;
        uint8_t s = (uint8_t)(pf->size * 256 / q);
        if (s == 0) continue;
        int16_t x = pf->x / q + HOP_CENTER_X - s / 2;
        int16_t y = pf->y / q + HOP_CENTER_Y - s / 2;
        if (pf == hopPFloorBlur) {
            int blur = (hopPlayerJump + 16) / 32;
            x += blur * (random(3) - 1);
            y += blur * (random(3) - 1);
        }
        if (pf->type == HOP_FLRTYPE_GOAL) {
            if (hopIsBlink) u8g2.drawBox(x, y, s, s);
            else            u8g2.drawFrame(x, y, s, s);
        } else {
            hopFillRect(x, y, s, s, hopImgFloor[pf->type - 1]);
            u8g2.drawFrame(x, y, s, s);
        }
    }
}

static void hopDrawChips(void) {
    for (int i = 0; i < HOP_CHIPS; i++) {
        HOP_CHIP *pc = &hopChipAry[i];
        int16_t q1 = 256 + (int16_t)((hopChipBaseZ + (uint16_t)(i*(HOP_CHIP_ZRANGE/HOP_CHIPS))) % HOP_CHIP_ZRANGE);
        int16_t x1 = pc->x / q1 + HOP_CENTER_X;
        int16_t y1 = pc->y / q1 + HOP_CENTER_Y;
        int16_t q2 = q1 + abs(hopPlayerJump);
        int16_t x2 = pc->x / q2 + HOP_CENTER_X;
        int16_t y2 = pc->y / q2 + HOP_CENTER_Y;
        if (x1>=0&&x1<128&&y1>=0&&y1<64&&x2>=0&&x2<128&&y2>=0&&y2<64)
            u8g2.drawLine(x1,y1,x2,y2);
    }
}

static void hopDrawStrings(void) {
    u8g2.setFont(u8g2_font_5x7_tr);
    if (hopState == HOP_STATE_START) {
        hopBlit(39, 12, hopImgStart, 50, 12);
        return;
    }
    // Score: top-left — label then digits below
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(0, 7, "SC");
    hopDrawFigure(0, 8, hopScore, 0);
    // Level: top-right — "LV" then digit immediately to the right, same line
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(103, 7, "LV");
    hopDrawFigure(116, 2, hopLevel + 1, 0);

    if (hopState == HOP_STATE_CLEAR) {
        hopBlit(30, 12, hopImgClear, 68, 10);
        u8g2.drawStr(22, 57, "TRY NEXT LEVEL");
    } else if (hopState == HOP_STATE_OVER) {
        hopBlit(26 + random(3), 12 + random(3), hopImgOver, 76, 10);
        u8g2.drawStr(0, 50, "BEST:");
        u8g2.setCursor(36, 50); u8g2.print(hopHiScore[0]);
        if (hopIsHiscore && (hopCounter / 4) % 2 == 0)
            u8g2.drawStr(26, 60, "NEW RECORD!");
    } else if (hopState == HOP_STATE_PAUSE) {
        u8g2.setFont(u8g2_font_7x13B_tr);
        u8g2.drawStr(41, 32, "PAUSE");
        u8g2.setFont(u8g2_font_5x7_tr);
        u8g2.drawStr(17, 46, "A:resume  A+B:menu");
    }
}

static void hopDrawGame(void) {
    if (!hopToDraw) return;
    u8g2.clearBuffer();
    if (hopState != HOP_STATE_PAUSE) {
        // Normal game: draw everything
        hopDrawChips();
        hopDrawFloors();
    }
    hopDrawPlayer(); // always draw player (man stays visible on pause)
    hopDrawStrings();
    hopIsBlink = !hopIsBlink;
    hopToDraw = false;
    u8g2.sendBuffer();
}

// ============================================================
//  MAIN ENTRY POINT
// ============================================================

void run(void) {
    static uint32_t bHoldStart = 0;
    static bool hopFirstRun = true;  // logo тільки один раз за сесію

    // Initialize on first entry
    if (!hopInitialized) {
        hopRecordLoaded = false;
        hopLastScore    = 0;
        if (hopFirstRun) {
            hopModule    = HOP_MOD_LOGO;
            hopInitLogo();
            hopFirstRun  = false;
        } else {
            hopModule    = HOP_MOD_TITLE;
            hopInitTitle();
        }
        hopInitialized  = true;
        hopLastFrame    = millis();
    }

    // фіксований крок 10 мс (100 кроків/с): раніше було 4 мс, і з швидким екраном
    // гра летіла «зі швидкістю світла»; тепер швидкість однакова за будь-яких к/с
    uint32_t now = millis();
    if (now - hopLastFrame < gameTickMs(10)) return;
    hopLastFrame = now;

    // A+B simultaneously → exit to games menu from anywhere (game or title)
    bool aBtn = keyDown(BTN_A);
    bool bBtn = keyDown(BTN_B);
    if (aBtn && bBtn) {
        // Зберігаємо рекорд при виході
        if (hopScore > 0) { hopSetLastScore(hopScore, millis() - hopGameStartMs); hopSaveRecord(); }
        else { hopSaveRecord(); }
        hopInitialized = false;
        currentMode = MODE_GAMES;
        // wait for buttons release
        while(keyRawDown(BTN_A) || keyRawDown(BTN_B)) delay(10);
        exitLockUntil = millis() + 400;
        return;
    }

    // B in title/menu → return to games list після утримання 600мс
    if (hopModule == HOP_MOD_TITLE && hopTState == HOP_TMENU) {
        if (bBtn) {
            if (bHoldStart == 0) bHoldStart = now;
            if (now - bHoldStart >= 600) {
                bHoldStart = 0;
                hopInitialized = false;
                currentMode = MODE_GAMES;
                while(keyRawDown(BTN_B)) delay(10);
                exitLockUntil = millis() + 300;
                return;
            }
        } else {
            bHoldStart = 0;
        }
    }

    // A+B = exit to games (обробляється в hopUpdateGame для паузи, тут для решти)
    if (hopModule == HOP_MOD_GAME && hopState != HOP_STATE_PAUSE && aBtn && bBtn) {
        hopInitialized = false;
        currentMode = MODE_GAMES;
        while(keyRawDown(BTN_A) || keyRawDown(BTN_B)) delay(10);
        exitLockUntil = millis() + 400;
        return;
    }

    // Module dispatcher (mirrors original hopper.ino loop)
    bool done = false;
    switch (hopModule) {
        case HOP_MOD_LOGO:
            done = hopUpdateLogo();
            hopDrawLogo();
            if (done) { hopModule = HOP_MOD_TITLE; hopInitTitle(); }
            break;
        case HOP_MOD_TITLE:
            done = hopUpdateTitle();
            hopDrawTitle();
            if (done) { hopModule = HOP_MOD_GAME; hopInitGame(); }
            break;
        case HOP_MOD_GAME:
            done = hopUpdateGame();
            hopDrawGame();
            if (done) { hopModule = HOP_MOD_TITLE; hopInitTitle(); }
            break;
    }
    ledFlashUpdate(); // плавне згасання LED
}

} // namespace Hopper

// ── Точки входу для системи ─────────────────────────────────
void gameHopperReset() { Hopper::hopInitialized = false; }
void gameHopperRun() { Hopper::run(); }
