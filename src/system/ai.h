// GameOS — чат зі штучним інтелектом
// ──────────────────────────────────────────────────────────────────────────────
// Асистент «Assistant» працює одразу, без ключа й реєстрації: безкоштовні моделі шлюзу Kilo, запасний — Pollinations.
// З безкоштовним ключем: GPT-OSS і Qwen (один ключ Groq), Gemini (Google), Mistral, GLM (OpenRouter).
// З платним: ChatGPT (OpenAI), Claude, DeepSeek (Pollinations). Ключі: Keys у чаті або файли /ai/<сервіс>.key через веб-меню.
//
// Як влаштовано: запит іде у фоновій задачі, відповідь приходить потоком — слова з'являються, щойно
// ШІ їх написав. Задача складає текст у свій буфер, а в розмову його переносить головний потік
// (aiLoop): раніше обидва писали в ті самі рядки, і чат падав. Історія лежить у PSRAM.
#pragma once
#include <Arduino.h>
#include "../config.h"

enum AiState : uint8_t { AI_IDLE, AI_BUSY, AI_DONE, AI_ERROR };
struct AiMsg { bool me; uint8_t bot; uint32_t t; const char* text; bool tool; };   // t — коли з'явилось (для анімації)

enum AiProv : uint8_t { AP_POLL, AP_OPENROUTER, AP_GROQ, AP_GOOGLE, AP_MISTRAL, AP_FREE, AP_CLAUDE, AP_OPENAI, AP_KILO, AP_COUNT };
struct AiBot { const char* name; const char* by; const uint8_t* logo; const uint8_t* big; AiProv prov; const char* model; bool eyes; };   // eyes — розуміє картинки; logo 16×16, big 32×32

#if HAS_PSRAM
#define AI_CHATS 8          // розмов
#define AI_MSGS 40          // повідомлень у кожній
#define AI_TEXT 14000       // байтів у відповіді
#else
#define AI_CHATS 4
#define AI_MSGS 14
#define AI_TEXT 1000
#endif

int aiBotCount();
const AiBot& aiBot(int i);
const char* aiProvName(AiProv p);
const char* aiProvKeyHint(AiProv p);   // де взяти безкоштовний ключ
bool aiNeedsKey(AiProv p);
bool aiPaid(AiProv p);                 // сервіс працює лише з грошима на рахунку
bool aiHasKey(AiProv p);               // є ключ або він не потрібен (швидко — з кешу)
void aiSetKey(AiProv p, const char* key);
String aiGetKey(AiProv p);

void aiAsk(const char* text);          // додає повідомлення і надсилає розмову поточному асистенту
// Файли до наступного запитання (до чотирьох): картинки, відео .vxv, звук, текст, програми. У розмові вони лишаються рядками «[pic /шлях]» і «[file /шлях]»
#define AI_ATT 4
const char* aiAttach(const char* path);    // nullptr — додано, інакше причина, чому ні
int aiAttCount(); const char* aiAttached(int i); void aiAttClear();
char aiFileKind(const char* path);     // 'p' — картинка, 'v' — відео, 's' — звук, 'd' — PDF, 'f' — текст, 0 — ШІ таке не прочитає
bool aiAtt(const char*& text, char& kind, char* path, size_t n);       // наступний додаток на початку повідомлення; text переходить за нього
void aiWarm();                         // клавіатура відкрилась: з'єднатись із сервісом заздалегідь
// Що саме зараз робиться і скільки секунд минуло від запитання: «думає» й «не може з'єднатись» мають виглядати по-різному
enum AiPhase : uint8_t { PH_LINK, PH_SEND, PH_THINK, PH_WRITE, PH_PAUSE, PH_HEAR, PH_DONE };
AiPhase aiPhase(); int aiSecs(); int aiSentPct();
// Продовжити розмову самому: результат команди чи перевірки програми йде до ШІ як повідомлення приставки
bool aiContinue(const char* result, const uint8_t* shots = nullptr);   // shots — два кадри 128×64 (2 КБ) або nullptr
const char* aiTrace();                 // коди й тривалість спроб останнього запиту
int  aiWaitAll();                      // скільки було від початку
int  aiWaitLeft();                     // скільки секунд безкоштовний сервіс просить зачекати
int  aiWho();                          // хто відповідає (номер): Assistant вибирає сам, а коли в когось ліміт — питання йде іншому
bool aiSees();                         // поточний асистент розуміє картинки
void aiRetry();                        // ще раз спитати про останнє повідомлення
void aiCancel();                       // зупинити відповідь; написане лишається
AiState aiState();
const char* aiLive();                  // текст, що пишеться просто зараз ("" — ще думає)
void aiClean(char* s);                 // прибрати розмітку Markdown (на місці)
const char* aiError();
int aiCount();
AiMsg aiMsg(int i);
void aiClear();

// Помічник: ШІ може прислати програму або команди. Нічого не відбувається саме — екран чату питає дозволу
const char* aiPendingApp();            // текст програми .vap або nullptr
const char* aiPendingAppName();
const char* aiPendingAppPath();        // куди писати: файл програми, яку правили, або новий
void aiAppInstalled();                 // записано: далі розмова йде про цей файл
const char* aiEditError();             // правка не лягла на код або відповідь обірвалась (або "")
void aiEditDone();
char aiPendingArt(const char** name, const char** body);   // 'D' — малюнок (код Lua), 'M' — мелодія (RTTTL), 0 — немає
void aiPendingArtDone();
bool aiPendingAppNew();                // програма щойно надійшла (питання скидає прапорець)
void aiPendingAppDone();
void aiReoffer();                      // знову запропонувати чернетку
bool aiPendingCmd(char* out, size_t n);    // наступна команда з останньої відповіді; false — більше немає
void aiNote(const char* text);         // дописати результат у розмову від імені приставки
bool aiAskFix(const char* path, const char* error);    // «програма впала — виправ»: разом із її кодом

// Кілька розмов: кожна має свою історію й свого асистента; перемикання неможливе, поки ШІ відповідає
int  aiChatCurrent();
bool aiChatSwitch(int i);              // false — ШІ зараз відповідає
int  aiChatMsgCount(int i);
const char* aiChatPreview(int i);      // перше запитання розмови (або "")
int  aiChatBot(int i);                 // асистент розмови

// Голос → текст (Whisper, ключ Groq): звук WAV у PSRAM, пам'ять звільняє сама функція, коли повернула true
bool aiHear(uint8_t* wav, size_t n, bool ukrainian);
AiState aiHearState();
void aiHearCancel();
const char* aiHeard();                 // почутий текст або причина помилки
