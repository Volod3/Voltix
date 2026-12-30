// GameOS — «чорний ящик»: де була приставка, коли впала
// RTC-пам'ять переживає програмне перезавантаження і сторожовий таймер, тож після
// аварійного рестарту видно, на якому екрані це сталося.
#include "../voltix.h"
#if !defined(GAMEOS_EMU)
#include <esp_system.h>
#include <esp_attr.h>
#if defined(BOARD_ULTRA)
#include <esp_core_dump.h>
#endif
RTC_NOINIT_ATTR static uint32_t crashMagic, crashMode, crashTool, crashUptime;
#else
static uint32_t crashMagic, crashMode, crashTool, crashUptime;
#include <esp_system.h>
#endif

static const uint32_t MAGIC = 0x6A3E05C1;
static char lastReport[64] = "";
static bool crashed = false;
bool crashedLastTime() { return crashed; }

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
    "Calculator", "Timer", "Stopwatch", "Battery", "Flashlight", "Files", "Files", "Connect", "About", "-", "Wi-Fi", "Tools", "Internet", "Bluetooth", "Arduboy", "AI chat", "Dictaphone", "Notes", "QR codes", "Dice", "Morse", "My apps", "USB to PC", "Tanks", "Music", "Terminal"};
  return (m >= 0 && m < (int)(sizeof N / sizeof N[0])) ? N[m] : "?";
}

// Викликається щокадру — дешево: три записи в RTC
void crashTrack() { crashMagic = MAGIC; crashMode = currentMode; crashTool = toolMode; crashUptime = millis() / 1000; }

// На старті: якщо попередній запуск закінчився аварією — сповістити і записати в журнал
void crashCheckOnBoot() {
  esp_reset_reason_t r = esp_reset_reason();
  bool bad = crashed = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT || r == ESP_RST_BROWNOUT;
  if (bad && crashMagic == MAGIC) {
    const char* why = r == ESP_RST_PANIC ? "crash" : r == ESP_RST_BROWNOUT ? "low power" : "freeze";
    snprintf(lastReport, sizeof lastReport, "%s in %s", why, modeName(crashMode));
    Serial.printf("\n[GameOS] Previous run ended with %s in \"%s\" (tool %u) after %u s\n", why, modeName(crashMode), crashTool, crashUptime);
    LittleFS.mkdir("/logs");
    { File o = LittleFS.open("/logs/crash.log", "r"); size_t n = o ? o.size() : 0; if (o) o.close(); if (n > 12000) LittleFS.remove("/logs/crash.log"); }   // журнал не росте без меж
    File f = LittleFS.open("/logs/crash.log", "a");
    if (f) { f.printf("%s, tool %u, uptime %u s, v%s\n", lastReport, crashTool, crashUptime, VOLTIX_VERSION); coreInfo(f); f.close(); }
  }
  crashMagic = 0;
}

// Показати сповіщення вже після заставки
void crashShowToast() {
  if (lastReport[0]) { char b[72]; snprintf(b, sizeof b, "Recovered: %s", lastReport); uiToast(b, nullptr, 3500); lastReport[0] = 0; }
}
