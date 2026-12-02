// ui.h - the Pixel Pet screens (player + pet picker).
// Pure C++: it only needs a function that copies a rectangle of pixels to the
// screen, so the exact same code runs on the ESP32 and in the PC preview tool.
#pragma once
#include <stdint.h>
#include "deck_types.h"
#include "surface.h"

struct TouchPoint {
  bool down = false;
  int16_t x = 0, y = 0;
};

struct UIAction {
  enum Type : uint8_t { NONE, PLAY, PAUSE, NEXT, PREV, PICK_PET, REFRESH } type = NONE;
  int value = 0;  // pet index for PICK_PET
};

// The screen palette. Every colour has exactly one job, because a dark palette pulls apart
// the pairs that happen to coincide in a light one: "white" is a raised surface in one place
// and light text in another. Nothing here belongs to a pet - it is all built from the one
// colour taken off the album cover.
struct Theme {
  uint16_t bg;        // page background
  uint16_t ink;       // primary text, strong strokes, and solid filled blocks
  uint16_t sub;       // secondary text on bg
  uint16_t card;      // a raised surface: the lyric card, buttons, the picker panel
  uint16_t onInk;     // text drawn on top of an ink-filled block
  uint16_t onAccent;  // text drawn on top of an accent-filled block
  uint16_t accent;    // the album's colour, as the progress bar and play icon
  uint16_t tile;      // picker tile fill, and the cover placeholder squares
  uint16_t tileEdge;  // picker tile border
  uint16_t note2;     // the second note drifting up from the pet
};

// Builds the whole palette from one colour off the cover. `dark` comes from how bright the
// artwork is overall, so a dark sleeve gives a dark deck. Every pair that ends up as text on
// something is checked against a contrast floor and the lightnesses pushed apart until it
// clears, so no cover can produce a screen you can't read.
Theme themeFromColour(uint16_t colour, bool dark);

// The palette before anything has played.
extern const Theme DEFAULT_THEME;

// ---- weather ---------------------------------------------------------------------------
// The network task stores the raw WMO weather code and nothing else; turning it into words
// and a picture happens here, next to the font that has to fit the result. Both are plain
// functions so the tests can check every code without rendering a screen.
enum WeatherIcon : uint8_t { WI_SUN, WI_MOON, WI_CLOUD, WI_FOG, WI_RAIN, WI_SNOW, WI_STORM };

// `day` only matters for a clear sky, which is the sun by day and the moon by night.
WeatherIcon weatherIconFor(uint8_t wmoCode, bool day);

// The code in words, short enough for the status strip. Never null: an unknown code still
// prints something rather than leaving the temperature hanging on its own.
const char *weatherLabel(uint8_t wmoCode);

// Whether a reading taken at `atMs` is still worth showing at `nowMs`. The subtraction is
// unsigned on purpose: millis() wraps every 49 days, and (now - then) stays right across
// the wrap where comparing against (then + window) would briefly go wrong.
bool weatherIsFresh(bool valid, uint32_t atMs, uint32_t nowMs);

typedef void (*PushFn)(int x, int y, int w, int h, const uint16_t *px);

class DeckUI {
 public:
  bool begin(PushFn push, int petIndex, bool startInPicker);
  // Call ~30 times a second. Draws whatever changed and returns what the user tapped.
  UIAction frame(const Snapshot &s, uint32_t nowMs, const TouchPoint &touch);
  bool inPicker() const { return screen_ == SCR_PICKER; }
  bool inClock() const { return screen_ == SCR_CLOCK; }

 private:
  enum Screen : uint8_t { SCR_NONE, SCR_PLAYER, SCR_PICKER, SCR_CLOCK };
  enum Button : int8_t { BTN_NONE = -1, BTN_PREV, BTN_PLAY, BTN_NEXT };

  // gestures
  struct Gesture { bool tap = false, longPress = false; int x = 0, y = 0; };
  Gesture readGesture(const TouchPoint &t, uint32_t now);

  // player
  void enterPlayer();
  void drawCover(const Snapshot &s);
  void drawInfo(const Snapshot &s);
  void drawPet(const Snapshot &s, uint32_t now);
  void drawLyrics(const Snapshot &s, uint32_t now);
  void drawBottom(const Snapshot &s);
  // The slim strip along the top. `withTime` adds the clock and date, which the player
  // screen wants and the sleep screen does not - it already says the time in 14x.
  void drawStatus(const Snapshot &s, bool withTime);
  int buttonAt(int x, int y) const;

  // picker
  // clock: the sleep screen, after a while with nothing playing
  void enterClock(const Snapshot &s);
  void drawClock(const Snapshot &s);

  void enterPicker(const Snapshot &s);
  void drawPickerHeader(const Snapshot &s);
  void drawPickerGrid();
  void drawPickerPanel();
  void drawPickerSprite(uint32_t now);
  int tileAt(int x, int y) const;

  void clearScreen();
  void push(const Surface &s, int x, int y) { push_(x, y, s.w, s.h, s.px); }

  PushFn push_ = nullptr;
  Screen screen_ = SCR_NONE;  // screen we want
  Screen shown_ = SCR_NONE;   // screen currently drawn
  int pet_ = 0, pickSel_ = 0;

  Surface strip_, cover_, info_, petS_, lyrics_, bottom_;
  Surface header_, pGrid_, pPanel_, pSprite_;
  Surface clock_;

  // what's currently on screen (redraw only when these change)
  uint32_t artKey_ = 0xFFFFFFFF, infoKey_ = 0xFFFFFFFF, lyricKey_ = 0xFFFFFFFF, bottomKey_ = 0xFFFFFFFF;
  uint32_t tintKey_ = 0xFFFFFFFF;   // cover the palette was last mixed for
  uint32_t clockKey_ = 0xFFFFFFFF;  // the minute and second the clock last drew
  uint32_t statusKey_ = 0xFFFFFFFF; // the time and weather the top strip last drew
  uint32_t idleSince_ = 0;          // when the music last stopped (0 = not started yet)
  uint32_t lastPetDraw_ = 0, lastToastVersion_ = 0, toastUntil_ = 0;
  bool toastShown_ = false;
  char toastText_[80] = "";

  // touch state
  bool pressed_ = false, longFired_ = false;
  int pressX_ = 0, pressY_ = 0, lastX_ = 0, lastY_ = 0;
  uint32_t pressMs_ = 0;
  int pressedBtn_ = BTN_NONE;
  uint32_t jumpStart_ = 0;  // pet tapped -> little hop
};
