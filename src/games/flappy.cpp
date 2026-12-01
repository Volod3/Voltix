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

// ── Фонова анімація меню (демо-гра) ──────────────────────────────────────────
static int16_t  fbMenuBallX    = 28;
static int8_t   fbMenuBallY    = 31;
static int8_t   fbMenuBallYi   = 31;
static int       fbMenuBallV   = 0;
static uint8_t  fbMenuBallF    = 0;
static int16_t  fbMenuPipeX[2] = {127, 72};
static int8_t   fbMenuGapY[2]  = {12, 20};
static uint8_t  fbMenuGap      = 26;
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
    if (fbPipeX[x] < 0) {  // -1 = inactive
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
static void fbDrawBall() {
  fbFlapper--;
  if (fbFlapper < 0) fbFlapper = FB_BALL_R;
  u8g2.setDrawColor(0);
  u8g2.drawDisc(FB_BALL_X, fbBallY, FB_BALL_R);
  u8g2.setDrawColor(1);
  u8g2.drawCircle(FB_BALL_X, fbBallY, FB_BALL_R);
  u8g2.drawLine(FB_BALL_X, fbBallY, FB_BALL_X-(FB_BALL_R+1), fbBallY-fbFlapper);
  u8g2.drawPixel(FB_BALL_X-(FB_BALL_R+1), fbBallY-fbFlapper+1);
  u8g2.drawPixel(FB_BALL_X+1, fbBallY-2);
}
static void fbDrawPipes() {
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) {
    if (fbPipeX[x] < 0) continue;
    int16_t px = fbPipeX[x];
    int8_t py = fbPipeGapY[x];
    // top pipe body
    u8g2.drawFrame(px, 0, FB_PIPE_W, py);
    // bottom pipe body
    u8g2.drawFrame(px, py+fbPipeGap, FB_PIPE_W, 64-py-fbPipeGap);
    // caps
    u8g2.drawFrame(px-FB_CAP_W, py-FB_CAP_H, FB_PIPE_W+FB_CAP_W*2, FB_CAP_H);
    u8g2.drawFrame(px-FB_CAP_W, py+fbPipeGap, FB_PIPE_W+FB_CAP_W*2, FB_CAP_H);
    // detail lines
    u8g2.drawLine(px+2, 0, px+2, py-5);
    u8g2.drawLine(px+2, py+fbPipeGap+5, px+2, 61);
  }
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
  return (digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW ||
          digitalRead(BTN_UP)==LOW || digitalRead(BTN_DOWN)==LOW);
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
  for (uint8_t x = 0; x < FB_PIPE_MAX; x++) fbPipeX[x] = -1;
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
    fbMenuBallX  = 28;
    fbMenuBallY  = 31; fbMenuBallYi = 31; fbMenuBallV = 0; fbMenuBallF = 0;
    fbMenuPipeX[0] = 127; fbMenuPipeX[1] = 72;
    fbMenuGapY[0]  = 12;  fbMenuGapY[1]  = 24;
    fbMenuFlap = 4; fbMenuBlink = 0;
    static bool _fbGenReset = false; _fbGenReset = true;
  }

  // B long press → вихід у меню ігор
  bool bDown = (digitalRead(BTN_B) == LOW);
  if (bDown) {
    if (bHoldStart == 0) bHoldStart = now;
    if (now - bHoldStart >= 600) {
      bHoldStart = 0;
      // Зберігаємо рекорд при виході якщо він кращий
      if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
      else { fbSaveHighScore(); } // завжди записуємо щоб не пропало
      fbInited = false;
      currentMode = MODE_GAMES;
      while(digitalRead(BTN_B)==LOW) delay(10);
      exitLockUntil = now + 300;
      return;
    }
  } else {
    bHoldStart = 0;
  }

  // 30fps limiter
  if (now - fbLastFrame < (1000 / FB_FPS)) return;
  fbLastFrame = now;

  u8g2.clearBuffer();

  // ── State 0: меню з анімованим фоном ───────────────────────────────────────
  if (fbState == 0) {
    // ── Пташка рухається по X ─────────────────────────────────────────────────
    fbMenuBallX += 2;
    if (fbMenuBallX > 132) fbMenuBallX = -6;

    // ── Фізика Y ─────────────────────────────────────────────────────────────
    fbMenuBallF++;
    fbMenuBallV += (FB_ACCEL / 2);
    fbMenuBallY = (int8_t)(((((int32_t)fbMenuBallV * fbMenuBallF)
                + ((int32_t)FB_NEG_OFF << FB_FRAC)
                + (1 << (FB_FRAC - 1))) >> FB_FRAC)
                - FB_NEG_OFF) + fbMenuBallYi;

    // Підлога/стеля — відбій
    if (fbMenuBallY >= 57 - FB_BALL_R) {
      fbMenuBallY = 57 - FB_BALL_R;
      fbMenuBallV = FB_JUMP_V;
      fbMenuBallF = 0; fbMenuBallYi = fbMenuBallY;
    }
    if (fbMenuBallY <= FB_BALL_R) {
      fbMenuBallY = FB_BALL_R;
      fbMenuBallV = 0; fbMenuBallF = 0; fbMenuBallYi = fbMenuBallY;
    }

    // ── Рандомний стрибок кожні ~20–50 фреймів ───────────────────────────────
    static uint8_t fbMenuJumpTimer = 0;
    fbMenuJumpTimer++;
    if (fbMenuJumpTimer >= (uint8_t)random(20, 50)) {
      fbMenuJumpTimer = 0;
      fbMenuBallV = FB_JUMP_V;
      fbMenuBallF = 0; fbMenuBallYi = fbMenuBallY;
    }

    fbMenuFlap--;
    if (fbMenuFlap < 0) fbMenuFlap = FB_BALL_R;
    fbMenuBlink = (fbMenuBlink + 1) % 40;

    // ── Малюємо ─────────────────────────────────────────────────────────────
    u8g2.drawHLine(0, 63, 128);

    int16_t bx = fbMenuBallX;
    // Малюємо тільки коли пташка хоча б частково видима — і НЕ малюємо disc(color=0)
    // коли вона майже зліва, бо це дає чорну смугу на краю екрану
    if (bx > FB_BALL_R && bx < 128 + FB_BALL_R) {
      u8g2.setDrawColor(1);
      u8g2.drawCircle((int)bx, fbMenuBallY, FB_BALL_R);
      u8g2.drawLine((int)bx, fbMenuBallY, (int)bx - (FB_BALL_R+1), fbMenuBallY - fbMenuFlap);
    }

    // ── Overlay ──────────────────────────────────────────────────────────────
    u8g2.setDrawColor(0);
    u8g2.drawBox(22, 13, 84, 36);
    u8g2.setDrawColor(1);
    u8g2.drawRFrame(22, 13, 84, 36, 2);

    u8g2.setFont(u8g2_font_7x13B_tr);
    const char* title = "FLAPPY";
    u8g2.drawStr((128 - u8g2.getStrWidth(title)) / 2, 27, title);

    if (fbHighScore > 0) {
      u8g2.setFont(u8g2_font_5x7_tf);
      char buf[14]; sprintf(buf, "BEST %u", fbHighScore);
      u8g2.drawStr((128 - u8g2.getStrWidth(buf)) / 2, 38, buf);
    }

    if (fbMenuBlink < 26) {
      u8g2.setFont(u8g2_font_5x7_tf);
      const char* tap = "[ TAP ]";
      u8g2.drawStr((128 - u8g2.getStrWidth(tap)) / 2, 57, tap);
    }

    {
      static unsigned long _fbMenuEnter = 0;
      if (_fbMenuEnter == 0) _fbMenuEnter = millis();
      // Затримка 400мс після входу щоб не стартувало одразу
      if (millis() - _fbMenuEnter > 400 && fbJumpPressed()) {
        _fbMenuEnter = 0;
        fbState = 1;
        fbBeginJump();
        delay(80);
      }
      // B — вихід до списку ігор без long press
      if (digitalRead(BTN_B) == LOW && millis() - _fbMenuEnter > 300) {
        _fbMenuEnter = 0;
        if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
        fbInited = false;
        currentMode = MODE_GAMES;
        gamesMenuIndex = 5; gamesMenuPos = 5;
        while(digitalRead(BTN_B)==LOW) delay(10);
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
      if (fbPipeX[x] < 0) continue;  // -1 = inactive
      fbPipeX[x] -= FB_PIPE_MOVE;
      if (fbPipeX[x] + FB_PIPE_W < 0) { fbPipeX[x] = -1; continue; }

      // Рахунок — куля пройшла трубу
      // Труба пройшла коли правий край труби зрівнявся з лівим краєм кулі
      if ((fbPipeX[x] + FB_PIPE_W) >= (FB_BALL_X - FB_BALL_R) &&
          (fbPipeX[x] + FB_PIPE_W) < (FB_BALL_X - FB_BALL_R + FB_PIPE_MOVE)) {
        fbScore++;
        if (fbScore > fbHighScore) { fbHighScore = fbScore; fbSaveHighScore(); }
        // Автозбереження кожні 5 очок
        else if (fbScore % 5 == 0) { fbSaveHighScore(); }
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
      fbState     = 2;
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
        delay(80);
        while (fbJumpPressed()) { esp_task_wdt_reset(); delay(10); }
        delay(60);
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
