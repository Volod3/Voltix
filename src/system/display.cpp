// Voltix — дисплей з частковим оновленням (див. display.h)
#include "sleep.h"
#include "../voltix.h"
#include <Wire.h>
#include "i2cbus.h"

#if DISPLAY_ASYNC
// ═══════════ Задача екрана (Ultra) ═══════════════════════════════════════════
// Сторінка 128 байтів іде одним I2C-пакетом разом із командами позиції (u8g2 ділить її на десяток
// пакетів по 32 байти). Повний кадр — ~12 мс, типовий — 2–4 мс, бо шлемо лише змінені відрізки.
static uint8_t txNext[1024], txShown[1024], txNow[1024];
static volatile bool txForce = true, txPending = false;
static uint8_t oledAddr = 0x3C;
static SemaphoreHandle_t txLock = nullptr;
static TaskHandle_t txTask = nullptr; static SemaphoreHandle_t txFree = nullptr;
static uint32_t* txErrs = nullptr;
static void (*txRecover)() = nullptr;

static int sendSpan(uint8_t page, uint8_t x0, uint8_t x1, const uint8_t* d) {
  uint8_t c = x0 + 2;                                  // SH1106: пам'ять 132 стовпці, видимі з 2-го
  const uint8_t head[7] = {0x80, (uint8_t)(0xB0 | page), 0x80, (uint8_t)(c & 15), 0x80, (uint8_t)(0x10 | (c >> 4)), 0x40};
  return busWrite(0, oledAddr, head, sizeof head, d + x0, x1 - x0 + 1);
}
// Те саме для u8g2: запуск екрана, сон. Одночасно ними користується лише хтось один
static uint8_t busBytes(u8x8_t* u, uint8_t msg, uint8_t n, void* p) {
  static uint8_t b[40], k = 0; const uint8_t* d = (const uint8_t*)p;
  switch (msg) {
    case U8X8_MSG_BYTE_INIT: busBegin(0, u->pins[U8X8_PIN_I2C_DATA], u->pins[U8X8_PIN_I2C_CLOCK], u->bus_clock ? u->bus_clock : 400000); break;
    case U8X8_MSG_BYTE_START_TRANSFER: k = 0; break;
    case U8X8_MSG_BYTE_SEND: while (n-- && k < sizeof b) b[k++] = *d++; break;
    case U8X8_MSG_BYTE_END_TRANSFER: busWrite(0, u8x8_GetI2CAddress(u) >> 1, b, k, nullptr, 0); break;
    case U8X8_MSG_BYTE_SET_DC: break;
    default: return 0;
  }
  return 1;
}
static volatile int16_t txContrast = -1; static int16_t lastContrast = -1;      // яскравість теж шле задача екрана: основний цикл шини не торкається і чекати на неї не може

uint16_t displayLate[8][2]; uint8_t displayLateN = 0;     // кадри, що дісталися екрана пізніше ніж за 45 мс: коли, скільки (команда jank)
static volatile uint32_t txAt = 0;
uint32_t displayShown = 0, displayLost = 0;              // скільки кадрів дійшло до екрана і скільки замінив новіший, не дочекавшись черги (pm stat)
static void displayTask(void*) {
  uint8_t bad = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY); int fail = BUS_OK;
    const int c = txContrast; if (c >= 0) { txContrast = -1; const uint8_t k[3] = {0, 0x81, (uint8_t)c}; fail = busWrite(0, oledAddr, k, 3, nullptr, 0); if (!fail) lastContrast = c; else if (txContrast < 0) txContrast = c; }
    xSemaphoreTake(txLock, portMAX_DELAY);
    memcpy(txNow, txNext, 1024); bool force = txForce; txForce = false; txPending = false; const uint32_t at = txAt;
    xSemaphoreGive(txLock); xSemaphoreGive(txFree);
    for (uint8_t p = 0; p < 8 && !fail; p++) {
      const uint8_t* n = txNow + p * 128; uint8_t* o = txShown + p * 128;
      int x = 0;
      while (x < 128) {
        while (x < 128 && !force && n[x] == o[x]) x++;
        if (x >= 128) break;
        int a = x, last = x;                            // відрізок; малі однакові проміжки дешевше послати, ніж починати пакет
        for (x++; x < 128 && x - last <= 10; x++) if (force || n[x] != o[x]) last = x;
        if ((fail = sendSpan(p, a, last, n))) break;
        memcpy(o + a, n + a, last - a + 1);
        x = last + 1;
      }
    }
    if (!fail) { bad = 0; displayShown++; const uint32_t late = millis() - at; if (late > 45) { displayLate[displayLateN & 7][0] = (uint16_t)min(65535u, (unsigned)(at / 10)); displayLate[displayLateN & 7][1] = (uint16_t)min(65535u, (unsigned)late); displayLateN = displayLateN == 255 ? 8 : displayLateN + 1; } continue; }
    // Збій шини (поганий контакт, просідання): повторюємо кадр цілком. Екран не відгукнувся зовсім — могло пропасти живлення, і він забув налаштування: запускаємо заново
    if (txErrs) (*txErrs)++;
    txForce = true;
    vTaskDelay(pdMS_TO_TICKS(bad < 5 ? 5 : 200));
    if ((++bad >= 5 || fail == BUS_NACK) && txRecover) txRecover();
    if (bad > 200) bad = 5;
    xTaskNotifyGive(txTask);
  }
}

bool arduboyRunning();
uint32_t displayWaitUs = 0;                              // скільки кадр чекав на екран: це не робота процесора
void VoltixDisplay::push(const uint8_t* frame, bool force) {
  // Екран ще не забрав попередній кадр — чекаємо, а не затираємо його: інакше на 120 к/с кадри випадали через раз і рух смикався
  if (txPending && !arduboyRunning()) { uint32_t t = micros(); while (txPending && micros() - t < 20000) xSemaphoreTake(txFree, pdMS_TO_TICKS(5)); displayWaitUs += micros() - t; }
  xSemaphoreTake(txLock, portMAX_DELAY);
  if (inv) for (int i = 0; i < 1024; i += 4) *(uint32_t*)(txNext + i) = ~*(const uint32_t*)(frame + i); else memcpy(txNext, frame, 1024);
  if (force) txForce = true; if (!txPending) txAt = millis(); else displayLost++; txPending = true;
  xSemaphoreGive(txLock);
  xTaskNotifyGive(txTask);
}

bool VoltixDisplay::begin() {
  getU8x8()->byte_cb = busBytes;
  bool ok = U8G2_SH1106_128X64_NONAME_F_HW_I2C::begin();
  uint8_t a = getU8x8()->i2c_address >> 1; if (a && a < 0x78) oledAddr = a;
  if (!txTask) {
    memset(txShown, 0, 1024);
    txLock = xSemaphoreCreateMutex(); txFree = xSemaphoreCreateBinary(); txErrs = &errs;
    txRecover = [] { ::u8g2.initDisplay(); ::u8g2.setPowerSave(0); if (txContrast < 0) txContrast = lastContrast; };
    xTaskCreatePinnedToCore(displayTask, "display", 3072, nullptr, 4, &txTask, 1);      // не на ядрі Wi-Fi: запуск радіо забирав його цілком, і екран стояв 0.37 с посеред вступу
  }
  contrastNow = -1;
  return ok;
}
#else
bool VoltixDisplay::begin() { contrastNow = -1; return U8G2_SH1106_128X64_NONAME_F_HW_I2C::begin(); }
void VoltixDisplay::push(const uint8_t*, bool) {}
uint32_t displayWaitUs = 0;
#endif

void VoltixDisplay::setContrast(uint8_t v) {
  v = powerContrast(v);
  if (contrastNow == v) return;                         // заставка просить те саме щокадру — не займаємо шину
  contrastNow = v;
#if DISPLAY_ASYNC
  if (txTask) { txContrast = v; xTaskNotifyGive(txTask); return; }
#endif
  U8G2::setContrast(v);
}
void VoltixDisplay::setPowerSave(uint8_t off) { U8G2::setPowerSave(off); }

#if defined(GAMEOS_EMU)
void textCheckFrame(), textCheckReset();
#endif
void VoltixDisplay::sendBuffer() {
#if defined(GAMEOS_EMU)
  textCheckFrame();   // до сповіщень: вони лежать поверх навмисно
#endif
  uiOverlay();   // сповіщення і лічильник кадрів — поверх будь-якого екрана
#if defined(GAMEOS_EMU)
  textCheckReset();
#endif
  uint8_t* buf = getBufferPtr();
  static uint8_t fresh[1024];
  bool composed = false;
  if (transDur) { memcpy(fresh, buf, 1024); composeTransition(buf); composed = true; }
  bool changed = false;
#if DISPLAY_ASYNC
  if (!shadowValid || invDirty || memcmp(shadow, buf, 1024)) {
    invDirty = false;
    push(buf, !shadowValid);
    writing = writing + 1; memcpy(shadow, buf, 1024); writing = writing + 1; shadowValid = true; changed = true;
  }
  if (composed) memcpy(buf, fresh, 1024);
#else
  if (invDirty) { shadowValid = false; invDirty = false; }
  writing = writing + 1;
  const uint8_t flip = inv ? 0xFF : 0;
  if (!shadowValid) {
    memcpy(shadow, buf, 1024);
    if (flip) for (int i = 0; i < 1024; i++) buf[i] ^= flip;
    U8G2::sendBuffer();
    if (flip) memcpy(buf, shadow, 1024);
    shadowValid = true;
    changed = true;
  } else {
    // 8 сторінок по 16 плиток; шлемо суцільні відрізки змінених плиток
    for (uint8_t page = 0; page < 8; page++) {
      const uint8_t* row = buf + page * 128;
      uint8_t* srow = shadow + page * 128;
      int8_t runStart = -1;
      for (uint8_t t = 0; t <= 16; t++) {
        bool diff = (t < 16) && memcmp(row + t * 8, srow + t * 8, 8) != 0;
        if (diff && runStart < 0) runStart = t;
        if (!diff && runStart >= 0) {
          memcpy(srow + runStart * 8, row + runStart * 8, (t - runStart) * 8);
          uint8_t* cut = buf + page * 128 + runStart * 8; int cn = (t - runStart) * 8;
          if (flip) for (int i = 0; i < cn; i++) cut[i] ^= flip;
          updateDisplayArea(runStart, page, t - runStart, 1);
          if (flip) for (int i = 0; i < cn; i++) cut[i] ^= flip;
          runStart = -1;
          changed = true;
        }
      }
    }
  }
  writing = writing + 1;
  if (composed) memcpy(buf, fresh, 1024);  // екран далі малює поверх свого кадру, а не суміші
#endif
  uiOverlayUndo();
  if (changed) { seq++; frames++; seqAt = millis(); }
  // лічильник кадрів (рахуємо всі виклики — це і є частота інтерфейсу)
  fpsCount++;
  uint32_t now = millis();
  if (now - fpsT >= 1000) { fpsValue = min<uint32_t>(255, (fpsCount * 1000UL + (now - fpsT) / 2) / (now - fpsT)); fpsCount = 0; fpsT = now; }
}

uint32_t VoltixDisplay::copyFrame(uint8_t* to, uint32_t& at) const {
  for (int i = 0; ; i++) { const uint32_t w = writing; memcpy(to, shadow, 1024); at = seqAt; const uint32_t s = seq; if ((w == writing && !(w & 1)) || i > 3) return s; delayMicroseconds(40); }
}

// Кадр одразу з емулятора: u8g2 ділить передачу на пакети по 32 байти (+ окремі команди на кожну плитку),
// через що повний кадр займав ~70 мс. Тут — по сторінці: 3 байти команд і 2 пакети по 64 байти даних.
void VoltixDisplay::sendFrameFast(const uint8_t* frame) {
#if DISPLAY_ASYNC
  if (shadowValid && !invDirty && !memcmp(shadow, frame, 1024)) return;
  invDirty = false;
  push(frame, !shadowValid);
  writing = writing + 1; memcpy(shadow, frame, 1024); writing = writing + 1; shadowValid = true; seq++; frames++; seqAt = millis();
#else
  uint8_t addr = getU8x8()->i2c_address >> 1;
  if (!addr) addr = 0x3C;
  for (uint8_t page = 0; page < 8; page++) {
    const uint8_t* row = frame + page * 128;
    uint8_t* srow = shadow + page * 128;
    if (shadowValid && !memcmp(row, srow, 128)) continue;
    Wire.beginTransmission(addr);
    Wire.write((uint8_t)0x00); Wire.write((uint8_t)(0xB0 | page)); Wire.write((uint8_t)0x02); Wire.write((uint8_t)0x10);   // SH1106: зсув колонок на 2
    Wire.endTransmission(true);
    for (uint8_t h = 0; h < 2; h++) {
      Wire.beginTransmission(addr);
      Wire.write((uint8_t)0x40); for (int i = 0; i < 64; i++) Wire.write((uint8_t)(row[h * 64 + i] ^ (inv ? 0xFF : 0)));
      Wire.endTransmission(true);
    }
    memcpy(srow, row, 128);
  }
  shadowValid = true;
  seq++; frames++; seqAt = millis();
#endif
}

void VoltixDisplay::sendBufferFull() {
#if DISPLAY_ASYNC
  push(getBufferPtr(), true);
  memcpy(shadow, getBufferPtr(), 1024); shadowValid = true;
#else
  shadowValid = false; uint8_t* b = getBufferPtr(); memcpy(shadow, b, 1024);
  if (inv) for (int i = 0; i < 1024; i++) b[i] ^= 0xFF;
  U8G2::sendBuffer();
  memcpy(b, shadow, 1024); shadowValid = true;
#endif
  invDirty = false;
  seq++; seqAt = millis();
}

uint32_t displayBusHz(uint8_t level) {
  return level == 0 ? 400000UL : level == 1 ? 800000UL : 1000000UL;
}

void displaySetSpeed(uint8_t level) {
  uint32_t hz = displayBusHz(level);
  u8g2.setBusClock(hz);
#if DISPLAY_ASYNC
  busSpeed(0, hz);
#else
  Wire.setClock(hz);
#endif
  u8g2.invalidate();
}

void VoltixDisplay::startTransition(int8_t dir, uint16_t ms) {
  if (vs.animSpeed == 3 || vs.transStyle == 2 || !shadowValid) return;
  if (vs.transStyle == 1) dir = 0;     // «розчинення» замість ковзання
  memcpy(old, shadow, 1024);          // те, що зараз на екрані
  transDir = dir;
  transDur = vs.animSpeed == 0 ? ms * 3 / 2 : vs.animSpeed == 2 ? ms * 2 / 3 : ms;
  transT = millis();
}

void VoltixDisplay::composeTransition(uint8_t* buf) {
  uint32_t e = millis() - transT;
  if (e >= transDur) { transDur = 0; return; }
  float t = easeOutCubic((float)e / transDur);
  static uint8_t nw[1024];
  memcpy(nw, buf, 1024);
  if (transDir == 1 || transDir == -1) {
    int off = (int)(t * 128);           // наскільки новий кадр заїхав
    for (int page = 0; page < 8; page++) {
      uint8_t* o = old + page * 128; uint8_t* n = nw + page * 128; uint8_t* d = buf + page * 128;
      for (int x = 0; x < 128; x++) {
        if (transDir == 1) {
          // старий їде вліво повільніше (паралакс), новий накриває справа
          int ox = x + off / 3;
          d[x] = (x >= 128 - off) ? n[x - (128 - off)] : (ox < 128 ? o[ox] : 0);
          if (x == 128 - off - 1) d[x] = 0xFF;   // тонка «тінь» по краю картки
        } else {
          int ox = x - off / 3;
          d[x] = (x < off) ? n[x + (128 - off)] : (ox >= 0 ? o[ox] : 0);
          if (x == off) d[x] = 0xFF;
        }
      }
    }
  } else if (transDir == 2 || transDir == -2) {
    int off = (int)(t * 64);            // зсув по вертикалі в пікселях
    // будуємо по стовпцях: 64 біти на стовпець
    for (int x = 0; x < 128; x++) {
      uint64_t co = 0, cn = 0;
      for (int p = 0; p < 8; p++) { co |= (uint64_t)old[p * 128 + x] << (p * 8); cn |= (uint64_t)nw[p * 128 + x] << (p * 8); }
      uint64_t r;
      if (transDir == 2) r = (off >= 64 ? 0 : (co >> off)) | (off == 0 ? 0 : (cn << (64 - off)));   // новий знизу
      else               r = (off >= 64 ? 0 : (co << off)) | (off == 0 ? 0 : (cn >> (64 - off)));  // новий згори
      for (int p = 0; p < 8; p++) buf[p * 128 + x] = (uint8_t)(r >> (p * 8));
    }
  } else {
    // розчинення: впорядкований растр 4×4 — нові пікселі з'являються за порогом
    static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    int th = (int)(t * 16);
    for (int page = 0; page < 8; page++)
      for (int x = 0; x < 128; x++) {
        uint8_t m = 0;
        for (int b = 0; b < 8; b++) if (bayer[((page * 8 + b) & 3) * 4 + (x & 3)] < th) m |= 1 << b;
        int i = page * 128 + x;
        buf[i] = (nw[i] & m) | (old[i] & ~m);
      }
  }
}

void VoltixDisplay::drawLine(int x0, int y0, int x1, int y1) {
  if ((x0 | y0 | x1 | y1) >= 0) { U8G2::drawLine(x0, y0, x1, y1); return; }
  if (max(x0, x1) < 0 || max(y0, y1) < 0) return;
  const int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1; int e = dx + dy;
  for (int n = min(dx - dy, 2000); n >= 0; n--) {
    if ((x0 | y0) >= 0) drawPixel(x0, y0);
    if (x0 == x1 && y0 == y1) return;
    const int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; }
  }
}
