// Voltix — бібліотека інтерфейсу (див. ui.h)
#include "../voltix.h"
#include "ui.h"
#include "icons.h"
#include "settings.h"
#include "net.h"

// ══ Час кадру ═════════════════════════════════════════════════════════════════
static uint32_t frameT = 0, prevFrameT = 0;
static float dtS = 0.016f;

static const uint8_t KEYS[6] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
static bool kRaw[6], kStable[6], kPrev[6], kConsumed[6];
static uint32_t kChangeT[6], kDownT[6], kNextRep[6], kLastHold[6];
static bool kPressEdge[6], kRepEdge[6], kRelEdge[6];

static volatile uint8_t remoteMask = 0;
static uint32_t remoteUntil[6];

static int keyIdx(uint8_t pin);
void keyRemote(uint8_t pin, bool down, uint16_t ms) {
  int i = keyIdx(pin); if (i < 0) return;
  if (down) { remoteMask |= 1 << i; remoteUntil[i] = ms ? millis() + ms : 0; }
  else remoteMask &= ~(1 << i);
}
bool keyRawDown(uint8_t pin) {
  int i = keyIdx(pin);
  if (i >= 0 && (remoteMask >> i & 1)) {
    if (remoteUntil[i] && (int32_t)(millis() - remoteUntil[i]) >= 0) remoteMask &= ~(1 << i);
    else return true;
  }
  return digitalRead(pin) == LOW;
}

static int keyIdx(uint8_t pin) { for (int i = 0; i < 6; i++) if (KEYS[i] == pin) return i; return -1; }

void uiFrameBegin() {
  uint32_t now = millis();
  prevFrameT = frameT; frameT = now;
  float d = prevFrameT ? (now - prevFrameT) / 1000.0f : 0.016f;
  if (d > 0.1f) d = 0.1f;
  if (d < 0.001f) d = 0.001f;
  dtS = d;
  static const uint16_t repDelay[3] = {450, 320, 220};
  static const uint16_t repRate[3]  = {130, 85, 50};
  uint8_t rs = vs.keyRepeat > 2 ? 1 : vs.keyRepeat;
  for (int i = 0; i < 6; i++) {
    bool raw = keyRawDown(KEYS[i]);
    if (raw != kRaw[i]) { kRaw[i] = raw; kChangeT[i] = now; }
    if (now - kChangeT[i] >= 5) kStable[i] = raw;
    bool s = kStable[i];
    kPressEdge[i] = s && !kPrev[i];
    kRelEdge[i] = !s && kPrev[i];
    if (kRelEdge[i]) kLastHold[i] = now - kDownT[i];
    kRepEdge[i] = false;
    if (kPressEdge[i]) { kDownT[i] = now; kNextRep[i] = now + repDelay[rs]; kRepEdge[i] = true; }
    else if (s && (int32_t)(now - kNextRep[i]) >= 0) { kRepEdge[i] = true; kNextRep[i] = now + repRate[rs]; }
    if (!s) kConsumed[i] = false;
    if (kConsumed[i]) { kPressEdge[i] = kRepEdge[i] = false; }
    kPrev[i] = s;
  }
}

float uiDt() { return dtS; }

float animK(float k) {
  // k налаштований під 30 к/с (≈33 мс); переводимо на реальний dt
  static const float speedMul[4] = {0.6f, 1.0f, 1.6f, 100.0f};
  float m = speedMul[vs.animSpeed > 3 ? 1 : vs.animSpeed];
  float f = 1.0f - powf(1.0f - k, dtS / 0.0333f * m);
  return f > 1.0f ? 1.0f : f;
}

void animTo(float& v, float target, float k) {
  v += (target - v) * animK(k);
  if (fabsf(target - v) < 0.01f) v = target;
}

void springTo(float& v, float& vel, float target, float stiff, float damp) {
  if (vs.animSpeed == 3) { v = target; vel = 0; return; }
  float dt = dtS;
  if (vs.animSpeed == 2) dt *= 1.5f; else if (vs.animSpeed == 0) dt *= 0.7f;
  // кілька підкроків — стабільно навіть при 30 к/с
  int steps = dt > 0.02f ? 3 : 1;
  float h = dt / steps;
  for (int s = 0; s < steps; s++) {
    float a = (target - v) * stiff - vel * damp;
    vel += a * h; v += vel * h;
  }
  if (fabsf(target - v) < 0.005f && fabsf(vel) < 0.05f) { v = target; vel = 0; }
}

float easeOutCubic(float t) { t = constrain(t, 0.0f, 1.0f); float u = 1 - t; return 1 - u * u * u; }
float easeOutBack(float t) { t = constrain(t, 0.0f, 1.0f); const float c1 = 1.70158f, c3 = c1 + 1; float u = t - 1; return 1 + c3 * u * u * u + c1 * u * u; }
float easeInOutQuad(float t) { t = constrain(t, 0.0f, 1.0f); return t < 0.5f ? 2 * t * t : 1 - powf(-2 * t + 2, 2) / 2; }

void frameLimiter(bool gamePace) {
  static uint32_t last = 0;
  uint32_t target;
  if (gamePace) target = 33;
  else target = vs.fpsCap == 0 ? 33 : vs.fpsCap == 1 ? 16 : 0;
  uint32_t el = millis() - last;
  if (el < target) vTaskDelay(pdMS_TO_TICKS(target - el));
  else if (target == 0) vTaskDelay(1); // дати подихати Wi-Fi і сторожовому таймеру
  last = millis();
}

// ══ Кнопки ════════════════════════════════════════════════════════════════════
bool keyPressed(uint8_t p)  { int i = keyIdx(p); return i >= 0 && kPressEdge[i]; }
bool keyRepeat(uint8_t p)   { int i = keyIdx(p); return i >= 0 && kRepEdge[i]; }
bool keyReleased(uint8_t p) { int i = keyIdx(p); return i >= 0 && kRelEdge[i] && !kConsumed[i]; }
bool keyDown(uint8_t p)     { int i = keyIdx(p); return i >= 0 && kStable[i] && !kConsumed[i]; }
uint32_t keyHeldMs(uint8_t p) { int i = keyIdx(p); return (i >= 0 && kStable[i] && !kConsumed[i]) ? millis() - kDownT[i] : 0; }
bool keyTapped(uint8_t p, uint32_t maxMs) { int i = keyIdx(p); return i >= 0 && kRelEdge[i] && !kConsumed[i] && kLastHold[i] < maxMs; }
void keyConsume(uint8_t p)  { int i = keyIdx(p); if (i >= 0 && kStable[i]) { kConsumed[i] = true; kPressEdge[i] = kRepEdge[i] = kRelEdge[i] = false; } }
bool keyIsConsumed(uint8_t p) { int i = keyIdx(p); return i >= 0 && kConsumed[i]; }
void keyConsumeAll()        { for (int i = 0; i < 6; i++) keyConsume(KEYS[i]); }

// ══ Віджети ═══════════════════════════════════════════════════════════════════
void uiIcon(int x, int y, const uint8_t* ic) { if (ic) u8g2.drawXBM(x, y, 16, 16, ic); }

// Маленькі значки стану (рядок статусу)
static const uint8_t ST_WIFI[] PROGMEM = {0x3e, 0x41, 0x1c, 0x22, 0x08, 0x08};   // 7×6
static const uint8_t ST_BT[] PROGMEM   = {0x06, 0x0a, 0x13, 0x0e, 0x06, 0x0e, 0x13, 0x0a, 0x06}; // 5×9
static const uint8_t ST_AP[] PROGMEM   = {0x22, 0x49, 0x55, 0x49, 0x22, 0x08};   // 7×6

// Рядок статусу праворуч: [BT] [Wi-Fi] 75% [▮▮▮ ]. Повертає x лівого краю.
int uiStatus(int right) {
  u8g2.setDrawColor(1);
  int pct = getBatteryPercent();
  int bx = right - 14;
  // батарейка 12×7 + полюс
  u8g2.drawRFrame(bx, 2, 12, 7, 1);
  u8g2.drawBox(bx + 12, 4, 2, 3);
  int fw = (pct * 8 + 50) / 100;
  if (fw > 0) u8g2.drawBox(bx + 2, 4, fw, 3);
  else if ((millis() / 500) & 1) u8g2.drawVLine(bx + 5, 3, 5);   // порожня — блимає
  char b[6]; snprintf(b, sizeof b, "%d%%", pct);
  u8g2.setFont(u8g2_font_4x6_tf);
  int x = bx - 2 - u8g2.getStrWidth(b);
  u8g2.drawStr(x, 8, b);
  x -= 3;
#ifndef UI_NO_NET_STATUS
  extern bool btEnabled();
  if (netState() == NET_CONNECTED) { x -= 7; u8g2.drawXBM(x, 2, 7, 6, ST_WIFI); x -= 2; }
  else if (netApOn()) { x -= 7; u8g2.drawXBM(x, 2, 7, 6, ST_AP); x -= 2; }
  if (btEnabled()) { x -= 5; u8g2.drawXBM(x, 1, 5, 9, ST_BT); x -= 2; }
#endif
  return x;
}

void uiHeader(const char* title, const uint8_t*) {
  // без значка: лише назва, стан і тонка лінія
  u8g2.setDrawColor(1);
  u8g2.setFontMode(1);
  int sx = uiStatus(127);
  u8g2.setFont(UI_FONT);
  uiTextFit(2, 9, title, sx - 4);
  u8g2.drawHLine(0, 11, 128);
}

void uiFooter(const char* left, const char* right) {
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.setDrawColor(1);
  if (left) u8g2.drawStr(1, 63, left);
  if (right) u8g2.drawStr(127 - u8g2.getStrWidth(right), 63, right);
}

// Перемикач 17×9. Кольори беруться від поточного (у вибраному рядку — інверсні).
void uiToggle(int x, int y, bool on, float& knob) {
  if (knob < 0) knob = on ? 1 : 0;
  animTo(knob, on ? 1.0f : 0.0f, 0.4f);
  uint8_t fg = u8g2.getDrawColor(), bg = fg ? 0 : 1;
  const int w = 17, h = 9;
  int kx = x + 4 + (int)roundf(knob * (w - 9));
  if (knob > 0.5f) {
    u8g2.drawRBox(x, y, w, h, 4);
    u8g2.setDrawColor(bg); u8g2.drawDisc(kx, y + 4, 2); u8g2.setDrawColor(fg);
  } else {
    u8g2.drawRFrame(x, y, w, h, 4);
    u8g2.drawDisc(kx, y + 4, 2);
  }
}
void uiRowToggle(int y, int rowH, bool on, float& knob) { uiToggle(103, y + (rowH - 9) / 2, on, knob); }

// Назва рядка зліва і значення справа без накладання: назва обрізається «..»
int uiRowValue(int y, int rowH, const char* v, int right) {
  if (!v || !*v) return right;
  u8g2.setFont(UI_FONT);
  int w = u8g2.getUTF8Width(v);
  if (w > 60) w = 60;
  uiTextFit(right - w, y + UI_BASE(rowH), v, 60);
  return right - w;
}
void uiRowName(int y, int rowH, const char* name, int right, int x) {
  u8g2.setFont(UI_FONT);
  uiTextFit(x, y + UI_BASE(rowH), name, right - x - 4);
}

void uiBar(int x, int y, int w, int h, float frac, bool rounded) {
  frac = constrain(frac, 0.0f, 1.0f);
  int r = rounded ? (h / 2 > 3 ? 3 : h / 2) : 0;
  if (rounded && r > 0) u8g2.drawRFrame(x, y, w, h, r); else u8g2.drawFrame(x, y, w, h);
  int fw = (int)((w - 4) * frac);
  if (fw > 0) {
    if (rounded && h > 4 && fw >= 2) u8g2.drawRBox(x + 2, y + 2, fw, h - 4, (h - 4) / 2 > 2 ? 2 : (h - 4) / 2);
    else u8g2.drawBox(x + 2, y + 2, fw, h - 4);
  }
}

// Повзунок: тонка лінія + кругла ручка (ширина w)
void uiSlider(int x, int y, int w, float frac) {
  frac = constrain(frac, 0.0f, 1.0f);
  int kx = x + 2 + (int)roundf((w - 5) * frac);
  u8g2.drawHLine(x, y, w);
  u8g2.drawBox(x, y - 1, kx - x, 3);
  u8g2.drawDisc(kx, y, 2);
}

void uiScrollbar(int x, int y, int h, int first, int visible, int total) {
  if (total <= visible) return;
  for (int yy = y + 1; yy < y + h; yy += 3) u8g2.drawPixel(x + 1, yy);
  int bh = max(5, h * visible / total);
  int by = y + (h - bh) * first / max(1, total - visible);
  u8g2.drawRBox(x, by, 3, bh, 1);
}

void uiSignal(int x, int y, int rssi) {
  int bars = rssi > -55 ? 4 : rssi > -67 ? 3 : rssi > -78 ? 2 : rssi > -90 ? 1 : 0;
  for (int b = 0; b < 4; b++) {
    int bh = 2 + b * 2;
    if (b < bars) u8g2.drawBox(x + b * 3, y + 8 - bh, 2, bh);
    else u8g2.drawPixel(x + b * 3, y + 7);
  }
}

void uiSpinner(int cx, int cy, int r) {
  float a0 = millis() / 120.0f;
  for (int i = 0; i < 8; i++) {
    float a = a0 + i * 0.785f;
    int px = cx + (int)roundf(cosf(a) * r), py = cy + (int)roundf(sinf(a) * r);
    if (i > 4) u8g2.drawDisc(px, py, 1); else if (i > 1) u8g2.drawPixel(px, py);
  }
}

void uiCenterStr(int y, const char* s) { u8g2.drawUTF8((128 - u8g2.getUTF8Width(s)) / 2, y, s); }

void uiTextFit(int x, int y, const char* s, int maxW) {
  if (maxW <= 0) return;
  if (u8g2.getUTF8Width(s) <= maxW) { u8g2.drawUTF8(x, y, s); return; }
  char b[48]; strlcpy(b, s, sizeof(b));
  int dots = u8g2.getStrWidth("..");
  for (int n = strlen(b); n > 0; n--) {
    b[n] = 0;
    if ((b[n - 1] & 0xC0) == 0x80) continue; // не різати UTF-8 посередині
    if (u8g2.getUTF8Width(b) + dots <= maxW) break;
  }
  u8g2.drawUTF8(x, y, b);
  u8g2.drawStr(x + u8g2.getUTF8Width(b), y, "..");
}

// ══ Список ════════════════════════════════════════════════════════════════════
bool uiListInput(UiList& l) {
  if (l.count <= 0) return false;
  int old = l.idx;
  if (keyRepeat(BTN_UP)) { if (l.idx > 0) l.idx--; else if (l.wrap && keyPressed(BTN_UP)) l.idx = l.count - 1; }
  if (keyRepeat(BTN_DOWN)) { if (l.idx < l.count - 1) l.idx++; else if (l.wrap && keyPressed(BTN_DOWN)) l.idx = 0; }
  if (l.idx != old) { audioEvent(SND_NAV); return true; }
  return false;
}

void uiListDraw(UiList& l, void (*drawItem)(int, int, bool, void*), void* ctx) {
  if (l.count <= 0) return;
  if (l.idx >= l.count) l.idx = l.count - 1;
  if (l.idx < 0) l.idx = 0;
  int vis = l.visible;
  // прокрутка: вибраний завжди видно повністю
  float want = l.scroll;
  if (l.idx < l.scroll) want = l.idx;
  if (l.idx > l.scroll + vis - 1) want = l.idx - vis + 1;
  want = constrain(want, 0.0f, (float)max(0, l.count - vis));
  // великий стрибок (з кінця на початок) — без довгого «прокручування»
  if (fabsf(want - l.scroll) > vis) l.scroll = want + (want > l.scroll ? -1.0f : 1.0f);
  animTo(l.scroll, want, 0.4f);
  if (fabsf(l.cur - l.idx) > 2) l.cur = l.idx + (l.cur > l.idx ? 1.0f : -1.0f);
  springTo(l.cur, l.vel, (float)l.idx, 360, 26);

  bool bar = l.count > vis;
  int right = bar ? 122 : 127;          // ширина рядка (місце під смугу прокрутки)
  int areaH = vis * l.rowH;
  u8g2.setClipWindow(0, l.top, 128, min(64, l.top + areaH));
  u8g2.setFontMode(1);
  int cy = l.top + (int)roundf((l.cur - l.scroll) * l.rowH);
  u8g2.setDrawColor(1);
  u8g2.drawRBox(0, cy, right, l.rowH, 2);
  int first = max(0, (int)floorf(l.scroll));
  for (int i = first; i < l.count && i <= first + vis; i++) {
    int y = l.top + (int)roundf((i - l.scroll) * l.rowH);
    if (y >= l.top + areaH || y + l.rowH <= l.top) continue;
    bool sel = fabsf(l.cur - i) < 0.5f;
    u8g2.setDrawColor(sel ? 0 : 1);
    drawItem(i, y, sel, ctx);
    u8g2.setDrawColor(1);
  }
  u8g2.setMaxClipWindow();
  if (bar) uiScrollbar(125, l.top + 1, areaH - 2, (int)roundf(l.scroll), vis, l.count);
  // утримання A на пункті — та сама нижня панель, що й для виходу
  if (l.hold > 0.01f) uiHoldShow(l.hold, "Hold");
}

// ══ Утримання: панель знизу ═══════════════════════════════════════════════════
static float holdP = 0, holdSheet = 0;
static uint32_t holdSeenT = 0;
static const char* holdLabel = "Exit";

void uiHoldShow(float p, const char* label) { holdP = p; holdSeenT = millis(); holdLabel = label ? label : "Exit"; }

float uiHold(uint8_t pin, uint32_t ms, bool& fired) {
  fired = false;
  uint32_t h = keyHeldMs(pin);
  if (!h) return 0;
  float f = (float)h / ms;
  if (f >= 1.0f) { fired = true; keyConsume(pin); holdP = 1; holdSeenT = millis(); return 1.0f; }
  // перші 150 мс — це ще може бути звичайне натискання, панель не показуємо
  if (h > 150) uiHoldShow(f, pin == BTN_B ? "Exit" : "Hold");
  return f;
}

static void drawHoldSheet() {
  bool want = millis() - holdSeenT < 80;
  animTo(holdSheet, want ? 1.0f : 0.0f, want ? 0.45f : 0.3f);
  if (holdSheet < 0.02f) return;
  const int w = 70, h = 13, x = (128 - w) / 2;
  int y = 64 - (int)roundf(holdSheet * (h + 1));
  u8g2.setDrawColor(0); u8g2.drawRBox(x - 1, y - 1, w + 2, h + 3, 4);
  u8g2.setDrawColor(1); u8g2.drawRFrame(x, y, w, h + 2, 4);
  int fw = (int)roundf((w - 4) * constrain(holdP, 0.0f, 1.0f));
  if (fw > 0) u8g2.drawRBox(x + 2, y + 2, max(fw, 3), h - 3, 2);
  u8g2.setFont(UI_FONT); u8g2.setFontMode(1); u8g2.setDrawColor(2);
  char b[20]; snprintf(b, sizeof b, "Hold B: %s", holdLabel);
  if (strcmp(holdLabel, "Exit")) strlcpy(b, holdLabel, sizeof b);
  u8g2.drawUTF8(x + (w - u8g2.getUTF8Width(b)) / 2, y + 10, b);
  u8g2.setDrawColor(1);
}

// ══ Плавна інверсія ═══════════════════════════════════════════════════════════
// Апаратна інверсія SH1106 миттєва, тому спершу «хвиля» XOR розходиться колом
// від точки, а в кінці перемикаємо дисплей і знімаємо XOR — без жодного блимання.
static uint32_t invT = 0; static bool invOn = false; static int invCx = 64, invCy = 32;
void uiInvertAnimate(bool on, int cx, int cy) {
  invOn = on; invCx = cx; invCy = cy;
  if (vs.animSpeed == 3) { u8g2.sendF("c", on ? 0xA7 : 0xA6); invT = 0; return; }
  invT = millis() | 1;
}
// «Увімкнення телевізора»: зображення відкривається з лінії посередині
static uint32_t revealT = 0;
void uiRevealStart() { if (vs.animSpeed != 3) revealT = millis() | 1; }
static void drawReveal() {
  if (!revealT) return;
  float t = (millis() - revealT) / 380.0f;
  if (t >= 1) { revealT = 0; return; }
  int w, h;
  if (t < 0.4f) { w = (int)(128 * easeOutCubic(t / 0.4f)); h = 1; }
  else { w = 128; h = max(1, (int)(64 * easeOutCubic((t - 0.4f) / 0.6f))); }
  int x0 = 64 - w / 2, y0 = 32 - h / 2;
  u8g2.setDrawColor(0);
  if (y0 > 0) u8g2.drawBox(0, 0, 128, y0);
  if (y0 + h < 64) u8g2.drawBox(0, y0 + h, 128, 64 - (y0 + h));
  if (x0 > 0) { u8g2.drawBox(0, y0, x0, h); u8g2.drawBox(x0 + w, y0, 128 - x0 - w, h); }
  u8g2.setDrawColor(1);
  if (h == 1) u8g2.drawHLine(x0, 31, w);               // яскрава лінія на старті
}

static void drawInvertRipple() {
  if (!invT) return;
  float e = (millis() - invT) / 340.0f;
  if (e >= 1.0f) { u8g2.sendF("c", invOn ? 0xA7 : 0xA6); invT = 0; return; }
  float r = easeInOutQuad(e) * 150.0f;
  u8g2.setDrawColor(2);
  for (int y = 0; y < 64; y++) {
    float dy = y - invCy;
    if (fabsf(dy) > r) continue;
    int hw = (int)sqrtf(r * r - dy * dy);
    int x0 = max(0, invCx - hw), x1 = min(127, invCx + hw);
    if (x1 >= x0) u8g2.drawHLine(x0, y, x1 - x0 + 1);
  }
  u8g2.setDrawColor(1);
}

// ══ Сповіщення ═══════════════════════════════════════════════════════════════
static char toastText[40];
static const uint8_t* toastIcon = nullptr;
static uint32_t toastStart = 0, toastDur = 0;

void uiToast(const char* text, const uint8_t* icon, uint16_t ms) {
  strlcpy(toastText, text, sizeof(toastText));
  toastIcon = icon; toastStart = millis(); toastDur = ms;
}

void uiOverlay() {
  uint32_t now = millis();
  if (toastDur) {
    uint32_t e = now - toastStart;
    if (e >= toastDur + 220) toastDur = 0;
    else {
      // «пігулка» виїжджає зверху з легким перелітом і ховається назад
      float t = e < 260 ? easeOutBack(e / 260.0f) : e > toastDur ? 1.0f - easeInOutQuad((e - toastDur) / 220.0f) : 1.0f;
      u8g2.setFont(UI_FONT);
      int tw = u8g2.getUTF8Width(toastText) + (toastIcon ? 11 : 0) + 12;
      if (tw > 124) tw = 124;
      int x = (128 - tw) / 2, h = 13;
      int y = (int)(-h + t * (h + 2));
      u8g2.setDrawColor(0); u8g2.drawRBox(x - 1, y - 1, tw + 2, h + 2, 6);
      u8g2.setDrawColor(1); u8g2.drawRBox(x, y, tw, h, 6);
      u8g2.setDrawColor(0); u8g2.setFontMode(1);
      int tx = x + 6;
      if (toastIcon) {
        for (int yy = 0; yy < 8; yy++)
          for (int xx = 0; xx < 8; xx++)
            if (toastIcon[(yy * 2) * 2 + (xx * 2) / 8] >> ((xx * 2) % 8) & 1) u8g2.drawPixel(tx + xx, y + 2 + yy);
        tx += 11;
      }
      uiTextFit(tx, y + 10, toastText, x + tw - tx - 4);
      u8g2.setDrawColor(1);
    }
  }
  drawHoldSheet();
  drawInvertRipple();
  drawReveal();
  if (vs.showFps) {
    char b[6]; snprintf(b, sizeof(b), "%u", u8g2.fps());
    u8g2.setFont(u8g2_font_4x6_tf);
    int w = u8g2.getStrWidth(b) + 2;
    u8g2.setDrawColor(0); u8g2.drawBox(0, 56, w + 1, 8);
    u8g2.setDrawColor(1); u8g2.drawStr(1, 63, b);
  }
}

// ══ Модальні вікна ════════════════════════════════════════════════════════════
static void dialogFrame(const char* title, float t) {
  // вікно «розкривається» з центру
  int w = (int)(116 * t), h = (int)(48 * t);
  int x = 64 - w / 2, y = 34 - h / 2;
  u8g2.setDrawColor(0); u8g2.drawRBox(x - 2, y - 2, w + 4, h + 4, 5);
  u8g2.setDrawColor(1); u8g2.drawRFrame(x, y, w, h, 4);
  if (t > 0.9f) {
    u8g2.drawRBox(x, y, w, 12, 4); u8g2.drawBox(x, y + 6, w, 6);
    u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawUTF8(x + (w - u8g2.getUTF8Width(title)) / 2, y + 10, title);
    u8g2.setDrawColor(1);
  }
}

bool uiConfirm(const char* title, const char* l1, const char* l2) {
  // фон — поточний кадр, затемнений сіткою
  uint8_t* buf = u8g2.getBufferPtr();
  static uint8_t bg[1024]; memcpy(bg, buf, 1024);
  for (int i = 0; i < 1024; i++) bg[i] &= (i & 1) ? 0xAA : 0x55;
  uint32_t t0 = millis();
  int sel = 1; float selX = 1, selV = 0;
  keyConsumeAll();
  for (;;) {
    uiFrameBegin();
    esp_task_wdt_reset();
    float t = easeOutBack(min(1.0f, (millis() - t0) / 220.0f));
    memcpy(buf, bg, 1024);
    dialogFrame(title, t);
    if (t > 0.95f) {
      u8g2.setFont(u8g2_font_5x7_tf);
      uiCenterStr(33, l1);
      if (l2) uiCenterStr(42, l2);
      springTo(selX, selV, (float)sel, 300, 24);
      int bx = 18 + (int)(selX * 50);
      u8g2.drawRBox(bx, 47, 42, 11, 3);
      u8g2.setFontMode(1);
      u8g2.setDrawColor(sel == 0 ? 0 : 1); u8g2.drawStr(31, 55, "NO");
      u8g2.setDrawColor(sel == 1 ? 0 : 1); u8g2.drawStr(83, 55, "YES");
      u8g2.setDrawColor(1);
    }
    u8g2.sendBuffer();
    if (keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT)) { sel ^= 1; audioEvent(SND_NAV); }
    if (keyPressed(BTN_A)) { audioEvent(sel ? SND_SELECT : SND_BACK); keyConsumeAll(); return sel == 1; }
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); keyConsumeAll(); return false; }
    frameLimiter();
  }
}

void uiMessage(const char* title, const char* l1, const char* l2, uint16_t ms) {
  uint8_t* buf = u8g2.getBufferPtr();
  static uint8_t bg[1024]; memcpy(bg, buf, 1024);
  for (int i = 0; i < 1024; i++) bg[i] &= (i & 1) ? 0xAA : 0x55;
  uint32_t t0 = millis();
  keyConsumeAll();
  while (millis() - t0 < ms) {
    uiFrameBegin();
    esp_task_wdt_reset();
    float t = easeOutBack(min(1.0f, (millis() - t0) / 220.0f));
    memcpy(buf, bg, 1024);
    dialogFrame(title, t);
    if (t > 0.95f) {
      u8g2.setFont(u8g2_font_5x7_tf);
      uiCenterStr(36, l1);
      if (l2) uiCenterStr(47, l2);
    }
    u8g2.sendBuffer();
    if (millis() - t0 > 300 && (keyPressed(BTN_A) || keyPressed(BTN_B))) break;
    frameLimiter();
  }
  keyConsumeAll();
}

// ══ Клавіатура ════════════════════════════════════════════════════════════════
static const char* const KB_ROWS[3][4] = {
  {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@"},
  {"1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM._@"},
  {"!?#$%&*()=", "+-/\\:;'\"<>", "[]{}^~`|,_", "@.0123..  "},
};
// нижній ряд: Aa, #+, пробіл, ⌫, OK — ширина в «клітинках»
static const uint8_t KB_SPECIAL_W[5] = {2, 2, 3, 1, 2};

static struct {
  char* buf; size_t cap; bool pass; char title[24];
  int row, col, page; float cx, cy, vx, vy, cw, vw;
  uint32_t openT, lastTypeT; bool active;
} kb;

void kbOpen(const char* title, char* buf, size_t cap, bool password) {
  kb.buf = buf; kb.cap = cap; kb.pass = password;
  strlcpy(kb.title, title, sizeof(kb.title));
  kb.row = 1; kb.col = 0; kb.page = 0;
  kb.cx = 0; kb.cy = 1; kb.vx = kb.vy = 0; kb.cw = 1; kb.vw = 0;
  kb.openT = millis(); kb.lastTypeT = 0; kb.active = true;
  keyConsumeAll();
}

static int kbSpecialStart(int k) { int s = 0; for (int i = 0; i < k; i++) s += KB_SPECIAL_W[i]; return s; }
static int kbSpecialAt(int col) { int s = 0; for (int i = 0; i < 5; i++) { s += KB_SPECIAL_W[i]; if (col < s) return i; } return 4; }

KbResult kbRun() {
  if (!kb.active) return KB_CANCEL;
  const int KW = 12, KH = 8, X0 = 4, Y0 = 23;
  size_t len = strlen(kb.buf);

  // ── ввід ───────────────────────────────────────────────────────────────────
  if (keyRepeat(BTN_LEFT))  { kb.col = (kb.col + 9) % 10; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_RIGHT)) { kb.col = (kb.col + 1) % 10; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_UP))    { kb.row = (kb.row + 4) % 5; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_DOWN))  { kb.row = (kb.row + 1) % 5; audioEvent(SND_NAV); }
  if (kb.row == 4) { int k = kbSpecialAt(kb.col); (void)k; }

  bool cancelFired;
  float holdB = uiHold(BTN_B, 700, cancelFired);
  if (cancelFired) { kb.active = false; audioEvent(SND_BACK); return KB_CANCEL; }
  if (keyTapped(BTN_B, 280)) {
    // коротке натискання — «стерти»; довге (700 мс) — скасувати
    if (len) { kb.buf[len - 1] = 0; len--; audioEvent(SND_KEY); }
  }
  if (keyPressed(BTN_A)) {
    if (kb.row < 4) {
      char c = KB_ROWS[kb.page][kb.row][kb.col];
      if (c != ' ' || kb.page != 2) {
        if (len + 1 < kb.cap) { kb.buf[len] = c; kb.buf[len + 1] = 0; len++; kb.lastTypeT = millis(); }
        // після великої літери — назад на малі (як у телефоні)
        if (kb.page == 1 && kb.row > 0) kb.page = 0;
      }
      audioEvent(SND_KEY);
    } else {
      switch (kbSpecialAt(kb.col)) {
        case 0: kb.page = kb.page == 1 ? 0 : 1; audioEvent(SND_KEY); break;
        case 1: kb.page = kb.page == 2 ? 0 : 2; audioEvent(SND_KEY); break;
        case 2: if (len + 1 < kb.cap) { kb.buf[len] = ' '; kb.buf[len + 1] = 0; } audioEvent(SND_KEY); break;
        case 3: if (len) kb.buf[len - 1] = 0; audioEvent(SND_KEY); break;
        case 4: kb.active = false; audioEvent(SND_SELECT); keyConsumeAll(); return KB_DONE;
      }
    }
  }

  // ── малювання ──────────────────────────────────────────────────────────────
  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  u8g2.setDrawColor(1);
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(2, 7, kb.title);
  char cnt[12]; snprintf(cnt, sizeof(cnt), "%u", (unsigned)len);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(126 - u8g2.getStrWidth(cnt), 7, cnt);
  // поле вводу
  u8g2.drawRFrame(0, 9, 128, 12, 3);
  char shown[72]; size_t n = len < sizeof(shown) - 1 ? len : sizeof(shown) - 1;
  for (size_t i = 0; i < n; i++)
    shown[i] = (kb.pass && !(i == len - 1 && millis() - kb.lastTypeT < 900)) ? '*' : kb.buf[i];
  shown[n] = 0;
  u8g2.setFont(u8g2_font_6x10_tf);
  const char* vis = shown;
  while (u8g2.getStrWidth(vis) > 116) vis++;        // прокрутка тексту вліво
  u8g2.drawStr(4, 19, vis);
  if ((millis() / 450) & 1) u8g2.drawVLine(5 + u8g2.getStrWidth(vis), 11, 8); // курсор
  // курсор клавіатури (пружина)
  float tx, tw;
  if (kb.row < 4) { tx = kb.col; tw = 1; }
  else { int k = kbSpecialAt(kb.col); tx = kbSpecialStart(k); tw = KB_SPECIAL_W[k]; }
  springTo(kb.cx, kb.vx, tx, 420, 28);
  springTo(kb.cy, kb.vy, (float)kb.row, 420, 28);
  springTo(kb.cw, kb.vw, tw, 420, 28);
  int sx = X0 + (int)roundf(kb.cx * KW), sy = Y0 + (int)roundf(kb.cy * KH);
  u8g2.drawRBox(sx - 1, sy - 1, (int)roundf(kb.cw * KW) + 1, KH + 1, 2);
  // клавіші
  u8g2.setFont(u8g2_font_5x7_tf);
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 10; c++) {
      char s[2] = {KB_ROWS[kb.page][r][c], 0};
      int x = X0 + c * KW, y = Y0 + r * KH;
      bool on = (r == kb.row && c == kb.col);
      u8g2.setDrawColor(on ? 0 : 1);
      u8g2.drawStr(x + 3, y + 7, s);
    }
  static const char* const SP[5] = {"Aa", "#+", "space", "<", "OK"};
  for (int k = 0; k < 5; k++) {
    int x = X0 + kbSpecialStart(k) * KW, w = KB_SPECIAL_W[k] * KW, y = Y0 + 4 * KH;
    bool on = (kb.row == 4 && kbSpecialAt(kb.col) == k);
    u8g2.setDrawColor(on ? 0 : 1);
    const char* lbl = SP[k];
    if (k == 0 && kb.page == 1) lbl = "aA";
    if (k == 1 && kb.page == 2) lbl = "ab";
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(x + (w - u8g2.getStrWidth(lbl)) / 2, y + 6, lbl);
    u8g2.setDrawColor(1);
    if (!on && k < 4) u8g2.drawVLine(x + w - 1, y + 1, KH - 2);
  }
  u8g2.setDrawColor(1);
  // утримання B — смуга скасування
  if (holdB > 0.2f) uiHoldShow(holdB, "Hold B: Cancel");
  u8g2.sendBuffer();
  return KB_RUNNING;
}
