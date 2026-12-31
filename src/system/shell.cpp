// GameOS — оболонка (опис — shell.h)
#include "../voltix.h"
#include "shell.h"
#include "board.h"
#include "disks.h"
#include "net.h"
#include "sleep.h"
#include "clip.h"
#include "expmod.h"
#include "pcterm.h"
#include "ai.h"
#include <time.h>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
#if !defined(GAMEOS_EMU)
#include <WiFi.h>
#include <freertos/task.h>
#endif

static const size_t OUT_MAX = HAS_PSRAM ? 6000 : 1800;
static String out; static char cwd[FS_PATH] = "/"; static uint32_t rootUntil = 0; static bool rootShell = false;
static ShellAct act = SA_NONE; static ShellWho who = SW_USER;
static const int HIST = 12; static String hist[HIST]; static int histN = 0;
static const char* in = nullptr;                              // вхід із конвеєра
static const int MAXA = 12; static char* av[MAXA]; static int ac = 0;

static void put(const char* s) { if (out.length() < OUT_MAX) { out += s; if (out.length() >= OUT_MAX) out += "\n[...]\n"; } }
static void putf(const char* f, ...) { char b[160]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); put(b); }
bool shellIsRoot() { return rootShell || (rootUntil && (int32_t)(rootUntil - millis()) > 0); }
void shellDeauth() { rootUntil = 0; rootShell = false; }
bool shellNeedPass() { return vs.rootPass[0]; }
bool shellAuth(const char* p) { if (vs.rootPass[0] && strcmp(p ? p : "", vs.rootPass)) return false; rootUntil = (millis() + 300000) | 1; return true; }
ShellAct shellAct() { ShellAct a = act; act = SA_NONE; return a; }

// ── Шляхи й права ───────────────────────────────────────────────────────────
static String path(const char* p) {
  String s = !p || !*p ? String(cwd) : *p == '/' ? String(p) : *p == '~' ? String("/") + (p[1] == '/' ? p + 2 : p + 1) : String(cwd) + "/" + p, r;
  int i = 0, n = s.length();
  while (i < n) {                                             // розібрати «.», «..» і подвійні «/»
    while (i < n && s[i] == '/') i++; int j = i; while (j < n && s[j] != '/') j++; String t = s.substring(i, j); i = j;
    if (!t.length() || t == ".") continue;
    if (t == "..") { int k = r.lastIndexOf('/'); r = k > 0 ? r.substring(0, k) : String(); } else r += "/" + t;
  }
  return r.length() ? r : String("/");
}
static bool sysPath(const String& p) { return p == "/ai" || p.startsWith("/ai/") || p == "/logs" || p.startsWith("/logs/") || p.indexOf("/.") >= 0; }
static bool denied(const String& p, bool write) {
  if (who == SW_AI && (p == "/ai" || p.startsWith("/ai/"))) { putf("%s: closed for the assistant\n", p.c_str()); return true; }
  bool keys = p == "/ai" || p.startsWith("/ai/");
  if (shellIsRoot() || !(write ? sysPath(p) || p == "/" : keys)) return false;
  putf("%s: Permission denied (try sudo)\n", p.c_str()); return true;
}
static bool root() { if (shellIsRoot()) return true; putf("%s: you must be root (sudo %s)\n", av[0], av[0]); return false; }
static bool needArg(int n) { if (ac > n) return true; putf("%s: missing operand\n", av[0]); return false; }
static bool flag(char c) { for (int i = 1; i < ac; i++) if (av[i][0] == '-' && strchr(av[i], c)) return true; return false; }
static const char* arg(int k) { for (int i = 1; i < ac; i++) if (av[i][0] != '-' || !av[i][1]) if (!k--) return av[i]; return nullptr; }
static String rest(int from) { String s; for (int i = from; i < ac; i++) { if (i > from) s += ' '; s += av[i]; } return s; }
static const char* base(const char* n) { const char* s = strrchr(n, '/'); return s ? s + 1 : n; }

// Текст файлу або конвеєра: рядок за рядком
template <class F> static void lines(const char* file, F f) {
  char b[200]; int n = 0;
  if (!file && in) { for (const char* p = in; *p;) { n = 0; while (*p && *p != '\n') { if (n < 199) b[n++] = *p; p++; } if (*p) p++; b[n] = 0; if (!f(b)) return; } return; }
  if (!file) { putf("%s: missing operand\n", av[0]); return; }
  String p = path(file); if (denied(p, false)) return;
  File h = LittleFS.open(p.c_str()); if (!h || h.isDirectory()) { putf("%s: %s: %s\n", av[0], file, h ? "Is a directory" : "No such file"); return; }
  while (h.available() && out.length() < OUT_MAX) { n = h.readBytesUntil('\n', b, sizeof b - 1); if (n && b[n - 1] == '\r') n--; b[n] = 0; if (!f(b)) break; }
}

// ── Файли ───────────────────────────────────────────────────────────────────
static void human(uint32_t s, char* b, size_t n) { if (s < 10240) snprintf(b, n, "%u", (unsigned)s); else if (s < 1048576) snprintf(b, n, "%uK", (unsigned)(s / 1024)); else snprintf(b, n, "%.1fM", s / 1048576.0f); }
static void cLs() {
  bool l = flag('l'), a = flag('a'); String p = path(arg(0)); if (denied(p, false)) return;
  File d = LittleFS.open(p.c_str()); if (!d) { putf("ls: %s: No such file\n", p.c_str()); return; }
  if (!d.isDirectory()) { putf("%s\n", p.c_str()); return; }
  int col = 0;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    const char* n = base(f.name()); if (*n == '.' && !a) continue; bool dir = f.isDirectory();
    if (l) { char s[12]; human(f.size(), s, sizeof s); String fp = p == "/" ? String("/") + n : p + "/" + n; putf("%c%s %5s %s%s\n", dir ? 'd' : '-', sysPath(fp) ? "r--" : "rw-", dir ? "-" : s, n, dir ? "/" : ""); }
    else { int w = strlen(n) + 1 + dir; if (col && col + w > 31) { put("\n"); col = 0; } putf("%s%s  ", n, dir ? "/" : ""); col += w + 1; }
  }
  if (!l && col) put("\n");
}
static void cCd() { String p = path(arg(0) ? arg(0) : "/"); if (denied(p, false)) return; File d = LittleFS.open(p.c_str()); if (!d || !d.isDirectory()) putf("cd: %s: No such directory\n", arg(0)); else strlcpy(cwd, p.c_str(), sizeof cwd); }
static void cPwd() { putf("%s\n", cwd); }
static void cFree(); static void cUname(); static void cUptime();
static void cCat() {
  if (ac > 1 && !strncmp(av[1], "/proc/", 6)) { const char* w = av[1] + 6; if (!strcmp(w, "meminfo")) cFree(); else if (!strcmp(w, "uptime")) cUptime(); else if (!strcmp(w, "cpuinfo") || !strcmp(w, "version")) { static char a[] = "-a"; av[1] = a; cUname(); } else putf("cat: %s: No such file\n", av[1]); return; }
  lines(arg(0), [](const char* s) { put(s); put("\n"); return true; }); }
static int numArg(int def) { for (int i = 1; i < ac; i++) if (av[i][0] == '-') { if (isdigit(av[i][1])) return atoi(av[i] + 1); if (av[i][1] == 'n' && i + 1 < ac) return atoi(av[i + 1]); } return def; }
static const char* fileArg() { for (int i = 1; i < ac; i++) { if (av[i][0] == '-') { if (av[i][1] == 'n' && !av[i][2]) i++; continue; } return av[i]; } return nullptr; }
static void cHead() { int n = numArg(10); lines(fileArg(), [&](const char* s) { if (n-- <= 0) return false; put(s); put("\n"); return true; }); }
static void cTail() { int n = constrain(numArg(8), 1, 40), k = 0; String* r = new (std::nothrow) String[n]; if (!r) return; lines(fileArg(), [&](const char* s) { r[k++ % n] = s; return true; }); for (int i = max(0, k - n); i < k; i++) { put(r[i % n].c_str()); put("\n"); } delete[] r; }
static void cWc() { int l = 0, w = 0, c = 0; lines(arg(0), [&](const char* s) { l++; bool sp = true; for (; *s; s++, c++) { bool x = isspace((uint8_t)*s); if (sp && !x) w++; sp = x; } c++; return true; }); putf("%d lines %d words %d bytes\n", l, w, c); }
static void cGrep() {
  const char* pat = arg(0); if (!pat) { put("grep: missing pattern\n"); return; } bool ci = flag('i'), inv = flag('v'), num = flag('n'); String want = pat; if (ci) want.toLowerCase(); int k = 0;
  lines(arg(1), [&](const char* s) { k++; String t = s; if (ci) t.toLowerCase(); if ((t.indexOf(want.c_str()) >= 0) != inv) { if (num) putf("%d:", k); put(s); put("\n"); } return true; });
}
static void walk(const String& p, int depth, const char* want, bool tree) {
  File d = LittleFS.open(p.c_str()); if (!d || depth > 5) return;
  for (File f = d.openNextFile(); f && out.length() < OUT_MAX; f = d.openNextFile()) {
    const char* n = base(f.name()); String fp = p == "/" ? String("/") + n : p + "/" + n; if (*n == '.' || fp == "/ai") continue; bool dir = f.isDirectory();
    if (tree) { for (int i = 0; i < depth; i++) put("|  "); putf("|- %s%s\n", n, dir ? "/" : ""); } else if (!want || strstr(n, want)) putf("%s\n", fp.c_str());
    f.close(); if (dir) walk(fp, depth + 1, want, tree); esp_task_wdt_reset();
  }
}
static void cTree() { String p = path(arg(0)); if (denied(p, false)) return; putf("%s\n", p.c_str()); walk(p, 0, nullptr, true); }
static void cFind() { const char *a = arg(0), *b = arg(1); if (a && strcmp(a, ".") && *a != '/') { b = a; a = "."; } String w = b ? b : ""; w.replace("*", ""); String p = path(a); if (!denied(p, false)) walk(p, 0, w.length() ? w.c_str() : nullptr, false); }
static void cClip() {                                     // clip — показати, clip текст або … | clip — скопіювати, clip -l — попередні
  if (flag('l')) { char b[60]; for (int i = 0, n = clipCount(); i < n; i++) { clipPeek(i, b, sizeof b); putf("%d %s\n", i + 1, b); } return; }
  if (ac > 1) { clipSetText(rest(1).c_str()); put("copied\n"); return; }
  String t; if (in) lines(nullptr, [&](const char* s) { t += s; t += '\n'; return t.length() < 6000; }); t.trim(); if (t.length()) { clipSetText(t.c_str()); put("copied\n"); return; }
  if (clipText()[0]) { put(clipText()); put("\n"); } else put("clip: empty\n");
}
static void cEcho() { bool n = ac > 1 && !strcmp(av[1], "-n"); put(rest(n ? 2 : 1).c_str()); if (!n) put("\n"); }
static void cTouch() { if (!needArg(1)) return; String p = path(arg(0)); if (denied(p, true)) return; File f = LittleFS.open(p.c_str(), "a"); if (!f) put("touch: cannot create\n"); f.close(); fsInvalidate(); }
static void cMkdir() { if (!needArg(1)) return; String p = path(arg(0)); if (denied(p, true)) return; for (int i = p.indexOf('/', 1); i > 0; i = p.indexOf('/', i + 1)) if (!LittleFS.exists(p.substring(0, i).c_str())) LittleFS.mkdir(p.substring(0, i).c_str());      // як mkdir -p
  if (!LittleFS.mkdir(p.c_str())) put("mkdir: cannot create\n"); fsInvalidate(); }
static void cRm() {
  if (!needArg(1)) return; bool r = flag('r'), f = flag('f');
  for (int k = 0; const char* a = arg(k); k++) {
    String p = path(a);
    if (p == "/") { put(r && f ? "rm: nice try. '/' stays :)\n" : "rm: refusing to remove '/'\n"); continue; }
    if (denied(p, true)) continue;
    if (!LittleFS.exists(p.c_str())) { if (!f) putf("rm: %s: No such file\n", a); continue; }
    File h = LittleFS.open(p.c_str()); bool dir = h && h.isDirectory(); h.close();
    if (dir && !r) { putf("rm: %s: Is a directory (rm -r)\n", a); continue; }
    if (!fileDelete(p.c_str())) putf("rm: %s: cannot remove\n", a);
  }
}
static void cpmv(bool mv) {
  const char *a = arg(0), *b = arg(1); if (!a || !b) { putf("%s: missing operand\n", av[0]); return; }
  String f = path(a), t = path(b); if (denied(f, mv) || denied(t, true)) return;
  if (!LittleFS.exists(f.c_str())) { putf("%s: %s: No such file\n", av[0], a); return; }
  { File d = LittleFS.open(t.c_str()); if (d && d.isDirectory()) t += String(t == "/" ? "" : "/") + base(f.c_str()); }
  if (t == f || t.startsWith((f + "/").c_str())) { putf("%s: same place\n", av[0]); return; }
  if (LittleFS.exists(t.c_str())) { putf("%s: %s already exists\n", av[0], t.c_str()); return; }
  bool ok = mv ? fileMove(f.c_str(), t.c_str()) : fileCopy(f.c_str(), t.c_str()); fsInvalidate(); if (!ok) putf("%s: failed\n", av[0]);
}
static void cCp() { cpmv(false); } static void cMv() { cpmv(true); }

// ── Система ─────────────────────────────────────────────────────────────────
#if HAS_PSRAM
static void cDf() { DiskInfo d[3]; int n = disksList(d, 3); put("Disk            Size  Used  At\n"); for (int i = 0; i < n; i++) { char t[12], u[12]; const auto K = [](char* b, uint32_t k) { if (k < 10240) snprintf(b, 12, "%uK", (unsigned)k); else if (k < 10485760) snprintf(b, 12, "%uM", (unsigned)(k / 1024)); else snprintf(b, 12, "%.1fG", k / 1048576.0f); }; K(t, d[i].totalK); if (d[i].usedK == DISK_COUNTING) strcpy(u, "..."); else K(u, d[i].usedK); putf("%-14s %5s %5s  %s\n", d[i].name, t, u, d[i].path); } if (expDiskState() != EXP_OK) { expDiskProbe(); putf("EXP disk: %s\n", expDiskState() == EXP_BLANK ? "not formatted" : expDiskState() == EXP_PINS ? "pins are busy" : "none"); } }
#else
static void cDf() { uint32_t t = fsTotalCached() / 1024, u = fsUsedCached() / 1024; putf("Disk   %s\nSize   %uK\nUsed   %uK (%u%%)\nFree   %uK\n", boardDiskName(), (unsigned)t, (unsigned)u, (unsigned)(t ? u * 100 / t : 0), (unsigned)(t - u)); }
#endif
static void cDu() { String p = path(arg(0)); if (denied(p, false)) return; char b[12]; human(fileTreeSize(p.c_str()), b, sizeof b); putf("%s  %s\n", b, p.c_str()); }
static void cFree() { putf("RAM    %uK free\n", (unsigned)(memFreeInternal() / 1024)); if (memPsramSize()) putf("PSRAM  %uK of %uK free\n", (unsigned)(memFreePsram() / 1024), (unsigned)(memPsramSize() / 1024)); }
static void cUptime() { uint32_t s = millis() / 1000; const PowerInfo& p = powerInfo(); putf("up %uh %um %us, battery %d%%", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60), getBatteryPercent()); if (p.meter) putf(", %.0f mA", fabsf(p.mA)); put("\n"); }
int luaAppsRunning(); bool btEnabled(); float chipTemp();
static void cPs() {
#if !defined(GAMEOS_EMU)
  static const char* const T[] = {"loopTask", "display", "audio", "web", "ai", "inet", "wifi", "tiT", "nimble_host", "snoop", "esp_timer", "IDLE0", "IDLE1"};
  put("TASK          PRI  STACK LEFT\n");
  for (const char* n : T) { TaskHandle_t h = xTaskGetHandle(n); if (h) putf("%-13s %3u  %u\n", n, (unsigned)uxTaskPriorityGet(h), (unsigned)uxTaskGetStackHighWaterMark(h)); }
#else
  put("TASK          PRI  STACK LEFT\nloopTask        1  9000\n");
#endif
  putf("your apps running: %d\n", luaAppsRunning());
}
static const char* boardName() { return HAS_PSRAM ? "Voltix Ultra" : "Voltix"; }
static void cUname() { put(flag('a') ? "GameOS voltix " VOLTIX_VERSION " FreeRTOS Xtensa\n" : "GameOS\n"); }
static void cWho() { put(shellIsRoot() ? "root\n" : "player\n"); }
static void cId() { put(shellIsRoot() ? "uid=0(root) gid=0(root)\n" : "uid=1000(player) groups=games,audio,wifi\n"); }
static void cDate() { if (!netTimeValid()) { put("time unknown: connect to Wi-Fi\n"); return; } time_t t = time(nullptr); struct tm m; localtime_r(&t, &m); putf("%04d-%02d-%02d %02d:%02d:%02d\n", m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec); }
bool shellScreen = false;                                       // вивід іде на екран приставки: там логотип малює сам термінал (рядки \x02)
static void cFetch() {
  if (shellScreen) for (int i = 0; i < 4; i++) putf("\x02%d\n", i); else put("_  _ ____ _    ___ _ _  _\n|  | |  | |     |  |  \\/\n \\/  |__| |___  |  | _/\\_\n\n");
  const uint32_t s = millis() / 1000; const PowerInfo& p = powerInfo(); char b[24];
  putf("%s@voltix   up %uh %02um\n", shellIsRoot() ? "root" : "player", (unsigned)(s / 3600), (unsigned)(s / 60 % 60));
  snprintf(b, sizeof b, "CPU %uMHz %.0fC", (unsigned)getCpuFrequencyMhz(), chipTemp()); putf("%-16s RAM %uK free\n", b, (unsigned)(memFreeInternal() / 1024));
  if (p.meter) snprintf(b, sizeof b, "Bat %d%% %.0fmA", p.percent, fabsf(p.mA)); else snprintf(b, sizeof b, "Bat %d%%", getBatteryPercent()); putf("%-16s Disk %uK\n", b, (unsigned)(fsUsedCached() / 1024));
}
#if HAS_INA226
// sensors — усі датчики; sensors 3.31 — підігнати лінію 3.3 В під мультиметр; sensors cap 360 — місткість акумулятора
static void cSensors() {
  const PowerInfo& p = powerInfo(); if (arg(0) && strcmp(arg(0), "cap") == 0) { int c = arg(1) ? atoi(arg(1)) : 0; if (c < 100 || c > 9999) { put("sensors cap 100..9999\n"); return; } vs.batCap = c; vs.batCapKnown = true; settingsSave(); }
  else if (arg(0) && !railCalibrate(atof(arg(0)))) { put("sensors 3.31 (your multimeter)\n"); return; }
  putf("battery   %.3f V, %d%%\ncurrent   %s%.0f mA\ncapacity  %s%u mAh\n", p.volts, p.percent, p.mA < 0 ? "+" : "", fabsf(p.mA), vs.batCapKnown ? "" : "~", vs.batCap);
  if (railVolts() > 0) putf("3.3V line %.2f V (min %.2f)\n", railVolts(), railMin()); else put("3.3V line ...\n"); { extern float railHalfMv(); if (flag('v')) putf("divider   %.0f mV\n", railHalfMv()); }
  putf("chip      %.1f C\n", chipTemp());
}
#endif
static void cHistory() { for (int i = max(0, histN - HIST); i < histN; i++) putf("%3d  %s\n", i + 1, hist[i % HIST].c_str()); }
static void cClear() { act = SA_CLEAR; } static void cExit() { if (rootShell || shellIsRoot()) { shellDeauth(); put("logout\n"); } else act = SA_EXIT; }
static void cPasswd() { act = SA_PASSWD; }
static void cReboot() { if (!root()) return; settingsFlush(); delay(60); ESP.restart(); }
static void cOff() { if (root()) powerOff(); }
static void cMkfs() { if (!root()) return; if (uiConfirm("mkfs", "Erase ALL files?")) put(boardDiskFormat() ? "disk formatted\n" : "failed\n"); }
static void cDmesg() {
  if (aiTrace()[0]) putf("ai: %s\n", aiTrace());
  int m; uint32_t s = uiSlowest(&m); putf("longest pause: %u ms", (unsigned)s); if (s) putf(" in %s", modeName(m)); put("\n"); { uint32_t at; for (int i = 0; i < 5 && uiSlowAt(i, s, at, m); i++) putf(" %us: %u ms, %s\n", (unsigned)at, (unsigned)s, modeName(m)); } putf("screen bus errors: %u\n", (unsigned)u8g2.busErrors());
  File f = LittleFS.open("/logs/crash.log"); if (!f) { put("no crashes recorded\n"); return; } char b[120]; while (f.available() && out.length() < OUT_MAX) { int n = f.readBytesUntil('\n', b, sizeof b - 1); b[n] = 0; put(b); put("\n"); }
}
static void cLsmod() { putf("mic    %s\n", 
#if HAS_PSRAM
  [] { extern bool micPresent(); return micPresent(); }() ? "EXP1" : "-"
#else
  "?"
#endif
  ); putf("gyro   %s\n", imuBegin() ? "yes" : "-"); imuEnd();
#if defined(BOARD_ULTRA)
  RadioKind r = radioBegin(); putf("radio  %s\n", r == RADIO_NRF24 ? "nRF24" : r == RADIO_CC1101 ? "CC1101" : "-"); radioEnd();
#endif
  extern void audioReclaimPins(); audioReclaimPins(); }

// ── Мережа й залізо ─────────────────────────────────────────────────────────
static int onOff(const char* a) { return !a ? -1 : !strcmp(a, "on") || !strcmp(a, "1") ? 1 : !strcmp(a, "off") || !strcmp(a, "0") ? 0 : -1; }
static void cWifi() { int v = onOff(arg(0)); if (v >= 0) netSetRadio(v); putf("wifi %s\n", v == 1 ? "on" : v == 0 ? "off" : netState() == NET_CONNECTED ? "connected" : netRadioOn() ? "on" : "off"); }
static void cBt() { extern void btUserSet(bool); int v = onOff(arg(0)); if (v >= 0) btUserSet(v); putf("bluetooth %s\n", btEnabled() ? "on" : "off"); }
static void cIp() { if (netState() == NET_CONNECTED) putf("wlan0  %s\n", netIp().c_str()); if (netApOn()) putf("ap0    %s\n", netApIp().c_str()); if (netState() != NET_CONNECTED && !netApOn()) put("no network\n"); }
#if !defined(GAMEOS_EMU)
struct PingJob { String host; IPAddress ip; uint32_t us[3]; volatile int n; volatile bool found, stop; volatile bool done = true; };
static void pingTask(void* a) {
  PingJob& g = *(PingJob*)a; g.found = WiFi.hostByName(g.host.c_str(), g.ip);
  for (int i = 0; g.found && i < 3 && !g.stop; i++) { WiFiClient c; uint32_t t = micros(); bool ok = c.connect(g.ip, 443, 900); if (!ok && !g.stop) { t = micros(); ok = c.connect(g.ip, 80, 900); } g.us[i] = ok ? max<uint32_t>(1, micros() - t) : 0; g.n = i + 1; c.stop(); }
  g.done = true; vTaskDelete(nullptr);
}
#endif
static void cPing() {
  if (!needArg(1)) return; if (netState() != NET_CONNECTED) { put("ping: network is unreachable\n"); return; }
#if !defined(GAMEOS_EMU)
  // мережа чекає в окремій задачі, а екран живе: раніше ping без відповіді завмирав разом із приставкою на кілька секунд
  static PingJob g; if (!g.done) { put("ping: the last one is still finishing\n"); return; } g.host = arg(0); g.ip = IPAddress(); g.n = 0; g.found = g.stop = g.done = false;
  if (xTaskCreatePinnedToCore(pingTask, "ping", 4096, &g, 1, nullptr, 0) != pdPASS) { g.done = true; put("ping: not enough memory\n"); return; }
  while (!g.done) {
    esp_task_wdt_reset(); if (digitalRead(BTN_B) == LOW) { g.stop = true; break; }
    u8g2.clearBuffer(); u8g2.setFontMode(1); u8g2.setDrawColor(1); uiSpinner(64, 24, 8); u8g2.setFont(UI_FONT); uiCenterFit(64, 48, arg(0), 120); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(61, "B: stop"); u8g2.sendBuffer(); delay(8);
  }
  keyConsumeAll(); uiPauseSkip(); if (g.stop) { put("^C\n"); return; } if (!g.found) { putf("ping: %s: unknown host\n", arg(0)); return; }
  putf("PING %s\n", g.ip.toString().c_str()); for (int i = 0; i < g.n; i++) if (g.us[i]) putf("reply: time=%.1f ms\n", g.us[i] / 1000.0f); else put("timeout\n");
#else
  putf("PING 1.1.1.1\nreply: time=12.0 ms\n");
#endif
}
static void cOpen() {
  if (!needArg(1)) return; String w = rest(1);
  extern void luaAppOpen(const char*); { String p = path(w.c_str()); if (w.endsWith(".vap") && (p.startsWith("/apps/") || p.startsWith("/games/")) && LittleFS.exists(p.c_str())) { luaAppOpen(p.c_str()); return; } }
  String q = String("/apps/") + w; if (!w.endsWith(".vap")) q += ".vap"; if (LittleFS.exists(q.c_str())) { luaAppOpen(q.c_str()); return; }      // власна програма за назвою файлу
  q.replace("/apps/", "/games/"); if (LittleFS.exists(q.c_str())) { luaAppOpen(q.c_str()); return; }
  for (int i = 0; i < MODE_COUNT; i++) if (i != MODE_JAMMER && !strcasecmp(modeName(i), w.c_str())) { navGo((GameMode)i); return; }
  extern void filesOpen(const char*); String p = path(w.c_str());                      // картинка, мелодія, текст, тека
  if (LittleFS.exists(p.c_str())) { if (denied(p, false)) return; if (p.endsWith(".ir")) { put("open: use Files to send IR\n"); return; } filesOpen(p.c_str()); return; }
  putf("open: %s: not found (see: apps)\n", w.c_str());
}
static void cApps() { int col = 0; for (int i = 4; i < MODE_COUNT; i++) { const char* n = modeName(i); if (i == MODE_FILES_VIEW || i == MODE_CONNECT || i == MODE_JAMMER) continue; int w = strlen(n) + 2; if (col + w > 32) { put("\n"); col = 0; } putf("%s, ", n); col += w; } put("\n"); }
static void cBeep() { audioTone(arg(0) ? constrain(atoi(arg(0)), 50, 12000) : 1000, arg(1) ? constrain(atoi(arg(1)), 1, 2000) : 120); }
static void cPlay() { if (needArg(1) && !audioPlayRtttl(rest(1).c_str())) put("play: name:d=8,o=5,b=120:c,e,g\n"); }
static void cVol() { if (arg(0)) { buzVol = constrain(atoi(arg(0)), 0, 5); audioSetVolume(buzVol); extern void saveSettings(); saveSettings(); } putf("volume %d/5\n", buzVol); }
static void cBright() { if (arg(0)) { displayBrightness = constrain(atoi(arg(0)), 5, 100) * 255 / 100; u8g2.setContrast(displayBrightness); extern void saveSettings(); saveSettings(); } putf("brightness %d%%\n", displayBrightness * 100 / 255); }
static void cLed() { if (ac < 4) { put("led <r> <g> <b>  0..255\n"); return; } ledFlash(constrain(atoi(av[1]), 0, 255), constrain(atoi(av[2]), 0, 255), constrain(atoi(av[3]), 0, 255), 3000); }
static void cInvert() { extern bool invertColors; extern void setInvert(bool); setInvert(!invertColors); }
static void cShot() { uiScreenshot("terminal"); }
static void cSleep() { extern void sleepScreen(); if (arg(0)) delay(constrain(atoi(arg(0)), 0, 3) * 1000); }

// ── Lua і дрібнички ─────────────────────────────────────────────────────────
static size_t luaUsed;
static void* luaA(void*, void* p, size_t o, size_t n) { if (!p) o = 0; if (!n) { free(p); luaUsed -= o; return nullptr; } if (luaUsed + n - o > (HAS_PSRAM ? 256 * 1024u : 30 * 1024u)) return nullptr; void* q = realloc(p, n); if (q) luaUsed += n - o; return q; }
static int luaPrint(lua_State* L) { for (int i = 1; i <= lua_gettop(L); i++) { if (i > 1) put("  "); put(luaL_tolstring(L, i, nullptr)); lua_pop(L, 1); } put("\n"); return 0; }
static int luaBody(lua_State* L) {
    static const luaL_Reg LIBS[] = {{LUA_GNAME, luaopen_base}, {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math}};
    for (const luaL_Reg& l : LIBS) { luaL_requiref(L, l.name, l.func, 1); lua_pop(L, 1); }
    for (const char* g : {"dofile", "loadfile"}) { lua_pushnil(L); lua_setglobal(L, g); }
    lua_register(L, "print", luaPrint);
    if (luaL_loadstring(L, (const char*)lua_touserdata(L, 1))) return lua_error(L); lua_call(L, 0, 0); return 0;
}
static void runLua(const char* code) {
  luaUsed = 0; lua_State* L = lua_newstate(luaA, nullptr); if (!L) { put("lua: not enough memory\n"); return; }
  static uint32_t t0; t0 = millis();
  lua_pushcfunction(L, luaBody);
  lua_sethook(L, [](lua_State* L, lua_Debug*) { if (millis() - t0 > 2000) luaL_error(L, "stopped after 2 s"); }, LUA_MASKCOUNT, 2000);
  lua_pushlightuserdata(L, (void*)code); if (lua_pcall(L, 1, 0, 0)) { const char* e = lua_tostring(L, -1); put(e ? e : "error"); put("\n"); } lua_close(L);
}
static void cLua() { String c = ac > 1 ? rest(1) : in ? String(in) : String(); if (!c.length()) put("lua print(2^10)\n"); else runLua(c.c_str()); }
static void cBc() { String c = ac > 1 ? rest(1) : in ? String(in) : String(); if (!c.length()) put("bc 2*(3+4)\n"); else runLua((String("print(") + c + ")").c_str()); }
static void cSeq() { if (!needArg(1)) return; int a = ac > 2 ? atoi(av[1]) : 1, b = atoi(av[ac > 2 ? 2 : 1]); for (int i = a; i <= b && out.length() < OUT_MAX; i++) putf("%d\n", i); }
static void cCow() { String s = ac > 1 ? rest(1) : in ? String(in) : String("moo"); s.trim(); if (s.length() > 26) s = s.substring(0, 26); String l; for (unsigned i = 0; i < s.length() + 2; i++) l += '-'; putf(" %s\n< %s >\n %s\n  \\  ^__^\n   \\ (oo)\\____\n     (__)\\    )\\\n         ||--w|\n         ||  ||\n", l.c_str(), s.c_str(), l.c_str()); }
static void cFortune() { static const char* const F[] = {"There is no place like 127.0.0.1", "It works on my console.", "Have you tried turning it off and on?", "99 bugs in the code... fix one: 127 bugs.", "Real gamers read the serial log.", "Solder is just hot glue with ambitions."}; putf("%s\n", F[random(6)]); }
static void cMatrix() { act = SA_MATRIX; } static void cSl() { act = SA_TRAIN; }
extern const char RICK_RTTTL[] = "Rickroll:d=16,o=5,b=114:g#,a#,c#6,a#,8f.6,8f.6,4d#.6,g#,a#,c#6,a#,8d#.6,8d#.6,8c#.6,c6,8a#,g#,a#,c#6,a#,4c#6,8d#6,8c.6,a#,8g#,8g#,4d#6,2c#6";
static void cRick() { put("We're no strangers to love\nYou know the rules and so do I\nNever gonna give you up!\n"); audioPlayRtttl(RICK_RTTTL); }
static void cSudo(); static void cSu() { act = SA_SUDO; if (shellIsRoot()) { act = SA_NONE; rootShell = true; } } static void cHelp();

// ai <питання> — відповідь пише термінал (pcterm.h); у конвеєрі ШІ бачить вихід попередньої команди: dmesg | ai що це?
static void cAi() {
  if (who == SW_AI) { put("ai: not for the assistant\n"); return; } String q = rest(1); q.trim();
  if (!q.length() && !in) { if (HAS_PSRAM) put("ai <question>\n"); navGo(MODE_AI); return; }
#if HAS_PSRAM
  if (in) { q += "\n\n"; q += String(in).substring(0, 3000); }
  if (aiTermStart(q.c_str())) act = SA_AI; else put("ai: still busy with the last question\n");
#else
  put("ai: open AI chat\n");
#endif
}

struct Cmd { const char* name; void (*fn)(); const char* help; bool safe; };
static const Cmd CMDS[] = {
  {"help", cHelp, "this list; help <cmd>", true}, {"ls", cLs, "list files: ls -l -a", true}, {"cd", cCd, "change folder", true}, {"pwd", cPwd, "where am I", true}, {"cat", cCat, "show a file", true},
  {"head", cHead, "first lines: head -5 f", true}, {"tail", cTail, "last lines", true}, {"grep", cGrep, "find text: -i -v -n", true}, {"wc", cWc, "count lines, words", true}, {"find", cFind, "find files: find / vap", true}, {"tree", cTree, "folder tree", true},
  {"echo", cEcho, "print; echo hi > file", true}, {"touch", cTouch, "create a file", false}, {"mkdir", cMkdir, "create a folder", false}, {"rm", cRm, "delete: rm -r folder", false}, {"cp", cCp, "copy", false}, {"mv", cMv, "move, rename", false},
  {"df", cDf, "disk space", true}, {"clip", cClip, "copied text: clip, clip TEXT, clip -l", true}, {"du", cDu, "folder size", true}, {"free", cFree, "memory", true}, {"ps", cPs, "tasks", true}, {"uptime", cUptime, "time, battery, mA", true}, {"uname", cUname, "system: uname -a", true}, {"whoami", cWho, "who am I", true}, {"id", cId, "user and groups", true}, {"date", cDate, "date and time", true},
#if HAS_INA226
  {"sensors", cSensors, "volts, mA, chip temp", true},
#endif
  {"fastfetch", cFetch, "system card", true}, {"dmesg", cDmesg, "pauses and crashes", true}, {"lsmod", cLsmod, "attached modules", true}, {"history", cHistory, "last commands", true},
  {"wifi", cWifi, "wifi on|off", false}, {"bt", cBt, "bt on|off", false}, {"ip", cIp, "addresses", true}, {"ping", cPing, "ping host", true}, {"open", cOpen, "open Snake | a.png", false}, {"apps", cApps, "what can be opened", true},
  {"beep", cBeep, "beep 880 200", false}, {"play", cPlay, "play RTTTL", false}, {"vol", cVol, "volume 0..5", false}, {"bright", cBright, "brightness 5..100", false}, {"led", cLed, "led 255 0 80", false}, {"invert", cInvert, "invert the screen", false}, {"shot", cShot, "screenshot", false}, {"sleep", cSleep, "wait seconds", true},
  {"ai", cAi, "ask AI: ai why is it hot?", false}, {"lua", cLua, "run Lua code", true}, {"bc", cBc, "calculator", true}, {"seq", cSeq, "numbers 1..n", true}, {"cowsay", cCow, "cow says", true}, {"fortune", cFortune, "wisdom", true}, {"cmatrix", cMatrix, "the Matrix", true}, {"sl", cSl, "steam train", true}, {"rickroll", cRick, "you know", true},
  {"sudo", cSudo, "run as root", false}, {"su", cSu, "become root", false}, {"passwd", cPasswd, "set sudo password", false}, {"reboot", cReboot, "root: restart", false}, {"poweroff", cOff, "root: turn off", false}, {"mkfs", cMkfs, "root: erase disk", false}, {"clear", cClear, "clear screen", true}, {"exit", cExit, "leave root / terminal", true},
};
static const int NC = sizeof CMDS / sizeof CMDS[0];
static const Cmd* find(const char* n) { if (!strcmp(n, "neofetch")) n = "fastfetch"; if (!strcmp(n, "ifconfig")) n = "ip"; if (!strcmp(n, "top")) n = "ps"; if (!strcmp(n, "shutdown")) n = "poweroff"; if (!strcmp(n, "run")) n = "open"; if (!strcmp(n, "dir")) n = "ls"; if (!strcmp(n, "man")) n = "help"; for (const Cmd& c : CMDS) if (!strcmp(c.name, n)) return &c; return nullptr; }
static void cHelp() {
  if (ac > 1) { const Cmd* c = find(av[1]); if (c) putf("%s: %s\n", c->name, c->help); else putf("no help for %s\n", av[1]); return; }
  int col = 0; for (const Cmd& c : CMDS) { int w = strlen(c.name) + 1; if (col + w > 32) { put("\n"); col = 0; } putf("%s ", c.name); col += w; } put("\nhelp <cmd>, a | b, a > file\n");
}
const char* const* shellNames(int& n) { static const char* N[NC]; for (int i = 0; i < NC; i++) N[i] = CMDS[i].name; n = NC; return N; }

// ── Розбір рядка: лапки, |, >, >> ───────────────────────────────────────────
static void parse(char* s) {
  ac = 0; char* o = s;
  while (*s && ac < MAXA) {
    while (*s == ' ') s++; if (!*s) break; av[ac++] = o; char q = 0;
    for (; *s && (q || *s != ' '); s++) { if (q ? *s == q : (*s == '"' || *s == '\'')) q = q ? 0 : *s; else *o++ = *s; }
    bool more = *s; *o++ = 0; if (more) s++; if (o > s) o = s;
  }
}
static char* cut(char* s, char c) { char q = 0; for (; *s; s++) { if (q) { if (*s == q) q = 0; } else if (*s == '"' || *s == '\'') q = *s; else if (*s == c) { *s = 0; return s + 1; } } return nullptr; }
static void one(char* s) {
  while (*s == ' ') s++; bool isLua = !strncmp(s, "lua ", 4) || !strncmp(s, "bc ", 3) || !strncmp(s, "ai ", 3);
  if (isLua) { char* a = strchr(s, ' '); *a++ = 0; int n = strlen(a); if (n > 1 && (*a == '"' || *a == '\'') && a[n - 1] == *a) { a[n - 1] = 0; a++; } av[0] = s; av[1] = a; ac = 2; }      // код лишаємо як є, з лапками всередині
  else parse(s);
  if (!ac) return; if (!strcmp(av[0], "ll")) { av[0] = (char*)"ls"; av[ac < MAXA ? ac++ : ac - 1] = (char*)"-l"; }
  const Cmd* c = find(av[0]); if (c) c->fn(); else { int i = 0; for (; i < MODE_COUNT; i++) if (!strcasecmp(modeName(i), av[0])) break; if (i < MODE_COUNT && ac == 1 && i != MODE_JAMMER) navGo((GameMode)i); else putf("%s: command not found\n", av[0]); }
}
static void cSudo() {
  if (ac < 2) { put("sudo <command>\n"); return; }
  if (!shellIsRoot()) { act = SA_SUDO; return; }
  if (!strcmp(av[1], "-s") || !strcmp(av[1], "su")) { rootShell = true; return; }
  if (!strcmp(av[1], "-k")) { shellDeauth(); return; }
  for (int i = 1; i < ac; i++) av[i - 1] = av[i]; ac--; const Cmd* c = find(av[0]); if (c && c->fn != cSudo) c->fn(); else putf("sudo: %s: command not found\n", av[0]);
}
String shellRun(const char* line, ShellWho w) {
  static bool busy = false; if (busy) return "busy\n"; busy = true;
  out = ""; act = SA_NONE; who = w; in = nullptr; char* s = strdup(line); if (!s) { busy = false; return "no memory\n"; }
  char* t = s; while (*t == ' ') t++; int n = strlen(t); while (n && isspace((uint8_t)t[n - 1])) t[--n] = 0;
  if (*t && w == SW_USER && (!histN || hist[(histN - 1) % HIST] != t)) hist[histN++ % HIST] = t;
  bool code = !strncmp(t, "lua ", 4) || !strncmp(t, "bc ", 3) || !strncmp(t, "ai ", 3); char* file = nullptr; bool app = false;
  if (!code && (file = cut(t, '>'))) { if (*file == '>') { app = true; file++; } while (*file == ' ') file++; }
  String carry; bool elevated = false;
  while (t) {
    char* next = code ? nullptr : cut(t, '|'); one(t); if (act == SA_SUDO) { elevated = true; break; }
    t = next; if (t) { carry = out; out = ""; in = carry.c_str(); }
  }
  in = nullptr;
  if (file && !elevated && *file) {
    String p = path(strtok(file, " ")); String txt = out; out = "";
    if (!denied(p, true)) { for (int i = p.indexOf('/', 1); i > 0; i = p.indexOf('/', i + 1)) if (!LittleFS.exists(p.substring(0, i).c_str())) LittleFS.mkdir(p.substring(0, i).c_str()); File f = LittleFS.open(p.c_str(), app ? "a" : "w"); if (!f || f.print(txt) != txt.length()) putf("cannot write %s\n", p.c_str()); f.close(); fsInvalidate(); }
  }
  free(s); String r = out; out = ""; busy = false; who = SW_USER; return r;
}
const char* shellPrompt() { static char b[FS_PATH + 24]; const char* p = cwd; int n = strlen(p); if (n > 12) p += n - 12; snprintf(b, sizeof b, "%s:%s%c ", shellIsRoot() ? "root" : "voltix", p, shellIsRoot() ? '#' : '$'); return b; }
bool shellSafe(const char* line) { if (strpbrk(line, ">")) return false; char b[24]; while (*line == ' ') line++; size_t n = strcspn(line, " |"); if (n >= sizeof b) return false; memcpy(b, line, n); b[n] = 0; const Cmd* c = find(b); if (!c || !c->safe) return false; const char* p = strchr(line, '|'); return !p || shellSafe(p + 1); }
