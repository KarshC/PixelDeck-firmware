// net.h - everything that talks to the internet. Runs as a FreeRTOS task on core 0.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "deck_types.h"
#include "shared.h"

void netStart();  // starts the background task (Wi-Fi, Spotify polling, art, lyrics)

// ---- internal pieces, split across spotify.cpp / lyrics_net.cpp / art.cpp

// What Spotify says is playing (raw UTF-8, straight from the API).
struct TrackInfo {
  PlayKind kind = PK_NOTHING;
  bool isPlaying = false;
  uint32_t progressMs = 0, durationMs = 0;
  char id[64] = "";
  char title[200] = "";
  char artists[200] = "";      // "A, B, C" for display
  char firstArtist[120] = "";  // for the lyrics lookup
  char album[200] = "";
  char artUrl[200] = "";       // smallest cover image >= 64 px
};

void spotifyBegin();
bool spotifyEnsureToken();                                              // false = no usable token
int spotifyNowPlaying(TrackInfo &t, uint32_t &sampleMs, uint32_t &retryAfterS);  // HTTP status
int spotifyCommand(DeckCmd cmd, uint32_t &retryAfterS);                 // HTTP status

LyricKind fetchLyrics(const TrackInfo &t, LyricLine *out, int maxLines, int &count);
bool fetchArt(const char *url, uint16_t *out64, uint32_t budgetMs);

// Current conditions from Open-Meteo for the given coordinates. False leaves everything
// untouched. utcOffset is only written when the reply carried a plausible one, so pass it
// pre-set to a sentinel and check whether it moved.
bool fetchWeather(float lat, float lon, int16_t &temp, uint8_t &code, bool &isDay,
                  long &utcOffset);

// Where the deck is, from an IP geolocation lookup (geo.cpp). `place` receives a town name
// safe to print, or "" if none survived checking; the coordinates are the part that matters.
// False leaves the arguments untouched.
bool fetchGeo(float &lat, float &lon, char *place, size_t placeSize);

// The two above are the only requests the deck authenticates; see net_tls.h for what that
// means and net_tls.cpp for how.

// ArduinoJson allocator that keeps big JSON documents in PSRAM.
struct SpiRamAllocator : ArduinoJson::Allocator {
  void *allocate(size_t n) override;
  void deallocate(void *p) override;
  void *reallocate(void *p, size_t n) override;
};
extern SpiRamAllocator gSpiAlloc;
