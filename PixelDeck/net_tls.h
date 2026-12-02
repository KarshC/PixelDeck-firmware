// net_tls.h - the security floor under the location and weather lookups (net_tls.cpp).
//
// Kept out of net.h deliberately. These are the only declarations in the project that need the
// TLS and HTTP classes in scope, and net.h is included by the UI side, which should not be
// dragging a TLS stack through its build for the sake of three functions it never calls.
#pragma once
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <stddef.h>

// Is the clock sane enough to judge a certificate's validity dates? False until NTP answers,
// and false again for a figure too silly to be a date - see the floor in net_tls.cpp.
bool deckClockUsable();

// Pins `client` to `rootPem` (one PEM, or several concatenated) and nothing else, and sets the
// handshake timeout. With DECK_TLS_VERIFY at 0 this is where the deck falls back to accepting
// whoever answers, so it is the single place that decision is made.
void deckPin(WiFiClientSecure &client, const char *rootPem);

// Opens `url` pinned to `rootPem` and to nothing else, with redirects refused and a generic
// User-Agent. False = the request was never made.
bool deckBeginSecure(HTTPClient &http, WiFiClientSecure &client, const char *url,
                     const char *rootPem);

// Reads the reply into `buf`, refusing anything that doesn't fit rather than growing to meet
// it. Always NUL-terminates. False = nothing usable was read, and it has logged why.
bool deckReadBounded(HTTPClient &http, char *buf, size_t cap);
