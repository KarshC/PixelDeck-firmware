// lyrics_net.cpp - synced lyrics from LRCLIB (https://lrclib.net, free, no API key).
//
// Lookup order:
//  1) /api/get with exact title + artist + album + duration (LRCLIB matches duration within ~2 s)
//  2) /api/search with a cleaned title ("Song - Remastered 2011" -> "Song"), then we pick the
//     result whose duration is within 3 s of Spotify's, preferring synced lyrics.
// Being strict about duration is what stops the wrong version's lyrics from showing up.
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "net.h"
#include "net_tls.h"
#include "tls_roots.h"

static int lrclibGet(const String &url, String &body) {
  WiFiClientSecure client;
  deckPin(client, ROOT_GTS_R4);  // lrclib.net sits behind the same CA as ipwho.is
  HTTPClient http;
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(8000);
  http.setTimeout(15000);
  if (!http.begin(client, url)) return -1;
  http.setUserAgent("PixelDeck/1.0 (ESP32 desk display)");  // LRCLIB asks clients to identify themselves
  int code = http.GET();
  if (code == 200) body = http.getString();
  http.end();
  DLOG("[lyrics] %d  %s\n", code, url.c_str());
  return code;
}

static LyricKind fromRecord(JsonVariantConst rec, uint32_t durationMs, LyricLine *out, int maxLines, int &count) {
  count = 0;
  if (rec["instrumental"] | false) return LK_INSTRUMENTAL;
  const char *synced = rec["syncedLyrics"] | (const char *)nullptr;
  if (synced && synced[0]) {
    count = parseLRC(synced, out, maxLines);
    if (count > 0) return LK_SYNCED;
  }
  const char *plain = rec["plainLyrics"] | (const char *)nullptr;
  if (plain && plain[0]) {
    count = splitPlainLyrics(plain, durationMs, out, maxLines);
    if (count > 0) return LK_PLAIN;
  }
  return LK_NOTFOUND;
}

LyricKind fetchLyrics(const TrackInfo &t, LyricLine *out, int maxLines, int &count) {
  count = 0;
  static char eTitle[600], eArtist[400], eAlbum[600];
  urlEncode(t.title, eTitle, sizeof(eTitle));
  urlEncode(t.firstArtist, eArtist, sizeof(eArtist));
  urlEncode(t.album, eAlbum, sizeof(eAlbum));
  unsigned durS = (t.durationMs + 500) / 1000;
  bool networkTrouble = false;

  // 1) exact match
  String body;
  String url = String("https://lrclib.net/api/get?track_name=") + eTitle + "&artist_name=" + eArtist +
               "&album_name=" + eAlbum + "&duration=" + durS;
  int code = lrclibGet(url, body);
  if (code == 200) {
    JsonDocument filter;
    filter["instrumental"] = true;
    filter["syncedLyrics"] = true;
    filter["plainLyrics"] = true;
    JsonDocument doc(&gSpiAlloc);
    if (!deserializeJson(doc, body, DeserializationOption::Filter(filter))) {
      LyricKind k = fromRecord(doc.as<JsonVariantConst>(), t.durationMs, out, maxLines, count);
      if (k != LK_NOTFOUND) return k;
    }
  } else if (code != 404) {
    networkTrouble = true;
  }

  // 2) fuzzy search with a cleaned-up title
  static char clean[200];
  cleanTitle(t.title, clean, sizeof(clean));
  urlEncode(clean, eTitle, sizeof(eTitle));
  body = "";
  url = String("https://lrclib.net/api/search?track_name=") + eTitle + "&artist_name=" + eArtist;
  code = lrclibGet(url, body);
  if (code != 200) return networkTrouble || code != 404 ? LK_ERROR : LK_NOTFOUND;

  JsonDocument filter;
  filter[0]["duration"] = true;
  filter[0]["instrumental"] = true;
  filter[0]["syncedLyrics"] = true;
  filter[0]["plainLyrics"] = true;
  JsonDocument doc(&gSpiAlloc);
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return LK_ERROR;
  body = "";  // free the raw text (can be 100+ KB)

  // score: synced & close duration > plain/instrumental & close duration
  JsonVariantConst best;
  int bestScore = 0;
  for (JsonVariantConst r : doc.as<JsonArrayConst>()) {
    float d = r["duration"] | 0.0f;
    float diff = fabsf(d - t.durationMs / 1000.0f);
    if (diff > 3.0f) continue;
    const char *s = r["syncedLyrics"] | "";
    const char *p = r["plainLyrics"] | "";
    int score = s[0] ? 3 : (r["instrumental"] | false) ? 2 : p[0] ? 1 : 0;
    if (score > bestScore) { bestScore = score; best = r; }
  }
  if (!bestScore) return LK_NOTFOUND;
  return fromRecord(best, t.durationMs, out, maxLines, count);
}
