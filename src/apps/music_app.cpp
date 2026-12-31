// GameOS — Музика: усі пісні з /music і записи диктофона з /rec одним списком + вбудовані мелодії буззера
// Грає переглядач (viewers.cpp): ←/→ — інший трек, ↑/↓ — гучність. Свої мелодії (.rtttl) і .wav робить веб-меню.
#include "../voltix.h"
#include "../system/board.h"
bool viewerOpen(const char* p); bool viewerRun(); void viewerStop();
#if HAS_PSRAM
const char* musicNow(uint32_t* pos, uint32_t* len, bool* playing); const char* musicPath(); bool musicBack();
static bool now = false;                                      // перший рядок — пісня, що грає у фоні
#else
static const bool now = false;
#endif

static const int MAXS = 100; struct Song { char name[FS_NAME]; bool rec; };
static Song* songs = nullptr; static int nS = 0; static UiList sl; static bool inPlayer = false, inTool = false; static float spin = 0;

static void scan() {
  if (!songs) songs = (Song*)bigAlloc(MAXS * sizeof(Song)); nS = 0; if (!songs) return;
  for (int k = 0; k < 2; k++) {
    int from = nS; static bool rec; rec = k;
    if (nS < MAXS) fsList(k ? "/rec" : "/music", [](const char* b, bool dir, void*) { extern bool viewerIsMusic(const char*); if (!dir && viewerIsMusic(b) && strlen(b) < FS_NAME) { strlcpy(songs[nS].name, b, FS_NAME); songs[nS++].rec = rec; } return nS < MAXS; });
    qsort(songs + from, nS - from, sizeof(Song), [](const void* a, const void* b) { return strcasecmp(((const Song*)a)->name, ((const Song*)b)->name); });
  }
}
static void bars(int x, int y) { const float t = millis() / 1000.0f; for (int k = 0; k < 4; k++) { const int h = 3 + (int)(5 * (1 + sinf(t * (5.1f + k * 1.7f) + k * 2))); u8g2.drawBox(x + k * 4, y + 14 - h, 3, h); } }      // стовпчики еквалайзера
static void item(int i, int y, bool sel, void*) {
  u8g2.setFont(UI_FONT);
#if HAS_PSRAM
  if (now) {
    if (!i) { uint32_t pos, len; const char* t = musicNow(&pos, &len, nullptr); if (!t) return; bars(4, y); uiTextRow(26, y + 8, t, 92, sel); u8g2.drawHLine(26, y + 13, 90); u8g2.drawBox(26, y + 12, len ? (int)((uint64_t)min(pos, len) * 90 / len) : 0, 3); return; }
    i--;
  }
#endif
  if (i == 0) { u8g2.drawXBM(4, y, 16, 16, ICON_SPEAKER); uiDrawUTF8(26, y + 11, "Buzzer melodies"); return; }
  const Song& s = songs[i - 1]; char n[FS_NAME]; strlcpy(n, s.name, sizeof n); if (char* e = strrchr(n, '.')) *e = 0; bool wav = !strcasecmp(strrchr(s.name, '.'), ".wav");
  if (sel) {                                               // вибрана пісня — платівка, що крутиться
    u8g2.drawDisc(12, y + 7, 6); u8g2.setDrawColor(0); u8g2.drawDisc(12, y + 7, 2); float a = millis() / 260.0f; u8g2.drawLine(12 + (int)(cosf(a) * 3), y + 7 + (int)(sinf(a) * 3), 12 + (int)(cosf(a) * 5), y + 7 + (int)(sinf(a) * 5)); u8g2.setDrawColor(1); u8g2.drawPixel(12, y + 7);
  } else u8g2.drawXBM(4, y, 16, 16, s.rec ? ICON_MIC : ICON_MUSIC);
  uiTextRow(26, y + 11, n, 72, sel); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(wav ? "wav" : "notes"), y + 10, wav ? "wav" : "notes");
}
void appMusicRun() {
  if (navJustEntered()) {
    inPlayer = inTool = false; scan(); sl.idx = min(sl.idx, nS + now);
#if HAS_PSRAM
    if ((now = musicBack())) sl.idx = 0;                      // щось грає — курсор одразу на ньому
#endif
    sl.cur = sl.idx = min(sl.idx, nS + now);
  }
  if (inPlayer) {
    if (viewerRun()) return; inPlayer = false; u8g2.startTransition(-1);
#if HAS_PSRAM
    static bool told = false; if (musicBack() && !told) { told = true; uiToast("Plays on in background", ICON_MUSIC); }
#endif
    return;
  }
  if (inTool) { if (!hwToolRun()) { inTool = false; keyConsumeAll(); u8g2.startTransition(-1); } return; }
#if HAS_PSRAM
  if (const bool n = musicBack(); n != now) { sl.cur = sl.idx = max(0, sl.idx + (n ? 1 : -1)); now = n; }      // рядок з'явився чи зник: вибране лишається вибраним
#endif
  sl.count = nS + 1 + now; sl.top = 13; sl.rowH = 17; sl.visible = 3; uiListInput(sl);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { free(songs); songs = nullptr; nS = 0; audioEvent(SND_BACK); navBack(); return; }
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
#if HAS_PSRAM
    if (now && sl.idx == 0) { char p[FS_PATH]; strlcpy(p, musicPath(), sizeof p); if (viewerOpen(p)) { inPlayer = true; u8g2.startTransition(1); } return; }
#endif
    if (sl.idx == now) { audioEvent(SND_SELECT); hwToolStart(TOOL_MELODY); inTool = true; keyConsumeAll(); u8g2.startTransition(1); return; }
    const Song& s = songs[sl.idx - 1 - now]; char p[FS_PATH]; snprintf(p, sizeof p, "%s/%s", s.rec ? "/rec" : "/music", s.name);
    if (viewerOpen(p)) { inPlayer = true; u8g2.startTransition(1); } return;
  }
  u8g2.clearBuffer(); uiHeader("Music"); uiListDraw(sl, item);
  if (!nS) { u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(44, "Your songs live in /music"); uiCenterStr(53, "Make them in the web menu"); }
  u8g2.sendBuffer();
}
// Екран покинули ззовні (веб, USB) — звільнити звук
void musicLeave() { if (inTool) hwToolStop(); if (inPlayer) viewerStop(); inTool = inPlayer = false; }
