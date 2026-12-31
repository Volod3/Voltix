// GameOS — мультиплеєр ESP-NOW (див. mp.h)
#include "../voltix.h"
#include "mp.h"
#include "now.h"

// Пакет: 'G' 'O' гра тип [дані]
enum : uint8_t { PK_BEACON = 1, PK_JOIN = 2, PK_ACCEPT = 3, PK_DATA = 4, PK_PING = 5, PK_PONG = 6, PK_BYE = 7 };
struct Hdr { uint8_t g, o, game, type; };

static uint8_t gameId = 0;
static uint8_t peer[6]; static bool havePeer = false;
static volatile uint32_t lastRx = 0;
static uint32_t pingMs = 0, pingSent = 0;
static uint16_t lbId = 0;                                             // номер лобі: приходить у маяку й у згоді

// черга вхідних пакетів (з колбеку Wi-Fi → у loop)
struct Pkt { uint8_t mac[6]; uint8_t type, len; uint8_t d[200]; };
static Pkt q[4]; static volatile uint8_t qh = 0, qt = 0;

static void onPacket(const uint8_t* mac, const uint8_t* data, int len) {
  if (!gameId || data[2] != gameId) return; if (havePeer && !memcmp(mac, peer, 6)) lastRx = millis();
  uint8_t n = (qh + 1) & 3;
  if (n == qt) qt = (qt + 1) & 3;                 // повна — викидаємо найстаріший
  Pkt& p = q[qh];
  memcpy(p.mac, mac, 6); p.type = data[3]; p.len = min(len - 4, 200); memcpy(p.d, data + 4, p.len);
  qh = n;
}
static bool popPkt(Pkt& out) { if (qt == qh) return false; out = q[qt]; qt = (qt + 1) & 3; return true; }

static bool nowBegin() { nowOnRx(false, onPacket); return nowOpen(NOW_GAME); }
static void raw(const uint8_t* to, uint8_t type, const void* d, uint8_t len) {
  if (nowPretend()) { lastRx = millis(); return; }               // емулятор: суперник «уявний» — лобі одразу з'єднується, пакети нікуди не йдуть
  uint8_t b[204] = {'G', 'O', gameId, type}; len = min<uint8_t>(len, 200); if (len) memcpy(b + 4, d, len); nowSend(to, b, 4 + len);
}

void mpSend(const void* d, uint8_t len) {
  if (!havePeer) return;
  raw(peer, PK_DATA, d, len);
  if (millis() - pingSent > 1000) { pingSent = millis(); raw(peer, PK_PING, nullptr, 0); }
}

// На паузі гра не шле й не читає пакетів — без цього друг за три секунди бачив «пішов»
void mpKeep() { if (!havePeer || nowPretend()) return; nowPoll(); if (millis() - pingSent > 700) { pingSent = millis(); raw(peer, PK_PING, nullptr, 0); } }

int mpRecv(void* buf, int maxLen) {
  Pkt p; int got = 0; nowPoll();
  while (popPkt(p)) {
    if (havePeer && memcmp(p.mac, peer, 6)) continue;
    lastRx = millis();
    if (p.type == PK_PING) raw(peer, PK_PONG, nullptr, 0);
    else if (p.type == PK_PONG) pingMs = millis() - pingSent;
    else if (p.type == PK_JOIN) raw(peer, PK_ACCEPT, &lbId, 2);      // згода загубилась дорогою, і друг досі проситься: кажемо ще раз
    else if (p.type == PK_BYE) { lastRx = 0; havePeer = false; }
    else if (p.type == PK_DATA) { got = min((int)p.len, maxLen); memcpy(buf, p.d, got); }   // лишаємо найсвіжіший
  }
  return got;
}

bool mpLinked() {
  return havePeer && (nowPretend() || millis() - lastRx < 3000);
}
uint32_t mpPingMs() { return pingMs; }

void mpEnd() {
  if (havePeer) raw(peer, PK_BYE, nullptr, 0);
  havePeer = false; gameId = 0;
  nowClose(NOW_GAME);
}

// ── Лобі (викликати щокадру) ──────────────────────────────────────────────────
static float lbY = 0, lbV = 0; static int lbStage = -1, lbSel = 0;            // -1 — не відкрите, 0 — вибір ролі, 1 — очікування
static bool lbHost = true;
static uint32_t lbT0 = 0, lbBeaconT = 0, lbHopT = 0; static uint8_t lbCh = 1; static uint32_t lbSeenT = 0, lbJoinT = 0;      // коли чули господаря і коли востаннє просились

void mpLobbyOpen(uint8_t gid) {
  gameId = gid; havePeer = false; qh = qt = 0;
  lbStage = nowBegin() ? 0 : -2; lbSel = 0; lbY = lbV = 0; lbSeenT = 0; lbId = esp_random();
  keyConsumeAll(); u8g2.startTransition(1);
}

MpLobbyResult mpLobbyRun(const char* title, bool& isHost) {
  if (lbStage == -2) { uiMessage("Multiplayer", "Radio error", nullptr, 1500); lbStage = -1; return MP_CANCEL; }
  uint32_t now = millis();
  if (lbStage == 0) {
    if (keyPressed(BTN_UP) || keyPressed(BTN_DOWN)) { lbSel ^= 1; audioEvent(SND_NAV); }
    if (keyPressed(BTN_B)) { mpEnd(); lbStage = -1; keyConsumeAll(); audioEvent(SND_BACK); u8g2.startTransition(-1); return MP_CANCEL; }
    if (keyPressed(BTN_A)) { lbHost = lbSel == 0; lbStage = 1; lbT0 = now; audioEvent(SND_SELECT); u8g2.startTransition(1); }
  } else {
    if (keyPressed(BTN_B)) { mpEnd(); lbStage = -1; keyConsumeAll(); audioEvent(SND_BACK); u8g2.startTransition(-1); return MP_CANCEL; }
    if (lbHost) { if (now - lbBeaconT > 150) { lbBeaconT = now; raw(nullptr, PK_BEACON, &lbId, 2); } }
    else if (lbSeenT && now - lbSeenT < 1500) { if (now - lbJoinT > 60) { lbJoinT = now; raw(peer, PK_JOIN, &lbId, 2); } }      // господаря чули: лишаємось на його каналі й просимось, доки відповість
    else if (nowCanHop() && now - lbHopT > 220) { lbHopT = now; lbCh = lbCh % 13 + 1; nowChannel(lbCh); }
    Pkt p; nowPoll();
    while (popPkt(p)) {
      if (lbHost && p.type == PK_JOIN) { memcpy(peer, p.mac, 6); raw(peer, PK_ACCEPT, &lbId, 2); havePeer = true; lastRx = now; }
      else if (!lbHost && p.type == PK_BEACON) { if (!lbSeenT || now - lbSeenT > 1500) memcpy(peer, p.mac, 6); if (!memcmp(peer, p.mac, 6)) { lbSeenT = now; if (!lbSeenT) lbSeenT = 1; } }
      else if (!lbHost && lbSeenT && (p.type == PK_ACCEPT || p.type == PK_DATA) && !memcmp(p.mac, peer, 6)) { havePeer = true; lastRx = now; }
    }
    if (nowPretend() && now - lbT0 > 1200) { memset(peer, 0x42, 6); havePeer = true; }
    if (havePeer) {
      isHost = lbHost; lbStage = -1;
      audioEvent(SND_SUCCESS); uiToast(lbHost ? "Player joined!" : "Connected to host!", nullptr, 1400); u8g2.startTransition(0, 300);
      keyConsumeAll(); return MP_READY;
    }
  }
  // ── екран ──
  u8g2.clearBuffer();
  uiHeader(title);
  if (lbStage == 0) {
    u8g2.setFont(UI_FONT);
    static const char* const R[2] = {"Host game", "Join game"};
    static const char* const D[2] = {"wait for a friend", "find a friend's game"};
    for (int i = 0; i < 2; i++) { uiDrawUTF8(8, 23 + i * 20, R[i]); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(8, 30 + i * 20, D[i]); u8g2.setFont(UI_FONT); }
    springTo(lbY, lbV, lbSel * 20.0f, 300, 26); uiXorBox(2, 14 + (int)roundf(constrain(lbY, -1.0f, 21.0f)), 123, 18, 3);
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(62, "friend: same game -> Online");
  } else {
    int ph = (now / 200) % 4;
    u8g2.drawRFrame(14, 20, 20, 14, 2); u8g2.drawRFrame(94, 20, 20, 14, 2);
    u8g2.drawBox(17, 23, 14, 6); u8g2.drawBox(97, 23, 14, 6);
    for (int k = 0; k < 4; k++) if (k <= ph) u8g2.drawBox(44 + k * 10, 26, 4, 2);
    u8g2.setFont(UI_FONT);
    uiCenterStr(47, lbHost ? "Waiting for player..." : "Searching for host...");
    u8g2.setFont(u8g2_font_4x6_tf);
    char b[32];
    if (!lbHost && nowCanHop()) snprintf(b, sizeof b, "channel %d   B: cancel", lbCh); else strcpy(b, "B: cancel");
    uiCenterStr(60, b);
  }
  u8g2.sendBuffer();
  return MP_WAITING;
}
