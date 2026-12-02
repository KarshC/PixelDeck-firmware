// board.h - Waveshare ESP32-S3-Touch-LCD-4.3 hardware: screen, touch, backlight.
#pragma once
#include "ui.h"

bool boardBegin();                                                     // call once in setup()
void boardPush(int x, int y, int w, int h, const uint16_t *pixels);    // copy pixels to the screen
TouchPoint boardTouch();                                               // read the touch panel
bool boardHasTouch();
