// GameOS — бібліотека ігор Arduboy
// ──────────────────────────────────────────────────────────────────────────────
// Одне слайд-шоу з розділами: ←/→ — ігри, ↑/↓ — розділи. Перший — свої ігри, далі музей TEAM a.r.g. і ще понад триста зі збірки
// eried/ArduboyCollection, останній — пошук і випадкова гра. Картинки на весь екран, точка в точку. Хто любить списки — «List view».
// Каталог (docs/arduboy.txt) і картинки (docs/arduboy.pic) вшито в прошивку: гортати можна й без мережі, а свіжіший каталог
// приїжджає сам. Ігри приставка качає напряму з їхніх сторінок — у фоні, чергою (downloads.cpp).
#include "../voltix.h"
#include "../system/board.h"
#include "../system/inet.h"
#include "../system/net.h"
#include "../system/disks.h"
#include "../system/downloads.h"
#include "../system/promicro.h"
#include "../system/pics.h"
#include "../system/library.h"
#if HAS_ARDUBOY
static const char* const LIST_URL = "https://raw.githubusercontent.com/Volod3/Voltix/main/docs/arduboy.txt";
static const char* const LIST_FILE = "/arduboy/.games";

// ═══════════ Каталог ═════════════════════════════════════════════════════════
struct Game { const char *name, *by, *about, *lic, *path; uint32_t file; uint16_t kb; uint8_t cat; bool have; };      // file — відбиток назви файлу
static const int CATS = 20;
struct List { char* text; Game* g; uint16_t* pick; int n, nCat, nPick, rev; const char* base; const char* cats[CATS]; uint16_t catN[CATS], cat0[CATS]; };      // pick — знайдене пошуком: номери в g; cat0 — перша гра розділу
static List L = {};
struct Mine { char file[FS_NAME]; bool save; int16_t g; };         // свої ігри: g — номер у каталозі, −1 — там такої немає
static Mine* mine = nullptr; static int nMine = 0; static uint32_t seenFs = 0; static const int MINE_MAX = 64;

static void drop() { free(L.text); free(L.g); free(L.pick); L = {}; }
static void gamePathOf(const Game& x, char* out, size_t n) {      // назва файлу — назва гри без знаків, яких диск не любить
  char b[48]; int k = 0; for (const char* c = x.name; *c && k < 46; c++) b[k++] = strchr("/\\:*?\"<>|", *c) ? '-' : *c; while (k && (b[k - 1] == ' ' || b[k - 1] == '.')) k--; b[k] = 0; snprintf(out, n, "/arduboy/%s.hex", b);
}
static uint32_t fileId(const char* s) { uint32_t h = 2166136261u; for (; *s; s++) h = (h ^ (uint8_t)tolower((uint8_t)*s)) * 16777619u; return h; }
static void minePath(const Mine& m, char* p) { snprintf(p, FS_PATH, "/arduboy/%s", m.file); }
static void savePath(const Mine& m, char* p) { minePath(m, p); strcpy(p + strlen(p) - 4, ".eep"); }
static uint32_t stemId(const char* s) { char b[FS_NAME]; strlcpy(b, s, sizeof b); if (char* d = strrchr(b, '.')) *d = 0; return fileId(b); }
static void scan() {                                               // що лежить на диску: лише коли там щось змінилось. Один прохід папкою: питати диск про кожне збереження окремо — це десята частка секунди на рівному місці
  seenFs = fsGen; nMine = 0; if (!mine) mine = (Mine*)bigCalloc(sizeof(Mine) * MINE_MAX); if (!mine) return; struct Saves { uint32_t id[96]; int n; } sv; sv.n = 0;
  fsList("/arduboy", [](const char* n, bool, void* x) {
    const size_t l = strlen(n); Saves& s = *(Saves*)x; if (l <= 4 || l >= sizeof mine[0].file || *n == '.') return true;
    if (!strcasecmp(n + l - 4, ".hex")) { if (nMine < MINE_MAX) { strcpy(mine[nMine].file, n); mine[nMine++].save = false; } } else if (!strcasecmp(n + l - 4, ".eep") && s.n < 96) s.id[s.n++] = stemId(n);
    return true;
  }, &sv);
  for (int i = 1; i < nMine; i++) for (int j = i; j > 0 && strcasecmp(mine[j].file, mine[j - 1].file) < 0; j--) std::swap(mine[j], mine[j - 1]);
  for (int i = 0; i < L.n; i++) L.g[i].have = false;
  for (int i = 0; i < nMine; i++) { Mine& m = mine[i]; const uint32_t st = stemId(m.file); for (int k = 0; k < sv.n && !m.save; k++) m.save = sv.id[k] == st; m.g = -1; const uint32_t id = fileId(m.file); for (int k = 0; k < L.n; k++) if (L.g[k].file == id) { m.g = k; L.g[k].have = true; break; } }
}
static int revOf(const char* s, size_t n) { const char* p = (const char*)memchr(s, '#', min<size_t>(n, 300)); return p ? atoi(p + 1) : 0; }      // «#20261231» — дата списку
static bool parse(const char* s, size_t n) {
  drop(); if (n < 100 || *s != '!') return false; L.text = (char*)bigAlloc(n + 1); if (!L.text) return false; memcpy(L.text, s, n); L.text[n] = 0; L.rev = revOf(s, n);
  int lines = 1; for (size_t i = 0; i < n; i++) lines += L.text[i] == '\n'; L.g = (Game*)bigCalloc(sizeof(Game) * lines); L.pick = (uint16_t*)bigAlloc(2 * lines); if (!L.g || !L.pick) { drop(); return false; }
  for (char *l = L.text, *e; l && *l; l = e) {
    e = strchr(l, '\n'); if (e) *e++ = 0;
    if (*l == '!') { L.base = l + 1; continue; } if (*l == '#') continue; if (*l == '*') { if (L.nCat < CATS) { L.cats[L.nCat] = l + 1; L.cat0[L.nCat] = L.n; L.catN[L.nCat++] = 0; } continue; }
    const char* f[6]; int k = 0; char* c = l; while (k < 6) { f[k++] = c; c = strchr(c, '|'); if (!c) break; *c++ = 0; } if (k < 6 || !L.nCat || L.n >= lines) continue;
    Game& x = L.g[L.n++]; x.name = f[0]; x.by = f[1]; x.about = f[2]; x.lic = f[3]; x.path = f[4]; x.kb = (uint16_t)atoi(f[5]); x.cat = (uint8_t)(L.nCat - 1); L.catN[L.nCat - 1]++; char p[FS_PATH]; gamePathOf(x, p, sizeof p); x.file = fileId(p + 9);
  }
  scan(); return L.n > 0 && L.base && *L.base;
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

// ═══════════ Де ми зараз ═════════════════════════════════════════════════════
enum Scr : uint8_t { S_SHELF, S_PAGE, S_SHOW }; static Scr scr = S_SHELF, from = S_SHELF;      // полиця (слайди чи список), сторінка гри, показ; from — куди повертає B зі сторінки
static enum : uint8_t { T_NONE, T_SEARCH, T_NAME } typing = T_NONE;      // що зараз пишуть на клавіатурі
static int sec = 0, at[CATS + 3] = {}, pg = 0; static bool found = false, fresh = false, leave = false;      // розділ і місце в кожному; pg — гра на сторінці; found — є розділ зі знайденим
static char query[24] = "", newName[FS_NAME] = "", play[FS_PATH] = ""; static uint32_t moveT = 0, secT = 0; static float bar = 1; static UiList ll;
static void loadList() {                                          // на диску список, новіший за вшитий, — беремо його; старіший — прибираємо
  File f = LittleFS.open(LIST_FILE, "r"); const size_t n = f ? f.size() : 0; char* b = n && n < 200000 ? (char*)bigAlloc(n + 1) : nullptr; bool ok = b && f.read((uint8_t*)b, n) == n; if (f) f.close();
  if (ok) { b[n] = 0; ok = revOf(b, n) > revOf(LIST0, LISTN); if (!ok) { LittleFS.remove(LIST_FILE); fsInvalidate(); } } if (!(ok && parse(b, n))) parse(LIST0, LISTN); free(b);
}
static void refresh() {                                            // щось на диску змінилось: лишаємось на тій самій грі, навіть коли її номер інший
  char was[FS_NAME] = ""; if (at[0] < nMine) strcpy(was, mine[at[0]].file); scan(); for (int i = 0; i < nMine; i++) if (!strcmp(mine[i].file, was)) at[0] = i; at[0] = constrain(at[0], 0, max(0, nMine - 1));
}
static void freshList() {                                         // приїхав каталог із мережі: стає на місце, коли його ніхто не гортає
  const char* b; size_t n; if (!dlListTake(b, n)) return; fresh = true; if (revOf(b, n) <= max(L.rev, revOf(LIST0, LISTN))) { inetFree(IJ_SHOP); return; }
  LittleFS.mkdir("/arduboy"); File f = LittleFS.open(LIST_FILE, "w"); if (f) { f.write((const uint8_t*)b, n); f.close(); fsInvalidate(); } if (scr == S_SHELF && !sec && !found) parse(b, n); inetFree(IJ_SHOP);
}

// ── Завантаження ─────────────────────────────────────────────────────────────
static const char* whyNot(const Game& x) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); return dlWhy(p); }
static DlState loading(const Game& x) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); return dlState(p); }
static bool isIdle(DlState d) { return d == DL_NONE || d == DL_FAIL; }
static String urlOf(const Game& x) {
  if (strstr(x.path, "://")) return x.path;                       // повна адреса: гра лежить не у збірці
  String u = L.base; for (const char* p = x.path; *p;) { const char* e = strchr(p, '/'); String part = e ? String(p).substring(0, e - p) : String(p); u += urlEncode(part.c_str()); if (!e) break; u += '/'; p = e + 1; } return u;
}
static bool startLoad(const Game& x) {
  if (netState() != NET_CONNECTED) { uiToast("Connect to Wi-Fi first", ICON_WIFI); audioEvent(SND_ERROR); return false; }
  if (diskFreeFor("/arduboy") < x.kb * 1024u + 16384) { uiToast("Disk is full", ICON_FOLDER); audioEvent(SND_ERROR); return false; }
  char path[FS_PATH]; gamePathOf(x, path, sizeof path); if (!dlAdd(x.name, urlOf(x).c_str(), path, x.kb * 1024u)) { uiToast("Queue is full, wait a bit", ICON_DOWN); audioEvent(SND_ERROR); return false; }
  audioEvent(SND_SELECT); return true;
}
static void ahead(const Game& x) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); dlPeek(urlOf(x).c_str(), p); }      // поки читають опис, гра вже їде
bool shopGet(const char* name, char* err, size_t n) {              // те саме з телефона
  const bool was = L.n; if (!was) loadList(); bool there = false, good = false; err[0] = 0;
  for (int i = 0; i < L.n && !there; i++) if (!strcmp(L.g[i].name, name)) { there = true; if (netState() != NET_CONNECTED) strlcpy(err, "приставка без інтернету: підключи її до Wi-Fi", n); else good = startLoad(L.g[i]); }
  if (!good && !err[0]) strlcpy(err, there ? "черга повна або диск заповнений" : "немає такої гри", n); if (!was) drop(); return good;
}

// ═══════════ Полиця ══════════════════════════════════════════════════════════
enum { F_SEARCH, F_LUCKY, F_SHOW, F_VIEW, F_ALL };                // картки розділу «Find»
static int findSec() { return L.nCat + 1; }
static int foundSec() { return L.nCat + 2; }
static int secs() { return L.nCat + 2 + found; }
static int countOf(int s) { return !s ? nMine : s <= L.nCat ? L.catN[s - 1] : s == findSec() ? F_ALL : L.nPick; }
static int gameAt(int s, int i) { return i < 0 || i >= countOf(s) ? -1 : !s ? mine[i].g : s <= L.nCat ? L.cat0[s - 1] + i : s == foundSec() ? L.pick[i] : -1; }      // номер у каталозі; −1 — там такої немає
static int mineOf(int g) { for (int i = 0; g >= 0 && i < nMine; i++) if (mine[i].g == g) return i; return -1; }
static bool slides() { return !vs.abView; }
static const char* secName(int s) { return !s ? "My games" : s <= L.nCat ? L.cats[s - 1] : s == findSec() ? "Find" : "Found"; }
static const uint8_t* secIcon(int s) {
  if (!s) return ICON_MYGAMES; if (s > L.nCat) return ICON_SEARCH;
  static const struct { const char* n; const uint8_t* ic; } IC[] = {{"Arcade", ICON_INVADER}, {"Puzzle", ICON_BLOCKS}, {"Application", ICON_APPS}, {"Action", ICON_FLASH}, {"Shooter", ICON_TANK}, {"RPG", ICON_KEY}, {"Platformer", ICON_HOPPER}, {"Misc", ICON_STAR}, {"Demo", ICON_VIDEO}, {"Racing", ICON_STOPWATCH}, {"Sports", ICON_PONG}};
  for (auto& k : IC) if (!strcmp(k.n, L.cats[s - 1])) return k.ic; return ICON_ARDUBOY;
}
static const char* nameAt(int s, int i) {                         // своя гра, якої в каталозі немає, зветься як її файл
  static char b[FS_NAME]; const int g = gameAt(s, i); if (g >= 0) return L.g[g].name; if (s || i >= nMine) return ""; strcpy(b, mine[i].file); b[strlen(b) - 4] = 0; return b;
}
static bool asleep(int m) {
#if HAS_PROMICRO
  if (m >= 0) { char p[FS_PATH]; minePath(mine[m], p); return pmHolds(p); }
#endif
  return false;
}
static void listAt() { ll = UiList(); ll.count = countOf(sec); ll.idx = at[sec]; ll.cur = ll.idx; ll.scroll = constrain(ll.idx - 2, 0, max(0, ll.count - 4)); }
static void goSec(int s, int dir) { sec = (s + secs()) % secs(); at[sec] = constrain(at[sec], 0, max(0, countOf(sec) - 1)); secT = moveT = uiStamp(); listAt(); u8g2.startTransition(slides() ? dir * 2 : dir); }
static void goGame(int d) { const int n = countOf(sec); if (n < 2) return; at[sec] = (at[sec] + d + n) % n; moveT = uiStamp(); u8g2.startTransition(d, keyPressed(d > 0 ? BTN_RIGHT : BTN_LEFT) ? 250 : 130); }      // тримають кнопку — гортаємо швидше
static void playMine(int m) { minePath(mine[m], play); audioEvent(SND_SELECT); }

// ── Обкладинки ───────────────────────────────────────────────────────────────
void libLift(int n) {                                         // зсунути намальоване вгору
  uint8_t* b = u8g2.getBufferPtr(); if (n > 0) for (int x = 0; x < 128; x++) { uint64_t c = 0; for (int p = 0; p < 8; p++) c |= (uint64_t)b[p * 128 + x] << p * 8; c = n > 63 ? 0 : c >> n; for (int p = 0; p < 8; p++) b[p * 128 + x] = c >> p * 8; }
}
void libDim() { uint8_t* o = u8g2.getBufferPtr(); for (int i = 0; i < 1024; i++) o[i] &= i & 1 ? 0x55 : 0xAA; }
void libCover(const char* name, const uint8_t* icon) {                          // своя гра без картинки: картридж із назвою, а тло — з її літер, тож у кожної своє
  const uint32_t h = fileId(name), t = millis();
  switch (h >> 9 & 3) {
    case 0: for (int i = 0; i < 46; i++) { const uint32_t r = (i + 1) * 2654435761u ^ h; u8g2.drawPixel(((r >> 20) + 8192 - t * (1 + i % 3) / 45) & 127, r >> 8 & 63); } break;
    case 1: for (int r = t / 60 % 11 + 38; r < 90; r += 11) u8g2.drawCircle(64, 28, r); break;
    case 2: for (int x = (int)(t / 60 % 9) - 72; x < 128; x += 9) u8g2.drawLine(x, 63, x + 64, 0); break;
    default: for (int k = 0; k < 7; k++) { const float f = (k + t % 700 / 700.0f) / 7; u8g2.drawHLine(0, 30 + (int)(34 * f * f), 128); } for (int k = -9; k < 10; k++) u8g2.drawLine(64 + k * 6, 30, 64 + k * 22, 63);
  }
  u8g2.setDrawColor(0); u8g2.drawRBox(21, 3, 86, 49, 6); u8g2.setDrawColor(1); u8g2.drawRFrame(23, 5, 82, 45, 4); for (int k = 0; k < 10; k++) u8g2.drawBox(34 + k * 6, 43, 4, 4);
  if (icon) { for (int y = 0; y < 16; y++) { const uint16_t w = icon[y * 2] | icon[y * 2 + 1] << 8; for (int x = 0; x < 16; x++) if (w >> x & 1) u8g2.drawBox(49 + x * 2, 9 + y * 2, 2, 2); } return; }
  u8g2.drawRFrame(28, 9, 72, 31, 2); u8g2.setFont(UI_FONT); const char *p = name, *l; int n, k = 0; const int rows = min(2, uiWrapCount(name, 66)); for (; k < rows && (p = uiWrapNext(p, 66, l, n)); k++) { char b[40]; strlcpy(b, l, min<int>(sizeof b, n + 1)); uiCenterFit(64, (rows > 1 ? 21 : 27) + k * 12, b, 68); }
}
static void picture(const char* name) { if (!picZoom(name, 0, 0, 1)) libCover(name); }
static uint8_t* bg = nullptr;
static void backdrop() {                                          // тло карток пошуку: обкладинки з каталогу перетікають одна в одну, пригашені сіткою
  static uint32_t t = 0; static const uint8_t B[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; if (!bg) bg = (uint8_t*)bigCalloc(2048); if (!bg || !L.n) return;
  if (!t || millis() - t > 1700) { memcpy(bg + 1024, bg, 1024); for (int k = 0; k < 6 && !picGet(picFind(L.g[random(L.n)].name), random(2), bg); k++) {} t = uiStamp(); }
  const int lv = min<int>(16, (millis() - t) / 24); uint8_t* o = u8g2.getBufferPtr(); for (int x = 0; x < 128; x++) { uint8_t m = 0; for (int y = 0; y < 4; y++) if (B[y * 4 + (x & 3)] < lv) m |= 0x11 << y; for (int p = 0; p < 1024; p += 128) o[p + x] = ((bg[p + x] & m) | (bg[1024 + p + x] & ~m)) & (x & 1 ? 0x55 : 0xAA); }
}
// Табличка посеред екрана, що розкривається з лінії; true — розкрита, можна писати
static bool plate(int cy, int w, int h, float k) {
  const int hh = max(1, (int)(h * k)), y = cy - hh / 2, x = 64 - w / 2; u8g2.setDrawColor(0); u8g2.drawBox(x - 1, max(0, y - 1), w + 2, hh + 2); u8g2.setDrawColor(1); if (hh > 8) u8g2.drawRFrame(x, y, w, hh, 4); else u8g2.drawBox(x + 2, y, w - 4, 1); return k > 0.98f;
}
void libSign(int cy, const uint8_t* ic, const char* a, const char* b, float k) {
  u8g2.setFont(UI_FONT); const int wa = uiUTF8Width(a); u8g2.setFont(u8g2_font_4x6_tf); const int wb = u8g2.getStrWidth(b), t = min(94, max(wa, wb)), w = t + 32; if (!plate(cy, w, 26, k)) return;
  const int x = 64 - w / 2; uiIconLive(x + 5, cy - 8, ic, true); u8g2.drawStr(x + 26, cy + 9, b); u8g2.setFont(UI_FONT); uiTextFit(x + 26, cy - 1, a, 96);
}

// Позначка стану 7×7: галочка — гра вже тут, стрілка — їде, крапки — чекає в черзі
static void mark(int x, int y, const Game& g) {
  const DlState d = loading(g); const uint32_t t = millis();
  if (d == DL_LOAD || d == DL_SAVE) { const int k = t / 90 % 4; u8g2.drawVLine(x + 3, y + max(0, k - 1), 4); u8g2.drawHLine(x + 1, y + k + 2 - max(0, k - 2), 5); u8g2.drawHLine(x + 2, y + k + 3 - max(0, k - 2), 3); u8g2.drawHLine(x, y + 7, 7); }
  else if (d == DL_WAIT) for (int i = 0; i < 3; i++) u8g2.drawBox(x + i * 3, y + 4 - (t / 200 % 4 == (uint32_t)i), 2, 2);
  else if (d == DL_FAIL) { u8g2.drawVLine(x + 3, y + 1, 4); u8g2.drawPixel(x + 3, y + 6); }
  else if (g.have) for (int k = 0; k < 2; k++) { u8g2.drawLine(x, y + 3 + k, x + 2, y + 5 + k); u8g2.drawLine(x + 2, y + 5 + k, x + 6, y + 1 + k); }
}

// ── Сторінка гри ─────────────────────────────────────────────────────────────
// Знизу на картинку насувається аркуш з описом, далі текст їде сам; ↑/↓ — вручну
static float sc = 0, want = 0; static uint32_t pageT = 0, rollT = 0, busyT = 0; static bool closing = false, lucky = false; static const int SHEET = 47;
static void openPage(int g, Scr f, uint32_t wait) { pg = g; from = f; scr = S_PAGE; sc = want = 0; closing = false; pageT = uiStamp(); rollT = pageT + wait; busyT = 0; picTitle(L.g[g].name); keyConsume(BTN_A); }

static uint32_t spinT = 0, spinNext = 0; static const uint32_t SPIN = 1100;      // «Surprise me»: картинки миготять, як барабан, і спиняються на одній
static void spin() { from = S_SHELF; scr = S_PAGE; lucky = true; spinT = uiStamp(); spinNext = 0; audioEvent(SND_SELECT); }
static bool spinRun() {
  const uint32_t e = millis() - spinT; if (e >= SPIN) { spinT = 0; audioEvent(SND_SUCCESS); openPage(pg, S_SHELF, 700); return false; }
  if (e >= spinNext) { spinNext = e + 45 + (e * e) / 9000; pg = random(L.n); audioEvent(SND_NAV); }
  u8g2.clearBuffer(); picture(L.g[pg].name); const int jolt = 3 - (int)min<uint32_t>(3, (spinNext - e) / 12); if (jolt > 0) { uint8_t* b = u8g2.getBufferPtr(); for (int x = 0; x < 128; x++) if (x & 1) for (int p = 0; p < 8; p++) b[p * 128 + x] = b[p * 128 + x] << jolt; } u8g2.sendBuffer(); return true;
}

bool shopShowing() { return L.n && scr == S_SHOW && currentMode == MODE_ARDUBOY; }
static uint32_t showT = 0; static int showK = 0, showStep = 1, showSeed = 0; static const uint32_t EACH = 5200;      // «Slideshow»: заставка й кадр кожної гри на весь екран
static int showAt(int k) { return ((showSeed + (int64_t)k * showStep) % L.n + L.n) % L.n; }
static void showStart() { showSeed = random(L.n); showStep = 101; auto gcd = [](int a, int b) { while (b) { const int t = a % b; a = b; b = t; } return a; }; while (gcd(showStep, L.n) != 1) showStep++; showK = 0; showT = millis(); scr = S_SHOW; u8g2.startTransition(1); }

static void pageRun() {
  if (spinT) { if (keyPressed(BTN_B)) { spinT = 0; scr = S_SHELF; audioEvent(SND_BACK); u8g2.startTransition(-1); return; } if (spinRun()) return; }
  const uint32_t now = millis(); const Game& x = L.g[pg]; const DlState d = loading(x); const bool idle = isIdle(d);
  const int step = closing ? 0 : keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT);
  if (keyPressed(BTN_B) && !closing) { audioEvent(SND_BACK); moveT = uiStamp(); showT = now; if ((from == S_SHELF && !slides()) || lucky) { lucky = false; scr = from; u8g2.startTransition(-1); return; } closing = true; }
  if (closing && sc < 1.5f) { closing = false; scr = from; return; }
  if (step) {
    if (lucky) { spin(); return; } audioEvent(SND_NAV); if (from == S_SHOW) { u8g2.startTransition(step); openPage(showAt(showK += step), S_SHOW, 700); return; }
    goGame(step); listAt(); const int g = gameAt(sec, at[sec]); if (g < 0) scr = S_SHELF; else openPage(g, S_SHELF, 700); return;
  }
  if (keyPressed(BTN_A) && !closing) {
    const int m = mineOf(pg); if (m >= 0 && idle) { playMine(m); return; }
    if (idle) { if (startLoad(x)) busyT = now; } else if (now - busyT > 900) { char p[FS_PATH]; gamePathOf(x, p, sizeof p); dlCancel(p); audioEvent(SND_BACK); uiToast("Cancelled"); }
  }
  if (!x.have && idle && d != DL_FAIL && now - pageT > 450) ahead(x);
  u8g2.setFont(u8g2_font_4x6_tf); const char* about = *x.about ? x.about : "No description. Just try it!"; static char oops[110]; if (d == DL_FAIL) { snprintf(oops, sizeof oops, "Not downloaded. %s. Press A to try again.", whyNot(x)); about = oops; }
  const float all = max(SHEET, 34 + uiWrapCount(about, 122) * 7);
  if (closing) want = 0;
  else {
    if (keyRepeat(BTN_DOWN)) { want = min(all, max((float)SHEET, want + 14)); rollT = now + 6000; }
    if (keyRepeat(BTN_UP)) { want = want <= SHEET ? 0 : max((float)SHEET, want - 14); rollT = now + (want > 0 ? 6000 : 15000); }
    if ((int32_t)(now - rollT) > 0) { if (want < SHEET) { want = SHEET; rollT = now + 2200; } else if (want < all) { want = min(all, want + uiDt() * 6.5f); sc = max(sc, want); if (want >= all) rollT = now + 2200; } else if (all > SHEET) { want = SHEET; rollT = now + 2600; } }      // рядок за секунду; у кінці — пауза і назад
  }
  animTo(sc, want, 0.3f); if (fabsf(sc - want) < 0.3f) sc = want; const int top = 64 - (int)roundf(sc);
  u8g2.clearBuffer(); u8g2.setFontMode(1); picture(x.name); libLift((int)min(sc / 4, 11.0f));
  if (top < 64) {
    u8g2.setDrawColor(0); u8g2.drawBox(0, max(0, top - 1), 128, 64 - max(0, top - 1)); u8g2.setDrawColor(1); if (top >= 0) { u8g2.drawHLine(3, top, 122); u8g2.drawPixel(2, top + 1); u8g2.drawPixel(125, top + 1); u8g2.drawPixel(1, top + 2); u8g2.drawPixel(126, top + 2); }
    u8g2.setClipWindow(0, max(0, top + 1), 128, 53); char b[72]; if (top > -11 && top + 3 < 53) { u8g2.setFont(UI_FONT); uiTextFit(4, top + 12, x.name, 120); }
    u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "%.40s, %u KB%s%.16s", *x.by ? x.by : "unknown author", x.kb, *x.lic ? ", " : "", x.lic); if (top > -20 && top + 14 < 53) uiTextFit(4, top + 20, b, 121); uiDrawWrapped(4, top + 29, 122, 7, about, 0, 53); u8g2.setMaxClipWindow();
  }
  // Нижня смужка: заливається разом із завантаженням
  const int sy = 53 + (closing ? (int)(11 * (1 - min(1.0f, sc / SHEET))) : 0); char b[40]; const bool load = d == DL_LOAD || d == DL_SAVE; const char* a = load ? "Loading" : d == DL_WAIT ? "In the queue" : d == DL_FAIL ? "A: try again" : x.have ? "A: play" : "A: download"; if (load) snprintf(b, sizeof b, "%s %d%%", a, (int)(dlProgress() * 100)); else strcpy(b, a);
  if (sy < 63) {
    u8g2.setDrawColor(0); u8g2.drawBox(0, sy, 128, 64 - sy); u8g2.setDrawColor(1); const char* n = !idle ? "A: cancel" : lucky ? "< > another" : "< > next"; if (!idle) u8g2.drawRFrame(0, sy, 128, 11, 2); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(4, sy + 8, b); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(124 - u8g2.getStrWidth(n), sy + 8, n);
    if (idle) uiXorBox(0, sy, 128, 11, 2); else if (load) { const int w = (int)(dlProgress() * 124); if (w > 0) { u8g2.setDrawColor(2); u8g2.drawBox(2, sy + 2, w, 7); u8g2.setDrawColor(1); } }
  }
  u8g2.sendBuffer();
}

static void showRun() {
  const int step = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (keyPressed(BTN_B)) { audioEvent(SND_BACK); scr = S_SHELF; moveT = uiStamp(); u8g2.startTransition(-1); return; }
  if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); lucky = false; openPage(showAt(showK), S_SHOW, 60); return; }
  if (step || millis() - showT > EACH) { showK += step ? step : 1; showT = millis(); if (step) audioEvent(SND_NAV); u8g2.startTransition(step ? step : 1); }
  const Game& x = L.g[showAt(showK)]; const uint32_t e = millis() - showT; u8g2.clearBuffer(); picture(x.name);
  const float k = e < 2300 ? 1 : 1 - easeInOutQuad(min(1.0f, (e - 2300) / 260.0f)); const int y = 64 - (int)roundf(11 * k); if (y < 64) { u8g2.setDrawColor(0); u8g2.drawBox(0, y - 1, 128, 65 - y); u8g2.setDrawColor(1); u8g2.setFont(UI_FONT); uiTextFit(3, y + 9, x.name, 92); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(126 - u8g2.getStrWidth("A: more"), y + 8, "A: more"); }
  u8g2.sendBuffer();
}

// ── Пошук ────────────────────────────────────────────────────────────────────
static bool has(const char* a, const char* q) { const size_t n = strlen(q); for (; *a; a++) if (!strncasecmp(a, q, n)) return true; return false; }
static void search() {                                            // спершу збіги в назві, потім в авторах і описах
  L.nPick = 0; for (int pass = 0; pass < 2; pass++) for (int i = 0; i < L.n; i++) { const Game& x = L.g[i]; const bool name = has(x.name, query); if (pass ? !name && (has(x.by, query) || has(x.about, query)) : name) L.pick[L.nPick++] = i; }
  found = L.nPick; if (!found) { sec = findSec(); uiToast("Nothing found", ICON_SEARCH); audioEvent(SND_ERROR); listAt(); return; } at[foundSec()] = 0; keyConsumeAll(); goSec(foundSec(), 1);
}
static void askSearch() { query[0] = 0; kbOpen("Name, author, word", query, sizeof query); typing = T_SEARCH; }

// ── Меню гри (утримати A) ────────────────────────────────────────────────────
enum Act : uint8_t { A_PLAY, A_GET, A_ABOUT, A_NAME, A_SAVE, A_KILL, A_VIEW, A_FIND, A_LUCKY, A_SHOW };
static UiMenuItem items[10]; static Act acts[10]; static int nIt = 0;
static void add(const char* n, Act a, const char* v = nullptr) { items[nIt] = {n, v}; acts[nIt++] = a; }
static void menuBuild() {
  nIt = 0; const int i = at[sec], g = gameAt(sec, i), m = sec ? mineOf(g) : i < nMine ? i : -1; const DlState d = g >= 0 ? loading(L.g[g]) : DL_NONE;
  if (m >= 0) { add(asleep(m) ? "Go on" : "Play", A_PLAY); add("Delete", A_KILL); } else if (g >= 0) add(isIdle(d) ? "Download" : "Cancel", A_GET);
  if (g >= 0) add("About", A_ABOUT); if (m >= 0) { add("Rename", A_NAME); if (mine[m].save) add("Erase save", A_SAVE); }
  add("View", A_VIEW, slides() ? "slides" : "list"); if (L.n) { add("Search", A_FIND); add("Surprise me", A_LUCKY); add("Slideshow", A_SHOW); }
}
static void erase(int m, bool game) {                             // game — усю гру; інакше лише її прогрес
  char p[FS_PATH], e[FS_PATH], n[FS_NAME]; minePath(mine[m], p); savePath(mine[m], e); strcpy(n, mine[m].file); n[strlen(n) - 4] = 0;
  if (!uiConfirm(game ? "Delete the game?" : "Erase the save?", n, !game ? "it will start anew" : mine[m].save ? "and its save" : nullptr)) return;
#if HAS_PROMICRO
  if (pmHolds(p)) pmStop();                                       // гра спить у чипі: спершу хай він її відпустить, бо потім запише прогрес знову
#endif
  bool ok = true; if (game) ok = LittleFS.remove(p); if (LittleFS.exists(e)) LittleFS.remove(e); fsInvalidate(); refresh(); listAt(); u8g2.startTransition(0); uiToast(!ok ? "Could not delete" : game ? "Deleted" : "Save erased", ICON_TRASH); audioEvent(ok ? SND_SUCCESS : SND_ERROR);
}
static void rename() {                                            // .hex і збереження .eep разом
  char a[FS_PATH], b[FS_PATH]; minePath(mine[at[0]], a); for (char* c = newName; *c; c++) if (strchr("/\\:*?\"<>|", *c)) *c = '-'; snprintf(b, sizeof b, "/arduboy/%.58s.hex", newName); if (!strcmp(a, b)) return;
  if (strcasecmp(a, b) && LittleFS.exists(b)) { uiToast("This name is taken"); audioEvent(SND_ERROR); return; }
#if HAS_PROMICRO
  if (pmHolds(a)) pmStop();                                       // спершу зберегти прогрес під старою назвою
#endif
  if (LittleFS.rename(a, b)) { uiToast("Renamed"); const char* f = b + 9; char ea[FS_PATH], eb[FS_PATH]; strcpy(ea, a); strcpy(eb, b); strcpy(ea + strlen(ea) - 4, ".eep"); strcpy(eb + strlen(eb) - 4, ".eep"); if (LittleFS.exists(ea)) LittleFS.rename(ea, eb); fsInvalidate(); scan(); for (int i = 0; i < nMine; i++) if (!strcasecmp(mine[i].file, f)) at[0] = i; listAt(); } else uiToast("Rename failed");
}
static void setView() { vs.abView = slides(); settingsSave(); listAt(); moveT = secT = uiStamp(); u8g2.startTransition(0); }
static void act(Act a) {
  const int i = at[sec], g = gameAt(sec, i), m = sec ? mineOf(g) : i < nMine ? i : -1; uiMenuClose(); keyConsumeAll(); moveT = uiStamp();
  switch (a) {
    case A_PLAY: if (m >= 0) playMine(m); break;
    case A_GET: if (isIdle(loading(L.g[g]))) startLoad(L.g[g]); else { char p[FS_PATH]; gamePathOf(L.g[g], p, sizeof p); dlCancel(p); uiToast("Cancelled"); } break;
    case A_ABOUT: lucky = false; if (!slides()) u8g2.startTransition(1); openPage(g, S_SHELF, slides() ? 60 : 900); break;
    case A_NAME: at[0] = m; sec = 0; strcpy(newName, mine[m].file); newName[strlen(newName) - 4] = 0; kbOpen("Game name", newName, 48); typing = T_NAME; break;
    case A_SAVE: uiMenuCancel(); erase(m, false); break;
    case A_KILL: uiMenuCancel(); erase(m, true); break;
    case A_VIEW: uiMenuCancel(); setView(); break;
    case A_FIND: askSearch(); break;
    case A_LUCKY: spin(); break;
    case A_SHOW: showStart(); break;
  }
}

// ── Полиця: слайди і список ──────────────────────────────────────────────────
static void open() {                                              // A на картці
  const int i = at[sec], g = gameAt(sec, i); moveT = uiStamp();
  if (sec == findSec()) { audioEvent(SND_SELECT); if (i == F_VIEW) setView(); else if (!L.n) uiToast("Not enough memory"); else if (i == F_SEARCH) askSearch(); else if (i == F_LUCKY) spin(); else showStart(); return; }
  if (!countOf(sec)) { audioEvent(SND_SELECT); goSec(1, 1); return; } const int m = sec ? mineOf(g) : i; if (m >= 0 && (g < 0 || isIdle(loading(L.g[g])))) { playMine(m); return; }
  audioEvent(SND_SELECT); lucky = false; if (!slides()) u8g2.startTransition(1); openPage(g, S_SHELF, slides() ? 60 : 900);
}
static const char* findName(int i) { static const char* const N[] = {"Search", "Surprise me", "Slideshow"}; return i < F_VIEW ? N[i] : slides() ? "Show as a list" : "Show as slides"; }
static void rowItem(int i, int y, bool sel, void*) {
  u8g2.setFont(UI_FONT); if (sec == findSec()) { uiTextRow(4, y + 9, findName(i), 112, sel); return; }
  const int g = gameAt(sec, i), m = sec ? -1 : i; char b[8] = ""; if (g >= 0 && (sec || !isIdle(loading(L.g[g])))) { if (L.g[g].have || loading(L.g[g]) != DL_NONE) mark(111, y + 2, L.g[g]); else snprintf(b, sizeof b, "%uK", L.g[g].kb); } if (m >= 0 && asleep(m)) strcpy(b, "zz");
  uiTextRow(4, y + 9, nameAt(sec, i), 102, sel); if (b[0]) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(b), y + 8, b); }
}
static void shelfRun() {
  const bool menu = uiMenuActive(); const int n = countOf(sec); const uint32_t now = millis();
  if (!menu) {
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); if (found && sec == foundSec()) { goSec(findSec(), -1); found = false; } else leave = true; return; }
    bool fired = false; const float h = uiHold(BTN_A, 600, fired); if (h > 0.25f) uiHoldShow(h, "Hold A: menu");
    if (fired) { menuBuild(); uiMenuOpen(0, "Game"); return; } if (keyTapped(BTN_A, 560)) { open(); if (scr != S_SHELF || typing || play[0]) return; }
    if (slides()) {
      const int v = keyRepeat(BTN_DOWN) - keyRepeat(BTN_UP), s = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT);
      if (v) { audioEvent(SND_NAV); goSec(sec + v, v); return; } if (s) { audioEvent(SND_NAV); goGame(s); }
    } else {
      const int s = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (s) { audioEvent(SND_NAV); goSec(sec + s, s); return; } ll.count = n; if (uiListInput(ll)) at[sec] = ll.idx;
    }
  }
  const int i = at[sec], g = gameAt(sec, i); u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); char b[40];
  if (!slides()) {
    snprintf(b, sizeof b, "< %s >", secName(sec)); uiHeader(b); ll.count = n; ll.top = 14; ll.rowH = 12; ll.visible = 4; ll.idx = i; if (n) uiListDraw(ll, rowItem); else { u8g2.setFont(UI_FONT); uiCenterStr(33, "No games yet"); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(45, "> 330 free ones are waiting"); }
  } else if (sec == findSec() || !n) {
    static const uint8_t* const IC[] = {ICON_SEARCH, ICON_DICE, ICON_SLIDES, ICON_TEXT}; static const char* const T[] = {"name, author, any word", "", "sit back and watch", "names, no pictures"};
    backdrop(); if (!n) { snprintf(b, sizeof b, "down: %d free ones", L.n); libSign(32, ICON_DOWN, "No games yet", b); } else { snprintf(b, sizeof b, "one of %d games", L.n); libSign(32, IC[i], findName(i), i == F_LUCKY ? b : T[i]); }
    if (n) for (int k = 0; k < n; k++) if (k == i) u8g2.drawBox(64 - n * 4 + k * 8, 58, 5, 3); else u8g2.drawFrame(64 - n * 4 + k * 8, 58, 5, 3);
  } else {
    const char* name = nameAt(sec, i); picture(name); const DlState d = g >= 0 ? loading(L.g[g]) : DL_NONE; const bool zz = asleep(sec ? mineOf(g) : i), busy = !isIdle(d);
    animTo(bar, now - moveT < 2800 || busy || d == DL_FAIL ? 1.0f : 0.0f, 0.3f); const int y = 64 - (int)roundf(11 * bar);
    if (y < 64) {
      u8g2.setDrawColor(0); u8g2.drawBox(0, y - 1, 128, 65 - y); u8g2.setDrawColor(1); if (d == DL_LOAD || d == DL_SAVE) { u8g2.drawHLine(0, y - 1, (int)(dlProgress() * 128)); snprintf(b, sizeof b, "%d%%", (int)(dlProgress() * 100)); } else if (d == DL_WAIT) strcpy(b, "queue"); else if (d == DL_FAIL) strcpy(b, "failed"); else if (zz) strcpy(b, "zz"); else snprintf(b, sizeof b, "%d/%d", i + 1, n);
      u8g2.setFont(u8g2_font_4x6_tf); const int r = 126 - u8g2.getStrWidth(b); u8g2.drawStr(r, y + 8, b); int x = 3; if (g >= 0 && (busy || d == DL_FAIL || (sec && L.g[g].have))) { mark(2, y + 1, L.g[g]); x = 12; } u8g2.setFont(UI_FONT); uiTextRow(x, y + 9, name, r - x - 4, true);
    }
  }
  if (slides() && secT && n && sec != findSec()) {                                         // назва розділу: на мить, коли сюди перейшли
    const uint32_t e = now - secT; if (e > 1150) secT = 0; else { snprintf(b, sizeof b, n == 1 ? "%d game" : "%d games", n); libSign(27, secIcon(sec), secName(sec), b, e < 170 ? easeOutCubic(e / 170.0f) : e < 980 ? 1 : 1 - easeInOutQuad((e - 980) / 170.0f)); }
  }
  if (menu) { const int r = uiMenuRun(items, nIt); if (r >= 0) { act(acts[r]); if (scr != S_SHELF || typing || play[0]) return; } if (r == -2) moveT = uiStamp(); }
  u8g2.sendBuffer();
}

void libOpen(const char* path) {
  static bool once = false; scr = S_SHELF; typing = T_NONE; found = lucky = closing = false; spinT = 0; if (!L.n) loadList(); else scan();
  if (sec >= secs() || !once) { sec = nMine || !L.nCat ? 0 : 1; once = true; } for (int s = 0; s < secs(); s++) at[s] = constrain(at[s], 0, max(0, countOf(s) - 1)); if (!sec && !nMine && L.nCat) sec = 1;
  if (path && !strncmp(path, "/arduboy/", 9)) for (int i = 0; i < nMine; i++) if (!strcasecmp(mine[i].file, path + 9)) { sec = 0; at[0] = i; }
  secT = moveT = uiStamp(); listAt(); if (!fresh && netState() == NET_CONNECTED && !dlCount() && !dlListBusy()) dlList(LIST_URL);
  if (!(vs.tips & 4)) secT = 0; if (!(vs.tips & 2)) { vs.tips |= 2; settingsSave(); uiToast(slides() ? "Up, down: sections" : "< >: sections", ICON_MYGAMES, 2600); } else if (!(vs.tips & 4)) { vs.tips |= 4; settingsSave(); uiToast("Hold A: menu, delete", ICON_MYGAMES, 2600); }      // двічі за весь час
}
void libClose() { const char* b; size_t n; dlListTake(b, n); drop(); free(mine); mine = nullptr; nMine = 0; free(bg); bg = nullptr; }

LibDo libRun(char* path) {
  if (!mine) libOpen(); if (!moveT) moveT = uiStamp(); freshList(); if (seenFs != fsGen) { refresh(); if (sec == 0) { ll.count = nMine; ll.idx = at[0]; } }
  if (typing) { const KbResult r = kbRun(); if (r == KB_RUNNING) return LIB_STAY; const auto was = typing; typing = T_NONE; moveT = uiStamp(); if (r == KB_DONE) { if (was == T_SEARCH && query[0]) search(); if (was == T_NAME && newName[0] && at[0] < nMine) rename(); } return LIB_STAY; }
  play[0] = 0; leave = false; if (scr != S_SHELF && !L.n) scr = S_SHELF; if (scr == S_PAGE) pageRun(); else if (scr == S_SHOW) showRun(); else shelfRun();
  if (play[0]) { strcpy(path, play); moveT = 0; return LIB_PLAY; } return leave ? LIB_LEAVE : LIB_STAY;
}
#endif
