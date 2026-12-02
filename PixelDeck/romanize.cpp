// romanize.cpp - see romanize.h.
#include "romanize.h"
#include <string.h>

// Copies s into out, capitalising the first letter when the source was an uppercase
// letter, and reports how many codepoints the caller should skip.
static int emit(char out[12], const char *s, bool upper, int consumed) {
  size_t n = strlen(s);
  if (n > 11) n = 11;
  memcpy(out, s, n);
  out[n] = 0;
  if (upper && out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 32);
  return consumed;
}

// ---------------------------------------------------------------- Hangul
// U+AC00..U+D7A3 is a formula, not a table: every syllable is initial x medial x final,
// so all 11,172 Korean syllables cost us three small lists and a division. Each syllable is
// spelled on its own, with none of Korean's sound-change rules across syllable boundaries
// (a speaker says "gamsahamnida" where this writes "gamsahapnida"); predictable beats
// clever when you're reading along with a song.
static const char *const HAN_INITIAL[19] = {"g", "kk", "n", "d", "tt", "r", "m", "b", "pp", "s",
                                            "ss", "", "j", "jj", "ch", "k", "t", "p", "h"};
static const char *const HAN_MEDIAL[21] = {"a", "ae", "ya", "yae", "eo", "e", "yeo", "ye", "o", "wa",
                                           "wae", "oe", "yo", "u", "wo", "we", "wi", "yu", "eu", "ui", "i"};
static const char *const HAN_FINAL[28] = {"", "k", "k", "k", "n", "n", "n", "t", "l", "k",
                                          "m", "l", "l", "l", "p", "l", "m", "p", "p", "t",
                                          "t", "ng", "t", "t", "k", "t", "p", "t"};

static int hangul(uint32_t cp, char out[12]) {
  uint32_t i = cp - 0xAC00;
  char buf[12];
  buf[0] = 0;
  strcat(buf, HAN_INITIAL[i / (21 * 28)]);
  strcat(buf, HAN_MEDIAL[(i / 28) % 21]);
  strcat(buf, HAN_FINAL[i % 28]);
  return emit(out, buf, false, 1);
}

// ---------------------------------------------------------------- Cyrillic
// U+0410..U+042F (uppercase) and U+0430..U+044F (lowercase) share one list.
static const char *const CYRILLIC[32] = {"a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l",
                                         "m", "n", "o", "p", "r", "s", "t", "u", "f", "kh", "ts", "ch",
                                         "sh", "shch", "", "y", "", "e", "yu", "ya"};

static int cyrillic(uint32_t cp, char out[12]) {
  if (cp >= 0x410 && cp <= 0x42F) return emit(out, CYRILLIC[cp - 0x410], true, 1);
  if (cp >= 0x430 && cp <= 0x44F) return emit(out, CYRILLIC[cp - 0x430], false, 1);
  switch (cp) {                                    // the letters outside the main run
    case 0x401: return emit(out, "yo", true, 1);   // YO
    case 0x451: return emit(out, "yo", false, 1);
    case 0x404: return emit(out, "ye", true, 1);   // Ukrainian YE
    case 0x454: return emit(out, "ye", false, 1);
    case 0x406: return emit(out, "i", true, 1);    // Ukrainian I
    case 0x456: return emit(out, "i", false, 1);
    case 0x407: return emit(out, "yi", true, 1);   // Ukrainian YI
    case 0x457: return emit(out, "yi", false, 1);
    case 0x490: return emit(out, "g", true, 1);    // Ukrainian GHE with upturn
    case 0x491: return emit(out, "g", false, 1);
    case 0x40E: return emit(out, "u", true, 1);    // Belarusian short U
    case 0x45E: return emit(out, "u", false, 1);
  }
  return 0;
}

// ---------------------------------------------------------------- Greek
// U+0391..U+03A9 (uppercase, with a hole at 03A2) and U+03B1..U+03C9 (lowercase).
static const char *const GREEK[25] = {"a", "v", "g", "d", "e", "z", "i", "th", "i", "k", "l", "m", "n",
                                      "x", "o", "p", "r", "s", "s", "t", "y", "f", "ch", "ps", "o"};

static int greek(uint32_t cp, char out[12]) {
  if (cp >= 0x391 && cp <= 0x3A9 && cp != 0x3A2) return emit(out, GREEK[cp - 0x391], true, 1);
  if (cp >= 0x3B1 && cp <= 0x3C9) return emit(out, GREEK[cp - 0x3B1], false, 1);
  switch (cp) {  // accented vowels and the odd ones out
    case 0x386: return emit(out, "a", true, 1);
    case 0x388: return emit(out, "e", true, 1);
    case 0x389: return emit(out, "i", true, 1);
    case 0x38A: case 0x3AA: return emit(out, "i", true, 1);
    case 0x38C: return emit(out, "o", true, 1);
    case 0x38E: case 0x3AB: return emit(out, "y", true, 1);
    case 0x38F: return emit(out, "o", true, 1);
    case 0x3AC: return emit(out, "a", false, 1);
    case 0x3AD: return emit(out, "e", false, 1);
    case 0x3AE: return emit(out, "i", false, 1);
    case 0x3AF: case 0x3CA: case 0x390: return emit(out, "i", false, 1);
    case 0x3CC: return emit(out, "o", false, 1);
    case 0x3CD: case 0x3CB: case 0x3B0: return emit(out, "y", false, 1);
    case 0x3CE: return emit(out, "o", false, 1);
  }
  return 0;
}

// ---------------------------------------------------------------- Japanese kana
// Hiragana U+3041..U+3096. Katakana U+30A1..U+30F6 is the identical list shifted by 0x60,
// so both scripts share one table. Kanji is not here: that needs a reading dictionary.
static const char *const KANA[86] = {
    "a", "a", "i", "i", "u", "u", "e", "e", "o", "o",                     // 3041 small a .. 304A o
    "ka", "ga", "ki", "gi", "ku", "gu", "ke", "ge", "ko", "go",           // 304B ka .. 3054 go
    "sa", "za", "shi", "ji", "su", "zu", "se", "ze", "so", "zo",          // 3055 sa .. 305E zo
    "ta", "da", "chi", "ji", "tsu", "tsu", "zu", "te", "de", "to", "do",  // 305F ta .. 3069 do
    "na", "ni", "nu", "ne", "no",                                         // 306A na .. 306E no
    "ha", "ba", "pa", "hi", "bi", "pi", "fu", "bu", "pu",                 // 306F ha .. 3077 pu
    "he", "be", "pe", "ho", "bo", "po",                                   // 3078 he .. 307D po
    "ma", "mi", "mu", "me", "mo",                                         // 307E ma .. 3082 mo
    "ya", "ya", "yu", "yu", "yo", "yo",                                   // 3083 small ya .. 3088 yo
    "ra", "ri", "ru", "re", "ro",                                         // 3089 ra .. 308D ro
    "wa", "wa", "wi", "we", "wo", "n", "vu", "ka", "ke"};                 // 308E small wa .. 3096 small ke

#define KANA_SMALL_TSU 0x22  // 3063
#define KANA_SMALL_YA 0x42   // 3083
#define KANA_SMALL_YU 0x44   // 3085
#define KANA_SMALL_YO 0x46   // 3087

static int kanaIndex(uint32_t cp) {
  if (cp >= 0x3041 && cp <= 0x3096) return (int)(cp - 0x3041);
  if (cp >= 0x30A1 && cp <= 0x30F6) return (int)(cp - 0x30A1);
  return -1;
}

static bool isVowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

static int kana(uint32_t cp, uint32_t next, char prev, char out[12]) {
  if (cp == 0x30FC) {  // the long-vowel mark stretches whatever vowel came before it
    if (!isVowel(prev)) return 0;
    char v[2] = {prev, 0};
    return emit(out, v, false, 1);
  }
  if (cp == 0x30FB) return emit(out, " ", false, 1);  // katakana middle dot

  int i = kanaIndex(cp);
  if (i < 0) return 0;

  if (i == KANA_SMALL_TSU) {
    // The small tsu doubles the consonant that follows, so spell just that one letter and
    // leave the kana itself to the next pass: small tsu + ki gives "k" then "ki" = "kki".
    char nxt[12];
    if (kanaIndex(next) < 0 || !romanizeCp(next, 0, 0, nxt) || isVowel(nxt[0])) return 0;
    char one[2] = {nxt[0], 0};
    if (nxt[0] == 'c' && nxt[1] == 'h') one[0] = 't';  // small tsu + chi is "tchi", not "cchi"
    return emit(out, one, false, 1);
  }

  const char *base = KANA[i];
  int ni = kanaIndex(next);
  if (ni == KANA_SMALL_YA || ni == KANA_SMALL_YU || ni == KANA_SMALL_YO) {
    size_t n = strlen(base);
    if (n >= 2 && base[n - 1] == 'i') {  // only the -i syllables take a small y
      // shi/chi/ji lose the y as well: shi + small ya is "sha", not "shya".
      bool soft = strcmp(base, "shi") == 0 || strcmp(base, "chi") == 0 || strcmp(base, "ji") == 0;
      const char *tail;
      if (ni == KANA_SMALL_YA) tail = soft ? "a" : "ya";
      else if (ni == KANA_SMALL_YU) tail = soft ? "u" : "yu";
      else tail = soft ? "o" : "yo";
      char buf[12];
      memcpy(buf, base, n - 1);
      buf[n - 1] = 0;
      strcat(buf, tail);
      return emit(out, buf, false, 2);
    }
  }
  return emit(out, base, false, 1);
}

// ---------------------------------------------------------------- Devanagari
// Consonants carry an inherent "a". A vowel sign replaces it and a virama removes it, so
// both of those are read from the next codepoint and consumed along with the consonant.
static const char *const DEVA_CONSONANT[37] = {  // 0915 ka .. 0939 ha
    "k", "kh", "g", "gh", "ng", "ch", "chh", "j", "jh", "ny", "t", "th", "d", "dh", "n", "t", "th",
    "d", "dh", "n", "n", "p", "ph", "b", "bh", "m", "y", "r", "r", "l", "l", "l", "v", "sh", "sh",
    "s", "h"};
static const char *const DEVA_SIGN[15] = {  // 093E aa .. 094C au, every slot in use
    "aa", "i", "ii", "u", "uu", "ri", "rii", "e", "e", "e", "ai", "o", "o", "o", "au"};

static const char *devaSign(uint32_t cp) {
  if (cp < 0x93E || cp > 0x94C) return nullptr;
  return DEVA_SIGN[cp - 0x93E];
}

// Is the next codepoint still part of this word? Hindi drops the inherent "a" at the end
// of a word, so "pyaar" rather than "pyaara".
static bool devaContinues(uint32_t cp) {
  return (cp >= 0x904 && cp <= 0x939) || (cp >= 0x93E && cp <= 0x94D) || (cp >= 0x958 && cp <= 0x963);
}

static int devanagari(uint32_t cp, uint32_t next, char out[12]) {
  if (cp >= 0x915 && cp <= 0x939) {
    char buf[12];
    buf[0] = 0;
    strcat(buf, DEVA_CONSONANT[cp - 0x915]);
    const char *sign = devaSign(next);
    if (sign) {
      strcat(buf, sign);
      return emit(out, buf, false, 2);
    }
    if (next == 0x94D) return emit(out, buf, false, 2);   // virama: no vowel at all
    if (devaContinues(next)) strcat(buf, "a");            // the inherent vowel, mid-word
    return emit(out, buf, false, 1);
  }
  switch (cp) {
    case 0x905: return emit(out, "a", false, 1);
    case 0x906: return emit(out, "aa", false, 1);
    case 0x907: return emit(out, "i", false, 1);
    case 0x908: return emit(out, "ii", false, 1);
    case 0x909: return emit(out, "u", false, 1);
    case 0x90A: return emit(out, "uu", false, 1);
    case 0x90B: return emit(out, "ri", false, 1);
    case 0x90F: return emit(out, "e", false, 1);
    case 0x910: return emit(out, "ai", false, 1);
    case 0x913: return emit(out, "o", false, 1);
    case 0x914: return emit(out, "au", false, 1);
    case 0x901: case 0x902: return emit(out, "n", false, 1);  // chandrabindu, anusvara
    case 0x903: return emit(out, "h", false, 1);              // visarga
    case 0x93C: case 0x94D: return emit(out, "", false, 1);   // nukta, a stranded virama
    case 0x964: case 0x965: return emit(out, ".", false, 1);  // danda
  }
  if (cp >= 0x966 && cp <= 0x96F) {  // Devanagari digits
    char d[2] = {(char)('0' + (cp - 0x966)), 0};
    return emit(out, d, false, 1);
  }
  return 0;
}

// ---------------------------------------------------------------- entry point
int romanizeCp(uint32_t cp, uint32_t next, char prev, char out[12]) {
  out[0] = 0;
  if (cp >= 0xAC00 && cp <= 0xD7A3) return hangul(cp, out);
  if (cp >= 0x400 && cp <= 0x4FF) return cyrillic(cp, out);
  if (cp >= 0x370 && cp <= 0x3FF) return greek(cp, out);
  if ((cp >= 0x3041 && cp <= 0x3096) || (cp >= 0x30A1 && cp <= 0x30FC)) return kana(cp, next, prev, out);
  if (cp >= 0x900 && cp <= 0x97F) return devanagari(cp, next, out);
  return 0;
}
