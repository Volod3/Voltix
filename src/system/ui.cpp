// Voltix — бібліотека інтерфейсу (див. ui.h)
#include "../voltix.h"
#include "ui.h"
#include "icons.h"
#include "settings.h"
#include "net.h"
#include "blehost.h"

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
    // антибрязкіт «з блокуванням»: зміна приймається одразу (жодне коротке натискання
    // не губиться навіть при 30 к/с), а наступні 25 мс брязкіт контактів ігнорується
    bool raw = keyRawDown(KEYS[i]);
    kRaw[i] = raw;
    if (raw != kStable[i] && now - kChangeT[i] >= 25) { kStable[i] = raw; kChangeT[i] = now; }
    bool s = kStable[i];
    kPressEdge[i] = s && !kPrev[i];
    kRelEdge[i] = !s && kPrev[i];
    if (kRelEdge[i]) kLastHold[i] = now - kDownT[i];
    if (kRelEdge[i] && kConsumed[i]) kRelEdge[i] = false;   // відпускання «з'їденого» натискання — не дотик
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

// LittleFS::usedBytes() обходить усю файлову систему (десятки–сотні мс) — у кадрі малювання це давало лаги.
// Кеш на 2 с; fsInvalidate() скидає його після запису/видалення.
static size_t fsUsedC = 0; static uint32_t fsUsedT = 0; static bool fsUsedOk = false;
size_t fsUsedCached() { if (!fsUsedOk || millis() - fsUsedT > 2000) { fsUsedC = LittleFS.usedBytes(); fsUsedT = millis(); fsUsedOk = true; } return fsUsedC; }
size_t fsFreeCached() { size_t t = LittleFS.totalBytes(), u = fsUsedCached(); return t > u ? t - u : 0; }
void fsInvalidate() { fsUsedOk = false; }

uint32_t gameTickMs(uint32_t base) {
  static const float mul[3] = {1.25f, 1.0f, 0.8f};   // Relaxed / Normal / Fast
  return (uint32_t)(base * mul[vs.gameSpeed > 2 ? 1 : vs.gameSpeed] + 0.5f);
}

bool arduboyRunning();
void frameLimiter(bool gamePace) {
  static uint32_t last = 0;
  uint32_t target;
  if (arduboyRunning()) target = 8;       // емулятор Arduboy сам тримає темп гри; екран оновлюємо щойно є новий кадр
  else if (gamePace) target = gameTickMs(33);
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

// ══ Текст з запасним шрифтом ══════════════════════════════════════════════════
// Основний шрифт гарний, але без українських і, ї, є, ґ. Літери, яких немає в поточному
// шрифті, малюються запасним 5×8 (у ньому є вся абетка) на тій самій базовій лінії.
static const uint8_t* const FALLBACK_FONT = u8g2_font_5x8_t_cyrillic;
static uint16_t utf8Next(const char*& p) {
  uint8_t c = *p++;
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && (*p & 0xC0) == 0x80) return ((c & 0x1F) << 6) | (*p++ & 0x3F);
  if ((c & 0xF0) == 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) { uint16_t v = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; return v; }
  return '?';
}
// Чи є гліф у поточному шрифті. u8g2_IsGlyph шукає лінійно по всьому шрифту — на кожен символ
// кожного кадру це і було причиною лагів у списках із текстом. Для 8 українських літер результат
// кешуємо на шрифт, а для звичайної кирилиці/ASCII пошук не потрібен узагалі.
static bool glyphOk(uint16_t cp) {
  if (cp < 0x80) return true;
  static const uint8_t* cf = nullptr; static uint8_t cache = 0, known = 0;
  const uint8_t* f = u8g2.getU8g2()->font;
  if (f != cf) { cf = f; cache = 0; known = 0; }
  int bit = -1;
  switch (cp) { case 0x456: bit = 0; break; case 0x457: bit = 1; break; case 0x454: bit = 2; break; case 0x491: bit = 3; break;
                case 0x406: bit = 4; break; case 0x407: bit = 5; break; case 0x404: bit = 6; break; case 0x490: bit = 7; break; }
  if (bit < 0) return u8g2_IsGlyph(u8g2.getU8g2(), cp);
  if (!(known & (1 << bit))) { known |= 1 << bit; if (u8g2_IsGlyph(u8g2.getU8g2(), cp)) cache |= 1 << bit; }
  return cache & (1 << bit);
}
static bool needsFallback(const char* s) {
  const uint8_t* f = u8g2.getU8g2()->font;
  if (f == FALLBACK_FONT) return false;
  for (const char* p = s; *p; ) { uint16_t cp = utf8Next(p); if (cp >= 0x80 && !glyphOk(cp)) return true; }
  return false;
}
int uiUTF8Width(const char* s) {
  if (!needsFallback(s)) return u8g2.getUTF8Width(s);
  const uint8_t* f = u8g2.getU8g2()->font;
  int w = 0;                                       // сума кроків (advance), як при малюванні
  for (const char* p = s; *p; ) {
    uint16_t cp = utf8Next(p);
    if (cp >= 0x80 && !glyphOk(cp)) { u8g2.setFont(FALLBACK_FONT); w += u8g2_GetGlyphWidth(u8g2.getU8g2(), cp) + 1; u8g2.setFont(f); }
    else w += u8g2_GetGlyphWidth(u8g2.getU8g2(), cp);
  }
  return w;
}
int uiDrawUTF8(int x, int y, const char* s) {
  if (!needsFallback(s)) return u8g2.drawUTF8(x, y, s);
  const uint8_t* f = u8g2.getU8g2()->font;
  char one[4]; int x0 = x;
  for (const char* p = s; *p; ) {
    const char* st = p; uint16_t cp = utf8Next(p); int n = p - st; memcpy(one, st, n); one[n] = 0;
    if (cp >= 0x80 && !glyphOk(cp)) { u8g2.setFont(FALLBACK_FONT); x += u8g2.drawUTF8(x, y, one) + 1; u8g2.setFont(f); }
    else x += u8g2.drawUTF8(x, y, one);
  }
  return x - x0;
}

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
  int x = bx - (vs.batPercent ? 2 + u8g2.getStrWidth(b) : 0);
  if (vs.batPercent) u8g2.drawStr(x, 8, b);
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
  // при відкритті екрана назва в'їжджає зліва, а лінія під нею розтягується від центру
  static uint32_t hdrT = 0;
  if (navJustEntered()) hdrT = millis();
  float e = (vs.animSpeed == 3 || !hdrT) ? 1.0f : easeOutCubic(min(1.0f, (millis() - hdrT) / 280.0f));
  u8g2.setFont(UI_FONT);
  u8g2.setClipWindow(0, 0, max(1, sx - 2), 11);
  uiTextFit(2 + (int)roundf((1 - e) * 14), 9, title, sx - 4 - (int)roundf((1 - e) * 14));   // x>=0: U8g2 «загортає» від'ємні координати
  u8g2.setMaxClipWindow();
  int lw = (int)roundf(128 * e);
  u8g2.drawHLine(64 - lw / 2, 11, max(1, lw));
}

// Кнопка: кут радіусом 3 (без «драбинки»), жирний чіткий підпис; у фокусі — залита,
// натиснута — на 1 px нижче і з внутрішньою рамкою
void uiButton(int x, int y, int w, int h, const char* label, bool focused, bool pressed) {
  if (pressed) y += 1;
  if (focused && !pressed) u8g2.drawRBox(x, y, w, h, 3);
  else { u8g2.drawRFrame(x, y, w, h, 3); if (pressed) u8g2.drawRFrame(x + 2, y + 2, w - 4, h - 4, 2); }
  u8g2.setFont(u8g2_font_helvB08_tr);
  u8g2.setFontMode(1);
  u8g2.setDrawColor(focused && !pressed ? 0 : 1);
  int tw = u8g2.getStrWidth(label);
  u8g2.drawStr(x + (w - tw) / 2, y + (h + 8) / 2, label);
  u8g2.setDrawColor(1);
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
  // пружина з легким перельотом; швидкість кожного перемикача — у маленькій таблиці
  static float* kp[24]; static float kv[24];
  int slot = 0; while (slot < 24 && kp[slot] && kp[slot] != &knob) slot++;
  if (slot == 24) slot = ((uintptr_t)&knob >> 2) % 24;
  if (kp[slot] != &knob) { kp[slot] = &knob; kv[slot] = 0; }
  springTo(knob, kv[slot], on ? 1.0f : 0.0f, 420, 20);
  uint8_t fg = u8g2.getDrawColor(), bg = fg ? 0 : 1;
  const int w = 17, h = 9;
  int kx = x + 4 + (int)roundf(constrain(knob, -0.12f, 1.12f) * (w - 9));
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
  int w = uiUTF8Width(v);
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

void uiCenterStr(int y, const char* s) { uiDrawUTF8((128 - uiUTF8Width(s)) / 2, y, s); }

void uiTextFit(int x, int y, const char* s, int maxW) {
  if (maxW <= 0) return;
  if (uiUTF8Width(s) <= maxW) { uiDrawUTF8(x, y, s); return; }
  char b[96]; strlcpy(b, s, sizeof(b));
  int dots = u8g2.getStrWidth("..");
  int lo = 0, hi = strlen(b);                       // бінарний пошук довжини, що влізає (раніше — лінійно з кінця)
  while (lo < hi) {
    int mid = (lo + hi + 1) / 2;
    int cut = mid; while (cut > 0 && (((uint8_t)b[cut]) & 0xC0) == 0x80) cut--;   // не різати UTF-8 посередині
    char sv = b[cut]; b[cut] = 0; int w = uiUTF8Width(b); b[cut] = sv;
    if (w + dots <= maxW) lo = mid; else hi = mid - 1;
  }
  int cut = lo; while (cut > 0 && (((uint8_t)b[cut]) & 0xC0) == 0x80) cut--;
  b[cut] = 0;
  uiDrawUTF8(x, y, b);
  u8g2.drawStr(x + uiUTF8Width(b), y, "..");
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
  springTo(l.cur, l.vel, (float)l.idx, 360, 36);   // майже критичне згасання: без відскоку за край

  bool bar = l.count > vis;
  int right = bar ? 122 : 127;          // ширина рядка (місце під смугу прокрутки)
  int areaH = vis * l.rowH;
  u8g2.setClipWindow(0, l.top, 128, min(64, l.top + areaH));
  u8g2.setFontMode(1);
  int cy = l.top + (int)roundf((l.cur - l.scroll) * l.rowH);
  u8g2.setDrawColor(1);
  bool outline = vs.cursorStyle == 1;           // Settings → Display → Cursor style
  int first = max(0, (int)floorf(l.scroll));
  // 1) усі рядки малюються однаково (білим по чорному) — ніяких «вибраних» кольорів посеред руху
  for (int i = first; i < l.count && i <= first + vis; i++) {
    int y = l.top + (int)roundf((i - l.scroll) * l.rowH);
    if (y >= l.top + areaH || y + l.rowH <= l.top) continue;
    bool sel = fabsf(l.cur - i) < 0.5f;
    u8g2.setDrawColor(1);
    drawItem(i, y, sel, ctx);
    u8g2.setDrawColor(1);
  }
  // 2) курсор — XOR поверх рядків: інвертує рівно те, що під ним (значок, текст, перемикач),
  //    тому між рядками, під час руху і біля значків нічого не «з'їжджає» і не зникає
  u8g2.setDrawColor(2);
  if (outline) u8g2.drawRFrame(0, cy, right, l.rowH, 3);
  else u8g2.drawRBox(0, cy, right, l.rowH, 2);
  u8g2.setDrawColor(1);
  // поява: рядки «відкриваються» зліва направо один за одним
  if (!l.t0 || navJustEntered()) l.t0 = millis();
  if (vs.listAnim && vs.animSpeed != 3) {
    uint32_t e = millis() - l.t0;
    if (e < 600) {
      u8g2.setDrawColor(0);
      for (int k = 0; k <= vis; k++) {
        float p = constrain(((int)e - k * 45) / 220.0f, 0.0f, 1.0f);
        if (p >= 1) continue;
        int edge = (int)(easeOutCubic(p) * 128);
        int y = l.top + k * l.rowH;
        u8g2.drawBox(edge, y, 128 - edge, l.rowH);
      }
      u8g2.setDrawColor(1);
    }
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
  uiDrawUTF8(x + (w - uiUTF8Width(b)) / 2, y + 10, b);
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
  static const float K[3] = {0.6f, 1.0f, 1.7f};
  toastIcon = icon; toastStart = millis(); toastDur = (uint32_t)(ms * K[vs.toastTime > 2 ? 1 : vs.toastTime]);
}

void uiOverlay() {
  uint32_t now = millis();
  if (toastDur) {
    uint32_t e = now - toastStart;
    if (e >= toastDur + 220) toastDur = 0;
    else {
      // «пігулка» виїжджає зверху; чорна обводка відділяє її від того, що під нею
      float t = e < 240 ? easeOutCubic(e / 240.0f) : e > toastDur ? 1.0f - easeInOutQuad((e - toastDur) / 220.0f) : 1.0f;
      u8g2.setFont(UI_FONT);
      int tw = min(120, (int)uiUTF8Width(toastText) + 14);
      const int h = 13;
      int x = (128 - tw) / 2;
      int y = (int)roundf(-h + t * (h + 2));      // -13 … 2
      int top = max(0, y), vh = y + h - top;       // видима частина (за верхнім краєм — обрізана)
      if (vh >= 3) {
        int r = min(5, (vh - 1) / 2);
        u8g2.setDrawColor(0); u8g2.drawRBox(x - 1, top, tw + 2, vh + 1, min(6, r + 1));
        u8g2.setDrawColor(1); u8g2.drawRBox(x, top, tw, vh, r);
        if (y >= -2) { u8g2.setDrawColor(0); u8g2.setFontMode(1); uiTextFit(x + 7, y + 10, toastText, tw - 12); }
        u8g2.setDrawColor(1);
      }
    }
  }
  drawHoldSheet();
  drawInvertRipple();
  drawReveal();
  bhDrawCursor();      // курсор Bluetooth-миші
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
    uiDrawUTF8(x + (w - uiUTF8Width(title)) / 2, y + 10, title);
    u8g2.setDrawColor(1);
  }
}

// Фон під діалогом: рідкі крапки (кожен 4-й піксель) — контури видно, але вони не конкурують із вікном
static void dimBackground(uint8_t* bg) {
  for (int i = 0; i < 1024; i++) bg[i] &= (i & 1) ? 0x00 : 0x55;
}

bool uiConfirm(const char* title, const char* l1, const char* l2) {
  // фон — поточний кадр, затемнений сіткою
  uint8_t* buf = u8g2.getBufferPtr();
  static uint8_t bg[1024]; memcpy(bg, buf, 1024);
  dimBackground(bg);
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
  dimBackground(bg);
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
// Сторінки: 0 — англ. малі, 1 — англ. великі, 2 — символи, 3 — укр. малі, 4 — укр. великі.
// Літери зберігаються як коди Unicode — українські займають 2 байти UTF-8.
static const char* const KB_EN[3][4] = {
  {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@"},
  {"1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM._@"},
  {"!?#$%&*()=", "+-/\\:;'\"<>", "[]{}^~`|,_", "@.01234567"},
};
static const uint16_t KB_UA[2][4][10] = {
  {{0x439,0x446,0x443,0x43A,0x435,0x43D,0x433,0x448,0x449,0x437}, {0x445,0x457,0x444,0x456,0x432,0x430,0x43F,0x440,0x43E,0x43B},
   {0x434,0x436,0x454,0x44F,0x447,0x441,0x43C,0x438,0x442,0x44C}, {0x431,0x44E,0x491,'\'','.',',','-','?','!','1'}},
  {{0x419,0x426,0x423,0x41A,0x415,0x41D,0x413,0x428,0x429,0x417}, {0x425,0x407,0x424,0x406,0x412,0x410,0x41F,0x420,0x41E,0x41B},
   {0x414,0x416,0x404,0x42F,0x427,0x421,0x41C,0x418,0x422,0x42C}, {0x411,0x42E,0x490,'\'','.',',','-','?','!','1'}},
};
// нижній ряд: Aa, #+, мова, пробіл, ⌫, OK — ширина в клітинках
static const uint8_t KB_SPECIAL_W[6] = {1, 1, 1, 4, 1, 2};
static const int KB_NSPEC = 6;

static struct {
  char* buf; size_t cap; bool pass; char title[24];
  int row, col, page; float cx, cy, vx, vy, cw, vw;
  uint32_t openT, lastTypeT; bool active; bool ua;
} kb;

void kbOpen(const char* title, char* buf, size_t cap, bool password) {
  kb.buf = buf; kb.cap = cap; kb.pass = password;
  strlcpy(kb.title, title, sizeof(kb.title));
  kb.row = 1; kb.col = 0; kb.page = kb.ua ? 3 : 0;
  kb.cx = 0; kb.cy = 1; kb.vx = kb.vy = 0; kb.cw = 1; kb.vw = 0;
  kb.openT = millis(); kb.lastTypeT = 0; kb.active = true;
  keyConsumeAll();
}

static uint16_t kbKey(int page, int r, int c) { return page >= 3 ? KB_UA[page - 3][r][c] : (uint8_t)KB_EN[page][r][c]; }
static int utf8Enc(uint16_t cp, char* o) {
  if (cp < 0x80) { o[0] = cp; return 1; }
  o[0] = 0xC0 | (cp >> 6); o[1] = 0x80 | (cp & 0x3F); return 2;
}
static void kbBackspaceOne() {
  size_t len = strlen(kb.buf);
  while (len && (kb.buf[len - 1] & 0xC0) == 0x80) len--;    // продовження UTF-8
  if (len) len--;
  kb.buf[len] = 0;
}
static void kbInsert(uint16_t cp) {
  char e[3]; int n = utf8Enc(cp, e);
  size_t len = strlen(kb.buf);
  if (len + n < kb.cap) { memcpy(kb.buf + len, e, n); kb.buf[len + n] = 0; kb.lastTypeT = millis(); }
}

// Фізична клавіатура (Bluetooth / USB): друк прямо в поле
static bool kbEnterPending = false;
bool kbIsActive() { return kb.active; }
void kbInputChar(char c) { if (kb.active) { kbInsert((uint8_t)c); audioEvent(SND_KEY); } }
void kbInputBackspace() { if (kb.active) { kbBackspaceOne(); audioEvent(SND_KEY); } }
void kbInputEnter() { if (kb.active) kbEnterPending = true; }

static int kbSpecialStart(int k) { int s = 0; for (int i = 0; i < k; i++) s += KB_SPECIAL_W[i]; return s; }
static int kbSpecialAt(int col) { int s = 0; for (int i = 0; i < KB_NSPEC; i++) { s += KB_SPECIAL_W[i]; if (col < s) return i; } return KB_NSPEC - 1; }

KbResult kbRun() {
  if (!kb.active) return KB_CANCEL;
  if (kbEnterPending) { kbEnterPending = false; kb.active = false; audioEvent(SND_SELECT); keyConsumeAll(); return KB_DONE; }
  const int KW = 12, KH = 8, X0 = 4, Y0 = 23;
  size_t len = strlen(kb.buf);

  // ── ввід ───────────────────────────────────────────────────────────────────
  if (keyRepeat(BTN_LEFT))  { kb.col = (kb.col + 9) % 10; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_RIGHT)) { kb.col = (kb.col + 1) % 10; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_UP))    { kb.row = (kb.row + 4) % 5; audioEvent(SND_NAV); }
  if (keyRepeat(BTN_DOWN))  { kb.row = (kb.row + 1) % 5; audioEvent(SND_NAV); }

  bool cancelFired;
  float holdB = uiHold(BTN_B, 700, cancelFired);
  if (cancelFired) { kb.active = false; audioEvent(SND_BACK); return KB_CANCEL; }
  if (holdB > 0.2f) uiHoldShow(holdB, "Hold B: Cancel");
  if (keyTapped(BTN_B, 280) && len) { kbBackspaceOne(); audioEvent(SND_KEY); }   // коротко B — стерти
  if (keyPressed(BTN_A)) {
    if (kb.row < 4) {
      kbInsert(kbKey(kb.page, kb.row, kb.col));
      if (kb.page == 1) kb.page = 0;            // після великої — назад на малі (як у телефоні)
      if (kb.page == 4) kb.page = 3;
      audioEvent(SND_KEY);
    } else {
      switch (kbSpecialAt(kb.col)) {
        case 0: kb.page = kb.page == 0 ? 1 : kb.page == 1 ? 0 : kb.page == 3 ? 4 : kb.page == 4 ? 3 : (kb.ua ? 3 : 0); break;
        case 1: kb.page = kb.page == 2 ? (kb.ua ? 3 : 0) : 2; break;
        case 2: kb.ua = !kb.ua; kb.page = kb.ua ? 3 : 0; break;
        case 3: kbInsert(' '); break;
        case 4: kbBackspaceOne(); break;
        case 5: kb.active = false; audioEvent(SND_SELECT); keyConsumeAll(); return KB_DONE;
      }
      audioEvent(SND_KEY);
    }
  }
  len = strlen(kb.buf);

  // ── малювання ──────────────────────────────────────────────────────────────
  u8g2.clearBuffer();
  u8g2.setFontMode(1);
  u8g2.setDrawColor(1);
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(2, 7, kb.title);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(126 - u8g2.getStrWidth(kb.ua ? "UA" : "EN"), 7, kb.ua ? "UA" : "EN");
  // поле вводу (UTF-8: кирилиця теж), прокручується вліво
  u8g2.drawRFrame(0, 9, 128, 12, 3);
  static char shown[136]; size_t si = 0;
  for (size_t i = 0; i < len && si < sizeof(shown) - 2; ) {
    int n = ((uint8_t)kb.buf[i] >= 0xC0) ? 2 : 1;
    bool last = i + n >= len;
    if (kb.pass && !(last && millis() - kb.lastTypeT < 900)) { shown[si++] = '*'; }
    else { for (int k = 0; k < n && i + k < len; k++) shown[si++] = kb.buf[i + k]; }
    i += n;
  }
  shown[si] = 0;
  u8g2.setFont(UI_FONT);
  const char* vis = shown;
  while (uiUTF8Width(vis) > 116) { vis++; while ((*vis & 0xC0) == 0x80) vis++; }
  uiDrawUTF8(4, 18, vis);
  if ((millis() / 450) & 1) u8g2.drawVLine(5 + uiUTF8Width(vis), 11, 8);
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
  u8g2.setFont(u8g2_font_5x7_t_cyrillic);
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 10; c++) {
      char s[3] = {0}; utf8Enc(kbKey(kb.page, r, c), s);
      int x = X0 + c * KW, y = Y0 + r * KH;
      u8g2.setDrawColor(r == kb.row && c == kb.col ? 0 : 1);
      uiDrawUTF8(x + 3, y + 7, s);
    }
  static const char* const SP[6] = {"Aa", "#+", "UA", "space", "<", "OK"};
  u8g2.setFont(u8g2_font_4x6_tf);
  for (int k = 0; k < KB_NSPEC; k++) {
    int x = X0 + kbSpecialStart(k) * KW, w = KB_SPECIAL_W[k] * KW, y = Y0 + 4 * KH;
    bool on = (kb.row == 4 && kbSpecialAt(kb.col) == k);
    u8g2.setDrawColor(on ? 0 : 1);
    const char* lbl = SP[k];
    if (k == 2) lbl = kb.ua ? "EN" : "UA";
    if (k == 1 && kb.page == 2) lbl = "ab";
    u8g2.drawStr(x + (w - u8g2.getStrWidth(lbl)) / 2, y + 6, lbl);
    u8g2.setDrawColor(1);
    if (!on && k < KB_NSPEC - 1) u8g2.drawVLine(x + w - 1, y + 1, KH - 2);
  }
  u8g2.setDrawColor(1);
  u8g2.sendBuffer();
  return KB_RUNNING;
}
