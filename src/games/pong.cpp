// Voltix — гра PONG
// Винесено з основного файлу; спільні функції системи — у voltix.h
#include "../voltix.h"

namespace Pong {
  int ballX, ballY, vX, vY;
  int p1Y, p2Y, s1, s2;
  bool isTwoPlayers, inMenu = true;
  bool aiWillMiss = false;
  int lastBallDirection = 0;
  #define PONG_SUB 4
  #define PONG_RH  16

  // ── ефекти ──────────────────────────────────────────────────
  static const uint8_t TRAIL_LEN = 3;
  struct TrailPt { int x, y; bool active; };
  TrailPt trail[TRAIL_LEN];
  uint8_t trailHead = 0;
  uint8_t flashFrames = 0;
  uint8_t bounceFlash = 0;
  uint8_t bounceY = 0;
  bool bounceTop = false;

  struct BouncePt { int x, y; int8_t vx, vy; uint8_t life; };
  static const uint8_t BOUNCE_PTS = 5;
  BouncePt bouncePts[BOUNCE_PTS];
  bool bouncePtsActive = false;

  void addTrail() {
    trail[trailHead % TRAIL_LEN] = {ballX / PONG_SUB, ballY / PONG_SUB, true};
    trailHead++;
  }

  void drawTrail() {
    // Тільки 2 пікселі одразу за м'ячем — чисто і мінімально
    for (uint8_t i = 1; i <= 2; i++) {
      uint8_t tIdx = (trailHead - 1 - i + TRAIL_LEN * 4) % TRAIL_LEN;
      if (!trail[tIdx].active) continue;
      u8g2.drawPixel(trail[tIdx].x, trail[tIdx].y);
    }
  }

  // +1 анімація рахунку
  struct ScorePop { int x, y; uint8_t life; bool active; };
  ScorePop scorePopP1 = {0,0,0,false};
  ScorePop scorePopP2 = {0,0,0,false};

  // Хвиля по центральній лінії при голі
  uint8_t centerWave = 0;
  bool    centerWaveP1 = false; // true=p1 scored → хвиля вправо

  void drawCenterLine() {
    if (centerWave > 0) {
      // хвиля розходиться від центру
      uint8_t spread = (8 - centerWave) * 4;
      for (int y = 2; y < 63; y += 5) {
        // зміщення y залежно від відстані від spread
        int8_t dy = (abs(y - 32) < (int)spread) ? (centerWaveP1 ? 1 : -1) : 0;
        u8g2.drawVLine(64, y + dy, 3);
      }
      centerWave--;
    } else {
      for (int y = 2; y < 63; y += 5) u8g2.drawVLine(64, y, 3);
    }
  }

  void drawRacket(int x, int y, bool left, bool hit) {
    // Основне тіло ракетки
    u8g2.drawBox(x, y + 1, 3, PONG_RH - 2);
    // Закруглені кінці
    u8g2.drawPixel(x + 1, y);
    u8g2.drawPixel(x + 1, y + PONG_RH - 1);
    // Гайлайт при ударі — зовнішня лінія на 3 фрейми
    if (hit) {
      u8g2.drawVLine(left ? x - 1 : x + 3, y, PONG_RH);
    }
  }

  void init(bool duo) {
    isTwoPlayers = duo;
    s1 = 0; s2 = 0;
    p1Y = 24; p2Y = 24;
    ballX = 64 * PONG_SUB; ballY = 32 * PONG_SUB;
    vX = 2 * PONG_SUB;
    vY = 1 * PONG_SUB;
    if (random(2)) vX = -vX;
    aiWillMiss = false;
    lastBallDirection = 0;
    trailHead = 0;
    flashFrames = 0;
    bounceFlash = 0;
    centerWave = 0;
    scorePopP1.active = false;
    scorePopP2.active = false;
    for (uint8_t i = 0; i < TRAIL_LEN; i++) trail[i].active = false;
    bouncePtsActive = false;
    inMenu = false;
    setLed(0, 0, 180);
  }

  void run() {
    if (currentMode != MODE_PONG) return;

    // Вихід
    if (inMenu) {
      if (btn(BTN_B)) {
        currentMode = MODE_GAMES; inMenu = true;
        while(digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 400; return;
      }
    } else {
      if (btn(BTN_A) && btn(BTN_B)) {
        inMenu = true; currentMode = MODE_GAMES;
        while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
        exitLockUntil = millis() + 400; return;
      }
    }

    if (inMenu) {
      ledEffectCyan();
      u8g2.clearBuffer();
      u8g2.setFont(u8g2_font_ncenB10_tf);
      int tw = u8g2.getStrWidth("PONG");
      u8g2.drawStr((128-tw)/2, 13, "PONG");
      u8g2.drawHLine(0, 16, 128);
      u8g2.setFont(u8g2_font_6x10_tf);
      u8g2.drawStr(16, 33, "UP     vs Bot");
      u8g2.drawStr(16, 50, "DOWN   2 Players");
      u8g2.setFont(u8g2_font_4x6_tf);
      u8g2.drawStr(43, 62, "B: Back");
      drawBattery();
      u8g2.sendBuffer();
      if (btn(BTN_UP)) { init(false); sndPongStart(); vibroGame(50); delay(150); }
      if (btn(BTN_DOWN)) { init(true); sndPongStart(); vibroGame(50); delay(150); }
      return;
    }

    // ── управління ──────────────────────────────────────────
    if (btn(BTN_UP))   p1Y -= 2;
    if (btn(BTN_DOWN)) p1Y += 2;
    p1Y = constrain(p1Y, 0, 64 - PONG_RH);

    if (isTwoPlayers) {
      if (btn(BTN_A)) p2Y += 2;
      if (btn(BTN_B)) p2Y -= 2;
    } else {
      int currentDirection = (vX > 0) ? 1 : -1;
      if (currentDirection == 1 && lastBallDirection != 1) aiWillMiss = (random(100) < 30);
      lastBallDirection = currentDirection;
      int target = aiWillMiss
        ? (ballY / PONG_SUB) + 20
        : (ballY / PONG_SUB) - PONG_RH / 2;
      if (p2Y < target) p2Y += 3;
      if (p2Y > target) p2Y -= 3;
    }
    p2Y = constrain(p2Y, 0, 64 - PONG_RH);

    addTrail();
    ballX += vX; ballY += vY;

    // Стінки — з частинками замість flash
    if (ballY < 0) {
      ballY = 0; vY = abs(vY); vibroGame(12); sndPongWall();
      bouncePtsActive = true;
      for (uint8_t i = 0; i < BOUNCE_PTS; i++) {
        bouncePts[i] = {ballX/PONG_SUB, 0, (int8_t)(random(5)-2), (int8_t)(random(3)+1), (uint8_t)(3+random(3))};
      }
    }
    if (ballY > 63 * PONG_SUB) {
      ballY = 63 * PONG_SUB; vY = -abs(vY); vibroGame(12); sndPongWall();
      bouncePtsActive = true;
      for (uint8_t i = 0; i < BOUNCE_PTS; i++) {
        bouncePts[i] = {ballX/PONG_SUB, 63, (int8_t)(random(5)-2), (int8_t)(-(random(3)+1)), (uint8_t)(3+random(3))};
      }
    }

    bool hitLeft = false, hitRight = false;
    // Ліва ракетка
    if (vX < 0 && ballX / PONG_SUB <= 7 && ballX / PONG_SUB >= 2) {
      int by = ballY / PONG_SUB;
      if (by >= p1Y && by <= p1Y + PONG_RH) {
        vX = abs(vX); ballX = 8 * PONG_SUB;
        int rel = by - (p1Y + PONG_RH / 2);
        vY = rel * PONG_SUB / 3;
        if (vY == 0) vY = random(2) ? PONG_SUB : -PONG_SUB;
        if (abs(vY) < PONG_SUB / 2) vY = vY > 0 ? PONG_SUB/2 : -PONG_SUB/2;
        hitLeft = true; flashFrames = 5;
        sndPongPaddle();
        ledFlash(0, 220, 255, 120); vibroGame(25);
      }
    }
    // Права ракетка
    if (vX > 0 && ballX / PONG_SUB >= 119 && ballX / PONG_SUB <= 124) {
      int by = ballY / PONG_SUB;
      if (by >= p2Y && by <= p2Y + PONG_RH) {
        vX = -abs(vX); ballX = 118 * PONG_SUB;
        int rel = by - (p2Y + PONG_RH / 2);
        vY = rel * PONG_SUB / 3;
        if (vY == 0) vY = random(2) ? PONG_SUB : -PONG_SUB;
        if (abs(vY) < PONG_SUB / 2) vY = vY > 0 ? PONG_SUB/2 : -PONG_SUB/2;
        hitRight = true; flashFrames = 5;
        sndPongPaddle();
        ledFlash(255, 120, 0, 120); vibroGame(25);
      }
    }

    // Голи
    if (ballX < 0) {
      s2++; ballX = 64 * PONG_SUB; vX = 2 * PONG_SUB;
      centerWave = 8; centerWaveP1 = false;
      scorePopP2 = {90, 12, 10, true};
      sndPongScore();
      ledFlash(255, 0, 0, 500); vibroGame(60); delay(400);
    }
    if (ballX > 128 * PONG_SUB) {
      s1++; ballX = 64 * PONG_SUB; vX = -(2 * PONG_SUB);
      centerWave = 8; centerWaveP1 = true;
      scorePopP1 = {30, 12, 10, true};
      sndPongScore();
      ledFlash(0, 200, 0, 500); vibroGame(60); delay(400);
    }

    // ── малюємо ─────────────────────────────────────────────
    u8g2.clearBuffer();

    // Частинки від відбиття стінки
    if (bouncePtsActive) {
      bool anyAlive = false;
      for (uint8_t i = 0; i < BOUNCE_PTS; i++) {
        if (bouncePts[i].life > 0) {
          u8g2.drawPixel(bouncePts[i].x, bouncePts[i].y);
          bouncePts[i].x += bouncePts[i].vx;
          bouncePts[i].y += bouncePts[i].vy;
          bouncePts[i].life--;
          anyAlive = true;
        }
      }
      if (!anyAlive) bouncePtsActive = false;
    }

    drawCenterLine();

    // Рахунок із pop анімацією
    u8g2.setFont(u8g2_font_6x10_tf);
    char sb[4];
    sprintf(sb, "%d", s1); u8g2.drawStr(48, 10, sb);
    sprintf(sb, "%d", s2); u8g2.drawStr(74, 10, sb);
    // Score pop +1
    u8g2.setFont(u8g2_font_4x6_tf);
    if (scorePopP1.active) {
      u8g2.drawStr(scorePopP1.x, scorePopP1.y - (10 - scorePopP1.life), "+1");
      scorePopP1.life--; if (!scorePopP1.life) scorePopP1.active = false;
    }
    if (scorePopP2.active) {
      u8g2.drawStr(scorePopP2.x, scorePopP2.y - (10 - scorePopP2.life), "+1");
      scorePopP2.life--; if (!scorePopP2.life) scorePopP2.active = false;
    }

    // Трейл
    // Трейл прибрано

    // М'яч — заповнений диск
    int bsx = ballX / PONG_SUB, bsy = ballY / PONG_SUB;
    if (flashFrames > 0) {
      u8g2.drawDisc(bsx, bsy, 3);
      flashFrames--;
    } else {
      u8g2.drawDisc(bsx, bsy, 2);
    }

    // Ракетки
    drawRacket(4, p1Y, true, hitLeft);
    drawRacket(121, p2Y, false, hitRight);

    drawBattery();
    u8g2.sendBuffer();

    // Кінець гри
    if (s1 >= 5 || s2 >= 5) {
      delay(300);
      for (int i = 0; i < 4; i++) {
        ledFlash(255, 220, 0, 180); vibroMenu(80); delay(200);
      }
      inMenu = true;
    }

    ledFlashUpdate();
  }
} // namespace Pong

// ── Точки входу для системи ─────────────────────────────────
void gamePongReset() { Pong::inMenu = true; }
void gamePongRun() { Pong::run(); }
