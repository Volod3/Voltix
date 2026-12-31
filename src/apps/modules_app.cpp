// GameOS — модулі роз'єму EXP: що під'єднано, рівень (гіроскоп), радіоефір (nRF24 або CC1101)
// Приймачі лише слухають: тут нічого не передається.
#include "../voltix.h"
#include "../system/expmod.h"
#include "../system/nfc.h"
#include "../system/voice.h"
#if defined(BOARD_ULTRA)

enum { M_LIST, M_LEVEL, M_RADIO, M_NFC };
void nfcOpen(); void nfcClose(); bool nfcRun();                        // nfc_app.cpp
static int mode = -1, view = 0; static uint32_t t0 = 0;                // view: 0 — екран, 1..4 — схема під'єднання
static RadioKind radio = RADIO_NONE; static bool gyro = false;

// ── Схеми під'єднання ────────────────────────────────────────────────────────
struct Wire4 { const char* title; const char* what; const char* pins[6]; };
static const Wire4 WIRE[] = {
  {"Microphone", "MAX9814 or MAX4466", {"OUT", nullptr, nullptr, nullptr, nullptr}},
  {"Gyroscope", "MPU6050", {nullptr, nullptr, nullptr, "SDA", "SCL"}},
  {"Radio", "nRF24L01 or CC1101", {"SCK", "CE*", "MISO", "MOSI", "CSN"}},
  {"IR receiver", "TSOP / VS1838, 38 kHz", {nullptr, nullptr, "OUT", nullptr, nullptr}},
  {"NFC reader", "PN532, I2C: 1 ON, 2 OFF", {nullptr, nullptr, nullptr, "SDA", "SCL"}},
};
static void drawWiring(int w, const char* hint) {
  const Wire4& q = WIRE[w];
  u8g2.clearBuffer(); uiHeader(q.title);
  u8g2.setFont(u8g2_font_5x7_tf); uiTextFit(3, 20, q.what, 122);
  // роз'єм: сім клітинок, до потрібних біжить «струм»
  static const char* const TOP[7] = {"3V3", "GND", "1", "2", "3", "4", "5"};
  u8g2.setFont(u8g2_font_4x6_tf); int k = (millis() - t0) / 70;
  for (int i = 0; i < 7; i++) {
    int x = 2 + i * 18; const char* s = i == 0 ? "VCC" : i == 1 ? "GND" : q.pins[i - 2]; bool on = s != nullptr;
    if (on) { u8g2.drawRBox(x, 24, 16, 9, 2); u8g2.setDrawColor(0); } else u8g2.drawRFrame(x, 24, 16, 9, 2);
    u8g2.drawStr(x + (17 - u8g2.getStrWidth(TOP[i])) / 2, 31, TOP[i]); u8g2.setDrawColor(1);
    if (!on) continue;
    for (int y = 34; y < 43; y++) if ((y - k) & 2) u8g2.drawVLine(x + 8, y, 1);
    u8g2.drawStr(x + (17 - u8g2.getStrWidth(s)) / 2, 50, s);
  }
  u8g2.drawHLine(0, 55, 128); uiFooter(hint, "B: back"); u8g2.sendBuffer();
}

void modWiring(int w, const char* hint) { drawWiring(w, hint); }

// ── Огляд: що знайшлось ──────────────────────────────────────────────────────
static UiList ml; static uint8_t found[5]; static int probing = 0;      // 0 — ще шукаємо, 1 — немає, 2 — є, 3 — не можна перевірити
static const char* radioName = "";
static void probeStep() {                                               // по одному за кадр — екран не завмирає
  if (probing >= 5 || millis() - t0 < 250u + probing * 220u) return;
  if (probing == 0) found[0] = micPresent() ? 2 : 1;
  if (probing == 1) { found[1] = imuBegin() ? 2 : 1; imuEnd(); }
  if (probing == 2) { RadioKind r = radioBegin(); found[2] = r ? 2 : 1; radioName = r == RADIO_NRF24 ? "nRF24" : "CC1101"; radioEnd(); }
  if (probing == 3) found[3] = 3;
  if (probing == 4) { found[4] = nfcBegin() ? 2 : 1; nfcEnd(); }
  audioReclaimPins(); if (found[probing] == 2) audioEvent(SND_NAV); probing++;
}
static void modItem(int i, int y, bool, void*) {
  static const uint8_t* const IC[5] = {ICON_MIC, ICON_SERVO, ICON_RADIO, ICON_REMOTE, ICON_NFC};
  u8g2.drawXBM(4, y, 16, 16, IC[i]);
  int right = 118;
  if (found[i] == 0) { uiSpinner(112, y + 8, 4); right = 104; }
  else if (found[i] == 2) { u8g2.drawXBM(102, y, 16, 16, ICON_CHECK); right = 99; }
  u8g2.setFont(UI_FONT); uiTextFit(26, y + 8, WIRE[i].title, right - 26);
  u8g2.setFont(u8g2_font_4x6_tf);
  uiTextFit(26, y + 15, found[i] == 0 ? "looking..." : found[i] == 1 ? "not attached, A: wiring" : found[i] == 3 ? "on EXP3, A: wiring" : i == 2 ? radioName : i == 0 ? "voice, recorder" : i == 4 ? "PN532, tags" : "mouse, level", right - 26);
}
static bool listRun() {
  if (view) { drawWiring(view - 1, "power is 3.3 V only"); if (keyPressed(BTN_B) || keyPressed(BTN_A) || keyPressed(BTN_LEFT)) { view = 0; t0 = millis(); probing = 0; memset(found, 0, sizeof found); audioEvent(SND_BACK); u8g2.startTransition(-1); keyConsumeAll(); } return true; }
  probeStep();
  ml.count = 5; ml.top = 13; ml.rowH = 17; ml.visible = 3; ml.two = true; uiListInput(ml);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); return false; }
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { view = ml.idx + 1; t0 = millis(); audioEvent(SND_SELECT); u8g2.startTransition(1); keyConsumeAll(); return true; }
  u8g2.clearBuffer(); uiHeader("Modules"); uiListDraw(ml, modItem); u8g2.sendBuffer(); return true;
}

// ── Рівень: бульбашка в колі, кути ───────────────────────────────────────────
static float px = 0, py = 0, zx = 0, zy = 0, shownA = 0; static bool flat = false; static ImuData im;
static bool levelRun() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
  if (!gyro) { if (keyPressed(BTN_A)) { gyro = imuBegin(); audioEvent(gyro ? SND_SUCCESS : SND_ERROR); } drawWiring(1, "A: try again"); return true; }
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
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); return false; }
  if (radio == RADIO_NONE) { if (keyPressed(BTN_A)) { radio = radioBegin(); radioClear(); if (!radio) uiToast("Nothing found", ICON_RADIO, 900); } drawWiring(2, "A: try again  *nRF24"); return true; }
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
  if (m == M_LIST) { ml = UiList(); probing = 0; memset(found, 0, sizeof found); }
  if (m == M_NFC) nfcOpen();
  if (m == M_LEVEL) { gyro = imuBegin(); px = py = zx = zy = 0; flat = false; }
  if (m == M_RADIO) { radio = radioBegin(); frozen = false; radioClear(); }
}
void modStop() { if (mode == M_NFC) nfcClose(); if (mode == M_LEVEL) { imuEnd(); gyro = false; } if (mode == M_RADIO && radio) { radioEnd(); radio = RADIO_NONE; } if (mode >= 0) audioReclaimPins(); mode = -1; }
bool modRun() { bool on = mode == M_LIST ? listRun() : mode == M_LEVEL ? levelRun() : mode == M_RADIO ? radioRun() : mode == M_NFC ? nfcRun() : false; if (!on) modStop(); return on; }
#endif
