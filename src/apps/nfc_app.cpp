// GameOS — Tools → NFC tags: що на мітці, і запис рікролу, свого посилання чи тексту (модуль PN532)
#include "../voltix.h"
#include "../system/nfc.h"
#include "../system/clip.h"
#if defined(BOARD_ULTRA)
void uiQr(const char* data, int x0, int y0, int maxPx, float reveal); int uiQrSize(const char* data, int maxPx);
void modWiring(int w, const char* hint);                       // схема з екрана Modules

static bool ready = false, typing = false, wantLink = true, armed = false, qr = false; static NfcTag tag{}; static uint32_t seenT = 0, inT = 0, armT = 0, lost = 0;
static char text[121] = "", what[16] = ""; static float qrA = 0, slide = 0; static const char** tp = nullptr; static int nt = 0; static bool pick = false;
static const char* const RICK = "https://youtu.be/dQw4w9WgXcQ";

void nfcOpen() { ready = nfcBegin(); typing = armed = qr = pick = false; tag = NfcTag{}; seenT = lost = 0; inT = millis(); slide = 0; uiMenuCancel(); }
void nfcClose() { if (pick) clipTemplatesFree(); pick = false; nfcEnd(); ready = false; }
static void arm(const char* name) { strlcpy(what, name, sizeof what); armed = true; armT = millis(); audioEvent(SND_SELECT); }

static void drawTag(int x, int y, bool rick) {                 // наклейка з антеною; коли записана — на ній видно, що саме
  u8g2.drawRFrame(x, y, 30, 30, 5); for (int k = 0; k < 3; k++) u8g2.drawRFrame(x + 3 + k * 3, y + 3 + k * 3, 24 - k * 6, 24 - k * 6, 3 - k); u8g2.setDrawColor(0); u8g2.drawBox(x + 11, y + 11, 8, 8); u8g2.setDrawColor(1);
  if (rick) { int b = (millis() / 180) & 1; u8g2.drawDisc(x + 13, y + 18 - b, 1); u8g2.drawVLine(x + 14, y + 11 - b, 7); u8g2.drawHLine(x + 14, y + 11 - b, 4); } else u8g2.drawBox(x + 13, y + 13, 4, 4);
}
static void waves(int cx, int cy) { float t = millis() / 900.0f; for (int k = 0; k < 3; k++) { float f = fmodf(t + k / 3.0f, 1); u8g2.drawCircle(cx, cy, 6 + (int)(f * 20)); } }

bool nfcRun() {
  if (typing) { KbResult r = kbRun(); if (r == KB_RUNNING) return true; typing = false; if (r == KB_DONE && text[0]) { if (wantLink && !strstr(text, ":")) { String s = String("https://") + text; strlcpy(text, s.c_str(), sizeof text); } arm(wantLink ? "your link" : "your text"); } keyConsumeAll(); return true; }
  if (!ready) {
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); return false; }
    if (keyPressed(BTN_A)) { ready = nfcBegin(); audioEvent(ready ? SND_SUCCESS : SND_ERROR); if (!ready) uiToast("No PN532 found\nSwitches: 1 ON, 2 OFF", ICON_NFC, 2600); }
    modWiring(4, "A: try again"); return true;
  }
  NfcTag n; if (nfcPoll(n)) {
    if (n.kind) { lost = 0; if (!tag.kind || strcmp(tag.data, n.data)) { seenT = millis(); audioEvent(SND_NAV); } tag = n; }
    else if (tag.kind && !lost) lost = millis();
  }
  if (lost && millis() - lost > 700 && !uiMenuActive() && !qr) { tag = NfcTag{}; lost = 0; }      // коротке «загубив» не мигає
  // запис: чекаємо мітку, перед перезаписом чужого вмісту питаємо
  if (armed) {
    if (keyPressed(BTN_B)) { armed = false; audioEvent(SND_BACK); keyConsumeAll(); }
    else if (tag.kind == NFC_NTAG && !lost && millis() - armT > 500) {
      bool go = tag.blank || !strcmp(tag.data, text) || uiConfirm("Overwrite tag?", tag.data); armed = false;
      if (go) { char e[32]; bool ok = nfcWrite(text, wantLink, e, sizeof e); uiToast(ok ? (text[0] ? "Written and checked" : "Tag is empty") : e, ok ? ICON_CHECK : ICON_NFC); audioEvent(ok ? SND_SUCCESS : SND_ERROR); if (!ok && strstr(e, "again")) { armed = true; armT = millis() + 700; } else if (ok) { strlcpy(tag.data, text, sizeof tag.data); tag.link = wantLink; tag.blank = !text[0]; seenT = millis(); } }
      keyConsumeAll();
    }
  } else if (qr) { if (keyPressed(BTN_A) || keyPressed(BTN_B)) { qr = false; audioEvent(SND_BACK); keyConsumeAll(); } }
  else if (!uiMenuActive()) {
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); return false; }
    if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { audioEvent(SND_SELECT); uiMenuOpen(0, "NFC tag"); keyConsumeAll(); }
  }
  // ── малювання ──
  u8g2.clearBuffer();
  if (qr) { animTo(qrA, 1, 0.15f); int q = uiQrSize(tag.data, 64); uiQr(tag.data, (64 - q) / 2, (64 - q) / 2, 64, qrA); u8g2.setFont(UI_FONT); uiDrawWrapped(68, 10, 60, 11, "Open on phone", 0, 24); u8g2.setFont(u8g2_font_4x6_tf); uiDrawWrapped(68, 34, 60, 7, tag.data, 0, 62); u8g2.sendBuffer(); return true; }
  uiHeader(armed ? "Write tag" : "NFC tags"); const bool has = tag.kind != NFC_NOTAG, rick = has && strstr(tag.data, "dQw4w9WgXcQ"); animTo(slide, has ? 1 : 0, 0.18f);
  const int tx = -32 + (int)roundf(slide * 38), ty = 18; if (!has || armed) waves(has ? 21 : 26, 34); if (!has) { u8g2.setDrawColor(0); u8g2.drawBox(18, 26, 16, 16); u8g2.setDrawColor(1); u8g2.drawXBM(18, 26, 16, 16, ICON_NFC); }
  if (tx > -31) { u8g2.setDrawColor(0); u8g2.drawBox(max(0, tx), ty, tx < 0 ? 30 + tx : 30, 30); u8g2.setDrawColor(1); if (tx >= 0) drawTag(tx, ty, rick); }
  const int x = 56; u8g2.setFont(UI_FONT);
  if (armed) { uiTextFit(x, 26, "Hold a tag", 70); uiTextFit(x, 38, "to the module", 70); u8g2.setFont(u8g2_font_4x6_tf); char b[28]; snprintf(b, sizeof b, "%s", what); uiTextFit(x, 49, b, 70); uiFooter(nullptr, "B: cancel"); }
  else if (!has) { uiTextFit(x, 30, "Hold a tag", 70); uiTextFit(x, 42, "to the module", 70); uiFooter("A: write a tag", "B: back"); }
  else if (tag.kind == NFC_OTHER) { uiTextFit(x, 24, "Not a tag", 70); u8g2.setFont(u8g2_font_4x6_tf); uiDrawWrapped(x, 34, 70, 7, "A card with protection. Left alone.", 0, 54); uiFooter("A: menu", "B: back"); }
  else {
    uiTextFit(x, 22, tag.type, 70); u8g2.setFont(u8g2_font_4x6_tf); char b[28]; snprintf(b, sizeof b, "%u bytes%s", tag.bytes, tag.readOnly ? ", locked" : ""); uiTextFit(x, 30, b, 70);
    char s[164]; strlcpy(s, tag.blank ? "Empty. A: write something" : rick ? "Never gonna give you up!" : tag.data, sizeof s); int vis = (millis() - seenT) / 25; if (vis < (int)strlen(s)) { while (vis > 0 && ((uint8_t)s[vis] & 0xC0) == 0x80) vis--; s[vis] = 0; }
    uiDrawWrapped(x, 39, 70, 7, s, 0, 55); uiFooter("A: menu", "B: back");
  }
  if (uiMenuActive()) {
    static UiMenuItem mi[16]; static uint8_t act[16]; static int nm = 0;
    if (pick) { nm = min(nt, 16); for (int i = 0; i < nm; i++) { mi[i] = {tp[i], nullptr}; act[i] = i; } }
    else { nm = 0; auto add = [&](const char* s, uint8_t a) { mi[nm] = {s, nullptr}; act[nm++] = a; }; add("Rickroll", 0); add("My link...", 1); add("My text...", 2); add("From phrases", 3); if (tag.link) add("Show as QR", 4); if (has && !tag.blank && tag.kind == NFC_NTAG) { add("Copy text", 5); add("Clear tag", 6); } }
    int r = uiMenuRun(mi, nm);
    if (r >= 0) {
      if (pick) { strlcpy(text, tp[r], sizeof text); wantLink = !strncmp(text, "http", 4); pick = false; clipTemplatesFree(); uiMenuCancel(); arm("phrase"); keyConsumeAll(); }
      else switch (act[r]) {
        case 0: uiMenuClose(); strcpy(text, RICK); wantLink = true; arm("rickroll"); break;
        case 1: case 2: uiMenuCancel(); wantLink = act[r] == 1; strcpy(text, wantLink ? "https://" : ""); kbOpen(wantLink ? "Link for the tag" : "Text for the tag", text, sizeof text); typing = true; keyConsumeAll(); return true;
        case 3: nt = clipTemplates(&tp); uiMenuCancel(); if (nt) { pick = true; uiMenuOpen(0, "Phrases"); } else uiToast("No phrases yet"); break;
        case 4: uiMenuClose(); qr = true; qrA = 0; break;
        case 5: uiMenuClose(); clipSetText(tag.data); uiToast("Copied", ICON_CHECK); break;
        case 6: uiMenuClose(); text[0] = 0; wantLink = false; arm("clear"); break;
      }
    } else if (r == -2 && pick) { pick = false; clipTemplatesFree(); }
  }
  u8g2.sendBuffer(); return true;
}
#endif
