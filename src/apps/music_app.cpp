// GameOS — Музика: усі пісні з /music і записи диктофона з /rec одним списком + вбудовані мелодії буззера
// Грає переглядач (viewers.cpp): ←/→ — інший трек, ↑/↓ — гучність. Свої мелодії (.rtttl) і .wav робить веб-меню.
#include "../voltix.h"
#include "../system/board.h"
bool viewerOpen(const char* p); bool viewerRun(); void viewerStop();

static const int MAXS = 100; struct Song { char name[FS_NAME]; bool rec; };
static Song* songs = nullptr; static int nS = 0; static UiList sl; static bool inPlayer = false, inTool = false; static float spin = 0;

static void scan() {
  if (!songs) songs = (Song*)bigAlloc(MAXS * sizeof(Song)); nS = 0; if (!songs) return;
  for (int k = 0; k < 2; k++) {
    File d = LittleFS.open(k ? "/rec" : "/music"); if (!d || !d.isDirectory()) continue; int from = nS;
    while (nS < MAXS) {
      File f = d.openNextFile(); if (!f) break; const char* b = strrchr(f.name(), '/'); b = b ? b + 1 : f.name(); const char* e = strrchr(b, '.');
      if (f.isDirectory() || *b == '.' || !e || (strcasecmp(e, ".wav") && strcasecmp(e, ".rtttl") && strcasecmp(e, ".rtx")) || strlen(b) >= FS_NAME) continue;
      strlcpy(songs[nS].name, b, FS_NAME); songs[nS++].rec = k;
    }
    qsort(songs + from, nS - from, sizeof(Song), [](const void* a, const void* b) { return strcasecmp(((const Song*)a)->name, ((const Song*)b)->name); });
  }
}
static void item(int i, int y, bool sel, void*) {
  u8g2.setFont(UI_FONT);
  if (i == 0) { u8g2.drawXBM(3, y - 1, 16, 16, ICON_SPEAKER); uiDrawUTF8(24, y + 11, "Buzzer melodies"); return; }
  const Song& s = songs[i - 1]; char n[FS_NAME]; strlcpy(n, s.name, sizeof n); if (char* e = strrchr(n, '.')) *e = 0; bool wav = !strcasecmp(strrchr(s.name, '.'), ".wav");
  if (sel) {                                               // вибрана пісня — платівка, що крутиться
    u8g2.drawDisc(11, y + 7, 7); u8g2.setDrawColor(0); u8g2.drawDisc(11, y + 7, 2); float a = millis() / 260.0f; u8g2.drawLine(11 + (int)(cosf(a) * 4), y + 7 + (int)(sinf(a) * 4), 11 + (int)(cosf(a) * 6), y + 7 + (int)(sinf(a) * 6)); u8g2.setDrawColor(1); u8g2.drawPixel(11, y + 7);
  } else u8g2.drawXBM(3, y - 1, 16, 16, s.rec ? ICON_MIC : ICON_MUSIC);
  uiTextRow(24, y + 11, n, 74, sel); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(119 - u8g2.getStrWidth(wav ? "wav" : "notes"), y + 10, wav ? "wav" : "notes");
}
void appMusicRun() {
  if (navJustEntered()) { inPlayer = inTool = false; scan(); sl.cur = sl.idx = min(sl.idx, nS); }
  if (inPlayer) { if (!viewerRun()) { inPlayer = false; u8g2.startTransition(-1); } return; }
  if (inTool) { if (!hwToolRun()) { inTool = false; keyConsumeAll(); u8g2.startTransition(-1); } return; }
  sl.count = nS + 1; sl.top = 13; sl.rowH = 16; sl.visible = 3; uiListInput(sl);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { free(songs); songs = nullptr; nS = 0; audioEvent(SND_BACK); navBack(); return; }
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    if (sl.idx == 0) { audioEvent(SND_SELECT); hwToolStart(TOOL_MELODY); inTool = true; keyConsumeAll(); u8g2.startTransition(1); return; }
    const Song& s = songs[sl.idx - 1]; char p[FS_PATH]; snprintf(p, sizeof p, "%s/%s", s.rec ? "/rec" : "/music", s.name);
    if (viewerOpen(p)) { inPlayer = true; u8g2.startTransition(1); } return;
  }
  u8g2.clearBuffer(); uiHeader("Music"); uiListDraw(sl, item);
  if (!nS) { u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(44, "Your songs live in /music"); uiCenterStr(53, "Make them in the web menu"); }
  u8g2.sendBuffer();
}
// Екран покинули ззовні (веб, USB) — звільнити звук
void musicLeave() { if (inTool) hwToolStop(); if (inPlayer) viewerStop(); inTool = inPlayer = false; }
