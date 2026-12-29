// Voltix — дисплей SH1106 128×64 (I2C) з частковим оновленням
// ──────────────────────────────────────────────────────────────────────────────
// sendBuffer() порівнює кадр з попереднім і шле на екран лише змінені плитки 8×8.
// Нерухомий екран не займає шину зовсім, тому навіть на I2C виходить 60+ к/с.
// Частоту шини задає налаштування «Швидкість екрана» (400 кГц / 800 кГц / 1 МГц).
#pragma once
#include <U8g2lib.h>

class VoltixDisplay : public U8G2_SH1106_128X64_NONAME_F_HW_I2C {
public:
  using U8G2_SH1106_128X64_NONAME_F_HW_I2C::U8G2_SH1106_128X64_NONAME_F_HW_I2C;

  void sendBuffer();        // часткове оновлення (замість U8G2::sendBuffer)
  void sendBufferFull();    // повне оновлення — після сну, інверсії, зміни шини
  void invalidate() { shadowValid = false; }
  // Швидка відправка готового кадру 1024 Б (Arduboy): сторінки цілком, великими I2C-пакетами, без u8g2.
  // Викликати лише з одного потоку, поки інші не чіпають екран.
  void sendFrameFast(const uint8_t* frame);

  uint8_t fps() const { return fpsValue; }
  uint32_t framesSent() const { return frames; }
  const uint8_t* lastFrame() const { return shadow; } // для трансляції у веб-меню
  uint32_t frameSeq() const { return seq; }           // змінюється, коли кадр інший

  // Перехід між екранами: dir +1 — вглиб (новий заїжджає справа), -1 — назад,
  // 2 — знизу вгору, -2 — згори вниз, 0 — розчинення
  void startTransition(int8_t dir, uint16_t ms = 220);
  bool inTransition() const { return transDur != 0; }

private:
  uint8_t shadow[1024];
  bool shadowValid = false;
  uint8_t fpsValue = 0;
  uint16_t fpsCount = 0;
  uint32_t fpsT = 0;
  uint32_t frames = 0;
  uint32_t seq = 0;
  uint8_t old[1024];
  int8_t transDir = 0;
  uint16_t transDur = 0;
  uint32_t transT = 0;
  void composeTransition(uint8_t* buf);
};

// Частота I2C екрана: 0 = 400 кГц, 1 = 800 кГц, 2 = 1 МГц
void displaySetSpeed(uint8_t level);
uint32_t displayBusHz(uint8_t level);
