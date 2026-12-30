// Voltix — інтернет-сервіси (працюють у фоновій задачі, інтерфейс не чекає)
//   Погода:  Open-Meteo (без ключа); місто — з налаштувань або за IP
//   Валюти:  НБУ (bank.gov.ua), офіційний курс
//   Мій IP:  ip-api.com
//   Ping:    час відповіді HTTP-сервера (5 спроб)
#pragma once
#include <Arduino.h>

enum InetJob : uint8_t { IJ_WEATHER = 0, IJ_RATES, IJ_IPINFO, IJ_PING, IJ_APP, IJ_WEB, IJ_SHOP, IJ_COUNT };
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

void inetBegin();                  // показати дані, збережені минулого разу (Ultra)
uint32_t inetAgeMin(InetJob j);    // скільки хвилин збереженим даним (0 — свіжі або невідомо)
void inetRequest(InetJob j);       // поставити в чергу (повторний виклик під час роботи ігнорується)
InetStatus inetStatus(InetJob j);
const char* inetError(InetJob j);

// Довільний запит: IJ_APP — власні програми, IJ_WEB — вбудовані екрани (web_tools.cpp); відповідь до 48 КБ. IJ_SHOP — ігри Arduboy, до 128 КБ
bool inetFetch(const char* url, InetJob ch = IJ_APP, const char* post = nullptr, size_t n = 0, const char* type = nullptr);   // false — попередній ще йде
const char* inetBody(InetJob ch = IJ_APP); size_t inetBodyLen(InetJob ch = IJ_APP);
extern volatile uint32_t inetGot;      // скільки байтів уже прийшло каналом IJ_SHOP
extern volatile bool inetAbort;        // кинути поточне завантаження цим каналом
String urlEncode(const char* s);

// Опис погоди і значок 16×16 за кодом WMO
const char* weatherText(int code);
const uint8_t* weatherIcon(int code, bool day = true);
