// surface.cpp - see surface.h
#include "surface.h"
#include "font5x9.h"
#include "textutil.h"  // FOLD_UNKNOWN
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
void *deckAlloc(size_t bytes) {
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(bytes);
}
#else
void *deckAlloc(size_t bytes) { return malloc(bytes); }
#endif

uint16_t blend565(uint16_t a, uint16_t b, int t) {
  if (t <= 0) return a;
  if (t >= 255) return b;
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + ((br - ar) * t + 127) / 255;
  int g = ag + ((bg - ag) * t + 127) / 255;
  int bl = ab + ((bb - ab) * t + 127) / 255;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

static float toLinear565(int v) {
  float c = v / 255.0f;
  return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

float luminance565(uint16_t c) {
  float r = toLinear565(((c >> 11) & 31) * 255 / 31);
  float g = toLinear565(((c >> 5) & 63) * 255 / 63);
  float b = toLinear565((c & 31) * 255 / 31);
  return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

float contrast565(uint16_t a, uint16_t b) {
  float la = luminance565(a), lb = luminance565(b);
  if (la < lb) { float t = la; la = lb; lb = t; }
  return (la + 0.05f) / (lb + 0.05f);
}

bool Surface::alloc(int width, int height) {
  w = width;
  h = height;
  px = (uint16_t *)deckAlloc((size_t)w * h * 2);
  return px != nullptr;
}

void Surface::fill(uint16_t c) {
  for (int i = 0, n = w * h; i < n; ++i) px[i] = c;
}

void Surface::fillRect(int x, int y, int rw, int rh, uint16_t c) {
  int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
  int x1 = x + rw > w ? w : x + rw, y1 = y + rh > h ? h : y + rh;
  for (int yy = y0; yy < y1; ++yy) {
    uint16_t *row = px + yy * w;
    for (int xx = x0; xx < x1; ++xx) row[xx] = c;
  }
}

void Surface::frame(int x, int y, int rw, int rh, int t, uint16_t c) {
  fillRect(x, y, rw, t, c);
  fillRect(x, y + rh - t, rw, t, c);
  fillRect(x, y, t, rh, c);
  fillRect(x + rw - t, y, t, rh, c);
}

void Surface::fillOval(int x, int y, int rw, int rh, uint16_t c) {
  // Pixel-stepped ellipse: one horizontal span per row.
  float a = rw / 2.0f, b = rh / 2.0f;
  for (int yy = 0; yy < rh; ++yy) {
    float dy = (yy + 0.5f - b) / b;
    float span = 1.0f - dy * dy;
    if (span <= 0) continue;
    // integer sqrt approximation is fine here; use a few Newton steps
    float s = span, r = span;
    for (int i = 0; i < 6; ++i) r = 0.5f * (r + s / r);
    int half = (int)(a * r + 0.5f);
    fillRect(x + (int)a - half, y + yy, half * 2, 1, c);
  }
}

int Surface::textWidth(const char *s, int scale, bool bold) {
  int n = (int)strlen(s);
  if (n == 0) return 0;
  return n * 6 * scale - scale + (bold ? 1 : 0);
}

int Surface::text(int x, int y, const char *s, int scale, uint16_t c, bool bold) {
  int cx = x;
  for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
    unsigned char ch = *p;
    if (ch == FOLD_UNKNOWN) ch = 127;  // text we can't spell draws as a music note
    else if (ch < FONT_FIRST || ch > FONT_LAST) ch = '?';
    const uint8_t *g = FONT5x9[ch - FONT_FIRST];
    for (int row = 0; row < FONT_H; ++row) {
      uint8_t bits = g[row];
      if (!bits) continue;
      for (int col = 0; col < FONT_W; ++col) {
        if (bits & (0x10 >> col)) {
          fillRect(cx + col * scale, y + row * scale, scale + (bold ? 1 : 0), scale, c);
        }
      }
    }
    cx += 6 * scale;
  }
  return cx - x - scale + (bold ? 1 : 0);
}

void Surface::sprite(const Pet &pet, int x, int y, int cw, int ch, char swapKey, uint16_t swapColor) {
  for (int r = 0; r < 12; ++r) {
    const char *row = pet.art[r];
    for (int c = 0; c < 12; ++c) {
      char k = row[c];
      if (k == '.') continue;
      uint16_t col = 0;
      if (swapKey && k == swapKey) col = swapColor;
      else
        for (int i = 0; i < 6 && pet.pal[i].key; ++i)
          if (pet.pal[i].key == k) { col = pet.pal[i].rgb565; break; }
      fillRect(x + c * cw, y + r * ch, cw, ch, col);
    }
  }
}

void Surface::blitScaled(const uint16_t *src, int sw, int sh, int x, int y, int scale) {
  for (int sy = 0; sy < sh; ++sy)
    for (int sx = 0; sx < sw; ++sx)
      fillRect(x + sx * scale, y + sy * scale, scale, scale, src[sy * sw + sx]);
}

void Surface::icon(const uint8_t (*rects)[4], int count, int x, int y, int scale, uint16_t c) {
  for (int i = 0; i < count; ++i)
    fillRect(x + rects[i][0] * scale, y + rects[i][1] * scale, rects[i][2] * scale, rects[i][3] * scale, c);
}
