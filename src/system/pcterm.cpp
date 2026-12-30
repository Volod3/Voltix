// GameOS — ШІ в терміналі й термінал ПК (опис — pcterm.h)
#include "../voltix.h"
#include "pcterm.h"
#include "shell.h"
#include "ai.h"
#include "net.h"
#include "board.h"
#include "sleep.h"

#if HAS_PSRAM
enum : uint8_t { S_OFF, S_ANSWER, S_CMDS, S_ASK }; static uint8_t st = S_OFF; static int rounds = 0; static char cmd[120]; static String results;
static const int ROUNDS = 4;
bool aiTermBusy() { return st != S_OFF; }
bool aiTermStart(const char* q) { if (aiState() == AI_BUSY) return false; rounds = 0; results = ""; aiAsk(q); st = S_ANSWER; return true; }
void aiTermStop() { if (st == S_ANSWER) aiCancel(); st = S_OFF; results = ""; }
static String runCmd() {
  bool sudo = !strncmp(cmd, "sudo ", 5) || !strncmp(cmd, "reboot", 6) || !strncmp(cmd, "poweroff", 8);
  if (sudo) { if (shellNeedPass()) return "sudo: run it yourself, the password is needed"; shellAuth(""); }
  String r = shellRun(cmd, SW_AI); shellAct(); if (sudo) shellDeauth(); r.trim(); return r;
}
static AtEvent did(const String& r, String& out) {
  out = String("$ ") + cmd + "\n" + r + "\n"; if (results.length()) results += "\n"; results += String("$ ") + cmd + "\n" + r.substring(0, 1200); st = S_CMDS; return AT_TEXT;
}
AtEvent aiTermStep(String& out) {
  out = "";
  switch (st) {
    case S_ANSWER: {
      AiState s = aiState(); if (s == AI_BUSY) return AT_WAIT;
      if (s == AI_ERROR) { out = String("ai: ") + aiError() + "\n"; st = S_OFF; return AT_TEXT; }
      int n = aiCount(); if (n && !aiMsg(n - 1).me) for (const char* s = aiMsg(n - 1).text; *s;) { const char* e = strchr(s, '\n'); size_t k = e ? e - s + 1 : strlen(s); if (strncmp(s, "$ ", 2)) for (size_t i = 0; i < k; i++) out += s[i]; s += k; }       // рядки «$ команда» покажемо, коли виконаємо
      out.trim(); if (out.length()) out += "\n"; st = S_CMDS; return AT_TEXT;
    }
    case S_CMDS:
      if (aiPendingCmd(cmd, sizeof cmd)) { if (shellSafe(cmd)) return did(runCmd(), out); out = cmd; st = S_ASK; return AT_ASK; }
      if (results.length() && rounds < ROUNDS && aiBot(vs.aiBot).prov != AP_FREE) { rounds++; String r = results; results = ""; if (aiContinue(r.c_str())) { st = S_ANSWER; return AT_WAIT; } }
      else if (results.length()) aiNote(results.c_str());
      results = ""; st = S_OFF;
      if (aiPendingApp()) { extern void aiChatActions(); out = String("app \"") + aiPendingAppName() + "\" is ready: testing it on the screen\n"; aiChatActions(); return AT_TEXT; }
      { const char *an, *ab; if (char k = aiPendingArt(&an, &ab)) { extern void aiChatActions(); out = String(k == 'M' ? "melody \"" : "drawing \"") + an + "\" is ready: opening it on the screen\n"; aiChatActions(); return AT_TEXT; } }
      return AT_IDLE;
    case S_ASK: out = cmd; return AT_ASK;
  }
  return AT_IDLE;
}
String aiTermAnswer(bool yes) {
  String o; if (st != S_ASK) return o; if (yes) { did(runCmd(), o); return o; }
  if (results.length()) results += "\n"; results += String("$ ") + cmd + "\n(the user said no)"; st = S_CMDS; return String("$ ") + cmd + "\ncancelled\n";
}
#else
bool aiTermBusy() { return false; } bool aiTermStart(const char*) { return false; } void aiTermStop() {} AtEvent aiTermStep(String&) { return AT_IDLE; } String aiTermAnswer(bool) { return ""; }
#endif

#if HAS_PSRAM
#ifndef GAMEOS_EMU
#include <esp_heap_caps.h>
#endif
// Паспорт системи для tools/voltix.py: рядки «назва<TAB>значення»
bool btEnabled();
#define ADD(...) do { snprintf(b, sizeof b, __VA_ARGS__); o += b; } while (0)
static String info() {
  String o; char b[120];
  const PowerInfo& p = powerInfo(); uint32_t up = millis() / 1000; static const char* const PWS[] = {"on battery", "plugged in", "charging"};
  ADD("OS\tGameOS %s (built %s)\n", VOLTIX_VERSION, __DATE__);
  ADD("Host\tVoltix Ultra, ESP32-S3 + ATmega32U4\n");
#ifndef GAMEOS_EMU
  ADD("Kernel\tFreeRTOS %s, %u tasks\n", tskKERNEL_VERSION_NUMBER, (unsigned)uxTaskGetNumberOfTasks());
#else
  ADD("Kernel\tFreeRTOS (emulator)\n");
#endif
  ADD("Uptime\t%uh %um %us\n", (unsigned)(up / 3600), (unsigned)(up / 60 % 60), (unsigned)(up % 60));
  ADD("Screen\tSH1106 128x64, %u fps, %s\n", u8g2.fps(), modeName(currentMode));
  ADD("CPU\tXtensa LX7 x2, %u MHz, %.0f C\n", (unsigned)getCpuFrequencyMhz(), temperatureRead());
#ifndef GAMEOS_EMU
  uint32_t ram = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
#else
  uint32_t ram = 320 * 1024;
#endif
  ADD("Memory\t%u / %u KB\n", (unsigned)((ram - memFreeInternal()) / 1024), (unsigned)(ram / 1024));
  ADD("PSRAM\t%u / %u KB\n", (unsigned)((memPsramSize() - memFreePsram()) / 1024), (unsigned)(memPsramSize() / 1024));
  ADD("Disk\t%u / %u KB, %s\n", (unsigned)(fsUsedCached() / 1024), (unsigned)(fsTotalCached() / 1024), boardDiskName());
  ADD("Battery\t%d%%, %.2f V, %.0f mA, %s\n", p.percent, p.volts, fabsf(p.mA), PWS[p.state + 1]);
  ADD("Network\t%s\n", netState() == NET_CONNECTED ? netIp().c_str() : netApOn() ? netApIp().c_str() : netRadioOn() ? "not connected" : "off");
  ADD("Bluetooth\t%s\n", btEnabled() ? "on" : "off");
  ADD("Mode\tpower saving %s, volume %d of 5\n", powerSaving() ? "on" : "off", (int)buzVol);
  return o;
}

String pcCommand(const char* line) {
  char k[16]; size_t n = strcspn(line, " "); if (n >= sizeof k) return ""; memcpy(k, line, n); k[n] = 0; const char* arg = line + n; while (*arg == ' ') arg++;
  if (!strcmp(k, "sh")) {                                  // та сама оболонка, що й на екрані; власник кабелю підтверджує sudo сам, а пароль питає ПК
    String r = shellRun(arg); ShellAct a = shellAct();
    if (a == SA_SUDO) { if (shellNeedPass()) return "PASSWORD\n"; shellAuth(""); r = shellRun(!strcmp(arg, "su") ? "sudo -s" : arg); a = shellAct(); }
    if (a == SA_AI) r += "AI\n"; return r;
  }
  if (!strcmp(k, "info")) return info();
  if (!strcmp(k, "sh-pass")) return shellAuth(arg) ? "granted\n" : "wrong password\n";
  if (!strcmp(k, "sh-prompt")) return String(shellPrompt()) + "\n";
  if (!strcmp(k, "ai-poll")) { static const char* const E[] = {"idle", "wait", "text", "ask"}; String o; AtEvent e = aiTermStep(o); if (e == AT_WAIT) o = String((int)strlen(aiLive())) + " " + aiWaitLeft() + "\n"; return String(E[e]) + "\n" + o; }
  if (!strcmp(k, "ai-answer")) return aiTermAnswer(*arg == 'y');
  if (!strcmp(k, "ai-stop")) { aiTermStop(); return "stopped\n"; }
  return "";
}
#endif
