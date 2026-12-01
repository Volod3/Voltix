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

void launcherMainRun(); void launcherGamesRun(); void launcherAppsRun();
static void menu() { netLoop(); if (currentMode == MODE_MENU) launcherMainRun(); else if (currentMode == MODE_GAMES) launcherGamesRun(); else if (currentMode == MODE_OTHER) launcherAppsRun(); else { u8g2.clearBuffer(); u8g2.sendBuffer(); } }
static void scMenu() {
  currentMode = MODE_MENU; simFrame(menu, 40); simSnap("menu_01_main");
  simPress(BTN_RIGHT, menu); simFrame(menu, 4); simSnap("menu_02_slide");
  simFrame(menu, 40); simSnap("menu_03_apps");
  simPress(BTN_RIGHT, menu); simFrame(menu, 40); simSnap("menu_04_tools");
  simPress(BTN_RIGHT, menu); simFrame(menu, 40); simSnap("menu_05_wifi");
  simPress(BTN_RIGHT, menu); simFrame(menu, 40); simSnap("menu_06_internet");
  simPress(BTN_RIGHT, menu); simFrame(menu, 40); simSnap("menu_07_files");
  simPress(BTN_RIGHT, menu); simFrame(menu, 40); simSnap("menu_08_settings");
  simPress(BTN_RIGHT, menu); simFrame(menu, 6); simSnap("menu_09_wrap");
  simFrame(menu, 40);
  simPress(BTN_UP, menu); simFrame(menu, 6); simSnap("menu_10_panel_opening");
  simFrame(menu, 40); simSnap("menu_11_panel");
  simPress(BTN_RIGHT, menu); simPress(BTN_A, menu, 3); simFrame(menu, 20); simSnap("menu_12_panel_toggle");
  simPress(BTN_DOWN, menu); simPress(BTN_DOWN, menu); simFrame(menu, 20); simSnap("menu_13_panel_slider");
  simPress(BTN_B, menu); simFrame(menu, 8); simSnap("menu_14_panel_closing");
  simFrame(menu, 40);
  simPress(BTN_A, menu); simFrame(menu, 6); simSnap("menu_15_enter_games_transition");
  simFrame(menu, 40); simSnap("menu_16_games");
  simPress(BTN_DOWN, menu); simPress(BTN_DOWN, menu); simPress(BTN_DOWN, menu); simFrame(menu, 4); simSnap("menu_17_games_scroll_spring");
  simFrame(menu, 30); simSnap("menu_18_games_scrolled");
  simPress(BTN_B, menu); simFrame(menu, 40);
  simPress(BTN_RIGHT, menu); simFrame(menu, 30);
  simPress(BTN_A, menu); simFrame(menu, 40); simSnap("menu_19_apps_list");
}

void appInternetRun();
static void inet() { netLoop(); appInternetRun(); }
static void scInternet() {
  currentMode = MODE_INTERNET; simFrame(inet, 20); simSnap("inet_01_offline");
  netSetRadio(true); netConnect("Home", "x"); simFrame(inet, 120); simSnap("inet_02_home");
  simPress(BTN_A, inet); simFrame(inet, 30); simSnap("inet_03_weather_now");
  simPress(BTN_RIGHT, inet); simFrame(inet, 6); simSnap("inet_04_weather_swipe");
  simFrame(inet, 60); simSnap("inet_05_weather_hourly");
  simPress(BTN_RIGHT, inet); simFrame(inet, 40); simSnap("inet_06_weather_days");
  simPress(BTN_B, inet); simPress(BTN_DOWN, inet); simPress(BTN_A, inet); simFrame(inet, 30); simSnap("inet_07_rates");
  simPress(BTN_B, inet); simPress(BTN_DOWN, inet); simPress(BTN_A, inet); simFrame(inet, 30); simSnap("inet_08_ip");
  simPress(BTN_B, inet); simPress(BTN_DOWN, inet); simPress(BTN_A, inet); simFrame(inet, 30); simSnap("inet_09_ping");
  simPress(BTN_B, inet); simPress(BTN_DOWN, inet); simPress(BTN_A, inet); simFrame(inet, 30); simSnap("inet_10_clock");
}

void appFlashlightRun();
static void fl() { appFlashlightRun(); }
static void scFlash() {
  currentMode = MODE_FLASHLIGHT; simFrame(fl, 20); simSnap("flash_01_off");
  simPress(BTN_A, fl); simFrame(fl, 5); simSnap("flash_02_turning_on");
  simFrame(fl, 30); simSnap("flash_03_on");
  simPress(BTN_LEFT, fl); simPress(BTN_LEFT, fl); simFrame(fl, 30); simSnap("flash_04_dim");
  simPress(BTN_DOWN, fl); simFrame(fl, 4); simSnap("flash_05_mode_slide");
  simPress(BTN_DOWN, fl); simPress(BTN_DOWN, fl); simFrame(fl, 30); simSnap("flash_06_candle");
  simPress(BTN_DOWN, fl); simPress(BTN_DOWN, fl); simFrame(fl, 30); simSnap("flash_07_screen");
}

void appCalculatorRun(); void appTimerRun(); void timerService(); void appStopwatchRun(); void appBatteryRun(); void batteryService();
static void calc() { appCalculatorRun(); }
static void press(uint8_t k, int n = 1) { for (int i = 0; i < n; i++) simPress(k, calc); }
static void scCalc() {
  currentMode = MODE_CALCULATOR; simFrame(calc, 20); simSnap("calc_01");
  // 12 + 3 x 4 =   (курсор стартує на «=», ряд 3 кол 4)
  press(BTN_UP, 1); press(BTN_LEFT, 4); press(BTN_UP, 1); press(BTN_A);   // ряд 2 кол 0 → «1»? ряд1 кол0 = 4
  simFrame(calc, 10); simSnap("calc_02_typed");
  press(BTN_DOWN); press(BTN_RIGHT); press(BTN_A);      // «2»
  press(BTN_DOWN); press(BTN_RIGHT, 2); press(BTN_A);   // «+»
  press(BTN_UP); press(BTN_LEFT); press(BTN_A);         // «3»
  press(BTN_UP, 2); press(BTN_RIGHT); press(BTN_A);     // «/»
  press(BTN_DOWN, 2); press(BTN_LEFT, 2); press(BTN_A); // «2»
  simFrame(calc, 20); simSnap("calc_03_expr");
  press(BTN_DOWN); press(BTN_RIGHT, 3); simFrame(calc, 2); press(BTN_A); simFrame(calc, 3); simSnap("calc_04_result_pop");
  simFrame(calc, 30); simSnap("calc_05_result");
}
static void tm() { timerService(); appTimerRun(); }
static void scTimer() {
  currentMode = MODE_TIMER; simFrame(tm, 20); simSnap("timer_01_setup");
  simPress(BTN_UP, tm); simFrame(tm, 3); simSnap("timer_02_roll");
  simFrame(tm, 20); simPress(BTN_RIGHT, tm); simFrame(tm, 3); simSnap("timer_03_field_move");
  simFrame(tm, 20); simPress(BTN_A, tm); simFrame(tm, 600); simSnap("timer_04_running");
  simPress(BTN_A, tm); simFrame(tm, 20); simSnap("timer_05_paused");
  simPress(BTN_A, tm); simFrame(tm, 22100); simSnap("timer_06_ring_a");
  simFrame(tm, 11); simSnap("timer_07_ring_b");
}
static void sw() { appStopwatchRun(); }
static void scStopwatch() {
  currentMode = MODE_STOPWATCH; simFrame(sw, 10); simSnap("sw_01");
  simPress(BTN_A, sw); simFrame(sw, 400); simPress(BTN_RIGHT, sw); simFrame(sw, 330); simPress(BTN_RIGHT, sw); simFrame(sw, 520); simPress(BTN_RIGHT, sw);
  simFrame(sw, 100); simSnap("sw_02_laps");
}
static void bat() { batteryService(); appBatteryRun(); }
static void scBattery() {
  int lv[5] = {96, 64, 35, 18, 6};
  for (int i = 0; i < 5; i++) {
    simBattery = lv[i]; currentMode = MODE_MENU; simFrame(bat, 1); currentMode = MODE_BATTERY_INFO;
    simFrame(bat, 80); char n[32]; snprintf(n, 32, "bat_%02d_%d", i + 1, lv[i]); simSnap(n);
  }
  simPress(BTN_RIGHT, bat); simFrame(bat, 30); simSnap("bat_06_graph");
}

void appSettingsRun();
static void st() { appSettingsRun(); }
static void scSettings() {
  currentMode = MODE_SETTINGS; simFrame(st, 30); simSnap("set_01_cats");
  simPress(BTN_A, st); simFrame(st, 30); simSnap("set_02_display");
  simPress(BTN_LEFT, st); simPress(BTN_LEFT, st); simFrame(st, 10); simSnap("set_03_slider");
  simPress(BTN_DOWN, st); simPress(BTN_A, st); simFrame(st, 6); simSnap("set_04_toggle_anim");
  simFrame(st, 20); simPress(BTN_DOWN, st); simFrame(st, 20); simSnap("set_05_choice");
  simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simFrame(st, 30); simSnap("set_06_scrolled");
  simPress(BTN_B, st); simFrame(st, 20); simPress(BTN_DOWN, st); simPress(BTN_A, st); simFrame(st, 30); simSnap("set_07_sound");
  simPress(BTN_B, st); simFrame(st, 10); simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_A, st); simFrame(st, 30); simSnap("set_08_network");
  simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_A, st); simFrame(st, 20); simSnap("set_09_city_kb");
  simHold(BTN_B, st, 50); simFrame(st, 10);
  simPress(BTN_B, st); simFrame(st, 10); simPress(BTN_DOWN, st); simPress(BTN_DOWN, st); simPress(BTN_A, st); simFrame(st, 30); simSnap("set_10_system");
}

void appAboutRun();
static void ab() { appAboutRun(); }
static void scAbout() {
  currentMode = MODE_INFORMATION; simFrame(ab, 8); simSnap("about_01_logo_anim");
  simFrame(ab, 60); simSnap("about_02_logo");
  for (int i = 0; i < 4; i++) simPress(BTN_A, ab); simFrame(ab, 10); simSnap("about_03_taps");
  simPress(BTN_RIGHT, ab); simFrame(ab, 5); simSnap("about_04_swipe");
  simFrame(ab, 30); simSnap("about_05_device");
  simPress(BTN_RIGHT, ab); simFrame(ab, 30); simSnap("about_06_net");
  simPress(BTN_RIGHT, ab); simFrame(ab, 30); simSnap("about_07_keys");
  simPress(BTN_RIGHT, ab); simFrame(ab, 30); simSnap("about_08_thanks");
  const uint8_t code[10] = {BTN_UP, BTN_UP, BTN_DOWN, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_LEFT, BTN_RIGHT, BTN_B, BTN_A};
  for (uint8_t k : code) simPress(k, ab);
  simFrame(ab, 40); simSnap("about_09_matrix");
}

void appFilesRun();
static void fs() { appFilesRun(); }
static void scFiles() {
  currentMode = MODE_FILES; simFrame(fs, 30); simSnap("files_01_root");
  simPress(BTN_DOWN, fs); simPress(BTN_A, fs); simFrame(fs, 30); simSnap("files_02_images");
  simPress(BTN_DOWN, fs); simPress(BTN_A, fs); simFrame(fs, 30); simSnap("files_03_bmp_photo");
  simPress(BTN_LEFT, fs); simFrame(fs, 30); simSnap("files_04_vxi");
  simPress(BTN_B, fs); simFrame(fs, 10); simPress(BTN_B, fs); simFrame(fs, 20);
  simPress(BTN_UP, fs); simPress(BTN_A, fs); simFrame(fs, 10); simPress(BTN_A, fs); simFrame(fs, 40); simSnap("files_05_text");
  simPress(BTN_A, fs); simPress(BTN_RIGHT, fs); simFrame(fs, 30); simSnap("files_06_text_big");
  simPress(BTN_B, fs); simFrame(fs, 10); simPress(BTN_B, fs); simFrame(fs, 20);
  for (int i = 0; i < 4; i++) simPress(BTN_DOWN, fs);
  simPress(BTN_A, fs); simFrame(fs, 10); simPress(BTN_A, fs); simFrame(fs, 37); simSnap("files_07_video");
  simPress(BTN_A, fs); simFrame(fs, 10); simSnap("files_08_video_paused");
  simPress(BTN_B, fs); simFrame(fs, 10); simPress(BTN_B, fs); simFrame(fs, 20);
  simPress(BTN_UP, fs); simPress(BTN_A, fs); simFrame(fs, 10); simPress(BTN_A, fs); simFrame(fs, 30); simSnap("files_09_music");
  simPress(BTN_B, fs); simFrame(fs, 10);
  simHold(BTN_A, fs, 45); simFrame(fs, 20); simSnap("files_10_context_menu");
}

void appToolsRun();
static void tl() { appToolsRun(); }
static void scTools() {
  currentMode = MODE_TOOLS; simFrame(tl, 30); simSnap("tools_01_list");
  simPress(BTN_A, tl); simFrame(tl, 30); simSnap("tools_02_ir_files");
  simPress(BTN_A, tl); simFrame(tl, 30); simSnap("tools_03_ir_buttons");
  simPress(BTN_A, tl); simFrame(tl, 12); simSnap("tools_04_ir_send");
  simPress(BTN_B, tl); simFrame(tl, 5); simPress(BTN_B, tl); simFrame(tl, 20);
  simPress(BTN_DOWN, tl); simPress(BTN_A, tl); simFrame(tl, 40); simSnap("tools_05_learn_wait");
  simFrame(tl, 60); simSnap("tools_06_learn_got");
  simPress(BTN_A, tl); simFrame(tl, 20); simSnap("tools_07_learn_pick");
  simPress(BTN_B, tl); simPress(BTN_B, tl); simFrame(tl, 4); simPress(BTN_B, tl); simFrame(tl, 20);
  simPress(BTN_DOWN, tl); simPress(BTN_A, tl); simFrame(tl, 200); simSnap("tools_08_receiver");
}

void runScenarios(const char* only) {
  struct { const char* n; void (*f)(); } all[] = {{"wifi", scWifi}, {"toast", scToast}, {"menu", scMenu}, {"inet", scInternet}, {"flash", scFlash}, {"calc", scCalc}, {"timer", scTimer}, {"sw", scStopwatch}, {"bat", scBattery}, {"set", scSettings}, {"about", scAbout}, {"files", scFiles}, {"tools", scTools}};
  for (auto& s : all) if (!only || strstr(s.n, only)) s.f();
}
