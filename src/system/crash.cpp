// GameOS — «чорний ящик»: де була приставка, коли впала
// RTC-пам'ять переживає програмне перезавантаження і сторожовий таймер, тож після
// аварійного рестарту видно, на якому екрані це сталося.
#include "../voltix.h"
#if !defined(GAMEOS_EMU)
#include <esp_system.h>
#include <esp_attr.h>
#include <esp_timer.h>
#include <esp_debug_helpers.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/xtensa_context.h>
#if defined(BOARD_ULTRA)
#include <esp_core_dump.h>
#endif
RTC_NOINIT_ATTR static uint32_t crashMagic, crashMode, crashTool, crashUptime, hangN, hangBt[12];
#else
static uint32_t crashMagic, crashMode, crashTool, crashUptime;
#include <esp_system.h>
#endif

static const uint32_t MAGIC = 0x6A3E05C1;
static char lastReport[64] = "";
static bool crashed = false;
bool crashedLastTime() { return crashed; }

// ── Сторож головного циклу ────────────────────────────────────────────────────
// Вбудований сторожовий таймер бачить лише ядро 0; якби завис сам головний цикл (ядро 1), приставка
// стояла б мертвою до вимкнення. Тут раз на секунду перевіряється, чи цикл живий. Мовчить 30 с —
// записуємо, де саме він стоїть (адреси функцій), і перезапускаємось.
static volatile uint32_t aliveT = 0;
static const uint32_t HANG = 0x48414E47, HANG_MS = 30000;
#if !defined(GAMEOS_EMU)
static TaskHandle_t loopT = nullptr;
void loopAlive() { if (xTaskGetCurrentTaskHandle() == loopT) aliveT = millis(); }
static void guardTick(void*) {
  if (millis() - aliveT < HANG_MS) return;
  vTaskSuspend(loopT); esp_rom_delay_us(2000);                  // планувальник зберіг регістри задачі на її стек
  long* top = *(long**)loopT; esp_backtrace_frame_t f = {};     // перше поле задачі — вершина її стека
  if (top[0]) { XtExcFrame* e = (XtExcFrame*)top; f.pc = e->pc; f.sp = e->a1; f.next_pc = e->a0; }
  else { XtSolFrame* s = (XtSolFrame*)top; f.pc = s->pc; f.sp = s->a1; f.next_pc = s->a0; }
  hangN = 0;
  do hangBt[hangN++] = (f.pc & 0x3FFFFFFF) | 0x40000000; while (hangN < 12 && f.next_pc && esp_backtrace_get_next_frame(&f));
  crashMagic = HANG; abort();                                   // не esp_restart(): той може стати на тому самому замку, що й цикл
}
void crashGuardBegin() {
  if (loopT) return;
  loopT = xTaskGetCurrentTaskHandle(); aliveT = millis();
  static esp_timer_handle_t h; esp_timer_create_args_t a = {}; a.callback = guardTick; a.name = "guard";
  if (esp_timer_create(&a, &h) == ESP_OK) esp_timer_start_periodic(h, 1000000);
}
#else
void loopAlive() { aliveT = millis(); }
void crashGuardBegin() {}
#endif

// Ultra: знімок пам'яті з аварії — яка задача впала і де саме (адреси розшифровує tools/usb.py crash)
static void coreInfo(File& f) {
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
  size_t addr, len; if (esp_core_dump_image_get(&addr, &len) != ESP_OK) return;
  static esp_core_dump_summary_t c;
  if (esp_core_dump_get_summary(&c) == ESP_OK) {
    f.printf("  task %s, cause %u, pc 0x%08x, addr 0x%08x\n  backtrace", c.exc_task, (unsigned)c.ex_info.exc_cause, (unsigned)c.exc_pc, (unsigned)c.ex_info.exc_vaddr);
    for (uint32_t i = 0; i < c.exc_bt_info.depth && i < 16; i++) f.printf(" 0x%08x", (unsigned)c.exc_bt_info.bt[i]);
    f.print("\n");
  }
  esp_core_dump_image_erase();
#endif
}

const char* modeName(int m) {
  static const char* const N[] = {"Main menu", "Games", "Settings", "Other", "Snake", "Pong", "Space", "Arkanoid", "Hopper", "Flappy",
    "Calculator", "Timer", "Stopwatch", "Battery", "Flashlight", "Files", "Files", "Connect", "About", "-", "Wi-Fi", "Tools", "Internet", "Bluetooth", "Arduboy", "AI chat", "Dictaphone", "Notes", "QR codes", "Dice", "Morse", "My apps", "USB to PC", "Tanks", "Music", "Terminal", "Toys", "Blocks", "2048", "Friends", "My games"};
  return (m >= 0 && m < (int)(sizeof N / sizeof N[0])) ? N[m] : "?";
}

// Викликається щокадру — дешево: три записи в RTC
void crashTrack() { crashMagic = MAGIC; crashMode = currentMode; crashTool = toolMode; crashUptime = millis() / 1000; }

// На старті: якщо попередній запуск закінчився аварією — сповістити і записати в журнал
void crashCheckOnBoot() {
  esp_reset_reason_t r = esp_reset_reason();
  bool hang = crashMagic == HANG && r == ESP_RST_PANIC;            // перезапустив наш сторож
  // ESP_RST_WDT тут немає навмисно: так перезапускає чип програма прошивання, це не аварія
  bool bad = crashed = hang || r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_BROWNOUT;
  if (bad && (hang || crashMagic == MAGIC)) {
    const char* why = hang ? "freeze" : r == ESP_RST_PANIC ? "crash" : r == ESP_RST_BROWNOUT ? "low power" : "freeze";
    snprintf(lastReport, sizeof lastReport, "%s in %s", why, modeName(crashMode));
    Serial.printf("\n[GameOS] Previous run ended with %s in \"%s\" (tool %u) after %u s\n", why, modeName(crashMode), crashTool, crashUptime);
    LittleFS.mkdir("/logs");
    { File o = LittleFS.open("/logs/crash.log", "r"); size_t n = o ? o.size() : 0; if (o) o.close(); if (n > 12000) LittleFS.remove("/logs/crash.log"); }   // журнал не росте без меж
    File f = LittleFS.open("/logs/crash.log", "a");
    if (f) { f.printf("%s, tool %u, uptime %u s, v%s\n", lastReport, crashTool, crashUptime, VOLTIX_VERSION); coreInfo(f);
#if !defined(GAMEOS_EMU)
      if (hang) { f.print("  main loop stuck at"); for (uint32_t i = 0; i < hangN && i < 12; i++) f.printf(" 0x%08x", (unsigned)hangBt[i]); f.print("\n"); }
#endif
      f.close(); }
  }
  crashMagic = 0;
}

// Показати сповіщення вже після заставки
void crashShowToast() {
  if (!lastReport[0]) return;
  const char* at = strstr(lastReport, " in "); char b[96];                    // «crash in Files»
  snprintf(b, sizeof b, !strncmp(lastReport, "low", 3) ? "Ouch! The voltage dropped in %s. Feed me with a cable!" : !strncmp(lastReport, "freeze", 6) ? "Oops! I froze in %s. Restarted, all good now!" : "Ouch! I crashed in %s. I am back, sorry!", at ? at + 4 : "?");
  uiHogSay(b); lastReport[0] = 0;
}
