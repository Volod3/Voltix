// Voltix — інтернет-сервіси (див. inet.h)
#include "../voltix.h"
#include "inet.h"
#include "net.h"
#include "board.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <time.h>
#include <new>

WeatherData inetWeather;
RatesData inetRates;
IpData inetIp;
PingData inetPing;

static volatile InetStatus status[IJ_COUNT];
static char errText[IJ_COUNT][40];
static QueueHandle_t jobs = nullptr;
static uint32_t startT[IJ_COUNT];            // коли запит почався (для таймауту «вічного завантаження»)

static void setErr(InetJob j, const char* e) { strlcpy(errText[j], e, sizeof errText[j]); status[j] = IS_ERROR; }

// GET з таймаутом і однією повторною спробою; для https сертифікат не перевіряється
// (на мікроконтролері нема сховища CA)
#if HAS_PSRAM
// З'єднання, що не закриваються одразу: рукостискання TLS триває близько секунди, а наступний запит до того самого сервера обходиться без нього.
struct Conn { WiFiClient plain; WiFiClientSecure tls; HTTPClient http; String key; uint32_t used = 0; bool busy = false; };      // http останнім: його деструктор звертається до клієнта
static const int CONNS = 3; static const uint32_t CONN_IDLE = 25000;
static Conn* conns[CONNS]; static SemaphoreHandle_t connMx = nullptr;
static String hostKey(const char* url) { const char* p = strstr(url, "://"); if (!p) return ""; const char* e = p + 3; e += strcspn(e, "/?#"); String k; k.concat(url, e - url); return k; }
static void connClose(Conn& c) { c.http.end(); c.plain.stop(); c.tls.stop(); c.key = ""; }
static Conn* connGet(const char* url, bool& warm) {
  String k = hostKey(url); Conn* best = nullptr; warm = false; if (!connMx || !k.length()) return nullptr; xSemaphoreTake(connMx, portMAX_DELAY);
  for (Conn* c : conns) if (c && !c->busy && c->key == k) { best = c; warm = true; break; }
  if (!best) for (Conn*& c : conns) if (!c) { c = new (std::nothrow) Conn(); best = c; break; }
  if (!best) for (Conn* c : conns) if (c && !c->busy && (!best || c->used < best->used)) best = c;
  if (best) best->busy = true; xSemaphoreGive(connMx); if (best && !warm) { connClose(*best); best->key = k; } return best;
}
static void connPut(Conn* c) { c->used = millis(); c->busy = false; }
static bool connSweep() {                                    // закрити ті, що давно мовчать; true — ще є відкриті
  bool open = false; if (!connMx) return false; xSemaphoreTake(connMx, portMAX_DELAY);
  for (Conn* c : conns) if (c && !c->busy && c->key.length()) { if (netState() != NET_CONNECTED || millis() - c->used > CONN_IDLE) connClose(*c); else open = true; }
  xSemaphoreGive(connMx); return open;
}
volatile uint32_t inetGot = 0, inetGotT = 0; volatile bool inetAbort = false;      // скільки приїхало, коли приїхало востаннє, «кинь завантаження гри»
#if HAS_PSRAM
#include <StreamString.h>
struct CountStr : StreamString { size_t write(const uint8_t* b, size_t n) override { inetGot = inetGot + n; return StreamString::write(b, n); } size_t write(uint8_t c) override { return write(&c, 1); } };      // рахує, скільки вже приїхало
#endif
// HTTPClient бере захищену відповідь по одному байту (Stream::readBytes) — виходило 4 КБ/с. Коли довжина відома, читаємо цілими блоками
static bool readAll(HTTPClient& h, String& out, bool count, uint32_t timeoutMs) {
  const size_t n = h.getSize(), B = 2048; WiFiClient* s = h.getStreamPtr(); uint8_t* b = s && out.reserve(n) ? (uint8_t*)malloc(B) : nullptr; if (!b) return false;
  if (count) inetGot = 0; uint32_t t = millis();
  while (out.length() < n && millis() - t < timeoutMs && !(count && inetAbort)) {
    const int k = s->available() > 0 ? s->read(b, min(B, n - out.length())) : 0;
    if (k > 0) { if (!out.concat((const char*)b, k)) break; t = millis(); if (count) { inetGot = out.length(); inetGotT = t; } } else if (!s->connected()) break; else vTaskDelay(1);
  }
  free(b); return out.length() == n;
}
// Один запит. limit — найбільша відповідь у байтах; -100 — відповідь завелика, -101 — погана адреса
static int httpDo(const char* url, String& out, uint32_t timeoutMs, const String* post, const char* type, size_t limit, const char* agent) {
  const bool https = !strncmp(url, "https", 5); int code = -1;
  for (int go = 0; go < 2; go++) {
    bool warm; Conn* c = connGet(url, warm); if (!c) { vTaskDelay(pdMS_TO_TICKS(100)); continue; } out = String();
    if (https) { c->tls.setInsecure(); c->tls.setHandshakeTimeout(timeoutMs / 1000 + 2); }
    HTTPClient& h = c->http; h.setReuse(true); if (!(https ? h.begin(c->tls, url) : h.begin(c->plain, url))) { connClose(*c); connPut(c); return -101; }
    h.setTimeout(timeoutMs); h.setConnectTimeout(timeoutMs); h.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS); h.setUserAgent(agent); if (post && post->length()) h.addHeader("Content-Type", type);
    uint32_t t0 = millis(); code = post && post->length() ? h.POST((uint8_t*)post->c_str(), post->length()) : h.GET(); const bool got = code > 0; if (got && h.getSize() > (int)limit) { code = -100; }
    else if (code == 200 || (post && post->length() && code > 200 && code < 300)) { if (h.getSize() > 0) { if (!readAll(h, out, limit == 128 * 1024, timeoutMs)) { out = String(); code = -11; } } else if (limit == 128 * 1024) { CountStr s; inetGot = 0; h.writeToStream(&s); out = std::move(static_cast<String&>(s)); } else out = h.getString(); if (out.length() > limit) { out = String(); code = -100; } }
    log_i("[inet] %s %d, %u B, %u ms%s", c->key.c_str(), code, out.length(), (unsigned)(millis() - t0), warm ? ", same connection" : "");
    if (code == 200) h.end(); else connClose(*c); connPut(c); if (got || netState() != NET_CONNECTED) return code;
    if (post && post->length() && !(warm && millis() - t0 < 1500)) return code;      // надсилання повторюємо лише тоді, коли сервер сам закрив старе з'єднання
    if (!warm) vTaskDelay(pdMS_TO_TICKS(300));               // DNS/TLS іноді з другої спроби
  }
  return code;
}
static int httpGet(const char* url, String& out, uint32_t timeoutMs = 8000) { return httpDo(url, out, timeoutMs, nullptr, nullptr, 300000, "Voltix/" VOLTIX_VERSION); }
#else
static int httpGetOnce(const char* url, String& out, uint32_t timeoutMs) {
  HTTPClient http;
  WiFiClient plain;
  WiFiClientSecure tls;
  bool https = !strncmp(url, "https", 5);
  if (https) { tls.setInsecure(); tls.setTimeout(timeoutMs / 1000 + 1); if (!http.begin(tls, url)) return -1; }
  else if (!http.begin(plain, url)) return -1;
  http.setTimeout(timeoutMs);
  http.setConnectTimeout(timeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);   // раніше 301/302 давали «Server error»
  http.setUserAgent("Voltix/" VOLTIX_VERSION);
  int code = http.GET();
  if (code == 200) out = http.getString();
  http.end();
  return code;
}
static int httpGet(const char* url, String& out, uint32_t timeoutMs = 8000) {
  int code = httpGetOnce(url, out, timeoutMs);
  if (code < 0 && netState() == NET_CONNECTED) { vTaskDelay(pdMS_TO_TICKS(300)); code = httpGetOnce(url, out, timeoutMs); }   // DNS/TLS іноді з другої спроби
  return code;
}
#endif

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
  if (code != 200) { setErr(IJ_IPINFO, code < 0 ? "No connection" : "Server error"); return false; }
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
    if (httpGet(url.c_str(), body) != 200) { setErr(IJ_WEATHER, "City lookup failed"); return; }
    JsonDocument d;
    if (deserializeJson(d, body) || !d["results"][0]) { setErr(IJ_WEATHER, "City not found"); return; }
    lat = d["results"][0]["latitude"]; lon = d["results"][0]["longitude"];
    strlcpy(city, d["results"][0]["name"] | vs.city, sizeof city);
  } else {
    if (!inetIp.valid && !fetchIp()) { setErr(IJ_WEATHER, "Location unknown"); return; }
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
  if (code != 200) { setErr(IJ_WEATHER, code < 0 ? "No connection" : "Weather server error"); return; }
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
  if (code != 200) { setErr(IJ_RATES, code < 0 ? "No connection" : "NBU server error"); return; }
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

// Довільний запит: адресу дає програма, відповідь забирає inetBody(). Канали незалежні: програма у фоні не чекає екрана
static String fUrl[3], fBody[3], fPost[3], fType[3];
static void jobFetch(InetJob j) {
  String& body = fBody[j - IJ_APP]; const String& url = fUrl[j - IJ_APP];
#if HAS_PSRAM
  String& post = fPost[j - IJ_APP]; const bool sends = post.length(); int code = httpDo(url.c_str(), body, 8000, sends ? &post : nullptr, fType[j - IJ_APP].c_str(), (j == IJ_SHOP ? 128 : 48) * 1024, "GameOS/" VOLTIX_VERSION " (ESP32 handheld console; HTTPClient)"); post = String(); char e[24];
  if (j == IJ_SHOP && !inetAbort && (code < 0 || code >= 403) && code != 404 && code != -100 && !strncmp(url.c_str(), "https://raw.githubusercontent.com/", 34)) {      // GitHub мовчить — той самий файл є в jsDelivr: /хто/що/гілка/шлях → gh/хто/що@гілка/шлях
    const char* p = url.c_str() + 34; const char* a = strchr(p, '/'); const char* b = a ? strchr(a + 1, '/') : nullptr;
    if (b) { String m = "https://cdn.jsdelivr.net/gh/"; m.concat(p, b - p); m += '@'; m += b + 1; code = httpDo(m.c_str(), body, 10000, nullptr, "", 128 * 1024, "GameOS/" VOLTIX_VERSION); }
  }
       // Вікіпедія відмовляє безіменним клієнтам
  if (code == 200 || (sends && code > 200 && code < 300)) { status[j] = IS_OK; return; }
  snprintf(e, sizeof e, code == -100 ? "Answer is too big" : code == -101 ? "Bad address" : code < 0 ? "No connection" : code == 429 ? "Too many requests" : "HTTP error %d", code); setErr(j, e);
#else
  HTTPClient http; WiFiClient plain; WiFiClientSecure tls; bool https = url.startsWith("https"); body = String();
  if (https) { tls.setInsecure(); tls.setTimeout(9); }
  if (!(https ? http.begin(tls, url) : http.begin(plain, url))) { setErr(j, "Bad address"); return; }
  http.setTimeout(8000); http.setConnectTimeout(8000); http.setReuse(false); http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent("GameOS/" VOLTIX_VERSION " (ESP32 handheld console; HTTPClient)");      // Вікіпедія відмовляє безіменним клієнтам
  String& post = fPost[j - IJ_APP]; if (post.length()) http.addHeader("Content-Type", fType[j - IJ_APP]);
  int code = post.length() ? http.POST(post) : http.GET(); char e[24]; const bool good = code == 200 || (post.length() && code > 200 && code < 300); post = String();
  if (!good) { snprintf(e, sizeof e, code < 0 ? "No connection" : code == 429 ? "Too many requests" : "HTTP error %d", code); setErr(j, e); }
  else if (http.getSize() > 48 * 1024) setErr(j, "Answer is too big");
  else { body = http.getString(); if (body.length() > 48 * 1024) { body = String(); setErr(j, "Answer is too big"); } else status[j] = IS_OK; }
  http.end();
#endif
}
bool inetFetch(const char* url, InetJob j, const char* post, size_t n, const char* type) { if (j < IJ_APP || status[j] == IS_BUSY || strlen(url) > 1000) return false; fUrl[j - IJ_APP] = url; String& p = fPost[j - IJ_APP]; p = String(); if (post) { p.concat(post, n); fType[j - IJ_APP] = type ? type : "text/plain"; } inetRequest(j); return true; }
const char* inetBody(InetJob j) { return fBody[j - IJ_APP].c_str(); }
size_t inetBodyLen(InetJob j) { return fBody[j - IJ_APP].length(); }

static void worker(void* q) {
  for (;;) {
    uint8_t j;
#if HAS_PSRAM
    if (xQueueReceive((QueueHandle_t)q, &j, q == jobs && connSweep() ? pdMS_TO_TICKS(5000) : portMAX_DELAY) != pdTRUE) continue;
#else
    if (xQueueReceive(jobs, &j, portMAX_DELAY) != pdTRUE) continue;
#endif
    if (netState() != NET_CONNECTED) { setErr((InetJob)j, "Wi-Fi not connected"); continue; }
    switch (j) {
      case IJ_WEATHER: jobWeather(); break;
      case IJ_RATES: jobRates(); break;
      case IJ_IPINFO: if (fetchIp()) status[IJ_IPINFO] = IS_OK; break;
      case IJ_PING: jobPing(); break;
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
  static QueueHandle_t side = nullptr; if ((j == IJ_APP || j == IJ_PING) && !side) { side = xQueueCreate(4, 1); if (side && xTaskCreatePinnedToCore(worker, "inet2", 12288, side, 1, nullptr, 0) != pdPASS) { vQueueDelete(side); side = nullptr; } }
  if ((j == IJ_APP || j == IJ_PING) && side) { xQueueSend(side, &b, 0); return; }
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
const char* inetError(InetJob j) { return j < IJ_COUNT ? errText[j] : ""; }
