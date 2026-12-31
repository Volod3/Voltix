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
#include "disks.h"
#include "shell.h"
#include "pcterm.h"
#include "net.h"
#include "inet.h"
#include <WiFi.h>
#include "blehost.h"

#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <esp_heap_caps.h>
#include <freertos/task.h>
#include <esp_core_dump.h>
#include <esp_partition.h>

static char line[640]; static uint16_t len = 0;
static float frameMaxMs = 0, frameSumMs = 0; static uint32_t frameN = 0, slowN = 0;

// Викликає loop(): скільки триває корисна робота кадру (без очікування)
void usbFrameStat(float ms) { frameSumMs += ms; frameN++; if (ms > frameMaxMs) frameMaxMs = ms; if (ms > 25) slowN++; }

#if !defined(GAMEOS_EMU)
#if defined(BOARD_ULTRA)
#include "i2cbus.h"
#else
extern "C" volatile uint16_t busStuck, busNack, busLost, busSlow;      // busguard.c
#endif
#endif
// Самописець пригальмовувань: що саме затримало кадр довше ніж на 30 мс (команда jank); в іграх Arduboy екран чекає на кадр від чипа, там межа вища
static struct { uint32_t at; uint16_t ms; uint8_t mode; const char* what; } jk[32]; static uint32_t jkN = 0, jkT = 0;
void jankMark(const char* what) { uint32_t n = micros(); if (what && jkT && n - jkT > (*what == 'w' ? 50000 : currentMode == MODE_ARDUBOY ? 60000 : 30000)) jk[jkN++ % 32] = {millis(), (uint16_t)min(65535u, (unsigned)((n - jkT) / 1000)), (uint8_t)currentMode, what}; jkT = n; }
void jankIntro(uint32_t ms, uint32_t at) { jk[jkN++ % 32] = {at, (uint16_t)ms, (uint8_t)currentMode, "intro"}; }
// Чи справді пін буззера пищить: грає тон і рахує фронти на самому піні. buz [вихід 0..2] [номер EXP 1..5]
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <soc/gpio_struct.h>
#include <driver/gpio.h>
extern uint8_t buzPin, buzVol;
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
// Те саме, що отримав би телефон: пакети звуку підряд, перед кожним — довжина (2 байти). Окрема задача: гра тим часом іде
static void earTask(void* a) {
  const uint32_t sec = (uint32_t)(uintptr_t)a, cap = sec * 12000 + 4096; uint8_t* b = (uint8_t*)bigAlloc(cap); uint32_t n = 0, note, pack, notes = 0, waves = 0, late = 0, last = 0; static uint8_t m[EAR_MAX];
  if (b) {
    audioEarSet(true); audioEarStart(note, pack);
    for (const uint32_t t0 = millis(); millis() - t0 < sec * 1000; delay(8)) for (size_t k; (k = audioEarTake(note, pack, m)) > 0;) {
      if (m[0] == 3) notes += m[1]; else { waves++; if (last && millis() - last > 60) late++; last = millis(); }
      if (n + k + 2 < cap) { b[n++] = k; b[n++] = k >> 8; memcpy(b + n, m, k); n += k; }
    }
    audioEarSet(false); File f = LittleFS.open("/logs/ear.bin", "w"); if (f) { f.write(b, n); f.close(); } free(b);
    Serial.printf("ear: %u notes, %u sound packets, %u gaps, %u bytes\n", (unsigned)notes, (unsigned)waves, (unsigned)late, (unsigned)n);
  } else Serial.println("ear: no memory");
  vTaskDelete(nullptr);
}
static void earTest(int sec) { xTaskCreatePinnedToCore(earTask, "ear", 6144, (void*)(uintptr_t)sec, 1, nullptr, 0); }
#endif
static void buzTest(const char* a) {
  int o = -1, e = 0, keep = 0; sscanf(a, "%d %d %d", &o, &e, &keep); static const uint8_t E[5] = {PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5};
  if (e >= 1 && e <= 5) { buzPin = E[e - 1]; audioSetPins(buzPin, vs.auxPin); } if (o >= 0 && o <= 2) audioSetOutput((AudioOut)o); if (keep) { extern void saveSettings(); vs.audioOut = o; saveSettings(); settingsSave(); }
  audioStop(); delay(60); audioTone(1000, 400); delay(80);
  int n = 0; const uint32_t t = micros(); auto rd = [] { return buzPin < 32 ? GPIO.in >> buzPin & 1 : GPIO.in1.data >> (buzPin - 32) & 1; };
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[buzPin]); bool was = rd(); while (micros() - t < 200000) { bool v = rd(); if (v != was) { n++; was = v; } }
  Serial.printf("out %d (saved %u), pin %u, aux %u, vol %u, signal %u, driven %u, %d edges in 0.2 s\n", (int)audioOutput(), vs.audioOut, buzPin, vs.auxPin, buzVol, (unsigned)GPIO.func_out_sel_cfg[buzPin].func_sel,
    (unsigned)(buzPin < 32 ? GPIO.enable >> buzPin & 1 : GPIO.enable1.data >> (buzPin - 32) & 1), n);
}
#else
static void buzTest(const char*) {}
#endif

static void jankShow() {
#if DISPLAY_ASYNC
  { extern uint16_t displayLate[8][2]; extern uint8_t displayLateN; for (int i = 0; i < min<int>(8, displayLateN); i++) Serial.printf("%u.%02u s  screen got a frame %u ms late\n", displayLate[i][0] / 100, displayLate[i][0] % 100, displayLate[i][1]); displayLateN = 0; }
#endif
  for (uint32_t i = jkN > 32 ? jkN - 32 : 0; i < jkN; i++) { auto& j = jk[i % 32]; Serial.printf("%u.%03u s  %4u ms  %s: %s\n", (unsigned)(j.at / 1000), (unsigned)(j.at % 1000), j.ms, modeName((GameMode)j.mode), j.what); } jkN = 0; }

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
#if !defined(GAMEOS_EMU)
#if defined(BOARD_ULTRA)
  for (int i = 0; i < 2; i++) { volatile BusStat& b = busStat[i]; Serial.printf("%s bus: sent %u, no answer %u, late %u, longest %.1f ms\n", i ? "meter" : "screen", (unsigned)b.sent, (unsigned)b.nack, (unsigned)b.late, b.worstUs / 1000.0f); b.worstUs = 0; }
#else
  Serial.printf("screen bus: no answer %u, lost %u, too slow %u, stuck %u\n", busNack, busLost, busSlow, busStuck);
#endif
#endif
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
  char* b = strstr(head, "\r\n\r\n"); head[strcspn(head, "\r\n")] = 0; Serial.printf("%s | %u bytes, %u ms\n%s\n", head, (unsigned)n, (unsigned)(millis() - t), b ? b + 4 : "");
}
#endif

static void copyFile(char* arg, bool move) {
  char* to = strchr(arg, '|'); if (!to) { Serial.println("cp <from>|<to>"); return; } *to++ = 0;
  if (LittleFS.exists(to)) { Serial.println("already exists"); return; }
  if (move) { Serial.println(fileMove(arg, to) ? "moved" : "failed"); fsInvalidate(); return; }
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
  } else if (!strcmp(s, "scan")) {                       // scan — почати пошук мереж; далі та сама команда показує, як іде (назв не друкуємо)
    if (!strcmp(arg, "go")) netScanStart(); Serial.printf("scanning %d, found %d, age %u ms\n", netScanning(), netScanCount(), (unsigned)netScanAgeMs());
    for (int i = 0; i < netScanCount(); i++) if (const NetAP* a = netScanResult(i)) Serial.printf("%d:%d ", a->channel, a->rssi); Serial.println();
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
  } else if (!strcmp(s, "net")) {                        // net — останні запити по кроках; net <адреса> — завантажити й показати кроки
    if (*arg) { if (!inetFetch(arg, strstr(arg, ".hex") ? IJ_SHOP : IJ_WEB)) { Serial.println("busy"); return; } const InetJob j = strstr(arg, ".hex") ? IJ_SHOP : IJ_WEB; uiUnlock(); while (inetStatus(j) == IS_BUSY) delay(20); uiLock(); Serial.printf("%s%u bytes\n", inetStatus(j) == IS_OK ? "ok, " : (String(inetError(j)) + ", ").c_str(), (unsigned)inetBodyLen(j)); inetFree(j); }
    char b[40]; for (int i = 11; i >= 0; i--) if (const NetRec* r = netRec(i)) Serial.printf("%5us ago  %-28s %4d  dns %u, link %u%s, all %u ms, %u B%s%s\n", (unsigned)((millis() - r->at) / 1000), r->host, r->code, r->dns, r->link, r->warm ? " (kept)" : "", r->all, (unsigned)r->bytes, r->code == 200 ? "" : "  ", r->code == 200 ? "" : netWhy(r->code, b, sizeof b));
  } else if (!strcmp(s, "http")) { selfHttp(arg);
#endif
  } else if (!strcmp(s, "ap")) { if (atoi(arg)) netApStart(); else netApStop();
  } else if (!strcmp(s, "type")) { kbInputText(arg); }
  else if (!strcmp(s, "shot")) hexOut(u8g2.lastFrame(), 1024);
  else if (!strcmp(s, "mode")) { if (*arg) { int m = isdigit(*arg) ? atoi(arg) : -1; for (int i = 0; i < MODE_COUNT; i++) if (!strcasecmp(modeName((GameMode)i), arg)) m = i; if (m >= 0 && m < MODE_COUNT) navGo((GameMode)m); } Serial.printf("%d %s\n", currentMode, modeName(currentMode)); }
  else if (!strcmp(s, "sh") || !strncmp(s, "sh-", 3) || !strncmp(s, "ai-", 3) || !strcmp(s, "info")) {
    String r = pcCommand((String(s) + " " + arg).c_str());
    for (int i = 0; i < (int)r.length(); i += 200) { for (uint32_t t = millis(); Serial.availableForWrite() < 220 && millis() - t < 200;) delay(1); Serial.print(r.substring(i, i + 200)); }
    if (!r.endsWith("\n")) Serial.println();
  }
  else if (!strcmp(s, "open")) { extern void luaAppOpen(const char*); luaAppOpen(arg); }                       // open /games/Blocks.vgm
  else if (!strcmp(s, "home")) { extern void goHome(); goHome(); }
  else if (!strcmp(s, "mem")) { mem(); extern void tickGuardShow(); tickGuardShow(); }
  else if (!strcmp(s, "buz")) buzTest(arg);
  else if (!strcmp(s, "jank")) jankShow();
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
  else if (!strcmp(s, "ticklose")) { extern void tickGuardTest(int), tickGuardShow(); tickGuardTest(atoi(arg)); delay(400); tickGuardShow(); }      // ticklose 1|2: зупинити годинник ядра 0 — сторож має його оживити
  else if (!strcmp(s, "ear")) earTest(constrain(atoi(arg), 1, 20));                                    // ear <с>: послухати приставку замість телефона і зберегти почуте в /logs/ear.bin
  else if (!strcmp(s, "busjam")) { const int ms = constrain(atoi(arg), 1, 3000); uiUnlock(); busJam(ms); uiLock(); Serial.printf("jammed for %d ms\n", ms); }      // busjam <мс>: притиснути лінію екрана до нуля — перевірка, що після збою він сам оживає
#endif
  else if (!strcmp(s, "eco")) { extern int powerForce; powerForce = *arg ? atoi(arg) : -1; Serial.printf("cpu %u MHz\n", (unsigned)getCpuFrequencyMhz()); }
  else if (!strcmp(s, "apps")) { for (int i = 0; i < MODE_COUNT; i++) if (i != MODE_FILES_VIEW && i != MODE_CONNECT && i != MODE_JAMMER) Serial.println(modeName(i)); }
  else if (!strcmp(s, "cp") || !strcmp(s, "mv")) copyFile(arg, *s == 'm');
  else if (!strcmp(s, "pwr")) { const PowerInfo& p = powerInfo(); Serial.printf("meter %d, %.3f V, %.1f mA (avg %.1f), state %d, %d%%, %d min, cap %u mAh\n", p.meter, p.volts, p.mA, p.mAavg, p.state, p.percent, p.minutes, vs.batCap); }
  else if (!strcmp(s, "ls")) lsDir(*arg ? arg : "/");
  else if (!strcmp(s, "rm")) { Serial.println(fileDelete(arg) ? "removed" : "cannot remove"); fsInvalidate(); }
  else if (!strcmp(s, "mkdir")) { Serial.println(LittleFS.mkdir(arg) ? "ok" : "failed"); fsInvalidate(); }
  else if (!strcmp(s, "get")) getFile(arg);
  else if (!strcmp(s, "put")) { char* z = strrchr(arg, ' '); if (z) { *z++ = 0; putFile(arg, strtoul(z, nullptr, 10)); uiPauseSkip(); } }
  else if (!strcmp(s, "wifi") && !*arg) { char b[220]; netInfo(b, sizeof b); Serial.printf("%s\n%s\n", netState() == NET_CONNECTED ? netIp().c_str() : "not connected", b); }      // без назви мережі — лише стан: раніше скидало з'єднання
  else if (!strcmp(s, "wifi")) { char* p = strchr(arg, '|'); if (p) *p++ = 0; netConnect(arg, p ? p : nullptr); }
  else if (!strcmp(s, "crash")) { if (!strcmp(arg, "now")) abort(); if (!strcmp(arg, "hang")) { portDISABLE_INTERRUPTS(); for (;;) {} } crashInfo(); }      // crash now | hang — навмисна аварія: чи запишеться в журнал, де вона сталась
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
void jankMark(const char*) {}
#endif
