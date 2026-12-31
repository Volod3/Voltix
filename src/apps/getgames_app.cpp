// Voltix — «Get games»: готові ігри для самої ESP32 просто з інтернету в теку /games. Працює на обох платах.
// Два списки з репозиторію, рядок «файл|назва|коротко|байтів|опис»: спершу games/native/<чип>/list.txt — ігри рідним кодом (.vgm,
// їм потрібен свій файл для кожного чипа), далі games/list.txt — ігри мовою Lua (.vap). Доки гру не скачали, місця вона не займає.
#include "../voltix.h"
#include "../system/inet.h"
#include "../system/net.h"
#include "../system/disks.h"
#include "../system/board.h"
#include "../system/vgm.h"
void inetDrawBusy(int j, const char* what); void inetDrawError(const char* e);
static const char BASE[] = "https://raw.githubusercontent.com/Volod3/Voltix/main/games/";
static const char* const NATIVE = HAS_PSRAM ? "native/s3/" : "native/esp32/";
struct G { char file[33], name[25], about[33], more[170]; uint32_t size; bool have, old, nat; }; static G* g = nullptr; static int n = 0; static const int MAXG = HAS_PSRAM ? 40 : 16; static UiList gl; static int busy = 0, at = 0; static char err[48] = "";      // busy: 1 — список Lua, 2 — гра, 3 — список рідних
static void has(G& x) { char p[FS_PATH]; snprintf(p, sizeof p, "/games/%s", x.file); File f = LittleFS.exists(p) ? LittleFS.open(p) : File(); x.have = f; x.old = f && x.size && f.size() != x.size; }      // old — на GitHub лежить інша версія
static void ask(const char* f, int what, bool nat = false) { err[0] = 0; char u[160]; snprintf(u, sizeof u, "%s%s%s", BASE, nat ? NATIVE : "", urlEncode(f).c_str()); if (netState() != NET_CONNECTED) strcpy(err, "Wi-Fi is not connected"); else if (inetFetch(u, IJ_WEB)) busy = what; else strcpy(err, "Busy, try again"); }
static void parse(const char* s, bool nat) {
  if (!g) g = (G*)bigCalloc(sizeof(G) * MAXG); if (nat) n = 0; else while (n && !g[n - 1].nat) n--; if (!g) { strcpy(err, "Not enough memory"); return; }
  while (*s && n < MAXG) { const size_t l = strcspn(s, "\n"); String ln; ln.concat(s, l); s += l + (s[l] ? 1 : 0); G& x = g[n]; char b[4][40] = {}; int k = 0; for (const char* c = ln.c_str(); k < 4; k++) { const size_t m = strcspn(c, "|\r"); strlcpy(b[k], c, min(m + 1, sizeof b[k])); if (!c[m]) { k++; break; } c += m + 1; }
    const size_t e = strlen(b[0]); if (k < 4 || e < 5 || e > 32 || strcmp(b[0] + e - 4, nat ? ".vgm" : ".vap") || strpbrk(b[0], "/\\")) continue; strcpy(x.file, b[0]); x.nat = nat; strlcpy(x.name, b[1], sizeof x.name); strlcpy(x.about, b[2], sizeof x.about); x.size = atoi(b[3]); x.more[0] = 0; { const char* m = ln.c_str(); int j = 0; while (*m && j < 4) j += *m++ == '|'; if (j == 4) strlcpy(x.more, m, sizeof x.more); if (char* c = strchr(x.more, '\r')) *c = 0; } has(x); n++; }
  if (!n && !nat) strcpy(err, "Bad answer");
}
static void saveGame() {
  G& x = g[at];
  if (x.nat) {                                                  // уже на диску, лишилось звірити й дати справжню назву
    const char* e = vgmBad("/games/.part"); char p[FS_PATH]; snprintf(p, sizeof p, "/games/%s", x.file); if (!strcmp(p, vgmPath())) vgmClose(); if (!e) { LittleFS.remove(p); if (!LittleFS.rename("/games/.part", p)) e = "Cannot save the file"; } if (e) { LittleFS.remove("/games/.part"); strcpy(err, e); audioEvent(SND_ERROR); return; }
    fsInvalidate(); uiToast(x.have ? "Updated" : "Now in Games", ICON_CHECK); x.have = true; x.old = false; audioEvent(SND_SUCCESS); return;
  }
  const char* b = inetBody(IJ_WEB); const size_t l = inetBodyLen(IJ_WEB); if (l < 60 || strncmp(b, "--[[ GameOS app", 15)) { strcpy(err, "File is damaged"); return; }
  LittleFS.mkdir("/games"); if (diskFreeFor("/games/x") < l + 16384) { strcpy(err, "Disk is full"); return; } char p[FS_PATH]; snprintf(p, sizeof p, "/games/%s", x.file); File f = LittleFS.open("/games/.part", "w"); bool ok = f && f.write((const uint8_t*)b, l) == l; if (f) f.close();
  if (ok) { extern void luaAppForget(const char*); if (!x.have) luaAppForget(x.file); LittleFS.remove(p); ok = LittleFS.rename("/games/.part", p); } else LittleFS.remove("/games/.part"); fsInvalidate(); inetFree(IJ_WEB); if (!ok) { strcpy(err, "Cannot save the file"); return; } uiToast(x.have ? "Updated" : "Now in My games", ICON_CHECK); x.have = true; x.old = false; audioEvent(SND_SUCCESS);
}
void getGamesOpen() { gl = UiList(); busy = 0; err[0] = 0; if (n) for (int i = 0; i < n; i++) has(g[i]); else ask("list.txt", 3, true); }
static void get() {                                             // скачати вибрану
  const G& x = g[at]; if (x.nat) { LittleFS.mkdir("/games"); if (diskFreeFor("/games/x") < x.size + 16384) { strcpy(err, "Disk is full"); audioEvent(SND_ERROR); return; } inetToFile("/games/.part"); }
  ask(x.file, 2, x.nat);
}
bool getGamesRun() {
  if (busy) { const InetStatus s = inetStatus(IJ_WEB); if (s != IS_BUSY) { const int w = busy; busy = 0; if (s != IS_OK && !(w == 1 && n)) { strlcpy(err, inetError(IJ_WEB), sizeof err); audioEvent(SND_ERROR); } else if (w == 3) { parse(inetBody(IJ_WEB), true); ask("list.txt", 1); } else if (w == 1) { if (s == IS_OK) parse(inetBody(IJ_WEB), false); } else saveGame(); } }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { if (err[0] && n) { err[0] = 0; audioEvent(SND_BACK); return true; } audioEvent(SND_BACK); inetFree(IJ_WEB); free(g); g = nullptr; n = 0; return false; }
  gl.count = n; gl.top = 13; gl.rowH = 17; gl.visible = 3; gl.two = true; if (n && !err[0] && busy != 2) uiListInput(gl);
  if (keyPressed(BTN_A) && !busy) {
    if (err[0] || !n) { if (n) get(); else ask("list.txt", 3, true); audioEvent(SND_SELECT); }
    else { at = gl.idx; if (g[at].have && !(g[at].old && uiConfirm("New version", "Yes: replace the game", "No: play this one"))) { char p[FS_PATH]; snprintf(p, sizeof p, "/games/%s", g[at].file); extern void luaAppOpen(const char*); free(g); g = nullptr; n = 0; luaAppOpen(p); return false; } get(); audioEvent(SND_SELECT); }
  }
  u8g2.clearBuffer(); uiHeader("Get games");
  if (err[0]) { inetDrawError(err); u8g2.setDrawColor(0); u8g2.drawBox(0, 57, 128, 7); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(63, "A: again   B: back"); }
  else if (!n) inetDrawBusy(IJ_WEB, "Loading the list");
  else uiListDraw(gl, [](int i, int y, bool s, void*) { const G& x = g[i]; u8g2.setFont(UI_FONT); uiTextRow(5, y + 8, x.name, x.old ? 80 : 88, s); u8g2.setFont(u8g2_font_4x6_tf); uiTextRow(5, y + 15, s && x.more[0] ? x.more : x.about, 98, s); if (busy == 2 && at == i) uiSpinner(111, y + 8, 5); else if (x.have) u8g2.drawStr(x.old ? 90 : 98, y + 7, x.old ? "update" : "play"); else { u8g2.drawVLine(110, y + 3, 7); u8g2.drawLine(107, y + 7, 110, y + 10); u8g2.drawLine(113, y + 7, 110, y + 10); u8g2.drawHLine(106, y + 13, 9); } });
  u8g2.sendBuffer(); return true;
}
