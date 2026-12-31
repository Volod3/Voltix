// GameOS — інструменти для заліза: ТВ-вимикач, LED, стрічка WS2812, серво, GPIO, ефір 2.4 ГГц, мелодії
// ──────────────────────────────────────────────────────────────────────────────
// Правило безпеки: чіпаємо лише піни з таблиці PINS. На Ultra це п'ять вільних контактів EXP — решта
// зайнята кнопками, екраном, диском і Pro Micro, і зайвий сигнал там міг би спалити пін.
#include "../voltix.h"
#include "../system/net.h"
#include "wiring.h"
#include "../WORLD_IR_CODES.h"
#include "melodies.h"
#include "driver/ledc.h"
#if CFG_USE_NRF24
#include <RF24.h>
#endif

extern uint8_t extraPin, servoGpio, builtinPin, irPin;
extern bool irD2Locked, userLedLocked;
extern uint8_t d2EffectGlobal;
extern int ledColorIndex; extern const char* ledColorNames[]; extern const int ledColorCount;
uint32_t ledFx(int idx, uint32_t now);
void saveSettings();
void irTxBegin(uint32_t hz); void irTxEnd(); void irMark(uint32_t us); void irSpace(uint32_t us);
// Позичити пін у звуку на час роботи інструмента; якщо там буззер — сказати, чому тихо
static uint8_t ownPin = 255;
static void own(uint8_t p) { if (p == ownPin) return; if (ownPin != 255) audioLend(ownPin, false); ownPin = p; if (p == 255) return; audioStop(); audioLend(p, true); if (audioPinLent()) uiToast("Buzzer is on this pin", ICON_SPEAKER, 1600); }

ToolMode toolMode = TOOL_MENU;
static uint32_t openT = 0;                       // коли відкрили інструмент (для анімацій появи)

struct PinInfo { uint8_t gpio; const char* name; const char* use; bool adc; };
static const PinInfo PINS[] = {
#if defined(BOARD_ULTRA)
  {PIN_EXP1, "EXP1", "mic", true}, {PIN_EXP2, "EXP2", "sound", false}, {PIN_EXP3, "EXP3", "IR in", false},
  {PIN_EXP4, "EXP4", "servo, LEDs", false}, {PIN_EXP5, "EXP5", "free", false},
#else
  {5, "D5", "buzzer", false}, {2, "D2", "servo, LEDs", false}, {15, "D15", "AUX", false}, {36, "D36", "mic, input", true},
#if CFG_USE_NRF24
  // місце під nRF24: без модуля це звичайні вільні піни
  {PIN_NRF_CE, "CE", "nRF slot", false}, {PIN_NRF_CSN, "CSN", "nRF slot", false}, {18, "SCK", "nRF slot", false}, {19, "MISO", "nRF slot", false}, {23, "MOSI", "nRF slot", false},
#endif
#endif
};
#if CFG_USE_NRF24
extern bool nrfPresent; static int pinCount() { return sizeof PINS / sizeof PINS[0] - (nrfPresent ? 5 : 0); }
#define PIN_N pinCount()
#else
static const int PIN_N = sizeof PINS / sizeof PINS[0];
#endif
static const char* pinName(uint8_t g) { for (const PinInfo& p : PINS) if (p.gpio == g) return p.name; static char b[8]; snprintf(b, sizeof b, "D%u", g); return b; }

static void footer(const char* l, const char* r = "B: back") { u8g2.setDrawColor(1); u8g2.drawHLine(0, 55, 128); uiFooter(l, r); }
static void small(int x, int y, const char* s) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x, y, s); }
static void smallR(int x, int y, const char* s) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x - u8g2.getStrWidth(s), y, s); }

// ── ШІМ на вільному піні: серво і GPIO (ніколи не працюють разом) ────────────
// Канал і таймер 1 окремі від ІЧ (0) і звуку (3), тож частота ні на що не впливає.
static uint8_t pwmPin = 255; static uint32_t pwmHz = 0;
#if defined(BOARD_ULTRA)
static const int PWM_BITS = 14;                  // на S3 більше не буває
#else
static const int PWM_BITS = 16;
#endif
static void pwmOff() {
  if (pwmPin == 255) return;
  ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
  pinMode(pwmPin, INPUT); pwmPin = 255;
}
static void pwmSet(uint8_t pin, uint32_t hz, float duty) {
  int bits = hz <= 100 ? PWM_BITS : 10;
  if (pwmPin != pin || pwmHz != hz) {
    pwmOff();
    ledc_timer_config_t t = {}; t.speed_mode = LEDC_LOW_SPEED_MODE; t.timer_num = LEDC_TIMER_1;
    t.duty_resolution = (ledc_timer_bit_t)bits; t.freq_hz = hz; t.clk_cfg = LEDC_AUTO_CLK;
    ledc_channel_config_t c = {}; c.speed_mode = LEDC_LOW_SPEED_MODE; c.channel = LEDC_CHANNEL_1; c.timer_sel = LEDC_TIMER_1; c.gpio_num = pin;
    if (ledc_timer_config(&t) != ESP_OK || ledc_channel_config(&c) != ESP_OK) return;
    pwmPin = pin; pwmHz = hz;
  }
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, (uint32_t)(duty * (1 << bits)));
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

// ═══════════ TV-B-Gone ═══════════════════════════════════════════════════════
// Коди шле окрема задача: один код триває до 0.2 с, і раніше на цей час завмирав екран.
static volatile bool tvOn = false, tvIdle = true, tvDone = false; static volatile int tvI = 0;
static int tvRegion = 0; static float tvBar = 0; static uint32_t tvT0 = 0, tvDoneT = 0; static int tvI0 = 0;
static const char* const REGION[] = {"World", "Europe", "America"};
static int tvTotal() { return tvRegion == 0 ? num_EUcodes + num_NAcodes : tvRegion == 1 ? num_EUcodes : num_NAcodes; }
static const IrCode* tvCode(int i) { return tvRegion == 2 ? NApowerCodes[i] : i < num_EUcodes ? EUpowerCodes[i] : NApowerCodes[i - num_EUcodes]; }

static void tvSend(const IrCode* c) {
  const uint8_t* p = (const uint8_t*)c->codes; int left = 0; uint8_t cur = 0;
  irTxBegin(c->timer_val ? 2000000UL / (c->timer_val + 1u) : 38000);
  for (int k = 0; k < c->numpairs; k++) {
    int idx = 0;
    for (int b = 0; b < c->bitcompression; b++) { if (!left) { cur = *p++; left = 8; } left--; idx = idx << 1 | (cur >> left & 1); }
    irMark(c->times[idx * 2] * 10UL); irSpace(c->times[idx * 2 + 1] * 10UL);
  }
  irTxEnd();
}
static void tvStep() {
  int i = tvI; if (i >= tvTotal()) { tvOn = false; tvDone = true; return; }
  tvSend(tvCode(i)); tvI = i + 1;
}
#if !defined(GAMEOS_EMU)
static TaskHandle_t tvTask = nullptr;
static void tvLoop(void*) {
  for (;;) {
    while (tvOn) { tvIdle = false; tvStep(); vTaskDelay(pdMS_TO_TICKS(40)); }
    tvIdle = true; ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  }
}
#endif
static void tvGo(bool on) {
  if (on == tvOn) return;
  if (on) { tvDone = false; tvT0 = millis(); tvI0 = tvI; }
  tvOn = on;
#if !defined(GAMEOS_EMU)
  if (on) { if (!tvTask) xTaskCreatePinnedToCore(tvLoop, "tvbgone", 2560, nullptr, 3, &tvTask, 0); if (tvTask) xTaskNotifyGive(tvTask); else tvOn = false; }
  else for (int i = 0; i < 80 && !tvIdle; i++) delay(5);           // дочекатись кінця поточного коду
#endif
}
static bool tvRun() {
#if defined(GAMEOS_EMU)
  if (tvOn) tvStep();
#endif
  uint32_t now = millis(); int total = tvTotal();
  if (tvDone) { tvDone = false; tvI = 0; tvDoneT = now; audioEvent(SND_SUCCESS); }
  if (keyPressed(BTN_B)) { tvGo(false); audioEvent(SND_BACK); return false; }
  if (keyPressed(BTN_A)) { tvGo(!tvOn); if (tvOn) tvDoneT = 0; audioEvent(tvOn ? SND_SELECT : SND_BACK); }
  int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT);
  if (d && !tvOn) { tvRegion = (tvRegion + d + 3) % 3; tvI = 0; tvDoneT = 0; total = tvTotal(); audioEvent(SND_NAV); }
#if !defined(BOARD_ULTRA)
  if (keyPressed(BTN_UP) && !tvOn) { static const uint8_t P[] = {33, 2, 5}; int k = 0; while (k < 3 && P[k] != irPin) k++; irPin = P[(k + 1) % 3]; saveSettings(); audioEvent(SND_NAV); }
#endif
  if (tvOn) ledEffectCyan();
  animTo(tvBar, total ? (float)tvI / total : 0, 0.25f);

  u8g2.clearBuffer(); uiHeader("TV-B-Gone");
  const int tx = 5, ty = 16, tw = 38, th = 25;
  u8g2.drawRFrame(tx, ty, tw, th, 3); u8g2.drawHLine(tx + 9, ty + th + 2, 20); u8g2.drawVLine(tx + 14, ty + th, 2); u8g2.drawVLine(tx + 23, ty + th, 2);
  int cx = tx + tw / 2, cy = ty + th / 2;
  if (tvOn) {                                                       // «шум» на екрані телевізора
    for (int y = ty + 3; y < ty + th - 2; y++) { uint32_t r = (y * 2654435761u) ^ (now / 45 * 40503u); r ^= r >> 13; r *= 2654435761u; for (int x = 0; x < tw - 8; x++) if (r >> (x & 31) & 1 && (x + y) & 1) u8g2.drawPixel(tx + 4 + x, y); }
    u8g2.setClipWindow(46, 12, 76, 45);
    for (int k = 0; k < 3; k++) { int r = 5 + (int)((now / 18 + k * 9) % 27); u8g2.drawCircle(80, cy, r, U8G2_DRAW_UPPER_LEFT); u8g2.drawCircle(80, cy, r, U8G2_DRAW_LOWER_LEFT); }
    u8g2.setMaxClipWindow();
  } else if (tvDoneT && now - tvDoneT < 700) {                       // як гасне кінескоп: смужка → крапка
    float k = (now - tvDoneT) / 700.0f; int w = (int)((tw - 10) * (1 - easeOutCubic(k))), h = k < 0.35f ? (int)((th - 6) * (1 - k / 0.35f)) : 1;
    u8g2.drawBox(cx - w / 2, cy - h / 2, w + 1, max(1, h));
  } else if (tvDoneT) { u8g2.setFont(UI_FONT); u8g2.drawStr(cx - 8, cy + 4, "OFF"); }
  else { u8g2.drawCircle(cx, cy, 6); u8g2.setDrawColor(0); u8g2.drawBox(cx - 2, cy - 8, 5, 6); u8g2.setDrawColor(1); u8g2.drawVLine(cx, cy - 8, 7); }

  u8g2.setFont(UI_FONT); uiDrawUTF8(80, 23, tvOn ? "Sending" : tvDoneT ? "Done!" : tvI ? "Paused" : "Ready");
  char b[24]; snprintf(b, sizeof b, "%d of %d", (int)tvI, total); small(80, 32, b);
  if (tvOn && tvI - tvI0 > 3) { int s = (int)((now - tvT0) / 1000.0f / (tvI - tvI0) * (total - tvI)); snprintf(b, sizeof b, "%d:%02d left", s / 60, s % 60); } else snprintf(b, sizeof b, "%s", REGION[tvRegion]);
  small(80, 40, b);
  uiBar(4, 47, 120, 6, tvBar);
#if defined(BOARD_ULTRA)
  footer(tvOn ? "A: pause" : "A: start  </>: region");
#else
  if (tvOn) footer("A: pause"); else { snprintf(b, sizeof b, "A: start </> ^: D%u", irPin); footer(b); }
#endif
  u8g2.sendBuffer();
  return true;
}

// ═══════════ RGB LED ═════════════════════════════════════════════════════════
static float nameX = 0;                           // назва ефекту «в'їжджає» з боку, куди гортають
static bool ledRun() {
  uint32_t now = millis();
  int d = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT), v = keyRepeat(BTN_UP) - keyRepeat(BTN_DOWN);
  if (d) { ledColorIndex = (ledColorIndex + d + ledColorCount) % ledColorCount; userLedLocked = true; ledEnabled = true; nameX = d * 60; saveSettings(); audioEvent(SND_NAV); }
  if (v) { ledBrightness = constrain((int)ledBrightness + v * 13, 5, 255); saveSettings(); }
  static bool held = false;
  if (builtinPin < 40 && keyDown(BTN_A) && keyHeldMs(BTN_A) > 600 && !held) {      // лише перша плата: окремий світлодіод D2
    static const char* const D2[] = {"D2: off", "D2: on", "D2: breathe", "D2: blink", "D2: pulse", "D2: SOS", "D2: heart", "D2: fade"};
    held = true; d2EffectGlobal = (d2EffectGlobal + 1) % 8; uiToast(D2[d2EffectGlobal]); audioEvent(SND_SELECT); saveSettings();
  }
  if (keyReleased(BTN_A)) { if (!held && keyTapped(BTN_A, 600)) { ledEnabled = !ledEnabled; saveSettings(); audioEvent(ledEnabled ? SND_TOGGLE_ON : SND_TOGGLE_OFF); } held = false; }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }

  uint32_t c = ledEnabled ? ledFx(ledColorIndex, now) : 0;
#if CFG_USE_NEOPIXEL
  strip.setBrightness(ledBrightness); strip.setPixelColor(0, c); strip.show();
#endif
  static float rgb[3]; for (int i = 0; i < 3; i++) animTo(rgb[i], (c >> (16 - 8 * i) & 255) / 255.0f, 0.5f);
  float lum = max(rgb[0], max(rgb[1], rgb[2])); animTo(nameX, 0, 0.3f);

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_7x13B_tf); const char* n = ledColorNames[ledColorIndex % ledColorCount];
  u8g2.drawStr(40 + (int)nameX, 27, n);
  u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 38, 44); u8g2.drawBox(104, 12, 24, 30); u8g2.setDrawColor(1);
  uiHeader("RGB LED");
  // лампа: промені й заливка дихають разом зі справжнім світлодіодом
  u8g2.drawCircle(19, 28, 8); if (lum > 0.03f) u8g2.drawDisc(19, 28, 1 + (int)(lum * 5));
  for (int k = 0; k < 8; k++) { float a = k * 0.7854f + 0.39f; float r1 = 10.5f, r2 = 10.5f + lum * 5; if (lum > 0.1f) u8g2.drawLine(19 + (int)(cosf(a) * r1), 28 + (int)(sinf(a) * r1), 19 + (int)(cosf(a) * r2), 28 + (int)(sinf(a) * r2)); }
  char b[20]; snprintf(b, sizeof b, "%d of %d", ledColorIndex + 1, ledColorCount); small(40, 36, ledEnabled ? b : "off");
  for (int i = 0; i < 3; i++) {                                      // R G B наживо
    int h = (int)(rgb[i] * 20); static const char* const L[] = {"R", "G", "B"};
    u8g2.drawFrame(107 + i * 7, 14, 5, 22); u8g2.drawBox(107 + i * 7, 35 - h, 5, h); small(108 + i * 7, 43, L[i]);
  }
  small(4, 51, "light"); uiSlider(30, 48, 70, ledBrightness / 255.0f); snprintf(b, sizeof b, "%d%%", ledBrightness * 100 / 255); smallR(124, 51, b);
  footer(builtinPin < 40 ? "</> ^v  A: on/off, hold: D2" : "</>: effect  ^v: light  A: on", builtinPin < 40 ? nullptr : "B");
  u8g2.sendBuffer();
  return true;
}

// ═══════════ LED-стрічка ═════════════════════════════════════════════════════
#if CFG_USE_NEOPIXEL
static const int STRIP_MAX = 60;
static Adafruit_NeoPixel* tape = nullptr;
static uint32_t px[STRIP_MAX];
static UiList stripL; static bool stripOn = true;
static const char* const SFX[] = {"Rainbow", "Fire", "Ocean", "Police", "Meteor", "Xmas", "Twinkle", "Pulse", "Lava", "Disco", "Ice", "Strobe", "Theater", "Wipe", "Bouncer", "Spectrum", "RGB test"};
static const int SFX_N = sizeof SFX / sizeof SFX[0];
static uint32_t rgbOf(int r, int g, int b) { return (uint32_t)constrain(r, 0, 255) << 16 | (uint32_t)constrain(g, 0, 255) << 8 | constrain(b, 0, 255); }
static uint32_t hsv(uint32_t h, int s = 255, int v = 255) { return Adafruit_NeoPixel::gamma32(Adafruit_NeoPixel::ColorHSV((uint16_t)h, s, constrain(v, 0, 255))); }
static uint32_t dim(uint32_t c, float k) { return rgbOf((c >> 16 & 255) * k, (c >> 8 & 255) * k, (c & 255) * k); }
static uint8_t rnd(uint32_t x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; x *= 2654435761u; return x >> 24; }

// Кожен ефект — функція часу, тож однаково біжить за будь-якої частоти кадрів
static void stripFx(int fx, int n, uint32_t t) {
  float head = fmodf(t / 45.0f, n + 8);
  for (int i = 0; i < n; i++) {
    uint32_t c = 0; float a = (float)i / max(1, n);
    switch (fx) {
      case 0: c = hsv(t * 16 + i * 65536 / max(1, n)); break;
      case 1: { int f = rnd(t / 55 * 131 + i * 17); c = rgbOf(170 + f / 3, f / 4, 0); break; }
      case 2: c = hsv(30000 + 9000 * sinf(t / 1700.0f + a * 5), 255, 110 + 100 * sinf(t / 600.0f + i * 0.8f)); break;
      case 3: { int p = t / 70 % 16; bool l = i * 2 < n; c = l && (p == 0 || p == 2) ? 0x0000FF : !l && (p == 8 || p == 10) ? 0xFF0000 : 0; break; }
      case 4: { float k = head - i; c = k < 0 || k > 7 ? 0 : dim(0xFFDC78, powf(0.6f, k)); break; }
      case 5: c = (i + t / 450) & 1 ? 0x00B400 : 0xB40000; break;
      case 6: { uint32_t s = t / 900 + rnd(i * 91) ; float k = fmodf(t / 900.0f + rnd(i * 91) / 255.0f, 1); c = rnd(s * 37 + i * 101) > 120 ? dim(hsv(rnd(i * 7 + s) * 257, 170), sinf(k * 3.1416f)) : 0; break; }
      case 7: c = hsv(43690, 255, 120 + 120 * sinf(t / 400.0f)); break;
      case 8: c = rgbOf(150 + 100 * sinf(t / 900.0f + i * 0.9f), 24 + 24 * sinf(t / 500.0f + i * 1.7f), 0); break;
      case 9: c = hsv(rnd(t / 130 * 53 + i * 29) * 257); break;
      case 10: c = rnd(t / 90 + i * 61) > 240 ? 0xC8E6FF : hsv(38000 + 3500 * sinf(t / 1500.0f + i * 0.3f), 230, 120 + 90 * sinf(t / 450.0f + i * 0.6f)); break;
      case 11: c = (t / 45) & 1 ? 0 : 0xFFFFFF; break;
      case 12: c = (i + t / 110) % 3 ? 0 : hsv(t * 12); break;
      case 13: { int cyc = t / 40 / max(1, n), pos = t / 40 % max(1, n); c = hsv((cyc + (i <= pos)) * 9000); break; }
      case 14: { float p = fabsf(fmodf(t / 35.0f, 2.0f * max(1, n - 1)) - (n - 1)); float k = 1 - fabsf(p - i) / 2.5f; c = k > 0 ? dim(hsv(t * 8), k * k) : 0; break; }
      case SFX_N - 1: { static const uint32_t C[4] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF}; c = C[t / 900 % 4]; break; }
      default: c = hsv(t * 5 + i * 65536 / max(1, n), 255, 125 + 125 * sinf(t / (220.0f + i * 28) + i)); break;
    }
    px[i] = c;
  }
}
static uint8_t stripGpio() { return PINS[vs.stripPin % PIN_N].gpio; }
static bool stripMay(int i) { const uint8_t p = PINS[i].gpio; const AudioOut o = audioOutput(); return (HAS_PSRAM || p < 34) && !(o != AUDIO_OUT_AUX && p == buzPin) && !(o != AUDIO_OUT_BUZZER && p == vs.auxPin); }      // не входи без виходу і не там, де звук
static void stripNext(int d) { for (int k = 0; k < PIN_N; k++) { vs.stripPin = (vs.stripPin % PIN_N + d + PIN_N) % PIN_N; if (stripMay(vs.stripPin)) return; } }
static void stripDrop() { if (tape) { tape->clear(); tape->show(); delete tape; tape = nullptr; } pinMode(stripGpio(), INPUT); }
static void stripPins() {                                               // узяти вибраний пін і порядок кольорів
  static const uint16_t O[3] = {NEO_GRB, NEO_RGB, NEO_BRG}; const uint8_t p = stripGpio(); own(p); irD2Locked = p == builtinPin;
  tape = new Adafruit_NeoPixel(STRIP_MAX, p, O[vs.stripOrder % 3] + NEO_KHZ800); tape->begin();
}
static void stripItem(int i, int y, bool sel, void*) {
  char b[24]; const char* v = b;
  if (i == 0) snprintf(b, sizeof b, "%u", vs.stripN); else if (i == 1) v = SFX[vs.stripFx % SFX_N]; else if (i == 2) snprintf(b, sizeof b, "%u%%", vs.stripBr); else if (i == 3) v = pinName(stripGpio()); else { static const char* const O[] = {"GRB", "RGB", "BRG"}; v = O[vs.stripOrder % 3]; }
  static const char* const N[] = {"LEDs", "Effect", "Light", "Pin", "Colors"};
  uiRowName(y, 10, N[i], 60);
  if (sel) { char q[30]; snprintf(q, sizeof q, "< %s >", v); uiRowValue(y, 10, q); } else uiRowValue(y, 10, v);
}
static void stripOpen() {
  if (!stripMay(vs.stripPin % PIN_N)) stripNext(1);
  stripPins(); stripOn = true; stripL = UiList();
}
static void stripClose() { stripDrop(); irD2Locked = false; settingsSave(); }
static bool stripRun() {
  uint32_t now = millis();
  stripL.count = 5; stripL.top = 33; stripL.rowH = 10; stripL.visible = 3; uiListInput(stripL);
  int d = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT);
  if (d) {
    if (stripL.idx == 0) { int old = vs.stripN; vs.stripN = constrain(old + d, 1, STRIP_MAX); if (vs.stripN < old) for (int i = vs.stripN; i < old; i++) tape->setPixelColor(i, 0); }
    else if (stripL.idx == 1) vs.stripFx = (vs.stripFx + d + SFX_N) % SFX_N;
    else if (stripL.idx == 2) vs.stripBr = constrain(vs.stripBr + d * 5, 5, 100);
    else { stripDrop(); if (stripL.idx == 3) stripNext(d > 0 ? 1 : -1); else vs.stripOrder = (vs.stripOrder + d + 3) % 3; stripPins(); }
    settingsSave(); audioEvent(SND_NAV);
  }
  if (keyPressed(BTN_A)) { stripOn = !stripOn; audioEvent(stripOn ? SND_TOGGLE_ON : SND_TOGGLE_OFF); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
  int n = vs.stripN; if (stripOn) stripFx(vs.stripFx % SFX_N, n, now); else memset(px, 0, sizeof px);
  static uint32_t last = 0;
  if (now - last >= 20) { last = now; float k = vs.stripBr / 100.0f; for (int i = 0; i < n; i++) tape->setPixelColor(i, dim(px[i], k)); tape->show(); }   // 60 діодів — 1.8 мс

  u8g2.clearBuffer(); uiHeader("LED strip", ICON_LED);
  { static const char* const T[] = {"red", "green", "blue", "white"}; smallR(74, 9, vs.stripFx % SFX_N == SFX_N - 1 && stripOn ? T[now / 900 % 4] : pinName(stripGpio())); }      // тест називає колір: інший на діоді — змініть «Colors»
  // кожен світлодіод — квадратик; чим яскравіший, тим більший
  int per = min(n, 20), x0 = 64 - per * 3, rows = (n + 19) / 20, y0 = 23 - rows * 3;
  for (int i = 0; i < n; i++) {
    uint32_t c = px[i]; int l = max((int)(c >> 16 & 255), max((int)(c >> 8 & 255), (int)(c & 255)));
    int x = x0 + i % 20 * 6 + 2, y = y0 + i / 20 * 6 + 2;
    if (l > 170) u8g2.drawBox(x - 2, y - 2, 5, 5); else if (l > 80) u8g2.drawBox(x - 1, y - 1, 3, 3); else if (l > 20) { u8g2.drawPixel(x, y); u8g2.drawPixel(x + 1, y); u8g2.drawPixel(x, y + 1); u8g2.drawPixel(x + 1, y + 1); } else u8g2.drawPixel(x, y);
  }
  uiListDraw(stripL, stripItem);
  u8g2.sendBuffer();
  return true;
}
#endif

// ═══════════ Серво ═══════════════════════════════════════════════════════════
static float servoA = 90, servoShown = 90; static bool servoAuto = false, servoWire = true; static uint32_t servoT = 0;
static void servoWrite(float a) { pwmSet(servoGpio, 50, (500 + a / 180 * 2000) / 20000.0f); }
static bool servoRun() {
  uint32_t now = millis();
  if (servoWire) {                                  // спершу — куди вставити сигнальний дріт
    uint8_t p[8]; int n = 0; for (int i = 0; i < PIN_N && n < 8; i++) if (HAS_PSRAM || PINS[i].gpio < 34) p[n++] = PINS[i].gpio;      // GPIO34–39 старої плати — лише входи
    const int r = wiringOne("Servo", "SG90: power it from 5 V", "PWM", p, n, servoGpio, "A: start"); if (r < 0) return false; if (r == 2) saveSettings();
    if (r == 1) { servoWire = false; own(servoGpio); irD2Locked = servoGpio == builtinPin; servoShown = 0; keyConsumeAll(); u8g2.startTransition(1); } return true;
  }
  int d = 5 * (keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT)) + keyRepeat(BTN_UP) - keyRepeat(BTN_DOWN);
  if (d) { servoAuto = false; servoA = constrain(roundf(servoA) + d, 0.0f, 180.0f); }
  static bool held = false;
  if (keyDown(BTN_A) && keyHeldMs(BTN_A) > 500 && !held) { held = true; servoAuto = !servoAuto; servoT = now - (uint32_t)(acosf(constrain(1 - servoA / 90, -1.0f, 1.0f)) * 1000); audioEvent(SND_SELECT); }
  if (keyReleased(BTN_A)) { if (!held) { servoAuto = false; servoA = 90; audioEvent(SND_SELECT); } held = false; }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
  if (servoAuto) servoA = 90 - 90 * cosf((now - servoT) / 1000.0f);  // плавно туди й назад
  servoWrite(servoA); animTo(servoShown, servoA, 0.45f);

  u8g2.clearBuffer(); uiHeader("Servo", ICON_SERVO);
  const int cx = 64, cy = 51, r = 35;
  u8g2.drawCircle(cx, cy, r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  for (int a = 0; a <= 180; a += 15) { float q = (180 - a) * 0.01745f; int in = a % 45 ? 3 : 6; u8g2.drawLine(cx + lroundf(cosf(q) * (r - in)), cy - lroundf(sinf(q) * (r - in)), cx + lroundf(cosf(q) * r), cy - lroundf(sinf(q) * r)); }
  float q = (180 - servoShown) * 0.01745f, px1 = sinf(q) * 3, py1 = cosf(q) * 3;
  int hx = cx + lroundf(cosf(q) * (r - 9)), hy = cy - lroundf(sinf(q) * (r - 9));
  u8g2.drawTriangle(cx + lroundf(px1), cy + lroundf(py1), cx - lroundf(px1), cy - lroundf(py1), hx, hy); u8g2.drawDisc(cx, cy, 4); u8g2.setDrawColor(0); u8g2.drawPixel(cx, cy); u8g2.setDrawColor(1);
  char b[16]; int deg = lroundf(servoA); snprintf(b, sizeof b, "%d", deg); u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(2, 27, b); u8g2.drawCircle(4 + u8g2.getStrWidth(b), 18, 1);
  snprintf(b, sizeof b, "%d us", 500 + deg * 2000 / 180); small(2, 35, b);
  smallR(126, 22, pinName(servoGpio)); if (servoAuto) smallR(126, 30, "auto");
  u8g2.setDrawColor(0); u8g2.drawBox(0, 56, 128, 8); u8g2.setDrawColor(1);
  footer("</>^v  A: 90, hold: auto", "B");
  u8g2.sendBuffer();
  return true;
}

// ═══════════ GPIO: вихід, ШІМ, вхід, напруга ═════════════════════════════════
enum GMode : uint8_t { G_IN, G_OUT, G_PWM, G_ADC };
static int gPin = 0; static uint8_t gMode = G_IN; static bool gHigh = false; static int gDuty = 2, gPull = 1;
static uint8_t trace[110]; static int traceN = 0;                    // 0..24 — висота лінії
static void gpioApply() {
  uint8_t p = PINS[gPin].gpio; own(p);
  if (gMode != G_PWM) pwmOff();
  if (gMode == G_OUT) { pinMode(p, OUTPUT); digitalWrite(p, gHigh); }
  else if (gMode == G_PWM) pwmSet(p, 1000, gDuty / 4.0f);
  else pinMode(p, gMode == G_ADC || !gPull ? INPUT : gPull == 1 ? INPUT_PULLUP : INPUT_PULLDOWN);
}
// Вхід без підтяжки, до якого нічого не під'єднано, ловить наводки з повітря і «шумить». Перевірка: чи йде пін за слабкою підтяжкою в обидва боки
static bool floating = false;
static void floatCheck(uint8_t p) {
  static uint32_t t = 0; if (gMode != G_IN || gPull) { floating = false; return; } if (millis() - t < 250) return; t = millis();
  if (p >= 34 && !HAS_PSRAM) { floating = false; return; }          // GPIO34–39 старої плати підтяжок не мають
  pinMode(p, INPUT_PULLUP); delayMicroseconds(30); const bool up = digitalRead(p); pinMode(p, INPUT_PULLDOWN); delayMicroseconds(30); const bool dn = digitalRead(p); pinMode(p, INPUT); floating = up && !dn;
}
static void gpioRelease() { pwmOff(); pinMode(PINS[gPin].gpio, INPUT); irD2Locked = false; }
static void gpioOpen() { gMode = G_IN; gHigh = false; gPull = 1; traceN = 0; for (int i = 0; i < PIN_N; i++) if (PINS[i].gpio == extraPin) gPin = i; irD2Locked = PINS[gPin].gpio == builtinPin; gpioApply(); }
static bool gpioRun() {
  int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT), v = keyPressed(BTN_DOWN) - keyPressed(BTN_UP);
  if (d) { gpioRelease(); gPin = (gPin + d + PIN_N) % PIN_N; gMode = G_IN; gHigh = false; traceN = 0; irD2Locked = PINS[gPin].gpio == builtinPin; gpioApply(); audioEvent(SND_NAV); }   // новий пін — завжди спершу вхід
  if (v) { int n = PINS[gPin].adc ? 4 : 3; gMode = (gMode + v + n) % n; gHigh = false; gpioApply(); audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) { if (gMode == G_OUT) gHigh = !gHigh; else if (gMode == G_PWM) gDuty = (gDuty + 1) % 5; else if (gMode == G_IN) gPull = (gPull + 1) % 3; gpioApply(); audioEvent(gMode == G_OUT && !gHigh ? SND_TOGGLE_OFF : SND_TOGGLE_ON); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }

  uint8_t p = PINS[gPin].gpio; float lvl; char val[20]; floatCheck(p);
  if (gMode == G_ADC) { static float volt = 0; animTo(volt, analogReadMilliVolts(p) / 1000.0f, 0.4f); lvl = volt / 3.3f; snprintf(val, sizeof val, "%.2f V", volt); }
  else if (gMode == G_PWM) { lvl = (millis() / 40 % 8) < (uint32_t)gDuty * 2; snprintf(val, sizeof val, "%d%%", gDuty * 25); }
  else { bool h = gMode == G_OUT ? gHigh : digitalRead(p); lvl = h; strcpy(val, floating ? "NOISE" : h ? "HIGH" : "LOW"); }
  static uint32_t tt = 0; if (millis() - tt >= 25) { tt = millis(); memmove(trace, trace + 1, sizeof trace - 1); trace[sizeof trace - 1] = (uint8_t)(constrain(lvl, 0.0f, 1.0f) * 17); if (traceN < (int)sizeof trace) traceN++; }

  u8g2.clearBuffer(); uiHeader("GPIO");
  u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(12, 24, PINS[gPin].name); int w = u8g2.getStrWidth(PINS[gPin].name);
  u8g2.drawTriangle(3, 19, 7, 15, 7, 23); u8g2.drawTriangle(20 + w, 19, 16 + w, 15, 16 + w, 23);
  char b[24]; snprintf(b, sizeof b, "GPIO %u", p); small(26 + w, 18, b); small(26 + w, 25, PINS[gPin].use);
  static const char* const M[] = {"INPUT", "OUTPUT", "PWM", "VOLTS"}; u8g2.setFont(u8g2_font_4x6_tf); int mw = u8g2.getStrWidth(M[gMode]);
  u8g2.drawRBox(122 - mw, 14, mw + 5, 9, 2); u8g2.setDrawColor(0); u8g2.drawStr(125 - mw, 21, M[gMode]); u8g2.setDrawColor(1);
  u8g2.drawRFrame(2, 28, 78, 24, 3);                                  // осцилограма, що біжить
  for (int i = 1; i < 72; i++) { int k = (int)sizeof trace - 72 + i; if (k < (int)sizeof trace - traceN) continue; int y1 = 48 - trace[k - 1], y2 = 48 - trace[k]; u8g2.drawLine(4 + i, y1, 4 + i, y2); }
  for (int x = 6; x < 78; x += 6) u8g2.drawPixel(x, 49);
  u8g2.setFont(UI_FONT); uiTextFit(85, 40, val, 42);
  if (gMode == G_IN) small(85, 50, gPull == 1 ? "pull-up" : gPull == 2 ? "pull-down" : floating ? "not wired" : "no pull");
  if (gMode == G_PWM) small(85, 50, "1 kHz");
  footer(floating ? "Empty pin: A turns pull on" : gMode == G_OUT ? "</> pin ^v mode A: switch" : gMode == G_PWM ? "</> pin ^v mode A: duty" : gMode == G_IN ? "</> pin ^v mode A: pull" : "</> pin ^v mode", "B");
  u8g2.sendBuffer();
  return true;
}

// ═══════════ Ефір 2.4 ГГц ════════════════════════════════════════════════════
// Канали Wi-Fi як гори: висота — сила сигналу, ширина — скільки місця мережа займає насправді.
#if CFG_USE_NRF24
static RF24 radio(PIN_NRF_CE, PIN_NRF_CSN);
bool nrfPresent = false;
void hwToolsBegin() { nrfPresent = radio.begin(); }
static bool airRaw = false; static float bars[42], peaks[42]; static uint32_t peakT[42];
static void rawStart() { radio.setAutoAck(false); radio.disableCRC(); radio.setDataRate(RF24_2MBPS); radio.setPALevel(RF24_PA_MIN); radio.startListening(); memset(bars, 0, sizeof bars); memset(peaks, 0, sizeof peaks); }
static void rawDraw() {
  uint32_t now = millis();
  for (int g = 0; g < 42; g++) {
    bool hit = false; for (int c = 0; c < 3; c++) { radio.setChannel(g * 3 + c); delayMicroseconds(130); hit |= radio.testRPD(); }
    if (hit) bars[g] = 1; else animTo(bars[g], 0, 0.22f);
    if (bars[g] >= peaks[g]) { peaks[g] = bars[g]; peakT[g] = now; } else if (now - peakT[g] > 600) animTo(peaks[g], 0, 0.1f);
    int h = (int)(bars[g] * 38), x = 1 + g * 3; if (h) u8g2.drawBox(x, 53 - h, 2, h); if (peaks[g] > 0.05f) u8g2.drawHLine(x, 52 - (int)(peaks[g] * 38), 2);
  }
  u8g2.drawHLine(0, 54, 128); small(1, 63, "2.40"); small(44, 63, "2.45"); smallR(127, 63, "2.52 GHz");
}
#else
void hwToolsBegin() {}
#endif
static float chH[14]; static bool airOff = false; static int airCh = 0;       // 0 — огляд, 1..13 — вибраний канал
static bool airRun() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
#if CFG_USE_NRF24
  if (nrfPresent && keyPressed(BTN_A)) { airRaw = !airRaw; if (airRaw) rawStart(); audioEvent(SND_SELECT); }
  if (airRaw && nrfPresent) { u8g2.clearBuffer(); uiHeader("Radio 2.4 GHz"); rawDraw(); u8g2.sendBuffer(); return true; }
#endif
  int d = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT); if (d) { airCh = (airCh + d + 14) % 14; audioEvent(SND_NAV); }
  if (!netScanning() && netScanAgeMs() > 2500) netScanStart();
  int n = max(0, netScanCount()); float want[14] = {0}, load[14] = {0}; int cnt[14] = {0}; const NetAP* top[14] = {nullptr};
  for (int i = 0; i < n; i++) {
    const NetAP* a = netScanResult(i); if (!a || a->channel < 1 || a->channel > 13) continue;
    float s = constrain((a->rssi + 95) / 60.0f, 0.06f, 1.0f); int c = a->channel; cnt[c]++;
    if (s > want[c]) { want[c] = s; top[c] = a; }
    for (int k = max(1, c - 4); k <= min(13, c + 4); k++) load[k] += s * s * (1 - abs(k - c) / 5.0f);
  }
  int best = 1; for (int c : {1, 6, 11}) if (load[c] < load[best] - 0.001f) best = c;
  for (int c = 1; c <= 13; c++) animTo(chH[c], want[c], 0.12f);

  u8g2.clearBuffer(); uiHeader("Wi-Fi air");
  const float X0 = 13, DX = 8.6f; int py = 53;
  for (int x = 0; x < 128; x++) {
    float h = 0; for (int c = 1; c <= 13; c++) { float q = (x - (X0 + (c - 1) * DX)) / (DX * 2.3f); q = 1 - q * q; if (q > 0) h = max(h, chH[c] * sqrtf(q)); }
    int y = 53 - (int)(h * 28);
    if (h > 0.02f) { u8g2.drawVLine(x, min(y, py), abs(py - y) + 1); for (int yy = y + 2; yy < 53; yy++) if (((x + yy) & 1) == 0 && (yy & 1)) u8g2.drawPixel(x, yy); }
    py = y;
  }
  u8g2.drawHLine(0, 54, 128);
  char b[48];
  u8g2.setFont(u8g2_font_4x6_tf);
  for (int c = 1; c <= 13; c++) { if (c % 2 == 0 && c != airCh) continue; if (airCh && c != airCh && abs(c - airCh) == 1) continue; int x = (int)(X0 + (c - 1) * DX); snprintf(b, sizeof b, "%d", c); int w = u8g2.getStrWidth(b); u8g2.drawStr(x - w / 2, 62, b); if (c == airCh) uiXorBox(x - w / 2 - 2, 55, w + 3, 9, 1); }
  if (airCh) { int x = (int)(X0 + (airCh - 1) * DX); for (int y = 22; y < 53; y += 2) u8g2.drawPixel(x, y); if (top[airCh]) snprintf(b, sizeof b, "%d net%s: %.14s %d dB", cnt[airCh], cnt[airCh] > 1 ? "s" : "", top[airCh]->ssid[0] ? top[airCh]->ssid : "hidden", top[airCh]->rssi); else snprintf(b, sizeof b, "channel %d is free", airCh); }
  else if (n) snprintf(b, sizeof b, "%d network%s  best channel: %d", n, n > 1 ? "s" : "", best); else strcpy(b, "Listening...");
  u8g2.setDrawColor(0); u8g2.drawBox(0, 12, 128, 7); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(1, 18, b, 118);
  if (netScanning()) { int k = millis() / 6 % 160; for (int i = 0; i < 6; i++) if (k - i * 2 >= 0 && k - i * 2 < 128) u8g2.drawPixel(k - i * 2, 20); }
  u8g2.sendBuffer();
  return true;
}

// ═══════════ Мелодії: ноти біжать стрічкою, як у піаніно-ролі ════════════════
struct BzN { uint16_t f, ms; }; static BzN* mel = nullptr; static int melN = 0; static const int MEL_MAX = 320;
static void melLoad(int i) { if (!mel) mel = (BzN*)malloc(sizeof(BzN) * MEL_MAX); melN = 0; if (mel) audioParseRtttl(melodies[i].rtttl, [](uint16_t f, uint16_t ms, void*) { if (melN < MEL_MAX) mel[melN++] = {f, ms}; }, nullptr); }
static int melI = 0, noteI = 0; static bool melPlay = false; static uint32_t noteT = 0; static float melBar = 0, melKick = 0;
static bool melRun() {
  uint32_t now = millis(); if (!melN) melLoad(melI); if (!melN) return false;
  int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT), v = keyRepeat(BTN_UP) - keyRepeat(BTN_DOWN);
  if (d) { melI = (melI + d + MELODY_COUNT) % MELODY_COUNT; melLoad(melI); noteI = 0; noteT = now; nameX = d * 50; audioHold(melPlay ? mel[0].f : 0, true); if (!melPlay) audioEvent(SND_NAV); }
  if (v) { buzVol = constrain((int)buzVol + v, 0, 5); saveSettings(); }
  if (keyPressed(BTN_A)) { melPlay = !melPlay; noteT = now; audioHold(melPlay ? mel[noteI].f : 0, true); }
  if (keyPressed(BTN_B)) { melPlay = false; noteI = 0; audioHold(0); audioEvent(SND_BACK); return false; }
  while (melPlay && now - noteT >= mel[noteI].ms) { noteT += mel[noteI].ms; if (++noteI >= melN) { noteI = 0; } if (mel[noteI].f) melKick = 1; audioHold(mel[noteI].f, true); }   // час додаємо, а не міряємо: темп не пливе
  animTo(nameX, 0, 0.3f); animTo(melKick, 0, 0.25f);
  animTo(melBar, (float)noteI / melN, 0.3f);

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(3 + (int)nameX, 24, melodies[melI].n); uiHeader("Melodies", ICON_MUSIC);
  char b[12]; snprintf(b, sizeof b, "%d of %d", melI + 1, MELODY_COUNT); smallR(126, 18, b);
  for (int i = 0; i < 5; i++) { int h = 1 + i; if (i < buzVol) u8g2.drawBox(106 + i * 4, 26 - h, 3, h); else u8g2.drawHLine(106 + i * 4, 25, 3); }
  const int HEAD = 30; float x = HEAD - (melPlay ? now - noteT : 0) / 11.0f; int i = noteI;
  while (i > 0 && x > 0) x -= mel[--i].ms / 11.0f;                    // що вже прозвучало — лівіше
  for (; i < melN && x < 128; i++) {
    int w = max(2, (int)(mel[i].ms / 11.0f)), xx = (int)floorf(x); x += mel[i].ms / 11.0f; if (!mel[i].f) continue;
    int y = 49 - constrain((int)(log2f(mel[i].f / 380.0f) * 7.4f), 0, 19), x1 = max(0, xx), x2 = min(127, xx + w - 1); if (x2 < x1) continue;
    if (i == noteI && melPlay) { int k = (int)(melKick * 2); u8g2.drawBox(x1, y - 1 - k, x2 - x1 + 1, 4 + k); } else if (i < noteI) { for (int q = x1; q <= x2; q += 2) u8g2.drawPixel(q, y + 1); } else u8g2.drawBox(x1, y, x2 - x1 + 1, 2);
  }
  for (int y = 29; y < 53; y += 2) u8g2.drawPixel(HEAD, y);
  u8g2.drawHLine(3, 52, 122); u8g2.drawBox(3, 51, (int)(melBar * 122), 3);
  footer(melPlay ? "A: stop  </>: song  ^v: vol" : "A: play  </>: song  ^v: vol", "B");
  u8g2.sendBuffer();
  return true;
}

// ═══════════ Вхід і вихід ════════════════════════════════════════════════════
void hwToolStart(int m) {
  toolMode = (ToolMode)m; openT = millis(); nameX = 0;
  switch (toolMode) {
    case TOOL_TV: tvI = 0; tvBar = 0; tvDoneT = 0; tvDone = false; break;
#if CFG_USE_NEOPIXEL
    case TOOL_STRIP: stripOpen(); break;
#endif
    case TOOL_SERVO: servoWire = true; servoAuto = false; break;
    case TOOL_GPIO: gpioOpen(); break;
    case TOOL_AIR: airOff = !netRadioOn(); memset(chH, 0, sizeof chH); airCh = 0; break;
    case TOOL_MELODY: melPlay = false; noteI = 0; melBar = 0; break;
    default: break;
  }
}
// Звільнити залізо: викликається і тоді, коли екран закрили не кнопкою B, а ззовні (веб, USB, сон)
void hwToolStop() {
  switch (toolMode) {
    case TOOL_TV: tvGo(false); break;
#if CFG_USE_NEOPIXEL
    case TOOL_STRIP: stripClose(); break;
#endif
    case TOOL_SERVO: pwmOff(); irD2Locked = false; break;
    case TOOL_GPIO: gpioRelease(); break;
    case TOOL_AIR: if (airOff) netSetRadio(false); break;
    case TOOL_MELODY: audioHold(0); melPlay = false; free(mel); mel = nullptr; melN = 0; break;
    default: break;
  }
  own(255); toolMode = TOOL_MENU;
}
bool hwToolRun() {
  bool on = false;
  switch (toolMode) {
    case TOOL_TV: on = tvRun(); break;
    case TOOL_LED: on = ledRun(); break;
#if CFG_USE_NEOPIXEL
    case TOOL_STRIP: on = stripRun(); break;
#endif
    case TOOL_SERVO: on = servoRun(); break;
    case TOOL_GPIO: on = gpioRun(); break;
    case TOOL_AIR: on = airRun(); break;
    case TOOL_MELODY: on = melRun(); break;
    default: break;
  }
  if (!on) hwToolStop();
  return on;
}
