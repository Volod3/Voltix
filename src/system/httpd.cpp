// GameOS — веб-сервер (див. httpd.h)
#include "../voltix.h"
#include "httpd.h"
#include "disks.h"
#include <new>
#if defined(GAMEOS_EMU)
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#else
#include <lwip/sockets.h>
#include <errno.h>
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
Httpd server;
#if HAS_PSRAM
static const int CONNS = 10, ROUTES = 52;
#else
static const int CONNS = 6, ROUTES = 48;
#endif
static const int HEAD_MAX = 4096, BLOCK = 2048; static const size_t BODY_MAX = 32 * 1024;
enum St : uint8_t { S_FREE, S_HEAD, S_BODY, S_FILE, S_SEND, S_LINGER, S_WS };      // S_FILE — тіло йде на диск
struct Route { const char* path; uint8_t method; WebFn fn; String (*where)(size_t); void (*done)(bool); };
struct Conn {
  int fd = -1; St st = S_FREE; bool keep = false, wsUp = false, ok = false; uint8_t method = 0; uint32_t t = 0;
  char* in = nullptr; int cap = 0, len = 0;                          // прийшло й ще не розібрано
  String path, query, body, tag; size_t need = 0, ra = 0, rb = 0; bool range = false;      // need — скільки тіла ще чекаємо
  const Route* r = nullptr; File up; String upTo, upTmp;
  String hdr, out; const uint8_t* mem = nullptr; size_t memLen = 0, at = 0; File file; size_t fileLeft = 0; uint8_t* chunk = nullptr; int cLen = 0, cAt = 0;
};
static Conn* cs = nullptr; static Conn* cur = nullptr; static int ls = -1; static Route rt[ROUTES]; static int nr = 0; static String extra; static uint8_t* block = nullptr;
static struct { const char* path; void (*open)(int); void (*msg)(int, char*, size_t); void (*idle)(int); void (*bye)(int); } ws = {};

// ── Дрібниці ─────────────────────────────────────────────────────────────────
static void nonblock(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }
static bool again() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
static void* mem(size_t n) {
#if HAS_PSRAM && !defined(GAMEOS_EMU)
  if (void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM)) return p;
#endif
  return malloc(n);
}
static String unescape(const char* s, size_t n) {
  String r; r.reserve(n); auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
  for (size_t i = 0; i < n; i++) { if (s[i] == '%' && i + 2 < n && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) { const char c = (char)(hex(s[i + 1]) << 4 | hex(s[i + 2])); if (c) r += c; i += 2; } else r += s[i] == '+' ? ' ' : s[i]; } return r;
}
static bool param(const String& q, const char* name, String* out) {
  const size_t l = strlen(name); for (const char* p = q.c_str(); *p;) { const char* e = strchr(p, '&'); const size_t n = e ? e - p : strlen(p); if (n >= l && !strncmp(p, name, l) && (n == l || p[l] == '=')) { if (out) *out = n > l ? unescape(p + l + 1, n - l - 1) : String(); return true; } if (!e) break; p = e + 1; } return false;
}
static void sha1(const uint8_t* d, size_t n, uint8_t* out) {        // лише для рукостискання WebSocket
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}; uint8_t b[128] = {}; if (n > 100) n = 100; memcpy(b, d, n); b[n] = 0x80; const int blocks = n > 55 ? 2 : 1; const uint32_t bits = n * 8; for (int i = 0; i < 4; i++) b[blocks * 64 - 1 - i] = bits >> (8 * i);
  auto rol = [](uint32_t v, int s) { return v << s | v >> (32 - s); };
  for (int k = 0; k < blocks; k++) { uint32_t w[80]; for (int i = 0; i < 16; i++) { const uint8_t* p = b + k * 64 + i * 4; w[i] = (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; } for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], B = h[1], c = h[2], D = h[3], e = h[4]; for (int i = 0; i < 80; i++) { const uint32_t f = i < 20 ? (B & c) | (~B & D) : i < 40 ? B ^ c ^ D : i < 60 ? (B & c) | (B & D) | (c & D) : B ^ c ^ D, K = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6, t = rol(a, 5) + f + e + K + w[i]; e = D; D = c; c = rol(B, 30); B = a; a = t; }
    h[0] += a; h[1] += B; h[2] += c; h[3] += D; h[4] += e; }
  for (int i = 0; i < 20; i++) out[i] = h[i / 4] >> (24 - 8 * (i % 4));
}
static String base64(const uint8_t* d, int n) { static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; String r; for (int i = 0; i < n; i += 3) { const uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0); r += A[v >> 18]; r += A[v >> 12 & 63]; r += i + 1 < n ? A[v >> 6 & 63] : '='; r += i + 2 < n ? A[v & 63] : '='; } return r; }

// ── З'єднання ────────────────────────────────────────────────────────────────
static void upDrop(Conn& c) { if (c.up) { c.up.close(); LittleFS.remove(c.upTmp.c_str()); } c.up = File(); }
static void clean(Conn& c) {                                        // відповідь пішла — готові до наступного запиту
  if (c.file) c.file.close(); c.file = File(); free(c.chunk); c.chunk = nullptr; c.hdr = String(); c.out = String(); c.body = String(); c.path = String(); c.query = String(); c.tag = String(); c.mem = nullptr; c.memLen = c.at = c.fileLeft = c.need = 0; c.cLen = c.cAt = 0; c.r = nullptr; c.range = c.ok = false;
}
static void drop(Conn& c) {
  if (c.st == S_FREE) return; const int id = &c - cs; const bool was = c.wsUp; c.wsUp = false; upDrop(c); clean(c); if (c.fd >= 0) close(c.fd); c.fd = -1; free(c.in); c.in = nullptr; c.cap = c.len = 0; c.st = S_FREE; if (was && ws.bye) ws.bye(id);
}
static const char* reason(int code) { switch (code) { case 101: return "Switching Protocols"; case 200: return "OK"; case 206: return "Partial Content"; case 304: return "Not Modified"; case 400: return "Bad Request"; case 403: return "Forbidden"; case 404: return "Not Found"; case 409: return "Conflict"; case 413: return "Too Large"; case 416: return "Bad Range"; case 431: return "Too Large"; case 500: return "Error"; case 503: return "Busy"; case 507: return "No Space"; } return "Status"; }
static void answer(Conn& c, int code, const char* type, long len) {
  char b[160]; snprintf(b, sizeof b, "HTTP/1.1 %d %s\r\nConnection: %s\r\n", code, reason(code), c.keep ? "keep-alive" : "close"); c.hdr = b;
  if (type) { c.hdr += "Content-Type: "; c.hdr += type; c.hdr += "\r\n"; } if (len >= 0) { snprintf(b, sizeof b, "Content-Length: %ld\r\n", len); c.hdr += b; } c.hdr += extra; c.hdr += "\r\n"; extra = String(); c.at = 0; c.st = S_SEND; server.lastMs = c.t = millis(); server.served++;
}
static void refuse(Conn& c, int code) { c.keep = false; cur = &c; char b[48]; snprintf(b, sizeof b, "{\"error\":\"%s\"}", reason(code)); server.send(code, "application/json", b); cur = nullptr; }

// Відіслати, скільки візьме сокет. true — відповідь пішла вся
static bool put(Conn& c, const void* d, size_t n, size_t& at) {
  while (at < n) { const int k = send(c.fd, (const char*)d + at, min<size_t>(n - at, 8192), MSG_NOSIGNAL); if (k > 0) { at += k; c.t = millis(); continue; } if (k < 0 && again()) return false; server.dropped++; drop(c); return false; } return true;
}
static void finish(Conn& c) {
  if (c.wsUp) { clean(c); c.st = S_WS; ws.open(&c - cs); return; }
  const bool k = c.keep; const size_t left = c.need; clean(c); c.need = left; if (k) { c.st = S_HEAD; if (!c.len) { free(c.in); c.in = nullptr; c.cap = 0; } } else { shutdown(c.fd, SHUT_WR); c.st = S_LINGER; c.t = millis(); }
}
static bool pump(Conn& c) {
  size_t h = c.hdr.length(); if (c.at < h) { if (!put(c, c.hdr.c_str(), h, c.at)) return false; }
  size_t a = c.at - h; if (c.mem) { const bool all = put(c, c.mem, c.memLen, a); if (c.st == S_FREE) return false; c.at = h + a; if (!all) return false; }
  else if (c.out.length()) { const bool all = put(c, c.out.c_str(), c.out.length(), a); if (c.st == S_FREE) return false; c.at = h + a; if (!all) return false; }
  else for (int turn = 0; c.fileLeft || c.cAt < c.cLen; turn++) {
    if (c.cAt >= c.cLen) { if (turn > 3) return false; if (!c.chunk) c.chunk = (uint8_t*)mem(BLOCK); c.cLen = c.chunk ? c.file.read(c.chunk, min<size_t>(BLOCK, c.fileLeft)) : 0; c.cAt = 0; if (c.cLen <= 0) { drop(c); return false; } c.fileLeft -= c.cLen; }      // не більше чотирьох шматків поспіль: інші теж чекають
    size_t k = c.cAt; const bool all = put(c, c.chunk, c.cLen, k); if (c.st == S_FREE) return false; c.cAt = k; if (!all) return false;
  }
  finish(c); return true;
}

// ── Запит ────────────────────────────────────────────────────────────────────
static const char* header(char* h, const char* name) {              // h — усі заголовки, рядки вже розділено нулями
  const size_t l = strlen(name); for (char* p = h; *p; p += strlen(p) + 1) if (!strncasecmp(p, name, l) && p[l] == ':') { p += l + 1; while (*p == ' ') p++; return p; } return nullptr;
}
static bool sameHost(const char* origin, const char* host) { const char* p = strstr(origin, "://"); return p && host && !strcasecmp(p + 3, host); }
static void parse(Conn& c, int headLen, WebFn missing) {            // у c.in лежить цілий заголовок
  char* h = c.in; h[headLen - 2] = 0; for (int i = 0; i + 1 < headLen - 1; i++) if (h[i] == '\r' && h[i + 1] == '\n') { h[i] = 0; memmove(h + i + 1, h + i + 2, headLen - i - 2); headLen--; }      // «\r\n» → нуль: рядки стають звичайними рядками C
  char* line = h; char* rest = h + strlen(h) + 1; char* sp = strchr(line, ' '); char* sp2 = sp ? strchr(sp + 1, ' ') : nullptr; if (!sp2) { refuse(c, 400); return; } *sp = *sp2 = 0;
  c.method = !strcmp(line, "GET") ? WEB_GET : !strcmp(line, "POST") ? WEB_POST : 0; char* q = strchr(sp + 1, '?'); if (q) *q++ = 0; c.path = unescape(sp + 1, strlen(sp + 1)); c.query = q ? q : "";
  const char* v = header(rest, "Connection"); c.keep = !(v && !strncasecmp(v, "close", 5)) && strcmp(sp2 + 1, "HTTP/1.0"); v = header(rest, "Content-Length"); const long n = v ? atol(v) : 0; c.need = n > 0 ? n : 0;
  if ((v = header(rest, "If-None-Match")) && strlen(v) < 60) c.tag = v;
  if ((v = header(rest, "Range")) && !strncmp(v, "bytes=", 6) && isdigit((uint8_t)v[6])) { c.range = true; c.ra = strtoul(v + 6, nullptr, 10); const char* d = strchr(v, '-'); c.rb = d && isdigit((uint8_t)d[1]) ? strtoul(d + 1, nullptr, 10) : (size_t)-1; }
  const char *origin = header(rest, "Origin"), *host = header(rest, "Host"), *key = header(rest, "Sec-WebSocket-Key"), *expect = header(rest, "Expect"); const bool foreign = origin && strcmp(origin, "null") && !sameHost(origin, host);
  if (!c.method) { refuse(c, 400); return; } if (foreign && (key || c.method == WEB_POST)) { refuse(c, 403); return; }      // чужий сайт у браузері не має керувати приставкою
  if (key) {
    if (!ws.path || c.path != ws.path) { refuse(c, 404); return; } char s[100]; snprintf(s, sizeof s, "%.40s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key); uint8_t d[20]; sha1((uint8_t*)s, strlen(s), d);
    c.wsUp = true; c.keep = true; c.hdr = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "; c.hdr += base64(d, 20); c.hdr += "\r\n\r\n"; c.at = 0; c.st = S_SEND; c.t = millis(); return;
  }
  c.r = nullptr; for (int i = 0; i < nr; i++) if (rt[i].method == c.method && c.path == rt[i].path) { c.r = &rt[i]; break; }
  if (expect && c.need) { size_t z = 0; put(c, "HTTP/1.1 100 Continue\r\n\r\n", 25, z); if (c.st == S_FREE) return; }
  if (!c.r) { cur = &c; extra = String(); if (missing) missing(); cur = nullptr; if (c.st == S_HEAD) refuse(c, 404); if (c.need) c.keep = false; return; }
  if (c.r->where) {                                                 // файл: спершу під тимчасовою назвою, щоб обірване не зіпсувало старе
    cur = &c; extra = String(); c.upTo = c.r->where(c.need); cur = nullptr; if (c.st == S_SEND) { c.keep = false; return; } if (!c.upTo.length()) { refuse(c, 400); return; }
    const int s = c.upTo.lastIndexOf('/'); char t[16]; snprintf(t, sizeof t, ".up%d", (int)(&c - cs)); c.upTmp = c.upTo.substring(0, s + 1) + t; c.up = LittleFS.open(c.upTmp.c_str(), "w"); c.ok = c.up; c.st = S_FILE; return;
  }
  if (c.need > BODY_MAX) { refuse(c, 413); return; } if (c.need) c.body.reserve(c.need); c.st = S_BODY;
}
static void take(Conn& c, const char* d, size_t n) {                 // шматок тіла
  if (c.st == S_BODY) { c.body.concat(d, n); c.need -= n; return; }
  if (c.ok && c.up.write((const uint8_t*)d, n) != n) c.ok = false; c.need -= n;      // місце скінчилось — дочитуємо, щоб браузер почув відповідь
}
static void complete(Conn& c) {                                     // запит прийшов увесь
  cur = &c; extra = String();
  if (c.st == S_FILE) {
    if (c.up) { c.up.close(); c.up = File(); if (c.ok) { LittleFS.remove(c.upTo.c_str()); c.ok = LittleFS.rename(c.upTmp.c_str(), c.upTo.c_str()); } if (!c.ok) LittleFS.remove(c.upTmp.c_str()); } fsInvalidate(); c.r->done(c.ok);
  } else c.r->fn();
  cur = nullptr; if (c.st != S_SEND) refuse(c, 500);
}
static void frame(Conn& c) {                                        // усі цілі кадри WebSocket, що вже в c.in
  for (;;) {
    if (c.len < 2) return; uint8_t* p = (uint8_t*)c.in; size_t n = p[1] & 127, h = 2; if (n == 126) { if (c.len < 4) return; n = p[2] << 8 | p[3]; h = 4; } if (!(p[1] & 128) || n == 127 || n > 2000) { drop(c); return; }
    if (c.len < (int)(h + 4 + n)) return; uint8_t* m = p + h; char* d = (char*)p + h + 4; for (size_t i = 0; i < n; i++) d[i] ^= m[i & 3]; const uint8_t op = p[0] & 15; const char after = d[n]; d[n] = 0;
    if (op == 8) { const uint8_t bye[2] = {0x88, 0}; size_t z = 0; put(c, bye, 2, z); drop(c); return; } if (op == 1 && ws.msg) ws.msg(&c - cs, d, n); if (op == 9 && !c.chunk && n < 126) { c.chunk = (uint8_t*)mem(n + 2); if (c.chunk) { c.chunk[0] = 0x8A; c.chunk[1] = n; memcpy(c.chunk + 2, d, n); c.cLen = n + 2; c.cAt = 0; } }
    if (c.st != S_WS) return; d[n] = after; const int used = h + 4 + n; memmove(c.in, c.in + used, c.len - used); c.len -= used;
  }
}
static void feed(Conn& c, WebFn missing) {                          // розібрати все, що вже прийшло
  while (c.st == S_HEAD || c.st == S_BODY || c.st == S_FILE) {
    if (c.st == S_HEAD) {
      if (!c.len) return; c.in[c.len] = 0; char* e = strstr(c.in, "\r\n\r\n"); if (!e) { if (c.len >= HEAD_MAX || memchr(c.in, 0, c.len)) refuse(c, 431); return; }
      const int all = e - c.in + 4, more = c.len - all; char* tail = more ? (char*)mem(more) : nullptr; if (more && !tail) { refuse(c, 503); return; } if (more) memcpy(tail, c.in + all, more);
      parse(c, all, missing); if (c.st == S_FREE) { free(tail); return; } if (more) memcpy(c.in, tail, more); c.len = more; free(tail); if (c.st == S_SEND && !c.keep) c.len = 0;
    }
    if (c.st == S_BODY || c.st == S_FILE) { const int k = min<size_t>(c.need, c.len); if (k) { take(c, c.in, k); memmove(c.in, c.in + k, c.len - k); c.len -= k; } if (c.need) return; complete(c); }
    if (c.st == S_SEND && !pump(c)) return;
  }
  if (c.st == S_WS) frame(c);
}
static void readable(Conn& c, WebFn missing) {
  if (c.st == S_FILE || c.st == S_BODY || c.st == S_LINGER) {        // великі шматки — повз c.in
    for (int turn = 0; turn < 4; turn++) {
      const int k = recv(c.fd, (char*)block, c.st == S_LINGER ? BLOCK : min<size_t>(BLOCK, c.need), 0); if (k < 0 && again()) return; if (k <= 0) { if (c.st != S_LINGER) server.dropped++; drop(c); return; }
      if (c.st == S_LINGER) { c.need -= min<size_t>(c.need, k); if (c.need) c.t = millis(); continue; } c.t = millis();      // відмовили, а браузер ще шле файл: дослухаємо, щоб він прочитав відповідь
      take(c, (char*)block, k); if (!c.need) { complete(c); if (c.st == S_SEND) pump(c); if (c.st == S_HEAD) feed(c, missing); return; }
    } return;
  }
  if (c.len + 256 > c.cap - 1) { const int cap = c.cap ? min(c.cap * 2, HEAD_MAX + 257) : 1024; if (c.len >= cap - 1) { refuse(c, 431); return; } char* b = (char*)mem(cap); if (!b) { drop(c); return; } if (c.len) memcpy(b, c.in, c.len); free(c.in); c.in = b; c.cap = cap; }
  const int k = recv(c.fd, c.in + c.len, c.cap - 1 - c.len, 0); if (k < 0 && again()) return; if (k <= 0) { drop(c); return; } c.len += k; c.t = millis(); feed(c, missing);
}

// ── Сервер ───────────────────────────────────────────────────────────────────
void Httpd::on(const char* path, uint8_t method, WebFn fn) { if (nr < ROUTES) rt[nr++] = {path, method, fn, nullptr, nullptr}; }
void Httpd::onUpload(const char* path, String (*where)(size_t), void (*done)(bool)) { if (nr < ROUTES) rt[nr++] = {path, WEB_POST, nullptr, where, done}; }
void Httpd::onSocket(const char* path, void (*open)(int), void (*msg)(int, char*, size_t), void (*idle)(int), void (*bye)(int)) { ws = {path, open, msg, idle, bye}; }
bool Httpd::begin(uint16_t port) {
  if (ls >= 0) return true; if (!cs) cs = new (std::nothrow) Conn[CONNS]; if (!block) block = (uint8_t*)malloc(BLOCK); if (!cs || !block) return false;
  ls = socket(AF_INET, SOCK_STREAM, 0); if (ls < 0) return false; int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); nonblock(ls);
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_ANY); if (bind(ls, (sockaddr*)&a, sizeof a) || listen(ls, 6)) { close(ls); ls = -1; return false; } return true;
}
void Httpd::stop() { if (cs) for (int i = 0; i < CONNS; i++) drop(cs[i]); if (ls >= 0) close(ls); ls = -1; }
int Httpd::clients() const { int n = 0; if (cs) for (int i = 0; i < CONNS; i++) n += cs[i].st != S_FREE; return n; }
void Httpd::poll(uint32_t waitMs) {
  if (ls < 0) { if (waitMs) vTaskDelay(pdMS_TO_TICKS(waitMs)); return; }
  fd_set r, w; FD_ZERO(&r); FD_ZERO(&w); FD_SET(ls, &r); int top = ls;
  for (int i = 0; i < CONNS; i++) { Conn& c = cs[i]; if (c.st == S_FREE) continue; top = max(top, c.fd); if (c.st == S_SEND || (c.st == S_WS && c.chunk)) FD_SET(c.fd, &w); if (c.st != S_SEND) FD_SET(c.fd, &r); }
  timeval tv = {(long)(waitMs / 1000), (long)(waitMs % 1000 * 1000)}; const int n = select(top + 1, &r, &w, nullptr, &tv); if (n < 0) { if (waitMs) vTaskDelay(1); return; }
  if (n > 0 && FD_ISSET(ls, &r)) for (int k = 0; k < 4; k++) {
    const int fd = accept(ls, nullptr, nullptr); if (fd < 0) break;
    Conn* s = nullptr; for (int i = 0; i < CONNS && !s; i++) if (cs[i].st == S_FREE) s = &cs[i];
    if (!s) for (int i = 0; i < CONNS; i++) { Conn& c = cs[i]; if ((c.st == S_HEAD && !c.len) || c.st == S_LINGER) if (!s || (int32_t)(c.t - s->t) < 0) s = &c; }      // місце — від того, хто мовчить найдовше
    if (!s) { close(fd); refused++; continue; } drop(*s); int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); nonblock(fd); s->fd = fd; s->st = S_HEAD; s->t = millis(); FD_CLR(fd, &r); FD_CLR(fd, &w);
  }
  const uint32_t now = millis();
  for (int i = 0; i < CONNS; i++) {
    Conn& c = cs[i]; if (c.st == S_FREE) continue; const bool rd = n > 0 && FD_ISSET(c.fd, &r), wr = n > 0 && FD_ISSET(c.fd, &w);
    if (wr && c.st == S_SEND) { if (pump(c) && c.len && c.st == S_HEAD) feed(c, missing); }
    else if (wr && c.st == S_WS && c.chunk) { size_t a = c.cAt; const bool all = put(c, c.chunk, c.cLen, a); if (c.st == S_FREE) continue; c.cAt = a; if (all) { free(c.chunk); c.chunk = nullptr; } }
    if (rd && c.st != S_FREE && c.st != S_SEND) readable(c, missing);
    if (c.st == S_WS && !c.chunk && ws.idle) ws.idle(i);
    if (c.st == S_FREE) continue; const uint32_t quiet = now - c.t; if ((int32_t)quiet < 0) continue;
    if (c.st == S_WS) { if (quiet > 12000 && !c.chunk) { c.chunk = (uint8_t*)mem(2); if (c.chunk) { c.chunk[0] = 0x89; c.chunk[1] = 0; c.cLen = 2; c.cAt = 0; } } if (quiet > 40000) drop(c); }      // «ти ще тут?» — браузер відповідає сам
    else if (quiet > (c.st == S_LINGER ? 800u : c.st == S_HEAD && !c.len ? 30000u : 12000u)) { if (c.st != S_LINGER && !(c.st == S_HEAD && !c.len)) dropped++; drop(c); }
  }
}

// ── Для обробників ───────────────────────────────────────────────────────────
String Httpd::arg(const char* name) { String v; if (!cur) return v; if (!strcmp(name, "plain")) return cur->body; param(cur->query, name, &v); return v; }
bool Httpd::hasArg(const char* name) { return cur && (strcmp(name, "plain") ? param(cur->query, name, nullptr) : cur->body.length() > 0); }
void Httpd::sendHeader(const char* name, const String& value) { extra += name; extra += ": "; extra += value; extra += "\r\n"; }
bool Httpd::fresh(const char* tag) {
  if (!cur || cur->st == S_SEND) return false; char b[48]; snprintf(b, sizeof b, "\"%s\"", tag); sendHeader("ETag", b);
  if (cur->tag.indexOf(tag) < 0) return false; answer(*cur, 304, nullptr, -1); return true;
}
void Httpd::send(int code, const char* type, const String& body) { if (!cur || cur->st == S_SEND) return; Conn& c = *cur; const size_t n = body.length(); answer(c, code, type, n); if (n && n < 1200) c.hdr += body; else c.out = body; }      // коротке — одним пакетом із заголовком
void Httpd::sendMem(int code, const char* type, const void* data, size_t n) { if (!cur || cur->st == S_SEND) return; answer(*cur, code, type, n); cur->mem = (const uint8_t*)data; cur->memLen = n; }
void Httpd::sendFile(File f, const char* type) {
  if (!cur || cur->st == S_SEND) { f.close(); return; } Conn& c = *cur; const size_t all = f.size(); size_t a = 0, n = all; int code = 200; char b[64]; sendHeader("Accept-Ranges", "bytes");
  if (c.range) { if (c.ra >= all) { f.close(); snprintf(b, sizeof b, "bytes */%u", (unsigned)all); sendHeader("Content-Range", b); send(416, "text/plain", ""); return; } a = c.ra; n = min(all - 1, c.rb) - a + 1; code = 206; snprintf(b, sizeof b, "bytes %u-%u/%u", (unsigned)a, (unsigned)(a + n - 1), (unsigned)all); sendHeader("Content-Range", b); f.seek(a); }
  answer(c, code, type, n); c.file = f; c.fileLeft = n;
}
void Httpd::flush() { if (!cur) return; Conn& c = *cur; c.keep = false; for (int i = 0; i < 100 && c.st == S_SEND; i++) { if (pump(c)) break; vTaskDelay(pdMS_TO_TICKS(5)); } }
bool Httpd::socketSend(int id, const uint8_t* d, size_t n, bool text) {
  if (!cs || id < 0 || id >= CONNS || cs[id].st != S_WS || cs[id].chunk || n > 60000) return false; Conn& c = cs[id]; uint8_t* b = (uint8_t*)mem(n + 4); if (!b) return false; int h = 2; b[0] = text ? 0x81 : 0x82; if (n < 126) b[1] = n; else { b[1] = 126; b[2] = n >> 8; b[3] = n; h = 4; } memcpy(b + h, d, n);
  size_t a = 0; const uint32_t was = c.t; const bool all = put(c, b, n + h, a); if (c.st == S_FREE) { free(b); return false; } c.t = was; if (all) free(b); else { c.chunk = b; c.cLen = n + h; c.cAt = a; } return true;      // тиша рахується за тим, що чути від браузера
}
