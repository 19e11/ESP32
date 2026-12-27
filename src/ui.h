#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>
#include "app.h"

// RGB888 -> RGB565 at compile time
#define C565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

// Pulse palette (taken from the design)
#define UI_BG      C565(8, 10, 24)
#define UI_ACCENT  C565(80, 170, 255)
#define UI_TEXT    C565(235, 240, 255)
#define UI_MUTED   C565(105, 115, 160)
#define UI_DIM     C565(40, 46, 80)
#define UI_GREEN   C565(29, 185, 84)

void   uiBrackets(uint16_t c);                 // 4 corner brackets at the screen edge
void   uiDotted(int y, uint16_t c);            // dotted divider line
void   uiText(const char* s, int x, int y, uint16_t fg, uint16_t bg, uint8_t datum = TL_DATUM);
String uiUpper(const char* s);                 // upper-case copy (the pixel font looks best in caps)
