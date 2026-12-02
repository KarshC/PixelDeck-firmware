// spotify.cpp - Spotify Web API: token refresh, "what's playing", and playback commands.
//
// Auth model (same as an OAuth client in an Android app):
//   refresh token (long-lived, from get_token.py)  --POST /api/token-->  access token (1 hour)
// Every API call sends "Authorization: Bearer <access token>". On 401 we refresh once and retry.
//
// TLS note: both connections here are pinned - the certificate is checked against the specific
// root CA that signs it, and against the host name asked for, so a machine on your network
// cannot impersonate Spotify. This one matters more than the rest of the deck's traffic: the
// token refresh below carries the refresh token and the client secret, which are the long-lived
// credentials. See tls_roots.h for which roots and why accounts.spotify.com needs two of them.
//
// What pinning does not protect: the refresh token also sits in NVS and in this binary as plain
// text, so anyone who can read the flash can read the token. That needs ESP32 flash encryption,
// not a certificate.
//
// Because a certificate is checked against the clock, nothing here can go out before NTP has
// answered; net.cpp holds the task until it has.
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <base64.h>
#include <esp_heap_caps.h>
#include <time.h>
#include "net.h"
#include "net_tls.h"
#include "tls_roots.h"
#include "app_secrets.h"

SpiRamAllocator gSpiAlloc;
void *SpiRamAllocator::allocate(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
  return p ? p : malloc(n);
}
void SpiRamAllocator::deallocate(void *p) { heap_caps_free(p); }
void *SpiRamAllocator::reallocate(void *p, size_t n) {
  void *q = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM);
  return q ? q : realloc(p, n);
}

static String accessToken;
static uint32_t tokenExpiresAt = 0;      // millis() deadline
static uint32_t savedExpiryUnix = 0;     // wall-clock expiry of a token restored from flash
static bool tokenUnsaved = false;        // refreshed before NTP answered, so not written down yet
static String refreshToken = REFRESH_TOKEN;
static Preferences prefs;

static uint32_t fnv(const char *s) {
  uint32_t h = 2166136261u;
  while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
  return h;
}

void spotifyBegin() {
  // Spotify may hand back a new refresh token when we refresh. We keep the newest one in
  // flash (NVS), tagged with a hash of the one in secrets.h, so pasting a new token into
  // secrets.h always wins over an old saved one.
  prefs.begin("spotify", false);
  uint32_t src = fnv(REFRESH_TOKEN);
  if (prefs.getUInt("rtsrc", 0) == src) {
    String saved = prefs.getString("rt", "");
    if (saved.length() > 20) refreshToken = saved;
  }

  // The access token is good for an hour, but used to be thrown away on every reboot - a
  // TLS round trip to accounts.spotify.com each time, about half a second.
  //
  // It carries its own tag rather than sharing "rtsrc": that one is only written when
  // Spotify hands back a *new* refresh token, which it often never does, so gating this on
  // it meant the token was saved every hour and never once read back. Same effect though -
  // pasting a new REFRESH_TOKEN into secrets.h invalidates the tag and drops the saved
  // access token along with everything else from the old login.
  if (prefs.getUInt("atsrc", 0) == src) {
    String tok = prefs.getString("at", "");
    uint32_t exp = prefs.getUInt("atexp", 0);
    if (tok.length() > 40 && exp) {
      accessToken = tok;
      savedExpiryUnix = exp;
      // Provisional: NTP hasn't answered yet at this point, so there is no way to tell how
      // much life is left. Used optimistically until it can be checked - and a token that
      // turns out to be dead comes back as a 401, which apiRequest already handles by
      // refreshing and retrying once.
      tokenExpiresAt = millis() + 3300000UL;
      DLOG("[spotify] restored the saved access token\n");
    }
  }
}

static bool refreshAccessToken() {
  uint32_t started = millis();
  DLOG("[spotify] refreshing access token...\n");
  WiFiClientSecure client;
  deckPin(client, ROOTS_SPOTIFY_ACCOUNTS);
  HTTPClient http;
  http.setReuse(false);
  // Refused rather than followed: a redirect would carry the Authorization header below to a
  // host the pinned roots were never meant to vouch for.
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  if (!http.begin(client, "https://accounts.spotify.com/api/token")) return false;
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.addHeader("Authorization", "Basic " + base64::encode(String(CLIENT_ID) + ":" + CLIENT_SECRET));
  static char enc[700];
  urlEncode(refreshToken.c_str(), enc, sizeof(enc));
  int code = http.POST(String("grant_type=refresh_token&refresh_token=") + enc);
  String body = code > 0 ? http.getString() : String();
  http.end();

  JsonDocument doc;
  deserializeJson(doc, body);
  if (code == 200 && doc["access_token"].is<const char *>()) {
    accessToken = doc["access_token"].as<const char *>();
    uint32_t expires = doc["expires_in"] | 3600;
    tokenExpiresAt = millis() + (expires > 300 ? expires - 120 : expires / 2) * 1000UL;
    if (doc["refresh_token"].is<const char *>()) {  // rotated: remember it
      refreshToken = doc["refresh_token"].as<const char *>();
      prefs.putString("rt", refreshToken);
      prefs.putUInt("rtsrc", fnv(REFRESH_TOKEN));
      DLOG("[spotify] saved rotated refresh token\n");
    }
    // Keep it, so a reboot inside the hour skips this round trip. Needs the wall clock to
    // write an expiry against; before NTP answers we simply don't save, and the next
    // refresh an hour from now will.
    savedExpiryUnix = 0;  // this token is fresh: nothing left to re-check
    time_t nowUnix = time(nullptr);
    if (nowUnix > 1700000000) {
      prefs.putString("at", accessToken);
      prefs.putUInt("atexp", (uint32_t)nowUnix + (expires > 300 ? expires - 120 : expires / 2));
      prefs.putUInt("atsrc", fnv(REFRESH_TOKEN));
      tokenUnsaved = false;
    } else {
      tokenUnsaved = true;  // no clock yet; spotifyEnsureToken writes it once NTP answers
    }
    DLOG("[spotify] token OK in %u ms (valid %us)\n", (unsigned)(millis() - started), (unsigned)expires);
    return true;
  }

  const char *err = doc["error"] | "";
  const char *desc = doc["error_description"] | "";
  DLOG("[spotify] token refresh failed after %u ms: HTTP %d %s %s (internal RAM free %u)\n",
       (unsigned)(millis() - started), code, err, desc, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  char msg[96];
  if (code == 400 && strcmp(err, "invalid_grant") == 0)
    snprintf(msg, sizeof(msg), "Refresh token rejected. Run get_token.py again and update secrets.h.");
  else if (code == 400 || code == 401)
    snprintf(msg, sizeof(msg), "CLIENT_ID or CLIENT_SECRET looks wrong (%s).", err[0] ? err : "invalid_client");
  else
    snprintf(msg, sizeof(msg), "Couldn't reach accounts.spotify.com (error %d). Retrying.", code);
  setStatus(ST_AUTH_FAIL, msg);
  return false;
}

bool spotifyEnsureToken() {
  // A token restored from flash carries a wall-clock expiry. Once NTP has answered, that
  // says whether it is dead without spending a request to find out - and if it is alive,
  // the provisional deadline above is replaced with the real one.
  if (savedExpiryUnix) {
    time_t nowUnix = time(nullptr);
    if (nowUnix > 1700000000) {
      if ((uint32_t)nowUnix >= savedExpiryUnix) {
        DLOG("[spotify] the saved access token has expired\n");
        accessToken = "";
      } else {
        uint32_t left = savedExpiryUnix - (uint32_t)nowUnix;
        tokenExpiresAt = millis() + left * 1000UL;
        DLOG("[spotify] saved access token is still good for %u s\n", (unsigned)left);
      }
      savedExpiryUnix = 0;
    }
  }

  // The first refresh after power-on happens before NTP has answered, so it had no wall
  // clock to write an expiry against. Without this, a deck that is switched off and on
  // would never find a saved token to reuse - which is the case the saving is for.
  if (tokenUnsaved && accessToken.length()) {
    time_t nowUnix = time(nullptr);
    int32_t leftMs = (int32_t)(tokenExpiresAt - millis());
    if (nowUnix > 1700000000 && leftMs > 60000) {
      prefs.putString("at", accessToken);
      prefs.putUInt("atexp", (uint32_t)nowUnix + (uint32_t)(leftMs / 1000));
      prefs.putUInt("atsrc", fnv(REFRESH_TOKEN));
      tokenUnsaved = false;
      DLOG("[spotify] saved the access token for the next boot\n");
    }
  }

  if (accessToken.length() && (int32_t)(tokenExpiresAt - millis()) > 0) return true;
  {
    Locker l;
    if (g.status != ST_OK) g.status = ST_AUTH;  // don't flash the setup screen on hourly refreshes
  }
  return refreshAccessToken();
}

// One keep-alive HTTPS connection to api.spotify.com, reused for every poll. Measured on
// this board, a poll that re-does the TLS handshake costs about 590 ms and churns a lot of
// heap; on an already-open socket it is a plain GET. Spotify closes idle connections, so
// the loop below reconnects once if the socket has gone away since last time.
static WiFiClientSecure apiClient;
static HTTPClient api;
static bool apiInit = false;

static int apiRequest(const char *method, const char *path, String *body, uint32_t &retryAfterS) {
  if (!apiInit) {
    deckPin(apiClient, ROOT_DIGICERT_G2);
    api.setReuse(true);
    // Redirects refused: this request carries the bearer token.
    api.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    api.setConnectTimeout(8000);
    api.setTimeout(10000);
    apiInit = true;
  }

  bool verbose = g.status != ST_OK;  // log every step until the first success

  for (int attempt = 0; attempt < 2; ++attempt) {
    String url = String("https://api.spotify.com/v1") + path;
    if (!api.begin(apiClient, url)) return -1;
    api.addHeader("Authorization", "Bearer " + accessToken);
    const char *keys[] = {"Retry-After"};
    api.collectHeaders(keys, 1);
    uint32_t t0 = millis();
    int code;
    if (strcmp(method, "GET") == 0) {
      code = api.GET();
    } else {
      api.addHeader("Content-Length", "0");  // Spotify wants it even for empty bodies
      code = api.sendRequest(method, (uint8_t *)nullptr, 0);
    }
    if (code <= 0) {  // connection dropped (Spotify closes idle keep-alives): reconnect once
      DLOG("[spotify] %s %s -> %s (internal RAM free %u, biggest block %u)\n", method, path,
           HTTPClient::errorToString(code).c_str(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
      api.end();
      apiClient.stop();
      continue;
    }
    int size = api.getSize();  // -1 = server didn't say
    if (verbose) DLOG("[spotify]   %s -> HTTP %d in %u ms, body size %d\n", method, code, (unsigned)(millis() - t0), size);
    if (code == 429) retryAfterS = api.header("Retry-After").toInt();
    String payload;
    if (code != 204 && size != 0) payload = api.getString();  // 204 = no body, never wait for one
    api.end();
    if (code >= 400) DLOG("[spotify] %s %s -> HTTP %d: %.200s\n", method, path, code, payload.c_str());
    if (code == 401 && attempt == 0) {  // token expired early: refresh and retry once
      accessToken = "";
      if (!spotifyEnsureToken()) return 401;
      continue;
    }
    if (body) *body = payload;
    return code;
  }
  return -1;
}

int spotifyNowPlaying(TrackInfo &t, uint32_t &sampleMs, uint32_t &retryAfterS) {
  String body;
  uint32_t t0 = millis();
  int code = apiRequest("GET", "/me/player/currently-playing?additional_types=episode", &body, retryAfterS);
  // progress_ms was true somewhere during the request; the midpoint is the best guess.
  sampleMs = t0 + (millis() - t0) / 2;
  t = TrackInfo();
  if (code == 204) return code;  // nothing playing (or private session)
  if (code != 200) return code;

  // A filter keeps only the fields we use; the full response includes long market lists.
  JsonDocument filter;
  filter["is_playing"] = true;
  filter["progress_ms"] = true;
  filter["currently_playing_type"] = true;
  JsonObject item = filter["item"].to<JsonObject>();
  item["id"] = true;
  item["name"] = true;
  item["duration_ms"] = true;
  item["artists"][0]["name"] = true;
  item["album"]["name"] = true;
  item["album"]["images"][0]["url"] = true;
  item["album"]["images"][0]["width"] = true;
  item["show"]["name"] = true;            // podcasts
  item["images"][0]["url"] = true;
  item["images"][0]["width"] = true;

  JsonDocument doc(&gSpiAlloc);
  DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  if (err) {
    DLOG("[spotify] JSON error: %s\n", err.c_str());
    return -2;
  }
  const char *type = doc["currently_playing_type"] | "unknown";
  t.isPlaying = doc["is_playing"] | false;
  t.progressMs = doc["progress_ms"] | 0;
  JsonObjectConst it = doc["item"].as<JsonObjectConst>();
  if (it.isNull()) {
    t.kind = strcmp(type, "ad") == 0 ? PK_AD : PK_NOTHING;
    return 200;
  }
  t.kind = strcmp(type, "episode") == 0 ? PK_EPISODE : PK_TRACK;
  strlcpy(t.id, it["id"] | "", sizeof(t.id));
  strlcpy(t.title, it["name"] | "", sizeof(t.title));
  t.durationMs = it["duration_ms"] | 0;

  JsonArrayConst images;
  if (t.kind == PK_TRACK) {
    for (JsonVariantConst a : it["artists"].as<JsonArrayConst>()) {
      const char *name = a["name"] | "";
      if (!t.firstArtist[0]) strlcpy(t.firstArtist, name, sizeof(t.firstArtist));
      if (t.artists[0]) strlcat(t.artists, ", ", sizeof(t.artists));
      strlcat(t.artists, name, sizeof(t.artists));
    }
    strlcpy(t.album, it["album"]["name"] | "", sizeof(t.album));
    images = it["album"]["images"].as<JsonArrayConst>();
  } else {
    strlcpy(t.artists, it["show"]["name"] | "", sizeof(t.artists));
    images = it["images"].as<JsonArrayConst>();
  }
  // Spotify lists covers biggest-first (640, 300, 64). Take the smallest that's >= 64 px,
  // or failing that the smallest available.
  const char *bestUrl = nullptr, *anyUrl = nullptr;
  int bestW = 1 << 30, anyW = 1 << 30;
  for (JsonVariantConst im : images) {
    int w = im["width"] | 0;
    const char *url = im["url"] | "";
    if (!url[0]) continue;
    if (w < anyW) { anyW = w; anyUrl = url; }
    if (w >= 64 && w < bestW) { bestW = w; bestUrl = url; }
  }
  strlcpy(t.artUrl, bestUrl ? bestUrl : (anyUrl ? anyUrl : ""), sizeof(t.artUrl));
  return 200;
}

int spotifyCommand(DeckCmd cmd, uint32_t &retryAfterS) {
  switch (cmd) {
    case CMD_PLAY: return apiRequest("PUT", "/me/player/play", nullptr, retryAfterS);
    case CMD_PAUSE: return apiRequest("PUT", "/me/player/pause", nullptr, retryAfterS);
    case CMD_NEXT: return apiRequest("POST", "/me/player/next", nullptr, retryAfterS);
    case CMD_PREV: return apiRequest("POST", "/me/player/previous", nullptr, retryAfterS);
  }
  return -1;
}
