#include <Arduino.h>
#include <TFT_eSPI.h>
#include "ui.h"

void uiBrackets(uint16_t c) {
  const int L = 7;                              // arm length, 1 px thick
  tft.drawFastHLine(2, 2, L, c);                tft.drawFastVLine(2, 2, L, c);
  tft.drawFastHLine(160 - 2 - L, 2, L, c);      tft.drawFastVLine(157, 2, L, c);
  tft.drawFastHLine(2, 125, L, c);              tft.drawFastVLine(2, 128 - 2 - L, L, c);
  tft.drawFastHLine(160 - 2 - L, 125, L, c);    tft.drawFastVLine(157, 128 - 2 - L, L, c);
}

void uiDotted(int y, uint16_t c) {
  for (int x = 8; x < 152; x += 2) tft.drawPixel(x, y, c);
}

void uiText(const char* s, int x, int y, uint16_t fg, uint16_t bg, uint8_t datum) {
  tft.setTextSize(1);
  tft.setTextDatum(datum);
  tft.setTextColor(fg, bg);
  tft.drawString(s, x, y, 1);                   // font 1 = 6x8 pixel font
  tft.setTextDatum(TL_DATUM);
}

String uiUpper(const char* s) {
  String t(s);
  t.toUpperCase();
  return t;
}
