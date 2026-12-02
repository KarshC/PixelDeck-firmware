// surface.h - a tiny off-screen RGB565 canvas.
// The UI draws a region into a Surface, then pushes the finished rectangle to the
// screen in one go. That avoids flicker (you never see a half-drawn region) and
// keeps the drawing code free of hardware details so it can be tested on a PC.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "pets.h"

// RGB565 helpers
static inline constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}
uint16_t blend565(uint16_t a, uint16_t b, int amount255);  // 0 = a, 255 = b

// Relative luminance (0..1) and the WCAG contrast ratio (1..21) between two colours.
// Used to keep a theme readable while it leans toward an album cover, and by the PC tests.
float luminance565(uint16_t c);
float contrast565(uint16_t a, uint16_t b);

// Allocates in PSRAM on the ESP32 (falls back to normal RAM), plain malloc on a PC.
void *deckAlloc(size_t bytes);

struct Surface {
  int w = 0, h = 0;
  uint16_t *px = nullptr;

  bool alloc(int width, int height);
  void fill(uint16_t c);
  void fillRect(int x, int y, int rw, int rh, uint16_t c);
  void frame(int x, int y, int rw, int rh, int thickness, uint16_t c);  // hollow box
  void fillOval(int x, int y, int rw, int rh, uint16_t c);             // for shadows

  // Pixel-font text. scale = size multiplier (font is 5x9, 6px advance at scale 1).
  // bold draws each glyph twice, one pixel apart. Returns the drawn width.
  int text(int x, int y, const char *s, int scale, uint16_t c, bool bold = false);
  static int textWidth(const char *s, int scale, bool bold = false);
  static int charAdvance(int scale) { return 6 * scale; }
  static int lineHeight(int scale) { return 9 * scale; }

  // Draws a pet sprite. cellW/cellH = size of one sprite pixel.
  // swapKey/swapColor optionally recolour one palette letter (antenna flash).
  void sprite(const Pet &pet, int x, int y, int cellW, int cellH, char swapKey = 0, uint16_t swapColor = 0);

  // Nearest-neighbour upscale: every source pixel becomes a scale x scale block.
  void blitScaled(const uint16_t *src, int sw, int sh, int x, int y, int scale);

  // Rectangle-list icons (coordinates in a 16x16 grid, drawn at `scale`).
  void icon(const uint8_t (*rects)[4], int count, int x, int y, int scale, uint16_t c);
};
