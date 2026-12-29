// Voltix — файли
// ↑/↓ — вибір, A — відкрити, утримати A — меню файлу (інфо, перейменувати, видалити),
// B — тека вище / вихід. Зверху шлях, знизу заповненість пам'яті.
#include "../voltix.h"

bool viewerCanOpen(const char* p);
bool viewerOpen(const char* p);
bool viewerRun();
bool irPlayFile(const char* path);
bool editorOpen(const char* p, bool create);
bool editorRun();

struct Entry { char name[40]; uint32_t size; bool dir; };
static Entry* ents = nullptr;
static int nEnts = 0;
static char cwd[80] = "/";
static UiList fl;
static bool inViewer = false, inEditor = false;
static int newKind = 0;                          // 1 — новий файл, 2 — нова тека (чекаємо ім'я з клавіатури)
static bool menuOpen = false; static int menuSel = 0; static float menuY = 0, menuV = 0;
static char renameBuf[40]; static bool renaming = false;

static bool ext(const char* n, const char* e) { size_t a = strlen(n), b = strlen(e); return a > b && !strcasecmp(n + a - b, e); }

static const uint8_t* iconFor(const Entry& e) {
  if (e.dir) return ICON_FOLDER;
  const char* n = e.name;
  if (ext(n, ".vxi") || ext(n, ".bmp") || ext(n, ".pbm")) return ICON_IMAGE;
  if (ext(n, ".vxv")) return ICON_VIDEO;
  if (ext(n, ".wav") || ext(n, ".rtttl") || ext(n, ".rtx")) return ICON_MUSIC;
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
  File root = LittleFS.open(cwd);
  if (!root) { strcpy(cwd, "/"); root = LittleFS.open("/"); }
  int cap = 64;
  ents = (Entry*)malloc(sizeof(Entry) * cap);
  for (File f = root.openNextFile(); f && nEnts < cap; f = root.openNextFile()) {
    const char* n = f.name(); const char* s = strrchr(n, '/'); if (s) n = s + 1;
    if (n[0] == '.') continue;                  // приховані
    Entry& e = ents[nEnts++];
    strlcpy(e.name, n, sizeof e.name); e.dir = f.isDirectory(); e.size = e.dir ? 0 : f.size();
  }
  // теки зверху, далі за алфавітом
  for (int i = 1; i < nEnts; i++)
    for (int j = i; j > 0; j--) {
      Entry& a = ents[j - 1]; Entry& b = ents[j];
      bool swap = (a.dir != b.dir) ? b.dir : strcasecmp(a.name, b.name) > 0;
      if (!swap) break;
      Entry t = a; a = b; b = t;
    }
  fl.count = nEnts; if (fl.idx >= nEnts) fl.idx = max(0, nEnts - 1);
}

static void enterDir(const char* name) {
  char np[80]; fullPath(name, np, sizeof np);
  strlcpy(cwd, np, sizeof cwd);
  fl.idx = 0; fl.cur = 0; fl.scroll = 0;
  scan(); u8g2.startTransition(1);
}

static void upDir() {
  char* s = strrchr(cwd, '/');
  char was[40] = ""; if (s) strlcpy(was, s + 1, sizeof was);
  if (s == cwd) cwd[1] = 0; else if (s) *s = 0;
  scan();
  for (int i = 0; i < nEnts; i++) if (!strcmp(ents[i].name, was)) { fl.idx = i; fl.cur = i; }
  u8g2.startTransition(-1);
}

static void openEntry(const Entry& e) {
  char p[96]; fullPath(e.name, p, sizeof p);
  if (e.dir) { enterDir(e.name); audioEvent(SND_SELECT); return; }
  if (ext(e.name, ".ir")) {
    uiToast("Sending IR...", ICON_REMOTE, 800);
    bool ok = irPlayFile(p);
    uiToast(ok ? "IR sent" : "IR file error", ICON_REMOTE);
    audioEvent(ok ? SND_SUCCESS : SND_ERROR);
    return;
  }
  if (ext(e.name, ".thm")) {
    char n[40]; strlcpy(n, e.name, sizeof n); n[strlen(n) - 4] = 0;
    if (audioLoadTheme(n)) { strlcpy(vs.theme, n, sizeof vs.theme); settingsSave(); uiToast("Sound theme applied", ICON_PALETTE); audioEvent(SND_SUCCESS); }
    return;
  }
  if (ext(e.name, ".hex") || ext(e.name, ".arduboy")) {
    uiMessage("Arduboy game", "Emulator is planned", "for the ESP32-S3 version");
    return;
  }
  if (viewerOpen(p)) { inViewer = true; audioEvent(SND_SELECT); u8g2.startTransition(1); }
}

static void item(int i, int y, bool sel, void*) {
  const Entry& e = ents[i];
  u8g2.drawXBM(2, y + 1, 16, 16, iconFor(e));
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  uiTextFit(22, y + 11, e.name, e.dir ? 96 : 70);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (e.dir) u8g2.drawStr(116, y + 11, ">");
  else { char b[12]; fmtSize(e.size, b, sizeof b); u8g2.drawStr(120 - u8g2.getStrWidth(b), y + 11, b); }
  (void)sel;
}

static const int NMENU = 6;
static const char* const MENU[NMENU] = {"Open", "Edit", "Rename", "Delete", "New file", "New folder"};

static void drawMenu() {
  springTo(menuY, menuV, menuOpen ? 1.0f : 0.0f, 300, 24);
  if (menuY < 0.02f) return;
  int h = 58, y = 64 - (int)(menuY * h);
  u8g2.setDrawColor(0); u8g2.drawRBox(14, y - 2, 100, h + 6, 5); u8g2.setDrawColor(1);
  u8g2.drawRFrame(14, y, 100, h + 4, 5);
  const Entry& e = ents[fl.idx];
  char inf[32], sz[12]; fmtSize(e.size, sz, sizeof sz);
  snprintf(inf, sizeof inf, "%s", e.dir ? "folder" : sz);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(18, y + 7, inf);
  for (int i = 0; i < NMENU; i++) {
    int iy = y + 9 + i * 8;
    if (i == menuSel) { u8g2.drawRBox(17, iy, 94, 8, 2); u8g2.setDrawColor(0); }
    u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(22, iy + 7, MENU[i]);
    u8g2.setDrawColor(1);
  }
}

void appFilesRun() {
  if (navJustEntered()) { inViewer = false; inEditor = false; newKind = 0; menuOpen = false; menuY = 0; renaming = false; scan(); fl.cur = fl.idx; }
  if (inEditor) { if (!editorRun()) { inEditor = false; scan(); u8g2.startTransition(-1); } return; }
  if (inViewer) { if (!viewerRun()) { inViewer = false; scan(); u8g2.startTransition(-1); } return; }
  if (renaming && newKind) {
    KbResult r = kbRun();
    if (r == KB_DONE && renameBuf[0]) {
      char nm[40]; strlcpy(nm, renameBuf, sizeof nm);
      for (char* c = nm; *c; c++) if (*c == '/' || *c == '\\') *c = '_';          // без підтек у імені
      if (newKind == 1 && !strchr(nm, '.')) strlcat(nm, ".txt", sizeof nm);
      char np[96]; fullPath(nm, np, sizeof np);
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
      char a[96], b[96]; fullPath(ents[fl.idx].name, a, sizeof a); fullPath(renameBuf, b, sizeof b);
      bool ok = LittleFS.rename(a, b);
      uiToast(ok ? "Renamed" : "Rename failed", ICON_FOLDER);
      scan();
    }
    if (r != KB_RUNNING) renaming = false;
    return;
  }

  fl.top = 12; fl.rowH = 17; fl.visible = 3; fl.wrap = true; fl.count = nEnts;
  if (menuOpen) {
    if (keyPressed(BTN_UP)) { menuSel = (menuSel + NMENU - 1) % NMENU; audioEvent(SND_NAV); }
    if (keyPressed(BTN_DOWN)) { menuSel = (menuSel + 1) % NMENU; audioEvent(SND_NAV); }
    if (keyPressed(BTN_B)) { menuOpen = false; audioEvent(SND_BACK); }
    if (keyPressed(BTN_A)) {
      menuOpen = false;
      const Entry& e = ents[fl.idx];
      char p[96]; fullPath(e.name, p, sizeof p);
      if (menuSel == 0) openEntry(e);
      else if (menuSel == 1) {
        if (e.dir) { uiToast("Folders can't be edited", ICON_FOLDER); audioEvent(SND_ERROR); }
        else if (editorOpen(p, false)) { inEditor = true; audioEvent(SND_SELECT); u8g2.startTransition(1); }
        else audioEvent(SND_ERROR);
      }
      else if (menuSel == 2) { strlcpy(renameBuf, e.name, sizeof renameBuf); kbOpen("New name", renameBuf, sizeof renameBuf); renaming = true; newKind = 0; }
      else if (menuSel == 3) {
        if (uiConfirm("Delete?", e.name, e.dir ? "folder must be empty" : nullptr)) {
          bool ok = e.dir ? LittleFS.rmdir(p) : LittleFS.remove(p);
          uiToast(ok ? "Deleted" : "Can't delete", ICON_FOLDER);
          audioEvent(ok ? SND_SUCCESS : SND_ERROR);
          scan();
        }
      }
      else { newKind = menuSel == 4 ? 1 : 2; renameBuf[0] = 0; kbOpen(newKind == 1 ? "New file name" : "New folder name", renameBuf, sizeof renameBuf); renaming = true; }
    }
  } else {
    uiListInput(fl);
    uint32_t h = keyHeldMs(BTN_A);
    fl.hold = h > 200 ? min(1.0f, (h - 200) / 400.0f) : 0;
    if (nEnts && h >= 600) { keyConsume(BTN_A); fl.hold = 0; menuOpen = true; menuSel = 0; audioEvent(SND_SELECT); }
    else if (nEnts && (keyTapped(BTN_A, 600) || keyPressed(BTN_RIGHT))) openEntry(ents[fl.idx]);
    else if (!nEnts && keyTapped(BTN_A, 600)) { newKind = 1; renameBuf[0] = 0; kbOpen("New file name", renameBuf, sizeof renameBuf); renaming = true; }
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) {
      audioEvent(SND_BACK);
      if (strcmp(cwd, "/")) upDir(); else { free(ents); ents = nullptr; navBack(); return; }
    }
  }
  if (inViewer || renaming || inEditor) return;

  u8g2.clearBuffer();
  uiHeader(strcmp(cwd, "/") ? cwd : "Files", ICON_FOLDER);
  if (!nEnts) {
    u8g2.setFont(UI_FONT); uiCenterStr(30, "Empty folder");
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(40, "A: new file  |  or upload from web");
    // скільки пам'яті зайнято — підписана смужка
    char b[32]; snprintf(b, sizeof b, "%uK of %uK used", (unsigned)(fsUsedCached() / 1024), (unsigned)(LittleFS.totalBytes() / 1024));
    uiCenterStr(54, b);
    uiBar(24, 57, 80, 5, (float)fsUsedCached() / max((size_t)1, LittleFS.totalBytes()));
  } else uiListDraw(fl, item);
  drawMenu();
  u8g2.sendBuffer();
}
