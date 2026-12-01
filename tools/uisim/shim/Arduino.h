// uisim — мінімальна заміна Arduino для збірки інтерфейсу Voltix на ПК.
// Час віртуальний: кожен кадр симулятор сам просуває millis(), тож знімки детерміновані.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <string>
#include <algorithm>
using std::min; using std::max;

typedef uint8_t byte;
typedef bool boolean;
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define PROGMEM
#define PGM_P const char*
#define F(x) (x)
#define pgm_read_byte(a) (*(const uint8_t*)(a))
#define pgm_read_word(a) (*(const uint16_t*)(a))
#define pgm_read_dword(a) (*(const uint32_t*)(a))
#define pgm_read_ptr(a) (*(void* const*)(a))
#define constrain(x, a, b) ((x) < (a) ? (a) : ((x) > (b) ? (b) : (x)))
#define DEC 10
#define HEX 16

extern uint32_t simNowMs;
extern bool simPins[64];          // true = кнопка натиснута (рівень LOW)
inline uint32_t millis() { return simNowMs; }
inline uint32_t micros() { return simNowMs * 1000; }
inline void delay(uint32_t ms) { simNowMs += ms; }
inline void delayMicroseconds(uint32_t) {}
inline void yield() {}
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline int digitalRead(int p) { return (p >= 0 && p < 64 && simPins[p]) ? LOW : HIGH; }
inline int analogRead(int) { return 2400; }
inline long random(long a, long b) { return a + (b > a ? rand() % (b - a) : 0); }
inline long random(long b) { return b > 0 ? rand() % b : 0; }
inline long map(long x, long a, long b, long c, long d) { return (x - a) * (d - c) / (b - a) + c; }

inline double ledcSetup(int, double f, int) { return f; }
inline void ledcAttachPin(int, int) {}
inline void ledcDetachPin(int) {}
inline void ledcWrite(int, uint32_t) {}

class EspClass { public: uint32_t getFreeHeap() { return 187 * 1024; } uint32_t getHeapSize() { return 300 * 1024; } void restart() { exit(0); }
  uint32_t getFlashChipSize() { return 4 << 20; } uint32_t getCpuFreqMHz() { return 240; } };
extern EspClass ESP;
float temperatureRead();

// FreeRTOS — лише те, що використовує інтерфейс
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(x) (x)
inline void vTaskDelay(TickType_t t) { simNowMs += t; }

class String {
 public:
  std::string s;
  String() {}
  String(const char* c) : s(c ? c : "") {}
  String(const std::string& c) : s(c) {}
  String(int v) : s(std::to_string(v)) {}
  String(unsigned v) : s(std::to_string(v)) {}
  String(long v) : s(std::to_string(v)) {}
  String(unsigned long v) : s(std::to_string(v)) {}
  String(float v, int d = 2) { char b[32]; snprintf(b, 32, "%.*f", d, v); s = b; }
  const char* c_str() const { return s.c_str(); }
  unsigned length() const { return s.size(); }
  String& operator+=(const String& o) { s += o.s; return *this; }
  String& operator+=(const char* o) { s += o; return *this; }
  String& operator+=(char c) { s += c; return *this; }
  bool operator==(const char* o) const { return s == o; }
  bool operator==(const String& o) const { return s == o.s; }
  bool operator!=(const char* o) const { return s != o; }
  char operator[](unsigned i) const { return i < s.size() ? s[i] : 0; }
  int indexOf(char c, unsigned from = 0) const { auto p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const char* c, unsigned from = 0) const { auto p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(char c) const { auto p = s.rfind(c); return p == std::string::npos ? -1 : (int)p; }
  String substring(unsigned a, unsigned b = 0xFFFFFFFF) const { if (a > s.size()) return String(); return String(s.substr(a, b == 0xFFFFFFFF ? std::string::npos : b - a)); }
  bool startsWith(const char* p) const { return s.rfind(p, 0) == 0; }
  bool endsWith(const char* p) const { size_t n = strlen(p); return s.size() >= n && s.compare(s.size() - n, n, p) == 0; }
  void trim() { size_t a = s.find_first_not_of(" \t\r\n"); size_t b = s.find_last_not_of(" \t\r\n"); s = a == std::string::npos ? "" : s.substr(a, b - a + 1); }
  void toLowerCase() { for (auto& c : s) c = tolower(c); }
  void remove(unsigned i) { if (i < s.size()) s.erase(i); }
  int toInt() const { return atoi(s.c_str()); }
  float toFloat() const { return atof(s.c_str()); }
};
inline String operator+(const String& a, const String& b) { return String(a.s + b.s); }
inline String operator+(const String& a, const char* b) { return String(a.s + b); }
inline String operator+(const char* a, const String& b) { return String(std::string(a) + b.s); }

class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t* b, size_t n) { size_t r = 0; while (n--) r += write(*b++); return r; }
  size_t print(const char* s) { size_t n = 0; while (*s) n += write((uint8_t)*s++); return n; }
  size_t print(const String& s) { return print(s.c_str()); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(int v, int base = DEC) { char b[24]; snprintf(b, 24, base == HEX ? "%X" : "%d", v); return print(b); }
  size_t print(unsigned v, int base = DEC) { char b[24]; snprintf(b, 24, base == HEX ? "%X" : "%u", v); return print(b); }
  size_t print(long v, int base = DEC) { char b[24]; snprintf(b, 24, base == HEX ? "%lX" : "%ld", v); return print(b); }
  size_t print(unsigned long v, int base = DEC) { char b[24]; snprintf(b, 24, base == HEX ? "%lX" : "%lu", v); return print(b); }
  size_t print(double v, int d = 2) { char b[32]; snprintf(b, 32, "%.*f", d, v); return print(b); }
  size_t println() { return print("\n"); }
  template <class T> size_t println(T v) { return print(v) + println(); }
};

class HardwareSerial : public Print {
 public:
  void begin(unsigned long) {}
  size_t write(uint8_t c) override { fputc(c, stderr); return 1; }
  void printf(const char* f, ...) {}
  operator bool() const { return true; }
};
extern HardwareSerial Serial;
