// GameOS — чат зі ШІ
// ──────────────────────────────────────────────────────────────────────────────
// Чат:     A — написати, ↑/↓ — гортати, → — вибрати асистента, B — назад.
// Вибір:   карусель логотипів (ChatGPT, Gemini, DeepSeek, Llama, Mistral, Qwen, Custom);
//          ←/→ — гортати, A — вибрати, ↓ — ключі й налаштування.
// Ключі:   безкоштовні ключі для Google / Groq / OpenRouter / Mistral, свій сервіс і модель.
#include "../voltix.h"
#include "../system/ai.h"

enum Scr : uint8_t { CHAT, PICK, KEYS, CHATS };
static Scr scr = CHAT;
static bool typing = false, editing = false;
static char input[200];
static char textBuf[120]; static int editWhat = -1;
static float scrollY = 0, scrollTarget = 0;
static int lastCount = -1;
static UiList keysL;
static UiList chatsL;
static int pickIdx = 0; static float pickPos = 0, pickVel = 0; static uint32_t pickT = 0;

// ── Перенесення слів (UTF-8, з запасним шрифтом) ─────────────────────────────
static int wrap(const char* s, int maxW, void (*cb)(const char*, int, void*), void* ctx) {
  char line[110]; int lines = 0; line[0] = 0;
  const char* p = s;
  while (*p) {
    const char* w = p; while (*p && *p != ' ' && *p != '\n') p++;
    char word[70]; int wl = min((int)(p - w), 69); memcpy(word, w, wl); word[wl] = 0;
    // дуже довге слово (посилання) — ріжемо по ширині
    while (uiUTF8Width(word) > maxW && wl > 1) {
      int cut = wl; char part[70];
      do { cut--; while (cut > 0 && (word[cut] & 0xC0) == 0x80) cut--; memcpy(part, word, cut); part[cut] = 0; } while (cut > 1 && uiUTF8Width(part) > maxW);
      if (line[0]) { if (cb) cb(line, lines, ctx); lines++; line[0] = 0; }
      if (cb) cb(part, lines, ctx); lines++;
      memmove(word, word + cut, wl - cut + 1); wl -= cut;
    }
    char trial[190]; snprintf(trial, sizeof trial, line[0] ? "%s %s" : "%s%s", line, word);
    if (line[0] && uiUTF8Width(trial) > maxW) { if (cb) cb(line, lines, ctx); lines++; strlcpy(line, word, sizeof line); }
    else strlcpy(line, trial, sizeof line);
    if (*p == '\n') { if (cb) cb(line, lines, ctx); lines++; line[0] = 0; }
    if (*p) p++;
  }
  if (line[0]) { if (cb) cb(line, lines, ctx); lines++; }
  return max(lines, 1);
}
struct DrawCtx { int x, y, lh; };
static void drawLine(const char* l, int i, void* c) {
  DrawCtx* d = (DrawCtx*)c; int y = d->y + i * d->lh;
  if (y > 13 && y < 74) uiDrawUTF8(d->x, y, l);
}

// Логотип 16×16 у будь-якому масштабі (найближчий сусід) — для каруселі
static void logo(const uint8_t* b, int cx, int cy, int sz) {
  int ox = cx - sz / 2, oy = cy - sz / 2;
  for (int y = 0; y < sz; y++) for (int x = 0; x < sz; x++) {
    int sx = x * 16 / sz, sy = y * 16 / sz;
    if (b[sy * 2 + sx / 8] >> (sx & 7) & 1) u8g2.drawPixel(ox + x, oy + y);
  }
}

// ═══════════════════════════ Чат ════════════════════════════════════════════
// ── Математика у відповідях ШІ ────────────────────────────────────────────────
// ШІ просять писати формули простим LaTeX: \frac{a}{b}, x^{2}, x_{1}, \sqrt{x}. Тут вони
// малюються по-справжньому: дріб — чисельник над рискою над знаменником, степінь і індекс —
// дрібним шрифтом вище/нижче, корінь — з «дашком». Усе інше — звичайний текст з переносом слів.
enum AK : uint8_t { A_TXT, A_FRAC, A_SQRT, A_SUP, A_SUB, A_NL };
struct Atom { uint8_t k; bool sp; char a[22], b[22]; int16_t w; };
#define MAXATOM 128
#define FONT_FR u8g2_font_5x7_tf
#define FONT_SM u8g2_font_4x6_tf

static bool isMath(const char* s) { return strchr(s, '\\') || strchr(s, '^') || strchr(s, '$') || strstr(s, "_{"); }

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
    if (c == '$' || c == '{' || c == '}') { p++; continue; }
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

// Розкладка (draw=false — лише виміряти). Повертає висоту в пікселях (сума висот рядків).
static int mathLayout(const char* text, int maxW, int bx, int by, bool draw, int* outLines, int* outW1) {
  Atom* at = (Atom*)malloc(sizeof(Atom) * MAXATOM);
  if (!at) return 0;
  int n = mParse(text, at);
  u8g2.setFont(UI_FONT);
  int spw = max(3, uiUTF8Width(" "));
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
    if (j == i) j = i + 1;                                       // захист від зациклення
    int yb = by + total + asc;
    if (draw && yb - asc < 64 && yb + desc > 12) {
      int cx = bx; bool first = true;
      for (int k = i; k < j; k++) {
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
  free(at);
  if (outLines) *outLines = lines;
  if (outW1) *outW1 = w1;
  return total;
}

struct MInfo { uint32_t key; int16_t h, lines, w1; bool math; };
static MInfo miC[16];
static const int LH = 10, BW = 100, TEXTW = BW - 8;
static uint32_t hashS(const char* s) { uint32_t h = 2166136261u; while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; } return h; }
// Розкладка повідомлення з кешем: раніше кожен кадр заново переносив слова всіх повідомлень — це й лагало
static const MInfo& msgInfo(int i) {
  const char* t = aiMsg(i).text.c_str();
  MInfo& c = miC[i & 15]; uint32_t k = hashS(t);
  if (c.key != k || !c.h) {
    c.key = k; c.math = false;
    u8g2.setFont(UI_FONT);
    if (isMath(t)) {
      int ln = 0, w1 = 0; int h = mathLayout(t, TEXTW, 0, 0, false, &ln, &w1);
      if (h > 0) { c.math = true; c.h = h; c.lines = ln; c.w1 = w1; }
    }
    if (!c.math) { c.lines = wrap(t, TEXTW, nullptr, nullptr); c.h = c.lines * LH; c.w1 = uiUTF8Width(t); }
  }
  return c;
}
static int layoutHeight() {
  u8g2.setFont(UI_FONT);
  int h = 0;
  for (int i = 0; i < aiCount(); i++) h += msgInfo(i).h + 8;
  if (aiState() == AI_BUSY) h += 16;
  return h;
}

static void drawChat() {
  const AiBot& bot = aiBot(vs.aiBot);
  u8g2.clearBuffer();
  uiHeader(bot.name);
  u8g2.setFont(UI_FONT);
  uint32_t now = millis();
  if (!aiCount() && aiState() != AI_BUSY) {
    // порожній чат: логотип у рамці «дихає», підказки
    int bob = (int)roundf(sinf(now / 400.0f) * 1.5f);
    u8g2.drawRFrame(50, 14 + bob, 28, 24, 6);
    logo(bot.logo, 64, 26 + bob, 16);
    uiCenterStr(48, "Ask me anything");
    u8g2.setFont(u8g2_font_4x6_tf);
    uiCenterStr(56, bot.by);
    uiCenterStr(63, aiHasKey(bot.prov) ? "A write  hold A chats  > bots" : "needs a key: > then Keys");
    u8g2.sendBuffer(); return;
  }
  u8g2.setClipWindow(0, 12, 128, 64);
  int y = 14 - (int)roundf(scrollY);
  for (int i = 0; i < aiCount(); i++) {
    const AiMsg& m = aiMsg(i);
    const MInfo& mf = msgInfo(i);
    int lines = mf.lines;
    int h = mf.h + 4;
    int w = lines == 1 ? min(BW, mf.w1 + 9) : BW;
    // поява: бульбашка виїжджає збоку
    float a = easeOutCubic(min(1.0f, (now - m.t) / 260.0f));
    int slide = (int)roundf((1 - a) * 30);
    int x = m.me ? 125 - w + slide : 2 - slide;
    if (y + h > 12 && y < 64 && x >= 0 && x + w <= 128) {
      if (m.me) { u8g2.drawRBox(x, y, w, h, 4); u8g2.setDrawColor(0); }    // мої — заповнені, справа
      else u8g2.drawRFrame(x, y, w, h, 4);                                  // відповідь — рамка, зліва
      if (mf.math) mathLayout(m.text.c_str(), TEXTW, x + 4, y + 1, true, nullptr, nullptr);
      else { DrawCtx c = {x + 4, y + 10, LH}; wrap(m.text.c_str(), TEXTW, drawLine, &c); }
      u8g2.setDrawColor(1);
    }
    y += h + 4;
  }
  if (aiState() == AI_BUSY && y < 64) {                                   // «друкує…» — точки підстрибують
    u8g2.drawRFrame(2, y, 28, 12, 4);
    for (int k = 0; k < 3; k++) { int ph = (int)((now / 120 + k * 3) % 9); u8g2.drawDisc(10 + k * 6, y + 6 - (ph < 3 ? 1 : 0), 1); }
  }
  u8g2.setMaxClipWindow();
  if (aiState() == AI_ERROR) {
    u8g2.setDrawColor(0); u8g2.drawBox(0, 53, 128, 11); u8g2.setDrawColor(1);
    u8g2.drawRFrame(0, 53, 128, 11, 3);
    u8g2.setFont(u8g2_font_4x6_tf); uiCenterStr(61, aiError());
  }
  u8g2.sendBuffer();
}

// ═══════════════════════════ Вибір асистента ════════════════════════════════
static void drawPick() {
  springTo(pickPos, pickVel, (float)pickIdx, 220, 22);
  int n = aiBotCount();
  u8g2.clearBuffer();
  uiHeader("Assistants");
  for (int pass = 0; pass < 2; pass++)
    for (int k = -2; k <= 2; k++) {
      int i = (int)roundf(pickPos) + k; float off = i - pickPos;
      if (i < 0 || i >= n || fabsf(off) > 1.6f) continue;
      bool center = fabsf(off) < 0.5f;
      if ((pass == 0) == center) continue;
      int cx = 64 + (int)roundf(off * 42), cy = 31 + (int)(fabsf(off) * 2);
      int sz = center ? 32 : 16;
      if (cx - sz / 2 - 3 < 0 || cx + sz / 2 + 3 > 127) continue;
      u8g2.setDrawColor(0); u8g2.drawBox(cx - sz / 2 - 3, cy - sz / 2 - 3, sz + 6, sz + 6); u8g2.setDrawColor(1);
      if (center) {
        u8g2.drawRFrame(cx - 19, cy - 18, 38, 36, 5);                                // рамка y 13..48
        if (i == vs.aiBot) u8g2.drawRFrame(cx - 21, cy - 20, 42, 40, 6);             // поточний — подвійна
      }
      logo(aiBot(i).logo, cx, cy, sz);
    }
  const AiBot& b = aiBot(pickIdx);
  // назва виїжджає знизу, як підпис у головному меню
  float lt = easeOutCubic(min(1.0f, (millis() - pickT) / 220.0f));
  u8g2.setClipWindow(0, 52, 128, 64);
  u8g2.setFont(UI_FONT);
  uiDrawUTF8(64 - uiUTF8Width(b.name) / 2, 61 + (int)roundf((1 - lt) * 8), b.name);
  u8g2.setMaxClipWindow();
  u8g2.setFont(u8g2_font_4x6_tf);
  bool ok = aiHasKey(b.prov);
  const char* st = ok ? (pickIdx == vs.aiBot ? "in use" : "ready") : "key";
  u8g2.drawStr(126 - u8g2.getStrWidth(st), 61, st);
  if (!ok) { int lx = 118 - u8g2.getStrWidth(st); u8g2.drawFrame(lx, 57, 6, 5); u8g2.drawFrame(lx + 1, 54, 4, 4); }   // замочок
  u8g2.drawStr(2, 61, "v keys");
  u8g2.sendBuffer();
}

static void runPick() {
  int n = aiBotCount();
  if (keyRepeat(BTN_RIGHT) && pickIdx < n - 1) { pickIdx++; pickT = millis(); audioEvent(SND_NAV); }
  if (keyRepeat(BTN_LEFT) && pickIdx > 0) { pickIdx--; pickT = millis(); audioEvent(SND_NAV); }
  if (keyPressed(BTN_A)) {
    vs.aiBot = pickIdx; settingsSave(); audioEvent(SND_SELECT);
    if (!aiHasKey(aiBot(pickIdx).prov) || !aiBot(pickIdx).model[0]) { scr = KEYS; keysL = UiList(); u8g2.startTransition(1); return; }
    char t[32]; snprintf(t, sizeof t, "%s selected", aiBot(pickIdx).name); uiToast(t);
    scr = CHAT; u8g2.startTransition(-1); return;
  }
  if (keyPressed(BTN_DOWN)) { scr = KEYS; keysL = UiList(); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_UP)) { scr = CHAT; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  drawPick();
}

// ═══════════════════════════ Ключі й налаштування ═══════════════════════════
// рядки: 4 сервіси з ключами, свій сервіс, своя модель, очистити чат
#define NK 5
static const AiProv KEY_P[NK] = {AP_POLL, AP_GOOGLE, AP_GROQ, AP_OPENROUTER, AP_MISTRAL};
static void keysItem(int i, int y, bool, void*) {
  const char* name; const char* v; char b[24];
  if (i < NK) {
    name = aiProvName(KEY_P[i]);
    String k = aiGetKey(KEY_P[i]);
    if (k.length()) { snprintf(b, sizeof b, "..%s", k.c_str() + max(0, (int)k.length() - 4)); v = b; } else v = "no key";
  } else if (i == NK) { name = "Service"; v = aiProvName((AiProv)vs.aiProvider); }
  else if (i == NK + 1) { name = "Model"; v = vs.aiModel; }
  else { name = "Clear chat"; v = ""; }
  int right = 120;
  if (i != 4) { u8g2.drawLine(117, y + 3, 120, y + 6); u8g2.drawLine(120, y + 6, 117, y + 9); right = 113; }
  if (*v) right = uiRowValue(y, 12, v, right) - 4;
  uiRowName(y, 12, name, right);
}

static void runKeys() {
  if (editing) {
    KbResult r = kbRun();
    if (r == KB_DONE) {
      if (editWhat < NK) aiSetKey(KEY_P[editWhat], textBuf);
      else if (editWhat == NK + 1) { strlcpy(vs.aiModel, textBuf, sizeof vs.aiModel); settingsSave(); }
      uiToast("Saved"); editing = false;
    } else if (r == KB_CANCEL) editing = false;
    return;
  }
  keysL.count = NK + 3; keysL.top = 13; keysL.rowH = 12; keysL.visible = 3;
  uiListInput(keysL);
  int i = keysL.idx;
  bool a = keyPressed(BTN_A);
  if (i == NK && (a || keyPressed(BTN_RIGHT) || keyPressed(BTN_LEFT))) { vs.aiProvider = (vs.aiProvider + (keyPressed(BTN_LEFT) ? AP_COUNT - 1 : 1)) % AP_COUNT; settingsSave(); audioEvent(SND_KEY); }
  else if (a && i < NK) { String k = aiGetKey(KEY_P[i]); strlcpy(textBuf, k.c_str(), sizeof textBuf); editWhat = i; kbOpen(aiProvName(KEY_P[i]), textBuf, sizeof textBuf, false); editing = true; return; }
  else if (a && i == NK + 1) { strlcpy(textBuf, vs.aiModel, sizeof textBuf); editWhat = NK + 1; kbOpen("Model id", textBuf, sizeof vs.aiModel, false); editing = true; return; }
  else if (a && i == NK + 2) { aiClear(); scrollY = scrollTarget = 0; uiToast("Chat cleared"); }
  if (keyPressed(BTN_B)) { scr = PICK; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  u8g2.clearBuffer();
  uiHeader("Keys & settings");
  uiListDraw(keysL, keysItem);
  // підказка внизу: де взяти ключ для вибраного сервісу
  u8g2.drawHLine(0, 51, 128);
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* hint = i < NK ? aiProvKeyHint(KEY_P[i]) : i == NK ? "for Custom assistant: </>" : i == NK + 1 ? "model id for Custom assistant" : "delete all messages";
  char b[48]; snprintf(b, sizeof b, i < NK ? "free key: %s" : "%s", hint);
  uiCenterStr(60, b);
  u8g2.sendBuffer();
}


// ═══════════════════════════ Розмови ════════════════════════════════════════
// Кілька розмов: у кожної своя історія й свій асистент. A — відкрити, утримати A — очистити, B — назад.
static void chatItem(int i, int y, bool, void*) {
  u8g2.drawXBM(2, y + 1, 16, 16, aiBot(aiChatBot(i)).logo);
  char n[16]; snprintf(n, sizeof n, "Chat %d", i + 1);
  u8g2.setFont(UI_FONT); uiDrawUTF8(22, y + 9, n);
  u8g2.setFont(u8g2_font_4x6_tf);
  const char* pv = aiChatPreview(i);
  if (aiChatMsgCount(i)) uiTextFit(22, y + 16, pv, 84); else u8g2.drawStr(22, y + 16, "empty");
  if (i == aiChatCurrent()) u8g2.drawStr(112, y + 9, "<");
}

static void runChats() {
  chatsL.count = AI_CHATS; chatsL.top = 12; chatsL.rowH = 17; chatsL.visible = 3; chatsL.wrap = true;
  uiListInput(chatsL);
  bool fired = false; float h = uiHold(BTN_A, 800, fired); if (h > 0.25f) uiHoldShow(h, "Hold A: Clear");
  if (fired) {
    int keep = aiChatCurrent();
    if (aiChatSwitch(chatsL.idx)) { aiClear(); aiChatSwitch(keep); uiToast("Chat cleared"); audioEvent(SND_BACK); }
    else uiToast("Wait for the answer");
    keyConsumeAll(); return;
  }
  if (keyTapped(BTN_A, 400)) {
    if (aiChatSwitch(chatsL.idx)) { scr = CHAT; lastCount = -1; scrollY = scrollTarget = 0; pickIdx = vs.aiBot; pickPos = pickIdx; u8g2.startTransition(-1); audioEvent(SND_SELECT); }
    else { uiToast("Wait for the answer"); audioEvent(SND_ERROR); }
    return;
  }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { scr = CHAT; u8g2.startTransition(-1); audioEvent(SND_BACK); return; }
  u8g2.clearBuffer();
  uiHeader("Chats");
  uiListDraw(chatsL, chatItem);
  u8g2.sendBuffer();
}

// ═══════════════════════════ Вхід ═══════════════════════════════════════════
void appAiRun() {
  if (navJustEntered()) { typing = editing = false; scr = CHAT; lastCount = -1; pickIdx = vs.aiBot; pickPos = pickIdx; }
  if (scr == PICK) { runPick(); return; }
  if (scr == KEYS) { runKeys(); return; }
  if (scr == CHATS) { runChats(); return; }
  if (typing) {
    KbResult r = kbRun();
    if (r == KB_DONE) { typing = false; if (input[0]) { aiAsk(input); input[0] = 0; } }
    else if (r == KB_CANCEL) typing = false;
    return;
  }
  // коротке A — написати, довге A — список розмов
  if (keyHeldMs(BTN_A) > 450) { keyConsume(BTN_A); scr = CHATS; chatsL = UiList(); chatsL.idx = chatsL.cur = aiChatCurrent(); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyTapped(BTN_A, 450) && aiState() != AI_BUSY) { input[0] = 0; kbOpen("Message", input, sizeof input, false); typing = true; return; }
  if (keyPressed(BTN_RIGHT)) { scr = PICK; pickIdx = vs.aiBot; pickPos = pickIdx; pickT = millis(); u8g2.startTransition(1); audioEvent(SND_SELECT); return; }
  if (keyPressed(BTN_B) || keyPressed(BTN_LEFT)) { audioEvent(SND_BACK); navBack(); return; }
  int total = layoutHeight(), maxS = max(0, total - 50);
  if (aiCount() != lastCount) {
    if (lastCount >= 0 && aiCount() > lastCount && !aiMsg(aiCount() - 1).me) audioEvent(SND_SUCCESS);
    lastCount = aiCount(); scrollTarget = maxS;
  }
  if (aiState() == AI_BUSY) scrollTarget = maxS;
  if (keyRepeat(BTN_UP)) scrollTarget = max(0.0f, scrollTarget - 12);
  if (keyRepeat(BTN_DOWN)) scrollTarget = min((float)maxS, scrollTarget + 12);
  animTo(scrollY, scrollTarget, 0.35f);
  drawChat();
}
