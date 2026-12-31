// GameOS — схема під'єднання (див. wiring.h)
#include "../voltix.h"
#include "wiring.h"
extern uint8_t buzPin;
static float wx[10], lit[12], bump = 0; static int sel = 0;

static void note(float cx, int y) { const int x = (int)cx - 1; u8g2.drawBox(x - 1, y + 3, 3, 2); u8g2.drawVLine(x + 2, y - 1, 5); u8g2.drawPixel(x + 3, y); }
WireEvent wiringRun(const WireView& v) {
  static const char* was = nullptr; static uint32_t seen = 0, t0 = 0; const uint32_t now = millis();
  const int n = v.fixed + v.sigs, pitch = 128 / v.cells, x0 = (128 - pitch * v.cells) / 2, w = pitch - 2; WireEvent ev = {WIRE_STAY, 0, 0};
  auto cx = [&](int c) { return x0 + c * pitch + (pitch - 1) / 2.0f; }; auto cellOf = [&](int i) { return i < v.fixed ? i : (int)v.at[i - v.fixed]; };
  if (was != v.title || now - seen > 400) { was = v.title; t0 = now; sel = 0; bump = 0; memset(lit, 0, sizeof lit); for (int i = 0; i < n; i++) wx[i] = cx(max(0, cellOf(i))); }
  seen = now;
  if (keyPressed(BTN_B)) { ev.e = WIRE_BACK; audioEvent(SND_BACK); }
  else if (keyPressed(BTN_A)) { ev.e = WIRE_OK; audioEvent(SND_SELECT); }
  else if (!v.locked) {
    if (const int d = keyRepeat(BTN_RIGHT) - keyRepeat(BTN_LEFT)) ev = {WIRE_MOVE, (uint8_t)sel, (int8_t)d};
    if (const int d = keyPressed(BTN_DOWN) - keyPressed(BTN_UP)) {             // наступний дріт — той, що поруч на роз'ємі
      int best = -1; for (int i = 0; i < v.sigs; i++) if (i != sel && (v.at[i] - v.at[sel]) * d > 0 && (best < 0 || abs(v.at[i] - v.at[sel]) < abs(v.at[best] - v.at[sel]))) best = i;
      if (best < 0) for (int i = 0; i < v.sigs; i++) if (best < 0 || (v.at[i] - v.at[best]) * d < 0) best = i;                 // з краю — на інший край
      if (best != sel) { sel = best; audioEvent(SND_NAV); }
    }
  }
  // ── малювання ──
  u8g2.clearBuffer(); uiHeader(v.title); u8g2.setFont(u8g2_font_5x7_tf); uiTextFit(3, 19, v.what, 122); u8g2.setFont(u8g2_font_4x6_tf);
  uint16_t used = 0; for (int i = 0; i < n; i++) if (cellOf(i) >= 0) used |= 1 << cellOf(i);
  const float in = min(1.0f, (now - t0) / 260.0f);
  for (int c = 0; c < v.cells; c++) {
    animTo(lit[c], used >> c & 1 ? 1 : 0, 0.28f); const int x = x0 + c * pitch + 1, h = (int)roundf(lit[c] * 9);
    u8g2.drawRFrame(x, 22, w, 9, 2); if (h > 4) u8g2.drawRBox(x, 31 - h, w, h, 2); else if (h) u8g2.drawBox(x + 1, 31 - h, w - 2, h);
    u8g2.setDrawColor(2); u8g2.drawStr(x + (w + 1 - u8g2.getStrWidth(v.cell[c])) / 2, 29, v.cell[c]); u8g2.setDrawColor(1);
    if ((v.sound >> c & 1) && !(used >> c & 1)) { note(cx(c), 33); u8g2.drawStr((int)cx(c) - 5, 46, "snd"); }
  }
  animTo(bump, 0, 0.3f);
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) {           // вибраний — останнім, поверх сусідів
    const bool me = !v.locked && i == v.fixed + sel; if (me != (pass == 1) || cellOf(i) < 0) continue;
    const float to = cx(cellOf(i)); animTo(wx[i], to, 0.24f); const float x = wx[i] + (me ? bump : 0); const int off = (int)min(4.0f, fabsf(to - wx[i]) * 0.5f);      // поки їде — дріт витягнутий із гнізда
    for (int y = 31 + off; y < 31 + off + (int)(9 * in); y++) if ((y - (int)(now / 70)) & 2 && y < 40) u8g2.drawPixel((int)roundf(x), y);
    const char* s = i < v.fixed ? (i ? "GND" : "VCC") : v.sig[i - v.fixed]; const int tw = u8g2.getStrWidth(s), lx = constrain((int)roundf(x) - (tw - 1) / 2, 1, 127 - tw), ly = 46 + off / 2;
    if (me) { u8g2.setDrawColor(0); u8g2.drawBox(lx - 1, ly - 6, tw + 1, 8); u8g2.setDrawColor(1); }
    u8g2.drawStr(lx, ly, s); if (me) uiXorBox(lx - 2, ly - 7, tw + 3, 9);
  }
  uiCenterStr(54, v.locked ? v.note : v.sigs > 1 ? "</>: move   ^v: next wire" : "</>: move the wire");
  u8g2.drawHLine(0, 56, 128); uiFooter(v.hint, "B: back"); u8g2.sendBuffer(); return ev;
}
void wiringMoved(bool ok) { audioEvent(ok ? SND_KEY : SND_ERROR); if (!ok) bump = 5; }

int wiringOne(const char* title, const char* what, const char* sig, const uint8_t* pins, int n, uint8_t& pin, const char* hint) {
  static char name[8][5]; static const char* cell[10]; uint16_t snd = 0; int8_t at = -1; const AudioOut o = audioOutput(); const int fix = HAS_PSRAM ? 2 : 0; n = min(n, 8); cell[0] = "3V3"; cell[1] = "GND";
  for (int i = 0; i < n; i++) {
    if (fix) snprintf(name[i], 5, "%d", i + 1); else snprintf(name[i], 5, "D%u", pins[i]); cell[fix + i] = name[i]; if (pins[i] == pin) at = fix + i;
    if ((o != AUDIO_OUT_AUX && pins[i] == buzPin) || (o != AUDIO_OUT_BUZZER && pins[i] == vs.auxPin)) snd |= 1 << (fix + i);
  }
  if (at < 0 || snd >> at & 1) for (int i = 0; i < n; i++) if (!(snd >> (fix + i) & 1)) { at = fix + i; pin = pins[i]; break; }                      // на контакті звуку почав би гудіти буззер
  const WireView v = {title, what, cell, (uint8_t)(fix + n), (uint8_t)fix, &sig, &at, 1, snd, false, hint, ""}; const WireEvent e = wiringRun(v);
  if (e.e == WIRE_MOVE) { int to = at; do to += e.dir; while (to >= fix && to < fix + n && snd >> to & 1); const bool ok = to >= fix && to < fix + n; if (ok) pin = pins[to - fix]; wiringMoved(ok); return ok ? 2 : 0; }
  return e.e == WIRE_OK ? 1 : e.e == WIRE_BACK ? -1 : 0;
}
#if defined(BOARD_ULTRA)
int modWiring(ModGroup g, const char* hint) {
  static const char* const CELL[7] = {"3V3", "GND", "1", "2", "3", "4", "5"}; const ModWires& w = modWires(g); int8_t at[5]; bool lack = false; uint16_t snd = 0;
  for (int i = 0; i < w.n; i++) { const int e = modExp(g, i); at[i] = e ? e + 1 : -1; lack |= !e; } for (int e = 1; e <= 5; e++) if (modSoundAt(e)) snd |= 1 << (e + 1);
  const WireView v = {w.title, lack ? "Sound took too many pins" : g == MG_MIC && modSoundAt(1) ? "Pin 1 is busy with sound" : w.what, CELL, 7, 2, w.sig, at, w.n, snd, g == MG_MIC || lack, hint, lack ? "Settings, Sound: keep one" : modSoundAt(1) ? "Settings, Sound: move it" : "only pin 1 can listen"};
  const WireEvent e = wiringRun(v); if (e.e == WIRE_MOVE) wiringMoved(modMove(g, e.wire, e.dir)); return e.e == WIRE_OK ? 1 : e.e == WIRE_BACK ? -1 : 0;
}
#endif
