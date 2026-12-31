// Voltix — навігація між режимами і анімація переходів
#include "../voltix.h"

static GameMode prevMode = MODE_MENU;
static bool entered = false;                  // до першого loop() (BIOS, меню відновлення) — теж false: інакше списки щокадру починали з'являтись заново і лишались порожні
static GameMode backStack[8];
static int backTop = 0;
static int8_t slide = 0, way = 0;                 // way — куди йшли: на одному рівні вихід теж виїжджає назад, як усюди
void navSlide(int8_t d) { slide = d; }      // наступний перехід — вертикальний: 2 — новий екран знизу, -2 — згори

GameMode navParent(GameMode m) {
  switch (m) {
    case MODE_MENU: return MODE_MENU;
    case MODE_GAMES: case MODE_SETTINGS: case MODE_OTHER: case MODE_WIFI: return MODE_MENU;
    case MODE_SNAKE: case MODE_PONG: case MODE_SPACE: case MODE_ARKANOID:
    case MODE_FLAPPY: case MODE_ARDUBOY: case MODE_TANKS: case MODE_BUNKER: case MODE_SHAHED: case MODE_MARBLE: case MODE_FISHING: case MODE_PARKOUR: case MODE_NATIVE: case MODE_MYGAMES: return MODE_GAMES;
    case MODE_FILES_VIEW: return MODE_FILES;
    default: return MODE_OTHER;
  }
}

static int navDepth(GameMode m) {
  int d = 0;
  while (m != MODE_MENU && d < 6) { m = navParent(m); d++; }
  return d;
}

void navGo(GameMode m) {
  if (m == currentMode) return;
  if (backTop < 8) backStack[backTop++] = currentMode;
  if (m != currentMode) audioHold(0);
  currentMode = m; way = 1;
}

void navBack() {
  GameMode to = backTop > 0 ? backStack[--backTop] : navParent(currentMode);
  if (to != currentMode) { audioHold(0); way = -1; }
  currentMode = to;
}

bool navJustEntered() { return entered; }
bool navSettled() { return currentMode == prevMode; }

// Викликається на початку кожного loop(): помічає вхід у новий режим і запускає перехід
void navUpdate() {
  entered = false;
  if (currentMode == prevMode) { way = 0; return; }
  int dOld = navDepth(prevMode), dNew = navDepth(currentMode);
  int8_t dir = dNew > dOld ? 1 : dNew < dOld ? -1 : 0;
  // між пунктами одного рівня (із застосунку в застосунок) — куди йшли: далі чи назад
  if (slide) u8g2.startTransition(slide, 320); else u8g2.startTransition(dir ? dir : way);
  slide = way = 0;
  if (prevMode == MODE_ARDUBOY) { extern bool invertColors; u8g2.setInvert(invertColors); }     // гра могла лишити екран інвертованим
  uiMenuCancel();    // меню попереднього екрана на новому не доїжджає
  // стек «назад» синхронізуємо зі старим кодом, який змінює currentMode напряму
  if (dir < 0) { while (backTop > 0 && navDepth(backStack[backTop - 1]) >= dOld) backTop--; }
  if (currentMode == MODE_MENU) backTop = 0;
  { extern void viewerStop(); viewerStop(); }      // відкрита картинка, відео чи мелодія лишилась позаду
  prevMode = currentMode;
  entered = true;
  keyConsumeAll();   // кнопка, якою зайшли, не повинна спрацювати вдруге на новому екрані
}
