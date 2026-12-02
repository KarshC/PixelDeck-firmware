// textutil.cpp - see textutil.h. No Arduino dependencies (unit-tested on a PC).
#include "textutil.h"
#include "romanize.h"
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

// ---------------------------------------------------------------- URL encode
// Lower-case for ASCII only, which is all a host name is allowed to be here. Avoids tolower()
// from <ctype.h>, whose behaviour above 0x7F depends on the locale.
static char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

bool urlHostHasSuffix(const char *url, const char *suffix) {
  if (!url || !suffix || !*suffix) return false;
  static const char SCHEME[] = "https://";  // http is not something to run a host check on
  for (size_t i = 0; i < sizeof(SCHEME) - 1; ++i)
    if (lowerAscii(url[i]) != SCHEME[i]) return false;
  const char *host = url + sizeof(SCHEME) - 1;

  // The authority runs to the first '/', '?' or '#'.
  const char *end = host;
  while (*end && *end != '/' && *end != '?' && *end != '#') ++end;

  // A '@' in the authority means everything before the LAST one is userinfo and the real host
  // is what follows - https://i.scdn.co@evil.example/ has host evil.example.
  //
  // Worth being honest about what this line does: for a SUFFIX test it changes no answer, and
  // removing it fails no test in host_test.cpp. A suffix is matched against the end of the
  // authority, and the end of the authority is the real host no matter what precedes the '@'.
  // What actually defeats the userinfo trick here is that property, not this loop. It is kept
  // because it makes the host the host, and because the day this becomes an exact-match check
  // instead of a suffix one it stops being redundant and starts being the whole thing.
  for (const char *q = end; q > host; --q)
    if (*(q - 1) == '@') { host = q; break; }

  const char *hostEnd = end;              // drop a :port if there is one
  for (const char *q = host; q < hostEnd; ++q)
    if (*q == ':') { hostEnd = q; break; }

  size_t hostLen = (size_t)(hostEnd - host), sufLen = 0;
  while (suffix[sufLen]) ++sufLen;
  if (hostLen <= sufLen) return false;    // must be something DOT the suffix, not the suffix
  const char *tail = hostEnd - sufLen;
  for (size_t i = 0; i < sufLen; ++i)
    if (lowerAscii(tail[i]) != lowerAscii(suffix[i])) return false;
  return true;
}

size_t urlEncode(const char *in, char *out, size_t outSize) {
  static const char HEXDIGITS[] = "0123456789ABCDEF";
  size_t n = 0;
  if (outSize == 0) return 0;
  for (const unsigned char *p = (const unsigned char *)in; *p; ++p) {
    unsigned char c = *p;
    bool safe = isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
    if (safe) {
      if (n + 1 >= outSize) break;
      out[n++] = (char)c;
    } else {
      if (n + 3 >= outSize) break;
      out[n++] = '%';
      out[n++] = HEXDIGITS[c >> 4];
      out[n++] = HEXDIGITS[c & 15];
    }
  }
  out[n] = 0;
  return n;
}

// ---------------------------------------------------------------- ASCII fold
// U+00C0..U+00FF -> ASCII
static const char *const LATIN1[64] = {
  "A","A","A","A","A","A","AE","C","E","E","E","E","I","I","I","I",
  "D","N","O","O","O","O","O","x","O","U","U","U","U","Y","TH","ss",
  "a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i",
  "d","n","o","o","o","o","o","/","o","u","u","u","u","y","th","y"};
// U+0100..U+017F -> one ASCII letter each
static const char LATIN_EXT_A[] =
  "AaAaAaCcCcCcCcDd" "DdEeEeEeEeEeGgGg" "GgGgHhHhIiIiIiIi" "IiIiJjKkkLlLlLlL"
  "lLlNnNnNnnNnOoOo" "OoOoRrRrRrSsSsSs" "SsTtTtTtUuUuUuUu" "UuUuWwYyYZzZzZzs";
static_assert(sizeof(LATIN_EXT_A) == 129, "Latin Extended-A table must have 128 entries");

static const char *foldCodepoint(uint32_t cp) {
  if (cp >= 0xC0 && cp <= 0xFF) return LATIN1[cp - 0xC0];
  if (cp >= 0x100 && cp <= 0x17F) {
    static char one[2];
    one[0] = LATIN_EXT_A[cp - 0x100];
    one[1] = 0;
    return one;
  }
  switch (cp) {
    case 0xA0: return " ";                                       // no-break space
    case 0xA1: return "!";
    case 0xBF: return "?";
    case 0xB4: case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: return "'";
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: case 0xAB: case 0xBB: return "\"";
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: return "-";
    case 0x2026: return "...";
    case 0xB7: case 0x2022: case 0x2027: return ".";
    case 0x266A: case 0x266B: case 0x266C: case 0x2669: return "\x7f";  // music notes -> note glyph
    case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: case 0xFE0F: return "";  // invisible
  }
  return nullptr;  // unknown
}

// Decodes one UTF-8 character. Returns the bytes it used (always at least 1) and writes
// the codepoint, or U+FFFD for a stray or truncated sequence.
static int decodeUtf8(const unsigned char *p, uint32_t *out) {
  unsigned char c = *p;
  uint32_t cp;
  int len;
  if (c < 0x80) { cp = c; len = 1; }
  else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
  else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
  else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
  else { *out = 0xFFFD; return 1; }  // stray continuation byte
  for (int i = 1; i < len; ++i) {
    if ((p[i] & 0xC0) != 0x80) { *out = 0xFFFD; return i; }  // truncated sequence (i >= 1)
    cp = (cp << 6) | (p[i] & 0x3F);
  }
  *out = cp;
  return len;
}

void asciiFold(const char *in, char *out, size_t outSize) {
  size_t n = 0;
  bool lastUnknown = false;
  if (outSize == 0) return;
  const unsigned char *p = (const unsigned char *)in;
  while (*p) {
    uint32_t cp;
    int len = decodeUtf8(p, &cp);

    const char *rep;
    char tmp[2] = {0, 0};
    char rom[12];
    if (cp < 0x80) {
      tmp[0] = (cp < 0x20) ? (cp == '\r' ? 0 : ' ') : (char)cp;  // tabs/newlines -> space
      rep = tmp;
    } else if ((rep = foldCodepoint(cp)) == nullptr) {
      // Not Latin with an accent to strip. Can we spell it out in Latin letters instead?
      uint32_t next = 0;
      if (p[len]) decodeUtf8(p + len, &next);
      // A spelling may legitimately be empty (a Cyrillic soft sign), so trust the count,
      // not the text: 0 means we really can't spell it, 2 means it covered the pair.
      int eaten = romanizeCp(cp, next, n ? out[n - 1] : 0, rom);
      if (eaten) {
        rep = rom;
        if (eaten == 2) len += decodeUtf8(p + len, &next);
      }
    }
    p += len;

    if (!rep) {  // nothing we can spell (Kanji, Chinese, emoji, ...) -> one marker per run
      if (!lastUnknown && n + 1 < outSize) out[n++] = FOLD_UNKNOWN;
      lastUnknown = true;
      continue;
    }
    lastUnknown = false;
    for (const char *r = rep; *r && n + 1 < outSize; ++r) out[n++] = *r;
  }
  out[n] = 0;
}

bool foldIsUnreadable(const char *s) {
  int markers = 0, letters = 0;
  for (const char *p = s; *p; ++p) {
    if (*p == FOLD_UNKNOWN) ++markers;
    else if (*p != ' ') ++letters;
  }
  if (!markers) return false;
  if (!letters) return true;                      // nothing but markers
  return markers >= 2 && letters < 4 * markers;   // scraps of text between the gaps
}

// ---------------------------------------------------------------- cleanTitle
static bool containsNoCase(const char *hay, size_t hayLen, const char *needle) {
  size_t nl = strlen(needle);
  for (size_t i = 0; i + nl <= hayLen; ++i) {
    size_t j = 0;
    while (j < nl && tolower((unsigned char)hay[i + j]) == needle[j]) ++j;
    if (j == nl) return true;
  }
  return false;
}

static const char *const NOISE[] = {"remaster", "live", "version", "edit", "mix", "mono", "stereo",
                                    "single", "radio", "bonus", "deluxe", "anniversary", "acoustic",
                                    "feat", "ft.", "with ", "from ", "demo", "explicit", "instrumental"};

static bool isNoise(const char *s, size_t len) {
  for (const char *w : NOISE)
    if (containsNoCase(s, len, w)) return true;
  return false;
}

void cleanTitle(const char *in, char *out, size_t outSize) {
  if (outSize == 0) return;
  strncpy(out, in, outSize - 1);
  out[outSize - 1] = 0;

  // 1) "Song - Remastered 2011" -> "Song"
  char *dash = strstr(out, " - ");
  if (dash && dash != out && isNoise(dash + 3, strlen(dash + 3))) *dash = 0;

  // 2) remove "(feat. X)" / "[Live]" style groups whose content is noise
  for (size_t i = 0; out[i];) {
    char open = out[i];
    if (open == '(' || open == '[') {
      char close = (open == '(') ? ')' : ']';
      char *end = strchr(out + i + 1, close);
      if (end && isNoise(out + i + 1, (size_t)(end - (out + i + 1)))) {
        size_t start = i;
        while (start > 0 && out[start - 1] == ' ') --start;
        memmove(out + start, end + 1, strlen(end + 1) + 1);
        i = start;
        continue;
      }
    }
    ++i;
  }
  // 3) trim
  size_t len = strlen(out);
  while (len > 0 && out[len - 1] == ' ') out[--len] = 0;
  size_t lead = 0;
  while (out[lead] == ' ') ++lead;
  if (lead) memmove(out, out + lead, len - lead + 1);
  if (!out[0]) {  // never return an empty title
    strncpy(out, in, outSize - 1);
    out[outSize - 1] = 0;
  }
}

// ---------------------------------------------------------------- LRC parser
// Reads "[mm:ss.xx]" at p. On success returns the char after ']' and sets ms.
static const char *readTimeTag(const char *p, uint32_t *ms) {
  if (*p != '[' || !isdigit((unsigned char)p[1])) return nullptr;
  const char *q = p + 1;
  uint32_t mins = 0, secs = 0, frac = 0, fracDigits = 0;
  while (isdigit((unsigned char)*q)) mins = mins * 10 + (*q++ - '0');
  if (*q != ':') return nullptr;
  ++q;
  if (!isdigit((unsigned char)*q)) return nullptr;
  while (isdigit((unsigned char)*q)) secs = secs * 10 + (*q++ - '0');
  if (*q == '.' || *q == ':') {
    ++q;
    while (isdigit((unsigned char)*q)) {
      if (fracDigits < 3) { frac = frac * 10 + (*q - '0'); ++fracDigits; }
      ++q;
    }
  }
  if (*q != ']') return nullptr;
  while (fracDigits < 3) { frac *= 10; ++fracDigits; }  // "xx" hundredths -> ms
  *ms = mins * 60000u + secs * 1000u + frac;
  return q + 1;
}

// Shared walker: when out == nullptr it only counts.
static int walkLRC(const char *lrc, LyricLine *out, int maxLines) {
  int n = 0;
  long offset = 0;  // [offset:+/-ms]
  const char *p = lrc;
  while (*p) {
    const char *eol = p;
    while (*eol && *eol != '\n') ++eol;

    uint32_t stamps[8];
    int ns = 0;
    const char *q = p;
    while (q < eol && *q == ' ') ++q;
    for (;;) {
      uint32_t ms;
      const char *after = readTimeTag(q, &ms);
      if (!after) break;
      if (ns < 8) stamps[ns++] = ms;
      q = after;
    }
    if (ns == 0 && strncmp(q, "[offset:", 8) == 0) offset = strtol(q + 8, nullptr, 10);

    if (ns > 0) {
      // text = rest of line minus word-level "<mm:ss.xx>" tags, trimmed
      char raw[LYRIC_TEXT_MAX * 2];
      size_t rn = 0;
      for (const char *t = q; t < eol && rn + 1 < sizeof(raw); ++t) {
        if (*t == '<') {
          const char *close = t;
          while (close < eol && *close != '>') ++close;
          if (close < eol && close - t <= 11 && isdigit((unsigned char)t[1])) { t = close; continue; }
        }
        raw[rn++] = *t;
      }
      raw[rn] = 0;
      for (int s = 0; s < ns; ++s) {
        if (out) {
          if (n >= maxLines) return n;
          long ms = (long)stamps[s] - offset;
          out[n].ms = ms < 0 ? 0 : (uint32_t)ms;
          asciiFold(raw, out[n].text, LYRIC_TEXT_MAX);
          // trim
          char *txt = out[n].text;
          size_t len = strlen(txt);
          while (len && txt[len - 1] == ' ') txt[--len] = 0;
          size_t lead = 0;
          while (txt[lead] == ' ') ++lead;
          if (lead) memmove(txt, txt + lead, len - lead + 1);
        }
        ++n;
      }
    }
    p = *eol ? eol + 1 : eol;
  }
  if (out) {  // stable insertion sort by time (multi-stamp lines arrive out of order)
    for (int i = 1; i < n; ++i) {
      LyricLine tmp = out[i];
      int j = i - 1;
      while (j >= 0 && out[j].ms > tmp.ms) { out[j + 1] = out[j]; --j; }
      out[j + 1] = tmp;
    }
  }
  return n;
}

int countLRCEntries(const char *lrc) { return walkLRC(lrc, nullptr, 0); }
int parseLRC(const char *lrc, LyricLine *out, int maxLines) { return walkLRC(lrc, out, maxLines); }

int findLine(const LyricLine *lines, int count, uint32_t posMs) {
  int lo = 0, hi = count - 1, ans = -1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (lines[mid].ms <= posMs) { ans = mid; lo = mid + 1; }
    else hi = mid - 1;
  }
  return ans;
}

// ---------------------------------------------------------------- word wrap
int wrapText(const char *text, int maxChars, char *rows, size_t rowCap, int maxRows) {
  if (maxRows <= 0 || maxChars <= 0 || rowCap < 2) return 0;
  if ((size_t)maxChars > rowCap - 1) maxChars = (int)rowCap - 1;
  int row = 0, col = 0;
  char *cur = rows;
  cur[0] = 0;
  const char *p = text;
  bool overflow = false;
  while (*p == ' ') ++p;
  while (*p) {
    const char *w = p;
    while (*p && *p != ' ') ++p;
    int wl = (int)(p - w);
    while (*p == ' ') ++p;
    while (wl > 0) {
      int need = (col ? 1 : 0) + wl;
      if (col + need <= maxChars) {           // fits on this row
        if (col) cur[col++] = ' ';
        memcpy(cur + col, w, wl);
        col += wl;
        cur[col] = 0;
        wl = 0;
      } else if (col == 0) {                  // longer than a whole row: hard split
        memcpy(cur, w, maxChars);
        col = maxChars;
        cur[col] = 0;
        w += maxChars;
        wl -= maxChars;
      }
      if (wl > 0 || (col == maxChars && *p)) {  // need a new row
        if (row + 1 >= maxRows) { overflow = true; break; }
        ++row;
        cur = rows + row * rowCap;
        col = 0;
        cur[0] = 0;
      }
    }
    if (overflow) break;
  }
  if (col == 0 && row > 0) --row;  // drop a trailing empty row
  if (overflow) {
    char *last = rows + row * rowCap;
    int len = (int)strlen(last);
    if (len + 2 > maxChars) len = maxChars - 2;
    if (len < 0) len = 0;
    while (len > 0 && last[len - 1] == ' ') --len;
    last[len] = '.';
    last[len + 1] = '.';
    last[len + 2] = 0;
  }
  return (rows[0] == 0) ? 0 : row + 1;
}

// ---------------------------------------------------------------- pixels
static inline void addPixel(uint16_t c, uint32_t &r, uint32_t &g, uint32_t &b) {
  r += (c >> 11) & 0x1F;
  g += (c >> 5) & 0x3F;
  b += c & 0x1F;
}
static inline uint16_t packAvg(uint32_t r, uint32_t g, uint32_t b, uint32_t n) {
  return (uint16_t)((((r + n / 2) / n) << 11) | (((g + n / 2) / n) << 5) | ((b + n / 2) / n));
}


void resizeTo64(const uint16_t *src, int w, int h, uint16_t *dst64) {
  for (int dy = 0; dy < 64; ++dy) {
    int y0 = dy * h / 64, y1 = (dy + 1) * h / 64;
    if (y1 <= y0) y1 = y0 + 1;
    for (int dx = 0; dx < 64; ++dx) {
      int x0 = dx * w / 64, x1 = (dx + 1) * w / 64;
      if (x1 <= x0) x1 = x0 + 1;
      uint32_t r = 0, g = 0, b = 0, n = 0;
      for (int y = y0; y < y1 && y < h; ++y)
        for (int x = x0; x < x1 && x < w; ++x) { addPixel(src[y * w + x], r, g, b); ++n; }
      dst64[dy * 64 + dx] = n ? packAvg(r, g, b, n) : 0;
    }
  }
}

// ---------------------------------------------------------------- plain lyrics
// ---------------------------------------------------------------- dominantColour
// Two passes over the 4096 pixels. The first scores 8x8x8 colour buckets, weighting each
// pixel by how colourful it is and how far it sits from black and white - that stops a dark
// background or a white border from winning just by covering the most area. The second
// averages the pixels of the winning bucket, so the answer is a real colour from the cover
// rather than the centre of a bucket.
#define DOM_BITS 3
#define DOM_SIDE (1 << DOM_BITS)
#define DOM_BUCKETS (DOM_SIDE * DOM_SIDE * DOM_SIDE)

static inline void unpack565(uint16_t c, int *r, int *g, int *b) {
  *r = ((c >> 11) & 31) * 255 / 31;
  *g = ((c >> 5) & 63) * 255 / 63;
  *b = (c & 31) * 255 / 31;
}

static inline int bucketOf(int r, int g, int b) {
  int sh = 8 - DOM_BITS;
  return ((r >> sh) * DOM_SIDE + (g >> sh)) * DOM_SIDE + (b >> sh);
}

bool dominantColour(const uint16_t *art64, uint16_t *out) {
  static uint32_t score[DOM_BUCKETS];  // 2 KB: static keeps it off the UI task stack
  memset(score, 0, sizeof(score));

  uint32_t total = 0;
  for (int i = 0; i < 64 * 64; ++i) {
    int r, g, b;
    unpack565(art64[i], &r, &g, &b);
    int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int light = (hi + lo) / 2;
    int colourful = hi - lo;                   // 0 for any grey
    int midness = 255 - abs(2 * light - 255);  // 0 at black and at white, 255 mid-way
    uint32_t w = (uint32_t)colourful * midness / 255;
    score[bucketOf(r, g, b)] += w;
    total += w;
  }
  if (total < 64 * 64 * 4) return false;  // nothing colourful enough to theme with

  int best = 0;
  for (int i = 1; i < DOM_BUCKETS; ++i)
    if (score[i] > score[best]) best = i;

  uint32_t sr = 0, sg = 0, sb = 0, n = 0;
  for (int i = 0; i < 64 * 64; ++i) {
    int r, g, b;
    unpack565(art64[i], &r, &g, &b);
    if (bucketOf(r, g, b) != best) continue;
    sr += r; sg += g; sb += b; ++n;
  }
  if (!n) return false;

  // Returned as found. themeFromColour() sets saturation per role, so exaggerating it here
  // would only clamp channels - and clamping one channel rotates the hue.
  int r = (int)(sr / n), g = (int)(sg / n), b = (int)(sb / n);

  // pack by hand: textutil stays free of surface.h so it can be tested on its own
  *out = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
  return true;
}

uint8_t coverLuma(const uint16_t *art64) {
  uint32_t sum = 0;
  for (int i = 0; i < 64 * 64; ++i) {
    int r, g, b;
    unpack565(art64[i], &r, &g, &b);
    sum += (uint32_t)((r * 77 + g * 151 + b * 28) >> 8);
  }
  return (uint8_t)(sum / (64 * 64));
}

int splitPlainLyrics(const char *text, uint32_t durationMs, LyricLine *out, int maxLines) {
  int n = 0;
  const char *p = text;
  while (*p && n < maxLines) {
    const char *eol = p;
    while (*eol && *eol != '\n') ++eol;
    char raw[LYRIC_TEXT_MAX * 2];
    size_t len = (size_t)(eol - p);
    if (len >= sizeof(raw)) len = sizeof(raw) - 1;
    memcpy(raw, p, len);
    raw[len] = 0;
    asciiFold(raw, out[n].text, LYRIC_TEXT_MAX);
    char *t = out[n].text;
    size_t tl = strlen(t);
    while (tl && t[tl - 1] == ' ') t[--tl] = 0;
    size_t lead = 0;
    while (t[lead] == ' ') ++lead;
    if (lead) memmove(t, t + lead, tl - lead + 1);
    if (t[0]) ++n;  // skip blank lines between verses
    p = *eol ? eol + 1 : eol;
  }
  for (int i = 0; i < n; ++i) {
    uint64_t start = (uint64_t)durationMs * 6 / 100, span = (uint64_t)durationMs * 84 / 100;
    out[i].ms = (uint32_t)(start + (n > 1 ? span * i / (n - 1) : 0));
  }
  return n;
}
