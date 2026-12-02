// art.cpp - downloads the album cover and turns it into 64x64 RGB565 pixels.
// Colours are never altered: the UI later averages these pixels down to 32 or 16 per side
// and scales them up with hard edges, which is what gives the "real cover, in pixels" look.
//
// TLS note, and it is the one place in the deck that differs. This connection is NOT pinned,
// unlike every other request the firmware makes. Spotify serves cover images from several
// hosts behind different certificate authorities - i.scdn.co and image-cdn-*.spotifycdn.com
// are DigiCert, mosaic.scdn.co is GlobalSign, on an intermediate that is rotated every
// quarter. Pinning that would mean covers silently vanishing whenever Spotify moved a CDN,
// and the thing an impostor gains here is a wrong picture, not a credential.
//
// What is done instead:
//   - the URL now arrives over a pinned, authenticated api.spotify.com connection, so nobody
//     on the network can substitute it in the first place;
//   - the host is checked against Spotify's own image domains below, because this is the only
//     request whose address the deck did not write itself;
//   - the body is capped at JPG_MAX and a reply that won't declare its length is refused, so
//     a hostile host cannot do more than waste a few seconds.
// The residual risk is a crafted JPEG against the decoder. If that bothers you, pin this to
// ROOT_DIGICERT_G2 and accept losing playlist mosaics.
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <JPEGDEC.h>
#include "net.h"
#include "surface.h"  // deckAlloc
#include "textutil.h"  // urlHostHasSuffix

#define JPG_MAX (160 * 1024)  // Spotify's 64 px cover is ~3 KB; 640 px is ~100 KB
#define DEC_MAX 160           // decode at most 160x160 (JPEGDEC can scale down 2/4/8x while decoding)

static JPEGDEC jpeg;          // ~17 KB object: keep it off the task stack
static uint8_t *jpgBuf = nullptr;
static uint16_t *decBuf = nullptr;
static int decW = 0, decH = 0;

static int onJpegBlock(JPEGDRAW *d) {
  // JPEGDEC hands us the image in small blocks; copy each into our full-size buffer.
  for (int y = 0; y < d->iHeight; ++y) {
    int dy = d->y + y;
    if (dy >= decH) break;
    for (int x = 0; x < d->iWidth; ++x) {
      int dx = d->x + x;
      if (dx < decW) decBuf[dy * decW + dx] = d->pPixels[y * d->iWidth + x];
    }
  }
  return 1;  // keep going
}

bool fetchArt(const char *url, uint16_t *out64, uint32_t budgetMs) {
  // Spotify's image hosts, and nowhere else. urlHostHasSuffix matches on the host only, so a
  // path or a userinfo field that merely mentions one of these does not get through.
  if (!urlHostHasSuffix(url, ".scdn.co") && !urlHostHasSuffix(url, ".spotifycdn.com")) {
    DLOG("[art] not a Spotify image host, refusing: %.100s\n", url ? url : "(none)");
    return false;
  }
  uint32_t deadline = millis() + budgetMs;
  if (!jpgBuf) jpgBuf = (uint8_t *)deckAlloc(JPG_MAX);
  if (!decBuf) decBuf = (uint16_t *)deckAlloc(DEC_MAX * DEC_MAX * 2);
  if (!jpgBuf || !decBuf) return false;

  WiFiClientSecure client;
  client.setInsecure();  // deliberately, and only here - see the TLS note at the top
  client.setHandshakeTimeout(12);
  HTTPClient http;
  http.setReuse(false);
  // Refused: a redirect is how an allowed host would hand the download to one that isn't.
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  http.setConnectTimeout((int)(budgetMs < 8000 ? budgetMs : 8000));
  http.setTimeout((uint16_t)budgetMs);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  int len = http.getSize();
  if (code != 200 || len <= 0 || len > JPG_MAX) {
    DLOG("[art] HTTP %d, size %d\n", code, len);
    http.end();
    return false;
  }
  auto *stream = http.getStreamPtr();
  int got = 0;
  while (got < len && (int32_t)(deadline - millis()) > 0) {
    int avail = stream->available();
    if (avail > 0) got += stream->readBytes(jpgBuf + got, min(avail, len - got));
    else vTaskDelay(pdMS_TO_TICKS(5));
  }
  http.end();
  if (got != len) {
    DLOG("[art] gave up after %d of %d bytes (ART_BUDGET_MS)\n", got, len);
    return false;
  }

  if (!jpeg.openRAM(jpgBuf, len, onJpegBlock)) {
    DLOG("[art] not a JPEG JPEGDEC can read (progressive?)\n");
    return false;
  }
  int w = jpeg.getWidth(), h = jpeg.getHeight();
  int shift = 0;
  while (((w >> shift) > DEC_MAX || (h >> shift) > DEC_MAX) && shift < 3) ++shift;
  decW = (w + (1 << shift) - 1) >> shift;
  decH = (h + (1 << shift) - 1) >> shift;
  if (decW > DEC_MAX || decH > DEC_MAX) {
    jpeg.close();
    return false;
  }
  int options = shift == 1 ? JPEG_SCALE_HALF : shift == 2 ? JPEG_SCALE_QUARTER : shift == 3 ? JPEG_SCALE_EIGHTH : 0;
  memset(decBuf, 0, decW * decH * 2);
  jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
  int ok = jpeg.decode(0, 0, options);
  jpeg.close();
  if (!ok) return false;
  resizeTo64(decBuf, decW, decH, out64);
  DLOG("[art] %dx%d jpeg -> 64x64\n", w, h);
  return true;
}
