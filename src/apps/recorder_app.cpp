// GameOS — диктофон (Tools → Recorder)
// ──────────────────────────────────────────────────────────────────────────────
// Мікрофон: аналоговий модуль MAX9814 (найкраще — з автопідсиленням) або MAX4466.
//   WROOM: OUT → GPIO 36 (VP).  Ultra: OUT → EXP1 (GPIO 18).  Живлення 3.3 В, GND.
// Запис: 8 кГц, 8 біт, моно WAV у /rec. Звук обробляється й пишеться У ФАЙЛ відразу, шматками
// по 512 байт, а заголовок WAV оновлюється кожні 2 с — навіть при раптовому вимкненні запис
// не пропаде (у файлі буде все до останньої секунди).
//
// Список: перший рядок «New recording» (A — почати запис), далі записи:
//   A — слухати / зупинити,  утримати A — видалити,  B / ← — назад.
// Під час запису A або B — зупинити і зберегти.
// Слухати можна через AUX (лінійний вихід): якщо вихід звуку — лише буззер, на час прослуховування
// вмикається AUX + буззер, потім усе повертається назад.
#include "../voltix.h"
#include "../system/voice.h"
#include "../system/disks.h"
#include "../system/modpins.h"

static const int RATE = 8000;
static volatile uint8_t* ring = nullptr; static volatile uint16_t rHead = 0; static uint16_t rTail = 0;
static volatile bool recOn = false;
static File recFile; static uint32_t recBytes = 0, recStart = 0, lastFlush = 0;
static int32_t dc = 2048 << 8;
static uint8_t wave[100]; static int waveI = 0;   // пікові рівні останніх ~6 с
static char names[24][FS_NAME]; static uint32_t sizes[24]; static int nRec = 0;
static UiList listL;
static float level = 0;
static bool closed = false;
static int playIdx = -1;                           // який запис грає (в списку записів, не в загальному списку)
static bool outTweaked = false; static AudioOut outPrev = AUDIO_OUT_BUZZER;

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
  audioLend(PIN_MIC_DEFAULT, true);
  analogReadResolution(12);
  if (!tmr) { esp_timer_create_args_t a = {}; a.callback = sampleCb; a.name = "mic"; esp_timer_create(&a, &tmr); }
  esp_timer_start_periodic(tmr, 1000000 / RATE);
}
static void samplerStop() { if (tmr) esp_timer_stop(tmr); audioLend(PIN_MIC_DEFAULT, false); }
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

void wavHead(uint8_t h[44], uint32_t data) {
  static const uint8_t T[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
                   (uint8_t)(RATE & 255),(uint8_t)(RATE >> 8),0,0,(uint8_t)(RATE & 255),(uint8_t)(RATE >> 8),0,0,1,0,8,0,'d','a','t','a',0,0,0,0};
  uint32_t riff = 36 + data; memcpy(h, T, 44); memcpy(h + 4, &riff, 4); memcpy(h + 40, &data, 4);
}
static void wavHeader(File& f, uint32_t data) {
  uint8_t h[44]; wavHead(h, data);
  f.seek(0); f.write(h, 44);
  f.seek(44 + data);                                  // назад у кінець — запис триває далі
}

// ── Мікрофон для інших програм (голосовий набір) ─────────────────────────────
bool micStart() {
  if (recOn) return false;
  if (!ring) ring = (volatile uint8_t*)malloc(4096); if (!ring) return false;
  audioStop(); rHead = rTail = 0; recOn = true; samplerStart(); return true;
}
void micStop() { recOn = false; samplerStop(); }
int micRead(uint8_t* b, int n) {
#if defined(GAMEOS_EMU)
  emuFill();
#endif
  int k = 0; while (k < n && rTail != rHead) { b[k++] = ring[rTail]; rTail = (rTail + 1) & 4095; } return k;
}
bool micPresent() {
#if defined(GAMEOS_EMU)
  const char* e = getenv("EMU_MOD"); return !e || strstr(e, "mic");
#elif defined(BOARD_ULTRA)
  if (recOn) return true;
  if (expDiskOn() || modSoundAt(1)) return false;                          // EXP1 зайнятий картою пам'яті або звуком
  audioLend(PIN_MIC_DEFAULT, true); analogRead(PIN_MIC_DEFAULT); gpio_pulldown_en((gpio_num_t)PIN_MIC_DEFAULT); delay(4);
  int lo = 4095, sum = 0; for (int i = 0; i < 16; i++) { int v = analogRead(PIN_MIC_DEFAULT); lo = min(lo, v); sum += v; delayMicroseconds(200); }
  gpio_pulldown_dis((gpio_num_t)PIN_MIC_DEFAULT); audioLend(PIN_MIC_DEFAULT, false);
  return lo > 350 && sum / 16 < 3600;
#else
  return true;
#endif
}

static void scan() {
  nRec = 0;
  LittleFS.mkdir("/rec");
  File d = LittleFS.open("/rec");
  for (File f = d.openNextFile(); f && nRec < 24; f = d.openNextFile()) {
    const char* n = f.name(); const char* b = strrchr(n, '/'); b = b ? b + 1 : n;
    if (strstr(b, ".wav")) { sizes[nRec] = f.size(); strlcpy(names[nRec++], b, sizeof names[0]); }
  }
  // за назвою (rec_01, rec_02 …) — нові внизу
  for (int i = 1; i < nRec; i++)
    for (int j = i; j > 0 && strcmp(names[j], names[j - 1]) < 0; j--) {
      char t[FS_NAME]; strlcpy(t, names[j], sizeof t); strlcpy(names[j], names[j - 1], sizeof names[0]); strlcpy(names[j - 1], t, sizeof names[0]);
      uint32_t s = sizes[j]; sizes[j] = sizes[j - 1]; sizes[j - 1] = s;
    }
}

// ── Відтворення ──────────────────────────────────────────────────────────────
static void restoreOutput() {
  if (outTweaked) { audioSetOutput(outPrev); outTweaked = false; }
}
static void stopPlay() {
  if (audioWavPlaying()) audioWavStop();
  playIdx = -1;
  restoreOutput();
}
static bool startPlay(int i) {
  stopPlay();
  if (!audioWavOk()) { outPrev = audioOutput(); audioSetOutput(AUDIO_OUT_BOTH); outTweaked = true; }
  char p[FS_PATH]; snprintf(p, sizeof p, "/rec/%s", names[i]);
  if (!audioPlayWav(p)) { restoreOutput(); return false; }
  playIdx = i;
  return true;
}

// ── Запис ────────────────────────────────────────────────────────────────────
static void startRec() {
#if defined(BOARD_ULTRA)
  if (modSoundAt(1)) { uiToast("EXP1 is taken by sound\nMove it: Settings, Sound", ICON_MIC, 2600); audioEvent(SND_ERROR); return; }
#endif
  if (!micPresent()) { uiToast("No microphone on EXP1", ICON_MIC, 1800); audioEvent(SND_ERROR); return; }
  if (!ring) ring = (volatile uint8_t*)malloc(4096); if (!ring) { uiToast("Not enough memory"); return; }
  if (fsFreeCached() < 64 * 1024) { uiToast("Storage full", ICON_MIC); audioEvent(SND_ERROR); return; }
  stopPlay();
  char p[32]; int k = 1;
  do snprintf(p, sizeof p, "/rec/rec_%02d.wav", k++); while (LittleFS.exists(p) && k < 99);
  recFile = LittleFS.open(p, "w");
  if (!recFile) { uiToast("Cannot create file", ICON_MIC); audioEvent(SND_ERROR); return; }
  uint8_t z[44] = {}; recFile.write(z, 44);
  recBytes = 0; recStart = lastFlush = millis(); rHead = rTail = 0; waveI = 0; level = 0;
  memset(wave, 0, sizeof wave);
  audioStop();
  recOn = true; samplerStart();
  setLed(200, 0, 0);
  audioEvent(SND_SELECT); u8g2.startTransition(1);
}

static void stopRec(bool full = false) {
  recOn = false; samplerStop(); u8g2.startTransition(-1);
  wavHeader(recFile, recBytes); recFile.close();
  setLed(0, 0, 0);
  char b[32]; snprintf(b, sizeof b, full ? "Storage full, %lus" : "Saved, %lus", (unsigned long)(recBytes / RATE));
  uiToast(b, ICON_MIC);
  audioEvent(SND_SUCCESS);
  fsInvalidate(); scan(); listL.idx = nRec;                       // (рядок 0 — «New recording») показуємо щойно записаний
}

// Звук → файл: вичитуємо кільцевий буфер шматками і пишемо одразу
static void drain() {
#if defined(GAMEOS_EMU)
  emuFill();
#endif
  static uint8_t chunk[512];
  while (rTail != rHead) {
    int n = 0;
    while (rTail != rHead && n < 512) { chunk[n++] = ring[rTail]; rTail = (rTail + 1) & 4095; }
    recFile.write(chunk, n); recBytes += n;
    int pk = 0; for (int i = 0; i < n; i++) pk = max(pk, abs(chunk[i] - 128));   // рівень і хвиля для екрана
    level = max(level * 0.85f, pk / 128.0f);
    wave[waveI++ % 100] = pk;
  }
  if (millis() - lastFlush > 2000) { wavHeader(recFile, recBytes); recFile.flush(); lastFlush = millis(); }   // файл завжди валідний
}

// ── Список ───────────────────────────────────────────────────────────────────
static void recItem(int i, int y, bool, void*) {
  u8g2.setFont(UI_FONT);
  if (i == 0) {
    u8g2.drawDisc(8, y + 6, 3);
    uiDrawUTF8(16, y + 9, "New recording");
    return;
  }
  int k = i - 1;
  char n[FS_NAME]; strlcpy(n, names[k], sizeof n); char* d = strstr(n, ".wav"); if (d) *d = 0;
  if (playIdx == k && audioWavPlaying()) { u8g2.drawBox(4, y + 3, 2, 7); u8g2.drawBox(8, y + 3, 2, 7); }   // «пауза» — зараз грає
  else u8g2.drawTriangle(4, y + 3, 4, y + 9, 9, y + 6);                                                    // «▶»
  char s[12]; uint32_t sec = sizes[k] > 44 ? (sizes[k] - 44) / RATE : 0;
  snprintf(s, sizeof s, "%lu:%02lu", (unsigned long)(sec / 60), (unsigned long)(sec % 60));
  int left = uiRowValue(y, 12, s, 118) - 3;
  uiTextFit(14, y + 9, n, left - 14);
}

void recorderOpen() {
  scan(); listL = UiList(); closed = false; playIdx = -1; recOn = false;
}

// false — екран закрито (Tools повертається в список)
bool recorderRun() {
  if (recOn) {
    drain();
    if (fsFreeCached() < 16 * 1024) { stopRec(true); keyConsumeAll(); return true; }   // кінець місця
    if (keyPressed(BTN_A) || keyPressed(BTN_B)) { stopRec(); keyConsumeAll(); return true; }
    uint32_t s = (millis() - recStart) / 1000;
    u8g2.clearBuffer();
    uiHeader("Recording");
    if ((millis() / 400) & 1) u8g2.drawDisc(8, 22, 4); else u8g2.drawCircle(8, 22, 4);
    u8g2.setFont(u8g2_font_helvB08_tr);
    char t[12]; snprintf(t, sizeof t, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60)); u8g2.drawStr(18, 26, t);
    u8g2.drawFrame(64, 18, 60, 7); u8g2.drawBox(66, 20, (int)(56 * constrain(level, 0.0f, 1.0f)), 3);   // рівень гучності
    // хвиля — стовпчики, що біжать справа наліво
    for (int i = 0; i < 50; i++) {
      int a = wave[(waveI + 50 + i) % 100];
      int v = (int)(sqrtf(a / 128.0f) * 10);
      u8g2.drawVLine(14 + i * 2, 42 - v, max(1, v * 2 + 1));
    }
    u8g2.setFont(u8g2_font_4x6_tf);
    char f[28]; snprintf(f, sizeof f, "A/B: stop+save  %luK free", (unsigned long)(fsFreeCached() / 1024));
    uiCenterStr(62, f);
    u8g2.sendBuffer();
    return true;
  }

  // кінець відтворення — повертаємо вихід звуку
  if (playIdx >= 0 && !audioWavPlaying()) stopPlay();

  listL.count = nRec + 1; listL.top = 13; listL.rowH = 12; listL.visible = 4; listL.wrap = false;
  uiListInput(listL);
  bool onRec = listL.idx > 0;
  bool fired = false; float h = onRec ? uiHold(BTN_A, 800, fired) : 0; if (h > 0.25f) uiHoldShow(h, "Hold A: Delete");
  if (onRec && fired) {
    int k = listL.idx - 1;
    if (playIdx == k) stopPlay();
    char p[FS_PATH]; snprintf(p, sizeof p, "/rec/%s", names[k]); LittleFS.remove(p); fsInvalidate();
    audioEvent(SND_BACK); uiToast("Deleted", ICON_MIC); scan(); listL.idx = min(listL.idx, nRec);
    keyConsumeAll(); return true;
  }
  // коротке A: на «New recording» — запис, на записі — слухати / зупинити
  if (keyTapped(BTN_A, 400) || (!onRec && keyPressed(BTN_A))) {
    if (!onRec) { startRec(); return true; }
    int k = listL.idx - 1;
    if (playIdx == k && audioWavPlaying()) { stopPlay(); audioEvent(SND_BACK); }
    else if (!startPlay(k)) { uiToast("Cannot play file", ICON_SPEAKER); audioEvent(SND_ERROR); }
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) {
    if (playIdx >= 0) { stopPlay(); audioEvent(SND_BACK); keyConsumeAll(); return true; }   // перше B — тільки зупинити звук
    audioEvent(SND_BACK); closed = true; return false;
  }

  u8g2.clearBuffer();
  uiHeader("Recorder");
  uiListDraw(listL, recItem);
  if (!nRec) {                                                  // підказка, куди паяти мікрофон
    char b[40]; snprintf(b, sizeof b, HAS_PSRAM ? "mic: OUT to EXP1 (GPIO %d)" : "mic: OUT to GPIO %d", PIN_MIC_DEFAULT);
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(44, b); uiCenterStr(53, "MAX9814, power 3.3 V");
  }
  if (playIdx >= 0 && audioWavPlaying()) {                      // смужка прогресу внизу
    uint32_t len = audioWavLenMs(), pos = audioWavPosMs();
    u8g2.setDrawColor(0); u8g2.drawBox(0, 61, 128, 3); u8g2.setDrawColor(1);
    u8g2.drawHLine(0, 62, 128);
    if (len) u8g2.drawBox(0, 61, (int)((uint64_t)pos * 128 / len), 3);
  }
  u8g2.sendBuffer();
  return true;
}

bool recorderBusy() { return recOn; }
// Екран закрили ззовні (веб, USB): дописати файл і повернути вихід звуку
void recorderStop() { if (recOn) stopRec(); stopPlay(); }

// Старий вхід (режим MODE_RECORDER): диктофон тепер у Tools, але на всяк випадок це працює і так
void appRecorderRun() {
  if (navJustEntered()) recorderOpen();
  if (!recorderRun()) navBack();
}
