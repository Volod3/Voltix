// Voltix — друзі поруч (див. link.h)
#include "../voltix.h"
#include "link.h"
#include "now.h"
#include "net.h"
#include "disks.h"
#include "board.h"
#include <time.h>

enum : uint8_t { L_HELLO = 1, L_HERE, L_ACK,                                                                       // без гарантії
                 L_FREQ = 10, L_FOK, L_FNO, L_MSG, L_WAVE, L_OFFER, L_TAKE, L_NO, L_END, L_RESULT, L_STOP,         // з підтвердженням: перший байт — номер
                 L_DATA = 40, L_DACK };
static uint32_t stamp(uint32_t t) { return t ? t : 1; }      // 0 — «не було»; «now | 1» давало мітку з майбутнього, і різниця часу ставала величезною
static const int MAXP = 8, D = 228, W = 16, RXN = HAS_PSRAM ? 40 : 20, MSGN = HAS_PSRAM ? 60 : 12; static const uint32_t LOG_MAX = HAS_PSRAM ? 16000 : 4000, SEEN = 4500;
static LinkPeer peers[MAXP]; static int nPeers = 0; static bool loaded = false, appOpen = false, backOpen = false; static char myName[17] = "";
uint32_t linkGen = 0, linkWaveT = 0; char linkWaveWho[17] = ""; LinkXfer linkX = {}; uint8_t linkFrom[6] = {};
void friendsRead();                                          // friends_app.cpp: відкрити Friends на розмові з linkFrom

// ── Прийом: колбек кладе, linkLoop() розбирає ────────────────────────────────
struct Rx { uint8_t mac[6], len, d[250]; }; static Rx* rx = nullptr; static volatile uint8_t rh = 0, rt = 0;
static void onRx(const uint8_t* mac, const uint8_t* d, int n) { const uint8_t k = (rh + 1) % RXN; if (!rx || k == rt || n > 250) return; Rx& r = rx[rh]; memcpy(r.mac, mac, 6); memcpy(r.d, d, n); r.len = n; rh = k; }
static bool put(const uint8_t* mac, uint8_t type, const void* d, int n) { uint8_t b[250] = {'G', 'O', NOW_LINK, type}; if (n > 246) return false; if (n) memcpy(b + 4, d, n); return nowSend(mac, b, n + 4); }

// ── Друзі на диску ───────────────────────────────────────────────────────────
static const char F_FRIENDS[] = "/.friends", DIR_CHAT[] = "/.chats";
static void hex(const uint8_t* m, char* o) { sprintf(o, "%02X%02X%02X%02X%02X%02X", m[0], m[1], m[2], m[3], m[4], m[5]); }
static void clean(char* s) { for (char* c = s; *c; c++) if ((uint8_t)*c < 32) *c = ' '; int n = strlen(s); while (n && s[n - 1] == ' ') s[--n] = 0; while (n && ((uint8_t)s[n - 1] & 0xC0) == 0x80) { int k = n - 1; while (k && ((uint8_t)s[k] & 0xC0) == 0x80) k--; const uint8_t c = s[k]; const int need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2; if (n - k == need) break; s[n = k] = 0; } if (n && (uint8_t)s[n - 1] >= 0xC0) s[n - 1] = 0; }      // без обрізаних навпіл літер
static void load() {
  if (loaded) return; loaded = true; const uint8_t* m = nowMac(); snprintf(myName, sizeof myName, "%s %02X", HAS_PSRAM ? "Ultra" : "Voltix", m[5]);
  File f = LittleFS.open(F_FRIENDS, "r"); if (!f) return;
  while (f.available()) {
    String s = f.readStringUntil('\n'); const char* c = s.c_str(); if (!strncmp(c, "me ", 3)) { if (c[3]) strlcpy(myName, c + 3, sizeof myName); continue; }
    unsigned v[6]; if (nPeers >= MAXP || strlen(c) < 16 || sscanf(c, "%2x%2x%2x%2x%2x%2x", v, v + 1, v + 2, v + 3, v + 4, v + 5) != 6) continue;
    LinkPeer& p = peers[nPeers++]; p = {}; for (int i = 0; i < 6; i++) p.mac[i] = v[i]; p.ultra = c[13] == 'U'; strlcpy(p.name, c + 15, sizeof p.name); p.friendly = true;
  }
  f.close();
}
static void store() { File f = LittleFS.open(F_FRIENDS, "w"); if (!f) return; f.printf("me %s\n", myName); for (int i = 0; i < nPeers; i++) if (peers[i].friendly) { char h[14]; hex(peers[i].mac, h); f.printf("%s %c %s\n", h, peers[i].ultra ? 'U' : 'L', peers[i].name); } f.close(); }
const char* linkName() { load(); return myName; }
void linkRename(const char* s) { load(); if (!*s) return; strlcpy(myName, s, sizeof myName); clean(myName); store(); }
int linkCount() { load(); return nPeers; }
LinkPeer* linkPeer(int i) { return i >= 0 && i < nPeers ? &peers[i] : nullptr; }
LinkPeer* linkFind(const uint8_t* m) { for (int i = 0; i < nPeers; i++) if (!memcmp(peers[i].mac, m, 6)) return &peers[i]; return nullptr; }
bool linkOnline(const LinkPeer& p) { return p.seen && millis() - p.seen < SEEN; }
int linkUnread() { int n = 0; for (int i = 0; i < nPeers; i++) n += peers[i].unread + peers[i].asks; return n + (linkX.st == LX_OFFER); }

// ── Надсилання з підтвердженням ──────────────────────────────────────────────
struct Out { uint8_t mac[6], type, len, tries; uint8_t d[186]; uint32_t born, next; }; static Out ob[HAS_PSRAM ? 8 : 5]; static uint8_t seqN = 0;      // type 0 — вільно
static uint8_t post(const uint8_t* mac, uint8_t type, const void* d, int n) {      // → номер, 0 — черга повна
  for (Out& o : ob) if (!o.type) { if (!seqN) seqN = esp_random(); if (!++seqN) seqN = 1; memcpy(o.mac, mac, 6); o.len = min(n, (int)sizeof o.d - 1) + 1; o.d[0] = seqN; if (n) memcpy(o.d + 1, d, o.len - 1); o.tries = 0; o.born = millis(); o.next = 0; o.type = type; return seqN; } return 0;
}
static void sent(uint8_t type, uint8_t seq, const uint8_t* mac, bool ok);
static void outLoop(uint32_t now) {
  for (Out& o : ob) if (o.type && (int32_t)(now - o.next) >= 0) {
    LinkPeer* p = linkFind(o.mac); if (now - o.born > 20000 || o.tries > 60 || !p) { const uint8_t t = o.type; o.type = 0; sent(t, o.d[0], o.mac, false); continue; }
    if (!linkOnline(*p)) { o.next = now + 60; continue; }      // не чуємо — чекаємо, доки знайдеться на своєму каналі
    if (put(o.mac, o.type, o.d, o.len)) { o.tries++; o.next = now + 90 + esp_random() % 60; }
  }
}

// ── Розмови: файл на друга, на екрані — хвіст ────────────────────────────────
static LinkMsg* msgs = nullptr; static int nMsgs = 0; static uint8_t openMac[6]; static bool chatOpen = false;
static uint32_t epoch() { return netTimeValid() ? (uint32_t)time(nullptr) : 0; }
static void logPath(const uint8_t* mac, char* o) { char h[14]; hex(mac, h); sprintf(o, "%s/%s.txt", DIR_CHAT, h); }
static void logAdd(const uint8_t* mac, char t, uint32_t at, const char* s) {
  char p[32]; logPath(mac, p); LittleFS.mkdir(DIR_CHAT); const uint32_t sz = fsSize(p);
  if (sz > LOG_MAX) { File f = LittleFS.open(p, "r"); const size_t half = LOG_MAX / 2; char* b = (char*)bigAlloc(half + 1); if (f && b) { f.seek(sz - half); const size_t n = f.read((uint8_t*)b, half); f.close(); b[n] = 0; if (char* l = strchr(b, '\n')) { File w = LittleFS.open(p, "w"); if (w) { w.write((uint8_t*)l + 1, b + n - l - 1); w.close(); } } } free(b); }      // стара половина розмови забувається
  File f = LittleFS.open(p, "a"); if (f) { f.printf("%c%u|%s\n", t, (unsigned)at, s); f.close(); }
}
static LinkMsg* show(char t, uint8_t seq, uint32_t at, const char* s) { if (!msgs) return nullptr; if (nMsgs == MSGN) { memmove(msgs, msgs + 1, sizeof(LinkMsg) * (MSGN - 1)); nMsgs--; } LinkMsg& m = msgs[nMsgs++]; m.t = t; m.seq = seq; m.at = at; strlcpy(m.s, s, sizeof m.s); linkGen++; return &m; }
void linkChat(LinkPeer* p) {
  if (!p) { for (int i = 0; i < nMsgs; i++) if (msgs[i].t == '~') msgs[i].t = '!'; chatOpen = false; free(msgs); msgs = nullptr; nMsgs = 0; return; }
  if (!msgs) msgs = (LinkMsg*)bigCalloc(sizeof(LinkMsg) * MSGN); nMsgs = 0; chatOpen = msgs; memcpy(openMac, p->mac, 6); p->unread = 0; if (!msgs) return;
  char path[32]; logPath(p->mac, path); File f = LittleFS.open(path, "r"); if (!f) return; const uint32_t sz = f.size(), tail = MSGN * 90; if (sz > tail) { f.seek(sz - tail); f.readStringUntil('\n'); }
  while (f.available()) { String s = f.readStringUntil('\n'); const char* c = s.c_str(); const char* b = strchr(c, '|'); if (b && (*c == '>' || *c == '<' || *c == '!')) show(*c, 0, strtoul(c + 1, nullptr, 10), b + 1); }
  f.close();
}
int linkMsgs() { return nMsgs; }
const LinkMsg& linkMsg(int i) { return msgs[constrain(i, 0, max(0, nMsgs - 1))]; }
bool linkSay(LinkPeer& p, const char* s) {
  char b[181]; strlcpy(b, s, sizeof b); clean(b); if (!b[0]) return false; const bool wave = !strcmp(b, "*wave*"); const uint8_t q = post(p.mac, wave ? L_WAVE : L_MSG, b, strlen(b)); if (!q) return false;
  if (chatOpen && !memcmp(openMac, p.mac, 6)) show('~', q, epoch(), wave ? "*waves*" : b); return true;
}
void linkClear(LinkPeer& p) { char f[32]; logPath(p.mac, f); LittleFS.remove(f); nMsgs = 0; linkGen++; }
static bool chatWith(const uint8_t* mac) { return chatOpen && !memcmp(openMac, mac, 6); }

// ── Файли ────────────────────────────────────────────────────────────────────
static File xf; static uint8_t* win = nullptr; static uint32_t winMask = 0, xCrc = 0, xWant = 0, sentAt[W], xRx = 0; static uint16_t xBase = 0, xTotal = 0, xLoaded = 0; static uint8_t xId = 0, xEnd = 0; static bool ackNow = false, xEmu = false;
static const char PART[] = "/.link.part";
static uint32_t crcAdd(uint32_t c, const uint8_t* d, size_t n) { c = ~c; while (n--) { c ^= *d++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & -(c & 1)); } return ~c; }
static int partLen(int i) { return i < xTotal - 1 ? D : linkX.size - (uint32_t)(xTotal - 1) * D; }
static void xClose() { if (xf) xf.close(); free(win); win = nullptr; }
static void xFail(const char* why) { const bool in = !linkX.out; xClose(); if (in && linkX.st == LX_TAKE) { LittleFS.remove(PART); fsInvalidate(); } strlcpy(linkX.why, why, sizeof linkX.why); linkX.st = LX_FAIL; linkX.t1 = millis(); }
static bool xStart() { win = (uint8_t*)bigAlloc(D * W); memset(sentAt, 0, sizeof sentAt); winMask = xCrc = 0; xBase = xLoaded = 0; xEnd = 0; linkX.done = 0; linkX.t0 = xRx = millis(); return win; }
const char* linkOffer(LinkPeer& p, const char* path) {
  if (linkX.st == LX_SEND || linkX.st == LX_TAKE || linkX.st == LX_ASKING || linkX.st == LX_OFFER) return "Another file is on its way"; if (!linkOnline(p)) return "Your friend is not here";
  const char* b = strrchr(path, '/'); b = b ? b + 1 : path; const uint32_t n = fsSize(path); if (!n) return "The file is empty"; if (n > (uint32_t)D * 60000 || n > 4000000) return "The file is too big"; if (strlen(b) > 64) return "The name is too long";
  linkX = {}; linkX.out = true; memcpy(linkX.mac, p.mac, 6); strlcpy(linkX.name, b, sizeof linkX.name); strlcpy(linkX.path, path, sizeof linkX.path); linkX.size = n; xTotal = (n + D - 1) / D; xId = esp_random() | 1;
  uint8_t d[80]; d[0] = xId; memcpy(d + 1, &n, 4); strcpy((char*)d + 5, b); if (!post(p.mac, L_OFFER, d, 5 + strlen(b))) { linkX.st = LX_NONE; return "Too much at once"; }
  linkX.st = LX_ASKING; linkX.t0 = millis(); return nullptr;
}
// Куди класти: за розширенням; у вже наявний файл не пишемо ніколи
static void destPath(const char* name, char* o, size_t n) {
  const char* dot = strrchr(name, '.'); const char* e = dot ? dot : ""; bool ap = !strcasecmp(e, ".vap"), game = false;
  if (ap) { File f = LittleFS.open(PART, "r"); char b[401]; const size_t k = f ? f.read((uint8_t*)b, 400) : 0; b[k] = 0; const char* q = strstr(b, "]]"); const char* t = strstr(b, "type = game"); game = t && (!q || t < q); if (f) f.close(); }
  const char* dir = ap ? game ? "/games" : "/apps" : !strcasecmp(e, ".vgm") ? "/games" : !strcasecmp(e, ".hex") ? "/arduboy" : !strcasecmp(e, ".vxi") || !strcasecmp(e, ".bmp") ? "/images" : "/received"; LittleFS.mkdir(dir);
  for (int k = 1; k < 100; k++) { if (k == 1) snprintf(o, n, "%s/%s", dir, name); else snprintf(o, n, "%s/%.*s %d%s", dir, (int)(dot ? dot - name : strlen(name)), name, k, e); if (!LittleFS.exists(o)) return; }
}
void linkAnswer(bool yes) {
  if (linkX.st != LX_OFFER) return; const uint8_t id = xId;
  if (!yes) { post(linkX.mac, L_NO, &id, 1); linkX.st = LX_NONE; return; }
  LittleFS.remove(PART); if (diskFreeFor(PART) < linkX.size + 24576) { post(linkX.mac, L_NO, &id, 1); xFail("Disk is full"); return; }
  xf = LittleFS.open(PART, "w"); if (!xf || !xStart()) { post(linkX.mac, L_NO, &id, 1); xFail(xf ? "Not enough memory" : "Cannot write the file"); return; }
  linkX.st = LX_TAKE; post(linkX.mac, L_TAKE, &id, 1);
}
void linkCancel() {
  if (linkX.st == LX_ASKING || linkX.st == LX_SEND || linkX.st == LX_TAKE) { post(linkX.mac, L_STOP, &xId, 1); xFail("Cancelled"); } else if (linkX.st == LX_OFFER) { linkAnswer(false); return; }
  linkX.st = LX_NONE;
}
static void xSend(uint32_t now) {                               // віддаємо: усе вікно, що ще не підтверджене
  if (xEnd) { if (now - xRx > 12000) xFail("Connection was lost"); return; }
  if (now - xRx > 8000) { post(linkX.mac, L_STOP, &xId, 1); xFail("Connection was lost"); return; }
  for (int i = xBase; i < min<int>(xBase + W, xTotal); i++) {
    const int s = i % W; if (i >= xLoaded) { const int n = partLen(i); if (xf.read(win + s * D, n) != (size_t)n) { post(linkX.mac, L_STOP, &xId, 1); xFail("Cannot read the file"); return; } xCrc = crcAdd(xCrc, win + s * D, n); xLoaded = i + 1; sentAt[s] = 0; }
    if ((winMask >> (i - xBase) & 1) || (sentAt[s] && now - sentAt[s] < 110)) continue;
    uint8_t b[3 + D]; b[0] = xId; b[1] = i; b[2] = i >> 8; memcpy(b + 3, win + s * D, partLen(i)); if (!put(linkX.mac, L_DATA, b, 3 + partLen(i))) break; sentAt[s] = stamp(now);
  }
}
static void xAck() { uint8_t b[7] = {xId, (uint8_t)xBase, (uint8_t)(xBase >> 8)}; memcpy(b + 3, &winMask, 4); put(linkX.mac, L_DACK, b, 7); ackNow = false; }
static void xData(const uint8_t* d, int n, uint32_t now) {
  const int i = d[1] | d[2] << 8; xRx = now; ackNow = true; if (i < xBase || i >= xBase + W || i >= xTotal || n - 3 != partLen(i) || (winMask >> (i - xBase) & 1)) return;
  memcpy(win + i % W * D, d + 3, n - 3); winMask |= 1u << (i - xBase);
  while (winMask & 1) { const int k = partLen(xBase); uint8_t* q = win + xBase % W * D; if (xf.write(q, k) != (size_t)k) { post(linkX.mac, L_STOP, &xId, 1); xFail("Disk is full"); return; } xCrc = crcAdd(xCrc, q, k); linkX.done += k; xBase++; winMask >>= 1; }
}
static void xFinish(uint32_t want) {                              // усе приїхало: звірити й поставити на місце
  if (xf) xf.close(); const bool ok = xBase == xTotal && want == xCrc; char to[160] = ""; if (ok) { destPath(linkX.name, to, sizeof to); }
  const bool put_ = ok && LittleFS.rename(PART, to); uint8_t r[2] = {xId, put_}; post(linkX.mac, L_RESULT, r, 2);
  if (!put_) { xFail(ok ? "Cannot save the file" : "File is damaged, try again"); return; }
  free(win); win = nullptr; if (strstr(to, ".vap")) { extern void luaAppForget(const char*); luaAppForget(strrchr(to, '/') + 1); } strlcpy(linkX.path, to, sizeof linkX.path); fsInvalidate(); linkX.st = LX_DONE; linkX.t1 = millis(); audioEvent(SND_SUCCESS);
}

static void sent(uint8_t type, uint8_t seq, const uint8_t* mac, bool ok) {      // дійшло чи ні
  if (type == L_MSG || type == L_WAVE) {
    if (chatWith(mac)) for (int i = 0; i < nMsgs; i++) if (msgs[i].t == '~' && msgs[i].seq == seq) { msgs[i].t = ok ? '>' : '!'; linkGen++; logAdd(mac, msgs[i].t, msgs[i].at, msgs[i].s); if (ok) audioEvent(SND_NAV); else audioEvent(SND_ERROR); return; }
    if (!ok) { LinkPeer* p = linkFind(mac); char b[48]; snprintf(b, sizeof b, "%s did not get it", p ? p->name : "Friend"); uiToast(b, ICON_CHAT); }
  } else if (!ok && !memcmp(mac, linkX.mac, 6) && ((type == L_OFFER && linkX.st == LX_ASKING) || (type == L_TAKE && linkX.st == LX_TAKE) || (type == L_END && linkX.st == LX_SEND))) xFail("No answer");
}
// ── Знайомство ───────────────────────────────────────────────────────────────
void linkBefriend(LinkPeer& p) { post(p.mac, L_FREQ, myName, strlen(myName)); }
void linkReply(LinkPeer& p, bool yes) { p.asks = false; post(p.mac, yes ? L_FOK : L_FNO, myName, strlen(myName)); if (yes) { p.friendly = true; store(); audioEvent(SND_SUCCESS); } }
void linkForget(LinkPeer& p) { linkClear(p); p.friendly = p.asks = false; p.unread = 0; const int i = &p - peers; if (!linkOnline(p)) { for (int k = i; k < nPeers - 1; k++) peers[k] = peers[k + 1]; nPeers--; } store(); }
static LinkPeer* meet(const uint8_t* mac) {                       // новий сусід: місце чужого, якого давно не чути
  if (LinkPeer* p = linkFind(mac)) return p; LinkPeer* p = nullptr; if (nPeers < MAXP) p = &peers[nPeers++]; else for (int i = 0; i < MAXP; i++) if (!peers[i].friendly && !linkOnline(peers[i])) p = &peers[i];
  if (p) { *p = {}; memcpy(p->mac, mac, 6); } return p;
}
static void hello(const uint8_t* mac, uint8_t type) { uint8_t b[20] = {1, HAS_PSRAM, appOpen}; const int n = strlen(myName); memcpy(b + 3, myName, n); put(mac, type, b, 3 + n); }
static bool firstTime(LinkPeer& p, uint8_t seq) { for (uint8_t s : p.last) if (s == seq) return false; p.last[p.lastN++ % sizeof p.last] = seq; return true; }

static void handle(const Rx& r, uint32_t now) {
  const uint8_t type = r.d[3]; const uint8_t* d = r.d + 4; const int n = r.len - 4; char s[187];
  auto text = [&](int from, size_t cap) { const int k = constrain(n - from, 0, (int)cap - 1); memcpy(s, d + from, k); s[k] = 0; clean(s); return s; };
  if (type == L_HELLO || type == L_HERE) {
    if (n < 4) return; LinkPeer* p = linkFind(r.mac); if (!p && !(appOpen && (type == L_HERE || d[2]))) return;      // чужих показуємо лише на екрані Friends
    if (!p) p = meet(r.mac); if (!p) return; p->seen = stamp(now); p->ultra = d[1]; text(3, sizeof p->name); if (strcmp(p->name, s)) { strcpy(p->name, s); if (p->friendly) store(); }
    if (type == L_HELLO && (appOpen || p->friendly)) hello(r.mac, L_HERE); return;
  }
  LinkPeer* p = linkFind(r.mac); if (type == L_FREQ && !p && appOpen) p = meet(r.mac); if (!p) return; p->seen = stamp(now);
  if (type == L_ACK) { if (n >= 1) for (Out& o : ob) if (o.type && o.d[0] == d[0] && !memcmp(o.mac, r.mac, 6)) { const uint8_t t = o.type; o.type = 0; sent(t, d[0], r.mac, true); } return; }
  const bool mine = !memcmp(r.mac, linkX.mac, 6);
  if (type == L_DATA) { if (mine && linkX.st == LX_TAKE && win && n > 3 && d[0] == xId) xData(d, n, now); return; }
  if (type == L_DACK) {
    if (!mine || linkX.st != LX_SEND || n < 7 || d[0] != xId || xEnd) return; const int b = d[1] | d[2] << 8; if (b < xBase || b > xTotal) return; xRx = now; uint32_t m; memcpy(&m, d + 3, 4); xBase = b; winMask = m; linkX.done = b >= xTotal ? linkX.size : (uint32_t)b * D;
    for (int i = 0; i < W; i++) if (!(m >> i & 1) && (m >> i) > 1) { uint32_t& t = sentAt[(b + i) % W]; if (t && now - t > 25) t = 0; }      // пізніші вже там, а цей ні — загубився
    if (b == xTotal) { uint8_t e[5] = {xId}; memcpy(e + 1, &xCrc, 4); xEnd = post(linkX.mac, L_END, e, 5); } return;
  }
  if (type < L_FREQ || type > L_STOP || n < 1) return; put(r.mac, L_ACK, d, 1); if (!firstTime(*p, d[0])) return; char b[64];
  switch (type) {
    case L_FREQ: text(1, sizeof p->name); if (s[0]) strcpy(p->name, s); if (p->friendly) { post(p->mac, L_FOK, myName, strlen(myName)); break; } p->asks = true; audioEvent(SND_NOTIFY); memcpy(linkFrom, p->mac, 6); if (currentMode != MODE_FRIENDS || ssOn()) { snprintf(b, sizeof b, "%s wants to be friends", p->name); uiNotify(b, ICON_CHAT, 0xFF50A0, friendsRead); } break;
    case L_FOK: if (!p->friendly) { p->friendly = true; p->asks = false; store(); snprintf(b, sizeof b, "You and %s are friends", p->name); audioEvent(SND_SUCCESS); uiNotify(b, ICON_CHECK, 0x10FF30, friendsRead, 2600); } break;
    case L_FNO: snprintf(b, sizeof b, "%s said no", p->name); uiToast(b, ICON_CHAT); break;
    case L_MSG: case L_WAVE: {
      if (!p->friendly) break; if (type == L_WAVE) { strcpy(s, "*waves*"); strlcpy(linkWaveWho, p->name, sizeof linkWaveWho); linkWaveT = stamp(now); } else text(1, 181); const uint32_t at = epoch(); logAdd(p->mac, '<', at, s); audioEvent(SND_NOTIFY); memcpy(linkFrom, p->mac, 6);
      if (chatWith(p->mac)) { show('<', 0, at, s); sysWake(); light(0xA020FF, LF_BEAT, 1500); } else { if (p->unread < 99) p->unread++; snprintf(b, sizeof b, "%s: %.40s", p->name, s); clean(b); uiNotify(type == L_MSG ? b : nullptr, ICON_CHAT, 0xA020FF, friendsRead, 4500); } } break;      // заставку не вимикаємо: сповіщення лягає поверх неї, а A відкриває розмову
    case L_OFFER: {
      if (!p->friendly || n < 8) break; const uint8_t id = d[1]; uint32_t size; memcpy(&size, d + 2, 4); const bool busy = linkX.st == LX_ASKING || linkX.st == LX_OFFER || linkX.st == LX_SEND || linkX.st == LX_TAKE; text(6, 65); for (char* c = s; *c; c++) if (strchr("/\\:*?\"<>|", *c)) *c = '_'; if (s[0] == '.') s[0] = '_';
      if (busy || !s[0] || !size || size > 4000000) { post(p->mac, L_NO, &id, 1); break; }
      linkX = {}; memcpy(linkX.mac, p->mac, 6); strlcpy(linkX.name, s, sizeof linkX.name); linkX.size = size; xTotal = (size + D - 1) / D; xId = id; linkX.t0 = now; linkX.st = LX_OFFER; audioEvent(SND_NOTIFY); memcpy(linkFrom, p->mac, 6);
      if (currentMode != MODE_FRIENDS) { snprintf(b, sizeof b, "%s sends a file: open Friends", p->name); uiNotify(b, ICON_CHAT, 0xFFB000, [] { navGo(MODE_FRIENDS); }, 6000); } else { sysWake(); light(0xFFB000, LF_BEAT, 1500); } } break;
    case L_TAKE: if (mine && linkX.st == LX_ASKING && n > 1 && d[1] == xId) { xf = LittleFS.open(linkX.path, "r"); if (!xf || !xStart()) { post(linkX.mac, L_STOP, &xId, 1); xFail("Cannot read the file"); } else linkX.st = LX_SEND; } break;
    case L_NO: if (mine && linkX.st == LX_ASKING && n > 1 && d[1] == xId) xFail("Your friend said no"); break;
    case L_END: if (mine && linkX.st == LX_TAKE && n > 5 && d[1] == xId) { uint32_t c; memcpy(&c, d + 2, 4); xFinish(c); } break;
    case L_RESULT: if (mine && linkX.st == LX_SEND && n > 2 && d[1] == xId) { if (d[2]) { xClose(); linkX.done = linkX.size; linkX.st = LX_DONE; linkX.t1 = now; audioEvent(SND_SUCCESS); } else xFail("Your friend could not save it"); } break;
    case L_STOP: if (mine && n > 1 && d[1] == xId && (linkX.st == LX_ASKING || linkX.st == LX_OFFER || linkX.st == LX_SEND || linkX.st == LX_TAKE)) xFail("Your friend stopped it"); break;
  }
}

void linkApp(bool open) {
  load(); if (open == appOpen) return; appOpen = open; nowOnRx(true, onRx); if (!rx) rx = (Rx*)bigAlloc(sizeof(Rx) * RXN);
  if (open) { if (!nowOpen(NOW_APP)) { appOpen = false; uiToast("Radio is busy", ICON_RADIO); } } else { linkChat(nullptr); nowClose(NOW_APP); for (int i = nPeers - 1; i >= 0; i--) if (!peers[i].friendly && !peers[i].asks) { for (int k = i; k < nPeers - 1; k++) peers[k] = peers[k + 1]; nPeers--; } }
}
void linkLoop() {
  const uint32_t now = millis(); static uint32_t slowT = 0, helloT = 0, hopT = 0;
  if (now - slowT > 1000) {                                       // у фоні слухаємо лише там, де Wi-Fi і так працює, і лише коли є від кого чекати
    slowT = now; static bool peek = false; if (!peek && now > 4000) { peek = true; load(); } bool any = false; for (int i = 0; i < nPeers; i++) any = any || peers[i].friendly;
    const bool want = any && netState() == NET_CONNECTED; if (want != backOpen || (want && !nowReady())) { nowOnRx(true, onRx); if (want && !rx) rx = (Rx*)bigAlloc(sizeof(Rx) * RXN); if (want) backOpen = nowOpen(NOW_BACK); else { nowClose(NOW_BACK); backOpen = false; } }
  }
  const bool moving = linkX.st == LX_ASKING || linkX.st == LX_SEND || linkX.st == LX_TAKE;
  if (moving && !nowReady()) xFail("Radio is off"); if (!nowReady()) { rt = rh; return; } nowPoll();
  while (rt != rh) { handle(rx[rt], now); rt = (rt + 1) % RXN; }
  if (ackNow && linkX.st == LX_TAKE) xAck(); if (linkX.st == LX_SEND) xSend(now); else if (linkX.st == LX_TAKE && now - xRx > 9000) xFail("Connection was lost"); else if (linkX.st == LX_ASKING && now - linkX.t0 > 60000) { post(linkX.mac, L_STOP, &xId, 1); xFail("No answer"); } else if (linkX.st == LX_OFFER && now - linkX.t0 > 60000) linkX.st = LX_NONE;
  outLoop(now);
  bool waiting = appOpen, near = false; for (Out& o : ob) waiting = waiting || o.type; for (int i = 0; i < nPeers; i++) near = near || linkOnline(peers[i]);
  if (!waiting && !moving) return;
  if (appOpen && nowCanHop() && !near && now - hopT > 130) { static const uint8_t C[] = {1, 6, 11, 1, 6, 11}; hopT = now + esp_random() % 60; const uint8_t k = esp_random() % 19; nowChannel(k < 13 ? k + 1 : C[k - 13]); helloT = 0; }      // нікого не чути — шукаємо на всіх каналах, роутерні частіше
  if (!helloT || now - helloT > (near ? 900u : 60u)) { helloT = stamp(now); hello(nullptr, L_HELLO); }
}
