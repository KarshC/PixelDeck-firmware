// textutil.h - hardware-independent helpers (lyrics parsing, text cleanup, pixel math).
// Kept free of Arduino headers so it can be unit-tested on a PC.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define LYRIC_TEXT_MAX 96

struct LyricLine {
  uint32_t ms;                 // when the line starts, in milliseconds
  char text[LYRIC_TEXT_MAX];   // ASCII-folded text ("" = instrumental break)
};

// Percent-encodes every byte that isn't URL-safe. Returns the output length.
size_t urlEncode(const char *in, char *out, size_t outSize);

// True when `url` is an https URL whose host ends with `suffix` (".scdn.co", say). The match is
// on the host alone and case-insensitively: not the path, not the query, and not a userinfo
// field, so https://i.scdn.co@evil.example/ has host evil.example and does not match. The host
// must be longer than the suffix, so the suffix on its own is not a match either.
//
// This exists because the album cover is the one request whose address the deck did not write
// itself - it comes out of the Spotify reply. See the note in art.cpp.
bool urlHostHasSuffix(const char *url, const char *suffix);

// Marks text the pixel font cannot spell at all (Kanji, Chinese, Arabic, emoji, ...).
// Surface::text draws it as a music note, and the lyrics panel hums along instead of
// showing it, so a Japanese line never lands on screen as a lonely "?".
#define FOLD_UNKNOWN ''

// Converts UTF-8 to plain ASCII for the built-in pixel font: accented Latin letters lose
// their accents, curly quotes become straight, the scripts romanize.h can handle (Hangul,
// Cyrillic, Greek, Japanese kana, Devanagari) are spelled out in Latin letters, and
// anything left becomes FOLD_UNKNOWN (runs of them collapse to one).
void asciiFold(const char *in, char *out, size_t outSize);

// True when too little readable text survived the fold to be worth showing: either nothing
// but markers, or a few stray letters adrift between them (a Kanji line with some kana in
// it spells out as "?no?ga?koeru", which reads worse than humming). Empty strings return
// false - those are instrumental gaps, which already have a look of their own.
bool foldIsUnreadable(const char *s);

// Removes " - Remastered 2011", " (feat. X)", " [Live]" and similar suffixes.
void cleanTitle(const char *in, char *out, size_t outSize);

// Counts how many timed entries an LRC text has (upper bound for parseLRC).
int countLRCEntries(const char *lrc);

// Parses LRC text ("[mm:ss.xx] words") into lines sorted by time.
// Lines with several timestamps produce one entry per timestamp.
// Returns how many entries were written (at most maxLines).
int parseLRC(const char *lrc, LyricLine *out, int maxLines);

// Index of the last line whose time is <= posMs, or -1 before the first line.
int findLine(const LyricLine *lines, int count, uint32_t posMs);

// Greedy word wrap. Writes up to maxRows rows of at most maxChars characters
// into rows (each row buffer is rowCap bytes). Returns the number of rows.
// If the text doesn't fit, the last row ends with "..".
int wrapText(const char *text, int maxChars, char *rows, size_t rowCap, int maxRows);

// Resizes any WxH RGB565 image to 64x64 by averaging the source pixels
// that fall inside each destination pixel.
void resizeTo64(const uint16_t *src, int w, int h, uint16_t *dst64);

// Picks the one colour that best represents an album cover: the busiest bucket of vivid,
// mid-bright pixels, averaged. Greys and near-black/near-white count for little, so a
// mostly-monochrome sleeve returns false rather than a muddy brown.
bool dominantColour(const uint16_t *art64, uint16_t *out);

// How bright the whole cover is, 0..255. Decides whether the deck goes light or dark: the
// hue comes from one vivid region, but the mood should come from the artwork as a whole.
uint8_t coverLuma(const uint16_t *art64);

// For lyrics without timestamps: one entry per non-empty line, spread evenly from 6% to 90%
// of the song so they scroll roughly along with it. Returns the number of lines written.
int splitPlainLyrics(const char *text, uint32_t durationMs, LyricLine *out, int maxLines);
