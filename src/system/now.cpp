// Voltix — радіо «приставка ↔ приставка» (див. now.h)
#include "../voltix.h"
#include "now.h"
#include "net.h"
static NowCb cbs[2] = {}; static uint8_t users = 0;
void nowOnRx(bool link, NowCb cb) { cbs[link] = cb; }
static void dispatch(const uint8_t* mac, const uint8_t* d, int n) { if (n < 4 || d[0] != 'G' || d[1] != 'O') return; if (NowCb f = cbs[d[2] == NOW_LINK]) f(mac, d, n); }

#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_mac.h>
static volatile bool on = false; static SemaphoreHandle_t mx = nullptr;
struct Lock { Lock() { if (!mx) mx = xSemaphoreCreateMutex(); xSemaphoreTake(mx, portMAX_DELAY); } ~Lock() { xSemaphoreGive(mx); } };
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static void addPeer(const uint8_t* mac) {
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_num_t c; if (esp_now_get_peer_num(&c) == ESP_OK && c.total_num >= 18) { esp_now_peer_info_t o; if (esp_now_fetch_peer(true, &o) == ESP_OK && memcmp(o.peer_addr, BCAST, 6)) esp_now_del_peer(o.peer_addr); }
  esp_now_peer_info_t pi = {}; memcpy(pi.peer_addr, mac, 6); pi.channel = 0; pi.encrypt = false; esp_now_add_peer(&pi);
}
static bool ensure() {
  Lock l; if (on) return true; if (!(WiFi.getMode() & WIFI_STA) || esp_now_init() != ESP_OK) return false;
  esp_now_register_recv_cb(dispatch); addPeer(BCAST); on = true; return true;
}
static void stop() { Lock l; if (!on) return; on = false; esp_now_unregister_recv_cb(); esp_now_deinit(); }
void nowDrop() { stop(); }
bool nowOpen(uint8_t who) { const bool front = who & (NOW_GAME | NOW_APP); users |= who; if (front) netHold(true); if (ensure()) return true; if (front) nowClose(who); return false; }
void nowClose(uint8_t who) { if (!(users & who)) return; users &= ~who; if (!users) stop(); if (!(users & (NOW_GAME | NOW_APP))) netHold(false); }
bool nowReady() { return on; }
bool nowSend(const uint8_t* mac, const uint8_t* b, int n) { Lock l; if (!on) return false; if (!mac) mac = BCAST; else addPeer(mac); return esp_now_send(mac, b, n) == ESP_OK; }
bool nowCanHop() { return WiFi.status() != WL_CONNECTED && !netApOn(); }                                  // з'єднані з роутером або самі роздаємо мережу — канал не наш
void nowChannel(uint8_t ch) { esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE); }
const uint8_t* nowMac() { static uint8_t m[6]; if (!m[0] && !m[5]) esp_read_mac(m, ESP_MAC_WIFI_STA); return m; }
bool nowPretend() { return false; }
void nowPoll() {}
#else
// Емулятор: EMU_LINK=0…3 — кілька екземплярів чують один одного через UDP цього ПК, канали й втрати пакетів — як у житті (EMU_LOSS, %)
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
static int sk = -1, me = -1; static uint8_t chan = 1; static uint8_t mac_[6] = {0x42, 0, 0, 0, 0, 0};
static void init() {
  static bool done = false; if (done) return; done = true; const char* e = getenv("EMU_LINK"); if (!e) return; me = atoi(e) & 3; mac_[5] = 0xA0 + me; const int base = getenv("EMU_PORT") ? atoi(getenv("EMU_PORT")) : 47310;
  sk = socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(base + me); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); if (bind(sk, (sockaddr*)&a, sizeof a)) { close(sk); sk = -1; return; } fcntl(sk, F_SETFL, O_NONBLOCK);
}
static int airCh() { return netState() == NET_CONNECTED ? 6 : chan; }
bool nowOpen(uint8_t who) { init(); users |= who; return true; }
void nowClose(uint8_t who) { users &= ~who; }
void nowDrop() {}
bool nowReady() { return users; }
bool nowPretend() { init(); return me < 0; }
bool nowCanHop() { return me >= 0 && netState() != NET_CONNECTED; }
void nowChannel(uint8_t c) { chan = c; }
const uint8_t* nowMac() { init(); return mac_; }
bool nowSend(const uint8_t* mac, const uint8_t* b, int n) {
  init(); if (sk < 0 || !users) return true; static int loss = getenv("EMU_LOSS") ? atoi(getenv("EMU_LOSS")) : 0; const int base = getenv("EMU_PORT") ? atoi(getenv("EMU_PORT")) : 47310;
  uint8_t p[260]; p[0] = airCh(); memcpy(p + 1, mac_, 6); memcpy(p + 7, b, n);
  for (int i = 0; i < 4; i++) { if (i == me || (mac && mac[5] != 0xA0 + i) || rand() % 100 < loss) continue; sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(base + i); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); sendto(sk, p, n + 7, 0, (sockaddr*)&a, sizeof a); }
  return true;
}
void nowPoll() { if (sk < 0) return; uint8_t p[260]; for (;;) { const int n = recv(sk, p, sizeof p, 0); if (n < 11) break; if (users && p[0] == airCh()) dispatch(p + 1, p + 7, n - 7); } }
#endif
