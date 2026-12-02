// GameOS — чат зі ШІ
// A — написати (екранна клавіатура, EN/UA, або Bluetooth/USB-клавіатура), ↑/↓ — гортати,
// → — налаштування (сервіс, модель, ключ), B — назад.
#include "../voltix.h"
#include "../system/ai.h"

static bool typing = false, settingsOpen = false;
static char input[200];
static float scrollY = 0, scrollTarget = 0;
static int lastCount = -1;
static UiList setL;
static char textBuf[120]; static char* editTarget = nullptr; static size_t editCap = 0; static bool editing = false;

// Перенесення слів (UTF-8): викликає cb для кожного рядка
static int wrap(const char* s, int maxW, void (*cb)(const char* line, int i, void* ctx), void* ctx) {
  char line[96]; int n = 0, lines = 0;
  line[0] = 0;
  const char* p = s;
  while (*p) {
    const char* w = p; while (*p && *p != ' ' && *p != '\n') p++;
    char word[64]; int wl = min((int)(p - w), 63); memcpy(word, w, wl); word[wl] = 0;
    char trial[160]; snprintf(trial, sizeof trial, n ? "%s %s" : "%s%s", line, word);
    if (n && uiUTF8Width(trial) > maxW) { if (cb) cb(line, lines, ctx); lines++; strlcpy(line, word, sizeof line); }
    else strlcpy(line, trial, sizeof line);
    n = strlen(line);
    if (*p == '\n') { if (cb) cb(line, lines, ctx); lines++; line[0] = 0; n = 0; }
    if (*p) p++;
  }
  if (n) { if (cb) cb(line, lines, ctx); lines++; }
  return lines;
}

struct DrawCtx { int x, y, lh; };
static void drawLine(const char* l, int i, void* c) {
  DrawCtx* d = (DrawCtx*)c; int y = d->y + i * d->lh;
  if (y > 12 && y < 70) uiDrawUTF8(d->x, y, l);
}

static const int LH = 10, BW = 104;   // висота рядка, ширина бульбашки

static int layoutHeight() {
  u8g2.setFont(UI_FONT);
  int h = 0;
  for (int i = 0; i < aiCount(); i++) h += wrap(aiMsg(i).text.c_str(), BW - 8, nullptr, nullptr) * LH + 8;
  if (aiState() == AI_BUSY) h += 16;
  return h;
}

static void drawChat() {
  u8g2.clearBuffer();
  char t[40]; snprintf(t, sizeof t, "AI  %s", vs.aiModel);
  uiHeader(t);
  u8g2.setFont(UI_FONT);
  if (!aiCount()) {
    u8g2.drawXBM(56, 16, 16, 16, ICON_CHAT);
    uiCenterStr(43, "Ask me anything");
    u8g2.setFont(u8g2_font_4x6_tf);
    char b[40]; snprintf(b, sizeof b, "free via %s", aiProviderName(vs.aiProvider));
    uiCenterStr(52, b); uiCenterStr(60, "A: write   >: settings");
    u8g2.sendBuffer(); return;
  }
  u8g2.setClipWindow(0, 12, 127, 63);
  int y = 14 - (int)roundf(scrollY);
  for (int i = 0; i < aiCount(); i++) {
    const AiMsg& m = aiMsg(i);
    int lines = wrap(m.text.c_str(), BW - 8, nullptr, nullptr);
    int h = lines * LH + 4;
    int w = BW;
    if (lines == 1) w = min(BW, (int)uiUTF8Width(m.text.c_str()) + 9);
    int x = m.me ? 125 - w : 1;
    if (y + h > 12 && y < 64) {
      if (m.me) { u8g2.drawRBox(x, y, w, h, 3); u8g2.setDrawColor(0); }        // мої — заповнені, справа
      else u8g2.drawRFrame(x, y, w, h, 3);                                    // відповіді ШІ — рамка, зліва
      DrawCtx c = {x + 4, y + 10, LH};
      wrap(m.text.c_str(), BW - 8, drawLine, &c);
      u8g2.setDrawColor(1);
    }
    y += h + 4;
  }
  if (aiState() == AI_BUSY) {                                                 // «друкує…»
    u8g2.drawRFrame(1, y, 26, 12, 3);
    for (int k = 0; k < 3; k++) { int b = ((millis() / 180) % 3 == (uint32_t)k) ? 1 : 0; u8g2.drawDisc(8 + k * 6, y + 6 - b, 1); }
  }
  u8g2.setMaxClipWindow();
  if (aiState() == AI_ERROR) {
    u8g2.setDrawColor(0); u8g2.drawBox(0, 54, 128, 10); u8g2.setDrawColor(1);
    u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawHLine(0, 54, 128); uiCenterStr(62, aiError());
  }
  u8g2.sendBuffer();
}

// ── Налаштування ─────────────────────────────────────────────────────────────
static const char* const SET_N[5] = {"Service", "Model", "Custom model", "API key", "Clear chat"};
static void setItem(int i, int y, bool, void*) {
  const char* v = "";
  char b[24];
  switch (i) {
    case 0: v = aiProviderName(vs.aiProvider); break;
    case 1: v = vs.aiModel; break;
    case 3: if (vs.aiKey[0]) { snprintf(b, sizeof b, "...%s", vs.aiKey + max(0, (int)strlen(vs.aiKey) - 4)); v = b; } else v = vs.aiProvider ? "needed" : "not needed"; break;
  }
  int right = (i == 2 || i == 4) ? 114 : 120;
  if (i == 2 || i == 4) { u8g2.drawLine(117, y + 3, 120, y + 6); u8g2.drawLine(120, y + 6, 117, y + 9); }
  if (*v) right = uiRowValue(y, 12, v, right) - 4;
  uiRowName(y, 12, SET_N[i], right);
}
static int modelIdx() { for (int i = 0; i < aiModelCount(vs.aiProvider); i++) if (!strcmp(vs.aiModel, aiModelName(vs.aiProvider, i))) return i; return -1; }

static void runSettings() {
  if (editing) {
    KbResult r = kbRun();
    if (r == KB_DONE) { strlcpy(editTarget, textBuf, editCap); settingsSave(); uiToast("Saved"); editing = false; }
    else if (r == KB_CANCEL) editing = false;
    return;
  }
  setL.count = 5; setL.top = 13; setL.rowH = 12; setL.visible = 4;
  uiListInput(setL);
  int dir = keyPressed(BTN_RIGHT) ? 1 : keyPressed(BTN_LEFT) ? -1 : 0;
  bool a = keyPressed(BTN_A);
  if (setL.idx == 0 && (a || dir)) {
    vs.aiProvider = (vs.aiProvider + (dir < 0 ? 2 : 1)) % 3;
    strlcpy(vs.aiModel, aiModelName(vs.aiProvider, 0), sizeof vs.aiModel); settingsSave(); audioEvent(SND_KEY);
  } else if (setL.idx == 1 && (a || dir)) {
    int n = aiModelCount(vs.aiProvider), i = modelIdx();
    i = i < 0 ? 0 : (i + (dir < 0 ? n - 1 : 1)) % n;
    strlcpy(vs.aiModel, aiModelName(vs.aiProvider, i), sizeof vs.aiModel); settingsSave(); audioEvent(SND_KEY);
  } else if (setL.idx == 2 && a) { strlcpy(textBuf, vs.aiModel, sizeof textBuf); editTarget = vs.aiModel; editCap = sizeof vs.aiModel; kbOpen("Model id", textBuf, sizeof vs.aiModel, false); editing = true; }
  else if (setL.idx == 3 && a) { strlcpy(textBuf, vs.aiKey, sizeof textBuf); editTarget = vs.aiKey; editCap = sizeof vs.aiKey; kbOpen("API key", textBuf, sizeof vs.aiKey, false); editing = true; }
  else if (setL.idx == 4 && a) { aiClear(); scrollY = scrollTarget = 0; uiToast("Chat cleared"); }
  if (keyPressed(BTN_B)) { settingsOpen = false; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  u8g2.clearBuffer();
  uiHeader("AI settings");
  uiListDraw(setL, setItem);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.sendBuffer();
}

void appAiRun() {
  if (navJustEntered()) { typing = settingsOpen = editing = false; lastCount = -1; }
  if (settingsOpen) { runSettings(); return; }
  if (typing) {
    KbResult r = kbRun();
    if (r == KB_DONE) { typing = false; if (input[0]) { aiAsk(input); input[0] = 0; } }
    else if (r == KB_CANCEL) typing = false;
    return;
  }
  if (keyPressed(BTN_A) && aiState() != AI_BUSY) { input[0] = 0; kbOpen("Message", input, sizeof input, false); typing = true; return; }
  if (keyPressed(BTN_RIGHT)) { settingsOpen = true; setL = UiList(); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  int total = layoutHeight(), maxS = max(0, total - 48);
  if (aiCount() != lastCount || aiState() == AI_BUSY) { if (aiCount() != lastCount && lastCount >= 0 && aiState() == AI_DONE) audioEvent(SND_SUCCESS); lastCount = aiCount(); scrollTarget = maxS; }
  if (keyRepeat(BTN_UP)) scrollTarget = max(0.0f, scrollTarget - 10);
  if (keyRepeat(BTN_DOWN)) scrollTarget = min((float)maxS, scrollTarget + 10);
  animTo(scrollY, scrollTarget, 0.35f);
  drawChat();
}
