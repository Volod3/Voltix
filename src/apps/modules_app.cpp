// GameOS — модулі роз'єму EXP: що під'єднано, рівень (гіроскоп), радіоефір (nRF24 або CC1101)
// Приймачі лише слухають: тут нічого не передається.
#include "../voltix.h"
#include "../system/expmod.h"
#include "../system/nfc.h"
#include "../system/voice.h"
#include "../system/disks.h"
#include "wiring.h"
#if defined(BOARD_ULTRA)

enum { M_LIST, M_LEVEL, M_RADIO, M_NFC };
void nfcOpen(); void nfcClose(); bool nfcRun();                        // nfc_app.cpp
static int mode = -1, view = 0; static uint32_t t0 = 0;                // view: 0 — екран, інакше схема під'єднання (номер модуля + 1)
static RadioKind radio = RADIO_NONE; static bool gyro = false;

// ── Огляд: що знайшлось ──────────────────────────────────────────────────────
enum : uint8_t { F_WAIT, F_NO, F_YES, F_ANY, F_CARD };                   // ще шукаємо, немає, є, перевірити не можна, контакти в карти пам'яті
static UiList ml; static uint8_t found[MG_COUNT]; static int probing = 0; static const char* radioName = "";
static void probeStep() {                                               // по одному за кадр — екран не завмирає
  if (probing >= MG_COUNT || millis() - t0 < 250u + probing * 220u) return;
  const int g = probing; uint8_t r = F_NO; const bool card = expDiskOn() && expDiskState() != EXP_BUSY;       // карта вже працює: шукати інших на її контактах — від'єднати її
  if (g == MG_DISK) { static uint32_t asked = 0; if (asked != t0) { asked = t0; expDiskProbe(); return; } if (expDiskState() == EXP_BUSY) return; r = expDiskOn() ? F_YES : F_NO; }      // один пошук на кожен огляд
  else if (card) r = F_CARD;
  else if (g == MG_MIC) r = !modSoundAt(1) && micPresent() ? F_YES : F_NO;
  else if (g == MG_GYRO) { r = imuBegin() ? F_YES : F_NO; imuEnd(); }
  else if (g == MG_RADIO) { const RadioKind k = radioBegin(); r = k ? F_YES : F_NO; radioName = k == RADIO_NRF24 ? "nRF24" : "CC1101"; radioEnd(); }
  else if (g == MG_IR) r = F_ANY;
  else if (g == MG_NFC) { r = nfcBegin() ? F_YES : F_NO; nfcEnd(); }
  found[g] = r; if (g != MG_DISK) audioReclaimPins(); if (r == F_YES) audioEvent(SND_NAV); probing++;
}
static const char* pinsOf(ModGroup g) { static char b[24]; strcpy(b, "EXP "); for (int i = 0; i < modWires(g).n; i++) { const int e = modExp(g, i); snprintf(b + strlen(b), sizeof b - strlen(b), i ? ", %d" : "%d", e); } return b; }
static void modItem(int i, int y, bool sel, void*) {
  static const uint8_t* const IC[MG_COUNT] = {ICON_MIC, ICON_SERVO, ICON_RADIO, ICON_REMOTE, ICON_NFC, ICON_SDCARD}; const ModGroup g = (ModGroup)i; const uint8_t f = found[i];
  uiIconLive(4, y, IC[i], sel); int right = 118; if (f == F_WAIT) { uiSpinner(112, y + 8, 4); right = 104; } else if (f == F_YES) { u8g2.drawXBM(102, y, 16, 16, ICON_CHECK); right = 99; }
  u8g2.setFont(UI_FONT); uiTextFit(26, y + 8, modWires(g).title, right - 26); u8g2.setFont(u8g2_font_4x6_tf); char b[40];
  if (f == F_YES) snprintf(b, sizeof b, "%s", g == MG_RADIO ? radioName : g == MG_DISK ? expDiskWhat() : pinsOf(g)); else if (f == F_ANY) snprintf(b, sizeof b, "%s, A: wiring", pinsOf(g));
  else strcpy(b, f == F_WAIT ? "looking..." : f == F_CARD ? "pins hold the card" : "not attached, A: wiring");
  uiTextFit(26, y + 15, b, right - 26);
}
static void listAgain() { t0 = uiStamp(); probing = 0; memset(found, 0, sizeof found); }
static bool listRun() {
  if (view) { if (modWiring((ModGroup)(view - 1), "A: check again")) { view = 0; listAgain(); u8g2.startTransition(-1); keyConsumeAll(); } return true; }
  probeStep();
  ml.count = MG_COUNT; ml.top = 13; ml.rowH = 17; ml.visible = 3; ml.two = true; uiListInput(ml);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); return false; }
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { view = ml.idx + 1; audioEvent(SND_SELECT); u8g2.startTransition(1); keyConsumeAll(); return true; }
  u8g2.clearBuffer(); uiHeader("Modules"); uiListDraw(ml, modItem); u8g2.sendBuffer(); return true;
}

// ── Рівень: бульбашка в колі, кути ───────────────────────────────────────────
static float px = 0, py = 0, zx = 0, zy = 0, shownA = 0; static bool flat = false; static ImuData im;
static bool levelRun() {
  if (!gyro) { const int r = modWiring(MG_GYRO, "A: check again"); if (r > 0) { gyro = imuBegin(); audioEvent(gyro ? SND_SUCCESS : SND_ERROR); if (!gyro) uiToast("No gyroscope there", ICON_SERVO, 1200); } return r >= 0; }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
  if (!imuRead(im)) { imuEnd(); gyro = false; uiToast("Gyroscope is gone"); return true; }
  float ax = atan2f(im.ax, im.az) * 57.3f - zx, ay = atan2f(im.ay, im.az) * 57.3f - zy;
  if (keyPressed(BTN_A)) { if (zx || zy) zx = zy = 0; else { zx += ax; zy += ay; } uiToast(zx || zy ? "Zero is here" : "Zero reset", nullptr, 900); audioEvent(SND_SELECT); }
  animTo(px, constrain(ax, -30.0f, 30.0f), 0.25f); animTo(py, constrain(ay, -30.0f, 30.0f), 0.25f);
  float a = sqrtf(px * px + py * py); animTo(shownA, a, 0.3f);
  bool f = a < (flat ? 1.4f : 0.7f); if (f && !flat) audioEvent(SND_SUCCESS); flat = f;                 // «рівно» — один сигнал, без брязкоту на межі
  u8g2.clearBuffer(); uiHeader("Level");
  const int cx = 34, cy = 38; float k = min(1.0f, 17.0f / max(a, 0.01f) * 1.0f); float s = a > 17 ? k : 1;
  u8g2.drawCircle(cx, cy, 24); u8g2.drawCircle(cx, cy, 8); for (int d = 11; d < 24; d += 3) { u8g2.drawPixel(cx + d, cy); u8g2.drawPixel(cx - d, cy); u8g2.drawPixel(cx, cy + d); u8g2.drawPixel(cx, cy - d); }
  int bx = cx + (int)roundf(px * s), by = cy + (int)roundf(py * s);
  u8g2.drawDisc(bx, by, 6); u8g2.setDrawColor(0); u8g2.drawPixel(bx - 2, by - 3); u8g2.drawPixel(bx - 3, by - 2); u8g2.setDrawColor(1);
  if (flat && (millis() / 200 & 1)) u8g2.drawCircle(cx, cy, 10);
  char b[16]; u8g2.setFont(u8g2_font_logisoso16_tn); snprintf(b, sizeof b, "%.1f", shownA); u8g2.drawStr(70, 33, b); u8g2.drawCircle(73 + u8g2.getStrWidth(b), 18, 1);
  u8g2.setFont(u8g2_font_5x7_tf); snprintf(b, sizeof b, "X %+.1f", ax); u8g2.drawStr(70, 43, b); snprintf(b, sizeof b, "Y %+.1f", ay); u8g2.drawStr(70, 52, b);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(70, 62, zx || zy ? "A: reset zero" : "A: set zero"); u8g2.sendBuffer(); return true;
}

// ── Радіоефір: стовпчики рівня, піки спадають повільно ───────────────────────
struct Band { const char* name; uint32_t from, step; const char* l; const char* r; };
static const Band BANDS[] = {{"433 MHz", 433050000, 27200, "433.05", "434.79"}, {"868 MHz", 868000000, 31250, "868.0", "870.0"}, {"915 MHz", 902000000, 406250, "902", "928 MHz"}, {"315 MHz", 314000000, 31250, "314.0", "316.0"}};
static float bar[64], top_[64]; static uint32_t topT[64]; static int band = 0, pos = 0; static bool frozen = false;
static void radioClear() { memset(bar, 0, sizeof bar); memset(top_, 0, sizeof top_); pos = 0; }
static bool radioRun() {
  if (radio == RADIO_NONE) { const int r = modWiring(MG_RADIO, "A: check  *nRF24"); if (r > 0) { radio = radioBegin(); radioClear(); audioEvent(radio ? SND_SUCCESS : SND_ERROR); if (!radio) uiToast("No radio module there", ICON_RADIO, 1200); } return r >= 0; }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
  if (keyPressed(BTN_A)) frozen = !frozen;
  int d = keyPressed(BTN_RIGHT) - keyPressed(BTN_LEFT); if (d && radio == RADIO_CC1101) { band = (band + d + 4) % 4; radioClear(); }
  uint32_t now = millis(), us = micros();
  if (!frozen) for (int n = 0; n < 64 && micros() - us < 11000; n++, pos = (pos + 1) % 64) {            // скільки встигнемо за 11 мс — решту наступним кадром
    float v;
    if (radio == RADIO_NRF24) v = radioCarrier(pos * 2) || radioCarrier(pos * 2 + 1) ? 1 : 0;
    else v = constrain((radioRssi(BANDS[band].from + pos * BANDS[band].step) + 100) / 60.0f, 0.0f, 1.0f);
    bar[pos] = v > bar[pos] ? v : bar[pos] + (v - bar[pos]) * (radio == RADIO_NRF24 ? 0.12f : 0.5f);
    if (bar[pos] >= top_[pos]) { top_[pos] = bar[pos]; topT[pos] = now; }
  }
  int best = 0; for (int i = 0; i < 64; i++) { if (!frozen && now - topT[i] > 900) animTo(top_[i], bar[i], 0.08f); if (top_[i] > top_[best]) best = i; }
  u8g2.clearBuffer(); uiHeader(frozen ? "Radio: frozen" : radio == RADIO_NRF24 ? "Radio 2.4 GHz" : BANDS[band].name);
  for (int i = 0; i < 64; i++) { int h = (int)(bar[i] * 32), t = (int)(top_[i] * 32); if (h) u8g2.drawVLine(i * 2, 54 - h, h); if (t > h) u8g2.drawPixel(i * 2, 53 - t); }
  if (!frozen) for (int y = 22; y < 54; y += 3) u8g2.drawPixel(pos * 2 + 1, y);
  u8g2.drawHLine(0, 54, 128); u8g2.setFont(u8g2_font_4x6_tf); char b[28];
  if (radio == RADIO_NRF24) { u8g2.drawStr(0, 62, "2400"); u8g2.drawStr(58, 62, "2464"); u8g2.drawStr(112, 62, "2527"); if (top_[best] > 0.3f) snprintf(b, sizeof b, "busiest: %d MHz", 2400 + best * 2); else strcpy(b, "quiet"); }
  else { const Band& q = BANDS[band]; u8g2.drawStr(0, 62, q.l); u8g2.drawStr(50, 62, "< band >"); u8g2.drawStr(128 - u8g2.getStrWidth(q.r), 62, q.r); if (top_[best] > 0.25f) snprintf(b, sizeof b, "%.2f MHz  %d dBm", (q.from + best * q.step) / 1e6, (int)(top_[best] * 60) - 100); else strcpy(b, "quiet"); }
  u8g2.drawStr(1, 19, b); u8g2.sendBuffer(); return true;
}

// ── Вхід і вихід (кличе tools_app) ───────────────────────────────────────────
void modOpen(int m) {
  mode = m; view = 0; t0 = millis();
  if (m == M_LIST) { ml = UiList(); listAgain(); }
  if (m == M_NFC) nfcOpen();
  if (m == M_LEVEL) { gyro = imuBegin(); px = py = zx = zy = 0; flat = false; }
  if (m == M_RADIO) { radio = radioBegin(); frozen = false; radioClear(); }
}
void modStop() { if (mode == M_NFC) nfcClose(); if (mode == M_LEVEL) { imuEnd(); gyro = false; } if (mode == M_RADIO && radio) { radioEnd(); radio = RADIO_NONE; } if (mode >= 0) audioReclaimPins(); mode = -1; }
bool modRun() { bool on = mode == M_LIST ? listRun() : mode == M_LEVEL ? levelRun() : mode == M_RADIO ? radioRun() : mode == M_NFC ? nfcRun() : false; if (!on) modStop(); return on; }
#endif
