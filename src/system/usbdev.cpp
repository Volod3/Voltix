// GameOS Ultra — приставка як USB-миша і клавіатура (опис — usbdev.h)
// ──────────────────────────────────────────────────────────────────────────────
// Один роз'єм, дві ролі: звичайно USB-C — послідовний порт (прошивання, термінал), а на час роботи пультом
// внутрішній перемикач віддає лінії контролеру USB OTG. Після виходу перемикач повертається назад.
#include "../voltix.h"
#include "usbdev.h"

#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <USBHIDMouse.h>
#include <USBHIDConsumerControl.h>
#include <esp32-hal-tinyusb.h>
extern "C" { void usbPhyOtg(); void usbPhySerialDetach(); void usbPhySerial(); }      // usbphy.c

static USBHIDKeyboard* kb = nullptr; static USBHIDMouse* ms = nullptr; static USBHIDConsumerControl* cc = nullptr;
static bool active = false;

bool usbPcStart() {
  if (vs.usbHost) return false;                                // роз'єм уже зайнятий: там клавіатура
  if (!kb) {
    kb = new USBHIDKeyboard(); ms = new USBHIDMouse(); cc = new USBHIDConsumerControl();
    USB.manufacturerName("Voltix"); USB.productName("GameOS controller");
    kb->begin(); ms->begin(); cc->begin();
    if (!USB.begin()) return false;
  } else { tud_disconnect(); usbPhyOtg(); delay(40); tud_connect(); }
  active = true; return true;
}
void usbPcStop() {
  if (!active) return;
  active = false; ms->release(MOUSE_LEFT | MOUSE_RIGHT); kb->releaseAll(); delay(30);
  tud_disconnect(); delay(20);
  usbPhySerialDetach(); delay(40);
  usbPhySerial();                // ПК побачить від'єднання пульта і знову знайде послідовний порт
}
bool usbPcActive() { return active; }
bool usbPcReady() { return active && tud_mounted() && !tud_suspended(); }
void usbPcMouse(uint8_t b, int dx, int dy, int wheel) {
  if (!usbPcReady()) return;
  static uint8_t now = 0;
  if (b != now) { for (uint8_t m : {MOUSE_LEFT, MOUSE_RIGHT}) if ((b ^ now) & m) { if (b & m) ms->press(m); else ms->release(m); } now = b; }
  if (dx || dy || wheel) ms->move(constrain(dx, -127, 127), constrain(dy, -127, 127), constrain(wheel, -127, 127));
}
void usbPcKey(uint8_t mod, uint8_t key) {
  if (!usbPcReady()) return;
  KeyReport r = {}; r.modifiers = mod; r.keys[0] = key; kb->sendReport(&r); delay(8);
  r = {}; kb->sendReport(&r); delay(4);
}
void usbPcMedia(uint16_t usage) { if (usbPcReady()) { cc->press(usage); delay(8); cc->release(); } }
#else
static bool active = false;                                    // емулятор: ПК «під'єднується» за мить
static uint32_t t0 = 0;
bool usbPcStart() { active = HAS_PROMICRO; t0 = millis(); return active; }
void usbPcStop() { active = false; }
bool usbPcActive() { return active; }
bool usbPcReady() { return active && millis() - t0 > 900; }
void usbPcMouse(uint8_t, int, int, int) {}
void usbPcKey(uint8_t, uint8_t) {}
void usbPcMedia(uint16_t) {}
#endif
