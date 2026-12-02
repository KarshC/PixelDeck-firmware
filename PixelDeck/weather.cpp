// weather.cpp - current conditions from Open-Meteo (https://open-meteo.com).
//
// Free, no API key and no account: the location goes in the URL and that is the whole
// arrangement. The reply is about 450 bytes, so unlike the lyrics fetch there is nothing
// worth filtering out of it.
//
// Four values are read. The temperature and the daylight flag are self-explanatory;
// weather_code is a WMO code, the standard two-digit vocabulary for "light drizzle" or
// "thunderstorm with hail". The deck stores the raw number and lets the UI decide what to
// call it and which icon to draw, so the wording lives next to the font that has to fit it.
//
// The fourth is utc_offset_seconds, which arrives free with timezone=auto and is why the deck
// can work out its own time zone without a second service or a zone database. It is the offset
// as it stands right now rather than a rule, so the fifteen-minute refresh is also what carries
// the clock across a daylight-saving change - a quarter of an hour late, at two in the morning.
//
// The connection is pinned to one root CA (see tls_roots.h) and the reply is read into a fixed
// buffer, because "it is only the weather" stops being true the moment a reply can steer the
// clock. Nothing here is believed before it has been range-checked.
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <math.h>
#include "net.h"
#include "net_tls.h"
#include "geo_util.h"
#include "tls_roots.h"

#define WX_REPLY_CAP 1024

// Beyond this something is wrong with the reply, not with the weather. The record extremes are
// -89 C and 57 C (-128 F to 134 F), so this is wide enough to never reject a real reading and
// narrow enough that the figure still fits the strip it is drawn in.
#define WX_TEMP_MIN (-150.0f)
#define WX_TEMP_MAX (150.0f)

bool fetchWeather(float lat, float lon, int16_t &temp, uint8_t &code, bool &isDay,
                  long &utcOffset) {
  if (!deckClockUsable()) return false;  // see the note in geo.cpp
  if (!geoCoordsPlausible(lat, lon)) {
    // Reachable only from hand-set coordinates - the lookup range-checks its own. Worth a line,
    // because a silent nothing is exactly what this would otherwise look like.
    DLOG("[weather] %.4f, %.4f is not a place - check DECK_LAT and DECK_LON\n", (double)lat,
         (double)lon);
    return false;
  }

  // The only things interpolated are two numbers this firmware has already range-checked, so
  // there is no text from anywhere that could change the shape of this URL.
  char url[256];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,weather_code,is_day&temperature_unit=%s&timezone=auto",
           (double)lat, (double)lon, WEATHER_FAHRENHEIT ? "fahrenheit" : "celsius");

  uint32_t started = millis();
  WiFiClientSecure client;
  HTTPClient http;
  if (!deckBeginSecure(http, client, url, ROOT_ISRG_X2)) return false;
  int status = http.GET();
  char body[WX_REPLY_CAP];
  bool read = status == 200 && deckReadBounded(http, body, sizeof(body));
  http.end();
  if (status != 200) {
    DLOG("[weather] HTTP %d%s\n", status,
         status < 0 ? " (connection or certificate refused)" : "");
    return false;
  }
  if (!read) return false;

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    DLOG("[weather] couldn't parse the reply, which began: %.80s\n", body);
    return false;
  }
  JsonObjectConst cur = doc["current"].as<JsonObjectConst>();
  if (cur.isNull() || !cur["temperature_2m"].is<float>()) {
    // A bad latitude or a service change lands here rather than showing a made-up 0 degrees.
    DLOG("[weather] no current conditions in the reply\n");
    return false;
  }
  float t = cur["temperature_2m"].as<float>();
  if (isnan(t) || t < WX_TEMP_MIN || t > WX_TEMP_MAX) {
    DLOG("[weather] implausible temperature in the reply - ignoring it\n");
    return false;
  }
  temp = (int16_t)lroundf(t);
  code = (uint8_t)(cur["weather_code"] | 0);
  isDay = (cur["is_day"] | 1) != 0;

  // Absent on a plain request and present with timezone=auto, so a missing one means the API
  // changed rather than that the deck is at Greenwich. Left alone, and the caller keeps the
  // zone it already had.
  if (doc["utc_offset_seconds"].is<long>()) {
    long off = doc["utc_offset_seconds"].as<long>();
    if (geoOffsetPlausible(off)) utcOffset = off;
    else DLOG("[weather] implausible UTC offset %ld - keeping the current zone\n", off);
  }
  DLOG("[weather] %d%c, code %u, %s (in %u ms, verified)\n", (int)temp,
       WEATHER_FAHRENHEIT ? 'F' : 'C', (unsigned)code, isDay ? "daylight" : "dark",
       (unsigned)(millis() - started));
  return true;
}
