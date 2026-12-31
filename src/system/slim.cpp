// Voltix — легша прошивка: чого вона не потребує двічі або взагалі
// ──────────────────────────────────────────────────────────────────────────────
// Компонувальник бере функцію з бібліотеки, лише якщо її немає в нашому коді. Тож тут — короткі заміни
// великих шматків, від яких приставці нічого: на вигляд і роботу вони не впливають, а місця дають ~70 КБ.
//
// 1. Один форматувальник тексту.
// Стандартна бібліотека (newlib) тримає чотири копії того самого printf — у рядок і у файл, з дробами й без —
// і дві копії scanf. Разом це понад 60 КБ, а досить одного printf: той, що вміє дроби, вміє й решту.
// Тут — ті самі імена, що ведуть до спільної копії; зайві просто не потрапляють у прошивку (−54 КБ).
// Нижні дрібні функції і таблиці newlib тримає в тих самих файлах, що й зайві копії, тож вони теж тут (newlib, ліцензія BSD).
#if !defined(GAMEOS_EMU)
#include <Arduino.h>
#include <stdio.h>
#include <reent.h>
#include <errno.h>

extern "C" {
int _svfprintf_r(struct _reent*, FILE*, const char*, va_list);

int _svfiprintf_r(struct _reent* r, FILE* f, const char* s, va_list a) { return _svfprintf_r(r, f, s, a); }

// printf у потік (порт, файл): спершу в пам'ять, тоді одним записом
int _vfprintf_r(struct _reent* r, FILE* f, const char* s, va_list a) {
  char b[96], *p = b; va_list c; va_copy(c, a); int n = _vsnprintf_r(r, b, sizeof b, s, c); va_end(c); if (n < 0) return n;
  if (n >= (int)sizeof b) { p = (char*)malloc(n + 1); if (p) _vsnprintf_r(r, p, n + 1, s, a); else { p = b; n = sizeof b - 1; } }
  const int w = _fwrite_r(r, p, 1, n, f); if (p != b) free(p); return w == n ? n : -1;
}
int _vfiprintf_r(struct _reent* r, FILE* f, const char* s, va_list a) { return _vfprintf_r(r, f, s, a); }
int vfprintf(FILE* f, const char* s, va_list a) { return _vfprintf_r(_REENT, f, s, a); }
int vfiprintf(FILE* f, const char* s, va_list a) { return _vfprintf_r(_REENT, f, s, a); }

// Дописує шматки тексту в рядок; для asprintf — ще й розширює пам'ять
struct Iov { const char* p; size_t n; };
struct Uio { Iov* iov; int cnt, left; };
int __ssprint_r(struct _reent* r, FILE* f, struct Uio* u) {
  for (Iov* v = u->iov; u->left; v++) {
    const size_t n = v->n; if (!n) continue; size_t w = f->_w;
    if (n >= w && f->_flags & (__SMBF | __SOPT)) {
      const int at = f->_p - f->_bf._base; int size = f->_bf._size * 3 / 2; if (size < at + (int)n + 1) size = at + n + 1; unsigned char* m;
      if (f->_flags & __SOPT) { if ((m = (unsigned char*)_malloc_r(r, size))) { memcpy(m, f->_bf._base, at); f->_flags = (f->_flags & ~__SOPT) | __SMBF; } }
      else if (!(m = (unsigned char*)_realloc_r(r, f->_bf._base, size))) _free_r(r, f->_bf._base);
      if (!m) { r->_errno = ENOMEM; f->_flags |= __SERR; u->left = u->cnt = 0; return EOF; }
      f->_bf._base = m; f->_p = m + at; f->_bf._size = size; f->_w = size - at; w = n;
    }
    if (n < w) w = n;
    memmove(f->_p, v->p, w); f->_w -= w; f->_p += w; u->left -= n;      // що не влізло — пропускаємо, але рахуємо
  }
  u->cnt = 0; return 0;
}

// sscanf: числа (%d %u %x %i, ширина, h/l/ll), %c, %s, %[набір], %n і звичайні знаки — більше ні нам, ні бібліотекам не треба, а повний
// займає 10 КБ. siscanf — те саме під іншим ім'ям: ним системний годинник розбирає часовий пояс.
static int scan(const char* s, const char* f, va_list& a) {
  const char* const s0 = s; int got = 0;
  for (; *f; f++) {
    if (isspace((uint8_t)*f)) { while (isspace((uint8_t)*s)) s++; continue; } if (*f != '%' || *++f == '%') { if (*s != *f) { if (!*s && !got) got = -1; break; } s++; continue; }
    const bool skip = *f == '*'; if (skip) f++; int w = 0; while (isdigit((uint8_t)*f)) w = w * 10 + *f++ - '0'; int sz = 0; while (*f == 'h') { f++; sz--; } while (*f == 'l') { f++; sz++; }
    if (*f == 'n') { *va_arg(a, int*) = s - s0; continue; } if (*f == 'c') { char* o = skip ? nullptr : va_arg(a, char*); for (int k = max(w, 1); k > 0; k--) { if (!*s) return got ? got : -1; if (o) *o++ = *s; s++; } got += !skip; continue; }
    if (*f == '[') {                                           // набір знаків: [A-Za-z], [^0-9,+-]
      f++; const bool no = *f == '^'; if (no) f++; const char* const set = f; if (*f == ']') f++; while (*f && *f != ']') f++; if (!*f) break;
      char* o = skip ? nullptr : va_arg(a, char*); int k = 0;
      for (; *s && (!w || k < w); k++, s++) {
        bool in = false; for (const char* c = set; c < f; c++) if (c + 2 < f && c[1] == '-') { if (*s >= *c && *s <= c[2]) in = true; c += 2; } else if (*s == *c) in = true;
        if (in == no) break; if (o) *o++ = *s;
      }
      if (!k) { if (!*s && !got) got = -1; break; } if (o) *o = 0; got += !skip; continue;
    }
    while (isspace((uint8_t)*s)) s++; if (!*s) { if (!got) got = -1; break; }
    if (*f == 's') { char* o = skip ? nullptr : va_arg(a, char*); for (int k = 0; *s && !isspace((uint8_t)*s) && (!w || k < w); k++) { if (o) *o++ = *s; s++; } if (o) *o = 0; got += !skip; continue; }
    char b[24]; const size_t m = min<size_t>(w ? w : 23, 23); strlcpy(b, s, m + 1); char* e; const int base = *f == 'x' || *f == 'X' ? 16 : *f == 'i' ? 0 : 10; const long long v = *f == 'd' || *f == 'i' ? strtoll(b, &e, base) : (long long)strtoull(b, &e, base); if (e == b) break; s += e - b;
    if (skip) continue; got++; void* o = va_arg(a, void*); if (sz <= -2) *(int8_t*)o = v; else if (sz == -1) *(int16_t*)o = v; else if (sz >= 2) *(long long*)o = v; else *(int*)o = v;
  }
  return got;
}
int sscanf(const char* s, const char* f, ...) { va_list a; va_start(a, f); const int n = scan(s, f, a); va_end(a); return n; }
int siscanf(const char* s, const char* f, ...) { va_list a; va_start(a, f); const int n = scan(s, f, a); va_end(a); return n; }

#if !defined(BOARD_ULTRA)
// Знімок пам'яті після збою на лайтовій платі ніхто не читає: місце і причину збою пише crash.cpp. −12 КБ, і перезапуск після збою швидший
void esp_core_dump_init(void) {}
void esp_core_dump_to_flash(void*) {}
#endif

// Розбір позиційних аргументів («%2$d»)
extern const uint8_t __chclass[256], __state_table[108], __action_table[108];
const uint8_t __chclass[256] = {
  8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,7,8,8,7,2,8,8,7,8,8,6,7,8,7,5,8,0,1,1,1,1,1,1,1,1,1,8,8,8,8,8,8,
  8,4,8,4,4,4,4,4,8,8,8,8,3,8,8,4,8,8,8,4,8,4,8,8,4,8,8,8,8,8,8,8,8,4,8,4,4,4,4,4,3,4,3,8,3,8,4,4,4,3,8,4,3,4,8,8,4,8,3,8,8,8,8,8,
  8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
  8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8};
const uint8_t __state_table[108] = {
  1,2,11,4,11,5,6,1,11,1,2,11,4,11,5,6,1,11,11,11,3,4,11,5,11,11,11,11,11,11,4,11,5,11,11,11,11,11,11,11,11,11,11,11,11,5,8,11,4,11,11,7,11,11,
  11,9,11,4,11,5,11,11,11,11,10,11,4,11,11,11,11,11,11,11,11,4,11,11,11,11,11,11,11,3,11,11,11,11,11,11,11,11,8,11,11,11,11,11,11,0,0,0,0,0,0,0,0,0};
const uint8_t __action_table[108] = {
  0,1,0,3,4,0,0,0,0,0,1,0,3,4,0,0,0,0,0,0,7,3,4,0,0,0,0,0,0,0,3,4,0,0,0,0,0,0,0,0,4,0,0,0,0,0,2,0,3,4,0,0,0,0,
  0,1,0,5,6,5,0,0,0,0,1,0,5,6,0,0,0,0,0,0,0,3,4,0,0,0,0,0,0,8,0,0,0,0,0,0,0,0,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

// 2. Таблиці з текстами помилок (15 КБ mbedTLS, 7 КБ ESP-IDF, 3 КБ libc): їх писали б лише в журнал, а журнал вимкнено.
// Людською мовою причину пояснює inet.cpp, номер лишається тут.
void mbedtls_strerror(int e, char* b, size_t n) { snprintf(b, n, "-0x%04X", -e); }
const char* mbedtls_high_level_strerr(int) { return nullptr; }
const char* mbedtls_low_level_strerr(int) { return nullptr; }
const char* esp_err_to_name_r(int e, char* b, size_t n) { snprintf(b, n, "0x%x", e); return b; }
const char* esp_err_to_name(int) { return "error"; }
char* _strerror_r(struct _reent*, int e, int, int*) { static char b[16]; snprintf(b, sizeof b, "error %d", e); return b; }
char* strerror(int e) { return _strerror_r(nullptr, e, 0, nullptr); }

// 3. Приставка в захищеному з'єднанні — завжди клієнт: серверна половина TLS не потрібна (8 КБ). Дати з cookie — теж (2 КБ).
int mbedtls_ssl_handshake_server_step(void*) { return -0x7080; }                  // MBEDTLS_ERR_SSL_FEATURE_UNAVAILABLE
char* strptime(const char*, const char*, struct tm*) { return nullptr; }
}
#endif
