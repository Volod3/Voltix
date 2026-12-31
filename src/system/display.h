// Voltix — дисплей SH1106 128×64 (I2C) з частковим оновленням
// ──────────────────────────────────────────────────────────────────────────────
// sendBuffer() порівнює кадр з попереднім і шле на екран лише змінені плитки 8×8.
// Нерухомий екран не займає шину зовсім, тому навіть на I2C виходить 60+ к/с.
// Частоту шини задає налаштування «Швидкість екрана» (400 кГц / 800 кГц / 1 МГц).
//
// Ultra: кадр на екран відправляє окрема задача. Екран програми лише здає готовий кадр і одразу
// рахує наступний — раніше він чекав по 10–25 мс, поки I2C дошле попередній.
#pragma once
#include <U8g2lib.h>

// Шрифти «_tr» — ті самі літери, лише без західноєвропейських (é, ü, ß…), яких у цих написах немає; удвічі легші.
// Українська — окремими шрифтами «_t_cyrillic».
// У кириличних 4x6 і 5x7 латиниця та сама — тож окрема латинська копія не потрібна.
#define u8g2_font_4x6_tf      u8g2_font_4x6_t_cyrillic
#define u8g2_font_4x6_tr      u8g2_font_4x6_t_cyrillic
#define u8g2_font_5x7_tf      u8g2_font_5x7_t_cyrillic
#define u8g2_font_5x7_tr      u8g2_font_5x7_t_cyrillic
#define u8g2_font_6x10_tf     u8g2_font_6x10_tr
#define u8g2_font_7x13B_tf    u8g2_font_7x13B_tr
#define u8g2_font_8x13B_tf    u8g2_font_8x13B_tr
#define u8g2_font_ncenB10_tf  u8g2_font_ncenB10_tr
#define u8g2_font_ncenB12_tf  u8g2_font_ncenB12_tr
#define u8g2_font_logisoso22_tf u8g2_font_logisoso22_tn
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#define DISPLAY_ASYNC 1
#else
#define DISPLAY_ASYNC 0
#endif

#if !defined(BOARD_ULTRA)                       // світла: кирилиця без літер, яких немає в українській і російській (tools/fonts.py)
extern const uint8_t font_lite_5x7[], font_lite_5x8[], font_lite_6x12[], font_lite_7x13[];
#define u8g2_font_5x7_t_cyrillic  font_lite_5x7
#define u8g2_font_5x8_t_cyrillic  font_lite_5x8
#define u8g2_font_6x12_t_cyrillic font_lite_6x12
#define u8g2_font_7x13_t_cyrillic font_lite_7x13
#endif

class VoltixDisplay : public U8G2_SH1106_128X64_NONAME_F_HW_I2C {
public:
  using U8G2_SH1106_128X64_NONAME_F_HW_I2C::U8G2_SH1106_128X64_NONAME_F_HW_I2C;

  bool begin();             // шина, екран і (Ultra) задача відправки
  void setContrast(uint8_t v);      // шле команду лише коли значення змінилось
  void setPowerSave(uint8_t off);
  uint32_t busErrors() const { return errs; }
  void sendBuffer();        // часткове оновлення (замість U8G2::sendBuffer)
  void sendBufferFull();    // повне оновлення — після сну, інверсії, зміни шини
  void invalidate() { shadowValid = false; }
  // Інверсія входить у сам кадр: апаратна команда діяла раніше, ніж доходили нові пікселі, і на мить блимали «кубики»
  void setInvert(bool on) { if (on != inv) { inv = on; invDirty = true; } }
  bool inverted() const { return inv; }
  // u8g2 рахує координати без знака: лінія, що починалась за лівим або верхнім краєм, тягнулась через увесь екран
  // (і малювала десятки тисяч зайвих точок). Тут від'ємні координати чесні.
  void drawLine(int x0, int y0, int x1, int y1);
  // Швидка відправка готового кадру 1024 Б (Arduboy): сторінки цілком, великими I2C-пакетами, без u8g2.
  // Викликати лише з одного потоку, поки інші не чіпають екран.
  void sendFrameFast(const uint8_t* frame);

#if defined(GAMEOS_EMU)
  // Емулятор: детектор накладань тексту (tools/emulator/textcheck.cpp) бачить кожен напис
  u8g2_uint_t drawStr(int x, int y, const char* s);
  u8g2_uint_t drawUTF8(int x, int y, const char* s);
#endif
  uint8_t fps() const { return fpsValue; }
  uint32_t framesSent() const { return frames; }
  const uint8_t* lastFrame() const { return shadow; } // для трансляції у веб-меню
  uint32_t frameSeq() const { return seq; }           // змінюється, коли кадр інший
  uint32_t copyFrame(uint8_t* to, uint32_t& at) const;  // цілий кадр, навіть якщо екран саме малює наступний; at — коли він з'явився, мс

  // Перехід між екранами: dir +1 — вглиб (новий заїжджає справа), -1 — назад,
  // 2 — знизу вгору, -2 — згори вниз, 0 — розчинення
  void startTransition(int8_t dir, uint16_t ms = 220);
  bool inTransition() const { return transDur != 0; }

private:
  void push(const uint8_t* frame, bool force);
  int16_t contrastNow = -1;
  bool inv = false, invDirty = false;
  uint32_t errs = 0;
  uint8_t shadow[1024];
  bool shadowValid = false;
  uint8_t fpsValue = 0;
  uint16_t fpsCount = 0;
  uint32_t fpsT = 0;
  uint32_t frames = 0;
  uint32_t seq = 0, seqAt = 0; volatile uint32_t writing = 0;      // непарне — shadow саме змінюється
  uint8_t old[1024];
  int8_t transDir = 0;
  uint16_t transDur = 0;
  uint32_t transT = 0;
  void composeTransition(uint8_t* buf);
};

// Частота I2C екрана: 0 = 400 кГц, 1 = 800 кГц, 2 = 1 МГц
void displaySetSpeed(uint8_t level);
uint32_t displayBusHz(uint8_t level);
