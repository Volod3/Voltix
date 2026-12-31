// Voltix Ultra — власна шина I2C: екран (0) і вимірювач акумулятора (1)
// ──────────────────────────────────────────────────────────────────────────────
// Заводський драйвер на кожну невдалу передачу чекає рівно секунду, а після неї лишає в чипі недороблене «скидання шини», яке псує
// й наступну. Один збій контакту перетворювався на ланцюжок із 7–19 таких секунд: екран стояв, приставка не відповідала.
// Тут передача або вдається, або за кілька мілісекунд чесно каже «ні», і шина одразу приводиться до ладу.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { BUS_OK, BUS_NACK, BUS_LATE };      // вдалося; ніхто не відповів; збій або надто довго
enum { BUS_MAX = 200 };                   // байтів за раз
void busBegin(int port, int sda, int scl, uint32_t hz);
void busSpeed(int port, uint32_t hz);
int  busWrite(int port, uint8_t addr, const uint8_t* head, size_t hn, const uint8_t* data, size_t n);      // head і data йдуть поспіль, однією передачею
int  busRead(int port, uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn);                  // спершу w (номер регістра), потім читання; rn до 32
typedef struct { uint32_t sent, nack, late, worstUs; } BusStat;
extern volatile BusStat busStat[2];       // показує команда mem
void busJam(int ms);                      // перевірка: притиснути лінію екрана до нуля, як це робить поганий контакт
#ifdef __cplusplus
}
#endif
