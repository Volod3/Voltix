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
#include <esp_private/panic_internal.h>
#include <soc/soc_memory_layout.h>
#if defined(BOARD_ULTRA)
#include <esp_core_dump.h>
#endif
RTC_NOINIT_ATTR static uint32_t crashMagic, crashMode, crashTool, crashUptime, hangN, hangBt[12];
// Місце збою — ще до того, як система почне його друкувати і зберігати: буває, що на тому вона й застрягає, і тоді після перезапуску
// не лишалося нічого, крім «зависло». Це працює на обох платах, а знімок пам'яті — лише на Ultra.
static const uint32_t PANIC = 0x50414E49;
RTC_NOINIT_ATTR static struct { uint32_t magic, cause, addr, core, n, bt[14]; char task[12]; uint32_t n2, bt2[14]; char task2[12]; uint32_t st[10]; } pan;
#if defined(BOARD_ULTRA)
#include <soc/systimer_struct.h>
#include <soc/system_reg.h>
static uint32_t IRAM_ATTR unitNow(int u) { SYSTIMER.unit_op[u].timer_unit_update = 1; for (int i = 0; i < 1000 && !SYSTIMER.unit_op[u].timer_unit_value_valid; i++) {} return SYSTIMER.unit_val[u].lo.val; }
// Стан годинника в мить збою: чи йде лічильник, чи ввімкнені переривання цього ядра, на якій частоті процесор
static void IRAM_ATTR panState(uint32_t* s) {
  asm volatile("rsr.interrupt %0" : "=r"(s[0])); asm volatile("rsr.intenable %0" : "=r"(s[1])); s[2] = SYSTIMER.int_raw.val; s[3] = SYSTIMER.int_ena.val; s[4] = SYSTIMER.conf.val; s[5] = SYSTIMER.target_conf[0].val;
  s[6] = unitNow(1); esp_rom_delay_us(100); s[7] = unitNow(1); s[8] = REG_READ(SYSTEM_CPU_PER_CONF_REG); s[9] = REG_READ(SYSTEM_SYSCLK_CONF_REG);
}
#endif
extern "C" void __real_esp_panic_handler(panic_info_t*);
extern "C" void __wrap_esp_panic_handler(panic_info_t* i) {
  static bool once = false;
  if (!once && i && i->frame) {
    once = true; const XtExcFrame* e = (const XtExcFrame*)i->frame; const TaskHandle_t t = xTaskGetCurrentTaskHandleForCPU(i->core);
    pan.cause = e->exccause + (i->pseudo_excause ? 100 : 0); pan.addr = e->excvaddr; pan.core = i->core; pan.n = 0; strlcpy(pan.task, t ? pcTaskGetTaskName(t) : "?", sizeof pan.task);
    esp_backtrace_frame_t f = {}; f.pc = e->pc; f.sp = e->a1; f.next_pc = e->a0;
#if defined(BOARD_ULTRA)
    panState(pan.st);
#endif
    pan.n2 = 0;                                                 // чим саме була зайнята інша половина процесора
    if (const XtExcFrame* o = (const XtExcFrame*)g_exc_frames[!i->core]) { const TaskHandle_t t2 = xTaskGetCurrentTaskHandleForCPU(!i->core); strlcpy(pan.task2, t2 ? pcTaskGetTaskName(t2) : "?", sizeof pan.task2); esp_backtrace_frame_t g = {}; g.pc = o->pc; g.sp = o->a1; g.next_pc = o->a0; do pan.bt2[pan.n2++] = (g.pc & 0x3FFFFFFF) | 0x40000000; while (pan.n2 < 14 && g.next_pc && esp_ptr_in_dram((void*)g.sp) && esp_backtrace_get_next_frame(&g)); }
    pan.magic = PANIC;
    do pan.bt[pan.n++] = (f.pc & 0x3FFFFFFF) | 0x40000000; while (pan.n < 14 && f.next_pc && esp_ptr_in_dram((void*)f.sp) && esp_backtrace_get_next_frame(&f));
  }
  __real_esp_panic_handler(i);
}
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

// Де саме впало: задача, причина (понад 100 — сторожовий таймер або пам'ять) і адреси функцій. Розшифровує tools/usb.py crash
static void panicInfo(File& f) {
#if !defined(GAMEOS_EMU)
  if (pan.magic == PANIC) {
    f.printf("  task %s, core %u, cause %u, addr 0x%08x\n  backtrace", pan.task, (unsigned)pan.core, (unsigned)pan.cause, (unsigned)pan.addr);
    for (uint32_t i = 0; i < pan.n && i < 14; i++) f.printf(" 0x%08x", (unsigned)pan.bt[i]);
    f.print("\n");
    if (pan.n2 && pan.n2 <= 14) { f.printf("  other core: %s", pan.task2); for (uint32_t i = 0; i < pan.n2; i++) f.printf(" 0x%08x", (unsigned)pan.bt2[i]); f.print("\n"); }
#if defined(BOARD_ULTRA)
    f.print("  clock"); for (uint32_t x : pan.st) f.printf(" %08x", (unsigned)x); f.print("\n");
#endif
  }
#if defined(BOARD_ULTRA)
  esp_core_dump_image_erase();
#endif
#endif
}

const char* modeName(int m) {
  static const char* const N[] = {"Main menu", "Games", "Settings", "Other", "Snake", "Pong", "Space", "Arkanoid", "Flappy",
    "Calculator", "Timer", "Stopwatch", "Battery", "Flashlight", "Files", "Files", "Connect", "About", "-", "Wi-Fi", "Tools", "Internet", "Bluetooth", "Arduboy", "AI chat", "Dictaphone", "Notes", "QR codes", "Dice", "Morse", "My apps", "USB to PC", "Tanks", "Music", "Terminal", "Toys", "Friends", "My games", "Bunker", "Shahed", "Marble", "Fishing", "Parkour", "Game"};
  static_assert(sizeof N / sizeof N[0] == MODE_COUNT, "новий режим — додайте і його назву");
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
    if (f) { f.printf("%s, tool %u, uptime %u s, v%s\n", lastReport, crashTool, crashUptime, VOLTIX_VERSION); panicInfo(f);
#if !defined(GAMEOS_EMU)
      if (hang) { f.print("  main loop stuck at"); for (uint32_t i = 0; i < hangN && i < 12; i++) f.printf(" 0x%08x", (unsigned)hangBt[i]); f.print("\n"); }
#endif
      f.close(); }
  }
  crashMagic = 0;
#if !defined(GAMEOS_EMU)
  pan.magic = 0;
#endif
}

// Показати сповіщення вже після заставки
void crashShowToast() {
  if (!lastReport[0]) return;
  const char* at = strstr(lastReport, " in "); char b[96];                    // «crash in Files»
  snprintf(b, sizeof b, !strncmp(lastReport, "low", 3) ? "Ouch! The voltage dropped in %s. Feed me with a cable!" : !strncmp(lastReport, "freeze", 6) ? "Oops! I froze in %s. Restarted, all good now!" : "Ouch! I crashed in %s. I am back, sorry!", at ? at + 4 : "?");
  uiHogSay(b); lastReport[0] = 0;
}
