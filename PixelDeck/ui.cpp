// ui.cpp - see ui.h. Layout follows the "Pixel pet" and "Pet picker" mockups (800x480).
#include "ui.h"
#include "config.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- palette
// The screen colours come from whichever pet you are playing with (struct Theme in pets.h).
// They are deliberately not const: applyTheme() swaps them when the pet changes. That is
// safe because there is exactly one DeckUI, and it keeps the drawing code reading the way
// it always did. Each name has one job only - a dark theme pulls apart the pairs that
// happen to coincide in a light one, where "white" is both a raised surface and light text.
static uint16_t BG, INK, SUB, CARD, ON_INK, ON_ACCENT, ACCENT, TILE, TILE_EDGE, NOTE2;

// Bright in every theme: BOLT's antenna flashing on the beat.
static const uint16_t FLASH = rgb565(0xff, 0xff, 0xff);

// Three close shades of the background, mixed once per palette rather than per cell.
static uint16_t BG_SHADE[3];

static void applyTheme(const Theme &t) {
  BG = t.bg;
  INK = t.ink;
  SUB = t.sub;
  CARD = t.card;
  ON_INK = t.onInk;
  ON_ACCENT = t.onAccent;
  ACCENT = t.accent;
  TILE = t.tile;
  TILE_EDGE = t.tileEdge;
  NOTE2 = t.note2;
  BG_SHADE[0] = BG;
  BG_SHADE[1] = blend565(BG, INK, 14 * BG_TEXTURE / 100);
  BG_SHADE[2] = blend565(BG, ACCENT, 22 * BG_TEXTURE / 100);
}

static uint32_t mix(uint32_t h, uint32_t v);  // the little hash from further down

// The background is a grid of chunky cells in those three shades, so the screen reads as
// pixel art rather than flat colour.
//
// The shade comes from a hash of the cell's position on the SCREEN, which is why the caller
// has to say where the surface sits. Each panel is pushed at its own offset, so deriving the
// pattern from a surface's local coordinates would restart the grid at every panel and leave
// a visible seam down each edge.
static void paintBackground(Surface &sf, int ox, int oy) {
  const int c = BG_CELL_PX > 1 ? BG_CELL_PX : 1;
  int x0 = -(((ox % c) + c) % c), y0 = -(((oy % c) + c) % c);
  for (int y = y0; y < sf.h; y += c)
    for (int x = x0; x < sf.w; x += c) {
      uint32_t k = mix(mix(2166136261u, (uint32_t)((ox + x) / c)), (uint32_t)((oy + y) / c));
      sf.fillRect(x, y, c, c, BG_SHADE[k % 3]);
    }
}

// The palette before anything has played: the deck's own colours, used at boot and kept
// only until the first cover arrives.
const Theme DEFAULT_THEME = {
    rgb565(0xd8, 0xf3, 0xe8), rgb565(0x12, 0x26, 0x3a), rgb565(0x3d, 0x56, 0x6e),
    rgb565(0xff, 0xff, 0xff), rgb565(0xff, 0xff, 0xff), rgb565(0x12, 0x26, 0x3a),
    rgb565(0x57, 0xc8, 0x4d), rgb565(0xc3, 0xe9, 0xda), rgb565(0x9f, 0xcf, 0xbd),
    rgb565(0x2f, 0x5d, 0x8a)};

static int clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

// Places a colour's hue at a given lightness and saturation. Holding the channel offsets
// from the colour's own brightness, instead of converting to HSL and back, is cheap, and it
// has the property we want at the edges: a grey input stays grey at every lightness.
static uint16_t shade(int r, int g, int b, int luma, int L, int satPct) {
  return rgb565((uint8_t)clamp8(L + (r - luma) * satPct / 100),
                (uint8_t)clamp8(L + (g - luma) * satPct / 100),
                (uint8_t)clamp8(L + (b - luma) * satPct / 100));
}

// See ui.h. Every role is the album's hue placed at its own lightness and saturation - low
// saturation over the big areas, because a strongly coloured background is tiring, and full
// saturation on the small ones, because a strongly coloured play icon is the whole point.
//
// Then the pairs that end up as text on something are measured, and whichever one is too
// close has its lightness pushed away until it clears. That loop is the safety argument:
// the targets below are a starting guess, and no cover can talk the result into being
// unreadable, however awkward its colour.
Theme themeFromColour(uint16_t colour, bool dark) {
  int r = ((colour >> 11) & 31) * 255 / 31;
  int g = ((colour >> 5) & 63) * 255 / 63;
  int b = (colour & 31) * 255 / 31;
  int luma = (r * 77 + g * 151 + b * 28) >> 8;

  int bgL = dark ? 24 : 238, cardL = dark ? 48 : 253, inkL = dark ? 236 : 28;
  int subL = dark ? 170 : 96, tileL = dark ? 34 : 220, edgeL = dark ? 72 : 180;
  const int bgS = dark ? 40 : 26, cardS = dark ? 38 : 12, inkS = dark ? 22 : 45;
  const int subS = dark ? 30 : 40, tileS = dark ? 45 : 40, edgeS = dark ? 50 : 45;

  // The large areas first. These only have to stay clear of each other, and nudging their
  // lightnesses apart a little at a time converges quickly because they all start far apart.
  Theme t;
  for (int tries = 0; tries < 12; ++tries) {
    t.bg = shade(r, g, b, luma, bgL, bgS);
    t.card = shade(r, g, b, luma, cardL, cardS);
    t.ink = shade(r, g, b, luma, inkL, inkS);
    t.sub = shade(r, g, b, luma, subL, subS);
    t.tile = shade(r, g, b, luma, tileL, tileS);
    t.tileEdge = shade(r, g, b, luma, edgeL, edgeS);
    t.onInk = t.bg;

    bool ok = true;
    if (contrast565(t.ink, t.bg) < 7.0f) {  // titles, lyrics, the name chip, the toast
      inkL += dark ? 3 : -3;
      bgL += dark ? -2 : 2;
      ok = false;
    }
    if (contrast565(t.sub, t.bg) < 4.0f) { subL += dark ? 4 : -4; ok = false; }
    if (contrast565(t.ink, t.card) < 7.0f) { cardL += dark ? -3 : 2; ok = false; }
    if (contrast565(t.ink, t.tile) < 5.0f) { tileL += dark ? -3 : 2; ok = false; }
    if (contrast565(t.tileEdge, t.tile) < 1.2f) { edgeL += dark ? 7 : -7; ok = false; }
    if (ok) break;
    bgL = clamp8(bgL); cardL = clamp8(cardL); inkL = clamp8(inkL);
    subL = clamp8(subL); tileL = clamp8(tileL); edgeL = clamp8(edgeL);
  }

  // The accent is harder, and nudging is the wrong tool for it. It has to be dark enough to
  // read as the play icon on an ink-filled button, light enough to tell apart from a card as
  // the filled half of the progress bar, and far enough from its own label on the PLAY WITH
  // button. How far it has to travel to get there depends enormously on hue - green carries
  // most of a colour's luminance and blue almost none, so a pure green at a given channel
  // level is several times brighter than a pure blue - and a fixed step either crawls or
  // overshoots. So scan the whole range and take the qualifying lightness nearest the one we
  // wanted, which keeps the accent as colourful as the floors allow.
  const int want = dark ? 150 : 128;
  int accL = -1, bestDist = 1 << 30;
  bool accLabelDark = true;
  for (int L = 6; L <= 250; L += 2) {
    uint16_t cand = shade(r, g, b, luma, L, 100);
    if (contrast565(cand, t.ink) < 3.0f) continue;
    if (contrast565(cand, t.card) < 1.4f) continue;
    uint16_t lblDark = shade(r, g, b, luma, 16, 25), lblLight = shade(r, g, b, luma, 246, 10);
    float cd = contrast565(lblDark, cand), cl = contrast565(lblLight, cand);
    if (cd < 4.5f && cl < 4.5f) continue;
    int d = L > want ? L - want : want - L;
    if (d < bestDist) {
      bestDist = d;
      accL = L;
      accLabelDark = cd >= cl;
    }
  }
  if (accL < 0) {  // no colourful accent works against this palette: fall back to plain
    accL = dark ? 40 : 210;
    accLabelDark = !dark;
  }
  t.accent = shade(r, g, b, luma, accL, 100);
  t.onAccent = accLabelDark ? shade(r, g, b, luma, 16, 25) : shade(r, g, b, luma, 246, 10);
  t.note2 = shade(r, g, b, luma, dark ? 182 : 118, 70);
  return t;
}

// ---------------------------------------------------------------- layout (screen coords)
static const int SCREEN_W = 800, SCREEN_H = 480;
static const int COVER_X = 24, COVER_Y = 32, COVER_SZ = 200;      // 4px border + 192px art
static const int INFO_X = 24, INFO_Y = 242, INFO_W = 200, INFO_H = 154;
static const int PET_X = 248, PET_Y = 32, PET_W = 220, PET_H = 364;
static const int LYR_X = 492, LYR_Y = 32, LYR_W = 284, LYR_H = 364;
static const int BOT_X = 24, BOT_Y = 408, BOT_W = 752, BOT_H = 48;
// buttons inside the bottom bar (local x, width)
static const int BTN_LX[3] = {572, 632, 700};
static const int BTN_W[3] = {52, 60, 52};

// The status strip, in the space above the cover that nothing else was using. It shares the
// picker's header surface - both are 752x24 and you can never be on both screens at once -
// so the time and weather cost no extra memory at all.
//
// SB_Y is 8 rather than 0 so the strip is not jammed against the top bezel: every other edge
// of this layout is inset (24 px at the sides, 24 below the bottom bar) and the picker's own
// header already sits at y 20, so a strip flush with row zero was the odd one out. The panels
// below move down by the same 8, which comes out of the gap above the bottom bar.
static const int SB_X = 24, SB_Y = 8, SB_W = 752, SB_H = 24;
// picker
static const int PK_GRID_X = 24, PK_GRID_Y = 52, PK_GRID_W = 464, PK_GRID_H = 408;
static const int PK_TILE_W = 148, PK_TILE_H = 129, PK_GAP = 10;
static const int PK_PANEL_X = 512, PK_PANEL_Y = 52, PK_PANEL_W = 264, PK_PANEL_H = 408;
static const int PK_SPR_X = PK_PANEL_X + 32, PK_SPR_Y = PK_PANEL_Y + 6, PK_SPR_W = 200, PK_SPR_H = 182;
static const int PK_BTN_X = PK_PANEL_X + 16, PK_BTN_W = PK_PANEL_W - 32, PK_BTN_H = 52;
static const int PK_BTN_Y = PK_PANEL_Y + PK_PANEL_H - 16 - PK_BTN_H;

// clock (the sleep screen): one surface holding the time, the date and the sleeping pet,
// so the whole thing is a single push - it redraws once a second, for the blinking colon.
static const int CLK_W = 520, CLK_H = 264;
static const int CLK_X = (SCREEN_W - CLK_W) / 2, CLK_Y = (SCREEN_H - CLK_H) / 2;
static const int CLK_SCALE = 14;

static const int TAP_SLOP = 30;      // px a finger may wander and still count as a tap
static const uint32_t LONG_MS = 800; // hold this long for a long-press

// ---------------------------------------------------------------- icons (8x8 grid, drawn at 3x)
static const uint8_t IC_PREV[][4] = {{0, 0, 1, 8}, {3, 3, 1, 2}, {4, 2, 1, 4}, {5, 1, 1, 6}, {6, 0, 1, 8}};
static const uint8_t IC_NEXT[][4] = {{0, 0, 1, 8}, {1, 1, 1, 6}, {2, 2, 1, 4}, {3, 3, 1, 2}, {6, 0, 1, 8}};
static const uint8_t IC_PAUSE[][4] = {{1, 0, 2, 8}, {5, 0, 2, 8}};
static const uint8_t IC_PLAY[][4] = {{1, 0, 2, 8}, {3, 1, 1, 6}, {4, 2, 1, 4}, {5, 3, 1, 2}};
static const uint8_t IC_NOTE[][4] = {{4, 0, 3, 1}, {4, 1, 1, 5}, {2, 5, 3, 2}};
#define NRECTS(a) ((int)(sizeof(a) / sizeof(a[0])))

// Weather icons, same 7x8 rect-list style as the transport buttons, drawn at scale 2 in the
// top strip. Kept deliberately blunt: at 14x16 px a detailed drawing turns to mush, and
// three fat raindrops read as rain from across a desk where five thin ones do not.
static const uint8_t IC_SUN[][4] = {{2, 2, 3, 3}, {3, 0, 1, 1}, {3, 6, 1, 1}, {0, 3, 1, 1},
                                    {6, 3, 1, 1}, {1, 1, 1, 1}, {5, 1, 1, 1}, {1, 5, 1, 1},
                                    {5, 5, 1, 1}};
static const uint8_t IC_MOON[][4] = {{2, 0, 3, 1}, {1, 1, 2, 1}, {0, 2, 2, 4}, {1, 6, 2, 1},
                                     {2, 7, 3, 1}};
static const uint8_t IC_CLOUD[][4] = {{2, 2, 3, 1}, {1, 3, 5, 2}, {0, 5, 7, 2}};
static const uint8_t IC_FOG[][4] = {{0, 1, 7, 1}, {1, 3, 5, 1}, {0, 5, 7, 1}, {2, 7, 3, 1}};
static const uint8_t IC_RAIN[][4] = {{2, 0, 3, 1}, {1, 1, 5, 2}, {0, 3, 7, 1},
                                     {1, 5, 1, 2}, {3, 5, 1, 2}, {5, 5, 1, 2}};
static const uint8_t IC_SNOW[][4] = {{2, 0, 3, 1}, {1, 1, 5, 2}, {0, 3, 7, 1},
                                     {1, 5, 1, 1}, {3, 6, 1, 1}, {5, 5, 1, 1}};
static const uint8_t IC_STORM[][4] = {{2, 0, 3, 1}, {1, 1, 5, 2}, {0, 3, 7, 1},
                                      {4, 5, 2, 2}, {2, 6, 2, 2}};

// See ui.h. The WMO code list is grouped rather than enumerated: 51-67 is every flavour of
// drizzle and rain including the freezing ones, and they all get the same three raindrops
// because there is no 14-pixel drawing that distinguishes freezing drizzle from drizzle.
WeatherIcon weatherIconFor(uint8_t code, bool day) {
  if (code <= 1) return day ? WI_SUN : WI_MOON;   // clear, or nearly
  if (code <= 3) return WI_CLOUD;                 // partly cloudy, overcast
  if (code == 45 || code == 48) return WI_FOG;
  if (code >= 51 && code <= 67) return WI_RAIN;   // drizzle and rain, freezing included
  if (code >= 71 && code <= 77) return WI_SNOW;
  if (code >= 80 && code <= 82) return WI_RAIN;   // showers
  if (code == 85 || code == 86) return WI_SNOW;   // snow showers
  if (code >= 95 && code <= 99) return WI_STORM;
  return WI_CLOUD;  // a code we don't know: say nothing confident
}

// See ui.h. Every label is kept under 15 characters, which is what fits beside the
// temperature, the clock and the date on one 752 px strip.
const char *weatherLabel(uint8_t code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45: return "Fog";
    case 48: return "Icy fog";
    case 51: return "Light drizzle";
    case 53: return "Drizzle";
    case 55: return "Heavy drizzle";
    case 56: case 57: return "Icy drizzle";
    case 61: return "Light rain";
    case 63: return "Rain";
    case 65: return "Heavy rain";
    case 66: case 67: return "Icy rain";
    case 71: return "Light snow";
    case 73: return "Snow";
    case 75: return "Heavy snow";
    case 77: return "Snow grains";
    case 80: return "Light showers";
    case 81: return "Showers";
    case 82: return "Heavy showers";
    case 85: case 86: return "Snow showers";
    case 95: return "Thunderstorms";
    case 96: case 99: return "Storm and hail";
    default: return "Weather";
  }
}

// See ui.h.
bool weatherIsFresh(bool valid, uint32_t atMs, uint32_t nowMs) {
  return valid && (nowMs - atMs) < (uint32_t)WEATHER_STALE_MS;
}

static void drawWeatherIcon(Surface &sf, int x, int y, int scale, uint16_t c, WeatherIcon w) {
  switch (w) {
    case WI_SUN: sf.icon(IC_SUN, NRECTS(IC_SUN), x, y, scale, c); break;
    case WI_MOON: sf.icon(IC_MOON, NRECTS(IC_MOON), x, y, scale, c); break;
    case WI_FOG: sf.icon(IC_FOG, NRECTS(IC_FOG), x, y, scale, c); break;
    case WI_RAIN: sf.icon(IC_RAIN, NRECTS(IC_RAIN), x, y, scale, c); break;
    case WI_SNOW: sf.icon(IC_SNOW, NRECTS(IC_SNOW), x, y, scale, c); break;
    case WI_STORM: sf.icon(IC_STORM, NRECTS(IC_STORM), x, y, scale, c); break;
    default: sf.icon(IC_CLOUD, NRECTS(IC_CLOUD), x, y, scale, c); break;
  }
}

// Everything the top strip draws from, hashed, so it repaints when the minute ticks over or
// a new reading lands and not on every one of the 30 frames a second.
static uint32_t weatherKey(const Snapshot &s) {
  uint32_t k = mix(2166136261u, (uint32_t)s.weatherValid);
  k = mix(k, (uint32_t)(uint16_t)s.weatherTemp);
  k = mix(k, (uint32_t)s.weatherCode);
  return mix(k, (uint32_t)s.weatherDay);
}

// ---------------------------------------------------------------- helpers
static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t mixStr(uint32_t h, const char *s) {
  while (*s) h = mix(h, (uint8_t)*s++);
  return h;
}

static void fmtTime(uint32_t ms, char *out) {
  uint32_t s = ms / 1000;
  uint32_t m = s / 60;
  if (m > 99) m = 99;
  snprintf(out, 8, "%02u:%02u", (unsigned)m, (unsigned)(s % 60));
}

// How many characters of the 6px-advance font fit in widthPx at this scale.
static int charsFor(int widthPx, int scale) { return (widthPx + scale) / (6 * scale); }

#define ROW_CAP 132
typedef char RowBuf[ROW_CAP];

// Text centred horizontally inside [x, x+w).
static void textCentered(Surface &s, int x, int w, int y, const char *t, int scale, uint16_t c, bool bold) {
  int tw = Surface::textWidth(t, scale, bold);
  s.text(x + (w - tw) / 2, y, t, scale, c, bold);
}

// ---------------------------------------------------------------- begin
bool DeckUI::begin(PushFn push, int petIndex, bool startInPicker) {
  push_ = push;
  pet_ = (petIndex >= 0 && petIndex < PET_COUNT) ? petIndex : 0;
  pickSel_ = pet_;
  applyTheme(DEFAULT_THEME);

  bool ok = strip_.alloc(SCREEN_W, 48) && cover_.alloc(COVER_SZ, COVER_SZ) && info_.alloc(INFO_W, INFO_H) &&
            petS_.alloc(PET_W, PET_H) && lyrics_.alloc(LYR_W, LYR_H) && bottom_.alloc(BOT_W, BOT_H) &&
            header_.alloc(752, 24) && pGrid_.alloc(PK_GRID_W, PK_GRID_H) &&
            pPanel_.alloc(PK_PANEL_W, PK_PANEL_H) && pSprite_.alloc(PK_SPR_W, PK_SPR_H);
  // The clock's surface is a quarter of a megabyte; don't take it if the clock is switched off.
  if (ok && SLEEP_AFTER_MS > 0) ok = clock_.alloc(CLK_W, CLK_H);
  if (!ok) return false;
  screen_ = startInPicker ? SCR_PICKER : SCR_PLAYER;
  return true;
}

void DeckUI::clearScreen() {
  // Repainted per band rather than once, because the cell pattern depends on where each
  // band sits on the screen.
  for (int y = 0; y < SCREEN_H; y += strip_.h) {
    paintBackground(strip_, 0, y);
    push(strip_, 0, y);
  }
}

// ---------------------------------------------------------------- gestures
DeckUI::Gesture DeckUI::readGesture(const TouchPoint &t, uint32_t now) {
  Gesture g;
  if (t.down && !pressed_) {  // finger just landed
    pressed_ = true;
    longFired_ = false;
    pressX_ = lastX_ = t.x;
    pressY_ = lastY_ = t.y;
    pressMs_ = now;
    if (screen_ == SCR_PLAYER) pressedBtn_ = buttonAt(t.x, t.y);
  } else if (t.down && pressed_) {  // still holding
    lastX_ = t.x;
    lastY_ = t.y;
    int dx = lastX_ - pressX_, dy = lastY_ - pressY_;
    bool still = dx * dx + dy * dy <= TAP_SLOP * TAP_SLOP;
    if (!still) pressedBtn_ = BTN_NONE;
    if (!longFired_ && still && now - pressMs_ >= LONG_MS) {
      longFired_ = true;
      g.longPress = true;
      g.x = pressX_;
      g.y = pressY_;
    }
  } else if (!t.down && pressed_) {  // finger lifted
    pressed_ = false;
    int dx = lastX_ - pressX_, dy = lastY_ - pressY_;
    if (!longFired_ && dx * dx + dy * dy <= TAP_SLOP * TAP_SLOP) {
      g.tap = true;
      g.x = pressX_;
      g.y = pressY_;
    }
    pressedBtn_ = BTN_NONE;
  }
  return g;
}

int DeckUI::buttonAt(int x, int y) const {
  if (y < BOT_Y - 6 || y > BOT_Y + BOT_H + 6) return BTN_NONE;
  for (int i = 0; i < 3; ++i) {
    int bx = BOT_X + BTN_LX[i];
    if (x >= bx - 4 && x < bx + BTN_W[i] + 4) return i;
  }
  return BTN_NONE;
}

int DeckUI::tileAt(int x, int y) const {
  int lx = x - PK_GRID_X, ly = y - PK_GRID_Y;
  if (lx < 0 || ly < 0 || lx >= PK_GRID_W || ly >= PK_GRID_H) return -1;
  int c = lx / (PK_TILE_W + PK_GAP), r = ly / (PK_TILE_H + PK_GAP);
  int i = r * 3 + c;
  return (c < 3 && r < 3 && i < PET_COUNT) ? i : -1;
}

// ---------------------------------------------------------------- frame
UIAction DeckUI::frame(const Snapshot &s, uint32_t now, const TouchPoint &touch) {
  UIAction act;
  Gesture g = readGesture(touch, now);

  if (screen_ == SCR_PICKER) {
    if (shown_ != SCR_PICKER) enterPicker(s);  // first frame on this screen
    if (g.tap) {
      int t = tileAt(g.x, g.y);
      if (t >= 0 && t != pickSel_) {
        pickSel_ = t;
        drawPickerGrid();
        drawPickerPanel();
      } else if (g.x >= PK_BTN_X && g.x < PK_BTN_X + PK_BTN_W && g.y >= PK_BTN_Y - 8 && g.y < PK_BTN_Y + PK_BTN_H + 8) {
        pet_ = pickSel_;
        act.type = UIAction::PICK_PET;
        act.value = pet_;
        enterPlayer();
        return act;
      }
    }
    if (now - lastPetDraw_ >= 40) {
      lastPetDraw_ = now;
      drawPickerSprite(now);
    }
    return act;
  }

  // Sleep. After a while with nothing playing, the deck becomes a clock and the pet naps.
  bool idle = s.status == ST_OK && s.kind == PK_NOTHING;
  if (!idle || !idleSince_) idleSince_ = now;
  bool wantClock = SLEEP_AFTER_MS > 0 && s.clockValid && idle && now - idleSince_ >= SLEEP_AFTER_MS;

  if (screen_ == SCR_CLOCK && wantClock) {
    if (shown_ != SCR_CLOCK) enterClock(s);
    if (g.tap) {  // a touch wakes it, and the countdown starts over
      idleSince_ = now;
      screen_ = SCR_PLAYER;
      enterPlayer();
      act.type = UIAction::REFRESH;  // somebody's here: ask Spotify what's playing now
      return act;
    }
    uint32_t ck = mix(mix(mix(2166136261u, s.clockHour), s.clockMin), s.clockSec);
    if (ck != clockKey_) { clockKey_ = ck; drawClock(s); }
    uint32_t wk = weatherKey(s);
    if (wk != statusKey_) { statusKey_ = wk; drawStatus(s, false); }
    return act;
  }
  if (screen_ == SCR_CLOCK) screen_ = SCR_PLAYER;  // music started again
  if (wantClock) {
    screen_ = SCR_CLOCK;
    enterClock(s);
    return act;
  }

  // Build the palette for this cover. Only when a usable colour actually arrives: when the
  // music stops there is no new colour, and rather than snapping back to the default the
  // deck keeps the last song's, so the clock holds the mood of whatever was playing last.
  // Not keyed on artVersion either - the next track off the same album yields the same
  // colour, and repaints nothing at all.
  uint32_t tk = mix(mix(2166136261u, (uint32_t)s.artColour), (uint32_t)s.artDark);
  if (s.artColourValid && tk != tintKey_) {
    tintKey_ = tk;
    applyTheme(themeFromColour(s.artColour, s.artDark));
    shown_ = SCR_NONE;  // the background moved, so everything has to be drawn again
  }
  if (shown_ != SCR_PLAYER) enterPlayer();

  // toasts (errors / hints from the network task)
  if (s.toastVersion != lastToastVersion_) {
    lastToastVersion_ = s.toastVersion;
    if (s.toast[0]) {
      strncpy(toastText_, s.toast, sizeof(toastText_) - 1);
      toastText_[sizeof(toastText_) - 1] = 0;
      toastUntil_ = now + 4500;
    }
  }
  toastShown_ = (int32_t)(toastUntil_ - now) > 0;

  // touches
  if (g.tap) {
    int b = buttonAt(g.x, g.y);
    if (b == BTN_PREV) act.type = UIAction::PREV;
    else if (b == BTN_NEXT) act.type = UIAction::NEXT;
    else if (b == BTN_PLAY) act.type = s.isPlaying ? UIAction::PAUSE : UIAction::PLAY;
    else if (g.x >= PET_X && g.x < PET_X + PET_W && g.y >= PET_Y && g.y < PET_Y + PET_H) {
      jumpStart_ = now;  // boing
    }
  }
  // Any other tap - the pet, the empty space - means somebody is at the deck. The transport
  // buttons already force a poll of their own, so this only covers the taps that don't.
  if (g.tap && act.type == UIAction::NONE) act.type = UIAction::REFRESH;

  if (g.longPress && g.x >= PET_X && g.x < PET_X + PET_W && g.y >= PET_Y && g.y < PET_Y + PET_H) {
    pickSel_ = pet_;
    screen_ = SCR_PICKER;
    enterPicker(s);
    return act;
  }

  // redraw what changed
  uint32_t k = mix(mix(2166136261u, s.clockHour * 60u + s.clockMin), weatherKey(s));
  k = mixStr(k, s.clockDate);
  k = mix(k, (uint32_t)s.clockValid);
  if (k != statusKey_) { statusKey_ = k; drawStatus(s, true); }

  k = mix(mix(2166136261u, s.artVersion), (uint32_t)s.hasArt);
  if (k != artKey_) { artKey_ = k; drawCover(s); }

  k = mix(mixStr(mixStr(2166136261u, s.title), s.artist), s.status * 7u + s.kind);
  k = mixStr(k, s.statusMsg);
  if (k != infoKey_) { infoKey_ = k; drawInfo(s); }

  k = mix(mix(mix(2166136261u, s.lyricsVersion), (uint32_t)s.lyricIndex), s.lyricKind);
  k = mix(mix(mix(k, s.status), s.kind), s.trackVersion);
  k = mix(mixStr(k, s.statusMsg), toastShown_ ? s.toastVersion + 1 : 0);
  if (k != lyricKey_) { lyricKey_ = k; drawLyrics(s, now); }

  bool hasTrack = s.status == ST_OK && (s.kind == PK_TRACK || s.kind == PK_EPISODE) && s.durationMs > 0;
  uint32_t segs = hasTrack ? (uint32_t)((uint64_t)s.posMs * 24 / s.durationMs) : 0;
  k = mix(mix(mix(2166136261u, hasTrack ? s.posMs / 1000 : 0xFFFF), hasTrack ? s.durationMs / 1000 : 0), segs);
  k = mix(mix(mix(k, s.isPlaying), (uint32_t)(pressedBtn_ + 2)), (uint32_t)pet_);
  if (k != bottomKey_) { bottomKey_ = k; drawBottom(s); }

  if (now - lastPetDraw_ >= 40) {  // ~25 fps pet animation
    lastPetDraw_ = now;
    drawPet(s, now);
  }
  return act;
}

// ---------------------------------------------------------------- player screen
void DeckUI::enterPlayer() {
  screen_ = shown_ = SCR_PLAYER;
  clearScreen();
  artKey_ = infoKey_ = lyricKey_ = bottomKey_ = statusKey_ = 0xFFFFFFFF;  // redraw everything
  lastPetDraw_ = 0;
}

void DeckUI::drawCover(const Snapshot &s) {
  cover_.fill(INK);  // the 4px border
  const int inner = COVER_SZ - 8;  // 192
  if (s.hasArt) {
    // The cover at its own 64x64, blown up with hard edges. Nothing is averaged away and
    // no colour is touched - only the scale. 64 px is what Spotify sends, so this is as much
    // of the artwork as the deck has.
    cover_.blitScaled(s.art, 64, 64, 4, 4, inner / 64);
  } else {
    // placeholder checkerboard + note while there's no cover
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) cover_.fillRect(4 + x * 24, 4 + y * 24, 24, 24, ((x + y) & 1) ? TILE : BG);
    cover_.icon(IC_NOTE, NRECTS(IC_NOTE), 4 + (inner - 8 * 12) / 2, 4 + (inner - 8 * 12) / 2, 12, INK);
  }
  push(cover_, COVER_X, COVER_Y);
}

void DeckUI::drawInfo(const Snapshot &s) {
  paintBackground(info_, INFO_X, INFO_Y);
  const char *title = s.title, *artist = s.artist;
  bool track = s.status == ST_OK && (s.kind == PK_TRACK || s.kind == PK_EPISODE) && s.title[0];
  if (!track) {
    title = "PIXEL DECK";
    artist = s.status == ST_OK ? (s.kind == PK_AD ? "Ad break" : "Waiting for music") : "Starting up";
  }
  RowBuf rows[3];
  int n = wrapText(title, charsFor(INFO_W, 2), rows[0], ROW_CAP, 3);
  int y = 2;
  for (int i = 0; i < n; ++i, y += 22) info_.text(0, y, rows[i], 2, INK, true);
  y += 8;
  n = wrapText(artist, charsFor(INFO_W, 2), rows[0], ROW_CAP, 2);
  for (int i = 0; i < n; ++i, y += 22) info_.text(0, y, rows[i], 2, SUB);
  push(info_, INFO_X, INFO_Y);
}

void DeckUI::drawPet(const Snapshot &s, uint32_t now) {
  const Pet &p = PETS[pet_];
  paintBackground(petS_, PET_X, PET_Y);

  bool hasTrack = s.status == ST_OK && (s.kind == PK_TRACK || s.kind == PK_EPISODE);
  bool playing = hasTrack && s.isPlaying;
  bool napping = s.status == ST_OK && s.kind == PK_NOTHING;
  const char *state = playing ? "VIBING" : hasTrack ? "PAUSED" : napping ? "NAPPING" : "WAITING";

  // --- motion (one beat = 600 ms; Spotify no longer gives new apps the song tempo)
  const float PI_F = 3.14159265f;
  float beat = (now % 600) / 600.0f;
  int dx = 0, dy = 0, cw = 14, ch = 14;
  char swapKey = 0;
  uint16_t swapCol = 0;
  if (playing) {
    switch (p.move) {
      case MOVE_BOUNCE: dy = -(int)lroundf(10 * (0.5f - 0.5f * cosf(2 * PI_F * beat))); break;
      case MOVE_SWAY:
        dx = (int)lroundf(8 * sinf(2 * PI_F * (now % 1200) / 1200.0f));
        dy = -(int)lroundf(3 * fabsf(sinf(2 * PI_F * beat)));
        break;
      case MOVE_WAG: dx = (int)lroundf(5 * sinf(2 * PI_F * (now % 300) / 300.0f)); break;
      case MOVE_HOP: {
        float h = (now % 1200) / 1200.0f;
        dy = h < 0.4f ? -(int)lroundf(22 * sinf(PI_F * h / 0.4f)) : 0;
        break;
      }
      case MOVE_FLOAT:
        dy = -8 - (int)lroundf(8 * sinf(2 * PI_F * (now % 2000) / 2000.0f));
        dx = (int)lroundf(5 * sinf(2 * PI_F * (now % 3000) / 3000.0f));
        break;
      case MOVE_BEEP:
        dy = -(int)lroundf(8 * (0.5f - 0.5f * cosf(2 * PI_F * beat)));
        if (beat < 0.25f) { swapKey = 'O'; swapCol = FLASH; }  // antenna flash on the beat
        break;
      case MOVE_STOMP:
        dy = beat < 0.15f ? 4 : (beat < 0.5f ? -6 : 0);
        dx = beat < 0.15f ? ((now / 40) % 2 ? 1 : -1) : 0;
        break;
      case MOVE_JIGGLE:
        if (beat < 0.5f) { cw = 15; ch = 13; } else { cw = 13; ch = 15; }
        break;
    }
  } else if (napping) {
    dy = (now / 1400) % 2 ? 2 : 0;  // slow breathing
  } else if (p.move == MOVE_FLOAT) {
    dy = -8;  // ghosts always hover
  }
  uint32_t sinceJump = now - jumpStart_;
  if (jumpStart_ && sinceJump < 500) dy -= (int)lroundf(26 * sinf(PI_F * sinceJump / 500.0f));

  // layout: chip at the bottom, shadow above it, pet above that
  const int chipH = 30, chipY = PET_H - chipH;
  const int shadowY = chipY - 20, petBase = shadowY - 10;  // pet's feet sit here
  int pw = 12 * cw, ph = 12 * ch;
  int px = (PET_W - pw) / 2 + dx, py = petBase - ph + dy;

  int lift = dy < 0 ? -dy : 0;
  int sw = 180 - lift * 3;
  if (sw < 90) sw = 90;
  petS_.fillOval((PET_W - sw) / 2, shadowY, sw, 10, blend565(BG, INK, 46));
  petS_.sprite(p, px, py, cw, ch, swapKey, swapCol);

  if (playing) {  // two notes drifting up and fading, like the mockup
    for (int i = 0; i < 2; ++i) {
      float f = ((now + i * 1000) % 2000) / 2000.0f;
      int a = f < 0.2f ? (int)(255 * f / 0.2f) : (int)(255 * (1 - (f - 0.2f) / 0.8f));
      uint16_t c = blend565(BG, i ? NOTE2 : INK, a);
      int nx = i ? PET_W - 30 - 24 : 30, ny = (i ? 70 : 40) - (int)(40 * f);
      petS_.icon(IC_NOTE, NRECTS(IC_NOTE), nx, ny, 3, c);
    }
  } else if (napping) {  // z z z
    for (int i = 0; i < 3; ++i) {
      float f = fmodf(now / 2400.0f + i / 3.0f, 1.0f);
      int a = f < 0.2f ? (int)(255 * f / 0.2f) : (int)(255 * (1 - (f - 0.2f) / 0.8f));
      petS_.text(PET_W / 2 + 40 + (int)(f * 30), py + 10 - (int)(f * 90), "z", 2 + (int)(f * 2.5f),
                 blend565(BG, INK, a), true);
    }
  }

  // name chip: "PIP ▪ VIBING"
  int nameW = Surface::textWidth(p.name, 2, true), stateW = Surface::textWidth(state, 2, true);
  int chipW = 10 + nameW + 20 + stateW + 10;
  int cx = (PET_W - chipW) / 2;
  petS_.fillRect(cx, chipY, chipW, chipH, INK);
  petS_.text(cx + 10, chipY + 8, p.name, 2, BG, true);
  petS_.fillRect(cx + 10 + nameW + 8, chipY + 13, 4, 4, ACCENT);
  petS_.text(cx + 10 + nameW + 20, chipY + 8, state, 2, BG, true);

  push(petS_, PET_X, PET_Y);
}

// One block of lyric text, wrapped into rows.
#define LY_MAX_ROWS 7
struct LyBlock {
  RowBuf rows[LY_MAX_ROWS];
  int n = 0, scale = 2;
  bool boxed = false, bold = false;
  uint16_t color = 0;
  int height() const {
    if (!n) return 0;
    int pitch = scale == 3 ? 32 : 22;
    int h = (n - 1) * pitch + 7 * scale;  // to the baseline (descenders hang into padding)
    return boxed ? h + 2 * 3 + 2 * 12 : h;
  }
};

static void prepBlock(LyBlock &b, const char *text, int widthPx, int maxRows, bool boxed, uint16_t color) {
  b.boxed = boxed;
  b.bold = boxed;
  b.color = color;
  if (maxRows > LY_MAX_ROWS - 1) maxRows = LY_MAX_ROWS - 1;  // +1 row is used to test "does it fit?"
  int inner = boxed ? widthPx - 6 - 24 : widthPx;
  if (boxed) {  // the current line: big if it fits, smaller if it's long
    b.scale = 3;
    b.n = wrapText(text, charsFor(inner, 3), b.rows[0], ROW_CAP, maxRows + 1);
    if (b.n > maxRows) {
      b.scale = 2;
      b.n = wrapText(text, charsFor(inner, 2), b.rows[0], ROW_CAP, maxRows);
    }
  } else {
    b.scale = 2;
    b.n = wrapText(text, charsFor(inner, 2), b.rows[0], ROW_CAP, maxRows);
  }
}

// Lays the blocks out vertically centred in [top, sf.h).
static void drawBlocks(Surface &sf, int top, const char *label, LyBlock *blocks, int count) {
  const int GAP = 14;
  int total = Surface::lineHeight(2) + 8;
  for (int i = 0; i < count; ++i)
    if (blocks[i].n) total += GAP + blocks[i].height();
  int y = top + (sf.h - top - total) / 2;
  if (y < top) y = top;
  sf.text(0, y, label, 2, INK);
  y += Surface::lineHeight(2) + 8;
  for (int i = 0; i < count; ++i) {
    LyBlock &b = blocks[i];
    if (!b.n) continue;
    y += GAP;
    int pitch = b.scale == 3 ? 32 : 22;
    if (b.boxed) {
      int h = b.height();
      sf.fillRect(0, y, sf.w, h, CARD);
      sf.frame(0, y, sf.w, h, 3, INK);
      for (int r = 0; r < b.n; ++r) sf.text(3 + 12, y + 3 + 12 + r * pitch, b.rows[r], b.scale, b.color, true);
      y += h;
    } else {
      for (int r = 0; r < b.n; ++r) sf.text(0, y + r * pitch, b.rows[r], b.scale, b.color);
      y += b.height();
    }
  }
}

// Stand-ins for a line in an alphabet the pixel font can't spell. Each is short enough to
// stay on one big line in the current-line box (14 characters at scale 3).
static const char *const HUMS[] = {
    "\x7f la la la \x7f", "\x7f na na na \x7f", "\x7f doo doo \x7f",
    "\x7f mm mm mm \x7f", "\x7f ooh ooh \x7f",  "\x7f oh oh oh \x7f",
};
#define NHUMS ((int)(sizeof(HUMS) / sizeof(HUMS[0])))

void DeckUI::drawLyrics(const Snapshot &s, uint32_t now) {
  (void)now;
  paintBackground(lyrics_, LYR_X, LYR_Y);
  static LyBlock bl[4];  // static: ~2 KB, keeps it off the small task stack
  for (auto &b : bl) b.n = 0;
  const char *label = "LYRICS";
  const char *NOTES = "\x7f  \x7f  \x7f";

  auto message = [&](const char *lbl, const char *head, const char *body) {
    label = lbl;
    prepBlock(bl[1], head, LYR_W, 3, true, INK);
    prepBlock(bl[2], body, LYR_W, 6, false, SUB);
  };

  if (s.status == ST_WIFI || s.status == ST_BOOT) {
    char body[160];
    snprintf(body, sizeof(body), "Joining \"%s\". Make sure it's a 2.4 GHz network.", s.statusMsg);
    message("SETUP", "Connecting to Wi-Fi...", body);
  } else if (s.status == ST_WIFI_FAIL) {
    message("SETUP", "Can't join Wi-Fi", s.statusMsg[0] ? s.statusMsg : "Check WIFI_SSID and WIFI_PASS in secrets.h.");
  } else if (s.status == ST_AUTH) {
    message("SETUP", "Saying hi to Spotify...", "Getting an access token.");
  } else if (s.status == ST_AUTH_FAIL) {
    message("SETUP", "Spotify said no", s.statusMsg[0] ? s.statusMsg : "Re-run get_token.py and paste the new refresh token.");
  } else if (s.status == ST_API_FAIL) {
    message("SETUP", "Spotify isn't answering", s.statusMsg[0] ? s.statusMsg : "Logged in, but asking what's playing failed. Retrying.");
  } else if (s.kind == PK_NOTHING) {
    message("LYRICS", "Nothing playing", "Start a song in Spotify on your phone, laptop or speaker and I'll wake up.");
  } else if (s.kind == PK_AD) {
    message("LYRICS", "Ad break", "Music will be right back.");
  } else if (s.kind == PK_EPISODE) {
    message("PODCAST", "Listening to a podcast", "Lyrics are for songs only.");
  } else {
    switch (s.lyricKind) {
      case LK_LOADING: message("LYRICS", "Finding lyrics...", "Asking LRCLIB."); break;
      case LK_INSTRUMENTAL: message("LYRICS", "\x7f Instrumental \x7f", "No words, just vibes."); break;
      case LK_NOTFOUND: message("LYRICS", "No lyrics found", "LRCLIB doesn't have this one yet."); break;
      case LK_ERROR: message("LYRICS", "Lyrics unavailable", "Couldn't reach LRCLIB. I'll try again next song."); break;
      case LK_SYNCED:
      case LK_PLAIN: {
        label = s.lyricsUnreadable      ? "LYRICS (HUMMING ALONG)"
                : s.lyricKind == LK_PLAIN ? "LYRICS (NOT SYNCED)"
                                          : "LYRICS";
        auto line = [&](int k) -> const char * {
          if (!s.lyricValid[k]) return nullptr;
          if (!s.lyricWin[k][0]) return NOTES;  // empty timed line = instrumental gap
          if (foldIsUnreadable(s.lyricWin[k])) {
            // An alphabet we can't spell. Hum it instead: the phrase comes from the line's
            // own number, so it holds still while the line is on screen and changes as the
            // song moves on. Window slot k holds line (lyricIndex - 1 + k).
            int li = s.lyricIndex - 1 + k;
            return HUMS[((li % NHUMS) + NHUMS) % NHUMS];
          }
          return s.lyricWin[k];
        };
        const char *prev = line(0), *cur = line(1);
        if (!cur) cur = NOTES;  // before the first line: intro
        const char *n1 = line(2), *n2 = line(3);
        if (prev) prepBlock(bl[0], prev, LYR_W, 1, false, SUB);
        prepBlock(bl[1], cur, LYR_W, 4, true, INK);
        if (n1) prepBlock(bl[2], n1, LYR_W, 2, false, SUB);
        if (n2) prepBlock(bl[3], n2, LYR_W, 2, false, SUB);
        break;
      }
      default: message("LYRICS", "...", ""); break;
    }
  }
  int top = 0;
  if (toastShown_) {  // dark banner across the top; the lyrics move down below it
    RowBuf rows[3];
    int n = wrapText(toastText_, charsFor(LYR_W - 20, 2), rows[0], ROW_CAP, 3);
    int h = 12 + n * 22;
    lyrics_.fillRect(0, 0, LYR_W, h, INK);
    for (int i = 0; i < n; ++i) lyrics_.text(10, 8 + i * 22, rows[i], 2, BG, true);
    top = h + 4;
    bl[0].n = 0;  // drop the previous line to make room
  }
  drawBlocks(lyrics_, top, label, bl, 4);
  push(lyrics_, LYR_X, LYR_Y);
}

void DeckUI::drawBottom(const Snapshot &s) {
  paintBackground(bottom_, BOT_X, BOT_Y);
  bool hasTrack = s.status == ST_OK && (s.kind == PK_TRACK || s.kind == PK_EPISODE) && s.durationMs > 0;
  char t1[8] = "--:--", t2[8] = "--:--";
  if (hasTrack) { fmtTime(s.posMs, t1); fmtTime(s.durationMs, t2); }
  bottom_.text(0, 17, t1, 2, INK);
  bottom_.text(496, 17, t2, 2, INK);

  // 24 chunky progress segments between x=76 and x=480
  const int x0 = 76, width = 404, gap = 3, segs = 24;
  int filled = hasTrack ? (int)((uint64_t)s.posMs * segs / s.durationMs) : 0;
  float step = (width + gap) / (float)segs;
  for (int i = 0; i < segs; ++i) {
    int a = x0 + (int)lroundf(i * step), b = x0 + (int)lroundf((i + 1) * step) - gap;
    bottom_.fillRect(a, 17, b - a, 14, i < filled ? ACCENT : CARD);
    bottom_.frame(a, 17, b - a, 14, 2, INK);
  }

  // buttons: prev / play-pause / next
  for (int i = 0; i < 3; ++i) {
    bool pressed = pressedBtn_ == i;
    bool dark = (i == BTN_PLAY) != pressed;
    uint16_t bg = dark ? INK : CARD;
    uint16_t fg = i == BTN_PLAY ? (pressed ? INK : ACCENT) : (pressed ? ON_INK : INK);
    int bx = BTN_LX[i];
    bottom_.fillRect(bx, 0, BTN_W[i], BOT_H, bg);
    bottom_.frame(bx, 0, BTN_W[i], BOT_H, 3, INK);
    const uint8_t(*ic)[4] = i == BTN_PREV ? IC_PREV : i == BTN_NEXT ? IC_NEXT : s.isPlaying ? IC_PAUSE : IC_PLAY;
    int nr = i == BTN_PREV ? NRECTS(IC_PREV) : i == BTN_NEXT ? NRECTS(IC_NEXT) : s.isPlaying ? NRECTS(IC_PAUSE) : NRECTS(IC_PLAY);
    bottom_.icon(ic, nr, bx + (BTN_W[i] - 21) / 2, (BOT_H - 24) / 2, 3, fg);
  }
  push(bottom_, BOT_X, BOT_Y);
}

void DeckUI::drawStatus(const Snapshot &s, bool withTime) {
  Surface &sf = header_;
  paintBackground(sf, SB_X, SB_Y);

  if (withTime && s.clockValid) {
    char hhmm[16];
#if CLOCK_24H
    snprintf(hhmm, sizeof(hhmm), "%02u:%02u", (unsigned)s.clockHour, (unsigned)s.clockMin);
#else
    unsigned h12 = s.clockHour % 12;
    if (!h12) h12 = 12;
    snprintf(hhmm, sizeof(hhmm), "%u:%02u %s", h12, (unsigned)s.clockMin,
             s.clockHour < 12 ? "AM" : "PM");
#endif
    // No blinking colon up here. The sleep screen blinks because a wall clock with nothing
    // else on the screen needs to prove it is alive; this one sits above a moving progress
    // bar and a dancing pet, so a flickering colon would just be noise.
    sf.text(0, 3, hhmm, 2, INK, true);
    if (s.clockDate[0]) textCentered(sf, 0, SB_W, 3, s.clockDate, 2, SUB, true);
  }

  if (s.weatherValid) {
    char line[48];
    snprintf(line, sizeof(line), "%d%c  %s", (int)s.weatherTemp,
             WEATHER_FAHRENHEIT ? 'F' : 'C', weatherLabel(s.weatherCode));
    const int iconW = 7 * 2, gap = 8;
    // Bold here too, and the width has to be asked for bold as well: bolding draws each glyph
    // a second time one pixel over, so a width measured un-bold would hang the right edge of
    // this off the end of the strip by that pixel.
    int total = iconW + gap + Surface::textWidth(line, 2, true);
    // Pinned to the right on the player, where it shares the strip with the clock and date;
    // centred on the sleep screen, where it is the only thing up here.
    int x = withTime ? SB_W - total : (SB_W - total) / 2;
    // The album accent where it is bright enough against the background, ink where it is
    // not. Text has a contrast floor built into the palette generator; an icon is a graphic
    // and has none, so a cover whose colour lands near its own background would otherwise
    // hide the weather completely.
    uint16_t icol = contrast565(ACCENT, BG) >= 3.0f ? ACCENT : INK;
    drawWeatherIcon(sf, x, 4, 2, icol, weatherIconFor(s.weatherCode, s.weatherDay));
    sf.text(x + iconW + gap, 3, line, 2, INK, true);
  }
  push(sf, SB_X, SB_Y);
}

// ---------------------------------------------------------------- picker screen
void DeckUI::enterPicker(const Snapshot &s) {
  screen_ = shown_ = SCR_PICKER;
  clearScreen();
  drawPickerHeader(s);
  drawPickerGrid();
  drawPickerPanel();
  lastPetDraw_ = 0;
}

void DeckUI::drawPickerHeader(const Snapshot &s) {
  paintBackground(header_, 24, 20);
  header_.text(0, 4, "CHOOSE YOUR BUDDY", 2, INK, true);
  char right[TITLE_MAX + 16];
  bool track = s.status == ST_OK && s.kind == PK_TRACK && s.title[0];
  if (track) snprintf(right, sizeof(right), "Up next: %s", s.title);
  else snprintf(right, sizeof(right), "Pick a pet to dance with");
  int maxChars = charsFor(752 - 230, 2);
  if ((int)strlen(right) > maxChars) { right[maxChars - 2] = '.'; right[maxChars - 1] = '.'; right[maxChars] = 0; }
  int w = Surface::textWidth(right, 2);
  header_.text(752 - w, 4, right, 2, SUB);
  push(header_, 24, 20);
}

void DeckUI::drawPickerGrid() {
  paintBackground(pGrid_, PK_GRID_X, PK_GRID_Y);
  for (int i = 0; i < PET_COUNT && i < 9; ++i) {
    int c = i % 3, r = i / 3;
    int x = c * (PK_TILE_W + PK_GAP), y = r * (PK_TILE_H + PK_GAP);
    bool sel = i == pickSel_;
    pGrid_.fillRect(x, y, PK_TILE_W, PK_TILE_H, sel ? CARD : TILE);
    pGrid_.frame(x, y, PK_TILE_W, PK_TILE_H, 3, sel ? INK : TILE_EDGE);
    pGrid_.sprite(PETS[i], x + (PK_TILE_W - 72) / 2, y + 12, 6, 6);
    textCentered(pGrid_, x, PK_TILE_W, y + PK_TILE_H - 26, PETS[i].name, 2, INK, sel);
  }
  push(pGrid_, PK_GRID_X, PK_GRID_Y);
}

void DeckUI::drawPickerPanel() {
  const Pet &p = PETS[pickSel_];
  Surface &s = pPanel_;
  s.fill(CARD);
  s.frame(0, 0, s.w, s.h, 3, INK);
  int y = PK_SPR_Y - PK_PANEL_Y + PK_SPR_H + 6;
  textCentered(s, 0, s.w, y, p.name, 3, INK, true);
  y += 27 + 10;
  char kind[24];
  snprintf(kind, sizeof(kind), "the %s", p.kind);
  textCentered(s, 0, s.w, y, kind, 2, SUB, false);
  y += 18 + 12;
  RowBuf rows[4];
  int n = wrapText(p.line, charsFor(s.w - 32, 2), rows[0], ROW_CAP, 4);
  for (int i = 0; i < n; ++i, y += 22) textCentered(s, 0, s.w, y, rows[i], 2, INK, false);

  int bx = PK_BTN_X - PK_PANEL_X, by = PK_BTN_Y - PK_PANEL_Y;
  s.fillRect(bx, by, PK_BTN_W, PK_BTN_H, ACCENT);
  s.frame(bx, by, PK_BTN_W, PK_BTN_H, 3, INK);
  char play[32];
  snprintf(play, sizeof(play), "PLAY WITH %s", p.name);
  textCentered(s, bx, PK_BTN_W, by + (PK_BTN_H - 14) / 2, play, 2, ON_ACCENT, true);
  push(s, PK_PANEL_X, PK_PANEL_Y);
  drawPickerSprite(0);
}

void DeckUI::drawPickerSprite(uint32_t now) {
  const Pet &p = PETS[pickSel_];
  pSprite_.fill(CARD);
  float beat = (now % 600) / 600.0f;
  int dy = -(int)lroundf(8 * (0.5f - 0.5f * cosf(2 * 3.14159265f * beat)));
  int sx = (PK_SPR_W - 144) / 2;
  pSprite_.fillOval((PK_SPR_W - 130) / 2 - (dy / 2), 14 + 144 + 10, 130 + dy, 8, blend565(CARD, INK, 38));
  pSprite_.sprite(p, sx, 14 + dy, 12, 12);
  push(pSprite_, PK_SPR_X, PK_SPR_Y);
}

// ---------------------------------------------------------------- clock (the sleep screen)
void DeckUI::enterClock(const Snapshot &s) {
  screen_ = shown_ = SCR_CLOCK;
  clearScreen();
  clockKey_ = 0xFFFFFFFF;
  drawClock(s);
  statusKey_ = weatherKey(s);
  drawStatus(s, false);
}

void DeckUI::drawClock(const Snapshot &s) {
  const Pet &p = PETS[pet_];
  paintBackground(clock_, CLK_X, CLK_Y);

  char hhmm[8];
  const char *ampm = nullptr;
#if CLOCK_24H
  snprintf(hhmm, sizeof(hhmm), "%02u:%02u", (unsigned)s.clockHour, (unsigned)s.clockMin);
#else
  unsigned h12 = s.clockHour % 12;
  if (!h12) h12 = 12;
  snprintf(hhmm, sizeof(hhmm), "%u:%02u", h12, (unsigned)s.clockMin);
  ampm = s.clockHour < 12 ? "AM" : "PM";
#endif
  if (s.clockSec & 1) {  // the colon blinks, so you can see it's still alive
    char *c = strchr(hhmm, ':');
    if (c) *c = ' ';
  }

  int tw = Surface::textWidth(hhmm, CLK_SCALE, true);
  int aw = ampm ? Surface::textWidth(ampm, 3) + 14 : 0;
  int tx = (CLK_W - tw - aw) / 2;
  clock_.text(tx, 0, hhmm, CLK_SCALE, INK, true);
  if (ampm) clock_.text(tx + tw + 14, 7 * CLK_SCALE - 7 * 3, ampm, 3, SUB);

  int y = 7 * CLK_SCALE + 22;
  if (s.clockDate[0]) textCentered(clock_, 0, CLK_W, y, s.clockDate, 2, SUB, false);

  // the pet, fast asleep, with a couple of z's drifting off it
  int px = (CLK_W - 12 * 8) / 2, py = y + 34;
  clock_.sprite(p, px, py, 8, 8);
  int drift = s.clockSec % 3;
  clock_.text(px + 12 * 8 + 4, py + 22 - drift * 4, "z", 2, SUB, true);
  clock_.text(px + 12 * 8 + 16, py + 4 - drift * 5, "z", 3, SUB, true);

  push(clock_, CLK_X, CLK_Y);
}
