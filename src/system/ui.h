// Voltix — бібліотека інтерфейсу
// ──────────────────────────────────────────────────────────────────────────────
// Анімації рахуються від реального часу кадру, тож однаково виглядають і на 30,
// і на 100 к/с. Віджети малюють у буфер u8g2, sendBuffer() викликає екран.
#pragma once
#include <Arduino.h>

// ── Час кадру і анімації ─────────────────────────────────────────────────────
void  uiFrameBegin();               // на початку loop(): рахує dt
float uiDt();                       // секунди з попереднього кадру (≤0.1)
float animK(float k);               // коефіцієнт згладжування k@30к/с → під поточний dt
void  animTo(float& v, float target, float k);       // експоненційно до цілі
void  springTo(float& v, float& vel, float target, float stiff = 260, float damp = 22);
float easeOutCubic(float t);
float easeOutBack(float t);
float easeInOutQuad(float t);
void  frameLimiter(bool gamePace = false);
// Крок ігрової логіки з урахуванням «Game speed» — не залежить від к/с екрана
uint32_t gameTickMs(uint32_t baseMs);

// ── Кнопки: натискання, повтор, утримання ────────────────────────────────────
// Стан оновлюється в uiFrameBegin(). press — фронт; repeat — фронт + автоповтор.
bool keyPressed(uint8_t pin);       // щойно натиснута
bool keyRepeat(uint8_t pin);        // натиснута або автоповтор при утриманні
bool keyReleased(uint8_t pin);      // щойно відпущена
bool keyDown(uint8_t pin);          // утримується
uint32_t keyHeldMs(uint8_t pin);    // скільки утримується
bool keyTapped(uint8_t pin, uint32_t maxMs = 350); // відпущена після короткого натискання
void keyConsume(uint8_t pin);       // «з'їсти» поточне натискання (до відпускання)
void keyConsumeAll();
bool keyIsConsumed(uint8_t pin);
// Віддалені кнопки (веб-пульт): down=true — натиснута; ms>0 — сама відпуститься
void keyRemote(uint8_t pin, bool down, uint16_t ms = 0);
bool keyRawDown(uint8_t pin);       // фізична або віддалена кнопка натиснута    // для старого коду: натискання вже «з'їдене» новим екраном

// ── Шрифт системи ────────────────────────────────────────────────────────────
// Один основний шрифт (латиниця + кирилиця) для заголовків, списків і сповіщень.
#define UI_FONT u8g2_font_haxrcorp4089_t_cyrillic
#define UI_BASE(rowH) ((rowH) / 2 + 4)    // базова лінія тексту в рядку висотою rowH

// Текст UTF-8: літери, яких немає в шрифті (і, ї, є, ґ…), малюються запасним шрифтом
int uiDrawUTF8(int x, int y, const char* s);
int uiUTF8Width(const char* s);

// ── Базові віджети ───────────────────────────────────────────────────────────
void uiHeader(const char* title, const uint8_t* icon = nullptr); // назва + рядок стану (значок ігнорується)
int  uiStatus(int right);                                        // BT, Wi-Fi, 75%, батарея; повертає лівий край
void uiFooter(const char* left, const char* right = nullptr);
void uiButton(int x, int y, int w, int h, const char* label, bool focused, bool pressed = false);    // підказки знизу
void uiToggle(int x, int y, bool on, float& knob);               // перемикач 17×9 (knob<0 — без анімації)
void uiRowToggle(int y, int rowH, bool on, float& knob);         // перемикач, вирівняний праворуч у рядку
int  uiRowValue(int y, int rowH, const char* v, int right = 120); // значення праворуч; повертає його лівий край
void uiRowName(int y, int rowH, const char* name, int right, int x = 4); // назва, обрізана до right
void uiSlider(int x, int y, int w, float frac);                  // лінія + ручка
void uiBar(int x, int y, int w, int h, float frac, bool rounded = true);
void uiScrollbar(int x, int y, int h, int first, int visible, int total);
void uiSignal(int x, int y, int rssi);                           // 4 стовпчики
void uiSpinner(int cx, int cy, int r);                           // крутилка
void uiCenterStr(int y, const char* s);
void uiTextFit(int x, int y, const char* s, int maxW);           // з «…» якщо не влазить
void uiIcon(int x, int y, const uint8_t* icon16);                // 16×16 XBM

// ── Анімований список ────────────────────────────────────────────────────────
struct UiList {
  int   idx = 0;          // вибраний
  int   count = 0;
  float cur = 0, vel = 0; // плавна позиція курсора
  float scroll = 0;       // плавна прокрутка (у пунктах)
  int   rowH = 12;
  int   top = 13;         // y першого рядка
  int   visible = 4;
  bool  wrap = true;
  float hold = 0;         // 0..1 — смуга утримання під вибраним пунктом
  uint32_t t0 = 0;        // коли список з'явився (для анімації появи рядків)
};
// Обробляє ↑/↓ (з автоповтором). Повертає true, якщо індекс змінився.
bool uiListInput(UiList& l);
// Малює список; drawItem(i, y, selected) малює вміст рядка (текст уже інверсний для вибраного).
void uiListDraw(UiList& l, void (*drawItem)(int i, int y, bool sel, void* ctx), void* ctx = nullptr);

// ── Утримання кнопки для підтвердження ───────────────────────────────────────
// Повертає 0..1 прогрес; true в fired, коли дотримали до кінця (один раз).
// Поки кнопку тримають, знизу виїжджає панель з прогресом («Hold B: Exit»).
float uiHold(uint8_t pin, uint32_t ms, bool& fired);
void  uiHoldShow(float progress, const char* label);  // показати панель на цей кадр

// ── Екранна клавіатура ───────────────────────────────────────────────────────
enum KbResult : uint8_t { KB_RUNNING, KB_DONE, KB_CANCEL };
void kbOpen(const char* title, char* buf, size_t cap, bool password = false);
KbResult kbRun();                   // малює і обробляє кнопки, сам шле кадр
bool kbIsActive();                  // для фізичної клавіатури (Bluetooth)
void kbInputChar(char c);
void kbInputBackspace();
void kbInputEnter();

// ── Сповіщення поверх будь-якого екрана ──────────────────────────────────────
void uiToast(const char* text, const uint8_t* icon = nullptr, uint16_t ms = 1600);
void uiOverlay();
// Плавна інверсія екрана: коло розходиться від (cx, cy)
void uiInvertAnimate(bool on, int cx = 64, int cy = 32);
void uiRevealStart();               // зображення «вмикається» з лінії (вихід із заставки)                   // викликається з VoltixDisplay::sendBuffer()

// ── Модальне підтвердження (блокує до відповіді) ─────────────────────────────
bool uiConfirm(const char* title, const char* line1, const char* line2 = nullptr);
void uiMessage(const char* title, const char* line1, const char* line2 = nullptr, uint16_t ms = 1500);

// Зайнятість файлової системи з кешем (usedBytes() повільний — не викликати кожен кадр)
size_t fsUsedCached();
size_t fsFreeCached();
void fsInvalidate();
