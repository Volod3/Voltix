// GameOS — «чорний ящик»: де була приставка, коли впала
// RTC-пам'ять переживає програмне перезавантаження і сторожовий таймер, тож після
// аварійного рестарту видно, на якому екрані це сталося.
#include "../voltix.h"
#if !defined(GAMEOS_EMU)
#include <esp_system.h>
#include <esp_attr.h>
RTC_NOINIT_ATTR static uint32_t crashMagic, crashMode, crashTool, crashUptime;
#else
static uint32_t crashMagic, crashMode, crashTool, crashUptime;
#include <esp_system.h>
#endif

static const uint32_t MAGIC = 0x6A3E05C1;
static char lastReport[64] = "";

const char* modeName(int m) {
  static const char* const N[] = {"Main menu", "Games", "Settings", "Other", "Snake", "Pong", "Space", "Arkanoid", "Hopper", "Flappy",
    "Calculator", "Timer", "Stopwatch", "Battery", "Flashlight", "Files", "Files", "Connect", "About", "Jammer", "Wi-Fi", "Tools", "Internet", "Bluetooth", "Arduboy", "AI chat", "Dictaphone", "Notes", "QR codes", "Dice", "Morse"};
  return (m >= 0 && m < (int)(sizeof N / sizeof N[0])) ? N[m] : "?";
}

// Викликається щокадру — дешево: три записи в RTC
void crashTrack() { crashMagic = MAGIC; crashMode = currentMode; crashTool = toolMode; crashUptime = millis() / 1000; }

// На старті: якщо попередній запуск закінчився аварією — сповістити і записати в журнал
void crashCheckOnBoot() {
  esp_reset_reason_t r = esp_reset_reason();
  bool bad = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT || r == ESP_RST_BROWNOUT;
  if (bad && crashMagic == MAGIC) {
    const char* why = r == ESP_RST_PANIC ? "crash" : r == ESP_RST_BROWNOUT ? "low power" : "freeze";
    snprintf(lastReport, sizeof lastReport, "%s in %s", why, modeName(crashMode));
    Serial.printf("\n[GameOS] Previous run ended with %s in \"%s\" (tool %u) after %u s\n", why, modeName(crashMode), crashTool, crashUptime);
    LittleFS.mkdir("/logs");
    File f = LittleFS.open("/logs/crash.log", "a");
    if (f) { f.printf("%s, tool %u, uptime %u s\n", lastReport, crashTool, crashUptime); f.close(); }
  }
  crashMagic = 0;
}

// Показати сповіщення вже після заставки
void crashShowToast() {
  if (lastReport[0]) { char b[72]; snprintf(b, sizeof b, "Recovered: %s", lastReport); uiToast(b, nullptr, 3500); lastReport[0] = 0; }
}
