// Voltix — інтернет-сервіси (див. inet.h)
#include "../voltix.h"
#include "inet.h"
#include "net.h"
#include "board.h"
#include "disks.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include <new>

WeatherData inetWeather;
RatesData inetRates;
IpData inetIp;
PingData inetPing; NetTest inetTest;
static const char* volatile doing = "";

static volatile InetStatus status[IJ_COUNT];
static char errText[IJ_COUNT][40];
static QueueHandle_t jobs = nullptr;
static uint32_t startT[IJ_COUNT];            // коли запит почався (для таймауту «вічного завантаження»)

static void setErr(InetJob j, const char* e) { strlcpy(errText[j], e, sizeof errText[j]); status[j] = IS_ERROR; }

static int splitUrl(const char* url, char* host, size_t n) {   // → порт; 0 — адреса зіпсована
  const char* p = strstr(url, "://"); if (!p) return 0; p += 3; const size_t k = strcspn(p, "/?#"), h = min(k, strcspn(p, ":")); if (!h || h >= n) return 0;
  memcpy(host, p, h); host[h] = 0; return h < k ? atoi(p + h + 1) : !strncmp(url, "https", 5) ? 443 : 80;
}
int netLink(WiFiClientSecure* tls, WiFiClient* plain, const char* host, uint16_t port, uint32_t ms, uint32_t* dnsMs, uint32_t* linkMs, int* tlsErr) {
  doing = "Looking for the server"; uint32_t t = millis(); IPAddress ip; const bool found = WiFi.hostByName(host, ip); if (dnsMs) *dnsMs = millis() - t; if (!found) return NE_DNS;
  doing = tls ? "Making a secure link" : "Connecting"; t = millis(); const bool ok = tls ? tls->connect(ip, port, host, nullptr, nullptr, nullptr) : plain->connect(ip, port, ms); if (linkMs) *linkMs = millis() - t; doing = "Waiting for the answer"; if (ok) return 0;
  char b[12]; const int e = tls ? tls->lastError(b, sizeof b) : 0; if (tlsErr) *tlsErr = e;
  return e == -0x7F00 || e == -0x0010 || e == -0x2880 ? NE_MEM : e < -1 ? NE_TLS : NE_TCP;                 // −1 — до шифрування не дійшло
}
// Сервер мовчить — він сам чи весь інтернет? Крихітна сторінка Google відповідає 204; інша відповідь — це Wi-Fi показує свою сторінку входу
int netBlame(int code) {
  if (code >= 0 || code == NE_MEM || code <= NE_FILE || netState() != NET_CONNECTED) return code;
  static uint32_t t = 0; static int last = 0; if (t && millis() - t < 15000) return last ? last : code;
  WiFiClient c; int r = NE_NONET; if (!netLink(nullptr, &c, "clients3.google.com", 80, 4000)) {
    c.print("GET /generate_204 HTTP/1.1\r\nHost: clients3.google.com\r\nConnection: close\r\n\r\n"); char b[16]; int n = 0; for (uint32_t t0 = millis(); n < 13 && millis() - t0 < 4000;) { const int v = c.read(); if (v >= 0) b[n++] = v; else if (!c.connected()) break; else delay(5); }
    b[n] = 0; if (n > 11) r = atoi(b + 9) == 204 ? 0 : NE_LOGIN;
  }
  c.stop(); last = r; t = millis(); if (!t) t = 1; return r ? r : code;
}

// ── Один запит ───────────────────────────────────────────────────────────────
// Сертифікат сервера не перевіряється: на мікроконтролері нема сховища CA
struct Conn { WiFiClient plain; WiFiClientSecure tls; HTTPClient http; String key; uint32_t used = 0; bool busy = false; };      // http останнім: його деструктор звертається до клієнта
static void connClose(Conn& c) { c.http.end(); c.plain.stop(); c.tls.stop(); c.key = ""; }
volatile uint32_t inetGot = 0, inetSize = 0, inetGotT = 0; volatile bool inetAbort = false;      // скільки приїхало, скільки має бути, коли приїхало востаннє, «кинь завантаження гри»
static const size_t SHOP_MAX = 128 * 1024;
#if HAS_PSRAM
// З'єднання, що не закриваються одразу: рукостискання TLS триває близько секунди, а наступний запит до того самого сервера обходиться без нього.
static const int CONNS = 3; static const uint32_t CONN_IDLE = 60000;
static Conn* conns[CONNS]; static SemaphoreHandle_t connMx = nullptr;
static String hostKey(const char* url) { const char* p = strstr(url, "://"); if (!p) return ""; const char* e = p + 3; e += strcspn(e, "/?#"); String k; k.concat(url, e - url); return k; }
static Conn* connGet(const char* url, bool& warm) {
  String k = hostKey(url); Conn* best = nullptr; warm = false; if (!connMx || !k.length()) return nullptr; xSemaphoreTake(connMx, portMAX_DELAY);
  for (Conn* c : conns) if (c && !c->busy && c->key == k) { best = c; warm = true; break; }
  if (!best) for (Conn*& c : conns) if (!c) { c = new (std::nothrow) Conn(); best = c; break; }
  if (!best) for (Conn* c : conns) if (c && !c->busy && (!best || c->used < best->used)) best = c;
  if (best) best->busy = true; xSemaphoreGive(connMx); if (best && !warm) { connClose(*best); best->key = k; } return best;
}
static void connPut(Conn* c, bool keep) { if (!keep) connClose(*c); c->used = millis(); c->busy = false; }
static bool connSweep() {                                    // закрити ті, що давно мовчать; true — ще є відкриті
  bool open = false; if (!connMx) return false; xSemaphoreTake(connMx, portMAX_DELAY);
  for (Conn* c : conns) if (c && !c->busy && c->key.length()) { if (netState() != NET_CONNECTED || millis() - c->used > CONN_IDLE) connClose(*c); else open = true; }
  xSemaphoreGive(connMx); return open;
}
#include <StreamString.h>
struct CountStr : StreamString { size_t write(const uint8_t* b, size_t n) override { inetGot = inetGot + n; return StreamString::write(b, n); } size_t write(uint8_t c) override { return write(&c, 1); } };      // рахує, скільки вже приїхало
// Ігри й список приїжджають стиснутими (gzip): 30 КБ замість 78, а розпаковує їх готова функція з пам'яті самого чипа.
#include "esp32s3/rom/miniz.h"
static bool inflate(String& s, const uint8_t* from, size_t n, size_t size) {      // from лежить у самому s; розпаковане стає на його місце
  tinfl_decompressor* d = (tinfl_decompressor*)malloc(sizeof(tinfl_decompressor)); uint8_t* o = (uint8_t*)bigAlloc(size); bool ok = false;      // 11 КБ стану — у купі, а не на стеку задачі
  if (d && o) { tinfl_init(d); size_t in = n, out = size; ok = tinfl_decompress(d, from, &in, o, o, &out, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) == TINFL_STATUS_DONE && out == size; }
  free(d); if (ok) { s = String(); ok = s.concat((const char*)o, size); } free(o); return ok;
}
static uint32_t le(const uint8_t* p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
// Архів .zip (ігри TEAM a.r.g. лежать у музеї саме так): беремо перший .hex із його змісту, решту — ліцензію — лишаємо
static bool unzip(String& s, size_t limit) {
  const uint8_t* p = (const uint8_t*)s.c_str(); const size_t n = s.length(); if (n < 100) return false;
  size_t e = n - 22; while (e && le(p + e, 4) != 0x06054B50) e--; if (!e) return false; size_t at = le(p + e + 16, 4);
  for (int k = le(p + e + 10, 2); k > 0 && at + 46 < n && le(p + at, 4) == 0x02014B50; k--) {
    const uint32_t how = le(p + at + 10, 2), in = le(p + at + 20, 4), out = le(p + at + 24, 4), name = le(p + at + 28, 2), head = le(p + at + 42, 4); const char* f = (const char*)p + at + 46;
    if (at + 46 + name <= n && name > 4 && !strncasecmp(f + name - 4, ".hex", 4) && *f != '_' && head + 30 < n) {
      const size_t from = head + 30 + le(p + head + 26, 2) + le(p + head + 28, 2); if (from + in > n || !out || out > limit) return false;
      if (how == 8) return inflate(s, p + from, in, out); if (how) return false; String t; if (!t.concat((const char*)p + from, in)) return false; s = std::move(t); return true;
    }
    at += 46 + name + le(p + at + 30, 2) + le(p + at + 32, 2);
  }
  return false;
}
static bool unpack(String& s, size_t limit) {               // true — розпаковано (або й не було стиснуто)
  const uint8_t* p = (const uint8_t*)s.c_str(); const size_t n = s.length(); if (n > 4 && le(p, 4) == 0x04034B50) return unzip(s, limit); if (n < 18 || p[0] != 0x1F || p[1] != 0x8B || p[2] != 8) return true;
  size_t a = 10; const uint8_t f = p[3]; if (f & 4) a += 2 + (p[a] | p[a + 1] << 8); for (uint8_t bit : {8, 16}) if (f & bit) { while (a < n && p[a]) a++; a++; } if (f & 2) a += 2;
  const uint32_t size = le(p + n - 4, 4); return a + 8 < n && size && size <= limit && inflate(s, p + a, n - 8 - a, size);
}
#else
static Conn* connGet(const char*, bool& warm) { warm = false; return new (std::nothrow) Conn(); }      // WROOM: пам'яті на відкриті з'єднання немає — після відповіді все звільняємо
static void connPut(Conn* c, bool) { delete c; }
#endif
// HTTPClient бере захищену відповідь по одному байту (Stream::readBytes) — виходило 4 КБ/с. Коли довжина відома, читаємо цілими блоками
static char sink[FS_PATH] = ""; static volatile bool sinkNow = false; void inetToFile(const char* p) { strlcpy(sink, p, sizeof sink); }
static bool readFile(HTTPClient& h, uint32_t timeoutMs) {        // просто на диск: гра на 60 КБ у пам'ять легкої не влізла б
  const size_t n = h.getSize(); size_t at = 0; if (diskFreeFor(sink) < n + 16384) return false; WiFiClient* s = h.getStreamPtr(); uint8_t* b = (uint8_t*)malloc(1024); File f = LittleFS.open(sink, "w"); if (!s || !b || !f) { free(b); return false; }
  for (uint32_t t = millis(); at < n && millis() - t < timeoutMs;) { const int k = s->available() > 0 ? s->read(b, min<size_t>(1024, n - at)) : 0; if (k > 0) { if (f.write(b, k) != (size_t)k) break; at += k; t = millis(); inetGot = at; inetSize = n; } else if (!s->connected()) break; else vTaskDelay(1); }
  free(b); f.close(); if (at != n) LittleFS.remove(sink); return at == n;
}
static bool readAll(HTTPClient& h, String& out, bool count, uint32_t timeoutMs) {
  if (sinkNow && !count) return readFile(h, timeoutMs);
  const size_t n = h.getSize(), B = HAS_PSRAM ? 2048 : 1024; WiFiClient* s = h.getStreamPtr(); uint8_t* b = s && out.reserve(n) ? (uint8_t*)malloc(B) : nullptr; if (!b) return false;
  if (count) inetGot = 0; uint32_t t = millis();
  while (out.length() < n && millis() - t < timeoutMs && !(count && inetAbort)) {
    const int k = s->available() > 0 ? s->read(b, min(B, n - out.length())) : 0;
    if (k > 0) { if (!out.concat((const char*)b, k)) break; t = millis(); if (count) { inetGot = out.length(); inetGotT = t; } } else if (!s->connected()) break; else vTaskDelay(1);
  }
  free(b); return out.length() == n;
}
// limit — найбільша відповідь у байтах; to — сюди лягає нова адреса, якщо сервер каже шукати деінде
static int httpOnce(const char* url, String& out, uint32_t timeoutMs, const String* post, const char* type, size_t limit, const char* agent, String& to) {
  const bool https = !strncmp(url, "https", 5), shop = limit == SHOP_MAX, sends = post && post->length(); int code = -1; char host[64]; const int port = splitUrl(url, host, sizeof host); if (!port) return NE_URL;
  for (int go = 0; go < 2 && !(shop && inetAbort); go++) {
    bool warm; Conn* c = connGet(url, warm); if (!c) { code = NE_MEM; vTaskDelay(pdMS_TO_TICKS(100)); continue; } out = String();
    uint32_t t0 = millis(), dns = 0, link = 0; int tls = 0; warm = warm && (https ? c->tls.connected() : c->plain.connected()); code = 0;
    if (!warm) { if (https) { c->tls.setInsecure(); c->tls.setHandshakeTimeout(timeoutMs / 1000 + 2); c->tls.setTimeout((timeoutMs + 500) / 1000); } code = netLink(https ? &c->tls : nullptr, &c->plain, host, port, timeoutMs, &dns, &link, &tls); }
    bool got = false, moved = false;
    if (!code) {
      HTTPClient& h = c->http; h.setReuse(HAS_PSRAM); if (!(https ? h.begin(c->tls, url) : h.begin(c->plain, url))) { connPut(c, false); return NE_URL; }
      h.setTimeout(timeoutMs); h.setConnectTimeout(timeoutMs); h.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS); h.setUserAgent(agent); if (sends) h.addHeader("Content-Type", type);
#if HAS_PSRAM
      if (shop) h.addHeader("Accept-Encoding", "gzip");
#endif
      code = sends ? h.POST((uint8_t*)post->c_str(), post->length()) : h.GET(); got = code > 0;
      if (got && h.getSize() > (int)limit) code = NE_BIG;
      else if (code == 200 || (sends && code > 200 && code < 300)) {
        if (shop) inetSize = max(0, h.getSize());
        if (h.getSize() > 0) { if (!readAll(h, out, shop, timeoutMs)) { out = String(); code = NE_CUT; got = shop && inetAbort; } }
#if HAS_PSRAM
        else if (shop) { CountStr s; inetGot = 0; h.writeToStream(&s); out = std::move(static_cast<String&>(s)); }
        if (shop && code > 0 && !unpack(out, limit)) { out = String(); code = NE_CUT; }
#endif
        if (code > 0 && h.getSize() <= 0 && !shop) out = h.getString();
        if (out.length() > limit) { out = String(); code = NE_BIG; }
      }
      moved = code == 301 || code == 302 || code == 303 || code == 307 || code == 308; if (moved && (!sends || code > 303)) to = h.getLocation();
      if (code == 200 || moved) h.end();
    }
    const uint32_t all = millis() - t0; netNote(host, code, dns, link, all, out.length(), tls, warm); connPut(c, code == 200 || moved); if (got || netState() != NET_CONNECTED) return code;
    if (sends && !(warm && all < 1500)) return code;         // надсилання повторюємо лише тоді, коли сервер сам закрив старе з'єднання
    if (!warm) vTaskDelay(pdMS_TO_TICKS(300));               // DNS/TLS іноді з другої спроби
  }
  return code;
}
// Переадресація — окремий запит зі своїм з'єднанням: обидва сервери (GitHub і його сховище) лишаються на зв'язку, і наступна гра приїжджає вдвічі швидше
static int httpDo(const char* url, String& out, uint32_t timeoutMs, const String* post, const char* type, size_t limit, const char* agent) {
  String at = url, to; int code = 0;
  for (int hop = 0; hop < 5; hop++) {
    to = String(); code = httpOnce(at.c_str(), out, timeoutMs, post, type, limit, agent, to); if (!to.length()) break;
    if (to[0] == '/') { const int host = at.indexOf('/', 8); at = (host < 0 ? at : at.substring(0, host)) + to; } else at = to;
  }
  return code;
}
static int httpGet(const char* url, String& out, uint32_t timeoutMs = 8000) { return httpDo(url, out, timeoutMs, nullptr, nullptr, HAS_PSRAM ? 300000 : 60000, "Voltix/" VOLTIX_VERSION); }
// Причина словами — одразу в рядок помилки екрана
static void setWhy(InetJob j, int code) { char b[40]; setErr(j, netWhy(netBlame(code), b, sizeof b)); }

// ── Останні дані на диску ────────────────────────────────────────────────────
// Погода й курс з'являються одразу, навіть після вимкнення, а свіжі підтягуються слідом. Координати міста теж не питаємо щоразу.
#if HAS_PSRAM
struct NetCache { uint32_t magic; char cityQ[32], cityN[32]; float lat, lon; uint32_t tW, tR; WeatherData w; RatesData r; };
static const uint32_t CACHE_ID = 0x4E430000u + sizeof(NetCache); static NetCache* nc = nullptr; static const char CACHE_F[] = "/.netcache";
static uint32_t epoch() { return netTimeValid() ? (uint32_t)time(nullptr) : 0; }
void inetBegin() {
  if (nc) return; nc = (NetCache*)bigCalloc(sizeof(NetCache)); if (!nc) return; File f = LittleFS.open(CACHE_F, "r"); if (!f || f.read((uint8_t*)nc, sizeof *nc) != sizeof *nc || nc->magic != CACHE_ID) memset((void*)nc, 0, sizeof *nc);
  nc->magic = CACHE_ID; if (nc->w.valid && !inetWeather.valid) { inetWeather = nc->w; inetWeather.fetchedAt = 0; } if (nc->r.valid && !inetRates.valid) inetRates = nc->r;
}
static void cacheSave() { if (!nc) return; File f = LittleFS.open(CACHE_F, "w"); if (f) f.write((uint8_t*)nc, sizeof *nc); }
static bool agedMin(uint32_t t, uint32_t& m) { uint32_t e = epoch(); if (!t || !e || e < t) return false; m = (e - t) / 60; return true; }
uint32_t inetAgeMin(InetJob j) { uint32_t m; return nc && agedMin(j == IJ_WEATHER ? nc->tW : nc->tR, m) ? m : 0; }
#else
void inetBegin() {}
uint32_t inetAgeMin(InetJob) { return 0; }
#endif

String urlEncode(const char* s) {
  String r; char b[4];
  for (; *s; s++) {
    unsigned char c = *s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.') r += (char)c;
    else { snprintf(b, sizeof b, "%%%02X", c); r += b; }
  }
  return r;
}

static bool fetchIp() {
  String body;
  int code = httpGet("http://ip-api.com/json/?fields=status,message,country,city,lat,lon,timezone,isp,query", body);
  if (code != 200) { setWhy(IJ_IPINFO, code); return false; }
  JsonDocument d;
  if (deserializeJson(d, body) || strcmp(d["status"] | "", "success")) { setErr(IJ_IPINFO, "Bad answer"); return false; }
  strlcpy(inetIp.ip, d["query"] | "", sizeof inetIp.ip);
  strlcpy(inetIp.isp, d["isp"] | "", sizeof inetIp.isp);
  strlcpy(inetIp.city, d["city"] | "", sizeof inetIp.city);
  strlcpy(inetIp.country, d["country"] | "", sizeof inetIp.country);
  strlcpy(inetIp.tz, d["timezone"] | "", sizeof inetIp.tz);
  inetIp.lat = d["lat"] | 0.0f; inetIp.lon = d["lon"] | 0.0f;
  inetIp.valid = true;
  return true;
}

static void jobWeather() {
  float lat, lon; char city[32];
#if HAS_PSRAM
  if (nc && nc->cityN[0] && !strcmp(nc->cityQ, vs.city) && (vs.city[0] || inetWeather.valid)) { lat = nc->lat; lon = nc->lon; strlcpy(city, nc->cityN, sizeof city); if (!vs.city[0] && inetIp.valid) { lat = inetIp.lat; lon = inetIp.lon; strlcpy(city, inetIp.city, sizeof city); } } else
#endif
  if (vs.city[0]) {
    String body;
    String url = String("https://geocoding-api.open-meteo.com/v1/search?count=1&language=uk&format=json&name=") + urlEncode(vs.city);
    const int code = httpGet(url.c_str(), body); if (code != 200) { setWhy(IJ_WEATHER, code); return; }
    JsonDocument d;
    if (deserializeJson(d, body) || !d["results"][0]) { setErr(IJ_WEATHER, "City not found"); return; }
    lat = d["results"][0]["latitude"]; lon = d["results"][0]["longitude"];
    strlcpy(city, d["results"][0]["name"] | vs.city, sizeof city);
  } else {
    if (!inetIp.valid && !fetchIp()) { setErr(IJ_WEATHER, errText[IJ_IPINFO]); return; }
    lat = inetIp.lat; lon = inetIp.lon; strlcpy(city, inetIp.city, sizeof city);
  }
  char url[420];
  snprintf(url, sizeof url,
    "http://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m,pressure_msl"
    "&hourly=temperature_2m,weather_code&forecast_hours=24"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
    "&timezone=auto&forecast_days=7&wind_speed_unit=ms", lat, lon);
  String body;
  int code = httpGet(url, body);
  if (code != 200) { setWhy(IJ_WEATHER, code); return; }
  JsonDocument d;
  if (deserializeJson(d, body)) { setErr(IJ_WEATHER, "Bad answer"); return; }
  WeatherData w;
  strlcpy(w.city, city, sizeof w.city);
  JsonObject c = d["current"];
  w.temp = c["temperature_2m"] | 0.0f; w.feels = c["apparent_temperature"] | 0.0f;
  w.hum = c["relative_humidity_2m"] | 0; w.code = c["weather_code"] | 0;
  w.wind = c["wind_speed_10m"] | 0.0f; w.pressure = (int)(c["pressure_msl"] | 0.0f);
  w.isDay = (c["is_day"] | 1) == 1;
  JsonArray ht = d["hourly"]["temperature_2m"], hc = d["hourly"]["weather_code"];
  for (int i = 0; i < 24 && i < (int)ht.size(); i++) { w.hourly[i] = (int8_t)lroundf(ht[i].as<float>()); w.hourlyCode[i] = hc[i] | 0; }
  const char* h0 = d["hourly"]["time"][0] | "T00";
  const char* tp = strchr(h0, 'T'); w.hourNow = tp ? atoi(tp + 1) : 0;
  JsonObject dy = d["daily"];
  static const char* WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  for (int i = 0; i < 7 && i < (int)dy["time"].size(); i++) {
    const char* ds = dy["time"][i] | "2000-01-01";
    struct tm tm = {}; tm.tm_year = atoi(ds) - 1900; tm.tm_mon = atoi(ds + 5) - 1; tm.tm_mday = atoi(ds + 8); tm.tm_hour = 12;
    mktime(&tm);
    strlcpy(w.days[i].wd, i == 0 ? "Tod" : WD[tm.tm_wday], 4);
    w.days[i].code = dy["weather_code"][i] | 0;
    w.days[i].tmax = (int8_t)lroundf(dy["temperature_2m_max"][i] | 0.0f);
    w.days[i].tmin = (int8_t)lroundf(dy["temperature_2m_min"][i] | 0.0f);
    w.days[i].pop = dy["precipitation_probability_max"][i] | 0;
    w.nDays = i + 1;
  }
  w.fetchedAt = millis(); w.valid = true;
  inetWeather = w;
  status[IJ_WEATHER] = IS_OK;
#if HAS_PSRAM
  if (nc) { strlcpy(nc->cityQ, vs.city, sizeof nc->cityQ); strlcpy(nc->cityN, city, sizeof nc->cityN); nc->lat = lat; nc->lon = lon; nc->w = w; nc->tW = epoch(); cacheSave(); }
#endif
}

static void jobRates() {
  String body;
  int code = httpGet("https://bank.gov.ua/NBUStatService/v1/statdirectory/exchange?json", body, 12000);
  if (code != 200) { setWhy(IJ_RATES, code); return; }
  JsonDocument filter;
  filter[0]["cc"] = true; filter[0]["rate"] = true; filter[0]["exchangedate"] = true;
  JsonDocument d;
  if (deserializeJson(d, body, DeserializationOption::Filter(filter))) { setErr(IJ_RATES, "Bad answer"); return; }
  static const char* WANT[8] = {"USD", "EUR", "PLN", "GBP", "CHF", "CZK", "CAD", "JPY"};
  static const char* NAMES[8] = {"US dollar", "Euro", "Polish zloty", "British pound", "Swiss franc", "Czech koruna", "Canadian dollar", "Yen (x100)"};
  RatesData r;
  for (int k = 0; k < 8; k++)
    for (JsonObject o : d.as<JsonArray>())
      if (!strcmp(o["cc"] | "", WANT[k])) {
        RateItem& it = r.r[r.n++];
        strlcpy(it.cc, WANT[k], 4); strlcpy(it.name, NAMES[k], sizeof it.name);
        it.rate = o["rate"] | 0.0f;
        if (k == 7) it.rate *= 100;   // єну зручніше бачити за 100
        if (!r.date[0]) strlcpy(r.date, o["exchangedate"] | "", sizeof r.date);
        break;
      }
  r.valid = r.n > 0;
  if (!r.valid) { setErr(IJ_RATES, "No data"); return; }
  inetRates = r;
  status[IJ_RATES] = IS_OK;
#if HAS_PSRAM
  if (nc) { nc->r = r; nc->tR = epoch(); cacheSave(); }
#endif
}

static void jobPing() {
  PingData p;
  strlcpy(p.host, "google.com", sizeof p.host);
  int sum = 0;
  for (int i = 0; i < 5; i++) {
    HTTPClient http; WiFiClient c;
    uint32_t t0 = millis();
    bool ok = http.begin(c, "http://clients3.google.com/generate_204");
    http.setTimeout(3000); http.setConnectTimeout(3000);
    int code = ok ? http.GET() : -1;
    http.end();
    int ms = (int)(millis() - t0);
    if (code == 204 || code == 200) { p.ms[p.n++] = ms; sum += ms; } else p.fails++;
    inetPing = p;                       // екран бачить спроби по одній
    vTaskDelay(pdMS_TO_TICKS(150));
  }
  p.avg = p.n ? sum / p.n : 0;
  p.valid = true;
  inetPing = p;
  if (!p.n) setErr(IJ_PING, "No response"); else status[IJ_PING] = IS_OK;
}

// ── Перевірка зв'язку ────────────────────────────────────────────────────────
// Кожен крок має своє число; на першому, що зірвався, зупиняємось: далі без нього й так нічого не вийде.
static void jobTest() {
  NetTest& t = inetTest; for (int i = 0; i < 5; i++) { t.st[i] = NT_WAIT; t.val[i] = 0; } t.code = 0; t.done = false; static const char HOST[] = "speed.cloudflare.com";
  auto end = [&](int i, int code, int v) { t.val[i] = v; t.code = code; t.st[i] = code ? NT_FAIL : NT_OK; vTaskDelay(pdMS_TO_TICKS(250)); return code == 0; };
  t.st[0] = NT_RUN; vTaskDelay(pdMS_TO_TICKS(350)); bool ok = end(0, WiFi.localIP()[0] ? 0 : NE_TCP, netRssi());
  if (ok) { t.st[1] = NT_RUN; IPAddress ip; const uint32_t t0 = millis(); const bool f = WiFi.hostByName(HOST, ip) || WiFi.hostByName("clients3.google.com", ip); ok = end(1, f ? 0 : NE_DNS, millis() - t0); }
  if (ok) {
    t.st[2] = NT_RUN; WiFiClient c; const uint32_t t0 = millis(); int r = netLink(nullptr, &c, "clients3.google.com", 80, 5000);
    if (!r) { c.print("GET /generate_204 HTTP/1.1\r\nHost: clients3.google.com\r\nConnection: close\r\n\r\n"); char b[16]; int n = 0; while (n < 13 && millis() - t0 < 8000) { const int v = c.read(); if (v >= 0) b[n++] = v; else if (!c.connected()) break; else delay(3); } b[n] = 0; r = n < 12 ? NE_NONET : atoi(b + 9) == 204 ? 0 : NE_LOGIN; }
    c.stop(); ok = end(2, r, millis() - t0);
  }
  if (ok) if (WiFiClientSecure* s = new (std::nothrow) WiFiClientSecure()) {
    t.st[3] = NT_RUN; s->setInsecure(); s->setHandshakeTimeout(10); s->setTimeout(8); uint32_t link = 0; ok = end(3, netLink(s, nullptr, HOST, 443, 8000, nullptr, &link), link);
    if (ok) {                                                // швидкість: качаємо і викидаємо, у пам'яті лише один блок
      t.st[4] = NT_RUN; const int WANT = HAS_PSRAM ? 400000 : 150000; s->printf("GET /__down?bytes=%d HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", WANT, HOST);
      const size_t B = HAS_PSRAM ? 4096 : 1024; uint8_t* b = (uint8_t*)malloc(B); uint32_t t0 = 0, last = millis(), n = 0;
      while (b && n < (uint32_t)WANT && millis() - last < 5000 && (!t0 || millis() - t0 < 5000)) { const int k = s->available() > 0 ? s->read(b, B) : 0; if (k > 0) { last = millis(); if (!t0) t0 = last; else { n += k; t.val[4] = n / max<uint32_t>(1, last - t0); } } else if (!s->connected()) break; else vTaskDelay(1); }
      free(b); end(4, n > 2000 ? 0 : NE_CUT, t.val[4]);
    }
    s->stop(); delete s;
  } else { t.st[3] = NT_RUN; end(3, NE_MEM, 0); }
  t.done = true; status[IJ_TEST] = IS_OK;
}

// Довільний запит: адресу дає програма, відповідь забирає inetBody(). Канали незалежні: програма у фоні не чекає екрана
static String fUrl[3], fBody[3], fPost[3], fType[3];
volatile uint32_t inetSaved = 0; static char savePath[FS_PATH] = ""; static bool (*saveGood)(const char*, size_t) = nullptr;
void inetSaveTo(const char* path, bool (*good)(const char*, size_t)) { strlcpy(savePath, path, sizeof savePath); saveGood = good; inetSaved = 0; }
#if HAS_PSRAM
bool arduboyRunning();
static int saveBody(const String& b) {                      // 200 або NE_…; під час гри чекаємо: запис у внутрішню пам'ять на мить спиняє обидва ядра
  char path[FS_PATH], tmp[FS_PATH]; strcpy(path, savePath); savePath[0] = 0; const char* sl = strrchr(path, '/'); snprintf(tmp, sizeof tmp, "%.*s/.part", (int)(sl ? sl - path : 0), path); if (saveGood && !saveGood(b.c_str(), b.length())) return NE_FILE; while (arduboyRunning() && !inetAbort) vTaskDelay(pdMS_TO_TICKS(150)); if (inetAbort) return NE_CUT;
  if (sl && sl != path) { char d[FS_PATH]; snprintf(d, sizeof d, "%.*s", (int)(sl - path), path); LittleFS.mkdir(d); } if (diskFreeFor(path) < b.length() + 16384) return NE_DISK;
  File f = LittleFS.open(tmp, "w"); size_t at = 0; while (f && at < b.length() && !inetAbort) { const size_t k = min<size_t>(4096, b.length() - at); if (f.write((const uint8_t*)b.c_str() + at, k) != k) break; at += k; inetSaved = at; vTaskDelay(1); }
  if (f) f.close(); bool ok = at == b.length() && !inetAbort; if (ok) { LittleFS.remove(path); ok = LittleFS.rename(tmp, path); } if (!ok) LittleFS.remove(tmp); fsInvalidate(); return ok ? 200 : inetAbort ? NE_CUT : NE_DISK;
}
#endif
static void jobFetch(InetJob j) {
  String& body = fBody[j - IJ_APP]; const String& url = fUrl[j - IJ_APP]; String& post = fPost[j - IJ_APP]; const bool sends = post.length(), shop = j == IJ_SHOP;
  sinkNow = j == IJ_WEB && sink[0];
  int code = !url.length() ? 200 : httpDo(url.c_str(), body, 8000, sends ? &post : nullptr, fType[j - IJ_APP].c_str(), shop ? SHOP_MAX : sinkNow ? 250000 : 48 * 1024, "GameOS/" VOLTIX_VERSION " (ESP32 handheld console; HTTPClient)"); post = String(); if (sinkNow) { sinkNow = false; sink[0] = 0; fsInvalidate(); }      // Вікіпедія відмовляє безіменним клієнтам
#if HAS_PSRAM
  if (shop && !inetAbort && (code < 0 || code >= 403) && code != 404 && code != NE_BIG && !strncmp(url.c_str(), "https://raw.githubusercontent.com/", 34)) {      // GitHub мовчить — той самий файл є в jsDelivr: /хто/що/гілка/шлях → gh/хто/що@гілка/шлях
    const char* p = url.c_str() + 34; const char* a = strchr(p, '/'); const char* b = a ? strchr(a + 1, '/') : nullptr;
    if (b) { String m = "https://cdn.jsdelivr.net/gh/"; m.concat(p, b - p); m += '@'; m += b + 1; code = httpDo(m.c_str(), body, 10000, nullptr, "", SHOP_MAX, "GameOS/" VOLTIX_VERSION); }
  }
#endif
#if HAS_PSRAM
  if (shop && savePath[0]) { if (code == 200) { code = saveBody(body); body = String(); } savePath[0] = 0; }
#endif
  if (code == 200 || (sends && code > 200 && code < 300)) status[j] = IS_OK; else setWhy(j, code);
}
bool inetFetch(const char* url, InetJob j, const char* post, size_t n, const char* type) { if (j < IJ_APP || status[j] == IS_BUSY || strlen(url) > 1000) return false; fUrl[j - IJ_APP] = url; String& p = fPost[j - IJ_APP]; p = String(); if (post) { p.concat(post, n); fType[j - IJ_APP] = type ? type : "text/plain"; } inetRequest(j); return true; }
bool inetStore() { if (status[IJ_SHOP] == IS_BUSY) return false; fUrl[IJ_SHOP - IJ_APP] = String(); fPost[IJ_SHOP - IJ_APP] = String(); inetRequest(IJ_SHOP); return true; }
const char* inetBody(InetJob j) { return fBody[j - IJ_APP].c_str(); }
size_t inetBodyLen(InetJob j) { return fBody[j - IJ_APP].length(); }
void inetFree(InetJob j) { if (status[j] != IS_BUSY) fBody[j - IJ_APP] = String(); }

static void worker(void* q) {
  for (;;) {
    uint8_t j;
#if HAS_PSRAM
    if (xQueueReceive((QueueHandle_t)q, &j, q == jobs && connSweep() ? pdMS_TO_TICKS(5000) : portMAX_DELAY) != pdTRUE) continue;
#else
    if (xQueueReceive(jobs, &j, portMAX_DELAY) != pdTRUE) continue;
#endif
    if (netState() != NET_CONNECTED) { setErr((InetJob)j, "Wi-Fi is not connected"); continue; }
    switch (j) {
      case IJ_WEATHER: jobWeather(); break;
      case IJ_RATES: jobRates(); break;
      case IJ_IPINFO: if (fetchIp()) status[IJ_IPINFO] = IS_OK; break;
      case IJ_PING: jobPing(); break;
      case IJ_TEST: jobTest(); break;
      case IJ_APP: case IJ_WEB: case IJ_SHOP: jobFetch((InetJob)j); break;
    }
  }
}

void inetRequest(InetJob j) {
  if (j >= IJ_COUNT || status[j] == IS_BUSY) return;
  if (!jobs) {
#if HAS_PSRAM
    if (!connMx) connMx = xSemaphoreCreateMutex(); inetBegin();
#endif
    jobs = xQueueCreate(8, 1);
    // якщо задача не створилась (мало пам'яті) — раніше запит «висів» вічно: тепер одразу помилка
    if (!jobs || xTaskCreatePinnedToCore(worker, "inet", 12288, jobs, 1, nullptr, 0) != pdPASS) {
      if (jobs) { vQueueDelete(jobs); jobs = nullptr; }
      setErr(j, "Out of memory");
      return;
    }
  }
  startT[j] = millis();
  status[j] = IS_BUSY; errText[j][0] = 0;
  uint8_t b = j;
#if HAS_PSRAM
  // Другий робітник — для власних програм і пінгу: екран не чекає, доки вони договорять зі своїм сервером
  static QueueHandle_t side = nullptr; if ((j == IJ_APP || j == IJ_PING || j == IJ_TEST) && !side) { side = xQueueCreate(4, 1); if (side && xTaskCreatePinnedToCore(worker, "inet2", 12288, side, 1, nullptr, 0) != pdPASS) { vQueueDelete(side); side = nullptr; } }
  if ((j == IJ_APP || j == IJ_PING || j == IJ_TEST) && side) { xQueueSend(side, &b, 0); return; }
#endif
  xQueueSend(jobs, &b, 0);
}

InetStatus inetStatus(InetJob j) {
  if (j >= IJ_COUNT) return IS_IDLE;
#if HAS_PSRAM
  if (j == IJ_SHOP && status[j] == IS_BUSY && millis() - inetGotT < 20000) return IS_BUSY;      // гра ще тече: на слабкому Wi-Fi 100 КБ ідуть довше за 40 с
#endif
  if (status[j] == IS_BUSY && millis() - startT[j] > 40000) setErr(j, "Timed out");   // нескінченне завантаження неможливе
  return status[j];
}
const char* inetDoing(InetJob j, uint32_t& ms) { ms = j < IJ_COUNT ? millis() - startT[j] : 0; return doing; }
const char* inetError(InetJob j) { return j < IJ_COUNT ? errText[j] : ""; }
