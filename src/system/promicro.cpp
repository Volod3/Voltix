// GameOS Ultra — справжній Arduboy на Pro Micro (див. promicro.h)
#include "../voltix.h"
#include "promicro.h"
#include "oledtap.h"
#include "avrkernel.h"
#include "abfix.h"
#include "board.h"

#if HAS_PROMICRO && !defined(GAMEOS_EMU)
#include <Preferences.h>
#include <driver/gpio.h>
#include <driver/pcnt.h>
#include <driver/spi_slave.h>
#include <esp_heap_caps.h>
#include <soc/gpio_sig_map.h>
#include <soc/gpio_struct.h>
#include <soc/pcnt_struct.h>
#include <esp_rom_gpio.h>

static const uint32_t AVR_FLASH = 32768, AVR_PAGE = 128, AVR_EEP = 1024;
static volatile PmState state = PM_OFF;
static volatile float progress = 0;
static const char* volatile phase = "";
static char errText[40] = "";
static char gamePath[FS_PATH] = "";
static uint8_t* img = nullptr;            // образ програми (PSRAM)
static volatile bool cancel = false;

// ═══════════ ISP: програмування ATmega32U4 ═══════════════════════════════════
// Такт до 2.3 МГц через регістри GPIO: межа для 16 МГц чипа — 2.67 МГц, кожен півперіод має бути довший за 3 його такти (187 нс).
// Півперіод відлічується від справжнього фронту, тож переривання може його лише подовжити, але не вкоротити.
static const uint16_t SPD[] = {52, 64, 110, 260, 1500}; static uint8_t spdFrom = 0;      // тактів ESP32 на півперіод; spdFrom — з якої швидкості починати (сповільнюємось, коли перевірка не зійшлась)
static uint32_t halfCyc = 110, edge = 0;
static uint32_t IRAM_ATTR cmd32(uint32_t v) {               // 4 байти команди → 4 байти відповіді
  uint32_t r = 0, t = edge; const uint32_t h = halfCyc, mosi = 1u << PIN_PM_MOSI, sck = 1u << PIN_PM_SCK;
  for (int i = 0; i < 32; i++, v <<= 1) {
    if (v & 0x80000000u) GPIO.out_w1ts = mosi; else GPIO.out_w1tc = mosi;
    while (ESP.getCycleCount() - t < h) {}
    GPIO.out_w1ts = sck; t = ESP.getCycleCount();
    while (ESP.getCycleCount() - t < h) {}
    r = r << 1 | (GPIO.in >> PIN_PM_MISO & 1);
    GPIO.out_w1tc = sck; t = ESP.getCycleCount();
  }
  edge = t; return r;
}
static inline uint8_t cmd(uint8_t a, uint8_t b, uint8_t c, uint8_t d) { return cmd32((uint32_t)a << 24 | b << 16 | c << 8 | d); }
static bool ready(uint32_t ms) { for (uint32_t t = millis(); millis() - t <= ms;) { if (!(cmd(0xF0, 0, 0, 0) & 1)) return true; delayMicroseconds(30); } return false; }

static void resetLine(bool release) {
  if (release) pinMode(PIN_PM_RST, INPUT);
  else { digitalWrite(PIN_PM_RST, LOW); pinMode(PIN_PM_RST, OUTPUT); digitalWrite(PIN_PM_RST, LOW); }
}
static uint32_t signature() { uint32_t s = 0; for (uint8_t i = 0; i < 3; i++) s = s << 8 | cmd(0x30, 0, i, 0); return s; }
static bool ispBegin() {
  digitalWrite(PIN_PM_SCK, LOW); pinMode(PIN_PM_SCK, OUTPUT); digitalWrite(PIN_PM_MOSI, LOW); pinMode(PIN_PM_MOSI, OUTPUT); pinMode(PIN_PM_MISO, INPUT);
  for (uint8_t i = spdFrom, again = 1; i < sizeof SPD / sizeof *SPD; again ? again-- : i++) {      // не відповідає — ще раз, потім повільніше
    halfCyc = SPD[i];
    resetLine(true); delay(2); resetLine(false); delay(22);
    if ((cmd32(0xAC530000) >> 8 & 0xFF) != 0x53) continue;
    const uint32_t s = signature(); bool same = s && s != 0xFFFFFF; for (int k = 0; k < 6 && same; k++) same = signature() == s;      // підпис читається однаково щоразу — швидкість підходить
    if (same) return true;
  }
  return false;
}
static void ispEnd() { pinMode(PIN_PM_SCK, INPUT); pinMode(PIN_PM_MOSI, INPUT); pinMode(PIN_PM_MISO, INPUT); }   // RESET лишається притиснутим

static bool flashErase() { cmd(0xAC, 0x80, 0, 0); delay(9); return ready(200); }
// Чип повертає кожен отриманий байт (із запізненням на один), тож усе завантажене в його буфер звіряємо одразу, під час передачі.
// echoBad — щось дійшло не так: тоді сторінка не пишеться
static bool echoBad = false; static int echoLast = -1;
static void sendCheck(uint32_t c) {
  const uint32_t r = cmd32(c); if (((r ^ c >> 8) & 0xFFFFFF) || (echoLast >= 0 && (int)(r >> 24) != echoLast)) echoBad = true;
  echoLast = c & 0xFF;
}
static bool flashPage(uint32_t p, const uint8_t* d, bool echo) {
  echoBad = false; echoLast = -1;
  for (uint32_t w = 0; w < AVR_PAGE / 2; w++) if (d[w * 2] != 0xFF || d[w * 2 + 1] != 0xFF) { sendCheck(0x40000000u | w << 8 | d[w * 2]); sendCheck(0x48000000u | w << 8 | d[w * 2 + 1]); }      // порожні слова в буфері чипа і так 0xFFFF
  const uint32_t wa = p * (AVR_PAGE / 2), r = cmd32(0x30000000);      // читання підпису: перший байт відповіді — відлуння останнього завантаженого, четвертий — 0x1E
  if ((echoLast >= 0 && (int)(r >> 24) != echoLast) || (r & 0xFF) != 0x1E) echoBad = true;
  if (echo && echoBad) return true;
  echoLast = 0; sendCheck(0x4C000000u | (wa & 0xFFFF) << 8);
  delay(3);                                                  // сторінка пишеться 3.5–4.5 мс: далі питаємо, чи готово
  return ready(50);
}
static void flashRead(uint32_t p, uint8_t* d) {
  for (uint32_t w = 0; w < AVR_PAGE / 2; w++) { uint32_t wa = p * (AVR_PAGE / 2) + w; d[w * 2] = cmd(0x20, wa >> 8, wa, 0); d[w * 2 + 1] = cmd(0x28, wa >> 8, wa, 0); }
}
// Сторінка справді записалась і саме туди: її перше і останнє непорожні слова (решту вже звірено під час передачі)
static bool pageEnds(uint32_t p) {
  const uint8_t* d = img + p * AVR_PAGE; int a = 0, z = AVR_PAGE - 1; while (a < z && d[a] == 0xFF) a++; while (z > a && d[z] == 0xFF) z--;
  for (int i : {a, z}) { const uint32_t wa = p * (AVR_PAGE / 2) + i / 2; for (int h = 0; h < 2; h++) if (cmd(h ? 0x28 : 0x20, wa >> 8, wa, 0) != d[(i & ~1) + h]) return false; }
  return true;
}
static bool pageSame(uint32_t p) { uint8_t b[AVR_PAGE]; flashRead(p, b); return !memcmp(b, img + p * AVR_PAGE, AVR_PAGE); }
static void eepRead(uint8_t* d) { for (uint32_t a = 0; a < AVR_EEP; a++) d[a] = cmd(0xA0, a >> 8, a, 0); }
static bool eepWrite(const uint8_t* d) {                    // по 4 байти, лише ті, що відрізняються
  for (uint32_t a = 0; a < AVR_EEP; a += 4) {
    bool diff = false; for (int k = 0; k < 4; k++) diff |= cmd(0xA0, (a + k) >> 8, a + k, 0) != d[a + k];
    if (!diff) continue;
    for (int k = 0; k < 4; k++) cmd(0xC1, 0, k, d[a + k]);
    cmd(0xC2, a >> 8, a & 0xFC, 0); delay(4);
    if (!ready(50)) return false;
  }
  return true;
}

// ═══════════ Файли ═══════════════════════════════════════════════════════════
static int nib(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static uint32_t loadHex(const char* path) {                 // → скільки байтів займає програма (0 — помилка)
  File f = LittleFS.open(path); if (!f) { strcpy(errText, "Can't open the file"); return 0; }
  memset(img, 0xFF, AVR_FLASH);
  static char buf[1024]; static uint8_t rec[64]; int n = 0, at = 0, hi = -1; bool in = false, eof = false; uint32_t top = 0, base = 0;
  int have = 0;
  auto bad = [&](const char* t) { strlcpy(errText, t, sizeof errText); return 0u; };
  while (!eof) {
    if (at >= have) { have = f.read((uint8_t*)buf, sizeof buf); at = 0; if (have <= 0) break; }
    char c = buf[at++];
    if (c == ':') { in = true; n = 0; hi = -1; continue; }
    int v = in ? nib(c) : -1;
    if (v >= 0) { if (hi < 0) hi = v; else { if (n < (int)sizeof rec) rec[n++] = hi << 4 | v; hi = -1; } }
    else if (in) {
      in = false;
      if (n < 5 || n != rec[0] + 5) return bad("Broken .hex line");
      uint8_t sum = 0; for (int i = 0; i < n; i++) sum += rec[i]; if (sum) return bad("Broken .hex (checksum)");
      uint32_t addr = base + (rec[1] << 8 | rec[2]);
      if (rec[3] == 0) { if (addr + rec[0] > AVR_FLASH) return bad("Game is bigger than 32 KB"); memcpy(img + addr, rec + 4, rec[0]); top = max(top, addr + rec[0]); }
      else if (rec[3] == 1) eof = true;
      else if (rec[3] == 2) base = (uint32_t)(rec[4] << 8 | rec[5]) << 4;
      else if (rec[3] == 4) base = (uint32_t)(rec[4] << 8 | rec[5]) << 16;
    }
  }
  if (!top) return bad("Empty .hex file");
  abFix(img, top);
  return top;
}
// Ядро паузи: дописуємо його в кінець образу і переводимо на нього два вектори гри (див. tools/avrkernel/kernel.S)
static bool kernelOn = false;
static uint16_t vecTarget(int i) {          // куди веде вектор (адреса в словах); 0xFFFF — незнайома команда
  uint16_t op = img[i * 4] | img[i * 4 + 1] << 8, ar = img[i * 4 + 2] | img[i * 4 + 3] << 8;
  if (op == 0x940C) return ar;                                     // jmp
  if ((op & 0xF000) == 0xC000) { int16_t k = op & 0x0FFF; if (k & 0x800) k -= 0x1000; return (i * 2 + 1 + k) & 0x3FFF; }   // rjmp
  return 0xFFFF;
}
static void putJmp(uint32_t at, uint16_t words) { img[at] = 0x0C; img[at + 1] = 0x94; img[at + 2] = words; img[at + 3] = words >> 8; }
static bool addKernel(uint32_t size) {
  if (size > AVRK_BASE) return false;                              // гра займає місце ядра
  for (int i = 0; i < 43; i++) if (vecTarget(i) == 0xFFFF) return false;
  int same = 0; for (int i = 0; i < 43; i++) same += vecTarget(i) == vecTarget(1);
  if (same < 5) return false;                                      // гра сама користується INT0: не «порожній» спільний обробник
  uint16_t start = vecTarget(0);
  memcpy(img + AVRK_BASE, AVRK_CODE, sizeof AVRK_CODE);
  putJmp(AVRK_JUMP, start); putJmp(0, AVRK_RESET / 2); putJmp(4, AVRK_INT0 / 2);
  return true;
}
static void pauseLine(bool low) {
  if (low) { digitalWrite(PIN_PM_PAUSE, LOW); pinMode(PIN_PM_PAUSE, OUTPUT_OPEN_DRAIN); digitalWrite(PIN_PM_PAUSE, LOW); }
  else pinMode(PIN_PM_PAUSE, INPUT_PULLUP);
}
// Вимкнений чип: з ядром — глибокий сон (лінія паузи тримає його ще до старту гри), без ядра — утримуємо RESET
static void chipSleep() { resetLine(false); delay(2); if (kernelOn) { pauseLine(true); delay(1); resetLine(true); } else pauseLine(false); }

static uint32_t crcOf(const uint8_t* d, uint32_t n) { uint32_t c = 2166136261u; for (uint32_t i = 0; i < n; i++) c = (c ^ d[i]) * 16777619u; return c; }
static void eepPath(const char* game, char* o, size_t n) { strlcpy(o, game, n); char* d = strrchr(o, '.'); if (d) *d = 0; strlcat(o, ".eep", n); }

// Перше знайомство з цим Pro Micro: зберегти те, що в ньому вже було (гра і її прогрес)
static void backupChip() {
  phase = "Backing up old game";
  LittleFS.mkdir("/arduboy");
  File f = LittleFS.open("/arduboy/Before Voltix.hex", "w"); if (!f) return;
  uint8_t b[AVR_PAGE]; char ln[48]; bool any = false;
  for (uint32_t p = 0; p < AVR_FLASH / AVR_PAGE; p++) {
    flashRead(p, b); progress = 0.3f * p / (AVR_FLASH / AVR_PAGE);
    for (int r = 0; r < (int)AVR_PAGE; r += 16) {
      bool blank = true; for (int i = 0; i < 16; i++) blank &= b[r + i] == 0xFF;
      if (blank) continue;
      any = true; uint32_t a = p * AVR_PAGE + r; uint8_t sum = 16 + (a >> 8) + a; int k = snprintf(ln, sizeof ln, ":10%04X00", (unsigned)a);
      for (int i = 0; i < 16; i++) { sum += b[r + i]; k += snprintf(ln + k, sizeof ln - k, "%02X", b[r + i]); }
      k += snprintf(ln + k, sizeof ln - k, "%02X\n", (uint8_t)-sum); f.write((uint8_t*)ln, k);
    }
    if ((p & 7) == 7) vTaskDelay(1);
  }
  f.print(":00000001FF\n"); f.close();
  if (!any) { LittleFS.remove("/arduboy/Before Voltix.hex"); return; }
  uint8_t* e = (uint8_t*)malloc(AVR_EEP); if (!e) return;
  eepRead(e); f = LittleFS.open("/arduboy/Before Voltix.eep", "w"); if (f) { f.write(e, AVR_EEP); f.close(); } free(e);
}

// ═══════════ Прийом кадрів ═══════════════════════════════════════════════════
// Екран на Pro Micro не підключено, але гра однаково шле йому кадри по SPI. SPI-приймач із DMA пише їх у буфер, а лічильник
// імпульсів (PCNT) рахує такти SCK увесь час, навіть між записами, і будить задачу на кожному 8192-му, тобто на межі кадру.
// Коли починати запис і що з прийнятого картинка, а що команди, вирішує oledtap.h (його перевірено на потоках 317 ігор).
static const int FB = 1024;
static uint8_t frame[FB];
static SemaphoreHandle_t frameLock = nullptr, frameReady = nullptr;
static TaskHandle_t snoopTask = nullptr;
static volatile bool snoopOn = false, snoopIdle = true;
static volatile uint8_t fps = 0; static uint32_t frames = 0;

static volatile uint32_t wraps = 0, edgeAt = 0; static volatile uint8_t goAtEdge = 0;      // goAtEdge: 1 — почати запис рівно на межі, 2 — почато точно, 3 — невідомо, з якого біта
static inline uint32_t IRAM_ATTR sckNow() { return PCNT.cnt_unit[0].pulse_cnt_un & 0xFFFF; }
static inline void IRAM_ATTR csLine(bool hi) { if (hi) GPIO.out1_w1ts.val = 1u << (PIN_PM_CS - 32); else GPIO.out1_w1tc.val = 1u << (PIN_PM_CS - 32); }
static void IRAM_ATTR onFull(void*) {
  wraps = wraps + 1;
  if (goAtEdge == 1) { const uint32_t a = sckNow(); csLine(false); const uint32_t b = sckNow(); edgeAt = wraps * 8192 + a; goAtEdge = a == b ? 2 : 3; }
  BaseType_t w = pdFALSE; if (snoopTask) vTaskNotifyGiveFromISR(snoopTask, &w); if (w) portYIELD_FROM_ISR();
}

struct TapHw {
  uint8_t* rx = nullptr; spi_slave_transaction_t t = {}; bool armed = false; uint32_t fpsT = 0, fpsN = 0;
  bool on() { return snoopOn; }
  uint32_t us() { return micros(); }
  uint32_t pos() {                                           // тактів SCK від останнього обнулення
    for (;;) { const uint32_t w = wraps, c = sckNow(); const bool late = (PCNT.int_raw.val & 1) && c < 4096; if (w == wraps) return (w + late) * 8192 + c; }      // late — лічильник уже перескочив, а переривання ще не встигло
  }
  void zero() { pcnt_counter_pause(PCNT_UNIT_0); pcnt_counter_clear(PCNT_UNIT_0); wraps = 0; ulTaskNotifyTake(pdTRUE, 0); pcnt_counter_resume(PCNT_UNIT_0); }
  void arm();
  void start() { csLine(false); }
  int stop(uint32_t& at) {
    csLine(true); at = pos(); spi_slave_transaction_t* r = nullptr;
    if (spi_slave_get_trans_result(SPI2_HOST, &r, pdMS_TO_TICKS(50)) != ESP_OK) return 0;      // запис лишається заряджений
    armed = false; return min<int>(r->trans_len, t.length);
  }
  bool edge(int ms) {
    const uint32_t m = millis(); if (m - fpsT >= 1000) { fps = min<uint32_t>(fpsN, 255); fpsN = 0; fpsT = m; }
    return ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms));
  }
  uint32_t startAtEdge() {
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED; uint32_t was = pos(), at = millis(); goAtEdge = 1;
    while (goAtEdge == 1) {
      edge(1); const uint32_t p = pos(); if (p != was) { was = p; at = millis(); }
      if (goAtEdge == 1 && (!snoopOn || millis() - at > 2)) { portENTER_CRITICAL(&mux); const bool off = goAtEdge == 1; if (off) goAtEdge = 0; portEXIT_CRITICAL(&mux); if (off) return ~0u; }      // потік затих
    }
    const bool ok = goAtEdge == 2; goAtEdge = 0; if (ok) return edgeAt; uint32_t x; stop(x); arm(); return ~0u;
  }
  void frame();
};
static TapHw tapHw; static OledStream* oled = nullptr; static OledTap<TapHw>* tap = nullptr;
void TapHw::arm() { if (armed) return; t = {}; t.length = OledTap<TapHw>::RXN * 8; t.rx_buffer = rx; csLine(true); armed = spi_slave_queue_trans(SPI2_HOST, &t, pdMS_TO_TICKS(20)) == ESP_OK; if (!armed) vTaskDelay(1); }
void TapHw::frame() { xSemaphoreTake(frameLock, portMAX_DELAY); oled->show(::frame); xSemaphoreGive(frameLock); xSemaphoreGive(frameReady); frames++; fpsN++; }

static bool snoopInit() {
  static bool done = false; if (done) return true;
  const int n = OledTap<TapHw>::RXN;
  if (!tapHw.rx) tapHw.rx = (uint8_t*)heap_caps_calloc(1, n + 8, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!oled) { oled = (OledStream*)heap_caps_calloc(1, sizeof(OledStream), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); if (oled) oled->reset(); }
  if (!tapHw.rx || !oled) return false;
  if (!tap) tap = new OledTap<TapHw>(tapHw, *oled);
  if (!frameLock) { frameLock = xSemaphoreCreateMutex(); frameReady = xSemaphoreCreateBinary(); }
  spi_bus_config_t bus = {}; bus.mosi_io_num = PIN_PM_MOSI; bus.miso_io_num = -1; bus.sclk_io_num = PIN_PM_SCK; bus.quadwp_io_num = -1; bus.quadhd_io_num = -1; bus.max_transfer_sz = n;
  spi_slave_interface_config_t sl = {}; sl.mode = 0; sl.spics_io_num = PIN_PM_CS; sl.queue_size = 1;
  if (spi_slave_initialize(SPI2_HOST, &bus, &sl, SPI_DMA_CH_AUTO) != ESP_OK) return false;
  gpio_set_direction((gpio_num_t)PIN_PM_CS, GPIO_MODE_INPUT_OUTPUT); csLine(true);
  pcnt_config_t pc = {}; pc.pulse_gpio_num = PIN_PM_SCK; pc.ctrl_gpio_num = PCNT_PIN_NOT_USED; pc.lctrl_mode = PCNT_MODE_KEEP; pc.hctrl_mode = PCNT_MODE_KEEP;
  pc.pos_mode = PCNT_COUNT_INC; pc.neg_mode = PCNT_COUNT_DIS; pc.counter_h_lim = FB * 8; pc.counter_l_lim = -1; pc.unit = PCNT_UNIT_0; pc.channel = PCNT_CHANNEL_0;
  if (pcnt_unit_config(&pc) != ESP_OK) return false;
  gpio_set_pull_mode((gpio_num_t)PIN_PM_SCK, GPIO_PULLDOWN_ONLY);
  pcnt_filter_disable(PCNT_UNIT_0); pcnt_event_enable(PCNT_UNIT_0, PCNT_EVT_H_LIM);
  pcnt_isr_service_install(0); pcnt_isr_handler_add(PCNT_UNIT_0, onFull, nullptr); pcnt_counter_pause(PCNT_UNIT_0); pcnt_counter_clear(PCNT_UNIT_0); pcnt_counter_resume(PCNT_UNIT_0);
  done = true; return true;
}

static void snoopLoop(void*) {
  for (;;) {
    if (!snoopOn) { snoopIdle = true; fps = 0; vTaskDelay(pdMS_TO_TICKS(5)); continue; }
    snoopIdle = false; tap->pass();
  }
}
// fresh — гра починається з початку: екран порожній, рахунок із нуля. Після паузи рахунок триває, бо гра могла заснути посеред кадру
static void snoopStart(bool fresh) {
  if (!snoopInit()) return;
  // ISP щойно керував цими пінами як виходами — повертаємо їх приймачу
  gpio_set_direction((gpio_num_t)PIN_PM_SCK, GPIO_MODE_INPUT); gpio_set_direction((gpio_num_t)PIN_PM_MOSI, GPIO_MODE_INPUT);
  esp_rom_gpio_connect_in_signal(PIN_PM_SCK, FSPICLK_IN_IDX, false); esp_rom_gpio_connect_in_signal(PIN_PM_MOSI, FSPID_IN_IDX, false);
  esp_rom_gpio_connect_in_signal(PIN_PM_SCK, PCNT_SIG_CH0_IN0_IDX, false);
  gpio_set_pull_mode((gpio_num_t)PIN_PM_SCK, GPIO_PULLDOWN_ONLY);
  if (!snoopTask) xTaskCreatePinnedToCore(snoopLoop, "snoop", 4096, nullptr, 7, &snoopTask, 0);
  if (fresh) { oled->reset(); tapHw.zero(); tap->end = tap->seen = 0; tap->endless = false; }
  xSemaphoreTake(frameReady, 0); snoopOn = true;
}
static void snoopStop() { snoopOn = false; for (int i = 0; i < 60 && !snoopIdle; i++) delay(2); }

// ── Звук гри: пін SOUND напряму з'єднується з буззером усередині ESP32, процесор не бере участі ──
// Коли звук слухає телефон, буззер мовчить, а лінію слухає звукова задача (audioChip()).
static bool routed = false, routedEar = false;
static void soundRoute(bool on) {
  const bool e = audioEar(); routed = on; routedEar = e; audioChip(on && e ? PIN_PM_SOUND : 0);
  if (on && buzVol > 0 && !e) {
    audioLend(buzPin, true); esp_rom_gpio_connect_in_signal(PIN_PM_SOUND, SIG_IN_FUNC208_IDX, false);
    pinMode(buzPin, OUTPUT); esp_rom_gpio_connect_out_signal(buzPin, SIG_IN_FUNC208_IDX, false, false);
  } else { pinMode(buzPin, OUTPUT); digitalWrite(buzPin, LOW); audioLend(buzPin, false); }
}

void pmSoundSync() { if (routed && routedEar != audioEar()) soundRoute(true); }      // слухач прийшов або пішов посеред гри

// ═══════════ Запуск і зупинка ════════════════════════════════════════════════
static uint16_t tm[5];                                      // останній запуск: читання файлу, пробудження чипа, запис, перевірка, збереження — мс
static void saveEep(const char* game) {                     // Pro Micro уже в режимі ISP; game — чий прогрес лежить у чипі
  uint8_t* e = (uint8_t*)malloc(AVR_EEP * 2); if (!e) return;
  eepRead(e); char p[FS_PATH]; eepPath(game, p, sizeof p);
  size_t n = 0; File f = LittleFS.open(p); if (f) { n = f.read(e + AVR_EEP, AVR_EEP); f.close(); }
  if (n != AVR_EEP || memcmp(e, e + AVR_EEP, AVR_EEP)) { f = LittleFS.open(p, "w"); if (f) { f.write(e, AVR_EEP); f.close(); } }
  free(e);
  Preferences pr; pr.begin("pm", false); if (pr.getBool("run", false)) pr.putBool("run", false); pr.end();
}

static bool prepare() {
  Preferences pr; uint32_t t0 = millis(); auto lap = [&](int i) { const uint32_t n = millis(); tm[i] = n - t0; t0 = n; }; memset(tm, 0, sizeof tm);
  phase = "Reading game"; progress = 0;
  uint32_t size = loadHex(gamePath); if (!size) return false;
  bool kern = addKernel(size); kernelOn = false;
  uint32_t crc = crcOf(img, AVR_FLASH), pages = AVR_FLASH / AVR_PAGE, used = 0;
  auto blank = [&](uint32_t p) { const uint32_t* w = (const uint32_t*)(img + p * AVR_PAGE); for (uint32_t i = 0; i < AVR_PAGE / 4; i++) if (w[i] != 0xFFFFFFFFu) return false; return true; };
  for (uint32_t p = 0; p < pages; p++) used += !blank(p);
  lap(0); phase = "Waking Pro Micro"; progress = 0.03f;
  if (!ispBegin()) { strcpy(errText, "Pro Micro doesn't answer"); return false; }
  uint32_t sig = signature();
  if (sig != 0x1E9587) { snprintf(errText, sizeof errText, "Wrong chip: %06X", (unsigned)sig); return false; }
  pr.begin("pm", true); uint32_t known = pr.getUInt("crc", 0); String was = pr.getString("path", ""); const bool left = pr.getBool("run", false); pr.end();
  // приставку вимкнули посеред іншої гри: її прогрес досі лише в чипі — спершу зберегти
  if (left && known > 1 && was.length() && was != gamePath && LittleFS.exists(was)) saveEep(was.c_str());
  // та сама гра вже всередині? Звіряємо кожну восьму сторінку — 0.05 с замість запису
  bool same = known == crc;
  for (uint32_t p = 0; p < pages && same; p += 8) same = blank(p) || pageSame(p);
  if (kern) for (uint32_t p = AVRK_BASE / AVR_PAGE; p < pages && same; p++) same = pageSame(p);
  lap(1);
  if (!same) {
    if (!known) { bool have = true; for (uint32_t p = 16; p < pages && have; p += 16) have = blank(p) || pageSame(p); if (!have) backupChip(); }
    pr.begin("pm", false); pr.putUInt("crc", 1); pr.end();  // запис перервуть — наступного разу почнемо заново
    for (int go = 0;; go++) {
      phase = "Writing"; progress = 0.06f; uint32_t done = 0; bool ok = flashErase(); if (!ok) strcpy(errText, "Erase failed");
      for (uint32_t p = 0; p < pages && ok && !cancel; p++) if (!blank(p)) { ok = flashPage(p, img + p * AVR_PAGE, !go) && (go || !echoBad); if (!ok) strcpy(errText, "Write failed"); progress = 0.06f + (go ? 0.68f : 0.88f) * ++done / used; }
      if (cancel) return false;
      lap(2); done = 0; if (go) phase = "Checking";              // повторна спроба (зв'язок із чипом ненадійний) — звіряємо кожен байт
      for (uint32_t p = 0; p < pages && ok; p++) if (!blank(p)) { ok = go ? pageSame(p) : pageEnds(p); if (!ok) strcpy(errText, "Check failed, try again"); if (go) { progress = 0.74f + 0.22f * ++done / used; if ((done & 15) == 15) vTaskDelay(1); } }
      lap(3); if (ok) break;
      if (go == 2 || spdFrom + 1 >= (int)(sizeof SPD / sizeof *SPD)) return false;      // двічі повторюємо самі, щоразу повільніше
      spdFrom++; if (!ispBegin()) { strcpy(errText, "Pro Micro doesn't answer"); return false; }
    }
    uint8_t hf = cmd(0x58, 0x08, 0, 0);
    if (!(hf & 1)) { cmd(0xAC, 0xA8, 0, hf | 1); ready(50); }   // завантажувач стерто: чип має стартувати з адреси 0
  }
  // прогрес гри: у чипі лишився від неї ж — він найсвіжіший; інакше беремо з файлу
  phase = "Loading save"; progress = 0.97f;
  if (!same || was != gamePath) {
    uint8_t* e = (uint8_t*)malloc(AVR_EEP); char p[FS_PATH]; eepPath(gamePath, p, sizeof p);
    if (e) {
      memset(e, 0xFF, AVR_EEP); File f = LittleFS.open(p); if (f) { f.read(e, AVR_EEP); f.close(); }
      bool ok = eepWrite(e); free(e); if (!ok) { strcpy(errText, "Save restore failed"); return false; }
    }
  }
  pr.begin("pm", false); if (!same) pr.putUInt("crc", crc); if (was != gamePath) pr.putString("path", gamePath); if (!pr.getBool("run", false)) pr.putBool("run", true); pr.end();
  lap(4); progress = 1; kernelOn = kern;
  return true;
}

// Бібліотека Arduboy2 на старті ~2 с показує напис ARDUBOY; затиснутий ВПРАВО його пропускає, а гра чекає, доки кнопку відпустять, і натискання не бачить
static volatile uint8_t bootMask = 0; static volatile uint8_t mirrorMask = 0;
static void letGo() {
  if (!vs.abLogo) { bootMask = 1 << 3; pmMirrorKeys(mirrorMask); }
  resetLine(true); state = PM_RUNNING;
  if (bootMask) { vTaskDelay(pdMS_TO_TICKS(380)); bootMask = 0; pmMirrorKeys(mirrorMask); }
}

static TaskHandle_t prepTask = nullptr;
static void prepLoop(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    bool ok = prepare();
    ispEnd();
    if (ok && !cancel) { snoopStart(true); pauseLine(false); soundRoute(true); letGo(); }
    else { chipSleep(); state = cancel ? PM_OFF : PM_ERROR; }
  }
}

void pmStart(const char* path) {
  if (state == PM_BUSY) return;
  if (state == PM_PAUSED && !strcmp(path, gamePath)) { pmResume(); return; }      // та сама гра чекає — просто будимо
  if (state == PM_RUNNING || state == PM_PAUSED) pmStop();
  if (!img) img = (uint8_t*)bigAlloc(AVR_FLASH);
  errText[0] = 0; progress = 0; cancel = false; strlcpy(gamePath, path, sizeof gamePath);
  if (!img) { strcpy(errText, "Out of memory"); state = PM_ERROR; return; }
  if (!prepTask) xTaskCreatePinnedToCore(prepLoop, "pmprep", 5120, nullptr, 2, &prepTask, 0);
  state = PM_BUSY; phase = "Reading game";
  audioStop(); snoopStop();
  xTaskNotifyGive(prepTask);
}

void pmStop() {
  if (state == PM_BUSY) { cancel = true; return; }
  if (state == PM_RUNNING || state == PM_PAUSED) {
    if (state == PM_RUNNING) { pmMirrorKeys(0); soundRoute(false); snoopStop(); }
    if (ispBegin()) saveEep(gamePath);
    ispEnd();
  }
  chipSleep(); state = PM_OFF;
}
void pmRestart() { if (state == PM_PAUSED) pmResume(); if (state != PM_RUNNING) return; resetLine(false); snoopStop(); snoopStart(true); if (!vs.abLogo) { bootMask = 1 << 3; pmMirrorKeys(mirrorMask); } resetLine(true); if (bootMask) { delay(380); bootMask = 0; pmMirrorKeys(mirrorMask); } }
bool pmCanPause() { return kernelOn; }
bool pmHolds(const char* path) { return state == PM_PAUSED && !strcmp(path, gamePath); }
bool pmPause() {
  if (state != PM_RUNNING || !kernelOn) return false;
  pmMirrorKeys(0); pauseLine(true); delay(3); soundRoute(false); snoopStop();
  state = PM_PAUSED; return true;
}
void pmResume() {
  if (state != PM_PAUSED) return;
  snoopStart(false); soundRoute(true); state = PM_RUNNING; pauseLine(false);
}

PmState pmState() { return state; }
float pmProgress() { return progress; }
const char* pmPhase() { return phase; }
const char* pmError() { return errText; }
uint8_t pmFps() { return fps; }
bool pmWaitFrame(uint8_t* out, uint16_t ms) {
  if (!frameReady || xSemaphoreTake(frameReady, pdMS_TO_TICKS(ms)) != pdTRUE) return false;
  xSemaphoreTake(frameLock, portMAX_DELAY); memcpy(out, frame, FB); xSemaphoreGive(frameLock);
  return true;
}

// Кнопки паяні паралельно, тож притягнути лінію до землі зсередини ESP32 — те саме, що натиснути
void pmMirrorKeys(uint8_t mask) {
  static uint8_t now = 0; static const uint8_t P[6] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}; static SemaphoreHandle_t mx = xSemaphoreCreateMutex();
  mirrorMask = mask; if ((mask | bootMask) == now) return;
  xSemaphoreTake(mx, portMAX_DELAY); mask |= bootMask;
  for (int i = 0; i < 6; i++) if ((mask ^ now) >> i & 1) {
    if (mask >> i & 1) { digitalWrite(P[i], LOW); pinMode(P[i], OUTPUT_OPEN_DRAIN); digitalWrite(P[i], LOW); } else pinMode(P[i], INPUT_PULLUP);
  }
  now = mask; xSemaphoreGive(mx);
}

bool pmInfo(char* out, size_t n) {
  if (state == PM_BUSY || state == PM_RUNNING || state == PM_PAUSED) { snprintf(out, n, "busy: a game is running, %u fps", fps); return true; }
  bool ok = ispBegin(); uint32_t sig = ok ? signature() : 0;
  if (ok) snprintf(out, n, "sig %06X, fuses %02X %02X %02X", (unsigned)sig, cmd(0x50, 0, 0, 0), cmd(0x58, 8, 0, 0), cmd(0x50, 8, 0, 0)); else strlcpy(out, "no answer", n);
  ispEnd(); chipSleep();
  return ok && sig == 0x1E9587;
}

// Команда USB-консолі: pm info | pm run <файл> | pm stop | pm pause | pm resume | pm speed 0..4 | pm verify | pm stat
bool usbPromicro(const char* a) {
  char b[96];
  if (!strncmp(a, "run ", 4)) { extern void arduboyOpen(const char*); if (LittleFS.exists(a + 4)) arduboyOpen(a + 4); else Serial.println("no such file"); return true; }      // так само, як із меню: гра одразу на екрані
  if (!strcmp(a, "stop")) { pmStop(); return true; }
  if (!strcmp(a, "pause")) { Serial.println(pmPause() ? "paused" : "cannot pause"); return true; }
  if (!strcmp(a, "resume")) { pmResume(); return true; }
  if (!strcmp(a, "line0") || !strcmp(a, "line1")) { pauseLine(a[4] == '0'); return true; }   // лише пін, для вимірів
  if (!strcmp(a, "info")) { pmInfo(b, sizeof b); Serial.println(b); return true; }
  if (!strcmp(a, "echo") || !strcmp(a, "verify")) {        // діагностика: що чип відповідає на завантаження сторінки; чи збігається весь флеш із останньою записаною грою
    if (state == PM_BUSY || state == PM_RUNNING || state == PM_PAUSED || !ispBegin()) { Serial.println("busy or no answer"); return true; }
    if (a[0] == 'e') { static const uint32_t C[] = {0x400005A7, 0x48000539, 0x400006C1, 0x4800061E, 0xF0000000, 0x40000700}; for (uint32_t c : C) Serial.printf("%08X -> %08X\n", (unsigned)c, (unsigned)cmd32(c)); }
    else { int bad = 0; for (uint32_t p = 0; img && p < AVR_FLASH / AVR_PAGE; p++) { bad += !pageSame(p); if ((p & 15) == 15) vTaskDelay(1); } Serial.printf(img ? "%d pages differ\n" : "no game was written yet\n", bad); }
    ispEnd(); chipSleep(); return true;
  }
  if (!strncmp(a, "speed ", 6)) { spdFrom = constrain(atoi(a + 6), 0, (int)(sizeof SPD / sizeof *SPD) - 1); return true; }      // для вимірів: 0 — найшвидше
  extern uint32_t displayShown, displayLost;
  Serial.printf("screen: shown %u, replaced %u, missed %u\n", (unsigned)displayShown, (unsigned)displayLost, tap ? (unsigned)tap->lost : 0);
  Serial.printf("state %d, %s %d%%, err '%s', fps %u, frames %u, resyncs %u, half %u, ms: read %u wake %u write %u check %u save %u\n", state, phase, (int)(progress * 100), errText, fps, (unsigned)frames, oled ? (unsigned)oled->odd : 0, (unsigned)halfCyc, tm[0], tm[1], tm[2], tm[3], tm[4]);
  return true;
}
#elif HAS_PROMICRO
// Емулятор ПК: Pro Micro «програмується» кілька секунд і малює тестову картинку
static PmState state = PM_OFF; static uint32_t t0 = 0;
static char emuPath[160];
void pmStart(const char* p) { if (state == PM_PAUSED && !strcmp(p, emuPath)) { state = PM_RUNNING; return; } strlcpy(emuPath, p, sizeof emuPath); state = PM_BUSY; t0 = millis(); }
void pmStop() { state = PM_OFF; }
void pmRestart() {}
bool pmPause() { if (state != PM_RUNNING) return false; state = PM_PAUSED; return true; }
void pmResume() { if (state == PM_PAUSED) state = PM_RUNNING; }
bool pmCanPause() { return true; }
bool pmHolds(const char* p) { return state == PM_PAUSED && !strcmp(p, emuPath); }
PmState pmState() { if (state == PM_BUSY && millis() - t0 > 3000) state = PM_RUNNING; return state; }
float pmProgress() { return min(1.0f, (millis() - t0) / 3000.0f); }
const char* pmPhase() { float p = pmProgress(); return p < 0.1f ? "Reading game" : p < 0.65f ? "Writing" : p < 0.95f ? "Checking" : "Loading save"; }
const char* pmError() { return ""; }
uint8_t pmFps() { return 60; }
bool pmWaitFrame(uint8_t* o, uint16_t) { for (int i = 0; i < 1024; i++) o[i] = ((i % 128 + millis() / 30) / 8 + i / 128) & 1 ? 0x0F : 0xF0; delay(16); return true; }
void pmMirrorKeys(uint8_t) {}
bool pmInfo(char* o, size_t n) { strlcpy(o, "emulator", n); return true; }
bool usbPromicro(const char*) { return false; }
#endif
