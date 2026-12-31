// Voltix — звукова система
// ──────────────────────────────────────────────────────────────────────────────
// Звук грає у фоновій задачі FreeRTOS, тому інтерфейс і ігри не чекають на нього.
//
// Виходи (Налаштування → Звук → Вихід):
//   BUZZER — пасивний п'єзо-буззер (меандр через LEDC) на buzPin;
//   AUX    — лінійний вихід на одному піні: I2S у режимі PDM (1-бітний потік).
//            Між піном і гніздом потрібен RC-фільтр: 1 кОм послідовно + 10 нФ на GND
//            (зріз ~16 кГц), далі 10 мкФ послідовно (прибрати постійну складову).
//   BOTH   — обидва одночасно (AUX грає й WAV-файли, буззер — тільки тони).
//
// Формати:
//   • тон / пауза (audioTone, audioRest) — для системних звуків;
//   • RTTTL-мелодії ("name:d=4,o=5,b=120:c,e,g") — теми і рингтони;
//   • WAV PCM 8/16 біт, моно/стерео, до 44.1 кГц — тільки на AUX.
//
// Теми звуків: /themes/<назва>.thm — рядки `подія=RTTTL`, див. audioLoadTheme().
#pragma once
#include <Arduino.h>
#include "board.h"
#include "../config.h"

enum AudioOut : uint8_t { AUDIO_OUT_BUZZER = 0, AUDIO_OUT_AUX = 1, AUDIO_OUT_BOTH = 2 };

// Системні події, для яких тема задає звук
enum SoundEvent : uint8_t {
  SND_NAV = 0,    // переміщення курсора
  SND_SELECT,     // вибір
  SND_BACK,       // назад
  SND_ERROR,      // помилка
  SND_SUCCESS,    // успіх (збережено, підключено)
  SND_BOOT,       // старт системи
  SND_NOTIFY,     // сповіщення
  SND_ALARM,      // будильник / таймер
  SND_TOGGLE_ON,  // перемикач увімкнено
  SND_TOGGLE_OFF, // перемикач вимкнено
  SND_KEY,        // клавіша клавіатури
  SND_SHUTTER,    // знімок / копія
  SND_EVENT_COUNT
};

void audioBegin();                       // запускає фонову задачу
void audioSetVolume(uint8_t vol);        // 0..5 (0 = тиша)
uint8_t audioVolume();
void audioSetOutput(AudioOut out);
AudioOut audioOutput();
void audioSetPins(uint8_t buzzerPin, uint8_t auxPin);

// Черга: кожен виклик додає ноту; повертається одразу
void audioTone(uint16_t freqHz, uint16_t ms, uint8_t loud = 255);      // loud — гучність ноти відносно загальної (луна, наростання)
void audioRest(uint16_t ms);
uint16_t audioAsked();                                                // лічильник нот
void audioStop();                        // очищає чергу і глушить звук
bool audioBusy();                        // щось грає або чекає в черзі

// Мелодії
bool audioPlayRtttl(const char* rtttl);  // false — помилка; короткі звуки (до ~120 нот), довгі грає програвач у viewers.cpp
int  audioParseRtttl(const char* s, void (*note)(uint16_t f, uint16_t ms, void* u), void* u);   // ноти по одній
void audioEvent(SoundEvent ev);          // звук події з поточної теми

// Теми
bool audioLoadTheme(const char* name);   // "default" — вбудована
const char* audioThemeName();
int  audioListThemes(char names[][24], int max);

// WAV (тільки AUX/BOTH)
bool audioPlayWav(const char* path);
bool audioPlayWavAt(const char* path, uint32_t startMs, uint32_t base = 0);   // з позиції (мс)
bool audioWavPlaying();
uint32_t audioWavPosMs();
uint32_t audioWavLenMs();

// Слухач у браузері (телефон, а з нього — навушники): див. audio.cpp і /ws у web.cpp
enum { EAR_BLOCK = 512, EAR_MAX = 12 + EAR_BLOCK / 2 + 8 };      // відліків у пакеті; найбільше, що видає audioEarTake()
bool audioEar();                         // хтось слухає: буззер і AUX мовчать, а WAV грає і без AUX
bool audioWavOk();                       // WAV є куди грати
void audioEarSet(bool on);
void audioEarLag(int ms);                // за скільки звук доходить до вуха
void audioEarStart(uint32_t& note, uint32_t& pack);
size_t audioEarTake(uint32_t& note, uint32_t& pack, uint8_t* out);
void audioChip(uint8_t pin);             // пін звуку справжньої гри Arduboy; 0 — гри немає

// Для візуалізаторів: пік останнього блоку (0..255) і нота, що звучить зараз
uint8_t audioLevel();
uint16_t audioCurrentFreq();
void audioWavStop();
void audioReclaimPins();
void audioLend(uint8_t pin, bool on);        // інструмент бере пін собі / повертає; якщо це пін буззера — звук мовчить
bool audioPinLent();
bool audioLentAny();          // хоч один пін EXP зараз в інструмента
void audioBootHum(float k);  // вступ: гул, що плавно росте (0…1); <0 — замовкнути
void audioBootHit();         // удар і розсип іскор
void audioBootLogo();        // фінал, коли зібралась назва
int  audioQueued();          // нот у черзі (щоб не накопичувати звук навігації)   // після старих інструментів, що самі чіпали LEDC буззера

// Музика у фоні (Ultra). Поки вона грає, клацання меню мовчать, а будь-який інший звук її перебиває: музика чекає тиші й веде далі.
#if HAS_PSRAM
extern bool audioMine;                       // true — ці ноти від самої музики
void audioMusic(bool on);
void audioOther();                           // прозвучало щось не з музики
bool audioForeign();                         // чужий звук іще триває або щойно був
bool audioMusicOn();                         // музика грає просто зараз
#endif

// Тривала нота без автозупинки (для ігор, де звук триває кадр) — 0 = тиша
void audioHold(uint16_t freqHz, bool pluck = false);
