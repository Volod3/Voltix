#pragma once
#include "Arduino.h"
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
extern std::string simFsRoot;
class File {
 public:
  FILE* f = nullptr; DIR* d = nullptr; std::string path, nm; bool dir = false;
  operator bool() const { return f || d; }
  size_t read(uint8_t* b, size_t n) { return f ? fread(b, 1, n, f) : 0; }
  int read() { int c = f ? fgetc(f) : -1; return c; }
  size_t write(const uint8_t* b, size_t n) { return f ? fwrite(b, 1, n, f) : 0; }
  void flush() { if (f) fflush(f); }
  size_t write(uint8_t c) { return f ? fputc(c, f), 1 : 0; }
  size_t print(const char* s) { return f ? fputs(s, f), strlen(s) : 0; }
  size_t println(const char* s = "") { print(s); return print("\n"); }
  size_t print(const String& s) { return print(s.c_str()); }
  size_t println(const String& s) { return println(s.c_str()); }
  size_t print(char c) { return f ? fputc(c, f), 1 : 0; }
  size_t print(int v) { char b[16]; snprintf(b, 16, "%d", v); return print(b); }
  size_t print(uint32_t v) { char b[16]; snprintf(b, 16, "%u", v); return print(b); }
  int printf(const char* f, ...) { if (!this->f) return 0; va_list a; va_start(a, f); int n = vfprintf(this->f, f, a); va_end(a); return n; }
  int available() { if (!f) return 0; long p = ftell(f); fseek(f, 0, SEEK_END); long e = ftell(f); fseek(f, p, SEEK_SET); return (int)(e - p); }
  size_t size() { if (!f) return 0; long p = ftell(f); fseek(f, 0, SEEK_END); long e = ftell(f); fseek(f, p, SEEK_SET); return e; }
  size_t position() { return f ? ftell(f) : 0; }
  bool seek(size_t p) { return f && fseek(f, p, SEEK_SET) == 0; }
  size_t readBytesUntil(char t, char* b, size_t n) { size_t k = 0; int c; while (f && k < n && (c = fgetc(f)) != EOF && c != t) b[k++] = (char)c; return k; }
  String readStringUntil(char t) { std::string r; int c; while (f && (c = fgetc(f)) != EOF && c != t) r += (char)c; return String(r); }
  void close() { if (f) fclose(f); if (d) closedir(d); f = nullptr; d = nullptr; }
  bool isDirectory() const { return dir; }
  const char* name() const { return nm.c_str(); }
  time_t getLastWrite() const { struct stat st; return stat(path.c_str(), &st) == 0 ? st.st_mtime : 0; }
  File openNextFile() {
    File r; if (!d) return r;
    while (dirent* e = readdir(d)) {
      if (e->d_name[0] == '.') continue;
      r.path = path + "/" + e->d_name; r.nm = e->d_name;
      struct stat st; stat(r.path.c_str(), &st);
      if (S_ISDIR(st.st_mode)) { r.dir = true; r.d = opendir(r.path.c_str()); }
      else r.f = fopen(r.path.c_str(), "rb");
      return r;
    }
    return r;
  }
};
class FSClass {
 public:
  bool begin(bool = false) { return true; }
  File open(const String& p, const char* m = "r") { return open(p.c_str(), m); }
  File open(const char* p, const char* m = "r") {
    File r; r.path = simFsRoot + p; const char* s = strrchr(p, '/'); r.nm = s ? s + 1 : p;
    struct stat st;
    if (!strcmp(m, "r") && stat(r.path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) { r.dir = true; r.d = opendir(r.path.c_str()); }
    else r.f = fopen(r.path.c_str(), m[0] == 'w' ? "wb" : m[0] == 'a' ? "ab" : "rb");
    return r;
  }
  bool exists(const char* p) { struct stat st; return stat((simFsRoot + p).c_str(), &st) == 0; }
  bool exists(const String& p) { return exists(p.c_str()); }
  bool remove(const char* p) { return ::remove((simFsRoot + p).c_str()) == 0; }
  bool remove(const String& p) { return remove(p.c_str()); }
  bool rmdir(const char* p) { return ::rmdir((simFsRoot + p).c_str()) == 0; }
  bool mkdir(const char* p) { return ::mkdir((simFsRoot + p).c_str(), 0755) == 0; }
  bool rename(const char* a, const char* b) { return ::rename((simFsRoot + a).c_str(), (simFsRoot + b).c_str()) == 0; }
  bool format() { return true; }
  size_t totalBytes() { return 1408 * 1024; }
  size_t usedBytes() { return 312 * 1024; }
};
extern FSClass LittleFS;
