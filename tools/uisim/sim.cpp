// uisim — віртуальне залізо + заглушки ядра Voltix
#include "sim.h"
#include <Wire.h>
#include <SPI.h>
#include <sys/stat.h>

uint32_t simNowMs = 1000;
bool simPins[64];
uint32_t simMillis() { return simNowMs; }
uint32_t simMicros() { return simNowMs * 1000; }
void simDelay(uint32_t ms) { simNowMs += ms; }
int simDigitalRead(int p) { return (p >= 0 && p < 64 && simPins[p]) ? LOW : HIGH; }
void simDigitalWrite(int, int) {}
int simAnalogRead(int) { return 2400; }
void simRestart() { exit(0); }
HardwareSerial Serial;
TwoWire Wire;
SPIClass SPI;
EEPROMClass EEPROM;
FSClass LittleFS;
std::string simFsRoot = "fs";
int simBattery = 76;

VoltixDisplay u8g2(U8G2_R0, U8X8_PIN_NONE);
#if CFG_USE_NEOPIXEL
Adafruit_NeoPixel strip(1, 4, 0);
#endif

// ── стан ядра, який читають екрани ───────────────────────────────────────────
GameMode currentMode = MODE_MENU;
unsigned long exitLockUntil = 0, lastMenuPress = 0;
int gamesMenuIndex = 0; float gamesMenuPos = 0;
int displayBrightness = 255; bool vibrationEnabled = true, ledEnabled = true;
uint8_t ledBrightness = 128, buzVol = 3, buzPin = 5;
uint32_t _flashDur = 0;

bool btn(uint8_t p) { return digitalRead(p) == LOW; }
bool checkExit() { return false; }
bool isGameMode() { return false; }
float readBattery() { return 3.4f + simBattery * 0.008f; }
int getBatteryPercent() { return simBattery; }
void drawBattery() {
  int pct = simBattery;
  u8g2.setDrawColor(1);
  u8g2.drawFrame(108, 1, 18, 8); u8g2.drawBox(126, 3, 2, 4);
  int fw = pct * 16 / 100; if (fw > 0) u8g2.drawBox(109, 2, fw, 6);
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[8]; snprintf(b, 8, "%d%%", pct); u8g2.drawStr(106 - strlen(b) * 4, 8, b);
}
void drawPageArrows(bool, bool) {}
void setLed(uint8_t, uint8_t, uint8_t) {}
void ledFlash(uint8_t, uint8_t, uint8_t, uint16_t) {}
void vibro(uint16_t) {} void vibroMenu(uint16_t) {} void vibroGame(uint16_t) {}
void menuNavBeep() {} void menuSelectBeep() {} void menuBackBeep() {}

// ── аудіо — тиша ─────────────────────────────────────────────────────────────
void audioEvent(SoundEvent) {}
void audioTone(uint16_t, uint16_t) {}
void audioRest(uint16_t) {}
void audioHold(uint16_t) {}
void audioStop() {}
bool audioBusy() { return false; }
uint8_t audioVolume() { return buzVol; }
void audioSetVolume(uint8_t v) { buzVol = v; }
AudioOut audioOutput() { return AUDIO_OUT_BUZZER; }
void audioSetOutput(AudioOut) {}
bool audioPlayRtttl(const char*) { return true; }
const char* audioThemeName() { return "default"; }

// ── керування симуляцією ─────────────────────────────────────────────────────
static int frameNo = 0;
void simFrame(void (*screen)(), int frames) {
  for (int i = 0; i < frames; i++) {
    simNowMs += 16;
    uiFrameBegin();
    navUpdate();
    screen();
    frameNo++;
  }
}
void simPress(uint8_t pin, void (*screen)(), int holdFrames) {
  simPins[pin] = true; simFrame(screen, holdFrames);
  simPins[pin] = false; simFrame(screen, 2);
}
void simHold(uint8_t pin, void (*screen)(), int frames) {
  simPins[pin] = true; simFrame(screen, frames); simPins[pin] = false;
}
void simSnap(const char* name) {
  mkdir("out", 0755);
  char p[128]; snprintf(p, sizeof p, "out/%s.bin", name);
  FILE* f = fopen(p, "wb");
  // знімаємо те, що реально пішло на екран (тінь після sendBuffer)
  fwrite(u8g2.lastFrame(), 1, 1024, f); fclose(f);
}

// ── сценарії (scenarios.cpp) ─────────────────────────────────────────────────
void runScenarios(const char* only);
int main(int argc, char** argv) {
  u8g2.begin();
  settingsLoad();
  runScenarios(argc > 1 ? argv[1] : nullptr);
  return 0;
}
