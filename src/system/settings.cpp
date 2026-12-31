// Voltix — розширені налаштування (див. settings.h)
#include "settings.h"
#include "ai.h"
#include <Preferences.h>
#include <EEPROM.h>
#include "savers.h"

VoltixSettings vs;
static Preferences prefs;
static const uint32_t SETTINGS_VER = 1;

void settingsLoad() {
  prefs.begin("voltix", true);
  // нові поля додаються в кінець структури: старе (коротше) збереження читаємо як префікс
  size_t len = prefs.getBytesLength("s");
  if (prefs.getUInt("ver", 0) == SETTINGS_VER && len > 0 && len <= sizeof(VoltixSettings)) {
    prefs.getBytes("s", &vs, len);
    if (len <= offsetof(VoltixSettings, batCap)) vs.aiBot++;   // v5: на початку списку з'явився асистент без ключа
  }
  prefs.end();
  // санітарні межі — на випадок пошкодження NVS
  if (vs.dispSpeed > 2) vs.dispSpeed = 1;
  if (vs.fpsCap > 2) vs.fpsCap = 1;
  if (vs.animSpeed > 3) vs.animSpeed = 1;
  if (vs.audioOut > 2) vs.audioOut = 0;
  if (vs.auxPin > 48) vs.auxPin = AUX_PIN_DEFAULT;
  vs.theme[sizeof(vs.theme) - 1] = 0;
  vs.apSsid[sizeof(vs.apSsid) - 1] = 0;
  vs.apPass[sizeof(vs.apPass) - 1] = 0;
  vs.city[sizeof(vs.city) - 1] = 0;
  if (!vs.apSsid[0]) strcpy(vs.apSsid, "GameOS");
  if (strlen(vs.apPass) && strlen(vs.apPass) < 8) strcpy(vs.apPass, "12345678");
  if (vs.gameSpeed > 2) vs.gameSpeed = 1;
  if (vs.aiBot >= aiBotCount()) vs.aiBot = 0;
  if (vs.cursorStyle > 1) vs.cursorStyle = 0;
  if (vs.transStyle > 2) vs.transStyle = 0;
  if (vs.toastTime > 2) vs.toastTime = 1;
  if (vs.startScreen > 2) vs.startScreen = 0;
  if (vs.ssStyle >= SV_COUNT) vs.ssStyle = SV_ALL;
  if (vs.aiProvider >= AP_COUNT) vs.aiProvider = 0;
  vs.aiModel[sizeof(vs.aiModel) - 1] = 0; vs.aiKey[sizeof(vs.aiKey) - 1] = 0;
  if (vs.batCap < 100 || vs.batCap > 10000) vs.batCap = 360;
  if (vs.batCap == 1000 && !vs.batCapKnown) vs.batCap = 360;      // старе «типове» число; справжній акумулятор — 360 мА·год
  if (vs.v33Half && (vs.v33Half < 1300 || vs.v33Half > 2000)) vs.v33Half = 0;
  if (vs.stripPin > 15) vs.stripPin = 0;
  if (vs.stripOrder > 2) vs.stripOrder = 0;
  if (vs.padMode > 1) vs.padMode = 0;
  if (vs.aiStyle > 2) vs.aiStyle = 0;
  if (vs.stripN < 1 || vs.stripN > 60) vs.stripN = 16;
  if (vs.stripBr < 5 || vs.stripBr > 100) vs.stripBr = 35;
  if (vs.panelTile > 4) vs.panelTile = 0;
  vs.rootPass[sizeof vs.rootPass - 1] = 0;
  if (vs.tzHours < -12 || vs.tzHours > 14) vs.tzHours = 2;
}

// Запис у флеш триває 10–40 мс і на цей час зупиняє обидва ядра. Коли крутиш повзунок, це було видно
// як ривки, тому settingsSave() лише позначає зміну, а пише settingsLoop() — коли все заспокоїлось.
static bool dirty = false; static uint32_t dirtyT = 0;
void settingsSave() { dirty = true; dirtyT = millis(); }
void settingsFlush() {
  if (!dirty) return;
  dirty = false;
  prefs.begin("voltix", false);
  if (prefs.getUInt("ver", 0) != SETTINGS_VER) prefs.putUInt("ver", SETTINGS_VER);
  prefs.putBytes("s", &vs, sizeof(vs));
  prefs.end();
}
void settingsWipe(bool everything) {
  extern void eepromSettingsForget();
  for (const char* ns : {"voltix", "vnet"}) { if (!everything && ns[1] != 'o') continue; prefs.begin(ns, false); prefs.clear(); prefs.end(); }
  for (int i = 0; i < (everything ? 512 : 20); i++) EEPROM.write(i, 0xFF);
  EEPROM.commit();
  dirty = false; eepromSettingsForget();        // інакше перезапуск записав би старі значення назад
}
void settingsLoop() {
  extern void eepromSettingsLoop(bool now);
  if (dirty && millis() - dirtyT > 900) settingsFlush();
  eepromSettingsLoop(false);
}

// ── Збережені мережі ─────────────────────────────────────────────────────────
static const int NET_MAX = 5;

static void netLoadAll(SavedNet* a, int& n) {
  prefs.begin("vnet", true);
  n = prefs.getUChar("n", 0);
  if (n > NET_MAX) n = 0;
  for (int i = 0; i < n; i++) {
    char k[4] = {'n', (char)('0' + i), 0};
    if (prefs.getBytes(k, &a[i], sizeof(SavedNet)) != sizeof(SavedNet)) { n = i; break; }
    a[i].ssid[32] = 0; a[i].pass[64] = 0;
  }
  prefs.end();
}

static void netSaveAll(const SavedNet* a, int n) {
  prefs.begin("vnet", false);
  prefs.putUChar("n", n);
  for (int i = 0; i < n; i++) {
    char k[4] = {'n', (char)('0' + i), 0};
    prefs.putBytes(k, &a[i], sizeof(SavedNet));
  }
  prefs.end();
}

int netSavedCount() { SavedNet a[NET_MAX]; int n; netLoadAll(a, n); return n; }

bool netSavedGet(int i, SavedNet& out) {
  SavedNet a[NET_MAX]; int n; netLoadAll(a, n);
  if (i < 0 || i >= n) return false;
  out = a[i]; return true;
}

bool netSavedFind(const char* ssid, SavedNet& out) {
  SavedNet a[NET_MAX]; int n; netLoadAll(a, n);
  for (int i = 0; i < n; i++) if (!strcmp(a[i].ssid, ssid)) { out = a[i]; return true; }
  return false;
}

void netSavedPut(const char* ssid, const char* pass) {
  SavedNet a[NET_MAX], b[NET_MAX]; int n; netLoadAll(a, n);
  int m = 0;
  strlcpy(b[0].ssid, ssid, sizeof(b[0].ssid));
  strlcpy(b[0].pass, pass ? pass : "", sizeof(b[0].pass));
  m = 1;
  for (int i = 0; i < n && m < NET_MAX; i++) if (strcmp(a[i].ssid, ssid)) b[m++] = a[i];
  netSaveAll(b, m);
}

void netSavedForget(const char* ssid) {
  SavedNet a[NET_MAX], b[NET_MAX]; int n, m = 0; netLoadAll(a, n);
  for (int i = 0; i < n; i++) if (strcmp(a[i].ssid, ssid)) b[m++] = a[i];
  netSaveAll(b, m);
}
