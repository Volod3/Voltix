// Voltix — легша прошивка: чого вона не потребує двічі або взагалі
// ──────────────────────────────────────────────────────────────────────────────
// Компонувальник бере функцію з бібліотеки, лише якщо її немає в нашому коді. Тож тут — короткі заміни
// великих шматків, від яких приставці нічого: на вигляд і роботу вони не впливають, а місця дають ~70 КБ.
//
// 1. Один форматувальник тексту.
// Стандартна бібліотека (newlib) тримає чотири копії того самого printf — у рядок і у файл, з дробами й без —
// і дві копії scanf. Разом це понад 60 КБ, а досить по одній: та, що вміє дроби, вміє й решту.
// Тут — ті самі імена, що ведуть до спільної копії; зайві просто не потрапляють у прошивку (−44 КБ).
// Нижні дрібні функції і таблиці newlib тримає в тих самих файлах, що й зайві копії, тож вони теж тут (newlib, ліцензія BSD).
#if !defined(GAMEOS_EMU)
#include <Arduino.h>
#include <stdio.h>
#include <reent.h>
#include <errno.h>

extern "C" {
int _svfprintf_r(struct _reent*, FILE*, const char*, va_list);
int __ssvfscanf_r(struct _reent*, FILE*, const char*, va_list);
int __submore(struct _reent*, FILE*);

int _svfiprintf_r(struct _reent* r, FILE* f, const char* s, va_list a) { return _svfprintf_r(r, f, s, a); }
int __ssvfiscanf_r(struct _reent* r, FILE* f, const char* s, va_list a) { return __ssvfscanf_r(r, f, s, a); }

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

// Читання з рядка для scanf
static inline bool inUnget(FILE* f) { return f->_ub._base != nullptr; }
int _sungetc_r(struct _reent* r, int c, FILE* f) {
  if (c == EOF) return EOF; f->_flags &= ~__SEOF; c = (unsigned char)c;
  if (inUnget(f)) { if (f->_r >= f->_ub._size && __submore(r, f)) return EOF; *--f->_p = c; f->_r++; return c; }
  if (f->_bf._base && f->_p > f->_bf._base && f->_p[-1] == c) { f->_p--; f->_r++; return c; }
  f->_ur = f->_r; f->_up = f->_p; f->_ub._base = f->_ubuf; f->_ub._size = sizeof f->_ubuf; f->_ubuf[sizeof f->_ubuf - 1] = c; f->_p = &f->_ubuf[sizeof f->_ubuf - 1]; f->_r = 1; return c;
}
int __ssrefill_r(struct _reent* r, FILE* f) {
  if (inUnget(f)) { if (f->_ub._base != f->_ubuf) _free_r(r, f->_ub._base); f->_ub._base = nullptr; if ((f->_r = f->_ur)) { f->_p = f->_up; return 0; } }
  f->_p = f->_bf._base; f->_r = 0; f->_flags |= __SEOF; return EOF;
}
size_t _sfread_r(struct _reent* r, void* buf, size_t size, size_t count, FILE* f) {
  const size_t all = size * count; size_t left = all; char* p = (char*)buf; if (!all) return 0;
  while (left > (size_t)f->_r) { const int n = f->_r; memcpy(p, f->_p, n); f->_p += n; f->_r = 0; p += n; left -= n; if (__ssrefill_r(r, f)) return (all - left) / size; }
  memcpy(p, f->_p, left); f->_r -= left; f->_p += left; return count;
}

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
