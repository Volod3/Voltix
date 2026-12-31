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
static volatile uint8_t gen = 0, genSeen = 0, wavGen = 0;      // genSeen — цю зупинку звукова задача вже виконала; wavGen — епоха відкритого WAV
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
static volatile bool ear = false;                         // хтось слухає приставку з браузера: буззер і AUX мовчать, як із навушниками в гнізді
bool audioEar() { return ear; }
bool audioWavOk() { return out != AUDIO_OUT_BUZZER || ear; }
// «Обидва» на одному піні: ноти грає буззер, WAV — AUX. Вирішується щоразу наново, а не один раз при старті
static inline bool auxAllowed() { return out != AUDIO_OUT_BUZZER && !pinsHeld && !ear; }
static inline bool onePin()     { return out == AUDIO_OUT_BOTH && buzPinV == auxPinV; }
static inline bool wantAux()    { return auxAllowed() && (!onePin() || wavOn); }
static inline bool wantBuzzer() { return out != AUDIO_OUT_AUX && !(onePin() && wavOn) && !ear; }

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

static int32_t wavMono(const uint8_t* p) {              // один відлік: стерео зводиться в моно
  if (wavBits == 16) { const int32_t s = (int16_t)(p[0] | (p[1] << 8)); return wavCh == 2 ? (s + (int16_t)(p[2] | (p[3] << 8))) / 2 : s; }
  const int32_t s = ((int32_t)p[0] - 128) << 8; return wavCh == 2 ? (s + (((int32_t)p[1] - 128) << 8)) / 2 : s;
}

// ── Слухач у браузері ─────────────────────────────────────────────────────────
// Навушники під'єднують до телефона, а телефон слухає приставку. Ноти йдуть подіями (коли, яка, чи згасає) — браузер грає їх сам, без жодної
// втрати якості; WAV і звук справжньої гри Arduboy — потоком IMA ADPCM, по 4 біти на відлік. Скільки все це йде до вуха, каже браузер:
// відео на екрані приставки чекає рівно стільки ж.
struct EarNote { uint32_t ms; uint16_t f; uint8_t loud, kind; };                       // kind: 1 — згасає, 0 — рівна, 2 — потік обірвався, решту черги викинути
struct EarPack { uint32_t ms; uint16_t rate, n; int16_t pred; uint8_t idx, d[EAR_BLOCK / 2]; };
static const int EAR_NOTES = 64, EAR_PACKS = HAS_PSRAM ? 32 : 6;
struct EarBox { EarNote note[EAR_NOTES]; EarPack pack[EAR_PACKS]; volatile uint32_t nN, nP; int pred, idx, fill; };
static EarBox* box = nullptr; static volatile uint16_t earLagV = 120;
static void earNote(uint16_t f, uint8_t loud, uint8_t kind) { if (!box) return; box->note[box->nN % EAR_NOTES] = {(uint32_t)millis(), f, loud, kind}; box->nN = box->nN + 1; }
static uint8_t earCode(int s) {
  static const int16_t STEP[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
  int st = STEP[box->idx], d = s - box->pred, c = 0, v = st >> 3; if (d < 0) { c = 8; d = -d; }
  if (d >= st) { c |= 4; d -= st; v += st; } st >>= 1; if (d >= st) { c |= 2; d -= st; v += st; } st >>= 1; if (d >= st) { c |= 1; v += st; }
  const int p = box->pred + (c & 8 ? -v : v), i = box->idx + ((c & 7) < 4 ? -1 : ((c & 7) - 3) * 2); box->pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p; box->idx = i < 0 ? 0 : i > 88 ? 88 : i; return c;
}
// Відліки складаються в пакети; ms — коли на приставці мав прозвучати перший відлік пакета
static void earPcm(int s, uint32_t ms, uint16_t rate) {
  EarPack& p = box->pack[box->nP % EAR_PACKS]; int& k = box->fill;
  if (!k) { p.ms = ms; p.rate = rate; p.pred = box->pred; p.idx = box->idx; }
  const uint8_t c = earCode(s); if (k & 1) p.d[k >> 1] |= c << 4; else p.d[k >> 1] = c;
  if (++k == EAR_BLOCK) { p.n = k; k = 0; box->nP = box->nP + 1; }
}
static void earFlush() { if (box && box->fill) { box->pack[box->nP % EAR_PACKS].n = box->fill; box->fill = 0; box->nP = box->nP + 1; } }
void audioEarSet(bool on) {                              // перший слухач прийшов / останній пішов
  if (on == ear) return;
  if (on) { if (!box && !(box = (EarBox*)bigCalloc(sizeof(EarBox)))) return; ear = true; return; }
  ear = false;
}
void audioEarLag(int ms) { earLagV = ms < 0 ? 0 : ms > 1500 ? 1500 : ms; }
void audioEarStart(uint32_t& note, uint32_t& pack) { note = box ? box->nN : 0; pack = box ? box->nP : 0; }
// Чергове для слухача: [3][скільки][…ноти по 8 байтів] або [4][крок][передбачення 2][частота 2][відліків 2][мс 4][…дані]. 0 — поки нічого
size_t audioEarTake(uint32_t& note, uint32_t& pack, uint8_t* o) {
  if (!box) return 0; const uint32_t nn = box->nN, np = box->nP;
  if (nn - note > EAR_NOTES - 8) note = nn - 8; if (np - pack > (uint32_t)EAR_PACKS - 2) pack = np - 2;             // зв'язок завис надовго — старе вже ні до чого
  if (note != nn) { int k = 0; for (; note != nn && k < 32; k++, note++) memcpy(o + 2 + k * 8, &box->note[note % EAR_NOTES], 8); o[0] = 3; o[1] = k; return 2 + k * 8; }
  if (pack == np) return 0; const EarPack& p = box->pack[pack++ % EAR_PACKS];
  o[0] = 4; o[1] = p.idx; memcpy(o + 2, &p.pred, 2); memcpy(o + 4, &p.rate, 2); memcpy(o + 6, &p.n, 2); memcpy(o + 8, &p.ms, 4); memcpy(o + 12, p.d, (p.n + 1) / 2); return 12 + (p.n + 1) / 2;
}
#if HAS_PROMICRO && !defined(GAMEOS_EMU)
// Справжня гра Arduboy: чип пищить у свій пін сам. Приймач мікрофонів (PDM) читає ту лінію мільйон разів за секунду й сам робить із неї
// звичайний звук — однаково добре і для простих нот, і для музики на ШІМ.
static volatile uint8_t chipPin = 0; static const uint32_t CHIP_RATE = 16000;
void audioChip(uint8_t pin) { chipPin = pin; }
static bool chipOpen(uint8_t pin) {
  if (auxOn) auxStop(); i2s_config_t c = {}; c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM); c.sample_rate = CHIP_RATE; c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT; c.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S; c.dma_buf_count = 4; c.dma_buf_len = AUX_BLOCK; if (i2s_driver_install(AUX_PORT, &c, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t p = {}; p.mck_io_num = p.bck_io_num = p.ws_io_num = p.data_out_num = I2S_PIN_NO_CHANGE; p.data_in_num = pin; i2s_set_pin(AUX_PORT, &p); return true;
}
// Один шматок від чипа. true — приймач працює і вже почекав сам
static bool chipStep(int16_t* buf) {
  static bool open = false; static uint8_t at = 0; static float dc = 0, x1 = 0; static uint32_t t0 = 0, n = 0; static int quiet = 0, skip = 0; static float top = 0, gain = 1; const uint8_t want = ear ? chipPin : 0;
  if (open && at != want) { i2s_driver_uninstall(AUX_PORT); open = false; earFlush(); }
  if (!want) return false; if (!open) { if (!(open = chipOpen(want))) return false; at = want; dc = x1 = 0; t0 = millis(); n = 0; quiet = 0; skip = 4; top = 0; gain = 4; }
  size_t got = 0; i2s_read(AUX_PORT, buf, AUX_BLOCK * 2, &got, pdMS_TO_TICKS(40)); const int k = got / 2; if (!k) return true; int pk = 0;
  if (skip) { skip--; x1 = buf[k - 1]; dc = 0; t0 = millis(); n = 0; return true; }                      // фільтр приймача ще встановлюється — було б клацання
  for (int i = 0; i < k; i++) { const float x = buf[i]; dc = x - x1 + 0.995f * dc; x1 = x; const int v = dc * 0.5f; buf[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v; if (abs(buf[i]) > pk) pk = abs(buf[i]); }      // тиша в чипа — рівна лінія, а не середина: сталу складову прибираємо
  // Ігри грають імпульсами різної ширини, від гучних до ледь чутних: вирівнюємо, стишуючи миттєво, а підсилюючи поволі
  top = max((float)pk, top * 0.994f); const float need = constrain(20000.0f / max(top, 1.0f), 1.0f, 16.0f); gain = need < gain ? need : gain + (need - gain) * 0.02f; for (int i = 0; i < k; i++) buf[i] = buf[i] * gain;
  level = min(255, (int)(pk * gain) >> 6); quiet = pk < 60 ? quiet + 1 : 0; const uint32_t late = millis() - t0 - (uint32_t)((uint64_t)n * 1000 / CHIP_RATE); if (late > 60) { t0 = millis(); n = 0; }
  if (quiet > 12) { earFlush(); t0 = millis(); n = 0; } else for (int i = 0; i < k; i++, n++) earPcm(buf[i], t0 + (uint32_t)((uint64_t)n * 1000 / CHIP_RATE), CHIP_RATE);      // довга тиша не йде мережею
  return true;
}
#else
void audioChip(uint8_t) {}
#endif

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

// WAV для слухача: файл читається рівно в темпі звучання. earT0 — коли заграв, earFrom — з якого місця (мс)
static volatile uint32_t earT0 = 0, earFrom = 0; static volatile bool earRun = false;
static void earWav(uint8_t* raw, size_t cap) {
  const int fb = (wavBits / 8) * wavCh; static uint32_t n = 0;
  if (!earRun) { n = 0; earFrom = (uint64_t)(wavPlayed / fb) * 1000 / wavRate; earT0 = millis(); box->pred = box->idx = box->fill = 0; earRun = true; }
  for (int turn = 0; turn < 4 && wavOn && (int32_t)(millis() - earT0 - (uint32_t)((uint64_t)n * 1000 / wavRate)) >= 0; turn++) {
    const int got = wav.read(raw, min<uint32_t>(min<uint32_t>(AUX_BLOCK * fb, cap), wavDataLen - wavPlayed)); int pk = 0;
    for (int i = 0; i < got / fb; i++, n++) { const int v = wavMono(raw + i * fb); if (abs(v) > pk) pk = abs(v); earPcm(v, earT0 + (uint32_t)((uint64_t)n * 1000 / wavRate), wavRate); }
    level = min(255, pk >> 7); wavPlayed = wavPlayed + max(0, got); if (got <= 0 || wavPlayed >= wavDataLen) { earFlush(); wavOn = false; wav.close(); }
  }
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
      if (wavOn && wavGen != seen) { wavOn = false; wav.close(); if (ear) earNote(0, 0, 2); }
    }
    genSeen = seen;
    const bool ears = ear; if (!wavOn || !ears) { earRun = false; if (wavOn && !auxAllowed() && !pinsHeld) { wavOn = false; wav.close(); } }      // слухач пішов, а AUX не вибрано — грати нікому
    uint32_t now = millis();
    if (noteOn && (int32_t)(now - noteEnd) >= 0) noteOn = false;
    if (!noteOn) {
      TickType_t wait = (wantAux() && (wavOn || holdFreq)) ? 0 : pdMS_TO_TICKS(holdFreq || (ears && wavOn) ? 2 : 20);
      if (xQueueReceive(q, &cur, wait) == pdTRUE) {
        if (cur.gen != gen) continue;
        noteOn = true; onset = millis(); noteEnd = onset + cur.ms;
      }
    }
    uint16_t f = noteOn ? cur.freq : holdFreq;
    curFreq = f; if (!noteOn && hSeq != holdSeq) onset = millis(); hSeq = holdSeq;
    const bool soft = noteOn ? cur.ms >= 60 : (bool)holdPluck; uint8_t amp = soft ? envelope(millis() - onset) : 255; if (noteOn) amp = amp * cur.loud / 255;
    busyFlag = noteOn || wavOn || uxQueueMessagesWaiting(q) > 0;

    if (ears) {                                             // слухає телефон: ноти — подіями, WAV — потоком
      static uint16_t ef = 0; static uint32_t eo = 0; static uint8_t el = 0; const uint8_t loud = noteOn ? cur.loud : 255;
      if (f != ef || (f && (onset != eo || loud != el))) { earNote(f, loud, f && soft); ef = f; eo = onset; el = loud; }
      if (wavOn) earWav((uint8_t*)buf, sizeof buf);
    }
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
          int32_t s = wavMono(raw + i * frameBytes);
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
      if (!(ears && wavOn)) level = f ? 120 : 0;
      if (auxOn) i2s_zero_dma_buffer(AUX_PORT);
#if HAS_PROMICRO && !defined(GAMEOS_EMU)
      if (chipStep(buf)) continue;
#endif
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

static volatile uint16_t asked = 0;                       // скільки нот просили: рушій ігор бачить, чи гра озвучила свій старт сама
uint16_t audioAsked() { return asked; }
void audioTone(uint16_t f, uint16_t ms, uint8_t loud) {
#if HAS_PSRAM
  if (!q || (vol == 0 && !ear) || ms == 0 || (!audioMine && gameMuted())) return; if (!audioMine) audioOther();
#else
  if (!q || (vol == 0 && !ear) || ms == 0 || gameMuted()) return;
#endif
  Note n = {f, ms, gen, loud};
  xQueueSend(q, &n, 0); asked++;
}
void audioRest(uint16_t ms) { if (q && ms) { Note n = {0, ms, gen, 255}; xQueueSend(q, &n, 0); } }
void audioStop() { gen = gen + 1; holdFreq = 0; if (q) xQueueReset(q); }
bool audioBusy() { return busyFlag || (q && uxQueueMessagesWaiting(q)); }
void audioHold(uint16_t f, bool pluck) {
#if HAS_PSRAM
  if (f && !audioMine && (vol || ear) && !gameMuted()) audioOther();
#endif
  holdPluck = pluck; holdFreq = ((vol || ear) && !gameMuted() ? f : 0); if (pluck) holdSeq = holdSeq + 1; }

// ── WAV API ──────────────────────────────────────────────────────────────────
static void wavHush() { audioStop(); for (int i = 0; i < 40 && genSeen != gen; i++) vTaskDelay(pdMS_TO_TICKS(3)); }      // старий файл закриває звукова задача: чекаємо, доки вона це зробить
bool audioPlayWav(const char* path) {
  if (!auxAllowed() && !ear) return false;
#if HAS_PSRAM
  if (!audioMine) audioOther();
#endif
  wavHush(); if (!wavOpen(path)) return false;
  wavGen = gen; wavOn = true;
  return true;
}
// Те саме, але з довільного місця (для перемотки відео зі звуком)
bool audioPlayWavAt(const char* path, uint32_t startMs, uint32_t base) {
  if (!auxAllowed() && !ear) return false;
#if HAS_PSRAM
  if (!audioMine) audioOther();
#endif
  wavHush(); if (!wavOpen(path, base)) return false;
  uint32_t fb = (wavBits / 8) * wavCh, off = (uint32_t)((uint64_t)startMs * wavRate / 1000) * fb;
  if (off >= wavDataLen) { wav.close(); return false; }
  wav.seek(wavDataStart + off); wavPlayed = off;
  wavGen = gen; wavOn = true;
  return true;
}
bool audioWavPlaying() { return wavOn; }
uint32_t audioWavPosMs() {                                // слухачеві звук доходить пізніше: рахуємо те, що він чує зараз
  if (ear && wavOn) { const int32_t t = earRun ? (int32_t)(millis() - earT0) - earLagV : 0; const uint32_t bps = wavRate * wavCh * (wavBits / 8); return (earRun ? earFrom : bps ? (uint32_t)((uint64_t)wavPlayed * 1000 / bps) : 0) + max<int32_t>(0, t); }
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
