// geo.cpp - asks the network where the deck is.
//
// There is no GPS on this board and there doesn't need to be. The deck is a thing that sits on
// a desk and only moves when you unplug it, so "where am I" is really "whose Wi-Fi am I on",
// which is the question an IP geolocation service answers. One request per boot.
//
// The service is ipwho.is: free, no API key, no account, and - unlike the free tier of the
// other one worth considering - it answers over HTTPS, so the reply can be authenticated
// rather than merely received. See tls_roots.h for what it is pinned to.
//
// What this knows about you: your IP address, which is the return address on the request and
// which it would see no matter what the request asked for. Nothing else is sent - no account,
// no identifier, no Spotify token, and a deliberately generic User-Agent. If you would rather
// not make the request at all, set DECK_LAT and DECK_LON in config.h and this file never runs.
//
// What it gets wrong: a VPN moves you to wherever the exit node is, and an ordinary connection
// lands you at your ISP's regional hub, which can be tens of kilometres off. The three services
// I compared placed the same address in three different towns about 30 km apart. That is fine
// for a temperature and a time zone and useless for anything finer, which is all this is for.
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "net.h"
#include "net_tls.h"
#include "geo_util.h"
#include "tls_roots.h"

// The whole reply with these fields is about a hundred bytes. The cap is generous rather than
// tight, and deckReadBounded refuses anything past it instead of growing to fit.
#define GEO_REPLY_CAP 512

bool fetchGeo(float &lat, float &lon, char *place, size_t placeSize) {
  // A certificate is checked against the clock, so without NTP every certificate looks expired
  // and this would fail for a reason that has nothing to do with the network. Wait instead.
  if (!deckClockUsable()) {
    DLOG("[geo] waiting for NTP before a verified connection is possible\n");
    return false;
  }

  // Fixed string, no interpolation: nothing the deck has read from anywhere can reach this URL.
  static const char URL[] = "https://ipwho.is/?fields=success,city,latitude,longitude";

  uint32_t started = millis();
  WiFiClientSecure client;
  HTTPClient http;
  if (!deckBeginSecure(http, client, URL, ROOT_GTS_R4)) {
    DLOG("[geo] couldn't open the request\n");
    return false;
  }
  int status = http.GET();
  char body[GEO_REPLY_CAP];
  bool read = status == 200 && deckReadBounded(http, body, sizeof(body));
  http.end();
  if (status != 200) {
    // -1 here is usually the handshake being refused, which with a pinned root means the
    // certificate did not check out. Worth saying plainly: that is the case this exists for.
    DLOG("[geo] HTTP %d%s\n", status,
         status < 0 ? " (connection or certificate refused)" : "");
    return false;
  }
  if (!read) return false;  // deckReadBounded has already said why

  JsonDocument doc;
  if (deserializeJson(doc, body)) {  // NUL-terminated: never the whole buffer, which is
                                     // only written as far as the reply went
    DLOG("[geo] couldn't parse the reply, which began: %.80s\n", body);
    return false;
  }
  if (!(doc["success"] | false)) {
    DLOG("[geo] the service declined to answer\n");
    return false;
  }

  // Nothing below is believed until it has been checked. A latitude is a number from a stranger.
  double la = doc["latitude"] | 1000.0, lo = doc["longitude"] | 1000.0;
  if (!geoCoordsPlausible(la, lo)) {
    DLOG("[geo] implausible coordinates in the reply - ignoring it\n");
    return false;
  }
  lat = (float)la;
  lon = (float)lo;

  // A missing or unusable city name is not a failure: the coordinates are the point, and the
  // name only exists so you can see at a glance that the lookup found the right place.
  if (place && placeSize) {
    const char *raw = doc["city"].is<const char *>() ? doc["city"].as<const char *>() : nullptr;
    if (!geoCleanPlace(raw, place, placeSize)) place[0] = 0;
  }
  DLOG("[geo] %.4f, %.4f%s%s (in %u ms, verified)\n", la, lo,
       (place && place[0]) ? " - " : "", (place && place[0]) ? place : "",
       (unsigned)(millis() - started));
  return true;
}
