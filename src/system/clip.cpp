// GameOS — буфер обміну (опис — clip.h)
#include "../voltix.h"
#include "clip.h"
#include "disks.h"

static String text_, file_; static bool move_ = false;
void clipSetText(const char* s) { text_ = s; }
const char* clipText() { return text_.c_str(); }
void clipSetFile(const char* p, bool m) { file_ = p; move_ = m; }
const char* clipFile() { return file_.c_str(); }
bool clipFileMoves() { return move_; }

// ── Копіювання ──────────────────────────────────────────────────────────────
static uint32_t total, done; static bool stopped;
static String childOf(const char* dir, File& c) { const char* n = c.name(); const char* s = strrchr(n, '/'); return String(dir) + (strcmp(dir, "/") ? "/" : "") + (s ? s + 1 : n); }
static uint32_t treeSize(const char* p, int depth) {
  File f = LittleFS.open(p); if (!f) return 0; if (!f.isDirectory()) return f.size();
  uint32_t s = 0; if (depth < 5) for (File c = f.openNextFile(); c; c = f.openNextFile()) { String n = childOf(p, c); bool d = c.isDirectory(); uint32_t z = c.size(); c.close(); s += d ? treeSize(n.c_str(), depth + 1) : z; }
  return s;
}
static void progress(const char* name) {
  static uint32_t t = 0; if (millis() - t < 40) return; t = millis();
  float k = total ? min(1.0f, (float)done / total) : 1; char b[24];
  u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); uiHeader(move_ ? "Moving" : "Copying");
  int fx = 26 + (int)(k * 60); u8g2.drawXBM(8, 18, 16, 16, ICON_FOLDER); u8g2.drawXBM(104, 18, 16, 16, ICON_FOLDER); u8g2.setDrawColor(0); u8g2.drawBox(fx, 17, 14, 16); u8g2.setDrawColor(1);
  u8g2.drawFrame(fx + 1, 18 - (int)(sinf(k * 3.14f) * 4), 11, 14); for (int i = 0; i < 3; i++) u8g2.drawHLine(fx + 3, 22 + i * 3 - (int)(sinf(k * 3.14f) * 4), 7);      // аркуш летить з теки в теку
  uiBar(8, 39, 112, 6, k); u8g2.setFont(UI_FONT); uiCenterFit(64, 54, name, 120); u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "%d%%  B: stop", (int)(k * 100)); uiCenterStr(63, b); u8g2.sendBuffer();
}
static bool copyOne(const char* from, const char* to, int depth) {
  File a = LittleFS.open(from); if (!a) return false; const char* nm = strrchr(from, '/'); nm = nm ? nm + 1 : from;
  if (a.isDirectory()) {
    if (depth > 4 || !LittleFS.mkdir(to)) return false; bool ok = true;
    for (File c = a.openNextFile(); c && ok; c = a.openNextFile()) { String p = childOf(from, c); c.close(); const char* n = strrchr(p.c_str(), '/'); ok = copyOne(p.c_str(), (String(to) + n).c_str(), depth + 1); }
    return ok;
  }
  size_t cap = HAS_PSRAM ? 8192 : 2048; uint8_t* buf = (uint8_t*)malloc(cap); if (!buf) return false;
  File b = LittleFS.open(to, "w"); bool ok = (bool)b; size_t n;
  while (ok && !stopped && (n = a.read(buf, cap)) > 0) { ok = b.write(buf, n) == n; done += n; esp_task_wdt_reset(); progress(nm); if (digitalRead(BTN_B) == LOW) stopped = true; }
  if (b) b.close(); free(buf); if (!ok || stopped) LittleFS.remove(to); return ok && !stopped;
}
bool fileCopy(const char* from, const char* to) {
  total = treeSize(from, 0); done = 0; stopped = false; if (diskFreeFor(to) < total + 8192) return false;
  bool ok = copyOne(from, to, 0); fsInvalidate(); return ok;
}
// Видалити файл або теку з усім умістом. Великі теки показують поступ, B — зупинити; сторожовий таймер не спрацює.
static uint32_t delN = 0, delT = 0;
static bool delTree(const char* p, int depth) {
  File d = LittleFS.open(p); if (!d) return false; bool dir = d.isDirectory();
  if (dir && depth > 6) return false;
  while (dir && !stopped) {                                       // щоразу спочатку: список теки змінюється, поки видаляємо
    d.close(); d = LittleFS.open(p); File c = d.openNextFile(); if (!c) break; String n = childOf(p, c); c.close(); d.close(); if (!delTree(n.c_str(), depth + 1)) return false;
  }
  d.close(); if (stopped) return false; esp_task_wdt_reset(); delN++;
  if (millis() - delT > 400) {
    delT = millis(); if (digitalRead(BTN_B) == LOW) stopped = true; char b[24]; const char* nm = strrchr(p, '/');
    u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); uiHeader("Deleting"); uiSpinner(64, 30, 8); u8g2.setFont(UI_FONT); uiCenterFit(64, 52, nm ? nm + 1 : p, 120); u8g2.setFont(u8g2_font_4x6_tf); snprintf(b, sizeof b, "%u done  B: stop", (unsigned)delN); uiCenterStr(62, b); u8g2.sendBuffer();
  }
  return dir ? LittleFS.rmdir(p) : LittleFS.remove(p);
}
bool fileDelete(const char* p) { if (!p || !strcmp(p, "/") || isDiskRoot(p)) return false; stopped = false; delN = 0; delT = millis(); bool ok = delTree(p, 0); fsInvalidate(); return ok; }
uint32_t fileTreeSize(const char* p) { return treeSize(p, 0); }
bool clipPasteFile(const char* folder) {
  if (!file_.length() || !LittleFS.exists(file_.c_str())) { uiToast("Nothing to paste", ICON_FOLDER); audioEvent(SND_ERROR); file_ = ""; return false; }
  const char* nm = strrchr(file_.c_str(), '/'); nm = nm ? nm + 1 : file_.c_str(); String dir = strcmp(folder, "/") ? String(folder) + "/" : String("/");
  if (dir.startsWith((file_ + "/").c_str())) { uiToast("Can't put inside itself", ICON_FOLDER); audioEvent(SND_ERROR); return false; }
  String to = dir + nm; if (move_ && to == file_) { file_ = ""; return true; }
  const char* e = strrchr(nm, '.'); String base = e ? String(nm).substring(0, e - nm) : String(nm), ext = e ? String(e) : String("");
  for (int i = 2; LittleFS.exists(to.c_str()) && i < 100; i++) to = dir + base + " " + i + ext;
  const char* tn = strrchr(to.c_str(), '/') + 1; if (strlen(tn) >= FS_NAME || to.length() >= FS_PATH) { uiToast("Name is too long", ICON_FOLDER); audioEvent(SND_ERROR); return false; }
  bool ok = move_ ? fileMove(file_.c_str(), to.c_str()) : fileCopy(file_.c_str(), to.c_str()); fsInvalidate(); keyConsumeAll();
  uiToast(ok ? (move_ ? "Moved" : "Copied") : stopped ? "Stopped" : diskFreeFor(to.c_str()) < total + 8192 ? "Not enough space" : "Can't copy", ok ? ICON_CHECK : ICON_FOLDER); audioEvent(ok ? SND_SUCCESS : SND_ERROR);
  if (ok && move_) file_ = ""; return ok;
}

// ── Заготовки ───────────────────────────────────────────────────────────────
static String* tpl = nullptr; static const char* tplP[16];
int clipTemplates(const char*** out) {
  static const char* const PATH = "/templates.txt"; clipTemplatesFree(); *out = tplP;
  if (!LittleFS.exists(PATH)) { File f = LittleFS.open(PATH, "w"); if (f) { f.print("Hello!\nПривіт! Як справи?\nThanks, talk later\nДякую, напишу згодом\nhttps://\n@gmail.com\nwww.\n192.168.1.\n"); f.close(); fsInvalidate(); } }
  tpl = new (std::nothrow) String[16]; if (!tpl) return 0; int n = 0; File f = LittleFS.open(PATH, "r");
  while (f && f.available() && n < 16) { String s = f.readStringUntil('\n'); s.trim(); if (s.length()) { tpl[n] = s.substring(0, 120); tplP[n] = tpl[n].c_str(); n++; } }
  return n;
}
void clipTemplatesFree() { delete[] tpl; tpl = nullptr; }
