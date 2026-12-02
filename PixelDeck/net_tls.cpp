// net_tls.cpp - the security floor under the location and weather lookups.
//
// Three jobs, all of them about not trusting the other end of the wire:
//
//   deckClockUsable   a certificate is only valid between two dates, so checking one needs a
//                     clock. The ESP32 boots in 1970 and would reject every certificate on
//                     earth, so these fetches wait for NTP rather than quietly giving up.
//   deckBeginSecure   opens the request pinned to one root CA, with redirects refused.
//   deckReadBounded   reads the reply into a fixed buffer and refuses anything larger, via
//                     HTTPClient so that a chunked reply is de-chunked on the way in.
//
// The last one is the least obvious and the most worth having. http.getString() grows a String
// to whatever the server sends; a service that got compromised, or simply changed, could hand
// the deck a hundred megabytes and take the network task down with it. A weather reading is
// 400 bytes. Anything claiming to be much bigger than that is not a weather reading.
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <string.h>
#include <time.h>
#include "net.h"
#include "net_tls.h"

// Certificate validity is checked against the clock, so a clock an attacker can move is a way
// to make an expired certificate look current. NTP is plain unauthenticated UDP, so that is not
// a hypothetical. A floor near the build date means a certificate that expired before this
// firmware existed can never be made to validate by winding the clock back to its heyday.
// Bump it if you are building this years from now; it only ever gets more protective.
#ifndef DECK_TLS_VERIFY
#error "DECK_TLS_VERIFY is not defined. An #if on a missing macro is silently false, which \
would disable certificate checking without saying so - define it in config.h."
#endif

#define CLOCK_FLOOR 1793491200L   // 1 Nov 2026
#define CLOCK_CEIL  4102444800L   // 1 Jan 2100: past this the clock is garbage, not skewed

bool deckClockUsable() {
  time_t now = time(nullptr);
  return now > CLOCK_FLOOR && now < CLOCK_CEIL;
}

void deckPin(WiFiClientSecure &client, const char *rootPem) {
#if DECK_TLS_VERIFY
  // With a CA set, mbedTLS checks the whole chain AND that the name on the certificate matches
  // the host we asked for, so both halves of "is this really them" are covered. A valid
  // certificate from any CA that is not this root is still refused.
  client.setCACert(rootPem);
#else
  (void)rootPem;
  client.setInsecure();  // encrypted, but anyone on the path can answer for the server
#endif
  client.setHandshakeTimeout(12);  // seconds; the library default is 120
}

bool deckBeginSecure(HTTPClient &http, WiFiClientSecure &client, const char *url,
                     const char *rootPem) {
  deckPin(client, rootPem);
  http.setReuse(false);
  // Refused rather than followed: a redirect would send the request to a host this pinned root
  // was never meant to vouch for, which is exactly the move pinning is supposed to stop.
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setConnectTimeout(8000);
  http.setTimeout(10000);
  if (!http.begin(client, url)) return false;
  // Generic on purpose. The deck has no business announcing who owns it to a service that only
  // needs to answer a question about the weather.
  http.setUserAgent("PixelDeck/1.0 (ESP32 desk display)");
  return true;
}

// A write-only Stream that keeps at most cap-1 bytes and notes that the rest were dropped.
//
// It exists because HTTPClient is the only thing that knows how to undo chunked transfer
// encoding, and the only way to ask it to is to hand it a Stream. An earlier version of this
// file read http.getStreamPtr() directly, which hands back the RAW framing instead - a hex
// length, the body, a zero-length chunk - and api.open-meteo.com sends exactly that. A JSON
// parser makes nothing of "19c\r\n{\"latitude\"...", so the weather failed on every poll with
// "couldn't parse the reply" while the location, whose service sends a Content-Length, worked
// fine. Chunked replies are the default for a lot of JSON APIs; do not go back to the socket.
//
// write() always claims to have taken everything, because writeToStream treats a short write as
// a failure, retries once and then gives up. The cap is still enforced - surplus bytes are
// dropped and `overflowed` is set - so an enormous reply costs time, bounded by the HTTP
// timeout, but never memory.
class BoundedSink : public Stream {
 public:
  BoundedSink(char *buf, size_t cap) : buf_(buf), cap_(cap) {}
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t *data, size_t len) override {
    size_t room = cap_ > n_ + 1 ? cap_ - 1 - n_ : 0;
    size_t take = len < room ? len : room;
    if (take) memcpy(buf_ + n_, data, take);
    n_ += take;
    buf_[n_] = 0;
    if (take < len) overflowed_ = true;
    return len;
  }
  int available() override { return 0; }  // write-only: nothing reads back out of this
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  size_t length() const { return n_; }
  bool overflowed() const { return overflowed_; }

 private:
  char *buf_;
  size_t cap_, n_ = 0;
  bool overflowed_ = false;
};

bool deckReadBounded(HTTPClient &http, char *buf, size_t cap) {
  buf[0] = 0;
  if (cap < 2) return false;
  // -1 when the reply is chunked and so won't say up front. That is not a refusal on its own:
  // the sink below caps it either way. A reply that declares something huge is refused here
  // without reading a byte of it.
  int declared = http.getSize();
  if (declared > (int)(cap - 1)) {
    DLOG("[tls] reply claims %d bytes, cap is %u - refused unread\n", declared,
         (unsigned)(cap - 1));
    return false;
  }

  BoundedSink sink(buf, cap);
  int written = http.writeToStream(&sink);  // undoes chunking; identity passes straight through
  if (sink.overflowed()) {
    DLOG("[tls] reply larger than the %u byte cap - discarded\n", (unsigned)(cap - 1));
    buf[0] = 0;  // a truncated fragment is worse than nothing: never hand one to the parser
    return false;
  }
  if (written < 0) {
    DLOG("[tls] reply failed mid-read (%d) after %u bytes\n", written, (unsigned)sink.length());
    buf[0] = 0;
    return false;
  }
  return sink.length() > 0;
}
