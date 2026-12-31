// GameOS — налаштування
// Розділи → пункти. ↑/↓ — вибір, ←/→ — змінити значення, A — перемкнути / відкрити,
// B — назад. Усе зберігається одразу. Найчастіше потрібне — у розділі «Quick» нагорі.
#include "../system/sleep.h"
#include "../voltix.h"
#include "../system/net.h"
#include "../system/board.h"
#include "../system/savers.h"

extern bool invertColors, builtinLedEnabled;
extern uint8_t ssTimeoutSec, buzPin;
extern int ledColorIndex;
extern const char* ledColorNames[];
extern const int ledColorCount;
extern float batteryCalibration;
void saveSettings();
void setInvert(bool on);
void batteryInvalidate();
bool btEnabled();
void btSetEnabled(bool on);

enum ItemType : uint8_t { T_TOGGLE, T_CHOICE, T_SLIDER, T_ACTION, T_TEXT, T_INFO };
struct Item {
  const char* name;
  ItemType type;
  int (*get)();                   // поточне значення (індекс/число/bool)
  void (*set)(int v);             // нове значення (TOGGLE/CHOICE/SLIDER)
  int lo, hi, step;               // межі (CHOICE: 0..n-1)
  const char* (*label)(int v);    // підпис значення (CHOICE, SLIDER, INFO, TEXT)
  void (*action)();               // ACTION / TEXT
};

static void saveAll() { saveSettings(); settingsSave(); }

// ═══════════ Display ═════════════════════════════════════════════════════════
// Рівні 1..20 ↔ значення lo..hi. Раніше integer-map округлявся вниз, тож get() після set() повертав
// той самий рівень, і слайдер «застрягав» (яскравість не можна було підвищити). Тепер — з округленням.
static int lvlOf(int val, int lo, int hi) { return constrain((int)lroundf((val - lo) * 19.0f / (hi - lo)) + 1, 1, 20); }
static int valOf(int lvl, int lo, int hi) { return lo + (int)lroundf((lvl - 1) * (float)(hi - lo) / 19.0f); }
static int gBright() { return lvlOf(displayBrightness, 50, 255); }
static void sBright(int v) { displayBrightness = valOf(v, 50, 255); u8g2.setContrast(displayBrightness); saveAll(); }
static const char* lPct20(int v) { static char b[8]; snprintf(b, sizeof b, "%d%%", v * 5); return b; }
static int gInvert() { return invertColors; }
static void sInvert(int v) { setInvert(v); }
static int gFps() { return vs.fpsCap; }
static void sFps(int v) { vs.fpsCap = v; saveAll(); }
static const char* lFps(int v) { static const char* n[] = {"30 fps", "60 fps", "Max"}; return n[v]; }
static int gShowFps() { return vs.showFps; }
static void sShowFps(int v) { vs.showFps = v; saveAll(); }
static int gAnim() { return vs.animSpeed; }
static void sAnim(int v) { vs.animSpeed = v; saveAll(); }
static const char* lAnim(int v) { static const char* n[] = {"Smooth", "Normal", "Fast", "Off"}; return n[v]; }
static const uint8_t SLEEP_V[6] = {0, 15, 30, 60, 120, 240};
static int gSleep() { for (int i = 0; i < 6; i++) if (SLEEP_V[i] == ssTimeoutSec) return i; return 1; }
static void sSleep(int v) { ssTimeoutSec = SLEEP_V[v]; saveAll(); }
static const char* lSleep(int v) { static const char* n[] = {"Never", "15 s", "30 s", "1 min", "2 min", "4 min"}; return n[v]; }
static int gStars() { return vs.menuStars; }
static void sStars(int v) { vs.menuStars = v; saveAll(); }
static int gClock() { return vs.showClock; }
static void sClock(int v) { vs.showClock = v; saveAll(); }
static int gBootLogo() { return vs.bootLogo; }
static void sBootLogo(int v) { vs.bootLogo = v; saveAll(); }

static int gListA() { return vs.listAnim; }
static void sListA(int v) { vs.listAnim = v; saveAll(); }
static int gCur() { return vs.cursorStyle; }
static void sCur(int v) { vs.cursorStyle = v; saveAll(); }
static const char* lCur(int v) { static const char* n[] = {"Filled", "Outline"}; return n[v]; }
static int gTrans() { return vs.transStyle; }
static void sTrans(int v) { vs.transStyle = v; saveAll(); }
static const char* lTrans(int v) { static const char* n[] = {"Slide", "Dissolve", "Off"}; return n[v]; }
// Заставка: спершу вид — проста (логотип і зорі), сценки, годинник чи чорний екран, — потім, якщо сценки, то які саме
static int gSvK() { return vs.ssStyle == SV_LOGO ? 0 : vs.ssStyle == SV_CLOCK ? 2 : vs.ssStyle == SV_BLACK ? 3 : 1; }
static void sSvK(int v) { static const uint8_t S[4] = {SV_LOGO, SV_ALL, SV_CLOCK, SV_BLACK}; vs.ssStyle = S[v & 3]; saveAll(); }
static const char* lSvK(int v) { static const char* n[] = {"Simple", "Scenes", "Clock", "Black"}; return n[v]; }
static const uint8_t SCENE_V[6] = {SV_ALL, SV_AQUA, SV_CITY, SV_FIRE, SV_LIFE, SV_TUNNEL};
static int gScn() { for (int i = 0; i < 6; i++) if (SCENE_V[i] == vs.ssStyle) return i; return 0; }
static void sScn(int v) { vs.ssStyle = SCENE_V[v]; saveAll(); }
static const char* lScn(int v) { return gSvK() == 1 ? SAVER_NAME[SCENE_V[v]] : "-"; }
static const uint8_t DARK_V[4] = {1, 0, 2, 3};             // у налаштуваннях 0 — «за замовчуванням»: 5 хвилин
static int gDark() { for (int i = 0; i < 4; i++) if (DARK_V[i] == vs.ssDark) return i; return 1; }
static void sDark(int v) { vs.ssDark = DARK_V[v]; saveAll(); }
static const char* lDark(int v) { static const char* n[] = {"1 min", "5 min", "15 min", "Never"}; return n[v]; }
static void aSaver() { ssShow(); }
static int gBatP() { return vs.batPercent; }
static void sBatP(int v) { vs.batPercent = v; saveAll(); }

static int gTile() { return vs.panelTile; }
static void sTile(int v) { vs.panelTile = v; saveAll(); }
static const char* lTile(int v) { static const char* n[] = {"Sound", "Terminal", "AI chat", "My apps", "Invert"}; return n[v]; }
static const Item DISPLAY_ITEMS[] = {
  {"Brightness", T_SLIDER, gBright, sBright, 1, 20, 1, lPct20, nullptr},
  {"Invert colors", T_TOGGLE, gInvert, sInvert, 0, 1, 1, nullptr, nullptr},
  {"Frame rate", T_CHOICE, gFps, sFps, 0, 2, 1, lFps, nullptr},
  {"Show FPS", T_TOGGLE, gShowFps, sShowFps, 0, 1, 1, nullptr, nullptr},
  {"Animations", T_CHOICE, gAnim, sAnim, 0, 3, 1, lAnim, nullptr},
  {"Screensaver", T_CHOICE, gSleep, sSleep, 0, 5, 1, lSleep, nullptr},
  {"Saver", T_CHOICE, gSvK, sSvK, 0, 3, 1, lSvK, nullptr},
  {"Saver scene", T_CHOICE, gScn, sScn, 0, 5, 1, lScn, nullptr},
  {"Show saver now", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aSaver},
  {"Dark on battery", T_CHOICE, gDark, sDark, 0, 3, 1, lDark, nullptr},
  {"Transitions", T_CHOICE, gTrans, sTrans, 0, 2, 1, lTrans, nullptr},
  {"List animation", T_TOGGLE, gListA, sListA, 0, 1, 1, nullptr, nullptr},
  {"Cursor style", T_CHOICE, gCur, sCur, 0, 1, 1, lCur, nullptr},
  {"Battery %", T_TOGGLE, gBatP, sBatP, 0, 1, 1, nullptr, nullptr},
  {"Menu stars", T_TOGGLE, gStars, sStars, 0, 1, 1, nullptr, nullptr},
  {"Clock in menu", T_TOGGLE, gClock, sClock, 0, 1, 1, nullptr, nullptr},
  {"Panel button", T_CHOICE, gTile, sTile, 0, 4, 1, lTile, nullptr},
  {"Boot animation", T_TOGGLE, gBootLogo, sBootLogo, 0, 1, 1, nullptr, nullptr},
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
static int gClick() { return vs.keyClick; }
static void sClick(int v) { vs.keyClick = v; saveAll(); }
static void aTest() { audioPlayRtttl("test:d=8,o=6,b=180:c,e,g,c7,4p,g,4c7"); }
#if defined(BOARD_ULTRA)
static const uint8_t BUZ_PINS[6] = {PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5, PIN_EXP2};   // вільні піни роз'єму EXP
static const uint8_t AUX_PINS[5] = {PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5};
#else
static const uint8_t BUZ_PINS[6] = {5, 4, 15, 18, 19, 0};
static const uint8_t AUX_PINS[5] = {15, 12, 2, 5, 0};
#endif
static int gBuzPin() { for (int i = 0; i < 6; i++) if (BUZ_PINS[i] == buzPin) return i; return 0; }
static void sBuzPin(int v) { buzPin = BUZ_PINS[v]; audioSetPins(buzPin, vs.auxPin); audioEvent(SND_NAV); saveAll(); }
// Ultra: піни звуться так, як підписано роз'єм, — EXP1…EXP5
static const char* pinName(uint8_t p) {
  static char b[10];
#if defined(BOARD_ULTRA)
  static const uint8_t E[5] = {PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5};
  for (int i = 0; i < 5; i++) if (E[i] == p) { snprintf(b, sizeof b, "EXP%d", i + 1); return b; }
#endif
  snprintf(b, sizeof b, "GPIO %d", p); return b;
}
static const char* lPinBuz(int v) { return pinName(BUZ_PINS[v]); }
static int gAuxPin() { for (int i = 0; i < 5; i++) if (AUX_PINS[i] == vs.auxPin) return i; return 0; }
static void sAuxPin(int v) { vs.auxPin = AUX_PINS[v]; audioSetPins(buzPin, vs.auxPin); saveAll(); }
static const char* lPinAux(int v) { return pinName(AUX_PINS[v]); }

static const Item SOUND_ITEMS[] = {
  {"Volume", T_SLIDER, gVol, sVol, 0, 5, 1, lVol, nullptr},
  {"Output", T_CHOICE, gOut, sOut, 0, 2, 1, lOut, nullptr},
  {"Sound theme", T_CHOICE, gTheme, sTheme, 0, 7, 1, lTheme, nullptr},
  {"Boot sound", T_TOGGLE, gBootSnd, sBootSnd, 0, 1, 1, nullptr, nullptr},
  {"Key clicks", T_TOGGLE, gClick, sClick, 0, 1, 1, nullptr, nullptr},
  {"Play test melody", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aTest},
  {"Buzzer pin", T_CHOICE, gBuzPin, sBuzPin, 0, HAS_PROMICRO ? 4 : 5, 1, lPinBuz, nullptr},
  {"AUX pin", T_CHOICE, gAuxPin, sAuxPin, 0, 4, 1, lPinAux, nullptr},
};

// ═══════════ Games ═══════════════════════════════════════════════════════════
static int gGSpeed() { return vs.gameSpeed; }
static void sGSpeed(int v) { vs.gameSpeed = v; saveAll(); }
static const char* lGSpeed(int v) { static const char* n[] = {"Relaxed", "Normal", "Fast"}; return n[v]; }
static int gGSnd() { return vs.gameSound; }
static void sGSnd(int v) { vs.gameSound = v; saveAll(); }
static int gGLed() { return vs.gameLed; }
static void sGLed(int v) { vs.gameLed = v; saveAll(); }
static int gVib() { return vibrationEnabled; }
static void sVib(int v) { vibrationEnabled = v; saveAll(); }
static void aResetScores() {
  if (!uiConfirm("High scores", "Reset all game", "records to zero?")) return;
  for (int i = 20; i < 100; i++) EEPROM.write(i, 0xFF);   // рекорди ігор (карта — у config.h)
  EEPROM.commit();
  uiToast("Records cleared", ICON_STAR);
}

#if HAS_PROMICRO
static int gPad() { return vs.padMode; }
static void sPad(int v) { vs.padMode = v; saveAll(); }
static const char* lPad(int v) { return v ? "emulator" : "real chip"; }
static int gAbLogo() { return vs.abLogo; }
static void sAbLogo(int v) { vs.abLogo = v; saveAll(); }
#endif
#if HAS_ARDUBOY
static int gAbV() { return vs.abView; }
static void sAbV(int v) { vs.abView = v; saveAll(); }
static const char* lAbV(int v) { return v ? "list" : "slides"; }
#endif
static const Item GAME_ITEMS[] = {
  {"Game speed", T_CHOICE, gGSpeed, sGSpeed, 0, 2, 1, lGSpeed, nullptr},
  {"Game sounds", T_TOGGLE, gGSnd, sGSnd, 0, 1, 1, nullptr, nullptr},
  {"LED effects", T_TOGGLE, gGLed, sGLed, 0, 1, 1, nullptr, nullptr},
#if HAS_ARDUBOY
  {"Arduboy menu", T_CHOICE, gAbV, sAbV, 0, 1, 1, lAbV, nullptr},
#endif
#if HAS_PROMICRO
  {"Arduboy games", T_CHOICE, gPad, sPad, 0, 1, 1, lPad, nullptr},
  {"Arduboy logo", T_TOGGLE, gAbLogo, sAbLogo, 0, 1, 1, nullptr, nullptr},
#endif
  {"Reset records", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aResetScores},
};

// ═══════════ LED ═════════════════════════════════════════════════════════════
static int gLed() { return ledEnabled; }
static void sLed(int v) { ledEnabled = v; if (!v) setLed(0, 0, 0); saveAll(); }
static int gLedBr() { return lvlOf(ledBrightness, 5, 255); }
static void sLedBr(int v) { ledBrightness = (uint8_t)valOf(v, 5, 255); saveAll(); }
static int gLedFx() { return vs.ledFixed ? ledColorIndex + 1 : 0; }      // 0 — у кожного екрана свій
static void sLedFx(int v) { vs.ledFixed = v > 0; if (v) ledColorIndex = v - 1; saveAll(); }
static const char* lLedFx(int v) { return v ? ledColorNames[v - 1] : "By screen"; }
static int gCalm() { return !vs.ledCalm; }
static void sCalm(int v) { vs.ledCalm = !v; saveAll(); if (v) light(0, LF_RAINBOW, 1500); }
static int gD2() { return builtinLedEnabled; }
static void sD2(int v) { builtinLedEnabled = v; extern uint8_t d2EffectGlobal; d2EffectGlobal = v ? 1 : 0; saveAll(); }

static const Item LED_ITEMS[] = {
  {"RGB LED", T_TOGGLE, gLed, sLed, 0, 1, 1, nullptr, nullptr},
  {"Brightness", T_SLIDER, gLedBr, sLedBr, 1, 20, 1, lPct20, nullptr},
  {"Menu effect", T_CHOICE, gLedFx, sLedFx, 0, 22, 1, lLedFx, nullptr},
  {"React to events", T_TOGGLE, gCalm, sCalm, 0, 1, 1, nullptr, nullptr},
#if !defined(BOARD_ULTRA)
  {"Board LED", T_TOGGLE, gD2, sD2, 0, 1, 1, nullptr, nullptr},
#endif
};

// ═══════════ Network ═════════════════════════════════════════════════════════
static char textBuf[65];
static char* textTarget = nullptr; static size_t textCap = 0;
static void editText(const char* title, char* target, size_t cap, bool pass);
static int gWifi() { return netRadioOn(); }
static void sWifi(int v) { netSetRadio(v); uiToast(v ? "Wi-Fi on" : "Wi-Fi off", ICON_WIFI); }
static int gBt() { return btEnabled(); }
void btUserSet(bool on);
static void sBt(int v) { btUserSet(v); uiToast(v ? "Bluetooth on" : "Bluetooth off", ICON_BT); }
static int gAuto() { return vs.autoConnect; }
static void sAuto(int v) { vs.autoConnect = v; saveAll(); }
static int gApBoot() { return vs.apOnBoot; }
static void sApBoot(int v) { vs.apOnBoot = v; saveAll(); }
static const char* lApName(int) { return vs.apSsid; }
static const char* lApPass(int) { return strlen(vs.apPass) ? "******" : "open"; }
static const char* lCity(int) { return vs.city[0] ? vs.city : "auto"; }
static void aApName() { editText("Hotspot name", vs.apSsid, sizeof vs.apSsid, false); }
static void aApPass() { editText("Password (8+ or empty)", vs.apPass, sizeof vs.apPass, true); }
static void aCity() { editText("City for weather", vs.city, sizeof vs.city, false); }
static int gTz() { return vs.tzHours; }
static void sTz(int v) { vs.tzHours = v; saveAll(); netSetClock(0); }
static const char* lTz(int v) { static char b[10]; snprintf(b, sizeof b, "UTC%+d", v); return b; }
static int gDst() { return vs.dst; }
static void sDst(int v) { vs.dst = v; saveAll(); netSetClock(0); }
static int g24() { return vs.clock24; }
static void s24(int v) { vs.clock24 = v; saveAll(); }
static const char* lSaved(int) { static char b[12]; snprintf(b, sizeof b, "%d saved", netSavedCount()); return b; }
static void aForgetAll() {
  if (!uiConfirm("Forget networks", "Delete all saved", "Wi-Fi passwords?")) return;
  SavedNet n; while (netSavedGet(0, n)) netSavedForget(n.ssid);
  uiToast("Forgotten", ICON_WIFI);
}

static const Item NET_ITEMS[] = {
  {"Wi-Fi", T_TOGGLE, gWifi, sWifi, 0, 1, 1, nullptr, nullptr},
  {"Bluetooth", T_TOGGLE, gBt, sBt, 0, 1, 1, nullptr, nullptr},
  {"Auto-connect", T_TOGGLE, gAuto, sAuto, 0, 1, 1, nullptr, nullptr},
  {"Hotspot at boot", T_TOGGLE, gApBoot, sApBoot, 0, 1, 1, nullptr, nullptr},
  {"Hotspot name", T_TEXT, nullptr, nullptr, 0, 0, 0, lApName, aApName},
  {"Hotspot pass", T_TEXT, nullptr, nullptr, 0, 0, 0, lApPass, aApPass},
  {"Weather city", T_TEXT, nullptr, nullptr, 0, 0, 0, lCity, aCity},
  {"Time zone", T_CHOICE, gTz, sTz, -12, 14, 1, lTz, nullptr},
  {"Summer time", T_TOGGLE, gDst, sDst, 0, 1, 1, nullptr, nullptr},
  {"24-hour clock", T_TOGGLE, g24, s24, 0, 1, 1, nullptr, nullptr},
  {"Saved networks", T_ACTION, nullptr, nullptr, 0, 0, 0, lSaved, aForgetAll},
};

// ═══════════ Controls ════════════════════════════════════════════════════════
static int gRep() { return vs.keyRepeat; }
static void sRep(int v) { vs.keyRepeat = v; saveAll(); }
static const char* lRep(int v) { static const char* n[] = {"Slow", "Normal", "Fast"}; return n[v]; }
static int gIrF() { return vs.irRxFilter; }
static void sIrF(int v) { vs.irRxFilter = v; saveAll(); }
static int gUsb() { return vs.usbHost; }
static void sUsb(int v) { vs.usbHost = v; saveAll(); uiMessage("USB keyboard", v ? "USB-C becomes host" : "USB-C is serial again", "after restart", 1800); }
static void aBtnTest() { extern void bootButtonTest(); bootButtonTest(); }

static int gHints() { return vs.kbdHints; }
static void sHints(int v) { vs.kbdHints = v; saveAll(); }

static int gMouse() { return vs.mouseSpd ? vs.mouseSpd : 3; }
static void sMouse(int v) { vs.mouseSpd = v; saveAll(); }
static const char* lMouse(int v) { static char b[6]; snprintf(b, sizeof b, "%d/5", v); return b; }
static const Item CTRL_ITEMS[] = {
  {"Key repeat", T_CHOICE, gRep, sRep, 0, 2, 1, lRep, nullptr},
  {"Haptic clicks", T_TOGGLE, gVib, sVib, 0, 1, 1, nullptr, nullptr},
  {"Word hints", T_TOGGLE, gHints, sHints, 0, 1, 1, nullptr, nullptr},
  {"Mouse speed", T_SLIDER, gMouse, sMouse, 1, 5, 1, lMouse, nullptr},
  {"IR noise filter", T_TOGGLE, gIrF, sIrF, 0, 1, 1, nullptr, nullptr},
  {"Button test", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aBtnTest},
#if defined(BOARD_ULTRA)
  {"USB keyboard", T_TOGGLE, gUsb, sUsb, 0, 1, 1, nullptr, nullptr},
#endif
};

// ═══════════ Battery ═════════════════════════════════════════════════════════
static bool calibOpen = false;
static float calibTarget = 4.0f;
static uint32_t calibT = 0;
static const char* lBatNow(int) { static char b[16]; snprintf(b, sizeof b, "%.2f V  %d%%", readBattery(), getBatteryPercent()); return b; }
static const char* lCalib(int) { static char b[12]; snprintf(b, sizeof b, "x%.3f", batteryCalibration); return b; }
static void aCalib() { batteryInvalidate(); calibTarget = roundf(readBattery() * 100) / 100.0f; calibOpen = true; calibT = millis(); u8g2.startTransition(1); }
static void aCalibReset() { batteryCalibration = 1.0f; batteryInvalidate(); saveAll(); uiToast("Calibration reset", ICON_BATTERY); }
static int gLowWarn() { return vs.lowBatWarn; }
static void sLowWarn(int v) { vs.lowBatWarn = v; saveAll(); }

static int gSave() { return vs.powerSave; }
static void sSave(int v) { vs.powerSave = v; saveAll(); }
static const char* lSave(int v) { static const char* n[] = {"Off", "At 20%", "Always"}; return n[v]; }
static int gAOff() { return vs.autoOff; }
static void sAOff(int v) { vs.autoOff = v; saveAll(); }
static const char* lAOff(int v) { static const char* n[] = {"Never", "5 min", "10 min", "30 min", "1 hour"}; return n[v]; }
static void aPowerOff() { if (uiConfirm("Power off", "Turn on again:", "hold A")) powerOff(); }

static int gHog() { return !vs.hogWarn ? 0 : vs.hogAt ? min<int>(vs.hogAt, 6) : 3; }
static void sHog(int v) { vs.hogWarn = v > 0; if (v) vs.hogAt = v; saveAll(); }
static const char* lHog(int v) { static char b[12]; if (!v) return "Off"; snprintf(b, sizeof b, "%d mA", HOG_MA[v]); return b; }
static void aHog() { const PowerInfo& p = powerInfo(); const int m = HOG_MA[min<int>(vs.hogAt, 6)]; uiHogShow(p.mA > m ? p.mA : m); }
static const Item BAT_ITEMS[] = {
  {"Power saving", T_CHOICE, gSave, sSave, 0, 2, 1, lSave, nullptr},
  {"Auto power off", T_CHOICE, gAOff, sAOff, 0, 4, 1, lAOff, nullptr},
  {"Power warning", T_CHOICE, gHog, sHog, 0, 6, 1, lHog, nullptr},
  {"Show the warning", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aHog},
  {"Now", T_INFO, nullptr, nullptr, 0, 0, 0, lBatNow, nullptr},
  {"Calibrate", T_ACTION, nullptr, nullptr, 0, 0, 0, lCalib, aCalib},
  {"Reset calibration", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aCalibReset},
  {"Low battery alert", T_TOGGLE, gLowWarn, sLowWarn, 0, 1, 1, nullptr, nullptr},
};

// ═══════════ System ══════════════════════════════════════════════════════════
static const char* lStorage(int) {
  static char b[24]; unsigned u = fsUsedCached() / 1024, t = fsTotalCached() / 1024;
  if (t < 10000) snprintf(b, sizeof b, "%uK / %uK", u, t); else if (u < 1000) snprintf(b, sizeof b, "%uK / %uM", u, t / 1024); else snprintf(b, sizeof b, "%.1fM / %uM", u / 1024.0f, t / 1024); return b;
}
static const char* lRam(int) { static char b[16]; snprintf(b, sizeof b, "%uK free", (unsigned)(ESP.getFreeHeap() / 1024)); return b; }
static const char* lVer(int) { return "GameOS " VOLTIX_VERSION; }
static void aAbout() { navGo(MODE_INFORMATION); }
static int gStart() { return vs.startScreen; }
static void sStart(int v) { vs.startScreen = v; saveAll(); }
static const char* lStart(int v) { static const char* n[] = {"Main menu", "Games", "Other"}; return n[v]; }
static int gToast() { return vs.toastTime; }
static void sToast(int v) { vs.toastTime = v; saveAll(); uiToast("Notification test"); }
static const char* lToast(int v) { static const char* n[] = {"Short", "Normal", "Long"}; return n[v]; }
static void aRestart() { if (uiConfirm("Restart", "Restart GameOS now?")) { saveAll(); delay(100); ESP.restart(); } }
static void aReset() {
  if (!uiConfirm("Factory reset", "All settings will be", "reset to defaults")) return;
  bool files = uiConfirm("Files too?", "Also delete all files", "(games, IR, images)?");
  settingsWipe(true); if (files) boardDiskFormat();
  uiMessage("Done", "Restarting...", nullptr, 1200);
  ESP.restart();
}

static const Item SYS_ITEMS[] = {
  {"About", T_ACTION, nullptr, nullptr, 0, 0, 0, lVer, aAbout},
  {"Start screen", T_CHOICE, gStart, sStart, 0, 2, 1, lStart, nullptr},
  {"Notifications", T_CHOICE, gToast, sToast, 0, 2, 1, lToast, nullptr},
  {"Storage", T_INFO, nullptr, nullptr, 0, 0, 0, lStorage, nullptr},
  {"Memory", T_INFO, nullptr, nullptr, 0, 0, 0, lRam, nullptr},
  {"Power off", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aPowerOff},
  {"Restart", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aRestart},
  {"Factory reset", T_ACTION, nullptr, nullptr, 0, 0, 0, nullptr, aReset},
};

// ═══════════ Quick — найчастіше потрібне, одним екраном ══════════════════════
static const Item QUICK_ITEMS[] = {
  {"Brightness", T_SLIDER, gBright, sBright, 1, 20, 1, lPct20, nullptr},
  {"Volume", T_SLIDER, gVol, sVol, 0, 5, 1, lVol, nullptr},
  {"Wi-Fi", T_TOGGLE, gWifi, sWifi, 0, 1, 1, nullptr, nullptr},
  {"Bluetooth", T_TOGGLE, gBt, sBt, 0, 1, 1, nullptr, nullptr},
  {"RGB LED", T_TOGGLE, gLed, sLed, 0, 1, 1, nullptr, nullptr},
  {"LED light", T_SLIDER, gLedBr, sLedBr, 1, 20, 1, lPct20, nullptr},
  {"Invert colors", T_TOGGLE, gInvert, sInvert, 0, 1, 1, nullptr, nullptr},
  {"Frame rate", T_CHOICE, gFps, sFps, 0, 2, 1, lFps, nullptr},
};

// ═══════════ Розділи ═════════════════════════════════════════════════════════
struct Category { const char* name; const uint8_t* icon; const Item* items; int n; const char* hint; };
#define N(a) (int)(sizeof(a) / sizeof(a[0]))
static const Category CATS[] = {
  {"Quick", ICON_STAR, QUICK_ITEMS, N(QUICK_ITEMS), "light, volume, LED"},
  {"Display", ICON_DISPLAY, DISPLAY_ITEMS, N(DISPLAY_ITEMS), "frame rate, animations"},
  {"Sound", ICON_SPEAKER, SOUND_ITEMS, N(SOUND_ITEMS), "volume, AUX, themes"},
  {"Games", ICON_GAMES, GAME_ITEMS, N(GAME_ITEMS), "speed, sounds, records"},
  {"Connections", ICON_WIFI, NET_ITEMS, N(NET_ITEMS), "Wi-Fi, Bluetooth, time"},
  {"LED", ICON_LED, LED_ITEMS, N(LED_ITEMS), "RGB, effects"},
  {"Controls", ICON_KEYBOARD, CTRL_ITEMS, N(CTRL_ITEMS), "buttons, mouse, IR"},
  {"Battery", ICON_BATTERY, BAT_ITEMS, N(BAT_ITEMS), "saving, power warning"},
  {"System", ICON_CHIP, SYS_ITEMS, N(SYS_ITEMS), "storage, about, reset"},
};

static UiList catL, itemL;
static int cat = -1;                  // -1 — список розділів
static bool editing = false;          // відкрита клавіатура
static float knobs[20];
static float valPop = 0;

static void editText(const char* title, char* target, size_t cap, bool pass) {
  strlcpy(textBuf, target, sizeof textBuf);
  textTarget = target; textCap = cap;
  kbOpen(title, textBuf, cap < sizeof textBuf ? cap : sizeof textBuf, pass);
  editing = true;
}

static void catItem(int i, int y, bool sel, void*) {
  uiIconLive(4, y, CATS[i].icon, sel);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(26, y + 8, CATS[i].name);
  u8g2.setFont(u8g2_font_4x6_tf);
  uiTextFit(26, y + 15, CATS[i].hint, 94);
}

static const int ROW_H = 12;
static void itemRow(int i, int y, bool sel, void*) {
  const Item& it = CATS[cat].items[i];
  int v = it.get ? it.get() : 0;
  int right = 120;                      // значення закінчуються тут (далі — смуга прокрутки)
  switch (it.type) {
    case T_TOGGLE:
      uiRowToggle(y, ROW_H, v, knobs[i % 20]);
      right = 100;
      break;
    case T_SLIDER: {
      float f = (float)(v - it.lo) / (it.hi - it.lo);
      uiSlider(84, y + ROW_H / 2, 36, f);
      right = 82;
      break;
    }
    case T_CHOICE: {
      const char* l = it.label ? it.label(v) : "";
      if (sel) {
        // стрілки по боках: значення можна гортати ←/→
        u8g2.setFont(UI_FONT);
        int w = min(56, (int)uiUTF8Width(l));
        int pop = (int)roundf(valPop * 2);
        int x = 114 - w;
        u8g2.drawTriangle(x - 6, y + 6, x - 3, y + 3, x - 3, y + 9);
        uiTextFit(x + pop, y + UI_BASE(ROW_H), l, 56);
        u8g2.drawTriangle(120, y + 6, 117, y + 3, 117, y + 9);
        right = x - 8;
      } else right = uiRowValue(y, ROW_H, l, 120) - 4;
      break;
    }
    case T_TEXT: case T_INFO: case T_ACTION: {
      const char* l = it.label ? it.label(v) : nullptr;
      if (it.type != T_INFO) {     // «відкривається» — шеврон праворуч
        u8g2.drawLine(117, y + 3, 120, y + 6); u8g2.drawLine(120, y + 6, 117, y + 9);
        right = 114;
      }
      if (l) right = uiRowValue(y, ROW_H, l, right) - 4;
      break;
    }
  }
  uiRowName(y, ROW_H, it.name, right);
}

// ── Калібрування акумулятора ────────────────────────────────────────────────
// Користувач вимірює напругу мультиметром і виставляє її стрілками.
static void runCalib() {
  float now = readBattery();
  if (keyRepeat(BTN_RIGHT) || keyRepeat(BTN_UP)) { calibTarget = min(4.40f, calibTarget + 0.01f); audioEvent(SND_NAV); }
  if (keyRepeat(BTN_LEFT) || keyRepeat(BTN_DOWN)) { calibTarget = max(3.00f, calibTarget - 0.01f); audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) {
    float raw = now / batteryCalibration;
    if (raw > 1.0f) batteryCalibration = constrain(calibTarget / raw, 0.7f, 1.4f);
    batteryInvalidate(); saveAll();
    calibOpen = false; u8g2.startTransition(-1);
    audioEvent(SND_SUCCESS); uiToast("Battery calibrated", ICON_BATTERY);
    return;
  }
  if (keyPressed(BTN_B)) { calibOpen = false; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  if (millis() - calibT > 2000) { batteryInvalidate(); calibT = millis(); }   // свіжий замір кожні 2 с

  u8g2.clearBuffer();
  uiHeader("Calibrate");
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(4, 20, "Measured by GameOS");
  u8g2.drawStr(4, 38, "Real (multimeter)");
  char b[12];
  u8g2.setFont(u8g2_font_helvB08_tr);
  snprintf(b, sizeof b, "%.2f V", now);
  u8g2.drawStr(124 - u8g2.getStrWidth(b), 21, b);
  // значення, яке редагуємо — у рамці зі стрілками
  snprintf(b, sizeof b, "%.2f V", calibTarget);
  int w = u8g2.getStrWidth(b);
  u8g2.drawRFrame(118 - w - 12, 29, w + 18, 13, 3);
  u8g2.drawTriangle(118 - w - 9, 35, 118 - w - 6, 32, 118 - w - 6, 38);
  u8g2.drawTriangle(121, 35, 118, 32, 118, 38);
  u8g2.drawStr(116 - w, 39, b);
  u8g2.drawHLine(0, 50, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 60, "</> adjust");
  u8g2.drawStr(126 - u8g2.getStrWidth("A save  B back"), 60, "A save  B back");
  u8g2.sendBuffer();
}

void appSettingsRun() {
  if (navJustEntered()) { cat = -1; editing = false; calibOpen = false; loadThemeList(); catL.cur = catL.idx; }
  if (editing) {
    KbResult r = kbRun();
    if (r == KB_DONE) {
      if (textTarget == vs.apPass && strlen(textBuf) && strlen(textBuf) < 8) uiMessage("Too short", "Need 8+ characters", "or leave empty");
      else { strlcpy(textTarget, textBuf, textCap); saveAll(); uiToast("Saved", ICON_CHECK); }
      editing = false;
    } else if (r == KB_CANCEL) editing = false;
    return;
  }
  if (calibOpen) { runCalib(); return; }
  animTo(valPop, 0, 0.3f);
  if (cat < 0) {
    catL.count = N(CATS); catL.top = 13; catL.rowH = 17; catL.visible = 3; catL.two = true;
    uiListInput(catL);
    if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
      cat = catL.idx; itemL = UiList();
      for (auto& k : knobs) k = -1;          // перемикачі стають на місце без анімації
      u8g2.startTransition(1); audioEvent(SND_SELECT); return;
    }
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
    u8g2.clearBuffer();
    uiHeader("Settings");
    uiListDraw(catL, catItem);
    u8g2.sendBuffer();
    return;
  }
  const Category& c = CATS[cat];
  itemL.count = c.n; itemL.top = 13; itemL.rowH = ROW_H; itemL.visible = 4; itemL.wrap = true;
  uiListInput(itemL);
  const Item& it = c.items[itemL.idx];
  int dir = keyRepeat(BTN_RIGHT) ? 1 : keyRepeat(BTN_LEFT) ? -1 : 0;
  bool a = keyPressed(BTN_A);
  if (it.type == T_TOGGLE && (a || dir)) {
    int nv = a ? !it.get() : (dir > 0);
    if (nv != it.get()) { it.set(nv); audioEvent(nv ? SND_TOGGLE_ON : SND_TOGGLE_OFF); }
  } else if ((it.type == T_CHOICE || it.type == T_SLIDER) && (dir || a)) {
    int hi = (it.set == sTheme) ? max(0, nThemes - 1) : it.hi;
    int v = it.get() + (dir ? dir : 1) * it.step;
    if (it.type == T_CHOICE) { if (v > hi) v = it.lo; if (v < it.lo) v = hi; }
    else v = constrain(v, it.lo, hi);
    if (v != it.get()) { it.set(v); valPop = 1; if (it.set != sVol) audioEvent(SND_KEY); }
  } else if ((it.type == T_ACTION || it.type == T_TEXT) && (a || dir > 0)) {
    audioEvent(SND_SELECT);
    it.action();
    keyConsumeAll();
    if (currentMode != MODE_SETTINGS || calibOpen) return;
  }
  if (keyPressed(BTN_B) || (dir < 0 && it.type != T_TOGGLE && it.type != T_CHOICE && it.type != T_SLIDER)) {
    cat = -1; u8g2.startTransition(-1); audioEvent(SND_BACK); return;
  }
  u8g2.clearBuffer();
  uiHeader(c.name);
  uiListDraw(itemL, itemRow);
  u8g2.sendBuffer();
}
void settingsReset() { catL = UiList(); itemL = UiList(); cat = -1; calibOpen = false; }
