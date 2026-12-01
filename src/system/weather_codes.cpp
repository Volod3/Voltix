// Voltix — коди погоди WMO → текст і значок (окремо від мережевого коду,
// щоб екрани можна було перевіряти на стенді tools/uisim)
#include "inet.h"
#include "icons.h"

const char* weatherText(int c) {
  if (c == 0) return "Clear";
  if (c <= 2) return "Partly cloudy";
  if (c == 3) return "Overcast";
  if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 57) return "Drizzle";
  if (c >= 61 && c <= 67) return c >= 66 ? "Freezing rain" : "Rain";
  if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers";
  if (c == 85 || c == 86) return "Snow showers";
  if (c >= 95) return "Thunderstorm";
  return "?";
}

const uint8_t* weatherIcon(int c, bool day) {
  if (c == 0) return day ? ICON_SUN : ICON_STAR;
  if (c <= 2) return ICON_PARTLY;
  if (c == 3) return ICON_CLOUD;
  if (c == 45 || c == 48) return ICON_FOG;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return ICON_SNOW;
  if (c >= 95) return ICON_STORM;
  if (c >= 51) return ICON_RAIN;
  return ICON_CLOUD;
}
