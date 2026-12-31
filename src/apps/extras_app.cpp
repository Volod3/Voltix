// GameOS — маленькі корисні програми: Нотатки, QR-коди, Кубики, Морзе
#include "../voltix.h"
#include "../system/net.h"
#include <qrcode.h>

// ═══════════════════════════ Нотатки ════════════════════════════════════════
// Список нотаток (/notes/*.txt). A — відкрити, утримати A — видалити, → — нова.
// У нотатці: ↑/↓ — гортати, A — дописати, B — назад.
static char nNames[20][FS_NAME]; static int nNotes = 0;
static UiList notesL;
static int noteOpen = -1; static String noteText; static float noteScroll = 0, noteTarget = 0;
static bool noteTyping = false; static char noteBuf[200]; static bool noteNew = false;

static void notesScan() {
  nNotes = 0; LittleFS.mkdir("/notes");
  File d = LittleFS.open("/notes");
  for (File f = d.openNextFile(); f && nNotes < 20; f = d.openNextFile()) {
    const char* n = f.name(); const char* b = strrchr(n, '/'); b = b ? b + 1 : n;
    if (strstr(b, ".txt")) strlcpy(nNames[nNotes++], b, sizeof nNames[0]);
  }
}
static String notePath(int i) { return String("/notes/") + nNames[i]; }
static void noteLoad(int i) { File f = LittleFS.open(notePath(i), "r"); noteText = ""; if (f) { while (f.available()) noteText += (char)f.read(); f.close(); } }

// текст із переносом слів (UTF-8); повертає кількість рядків
static int drawWrapped(const char* s, int x, int y0, int w, int lh, int top, int bottom) {
  char line[96] = ""; int n = 0;
  auto flush = [&]() { int y = y0 + n * lh; if (y > top && y < bottom + lh) uiDrawUTF8(x, y, line); n++; line[0] = 0; };
  const char* p = s;
  while (*p) {
    const char* w0 = p; while (*p && *p != ' ' && *p != '\n') p++;
    char word[64]; int wl = min((int)(p - w0), 63); memcpy(word, w0, wl); word[wl] = 0;
    char t[160]; snprintf(t, sizeof t, line[0] ? "%s %s" : "%s%s", line, word);
    if (line[0] && uiUTF8Width(t) > w) { flush(); strlcpy(line, word, sizeof line); } else strlcpy(line, t, sizeof line);
    if (*p == '\n') flush();
    if (*p) p++;
  }
  if (line[0]) flush();
  return n;
}

static void noteItem(int i, int y, bool sel, void*) {
  uiIconLive(4, y, ICON_TEXT, sel);
  char n[FS_NAME]; strlcpy(n, nNames[i], sizeof n); char* d = strstr(n, ".txt"); if (d) *d = 0;
  u8g2.setFont(UI_FONT); uiTextRow(26, y + 11, n, 94, sel);
}

void appNotesRun() {
  if (navJustEntered()) { notesScan(); notesL = UiList(); noteOpen = -1; noteTyping = false; }
  if (noteTyping) {
    KbResult r = kbRun();
    if (r == KB_DONE && noteBuf[0]) {
      if (noteNew) {
        char p[40]; int k = 1; do snprintf(p, sizeof p, "/notes/note_%02d.txt", k++); while (LittleFS.exists(p) && k < 99);
        File f = LittleFS.open(p, "w"); if (f) { f.print(noteBuf); f.close(); }
        notesScan(); uiToast("Note saved", ICON_TEXT);
      } else {
        File f = LittleFS.open(notePath(noteOpen), "a"); if (f) { f.print(noteText.length() ? "\n" : ""); f.print(noteBuf); f.close(); }
        noteLoad(noteOpen); uiToast("Added", ICON_TEXT);
      }
    }
    if (r != KB_RUNNING) noteTyping = false;
    return;
  }
  if (noteOpen >= 0) {
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { noteOpen = -1; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
    if (keyPressed(BTN_A)) { noteBuf[0] = 0; noteNew = false; kbOpen("Add to note", noteBuf, sizeof noteBuf, KB_SMART); noteTyping = true; return; }
    if (keyRepeat(BTN_DOWN)) noteTarget += 10;
    if (keyRepeat(BTN_UP)) noteTarget = max(0.0f, noteTarget - 10);
    animTo(noteScroll, noteTarget, 0.35f);
    u8g2.clearBuffer();
    char n[FS_NAME]; strlcpy(n, nNames[noteOpen], sizeof n); char* d = strstr(n, ".txt"); if (d) *d = 0;
    uiHeader(n);
    u8g2.setFont(UI_FONT);
    u8g2.setClipWindow(0, 12, 124, 64);
    int lines = drawWrapped(noteText.c_str(), 3, 23 - (int)noteScroll, 118, 10, 12, 64);
    u8g2.setMaxClipWindow();
    float maxS = max(0, lines * 10 - 42);
    if (noteTarget > maxS) noteTarget = maxS;
    if (lines > 5) uiScrollbar(125, 13, 50, (int)(noteScroll / 10), 5, lines);
    u8g2.sendBuffer();
    return;
  }
  notesL.count = nNotes; notesL.top = 13; notesL.rowH = 17; notesL.visible = 3;
  uiListInput(notesL);
  bool fired = false; float h = nNotes ? uiHold(BTN_A, 800, fired) : 0;
  if (h > 0.25f) uiHoldShow(h, "Hold A: Delete");
  if (fired) { LittleFS.remove(notePath(notesL.idx)); fsInvalidate(); notesScan(); uiToast("Deleted", ICON_TEXT); return; }
  if (keyTapped(BTN_A, 400) && nNotes) { noteOpen = notesL.idx; noteLoad(noteOpen); noteScroll = noteTarget = 0; u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyPressed(BTN_RIGHT) || (!nNotes && keyTapped(BTN_A, 400))) { noteBuf[0] = 0; noteNew = true; kbOpen("New note", noteBuf, sizeof noteBuf, KB_SMART); noteTyping = true; return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer();
  uiHeader("Notes");
  if (!nNotes) {
    u8g2.drawXBM(56, 16, 16, 16, ICON_TEXT);
    u8g2.setFont(UI_FONT); uiCenterStr(45, "No notes yet");
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(56, "A: write the first one");
  } else {
    uiListDraw(notesL, noteItem);
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ QR-коди ════════════════════════════════════════
// ←/→ — що показати: веб-меню, Wi-Fi приставки, свій текст, GitHub проєкту.
static int qrMode = 0; static char qrText[100] = "Hello from GameOS!"; static bool qrTyping = false;
static float qrAnim = 0;

void uiQr(const char* data, int x0, int y0, int maxPx, float reveal) {
  static uint8_t buf[300];
  // бібліотека не перевіряє місткість і пише за межі пам'яті, якщо текст не влазить —
  // тому розмір коду вибираємо наперед за таблицею (байти, рівень корекції LOW)
  static const uint8_t CAP[7] = {0, 17, 32, 53, 78, 106, 134};
  size_t len = strlen(data); int ver = 0;
  for (int v = 1; v <= 6; v++) if (len <= CAP[v] && qrcode_getBufferSize(v) <= sizeof buf) { ver = v; break; }
  if (!ver) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(x0, y0 + 20, "too long"); return; }
  static QRCode qr; static char made[136];                      // рахувати код довго (до 40 мс), тож лише коли текст змінився
  if (strcmp(made, data)) { qrcode_initText(&qr, buf, ver, ECC_LOW, data); strlcpy(made, data, sizeof made); }
  int sc = max(1, maxPx / (qr.size + 2));
  int w = (qr.size + 2) * sc;
  // світле поле (QR читається як темні модулі на світлому), з'являється «розгортанням»
  int shown = (int)ceilf(qr.size * constrain(reveal, 0.0f, 1.0f));
  u8g2.drawBox(x0, y0, w, w);
  u8g2.setDrawColor(0);
  for (int y = 0; y < shown; y++) for (int x = 0; x < qr.size; x++)
    if (qrcode_getModule(&qr, x, y)) u8g2.drawBox(x0 + (x + 1) * sc, y0 + (y + 1) * sc, sc, sc);
  u8g2.setDrawColor(1);
}

int uiQrSize(const char* data, int maxPx) {                      // сторона квадрата, який намалює uiQr
  static const uint8_t CAP[7] = {0, 17, 32, 53, 78, 106, 134}; int len = strlen(data); for (int v = 1; v <= 6; v++) if (len <= CAP[v]) { int s = 17 + 4 * v + 2; return s * max(1, maxPx / s); } return 0;
}

void appQrRun() {
  if (navJustEntered()) { qrAnim = 0; qrTyping = false; }
  if (qrTyping) { KbResult r = kbRun(); if (r != KB_RUNNING) { qrTyping = false; qrAnim = 0; } return; }
  static const char* const TITLES[5] = {"Web menu", "Join hotspot", "My text", "GameOS on GitHub", "Free coins!"};
  if (keyPressed(BTN_RIGHT)) { qrMode = (qrMode + 1) % 5; qrAnim = 0; audioEvent(SND_NAV); u8g2.startTransition(1); }
  if (keyPressed(BTN_LEFT)) { qrMode = (qrMode + 4) % 5; qrAnim = 0; audioEvent(SND_NAV); u8g2.startTransition(-1); }
  if (keyPressed(BTN_A) && qrMode == 2) { kbOpen("Text for QR", qrText, sizeof qrText); qrTyping = true; return; }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
  animTo(qrAnim, 1.0f, 0.15f);
  char data[110]; const char* l1 = ""; const char* l2 = "";
  char ip[24];
  switch (qrMode) {
    case 0:
      if (netState() == NET_CONNECTED) strlcpy(ip, netIp().c_str(), sizeof ip);
      else if (netApOn()) strlcpy(ip, netApIp().c_str(), sizeof ip); else strcpy(ip, "");
      if (ip[0]) { snprintf(data, sizeof data, "http://%s", ip); l1 = "scan with phone"; l2 = ip; }
      else { strcpy(data, "http://gameos.local"); l1 = "Wi-Fi is off!"; l2 = "turn on Wi-Fi"; }
      break;
    case 1: snprintf(data, sizeof data, "WIFI:T:%s;S:%s;P:%s;;", strlen(vs.apPass) ? "WPA" : "nopass", vs.apSsid, vs.apPass); l1 = vs.apSsid; l2 = netApOn() ? "hotspot is on" : "hotspot off"; break;
    case 2: strlcpy(data, qrText, sizeof data); l1 = "A: edit text"; l2 = ""; break;
    case 4: strcpy(data, "https://youtu.be/dQw4w9WgXcQ"); l1 = (millis() / 700) & 1 ? "scan quickly" : "show a friend"; l2 = "100% real"; break;      // той самий кліп
    default: strcpy(data, "https://github.com/Volod3/Voltix"); l1 = "source code,"; l2 = "guide, updates"; break;
  }
  u8g2.clearBuffer();
  int qw = uiQrSize(data, 64); uiQr(data, (64 - qw) / 2, (64 - qw) / 2, 64, qrAnim);            // на всю висоту: телефон зчитує здалеку
  u8g2.setFont(UI_FONT); uiDrawWrapped(68, 10, 60, 11, TITLES[qrMode], 0, 24);
  u8g2.setFont(u8g2_font_4x6_tf);
  uiTextFit(68, 33, l1, 60);
  uiTextFit(68, 41, l2, 60);
  // сторінки
  for (int i = 0; i < 5; i++) { int x = 81 + i * 7; if (i == qrMode) u8g2.drawBox(x, 52, 4, 4); else u8g2.drawFrame(x, 52, 4, 4); }
  u8g2.drawStr(83, 63, "</> more");
  u8g2.sendBuffer();
}

// ═══════════════════════════ Кубики, монетка, число ═════════════════════════
// ←/→ — режим, ↑/↓ — кількість кубиків або межа, A — кинути.
static int dMode = 0, dCount = 2, dMax = 100;
static int dVal[3] = {3, 5, 1}; static uint32_t rollT = 0; static bool rolling = false;

static void drawDie(int cx, int cy, int v, float spin) {
  int s = 22;
  int o = (int)(sinf(spin) * 2);
  u8g2.drawRFrame(cx - s / 2, cy - s / 2 + o, s, s, 4);
  static const int8_t P[7][2] = {{0, 0}, {-6, -6}, {6, 6}, {-6, 6}, {6, -6}, {-6, 0}, {6, 0}};
  static const uint8_t M[7] = {0x01, 0x06, 0x07, 0x1E, 0x1F, 0x7E, 0};   // які крапки для 1..6
  uint8_t m = M[constrain(v, 1, 6) - 1];
  for (int k = 0; k < 7; k++) if (m >> k & 1) u8g2.drawDisc(cx + P[k][0], cy + P[k][1] + o, 2);
}

void appDiceRun() {
  if (navJustEntered()) rolling = false;
  static const char* const MODES[3] = {"Dice", "Coin", "Random number"};
  if (keyPressed(BTN_RIGHT)) { dMode = (dMode + 1) % 3; audioEvent(SND_NAV); u8g2.startTransition(1); }
  if (keyPressed(BTN_LEFT)) { dMode = (dMode + 2) % 3; audioEvent(SND_NAV); u8g2.startTransition(-1); }
  if (dMode == 0 && keyPressed(BTN_UP) && dCount < 3) { dCount++; audioEvent(SND_NAV); }
  if (dMode == 0 && keyPressed(BTN_DOWN) && dCount > 1) { dCount--; audioEvent(SND_NAV); }
  if (dMode == 2 && keyRepeat(BTN_UP)) dMax = min(10000, dMax < 10 ? dMax + 1 : dMax < 100 ? dMax + 10 : dMax + 100);
  if (dMode == 2 && keyRepeat(BTN_DOWN)) dMax = max(2, dMax <= 10 ? dMax - 1 : dMax <= 100 ? dMax - 10 : dMax - 100);
  if (keyPressed(BTN_A)) { rolling = true; rollT = millis(); audioEvent(SND_SELECT); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
  uint32_t e = millis() - rollT;
  if (rolling) {
    static uint32_t tickT = 0;
    if (millis() - tickT > 70) { tickT = millis(); for (int i = 0; i < 3; i++) dVal[i] = random(1, 7); dVal[2] = dMode == 2 ? random(1, dMax + 1) : dVal[2]; if (dMode == 1) dVal[0] = random(2); audioTone(900 + random(400), 8); }
    if (e > 800) { rolling = false; audioEvent(SND_SUCCESS); ledFlash(0, 200, 255, 150); }
  }
  float spin = rolling ? e / 40.0f : 0;
  u8g2.clearBuffer();
  uiHeader(MODES[dMode]);
  if (dMode == 0) {
    int sum = 0;
    for (int i = 0; i < dCount; i++) { drawDie(64 + (i - (dCount - 1) / 2.0f) * 30, 33, dVal[i], spin + i); sum += dVal[i]; }
    u8g2.setFont(u8g2_font_4x6_tf);
    char b[24]; if (!rolling && dCount > 1) { snprintf(b, sizeof b, "sum %d", sum); uiCenterStr(54, b); }
    u8g2.drawStr(2, 63, "^v: dice"); u8g2.drawStr(126 - u8g2.getStrWidth("A: roll"), 63, "A: roll");
  } else if (dMode == 1) {
    // монетка: «обертається» — стискається по ширині
    float w = rolling ? fabsf(cosf(e / 60.0f)) : 1.0f;
    int rx = max(1, (int)(16 * w));
    u8g2.drawEllipse(64, 32, rx, 16); if (rx > 3) u8g2.drawEllipse(64, 32, rx - 2, 14);
    if (!rolling || w > 0.6f) { u8g2.setFont(u8g2_font_helvB08_tr); const char* f = dVal[0] ? "1" : "UA"; if (rx > 8) u8g2.drawStr(64 - u8g2.getStrWidth(f) / 2, 36, f); }
    u8g2.setFont(UI_FONT); if (!rolling) uiCenterStr(60, dVal[0] ? "Heads (number)" : "Tails (trident)");
  } else {
    char b[12]; snprintf(b, sizeof b, "%d", dVal[2]);
    u8g2.setFont(u8g2_font_logisoso22_tn); int bw = u8g2.getStrWidth(b);
    u8g2.drawStr(64 - bw / 2, 42 + (rolling ? (int)(sinf(spin) * 2) : 0), b);
    u8g2.setFont(u8g2_font_4x6_tf);
    char r[20]; snprintf(r, sizeof r, "from 1 to %d", dMax); uiCenterStr(53, r);
    u8g2.drawStr(2, 63, "^v: range"); u8g2.drawStr(126 - u8g2.getStrWidth("A: go"), 63, "A: go");
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Азбука Морзе ═══════════════════════════════════
// A — ввести текст; далі він «грає» звуком і світлодіодом, на екрані біжать крапки й тире.
static char morseText[40] = "SOS"; static bool morseTyping = false;
static uint32_t morseT = 0; static bool morsePlaying = false;
static const char* morseOf(char c) {
  static const char* const L[26] = {".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};
  static const char* const D[10] = {"-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----."};
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c >= 'A' && c <= 'Z') return L[c - 'A'];
  if (c >= '0' && c <= '9') return D[c - '0'];
  return "";
}
// розклад: усі елементи підряд; одиниця = 90 мс
struct MEl { uint16_t start, len; bool on; uint8_t ch; };
static MEl mel[200]; static int nMel = 0, morseTotal = 0;
static void morseBuild() {
  nMel = 0; int t = 0; const int U = 1;
  for (int i = 0; morseText[i] && nMel < 190; i++) {
    if (morseText[i] == ' ') { t += 7 * U; continue; }
    const char* m = morseOf(morseText[i]);
    for (int k = 0; m[k] && nMel < 190; k++) { int l = m[k] == '.' ? U : 3 * U; mel[nMel++] = {(uint16_t)t, (uint16_t)l, true, (uint8_t)i}; t += l + U; }
    t += 2 * U;
  }
  morseTotal = t;
}
void appMorseRun() {
  if (navJustEntered()) { morseBuild(); morsePlaying = false; morseTyping = false; }
  if (morseTyping) { KbResult r = kbRun(); if (r != KB_RUNNING) { morseTyping = false; morseBuild(); } return; }
  if (keyPressed(BTN_A)) { kbOpen("Text for Morse", morseText, sizeof morseText); morseTyping = true; morsePlaying = false; audioHold(0); setLed(0, 0, 0); return; }
  if (keyPressed(BTN_RIGHT) || keyPressed(BTN_UP)) { morsePlaying = !morsePlaying; morseT = millis(); if (!morsePlaying) { audioHold(0); setLed(0, 0, 0); } }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioHold(0); setLed(0, 0, 0); audioEvent(SND_BACK); navBack(); return; }
  const int UMS = 90;
  int pos = morsePlaying ? (int)((millis() - morseT) / UMS) : -1;
  if (morsePlaying && pos > morseTotal + 6) { morseT = millis(); pos = 0; }       // по колу
  bool on = false; int curCh = -1;
  for (int i = 0; i < nMel; i++) if (pos >= mel[i].start && pos < mel[i].start + mel[i].len) { on = true; curCh = mel[i].ch; }
  if (morsePlaying) { audioHold(on ? 700 : 0); if (on) setLed(255, 255, 255); else setLed(0, 0, 0); }
  u8g2.clearBuffer();
  uiHeader("Morse code");
  u8g2.setFont(UI_FONT);
  // текст: поточна літера підсвічена
  int x = 4;
  for (int i = 0; morseText[i] && x < 120; i++) {
    char c[2] = {morseText[i], 0};
    int w = uiUTF8Width(c);
    if (i == curCh) { u8g2.drawRBox(x - 1, 14, w + 2, 11, 2); u8g2.setDrawColor(0); }
    uiDrawUTF8(x, 23, c); u8g2.setDrawColor(1);
    x += w + 1;
  }
  // стрічка сигналу: біжить справа наліво, поточний момент — у центрі
  int base = pos < 0 ? 0 : pos;
  u8g2.drawVLine(64, 29, 16);
  for (int i = 0; i < nMel; i++) {
    int x0 = 64 + (mel[i].start - base) * 3, w = mel[i].len * 3;
    if (x0 + w < 2 || x0 > 125) continue;
    int a = max(2, x0), b = min(125, x0 + w);
    u8g2.drawBox(a, 35, b - a, 4);
  }
  if (on) u8g2.drawDisc(64, 49, 3); else u8g2.drawCircle(64, 49, 3);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 63, "A: text");
  const char* r = morsePlaying ? "> stop" : "> play";
  u8g2.drawStr(126 - u8g2.getStrWidth(r), 63, r);
  u8g2.sendBuffer();
}
