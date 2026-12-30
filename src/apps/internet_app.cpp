// Voltix — вкладка Internet
// Погода (зараз / 24 години / 7 днів), курси НБУ, мій IP, ping, годинник; web_tools.cpp — Вікіпедія, переклад, крипта, МКС.
// ←/→ — сторінки погоди, A — оновити, B — назад.
#include "../voltix.h"
#include "../system/net.h"
#include "../system/inet.h"
#include <time.h>

enum IState : uint8_t { I_HOME, I_WEATHER, I_RATES, I_IP, I_PING, I_CLOCK, I_WEB };
void webToolOpen(int m); bool webToolRun();
static IState st = I_HOME;
static UiList home, ratesL, daysL;
static int wPage = 0; static float wPageX = 0, wPageV = 0;

static const char* const HOME_NAMES[] = {"Weather", "Currency", "Wikipedia", "Translate", "Crypto", "Space station", "Clock", "My IP", "Ping"};
static const uint8_t* const HOME_ICONS[] = {ICON_PARTLY, ICON_COIN, ICON_INFO, ICON_CHAT, ICON_BITCOIN, ICON_STAR, ICON_STOPWATCH, ICON_GLOBE, ICON_RADIO};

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

static void drawLoading(const char* what) {
  u8g2.setFont(u8g2_font_6x10_tf);
  uiSpinner(64, 32, 8);
  uiCenterStr(54, what);
}
// порожній екран: тільки BUSY — крутилка; у стані IDLE — підказка (раніше «Loading» міг висіти вічно)
static void drawWait(InetJob j, const char* what) {
  if (inetStatus(j) == IS_BUSY) { drawLoading(what); return; }
  u8g2.setFont(u8g2_font_6x10_tf); uiCenterStr(34, "No data yet");
  u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(48, "A: load   B: back");
}
static void drawError(InetJob j) {
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawCircle(64, 28, 9); u8g2.drawBox(63, 22, 2, 8); u8g2.drawBox(63, 32, 2, 2);
  uiCenterStr(48, inetError(j));
  u8g2.setFont(u8g2_font_4x6_tf);
  uiCenterStr(60, "A: try again   B: back");
}

// ═══════════════════════════ Погода ══════════════════════════════════════════
static void weatherNow(int ox) {
  const WeatherData& w = inetWeather;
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
  const int WY = vs.showFps ? 57 : 60;                       // нижче — лічильник кадрів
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
    ratesL.count = inetRates.n; ratesL.top = 12; ratesL.rowH = 11; ratesL.visible = 4; ratesL.wrap = false;
    uiListInput(ratesL);
    uiListDraw(ratesL, rateItem);
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.setDrawColor(0); u8g2.drawBox(0, 57, 128, 7); u8g2.setDrawColor(1);
    u8g2.drawStr(2, 63, inetRates.date); if (inetStatus(IJ_RATES) == IS_BUSY) u8g2.drawStr(80, 63, "updating...");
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
    u8g2.drawStr(vs.showFps ? 16 : 2, 63, b);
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
    u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(78, 34, "No reply");
  } else if (inetStatus(IJ_PING) == IS_IDLE) {
    u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(78, 34, "A: start");
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  u8g2.drawStr(2, 62, "A: test again   B: back");
  u8g2.sendBuffer();
}

static void runClock() {
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); st = I_HOME; return; }
  u8g2.clearBuffer();
  if (!netTimeValid()) {
    uiHeader("Clock", ICON_STOPWATCH);
    drawLoading("Syncing time (NTP)");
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
  uiIconLive(3, y + 1, HOME_ICONS[i], sel);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(24, y + 12, HOME_NAMES[i]);
  u8g2.setFont(u8g2_font_4x6_tf);
  char b[16] = "";
  if (i == 0 && inetWeather.valid) snprintf(b, sizeof b, "%d C", (int)lroundf(inetWeather.temp));
  if (i == 1 && inetRates.valid) snprintf(b, sizeof b, "$ %.2f", inetRates.r[0].rate);
  if (b[0]) u8g2.drawStr(120 - u8g2.getStrWidth(b), y + 11, b);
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
  if (netState() != NET_CONNECTED) {
    if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); navGo(MODE_WIFI); return; }
    if (keyPressed(BTN_B)) { audioEvent(SND_BACK); navBack(); return; }
    drawOffline();
    return;
  }
  switch (st) {
    case I_WEATHER: runWeather(); return;
    case I_RATES: runRates(); return;
    case I_IP: runIp(); return;
    case I_PING: runPing(); return;
    case I_CLOCK: runClock(); return;
    case I_WEB: if (!webToolRun()) { st = I_HOME; keyConsumeAll(); u8g2.startTransition(-1); } return;
    default: break;
  }
  home.count = sizeof HOME_ICONS / sizeof HOME_ICONS[0]; home.top = 12; home.rowH = 17; home.visible = 3;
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
