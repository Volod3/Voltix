// GameOS — «Get games»: ігри Arduboy просто з інтернету
// ──────────────────────────────────────────────────────────────────────────────
// Список (docs/arduboy.txt) і картинки (docs/arduboy.pic) вшито в прошивку: гортати можна й без мережі, а свіжіший список
// приїжджає сам. Ігри приставка качає напряму зі збірки github.com/eried/ArduboyCollection — у фоні, чергою (downloads.cpp).
#include "../voltix.h"
#include "../system/board.h"
#include "../system/inet.h"
#include "../system/net.h"
#include "../system/disks.h"
#include "../system/downloads.h"
#include "../system/pics.h"
#if HAS_ARDUBOY
static const char* const LIST_URL = "https://raw.githubusercontent.com/Volod3/Voltix/main/docs/arduboy.txt";
static const char* const LIST_FILE = "/arduboy/.games";
struct Game { const char *name, *by, *about, *lic, *path; uint16_t kb; uint8_t cat; bool have; };
struct List { char* text; Game* g; uint16_t* pick; int n, nCat, nPick, rev; const char* base; const char* cats[16]; uint16_t catN[16]; };
static List L = {};                                                // pick — що показує список: номери в g
enum Scr : uint8_t { S_CATS, S_LIST, S_GAME, S_SHOW }; static Scr scr = S_CATS, from = S_CATS;      // from — куди повертає B зі сторінки гри
static UiList cl, gl; static bool typing = false, fresh = false; static char query[24] = ""; static uint32_t seenGen = 0;
static int cur = 0; static char play[FS_PATH] = "";
const char* shopPlay() { static char p[FS_PATH]; strcpy(p, play); play[0] = 0; return p; }      // «A: play» — запускає екран Arduboy

static void drop() { free(L.text); free(L.g); free(L.pick); L = {}; }
static void gamePathOf(const Game& x, char* out, size_t n) {      // назва файлу — назва гри без знаків, яких диск не любить
  char b[48]; int k = 0; for (const char* c = x.name; *c && k < 46; c++) b[k++] = strchr("/\\:*?\"<>|", *c) ? '-' : *c; while (k && (b[k - 1] == ' ' || b[k - 1] == '.')) k--; b[k] = 0; snprintf(out, n, "/arduboy/%s.hex", b);
}
static void markHave() {
  seenGen = dlGen; for (int i = 0; i < L.n; i++) L.g[i].have = false;
  fsList("/arduboy", [](const char* n, bool, void*) { for (int i = 0; i < L.n; i++) if (!L.g[i].have) { char p[FS_PATH]; gamePathOf(L.g[i], p, sizeof p); if (!strcasecmp(p + 9, n)) { L.g[i].have = true; break; } } return true; });
}
static int revOf(const char* s, size_t n) { const char* p = (const char*)memchr(s, '#', min<size_t>(n, 300)); return p ? atoi(p + 1) : 0; }      // «#20261231» — дата списку
static bool parse(const char* s, size_t n) {
  drop(); if (n < 100 || *s != '!') return false; L.text = (char*)bigAlloc(n + 1); if (!L.text) return false; memcpy(L.text, s, n); L.text[n] = 0; L.rev = revOf(s, n);
  int lines = 1; for (size_t i = 0; i < n; i++) lines += L.text[i] == '\n'; L.g = (Game*)bigCalloc(sizeof(Game) * lines); L.pick = (uint16_t*)bigAlloc(2 * lines); if (!L.g || !L.pick) { drop(); return false; }
  for (char *l = L.text, *e; l && *l; l = e) {
    e = strchr(l, '\n'); if (e) *e++ = 0;
    if (*l == '!') { L.base = l + 1; continue; } if (*l == '*') { if (L.nCat < 16) { L.cats[L.nCat] = l + 1; L.catN[L.nCat++] = 0; } continue; }
    const char* f[6]; int k = 0; char* c = l; while (k < 6) { f[k++] = c; c = strchr(c, '|'); if (!c) break; *c++ = 0; } if (k < 6 || !L.nCat || L.n >= lines) continue;
    L.g[L.n++] = {f[0], f[1], f[2], f[3], f[4], (uint16_t)atoi(f[5]), (uint8_t)(L.nCat - 1), false}; L.catN[L.nCat - 1]++;
  }
  markHave(); return L.n > 0 && L.base && *L.base;
}
#if defined(GAMEOS_EMU)
static const std::string& builtin() { static std::string s; if (s.empty()) if (FILE* f = fopen("../../docs/arduboy.txt", "rb")) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, f)) > 0) s.append(t, n); fclose(f); } return s; }
#define LIST0 builtin().data()
#define LISTN builtin().size()
#else
extern const char LIST0[] asm("_binary_docs_arduboy_txt_start"), LIST1[] asm("_binary_docs_arduboy_txt_end");
#define LISTN size_t(LIST1 - LIST0 - 1)
#endif
const char* shopText(size_t& n) { n = LISTN; return LIST0; }      // каталог для веб-меню
static void loadList() {                                          // на диску список, новіший за вшитий, — беремо його; старіший — прибираємо
  File f = LittleFS.open(LIST_FILE, "r"); const size_t n = f ? f.size() : 0; char* b = n && n < 200000 ? (char*)bigAlloc(n + 1) : nullptr; bool ok = b && f.read((uint8_t*)b, n) == n; if (f) f.close();
  if (ok) { b[n] = 0; ok = revOf(b, n) > revOf(LIST0, LISTN); if (!ok) { LittleFS.remove(LIST_FILE); fsInvalidate(); } } if (!(ok && parse(b, n))) parse(LIST0, LISTN); free(b);
}
static void freshList() {                                         // приїхав список із мережі
  const char* b; size_t n; if (!dlListTake(b, n)) return; fresh = true; if (revOf(b, n) <= max(L.rev, revOf(LIST0, LISTN))) { inetFree(IJ_SHOP); return; }
  LittleFS.mkdir("/arduboy"); File f = LittleFS.open(LIST_FILE, "w"); if (f) { f.write((const uint8_t*)b, n); f.close(); fsInvalidate(); } if (scr == S_CATS) parse(b, n); inetFree(IJ_SHOP);
}
void shopOpen() { scr = S_CATS; cl = UiList(); typing = false; if (!L.n) loadList(); else markHave(); if (!fresh && netState() == NET_CONNECTED && !dlCount()) dlList(LIST_URL); }
void shopClose() { const char* b; size_t n; dlListTake(b, n); drop(); }
bool shopSample(char* out, size_t n) { out[0] = 0; if (!LISTN) return false; for (int k = 0; k < 40; k++) { const char *s = LIST0, *p = s + random(LISTN - 400); p = (const char*)memchr(p, '\n', 1400); if (!p || strchr("!*#", p[1])) continue; const char* e = strchr(p + 1, '|'); if (!e || (size_t)(e - p) > n) continue; memcpy(out, p + 1, e - p - 1); out[e - p - 1] = 0; return true; } return false; }

// ── Завантаження ─────────────────────────────────────────────────────────────
static const char* whyNot(const Game& x) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); return dlWhy(p); }
static DlState loading(const Game& x) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); return dlState(p); }
static bool startLoad(const Game& x) {
  if (netState() != NET_CONNECTED) { uiToast("Connect to Wi-Fi first", ICON_WIFI); audioEvent(SND_ERROR); return false; }
  if (diskFreeFor("/arduboy") < x.kb * 1024u + 16384) { uiToast("Disk is full", ICON_FOLDER); audioEvent(SND_ERROR); return false; }
  String u = L.base; for (const char* p = x.path; *p;) { const char* e = strchr(p, '/'); String part = e ? String(p).substring(0, e - p) : String(p); u += urlEncode(part.c_str()); if (!e) break; u += '/'; p = e + 1; }
  char path[FS_PATH]; gamePathOf(x, path, sizeof path); if (!dlAdd(x.name, u.c_str(), path, x.kb * 1024u)) { uiToast("Queue is full, wait a bit", ICON_DOWN); audioEvent(SND_ERROR); return false; }
  audioEvent(SND_SELECT); return true;
}
bool shopGet(const char* name, char* err, size_t n) {              // те саме з телефона: гра стає в чергу, хай там що на екрані
  const bool was = L.n; if (!was) loadList(); bool found = false, good = false; err[0] = 0;
  for (int i = 0; i < L.n && !found; i++) if (!strcmp(L.g[i].name, name)) { found = true; if (netState() != NET_CONNECTED) strlcpy(err, "приставка без інтернету: підключи її до Wi-Fi", n); else good = startLoad(L.g[i]); }
  if (!good && !err[0]) strlcpy(err, found ? "черга повна або диск заповнений" : "немає такої гри", n); if (!was) drop(); return good;
}
// Позначка стану 7×7: галочка — гра вже тут, стрілка — їде, крапки — чекає в черзі
static void mark(int x, int y, const Game& g) {
  const DlState d = loading(g); const uint32_t t = millis();
  if (d == DL_LOAD || d == DL_SAVE) { const int k = t / 90 % 4; u8g2.drawVLine(x + 3, y + max(0, k - 1), 4); u8g2.drawHLine(x + 1, y + k + 2 - max(0, k - 2), 5); u8g2.drawHLine(x + 2, y + k + 3 - max(0, k - 2), 3); u8g2.drawHLine(x, y + 7, 7); }
  else if (d == DL_WAIT) for (int i = 0; i < 3; i++) u8g2.drawBox(x + i * 3, y + 4 - (t / 200 % 4 == (uint32_t)i), 2, 2);
  else if (d == DL_FAIL) { u8g2.drawVLine(x + 3, y + 1, 4); u8g2.drawPixel(x + 3, y + 6); }
  else if (g.have) for (int k = 0; k < 2; k++) { u8g2.drawLine(x, y + 3 + k, x + 2, y + 5 + k); u8g2.drawLine(x + 2, y + 5 + k, x + 6, y + 1 + k); }
}

// ── Екрани ───────────────────────────────────────────────────────────────────
static bool has(const char* a, const char* q) { const size_t n = strlen(q); for (; *a; a++) if (!strncasecmp(a, q, n)) return true; return false; }
static void showCat(int c) {                                      // -1 — те, що знайшов пошук; спершу збіги в назві, потім в авторах і описах
  L.nPick = 0; for (int pass = 0; pass < (c < 0 ? 2 : 1); pass++) for (int i = 0; i < L.n; i++) { const Game& x = L.g[i]; const bool name = c < 0 && has(x.name, query); if (c >= 0 ? x.cat == c : pass ? !name && (has(x.by, query) || has(x.about, query)) : name) L.pick[L.nPick++] = i; }
  gl = UiList(); scr = S_LIST; keyConsumeAll(); u8g2.startTransition(1);
}
static uint32_t coverT = 0, pageT = 0, busyT = 0, rollT = 0; static float sc = 0, want = 0; static int coverX = 0; static const uint32_t GROW = 260, HOLD = 1150, SHRINK = 280;
static void openGame(int i, int x) { cur = i; sc = want = 0; picTitle(L.g[i].name); rollT = millis() + GROW + HOLD; coverT = uiStamp(); coverX = x; if (x < 0) coverT -= GROW; scr = S_GAME; busyT = 0; keyConsume(BTN_A); }      // x — де стояла мініатюра; −1 — картинка одразу на весь екран

static uint32_t spinT = 0, spinNext = 0; static const uint32_t SPIN = 1100;      // «Surprise me»: картинки миготять, як барабан, і спиняються на одній
static void spin() { from = S_CATS; scr = S_GAME; coverT = 0; spinT = uiStamp(); spinNext = 0; audioEvent(SND_SELECT); }
static bool spinRun() {
  const uint32_t e = millis() - spinT; if (e >= SPIN) { spinT = 0; audioEvent(SND_SUCCESS); openGame(cur, -1); return false; }
  if (e >= spinNext) { spinNext = e + 45 + (e * e) / 9000; int k = random(L.n); cur = k; audioEvent(SND_NAV); }
  u8g2.clearBuffer(); if (!picZoom(L.g[cur].name, 0, 0, 1)) picLive(L.g[cur].name, 32, 16); const int jolt = 3 - (int)min<uint32_t>(3, (spinNext - e) / 12); if (jolt > 0) { uint8_t* b = u8g2.getBufferPtr(); for (int x = 0; x < 128; x++) if (x & 1) for (int p = 0; p < 8; p++) b[p * 128 + x] = b[p * 128 + x] << jolt; } u8g2.sendBuffer(); return true;
}

bool shopShowing() { return L.n && scr == S_SHOW && currentMode == MODE_ARDUBOY; }      // заставка приставки не перебиває показ
static uint32_t showT = 0; static int showK = 0, showStep = 1, showSeed = 0; static const uint32_t EACH = 5200;      // «Slideshow»: заставка й кадр кожної гри на весь екран
static int showAt(int k) { return ((showSeed + (int64_t)k * showStep) % L.n + L.n) % L.n; }
static void showStart() { showSeed = random(L.n); showStep = 101; auto gcd = [](int a, int b) { while (b) { const int t = a % b; a = b; b = t; } return a; }; while (gcd(showStep, L.n) != 1) showStep++; showK = 0; showT = millis(); scr = S_SHOW; u8g2.startTransition(1); }
static void showRun() {
  const int step = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (keyPressed(BTN_B)) { audioEvent(SND_BACK); scr = S_CATS; u8g2.startTransition(-1); return; }
  if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); from = S_SHOW; openGame(showAt(showK), -1); coverT -= HOLD; return; }
  if (step || millis() - showT > EACH) { showK += step ? step : 1; showT = millis(); if (step) audioEvent(SND_NAV); u8g2.startTransition(step ? step : 1); }
  const Game& x = L.g[showAt(showK)]; const uint32_t e = millis() - showT; u8g2.clearBuffer(); if (!picZoom(x.name, 0, 0, 1)) picLive(x.name, 32, 12);
  const float k = e < 2300 ? 1 : 1 - easeInOutQuad(min(1.0f, (e - 2300) / 260.0f)); const int y = 64 - (int)roundf(11 * k); if (y < 64) { u8g2.setDrawColor(0); u8g2.drawBox(0, y - 1, 128, 65 - y); u8g2.setDrawColor(1); u8g2.setFont(UI_FONT); uiTextFit(3, y + 9, x.name, 92); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(126 - u8g2.getStrWidth("A: more"), y + 8, "A: more"); }
  u8g2.sendBuffer();
}

static void catItem(int i, int y, bool sel, void*) {
  const uint8_t* ic = ICON_ARDUBOY; char b[8] = ""; const char* n;
  if (i == 0) { ic = ICON_SEARCH; n = "Search"; } else if (i == 1) { ic = ICON_DICE; n = "Surprise me"; } else if (i == 2) { ic = ICON_SLIDES; n = "Slideshow"; }
  else {
    n = L.cats[i - 3]; snprintf(b, sizeof b, "%u", L.catN[i - 3]); static const struct { const char* n; const uint8_t* ic; } IC[] = {{"Arcade", ICON_INVADER}, {"Puzzle", ICON_BLOCKS}, {"Application", ICON_APPS}, {"Action", ICON_FLASH}, {"Shooter", ICON_TANK}, {"RPG", ICON_KEY}, {"Platformer", ICON_HOPPER}, {"Misc", ICON_STAR}, {"Demo", ICON_VIDEO}, {"Racing", ICON_STOPWATCH}, {"Sports", ICON_PONG}};
    for (auto& k : IC) if (!strcmp(k.n, n)) ic = k.ic;
  }
  uiIconLive(4, y, ic, sel); u8g2.setFont(UI_FONT); uiTextRow(26, y + 11, n, 76, sel); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(b), y + 10, b);
}
static void gameItem(int i, int y, bool sel, void*) { const Game& x = L.g[L.pick[i]]; const bool m = x.have || loading(x) != DL_NONE; u8g2.setFont(UI_FONT); uiTextRow(3, y + 9, x.name, m ? 42 : 51, sel); if (m) mark(47, y + 2, x); }

static void listRun() {
  gl.count = L.nPick; gl.top = 13; gl.rowH = 12; gl.visible = 4; gl.wrap = true; gl.w = 62;
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); scr = S_CATS; u8g2.startTransition(-1); return; }
  uiListInput(gl); const Game& x = L.g[L.pick[gl.idx]]; bool fired = false; const DlState d = loading(x); const bool idle = d == DL_NONE || d == DL_FAIL; const float h = x.have || !idle ? 0 : uiHold(BTN_A, 650, fired); if (h > 0.25f) uiHoldShow(h, "Hold A: download");
  if (fired) startLoad(x); else if (keyTapped(BTN_A, 600) || keyPressed(BTN_RIGHT)) { audioEvent(SND_SELECT); from = S_LIST; openGame(L.pick[gl.idx], 64); }
  uiHeader(x.name); uiListDraw(gl, gameItem); picLive(x.name, 64, 14); u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(64, 54, *x.by ? x.by : "unknown author", 64);
  char b[16]; if (d == DL_LOAD || d == DL_SAVE) snprintf(b, sizeof b, "loading %d%%", (int)(dlProgress() * 100)); else if (d == DL_WAIT) strcpy(b, "in the queue"); else if (x.have) strcpy(b, "ready to play"); else snprintf(b, sizeof b, "%u KB", x.kb); if (d == DL_FAIL) uiTextRow(64, 62, whyNot(x), 64, true); else u8g2.drawStr(64, 62, b); u8g2.sendBuffer();
}

static void pageRun() {
  if (spinT) { if (keyPressed(BTN_B)) { spinT = 0; scr = S_CATS; audioEvent(SND_BACK); u8g2.startTransition(-1); return; } if (spinRun()) return; }
  const uint32_t now = millis(), e = now - coverT; const bool cover = coverT && e < GROW + HOLD + SHRINK && vs.animSpeed != 3; if (!cover) coverT = 0; const bool full = cover && e < GROW + HOLD;
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); scr = from; showT = now - 2600; u8g2.startTransition(-1); return; }
  const int step = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT);
  if (step) { if (from == S_CATS) { spin(); return; } audioEvent(SND_NAV); if (from == S_LIST) { gl.idx = (gl.idx + step + gl.count) % gl.count; cur = L.pick[gl.idx]; } else cur = showAt(showK += step); u8g2.startTransition(step); openGame(cur, -1); coverT -= 350; return; }
  const Game& x = L.g[cur]; const DlState d = loading(x); const bool idle = d == DL_NONE || d == DL_FAIL;
  if (keyPressed(BTN_A)) {
    if (full && e > GROW) { coverT = now - GROW - HOLD; rollT = now + SHRINK; }      // картинка вже велика: A одразу і згортає її, і діє
    if (x.have && idle) { gamePathOf(x, play, sizeof play); audioEvent(SND_SELECT); return; }
    if (idle) { if (startLoad(x)) busyT = now; } else if (now - busyT > 900) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); dlCancel(p); audioEvent(SND_BACK); uiToast("Cancelled"); }
  }
  // Сторінка їде цілою: картинка й підписи згори, під ними опис. ↑/↓ — вручну, інакше поволі сама
  u8g2.setFont(u8g2_font_4x6_tf); const char* about = *x.about ? x.about : "No description. Just try it!"; static char oops[110]; if (d == DL_FAIL) { snprintf(oops, sizeof oops, "Not downloaded. %s. Press A to try again.", whyNot(x)); about = oops; } const int rows = uiWrapCount(about, 124), over = rows > 1 ? rows * 7 - 6 : 0;
  if (!full && keyRepeat(BTN_DOWN)) { want = min((float)over, want + 14); rollT = now + 6000; }
  if (!full && keyPressed(BTN_UP) && want < 1) { audioEvent(SND_SELECT); openGame(cur, 0); return; }                    // ↑ на початку — картинка на весь екран
  if (!full && keyRepeat(BTN_UP)) { want = max(0.0f, want - 14); rollT = now + 6000; }
  if ((int32_t)(now - rollT) > 1700 && over) { if (want < over) { want = min((float)over, want + uiDt() * 5.8f); sc = max(sc, want); if (want >= over) rollT = now + 1300; } else { want = 0; rollT = now + 1500; } }      // рядок за 1,2 с; у кінці — пауза і назад
  animTo(sc, want, 0.3f); if (fabsf(sc - want) < 0.3f) sc = want; const int y0 = 13 - (int)roundf(sc);
  u8g2.clearBuffer(); u8g2.setFontMode(1); uiHeader(x.name); u8g2.setClipWindow(0, 12, 128, 53); picLive(x.name, 0, y0, 12, 53); u8g2.setFont(u8g2_font_4x6_tf);
  char b[48]; snprintf(b, sizeof b, "by %s", *x.by ? x.by : "unknown"); const int r = min(3, uiWrapCount(b, 58)); uiDrawWrapped(68, y0 + 7, 58, 7, b, 12, min(53, y0 + 3 * 7 + 2)); snprintf(b, sizeof b, "%u KB", x.kb); if (y0 + 14 + r * 7 < 60) u8g2.drawStr(68, y0 + 9 + r * 7, b); if (*x.lic && r < 3 && y0 + 16 + r * 7 < 60) uiTextFit(68, y0 + 16 + r * 7, x.lic, 58);
  uiDrawWrapped(2, y0 + 39, 124, 7, about, 12, 60); u8g2.setMaxClipWindow(); u8g2.setDrawColor(0); u8g2.drawBox(0, 53, 128, 11); u8g2.setDrawColor(1);
  // Нижня смужка: заливається разом із завантаженням
  const bool load = d == DL_LOAD || d == DL_SAVE; const char* a = load ? "Loading" : d == DL_WAIT ? "In the queue" : d == DL_FAIL ? "A: try again" : x.have ? "A: play" : "A: download"; char pct[8] = ""; if (load) snprintf(pct, sizeof pct, " %d%%", (int)(dlProgress() * 100)); snprintf(b, sizeof b, "%s%s", a, pct);
  const char* n = !idle ? "A: cancel" : from == S_CATS ? "< > another" : "< > next"; if (!idle) u8g2.drawRFrame(0, 53, 128, 11, 2); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(4, 61, b); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(124 - u8g2.getStrWidth(n), 61, n);
  if (idle) uiXorBox(0, 53, 128, 11, 2); else if (load) { const int w = (int)(dlProgress() * 124); if (w > 0) { u8g2.setDrawColor(2); u8g2.drawBox(2, 55, w, 7); u8g2.setDrawColor(1); } }
  if (cover) { const float k = e < GROW ? easeOutCubic((float)e / GROW) : full ? 1 : 1 - easeInOutQuad((float)(e - GROW - HOLD) / SHRINK); if (!picZoom(x.name, full ? max(0, coverX) : 0, full ? 14 : 13, k)) coverT = 0; }
  u8g2.sendBuffer();
}

bool shopRun() {                                                  // false — вийшли
  freshList(); if (seenGen != dlGen) markHave();
  if (typing) { const KbResult r = kbRun(); if (r == KB_RUNNING) return true; typing = false; if (r == KB_DONE && query[0]) { showCat(-1); if (!L.nPick) { scr = S_CATS; uiToast("Nothing found", ICON_SEARCH); audioEvent(SND_ERROR); } } return true; }
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1);
  if (!L.n) { if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); return false; } uiHeader("Get games"); u8g2.setFont(UI_FONT); uiCenterStr(38, "Not enough memory"); u8g2.sendBuffer(); return true; }
  if (scr == S_LIST) { listRun(); return true; } if (scr == S_GAME) { pageRun(); return true; } if (scr == S_SHOW) { showRun(); return true; }
  cl.count = L.nCat + 3; cl.top = 13; cl.rowH = 17; cl.visible = 3; cl.wrap = true; uiListInput(cl);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); return false; }
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    if (cl.idx == 1) { spin(); return true; } audioEvent(SND_SELECT); if (cl.idx == 0) { query[0] = 0; kbOpen("Name, author, word", query, sizeof query); typing = true; } else if (cl.idx == 2) showStart(); else showCat(cl.idx - 3); return true;
  }
  char h[24]; snprintf(h, sizeof h, "Get games: %d", L.n); uiHeader(h); uiListDraw(cl, catItem); u8g2.sendBuffer(); return true;
}
#endif
