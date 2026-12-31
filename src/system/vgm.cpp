// Voltix — ігри рідним кодом у файлах (опис — vgm.h)
#include "../voltix.h"
#include "board.h"
#include "vgm.h"
#if !defined(GAMEOS_EMU)
#include <esp_heap_caps.h>
#if defined(BOARD_ULTRA)
#include <esp32s3/rom/cache.h>
#else
#include <esp_partition.h>
#include <esp_spi_flash.h>
static spi_flash_mmap_handle_t rom = 0;                              // відкрите вікно у флеш, коли код гри лежить там
#endif
extern "C" { extern const uint32_t voltixAbi[]; extern const uint32_t voltixAbiN; }
#endif
static const uint8_t CHIP = HAS_PSRAM ? 1 : 0;
static char path[FS_PATH] = ""; static bool fresh = false; static GameMode from = MODE_GAMES;
static void (*fRun)() = nullptr; static void (*fReset)() = nullptr;

bool vgmIs(const char* p) { const size_t l = strlen(p); return l > 4 && !strcasecmp(p + l - 4, ".vgm"); }
static const char* fits(const VgmHead& h) {
  if (memcmp(h.magic, "VGM1", 4)) return "Not a Voltix game"; if (h.chip != CHIP) return HAS_PSRAM ? "Made for the light one" : "Made for the Ultra";
  if (h.gen != VGM_GEN) return h.gen > VGM_GEN ? "Update the firmware" : "Download it again";
#if !defined(GAMEOS_EMU)
  if (h.imports > voltixAbiN) return "Update the firmware";
#endif
  return nullptr;
}
bool vgmHead(File& f, VgmHead& h) {
  if (f.read((uint8_t*)&h, sizeof h) != sizeof h || memcmp(h.magic, "VGM1", 4)) { memset(&h, 0, sizeof h); return false; }
  h.id[11] = h.name[24] = h.hint[32] = h.ver[9] = h.about[199] = 0; return true;
}
static uint32_t crcAdd(uint32_t c, const uint8_t* b, size_t n) {
  static const uint32_t T[16] = {0, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  while (n--) { c ^= *b++; c = c >> 4 ^ T[c & 15]; c = c >> 4 ^ T[c & 15]; } return c;
}
const char* vgmBad(const char* p) {
  File f = LittleFS.open(p, "r"); VgmHead h; if (!f || !vgmHead(f, h)) return "File is damaged"; if (const char* e = fits(h)) return e;
  uint8_t* b = (uint8_t*)malloc(1024); if (!b) return "Not enough memory"; uint32_t c = ~0u; for (int n; (n = f.read(b, 1024)) > 0;) c = crcAdd(c, b, n); free(b); return ~c == h.crc ? nullptr : "File is damaged";
}
const char* vgmPath() { return path; }

#if defined(GAMEOS_EMU)
// Емулятор: усі ігри вже зібрані разом із прошивкою, файл лише каже, яку з них відкрити
#define G(n) extern void game##n##Reset(), game##n##Run()
G(Space); G(Arkanoid); G(Hopper); G(Blocks); G(2048); G(Bunker); G(Shahed); G(Fishing); G(Parkour);
static const struct { const char* id; void (*reset)(); void (*run)(); } ALL[] = {{"space", gameSpaceReset, gameSpaceRun}, {"arkanoid", gameArkanoidReset, gameArkanoidRun}, {"hopper", gameHopperReset, gameHopperRun}, {"blocks", gameBlocksReset, gameBlocksRun},
  {"2048", game2048Reset, game2048Run}, {"bunker", gameBunkerReset, gameBunkerRun}, {"shahed", gameShahedReset, gameShahedRun}, {"fishing", gameFishingReset, gameFishingRun}, {"parkour", gameParkourReset, gameParkourRun}};
void vgmClose() { fRun = fReset = nullptr; path[0] = 0; }
static const char* load(const char* p) {
  File f = LittleFS.open(p, "r"); VgmHead h; if (!f || !vgmHead(f, h)) return "File is damaged"; if (const char* e = fits(h)) return e;
  for (auto& g : ALL) if (!strcmp(g.id, h.id)) { fRun = g.run; fReset = g.reset; return nullptr; } return "File is damaged";
}
#else
static uint32_t* code = nullptr; static uint8_t* data = nullptr;      // code — де лежить код (на Ultra — адреса для запису)
static uint32_t at = 0;                                               // …і звідки він виконується
void vgmClose() {
  fRun = fReset = nullptr; path[0] = 0; heap_caps_free(code); heap_caps_free(data); code = nullptr; data = nullptr;
#if !HAS_PSRAM
  if (rom) spi_flash_munmap(rom); rom = 0;
#endif
}
// Кожне місце з адресою містить: старші 2 біти — що це (1 код, 2 дані, 3 прошивка), решта — зсув; для прошивки — номер у таблиці (12 біт) і зсув від нього (18 біт, від −32 КБ)
static uint32_t real(uint32_t v) { const uint32_t o = v & 0x3FFFFFFF; switch (v >> 30) { case 1: return at + o; case 2: return (uint32_t)data + o; case 3: return voltixAbi[o >> 18] + (o & 0x3FFFF) - 0x8000; } return o; }
static bool patch(File& f, uint32_t n, uint32_t* base, uint32_t words) {      // список місць: крок у словах, 255 — «ще далі»
  uint8_t b[128]; uint32_t w = 0; while (n) { const int k = f.read(b, min<uint32_t>(n, sizeof b)); if (k <= 0) return false; n -= k; for (int i = 0; i < k; i++) { w += b[i]; if (b[i] == 255) continue; if (w >= words) return false; base[w] = real(base[w]); } } return true;
}
#if !HAS_PSRAM
// Велика гра на лайтовій платі виконується просто з флешу: з розділу на 64 КБ під знімок збою, яким тут ніхто не користується (slim.cpp). Оперативка лишається для Wi-Fi і гри вдвох.
// Сектор переписуємо, лише коли він справді інший, — флеш не зношується від кожного запуску
static const char* toFlash(const char* p, File& f, const VgmHead& h) {
  const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr); const void* m;
  if (!part || part->address & 0xFFFF || h.text > part->size || esp_partition_mmap(part, 0, part->size, SPI_FLASH_MMAP_INST, &m, &rom) != ESP_OK) return "Not enough memory"; at = (uint32_t)m;
  File q = LittleFS.open(p, "r"); q.seek(sizeof h + VGM_COVER + h.text + h.data); uint32_t left = h.relText, w = 0; uint8_t rb[64]; int rn = 0, ri = 0; bool ok = true, pic = false;
  auto next = [&]() -> uint32_t { while (true) { if (ri == rn) { if (!left) return ~0u; rn = q.read(rb, min<uint32_t>(left, sizeof rb)); ri = 0; if (rn <= 0) { ok = false; return ~0u; } left -= rn; } const uint8_t s = rb[ri++]; w += s; if (s != 255) return w; } };
  uint32_t *b = (uint32_t*)malloc(4096), *old = (uint32_t*)malloc(4096), k = next(); const char* e = b && old ? nullptr : "Not enough memory";
  for (uint32_t o = 0; !e && o < h.text; o += 4096) {
    const uint32_t n = min<uint32_t>(4096, h.text - o); memset(b, 255, 4096); if (f.read((uint8_t*)b, n) != n) { e = "File is damaged"; break; } for (; k < (o + n) / 4; k = next()) b[k - o / 4] = real(b[k - o / 4]);
    if (esp_partition_read(part, o, old, 4096) != ESP_OK || memcmp(old, b, 4096)) {      // під час запису — обкладинка гри і смужка
      if (!pic) { pic = true; const size_t was = f.position(); f.seek(sizeof h); f.read(u8g2.getBufferPtr(), VGM_COVER); f.seek(was); } u8g2.setDrawColor(0); u8g2.drawBox(0, 54, 128, 10); u8g2.setDrawColor(1); uiBar(4, 57, 120, 5, (float)(o + n) / h.text); u8g2.sendBuffer();
      if (esp_partition_erase_range(part, o, 4096) != ESP_OK || esp_partition_write(part, o, b, 4096) != ESP_OK) e = "Cannot write the file"; yield(); }
    for (uint32_t i = 0; !e && i < n / 4; i++) if (((volatile uint32_t*)at)[o / 4 + i] != b[i]) e = "Cannot write the file";      // читаємо так само, як читатиме процесор
  }
  free(b); free(old); return e ? e : ok && k == ~0u ? nullptr : "File is damaged";
}
#endif
static const char* load(const char* p) {
  File f = LittleFS.open(p, "r"); VgmHead h; if (!f || !vgmHead(f, h)) return "File is damaged"; if (const char* e = fits(h)) return e;
  if ((h.text | h.data) & 3 || h.text > 200000 || h.data > 200000 || h.bss > 200000 || h.reset >= h.text || h.run >= h.text || h.ctors + h.nCtors * 4 > h.data || f.size() != sizeof h + VGM_COVER + h.text + h.data + h.relText + h.relData) return "File is damaged";
#if HAS_PSRAM
  code = (uint32_t*)heap_caps_malloc(h.text + 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); at = (uint32_t)code + (0x42000000 - 0x3C000000);      // та сама сторінка PSRAM, лише видима шиною команд
#else
  if (h.text < 30000) code = (uint32_t*)heap_caps_malloc(h.text + 32, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT); at = (uint32_t)code;      // сюди можна писати лише цілими словами
#endif
  data = (uint8_t*)heap_caps_calloc(1, h.data + h.bss + 16, HAS_PSRAM ? MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT : MALLOC_CAP_8BIT); if (!data) return "Not enough memory";
  f.seek(sizeof h + VGM_COVER);
#if !HAS_PSRAM
  if (!code) { if (const char* e = toFlash(p, f, h)) return e; if (f.read(data, h.data) != h.data || !f.seek(h.relText, SeekCur)) return "File is damaged"; } else
#endif
  { uint32_t* const b = (uint32_t*)malloc(1024); if (!code || !b) { free(b); return "Not enough memory"; }
    bool ok = true; for (uint32_t o = 0; ok && o < h.text;) { const int k = f.read((uint8_t*)b, min<uint32_t>(1024, h.text - o)); if (k <= 0 || k & 3) { ok = false; break; } for (int i = 0; i < k / 4; i++) code[o / 4 + i] = b[i]; o += k; } free(b);
    if (!ok || f.read(data, h.data) != h.data || !patch(f, h.relText, code, h.text / 4)) return "File is damaged"; }
  if (!patch(f, h.relData, (uint32_t*)data, h.data / 4)) return "File is damaged";
#if HAS_PSRAM
  Cache_WriteBack_Addr((uint32_t)code, h.text + 32); Cache_Invalidate_Addr(at & ~31u, h.text + 64);
#endif
  __asm__ __volatile__("memw\nisync"); for (uint32_t i = 0; i < h.nCtors; i++) ((void (*)())((uint32_t*)(data + h.ctors))[i])();
  fReset = (void (*)())(at + h.reset); fRun = (void (*)())(at + h.run); return nullptr;
}
#endif

const char* vgmOpen(const char* p) {
  extern int luaAppsRunning(); char want[FS_PATH]; strlcpy(want, p, sizeof want); vgmClose(); if (const char* e = load(want)) { vgmClose(); return e; }
  { extern void gPauseDrop(); gPauseDrop(); } strcpy(path, want); fresh = true; from = currentMode == MODE_MYGAMES ? MODE_MYGAMES : MODE_GAMES; if (currentMode != MODE_NATIVE) navGo(MODE_NATIVE); return nullptr;
}
void vgmRun() {
  if (!fRun) { currentMode = MODE_GAMES; return; } if (fresh) { fresh = false; fReset(); } fRun();
  if (currentMode == MODE_GAMES) currentMode = from;           // гра знає лише меню Games; відкрили з My games — туди й повертаємось
}
// Вийшли з гри — пам'ять вільна. Не одразу: сон чи сповіщення повертають у гру там, де зупинились
void vgmIdle() { static uint32_t out = 0; if (!path[0] || currentMode == MODE_NATIVE) { out = 0; return; } if (!out) out = uiStamp(); if (millis() - out > 700) { vgmClose(); out = 0; } }
