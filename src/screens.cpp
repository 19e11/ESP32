#include <Arduino.h>
#include <TFT_eSPI.h>
#include <math.h>
#include "app.h"
#include "screens.h"

#define C_BG     0x0000
#define C_TEXT   0xFFFF
#define C_MUTED  0x8C71
#define C_FAINT  0x4A69

static uint16_t accent() { return tft.color565(80, 170, 255); }

// ---------------------------------------------------------------
// 1) Intro: what the button does
// ---------------------------------------------------------------
void scrIntro() {
  tft.fillScreen(C_BG);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(accent(), C_BG);
  tft.drawString(APP_NAME, 8, 6, 4);
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("Live song display", 8, 36, 1);
  tft.drawFastHLine(8, 50, 144, C_FAINT);

  tft.setTextColor(accent(), C_BG);  tft.drawString("BOOT tap",  8, 60, 2);
  tft.setTextColor(C_TEXT, C_BG);    tft.drawString("Help",     92, 60, 2);
  tft.setTextColor(accent(), C_BG);  tft.drawString("BOOT hold", 8, 82, 2);
  tft.setTextColor(C_TEXT, C_BG);    tft.drawString("Restart",  92, 82, 2);

  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("Tap BOOT to continue", 8, 112, 1);
}

// ---------------------------------------------------------------
// 2) Connect screen with pulsing rings around a Bluetooth sign
// ---------------------------------------------------------------
static TFT_eSprite ring = TFT_eSprite(&tft);
static bool ringTried = false, ringOk = false;
static uint32_t lastRing = 0;

static void drawRune(TFT_eSprite& s, int cx, int cy, uint16_t c) {
  s.drawLine(cx, cy - 13, cx, cy + 13, c);
  s.drawLine(cx, cy - 13, cx + 8, cy - 6, c);
  s.drawLine(cx + 8, cy - 6, cx - 8, cy + 8, c);
  s.drawLine(cx, cy + 13, cx + 8, cy + 6, c);
  s.drawLine(cx + 8, cy + 6, cx - 8, cy - 8, c);
}

void scrConnectBegin() {
  tft.fillScreen(C_BG);
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(C_TEXT, C_BG);
  tft.drawString("Connect your phone", 80, 3, 2);
  tft.setTextDatum(TL_DATUM);

  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("1 Open Bluetooth settings", 4, 78, 1);
  tft.drawString((String("2 Pair with  ") + APP_NAME).c_str(), 4, 92, 1);
  tft.drawString("3 Play any song", 4, 106, 1);
  lastRing = 0;
}

void scrConnectTick() {
  uint32_t now = millis();
  if (now - lastRing < 70) return;
  lastRing = now;
  if (!ringTried) {
    ringTried = true;
    ring.setColorDepth(8);                       // 8-bit sprite: only ~3 KB of RAM
    ringOk = (ring.createSprite(60, 48) != nullptr);
  }
  if (!ringOk) return;

  ring.fillSprite(C_BG);
  for (int k = 0; k < 3; k++) {
    float ph = fmodf(now / 1400.0f + k / 3.0f, 1.0f);
    int r = 7 + (int)(ph * 21);
    uint8_t b = (uint8_t)(255 * (1.0f - ph));
    ring.drawCircle(30, 24, r, tft.color565(0, b / 2, b));
  }
  drawRune(ring, 30, 24, 0xFFFF);
  ring.pushSprite(50, 22);
}

// ---------------------------------------------------------------
// 3) "Connected" night-sky animation
// ---------------------------------------------------------------
void scrCelebrate() {
  if (ringOk) { ring.deleteSprite(); }
  ringOk = false; ringTried = false;

  const int W = 160, H = 128;
  TFT_eSprite sp = TFT_eSprite(&tft);
  sp.setColorDepth(8);                            // 160x128 at 8-bit = 20 KB
  if (sp.createSprite(W, H) == nullptr) {         // not enough RAM: simple fallback
    tft.fillScreen(C_BG);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(C_TEXT, C_BG);
    tft.drawString("Connected", 80, 54, 4);
    tft.setTextDatum(TL_DATUM);
    delay(1200);
    return;
  }

  struct Star { int16_t x, y; float ph; } stars[34];
  uint32_t seed = 12345;
  for (int i = 0; i < 34; i++) {
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    stars[i].x = seed % W;
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    stars[i].y = seed % (H - 30);
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    stars[i].ph = (seed % 628) / 100.0f;
  }

  const uint32_t DUR = 2900;
  uint32_t t0 = millis();
  while (millis() - t0 < DUR) {
    uint32_t t = millis() - t0;

    // sky gradient
    for (int y = 0; y < H; y += 4) {
      int r = 4 + y * 26 / H, g = 6 + y * 14 / H, b = 26 + y * 60 / H;
      sp.fillRect(0, y, W, 4, tft.color565(r, g, b));
    }

    // twinkling stars
    for (int i = 0; i < 34; i++) {
      float tw = 0.5f + 0.5f * sinf(t / 140.0f + stars[i].ph);
      uint8_t v = 70 + (uint8_t)(185 * tw);
      uint16_t c = tft.color565(v, v, v);
      int x = stars[i].x, y = stars[i].y;
      sp.drawPixel(x, y, c);
      if (v > 200) {
        sp.drawPixel(x + 1, y, c); sp.drawPixel(x - 1, y, c);
        sp.drawPixel(x, y + 1, c); sp.drawPixel(x, y - 1, c);
      }
    }

    // shooting star
    if (t > 250 && t < 1250) {
      float u = (t - 250) / 1000.0f;
      float hx = -10 + u * 190, hy = 6 + u * 64;
      for (int k = 0; k < 16; k++) {
        int tx = (int)(hx - k * 2.6f), ty = (int)(hy - k * 1.2f);
        uint8_t v = 255 - k * 15;
        sp.drawPixel(tx, ty, tft.color565(v, v, v));
        sp.drawPixel(tx, ty + 1, tft.color565(v / 2, v / 2, v));
      }
    }

    // green check badge grows in, then text
    if (t > 800) {
      float a = (t - 800) / 400.0f;
      if (a > 1.0f) a = 1.0f;
      int rad = (int)(16 * a);
      sp.fillCircle(80, 50, rad, tft.color565(29, 185, 84));
      if (a >= 1.0f) {
        sp.drawLine(72, 50, 77, 55, C_TEXT); sp.drawLine(72, 51, 77, 56, C_TEXT);
        sp.drawLine(77, 55, 88, 43, C_TEXT); sp.drawLine(77, 56, 88, 44, C_TEXT);
      }
    }
    if (t > 1200) {
      sp.setTextDatum(TC_DATUM);
      sp.setTextColor(C_TEXT);
      sp.drawString("Connected", 80, 76, 2);
      sp.setTextColor(tft.color565(150, 170, 220));
      sp.drawString("Play any song", 80, 100, 1);
    }

    sp.pushSprite(0, 0);
    delay(25);
  }
  sp.deleteSprite();
}

// ---------------------------------------------------------------
// 4) Help screen
// ---------------------------------------------------------------
void scrInfo(bool connected) {
  tft.fillScreen(C_BG);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(accent(), C_BG);
  tft.drawString("Help", 8, 5, 2);
  tft.drawFastHLine(8, 26, 144, C_FAINT);

  tft.setTextColor(accent(), C_BG);  tft.drawString("BOOT tap",  8, 34, 2);
  tft.setTextColor(C_TEXT, C_BG);    tft.drawString("Back",     92, 34, 2);
  tft.setTextColor(accent(), C_BG);  tft.drawString("BOOT hold", 8, 56, 2);
  tft.setTextColor(C_TEXT, C_BG);    tft.drawString("Restart",  92, 56, 2);

  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("Bluetooth name:", 8, 84, 1);
  tft.setTextColor(C_TEXT, C_BG);
  tft.drawString(APP_NAME, 8, 94, 2);

  if (connected) {
    tft.setTextColor(tft.color565(29, 185, 84), C_BG);
    tft.drawString("Phone connected", 8, 116, 1);
  } else {
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString("Waiting for phone", 8, 116, 1);
  }
}