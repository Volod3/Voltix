// GameOS — плата: диск, живлення, пам'ять (див. board.h)
#include "../voltix.h"
#include "board.h"

#if !defined(GAMEOS_EMU)
#include <esp_heap_caps.h>
#endif

// ═══════════ Пам'ять ═════════════════════════════════════════════════════════
#if defined(GAMEOS_EMU)
void* bigAlloc(size_t n) { return malloc(n); }
void* bigCalloc(size_t n) { return calloc(1, n); }
uint32_t memFreeInternal() { return 160 * 1024; }
uint32_t memFreePsram() { return HAS_PSRAM ? 1800 * 1024 : 0; }
uint32_t memPsramSize() { return HAS_PSRAM ? 2048 * 1024 : 0; }
#else
void* bigAlloc(size_t n) {
#if HAS_PSRAM
  void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
#endif
  return malloc(n);
}
void* bigCalloc(size_t n) { void* p = bigAlloc(n); if (p) memset(p, 0, n); return p; }
uint32_t memFreeInternal() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
uint32_t memFreePsram() { return HAS_PSRAM ? heap_caps_get_free_size(MALLOC_CAP_SPIRAM) : 0; }
uint32_t memPsramSize() { return HAS_PSRAM ? heap_caps_get_total_size(MALLOC_CAP_SPIRAM) : 0; }
#endif

#if HAS_PSRAM && !defined(GAMEOS_EMU)
#include <mbedtls/platform.h>
#include <esp32s3/spiram.h>
#include <esp_heap_caps_init.h>
// Статичні змінні екранів, ігор і мережі лежать у PSRAM (tools/ext_ram.ld), тож вона має ожити раніше за все інше:
// вмикаємо її ще до конструкторів, обнуляємо наш шматок, а решту віддаємо в купу.
extern "C" {
  extern uint8_t _vx_ext_start, _vx_ext_end; esp_err_t __wrap_esp_spiram_add_to_heapalloc(void);
  esp_err_t __real_esp_flash_init_default_chip(void); esp_err_t __wrap_esp_flash_init_default_chip(void);
}
esp_err_t __wrap_esp_spiram_add_to_heapalloc(void) {
  const intptr_t top = 0x3E000000, base = top - (intptr_t)esp_spiram_get_size(), from = (intptr_t)&_vx_ext_start, to = (intptr_t)&_vx_ext_end;
  if (from < base) { ets_printf("PSRAM is smaller than expected\n"); abort(); }
  memset(&_vx_ext_start, 0, to - from);
  if (base < from) heap_caps_add_region(base, from - 1);
  return heap_caps_add_region(to, top - 1);
}
esp_err_t __wrap_esp_flash_init_default_chip(void) {      // останній крок запуску ядра перед конструкторами (пріоритети конструкторів скрипт збирання змішує)
  const esp_err_t e = __real_esp_flash_init_default_chip();
  if (!psramInit()) { ets_printf("PSRAM does not answer\n"); abort(); }
  return e;
}
uint32_t memStaticExt() { return &_vx_ext_end - &_vx_ext_start; }
// Захищене з'єднання (TLS) бере два буфери по 16 КБ. У внутрішній пам'яті, поруч із Wi-Fi і Bluetooth,
// для них часто не було суцільного шматка — запит до ШІ падав з «memory». У PSRAM місця вистачає завжди.
static void* tlsCalloc(size_t n, size_t s) {
  size_t b = n * s;
  if (b >= 256) { void* p = heap_caps_calloc(n, s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (p) return p; }
  return heap_caps_calloc(n, s, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
static void tlsFree(void* p) { heap_caps_free(p); }
#endif

void boardEarly() {
#if HAS_PROMICRO
  // Pro Micro мовчить (RESET притиснуто), поки не запустили гру: не їсть струм і не чіпає лінії кнопок
  digitalWrite(PIN_PM_RST, LOW); pinMode(PIN_PM_RST, OUTPUT); digitalWrite(PIN_PM_RST, LOW);
  pinMode(PIN_PM_PAUSE, INPUT); pinMode(PIN_PM_SOUND, INPUT); pinMode(PIN_PM_DC, INPUT);
  pinMode(PIN_PM_SCK, INPUT); pinMode(PIN_PM_MOSI, INPUT); pinMode(PIN_PM_MISO, INPUT);
#endif
#if defined(BOARD_ULTRA)
  pinMode(IR_PIN, OUTPUT); digitalWrite(IR_PIN, LOW);      // база транзистора ІЧ у спокої — на землі
#endif
#if HAS_PSRAM && !defined(GAMEOS_EMU)
  mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
  heap_caps_malloc_extmem_enable(512);               // типово до PSRAM ідуть лише шматки від 4 КБ, а всі дрібніші з'їдали швидку пам'ять
#endif
}

// ═══════════ Диск ════════════════════════════════════════════════════════════
static DiskState disk = DISK_FAIL;
DiskState boardDiskState() { return disk; }

#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <esp_flash.h>
#include <esp_flash_spi_init.h>
#include <esp_partition.h>
#include <driver/spi_master.h>

static esp_flash_t* xf = nullptr;                    // зовнішній чип
static const esp_partition_t* xpart = nullptr;
static uint32_t xsize = 0;
static const char* const XLABEL = "xdisk";
static const int MAX_OPEN = 12;

static bool xfAttach() {
  if (xpart) return true;
  spi_bus_config_t bus = {};
  bus.mosi_io_num = PIN_XF_MOSI; bus.miso_io_num = PIN_XF_MISO; bus.sclk_io_num = PIN_XF_SCK;
  bus.quadwp_io_num = -1; bus.quadhd_io_num = -1; bus.max_transfer_sz = 4096 + 64;
  if (spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;   // SPI2 слухає екран Pro Micro
  static const esp_flash_speed_t SPEEDS[] = {ESP_FLASH_40MHZ, ESP_FLASH_20MHZ, ESP_FLASH_10MHZ};
  for (esp_flash_speed_t sp : SPEEDS) {              // дроти паяні вручну: якщо швидко не читається — повільніше
    esp_flash_spi_device_config_t cfg = {};
    cfg.host_id = SPI3_HOST; cfg.cs_io_num = PIN_XF_CS; cfg.io_mode = SPI_FLASH_DIO; cfg.speed = sp; cfg.cs_id = 0;
    if (spi_bus_add_flash_device(&xf, &cfg) != ESP_OK) { xf = nullptr; continue; }
    if (esp_flash_init(xf) == ESP_OK && esp_flash_get_size(xf, &xsize) == ESP_OK && xsize >= 1024 * 1024) {
      // читання одного місця двічі поспіль має збігатися
      static uint8_t a[256], b[256]; bool same = true;
      for (int k = 0; k < 8 && same; k++) {
        uint32_t at = (uint32_t)k * (xsize / 8);
        same = esp_flash_read(xf, a, at, 256) == ESP_OK && esp_flash_read(xf, b, at, 256) == ESP_OK && !memcmp(a, b, 256);
      }
      if (same) break;
    }
    spi_bus_remove_flash_device(xf); xf = nullptr;
  }
  if (!xf) { spi_bus_free(SPI3_HOST); return false; }
  if (esp_partition_register_external(xf, 0, xsize, XLABEL, ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, &xpart) != ESP_OK) { xpart = nullptr; return false; }
  return true;
}

// Чип порожній (самі 0xFF)? Дивимось початок, середину і кінець
static bool xfBlank() {
  static uint8_t b[512];
  for (uint32_t i = 0; i < 192; i++) {
    uint32_t at = i < 128 ? i * 512 : (i - 127) * (xsize / 66) & ~511u;
    if (esp_flash_read(xf, b, at, sizeof b) != ESP_OK) return false;
    for (uint8_t v : b) if (v != 0xFF) return false;
  }
  return true;
}

bool boardDiskFormatExternal() {
  if (!xfAttach()) return false;
  LittleFS.end();
  // стираємо лише початок: старої файлової системи більше не видно, решту LittleFS стирає сама, коли пише
  if (esp_flash_erase_region(xf, 0, 64 * 1024) != ESP_OK) { disk = DISK_FAIL; return false; }
  if (!LittleFS.begin(true, "/littlefs", MAX_OPEN, XLABEL)) { disk = DISK_FAIL; return false; }
  disk = DISK_OK;
  return true;
}

bool boardDiskBegin() {
  if (disk == DISK_OK || disk == DISK_FALLBACK || disk == DISK_FOREIGN) return true;
  if (xfAttach()) {
    if (LittleFS.begin(false, "/littlefs", MAX_OPEN, XLABEL)) { disk = DISK_OK; return true; }
    if (xfBlank()) return boardDiskFormatExternal();
    disk = DISK_FOREIGN;                             // там щось є — спитаємо, перш ніж стирати
  } else disk = DISK_FALLBACK;
  if (!LittleFS.begin(true, "/littlefs", 6, "spiffs")) { disk = DISK_FAIL; return false; }
  return true;
}

const char* boardDiskName() {
  static char b[24];
  if (disk == DISK_OK) snprintf(b, sizeof b, "%u MB flash", (unsigned)(xsize >> 20)); else strcpy(b, disk == DISK_FAIL ? "none" : "internal");
  return b;
}

// Для перевірки: скільки секторів по 4 КБ не порожні (USB-команда xfscan)
uint32_t boardXfUsedSectors(uint32_t* total, uint32_t* first) {
  *total = 0; *first = 0xFFFFFFFF;
  if (!xfAttach()) return 0;
  uint8_t* b = (uint8_t*)heap_caps_malloc(4096, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL); if (!b) return 0;
  uint32_t used = 0; *total = xsize / 4096;
  for (uint32_t s = 0; s < *total; s++) {
    if (esp_flash_read(xf, b, s * 4096, 4096) != ESP_OK) break;
    bool e = true; for (int i = 0; i < 4096 && e; i += 4) e = *(uint32_t*)(b + i) == 0xFFFFFFFF;
    if (!e) { if (*first == 0xFFFFFFFF) *first = s; used++; }
    if ((s & 31) == 31) { esp_task_wdt_reset(); delay(1); }
  }
  free(b); return used;
}
bool boardXfRead(uint32_t at, uint8_t* out, size_t n) { return xfAttach() && esp_flash_read(xf, out, at, n) == ESP_OK; }
#else
bool boardDiskBegin() { bool ok = LittleFS.begin(true); disk = ok ? DISK_OK : DISK_FAIL; return ok; }
bool boardDiskFormatExternal() { return false; }
const char* boardDiskName() { return "flash"; }
#endif

bool boardDiskFormat() { bool ok = disk == DISK_OK && HAS_PSRAM ? boardDiskFormatExternal() : LittleFS.format(); fsInvalidate(); return ok; }

// ═══════════ Живлення ════════════════════════════════════════════════════════
static PowerInfo pw = {false, 3.9f, 0, 0, PWR_BATTERY, -1, -1, 0};
const PowerInfo& powerInfo() { return pw; }

#if HAS_INA226
#include <Wire.h>
#if !defined(GAMEOS_EMU)
// ── INA226: шунт 0.01 Ом, 0.25 мА на одиницю; «+» — розряд, «−» — заряд ───────
static const uint8_t INA = 0x40;
static bool inaRead(uint8_t reg, uint16_t& v) {
  Wire1.beginTransmission(INA); Wire1.write(reg);
  if (Wire1.endTransmission(false) != 0) { Wire1.endTransmission(true); return false; }
  if (Wire1.requestFrom((uint8_t)INA, (uint8_t)2) != 2) return false;
  v = (uint16_t)Wire1.read() << 8; v |= Wire1.read();
  return true;
}
static bool inaWrite(uint8_t reg, uint16_t v) {
  Wire1.beginTransmission(INA); Wire1.write(reg); Wire1.write((uint8_t)(v >> 8)); Wire1.write((uint8_t)v);
  return Wire1.endTransmission() == 0;
}
static bool meterRead(float& volts, float& mA) {
  static bool bus = false, ready = false; static uint32_t probeT = 0;
  if (!bus) { bus = true; Wire1.begin(PIN_INA_SDA, PIN_INA_SCL, 400000); Wire1.setTimeOut(20); }
  if (!ready) {
    if (probeT && millis() - probeT < 5000) return false;
    probeT = millis();
    uint16_t id = 0;
    if (!inaRead(0xFE, id) || id != 0x5449) return false;
    if (!inaWrite(0x00, 0x4527) || !inaWrite(0x05, 2048)) return false;   // середнє з 16 вимірів, 1.1 мс
    ready = true; delay(40);
  }
  uint16_t vb, cu;
  if (!inaRead(0x02, vb) || !inaRead(0x04, cu)) { ready = false; return false; }
  volts = vb * 0.00125f; mA = (int16_t)cu * 0.25f;
  return volts > 1.0f;
}
#else
float emuBatVolts(); int emuCharge(); int emuLoadMa();
static bool meterRead(float& volts, float& mA) { volts = emuBatVolts(); mA = emuCharge() ? -420.0f : emuLoadMa() ? (float)emuLoadMa() : 96.0f + 8 * sinf(millis() / 700.0f); return true; }
#endif

// Літієвий акумулятор без навантаження: напруга → відсоток
static float ocvPercent(float v) {
  static const float T[][2] = {{3.40f, 0}, {3.55f, 3}, {3.65f, 7}, {3.70f, 12}, {3.73f, 18}, {3.76f, 26}, {3.79f, 35}, {3.82f, 44},
    {3.85f, 53}, {3.89f, 61}, {3.94f, 68}, {3.99f, 75}, {4.05f, 83}, {4.10f, 90}, {4.15f, 96}, {4.18f, 100}};
  const int N = sizeof T / sizeof T[0];
  if (v <= T[0][0]) return 0;
  for (int i = 1; i < N; i++) if (v < T[i][0]) return T[i - 1][1] + (v - T[i - 1][0]) / (T[i][0] - T[i - 1][0]) * (T[i][1] - T[i - 1][1]);
  return 100;
}

void powerLoop() {
  static uint32_t t = 0, pctT = 0; static float ocv = 0, anchorPct = -1, anchorMah = 0;
  uint32_t now = millis();
  if (t && now - t < 250) return;
  float dt = t ? (now - t) / 1000.0f : 0; t = now;
  float v, i;
  if (!meterRead(v, i)) { pw.meter = false; return; }
  bool first = !pw.meter && ocv == 0; pw.meter = true;
  pw.volts = first ? v : pw.volts + (v - pw.volts) * 0.3f;
  pw.mA = first ? i : pw.mA + (i - pw.mA) * 0.4f;
  float k = first ? 1 : min(1.0f, dt / 40.0f); pw.mAavg += (i - pw.mAavg) * k;
  // стан: за напрямком струму; приставка сама їсть понад 40 мА, тож майже нуль означає зовнішнє живлення
  PowerState st = pw.mA < -20 ? PWR_CHARGING : pw.mA < 15 ? PWR_PLUGGED : PWR_BATTERY;
  if (st != pw.state) { pw.state = st; pw.mAavg = pw.mA; if (st != PWR_BATTERY) { anchorPct = -1; pw.mAhUsed = 0; } }
  if (st == PWR_BATTERY) pw.mAhUsed += pw.mA * dt / 3600.0f;
  // відсоток: напруга з поправкою на внутрішній опір (~0.12 Ом), змінюється плавно, без стрибків
  float o = v + i * 0.00012f; ocv = first ? o : ocv + (o - ocv) * min(1.0f, dt / 8.0f);
  int want = (int)roundf(ocvPercent(ocv));
  if (st == PWR_PLUGGED && ocv > 4.08f) want = 100;                     // зарядка закінчилась
  if (pw.percent < 0) pw.percent = want;
  else if (now - pctT > 4000 && abs(want - pw.percent) >= (((want > pw.percent) == (st == PWR_BATTERY)) ? 4 : 1)) { pctT = now; pw.percent += want > pw.percent ? 1 : -1; }
  // Місткість вчиться сама: скільки мА·год пішло на кожен відсоток. Перша оцінка — вже після 8 % розряду, далі щокожні 4 %
  // від тієї самої точки: що довший відрізок, то точніше і то більше їй віри. Точка відліку — хвилина після зняття з кабелю, коли напруга заспокоїлась.
  static uint32_t batT = 0; static float anchorCap = 0; static int nextSpan = 8;
  if (st != PWR_BATTERY) batT = 0; else if (!batT) batT = uiStamp();
  if (batT && now - batT > 60000) {
    if (anchorPct < 0) { anchorPct = pw.percent; anchorMah = pw.mAhUsed; anchorCap = vs.batCap; nextSpan = 8; }
    else if (anchorPct - pw.percent >= nextSpan) {
      const float span = anchorPct - pw.percent, cap = (pw.mAhUsed - anchorMah) / (span / 100); nextSpan = (int)span + 4;
      if (cap > 60 && cap < 8000) { const float k = min(0.9f, span / 50); vs.batCap = (uint16_t)constrain(anchorCap + (cap - anchorCap) * k, 100.0f, 9999.0f); if (span >= 25) vs.batCapKnown = true; settingsSave(); }
    }
  }
  if (st == PWR_BATTERY && pw.mAavg > 5) pw.minutes = (int)(vs.batCap * pw.percent / 100.0f / pw.mAavg * 60);
  else if (st == PWR_CHARGING && pw.mAavg < -5) pw.minutes = (int)(vs.batCap * (100 - pw.percent) / 100.0f / -pw.mAavg * 60 * 1.15f);
  else pw.minutes = -1;
}
#else
// WROOM: лише напруга через дільник (readBattery у vmain.cpp), стан — за історією (battery_app.cpp)
bool batteryChargingByTrend();
void powerLoop() {
  static uint32_t t = 0; if (t && millis() - t < 500) return; t = millis();
  pw.volts = readBattery(); pw.percent = getBatteryPercent(); pw.state = batteryChargingByTrend() ? PWR_CHARGING : PWR_BATTERY;
}
#endif

// ── Лінія 3.3 В ──────────────────────────────────────────────────────────────
// Обидва внутрішні резистори GPIO3 (він нікуди не під'єднаний) ділять живлення навпіл. Резистори неоднакові на кілька відсотків,
// тому перший вимір вважаємо за 3.30 В, а далі видно просадки; точне число з мультиметра задає команда «sensors 3.31».
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <driver/adc.h>
#include <driver/rtc_io.h>
#include <esp_adc_cal.h>
#endif
static float railV = 0, railLo = 0;
float railVolts() { return railV; }
float railMin() { return railLo; }
float railHalfMv();
#if defined(BOARD_ULTRA)
static float railHalf = 0; float railHalfMv() { return railHalf; }
bool railCalibrate(float real) { if (railHalf < 1000 || real < 3 || real > 3.6f) return false; vs.v33Half = (uint16_t)lroundf(railHalf * 3.3f / real); railV = railLo = real; settingsSave(); return true; }
static float railRead() {
#if defined(GAMEOS_EMU)
  return 1650 + 6 * sinf(millis() / 900.0f);
#else
  // Не analogRead(): він щоразу вимикає підтяжки. Канал налаштовуємо один раз, резистори — після нього
  static esp_adc_cal_characteristics_t cal; static bool ready = false; const gpio_num_t P = GPIO_NUM_3;
  if (!ready) { ready = true; adc1_config_width(ADC_WIDTH_BIT_12); adc1_config_channel_atten(ADC1_CHANNEL_2, ADC_ATTEN_DB_11); esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12, 1100, &cal); }
  rtc_gpio_pullup_en(P); rtc_gpio_pulldown_en(P); delayMicroseconds(80);
  uint32_t s = 0; for (int i = 0; i < 32; i++) s += adc1_get_raw(ADC1_CHANNEL_2);
  rtc_gpio_pullup_dis(P); return esp_adc_cal_raw_to_voltage(s / 32, &cal);              // між вимірами резистори не їдять струм
#endif
}
void railLoop() {
  static uint32_t t = 0; if (millis() < 4000 || (t && millis() - t < 1000)) return; t = millis();
  const float h = railRead(); railHalf = railHalf ? railHalf + (h - railHalf) * 0.4f : h; if (h < 1200 || h > 2100) { railV = 0; return; }              // пін чимось зайнятий — не вигадувати
  if (!vs.v33Half && millis() > 9000) { vs.v33Half = (uint16_t)lroundf(railHalf); settingsSave(); }
  if (vs.v33Half) { railV = railHalf * 3.3f / vs.v33Half; if (!railLo || railV < railLo) railLo = railV; }
}
#else
bool railCalibrate(float) { return false; }
void railLoop() {}
#endif
