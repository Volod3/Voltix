// Voltix — налаштування
// Категорії з іконками → пункти. ↑/↓ — вибір, ←/→ — змінити значення,
// A — перемкнути / відкрити / виконати, B — назад. Усе зберігається одразу.
#include "../voltix.h"
#include "../system/net.h"
#include <Preferences.h>

extern bool invertColors, builtinLedEnabled;
extern uint8_t ssTimeoutSec, buzPin;
extern int ledColorIndex;
extern const char* ledColorNames[];
extern const int ledColorCount;
extern float batteryCalibration;
void saveSettings();
void setInvert(bool on);
void batteryInvalidate();

enum ItemType : uint8_t { T_TOGGLE, T_CHOICE, T_SLIDER, T_ACTION, T_TEXT, T_INFO };
struct Item {
  const char* name;
  ItemType type;
  int (*get)();                   // поточне значення (індекс/число/bool)
  void (*set)(int v);             // нове значення (для TOGGLE/CHOICE/SLIDER)
  int lo, hi, step;               // межі (CHOICE: 0..n-1)
  const char* (*label)(int v);    // підпис значення (CHOICE, SLIDER, INFO)
  void (*action)();               // ACTION / TEXT
};

static void saveAll() { saveSettings(); settingsSave(); }

// ═══════════ Display ═════════════════════════════════════════════════════════
static int gBright() { return map(displayBrightness, 50, 255, 1, 20); }
static void sBright(int v) { displayBrightness = map(v, 1, 20, 50, 255); u8g2.setContrast(displayBrightness); saveAll(); }
static const char* lPct20(int v) { static char b[8]; snprintf(b, sizeof b, "%d%%", v * 5); return b; }
static int gInvert() { return invertColors; }
static void sInvert(int v) { setInvert(v); }
static int gSpeed() { return vs.dispSpeed; }
static void sSpeed(int v) { vs.dispSpeed = v; displaySetSpeed(v); saveAll(); }
static const char* lSpeed(int v) { static const char* n[] = {"400 kHz", "800 kHz", "1 MHz"}; return n[v]; }
static int gFps() { return vs.fpsCap; }
static void sFps(int v) { vs.fpsCap = v; saveAll(); }
static const char* lFps(int v) { static const char* n[] = {"30", "60", "Max"}; return n[v]; }
static int gShowFps() { return vs.showFps; }
static void sShowFps(int v) { vs.showFps = v; saveAll(); }
static int gAnim() { return vs.animSpeed; }
static void sAnim(int v) { vs.animSpeed = v; saveAll(); }
static const char* lAnim(int v) { static const char* n[] = {"Smooth", "Normal", "Fast", "Off"}; return n[v]; }
static const uint8_t SLEEP_V[6] = {0, 15, 30, 60, 120, 240};
static int gSleep() { for (int i = 0; i < 6; i++) if (SLEEP_V[i] == ssTimeoutSec) return i; return 1; }
static void sSleep(int v) { ssTimeoutSec = SLEEP_V[v]; saveAll(); }
static const char* lSleep(int v) { static const char* n[] = {"Never", "15 s", "30 s", "1 min", "2 min", "4 min"}; return n[v]; }

static const Item DISPLAY_ITEMS[] = {
  {"Brightness", T_SLIDER, gBright, sBright, 1, 20, 1, lPct20, nullptr},
  {"Invert colors", T_TOGGLE, gInvert, sInvert, 0, 1, 1, nullptr, nullptr},
  {"Bus speed", T_CHOICE, gSpeed, sSpeed, 0, 2, 1, lSpeed, nullptr},
  {"Frame limit", T_CHOICE, gFps, sFps, 0, 2, 1, lFps, nullptr},
  {"Show FPS", T_TOGGLE, gShowFps, sShowFps, 0, 1, 1, nullptr, nullptr},
  {"Animations", T_CHOICE, gAnim, sAnim, 0, 3, 1, lAnim, nullptr},
  {"Screensaver", T_CHOICE, gSleep, sSleep, 0, 5, 1, lSleep, nullptr},
};

// ═══════════ Sound ═══════════════════════════════════════════════════════════
static int gVol() { return buzVol; }
static void sVol(int v) { buzVol = v; audioSetVolume(v); audioEvent(SND_NAV); saveAll(); }
static const char* lVol(int v) { static char b[8]; if (!v) return "Off"; snprintf(b, sizeof b, "%d/5", v); return b; }
static int gOut() { return vs.audioOut; }
static void sOut(int v) { vs.audioOut = v; audioSetOutput((AudioOut)v); audioEvent(SND_SUCCESS); saveAll(); }
static const char* lOut(int v) { static const char* n[] = {"Buzzer", "AUX", "Both"}; return n[v]; }
static char themes[8][24]; static int nThemes = 0;
static void loadThemeList() { nThemes = audioListThemes(themes, 8); }
static int gTheme() { for (int i = 0; i < nThemes; i++) if (!strcmp(themes[i], vs.theme)) return i; return 0; }
static void sTheme(int v) { if (v < nThemes) { strlcpy(vs.theme, themes[v], sizeof vs.theme); audioLoadTheme(vs.theme); audioEvent(SND_SUCCESS); saveAll(); } }
static const char* lTheme(int v) { return v < nThemes ? themes[v] : "default"; }
static int gBootSnd() { return vs.bootSound; }
static void sBootSnd(int v) { vs.bootSound = v; saveAll(); }
static void aTest() { audioPlayRtttl("test:d=8,o=6,b=180:c,e,g,c7,4p,g,4c7"); }
#if defined(BOARD_ULTRA)
static const uint8_t BUZ_PINS[6] = {4, 5, 43, 44, 4, 4};    // буззер: штатний або EXT1/EXT2
static const uint8_t AUX_PINS[5] = {5, 4, 43, 44, 5};
#else
static const uint8_t BUZ_PINS[6] = {5, 4, 15, 18, 19, 0};
static const uint8_t AUX_PINS[5] = {15, 12, 2, 5, 0};
#endif
static int gBuzPin() { for (int i = 0; i < 6; i++) if (BUZ_PINS[i] == buzPin) return i; return 0; }
static void sBuzPin(int v) { buzPin = BUZ_PINS[v]; audioSetPins(buzPin, vs.auxPin); audioEvent(SND_NAV); saveAll(); }
static const char* lPinBuz(int v) { static char b[8]; snprintf(b, sizeof b, "GPIO %d", BUZ_PINS[v]); return b; }
static int gAuxPin() { for (int i = 0; i < 5; i++) if (AUX_PINS[i] == vs.auxPin) return i; return 0; }
static void sAuxPin(int v) { vs.auxPin = AUX_PINS[v]; audioSetPins(buzPin, vs.auxPin); saveAll(); }
static const char* lPinAux(int v) { static char b[8]; snprintf(b, sizeof b, "GPIO %d", AUX_PINS[v]); return b; }

static const Item SOUND_ITEMS[] = {
  {"Volume", T_SLIDER, gVol, sVol, 0, 5, 1, lVol, nullptr},
  {"Output", T_CHOICE, gOut, sOut, 0, 2, 1, lOut, nullptr},
  {"Theme", T_CHOICE, gTheme, sTheme, 0, 7, 1, lTheme, nullptr},
  {"Boot sound", T_TOGGLE, gBootSnd, sBootSnd, 0, 1, 1, nullptr, nullptr},
  {"Play test melody", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aTest},
  {"Buzzer pin", T_CHOICE, gBuzPin, sBuzPin, 0, 5, 1, lPinBuz, nullptr},
  {"AUX pin", T_CHOICE, gAuxPin, sAuxPin, 0, 4, 1, lPinAux, nullptr},
};

// ═══════════ LED ═════════════════════════════════════════════════════════════
static int gLed() { return ledEnabled; }
static void sLed(int v) { ledEnabled = v; if (!v) setLed(0, 0, 0); saveAll(); }
static int gLedBr() { return map(ledBrightness, 5, 255, 1, 20); }
static void sLedBr(int v) { ledBrightness = map(v, 1, 20, 5, 255); saveAll(); }
static int gLedFx() { return ledColorIndex; }
static void sLedFx(int v) { ledColorIndex = v; saveAll(); }
static const char* lLedFx(int v) { return ledColorNames[v]; }
static int gD2() { return builtinLedEnabled; }
static void sD2(int v) { builtinLedEnabled = v; extern uint8_t d2EffectGlobal; d2EffectGlobal = v ? 1 : 0; saveAll(); }

static const Item LED_ITEMS[] = {
  {"RGB LED", T_TOGGLE, gLed, sLed, 0, 1, 1, nullptr, nullptr},
  {"Brightness", T_SLIDER, gLedBr, sLedBr, 1, 20, 1, lPct20, nullptr},
  {"Menu effect", T_CHOICE, gLedFx, sLedFx, 0, 11, 1, lLedFx, nullptr},
  {"Board LED (D2)", T_TOGGLE, gD2, sD2, 0, 1, 1, nullptr, nullptr},
};

// ═══════════ Network ═════════════════════════════════════════════════════════
static char textBuf[65];
static char* textTarget = nullptr; static size_t textCap = 0;
static void editText(const char* title, char* target, size_t cap, bool pass);
static int gAuto() { return vs.autoConnect; }
static void sAuto(int v) { vs.autoConnect = v; saveAll(); }
static int gApBoot() { return vs.apOnBoot; }
static void sApBoot(int v) { vs.apOnBoot = v; saveAll(); }
static const char* lApName(int) { return vs.apSsid; }
static const char* lApPass(int) { return strlen(vs.apPass) ? "********" : "(open)"; }
static const char* lCity(int) { return vs.city[0] ? vs.city : "by IP"; }
static void aApName() { editText("Hotspot name", vs.apSsid, sizeof vs.apSsid, false); }
static void aApPass() { editText("Password (8+ or empty)", vs.apPass, sizeof vs.apPass, true); }
static void aCity() { editText("City for weather", vs.city, sizeof vs.city, false); }
static int gTz() { return vs.tzHours; }
static void sTz(int v) { vs.tzHours = v; saveAll(); }
static const char* lTz(int v) { static char b[10]; snprintf(b, sizeof b, "UTC%+d", v); return b; }
static int gDst() { return vs.dst; }
static void sDst(int v) { vs.dst = v; saveAll(); }
static const char* lSaved(int) { static char b[12]; snprintf(b, sizeof b, "%d saved", netSavedCount()); return b; }
static void aForgetAll() {
  if (!uiConfirm("Forget networks", "Delete all saved", "Wi-Fi passwords?")) return;
  SavedNet n; while (netSavedGet(0, n)) netSavedForget(n.ssid);
  uiToast("Forgotten", ICON_WIFI);
}

static const Item NET_ITEMS[] = {
  {"Auto-connect", T_TOGGLE, gAuto, sAuto, 0, 1, 1, nullptr, nullptr},
  {"Hotspot at boot", T_TOGGLE, gApBoot, sApBoot, 0, 1, 1, nullptr, nullptr},
  {"Hotspot name", T_TEXT, nullptr, nullptr, 0, 0, 0, lApName, aApName},
  {"Hotspot pass", T_TEXT, nullptr, nullptr, 0, 0, 0, lApPass, aApPass},
  {"Weather city", T_TEXT, nullptr, nullptr, 0, 0, 0, lCity, aCity},
  {"Time zone", T_CHOICE, gTz, sTz, -12, 14, 1, lTz, nullptr},
  {"Summer time", T_TOGGLE, gDst, sDst, 0, 1, 1, nullptr, nullptr},
  {"Saved networks", T_ACTION, nullptr, nullptr, 0, 0, 0, lSaved, aForgetAll},
};

// ═══════════ Controls ════════════════════════════════════════════════════════
static int gRep() { return vs.keyRepeat; }
static void sRep(int v) { vs.keyRepeat = v; saveAll(); }
static const char* lRep(int v) { static const char* n[] = {"Slow", "Normal", "Fast"}; return n[v]; }
static int gVib() { return vibrationEnabled; }
static void sVib(int v) { vibrationEnabled = v; saveAll(); }
static int gIrF() { return vs.irRxFilter; }
static void sIrF(int v) { vs.irRxFilter = v; saveAll(); }

static const Item CTRL_ITEMS[] = {
  {"Key repeat", T_CHOICE, gRep, sRep, 0, 2, 1, lRep, nullptr},
  {"Haptic clicks", T_TOGGLE, gVib, sVib, 0, 1, 1, nullptr, nullptr},
  {"IR noise filter", T_TOGGLE, gIrF, sIrF, 0, 1, 1, nullptr, nullptr},
};

// ═══════════ System ══════════════════════════════════════════════════════════
static const char* lStorage(int) {
  static char b[24]; snprintf(b, sizeof b, "%uK / %uK", (unsigned)(LittleFS.usedBytes() / 1024), (unsigned)(LittleFS.totalBytes() / 1024)); return b;
}
static const char* lRam(int) { static char b[16]; snprintf(b, sizeof b, "%uK free", (unsigned)(ESP.getFreeHeap() / 1024)); return b; }
static const char* lCalib(int) { static char b[12]; snprintf(b, sizeof b, "x%.3f", batteryCalibration); return b; }
static void aAbout() { navGo(MODE_INFORMATION); }
static void aCalib() {
  char l2[32]; snprintf(l2, sizeof l2, "Now %.2f V -> 4.20 V", readBattery());
  if (!uiConfirm("Battery is full?", "Calibrate to 4.20 V", l2)) return;
  float raw = readBattery() / batteryCalibration;
  if (raw > 1.0f) batteryCalibration = constrain(4.20f / raw, 0.8f, 1.3f);
  batteryInvalidate(); saveAll();
  uiToast("Calibrated", ICON_BATTERY);
}
static void aRestart() { if (uiConfirm("Restart", "Restart Voltix now?")) { saveAll(); delay(100); ESP.restart(); } }
static void aReset() {
  if (!uiConfirm("Factory reset", "All settings will be", "reset to defaults")) return;
  bool files = uiConfirm("Files too?", "Also delete all files", "(games, IR, images)?");
  for (int i = 0; i < 512; i++) EEPROM.write(i, 0xFF);
  EEPROM.commit();
  Preferences p;
  p.begin("voltix", false); p.clear(); p.end();
  p.begin("vnet", false); p.clear(); p.end();
  if (files) LittleFS.format();
  uiMessage("Done", "Restarting...", nullptr, 1200);
  ESP.restart();
}

static const Item SYS_ITEMS[] = {
  {"About GameOS", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aAbout},
  {"Storage", T_INFO, nullptr, nullptr, 0, 0, 0, lStorage, nullptr},
  {"Memory", T_INFO, nullptr, nullptr, 0, 0, 0, lRam, nullptr},
  {"Battery cal.", T_ACTION, nullptr, nullptr, 0, 0, 0, lCalib, aCalib},
  {"Restart", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aRestart},
  {"Factory reset", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aReset},
};

// ═══════════ Категорії ═══════════════════════════════════════════════════════
struct Category { const char* name; const uint8_t* icon; const Item* items; int n; const char* hint; };
#define N(a) (int)(sizeof(a) / sizeof(a[0]))
static const Category CATS[] = {
  {"Display", ICON_DISPLAY, DISPLAY_ITEMS, N(DISPLAY_ITEMS), "brightness, fps"},
  {"Sound", ICON_SPEAKER, SOUND_ITEMS, N(SOUND_ITEMS), "volume, AUX, theme"},
  {"LED", ICON_LED, LED_ITEMS, N(LED_ITEMS), "RGB, effects"},
  {"Network", ICON_WIFI, NET_ITEMS, N(NET_ITEMS), "hotspot, time"},
  {"Controls", ICON_KEYBOARD, CTRL_ITEMS, N(CTRL_ITEMS), "buttons"},
  {"System", ICON_CHIP, SYS_ITEMS, N(SYS_ITEMS), "storage, reset"},
};

static UiList catL, itemL;
static int cat = -1;                  // -1 — список категорій
static bool editing = false;          // відкрита клавіатура
static float knobs[10];
static float valPop = 0;

static void editText(const char* title, char* target, size_t cap, bool pass) {
  strlcpy(textBuf, target, sizeof textBuf);
  textTarget = target; textCap = cap;
  kbOpen(title, textBuf, cap < sizeof textBuf ? cap : sizeof textBuf, pass);
  editing = true;
}

static void catItem(int i, int y, bool, void*) {
  u8g2.drawXBM(3, y + 1, 16, 16, CATS[i].icon);
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  u8g2.drawStr(24, y + 9, CATS[i].name);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(24, y + 16, CATS[i].hint);
}

static void itemRow(int i, int y, bool sel, void*) {
  const Item& it = CATS[cat].items[i];
  u8g2.setFont(u8g2_font_6x12_t_cyrillic);
  u8g2.drawStr(4, y + 10, it.name);
  int v = it.get ? it.get() : 0;
  switch (it.type) {
    case T_TOGGLE: {
      // перемикач малюємо у «своєму» кольорі рядка
      float& k = knobs[i % 10];
      animTo(k, v ? 1.0f : 0.0f, 0.35f);
      int x = 98, ty = y + 1;
      int kx = x + 2 + (int)roundf(k * 11);
      if (k > 0.5f) { u8g2.drawRBox(x, ty, 22, 10, 5); u8g2.setDrawColor(sel ? 1 : 0); u8g2.drawDisc(kx + 3, ty + 5, 3); }
      else { u8g2.drawRFrame(x, ty, 22, 10, 5); u8g2.drawDisc(kx + 3, ty + 5, 3); }
      u8g2.setDrawColor(sel ? 0 : 1);
      break;
    }
    case T_SLIDER: {
      int w = 40, x = 120 - w;
      float f = (float)(v - it.lo) / (it.hi - it.lo);
      u8g2.drawFrame(x, y + 4, w, 4);
      u8g2.drawBox(x, y + 4, max(1, (int)(w * f)), 4);
      u8g2.drawBox(x + (int)((w - 2) * f), y + 2, 2, 8);
      break;
    }
    case T_CHOICE: case T_TEXT: case T_INFO: case T_ACTION: {
      const char* l = it.label ? it.label(v) : (it.type == T_ACTION ? ">" : "");
      u8g2.setFont(u8g2_font_5x7_tf);
      int w = u8g2.getUTF8Width(l);
      if (sel && it.type == T_CHOICE) {
        // трикутні стрілки по боках показують, що значення можна гортати
        int x = 114 - w;
        int pop = (int)roundf(valPop * 2);
        u8g2.drawTriangle(x - 7, y + 6, x - 3, y + 3, x - 3, y + 9);
        u8g2.drawUTF8(x - pop, y + 9, l);
        u8g2.drawTriangle(121, y + 6, 117, y + 3, 117, y + 9);
      } else u8g2.drawUTF8(121 - w, y + 9, l);
      break;
    }
  }
}

void appSettingsRun() {
  if (navJustEntered()) { cat = -1; editing = false; loadThemeList(); catL.cur = catL.idx; }
  if (editing) {
    KbResult r = kbRun();
    if (r == KB_DONE) {
      if (textTarget == vs.apPass && strlen(textBuf) && strlen(textBuf) < 8) uiMessage("Too short", "Need 8+ characters", "or leave empty");
      else { strlcpy(textTarget, textBuf, textCap); saveAll(); uiToast("Saved", ICON_CHECK); }
      editing = false;
    } else if (r == KB_CANCEL) editing = false;
    return;
  }
  animTo(valPop, 0, 0.3f);
  if (cat < 0) {
    catL.count = N(CATS); catL.top = 12; catL.rowH = 18; catL.visible = 3;
    uiListInput(catL);
    if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
      cat = catL.idx; itemL.idx = 0; itemL.cur = 0; itemL.scroll = 0;
      for (auto& k : knobs) k = -1;
      for (int i = 0; i < CATS[cat].n && i < 10; i++) knobs[i] = (CATS[cat].items[i].type == T_TOGGLE && CATS[cat].items[i].get()) ? 1 : 0;
      u8g2.startTransition(1); audioEvent(SND_SELECT); return;
    }
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
    u8g2.clearBuffer();
    uiHeader("Settings", ICON_SETTINGS);
    uiListDraw(catL, catItem);
    u8g2.sendBuffer();
    return;
  }
  const Category& c = CATS[cat];
  itemL.count = c.n; itemL.top = 12; itemL.rowH = 13; itemL.visible = 4; itemL.wrap = true;
  uiListInput(itemL);
  const Item& it = c.items[itemL.idx];
  int dir = keyRepeat(BTN_RIGHT) ? 1 : keyRepeat(BTN_LEFT) ? -1 : 0;
  bool a = keyPressed(BTN_A);
  if (it.type == T_TOGGLE && (a || dir)) {
    int nv = a ? !it.get() : (dir > 0);
    if (nv != it.get()) { it.set(nv); audioEvent(nv ? SND_TOGGLE_ON : SND_TOGGLE_OFF); }
  } else if ((it.type == T_CHOICE || it.type == T_SLIDER) && (dir || a)) {
    int hi = (it.set == sTheme) ? nThemes - 1 : it.hi;
    int v = it.get() + (dir ? dir : 1) * it.step;
    if (it.type == T_CHOICE) { if (v > hi) v = it.lo; if (v < it.lo) v = hi; }
    else v = constrain(v, it.lo, hi);
    if (v != it.get()) { it.set(v); valPop = 1; if (it.set != sVol) audioEvent(SND_KEY); }
  } else if ((it.type == T_ACTION || it.type == T_TEXT) && (a || dir > 0)) {
    audioEvent(SND_SELECT);
    it.action();
    if (currentMode != MODE_SETTINGS) return;
  }
  if (keyPressed(BTN_B)) { cat = -1; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  u8g2.clearBuffer();
  uiHeader(c.name, c.icon);
  uiListDraw(itemL, itemRow);
  u8g2.sendBuffer();
}
void settingsReset() { catL = UiList(); itemL = UiList(); cat = -1; }
