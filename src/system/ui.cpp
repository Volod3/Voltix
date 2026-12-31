// Voltix — бібліотека інтерфейсу (див. ui.h)
#include "../voltix.h"
#include "vgm.h"
#include "sleep.h"
#include "ui.h"
#include "icons.h"
#include "icon_anims.h"
#include "settings.h"
#include "net.h"
#include "downloads.h"
#include "blehost.h"
#include "pointer.h"
#include "board.h"
#include <dirent.h>
#include <sys/stat.h>

#if HAS_PSRAM && !defined(GAMEOS_EMU)
static SemaphoreHandle_t uiMx() { static SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex(); return m; }
volatile bool uiWanted = false;
bool uiLock(uint32_t ms) { return xSemaphoreTakeRecursive(uiMx(), ms == 0xFFFFFFFF ? portMAX_DELAY : pdMS_TO_TICKS(ms)) == pdTRUE; }
void uiUnlock() { xSemaphoreGiveRecursive(uiMx()); }
#endif

static void uiSlowNote(uint32_t ms);
// ══ Час кадру ═════════════════════════════════════════════════════════════════
static float dtS = 0.016f;

static const uint8_t KEYS[6] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
static bool kRaw[6], kStable[6], kPrev[6], kConsumed[6];
static uint32_t kChangeT[6], kDownT[6], kNextRep[6], kLastHold[6];
static bool kPressEdge[6], kRepEdge[6], kRelEdge[6];

static volatile uint8_t remoteMask = 0, remoteSeen = 0;   // seen — кадр уже помітив натискання (коротке не загубиться, навіть якщо кадр був довгий)
static uint32_t remoteUntil[6];

static int keyIdx(uint8_t pin);
void keyRemote(uint8_t pin, bool down, uint16_t ms) {
  int i = keyIdx(pin); if (i < 0) return;
  if (down) { remoteUntil[i] = ms ? millis() + ms : 0; remoteSeen &= ~(1 << i); remoteMask |= 1 << i; }
  else if ((remoteMask >> i & 1) && !(remoteSeen >> i & 1)) remoteUntil[i] = uiStamp();      // натиснули й відпустили між двома кадрами: хай кадр це побачить
  else remoteMask &= ~(1 << i);
}
bool keyRawDown(uint8_t pin) {
  int i = keyIdx(pin);
  if (i >= 0 && (remoteMask >> i & 1)) {
    if ((remoteSeen >> i & 1) && remoteUntil[i] && (int32_t)(millis() - remoteUntil[i]) >= 0) remoteMask &= ~(1 << i);
    else return true;
  }
  return digitalRead(pin) == LOW;
}

uint8_t keyRemoteMask() { for (uint8_t p : KEYS) keyRawDown(p); return remoteMask; }   // прострочені натискання знімає keyRawDown

static int keyIdx(uint8_t pin) { for (int i = 0; i < 6; i++) if (KEYS[i] == pin) return i; return -1; }

static uint32_t prevMs = 0; void uiPauseSkip() { prevMs = 0; }          // запис файлу по кабелю — не зависання
void uiFrameBegin() {
  uint32_t now = millis();
  static uint32_t prevUs = 0; uint32_t us = micros();      // мікросекунди: рух рівний, без «сходинок» у 1 мс
  float d = prevUs ? (us - prevUs) / 1000000.0f : 0.016f; prevUs = us;
  if (d > 0.1f) d = 0.1f;
  if (d < 0.0001f) d = 0.0001f;                            // було 0.001: на дуже коротких кадрах час набігав, і все пришвидшувалось
  dtS = d;
  if (prevMs > 8000 && now - prevMs > 700) uiSlowNote(now - prevMs); prevMs = now;   // хто завмирав: команда dmesg у терміналі
  static const uint16_t repDelay[3] = {450, 320, 220};
  static const uint16_t repRate[3]  = {130, 85, 50};
  uint8_t rs = vs.keyRepeat > 2 ? 1 : vs.keyRepeat;
  for (int i = 0; i < 6; i++) {
    // антибрязкіт «з блокуванням»: зміна приймається одразу (жодне коротке натискання
    // не губиться навіть при 30 к/с), а наступні 25 мс брязкіт контактів ігнорується
    static bool phys[6]; const bool ph = digitalRead(KEYS[i]) == LOW;
    if (ph && !phys[i]) { ptrPhysical(); if (remoteMask) { if (remoteMask >> i & 1) kPrev[i] = false; remoteMask = 0; } }      // справжня кнопка головніша за мишку й пульт: що б там не «тримали», вона спрацює
    phys[i] = ph; bool raw = keyRawDown(KEYS[i]);
    kRaw[i] = raw; if (raw) remoteSeen |= 1 << i;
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
static uint32_t slowMs = 0; static int slowMode = 0;
uint32_t uiSlowest(int* mode) { if (mode) *mode = slowMode; return slowMs; }
static struct { uint32_t ms, at; uint8_t mode; } slowLog[5]; static uint8_t slowN = 0;
static void uiSlowNote(uint32_t ms) { if (ms > slowMs) { slowMs = ms; slowMode = currentMode; } slowLog[slowN++ % 5] = {ms, (uint32_t)(millis() / 1000), (uint8_t)currentMode}; }
bool uiSlowAt(int i, uint32_t& ms, uint32_t& at, int& mode) { if (i < 0 || i >= min<int>(slowN, 5)) return false; auto& s = slowLog[(slowN - 1 - i) % 5]; ms = s.ms; at = s.at; mode = s.mode; return true; }      // 0 — остання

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
// Тому рахує окрема задача на другому ядрі, а екран одразу отримує останнє відоме число.
// Перший підрахунок іде під час заставки. fsInvalidate() просить перерахувати після запису/видалення.
static volatile size_t fsUsedC = 0, fsTotalC = 0; static volatile uint32_t fsUsedT = 0, fsUsedEvery = 2000; static volatile bool fsUsedOk = false, fsBusy = false;
static void fsCount() {
  uint32_t t = millis(); fsUsedOk = true;                       // файл, записаний під час підрахунку, скине прапорець знову
  fsUsedC = LittleFS.usedBytes(); fsTotalC = LittleFS.totalBytes(); fsUsedT = millis();
  fsUsedEvery = constrain((fsUsedT - t) * 400, 2000u, 60000u);
}
size_t fsUsedCached() {
  if (!fsUsedOk || millis() - fsUsedT > fsUsedEvery) {
#if defined(GAMEOS_EMU)
    fsCount();
#else
    if (!fsBusy) {
      fsBusy = true;
      if (xTaskCreatePinnedToCore([](void*) { fsCount(); fsBusy = false; vTaskDelete(nullptr); }, "fsinfo", 4096, nullptr, 1, nullptr, 0) != pdPASS) { fsCount(); fsBusy = false; }
    }
#endif
  }
  return fsUsedC;
}
size_t fsTotalCached() { if (!fsTotalC) fsTotalC = LittleFS.totalBytes(); return fsTotalC; }      // totalBytes() теж обходить увесь диск: 30 мс на кожен виклик
size_t fsFreeCached() { size_t t = fsTotalCached(), u = fsUsedCached(); return t > u ? t - u : 0; }
uint32_t fsGen = 1;
void fsInvalidate() { fsUsedOk = false; fsGen++; }
#if defined(GAMEOS_EMU)
#define FS_ROOT simFsRoot.c_str()
#else
#define FS_ROOT "/littlefs"
#endif
void fsList(const char* dir, FsListCb cb, void* ctx) {
  char p[160]; snprintf(p, sizeof p, "%s%s", FS_ROOT, strcmp(dir, "/") ? dir : ""); DIR* d = opendir(p); if (!d) return;
  while (dirent* e = readdir(d)) if (e->d_name[0] != '.' && !cb(e->d_name, e->d_type == DT_DIR, ctx)) break;
  closedir(d);
}
uint32_t fsSize(const char* path) { char p[160]; snprintf(p, sizeof p, "%s%s", FS_ROOT, path); struct stat s; return stat(p, &s) ? 0 : (uint32_t)s.st_size; }

uint32_t gameTickMs(uint32_t base) {
  static const float mul[3] = {1.25f, 1.0f, 0.8f};   // Relaxed / Normal / Fast
  return (uint32_t)(base * mul[vs.gameSpeed > 2 ? 1 : vs.gameSpeed] + 0.5f);
}

bool arduboyRunning();
// Утримати ВГОРУ + ВНИЗ — знімок будь-якого екрана. У грі Arduboy і в Паркурі (біг + підкат) обидві кнопки потрібні грі
static void screenshotKeys() {
  static uint32_t t = 0; static bool done = false;
  if (arduboyRunning() || currentMode == MODE_PARKOUR || (currentMode == MODE_NATIVE && strstr(vgmPath(), "arkour")) || !keyRawDown(BTN_UP) || !keyRawDown(BTN_DOWN)) { t = 0; done = false; return; }
  if (!t) t = millis();
  if (!done && millis() - t > 600) { done = true; keyConsume(BTN_UP); keyConsume(BTN_DOWN); uiScreenshot(nullptr); }
}
#if defined(GAMEOS_EMU)
int emuFrameUs = 0;                                      // перевірка: змусити будь-яку частоту кадрів
#endif
// Дедлайни в мікросекундах і завжди від попереднього дедлайну: середня частота рівна (60 — це 60, а не 62)
void frameLimiter(bool) {
  static uint32_t next = 0;
  uint32_t period = arduboyRunning() ? 8000 : vs.fpsCap == 0 ? 33333 : vs.fpsCap == 1 ? 16667 : 8333;   // емулятор Arduboy сам тримає темп гри
  if (powerSaving()) period = max(period, (uint32_t)16667);                    // економія: ніколи не більше 60
#if defined(GAMEOS_EMU)
  if (emuFrameUs) period = emuFrameUs;
#endif
  screenshotKeys();
  int32_t wait = next - micros();
  if (wait < -(int32_t)period || wait > 2 * (int32_t)period) { wait = 0; next = micros(); }     // щойно була довга робота — не наздоганяти
  next += period;
  uiUnlock();
  if (wait >= 1000) vTaskDelay(pdMS_TO_TICKS(wait / 1000));
  else if (uiWanted) vTaskDelay(1);                      // дати подихати вебу
  uiLock();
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
// Власні українські літери для системного шрифту: запасні 5×8 були ширші за сусідів, і «і», «ї», «є» випадали зі слова.
struct UaGlyph { uint16_t cp; uint8_t adv, h; uint8_t rows[9]; };          // рядки згори вниз, біт 0 — ліворуч; останній — на базовій лінії
static const UaGlyph UAG[] = {
  {0x456, 2, 7, {1, 0, 1, 1, 1, 1, 1}},                                     // і
  {0x406, 2, 7, {1, 1, 1, 1, 1, 1, 1}},                                     // І
  {0x457, 4, 7, {5, 0, 2, 2, 2, 2, 2}},                                     // ї
  {0x407, 4, 9, {5, 0, 2, 2, 2, 2, 2, 2, 2}},                               // Ї
  {0x454, 5, 5, {14, 1, 7, 1, 14}},                                         // є
  {0x404, 6, 7, {14, 17, 1, 7, 1, 17, 14}},                                 // Є
  {0x491, 5, 6, {8, 15, 1, 1, 1, 1}},                                       // ґ
  {0x490, 6, 8, {16, 31, 1, 1, 1, 1, 1, 1}},                                // Ґ
};
static const UaGlyph* uaGlyph(const uint8_t* font, uint16_t cp) {
  if (font != UI_FONT) return nullptr;
  for (const auto& g : UAG) if (g.cp == cp) return &g;
  return nullptr;
}
static void drawUaGlyph(const UaGlyph& g, int x, int y) {
  for (int r = 0; r < g.h; r++) for (int c = 0; c < 6; c++) if (g.rows[r] >> c & 1) u8g2.drawPixel(x + c, y - g.h + r);
}

// Кроки літер (advance) поточного шрифту з таблиці. u8g2 шукає гліф лінійно по всьому шрифту — на кожен
// символ кожного кадру це і було причиною лагів на екранах із текстом; тепер пошук — один раз на літеру.
// Байт таблиці: 0xFF — ще не шукали; біт 7 — літери немає в шрифті (малює запасний); біти 0..6 — крок.
struct FontTab { const uint8_t* f; uint32_t used; uint8_t adv[96 + 256]; };
static uint8_t glyphInfo(uint16_t cp) {
  static FontTab tabs[4]; static FontTab* cur = nullptr;
  const uint8_t* f = u8g2.getU8g2()->font;
  if (!cur || cur->f != f) {
    FontTab* old = &tabs[0]; cur = nullptr;
    for (auto& t : tabs) { if (t.f == f) { cur = &t; break; } if (t.used < old->used) old = &t; }
    if (!cur) { cur = old; cur->f = f; memset(cur->adv, 0xFF, sizeof cur->adv); }
    static uint32_t tick = 0; cur->used = ++tick;
  }
  int k = cp >= 0x20 && cp < 0x80 ? cp - 0x20 : cp >= 0x400 && cp < 0x500 ? 96 + cp - 0x400 : -1;
  if (k >= 0 && cur->adv[k] != 0xFF) return cur->adv[k];
  u8g2_t* u = u8g2.getU8g2(); uint8_t v;
  if (const UaGlyph* g = uaGlyph(f, cp)) v = 0x80 | g->adv;
  else if (cp < 0x80 || f == FALLBACK_FONT || u8g2_IsGlyph(u, cp)) v = constrain((int)u8g2_GetGlyphWidth(u, cp), 0, 126);
  else { u8g2.setFont(FALLBACK_FONT); v = 0x80 | constrain((int)u8g2_GetGlyphWidth(u, cp) + 1, 0, 126); u8g2.setFont(f); }
  if (k >= 0) cur->adv[k] = v;
  return v;
}
static bool glyphOk(uint16_t cp) { return !(glyphInfo(cp) & 0x80); }
int uiGlyphAdv(uint16_t cp) { return glyphInfo(cp) & 0x7F; }
static bool needsFallback(const char* s) {
  for (const char* p = s; *p; ) { uint16_t cp = utf8Next(p); if (cp >= 0x80 && !glyphOk(cp)) return true; }
  return false;
}
int uiUTF8Width(const char* s) {
  if (!*s) return 0;
  int w = 0, last = 0; const char* lp = s; bool fb = false;
  for (const char* p = s; *p; ) { lp = p; uint8_t g = glyphInfo(utf8Next(p)); last = g & 0x7F; w += last; if (g & 0x80) fb = true; }
  return fb ? w : w - last + u8g2.getUTF8Width(lp);      // в останньої літери — видима ширина, без проміжку після неї
}

// Перенос слів без копіювання: рядок починається з ls і має len байтів; повертає початок наступного (або nullptr)
const char* uiWrapNext(const char* p, int maxW, const char*& ls, int& len) {
  if (!p || !*p) return nullptr;
  ls = p; const char* brk = nullptr; int w = 0;
  while (*p && *p != '\n') {
    const char* q = p; uint16_t cp = utf8Next(q); int g = uiGlyphAdv(cp);
    if (cp == ' ') brk = p;
    else if (w + g > maxW && p > ls) {
      if (brk && brk > ls) { len = brk - ls; p = brk; while (*p == ' ') p++; return p; }
      len = p - ls; return p;                            // слово довше за рядок (посилання) — ріжемо
    }
    w += g; p = q;
  }
  len = p - ls; while (len && ls[len - 1] == ' ') len--;
  return *p == '\n' ? p + 1 : p;
}
int uiWrapCount(const char* s, int maxW, int* firstW) {
  int n = 0, len; const char* ls; char b[130];
  for (const char* p = s; (p = uiWrapNext(p, maxW, ls, len)); n++) if (!n && firstW) { len = min(len, 129); memcpy(b, ls, len); b[len] = 0; *firstW = uiUTF8Width(b); }
  return max(n, 1);
}
void uiDrawN(int x, int y, const char* s, int len) { char b[130]; len = min(len, 129); memcpy(b, s, len); b[len] = 0; uiDrawUTF8(x, y, b); }
int uiDrawWrapped(int x, int y, int maxW, int lh, const char* s, int y0, int y1) {
  int n = 0, len; const char* ls;
  for (const char* p = s; (p = uiWrapNext(p, maxW, ls, len)); n++) { int yy = y + n * lh; if (yy > y0 && yy < y1 + lh) uiDrawN(x, yy, ls, len); }
  return n;
}
int uiDrawUTF8(int x, int y, const char* s) {
  if (!needsFallback(s)) return u8g2.drawUTF8(x, y, s);
  const uint8_t* f = u8g2.getU8g2()->font;
  char one[4]; int x0 = x;
  for (const char* p = s; *p; ) {
    const char* st = p; uint16_t cp = utf8Next(p); int n = p - st; memcpy(one, st, n); one[n] = 0;
    if (const UaGlyph* g = uaGlyph(f, cp)) { drawUaGlyph(*g, x, y); x += g->adv; }
    else if (cp >= 0x80 && !glyphOk(cp)) { u8g2.setFont(FALLBACK_FONT); x += u8g2.drawUTF8(x, y, one) + 1; u8g2.setFont(f); }
    else x += u8g2.drawUTF8(x, y, one);
  }
  return x - x0;
}

// ══ Віджети ═══════════════════════════════════════════════════════════════════
// Інверсний прямокутник із заокругленими кутами. drawRBox у режимі XOR двічі проходить по краях кутів — лишались «дірки».
void uiXorBox(int x, int y, int w, int h, int r) {
  if (x < 0) { w += x; x = 0; }
  if (w < 3 || h < 3) return;
  u8g2.setDrawColor(2);
  if (r >= 2 && h >= 7 && w >= 7) {
    u8g2.drawBox(x + 2, y, w - 4, 1); u8g2.drawBox(x + 1, y + 1, w - 2, 1); u8g2.drawBox(x, y + 2, w, h - 4);
    u8g2.drawBox(x + 1, y + h - 2, w - 2, 1); u8g2.drawBox(x + 2, y + h - 1, w - 4, 1);
  } else { u8g2.drawBox(x + 1, y, w - 2, 1); u8g2.drawBox(x, y + 1, w, h - 2); u8g2.drawBox(x + 1, y + h - 1, w - 2, 1); }
  u8g2.setDrawColor(1);
}
void uiIcon(int x, int y, const uint8_t* ic) { if (ic) u8g2.drawXBM(x, y, 16, 16, ic); }

// Маленькі значки стану (рядок статусу)
static const uint8_t ST_WIFI[] PROGMEM = {0x7c,0x00,0x82,0x00,0x39,0x01,0x44,0x00,0x10,0x00,0x38,0x00,0x10,0x00};   // 9×7
static const uint8_t ST_BT[] PROGMEM   = {0x06, 0x0a, 0x13, 0x0e, 0x06, 0x0e, 0x13, 0x0a, 0x06}; // 5×9
static const uint8_t ST_AP[] PROGMEM   = {0x82,0x00,0x29,0x01,0x55,0x01,0x29,0x01,0x92,0x00,0x10,0x00,0x38,0x00};   // 9×7: щогла, що роздає

// Батарейка: заокруглений корпус, усередині рідина з хвилькою. Заряджається — рівень переливається і видно блискавку;
// майже порожня — блимає. Сама батарейка завжди стоїть на місці.
void uiBattery(int x, int y, int w, int h) {
  const PowerInfo& pi = powerInfo(); uint32_t now = millis(); int pct = getBatteryPercent();
  bool chg = pi.state == PWR_CHARGING;
  int bw = w - 2, iw = bw - 4, ih = h - 4; uint8_t col = u8g2.getDrawColor();
  u8g2.drawRFrame(x, y, bw, h, 2); u8g2.drawVLine(x + bw, y + h / 2 - 1, 3);
  float lv = pct / 100.0f * iw; if (chg) lv += (iw - lv) * ((now / 40) % 40) / 40.0f;
  if (pct <= 10 && !chg && (now / 400) & 1) lv = 0; else lv = max(lv, 1.0f);
  for (int r = 0; r < ih; r++) {
    float e = lv; if (lv > 1.5f && lv < iw - 0.5f && vs.animSpeed != 3) e += sinf(now / 300.0f + r * 4.2f / ih) * 0.9f;      // край рідини хвилюється
    int n = constrain((int)roundf(e), 0, iw); if (n) u8g2.drawHLine(x + 2, y + 2 + r, n);
  }
  if (chg) {                                                                       // блискавка з власним чорним контуром
    static const uint8_t B[7] = {0x08, 0x0c, 0x0e, 0x1f, 0x0e, 0x06, 0x02}; int cx = x + bw / 2 - 2, cy = y + (h - 7) / 2;
    u8g2.setDrawColor(!col); for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (B[r] >> c & 1) u8g2.drawHLine(cx + c - 1, cy + r, 3);
    u8g2.setDrawColor(col); for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (B[r] >> c & 1) u8g2.drawPixel(cx + c, cy + r);
  } else if (pi.state == PWR_PLUGGED) {                                            // повна й на дроті — галочка
    int cx = x + bw / 2 - 2, cy = y + h / 2; u8g2.setDrawColor(!col); for (int k = 0; k < 2; k++) { u8g2.drawLine(cx - 1, cy + k, cx + 1, cy + 2 + k - (k ? 1 : 0)); u8g2.drawLine(cx + 1, cy + 1 + k, cx + 4, cy - 2 + k); } u8g2.setDrawColor(col);
  }
}
// Рідина, що заливає плитку знизу: XOR, поверхня хвилюється, поки рухається. Внутрішні кути заокруглені разом із рамкою.
void uiXorFill(int x, int y, int s, int fill, uint32_t now) {
  uint8_t col = u8g2.getDrawColor(); u8g2.setDrawColor(2);
  for (int c = 1; c < s - 1; c++) {
    int cut = c == 1 || c == s - 2 ? 3 : c == 2 || c == s - 3 ? 1 : 0, top = s - fill;
    if (fill < s) top += (int)roundf(sinf(now / 60.0f + c * 0.6f) * 1.5f);
    top = max(top, 1 + cut); int y0 = max(0, y + top), h = y + s - 1 - cut - y0; if (h > 0) u8g2.drawVLine(x + c, y0, h);
  }
  u8g2.setDrawColor(col);
}
void uiIconLive(int x, int y, const uint8_t* ic, bool sel) {
  static const uint8_t* cur = nullptr; static uint32_t t0 = 0;
  if (!sel || vs.animSpeed == 3) { u8g2.drawXBM(x, y, 16, 16, ic); return; }
#if HAS_PSRAM
  static const IconAnim* an = nullptr; if (cur != ic) { an = nullptr; for (const IconAnim& a : ICON_ANIMS) if (a.icon == ic) { an = &a; break; } }
#endif
  if (cur != ic) { cur = ic; t0 = millis(); }
  uint32_t e = millis() - t0;
  int dy = e < 300 ? (int)roundf(sinf(e / 300.0f * 6.28318f) * 1.3f) : 0;              // підскок у мить вибору: піксель угору, піксель униз — бульбашки не торкається
#if HAS_PSRAM
  if (an) { const uint32_t c = e % 2300; u8g2.drawXBM(x, y - dy, 16, 16, e > 120 && c < 1440 ? an->f[c / 180 % 4] : ic); return; }      // два цикли по чотири кадри, потім пауза
#endif
  u8g2.drawXBM(x, y - dy, 16, 16, ic);
  uint32_t s = (e + 1500) % 2600; if (s < 420) {                                       // відблиск: коса темна смужка
    int g = (int)(s * 34 / 420) - 8; uint8_t col = u8g2.getDrawColor(); u8g2.setDrawColor(!col);
    for (int r = 0; r < 16; r++) for (int k = 0; k < 2; k++) { int c = g + k + (15 - r) / 2; if (c >= 0 && c < 16) u8g2.drawPixel(x + c, y + r); }
    u8g2.setDrawColor(col);
  }
}

// Рядок статусу праворуч: [BT] [Wi-Fi] 75% [▮▮▮ ]. Повертає x лівого краю.
int uiStatus(int right) {
  u8g2.setDrawColor(1);
  int pct = getBatteryPercent();
  int bx = right - 17;
  uiBattery(bx, 1, 18, 9);
  char b[6]; snprintf(b, sizeof b, "%d%%", pct);
  u8g2.setFont(u8g2_font_4x6_tf);
  int x = bx - (vs.batPercent ? 2 + u8g2.getStrWidth(b) : 0);
  if (vs.batPercent) u8g2.drawStr(x, 8, b);
  x -= 3;
#ifndef UI_NO_NET_STATUS
  extern bool btEnabled();
  if (netState() == NET_CONNECTED) { x -= 9; u8g2.drawXBM(x, 2, 9, 7, ST_WIFI); x -= 2; }
  else if (netApOn()) { x -= 9; u8g2.drawXBM(x, 2, 9, 7, ST_AP); x -= 2; }
  if (btEnabled()) { x -= 5; u8g2.drawXBM(x, 1, 5, 9, ST_BT); x -= 2; }
#endif
  if (audioEar()) { x -= 7; u8g2.drawHLine(x + 2, 1, 3); u8g2.drawPixel(x + 1, 2); u8g2.drawPixel(x + 5, 2); u8g2.drawVLine(x, 3, 5); u8g2.drawVLine(x + 6, 3, 5); u8g2.drawVLine(x + 1, 5, 4); u8g2.drawVLine(x + 5, 5, 4); x -= 2; }      // звук слухає телефон
#if HAS_PSRAM                                                       // справи у фоні: завантаження й таймер видно з будь-якого екрана
  extern bool timerRunning(); const uint32_t t = millis();
  if (dlCount()) { x -= 7; const int k = t / 110 % 4; u8g2.drawVLine(x + 3, 1 + max(0, k - 1), 4); u8g2.drawHLine(x + 1, 3 + k - max(0, k - 2), 5); u8g2.drawHLine(x + 2, 4 + k - max(0, k - 2), 3); u8g2.drawHLine(x, 9, 7); x -= 2; }
  { extern bool musicBack(); if (musicBack()) { x -= 6; const int k = t / 260 & 1; u8g2.drawVLine(x + 3, 1 + k, 7); u8g2.drawPixel(x + 4, 2 + k); u8g2.drawPixel(x + 5, 3 + k); u8g2.drawBox(x, 7 + k, 3, 2); u8g2.drawPixel(x + 1, 6 + k); x -= 2; } }
  if (timerRunning()) { x -= 7; u8g2.drawHLine(x + 2, 1, 3); u8g2.drawHLine(x + 2, 8, 3); u8g2.drawVLine(x, 3, 4); u8g2.drawVLine(x + 6, 3, 4); u8g2.drawPixel(x + 1, 2); u8g2.drawPixel(x + 5, 2); u8g2.drawPixel(x + 1, 7); u8g2.drawPixel(x + 5, 7); const float a = t / 1000.0f * 1.5708f; u8g2.drawLine(x + 3, 5, x + 3 + (int)roundf(cosf(a) * 2), 5 + (int)roundf(sinf(a) * 2)); x -= 2; }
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

void uiCenterFit(int cx, int y, const char* s, int maxW) { int w = uiUTF8Width(s); if (w > maxW) uiTextFit(cx - maxW / 2, y, s, maxW); else uiDrawUTF8(cx - w / 2, y, s); }
void uiCenterStr(int y, const char* s) { uiCenterFit(64, y, s, 128); }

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

int uiPageX(int page, float pos) {
  float r = roundf(pos); if (fabsf(pos - r) * 128 < 3.5f) pos = r;   // останні пікселі пружини: край сусідньої сторінки світився крапками
  return (int)roundf((page - pos) * 128);
}
// Вибраний рядок із довгою назвою: пауза → плавно до кінця → пауза → плавно назад
static bool menuDraw = false;                      // список у бічній панелі: до кутка не дістає
static int clipT = 0, clipB = 64, clipR = 128;     // межі списку, що малюється зараз
void uiTextRow(int x, int y, const char* s, int maxW, bool sel) {
  static uint32_t t0 = 0; static uint32_t key = 0;
  int w = uiUTF8Width(s);
  if (!sel || w <= maxW || vs.animSpeed == 3) { uiTextFit(x, y, s, maxW); return; }
  uint32_t h = 2166136261u; for (const char* p = s; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  if (h != key) { key = h; t0 = millis(); }
  int extra = w - maxW; uint32_t go = extra * 28, pause = 900, e = (millis() - t0) % (2 * (go + pause));
  float k = e < pause ? 0 : e < pause + go ? (float)(e - pause) / go : e < 2 * pause + go ? 1 : 1 - (float)(e - 2 * pause - go) / go;
  u8g2.setClipWindow(x, clipT, min(clipR, x + maxW), clipB);
  uiDrawUTF8(x - (int)roundf(extra * easeInOutQuad(k)), y, s);
  u8g2.setClipWindow(0, clipT, clipR, clipB);
}

// ══ Список ════════════════════════════════════════════════════════════════════
bool uiListInput(UiList& l) {
  if (l.count <= 0) return false;
  int old = l.idx;
  if (keyRepeat(BTN_UP)) { if (l.idx > 0) l.idx--; else if (l.wrap && keyPressed(BTN_UP)) l.idx = l.count - 1; }
  if (keyRepeat(BTN_DOWN)) { if (l.idx < l.count - 1) l.idx++; else if (l.wrap && keyPressed(BTN_DOWN)) l.idx = 0; }
  ptrList(l, menuDraw ? 40 : 0);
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
  // з кінця на початок список швидко, але видимо перемотується, а курсор їде разом із ним у межах екрана
  animTo(l.scroll, want, 0.45f);
  if (fabsf(want - l.scroll) < 0.04f) l.scroll = want;
  l.cur = constrain(l.cur, l.scroll - 0.5f, l.scroll + vis - 0.5f);
  springTo(l.cur, l.vel, (float)l.idx, 360, 36);   // майже критичне згасання: без відскоку за край

  bool bar = l.count > vis;
  int right = l.w - (bar ? 6 : 1);      // ширина рядка (місце під смугу прокрутки)
  int areaH = vis * l.rowH;
  clipT = l.top; clipB = min(64, l.top + areaH);
  u8g2.setClipWindow(0, clipT, clipR = l.w, clipB);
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
  // рядок зі значком (17 px): бульбашка на піксель нижча за крок, а значки мають по пікселю відступу — сусіди її не торкаються
  const int bh = l.rowH >= 17 && !l.two ? l.rowH - 1 : l.rowH;
#if defined(GAMEOS_EMU)
  if (l.t0 && millis() - l.t0 > 700 && l.scroll == want && fabsf(l.cur - l.idx) < 0.01f) { extern void rowCheck(int, int, int, int, int); rowCheck(cy, bh, right, clipT, clipB); }
#endif
  u8g2.setDrawColor(2);
  if (outline) u8g2.drawRFrame(0, cy, right, bh, 3);
  else uiXorBox(0, cy, right, bh, 2);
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
        int edge = (int)(easeOutCubic(p) * l.w);
        int y = l.top + k * l.rowH;
        u8g2.drawBox(edge, y, l.w - edge, l.rowH);
      }
      u8g2.setDrawColor(1);
    }
  }
  u8g2.setMaxClipWindow(); clipT = 0; clipB = 64; clipR = 128;
  if (bar) uiScrollbar(l.w - 3, l.top + 1, areaH - 2, (int)roundf(l.scroll), vis, l.count);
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
// «Хвиля» XOR розходиться колом від точки, а останній кадр той самий, тільки інверсію вже додає драйвер екрана.
static uint32_t invT = 0; static bool invOn = false; static int invCx = 64, invCy = 32;
void uiInvertAnimate(bool on, int cx, int cy) {
  invOn = on; invCx = cx; invCy = cy;
  if (vs.animSpeed == 3) { u8g2.setInvert(on); invT = 0; return; }
  invT = uiStamp();
}
// «Увімкнення телевізора»: зображення відкривається з лінії посередині
static uint32_t revealT = 0;
void uiRevealStart() { if (vs.animSpeed != 3) revealT = uiStamp(); }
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
  if (e >= 1.0f) { u8g2.setInvert(invOn); invT = 0; return; }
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

static uint32_t noteT = 0; static uint16_t noteMs = 0; static void (*noteGo)() = nullptr;
void uiNotify(const char* text, const uint8_t* icon, uint32_t color, void (*open)(), uint16_t ms) { if (text) uiToast(text, icon, ms); light(color, LF_BEAT, 1500); noteT = uiStamp(); noteMs = ms + 1500; noteGo = open; }
bool uiNotifyOpen() { if (!noteT || !noteGo || millis() - noteT > noteMs) return false; void (*f)() = noteGo; noteGo = nullptr; noteT = 0; if (toastDur) toastStart = millis() - toastDur; f(); return true; }      // відкрили — картка ховається
void uiToast(const char* text, const uint8_t* icon, uint16_t ms) {
  strlcpy(toastText, text, sizeof(toastText));
  static const float K[3] = {0.6f, 1.0f, 1.7f};
  toastIcon = icon; toastStart = millis(); toastDur = (uint32_t)(ms * K[vs.toastTime > 2 ? 1 : vs.toastTime]);
}

// Заокруглений прямокутник, що може виглядати з-за верхнього краю (U8g2 від'ємних координат не розуміє)
static void uiClipRBox(int x, int y, int w, int h, int r) {
  for (int i = 0; i < h; i++) {
    int yy = y + i; if (yy < 0 || yy > 63) continue;
    int d = min(i, h - 1 - i), in = d >= r ? 0 : r - (int)roundf(sqrtf((float)r * r - (r - d - 0.5f) * (r - d - 0.5f)));
    int x0 = max(0, x + in), x1 = min(128, x + w - in); if (x1 > x0) u8g2.drawHLine(x0, yy, x1 - x0);
  }
}

// ══ «Ти що, з глузду з'їхав?» ═════════════════════════════════════════════════
// Понад 300 мА (Settings → Battery → Power warning) від акумулятора — згори вниз головою вилазить персонаж і каже, скільки приставка їсть.
#if __has_include("../apps/local_art.h")
#include "../apps/local_art.h"
#else
#define HOG_OWN 1
static const uint8_t HOG_W = 40, HOG_H = 34;
#endif
static uint32_t hogT = 0; static char hogText[96] = ""; static const uint32_t HOG_MS = 6000;
void uiHogSay(const char* text) { hogT = uiStamp(); strlcpy(hogText, text, sizeof hogText); audioTone(330, 90); audioTone(262, 90); audioTone(196, 160); }
void uiHogShow(float mA) { char b[96]; snprintf(b, sizeof b, "Are you f*cking crazy? The power consumption is about %d mA!", (int)roundf(mA)); uiHogSay(b); }
bool uiHogActive() { return hogT != 0; }
// Точка персонажа: -1 — прозоро, 0 — чорна, 1 — біла
static int hogPx(int x, int y, bool talk, bool blink) {
#if HOG_OWN
  // запасний персонаж: батарейка з обличчям, догори дриґом
  auto in = [&](int bx, int by, int w, int h) { return x >= bx && x < bx + w && y >= by && y < by + h; };
  auto rr = [&](int bx, int by, int w, int h, int r) { if (!in(bx, by, w, h)) return false; int dx = max(max(bx + r - x, x - (bx + w - 1 - r)), 0), dy = max(max(by + r - y, y - (by + h - 1 - r)), 0); return dx * dx + dy * dy <= r * r + 1; };
  if (rr(2, -8, 36, 36, 6) || rr(14, 26, 12, 5, 2)) {
    if (blink) { if (in(9, 18, 7, 2) || in(24, 18, 7, 2)) return 0; }
    else { if (in(11, 17, 2, 2) || in(26, 17, 2, 2)) return 1; if (in(9, 15, 7, 7) || in(24, 15, 7, 7)) return 0; }
    for (int k = 0; k < 6; k++) if (in(8 + k, 23 + k / 2, 2, 2) || in(30 - k, 23 + k / 2, 2, 2)) return 0;      // зведені брови
    return talk ? !rr(14, 3, 12, 8, 3) : !in(14, 8, 12, 2);
  }
  return rr(0, -10, 40, 40, 8) || rr(12, 26, 16, 7, 3) ? 0 : -1;
#else
  (void)talk; (void)blink; if (x < 0 || y < 0 || x >= HOG_W || y >= HOG_H) return -1;
  const int k = y * ((HOG_W + 7) / 8) + (x >> 3), b = x & 7; return HOG_MASK[k] >> b & 1 ? HOG_ART[k] >> b & 1 : -1;
#endif
}
// Вистава: визирає — стрибає вниз, розтягуючись, — гойдається, як маятник, — говорить — присідає і злітає вгору
void uiHogDraw() {
  if (!hogT) return;
  const uint32_t e = millis() - hogT; if (e > HOG_MS) { hogT = 0; return; }
  const uint32_t OUT = HOG_MS - 420; float t;
  if (e < 200) t = 0.34f * easeOutCubic(e / 200.0f);
  else if (e < 620) t = 0.34f + 0.03f * sinf(e / 45.0f);                        // визирнув і роззирається
  else if (e < 1000) t = 0.34f + 0.66f * easeOutBack((e - 620) / 380.0f);
  else if (e < OUT) t = 1 + 0.10f * expf((1000.0f - e) / 260.0f) * sinf((e - 1000) / 48.0f);
  else { float k = (e - OUT) / 420.0f; t = k < 0.3f ? 1 + 0.12f * sinf(k / 0.3f * 1.5708f) : 1.12f * (1 - easeInOutQuad((k - 0.3f) / 0.7f)); }
  const float sy = max(1.0f, min(t, 1.18f)); const int ay = t < 1 ? (int)roundf((t - 1) * (HOG_H + 2)) : 0;
  const float swing = e < 620 ? sinf(e / 90.0f) * 2 : (sinf((e - 620) / 170.0f) * 6 * expf((620.0f - e) / 700.0f) + sinf(e / 430.0f) * 1.1f);
  const int ax = 127 - HOG_W;
  const bool talk = e > 1100 && e < 3700 && (e / 120) & 1, blink = e % 1700 < 120;
  u8g2.setFontMode(1);
  for (int yy = 0; yy < 64; yy++) {
    const int y = (int)((yy - ay) / sy); if (y >= HOG_H) break;
    const int dx = (int)roundf(swing * y / HOG_H);                              // що нижче від стелі, то більший розмах
    for (int x = 0; x < HOG_W; x++) { int c = hogPx(x, y, talk, blink), xx = ax + x + dx; if (c < 0 || xx < 0 || xx > 127) continue; u8g2.setDrawColor(c); u8g2.drawPixel(xx, yy); }
  }
  // пил зі стелі: сиплеться, коли персонаж пробивається
  u8g2.setDrawColor(1);
  for (int k = 0; k < 14; k++) { float q = ((int)e - 600 - k * 14) / 1000.0f; if (q <= 0 || q > 0.75f) continue; int x = ax + (k * 37) % HOG_W + (int)(((k * 13) % 9 - 4) * q * 5), y = (int)(q * 12 + q * q * 105); if (y < 64 && x >= 0 && x < 128) { u8g2.drawPixel(x, y); if (k & 1 && x < 127) u8g2.drawPixel(x + 1, y); } }
  if (e > 200 && e < 620 && (e / 90) & 1) { u8g2.setFont(u8g2_font_7x13B_tf); u8g2.setDrawColor(0); u8g2.drawBox(ax - 11, 2, 9, 13); u8g2.setDrawColor(1); u8g2.drawStr(ax - 10, 13, "!"); }
  // хмаринка: виростає з рота, літери з'являються по одній
  const float b = e < 950 ? 0 : e > OUT ? 1 - min(1.0f, (e - OUT) / 150.0f) : easeOutBack(min(1.0f, (e - 950) / 260.0f)); if (b < 0.12f) return;
  u8g2.setFont(u8g2_font_4x6_tf); const int full = ax - 7, rows = uiWrapCount(hogText, full - 8), H = min(58, rows * 8 + 9);
  const int bw = (int)(full * min(b, 1.0f)), bh = (int)(H * min(b, 1.0f)), bx = full + 1 - bw, by = 3 + (int)roundf(sinf(e / 380.0f)); 
  u8g2.setDrawColor(0); uiClipRBox(bx - 2, by - 2, bw + 4, bh + 4, 5); u8g2.setDrawColor(1); if (bh > 9 && bw > 9) u8g2.drawRFrame(bx, by, bw, bh, 4);
  if (b > 0.9f && b <= 1.001f) {
    for (int k = 0; k < 4; k++) { int y0 = by + 12 + k, n = 7 - 2 * k; u8g2.setDrawColor(0); u8g2.drawVLine(bx + bw - 1 + k, y0, n); u8g2.setDrawColor(1); u8g2.drawPixel(bx + bw - 1 + k, y0); u8g2.drawPixel(bx + bw - 1 + k, y0 + n - 1); }     // хвостик до рота
    char s[96]; strlcpy(s, hogText, sizeof s); int vis = constrain((int)((int)e - 1100) / 28, 0, (int)strlen(s)); s[vis] = 0;
    uiDrawWrapped(bx + 5, by + 9, full - 8, 8, s, 0, by + bh);
  }
  u8g2.setDrawColor(1);
}

// Частота кадрів — цифри в лівому нижньому кутку просто поверх картинки: вони нічого не зсувають і не змінюють.
// Рядок потім повертається, як був: екран далі малює поверх свого кадру.
static uint8_t fpsRow[128]; static bool fpsDrawn = false;
static void drawFps() {
  static const uint8_t D[10][5] = {{7,5,5,5,7},{2,3,2,2,7},{7,4,7,1,7},{7,4,6,4,7},{5,5,7,4,4},{7,1,7,4,7},{7,1,7,5,7},{7,4,4,2,2},{7,5,7,5,7},{7,5,7,4,7}};
  if (kbShown()) return;                                      // на клавіатурі в цьому кутку клавіша
  uint8_t* row = u8g2.getBufferPtr() + 7 * 128; memcpy(fpsRow, row, 128); fpsDrawn = true;      // нижні 8 рядків: біт 0 — рядок 56, біт 7 — рядок 63
  char b[6]; int n = snprintf(b, sizeof b, "%u", min(999u, (unsigned)u8g2.fps()));
  for (int x = 0; x <= n * 4; x++) row[x] &= 0x01;
  for (int i = 0; i < n; i++) for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) if (D[b[i] - '0'][r] >> c & 1) row[i * 4 + c] |= 4 << r;
}
void uiOverlayUndo() { if (fpsDrawn) { memcpy(u8g2.getBufferPtr() + 7 * 128, fpsRow, 128); fpsDrawn = false; } }

// Підключили кабель: знизу виїжджає картка, батарея наливається до свого відсотка, по ній біжать хвилі
static uint32_t chT = 0; void uiChargeShow() { if (vs.animSpeed != 3) chT = uiStamp(); }
static void drawCharge() {
  if (!chT) return; const uint32_t e = millis() - chT; if (e > 2500) { chT = 0; return; }
  const float t = e < 340 ? easeOutBack(e / 340.0f) : e > 2200 ? 1 - easeInOutQuad((e - 2200) / 300.0f) : 1; const int w = 92, h = 28, x = (128 - w) / 2, y = 64 - (int)roundf(min(1.08f, t) * (h + 4)); if (y > 63) return;
  auto cut = [&](int bx, int by, int bw, int bh) { if (by < 64) u8g2.drawBox(bx, by, bw, min(bh, 64 - by)); };
  u8g2.setDrawColor(0); cut(x - 2, y - 2, w + 4, h + 6); u8g2.setDrawColor(1); u8g2.setClipWindow(0, 0, 128, 64); u8g2.drawRFrame(x, y, w, h, 5); u8g2.drawRFrame(x + 1, y + 1, w - 2, h - 2, 4);
  const int bx = x + 8, by = y + 7, bw = 36, bh = 14, pct = getBatteryPercent(); u8g2.drawRFrame(bx, by, bw, bh, 3); u8g2.drawBox(bx + bw, by + 4, 2, 6);
  const float k = easeOutCubic(constrain((e - 250.0f) / 900.0f, 0.0f, 1.0f)); const int fw = (int)((bw - 4) * k * pct / 100);
  for (int r = 0; r < bh - 4; r++) { const int ww = constrain(fw + (pct < 97 ? (int)roundf(sinf(e / 110.0f + r * 0.8f) * 1.4f) : 0), 0, bw - 4); if (ww) u8g2.drawHLine(bx + 2, by + 2 + r, ww); }
  u8g2.setDrawColor(2); static const uint16_t B[10] = {0x30, 0x38, 0x1c, 0x0e, 0x7f, 0x7f, 0x38, 0x1c, 0x0e, 0x06}; if ((e / 260) % 4 || e > 1300) for (int r = 0; r < 10; r++) for (int c = 0; c < 7; c++) if (B[r] >> c & 1) u8g2.drawPixel(bx + 14 + c, by + 2 + r); u8g2.setDrawColor(1);
  for (int q = 0; q < 3; q++) { const float p = fmodf(e / 700.0f + q / 3.0f, 1.0f); u8g2.drawBox(x + 2 + (int)(p * 5), by + 3 + q * 4, 2, 1); }      // заряд тече з кабелю
  char b[8]; snprintf(b, sizeof b, "%d%%", (int)roundf(pct * k)); u8g2.setFontMode(1); u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(x + 52, y + 15, b); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x + 52, y + 23, powerInfo().state == PWR_PLUGGED ? "on cable" : "charging"); u8g2.setMaxClipWindow();
}

bool uiLit() { extern uint32_t linkWaveT; return (toastDur && noteT && millis() - noteT < noteMs) || linkWaveT || chT || hogT; }
void uiOverlay() {
  uint32_t now = millis();
  if (vs.showFps) drawFps();                                 // під усім іншим: вікна й шторки лягають поверх
  drawCharge(); { extern void friendsOverlay(); friendsOverlay(); }
  if (toastDur) {
    uint32_t e = now - toastStart;
    if (e >= toastDur + 220) toastDur = 0;
    else {
      // Картка виїжджає згори цілком (з нижньою стінкою і відступами); довгий текст переноситься на другий рядок
      float t = e < 300 ? easeOutBack(e / 300.0f) : e > toastDur ? 1.0f - easeInOutQuad((e - toastDur) / 220.0f) : 1.0f;
      u8g2.setFont(UI_FONT); u8g2.setFontMode(1);
      int ix = toastIcon ? 19 : 0, room = 110 - ix, fw = uiUTF8Width(toastText), lines = min(2, uiWrapCount(toastText, room));
      int tw = (lines == 1 ? min(room, fw) : room) + 14 + ix, h = lines == 1 ? 19 : 27, x = (128 - tw) / 2;
      int y = (int)roundf(-(h + 2) + min(t, 1.12f) * (h + 5));                      // спокій: y = 3
      u8g2.setDrawColor(0); uiClipRBox(x - 2, y - 2, tw + 4, h + 4, 5);
      u8g2.setDrawColor(1); uiClipRBox(x, y, tw, h, 4);
      u8g2.setDrawColor(0);
      if (toastIcon && y + (h - 16) / 2 >= 0) u8g2.drawXBM(x + 5, y + (h - 16) / 2, 16, 16, toastIcon);
      const char* ls; int len; const char* p = toastText;
      for (int k = 0; k < lines && p; k++) { p = uiWrapNext(p, room, ls, len); int by = y + (lines == 1 ? 13 : 12 + k * 10); if (by > 7) uiDrawN(x + 7 + ix, by, ls, len); }
      int left = (int)((tw - 12) * (1 - min(1.0f, (float)e / toastDur))); if (left > 0 && y + h > 3) u8g2.drawHLine(x + 6, y + h - 2, left);   // скільки ще видно
      u8g2.setDrawColor(1);
    }
  }
  uiHogDraw();
  drawHoldSheet();
  drawInvertRipple();
  drawReveal();
  ptrDraw();           // курсор мишки
}

void uiScreenMove(int& was, int now, int home) { if (navJustEntered()) was = now; if (was == now) return; u8g2.startTransition(now == home || (now < was && was != home) ? -1 : 1); was = now; }

// ══ Модальні вікна ════════════════════════════════════════════════════════════
static const int DLG_W = 120;
static void dialogFrame(const char* title, float t, int H) {
  // вікно розкривається з центру; за край екрана не виходить навіть на піку пружини
  t = min(t, 1.03f);
  int w = min(124, (int)(DLG_W * t)), h = min(62, (int)(H * t));
  int x = 64 - w / 2, y = 32 - h / 2;
  u8g2.setDrawColor(0); uiClipRBox(x - 2, y - 2, w + 4, h + 4, 6);
  u8g2.setDrawColor(1); if (w > 10 && h > 10) u8g2.drawRFrame(x, y, w, h, 4);
  if (t > 0.9f) {
    u8g2.drawRBox(x, y, w, 13, 4); u8g2.drawBox(x, y + 7, w, 6);
    u8g2.setDrawColor(0); u8g2.setFontMode(1); u8g2.setFont(UI_FONT);
    uiCenterFit(x + w / 2, y + 10, title, w - 10);
    u8g2.setDrawColor(1);
  }
}

// Фон під діалогом: рідкі крапки (кожен 4-й піксель) — контури видно, але вони не конкурують із вікном
static void dimBackground(uint8_t* bg) {
  for (int i = 0; i < 1024; i++) bg[i] &= (i & 1) ? 0x00 : 0x55;
}

// Маленька картинка в заголовку вікна (9×9, темним по світлому): кошик відкривається, стрілка падає в лоток, коло перезапуску крутиться, знак питання хитається
static void dialogIcon(const char* title, int x, int y, uint32_t e) {
  auto has = [&](std::initializer_list<const char*> l) { for (const char* w : l) if (!strncasecmp(title, w, strlen(w))) return true; return false; };
  const float c = (e % 1600) / 1600.0f; u8g2.setDrawColor(0);
  if (has({"Delete", "Erase", "Clear", "Remove", "Format", "Forget", "Discard", "Factory", "Files too", "mkfs", "High scores", "Reset"})) {
    const int lid = c < 0.5f ? (int)roundf(sinf(c * 2 * 3.1416f) * 3) : 0;                                                       // кришка підскакує
    u8g2.drawLine(x, y + 2 - lid, x + 8, y + 2 - lid / 3); u8g2.drawHLine(x + 3, y + 1 - lid * 2 / 3, 3); u8g2.drawFrame(x + 1, y + 4, 7, 6); u8g2.drawVLine(x + 4, y + 5, 4);
    if (lid) { u8g2.setDrawColor(1); u8g2.drawHLine(x + 2, y + 4, 5); u8g2.setDrawColor(0); }
  } else if (has({"Restart", "Update", "Power"})) {
    const float a = e / 260.0f; for (int i = 0; i < 9; i++) { const float b = a + i * 0.6f; u8g2.drawPixel(x + 4 + (int)roundf(cosf(b) * 4), y + 5 + (int)roundf(sinf(b) * 4)); } const float b = a + 5.4f; u8g2.drawBox(x + 3 + (int)roundf(cosf(b) * 4), y + 4 + (int)roundf(sinf(b) * 4), 3, 3);
  } else if (has({"Install", "Overwrite"})) {
    const int d = (int)(c * 2 * 6) % 6; u8g2.setClipWindow(x, y, x + 9, y + 8); u8g2.drawVLine(x + 4, y + d - 5, 5); u8g2.drawTriangle(x + 1, y + d, x + 8, y + d, x + 4, y + d + 4); u8g2.setMaxClipWindow(); u8g2.drawHLine(x, y + 9, 9); u8g2.drawVLine(x, y + 7, 2); u8g2.drawVLine(x + 8, y + 7, 2);
  } else { const int d = c < 0.4f ? (int)roundf(sinf(c * 5 * 3.1416f) * 1.4f) : 0; u8g2.setFont(u8g2_font_helvB08_tr); u8g2.drawStr(x + 2 + d, y + 9, "?"); }
  u8g2.setDrawColor(1);
}

// Коротка підказка не закриває заголовок вікна, що відкрилось під нею; справжні повідомлення лишаються
static void toastAway() { const uint32_t now = millis(); if (toastDur && now - toastStart < toastDur && !(noteT && now - noteT < noteMs)) toastStart = now - toastDur; }
bool uiConfirm(const char* title, const char* l1, const char* l2) {
  toastAway();
  // фон — поточний кадр, затемнений сіткою
  uint8_t* buf = u8g2.getBufferPtr();
  static uint8_t bg[1024]; memcpy(bg, buf, 1024);
  dimBackground(bg);
  uint32_t t0 = millis();
  int sel = 0; float selX = 0, selV = 0;                 // спершу NO: випадкове подвійне A нічого не видалить
  keyConsumeAll();
  for (;;) {
    uiFrameBegin();
    systemLoop();
    float t = easeOutBack(min(1.0f, (millis() - t0) / 220.0f));
    memcpy(buf, bg, 1024);
    dialogFrame(title, t, 62);
    if (t > 0.95f) {
      u8g2.setFont(UI_FONT); if (uiUTF8Width(title) < 84) dialogIcon(title, 8, 2, millis() - t0);
      // y: 1–14 заголовок, 16–39 текст, 43–56 кнопки, 62 — стінка вікна
      u8g2.setFont(UI_FONT); u8g2.setFontMode(1);
      if (l2) { uiCenterFit(64, 26, l1, 110); uiCenterFit(64, 37, l2, 110); }
      else if (uiUTF8Width(l1) <= 110) uiCenterFit(64, 32, l1, 110);
      else { const char* ls; int len; const char* p = uiWrapNext(l1, 108, ls, len); char a[100]; strlcpy(a, ls, min((int)sizeof a, len + 1)); uiCenterFit(64, 26, a, 110); if (p) uiCenterFit(64, 37, p, 110); }
      springTo(selX, selV, (float)sel, 300, 24);
      u8g2.drawRFrame(11, 43, 49, 14, 4); u8g2.drawRFrame(68, 43, 49, 14, 4);
      uiCenterFit(35, 53, "No", 40); uiCenterFit(92, 53, "Yes", 40);
      uiXorBox(11 + (int)roundf(constrain(selX, -0.04f, 1.04f) * 57), 43, 49, 14, 3);
    }
    u8g2.sendBuffer();
    { const int o = ptrOver(11, 43, 49, 14) ? 0 : ptrOver(68, 43, 49, 14) ? 1 : sel; if (o != sel) { sel = o; audioEvent(SND_NAV); } }
    if (keyPressed(BTN_LEFT) || keyPressed(BTN_RIGHT)) { sel ^= 1; audioEvent(SND_NAV); }
    if (keyPressed(BTN_A)) { audioEvent(sel ? SND_SELECT : SND_BACK); keyConsumeAll(); u8g2.startTransition(0, 180); return sel == 1; }
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); keyConsumeAll(); u8g2.startTransition(0, 180); return false; }
    frameLimiter();
  }
}

void uiMessage(const char* title, const char* l1, const char* l2, uint16_t ms) {
  toastAway();
  uint8_t* buf = u8g2.getBufferPtr();
  static uint8_t bg[1024]; memcpy(bg, buf, 1024);
  dimBackground(bg);
  uint32_t t0 = millis();
  keyConsumeAll();
  while (millis() - t0 < ms) {
    uiFrameBegin();
    systemLoop();
    float t = easeOutBack(min(1.0f, (millis() - t0) / 220.0f));
    memcpy(buf, bg, 1024);
    dialogFrame(title, t, l2 ? 48 : 40);
    if (t > 0.95f) {
      u8g2.setFont(UI_FONT); u8g2.setFontMode(1);
      uiCenterFit(64, l2 ? 34 : 38, l1, 110);
      if (l2) uiCenterFit(64, 46, l2, 110);
      const int left = (int)(88 * (1 - (millis() - t0) / (float)ms)); if (left > 0) u8g2.drawHLine(64 - left / 2, l2 ? 52 : 48, left);      // скільки ще висітиме
    }
    u8g2.sendBuffer();
    if (millis() - t0 > 300 && (keyPressed(BTN_A) || keyPressed(BTN_B))) break;
    frameLimiter();
  }
  keyConsumeAll(); u8g2.startTransition(0, 180);
}

// ══ Меню дій ══════════════════════════════════════════════════════════════════
// Панель виїжджає справа поверх екрана; під нею екран «пригасає».
static struct { bool on; UiList l; float x, vx; int n; const char* title; uint32_t seen; } mn;      // seen — коли екран востаннє малював меню
void uiMenuOpen(int sel, const char* title) { mn.on = true; mn.title = title; mn.l = UiList(); mn.l.idx = sel; mn.l.cur = sel; mn.x = 0; mn.vx = 0; mn.n = 0; mn.seen = millis(); holdSeenT = 0; audioEvent(SND_SELECT); keyConsumeAll(); }
void uiMenuClose() { mn.on = false; }
void uiMenuCancel() { mn.on = false; mn.x = mn.vx = 0; }
// Відкрите меню забирає всі кнопки. Якщо екран перестав його малювати (видалили останній файл теки, список спорожнів), воно закривається саме — інакше приставка «зависла» б
bool uiMenuActive() { if ((mn.on || mn.x > 0.02f) && millis() - mn.seen > 500) uiMenuCancel(); return mn.on || mn.x > 0.02f; }
static void menuRow(int i, int y, bool, void* c) {
  const UiMenuItem& it = ((const UiMenuItem*)c)[i];
  u8g2.setFont(UI_FONT);
  int r = 121;
  if (it.value && *it.value) { int w = min(44, uiUTF8Width(it.value)); uiTextFit(r - w, y + 9, it.value, 44); r -= w + 3; }
  uiTextFit(45, y + 9, it.name, r - 45);
}
int uiMenuRun(const UiMenuItem* it, int n) {
  if (!mn.on && mn.x <= 0.02f) return -1;
  mn.seen = millis();
  springTo(mn.x, mn.vx, mn.on ? 1.0f : 0.0f, 300, 30);
  int r = -1; mn.n = n; mn.l.count = n;                    // і під час заїзду: рядків рівно стільки, скільки дали
  if (n <= 0) { uiMenuCancel(); return -1; }
  if (mn.l.idx >= n) { mn.l.idx = n - 1; mn.l.cur = n - 1; }
  if (mn.on) {
    mn.l.count = n; mn.l.top = 13; mn.l.rowH = 12; mn.l.visible = 4; mn.l.wrap = true;
    menuDraw = true; uiListInput(mn.l); menuDraw = false;
    if (keyPressed(BTN_A)) { r = mn.l.idx; audioEvent(SND_SELECT); keyConsume(BTN_A); }
    else if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { mn.on = false; r = -2; audioEvent(SND_BACK); }
    else if (keyPressed(BTN_RIGHT)) { r = mn.l.idx; audioEvent(SND_SELECT); keyConsume(BTN_RIGHT); }
  }
  int px = 128 - (int)roundf(constrain(mn.x, 0.0f, 1.0f) * 88);
  if (px > 126) return r;
  uint8_t* b = u8g2.getBufferPtr();
  for (int pg = 0; pg < 8; pg++) for (int x = 0; x < px; x++) b[pg * 128 + x] &= (x & 1) ? 0x55 : 0xAA;    // пригасити сіткою
  static uint8_t left[1024]; memcpy(left, b, 1024);
  // панель малюємо на місці (x = 40) у чистому буфері й зсуваємо вправо на px - 40
  memset(b, 0, 1024);
  u8g2.setFont(u8g2_font_5x7_tf); u8g2.setDrawColor(1); u8g2.drawStr(45, 9, mn.title ? mn.title : "Menu"); u8g2.drawHLine(42, 11, 86);
  if (mn.title && !strcmp(mn.title, "Paused") && (millis() / 600) & 1) { u8g2.drawBox(116, 2, 2, 7); u8g2.drawBox(120, 2, 2, 7); }
  menuDraw = true; uiListDraw(mn.l, menuRow, (void*)it); menuDraw = false;
  int sh = px - 40;
  for (int pg = 0; pg < 8; pg++) {
    uint8_t* row = b + pg * 128;
    if (sh > 0) memmove(row + px, row + 40, 128 - px);
    memcpy(row, left + pg * 128, px);
    row[px] = 0xFF; if (px > 0) row[px - 1] = 0;
  }
  return r;
}

// ══ Знімок екрана ═════════════════════════════════════════════════════════════
// Буфер екрана (сторінки по 8 рядків) → .vxi (рядки, молодший біт ліворуч): його показують Files, веб-меню і tools/usb.py
bool uiScreenshot(const char* name, const uint8_t* fb) {
  static uint8_t out[8 + 1024] = {'V', 'X', 'I', '1', 128, 0, 64, 0};
  if (!fb) fb = u8g2.getBufferPtr();
  memset(out + 8, 0, 1024);
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) if (fb[(y >> 3) * 128 + x] >> (y & 7) & 1) out[8 + y * 16 + (x >> 3)] |= 1 << (x & 7);
  LittleFS.mkdir("/shots");
  char base[41], p[FS_PATH]; strlcpy(base, name && *name ? name : "screen", sizeof base);
  for (char* c = base; *c; c++) if (*c == '/' || *c == '\\') *c = '_';
  int k = (int)strlen(base); while (k && (base[k - 1] & 0xC0) == 0x80 && k > 38) k--;            // не різати українську літеру навпіл
  int n = 1; do snprintf(p, sizeof p, "/shots/%s-%03d.vxi", base, n); while (LittleFS.exists(p) && ++n < 1000);
  File f = LittleFS.open(p, "w"); bool ok = f && f.write(out, sizeof out) == sizeof out; if (f) f.close();
  fsInvalidate();
  if (!ok) LittleFS.remove(p);
  audioEvent(ok ? SND_SELECT : SND_BACK); uiToast(ok ? "Saved to /shots" : "No space for it");
  return ok;
}
