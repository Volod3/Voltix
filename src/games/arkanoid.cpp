// Voltix — гра ARKANOID
// Винесено з основного файлу; спільні функції системи — у voltix.h
#include "../voltix.h"

namespace Arkanoid {

#define ARK_PADDLE_W_DEFAULT 24
#define ARK_PADDLE_H         4
#define ARK_BALL_R           2
#define ARK_BRICK_ROWS       4
#define ARK_BRICK_COLS       6
#define ARK_BRICK_W          18
#define ARK_BRICK_H          5
#define ARK_BRICK_GAP        2
#define ARK_BRICK_TOP        10
#define ARK_MAX_LEVELS       15
#define ARK_MAX_POWERUPS     4
#define ARK_MAX_BALLS        4
#define ARK_BALL_SPD         2.0f   // єдина фіксована швидкість для всіх рівнів
#define ARK_SLOW_SPD         1.1f   // швидкість під slow
#define ARK_SLOW_DUR         3000   // ms тривалість slow
#define ARK_SLOW_RECOVER     4000   // ms повернення до норми
#define ARK_HS_ADDR          74
#define ARK_HS_MAGIC         0xA6

// ── EEPROM highscore ────────────────────────────────────────────────────────
static uint32_t arkHighScore = 0;
static bool     arkHsLoaded  = false;

static void arkSaveHs() {
 EEPROM.write(ARK_HS_ADDR, ARK_HS_MAGIC);
 EEPROM.write(ARK_HS_ADDR+1,  arkHighScore        & 0xFF);
 EEPROM.write(ARK_HS_ADDR+2, (arkHighScore >>  8) & 0xFF);
 EEPROM.write(ARK_HS_ADDR+3, (arkHighScore >> 16) & 0xFF);
 EEPROM.write(ARK_HS_ADDR+4, (arkHighScore >> 24) & 0xFF);
 EEPROM.commit();
}
static void arkLoadHs() {
 if (EEPROM.read(ARK_HS_ADDR) != ARK_HS_MAGIC) { arkHighScore = 0; }
 else {
  arkHighScore = (uint32_t)EEPROM.read(ARK_HS_ADDR+1)
               | ((uint32_t)EEPROM.read(ARK_HS_ADDR+2) <<  8)
               | ((uint32_t)EEPROM.read(ARK_HS_ADDR+3) << 16)
               | ((uint32_t)EEPROM.read(ARK_HS_ADDR+4) << 24);
 }
 arkHsLoaded = true;
}

// ── Типи ───────────────────────────────────────────────────────────────────
enum PUType { PU_NONE=0, PU_PADDLE_PLUS, PU_SLOW, PU_LIFE, PU_MULTIBALL };
struct PowerUp { int16_t x, y; PUType type; bool active; };
struct Ball     { float x, y, vx, vy; bool active; };

PowerUp powerups[ARK_MAX_POWERUPS];
Ball    balls[ARK_MAX_BALLS];
uint8_t bricks[ARK_BRICK_ROWS][ARK_BRICK_COLS];

int  paddleX, paddleW;
int  lives, score, arkLevel;
bool gameRunning, showMenu, levelTransition;
bool arkPaused = false; // пауза гри (доступна ззовні через Arkanoid::arkPaused)
unsigned long lastBallUpdate, transitionT;

// Плавне повернення швидкості: > 0 = slow активний, < 0 = повертається
float slowPhase;  // ARK_SLOW_DUR → 0 → -ARK_SLOW_RECOVER → (скидається)

// Анімації
static uint8_t  brickFlashR[ARK_BRICK_ROWS][ARK_BRICK_COLS]; // кадри спалаху цеглини
static int16_t  paddleBounceAnim = 0; // скільки кадрів анімація удару платформи
static bool     newRecordAnim    = false;

// ── 15 рівнів ──────────────────────────────────────────────────────────────
static const uint8_t LEVELS[ARK_MAX_LEVELS][ARK_BRICK_ROWS][ARK_BRICK_COLS] PROGMEM = {
 {{1,1,1,1,1,1},{1,1,1,1,1,1},{0,0,0,0,0,0},{0,0,0,0,0,0}}, // 1
 {{1,1,1,1,1,1},{0,1,1,1,1,0},{0,0,1,1,0,0},{0,0,0,0,0,0}}, // 2
 {{1,2,1,1,2,1},{1,1,1,1,1,1},{0,1,1,1,1,0},{0,0,0,0,0,0}}, // 3
 {{2,1,1,1,1,2},{1,2,1,1,2,1},{1,1,1,1,1,1},{0,0,0,0,0,0}}, // 4
 {{3,1,1,1,1,3},{1,2,1,1,2,1},{1,1,2,2,1,1},{0,1,1,1,1,0}}, // 5
 {{1,1,2,2,1,1},{1,2,1,1,2,1},{2,1,1,1,1,2},{1,1,1,1,1,1}}, // 6
 {{3,1,2,2,1,3},{1,2,1,1,2,1},{2,1,2,2,1,2},{1,1,1,1,1,1}}, // 7
 // 8: замість суцільної рамки — кути 3, щоб м'яч міг проходити між блоками
 {{3,2,1,1,2,3},{2,1,2,2,1,2},{2,1,3,3,1,2},{3,2,1,1,2,3}}, // 8
 {{1,2,1,1,2,1},{2,1,2,2,1,2},{1,2,1,1,2,1},{2,1,2,2,1,2}}, // 9
 {{3,2,1,1,2,3},{2,3,2,2,3,2},{1,2,2,2,2,1},{2,1,1,1,1,2}}, // 10
 // 11: замість суцільних країв — внутрішні 3 з проходами
 {{2,3,1,1,3,2},{3,2,1,1,2,3},{2,1,2,2,1,2},{3,2,1,1,2,3}}, // 11
 {{3,1,2,2,1,3},{1,3,1,1,3,1},{2,1,3,3,1,2},{1,2,1,1,2,1}}, // 12
 // 13: пом'якшено — менше 3-ів, є 2 і 1
 {{2,3,1,1,3,2},{3,2,1,1,2,3},{2,1,3,3,1,2},{3,2,1,1,2,3}}, // 13
 // 14: пом'якшено — деякі 3 замінено на 2
 {{2,2,3,2,2,3},{2,3,2,2,3,2},{3,2,2,2,2,3},{2,2,3,2,2,2}}, // 14
 // 15: фінальний — не повний ряд 3, є отвори
 {{3,2,1,1,2,3},{2,3,2,2,3,2},{3,1,2,2,1,3},{2,3,1,1,3,2}}, // 15
};

// ── Допоміжні ──────────────────────────────────────────────────────────────
void brickRect(int r, int c, int &bx, int &by) {
 bx = c * (ARK_BRICK_W + ARK_BRICK_GAP) + 2;
 by = ARK_BRICK_TOP + r * (ARK_BRICK_H + ARK_BRICK_GAP);
}

bool allClear() {
 for (int r = 0; r < ARK_BRICK_ROWS; r++)
  for (int c = 0; c < ARK_BRICK_COLS; c++)
   if (bricks[r][c] == 1 || bricks[r][c] == 2) return false;
 return true; // пройдено якщо не залишилось руйнівних блоків (3 — нерозбивні, не рахуємо)
}

void loadLevel() {
 int li = (arkLevel - 1) % ARK_MAX_LEVELS;
 for (int r = 0; r < ARK_BRICK_ROWS; r++)
  for (int c = 0; c < ARK_BRICK_COLS; c++) {
   bricks[r][c] = pgm_read_byte(&LEVELS[li][r][c]);
   brickFlashR[r][c] = 0;
  }
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) powerups[i].active = false;
}

void spawnBall(float x, float y, float vx, float vy) {
 for (int i = 0; i < ARK_MAX_BALLS; i++)
  if (!balls[i].active) { balls[i] = {x, y, vx, vy, true}; return; }
}

int activeBallCount() {
 int n = 0;
 for (int i = 0; i < ARK_MAX_BALLS; i++) if (balls[i].active) n++;
 return n;
}

// Поточна цільова швидкість
float curSpeed() {
 if (slowPhase > 0)  return ARK_SLOW_SPD;
 if (slowPhase < 0) {
  // Лінійно відновлюємо: slowPhase від -ARK_SLOW_RECOVER до 0
  float t = 1.0f + slowPhase / (float)ARK_SLOW_RECOVER; // 0→1
  return ARK_SLOW_SPD + (ARK_BALL_SPD - ARK_SLOW_SPD) * t;
 }
 return ARK_BALL_SPD;
}

void spawnPowerup(int row, int col) {
 if (random(100) >= 20) return; // 20% шанс
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) {
  if (!powerups[i].active) {
   int bx, by; brickRect(row, col, bx, by);
   powerups[i].x = bx + ARK_BRICK_W/2 - 3;
   powerups[i].y = by + ARK_BRICK_H;
   // slow рідше: 50% paddle+, 15% slow, 25% life, 10% multiball
   int rv = random(100);
   if      (rv < 50) powerups[i].type = PU_PADDLE_PLUS;
   else if (rv < 65) powerups[i].type = PU_SLOW;
   else if (rv < 90) powerups[i].type = PU_LIFE;
   else              powerups[i].type = PU_MULTIBALL;
   powerups[i].active = true;
   break;
  }
 }
}

void initLevel() {
 loadLevel();
 lives = 3; // скидаємо HP до 3 при кожному новому рівні
 paddleW = ARK_PADDLE_W_DEFAULT;
 paddleX = (128 - paddleW) / 2;
 for (int i = 0; i < ARK_MAX_BALLS; i++) balls[i].active = false;
 slowPhase = 0;
 paddleBounceAnim = 0;
 float spd = ARK_BALL_SPD;
 spawnBall(64.0f, 44.0f, (random(2) ? spd : -spd) * 0.72f, -spd * 0.92f);
 gameRunning = true;
 lastBallUpdate = millis();
}

void init() {
 score = 0;
 arkLevel = 1;
 lives = 3;
 arkPaused = false;
 newRecordAnim = false;
 if (!arkHsLoaded) arkLoadHs();
 initLevel();
}

// ── Фізика м'ячика ─────────────────────────────────────────────────────────
void updateBall(Ball &b) {
 if (!b.active) return;
 float tspd = curSpeed();

 b.x += b.vx;
 b.y += b.vy;

 // Стіни
 if (b.x <= ARK_BALL_R)       { b.x = ARK_BALL_R+1;       b.vx =  fabsf(b.vx); }
 if (b.x >= 128-ARK_BALL_R)   { b.x = 128-ARK_BALL_R-1;   b.vx = -fabsf(b.vx); }
 if (b.y <= ARK_BALL_R+8)     { b.y = ARK_BALL_R+9;        b.vy =  fabsf(b.vy); }

 // Платформа
 if (b.vy > 0 &&
     b.y+ARK_BALL_R >= 57 && b.y-ARK_BALL_R <= 61 &&
     b.x+ARK_BALL_R >= paddleX && b.x-ARK_BALL_R <= paddleX+paddleW) {
  b.y = 57 - ARK_BALL_R - 0.5f;
  b.vy = -fabsf(b.vy);
  float rel = (b.x - (paddleX + paddleW*0.5f)) / (paddleW*0.5f);
  float spd = sqrtf(b.vx*b.vx + b.vy*b.vy);
  b.vx = rel * spd * 1.1f;
  if (fabsf(b.vx) < 0.38f) b.vx = (b.vx >= 0 ? 0.38f : -0.38f);
  // Нормалізуємо до поточної швидкості
  float ns = sqrtf(b.vx*b.vx + b.vy*b.vy);
  if (ns > 0.01f) { b.vx = b.vx/ns*tspd; b.vy = b.vy/ns*tspd; }
  if (b.vy > -0.3f) b.vy = -0.3f; // vy завжди вгору після платформи
  paddleBounceAnim = 4;
  sndArkPaddle();
  vibroGame(12);
 }

 // Нормалізуємо швидкість (щоб не дрейфувала)
 {
  float ns = sqrtf(b.vx*b.vx + b.vy*b.vy);
  if (ns > 0.01f && fabsf(ns - tspd) > 0.05f) {
   b.vx = b.vx/ns*tspd;
   b.vy = b.vy/ns*tspd;
  }
 }

 // Цеглини
 bool hit = false;
 for (int r = 0; r < ARK_BRICK_ROWS && !hit; r++) {
  for (int c = 0; c < ARK_BRICK_COLS && !hit; c++) {
   if (bricks[r][c] == 0) continue;
   int bx, by; brickRect(r, c, bx, by);
   if (b.x+ARK_BALL_R > bx && b.x-ARK_BALL_R < bx+ARK_BRICK_W &&
       b.y+ARK_BALL_R > by && b.y-ARK_BALL_R < by+ARK_BRICK_H) {
    if (bricks[r][c] != 3) {
     bricks[r][c]--;
     score += (bricks[r][c] == 0) ? 10 + arkLevel*5 : 5;
     if (bricks[r][c] == 0) {
      spawnPowerup(r, c);
      brickFlashR[r][c] = 6;
      sndArkBreak();
     } else {
      brickFlashR[r][c] = 3;
      sndArkBrick();
     }
     vibroGame(15);
    } else {
     brickFlashR[r][c] = 2;
     sndArkWall();
    }
    float oL = (b.x+ARK_BALL_R) - bx;
    float oR = (bx+ARK_BRICK_W) - (b.x-ARK_BALL_R);
    float oT = (b.y+ARK_BALL_R) - by;
    float oB = (by+ARK_BRICK_H) - (b.y-ARK_BALL_R);
    float minO = min(min(oL,oR), min(oT,oB));
    if (minO == oT || minO == oB) b.vy = -b.vy;
    else                           b.vx = -b.vx;
    hit = true;
   }
  }
 }

 if (b.y > 68) b.active = false;
}

// ── Малювання ──────────────────────────────────────────────────────────────
void drawScene() {
 u8g2.clearBuffer();

 // ── HUD зверху: все на одній лінії, нічого не налазить ────────────────────
 u8g2.setFont(u8g2_font_4x6_tf);
 char buf[32];
 // Ліворуч: L:5  Sc:1234
 sprintf(buf, "L:%d", lives);
 u8g2.drawStr(2, 7, buf);
 int lx = 2 + u8g2.getStrWidth(buf) + 4;
 sprintf(buf, "Sc:%d", score);
 u8g2.drawStr(lx, 7, buf);
 // Праворуч: Lv15  B:70%
 int batPct = getBatteryPercent();
 sprintf(buf, "B:%d%%", batPct);
 int rw = u8g2.getStrWidth(buf);
 u8g2.drawStr(126 - rw, 7, buf);
 sprintf(buf, "Lv%d", arkLevel);
 int lw2 = u8g2.getStrWidth(buf);
 u8g2.drawStr(126 - rw - 4 - lw2, 7, buf);
 u8g2.drawHLine(0, 8, 128);

 // ── Цеглини з анімацією ────────────────────────────────────────────────────
 for (int r = 0; r < ARK_BRICK_ROWS; r++) {
  for (int c = 0; c < ARK_BRICK_COLS; c++) {
   uint8_t h = bricks[r][c];
   int bx, by; brickRect(r, c, bx, by);
   uint8_t fl = brickFlashR[r][c];
   if (fl > 0) brickFlashR[r][c]--;

   if (h == 0) {
    // Анімація зникнення — мигає кілька кадрів
    if (fl > 0 && (fl & 1)) {
     u8g2.drawFrame(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    }
    continue;
   }
   if (h == 3) {
    // Невразлива: рамка + діагональна лінія
    u8g2.drawFrame(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    u8g2.drawHLine(bx+1, by+2, ARK_BRICK_W-2);
    // При ударі — інвертуємо
    if (fl > 0) {
     u8g2.setDrawColor(0);
     u8g2.drawBox(bx+1, by+1, ARK_BRICK_W-2, ARK_BRICK_H-2);
     u8g2.setDrawColor(1);
    }
   } else if (h == 2) {
    u8g2.drawBox(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    u8g2.setDrawColor(0);
    if (fl > 0) {
     // Спалах — повністю заповнена (без вирізу)
    } else {
     u8g2.drawHLine(bx+1, by+1, ARK_BRICK_W-2);
    }
    u8g2.setDrawColor(1);
   } else { // h == 1
    if (fl > 0) {
     u8g2.drawFrame(bx, by, ARK_BRICK_W, ARK_BRICK_H); // спалах = рамка
    } else {
     u8g2.drawBox(bx, by, ARK_BRICK_W, ARK_BRICK_H);
    }
   }
  }
 }

 // ── Powerups ──────────────────────────────────────────────────────────────
 u8g2.setFont(u8g2_font_4x6_tf);
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) {
  if (!powerups[i].active) continue;
  u8g2.drawRFrame(powerups[i].x, powerups[i].y, 7, 7, 1);
  const char* ch = "?";
  if (powerups[i].type == PU_PADDLE_PLUS) ch = "+";
  if (powerups[i].type == PU_SLOW)        ch = "S";
  if (powerups[i].type == PU_LIFE)        ch = "*";
  if (powerups[i].type == PU_MULTIBALL)   ch = "2";
  u8g2.drawStr(powerups[i].x+2, powerups[i].y+6, ch);
 }

 // ── Платформа з анімацією bounce ─────────────────────────────────────────
 int py = 57;
 if (paddleBounceAnim > 0) { py += 1; paddleBounceAnim--; } // платформа трохи вниз при ударі
 u8g2.drawBox(paddleX, py, paddleW, ARK_PADDLE_H);
 u8g2.setDrawColor(0);
 u8g2.drawHLine(paddleX+1, py+1, paddleW-2);
 u8g2.setDrawColor(1);

 // ── М'ячики ───────────────────────────────────────────────────────────────
 for (int i = 0; i < ARK_MAX_BALLS; i++)
  if (balls[i].active) u8g2.drawDisc((int)balls[i].x, (int)balls[i].y, ARK_BALL_R);

 // ── Slow індикатор: маленький прогрес-бар зліва ──────────────────────────
 if (slowPhase > 0) {
  // Зелений бар, зникає по мірі відновлення
  float t = slowPhase / (float)ARK_SLOW_DUR;
  uint8_t bh = (uint8_t)(t * 30);
  if (bh > 0) u8g2.drawVLine(0, 63 - bh, bh);
 }

 u8g2.sendBuffer();
}

// ── Головна функція ────────────────────────────────────────────────────────
void run() {
 if (!arkHsLoaded) arkLoadHs();
 if (checkExit()) {
  // Зберігаємо рекорд при виході
  if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
  else { arkSaveHs(); }
  currentMode = MODE_MENU; showMenu = true; return;
 }

 // ── Меню ──────────────────────────────────────────────────────────────────
 if (showMenu) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB12_tf);
  int tw = u8g2.getStrWidth("ARKANOID");
  u8g2.drawStr((128-tw)/2, 17, "ARKANOID");
  u8g2.drawHLine(0, 21, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(3, 30, "+pad  S slow  *life  2x balls");
  u8g2.drawHLine(0, 33, 128);
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr((128 - u8g2.getStrWidth("A - Start"))/2, 46, "A - Start");
  u8g2.drawStr((128 - u8g2.getStrWidth("B - Exit"))/2,  58, "B - Exit");
  // HI score — лівий нижній куток
  if (arkHighScore > 0) {
   u8g2.setFont(u8g2_font_4x6_tf);
   char hb[20]; sprintf(hb, "HI:%lu", arkHighScore);
   u8g2.drawStr(0, 63, hb);
  }
  u8g2.sendBuffer();
  if (btn(BTN_A)) { showMenu = false; init(); sndArkStart(); vibroGame(40); delay(200); }
  if (btn(BTN_B)) { currentMode = MODE_GAMES; gamesMenuIndex = 3; gamesMenuPos = 3; showMenu = true; menuBackBeep(); vibroGame(40); delay(200); }
  delay(10); return;
 }

 // ── Level transition ───────────────────────────────────────────────────────
 if (levelTransition) {
  unsigned long now = millis();
  if (now - transitionT < 1600) {
   u8g2.clearBuffer();
   u8g2.setFont(u8g2_font_ncenB10_tf);
   char buf[20]; sprintf(buf, "LEVEL %d", arkLevel);
   u8g2.drawStr((128-u8g2.getUTF8Width(buf))/2, 26, buf);
   u8g2.setFont(u8g2_font_5x7_tf);
   char buf2[20]; sprintf(buf2, "Score: %d", score);
   u8g2.drawStr((128-u8g2.getStrWidth(buf2))/2, 40, buf2);
   drawBattery();
   u8g2.sendBuffer();
   return;
  }
  levelTransition = false;
  initLevel();
  return;
 }

 // ── Game over / Win ────────────────────────────────────────────────────────
 if (!gameRunning) {
  bool won = (lives > 0);
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB10_tf);
  const char* gstr = won ? "YOU WIN!" : "GAME OVER";
  u8g2.drawStr((128-u8g2.getStrWidth(gstr))/2, 17, gstr);
  u8g2.setFont(u8g2_font_5x7_tf);
  char buf[24]; sprintf(buf, "Score: %d", score);
  u8g2.drawStr((128-u8g2.getStrWidth(buf))/2, 30, buf);
  if (newRecordAnim && (millis()/400)%2) {
   u8g2.drawStr((128-u8g2.getStrWidth("* NEW BEST! *"))/2, 42, "* NEW BEST! *");
  } else if (arkHighScore > 0) {
   char hb[24]; sprintf(hb, "Best: %lu", arkHighScore);
   u8g2.drawStr((128-u8g2.getStrWidth(hb))/2, 42, hb);
  }
  u8g2.drawStr((128-u8g2.getStrWidth("A:Play  B:Menu"))/2, 56, "A:Play  B:Menu");
  u8g2.sendBuffer();
  static unsigned long goT = 0;
  if (goT == 0) goT = millis();
  if (millis() - goT > 300) {
   if (btn(BTN_A)) { goT = 0; newRecordAnim = false; init(); vibroGame(40); delay(200); }
   if (btn(BTN_B)) { goT = 0; newRecordAnim = false; showMenu = true; currentMode = MODE_GAMES; vibroGame(40); delay(200); return; }
  }
  delay(10); return;
 }

 // ── Гра ───────────────────────────────────────────────────────────────────
 unsigned long now = millis();

 // ── Пауза: B → пауза, A → продовжити ─────────────────────────────────────
 static bool arkPausePrevB = false;
 bool arkBNow = (digitalRead(BTN_B) == LOW);
 if (!arkPaused) {
  // Вхід у паузу при натисканні B (edge detection)
  if (arkBNow && !arkPausePrevB) { arkPaused = true; sndArkPause(); vibroGame(20); }
 }
 arkPausePrevB = arkBNow;

 if (arkPaused) {
  static bool _arkDrw = false;
  if (!_arkDrw) {
   drawScene();
   u8g2.setDrawColor(0); u8g2.drawBox(18, 18, 92, 30); u8g2.setDrawColor(1);
   u8g2.drawRFrame(18, 18, 92, 30, 3);
   u8g2.setFont(u8g2_font_7x13B_tr);
   u8g2.drawStr((128-u8g2.getStrWidth("PAUSE"))/2, 31, "PAUSE");
   u8g2.setFont(u8g2_font_4x6_tf);
   u8g2.drawStr((128-u8g2.getStrWidth("A:resume  A+B:menu"))/2, 44, "A:resume  A+B:menu");
   u8g2.sendBuffer();
   _arkDrw = true;
   if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
  }
  static bool _arkPrevA = true;
  bool _arkA = (digitalRead(BTN_A) == LOW);
  bool _arkBx = (digitalRead(BTN_B) == LOW);
  // A+B = вихід до меню ігор
  if (_arkA && _arkBx) {
   arkPaused = false; _arkDrw = false;
   if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
   showMenu = true; currentMode = MODE_GAMES;
   while(digitalRead(BTN_A)==LOW || digitalRead(BTN_B)==LOW) delay(10);
   exitLockUntil = millis() + 400;
   return;
  }
  // A alone = resume
  if (_arkA && !_arkBx && !_arkPrevA) { arkPaused = false; _arkDrw = false; lastBallUpdate = millis(); }
  _arkPrevA = _arkA;
  delay(8); return;
 }

 if (btn(BTN_LEFT)  && paddleX > 0)             paddleX -= 4;
 if (btn(BTN_RIGHT) && paddleX < 128-paddleW)   paddleX += 4;

 // Powerup падіння і збір
 static unsigned long puFallT = 0;
 bool puFallTick = (now - puFallT >= 40);
 if (puFallTick) puFallT = now;
 for (int i = 0; i < ARK_MAX_POWERUPS; i++) {
  if (!powerups[i].active) continue;
  if (puFallTick) powerups[i].y++;
  if (powerups[i].y+7 >= 57 && powerups[i].y <= 62 &&
      powerups[i].x+7 >= paddleX && powerups[i].x <= paddleX+paddleW) {
   switch (powerups[i].type) {
    case PU_PADDLE_PLUS:
     paddleW = min(54, paddleW+10);
     vibroGame(50); break;
    case PU_SLOW:
     slowPhase = ARK_SLOW_DUR;
     for (int j = 0; j < ARK_MAX_BALLS; j++) {
      if (!balls[j].active) continue;
      float ns = sqrtf(balls[j].vx*balls[j].vx + balls[j].vy*balls[j].vy);
      if (ns > 0.01f) { balls[j].vx = balls[j].vx/ns*ARK_SLOW_SPD; balls[j].vy = balls[j].vy/ns*ARK_SLOW_SPD; }
     }
     sndArkPowerup(); vibroGame(40); break;
    case PU_LIFE:
     lives = min(9, lives+1);
     sndArkPowerup(); vibroGame(80); break;
    case PU_MULTIBALL: {
     int existing = activeBallCount();
     for (int j = 0; j < ARK_MAX_BALLS && existing > 0; j++) {
      if (!balls[j].active) continue;
      existing--;
      float spd = curSpeed();
      float nx = -balls[j].vy*0.55f + balls[j].vx*0.83f;
      float ny =  balls[j].vx*0.55f + balls[j].vy*0.83f;
      float ns = sqrtf(nx*nx+ny*ny);
      if (ns > 0.01f) { nx=nx/ns*spd; ny=ny/ns*spd; }
      spawnBall(balls[j].x, balls[j].y+1, nx, ny);
     }
     vibroGame(60); break;
    }
    default: break;
   }
   powerups[i].active = false;
  }
  if (powerups[i].y > 65) powerups[i].active = false;
 }

 // Slow таймер: спочатку рахує вниз до 0, потім переходить в -ARK_SLOW_RECOVER
 if (slowPhase > 0) {
  slowPhase -= 16.0f;
  if (slowPhase <= 0) slowPhase = -(float)ARK_SLOW_RECOVER; // починаємо відновлення
 } else if (slowPhase < 0) {
  slowPhase += 16.0f;
  if (slowPhase >= 0) slowPhase = 0; // відновлення завершено
 }

 // Оновлення м'ячиків
 if (now - lastBallUpdate >= 16) {
  lastBallUpdate = now;
  for (int i = 0; i < ARK_MAX_BALLS; i++) updateBall(balls[i]);

  if (activeBallCount() == 0) {
   lives--;
   sndArkLose();
   vibroGame(100);
   ledFlash(220,0,0,500);
   if (lives <= 0) {
    if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); newRecordAnim=true; }
    gameRunning = false;
   } else {
    paddleX = (128-paddleW)/2;
    float spd = curSpeed();
    spawnBall(64.0f, 44.0f, (random(2)?spd:-spd)*0.72f, -spd*0.92f);
   }
  }

  if (gameRunning && allClear()) {
   if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); }
   arkLevel++;
   if (arkLevel > ARK_MAX_LEVELS) {
    sndArkWin();
    if ((uint32_t)score > arkHighScore) { arkHighScore=(uint32_t)score; arkSaveHs(); newRecordAnim=true; }
    gameRunning = false;
   } else {
    levelTransition = true;
    transitionT = millis();
    sndArkWin();
    vibroGame(100); ledFlash(0,220,0,700);
   }
  }
 }

 drawScene();
 // LED керується через applyMenuLed (MODE_ARKANOID case) — не пишемо тут
 ledFlashUpdate(); // тільки гасимо активний спалах якщо є
 delay(8);
}

} // namespace Arkanoid

// ── Точки входу для системи ─────────────────────────────────
void gameArkanoidReset() { Arkanoid::showMenu = true; }
void gameArkanoidRun() { Arkanoid::run(); }
int gameArkanoidLives() { return Arkanoid::lives; }
