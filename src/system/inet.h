// Voltix — інтернет-сервіси (працюють у фоновій задачі, інтерфейс не чекає)
//   Погода:  Open-Meteo (без ключа); місто — з налаштувань або за IP
//   Валюти:  НБУ (bank.gov.ua), офіційний курс
//   Мій IP:  ip-api.com
//   Ping:    час відповіді HTTP-сервера (5 спроб)
#pragma once
#include <Arduino.h>

enum InetJob : uint8_t { IJ_WEATHER = 0, IJ_RATES, IJ_IPINFO, IJ_PING, IJ_TEST, IJ_APP, IJ_WEB, IJ_SHOP, IJ_COUNT };
enum InetStatus : uint8_t { IS_IDLE, IS_BUSY, IS_OK, IS_ERROR };

struct WeatherDay { char wd[4]; int8_t code; int8_t tmax, tmin; uint8_t pop; };
struct WeatherData {
  bool valid = false;
  char city[32] = "";
  float temp = 0, feels = 0, wind = 0;
  int hum = 0, code = 0, pressure = 0;
  bool isDay = true;
  int8_t hourly[24] = {};          // температура на 24 год від поточної
  int8_t hourlyCode[24] = {};
  uint8_t hourNow = 0;
  WeatherDay days[7];
  int nDays = 0;
  uint32_t fetchedAt = 0;
};
struct RateItem { char cc[4]; char name[24]; float rate; };
struct RatesData { bool valid = false; char date[12] = ""; RateItem r[8]; int n = 0; };
struct IpData { bool valid = false; char ip[40] = "", isp[40] = "", city[32] = "", country[32] = "", tz[32] = ""; float lat = 0, lon = 0; };
struct PingData { bool valid = false; int ms[5] = {}; int n = 0, avg = 0, fails = 0; char host[32] = ""; };

extern WeatherData inetWeather;
extern RatesData inetRates;
extern IpData inetIp;
extern PingData inetPing;
// Перевірка зв'язку по кроках: Wi-Fi → адреса (DNS) → інтернет → шифрування → швидкість
enum : uint8_t { NT_WAIT, NT_RUN, NT_OK, NT_FAIL };
struct NetTest { volatile uint8_t st[5] = {}; volatile int val[5] = {}; volatile int code = 0; volatile bool done = false; };      // val: дБм, мс, мс, мс, КБ/с
extern NetTest inetTest;

void inetBegin();                  // показати дані, збережені минулого разу (Ultra)
uint32_t inetAgeMin(InetJob j);    // скільки хвилин збереженим даним (0 — свіжі або невідомо)
void inetRequest(InetJob j);       // поставити в чергу (повторний виклик під час роботи ігнорується)
InetStatus inetStatus(InetJob j);
const char* inetError(InetJob j);
const char* inetDoing(InetJob j, uint32_t& ms);         // що саме зараз робиться і скільки вже триває

// Довільний запит: IJ_APP — власні програми, IJ_WEB — вбудовані екрани (web_tools.cpp); відповідь до 48 КБ. IJ_SHOP — ігри Arduboy, до 128 КБ
bool inetFetch(const char* url, InetJob ch = IJ_APP, const char* post = nullptr, size_t n = 0, const char* type = nullptr);   // false — попередній ще йде
const char* inetBody(InetJob ch = IJ_APP); size_t inetBodyLen(InetJob ch = IJ_APP);
void inetToFile(const char* path);      // відповідь на наступний запит IJ_WEB лягає просто у файл, шматками: пам'яті під неї не треба
void inetFree(InetJob ch);             // відповідь прочитано — звільнити пам'ять
extern volatile uint32_t inetGot, inetSize;      // скільки байтів уже прийшло каналом IJ_SHOP і скільки їх усього (0 — сервер не сказав)
extern volatile bool inetAbort;        // кинути поточне завантаження цим каналом
// Наступний запит каналом IJ_SHOP — одразу у файл: на диск пише та сама фонова задача, екран не чекає. good — чи файл цілий
void inetSaveTo(const char* path, bool (*good)(const char*, size_t));      // пише в тимчасовий файл поруч і лише цілий ставить на місце
bool inetStore();                      // відповідь уже в пам'яті (качали наперед) — лише записати її туди, куди скаже inetSaveTo(); false — канал зайнятий
extern volatile uint32_t inetSaved;    // скільки байтів уже на диску
String urlEncode(const char* s);

// ── Що саме пішло не так ─────────────────────────────────────────────────────
// Запит має кроки: знайти адресу сервера (DNS) → з'єднатись → домовитись про шифрування → отримати відповідь.
// Код каже, на якому зірвалось: < 0 — свої та HTTPClient (−1…−11), решта — відповідь сервера (404, 503…).
enum : int { NE_DNS = -20, NE_TCP = -21, NE_TLS = -22, NE_MEM = -23, NE_NONET = -24, NE_LOGIN = -25, NE_CUT = -26, NE_FILE = -27, NE_DISK = -28, NE_BIG = -100, NE_URL = -101 };
const char* netWhy(int code, char* b, size_t n);        // те саме словами, до 39 літер
int netBlame(int code);                                 // сервер мовчить — він сам чи весь інтернет? Повертає code, NE_NONET або NE_LOGIN
struct NetRec { uint32_t at; char host[30]; int16_t code; uint16_t dns, link, all; uint32_t bytes; int16_t tls; bool warm; };      // один запит: коли, куди, чим скінчився, мс на кожен крок
const NetRec* netRec(int i);                            // i-й з кінця (0 — останній); nullptr — більше немає
void netNote(const char* host, int code, uint32_t dns, uint32_t link, uint32_t all, uint32_t bytes, int tls = 0, bool warm = false);
class WiFiClient; class WiFiClientSecure;
int netLink(WiFiClientSecure* tls, WiFiClient* plain, const char* host, uint16_t port, uint32_t ms, uint32_t* dnsMs = nullptr, uint32_t* linkMs = nullptr, int* tlsErr = nullptr);      // 0 — з'єднано, інакше NE_…

// Опис погоди і значок 16×16 за кодом WMO
const char* weatherText(int code);
const uint8_t* weatherIcon(int code, bool day = true);
