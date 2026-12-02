// geo_util.h - checking and converting what the location lookup sends back.
//
// Split out from geo.cpp because none of it needs a network, a clock or an Arduino: every
// function here is a pure transformation of untrusted bytes into something the rest of the
// firmware is allowed to believe. That makes the interesting cases - a hostile place name, an
// impossible latitude, a time zone from nowhere - testable on a PC, which is where they are
// tested. See testGeoHostile() in pc-preview/host_test.cpp.
//
// Kept free of Arduino headers so it can be unit-tested on a PC.
#pragma once
#include <stddef.h>

// Are these coordinates somewhere on Earth? Rejects the out-of-range, the not-a-number, and
// exactly (0, 0) - which is a thousand kilometres off West Africa and, far more often, what a
// service returns when it has no idea. Treating "no idea" as the Gulf of Guinea would show a
// confident temperature for the middle of the ocean.
bool geoCoordsPlausible(double lat, double lon);

// Is this a UTC offset any inhabited place actually uses? The real range is UTC-12 to UTC+14.
bool geoOffsetPlausible(long seconds);

// Turns a UTC offset in seconds into a POSIX TZ string, which is the only time zone format
// newlib understands - the IANA name these services also return ("America/Chicago") needs a
// zone database the ESP32 does not carry.
//
// Note the sign flip: POSIX counts westward as positive, so US Central (UTC-6) is "UTC6" and
// India (UTC+5:30) is "UTC-5:30". Verified against a real tzset, not assumed.
// False on an implausible offset, leaving `out` untouched.
bool geoTzFromOffset(long seconds, char *out, size_t outSize);

// Copies a place name out of a JSON reply into a fixed buffer, keeping only what the 5x9 pixel
// font can actually draw: the name is ASCII-folded first (so Zurich survives its umlaut), then
// stripped to printable ASCII, then collapsed and trimmed.
//
// Always NUL-terminates, never reads or writes past either end, and returns false when nothing
// worth showing survived - an all-Kanji city name folds to unspellable markers, and no toast is
// better than a row of boxes. A name with no letters in it at all is also refused, which is
// most of what a junk reply looks like.
//
// '%' is dropped on the way through. No place is named with one, and it means that even if
// someone later passes this straight to showToast() as a format string instead of an argument,
// there is nothing in it to interpret. The callers pass it as an argument; this is the belt to
// that pair of braces.
bool geoCleanPlace(const char *in, char *out, size_t outSize);
