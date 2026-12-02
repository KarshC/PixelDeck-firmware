// romanize.h - spells non-Latin scripts in Latin letters so the 5x9 ASCII font can show them.
//
// Covers the scripts where transliteration is mechanical: Hangul (pure arithmetic),
// Cyrillic, Greek, Japanese kana and Devanagari. Kanji and Chinese need a per-character
// reading dictionary that wouldn't fit in flash, so they fall back to FOLD_UNKNOWN and
// the lyrics panel hums along instead.
//
// Kept free of Arduino headers so it can be unit-tested on a PC.
#pragma once
#include <stdint.h>

// Spells one codepoint, sometimes consuming the next one too.
//   cp    the codepoint to spell
//   next  the one after it (0 at the end of the text). Some pairs combine: kana digraphs
//         (ki + small ya = "kya"), and Devanagari consonants with a vowel sign or virama.
//   prev  the last Latin letter already written, for the kana long-vowel mark.
//   out   receives the spelling, NUL-terminated. It may legitimately come back empty:
//         a Cyrillic hard sign spells to nothing at all.
// Returns how many codepoints the spelling covers (1 or 2), or 0 if we can't spell it.
int romanizeCp(uint32_t cp, uint32_t next, char prev, char out[12]);
