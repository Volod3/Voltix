// Voltix — ІЧ-пульт, навчання і приймач
// Пульти:   /ir/*.ir (формат Flipper Zero) — вибрати файл, потім кнопку, A — відправити
// Навчання: навести пульт і натиснути кнопку → зберегти в новий або наявний файл
// Приймач:  журнал сигналів з протоколом, адресою, командою і формою сигналу
#include "../voltix.h"
#include "../system/ir.h"
#include "wiring.h"

enum IrMode : uint8_t { IRM_REMOTES, IRM_LEARN, IRM_RX };
static IrMode mode;
static bool irClosed = false;

// ── спільне ──────────────────────────────────────────────────────────────────
static void drawWave(int x, int y, int w, int h, const IrCapture& c) {
  // mark — «високо», space — «низько»; масштаб — щоб уся посилка влізла
  uint32_t total = 0;
  for (int i = 0; i < c.rawLen; i++) total += c.raw[i];
  if (!total) return;
  int px = x; bool mark = true; uint32_t acc = 0;
  for (int i = 0; i < c.rawLen && px < x + w; i++) {
    acc += c.raw[i];
    int nx = x + (int)((uint64_t)acc * w / total);
    int yy = mark ? y : y + h;
    u8g2.drawHLine(px, yy, max(1, nx - px));
    u8g2.drawVLine(nx, y, h + 1);
    px = nx; mark = !mark;
  }
}

static void drawTxAnim(int cx, int cy, uint32_t since) {
  // пульт і хвилі, що розходяться від нього
  u8g2.drawRFrame(cx - 5, cy - 2, 11, 20, 2);
  u8g2.drawBox(cx - 2, cy - 4, 5, 2);
  for (int k = 0; k < 3; k++) u8g2.drawBox(cx - 2, cy + 3 + k * 4, 5, 2);
  for (int k = 0; k < 3; k++) {
    int r = (int)((since / 6 + k * 12) % 36);
    if (since < 700 && r > 3) u8g2.drawCircle(cx, cy - 4, r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  }
}

// ═══════════════════════════ Пульти ══════════════════════════════════════════
static char files[24][FS_NAME]; static int nFiles = 0;
static UiList fileL, btnL;
static char curFile[FS_PATH] = "";
static IrSignal* sigs = nullptr; static int nSigs = 0;                       // 48 кнопок пульта; з купи, поки відкрито ІЧ
static uint32_t sentT = 0; static int sentIdx = -1;

static void scanFiles() {
  nFiles = 0;
  LittleFS.mkdir("/ir");
  File d = LittleFS.open("/ir");
  for (File f = d.openNextFile(); f && nFiles < 24; f = d.openNextFile()) {
    const char* n = f.name(); const char* s = strrchr(n, '/'); if (s) n = s + 1;
    size_t l = strlen(n);
    if (!f.isDirectory() && l > 3 && !strcasecmp(n + l - 3, ".ir")) strlcpy(files[nFiles++], n, 32);
  }
}

static void fileItem(int i, int y, bool sel, void*) {
  uiIconLive(4, y, ICON_REMOTE, sel);
  char n[FS_NAME]; strlcpy(n, files[i], sizeof n); n[strlen(n) - 3] = 0;
  u8g2.setFont(UI_FONT); uiTextRow(26, y + 11, n, 92, sel);
}

static void btnItem(int i, int y, bool sel, void*) {
  const IrSignal& s = sigs[i];
  u8g2.setFont(UI_FONT); uiTextRow(4, y + 10, s.name, 70, sel);
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* p = s.raw ? "raw" : s.protocol;
  u8g2.drawStr(120 - u8g2.getStrWidth(p), y + 9, p);
  // щойно відправлена кнопка коротко «блимає» рамкою
  if (i == sentIdx && millis() - sentT < 300) u8g2.drawRFrame(1, y, 122, 12, 3);
  (void)sel;
}

static void runRemotes() {
  if (!curFile[0]) {
    fileL.count = nFiles; fileL.top = 13; fileL.rowH = 17; fileL.visible = 3;
    uiListInput(fileL);
    if (nFiles && (keyPressed(BTN_A) || keyPressed(BTN_RIGHT))) {
      snprintf(curFile, sizeof curFile, "/ir/%s", files[fileL.idx]);
      nSigs = irLoadRemote(curFile, sigs, 48);
      btnL.idx = 0; btnL.cur = 0; btnL.scroll = 0;
      u8g2.startTransition(1); audioEvent(SND_SELECT); return;
    }
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); mode = IRM_REMOTES; irClosed = true; return; }
    u8g2.clearBuffer();
    uiHeader("IR remotes", ICON_REMOTE);
    if (!nFiles) {
      u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(30, "No remotes in /ir");
      u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(42, "Learn one or upload Flipper .ir");
    } else uiListDraw(fileL, fileItem);
    u8g2.sendBuffer();
    return;
  }
  btnL.count = nSigs; btnL.top = 13; btnL.rowH = 12; btnL.visible = 4;
  uiListInput(btnL);
  if (nSigs && keyPressed(BTN_A)) {
    irRxStop();
    setLed(120, 0, 200);
    bool ok = irSendSignal(curFile, sigs[btnL.idx]);
    setLed(0, 0, 0);
    sentT = millis(); sentIdx = btnL.idx;
    audioEvent(ok ? SND_KEY : SND_ERROR);
    if (!ok) uiToast("Unknown protocol", ICON_REMOTE);
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { curFile[0] = 0; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  u8g2.clearBuffer();
  const char* n = strrchr(curFile, '/') + 1;
  char t[32]; strlcpy(t, n, sizeof t); t[strlen(t) - 3] = 0;
  uiHeader(t, ICON_REMOTE);
  if (!nSigs) { u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(34, "No buttons in file"); }
  else uiListDraw(btnL, btnItem);
  if (millis() - sentT < 700) {
    // анімація відправки у правому куті поверх списку
    u8g2.setDrawColor(0); u8g2.drawBox(96, 13, 32, 51); u8g2.setDrawColor(1);
    u8g2.setClipWindow(96, 13, 127, 63);
    drawTxAnim(112, 42, millis() - sentT);
    u8g2.setMaxClipWindow();
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Навчання ════════════════════════════════════════
enum LState : uint8_t { L_WAIT, L_GOT, L_FILE, L_NEWFILE, L_NAME };
static LState ls;
static IrCapture cap;
static UiList pickL;
static char nameBuf[24], fileBuf[24];
static char target[FS_PATH];
static bool saveRaw = false;          // зберегти точну форму сигналу замість протоколу (надійніше для рідкісних пультів)

static void waitAnim() {
  uint32_t t = millis();
  // приймач (крапка) і хвилі, що летять до нього; усе між шапкою (y 12) і підписом (y 50)
  int cx = 70, cy = 31;
  u8g2.drawDisc(cx, cy, 3);
  u8g2.drawRFrame(cx + 6, cy - 7, 6, 14, 2);                       // корпус приймача
  for (int k = 0; k < 3; k++) {
    int r = 16 - (int)((t / 30 + k * 6) % 18);
    if (r > 5) u8g2.drawCircle(cx, cy, r, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_LOWER_LEFT);
  }
}

// Куди під'єднати приймач: A на екрані очікування
static bool irWire = false;
static bool irWiring() {
  if (!irWire) return false; int r;
#if defined(BOARD_ULTRA)
  r = modWiring(MG_IR, "A: ready");
#else
  static const uint8_t P[] = {34, 36, 5, 15}; extern uint8_t irRxPin; extern void saveSettings(); r = wiringOne("IR receiver", "TSOP / VS1838, 38 kHz, 3.3 V", "OUT", P, 4, irRxPin, "A: ready"); if (r == 2) { saveSettings(); r = 0; }
#endif
  if (r) { irWire = false; keyConsumeAll(); u8g2.startTransition(-1); } return true;
}
static void irWireAsk() { if (keyPressed(BTN_A)) { irWire = true; audioEvent(SND_SELECT); keyConsumeAll(); u8g2.startTransition(1); } }

static void pickItem(int i, int y, bool, void*) {
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  if (i == 0) { u8g2.drawStr(4, y + 10, "+ New remote"); return; }
  char n[FS_NAME]; strlcpy(n, files[i - 1], sizeof n); n[strlen(n) - 3] = 0;
  uiTextFit(4, y + 10, n, 116);
}

static void runLearn() {
  if (irWiring()) return;
  irRxStart();
  switch (ls) {
    case L_WAIT: {
      IrCapture c;
      if (irRxPoll(c)) { cap = c; ls = L_GOT; audioEvent(SND_SHUTTER); setLed(0, 120, 0); keyConsumeAll(); }
      if (keyPressed(BTN_B)) { audioEvent(SND_BACK); irRxStop(); irClosed = true; return; }
      if (ls == L_WAIT) irWireAsk();
      u8g2.clearBuffer();
      uiHeader("IR learn", ICON_REMOTE);
      waitAnim();
      u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(54, irRxNoise() > 3 ? "Noisy: check the wiring" : "Point remote, press a key");
      uiFooter("A: wiring", "B: back");
      u8g2.sendBuffer();
      return;
    }
    case L_GOT: {
      if (keyPressed(BTN_RIGHT) && cap.known) { saveRaw = !saveRaw; audioEvent(SND_KEY); }
      if (keyPressed(BTN_UP) || keyPressed(BTN_B)) { ls = L_WAIT; setLed(0, 0, 0); return; }
      if (keyPressed(BTN_A)) { scanFiles(); pickL.idx = 0; pickL.cur = 0; ls = L_FILE; setLed(0, 0, 0); return; }
      u8g2.clearBuffer();
      uiHeader("Got it!", ICON_CHECK);
      u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(2, 26, cap.protocol);
      u8g2.setFont(u8g2_font_4x6_tf);
      char b[40];
      if (cap.known) { snprintf(b, sizeof b, "addr 0x%X  cmd 0x%X", (unsigned)cap.address, (unsigned)cap.command); u8g2.drawStr(2, 34, b); }
      else { snprintf(b, sizeof b, "%u pulses", cap.rawLen); u8g2.drawStr(2, 34, b); }
      drawWave(2, 38, 124, 10, cap);
      u8g2.drawStr(2, 62, "A save  UP retry");
      { const char* m = !cap.known ? "raw" : saveRaw ? ">: raw" : ">: parsed"; u8g2.drawStr(126 - u8g2.getStrWidth(m), 62, m); }
      u8g2.sendBuffer();
      return;
    }
    case L_FILE: {
      pickL.count = nFiles + 1; pickL.top = 13; pickL.rowH = 12; pickL.visible = 4;
      uiListInput(pickL);
      if (keyPressed(BTN_B)) { ls = L_GOT; return; }
      if (keyPressed(BTN_A)) {
        if (pickL.idx == 0) { strcpy(fileBuf, "remote"); kbOpen("New remote name", fileBuf, sizeof fileBuf); ls = L_NEWFILE; }
        else { snprintf(target, sizeof target, "/ir/%s", files[pickL.idx - 1]); snprintf(nameBuf, sizeof nameBuf, "Button"); kbOpen("Button name", nameBuf, sizeof nameBuf); ls = L_NAME; }
        return;
      }
      u8g2.clearBuffer();
      uiHeader("Save to...", ICON_REMOTE);
      uiListDraw(pickL, pickItem);
      u8g2.sendBuffer();
      return;
    }
    case L_NEWFILE: {
      KbResult r = kbRun();
      if (r == KB_DONE && fileBuf[0]) { snprintf(target, sizeof target, "/ir/%s.ir", fileBuf); strcpy(nameBuf, "Power"); kbOpen("Button name", nameBuf, sizeof nameBuf); ls = L_NAME; }
      else if (r != KB_RUNNING) ls = L_FILE;
      return;
    }
    case L_NAME: {
      KbResult r = kbRun();
      if (r == KB_DONE && nameBuf[0]) {
        bool ok = irSaveCapture(target, nameBuf, cap, saveRaw);
        char b[48]; snprintf(b, sizeof b, ok ? "Saved: %s" : "Save failed", nameBuf);
        uiToast(b, ICON_REMOTE);
        audioEvent(ok ? SND_SUCCESS : SND_ERROR);
        ls = L_WAIT;             // одразу можна вчити наступну кнопку
      } else if (r != KB_RUNNING) ls = L_GOT;
      return;
    }
  }
}

// ═══════════════════════════ Приймач ═════════════════════════════════════════
static IrCapture* logC = nullptr; static int nLog = 0;
static uint32_t gotT = 0;

static void runRx() {
  if (irWiring()) return;
  irRxStart();
  IrCapture c;
  if (irRxPoll(c)) {
    memmove(&logC[1], &logC[0], sizeof(IrCapture) * 3);
    logC[0] = c; if (nLog < 4) nLog++;
    gotT = millis(); audioEvent(SND_KEY); ledFlash(0, 0, 255, 200);
  }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); irRxStop(); irClosed = true; return; }
  if (keyPressed(BTN_LEFT)) { nLog = 0; }
  if (!nLog) irWireAsk();
  u8g2.clearBuffer();
  uiHeader("IR receiver", ICON_REMOTE);
  char b[48];
  if (!nLog) {
    waitAnim();
    u8g2.setFont(u8g2_font_5x7_tf); uiCenterStr(54, "Waiting for signal");
  } else {
    drawWave(2, 14, 124, 8, logC[0]);
    for (int i = 0; i < nLog; i++) {
      const IrCapture& e = logC[i];
      int y = 31 + i * 9;
      if (i == 0 && millis() - gotT < 400) { u8g2.drawBox(0, y - 7, 128, 9); u8g2.setDrawColor(0); }
      u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(2, y, e.protocol);
      if (e.known) snprintf(b, sizeof b, "%X:%X", (unsigned)e.address, (unsigned)e.command);
      else snprintf(b, sizeof b, "%u pulses", e.rawLen);
      u8g2.drawStr(124 - u8g2.getStrWidth(b), y, b);
      u8g2.setDrawColor(1);
    }
  }
  snprintf(b, sizeof b, "noise %u/s", irRxNoise()); if (!nLog) uiFooter("A: wiring", b); else if (nLog < 4) uiFooter(b, "<: clear");
  u8g2.sendBuffer();
}

// ═════════════════════════════════════════════════════════════════════════════
void appIrOpen(int m) {
  mode = (IrMode)m; if (!sigs) sigs = (IrSignal*)calloc(48, sizeof(IrSignal)); if (!logC) logC = (IrCapture*)calloc(4, sizeof(IrCapture));
  irClosed = !sigs || !logC; if (irClosed) uiToast("Not enough memory");
  curFile[0] = 0; ls = L_WAIT; nLog = 0; saveRaw = false; irWire = false;
  scanFiles();
  fileL.idx = 0; fileL.cur = 0;
}

// false — екран закрито (повернутись у список інструментів)
bool appIrRun() {
  if (irClosed) return false;
  switch (mode) {
    case IRM_REMOTES: runRemotes(); break;
    case IRM_LEARN: runLearn(); break;
    case IRM_RX: runRx(); break;
  }
  if (irClosed) { free(sigs); sigs = nullptr; free(logC); logC = nullptr; }
  return !irClosed;
}
