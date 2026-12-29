// GameOS — чат зі штучним інтелектом (безкоштовні сервіси)
// ──────────────────────────────────────────────────────────────────────────────
// Асистенти: ChatGPT, Mistral і DeepSeek — без ключа (через Pollinations);
// Gemini (Google), Llama (Groq), Qwen (OpenRouter) — з безкоштовним ключем.
// Ключі: налаштування чату → Keys, або файли /ai/google.key, /ai/groq.key,
// /ai/openrouter.key, /ai/mistral.key (зручно залити через веб-меню).
// Запит іде у фоновій задачі: інтерфейс не зависає, поки ШІ «думає».
#pragma once
#include <Arduino.h>

enum AiState : uint8_t { AI_IDLE, AI_BUSY, AI_DONE, AI_ERROR };
struct AiMsg { bool me; String text; uint32_t t; uint8_t bot; };   // t — коли з'явилось (для анімації)

enum AiProv : uint8_t { AP_POLL, AP_OPENROUTER, AP_GROQ, AP_GOOGLE, AP_MISTRAL, AP_COUNT };
struct AiBot { const char* name; const char* by; const uint8_t* logo; AiProv prov; const char* model; };

int aiBotCount();
const AiBot& aiBot(int i);
const char* aiProvName(AiProv p);
const char* aiProvKeyHint(AiProv p);   // де взяти безкоштовний ключ
bool aiHasKey(AiProv p);
void aiSetKey(AiProv p, const char* key);
String aiGetKey(AiProv p);

void aiAsk(const char* text);          // додає повідомлення і надсилає розмову поточному асистенту
AiState aiState();
const char* aiError();
int aiCount();
const AiMsg& aiMsg(int i);
void aiClear();

// Кілька розмов: кожна має свою історію й свого асистента; перемикання неможливе, поки ШІ відповідає
#define AI_CHATS 4
int  aiChatCurrent();
bool aiChatSwitch(int i);              // false — ШІ зараз відповідає
int  aiChatMsgCount(int i);
const char* aiChatPreview(int i);      // останнє повідомлення розмови (або "")
int  aiChatBot(int i);                 // асистент розмови
