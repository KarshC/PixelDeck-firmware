// net.cpp - the background network task (runs on core 0, the UI runs on core 1).
//
// Loop:  keep Wi-Fi up -> keep a Spotify token -> wait for (a button press OR the next poll time)
//        -> poll "currently playing" -> on a new song, fetch cover art and lyrics.
//
// A new song is published in one go - title, artist, cover and the colour the screen leans
// toward - because the UI repaints the whole screen when the palette moves, and doing that
// twice per song is something you can see. So the cover is fetched first, on a deadline, and
// everything lands together.
// Button presses arrive through a FreeRTOS queue, so a tap is sent to Spotify immediately
// instead of waiting for the next poll.
#include <WiFi.h>
#include <limits.h>
#include <stdlib.h>
#include <time.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include "net.h"
#include "surface.h"  // deckAlloc
#include "geo_util.h"
#include "net_tls.h"  // deckClockUsable
#include "app_secrets.h"

// ---------------------------------------------------------------- remembering the AP
// Joining a network normally means scanning every channel for it, which on a weak signal
// took over six seconds on this board against under two on a strong one. The channel and
// the access point's address rarely change, so they are kept in flash and tried directly,
// falling back to a normal scan when that AP doesn't answer - you moved the deck, the
// router changed channel, or you are on a different network entirely.
static Preferences wifiPrefs;
// Cleared when a remembered AP doesn't answer, so a router that moved channel costs five
// seconds once rather than on every retry. Kept in RAM rather than erased from flash: a
// reboot should try again, in case the AP was only briefly away.
static bool hintWorthTrying = true;

struct ApHint {
  uint32_t ssidFingerprint;  // so a new WIFI_SSID doesn't inherit the old network's AP
  uint8_t channel;
  uint8_t bssid[6];
};

static uint32_t fingerprintOf(const char *s) {
  uint32_t h = 2166136261u;
  while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
  return h;
}

// Written only when it actually changes: an NVS write is a flash write, and that stalls the
// PSRAM the display is reading out of.
static void rememberAp() {
  ApHint fresh;
  memset(&fresh, 0, sizeof(fresh));  // zero the padding too, so the compare below is honest
  fresh.ssidFingerprint = fingerprintOf(WIFI_SSID);
  fresh.channel = (uint8_t)WiFi.channel();
  const uint8_t *bssid = WiFi.BSSID();
  if (!bssid || fresh.channel < 1) return;
  memcpy(fresh.bssid, bssid, 6);

  ApHint old;
  memset(&old, 0, sizeof(old));
  if (wifiPrefs.getBytes("ap", &old, sizeof(old)) == sizeof(old) &&
      memcmp(&old, &fresh, sizeof(fresh)) == 0)
    return;
  wifiPrefs.putBytes("ap", &fresh, sizeof(fresh));
  DLOG("[wifi] remembered this access point for next time\n");
}

static char lastTrackId[64] = "";
static uint32_t nextPollAt = 0;
static uint32_t lastActiveMs = 0;  // when the music was last playing, or the deck last touched
static int failStreak = 0;
static LyricLine *lyricScratch = nullptr;
static uint16_t *artScratch = nullptr;

// ------------------------------------------------------------------- where we are, and when
// Starts at whatever config.h says and is replaced once the lookup answers, so the weather
// works from the first poll either way.
static float gLat = DECK_LAT, gLon = DECK_LON;

// The POSIX zone string currently in force, so a Wi-Fi reconnect can put it back: connectWiFi
// calls configTzTime, which resets TZ to DECK_TZ underneath us.
static char gZone[24] = "";

// False while the clock is right in UTC but the deck doesn't yet know which zone to show it
// in. Nothing to wait for when the zone comes from config.h - nor when the weather is switched
// off, since the offset arrives with the weather and so is never coming.
static bool zoneResolved = !DECK_TZ_AUTO || WEATHER_REFRESH_MS == 0;

static void applyZone(const char *tz) {
  setenv("TZ", tz, 1);
  tzset();
}

static void applyUtcOffset(long seconds) {
  char tz[24];
  if (!geoTzFromOffset(seconds, tz, sizeof(tz))) return;  // range-checked already, but cheap
  zoneResolved = true;
  if (!strcmp(tz, gZone)) return;                         // same as last time: nothing to do
  strlcpy(gZone, tz, sizeof(gZone));
  applyZone(tz);
  DLOG("[time] zone is %s (UTC offset %ld s)\n", tz, seconds);
}

static bool connectWiFi() {
  setStatus(ST_WIFI, WIFI_SSID);
  DLOG("[wifi] connecting to %s\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // lower latency for button presses
  WiFi.disconnect();
  uint32_t began = millis();

  // Straight to the access point we used last time, if we know it.
  ApHint hint;
  memset(&hint, 0, sizeof(hint));
  bool haveHint = WIFI_REMEMBER_AP && hintWorthTrying &&
                  wifiPrefs.getBytes("ap", &hint, sizeof(hint)) == sizeof(hint) &&
                  hint.ssidFingerprint == fingerprintOf(WIFI_SSID) && hint.channel >= 1 &&
                  hint.channel <= 14;
  if (haveHint) {
    DLOG("[wifi] trying the remembered access point on channel %u\n", (unsigned)hint.channel);
    WiFi.begin(WIFI_SSID, WIFI_PASS, hint.channel, hint.bssid);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_HINT_MS) vTaskDelay(pdMS_TO_TICKS(100));
    if (WiFi.status() != WL_CONNECTED) {
      DLOG("[wifi] it didn't answer, so scanning for the network instead\n");
      hintWorthTrying = false;
      WiFi.disconnect();
    }
  }

  if (WiFi.status() != WL_CONNECTED) {  // the ordinary way: scan every channel for the SSID
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) vTaskDelay(pdMS_TO_TICKS(250));
  }

  if (WiFi.status() == WL_CONNECTED) {
    // The access point is named as well as the network: if this changes between boots, the
    // remembered one will keep missing and WIFI_REMEMBER_AP is worth turning off.
    const uint8_t *ap = WiFi.BSSID();
    DLOG("[wifi] connected in %u ms, IP %s, signal %d dBm, AP %02X:%02X:%02X:%02X:%02X:%02X ch %d\n",
         (unsigned)(millis() - began), WiFi.localIP().toString().c_str(), WiFi.RSSI(),
         ap ? ap[0] : 0, ap ? ap[1] : 0, ap ? ap[2] : 0, ap ? ap[3] : 0, ap ? ap[4] : 0,
         ap ? ap[5] : 0, WiFi.channel());
    hintWorthTrying = true;
    rememberAp();
    configTzTime(DECK_TZ, "pool.ntp.org", "time.nist.gov");  // for the sleep clock
    // That call just reset TZ to DECK_TZ. If the deck had already worked out where it is, put
    // the real zone back, or a reconnect would quietly move the clock.
    if (gZone[0]) applyZone(gZone);
    return true;
  }
  char msg[96];
  wl_status_t st = WiFi.status();
  if (st == WL_NO_SSID_AVAIL)
    snprintf(msg, sizeof(msg), "Can't see \"%s\". It must be 2.4 GHz and in range. Retrying...", WIFI_SSID);
  else if (st == WL_CONNECT_FAILED)
    snprintf(msg, sizeof(msg), "\"%s\" refused to connect. Check WIFI_PASS. Retrying...", WIFI_SSID);
  else
    snprintf(msg, sizeof(msg), "Still can't join \"%s\" (code %d). Retrying...", WIFI_SSID, (int)st);
  DLOG("[wifi] %s\n", msg);
  setStatus(ST_WIFI_FAIL, msg);
  vTaskDelay(pdMS_TO_TICKS(8000));
  return false;
}

// Downloads the cover into artScratch and works out the colour the screen should lean
// toward. Nothing is published here: the results wait in these three, to go out with the
// rest of the track change. Walking the 4096 pixels twice belongs on this task, not on the
// UI thread, and this is the only place that can say out loud what it found.
static bool artReady = false, artColourReady = false, artIsDark = false;
static uint16_t artColourValue = 0;

static void prepareArt(const TrackInfo &t) {
  artReady = t.artUrl[0] && fetchArt(t.artUrl, artScratch, ART_BUDGET_MS);
  artColourValue = 0;
  artColourReady = artReady && dominantColour(artScratch, &artColourValue);
  // The hue comes from one vivid region, but whether the deck goes light or dark should
  // come from the artwork as a whole - otherwise a dark sleeve with one bright detail on it
  // would light the whole screen up.
  artIsDark = artReady && coverLuma(artScratch) < 110;
  if (!t.artUrl[0]) return;
  if (!artReady)
    DLOG("[art] no cover this time: the pet's own palette it is\n");
  else if (artColourReady)
    DLOG("[art] cover colour #%02X%02X%02X\n", (artColourValue >> 11) * 255 / 31,
         ((artColourValue >> 5) & 63) * 255 / 63, (artColourValue & 31) * 255 / 31);
  if (artReady) DLOG("[art] cover is %s overall\n", artIsDark ? "dark" : "light");
  else
    DLOG("[art] no strong colour on this cover: keeping the pet's own palette\n");
}

static void loadLyrics(const TrackInfo &t) {
  int count = 0;
  LyricKind k = fetchLyrics(t, lyricScratch, MAX_LYRIC_LINES, count);
  // Did the words survive the fold? A Kanji or Chinese song comes back with nothing the
  // pixel font can spell, and then the panel hums instead of pretending to show lyrics.
  int unspellable = 0, withText = 0;
  for (int i = 0; i < count; ++i)
    if (lyricScratch[i].text[0]) {
      ++withText;
      if (foldIsUnreadable(lyricScratch[i].text)) ++unspellable;
    }
  bool mostly = withText > 0 && unspellable * 2 > withText;
  DLOG("[lyrics] kind %d, %d lines (%d of %d unspellable%s)\n", (int)k, count, unspellable, withText,
       mostly ? ", humming" : "");
  Locker l;
  if (strcmp(g.trackId, t.id) != 0) return;
  memcpy(g.lyrics, lyricScratch, sizeof(LyricLine) * count);
  g.lyricCount = count;
  g.lyricKind = k;
  g.lyricsUnreadable = mostly;
  g.lyricsVersion++;
}

static void pollNowPlaying() {
  static TrackInfo t;  // ~1 KB: static keeps it off the task stack
  uint32_t sample = 0, retryAfter = 0;
  bool settingUp = g.status != ST_OK;  // only the network task writes status, so this read is safe
  if (settingUp) DLOG("[spotify] asking what's playing...\n");
  uint32_t asked = millis();
  int code = spotifyNowPlaying(t, sample, retryAfter);
  uint32_t took = millis() - asked;

  // Report the first few polls whatever happens, and any slow one after that. Once the
  // screen settles on "nothing playing" this is the only way to tell apart a request that
  // failed, one that was refused, and Spotify genuinely reporting silence. The time taken
  // is also the answer to whether a faster poll rate is affordable: most of it is the TLS
  // handshake, which keep-alive would remove.
  // Free internal RAM rides along because the keep-alive connection holds its TLS buffers
  // open between polls: if that ever leaks, this is the number that drifts.
  static int logged = 0;
  if (settingUp || logged < 6 || took > 1500) {
    if (logged < 100) ++logged;
    DLOG("[spotify] HTTP %d in %u ms (stack left %u, internal RAM free %u)\n", code, (unsigned)took,
         (unsigned)uxTaskGetStackHighWaterMark(nullptr),
         (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  }
  if (code == 204) {  // a state, not a fault - but it has causes worth naming, once
    static bool explained = false;
    if (!explained) {
      explained = true;
      DLOG("[spotify] 204 means no active device. Spotify only reports a phone that is the\n"
           "          active device and is not in a private session - open Spotify there and\n"
           "          play something for a few seconds, then watch this log.\n");
    }
  }
  uint32_t now = millis();

  if (code == 200 || code == 204) {
    if (failStreak || settingUp) DLOG("[spotify] now-playing OK (HTTP %d)\n", code);
    failStreak = 0;
    bool changed = strcmp(t.id, lastTrackId) != 0;
    // Fetch the cover before anything is published, so the new song and its colours appear
    // in the same frame. estimatePositionLocked() works from sampleMs, so the delay does
    // not put the lyrics out of step.
    if (changed) prepareArt(t);
    {
      Locker l;
      g.status = ST_OK;
      g.statusMsg[0] = 0;
      g.kind = t.kind;
      g.isPlaying = t.isPlaying;
      g.progressMs = t.progressMs;
      g.sampleMs = sample;
      g.durationMs = t.durationMs;
      if (changed) {
        strlcpy(g.trackId, t.id, sizeof(g.trackId));
        asciiFold(t.title, g.title, sizeof(g.title));
        asciiFold(t.artists, g.artist, sizeof(g.artist));
        g.trackVersion++;
        if (artReady) memcpy(g.art, artScratch, 64 * 64 * 2);
        g.hasArt = artReady;
        g.artColour = artColourValue;
        g.artColourValid = artColourReady;
        g.artDark = artIsDark;
        g.artVersion++;
        g.lyricKind = t.kind == PK_TRACK ? LK_LOADING : LK_NONE;
        g.lyricCount = 0;
        g.lyricsVersion++;
      }
    }
    if (changed) {
      strlcpy(lastTrackId, t.id, sizeof(lastTrackId));
      if (t.id[0]) DLOG("[spotify] now: %s - %s (%u ms)\n", t.title, t.artists, t.durationMs);
      if (t.kind == PK_TRACK) loadLyrics(t);
    }
    // How soon to look again. While something is playing, that's the steady rate; once it
    // stops, the rate decays from the moment it stopped rather than dropping straight to
    // the slow one, so coming back to a paused deck doesn't mean waiting ten seconds.
    if (t.isPlaying) lastActiveMs = millis();
    uint32_t idleFor = millis() - lastActiveMs;
    uint32_t interval = t.isPlaying              ? POLL_PLAYING_MS
                        : idleFor < POLL_QUICK_WINDOW_MS  ? POLL_PLAYING_MS
                        : idleFor < POLL_MEDIUM_WINDOW_MS ? POLL_PAUSED_MS
                                                          : POLL_IDLE_MS;
    static uint32_t loggedInterval = 0;
    if (interval != loggedInterval) {
      loggedInterval = interval;
      DLOG("[spotify] checking every %u ms\n", (unsigned)interval);
    }
    // sooner still if the song is about to end, so the next one shows up promptly
    if (t.isPlaying && t.durationMs > t.progressMs) {
      uint32_t left = t.durationMs - t.progressMs;
      if (left + 400 < interval) interval = left + 400;
    }
    nextPollAt = millis() + interval;
    return;
  }

  if (code == 403) {
    setStatus(ST_AUTH_FAIL, "Spotify said 403. You need Premium, and your account listed in the app's User Management.");
    nextPollAt = now + 30000;
  } else if (code == 429) {
    uint32_t secs = retryAfter < 5 ? 5 : retryAfter;
    showToast("Spotify asked me to slow down. Back in %us.", (unsigned)secs);
    nextPollAt = now + secs * 1000;
  } else if (code == 401) {
    DLOG("[spotify] now-playing: 401 even after a token refresh\n");
    nextPollAt = now + 15000;  // token refresh failed; status already explains why
  } else {
    ++failStreak;
    char msg[96];
    if (code == -2) snprintf(msg, sizeof(msg), "Logged in, but Spotify's reply couldn't be read. Retrying...");
    else if (code < 0) snprintf(msg, sizeof(msg), "Logged in, but can't connect to api.spotify.com (error %d). Retrying...", code);
    else snprintf(msg, sizeof(msg), "Logged in, but Spotify returned HTTP %d for what's playing. Retrying...", code);
    DLOG("[spotify] now-playing failed: %d (attempt %d)\n", code, failStreak);
    if (settingUp) setStatus(ST_API_FAIL, msg);  // say why on the setup screen
    else if (failStreak == 3) showToast("Spotify isn't answering (%d). Still trying...", code);
    nextPollAt = now + 4000;
  }
}

static void runCommand(DeckCmd cmd) {
  lastActiveMs = millis();  // somebody is using it, so stay on the quick rate
  uint32_t retryAfter = 0;
  int code = spotifyCommand(cmd, retryAfter);
  DLOG("[spotify] command %d -> %d\n", (int)cmd, code);
  if (code >= 200 && code < 300) {
    // let Spotify catch up before asking again, or we'd briefly undo the optimistic UI
    nextPollAt = millis() + ((cmd == CMD_PLAY || cmd == CMD_PAUSE) ? 900 : 500);
    return;
  }
  if (code == 404) showToast("No active device. Start Spotify on your phone or PC first.");
  else if (code == 403) showToast("Spotify didn't allow that right now.");
  else if (code == 429) showToast("Too many taps. Spotify needs a breather.");
  else showToast("Couldn't reach Spotify (%d).", code);
  nextPollAt = millis() + 200;  // re-sync the screen with reality
}

// NTP answers a second or two after Wi-Fi comes up, and until it does the clock reads 1970.
// Only the network task writes timeValid, so the unlocked read is safe.
static uint32_t clockSaneAt = 0;

// A pinned certificate is checked against the clock, and the ESP32 boots in 1970, so every
// verified connection has to wait for NTP - normally a second or two after Wi-Fi associates.
// That now includes Spotify, which used to go out immediately.
//
// If NTP never answers the deck says so and keeps waiting, rather than quietly dropping back to
// trusting whoever replies. Blocked NTP would otherwise be a way to turn the pinning off from
// outside, which is the opposite of what it is for.
static bool clockWaitAnnounced = false;
static uint32_t clockWaitSince = 0;

static bool waitingForVerifiableClock() {
  if (!DECK_TLS_VERIFY) return false;
  if (deckClockUsable()) return false;
  if (!clockWaitSince) clockWaitSince = millis();
  if (!clockWaitAnnounced && (millis() - clockWaitSince) > 25000) {
    clockWaitAnnounced = true;
    DLOG("[tls] no NTP answer after 25 s - pinned connections are on hold\n");
    showToast("Waiting for the time. Certificate checks need it first.");
  }
  return true;
}

static void checkClock() {
  if (g.timeValid) return;
  if (!deckClockUsable()) return;  // still 1970, or a figure too silly to be a date
  if (!clockSaneAt) clockSaneAt = millis();
  // With DECK_TZ_AUTO the hour isn't known until a weather reply lands, a second or two later.
  // Waiting for it beats showing the wrong hour and then correcting it in front of you. If it
  // never lands, DECK_TZ takes over rather than leaving the clock blank for good.
  if (!zoneResolved) {
    if ((millis() - clockSaneAt) < 60000) return;
    zoneResolved = true;
    DLOG("[time] no zone from the weather - falling back to DECK_TZ (%s)\n", DECK_TZ);
  }
  Locker l;
  g.timeValid = true;
  DLOG("[time] clock set from NTP\n");
}

// Asked for once every WEATHER_REFRESH_MS, and only ever after a Spotify poll has gone out,
// so the thing you are actually waiting for at boot never queues behind the weather.
static uint32_t nextWeatherAt = 0;

// Asked once per boot and then left alone. The deck only moves when it is unplugged, and
// unplugging it is a reboot, so there is nothing to poll for. A failure backs off towards a
// quarter of an hour and keeps trying, in case the internet simply wasn't there yet; meanwhile
// the weather runs on DECK_LAT/DECK_LON, so nothing is waiting on this.
static bool geoSettled = !DECK_GEO_AUTO;
static uint32_t nextGeoAt = 0;
static uint8_t geoTries = 0;

static void checkGeo() {
  if (geoSettled) return;
  if (nextGeoAt && (int32_t)(nextGeoAt - millis()) > 0) return;
  float lat = 0, lon = 0;
  char place[40] = "";
  if (!fetchGeo(lat, lon, place, sizeof(place))) {
    if (geoTries < 30) ++geoTries;
    uint32_t wait = (uint32_t)geoTries * 30000;
    nextGeoAt = millis() + (wait > 900000 ? 900000 : wait);
    return;
  }
  geoSettled = true;
  gLat = lat;
  gLon = lon;
  nextWeatherAt = 0;  // ask again straight away, now that we know where to ask about
  // `place` is an argument, never the format string - it came off the network and showToast is
  // printf-shaped. geoCleanPlace also strips '%' on the way through, so this is safe twice.
  if (place[0]) showToast("Weather for %s", place);
}

static void checkWeather() {
  if (WEATHER_REFRESH_MS == 0) return;                              // switched off
  if (nextWeatherAt && (int32_t)(nextWeatherAt - millis()) > 0) return;
  int16_t temp = 0;
  uint8_t code = 0;
  bool day = true;
  long offset = LONG_MIN;  // sentinel: fetchWeather only writes a plausible one
  if (!fetchWeather(gLat, gLon, temp, code, day, offset)) {
    nextWeatherAt = millis() + 60000;  // try again in a minute rather than every loop
    return;
  }
  nextWeatherAt = millis() + WEATHER_REFRESH_MS;
  if (DECK_TZ_AUTO && offset != LONG_MIN) applyUtcOffset(offset);
  Locker l;
  g.weatherValid = true;
  g.weatherTemp = temp;
  g.weatherCode = code;
  g.weatherDay = day;
  g.weatherAtMs = millis();
}

static void netTask(void *) {
  lyricScratch = (LyricLine *)deckAlloc(sizeof(LyricLine) * MAX_LYRIC_LINES);
  artScratch = (uint16_t *)deckAlloc(64 * 64 * 2);
  wifiPrefs.begin("wifi", false);
  spotifyBegin();
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      if (!connectWiFi()) continue;
    }
    checkClock();
    if (waitingForVerifiableClock()) {
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }
    if (!spotifyEnsureToken()) {
      vTaskDelay(pdMS_TO_TICKS(15000));
      continue;
    }
    int32_t wait = (int32_t)(nextPollAt - millis());
    if (wait < 0) wait = 0;
    DeckCmd cmd;
    if (xQueueReceive(gCmdQueue, &cmd, pdMS_TO_TICKS(wait)) == pdTRUE) {
      if (cmd == CMD_REFRESH) {
        lastActiveMs = millis();  // a touch: back to the quick rate...
        nextPollAt = millis();    // ...and look right now
      } else {
        runCommand(cmd);
      }
      continue;
    }
    pollNowPlaying();
    checkGeo();
    checkWeather();
  }
}

void netStart() {
  // 32 KB stack: TLS handshakes + JSON parsing are stack-hungry. Priority 1, core 0 (where Wi-Fi lives).
  xTaskCreatePinnedToCore(netTask, "net", 32768, nullptr, 1, nullptr, 0);
}
