// GameOS — список інструментів: ІЧ (ir_app), диктофон (recorder_app), залізо (hw_tools), тест кнопок
#include "../voltix.h"

void appIrOpen(int m);
bool appIrRun();
void recorderOpen();
bool recorderRun();
void recorderStop();
void modOpen(int m); bool modRun(); void modStop();            // modules_app: лише Ultra
#if !defined(BOARD_ULTRA)
void modOpen(int) {} bool modRun() { return false; } void modStop() {}
#endif

enum Kind : uint8_t { K_IR, K_HW, K_KEYS, K_REC, K_MOD };
struct Tool { const char* name; const uint8_t* icon; const char* hint; Kind kind; int arg; };
static const Tool TOOLS[] = {
#if defined(BOARD_ULTRA)
  {"Modules", ICON_PLUG, "what is attached", K_MOD, 0},
#endif
  {"IR remotes", ICON_REMOTE, "Flipper .ir", K_IR, 0},
  {"IR learn", ICON_REMOTE, "copy a remote", K_IR, 1},
  {"IR receiver", ICON_REMOTE, "decode signals", K_IR, 2},
  {"TV-B-Gone", ICON_DISPLAY, "turn off TVs", K_HW, TOOL_TV},
  {"RGB LED", ICON_LED, "22 effects", K_HW, TOOL_LED},
  {"LED strip", ICON_LED, "WS2812, 16 effects", K_HW, TOOL_STRIP},
  {"Servo", ICON_SERVO, "0-180 deg", K_HW, TOOL_SERVO},
  {"GPIO", ICON_CHIP, "in, out, PWM, volts", K_HW, TOOL_GPIO},
  {"Wi-Fi air", ICON_RADIO, "channels, free one", K_HW, TOOL_AIR},
#if defined(BOARD_ULTRA)
  {"NFC tags", ICON_NFC, "read, write rickroll", K_MOD, 3},
  {"Radio air", ICON_RADIO, "nRF24, CC1101 spectrum", K_MOD, 2},
  {"Level", ICON_SERVO, "gyroscope", K_MOD, 1},
#endif
  {"Recorder", ICON_MIC, "mic, play wav", K_REC, 0},
  {"Melodies", ICON_MUSIC, "buzzer songs", K_HW, TOOL_MELODY},
  {"Button test", ICON_KEYBOARD, "check keys", K_KEYS, 0},
};
static const int N = sizeof(TOOLS) / sizeof(TOOLS[0]);

static UiList tl;
static int running = -1;              // який інструмент відкрито

static void item(int i, int y, bool sel, void*) {
  // як у «Налаштуваннях»: значок, назва і дрібна підказка під нею
  uiIconLive(4, y, TOOLS[i].icon, sel);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(26, y + 8, TOOLS[i].name);
  u8g2.setFont(u8g2_font_4x6_tf);
  uiTextFit(26, y + 15, TOOLS[i].hint, 92);
}

void appToolsRun() {
  if (navJustEntered()) { running = -1; hwToolStop(); modStop(); tl.cur = tl.idx; }
  if (running >= 0) {
    const Tool& t = TOOLS[running];
    bool alive = t.kind == K_IR ? appIrRun() : t.kind == K_REC ? recorderRun() : t.kind == K_MOD ? modRun() : hwToolRun();
    if (!alive) { running = -1; keyConsumeAll(); u8g2.startTransition(-1); }
    return;
  }
  tl.count = N; tl.top = 13; tl.rowH = 17; tl.visible = 3; tl.two = true;
  uiListInput(tl);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    const Tool& t = TOOLS[tl.idx];
    audioEvent(SND_SELECT);
    if (t.kind == K_KEYS) { bootButtonTest(); return; }
    running = tl.idx;
    if (t.kind == K_IR) appIrOpen(t.arg); else if (t.kind == K_REC) recorderOpen(); else if (t.kind == K_MOD) modOpen(t.arg); else hwToolStart(t.arg);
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
  hwToolStop(); modStop(); running = -1;
}
void toolsReset() { hwToolStop(); modStop(); tl = UiList(); running = -1; }
