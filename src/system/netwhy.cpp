// Voltix — мережа: останні запити по кроках і причини невдач людськими словами (див. inet.h)
#include "../config.h"
#include "inet.h"
static NetRec recs[HAS_PSRAM ? 12 : 4]; static uint32_t recN = 0; static const int RECS = sizeof recs / sizeof *recs;
const NetRec* netRec(int i) { return i < 0 || i >= RECS || (uint32_t)i >= recN ? nullptr : &recs[(recN - 1 - i) % RECS]; }
void netNote(const char* host, int code, uint32_t dns, uint32_t link, uint32_t all, uint32_t bytes, int tls, bool warm) {
  NetRec& r = recs[recN % RECS]; r = {}; strlcpy(r.host, host, sizeof r.host); auto u = [](uint32_t v) { return (uint16_t)min<uint32_t>(v, 65535); };
  r.at = millis(); r.code = code; r.dns = u(dns); r.link = u(link); r.all = u(all); r.bytes = bytes; r.tls = tls; r.warm = warm; recN = recN + 1;
}
const char* netWhy(int c, char* b, size_t n) {
  const char* t = c == NE_DNS ? "Can't find the server (DNS)" : c == NE_TCP || c == -1 ? "Server doesn't answer" : c == NE_TLS ? "Secure link failed" : c == NE_MEM || c == -8 ? "Not enough memory" : c == NE_NONET ? "This Wi-Fi has no internet" : c == NE_LOGIN ? "Wi-Fi asks to log in" :
    c >= 300 && c < 400 ? "Moved, going there" : c == NE_FILE ? "File is damaged" : c == NE_DISK ? "Disk is full" : c == NE_BIG ? "Answer is too big" : c == NE_URL ? "Bad address" : c == -11 ? "Server is too slow" : c < 0 ? "Connection was lost" : c == 404 || c == 410 ? "Not there any more" : c == 401 || c == 403 || c == 451 ? "Server refused" : c == 429 ? "Too many requests" : c >= 500 ? "Server is down" : "Server error";
  if (c >= 300) snprintf(b, n, "%s (%d)", t, c); else strlcpy(b, t, n); return b;
}
