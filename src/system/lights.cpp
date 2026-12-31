// Voltix — світло подій (див. lights.h)
#include "../voltix.h"
#include "lights.h"
#include "link.h"
#include "downloads.h"
#include "board.h"

#if CFG_USE_NEOPIXEL
static struct { uint8_t c[3], fx; uint16_t ms; uint32_t t; } ev;
static uint8_t from[3], sent[3]; static uint32_t fadeT = 0; static float noteK = 0; static uint8_t toneC[3]; static bool valid = false, moving = false;
static float cur[3], err[3]; static uint32_t curT = 0;      // що справді світить зараз (з дробовою частиною) і недосвічений залишок

static bool allowed() { return ledEnabled && !vs.ledCalm; }
void light(uint32_t rgb, LightFx fx, uint16_t ms) { if (!allowed()) return; ev.c[0] = rgb >> 16; ev.c[1] = rgb >> 8; ev.c[2] = rgb; ev.fx = fx; ev.ms = ms; ev.t = millis(); }
void lightsCut() { ev.ms = 0; noteK = 0; }

// Скільки події видно просто зараз: 0 — лише основа, 1 — лише подія
static float amount(uint32_t e) {
  const float t = (float)e / ev.ms;
  switch (ev.fx) {
    case LF_TWICE: { const float p = t * 2, k = p - (int)p; return k < .55f ? 1 - k * k * 1.6f : 0; }
    case LF_BEAT: { if (t < .22f) return sinf(t / .22f * 3.14159f) * .8f; if (t < .3f) return 0; const float k = (t - .3f) / .7f; return k < .16f ? k / .16f : (1 - k) * (1 - k) * 1.42f; }
    case LF_DIP: return sinf(t * 3.14159f) * .85f;
    case LF_RAINBOW: return t < .8f ? 1 : (1 - t) * 5;
    default: return t < .12f ? t / .12f : (1 - t) * (1 - t) * 1.29f;
  }
}
static void rgbOf(uint32_t c, uint8_t* o) { o[0] = c >> 16; o[1] = c >> 8; o[2] = c; }

// Усі пишуть у strip як раніше; сюди приходить готовий колір, і лише він їде на світлодіод
void StatusLed::show() {
  uint8_t* p = getPixels(); if (!p) return; const uint32_t now = millis(); uint8_t base[3] = {p[rOffset], p[gOffset], p[bOffset]}, out[3]; float c[3] = {(float)base[0], (float)base[1], (float)base[2]};
  if (fadeT) { float k = (now - fadeT) / 450.0f; k = min(k, 1.0f); if (k >= 1 || vs.ledCalm) fadeT = 0; else { k = k * k * (3 - 2 * k); for (int i = 0; i < 3; i++) c[i] = from[i] + (c[i] - from[i]) * k; } }
  if (noteK > .02f) for (int i = 0; i < 3; i++) c[i] += (toneC[i] * ledBrightness / 255.0f - c[i]) * min(1.0f, noteK);
  if (ev.ms) {
    const uint32_t e = now - ev.t;
    if (e >= ev.ms) ev.ms = 0;
    else { if (ev.fx == LF_RAINBOW) rgbOf(ColorHSV(e * 110, 255, 255), ev.c); const float a = constrain(amount(e), 0.0f, 1.0f); for (int i = 0; i < 3; i++) c[i] += (ev.c[i] * ledBrightness / 255.0f - c[i]) * a; }
  }
  // М'який хід: світло не стрибає, а доганяє потрібний колір (≈45 мс). На малій яскравості рівнів мало, тож між сусідніми воно
  // перемикається так часто, що око бачить проміжний. Ліхтарик, Морзе й додатки, що світять самі, отримують колір одразу; погасити — теж одразу
  const uint32_t dt = now - curT; const bool off = !base[0] && !base[1] && !base[2] && !ev.ms && noteK <= .02f && !fadeT, hard = !valid || off || dt > 200 || currentMode == MODE_FLASHLIGHT || ledOwned();
  if (!dt && !hard) { moving = true; return; }                      // у цю мілісекунду вже світили: наступний кадр наздожене
  const float a = hard ? 1 : 1 - expf((float)dt / -45); curT = now; moving = false;
  for (int i = 0; i < 3; i++) {
    cur[i] += (c[i] - cur[i]) * a; if (fabsf(c[i] - cur[i]) < .3f) cur[i] = c[i]; else moving = true;
    float v = cur[i]; if (!hard && dt <= 20 && v > 5) { v += err[i]; err[i] = v - floorf(v + .5f); } else if (hard || v <= 5) err[i] = 0;
    out[i] = (uint8_t)constrain((int)(v + .5f), 0, 255);
  }
  if (valid && !memcmp(out, sent, 3)) return;                      // show() просять по кілька разів за кадр, а кожна відправка заново запускає драйвер
  memcpy(sent, out, 3); valid = true; p[rOffset] = out[0]; p[gOffset] = out[1]; p[bOffset] = out[2]; Adafruit_NeoPixel::show(); p[rOffset] = base[0]; p[gOffset] = base[1]; p[bOffset] = base[2];
}
void StatusLed::begin() { valid = false; Adafruit_NeoPixel::begin(); }

// ── Настрій екрана ───────────────────────────────────────────────────────────
struct Mood { uint8_t mode, a, b, per; };
static const Mood MOODS[] = {
  {MODE_TIMER, 128, 150, 26}, {MODE_STOPWATCH, 24, 42, 22}, {MODE_WIFI, 150, 176, 18}, {MODE_TOOLS, 14, 34, 18}, {MODE_INTERNET, 122, 168, 24}, {MODE_BLUETOOTH, 162, 184, 18}, {MODE_ARDUBOY, 24, 44, 24},
  {MODE_AI, 188, 226, 26}, {MODE_RECORDER, 240, 8, 20}, {MODE_NOTES, 30, 46, 30}, {MODE_QR, 118, 140, 24}, {MODE_DICE, 6, 40, 14}, {MODE_MORSE, 88, 110, 20}, {MODE_APPS, 96, 132, 20}, {MODE_USBPC, 136, 176, 20},
  {MODE_TANKS, 50, 84, 16}, {MODE_MUSIC, 204, 250, 18}, {MODE_TERMINAL, 80, 96, 12}, {MODE_TOYS, 0, 127, 60}, {MODE_FRIENDS, 186, 218, 20}, {MODE_MYGAMES, 212, 250, 14}, {MODE_BUNKER, 244, 14, 16}, {MODE_SHAHED, 136, 200, 16}, {MODE_MARBLE, 28, 70, 20}, {MODE_NATIVE, 96, 200, 18}, {MODE_FISHING, 108, 150, 26}, {MODE_PARKOUR, 10, 40, 14},
};
static uint8_t mdA, mdB, mdPer, mdSat; static uint32_t mdT = 0;
void mood(uint8_t a, uint8_t b, uint8_t period, uint8_t sat) { mdA = a; mdB = b; mdPer = period; mdSat = sat; mdT = uiStamp(); }
uint32_t moodColor(uint32_t now) {
  Mood m = {0, 128, 170, 24}; uint8_t sat = 255;
  if (mdT && now - mdT < 400) { m = {0, mdA, mdB, mdPer}; sat = mdSat; } else { mdT = 0; for (const Mood& x : MOODS) if (x.mode == currentMode) m = x; }
  const float w = now * 6.2832f / (m.per * 100.0f), k = .5f + .5f * sinf(w * .73f + 1);
  return strip.gamma32(strip.ColorHSV((uint16_t)((m.a << 8) + (int8_t)(m.b - m.a) * 256 * k), sat, (uint8_t)(158 + 82 * sinf(w))));      // відтінок і яскравість дихають не в такт — виходить жива хвиля
}
extern uint32_t ledOwnT; bool ledOwned() { return ledOwnT && millis() - ledOwnT < 400; }

void lightsLoop() {
  static uint32_t remind = 0; static GameMode was = MODE_MENU; const uint32_t now = millis(); if (!ledEnabled) { ev.ms = 0; noteK = 0; fadeT = 0; return; }
  if (currentMode != was) { was = currentMode; memcpy(from, sent, 3); fadeT = now ? now : 1; }
  const bool game = modeIsGame();
  // Мелодія: кожна нота має свій колір — октава обходить усе коло. Поодинокі клацання меню не рахуються
  const uint16_t f = audioCurrentFreq(); bool song = false;
  if (allowed() && f > 60 && (!game || vs.gameLed)) {
#if HAS_PSRAM
    song = audioMusicOn();
#endif
    song = song || audioQueued() > 2;
  }
  if (song) { static uint16_t last = 0; rgbOf(strip.ColorHSV((uint16_t)(log2f(f / 55.0f) * 65536), 255, 255), toneC); if (f != last) { noteK = 1; last = f; } else noteK = max(.45f, noteK - uiDt() * 2.2f); } else if (noteK > 0) noteK -= uiDt() * 5;
  if (allowed() && !ev.ms && now - remind > 4500) {               // тихі нагадування: видно і з погаслим екраном
    remind = now; const PowerInfo& pi = powerInfo();
    if (linkUnread()) light(0xA020FF, LF_BEAT, 1100); else if (pi.state == PWR_BATTERY && pi.percent >= 0 && pi.percent < 8) light(0xFF0800, LF_PULSE, 500); else if (dlCount() && !game) light(0x00B0FF, LF_PULSE, 1400);
  }
  if (ev.ms || fadeT || noteK > 0 || moving) strip.show();
}
#else
void mood(uint8_t, uint8_t, uint8_t, uint8_t) {} uint32_t moodColor(uint32_t) { return 0; } bool ledOwned() { return false; }
void light(uint32_t, LightFx, uint16_t) {} void lightsCut() {} void lightsLoop() {}
#endif
