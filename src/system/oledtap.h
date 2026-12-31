// GameOS Ultra — «підслуховування» екрана справжнього Arduboy (Pro Micro)
// ──────────────────────────────────────────────────────────────────────────────
// Гра шле своєму SSD1306 байти по SPI. Приймач SPI бачить лише SCK і MOSI, без лінії D/C, тож де команди, а де картинка,
// видно тільки з форми потоку. Майже всі ігри шлють рівно 1024 байти і паузу. Решта — порти з Gamebuino (вікно 84×48),
// Starduino (стовпцями), ZooEscape (сторінки знизу вгору), Snake і Tetris (вікно 96×64), Mazogs (клітинками);
// а десятків зо три ігор шлють кадри впритул, без жодної паузи. OledStream — модель самого екрана з розбором
// потоку, OledTap — коли починати й закінчувати запис, щоб кадр не «поплив». Обидва не залежать від заліза:
// tools/oledtap_test.cpp проганяє їх на ПК на справжніх потоках ігор.
#pragma once
#include <stdint.h>
#include <string.h>

struct OledStream {
  static const int FB = 1024;
  uint8_t ram[FB];                                           // пам'ять екрана гри: сторінка * 128 + стовпець
  struct State { bool vert, seg, com, inv; uint8_t c0, c1, p0, p1, col, page; } s;
  uint32_t odd = 0;                                          // проміжків, які не вдалось пояснити цілком (дещо загубилось)

  void reset() { memset(ram, 0, FB); s = {false, false, false, false, 0, 127, 0, 7, 0, 0}; }
  static int win(const State& t) { return (t.c1 - t.c0 + 1) * (t.p1 - t.p0 + 1); }
  static int off(const State& t) {                           // скільки байтів вікна вже записано
    const int c = t.col - t.c0, p = t.page - t.p0; if (c < 0 || p < 0) return 0;
    return t.vert ? c * (t.p1 - t.p0 + 1) + p : p * (t.c1 - t.c0 + 1) + c;
  }
  static void home(State& t) { t.col = t.c0; t.page = t.p0; }

  // ── Команди ──
  static int args(uint8_t c) {                               // скільки аргументів; -1 — такої команди немає
    if (c == 0x21 || c == 0x22 || c == 0xA3) return 2;
    if (c == 0x20 || c == 0x81 || c == 0x8D || c == 0xA8 || c == 0xD3 || c == 0xD5 || c == 0xD9 || c == 0xDA || c == 0xDB) return 1;
    return c < 0x20 || (c >= 0x40 && c < 0x80) || c == 0xA0 || c == 0xA1 || (c >= 0xA4 && c <= 0xA7) || c == 0xAE || c == 0xAF || (c & 0xF8) == 0xB0 || c == 0xC0 || c == 0xC8 || c == 0x2E || c == 0x2F || c == 0xE3 ? 0 : -1;
  }
  static int cmd(const uint8_t* p, int n, State& t) {        // виконати одну; → її довжина, 0 — не команда
    const int a = args(p[0]); if (a < 0 || a >= n) return 0;
    const uint8_t c = p[0];
    switch (c) {
      case 0x20: if (p[1] > 2) return 0; t.vert = p[1] == 1; break;
      case 0x21: if (p[1] > p[2] || p[2] > 127) return 0; t.c0 = t.col = p[1]; t.c1 = p[2]; break;
      case 0x22: if (p[1] > p[2] || p[2] > 7) return 0; t.p0 = t.page = p[1]; t.p1 = p[2]; break;
      case 0xA0: case 0xA1: t.seg = c == 0xA0; break;
      case 0xC0: case 0xC8: t.com = c == 0xC0; break;
      case 0xA6: case 0xA7: t.inv = c == 0xA7; break;
      default: if ((c & 0xF8) == 0xB0) t.page = c & 7; else if (c < 0x10) t.col = (t.col & 0x70) | c; else if (c < 0x20) t.col = (t.col & 15) | (c & 7) << 4;
    }
    return a + 1;
  }
  static bool cmds(const uint8_t* p, int n, State& t) { for (int i = 0, k; i < n; i += k) if (!(k = cmd(p + i, n - i, t))) return false; return true; }

  // ── Ігри, що малюють частинами: заголовок відомої форми, за ним len байтів картинки ──
  static int packet(const uint8_t* p, int n, const State& t, int& len) {        // → довжина заголовка, 0 — тут не пакет
    if (n >= 6 && p[0] == 0x22 && p[1] < 8 && p[2] == 7 && p[3] == 0x21 && p[5] == 0x7F && p[4] < 0x7F) { len = p[4] == 0x15 ? 84 : 128 - p[4]; return 6; }
    if (n >= 8 && p[0] == 0x20 && p[1] == 0 && p[2] == 0x21 && p[3] <= p[4] && p[4] < 128 && p[5] == 0x22 && p[6] <= p[7] && p[7] < 8) { len = (p[4] - p[3] + 1) * (p[7] - p[6] + 1); return 8; }
    if (n >= 131 && (p[0] & 0xF8) == 0xB0 && !p[1] && p[2] == 0x10 && (n == 131 || (n > 133 && (p[131] & 0xF8) == 0xB0 && !p[132] && p[133] == 0x10))) { len = 128; return 3; }
    if (n >= 132 && p[0] == 0x40 && p[1] == 0x10 && !p[2] && (p[3] & 0xF8) == 0xB0) { len = 128; return 4; }
    if (n >= 3 && t.vert && p[0] == 0x21 && p[1] <= p[2] && p[2] < 128) { len = (p[2] - p[1] + 1) * (t.p1 - t.p0 + 1); return 3; }
    return 0;
  }
  static bool boots(const uint8_t* p) { return (p[0] == 0xD5 && args(p[2]) >= 0 && (p[1] == 0xF0 || p[1] == 0x80)) || (p[0] == 0xAE && args(p[1]) > 0) || (!p[0] && p[1] == 0xAE && args(p[2]) > 0); }      // гра щойно вмикає екран

  // ── Картинка ──
  void put(const uint8_t* p, int n) {
    while (n > 0) {
      if (s.vert) { ram[s.page * 128 + s.col] = *p++; n--; if (++s.page > s.p1) { s.page = s.p0; if (++s.col > s.c1) s.col = s.c0; } continue; }
      int k = (s.col <= s.c1 ? s.c1 : 127) - s.col + 1; if (k > n) k = n;
      memcpy(ram + s.page * 128 + s.col, p, k); p += k; n -= k;
      if (s.col + k > (s.col <= s.c1 ? s.c1 : 127)) { s.col = s.c0; s.page = s.page == s.p1 ? s.p0 : (s.page + 1) & 7; } else s.col += k;
    }
  }
  void skip(int n) {                                         // стільки байтів картинки пройшло повз нас
    const int w = win(s), o = (off(s) + n) % w, r = s.vert ? s.p1 - s.p0 + 1 : s.c1 - s.c0 + 1;
    s.col = s.c0 + (s.vert ? o / r : o % r); s.page = s.p0 + (s.vert ? o % r : o / r);
  }
  bool plain(const uint8_t* p, int n) const {                // звичайні кадри один за одним, без команд попереду
    return n >= 16 && win(s) == FB && !s.vert && !boots(p) && !((p[0] & 0xF8) == 0xB0 && !p[1] && p[2] == 0x10) && !(p[0] == 0x40 && p[1] == 0x10 && !p[2] && (p[3] & 0xF8) == 0xB0)
        && !(p[0] == 0x22 && p[1] < 8 && p[2] == 7 && p[3] == 0x21) && !(p[0] == 0x20 && !p[1] && p[2] == 0x21);
  }

  // Чи пояснюються m байтів у стані t цілком: цілі кадри, пакети, а між ними команди. Без цього не відрізнити картинку від команд
  static bool whole(const uint8_t* p, int m, State t, int deep) {
    int len; for (int h; m && (h = packet(p, m, t, len)) && h + len <= m;) { cmds(p, h, t); t.col = t.c0; t.page = (t.page + 1) & 7; p += h + len; m -= h + len; if (!m) return true; if (packet(p, m, t, len)) continue; home(t); }
    if (m <= 24 && p[0] >= 0x20) { State u = t; if (cmds(p, m, u)) return true; }
    const int w = win(t), o = off(t); if (m % w == 0 || (o && (o + m) % w == 0)) return true;
    return deep > 0 && split(p, m, t, deep) > 0;
  }
  // Скільки перших байтів — картинка, коли далі йдуть команди (з них і починається решта); 0 — так не виходить
  static int split(const uint8_t* p, int m, const State& t, int deep) {
    const int w = win(t), o = off(t); int len;
    for (int v = 0; v < (o ? 2 : 1); v++) {                  // спершу вважаємо, що кадр почався спочатку, потім — що це хвіст початого
      const int first = v ? w - o : w; if (m < first) continue;
      for (int k = first + (m - first) / w * w; k >= first; k -= w) {
        if (k == m) continue; if (packet(p + k, m - k, t, len)) return k;
        if (p[k] < 0x20) continue; State u = t; home(u);     // команди після кадру: 81 02, A6, 21 10 6F 22 00 07…
        for (int i = 0, c; i < 24 && k + i < m && (c = cmd(p + k + i, m - k - i, u));) { i += c; if (k + i == m || whole(p + k + i, m - k - i, u, deep - 1)) return k; }
      }
    }
    return 0;
  }
  // Команди перед картинкою: → скільки їх байтів, щоб решта пояснювалась; 0 — це не команди
  int lead(const uint8_t* q, int m) {
    const bool boot = m > 3 && boots(q), mid = off(s) > 8 && !boot; uint8_t at[48]; int n = 0, i = 0;
    for (State t = s; n < 48 && i < m;) { if (boot && i && q[i] < 0x10) break; const int k = cmd(q + i, m - i, t); if (!k) break; at[n++] = i += k; }
    if (n && i >= m && !mid) { cmds(q, m, s); home(s); return m; }                  // самі команди
    for (int deep = 0; deep < 3; deep++) for (int j = n - 1; j >= 0; j--) {        // спершу найдовший розбір без остачі, потім — з командами після кадру
      const int k = at[j]; State t = s; if (boot) t = {false, false, false, false, 0, 127, 0, 7, 0, 0}; cmds(q, k, t);
      if (k < m && whole(q + k, m - k, t, deep)) { s = t; return k; }
    }
    if (boot) for (int j = n - 1; j >= 0; j--) if (at[j] >= 12 && q[at[j] - 2] == 0x20) { cmds(q, at[j], s); return at[j]; }      // екран увімкнено, а картинка ще не вся
    return 0;
  }
  // Усе, що прийшло між двома паузами. cut — паузи ще не було, просто скінчився буфер. → чи змінилась картинка
  bool chunk(const uint8_t* p, int n, bool cut = false) {
    bool drew = false;
    for (int i = 0; i < n;) {
      const int m = n - i, w = win(s), o = off(s); const uint8_t* q = p + i; int len, h = packet(q, m, s, len);
      if (h) { cmds(q, h, s); if (len > m - h) len = m - h; put(q + h, len); i += h + len; drew = true; continue; }
      if (m % w == 0) { home(s); put(q, m); return true; }   // ціле число кадрів: якщо лічильник не на початку — ми щось загубили
      if (o && (o + m) % w == 0) { put(q, m); return true; }
      if (int k = split(q, m, s, 2)) { if ((k % w) == 0) home(s); put(q, k); i += k; drew = true; home(s); continue; }
      if (int k = lead(q, m)) { i += k; continue; }
      if (!o || w != FB) { int j = 1; for (; j < m - 6 && j < 300 && !(packet(q + j, m - j, s, len) && len != 128); j++) {} if (j < m - 6 && j < 300) { odd++; i += j; continue; } }      // початок загубився — шукаємо наступний пакет
      if (!cut && !o) odd++;
      put(q, m); return true;                                // шматок кадру: лягає туди, де екран зараз пише
    }
    return drew;
  }
  void show(uint8_t* o) const {                              // кадр у розкладці нашого екрана
    if (!s.seg && !s.com && !s.inv) { memcpy(o, ram, FB); return; }
    for (int i = 0; i < FB; i++) {
      int pg = i >> 7, x = i & 127; uint8_t v = ram[i]; if (s.inv) v = ~v;
      if (s.com) { pg = 7 - pg; v = v >> 4 | v << 4; v = (v & 0xCC) >> 2 | (v & 0x33) << 2; v = (v & 0xAA) >> 1 | (v & 0x55) << 1; }
      o[pg * 128 + (s.seg ? 127 - x : x)] = v;
    }
  }
};

// Запис потоку. HW дає: rx (буфер), arm() — підготувати запис, start()/stop() — почати й закінчити (stop → скільки бітів записано і на якому такті спинились),
// pos() — скільки тактів SCK пройшло всього (лічильник PCNT бачить їх і між записами), zero() — почати рахунок спочатку,
// edge(ms) — чекати межі в 1024 байти чи ms мілісекунд, startAtEdge() — почати рівно на такій межі, us() — час, frame() — картинка змінилась.
template <class HW> struct OledTap {
  static const int FRAMES = 8, RXN = OledStream::FB * FRAMES + 64;
  static const uint32_t FULL = OledStream::FB * 8;           // тактів у кадрі
  HW& hw; OledStream& os;
  uint32_t end = 0, seen = 0;                                // до якого такту потік уже розібрано; що вже на картинці
  bool endless = false;                                      // кадри йдуть упритул: наступний запис починати рівно на межі
  uint32_t lost = 0;                                         // кадрів, що пройшли повз запис
  OledTap(HW& h, OledStream& o) : hw(h), os(o) {}

  bool moves(uint32_t from, uint32_t us) { for (uint32_t t = hw.us(); hw.pos() == from;) if (hw.us() - t >= us) return false; return true; }

  void pass() {                                              // один запис: до паузи або доки є місце в буфері
    hw.arm(); uint32_t from; bool exact = true;
    if (!endless || (from = hw.startAtEdge()) == ~0u) from = begin(exact);      // межу проґавили чи потік затих — починаємо звідси
    endless = false; uint32_t last = from, t = hw.us(); int done = 0, o0 = 0; bool cut = false;
    while (hw.on()) {
      const bool e = hw.edge(1); const uint32_t now = hw.pos(), lim = now & ~(FULL - 1); const int got = (int32_t)(lim - from) / 8;      // got — байтів до останньої межі
      if (now != last) { last = now; t = hw.us(); }
      else if (hw.us() - t > 900) { if (now != from) break; t = hw.us(); continue; }      // щось прийшло і стихло — розбираємо
      if (e && now == lim && got > 0 && !moves(lim, 100)) break;         // кадр готовий, далі тиша — найчастіший випадок
      if (got <= 0) continue;
      if (!exact) { uint32_t x; hw.stop(x); endless = true; return; }     // почали посеред кадру, а паузи немає: краще з наступної межі
      if (got + OledStream::FB + 40 > RXN) { cut = true; break; }
      if (got > done && now - lim >= 40 * 8 && os.plain(hw.rx, got)) { gap(from, 0); if (!done) o0 = OledStream::off(os.s); os.put(hw.rx + done, got - done); done = got; seen = lim; hw.frame(); }      // кадри впритул: беремо готовий, не спиняючи запису
    }
    uint32_t now; int bits = hw.stop(now);
    if (cut) { now &= ~(FULL - 1); bits = min_(bits, (int)(now - from)); endless = true; }
    else if (!exact) from = now - bits;                      // запис почався посеред руху: точне місце видно лише тепер
    const int sh = done ? 0 : gap(from, bits), n = (bits - sh) / 8 - (sh != 0);      // почали посеред байта — останній склеєно з обривка, його не чіпаємо
    end = seen = now;
    if (done && o0 && !cut && (o0 + n) % OledStream::FB) { OledStream::home(os.s); done = 0; }      // думали, що це продовження кадру, а то був початок: перечитуємо все
    if (n > done && os.chunk(hw.rx + done, n - done, cut)) hw.frame();
    if (sh && OledStream::off(os.s)) os.skip(1);
  }
  static int min_(int a, int b) { return a < b ? a : b; }
  int gap(uint32_t from, int bits) {                         // між записами щось пройшло: лічильник знає скільки; → зайвих бітів на початку
    const uint32_t miss = from - end; end = from; if (!miss) return 0;
    lost += (miss + FULL / 2) / FULL; const int sh = -(int)miss & 7;
    if (sh && bits > 8) for (int i = 0; i < bits / 8; i++) hw.rx[i] = hw.rx[i] << sh | hw.rx[i + 1] >> (8 - sh);
    if (OledStream::win(os.s) == OledStream::FB) os.skip((miss + 7) / 8 % OledStream::FB);
    return sh;
  }
  uint32_t begin(bool& exact) {
    uint32_t a = hw.pos();
    if (a == end && (a & (FULL - 1)) && !OledStream::off(os.s)) { hw.zero(); a = end = 0; }      // межа рахунку збіглась із початком кадру
    hw.start(); exact = hw.pos() == a; return a;
  }
};
