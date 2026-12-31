// GameOS — завантаження у фоні (див. downloads.h)
#include "../voltix.h"
#include "downloads.h"
#if HAS_ARDUBOY
#include "board.h"
#include "inet.h"
#include "net.h"
#include "disks.h"
struct Item { char name[48], path[FS_PATH]; String url; uint32_t size; DlState st; uint8_t tries; uint32_t t; char why[40]; };
static const int MAX = 16; static Item* q = nullptr; static int n = 0;      // q[0] — та, що їде зараз
static enum : uint8_t { C_FREE, C_LIST, C_GAME, C_DROP, C_PEEK } chan = C_FREE;     // чим зайнятий канал: C_DROP — чекаємо, доки кине скасоване, C_PEEK — гра наперед
static char peek[FS_PATH] = ""; static bool peekHere = false;      // яку гру качаємо наперед і чи вона вже вся в пам'яті
static String listUrl; static bool listReady = false;
static float shown = 0;
uint32_t dlGen = 0;

static bool whole(const char* b, size_t len);
static void unpeek() { peek[0] = 0; if (peekHere) { peekHere = false; inetFree(IJ_SHOP); } }
void dlPeek(const char* url, const char* path) {
  if (!strcmp(peek, path) || netState() != NET_CONNECTED || n || listUrl.length()) return;
  if (chan == C_PEEK) { inetAbort = true; chan = C_DROP; peek[0] = 0; return; } if (chan != C_FREE || listReady) return;      // попередню кидаємо; за цю візьмемось, щойно канал звільниться
  unpeek(); inetAbort = false; inetGot = inetSize = inetSaved = 0; strlcpy(peek, path, sizeof peek); if (inetFetch(url, IJ_SHOP)) chan = C_PEEK; else peek[0] = 0;
}
static int find(const char* path) { for (int i = 0; i < n; i++) if (!strcasecmp(q[i].path, path)) return i; return -1; }
static void pop(int i) { for (int k = i; k + 1 < n; k++) q[k] = std::move(q[k + 1]); q[--n].url = String(); if (!i) shown = 0; dlGen++; }
bool dlAdd(const char* name, const char* url, const char* path, uint32_t size) {
  if (!q) { q = new (std::nothrow) Item[MAX](); if (!q) return false; }
  int i = find(path); if (i >= 0) { if (q[i].st != DL_FAIL) return true; pop(i); }
  for (i = 0; n >= MAX && i < n; i++) if (q[i].st == DL_FAIL) { pop(i); break; } if (n >= MAX) return false;      // невдалі поступаються місцем
  const bool mine = !n && !strcmp(peek, path) && (peekHere || chan == C_PEEK); Item& x = q[n++]; strlcpy(x.name, name, sizeof x.name); strlcpy(x.path, path, sizeof x.path); x.url = url; x.size = size; x.st = mine ? DL_LOAD : DL_WAIT; x.tries = 0; x.why[0] = 0; x.t = millis(); if (mine) shown = 0; return true;
}
const char* dlWhy(const char* path) { const int i = find(path); return i < 0 || q[i].st != DL_FAIL ? "" : q[i].why; }
DlState dlState(const char* path) { const int i = find(path); return i < 0 ? DL_NONE : q[i].st; }
bool dlItem(int i, char* name, size_t len, DlState& st) { if (i < 0 || i >= n) return false; strlcpy(name, q[i].name, len); st = q[i].st; return true; }
const char* dlItemWhy(int i) { return i >= 0 && i < n ? q[i].why : ""; }
int dlCount() { int k = 0; for (int i = 0; i < n; i++) k += q[i].st != DL_FAIL; return k; }
float dlProgress() { return shown; }
void dlCancel(const char* path) {
  const int i = find(path); if (i < 0) return; if (q[i].st == DL_LOAD || q[i].st == DL_SAVE) { if (chan != C_FREE) { inetAbort = true; chan = C_DROP; } unpeek(); } pop(i);
}
void dlList(const char* url) { listUrl = url; listReady = false; }
bool dlListBusy() { return listUrl.length() || chan == C_LIST; }
bool dlListTake(const char*& text, size_t& len) { if (!listReady) return false; listReady = false; text = inetBody(IJ_SHOP); len = inetBodyLen(IJ_SHOP); return true; }

// Файл гри: рядки «:…» і кінцева мітка. Без неї зв'язок обірвався посередині
static bool whole(const char* b, size_t len) { return len > 99 && *b == ':' && strstr(b + len - min<size_t>(len, 24), ":00000001FF"); }
static void fail(int i, const char* why, bool again) {
  Item& x = q[i]; strlcpy(x.why, why, sizeof x.why); if (again && x.tries < 2) { x.st = DL_WAIT; x.tries++; x.t = millis() + 1200 * x.tries; return; }      // дві спроби ще, з паузою
  x.st = DL_FAIL; dlGen++; char t[64]; snprintf(t, sizeof t, "%.20s: %s", x.name, why); audioEvent(SND_ERROR); uiNotify(t, ICON_GLOBE, 0xFF2000);
}
void dlService() {
  if (chan == C_FREE && !n && !listUrl.length()) return;
  if (chan == C_FREE && peekHere) {                                // гра вже в пам'яті: лишилось записати. Її ніхто не просив, а просять іншу — забуваємо
    if (n && (q[0].st == DL_LOAD || q[0].st == DL_SAVE) && !strcmp(q[0].path, peek)) { inetAbort = false; inetSaveTo(q[0].path, whole); if (inetStore()) { chan = C_GAME; peekHere = false; peek[0] = 0; } } else unpeek();
  }
  int cur = -1; for (int i = 0; i < n; i++) if (q[i].st == DL_LOAD || q[i].st == DL_SAVE) { cur = i; break; }
  if (cur >= 0) {                                                  // приймання — 80 % смужки, запис на диск — решта; і те, і те робить фонова задача
    if (inetSaved) q[cur].st = DL_SAVE; const float all = max<uint32_t>(1, q[cur].size), p = inetSaved ? 0.8f + 0.2f * inetSaved / all : 0.8f * inetGot / max<uint32_t>(1, inetSize ? (uint32_t)inetSize : q[cur].size); animTo(shown, max(shown, min(1.0f, p)), 0.3f);
  }
  if (chan == C_FREE && cur >= 0 && !peekHere) { q[cur].st = DL_WAIT; q[cur].t = millis(); shown = 0; }      // ніхто її не везе (канал зайняли іншим) — назад у чергу, а не вічне «Loading»
  if (chan != C_FREE) {
    const InetStatus s = inetStatus(IJ_SHOP); if (s == IS_BUSY) return; const auto was = chan; chan = C_FREE;
    if (was == C_PEEK) { peekHere = s == IS_OK && !inetAbort && whole(inetBody(IJ_SHOP), inetBodyLen(IJ_SHOP)); if (!peekHere) { inetFree(IJ_SHOP); if (cur >= 0) { q[cur].st = DL_WAIT; q[cur].t = millis(); peek[0] = 0; } } return; }      // не вийшло — мовчки: якщо гру вже просять, вона піде звичайною чергою
    if (was == C_LIST) { listReady = s == IS_OK && *inetBody(IJ_SHOP) == '!'; if (!listReady) inetFree(IJ_SHOP); return; }
    inetFree(IJ_SHOP); if (was != C_GAME || cur < 0) return;
    if (s != IS_OK) { shown = 0; char why[40]; strlcpy(why, inetError(IJ_SHOP), sizeof why); fail(cur, why, strncmp(why, "Disk", 4) && !strstr(why, "404")); return; }
    static char got[FS_PATH]; strlcpy(got, q[cur].path, sizeof got); char t[40]; snprintf(t, sizeof t, "%.24s is ready", q[cur].name); pop(cur); audioEvent(SND_SUCCESS); uiNotify(t, ICON_CHECK, 0x10FF30, [] { extern void arduboyOpen(const char*); if (strstr(got, ".hex")) arduboyOpen(got); }, 2200); return;
  }
  if (listUrl.length()) { inetAbort = false; if (inetFetch(listUrl.c_str(), IJ_SHOP)) chan = C_LIST; listUrl = String(); return; }
  for (int i = 0; i < n; i++) if (q[i].st == DL_WAIT && (int32_t)(millis() - q[i].t) >= 0) {
    if (netState() != NET_CONNECTED) { if (netState() == NET_OFF || millis() - q[i].t > 60000) fail(i, "Wi-Fi is not connected", false); return; }      // мережа зникла посередині — чекаємо, доки повернеться
    inetAbort = false; inetGot = inetSize = 0; shown = 0; inetSaveTo(q[i].path, whole); if (inetFetch(q[i].url.c_str(), IJ_SHOP)) { q[i].st = DL_LOAD; chan = C_GAME; } return;
  }
}
#endif
