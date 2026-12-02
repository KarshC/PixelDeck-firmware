// shared.cpp - see shared.h
#include "shared.h"
#include <stdarg.h>
#include <time.h>
#include "surface.h"  // deckAlloc
#include "ui.h"       // weatherIsFresh

Shared g;
QueueHandle_t gCmdQueue = nullptr;

bool sharedBegin() {
  memset(&g, 0, sizeof(g));
  g.lock = xSemaphoreCreateMutex();
  gCmdQueue = xQueueCreate(8, sizeof(DeckCmd));
  g.art = (uint16_t *)deckAlloc(64 * 64 * 2);
  g.lyrics = (LyricLine *)deckAlloc(sizeof(LyricLine) * MAX_LYRIC_LINES);
  g.status = ST_BOOT;
  g.kind = PK_NOTHING;
  g.lyricKind = LK_NONE;
  return g.lock && gCmdQueue && g.art && g.lyrics;
}

void setStatus(DeckStatus st, const char *msg) {
  Locker l;
  g.status = st;
  strncpy(g.statusMsg, msg ? msg : "", sizeof(g.statusMsg) - 1);
  g.statusMsg[sizeof(g.statusMsg) - 1] = 0;
}

void showToast(const char *fmt, ...) {
  char buf[80];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  DLOG("[toast] %s\n", buf);
  Locker l;
  strcpy(g.toast, buf);
  g.toastVersion++;
}

uint32_t estimatePositionLocked(uint32_t now) {
  uint32_t pos = g.progressMs;
  if (g.isPlaying) pos += now - g.sampleMs;  // keep counting between polls
  if (g.durationMs && pos > g.durationMs) pos = g.durationMs;
  return pos;
}

void buildSnapshot(Snapshot &s, uint32_t now) {
  Locker l;
  s.status = g.status;
  memcpy(s.statusMsg, g.statusMsg, sizeof(s.statusMsg));
  s.kind = g.kind;
  s.isPlaying = g.isPlaying;
  memcpy(s.title, g.title, sizeof(s.title));
  memcpy(s.artist, g.artist, sizeof(s.artist));
  s.durationMs = g.durationMs;
  s.posMs = estimatePositionLocked(now);
  s.trackVersion = g.trackVersion;

  s.hasArt = g.hasArt;
  s.artColourValid = g.artColourValid;
  s.artColour = g.artColour;
  s.artDark = g.artDark;
  if (s.artVersion != g.artVersion) {  // only copy the 8 KB cover when it changed
    memcpy(s.art, g.art, sizeof(s.art));
    s.artVersion = g.artVersion;
  }

  s.lyricKind = g.lyricKind;
  s.lyricsVersion = g.lyricsVersion;
  s.lyricCount = g.lyricCount;
  s.lyricsUnreadable = g.lyricsUnreadable;
  bool timed = g.lyricKind == LK_SYNCED || g.lyricKind == LK_PLAIN;
  s.lyricIndex = timed ? findLine(g.lyrics, g.lyricCount, s.posMs + LYRIC_LEAD_MS) : -1;
  for (int k = 0; k < LYRIC_WINDOW; ++k) {
    int li = s.lyricIndex - 1 + k;
    s.lyricValid[k] = timed && li >= 0 && li < g.lyricCount;
    if (s.lyricValid[k]) memcpy(s.lyricWin[k], g.lyrics[li].text, LYRIC_TEXT_MAX);
    else s.lyricWin[k][0] = 0;
  }

  s.clockValid = g.timeValid;
  if (s.clockValid) {
    // Built by hand rather than with strftime: no locale to depend on, and it stays ASCII,
    // which is what the pixel font can draw.
    static const char *const WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const MO[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    s.clockHour = (uint8_t)lt.tm_hour;
    s.clockMin = (uint8_t)lt.tm_min;
    s.clockSec = (uint8_t)lt.tm_sec;
    snprintf(s.clockDate, sizeof(s.clockDate), "%s %d %s", WD[lt.tm_wday % 7], lt.tm_mday,
             MO[lt.tm_mon % 12]);
  }

  // Aged out here rather than in the network task, so a wedged fetch can't leave an old
  // temperature on screen indefinitely - the UI simply stops being told about it.
  s.weatherValid = weatherIsFresh(g.weatherValid, g.weatherAtMs, now);
  s.weatherTemp = g.weatherTemp;
  s.weatherCode = g.weatherCode;
  s.weatherDay = g.weatherDay;

  memcpy(s.toast, g.toast, sizeof(s.toast));
  s.toastVersion = g.toastVersion;
}
