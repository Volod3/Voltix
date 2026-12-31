// GameOS — голосовий набір (див. voice.h)
#include "../voltix.h"
#include "voice.h"
#include "ai.h"
#include "net.h"
#include "board.h"
#if HAS_PSRAM

static const int RATE = 8000, MAX_S = 15;
enum VSt : uint8_t { V_OFF, V_REC, V_SEND };
static VSt vst = V_OFF; static uint8_t* wav = nullptr; static uint32_t len = 0, t0 = 0; static bool ua = false;
static float lvl = 0, bars[32]; static uint32_t barT = 0; static int peak = 0;

bool voiceActive() { return vst != V_OFF; }
static void drop(const char* why) { free(wav); wav = nullptr; if (vst != V_OFF) u8g2.startTransition(-2, 200); vst = V_OFF; keyConsumeAll(); if (why) { uiToast(why, ICON_MIC, 1800); audioEvent(SND_ERROR); } }

void voiceOpen(bool ukrainian) {
  ua = ukrainian;
  if (!aiHasKey(AP_GROQ)) { uiToast("Groq key: AI chat > Keys", ICON_KEY, 2200); audioEvent(SND_ERROR); return; }
  if (netState() != NET_CONNECTED) { uiToast("Connect to Wi-Fi first", ICON_WIFI, 1800); audioEvent(SND_ERROR); return; }
  if (aiHearState() == AI_BUSY || aiState() == AI_BUSY) { uiToast("AI is busy, wait a bit"); return; }
  wav = (uint8_t*)bigAlloc(44 + RATE * MAX_S); if (!wav || !micStart()) { drop("Not enough memory"); return; }
  len = 0; t0 = millis(); lvl = 0; peak = 0; memset(bars, 0, sizeof bars); vst = V_REC; keyConsumeAll(); u8g2.startTransition(2, 240);
}

int voiceRun(char* out, size_t cap) {
  uint32_t now = millis();
  if (vst == V_REC) {
    for (int n; len < (uint32_t)RATE * MAX_S && (n = micRead(wav + 44 + len, min<int>(512, RATE * MAX_S - len))) > 0; len += n)
      for (int i = 0; i < n; i++) peak = max(peak, abs(wav[44 + len + i] - 128));
    if (now - barT > 60) { barT = now; memmove(bars, bars + 1, sizeof bars - sizeof bars[0]); bars[31] = sqrtf(min(1.0f, peak / 100.0f)); peak = 0; }
    if (keyPressed(BTN_B)) { micStop(); audioEvent(SND_BACK); drop(nullptr); return -1; }
    if (keyPressed(BTN_A) || len >= (uint32_t)RATE * MAX_S) {
      micStop();
      if (len < RATE / 3) { drop("Too short"); return -1; }
      wavHead(wav, len); bool ok = aiHear(wav, 44 + len, ua); if (ok) wav = nullptr;               // далі пам'ять звільнить фонова задача
      if (!ok) { drop("Not enough memory"); return -1; }
      vst = V_SEND; t0 = now; audioEvent(SND_SELECT); keyConsumeAll(); u8g2.startTransition(0);
    }
  } else if (vst == V_SEND) {
    AiState s = aiHearState();
    if (s == AI_DONE) { strlcpy(out, aiHeard(), cap); drop(nullptr); if (!*out) { uiToast("Heard nothing", ICON_MIC); return -1; } audioEvent(SND_SUCCESS); return 1; }
    if (s == AI_ERROR) { drop(aiHeard()); return -1; }
    if (keyPressed(BTN_B)) { aiHearCancel(); audioEvent(SND_BACK); drop(nullptr); return -1; }
  } else return -1;

  u8g2.clearBuffer(); uiHeader(vst == V_REC ? "Speak" : "Writing it down");
  for (int i = 0; i < 32; i++) {                                         // хвиля голосу; під час розпізнавання по ній біжить сплеск
    float v = vst == V_REC ? bars[i] : 0.12f + 0.55f * expf(-powf((i - fmodf((now - t0) / 28.0f, 44.0f) + 6) / 3.5f, 2));
    int h = 1 + (int)(v * 14); u8g2.drawBox(i * 4, 34 - h, 3, h * 2);
  }
  u8g2.setFont(u8g2_font_4x6_tf);
  if (vst == V_REC) { char b[16]; snprintf(b, sizeof b, "%d s", max(0, MAX_S - (int)(len / RATE))); uiFooter("A: done   B: cancel", b); }
  else uiFooter("Whisper is listening", "B: cancel");
  u8g2.sendBuffer();
  return 0;
}
#endif
