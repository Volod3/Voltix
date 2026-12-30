// GameOS — гра FLAPPY (на спільному рушії games/engine)
// Труби рахуються з номера й спільного числа seed, тому двоє приставок бачать однакову трасу без жодного обміну нею.
// Режими: сам, двоє на одній приставці (хрестовина проти A), гонка онлайн.
#include "engine.h"
#include "../system/mp.h"

namespace Flappy {
static const int HS_ADDR = 62, BX = 32, R = 4, PW = 12, STEP = 64, FIRST = 170; static const uint8_t HS_MAGIC = 0xF3;
enum Mode : uint8_t { SOLO, TWO, ONLINE, MODES };
static const char* const HINT[MODES] = {"< 1 player >", "< 2 players >", "< online race >"};
struct Bird { float y, v, wing, tilt, diedAt; bool alive, down; int score; };
struct Net { uint32_t seed; int16_t y; uint16_t score; uint8_t round, alive; };
static Bird bd[2]; static uint32_t seed, best; static float dist, readyT, deadT, hintT; static uint8_t mode = SOLO, round_ = 0; static bool host = true, bestOk = false, record, haveSeed;
enum St : uint8_t { TITLE, LOBBY, READY, PLAY, FALL, OVER } static st = TITLE;

static uint32_t mix(uint32_t i) { uint32_t h = seed ^ (i * 2654435761u); h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return h; }
static int gapH(int i) { return max(19, 31 - i / 5); }
static float gapY(int i, float d) {                                     // верх проходу; з 15-ї труби проходи починають плавати
  int g = gapH(i); float y = 6 + mix(i) % (50 - g); if (i >= 15) y += sinf(d * 0.025f + i) * min(6.0f, (i - 14) * 0.6f); return constrain(y, 5.0f, 57.0f - g);
}
static float pipeX(int i, float d) { return FIRST + i * STEP - d; }
static int birdX(int k) { return mode == SOLO ? BX : BX - k * 12; }
static void saveBest() { if (mode == SOLO && (uint32_t)bd[0].score > best) { best = bd[0].score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } }

static void start(uint32_t s) {
  seed = s; dist = readyT = deadT = 0; record = false; gFxClear(); for (int k = 0; k < 2; k++) { bd[k] = Bird(); bd[k].y = 28 + k * 8; bd[k].alive = k == 0 || mode != SOLO; } st = READY; sndSnakeStart();
}
static void flap(Bird& b) { if (!b.alive) return; b.v = -68; b.wing = 1; buzTone(520, 6); }
static void crash(int k) {
  Bird& b = bd[k]; b.alive = false; b.diedAt = dist + birdX(k); b.v = min(b.v, -30.0f); gBurst(birdX(k), b.y, 16, 55, 0.6f); gShake(4); vibroGame(120); ledFlash(220, 0, 0, 600); audioTone(262, 60); audioTone(196, 80); audioTone(147, 120);
}
static bool hits(int k) {
  float x = birdX(k), y = bd[k].y; if (y + R >= 62) return true; int i0 = max(0, (int)((dist + x - FIRST - PW - 4) / STEP));
  for (int i = i0; i < i0 + 2; i++) { float px = pipeX(i, dist), gy = gapY(i, dist); int g = gapH(i); if (x + R - 1 > px - 1 && x - R + 1 < px + PW + 1 && (y - R + 1 < gy || y + R - 1 > gy + g)) return true; }
  return false;
}
static void move(int k, float dt, bool lead) {
  Bird& b = bd[k]; b.v += 225 * dt; b.y += b.v * dt; b.wing = max(0.0f, b.wing - dt * 4); b.tilt += (constrain(b.v / 25, -3.0f, 4.0f) - b.tilt) * min(1.0f, dt * 10);
  if (b.y < R) { b.y = R; b.v = max(b.v, 0.0f); }
  if (!b.alive) { if (b.y > 58) { b.y = 58; b.v = 0; if (!b.down) { b.down = true; gBurst(birdX(k), 60, 5, 25, 0.3f); } } if (mode != SOLO && lead) return; return; }
  int s = max(0, (int)floorf((dist + birdX(k) - R - FIRST - PW) / STEP) + 1);
  if (s > b.score) { b.score = s; char t[8]; snprintf(t, sizeof t, "%d", s); gPop(birdX(k), b.y - 8, t); audioTone(s % 10 ? 1319 : 1760, 30); if (s % 10 == 0) { gBurst(birdX(k), b.y, 18, 60, 0.7f); vibroGame(40); } ledFlash(0, 180, 80, 200); }
  if (hits(k)) crash(k);
}

// ── Малювання ───────────────────────────────────────────────────────────────
static void bird(int x, float yf, float wing, float tilt, bool alive, bool ghost) {
  int y = (int)roundf(yf), w = wing > 0 ? (int)(sinf(wing * 9) * 4) : 1;
  u8g2.setDrawColor(0); u8g2.drawDisc(x, y, R); u8g2.setDrawColor(1); if (ghost) { for (int a = 0; a < 10; a++) u8g2.drawPixel(x + (int)roundf(cosf(a * 0.628f) * R), y + (int)roundf(sinf(a * 0.628f) * R)); } else u8g2.drawCircle(x, y, R);
  u8g2.drawLine(x - 1, y + 1, x - R - 1, y + 1 + w); u8g2.drawHLine(x + R, y + (int)(tilt / 2), 3);      // крило і дзьоб: дивиться туди, куди летить
  if (alive) u8g2.drawPixel(x + 1, y - 2); else { u8g2.drawPixel(x, y - 3); u8g2.drawPixel(x + 2, y - 3); u8g2.drawPixel(x + 1, y - 2); u8g2.drawPixel(x, y - 1); u8g2.drawPixel(x + 2, y - 1); }
}
static void scenery(float d) {
  for (int i = 0; i < 4; i++) { int x = 140 - (int)fmodf(d * 0.12f + i * 47, 170), y = 8 + (i * 13) % 22; u8g2.drawHLine(x, y + 2, 9); u8g2.drawPixel(x + 2, y + 1); u8g2.drawHLine(x + 3, y, 3); u8g2.drawPixel(x + 6, y + 1); }
  for (int x = 0; x < 128; x += 2) { float w = (x + (int)(d * 0.3f) / 2 * 2) * 0.05f; int h = (int)(6 + 4 * sinf(w) + 3 * sinf(w * 2.3f)); u8g2.drawPixel(x, 61 - h); if (h > 4) u8g2.drawPixel(x + 1, 61 - h / 2); }
}
static void pipe(int x, int gy, int g) {
  auto part = [&](int y0, int h, int cap) { if (h < 1) return; u8g2.setDrawColor(0); u8g2.drawBox(x, y0, PW, h); u8g2.setDrawColor(1); u8g2.drawFrame(x, y0, PW, h); u8g2.drawVLine(x + 2, y0, h); for (int y = y0 + 1; y < y0 + h; y += 2) u8g2.drawPixel(x + PW - 3, y); u8g2.setDrawColor(0); u8g2.drawBox(x - 2, cap, PW + 4, 4); u8g2.setDrawColor(1); u8g2.drawFrame(x - 2, cap, PW + 4, 4); };
  u8g2.setClipWindow(0, 0, 128, 62); part(0, gy, gy - 4); part(gy + g, 62 - gy - g, gy + g); u8g2.setMaxClipWindow();
}
static void world(float d) {
  scenery(d); int i0 = max(0, (int)((d - FIRST - PW - 4) / STEP)); for (int i = i0; i < i0 + 4; i++) { int x = (int)floorf(pipeX(i, d)); if (x < 130 && x > -PW - 4) pipe(x, (int)gapY(i, d), gapH(i)); }
  u8g2.drawHLine(0, 62, 128); for (int x = -(int)fmodf(d, 6); x < 128; x += 6) u8g2.drawHLine(max(0, x), 63, 3);
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); world(dist); char b[16];
  for (int k = mode == SOLO ? 0 : 1; k >= 0; k--) bird(birdX(k), bd[k].y, bd[k].wing, bd[k].tilt, bd[k].alive, k == 1);
  gFxDraw(dt); u8g2.setFont(mode == SOLO ? u8g2_font_7x13B_tf : u8g2_font_6x10_tf);
  if (mode == SOLO) snprintf(b, sizeof b, "%d", bd[0].score); else snprintf(b, sizeof b, "%d:%d", bd[0].score, bd[1].score);
  int w = u8g2.getStrWidth(b); u8g2.setDrawColor(0); u8g2.drawBox(125 - w, 0, w + 3, 12); u8g2.setDrawColor(1); u8g2.drawStr(126 - w, 10, b);
  if (st == READY) {
    const char* t = mode == TWO ? "P1: D-pad   P2: A" : mode == ONLINE ? "Get ready!" : "A - flap"; u8g2.setFont(UI_FONT); int w2 = u8g2.getStrWidth(t) + 10, y = 44 + (int)(easeOutCubic(min(1.0f, readyT * 3)) * -4); u8g2.setDrawColor(0); u8g2.drawRBox(70 - w2 / 2, y, w2, 13, 3); u8g2.setDrawColor(1); u8g2.drawRFrame(70 - w2 / 2, y, w2, 13, 3); uiCenterFit(70, y + 10, t, 124);
  }
}
static void titleBack(float t, float) {                                 // за назвою пташка сама летить крізь труби
  static float y = 31, v = 0; seed = 7; float d = 140 + t * 42; world(d); int i = max(0, (int)((d + 14 - FIRST - PW - R) / STEP) + 1); float dt = min(uiDt(), 0.05f); if (t < 0.05f) { y = 31; v = 0; }
  float aim = gapY(i, d) + gapH(i) * 0.5f + 4; v += 160 * dt; y = constrain(y + v * dt, 5.0f, 57.0f); if (v > 0 && y > aim) v = -48; static float wg = 0; wg = v < 0 ? 0.7f + v / 100 : 0; bird(14, y, wg, v / 25, true, false);
}
static void leave() { saveBest(); if (mode == ONLINE) mpEnd(); st = TITLE; currentMode = MODE_GAMES; }

void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); if (!best && EEPROM.read(FLAPPY_EEPROM_ADDR) == 0xF2) best = EEPROM.read(FLAPPY_EEPROM_ADDR + 1) | EEPROM.read(FLAPPY_EEPROM_ADDR + 2) << 8; bestOk = true; }
  float dt = gDt(); if (mode == ONLINE) dt = min(uiDt(), 0.05f);       // онлайн швидкість в обох однакова
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) start(random(1, 1 << 30)); else if (a == G_EXIT) leave(); return; }
  if (st == TITLE) {
    if (keyPressed(BTN_RIGHT)) { mode = (mode + 1) % MODES; audioEvent(SND_NAV); } if (keyPressed(BTN_LEFT)) { mode = (mode + MODES - 1) % MODES; audioEvent(SND_NAV); }
    GAct a = gTitle("FLAPPY", HINT[mode], best, titleBack);
    if (a == G_EXIT) currentMode = MODE_GAMES; else if (a == G_PLAY) { keyConsumeAll(); if (mode == ONLINE) { mpLobbyOpen(MPG_FLAPPY); st = LOBBY; } else start(random(1, 1 << 30)); }
    return;
  }
  if (st == LOBBY) {
    MpLobbyResult r = mpLobbyRun("Flappy race", host);
    if (r == MP_READY) { round_ = 1; haveSeed = host; start(host ? random(1, 1 << 30) : 1); } else if (r == MP_CANCEL) st = TITLE; return;
  }
  if (mode == ONLINE) {                                                 // своя пташка — тут, чужа — з ефіру; трасу задає хост
    Net o; if (mpRecv(&o, sizeof o) == sizeof o) {
      if (!host && (!haveSeed || o.round != round_)) { haveSeed = true; round_ = o.round; start(o.seed); }
      else if (o.round == round_) { bd[1].y = o.y / 16.0f; bd[1].score = o.score; if (bd[1].alive && !o.alive && st != READY) gBurst(birdX(1), bd[1].y, 14, 50); bd[1].alive = o.alive; }
    }
    Net m = {seed, (int16_t)(bd[0].y * 16), (uint16_t)bd[0].score, round_, bd[0].alive}; if (haveSeed) mpSend(&m, sizeof m);
    if (!mpLinked()) { uiToast("Opponent left", nullptr, 1500); mpEnd(); st = TITLE; return; }
  }
  if (st == OVER) {
    char t[20]; float d = bd[0].score - bd[1].score; if (!d && mode == TWO) d = bd[0].diedAt - bd[1].diedAt; bool win = d > 0, tie = fabsf(d) < 0.5f;      // однаково труб — хто пролетів далі
    if (mode == SOLO) strcpy(t, "GAME OVER"); else strcpy(t, tie ? "DRAW!" : mode == TWO ? (win ? "PLAYER 1 WINS" : "PLAYER 2 WINS") : win ? "YOU WIN!" : "YOU LOSE");
    GAct a = gOver(t, bd[0].score, best, record, mode == SOLO ? nullptr : mode == ONLINE && !host ? "host starts again" : "pipes passed");
    if (a == G_RESTART) { if (mode == ONLINE && !host) return; round_++; start(random(1, 1 << 30)); } else if (a == G_EXIT) { if (mode == ONLINE) mpEnd(); st = TITLE; keyConsumeAll(); }
    ledFlashUpdate(); return;
  }
  if (keyPressed(BTN_B) && mode != ONLINE && st != FALL) { draw(0); saveBest(); gPauseOpen(); return; }
  if (keyPressed(BTN_B) && mode == ONLINE) { mpEnd(); st = TITLE; audioEvent(SND_BACK); return; }
  bool pad = keyPressed(BTN_UP) || keyPressed(BTN_DOWN) || keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT), a = keyPressed(BTN_A), f0 = mode == TWO ? pad : pad || a, f1 = mode == TWO && a;
  if (st == READY) {
    readyT += dt; dist += 60 * dt * (mode == ONLINE ? 0 : 1); if (mode != ONLINE && dist > 60) dist = 60;
    for (int k = 0; k < 2; k++) if (k == 0 || mode == TWO) { bd[k].y = 28 + k * 8 + sinf(readyT * 5 + k) * 2.5f; bd[k].wing = fmodf(readyT * 2 + k * 0.4f, 1.0f); }
    if (mode == ONLINE ? (haveSeed && readyT > 1.3f) : (f0 || f1)) { st = PLAY; if (mode == ONLINE || f0) flap(bd[0]); if (mode == TWO) { flap(bd[1]); flap(bd[0]); } }
  } else {
    if (f0) flap(bd[0]); if (f1) flap(bd[1]);
    bool any = bd[0].alive || (mode != SOLO && bd[1].alive); if (any) dist += (60 + min(dist / STEP, 40.0f) * 0.5f) * dt;
    move(0, dt, false); if (mode == TWO) move(1, dt, false);
    if (st == PLAY && !any) { st = FALL; deadT = 0; saveBest(); } else if (st == FALL && (deadT += dt) > 0.9f) { draw(dt); st = OVER; if (record) sndSnakeWin(); }
  }
  draw(dt); gPresent(dt); ledFlashUpdate();
}
} // namespace Flappy

// ── Точки входу для системи ─────────────────────────────────
void gameFlappyReset() { if (Flappy::mode == Flappy::ONLINE && Flappy::st != Flappy::TITLE) mpEnd(); Flappy::st = Flappy::TITLE; }
void gameFlappyRun() { Flappy::run(); }
