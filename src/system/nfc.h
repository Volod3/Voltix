// GameOS — NFC-модуль PN532 (лише Ultra): прочитати мітку і записати на неї посилання або текст
// ──────────────────────────────────────────────────────────────────────────────
// Модуль у режимі I2C (перемикачі на платі: 1 — ON, 2 — OFF): SDA → EXP4, SCL → EXP5, живлення 3.3 В.
// Працює з наклейками й брелоками NTAG213/215/216 та Ultralight: у них немає паролів, це «папірець» для посилань.
// Картки доступу, проїзні й банківські картки не читаються і не копіюються — лише показуємо, що це не мітка.
#pragma once
#include <Arduino.h>
#include "../config.h"
#if defined(BOARD_ULTRA)
enum NfcKind : uint8_t { NFC_NOTAG, NFC_NTAG, NFC_OTHER };
struct NfcTag { NfcKind kind; char type[14]; uint16_t bytes; bool readOnly, blank, link; char data[160]; };
bool nfcBegin();
void nfcEnd();
bool nfcPoll(NfcTag& t);                       // кликати щокадру; true — є нова відповідь (мітка або її відсутність)
bool nfcWrite(const char* data, bool link, char* err, size_t n);   // записати й перевірити читанням; "" — очистити
#endif
