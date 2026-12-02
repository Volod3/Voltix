// Voltix — гра SPACE
// Винесено з основного файлу; спільні функції системи — у voltix.h
#include "../voltix.h"

namespace Space {
  #define DISPLAY_WIDTH 128
  #define DISPLAY_HEIGHT 64
  #define MAX_STARS 15
  #define MAX_ENEMIES 12
  #define MAX_BULLETS 4
  #define MAX_ENEMY_BULLETS 5
  #define PLAYER_WIDTH 10
  #define PLAYER_HEIGHT 8
  #define ENEMY_WIDTH 8
  #define ENEMY_HEIGHT 6

  enum InvadersState { 
    INVADERS_STATE_MENU, 
    INVADERS_STATE_DIFFICULTY, 
    INVADERS_STATE_PLAYING, 
    INVADERS_STATE_PAUSED,
    INVADERS_STATE_GAMEOVER 
  };
  
  enum GameModeInv { 
    GAMEMODE_CLASSIC, 
    GAMEMODE_EXTREME 
  };

  struct Star { 
    int x, y, brightness; 
  };
  
  struct Bullet { 
    float x, y; 
    bool active; 
  };
  
  struct EnemyBullet { 
    float x, y; 
    bool active; 
  };
  
  struct Enemy { 
    float x, y, vx, vy; 
    bool active; 
    unsigned long last_shot_time; 
  };

  Star _stars[MAX_STARS];
  Bullet _bullets[MAX_BULLETS];
  EnemyBullet _enemy_bullets[MAX_ENEMY_BULLETS];
  Enemy _enemies[MAX_ENEMIES];
  
  int _player_x;
  int _score;
  int _lives;
  InvadersState _state;
  GameModeInv _gamemode;
  unsigned long _last_time;
  unsigned long _last_shot_time;
  unsigned long _enemy_spawn_time;
  unsigned long _game_start_time;
  float _enemy_speed;

  // ── Space highscore (EEPROM addr 70..72) ─────────────────────────────────
  #define SPACE_HS_ADDR  70
  #define SPACE_HS_MAGIC 0xA7
  static uint16_t _highScore = 0;
  static bool     _hsLoaded  = false;

  static void spaceSaveHigh() {
    EEPROM.write(SPACE_HS_ADDR,     SPACE_HS_MAGIC);
    EEPROM.write(SPACE_HS_ADDR + 1, _highScore & 0xFF);
    EEPROM.write(SPACE_HS_ADDR + 2, (_highScore >> 8) & 0xFF);
    EEPROM.commit();
  }
  static void spaceLoadHigh() {
    if (EEPROM.read(SPACE_HS_ADDR) != SPACE_HS_MAGIC) {
      _highScore = 0;
    } else {
      _highScore = (uint16_t)EEPROM.read(SPACE_HS_ADDR + 1)
                 | ((uint16_t)EEPROM.read(SPACE_HS_ADDR + 2) << 8);
    }
    _hsLoaded = true;
  }

  // ── Вибух при знищенні ворога ─────────────────────────────
  #define MAX_EXPL_PTS 8
  struct ExplPt { float x, y, vx, vy; uint8_t life; };
  ExplPt _expl[MAX_EXPL_PTS];

  void spawnExplosion(int cx, int cy) {
    for (uint8_t i = 0; i < MAX_EXPL_PTS; i++) {
      float angle = i * (6.2832f / MAX_EXPL_PTS) + random(10) * 0.1f;
      float spd = 0.6f + random(8) * 0.15f;
      _expl[i] = { (float)cx, (float)cy, cosf(angle)*spd, sinf(angle)*spd, (uint8_t)(5 + random(5)) };
    }
  }

  void updateDrawExplosions() {
    for (uint8_t i = 0; i < MAX_EXPL_PTS; i++) {
      if (_expl[i].life == 0) continue;
      _expl[i].x += _expl[i].vx;
      _expl[i].y += _expl[i].vy;
      _expl[i].life--;
      u8g2.drawPixel((int)_expl[i].x, (int)_expl[i].y);
    }
  }

  // ── Двигун гравця — трейл пікселів ───────────────────────
  #define ENGINE_TRAIL 5
  struct EnginePt { int x, y; uint8_t life; };
  EnginePt _engine[ENGINE_TRAIL];
  uint8_t _engineHead = 0;

  void updateEngineTrail() {
    int ex = _player_x + PLAYER_WIDTH / 2;
    int ey = DISPLAY_HEIGHT - 1;
    _engine[_engineHead % ENGINE_TRAIL] = { ex + (int)(random(3)) - 1, ey, (uint8_t)(3 + random(3)) };
    _engineHead++;
  }

  void drawEngineTrail() {
    for (uint8_t i = 0; i < ENGINE_TRAIL; i++) {
      if (_engine[i].life == 0) continue;
      u8g2.drawPixel(_engine[i].x, _engine[i].y);
      _engine[i].life--;
    }
  }

  // ── LED: багато кольорів, плавно залежать від стану ─────────
  static unsigned long _ledT = 0;
  static float _ledHue = 43690.0f; // стартовий hue (синій)

  void ledSpaceIdle() {
#if CFG_USE_NEOPIXEL
    if (!ledEnabled) return;
    if (ledFlashUpdate()) return;
    unsigned long now = millis();
    if (now - _ledT < 14) return;
    _ledT = now;

    // Швидкість пульсу: прискорюється зі score
    float pulseSpeed = max(220.0f, 950.0f - (_score / 10) * 25.0f);
    float pulse = 0.5f + 0.5f * sinf(now / pulseSpeed);

    uint16_t hue;
    uint8_t  sat = 255;

    if (_lives >= 3) {
      // 3 life: повільний drift по синьо-фіолетово-cyan спектру
      _ledHue += 60.0f; // ~4° за крок = повний оберт ~15 сек
      if (_ledHue > 65536.0f) _ledHue -= 65536.0f;
      hue = (uint16_t)_ledHue;
      // обмежуємо діапазон: 32768–55000 (синій→фіолетовий→cyan)
      uint16_t h2 = 32768 + (uint16_t)((uint32_t)hue % 22232);
      hue = h2;
    } else if (_lives == 2) {
      // 2 life: жовто-помаранчевий пульс
      hue = (uint16_t)(5460 + 3000 * sinf(now / 600.0f)); // жовтий±
      sat = 240;
    } else {
      // 1 life: тривожний червоний, швидший пульс
      hue = 0;
      pulseSpeed = max(150.0f, pulseSpeed * 0.5f);
      pulse = 0.5f + 0.5f * sinf(now / pulseSpeed);
    }

    uint8_t br = (uint8_t)(35 + pulse * 195);
    strip.setBrightness(ledBrightness);
    strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(hue, sat, br)));
    strip.show();
#endif
  }

  void initStars() {
    for (int i = 0; i < MAX_STARS; i++) {
      _stars[i].x = random(0, DISPLAY_WIDTH);
      _stars[i].y = random(0, DISPLAY_HEIGHT);
      _stars[i].brightness = random(0, 3);
    }
  }

  void updateStars() {
    for (int i = 0; i < MAX_STARS; i++) {
      _stars[i].y += (_stars[i].brightness + 1);
      if (_stars[i].y >= DISPLAY_HEIGHT) {
        _stars[i].y = 0;
        _stars[i].x = random(0, DISPLAY_WIDTH);
        _stars[i].brightness = random(0, 3);
      }
    }
  }

  void drawStars() {
    for (int i = 0; i < MAX_STARS; i++) {
      if (_stars[i].brightness == 0) {
        u8g2.drawPixel(_stars[i].x, _stars[i].y);
      } else if (_stars[i].brightness == 1) {
        u8g2.drawPixel(_stars[i].x, _stars[i].y);
        u8g2.drawPixel(_stars[i].x + 1, _stars[i].y);
      } else {
        u8g2.drawBox(_stars[i].x, _stars[i].y, 2, 2);
      }
    }
  }

  void drawPlayer(int x, int y) {
    u8g2.drawTriangle(x + PLAYER_WIDTH / 2, y, x, y + PLAYER_HEIGHT, x + PLAYER_WIDTH, y + PLAYER_HEIGHT);
  }

  void drawEnemy(int x, int y) {
    u8g2.drawTriangle(x + 2, y, x, y + ENEMY_HEIGHT, x + ENEMY_WIDTH, y + ENEMY_HEIGHT);
  }

  void drawMenu() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_ncenB10_tf);
    u8g2.drawStr(20, 15, "SPACE");
    u8g2.drawStr(15, 28, "INVADERS");
    drawPlayer(DISPLAY_WIDTH / 2 - PLAYER_WIDTH / 2, 40);
    drawEnemy(20, 43);
    drawEnemy(DISPLAY_WIDTH - 25, 43);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(38, 58, "A: START");
    // HI score — лівий нижній куток, не вилазить за екран
    if (_highScore > 0) {
      u8g2.setFont(u8g2_font_4x6_tf);
      char hbuf[20];
      sprintf(hbuf, "HI:%u", _highScore);
      // обрізаємо якщо занадто широко (макс 40px зліва)
      int hw = u8g2.getStrWidth(hbuf);
      if (hw > 42) sprintf(hbuf, "HI:%.4u", _highScore); // fallback: 4 знаки
      u8g2.drawStr(0, 63, hbuf);
    }
    // (рядок стану в іграх не малюємо — він закривав HUD)
    u8g2.sendBuffer();
  }

  void drawDifficultyMenu() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(18, 8, "DIFFICULTY");
    u8g2.drawHLine(0, 12, 128);
    
    int classicY = 32;
    if (_gamemode == GAMEMODE_CLASSIC) {
      u8g2.drawStr(25, classicY, "> EASY");
    } else {
      u8g2.drawStr(30, classicY, "EASY");
    }
    
    int extremeY = 48;
    if (_gamemode == GAMEMODE_EXTREME) {
      u8g2.drawStr(25, extremeY, "> HARDCORE");
    } else {
      u8g2.drawStr(30, extremeY, "HARDCORE");
    }
    // (рядок стану в іграх не малюємо — він закривав HUD)
    u8g2.sendBuffer();
  }

  void resetGame() {
    _score = 0;
    _lives = (_gamemode == GAMEMODE_CLASSIC) ? 3 : 5;
    _player_x = (DISPLAY_WIDTH - PLAYER_WIDTH) / 2;
    _enemy_spawn_time = millis();
    _game_start_time = millis();
    _last_shot_time = 0;
    _enemy_speed = (_gamemode == GAMEMODE_EXTREME) ? 0.8 : 1.0;
    _engineHead = 0;
    
    for (int i = 0; i < MAX_BULLETS; i++) _bullets[i].active = false;
    for (int i = 0; i < MAX_ENEMIES; i++) _enemies[i].active = false;
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) _enemy_bullets[i].active = false;
    for (uint8_t i = 0; i < MAX_EXPL_PTS; i++) _expl[i].life = 0;
    for (uint8_t i = 0; i < ENGINE_TRAIL; i++) _engine[i].life = 0;
    _ledHue = 43690.0f;
    
    int initialEnemies = 5;
    float spd = (_gamemode == GAMEMODE_CLASSIC) ? 0.4f : 0.3f;
    float spy = (_gamemode == GAMEMODE_CLASSIC) ? 0.45f : 0.18f;
    for (int i = 0; i < initialEnemies; i++) {
      _enemies[i].x = random(10, DISPLAY_WIDTH - ENEMY_WIDTH - 10);
      _enemies[i].y = random(5, 15);
      _enemies[i].active = true;
      _enemies[i].vx = random(2) ? spd : -spd;
      _enemies[i].vy = spy;
      _enemies[i].last_shot_time = millis();
    }
  }

  void playerShoot() {
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (!_bullets[i].active) {
        _bullets[i].x = _player_x + PLAYER_WIDTH / 2;
        _bullets[i].y = DISPLAY_HEIGHT - PLAYER_HEIGHT - 2;
        _bullets[i].active = true;
        sndSpaceShoot();
        vibroGame(15);
        break;
      }
    }
  }

  void enemyShoot(int idx) {
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (!_enemy_bullets[i].active) {
        _enemy_bullets[i].x = _enemies[idx].x + ENEMY_WIDTH / 2;
        _enemy_bullets[i].y = _enemies[idx].y + ENEMY_HEIGHT;
        _enemy_bullets[i].active = true;
        break;
      }
    }
  }

  void renderGame() {
    u8g2.clearBuffer();
    drawStars();
    
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.setCursor(2, 7);
    u8g2.print("S:");
    u8g2.print(_score);
    u8g2.setCursor(70, 7);
    u8g2.print("L:");
    u8g2.print(_lives);
    
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) {
        drawEnemy((int)_enemies[i].x, (int)_enemies[i].y);
      }
    }
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        u8g2.drawBox((int)_bullets[i].x, (int)_bullets[i].y, 1, 3);
      }
    }
    
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        u8g2.drawBox((int)_enemy_bullets[i].x, (int)_enemy_bullets[i].y, 1, 2);
      }
    }

    updateDrawExplosions();
    drawEngineTrail();
    drawPlayer(_player_x, DISPLAY_HEIGHT - PLAYER_HEIGHT);
    // (рядок стану в іграх не малюємо — він закривав HUD)
    u8g2.sendBuffer();
  }

  void renderGameOver() {
    u8g2.clearBuffer();
    drawStars();
    u8g2.setFont(u8g2_font_ncenB10_tf);
    u8g2.drawStr(20, 25, "GAME OVER");
    u8g2.setFont(u8g2_font_5x7_tf);
    // Score по центру
    char sbuf[20]; sprintf(sbuf, "Score: %d", _score);
    u8g2.drawStr((128 - u8g2.getStrWidth(sbuf)) / 2, 38, sbuf);
    // Рекорд
    if (_highScore > 0) {
      bool isNew = ((uint16_t)_score == _highScore && _score > 0);
      u8g2.setFont(u8g2_font_4x6_tf);
      if (isNew) {
        const char* nr = "* NEW BEST! *";
        u8g2.drawStr((128 - u8g2.getStrWidth(nr)) / 2, 48, nr);
      } else {
        char hbuf[20]; sprintf(hbuf, "Best: %u", _highScore);
        u8g2.drawStr((128 - u8g2.getStrWidth(hbuf)) / 2, 48, hbuf);
      }
    }
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr((128 - u8g2.getStrWidth("A:RETRY  B:MENU")) / 2, 60, "A:RETRY  B:MENU");
    // (рядок стану в іграх не малюємо — він закривав HUD)
    u8g2.sendBuffer();
  }

  void updateGame() {
    if (btn(BTN_LEFT)) {
      _player_x = max(0, _player_x - 3);
    }
    if (btn(BTN_RIGHT)) {
      _player_x = min(DISPLAY_WIDTH - PLAYER_WIDTH, _player_x + 3);
    }
    
    if (btn(BTN_A) && millis() - _last_shot_time > 80) {
      playerShoot();
      _last_shot_time = millis();
    }

    updateEngineTrail();
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        _bullets[i].y -= 4;
        if (_bullets[i].y < 0) _bullets[i].active = false;
      }
    }
    
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        _enemy_bullets[i].y += 2;
        if (_enemy_bullets[i].y >= DISPLAY_HEIGHT) _enemy_bullets[i].active = false;
      }
    }
    
    int activeEnemies = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) activeEnemies++;
    }
    
    // EASY: перші 5 сек — повільний спавн (3000мс), потім частіший (900мс)
    // HARDCORE: стабільний спавн 1200мс
    int spawnDelay;
    if (_gamemode == GAMEMODE_CLASSIC) {
      bool earlyGame = (millis() - _game_start_time < 5000);
      spawnDelay = earlyGame ? 3000 : 900;
    } else {
      spawnDelay = 1200;
    }
    
    if (activeEnemies < 5 && millis() - _enemy_spawn_time > spawnDelay) {
      float spd = (_gamemode == GAMEMODE_CLASSIC) ? 0.4f : 0.3f;
      float spy = (_gamemode == GAMEMODE_CLASSIC) ? 0.45f : 0.18f;
      for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!_enemies[i].active) {
          _enemies[i].x = random(10, DISPLAY_WIDTH - ENEMY_WIDTH - 10);
          _enemies[i].y = random(5, 15);
          _enemies[i].active = true;
          _enemies[i].vx = random(2) ? spd : -spd;
          _enemies[i].vy = spy;
          _enemies[i].last_shot_time = millis();
          break;
        }
      }
      _enemy_spawn_time = millis();
    }
    
    for (int i = 0; i < MAX_ENEMIES; i++) {
      if (_enemies[i].active) {
        _enemies[i].x += _enemies[i].vx;
        _enemies[i].y += _enemies[i].vy;
        
        if (_enemies[i].x <= 0 || _enemies[i].x + ENEMY_WIDTH >= DISPLAY_WIDTH) {
          _enemies[i].vx = -_enemies[i].vx;
        }
        
        // CLASSIC: вороги не стріляють, тільки рухаються вниз
        // EXTREME: стрілянина раз на ~2 секунди
        if (_gamemode == GAMEMODE_EXTREME) {
          if (millis() - _enemies[i].last_shot_time > 2000) {
            enemyShoot(i);
            _enemies[i].last_shot_time = millis();
          }
        }
        
        if (_enemies[i].y + ENEMY_HEIGHT >= DISPLAY_HEIGHT) {
          _enemies[i].active = false;
          _lives--;
          sndSpaceBreak();
          vibroGame(100);
          // яскравий червоний спалах — ворог прорвався
          ledFlash(255, 0, 0, 600);
          if (_lives <= 0) {
            sndSpaceOver();
            if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
            _state = INVADERS_STATE_GAMEOVER;
          }
        }
      }
    }
    
    for (int i = 0; i < MAX_BULLETS; i++) {
      if (_bullets[i].active) {
        for (int j = 0; j < MAX_ENEMIES; j++) {
          if (_enemies[j].active) {
            if (_bullets[i].x >= _enemies[j].x && 
                _bullets[i].x <= _enemies[j].x + ENEMY_WIDTH &&
                _bullets[i].y >= _enemies[j].y && 
                _bullets[i].y <= _enemies[j].y + ENEMY_HEIGHT) {
              _bullets[i].active = false;
              spawnExplosion((int)_enemies[j].x + ENEMY_WIDTH/2, (int)_enemies[j].y + ENEMY_HEIGHT/2);
              _enemies[j].active = false;
              _score += 15;
              sndSpaceKill();
              vibroGame(40);
              // помаранчевий спалах при вбивстві → плавно гасне
              ledFlash(255, 100, 0, 350);
            }
          }
        }
      }
    }
    
    int playerY = DISPLAY_HEIGHT - PLAYER_HEIGHT;
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++) {
      if (_enemy_bullets[i].active) {
        if (_enemy_bullets[i].x >= _player_x && 
            _enemy_bullets[i].x <= _player_x + PLAYER_WIDTH &&
            _enemy_bullets[i].y >= playerY) {
          _enemy_bullets[i].active = false;
          _lives--;
          sndSpaceHit();
          vibroGame(120);
          // сильний червоний спалах при попаданні в гравця
          ledFlash(255, 0, 0, 700);
          if (_lives <= 0) {
            sndSpaceOver();
            if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
            _state = INVADERS_STATE_GAMEOVER;
          }
        }
      }
    }
    
    // Плавний LED між подіями — пульс що залежить від life і score
    ledSpaceIdle();
  }

  void init() {
    _state = INVADERS_STATE_MENU;
    _last_time = millis();
    _gamemode = GAMEMODE_CLASSIC;
    initStars();
    resetGame();
    setLed(100, 0, 180);
    if (!_hsLoaded) spaceLoadHigh();
  }

  void run() {
    // A+B одночасно → вихід у меню ігор (зберігаємо рекорд)
    bool _spA = (keyDown(BTN_A)), _spB = (keyDown(BTN_B));
    if (_spA && _spB) {
      if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
      currentMode = MODE_GAMES;
      while(keyRawDown(BTN_A) || keyRawDown(BTN_B)) delay(10);
      exitLockUntil = millis() + 400;
      return;
    }

    if(checkExit()) {
      if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; }
      spaceSaveHigh();
      currentMode = MODE_GAMES;
      exitLockUntil = millis() + 400;
      return;
    }

    updateStars();

    // Автозбереження рекорду кожні 10 секунд під час гри
    if (_state == INVADERS_STATE_PLAYING) {
      static unsigned long _spAutoSaveT = 0;
      unsigned long _spNow = millis();
      if (_spNow - _spAutoSaveT >= 10000) {
        _spAutoSaveT = _spNow;
        if ((uint16_t)_score > _highScore) { _highScore = (uint16_t)_score; spaceSaveHigh(); }
      }
    }

    switch (_state) {
      case INVADERS_STATE_MENU:
        drawMenu();
        // ── Space меню: плавне переливання по всьому спектру ─────────────────
        {
#if CFG_USE_NEOPIXEL
          if (ledEnabled && !ledFlashUpdate()) {
            static unsigned long _spLedT = 0;
            static uint16_t _spHue = 0;
            unsigned long _t = millis();
            if (_t - _spLedT >= 14) {
              _spLedT = _t;
              _spHue += 180;
              float pulse = 0.55f + 0.45f * sinf(_t / 1100.0f);
              uint8_t br = (uint8_t)(pulse * 200.0f);
              strip.setBrightness(ledBrightness);
              strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(_spHue, 255, br)));
              strip.show();
            }
          } else if (!ledEnabled) {
            strip.setBrightness(0); strip.setPixelColor(0,0); strip.show();
          }
#endif
        }
        {
          static unsigned long _spMenuLk = 0;
          unsigned long _spNow2 = millis();
          if (keyPressed(BTN_A)) {
            _state = INVADERS_STATE_DIFFICULTY;
            sndSpaceStart(); vibroGame(60);
            _spMenuLk = _spNow2; delay(100);
          }
          if (keyPressed(BTN_B)) {
            // Вихід назад до списку ігор
            currentMode = MODE_GAMES;
            gamesMenuIndex = 2; gamesMenuPos = 2;
            menuBackBeep(); vibroGame(30);
            _spMenuLk = _spNow2; delay(150);
          }
        }
        break;
        
      case INVADERS_STATE_DIFFICULTY:
        drawDifficultyMenu();
        ledEffectAurora();
        {
          static unsigned long _spDiffLk = 0;
          unsigned long _spNow3 = millis();
          if (keyPressed(BTN_UP) || keyPressed(BTN_DOWN)) {
            _gamemode = (_gamemode == GAMEMODE_CLASSIC) ? GAMEMODE_EXTREME : GAMEMODE_CLASSIC;
            menuNavBeep(); vibroGame(30);
            _spDiffLk = _spNow3; delay(150);
          }
          if (keyPressed(BTN_A)) {
            resetGame();
            _state = INVADERS_STATE_PLAYING;
            sndSpaceLevel(); vibroGame(80);
            _spDiffLk = _spNow3; delay(100);
          }
          if (keyPressed(BTN_B)) {
            _state = INVADERS_STATE_MENU;
            menuBackBeep(); vibroGame(25);
            _spDiffLk = _spNow3; delay(150);
          }
        }
        break;
        
      case INVADERS_STATE_PLAYING:
        _last_time = millis();
        // B → пауза
        if (keyPressed(BTN_B)) {
          _state = INVADERS_STATE_PAUSED;
          menuBackBeep();
          vibroGame(20);
          delay(150);
          break;
        }
        updateGame();
        renderGame();
        break;

      case INVADERS_STATE_PAUSED: {
        static bool _spPauseDrw = false;
        if (!_spPauseDrw) {
          renderGame(); // знімок поточного кадру гри
          u8g2.setDrawColor(0); u8g2.drawBox(18, 18, 92, 30); u8g2.setDrawColor(1);
          u8g2.drawRFrame(18, 18, 92, 30, 3);
          u8g2.setFont(u8g2_font_7x13B_tr);
          int _pw2 = u8g2.getStrWidth("PAUSE");
          u8g2.drawStr((128-_pw2)/2, 31, "PAUSE");
          u8g2.setFont(u8g2_font_4x6_tf);
          const char* _ph2 = "A:resume  B:menu";
          u8g2.drawStr((128-u8g2.getStrWidth(_ph2))/2, 44, _ph2);
          u8g2.sendBuffer();
          _spPauseDrw = true;
        }
        static bool _spPausePrevA = true;
        bool _spA = keyPressed(BTN_A);      // одне натискання — одна дія (без «проскакування» паузи)
        bool _spB = keyPressed(BTN_B);
        if (_spA) {
          _state = INVADERS_STATE_PLAYING; _spPauseDrw = false; delay(100);
        }
        if (_spB) {
          // Зберігаємо рекорд при виході з паузи
          if ((uint16_t)_score > _highScore) { _highScore=(uint16_t)_score; spaceSaveHigh(); }
          _state = INVADERS_STATE_MENU; _spPauseDrw = false; vibroMenu(20); delay(150);
        }
        _spPausePrevA = _spA;
        break;
      }
        
      case INVADERS_STATE_GAMEOVER:
        renderGameOver();
        ledEffectFire();
        if (keyPressed(BTN_A)) {
          resetGame();
          _state = INVADERS_STATE_PLAYING;
          vibroMenu(50);
        } else if (keyPressed(BTN_B)) {
          _state = INVADERS_STATE_MENU;
          vibroMenu(50);
          delay(200);
        }
        break;
    }
  }
} // namespace Space

// ── Точки входу для системи ─────────────────────────────────
void gameSpaceInit() { Space::init(); }
void gameSpaceReset() { Space::_state = Space::INVADERS_STATE_MENU; Space::resetGame(); Space::initStars(); }
void gameSpaceRun() { Space::run(); }
