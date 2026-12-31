// GameOS — лагодження відомої помилки в самих іграх Arduboy
// ──────────────────────────────────────────────────────────────────────────────
// Стара бібліотека спрайтів (Arglib, TEAM a.r.g.) має вставку на асемблері, що користується Y (r29:r28), але не каже про це
// компілятору. У Pico Racers і Dungeons 2 той поклав лічильник ширини саме в r29: кожен стовпчик спрайта зсуває адресу на 256
// байтів, і гра псує власну пам'ять. Як тільки біля краю екрана з'являється суперник, вона вішається або починається спочатку.
// Переносимо лічильник у вільний r25: чотири команди, розмір той самий. Файл гри на диску не змінюється.
#pragma once
#include <stdint.h>
#include <string.h>
static int abFix(uint8_t* f, uint32_t size) {                // → скільки місць виправлено
  static const uint8_t HEAD[] = {0xCF, 0x93, 0xDF, 0x93, 0xC6, 0x2F, 0xD7, 0x2F, 0xC5, 0x90, 0x85, 0x91};      // push r28, push r29, mov r28 r22, mov r29 r23, lpm r12, lpm r24
  int n = 0;
  for (uint32_t i = 0x20; i + 0x60 < size; i += 2) {
    uint8_t* p = f + i; if (p[0] != 0xCF || memcmp(p, HEAD, sizeof HEAD)) continue;
    uint8_t *zero = p - 0x10, *keep = p - 8, *dec = p + 0x36, *load = p + 0x3E;
    if (zero[0] != 0x90 || zero[1] != 0xE0 || keep[0] != 0x7D || keep[1] != 0x2E || dec[0] != 0xDA || dec[1] != 0x95 || load[0] != 0xD7 || load[1] != 0x2D) continue;
    zero[0] = zero[1] = 0;                                   // ldi r25, 0 → nop: у r25 уже лежить ширина
    dec[0] = 0x9A; load[0] = 0x97; n++;                      // dec r29 → dec r25; mov r29, r7 → mov r25, r7
  }
  return n;
}
