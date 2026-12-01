// uisim — сценарії: послідовності натискань і знімки екрана
#include "sim.h"
#include "../../src/system/net.h"
void appWifiRun();
void netLoop();
extern bool simWrongPass;

static void wifi() { netLoop(); appWifiRun(); }

static void scWifi() {
  currentMode = MODE_WIFI;
  simFrame(wifi, 30); simSnap("wifi_01_main");
  simPress(BTN_UP, wifi); simFrame(wifi, 5); simSnap("wifi_02_focus_moving");
  simFrame(wifi, 20); simSnap("wifi_03_focus_toggle");
  simPress(BTN_A, wifi); simFrame(wifi, 5); simSnap("wifi_04_toggle_anim");
  simFrame(wifi, 25);
  simPress(BTN_DOWN, wifi); simFrame(wifi, 25); simSnap("wifi_05_on_scan_focus");
  simPress(BTN_A, wifi); simFrame(wifi, 20); simSnap("wifi_06_scanning");
  simFrame(wifi, 80); simSnap("wifi_07_list");
  simPress(BTN_DOWN, wifi); simFrame(wifi, 3); simSnap("wifi_08_list_spring");
  simFrame(wifi, 20); simPress(BTN_DOWN, wifi); simPress(BTN_DOWN, wifi); simPress(BTN_DOWN, wifi);
  simFrame(wifi, 30); simSnap("wifi_09_list_scrolled");
  simPress(BTN_A, wifi, 3); simFrame(wifi, 30); simSnap("wifi_10_info_long");
  simPress(BTN_B, wifi); simFrame(wifi, 10);
  simPress(BTN_UP, wifi); simPress(BTN_UP, wifi); simPress(BTN_UP, wifi); simFrame(wifi, 20);
  simPress(BTN_A, wifi, 3); simFrame(wifi, 30); simSnap("wifi_11_info");
  simPress(BTN_B, wifi); simFrame(wifi, 20);
  simHold(BTN_A, wifi, 35); simSnap("wifi_12_hold_bar");
  simHold(BTN_A, wifi, 30); simFrame(wifi, 20); simSnap("wifi_13_keyboard");
  const uint8_t seq[] = {BTN_DOWN, BTN_RIGHT, BTN_RIGHT, BTN_A, BTN_DOWN, BTN_A, BTN_RIGHT, BTN_A};
  for (uint8_t k : seq) simPress(k, wifi);
  simFrame(wifi, 20); simSnap("wifi_14_keyboard_typed");
  simPress(BTN_DOWN, wifi);                       // ряд службових клавіш
  for (int i = 0; i < 5; i++) simPress(BTN_RIGHT, wifi);   // до «OK»
  simFrame(wifi, 20); simSnap("wifi_14b_keyboard_ok");
  simPress(BTN_A, wifi); simFrame(wifi, 30); simSnap("wifi_15_connecting");
  simFrame(wifi, 120); simSnap("wifi_16_connected_check");
  simFrame(wifi, 120); simSnap("wifi_17_status");
  simPress(BTN_B, wifi); simFrame(wifi, 30); simSnap("wifi_18_main_connected");
}

static void scToast() {
  currentMode = MODE_WIFI;
  simFrame(wifi, 10); uiToast("Hotspot is on", ICON_RADIO); simFrame(wifi, 8); simSnap("toast_01");
  simFrame(wifi, 30); simSnap("toast_02");
}

void runScenarios(const char* only) {
  struct { const char* n; void (*f)(); } all[] = {{"wifi", scWifi}, {"toast", scToast}};
  for (auto& s : all) if (!only || strstr(s.n, only)) s.f();
}
