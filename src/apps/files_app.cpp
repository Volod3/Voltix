// Voltix — файли
// ↑/↓ — вибір, A — відкрити, утримати A — меню файлу (інфо, перейменувати, видалити),
// B — тека вище / вихід. Зверху шлях, знизу заповненість пам'яті.
#include "../voltix.h"
#include "../system/board.h"
#include "../system/clip.h"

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

static const uint8_t* iconFor(const Entry& e) {
  if (e.dir) return ICON_FOLDER;
  const char* n = e.name;
  if (viewerIsImage(n)) return ICON_IMAGE;
  if (ext(n, ".vxv")) return ICON_VIDEO;
  if (viewerIsMusic(n)) return ICON_MUSIC;
#if HAS_PSRAM
  if (ext(n, ".vap")) return ICON_APPS;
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
  // теки зверху, далі за алфавітом
  if (nEnts > 1) qsort(ents, nEnts, sizeof(Entry), [](const void* x, const void* y) { const Entry *a = (const Entry*)x, *b = (const Entry*)y; return a->dir != b->dir ? (b->dir ? 1 : -1) : strcasecmp(a->name, b->name); });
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
  if (ext(e.name, ".vap")) {                              // власна програма: запускаємо, а якщо лежить деінде — спершу переносимо в /apps
    extern void luaAppOpen(const char* path); char to[FS_PATH]; snprintf(to, sizeof to, "/apps/%s", e.name);
    if (strcmp(p, to)) { if (!uiConfirm("Install app", e.name, "Move it to /apps?")) return; LittleFS.mkdir("/apps"); if (LittleFS.exists(to) || !LittleFS.rename(p, to)) { uiToast("Already installed"); return; } fsInvalidate(); }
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
  uiIconLive(2, y + 1, iconFor(e), sel);
  u8g2.setFont(UI_FONT);
  uiTextRow(22, y + 12, e.name, e.dir ? 90 : 74, sel);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (e.dir) u8g2.drawStr(116, y + 11, ">");
  else if (e.size != NO_SIZE) { char b[12]; fmtSize(e.size, b, sizeof b); u8g2.drawStr(120 - u8g2.getStrWidth(b), y + 11, b); }
}

static bool runMenu() {                                   // true — відкрився інший екран
  enum { F_OPEN, F_EDIT, F_COPY, F_MOVE, F_RENAME, F_DELETE, F_FILE, F_DIR, F_PASTE, F_N };
  char sz[12] = ""; const Entry& e = ents[fl.idx]; if (!e.dir && e.size != NO_SIZE) fmtSize(e.size, sz, sizeof sz);
  UiMenuItem it[F_N] = {{"Open", sz}, {"Edit", ""}, {"Copy", ""}, {"Move", ""}, {"Rename", ""}, {"Delete", ""}, {"New file", ""}, {"New folder", ""}, {"Paste here", ""}};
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

void appFilesRun() {
  if (navJustEntered()) { inViewer = false; inEditor = false; newKind = 0; uiMenuClose(); renaming = false; scan(); fl.cur = fl.idx; }
  if (openReq[0] && navSettled()) { openRequested(); if (currentMode != MODE_FILES) return; }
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

  fl.top = 12; fl.rowH = 17; fl.visible = 3; fl.wrap = true; fl.count = nEnts;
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
      if (strcmp(cwd, "/")) upDir(); else { free(ents); ents = nullptr; navBack(); return; }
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
    char b[32]; snprintf(b, sizeof b, "%uK of %uK used", (unsigned)(fsUsedCached() / 1024), (unsigned)(fsTotalCached() / 1024));
    uiCenterStr(54, b);
    uiBar(24, 57, 80, 5, (float)fsUsedCached() / max((size_t)1, fsTotalCached()));
  } else uiListDraw(fl, item);
  if (nEnts && runMenu()) return;
  u8g2.sendBuffer();
}
