// GameOS — чат зі ШІ
// ──────────────────────────────────────────────────────────────────────────────
// Чат:     A — написати, ↑/↓ — гортати, → — меню (нова розмова, асистент, довжина відповіді…), B — назад.
//          Відповідь з'являється слово за словом; поки ШІ пише, A або B його зупиняє.
//          У порожній розмові — готові запитання: вибрати стрілками й натиснути A.
// Асистент: карусель логотипів; ←/→ — гортати, A — вибрати, ↓ — ключі.
// Файли:   меню → «Add a file»: картинки, відео, звук, тексти, програми — до чотирьох одразу. Картинки бачать Gemini, Qwen, Mistral, ChatGPT і Claude, текст читають усі.
//          Те саме з програми Files: меню файла → «Ask AI».
// Програми: ШІ пише → приставка сама запускає код на кілька секунд із «руками» замість гравця → помилка й знімки йдуть назад до ШІ.
// Ключі:   Google / Groq / OpenRouter / Mistral / Pollinations, свій сервіс і модель.
#include "../voltix.h"
#include "../system/ai.h"
#include "../system/net.h"
#include "../system/board.h"
#include "../system/clip.h"
#include "../system/ai_limit.h"
#include "../system/vap.h"

enum Scr : uint8_t { CHAT, PICK, KEYS, CHATS, PICS };
static Scr scr = CHAT;
static bool typing = false, editing = false, withClip = false;
static char input[400];
static char textBuf[120]; static int editWhat = -1;
static float scrollY = 0, scrollTarget = 0; static bool stick = true;
static int lastCount = -1;
static UiList keysL, chatsL, ideaL;
static int pickIdx = 0; static float pickPos = 0, pickVel = 0; static uint32_t pickT = 0;
static float shownN = 0;                                 // скільки байтів відповіді вже «надруковано»
static bool reveal = false;

static void ask(const char* title) { input[0] = 0; aiWarm(); kbOpen(title, input, sizeof input, KB_SMART); typing = true; }      // доки людина пише, з'єднання вже готується
static void go(Scr s, int dir) { scr = s; keyConsumeAll(); u8g2.startTransition(dir); audioEvent(dir > 0 ? SND_SELECT : SND_BACK); }

// ═══════════════════════════ Чат ════════════════════════════════════════════
// ── Математика у відповідях ШІ ────────────────────────────────────────────────
// ШІ просять писати формули простим LaTeX: \frac{a}{b}, x^{2}, x_{1}, \sqrt{x}. Тут вони
// малюються по-справжньому: дріб — чисельник над рискою над знаменником, степінь і індекс —
// дрібним шрифтом вище/нижче, корінь — з «дашком». Усе інше — звичайний текст з переносом слів.
enum AK : uint8_t { A_TXT, A_FRAC, A_SQRT, A_SUP, A_SUB, A_NL };
struct Atom { uint8_t k; bool sp; char a[22], b[22]; int16_t w; };
#define MAXATOM 160
#define FONT_FR u8g2_font_5x7_tf
#define FONT_SM u8g2_font_4x6_tf

static bool isMath(const char* s) { const char* d = strchr(s, '$'); while (d && d[1] == ' ' && (d == s || d[-1] == '\n')) d = strchr(d + 1, '$'); return strchr(s, '\\') || strchr(s, '^') || d || strstr(s, "_{"); }

static const char* mathSym(const char* n, int len) {
  struct S { const char* n; const char* r; };
  static const S T[] = {{"cdot", "*"}, {"times", "x"}, {"div", ":"}, {"pi", "pi"}, {"le", "<="}, {"leq", "<="}, {"ge", ">="}, {"geq", ">="},
    {"neq", "!="}, {"ne", "!="}, {"approx", "~"}, {"infty", "inf"}, {"pm", "+-"}, {"to", "->"}, {"rightarrow", "->"}, {"Rightarrow", "=>"},
    {"alpha", "a"}, {"beta", "b"}, {"gamma", "g"}, {"delta", "d"}, {"Delta", "D"}, {"theta", "th"}, {"lambda", "l"}, {"mu", "u"}, {"sigma", "s"},
    {"omega", "w"}, {"sum", "S"}, {"degree", "o"}, {"circ", "o"}, {"ldots", "..."}, {"dots", "..."}, {"in", "in"}};
  for (auto& t : T) if ((int)strlen(t.n) == len && !strncmp(t.n, n, len)) return t.r;
  return nullptr;
}

// Група: {…} або один символ/команда. Повертає false, якщо нічого нема.
static bool mGroup(const char*& p, const char*& gs, const char*& ge) {
  while (*p == ' ') p++;
  if (!*p) return false;
  if (*p == '{') {
    int d = 0; const char* q = p;
    for (; *q; q++) { if (*q == '{') d++; else if (*q == '}' && --d == 0) break; }
    gs = p + 1; ge = q; p = *q ? q + 1 : q; return true;
  }
  gs = p;
  if (*p == '\\') { p++; while (isalpha((uint8_t)*p)) p++; }
  else if (((uint8_t)*p & 0xC0) == 0xC0) { p++; while (((uint8_t)*p & 0xC0) == 0x80) p++; }
  else if (*p == '-' && isalnum((uint8_t)p[1])) { p++; while (isalnum((uint8_t)*p)) p++; }
  else if (isalnum((uint8_t)*p)) { while (isalnum((uint8_t)*p)) p++; }   // «x^10» у звичайному тексті = x^10
  else p++;
  ge = p; return true;
}

// Група → звичайний текст (вкладені дроби й корені стають (a)/(b) і sqrt(x))
static void mFlat(const char* s, const char* e, char* out, int cap) {
  int n = 0;
  auto put = [&](const char* t, int l) { for (int i = 0; i < l && n < cap - 1; i++) out[n++] = t[i]; };
  while (s < e) {
    if (*s == '\\') {
      const char* q = s + 1; while (q < e && isalpha((uint8_t)*q)) q++;
      int len = q - (s + 1);
      if (len == 0) { if (q < e) { if (*q != ' ' && *q != ',' && *q != ';' && *q != '!') put(q, 1); q++; } s = q; continue; }
      if ((len == 4 && !strncmp(s + 1, "frac", 4)) || (len == 5 && !strncmp(s + 1, "dfrac", 5))) {
        const char *a, *b, *c, *d; const char* r = q;
        if (mGroup(r, a, b) && mGroup(r, c, d)) { char t1[22], t2[22]; mFlat(a, b, t1, 22); mFlat(c, d, t2, 22); put("(", 1); put(t1, strlen(t1)); put(")/(", 3); put(t2, strlen(t2)); put(")", 1); }
        s = r; continue;
      }
      if (len == 4 && !strncmp(s + 1, "sqrt", 4)) {
        const char *a, *b; const char* r = q;
        if (mGroup(r, a, b)) { char t1[22]; mFlat(a, b, t1, 22); put("sqrt(", 5); put(t1, strlen(t1)); put(")", 1); }
        s = r; continue;
      }
      const char* sy = mathSym(s + 1, len);
      if (sy) put(sy, strlen(sy));
      else if (!(len == 4 && (!strncmp(s + 1, "left", 4)))) { if (!(len == 5 && !strncmp(s + 1, "right", 5))) put(s + 1, len); }
      s = q; continue;
    }
    if (*s == '{' || *s == '}' || *s == '$') { s++; continue; }
    put(s, 1); s++;
  }
  out[n] = 0;
}

static int mParse(const char* s, Atom* at) {
  int n = 0; const char* p = s; bool sp = false; Atom* cur = nullptr;
  auto mk = [&](uint8_t k) -> Atom* { if (n >= MAXATOM) return nullptr; Atom* a = &at[n++]; a->k = k; a->sp = sp; a->a[0] = a->b[0] = 0; a->w = 0; sp = false; return a; };
  auto addTxt = [&](const char* t, int l) {
    if (!cur || (int)strlen(cur->a) + l > 21) { cur = mk(A_TXT); if (!cur) return; }
    strncat(cur->a, t, l);
  };
  while (*p) {
    char c = *p;
    if (c == ' ') { cur = nullptr; sp = true; p++; continue; }
    if (c == '\n') { cur = nullptr; mk(A_NL); sp = false; p++; continue; }
    if ((c == '$' && !(p[1] == ' ' && (p == s || p[-1] == '\n'))) || c == '{' || c == '}') { p++; continue; }
    if (c == '^' || c == '_') {
      p++; const char *a, *b;
      if (mGroup(p, a, b)) { bool keep = sp; sp = false; Atom* t = mk(c == '^' ? A_SUP : A_SUB); sp = keep; if (t) mFlat(a, b, t->a, 22); }
      cur = nullptr; continue;
    }
    if (c == '\\') {
      const char* q = p + 1; while (isalpha((uint8_t)*q)) q++;
      int len = q - (p + 1);
      if (len == 0) {
        char d = p[1];
        if (d == '\\') { cur = nullptr; mk(A_NL); p += 2; continue; }
        if (d == '(' || d == ')' || d == '[' || d == ']' || d == ',' || d == ';' || d == '!' || d == 0) { p += d ? 2 : 1; continue; }
        if (d == ' ') { cur = nullptr; sp = true; p += 2; continue; }
        addTxt(p + 1, 1); p += 2; continue;
      }
      if ((len == 4 && !strncmp(p + 1, "frac", 4)) || (len == 5 && !strncmp(p + 1, "dfrac", 5)) || (len == 5 && !strncmp(p + 1, "tfrac", 5))) {
        const char *a, *b, *c2, *d; const char* r = q;
        if (mGroup(r, a, b) && mGroup(r, c2, d)) { cur = nullptr; Atom* t = mk(A_FRAC); if (t) { mFlat(a, b, t->a, 22); mFlat(c2, d, t->b, 22); } }
        p = r; cur = nullptr; continue;
      }
      if (len == 4 && !strncmp(p + 1, "sqrt", 4)) {
        const char* r = q; if (*r == '[') { while (*r && *r != ']') r++; if (*r) r++; }
        const char *a, *b;
        if (mGroup(r, a, b)) { cur = nullptr; Atom* t = mk(A_SQRT); if (t) mFlat(a, b, t->a, 22); }
        p = r; cur = nullptr; continue;
      }
      if ((len == 4 && !strncmp(p + 1, "left", 4)) || (len == 5 && !strncmp(p + 1, "right", 5)) || (len == 4 && !strncmp(p + 1, "quad", 4)) || len == 3 && !strncmp(p + 1, "big", 3)) { p = q; if (len == 4 && p[-1] == 'd') sp = true; continue; }
      if ((len == 4 && !strncmp(p + 1, "text", 4)) || (len == 6 && !strncmp(p + 1, "mathrm", 6)) || (len == 6 && !strncmp(p + 1, "mathbf", 6))) {
        const char *a, *b; const char* r = q;
        if (mGroup(r, a, b)) { char t1[22]; mFlat(a, b, t1, 22); addTxt(t1, strlen(t1)); }
        p = r; continue;
      }
      const char* sy = mathSym(p + 1, len);
      if (sy) addTxt(sy, strlen(sy)); else addTxt(p + 1, min(len, 20));
      p = q; continue;
    }
    // звичайний символ (UTF-8 цілком)
    int l = 1; if (((uint8_t)c & 0xC0) == 0xC0) while (((uint8_t)p[l] & 0xC0) == 0x80) l++;
    addTxt(p, l); p += l;
  }
  return n;
}


static Atom* atoms = nullptr;                            // робоча пам'ять формул; у PSRAM лишається на весь сеанс чату
static void atomsFree() { free(atoms); atoms = nullptr; }

// Один абзац із формулами. draw=false — лише виміряти. Повертає висоту в пікселях.
static int mathLayout(const char* text, int maxW, int bx, int by, bool draw, int* outLines, int* outW1) {
  if (!atoms) atoms = (Atom*)bigAlloc(sizeof(Atom) * MAXATOM);
  Atom* at = atoms; if (!at) return 0;
  int n = mParse(text, at);
  u8g2.setFont(UI_FONT);
  int spw = max(3, uiGlyphAdv(' '));
  for (int i = 0; i < n; i++) {
    Atom& a = at[i];
    switch (a.k) {
      case A_TXT: u8g2.setFont(UI_FONT); a.w = uiUTF8Width(a.a); break;
      case A_FRAC: u8g2.setFont(FONT_FR); a.w = max(uiUTF8Width(a.a), uiUTF8Width(a.b)) + 3; break;
      case A_SQRT: u8g2.setFont(UI_FONT); a.w = uiUTF8Width(a.a) + 7; break;
      default: u8g2.setFont(FONT_SM); a.w = uiUTF8Width(a.a) + 1; break;
    }
  }
  int total = 0, lines = 0, w1 = 0, i = 0;
  while (i < n || lines == 0) {
    int x = 0, asc = 9, desc = 1, j = i;
    while (j < n) {
      Atom& a = at[j];
      if (a.k == A_NL) { j++; break; }
      int need = (x && a.sp ? spw : 0) + a.w;
      if (x && x + need > maxW) break;
      x += need;
      if (a.k == A_FRAC) { asc = max(asc, 13); desc = max(desc, 6); }
      else if (a.k == A_SQRT) asc = max(asc, 11);
      else if (a.k == A_SUP) asc = max(asc, 10);
      else if (a.k == A_SUB) desc = max(desc, 3);
      j++;
    }
    if (j == i) j = i + 1;                                // захист від зациклення
    int yb = by + total + asc;
    if (draw && yb - asc < 64 && yb + desc > 12) {
      int cx = bx; bool first = true;
      for (int k = i; k < j && k < n; k++) {
        Atom& a = at[k];
        if (a.k == A_NL) break;
        if (!first && a.sp) cx += spw;
        first = false;
        switch (a.k) {
          case A_TXT: u8g2.setFont(UI_FONT); uiDrawUTF8(cx, yb, a.a); break;
          case A_FRAC: {
            u8g2.setFont(FONT_FR);
            int wn = uiUTF8Width(a.a), wd = uiUTF8Width(a.b);
            uiDrawUTF8(cx + (a.w - wn) / 2, yb - 6, a.a);
            u8g2.drawHLine(cx, yb - 4, a.w - 1);
            uiDrawUTF8(cx + (a.w - wd) / 2, yb + 5, a.b);
            break; }
          case A_SQRT:
            u8g2.setFont(UI_FONT);
            u8g2.drawLine(cx, yb - 4, cx + 1, yb - 1); u8g2.drawLine(cx + 1, yb - 1, cx + 3, yb - 9);
            u8g2.drawHLine(cx + 3, yb - 9, a.w - 3);
            uiDrawUTF8(cx + 5, yb, a.a);
            break;
          case A_SUP: u8g2.setFont(FONT_SM); uiDrawUTF8(cx, yb - 4, a.a); break;
          case A_SUB: u8g2.setFont(FONT_SM); uiDrawUTF8(cx, yb + 3, a.a); break;
        }
        cx += a.w;
      }
      u8g2.setFont(UI_FONT);
    }
    if (lines == 0) w1 = x;
    total += asc + desc; lines++; i = j;
    if (lines >= 40) break;
  }
  if (outLines) *outLines = lines;
  if (outW1) *outW1 = w1;
  return total;
}

// Текст повідомлення: абзаци з формулами — через mathLayout, решта — звичайний перенос слів.
// Малює лише видиме; повертає висоту. endX/endY — де закінчився останній рядок (для курсора друку).
static const int LH = 10, BW = 104, TEXTW = BW - 8;
static int block(const char* t, int x, int y, bool draw, int* lines, int* w1, int* endX = nullptr, int* endY = nullptr) {
  int h = 0, ln = 0; static char par[420];
  u8g2.setFont(UI_FONT);
  if (w1) *w1 = 0;
  for (const char* p = t; *p;) {
    const char* e = strchr(p, '\n'); size_t n = e ? e - p : strlen(p);
    if (!n) { h += 4; p++; continue; }                    // порожній рядок — невеликий проміжок
    bool math = false;
    if (n < sizeof par) { memcpy(par, p, n); par[n] = 0; math = isMath(par); }
    if (math) {
      int l = 0, w = 0, ph = mathLayout(par, TEXTW, x, y + h, draw, &l, &w);
      if (!ln && w1) *w1 = w;
      h += ph; ln += l; if (endX) { *endX = x + min(w, TEXTW); *endY = y + h - 1; }
    } else {
      const char* ls; int len; const char* q = p;
      while (q && q < p + n && (q = uiWrapNext(q, TEXTW, ls, len))) {
        int yb = y + h + 9;
        if (!ln && w1) { char b[130]; int k = min(len, 129); memcpy(b, ls, k); b[k] = 0; *w1 = uiUTF8Width(b); }
        if (draw && yb > 12 && yb - 9 < 64) uiDrawN(x, yb, ls, len);
        if (endX) { int w = 0; char b[130]; int k = min(len, 129); memcpy(b, ls, k); b[k] = 0; w = uiUTF8Width(b); *endX = x + w; *endY = yb; }
        h += LH; ln++;
      }
    }
    p += n; if (*p == '\n') p++;
  }
  if (!ln) { ln = 1; h = max(h, LH); }
  if (lines) *lines = ln;
  return h;
}
// Службові повідомлення для ШІ людині показуємо коротко
static const char* bare(const char* t) { char k, f[FS_PATH]; while (aiAtt(t, k, f, sizeof f)) {} return t; }      // саме запитання, без доданих файлів
static const char* view(const AiMsg& m) {
  if (m.me) if (const char* c = strstr(m.text, "\n[words from the sound]\n")) { static char b[440]; const char* q = bare(m.text); const char* w = c + 24; int n = 0; for (const char* p = w; *p; p++) n += *p == ' '; snprintf(b, sizeof b, "%.*s\n+ %d words heard", (int)min((long)(c - q), 400L), q, n + 1); return b; }
  if (m.me) if (const char* c = strstr(m.text, "\n[copied text]\n")) { static char b[440]; const int k = min((int)(c - m.text), 400); snprintf(b, sizeof b, "%.*s\n+ copied, %u b", k, m.text, (unsigned)strlen(c + 15)); return b; }
  if (!m.tool) return m.me ? bare(m.text) : m.text;
  if (!strncmp(m.text, "The console tested it", 21)) return "Test passed. Now checking how it looks.";
  if (!strncmp(m.text, "There was no code", 17)) return "No code came. Asking again.";
  if (!strncmp(m.text, "EDIT FAILED", 11)) return "Rewriting the app with the change.";
  if (!strncmp(m.text, "CUT OFF", 7)) return "Long app. Writing the rest.";
  if (!strncmp(m.text, "LOOKS WRONG: ", 13)) return "It works, but looks wrong. Fixing.";
  if (!strncmp(m.text, "TEST FAILED: ", 13) || !strncmp(m.text, "DRAW FAILED: ", 13)) { static char b[200]; const char* e = strchr(m.text, '\n'); snprintf(b, sizeof b, "Test failed: %.*s", min(140, (int)(e ? e - m.text - 13 : strlen(m.text) - 13)), m.text + 13); return b; }
  return m.text;
}
// Поки ШІ пише програму, замість стіни коду — лічильник рядків
static const char* liveView(const char* s) {
  const char* a = strstr(s, "```"); if (!a) a = strstr(s, "--[["); const char* ed = strstr(s, "<<<"); if (ed && (!a || ed < a)) a = ed; if (!a) return s;
  const char* e = strncmp(a, "```", 3) ? nullptr : strstr(a + 3, "```"); int lines = 0; for (const char* p = a; *p && p != e; p++) lines += *p == '\n';
  static char b[420]; int k = min(300, (int)(a - s)); while (k && (s[k] & 0xC0) == 0x80) k--;
  snprintf(b, sizeof b, "%.*s%s: %d lines%s", k, s, ed ? "Changing the code" : !strncmp(a, "```draw", 7) ? "Drawing" : !strncmp(a, "```music", 8) ? "Composing" : "Writing the app", lines, e ? ", done" : ""); return b;
}

struct MInfo { const char* p; uint32_t t; int16_t h, lines, w1, chips; };
static MInfo miC[AI_MSGS];
static const MInfo& msgInfo(int i, const AiMsg& m) {      // розкладка з кешем: тексти готових повідомлень не змінюються
  MInfo& c = miC[i % AI_MSGS];
  if (c.p != m.text || c.t != m.t || !c.h) { int l, w; c.h = block(view(m), 0, 0, false, &l, &w); c.lines = l; c.w1 = w; c.p = m.text; c.t = m.t; c.chips = 0; if (m.me) { const char* q = m.text; char k, f[FS_PATH]; while (aiAtt(q, k, f, sizeof f)) c.chips += 12; } }
  return c;
}
// Додані файли — рядком «значок і назва» над бульбашкою із запитанням
static void chips(const char* t, int y) {
  char k, f[FS_PATH]; u8g2.setFont(u8g2_font_5x7_tf);
  for (; aiAtt(t, k, f, sizeof f); y += 12) {
    if (y < 1 || y > 63) continue; const char* nm = strrchr(f, '/') + 1; u8g2.setFont(u8g2_font_4x6_t_cyrillic); const int w = min(BW, uiUTF8Width(nm) + 17), x = 125 - w; u8g2.drawRFrame(x, y, w, 11, 3);
    const int ix = x + 4, iy = y + 2;
    if (k == 'p' || k == 'v') { u8g2.drawFrame(ix, iy, 8, 7); u8g2.drawPixel(ix + 2, iy + 2); u8g2.drawLine(ix + 1, iy + 5, ix + 4, iy + 3); u8g2.drawLine(ix + 4, iy + 3, ix + 6, iy + 5); }
    else if (k == 's') { static const uint8_t H[] = {3, 5, 7, 4, 6}; for (int i = 0; i < 4; i++) u8g2.drawVLine(ix + i * 2, iy + (7 - H[i]) / 2, H[i]); }
    else { u8g2.drawFrame(ix, iy, 6, 7); u8g2.drawHLine(ix + 2, iy + 2, 2); u8g2.drawHLine(ix + 2, iy + 4, 2); }
    uiTextFit(x + 14, y + 8, nm, w - 17);
  }
  u8g2.setFont(UI_FONT);
}

// Відповідь «друкується» з рівною швидкістю, навіть якщо з мережі приходить ривками
static char* part = nullptr;
static const char* typed(const char* full) {
  if (!part) part = (char*)bigAlloc(AI_TEXT + 8);
  if (!part) return full;
  size_t n = strlen(full);
  float back = n - shownN;
  shownN = min((float)n, shownN + uiDt() * max(45.0f, back * 2.2f));
  size_t k = (size_t)shownN; while (k && k < n && (full[k] & 0xC0) == 0x80) k--;
  memcpy(part, full, k); part[k] = 0; aiClean(part);
  return part;
}

// ── Порожня розмова: логотип і готові запитання ──────────────────────────────
static const char* const IDEAS[] = {
  "Написати...", "Зроби гру", "Розумніший ШІ", "Намалюй щось", "Склади мелодію", "Стан приставки", "Розкажи жарт", "Цікавий факт", "Загадай загадку", "Що подивитись?", "Порада на сьогодні",
  "Ідея для ESP32", "Вигадай історію", "Навчи мене чогось", "Say it in English"};
static const char* const IDEA_ASK[] = {
  "", "Придумай і напиши маленьку цікаву гру для цієї приставки", "", "Намалюй щось гарне на весь екран", "Склади веселу мелодію для бузера, нот на 40", "Перевір диск, пам'ять і батарею приставки", "Розкажи один короткий смішний жарт", "Розкажи один дивовижний факт, про який мало хто знає", "Загадай мені загадку, а відповідь скажеш потім",
  "Порадь один фільм і один серіал на вечір, коротко чому", "Дай одну корисну пораду на сьогодні", "Придумай цікавий проєкт на ESP32 для вихідних: що зробити і з чого",
  "Вигадай дуже коротку пригодницьку історію", "Навчи мене чогось корисного за одну хвилину", "Give me one useful English phrase with a translation to Ukrainian"};
static const int IDEAS_N = sizeof IDEAS / sizeof IDEAS[0];

static void bigLogo(const AiBot& b, int x, int y) {
  u8g2.drawXBM(x, y, 32, 32, b.big);
  if (b.big == LOGO_BOT && millis() % 3400 < 140) {       // робот кліпає
    u8g2.setDrawColor(0); u8g2.drawBox(x + 8, y + 10, 6, 7); u8g2.drawBox(x + 18, y + 10, 6, 7);
    u8g2.setDrawColor(1); u8g2.drawHLine(x + 9, y + 14, 4); u8g2.drawHLine(x + 19, y + 14, 4);
  }
}

static void drawIdeas() {
  const AiBot& bot = aiBot(vs.aiBot);
  float t = millis() / 1000.0f;
  bigLogo(bot, 5, 17 + (int)roundf(sinf(t * 2.2f) * 2));
  u8g2.drawHLine(14 - (int)roundf(sinf(t * 2.2f)), 55, 14 + 2 * (int)roundf(sinf(t * 2.2f)));     // тінь під логотипом
  // список праворуч: вибраний рядок — у рамці, сусідні ледь зсунуті
  UiList& l = ideaL; l.count = IDEAS_N;
  uiListInput(l);
  springTo(l.cur, l.vel, (float)l.idx, 260, 28);
  u8g2.setClipWindow(43, 12, 128, 64);
  u8g2.setFont(UI_FONT);
  for (int i = 0; i < IDEAS_N; i++) {
    float d = i - l.cur; int y = 32 + (int)roundf(d * 14);
    if (y < 4 || y > 52) continue;                    // рядок, що не вміщається цілком, не показуємо
    int x = 50 + (int)roundf(min(3.0f, fabsf(d)) * 2);
    uiTextFit(x, y + 9, IDEAS[i], 126 - x);
  }
  u8g2.setMaxClipWindow();
  int w = min(82, uiUTF8Width(IDEAS[l.idx]) + 9);
  static float fw = 60, fv = 0; springTo(fw, fv, (float)w, 300, 26);
  u8g2.drawRFrame(45, 32, (int)fw, 13, 4);
}

// ── Кадр розмови ─────────────────────────────────────────────────────────────
static int contentH = 0, answerTop = 0, readMsg = -1;       // readMsg — відповідь, яку зараз читають: її й копіює меню
static void drawChat() {
  const AiBot& bot = aiBot(vs.aiBot);
  uint32_t now = millis();
  bool busy = aiState() == AI_BUSY;
  if (!aiCount() && !busy) { drawIdeas(); return; }
  u8g2.setClipWindow(0, 12, 128, 64);
  int y0 = 14 - (int)roundf(scrollY), y = y0, n = aiCount(); readMsg = -1;
  for (int i = 0; i < n; i++) {
    AiMsg m = aiMsg(i);
    bool typingNow = reveal && !busy && i == n - 1 && !m.me;
    int h, w, ex = 0, ey = 0, ch = 0; const char* txt = view(m);
    if (typingNow) { txt = typed(m.text); if (shownN >= strlen(m.text)) reveal = false; int l, w1; h = block(txt, 0, 0, false, &l, &w1) + 4; w = l == 1 ? min(BW, w1 + 9) : BW; }
    else { const MInfo& mf = msgInfo(i, m); h = mf.h + 4; w = mf.lines == 1 ? min((int)BW, mf.w1 + 9) : BW; ch = mf.chips; }
    if (!m.me) answerTop = y - y0;
    if (!m.me && !m.tool && (readMsg < 0 || y < 44)) readMsg = i;
    if (y + h + ch > 12 && y < 64) {
      float a = easeOutCubic(min(1.0f, (now - m.t) / 260.0f));       // нове виїжджає збоку
      int x = m.me ? 125 - w : 1;
      if (a >= 1.0f || x + w + (int)((1 - a) * 30) <= 128 || m.me) {
        if (m.me) { int up = (int)roundf((1 - a) * 12); y += up; if (ch) chips(m.text, y); y += ch; up += ch; u8g2.drawRBox(x, y, w, h, 4); u8g2.setDrawColor(0); block(txt, x + 4, y + 1, true, nullptr, nullptr); u8g2.setDrawColor(1); y -= up; }
        else {
          if (m.tool) { for (int yy = max(12, y); yy < min(64, y + h); yy++) if (yy & 1) u8g2.drawPixel(x, yy); u8g2.drawVLine(x + 1, max(12, y), max(0, min(64, y + h) - max(12, y))); }      // вивід команди чи перевірки — без рамки, зі смужкою
          else u8g2.drawRFrame(x, y, w, h, 4);
          block(txt, x + 4, y + 1, true, nullptr, nullptr, &ex, &ey);
          if (typingNow && ey > 12) u8g2.drawBox(ex + 2, ey - 7, 3, 7);
        }
      }
    }
    y += h + ch + 4;
    if (i == n - 1 && !m.me && !m.tool && !busy && !typingNow) {      // хто відповів і скільки ще можна питати
      char lt[40], c[64]; if (aiLimText(m.bot, lt, sizeof lt)) { snprintf(c, sizeof c, "%s: %s", aiBot(m.bot).name, lt); u8g2.setFont(u8g2_font_4x6_tf); if (y + 3 > 17 && y < 64) uiTextFit(4, y + 3, c, 120); y += 8; }
    }
  }
  if (busy) {
    const char* txt = typed(liveView(aiLive()));
    answerTop = y - y0;
    if (txt[0]) {
      int l, w1, ex = 0, ey = 0, h = block(txt, 0, 0, false, &l, &w1) + 4, w = l == 1 ? min(BW, w1 + 14) : BW;
      if (y < 64) { u8g2.drawRFrame(1, y, w, h, 4); block(txt, 5, y + 1, true, nullptr, nullptr, &ex, &ey); if (ey > 12) u8g2.drawBox(min(ex + 2, 1 + BW - 4), ey - 7, 3, 7); }
      y += h + 4;
    } else {                                              // думає: логотип «дихає», поруч — що саме зараз робиться і скільки вже триває
      if (y < 64) {
        static const char* const DO[] = {"Connecting", "Sending", "Thinking", "Writing", "Waiting", "Listening", "Writing"};
        const int w = aiWaitLeft(), sec = aiSecs(), pct = aiSentPct(); const AiPhase ph = aiPhase(); const AiBot& who = aiBot(aiWho()); char b[28], c[12];
        u8g2.drawRFrame(1, y, 118, 20, 6); u8g2.drawXBM(6, y + 2 + (int)roundf(sinf(now / 260.0f)), 16, 16, who.logo);
        if (w) snprintf(b, sizeof b, "%s", who.prov == AP_FREE ? "Free AI: pause" : "Minute limit"); else strlcpy(b, DO[ph], sizeof b); u8g2.setFont(u8g2_font_5x7_tf); u8g2.drawStr(25, y + 9, b); int x = 26 + u8g2.getStrWidth(b);
        if (!w) for (int k = 0; k < 3; k++) u8g2.drawPixel(x + 1 + k * 3, y + 8 - (int)roundf(max(0.0f, sinf(now / 170.0f - k * 0.9f)) * 3));
        if (w || sec > 1) { snprintf(c, sizeof c, "%d s", w ? w : sec); u8g2.setFont(u8g2_font_4x6_tf); u8g2.drawStr(114 - u8g2.getStrWidth(c), y + 9, c); }
        if (w || (ph == PH_SEND && pct && pct < 100)) { u8g2.drawFrame(25, y + 12, 88, 4); u8g2.drawBox(25, y + 12, max(1, 88 * (w ? aiWaitAll() - w : pct) / max(1, w ? aiWaitAll() : 100)), 4); }      // пауза, яку просить сервіс, або великий файл у дорозі
        else { const float p = fmodf(now / 1400.0f, 2.0f), q = easeInOutQuad(p > 1 ? 2 - p : p); const int z = 25 + (int)(q * 72); for (int k = 25; k < 113; k += 4) u8g2.drawPixel(k, y + 14); u8g2.drawBox(z, y + 13, 16, 3); }
      }
      y += 24;
    }
  }
  contentH = y - y0;
  u8g2.setMaxClipWindow();
  if (contentH > 50) {                                    // тонка смужка справа: де ми в розмові
    int bh = max(6, 50 * 50 / contentH), by = 13 + (int)((50 - bh) * constrain(scrollY / max(1, contentH - 50), 0.0f, 1.0f));
    u8g2.drawVLine(127, by, bh);
  }
  if (aiState() == AI_ERROR) {                            // помилка з дією, яка її виправляє
    static uint32_t et = 0; static float ey = 0; if (!et || now - et > 500) ey = 0; et = now; animTo(ey, 1, 0.3f);
    int yy = 64 - (int)roundf(ey * 24);
    u8g2.setDrawColor(0); u8g2.drawBox(0, yy - 1, 128, 25); u8g2.setDrawColor(1);
    u8g2.drawRFrame(0, yy, 128, 26, 5);
    u8g2.setFont(UI_FONT); uiTextFit(6, yy + 10, aiError(), 116);
    u8g2.setFont(u8g2_font_4x6_tf);
    u8g2.drawStr(6, yy + 19, strstr(aiError(), "ey") ? "A: enter the key" : strstr(aiError(), "Wi-Fi") ? "A: open Wi-Fi" : strstr(aiError(), "Bluetooth") ? "A: turn it off and go on" : "A: try again");
  }
}

// ═══════════════════════════ Вибір асистента ════════════════════════════════
static void drawPick() {
  springTo(pickPos, pickVel, (float)pickIdx, 220, 24);
  int n = aiBotCount();
  uiHeader("Assistants");
  for (int i = 0; i < n; i++) {
    float off = i - pickPos;
    if (fabsf(off) > 1.7f) continue;
    if (fabsf(off) < 0.5f) {
      int cx = 64 + (int)roundf(off * 44);
      bigLogo(aiBot(i), cx - 16, 15 + (int)roundf(sinf(millis() / 420.0f)));
      if (i == vs.aiBot) { u8g2.setDrawColor(0); u8g2.drawDisc(cx + 21, 18, 5); u8g2.setDrawColor(1); u8g2.drawDisc(cx + 21, 18, 4); u8g2.setDrawColor(0); u8g2.drawLine(cx + 19, 18, cx + 20, 19); u8g2.drawLine(cx + 20, 19, cx + 23, 16); u8g2.setDrawColor(1); }   // поточний — галочка
    } else {
      int cx = 64 + (int)roundf(off * 44), cy = 31;
      if (cx >= 8 && cx <= 119) u8g2.drawXBM(cx - 8, cy - 8, 16, 16, aiBot(i).logo);
    }
  }
  if (pickIdx > 0) { u8g2.drawLine(1, 31, 4, 28); u8g2.drawLine(1, 31, 4, 34); }
  if (pickIdx < n - 1) { u8g2.drawLine(126, 31, 123, 28); u8g2.drawLine(126, 31, 123, 34); }
  const AiBot& b = aiBot(pickIdx);
  float lt = easeOutCubic(min(1.0f, (millis() - pickT) / 220.0f));
  u8g2.setClipWindow(0, 48, 128, 64);
  u8g2.setFont(UI_FONT);
  uiCenterStr(56 + (int)roundf((1 - lt) * 8), b.name);
  u8g2.setMaxClipWindow();
  u8g2.setFont(u8g2_font_4x6_tf);
  bool ok = aiHasKey(b.prov); char s[40];
  char lm[40]; if (ok && pickIdx && aiLimText(pickIdx, lm, sizeof lm)) strlcpy(s, lm, sizeof s); else if (ok) strlcpy(s, aiNeedsKey(b.prov) ? "key saved, ready" : b.by, sizeof s); else snprintf(s, sizeof s, aiPaid(b.prov) ? "needs a paid %s key" : "needs a free %s key", aiProvName(b.prov));
  uiCenterStr(63, s);
}

static void runPick() {
  int n = aiBotCount();
  if (keyRepeat(BTN_RIGHT) && pickIdx < n - 1) { pickIdx++; pickT = millis(); audioEvent(SND_NAV); }
  if (keyRepeat(BTN_LEFT) && pickIdx > 0) { pickIdx--; pickT = millis(); audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) {
    const AiBot& b = aiBot(pickIdx);
    vs.aiBot = pickIdx; settingsSave();
    if (!aiHasKey(b.prov) || (!b.model[0] && !vs.aiModel[0])) { keysL = UiList(); go(KEYS, 1); return; }
    char t[32]; snprintf(t, sizeof t, "%s selected", b.name); uiToast(t);
    go(CHAT, -1); return;
  }
  if (keyPressed(BTN_DOWN)) { keysL = UiList(); go(KEYS, 1); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_UP)) { go(CHAT, -1); return; }
  u8g2.clearBuffer(); u8g2.setFontMode(1);
  drawPick();
  u8g2.sendBuffer();
}

// ═══════════════════════════ Ключі й налаштування ═══════════════════════════
#define NK 7
static const AiProv KEY_P[NK] = {AP_GROQ, AP_GOOGLE, AP_MISTRAL, AP_POLL, AP_OPENROUTER, AP_CLAUDE, AP_OPENAI};
static const char* const KEY_FOR[NK] = {"GPT-OSS, Qwen, voice: free", "Gemini: free", "Mistral: free", "DeepSeek: paid", "GLM: free", "Claude: paid, writes best code", "ChatGPT: paid, real GPT"};
static int botOf(AiProv p) { for (int i = 0; i < aiBotCount(); i++) if (aiBot(i).prov == p && aiBot(i).model[0]) return i; return 0; }
static void keysItem(int i, int y, bool, void*) {
  const char* name; const char* v; char b[24];
  if (i < NK) {
    name = aiProvName(KEY_P[i]);
    if (aiHasKey(KEY_P[i])) { aiLimShort(botOf(KEY_P[i]), b, sizeof b); v = b; } else v = "add key";
  } else if (i == NK) { name = "Service"; v = aiProvName((AiProv)vs.aiProvider); }
  else { name = "Model"; v = vs.aiModel[0] ? vs.aiModel : "not set"; }
  int right = uiRowValue(y, 12, v, 119) - 4;
  uiRowName(y, 12, name, right);
}

// Як дістати ключ: QR сторінки сервісу, далі QR веб-меню, куди його вставити з телефона. Набирати 40 знаків хрестовиною ніхто не захоче
static const char* const KEY_URL[NK] = {"https://console.groq.com/keys", "https://aistudio.google.com/apikey", "https://console.mistral.ai", "https://enter.pollinations.ai", "https://openrouter.ai/keys", "https://platform.claude.com", "https://platform.openai.com/api-keys"};
static int howTo = -1, howPage = 0; static float howA = 0; void uiQr(const char* data, int x0, int y0, int maxPx, float reveal); int uiQrSize(const char* data, int maxPx);
static void openHow(int k) { howTo = k; howPage = 0; howA = 0; u8g2.startTransition(1); }
static void useBotOf(AiProv p) { for (int i = 0; i < aiBotCount(); i++) if (aiBot(i).prov == p && aiBot(i).model[0]) { vs.aiBot = i; settingsSave(); char t[32]; snprintf(t, sizeof t, "%s is ready", aiBot(i).name); uiToast(t, ICON_CHAT, 2200); audioEvent(SND_TOGGLE_ON); return; } }
static bool runHow() {                                   // true — набрати ключ просто тут
  if (keyPressed(BTN_RIGHT) && !howPage) { howPage = 1; howA = 0; audioEvent(SND_NAV); u8g2.startTransition(1); }
  if (keyPressed(BTN_LEFT) && howPage) { howPage = 0; howA = 0; audioEvent(SND_NAV); u8g2.startTransition(-1); }
  if (keyPressed(BTN_B)) { howTo = -1; audioEvent(SND_BACK); u8g2.startTransition(-1); return false; }
  if (aiHasKey(KEY_P[howTo])) { useBotOf(KEY_P[howTo]); howTo = -1; go(CHAT, -1); return false; }      // ключ щойно вставили у веб-меню
  if (keyPressed(BTN_A)) { audioEvent(SND_SELECT); return true; }
  animTo(howA, 1.0f, 0.15f); const String ip = netState() == NET_CONNECTED ? netIp() : netApOn() ? netApIp() : String(); char url[40]; strlcpy(url, howPage ? (String("http://") + ip).c_str() : KEY_URL[howTo], sizeof url);
  u8g2.clearBuffer(); u8g2.setFontMode(1); const bool none = howPage && !ip.length();
  if (none) { u8g2.setFont(UI_FONT); uiDrawWrapped(2, 26, 58, 11, "Turn on Wi-Fi first", 0, 60); } else { const int q = uiQrSize(url, 64); uiQr(url, (64 - q) / 2, (64 - q) / 2, 64, howA); }
  u8g2.setFont(UI_FONT); uiTextFit(68, 10, aiProvName(KEY_P[howTo]), 60); u8g2.setFont(u8g2_font_4x6_tf);
  const char* const T[2][3] = {{"1. scan it", "2. create key", "3. copy it"}, {"4. scan it", "5. AI page", "6. paste key"}};
  for (int i = 0; i < 3; i++) u8g2.drawStr(68, 21 + i * 8, T[howPage][i]);
  u8g2.drawStr(68, 46, aiPaid(KEY_P[howTo]) ? "paid service" : "it is free"); u8g2.drawStr(68, 55, "A: type here"); u8g2.drawStr(68, 63, howPage ? "< back" : "> next"); u8g2.sendBuffer(); return false;
}

static void runKeys() {
  if (editing) {
    KbResult r = kbRun();
    if (r == KB_DONE) {
      if (editWhat < NK) { char* s = textBuf; while (*s == ' ') s++; int n = strlen(s); while (n && s[n - 1] == ' ') s[--n] = 0; aiSetKey(KEY_P[editWhat], s); if (n) useBotOf(KEY_P[editWhat]); else uiToast("Key removed"); }
      else { strlcpy(vs.aiModel, textBuf, sizeof vs.aiModel); settingsSave(); uiToast("Saved"); }
    }
    if (r != KB_RUNNING) editing = false;
    return;
  }
  bool typeIt = false; if (howTo >= 0) { keysL.idx = howTo; typeIt = runHow(); if (!typeIt) return; howTo = -1; }
  keysL.count = NK + 2; keysL.top = 13; keysL.rowH = 12; keysL.visible = 3;
  if (!typeIt) uiListInput(keysL);
  int i = keysL.idx;
  bool a = typeIt || keyPressed(BTN_A) || keyPressed(BTN_RIGHT);
  if (a && i < NK && !typeIt && !aiHasKey(KEY_P[i])) { audioEvent(SND_SELECT); openHow(i); return; }
  if (i == NK && (a || keyPressed(BTN_LEFT))) { vs.aiProvider = (vs.aiProvider + (keyPressed(BTN_LEFT) ? AP_COUNT - 1 : 1)) % AP_COUNT; settingsSave(); audioEvent(SND_KEY); }
  else if (a && i < NK) { String k = aiGetKey(KEY_P[i]); strlcpy(textBuf, k.c_str(), sizeof textBuf); editWhat = i; char t[24]; snprintf(t, sizeof t, "%s key", aiProvName(KEY_P[i])); kbOpen(t, textBuf, sizeof textBuf); editing = true; return; }
  else if (a) { strlcpy(textBuf, vs.aiModel, sizeof textBuf); editWhat = NK + 1; kbOpen("Model id", textBuf, sizeof vs.aiModel); editing = true; return; }
  if (keyPressed(BTN_B)) { go(PICK, -1); return; }
  u8g2.clearBuffer();
  uiHeader("Keys and limits");
  uiListDraw(keysL, keysItem);
  // внизу — для кого ключ і де його взяти
  u8g2.drawHLine(0, 50, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  if (i < NK) { char t[48]; uiCenterStr(57, KEY_FOR[i]); uiCenterStr(63, aiHasKey(KEY_P[i]) && aiLimText(botOf(KEY_P[i]), t, sizeof t) ? t : aiProvKeyHint(KEY_P[i])); }
  else { uiCenterStr(57, "for the Custom assistant"); uiCenterStr(63, i == NK ? "< > change" : "A: type the model id"); }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Розмови ════════════════════════════════════════
static bool firstFree(int i) { for (int k = 0; k < i; k++) if (!aiChatMsgCount(k)) return false; return true; }
static void chatItem(int i, int y, bool, void*) {
  bool any = aiChatMsgCount(i);
  if (any) u8g2.drawXBM(4, y, 16, 16, aiBot(aiChatBot(i)).logo); else { u8g2.drawRFrame(5, y + 1, 14, 14, 4); u8g2.drawBox(9, y + 7, 6, 2); u8g2.drawBox(11, y + 5, 2, 6); }
  u8g2.setFont(UI_FONT);
  uiTextFit(26, y + (any ? 8 : 11), any ? aiChatPreview(i) : firstFree(i) ? "New chat" : "Empty", 85);
  if (any) { u8g2.setFont(u8g2_font_4x6_tf); char b[36]; int n = aiChatMsgCount(i); snprintf(b, sizeof b, "%s, %d message%s", aiBot(aiChatBot(i)).name, n, n == 1 ? "" : "s"); u8g2.drawStr(26, y + 15, b); }
  if (i == aiChatCurrent()) u8g2.drawDisc(116, y + 8, 2);
}
static void openChat(int i, int dir) { if (aiChatSwitch(i)) { lastCount = -1; stick = true; ideaL = UiList(); shownN = 0; reveal = false; go(CHAT, dir); } else { uiToast("Wait for the answer"); audioEvent(SND_ERROR); } }

static void runChats() {
  chatsL.count = AI_CHATS; chatsL.top = 13; chatsL.rowH = 17; chatsL.visible = 3; chatsL.two = true; chatsL.wrap = true;
  uiListInput(chatsL);
  bool fired = false; float h = uiHold(BTN_A, 800, fired); if (h > 0.25f) uiHoldShow(h, "Hold A: Clear");
  if (fired) {
    int keep = aiChatCurrent();
    if (aiChatSwitch(chatsL.idx)) { aiClear(); aiChatSwitch(keep); uiToast("Chat cleared"); audioEvent(SND_BACK); }
    else uiToast("Wait for the answer");
    keyConsumeAll(); return;
  }
  if (keyTapped(BTN_A, 400)) { openChat(chatsL.idx, 1); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { go(CHAT, -1); return; }
  u8g2.clearBuffer();
  uiHeader("Chats");
  uiListDraw(chatsL, chatItem);
  u8g2.sendBuffer();
}

// ═══════════════════════════ Файли для ШІ ═══════════════════════════════════
#if HAS_PSRAM
struct AiF { char path[FS_PATH]; uint32_t t, n; char k; bool on; }; static AiF* fl = nullptr; static int nFl = 0, tab = 0; static uint8_t* pick = nullptr; static int nPick = 0; static UiList picsL; static int seen = -1; static uint8_t* thumb = nullptr; static char snip[4][24]; static bool thumbOk = false;
static const int FMAX = 160; static const char* const TAB[] = {"All files", "Pictures", "Texts", "Apps", "Sounds"}; static const int TABS = 5;
static int tabOf(const AiF& f) { const char* e = strrchr(f.path, '.'); return f.k == 'p' || f.k == 'v' ? 1 : f.k == 's' ? 4 : e && (!strcasecmp(e, ".vap") || !strcasecmp(e, ".lua")) ? 3 : 2; }
static void tabSet(int t) { tab = t; nPick = 0; for (int i = 0; i < nFl; i++) if (!t || tabOf(fl[i]) == t) pick[nPick++] = i; picsL = UiList(); seen = -1; }
static void dirFiles(const char* dir, int deep) {
  File d = LittleFS.open(dir); if (!d || !d.isDirectory()) return;
  for (File f = d.openNextFile(); f && nFl < FMAX; f = d.openNextFile()) {
    const char* b = strrchr(f.name(), '/'); b = b ? b + 1 : f.name(); if (b[0] == '.' || b[0] == '_') continue; char p[FS_PATH]; snprintf(p, sizeof p, "%s/%s", strcmp(dir, "/") ? dir : "", b);
    if (f.isDirectory()) { static const char* const NO[] = {"/ai", "/arduboy", "/data", "/bios", "/friends", "/sys", "/link"}; bool no = false; for (const char* x : NO) no |= !strcmp(p, x); if (deep && !no) dirFiles(p, deep - 1); continue; }
    static const char* const OWN[] = {"/kb_words.txt", "/ai_key.txt", "/templates.txt"}; bool own = false; for (const char* x : OWN) own |= !strcmp(p, x); if (own) continue;      // службові файли системи
    const char k = aiFileKind(p); if (!k || k == 'd' || !f.size()) continue; if (k == 'f') { const char* e = strrchr(b, '.'); bool ok = false; for (const char* x : {".txt", ".md", ".lua", ".vap", ".csv", ".json", ".log", ".ir", ".rtttl", ".thm", ".ini", ".c", ".h", ".cpp", ".ino", ".py", ".js", ".html", ".xml", ".yml"}) ok |= e && !strcasecmp(e, x); if (!ok) continue; }
    AiF& a = fl[nFl++]; strlcpy(a.path, p, sizeof a.path); a.t = f.getLastWrite(); a.n = f.size(); a.k = k; a.on = false;
  }
}
static void filesFind() {
  if (!fl) fl = (AiF*)bigCalloc(sizeof(AiF) * FMAX); if (!pick) pick = (uint8_t*)bigAlloc(FMAX); nFl = nPick = 0; if (!fl || !pick) return; aiAttClear(); dirFiles("/", 2);
  for (int i = 1; i < nFl; i++) { AiF t = fl[i]; int j = i; while (j && fl[j - 1].t < t.t) { fl[j] = fl[j - 1]; j--; } fl[j] = t; }     // найновіші — зверху
  tabSet(0);
}
static void picItem(int i, int y, bool, void*) {
  const AiF& f = fl[pick[i]]; char b[FS_NAME + 10]; strlcpy(b, strrchr(f.path, '/') + 1, sizeof b); u8g2.setFont(UI_FONT);
  if (f.on) { u8g2.drawLine(3, y + 6, 5, y + 8); u8g2.drawLine(5, y + 8, 9, y + 3); } uiTextFit(f.on ? 12 : 4, y + UI_BASE(13), b, f.on ? 54 : 62);
}
static void look(const AiF& f) {                          // мініатюра картинки або перші рядки тексту
  thumbOk = false; for (auto& l : snip) l[0] = 0; if (!thumb) thumb = (uint8_t*)bigAlloc(1024); if (!thumb) return; File h = LittleFS.open(f.path); if (!h) return; uint8_t b[128]; const char* e = strrchr(f.path, '.');
  if (f.k == 'p' || f.k == 'v') { const bool vid = f.k == 'v'; if (e && !strcasecmp(e, vid ? ".vxv" : ".vxi") && h.read(b, 8) == 8 && b[4] == 128 && b[6] == 64) { if (vid) h.seek(14 + 3); thumbOk = h.read(thumb, 1024) == 1024; } return; }
  if (f.k != 'f') return; const int n = h.read(b, 127); b[max(n, 0)] = 0; int l = 0, k = 0;
  for (const char* p = (const char*)b; *p && l < 4;) { if (*p == '\r') { p++; continue; } if (*p == '\n') { if (k) { l++; k = 0; } p++; continue; } int z = 1; while ((p[z] & 0xC0) == 0x80) z++; if (k + z < (int)sizeof snip[0]) { memcpy(snip[l] + k, p, z); k += z; snip[l][k] = 0; } p += z; }
}
static void runPics() {
  picsL.count = nPick; picsL.top = 13; picsL.rowH = 12; picsL.visible = 4; int marked = 0; for (int i = 0; i < nFl; i++) marked += fl[i].on;
  if (nPick) uiListInput(picsL);
  if (keyPressed(BTN_RIGHT)) { int t = tab; do t = (t + 1) % TABS; while (t && [&] { for (int i = 0; i < nFl; i++) if (tabOf(fl[i]) == t) return false; return true; }()); tabSet(t); u8g2.startTransition(1); audioEvent(SND_NAV); }      // порожні вкладки пропускаємо
  if (keyPressed(BTN_LEFT)) { int t = tab; do t = (t + TABS - 1) % TABS; while (t && [&] { for (int i = 0; i < nFl; i++) if (tabOf(fl[i]) == t) return false; return true; }()); tabSet(t); u8g2.startTransition(-1); audioEvent(SND_NAV); }
  if (keyPressed(BTN_B)) { go(CHAT, -1); return; }
  bool fired = false; const float hold = nPick ? uiHold(BTN_A, 450, fired) : 0; AiF* cur = nPick ? &fl[pick[picsL.idx]] : nullptr;
  if (fired) { if (!cur->on && marked >= AI_ATT) { uiToast("Four files at most"); audioEvent(SND_ERROR); } else { cur->on = !cur->on; audioEvent(cur->on ? SND_TOGGLE_ON : SND_BACK); } keyConsumeAll(); }
  if (cur && keyTapped(BTN_A, 400)) {
    if (!cur->on && marked < AI_ATT) cur->on = true; aiAttClear(); const char* why = nullptr; bool eyes = false; for (int i = 0; i < nFl && !why; i++) if (fl[i].on) { why = aiAttach(fl[i].path); eyes |= fl[i].k == 'p' || fl[i].k == 'v'; }
    if (why) { cur->on = false; aiAttClear(); uiToast(why); audioEvent(SND_ERROR); return; }
    if (eyes && !aiSees()) uiToast("Better with Gemini or Claude", ICON_CHAT, 2200);
    go(CHAT, -1); ask("Ask about it"); return;
  }
  u8g2.clearBuffer(); u8g2.setFontMode(1); char hd[24]; if (marked) snprintf(hd, sizeof hd, marked == 1 ? "%d file added" : "%d files added", marked); else snprintf(hd, sizeof hd, "< %s >", TAB[tab]); uiHeader(hd);
  if (nPick) {
    u8g2.setClipWindow(0, 12, 70, 64); uiListDraw(picsL, picItem); u8g2.setMaxClipWindow(); cur = &fl[pick[picsL.idx]];
    if (seen != pick[picsL.idx]) { seen = pick[picsL.idx]; look(*cur); }
    u8g2.setDrawColor(0); u8g2.drawBox(70, 12, 58, 52); u8g2.setDrawColor(1); u8g2.drawRFrame(72, 15, 56, 32, 3); u8g2.setFont(u8g2_font_4x6_tf);
    if (thumbOk) { for (int y = 0; y < 28; y++) for (int x = 0; x < 52; x++) { int sx = x * 128 / 52, sy = y * 64 / 28; if (thumb[sy * 16 + (sx >> 3)] >> (sx & 7) & 1) u8g2.drawPixel(74 + x, 17 + y); } }
    else if (snip[0][0]) { u8g2.setClipWindow(73, 16, 126, 46); u8g2.setFont(u8g2_font_4x6_t_cyrillic); for (int i = 0; i < 4; i++) uiDrawUTF8(75, 23 + i * 7, snip[i]); u8g2.setMaxClipWindow(); u8g2.setFont(u8g2_font_4x6_tf); }
    else u8g2.drawXBM(92, 23, 16, 16, cur->k == 's' ? ICON_MUSIC : ICON_IMAGE);
    char z[20]; if (cur->n < 1024) snprintf(z, sizeof z, "%u B", (unsigned)cur->n); else snprintf(z, sizeof z, "%u KB", (unsigned)(cur->n + 512) / 1024); u8g2.drawStr(73, 54, z);
    if (hold > 0.3f) u8g2.drawBox(73, 58, (int)(54 * hold), 3); else u8g2.drawStr(73, 62, (millis() / 2200) & 1 ? "hold A: more" : "A: ask AI");
  } else { u8g2.setFont(UI_FONT); uiCenterStr(30, "Nothing here yet"); u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(43, "Send photos, texts and sounds"); uiCenterStr(51, "from the web menu"); }
  u8g2.sendBuffer();
}
#else
static void filesFind() {}
static void runPics() { go(CHAT, -1); }
#endif

// ═══════════════════════════ Меню розмови ═══════════════════════════════════
static bool runMenu() {                                   // true — екран змінився, кадр уже не потрібен
  static const char* const LEN[3] = {"Short", "Medium", "Long"};
  enum { M_WRITE, M_COPY, M_ABOUT, M_PIC, M_NEW, M_CHATS, M_BOT, M_RETRY, M_LEN, M_AGENT, M_KEYS, M_CLEAR, M_N };
  UiMenuItem it[M_N] = {{"Write", ""}, {"Copy answer", ""}, {"Ask on copied", ""}, {"Add a file", ""}, {"New chat", ""}, {"Chats", ""}, {"Bot", aiBot(vs.aiBot).name}, {"Ask again", ""}, {"Answers", LEN[vs.aiStyle % 3]}, {"Can act", HAS_PSRAM ? (vs.aiAgent ? "yes" : "no") : "Ultra"}, {"Keys, limits", ""}, {"Clear chat", ""}};
  switch (uiMenuRun(it, M_N)) {
    case M_WRITE: uiMenuClose(); ask("Message"); return true;
    case M_COPY: { uiMenuClose(); int k = readMsg; if (k < 0 || k >= aiCount() || aiMsg(k).me) for (k = aiCount() - 1; k >= 0 && (aiMsg(k).me || aiMsg(k).tool); k--) {} if (k < 0) { uiToast("No answer yet"); audioEvent(SND_ERROR); break; } clipSetText(aiMsg(k).text); uiToast("Answer copied", ICON_CHECK, 1200); audioEvent(SND_SHUTTER); break; }
    case M_ABOUT: if (!clipText()[0]) { audioEvent(SND_ERROR); uiToast("Nothing is copied yet"); break; } uiMenuClose(); ask("What to do with it?"); withClip = true; return true;
    case M_PIC: uiMenuClose(); if (!HAS_PSRAM) { uiToast("Only on Ultra"); break; } filesFind(); go(PICS, 1); return true;
    case M_NEW: {
      uiMenuClose(); int k = -1;
      for (int i = 0; i < AI_CHATS && k < 0; i++) if (!aiChatMsgCount(i)) k = i;
      if (k < 0) { uiToast("All chats are used"); chatsL = UiList(); go(CHATS, 1); } else openChat(k, 1);
      return true; }
    case M_CHATS: uiMenuClose(); chatsL = UiList(); chatsL.idx = chatsL.cur = aiChatCurrent(); go(CHATS, 1); return true;
    case M_BOT: uiMenuClose(); pickIdx = vs.aiBot; pickPos = pickIdx; pickT = millis(); go(PICK, 1); return true;
    case M_RETRY: uiMenuClose(); shownN = 0; reveal = false; stick = true; aiRetry(); break;
    case M_LEN: vs.aiStyle = (vs.aiStyle + 1) % 3; settingsSave(); break;
    case M_AGENT: if (HAS_PSRAM) { vs.aiAgent = !vs.aiAgent; settingsSave(); } break;
    case M_KEYS: uiMenuClose(); keysL = UiList(); go(KEYS, 1); return true;
    case M_CLEAR: uiMenuClose(); if (aiCount() && uiConfirm("Clear chat?", "All messages here", "will be deleted")) { aiClear(); ideaL = UiList(); scrollY = scrollTarget = 0; uiToast("Chat cleared"); } break;
  }
  return false;
}

// ═══════════════════════════ Помічник: програма й команди ══════════════════
// Програму ставимо лише після «Yes»; команди, що тільки показують, виконуються одразу, решта — теж після «Yes».
#include "../system/shell.h"
#include "../system/pcterm.h"
static bool actionsDue = false; static int rounds = 0; static bool tested = false, looked = false, failed = false, offerLater = false;      // rounds — скільки разів ШІ вже продовжував сам
static const int ROUNDS = 6;
bool luaAppTest(const char* code, char* err, size_t n, uint8_t* shots, char* warn, size_t wn);
static bool fromTerm = false; void aiChatActions() { fromTerm = true; rounds = 0; tested = looked = failed = false; navGo(MODE_AI); }      // програму написано з термінала: далі — чат
// Що пішло не так — разом із самим рядком коду: рахувати рядки моделі не вміють
static void failText(char* m, size_t n, const char* code, const char* e) {
  int k = snprintf(m, n, "TEST FAILED: %s\n", e); const char* p = strstr(e, "line:"); int ln = p ? atoi(p + 5) : 0; const char* s = code; for (int i = 1; s && i < ln; i++) { s = strchr(s, '\n'); if (s) s++; }
  if (ln && s && k < (int)n) { const char* z = strchr(s, '\n'); int l = z ? z - s : strlen(s); if (l > 140) { l = 140; while (l && (s[l] & 0xC0) == 0x80) l--; } k += snprintf(m + k, n - k, "This is that line: %.*s\n", l, s); }
  if (k < (int)n) snprintf(m + k, n - k, "Fix the cause.");
}
#if HAS_PSRAM
int luaRender(const char* code, uint8_t* out, int maxFrames, char* err, size_t en); bool viewerOpen(const char* p); bool viewerRun(); static bool viewing = false; 
static bool goOn(const char* m, const uint8_t* sh = nullptr) { rounds++; shownN = 0; reveal = false; return aiContinue(m, sh); }
// Малюнок: код виконується в «пісочниці» і стає файлом .vxi (або .vxv, якщо це анімація). Мелодія: ноти RTTTL
static bool saveArt(char kind, const char* name, const char* body, char* path, size_t pn, char* e, size_t en) {
  if (kind == 'M') {
    const char* s = body; while (isspace((uint8_t)*s)) s++; static int notes; notes = 0; audioParseRtttl(s, [](uint16_t f, uint16_t, void*) { notes += f > 0; }, nullptr);
    if (notes < 4) { strlcpy(e, "this is not RTTTL: write name:d=8,o=5,b=140:c,d,e,f", en); return false; }
    LittleFS.mkdir("/music"); snprintf(path, pn, "/music/%s.rtttl", name); File f = LittleFS.open(path, "w"); bool ok = f && f.print(s); if (f) f.close(); fsInvalidate(); if (!ok) strlcpy(e, "no space", en); return ok;
  }
  LittleFS.mkdir("/images"); LittleFS.mkdir("/images/.src"); snprintf(path, pn, "/images/.src/%s.lua", name); { File f = LittleFS.open(path, "w"); if (f) { f.print(body); f.close(); } }      // код лишається: «зроби більшим» змінює саме його
  const int MAXF = 24; uint8_t* fb = (uint8_t*)bigAlloc(MAXF * 1024); if (!fb) return false; int n = luaRender(body, fb, MAXF, e, en); if (!n) { free(fb); return false; }
  snprintf(path, pn, "/images/%s.%s", name, n > 1 ? "vxv" : "vxi"); File f = LittleFS.open(path, "w"); bool ok = f;
  if (n > 1) { uint8_t h[14] = {'V', 'X', 'V', '1', 128, 0, 64, 0, 12, 0, (uint8_t)n, 0, 0, 0}; ok = ok && f.write(h, 14) == 14; } else { static const uint8_t h[8] = {'V', 'X', 'I', '1', 128, 0, 64, 0}; ok = ok && f.write(h, 8) == 8; }
  for (int k = 0; ok && k < n; k++) { uint8_t r[1027] = {0, 0, 4}; const uint8_t* s = fb + k * 1024; for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) if (s[(y >> 3) * 128 + x] >> (y & 7) & 1) r[3 + y * 16 + (x >> 3)] |= 1 << (x & 7); const int o = n > 1 ? 0 : 3; ok = f.write(r + o, 1027 - o) == (size_t)(1027 - o); }
  if (f) f.close(); free(fb); fsInvalidate(); if (!ok) strlcpy(e, "no space", en); return ok;
}
// Те, що ШІ робить сам, без людини: дописує обірване, лагодить правку, перевіряє програму. Однаково в чаті й у фоні (quiet).
// 0 — ще працює, 1 — ШІ отримав наступне завдання, 2 — далі потрібна людина (або все готово), 3 — не вийшло
static char am[640]; int luaTestQuiet(const char* code, char* err, size_t n, uint8_t* shots, char* warn, size_t wn);
static int selfWork(bool quiet) {
  char* const m = am; const size_t mn = sizeof am;
  if (offerLater && !aiPendingApp() && !(aiEditError()[0] && rounds < ROUNDS)) { aiReoffer(); aiEditDone(); }      // ШІ відповів «усе гаразд» (або не відповів): пропонуємо перевірене
  else if (aiState() == AI_ERROR) return 3;                // відповіді не було: кнопка «ще раз» продовжить з того самого місця
  if (aiEditError()[0]) {                                 // це не помилка людини, тож і не турбуємо: ШІ сам дописує обірване або надсилає програму цілком
    if (!strncmp(aiEditError(), "your answer was cut off", 23)) strcpy(m, "CUT OFF: your answer stopped in the middle of the code. Continue exactly from the place where it stopped: only the rest of the code, nothing that was already sent, no explanations."); else snprintf(m, mn, "EDIT FAILED: %s", aiEditError());
    aiEditDone(); if (rounds < ROUNDS) { if (goOn(m)) return 1; } else { aiNote("This change did not work out, the app is as it was. Say it in other words or choose another assistant: menu, Bot."); return 3; }
  }
  if (aiPendingAppNew()) tested = failed = false;
  if (failed && !aiPendingApp() && rounds < ROUNDS) { if (goOn("There was no code in your answer. Send the edit blocks that fix the error.")) return 1; }
  const char* code = aiPendingApp(); if (!code || tested) return 2;
  static uint8_t* sh = nullptr; if (!sh) sh = (uint8_t*)bigAlloc(2048); static char e[256], w[128]; bool ok = true; if (!sh) e[0] = w[0] = 0;
  if (sh && quiet) { const int r = luaTestQuiet(code, e, sizeof e, sh, w, sizeof w); if (!r) return 0; ok = r == 1; }      // програма працює кілька секунд у «пісочниці»
  else if (sh) { ok = luaAppTest(code, e, sizeof e, sh, w, sizeof w); keyConsumeAll(); }
  if (!ok && rounds < ROUNDS) { failed = true; failText(m, mn, code, e); if (!quiet) audioEvent(SND_ERROR); if (goOn(m)) return 1; }
  tested = true; failed = !ok;
  if (ok && !looked && rounds < ROUNDS && (w[0] || (sh && aiSees()))) {
    looked = true;
    if (w[0]) snprintf(m, mn, "LOOKS WRONG: the app works, but %s. The screen is 128x64, move or shorten it.", w);
    else strcpy(m, "The console tested it: 16 seconds, no errors. The picture shows two moments of the test. If text overlaps, is cut off or the picture looks wrong, fix it with edit blocks. If all is fine, answer with one short sentence and no code.");
    if (goOn(m, aiSees() ? sh : nullptr)) { offerLater = true; return 1; }
  }
  return 2;
}
static bool runActions() {                                // true — відкрився інший екран
  if (!actionsDue || reveal || aiTermBusy()) return false; actionsDue = false;
  const int sw = selfWork(false); if (sw == 1) return true; if (sw == 3) return false; char* const m = am;
  if (const char* code = aiPendingApp()) {
    offerLater = false;
    if (failed) aiNote("The test still fails, but you can install it and look.");
    static char p[FS_PATH]; strlcpy(p, aiPendingAppPath(), sizeof p); bool was = LittleFS.exists(p);
    if (uiConfirm(was ? "Update app?" : "Install app?", aiPendingAppName(), failed ? "it fails the test!" : was ? "changed and tested by AI" : "written and tested by AI")) {
      LittleFS.mkdir(p[1] == 'g' ? "/games" : "/apps"); LittleFS.mkdir("/apps"); if (was) { char o[FS_PATH]; LittleFS.mkdir("/apps/.old"); snprintf(o, sizeof o, "/apps/.old/%s", strrchr(p, '/') + 1); LittleFS.remove(o); LittleFS.rename(p, o); }      // попередня версія: My apps → утримати A → Undo AI edit
      File f = LittleFS.open(p, "w"); size_t n = strlen(code); bool ok = f && f.write((const uint8_t*)code, n) == n; if (f) f.close(); if (!ok) { LittleFS.remove(p); if (was) { char o[FS_PATH]; snprintf(o, sizeof o, "/apps/.old/%s", strrchr(p, '/') + 1); LittleFS.rename(o, p); } } else if (was) { char o[FS_PATH]; snprintf(o, sizeof o, "/apps/.old/%s", strrchr(p, '/') + 1); vapCoverFrom(o, p); } fsInvalidate(); failed = false;      // не вистачило місця — стара версія лишається на місці
      if (!ok) { aiPendingAppDone(); uiToast("No space for it", ICON_FOLDER); return false; }
      aiAppInstalled(); extern void luaAppOpen(const char*); audioEvent(SND_SUCCESS); luaAppOpen(p); return true;
    }
    aiPendingAppDone(); failed = false;
  }
  const char *an, *ab; if (char k = aiPendingArt(&an, &ab)) {
    static char p[FS_PATH], e[200]; e[0] = 0; bool ok = saveArt(k, an, ab, p, sizeof p, e, sizeof e); if (!ok) { failText(m, sizeof am, ab, e); memcpy(m, "DRAW", 4); }      // «TEST FAILED» → «DRAW FAILED»
    aiPendingArtDone(); keyConsumeAll();
    if (!ok) { audioEvent(SND_ERROR); if (rounds < ROUNDS && goOn(m)) return true; aiNote(e); }
    else if (viewerOpen(p)) { viewing = true; audioEvent(SND_SUCCESS); u8g2.startTransition(1); uiToast(k == 'M' ? "Saved to /music" : "Saved to /images", k == 'M' ? ICON_MUSIC : ICON_IMAGE); return true; }
  }
  char c[120]; String results;
  while (aiPendingCmd(c, sizeof c)) {
    bool sudo = !strncmp(c, "sudo ", 5) || !strncmp(c, "reboot", 6) || !strncmp(c, "poweroff", 8);
    if (!shellSafe(c) && !uiConfirm("Run command?", c)) { aiNote("(cancelled)"); continue; }
    if (sudo) { if (shellNeedPass()) { aiNote("sudo: run it in Terminal, the password is needed"); continue; } shellAuth(""); }
    String r = shellRun(c, SW_AI); shellAct(); if (sudo) shellDeauth(); r.trim();
    String m = String("$ ") + c + (r.length() ? "\n" : "") + r.substring(0, 700);  if (r.length() && !(aiBot(vs.aiBot).prov == AP_FREE)) { if (results.length()) results += "\n"; results += m; } else aiNote(m.c_str());
    if (currentMode != MODE_AI) { if (results.length()) aiNote(results.c_str()); return true; }
  }
  if (results.length()) { if (rounds < ROUNDS) { if (goOn(results.c_str())) return true; } else aiNote(results.c_str()); }       // побачивши вивід, ШІ продовжує сам
  return false;
}
// Людина пішла з чату, а ШІ працює далі: перевіряє, лагодить, допитує — і кличе, коли готово
static bool called = false;
static void backWork() {
  extern bool webBusy(); if (!actionsDue || called || currentMode == MODE_AI || currentMode == MODE_TERMINAL || aiState() == AI_BUSY || aiTermBusy() || webBusy()) return;
  const int r = selfWork(true); if (r < 2) { if (r) actionsDue = false; return; }
  called = true; const char *a, *b; const char k = aiPendingArt(&a, &b); audioEvent(SND_NOTIFY);
  uiNotify(r == 3 ? "AI needs your help" : aiPendingApp() ? "AI: the app is ready" : k == 'M' ? "AI: the melody is ready" : k ? "AI: the picture is ready" : "AI has answered", ICON_CHAT, r == 3 ? 0xFF2000 : 0x8040FF, [] { navGo(MODE_AI); }, 3000);
}
#else
static bool runActions() { return false; }
static void backWork() {}
#endif

// ═══════════════════════════ Вхід ═══════════════════════════════════════════
static void send(const char* t) { shownN = 0; reveal = false; stick = true; rounds = 0; tested = looked = failed = offerLater = false; aiAsk(t);
  if (!(vs.tips & 1) && aiState() == AI_BUSY && !aiNeedsKey(aiBot(max(0, aiWho())).prov)) { vs.tips |= 1; settingsSave(); uiHogSay("This AI is free, so it may keep what you write. No passwords here, ok?"); }      // чесно і лише раз
}
void aiChatSend(const char* t) { if (currentMode != MODE_AI) navGo(MODE_AI); send(t); }                                  // питання з веб-меню
// Відповідь прийшла, коли на екрані вже щось інше: сповіщення, A відкриває чат
void aiNotice() {
  extern bool webBusy(); static AiState was = AI_IDLE; const AiState s = aiState(); if (s == was) { backWork(); return; } const bool done = was == AI_BUSY && s != AI_BUSY; was = s;
#if HAS_PSRAM
  if (done && !webBusy()) { called = false; if (currentMode != MODE_AI && (s != AI_ERROR || offerLater)) { actionsDue = true; return; } }      // далі — backWork()
#endif
  if (done && currentMode != MODE_AI && currentMode != MODE_TERMINAL && !aiTermBusy() && !webBusy()) { audioEvent(SND_NOTIFY); uiNotify(s == AI_ERROR ? "AI could not answer" : "AI has answered", ICON_CHAT, s == AI_ERROR ? 0xFF2000 : 0x8040FF, [] { navGo(MODE_AI); }, 3000); }
}
void appAiRun() {
  if (aiState() == AI_BUSY) { const uint8_t h = millis() >> 4; mood(h, h + 60, 7); }      // думає — кольори біжать по колу
  if (navJustEntered()) { typing = editing = false; actionsDue = actionsDue || fromTerm; fromTerm = false; scr = CHAT; lastCount = -1; stick = true; reveal = false; pickIdx = vs.aiBot; pickPos = pickIdx; ideaL = UiList(); uiMenuClose();
#if HAS_PSRAM
    viewing = false; if (aiAttCount() && aiState() != AI_BUSY) ask("Ask about it");      // Files → Ask AI
    extern const char* aiAboutApp(); extern void aiAboutDone(); if (aiAboutApp()[0]) { aiAboutDone(); if (aiState() != AI_BUSY) { ask("What to change?"); } }      // My apps → Ask AI
#endif
  }
#if HAS_PSRAM
  if (viewing) { if (!viewerRun()) { viewing = false; u8g2.startTransition(-1); } return; }
#endif
  if (scr == PICK) { runPick(); return; }
  if (scr == KEYS) { runKeys(); return; }
  if (scr == CHATS) { runChats(); return; }
  if (scr == PICS) { runPics(); return; }
  if (typing) {
    KbResult r = kbRun();
    if (r == KB_DONE && withClip) { String q(input[0] ? input : "?"); q += "\n[copied text]\n"; q += clipText(); send(q.c_str()); }
    else if (r == KB_DONE && (input[0] || aiAttCount())) send(input); else if (r == KB_CANCEL) aiAttClear();
    if (r != KB_RUNNING) typing = withClip = false;
    return;
  }
  AiState st = aiState();
  bool busy = st == AI_BUSY, menu = uiMenuActive();
  if (!menu) {
    if (busy) {                                           // A — зупинити; B — вийти: відповідь пишеться далі, а коли готово, прийде сповіщення
      if (keyPressed(BTN_A)) { aiCancel(); audioEvent(SND_BACK); keyConsumeAll(); }
      if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); uiToast("AI goes on working", ICON_CHAT); navBack(); return; }
    } else {
      if (keyPressed(BTN_A)) {
        audioEvent(SND_SELECT);
        if (st == AI_ERROR && strstr(aiError(), "ey")) { keysL = UiList(); for (int i = 0; i < NK; i++) if (KEY_P[i] == aiBot(vs.aiBot).prov) keysL.idx = keysL.cur = i; go(KEYS, 1); return; }
        if (st == AI_ERROR && strstr(aiError(), "Wi-Fi")) { navGo(MODE_WIFI); return; }
        if (st == AI_ERROR && strstr(aiError(), "Bluetooth")) { extern void btSetEnabled(bool); extern bool bleStackUp(); btSetEnabled(false); for (int i = 0; i < 100 && bleStackUp(); i++) delay(20); }      // пам'яті світлої приставки на обох не вистачає
        if (st == AI_ERROR) { shownN = 0; stick = true; aiRetry(); return; }
        if (!aiCount() && ideaL.idx == 2) {                    // розумніший ШІ: безкоштовний ключ Gemini, а якщо він уже є — просто ввімкнути
          audioEvent(SND_SELECT); if (aiHasKey(AP_GOOGLE)) { useBotOf(AP_GOOGLE); return; } keysL = UiList(); openHow(1); go(KEYS, 1); return; }
        if (!aiCount() && ideaL.idx) { send(IDEA_ASK[ideaL.idx]); return; }
        ask("Message"); return;
      }
      if (keyPressed(BTN_RIGHT)) uiMenuOpen();
      if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { atomsFree(); audioEvent(SND_BACK); navBack(); return; }
    }
  }
  // прокрутка: нова відповідь тримається знизу, доки її початок не дійде до верху екрана, — тоді можна спокійно читати
  if (busy) sysWake();                                     // доки ШІ пише, заставка не потрібна
  int n = aiCount();
  if (n != lastCount) {
    if (lastCount >= 0 && n > lastCount && n && !aiMsg(n - 1).me) { audioEvent(SND_SUCCESS); reveal = shownN < strlen(aiMsg(n - 1).text); if (!actionsDue) actionsDue = true; }
    else if (lastCount < 0) scrollY = scrollTarget = max(0, contentH - 50);
    lastCount = n; stick = true;
  }
  if (!busy && !menu && runActions()) return;
  float maxS = max(0, contentH - 50);
  if (!menu && (n || busy)) {
    if (keyRepeat(BTN_UP)) { stick = false; scrollTarget = max(0.0f, scrollTarget - 16); }
    if (keyRepeat(BTN_DOWN)) { stick = false; scrollTarget += 16; }
  }
  if (stick) scrollTarget = (busy || reveal || (n && !aiMsg(n - 1).me)) ? min(maxS, (float)max(0, answerTop - 1)) : maxS;
  scrollTarget = constrain(scrollTarget, 0.0f, maxS);
  animTo(scrollY, scrollTarget, 0.3f);

  u8g2.clearBuffer(); u8g2.setFontMode(1);
  uiHeader(busy ? "A: stop" : aiBot(vs.aiBot).name);
  drawChat();
#if !HAS_PSRAM
  atomsFree();
#endif
  if (runMenu()) return;
  u8g2.sendBuffer();
}
