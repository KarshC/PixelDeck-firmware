// board.cpp - drivers for the Waveshare ESP32-S3-Touch-LCD-4.3 (800x480, ST7262 RGB panel, GT911 touch).
//
// Three chips matter here:
//  * The ESP32-S3 drives the screen directly over 16 parallel "RGB" data lines. The picture
//    lives in a frame buffer in PSRAM and the chip streams it to the panel continuously.
//  * A CH422G I/O expander (on I2C) owns the pins that ran out: backlight, LCD reset,
//    touch reset, SD-card select and the USB/CAN switch. Nothing lights up until it's set.
//  * A GT911 touch controller (also on I2C) reports finger positions.
#include <Arduino.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <Arduino_GFX_Library.h>
#include "board.h"
#include "config.h"

// ---- pins (from Waveshare's schematic / demo code)
#define PIN_I2C_SDA 8
#define PIN_I2C_SCL 9
#define PIN_TOUCH_INT 4

// ---- CH422G: its "registers" are separate I2C addresses
#define CH422G_SET 0x24   // system settings (bit0 = make IO0-7 outputs)
#define CH422G_OUT 0x38   // output levels for EXIO0..7
#define EXIO_TP_RST (1 << 1)
#define EXIO_BACKLIGHT (1 << 2)
#define EXIO_LCD_RST (1 << 3)
#define EXIO_SD_CS (1 << 4)
#define EXIO_USB_SEL (1 << 5)

// Exactly the two values Waveshare's own demo writes: 0x2C during touch reset, then 0x2E.
static const uint8_t EXIO_RUN_TOUCH_RESET = EXIO_BACKLIGHT | EXIO_LCD_RST | EXIO_USB_SEL;  // 0x2C
static const uint8_t EXIO_RUN = EXIO_RUN_TOUCH_RESET | EXIO_TP_RST;                       // 0x2E

static Arduino_ESP32RGBPanel *panel = nullptr;
static Arduino_RGB_Display *gfx = nullptr;

static uint8_t gtAddr = 0;            // 0x5D or 0x14 once found
static uint16_t gtMaxX = 800, gtMaxY = 480;
static TouchPoint lastTouch;
static uint32_t lastTouchReport = 0;

static bool i2cWrite1(uint8_t addr, uint8_t value) {
  Wire.beginTransmission(addr);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

static bool gtRead(uint16_t reg, uint8_t *buf, uint8_t len) {
  Wire.beginTransmission(gtAddr);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((int)gtAddr, (int)len) != len) return false;
  for (uint8_t i = 0; i < len; ++i) buf[i] = Wire.read();
  return true;
}

static void gtWrite(uint16_t reg, uint8_t v) {
  Wire.beginTransmission(gtAddr);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  Wire.write(v);
  Wire.endTransmission();
}

static bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

bool boardBegin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);

  // 1) I/O expander: outputs on, backlight + LCD out of reset, touch held in reset.
  bool expander = i2cWrite1(CH422G_SET, 0x01) && i2cWrite1(CH422G_OUT, EXIO_RUN_TOUCH_RESET);
  if (!expander) Serial.println("[board] CH422G not answering on I2C (pins 8/9). Is this the 4.3 (not 4.3B)?");

  // 2) GT911 reset. Holding INT low while reset is released selects I2C address 0x5D.
  pinMode(PIN_TOUCH_INT, OUTPUT);
  digitalWrite(PIN_TOUCH_INT, LOW);
  delay(20);
  i2cWrite1(CH422G_OUT, EXIO_RUN);  // release touch reset
  delay(10);
  pinMode(PIN_TOUCH_INT, INPUT);
  delay(60);

  // 3) Screen. Timings from the community Arduino_GFX setup for this exact board.
  panel = new Arduino_ESP32RGBPanel(
      5 /* DE */, 3 /* VSYNC */, 46 /* HSYNC */, 7 /* PCLK */,
      1 /* R3 */, 2 /* R4 */, 42 /* R5 */, 41 /* R6 */, 40 /* R7 */,
      39 /* G2 */, 0 /* G3 */, 45 /* G4 */, 48 /* G5 */, 47 /* G6 */, 21 /* G7 */,
      14 /* B3 */, 38 /* B4 */, 18 /* B5 */, 17 /* B6 */, 10 /* B7 */,
      0 /* hsync_polarity */, 40 /* hsync_front_porch */, 48 /* hsync_pulse_width */, 88 /* hsync_back_porch */,
      0 /* vsync_polarity */, 13 /* vsync_front_porch */, 3 /* vsync_pulse_width */, 32 /* vsync_back_porch */,
      1 /* pclk_active_neg */, LCD_PCLK_HZ /* prefer_speed */, false /* useBigEndian */,
      0 /* de_idle_high */, 0 /* pclk_idle_high */,
      (size_t)(800 * LCD_BOUNCE_ROWS) /* bounce_buffer_size_px, see config.h */);
  gfx = new Arduino_RGB_Display(800, 480, panel, 0 /* rotation */, true /* auto_flush */);
  size_t internalBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (!gfx->begin()) {
    Serial.println("[board] display init failed. Check Tools > PSRAM = OPI PSRAM.");
    if (LCD_BOUNCE_ROWS) Serial.println("[board] if it's short of memory, lower LCD_BOUNCE_ROWS in config.h.");
    return false;
  }
  // Say what the panel actually got, so a tearing picture can be diagnosed from the log
  // rather than guessed at.
  size_t internalAfter = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  Serial.printf("[board] panel up: %u Hz pixel clock, bounce buffer %d rows (%u bytes of internal RAM), %u free\n",
                (unsigned)LCD_PCLK_HZ, (int)LCD_BOUNCE_ROWS, (unsigned)(internalBefore - internalAfter),
                (unsigned)internalAfter);
  if (LCD_BOUNCE_ROWS == 0)
    Serial.println("[board] no bounce buffer: the panel reads PSRAM directly, so a busy "
                   "network can tear the picture. See LCD_BOUNCE_ROWS in config.h.");
  gfx->fillScreen(rgb565(0xd8, 0xf3, 0xe8));

  // 4) Find the touch chip and read the resolution it's configured for.
  if (i2cPresent(0x5D)) gtAddr = 0x5D;
  else if (i2cPresent(0x14)) gtAddr = 0x14;
  if (gtAddr) {
    uint8_t cfg[4];
    if (gtRead(0x8048, cfg, 4)) {
      uint16_t mx = cfg[0] | (cfg[1] << 8), my = cfg[2] | (cfg[3] << 8);
      if (mx >= 100 && mx <= 4096 && my >= 100 && my <= 4096) { gtMaxX = mx; gtMaxY = my; }
    }
    Serial.printf("[board] GT911 at 0x%02X, %ux%u\n", gtAddr, gtMaxX, gtMaxY);
  } else {
    Serial.println("[board] GT911 touch chip not found; the screen will work without touch.");
  }
  return true;
}

bool boardHasTouch() { return gtAddr != 0; }

void boardPush(int x, int y, int w, int h, const uint16_t *pixels) {
  if (gfx) gfx->draw16bitRGBBitmap(x, y, (uint16_t *)pixels, w, h);
}

TouchPoint boardTouch() {
  if (!gtAddr) return lastTouch;
  uint8_t status;
  if (!gtRead(0x814E, &status, 1)) return lastTouch;
  uint32_t now = millis();
  if (status & 0x80) {  // a fresh report is waiting
    uint8_t points = status & 0x0F;
    if (points > 0 && points <= 5) {
      uint8_t d[8];
      if (gtRead(0x814F, d, 8)) {  // first finger: id, xL, xH, yL, yH, size...
        int x = d[1] | (d[2] << 8), y = d[3] | (d[4] << 8);
        if (gtMaxX != 800 || gtMaxY != 480) {  // scale if the chip uses another resolution
          x = x * 800 / gtMaxX;
          y = y * 480 / gtMaxY;
        }
#if TOUCH_SWAP_XY
        int t = x * 480 / 800; x = y * 800 / 480; y = t;
#endif
#if TOUCH_INVERT_X
        x = 799 - x;
#endif
#if TOUCH_INVERT_Y
        y = 479 - y;
#endif
        lastTouch.down = true;
        lastTouch.x = constrain(x, 0, 799);
        lastTouch.y = constrain(y, 0, 479);
      }
    } else {
      lastTouch.down = false;  // "0 points" = finger lifted
    }
    gtWrite(0x814E, 0);  // tell the chip we've read it
    lastTouchReport = now;
  } else if (lastTouch.down && now - lastTouchReport > 150) {
    lastTouch.down = false;  // reports stopped arriving: treat as lifted
  }
  return lastTouch;
}
