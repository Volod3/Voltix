// GameOS — мікрофон на EXP1 і голосовий набір (лише Ultra: звук чекає відправки у PSRAM)
// Клавіатура → рядок тексту → утримати A → Dictate. Мова → текст робить Whisper (ключ Groq із чату).
#pragma once
#include <Arduino.h>
#include "../config.h"

bool micPresent();                       // модуль тримає на виході ~1.25 В, а порожній пін притягнутий до нуля
bool micStart();                         // 8 кГц, 8 біт; звук збирається у кільцевий буфер (recorder_app.cpp)
int  micRead(uint8_t* b, int n);         // забрати накопичене
void micStop();
void wavHead(uint8_t h[44], uint32_t dataBytes);

#if HAS_PSRAM
void voiceOpen(bool ukrainian);
bool voiceActive();
int  voiceRun(char* out, size_t cap);    // один кадр: 0 — триває, 1 — текст готовий, -1 — скасовано
#endif
