// deck_types.h - the data the UI reads each frame.
// The network task fills a shared copy of this; the UI thread takes a snapshot
// under a mutex, so the drawing code never sees half-updated data.
#pragma once
#include <stdint.h>
#include "textutil.h"

enum DeckStatus : uint8_t {
  ST_BOOT,        // starting up
  ST_WIFI,        // connecting to Wi-Fi
  ST_WIFI_FAIL,   // can't join Wi-Fi (wrong password, out of range)
  ST_AUTH,        // getting a Spotify access token
  ST_AUTH_FAIL,   // refresh token / client id / secret rejected
  ST_API_FAIL,    // token works, but asking Spotify what's playing keeps failing
  ST_OK           // talking to Spotify normally
};

enum PlayKind : uint8_t { PK_NOTHING, PK_TRACK, PK_EPISODE, PK_AD };

enum LyricKind : uint8_t {
  LK_NONE,          // no track
  LK_LOADING,       // asking LRCLIB
  LK_SYNCED,        // timed lyrics
  LK_PLAIN,         // lyrics without timing (we spread them across the song)
  LK_INSTRUMENTAL,  // LRCLIB says there are no vocals
  LK_NOTFOUND,      // nothing on LRCLIB
  LK_ERROR          // network trouble
};

#define LYRIC_WINDOW 5   // lines handed to the UI: previous, current, next three
#define TITLE_MAX 128

struct Snapshot {
  DeckStatus status = ST_BOOT;
  char statusMsg[96] = "";

  PlayKind kind = PK_NOTHING;
  bool isPlaying = false;
  char title[TITLE_MAX] = "";
  char artist[TITLE_MAX] = "";
  uint32_t durationMs = 0;
  uint32_t posMs = 0;          // estimated playback position right now
  uint32_t trackVersion = 0;   // bumps when the song (or its text) changes

  bool hasArt = false;
  uint32_t artVersion = 0;     // bumps when new cover pixels arrive
  bool artColourValid = false; // false for a cover with no real colour on it
  uint16_t artColour = 0;      // the one colour the whole palette is built from
  bool artDark = false;        // the artwork is dark overall, so the deck goes dark too
  uint16_t art[64 * 64];       // the real cover, 64x64 RGB565, original colours

  LyricKind lyricKind = LK_NONE;
  uint32_t lyricsVersion = 0;
  int lyricCount = 0;
  bool lyricsUnreadable = false;  // lyrics arrived, but in an alphabet the font can't spell
  int lyricIndex = -1;         // current line (-1 = before the first line)
  bool lyricValid[LYRIC_WINDOW] = {false};
  char lyricWin[LYRIC_WINDOW][LYRIC_TEXT_MAX];  // index-1 .. index+3

  bool clockValid = false;     // the time has been fetched from the internet
  uint8_t clockHour = 0, clockMin = 0, clockSec = 0;  // local time, with DECK_TZ applied
  char clockDate[24] = "";     // "Sat 8 Nov"

  bool weatherValid = false;   // a reading arrived and is recent enough to show
  int16_t weatherTemp = 0;     // whole degrees, in whichever unit config.h asked for
  uint8_t weatherCode = 0;     // WMO code; weatherLabel() in ui.h turns it into words
  bool weatherDay = true;      // daylight, so a clear sky draws the sun rather than the moon

  char toast[80] = "";         // short message shown for a few seconds
  uint32_t toastVersion = 0;
};
