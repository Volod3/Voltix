// GameOS — ліміти асистентів (див. ai_limit.h)
#include "../voltix.h"
#include "ai.h"
#include "net.h"
#include "ai_limit.h"
#include <time.h>
struct Lim { int32_t left = -1, all = -1; uint32_t tillE = 0, tillMs = 0; uint16_t used = 0, day = 0; uint8_t month = 255; };      // month — скільки % місячного запасу лишилось
static const int N = 12; static Lim L[N]; static volatile bool dirty = false; static bool loaded = false;
static const char* const PATH = "/ai/limits.txt";
static uint32_t epoch() { return netTimeValid() ? (uint32_t)time(nullptr) : 0; }

// Тихоокеанський час: денні ліміти Google оновлюються опівночі там. Літній час — з другої неділі березня до першої неділі листопада
static uint32_t dayOf(int y, int m, int d) { y -= m <= 2; const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468; }
static uint32_t sunday(int y, int m, int nth) { const uint32_t f = dayOf(y, m, 1); return f + (10 - f % 7) % 7 + (nth - 1) * 7; }      // 1970-01-01 — четвер, тож неділя — день із залишком 3
static int pacific(uint32_t e) { struct tm t; const time_t x = e; gmtime_r(&x, &t); const int y = t.tm_year + 1900; return e >= sunday(y, 3, 2) * 86400 + 10 * 3600 && e < sunday(y, 11, 1) * 86400 + 9 * 3600 ? 7 : 8; }
static int shiftOf(int bot, uint32_t e) { return aiBot(bot).prov == AP_GOOGLE ? pacific(e) * 3600 : 0; }
static uint16_t today(int bot) { const uint32_t e = epoch(); return e ? (e - shiftOf(bot, e)) / 86400 : 0; }

static void load() {
  if (loaded) return; loaded = true; File f = LittleFS.open(PATH, "r"); if (!f) return;
  while (f.available()) { const String s = f.readStringUntil('\n'); int b; unsigned t, u, d; int l, a, m; if (sscanf(s.c_str(), "%d %u %u %u %d %d %d", &b, &t, &u, &d, &l, &a, &m) == 7 && b >= 0 && b < N) { L[b].tillE = t; L[b].used = u; L[b].day = d; L[b].left = l; L[b].all = a; L[b].month = m; } }
}
void aiLimSave() {
  if (!dirty) return; dirty = false; File f = LittleFS.open(PATH, "w"); if (!f) return;
  for (int i = 0; i < N; i++) if (L[i].tillE || L[i].used || L[i].left >= 0 || L[i].all >= 0 || L[i].month < 255) f.printf("%d %u %u %u %d %d %d\n", i, (unsigned)L[i].tillE, L[i].used, L[i].day, (int)L[i].left, (int)L[i].all, L[i].month);
}
static void newDay(int b) { const uint16_t d = today(b); if (d && L[b].day != d) { if (L[b].day) { L[b].used = 0; L[b].left = -1; } L[b].day = d; } }

// «7m12.5s», «34s», «120ms», «1h2m» → секунди
static int span(const char* s) { float v = 0; while (isdigit((uint8_t)*s)) { char* e; const float x = strtof(s, &e); s = e; if (!strncmp(s, "ms", 2)) { v += x / 1000; s += 2; } else if (*s == 'h') { v += x * 3600; s++; } else if (*s == 'm') { v += x * 60; s++; } else { v += x; if (*s == 's') s++; break; } } return (int)ceilf(v); }

void aiLimHeader(int b, const char* l) {
  if (b < 0 || b >= N) return; const char* c = strchr(l, ':'); if (!c) return; const char* v = c + 1; while (*v == ' ') v++; if (!isdigit((uint8_t)*v)) return;
  auto in = [&](const char* w) { const char* p = strstr(l, w); return p && p < c; }; const long x = atol(v); if (in("reset")) return;
  const bool rem = in("remaining");
  if (in("token")) { static long all = 0; if (!in("month")) return; if (!rem) all = x; else if (all > 0) { L[b].month = constrain((int)(x / (all / 100 + 1)), 0, 100); dirty = true; } return; }
  if (in("minute") || in("second") || aiPaid(aiBot(b).prov)) return;        // хвилинні лічильники людині нічого не кажуть
  (rem ? L[b].left : L[b].all) = x; dirty = true;
}
int aiLimHit(int b, int retryS, const char* t) {
  int w = retryS; bool day = false; if (!t) t = "";
  for (const char* k : {"PerDay", "per day", "per-day", "daily"}) day = day || strstr(t, k);
  if (w <= 0) for (const char* k : {"\"retryDelay\"", "try again in ", "retry in "}) if (const char* p = strstr(t, k)) { p += strlen(k); while (*p && !isdigit((uint8_t)*p)) p++; w = span(p); if (w > 0) break; }
  const uint32_t e = epoch(); const AiProv p = aiBot(b).prov;
  if (day && e && (p == AP_GOOGLE || p == AP_OPENROUTER)) { const uint32_t s = shiftOf(b, e); w = 86400 - (e - s) % 86400 + 30; }      // тут «за день» рахують від півночі, а не від першого запитання
  if (w <= 0) w = day ? 3600 : 30; w = min(w, 90000);
  if (b >= 0 && b < N) {
    if (day) { L[b].left = 0; if (const char* q = strstr(t, "imit: ")) L[b].all = atol(q + 6); else if (const char* q = strstr(t, "Limit ")) { const long a = atol(q + 6); if (a > 0 && a < 100000 && !strstr(t, "tokens per day")) L[b].all = a; } }
    L[b].tillMs = (millis() + w * 1000u) | 1; L[b].tillE = e ? e + w : 0; dirty = true;
  }
  return w;
}
void aiLimDone(int b) { if (b < 0 || b >= N) return; load(); newDay(b); L[b].used++; L[b].tillE = L[b].tillMs = 0; dirty = true; }
int aiLimWait(int b) {
  if (b < 0 || b >= N) return 0; load(); Lim& l = L[b]; const uint32_t e = epoch(); int w = 0;
  if (l.tillE && e) w = (int32_t)(l.tillE - e); else if (l.tillMs) w = (int32_t)(l.tillMs - millis()) / 1000;
  if (w > 0) return w; if (l.tillE && !e) return 0; if (l.tillE || l.tillMs) { l.tillE = l.tillMs = 0; l.left = -1; dirty = true; } return 0;
}
static void clockAt(uint32_t e, char* o, size_t n) { const time_t x = e; struct tm t; localtime_r(&x, &t); const int h = vs.clock24 ? t.tm_hour : (t.tm_hour % 12 ? t.tm_hour % 12 : 12); snprintf(o, n, "%d:%02d", h, t.tm_min); }
static void spanText(int s, char* o, size_t n) { if (s < 100) snprintf(o, n, "%d s", s); else if (s < 5400) snprintf(o, n, "%d min", (s + 59) / 60); else snprintf(o, n, "%d h", (s + 1800) / 3600); }
bool aiLimText(int b, char* o, size_t n) {
  *o = 0; if (b < 0 || b >= N) return false; const int w = aiLimWait(b); newDay(b); const Lim& l = L[b]; char a[16], c[12];
  if (w) { spanText(w, a, sizeof a); const uint32_t e = epoch(); if (w >= 100 && e) { clockAt(e + w, c, sizeof c); snprintf(o, n, "limit: back at %s, in %s", c, a); } else snprintf(o, n, "limit: wait %s", a); return true; }
  if (l.left >= 0 && l.all > 0) snprintf(o, n, "%d of %d left today", (int)l.left, (int)l.all);
  else if (l.all > 0 && l.used) snprintf(o, n, "%d of %d left today", max(0, (int)l.all - l.used), (int)l.all);
  else if (l.month <= 100) snprintf(o, n, "%d%% of this month left", l.month);
  else if (aiBot(b).prov == AP_FREE) snprintf(o, n, "1 answer in 45 seconds");
  else if (l.used) snprintf(o, n, l.used == 1 ? "1 answer today" : "%d answers today", l.used); else return false;
  return true;
}
void aiLimShort(int b, char* o, size_t n) {
  const int w = aiLimWait(b); const Lim& l = L[b]; const uint32_t e = epoch();
  if (w >= 100 && e) clockAt(e + w, o, n); else if (w) snprintf(o, n, w < 100 ? "%d s" : "%d min", w < 100 ? w : (w + 59) / 60);
  else if (l.left >= 0) snprintf(o, n, "%d left", (int)l.left); else strlcpy(o, "ready", n);
}
