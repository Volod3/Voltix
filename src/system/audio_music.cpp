// GameOS — мелодії RTTTL, теми звуків і системні події
// Не залежить від заліза: ноти йдуть у чергу audioTone()/audioRest() (system/audio.cpp
// на приставці або емулятор на ПК).
#include "audio.h"
#include "settings.h"
#include "lights.h"
bool modeIsGame();
#include <LittleFS.h>

// ── RTTTL ────────────────────────────────────────────────────────────────────
static const uint16_t NOTE_C4[12] = {262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494};

// Розбирає мелодію і віддає ноти по одній (f = 0 — пауза); повертає їх кількість, 0 — помилка
int audioParseRtttl(const char* s, void (*note)(uint16_t f, uint16_t ms, void* u), void* u) {
  if (!s) return 0;
  int count = 0;
  const char* p = strchr(s, ':');
  if (!p) return 0;
  p++;
  int defD = 4, defO = 6, bpm = 63;
  while (*p && *p != ':') {
    while (*p == ' ' || *p == ',') p++;
    char k = tolower(*p);
    if (k && p[1] == '=') {
      int v = atoi(p + 2);
      if (k == 'd' && v > 0) defD = v;
      else if (k == 'o' && v >= 3 && v <= 8) defO = v;
      else if (k == 'b' && v > 0) bpm = v;
      p += 2; while (isdigit((unsigned char)*p)) p++;
    } else if (*p && *p != ':') p++;
  }
  if (*p != ':') return 0;
  p++;
  uint32_t whole = 60000UL * 4 / bpm;
  while (*p) {
    while (*p == ' ' || *p == ',') p++;
    if (!*p) break;
    int d = 0; while (isdigit((unsigned char)*p)) d = d * 10 + (*p++ - '0');
    if (!d) d = defD;
    char n = tolower(*p); if (!n) break; p++;
    int idx = -1;
    switch (n) { case 'c': idx = 0; break; case 'd': idx = 2; break; case 'e': idx = 4; break;
                 case 'f': idx = 5; break; case 'g': idx = 7; break; case 'a': idx = 9; break;
                 case 'b': case 'h': idx = 11; break; case 'p': idx = -1; break; default: return count; }
    if (*p == '#') { if (idx >= 0) idx++; p++; }
    uint32_t dur = whole / d;
    if (*p == '.') { dur += dur / 2; p++; }
    int o = defO; if (isdigit((unsigned char)*p)) o = *p++ - '0';
    if (*p == '.') { dur += dur / 2; p++; }
    dur = min<uint32_t>(dur, 60000); count++;
    if (idx < 0) note(0, dur, u);
    else {
      if (idx == 12) { idx = 0; o++; }
      uint32_t f = NOTE_C4[idx];
      if (o > 4) f <<= (o - 4); else if (o < 4) f >>= (4 - o);
      // невелика пауза між нотами, щоб однакові ноти не зливались
      uint16_t gap = dur > 40 ? 8 : 0;
      note((uint16_t)f, dur - gap, u);
      if (gap) { note(0, gap, u); count++; }
    }
  }
  return count;
}
bool audioPlayRtttl(const char* s) { return audioVolume() && audioParseRtttl(s, [](uint16_t f, uint16_t ms, void*) { if (f) audioTone(f, ms); else audioRest(ms); }, nullptr) > 0; }

// ── Теми ─────────────────────────────────────────────────────────────────────
static const char* const EV_KEYS[SND_EVENT_COUNT] = {
  "nav", "select", "back", "error", "success", "boot", "notify", "alarm", "on", "off", "key", "shutter"};

static const char* const DEFAULT_THEME[SND_EVENT_COUNT] = {
  "n:d=64,o=7,b=200:d",
  "s:d=32,o=7,b=200:g,32b",
  "b:d=32,o=6,b=200:g,32d",
  "e:d=16,o=4,b=160:c,16p,8c",
  "o:d=16,o=6,b=180:c,e,g,8c7",
  "v:d=16,o=5,b=140:c,e,g,c6,8p,4g6",
  "t:d=16,o=6,b=160:e,g",
  "a:d=8,o=6,b=180:c7,e,c7,e,c7,e,4p,c7,e,c7,e,c7,e",
  "1:d=32,o=6,b=200:c,g",
  "0:d=32,o=6,b=200:g,c",
  "k:d=64,o=7,b=200:a",
  "c:d=64,o=5,b=200:c6,g,c,16p",
};

static String themeEv[SND_EVENT_COUNT];
static char themeName[24] = "default";

bool audioLoadTheme(const char* name) {
  for (int i = 0; i < SND_EVENT_COUNT; i++) themeEv[i] = "";
  strlcpy(themeName, "default", sizeof(themeName));
  if (!name || !*name || !strcmp(name, "default")) return true;
  String path = String("/themes/") + name + ".thm";
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  while (f.available()) {
    String l = f.readStringUntil('\n'); l.trim();
    if (!l.length() || l[0] == '#') continue;
    int eq = l.indexOf('='); if (eq < 1) continue;
    String k = l.substring(0, eq); k.trim(); k.toLowerCase();
    String v = l.substring(eq + 1); v.trim();
    for (int i = 0; i < SND_EVENT_COUNT; i++)
      if (k == EV_KEYS[i]) themeEv[i] = v.indexOf(':') >= 0 ? v : String("x:") + v;
  }
  f.close();
  strlcpy(themeName, name, sizeof(themeName));
  return true;
}
const char* audioThemeName() { return themeName; }

int audioListThemes(char names[][24], int max) {
  int n = 0;
  if (n < max) strlcpy(names[n++], "default", 24);
  File d = LittleFS.open("/themes");
  if (!d) return n;
  for (File f = d.openNextFile(); f && n < max; f = d.openNextFile()) {
    String s = f.name();
    int sl = s.lastIndexOf('/'); if (sl >= 0) s = s.substring(sl + 1);
    if (s.endsWith(".thm")) { s.remove(s.length() - 4); strlcpy(names[n++], s.c_str(), 24); }
  }
  return n;
}

#if HAS_PSRAM
bool audioMine = false; static bool musOn = false, other = false; static uint32_t otherT = 0;
void audioMusic(bool on) { musOn = on; if (!on) other = false; }
void audioOther() { if (!musOn) return; if (!other) { audioStop(); other = true; } otherT = millis(); }
bool audioMusicOn() { return musOn && !other; }
bool audioForeign() { if (!other) return false; if (audioBusy()) otherT = millis(); if (millis() - otherT < 700) return true; other = false; return false; }
#endif
// Кожна подія ще й блимає світлодіодом — і з вимкненим звуком теж
static void eventLight(SoundEvent ev) {
  switch (ev) {
    case SND_NAV: case SND_KEY: light(0x506070, LF_PULSE, 130); break; case SND_SELECT: light(0xB0E0FF, LF_PULSE, 340); break; case SND_BACK: light(0, LF_DIP, 260); break;
    case SND_TOGGLE_ON: light(0x20FF40, LF_PULSE, 420); break; case SND_TOGGLE_OFF: light(0xFF5000, LF_PULSE, 380); break; case SND_SHUTTER: light(0xFFFFFF, LF_PULSE, 480); break;
    case SND_SUCCESS: light(0x10FF30, LF_BEAT, 1000); break; case SND_ERROR: light(0xFF0000, LF_TWICE, 560); break; case SND_NOTIFY: light(0xA020FF, LF_BEAT, 1500); break; default: break;
  }
}
void audioEvent(SoundEvent ev) {
  if (!modeIsGame() || vs.gameLed) eventLight(ev);
  if (ev >= SND_EVENT_COUNT || audioVolume() == 0) return;
#if HAS_PSRAM
  if (musOn && !other && ev != SND_ERROR && ev != SND_NOTIFY && ev != SND_ALARM) return;      // клацання не рвуть пісню
#endif
  // навігація не має накопичуватись у черзі при швидкому гортанні
  if ((ev == SND_NAV || ev == SND_KEY) && audioQueued() > 2) return;
  if ((ev == SND_NAV || ev == SND_KEY) && !vs.keyClick) return;      // «Key click sound» вимкнено
  // одне натискання — один звук: меню вже клацнуло, а екран, який воно відкрило, клацає вдруге
  static uint32_t clickT = 0; static uint8_t clickEv = SND_NAV; const bool click = ev == SND_NAV || ev == SND_KEY || ev == SND_SELECT || ev == SND_BACK || ev == SND_TOGGLE_ON || ev == SND_TOGGLE_OFF;
  if (click) { if (clickEv != SND_NAV && clickEv != SND_KEY && millis() - clickT < 90) return; clickT = millis(); clickEv = ev; }
  const char* s = themeEv[ev].length() ? themeEv[ev].c_str() : DEFAULT_THEME[ev];
  audioPlayRtttl(s);
}


// ── Звук увімкнення ──────────────────────────────────────────────────────────
// Буззер уміє лише одну ноту за раз, тож акорди тут — швидкі перебори, як у восьмибітних іграх: вухо зливає їх в одне ціле.
// Тема зі своїм «boot» грає свою мелодію замість цього.
static bool ownBoot() { return themeEv[SND_BOOT].length() > 0; }
void audioBootHum(float k) {
  static int step = 0; if (k < 0) { step = 0; audioHold(0); return; } if (ownBoot()) return;
  // розгін: тихі краплі частішають, гучнішають і піднімаються
  static const uint16_t N[] = {392, 523, 587, 784, 880, 1047, 1175, 1568, 1760}; static const uint8_t AT[] = {2, 24, 42, 56, 67, 76, 84, 90, 95};
  while (step < 9 && k * 100 >= AT[step]) { audioTone(N[step], 34, 70 + step * 20); step++; }
}
void audioBootHit() {
  audioStop(); if (ownBoot()) { audioEvent(SND_BOOT); return; }
  for (int i = 0; i < 7; i++) audioTone((uint16_t)(1300 * powf(0.72f, i)), 9);                             // удар
  audioRest(45);
  static const uint16_t F[][3] = {{784, 105, 255}, {1047, 105, 255}, {1319, 105, 255}, {1568, 210, 255}, {1319, 105, 230}, {1568, 330, 255}, {1568, 90, 90}, {1568, 90, 40}};      // клич: соль-до-мі-соль, мі-соль і луна
  for (auto& n : F) audioTone(n[0], n[1], n[2]);
}
void audioBootLogo() {
  if (ownBoot()) return;
  static const uint16_t C[][3] = {{1397, 90, 230}, {1760, 90, 230}, {2093, 90, 240}, {1568, 90, 240}, {1976, 90, 240}, {2349, 90, 250}, {2093, 80, 255}, {2637, 80, 255}, {3136, 80, 255}, {2093, 420, 255}, {2093, 110, 80}, {2093, 110, 35}};      // фа — соль — до: розв'язка
  for (auto& n : C) audioTone(n[0], n[1], n[2]);
}
