// GameOS — диктофон
// ──────────────────────────────────────────────────────────────────────────────
// Мікрофон: аналоговий модуль MAX9814 (найкраще — з автопідсиленням) або MAX4466.
//   WROOM: OUT → GPIO 36 (VP).  Ultra: OUT → U1 (GPIO 2).  Живлення 3.3 В, GND.
// Запис: 8 кГц, 8 біт, моно WAV у /rec (≈ 8 КБ/с, 1 хвилина ≈ 480 КБ).
// A — почати / зупинити запис; ↑/↓ — записи; → — відтворити (через AUX); утримати A — видалити.
#include "../voltix.h"

static const int RATE = 8000;
static volatile uint8_t ring[4096]; static volatile uint16_t rHead = 0; static uint16_t rTail = 0;
static volatile bool recOn = false;
static File recFile; static uint32_t recBytes = 0, recStart = 0;
static int32_t dc = 2048 << 8;
static uint8_t wave[100]; static int waveI = 0;   // пікові рівні останніх ~6 с
static char names[20][24]; static int nRec = 0;
static UiList listL;
static float level = 0;

static inline uint8_t toSample(int raw) {
  dc += ((raw << 8) - dc) >> 9;                       // повільно стежимо за «нулем» мікрофона
  int v = ((raw << 8) - dc) >> 6;                     // підсилення ×4
  return (uint8_t)constrain(v + 128, 0, 255);
}

#if !defined(GAMEOS_EMU)
#include <esp_timer.h>
static esp_timer_handle_t tmr = nullptr;
static void sampleCb(void*) {
  if (!recOn) return;
  uint16_t n = (rHead + 1) & 4095;
  if (n != rTail) { ring[rHead] = toSample(analogRead(PIN_MIC_DEFAULT)); rHead = n; }
}
static void samplerStart() {
  analogReadResolution(12);
  if (!tmr) { esp_timer_create_args_t a = {}; a.callback = sampleCb; a.name = "mic"; esp_timer_create(&a, &tmr); }
  esp_timer_start_periodic(tmr, 1000000 / RATE);
}
static void samplerStop() { if (tmr) esp_timer_stop(tmr); }
#else
// Емулятор: «голос» — синусоїди, що змінюються
static uint32_t emuT = 0;
static void samplerStart() { emuT = millis(); }
static void samplerStop() {}
static void emuFill() {
  uint32_t now = millis(); int n = (now - emuT) * RATE / 1000; emuT = now;
  for (int i = 0; i < n && i < 2000; i++) {
    float t = (rHead + i) / (float)RATE;
    int raw = 2048 + (int)(sinf(t * 1300) * 120 * (0.2f + 0.8f * fabsf(sinf(t * 4))));
    uint16_t nx = (rHead + 1) & 4095; if (nx == rTail) break; ring[rHead] = toSample(raw); rHead = nx;
  }
}
#endif

static void wavHeader(File& f, uint32_t data) {
  uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
                   (uint8_t)(RATE & 255),(uint8_t)(RATE >> 8),0,0,(uint8_t)(RATE & 255),(uint8_t)(RATE >> 8),0,0,1,0,8,0,'d','a','t','a',0,0,0,0};
  uint32_t riff = 36 + data;
  memcpy(h + 4, &riff, 4); memcpy(h + 40, &data, 4);
  f.seek(0); f.write(h, 44);
}

static void scan() {
  nRec = 0;
  LittleFS.mkdir("/rec");
  File d = LittleFS.open("/rec");
  for (File f = d.openNextFile(); f && nRec < 20; f = d.openNextFile()) {
    const char* n = f.name(); const char* b = strrchr(n, '/'); b = b ? b + 1 : n;
    if (strstr(b, ".wav")) strlcpy(names[nRec++], b, sizeof names[0]);
  }
}

static void startRec() {
  if (LittleFS.totalBytes() - LittleFS.usedBytes() < 64 * 1024) { uiToast("Storage full", ICON_MIC); return; }
  char p[32]; int k = 1;
  do snprintf(p, sizeof p, "/rec/rec_%02d.wav", k++); while (LittleFS.exists(p) && k < 99);
  recFile = LittleFS.open(p, "w");
  if (!recFile) { uiToast("Cannot create file", ICON_MIC); return; }
  uint8_t z[44] = {}; recFile.write(z, 44);
  recBytes = 0; recStart = millis(); rHead = rTail = 0; waveI = 0;
  audioStop();
  recOn = true; samplerStart();
  setLed(200, 0, 0);
  audioEvent(SND_SELECT);
}

static void stopRec() {
  recOn = false; samplerStop();
  wavHeader(recFile, recBytes); recFile.close();
  setLed(0, 0, 0);
  char b[32]; snprintf(b, sizeof b, "Saved, %lus", (unsigned long)(recBytes / RATE));
  uiToast(b, ICON_MIC);
  scan(); listL.idx = max(0, nRec - 1);
}

static void drain() {
#if defined(GAMEOS_EMU)
  emuFill();
#endif
  static uint8_t chunk[512];
  while (rTail != rHead) {
    int n = 0;
    while (rTail != rHead && n < 512) { chunk[n++] = ring[rTail]; rTail = (rTail + 1) & 4095; }
    recFile.write(chunk, n); recBytes += n;
    // рівень і хвиля для екрана
    int pk = 0; for (int i = 0; i < n; i++) pk = max(pk, abs(chunk[i] - 128));
    level = max(level * 0.85f, pk / 128.0f);
    wave[waveI++ % 100] = pk;
  }
}

static void recItem(int i, int y, bool, void*) {
  u8g2.setFont(UI_FONT);
  char n[24]; strlcpy(n, names[i], sizeof n); char* d = strstr(n, ".wav"); if (d) *d = 0;
  uiDrawUTF8(14, y + 9, n);
  char p[32]; snprintf(p, sizeof p, "/rec/%s", names[i]);
  File f = LittleFS.open(p, "r"); uint32_t sz = f ? f.size() : 0; if (f) f.close();
  char s[12]; snprintf(s, sizeof s, "%lus", (unsigned long)(sz > 44 ? (sz - 44) / RATE : 0));
  uiRowValue(y, 12, s, 120);
  u8g2.drawTriangle(4, y + 3, 4, y + 9, 9, y + 6);         // «▶»
}

void appRecorderRun() {
  if (navJustEntered()) { scan(); listL = UiList(); }
  if (recOn) {
    drain();
    if (keyPressed(BTN_A) || keyPressed(BTN_B)) { stopRec(); keyConsumeAll(); return; }
    uint32_t s = (millis() - recStart) / 1000;
    u8g2.clearBuffer();
    uiHeader("Recording");
    if ((millis() / 400) & 1) u8g2.drawDisc(8, 22, 4); else u8g2.drawCircle(8, 22, 4);
    u8g2.setFont(u8g2_font_helvB08_tr);
    char t[12]; snprintf(t, sizeof t, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60)); u8g2.drawStr(18, 26, t);
    u8g2.drawFrame(64, 18, 60, 7); u8g2.drawBox(66, 20, (int)(56 * constrain(level, 0.0f, 1.0f)), 3);   // рівень гучності
    // хвиля — стовпчики, що біжать справа наліво
    for (int i = 0; i < 50; i++) {                   // стовпчики через піксель, симетрично від центру
      int a = wave[(waveI + 50 + i) % 100];
      int v = (int)(sqrtf(a / 128.0f) * 10);
      u8g2.drawVLine(14 + i * 2, 42 - v, max(1, v * 2 + 1));
    }
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(62, "A / B: stop and save");
    u8g2.sendBuffer();
    return;
  }
  listL.count = nRec; listL.top = 24; listL.rowH = 12; listL.visible = 3; listL.wrap = false;
  uiListInput(listL);
  bool fired = false; float h = nRec ? uiHold(BTN_A, 800, fired) : 0; if (h > 0.25f) uiHoldShow(h, "Hold A: Delete");
  if (nRec && fired) {
    char p[32]; snprintf(p, sizeof p, "/rec/%s", names[listL.idx]); LittleFS.remove(p);
    audioEvent(SND_BACK); uiToast("Deleted", ICON_MIC); scan(); return;
  }
  if (keyTapped(BTN_A, 400)) { startRec(); return; }
  if (keyPressed(BTN_RIGHT) && nRec) {
    char p[32]; snprintf(p, sizeof p, "/rec/%s", names[listL.idx]);
    if (audioWavPlaying()) audioWavStop(); else if (!audioPlayWav(p)) uiToast("Playback needs AUX", ICON_SPEAKER);
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { if (audioWavPlaying()) audioWavStop(); audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer();
  uiHeader("Dictaphone");
  // кнопка запису: червона «крапка» в колі, що дихає
  int r = 5 + (int)((millis() / 500) % 2);
  u8g2.drawCircle(10, 17, 7); u8g2.drawDisc(10, 17, r - 2);
  u8g2.setFont(UI_FONT); uiDrawUTF8(22, 21, "A: record");
  if (audioWavPlaying()) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(90, 20, "playing"); }
  if (!nRec) { u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(42, "No recordings yet"); uiCenterStr(52, "mic: MAX9814 module"); }
  else uiListDraw(listL, recItem);
  u8g2.sendBuffer();
}
bool recorderBusy() { return recOn; }
