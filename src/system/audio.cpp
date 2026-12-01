// Voltix — звукова система (див. audio.h)
#include "audio.h"
#include <LittleFS.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// LEDC-канал буззера. Канали Arduino 0..7 — high-speed, по два на таймер.
// 6/7 ділять таймер 3, і канал 7 ніхто не займає — частота буззера ні на що не впливає.
static const uint8_t BUZ_CH = 6;
static const i2s_port_t AUX_PORT = I2S_NUM_0;
static const int AUX_BLOCK = 256;          // кадрів за один запис у DMA
static const uint32_t SYNTH_RATE = 32000;  // частота синтезу тонів на AUX

struct Note { uint16_t freq; uint16_t ms; };

static QueueHandle_t q = nullptr;
static TaskHandle_t task = nullptr;
static volatile uint8_t vol = 3;
static volatile AudioOut out = AUDIO_OUT_BUZZER;
static volatile uint8_t buzPinV = 5, auxPinV = 15;
static volatile bool stopReq = false;
static volatile uint16_t holdFreq = 0;
static volatile bool busyFlag = false;
static volatile uint8_t level = 0;
static volatile uint16_t curFreq = 0;

// ── AUX (I2S PDM) ─────────────────────────────────────────────────────────────
static bool auxOn = false;
static uint32_t auxRate = SYNTH_RATE;

static void auxStart(uint32_t rate) {
  if (auxOn && rate == auxRate) return;
  if (auxOn) { i2s_set_sample_rates(AUX_PORT, rate); auxRate = rate; return; }
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_PDM);
  cfg.sample_rate = rate;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags = 0;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = AUX_BLOCK;
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;
  if (i2s_driver_install(AUX_PORT, &cfg, 0, nullptr) != ESP_OK) return;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = I2S_PIN_NO_CHANGE;
  pins.ws_io_num = I2S_PIN_NO_CHANGE;   // такт PDM не потрібен — працює тільки дані
  pins.data_out_num = auxPinV;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  i2s_set_pin(AUX_PORT, &pins);
  auxOn = true; auxRate = rate;
}

static void auxStop() {
  if (!auxOn) return;
  i2s_zero_dma_buffer(AUX_PORT);
  i2s_driver_uninstall(AUX_PORT);
  pinMode(auxPinV, OUTPUT); digitalWrite(auxPinV, LOW);
  auxOn = false;
}

static inline bool wantAux()    { return out != AUDIO_OUT_BUZZER; }
static inline bool wantBuzzer() { return out != AUDIO_OUT_AUX; }

// ── Буззер ────────────────────────────────────────────────────────────────────
static bool buzAttached = false;
static uint8_t buzAttachedPin = 255;
static void buzWrite(uint16_t f) {
  if (!wantBuzzer() || vol == 0 || f == 0) {
    if (buzAttached) ledcWrite(BUZ_CH, 0);
    return;
  }
  if (!buzAttached || buzAttachedPin != buzPinV) {
    if (buzAttached) ledcDetachPin(buzAttachedPin);
    ledcSetup(BUZ_CH, 2000, 8);
    ledcAttachPin(buzPinV, BUZ_CH);
    buzAttached = true; buzAttachedPin = buzPinV;
  }
  static const uint8_t duty[6] = {0, 4, 14, 36, 80, 128};
  ledcChangeFrequency(BUZ_CH, f, 8);
  ledcWrite(BUZ_CH, duty[vol > 5 ? 5 : vol]);
}

// ── WAV ───────────────────────────────────────────────────────────────────────
static File wav;
static volatile bool wavOn = false;
static uint16_t wavCh = 1, wavBits = 16;
static uint32_t wavRate = 22050, wavDataLen = 0, wavDataStart = 0;
static volatile uint32_t wavPlayed = 0; // байтів даних

static bool wavOpen(const char* path) {
  if (wav) wav.close();
  wav = LittleFS.open(path, "r");
  if (!wav) return false;
  uint8_t h[12];
  if (wav.read(h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { wav.close(); return false; }
  bool fmtOk = false;
  while (wav.available() >= 8) {
    uint8_t ck[8]; wav.read(ck, 8);
    uint32_t len = ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((uint32_t)ck[7] << 24);
    if (!memcmp(ck, "fmt ", 4)) {
      uint8_t f[16]; if (len < 16 || wav.read(f, 16) != 16) break;
      uint16_t fmt = f[0] | (f[1] << 8);
      wavCh = f[2] | (f[3] << 8);
      wavRate = f[4] | (f[5] << 8) | (f[6] << 16) | ((uint32_t)f[7] << 24);
      wavBits = f[14] | (f[15] << 8);
      fmtOk = (fmt == 1) && (wavBits == 8 || wavBits == 16) && wavCh >= 1 && wavCh <= 2 &&
              wavRate >= 4000 && wavRate <= 48000;
      if (len > 16) wav.seek(wav.position() + (len - 16 + (len & 1)));
    } else if (!memcmp(ck, "data", 4)) {
      if (!fmtOk) break;
      wavDataLen = len; wavDataStart = wav.position(); wavPlayed = 0;
      return true;
    } else {
      wav.seek(wav.position() + len + (len & 1));
    }
  }
  wav.close();
  return false;
}

// ── Синтез тону для AUX ───────────────────────────────────────────────────────
static uint32_t phase = 0;
static int16_t renderTone(uint16_t f) {
  if (f == 0) return 0;
  phase += (uint32_t)(((uint64_t)f << 32) / auxRate);
  // м'який меандр: трохи заокруглені фронти, щоб не різало вухо
  int32_t p = (int32_t)(phase >> 16) - 32768;           // пилка -32768..32767
  int32_t tri = (p < 0 ? -p : p) * 2 - 32768;            // трикутник
  int32_t sq = (phase & 0x80000000u) ? 22000 : -22000;   // меандр
  return (int16_t)((sq * 3 + tri) / 4);
}

static int16_t volScale(int32_t s) {
  static const uint8_t mul[6] = {0, 16, 48, 96, 170, 255};
  return (int16_t)(s * mul[vol > 5 ? 5 : vol] / 255);
}

// ── Основна задача ────────────────────────────────────────────────────────────
static void audioTask(void*) {
  Note cur = {0, 0};
  uint32_t noteEnd = 0;
  bool noteOn = false;
  int16_t buf[AUX_BLOCK * 2];
  for (;;) {
    if (stopReq) {
      stopReq = false; xQueueReset(q); noteOn = false; holdFreq = 0;
      if (wavOn) { wavOn = false; wav.close(); }
      buzWrite(0);
    }
    uint32_t now = millis();
    if (noteOn && (int32_t)(now - noteEnd) >= 0) noteOn = false;
    if (!noteOn) {
      TickType_t wait = (wantAux() && (wavOn || holdFreq)) ? 0 : pdMS_TO_TICKS(holdFreq ? 2 : 20);
      if (xQueueReceive(q, &cur, wait) == pdTRUE) {
        noteOn = true; noteEnd = millis() + cur.ms;
      }
    }
    uint16_t f = noteOn ? cur.freq : holdFreq;
    curFreq = f;
    busyFlag = noteOn || wavOn || uxQueueMessagesWaiting(q) > 0;

    // буззер — просто частота
    static uint16_t lastBuz = 0xFFFF;
    if (f != lastBuz) { buzWrite(f); lastBuz = f; }

    if (wantAux() && (wavOn || f || noteOn)) {
      uint32_t rate = wavOn ? wavRate : SYNTH_RATE;
      auxStart(rate);
      int n = AUX_BLOCK;
      if (wavOn) {
        uint8_t raw[AUX_BLOCK * 4];
        int frameBytes = (wavBits / 8) * wavCh;
        uint32_t left = wavDataLen - wavPlayed;
        int want = min((uint32_t)(n * frameBytes), left);
        int got = wav.read(raw, want);
        n = got / frameBytes;
        for (int i = 0; i < n; i++) {
          int32_t s;
          if (wavBits == 16) {
            const uint8_t* p = raw + i * frameBytes;
            s = (int16_t)(p[0] | (p[1] << 8));
            if (wavCh == 2) s = (s + (int16_t)(p[2] | (p[3] << 8))) / 2;
          } else {
            const uint8_t* p = raw + i * frameBytes;
            s = ((int32_t)p[0] - 128) << 8;
            if (wavCh == 2) s = (s + (((int32_t)p[1] - 128) << 8)) / 2;
          }
          if (f) s = (s + renderTone(f) / 2);
          int16_t v = volScale(s);
          buf[2 * i] = v; buf[2 * i + 1] = v;
        }
        wavPlayed += got;
        if (got <= 0 || wavPlayed >= wavDataLen) { wavOn = false; wav.close(); }
      } else {
        for (int i = 0; i < n; i++) { int16_t v = volScale(renderTone(f)); buf[2*i] = v; buf[2*i+1] = v; }
      }
      if (n > 0) {
        int pk = 0;
        for (int i = 0; i < n; i += 4) { int a = abs(buf[2 * i]); if (a > pk) pk = a; }
        level = (uint8_t)min(255, pk >> 7);
        size_t wr; i2s_write(AUX_PORT, buf, n * 4, &wr, pdMS_TO_TICKS(50));
      }
    } else {
      level = f ? 120 : 0;
      if (auxOn && !wantAux()) auxStop();
      else if (auxOn) i2s_zero_dma_buffer(AUX_PORT);
      if (noteOn) vTaskDelay(1);
    }
  }
}

void audioBegin() {
  if (task) return;
  q = xQueueCreate(96, sizeof(Note));
  xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 3, &task, 0);
}

void audioSetVolume(uint8_t v) { vol = v > 5 ? 5 : v; }
uint8_t audioVolume() { return vol; }
void audioSetOutput(AudioOut o) { out = o; }
AudioOut audioOutput() { return out; }
void audioSetPins(uint8_t b, uint8_t a) {
  if (buzAttached && b != buzPinV) { ledcWrite(BUZ_CH, 0); }
  buzPinV = b;
  if (a != auxPinV) { bool was = auxOn; if (was) auxStop(); auxPinV = a; }
}

void audioTone(uint16_t f, uint16_t ms) {
  if (!q || vol == 0 || ms == 0) return;
  Note n = {f, ms};
  xQueueSend(q, &n, 0);
}
void audioRest(uint16_t ms) { if (q && ms) { Note n = {0, ms}; xQueueSend(q, &n, 0); } }
void audioStop() { stopReq = true; }
bool audioBusy() { return busyFlag || (q && uxQueueMessagesWaiting(q)); }
void audioHold(uint16_t f) { holdFreq = (vol ? f : 0); }

// ── RTTTL ────────────────────────────────────────────────────────────────────
static const uint16_t NOTE_C4[12] = {262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494};

bool audioPlayRtttl(const char* s) {
  if (!s || vol == 0) return false;
  const char* p = strchr(s, ':');
  if (!p) return false;
  p++;
  int defD = 4, defO = 6, bpm = 63;
  while (*p && *p != ':') {
    while (*p == ' ' || *p == ',') p++;
    char k = tolower(*p);
    if (k && p[1] == '=') {
      int v = atoi(p + 2);
      if (k == 'd' && v > 0) defD = v;
      else if (k == 'o' && v >= 3 && v <= 8) defO = v;
      else if (k == 'b' && v > 0) bpm = v;
      p += 2; while (isdigit((unsigned char)*p)) p++;
    } else if (*p && *p != ':') p++;
  }
  if (*p != ':') return false;
  p++;
  uint32_t whole = 60000UL * 4 / bpm;
  while (*p) {
    while (*p == ' ' || *p == ',') p++;
    if (!*p) break;
    int d = 0; while (isdigit((unsigned char)*p)) d = d * 10 + (*p++ - '0');
    if (!d) d = defD;
    char n = tolower(*p); if (!n) break; p++;
    int idx = -1;
    switch (n) { case 'c': idx = 0; break; case 'd': idx = 2; break; case 'e': idx = 4; break;
                 case 'f': idx = 5; break; case 'g': idx = 7; break; case 'a': idx = 9; break;
                 case 'b': case 'h': idx = 11; break; case 'p': idx = -1; break; default: return false; }
    if (*p == '#') { if (idx >= 0) idx++; p++; }
    uint32_t dur = whole / d;
    if (*p == '.') { dur += dur / 2; p++; }
    int o = defO; if (isdigit((unsigned char)*p)) o = *p++ - '0';
    if (*p == '.') { dur += dur / 2; p++; }
    if (idx < 0) audioRest(dur);
    else {
      if (idx == 12) { idx = 0; o++; }
      uint32_t f = NOTE_C4[idx];
      if (o > 4) f <<= (o - 4); else if (o < 4) f >>= (4 - o);
      // невелика пауза між нотами, щоб однакові ноти не зливались
      uint16_t gap = dur > 40 ? 8 : 0;
      audioTone((uint16_t)f, dur - gap);
      if (gap) audioRest(gap);
    }
  }
  return true;
}

// ── Теми ─────────────────────────────────────────────────────────────────────
static const char* const EV_KEYS[SND_EVENT_COUNT] = {
  "nav", "select", "back", "error", "success", "boot", "notify", "alarm", "on", "off", "key", "shutter"};

static const char* const DEFAULT_THEME[SND_EVENT_COUNT] = {
  "n:d=64,o=7,b=200:d",
  "s:d=32,o=7,b=200:g,32b",
  "b:d=32,o=6,b=200:g,32d",
  "e:d=16,o=4,b=160:c,16p,8c",
  "o:d=16,o=6,b=180:c,e,g,8c7",
  "v:d=16,o=5,b=140:c,e,g,c6,8p,4g6",
  "t:d=16,o=6,b=160:e,g",
  "a:d=8,o=6,b=180:c7,e,c7,e,c7,e,4p,c7,e,c7,e,c7,e",
  "1:d=32,o=6,b=200:c,g",
  "0:d=32,o=6,b=200:g,c",
  "k:d=64,o=7,b=200:a",
  "c:d=64,o=5,b=200:c6,g,c,16p",
};

static String themeEv[SND_EVENT_COUNT];
static char themeName[24] = "default";

bool audioLoadTheme(const char* name) {
  for (int i = 0; i < SND_EVENT_COUNT; i++) themeEv[i] = "";
  strlcpy(themeName, "default", sizeof(themeName));
  if (!name || !*name || !strcmp(name, "default")) return true;
  String path = String("/themes/") + name + ".thm";
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  while (f.available()) {
    String l = f.readStringUntil('\n'); l.trim();
    if (!l.length() || l[0] == '#') continue;
    int eq = l.indexOf('='); if (eq < 1) continue;
    String k = l.substring(0, eq); k.trim(); k.toLowerCase();
    String v = l.substring(eq + 1); v.trim();
    for (int i = 0; i < SND_EVENT_COUNT; i++)
      if (k == EV_KEYS[i]) themeEv[i] = v.indexOf(':') >= 0 ? v : String("x:") + v;
  }
  f.close();
  strlcpy(themeName, name, sizeof(themeName));
  return true;
}
const char* audioThemeName() { return themeName; }

int audioListThemes(char names[][24], int max) {
  int n = 0;
  if (n < max) strlcpy(names[n++], "default", 24);
  File d = LittleFS.open("/themes");
  if (!d) return n;
  for (File f = d.openNextFile(); f && n < max; f = d.openNextFile()) {
    String s = f.name();
    int sl = s.lastIndexOf('/'); if (sl >= 0) s = s.substring(sl + 1);
    if (s.endsWith(".thm")) { s.remove(s.length() - 4); strlcpy(names[n++], s.c_str(), 24); }
  }
  return n;
}

void audioEvent(SoundEvent ev) {
  if (ev >= SND_EVENT_COUNT || vol == 0) return;
  // навігація не має накопичуватись у черзі при швидкому гортанні
  if ((ev == SND_NAV || ev == SND_KEY) && uxQueueMessagesWaiting(q) > 2) return;
  const char* s = themeEv[ev].length() ? themeEv[ev].c_str() : DEFAULT_THEME[ev];
  audioPlayRtttl(s);
}

// ── WAV API ──────────────────────────────────────────────────────────────────
bool audioPlayWav(const char* path) {
  if (!wantAux()) return false;
  audioStop();
  vTaskDelay(pdMS_TO_TICKS(30));   // дати задачі закрити попередній файл
  if (!wavOpen(path)) return false;
  wavOn = true;
  return true;
}
bool audioWavPlaying() { return wavOn; }
uint32_t audioWavPosMs() {
  uint32_t bps = wavRate * wavCh * (wavBits / 8);
  return bps ? (uint32_t)((uint64_t)wavPlayed * 1000 / bps) : 0;
}
uint32_t audioWavLenMs() {
  uint32_t bps = wavRate * wavCh * (wavBits / 8);
  return bps ? (uint32_t)((uint64_t)wavDataLen * 1000 / bps) : 0;
}

uint8_t audioLevel() { return level; }
uint16_t audioCurrentFreq() { return curFreq; }
void audioWavStop() { audioStop(); }
void audioReclaimPins() { buzAttached = false; }
