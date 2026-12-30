// GameOS — список інструментів: ІЧ (ir_app), диктофон (recorder_app), залізо (hw_tools), тест кнопок
#include "../voltix.h"

void appIrOpen(int m);
bool appIrRun();
void recorderOpen();
bool recorderRun();
void recorderStop();

enum Kind : uint8_t { K_IR, K_HW, K_KEYS, K_REC };
struct Tool { const char* name; const uint8_t* icon; const char* hint; Kind kind; int arg; };
static const Tool TOOLS[] = {
  {"IR remotes", ICON_REMOTE, "Flipper .ir", K_IR, 0},
  {"IR learn", ICON_REMOTE, "copy a remote", K_IR, 1},
  {"IR receiver", ICON_REMOTE, "decode signals", K_IR, 2},
  {"TV-B-Gone", ICON_DISPLAY, "turn off TVs", K_HW, TOOL_TV},
  {"RGB LED", ICON_LED, "22 effects", K_HW, TOOL_LED},
  {"LED strip", ICON_LED, "WS2812, 16 effects", K_HW, TOOL_STRIP},
  {"Servo", ICON_SERVO, "0-180 deg", K_HW, TOOL_SERVO},
  {"GPIO", ICON_CHIP, "in, out, PWM, volts", K_HW, TOOL_GPIO},
  {"Wi-Fi air", ICON_RADIO, "channels, free one", K_HW, TOOL_AIR},
  {"Recorder", ICON_MIC, "mic, play wav", K_REC, 0},
  {"Melodies", ICON_MUSIC, "buzzer songs", K_HW, TOOL_MELODY},
  {"Button test", ICON_KEYBOARD, "check keys", K_KEYS, 0},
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
  if (navJustEntered()) { running = -1; hwToolStop(); tl.cur = tl.idx; }
  if (running >= 0) {
    const Tool& t = TOOLS[running];
    bool alive = t.kind == K_IR ? appIrRun() : t.kind == K_REC ? recorderRun() : hwToolRun();
    if (!alive) { running = -1; keyConsumeAll(); u8g2.startTransition(-1); }
    return;
  }
  tl.count = N; tl.top = 12; tl.rowH = 17; tl.visible = 3;
  uiListInput(tl);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    const Tool& t = TOOLS[tl.idx];
    audioEvent(SND_SELECT);
    if (t.kind == K_KEYS) { bootButtonTest(); return; }
    running = tl.idx;
    if (t.kind == K_IR) appIrOpen(t.arg); else if (t.kind == K_REC) recorderOpen(); else hwToolStart(t.arg);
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
// loop() кличе, коли інструмент закрили не кнопкою, а ззовні: звільнити піни, звук, файл
void toolsLeave() {
  if (running >= 0 && TOOLS[running].kind == K_REC) recorderStop();
  hwToolStop(); running = -1;
}
void toolsReset() { hwToolStop(); tl = UiList(); running = -1; }
