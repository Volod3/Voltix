/*
 * tvb_main.h — TV-B-Gone header adapted for ESP32
 * Original: main.h by Gabriel Staples / Mitch Altman / Ken Shirriff
 * Adaptation: remove AVR-specific includes, keep IrCode struct + helpers
 *
 * On ESP32 there is no <avr/pgmspace.h>.
 * We redefine PROGMEM / pgm_read_* as no-ops so WORLD_IR_CODES.h compiles
 * without modification.
 */

#pragma once

#include <stdint.h>

// ── ESP32: PROGMEM → nothing, pgm_read_* → direct memory access ──────────────
#ifndef PROGMEM
  #define PROGMEM
#endif
#ifndef PGM_P
  #define PGM_P const char*
#endif
#ifndef pgm_read_byte
  #define pgm_read_byte(addr)   (*((const uint8_t*)(addr)))
#endif
#ifndef pgm_read_word
  #define pgm_read_word(addr)   (*((const uint16_t*)(addr)))
#endif
#ifndef pgm_read_dword
  #define pgm_read_dword(addr)  (*((const uint32_t*)(addr)))
#endif

// helper to read pointers from PROGMEM; AVR pointers are 16-bit, others 32-bit
#ifndef pgm_read_ptr
  #if defined(__AVR__)
    #define pgm_read_ptr(addr) ((void*)pgm_read_word(addr))
  #else
    #define pgm_read_ptr(addr) ((void*)pgm_read_dword(addr))
  #endif
#endif

// ── Region constants ──────────────────────────────────────────────────────────
#define NA 1   // North America / Asia / rest of world
#define EU 0   // Europe / Middle East / AU / NZ

// ── Helper macro: number of elements in an array ─────────────────────────────
#define NUM_ELEM(x) (sizeof(x) / sizeof(*(x)))

// ── freq_to_timerval ─────────────────────────────────────────────────────────
// On AVR: converts freq (Hz) → OCR2A = F_CPU(16MHz) / prescaler(8) / freq - 1
// On ESP32: tvb_sendCode() reverses this back to Hz, so we just store the value.
// Formula: timer_val = 2000000 / freq_hz - 1
#define freq_to_timerval(freq_hz)  ((uint8_t)(2000000UL / (uint32_t)(freq_hz) - 1))

// ── IrCode structure (must match WORLD_IR_CODES.h exactly) ───────────────────
struct IrCode {
  uint8_t         timer_val;      // AVR OCR2A value (we convert to Hz on ESP32)
  uint8_t         numpairs;       // number of on/off pairs
  uint8_t         bitcompression; // bits per index into times[]
  uint16_t const *times;          // pointer to on/off time table (units: 10 µs)
  uint8_t  const *codes;          // compressed bit-stream
};
#ifndef IR_CODE_STRUCT_DEFINED
#define IR_CODE_STRUCT_DEFINED
#endif
