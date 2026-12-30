// Voltix — гра FLAPPY
// Винесено з основного файлу; спільні функції системи — у voltix.h
#include "../voltix.h"

// ============================================================
// FLAPPY BALL — port of FloatyBall/FlappyBall (Chris Martinez / Scott Allen)
// Adapted for ESP32 + U8g2 SH1106 128x64. No external files.
// Sound uses global buzVol. Controls: A/B/UP/DOWN = jump, B long = exit.
// ============================================================
namespace Flappy {

// ── Constants ────────────────────────────────────────────────────────────────
#define FB_FPS            30
#define FB_FRAC           6
#define FB_ACCEL          16
#define FB_JUMP_V         (-144)
#define FB_NEG_OFF        64
#define FB_PIPE_MAX       4
#define FB_PIPE_MOVE      2
#define FB_GAP_MAX        30
#define FB_GAP_MIN        18
#define FB_GAP_REDUCE     5
#define FB_PIPE_W         12
#define FB_CAP_W          2
#define FB_CAP_H          3
#define FB_PIPE_MINH      6
#define FB_GEN_FRAMES     32
#define FB_BALL_R         4
#define FB_BALL_X         32
#define FB_BALL_Y_START   31   // HEIGHT/2 - 1


// ── State ─────────────────────────────────────────────────────────────────────
static uint8_t  fbState        = 0;  // 0=wait, 1=play, 2=gameover
static uint16_t fbScore        = 0;
static uint16_t fbHighScore    = 0;
static const int16_t FB_NO_PIPE = -100;   // труби немає; від'ємний x — труба плавно виїжджає за край
static int16_t  fbPipeX[FB_PIPE_MAX];
static int8_t   fbPipeGapY[FB_PIPE_MAX];
static uint8_t  fbPipeGap      = FB_GAP_MAX;
static uint8_t  fbReduceCnt    = FB_GAP_REDUCE;
static int8_t   fbBallY        = FB_BALL_Y_START;
static int8_t   fbBallYprev    = FB_BALL_Y_START;
static int8_t   fbBallYi       = FB_BALL_Y_START;
static int       fbBallV        = 0;
static uint8_t  fbBallFrame    = 0;
static int8_t   fbFlapper      = FB_BALL_R;
static int8_t   fbScoreX       = 0;
static int8_t   fbScoreY       = 0;
static uint8_t  fbScoreRiser   = 0;
static bool     fbInited       = false;
static uint32_t fbLastFrame    = 0;
static uint32_t fbGameOverT    = 0;  // час входу в game over
static bool     fbGoAnimDone   = false;

// ── Фон меню: труби їдуть, пташка сама пролітає між ними ─────────────────────
static float    fbMenuPipeX[3];
static int8_t   fbMenuGapY[3];
static float    fbMenuY = 31, fbMenuV = 0;
static const int FB_MENU_GAP = 28, FB_MENU_STEP = 56, FB_MENU_BALL_X = 13;
static int8_t   fbMenuFlap     = 4;
static uint8_t  fbMenuBlink    = 0;

// ── EEPROM збереження рекорду (той самий формат що у Space/Arkanoid) ──────────
#define FB_EEPROM_MAGIC 0xF2  // bumped to force re-init if corrupted
static void fbSaveHighScore() {
  EEPROM.write(FLAPPY_EEPROM_ADDR,     FB_EEPROM_MAGIC);
  EEPROM.write(FLAPPY_EEPROM_ADDR + 1, fbHighScore & 0xFF);
  EEPROM.write(FLAPPY_EEPROM_ADDR + 2, (fbHighScore >> 8) & 0xFF);
  EEPROM.commit();
}
static void fbLoadHighScore() {
  if (EEPROM.read(FLAPPY_EEPROM_ADDR) != FB_EEPROM_MAGIC) {
    fbHighScore = 0;
    // Ініціалізуємо EEPROM з нульовим рекордом
    EEPROM.write(FLAPPY_EEPROM_ADDR,     FB_EEPROM_MAGIC);
    EEPROM.write(FLAPPY_EEPROM_ADDR + 1, 0);
    EEPROM.write(FLAPPY_EEPROM_ADDR + 2, 0);
    EEPROM.commit();
    return;
  }
  fbHighScore = (uint16_t)EEPROM.read(FLAPPY_EEPROM_ADDR + 1)
              | ((uint16_t)EEPROM.read(FLAPPY_EEPROM_ADDR + 2) << 8);
}

// ── Sound helpers (фонова аудіосистема — гра не зупиняється) ─────────────────
static void fbBeep(uint16_t freq, uint16_t ms) { audioTone(freq, ms); }
static void fbBeepAsync(uint16_t freq) { audioHold(freq); }
static void fbBeepOff() { audioHold(0); }

// ── Physics ───────────────────────────────────────────────────────────────────
static void fbBeginJump() {
  fbBeepAsync(65);  // low thump
  fbBallV     = FB_JUMP_V;
  fbBallFrame = 0;
  fbBallYi    = fbBallY;
}
static void fbStartFalling() {
  fbBallFrame = 0;
  fbBallYi    = fbBallY;
  fbBallV     = 0;
}
static void fbMoveFloaty() {
  fbBallYprev = fbBallY;
  fbBallFrame++;
  fbBallV += (FB_ACCEL / 2);
  fbBallY = (int8_t)(((((int32_t)fbBallV * fbBallFrame)
            + ((int32_t)FB_NEG_OFF << FB_FRAC)
            + (1 << (FB_FRAC - 1)))
             >> FB_FRAC)
              - FB_NEG_OFF)
               + fbBallYi;
}

// ── Pipes ─────────────────────────────────────────────────────────────────────
static void fbGenPipe() {
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) {
    if (fbPipeX[x] <= FB_NO_PIPE) {
      fbPipeX[x]    = 127;
      fbPipeGapY[x] = (int8_t)random(FB_PIPE_MINH, 64 - FB_PIPE_MINH - fbPipeGap);
      return;
    }
  }
}
static bool fbCheckPipe(uint8_t x) {
  int8_t AxA = FB_BALL_X - (FB_BALL_R-1);
  int8_t AxB = FB_BALL_X + (FB_BALL_R-1);
  int8_t AyA = fbBallY   - (FB_BALL_R-1);
  int8_t AyB = fbBallY   + (FB_BALL_R-1);
  int16_t px = fbPipeX[x];
  int8_t py = fbPipeGapY[x];  // top pipe
  if (AxA < px+FB_PIPE_W && AxB > px && AyA < py && AyB > 0) return true;
  // top cap
  if (AxA < px+FB_PIPE_W+FB_CAP_W*2 && AxB > px-FB_CAP_W && AyA < py && AyB > py-FB_CAP_H) return true;
  // bottom pipe
  if (AxA < px+FB_PIPE_W && AxB > px && AyA < 63 && AyB > py+fbPipeGap) return true;
  // bottom cap
  if (AxA < px+FB_PIPE_W+FB_CAP_W*2 && AxB > px-FB_CAP_W && AyA < py+fbPipeGap+FB_CAP_H && AyB > py+fbPipeGap) return true;
  return false;
}

// ── Draw ──────────────────────────────────────────────────────────────────────
static void fbDrawFloor() {
  u8g2.drawHLine(0, 63, 128);
}
static void fbDrawBird(int x, int y, int flap) {
  u8g2.setDrawColor(0);
  u8g2.drawDisc(x, y, FB_BALL_R);
  u8g2.setDrawColor(1);
  u8g2.drawCircle(x, y, FB_BALL_R);
  u8g2.drawLine(x, y, x-(FB_BALL_R+1), y-flap);
  u8g2.drawPixel(x-(FB_BALL_R+1), y-flap+1);
  u8g2.drawPixel(x+1, y-2);
}
static void fbDrawBall() {
  fbFlapper--;
  if (fbFlapper < 0) fbFlapper = FB_BALL_R;
  fbDrawBird(FB_BALL_X, fbBallY, fbFlapper);
}
static void fbDrawPipe(int16_t px, int8_t py, int gap) {
  u8g2.drawFrame(px, 0, FB_PIPE_W, py);
  u8g2.drawFrame(px, py+gap, FB_PIPE_W, 64-py-gap);
  u8g2.drawFrame(px-FB_CAP_W, py-FB_CAP_H, FB_PIPE_W+FB_CAP_W*2, FB_CAP_H);
  u8g2.drawFrame(px-FB_CAP_W, py+gap, FB_PIPE_W+FB_CAP_W*2, FB_CAP_H);
  u8g2.drawLine(px+2, 0, px+2, py-5);
  u8g2.drawLine(px+2, py+gap+5, px+2, 61);
}
static void fbDrawPipes() {
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) if (fbPipeX[x] > FB_NO_PIPE) fbDrawPipe(fbPipeX[x], fbPipeGapY[x], fbPipeGap);
}
static void fbDrawScore() {
  if (fbScoreRiser > 0) {
    u8g2.setFont(u8g2_font_5x7_tf);
    char buf[8]; itoa(fbScore, buf, 10);
    u8g2.drawStr(fbScoreX, fbScoreY - (8 - fbScoreRiser), buf);
    fbScoreRiser--;
  }
  // current score top-right
  u8g2.setFont(u8g2_font_5x7_tf);
  char buf[8]; itoa(fbScore, buf, 10);
  u8g2.drawStr(128 - u8g2.getStrWidth(buf) - 2, 8, buf);
}

static bool fbJumpPressed() {
  return (keyDown(BTN_A) || keyDown(BTN_B) ||
          keyDown(BTN_UP) || keyDown(BTN_DOWN));
}

// ── Init / reset ──────────────────────────────────────────────────────────────
static void fbReset() {
  fbState      = 0;
  fbScore      = 0;
  fbScoreRiser = 0;
  fbBallY      = FB_BALL_Y_START;
  fbBallYprev  = FB_BALL_Y_START;
  fbBallYi     = FB_BALL_Y_START;
  fbBallV      = 0;
  fbBallFrame  = 0;
  fbFlapper    = FB_BALL_R;
  fbPipeGap    = FB_GAP_MAX;
  fbReduceCnt  = FB_GAP_REDUCE;
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) fbPipeX[x] = FB_NO_PIPE;
}

// ── Main run ──────────────────────────────────────────────────────────────────
void run() {
  static uint32_t bHoldStart = 0;
  uint32_t now = millis();

  // Ініціалізація при першому вході або після gNeedReset
  if (!fbInited) {
    fbLoadHighScore();  // завантажуємо рекорд з EEPROM
    uint16_t savedHigh = fbHighScore;
    fbReset();
    fbHighScore = savedHigh;
    fbInited     = true;
    fbLastFrame  = millis();
    // скидаємо демо-анімацію меню
    for (int i = 0; i < 3; i++) { fbMenuPipeX[i] = 60 + i * FB_MENU_STEP; fbMenuGapY[i] = random(8, 28); }
    fbMenuY = 31; fbMenuV = 0; fbMenuFlap = 4; fbMenuBlink = 0;
  }

  // B long press → вихід у меню ігор
  bool bDown = (keyDown(BTN_B));
  if (bDown) {
    if (bHoldStart == 0) bHoldStart = now;
    if (now - bHoldStart >= 600) {
      bHoldStart = 0;
      // Зберігаємо рекорд при виході якщо він кращий
      if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
      else { fbSaveHighScore(); } // завжди записуємо щоб не пропало
      fbInited = false;
      currentMode = MODE_GAMES;
      keyConsumeAll();
      exitLockUntil = now + 300;
      return;
    }
  } else {
    bHoldStart = 0;
  }

  // Логіка — 30 кроків/с (як в оригіналі), екран — 60: у проміжному кадрі все домальовується на півкроку вперед
  static bool half = false; half = !half && fbState != 0;      // меню саме малює всі 60 кадрів
  if (half) {
    int16_t px[FB_PIPE_MAX]; memcpy(px, fbPipeX, sizeof px); int8_t by = fbBallY; bool move = fbState == 1;
    if (move) for (int16_t& x : fbPipeX) if (x > FB_NO_PIPE) x -= FB_PIPE_MOVE / 2;
    if (move || !fbGoAnimDone) fbBallY = constrain(by + (by - fbBallYprev) / 2, FB_BALL_R, 63 - FB_BALL_R);
    if (move || !fbGoAnimDone) { u8g2.clearBuffer(); int8_t fl = fbFlapper; uint8_t ri = fbScoreRiser; fbDrawPipes(); fbDrawFloor(); fbDrawBall(); if (move) fbDrawScore(); fbFlapper = fl; fbScoreRiser = ri; u8g2.sendBuffer(); }
    memcpy(fbPipeX, px, sizeof px); fbBallY = by;
    return;
  }
  fbLastFrame = now;

  u8g2.clearBuffer();

  // ── State 0: меню з анімованим фоном ───────────────────────────────────────
  if (fbState == 0) {
    int next = -1;
    for (int i = 0; i < 3; i++) {
      fbMenuPipeX[i] -= 0.7f;
      if (fbMenuPipeX[i] < -FB_PIPE_W - FB_CAP_W) { fbMenuPipeX[i] += 3 * FB_MENU_STEP; fbMenuGapY[i] = random(8, 28); }
      if (fbMenuPipeX[i] + FB_PIPE_W + FB_CAP_W > FB_MENU_BALL_X - FB_BALL_R && (next < 0 || fbMenuPipeX[i] < fbMenuPipeX[next])) next = i;
    }
    // автопілот: падає і підстрибує, щойно опустилась нижче середини найближчого проходу
    fbMenuV += 0.055f; fbMenuY += fbMenuV;
    if (fbMenuV > 0 && fbMenuY > fbMenuGapY[next] + FB_MENU_GAP / 2 + 4) fbMenuV = -0.85f;
    fbMenuY = constrain(fbMenuY, (float)FB_BALL_R, 62.0f - FB_BALL_R);
    if (fbMenuBlink & 1) { if (--fbMenuFlap < 0) fbMenuFlap = FB_BALL_R; }
    fbMenuBlink = (fbMenuBlink + 1) % 80;

    // ── Малюємо ─────────────────────────────────────────────────────────────
    for (int i = 0; i < 3; i++) fbDrawPipe((int16_t)floorf(fbMenuPipeX[i]), fbMenuGapY[i], FB_MENU_GAP);
    fbDrawFloor();
    fbDrawBird(FB_MENU_BALL_X, (int)fbMenuY, fbMenuFlap);

    // ── Табличка ─────────────────────────────────────────────────────────────
    const int ph = fbHighScore ? 40 : 32, py = 32 - ph / 2;
    u8g2.setDrawColor(0);
    u8g2.drawBox(32, py - 2, 72, ph + 4);
    u8g2.setDrawColor(1);
    u8g2.drawRFrame(34, py, 68, ph, 3);

    u8g2.setFont(u8g2_font_7x13B_tr);
    const char* title = "FLAPPY";
    u8g2.drawStr(68 - u8g2.getStrWidth(title) / 2, py + 14, title);

    if (fbHighScore > 0) {
      u8g2.setFont(u8g2_font_5x7_tf);
      char buf[14]; sprintf(buf, "BEST %u", fbHighScore);
      u8g2.drawStr(68 - u8g2.getStrWidth(buf) / 2, py + 24, buf);
    }

    if (fbMenuBlink < 52) {
      u8g2.setFont(u8g2_font_5x7_tf);
      const char* tap = "A: START";
      u8g2.drawStr(68 - u8g2.getStrWidth(tap) / 2, py + ph - 5, tap);
    }

    {
      static unsigned long _fbMenuEnter = 0;
      if (_fbMenuEnter == 0) _fbMenuEnter = millis();
      // Затримка 400мс після входу щоб не стартувало одразу
      if (millis() - _fbMenuEnter > 400 && fbJumpPressed()) {
        _fbMenuEnter = 0;
        fbState = 1;
        fbBeginJump();
      }
      // B — вихід до списку ігор без long press
      if (keyDown(BTN_B) && millis() - _fbMenuEnter > 300) {
        _fbMenuEnter = 0;
        if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
        fbInited = false;
        currentMode = MODE_GAMES;
        gamesMenuIndex = 5; gamesMenuPos = 5;
        keyConsumeAll();
        exitLockUntil = millis() + 300;
      }
    }
  }

  // ── State 1: гра ────────────────────────────────────────────────────────────
  if (fbState == 1) {
    if (fbBallYprev <= fbBallY && fbJumpPressed()) {
      fbBeginJump();
    }

    fbMoveFloaty();
    fbBeepOff();

    if (fbBallY < FB_BALL_R) { fbBallY = FB_BALL_R; fbStartFalling(); }

    static uint8_t fbGenCount = 0;
    fbGenCount++;
    if (fbGenCount >= FB_GEN_FRAMES) { fbGenCount = 0; fbGenPipe(); }

    bool hit = false;
    for (uint8_t x = 0; x < FB_PIPE_MAX; x++) {
      if (fbPipeX[x] <= FB_NO_PIPE) continue;
      fbPipeX[x] -= FB_PIPE_MOVE;
      if (fbPipeX[x] + FB_PIPE_W + FB_CAP_W * 2 < 0) { fbPipeX[x] = FB_NO_PIPE; continue; }

      // Рахунок — куля пройшла трубу
      // Труба пройшла коли правий край труби зрівнявся з лівим краєм кулі
      if ((fbPipeX[x] + FB_PIPE_W) >= (FB_BALL_X - FB_BALL_R) &&
          (fbPipeX[x] + FB_PIPE_W) < (FB_BALL_X - FB_BALL_R + FB_PIPE_MOVE)) {
        fbScore++;
        if (fbScore > fbHighScore) fbHighScore = fbScore;        // у флеш — коли гру закінчено: запис посеред польоту смикав картинку
        fbReduceCnt--;
        fbScoreRiser = 8;
        fbScoreX = FB_BALL_X;
        fbScoreY = max((int8_t)12, (int8_t)(fbBallY - FB_BALL_R - 8));
        if (buzVol > 0) { fbBeepAsync(1319); } // E6 — приємний звук очка
      }

      if (!hit && fbCheckPipe(x)) hit = true;
    }

    bool hitFloor = (fbBallY + FB_BALL_R >= 63);

    if (hit || hitFloor) {
      if (hitFloor) fbBallY = 63 - FB_BALL_R;
      fbState     = 2; fbSaveHighScore();
      fbGameOverT = now;
      fbGoAnimDone = hitFloor;
      fbStartFalling();
      fbBeepOff();
      if (buzVol > 0) { fbBeep(262,60); fbBeep(196,80); fbBeep(147,120); }
    }

    if ((fbPipeGap > FB_GAP_MIN) && (fbReduceCnt <= 0)) {
      fbPipeGap--;
      fbReduceCnt = FB_GAP_REDUCE;
    }

    fbDrawPipes();
    fbDrawFloor();
    fbDrawBall();
    fbDrawScore();
  }

  // ── State 2: game over ───────────────────────────────────────────────────────
  if (fbState == 2) {
    uint32_t elapsed = now - fbGameOverT;

    // Анімація падіння кулі на підлогу
    if (!fbGoAnimDone) {
      fbMoveFloaty();
      if (fbBallY + FB_BALL_R >= 63) {
        fbBallY      = 63 - FB_BALL_R;
        fbGoAnimDone = true;
      }
      fbDrawPipes();
      fbDrawFloor();
      fbDrawBall();
    } else {
      // Game over: гра на фоні + мінімальна overlay
      fbDrawPipes();
      fbDrawFloor();
      fbDrawBall();

      // Панель: x=18, y=10, w=92, h=42 → нижній край y=52 (з запасом)
      u8g2.setDrawColor(0);
      u8g2.drawBox(19, 11, 90, 40);
      u8g2.setDrawColor(1);
      u8g2.drawRFrame(18, 10, 92, 42, 2);

      // "GAME OVER" рядок 1 (y=21, 7px шрифт → baseline)
      u8g2.setFont(u8g2_font_5x7_tf);
      const char* go = "GAME OVER";
      u8g2.drawStr((128 - u8g2.getStrWidth(go)) / 2, 21, go);

      // Тонка лінія після заголовку
      u8g2.drawHLine(22, 23, 84);

      // Рахунок великим шрифтом (13px висота, baseline y=38)
      u8g2.setFont(u8g2_font_7x13B_tr);
      char sc[8]; sprintf(sc, "%u", fbScore);
      u8g2.drawStr((128 - u8g2.getStrWidth(sc)) / 2, 37, sc);

      // Новий рекорд або best — маленький рядок (y=48, всередині рамки до y=52)
      bool isNew = (fbScore > 0 && fbScore == fbHighScore);
      u8g2.setFont(u8g2_font_4x6_tf);
      if (isNew) {
        const char* nr = "* NEW BEST *";
        u8g2.drawStr((128 - u8g2.getStrWidth(nr)) / 2, 48, nr);
      } else if (fbHighScore > 0) {
        char bs[16]; sprintf(bs, "best: %u", fbHighScore);
        u8g2.drawStr((128 - u8g2.getStrWidth(bs)) / 2, 48, bs);
      }

      // Прийняти кнопку тільки після 700мс
      if (elapsed > 700 && fbJumpPressed() && !bDown) {
        fbBeepOff();
        keyConsumeAll();   // утримана кнопка не стрибне вдруге (чекати відпускання не треба)
        uint16_t savedHigh = fbHighScore;
        fbReset();
        fbHighScore = savedHigh;
        fbState = 0;
      }
    }
  }

  u8g2.sendBuffer();
  esp_task_wdt_reset();
}

} // namespace Flappy

// ── Точки входу для системи ─────────────────────────────────
void gameFlappyReset() { Flappy::fbInited = false; }
void gameFlappyRun() { Flappy::run(); }
