// Voltix — адреса gameos.local: відповідаємо на питання «хто тут gameos?» (mDNS, RFC 6762)
// ──────────────────────────────────────────────────────────────────────────────
// Бібліотечний mDNS — це 25 КБ прошивки й окрема задача, а приставці треба одне: назвати свою адресу. Тут рівно це.
// Перш ніж узяти назву, питаємо, чи вона вільна: друга приставка в тій самій мережі стане gameos-2.local.
#include "../voltix.h"
#if defined(GAMEOS_EMU)
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#else
#include <lwip/sockets.h>
#endif
static int fd = -1; static uint32_t me[2] = {}, stepT = 0, lastT = 0; static uint8_t step = 0, num = 1; static char host[12] = "gameos";      // me — адреси в мережі й на своїй точці доступу; step: 0–2 — чи вільна назва, 3–4 — представляємось, 5 — відповідаємо
static const uint32_t GROUP = 0xFB0000E0;                          // 224.0.0.251
const char* mdnsName() { static char b[20]; snprintf(b, sizeof b, "%s.local", host); return b; }

static uint8_t* w16(uint8_t* o, uint16_t v) { *o++ = v >> 8; *o++ = v; return o; }
static uint8_t* wName(uint8_t* o) { const size_t n = strlen(host); *o++ = n; memcpy(o, host, n); memcpy(o + n, "\5local", 7); return o + n + 7; }
static void put(const uint8_t* d, size_t n, uint32_t ip, const sockaddr_in* to) {
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(5353); a.sin_addr.s_addr = GROUP; in_addr i; i.s_addr = ip;
  if (!to) setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &i, sizeof i); sendto(fd, d, n, 0, (const sockaddr*)(to ? to : &a), sizeof a);
}
static void ask(uint32_t ip) { uint8_t b[40] = {}; b[5] = 1; uint8_t* o = wName(b + 12); o = w16(o, 255); o = w16(o, 0x8001); put(b, o - b, ip, nullptr); }
// Адреса, а поруч — «іншої немає» (NSEC): без цього айфон ще п'ять секунд чекав би на адресу IPv6
static void tell(uint32_t ip, const sockaddr_in* to, uint16_t id, bool old, bool v6) {      // old — звичайний DNS-запит, не mDNS: йому потрібні номер і саме питання
  uint8_t b[120] = {}, *o = b + 12; w16(b, old ? id : 0); b[2] = 0x84; b[7] = b[11] = 1; if (old) { b[5] = 1; o = wName(o); o = w16(o, v6 ? 28 : 1); o = w16(o, 1); }
  for (int k = 0; k < 2; k++) {
    const bool addr = v6 == (k == 1); if (!k && !old) o = wName(o); else o = w16(o, 0xC00C); o = w16(o, addr ? 1 : 47); o = w16(o, old ? 1 : 0x8001); o = w16(o, 0); o = w16(o, old ? 10 : 120);
    if (addr) { o = w16(o, 4); memcpy(o, &ip, 4); o += 4; } else { o = w16(o, 5); o = w16(o, 0xC00C); *o++ = 0; *o++ = 1; *o++ = 0x40; } }
  put(b, o - b, ip, to);
}
// Назва в пакеті: повертає місце після неї (0 — пакет зіпсований); mine — чи вона наша
static size_t name(const uint8_t* b, size_t n, size_t at, bool& mine) {
  char t[24]; size_t k = 0, end = 0; bool lng = false; mine = false;
  for (int hops = 0;;) {
    if (at >= n) return 0; const uint8_t c = b[at];
    if (c >= 0xC0) { if (at + 1 >= n || ++hops > 6) return 0; if (!end) end = at + 2; at = (c & 0x3F) << 8 | b[at + 1]; continue; }
    if (!c) { if (!end) end = at + 1; break; } if (at + 1 + c > n) return 0;
    if (lng || k + c + 2 > sizeof t) lng = true; else { memcpy(t + k, b + at + 1, c); k += c; t[k++] = '.'; } at += c + 1;
  }
  const size_t h = strlen(host); mine = !lng && k == h + 7 && !strncasecmp(t, host, h) && !strncasecmp(t + h, ".local.", 7); return end;
}
static void restart(uint8_t k) { num = k; step = 0; stepT = 0; if (num > 1) snprintf(host, sizeof host, "gameos-%d", num); else strcpy(host, "gameos"); }
static void heard(const uint8_t* b, size_t n, const sockaddr_in& from) {
  if (n < 12) return; const uint32_t src = from.sin_addr.s_addr; if (src == me[0] || src == me[1]) return;      // власний голос
  const uint32_t ip = me[1] && ((src ^ me[1]) & 0x00FFFFFF) == 0 ? me[1] : me[0] ? me[0] : me[1]; auto r16 = [&](size_t i) { return (uint16_t)(b[i] << 8 | b[i + 1]); }; size_t at = 12; bool mine;
  for (int q = r16(4); q > 0; q--) {
    at = name(b, n, at, mine); if (!at || at + 4 > n) return; const uint16_t type = r16(at), cls = r16(at + 2); at += 4;
    if (mine && !(b[2] & 0x80) && step >= 3 && (type == 1 || type == 28 || type == 255)) { const bool old = from.sin_port != htons(5353); tell(ip, old || cls & 0x8000 ? &from : nullptr, r16(0), old, type == 28); }
  }
  if (b[2] & 0x80) for (int r = r16(6) + r16(8) + r16(10); r > 0; r--) {      // хтось відповідає під нашою назвою
    at = name(b, n, at, mine); if (!at || at + 10 > n) return; const uint16_t type = r16(at), len = r16(at + 8); at += 10; if (at + len > n) return; uint32_t his = 0; if (len == 4) memcpy(&his, b + at, 4); at += len;
    if (mine && type == 1 && his && his != me[0] && his != me[1]) { if (step < 3 || ntohl(his) < ntohl(ip)) restart(num < 9 ? num + 1 : 1); else step = 3; return; }
  }
}
// Щоразу, коли сервер має вільну мить. Адреси — у мережевому порядку, 0 — немає
void mdnsPoll(uint32_t sta, uint32_t ap) {
  const uint32_t now = millis();
  if (sta != me[0] || ap != me[1]) { if (fd >= 0) close(fd); fd = -1; me[0] = sta; me[1] = ap; restart(1); lastT = now; }      // інша мережа — членство в групі треба оформити заново
  if ((!sta && !ap) || now - lastT < 30) return; lastT = now;
  if (fd < 0) {
    static uint32_t tryT = 0; if (tryT && now - tryT < 5000) return; tryT = now | 1; fd = socket(AF_INET, SOCK_DGRAM, 0); if (fd < 0) return; int one = 1; uint8_t ttl = 255, off = 0; sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(5353); a.sin_addr.s_addr = 0;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl); setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &off, sizeof off);
    bool in = false; for (uint32_t ip : me) if (ip) { ip_mreq m; m.imr_multiaddr.s_addr = GROUP; m.imr_interface.s_addr = ip; in |= !setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m); } if (bind(fd, (sockaddr*)&a, sizeof a) || !in) { close(fd); fd = -1; return; }
  }
  uint8_t b[512]; sockaddr_in from; for (int k = 0; k < 6; k++) { socklen_t l = sizeof from; const int n = recvfrom(fd, b, sizeof b, 0, (sockaddr*)&from, &l); if (n <= 0) break; heard(b, n, from); }
  if (step < 5 && (!stepT || now - stepT > (step < 3 ? 250u : step == 3 ? 260u : 1000u))) { stepT = now | 1; for (uint32_t ip : me) if (ip) { if (step < 3) ask(ip); else tell(ip, nullptr, 0, false, false); } step++; }
}
