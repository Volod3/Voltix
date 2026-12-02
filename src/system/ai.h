// GameOS — чат зі штучним інтелектом (безкоштовні сервіси)
// ──────────────────────────────────────────────────────────────────────────────
// Pollinations — без реєстрації і ключа; OpenRouter і Groq — безкоштовний ключ
// (вводиться в налаштуваннях чату або файлом /ai_key.txt через веб-меню).
// Запит іде у фоновій задачі: інтерфейс не зависає, поки ШІ «думає».
#pragma once
#include <Arduino.h>

enum AiState : uint8_t { AI_IDLE, AI_BUSY, AI_DONE, AI_ERROR };
struct AiMsg { bool me; String text; };

void aiAsk(const char* text);          // додає повідомлення і надсилає всю розмову
AiState aiState();
const char* aiError();
int aiCount();                         // повідомлень у розмові
const AiMsg& aiMsg(int i);
void aiClear();
const char* aiProviderName(int p);
int aiModelCount(int p);
const char* aiModelName(int p, int i);
