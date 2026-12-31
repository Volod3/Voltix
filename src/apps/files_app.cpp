// Voltix — файли
// ↑/↓ — вибір, A — відкрити, утримати A — меню файлу (інфо, перейменувати, видалити),
// B — тека вище / вихід. Зверху шлях, знизу заповненість пам'яті.
#include "../voltix.h"
#include "../system/ai.h"
#include "../system/board.h"
#include "../system/clip.h"
#include "../system/disks.h"
#include "wiring.h"

bool viewerCanOpen(const char* p);
bool viewerIsImage(const char* p);
bool viewerIsMusic(const char* p);
bool viewerOpen(const char* p);
bool viewerRun();
bool irPlayFile(const char* path);
bool editorOpen(const char* p, bool create);
bool editorRun();

struct Entry { char name[FS_NAME]; uint32_t size; bool dir; };
static const uint32_t NO_SIZE = 0xFFFFFFFF;                // розмір ще не питали: дізнаємось потроху, коли тека вже на екрані
static Entry* ents = nullptr;
static int nEnts = 0;
static char cwd[FS_PATH - FS_NAME] = "/";
static UiList fl;
static bool inViewer = false, inEditor = false;
static int newKind = 0;                          // 1 — новий файл, 2 — нова тека (чекаємо ім'я з клавіатури)
static char renameBuf[FS_NAME]; static bool renaming = false;

static bool ext(const char* n, const char* e) { size_t a = strlen(n), b = strlen(e); return a > b && !strcasecmp(n + a - b, e); }

// Інші диски стоять у корені головного як теки int і sd — показуємо їх дисками зі справжніми назвами
#if HAS_PSRAM
static int diskRow(const Entry& e) { return cwd[1] || !e.dir ? 0 : !strcmp(e.name, "int") ? 1 : !strcmp(e.name, "sd") ? 2 : 0; }
#else
static int diskRow(const Entry&) { return 0; }
#endif
static const uint8_t* iconFor(const Entry& e) {
#if HAS_PSRAM
  if (int d = diskRow(e)) return d == 1 ? ICON_CHIP : ICON_SDCARD;
#endif
  if (e.dir) return ICON_FOLDER;
  const char* n = e.name;
  if (viewerIsImage(n)) return ICON_IMAGE;
  if (ext(n, ".vxv")) return ICON_VIDEO;
  if (viewerIsMusic(n)) return ICON_MUSIC;
#if HAS_PSRAM
  if (ext(n, ".vap")) return ICON_APPS;
  if (ext(n, ".vgm")) return ICON_GAMES;
#endif
  if (ext(n, ".ir")) return ICON_REMOTE;
  if (ext(n, ".thm")) return ICON_PALETTE;
  if (ext(n, ".hex") || ext(n, ".arduboy")) return ICON_EMU;
  return ICON_TEXT;
}

static void fmtSize(uint32_t s, char* b, size_t n) {
  if (s < 1024) snprintf(b, n, "%uB", s);
  else if (s < 1024 * 1024) snprintf(b, n, "%.1fK", s / 1024.0f);
  else snprintf(b, n, "%.1fM", s / 1048576.0f);
}

static void fullPath(const char* name, char* out, size_t n) {
  snprintf(out, n, "%s%s%s", cwd, strcmp(cwd, "/") ? "/" : "", name);
}

static void scan() {
  free(ents); ents = nullptr; nEnts = 0;
  if (strcmp(cwd, "/") && !LittleFS.exists(cwd)) strcpy(cwd, "/");
  static int cap; cap = HAS_PSRAM ? 400 : 64;
  ents = (Entry*)bigAlloc(sizeof(Entry) * cap); if (!ents) { cap = 0; uiToast("Not enough memory", ICON_FOLDER); }
  if (cap) fsList(cwd, [](const char* n, bool dir, void*) { Entry& e = ents[nEnts++]; strlcpy(e.name, n, sizeof e.name); e.dir = dir; e.size = dir ? 0 : NO_SIZE; return nEnts < cap; });
  // диски, теки, далі за алфавітом
  if (nEnts > 1) qsort(ents, nEnts, sizeof(Entry), [](const void* x, const void* y) { const Entry *a = (const Entry*)x, *b = (const Entry*)y; const int da = diskRow(*a), db = diskRow(*b); if (da != db) return da && db ? da - db : da ? -1 : 1; return a->dir != b->dir ? (b->dir ? 1 : -1) : strcasecmp(a->name, b->name); });
  fl.count = nEnts; if (fl.idx >= nEnts) fl.idx = max(0, nEnts - 1);
}

static void enterDir(const char* name) {
  if (strlen(cwd) + strlen(name) + 2 > sizeof cwd) { uiToast("Folder too deep", ICON_FOLDER); audioEvent(SND_ERROR); return; }
  char np[FS_PATH]; fullPath(name, np, sizeof np);
  strlcpy(cwd, np, sizeof cwd);
  fl.idx = 0; fl.cur = 0; fl.scroll = 0;
  scan(); u8g2.startTransition(1);
}

static void upDir() {
  char* s = strrchr(cwd, '/');
  char was[FS_NAME] = ""; if (s) strlcpy(was, s + 1, sizeof was);
  if (s == cwd) cwd[1] = 0; else if (s) *s = 0;
  scan();
  for (int i = 0; i < nEnts; i++) if (!strcmp(ents[i].name, was)) { fl.idx = i; fl.cur = i; }
  u8g2.startTransition(-1);
}

static void openEntry(const Entry& e) {
  char p[FS_PATH]; fullPath(e.name, p, sizeof p);
  if (e.dir) { enterDir(e.name); audioEvent(SND_SELECT); return; }
  if (ext(e.name, ".ir")) {
    uiToast("Sending IR...", ICON_REMOTE, 800);
    bool ok = irPlayFile(p);
    uiToast(ok ? "IR sent" : "IR file error", ICON_REMOTE);
    audioEvent(ok ? SND_SUCCESS : SND_ERROR);
    return;
  }
  if (ext(e.name, ".vgm")) {                              // гра рідним кодом живе лише в /games
    extern void luaAppOpen(const char* path); char to[FS_PATH]; snprintf(to, sizeof to, "/games/%s", e.name);
    if (strcmp(p, to)) { if (!uiConfirm("Install game", e.name, "Move it to /games?")) return; LittleFS.mkdir("/games"); if (LittleFS.exists(to) || !fileMove(p, to)) { uiToast("Already installed"); return; } fsInvalidate(); }
    audioEvent(SND_SELECT); luaAppOpen(to); return;
  }
  if (ext(e.name, ".vap")) {                              // власна програма: запускаємо, а якщо лежить деінде — спершу переносимо в /apps
    extern void luaAppOpen(const char* path); char to[FS_PATH]; snprintf(to, sizeof to, "/apps/%s", e.name); if (!strncmp(p, "/games/", 7) && !strchr(p + 7, '/')) { audioEvent(SND_SELECT); luaAppOpen(p); return; }
    if (strcmp(p, to)) { if (!uiConfirm("Install app", e.name, "Move it to /apps?")) return; LittleFS.mkdir("/apps"); if (LittleFS.exists(to) || !fileMove(p, to)) { uiToast("Already installed"); return; } fsInvalidate(); }
    audioEvent(SND_SELECT); luaAppOpen(to); return;
  }
  if (ext(e.name, ".thm")) {
    char n[FS_NAME]; strlcpy(n, e.name, sizeof n); n[strlen(n) - 4] = 0;
    if (audioLoadTheme(n)) { strlcpy(vs.theme, n, sizeof vs.theme); settingsSave(); uiToast("Sound theme applied", ICON_PALETTE); audioEvent(SND_SUCCESS); }
    return;
  }
  if (ext(e.name, ".hex")) {
    extern void arduboyOpen(const char* path); audioEvent(SND_SELECT); arduboyOpen(p);
    return;
  }
  if (viewerOpen(p)) { inViewer = true; audioEvent(SND_SELECT); u8g2.startTransition(1); }
}

static void item(int i, int y, bool sel, void*) {
  const Entry& e = ents[i];
  uiIconLive(3, y, iconFor(e), sel);
  u8g2.setFont(UI_FONT);
  const char* nm = e.name;
#if HAS_PSRAM
  if (int d = diskRow(e)) nm = d == 1 ? "Internal disk" : expDiskWhat();
#endif
  uiTextRow(24, y + 11, nm, e.dir ? 88 : 72, sel);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (e.dir) u8g2.drawStr(116, y + 10, ">");
  else if (e.size != NO_SIZE) { char b[12]; fmtSize(e.size, b, sizeof b); u8g2.drawStr(119 - u8g2.getStrWidth(b), y + 10, b); }
}

#if HAS_PSRAM
// ── Диски ────────────────────────────────────────────────────────────────────
// Усі диски з місцем на них. ← у корені файлів або «Disks» у меню
static bool inDisks = false; static UiList dl; static DiskInfo dk[3]; static int nDk = 0; static float dBar[3]; static uint32_t dT = 0; static bool dHelp = false, dAsked = false;
static ExpDisk dSt = EXP_BUSY;                              // що показуємо: тихий повторний пошук стану не міняє, інакше рядок мигав би
static void disksAsk() { dAsked = true; dT = uiStamp(); expDiskProbe(); }
static void disksOpen() { inDisks = true; dHelp = false; dl = UiList(); memset(dBar, 0, sizeof dBar); dSt = EXP_BUSY; nDk = 0; disksAsk(); u8g2.startTransition(-1); audioEvent(SND_SELECT); }
static void kb(uint32_t k, char* b, size_t n) { if (k < 1000) snprintf(b, n, "%uK", (unsigned)k); else if (k < 1024000) snprintf(b, n, k < 102400 ? "%.1fM" : "%.0fM", k / 1024.0f); else snprintf(b, n, "%.1fG", k / 1048576.0f); }
static void diskItem(int i, int y, bool sel, void*) {
  static const uint8_t* const IC[3] = {ICON_DISK, ICON_CHIP, ICON_SDCARD}; const bool has = i < nDk; int kind = i; if (has) kind = !strcmp(dk[i].path, "/") ? 0 : !strcmp(dk[i].path, "/int") ? 1 : 2; else kind = 2;
  uiIconLive(3, y, IC[kind], sel); u8g2.setFont(u8g2_font_5x7_tf);
  if (!has) {
    const ExpDisk s = dSt; u8g2.drawStr(24, y + 8, s == EXP_BLANK ? expDiskWhat() : "Memory card"); u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(24, y + 14, s == EXP_BUSY ? "looking..." : s == EXP_BLANK ? "A: format it" : s == EXP_PINS ? "pins are busy, A: wiring" : "none, A: how to connect"); if (s == EXP_BUSY) uiSpinner(116, y + 8, 4); return;
  }
  const bool cnt = dk[i].usedK == DISK_COUNTING; char a[12], b[12], t[28]; if (cnt) strcpy(a, "..."); else kb(dk[i].usedK, a, sizeof a); kb(dk[i].totalK, b, sizeof b); uiTextFit(24, y + 8, kind == 2 ? (strncmp(dk[i].name, "SD", 2) ? "Flash chip" : "SD card") : kind ? "Internal" : isdigit((uint8_t)*dk[i].name) ? "External" : dk[i].name, 60); u8g2.setFont(u8g2_font_4x6_tf); snprintf(t, sizeof t, "%s/%s", a, b); u8g2.drawStr(124 - u8g2.getStrWidth(t), y + 8, t);
  animTo(dBar[i], dk[i].totalK && !cnt ? (float)dk[i].usedK / dk[i].totalK : 0, 0.12f); uiBar(24, y + 10, 99, 5, dBar[i]);
}
static void disksRun() {
  static uint32_t listT = 0; const ExpDisk now = expDiskState(); bool fresh = !nDk || millis() - listT > 1000;
  if (now != EXP_BUSY) { if (now != dSt) { dSt = now; fresh = true; } dAsked = false; } else if (dAsked) dSt = EXP_BUSY;
  if (!dHelp && now != EXP_BUSY && millis() - dT > 4000) { dT = uiStamp(); expDiskProbe(); }      // чи не вставили або не витягли карту
  if (fresh && now != EXP_BUSY) { listT = millis(); nDk = disksList(dk, 3); } else if (!nDk) nDk = disksList(dk, 3);
  const bool sdRow = dSt != EXP_OK; dl.count = nDk + sdRow; dl.top = 13; dl.rowH = 17; dl.visible = 3;
  if (dHelp) { if (const int r = modWiring(MG_DISK, "A: check again")) { dHelp = false; if (r > 0) disksAsk(); keyConsumeAll(); u8g2.startTransition(-1); } return; }
  uiListInput(dl);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    if (dl.idx < nDk) { strlcpy(cwd, dk[dl.idx].path, sizeof cwd); fl.idx = 0; fl.cur = 0; fl.scroll = 0; scan(); inDisks = false; keyConsume(BTN_A); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
    if (dSt == EXP_BLANK) { if (uiConfirm("Format card?", expDiskWhat(), "Everything on it is erased")) { u8g2.clearBuffer(); uiCenterFit(64, 34, "Formatting...", 120); u8g2.sendBuffer(); const bool ok = expDiskFormat(); uiToast(ok ? "Card is ready" : "Can't format", ICON_FOLDER); audioEvent(ok ? SND_SUCCESS : SND_ERROR); dT = 0; } keyConsumeAll(); }
    else { dHelp = true; audioEvent(SND_SELECT); keyConsumeAll(); u8g2.startTransition(1); return; }
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { inDisks = false; audioEvent(SND_BACK); scan(); u8g2.startTransition(1); return; }
  u8g2.clearBuffer(); uiHeader("Disks", ICON_FOLDER); uiListDraw(dl, diskItem); u8g2.sendBuffer();
}
#endif

static bool runMenu() {                                   // true — відкрився інший екран
  enum { F_OPEN, F_EDIT, F_COPY, F_MOVE, F_RENAME, F_DELETE, F_SEND, F_FILE, F_DIR,
#if HAS_PSRAM
    F_ASK, F_DISKS,
#endif
    F_PASTE, F_N };
#if HAS_PSRAM
  if (diskRow(ents[fl.idx])) {                            // диск: ні стерти, ні перейменувати — лише відкрити
    UiMenuItem it[3] = {{"Open", ""}, {"Disks", ""}, {"Paste here", ""}}; const int r = uiMenuRun(it, clipFile()[0] ? 3 : 2); if (r < 0) return false; uiMenuClose();
    if (r == 0) { openEntry(ents[fl.idx]); return true; } if (r == 1) { disksOpen(); return true; } if (clipPasteFile(cwd)) scan(); return false;
  }
#endif
  char sz[12] = ""; const Entry& e = ents[fl.idx]; if (!e.dir && e.size != NO_SIZE) fmtSize(e.size, sz, sizeof sz);
  UiMenuItem it[F_N] = {{"Open", sz}, {"Edit", ""}, {"Copy", ""}, {"Move", ""}, {"Rename", ""}, {"Delete", ""}, {"Send", ""}, {"New file", ""}, {"New folder", ""},
#if HAS_PSRAM
    {"Ask AI", ""}, {"Disks", ""},
#endif
    {"Paste here", ""}};
  int r = uiMenuRun(it, clipFile()[0] ? F_N : F_PASTE);      // «Paste» — лише коли є що вставляти
  if (r < 0) return false;
  uiMenuClose();
  char p[FS_PATH]; fullPath(e.name, p, sizeof p);
  switch (r) {
    case F_OPEN: openEntry(e); return true;
    case F_EDIT:
      if (e.dir) { uiToast("Folders can't be edited", ICON_FOLDER); audioEvent(SND_ERROR); return false; }
      if (!editorOpen(p, false)) { audioEvent(SND_ERROR); return false; }
      inEditor = true; u8g2.startTransition(1); return true;
    case F_COPY: case F_MOVE: clipSetFile(p, r == F_MOVE); uiToast("Now open a folder", ICON_FOLDER); audioEvent(SND_SHUTTER); return false;
#if HAS_PSRAM
    case F_ASK: { aiAttClear(); const char* why = e.dir ? "One file at a time" : aiAttach(p); if (why) { uiToast(why); audioEvent(SND_ERROR); return false; } navGo(MODE_AI); return true; }      // чат сам відкриє клавіатуру: запитання про цей файл
    case F_DISKS: disksOpen(); return true;
#endif
    case F_SEND: if (e.dir) { uiToast("One file at a time", ICON_FOLDER); audioEvent(SND_ERROR); return false; } { extern void friendsSend(const char* path); friendsSend(p); } return true;
    case F_PASTE: if (clipPasteFile(cwd)) scan(); return false;
    case F_RENAME: strlcpy(renameBuf, e.name, sizeof renameBuf); kbOpen("New name", renameBuf, sizeof renameBuf); renaming = true; newKind = 0; return true;
    case F_DELETE:
      if (uiConfirm("Delete?", e.name, e.dir ? "with everything inside" : nullptr)) {
        bool ok = fileDelete(p); keyConsumeAll();
        uiToast(ok ? "Deleted" : "Can't delete", ICON_TRASH); audioEvent(ok ? SND_SUCCESS : SND_ERROR); scan();
      }
      return false;
    default: newKind = r == F_FILE ? 1 : 2; renameBuf[0] = 0; kbOpen(newKind == 1 ? "New file name" : "New folder name", renameBuf, sizeof renameBuf); renaming = true; return true;
  }
}

// Відкрити файл або теку за шляхом (термінал: open /images/cat.png). Далі B повертає у теку файлу
static char openReq[FS_PATH] = "";
void filesOpen(const char* path) { strlcpy(openReq, path, sizeof openReq); navGo(MODE_FILES); }
static void openRequested() {
  char p[FS_PATH]; strlcpy(p, openReq, sizeof p); openReq[0] = 0; File f = LittleFS.open(p); const bool dir = f && f.isDirectory(); if (f) f.close();
  inViewer = inEditor = renaming = false; newKind = 0; fl.idx = 0; fl.cur = 0;
  if (dir) { strlcpy(cwd, p, sizeof cwd); scan(); return; }
  char* s = strrchr(p, '/'); if (!s) return; if (s == p) strlcpy(cwd, "/", sizeof cwd); else { *s = 0; strlcpy(cwd, p, sizeof cwd); } scan();
  for (int i = 0; i < nEnts; i++) if (!ents[i].dir && !strcmp(ents[i].name, s + 1)) { fl.idx = i; fl.cur = i; openEntry(ents[i]); return; }
}

#if HAS_PSRAM
#define FILES_PROBE inDisks = false; expDiskProbe()
#else
#define FILES_PROBE
#endif
void appFilesRun() {
  if (navJustEntered()) { inViewer = false; inEditor = false; newKind = 0; uiMenuClose(); renaming = false; FILES_PROBE; scan(); fl.cur = fl.idx; }
  if (openReq[0] && navSettled()) { openRequested(); if (currentMode != MODE_FILES) return; }
#if HAS_PSRAM
  if (inDisks && !openReq[0]) { disksRun(); return; }
  { static ExpDisk was = EXP_NONE; const ExpDisk s = expDiskState(); if (s != was && s != EXP_BUSY) { was = s; if (!inViewer && !inEditor && !renaming && !uiMenuActive()) scan(); if (s == EXP_BLANK) uiToast("New card: see Disks", ICON_FOLDER); } }
#endif
  if (inEditor) { if (!editorRun()) { inEditor = false; scan(); u8g2.startTransition(-1); } return; }
  if (inViewer) { if (!viewerRun()) { inViewer = false; scan(); u8g2.startTransition(-1); } return; }
  if (renaming && newKind) {
    KbResult r = kbRun();
    if (r == KB_DONE && renameBuf[0]) {
      char nm[FS_NAME]; strlcpy(nm, renameBuf, sizeof nm);
      for (char* c = nm; *c; c++) if (*c == '/' || *c == '\\') *c = '_';          // без підтек у імені
      if (newKind == 1 && !strchr(nm, '.')) strlcat(nm, ".txt", sizeof nm);
      char np[FS_PATH]; fullPath(nm, np, sizeof np);
      if (LittleFS.exists(np)) { uiToast("Already exists", ICON_FOLDER); audioEvent(SND_ERROR); }
      else if (newKind == 2) { bool ok = LittleFS.mkdir(np); uiToast(ok ? "Folder created" : "Can't create", ICON_FOLDER); audioEvent(ok ? SND_SUCCESS : SND_ERROR); scan(); }
      else if (editorOpen(np, true)) { inEditor = true; u8g2.startTransition(1); audioEvent(SND_SELECT); }
    }
    if (r != KB_RUNNING) { renaming = false; newKind = 0; }
    return;
  }
  if (renaming) {
    KbResult r = kbRun();
    if (r == KB_DONE && renameBuf[0] && nEnts) {
      char a[FS_PATH], b[FS_PATH]; fullPath(ents[fl.idx].name, a, sizeof a); fullPath(renameBuf, b, sizeof b);
      bool ok = LittleFS.rename(a, b); fsInvalidate();
      uiToast(ok ? "Renamed" : "Rename failed", ICON_FOLDER);
      scan();
    }
    if (r != KB_RUNNING) renaming = false;
    return;
  }

  fl.top = 13; fl.rowH = 17; fl.visible = 3; fl.wrap = true; fl.count = nEnts;
  if (!uiMenuActive()) {
    uiListInput(fl);
    uint32_t h = keyHeldMs(BTN_A);
    fl.hold = h > 200 ? min(1.0f, (h - 200) / 400.0f) : 0;
    if (nEnts && h >= 600) { keyConsume(BTN_A); fl.hold = 0; uiMenuOpen(); }
    else if (nEnts && (keyTapped(BTN_A, 600) || keyPressed(BTN_RIGHT))) openEntry(ents[fl.idx]);
    else if (!nEnts && h >= 600 && clipFile()[0]) { keyConsume(BTN_A); if (clipPasteFile(cwd)) scan(); }
    else if (!nEnts && keyTapped(BTN_A, 600)) { newKind = 1; renameBuf[0] = 0; kbOpen("New file name", renameBuf, sizeof renameBuf); renaming = true; }
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) {
      audioEvent(SND_BACK);
      if (strcmp(cwd, "/")) upDir();
#if HAS_PSRAM
      else if (keyPressed(BTN_LEFT)) { disksOpen(); return; }
#endif
      else { free(ents); ents = nullptr; navBack(); return; }
    }
  }
  if (inViewer || renaming || inEditor) return;
  for (int i = max(0, (int)fl.scroll); i < nEnts && i < (int)fl.scroll + 5; i++) if (ents[i].size == NO_SIZE) { char p[FS_PATH]; fullPath(ents[i].name, p, sizeof p); ents[i].size = fsSize(p); break; }      // один файл за кадр

  u8g2.clearBuffer();
  uiHeader(strcmp(cwd, "/") ? cwd : "Files", ICON_FOLDER);
  if (!nEnts) {
    u8g2.setFont(UI_FONT); uiCenterStr(30, "Empty folder");
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(40, clipFile()[0] ? "A: new file, hold A: paste" : "A: new file, or upload by web");
    // скільки пам'яті зайнято — підписана смужка
    uint32_t tot = fsTotalCached() / 1024, use = fsUsedCached() / 1024;
#if HAS_PSRAM
    if (!strncmp(cwd, "/int", 4) || !strncmp(cwd, "/sd", 3)) { static uint32_t t = 0; if (!t || millis() - t > 1500) { t = uiStamp(); nDk = disksList(dk, 3); } for (int i = 1; i < nDk; i++) if (!strncmp(cwd, dk[i].path, strlen(dk[i].path))) { tot = dk[i].totalK; use = dk[i].usedK == DISK_COUNTING ? 0 : dk[i].usedK; } }
#endif
    char b[32]; snprintf(b, sizeof b, "%uK of %uK used", (unsigned)use, (unsigned)tot);
    uiCenterStr(54, b);
    uiBar(24, 57, 80, 5, (float)use / max((uint32_t)1, tot));
  } else uiListDraw(fl, item);
  if (nEnts) { if (runMenu()) return; } else if (uiMenuActive()) uiMenuCancel();      // видалили останнє — меню більше немає для чого
  u8g2.sendBuffer();
}
