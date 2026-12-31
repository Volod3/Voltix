// GameOS — веб-сервер приставки: HTTP/1.1 і WebSocket на звичайних сокетах
// ──────────────────────────────────────────────────────────────────────────────
// Бібліотечний WebServer обслуговує одного клієнта за раз і до п'яти секунд чекає на з'єднання, які браузер відкрив
// «про запас», — від цього сторінка й завмирала. Тут усі з'єднання неблокуючі й живуть поруч, а відповіді йдуть у вже
// відкрите з'єднання (keep-alive). Обробники — як у WebServer: arg(), send()…
#pragma once
#include <Arduino.h>
#include <FS.h>
#include "../config.h"
enum : uint8_t { WEB_GET = 1, WEB_POST = 2 };
typedef void (*WebFn)();
class Httpd {
 public:
  void on(const char* path, uint8_t method, WebFn fn);              // тіло запиту (до 32 КБ) — arg("plain")
  // Файл іде просто на диск: where() каже, куди (порожній рядок — уже відповіли помилкою), done() — коли все записано
  void onUpload(const char* path, String (*where)(size_t size), void (*done)(bool ok));
  // Живе з'єднання: open — номер нового клієнта, msg — текст від нього, idle — можна щось надіслати, bye — пішов
  void onSocket(const char* path, void (*open)(int), void (*msg)(int, char*, size_t), void (*idle)(int), void (*bye)(int));
  void onNotFound(WebFn fn) { missing = fn; }
  bool begin(uint16_t port);
  void stop();
  void poll(uint32_t waitMs);                                       // чекає на події не довше waitMs і обслуговує всіх
  // Усередині обробника
  String arg(const char* name); bool hasArg(const char* name);
  void sendHeader(const char* name, const String& value);
  bool fresh(const char* tag);                                      // у браузера вже є саме ця версія — відповіли «304», більше нічого слати не треба
  void send(int code, const char* type, const String& body);
  void sendMem(int code, const char* type, const void* data, size_t n);      // дані мають жити, доки їх не надіслано
  void sendFile(File f, const char* type);                          // з Range: браузер перемотує музику
  void flush();                                                     // дочекатися, доки відповідь піде (перед перезапуском)
  bool socketSend(int id, const uint8_t* data, size_t n, bool text = false);      // false — попереднє ще не пішло
  int  clients() const;
  uint32_t served = 0, refused = 0, dropped = 0;                     // відповіли, не вистачило місця, обірвались
  volatile uint32_t lastMs = 0;                                      // коли востаннє щось просили
 private:
  WebFn missing = nullptr;
};
extern Httpd server;
