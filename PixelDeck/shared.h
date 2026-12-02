// shared.h - state shared between the network task (core 0) and the UI loop (core 1).
//
// Think of it like a ViewModel's backing state on Android: the network task is the only
// writer, the UI only reads, and every access holds `g.lock` (a FreeRTOS mutex) so the UI
// never sees a half-written song title. The UI copies what it needs into a Snapshot and
// releases the lock straight away, so drawing never blocks the network and vice versa.
#pragma once
#include <Arduino.h>
#include "deck_types.h"
#include "config.h"

#define MAX_LYRIC_LINES 400

#if DECK_DEBUG
#define DLOG(...) Serial.printf(__VA_ARGS__)
#else
#define DLOG(...) do {} while (0)
#endif

// CMD_REFRESH asks nothing of Spotify's playback - it just means somebody touched the deck,
// so look again now instead of waiting out the current gap between checks.
enum DeckCmd : uint8_t { CMD_PLAY, CMD_PAUSE, CMD_NEXT, CMD_PREV, CMD_REFRESH };

struct Shared {
  SemaphoreHandle_t lock;

  DeckStatus status;
  char statusMsg[96];

  PlayKind kind;
  bool isPlaying;
  char trackId[64];
  char title[TITLE_MAX];       // ASCII-folded for the pixel font
  char artist[TITLE_MAX];
  uint32_t durationMs;
  uint32_t progressMs;         // position Spotify reported...
  uint32_t sampleMs;           // ...and the millis() it was true at
  uint32_t trackVersion;

  bool hasArt;
  uint32_t artVersion;
  bool artColourValid;
  uint16_t artColour;
  bool artDark;
  uint16_t *art;               // 64x64, in PSRAM

  LyricKind lyricKind;
  uint32_t lyricsVersion;
  int lyricCount;
  bool lyricsUnreadable;
  LyricLine *lyrics;           // MAX_LYRIC_LINES, in PSRAM

  bool timeValid;              // NTP has answered at least once

  bool weatherValid;           // a reading has arrived at least once
  uint32_t weatherAtMs;        // millis() it arrived, so buildSnapshot can age it out
  int16_t weatherTemp;
  uint8_t weatherCode;
  bool weatherDay;

  char toast[80];
  uint32_t toastVersion;
};

extern Shared g;
extern QueueHandle_t gCmdQueue;

bool sharedBegin();
void setStatus(DeckStatus st, const char *msg = "");
void showToast(const char *fmt, ...);
uint32_t estimatePositionLocked(uint32_t nowMs);   // caller holds g.lock
void buildSnapshot(Snapshot &s, uint32_t nowMs);   // takes the lock itself

struct Locker {  // RAII lock guard: { Locker l; ...touch g... }
  Locker() { xSemaphoreTake(g.lock, portMAX_DELAY); }
  ~Locker() { xSemaphoreGive(g.lock); }
};
