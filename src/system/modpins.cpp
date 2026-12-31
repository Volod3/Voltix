// GameOS — дроти модулів на роз'ємі EXP (див. modpins.h)
#include "../voltix.h"
#include "modpins.h"
#if defined(BOARD_ULTRA)
extern uint8_t buzPin;
static const uint8_t EXP[6] = {255, PIN_EXP1, PIN_EXP2, PIN_EXP3, PIN_EXP4, PIN_EXP5};
static const ModWires W[MG_COUNT] = {
  {"Microphone", "MAX9814 or MAX4466", MP_MIC, 1, {"OUT"}, {1}},
  {"Gyroscope", "MPU6050 or MPU6500", MP_SDA, 2, {"SDA", "SCL"}, {4, 5}},
  {"Radio", "nRF24L01 or CC1101", MP_RSCK, 5, {"SCK", "CE*", "MISO", "MOSI", "CSN"}, {1, 2, 3, 4, 5}},
  {"IR receiver", "TSOP / VS1838, 38 kHz", MP_IR, 1, {"OUT"}, {3}},
  {"NFC reader", "PN532, I2C: 1 ON, 2 OFF", MP_SDA, 2, {"SDA", "SCL"}, {4, 5}},      // та сама пара, що й гіроскоп: I2C можна з'єднати паралельно
  {"Memory card", "SD module or W25Q chip", MP_DSCK, 4, {"SCK", "MISO", "MOSI", "CS"}, {1, 3, 4, 5}},
};
const ModWires& modWires(ModGroup g) { return W[g]; }
bool modSoundAt(int e) { if (e < 1 || e > 5) return false; const AudioOut o = audioOutput(); return (o != AUDIO_OUT_AUX && EXP[e] == buzPin) || (o != AUDIO_OUT_BUZZER && EXP[e] == vs.auxPin); }

static void place(ModGroup g, uint8_t* out) {
  const ModWires& w = W[g]; bool used[6] = {}; const uint8_t* m = vs.modPin + w.first; memset(out, 0, 5);
  if (g == MG_MIC) { out[0] = 1; return; }                             // слухати вміє лише EXP1
  for (int i = 0; i < w.n; i++) if (m[i] >= 1 && m[i] <= 5 && !used[m[i]] && (g == MG_RADIO || !modSoundAt(m[i]))) used[out[i] = m[i]] = true;
  if (g == MG_DISK) { for (int i = 0; i < w.n; i++) if (!out[i]) for (int e = 1; e <= 5; e++) if (!used[e] && !modSoundAt(e)) { used[out[i] = e] = true; break; } return; }      // чотири перші вільні контакти
  for (int pass = 0; pass < 3; pass++) for (int i = 0; i < w.n; i++) if (!out[i]) {
    const int d = w.def[i]; const bool ce = g == MG_RADIO && i == 1; if (ce && pass < 2) continue;      // CE потрібен лише nRF24 — йому дістається те, що лишилось
    if (pass == 0) { if (!used[d] && !modSoundAt(d)) used[out[i] = d] = true; continue; }
    static const uint8_t PREF[5] = {2, 3, 1, 5, 4}; for (int s = 0; s < 2 && !out[i]; s++) for (uint8_t e : PREF) if (!used[e] && (s ? g == MG_RADIO : !modSoundAt(e))) { used[out[i] = e] = true; break; }
  }
}
int modExp(ModGroup g, int i) { uint8_t o[5]; place(g, o); return i < W[g].n ? o[i] : 0; }
uint8_t modGpio(ModPin p) { for (int g = 0; g < MG_COUNT; g++) if (p >= W[g].first && p < W[g].first + W[g].n) return EXP[modExp((ModGroup)g, p - W[g].first)]; return 255; }
bool modReady(ModGroup g) { uint8_t o[5]; place(g, o); for (int i = 0; i < W[g].n; i++) if (!o[i] || (modSoundAt(o[i]) && g != MG_RADIO)) return false; return true; }
bool modMove(ModGroup g, int i, int dir) {
  if (g == MG_MIC || i >= W[g].n) return false; uint8_t o[5]; place(g, o); int to = o[i];
  do to += dir > 0 ? 1 : -1; while (to >= 1 && to <= 5 && modSoundAt(to) && g != MG_RADIO);      // контакт звуку перестрибуємо
  if (to < 1 || to > 5) return false;
  for (int k = 0; k < W[g].n; k++) if (k != i && o[k] == to) o[k] = o[i]; o[i] = to; memcpy(vs.modPin + W[g].first, o, W[g].n); settingsSave(); return true;
}
void modAuto(ModGroup g) { memset(vs.modPin + W[g].first, 0, W[g].n); settingsSave(); }
#endif
