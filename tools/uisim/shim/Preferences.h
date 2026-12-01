#pragma once
#include "Arduino.h"
#include <map>
#include <vector>
class Preferences {
 public:
  static std::map<std::string, std::vector<uint8_t>>& db() { static std::map<std::string, std::vector<uint8_t>> m; return m; }
  std::string ns;
  bool begin(const char* n, bool = false) { ns = n; return true; }
  void end() {}
  bool clear() { return true; }
  std::string k(const char* key) { return ns + "/" + key; }
  size_t getBytesLength(const char* key) { auto it = db().find(k(key)); return it == db().end() ? 0 : it->second.size(); }
  size_t getBytes(const char* key, void* b, size_t n) { auto it = db().find(k(key)); if (it == db().end()) return 0; size_t m = min(n, it->second.size()); memcpy(b, it->second.data(), m); return m; }
  size_t putBytes(const char* key, const void* b, size_t n) { db()[k(key)] = std::vector<uint8_t>((const uint8_t*)b, (const uint8_t*)b + n); return n; }
  uint32_t getUInt(const char* key, uint32_t d = 0) { uint32_t v = d; getBytes(key, &v, 4); return v; }
  size_t putUInt(const char* key, uint32_t v) { return putBytes(key, &v, 4); }
  uint8_t getUChar(const char* key, uint8_t d = 0) { uint8_t v = d; getBytes(key, &v, 1); return v; }
  size_t putUChar(const char* key, uint8_t v) { return putBytes(key, &v, 1); }
};
