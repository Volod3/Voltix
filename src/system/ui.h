// Voltix — бібліотека інтерфейсу
// ──────────────────────────────────────────────────────────────────────────────
// Анімації рахуються від реального часу кадру, тож однаково виглядають і на 30,
// і на 100 к/с. Віджети малюють у буфер u8g2, sendBuffer() викликає екран.
#pragma once
#include <Arduino.h>
#include "../config.h"

// Файли: LittleFS дозволяє назви до 64 байтів (українська літера — два), шлях — тека + назва
#define FS_NAME 65
#define FS_PATH 160

// ── Спільний доступ до інтерфейсу ────────────────────────────────────────────
// Ultra: веб-сервер живе у своїй задачі, щоб повільний браузер не зупиняв екран. Головний цикл тримає
// замок весь кадр і відпускає його на час паузи між кадрами; веб бере його лише на саму дію.
#if HAS_PSRAM && !defined(GAMEOS_EMU)
bool uiLock(uint32_t ms = 0xFFFFFFFF);
void uiUnlock();
extern volatile bool uiWanted;      // веб чекає — відпустити замок хоч на мить
#else
inline bool uiLock(uint32_t = 0) { return true; }
inline void uiUnlock() {}
static const bool uiWanted = false;
#endif
struct UiGuard { UiGuard() { uiLock(); } ~UiGuard() { uiUnlock(); } };

// ── Час кадру і анімації ─────────────────────────────────────────────────────
void  jankMark(const char* what);    // усе від попередньої позначки до цієї — робота «what»; nullptr — просто почати відлік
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
#define UI_BASE(rowH) ((rowH) / 2 + ((rowH) < 14 ? 3 : 4))   // базова лінія тексту в рядку висотою rowH

// Текст UTF-8: літери, яких немає в шрифті (і, ї, є, ґ…), малюються запасним шрифтом
int uiDrawUTF8(int x, int y, const char* s);
int uiUTF8Width(const char* s);
int uiGlyphAdv(uint16_t cp);                                     // крок літери в поточному шрифті (з таблиці, миттєво)
// Перенос слів поточним шрифтом без копіювання тексту
const char* uiWrapNext(const char* p, int maxW, const char*& ls, int& len);   // наступний рядок; nullptr — кінець
int  uiWrapCount(const char* s, int maxW, int* firstW = nullptr);             // скільки рядків; ширина першого
int  uiDrawWrapped(int x, int y, int maxW, int lh, const char* s, int y0 = 0, int y1 = 64);   // малює лише видимі рядки
void uiDrawN(int x, int y, const char* s, int len);
void uiQr(const char* data, int x, int y, int maxPx, float reveal = 1);       // QR-код на світлому полі

// ── Базові віджети ───────────────────────────────────────────────────────────
void uiXorBox(int x, int y, int w, int h, int r = 1);             // інверсія ділянки із заокругленими кутами
void uiHeader(const char* title, const uint8_t* icon = nullptr); // назва + рядок стану (значок ігнорується)
void uiBattery(int x, int y, int w, int h);                       // жива батарейка: рідина, блискавка, тривога (w×h разом із полюсом)
void uiXorFill(int x, int y, int size, int fill, uint32_t now);     // плитка заливається знизу вгору
void uiIconLive(int x, int y, const uint8_t* icon16, bool sel);  // значок рядка: вибраний підстрибує, по ньому пробігає відблиск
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
void uiCenterFit(int cx, int y, const char* s, int maxW);        // по центру cx; довгий текст скорочується «..»
void uiTextFit(int x, int y, const char* s, int maxW);           // з «…» якщо не влазить
void uiTextRow(int x, int y, const char* s, int maxW, bool sel);  // рядок списку: у вибраному довгий текст плавно їде туди й назад
int uiPageX(int page, float pos);                                // де малювати сторінку, поки гортання їде; біля цілі стає рівно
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
  bool  two = false;      // пункти з двох рядків (назва й підказка): бульбашка на весь крок
  uint8_t w = 128;        // ширина списку: праворуч від вужчого лишається місце, скажімо, під картинку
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

// ── Меню дій ─────────────────────────────────────────────────────────────────
// Панель справа поверх екрана: намалювати екран → uiMenuRun() → sendBuffer().
struct UiMenuItem { const char* name; const char* value; };
void uiMenuOpen(int sel = 0, const char* title = "Menu");
void uiMenuClose();
void uiMenuCancel();                // прибрати одразу (екран змінився)
bool uiMenuActive();                // відкрите або ще їде назад
int  uiMenuRun(const UiMenuItem* it, int n);   // ≥0 — вибрали пункт (меню лишається), −1 — нічого, −2 — закрили

// Знімок екрана у /shots/<назва>-NNN.vxi (без аргументу кадру — те, що зараз на екрані)
bool uiScreenshot(const char* name, const uint8_t* frame = nullptr);

// ── Екранна клавіатура (keyboard.cpp) ────────────────────────────────────────
// Стрілки — клавіші; A — ввести, утримати A — велика літера; B — стерти, утримати B — скасувати;
// вгору з літер — підказки слів, ще раз вгору — курсор у тексті; клавіша з телефоном — набір з телефона.
enum KbResult : uint8_t { KB_RUNNING, KB_DONE, KB_CANCEL };
enum KbFlags : uint8_t { KB_PLAIN = 0, KB_PASS = 1, KB_SMART = 2 };   // SMART — підказки слів і велика літера на початку речення
void kbOpen(const char* title, char* buf, size_t cap, uint8_t flags = KB_PLAIN);
bool kbShown();                     // клавіатура зараз на екрані
KbResult kbRun();                   // малює і обробляє кнопки, сам шле кадр
bool kbIsActive();                  // для фізичної клавіатури (Bluetooth) і набору з телефона
void kbInputChar(char c);
void kbCtrl(char c);                                     // Ctrl+C / X / V
void kbInputText(const char* utf8);
void kbInputBackspace();
void kbInputEnter();
const char* kbTitle();
const char* kbText();               // "" для паролів
void kbRemoteSet(const char* utf8, bool done);   // текст із телефона замінює весь рядок
void kbRemoteSeen();                // сторінка набору на телефоні відкрита

// ── Сповіщення поверх будь-якого екрана ──────────────────────────────────────
void uiToast(const char* text, const uint8_t* icon = nullptr, uint16_t ms = 1600);
// Важливе (повідомлення, гра докачалась, відповідь ШІ): видно й на заставці — екран світлішає, блимає світлодіод, A відкриває те, про що мова
void uiNotify(const char* text, const uint8_t* icon, uint32_t color, void (*open)() = nullptr, uint16_t ms = 3500);
bool uiLit();                         // на екрані щось, заради чого заставка має світити
bool uiNotifyOpen();                  // екран розбудили кнопкою A: відкрити; false — нема чого
bool ssOn();                          // іде заставка
void ssShow();                        // показати її просто зараз (Settings → Show it now)
void uiOverlay();
void uiOverlayUndo();                      // прибрати лічильник кадрів із буфера, коли кадр уже пішов на екран
inline uint32_t uiStamp() { uint32_t t = millis(); return t ? t : 1; }   // мітка часу, де 0 — «немає»; ніколи не з майбутнього
void uiHogSay(const char* text);     // той самий персонаж з будь-якими словами (після збою)
void uiHogShow(float mA);           // перевернутий персонаж згори: «забагато їси»
bool uiHogActive();
void uiHogDraw();
void uiPauseSkip();
bool uiSlowAt(int i, uint32_t& ms, uint32_t& at, int& mode);   // останні п'ять пауз понад 0,7 с
uint32_t uiSlowest(int* mode = nullptr);   // найдовша пауза між кадрами від запуску, мс
// Плавна інверсія екрана: коло розходиться від (cx, cy)
void uiInvertAnimate(bool on, int cx = 64, int cy = 32);
void uiRevealStart();               // зображення «вмикається» з лінії (вихід із заставки)                   // викликається з VoltixDisplay::sendBuffer()

// ── Модальне підтвердження (блокує до відповіді) ─────────────────────────────
void uiScreenMove(int& was, int now, int home = 0);      // підекран застосунку змінився: глибше — новий їде справа, назад — зліва
bool uiConfirm(const char* title, const char* line1, const char* line2 = nullptr);
void uiMessage(const char* title, const char* line1, const char* line2 = nullptr, uint16_t ms = 1500);

// Зайнятість файлової системи з кешем (usedBytes() повільний — не викликати кожен кадр)
size_t fsUsedCached();
size_t fsTotalCached();
size_t fsFreeCached();
void fsInvalidate();
extern uint32_t fsGen;                                       // зростає після кожного запису: списки перечитуються, лише коли щось змінилось
typedef bool (*FsListCb)(const char* name, bool dir, void* ctx);   // false — досить
void fsList(const char* dir, FsListCb cb, void* ctx = nullptr);     // імена без відкривання файлів: openNextFile() відкриває кожен, це до 25 мс на файл
uint32_t fsSize(const char* path);
