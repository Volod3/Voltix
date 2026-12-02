// Voltix — розширені налаштування (див. settings.h)
#include "settings.h"
#include <Preferences.h>

VoltixSettings vs;
static Preferences prefs;
static const uint32_t SETTINGS_VER = 1;

void settingsLoad() {
  prefs.begin("voltix", true);
  // нові поля додаються в кінець структури: старе (коротше) збереження читаємо як префікс
  size_t len = prefs.getBytesLength("s");
  if (prefs.getUInt("ver", 0) == SETTINGS_VER && len > 0 && len <= sizeof(VoltixSettings)) {
    prefs.getBytes("s", &vs, len);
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
  if (vs.aiBot > 6) vs.aiBot = 0;
  if (vs.cursorStyle > 1) vs.cursorStyle = 0;
  if (vs.transStyle > 2) vs.transStyle = 0;
  if (vs.toastTime > 2) vs.toastTime = 1;
  if (vs.startScreen > 2) vs.startScreen = 0;
  if (vs.ssStyle > 1) vs.ssStyle = 0;
  if (vs.aiProvider > 4) vs.aiProvider = 0;
  vs.aiModel[sizeof(vs.aiModel) - 1] = 0; vs.aiKey[sizeof(vs.aiKey) - 1] = 0;
  if (vs.tzHours < -12 || vs.tzHours > 14) vs.tzHours = 2;
}

void settingsSave() {
  prefs.begin("voltix", false);
  prefs.putUInt("ver", SETTINGS_VER);
  prefs.putBytes("s", &vs, sizeof(vs));
  prefs.end();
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
