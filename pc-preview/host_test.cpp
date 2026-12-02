// host_test.cpp - runs the Pixel Deck's hardware-independent code on a PC.
// 1) unit tests for lyrics/text/pixel helpers
// 2) renders the real UI code into PNG-able frames (PPM) so we can see the screens.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include <math.h>
#include "geo_util.h"
#include "textutil.h"
#include "ui.h"
#include "config.h"

static int fails = 0, passes = 0;
#define CHECK(cond) do { if (cond) ++passes; else { ++fails; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { if (strcmp((a), (b)) == 0) ++passes; else { ++fails; printf("FAIL %s:%d  got \"%s\" want \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

// ------------------------------------------------------------ unit tests
static void testUrl() {
  char out[128];
  urlEncode("Beyonce & Jay-Z", out, sizeof out);
  CHECK_STR(out, "Beyonce%20%26%20Jay-Z");
  urlEncode("caf\xC3\xA9", out, sizeof out);
  CHECK_STR(out, "caf%C3%A9");
  urlEncode("a/b?c=d", out, sizeof out);
  CHECK_STR(out, "a%2Fb%3Fc%3Dd");
  char tiny[6];
  urlEncode("ab cd", tiny, sizeof tiny);  // exactly fits
  CHECK_STR(tiny, "ab%20");
  char tiny5[5];
  urlEncode("ab cd", tiny5, sizeof tiny5);  // must not split a %XX
  CHECK_STR(tiny5, "ab");
}

static void testFold() {
  char out[128];
  asciiFold("Beyonc\xC3\xA9", out, sizeof out);                 CHECK_STR(out, "Beyonce");
  asciiFold("Sigur R\xC3\xB3s", out, sizeof out);               CHECK_STR(out, "Sigur Ros");
  asciiFold("Don\xE2\x80\x99t Stop", out, sizeof out);          CHECK_STR(out, "Don't Stop");
  asciiFold("\xE2\x80\x9CHi\xE2\x80\x9D \xE2\x80\x94 ok\xE2\x80\xA6", out, sizeof out); CHECK_STR(out, "\"Hi\" - ok...");
  asciiFold("Stra\xC3\x9F" "e", out, sizeof out);                CHECK_STR(out, "Strasse");
  asciiFold("\xC5\x81\xC3\xB3" "d\xC5\xBA", out, sizeof out);      CHECK_STR(out, "Lodz");
  asciiFold("\xE6\x84\x9B\xE3\x81\x97\xE3\x81\xA6 love", out, sizeof out); CHECK_STR(out, "\x01shite love");  // Kanji stays, kana spells out
  asciiFold("party \xF0\x9F\x8E\x89!", out, sizeof out);        CHECK_STR(out, "party \x01!");
  asciiFold("\xE2\x99\xAA la", out, sizeof out);                CHECK_STR(out, "\x7f la");
  asciiFold("bad \xC3", out, sizeof out);                        CHECK_STR(out, "bad \x01");  // truncated UTF-8

  // foldIsAllUnknown decides whether there is anything readable left to show
  CHECK(foldIsUnreadable("\x01"));
  CHECK(foldIsUnreadable("\x01 \x01"));
  CHECK(!foldIsUnreadable(""));            // empty = instrumental gap, not unreadable
  CHECK(!foldIsUnreadable("\x01 love"));   // one gap in a readable line is fine
  CHECK(foldIsUnreadable("\x01no\x01ga\x01koeru"));  // scraps between gaps read worse than a hum
  CHECK(!foldIsUnreadable("la la la"));
  CHECK(!foldIsUnreadable("\x7f"));        // a real music note is not a fold marker
  asciiFold("tab\there", out, sizeof out);                       CHECK_STR(out, "tab here");
}

static void testRomanize() {
  char out[128];
  // Korean: every syllable comes out of one formula, no table
  asciiFold("\xEC\x82\xAC\xEB\x9E\x91\xED\x95\xB4", out, sizeof out);       CHECK_STR(out, "saranghae");
  // syllable by syllable, with no sound-change rules: a Korean speaker says "gamsahamnida",
  // but spelling each syllable on its own is predictable and close enough to sing to
  asciiFold("\xEA\xB0\x90\xEC\x82\xAC\xED\x95\xA9\xEB\x8B\x88\xEB\x8B\xA4", out, sizeof out);
  CHECK_STR(out, "gamsahapnida");
  // Russian, keeping the capital; the soft sign spells to nothing
  asciiFold("\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", out, sizeof out); CHECK_STR(out, "Privet");
  asciiFold("\xD0\xB4\xD0\xB5\xD0\xBD\xD1\x8C", out, sizeof out);           CHECK_STR(out, "den");
  asciiFold("\xD1\x89\xD0\xB8", out, sizeof out);                            CHECK_STR(out, "shchi");
  // Greek, including the final sigma
  asciiFold("\xCE\x95\xCE\xBB\xCE\xBB\xCE\xAC\xCE\xB4\xCE\xB1", out, sizeof out); CHECK_STR(out, "Ellada");
  asciiFold("\xCF\x86\xCF\x89\xCF\x82", out, sizeof out);                    CHECK_STR(out, "fos");
  // Japanese kana
  asciiFold("\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF", out, sizeof out);
  CHECK_STR(out, "konnichiha");
  asciiFold("\xE3\x81\x8D\xE3\x82\x83", out, sizeof out);                    CHECK_STR(out, "kya");
  asciiFold("\xE3\x81\x97\xE3\x82\x83", out, sizeof out);                    CHECK_STR(out, "sha");   // not "shya"
  asciiFold("\xE3\x81\x8C\xE3\x81\xA3\xE3\x81\x93\xE3\x81\x86", out, sizeof out);
  CHECK_STR(out, "gakkou");                                                           // small tsu doubles
  asciiFold("\xE3\x83\xA9\xE3\x83\xBC\xE3\x83\xA1\xE3\x83\xB3", out, sizeof out);
  CHECK_STR(out, "raamen");                                                           // katakana long mark
  // Hindi: the inherent "a" is dropped at the end of a word
  asciiFold("\xE0\xA4\xA8\xE0\xA4\xAE\xE0\xA4\xB8\xE0\xA5\x8D\xE0\xA4\xA4\xE0\xA5\x87", out, sizeof out);
  CHECK_STR(out, "namaste");
  asciiFold("\xE0\xA4\xAA\xE0\xA5\x8D\xE0\xA4\xAF\xE0\xA4\xBE\xE0\xA4\xB0", out, sizeof out);
  CHECK_STR(out, "pyaar");
  // Kanji has no mechanical reading, so it stays a marker
  asciiFold("\xE6\x9C\xAA\xE6\x9D\xA5", out, sizeof out);                    CHECK_STR(out, "\x01");
  // romanised text must survive a tight buffer without splitting a spelling open
  char tiny[5];
  asciiFold("\xEC\x82\xAC\xEB\x9E\x91", tiny, sizeof tiny);                  CHECK(strlen(tiny) < sizeof tiny);
}

static void testClean() {
  char out[128];
  cleanTitle("Here Comes the Sun - Remastered 2009", out, sizeof out); CHECK_STR(out, "Here Comes the Sun");
  cleanTitle("Stay (with Justin Bieber)", out, sizeof out);            CHECK_STR(out, "Stay");
  cleanTitle("Song [Live at Wembley]", out, sizeof out);               CHECK_STR(out, "Song");
  cleanTitle("Song (feat. X) - Radio Edit", out, sizeof out);          CHECK_STR(out, "Song");
  cleanTitle("Love (Part 2)", out, sizeof out);                        CHECK_STR(out, "Love (Part 2)");
  cleanTitle("Up - Down", out, sizeof out);                            CHECK_STR(out, "Up - Down");
  cleanTitle("(Live)", out, sizeof out);                               CHECK_STR(out, "(Live)");  // never empty
}

static void testLRC() {
  const char *lrc =
      "[ar:Someone]\n[ti:Thing]\n"
      "[00:12.50] first line\r\n"
      "[00:15.00]second  \n"
      "[00:20.10][01:05.00]chorus\n"
      "[00:30.00]\n"
      "not a lyric\n"
      "[1:02.5]short stamp\n"
      "[00:40.123]<00:40.12>word <00:41.00>level\n";
  CHECK(countLRCEntries(lrc) == 7);
  LyricLine lines[16];
  int n = parseLRC(lrc, lines, 16);
  CHECK(n == 7);
  CHECK(lines[0].ms == 12500); CHECK_STR(lines[0].text, "first line");
  CHECK(lines[1].ms == 15000); CHECK_STR(lines[1].text, "second");
  CHECK(lines[2].ms == 20100); CHECK_STR(lines[2].text, "chorus");
  CHECK(lines[3].ms == 30000); CHECK_STR(lines[3].text, "");
  CHECK(lines[4].ms == 40123); CHECK_STR(lines[4].text, "word level");
  CHECK(lines[5].ms == 62500); CHECK_STR(lines[5].text, "short stamp");
  CHECK(lines[6].ms == 65000); CHECK_STR(lines[6].text, "chorus");
  // limit respected
  CHECK(parseLRC(lrc, lines, 3) == 3);
  // offset tag: +500 means lyrics are shown 500 ms earlier
  n = parseLRC("[offset:+500]\n[00:10.00]a\n[00:00.20]b\n", lines, 16);
  CHECK(n == 2); CHECK(lines[0].ms == 0); CHECK(lines[1].ms == 9500);
  // findLine
  LyricLine L[4] = {{1000, "a"}, {2000, "b"}, {3000, "c"}, {3000, "d"}};
  CHECK(findLine(L, 4, 0) == -1);
  CHECK(findLine(L, 4, 999) == -1);
  CHECK(findLine(L, 4, 1000) == 0);
  CHECK(findLine(L, 4, 2500) == 1);
  CHECK(findLine(L, 4, 3000) == 3);
  CHECK(findLine(L, 4, 99999) == 3);
  CHECK(findLine(L, 0, 5000) == -1);
}

static void testWrap() {
  char rows[4][32];
  int n = wrapText("and the city hummed in blue", 14, rows[0], 32, 4);
  CHECK(n == 2); CHECK_STR(rows[0], "and the city"); CHECK_STR(rows[1], "hummed in blue");
  n = wrapText("hello", 5, rows[0], 32, 4);
  CHECK(n == 1); CHECK_STR(rows[0], "hello");
  n = wrapText("hello world", 5, rows[0], 32, 4);
  CHECK(n == 2); CHECK_STR(rows[1], "world");
  n = wrapText("abcdefghijk", 5, rows[0], 32, 4);
  CHECK(n == 3); CHECK_STR(rows[0], "abcde"); CHECK_STR(rows[2], "k");
  n = wrapText("one two three four five six", 9, rows[0], 32, 2);
  CHECK(n == 2); CHECK_STR(rows[0], "one two"); CHECK_STR(rows[1], "three..");
  n = wrapText("   ", 9, rows[0], 32, 2);
  CHECK(n == 0);
  n = wrapText("  lead  and   gaps ", 20, rows[0], 32, 2);
  CHECK(n == 1); CHECK_STR(rows[0], "lead and gaps");
}

static void testPlain() {
  LyricLine L[8];
  int n = splitPlainLyrics("Verse one\r\n\n  Verse two  \nCaf\xC3\xA9 three\n\n", 100000, L, 8);
  CHECK(n == 3);
  CHECK_STR(L[0].text, "Verse one"); CHECK_STR(L[1].text, "Verse two"); CHECK_STR(L[2].text, "Cafe three");
  CHECK(L[0].ms == 6000 && L[1].ms == 48000 && L[2].ms == 90000);
  CHECK(splitPlainLyrics("a\nb\nc\nd", 1000, L, 2) == 2);
  CHECK(splitPlainLyrics("", 1000, L, 2) == 0);
  CHECK(findLine(L, 0, 0) == -1);
}

static uint16_t cover64[4096], cover300[300 * 300];

static void testPixels() {
  uint16_t same[4096];
  // resize 64->64 is identity, 300->64 stays close to the real 64px cover
  resizeTo64(cover64, 64, 64, same);
  CHECK(memcmp(same, cover64, sizeof same) == 0);
  resizeTo64(cover300, 300, 300, same);
  long diff = 0;
  for (int i = 0; i < 4096; ++i) diff += labs((long)((same[i] >> 5) & 63) - (long)((cover64[i] >> 5) & 63));
  CHECK(diff / 4096 < 4);  // average green error under 4/63
  // small images upscale (nearest) without crashing
  uint16_t tiny[4] = {1, 2, 3, 4};
  resizeTo64(tiny, 2, 2, same);
  CHECK(same[0] == 1 && same[63] == 2 && same[4095] == 4);
}

// ------------------------------------------------------------ the generated palette
// Nine hand-picked palettes used to live in pets.json; now there is one generator fed by
// whatever colour comes off the cover, so the test has to cover the whole input space
// rather than nine known-good points. contrast565 is the firmware's own, from surface.cpp,
// so these checks measure the code that actually decides what ships to the screen.
static void checkContrast(const char *what, const char *who, uint16_t fg, uint16_t bg, float least) {
  float c = contrast565(fg, bg);
  if (c >= least) { ++passes; return; }
  ++fails;
  printf("FAIL contrast  %-18s %-22s %.2f (want %.2f)\n", what, who, c, least);
}

// Every pair that ends up as text on something, for one generated palette.
static void checkTheme(const Theme &t, const char *who) {
  checkContrast("ink on bg", who, t.ink, t.bg, 7.0f);            // titles, lyrics, the chip
  checkContrast("sub on bg", who, t.sub, t.bg, 4.0f);            // artist, side lyric lines
  checkContrast("ink on card", who, t.ink, t.card, 7.0f);        // the current-line box
  checkContrast("ink on tile", who, t.ink, t.tile, 5.0f);        // picker tile labels
  checkContrast("bg on ink", who, t.bg, t.ink, 7.0f);            // toast banner, name chip
  checkContrast("onInk on ink", who, t.onInk, t.ink, 6.0f);      // a pressed button
  checkContrast("onAccent on accent", who, t.onAccent, t.accent, 4.5f);  // PLAY WITH label
  checkContrast("accent on ink", who, t.accent, t.ink, 3.0f);    // the play icon
  checkContrast("accent vs card", who, t.accent, t.card, 1.4f);  // progress bar, filled or not
  checkContrast("tileEdge vs tile", who, t.tileEdge, t.tile, 1.2f);
}

static void testGeneratedThemes() {
  // A sweep of the whole hue circle at several saturations and brightnesses, in both
  // directions. If any cover colour in here can produce a screen you can't read, the
  // generator's fixing loop didn't converge and this says so by name.
  char who[32];
  int checked = 0;
  for (int r = 0; r <= 255; r += 51)
    for (int g = 0; g <= 255; g += 51)
      for (int b = 0; b <= 255; b += 51) {
        uint16_t c = rgb565((uint8_t)r, (uint8_t)g, (uint8_t)b);
        for (int dark = 0; dark < 2; ++dark) {
          snprintf(who, sizeof who, "#%02X%02X%02X %s", r, g, b, dark ? "dark" : "light");
          checkTheme(themeFromColour(c, dark != 0), who);
          ++checked;
        }
      }
  CHECK(checked == 216 * 2);

  // The palette has to actually follow the colour, not quietly collapse to one grey look.
  Theme red = themeFromColour(rgb565(0xD0, 0x20, 0x20), false);
  Theme blue = themeFromColour(rgb565(0x20, 0x30, 0xD0), false);
  CHECK(red.bg != blue.bg && red.accent != blue.accent);
  // and a dark cover must give a genuinely dark deck
  Theme dark = themeFromColour(rgb565(0xD0, 0x20, 0x20), true);
  CHECK(luminance565(dark.bg) < luminance565(red.bg));
  CHECK(luminance565(dark.ink) > luminance565(dark.bg));
  CHECK(luminance565(red.ink) < luminance565(red.bg));
  // a grey cover stays grey rather than inventing a hue
  Theme grey = themeFromColour(rgb565(0x80, 0x80, 0x80), false);
  int gr = ((grey.bg >> 11) & 31) * 255 / 31, gb = (grey.bg & 31) * 255 / 31;
  CHECK(abs(gr - gb) < 20);
}

// ------------------------------------------------------------ the weather strip
// The network task stores Open-Meteo's raw WMO code, so everything that decides what you
// actually see - the wording and the picture - lives in ui.cpp and is checked here. The
// interesting cases are the gaps: the WMO list is not contiguous, and a code we have never
// heard of must not confidently draw a sun.
static void testWeatherCodes() {
  CHECK(weatherIconFor(0, true) == WI_SUN);
  CHECK(weatherIconFor(0, false) == WI_MOON);   // a clear night is the moon, not a black sun
  CHECK(weatherIconFor(1, true) == WI_SUN);
  CHECK(weatherIconFor(1, false) == WI_MOON);
  CHECK(weatherIconFor(2, true) == WI_CLOUD);   // cloud looks the same by day or night
  CHECK(weatherIconFor(2, false) == WI_CLOUD);
  CHECK(weatherIconFor(3, false) == WI_CLOUD);
  CHECK(weatherIconFor(45, true) == WI_FOG);
  CHECK(weatherIconFor(48, true) == WI_FOG);
  CHECK(weatherIconFor(53, true) == WI_RAIN);
  CHECK(weatherIconFor(57, true) == WI_RAIN);   // freezing drizzle still draws as rain
  CHECK(weatherIconFor(65, true) == WI_RAIN);
  CHECK(weatherIconFor(67, true) == WI_RAIN);
  CHECK(weatherIconFor(73, true) == WI_SNOW);
  CHECK(weatherIconFor(77, true) == WI_SNOW);
  CHECK(weatherIconFor(81, true) == WI_RAIN);   // showers
  CHECK(weatherIconFor(86, true) == WI_SNOW);   // snow showers
  CHECK(weatherIconFor(95, true) == WI_STORM);
  CHECK(weatherIconFor(99, true) == WI_STORM);

  // The holes in the WMO numbering, and everything past the end of it. None of these may
  // come back as a clear sky - an unknown code gets the noncommittal cloud.
  for (int c = 4; c <= 44; ++c) CHECK(weatherIconFor((uint8_t)c, true) == WI_CLOUD);
  for (int c = 46; c <= 50; ++c)  // 48 is icy fog and belongs with 45, not in the gap
    if (c != 48) CHECK(weatherIconFor((uint8_t)c, true) == WI_CLOUD);
  for (int c = 100; c <= 255; ++c) CHECK(weatherIconFor((uint8_t)c, true) == WI_CLOUD);
  for (int c = 0; c <= 255; ++c)
    CHECK(weatherIconFor((uint8_t)c, false) != WI_SUN);  // never the sun after dark

  // No label is ever null or empty, and every one of them has to fit the strip alongside
  // the clock, the centred date and a three-digit temperature.
  for (int c = 0; c <= 255; ++c) {
    const char *l = weatherLabel((uint8_t)c);
    CHECK(l && l[0]);
    char line[64];
    snprintf(line, sizeof(line), "-150F  %s", l);
    CHECK(7 * 2 + 8 + Surface::textWidth(line, 2, true) < 300);  // bold, as drawn
  }
  CHECK_STR(weatherLabel(0), "Clear");
  CHECK_STR(weatherLabel(63), "Rain");
  CHECK_STR(weatherLabel(96), "Storm and hail");
  CHECK_STR(weatherLabel(201), "Weather");      // a code from the future, still printable

  // A stale reading is dropped rather than shown as though it were current.
  CHECK(weatherIsFresh(true, 1000, 1000));
  CHECK(weatherIsFresh(true, 1000, 1000 + WEATHER_STALE_MS - 1));
  CHECK(!weatherIsFresh(true, 1000, 1000 + WEATHER_STALE_MS));
  CHECK(!weatherIsFresh(false, 1000, 1000));    // nothing has ever arrived
  // millis() wraps every 49 days: a reading taken just before the wrap is still fresh just
  // after it, because the subtraction is unsigned.
  CHECK(weatherIsFresh(true, 0xFFFFF000u, 0xFFFFF000u + 60000u));
}

// Everything the location lookup is allowed to believe, and the much longer list of things it
// is not. The reply comes off the public internet, so each of these is a thing a service could
// return - by being compromised, by changing, or just by having a bad day - and none of them
// may reach the screen or the clock.
// The album cover is the only request whose address the deck does not write itself - the URL
// comes out of the Spotify reply - and the only connection that is not pinned, so this host
// check is what stands in for a certificate there. Every entry below is a way a URL can look
// like it points at Spotify while pointing somewhere else.
static void testArtHostCheck() {
  const char *CO = ".scdn.co", *CDN = ".spotifycdn.com";

  // ---- the real thing, in the shapes Spotify actually sends
  CHECK(urlHostHasSuffix("https://i.scdn.co/image/ab67616d00001e02ff", CO));
  CHECK(urlHostHasSuffix("https://mosaic.scdn.co/640/abc", CO));
  CHECK(urlHostHasSuffix("https://lineup-images.scdn.co/x.jpg", CO));
  CHECK(urlHostHasSuffix("https://image-cdn-ak.spotifycdn.com/image/x", CDN));
  CHECK(urlHostHasSuffix("https://image-cdn-fa.spotifycdn.com/image/x", CDN));
  CHECK(urlHostHasSuffix("https://a.b.c.scdn.co/deep", CO));
  // Host names are case-insensitive, ports are allowed, and the path is optional.
  CHECK(urlHostHasSuffix("https://I.SCDN.CO/image/x", CO));
  CHECK(urlHostHasSuffix("https://i.scdn.co:443/image/x", CO));
  CHECK(urlHostHasSuffix("https://i.scdn.co", CO));
  CHECK(urlHostHasSuffix("https://i.scdn.co?v=2", CO));
  CHECK(urlHostHasSuffix("https://i.scdn.co#frag", CO));

  // ---- the suffix appearing somewhere that is not the host
  CHECK(!urlHostHasSuffix("https://evil.example/i.scdn.co/image", CO));        // in the path
  CHECK(!urlHostHasSuffix("https://evil.example/?u=https://i.scdn.co/x", CO)); // in the query
  CHECK(!urlHostHasSuffix("https://evil.example#i.scdn.co", CO));              // in the fragment
  // Userinfo: everything before the '@' is a username, so this host is evil.example.
  CHECK(!urlHostHasSuffix("https://i.scdn.co@evil.example/x", CO));
  CHECK(!urlHostHasSuffix("https://user:pass@evil.example/i.scdn.co", CO));
  // Two '@' - the LAST one separates userinfo from host, so this is still evil.example.
  CHECK(!urlHostHasSuffix("https://a@i.scdn.co@evil.example/x", CO));
  // ...and the mirror image really does reach Spotify, so it must be allowed.
  CHECK(urlHostHasSuffix("https://evil.example@i.scdn.co/x", CO));

  // ---- lookalike domains
  CHECK(!urlHostHasSuffix("https://i.scdn.co.evil.example/x", CO));
  CHECK(!urlHostHasSuffix("https://i.scdn.co.evil.example:443/x", CO));
  CHECK(!urlHostHasSuffix("https://evil-scdn.co/x", CO));      // '-' is not the dot
  CHECK(!urlHostHasSuffix("https://xscdn.co/x", CO));
  CHECK(!urlHostHasSuffix("https://i.scdn.com/x", CO));        // .com, not .co
  CHECK(!urlHostHasSuffix("https://i.spotifycdn.com.evil/x", CDN));
  CHECK(!urlHostHasSuffix("https://scdn.co/x", CO));           // the suffix alone is not a host
  CHECK(!urlHostHasSuffix("https://.scdn.co/x", CO));          // nor is a bare leading dot

  // ---- the wrong scheme, or none
  CHECK(!urlHostHasSuffix("http://i.scdn.co/x", CO));          // plaintext
  CHECK(!urlHostHasSuffix("HTTP://i.scdn.co/x", CO));
  CHECK(!urlHostHasSuffix("ftp://i.scdn.co/x", CO));
  CHECK(!urlHostHasSuffix("//i.scdn.co/x", CO));
  CHECK(!urlHostHasSuffix("i.scdn.co/x", CO));
  CHECK(!urlHostHasSuffix("https:/i.scdn.co/x", CO));          // one slash
  // Eight characters, so a scheme check that merely skipped ahead by the right NUMBER of bytes
  // would land exactly on the host and wave this through. Only comparing the bytes catches it,
  // which makes this the case that proves the scheme check is doing work.
  CHECK(!urlHostHasSuffix("httpx://i.scdn.co/x", CO));
  CHECK(!urlHostHasSuffix("HTTPS//:i.scdn.co/x", CO));

  // ---- degenerate input. The scheme comparison stops at the first mismatch and a NUL always
  // mismatches, so none of these reads past the end of its string.
  CHECK(!urlHostHasSuffix(nullptr, CO));
  CHECK(!urlHostHasSuffix("", CO));
  CHECK(!urlHostHasSuffix("h", CO));
  CHECK(!urlHostHasSuffix("https:", CO));
  CHECK(!urlHostHasSuffix("https://", CO));
  CHECK(!urlHostHasSuffix("https:///x", CO));
  CHECK(!urlHostHasSuffix("https://:443/x", CO));
  CHECK(!urlHostHasSuffix("https://@/x", CO));
  CHECK(!urlHostHasSuffix("https://i.scdn.co/x", nullptr));
  CHECK(!urlHostHasSuffix("https://i.scdn.co/x", ""));
  // A host shorter than the suffix must be rejected before any tail comparison is attempted.
  CHECK(!urlHostHasSuffix("https://a/x", CO));
  CHECK(!urlHostHasSuffix("https://a", CO));
}

static void testGeoHostile() {
  // ---- coordinates: a latitude is a number from a stranger until it is checked
  CHECK(geoCoordsPlausible(40.71, -74.01));
  CHECK(geoCoordsPlausible(-33.87, 151.21));
  CHECK(geoCoordsPlausible(90.0, 180.0));        // the corners are real places
  CHECK(geoCoordsPlausible(-90.0, -180.0));
  CHECK(geoCoordsPlausible(0.5, 0.5));           // near Null Island but not on it
  CHECK(!geoCoordsPlausible(90.1, 0.0));
  CHECK(!geoCoordsPlausible(-90.1, 0.0));
  CHECK(!geoCoordsPlausible(0.0, 180.1));
  CHECK(!geoCoordsPlausible(0.0, -180.1));
  CHECK(!geoCoordsPlausible(1e9, 1e9));
  // (0, 0) is how a service says "no idea", and it is a thousand km out to sea.
  CHECK(!geoCoordsPlausible(0.0, 0.0));
  CHECK(!geoCoordsPlausible(0.001, -0.001));
  // NaN compares false against every bound, so without the explicit check these would pass.
  double nan = strtod("nan", nullptr), inf = strtod("inf", nullptr);
  CHECK(!geoCoordsPlausible(nan, 0.0));
  CHECK(!geoCoordsPlausible(0.0, nan));
  CHECK(!geoCoordsPlausible(inf, 0.0));
  CHECK(!geoCoordsPlausible(0.0, -inf));

  // ---- UTC offsets
  CHECK(geoOffsetPlausible(0));
  CHECK(geoOffsetPlausible(-43200));             // UTC-12, the western edge
  CHECK(geoOffsetPlausible(50400));              // UTC+14, Kiritimati
  CHECK(geoOffsetPlausible(19800));              // UTC+5:30, India
  CHECK(!geoOffsetPlausible(-43201));
  CHECK(!geoOffsetPlausible(50401));
  CHECK(!geoOffsetPlausible(86400));
  CHECK(!geoOffsetPlausible(-2000000000L));

  // ---- the POSIX zone string, including the sign flip that is easy to get backwards.
  // Checked against a real tzset on a PC: "UTC6" really does read six hours behind UTC.
  char tz[24];
  CHECK(geoTzFromOffset(-21600, tz, sizeof(tz))); CHECK_STR(tz, "UTC6");      // US Central
  CHECK(geoTzFromOffset(-18000, tz, sizeof(tz))); CHECK_STR(tz, "UTC5");      // US Eastern
  CHECK(geoTzFromOffset(3600, tz, sizeof(tz)));   CHECK_STR(tz, "UTC-1");     // Central Europe
  CHECK(geoTzFromOffset(0, tz, sizeof(tz)));      CHECK_STR(tz, "UTC0");
  CHECK(geoTzFromOffset(19800, tz, sizeof(tz)));  CHECK_STR(tz, "UTC-5:30");  // India
  CHECK(geoTzFromOffset(20700, tz, sizeof(tz)));  CHECK_STR(tz, "UTC-5:45");  // Nepal
  CHECK(geoTzFromOffset(-12600, tz, sizeof(tz))); CHECK_STR(tz, "UTC3:30");   // Newfoundland
  CHECK(geoTzFromOffset(50400, tz, sizeof(tz)));  CHECK_STR(tz, "UTC-14");
  CHECK(geoTzFromOffset(-43200, tz, sizeof(tz))); CHECK_STR(tz, "UTC12");
  // An implausible offset leaves the previous string alone rather than half-writing a new one.
  strcpy(tz, "UTC5");
  CHECK(!geoTzFromOffset(999999, tz, sizeof(tz)));
  CHECK_STR(tz, "UTC5");
  CHECK(!geoTzFromOffset(0, tz, 4));              // too small to hold any answer
  CHECK(!geoTzFromOffset(0, nullptr, 24));

  // ---- place names, which are the only part of the reply that reaches the screen as text
  char p[40];
  CHECK(geoCleanPlace("Dallas", p, sizeof(p)));            CHECK_STR(p, "Dallas");
  CHECK(geoCleanPlace("  Dallas  ", p, sizeof(p)));        CHECK_STR(p, "Dallas");
  CHECK(geoCleanPlace("New   York", p, sizeof(p)));        CHECK_STR(p, "New York");
  CHECK(geoCleanPlace("New\tYork\r\n", p, sizeof(p)));     CHECK_STR(p, "New York");
  CHECK(geoCleanPlace("Z\xc3\xbcrich", p, sizeof(p)));     CHECK_STR(p, "Zurich");   // umlaut
  CHECK(geoCleanPlace("S\xc3\xa3o Paulo", p, sizeof(p)));  CHECK_STR(p, "Sao Paulo");
  CHECK(geoCleanPlace("Stoke-on-Trent", p, sizeof(p)));    CHECK_STR(p, "Stoke-on-Trent");

  // Refused, and always with an empty buffer rather than whatever was in it before.
  strcpy(p, "stale");
  CHECK(!geoCleanPlace(nullptr, p, sizeof(p)));            CHECK_STR(p, "");
  CHECK(!geoCleanPlace("", p, sizeof(p)));                 CHECK_STR(p, "");
  CHECK(!geoCleanPlace("   ", p, sizeof(p)));              CHECK_STR(p, "");
  CHECK(!geoCleanPlace("12345", p, sizeof(p)));            CHECK_STR(p, "");  // no letters
  CHECK(!geoCleanPlace("...---...", p, sizeof(p)));        CHECK_STR(p, "");
  // Control characters, and the marker asciiFold leaves where it could not spell a character.
  CHECK(!geoCleanPlace("\x01\x02\x03\x7f", p, sizeof(p))); CHECK_STR(p, "");
  // All-Kanji folds to nothing spellable, so no toast rather than a row of boxes.
  CHECK(!geoCleanPlace("\xe6\x9d\xb1\xe4\xba\xac", p, sizeof(p)));
  // A terminal escape sequence must not survive into anything that prints it.
  CHECK(geoCleanPlace("\x1b[31mDallas\x1b[0m", p, sizeof(p)));
  CHECK(!strchr(p, '\x1b'));
  // No '%' survives, so the name is harmless even if someone later passes it where a printf
  // format string belongs. (The caller passes it as an argument; this is the second lock.)
  CHECK(geoCleanPlace("%s%s%n Dallas %100000d", p, sizeof(p)));
  CHECK(!strchr(p, '%'));

  // ---- it must never write past the length it was given. The bytes after the buffer are
  // filled with a sentinel and checked afterwards; a name far longer than any buffer here is
  // the input most likely to walk off the end.
  char longName[600];
  for (size_t i = 0; i + 1 < sizeof(longName); ++i) longName[i] = (char)('a' + (i % 26));
  longName[sizeof(longName) - 1] = 0;
  for (size_t cap = 2; cap <= 48; ++cap) {
    char guarded[64];
    memset(guarded, 0x7F, sizeof(guarded));
    bool ok = geoCleanPlace(longName, guarded, cap);
    CHECK(ok);
    CHECK(strlen(guarded) <= cap - 1);           // fits, including its terminator
    for (size_t i = cap; i < sizeof(guarded); ++i) CHECK(guarded[i] == 0x7F);  // nothing beyond
  }
  // Degenerate capacities are refused outright rather than written to.
  char tiny[8];
  memset(tiny, 0x7F, sizeof(tiny));
  CHECK(!geoCleanPlace("Dallas", tiny, 1));
  CHECK(tiny[1] == 0x7F);
  CHECK(!geoCleanPlace("Dallas", tiny, 0));
  CHECK(!geoCleanPlace("Dallas", nullptr, sizeof(tiny)));
  // An input longer than the fold buffer inside the function, with multi-byte characters
  // straddling where it has to cut: the truncation must not leave a half-written character.
  char wide[700];
  size_t w = 0;
  while (w + 3 < sizeof(wide)) { memcpy(wide + w, "\xc3\xbc", 2); w += 2; }
  wide[w] = 0;
  CHECK(geoCleanPlace(wide, p, sizeof(p)));
  for (size_t i = 0; i < strlen(p); ++i) CHECK((unsigned char)p[i] >= 0x20 && (unsigned char)p[i] <= 0x7E);
}

static void testCoverReading() {
  static uint16_t img[64 * 64];
  uint16_t c = 0;

  // a flat vivid cover gives back its own colour, unexaggerated
  for (int i = 0; i < 64 * 64; ++i) img[i] = rgb565(0xE0, 0x30, 0x40);
  CHECK(dominantColour(img, &c));
  CHECK(abs((int)(((c >> 11) & 31) * 255 / 31) - 0xE0) < 16);
  CHECK(abs((int)((c & 31) * 255 / 31) - 0x40) < 16);

  // a greyscale sleeve has no colour to build from, so the last palette is kept
  for (int i = 0; i < 64 * 64; ++i) { int v = (i % 64) * 4; img[i] = rgb565(v, v, v); }
  CHECK(!dominantColour(img, &c));
  for (int i = 0; i < 64 * 64; ++i) img[i] = 0x0000;
  CHECK(!dominantColour(img, &c));
  for (int i = 0; i < 64 * 64; ++i) img[i] = 0xFFFF;
  CHECK(!dominantColour(img, &c));

  // a vivid quarter beats a near-black majority: area alone must not decide the hue
  for (int i = 0; i < 64 * 64; ++i) img[i] = rgb565(8, 8, 10);
  for (int y = 16; y < 48; ++y)
    for (int x = 16; x < 48; ++x) img[y * 64 + x] = rgb565(0x20, 0xC0, 0xF0);
  CHECK(dominantColour(img, &c));
  CHECK(((c & 31) * 255 / 31) > 150);
  // ...but the deck still goes dark, because brightness comes from the whole cover
  CHECK(coverLuma(img) < 110);

  // brightness, on covers where the answer is not in doubt
  for (int i = 0; i < 64 * 64; ++i) img[i] = 0x0000;
  CHECK(coverLuma(img) < 8);
  for (int i = 0; i < 64 * 64; ++i) img[i] = 0xFFFF;
  CHECK(coverLuma(img) > 247);

  // the real cover is a sunset: warm, and light enough overall for a light deck
  CHECK(dominantColour(cover64, &c));
  CHECK(((c >> 11) & 31) * 255 / 31 > ((c & 31) * 255 / 31));
}

// ------------------------------------------------------------ screen rendering
static uint16_t fb[800 * 480];
static int pushes = 0;
static void pushFn(int x, int y, int w, int h, const uint16_t *px) {
  ++pushes;
  assert(x >= 0 && y >= 0 && x + w <= 800 && y + h <= 480);
  for (int r = 0; r < h; ++r) memcpy(fb + (y + r) * 800 + x, px + r * w, w * 2);
}
static void savePPM(const char *path) {
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6\n800 480\n255\n");
  for (int i = 0; i < 800 * 480; ++i) {
    uint16_t c = fb[i];
    unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63),
                            (unsigned char)((c & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

static const char *SONG_LRC =
    "[00:00.00]\n"
    "[01:58.40]we drove out past the static\n"
    "[02:04.10]and the city hummed in blue\n"
    "[02:10.30]every streetlight was a satellite\n"
    "[02:16.80]and every satellite was you\n"
    "[02:23.00]turn it up, turn it up\n";

// Pure Kanji: no romanisation can reach these, so they must always fall back to humming.
static const char *KANJI_LRC =
    "[00:00.00]\xE6\x9C\xAA\xE6\x9D\xA5\n"
    "[00:06.00]\xE4\xB8\x96\xE7\x95\x8C\n"
    "[00:12.00]\xE6\xB0\xB8\xE9\x81\xA0\n"
    "[00:18.00]\xE5\x85\x89 \xE5\xA4\xA2\n";

// Korean, which romanises cleanly: this is what the panel should show instead of "?".
static const char *KOREAN_LRC =
    "[00:00.00]\xEC\x82\xAC\xEB\x9E\x91\xED\x95\xB4\n"
    "[00:06.00]\xEB\x84\x88\xEB\xAC\xB4 \xEB\xB3\xB4\xEA\xB3\xA0 \xEC\x8B\xB6\xEC\x96\xB4\n"
    "[00:12.00]\xEA\xB7\xB8\xEB\x8C\x80 \xEC\x96\xB4\xEB\x96\xBB\xEA\xB2\x8C\n"
    "[00:18.00]\xEB\x8B\xA4\xEC\x8B\x9C \xEB\xA7\x8C\xEB\x82\x98\xEC\x9E\x90\n";

static LyricLine songLines[32], kanjiLines[8], koreanLines[8];
static int songCount, kanjiCount, koreanCount;

static void fillLyrics(Snapshot &s) {
  s.lyricCount = songCount;
  s.lyricIndex = findLine(songLines, songCount, s.posMs + 250);
  for (int k = 0; k < LYRIC_WINDOW; ++k) {
    int li = s.lyricIndex - 1 + k;
    s.lyricValid[k] = li >= 0 && li < songCount;
    strcpy(s.lyricWin[k], s.lyricValid[k] ? songLines[li].text : "");
  }
}

static Snapshot snap;

static void baseSnap() {
  snap = Snapshot();
  snap.status = ST_OK;
  snap.kind = PK_TRACK;
  snap.isPlaying = true;
  strcpy(snap.title, "NEON STATIC");
  strcpy(snap.artist, "The Night Shifts");
  snap.durationMs = 221000;
  snap.posMs = 134000;
  snap.trackVersion = 1;
  snap.hasArt = true;
  snap.artVersion = 1;
  memcpy(snap.art, cover64, sizeof cover64);
  snap.artColourValid = dominantColour(cover64, &snap.artColour);  // as net.cpp does it
  snap.artDark = coverLuma(cover64) < 110;
  snap.lyricKind = LK_SYNCED;
  snap.lyricsVersion = 1;
  // The strip along the top of the player wants all of this. Set here so every render in
  // the file carries it, which is also how a regression in it gets noticed.
  snap.clockValid = true;
  snap.clockHour = 19;
  snap.clockMin = 42;
  snap.clockSec = 7;
  strcpy(snap.clockDate, "Thu 12 Nov");
  snap.weatherValid = true;
  snap.weatherTemp = 47;
  snap.weatherCode = 53;   // drizzle
  snap.weatherDay = false;
  fillLyrics(snap);
}

static void render(DeckUI &ui, uint32_t now, const char *file, TouchPoint t = TouchPoint()) {
  ui.frame(snap, now, t);
  if (file) savePPM(file);
}

static UIAction tap(DeckUI &ui, uint32_t &now, int x, int y) {
  TouchPoint down; down.down = true; down.x = x; down.y = y;
  UIAction a = ui.frame(snap, now, down); now += 60;
  UIAction b = ui.frame(snap, now, down); now += 60;
  UIAction c = ui.frame(snap, now, TouchPoint()); now += 40;
  return c.type != UIAction::NONE ? c : (b.type != UIAction::NONE ? b : a);
}

int main() {
  FILE *f = fopen("cover64.raw", "rb");
  FILE *f2 = fopen("cover300.raw", "rb");
  if (!f || !f2 || fread(cover64, 2, 4096, f) != 4096 || fread(cover300, 2, 300 * 300, f2) != 300 * 300) {
    printf("Run me from the pc-preview folder (cover64.raw / cover300.raw not found)\n");
    return 2;
  }
  fclose(f); fclose(f2);

  testUrl(); testFold(); testRomanize(); testClean();
  testGeneratedThemes();
  testWeatherCodes();
  testGeoHostile();
  testArtHostCheck();
  testCoverReading(); testLRC(); testWrap(); testPixels(); testPlain();
  songCount = parseLRC(SONG_LRC, songLines, 32);
  CHECK(songCount == 6);
  kanjiCount = parseLRC(KANJI_LRC, kanjiLines, 8);
  CHECK(kanjiCount == 4);
  for (int i = 0; i < kanjiCount; ++i) CHECK(foldIsUnreadable(kanjiLines[i].text));
  koreanCount = parseLRC(KOREAN_LRC, koreanLines, 8);
  CHECK(koreanCount == 4);
  CHECK_STR(koreanLines[0].text, "saranghae");
  for (int i = 0; i < koreanCount; ++i) CHECK(!foldIsUnreadable(koreanLines[i].text));

  // --- player, playing, PIP, 32px cover
  DeckUI ui;
  CHECK(ui.begin(pushFn, 0, false));
  baseSnap();
  uint32_t now = 1000;
  render(ui, now + 300, "out_player_pip.ppm");

  // touch: buttons
  UIAction a = tap(ui, now, 686, 432);   CHECK(a.type == UIAction::PAUSE);
  a = tap(ui, now, 620, 432);            CHECK(a.type == UIAction::PREV);
  a = tap(ui, now, 750, 432);            CHECK(a.type == UIAction::NEXT);
  snap.isPlaying = false;
  a = tap(ui, now, 686, 432);            CHECK(a.type == UIAction::PLAY);
  snap.isPlaying = true;
  // the cover is fixed at its own resolution now, so tapping it is just a nudge to look again
  a = tap(ui, now, 100, 100);            CHECK(a.type == UIAction::REFRESH);
  // a drag is not a tap
  { TouchPoint t; t.down = true; t.x = 686; t.y = 432; ui.frame(snap, now, t); now += 50;
    t.x = 600; ui.frame(snap, now, t); now += 50;
    UIAction r = ui.frame(snap, now, TouchPoint()); now += 50; CHECK(r.type == UIAction::NONE); }

  // tapping the pet is not a transport command, but it does mean somebody is standing at the
  // deck, so it asks for a fresh look rather than waiting out the gap between polls
  a = tap(ui, now, 350, 200);            CHECK(a.type == UIAction::REFRESH);
  // the transport buttons force a poll of their own, so they must not also ask for one
  a = tap(ui, now, 686, 432);            CHECK(a.type == UIAction::PAUSE);
  a = tap(ui, now, 620, 432);            CHECK(a.type == UIAction::PREV);

  // --- long-press the pet -> picker
  { TouchPoint t; t.down = true; t.x = 350; t.y = 200;
    for (int i = 0; i < 20; ++i) { ui.frame(snap, now, t); now += 50; }
    ui.frame(snap, now, TouchPoint()); now += 50; }
  CHECK(ui.inPicker());
  // select BOLT (row 1, col 2) and render
  a = tap(ui, now, 24 + 2 * 158 + 70, 52 + 139 + 60);
  CHECK(a.type == UIAction::NONE);
  render(ui, now, "out_picker_bolt.ppm");
  // press PLAY WITH BOLT
  a = tap(ui, now, 640, 52 + 408 - 16 - 26);
  CHECK(a.type == UIAction::PICK_PET && a.value == 5);
  CHECK(!ui.inPicker());
  render(ui, now + 150, "out_player_bolt.ppm");

  // --- first boot picker
  DeckUI ui2; ui2.begin(pushFn, 0, true);
  render(ui2, 5000, "out_picker_first.ppm");

  // --- all 9 pets on the player (mid-beat), long lyric, toast, states
  const char *names[] = {"pip", "miso", "biscuit", "lily", "boo", "bolt", "rex", "mochi", "gloop"};
  for (int i = 0; i < PET_COUNT; ++i) {
    DeckUI u; u.begin(pushFn, i, false);
    baseSnap();
    snap.posMs = 20000 + i * 9000;
    if (i == 2) { snap.posMs = 131000; strcpy(snap.title, "A Really Quite Long Song Title (That Keeps Going)"); strcpy(snap.artist, "Somebody feat. Someone Else"); }
    fillLyrics(snap);
    char fn[64]; snprintf(fn, sizeof fn, "out_pet_%s.ppm", names[i]);
    render(u, 300 + i * 70, fn);
  }

  { // long current line that needs the smaller font + toast
    DeckUI u; u.begin(pushFn, 3, false);
    baseSnap();
    snap.lyricWin[1][0] = 0;
    static const char *longLine = "I've been running through the city lights all night long and I can't stop now, no I can't stop now";
    strncpy(snap.lyricWin[1], longLine, LYRIC_TEXT_MAX - 1);  // deliberately longer than a line can hold
    snap.lyricWin[1][LYRIC_TEXT_MAX - 1] = 0;
    strcpy(snap.toast, "No active device. Open Spotify on your phone first.");
    snap.toastVersion = 3;
    render(u, 1000, "out_long_toast.ppm");
    // toast disappears after ~4.5 s
    int before = pushes;
    render(u, 7000, "out_long_notoast.ppm");
    CHECK(pushes > before);
  }
  { DeckUI u; u.begin(pushFn, 1, false); baseSnap();
    snap.kind = PK_NOTHING; snap.isPlaying = false; snap.hasArt = false; snap.title[0] = 0; snap.lyricKind = LK_NONE;
    render(u, 1000, "out_napping.ppm"); }
  { DeckUI u; u.begin(pushFn, 4, false); baseSnap();
    snap.status = ST_WIFI; strcpy(snap.statusMsg, "MyHomeWiFi"); snap.hasArt = false;
    render(u, 1000, "out_wifi.ppm"); }
  { DeckUI u; u.begin(pushFn, 7, false); baseSnap();
    snap.isPlaying = false; snap.lyricKind = LK_NOTFOUND;
    render(u, 1000, "out_paused_nolyrics.ppm"); }
  { DeckUI u; u.begin(pushFn, 6, false); baseSnap();
    snap.posMs = 5000; fillLyrics(snap);  // intro, before the first sung line
    render(u, 1000, "out_intro.ppm"); }

  { // a Kanji song: nothing the font can spell, so the panel hums along instead
    DeckUI u; u.begin(pushFn, 3, false);
    baseSnap();
    strcpy(snap.title, "\x01");   // the title folds away too
    strcpy(snap.artist, "\x01");
    snap.lyricsUnreadable = true;
    snap.lyricCount = kanjiCount;
    snap.lyricIndex = findLine(kanjiLines, kanjiCount, 13000);
    CHECK(snap.lyricIndex == 2);
    for (int k = 0; k < LYRIC_WINDOW; ++k) {
      int li = snap.lyricIndex - 1 + k;
      snap.lyricValid[k] = li >= 0 && li < kanjiCount;
      strcpy(snap.lyricWin[k], snap.lyricValid[k] ? kanjiLines[li].text : "");
    }
    render(u, 1000, "out_lyrics_hum.ppm");
  }

  { // Korean, spelled out: readable words where there used to be a single "?"
    DeckUI u; u.begin(pushFn, 7, false);
    baseSnap();
    snap.lyricCount = koreanCount;
    snap.lyricIndex = findLine(koreanLines, koreanCount, 13000);
    for (int k = 0; k < LYRIC_WINDOW; ++k) {
      int li = snap.lyricIndex - 1 + k;
      snap.lyricValid[k] = li >= 0 && li < koreanCount;
      strcpy(snap.lyricWin[k], snap.lyricValid[k] ? koreanLines[li].text : "");
    }
    render(u, 1000, "out_lyrics_korean.ppm");
  }

  { // the sleep clock, on a dark theme: nothing playing for long enough and the deck naps
    DeckUI u; u.begin(pushFn, 4, false);  // BOO
    baseSnap();
    snap.kind = PK_NOTHING;
    snap.isPlaying = false;
    snap.hasArt = false;
    snap.title[0] = 0;
    snap.lyricKind = LK_NONE;
    snap.clockValid = true;
    snap.clockHour = 21;  // must come out as "9:45 PM"
    snap.clockMin = 45;
    snap.clockSec = 12;
    strcpy(snap.clockDate, "Sat 8 Nov");

    uint32_t t = 1000;
    u.frame(snap, t, TouchPoint());
    CHECK(!u.inClock());                 // still the player: the wait hasn't elapsed
    t += SLEEP_AFTER_MS + 100;
    render(u, t, "out_clock.ppm");
    CHECK(u.inClock());

    UIAction a = tap(u, t, 400, 240);    // a touch wakes it
    CHECK(a.type == UIAction::REFRESH);  // and asks Spotify what's playing right now
    CHECK(!u.inClock());
    u.frame(snap, t, TouchPoint());
    CHECK(!u.inClock());                 // and it stays awake for another full wait

    // music starting pulls it straight out of the clock, without waiting for a touch
    t += SLEEP_AFTER_MS + 100;
    u.frame(snap, t, TouchPoint());
    CHECK(u.inClock());
    snap.kind = PK_TRACK;
    snap.isPlaying = true;
    strcpy(snap.title, "NEON STATIC");
    u.frame(snap, t + 50, TouchPoint());
    CHECK(!u.inClock());
  }

  { // the same screen on a light theme, since seven of the nine are light
    DeckUI u; u.begin(pushFn, 0, false);  // PIP
    baseSnap();
    snap.kind = PK_NOTHING;
    snap.isPlaying = false;
    snap.hasArt = false;
    snap.title[0] = 0;
    snap.lyricKind = LK_NONE;
    snap.clockValid = true;
    snap.clockHour = 7;
    snap.clockMin = 8;
    snap.clockSec = 41;  // odd second: the colon is blinked out
    strcpy(snap.clockDate, "Sun 9 Nov");
    uint32_t t = 1000;
    u.frame(snap, t, TouchPoint());
    render(u, t + SLEEP_AFTER_MS + 100, "out_clock_light.ppm");
    CHECK(u.inClock());
  }

  { // the top strip: a cold clear night, then the widest thing it ever has to hold
    DeckUI u; u.begin(pushFn, 0, false);
    baseSnap();
    snap.weatherTemp = 8;
    snap.weatherCode = 0;      // clear...
    snap.weatherDay = false;   // ...at night, so the moon rather than the sun
    snap.clockHour = 23;
    snap.clockMin = 5;
    strcpy(snap.clockDate, "Fri 13 Nov");
    render(u, 500, "out_status_night.ppm");

    snap.weatherTemp = 101;    // three digits, and the longest label there is
    snap.weatherCode = 96;
    snap.weatherDay = true;
    snap.clockHour = 0;        // midnight has to read as 12 AM, not 0 AM
    snap.clockMin = 7;
    render(u, 600, "out_status_long.ppm");
  }

  { // first boot: NTP hasn't answered and no reading has landed, so the strip stays blank
    DeckUI u; u.begin(pushFn, 0, false);
    baseSnap();
    snap.clockValid = false;
    snap.weatherValid = false;
    render(u, 500, "out_status_empty.ppm");
  }

  { // no clock until NTP has answered, however long nothing plays
    DeckUI u; u.begin(pushFn, 0, false);
    baseSnap();
    snap.kind = PK_NOTHING;
    snap.isPlaying = false;
    snap.clockValid = false;
    u.frame(snap, 1000, TouchPoint());
    u.frame(snap, 1000 + SLEEP_AFTER_MS + 100, TouchPoint());
    CHECK(!u.inClock());
  }

  { // One pet, four covers: the whole point is that the screen moves when the song does,
    // so prove it rather than trusting that the colour extraction alone is enough.
    static const uint8_t HUES[4][3] = {{0xD8, 0x2A, 0x3A},   // red
                                       {0x1E, 0x5F, 0xC8},   // blue
                                       {0x2F, 0xA8, 0x55},   // green
                                       {0x7A, 0x36, 0xC0}};  // purple
    uint16_t previous = 0;
    for (int k = 0; k < 4; ++k) {
      DeckUI u; u.begin(pushFn, 3, false);  // LILY every time, so only the cover differs
      baseSnap();
      for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {  // a soft gradient, so it looks like a real sleeve
          int f = 140 + (x + y);
          int r = HUES[k][0] * f / 255, g = HUES[k][1] * f / 255, b = HUES[k][2] * f / 255;
          snap.art[y * 64 + x] = rgb565(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
        }
      snap.artVersion = 10 + k;
      snap.artColourValid = dominantColour(snap.art, &snap.artColour);
      CHECK(snap.artColourValid);
      CHECK(snap.artColour != previous);  // each sleeve gives a different colour
      previous = snap.artColour;

      Theme t = themeFromColour(snap.artColour, snap.artDark);
      CHECK(t.bg != DEFAULT_THEME.bg);    // and each one actually moves the background
      checkTheme(t, "album sweep");

      char fn[32];
      snprintf(fn, sizeof fn, "out_album_%d.ppm", k + 1);
      render(u, 300, fn);
    }
  }

  // --- redraw economy: a steady frame should only push the pet column
  { DeckUI u; u.begin(pushFn, 0, false); baseSnap();
    u.frame(snap, 1000, TouchPoint());
    int before = pushes;
    u.frame(snap, 1050, TouchPoint());
    CHECK(pushes - before == 1);
  }

  printf("%d passed, %d failed\n", passes, fails);
  return fails ? 1 : 0;
}
