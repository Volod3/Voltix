// GameOS — власні програми та ігри (.vap): один текстовий файл із назвою, іконкою, дозволами й кодом мовою Lua
// ──────────────────────────────────────────────────────────────────────────────
// Файл кладеться в /apps — з телефона через веб-меню, кабелем (tools/voltix.py put) або створюється тут («New app»).
// Опис формату і всіх функцій — docs/APPS.md. Програма не може завісити чи зламати приставку: пам'ять і час кожного
// виклику обмежені, помилка показується рядком коду, а піни, датчики, файли, мережа й фон — лише з дозволу.
#include "../games/engine.h"
#include "../system/inet.h"
#include "../system/net.h"
#include "../system/ai.h"
#include "../system/board.h"
#include "../system/expmod.h"
#include "../system/shell.h"
#include "../system/vap.h"
#include "../system/vgm.h"
#include "../system/library.h"
#include <time.h>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#if HAS_PSRAM && !defined(GAMEOS_EMU)
#include <esp_heap_caps.h>
#include <soc/soc_memory_layout.h>
#endif

bool editorOpen(const char* p, bool create); bool editorRun(); bool luaLint(lua_State* L, char* out, size_t n);      // lua_check.cpp
float chipTemp();

// ═══════════ Файл програми ═══════════════════════════════════════════════════
enum Perm : uint8_t { P_PINS = 1, P_SENSORS = 2, P_FILES = 4, P_NET = 8, P_BACK = 16, P_SYS = 32 }; static const int NPERM = VAP_PERMS;
static const char* const PERM_NAME[NPERM] = {"EXP pins, LED", "Sensors", "Files", "Wi-Fi, internet", "Background", "Commands"};
struct App { char file[FS_NAME]; char name[25], hint[17]; uint8_t icon[32]; uint8_t want; uint8_t allow; bool asked, ready; };      // ready — шапку вже прочитано
static const int MAX_APPS = HAS_PSRAM ? 40 : 16;
static App* app = nullptr; static int nApps = 0;
static bool gamesView = false; static const char* dirOf(bool games) { return games ? "/games" : "/apps"; }      // My games і My apps — той самий екран над двома теками
static void inDir(char* o, size_t n, const char* file, const char* sub = "") { snprintf(o, n, "%s%s/%s", dirOf(gamesView), sub, file); }
static bool isApp(const char* n) { size_t l = strlen(n); return l > 4 && (!strcasecmp(n + l - 4, ".vap") || (gamesView && vgmIs(n))); }
static char* trim(char* s) { while (*s == ' ' || *s == '\t') s++; char* e = s + strlen(s); while (e > s && (e[-1] == ' ' || e[-1] == '\r' || e[-1] == '\n' || e[-1] == '\t')) *--e = 0; return s; }
static void plain(App& a) { strlcpy(a.name, a.file, sizeof a.name); if (char* d = strrchr(a.name, '.')) *d = 0; }
static void readHeader(File& f, App& a) { VapHead* h = (VapHead*)bigAlloc(sizeof(VapHead)); a.ready = true; if (!h) return; vapHead(f, a.file, *h); strcpy(a.name, h->name); memcpy(a.icon, h->icon, 32); a.want = h->want; strlcpy(a.hint, h->hint, sizeof a.hint); free(h); }
// Дозволи: /apps/.perms, рядки «маска файл»
static void permsLoad() {
  char pp[24]; inDir(pp, sizeof pp, ".perms"); File f = LittleFS.open(pp); if (!f) return; char ln[100];
  while (f.available()) { size_t n = f.readBytesUntil('\n', ln, sizeof ln - 1); ln[n] = 0; char* sp = strchr(ln, ' '); if (!sp) continue; *sp++ = 0; for (int i = 0; i < nApps; i++) if (!strcmp(app[i].file, trim(sp))) { app[i].allow = atoi(ln); app[i].asked = true; } }
}
static void permsSave() {
  char pp[24]; inDir(pp, sizeof pp, ".perms"); File f = LittleFS.open(pp, "w"); if (!f) return;
  for (int i = 0; i < nApps; i++) if (app[i].asked) f.printf("%u %s\n", app[i].allow, app[i].file);
}
// Нова програма на місці стертої з тією ж назвою не успадковує її дозволів
void luaAppForget(const char* file) {
  for (int g = 0; g < 2; g++) { char p[24]; snprintf(p, sizeof p, "%s/.perms", dirOf(g)); File f = LittleFS.open(p, "r"); if (!f) continue; const size_t sz = min<size_t>(f.size(), 6000); char* all = (char*)bigAlloc(sz + 1); if (!all) return; all[f.read((uint8_t*)all, sz)] = 0; f.close(); String out; bool hit = false;
    for (const char* c = all; *c;) { const size_t n = strcspn(c, "\n"); const char* sp = (const char*)memchr(c, ' ', n); if (sp && strlen(file) == (size_t)(c + n - sp - 1) && !strncmp(sp + 1, file, c + n - sp - 1)) hit = true; else { out.concat(c, n); out += '\n'; } c += n + (c[n] ? 1 : 0); }
    free(all); if (hit) { f = LittleFS.open(p, "w"); if (f) f.write((const uint8_t*)out.c_str(), out.length()); f.close(); } }
}
static uint32_t appsGen = 0;
static void needHeader(App& a) { if (a.ready) return; char p[FS_PATH]; inDir(p, sizeof p, a.file); File f = LittleFS.open(p); if (f) readHeader(f, a); else a.ready = true; }
static void headersStep() { for (int i = 0; i < nApps; i++) if (!app[i].ready) { needHeader(app[i]); return; } }      // по одній за кадр: список відкривається миттєво
static void scanApps() {
  if (!app) app = (App*)bigCalloc(MAX_APPS * sizeof(App)); if (!app) return;
  if (appsGen == fsGen) return; appsGen = fsGen;              // на диску нічого не змінилось
  static App* old; static int nOld; old = (App*)bigAlloc(MAX_APPS * sizeof(App)); nOld = old ? nApps : 0; if (old) memcpy(old, app, nOld * sizeof(App)); nApps = 0;
  if (!LittleFS.exists(dirOf(gamesView))) LittleFS.mkdir(dirOf(gamesView));
  fsList(dirOf(gamesView), [](const char* b, bool dir, void*) {
    if (dir || !isApp(b) || strlen(b) >= FS_NAME) return true; App& a = app[nApps++]; memset(&a, 0, sizeof a);
    for (int i = 0; i < nOld; i++) if (!strcmp(old[i].file, b)) { a = old[i]; a.ready = false; a.asked = false; a.allow = 0; return nApps < MAX_APPS; }      // доки не перечитали — стара назва й іконка
    strlcpy(a.file, b, sizeof a.file); memcpy(a.icon, gamesView ? ICON_MYGAMES : ICON_APPS, 32); plain(a); return nApps < MAX_APPS; });
  free(old); old = nullptr;
  for (int i = 1; i < nApps; i++) { App t = app[i]; int j = i; while (j && strcasecmp(app[j - 1].file, t.file) > 0) { app[j] = app[j - 1]; j--; } app[j] = t; }
  permsLoad();
}

// ═══════════ Запущені програми ═══════════════════════════════════════════════
static const size_t MEM_MAX = HAS_PSRAM ? 512 * 1024 : 40 * 1024;
struct Run { lua_State* L; bool game; char file[FS_NAME]; char name[25]; uint8_t allow; size_t mem; int fast; uint32_t t0, bgT; bool back; char err[HAS_PSRAM ? 240 : 96]; };
static Run runs[3]; static Run* cur = nullptr; static Run* front = nullptr;     // cur — чий код виконується зараз
static bool drawing = false, wantExit = false; static uint32_t callT = 0; static bool tQuiet = false;      // tQuiet — перевірка йде у фоні

static void* luaMem(void* ud, void* p, size_t old, size_t n) {
  Run* r = (Run*)ud; if (!p) old = 0;
#if HAS_PSRAM && !defined(GAMEOS_EMU)
  const bool wasFast = p && esp_ptr_internal(p); if (!n) { if (wasFast) r->fast -= old; free(p); r->mem -= old; return nullptr; }
#else
  if (!n) { free(p); r->mem -= old; return nullptr; }
#endif
  if (n > old && r->mem + n - old > MEM_MAX) return nullptr;
#if HAS_PSRAM && !defined(GAMEOS_EMU)
  // Дрібне — у швидкій внутрішній пам'яті, доки її вдосталь: звертання до PSRAM у рази повільніше
  void* q = n <= 512 && r->fast < 56 * 1024 && ESP.getFreeHeap() > 70000 ? heap_caps_realloc(p, n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : nullptr;
  if (q) r->fast += (int)n - (wasFast ? (int)old : 0); else { q = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (q && wasFast) r->fast -= old; }
#else
  void* q = realloc(p, n);
#endif
  if (q) r->mem += n - old; return q;
}
static void guard(lua_State* L, lua_Debug*) { if (millis() - callT > (tQuiet ? 900u : 2000u)) luaL_error(L, "too slow (endless loop?)"); }
// Усе, що може кинути помилку Lua (навіть пошук функції), робиться всередині захищеного виклику: інакше вона поклала б систему
static int invoke(lua_State* L) {                             // (назва функції, dt) → чи є така функція
  const char* fn = (const char*)lua_touserdata(L, 1); lua_Number dt = lua_tonumber(L, 2);
  lua_pushglobaltable(L); lua_pushstring(L, fn); lua_rawget(L, -2);
  if (!lua_isfunction(L, -1)) { lua_pushboolean(L, 0); return 1; }
  lua_pushnumber(L, dt); lua_call(L, 1, 0); lua_pushboolean(L, 1); return 1;
}
static int hasFnC(lua_State* L) { lua_pushglobaltable(L); lua_pushstring(L, (const char*)lua_touserdata(L, 1)); lua_rawget(L, -2); lua_pushboolean(L, lua_isfunction(L, -1)); return 1; }
static bool finish(Run* r, int rc) {                          // розібрати результат lua_pcall
  cur = nullptr; bool ok = rc == LUA_OK;
  if (!ok) { const char* m = lua_type(r->L, -1) == LUA_TSTRING ? lua_tostring(r->L, -1) : nullptr; strlcpy(r->err, m ? m : "unknown error", sizeof r->err); Serial.printf("[app] %s: %s\n", r->file, r->err); }
  return ok;
}
static void arm(Run* r) { cur = r; callT = millis(); lua_sethook(r->L, guard, LUA_MASKCOUNT, 5000); }
static bool call(Run* r, const char* fn, float dt = 0) {      // false — помилка; відсутня функція помилкою не є
  arm(r); lua_pushcfunction(r->L, invoke); lua_pushlightuserdata(r->L, (void*)fn); lua_pushnumber(r->L, dt);
  bool ok = finish(r, lua_pcall(r->L, 2, 1, 0)); lua_settop(r->L, 0); return ok;
}
static bool hasFn(Run* r, const char* fn) {
  lua_pushcfunction(r->L, hasFnC); lua_pushlightuserdata(r->L, (void*)fn); bool y = lua_pcall(r->L, 1, 1, 0) == LUA_OK && lua_toboolean(r->L, -1); lua_settop(r->L, 0); return y;
}
static bool testing = false; static uint8_t tKeys = 0, tPrev = 0; static uint32_t tNow = 0; void luaTestDrop();      // перевірка програми ШІ: кнопки й час несправжні, назовні нічого не йде
static void need(lua_State* L, uint8_t p) { if (testing) return; if (!(cur->allow & p)) { int i = 0; while (!(p >> i & 1)) i++; luaL_error(L, "no permission: %s", VAP_PERM[i]); } }

// ── Функції для програм ─────────────────────────────────────────────────────
#define I(n) ((int)luaL_checknumber(L, n))
#undef F      // Arduino так позначає рядки у флеші
#define F(n) ((float)luaL_checknumber(L, n))
#define FN(name) static int name(lua_State* L)
static void needDraw(lua_State* L) { if (!drawing) luaL_error(L, "drawing works only inside draw()"); }
// Перевірка вигляду під час тесту: що за край, що налазить одне на одне. Це бачать і ті ШІ, що не розуміють картинок
struct TBox { int16_t x, y, w, h; char s[16]; }; static TBox tb[24]; static int nTb = 0, looksN = 0; static char looks[120] = "";
static void tHide(int x, int y, int w, int h) { for (int i = 0; i < nTb;) if (tb[i].x >= x - 2 && tb[i].y >= y - 2 && tb[i].x + tb[i].w <= x + w + 2 && tb[i].y + tb[i].h <= y + h + 2) tb[i] = tb[--nTb]; else i++; }
static void tText(int x, int y, int w, int h, const char* s) {
  if (!testing || !*s || nTb >= 24) return; char m[120] = "";
  if (x + w > 129) snprintf(m, sizeof m, "text \"%.24s\" is cut off on the right: it is %d px wide", s, w); else if (y < -1 || y + h > 66) snprintf(m, sizeof m, "text \"%.24s\" at y %d is outside the screen", s, y);
  for (int i = 0; i < nTb && !m[0]; i++) if (min(x + w, tb[i].x + tb[i].w) - max(x, (int)tb[i].x) > 3 && min(y + h, tb[i].y + tb[i].h) - max(y, (int)tb[i].y) > 3 && strncmp(tb[i].s, s, 15)) snprintf(m, sizeof m, "text \"%.20s\" (y %d) overlaps text \"%s\" (y %d)", s, y, tb[i].s, tb[i].y);
  if (m[0]) { looksN++; if (!looks[0]) strcpy(looks, m); }
  TBox& t = tb[nTb++]; t.x = x; t.y = y; t.w = w; t.h = h; strlcpy(t.s, s, sizeof t.s);
}
static uint8_t inkCol = 1;
FN(l_cls) { needDraw(L); u8g2.clearBuffer(); nTb = 0; return 0; }
FN(l_color) { needDraw(L); u8g2.setDrawColor(inkCol = lua_isboolean(L, 1) ? lua_toboolean(L, 1) : constrain(I(1), 0, 2)); return 0; }
FN(l_pixel) { needDraw(L); u8g2.drawPixel(I(1), I(2)); return 0; }
FN(l_line) { needDraw(L); u8g2.drawLine(I(1), I(2), I(3), I(4)); return 0; }
static int rad(lua_State* L) { return lua_isboolean(L, 5) ? 0 : (int)luaL_optnumber(L, 5, 0); }      // box(…, true) — звичка з circle()
FN(l_box) { needDraw(L); int w = I(3), h = I(4), r = rad(L); if (w <= 0 || h <= 0) return 0; if (testing && !inkCol) tHide(I(1), I(2), w, h); if (r > 0 && w > 2 * r + 1 && h > 2 * r + 1) u8g2.drawRBox(I(1), I(2), w, h, r); else u8g2.drawBox(I(1), I(2), w, h); return 0; }
FN(l_frame) { needDraw(L); int w = I(3), h = I(4), r = rad(L); if (w <= 0 || h <= 0) return 0; if (r > 0 && w > 2 * r + 1 && h > 2 * r + 1) u8g2.drawRFrame(I(1), I(2), w, h, r); else u8g2.drawFrame(I(1), I(2), w, h); return 0; }
FN(l_circle) { needDraw(L); int r = constrain(I(3), 0, 64); if (lua_toboolean(L, 4)) u8g2.drawDisc(I(1), I(2), r); else u8g2.drawCircle(I(1), I(2), r); return 0; }
static uint8_t fnt = 1;
static int setFnt() { u8g2.setFont(fnt == 0 ? u8g2_font_4x6_tf : fnt == 2 ? u8g2_font_ncenB12_tf : UI_FONT); return fnt == 0 ? 6 : fnt == 2 ? 13 : 9; }   // висота рядка
FN(l_font) { static const char* const N[] = {"small", "normal", "big", nullptr}; fnt = luaL_checkoption(L, 1, "normal", N); return 0; }
FN(l_text) { needDraw(L); if (lua_type(L, 1) == LUA_TSTRING && !lua_isnumber(L, 1)) { lua_pushvalue(L, 1); lua_remove(L, 1); }      // text("Hi", x, y) теж зрозуміло
  int h = setFnt(), x = I(1); if (testing) { const char* s = luaL_checkstring(L, 3); tText(x, I(2), uiUTF8Width(s), h, s); } uiTextFit(x, I(2) + h - 1, luaL_checkstring(L, 3), max(4, 128 - max(0, x))); return 0; }      // y — верх тексту; зайве скорочується
FN(l_center) { needDraw(L); if (lua_type(L, 1) == LUA_TSTRING && !lua_isnumber(L, 1)) { lua_pushvalue(L, 1); lua_remove(L, 1); }
  int h = setFnt(); if (testing) { const char* s = luaL_checkstring(L, 2); int w = uiUTF8Width(s); tText(64 - w / 2, I(1), w, h, s); } uiCenterFit(64, I(1) + h - 1, luaL_checkstring(L, 2), 126); return 0; }
FN(l_width) { setFnt(); lua_pushinteger(L, uiUTF8Width(luaL_checkstring(L, 1))); return 1; }
FN(l_header) { needDraw(L); if (testing) { setFnt(); tText(1, 0, 60, 10, luaL_checkstring(L, 1)); } uiHeader(luaL_checkstring(L, 1)); return 0; }
FN(l_bar) { needDraw(L); uiBar(I(1), I(2), I(3), I(4), constrain(F(5), 0.0f, 1.0f)); return 0; }
FN(l_sprite) {                                                 // sprite(x, y, "##..|#..#", [масштаб])
  needDraw(L); int x0 = I(1), y = I(2), k = constrain((int)luaL_optnumber(L, 4, 1), 1, 8), x = x0;
  for (const char* s = luaL_checkstring(L, 3); *s; s++) { if (*s == '|' || *s == '\n') { y += k; x = x0; continue; } if (*s != '.' && *s != ' ') { if (k == 1) u8g2.drawPixel(x, y); else u8g2.drawBox(x, y, k, k); } x += k; }
  return 0;
}
FN(l_tri) { needDraw(L); u8g2.drawTriangle(I(1), I(2), I(3), I(4), I(5), I(6)); return 0; }
FN(l_disc) { needDraw(L); u8g2.drawDisc(I(1), I(2), constrain(I(3), 0, 64)); return 0; }
// Дрібна математика ігор: моделі часто вигадують ці функції, а писати їх щоразу — зайвий код
FN(l_clamp) { lua_Number v = luaL_checknumber(L, 1), a = luaL_checknumber(L, 2), b = luaL_checknumber(L, 3); lua_pushnumber(L, v < a ? a : v > b ? b : v); return 1; }
FN(l_round) { lua_pushinteger(L, lroundf(F(1))); return 1; }
FN(l_sign) { float v = F(1); lua_pushinteger(L, v > 0 ? 1 : v < 0 ? -1 : 0); return 1; }
FN(l_lerp) { float a = F(1), b = F(2); lua_pushnumber(L, a + (b - a) * F(3)); return 1; }
FN(l_dist) { float x = F(1) - F(3), y = F(2) - F(4); lua_pushnumber(L, sqrtf(x * x + y * y)); return 1; }
FN(l_hit) { lua_pushboolean(L, F(1) < F(5) + F(7) && F(5) < F(1) + F(3) && F(2) < F(6) + F(8) && F(6) < F(2) + F(4)); return 1; }      // чи торкаються прямокутники x,y,w,h і x,y,w,h
// image(x, y, "cat") — малюнок із /images (.vxi до 128×64): його може намалювати ШІ
struct Img { char n[32]; uint8_t w, h; uint8_t* d; uint32_t t; }; static Img imgs[4];
static void imgsFree() { for (Img& i : imgs) { free(i.d); i = Img(); } }
FN(l_image) { needDraw(L); if (lua_type(L, 1) == LUA_TSTRING && !lua_isnumber(L, 1)) { lua_pushvalue(L, 1); lua_remove(L, 1); }
  int x = I(1), y = I(2); const char* n = luaL_checkstring(L, 3); luaL_argcheck(L, strlen(n) < 32 && !strpbrk(n, "/\\"), 3, "a name from /images"); Img* s = &imgs[0];
  for (Img& i : imgs) { if (i.n[0] && !strcmp(i.n, n)) { s = &i; break; } if (i.t < s->t) s = &i; }
  if (strcmp(s->n, n)) { free(s->d); *s = Img(); strlcpy(s->n, n, sizeof s->n); char p[FS_PATH]; snprintf(p, sizeof p, "/images/%s%s", n, strchr(n, '.') ? "" : ".vxi"); File f = LittleFS.open(p); uint8_t h[8]; if (f && f.read(h, 8) == 8 && !memcmp(h, "VXI1", 4) && !h[5] && !h[7] && h[4] <= 128 && h[6] <= 64) { size_t z = (h[4] + 7) / 8 * h[6]; s->d = (uint8_t*)bigAlloc(z); if (s->d && f.read(s->d, z) == z) { s->w = h[4]; s->h = h[6]; } } }
  s->t = millis(); lua_pushboolean(L, s->w); if (!s->w) return 1; const int st = (s->w + 7) / 8;
  for (int r = 0; r < s->h; r++) if (y + r >= 0 && y + r < 64) for (int c = 0; c < s->w; c++) if (s->d[r * st + (c >> 3)] >> (c & 7) & 1 && x + c >= 0 && x + c < 128) u8g2.drawPixel(x + c, y + r);
  return 1; }
static uint8_t keyOf(lua_State* L) {
  static const struct { const char* n; uint8_t p; } K[] = {{"up", BTN_UP}, {"down", BTN_DOWN}, {"left", BTN_LEFT}, {"right", BTN_RIGHT}, {"a", BTN_A}, {"b", BTN_B}, {"ok", BTN_A}, {"enter", BTN_A}, {"space", BTN_A}, {"back", BTN_B}, {"esc", BTN_B}};
  const char* s = luaL_checkstring(L, 1); for (auto& k : K) if (!strcasecmp(k.n, s)) return k.p; return luaL_error(L, "unknown button '%s': use up, down, left, right, a, b", s); }
static bool tBit(uint8_t set, uint8_t pin) { static const uint8_t P[] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}; for (int i = 0; i < 6; i++) if (P[i] == pin) return set >> i & 1; return false; }
FN(l_key) { uint8_t k = keyOf(L); if (testing) { lua_pushboolean(L, tBit(tKeys, k)); return 1; } lua_pushboolean(L, cur == front && keyDown(k)); return 1; }
FN(l_pressed) { uint8_t k = keyOf(L); if (testing) { lua_pushboolean(L, tBit(tKeys & ~tPrev, k)); return 1; } lua_pushboolean(L, cur == front && keyPressed(k)); return 1; }
FN(l_repeat) { uint8_t k = keyOf(L); if (testing) { lua_pushboolean(L, tBit(tKeys & ~tPrev, k)); return 1; } lua_pushboolean(L, cur == front && keyRepeat(k)); return 1; }
FN(l_tone) { if (testing) { luaL_checknumber(L, 1); return 0; } audioTone(constrain(I(1), 0, 12000), constrain((int)luaL_optnumber(L, 2, 60), 1, 2000)); return 0; }
FN(l_play) { if (testing) { luaL_checkstring(L, 1); lua_pushboolean(L, 1); return 1; } lua_pushboolean(L, audioPlayRtttl(luaL_checkstring(L, 1))); return 1; }
FN(l_millis) { if (testing) { lua_pushinteger(L, tNow); return 1; } lua_pushinteger(L, millis() - cur->t0); return 1; }
FN(l_clock) { if (!netTimeValid()) return 0; time_t t = time(nullptr); struct tm m; localtime_r(&t, &m); lua_pushinteger(L, m.tm_hour); lua_pushinteger(L, m.tm_min); lua_pushinteger(L, m.tm_sec); return 3; }
FN(l_exit) { if (cur == front) wantExit = true; return 0; }
FN(l_toast) { if (testing) { luaL_checkstring(L, 1); return 0; } uiToast(luaL_checkstring(L, 1)); return 0; }
FN(l_burst) { if (tQuiet) return 0; gBurst(F(1), F(2), constrain((int)luaL_optnumber(L, 3, 10), 1, 56), luaL_optnumber(L, 4, 45)); return 0; }
FN(l_pop) { if (tQuiet) return 0; gPop(F(1), F(2), luaL_checkstring(L, 3)); return 0; }
FN(l_shake) { if (tQuiet) return 0; gShake(constrain(F(1), 0.0f, 6.0f)); return 0; }
// Піни: лише роз'єм EXP — номером 1..5
#if defined(BOARD_ULTRA)
static const uint8_t EXPP[] = {PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5};
#else
static const uint8_t EXPP[] = {PIN_EXTRA_DEFAULT, PIN_SERVO_DEFAULT};
#endif
static uint8_t pinUsed = 0;
static int expPin(lua_State* L) { need(L, P_PINS); int n = I(1); luaL_argcheck(L, n >= 1 && n <= (int)sizeof EXPP, 1, "EXP pin number"); if (!testing && !(pinUsed >> (n - 1) & 1)) { pinUsed |= 1 << (n - 1); audioLend(EXPP[n - 1], true); } return EXPP[n - 1]; }
static void pinsFree() { for (unsigned i = 0; i < sizeof EXPP; i++) if (pinUsed >> i & 1) { ledcDetachPin(EXPP[i]); pinMode(EXPP[i], INPUT); audioLend(EXPP[i], false); } pinUsed = 0; }
FN(l_pwrite) { int p = expPin(L); if (testing) return 0; bool v = lua_isboolean(L, 2) ? lua_toboolean(L, 2) : I(2) != 0; pinMode(p, OUTPUT); digitalWrite(p, v); return 0; }
FN(l_pread) { int p = expPin(L); if (testing) { lua_pushinteger(L, 0); return 1; } pinMode(p, lua_toboolean(L, 2) ? INPUT_PULLUP : INPUT); lua_pushinteger(L, digitalRead(p)); return 1; }
FN(l_analog) { int p = expPin(L); if (p != EXPP[0]) return luaL_error(L, "analog works only on EXP1"); lua_pushinteger(L, analogRead(p)); return 1; }
static bool luaLed = false;                        // програма взяла світлодіод собі: колір тримається, доки вона відкрита
FN(l_led) { need(L, P_PINS); if (testing) { luaL_checknumber(L, 3); return 0; } if (ledEnabled) { setLed(constrain(I(1), 0, 255), constrain(I(2), 0, 255), constrain(I(3), 0, 255)); luaLed = true; } return 0; }
// Датчики
FN(l_battery) { need(L, P_SENSORS); const PowerInfo& p = powerInfo(); lua_pushinteger(L, p.percent); lua_pushnumber(L, p.volts); lua_pushnumber(L, p.mA); return 3; }
FN(l_temp) { need(L, P_SENSORS); lua_pushnumber(L, chipTemp()); return 1; }
// Нахил: x, y, z у g, потім обертання у градусах за секунду; nil — гіроскопа немає (схема: Tools > Modules)
static uint8_t imuSt = 0;                                      // 0 — ще не шукали, 1 — є, 2 — немає
FN(l_tilt) { need(L, P_SENSORS); if (!imuSt) imuSt = imuBegin() ? 1 : 2; ImuData d; if (imuSt != 1 || !imuRead(d)) return 0; for (float v : {d.ax, d.ay, d.az, d.gx, d.gy, d.gz}) lua_pushnumber(L, v); return 6; }
// Файли: власні дані (save/load) — завжди; решта диска — з дозволом files
static void dataPath(char* o, size_t n) { snprintf(o, n, "%s/data/%s", dirOf(cur->game), cur->file); }
FN(l_save) { size_t n; const char* s = luaL_checklstring(L, 1, &n); if (n > 32768) return luaL_error(L, "save: 32 KB at most"); if (testing) { lua_pushboolean(L, 1); return 1; } char p[FS_PATH]; LittleFS.mkdir(dirOf(cur->game)); LittleFS.mkdir(cur->game ? "/games/data" : "/apps/data"); dataPath(p, sizeof p); File f = LittleFS.open(p, "w"); bool ok = f && f.write((const uint8_t*)s, n) == n; if (f) f.close(); lua_pushboolean(L, ok); return 1; }
static int pushFile(lua_State* L, const char* p) {
  if (!LittleFS.exists(p)) return 0;
  File f = LittleFS.open(p); size_t n = f ? f.size() : 0; if (!f || f.isDirectory() || n > 65536) { if (f) f.close(); return 0; }
  luaL_Buffer b; char* d = luaL_buffinitsize(L, &b, n + 1); n = f.read((uint8_t*)d, n); f.close(); luaL_pushresultsize(&b, n); return 1;
}
FN(l_load) { if (testing) return 0; char p[FS_PATH]; dataPath(p, sizeof p); return pushFile(L, p); }
static const char* userPath(lua_State* L) { need(L, P_FILES); const char* p = luaL_checkstring(L, 1); luaL_argcheck(L, *p == '/' && strlen(p) < FS_PATH && !strstr(p, "/.") && strncmp(p, "/ai/", 4), 1, "this path is not allowed"); return p; }   // без ключів ШІ і службових файлів
FN(l_fread) { return pushFile(L, userPath(L)); }
FN(l_fwrite) { const char* p = userPath(L); size_t n; const char* s = luaL_checklstring(L, 2, &n); if (testing) { lua_pushboolean(L, 1); return 1; } File f = LittleFS.open(p, lua_toboolean(L, 3) ? "a" : "w"); bool ok = f && f.write((const uint8_t*)s, n) == n; if (f) f.close(); fsInvalidate(); lua_pushboolean(L, ok); return 1; }
FN(l_fdel) { const char* p = userPath(L); if (testing) { lua_pushboolean(L, 1); return 1; } lua_pushboolean(L, LittleFS.remove(p)); fsInvalidate(); return 1; }
FN(l_flist) { const char* p = userPath(L); lua_newtable(L); File d = LittleFS.open(p); if (!d || !d.isDirectory()) return 1; char n[FS_NAME + 1]; int k = 0;
  for (;;) { { File f = d.openNextFile(); if (!f) break; const char* b = strrchr(f.name(), '/'); snprintf(n, sizeof n, "%s%s", b ? b + 1 : f.name(), f.isDirectory() ? "/" : ""); } if (*n == '.') continue; lua_pushstring(L, n); lua_rawseti(L, -2, ++k); if (k >= 200) break; } return 1; }
// Інтернет: запит іде у фоні; answer() поверне nil, доки чекаємо, а потім текст або false і причину
FN(l_get) { need(L, P_NET); const char* u = luaL_checkstring(L, 1); luaL_argcheck(L, !strncmp(u, "http://", 7) || !strncmp(u, "https://", 8), 1, "http(s) address"); if (testing) { lua_pushboolean(L, 1); return 1; } lua_pushboolean(L, inetFetch(u)); return 1; }
// http_post(адреса, текст, [тип]) — те саме, але надсилає дані; відповідь теж забирає http_answer()
FN(l_post) { need(L, P_NET); const char* u = luaL_checkstring(L, 1); size_t n; const char* d = luaL_checklstring(L, 2, &n); const char* ty = luaL_optstring(L, 3, "application/json");
  luaL_argcheck(L, !strncmp(u, "http://", 7) || !strncmp(u, "https://", 8), 1, "http(s) address"); luaL_argcheck(L, n <= 16384, 2, "16 KB at most"); luaL_argcheck(L, !strpbrk(ty, "\r\n") && strlen(ty) < 60, 3, "content type");
  lua_pushboolean(L, testing || inetFetch(u, IJ_APP, d, n, ty)); return 1; }
// Wi-Fi: wifi() → назва, сигнал дБм, IP (або nil); wifi_scan() починає пошук; wifi_networks() → nil, доки шукає, далі список {ssid, rssi, channel, lock}
FN(l_wifi) { need(L, P_NET); if (netState() != NET_CONNECTED) return 0; lua_pushstring(L, netSsid()); lua_pushinteger(L, netRssi()); lua_pushstring(L, netIp().c_str()); return 3; }
FN(l_wscan) { need(L, P_NET); if (!testing && !netScanning()) netScanStart(); return 0; }
FN(l_wlist) { need(L, P_NET); if (!testing && (netScanning() || netScanCount() < 0)) return 0; lua_newtable(L); int n = testing ? 0 : netScanCount(), k = 0;
  for (int i = 0; i < n; i++) { const NetAP* a = netScanResult(i); if (!a) continue; lua_newtable(L); lua_pushstring(L, a->ssid); lua_setfield(L, -2, "ssid"); lua_pushinteger(L, a->rssi); lua_setfield(L, -2, "rssi"); lua_pushinteger(L, a->channel); lua_setfield(L, -2, "channel"); lua_pushboolean(L, a->enc != 0); lua_setfield(L, -2, "lock"); lua_rawseti(L, -2, ++k); } return 1; }
// shell("df") — команда термінала, повертає її вивід. sudo і ключі /ai програмам недоступні
FN(l_shell) { need(L, P_SYS); const char* c = luaL_checkstring(L, 1); while (*c == ' ') c++; luaL_argcheck(L, !strstr(c, "sudo") && strncmp(c, "lua", 3) && strcmp(c, "su") && strlen(c) < 200, 1, "this command is not allowed"); if (testing) { lua_pushstring(L, "ok"); return 1; }
  static int depth = 0; if (depth) return luaL_error(L, "shell inside shell"); depth++; if (shellIsRoot()) shellDeauth(); Run* me = cur; lua_State* s = L; String r = shellRun(c, SW_AI); shellAct(); cur = me; depth--; lua_pushlstring(s, r.c_str(), r.length()); return 1; }
FN(l_answer) { need(L, P_NET); if (testing) return 0; InetStatus s = inetStatus(IJ_APP); if (s == IS_OK) { lua_pushlstring(L, inetBody(), inetBodyLen()); return 1; } if (s == IS_ERROR) { lua_pushboolean(L, false); lua_pushstring(L, inetError(IJ_APP)); return 2; } return 0; }
FN(l_online) { lua_pushboolean(L, netState() == NET_CONNECTED); return 1; }
#undef I
#undef F

static const luaL_Reg API[] = {{"triangle", l_tri}, {"clamp", l_clamp}, {"round", l_round}, {"sign", l_sign}, {"lerp", l_lerp}, {"dist", l_dist}, {"hit", l_hit}, {"image", l_image},
  {"rect", l_frame}, {"rectfill", l_box}, {"fill", l_box}, {"disc", l_disc}, {"btn", l_key}, {"btnp", l_pressed}, {"beep", l_tone},      // назви з інших консолей
  {"cls", l_cls}, {"clear", l_cls}, {"color", l_color}, {"pixel", l_pixel}, {"line", l_line}, {"box", l_box}, {"frame", l_frame}, {"circle", l_circle}, {"font", l_font},
  {"text", l_text}, {"center", l_center}, {"width", l_width}, {"header", l_header}, {"bar", l_bar}, {"sprite", l_sprite}, {"key", l_key}, {"pressed", l_pressed}, {"repeated", l_repeat},
  {"tone", l_tone}, {"play", l_play}, {"millis", l_millis}, {"clock", l_clock}, {"exit", l_exit}, {"toast", l_toast}, {"burst", l_burst}, {"pop", l_pop}, {"shake", l_shake},
  {"pin_write", l_pwrite}, {"pin_read", l_pread}, {"pin_analog", l_analog}, {"led", l_led}, {"battery", l_battery}, {"temperature", l_temp}, {"tilt", l_tilt}, {"save", l_save}, {"load_data", l_load},
  {"file_read", l_fread}, {"file_write", l_fwrite}, {"file_delete", l_fdel}, {"file_list", l_flist}, {"http_get", l_get}, {"http_answer", l_answer}, {"http_post", l_post}, {"wifi", l_wifi}, {"wifi_scan", l_wscan}, {"wifi_networks", l_wlist}, {"shell", l_shell}, {"online", l_online}, {nullptr, nullptr}};

// ── Запуск і зупинка ────────────────────────────────────────────────────────
static void appStop(Run* r) { if (!r->L) return; lua_State* L = r->L; lua_close(L); r->L = nullptr; bool any = false; for (Run& x : runs) any |= x.L && (x.allow & P_PINS); if (!any) pinsFree(); any = false; for (Run& x : runs) any |= x.L != nullptr; if (!any) imgsFree(); if (!any && imuSt) { if (imuSt == 1) imuEnd(); imuSt = 0; } if (front == r) front = nullptr; }
static Run* findRun(const char* file) { for (Run& r : runs) if (r.L && r.game == gamesView && !strcmp(r.file, file)) return &r; return nullptr; }
struct Rd { File* f; char b[256]; const char* mem = nullptr; size_t left = 0; };       // код із файлу або просто з пам'яті
static const char* reader(lua_State*, void* ud, size_t* n) { Rd* r = (Rd*)ud; if (r->mem) { *n = r->left; r->left = 0; return *n ? r->mem : nullptr; } *n = r->f->read((uint8_t*)r->b, sizeof r->b); return *n ? r->b : nullptr; }
static int setup(lua_State* L) {                              // бібліотеки, функції, текст програми та її перший прохід
  static const luaL_Reg LIBS[] = {{LUA_GNAME, luaopen_base}, {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}, {LUA_COLIBNAME, luaopen_coroutine}};
  Rd* rd = (Rd*)lua_touserdata(L, 1);
  for (const luaL_Reg& l : LIBS) { luaL_requiref(L, l.name, l.func, 1); lua_pop(L, 1); }
  for (const char* g : {"dofile", "loadfile"}) { lua_pushnil(L); lua_setglobal(L, g); }                     // диск — лише через file_*
  for (const luaL_Reg* f = API; f->name; f++) lua_register(L, f->name, f->func);
  lua_getglobal(L, "math"); for (const luaL_Reg& m : {luaL_Reg{"clamp", l_clamp}, luaL_Reg{"round", l_round}, luaL_Reg{"sign", l_sign}}) { lua_pushcfunction(L, m.func); lua_setfield(L, -2, m.name); } lua_pop(L, 1);
  lua_gc(L, LUA_GCINC, 160, 200, 11);                       // прибирання пам'яті дрібними порціями: без ривків посеред гри
  lua_pushinteger(L, 128); lua_setglobal(L, "W"); lua_pushinteger(L, 64); lua_setglobal(L, "H");
  if (lua_load(L, reader, rd, "=line", "t") != LUA_OK) return lua_error(L);
#if HAS_PSRAM
  if (testing) { static char bad[240]; if (!luaLint(L, bad, sizeof bad)) return luaL_error(L, "%s", bad); }
#endif
  lua_call(L, 0, 0); return 0;
}
static Run errRun;                                             // помилка запуску показується так само, як і помилка під час роботи
#if HAS_PSRAM
// Гра без обкладинки отримує її сама: з перших хвилин гри лишається найнасиченіший кадр, а записується він, коли з гри виходять
static uint8_t* snap = nullptr; static int snapBest = 0; static uint32_t snapT = 0;
static void snapBegin(const char* path) { free(snap); snap = nullptr; snapBest = 0; snapT = millis() + 4000; if (!vapCover(path, nullptr)) snap = (uint8_t*)bigAlloc(1024); }
static void snapLook() { if (!snap || (int32_t)(millis() - snapT) < 0) return; snapT += 2300; const uint8_t* b = u8g2.getBufferPtr(); int n = 0; for (int i = 0; i < 1024; i++) n += __builtin_popcount(b[i]); if (n > 4096) n = 8192 - n; if (n > snapBest) { snapBest = n; memcpy(snap, b, 1024); } }
static void snapEnd(const Run& r) {
  if (snap && snapBest > 90) { char p[FS_PATH + 12], d[24]; snprintf(d, sizeof d, "%s/data", dirOf(r.game)); LittleFS.mkdir(d); snprintf(p, sizeof p, "%s/%s", dirOf(r.game), r.file); if (LittleFS.exists(p)) { vapPicPath(String(p).c_str(), p, sizeof p); File f = LittleFS.open(p, "w"); if (f) { f.write(snap, 1024); f.close(); fsInvalidate(); } } }
  free(snap); snap = nullptr;
}
#else
static void snapBegin(const char*) {} static void snapLook() {} static void snapEnd(const Run&) {}
#endif

static bool appStart(const App& a) {
  if (Run* r = findRun(a.file)) { front = r; r->back = false; gFxClear(); return true; }                   // уже працює у фоні — повертаємось до неї
  Run* r = nullptr; for (Run& x : runs) if (!x.L) { r = &x; break; }
  if (!r) { uiToast("Stop another app first"); return false; }
  memset(r, 0, sizeof *r); strlcpy(r->file, a.file, sizeof r->file); strlcpy(r->name, a.name, sizeof r->name); r->allow = a.allow & a.want; r->t0 = millis();
  lua_State* L = lua_newstate(luaMem, r); if (!L) { uiToast("Out of memory"); return false; }
  r->L = L; r->game = gamesView; char p[FS_PATH]; inDir(p, sizeof p, a.file); File f = LittleFS.open(p); Rd rd; rd.f = &f; char* all = nullptr;
  if (f) { size_t n = f.size(); if (n && n < 200000 && (all = (char*)bigAlloc(n + 1))) { rd.left = f.read((uint8_t*)all, n); rd.mem = all; } }      // одним читанням, а не по 256 байт
  arm(r); lua_pushcfunction(L, setup); lua_pushlightuserdata(L, &rd); bool ok = f && finish(r, lua_pcall(L, 1, 0, 0)); if (!f) { cur = nullptr; strcpy(r->err, "cannot open the file"); } else f.close(); free(all); lua_settop(L, 0);
  if (ok) ok = call(r, "init");
  if (!ok) { errRun = *r; errRun.L = nullptr; appStop(r); return false; }
  snapBegin(p); front = r; wantExit = false; gFxClear(); fnt = 1; return true;
}

// ── Перевірка програми, яку написав ШІ ──────────────────────────────────────
// Працює прямо на екрані: 16 секунд часу програми (випадкові кнопки, потім ніхто не грає, потім лише A), кнопки натискає сама приставка, а мережа, файли, піни й звук — несправжні.
// Помилка — у err; у shots два кадри (по 1 КБ), щоб ШІ побачив, що вийшло. B — перервати (вважаємо, що все гаразд).
static struct { Run r; Rd rd; int k, lit, early; uint8_t held; bool on, ok, stop; uint8_t* shots; } ts; static const int TN = 480;
static void tstBegin(const char* code, uint8_t* shots) {
  Run& r = ts.r; memset(&r, 0, sizeof r); strcpy(r.file, "test"); r.allow = 0xFF; r.t0 = millis(); ts.k = ts.lit = 0; ts.early = -1; ts.held = 0; ts.ok = true; ts.stop = false; ts.on = true; ts.shots = shots;
  nTb = looksN = 0; looks[0] = 0; tKeys = tPrev = 0; tNow = 0; memset(shots, 0, 2048);
  lua_State* L = r.L = lua_newstate(luaMem, &r); if (!L) { ts.stop = true; return; }
  ts.rd.f = nullptr; ts.rd.mem = code; ts.rd.left = strlen(code); fnt = 1;
  arm(&r); lua_pushcfunction(L, setup); lua_pushlightuserdata(L, &ts.rd); ts.ok = finish(&r, lua_pcall(L, 1, 0, 0)); lua_settop(L, 0); if (ts.ok) ts.ok = call(&r, "init");
  if (ts.ok && !hasFn(&r, "draw")) { ts.ok = false; strcpy(r.err, "there is no function draw()"); }
}
static bool tstStep() {                                     // один кадр програми; false — перевірку закінчено
  Run& r = ts.r; const int k = ts.k; const float dt = 1 / 30.0f; if (!ts.ok || ts.stop || k >= TN + 18) return false;
  esp_task_wdt_reset(); tPrev = tKeys; tNow = (uint32_t)(k * 1000L / 30);
  if (k >= TN) tKeys = k % 6 < 3 ? 1 << 5 : 0;                                             // наприкінці — B: програма має завершитись
  else if (k >= 360) tKeys = k % 12 < 4 ? 1 << 4 : 0;                                      // лише A: меню, «ще раз», постріли
  else if (k >= 240) tKeys = 0;                                                            // ніхто не грає: чи не ламається програна гра
  else { if (k % 14 == 0) { static const uint8_t M[] = {1 << 4, 1 << 2, 1 << 3, 1, 2, 1 << 3 | 1 << 4, 1 << 2 | 1 << 4, 0}; ts.held = M[random(8)]; } tKeys = k % 14 < 10 ? ts.held : 0; }
  if (!(ts.ok = call(&r, "update", dt))) return false;
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fnt = 1; inkCol = 1; nTb = 0; drawing = true; ts.ok = call(&r, "draw", dt); drawing = false; u8g2.setDrawColor(1); u8g2.setFontMode(1); u8g2.setMaxClipWindow(); if (!ts.ok) return false;
  if (!tQuiet) gFxDraw(dt);
  if (k == 70 || k == 190) { uint8_t* o = ts.shots + (k == 70 ? 0 : 1024); memcpy(o, u8g2.getBufferPtr(), 1024); for (int i = 0; i < 1024; i++) ts.lit += o[i] != 0; }
  if (wantExit) { if (k < TN) ts.early = k; return false; }
  ts.k++; return true;
}
static bool tstEnd(char* err, size_t en, char* warn, size_t wn) {
  Run& r = ts.r; bool ok = ts.ok; err[0] = warn[0] = 0;
  if (ok && !ts.stop) {
    if (ts.early >= 0) { ok = false; snprintf(r.err, sizeof r.err, "exit() was called without pressing B, %d s after the start", ts.early / 30); }
    else if (!wantExit) { ok = false; strcpy(r.err, "pressing B does not call exit()"); }
    else if (!ts.lit) { ok = false; strcpy(r.err, "the screen stays empty"); }
  }
  if (!ok) { strlcpy(err, r.err, en); Serial.printf("[ai] test: %s\n", err); } else if (looksN > 12) strlcpy(warn, looks, wn);
  if (r.L) lua_close(r.L); r.L = nullptr; tKeys = tPrev = 0; ts.on = false; return ok;
}
bool luaAppTest(const char* code, char* err, size_t en, uint8_t* shots, char* warn, size_t wn) {      // warn — зауваження до вигляду, програма при цьому робоча
  luaTestDrop(); Run* was = front; front = &ts.r; testing = true; wantExit = false; gFxClear(); tstBegin(code, shots);
  while (tstStep()) {
    const int k = ts.k; if ((k - 1) & 3) continue;                                           // показуємо кожен четвертий кадр: перевірка йде швидше за гру
    int y = 53 + max(0, 6 - k); u8g2.setDrawColor(0); u8g2.drawBox(0, y - 1, 128, 65 - y); u8g2.setDrawColor(1); u8g2.drawRBox(0, y, 128, 11, 2); u8g2.setDrawColor(0); u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(4, y + 8, (k / 24) & 1 ? "AI is testing the app.." : "AI is testing the app."); u8g2.drawFrame(98, y + 3, 26, 5); u8g2.drawBox(99, y + 4, min(24, 24 * k / TN), 3); u8g2.setDrawColor(1); u8g2.sendBuffer();
    static uint32_t shownT; uint32_t d = millis() - shownT; if (d < 20) delay(20 - d); shownT = millis();                 // 16 секунд гри за ~2,5 с: видно, що перевірка робить
    if (digitalRead(BTN_B) == LOW) ts.stop = true;
  }
  const bool ok = tstEnd(err, en, warn, wn);
  testing = false; wantExit = false; front = was; gFxClear(); u8g2.setDrawColor(1); u8g2.clearBuffer(); return ok;
}
// Те саме у фоні, поки людина грає чи гортає меню: кілька кадрів програми за кадр екрана, а сам екран, шрифт і кнопки лишаються чужими.
// 0 — ще триває, 1 — працює, 2 — помилка (в err)
void luaTestDrop() { if (!ts.on) return; if (ts.r.L) lua_close(ts.r.L); ts.r.L = nullptr; ts.on = false; tKeys = tPrev = 0; }
int luaTestQuiet(const char* code, char* err, size_t en, uint8_t* shots, char* warn, size_t wn) {
  static uint8_t* keep = nullptr; if (!keep) keep = (uint8_t*)bigAlloc(1024); if (!keep) return 1;
  static bool tExit; memcpy(keep, u8g2.getBufferPtr(), 1024); const u8g2_t st = *u8g2.getU8g2(); Run* const wasF = front; const bool wasE = wantExit; const uint8_t wasFnt = fnt, wasInk = inkCol; const uint32_t t0 = millis();
  front = &ts.r; testing = tQuiet = true; if (!ts.on) { tExit = false; wantExit = false; tstBegin(code, shots); } else wantExit = tExit;
  int res = 0; do { if (!tstStep()) { res = tstEnd(err, en, warn, wn) ? 1 : 2; break; } } while (millis() - t0 < 4);
  tExit = wantExit; testing = tQuiet = false; front = wasF; wantExit = wasE; fnt = wasFnt; inkCol = wasInk; *u8g2.getU8g2() = st; memcpy(u8g2.getBufferPtr(), keep, 1024); return res;
}

// Малюнок кодом: ті самі функції (box, circle, sprite, text…), але результат — картинка. Якщо в коді є T (0…1), виходить анімація з n кадрів
int luaRender(const char* code, uint8_t* out, int maxFrames, char* err, size_t en) {      // кількість кадрів по 1 КБ (буфер екрана) або 0 і причина
  static Run r; err[0] = 0; bool anim = false; for (const char* p = code; (p = strchr(p, 'T')); p++) if ((p == code || (!isalnum((uint8_t)p[-1]) && p[-1] != '_' && p[-1] != '.')) && !isalnum((uint8_t)p[1]) && p[1] != '_') { anim = true; break; }
  const int n = anim ? maxFrames : 1; Run* was = front; testing = true; int lit = 0, k = 0; bool ok = true;
  for (; ok && k < n; k++) {
    esp_task_wdt_reset(); memset(&r, 0, sizeof r); strcpy(r.file, "draw"); r.allow = 0; front = &r; lua_State* L = lua_newstate(luaMem, &r); if (!L) { strlcpy(err, "out of memory", en); ok = false; break; } r.L = L;
    Rd rd; rd.f = nullptr; rd.mem = code; rd.left = strlen(code); u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fnt = 1; nTb = 0; drawing = true; tNow = k * 80;
    lua_pushnumber(L, (float)k / n); lua_setglobal(L, "T"); arm(&r); lua_pushcfunction(L, setup); lua_pushlightuserdata(L, &rd); ok = finish(&r, lua_pcall(L, 1, 0, 0)); lua_settop(L, 0);
    if (ok && hasFn(&r, "draw")) ok = call(&r, "draw", (float)k / n);
    drawing = false; u8g2.setDrawColor(1); if (!ok) strlcpy(err, r.err, en); lua_close(L); memcpy(out + k * 1024, u8g2.getBufferPtr(), 1024); for (int i = 0; i < 1024; i++) lit += out[k * 1024 + i] != 0;
  }
  testing = false; front = was; imgsFree(); u8g2.clearBuffer(); if (ok && !lit) { strlcpy(err, "the picture is empty", en); ok = false; } return ok ? n : 0;
}

// Програми у фоні: функція background(dt) до 10 разів на секунду
void luaAppsService() {
  if (front && currentMode != (front->game ? MODE_MYGAMES : MODE_APPS)) {                      // екран програми покинули
    Run* r = front; front = nullptr; snapEnd(*r); bool bg = hasFn(r, "background");
    if (bg && (r->allow & P_BACK)) { r->back = true; r->bgT = millis(); } else appStop(r);
  }
  for (Run& r : runs) if (r.L && r.back && millis() - r.bgT >= 100) {
    float dt = (millis() - r.bgT) / 1000.0f; r.bgT = millis();
    if (!call(&r, "background", dt)) { char t[40]; snprintf(t, sizeof t, "%s stopped", r.name); appStop(&r); uiToast(t); }
  }
}
int luaAppsRunning() { int n = 0; for (Run& r : runs) n += r.L != nullptr; return n; }

// ═══════════ Екрани ══════════════════════════════════════════════════════════
enum Scr : uint8_t { S_LIST, S_ASK, S_PERMS, S_ERR, S_EDIT, S_NEW, S_NAME } ; static Scr scr = S_LIST;
static UiList l, pl, nl; static int sel = 0; static bool firstAsk = false, direct = false; static float knob[6]; static char newName[25], pendingFile[FS_NAME]; static int tmpl = 0;      // direct — відкрили не звідси (Games, Files, чат, телефон): вийшли — вертаємось туди ж

// Заготовки для «New app»: працюють одразу, у кожній видно, як робиться головне
static const char* const T_NAME[3] = {"Hello app", "Catch game", "Pin and LED"};
static const char T_HELLO[] =
"name = %s\nicon =\n................\n..############..\n.#............#.\n.#..##....##..#.\n.#..##....##..#.\n.#............#.\n.#.#........#.#.\n.#..#......#..#.\n.#...######...#.\n.#............#.\n..############..\n.......##.......\n......####......\n................\n................\n................\n]]\n\n"
"local n = tonumber(load_data() or 0)\n\nfunction update(dt)\n  if pressed(\"a\") then n = n + 1; tone(600 + n * 20, 30); burst(64, 40, 12) end\n  if pressed(\"b\") then save(tostring(n)); exit() end\nend\n\nfunction draw()\n  header(\"Hello\")\n  font(\"big\"); center(24, tostring(n))\n  font(\"small\"); center(56, \"A: count   B: exit\")\nend\n";
static const char T_GAME[] =
"name = %s\nicon =\n................\n......####......\n.....######.....\n.....######.....\n......####......\n................\n.......##.......\n................\n.......##.......\n................\n................\n..############..\n.##..........##.\n.##############.\n..############..\n................\n]]\n\n"
"local x, bx, by, score, best, speed\nlocal function reset() x, bx, by, score, speed = 54, math.random(4, 122), 10, 0, 34 end\n\nfunction init() best = tonumber(load_data() or 0); reset() end\n\nfunction update(dt)\n  if key(\"left\")  then x = math.max(0, x - 95 * dt) end\n  if key(\"right\") then x = math.min(108, x + 95 * dt) end\n  if pressed(\"b\") then exit() end\n  by = by + speed * dt\n"
"  if by > 55 then\n    if bx > x - 3 and bx < x + 23 then\n      score = score + 1; speed = speed + 2; burst(bx, 55, 10); pop(bx, 50, \"+1\"); tone(880, 30)\n    else\n      shake(4); tone(180, 200)\n      if score > best then best = score; save(tostring(best)); toast(\"New record!\") end\n      score, speed = 0, 34\n    end\n    bx, by = math.random(4, 122), 10\n  end\nend\n\n"
"function draw()\n  font(\"small\"); text(2, 1, \"score \" .. score); text(90, 1, \"best \" .. best)\n  circle(bx, by, 2, true); box(x, 58, 20, 4, 1)\nend\n";
static const char T_PINS[] =
"name = %s\nneeds = pins, sensors, background\nicon =\n................\n......####......\n.....#....#.....\n....#......#....\n....#......#....\n....#......#....\n.....#....#.....\n......####......\n......####......\n......####......\n.......##.......\n................\n..#...#..#...#..\n...#........#...\n................\n................\n]]\n\n"
"-- EXP5 blinks; works in background after exit\nlocal on, t, wait = false, 0, 0.5\n\nlocal function blink(dt)\n  t = t + dt\n  if t >= wait then t = 0; on = not on; pin_write(5, on); led(0, on and 60 or 0, 0) end\nend\n\nfunction update(dt)\n  blink(dt)\n  if repeated(\"up\") then wait = math.max(0.1, wait - 0.1) end\n  if repeated(\"down\") then wait = math.min(3, wait + 0.1) end\n  if pressed(\"b\") then exit() end\nend\n\n"
"function background(dt) blink(dt) end\n\nfunction draw()\n  header(\"Blink EXP5\")\n  circle(64, 32, 10, on)\n  center(46, string.format(\"every %%.1f s\", wait))\n  font(\"small\"); center(57, \"battery \" .. battery() .. \"%%\")\nend\n";
static const char* const T_CODE[3] = {T_HELLO, T_GAME, T_PINS};

void luaAppsReset() { l = UiList(); nl = UiList(); }          // курсор на початок (перевірки, USB «home»)

static bool makeApp(const char* name, int t, char* file, size_t cap) {
  char base[25]; strlcpy(base, name, sizeof base); for (char* c = base; *c; c++) if (strchr("/\\:*?\"<>|=[]", *c)) *c = '_';
  snprintf(file, cap, "%s.vap", base); char p[FS_PATH]; inDir(p, sizeof p, file); if (LittleFS.exists(p)) { uiToast("This name is taken"); return false; }
  File f = LittleFS.open(p, "w"); if (!f) { uiToast("Cannot create"); return false; }
  f.print("--[[ GameOS app\n"); f.printf(T_CODE[t], base); f.close(); fsInvalidate(); return true;
}
void luaAppOpen(const char* path);
static void launch(int i) {
  App& a = app[i]; sel = i; needHeader(a);
  if (vgmIs(a.file)) { char p[FS_PATH]; inDir(p, sizeof p, a.file); scr = S_LIST; luaAppOpen(p); return; }
  if (a.want && !a.asked) { scr = S_ASK; firstAsk = true; a.allow = a.want; pl = UiList(); for (float& k : knob) k = -1; u8g2.startTransition(1); return; }
  if (appStart(a)) { scr = S_LIST; u8g2.startTransition(1); keyConsumeAll(); audioEvent(SND_SELECT); } else if (errRun.err[0]) { scr = S_ERR; audioEvent(SND_ERROR); u8g2.startTransition(1); }
}
void luaAppOpen(const char* path) {
  if (vgmIs(path)) { keyConsumeAll(); if (const char* e = vgmOpen(path)) { uiToast(e); audioEvent(SND_ERROR); } return; }      // рідний код: одразу гра, без проміжних екранів
  const char* b = strrchr(path, '/'); strlcpy(pendingFile, b ? b + 1 : path, sizeof pendingFile); const GameMode m = strncmp(path, "/games/", 7) ? MODE_APPS : MODE_MYGAMES; errRun.err[0] = 0; direct = currentMode != m; navGo(m); }
// Стерти разом з усім, що їй належить: даними, картинкою, попередньою версією, дозволами
void luaAppDelete(const char* path) {
  char f[FS_NAME], p[FS_PATH + 12]; strlcpy(f, strrchr(path, '/') + 1, sizeof f); const bool g = path[1] == 'g'; for (Run& r : runs) if (r.L && r.game == g && !strcmp(r.file, f)) appStop(&r);
  if (!strcmp(path, vgmPath())) vgmClose(); LittleFS.remove(path); for (int k = 0; k < 3; k++) { if (!k) snprintf(p, sizeof p, "%s/data/%s", dirOf(g), f); else if (k == 1) vapPicPath(path, p, sizeof p); else snprintf(p, sizeof p, "/apps/.old/%s", f); if (LittleFS.exists(p)) LittleFS.remove(p); } luaAppForget(f); fsInvalidate();
}
// Між My games і My apps — разом із рекордами й картинкою. nullptr — готово, інакше чому ні
const char* luaAppMove(const char* p, bool toGames) {
  const char* const file = strrchr(p, '/') + 1; const bool g = p[1] == 'g'; if (g == toGames) return nullptr; if (vgmIs(p)) return "Games stay in My games"; const char *to = dirOf(toGames), *from = dirOf(g); char q[FS_PATH], a[FS_PATH + 12], b[FS_PATH + 12]; for (Run& r : runs) if (r.L && r.game == g && !strcmp(r.file, file)) appStop(&r);
  snprintf(q, sizeof q, "%s/%s", to, file); LittleFS.mkdir(to); if (LittleFS.exists(q)) return "This name is taken"; if (!LittleFS.rename(p, q)) return "Failed"; snprintf(a, sizeof a, "%s/data", to); LittleFS.mkdir(a);
  snprintf(a, sizeof a, "%s/data/%s", from, file); snprintf(b, sizeof b, "%s/data/%s", to, file); if (LittleFS.exists(a)) LittleFS.rename(a, b); vapPicPath(p, a, sizeof a); vapPicPath(q, b, sizeof b); if (LittleFS.exists(a)) LittleFS.rename(a, b); fsInvalidate(); return nullptr;
}
// Для веб-меню: що зараз відкрито і чим закінчився останній запуск
void luaAppState(String& run, String& bad, String& err, bool& asks) { asks = scr == S_ASK; const Run* r = front; run = r ? String(dirOf(r->game)) + "/" + r->file : String(); err = errRun.err; bad = err.length() ? String(dirOf(errRun.game)) + "/" + errRun.file : String(); }
// Свої ігри в меню Games — поряд із вбудованими
int luaGames() { if (front) return gamesView ? nApps : 0; if (!gamesView) { gamesView = true; appsGen = fsGen - 1; nApps = 0; l = UiList(); scr = S_LIST; } scanApps(); headersStep(); return nApps; }
bool luaGame(int i, const char*& name, const uint8_t*& icon, const char*& hint) { if (i < 0 || i >= nApps) return false; name = app[i].name; icon = app[i].icon; hint = app[i].hint; return true; }
void luaGameRun(int i) { char p[FS_PATH]; if (i < 0 || i >= nApps) return; gamesView = true; inDir(p, sizeof p, app[i].file); luaAppOpen(p); }

static int permRow[NPERM]; static int nPerm;
static void permScreen() {
  App& a = app[sel]; nPerm = 0; for (int i = 0; i < NPERM; i++) if (a.want >> i & 1) permRow[nPerm++] = i;
  pl.count = nPerm + 1; pl.top = 13; pl.rowH = 12; pl.visible = 4; pl.wrap = true; uiListInput(pl);
  if (keyPressed(BTN_A)) {
    if (pl.idx < nPerm) { a.allow ^= 1 << permRow[pl.idx]; audioEvent(a.allow >> permRow[pl.idx] & 1 ? SND_TOGGLE_ON : SND_TOGGLE_OFF); }
    else { a.asked = true; permsSave(); if (Run* r = findRun(a.file)) r->allow = a.allow & a.want; keyConsumeAll(); scr = S_LIST; if (firstAsk) launch(sel); else { u8g2.startTransition(-1); audioEvent(SND_SUCCESS); } return; }
  }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); if (firstAsk) a.allow = 0; scr = S_LIST; permsLoad(); u8g2.startTransition(-1); return; }
  u8g2.clearBuffer(); char h[40]; snprintf(h, sizeof h, "%s:", a.name); uiHeader(firstAsk ? "Allow access?" : h);
  uiListDraw(pl, [](int i, int y, bool, void*) {
    u8g2.setFont(UI_FONT);
    if (i < nPerm) { uiRowToggle(y, 13, app[sel].allow >> permRow[i] & 1, knob[i]); uiTextFit(5, y + UI_BASE(13), PERM_NAME[permRow[i]], 92); } else uiCenterStr(y + UI_BASE(13), firstAsk ? "Run" : "Save");
  });
  u8g2.sendBuffer();
}

static void runFront() {
  Run* r = front; float dt = gDt(); bool ok = true;
  static uint32_t bHold = 0;                                   // утримати B — вийти з будь-якої програми, навіть якщо вона цього не передбачила
  if (keyRawDown(BTN_B)) { if (!bHold) bHold = millis(); } else bHold = 0;
  ok = call(r, "update", dt);
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); fnt = 1;
  if (ok) { drawing = true; ok = call(r, "draw", dt); drawing = false; }
  u8g2.setDrawColor(1); u8g2.setFontMode(1);
  if (!ok) { errRun = *r; errRun.L = nullptr; appStop(r); scr = S_ERR; audioEvent(SND_ERROR); u8g2.startTransition(0, 300); return; }
  gFxDraw(dt); snapLook(); if (bHold && millis() - bHold > 500) uiHoldShow((millis() - bHold - 500) / 700.0f, "Exit");
  gPresent(dt);
  if (wantExit || (bHold && millis() - bHold > 1200)) {
    wantExit = false; bHold = 0; keyConsumeAll(); audioEvent(SND_BACK); snapEnd(*r); front = nullptr; bool bg = hasFn(r, "background");
    if (bg && (r->allow & P_BACK)) { r->back = true; r->bgT = millis(); uiToast("Works in background"); } else appStop(r);
    if (!direct) u8g2.startTransition(-1);
  }
}

void getGamesOpen(); bool getGamesRun(); static bool getting = false;      // getgames_app.cpp
#if HAS_PSRAM
// ── My games слайдами: ←/→ — ігри, ↓ — про гру, A — грати, утримати A — меню ─────────────────────────────────
static uint8_t* cov = nullptr; static char covOf[FS_NAME] = "", headOf[FS_NAME] = ""; static uint32_t covGen = 0, headGen = 0, moveT = 0; static bool covOk = false; static float bar = 1, sh = 0, shTo = 0; static VapHead* head = nullptr; static uint32_t headSize = 0;
static bool slides() { return gamesView && !vs.abView; }
static void cover(int i) {
  App& a = app[i]; needHeader(a); if (!cov) cov = (uint8_t*)bigAlloc(1024); char p[FS_PATH];
  if (cov && (strcmp(covOf, a.file) || covGen != fsGen)) { inDir(p, sizeof p, a.file); covOk = vapCover(p, cov); strcpy(covOf, a.file); covGen = fsGen; }
  if (cov && covOk) memcpy(u8g2.getBufferPtr(), cov, 1024); else libCover(a.name, a.icon);
}
static void slidesKeys() {                                       // true у shTo — аркуш з описом відкрито
  const int n = nApps + 2, s = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT);
  if (s) { l.idx = (l.idx + s + n) % n; l.cur = l.idx; l.scroll = constrain(l.idx - 1, 0, max(0, n - 3)); moveT = uiStamp(); audioEvent(SND_NAV); u8g2.startTransition(s, keyPressed(s > 0 ? BTN_RIGHT : BTN_LEFT) ? 250 : 130); if (shTo > 47 || l.idx >= nApps) shTo = l.idx < nApps ? 47 : 0; sh = shTo; }
  const int v = keyRepeat(BTN_DOWN) - keyRepeat(BTN_UP); if (v && l.idx < nApps) { if (v > 0) { shTo = shTo < 47 ? 47 : shTo + 16; audioEvent(SND_NAV); } else if (shTo > 0) { shTo = shTo <= 47 ? 0 : max(47.0f, shTo - 16); audioEvent(SND_NAV); moveT = uiStamp(); } }
}
static void slidesDraw() {
  const uint32_t now = millis(); const int i = l.idx; char b[72]; if (!moveT) moveT = uiStamp();
  if (i >= nApps) {                                             // дві картки в кінці, під ними гортаються свої обкладинки
    if (nApps) cover(now / 2600 % nApps); else libCover("Voltix", ICON_MYGAMES); libDim(); u8g2.setDrawColor(1);
    if (i == nApps) libSign(32, ICON_DOWN, "Get games", "ready ones, free"); else libSign(32, ICON_TEXT, "New game", "here, or in web menu"); return;
  }
  App& a = app[i]; cover(i); animTo(bar, now - moveT < 2800 ? 1.0f : 0.0f, 0.3f); const int y = 64 - (int)roundf(11 * bar); animTo(sh, shTo, 0.3f); if (fabsf(sh - shTo) < 0.3f) sh = shTo;
  if (y < 64 && sh < 12) {
    u8g2.setDrawColor(0); u8g2.drawBox(0, y - 1, 128, 65 - y); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); if (findRun(a.file)) strcpy(b, "runs"); else snprintf(b, sizeof b, "%d/%d", i + 1, nApps); const int r = 126 - u8g2.getStrWidth(b); u8g2.drawStr(r, y + 8, b); u8g2.setFont(UI_FONT); uiTextRow(3, y + 9, a.name, r - 7, true);
  }
  if (sh < 0.5f) return;
  if (!head) head = (VapHead*)bigAlloc(sizeof(VapHead)); if (!head) return;
  if (strcmp(headOf, a.file) || headGen != fsGen) { char p[FS_PATH]; inDir(p, sizeof p, a.file); File f = LittleFS.open(p); if (!f) return; headSize = f.size(); vapHead(f, a.file, *head); f.close(); strcpy(headOf, a.file); headGen = fsGen; }
  const char* about = head->about[0] ? head->about : head->hint[0] ? head->hint : "No description yet"; bool wide = false; for (const char* c = about; *c; c++) wide |= (uint8_t)*c >= 0x80;
  u8g2.setFont(u8g2_font_4x6_tf); const int lh = wide ? 8 : 7; const float all = max(47, 36 + uiWrapCount(about, 122) * lh); if (shTo > all) shTo = all; const int top = 64 - (int)roundf(sh); libLift((int)min(sh / 4, 11.0f));
  u8g2.setDrawColor(0); u8g2.drawBox(0, max(0, top - 1), 128, 64 - max(0, top - 1)); u8g2.setDrawColor(1); if (top >= 0) { u8g2.drawHLine(3, top, 122); u8g2.drawPixel(2, top + 1); u8g2.drawPixel(125, top + 1); u8g2.drawPixel(1, top + 2); u8g2.drawPixel(126, top + 2); }
  u8g2.setClipWindow(0, max(0, top + 1), 128, 53); if (top > -20) uiIconLive(4, top + 4, a.icon, true); if (top > -11 && top + 3 < 53) { u8g2.setFont(UI_FONT); uiTextFit(25, top + 12, a.name, 100); }
  snprintf(b, sizeof b, "%s%s%s%s%s%u.%u KB", head->by, head->by[0] ? ", " : "", head->ver[0] ? "v" : "", head->ver, head->ver[0] ? ", " : "", (unsigned)(headSize / 1024), (unsigned)(headSize % 1024 * 10 / 1024)); u8g2.setFont(u8g2_font_4x6_tf); if (top > -20 && top + 14 < 53) uiTextFit(25, top + 20, b, 100);
  uiDrawWrapped(4, top + 31, 122, lh, about, 0, 53); u8g2.setMaxClipWindow();
  const int sy = 53 + (shTo > 0 ? 0 : (int)(11 * (1 - min(1.0f, sh / 47)))); if (sy < 63) { u8g2.setDrawColor(0); u8g2.drawBox(0, sy, 128, 64 - sy); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(4, sy + 8, "A: play"); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(124 - u8g2.getStrWidth("< > next"), sy + 8, "< > next"); uiXorBox(0, sy, 128, 11, 2); }
}
#else
static bool slides() { return false; } static void slidesKeys() {} static void slidesDraw() {} static float shTo = 0;
#endif
// Перечитати теку, а вибраною лишити ту саму гру: щойно скачана зсуває список. Повернулись із гри рідним кодом — вибрати її
static void rescan() {
  char f[FS_NAME] = ""; const int o = nApps, at = l.idx; if (at < o) strlcpy(f, app[at].file, sizeof f); scanApps(); if (o && at >= o) l.idx = at + nApps - o;
  const char* v = gamesView ? vgmPath() : ""; if (v[0]) { const char* b = strrchr(v, '/'); strlcpy(f, b ? b + 1 : v, sizeof f); }
  if (f[0]) for (int i = 0; i < nApps; i++) if (!strcmp(app[i].file, f)) l.idx = i; if (l.idx > nApps + 1) l.idx = 0; l.cur = l.idx;
}
void appLuaRun() {
  const bool g = currentMode == MODE_MYGAMES; if (g != gamesView) { gamesView = g; appsGen = fsGen - 1; nApps = 0; l = UiList(); scr = S_LIST; scanApps(); }
  if (navJustEntered()) { if (!pendingFile[0]) direct = false; if (!front) { rescan(); scr = S_LIST; uiMenuClose(); } }
  if (getting) { if (!getGamesRun()) { getting = false; rescan(); u8g2.startTransition(-1); keyConsumeAll(); } return; }
  if (pendingFile[0]) { char p[FS_NAME]; strlcpy(p, pendingFile, sizeof p); pendingFile[0] = 0; if (Run* r = findRun(p)) appStop(r); else if (front) appStop(front); uiMenuCancel(); scanApps(); for (int i = 0; i < nApps; i++) if (!strcmp(app[i].file, p)) { l.idx = i; l.cur = i; launch(i); break; } return; }
  if (front) { extern uint32_t ledOwnT; if (luaLed) ledOwnT = uiStamp(); runFront(); return; }
  if (luaLed) { luaLed = false; setLed(0, 0, 0); }
  switch (scr) {
    case S_ASK: case S_PERMS: permScreen(); return;
    case S_EDIT: if (!editorRun()) { scr = S_LIST; scanApps(); u8g2.startTransition(-1); } return;
    case S_ERR: {
      const bool canAi = HAS_PSRAM && vs.aiAgent;
      if (canAi && keyPressed(BTN_RIGHT)) { char p[FS_PATH]; inDir(p, sizeof p, errRun.file); char e[128]; strlcpy(e, errRun.err, sizeof e); keyConsumeAll(); errRun.err[0] = 0; scr = S_LIST; if (aiAskFix(p, e)) navGo(MODE_AI); return; }
      if (keyPressed(BTN_B) || keyPressed(BTN_A)) { bool ed = keyPressed(BTN_A); keyConsumeAll(); errRun.err[0] = 0; scr = S_LIST; if (ed) { char p[FS_PATH]; inDir(p, sizeof p, errRun.file); if (editorOpen(p, false)) scr = S_EDIT; } u8g2.startTransition(1); return; }
      u8g2.clearBuffer(); uiHeader("App error"); u8g2.setFont(u8g2_font_4x6_tf); const char* e = errRun.err; int y = 21;
      while (*e && y < 54) { int n = min(31, (int)strlen(e)), k = n; if (e[n]) { while (k > 12 && e[k] != ' ') k--; if (k <= 12) k = n; } char b[34]; strlcpy(b, e, k + 1); u8g2.drawStr(2, y, b); e += k; while (*e == ' ') e++; y += 8; }
      uiFooter(canAi ? "A: edit  >: AI fix" : "A: edit", "B: back"); u8g2.sendBuffer(); return;
    }
    case S_NEW:
      nl.count = 3; nl.top = 13; nl.rowH = 17; nl.visible = 3; nl.two = true; uiListInput(nl);
      if (keyPressed(BTN_B)) { scr = S_LIST; audioEvent(SND_BACK); u8g2.startTransition(-1); return; }
      if (keyPressed(BTN_A)) { tmpl = nl.idx; strlcpy(newName, T_NAME[tmpl], sizeof newName); keyConsumeAll(); kbOpen("App name", newName, sizeof newName); scr = S_NAME; return; }
      u8g2.clearBuffer(); uiHeader("New app"); uiListDraw(nl, [](int i, int y, bool, void*) { static const char* const H[3] = {"counter, saves data", "a game in 30 lines", "pins, background"}; u8g2.setFont(UI_FONT); uiTextFit(6, y + 8, T_NAME[i], 112); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(6, y + 15, H[i]); }); u8g2.sendBuffer(); return;
    case S_NAME: { KbResult k = kbRun(); if (k == KB_RUNNING) return; scr = S_LIST; if (k == KB_DONE && newName[0]) { char f[FS_NAME]; if (makeApp(newName, tmpl, f, sizeof f)) { scanApps(); for (int i = 0; i < nApps; i++) if (!strcmp(app[i].file, f)) { l.idx = i; l.cur = i; } uiToast("Created"); audioEvent(SND_SUCCESS); } } return; }
    default: break;
  }
  if (direct) { direct = false; navBack(); return; }
  // список: програми, останній рядок — «New app»
  headersStep(); l.count = nApps + 1 + gamesView; l.top = 13; l.rowH = 17; l.visible = 3; l.wrap = true; bool onApp = l.idx < nApps; static UiMenuItem mi[11]; static uint8_t act[11]; static int nm = 0; const bool sl = slides();
  if (!uiMenuActive()) {
    if (sl) slidesKeys(); else uiListInput(l); onApp = l.idx < nApps; bool fired = false; const float hold = onApp ? uiHold(BTN_A, 500, fired) : 0; if (sl && hold > 0.25f) uiHoldShow(hold, "Hold A: menu");
    if (keyPressed(BTN_B) || (!sl && keyPressed(BTN_LEFT))) { audioEvent(SND_BACK); if (sl && shTo > 0) { shTo = 0; return; } navBack(); return; }
    if (onApp && (fired || (!sl && keyPressed(BTN_RIGHT)))) {
      nm = 0; auto add = [&](const char* n, uint8_t a) { mi[nm] = {n, nullptr}; act[nm++] = a; };
      add("Run", 0); if (findRun(app[l.idx].file)) add("Stop", 1); if (app[l.idx].want) add("Access", 2); const bool nat = vgmIs(app[l.idx].file); if (!nat) add("Edit", 3); if (HAS_PSRAM && vs.aiAgent && !nat) add("Ask AI", 6); { char o[FS_PATH]; snprintf(o, sizeof o, "/apps/.old/%s", app[l.idx].file); if (HAS_PSRAM && LittleFS.exists(o)) add("Undo AI edit", 5); } add("Send", 7); if (!nat) add(gamesView ? "To My apps" : "To My games", 8); add("Delete", 4); if (HAS_PSRAM && gamesView) { add("View", 9); mi[nm - 1].value = sl ? "slides" : "list"; } uiMenuOpen();
    } else if (keyTapped(BTN_A, 500)) { if (onApp) launch(l.idx); else { audioEvent(SND_SELECT); u8g2.startTransition(1); keyConsumeAll();
      if (gamesView && l.idx == nApps) { getting = true; getGamesOpen(); } else if (gamesView) { tmpl = 1; strlcpy(newName, "My game", sizeof newName); kbOpen("Game name", newName, sizeof newName); scr = S_NAME; } else { scr = S_NEW; nl = UiList(); } } return; }
  }
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); if (sl) slidesDraw(); else {
  uiHeader(gamesView ? "My games" : "My apps");
  uiListDraw(l, [](int i, int y, bool s, void*) {
    if (gamesView && i == nApps) { uiIconLive(4, y, ICON_DOWN, s); u8g2.setFont(UI_FONT); u8g2.drawStr(26, y + 11, "Get games"); return; }
    if (i >= nApps) { u8g2.drawRFrame(5, y + 1, 14, 14, 3); u8g2.drawBox(9, y + 7, 6, 2); u8g2.drawBox(11, y + 5, 2, 6); u8g2.setFont(UI_FONT); u8g2.drawStr(26, y + 11, gamesView ? "New game" : "New app"); return; }
    u8g2.drawXBM(4, y, 16, 16, app[i].icon); bool on = findRun(app[i].file); u8g2.setFont(UI_FONT); uiTextRow(26, y + 11, app[i].name, on ? 74 : 92, s);
    if (on) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(103, y + 10, "runs"); }
  }); }
  if (uiMenuActive()) {
    int r = uiMenuRun(mi, nm);
    if (r >= 0) {
      uiMenuClose(); char p[FS_PATH]; App& a = app[l.idx]; inDir(p, sizeof p, a.file); sel = l.idx;
      switch (act[r]) {
        case 0: launch(l.idx); return;
        case 1: appStop(findRun(a.file)); uiToast("Stopped"); break;
        case 2: scr = S_PERMS; firstAsk = false; pl = UiList(); for (float& k : knob) k = -1; u8g2.startTransition(1); return;
        case 3: if (Run* x = findRun(a.file)) appStop(x); if (editorOpen(p, false)) { scr = S_EDIT; u8g2.startTransition(1); } return;
        case 5: {                                            // поміняти місцями з попередньою версією: повторний вибір поверне назад
          if (Run* x = findRun(a.file)) appStop(x); char o[FS_PATH]; snprintf(o, sizeof o, "/apps/.old/%s", a.file); bool ok = LittleFS.rename(p, "/apps/.old/swap") && LittleFS.rename(o, p); LittleFS.rename("/apps/.old/swap", ok ? o : p); fsInvalidate(); scanApps(); uiToast(ok ? "Previous version is back" : "Failed"); return; }
        case 6: { extern void aiAskAbout(const char* path); aiAskAbout(p); navGo(MODE_AI); return; }
        case 4: if (uiConfirm(gamesView ? "Delete game" : "Delete app", a.name, "and its saved data?")) { luaAppDelete(p); scanApps(); if (l.idx > nApps) l.idx = nApps; uiToast("Deleted", ICON_TRASH); audioEvent(SND_SUCCESS); } return;
        case 7: { extern void friendsSend(const char* path); friendsSend(p); return; }
        case 9: vs.abView = !vs.abView; settingsSave(); shTo = 0; u8g2.startTransition(0); return;
        case 8: { const char* e = luaAppMove(p, !gamesView); scanApps(); if (l.idx > nApps) l.idx = nApps; uiToast(e ? e : gamesView ? "Now in My apps" : "Now in My games"); audioEvent(e ? SND_ERROR : SND_SUCCESS); return; }
      }
    }
  }
  u8g2.sendBuffer();
}
