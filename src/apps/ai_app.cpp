// GameOS — чат зі ШІ
// ──────────────────────────────────────────────────────────────────────────────
// Чат:     A — написати, ↑/↓ — гортати, → — вибрати асистента, B — назад.
// Вибір:   карусель логотипів (ChatGPT, Gemini, DeepSeek, Llama, Mistral, Qwen, Custom);
//          ←/→ — гортати, A — вибрати, ↓ — ключі й налаштування.
// Ключі:   безкоштовні ключі для Google / Groq / OpenRouter / Mistral, свій сервіс і модель.
#include "../voltix.h"
#include "../system/ai.h"

enum Scr : uint8_t { CHAT, PICK, KEYS };
static Scr scr = CHAT;
static bool typing = false, editing = false;
static char input[200];
static char textBuf[120]; static int editWhat = -1;
static float scrollY = 0, scrollTarget = 0;
static int lastCount = -1;
static UiList keysL;
static int pickIdx = 0; static float pickPos = 0, pickVel = 0; static uint32_t pickT = 0;

// ── Перенесення слів (UTF-8, з запасним шрифтом) ─────────────────────────────
static int wrap(const char* s, int maxW, void (*cb)(const char*, int, void*), void* ctx) {
  char line[110]; int lines = 0; line[0] = 0;
  const char* p = s;
  while (*p) {
    const char* w = p; while (*p && *p != ' ' && *p != '\n') p++;
    char word[70]; int wl = min((int)(p - w), 69); memcpy(word, w, wl); word[wl] = 0;
    // дуже довге слово (посилання) — ріжемо по ширині
    while (uiUTF8Width(word) > maxW && wl > 1) {
      int cut = wl; char part[70];
      do { cut--; while (cut > 0 && (word[cut] & 0xC0) == 0x80) cut--; memcpy(part, word, cut); part[cut] = 0; } while (cut > 1 && uiUTF8Width(part) > maxW);
      if (line[0]) { if (cb) cb(line, lines, ctx); lines++; line[0] = 0; }
      if (cb) cb(part, lines, ctx); lines++;
      memmove(word, word + cut, wl - cut + 1); wl -= cut;
    }
    char trial[190]; snprintf(trial, sizeof trial, line[0] ? "%s %s" : "%s%s", line, word);
    if (line[0] && uiUTF8Width(trial) > maxW) { if (cb) cb(line, lines, ctx); lines++; strlcpy(line, word, sizeof line); }
    else strlcpy(line, trial, sizeof line);
    if (*p == '\n') { if (cb) cb(line, lines, ctx); lines++; line[0] = 0; }
    if (*p) p++;
  }
  if (line[0]) { if (cb) cb(line, lines, ctx); lines++; }
  return max(lines, 1);
}
struct DrawCtx { int x, y, lh; };
static void drawLine(const char* l, int i, void* c) {
  DrawCtx* d = (DrawCtx*)c; int y = d->y + i * d->lh;
  if (y > 13 && y < 74) uiDrawUTF8(d->x, y, l);
}

// Логотип 16×16 у будь-якому масштабі (найближчий сусід) — для каруселі
static void logo(const uint8_t* b, int cx, int cy, int sz) {
  int ox = cx - sz / 2, oy = cy - sz / 2;
  for (int y = 0; y < sz; y++) for (int x = 0; x < sz; x++) {
    int sx = x * 16 / sz, sy = y * 16 / sz;
    if (b[sy * 2 + sx / 8] >> (sx & 7) & 1) u8g2.drawPixel(ox + x, oy + y);
  }
}

// ═══════════════════════════ Чат ════════════════════════════════════════════
static const int LH = 10, BW = 100, TEXTW = BW - 8;
static int layoutHeight() {
  u8g2.setFont(UI_FONT);
  int h = 0;
  for (int i = 0; i < aiCount(); i++) h += wrap(aiMsg(i).text.c_str(), TEXTW, nullptr, nullptr) * LH + 8;
  if (aiState() == AI_BUSY) h += 16;
  return h;
}

static void drawChat() {
  const AiBot& bot = aiBot(vs.aiBot);
  u8g2.clearBuffer();
  uiHeader(bot.name);
  u8g2.setFont(UI_FONT);
  uint32_t now = millis();
  if (!aiCount() && aiState() != AI_BUSY) {
    // порожній чат: логотип у рамці «дихає», підказки
    int bob = (int)roundf(sinf(now / 400.0f) * 1.5f);
    u8g2.drawRFrame(50, 14 + bob, 28, 24, 6);
    logo(bot.logo, 64, 26 + bob, 16);
    uiCenterStr(48, "Ask me anything");
    u8g2.setFont(u8g2_font_4x6_tf);
    uiCenterStr(56, bot.by);
    uiCenterStr(63, aiHasKey(bot.prov) ? "A: write   >: assistants" : "needs a key: > then Keys");
    u8g2.sendBuffer(); return;
  }
  u8g2.setClipWindow(0, 12, 128, 64);
  int y = 14 - (int)roundf(scrollY);
  for (int i = 0; i < aiCount(); i++) {
    const AiMsg& m = aiMsg(i);
    int lines = wrap(m.text.c_str(), TEXTW, nullptr, nullptr);
    int h = lines * LH + 4;
    int w = lines == 1 ? min(BW, uiUTF8Width(m.text.c_str()) + 9) : BW;
    // поява: бульбашка виїжджає збоку
    float a = easeOutCubic(min(1.0f, (now - m.t) / 260.0f));
    int slide = (int)roundf((1 - a) * 30);
    int x = m.me ? 125 - w + slide : 2 - slide;
    if (y + h > 12 && y < 64 && x >= 0 && x + w <= 128) {
      if (m.me) { u8g2.drawRBox(x, y, w, h, 4); u8g2.setDrawColor(0); }    // мої — заповнені, справа
      else u8g2.drawRFrame(x, y, w, h, 4);                                  // відповідь — рамка, зліва
      DrawCtx c = {x + 4, y + 10, LH};
      wrap(m.text.c_str(), TEXTW, drawLine, &c);
      u8g2.setDrawColor(1);
    }
    y += h + 4;
  }
  if (aiState() == AI_BUSY && y < 64) {                                   // «друкує…» — точки підстрибують
    u8g2.drawRFrame(2, y, 28, 12, 4);
    for (int k = 0; k < 3; k++) { int ph = (int)((now / 120 + k * 3) % 9); u8g2.drawDisc(10 + k * 6, y + 6 - (ph < 3 ? 1 : 0), 1); }
  }
  u8g2.setMaxClipWindow();
  if (aiState() == AI_ERROR) {
    u8g2.setDrawColor(0); u8g2.drawBox(0, 53, 128, 11); u8g2.setDrawColor(1);
    u8g2.drawRFrame(0, 53, 128, 11, 3);
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(61, aiError());
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Вибір асистента ════════════════════════════════
static void drawPick() {
  springTo(pickPos, pickVel, (float)pickIdx, 220, 22);
  int n = aiBotCount();
  u8g2.clearBuffer();
  uiHeader("Assistants");
  for (int pass = 0; pass < 2; pass++)
    for (int k = -2; k <= 2; k++) {
      int i = (int)roundf(pickPos) + k; float off = i - pickPos;
      if (i < 0 || i >= n || fabsf(off) > 1.6f) continue;
      bool center = fabsf(off) < 0.5f;
      if ((pass == 0) == center) continue;
      int cx = 64 + (int)roundf(off * 42), cy = 31 + (int)(fabsf(off) * 2);
      int sz = center ? 32 : 16;
      if (cx - sz / 2 - 3 < 0 || cx + sz / 2 + 3 > 127) continue;
      u8g2.setDrawColor(0); u8g2.drawBox(cx - sz / 2 - 3, cy - sz / 2 - 3, sz + 6, sz + 6); u8g2.setDrawColor(1);
      if (center) {
        u8g2.drawRFrame(cx - 19, cy - 18, 38, 36, 5);                                // рамка y 13..48
        if (i == vs.aiBot) u8g2.drawRFrame(cx - 21, cy - 20, 42, 40, 6);             // поточний — подвійна
      }
      logo(aiBot(i).logo, cx, cy, sz);
    }
  const AiBot& b = aiBot(pickIdx);
  // назва виїжджає знизу, як підпис у головному меню
  float lt = easeOutCubic(min(1.0f, (millis() - pickT) / 220.0f));
  u8g2.setClipWindow(0, 52, 128, 64);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(64 - uiUTF8Width(b.name) / 2, 61 + (int)roundf((1 - lt) * 8), b.name);
  u8g2.setMaxClipWindow();
  u8g2.setFont(u8g2_font_4x6_tf);
  bool ok = aiHasKey(b.prov);
  const char* st = ok ? (pickIdx == vs.aiBot ? "in use" : "ready") : "key";
  u8g2.drawStr(126 - u8g2.getStrWidth(st), 61, st);
  if (!ok) { int lx = 118 - u8g2.getStrWidth(st); u8g2.drawFrame(lx, 57, 6, 5); u8g2.drawFrame(lx + 1, 54, 4, 4); }   // замочок
  u8g2.drawStr(2, 61, "v keys");
  u8g2.sendBuffer();
}

static void runPick() {
  int n = aiBotCount();
  if (keyRepeat(BTN_RIGHT) && pickIdx < n - 1) { pickIdx++; pickT = millis(); audioEvent(SND_NAV); }
  if (keyRepeat(BTN_LEFT) && pickIdx > 0) { pickIdx--; pickT = millis(); audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) {
    vs.aiBot = pickIdx; settingsSave(); audioEvent(SND_SELECT);
    if (!aiHasKey(aiBot(pickIdx).prov) || !aiBot(pickIdx).model[0]) { scr = KEYS; keysL = UiList(); u8g2.startTransition(1); return; }
    char t[32]; snprintf(t, sizeof t, "%s selected", aiBot(pickIdx).name); uiToast(t);
    scr = CHAT; u8g2.startTransition(-1); return;
  }
  if (keyPressed(BTN_DOWN)) { scr = KEYS; keysL = UiList(); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_UP)) { scr = CHAT; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  drawPick();
}

// ═══════════════════════════ Ключі й налаштування ═══════════════════════════
// рядки: 4 сервіси з ключами, свій сервіс, своя модель, очистити чат
static const AiProv KEY_P[4] = {AP_GOOGLE, AP_GROQ, AP_OPENROUTER, AP_MISTRAL};
static void keysItem(int i, int y, bool, void*) {
  const char* name; const char* v; char b[24];
  if (i < 4) {
    name = aiProvName(KEY_P[i]);
    String k = aiGetKey(KEY_P[i]);
    if (k.length()) { snprintf(b, sizeof b, "..%s", k.c_str() + max(0, (int)k.length() - 4)); v = b; } else v = "no key";
  } else if (i == 4) { name = "Service"; v = aiProvName((AiProv)vs.aiProvider); }
  else if (i == 5) { name = "Model"; v = vs.aiModel; }
  else { name = "Clear chat"; v = ""; }
  int right = 120;
  if (i != 4) { u8g2.drawLine(117, y + 3, 120, y + 6); u8g2.drawLine(120, y + 6, 117, y + 9); right = 113; }
  if (*v) right = uiRowValue(y, 12, v, right) - 4;
  uiRowName(y, 12, name, right);
}

static void runKeys() {
  if (editing) {
    KbResult r = kbRun();
    if (r == KB_DONE) {
      if (editWhat < 4) aiSetKey(KEY_P[editWhat], textBuf);
      else if (editWhat == 5) { strlcpy(vs.aiModel, textBuf, sizeof vs.aiModel); settingsSave(); }
      uiToast("Saved"); editing = false;
    } else if (r == KB_CANCEL) editing = false;
    return;
  }
  keysL.count = 7; keysL.top = 13; keysL.rowH = 12; keysL.visible = 3;
  uiListInput(keysL);
  int i = keysL.idx;
  bool a = keyPressed(BTN_A);
  if (i == 4 && (a || keyPressed(BTN_RIGHT) || keyPressed(BTN_LEFT))) { vs.aiProvider = (vs.aiProvider + (keyPressed(BTN_LEFT) ? AP_COUNT - 1 : 1)) % AP_COUNT; settingsSave(); audioEvent(SND_KEY); }
  else if (a && i < 4) { String k = aiGetKey(KEY_P[i]); strlcpy(textBuf, k.c_str(), sizeof textBuf); editWhat = i; kbOpen(aiProvName(KEY_P[i]), textBuf, sizeof textBuf, false); editing = true; return; }
  else if (a && i == 5) { strlcpy(textBuf, vs.aiModel, sizeof textBuf); editWhat = 5; kbOpen("Model id", textBuf, sizeof vs.aiModel, false); editing = true; return; }
  else if (a && i == 6) { aiClear(); scrollY = scrollTarget = 0; uiToast("Chat cleared"); }
  if (keyPressed(BTN_B)) { scr = PICK; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  u8g2.clearBuffer();
  uiHeader("Keys & settings");
  uiListDraw(keysL, keysItem);
  // підказка внизу: де взяти ключ для вибраного сервісу
  u8g2.drawHLine(0, 51, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* hint = i < 4 ? aiProvKeyHint(KEY_P[i]) : i == 4 ? "for Custom assistant: </>" : i == 5 ? "model id for Custom assistant" : "delete all messages";
  char b[48]; snprintf(b, sizeof b, i < 4 ? "free key: %s" : "%s", hint);
  uiCenterStr(60, b);
  u8g2.sendBuffer();
}

// ═══════════════════════════ Вхід ═══════════════════════════════════════════
void appAiRun() {
  if (navJustEntered()) { typing = editing = false; scr = CHAT; lastCount = -1; pickIdx = vs.aiBot; pickPos = pickIdx; }
  if (scr == PICK) { runPick(); return; }
  if (scr == KEYS) { runKeys(); return; }
  if (typing) {
    KbResult r = kbRun();
    if (r == KB_DONE) { typing = false; if (input[0]) { aiAsk(input); input[0] = 0; } }
    else if (r == KB_CANCEL) typing = false;
    return;
  }
  if (keyPressed(BTN_A) && aiState() != AI_BUSY) { input[0] = 0; kbOpen("Message", input, sizeof input, false); typing = true; return; }
  if (keyPressed(BTN_RIGHT)) { scr = PICK; pickIdx = vs.aiBot; pickPos = pickIdx; pickT = millis(); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  int total = layoutHeight(), maxS = max(0, total - 50);
  if (aiCount() != lastCount) {
    if (lastCount >= 0 && aiCount() > lastCount && !aiMsg(aiCount() - 1).me) audioEvent(SND_SUCCESS);
    lastCount = aiCount(); scrollTarget = maxS;
  }
  if (aiState() == AI_BUSY) scrollTarget = maxS;
  if (keyRepeat(BTN_UP)) scrollTarget = max(0.0f, scrollTarget - 12);
  if (keyRepeat(BTN_DOWN)) scrollTarget = min((float)maxS, scrollTarget + 12);
  animTo(scrollY, scrollTarget, 0.35f);
  drawChat();
}
