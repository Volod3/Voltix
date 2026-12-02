// GameOS Ultra — провідна USB-клавіатура і миша (USB-C як хост, ESP32-S3)
// ──────────────────────────────────────────────────────────────────────────────
// Вмикається в «Налаштування → Controls → USB keyboard» і діє після перезапуску:
// USB-C перемикається з «послідовного порту» на хост, тому журнал Serial по USB зникає
// (прошивати можна як завжди — утримуючи BOOT). Клавіатурі потрібне живлення 5 В на VBUS
// (OTG-перехідник). Пристрої працюють у «boot»-режимі HID — його підтримують усі.
#include "../voltix.h"
#include "blehost.h"

#if defined(BOARD_ULTRA) && !defined(GAMEOS_EMU)
#include <usb/usb_host.h>

static usb_host_client_handle_t client = nullptr;
static usb_device_handle_t dev = nullptr;
static volatile uint8_t newAddr = 0; static volatile bool gone = false;
static usb_transfer_t* inX[2] = {}; static int nIn = 0;
static bool usbOn = false;

static void inCb(usb_transfer_t* t) {
  if (t->status == USB_TRANSFER_STATUS_COMPLETED && t->actual_num_bytes)
    hidInjectReport(t->data_buffer, t->actual_num_bytes, (uint8_t)(uintptr_t)t->context);
  if (dev && t->status != USB_TRANSFER_STATUS_NO_DEVICE && t->status != USB_TRANSFER_STATUS_CANCELED) usb_host_transfer_submit(t);
}
static void ctrlCb(usb_transfer_t* t) { usb_host_transfer_free(t); }

static void clientEv(const usb_host_client_event_msg_t* m, void*) {
  if (m->event == USB_HOST_CLIENT_EVENT_NEW_DEV) newAddr = m->new_dev.address;
  else if (m->event == USB_HOST_CLIENT_EVENT_DEV_GONE) gone = true;
}

static void setBootProtocol(uint8_t ifn) {
  usb_transfer_t* t;
  if (usb_host_transfer_alloc(8, 0, &t) != ESP_OK) return;
  uint8_t* s = t->data_buffer;                 // SET_PROTOCOL(boot): 21 0B 0000 ifn 0000
  s[0] = 0x21; s[1] = 0x0B; s[2] = 0; s[3] = 0; s[4] = ifn; s[5] = 0; s[6] = 0; s[7] = 0;
  t->num_bytes = 8; t->device_handle = dev; t->bEndpointAddress = 0; t->callback = ctrlCb; t->context = nullptr;
  if (usb_host_transfer_submit_control(client, t) != ESP_OK) usb_host_transfer_free(t);
}

static void openDev(uint8_t addr) {
  if (usb_host_device_open(client, addr, &dev) != ESP_OK) { dev = nullptr; return; }
  const usb_config_desc_t* cfg;
  if (usb_host_get_active_config_descriptor(dev, &cfg) != ESP_OK) return;
  const uint8_t* p = (const uint8_t*)cfg; int total = cfg->wTotalLength;
  int ifn = -1; uint8_t kind = 0; bool hid = false;
  for (int i = 0; i + 1 < total && p[i]; i += p[i]) {
    uint8_t type = p[i + 1];
    if (type == 4) { ifn = p[i + 2]; hid = p[i + 5] == 3 && p[i + 6] == 1; kind = p[i + 7] == 1 ? 1 : p[i + 7] == 2 ? 2 : 0; }
    else if (type == 5 && hid && nIn < 2 && (p[i + 2] & 0x80) && (p[i + 3] & 3) == 3) {
      if (usb_host_interface_claim(client, dev, ifn, 0) != ESP_OK) continue;
      setBootProtocol(ifn);
      uint16_t mps = p[i + 4] | (p[i + 5] << 8);
      usb_transfer_t* t;
      if (usb_host_transfer_alloc(mps, 0, &t) != ESP_OK) continue;
      t->device_handle = dev; t->bEndpointAddress = p[i + 2]; t->callback = inCb;
      t->context = (void*)(uintptr_t)kind; t->num_bytes = mps;
      inX[nIn++] = t; usb_host_transfer_submit(t);
      hid = false;
    }
  }
  if (nIn) uiToast(kind == 2 ? "USB mouse connected" : "USB keyboard connected", ICON_KEYBOARD);
}

static void closeDev() {
  for (int i = 0; i < nIn; i++) { usb_host_transfer_free(inX[i]); inX[i] = nullptr; }
  nIn = 0;
  if (dev) { usb_host_device_close(client, dev); dev = nullptr; }
  uiToast("USB device removed", ICON_KEYBOARD);
}

static void libTask(void*) { for (;;) { uint32_t f; usb_host_lib_handle_events(portMAX_DELAY, &f); if (f & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all(); } }
static void clientTask(void*) {
  for (;;) {
    usb_host_client_handle_events(client, pdMS_TO_TICKS(20));
    if (newAddr) { uint8_t a = newAddr; newAddr = 0; if (!dev) openDev(a); }
    if (gone) { gone = false; closeDev(); }
  }
}

void usbHostBegin() {
  if (usbOn) return;
  usb_host_config_t hc = {}; hc.skip_phy_setup = false; hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
  if (usb_host_install(&hc) != ESP_OK) return;
  xTaskCreatePinnedToCore(libTask, "usbLib", 4096, nullptr, 2, nullptr, 0);
  usb_host_client_config_t cc = {}; cc.is_synchronous = false; cc.max_num_event_msg = 5;
  cc.async.client_event_callback = clientEv; cc.async.callback_arg = nullptr;
  if (usb_host_client_register(&cc, &client) != ESP_OK) return;
  xTaskCreatePinnedToCore(clientTask, "usbCli", 4096, nullptr, 2, nullptr, 0);
  usbOn = true;
}
bool usbHostActive() { return usbOn; }
#else
void usbHostBegin() {}
bool usbHostActive() { return false; }
#endif
