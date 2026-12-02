// GameOS — мультиплеєр ESP-NOW (див. mp.h)
#include "../voltix.h"
#include "mp.h"

// Пакет: 'G' 'O' гра тип [дані]
enum : uint8_t { PK_BEACON = 1, PK_JOIN = 2, PK_ACCEPT = 3, PK_DATA = 4, PK_PING = 5, PK_PONG = 6, PK_BYE = 7 };
struct Hdr { uint8_t g, o, game, type; };

static uint8_t gameId = 0;
static uint8_t peer[6]; static bool havePeer = false;
static volatile uint32_t lastRx = 0;
static uint32_t pingMs = 0, pingSent = 0;

// черга вхідних пакетів (з колбеку Wi-Fi → у loop)
struct Pkt { uint8_t mac[6]; uint8_t type, len; uint8_t d[200]; };
static Pkt q[4]; static volatile uint8_t qh = 0, qt = 0;

static void onPacket(const uint8_t* mac, const uint8_t* data, int len) {
  if (len < 4 || data[0] != 'G' || data[1] != 'O' || data[2] != gameId) return;
  uint8_t n = (qh + 1) & 3;
  if (n == qt) qt = (qt + 1) & 3;                 // повна — викидаємо найстаріший
  Pkt& p = q[qh];
  memcpy(p.mac, mac, 6); p.type = data[3]; p.len = min(len - 4, 200); memcpy(p.d, data + 4, p.len);
  qh = n;
}
static bool popPkt(Pkt& out) { if (qt == qh) return false; out = q[qt]; qt = (qt + 1) & 3; return true; }

#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
static bool nowOn = false;
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static void addPeer(const uint8_t* mac) {
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_info_t pi = {}; memcpy(pi.peer_addr, mac, 6); pi.channel = 0; pi.encrypt = false;
  esp_now_add_peer(&pi);
}
static void rxCb(const uint8_t* mac, const uint8_t* data, int len) { onPacket(mac, data, len); }
static bool nowBegin() {
  if (nowOn) return true;
  if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);
  else if (WiFi.getMode() == WIFI_AP) WiFi.mode(WIFI_AP_STA);   // ESP-NOW шле через інтерфейс STA
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_recv_cb(rxCb);
  addPeer(BCAST);
  nowOn = true; return true;
}
static void raw(const uint8_t* to, uint8_t type, const void* d, uint8_t len) {
  uint8_t b[204] = {'G', 'O', gameId, type};
  if (len) memcpy(b + 4, d, min<uint8_t>(len, 200));
  esp_now_send(to, b, 4 + min<uint8_t>(len, 200));
}
static bool canHop() { return WiFi.status() != WL_CONNECTED; }   // з'єднані з роутером — канал не міняємо
static void setChannel(uint8_t ch) { esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); }
static void nowEnd() { if (nowOn) { esp_now_deinit(); nowOn = false; } }
#else
// Емулятор: суперник «уявний» — лобі одразу з'єднується, пакети нікуди не йдуть
static bool nowBegin() { return true; }
static void addPeer(const uint8_t*) {}
static void raw(const uint8_t*, uint8_t, const void*, uint8_t) { lastRx = millis(); }
static bool canHop() { return false; }
static void setChannel(uint8_t) {}
static void nowEnd() {}
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
#endif

void mpSend(const void* d, uint8_t len) {
  if (!havePeer) return;
  raw(peer, PK_DATA, d, len);
  if (millis() - pingSent > 1000) { pingSent = millis(); raw(peer, PK_PING, nullptr, 0); }
}

int mpRecv(void* buf, int maxLen) {
  Pkt p; int got = 0;
  while (popPkt(p)) {
    if (havePeer && memcmp(p.mac, peer, 6)) continue;
    lastRx = millis();
    if (p.type == PK_PING) raw(peer, PK_PONG, nullptr, 0);
    else if (p.type == PK_PONG) pingMs = millis() - pingSent;
    else if (p.type == PK_BYE) { lastRx = 0; havePeer = false; }
    else if (p.type == PK_DATA) { got = min((int)p.len, maxLen); memcpy(buf, p.d, got); }   // лишаємо найсвіжіший
  }
  return got;
}

bool mpLinked() {
#if defined(GAMEOS_EMU)
  return havePeer;
#else
  return havePeer && millis() - lastRx < 3000;
#endif
}
uint32_t mpPingMs() { return pingMs; }

void mpEnd() {
  if (havePeer) raw(peer, PK_BYE, nullptr, 0);
  havePeer = false; gameId = 0;
  nowEnd();
}

// ── Лобі (викликати щокадру) ──────────────────────────────────────────────────
static int lbStage = -1, lbSel = 0;            // -1 — не відкрите, 0 — вибір ролі, 1 — очікування
static bool lbHost = true;
static uint32_t lbT0 = 0, lbBeaconT = 0, lbHopT = 0; static uint8_t lbCh = 1; static uint16_t lbId = 0;

void mpLobbyOpen(uint8_t gid) {
  gameId = gid; havePeer = false; qh = qt = 0;
  lbStage = nowBegin() ? 0 : -2; lbSel = 0; lbId = esp_random();
  keyConsumeAll();
}

MpLobbyResult mpLobbyRun(const char* title, bool& isHost) {
  if (lbStage == -2) { uiMessage("Multiplayer", "Radio error", nullptr, 1500); lbStage = -1; return MP_CANCEL; }
  uint32_t now = millis();
  if (lbStage == 0) {
    if (keyPressed(BTN_UP) || keyPressed(BTN_DOWN)) { lbSel ^= 1; audioEvent(SND_NAV); }
    if (keyPressed(BTN_B)) { mpEnd(); lbStage = -1; keyConsumeAll(); audioEvent(SND_BACK); return MP_CANCEL; }
    if (keyPressed(BTN_A)) { lbHost = lbSel == 0; lbStage = 1; lbT0 = now; audioEvent(SND_SELECT); }
  } else {
    if (keyPressed(BTN_B)) { mpEnd(); lbStage = -1; keyConsumeAll(); audioEvent(SND_BACK); return MP_CANCEL; }
    if (lbHost) { if (now - lbBeaconT > 150) { lbBeaconT = now; raw(BCAST, PK_BEACON, &lbId, 2); } }
    else if (canHop() && now - lbHopT > 220) { lbHopT = now; lbCh = lbCh % 13 + 1; setChannel(lbCh); }
    Pkt p;
    while (popPkt(p)) {
      if (lbHost && p.type == PK_JOIN) { memcpy(peer, p.mac, 6); addPeer(peer); raw(peer, PK_ACCEPT, &lbId, 2); havePeer = true; lastRx = now; }
      else if (!lbHost && p.type == PK_BEACON) { memcpy(peer, p.mac, 6); addPeer(peer); raw(peer, PK_JOIN, &lbId, 2); }
      else if (!lbHost && p.type == PK_ACCEPT && !memcmp(p.mac, peer, 6)) { havePeer = true; lastRx = now; }
    }
#if defined(GAMEOS_EMU)
    if (now - lbT0 > 1200) { memset(peer, 0x42, 6); havePeer = true; }
#endif
    if (havePeer) {
      isHost = lbHost; lbStage = -1;
      audioEvent(SND_SUCCESS); uiToast(lbHost ? "Player joined!" : "Connected to host!", nullptr, 1400);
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
    for (int i = 0; i < 2; i++) {
      int y = 14 + i * 20;
      if (i == lbSel) { u8g2.drawRBox(2, y, 123, 18, 3); u8g2.setDrawColor(0); }
      uiDrawUTF8(8, y + 9, R[i]);
      u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(8, y + 16, D[i]); u8g2.setFont(UI_FONT);
      u8g2.setDrawColor(1);
    }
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
    if (!lbHost && canHop()) snprintf(b, sizeof b, "channel %d   B: cancel", lbCh); else strcpy(b, "B: cancel");
    uiCenterStr(60, b);
  }
  u8g2.sendBuffer();
  return MP_WAITING;
}
