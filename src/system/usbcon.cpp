// GameOS — керування приставкою з ПК по USB (Ultra)
// ──────────────────────────────────────────────────────────────────────────────
// Рядкові команди через Serial; зручна обгортка — tools/usb.py (кнопки, знімки екрана, файли, пам'ять).
//   key <up|down|left|right|a|b> [мс]   натиснути кнопку        type <текст>     набрати на клавіатурі
//   shot                                 кадр екрана (hex)       mode <n>         відкрити екран
//   info | apps | cp <з>|<куди> | mv <з>|<куди>   (зручна оболонка — tools/voltix.py)
//   mem                                  пам'ять і задачі        pwr              INA226
//   ls <тека> | rm <файл> | mkdir <тека> | get <файл> | put <файл> <розмір>       файли
//   wifi <мережа>|<пароль>               підключитись            reboot | crash | bench | xfscan | format-xdisk
#include "sleep.h"
#include "usbdev.h"
#include "../voltix.h"
#include "clip.h"
#include "board.h"
#include "shell.h"
#include "net.h"
#include <WiFi.h>
#include "blehost.h"

#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <esp_heap_caps.h>
#include <freertos/task.h>
#include <esp_core_dump.h>
#include <esp_partition.h>

static char line[256]; static uint16_t len = 0;
static float frameMaxMs = 0, frameSumMs = 0; static uint32_t frameN = 0, slowN = 0;

// Викликає loop(): скільки триває корисна робота кадру (без очікування)
void usbFrameStat(float ms) { frameSumMs += ms; frameN++; if (ms > frameMaxMs) frameMaxMs = ms; if (ms > 25) slowN++; }

static int keyPin(const char* n) {
  static const char* const N[] = {"up", "down", "left", "right", "a", "b"};
  static const uint8_t P[] = {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B};
  for (int i = 0; i < 6; i++) if (!strcmp(n, N[i])) return P[i];
  return -1;
}

static void hexOut(const uint8_t* d, size_t n) {
  static const char H[] = "0123456789abcdef"; char b[129];
  for (size_t i = 0; i < n; i += 64) {
    size_t k = min((size_t)64, n - i);
    for (size_t j = 0; j < k; j++) { b[j * 2] = H[d[i + j] >> 4]; b[j * 2 + 1] = H[d[i + j] & 15]; }
    b[k * 2] = 0;
    for (uint32_t t = millis(); Serial.availableForWrite() < 140 && millis() - t < 200;) delay(1);   // не переповнювати буфер USB: зайве губиться
    Serial.println(b);
  }
}

static void mem() {
  Serial.printf("internal free %u, largest %u, min ever %u | psram free %u of %u, largest %u\n", (unsigned)memFreeInternal(),
    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
    (unsigned)memFreePsram(), (unsigned)memPsramSize(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
  Serial.printf("screen %s, %u fps, frame work avg %.1f ms, max %.1f ms, >25 ms: %u of %u | oled bus errors %u\n", modeName(currentMode), u8g2.fps(),
    frameN ? frameSumMs / frameN : 0, frameMaxMs, (unsigned)slowN, (unsigned)frameN, (unsigned)u8g2.busErrors());
  frameSumMs = frameMaxMs = 0; frameN = slowN = 0;
  static const char* const T[] = {"loopTask", "display", "audio", "web", "ai", "inet", "wifi", "tiT", "btController", "nimble_host", "snoop", "bhconn", "esp_timer", "IDLE0", "IDLE1"};
  for (const char* n : T) { TaskHandle_t h = xTaskGetHandle(n); if (h) Serial.printf("  %-13s stack left %u\n", n, (unsigned)uxTaskGetStackHighWaterMark(h)); }
  extern bool btEnabled();
#if !defined(GAMEOS_EMU)
  extern uint32_t btWorkerStackLeft, bhConnStackLeft; Serial.printf("bt stacks left: power %u, connect %u\n", (unsigned)btWorkerStackLeft, (unsigned)bhConnStackLeft);
#endif
  Serial.printf("wifi %d, ble %d, switch %d, uptime %u s, disk %s %u of %u KB\n", (int)netState(), (int)bleStackUp(), (int)btEnabled(), (unsigned)(millis() / 1000), boardDiskName(), (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024));
}

static void lsDir(const char* p) {
  File d = LittleFS.open(p);
  if (!d || !d.isDirectory()) { Serial.println("not a folder"); return; }
  for (File f = d.openNextFile(); f; f = d.openNextFile()) Serial.printf("%s %u %s\n", f.isDirectory() ? "d" : "f", (unsigned)f.size(), f.name());
}

static void getFile(const char* p) {
  File f = LittleFS.open(p);
  if (!f || f.isDirectory()) { Serial.println("no file"); return; }
  Serial.printf("size %u\n", (unsigned)f.size());
  static uint8_t b[64]; size_t n;
  while ((n = f.read(b, sizeof b)) > 0) { hexOut(b, n); esp_task_wdt_reset(); }
}

// Приймає файл шматками по 512 байт; після кожного відповідає «.» — ПК шле наступний
static void putFile(const char* p, uint32_t size) {
  char dir[96]; strlcpy(dir, p, sizeof dir);
  for (char* s = strchr(dir + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; LittleFS.mkdir(dir); *s = '/'; }
  File f = LittleFS.open(p, "w");
  if (!f) { Serial.println("cannot create"); return; }
  Serial.println("send");
  static uint8_t b[512]; uint32_t got = 0, t = millis(), crc = 0;
  while (got < size && millis() - t < 4000) {
    size_t want = min((uint32_t)sizeof b, size - got), k = 0;
    while (k < want && millis() - t < 4000) { int c = Serial.read(); if (c >= 0) { b[k++] = c; t = millis(); } else delay(1); }
    if (k < want) break;
    f.write(b, k); for (size_t i = 0; i < k; i++) crc = crc * 31 + b[i];
    got += k; t = millis(); Serial.print('.'); esp_task_wdt_reset();
  }
  f.close(); fsInvalidate();
  Serial.printf("\n%s %u %08x\n", got == size ? "saved" : "failed", (unsigned)got, (unsigned)crc);
}

#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
// Запит до власного веб-сервера зсередини приставки: перевірка без підключення ПК до її Wi-Fi
static void selfHttp(char* arg) {
  const char* m = "GET"; if (!strncmp(arg, "POST ", 5)) { m = "POST"; arg += 5; }
  char* body = strchr(arg, ' '); if (body) *body++ = 0;
  String ip = netApOn() ? netApIp() : netIp(); if (!ip.length()) { Serial.println("no network"); return; }
  WiFiClient c; uint32_t t = millis(); size_t n = 0; char head[400] = ""; size_t hn = 0;
  uiUnlock();                                              // обробникам потрібен інтерфейс, а ми зараз його тримаємо
  if (c.connect(ip.c_str(), 80, 3000)) {
    c.printf("%s %s HTTP/1.1\r\nHost: x\r\nContent-Type: text/plain\r\nContent-Length: %u\r\nConnection: close\r\n\r\n%s", m, arg, body ? (unsigned)strlen(body) : 0, body ? body : "");
    while ((c.connected() || c.available()) && millis() - t < 8000) { int v = c.read(); if (v < 0) { delay(1); continue; } n++; if (hn < sizeof head - 1) head[hn++] = v; }
    head[hn] = 0; c.stop();
  } else strcpy(head, "connect failed");
  uiLock();
  char* b = strstr(head, "\r\n\r\n"); *strpbrk(head, "\r\n\0") = 0; Serial.printf("%s | %u bytes, %u ms\n%s\n", head, (unsigned)n, (unsigned)(millis() - t), b ? b + 4 : "");
}
#endif

// Паспорт системи для tools/voltix.py: рядки «назва<TAB>значення»
bool btEnabled();
static void info() {
  const PowerInfo& p = powerInfo(); uint32_t up = millis() / 1000; static const char* const PWS[] = {"on battery", "plugged in", "charging"};
  Serial.printf("OS\tGameOS %s (built %s)\n", VOLTIX_VERSION, __DATE__);
  Serial.printf("Host\tVoltix Ultra, ESP32-S3 + ATmega32U4\n");
  Serial.printf("Kernel\tFreeRTOS %s, %u tasks\n", tskKERNEL_VERSION_NUMBER, (unsigned)uxTaskGetNumberOfTasks());
  Serial.printf("Uptime\t%uh %um %us\n", (unsigned)(up / 3600), (unsigned)(up / 60 % 60), (unsigned)(up % 60));
  Serial.printf("Screen\tSH1106 128x64, %u fps, %s\n", u8g2.fps(), modeName(currentMode));
  Serial.printf("CPU\tXtensa LX7 x2, %u MHz, %.0f C\n", (unsigned)getCpuFrequencyMhz(), temperatureRead());
  Serial.printf("Memory\t%u / %u KB, PSRAM %u / %u KB\n", (unsigned)((heap_caps_get_total_size(MALLOC_CAP_INTERNAL) - memFreeInternal()) / 1024), (unsigned)(heap_caps_get_total_size(MALLOC_CAP_INTERNAL) / 1024),
    (unsigned)((memPsramSize() - memFreePsram()) / 1024), (unsigned)(memPsramSize() / 1024));
  Serial.printf("Disk\t%u / %u KB, %s\n", (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024), boardDiskName());
  Serial.printf("Battery\t%d%%, %.2f V, %.0f mA, %s\n", p.percent, p.volts, fabsf(p.mA), PWS[p.state + 1]);
  Serial.printf("Network\t%s\n", netState() == NET_CONNECTED ? netIp().c_str() : netApOn() ? netApIp().c_str() : netRadioOn() ? "not connected" : "off");
  Serial.printf("Bluetooth\t%s\n", btEnabled() ? "on" : "off");
}

static void copyFile(char* arg, bool move) {
  char* to = strchr(arg, '|'); if (!to) { Serial.println("cp <from>|<to>"); return; } *to++ = 0;
  if (LittleFS.exists(to)) { Serial.println("already exists"); return; }
  if (move) { Serial.println(LittleFS.rename(arg, to) ? "moved" : "failed"); fsInvalidate(); return; }
  Serial.println(fileCopy(arg, to) ? "copied" : "failed");
}

static void crashInfo() {
  esp_core_dump_summary_t* s = (esp_core_dump_summary_t*)malloc(sizeof(esp_core_dump_summary_t)); if (!s) return;
  if (esp_core_dump_get_summary(s) == ESP_OK) {
    Serial.printf("crash in task %s, pc %08x, cause %u, addr %08x\n  backtrace:", s->exc_task, (unsigned)s->exc_pc, (unsigned)s->ex_info.exc_cause, (unsigned)s->ex_info.exc_vaddr);
    for (uint32_t i = 0; i < s->exc_bt_info.depth && i < 16; i++) Serial.printf(" %08x", (unsigned)s->exc_bt_info.bt[i]);
    Serial.println();
  } else Serial.println("no core dump");
  free(s);
}

static void bench() {
  uint8_t* b = (uint8_t*)malloc(4096); if (!b) return;
  for (int i = 0; i < 4096; i++) b[i] = i * 7 ^ (i >> 5);
  uint32_t t = millis(); File f = LittleFS.open("/.bench", "w");
  for (int i = 0; i < 64; i++) f.write(b, 4096); f.close(); uint32_t w = millis() - t;
  t = millis(); f = LittleFS.open("/.bench"); uint8_t* r = b; bool ok = true; int n = 0;
  while (f.available()) { f.read(r, 4096); for (int i = 0; i < 4096; i++) ok &= r[i] == (uint8_t)(i * 7 ^ (i >> 5)); n++; }
  uint32_t rd = millis() - t; f.close(); LittleFS.remove("/.bench"); free(b);
  Serial.printf("disk: write %u KB/s, read %u KB/s, %s (%d blocks)\n", (unsigned)(256000 / max(1u, w)), (unsigned)(256000 / max(1u, rd)), ok && n == 64 ? "data ok" : "DATA BAD", n);
}

extern uint32_t boardXfUsedSectors(uint32_t* total, uint32_t* first);
extern bool boardXfRead(uint32_t at, uint8_t* out, size_t n);
extern bool usbPromicro(const char* args);

static void run(char* s) {
  char* arg = strchr(s, ' '); if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = s + strlen(s);
  Serial.printf("> %s\n", s);
  if (!strcmp(s, "key")) {
    char* ms = strchr(arg, ' '); if (ms) *ms++ = 0;
    int p = keyPin(arg); if (p >= 0) keyRemote(p, true, ms ? atoi(ms) : 60); else Serial.println("key?");
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
  } else if (!strcmp(s, "http")) { selfHttp(arg);
#endif
  } else if (!strcmp(s, "ap")) { if (atoi(arg)) netApStart(); else netApStop();
  } else if (!strcmp(s, "type")) { kbInputText(arg); }
  else if (!strcmp(s, "shot")) hexOut(u8g2.lastFrame(), 1024);
  else if (!strcmp(s, "mode")) { if (*arg) { int m = atoi(arg); if (!isdigit(*arg)) { m = -1; for (int i = 0; i < MODE_COUNT; i++) if (!strcasecmp(modeName((GameMode)i), arg)) m = i; } if (m >= 0 && m < MODE_COUNT) navGo((GameMode)m); } Serial.printf("%d %s\n", currentMode, modeName(currentMode)); }
  else if (!strcmp(s, "sh")) {                                          // та сама оболонка, що й на екрані; власник кабелю підтверджує sudo сам, а пароль питає ПК
    String r = shellRun(arg); if (shellAct() == SA_SUDO) { if (!shellNeedPass()) { shellAuth(""); r = shellRun(!strcmp(arg, "su") ? "sudo -s" : arg); shellAct(); } else r = "PASSWORD\n"; }
    for (int i = 0; i < (int)r.length(); i += 200) { for (uint32_t t = millis(); Serial.availableForWrite() < 220 && millis() - t < 200;) delay(1); Serial.print(r.substring(i, i + 200)); }
    if (!r.endsWith("\n")) Serial.println();
  }
  else if (!strcmp(s, "sh-pass")) Serial.println(shellAuth(arg) ? "granted" : "wrong password");
  else if (!strcmp(s, "sh-prompt")) Serial.println(shellPrompt());
  else if (!strcmp(s, "home")) { extern void launcherReset(), toolsReset(), settingsReset(), btReset(); currentMode = MODE_MENU; keyConsumeAll(); launcherReset(); toolsReset(); settingsReset(); btReset(); }
  else if (!strcmp(s, "mem")) mem();
  else if (!strcmp(s, "info")) info();
  else if (!strcmp(s, "apps")) { for (int i = 0; i < MODE_COUNT; i++) if (i != MODE_FILES_VIEW && i != MODE_CONNECT && i != MODE_JAMMER) Serial.println(modeName(i)); }
  else if (!strcmp(s, "cp") || !strcmp(s, "mv")) copyFile(arg, *s == 'm');
  else if (!strcmp(s, "pwr")) { const PowerInfo& p = powerInfo(); Serial.printf("meter %d, %.3f V, %.1f mA (avg %.1f), state %d, %d%%, %d min, cap %u mAh\n", p.meter, p.volts, p.mA, p.mAavg, p.state, p.percent, p.minutes, vs.batCap); }
  else if (!strcmp(s, "ls")) lsDir(*arg ? arg : "/");
  else if (!strcmp(s, "rm")) { Serial.println(fileDelete(arg) ? "removed" : "cannot remove"); fsInvalidate(); }
  else if (!strcmp(s, "mkdir")) Serial.println(LittleFS.mkdir(arg) ? "ok" : "failed");
  else if (!strcmp(s, "get")) getFile(arg);
  else if (!strcmp(s, "put")) { char* z = strrchr(arg, ' '); if (z) { *z++ = 0; putFile(arg, strtoul(z, nullptr, 10)); uiPauseSkip(); } }
  else if (!strcmp(s, "wifi")) { char* p = strchr(arg, '|'); if (p) *p++ = 0; netConnect(arg, p ? p : nullptr); }
  else if (!strcmp(s, "crash")) crashInfo();
  else if (!strcmp(s, "bench")) bench();
  else if (!strcmp(s, "xfscan")) {
    uint32_t tot, first; uint32_t u = boardXfUsedSectors(&tot, &first);
    Serial.printf("external flash: %u of %u sectors not blank, first %d\n", (unsigned)u, (unsigned)tot, (int)first);
    if (u) { uint8_t b[64]; if (boardXfRead(first * 4096, b, 64)) hexOut(b, 64); }
  } else if (!strcmp(s, "format-xdisk")) Serial.println(boardDiskFormatExternal() ? "formatted" : "failed");
  else if (!strcmp(s, "pm")) usbPromicro(arg);
  else if (!strcmp(s, "off")) powerOff(atoi(arg));                       // off [с] — вимкнути; із числом сама увімкнеться
  else if (!strcmp(s, "usbpc")) { extern uint32_t usbPcUntil; usbPcUntil = millis() + max(3, atoi(arg)) * 1000; navGo(MODE_USBPC); }   // usbpc <с> — пульт по USB на стільки секунд, далі знову термінал
  else if (!strcmp(s, "reboot")) { Serial.flush(); settingsFlush(); delay(50); ESP.restart(); }
  else Serial.println("?");
  Serial.println("ok");
}

void usbConsoleBegin() { Serial.setRxBufferSize(4096); Serial.setTxBufferSize(2048); Serial.begin(115200); Serial.setTxTimeoutMs(60); }
void usbConsoleLoop() {
  if (vs.usbHost || usbPcActive()) return;
  for (int n = 0; n < 256; n++) {
    int c = Serial.read(); if (c < 0) return;
    if (c == '\n' || c == '\r') { line[len] = 0; if (len) { len = 0; run(line); } len = 0; }
    else if (len < sizeof line - 1) line[len++] = c;
  }
}
#else
void usbConsoleBegin() { Serial.begin(115200); }
void usbConsoleLoop() {}
void usbFrameStat(float) {}
#endif
