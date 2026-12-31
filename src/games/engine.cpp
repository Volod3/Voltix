// GameOS — спільний рушій вбудованих ігор (опис — engine.h)
#include "engine.h"
#include "../system/mp.h"
void saveSettings();

// Звук старту один: якщо гра в перший же кадр грає свій — «клац» меню не додається (раніше звучало обидва підряд)
static bool startSnd = false; static uint16_t startN = 0;
static void startClick() { startSnd = true; startN = audioAsked(); }

float gDt() {
  if (startSnd) { startSnd = false; if (audioAsked() == startN) audioEvent(SND_SELECT); }
  static const float MUL[3] = {0.8f, 1.0f, 1.25f};
  return min(uiDt(), 0.05f) * MUL[vs.gameSpeed > 2 ? 1 : vs.gameSpeed];
}

// ── Частинки ────────────────────────────────────────────────────────────────
struct Spark { float x, y, vx, vy, life, g; };
struct Pop { float x, y, t; char s[8]; };
static Spark sp[56]; static Pop pop[5]; static float shake = 0;
void gFxClear() { for (Spark& s : sp) s.life = 0; for (Pop& p : pop) p.t = 0; shake = 0; }
void gSpark(float x, float y, float vx, float vy, float life, float g) {
  Spark* b = sp; for (Spark& s : sp) { if (s.life <= 0) { b = &s; break; } if (s.life < b->life) b = &s; }      // немає місця — замість найстарішої
  *b = {x, y, vx, vy, life, g};
}
void gBurst(float x, float y, int n, float v, float life) {
  for (int i = 0; i < n; i++) { float a = random(628) / 100.0f, k = v * random(35, 101) / 100.0f; gSpark(x, y, cosf(a) * k, sinf(a) * k, life * random(60, 101) / 100.0f); }
}
void gPop(float x, float y, const char* t) {
  Pop* b = pop; for (Pop& p : pop) if (p.t < b->t) b = &p;
  b->x = x; b->y = y; b->t = 0.8f; strlcpy(b->s, t, sizeof b->s);
}
void gFxDraw(float dt) {
  for (Spark& s : sp) if (s.life > 0) {
    s.life -= dt; s.vy += s.g * dt; s.x += s.vx * dt; s.y += s.vy * dt;
    if (s.x < 0 || s.x > 127 || s.y > 63) { s.life = 0; continue; }
    if (s.life > 0 && s.y >= 0) { u8g2.drawPixel((int)s.x, (int)s.y); if (s.life > 0.3f) u8g2.drawPixel((int)(s.x - s.vx * 0.02f), (int)(s.y - s.vy * 0.02f)); }
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  for (Pop& p : pop) if (p.t > 0) {
    p.t -= dt; p.y -= 14 * dt; int w = u8g2.getStrWidth(p.s), x = constrain((int)p.x - w / 2, 0, 127 - w), y = max(6, (int)p.y);
    if (p.t > 0.25f || ((int)(p.t * 30) & 1)) u8g2.drawStr(x, y, p.s);
  }
}
void gShake(float px) { shake = max(shake, px); }
void gPresent(float dt) {
  if (shake > 0.4f) {                                         // зсув готового кадру: вбік і вгору/вниз на 1–3 пікселі
    int dx = random(-100, 101) * shake / 100, dy = random(-100, 101) * shake / 100; uint8_t* b = u8g2.getBufferPtr();
    if (dx) for (int p = 0; p < 8; p++) { uint8_t* r = b + p * 128; if (dx > 0) { memmove(r + dx, r, 128 - dx); memset(r, 0, dx); } else { memmove(r, r - dx, 128 + dx); memset(r + 128 + dx, 0, -dx); } }
    if (dy) for (int x = 0; x < 128; x++) {
      uint64_t c = 0; for (int p = 0; p < 8; p++) c |= (uint64_t)b[p * 128 + x] << (p * 8);
      c = dy > 0 ? c << dy : c >> -dy; for (int p = 0; p < 8; p++) b[p * 128 + x] = c >> (p * 8);
    }
    shake *= powf(0.0008f, dt);
  } else shake = 0;
  u8g2.sendBuffer();
}

// ── Титульний екран ─────────────────────────────────────────────────────────
GAct gTitle(const char* name, const char* hint, uint32_t best, void (*back)(float, float)) {
  static uint32_t t0 = 0; static const char* cur = nullptr;
  if (navJustEntered() || cur != name) { cur = name; t0 = millis(); gFxClear(); }
  float dt = min(uiDt(), 0.05f), t = (millis() - t0) / 1000.0f;
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1);
  if (back) back(t, dt);
  u8g2.setFont(u8g2_font_ncenB12_tf);                         // літери назви падають по одній і хвилюються
  int w = u8g2.getStrWidth(name), x = 64 - w / 2; char c[2] = {0, 0};
  u8g2.setDrawColor(0); u8g2.drawBox(max(0, x - 3), 2, min(128, w + 6), 20); u8g2.setDrawColor(1);
  for (int i = 0; name[i]; i++) {
    float k = easeOutBack(constrain(t * 3.2f - i * 0.18f, 0.0f, 1.0f)); c[0] = name[i];
    u8g2.drawStr(x, (int)roundf(-6 + k * 23 + sinf(t * 2.4f + i * 0.6f) * 1.2f), c); x += u8g2.getStrWidth(c);
  }
  u8g2.setFont(UI_FONT);
  int by = 38 + (int)((1 - easeOutCubic(min(1.0f, t * 2))) * 30);
  uiButton(38, by, 52, 13, "Play", true, false);
  u8g2.setFont(u8g2_font_4x6_tf); char b[24];
  if (best) { snprintf(b, sizeof b, "best %lu", (unsigned long)best); u8g2.setDrawColor(0); u8g2.drawBox(63 - u8g2.getStrWidth(b) / 2, 26, u8g2.getStrWidth(b) + 3, 7); u8g2.setDrawColor(1); uiCenterStr(32, b); }
  u8g2.setDrawColor(0); u8g2.drawBox(0, 56, 128, 8); u8g2.setDrawColor(1); uiCenterFit(64, 62, hint, 126);
  gFxDraw(dt); u8g2.sendBuffer();
  if (keyPressed(BTN_A)) { startClick(); keyConsume(BTN_A); cur = nullptr; gFxClear(); u8g2.startTransition(0, 300); return G_PLAY; }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); cur = nullptr; return G_EXIT; }
  return G_NONE;
}

// ── Пауза ───────────────────────────────────────────────────────────────────
static uint8_t held[1024]; static bool pausedNow = false; static GAct pauseAct = G_NONE;
void gPauseOpen() { memcpy(held, u8g2.getBufferPtr(), 1024); pausedNow = true; pauseAct = G_NONE; uiMenuOpen(0, "Paused"); }
bool gPaused() { return pausedNow; }
void gPauseDrop() { if (!pausedNow) return; pausedNow = false; pauseAct = G_NONE; uiMenuCancel(); }
GAct gPauseRun() {
  mpKeep();
  static char vol[8]; snprintf(vol, sizeof vol, buzVol ? "%d/5" : "off", buzVol);
  const UiMenuItem M[5] = {{"Resume", nullptr}, {"Sound", vol}, {"Screenshot", nullptr}, {"Restart", nullptr}, {"Exit", nullptr}};
  memcpy(u8g2.getBufferPtr(), held, 1024); u8g2.setFontMode(1);
  if (pauseAct == G_NONE && !uiMenuActive()) uiMenuOpen(0, "Paused");      // повернулись у гру з іншого екрана
  int r = uiMenuRun(M, 5);
  if (pauseAct == G_NONE) switch (r) {
    case 0: case -2: pauseAct = G_PLAY; uiMenuClose(); break;
    case 1: buzVol = (buzVol + 1) % 6; audioSetVolume(buzVol); audioEvent(SND_NAV); saveSettings(); break;
    case 2: uiScreenshot("game", held); break;
    case 3: pauseAct = G_RESTART; uiMenuClose(); break;
    case 4: pausedNow = false; uiMenuClose(); keyConsumeAll(); return G_EXIT;
  }
  u8g2.sendBuffer();
  if (pauseAct != G_NONE && !uiMenuActive()) { pausedNow = false; GAct a = pauseAct; pauseAct = G_NONE; keyConsumeAll(); return a; }
  return G_NONE;
}

// ── Кінець гри ──────────────────────────────────────────────────────────────
GAct gOver(const char* title, uint32_t score, uint32_t best, bool record, const char* note) {
  static uint8_t back[1024]; static uint32_t t0 = 0, last = 0; static float shown = 0;
  uint32_t now = millis();
  if (!t0 || now - last > 400) { t0 = now; shown = 0; memcpy(back, u8g2.getBufferPtr(), 1024); keyConsumeAll(); }
  last = now; float t = (now - t0) / 1000.0f, dt = min(uiDt(), 0.05f);
  uint8_t* b = u8g2.getBufferPtr(); for (int i = 0; i < 1024; i++) b[i] = back[i] & ((i & 1) ? 0x55 : 0xAA);
  int y = (int)roundf(-54 + 60 * easeOutBack(min(1.0f, t * 2.2f)));
  u8g2.setDrawColor(0); u8g2.drawRBox(11, y - 1, 106, 54, 6); u8g2.setDrawColor(1); u8g2.drawRFrame(12, y, 104, 52, 5);
  u8g2.setFont(u8g2_font_ncenB10_tf); if (u8g2.getStrWidth(title) > 98) u8g2.setFont(u8g2_font_helvB08_tr); uiCenterFit(64, y + 14, title, 98);
  animTo(shown, (float)score, 0.12f); if (score - shown < 1) shown = score;                                // очки «накручуються»
  char s[24]; snprintf(s, sizeof s, "%lu", (unsigned long)shown); u8g2.setFont(u8g2_font_7x13B_tf); uiCenterStr(y + 29, s);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (note) uiCenterFit(64, y + 38, note, 98);
  else if (record && score) { if ((now / 300) & 1) uiCenterStr(y + 38, "* new record *"); if (random(9) == 0) gBurst(random(20, 108), random(10, 40), 7, 35); }
  else { snprintf(s, sizeof s, "best %lu", (unsigned long)best); uiCenterStr(y + 38, s); }
  uiCenterStr(y + 48, "A again      B menu");
  if (score && score == shown && strstr(title, "WIN") && !strstr(title, "BOT") && random(12) == 0) gBurst(random(16, 112), random(4, 26), 8, 38);      // перемога — салют
  { const int k = (now / 22) % 360, x0 = 12, y0 = y, w = 104, h = 52; u8g2.setDrawColor(0);                                                    // по рамці біжить відблиск
    for (int i = 0; i < 9; i++) { int p = (k + i * 1) % (2 * (w + h)); int px, py; if (p < w) { px = x0 + p; py = y0; } else if ((p -= w) < h) { px = x0 + w - 1; py = y0 + p; } else if ((p -= h) < w) { px = x0 + w - 1 - p; py = y0 + h - 1; } else { px = x0; py = y0 + h - 1 - (p - w); } if (py >= 0 && (i & 1)) u8g2.drawPixel(px, py); }
    u8g2.setDrawColor(1); }
  gFxDraw(dt); u8g2.sendBuffer();
  if (t > 0.6f && keyPressed(BTN_A)) { t0 = 0; keyConsume(BTN_A); startClick(); u8g2.startTransition(0, 300); return G_RESTART; }
  if (t > 0.6f && keyPressed(BTN_B)) { t0 = 0; audioEvent(SND_BACK); u8g2.startTransition(-1); return G_EXIT; }
  return G_NONE;
}

// ── Рекорди ─────────────────────────────────────────────────────────────────
uint32_t gBestLoad(int a, uint8_t m) { if (EEPROM.read(a) != m) return 0; uint32_t v = 0; for (int i = 0; i < 4; i++) v |= (uint32_t)EEPROM.read(a + 1 + i) << (8 * i); return v; }
void gBestSave(int a, uint8_t m, uint32_t v) { EEPROM.write(a, m); for (int i = 0; i < 4; i++) EEPROM.write(a + 1 + i, v >> (8 * i)); EEPROM.commit(); }

// ── Збереження ──────────────────────────────────────────────────────────────
static void savPath(char* p, size_t n, const char* name, const char* ext) { snprintf(p, n, "/games/data/%s.%s", name, ext); }
static uint32_t savSum(const uint8_t* d, size_t n) { uint32_t h = 2166136261u ^ n; while (n--) h = (h ^ *d++) * 16777619u; return h; }
bool gLoad(const char* name, void* d, size_t n) {
  char p[48]; savPath(p, sizeof p, name, "sav"); File f = LittleFS.exists(p) ? LittleFS.open(p, "r") : File(); if (!f || f.size() != n + 4) return false; uint8_t* b = (uint8_t*)malloc(n + 4); if (!b) return false;
  uint32_t h = 0; const bool ok = f.read(b, n + 4) == n + 4 && (memcpy(&h, b + n, 4), h == savSum(b, n)); if (ok) memcpy(d, b, n); free(b); return ok;
}
bool gSave(const char* name, const void* d, size_t n) {      // спершу поруч, потім на місце: вимкнули посеред запису — лишиться старе
  char p[48], t[48]; savPath(p, sizeof p, name, "sav"); savPath(t, sizeof t, name, "tmp"); LittleFS.mkdir("/games"); LittleFS.mkdir("/games/data"); File f = LittleFS.open(t, "w"); if (!f) return false;
  const uint32_t h = savSum((const uint8_t*)d, n); bool ok = f.write((const uint8_t*)d, n) == n && f.write((const uint8_t*)&h, 4) == 4; f.close(); if (ok) { LittleFS.remove(p); ok = LittleFS.rename(t, p); } if (!ok) LittleFS.remove(t); return ok;
}
float gSin(float a) {
  static float t[257]; if (t[64] == 0) for (int i = 0; i < 257; i++) t[i] = sinf(i * 6.2831853f / 256); float x = a * 40.743665f; const float f = floorf(x); const int i = (int)f & 255; x -= f; return t[i] + (t[i + 1] - t[i]) * x;
}
