// GameOS — емулятор Arduboy (ATmega32u4 @ 16 МГц + SSD1306 128×64)
// ──────────────────────────────────────────────────────────────────────────────
// Ігри — файли .hex у папці /arduboy (завантажити через веб-меню → Files).
// Емулюється: усі інструкції AVR, що їх генерує avr-gcc; таймери 0/1/3 з перериваннями
// (millis, звук); SPI-дисплей (кадр копіюється прямо в буфер екрана — розкладка та сама);
// кнопки Arduboy; EEPROM (зберігається поруч із грою, *.eep); АЦП (для випадкових чисел).
// Звук: рахуємо, як часто «смикається» пін динаміка, і граємо цю частоту на буззері/AUX.
// Вихід з гри — утримати A + B півтори секунди.
// Швидкість: на приставці процесор Arduboy емулюється на ядрі 0 з прив'язкою до реального
// часу (рівно 16 МГц), а ядро 1 лише виводить готові кадри на екран — тож відправка кадру
// по I2C більше не гальмує гру, і темп ідентичний справжньому Arduboy.
#include "../voltix.h"
#pragma GCC optimize("O2")             // гарячий цикл інтерпретатора — найшвидший код
static void emuStart(); static void emuStop();

// ═══════════════════════════ Процесор ═══════════════════════════════════════
static uint8_t* flash = nullptr;      // 32 КБ програми
static uint8_t* ram = nullptr;        // 0x000..0xAFF: регістри, I/O, 2.5 КБ SRAM
static uint8_t* eep = nullptr;        // 1 КБ EEPROM
static const int RAMSZ = 0xB00;
static uint16_t pc, sp;
static uint8_t sreg;
static uint32_t cyc;                  // лічильник тактів у поточному відрізку
static bool irqPending = false, eepDirty = false;

// таймери
static uint32_t t0acc, t0per, t1acc, t1per, t3acc, t3per;
static uint16_t presc(uint8_t cs) { static const uint16_t P[8] = {0, 1, 8, 64, 256, 1024, 0, 0}; return P[cs & 7]; }

// дисплей
static uint8_t oCol, oPage, oC0 = 0, oC1 = 127, oP0 = 0, oP1 = 7, oCmdArgs = 0, oCmd = 0;
static uint8_t vram[1024], front[1024];        // кадр, що малюється, і готовий кадр
static volatile uint32_t frameSeq = 0; static uint32_t shownSeq = 0;
static volatile int16_t pendingContrast = -1; static volatile int16_t pendingInvert = -1;   // команди дисплея — виконує ядро 1

// звук
static volatile uint32_t toggles = 0;
static uint8_t lastPortC = 0;

enum { C_ = 0, Z_ = 1, N_ = 2, V_ = 3, S_ = 4, H_ = 5, T_ = 6, I_ = 7 };
#define FLAG(b) ((sreg >> (b)) & 1)
#define SETF(b, v) (sreg = (v) ? (sreg | (1 << (b))) : (sreg & ~(1 << (b))))
#define R ram                      // регістри r0..r31 = ram[0..31]

static inline uint16_t fw(uint16_t a) { a &= 0x3FFF; return flash[a * 2] | (flash[a * 2 + 1] << 8); }   // слово програми

static void timersRecalc() {
  uint16_t p0 = presc(ram[0x45]);
  t0per = p0 ? 256u * p0 : 0;
  uint16_t p1 = presc(ram[0x81]);
  bool ctc1 = (ram[0x81] & 0x18) == 0x08;
  t1per = (p1 && ctc1) ? ((ram[0x88] | (ram[0x89] << 8)) + 1u) * p1 : 0;
  uint16_t p3 = presc(ram[0x91]);
  bool ctc3 = (ram[0x91] & 0x18) == 0x08;
  t3per = (p3 && ctc3) ? ((ram[0x98] | (ram[0x99] << 8)) + 1u) * p3 : 0;
}

static inline void tick(uint32_t n) {
  cyc += n;
  if (t0per && (t0acc += n) >= t0per) { t0acc -= t0per; ram[0x35] |= 1; if (ram[0x6E] & 1) irqPending = true; }
  if (t1per && (t1acc += n) >= t1per) { t1acc -= t1per; ram[0x36] |= 2; if (ram[0x6F] & 2) irqPending = true; }
  if (t3per && (t3acc += n) >= t3per) { t3acc -= t3per; ram[0x38] |= 2; if (ram[0x71] & 2) irqPending = true; }
}

static bool kd(uint8_t pin) { return keyRawDown(pin); }

static void oledByte(uint8_t b) {
  bool data = ram[0x2B] & 0x10;          // PD4 = D/C
  if (!data) {
    if (oCmdArgs) {
      oCmdArgs--;
      if (oCmd == 0x21) { if (oCmdArgs == 1) oC0 = b & 127; else { oC1 = b & 127; oCol = oC0; } }
      else if (oCmd == 0x22) { if (oCmdArgs == 1) oP0 = b & 7; else { oP1 = b & 7; oPage = oP0; } }
      else if (oCmd == 0x81) pendingContrast = b;
      return;
    }
    oCmd = b;
    switch (b) {
      case 0x21: case 0x22: oCmdArgs = 2; break;
      case 0x81: case 0xD5: case 0xA8: case 0xD3: case 0x8D: case 0xD9: case 0xDB: case 0x20: case 0xDA: oCmdArgs = 1; break;
      case 0xA6: case 0xA7: pendingInvert = b; break;
      default: break;
    }
    return;
  }
  vram[oPage * 128 + oCol] = b;
  if (++oCol > oC1) { oCol = oC0; if (++oPage > oP1) { oPage = oP0; memcpy(front, vram, 1024); frameSeq++; } }
}

static uint8_t ioRead(uint16_t a) {
  switch (a) {
    case 0x23: return kd(BTN_B) ? 0xEF : 0xFF;                                    // PINB: B = PB4
    case 0x2C: return kd(BTN_A) ? 0xBF : 0xFF;                                    // PINE: A = PE6
    case 0x2F: return 0xFF & ~((kd(BTN_UP) << 7) | (kd(BTN_RIGHT) << 6) | (kd(BTN_LEFT) << 5) | (kd(BTN_DOWN) << 4));
    case 0x46: { uint16_t p = presc(ram[0x45]); return p ? (uint8_t)(t0acc / p) : ram[0x46]; }
    case 0x84: { uint16_t p = presc(ram[0x81]); return p ? (uint8_t)(t1acc / p) : 0; }
    case 0x85: { uint16_t p = presc(ram[0x81]); return p ? (uint8_t)((t1acc / p) >> 8) : 0; }
    case 0x4D: return 0x80;                                                       // SPSR: SPIF — передача завжди готова
    case 0x49: return ram[0x49] | 1;                                              // PLLCSR: PLL «захопився»
    case 0x5D: return sp & 0xFF;
    case 0x5E: return sp >> 8;
    case 0x5F: return sreg;
    case 0x78: return esp_random() & 0xFF;                                        // ADCL — шум для випадкових чисел
    case 0x79: return esp_random() & 3;
    case 0x7A: return ram[0x7A] & ~0x40;                                          // ADSC: перетворення одразу готове
    case 0xD8: return 0x20;                                                       // USBSTA: «не підключено»
  }
  return ram[a];
}

static void speakerCheck(uint8_t nv) {
  uint8_t ch = (nv ^ lastPortC) & 0xC0;
  if (ch) { toggles += (ch & 0x40 ? 1 : 0) + (ch & 0x80 ? 1 : 0); }
  lastPortC = nv;
}

static void ioWrite(uint16_t a, uint8_t v) {
  switch (a) {
    case 0x26: { uint8_t nv = ram[0x28] ^ v; ram[0x28] = nv; speakerCheck(nv); return; }   // запис у PINC перемикає PORTC
    case 0x28: speakerCheck(v); break;
    case 0x35: case 0x36: case 0x38: ram[a] &= ~v; return;                        // TIFRn: 1 скидає прапорець
    case 0x3F:                                                                    // EECR
      if (v & 1) { uint16_t ad = (ram[0x41] | (ram[0x42] << 8)) & 1023; ram[0x40] = eep[ad]; }
      if ((v & 2) && (ram[0x3F] & 4)) { uint16_t ad = (ram[0x41] | (ram[0x42] << 8)) & 1023; if (eep[ad] != ram[0x40]) { eep[ad] = ram[0x40]; eepDirty = true; } }
      ram[a] = v & ~3; return;
    case 0x4E: ram[a] = v; oledByte(v); return;                                   // SPDR → дисплей
    case 0x5D: sp = (sp & 0xFF00) | v; return;
    case 0x5E: sp = (sp & 0x00FF) | (v << 8); return;
    case 0x5F: sreg = v; if (v & 0x80) irqPending = true; return;
    case 0x46: { uint16_t p = presc(ram[0x45]); t0acc = p ? v * p : 0; ram[a] = v; return; }
    case 0x84: case 0x94: (a == 0x84 ? t1acc : t3acc) = 0; ram[a] = v; return;
    case 0x45: case 0x81: case 0x88: case 0x89: case 0x91: case 0x98: case 0x99: ram[a] = v; timersRecalc(); return;
    case 0x6E: case 0x6F: case 0x71: ram[a] = v; irqPending = true; return;
  }
  ram[a] = v;
}

static inline uint8_t rd(uint16_t a) {
  if (a < 0x20) return R[a];
  if (a < 0x100) return ioRead(a);
  return a < RAMSZ ? ram[a] : 0;
}
static inline void wr(uint16_t a, uint8_t v) {
  if (a < 0x20) R[a] = v;
  else if (a < 0x100) ioWrite(a, v);
  else if (a < RAMSZ) ram[a] = v;
}
static inline void push(uint8_t v) { if (sp < RAMSZ) ram[sp] = v; sp--; }
static inline uint8_t pop() { sp++; return sp < RAMSZ ? ram[sp] : 0; }
static inline void pushPc(uint16_t p) { push(p & 0xFF); push(p >> 8); }
static inline uint16_t popPc() { uint16_t h = pop(); return (h << 8) | pop(); }

static inline bool twoWord(uint16_t w) { return (w & 0xFE0E) == 0x940C || (w & 0xFE0E) == 0x940E || (w & 0xFE0F) == 0x9000 || (w & 0xFE0F) == 0x9200; }

static inline void flagsZNS(uint8_t r) { SETF(Z_, r == 0); SETF(N_, r >> 7); SETF(S_, FLAG(N_) ^ FLAG(V_)); }
static inline uint8_t doAdd(uint8_t a, uint8_t b, uint8_t c) {
  uint16_t s = a + b + c; uint8_t r = s;
  SETF(C_, s >> 8); SETF(H_, ((a & 15) + (b & 15) + c) >> 4); SETF(V_, (~(a ^ b) & (a ^ r)) >> 7 & 1);
  flagsZNS(r); return r;
}
static inline uint8_t doSub(uint8_t a, uint8_t b, uint8_t c, bool keepZ) {
  uint8_t r = a - b - c;
  SETF(C_, (uint16_t)b + c > a); SETF(H_, (b & 15) + c > (a & 15)); SETF(V_, ((a ^ b) & (a ^ r)) >> 7 & 1);
  bool z = r == 0; SETF(N_, r >> 7); SETF(Z_, keepZ ? (z && FLAG(Z_)) : z); SETF(S_, FLAG(N_) ^ FLAG(V_));
  return r;
}
static inline void logicFlags(uint8_t r) { SETF(V_, 0); flagsZNS(r); }

static void interrupt() {
  irqPending = false;
  if (!(sreg & 0x80)) return;
  int vec = -1;
  if ((ram[0x36] & 2) && (ram[0x6F] & 2)) { ram[0x36] &= ~2; vec = 17; }          // TIMER1_COMPA
  else if ((ram[0x35] & 1) && (ram[0x6E] & 1)) { ram[0x35] &= ~1; vec = 23; }      // TIMER0_OVF
  else if ((ram[0x38] & 2) && (ram[0x71] & 2)) { ram[0x38] &= ~2; vec = 32; }      // TIMER3_COMPA
  if (vec < 0) return;
  pushPc(pc); sreg &= 0x7F; pc = vec * 2; tick(5);
  // ще щось у черзі? перевіримо після наступної інструкції
  if (((ram[0x36] & 2) && (ram[0x6F] & 2)) || ((ram[0x35] & 1) && (ram[0x6E] & 1)) || ((ram[0x38] & 2) && (ram[0x71] & 2))) irqPending = true;
}

// Сон: «перемотати» час до найближчої події таймера
static void sleepSkip() {
  uint32_t n = 20000;
  if (t0per) n = min(n, t0per - t0acc);
  if (t1per) n = min(n, t1per - t1acc);
  if (t3per) n = min(n, t3per - t3acc);
  tick(max(n, (uint32_t)1));
}

static void step() {
  uint16_t w = fw(pc++);
  uint8_t d = (w >> 4) & 31, r = (w & 15) | ((w >> 5) & 16);
  switch (w >> 12) {
    case 0x0:
      if ((w & 0xFF00) == 0x0100) { uint8_t dd = (w >> 4 & 15) * 2, rr = (w & 15) * 2; R[dd] = R[rr]; R[dd + 1] = R[rr + 1]; tick(1); return; }   // MOVW
      if ((w & 0xFF00) == 0x0200) { int16_t m = (int8_t)R[16 + (w >> 4 & 15)] * (int8_t)R[16 + (w & 15)]; R[0] = m; R[1] = m >> 8; SETF(C_, (uint16_t)m >> 15); SETF(Z_, m == 0); tick(2); return; }   // MULS
      if ((w & 0xFF00) == 0x0300) {
        uint8_t a = R[16 + (w >> 4 & 7)], b = R[16 + (w & 7)]; int32_t m;
        switch (w & 0x88) {
          case 0x00: m = (int8_t)a * (uint8_t)b; break;            // MULSU
          case 0x08: m = (uint8_t)a * (uint8_t)b; break;           // FMUL
          case 0x80: m = (int8_t)a * (int8_t)b; break;             // FMULS
          default: m = (int8_t)a * (uint8_t)b; break;              // FMULSU
        }
        uint16_t u = m; SETF(C_, u >> 15);
        if (w & 0x88) u <<= 1;
        R[0] = u; R[1] = u >> 8; SETF(Z_, u == 0); tick(2); return;
      }
      if (w == 0) { tick(1); return; }                                                        // NOP
      switch (w & 0x0C00) {
        case 0x0400: doSub(R[d], R[r], FLAG(C_), true); break;                                // CPC
        case 0x0800: R[d] = doSub(R[d], R[r], FLAG(C_), true); break;                         // SBC
        case 0x0C00: R[d] = doAdd(R[d], R[r], 0); break;                                      // ADD
      }
      tick(1); return;
    case 0x1:
      switch (w & 0x0C00) {
        case 0x0000: if (R[d] == R[r]) { uint16_t n = fw(pc); pc += twoWord(n) ? 2 : 1; tick(2); } else tick(1); return;   // CPSE
        case 0x0400: doSub(R[d], R[r], 0, false); break;                                      // CP
        case 0x0800: R[d] = doSub(R[d], R[r], 0, false); break;                               // SUB
        case 0x0C00: R[d] = doAdd(R[d], R[r], FLAG(C_)); break;                               // ADC
      }
      tick(1); return;
    case 0x2:
      switch (w & 0x0C00) {
        case 0x0000: R[d] &= R[r]; logicFlags(R[d]); break;                                   // AND
        case 0x0400: R[d] ^= R[r]; logicFlags(R[d]); break;                                   // EOR
        case 0x0800: R[d] |= R[r]; logicFlags(R[d]); break;                                   // OR
        case 0x0C00: R[d] = R[r]; break;                                                      // MOV
      }
      tick(1); return;
    case 0x3: { uint8_t K = ((w >> 4) & 0xF0) | (w & 15); doSub(R[16 + (w >> 4 & 15)], K, 0, false); tick(1); return; }      // CPI
    case 0x4: { uint8_t K = ((w >> 4) & 0xF0) | (w & 15), i = 16 + (w >> 4 & 15); R[i] = doSub(R[i], K, FLAG(C_), true); tick(1); return; }  // SBCI
    case 0x5: { uint8_t K = ((w >> 4) & 0xF0) | (w & 15), i = 16 + (w >> 4 & 15); R[i] = doSub(R[i], K, 0, false); tick(1); return; }        // SUBI
    case 0x6: { uint8_t K = ((w >> 4) & 0xF0) | (w & 15), i = 16 + (w >> 4 & 15); R[i] |= K; logicFlags(R[i]); tick(1); return; }           // ORI
    case 0x7: { uint8_t K = ((w >> 4) & 0xF0) | (w & 15), i = 16 + (w >> 4 & 15); R[i] &= K; logicFlags(R[i]); tick(1); return; }           // ANDI
    case 0x8: case 0xA: {                                                                     // LDD / STD (Y+q, Z+q)
      uint8_t q = (w & 7) | ((w >> 7) & 0x18) | ((w >> 8) & 0x20);
      uint16_t base = (w & 8) ? (R[28] | (R[29] << 8)) : (R[30] | (R[31] << 8));
      if (w & 0x0200) wr(base + q, R[d]); else R[d] = rd(base + q);
      tick(2); return;
    }
    case 0x9: break;
    case 0xB: {                                                                               // IN / OUT
      uint8_t A = (w & 15) | ((w >> 5) & 0x30);
      if (w & 0x0800) wr(A + 0x20, R[d]); else R[d] = rd(A + 0x20);
      tick(1); return;
    }
    case 0xC: { int16_t k = w & 0x0FFF; if (k & 0x800) k -= 0x1000; pc += k; tick(2); return; }                 // RJMP
    case 0xD: { int16_t k = w & 0x0FFF; if (k & 0x800) k -= 0x1000; pushPc(pc); pc += k; tick(3); return; }     // RCALL
    case 0xE: R[16 + (w >> 4 & 15)] = ((w >> 4) & 0xF0) | (w & 15); tick(1); return;                          // LDI
    case 0xF: {
      if (!(w & 0x0800)) {                                                                    // BRBS / BRBC
        bool set = (sreg >> (w & 7)) & 1;
        if (set == !(w & 0x0400)) { int8_t k = (w >> 3) & 0x7F; if (k & 0x40) k -= 0x80; pc += k; tick(2); } else tick(1);
        return;
      }
      uint8_t b = w & 7;
      switch (w & 0x0E00) {
        case 0x0800: R[d] = FLAG(T_) ? (R[d] | (1 << b)) : (R[d] & ~(1 << b)); break;          // BLD
        case 0x0A00: SETF(T_, (R[d] >> b) & 1); break;                                        // BST
        case 0x0C00: case 0x0E00: {                                                           // SBRC / SBRS
          bool bit = (R[d] >> b) & 1;
          if (bit == (bool)(w & 0x0200)) { uint16_t n = fw(pc); pc += twoWord(n) ? 2 : 1; tick(2); } else tick(1);
          return;
        }
      }
      tick(1); return;
    }
  }
  // ── 0x9xxx ─────────────────────────────────────────────────────────────────
  if ((w & 0xFC00) == 0x9000) {                                                               // LD / ST / LPM / PUSH / POP / LDS / STS
    bool st = w & 0x0200;
    uint16_t X = R[26] | (R[27] << 8), Y = R[28] | (R[29] << 8), Z = R[30] | (R[31] << 8);
    switch (w & 15) {
      case 0x0: { uint16_t k = fw(pc++); if (st) wr(k, R[d]); else R[d] = rd(k); tick(2); return; }
      case 0x1: if (st) wr(Z, R[d]); else R[d] = rd(Z); Z++; R[30] = Z; R[31] = Z >> 8; tick(2); return;
      case 0x2: Z--; R[30] = Z; R[31] = Z >> 8; if (st) wr(Z, R[d]); else R[d] = rd(Z); tick(2); return;
      case 0x4: case 0x6: if (!st) { R[d] = flash[Z & 0x7FFF]; tick(3); return; } break;
      case 0x5: case 0x7: if (!st) { R[d] = flash[Z & 0x7FFF]; Z++; R[30] = Z; R[31] = Z >> 8; tick(3); return; } break;
      case 0x9: if (st) wr(Y, R[d]); else R[d] = rd(Y); Y++; R[28] = Y; R[29] = Y >> 8; tick(2); return;
      case 0xA: Y--; R[28] = Y; R[29] = Y >> 8; if (st) wr(Y, R[d]); else R[d] = rd(Y); tick(2); return;
      case 0xC: if (st) wr(X, R[d]); else R[d] = rd(X); tick(2); return;
      case 0xD: if (st) wr(X, R[d]); else R[d] = rd(X); X++; R[26] = X; R[27] = X >> 8; tick(2); return;
      case 0xE: X--; R[26] = X; R[27] = X >> 8; if (st) wr(X, R[d]); else R[d] = rd(X); tick(2); return;
      case 0xF: if (st) push(R[d]); else R[d] = pop(); tick(2); return;
    }
    tick(1); return;
  }
  if ((w & 0xFE08) == 0x9400 || (w & 0xFE0F) == 0x940A) {                                    // однооперандні
    uint8_t v = R[d];
    switch (w & 15) {
      case 0x0: v = ~v; SETF(C_, 1); logicFlags(v); break;                                    // COM
      case 0x1: { uint8_t o = v; v = 0 - o; SETF(C_, v != 0); SETF(H_, ((v | o) >> 3) & 1); SETF(V_, v == 0x80); flagsZNS(v); break; }  // NEG
      case 0x2: v = (v << 4) | (v >> 4); break;                                               // SWAP
      case 0x3: v++; SETF(V_, v == 0x80); flagsZNS(v); break;                                 // INC
      case 0x5: SETF(C_, v & 1); v = (v >> 1) | (v & 0x80); SETF(N_, v >> 7); SETF(V_, FLAG(N_) ^ FLAG(C_)); SETF(Z_, v == 0); SETF(S_, FLAG(N_) ^ FLAG(V_)); break;   // ASR
      case 0x6: SETF(C_, v & 1); v >>= 1; SETF(N_, 0); SETF(V_, FLAG(C_)); SETF(Z_, v == 0); SETF(S_, FLAG(V_)); break;                      // LSR
      case 0x7: { uint8_t c = FLAG(C_); SETF(C_, v & 1); v = (v >> 1) | (c << 7); SETF(N_, c); SETF(V_, FLAG(N_) ^ FLAG(C_)); SETF(Z_, v == 0); SETF(S_, FLAG(N_) ^ FLAG(V_)); break; }  // ROR
      case 0xA: v--; SETF(V_, v == 0x7F); flagsZNS(v); break;                                 // DEC
    }
    R[d] = v; tick(1); return;
  }
  if ((w & 0xFE0E) == 0x940C) { uint16_t k = fw(pc); pc = k; tick(3); return; }              // JMP
  if ((w & 0xFE0E) == 0x940E) { uint16_t k = fw(pc); pushPc(pc + 1); pc = k; tick(4); return; }   // CALL
  if ((w & 0xFF8F) == 0x9408) { SETF((w >> 4) & 7, 1); if (((w >> 4) & 7) == I_) irqPending = true; tick(1); return; }   // BSET (SEI, SEC...)
  if ((w & 0xFF8F) == 0x9488) { SETF((w >> 4) & 7, 0); tick(1); return; }                    // BCLR
  switch (w) {
    case 0x9508: pc = popPc(); tick(4); return;                                               // RET
    case 0x9518: pc = popPc(); sreg |= 0x80; irqPending = true; tick(4); return;              // RETI
    case 0x9588: if (sreg & 0x80) sleepSkip(); else tick(1); return;                          // SLEEP
    case 0x9598: case 0x95A8: case 0x95E8: tick(1); return;                                   // BREAK, WDR, SPM
    case 0x95C8: case 0x95D8: { uint16_t Z = R[30] | (R[31] << 8); R[0] = flash[Z & 0x7FFF]; tick(3); return; }   // LPM / ELPM
    case 0x9409: case 0x9419: pc = R[30] | (R[31] << 8); tick(2); return;                    // IJMP
    case 0x9509: case 0x9519: pushPc(pc); pc = R[30] | (R[31] << 8); tick(3); return;        // ICALL
  }
  if ((w & 0xFE00) == 0x9600) {                                                               // ADIW / SBIW
    uint8_t i = 24 + ((w >> 4) & 3) * 2, K = ((w >> 2) & 0x30) | (w & 15);
    uint16_t a = R[i] | (R[i + 1] << 8), res;
    if (!(w & 0x0100)) { res = a + K; SETF(V_, (~a & res) >> 15 & 1); SETF(C_, (~res & a) >> 15 & 1); }
    else { res = a - K; SETF(V_, (a & ~res) >> 15 & 1); SETF(C_, (res & ~a) >> 15 & 1); }
    R[i] = res; R[i + 1] = res >> 8;
    SETF(Z_, res == 0); SETF(N_, res >> 15); SETF(S_, FLAG(N_) ^ FLAG(V_)); tick(2); return;
  }
  if ((w & 0xFC00) == 0x9800) {                                                               // CBI / SBIC / SBI / SBIS
    uint8_t A = ((w >> 3) & 31) + 0x20, b = w & 7;
    switch (w & 0x0300) {
      case 0x0000: wr(A, rd(A) & ~(1 << b)); tick(2); return;
      case 0x0200: wr(A, rd(A) | (1 << b)); tick(2); return;
      default: {
        bool bit = (rd(A) >> b) & 1;
        if (bit == (bool)(w & 0x0200)) { uint16_t n = fw(pc); pc += twoWord(n) ? 2 : 1; tick(2); } else tick(1);
        return;
      }
    }
  }
  if ((w & 0xFC00) == 0x9C00) { uint16_t m = R[d] * R[r]; R[0] = m; R[1] = m >> 8; SETF(C_, m >> 15); SETF(Z_, m == 0); tick(2); return; }   // MUL
  tick(1);                                                                                    // невідома — пропускаємо
}

// ═══════════════════════════ Завантаження .hex ══════════════════════════════
static int hx(char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }
static bool loadHex(const char* path) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  memset(flash, 0xFF, 32768);
  bool any = false;
  char line[80];
  while (f.available()) {
    int n = 0;
    while (f.available()) { int c = f.read(); if (c < 0 || c == '\n') break; if (n < (int)sizeof line - 1 && c != '\r') line[n++] = c; }
    line[n] = 0;
    if (line[0] != ':' || n < 11) continue;
    auto byteAt = [&](int i) { return (uint8_t)(hx(line[1 + i * 2]) * 16 + hx(line[2 + i * 2])); };
    uint8_t len = byteAt(0), type = byteAt(3);
    uint16_t addr = (byteAt(1) << 8) | byteAt(2);
    if (type == 0) { for (int i = 0; i < len; i++) if (addr + i < 32768) flash[addr + i] = byteAt(4 + i); any = true; }
    else if (type == 1) break;
  }
  f.close();
  return any;
}

static void cpuReset() {
  memset(ram, 0, RAMSZ);
  pc = 0; sp = RAMSZ - 1; sreg = 0; cyc = 0;
  t0acc = t1acc = t3acc = 0; t0per = t1per = t3per = 0;
  oCol = oPage = 0; oC0 = 0; oC1 = 127; oP0 = 0; oP1 = 7; oCmdArgs = 0;
  toggles = 0; lastPortC = 0; irqPending = false;
}

// ═══════════════════════════ Застосунок ═════════════════════════════════════
static char files[16][32]; static int nFiles = 0;
static UiList listL;
static bool running = false, paused = false;
static char gamePath[48], eepPath[48];
static uint32_t lastT = 0, abHold = 0, sndT = 0;
static int pauseSel = 0;
static bool renaming = false; static char newName[28];

static void scanFiles() {
  nFiles = 0;
  LittleFS.mkdir("/arduboy");
  File dir = LittleFS.open("/arduboy");
  if (!dir) return;
  for (File f = dir.openNextFile(); f && nFiles < 16; f = dir.openNextFile()) {
    const char* n = f.name(); const char* base = strrchr(n, '/'); base = base ? base + 1 : n;
    size_t l = strlen(base);
    if (l > 4 && !strcasecmp(base + l - 4, ".hex")) strlcpy(files[nFiles++], base, sizeof files[0]);
  }
}

static void saveEep() {
  if (!eepDirty) return;
  File f = LittleFS.open(eepPath, "w"); if (f) { f.write(eep, 1024); f.close(); }
  eepDirty = false;
}

static void freeAll() {
  emuStop();
  saveEep();
  free(flash); free(ram); free(eep); flash = ram = eep = nullptr;
  running = false; audioHold(0);
}

static bool startGame(int i) {
  if (!flash) flash = (uint8_t*)malloc(32768);
  if (!ram) ram = (uint8_t*)malloc(RAMSZ);
  if (!eep) eep = (uint8_t*)malloc(1024);
  if (!flash || !ram || !eep) { freeAll(); uiToast("Not enough memory", ICON_EMU); return false; }
  snprintf(gamePath, sizeof gamePath, "/arduboy/%s", files[i]);
  strlcpy(eepPath, gamePath, sizeof eepPath); strcpy(eepPath + strlen(eepPath) - 4, ".eep");
  if (!loadHex(gamePath)) { freeAll(); uiToast("Bad .hex file", ICON_EMU); return false; }
  memset(eep, 0xFF, 1024);
  File e = LittleFS.open(eepPath, "r"); if (e) { e.read(eep, 1024); e.close(); }
  cpuReset();
  memset(vram, 0, 1024); memset(front, 0, 1024); frameSeq = shownSeq = 0;
  running = true; paused = false; sndT = millis(); eepDirty = false;
  u8g2.clearBuffer(); u8g2.sendBuffer();
  emuStart();
  return true;
}

static void runCycles(uint32_t budget) { cyc = 0; while (cyc < budget) { step(); if (irqPending) interrupt(); } }

// ── Хід часу: «борг» тактів = скільки мав би виконати процесор за минулий реальний час ──
static volatile bool emuActive = false;
#if !defined(GAMEOS_EMU)
static TaskHandle_t emuTask = nullptr;
static volatile bool taskIdle = true;
static void emuLoop(void*) {
  uint32_t lastUs = micros(), yieldT = millis(); int32_t debt = 0;
  for (;;) {
    if (!emuActive) { taskIdle = true; vTaskDelay(2); lastUs = micros(); debt = 0; continue; }
    taskIdle = false;
    uint32_t now = micros(); debt += (int32_t)((now - lastUs) * 16); lastUs = now;
    if (debt > 480000) debt = 480000;            // відстали більш ніж на 30 мс — не «доганяємо» ривком
    if (debt <= 0) { vTaskDelay(1); continue; }
    runCycles(min<int32_t>(debt, 32000)); debt -= (int32_t)cyc;
    if (millis() - yieldT >= 8) { yieldT = millis(); vTaskDelay(1); }   // дати подихати Wi-Fi і сторожу
  }
}
static void emuStart() {
  if (!emuTask) xTaskCreatePinnedToCore(emuLoop, "arduboy", 4096, nullptr, 1, &emuTask, 0);
  emuActive = true;
}
static void emuStop() { emuActive = false; uint32_t t = millis(); while (!taskIdle && millis() - t < 200) delay(1); }
#else
static uint32_t emuLastUs = 0; static int32_t emuDebt = 0;
static void emuStart() { emuActive = true; emuLastUs = micros(); emuDebt = 0; }
static void emuStop() { emuActive = false; }
#endif

static void runFrame() {
#if defined(GAMEOS_EMU)
  // емулятор ПК: усе в одному потоці
  uint32_t nowUs = micros(); emuDebt += (int32_t)((nowUs - emuLastUs) * 16); emuLastUs = nowUs;
  if (emuDebt > 800000) emuDebt = 800000;
  while (emuDebt > 0) { runCycles(min<int32_t>(emuDebt, 32000)); emuDebt -= (int32_t)cyc; }
#endif
  if (pendingContrast >= 0) { u8g2.setContrast(pendingContrast); pendingContrast = -1; }
  if (pendingInvert >= 0) { u8g2.sendF("c", (uint8_t)pendingInvert); pendingInvert = -1; }
  if (frameSeq != shownSeq) { shownSeq = frameSeq; memcpy(u8g2.getBufferPtr(), front, 1024); u8g2.sendBuffer(); }
  uint32_t now = millis();
  // звук: частота = перемикання піна / 2 за проміжок
  if (now - sndT >= 40) {
    uint32_t f = toggles * 1000 / (now - sndT) / 2;
    audioHold(f > 30 && f < 8000 ? f : 0);
    toggles = 0; sndT = now;
  }
  static uint32_t eepT = 0;
  if (eepDirty && now - eepT > 3000) { eepT = now; saveEep(); }
}

void appArduboyRun() {
  if (navJustEntered()) { scanFiles(); listL = UiList(); renaming = false; }
  if (running) {
    // утримати A + B півтори секунди — меню паузи
    if (!paused) {
      if (keyRawDown(BTN_A) && keyRawDown(BTN_B)) { if (!abHold) abHold = millis(); else if (millis() - abHold > 1500) { emuStop(); paused = true; pauseSel = 0; audioHold(0); keyConsumeAll(); abHold = 0; } }
      else abHold = 0;
      if (!paused) { runFrame(); return; }
    }
    if (keyPressed(BTN_UP) || keyPressed(BTN_DOWN)) { pauseSel = (pauseSel + (keyPressed(BTN_DOWN) ? 1 : 2)) % 3; audioEvent(SND_NAV); }
    if (keyPressed(BTN_B)) { paused = false; emuStart(); keyConsumeAll(); return; }
    if (keyPressed(BTN_A)) {
      audioEvent(SND_SELECT); keyConsumeAll();
      if (pauseSel == 0) { paused = false; emuStart(); }
      else if (pauseSel == 1) { saveEep(); cpuReset(); paused = false; emuStart(); }
      else { freeAll(); u8g2.startTransition(-1); }
      return;
    }
    // вікно паузи поверх замороженого кадру гри
    u8g2.setDrawColor(0); u8g2.drawRBox(24, 10, 80, 46, 5); u8g2.setDrawColor(1); u8g2.drawRFrame(24, 10, 80, 46, 5);
    u8g2.setFont(UI_FONT); uiCenterStr(21, "Paused");
    static const char* const P[3] = {"Resume", "Restart", "Exit"};
    for (int i = 0; i < 3; i++) {
      if (i == pauseSel) { u8g2.drawRBox(30, 24 + i * 10, 68, 10, 2); u8g2.setDrawColor(0); }
      uiCenterStr(32 + i * 10, P[i]); u8g2.setDrawColor(1);
    }
    u8g2.sendBuffer();
    return;
  }
  if (renaming) {
    KbResult r = kbRun();
    if (r == KB_DONE && newName[0]) {
      // перейменувати .hex і збереження .eep разом
      char from[48], to[64]; snprintf(from, sizeof from, "/arduboy/%s", files[listL.idx]);
      for (char* c = newName; *c; c++) if (*c == '/' || *c == '\\') *c = '_';
      snprintf(to, sizeof to, "/arduboy/%s.hex", newName);
      if (LittleFS.rename(from, to)) {
        strcpy(from + strlen(from) - 4, ".eep"); strcpy(to + strlen(to) - 4, ".eep");
        if (LittleFS.exists(from)) LittleFS.rename(from, to);
        uiToast("Renamed");
      } else uiToast("Rename failed");
      scanFiles();
    }
    if (r != KB_RUNNING) renaming = false;
    return;
  }
  listL.count = nFiles; listL.top = 12; listL.rowH = 17; listL.visible = 3; listL.wrap = true;
  uiListInput(listL);
  bool fired = false; float h = nFiles ? uiHold(BTN_A, 700, fired) : 0;
  if (h > 0.25f) uiHoldShow(h, "Hold A: Rename");
  if (fired) { strlcpy(newName, files[listL.idx], sizeof newName); newName[strlen(newName) - 4] = 0; kbOpen("Game name", newName, sizeof newName, false); renaming = true; return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  if ((keyTapped(BTN_A, 650) || keyPressed(BTN_RIGHT)) && nFiles) { audioEvent(SND_SELECT); keyConsumeAll(); startGame(listL.idx); return; }
  u8g2.clearBuffer();
  uiHeader("Arduboy");
  if (!nFiles) {
    u8g2.drawXBM(56, 15, 16, 16, ICON_ARDUBOY);
    u8g2.setFont(UI_FONT); uiCenterStr(42, "No games yet");
    u8g2.setFont(u8g2_font_4x6_tf);
    uiCenterStr(51, "upload .hex files to /arduboy");
    uiCenterStr(59, "(web menu -> Files)");
  } else {
    uiListDraw(listL, [](int i, int y, bool, void*) {
      u8g2.drawXBM(4, y, 16, 16, ICON_ARDUBOY);           // один значок для всіх ігор Arduboy
      u8g2.setFont(UI_FONT);
      char n[32]; strlcpy(n, files[i], sizeof n); n[strlen(n) - 4] = 0;
      uiTextFit(26, y + 11, n, 92);
    });
    u8g2.setFont(u8g2_font_4x6_tf);
  }
  u8g2.sendBuffer();
}
bool arduboyRunning() { return running && !paused; }
