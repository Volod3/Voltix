// GameOS Ultra — внутрішній перемикач USB-C: контролер OTG або вбудований послідовний порт.
// Окремий файл мовою C: заголовок ядра usb_phy_ll.h у C++ не збирається.
#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include "hal/usb_phy_ll.h"
#include "soc/usb_wrap_struct.h"
#include "soc/usb_serial_jtag_struct.h"
void usbPhyOtg(void) { usb_phy_ll_int_otg_enable(&USB_WRAP); }
void usbPhySerialDetach(void) { USB_SERIAL_JTAG.conf0.pad_pull_override = 1; USB_SERIAL_JTAG.conf0.dp_pullup = 0; }
void usbPhySerial(void) { usb_phy_ll_int_jtag_enable(&USB_SERIAL_JTAG); }
#endif
