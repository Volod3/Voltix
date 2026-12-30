// GameOS — PONG
// ──────────────────────────────────────────────────────────────────────────────
// Режими: проти бота (Easy / Normal / Hard / Insane), двоє на одній приставці, онлайн (дві приставки, ESP-NOW).
// Фізика — фіксованим кроком 1/120 с: більше к/с лише плавніше, а не швидше.
// Бот прогнозує, куди прилетить м'яч (з відбиттями від стін), але має затримку реакції,
// похибку прицілу і обмежену швидкість — тому кутові та швидкі удари його обігрують.
// Керування: ↑/↓ — ракетка; гравець 2 (на одній приставці): A — вниз, B — вгору.
// ← або B (соло/онлайн) — пауза. Гра до 7 очок.
#include "../voltix.h"
#include "../system/mp.h"

namespace Pong {
enum Scr : uint8_t { MENU, LOBBY, PLAY, PAUSE, OVER };
enum Mode : uint8_t { BOT, LOCAL2, ONLINE };
static Scr scr = MENU;
static Mode mode = BOT;
static int diff = 0;                  // 0 Easy, 1 Normal, 2 Hard, 3 Insane
static int menuSel = 0, pauseSel = 0;
static bool host = true;

static const float W = 128, H = 64, PH = 14, PH_EASY = 18, PW = 3, LX = 3, RX = 122, BALLR = 2;
static const int WIN = 7;
static float bx, by, bvx, bvy, spd, p1, p2, p2v;
static int s1, s2;
static float acc = 0;
static uint32_t serveT = 0, overT = 0, hitT = 0;
static float botErr = 0; static uint32_t botWakeT = 0;
static uint8_t hitFlash = 0, scoredBy = 0;
static float shake = 0;

// мережевий стан (хост → гість) і кнопки (гість → хост)
struct NetState { int16_t bx, by, p1, p2; uint8_t s1, s2, ev; };
struct NetInput { int16_t p2; };
static uint8_t evOut = 0;             // біти подій для звуку в гостя: 1 стіна, 2 ракетка, 4 гол

// Рівні бота. Підібрано моделюванням сотень партій: на Easy виграє майже кожен, Normal — боротьба, Hard — для вправних.
// Раніше похибка Easy (9 px) дорівнювала тому, що прощає ракетка разом із м'ячем, тож бот майже не промахувався.
struct Level { float maxv; int react; float err; float lapse; float ease; };      // px/с, мс, px, шанс «задивитися», поблажка за кожне очко переваги
static const Level LV[4] = {{30, 420, 12, 0.22f, 0.12f}, {46, 280, 8, 0.10f, 0.06f}, {68, 170, 5, 0.04f, 0}, {92, 110, 2.5f, 0, 0}};
static float leftH() { return mode == BOT && diff == 0 ? PH_EASY : PH; }          // на Easy ракетка гравця довша
static float slack() { return 1 + LV[diff].ease * max(0, s2 - s1); }

static void serve(int dir) {
  bx = W / 2; by = H / 2; spd = 70;
  float a = (random(-35, 36)) * 0.01745f;
  bvx = cosf(a) * spd * dir; bvy = sinf(a) * spd;
  serveT = millis() + 700;            // пауза перед подачею
}

static void newGame() {
  s1 = s2 = 0; p1 = p2 = (H - PH) / 2; p2v = 0;
  serve(random(2) ? 1 : -1);
  scr = PLAY; acc = 0; overT = 0; botErr = 0; botWakeT = 0;
  setLed(0, 0, 180);
}

// Куди прилетить м'яч на лінії x (з відбиттями від верху/низу)
static float predictY(float x) {
  if (bvx <= 0) return H / 2;
  float t = (x - bx) / bvx, y = by + bvy * t;
  float span = H - 2 * BALLR;
  y -= BALLR;
  y = fmodf(y, 2 * span); if (y < 0) y += 2 * span;
  if (y > span) y = 2 * span - y;
  return y + BALLR;
}

static void bot(float dt) {
  const float maxv = LV[diff].maxv / slack();
  float target;                                    // похибка і затримка задаються при ударі гравця (paddleHit)
  if (bvx > 0 && millis() > botWakeT) {
    target = predictY(RX) + botErr - PH / 2;
  } else target = (H - PH) / 2;                              // м'яч летить від бота — повертається до центру
  float d = target - p2;
  float want = constrain(d * 8, -maxv, maxv);
  p2v += (want - p2v) * min(1.0f, dt * 12);                   // інерція
  p2 = constrain(p2 + p2v * dt, 0.0f, H - PH);
}

static void paddleHit(float py, bool left) {
  const float ph = left ? leftH() : PH; float rel = (by - (py + ph / 2)) / (ph / 2);              // -1..1
  rel = constrain(rel, -1.0f, 1.0f);
  spd = min(spd * 1.06f, 165.0f);
  float a = rel * 0.95f;                                      // до ~55°
  bvx = cosf(a) * spd * (left ? 1 : -1); bvy = sinf(a) * spd;
  bx = left ? LX + PW + BALLR : RX - BALLR;
  hitFlash = 6; hitT = millis();
  sndPongPaddle(); vibroGame(20); evOut |= 2;
  if (left) {
    ledFlash(0, 220, 255, 100);
    const Level& l = LV[diff]; const float k = slack();
    botWakeT = millis() + (uint32_t)(l.react * k);
    botErr = (random(-100, 101) / 100.0f) * l.err * (spd / 90.0f) * k;   // швидший м'яч — більше помилок
    if (random(1000) < l.lapse * k * 1000) botErr += random(2) ? 14 : -14; // інколи задивляється
  } else ledFlash(255, 120, 0, 100);
}

static void physics(float dt) {
  if (millis() < serveT) return;
  bx += bvx * dt; by += bvy * dt;
  if (by < BALLR) { by = BALLR; bvy = fabsf(bvy); sndPongWall(); evOut |= 1; }
  if (by > H - 1 - BALLR) { by = H - 1 - BALLR; bvy = -fabsf(bvy); sndPongWall(); evOut |= 1; }
  if (bvx < 0 && bx - BALLR <= LX + PW && bx > LX - 2 && by >= p1 - BALLR && by <= p1 + leftH() + BALLR) paddleHit(p1, true);
  if (bvx > 0 && bx + BALLR >= RX && bx < RX + PW + 2 && by >= p2 - BALLR && by <= p2 + PH + BALLR) paddleHit(p2, false);
  if (bx < -4 || bx > W + 4) {
    bool p2scored = bx < 0;
    if (p2scored) s2++; else s1++;
    scoredBy = p2scored ? 2 : 1; shake = 3;
    sndPongScore(); vibroGame(50); evOut |= 4;
    ledFlash(p2scored ? 255 : 0, p2scored ? 0 : 200, 0, 400);
    if (s1 >= WIN || s2 >= WIN) { scr = OVER; overT = millis(); if (mode != BOT || s1 > s2) audioEvent(SND_SUCCESS); else sndPongLose(); }
    else serve(p2scored ? -1 : 1);
  }
}

static void drawField() {
  int sx = shake > 0.5f ? (int)(random(-1, 2) * shake) : 0;
  for (int y = 1; y < 64; y += 4) u8g2.drawVLine(64 + sx, y, 2);
  u8g2.setFont(u8g2_font_6x10_tf);
  char b[4];
  snprintf(b, sizeof b, "%d", s1); u8g2.drawStr(56 - u8g2.getStrWidth(b) + sx, 10, b);
  snprintf(b, sizeof b, "%d", s2); u8g2.drawStr(70 + sx, 10, b);
  // ракетки із закругленими кінцями; щойно вдарила — товща
  bool fl = hitFlash > 0;
  u8g2.drawRBox((int)LX + sx, (int)roundf(p1), (int)PW + (fl && bvx > 0), (int)leftH(), 1);
  u8g2.drawRBox((int)RX - (fl && bvx < 0) + sx, (int)roundf(p2), (int)PW + (fl && bvx < 0), (int)PH, 1);
  // м'яч (перед подачею — блимає)
  if (millis() >= serveT || (millis() / 120) & 1) u8g2.drawDisc((int)roundf(bx) + sx, (int)roundf(by), fl ? 3 : 2);
  if (hitFlash) hitFlash--;
  if (shake > 0) shake *= 0.85f;
}

static void drawMenu() {
  u8g2.clearBuffer();
  // заголовок: м'ячик літає між двома ракетками
  static float mx = 30, my = 8, mvx = 40, mvy = 22;
  float dt = uiDt(); mx += mvx * dt; my += mvy * dt;
  if (mx < 10 || mx > 118) mvx = -mvx; if (my < 3 || my > 13) mvy = -mvy;
  u8g2.drawBox(6, (int)my - 3, 2, 7); u8g2.drawBox(120, (int)my - 3, 2, 7);
  u8g2.drawDisc((int)mx, (int)my, 1);
  u8g2.setFont(u8g2_font_helvB08_tr); uiCenterStr(12, "PONG");
  u8g2.drawHLine(0, 16, 128);
  static const char* const DIFF[4] = {"Easy", "Normal", "Hard", "Insane"};
  const char* items[3] = {"vs Bot", "2 players", "Online"};
  const char* hint[3] = {DIFF[diff], "1 console", "2 consoles"};
  u8g2.setFont(UI_FONT);
  for (int i = 0; i < 3; i++) {
    int y = 19 + i * 13;
    if (i == menuSel) { u8g2.drawRBox(2, y, 124, 12, 2); u8g2.setDrawColor(0); }
    u8g2.drawUTF8(8, y + 9, items[i]);
    if (i == 0 && i == menuSel) {
      u8g2.drawTriangle(78, y + 6, 81, y + 3, 81, y + 9);
      u8g2.drawUTF8(84, y + 9, hint[i]);
      u8g2.drawTriangle(122, y + 6, 119, y + 3, 119, y + 9);
    } else { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(122 - u8g2.getStrWidth(hint[i]), y + 8, hint[i]); u8g2.setFont(UI_FONT); }
    u8g2.setDrawColor(1);
  }
  u8g2.sendBuffer();
}

static void exitGame() { if (mode == ONLINE) mpEnd(); scr = MENU; currentMode = MODE_GAMES; }

void run() {
  if (currentMode != MODE_PONG) return;
  float dt = uiDt();
  if (scr == MENU) {
    ledEffectCyan();
    if (keyPressed(BTN_UP)) { menuSel = (menuSel + 2) % 3; audioEvent(SND_NAV); }
    if (keyPressed(BTN_DOWN)) { menuSel = (menuSel + 1) % 3; audioEvent(SND_NAV); }
    if (menuSel == 0 && keyPressed(BTN_RIGHT)) { diff = (diff + 1) % 4; audioEvent(SND_NAV); }
    if (menuSel == 0 && keyPressed(BTN_LEFT)) { diff = (diff + 3) % 4; audioEvent(SND_NAV); }
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); exitGame(); return; }
    if (keyPressed(BTN_A)) {
      mode = (Mode)menuSel;
      if (mode == ONLINE) { mpLobbyOpen(MPG_PONG); scr = LOBBY; return; }
      sndPongStart(); newGame(); keyConsumeAll();
      return;
    }
    drawMenu();
    return;
  }
  if (scr == LOBBY) {
    MpLobbyResult r = mpLobbyRun("Pong online", host);
    if (r == MP_READY) { sndPongStart(); newGame(); }
    else if (r == MP_CANCEL) scr = MENU;
    return;
  }
  if (scr == PAUSE) {
    if (keyPressed(BTN_UP) || keyPressed(BTN_DOWN)) { pauseSel = (pauseSel + (keyPressed(BTN_DOWN) ? 1 : 2)) % 3; audioEvent(SND_NAV); }
    if (keyPressed(BTN_B)) { scr = PLAY; keyConsumeAll(); return; }
    if (keyPressed(BTN_A)) {
      audioEvent(SND_SELECT); keyConsumeAll();
      if (pauseSel == 0) scr = PLAY; else if (pauseSel == 1) newGame(); else { if (mode == ONLINE) mpEnd(); scr = MENU; }
      return;
    }
    u8g2.clearBuffer(); drawField();
    u8g2.setDrawColor(0); u8g2.drawRBox(28, 6, 72, 52, 5); u8g2.setDrawColor(1); u8g2.drawRFrame(29, 7, 70, 50, 5);
    u8g2.setFont(UI_FONT); uiCenterStr(18, "Paused"); u8g2.drawHLine(34, 21, 60);
    static const char* const P[3] = {"Resume", "Restart", "Menu"};
    for (int i = 0; i < 3; i++) { if (i == pauseSel) { u8g2.drawRBox(34, 23 + i * 10, 60, 10, 2); u8g2.setDrawColor(0); } uiCenterStr(31 + i * 10, P[i]); u8g2.setDrawColor(1); }
    u8g2.sendBuffer();
    return;
  }
  if (scr == OVER) {
    if (millis() - overT > 600) {
      if (keyPressed(BTN_A)) { if (mode == ONLINE && !mpLinked()) { mpEnd(); scr = MENU; } else newGame(); keyConsumeAll(); return; }
      if (keyPressed(BTN_B)) { if (mode == ONLINE) mpEnd(); scr = MENU; keyConsumeAll(); return; }
    }
    u8g2.clearBuffer(); drawField();
    bool youWin = mode == ONLINE ? ((s1 > s2) == host) : s1 > s2;
    const char* t = mode == LOCAL2 ? (s1 > s2 ? "Player 1 wins!" : "Player 2 wins!") : youWin ? "You win!" : (mode == BOT ? "Bot wins" : "You lose");
    float e = easeOutBack(min(1.0f, (millis() - overT) / 350.0f));
    int w = (int)(100 * e);
    u8g2.setDrawColor(0); u8g2.drawRBox(64 - w / 2, 18, w, 30, 5); u8g2.setDrawColor(1); u8g2.drawRFrame(64 - w / 2, 18, w, 30, 5);
    if (e > 0.9f) {
      u8g2.setFont(UI_FONT); uiCenterStr(31, t);
      u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(42, "A: again   B: menu");
      if (youWin && mode != LOCAL2) for (int k = 0; k < 6; k++) { int ph = (millis() / 90 + k * 5) % 20; if (ph < 6) u8g2.drawPixel(20 + k * 18, 14 - ph / 2); }
    }
    u8g2.sendBuffer();
    return;
  }

  // ── PLAY ──
  if (keyPressed(BTN_LEFT) || (mode != LOCAL2 && keyPressed(BTN_B))) { scr = PAUSE; pauseSel = 0; audioEvent(SND_BACK); return; }
  const float PV = 95;
  float myMove = (keyDown(BTN_DOWN) ? PV : 0) - (keyDown(BTN_UP) ? PV : 0);
  if (mode == ONLINE && !host) {
    // гість: керує правою ракеткою, решту бере від хоста
    p2 = constrain(p2 + myMove * dt, 0.0f, H - PH);
    NetInput in = {(int16_t)(p2 * 16)}; mpSend(&in, sizeof in);
    NetState st;
    if (mpRecv(&st, sizeof st) == sizeof st) {
      bx = st.bx / 16.0f; by = st.by / 16.0f; p1 = st.p1 / 16.0f; s1 = st.s1; s2 = st.s2;
      if (st.ev & 1) sndPongWall(); if (st.ev & 2) { sndPongPaddle(); hitFlash = 6; } if (st.ev & 4) { sndPongScore(); shake = 3; }
      if (s1 >= WIN || s2 >= WIN) { scr = OVER; overT = millis(); }
    }
    serveT = 0;
  } else {
    p1 = constrain(p1 + myMove * dt, 0.0f, H - leftH());
    if (mode == LOCAL2) p2 = constrain(p2 + ((keyDown(BTN_A) ? PV : 0) - (keyDown(BTN_B) ? PV : 0)) * dt, 0.0f, H - PH);
    if (mode == ONLINE) { NetInput in; if (mpRecv(&in, sizeof in) == sizeof in) p2 = in.p2 / 16.0f; }
    // фіксований крок фізики; «Game speed» з налаштувань трохи прискорює або сповільнює
    const float step = 1.0f / 120;
    acc += dt * (16.0f / gameTickMs(16));
    int n = 0;
    while (acc >= step && n++ < 12) {
      if (mode == BOT) bot(step);
      physics(step); acc -= step;
      if (scr != PLAY) break;
    }
    if (mode == ONLINE) {
      NetState st = {(int16_t)(bx * 16), (int16_t)(by * 16), (int16_t)(p1 * 16), (int16_t)(p2 * 16), (uint8_t)s1, (uint8_t)s2, evOut};
      mpSend(&st, sizeof st); evOut = 0;
    }
  }
  if (mode == ONLINE && !mpLinked()) { uiToast("Opponent left", nullptr, 1500); mpEnd(); scr = MENU; return; }
  u8g2.clearBuffer();
  drawField();
  if (mode == ONLINE) { u8g2.setFont(u8g2_font_4x6_tf); char b[12]; snprintf(b, sizeof b, "%ums", (unsigned)mpPingMs()); u8g2.drawStr(1, 63, b); }
  u8g2.sendBuffer();
  ledFlashUpdate();
}
} // namespace Pong

void gamePongReset() { Pong::scr = Pong::MENU; }
void gamePongRun() { Pong::run(); }
