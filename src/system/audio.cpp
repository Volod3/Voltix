// Voltix — звукова система (див. audio.h)
#include "audio.h"
#include "settings.h"
#include <LittleFS.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "disks.h"
#if !defined(GAMEOS_EMU)
#include <soc/gpio_struct.h>
#include <soc/gpio_sig_map.h>
#endif

// LEDC-канал буззера. Канали Arduino 0..7 — high-speed, по два на таймер.
// 6/7 ділять таймер 3, і канал 7 ніхто не займає — частота буззера ні на що не впливає.
static const uint8_t BUZ_CH = 6;
static const i2s_port_t AUX_PORT = I2S_NUM_0;
static const int AUX_BLOCK = 256;          // кадрів за один запис у DMA
static const uint32_t SYNTH_RATE = 32000;  // частота синтезу тонів на AUX

struct Note { uint16_t freq, ms; uint8_t gen, loud; };     // gen — номер «епохи»: audioStop() починає нову, і ноти старої мовчать

static QueueHandle_t q = nullptr;
static TaskHandle_t task = nullptr;
static volatile uint8_t vol = 3;
static volatile AudioOut out = AUDIO_OUT_BUZZER;
static volatile uint8_t buzPinV = 5, auxPinV = 15;
static volatile uint8_t gen = 0;
static volatile uint16_t holdFreq = 0; static volatile bool holdPluck = false; static volatile uint8_t holdSeq = 0;
static volatile bool busyFlag = false;
static volatile uint8_t level = 0;
static volatile uint16_t curFreq = 0;

// ── AUX (I2S PDM) ─────────────────────────────────────────────────────────────
static volatile bool pinsHeld = false;                    // піни EXP зараз у радіомодуля: звук мовчить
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

static volatile bool wavOn = false;
// «Обидва» на одному піні: ноти грає буззер, WAV — AUX. Вирішується щоразу наново, а не один раз при старті
static inline bool auxAllowed() { return out != AUDIO_OUT_BUZZER && !pinsHeld; }
static inline bool onePin()     { return out == AUDIO_OUT_BOTH && buzPinV == auxPinV; }
static inline bool wantAux()    { return auxAllowed() && (!onePin() || wavOn); }
static inline bool wantBuzzer() { return out != AUDIO_OUT_AUX && !(onePin() && wavOn); }

// ── Буззер ────────────────────────────────────────────────────────────────────
static bool buzAttached = false;
static uint8_t buzAttachedPin = 255;
// Пін буззера буває потрібен інструменту (стрічка, серво, GPIO, своя програма): той позичає його, а потім повертає.
// Повернути легко забути, тож перед нотою ще й дивимось, чи пін справді під'єднаний до генератора звуку.
static volatile uint64_t lent = 0;
void audioLend(uint8_t pin, bool on) {
  if (pin > 63) return;
#if HAS_PSRAM
  if (on) expPinTaken(pin);
#endif
  if (on) lent |= 1ULL << pin; else lent &= ~(1ULL << pin);
  if (pin == buzPinV) { if (on && buzAttached) { ledcWrite(BUZ_CH, 0); ledcDetachPin(pin); pinMode(pin, INPUT); } buzAttached = false; }
}
bool audioLentAny() { return lent || pinsHeld; }
bool audioPinLent() { return lent >> (buzPinV & 63) & 1; }
static bool buzRouted() {
#if defined(GAMEOS_EMU)
  return true;
#elif defined(BOARD_ULTRA)
  return GPIO.func_out_sel_cfg[buzPinV].func_sel == LEDC_LS_SIG_OUT0_IDX + BUZ_CH;
#else
  return GPIO.func_out_sel_cfg[buzPinV].func_sel == LEDC_HS_SIG_OUT0_IDX + BUZ_CH;
#endif
}
// Нота згасає, як у музичної скриньки: удар і плавний спад. Рівний писк тієї самої висоти звучить як будильник
static uint8_t envelope(uint32_t e) { return e < 12 ? 255 : 90 + (uint8_t)(165 * expf(-(float)(e - 12) / 170.0f)); }
// Пін буззера ніколи не висить у повітрі: без ноти на ньому рівний нуль, інакше транзистор ловить завади і буззер пищить сам
static bool buzReady() {
  if (pinsHeld || audioPinLent() || !wantBuzzer()) return false;
  if (buzAttached && buzAttachedPin == buzPinV && buzRouted()) return true;
  if (buzAttached && buzAttachedPin != buzPinV) { ledcDetachPin(buzAttachedPin); pinMode(buzAttachedPin, INPUT); }
  ledcSetup(BUZ_CH, 2000, 11); ledcWrite(BUZ_CH, 0); ledcAttachPin(buzPinV, BUZ_CH);
  buzAttached = true; buzAttachedPin = buzPinV; return true;
}
static uint16_t buzDuty(uint8_t amp) { static const uint8_t duty[6] = {0, 9, 22, 48, 88, 128}; return max(6, (duty[vol > 5 ? 5 : vol] << 3) * amp / 255); }
static void buzWrite(uint16_t f, uint8_t amp) {
  if (pinsHeld || audioPinLent()) return;
  if (!wantBuzzer() || vol == 0 || f == 0) {
    if (buzAttached) ledcWrite(BUZ_CH, 0);
    return;
  }
  if (!buzReady()) return;
  ledcChangeFrequency(BUZ_CH, max<uint16_t>(f, 40), 11);     // 11 біт: із 8 бітами таймер не вміє нижче 305 Гц, і низькі ноти звучали попередньою
  ledcWrite(BUZ_CH, buzDuty(amp));
}

// ── WAV ───────────────────────────────────────────────────────────────────────
static File wav;
static uint16_t wavCh = 1, wavBits = 16;
static uint32_t wavRate = 22050, wavDataLen = 0, wavDataStart = 0;
static volatile uint32_t wavPlayed = 0; // байтів даних

static bool wavOpen(const char* path, uint32_t base = 0) {
  if (wav) wav.close();
  wav = LittleFS.open(path, "r");
  if (!wav) return false;
  if (base) wav.seek(base);                 // WAV може лежати всередині іншого файлу (звук у .vxv)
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
static int16_t renderTone(uint16_t f, uint8_t amp) {
  if (f == 0) return 0;
  phase += (uint32_t)(((uint64_t)f << 32) / auxRate);
  // м'який меандр: трохи заокруглені фронти, щоб не різало вухо
  int32_t p = (int32_t)(phase >> 16) - 32768;           // пилка -32768..32767
  int32_t tri = (p < 0 ? -p : p) * 2 - 32768;            // трикутник
  int32_t sq = (phase & 0x80000000u) ? 22000 : -22000;   // меандр
  return (int16_t)((sq * 3 + tri) / 4 * amp / 255);
}

static int16_t volScale(int32_t s) {
  static const uint8_t mul[6] = {0, 16, 48, 96, 170, 255};
  return (int16_t)(s * mul[vol > 5 ? 5 : vol] / 255);
}

// ── Основна задача ────────────────────────────────────────────────────────────
static void audioTask(void*) {
  Note cur = {0, 0, 0, 255}; uint8_t seen = 0, hSeq = 0, ampWas = 0; uint32_t onset = 0, idleT = 0;
  uint32_t noteEnd = 0;
  bool noteOn = false;
  int16_t buf[AUX_BLOCK * 2];
  for (;;) {
    if (seen != gen) {                                      // зупинка: стихає лише те, що почалось до неї (нота одразу після audioStop() раніше губилась)
      seen = gen; if (cur.gen != seen) noteOn = false;
      if (wavOn) { wavOn = false; wav.close(); }
    }
    uint32_t now = millis();
    if (noteOn && (int32_t)(now - noteEnd) >= 0) noteOn = false;
    if (!noteOn) {
      TickType_t wait = (wantAux() && (wavOn || holdFreq)) ? 0 : pdMS_TO_TICKS(holdFreq ? 2 : 20);
      if (xQueueReceive(q, &cur, wait) == pdTRUE) {
        if (cur.gen != gen) continue;
        noteOn = true; onset = millis(); noteEnd = onset + cur.ms;
      }
    }
    uint16_t f = noteOn ? cur.freq : holdFreq;
    curFreq = f; if (!noteOn && hSeq != holdSeq) onset = millis(); hSeq = holdSeq;
    const bool soft = noteOn ? cur.ms >= 60 : (bool)holdPluck; uint8_t amp = soft ? envelope(millis() - onset) : 255; if (noteOn) amp = amp * cur.loud / 255;
    busyFlag = noteOn || wavOn || uxQueueMessagesWaiting(q) > 0;

    // буззер — просто частота
    static uint16_t lastBuz = 0xFFFF;
    if (auxOn && !wantAux()) { auxStop(); lastBuz = 0xFFFF; }   // пін спершу звільняє AUX, потім бере буззер
    if (f != lastBuz || (f && noteOn && cur.freq && onset == millis())) { buzWrite(f, amp); lastBuz = f; ampWas = amp; }
    else if (f && abs(amp - ampWas) > 5) { ampWas = amp; if (buzReady() && vol) ledcWrite(BUZ_CH, buzDuty(amp)); }
    else if (!f && millis() - idleT > 200) { idleT = millis(); buzReady(); }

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
          if (f) s = (s + renderTone(f, amp) / 2);
          int16_t v = volScale(s);
          buf[2 * i] = v; buf[2 * i + 1] = v;
        }
        wavPlayed += got;
        if (got <= 0 || wavPlayed >= wavDataLen) { wavOn = false; wav.close(); }
      } else {
        for (int i = 0; i < n; i++) { int16_t v = volScale(renderTone(f, amp)); buf[2*i] = v; buf[2*i+1] = v; }
      }
      if (n > 0) {
        int pk = 0;
        for (int i = 0; i < n; i += 4) { int a = abs(buf[2 * i]); if (a > pk) pk = a; }
        level = (uint8_t)min(255, pk >> 7);
        size_t wr; i2s_write(AUX_PORT, buf, n * 4, &wr, pdMS_TO_TICKS(50));
      }
    } else {
      level = f ? 120 : 0;
      if (auxOn) i2s_zero_dma_buffer(AUX_PORT);
      if (noteOn) vTaskDelay(1);
    }
  }
}

void audioBegin() {
  if (task) return;
  q = xQueueCreate(256, sizeof(Note));
  xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 3, &task, 0);
}

void audioSetVolume(uint8_t v) { vol = v > 5 ? 5 : v; }
uint8_t audioVolume() { return vol; }
void audioSetOutput(AudioOut o) {
#if HAS_PSRAM
  if (o != out && o != AUDIO_OUT_BUZZER) expPinTaken(auxPinV); if (o != out && o != AUDIO_OUT_AUX) expPinTaken(buzPinV);
#endif
  out = o;
}
AudioOut audioOutput() { return out; }
void audioSetPins(uint8_t b, uint8_t a) {
  if (buzAttached && b != buzPinV) { ledcWrite(BUZ_CH, 0); }
#if HAS_PSRAM
  if (out != AUDIO_OUT_AUX && b != buzPinV) expPinTaken(b); if (out != AUDIO_OUT_BUZZER && a != auxPinV) expPinTaken(a);
#endif
  buzPinV = b;
  if (a != auxPinV) { bool was = auxOn; if (was) auxStop(); auxPinV = a; }
}

bool isGameMode();
static bool gameMuted() { return !vs.gameSound && isGameMode(); }   // «Game sounds» у налаштуваннях

void audioTone(uint16_t f, uint16_t ms, uint8_t loud) {
#if HAS_PSRAM
  if (!q || vol == 0 || ms == 0 || (!audioMine && gameMuted())) return; if (!audioMine) audioOther();
#else
  if (!q || vol == 0 || ms == 0 || gameMuted()) return;
#endif
  Note n = {f, ms, gen, loud};
  xQueueSend(q, &n, 0);
}
void audioRest(uint16_t ms) { if (q && ms) { Note n = {0, ms, gen, 255}; xQueueSend(q, &n, 0); } }
void audioStop() { gen = gen + 1; holdFreq = 0; if (q) xQueueReset(q); }
bool audioBusy() { return busyFlag || (q && uxQueueMessagesWaiting(q)); }
void audioHold(uint16_t f, bool pluck) {
#if HAS_PSRAM
  if (f && !audioMine && vol && !gameMuted()) audioOther();
#endif
  holdPluck = pluck; holdFreq = (vol && !gameMuted() ? f : 0); if (pluck) holdSeq = holdSeq + 1; }

// ── WAV API ──────────────────────────────────────────────────────────────────
bool audioPlayWav(const char* path) {
  if (!auxAllowed()) return false;
#if HAS_PSRAM
  if (!audioMine) audioOther();
#endif
  audioStop();
  vTaskDelay(pdMS_TO_TICKS(30));   // дати задачі закрити попередній файл
  if (!wavOpen(path)) return false;
  wavOn = true;
  return true;
}
// Те саме, але з довільного місця (для перемотки відео зі звуком)
bool audioPlayWavAt(const char* path, uint32_t startMs, uint32_t base) {
  if (!auxAllowed()) return false;
#if HAS_PSRAM
  if (!audioMine) audioOther();
#endif
  audioStop();
  vTaskDelay(pdMS_TO_TICKS(30));
  if (!wavOpen(path, base)) return false;
  uint32_t fb = (wavBits / 8) * wavCh, off = (uint32_t)((uint64_t)startMs * wavRate / 1000) * fb;
  if (off >= wavDataLen) { wav.close(); return false; }
  wav.seek(wavDataStart + off); wavPlayed = off;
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
void audioPinsHold(bool on) {
#if HAS_PSRAM
  if (on) expPinTaken(255);
#endif
  if (on) { pinsHeld = true; audioStop(); delay(45); if (buzAttached) { ledcWrite(BUZ_CH, 0); ledcDetachPin(buzAttachedPin); buzAttached = false; } }
  pinsHeld = on;
}

int audioQueued() { return q ? uxQueueMessagesWaiting(q) : 0; }
