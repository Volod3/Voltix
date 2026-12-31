// GameOS — внутрішній диск /int і диск на роз'ємі EXP /sd (див. disks.h)
#include "../voltix.h"
#include "board.h"
#include "disks.h"
#include "clip.h"
#include "modpins.h"

#if HAS_PSRAM
static bool intOn = false; static volatile ExpDisk ex = EXP_NONE; static char what[24] = "";
bool isDiskRoot(const char* p) { return p && (!strcmp(p, "/int") || !strcmp(p, "/sd")); }

#if defined(GAMEOS_EMU)
extern std::string simFsRoot;
void disksBegin() { LittleFS.mkdir("/int"); intOn = true; if (getenv("EMU_SD")) { LittleFS.mkdir("/sd"); ex = EXP_OK; strcpy(what, "SD card 7.4 GB"); } }
static void sizes(bool sd, uint32_t& t, uint32_t& u) { t = sd ? 7761920 : 896; u = sd ? 1203400 : 24; }
void expDiskProbe() {} ExpDisk expDiskState() { return ex; } bool expDiskFormat() { return false; } void expPinTaken(uint8_t) {}
#else
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <esp_vfs_fat.h>
#include <diskio_impl.h>
#include <driver/gpio.h>
#include <soc/gpio_struct.h>
#include "spidisk.h"
static const char* const INT_AT = "/littlefs/int"; static const char* const SD_AT = "/littlefs/sd"; static const char* const INT_LABEL = "spiffs";

// ── Внутрішній диск ──────────────────────────────────────────────────────────
// Розділ у флеші самого ESP32. Поки працює зовнішній чип, він лежав без діла
static bool intLooksOurs() {                                    // на початку є мітка LittleFS — отже, там файли, і форматувати не можна
  const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, INT_LABEL); char b[16]; if (!p) return true;
  for (uint32_t at : {8u, 4096u + 8u}) if (esp_partition_read(p, at, b, 8) != ESP_OK || !memcmp(b, "littlefs", 8)) return true; return false;
}
void disksBegin() {
  if (boardDiskState() != DISK_OK || intOn) return;             // без зовнішнього чипа внутрішній і так головний
  LittleFS.mkdir("/int"); LittleFS.rmdir("/sd");                // теки-двері на головному диску; «/sd» лишилась би від карти, яку вже витягли
  esp_vfs_littlefs_conf_t c = {}; c.base_path = INT_AT; c.partition_label = INT_LABEL;
  intOn = esp_vfs_littlefs_register(&c) == ESP_OK;
  if (!intOn && !intLooksOurs()) { c.format_if_mount_failed = true; intOn = esp_vfs_littlefs_register(&c) == ESP_OK; }
  if (!intOn) LittleFS.rmdir("/int");
  if (vs.expDisk) expDiskProbe();                               // минулого разу карта була — шукаємо одразу
}

// ── Диск на EXP ──────────────────────────────────────────────────────────────
// Обидва апаратні SPI зайняті (екран Pro Micro і чип 16 МБ), тож піни смикає процесор: ~0.4 МБ/с, зате нічому не заважає.
struct Line { volatile uint32_t *set, *clr, *in; uint32_t m; };
static Line lSck, lMosi, lMiso, lCs; static uint8_t pins[4]; static volatile bool slow = true; static SpiDisk sd; static FATFS* fat = nullptr; static BYTE drv = 0xFF; static volatile bool gone = false;
static Line line(uint8_t p) { return p < 32 ? Line{&GPIO.out_w1ts, &GPIO.out_w1tc, &GPIO.in, 1u << p} : Line{&GPIO.out1_w1ts.val, &GPIO.out1_w1tc.val, &GPIO.in1.val, 1u << (p - 32)}; }
static uint8_t IRAM_ATTR bitIo(uint8_t v) {
  uint8_t r = 0; const bool s = slow;
  for (int i = 0; i < 8; i++, v <<= 1) { *(v & 0x80 ? lMosi.set : lMosi.clr) = lMosi.m; if (s) delayMicroseconds(3); *lSck.set = lSck.m; if (s) delayMicroseconds(3); r = r << 1 | !!(*lMiso.in & lMiso.m); *lSck.clr = lSck.m; }
  return r;
}
static bool pickPins() {                                        // звичайні чи вибрані людиною контакти, крім тих, де звук (modpins.h)
  if (!modReady(MG_DISK)) return false; static const ModPin P[4] = {MP_DSCK, MP_DMISO, MP_DMOSI, MP_DCS}; for (int i = 0; i < 4; i++) pins[i] = modGpio(P[i]); return true;
}
static void pinsOn() {
  lSck = line(pins[0]); lMiso = line(pins[1]); lMosi = line(pins[2]); lCs = line(pins[3]);
  for (int i : {0, 2, 3}) { digitalWrite(pins[i], i == 3); pinMode(pins[i], OUTPUT); digitalWrite(pins[i], i == 3); gpio_set_drive_capability((gpio_num_t)pins[i], GPIO_DRIVE_CAP_0); }      // знайомимось слабким струмом: там може бути зовсім не диск
  pinMode(pins[1], INPUT_PULLUP);
}
static void pinsOff() { for (uint8_t p : pins) { gpio_set_drive_capability((gpio_num_t)p, GPIO_DRIVE_CAP_DEFAULT); pinMode(p, INPUT); } }

static DSTATUS dInit(unsigned char) { return sd.kind && !gone ? 0 : STA_NOINIT; }
static DRESULT dRead(unsigned char, unsigned char* b, uint32_t s, unsigned n) { if (gone) return RES_NOTRDY; if (sd.read(b, s, n)) return RES_OK; gone = true; return RES_ERROR; }
static DRESULT dWrite(unsigned char, const unsigned char* b, uint32_t s, unsigned n) { if (gone) return RES_NOTRDY; if (sd.write(b, s, n)) return RES_OK; gone = true; return RES_ERROR; }
static DRESULT dCtl(unsigned char, unsigned char c, void* b) {
  switch (c) { case CTRL_SYNC: return RES_OK; case GET_SECTOR_COUNT: *(DWORD*)b = sd.sectors; return RES_OK; case GET_SECTOR_SIZE: *(WORD*)b = sd.secSize; return RES_OK; case GET_BLOCK_SIZE: *(DWORD*)b = 1; return RES_OK; }
  return RES_PARERR;
}
static bool fsUp() {
  static const ff_diskio_impl_t IO_ = {dInit, dInit, dRead, dWrite, dCtl}; char d[3] = "0:";
  if (drv == 0xFF) { if (ff_diskio_get_drive(&drv) != ESP_OK) { drv = 0xFF; return false; } ff_diskio_register(drv, &IO_); }
  d[0] = '0' + drv; if (!fat) { LittleFS.mkdir("/sd"); if (esp_vfs_fat_register(SD_AT, d, 5, &fat) != ESP_OK) { fat = nullptr; return false; } }
  return f_mount(fat, d, 1) == FR_OK;
}
static void fsDown() {
  if (fat) { char d[3] = {(char)('0' + drv), ':', 0}; f_mount(nullptr, d, 0); esp_vfs_fat_unregister_path(SD_AT); fat = nullptr; LittleFS.rmdir("/sd"); }
  if (drv != 0xFF) { ff_diskio_unregister(drv); drv = 0xFF; } sd.kind = SpiDisk::NONE;
}
static void remember(bool on) { if (vs.expDisk != on) { vs.expDisk = on; settingsSave(); } }
static volatile bool working = false, freeOk = false; static volatile uint32_t freeK = 0; static ExpDisk before = EXP_NONE;
static bool countFree() { DWORD n = 0; FATFS* f = nullptr; const char d[3] = {(char)('0' + drv), ':', 0}; if (f_getfree(d, &n, &f) != FR_OK) return false; freeK = (uint32_t)((uint64_t)n * f->csize * sd.secSize >> 10); return true; }
static void probeTask(void*) {
  freeOk = false;
  if (!pickPins()) ex = EXP_PINS;
  else {
    slow = true; gone = false; pinsOn();
    sd.io = bitIo; sd.cs = [](bool low) { *(low ? lCs.clr : lCs.set) = lCs.m; }; sd.ms = [] { return (uint32_t)millis(); }; sd.nap = [] { vTaskDelay(1); }; sd.fast = [](bool on) { slow = !on; };
    if (!sd.begin()) { fsDown(); pinsOff(); ex = EXP_NONE; }
    else {
      for (int i : {0, 2, 3}) gpio_set_drive_capability((gpio_num_t)pins[i], GPIO_DRIVE_CAP_DEFAULT);
      const uint32_t mb = (uint64_t)sd.sectors * sd.secSize >> 20; if (mb >= 1000) snprintf(what, sizeof what, "%s %.1f GB", sd.kind == SpiDisk::SD ? "SD card" : "Flash", mb / 1024.0f); else snprintf(what, sizeof what, "%s %u MB", sd.kind == SpiDisk::SD ? "SD card" : "Flash chip", (unsigned)mb);
      ex = fsUp() ? EXP_OK : EXP_BLANK; remember(true);
    }
  }
  if (ex != before) fsInvalidate();                            // нічого не змінилось — не змушуємо всіх перечитувати теки
  if (ex == EXP_OK) freeOk = countFree();                      // на великій карті перший підрахунок — секунди, тому тут, а не в екрані
  working = false; vTaskDelete(nullptr);
}
void expDiskProbe() {
  if (working || boardDiskState() != DISK_OK) return;
  if (ex == EXP_OK || ex == EXP_BLANK) { if (!gone && sd.alive()) return; fsDown(); pinsOff(); ex = EXP_NONE; fsInvalidate(); }      // витягли — двері зачиняються
  if (audioLentAny()) { ex = EXP_PINS; return; }
  before = ex; working = true; ex = EXP_BUSY; if (xTaskCreatePinnedToCore(probeTask, "expdisk", 6144, nullptr, 1, nullptr, 0) != pdPASS) { working = false; ex = EXP_NONE; }
}
ExpDisk expDiskState() { return ex; }
bool expDiskFormat() {
  if (ex != EXP_BLANK && ex != EXP_OK) return false; void* w = malloc(4096); if (!w) return false; char d[3] = {(char)('0' + drv), ':', 0};
  esp_task_wdt_reset(); const FRESULT r = f_mkfs(d, sd.kind == SpiDisk::NOR ? FM_FAT | FM_SFD : FM_ANY, 0, w, 4096); free(w); esp_task_wdt_reset();
  const bool ok = r == FR_OK && fsUp(); ex = ok ? EXP_OK : EXP_BLANK; fsInvalidate(); return ok;
}
void expPinTaken(uint8_t pin) {
  if (working && ex == EXP_OK) gone = true;                     // саме рахує вільне місце — нехай кидає
  for (int i = 0; i < 100 && working; i++) delay(20);
  if (ex != EXP_OK && ex != EXP_BLANK) return; bool mine = pin == 255; for (uint8_t p : pins) mine |= p == pin; if (!mine) return;
  fsDown(); pinsOff(); ex = EXP_NONE; fsInvalidate(); uiToast("EXP disk is off now", ICON_FOLDER, 1600);
}
static void sizes(bool isSd, uint32_t& t, uint32_t& u) {
  t = u = 0;
  if (!isSd) { size_t a = 0, b = 0; esp_littlefs_info(INT_LABEL, &a, &b); t = a / 1024; u = b / 1024; return; }
  t = (uint32_t)((uint64_t)sd.sectors * sd.secSize >> 10); static uint32_t gen = 0; if (freeOk && gen != fsGen) { gen = fsGen; countFree(); }      // далі FatFs сам веде лік, тож це миттєво
  u = !freeOk ? DISK_COUNTING : t > freeK ? t - freeK : 0;
}
#endif

const char* expDiskWhat() { return what; }
bool expDiskOn() { return ex == EXP_OK || ex == EXP_BLANK || ex == EXP_BUSY; }
int disksList(DiskInfo* d, int max) {
  int n = 0; if (n < max) d[n++] = {boardDiskName(), "/", (uint32_t)(fsTotalCached() / 1024), (uint32_t)(fsUsedCached() / 1024)};
  if (intOn && n < max) { d[n] = {"Internal", "/int", 0, 0}; sizes(false, d[n].totalK, d[n].usedK); n++; }
  if (ex == EXP_OK && n < max) { d[n] = {what, "/sd", 0, 0}; sizes(true, d[n].totalK, d[n].usedK); n++; }
  return n;
}
#endif

static int diskOf(const char* p) { return !HAS_PSRAM ? 0 : !strncmp(p, "/int", 4) && (!p[4] || p[4] == '/') ? 1 : !strncmp(p, "/sd", 3) && (!p[3] || p[3] == '/') ? 2 : 0; }
uint32_t diskFreeFor(const char* path) {
#if HAS_PSRAM
  const int k = diskOf(path); if (k) { DiskInfo d[3]; int n = disksList(d, 3); for (int i = 0; i < n; i++) if (diskOf(d[i].path) == k) return min(4000000u, (unsigned)(d[i].usedK == DISK_COUNTING ? d[i].totalK : d[i].totalK > d[i].usedK ? d[i].totalK - d[i].usedK : 0)) * 1024; return 0; }
#endif
  return fsFreeCached();
}
bool fileMove(const char* a, const char* b) {
  if (isDiskRoot(a)) return false; if (diskOf(a) == diskOf(b)) return LittleFS.rename(a, b);
  return fileCopy(a, b) && fileDelete(a);                       // інший диск: копія, і лише коли вона вдалась — прибрати оригінал
}
