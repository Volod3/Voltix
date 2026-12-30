// GameOS — «Get games»: ігри Arduboy просто з інтернету
// ──────────────────────────────────────────────────────────────────────────────
// Список (docs/arduboy.txt у репозиторії GameOS) — назви, автори й описи; самі ігри приставка качає напряму
// зі збірки github.com/eried/ArduboyCollection, коли їх вибрали. Список лежить на диску, тож гортати можна й без мережі.
#include "../voltix.h"
#include "../system/board.h"
#include "../system/inet.h"
#include "../system/net.h"
#include "../system/disks.h"
#if HAS_ARDUBOY
static const char* const LIST_URL = "https://raw.githubusercontent.com/Volod3/Voltix/main/docs/arduboy.txt";
static const char* const LIST_FILE = "/arduboy/.games";
struct Game { const char *name, *by, *about, *lic, *path; uint16_t kb; uint8_t cat; bool have; };
static char* text = nullptr; static Game* g = nullptr; static int nG = 0; static const char* cats[16]; static uint16_t catN[16]; static int nCat = 0; static const char* base = "";
static uint16_t* pick = nullptr; static int nPick = 0;            // що показує список: номери в g
enum Scr : uint8_t { S_CATS, S_LIST, S_GAME, S_LOAD }; static Scr scr = S_CATS; static UiList cl, gl; static bool typing = false; static char query[24] = ""; static char title[24] = "";
static int cur = 0; static float roll = 0; static bool lucky = false, fetching = false, fresh = false; static uint32_t loadT = 0; static char gotPath[FS_PATH] = "";

static void saveStop();
static void drop() { free(text); free(g); free(pick); text = nullptr; g = nullptr; pick = nullptr; nG = nCat = nPick = 0; }
static char play[FS_PATH] = ""; const char* shopPlay() { static char p[FS_PATH]; strcpy(p, play); play[0] = 0; return p; }      // «A: play» — запускає екран Arduboy
static void gamePathOf(const Game& x, char* out, size_t n) {      // назва файлу — назва гри без знаків, яких диск не любить
  char b[48]; int k = 0; for (const char* c = x.name; *c && k < 46; c++) b[k++] = strchr("/\\:*?\"<>|", *c) ? '-' : *c; while (k && (b[k - 1] == ' ' || b[k - 1] == '.')) k--; b[k] = 0; snprintf(out, n, "/arduboy/%s.hex", b);
}
static void markHave() { for (int i = 0; i < nG; i++) g[i].have = false; fsList("/arduboy", [](const char* n, bool, void*) { for (int i = 0; i < nG; i++) if (!g[i].have) { char p[FS_PATH]; gamePathOf(g[i], p, sizeof p); if (!strcasecmp(p + 9, n)) { g[i].have = true; break; } } return true; }); }
static bool parse(const char* s, size_t n) {
  drop(); if (n < 100 || *s != '!') return false; text = (char*)bigAlloc(n + 1); if (!text) return false; memcpy(text, s, n); text[n] = 0;
  int lines = 0; for (size_t i = 0; i < n; i++) lines += text[i] == '\n'; g = (Game*)bigCalloc(sizeof(Game) * (lines + 1)); pick = (uint16_t*)bigAlloc(2 * (lines + 1)); if (!g || !pick) { drop(); return false; }
  for (char *l = text, *e; l && *l; l = e) {
    e = strchr(l, '\n'); if (e) *e++ = 0;
    if (*l == '!') { base = l + 1; continue; } if (*l == '*') { if (nCat < 16) { cats[nCat] = l + 1; catN[nCat++] = 0; } continue; }
    const char* f[6]; int k = 0; char* c = l; while (k < 6) { f[k++] = c; c = strchr(c, '|'); if (!c) break; *c++ = 0; } if (k < 6 || !nCat || nG >= lines) continue;
    g[nG++] = {f[0], f[1], f[2], f[3], f[4], (uint16_t)atoi(f[5]), (uint8_t)(nCat - 1), false}; catN[nCat - 1]++;
  }
  markHave(); return nG > 0 && *base;
}
static bool loadCached() { File f = LittleFS.open(LIST_FILE, "r"); if (!f) return false; const size_t n = f.size(); char* b = n < 200000 ? (char*)bigAlloc(n + 1) : nullptr; bool ok = b && f.read((uint8_t*)b, n) == n; f.close(); ok = ok && parse(b, n); free(b); return ok; }
// Той самий список вшито в прошивку: гортати можна одразу й без мережі, а з мережі приїжджає лише новіший
#if defined(GAMEOS_EMU)
static bool isBuiltin(const char*, size_t) { return false; }
static bool loadBuiltin() { FILE* f = fopen("../../docs/arduboy.txt", "rb"); if (!f) return false; std::string s; char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, f)) > 0) s.append(t, n); fclose(f); return parse(s.data(), s.size()); }
#else
extern const char LIST0[] asm("_binary_docs_arduboy_txt_start"), LIST1[] asm("_binary_docs_arduboy_txt_end");
static bool isBuiltin(const char* b, size_t n) { return n == size_t(LIST1 - LIST0 - 1) && !memcmp(b, LIST0, n); }      // такий самий, як у прошивці: писати на диск нема чого
static bool loadBuiltin() { return parse(LIST0, LIST1 - LIST0 - 1); }
#endif
void shopOpen() { saveStop(); scr = S_CATS; cl = UiList(); typing = false; fetching = false; if (!nG) { if (!loadCached()) loadBuiltin(); } else markHave(); if (!fresh && netState() == NET_CONNECTED && inetStatus(IJ_SHOP) != IS_BUSY) { inetAbort = false; fetching = inetFetch(LIST_URL, IJ_SHOP); } }
void shopClose() { if (scr == S_LOAD) inetAbort = true; saveStop(); drop(); }

static void showCat(int c) {                                      // -1 — те, що знайшов пошук
  nPick = 0; auto has = [](const char* a, const char* q) { const size_t n = strlen(q); for (; *a; a++) if (!strncasecmp(a, q, n)) return true; return false; };
  for (int i = 0; i < nG; i++) if (c >= 0 ? g[i].cat == c : has(g[i].name, query) || has(g[i].by, query) || has(g[i].about, query)) pick[nPick++] = i;
  strlcpy(title, c >= 0 ? cats[c] : query, sizeof title); gl = UiList(); scr = S_LIST; u8g2.startTransition(1);
}
static void showGame(int i) { cur = i; roll = 0; scr = S_GAME; u8g2.startTransition(1); }
static bool queued = false;       // queued — чекаємо, доки кине попереднє завантаження (список або скасовану гру)
static void startLoad() {
  const bool was = scr != S_LOAD; queued = false; scr = S_GAME;
  if (netState() != NET_CONNECTED) { uiToast("Connect to Wi-Fi first", ICON_WIFI); audioEvent(SND_ERROR); return; }
  if (diskFreeFor("/arduboy") < g[cur].kb * 1024u + 16384) { uiToast("Disk is full", ICON_FOLDER); audioEvent(SND_ERROR); return; }
  String u = base; for (const char* p = g[cur].path; *p;) { const char* e = strchr(p, '/'); String part = e ? String(p).substring(0, e - p) : String(p); u += urlEncode(part.c_str()); if (!e) break; u += '/'; p = e + 1; }
  if (was) audioEvent(SND_SELECT); fetching = false; scr = S_LOAD; loadT = millis(); inetGot = 0; queued = inetStatus(IJ_SHOP) == IS_BUSY; inetAbort = queued; if (!queued && !inetFetch(u.c_str(), IJ_SHOP)) { scr = S_GAME; uiToast("Still busy, try again", ICON_GLOBE); }
}
// Запис по 2 КБ за кадр: 80 КБ одним шматком спиняли екран на секунду. Поки не дописано — файл схований і зветься інакше
static const char* const PART = "/arduboy/.part"; static File part; static size_t partAt = 0; static bool saving = false;
static int saveStep() {                                           // 0 — ще пише, 1 — готово, -1 — не вийшло
  const char* b = inetBody(IJ_SHOP); const size_t n = inetBodyLen(IJ_SHOP);
  if (!saving) {
    if (n < 100 || *b != ':' || !strstr(b + n - min<size_t>(n, 24), ":00000001FF")) return -1;       // не гра або обірвалась
    LittleFS.mkdir("/arduboy"); if (part) part.close(); part = LittleFS.open(PART, "w"); partAt = 0; saving = part; return saving ? 0 : -1;
  }
  const size_t k = min<size_t>(2048, n - partAt); bool ok = part.write((const uint8_t*)b + partAt, k) == k; partAt += k; if (ok && partAt < n) return 0;
  part.close(); saving = false; gamePathOf(g[cur], gotPath, sizeof gotPath); if (ok) { LittleFS.remove(gotPath); ok = LittleFS.rename(PART, gotPath); } if (!ok) LittleFS.remove(PART); fsInvalidate(); if (ok) g[cur].have = true; return ok ? 1 : -1;
}
static void saveStop() { if (saving) { part.close(); LittleFS.remove(PART); saving = false; } }

static void catItem(int i, int y, bool sel, void*) {
  const uint8_t* ic = ICON_ARDUBOY; char b[8] = ""; const char* n;
  if (i == 0) { ic = ICON_GLOBE; n = "Search"; } else if (i == 1) { ic = ICON_DICE; n = "Surprise me"; }
  else {
    n = cats[i - 2]; snprintf(b, sizeof b, "%u", catN[i - 2]); static const struct { const char* n; const uint8_t* ic; } IC[] = {{"Arcade", ICON_INVADER}, {"Puzzle", ICON_BLOCKS}, {"Application", ICON_APPS}, {"Action", ICON_FLASH}, {"Shooter", ICON_TANK}, {"RPG", ICON_KEY}, {"Platformer", ICON_HOPPER}, {"Misc", ICON_STAR}, {"Demo", ICON_VIDEO}, {"Racing", ICON_STOPWATCH}, {"Sports", ICON_PONG}};
    for (auto& k : IC) if (!strcmp(k.n, n)) ic = k.ic;
  }
  uiIconLive(2, y, ic, sel); u8g2.setFont(UI_FONT); uiTextRow(24, y + 12, n, 78, sel); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(b), y + 11, b);
}
static void gameItem(int i, int y, bool sel, void*) {
  const Game& x = g[pick[i]]; u8g2.setFont(u8g2_font_5x7_tf); uiTextRow(4, y + 7, x.name, x.have ? 104 : 114, sel); u8g2.setFont(u8g2_font_4x6_tf); uiTextFit(4, y + 14, *x.by ? x.by : "unknown author", 90);
  if (x.have) { u8g2.drawLine(111, y + 5, 113, y + 7); u8g2.drawLine(113, y + 7, 118, y + 2); } char b[8]; snprintf(b, sizeof b, "%uK", x.kb); u8g2.drawStr(119 - u8g2.getStrWidth(b), y + 14, b);
}

bool shopRun() {                                                  // false — вийшли
  if (fetching && inetStatus(IJ_SHOP) != IS_BUSY) {                // приїхав свіжий список
    fetching = false; if (inetStatus(IJ_SHOP) == IS_OK && *inetBody(IJ_SHOP) == '!') {
      const size_t n = inetBodyLen(IJ_SHOP); fresh = true; File o = LittleFS.open(LIST_FILE, "r"); const bool same = isBuiltin(inetBody(IJ_SHOP), n) || (o && o.size() == n); if (o) o.close();
      if (!same) { LittleFS.mkdir("/arduboy"); File f = LittleFS.open(LIST_FILE, "w"); if (f) { f.write((const uint8_t*)inetBody(IJ_SHOP), n); f.close(); fsInvalidate(); } }
      if ((!same || !nG) && scr == S_CATS) parse(inetBody(IJ_SHOP), n);
    }
  }
  if (typing) { const KbResult r = kbRun(); if (r == KB_RUNNING) return true; typing = false; if (r == KB_DONE && query[0]) { showCat(-1); if (!nPick) { scr = S_CATS; uiToast("Nothing found", ICON_GLOBE); audioEvent(SND_ERROR); } } return true; }
  const bool ok = keyPressed(BTN_A) || (scr != S_GAME && keyPressed(BTN_RIGHT)), back = keyPressed(BTN_B) || (scr != S_GAME && keyPressed(BTN_LEFT));
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1);
  if (!nG) {
    if (back) { audioEvent(SND_BACK); return false; }
    uiHeader("Get games"); const bool on = netState() == NET_CONNECTED;
    if (on && !fetching && ok) fetching = inetFetch(LIST_URL, IJ_SHOP);
    if (fetching) { uiSpinner(64, 30, 9); u8g2.setFont(UI_FONT); uiCenterStr(54, "Getting the list..."); }
    else { u8g2.drawXBM(56, 14, 16, 16, on ? ICON_GLOBE : ICON_WIFI); u8g2.setFont(UI_FONT); uiCenterStr(42, !on ? "Needs Wi-Fi" : inetStatus(IJ_SHOP) == IS_ERROR ? inetError(IJ_SHOP) : "No answer"); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(53, on ? "A: try again" : "300+ free games are waiting"); }
    u8g2.sendBuffer(); return true;
  }
  if (scr == S_CATS) {
    cl.count = nCat + 2; cl.top = 12; cl.rowH = 17; cl.visible = 3; cl.wrap = true; uiListInput(cl);
    if (back) { audioEvent(SND_BACK); return false; }
    if (ok) { audioEvent(SND_SELECT); if (cl.idx == 0) { query[0] = 0; kbOpen("Name, author, word", query, sizeof query); typing = true; return true; } if (cl.idx == 1) { lucky = true; showGame(random(nG)); } else { lucky = false; showCat(cl.idx - 2); } return true; }
    char h[24]; snprintf(h, sizeof h, "Get games: %d", nG); uiHeader(h); uiListDraw(cl, catItem); u8g2.sendBuffer(); return true;
  }
  if (scr == S_LIST) {
    gl.count = nPick; gl.top = 12; gl.rowH = 17; gl.visible = 3; gl.wrap = true;
    if (back) { audioEvent(SND_BACK); scr = S_CATS; u8g2.startTransition(-1); return true; }
    uiListInput(gl); if (ok) { audioEvent(SND_SELECT); lucky = false; showGame(pick[gl.idx]); return true; }
    uiHeader(title); uiListDraw(gl, gameItem); u8g2.sendBuffer(); return true;
  }
  const Game& x = g[cur];
  if (scr == S_LOAD) {
    const InetStatus s = inetStatus(IJ_SHOP); uiHeader(x.name); const float k = min(1.0f, (float)inetGot / max(1, x.kb * 1024)), p = fmodf(millis() / 700.0f, 1);
    u8g2.drawXBM(56, 38, 16, 16, ICON_ARDUBOY); for (int i = 0; i < 3; i++) { const float q = fmodf(p + i / 3.0f, 1); u8g2.drawBox(63 - 1, 14 + (int)(q * q * 20), 4, 3); }      // шматочки гри падають у консоль
    uiBar(14, 56, 100, 5, k); u8g2.setFont(u8g2_font_4x6_tf); char b[16]; snprintf(b, sizeof b, "%u/%uK", (unsigned)(inetGot / 1024), x.kb); u8g2.drawStr(126 - u8g2.getStrWidth(b), 50, b); u8g2.sendBuffer();
    if (back) { saveStop(); queued = false; inetAbort = true; scr = S_GAME; audioEvent(SND_BACK); return true; }                         // решту файла не качаємо
    if (queued) { if (s != IS_BUSY) startLoad(); return true; }
    if (s == IS_BUSY || millis() - loadT < 500) return true;
    const int done = s == IS_OK ? saveStep() : -1; if (!done) return true; const bool good = done > 0; scr = S_GAME; audioEvent(good ? SND_SUCCESS : SND_ERROR); uiToast(good ? "Ready! A: play" : s == IS_OK ? "Broken file" : inetError(IJ_SHOP), good ? ICON_CHECK : ICON_GLOBE); return true;
  }
  // Сторінка гри
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); scr = lucky ? S_CATS : S_LIST; u8g2.startTransition(-1); return true; }
  const int step = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT);
  if (step) { audioEvent(SND_NAV); if (lucky) cur = random(nG); else { gl.idx = (gl.idx + step + nPick) % nPick; cur = pick[gl.idx]; } roll = 0; u8g2.startTransition(step); }
  if (keyPressed(BTN_A)) { if (x.have) { gamePathOf(x, play, sizeof play); audioEvent(SND_SELECT); return true; } startLoad(); return true; }
  const Game& y = g[cur]; uiHeader(y.name); u8g2.setFont(u8g2_font_4x6_tf); char b[40]; snprintf(b, sizeof b, "by %.30s", *y.by ? y.by : "unknown"); uiTextFit(2, 18, b, 98); snprintf(b, sizeof b, "%uK", y.kb); u8g2.drawStr(126 - u8g2.getStrWidth(b), 18, b);
  const int rows = uiWrapCount(y.about, 124), over = max(0, rows - 4); if (over) { roll += uiDt(); const float cyc = over * 1.6f + 3; float q = fmodf(roll, cyc * 2); q = q < 1.5f ? 0 : q < cyc - 1.5f ? (q - 1.5f) / 1.6f : q < cyc + 1.5f ? over : over - (q - cyc - 1.5f) / 1.6f; const int up = (int)(constrain(q, 0.0f, (float)over) * 7);
    u8g2.setClipWindow(0, 21, 128, 50); uiDrawWrapped(2, 27 - up, 124, 7, y.about, 0, 60); u8g2.setMaxClipWindow(); }
  else uiDrawWrapped(2, 27, 124, 7, *y.about ? y.about : "No description. Just try it!", 0, 50);
  uiXorBox(0, 53, 128, 11, 2); u8g2.setDrawColor(2); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(4, 61, y.have ? "A: play" : "A: download"); u8g2.setFont(u8g2_font_4x6_tf); const char* n = lucky ? "< > another" : "< > next"; u8g2.drawStr(124 - u8g2.getStrWidth(n), 61, n); u8g2.setDrawColor(1);
  u8g2.sendBuffer(); return true;
}
#endif
