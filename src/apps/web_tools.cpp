// GameOS — вкладка Internet: Вікіпедія, перекладач, криптовалюти, космічна станція
// Усі сервіси відкриті й без ключів; запит іде у фоні (inetFetch), екран не чекає.
#include "../voltix.h"
#include "../system/inet.h"
#include "../system/board.h"
#include "../system/clip.h"
#include "world_map.h"
#include <ArduinoJson.h>

enum { W_WIKI, W_TR, W_COIN, W_ISS };
static int mode = 0; static bool typing = false, have = false, asked = false; static char query[96] = "", err[32] = "";
static char* text = nullptr; static const size_t TEXT = 2600; static char titleS[64] = "";
static float scrollY = 0, scrollT = 0; static int lines = 0; static uint32_t t0 = 0, tFetch = 0;

static bool cyr(const char* s) { for (; *s; s++) if ((uint8_t)*s >= 0xD0 && (uint8_t)*s <= 0xD3) return true; return false; }
// Прибрати наголоси і знаки, яких немає у шрифті
static void put(const char* s) {
  if (!text) text = (char*)bigAlloc(TEXT); if (!text) return; size_t n = 0;
  while (*s && n < TEXT - 4) {
    const uint8_t* u = (const uint8_t*)s;
    if (u[0] == 0xCC || u[0] == 0xCD) { s += u[1] ? 2 : 1; continue; }                                   // U+0300…: наголоси
    if (u[0] == 0xC2 && (u[1] == 0xAB || u[1] == 0xBB)) { text[n++] = '"'; s += 2; continue; }
    if (u[0] == 0xC2 && u[1] == 0xA0) { text[n++] = ' '; s += 2; continue; }
    if (u[0] == 0xE2 && u[1] == 0x80 && u[2]) { char c = u[2] <= 0x95 ? (u[2] >= 0x90 ? '-' : ' ') : u[2] <= 0x99 ? '\'' : u[2] <= 0x9F ? '"' : '.'; text[n++] = c; s += 3; continue; }
    text[n++] = *s++;
  }
  text[n] = 0; u8g2.setFont(UI_FONT); lines = uiWrapCount(text, 118); scrollY = scrollT = 0;
}

// ── Монети ───────────────────────────────────────────────────────────────────
struct Coin { const char* id; const char* name; }; static const Coin COINS[] = {{"bitcoin", "Bitcoin"}, {"ethereum", "Ethereum"}, {"the-open-network", "Toncoin"}, {"solana", "Solana"}, {"dogecoin", "Dogecoin"}, {"monero", "Monero"}};
static const int NC = sizeof COINS / sizeof COINS[0]; static float price[NC], chg[NC]; static UiList cl;
static void coinItem(int i, int y, bool, void*) {
  char b[20]; float p = price[i]; snprintf(b, sizeof b, p >= 1000 ? "$%.0f" : p >= 1 ? "$%.2f" : "$%.4f", p);
  int l = uiRowValue(y, 12, b, 92); u8g2.setFont(UI_FONT); uiTextFit(3, y + 9, COINS[i].name, l - 6);
  bool up = chg[i] >= 0; if (up) u8g2.drawTriangle(97, y + 8, 103, y + 8, 100, y + 3); else u8g2.drawTriangle(97, y + 4, 103, y + 4, 100, y + 9);
  snprintf(b, sizeof b, fabsf(chg[i]) < 10 ? "%.1f" : "%.0f", fabsf(chg[i])); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(106, y + 9, b);
}
// ── Станція: слід із точок, між запитами рухається сама ──────────────────────
static float lat = 0, lon = 0, alt = 0, vel = 0; static bool day = false; static uint32_t issT = 0; static int8_t trail[40][2]; static int nTrail = 0;

static void ask() {
  String u; have = have && mode == W_ISS; err[0] = 0; tFetch = millis();
  switch (mode) {
    case W_WIKI: u = String("https://") + (cyr(query) ? "uk" : "en") + ".wikipedia.org/w/api.php?action=query&format=json&formatversion=2&prop=extracts&exintro=1&explaintext=1&exchars=1200&redirects=1&generator=search&gsrlimit=1&gsrsearch=" + urlEncode(query); break;
    case W_TR: u = String("https://api.mymemory.translated.net/get?langpair=") + (cyr(query) ? "uk%7Cen" : "en%7Cuk") + "&q=" + urlEncode(query); break;
    case W_COIN: u = "https://api.coingecko.com/api/v3/simple/price?vs_currencies=usd&include_24hr_change=true&ids="; for (int i = 0; i < NC; i++) { if (i) u += "%2C"; u += COINS[i].id; } break;
    default: u = "https://api.wheretheiss.at/v1/satellites/25544"; break;
  }
  asked = inetFetch(u.c_str(), IJ_WEB); if (!asked) strcpy(err, "Busy, try again");
}
static void parse() {
  JsonDocument f, d; const char* b = inetBody(IJ_WEB); auto bad = [](const char* e) { strlcpy(err, e, sizeof err); };
  if (mode == W_WIKI) { f["query"]["pages"][0]["title"] = true; f["query"]["pages"][0]["extract"] = true; }
  else if (mode == W_TR) f["responseData"]["translatedText"] = true; else f.set(true);
  if (deserializeJson(d, b, inetBodyLen(IJ_WEB), DeserializationOption::Filter(f))) return bad("Bad answer");
  if (mode == W_WIKI) { JsonObject p = d["query"]["pages"][0]; if (p.isNull()) return bad("Nothing found"); strlcpy(titleS, p["title"] | "", sizeof titleS); put(p["extract"] | ""); }
  else if (mode == W_TR) put(d["responseData"]["translatedText"] | "");
  else if (mode == W_COIN) { for (int i = 0; i < NC; i++) { price[i] = d[COINS[i].id]["usd"] | 0.0f; chg[i] = d[COINS[i].id]["usd_24h_change"] | 0.0f; } if (!price[0]) return bad("Bad answer"); }
  else { if (!d["latitude"].is<float>()) return bad("Bad answer"); lat = d["latitude"]; lon = d["longitude"]; alt = d["altitude"] | 0.0f; vel = d["velocity"] | 0.0f; day = !strcmp(d["visibility"] | "", "daylight"); issT = millis(); }
  if (mode <= W_TR && (!text || !text[0])) return bad("Nothing found");
  have = true; audioEvent(SND_NAV);
}
static void type() { typing = true; kbOpen(mode == W_WIKI ? "Find an article" : "Text to translate", query, sizeof query, KB_SMART); }

void webToolOpen(int m) { mode = m; have = asked = false; err[0] = 0; t0 = millis(); cl = UiList(); nTrail = 0; if (m <= W_TR) { query[0] = 0; type(); } else ask(); }

static void drawBusy(const char* s) { uiSpinner(64, 32, 8); u8g2.setFont(u8g2_font_6x10_tf); uiCenterStr(54, s); }
bool webToolRun() {
  if (typing) {
    KbResult r = kbRun(); if (r == KB_RUNNING) return true;
    typing = false; keyConsumeAll(); u8g2.startTransition(1);
    if (r == KB_DONE && query[0]) ask(); else if (!have) return false;
  }
  uint32_t now = millis(); InetStatus s = asked ? inetStatus(IJ_WEB) : IS_IDLE;
  if (asked && s != IS_BUSY) { asked = false; if (s == IS_OK) parse(); else strlcpy(err, inetError(IJ_WEB), sizeof err); }
  if (keyPressed(BTN_B)) { audioEvent(SND_BACK); free(text); text = nullptr; return false; }
  if (keyPressed(BTN_A) && !asked) { audioEvent(SND_SELECT); if (mode <= W_TR && !err[0]) type(); else ask(); return true; }
  if (mode == W_ISS && have && !asked && now - tFetch > 10000) ask();

  static const char* const T[] = {"Wikipedia", "Translate", "Crypto", "Space station"};
  u8g2.clearBuffer(); u8g2.setFontMode(1); uiHeader(mode == W_WIKI && have ? titleS : T[mode]);
  if (err[0] && !(mode == W_ISS && have)) { u8g2.setFont(UI_FONT); uiCenterStr(34, err); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(48, "A: try again   B: back"); }
  else if (!have) drawBusy(mode == W_WIKI ? "Searching" : mode == W_TR ? "Translating" : "Loading");
  else if (mode <= W_TR) {
    if (keyRepeat(BTN_DOWN)) scrollT += 20; if (keyRepeat(BTN_UP)) scrollT -= 20;
    int top = mode == W_TR ? 33 : 13, vis = 56 - top; float mx = max(0, lines * 11 - vis); scrollT = constrain(scrollT, 0.0f, mx); animTo(scrollY, scrollT, 0.3f);
    if (mode == W_TR) { u8g2.setFont(u8g2_font_6x12_t_cyrillic); uiTextFit(3, 22, query, 122); for (int x = 3; x < 125; x += 3) u8g2.drawPixel(x, 27); const char* l = cyr(query) ? "UA > EN" : "EN > UA"; u8g2.setDrawColor(0); u8g2.drawBox(49, 25, 32, 6); u8g2.setDrawColor(1); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(51, 30, l);
      if (keyPressed(BTN_RIGHT)) { clipSetText(text); uiToast("Copied", ICON_CHECK, 900); } }
    u8g2.setFont(UI_FONT); u8g2.setClipWindow(0, top, 128, 56); uiDrawWrapped(3, top + 9 - (int)scrollY, 118, 11, text, top, 56); u8g2.setMaxClipWindow();
    if (mx > 0) { int h = max(6, (int)(vis * vis / (mx + vis))); u8g2.drawBox(126, top + (int)((vis - h) * scrollY / mx), 2, h); }
    uiFooter(mode == W_TR ? "A: new   >: copy" : "A: new search", "B: back");
  } else if (mode == W_COIN) {
    cl.count = NC; cl.top = 12; cl.rowH = 12; cl.visible = 4; uiListInput(cl); uiListDraw(cl, coinItem);
  } else {
    float dt = (now - issT) / 1000.0f, x = (lon + dt * 0.066f + 180) / 360 * 128, y = 12 + (78 - lat) / 136 * 46; x = fmodf(x + 128, 128); int xi = (int)x, yi = constrain((int)y, 13, 56);
    auto land = [](int a, int b) { return a >= 0 && a < 128 && b >= 0 && b < 46 && WORLD_MAP[b * 16 + a / 8] >> (a & 7) & 1; };
    for (int b = 0; b < 46; b++) for (int a = 0; a < 128; a++) if (land(a, b) && ((a + b) & 1 || !land(a - 1, b) || !land(a + 1, b) || !land(a, b - 1) || !land(a, b + 1))) u8g2.drawPixel(a, 12 + b);
    if (!nTrail || trail[nTrail - 1][0] != xi || trail[nTrail - 1][1] != yi) { if (nTrail == 40) { memmove(trail, trail + 1, sizeof trail - 2); nTrail--; } trail[nTrail][0] = xi; trail[nTrail++][1] = yi; }
    u8g2.setDrawColor(0); u8g2.drawBox(xi - 6 < 0 ? 0 : xi - 6, yi - 3, 13, 7); u8g2.setDrawColor(1);
    for (int i = 0; i < nTrail; i++) u8g2.drawPixel(trail[i][0], trail[i][1]);
    if (xi > 5 && xi < 122) { u8g2.drawBox(xi - 1, yi - 1, 3, 3); u8g2.drawBox(xi - 5, yi - 2, 3, 5); u8g2.drawBox(xi + 3, yi - 2, 3, 5); u8g2.drawHLine(xi - 2, yi, 5); } else u8g2.drawBox(constrain(xi - 1, 0, 125), yi - 1, 3, 3);
    int r = now / 45 % 24; if (r > 6 && xi - r > 0 && xi + r < 127) { u8g2.setClipWindow(0, 12, 128, 58); u8g2.drawCircle(xi, yi, r); u8g2.setMaxClipWindow(); }
    char b[48]; snprintf(b, sizeof b, "%.1f%c %.1f%c", fabsf(lat), lat < 0 ? 'S' : 'N', fabsf(lon), lon < 0 ? 'W' : 'E'); u8g2.setFont(u8g2_font_4x6_tf); u8g2.setDrawColor(0); u8g2.drawBox(0, 58, 128, 6); u8g2.setDrawColor(1); u8g2.drawStr(vs.showFps ? 15 : 0, 64, b);
    snprintf(b, sizeof b, "%d km, %.1f km/s", (int)alt, vel / 3600); u8g2.drawStr(128 - u8g2.getStrWidth(b), 64, b);
  }
  u8g2.sendBuffer(); return true;
}
void webToolsReset() { typing = false; }
