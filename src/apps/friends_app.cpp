// Voltix — Friends: розмови й обмін іграми, програмами, картинками між двома приставками без інтернету
// ──────────────────────────────────────────────────────────────────────────────
// Список людей поруч → розмова (A — написати, → — меню) → надіслати файл. Усе спілкування — system/link.cpp.
#include "../voltix.h"
#include "../system/link.h"
#include "../system/net.h"
#include "../system/now.h"
#include "../system/board.h"

enum Scr : uint8_t { S_LIST, S_CHAT, S_WHAT, S_PICK, S_NAME, S_TYPE };
static Scr scr = S_LIST; static UiList pl, wl, fl; static uint8_t who[6]; static char text[181], nameB[17], sendPath[FS_PATH] = "";      // sendPath — що надіслати (прийшли з Files чи My games)
static float scrollY = 0, scrollT = 0, moveP = 0; static uint32_t gen = 0, askedT = 0;
static LinkPeer* cur() { return linkFind(who); }
static void go(Scr s, int dir) { scr = s; keyConsumeAll(); u8g2.startTransition(dir); audioEvent(dir > 0 ? SND_SELECT : SND_BACK); }
void friendsSend(const char* path) { strlcpy(sendPath, path, sizeof sendPath); scr = S_LIST; navGo(MODE_FRIENDS); }
static const char* baseName(const char* p) { const char* b = strrchr(p, '/'); return b ? b + 1 : p; }
static void kb(uint32_t n, char* o, size_t c) { if (n < 10240) snprintf(o, c, "%u.%u KB", (unsigned)(n / 1024), (unsigned)(n % 1024 * 10 / 1024)); else snprintf(o, c, "%u KB", (unsigned)(n / 1024)); }

// ── Маленька приставка: малюнок для пошуку й передачі ────────────────────────
static void console(int x, int y, bool ultra, bool happy) {
  u8g2.setDrawColor(0); u8g2.drawBox(x, y, 23, 16); u8g2.setDrawColor(1); u8g2.drawRFrame(x, y, 23, 16, 3); u8g2.drawFrame(x + 6, y + 3, 11, 8); if (ultra) u8g2.drawHLine(x + 5, y + 13, 13);
  u8g2.drawPixel(x + 3, y + 6); u8g2.drawPixel(x + 2, y + 7); u8g2.drawPixel(x + 4, y + 7); u8g2.drawPixel(x + 3, y + 8); u8g2.drawBox(x + 19, y + 6, 2, 2);
  if (happy) { u8g2.drawVLine(x + 9, y + 5, 2); u8g2.drawVLine(x + 13, y + 5, 2); u8g2.drawPixel(x + 9, y + 8); u8g2.drawHLine(x + 10, y + 9, 3); u8g2.drawPixel(x + 13, y + 8); } else if (millis() / 150 % 3) u8g2.drawHLine(x + 9, y + 7, 5);
}
static void radar() {                                       // нікого: приставка шукає, хвилі розходяться
  const uint32_t t = millis(); const int cx = 64, cy = 27;
  for (int k = 0; k < 3; k++) { const float r = fmodf(t / 28.0f + k * 22, 66); if (r > 13) for (int a = 0; a < 40; a++) { const float an = a * .157f; const int x = cx + (int)lroundf(r * cosf(an)), y = cy + (int)lroundf(r * .55f * sinf(an)); if (y > 12 && y < 45 && (r < 45 || a & 1)) u8g2.drawPixel(x, y); } }
  console(cx - 11, cy - 8 + (int)lroundf(sinf(t / 420.0f)), HAS_PSRAM, false); u8g2.setFont(UI_FONT);
  static const char* const A[] = {"Open Friends on the other", "Other, then Friends", "Keep them close"}; uiCenterFit(64, 54, A[t / 3000 % 3], 126);
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(63, t - askedT > 9000 && netState() == NET_CONNECTED ? "same Wi-Fi, or off on one" : ">: menu   B: back");
}

// ── Список ───────────────────────────────────────────────────────────────────
static int order[8], nOrder = 0;
static void sortPeers() { nOrder = min(linkCount(), 8); for (int i = 0; i < nOrder; i++) order[i] = i; auto rank = [](int i) { const LinkPeer& p = *linkPeer(i); return p.asks ? 0 : p.friendly && linkOnline(p) ? 1 : p.friendly ? 2 : 3; }; for (int i = 1; i < nOrder; i++) for (int k = i; k && rank(order[k]) < rank(order[k - 1]); k--) { const int t = order[k]; order[k] = order[k - 1]; order[k - 1] = t; } }
static void peerRow(int i, int y, bool sel, void*) {
  const LinkPeer* p = linkPeer(order[i]); if (!p) return; const bool on = linkOnline(*p); uiIconLive(4, y, ICON_EMU, sel); u8g2.setFont(UI_FONT); char b[24]; const char* st;
  if (p->asks) st = "wants to be friends"; else if (!p->friendly) st = "new: A to add"; else if (p->unread) { snprintf(b, sizeof b, "%u new", p->unread); st = b; } else st = on ? "here" : "away";
  uiTextFit(26, y + 8, p->name, 82); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(26, y + 15, st);
  if (on) { u8g2.drawDisc(114, y + 8, 2); const int r = 3 + millis() / 110 % 5; if (r < 7) u8g2.drawCircle(114, y + 8, r); } else u8g2.drawCircle(114, y + 8, 2);
  if (p->unread && millis() / 300 % 2) u8g2.drawXBM(92, y, 16, 16, ICON_CHAT);
}
static void offerTo(LinkPeer& p, const char* path) { const char* why = linkOffer(p, path); if (why) { uiToast(why, ICON_CHAT, 2200); audioEvent(SND_ERROR); } else audioEvent(SND_SHUTTER); }
static void runListScr() {
  sortPeers(); pl.count = nOrder; pl.top = 13; pl.rowH = 17; pl.visible = 3; pl.two = true; if (pl.idx >= nOrder) pl.idx = max(0, nOrder - 1);
  static UiMenuItem mi[4]; static uint8_t act[4]; static int nm = 0;
  if (!uiMenuActive()) {
    if (nOrder) uiListInput(pl); LinkPeer* p = nOrder ? linkPeer(order[pl.idx]) : nullptr;
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { if (sendPath[0]) { sendPath[0] = 0; } audioEvent(SND_BACK); navBack(); return; }
    if (keyPressed(BTN_RIGHT)) { nm = 0; auto add = [&](const char* n, uint8_t a) { mi[nm] = {n, nullptr}; act[nm++] = a; }; add("My name", 0); if (p && p->friendly) { add("Clear chat", 1); add("Remove", 2); } uiMenuOpen(); }
    else if (keyPressed(BTN_A) && p) {
      memcpy(who, p->mac, 6);
      if (p->asks) { linkReply(*p, true); return; }
      if (!p->friendly) { linkBefriend(*p); uiToast("Asked. Say Yes there", ICON_FRIENDS, 2200); audioEvent(SND_SELECT); return; }
      if (sendPath[0]) { char s[FS_PATH]; strcpy(s, sendPath); sendPath[0] = 0; offerTo(*p, s); return; }
      linkChat(p); gen = linkGen - 1; scrollT = scrollY = 1e6f; go(S_CHAT, 1); return;
    }
  }
  u8g2.clearBuffer(); char h[40]; if (sendPath[0]) snprintf(h, sizeof h, "Send to:"); else strcpy(h, "Friends"); uiHeader(h);
  if (nOrder) uiListDraw(pl, peerRow); else radar();
  if (uiMenuActive()) {
    const int r = uiMenuRun(mi, nm); if (r >= 0) { uiMenuClose(); LinkPeer* p = nOrder ? linkPeer(order[pl.idx]) : nullptr;
      if (act[r] == 0) { strlcpy(nameB, linkName(), sizeof nameB); kbOpen("Name of this console", nameB, sizeof nameB); scr = S_NAME; keyConsumeAll(); return; }
      if (act[r] == 1 && p && uiConfirm("Clear chat", p->name, "Forget all messages?")) linkClear(*p);
      if (act[r] == 2 && p && uiConfirm("Remove friend", p->name, "and the whole chat?")) linkForget(*p); }
  }
  u8g2.sendBuffer();
}

// ── Розмова ──────────────────────────────────────────────────────────────────
static const int BW = 98;
static int bubbleH(const LinkMsg& m, int* w = nullptr) { int fw = 0; u8g2.setFont(UI_FONT); const int n = uiWrapCount(m.s, BW - 8, &fw); if (w) *w = n > 1 ? BW : max(14, fw + 8); return n * 10 + 5; }
static void drawChat(LinkPeer& p, float dt) {
  int total = 0; for (int i = 0; i < linkMsgs(); i++) total += bubbleH(linkMsg(i)) + 3; const int top = 13, vis = 51; const float mx = max(0, total - vis);
  if (gen != linkGen) { gen = linkGen; scrollT = mx; } scrollT = constrain(scrollT, 0.0f, mx); if (scrollY > mx + 40) scrollY = mx; animTo(scrollY, scrollT, 0.3f);
  if (!linkMsgs()) { console(24, 24, HAS_PSRAM, true); console(81, 24, p.ultra, true); const int x = 50 + millis() / 40 % 28; u8g2.drawBox(x, 31, 3, 2); u8g2.setFont(UI_FONT); uiCenterStr(54, "A: say hello"); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(63, ">: send a game, wave"); return; }
  u8g2.setClipWindow(0, top - 1, 128, 64); int y = top - (int)lroundf(scrollY) + max(0, vis - total);
  for (int i = 0; i < linkMsgs(); i++) {
    const LinkMsg& m = linkMsg(i); int w; const int h = bubbleH(m, &w); const bool mine = m.t != '<';
    if (y + h > top && y < 64) {
      const int x = mine ? 122 - w : 2; if (mine) { u8g2.drawRBox(x, y, w, h, 3); u8g2.setDrawColor(0); } else u8g2.drawRFrame(x, y, w, h, 3);
      u8g2.setFont(UI_FONT); uiDrawWrapped(x + 4, y + 10, BW - 8, 10, m.s, max(top, y), min(64, y + h)); u8g2.setDrawColor(1);
      const int sx = 124, sy = y + h - 4; if (m.t == '>') { u8g2.drawLine(sx - 1, sy, sx, sy + 1); u8g2.drawLine(sx, sy + 1, sx + 3, sy - 2); } else if (m.t == '~') { const int k = millis() / 160 % 4; u8g2.drawPixel(sx + (k == 1 || k == 2 ? 2 : 0), sy + (k > 1 ? 2 : 0)); } else if (m.t == '!') { u8g2.drawVLine(sx + 1, sy - 5, 5); u8g2.drawPixel(sx + 1, sy + 1); }
    }
    y += h + 3;
  }
  u8g2.setMaxClipWindow(); (void)dt;
}
static void typeOpen() { text[0] = 0; kbOpen("Message", text, sizeof text, KB_SMART); scr = S_TYPE; keyConsumeAll(); }
static void runChat() {
  LinkPeer* p = cur(); if (!p || !p->friendly) { linkChat(nullptr); go(S_LIST, -1); return; } static const UiMenuItem MI[] = {{"Write", nullptr}, {"Send", nullptr}, {"Wave", nullptr}, {"Clear chat", nullptr}};
  if (!uiMenuActive()) {
    if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { linkChat(nullptr); go(S_LIST, -1); return; }
    if (keyRepeat(BTN_UP)) scrollT -= 20; if (keyRepeat(BTN_DOWN)) scrollT += 20; if (keyPressed(BTN_A)) { typeOpen(); return; } if (keyPressed(BTN_RIGHT)) uiMenuOpen();
  }
  u8g2.clearBuffer(); drawChat(*p, 0); u8g2.setDrawColor(0); u8g2.drawBox(0, 0, 128, 12); u8g2.setDrawColor(1); char h[26]; snprintf(h, sizeof h, linkOnline(*p) ? "%s" : "%s, away", p->name); uiHeader(h);
  if (uiMenuActive()) { const int r = uiMenuRun(MI, 4); if (r >= 0) { uiMenuClose(); if (r == 0) { typeOpen(); return; } if (r == 1) { wl = UiList(); go(S_WHAT, 1); return; } if (r == 2 && !linkSay(*p, "*wave*")) uiToast("Too fast"); if (r == 3 && uiConfirm("Clear chat", p->name, "Forget all messages?")) linkClear(*p); } }
  u8g2.sendBuffer();
}

// ── Що надіслати ─────────────────────────────────────────────────────────────
struct Ent { char n[FS_NAME]; bool dir; }; static Ent* ent = nullptr; static int nEnt = 0; static const int MAXE = HAS_PSRAM ? 96 : 24; static char cwd[FS_PATH] = "/", root[16] = "/";
static void scan() {
  if (!ent) ent = (Ent*)bigAlloc(sizeof(Ent) * MAXE); nEnt = 0; fl = UiList(); if (!ent) return;
  fsList(cwd, [](const char* n, bool d, void*) { const size_t l = strlen(n); if (*n == '.' || l >= FS_NAME || (l > 4 && !strcasecmp(n + l - 4, ".key"))) return true; strcpy(ent[nEnt].n, n); ent[nEnt++].dir = d; return nEnt < MAXE; });      // ключі ШІ не показуємо
  for (int i = 1; i < nEnt; i++) for (int k = i; k && (ent[k].dir != ent[k - 1].dir ? ent[k].dir : strcasecmp(ent[k].n, ent[k - 1].n) < 0); k--) { const Ent t = ent[k]; ent[k] = ent[k - 1]; ent[k - 1] = t; }
}
static void runWhat() {
  static const char* const N[] = {"My games", "Arduboy games", "My apps", "Pictures", "Screenshots", "All files"}; static const char* const P[] = {"/games", "/arduboy", "/apps", "/images", "/shots", "/"}; static const uint8_t* const IC[] = {ICON_MYGAMES, ICON_ARDUBOY, ICON_APPS, ICON_IMAGE, ICON_DISPLAY, ICON_FOLDER};
  wl.count = 6; wl.top = 13; wl.rowH = 17; wl.visible = 3; uiListInput(wl);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { go(S_CHAT, -1); return; } if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) { strcpy(root, P[wl.idx]); strcpy(cwd, root); scan(); go(S_PICK, 1); return; }
  u8g2.clearBuffer(); uiHeader("Send what?"); uiListDraw(wl, [](int i, int y, bool s, void*) { uiIconLive(4, y, IC[i], s); u8g2.setFont(UI_FONT); uiDrawUTF8(26, y + 11, N[i]); }); u8g2.sendBuffer();
}
static void pickEnd(int dir) { free(ent); ent = nullptr; nEnt = 0; go(dir > 0 ? S_CHAT : S_WHAT, dir); }
static void runPick() {
  fl.count = nEnt; fl.top = 13; fl.rowH = 12; fl.visible = 4; if (nEnt) uiListInput(fl);
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { if (strcmp(cwd, root)) { char* s = strrchr(cwd, '/'); if (s == cwd) s[1] = 0; else *s = 0; scan(); go(S_PICK, -1); } else pickEnd(-1); return; }
  if (nEnt && (keyPressed(BTN_A) || keyPressed(BTN_RIGHT))) {
    char p[FS_PATH]; snprintf(p, sizeof p, "%s/%s", strcmp(cwd, "/") ? cwd : "", ent[fl.idx].n); if (ent[fl.idx].dir) { strcpy(cwd, p); scan(); go(S_PICK, 1); return; }
    LinkPeer* f = cur(); if (f) offerTo(*f, p); pickEnd(1); return;
  }
  u8g2.clearBuffer(); uiHeader(strcmp(cwd, "/") ? baseName(cwd) : "All files");
  if (nEnt) uiListDraw(fl, [](int i, int y, bool s, void*) { u8g2.setFont(UI_FONT); uiTextRow(4, y + 9, ent[i].n, ent[i].dir ? 104 : 116, s); if (ent[i].dir) { u8g2.drawLine(116, y + 3, 119, y + 6); u8g2.drawLine(119, y + 6, 116, y + 9); } });
  else { u8g2.setFont(UI_FONT); uiCenterStr(36, "Nothing here yet"); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(50, "B: back"); } u8g2.sendBuffer();
}

// ── Передача: пакунки летять від приставки до приставки ──────────────────────
static bool runMove() {                                     // true — цей екран зараз головний
  if (linkX.st == LX_NONE) { moveP = 0; return false; } const LinkPeer* p = linkFind(linkX.mac); const uint32_t t = millis(); char b[64], k1[16], k2[16]; const char* nm = p ? p->name : "Friend"; const LinkSt s = linkX.st; const bool L = HAS_PSRAM, R = p && p->ultra;
  if (s == LX_OFFER) { if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); linkAnswer(true); keyConsumeAll(); } else if (keyPressed(BTN_B)) { audioEvent(SND_BACK); linkAnswer(false); keyConsumeAll(); } }
  else if (s == LX_DONE || s == LX_FAIL) {
    if (keyPressed(BTN_A) && s == LX_DONE && !linkX.out) { char f[FS_PATH]; strcpy(f, linkX.path); linkX.st = LX_NONE; keyConsumeAll(); extern void luaAppOpen(const char*), arduboyOpen(const char*), filesOpen(const char*); const size_t l = strlen(f); if (l > 4 && (!strcmp(f + l - 4, ".vap") || !strcmp(f + l - 4, ".vgm"))) luaAppOpen(f); else if (l > 4 && !strcasecmp(f + l - 4, ".hex")) arduboyOpen(f); else filesOpen(f); return true; }
    if (keyPressed(BTN_B) || keyPressed(BTN_A)) { linkX.st = LX_NONE; audioEvent(SND_BACK); keyConsumeAll(); return false; }
  } else if (keyPressed(BTN_B)) { audioEvent(SND_BACK); linkCancel(); keyConsumeAll(); return false; }
  u8g2.clearBuffer(); uiHeader(s == LX_OFFER ? "A file for you" : s == LX_DONE ? "Done" : s == LX_FAIL ? "Not sent" : linkX.out ? "Sending" : "Receiving"); const int y = 15 + (s == LX_DONE ? -(int)lroundf(3 * fabsf(sinf((t - linkX.t1) / 160.0f)) * max(0.0f, 1 - (t - linkX.t1) / 1400.0f)) : 0);
  const bool run = s == LX_SEND || s == LX_TAKE; console(8, y, L, s == LX_DONE); console(97, y, R, s == LX_DONE);
  if (run) for (int i = 0; i < 5; i++) { const float q = fmodf(t / 620.0f + i * .2f, 1); const int x = 35 + (int)((linkX.out ? q : 1 - q) * 54), yy = 23 - (int)lroundf(sinf(q * 3.14159f) * 5); if (i & 1) u8g2.drawFrame(x, yy, 5, 5); else u8g2.drawBox(x, yy, 4, 4); }
  else if (s == LX_FAIL) { u8g2.drawLine(59, 18, 68, 27); u8g2.drawLine(60, 18, 69, 27); u8g2.drawLine(68, 18, 59, 27); u8g2.drawLine(69, 18, 60, 27); for (int x = 34; x < 55; x += 4) { u8g2.drawPixel(x, 23); u8g2.drawPixel(x + 40, 23); } }
  else if (s == LX_DONE) { const int n = min<int>(9, (t - linkX.t1) / 30); for (int i = 0; i <= n; i++) { const int x = 59 + i, yy = i < 3 ? 23 + i : 28 - i; u8g2.drawVLine(x, yy - 1, 3); } for (int i = 0; i < 6; i++) { const int r = min<int>(20, (t - linkX.t1) / 25), yy = 23 + (int)(r * .5f * sinf(i * 1.05f)); if (r < 20) u8g2.drawPixel(63 + (int)(r * cosf(i * 1.05f)), yy); } }
  else { const int n = t / 250 % 4; for (int i = 0; i < 3; i++) if (i < n) u8g2.drawDisc(54 + i * 10, 23, 2); else u8g2.drawPixel(54 + i * 10, 23); }
  u8g2.setFont(UI_FONT); uiCenterFit(64, 43, linkX.name, 124); u8g2.setFont(u8g2_font_4x6_tf);
  if (run) {
    animTo(moveP, linkX.size ? (float)linkX.done / linkX.size : 0, 0.25f); uiBar(4, 47, 120, 7, moveP); const float sec = max(.2f, (t - linkX.t0) / 1000.0f); kb(linkX.done, k1, sizeof k1); kb(linkX.size, k2, sizeof k2); snprintf(b, sizeof b, "%s of %s, %d KB/s", k1, k2, (int)(linkX.done / 1024 / sec)); uiCenterStr(62, b);
  } else {
    kb(linkX.size, k1, sizeof k1); const char* q = s == LX_DONE && !linkX.out ? baseName(linkX.path) : ""; (void)q;
    if (s == LX_OFFER) snprintf(b, sizeof b, "%.16s, %s", nm, k1); else if (s == LX_ASKING) snprintf(b, sizeof b, "waiting for %.16s to say yes", nm); else if (s == LX_FAIL) strlcpy(b, linkX.why, sizeof b); else if (linkX.out) snprintf(b, sizeof b, "%.16s has it now", nm); else { snprintf(b, sizeof b, "saved to %.40s", linkX.path); if (char* e = strrchr(b, '/')) if (e > b + 9) *e = 0; }
    uiCenterStr(52, b); uiCenterStr(62, s == LX_OFFER ? "A: take it   B: no" : s == LX_ASKING ? "B: cancel" : s == LX_DONE && !linkX.out ? "A: open   B: close" : "B: close");
  }
  u8g2.sendBuffer(); return true;
}
static void drawWave() {                                    // друг махає рукою на весь екран
  const uint32_t t = millis() - linkWaveT; if (!linkWaveT || t > 2200) { linkWaveT = 0; return; } const float in = easeOutCubic(min(1.0f, t / 260.0f)), out = t > 1900 ? (t - 1900) / 300.0f : 0; const int y = 64 - (int)(46 * in) + (int)(50 * out);
  u8g2.setDrawColor(0); u8g2.drawRBox(6, y - 3, 116, 60, 6); u8g2.setDrawColor(1); u8g2.drawRFrame(8, y - 1, 112, 58, 5); const float a = sinf(t / 95.0f) * .45f; const int hx = 30, hy = y + 34; auto P = [&](float x, float yy, int& ox, int& oy) { ox = hx + (int)lroundf(x * cosf(a) - yy * sinf(a)); oy = hy + (int)lroundf(x * sinf(a) + yy * cosf(a)); };
  int x1, y1, x2, y2; P(0, -8, x1, y1); u8g2.drawDisc(x1, y1, 7); for (int f = 0; f < 4; f++) { P(-5 + f * 3.4f, -12, x1, y1); P(-7 + f * 4.6f, f == 0 || f == 3 ? -20 : -23, x2, y2); for (int k = 0; k < 3; k++) u8g2.drawLine(x1 + k - 1, y1, x2 + k - 1, y2); } P(5, -5, x1, y1); P(12, -11, x2, y2); u8g2.drawLine(x1, y1, x2, y2); u8g2.drawLine(x1, y1 + 1, x2, y2 + 1); u8g2.drawLine(x1, y1 + 2, x2, y2 + 2);
  u8g2.setFont(UI_FONT); uiTextFit(52, y + 16, linkWaveWho, 64); u8g2.setFont(u8g2_font_ncenB12_tf); u8g2.drawStr(52, y + 36, "Hello!");
}
void friendsOverlay() { if (linkWaveT) { drawWave(); u8g2.setDrawColor(1); } }

static bool readNow = false; void friendsRead() { readNow = true; navGo(MODE_FRIENDS); }
void appFriendsRun() {
  if (navJustEntered()) { linkApp(true); scr = S_LIST; pl = UiList(); askedT = millis(); uiMenuClose(); }
  if (readNow) { readNow = false; LinkPeer* p = linkFind(linkFrom); if (p && p->friendly && scr != S_TYPE && scr != S_NAME) { memcpy(who, p->mac, 6); linkChat(p); gen = linkGen - 1; scrollT = scrollY = 1e6f; scr = S_CHAT; } }      // зі сповіщення — одразу в розмову
  if (scr != S_TYPE && scr != S_NAME && runMove()) return;
  switch (scr) {
    case S_CHAT: runChat(); return; case S_WHAT: runWhat(); return; case S_PICK: runPick(); return;
    case S_NAME: { const KbResult r = kbRun(); if (r == KB_RUNNING) return; keyConsumeAll(); if (r == KB_DONE) linkRename(nameB); scr = S_LIST; return; }
    case S_TYPE: { const KbResult r = kbRun(); if (r == KB_RUNNING) return; keyConsumeAll(); LinkPeer* p = cur(); if (r == KB_DONE && text[0] && p && !linkSay(*p, text)) uiToast("Too fast, wait a bit"); scr = S_CHAT; scrollT = 1e6f; return; }
    default: runListScr();
  }
}
// Екран покинули: радіо більше не шукає; передача, що йде, доїжджає сама
void friendsService() { static bool was = false; const bool here = currentMode == MODE_FRIENDS, moving = linkX.st == LX_SEND || linkX.st == LX_TAKE || linkX.st == LX_ASKING; if (was && !here && !moving) { was = false; linkApp(false); sendPath[0] = 0; free(ent); ent = nullptr; if (linkX.st != LX_OFFER) linkX.st = LX_NONE; } else if (here) was = true; }
// Заставка чекає: поки їде файл, дві хвилини пошуку і хвилину в розмові
extern unsigned long ssLastActivity;
bool friendsBusy() { if (linkX.st == LX_SEND || linkX.st == LX_TAKE || linkX.st == LX_ASKING || linkX.st == LX_OFFER) return true; if (currentMode != MODE_FRIENDS) return false; return millis() - ssLastActivity < (scr == S_LIST ? 120000UL : 60000UL); }
void friendsReset() { if (scr != S_LIST) linkChat(nullptr); scr = S_LIST; pl = UiList(); sendPath[0] = 0; }
