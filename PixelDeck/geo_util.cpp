// geo_util.cpp - see geo_util.h.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "geo_util.h"
#include "textutil.h"

bool geoCoordsPlausible(double lat, double lon) {
  if (isnan(lat) || isnan(lon) || isinf(lat) || isinf(lon)) return false;
  if (lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) return false;
  // Null Island: the service's way of saying it doesn't know.
  if (lat > -0.01 && lat < 0.01 && lon > -0.01 && lon < 0.01) return false;
  return true;
}

bool geoOffsetPlausible(long seconds) { return seconds >= -43200L && seconds <= 50400L; }

bool geoTzFromOffset(long seconds, char *out, size_t outSize) {
  if (!out || outSize < 10) return false;
  if (!geoOffsetPlausible(seconds)) return false;
  long mins = -(seconds / 60);  // POSIX counts west as positive
  const char *sign = mins < 0 ? "-" : "";
  long mag = mins < 0 ? -mins : mins;
  if (mag % 60)
    snprintf(out, outSize, "UTC%s%ld:%02ld", sign, mag / 60, mag % 60);
  else
    snprintf(out, outSize, "UTC%s%ld", sign, mag / 60);
  return true;
}

bool geoCleanPlace(const char *in, char *out, size_t outSize) {
  if (!out || outSize < 2) return false;
  out[0] = 0;
  if (!in || !*in) return false;

  // Folded first so an accented name keeps its letters, then truncated rather than trusted:
  // the reply is allowed to be any length it likes, this buffer is not.
  char folded[160];
  asciiFold(in, folded, sizeof(folded));

  size_t n = 0;
  bool letters = false, pendingSpace = false;
  for (const char *p = folded; *p && n < outSize - 1; ++p) {
    unsigned char c = (unsigned char)*p;
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      pendingSpace = n > 0;  // never leading; collapses runs
      continue;
    }
    // Everything outside printable ASCII goes, which covers the control characters, the high
    // bytes asciiFold could not spell, and FOLD_UNKNOWN itself.
    if (c < 0x20 || c > 0x7E || c == '%') continue;
    if (pendingSpace) {
      out[n++] = ' ';
      pendingSpace = false;
      if (n >= outSize - 1) break;
    }
    out[n++] = (char)c;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) letters = true;
  }
  out[n] = 0;
  if (!letters) {  // punctuation, digits or nothing: not a place name
    out[0] = 0;
    return false;
  }
  return true;
}
