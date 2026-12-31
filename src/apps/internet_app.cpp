// Voltix — вкладка Internet
// Погода (зараз / 24 години / 7 днів), курси НБУ, мій IP, ping, годинник; web_tools.cpp — Вікіпедія, переклад, крипта, МКС.
// ←/→ — сторінки погоди, A — оновити, B — назад.
#include "../voltix.h"
#include "../system/net.h"
#include "../system/inet.h"
#include <time.h>

enum IState : uint8_t { I_HOME, I_WEATHER, I_RATES, I_IP, I_PING, I_CLOCK, I_WEB, I_TEST };
void webToolOpen(int m); bool webToolRun();
static IState st = I_HOME;
static UiList home, ratesL, daysL;
static int wPage = 0; static float wPageX = 0, wPageV = 0;

static const char* const HOME_NAMES[] = {"Weather", "Currency", "Wikipedia", "Translate", "Crypto", "Space station", "Clock", "My IP", "Ping", "Connection test"};
static const uint8_t* const HOME_ICONS[] = {ICON_PARTLY, ICON_COIN, ICON_INFO, ICON_CHAT, ICON_BITCOIN, ICON_STAR, ICON_STOPWATCH, ICON_GLOBE, ICON_RADIO, ICON_WIFI};

static void icon2x(int x, int y, const uint8_t* ic) {   // 16×16 → 32×32
  for (int yy = 0; yy < 16; yy++)
    for (int xx = 0; xx < 16; xx++)
      if (ic[yy * 2 + xx / 8] >> (xx % 8) & 1) u8g2.drawBox(x + xx * 2, y + yy * 2, 2, 2);
}
static void icon8(int x, int y, const uint8_t* ic) {    // 16×16 → 8×8
  for (int yy = 0; yy < 8; yy++)
    for (int xx = 0; xx < 8; xx++)
      if (ic[(yy * 2) * 2 + (xx * 2) / 8] >> ((xx * 2) % 8) & 1) u8g2.drawPixel(x + xx, y + yy);
}

static bool errShown = false;                           // на екрані помилка: → відкриває перевірку зв'язку
// Довге чекання пояснює себе: що робиться просто зараз і скільки вже триває
void inetDrawBusy(int j, const char* what) {
  uint32_t ms = 0; const char* d = j < 0 ? "" : inetDoing((InetJob)j, ms); const bool more = ms > 1800;
  uiSpinner(64, more ? 28 : 32, 8); u8g2.setFont(u8g2_font_6x10_tf); uiCenterStr(more ? 49 : 54, what);
  if (more) { char b[48]; snprintf(b, sizeof b, "%s, %u s", d, (unsigned)(ms / 1000)); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(60, b); }
}
void inetDrawError(const char* e) {
  errShown = true; const int bob = millis() / 400 % 2; u8g2.drawDisc(64, 23, 8); u8g2.setDrawColor(0); u8g2.drawBox(63, 18, 2, 6); u8g2.drawBox(63, 26, 2, 2); u8g2.setDrawColor(1); u8g2.drawCircle(64, 23, 9 + bob);
  u8g2.setFont(UI_FONT); int w = 0; const int n = uiWrapCount(e, 124, &w); if (n < 2) uiCenterStr(48, e); else uiDrawWrapped(3, 43, 124, 10, e);
  u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(2, 63, "A: again"); uiCenterStr(63, ">: check link"); u8g2.drawStr(98, 63, "B: back");
}
// порожній екран: тільки BUSY — крутилка; у стані IDLE — підказка (раніше «Loading» міг висіти вічно)
static void drawWait(InetJob j, const char* what) {
  if (inetStatus(j) == IS_BUSY) { inetDrawBusy(j, what); return; }
  u8g2.setFont(u8g2_font_6x10_tf); uiCenterStr(34, "No data yet");
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(48, "A: load   B: back");
}
static void drawError(InetJob j) { inetDrawError(inetError(j)); }

// ═══════════════════════════ Перевірка зв'язку ═══════════════════════════════
// П'ять кроків одним ланцюжком: від приставки до сервера. Де коло перекреслене — там і зривається.
static float tPop[5], tFill = 0; static uint8_t tWas[5];
static void testStart() { st = I_TEST; for (int i = 0; i < 5; i++) { tPop[i] = 0; tWas[i] = NT_WAIT; inetTest.st[i] = NT_WAIT; } inetTest.done = false; inetTest.code = 0; tFill = 0; inetRequest(IJ_TEST); }
static void runTest() {
  static const char* const N[5] = {"Wi-Fi", "Address", "Internet", "Secure", "Speed"};
  const InetStatus s = inetStatus(IJ_TEST); const NetTest& t = inetTest; const uint32_t now = millis();
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  if (keyPressed(BTN_A) && s != IS_BUSY) { audioEvent(SND_SELECT); testStart(); u8g2.startTransition(0, 260); }
  u8g2.clearBuffer(); uiHeader("Connection test"); int cur = 0;
  for (int i = 0; i < 5; i++) {
    const uint8_t v = t.st[i]; if (v != tWas[i]) { if (v == NT_OK) audioEvent(i == 4 ? SND_SUCCESS : SND_NAV); else if (v == NT_FAIL) audioEvent(SND_ERROR); tWas[i] = v; }
    if (v) cur = i; animTo(tPop[i], v >= NT_OK ? 1.0f : 0.0f, 0.22f); const int x = 14 + i * 25, y = 25;
    if (i < 4) { const bool on = v == NT_OK; for (int k = 0; k < 9; k++) if (on ? (k - (int)(now / 70)) % 4 != 0 : k % 3 == 0) u8g2.drawPixel(x + 9 + k, y); }      // «потік» біжить до сервера
    const int r = 5 + (int)lroundf(3 * sinf(min(1.0f, tPop[i]) * 2.2f) / .81f * 1.0f);
    if (v == NT_OK) { u8g2.drawDisc(x, y, min(r, 8)); u8g2.setDrawColor(0); u8g2.drawLine(x - 3, y, x - 1, y + 2); u8g2.drawLine(x - 1, y + 2, x + 3, y - 2); u8g2.drawLine(x - 3, y + 1, x - 1, y + 3); u8g2.drawLine(x - 1, y + 3, x + 3, y - 1); u8g2.setDrawColor(1); }
    else if (v == NT_FAIL) { u8g2.drawCircle(x, y, 8); for (int d = 0; d < 2; d++) { u8g2.drawLine(x - 3 + d, y - 3, x + 3 + d, y + 3); u8g2.drawLine(x - 3 + d, y + 3, x + 3 + d, y - 3); } }
    else if (v == NT_RUN) uiSpinner(x, y, 7); else for (int k = 0; k < 12; k++) u8g2.drawPixel(x + (int)lroundf(6 * cosf(k * .5236f)), y + (int)lroundf(6 * sinf(k * .5236f)));
    char b[16] = ""; const int n = t.val[i];
    if (v >= NT_OK && (v == NT_OK || !i)) snprintf(b, sizeof b, !i ? "%d dB" : i == 4 ? (n >= 1000 ? "%d.%d M" : "%d K") : n >= 1000 ? "%d.%d s" : "%d ms", n >= 1000 ? n / 1000 : n, n % 1000 / 100); else if (v == NT_FAIL) strcpy(b, "no");
    u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(constrain(x - u8g2.getStrWidth(b) / 2, 0, 127 - u8g2.getStrWidth(b)), 41, b);
  }
  char b[64]; const char* say = N[cur];
  if (s == IS_ERROR) say = inetError(IJ_TEST);
  else if (!t.done) { static const char* const DO[5] = {"Checking Wi-Fi", "Looking up an address", "Asking the internet", "Making a secure link", "Measuring speed"}; say = DO[cur]; }
  else if (t.code) say = netWhy(t.code, b, sizeof b);
  else { const int k = t.val[4]; snprintf(b, sizeof b, k >= 1000 ? "All good, %d.%d MB/s" : k >= 12 ? "All good, %d KB/s" : "Works, but slow: %d KB/s", k >= 1000 ? k / 1000 : k, k % 1000 / 100); say = b; }
  u8g2.setFont(UI_FONT); u8g2.setDrawColor(1); uiCenterStr(53, say);
  const char* tip = "A: again   B: back";
  if (t.done && t.code) switch (t.code) { case NE_DNS: case NE_NONET: tip = "check mobile data on the phone"; break; case NE_LOGIN: tip = "open a page on your phone first"; break; case NE_TLS: case NE_TCP: tip = "this network blocks the server"; break; case NE_MEM: tip = "close background apps"; break; default: tip = "come closer to the router"; }
  else if (t.done && t.val[0] < -78) tip = "weak signal: come closer to the router";
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(63, tip);
  u8g2.sendBuffer();
}

// ═══════════════════════════ Погода ══════════════════════════════════════════
// Світлодіод — кольору неба за вікном
static void weatherLight(const WeatherData& w) {
  const int c = w.code; const bool snow = (c >= 71 && c <= 77) || c == 85 || c == 86; static uint32_t boltT = 0; const uint32_t now = millis();
  if (c >= 95) { mood(176, 196, 16); if ((int32_t)(now - boltT) >= 0) { if (boltT) light(0xFFFFFF, LF_TWICE, 260); boltT = now + 1500 + random(3500); } }      // гроза: спалахи
  else if (snow) mood(138, 150, 30, 60); else if (c >= 51) mood(150, 172, 12); else if (c >= 3) mood(140, 160, 34, 110); else if (w.isDay) mood(22, 40, 26); else mood(168, 192, 40);
}
static void weatherNow(int ox) {
  const WeatherData& w = inetWeather; weatherLight(w);
  char b[24];
  snprintf(b, sizeof b, "%d", (int)lroundf(w.temp));
  u8g2.setFont(u8g2_font_logisoso22_tf);
  u8g2.drawStr(ox + 4, 40, b);
  int tw = u8g2.getStrWidth(b);
  u8g2.drawCircle(ox + 7 + tw, 19, 2);                         // знак градуса
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawStr(ox + 11 + tw, 26, "C");
  // значок трохи «пливе»
  int bob = (int)roundf(sinf(millis() / 700.0f) * 1.5f);
  icon2x(ox + 90, 13 + bob, weatherIcon(w.code, w.isDay));
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(ox + 4, 50, weatherText(w.code));
  snprintf(b, sizeof b, "feels %d", (int)lroundf(w.feels));
  u8g2.drawStr(ox + 128 - 4 - u8g2.getStrWidth(b), 50, b);
  u8g2.setFont(u8g2_font_4x6_tf);
  const int WY = 60;
  snprintf(b, sizeof b, "hum %d%%", w.hum); u8g2.drawStr(ox + 4, WY, b);
  snprintf(b, sizeof b, "wind %.1fm/s", w.wind); u8g2.drawStr(ox + 42, WY, b);
  snprintf(b, sizeof b, "%dhPa", w.pressure); u8g2.drawStr(ox + 126 - u8g2.getStrWidth(b), WY, b);
}

static void weatherHourly(int ox) {
  const WeatherData& w = inetWeather;
  int mn = 127, mx = -127;
  for (int i = 0; i < 24; i++) { mn = min(mn, (int)w.hourly[i]); mx = max(mx, (int)w.hourly[i]); }
  if (mx == mn) mx = mn + 1;
  const int gx = 17, gy = 16, gw = 106, gh = 30;
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[8];
  snprintf(b, sizeof b, "%d", mx); u8g2.drawStr(ox + 1, gy + 5, b);
  snprintf(b, sizeof b, "%d", mn); u8g2.drawStr(ox + 1, gy + gh, b);
  // крива малюється зліва направо після входу на сторінку
  static uint32_t drawT = 0; static int lastPage = -1;
  if (lastPage != wPage) { drawT = millis(); lastPage = wPage; }
  float reveal = easeOutCubic(min(1.0f, (millis() - drawT) / 700.0f));
  int px = -1, py = -1;
  for (int i = 0; i < 24; i++) {
    int x = ox + gx + i * gw / 23;
    int y = gy + gh - (w.hourly[i] - mn) * gh / (mx - mn);
    if (i > reveal * 23) break;
    if (px >= 0) { u8g2.drawLine(px, py, x, y); u8g2.drawLine(px, py + 1, x, y + 1); }
    if (i % 6 == 0) {
      for (int yy = y + 3; yy < gy + gh + 2; yy += 2) u8g2.drawPixel(x, yy);
      snprintf(b, sizeof b, "%02d", (w.hourNow + i) % 24);
      u8g2.drawStr(x - 3, 54, b);
      icon8(x - 4, 56, weatherIcon(w.hourlyCode[i], ((w.hourNow + i) % 24) > 6 && ((w.hourNow + i) % 24) < 19));
    }
    px = x; py = y;
  }
}

static void dayItem(int i, int y, bool sel, void*) {
  const WeatherDay& d = inetWeather.days[i];
  u8g2.setFont(u8g2_font_5x7_tf);
  u8g2.drawStr(3, y + 8, d.wd);
  icon8(24, y + 1, weatherIcon(d.code));
  char b[16];
  snprintf(b, sizeof b, "%d / %d", d.tmax, d.tmin);
  u8g2.drawStr(38, y + 8, b);
  // смужка температурного діапазону
  int lo = 127, hi = -127;
  for (int k = 0; k < inetWeather.nDays; k++) { lo = min(lo, (int)inetWeather.days[k].tmin); hi = max(hi, (int)inetWeather.days[k].tmax); }
  if (hi <= lo) hi = lo + 1;
  int x0 = 76 + (d.tmin - lo) * 32 / (hi - lo), x1 = 76 + (d.tmax - lo) * 32 / (hi - lo);
  x1 = max(x1, x0 + 2);
  u8g2.drawRBox(x0, y + 4, x1 - x0, 3, 1);
  if (d.pop >= 20) { snprintf(b, sizeof b, "%d%%", d.pop); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(112, y + 8, b); }
  (void)sel;
}

static void weatherDays(int ox) {
  daysL.count = inetWeather.nDays; daysL.top = 13; daysL.rowH = 10; daysL.visible = 5; daysL.wrap = false;
  if (ox != 0) return;           // список з прокруткою — тільки коли сторінка на місці
  uiListDraw(daysL, dayItem);
}

static void runWeather() {
  InetStatus s = inetStatus(IJ_WEATHER);
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  if (keyPressed(BTN_A)) { inetRequest(IJ_WEATHER); audioEvent(SND_SELECT); }
  if (inetWeather.valid) {
    if (keyPressed(BTN_RIGHT) && wPage < 2) { wPage++; audioEvent(SND_NAV); }
    if (keyPressed(BTN_LEFT) && wPage > 0) { wPage--; audioEvent(SND_NAV); }
    if (wPage == 2) uiListInput(daysL);
  }
  springTo(wPageX, wPageV, (float)wPage, 260, 24);
  u8g2.clearBuffer();
  uiHeader(inetWeather.valid ? inetWeather.city : "Weather", ICON_PARTLY);
  if (!inetWeather.valid) {
    if (s == IS_ERROR) drawError(IJ_WEATHER); else drawWait(IJ_WEATHER, "Loading weather");
  } else {
    // три сторінки поруч, зсуваються пружиною
    for (int p = 0; p < 3; p++) {
      int ox = (int)roundf((p - wPageX) * 128);
      if (ox <= -128 || ox >= 128) continue;
      u8g2.setClipWindow(max(0, ox), 12, min(127, ox + 127), 63);
      if (p == 0) weatherNow(ox); else if (p == 1) weatherHourly(ox); else weatherDays(ox);
      u8g2.setMaxClipWindow();
    }
    // крапки сторінок у шапці
    // крапки сторінок — на лінії шапки
    u8g2.setDrawColor(0); u8g2.drawBox(56, 10, 17, 3); u8g2.setDrawColor(1);
    for (int p = 0; p < 3; p++) {
      if (p == wPage) u8g2.drawBox(57 + p * 6, 10, 3, 3); else u8g2.drawPixel(58 + p * 6, 11);
    }
    if (s == IS_BUSY) uiSpinner(120, 20, 3);
    else if (s == IS_ERROR && millis() / 2500 % 2) { u8g2.setDrawColor(0); u8g2.drawBox(0, 54, 128, 10); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); char e[56]; snprintf(e, sizeof e, "old data: %s", inetError(IJ_WEATHER)); u8g2.drawStr(4, 60, e); }
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Валюти ══════════════════════════════════════════
static void rateItem(int i, int y, bool, void*) {
  const RateItem& r = inetRates.r[i];
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawStr(3, y + 9, r.cc);
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(25, y + 8, r.name);
  char b[16]; snprintf(b, sizeof b, "%.2f", r.rate);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawStr(120 - u8g2.getStrWidth(b), y + 9, b);
}

static void runRates() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  if (keyPressed(BTN_A)) { inetRequest(IJ_RATES); audioEvent(SND_SELECT); }
  u8g2.clearBuffer();
  uiHeader("NBU, UAH", ICON_CHIP);
  if (!inetRates.valid) {
    if (inetStatus(IJ_RATES) == IS_ERROR) drawError(IJ_RATES); else drawWait(IJ_RATES, "Loading rates");
  } else {
    ratesL.count = inetRates.n; ratesL.top = 13; ratesL.rowH = 11; ratesL.visible = 4; ratesL.wrap = false;
    uiListInput(ratesL);
    uiListDraw(ratesL, rateItem);
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.setDrawColor(0); u8g2.drawBox(0, 57, 128, 7); u8g2.setDrawColor(1);
    u8g2.drawStr(2, 63, inetRates.date); const InetStatus s = inetStatus(IJ_RATES); if (s == IS_BUSY) u8g2.drawStr(80, 63, "updating..."); else if (s == IS_ERROR) uiTextFit(46, 63, inetError(IJ_RATES), 80);
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ IP / Ping / Годинник ═══════════════════════════
static void runIp() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  if (keyPressed(BTN_A)) { inetRequest(IJ_IPINFO); audioEvent(SND_SELECT); }
  u8g2.clearBuffer();
  uiHeader("My IP", ICON_GLOBE);
  if (!inetIp.valid) {
    if (inetStatus(IJ_IPINFO) == IS_ERROR) drawError(IJ_IPINFO); else drawWait(IJ_IPINFO, "Asking ip-api.com");
  } else {
    u8g2.setFont(u8g2_font_7x13B_tf);
    uiCenterStr(27, inetIp.ip);
    u8g2.setFont(u8g2_font_5x7_tf);
    char b[64];
    uiTextFit(2, 38, inetIp.isp, 124);
    snprintf(b, sizeof b, "%s, %s", inetIp.city, inetIp.country); uiTextFit(2, 47, b, 124);
    u8g2.drawStr(2, 56, inetIp.tz);
    u8g2.setFont(u8g2_font_4x6_tf);
    snprintf(b, sizeof b, "Local: %s", netIp().c_str());
    u8g2.drawStr(2, 63, b);
  }
  u8g2.sendBuffer();
}

static void runPing() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  if (keyPressed(BTN_A)) { inetRequest(IJ_PING); audioEvent(SND_SELECT); }
  u8g2.clearBuffer();
  uiHeader("Ping", ICON_RADIO);
  const PingData& p = inetPing;
  int maxMs = 50;
  for (int i = 0; i < p.n; i++) maxMs = max(maxMs, p.ms[i]);
  for (int i = 0; i < 5; i++) {
    int x = 4 + i * 14;
    u8g2.drawFrame(x, 16, 11, 34);
    if (i < p.n) {
      int h = max(2, p.ms[i] * 32 / maxMs);
      u8g2.drawBox(x + 1, 49 - h, 9, h);
    } else if (inetStatus(IJ_PING) == IS_BUSY && i == p.n + p.fails) {
      if ((millis() / 200) & 1) u8g2.drawBox(x + 4, 31, 4, 4);
    }
  }
  u8g2.setFont(u8g2_font_6x10_tf);
  char b[32];
  if (p.valid && p.n) {
    snprintf(b, sizeof b, "%d ms", p.avg);
    u8g2.setFont(u8g2_font_7x13B_tf); u8g2.drawStr(78, 30, b);
    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(78, 42, p.avg < 60 ? "Excellent" : p.avg < 150 ? "Good" : p.avg < 400 ? "Slow" : "Bad");
    snprintf(b, sizeof b, "lost %d/5", p.fails); u8g2.drawStr(78, 51, b);
  } else if (inetStatus(IJ_PING) == IS_ERROR) {
    u8g2.setFont(u8g2_font_4x6_tf); uiDrawWrapped(76, 24, 50, 8, inetError(IJ_PING)); errShown = true;
  } else if (inetStatus(IJ_PING) == IS_IDLE) {
    u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(78, 34, "A: start");
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 62, errShown ? "A: again   >: check link   B: back" : "A: test again   B: back");
  u8g2.sendBuffer();
}

static void runClock() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  u8g2.clearBuffer();
  if (!netTimeValid()) {
    uiHeader("Clock", ICON_STOPWATCH);
    inetDrawBusy(-1, "Syncing time (NTP)");
  } else {
    time_t now = time(nullptr); struct tm tm; localtime_r(&now, &tm);
    char b[32];
    snprintf(b, sizeof b, "%02d:%02d", tm.tm_hour, tm.tm_min);
    u8g2.setFont(u8g2_font_logisoso32_tn);
    int w = u8g2.getStrWidth(b);
    int x = (128 - w - 16) / 2;
    u8g2.drawStr(x, 40, b);
    snprintf(b, sizeof b, "%02d", tm.tm_sec);
    u8g2.setFont(u8g2_font_7x13B_tf);
    u8g2.drawStr(x + w + 3, 40, b);
    // секундна смужка
    u8g2.drawHLine(4, 47, 120);
    u8g2.drawBox(4, 46, tm.tm_sec * 120 / 59, 3);
    static const char* WD[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* MO[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    snprintf(b, sizeof b, "%s, %d %s %d", WD[tm.tm_wday], tm.tm_mday, MO[tm.tm_mon], 1900 + tm.tm_year);
    u8g2.setFont(u8g2_font_5x7_tf);
    uiCenterStr(60, b);
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Головна ═════════════════════════════════════════
static void homeItem(int i, int y, bool sel, void*) {
  uiIconLive(4, y, HOME_ICONS[i], sel);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(26, y + 11, HOME_NAMES[i]);
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[16] = "";
  if (i == 0 && inetWeather.valid) snprintf(b, sizeof b, "%d C", (int)lroundf(inetWeather.temp));
  if (i == 1 && inetRates.valid) snprintf(b, sizeof b, "$ %.2f", inetRates.r[0].rate);
  if (b[0]) u8g2.drawStr(119 - u8g2.getStrWidth(b), y + 10, b);
}

static void drawOffline() {
  u8g2.clearBuffer();
  uiHeader("Internet", ICON_GLOBE);
  // глобус із перекресленим сигналом
  int bob = (int)roundf(sinf(millis() / 500.0f) * 1.2f);
  u8g2.drawCircle(64, 28 + bob, 11); u8g2.drawEllipse(64, 28 + bob, 4, 11); u8g2.drawHLine(53, 28 + bob, 23);
  u8g2.drawLine(51, 16 + bob, 77, 40 + bob); u8g2.drawLine(52, 16 + bob, 78, 40 + bob);
  u8g2.setFont(UI_FONT);
  uiCenterStr(52, "No Wi-Fi connection");
  u8g2.setFont(u8g2_font_4x6_tf);
  uiCenterStr(61, "A: open Wi-Fi    B: back");
  u8g2.sendBuffer();
}

void appInternetRun() {
  if (navJustEntered()) { inetBegin(); st = I_HOME; home.cur = home.idx; }
  static bool ahead = false; if (navJustEntered()) ahead = false;
  if (!ahead && netState() == NET_CONNECTED) {               // погода й курс вантажаться, щойно відкрито розділ, а не після вибору
    ahead = true; if (!inetWeather.fetchedAt || millis() - inetWeather.fetchedAt > 600000UL) inetRequest(IJ_WEATHER);
    if (HAS_PSRAM && inetStatus(IJ_RATES) != IS_OK) inetRequest(IJ_RATES);
  }
  if (netState() != NET_CONNECTED) {
    if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); navGo(MODE_WIFI); return; }
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
    drawOffline();
    return;
  }
  if (errShown && keyPressed(BTN_RIGHT)) { errShown = false; audioEvent(SND_SELECT); testStart(); keyConsumeAll(); return; } errShown = false;
  { static int was = I_HOME; uiScreenMove(was, st, I_HOME); }
  switch (st) {
    case I_TEST: runTest(); return;
    case I_WEATHER: runWeather(); return;
    case I_RATES: runRates(); return;
    case I_IP: runIp(); return;
    case I_PING: runPing(); return;
    case I_CLOCK: runClock(); return;
    case I_WEB: if (!webToolRun()) { st = I_HOME; keyConsumeAll(); } return;
    default: break;
  }
  home.count = sizeof HOME_ICONS / sizeof HOME_ICONS[0]; home.top = 13; home.rowH = 17; home.visible = 3;
  uiListInput(home);
  if (keyPressed(BTN_A) || keyPressed(BTN_RIGHT)) {
    audioEvent(SND_SELECT);
    switch (home.idx) {
      case 0: st = I_WEATHER; wPage = 0; wPageX = 0;
        if (!inetWeather.valid || !inetWeather.fetchedAt || millis() - inetWeather.fetchedAt > 600000UL) inetRequest(IJ_WEATHER); break;
      case 1: { static bool asked = false; st = I_RATES; if (!inetRates.valid || !asked) { asked = true; inetRequest(IJ_RATES); } break; }      // збережений курс видно одразу, свіжий — слідом
      case 2: case 3: case 4: case 5: st = I_WEB; webToolOpen(home.idx - 2); break;
      case 7: st = I_IP; if (!inetIp.valid) inetRequest(IJ_IPINFO); break;
      case 8: st = I_PING; inetRequest(IJ_PING); break;
      case 6: st = I_CLOCK; break;
      case 9: testStart(); break;
    }
    keyConsumeAll();
    return;
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  u8g2.clearBuffer();
  uiHeader("Internet", ICON_GLOBE);
  uiListDraw(home, homeItem);
  u8g2.sendBuffer();
}
