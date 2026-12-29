// Voltix — дисплей з частковим оновленням (див. display.h)
#include "../voltix.h"
#include <Wire.h>

void VoltixDisplay::sendBuffer() {
  uiOverlay();   // сповіщення і лічильник кадрів — поверх будь-якого екрана
  uint8_t* buf = getBufferPtr();
  static uint8_t fresh[1024];
  bool composed = false;
  if (transDur) { memcpy(fresh, buf, 1024); composeTransition(buf); composed = true; }
  bool changed = false;
  if (!shadowValid) {
    U8G2::sendBuffer();
    memcpy(shadow, buf, 1024);
    shadowValid = true;
    changed = true;
  } else {
    // 8 сторінок по 16 плиток; шлемо суцільні відрізки змінених плиток
    for (uint8_t page = 0; page < 8; page++) {
      const uint8_t* row = buf + page * 128;
      uint8_t* srow = shadow + page * 128;
      int8_t runStart = -1;
      for (uint8_t t = 0; t <= 16; t++) {
        bool diff = (t < 16) && memcmp(row + t * 8, srow + t * 8, 8) != 0;
        if (diff && runStart < 0) runStart = t;
        if (!diff && runStart >= 0) {
          updateDisplayArea(runStart, page, t - runStart, 1);
          memcpy(srow + runStart * 8, row + runStart * 8, (t - runStart) * 8);
          runStart = -1;
          changed = true;
        }
      }
    }
  }
  if (composed) memcpy(buf, fresh, 1024);  // екран далі малює поверх свого кадру, а не суміші
  if (changed) { seq++; frames++; }
  // лічильник кадрів (рахуємо всі виклики — це і є частота інтерфейсу)
  fpsCount++;
  uint32_t now = millis();
  if (now - fpsT >= 1000) { fpsValue = fpsCount > 255 ? 255 : fpsCount; fpsCount = 0; fpsT = now; }
}

// Кадр одразу з емулятора: u8g2 ділить передачу на пакети по 32 байти (+ окремі команди на кожну плитку),
// через що повний кадр займав ~70 мс. Тут — по сторінці: 3 байти команд і 2 пакети по 64 байти даних.
void VoltixDisplay::sendFrameFast(const uint8_t* frame) {
  uint8_t addr = getU8x8()->i2c_address >> 1;
  if (!addr) addr = 0x3C;
  for (uint8_t page = 0; page < 8; page++) {
    const uint8_t* row = frame + page * 128;
    uint8_t* srow = shadow + page * 128;
    if (shadowValid && !memcmp(row, srow, 128)) continue;
    Wire.beginTransmission(addr);
    Wire.write((uint8_t)0x00); Wire.write((uint8_t)(0xB0 | page)); Wire.write((uint8_t)0x02); Wire.write((uint8_t)0x10);   // SH1106: зсув колонок на 2
    Wire.endTransmission(true);
    for (uint8_t h = 0; h < 2; h++) {
      Wire.beginTransmission(addr);
      Wire.write((uint8_t)0x40); Wire.write(row + h * 64, 64);
      Wire.endTransmission(true);
    }
    memcpy(srow, row, 128);
  }
  shadowValid = true;
  seq++; frames++;
}

void VoltixDisplay::sendBufferFull() {
  U8G2::sendBuffer();
  memcpy(shadow, getBufferPtr(), 1024);
  shadowValid = true;
  seq++;
}

uint32_t displayBusHz(uint8_t level) {
  return level == 0 ? 400000UL : level == 1 ? 800000UL : 1000000UL;
}

void displaySetSpeed(uint8_t level) {
  uint32_t hz = displayBusHz(level);
  u8g2.setBusClock(hz);
  Wire.setClock(hz);
  u8g2.invalidate();
}

void VoltixDisplay::startTransition(int8_t dir, uint16_t ms) {
  if (vs.animSpeed == 3 || vs.transStyle == 2 || !shadowValid) return;
  if (vs.transStyle == 1) dir = 0;     // «розчинення» замість ковзання
  memcpy(old, shadow, 1024);          // те, що зараз на екрані
  transDir = dir;
  transDur = vs.animSpeed == 0 ? ms * 3 / 2 : vs.animSpeed == 2 ? ms * 2 / 3 : ms;
  transT = millis();
}

void VoltixDisplay::composeTransition(uint8_t* buf) {
  uint32_t e = millis() - transT;
  if (e >= transDur) { transDur = 0; return; }
  float t = easeOutCubic((float)e / transDur);
  static uint8_t nw[1024];
  memcpy(nw, buf, 1024);
  if (transDir == 1 || transDir == -1) {
    int off = (int)(t * 128);           // наскільки новий кадр заїхав
    for (int page = 0; page < 8; page++) {
      uint8_t* o = old + page * 128; uint8_t* n = nw + page * 128; uint8_t* d = buf + page * 128;
      for (int x = 0; x < 128; x++) {
        if (transDir == 1) {
          // старий їде вліво повільніше (паралакс), новий накриває справа
          int ox = x + off / 3;
          d[x] = (x >= 128 - off) ? n[x - (128 - off)] : (ox < 128 ? o[ox] : 0);
          if (x == 128 - off - 1) d[x] = 0xFF;   // тонка «тінь» по краю картки
        } else {
          int ox = x - off / 3;
          d[x] = (x < off) ? n[x + (128 - off)] : (ox >= 0 ? o[ox] : 0);
          if (x == off) d[x] = 0xFF;
        }
      }
    }
  } else if (transDir == 2 || transDir == -2) {
    int off = (int)(t * 64);            // зсув по вертикалі в пікселях
    // будуємо по стовпцях: 64 біти на стовпець
    for (int x = 0; x < 128; x++) {
      uint64_t co = 0, cn = 0;
      for (int p = 0; p < 8; p++) { co |= (uint64_t)old[p * 128 + x] << (p * 8); cn |= (uint64_t)nw[p * 128 + x] << (p * 8); }
      uint64_t r;
      if (transDir == 2) r = (off >= 64 ? 0 : (co >> off)) | (off == 0 ? 0 : (cn << (64 - off)));   // новий знизу
      else               r = (off >= 64 ? 0 : (co << off)) | (off == 0 ? 0 : (cn >> (64 - off)));  // новий згори
      for (int p = 0; p < 8; p++) buf[p * 128 + x] = (uint8_t)(r >> (p * 8));
    }
  } else {
    // розчинення: впорядкований растр 4×4 — нові пікселі з'являються за порогом
    static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    int th = (int)(t * 16);
    for (int page = 0; page < 8; page++)
      for (int x = 0; x < 128; x++) {
        uint8_t m = 0;
        for (int b = 0; b < 8; b++) if (bayer[((page * 8 + b) & 3) * 4 + (x & 3)] < th) m |= 1 << b;
        int i = page * 128 + x;
        buf[i] = (nw[i] & m) | (old[i] & ~m);
      }
  }
}
