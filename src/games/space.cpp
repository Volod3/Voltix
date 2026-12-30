// GameOS — гра SPACE (на спільному рушії games/engine)
// Хвилі прибульців влітають дугою, стають у стрій, гойдаються і пікірують; кожна п'ята хвиля — бос.
// Стрій хвилі — три рядки по 8 символів: 1 — малюк, 2 — краб, 3 — танк (два влучання). Свою хвилю додати легко.
#include "engine.h"

namespace Space {
static const int HS_ADDR = 92; static const uint8_t HS_MAGIC = 0xA7; static const int NE = 24, NS = 10, NB = 14, NC = 3, NST = 22, PY = 56;
static const char* const WAVE[][3] = {
  {"..1111..", ".111111.", "........"}, {".2.22.2.", "11111111", "........"}, {"1.2222.1", ".1.11.1.", "..1..1.."}, {"...33...", "..2222..", ".111111."},
  {"3......3", "2.2222.2", "1.1111.1"}, {".3.33.3.", ".222222.", "11....11"}, {"2.2..2.2", ".3.33.3.", "2.2..2.2"}, {"33333333", "22222222", "11111111"},
};
static const int NW = sizeof WAVE / sizeof WAVE[0];
static const char* const PIC[3][2][6] = {                               // два кадри: «крокують» разом
  {{"..#..#..", ".######.", "##.##.##", "########", ".#....#.", "#......#"}, {"..#..#..", ".######.", "##.##.##", "########", ".#....#.", "..#..#.."}},
  {{"#..##..#", "#.####.#", "##.##.##", "########", "..#..#..", ".#....#."}, {"...##...", "..####..", "##.##.##", "########", "#.#..#.#", "#..##..#"}},
  {{"..####..", "########", "#..##..#", "########", ".##..##.", "##....##"}, {"..####..", "########", "#..##..#", "########", ".##..##.", "..#..#.."}},
};
enum ESt : uint8_t { NONE, ENTER, SLOT, DIVE, BACK };
struct En { ESt s; uint8_t type, hp; float x, y, sx, sy, x0, y0, t, hit; };
struct Shot { float x, y, vx, vy; bool on; };
enum Up : uint8_t { U_DOUBLE, U_RAPID, U_SHIELD, U_BOMB, U_LIFE, U_N };
struct Cap { float x, y; Up u; bool on; };
static En en[NE]; static Shot sh[NS], eb[NB]; static Cap cap[NC]; static float sx_[NST], sy_[NST];
static float px, pv, reload, dblT, rapT, shdT, safeT, sway, waveT, warp, ufoX, ufoT, bossX, bossT, bossFire, bossHit, flash; static int lives = 3, wave, bossHp, bossMax, combo; static bool hard, boss, record, bestOk = false;
static uint32_t score, best;
enum St : uint8_t { TITLE, PLAY, CLEAR, DYING, OVER } static st = TITLE;

static void saveBest() { if (score > best) { best = score; record = true; gBestSave(HS_ADDR, HS_MAGIC, best); } }
static float slotX(const En& e) { return e.sx + sinf(sway) * 6; }
static void startWave() {
  for (En& e : en) e.s = NONE; for (Shot& b : eb) b.on = false; boss = wave % 5 == 4; waveT = 0; ufoT = random(80, 160) / 10.0f; ufoX = -30;
  if (boss) { bossMax = bossHp = 16 + wave * 2; bossX = 64; bossT = bossHit = 0; bossFire = 2.2f; return; }
  const char* const* w = WAVE[(wave - wave / 5) % NW]; int n = 0;
  for (int r = 0; r < 3; r++) for (int c = 0; c < 8; c++) if (w[r][c] != '.') {
    En& e = en[n]; e = En(); e.s = ENTER; e.type = w[r][c] - '1'; e.hp = e.type == 2 ? 2 : 1; e.sx = 11 + c * 14; e.sy = 11 + r * 9;
    e.x0 = r & 1 ? 136 : -16; e.y0 = 46 - r * 10; e.t = -0.07f * n - r * 0.25f; e.x = e.x0; e.y = e.y0; n++;
  }
}
static void newGame() {
  score = 0; lives = 3; wave = combo = 0; record = false; px = 60; pv = reload = dblT = rapT = shdT = warp = 0; safeT = 2; for (Shot& s : sh) s.on = false; for (Cap& c : cap) c.on = false;
  gFxClear(); startWave(); st = PLAY; sndSpaceLevel(); vibroGame(80);
}
static void enemyShot(float x, float y, float vx, float vy) { for (Shot& b : eb) if (!b.on) { b = {x, y, vx, vy, true}; return; } }
static void drop(float x, float y, int chance) { if (random(100) < chance) for (Cap& c : cap) if (!c.on) { int r = random(100); c = {x, y, r < 34 ? U_DOUBLE : r < 62 ? U_RAPID : r < 82 ? U_SHIELD : r < 93 ? U_BOMB : U_LIFE, true}; return; } }
static void addScore(float x, float y, int v) { if (hard) v *= 2; v += v * min(combo / 8, 4) / 2; score += v; char b[8]; snprintf(b, sizeof b, "+%d", v); gPop(x, y, b); }
static void kill(En& e) {
  e.s = NONE; combo++; addScore(e.x + 4, e.y, 10 * (e.type + 1)); gBurst(e.x + 4, e.y + 3, 10, 45, 0.5f); sndSpaceKill(); vibroGame(30); ledFlash(255, 100, 0, 300); drop(e.x, e.y, 9);
}
static void hurtPlayer() {
  if (safeT > 0 || st != PLAY) return; combo = 0;
  if (shdT > 0) { shdT = 0; safeT = 1; gBurst(px + 4, PY, 14, 50); sndSpaceBreak(); return; }
  lives--; sndSpaceHit(); vibroGame(140); ledFlash(255, 0, 0, 700); gShake(5); gBurst(px + 4, PY + 3, 26, 65, 0.8f); dblT = rapT = 0; waveT = 0; st = DYING; if (lives <= 0) sndSpaceOver();
}
static void take(Up u) {
  static const char* const N[U_N] = {"DOUBLE", "RAPID", "SHIELD", "BOMB", "+1 UP"}; gPop(px + 4, PY - 6, N[u]); sndSpaceStart(); vibroGame(40); ledFlash(0, 200, 120, 400);
  switch (u) {
    case U_DOUBLE: dblT = 14; break; case U_RAPID: rapT = 12; break; case U_SHIELD: shdT = 15; break; case U_LIFE: lives = min(lives + 1, 5); break;
    default: gShake(5); flash = 0.12f; for (Shot& b : eb) b.on = false; for (En& e : en) if (e.s && e.y > -4) kill(e); if (boss) { bossHp -= 8; bossHit = 0.2f; } break;
  }
}
static void bossDead() {
  boss = false; for (int i = 0; i < 6; i++) gBurst(bossX + random(-14, 15), 18 + random(-5, 6), 9, 70, 1.0f); gShake(6); flash = 0.15f; addScore(bossX, 16, 300); drop(bossX - 10, 18, 100); drop(bossX + 6, 18, 100); sndSpaceKill(); vibroGame(200);
}

static void step(float dt) {
  float mul = 1 + min(wave, 20) * 0.04f + (hard ? 0.3f : 0); sway += dt * 1.1f; waveT += dt;
  if (st == PLAY || st == CLEAR) {
    float want = ((int)keyDown(BTN_RIGHT) - (int)keyDown(BTN_LEFT)) * 92.0f; pv += (want - pv) * min(1.0f, dt * (want ? 14 : 20)); px = constrain(px + pv * dt, 0.0f, 119.0f);
    reload -= dt; if (keyDown(BTN_A) && reload <= 0) {
      reload = rapT > 0 ? 0.11f : 0.24f; int k = dblT > 0 ? 2 : 1; for (int i = 0; i < k; i++) for (Shot& s : sh) if (!s.on) { s = {k == 2 ? px + 1 + i * 6 : px + 4, PY - 2.0f, 0, -135, true}; break; } sndSpaceShoot();
    }
  }
  dblT = max(0.0f, dblT - dt); rapT = max(0.0f, rapT - dt); shdT = max(0.0f, shdT - dt); safeT = max(0.0f, safeT - dt); bossHit = max(0.0f, bossHit - dt);
  int alive = 0, total = 0; for (En& e : en) total += e.s != NONE; float diveP = (total <= 3 ? 0.9f : 0.45f) * mul / max(1, total) * dt * 100000;      // що менше лишилось, то сміливіші
  for (En& e : en) if (e.s) {
    alive++; e.hit = max(0.0f, e.hit - dt); e.t += dt;
    if (e.s == ENTER) { float k = constrain(e.t * 0.95f, 0.0f, 1.0f), q = 1 - k, cx = e.x0 < 0 ? 118 : 2, cy = 50; e.x = q * q * e.x0 + 2 * q * k * cx + k * k * slotX(e); e.y = q * q * e.y0 + 2 * q * k * cy * 0.7f + k * k * e.sy; if (k >= 1) { e.s = SLOT; e.t = random(100) / 100.0f; } }
    else if (e.s == SLOT) {
      e.x = slotX(e); e.y = e.sy + sinf(sway * 2 + e.sx * 0.1f) * 1.2f;
      if (st == PLAY && waveT > 3) { if (random(100000) < diveP * (e.type == 1 ? 1.4f : 1)) { e.s = DIVE; e.t = 0; e.x0 = e.x; } else if (e.type != 0 && random(100000) < 7000 * mul * dt) enemyShot(e.x + 4, e.y + 6, 0, 34 * mul); }
    }
    else if (e.s == DIVE) {
      e.y += (24 + e.t * 16) * mul * dt; float to = px - e.x0; e.x0 += constrain(to, -26.0f, 26.0f) * dt * 0.8f; e.x = constrain(e.x0 + sinf(e.t * 4) * 10, 0.0f, 120.0f);
      if (e.y < 36 && random(100000) < 45000 * dt) enemyShot(e.x + 4, e.y + 6, constrain((px - e.x) * 0.25f, -12.0f, 12.0f), 38 * mul);
      if (e.y > 64) { e.s = BACK; e.y = -8; e.t = 0; }
    }
    else { e.x += (slotX(e) - e.x) * min(1.0f, dt * 4); e.y += (e.sy - e.y) * min(1.0f, dt * 3); if (fabsf(e.y - e.sy) < 0.6f) e.s = SLOT; }
    if (st == PLAY && e.y + 5 > PY && e.y < PY + 6 && e.x + 7 > px && e.x < px + 8 && safeT <= 0) { kill(e); hurtPlayer(); }
  }
  if (boss) {
    alive++; bossT += dt; bossX = 64 + sinf(bossT * 0.9f * mul) * 44;
    if (st == PLAY && bossT > 1.4f && (bossFire -= dt) <= 0) { static int n = 0; bossFire = (bossHp < bossMax / 2 ? 0.75f : 1.15f) / mul; if (n++ & 1) for (int i = -1; i < 2; i++) enemyShot(bossX, 25, i * 15, 34 * mul); else enemyShot(bossX, 25, constrain((px + 4 - bossX) * 0.7f, -45.0f, 45.0f), 40 * mul); }
    if (bossHp <= 0) { bossDead(); alive--; }
  }
  if (!boss && ufoX < -20) { if (st == PLAY && (ufoT -= dt) <= 0) ufoX = -14; } else if (ufoX > -20) { ufoX += 34 * dt; if (ufoX > 130) { ufoX = -30; ufoT = random(120, 220) / 10.0f; } }
  for (Shot& s : sh) if (s.on) {
    float y1 = s.y; s.y += s.vy * dt; if (s.y < 6) { s.on = false; if (random(3) == 0) combo = max(0, combo - 1); continue; }
    for (En& e : en) if (e.s && s.on && s.x >= e.x - 1 && s.x <= e.x + 8 && y1 >= e.y && s.y <= e.y + 6) { s.on = false; if (--e.hp) { e.hit = 0.12f; gBurst(s.x, e.y + 6, 3, 25, 0.25f); buzTone(500, 8); } else kill(e); }
    if (s.on && boss && bossT > 1 && fabsf(s.x - bossX) < 15 && s.y <= 25 && y1 >= 10) { s.on = false; bossHp--; bossHit = 0.1f; score += 5; gBurst(s.x, 25, 3, 30, 0.25f); buzTone(420, 8); }
    if (s.on && ufoX > -14 && s.x >= ufoX && s.x <= ufoX + 12 && s.y <= 13) { s.on = false; addScore(ufoX + 6, 14, 50); gBurst(ufoX + 6, 10, 16, 55, 0.6f); drop(ufoX, 10, 100); ufoX = -30; ufoT = 20; sndSpaceKill(); }
  }
  for (Shot& b : eb) if (b.on) { b.x += b.vx * dt; b.y += b.vy * dt; if (b.y > 64 || b.x < 0 || b.x > 127) b.on = false; else if (st == PLAY && b.y > PY && b.x >= px && b.x <= px + 8) { b.on = false; hurtPlayer(); } }
  for (Cap& c : cap) if (c.on) { c.y += 20 * dt; if (st == PLAY && c.y + 7 > PY && c.x + 8 > px && c.x < px + 9) { c.on = false; take(c.u); } else if (c.y > 64) c.on = false; }
  if (st == PLAY && !alive) { st = CLEAR; waveT = 0; saveBest(); sndSpaceLevel(); }
  if (st == CLEAR && waveT > 1.9f) { wave++; st = PLAY; startWave(); }
  if (st == DYING && waveT > 1.3f) { if (lives <= 0) { saveBest(); st = OVER; } else { st = PLAY; px = 60; pv = 0; safeT = 2.2f; } }
}

// ── Малювання ───────────────────────────────────────────────────────────────
static void stars(float dt, float v) {
  static bool ok = false; if (!ok) { ok = true; for (int i = 0; i < NST; i++) { sx_[i] = random(128); sy_[i] = random(64); } }
  for (int i = 0; i < NST; i++) { int k = i % 3 + 1; sy_[i] += k * 7 * v * dt; if (sy_[i] > 63) { sy_[i] = 0; sx_[i] = random(128); } u8g2.drawVLine((int)sx_[i], (int)sy_[i], v > 3 ? k * 3 : k == 3 ? 2 : 1); }
}
static void alien(int x, int y, int type, int f) { for (int r = 0; r < 6; r++) for (int c = 0; c < 8; c++) if (PIC[type][f][r][c] == '#' && x + c >= 0 && y + r >= 0) u8g2.drawPixel(x + c, y + r); }
static void ship(int x, int y) {
  u8g2.drawVLine(x + 4, y, 7); u8g2.drawBox(x + 3, y + 2, 3, 4); u8g2.drawBox(x + 1, y + 4, 7, 2); u8g2.drawVLine(x, y + 3, 4); u8g2.drawVLine(x + 8, y + 3, 4);
  int f = random(1, 4); if (y + 7 < 64) u8g2.drawVLine(x + 4, y + 7, min(f, 63 - y - 6));
}
static void icon(int x, int y, Up u) {
  u8g2.setDrawColor(0); u8g2.drawBox(x, y, 9, 8); u8g2.setDrawColor(1); u8g2.drawRFrame(x, y, 9, 8, 1);
  switch (u) {
    case U_DOUBLE: u8g2.drawVLine(x + 3, y + 2, 4); u8g2.drawVLine(x + 5, y + 2, 4); break; case U_RAPID: for (int i = 0; i < 3; i++) { u8g2.drawPixel(x + 3 + i % 2, y + 2 + i); u8g2.drawPixel(x + 5 + i % 2, y + 2 + i); } u8g2.drawHLine(x + 3, y + 5, 3); break;
    case U_SHIELD: u8g2.drawHLine(x + 2, y + 2, 5); u8g2.drawBox(x + 3, y + 3, 3, 2); u8g2.drawPixel(x + 4, y + 5); break; case U_BOMB: u8g2.drawBox(x + 3, y + 3, 3, 3); u8g2.drawPixel(x + 6, y + 2); break;
    default: u8g2.drawVLine(x + 4, y + 2, 4); u8g2.drawHLine(x + 2, y + 4, 5); break;
  }
}
static void draw(float dt) {
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); warp += ((st == CLEAR ? 9.0f : 1.0f) - warp) * min(1.0f, dt * 4); stars(dt, warp);
  int f = (int)(sway * 2.5f) & 1;
  for (En& e : en) if (e.s && !(e.hit > 0 && (millis() / 30) & 1)) alien((int)roundf(e.x), (int)roundf(e.y), e.type, f);
  if (ufoX > -14) { int x = (int)ufoX; u8g2.drawHLine(x + 3, 9, 6); u8g2.drawBox(x + 1, 10, 10, 2); u8g2.drawHLine(x + 3, 12, 6); u8g2.setDrawColor(0); for (int i = 0; i < 3; i++) u8g2.drawPixel(x + 2 + (i * 3 + (int)(millis() / 90)) % 8, 11); u8g2.setDrawColor(1); }
  if (boss) {
    int x = (int)roundf(bossX), y = 10 + (int)(-24 * (1 - easeOutCubic(min(1.0f, bossT)))), lx = constrain((int)((px + 4 - bossX) / 20), -2, 2); if (bossHit > 0) x += random(-1, 2);
    u8g2.drawRBox(x - 14, y + 2, 29, 10, 3); u8g2.drawBox(x - 8, y, 17, 14); u8g2.drawBox(x - 13, y + 11, 4, f ? 5 : 3); u8g2.drawBox(x + 10, y + 11, 4, f ? 3 : 5); u8g2.setDrawColor(0);
    u8g2.drawBox(x - 9, y + 4, 6, 4); u8g2.drawBox(x + 4, y + 4, 6, 4); if (bossHp < bossMax / 2) { u8g2.drawLine(x - 9, y + 2, x - 4, y + 4); u8g2.drawLine(x + 9, y + 2, x + 4, y + 4); } u8g2.drawBox(x - 4, y + 10, 9, bossFire < 0.25f ? 3 : 1); u8g2.setDrawColor(1); u8g2.drawBox(x - 7 + lx, y + 5, 2, 2); u8g2.drawBox(x + 6 + lx, y + 5, 2, 2);
  }
  for (Shot& s : sh) if (s.on) u8g2.drawVLine((int)s.x, (int)s.y, 4);
  for (Shot& b : eb) if (b.on) { u8g2.drawVLine((int)b.x, (int)b.y, 2); u8g2.drawPixel((int)b.x + ((millis() / 60) & 1 ? 1 : -1), (int)b.y + 1); }
  for (Cap& c : cap) if (c.on) icon((int)c.x, (int)c.y, c.u);
  if (st != DYING && !(safeT > 0 && (millis() / 70) & 1)) { int x = (int)roundf(px); ship(x, PY); if (shdT > 0 && (shdT > 3 || (millis() / 100) & 1)) u8g2.drawCircle(x + 4, PY + 4, 7, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT); }
  gFxDraw(dt);
  // верхній рядок: очки, множник або здоров'я боса, життя
  char b[16]; u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 128, 7); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "%lu", (unsigned long)score); u8g2.drawStr(1, 6, b);
  if (boss) { u8g2.drawFrame(40, 1, 48, 5); u8g2.drawBox(41, 2, max(0, bossHp * 46 / bossMax), 3); }
  else { int m = min(combo / 8, 4); if (m) snprintf(b, sizeof b, "x%d.%d", 1 + m / 2, m & 1 ? 5 : 0); else snprintf(b, sizeof b, "wave %d", wave + 1); uiCenterStr(6, b); }
  for (int i = 0; i < min(lives, 5); i++) { int x = 122 - i * 7; u8g2.drawPixel(x + 2, 1); u8g2.drawHLine(x + 1, 2, 3); u8g2.drawBox(x, 3, 5, 2); }
  if (st == CLEAR || (st == PLAY && waveT < 1.6f && !(st == PLAY && wave == 0 && waveT > 1.3f))) {
    float t = waveT, k = t < 0.3f ? easeOutBack(t / 0.3f) : t > 1.3f ? max(0.0f, 1 - (t - 1.3f) * 4) : 1; int x = 64 + (int)((1 - k) * (st == CLEAR ? -130 : 130)); char m[20];
    if (st == CLEAR) strcpy(m, "WAVE CLEAR!"); else if (boss) strcpy(m, "BOSS!"); else snprintf(m, sizeof m, "WAVE %d", wave + 1);
    if (k > 0.05f && x > 0 && x < 128) { u8g2.setFont(u8g2_font_7x13B_tf); int w = u8g2.getStrWidth(m); u8g2.setDrawColor(0); u8g2.drawBox(max(0, x - w / 2 - 2), 33, min(w + 4, 128), 13); u8g2.setDrawColor(1); u8g2.drawStr(x - w / 2, 44, m); }
  }
  if (flash > 0) { flash -= dt; u8g2.setDrawColor(2); u8g2.drawBox(0, 0, 128, 64); u8g2.setDrawColor(1); }
}
static void led() {                                                     // колір — за життями, пульс частішає на останньому
#if CFG_USE_NEOPIXEL
  static uint32_t t = 0; if (!ledEnabled || ledFlashUpdate() || millis() - t < 30) return; t = millis();
  float p = 0.5f + 0.5f * sinf(t / (lives > 1 ? 700.0f : 170.0f)); uint16_t h = lives >= 3 ? 36000 + (t * 3) % 16000 : lives == 2 ? 7000 : 0;
  strip.setBrightness(ledBrightness); strip.setPixelColor(0, strip.gamma32(strip.ColorHSV(h, 250, 35 + p * 195))); strip.show();
#endif
}
static void titleBack(float t, float dt) {
  stars(dt, 1.6f); int f = (int)(t * 3) & 1;
  for (int i = 0; i < 7; i++) alien((int)(4 + i * 18 + sinf(t * 1.2f) * 4), 30 + (i & 1) * 2 + (int)(sinf(t * 2 + i) * 2) + (i > 1 && i < 5 ? 60 : 8), i % 3, f);
  ship(59 + (int)(sinf(t * 0.8f) * 50), 50);
}
static void leave() { saveBest(); st = TITLE; currentMode = MODE_GAMES; }

void run() {
  if (!bestOk) { best = gBestLoad(HS_ADDR, HS_MAGIC); if (!best && EEPROM.read(70) == 0xA7) best = EEPROM.read(71) | EEPROM.read(72) << 8; bestOk = true; }   // рекорд старих версій
  float dt = gDt(); led();
  if (gPaused()) { GAct a = gPauseRun(); if (a == G_RESTART) newGame(); else if (a == G_EXIT) leave(); return; }
  if (st == TITLE) {
    if (keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT)) { hard = !hard; audioEvent(SND_NAV); }
    GAct a = gTitle("SPACE", hard ? "< Hard, score x2 >" : "< Normal >", best, titleBack); if (a == G_PLAY) newGame(); else if (a == G_EXIT) currentMode = MODE_GAMES; return;
  }
  if (st == OVER) { GAct a = gOver("GAME OVER", score, best, record); if (a == G_RESTART) newGame(); else if (a == G_EXIT) { st = TITLE; keyConsumeAll(); } return; }
  if (keyPressed(BTN_B)) { draw(0); saveBest(); gPauseOpen(); return; }
  step(dt); draw(dt); gPresent(dt);
}
} // namespace Space

// ── Точки входу для системи ─────────────────────────────────
void gameSpaceInit() {}
void gameSpaceReset() { Space::st = Space::TITLE; }
void gameSpaceRun() { Space::run(); }
