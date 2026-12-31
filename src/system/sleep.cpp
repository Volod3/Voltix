// GameOS — вимикання приставки та економія енергії
// ──────────────────────────────────────────────────────────────────────────────
// «Вимкнена» приставка — це глибокий сон: працює лише годинник і вхід кнопки A. Pro Micro теж спить:
// лінію паузи (або RESET, якщо в чипі гра без ядра) утримує сама ESP32. Випадкове натискання не вмикає:
// A треба потримати пів секунди.
#include "../voltix.h"
#include "sleep.h"
#include "board.h"
#include "promicro.h"
#include "settings.h"
#include "net.h"
#include "link.h"
#include "ai.h"
#include "downloads.h"
#if !defined(GAMEOS_EMU)
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include <driver/gpio.h>
#include "i2cbus.h"
#endif

void setLed(uint8_t r, uint8_t g, uint8_t b);
void saveSettings();
bool timerRunning(); bool modeIsGame(); bool arduboyRunning();
void sysScreenOffAnim();

#if defined(GAMEOS_EMU)
void sleepBoot() {}
static void goSleep(uint32_t) { sysScreenOffAnim(); uiMessage("Powered off", "(emulator)", nullptr, 900); }
static void cpuSpeed(uint32_t) {}
#else
static const gpio_num_t WAKE = (gpio_num_t)BTN_A;
#if HAS_PROMICRO
static const gpio_num_t HELD[] = {(gpio_num_t)PIN_PM_PAUSE, (gpio_num_t)PIN_PM_RST, (gpio_num_t)IR_PIN};   // рівні цих ліній мають пережити сон
#endif

static void sleepNow(uint32_t sec) {
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  rtc_gpio_init(WAKE); rtc_gpio_set_direction(WAKE, RTC_GPIO_MODE_INPUT_ONLY); rtc_gpio_pulldown_dis(WAKE); rtc_gpio_pullup_en(WAKE);
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);      // інакше підтяжка кнопки зникне
  esp_sleep_enable_ext0_wakeup(WAKE, 0);
  if (sec) esp_sleep_enable_timer_wakeup((uint64_t)sec * 1000000ULL);
  esp_deep_sleep_start();
}

void sleepBoot() {
  rtc_gpio_deinit(WAKE); pinMode(BTN_A, INPUT_PULLUP);
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) {
    uint32_t t0 = millis(); delay(5);
    while (millis() - t0 < 450) { if (digitalRead(BTN_A)) sleepNow(0); delay(5); }       // зачепили в кишені — спимо далі
  }
#if HAS_PROMICRO
  gpio_deep_sleep_hold_dis();
  for (gpio_num_t p : HELD) gpio_hold_dis(p);
  for (int p : {18, 21, 38, 39, 40}) gpio_hold_dis((gpio_num_t)p);
#endif
}

static void goSleep(uint32_t sec) {
  sysScreenOffAnim();
  u8g2.setPowerSave(1);
  while (digitalRead(BTN_A) == LOW) delay(10);                          // інакше сон скінчиться тієї ж миті
  delay(30);
#if HAS_INA226
  { const uint8_t b[3] = {0, 0x45, 0x20}; busWrite(1, 0x40, b, 3, nullptr, 0); }      // вимірювач теж спить
#endif
#if HAS_PROMICRO
  digitalWrite(IR_PIN, LOW); pinMode(IR_PIN, OUTPUT); digitalWrite(IR_PIN, LOW);
  for (gpio_num_t p : HELD) gpio_hold_en(p);
  if (vs.audioOut != 1) { ledcDetachPin(buzPin); pinMode(buzPin, OUTPUT); digitalWrite(buzPin, LOW); gpio_hold_en((gpio_num_t)buzPin); }      // інакше вимкнена приставка попискує: пін висить у повітрі
  gpio_deep_sleep_hold_en();
#endif
  Serial.println("[GameOS] power off"); Serial.flush();
  sleepNow(sec);
}
static void cpuSpeed(uint32_t mhz) { if (getCpuFrequencyMhz() != mhz) setCpuFrequencyMhz(mhz); }
#endif

void powerOff(uint32_t sec) {
  audioWavStop(); audioStop(); audioEvent(SND_BACK);
#if HAS_PROMICRO
  if (pmState() == PM_BUSY) { pmStop(); for (int i = 0; i < 300 && pmState() == PM_BUSY; i++) delay(20); }   // запис гри не обривати посередині
  if (pmState() != PM_OFF) pmStop();                                    // прогрес гри — у файл
#endif
  saveSettings(); settingsFlush();
  setLed(0, 0, 0);
  if (!sec) { extern uint32_t timerSleep(); sec = timerSleep(); }        // таймер іде далі й розбудить приставку сам
  goSleep(sec);
}

static uint8_t gear = 0; static bool saving = false; int powerForce = -1;                  // -1 — звичайно; 0/1 — перевірка з ПК (команда eco)
bool powerSaving() { return saving; }
uint8_t powerContrast(uint8_t v) { return saving ? (uint8_t)max(4, v * 45 / 100) : v; }

void powerSaveLoop(uint32_t idleMs) {
  static uint32_t t = 0; uint32_t now = millis(); extern void batteryLoadSample(); batteryLoadSample();
  const PowerInfo& pi = powerInfo(); bool bat = pi.state == PWR_BATTERY;
  { static PowerState was = pi.state; static uint32_t since = 0; if (pi.state != was) { if (was == PWR_BATTERY && now > 6000 && now - since > 4000 && !modeIsGame()) { extern void uiChargeShow(); uiChargeShow(); } since = now; was = pi.state; } }      // щойно під'єднали кабель
  if (now - t > 1000) {
    t = now;
    bool want = bat && (vs.powerSave == 2 || (vs.powerSave == 1 && pi.percent >= 0 && pi.percent <= (saving ? 23 : 20)));
    if (powerForce >= 0) want = powerForce;
    if (want != saving) { saving = want; if (currentMode != MODE_BATTERY_INFO && bat) uiToast(want ? "Power saving on" : "Power saving off", ICON_BATTERY); }
    // автовимкнення: лише від акумулятора і лише коли справді нічого не відбувається
    static const uint8_t MIN[5] = {0, 5, 10, 30, 60};
    uint32_t lim = MIN[vs.autoOff > 4 ? 0 : vs.autoOff] * 60000UL;
    if (lim && bat && idleMs > lim && !audioBusy() && !audioWavPlaying() && !timerRunning() && !arduboyRunning() && netApClients() == 0) powerOff();
  }
  // понад поріг (типово 300 мА) кілька секунд поспіль — персонаж обурюється
  // Струм згладжений за дві секунди, тож миттєві провали не скидають відлік. Стихло на 10 мА — наступного разу скаже знову;
  // не стихає — нагадає за три хвилини.
  static float hog = 0; static uint32_t hogT = 0, hogSince = 0, calmSince = 0, hogLast = 0; static bool hogArmed = true;
  { const float d = min(1.0f, (now - hogT) / 2000.0f); hogT = now; hog = pi.meter && bat ? hog + (pi.mA - hog) * d : 0; }
  const float lim = HOG_MA[min<int>(vs.hogAt, 6)];
  if (hog > lim) { if (!hogSince) hogSince = uiStamp(); } else if (hog < lim - 5) hogSince = 0;
  if (hog < lim - 10) { if (!calmSince) calmSince = uiStamp(); if (now - calmSince > 3000) hogArmed = true; } else calmSince = 0;
  if (vs.hogWarn && hogSince && now - hogSince > 1500 && (!hogLast || now - hogLast > (hogArmed ? 20000u : 180000u))) { hogArmed = false; hogLast = uiStamp(); uiHogShow(hog); }
  // акумулятор сідає: попереджаємо двічі — на 15 і на 5 %
  { static uint8_t told = 100; if (!bat || pi.percent > 20) told = 100; else if (vs.lowBatWarn && pi.percent >= 0 && now > 8000) { const uint8_t lv = pi.percent <= 5 ? 5 : 15; if (pi.percent <= lv && told > lv) { told = lv; char b[40]; snprintf(b, sizeof b, lv == 5 ? "Battery %d%%: charge me now" : "Battery %d%%", pi.percent); audioEvent(SND_NOTIFY); uiNotify(b, ICON_BATTERY, 0xFF2000); } } }
  // у спокої досить 80 МГц; торкнулись кнопки — на мить повна швидкість, щоб переходи були рівні; повна — іграм, відео, мережі
  bool heavy = modeIsGame() || arduboyRunning() || audioWavPlaying() || netRadioOn();
  static const uint8_t MHZ[3] = {80, 160, 240};
  // заставка малює рідко: їй теж вистачає повільного процесора, доки у фоні нічого не робиться
  extern bool webBusy(); extern void netNap(bool);
#if HAS_PSRAM
  extern bool musicBack(); const bool song = musicBack();
#else
  const bool song = false;                                   // музика у фоні є лише на Ultra
#endif
  const bool nap = ssOn() && !uiLit() && !webBusy() && !audioWavPlaying() && !song && !dlCount() && aiState() != AI_BUSY && linkX.st != LX_SEND && linkX.st != LX_TAKE;
  cpuSpeed(nap || (saving && !heavy && idleMs > 800) ? MHZ[gear] : 240); netNap(nap);
}
// Скільки тривала робота кадру: не вміщається у 60 к/с — додаємо швидкості, вільно з запасом — скидаємо
void powerFrame(float ms) {
  static float avg = 0; static uint32_t t = 0; if (!saving && !ssOn()) { gear = 0; return; } if (ssOn()) ms *= 0.45f;      // між кадрами заставки вдвічі-втричі більше часу
  avg += (ms - avg) * 0.15f; if (millis() - t < 400) return;
  if (avg > 12 && gear < 2) { gear++; t = millis(); } else if (gear && avg * (gear == 2 ? 1.5f : 2.0f) < 10) { gear--; t = millis(); }
}
