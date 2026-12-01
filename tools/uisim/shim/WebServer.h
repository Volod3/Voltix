#pragma once
#include "Arduino.h"
#include "FS.h"
class WebServer {
 public: WebServer(int) {}
  void begin() {} void stop() {} void handleClient() {}
  template <class... A> void on(A...) {}
  String arg(const char*) { return String(); } bool hasArg(const char*) { return false; }
  void send(int, const char* = nullptr, const String& = String()) {} void sendHeader(const char*, const String&) {}
};
