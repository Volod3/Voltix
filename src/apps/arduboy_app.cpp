// GameOS — емулятор Arduboy (ATmega32u4 @ 16 МГц + SSD1306 128×64)
// ──────────────────────────────────────────────────────────────────────────────
// Ігри — файли .hex у папці /arduboy (завантажити через веб-меню → Files).
// Емулюється: усі інструкції AVR, що їх генерує avr-gcc; таймери 0/1/3 з перериваннями
// (millis, звук); SPI-дисплей (кадр копіюється прямо в буфер екрана — розкладка та сама);
// кнопки Arduboy; EEPROM (зберігається поруч із грою, *.eep); АЦП (для випадкових чисел).
// Звук: рахуємо, як часто «смикається» пін динаміка, і граємо цю частоту на буззері/AUX.
// Вихід з гри — утримати A + B півтори секунди.
// Швидкість: на приставці процесор Arduboy емулюється на ядрі 0 з прив'язкою до реального
// часу (рівно 16 МГц), а ядро 1 лише виводить готові кадри на екран — тож відправка кадру
// по I2C більше не гальмує гру, і темп ідентичний справжньому Arduboy.
#include "../voltix.h"
#include "../system/board.h"
#include "../system/promicro.h"
#include "../system/pics.h"
#include "../system/downloads.h"
#if HAS_ARDUBOY
#pragma GCC optimize("O2")             // гарячий цикл інтерпретатора — найшвидший код
// У IRAM лежить лише runCycles (зібраний з -Os, ~7 КБ) — без промахів кешу флешу. Якщо лінкер скаже
// «iram0_0_seg overflowed» — додайте у build_flags: -DARDUBOY_NO_IRAM
#if !defined(ARDUBOY_NO_IRAM) && !defined(GAMEOS_EMU)
#define HOT IRAM_ATTR
#else
#define HOT
#endif
#define INL static inline __attribute__((always_inline))
static void emuStart(); static void emuStop();

// ═══════════════════════════ Процесор ═══════════════════════════════════════
static uint8_t* flash = nullptr;      // 32 КБ програми
static uint8_t* ram = nullptr;        // 0x000..0xAFF: регістри, I/O, 2.5 КБ SRAM
static uint8_t* eep = nullptr;        // 1 КБ EEPROM
static uint8_t* opc = nullptr;        // 16 К номерів операцій (попередньо розібрана програма)
static const int RAMSZ = 0xB00;
static uint16_t pc, sp;
static uint8_t sreg;
static uint32_t cyc;                  // лічильник тактів у поточному відрізку
static bool irqPending = false, eepDirty = false;

// таймери
static uint32_t t0acc, t0per, t1acc, t1per, t3acc, t3per;
INL uint16_t presc(uint8_t cs) { switch (cs & 7) { case 1: return 1; case 2: return 8; case 3: return 64; case 4: return 256; case 5: return 1024; default: return 0; } }

// дисплей
static uint8_t oCol, oPage, oC0 = 0, oC1 = 127, oP0 = 0, oP1 = 7, oCmdArgs = 0, oCmd = 0;
static uint8_t vram[1024], front[1024];        // кадр, що малюється, і готовий кадр
static volatile uint32_t frameSeq = 0; static uint32_t shownSeq = 0;
extern bool invertColors;
static volatile int16_t pendingContrast = -1; static volatile int16_t pendingInvert = -1;   // команди дисплея — виконує ядро 1

// звук
static volatile uint32_t toggles = 0;
static uint8_t lastPortC = 0;

enum { C_ = 0, Z_ = 1, N_ = 2, V_ = 3, S_ = 4, H_ = 5, T_ = 6, I_ = 7 };
#define FLAG(b) ((sreg >> (b)) & 1)
#define SETF(b, v) (sreg = (v) ? (sreg | (1 << (b))) : (sreg & ~(1 << (b))))
#define R ram                      // регістри r0..r31 = ram[0..31]

INL uint16_t fw(uint16_t a) { a &= 0x3FFF; return flash[a * 2] | (flash[a * 2 + 1] << 8); }   // слово програми

static void timersSync(); static void timersNext();
static void timersRecalc() {
  timersSync();
  uint16_t p0 = presc(ram[0x45]);
  t0per = p0 ? 256u * p0 : 0;
  uint16_t p1 = presc(ram[0x81]);
  bool ctc1 = (ram[0x81] & 0x18) == 0x08;
  t1per = (p1 && ctc1) ? ((ram[0x88] | (ram[0x89] << 8)) + 1u) * p1 : 0;
  uint16_t p3 = presc(ram[0x91]);
  bool ctc3 = (ram[0x91] & 0x18) == 0x08;
  t3per = (p3 && ctc3) ? ((ram[0x98] | (ram[0x99] << 8)) + 1u) * p3 : 0;
  timersNext();
}

// Таймери рахуються «ліниво»: tick() лише додає такти й порівнює з найближчою подією (nextEv);
// самі лічильники пересуваються разом, коли подія настала або коли хтось читає/пише таймер.
static uint32_t tsync = 0, nextEv = 0xFFFFFFFFu;
static inline uint32_t remain(uint32_t per, uint32_t acc) { return acc >= per ? 1 : per - acc; }
static void timersNext() {
  uint32_t m = 0xFFFFFFFFu;
  if (t0per) m = min(m, remain(t0per, t0acc));
  if (t1per) m = min(m, remain(t1per, t1acc));
  if (t3per) m = min(m, remain(t3per, t3acc));
  nextEv = m == 0xFFFFFFFFu ? m : cyc + m;
}
static void timersSync() {
  uint32_t dl = cyc - tsync; tsync = cyc;
  if (dl) {
    if (t0per && (t0acc += dl) >= t0per) { t0acc %= t0per; ram[0x35] |= 1; if (ram[0x6E] & 1) irqPending = true; }
    if (t1per && (t1acc += dl) >= t1per) { t1acc %= t1per; ram[0x36] |= 2; if (ram[0x6F] & 2) irqPending = true; }
    if (t3per && (t3acc += dl) >= t3per) { t3acc %= t3per; ram[0x38] |= 2; if (ram[0x71] & 2) irqPending = true; }
  }
  timersNext();
}
INL void tick(uint32_t n) { cyc += n; if (cyc >= nextEv) timersSync(); }

// Кнопки опитуються раз на відрізок (~2 мс), а не при кожному читанні PINx.
// Перші 0.4 с гра бачить затиснутий ВПРАВО: бібліотека Arduboy2 тоді пропускає напис ARDUBOY, а гра починається на ~2 с раніше
static volatile uint32_t cycTot = 0; static uint32_t bootAt = 0;      // усього виконано тактів AVR; коли скинуто процесор
static bool bB, bA, bU, bR, bL, bD;
static void readButtons() { bB = keyRawDown(BTN_B); bA = keyRawDown(BTN_A); bU = keyRawDown(BTN_UP); bR = keyRawDown(BTN_RIGHT) || (!vs.abLogo && cycTot - bootAt < 6400000u); bL = keyRawDown(BTN_LEFT); bD = keyRawDown(BTN_DOWN); }


static uint8_t oMode = 0;               // 0 — рядками, 1 — стовпцями (Starduino), 2 — сторінками
static bool oSeg = false, oCom = false; // віддзеркалення екрана: команди A0 і C0
static int oDirty = 0;                  // байтів намальовано після останнього готового кадру
static bool oPaged = false; static uint8_t oPages = 0;      // гра сама вказує сторінки командами B0..B7 (ZooEscape — знизу вгору): кадр готовий, коли намальовано всі вісім
static void frameDone() {
  if (oSeg || oCom) for (int i = 0; i < 1024; i++) { uint8_t v = vram[oCom ? (7 - (i >> 7)) * 128 + (i & 127) : i]; if (oCom) v = (v * 0x0202020202ULL & 0x010884422010ULL) % 1023; front[oSeg ? (i & ~127) | (127 - (i & 127)) : i] = v; }
  else memcpy(front, vram, 1024);
  frameSeq++; oDirty = 0; oPaged = false; oPages = 0;
}
static void oledByte(uint8_t b) {
  bool data = ram[0x2B] & 0x10;          // PD4 = D/C
  if (!data) {
    if (oCmdArgs) {
      oCmdArgs--;
      if (oCmd == 0x21) { if (oCmdArgs == 1) oC0 = b & 127; else { oC1 = b & 127; oCol = oC0; } }
      else if (oCmd == 0x22) { if (oCmdArgs == 1) { if (oDirty && (b & 7) < oP0) frameDone(); oP0 = b & 7; } else { oP1 = b & 7; oPage = oP0; } }      // порти з Gamebuino малюють вікно 84×48 посторінково: знову перша сторінка — кадр готовий
      else if (oCmd == 0x81) pendingContrast = b;
      else if (oCmd == 0x20) { oMode = b & 3; }
      return;
    }
    oCmd = b;
    if ((b & 0xF8) == 0xB0) { oPage = b & 7; oPaged = true; return; }      // B0..B7 — сторінка, 00..0F/10..1F — колонка: за описом це для page-режиму, але справжній екран слухається завжди
    if (b < 0x10) { oCol = (oCol & 0x70) | b; return; }
    if (b < 0x20) { oCol = (oCol & 0x0F) | ((b & 7) << 4); return; }
    switch (b) {
      case 0x21: case 0x22: oCmdArgs = 2; break;
      case 0x81: case 0xD5: case 0xA8: case 0xD3: case 0x8D: case 0xD9: case 0xDB: case 0x20: case 0xDA: oCmdArgs = 1; break;
      case 0xA6: case 0xA7: pendingInvert = b; break;
      case 0xA0: case 0xA1: oSeg = b == 0xA0; break;
      case 0xC0: case 0xC8: oCom = b == 0xC0; break;
      default: break;
    }
    return;
  }
  vram[oPage * 128 + oCol] = b; oDirty++;
  if (oMode == 2) { if (++oCol > 127) oCol = 127; if (oPage == 7 && oCol == 127) frameDone(); return; }
  if (oMode == 1) { if (++oPage > oP1) { oPage = oP0; if (++oCol > oC1) { oCol = oC0; frameDone(); } } return; }
  if (++oCol > oC1) {
    oCol = oC0; oPages |= 1 << oPage; const bool all = oPages == 0xFF;
    if (++oPage > oP1) { oPage = oP0; if (!oPaged) { frameDone(); return; } }
    if (oPaged && all) frameDone();
  }
}

static uint8_t ioRead(uint16_t a) {
  switch (a) {
    case 0x23: return bB ? 0xEF : 0xFF;                                    // PINB: B = PB4
    case 0x2C: return bA ? 0xBF : 0xFF;                                    // PINE: A = PE6
    case 0x2F: return 0xFF & ~((bU << 7) | (bR << 6) | (bL << 5) | (bD << 4));
    case 0x46: { timersSync(); uint16_t p = presc(ram[0x45]); return p ? (uint8_t)(t0acc / p) : ram[0x46]; }
    case 0x84: { timersSync(); uint16_t p = presc(ram[0x81]); return p ? (uint8_t)(t1acc / p) : 0; }
    case 0x85: { timersSync(); uint16_t p = presc(ram[0x81]); return p ? (uint8_t)((t1acc / p) >> 8) : 0; }
    case 0x4D: return 0x80;                                                       // SPSR: SPIF — передача завжди готова
    case 0x49: return ram[0x49] | 1;                                              // PLLCSR: PLL «захопився»
    case 0x5D: return sp & 0xFF;
    case 0x5E: return sp >> 8;
    case 0x5F: return sreg;
    case 0x78: return esp_random() & 0xFF;                                        // ADCL — шум для випадкових чисел
    case 0x79: return esp_random() & 3;
    case 0x7A: return ram[0x7A] & ~0x40;                                          // ADSC: перетворення одразу готове
    case 0xD8: return 0x20;                                                       // USBSTA: «не підключено»
  }
  return ram[a];
}

static void speakerCheck(uint8_t nv) {
  uint8_t ch = (nv ^ lastPortC) & 0xC0;
  if (ch) { toggles += (ch & 0x40 ? 1 : 0) + (ch & 0x80 ? 1 : 0); }
  lastPortC = nv;
}

static void ioWrite(uint16_t a, uint8_t v) {
  switch (a) {
    case 0x26: { uint8_t nv = ram[0x28] ^ v; ram[0x28] = nv; speakerCheck(nv); return; }   // запис у PINC перемикає PORTC
    case 0x28: speakerCheck(v); break;
    case 0x35: case 0x36: case 0x38: ram[a] &= ~v; return;                        // TIFRn: 1 скидає прапорець
    case 0x3F:                                                                    // EECR
      if (v & 1) { uint16_t ad = (ram[0x41] | (ram[0x42] << 8)) & 1023; ram[0x40] = eep[ad]; }
      if ((v & 2) && (ram[0x3F] & 4)) { uint16_t ad = (ram[0x41] | (ram[0x42] << 8)) & 1023; if (eep[ad] != ram[0x40]) { eep[ad] = ram[0x40]; eepDirty = true; } }
      ram[a] = v & ~3; return;
    case 0x4E: ram[a] = v; oledByte(v); return;                                   // SPDR → дисплей
    case 0x5D: sp = (sp & 0xFF00) | v; return;
    case 0x5E: sp = (sp & 0x00FF) | (v << 8); return;
    case 0x5F: sreg = v; if (v & 0x80) irqPending = true; return;
    case 0x46: { timersSync(); uint16_t p = presc(ram[0x45]); t0acc = p ? v * p : 0; ram[a] = v; timersNext(); return; }
    case 0x84: case 0x94: timersSync(); (a == 0x84 ? t1acc : t3acc) = 0; ram[a] = v; timersNext(); return;
    case 0x45: case 0x81: case 0x88: case 0x89: case 0x91: case 0x98: case 0x99: ram[a] = v; timersRecalc(); return;
    case 0x6E: case 0x6F: case 0x71: ram[a] = v; irqPending = true; return;
  }
  ram[a] = v;
}

INL bool twoWord(uint16_t w) { return (w & 0xFE0E) == 0x940C || (w & 0xFE0E) == 0x940E || (w & 0xFE0F) == 0x9000 || (w & 0xFE0F) == 0x9200; }

INL void push(uint8_t v) { if (sp < RAMSZ) ram[sp] = v; sp--; }
INL void pushPc(uint16_t p) { push(p & 0xFF); push(p >> 8); }

static void interrupt() {
  irqPending = false;
  if (!(sreg & 0x80)) return;
  int vec = -1;
  if ((ram[0x36] & 2) && (ram[0x6F] & 2)) { ram[0x36] &= ~2; vec = 17; }          // TIMER1_COMPA
  else if ((ram[0x35] & 1) && (ram[0x6E] & 1)) { ram[0x35] &= ~1; vec = 23; }      // TIMER0_OVF
  else if ((ram[0x38] & 2) && (ram[0x71] & 2)) { ram[0x38] &= ~2; vec = 32; }      // TIMER3_COMPA
  if (vec < 0) return;
  pushPc(pc); sreg &= 0x7F; pc = vec * 2; tick(5);
  // ще щось у черзі? перевіримо після наступної інструкції
  if (((ram[0x36] & 2) && (ram[0x6F] & 2)) || ((ram[0x35] & 1) && (ram[0x6E] & 1)) || ((ram[0x38] & 2) && (ram[0x71] & 2))) irqPending = true;
}

// Сон: «перемотати» час до найближчої події таймера
static void sleepSkip() {
  timersSync();
  uint32_t n = 20000;
  if (t0per) n = min(n, remain(t0per, t0acc));
  if (t1per) n = min(n, remain(t1per, t1acc));
  if (t3per) n = min(n, remain(t3per, t3acc));
  tick(max(n, (uint32_t)1));
}

// ═══════════════════════════ Завантаження .hex ══════════════════════════════
static void predecode();
static int hx(char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }
static bool loadHex(const char* path) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  memset(flash, 0xFF, 32768);
  bool any = false, end = false;
  static char buf[1024]; char line[80]; int n = 0, have;
  while (!end && (have = f.read((uint8_t*)buf, sizeof buf)) > 0) for (int k = 0; k < have && !end; k++) {
    const char c = buf[k];
    if (c != '\n') { if (n < (int)sizeof line - 1 && c != '\r') line[n++] = c; continue; }
    line[n] = 0; const int len0 = n; n = 0;
    if (line[0] != ':' || len0 < 11) continue;
    auto byteAt = [&](int i) { return (uint8_t)(hx(line[1 + i * 2]) * 16 + hx(line[2 + i * 2])); };
    const uint8_t len = byteAt(0), type = byteAt(3); const uint16_t addr = (byteAt(1) << 8) | byteAt(2);
    if (len0 < 11 + len * 2) continue;                       // обірваний рядок
    if (type == 0) { for (int i = 0; i < len; i++) if (addr + i < 32768) flash[addr + i] = byteAt(4 + i); any = true; }
    else if (type == 1) end = true;
  }
  f.close();
  if (any) predecode();
  return any;
}

static void cpuReset() {
  oMode = 0; oSeg = oCom = false; oDirty = 0; oPaged = false; oPages = 0;
  memset(ram, 0, RAMSZ);
  pc = 0; sp = RAMSZ - 1; sreg = 0; cyc = 0; tsync = 0; nextEv = 0xFFFFFFFFu;
  t0acc = t1acc = t3acc = 0; t0per = t1per = t3per = 0;
  oCol = oPage = 0; oC0 = 0; oC1 = 127; oP0 = 0; oP1 = 7; oCmdArgs = 0;
  toggles = 0; lastPortC = 0; irqPending = false; bootAt = cycTot;
}

// ═══════════════════════════ Застосунок ═════════════════════════════════════
#if HAS_PSRAM
#define AB_FILES 60
#else
#define AB_FILES 20
#endif
struct GameFile { char name[FS_NAME]; bool save; };           // save — поруч лежить збереження (.eep)
static GameFile* files = nullptr; static int nFiles = 0;
static UiList listL;
static bool running = false, paused = false; static volatile bool emuLive = false;      // emuLive — гра вже щось намалювала
static char gamePath[FS_PATH], eepPath[FS_PATH], pendingPath[FS_PATH] = "";
static bool chip = false, chipLive = false; static uint32_t chipT = 0, chipFrameT = 0; static float chipBar = 0;   // гра на справжньому Pro Micro; chipLive — її перший кадр уже на екрані
static uint32_t lastT = 0, abHold = 0, sndT = 0;
static bool renaming = false; static char newName[FS_NAME];
void shopOpen(); void shopClose(); bool shopRun(); bool shopSample(char* out, size_t n); const char* shopPlay(); static bool shopping = false;      // shop_app.cpp — ігри з інтернету

static void scanFiles() {
  nFiles = 0;
  if (!files) files = (GameFile*)bigCalloc(sizeof(GameFile) * AB_FILES);
  LittleFS.mkdir("/arduboy");
  if (!files) return;
  fsList("/arduboy", [](const char* n, bool, void*) { size_t l = strlen(n); if (l > 4 && l < sizeof files[0].name && !strcasecmp(n + l - 4, ".hex")) { strcpy(files[nFiles].name, n); files[nFiles].save = false; nFiles++; } return nFiles < AB_FILES; });
  for (int i = 1; i < nFiles; i++) for (int j = i; j > 0 && strcasecmp(files[j].name, files[j - 1].name) < 0; j--) std::swap(files[j], files[j - 1]);
  for (int i = 0; i < nFiles; i++) { char p[FS_PATH]; snprintf(p, sizeof p, "/arduboy/%s", files[i].name); strcpy(p + strlen(p) - 4, ".eep"); files[i].save = LittleFS.exists(p); }
}

static void saveEep() {
  if (!eepDirty) return;
  File f = LittleFS.open(eepPath, "w"); if (f) { f.write(eep, 1024); f.close(); }
  eepDirty = false;
}

static void freeAll() {
  emuStop();
  saveEep();
  free(flash); free(ram); free(eep); free(opc); flash = ram = eep = nullptr; opc = nullptr;
  running = false; audioHold(0);
}

// Картинка гри (pics.h) — на екрані запуску: проявляється, поки гра пишеться в чип, а потім розчиняється в першому справжньому кадрі
static uint8_t* cover = nullptr; static bool hasCover = false;
static void baseName(char* o, size_t n) { const char* b = strrchr(gamePath, '/'); strlcpy(o, b ? b + 1 : gamePath, n); char* d = strrchr(o, '.'); if (d) *d = 0; }
static void coverLoad() { if (!cover) cover = (uint8_t*)bigAlloc(1024); hasCover = cover && picGet(picFind(gamePath), 0, cover); }
static bool blankFrame(const uint8_t* f) { const uint32_t* w = (const uint32_t*)f; for (int i = 0; i < 256; i++) if (w[i]) return false; return true; }

static bool startEmu() {
  if (!flash) flash = (uint8_t*)malloc(32768);
  if (!ram) ram = (uint8_t*)malloc(RAMSZ);
  if (!eep) eep = (uint8_t*)malloc(1024);
  if (!flash || !ram || !eep) { freeAll(); uiToast("Not enough memory", ICON_EMU); return false; }
  strlcpy(eepPath, gamePath, sizeof eepPath); strcpy(eepPath + strlen(eepPath) - 4, ".eep");
  if (!loadHex(gamePath)) { freeAll(); uiToast("Bad .hex file", ICON_EMU); return false; }
  memset(eep, 0xFF, 1024);
  File e = LittleFS.open(eepPath, "r"); if (e) { e.read(eep, 1024); e.close(); }
  cpuReset();
  memset(vram, 0, 1024); memset(front, 0, 1024); frameSeq = shownSeq = 0;
  running = true; paused = false; sndT = millis(); eepDirty = false; emuLive = false;
  coverLoad(); u8g2.clearBuffer(); if (hasCover) memcpy(u8g2.getBufferPtr(), cover, 1024); u8g2.sendBuffer();      // екран не чорніє: картинка чекає на перший кадр гри
  emuStart();
  return true;
}
// Ultra — на справжньому чипі Pro Micro (Settings → Games може повернути емулятор); решта — в емуляторі
static void startPath(const char* p) {
  if (p != gamePath) strlcpy(gamePath, p, sizeof gamePath);
#if HAS_PROMICRO
  if (vs.padMode == 0) {
    chipLive = pmHolds(gamePath); if (!chipLive) coverLoad();        // гра спала — одразу її останній кадр, без екрана запуску
    chip = true; chipT = millis(); chipFrameT = 0; chipBar = 0; abHold = 0; pmStart(gamePath); u8g2.startTransition(hasCover && !chipLive ? 0 : 1); return;
  }
#endif
  startEmu();
}

#undef R
// ═══ Швидке ядро: попередньо розібраний код + прямі переходи (computed goto) + стан у регістрах ═══
// Кожне слово програми один раз перетворюється на номер операції (opc[]), далі цикл просто стрибає
// на потрібний обробник. pc/sreg/sp/cyc живуть у локальних змінних (регістрах процесора), а не в
// пам'яті — у старій версії кожен запис у R[] змушував компілятор перечитувати їх заново.
#define OPS(X) X(NOP1) X(MOVW) X(MULS) X(MULSU) X(CPC) X(SBC) X(ADD) X(CPSE) X(CP) X(SUB) X(ADC) X(AND) X(EOR) X(OR) X(MOV) \
  X(CPI) X(SBCI) X(SUBI) X(ORI) X(ANDI) X(LDD) X(IN) X(OUT) X(RJMP) X(RCALL) X(LDI) X(BRANCH) X(BLD) X(BST) X(SBR) \
  X(LDS) X(LDZP) X(LDZM) X(LPMZ) X(LPMZP) X(LDYP) X(LDYM) X(LDX) X(LDXP) X(LDXM) X(PUSHPOP) \
  X(COM) X(NEG) X(SWAP) X(INC) X(ASR) X(LSR) X(ROR) X(DEC) X(JMP) X(CALL) X(BSET) X(BCLR) \
  X(RET) X(RETI) X(SLEEP) X(LPM0) X(IJMP) X(ICALL) X(ADIW) X(CBISBI) X(MUL)
enum { 
#define X(n) O_##n,
  OPS(X)
#undef X
  O_COUNT };

static uint8_t decodeOp(uint16_t w) {
  switch (w >> 12) {
    case 0x0:
      if ((w & 0xFF00) == 0x0100) return O_MOVW;
      if ((w & 0xFF00) == 0x0200) return O_MULS;
      if ((w & 0xFF00) == 0x0300) return O_MULSU;
      if (w == 0) return O_NOP1;
      switch (w & 0x0C00) { case 0x0400: return O_CPC; case 0x0800: return O_SBC; case 0x0C00: return O_ADD; }
      return O_NOP1;
    case 0x1: switch (w & 0x0C00) { case 0x0000: return O_CPSE; case 0x0400: return O_CP; case 0x0800: return O_SUB; default: return O_ADC; }
    case 0x2: switch (w & 0x0C00) { case 0x0000: return O_AND; case 0x0400: return O_EOR; case 0x0800: return O_OR; default: return O_MOV; }
    case 0x3: return O_CPI; case 0x4: return O_SBCI; case 0x5: return O_SUBI; case 0x6: return O_ORI; case 0x7: return O_ANDI;
    case 0x8: case 0xA: return O_LDD;
    case 0xB: return O_IN;       // IN/OUT розрізняє обробник за бітом 0x0800 — тому два різні номери нижче
    case 0xC: return O_RJMP; case 0xD: return O_RCALL; case 0xE: return O_LDI;
    case 0xF:
      if (!(w & 0x0800)) return O_BRANCH;
      switch (w & 0x0E00) { case 0x0800: return O_BLD; case 0x0A00: return O_BST; default: return O_SBR; }
  }
  // 0x9xxx
  if ((w & 0xFC00) == 0x9000) {
    bool st = w & 0x0200;
    switch (w & 15) {
      case 0x0: return O_LDS; case 0x1: return O_LDZP; case 0x2: return O_LDZM;
      case 0x4: case 0x6: return st ? O_NOP1 : O_LPMZ;
      case 0x5: case 0x7: return st ? O_NOP1 : O_LPMZP;
      case 0x9: return O_LDYP; case 0xA: return O_LDYM; case 0xC: return O_LDX; case 0xD: return O_LDXP; case 0xE: return O_LDXM; case 0xF: return O_PUSHPOP;
    }
    return O_NOP1;
  }
  if ((w & 0xFE08) == 0x9400 || (w & 0xFE0F) == 0x940A) {
    switch (w & 15) { case 0x0: return O_COM; case 0x1: return O_NEG; case 0x2: return O_SWAP; case 0x3: return O_INC; case 0x5: return O_ASR; case 0x6: return O_LSR; case 0x7: return O_ROR; case 0xA: return O_DEC; }
    return O_NOP1;
  }
  if ((w & 0xFE0E) == 0x940C) return O_JMP;
  if ((w & 0xFE0E) == 0x940E) return O_CALL;
  if ((w & 0xFF8F) == 0x9408) return O_BSET;
  if ((w & 0xFF8F) == 0x9488) return O_BCLR;
  switch (w) {
    case 0x9508: return O_RET; case 0x9518: return O_RETI; case 0x9588: return O_SLEEP;
    case 0x9598: case 0x95A8: case 0x95E8: return O_NOP1;
    case 0x95C8: case 0x95D8: return O_LPM0;
    case 0x9409: case 0x9419: return O_IJMP;
    case 0x9509: case 0x9519: return O_ICALL;
  }
  if ((w & 0xFE00) == 0x9600) return O_ADIW;
  if ((w & 0xFC00) == 0x9800) return O_CBISBI;
  if ((w & 0xFC00) == 0x9C00) return O_MUL;
  return O_NOP1;
}
static void predecode() {
  if (!opc) opc = (uint8_t*)malloc(16384);
  if (!opc) return;
  for (int i = 0; i < 16384; i++) opc[i] = decodeOp(flash[i * 2] | (flash[i * 2 + 1] << 8));
}

// Прапорці без розгалужень (s — локальна копія SREG)
INL uint8_t addF(uint8_t& s, uint8_t a, uint8_t b, uint8_t c) {
  uint16_t sm = a + b + c; uint8_t r = sm;
  uint8_t C = sm >> 8, H = (((a & 15) + (b & 15) + c) >> 4) & 1, V = ((~(a ^ b) & (a ^ r)) >> 7) & 1, N = r >> 7, Z = (r == 0);
  s = (s & 0xC0) | C | (Z << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4) | (H << 5);
  return r;
}
INL uint8_t subF(uint8_t& s, uint8_t a, uint8_t b, uint8_t c, bool keepZ) {
  uint8_t r = a - b - c;
  uint8_t C = ((uint16_t)b + c > a), H = ((b & 15) + c > (a & 15)), V = (((a ^ b) & (a ^ r)) >> 7) & 1, N = r >> 7;
  uint8_t Z = keepZ ? ((r == 0) & ((s >> 1) & 1)) : (r == 0);
  s = (s & 0xC0) | C | (Z << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4) | (H << 5);
  return r;
}
INL void logicF(uint8_t& s, uint8_t r) { uint8_t n = r >> 7; s = (s & 0xE1) | ((r == 0) << 1) | (n << 2) | (n << 4); }

static volatile uint32_t ioCnt = 0, ioRate = 0; static uint32_t sndC = 0;   // звернень до портів (діагностика)
// Повільний шлях портів — поза runCycles (економить IRAM): зберігає стан, викликає ioRead/ioWrite
static __attribute__((noinline)) uint8_t ioRdS(uint16_t a, uint16_t lpc, uint16_t lsp, uint8_t lsr, uint32_t lc) { ioCnt++; pc = lpc; sp = lsp; sreg = lsr; cyc = lc; return ioRead(a); }
static __attribute__((noinline)) void ioWrS(uint16_t a, uint8_t v, uint16_t lpc, uint16_t lsp, uint8_t lsr, uint32_t lc) { ioCnt++; pc = lpc; sp = lsp; sreg = lsr; cyc = lc; ioWrite(a, v); }
static void HOT __attribute__((optimize("Os"))) runCycles(uint32_t budget) {
  static void* const DT[] = {
#define X(n) &&L_##n,
    OPS(X)
#undef X
  };
  uint16_t lpc, lsp; uint8_t lsr; uint32_t lc, lim;
  uint16_t w = 0;
  uint8_t* const R = ram; const uint16_t* const fl = (const uint16_t*)flash; const uint8_t* const op = opc;
  cyc = 0; tsync = 0; readButtons(); timersNext();
  lpc = pc; lsp = sp; lsr = sreg; lc = 0;
  if (budget == 0) goto done;
#define SAVE() do { pc = lpc; sp = lsp; sreg = lsr; cyc = lc; } while (0)
#define LOADALL() do { lpc = pc; lsp = sp; lsr = sreg; lc = cyc; } while (0)
#define RELIM() do { lim = irqPending ? 0u : (budget < nextEv ? budget : nextEv); } while (0)
#define NEXT() do { if (__builtin_expect(lc >= lim, 0)) goto slow; goto fetch; } while (0)
#define T(n) (lc += (n))
#define RD(a) ({ uint16_t _a = (a); uint8_t _v; if (_a >= 0x100) _v = _a < RAMSZ ? R[_a] : 0; else if (_a < 0x20) _v = R[_a]; \
                 else { _v = ioRdS(_a, lpc, lsp, lsr, lc); lsr = sreg; lsp = sp; RELIM(); } _v; })
#define WR(a, v) do { uint16_t _a = (a); uint8_t _v = (v); if (_a >= 0x100) { if (_a < RAMSZ) R[_a] = _v; } else if (_a < 0x20) R[_a] = _v; \
                 else { ioWrS(_a, _v, lpc, lsp, lsr, lc); lsr = sreg; lsp = sp; RELIM(); } } while (0)
#define PUSH8(v) do { uint8_t _p = (v); if (lsp < RAMSZ) R[lsp] = _p; lsp--; } while (0)
#define POP8() ({ lsp++; lsp < RAMSZ ? R[lsp] : (uint8_t)0; })
#define PUSHPC(p) do { uint16_t _q = (p); PUSH8(_q & 0xFF); PUSH8(_q >> 8); } while (0)
#define POPPC() ({ uint16_t _h = POP8(); (uint16_t)((_h << 8) | POP8()); })
#define SKIP2() do { uint16_t _n = fl[lpc & 0x3FFF]; lpc += twoWord(_n) ? 2 : 1; T(2); } while (0)
#define Dd ((w >> 4) & 31)
#define Rr ((w & 15) | ((w >> 5) & 16))
#define Kk ((uint8_t)(((w >> 4) & 0xF0) | (w & 15)))
#define Hi (16 + ((w >> 4) & 15))
#define X16 (uint16_t)(R[26] | (R[27] << 8))
#define Y16 (uint16_t)(R[28] | (R[29] << 8))
#define Z16 (uint16_t)(R[30] | (R[31] << 8))
  RELIM();
  goto fetch;

fetch: { uint16_t idx = lpc & 0x3FFF; w = fl[idx]; lpc++; goto *DT[op[idx]]; }

slow:
  SAVE();
  if (cyc >= nextEv) timersSync();
  if (irqPending) interrupt();
  LOADALL();
  if (lc >= budget) goto done;
  RELIM();
  goto fetch;

L_NOP1: T(1); NEXT();
L_MOVW: { uint8_t dd = (w >> 4 & 15) * 2, rr = (w & 15) * 2; R[dd] = R[rr]; R[dd + 1] = R[rr + 1]; T(1); NEXT(); }
L_MULS: { int16_t m = (int8_t)R[16 + (w >> 4 & 15)] * (int8_t)R[16 + (w & 15)]; R[0] = m; R[1] = m >> 8; lsr = (lsr & ~3) | ((uint16_t)m >> 15) | ((m == 0) << 1); T(2); NEXT(); }
L_MULSU: {
  uint8_t a = R[16 + (w >> 4 & 7)], b = R[16 + (w & 7)]; int32_t m;
  switch (w & 0x88) {
    case 0x00: m = (int8_t)a * (uint8_t)b; break;
    case 0x08: m = (uint8_t)a * (uint8_t)b; break;
    case 0x80: m = (int8_t)a * (int8_t)b; break;
    default: m = (int8_t)a * (uint8_t)b; break;
  }
  uint16_t u = m; uint8_t C = u >> 15;
  if (w & 0x88) u <<= 1;
  R[0] = u; R[1] = u >> 8; lsr = (lsr & ~3) | C | ((u == 0) << 1); T(2); NEXT(); }
L_CPC: { uint8_t d = Dd, r = Rr; subF(lsr, R[d], R[r], lsr & 1, true); T(1); NEXT(); }
L_SBC: { uint8_t d = Dd, r = Rr; R[d] = subF(lsr, R[d], R[r], lsr & 1, true); T(1); NEXT(); }
L_ADD: { uint8_t d = Dd, r = Rr; R[d] = addF(lsr, R[d], R[r], 0); T(1); NEXT(); }
L_CPSE: { uint8_t d = Dd, r = Rr; if (R[d] == R[r]) SKIP2(); else T(1); NEXT(); }
L_CP: { uint8_t d = Dd, r = Rr; subF(lsr, R[d], R[r], 0, false); T(1); NEXT(); }
L_SUB: { uint8_t d = Dd, r = Rr; R[d] = subF(lsr, R[d], R[r], 0, false); T(1); NEXT(); }
L_ADC: { uint8_t d = Dd, r = Rr; R[d] = addF(lsr, R[d], R[r], lsr & 1); T(1); NEXT(); }
L_AND: { uint8_t d = Dd, r = Rr; R[d] &= R[r]; logicF(lsr, R[d]); T(1); NEXT(); }
L_EOR: { uint8_t d = Dd, r = Rr; R[d] ^= R[r]; logicF(lsr, R[d]); T(1); NEXT(); }
L_OR: { uint8_t d = Dd, r = Rr; R[d] |= R[r]; logicF(lsr, R[d]); T(1); NEXT(); }
L_MOV: { uint8_t d = Dd, r = Rr; R[d] = R[r]; T(1); NEXT(); }
L_CPI: { subF(lsr, R[Hi], Kk, 0, false); T(1); NEXT(); }
L_SBCI: { uint8_t i = Hi; R[i] = subF(lsr, R[i], Kk, lsr & 1, true); T(1); NEXT(); }
L_SUBI: { uint8_t i = Hi; R[i] = subF(lsr, R[i], Kk, 0, false); T(1); NEXT(); }
L_ORI: { uint8_t i = Hi; R[i] |= Kk; logicF(lsr, R[i]); T(1); NEXT(); }
L_ANDI: { uint8_t i = Hi; R[i] &= Kk; logicF(lsr, R[i]); T(1); NEXT(); }
L_LDD: {
  uint8_t d = Dd, q = (w & 7) | ((w >> 7) & 0x18) | ((w >> 8) & 0x20);
  uint16_t base = (w & 8) ? Y16 : Z16;
  if (w & 0x0200) WR(base + q, R[d]); else R[d] = RD(base + q);
  T(2); NEXT(); }
L_IN: {
  uint8_t d = Dd, A = (w & 15) | ((w >> 5) & 0x30);
  if (w & 0x0800) WR(A + 0x20, R[d]); else R[d] = RD(A + 0x20);
  T(1); NEXT(); }
L_OUT: goto L_IN;
L_RJMP: { int16_t k = w & 0x0FFF; if (k & 0x800) k -= 0x1000; lpc += k; T(2); NEXT(); }
L_RCALL: { int16_t k = w & 0x0FFF; if (k & 0x800) k -= 0x1000; PUSHPC(lpc); lpc += k; T(3); NEXT(); }
L_LDI: R[Hi] = Kk; T(1); NEXT();
L_BRANCH: {
  bool set = (lsr >> (w & 7)) & 1;
  if (set == !(w & 0x0400)) { int8_t k = (w >> 3) & 0x7F; if (k & 0x40) k -= 0x80; lpc += k; T(2); } else T(1);
  NEXT(); }
L_BLD: { uint8_t d = Dd, b = w & 7; R[d] = (lsr & 0x40) ? (R[d] | (1 << b)) : (R[d] & ~(1 << b)); T(1); NEXT(); }
L_BST: { uint8_t d = Dd, b = w & 7; lsr = (lsr & ~0x40) | (((R[d] >> b) & 1) << 6); T(1); NEXT(); }
L_SBR: { uint8_t d = Dd, b = w & 7; bool bit = (R[d] >> b) & 1; if (bit == (bool)(w & 0x0200)) SKIP2(); else T(1); NEXT(); }
L_LDS: { uint8_t d = Dd; uint16_t k = fl[lpc & 0x3FFF]; lpc++; if (w & 0x0200) WR(k, R[d]); else R[d] = RD(k); T(2); NEXT(); }
L_LDZP: { uint8_t d = Dd; uint16_t Z = Z16; if (w & 0x0200) WR(Z, R[d]); else R[d] = RD(Z); Z++; R[30] = Z; R[31] = Z >> 8; T(2); NEXT(); }
L_LDZM: { uint8_t d = Dd; uint16_t Z = Z16; Z--; R[30] = Z; R[31] = Z >> 8; if (w & 0x0200) WR(Z, R[d]); else R[d] = RD(Z); T(2); NEXT(); }
L_LPMZ: { uint8_t d = Dd; uint16_t Z = Z16; R[d] = flash[Z & 0x7FFF]; T(3); NEXT(); }
L_LPMZP: { uint8_t d = Dd; uint16_t Z = Z16; R[d] = flash[Z & 0x7FFF]; Z++; R[30] = Z; R[31] = Z >> 8; T(3); NEXT(); }
L_LDYP: { uint8_t d = Dd; uint16_t Y = Y16; if (w & 0x0200) WR(Y, R[d]); else R[d] = RD(Y); Y++; R[28] = Y; R[29] = Y >> 8; T(2); NEXT(); }
L_LDYM: { uint8_t d = Dd; uint16_t Y = Y16; Y--; R[28] = Y; R[29] = Y >> 8; if (w & 0x0200) WR(Y, R[d]); else R[d] = RD(Y); T(2); NEXT(); }
L_LDX: { uint8_t d = Dd; uint16_t X = X16; if (w & 0x0200) WR(X, R[d]); else R[d] = RD(X); T(2); NEXT(); }
L_LDXP: { uint8_t d = Dd; uint16_t X = X16; if (w & 0x0200) WR(X, R[d]); else R[d] = RD(X); X++; R[26] = X; R[27] = X >> 8; T(2); NEXT(); }
L_LDXM: { uint8_t d = Dd; uint16_t X = X16; X--; R[26] = X; R[27] = X >> 8; if (w & 0x0200) WR(X, R[d]); else R[d] = RD(X); T(2); NEXT(); }
L_PUSHPOP: { uint8_t d = Dd; if (w & 0x0200) PUSH8(R[d]); else R[d] = POP8(); T(2); NEXT(); }
L_COM: { uint8_t d = Dd; uint8_t v = ~R[d]; logicF(lsr, v); lsr |= 1; R[d] = v; T(1); NEXT(); }
L_NEG: { uint8_t d = Dd; uint8_t o = R[d], v = 0 - o; uint8_t C = v != 0, H = ((v | o) >> 3) & 1, V = v == 0x80, N = v >> 7;
  lsr = (lsr & 0xC0) | C | ((v == 0) << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4) | (H << 5); R[d] = v; T(1); NEXT(); }
L_SWAP: { uint8_t d = Dd; uint8_t v = R[d]; R[d] = (v << 4) | (v >> 4); T(1); NEXT(); }
L_INC: { uint8_t d = Dd; uint8_t v = R[d] + 1; uint8_t V = v == 0x80, N = v >> 7; lsr = (lsr & 0xE1) | ((v == 0) << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4); R[d] = v; T(1); NEXT(); }
L_ASR: { uint8_t d = Dd; uint8_t v = R[d]; uint8_t C = v & 1; v = (v >> 1) | (v & 0x80); uint8_t N = v >> 7, V = N ^ C;
  lsr = (lsr & 0xE0) | C | ((v == 0) << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4); R[d] = v; T(1); NEXT(); }
L_LSR: { uint8_t d = Dd; uint8_t v = R[d]; uint8_t C = v & 1; v >>= 1; uint8_t V = C;
  lsr = (lsr & 0xE0) | C | ((v == 0) << 1) | (V << 3) | (V << 4); R[d] = v; T(1); NEXT(); }
L_ROR: { uint8_t d = Dd; uint8_t v = R[d]; uint8_t c = lsr & 1, C = v & 1; v = (v >> 1) | (c << 7); uint8_t N = c, V = N ^ C;
  lsr = (lsr & 0xE0) | C | ((v == 0) << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4); R[d] = v; T(1); NEXT(); }
L_DEC: { uint8_t d = Dd; uint8_t v = R[d] - 1; uint8_t V = v == 0x7F, N = v >> 7; lsr = (lsr & 0xE1) | ((v == 0) << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4); R[d] = v; T(1); NEXT(); }
L_JMP: { lpc = fl[lpc & 0x3FFF]; T(3); NEXT(); }
L_CALL: { uint16_t k = fl[lpc & 0x3FFF]; PUSHPC(lpc + 1); lpc = k; T(4); NEXT(); }
L_BSET: { uint8_t b = (w >> 4) & 7; lsr |= 1 << b; if (b == 7) { irqPending = true; lim = 0; } T(1); NEXT(); }
L_BCLR: { uint8_t b = (w >> 4) & 7; lsr &= ~(1 << b); T(1); NEXT(); }
L_RET: lpc = POPPC(); T(4); NEXT();
L_RETI: lpc = POPPC(); lsr |= 0x80; irqPending = true; lim = 0; T(4); NEXT();
L_SLEEP: if (lsr & 0x80) { SAVE(); sleepSkip(); LOADALL(); RELIM(); } else T(1); NEXT();
L_LPM0: { uint16_t Z = Z16; R[0] = flash[Z & 0x7FFF]; T(3); NEXT(); }
L_IJMP: lpc = Z16; T(2); NEXT();
L_ICALL: PUSHPC(lpc); lpc = Z16; T(3); NEXT();
L_ADIW: {
  uint8_t i = 24 + ((w >> 4) & 3) * 2, K = ((w >> 2) & 0x30) | (w & 15);
  uint16_t a = R[i] | (R[i + 1] << 8), res; uint8_t V, C;
  if (!(w & 0x0100)) { res = a + K; V = (~a & res) >> 15 & 1; C = (~res & a) >> 15 & 1; }
  else { res = a - K; V = (a & ~res) >> 15 & 1; C = (res & ~a) >> 15 & 1; }
  R[i] = res; R[i + 1] = res >> 8;
  { uint8_t N = res >> 15; lsr = (lsr & 0xE0) | C | ((res == 0) << 1) | (N << 2) | (V << 3) | ((N ^ V) << 4); }
  T(2); NEXT(); }
L_CBISBI: {
  uint8_t A = ((w >> 3) & 31) + 0x20, b = w & 7;
  switch (w & 0x0300) {
    case 0x0000: { uint8_t v = RD(A); WR(A, v & ~(1 << b)); T(2); NEXT(); }
    case 0x0200: { uint8_t v = RD(A); WR(A, v | (1 << b)); T(2); NEXT(); }
    default: { bool bit = (RD(A) >> b) & 1; if (bit == (bool)(w & 0x0200)) SKIP2(); else T(1); NEXT(); }
  } }
L_MUL: { uint8_t d = Dd, r = Rr; uint16_t m = R[d] * R[r]; R[0] = m; R[1] = m >> 8; lsr = (lsr & ~3) | (m >> 15) | ((m == 0) << 1); T(2); NEXT(); }

done:
  SAVE();
  timersSync();
}

// ── Хід часу: «борг» тактів = скільки мав би виконати процесор за минулий реальний час ──
static volatile bool emuActive = false;
static volatile uint32_t emuSpeedPct = 100, emuRunPct = 0, dispFps = 0, dispMsX10 = 0;   // діагностика: швидкість, частка часу в інтерпретаторі, кадри/с і мс на кадр екрана
#if !defined(GAMEOS_EMU)
static TaskHandle_t emuTask = nullptr;
static volatile bool taskIdle = true;
static uint32_t spdCyc = 0, spdT = 0, spdRunUs = 0;
static void emuLoop(void*) {
  uint32_t lastUs = micros(), yieldT = millis(); int32_t debt = 0;
  for (;;) {
    if (!emuActive) { taskIdle = true; vTaskDelay(2); lastUs = micros(); debt = 0; continue; }
    taskIdle = false;
    uint32_t now = micros(); debt += (int32_t)((now - lastUs) * 16); lastUs = now;
    if (debt > 480000) debt = 480000;            // відстали більш ніж на 30 мс — не «доганяємо» ривком
    if (debt <= 0) { vTaskDelay(1); continue; }
    runCycles(min<int32_t>(debt, 32000)); debt -= (int32_t)cyc; cycTot += cyc;
    spdCyc += cyc; spdRunUs += micros() - now;
    if (now - spdT >= 1000000) { uint32_t dt = now - spdT; emuSpeedPct = (uint32_t)((uint64_t)spdCyc * 100 / (16ull * dt)); emuRunPct = (uint32_t)((uint64_t)spdRunUs * 100 / dt); ioRate = (uint32_t)((uint64_t)ioCnt * 1000000 / dt); ioCnt = 0; spdCyc = 0; spdRunUs = 0; spdT = now; }   // швидкість відносно справжнього Arduboy
    if (millis() - yieldT >= 20) { yieldT = millis(); vTaskDelay(1); }   // раз на 40 мс — відпочинок для сторожа (на ядрі 1 він не критичний)
  }
}

// ── Окреме завдання для екрана (ядро 0): I2C-передача більше не відбирає час у емулятора на ядрі 1 ──
static TaskHandle_t dispTask = nullptr;
static volatile bool dispOn = false, dispBusy = false;
static void dispLoop(void*) {
  static uint8_t snap[1024];
  uint32_t cnt = 0, us = 0, t = millis();
  for (;;) {
    dispBusy = true;
    if (!dispOn) { dispBusy = false; vTaskDelay(5); continue; }
    if (pendingContrast >= 0) { u8g2.setContrast(pendingContrast); pendingContrast = -1; }
    if (pendingInvert >= 0) { u8g2.setInvert((pendingInvert == 0xA7) != invertColors); pendingInvert = -1; }
    if (frameSeq != shownSeq && !emuLive && blankFrame(front) && cycTot - bootAt < 48000000u) { shownSeq = frameSeq; vTaskDelay(2); }
    else if (frameSeq != shownSeq) {
      emuLive = true; shownSeq = frameSeq; memcpy(snap, front, 1024);
      uint32_t t0 = micros(); u8g2.sendFrameFast(snap); us += micros() - t0; cnt++;
    } else { dispBusy = false; vTaskDelay(2); }
    if (millis() - t >= 1000) { dispFps = cnt; dispMsX10 = cnt ? us / cnt / 100 : 0; cnt = 0; us = 0; t = millis(); }
    dispBusy = false;
    vTaskDelay(1);
  }
}
static void dispStart() {
  if (!dispTask) xTaskCreatePinnedToCore(dispLoop, "abdisp", 4096, nullptr, 1, &dispTask, 0);
  u8g2.invalidate(); shownSeq = frameSeq - 1;     // перший кадр — повністю
  dispOn = true;
}
static void dispStop() { dispOn = false; uint32_t t = millis(); while (dispBusy && millis() - t < 300) delay(1); }
static void emuStart() {
  // ядро 1, той самий пріоритет, що й loop(): вони ділять процесор порівну, поки loop чекає на
  // I2C-екран, емуляція отримує всі такти. Ядро 0 (Wi-Fi, Bluetooth, звук) лишається вільним.
  if (!emuTask) xTaskCreatePinnedToCore(emuLoop, "arduboy", 4096, nullptr, 2, &emuTask, 1);
  emuActive = true;
  dispStart();
}
static void emuStop() { emuActive = false; uint32_t t = millis(); while (!taskIdle && millis() - t < 200) delay(1); dispStop(); }
#else
static uint32_t emuLastUs = 0; static int32_t emuDebt = 0;
static void emuStart() { emuActive = true; emuLastUs = micros(); emuDebt = 0; }
static void emuStop() { emuActive = false; }
#endif

static void runFrame() {
#if defined(GAMEOS_EMU)
  // емулятор ПК: усе в одному потоці
  uint32_t nowUs = micros(); emuDebt += (int32_t)((nowUs - emuLastUs) * 16); emuLastUs = nowUs;
  if (emuDebt > 800000) emuDebt = 800000;
  while (emuDebt > 0) { runCycles(min<int32_t>(emuDebt, 32000)); emuDebt -= (int32_t)cyc; cycTot += cyc; }
#endif
#if defined(GAMEOS_EMU)
  if (pendingContrast >= 0) { u8g2.setContrast(pendingContrast); pendingContrast = -1; }
  if (pendingInvert >= 0) { u8g2.setInvert((pendingInvert == 0xA7) != invertColors); pendingInvert = -1; }
  if (frameSeq != shownSeq && !emuLive && blankFrame(front) && cycTot - bootAt < 48000000u) shownSeq = frameSeq;
  else if (frameSeq != shownSeq) { emuLive = true; shownSeq = frameSeq; memcpy(u8g2.getBufferPtr(), front, 1024); u8g2.sendBuffer(); }
#endif
  uint32_t now = millis();
  // звук: частота = перемикання піна / 2 за проміжок
  if (now - sndT >= 40) {
    // частота рахується за ТАКТАМИ AVR, а не за годинником: тон лишається правильним, навіть якщо емуляція повільніша за 100%
    uint32_t ct = cycTot, dC = ct - sndC; uint32_t f = dC ? (uint32_t)((uint64_t)toggles * 8000000ull / dC) : 0;
    audioHold(f > 30 && f < 8000 ? f : 0);
    toggles = 0; sndT = now; sndC = ct;
  }
  static uint32_t eepT = 0;
  if (eepDirty && now - eepT > 3000) { eepT = now; saveEep(); }
}

#if HAS_PROMICRO
uint8_t keyRemoteMask();                                  // ui.cpp: кнопки з веба, Bluetooth і USB

// Картинка проявляється зліва направо: попереду межі — тьмяна сітка, на межі — розсип точок і промінь
static void drawCover(float p) {
  static const uint8_t B[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5}; uint8_t* b = u8g2.getBufferPtr(); const float edge = p * 152 - 12;
  for (int x = 0; x < 128; x++) {
    const int lv = 5 + (int)(11 * constrain((edge - x) / 20.0f + 0.5f, 0.0f, 1.0f)); uint8_t m = 0; for (int y = 0; y < 4; y++) if (B[y * 4 + (x & 3)] < lv) m |= 0x11 << y;
    for (int g = 0; g < 8; g++) b[g * 128 + x] = cover[g * 128 + x] & m;
  }
  const int x = (int)edge; if (p < 0.995f && x >= 0 && x < 128) { u8g2.drawVLine(x, 0, 64); for (int k = 0; k < 7; k++) { const uint32_t r = (millis() / 45 + k * 37) * 2654435761u; u8g2.drawPixel(x + 1 + (r >> 8) % 9, (r >> 16) & 63); } }
}
// Гра «перетікає» в чип: з картинкою — проявляється вона, без неї біти біжать доріжкою від картриджа до чипа
static void drawFlashing(bool starting) {
  uint32_t t = millis(); float p = starting ? 1 : pmProgress(); animTo(chipBar, p, 0.25f); if (p >= 1 && chipBar > 0.985f) chipBar = 1;
  char n[FS_NAME]; baseName(n, sizeof n); const char* phase = starting ? "Starting" : pmPhase();
  if (hasCover) {
    static float strip = 0; if (t - chipT < 60) strip = 0; animTo(strip, starting && chipBar > 0.9f ? 0 : 1, 0.2f); drawCover(chipBar);
    const int y = 64 - (int)(strip * 12 + 0.5f); if (y > 63) return;                                                                          // смужка знизу ховається, коли гру записано
    u8g2.setDrawColor(0); u8g2.drawBox(0, y, 128, 64 - y); u8g2.setDrawColor(1); u8g2.drawHLine(0, y, (int)(chipBar * 128)); u8g2.drawHLine(0, y + 1, (int)(chipBar * 128));
    u8g2.setFont(u8g2_font_4x6_tf); char b[8]; snprintf(b, sizeof b, "%d%%", (int)(chipBar * 100)); u8g2.drawStr(2, y + 9, phase); u8g2.drawStr(126 - u8g2.getStrWidth(b), y + 9, b); return;
  }
  uiHeader(n);
  u8g2.drawRFrame(12, 18, 24, 22, 3); u8g2.drawBox(16, 21, 16, 9); u8g2.setDrawColor(0); u8g2.drawDisc(24, 25, 2); u8g2.setDrawColor(1);      // картридж
  for (int k = 0; k < 5; k++) u8g2.drawVLine(16 + k * 4, 33, 5);
  u8g2.drawFrame(90, 16, 24, 26); for (int k = 0; k < 5; k++) { u8g2.drawHLine(86, 19 + k * 5, 4); u8g2.drawHLine(114, 19 + k * 5, 4); }     // чип
  int h = (int)(chipBar * 22); if (h > 0) u8g2.drawBox(92, 40 - h, 20, h);
  if (h > 1 && h < 22) for (int x = 0; x < 20; x++) if (sinf(x * 0.7f + t / 90.0f) > 0.2f) u8g2.drawPixel(92 + x, 39 - h);                    // хвиля на поверхні
  for (int k = 0; k < 7; k++) { int x = 40 + ((k * 7 + t / 22) % 46); u8g2.drawBox(x, 24 + ((k * 5) % 11), 2, 2); }
  u8g2.setFont(UI_FONT); uiCenterStr(54, phase);
  uiBar(24, 58, 80, 5, chipBar);
}

static uint8_t chipFb[1024];                              // останній кадр гри: на паузі він лишається на екрані
static bool chipWake = false;                             // «Resume» вибрано: чекаємо, доки меню заїде, а кнопки відпустять
static void chipLeave(const char* msg) {                  // зберегти прогрес і вимкнути чип
  u8g2.clearBuffer(); uiHeader("Arduboy"); u8g2.setFont(UI_FONT); uiCenterStr(38, msg); u8g2.sendBuffer();
  pmStop(); chip = false; chipWake = false; uiMenuClose(); keyConsumeAll(); scanFiles(); u8g2.startTransition(-1);
}
static void chipPauseMenu() { chipWake = false; uiMenuOpen(0, "Paused"); }

static void runChip() {
  PmState st = pmState();
  if (st == PM_BUSY) {
    if (keyPressed(BTN_B)) { pmStop(); audioEvent(SND_BACK); uiToast("Cancelled"); }
    u8g2.clearBuffer(); u8g2.setFontMode(1); drawFlashing(false); u8g2.sendBuffer();
    return;
  }
  if (st == PM_RUNNING) {
    static uint8_t told = 0;                              // підказку показуємо лише двічі від увімкнення: далі вона тільки заважає
    if (!chipFrameT) { chipFrameT = millis(); abHold = 0; keyConsumeAll(); if (!chipLive) memset(chipFb, 0, sizeof chipFb); }
    pmMirrorKeys(keyRemoteMask());
    if (!chipLive) {                                      // перші кадри гри порожні: чекаємо на справжній і розчиняємось у ньому
      if ((pmWaitFrame(chipFb, 8) && !blankFrame(chipFb)) || millis() - chipFrameT > 4000) {
        chipLive = true; chipFrameT = millis(); u8g2.startTransition(0, 300); if (told < 2) { told++; uiToast(pmCanPause() ? "Hold A+B: pause" : "Hold A+B: exit", nullptr, 1500); }
      } else { u8g2.clearBuffer(); u8g2.setFontMode(1); drawFlashing(true); u8g2.sendBuffer(); return; }
    } else if (pmWaitFrame(chipFb, 30)) chipFrameT = millis();
    memcpy(u8g2.getBufferPtr(), chipFb, 1024);
    if (millis() - chipFrameT > 3000) {                   // чип мовчить: не гра або щось із шиною
      u8g2.clearBuffer(); uiHeader("Arduboy");
      u8g2.setFont(UI_FONT); uiCenterStr(32, "No picture from the game"); uiCenterStr(44, "A+B: exit");
    }
    if (keyRawDown(BTN_A) && keyRawDown(BTN_B)) {
      if (!abHold) abHold = millis();
      uint32_t h = millis() - abHold;
      if (h > 250) {
        float p = (h - 250) / 700.0f;
        uiHoldShow(p, pmCanPause() ? "Pause" : "Exit game");
        if (p >= 1) {
          abHold = 0; keyConsumeAll();
          if (pmPause()) { chipPauseMenu(); return; }     // гра завмерла; меню малюємо вже поверх її останнього кадру
          audioEvent(SND_BACK); chipLeave("Saving progress..."); return;
        }
      }
    } else abHold = 0;
    u8g2.sendBuffer();
    return;
  }
  if (st == PM_PAUSED) {
    static const UiMenuItem M[5] = {{"Resume", nullptr}, {"Leave", "asleep"}, {"Screenshot", nullptr}, {"Restart", nullptr}, {"Save+quit", nullptr}};
    memcpy(u8g2.getBufferPtr(), chipFb, 1024); u8g2.setFontMode(1);
    if (chipWake) {                                       // A, якою вибрали пункт, гра побачити не повинна: кнопки спільні
      bool any = false; for (uint8_t k : {BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B}) any |= keyRawDown(k);
      if (!any && !uiMenuActive()) { chipWake = false; chipFrameT = millis(); pmResume(); return; }
    } else if (!uiMenuActive()) { chipPauseMenu(); }
    int r = uiMenuRun(M, 5);
    if (!chipWake) switch (r) {
      case 0: case -2: chipWake = true; uiMenuClose(); break;
      case 1: uiMenuClose(); chip = false; keyConsumeAll(); scanFiles(); u8g2.startTransition(-1); uiToast("Asleep: open to go on"); return;
      case 2: { char n[FS_NAME]; baseName(n, sizeof n); uiScreenshot(n, chipFb); break; }
      case 3: uiMenuClose(); pmRestart(); chipFrameT = 0; chipLive = false; coverLoad(); keyConsumeAll(); return;
      case 4: chipLeave("Saving progress..."); return;
    }
    u8g2.sendBuffer();
    return;
  }
  if (st == PM_ERROR) {
    if (keyPressed(BTN_A)) { pmStop(); chip = false; startEmu(); keyConsumeAll(); return; }
    if (keyPressed(BTN_B)) { pmStop(); chip = false; audioEvent(SND_BACK); keyConsumeAll(); return; }
    u8g2.clearBuffer(); uiHeader("Pro Micro");
    u8g2.drawXBM(56, 15, 16, 16, ICON_CHIP);
    if ((millis() / 400) & 1) { u8g2.drawLine(76, 16, 82, 22); u8g2.drawLine(82, 16, 76, 22); }
    u8g2.setFont(UI_FONT); uiCenterStr(43, pmError());
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(54, "A: play in the emulator"); uiCenterStr(62, "B: back");
    u8g2.sendBuffer();
    return;
  }
  chip = false; keyConsumeAll(); scanFiles();
}
#endif

// Запустити гру з іншого екрана (Files)
void arduboyOpen(const char* path) { strlcpy(pendingPath, path, sizeof pendingPath); navGo(MODE_ARDUBOY); }
// Екран Arduboy покинули посеред гри (будильник, веб-меню): гра не має малювати поверх іншого екрана
void arduboyService() {
  if (currentMode == MODE_ARDUBOY) return;
  if (running && !paused) { emuStop(); audioHold(0); saveEep(); paused = true; }
#if HAS_PROMICRO
  if (chip && !pmPause() && pmState() != PM_PAUSED) { pmStop(); chip = false; }     // повернуться — побачать меню паузи
#endif
}

static char emuInfo[8];
void appArduboyRun() {
  if (navJustEntered()) {
    scanFiles(); listL = UiList(); if (nFiles) listL.idx = 1, listL.cur = 1; renaming = false; if (shopping) { shopping = false; shopClose(); }
  }
  if (pendingPath[0]) {                                    // гру просять запустити з файлів, веб-меню чи консолі — і тоді, коли цей екран уже відкритий
    bool busy = false;
#if HAS_PROMICRO
    if ((busy = pmState() == PM_BUSY)) pmStop();           // попередня ще пишеться в чип: скасувати й дочекатись
#endif
    if (!busy) {
      char p[FS_PATH]; strcpy(p, pendingPath); pendingPath[0] = 0;
      if (running) freeAll(); if (shopping) { shopping = false; shopClose(); } renaming = false; if (uiMenuActive()) uiMenuClose();
      scanFiles(); for (int i = 0; i < nFiles; i++) if (!strncmp(p, "/arduboy/", 9) && !strcasecmp(files[i].name, p + 9)) listL.idx = i + 1, listL.cur = i + 1;
      startPath(p); return;
    }
  }
#if HAS_PROMICRO
  if (chip) { runChip(); return; }
#endif
  if (running) {
    // утримати A + B півтори секунди — меню паузи
    if (!paused) {
      if (keyRawDown(BTN_A) && keyRawDown(BTN_B)) { if (!abHold) abHold = millis(); else if (millis() - abHold > 1500) { emuStop(); memcpy(u8g2.getBufferPtr(), front, 1024); paused = true; audioHold(0); keyConsumeAll(); abHold = 0; } }
      else abHold = 0;
      if (!paused) { runFrame(); return; }
    }
    static const UiMenuItem M[5] = {{"Resume", nullptr}, {"Screenshot", nullptr}, {"Restart", nullptr}, {"Speed", emuInfo}, {"Save+quit", nullptr}};
    snprintf(emuInfo, sizeof emuInfo, "%u%%", (unsigned)emuSpeedPct);
    memcpy(u8g2.getBufferPtr(), front, 1024); u8g2.setFontMode(1);
    if (!uiMenuActive()) uiMenuOpen(0, "Paused");
    int r = uiMenuRun(M, 5);
    if (r == 0 || r == -2) { uiMenuClose(); keyConsumeAll(); paused = false; emuStart(); return; }
    if (r == 1) { const char* b = strrchr(gamePath, '/'); char n[FS_NAME]; strlcpy(n, b ? b + 1 : gamePath, sizeof n); if (char* d = strrchr(n, '.')) *d = 0; uiScreenshot(n, front); }
    if (r == 2) { uiMenuClose(); keyConsumeAll(); saveEep(); cpuReset(); paused = false; emuStart(); return; }
    if (r == 4) { uiMenuClose(); keyConsumeAll(); freeAll(); u8g2.startTransition(-1); return; }
    u8g2.sendBuffer();
    return;
  }
  if (renaming) {
    KbResult r = kbRun();
    if (r == KB_DONE && newName[0]) {
      // перейменувати .hex і збереження .eep разом
      char from[FS_PATH], to[FS_PATH]; snprintf(from, sizeof from, "/arduboy/%s", files[max(0, listL.idx - 1)].name);
      for (char* c = newName; *c; c++) if (*c == '/' || *c == '\\') *c = '_';
      snprintf(to, sizeof to, "/arduboy/%s.hex", newName);
#if HAS_PROMICRO
      if (pmHolds(from)) pmStop();                        // спершу зберегти прогрес під старою назвою
#endif
      if (LittleFS.rename(from, to)) {
        strcpy(from + strlen(from) - 4, ".eep"); strcpy(to + strlen(to) - 4, ".eep");
        if (LittleFS.exists(from)) LittleFS.rename(from, to);
        fsInvalidate(); uiToast("Renamed");
      } else uiToast("Rename failed");
      scanFiles();
    }
    if (r != KB_RUNNING) renaming = false;
    return;
  }
  if (shopping) {
    const bool on = shopRun(); const char* p = shopPlay(); if (on && !p[0]) return;
    shopping = false; shopClose(); scanFiles(); listL.count = nFiles; keyConsumeAll();
    if (p[0]) { for (int i = 0; i < nFiles; i++) if (!strcasecmp(files[i].name, p + 9)) { listL.idx = i + 1; listL.cur = i + 1; } startPath(p); return; } u8g2.startTransition(-1);
  }
  u8g2.setInvert(invertColors);                            // після гри, що інвертувала екран, — як у налаштуваннях
  { static uint32_t gen = 0; if (gen != dlGen) { gen = dlGen; char was[FS_NAME] = ""; if (listL.idx > 0 && listL.idx <= nFiles) strcpy(was, files[listL.idx - 1].name); scanFiles(); for (int i = 0; i < nFiles; i++) if (!strcmp(files[i].name, was)) listL.idx = i + 1; } }      // доїхала гра з фонового завантаження
  listL.count = nFiles + 1; listL.top = 13; listL.rowH = 12; listL.visible = 4; listL.wrap = true; listL.w = 62;      // перший рядок — «Get games», праворуч — картинка вибраної гри
  uiListInput(listL);
  const int at = listL.idx - 1; bool fired = false; float h = at >= 0 ? uiHold(BTN_A, 700, fired) : 0;
  if (h > 0.25f) uiHoldShow(h, "Hold A: Rename");
  if (fired) { strlcpy(newName, files[at].name, sizeof newName); if (char* d = strrchr(newName, '.')) *d = 0; kbOpen("Game name", newName, sizeof newName); renaming = true; return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  if ((keyTapped(BTN_A, 650) || keyPressed(BTN_RIGHT))) { audioEvent(SND_SELECT); keyConsumeAll(); if (at < 0) { shopping = true; shopOpen(); u8g2.startTransition(1); return; } { char p[FS_PATH]; snprintf(p, sizeof p, "/arduboy/%s", files[at].name); startPath(p); } return; }
  u8g2.clearBuffer(); char name[FS_NAME] = "Arduboy", line[24]; if (at >= 0) { strcpy(name, files[at].name); name[strlen(name) - 4] = 0; } uiHeader(name);
  uiListDraw(listL, [](int i, int y, bool sel, void*) {
    u8g2.setFont(UI_FONT); if (!i) { uiTextRow(3, y + 9, "Get games", 51, sel); return; } i--; char n[FS_NAME], full[FS_PATH]; strcpy(n, files[i].name); n[strlen(n) - 4] = 0; bool zz = false; snprintf(full, sizeof full, "/arduboy/%s", files[i].name);
#if HAS_PROMICRO
    zz = pmHolds(full);
#endif
    uiTextRow(3, y + 9, n, zz ? 40 : 51, sel); if (zz) { u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(45, y + 8, "zz"); }
  });
  u8g2.setFont(u8g2_font_4x6_tf);
  if (at >= 0) {                                          // картинка, а під нею — що буде, коли натиснути
    bool asleep = false; char full[FS_PATH]; snprintf(full, sizeof full, "/arduboy/%s", files[at].name);
#if HAS_PROMICRO
    asleep = pmHolds(full);
#endif
    picLive(name, 64, 14); u8g2.drawStr(64, 54, asleep ? "asleep on chip" : files[at].save ? "has a save" : "A: play"); snprintf(line, sizeof line, asleep ? "A: go on" : "game %d of %d", at + 1, nFiles); u8g2.drawStr(64, 62, line);
  } else {                                                // «Get games» — вітрина: випадкові картинки з каталогу
    static char pick[48] = ""; static uint32_t t = 0; if (!pick[0] || millis() - t > 2500) { t = millis(); shopSample(pick, sizeof pick); }
    picLive(pick, 64, 14); if (dlCount()) snprintf(line, sizeof line, "loading: %d", dlCount()); else strcpy(line, "300+ free"); u8g2.drawStr(64, 54, line); u8g2.drawStr(64, 62, nFiles ? "from internet" : "try some!");
  }
  u8g2.sendBuffer();
}
bool arduboyRunning() {
#if HAS_PROMICRO
  if (chip && pmState() == PM_RUNNING) return true;
#endif
  return running && !paused;
}
#else
void arduboyOpen(const char*) { uiMessage("Arduboy game", "Needs GameOS Ultra", "with a Pro Micro chip", 1800); }
void arduboyService() {}
void appArduboyRun() { navBack(); }
bool arduboyRunning() { return false; }
#endif
