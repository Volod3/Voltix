// Voltix — інструменти
// Новий ІЧ (пульти, навчання, приймач) + перевірені старі інструменти, які
// запускаються як є: ТВ-вимикач, LED, стрічка, серво, GPIO, nRF24, мелодії.
#include "../voltix.h"

void appIrOpen(int m);
bool appIrRun();
void recorderOpen();
bool recorderRun();

struct Tool { const char* name; const uint8_t* icon; const char* hint; int kind; int arg; };
// kind: 0 — новий ІЧ (arg = режим), 1 — старий інструмент (arg = ToolMode), 2 — тест кнопок, 3 — диктофон
static const Tool TOOLS[] = {
  {"IR remotes", ICON_REMOTE, "Flipper .ir", 0, 0},
  {"IR learn", ICON_REMOTE, "copy a remote", 0, 1},
  {"IR receiver", ICON_REMOTE, "decode signals", 0, 2},
  {"TV-B-Gone", ICON_DISPLAY, "turn off TVs", 1, TOOL_TV_KILLER},
  {"RGB LED", ICON_LED, "effects", 1, TOOL_LED},
  {"LED strip", ICON_LED, "WS2812 on D2", 1, TOOL_LED2},
  {"Servo", ICON_SERVO, "0-180 deg", 1, TOOL_SERVO},
  {"GPIO", ICON_CHIP, "pin on/off", 1, TOOL_GPIO16},
  {"2.4 GHz scan", ICON_RADIO, "nRF24 spectrum", 1, TOOL_NRF24_SPECTRUM},
  {"Recorder", ICON_MIC, "mic, play wav", 3, 0},
  {"Melodies", ICON_MUSIC, "buzzer songs", 1, TOOL_BUZZER},
  {"Button test", ICON_KEYBOARD, "check keys", 2, 0},
};
static const int N = sizeof(TOOLS) / sizeof(TOOLS[0]);

static UiList tl;
static int running = -1;              // який інструмент відкрито

static void item(int i, int y, bool, void*) {
  // як у «Налаштуваннях»: значок, назва і дрібна підказка під нею
  u8g2.drawXBM(4, y + 1, 16, 16, TOOLS[i].icon);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(26, y + 9, TOOLS[i].name);
  u8g2.setFont(u8g2_font_4x6_tf);
  uiTextFit(26, y + 16, TOOLS[i].hint, 92);
}

void appToolsRun() {
  if (navJustEntered()) { running = -1; toolMode = TOOL_MENU; tl.cur = tl.idx; }
  if (running >= 0) {
    const Tool& t = TOOLS[running];
    bool alive = t.kind == 0 ? appIrRun() : t.kind == 3 ? recorderRun() : legacyToolRun();
    if (currentMode != MODE_TOOLS) return;          // старий інструмент сам вийшов у меню
    if (!alive) { running = -1; toolMode = TOOL_MENU; keyConsumeAll(); u8g2.startTransition(-1); }
    return;
  }
  tl.count = N; tl.top = 12; tl.rowH = 17; tl.visible = 3;
  uiListInput(tl);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    const Tool& t = TOOLS[tl.idx];
    audioEvent(SND_SELECT);
    if (t.kind == 2) { bootButtonTest(); return; }
    running = tl.idx;
    if (t.kind == 0) appIrOpen(t.arg); else if (t.kind == 3) recorderOpen(); else legacyToolStart(t.arg);
    keyConsumeAll();
    u8g2.startTransition(1);
    return;
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer();
  uiHeader("Tools", ICON_TOOLS);
  uiListDraw(tl, item);
  u8g2.sendBuffer();
}
void toolsReset() { tl = UiList(); running = -1; }
