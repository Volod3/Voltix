// GameOS — текстовий редактор (Files → утримати A → Edit / New file)
// ──────────────────────────────────────────────────────────────────────────────
// Рядковий редактор для будь-яких текстових файлів у пам'яті приставки: .txt, .ini, .json, .ir,
// .rtttl, .thm … Файл — список рядків; ↑/↓ — рядок, A — змінити рядок (екранна клавіатура, є укр.),
// → — вставити новий рядок нижче, утримати A — меню (вставити, видалити, зберегти…), B — вихід.
// Якщо є незбережені зміни, B відкриває меню з «Save & exit» — нічого не губиться.
// Ліміти: файл до 16 КБ і до 400 рядків (Ultra — 1200); довший за 254 байти рядок показується частинами, а у файлі лишається одним.
// Обкладинку гри (.vap) редактор не показує і зберігає як є.
#include "../voltix.h"
#include "../system/clip.h"
#include "../system/board.h"
#include "../system/vap.h"
#include <new>

#define ED_MAX_LINES (HAS_PSRAM ? 1200 : 400)
#define MORE '\x01'                                          // у кінці частини довгого рядка: далі — той самий рядок файлу
#define ED_MAX_BYTES 16384
#define ED_LINE_CAP 255

static String* L = nullptr;
static int nL = 0;
static char path[FS_PATH];
static bool dirty = false, closed = false, menuOn = false, leaving = false, typing = false, insertAfterType = false;
static UiList lineL, menuL;
static char buf[ED_LINE_CAP]; static bool more = false, isVap = false;

static const char* const EMENU[] = {"Edit line", "Insert below", "Insert above", "Delete line", "Save", "Save & exit", "Discard & exit", "Copy line", "Cut line", "Paste below", "Copy all text"};

static void freeAll() { delete[] L; L = nullptr; nL = 0; }
static bool goesOn(const String& s) { return s.length() && s[s.length() - 1] == MORE; }
static void bare(int i, char* o, size_t n) { strlcpy(o, L[i].c_str(), n); if (goesOn(L[i]) && strlen(o) == L[i].length()) o[strlen(o) - 1] = 0; }

static bool insertLine(int at, const String& s) {
  if (nL >= ED_MAX_LINES) { uiToast("Too many lines", ICON_TEXT); return false; }
  for (int i = nL; i > at; i--) L[i] = L[i - 1];
  L[at] = s; nL++; dirty = true;
  return true;
}
static void deleteLine(int at) {
  if (nL <= 1) { L[0] = ""; dirty = true; return; }
  for (int i = at; i < nL - 1; i++) L[i] = L[i + 1];
  L[nL - 1] = ""; nL--; dirty = true;
}

static bool save() {
  // пишемо у тимчасовий файл, потім підміняємо — обрив живлення не знищить оригінал
  uint32_t need = 0; for (int i = 0; i < nL; i++) need += L[i].length() + 1;
  if (fsFreeCached() < need + 4096) { uiToast("Storage full", ICON_TEXT); audioEvent(SND_ERROR); return false; }
  const char* tmp = "/_edit.tmp";
  File f = LittleFS.open(tmp, "w");
  if (!f) { uiToast("Cannot write", ICON_TEXT); audioEvent(SND_ERROR); return false; }
  for (int i = 0; i < nL; i++) {
    if (i == nL - 1 && !L[i].length()) break;                 // порожній останній рядок — це лише завершальний перенос
    if (goesOn(L[i])) { f.write((const uint8_t*)L[i].c_str(), L[i].length() - 1); if (i < nL - 1) continue; } else f.print(L[i]); f.print('\n');
    if (!(i & 15)) esp_task_wdt_reset();
  }
  f.close(); if (isVap && LittleFS.exists(path)) vapCoverFrom(path, tmp);
  LittleFS.remove(path);
  if (!LittleFS.rename(tmp, path)) { uiToast("Save failed", ICON_TEXT); audioEvent(SND_ERROR); return false; }
  fsInvalidate();
  dirty = false;
  uiToast("Saved", ICON_CHECK); audioEvent(SND_SUCCESS);
  return true;
}

// Відкрити файл. create=true — створити порожній. false — не вдалось (причина в тості).
bool editorOpen(const char* p, bool create) {
  freeAll();
  strlcpy(path, p, sizeof path);
  L = new (std::nothrow) String[ED_MAX_LINES + 1];
  if (!L) { uiToast("Not enough memory", ICON_TEXT); return false; }
  nL = 0; dirty = false; closed = false; menuOn = false; typing = false;
  { const size_t l = strlen(path); isVap = l > 4 && !strcasecmp(path + l - 4, ".vap"); } bool full = false;
  if (create) { L[nL++] = ""; }
  else {
    File f = LittleFS.open(p, "r");
    if (!f || f.isDirectory()) { uiToast("Cannot open", ICON_TEXT); freeAll(); return false; }
    size_t left = isVap ? vapCodeLen(p) : f.size();
    if (left > ED_MAX_BYTES) { uiToast("File too big (16K max)", ICON_TEXT); f.close(); freeAll(); return false; }
    String cur;
    while (left && f.available() && !full) {
      int c = f.read(); left--;
      if (c == 0) { uiToast("Binary file", ICON_TEXT); f.close(); freeAll(); return false; }
      if (c == '\r') continue;
      if (c == '\n') { if (nL < ED_MAX_LINES) L[nL++] = cur; else full = true; cur = ""; continue; }
      cur += (char)c;
      if (cur.length() >= ED_LINE_CAP - 2) {                   // дуже довгий рядок ріжемо, не посередині UTF-8 і краще після пробілу
        int cut = cur.length();
        while (cut > 0 && (((uint8_t)cur[cut - 1]) & 0xC0) == 0x80) cut--;
        if (cut > 0 && ((uint8_t)cur[cut - 1]) >= 0xC0) cut--;
        for (int k = cut; k > cut - 60 && k > 1; k--) if (cur[k - 1] == ' ') { cut = k; break; }
        String rest = cur.substring(cut); cur = cur.substring(0, cut);
        cur += MORE; if (nL < ED_MAX_LINES) L[nL++] = cur; else full = true;
        cur = rest;
      }
    }
    if (cur.length()) { if (nL < ED_MAX_LINES) L[nL++] = cur; else full = true; }
    f.close(); if (full) { uiToast("Too many lines", ICON_TEXT); freeAll(); return false; }      // відкрити частину — означало б загубити решту при збереженні
    if (!nL) L[nL++] = "";
  }
  lineL = UiList(); lineL.wrap = false;
  menuL = UiList(); menuL.wrap = true;
  return true;
}

static void lineItem(int i, int y, bool, void*) {
  u8g2.setFont(u8g2_font_4x6_tf);
  char n[6]; snprintf(n, sizeof n, "%d", i + 1);
  u8g2.drawStr(1, y + 7, n);
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  char t[ED_LINE_CAP]; bare(i, t, sizeof t); uiTextFit(18, y + 9, t, 102);
}

static void menuItem(int i, int y, bool, void*) {
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(6, y + 9, EMENU[i]);
}

static void startEdit(bool afterInsert) {
  more = goesOn(L[lineL.idx]); bare(lineL.idx, buf, sizeof buf);
  char t[20]; snprintf(t, sizeof t, "Line %d", lineL.idx + 1);
  insertAfterType = afterInsert;
  const char* e = strrchr(path, '.');                      // підказки слів — для звичайного тексту, не для .ini/.json
  kbOpen(t, buf, sizeof buf, e && (!strcasecmp(e, ".txt") || !strcasecmp(e, ".md")) ? KB_SMART : KB_PLAIN);
  typing = true;
}

static bool exitNow() { freeAll(); closed = true; return false; }

// false — редактор закрито
bool editorRun() {
  if (!L) return false;
  if (typing) {
    KbResult r = kbRun();
    if (r == KB_DONE) { String s = buf; if (more) s += MORE; if (strcmp(s.c_str(), L[lineL.idx].c_str())) dirty = true; L[lineL.idx] = s; typing = false; }
    else if (r == KB_CANCEL) {
      typing = false;
      if (insertAfterType && !L[lineL.idx].length()) { deleteLine(lineL.idx); lineL.idx = max(0, lineL.idx - 1); }   // скасували нову порожню — прибираємо
    }
    return true;
  }

  if (menuOn) {
    menuL.count = sizeof EMENU / sizeof EMENU[0]; menuL.top = 13; menuL.rowH = 12; menuL.visible = 4;
    uiListInput(menuL);
    if (keyPressed(BTN_B)) {                                     // хто йшов до виходу і тисне B ще раз — хоче вийти, а не лишитись
      audioEvent(SND_BACK); if (leaving && uiConfirm("Exit, not saving?", "Changes will be lost")) return exitNow();
      menuOn = leaving = false; keyConsumeAll(); return true;
    }
    if (keyPressed(BTN_A)) {
      audioEvent(SND_SELECT); keyConsume(BTN_A);               // інакше відпускання A одразу відкривало б клавіатуру
      switch (menuL.idx) {
        case 0: menuOn = false; startEdit(false); return true;
        case 1: menuOn = false; if (insertLine(lineL.idx + 1, "")) { lineL.idx++; startEdit(true); } return true;
        case 2: menuOn = false; if (insertLine(lineL.idx, "")) startEdit(true); return true;
        case 3: menuOn = false; deleteLine(lineL.idx); lineL.idx = min(lineL.idx, nL - 1); uiToast("Line deleted", ICON_TEXT); return true;
        case 4: save(); menuOn = false; return true;
        case 5: if (save()) return exitNow(); menuOn = false; return true;
        case 7: case 8: { char t[ED_LINE_CAP]; bare(lineL.idx, t, sizeof t); clipSetText(t); } if (menuL.idx == 8) { deleteLine(lineL.idx); lineL.idx = min(lineL.idx, nL - 1); } uiToast(menuL.idx == 8 ? "Line cut" : "Line copied", ICON_CHECK, 900); menuOn = false; return true;
        case 9: {                                          // кілька рядків у буфері — кілька рядків у файлі
          const char* p = clipText(); if (!*p) { uiToast("Clipboard is empty", ICON_TEXT); return true; }
          while (*p) { const char* e = strchr(p, '\n'); size_t n = min((size_t)(e ? e - p : strlen(p)), (size_t)ED_LINE_CAP - 2); while (n && n < strlen(p) && (p[n] & 0xC0) == 0x80) n--; char t[ED_LINE_CAP]; memcpy(t, p, n); if (p[n] && p[n] != '\n') t[n] = MORE, t[n + 1] = 0; else t[n] = 0; String one = t; if (!insertLine(lineL.idx + 1, one)) break; lineL.idx++; p += n; if (*p == '\n') p++; }
          menuOn = false; return true; }
        case 10: { String all; for (int i = 0; i < nL; i++) { all += L[i]; if (goesOn(L[i])) all.remove(all.length() - 1); else all += '\n'; } clipSetText(all.c_str()); uiToast("Text copied", ICON_CHECK, 900); menuOn = false; return true; }
        case 6:
          if (!dirty || uiConfirm("Discard?", "Changes will be lost")) return exitNow();
          return true;
      }
    }
    u8g2.clearBuffer();
    uiHeader(dirty ? "Menu *" : "Menu");
    uiListDraw(menuL, menuItem);
    u8g2.sendBuffer();
    return true;
  }

  lineL.count = nL; lineL.top = 13; lineL.rowH = 10; lineL.visible = 5; lineL.wrap = false;
  uiListInput(lineL);
  uint32_t h = keyHeldMs(BTN_A);
  lineL.hold = h > 250 ? min(1.0f, (h - 250) / 350.0f) : 0;
  if (h >= 600) { keyConsume(BTN_A); lineL.hold = 0; menuOn = true; leaving = false; menuL.idx = menuL.cur = 0; audioEvent(SND_SELECT); return true; }
  if (keyTapped(BTN_A, 600)) { startEdit(false); audioEvent(SND_SELECT); return true; }
  if (keyPressed(BTN_RIGHT)) { if (insertLine(lineL.idx + 1, "")) { lineL.idx++; startEdit(true); } return true; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) {
    audioEvent(SND_BACK);
    if (!dirty) return exitNow();
    menuOn = leaving = true; menuL.idx = menuL.cur = 5; // «Save & exit» під рукою
    uiToast("Unsaved changes", ICON_TEXT);
    keyConsumeAll();
    return true;
  }
  u8g2.clearBuffer();
  const char* nm = strrchr(path, '/'); nm = nm ? nm + 1 : path;
  char t[40]; snprintf(t, sizeof t, dirty ? "%s *" : "%s", nm);
  uiHeader(t);
  uiListDraw(lineL, lineItem);
  u8g2.sendBuffer();
  return true;
}
