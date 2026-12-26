#include <Arduino.h>
#include <TFT_eSPI.h>
#include "app.h"
#include "btlink.h"
#include "screens.h"
#include "nowplaying.h"
#include <esp_system.h>

// -------------------------------------------------------------
// FLOW:  Intro (button guide) -> Connect your phone -> "Connected"
//        animation -> Now Playing.   BOOT tap = help, BOOT hold = restart.
//        If the phone link drops, it goes back to "Connect your phone".
// -------------------------------------------------------------

TFT_eSPI tft = TFT_eSPI();

enum Screen { S_INTRO, S_CONNECT, S_CELEBRATE, S_PLAYING, S_INFO };
static Screen   screen = S_INTRO;
static uint32_t screenSince = 0;
static uint32_t lostSince = 0;      // when the phone link was lost (0 = not lost)

// ---- BOOT button: tap / hold ----
static const unsigned long LONG_PRESS_MS = 900;
static bool bootDown = false, bootLongFired = false, bootShortFlag = false;
static unsigned long bootDownAt = 0;

enum BootEvent { BOOT_NONE, BOOT_LONG };

static BootEvent pollBoot() {
  bool low = (digitalRead(PIN_BOOT_BTN) == LOW);
  unsigned long now = millis();

  if (low && !bootDown) {
    bootDown = true; bootLongFired = false; bootDownAt = now;
  } else if (low && bootDown && !bootLongFired && (now - bootDownAt >= LONG_PRESS_MS)) {
    bootLongFired = true;
    return BOOT_LONG;
  } else if (!low && bootDown) {
    bootDown = false;
    if (!bootLongFired && (now - bootDownAt >= 30)) bootShortFlag = true;
  }
  return BOOT_NONE;
}

bool consumeBootShort() {
  bool f = bootShortFlag;
  bootShortFlag = false;
  return f;
}

// Wait for BOOT to be released before resetting: if GPIO0 is low at reset,
// the ESP32 boots into download mode and the screen stays blank.
static void restartDevice() {
  tft.fillScreen(0x0000);
  tft.setTextColor(0xFFFF, 0x0000);
  tft.setTextDatum(TL_DATUM);
  tft.drawString("Restarting...", 8, 52, 2);
  tft.setTextColor(0x8C71, 0x0000);
  tft.drawString("Release BOOT", 8, 76, 1);
  while (digitalRead(PIN_BOOT_BTN) == LOW) delay(10);
  delay(100);
  ESP.restart();
}

static void go(Screen s) {
  screen = s;
  screenSince = millis();
  switch (s) {
    case S_INTRO:   scrIntro(); break;
    case S_CONNECT: scrConnectBegin(); break;
    default: break;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);

  tft.init();
  tft.setRotation(1);   // landscape 160 x 128
  tft.fillScreen(0x0000);

  // Why did we (re)start? Helps to find boot loops.
  esp_reset_reason_t why = esp_reset_reason();
  Serial.printf("[Boot] reset reason = %d\n", (int)why);

  go(S_INTRO);          // draw the screen FIRST
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(0x4A69, 0x0000);
  tft.drawString((String("r:") + (int)why).c_str(), 138, 118, 1);
  delay(300);           // let the power settle before the radio starts

  btStart(APP_NAME);    // Bluetooth only after the screen is up
  Serial.println("[App] Ready");
}

void loop() {
  btPoll();                                       // handle data from the phone
  if (pollBoot() == BOOT_LONG) restartDevice();
  bool tap = consumeBootShort();

  // Phone link lost while playing/help: go straight back to the connect screen
  if (screen == S_PLAYING || screen == S_INFO) {
    if (btIsConnected()) {
      lostSince = 0;
    } else if (lostSince == 0) {
      lostSince = millis();
    } else if (millis() - lostSince > 1500) {
      lostSince = 0;
      go(S_CONNECT);
      return;
    }
  }

  switch (screen) {
    case S_INTRO:
      if (tap || millis() - screenSince > 12000) {
        go(btIsConnected() ? S_CELEBRATE : S_CONNECT);
      }
      delay(10);
      break;

    case S_CONNECT:
      scrConnectTick();
      if (btIsConnected()) { go(S_CELEBRATE); break; }
      if (tap) go(S_INTRO);          // tap = show the button guide again
      delay(5);
      break;

    case S_CELEBRATE:
      scrCelebrate();
      nowPlayingEnter(NP_GENERIC);
      go(S_PLAYING);
      break;

    case S_PLAYING:
      nowPlayingTick();
      if (tap) { scrInfo(btIsConnected()); go(S_INFO); }
      break;

    case S_INFO:
      if (tap || millis() - screenSince > 15000) {
        nowPlayingRedraw();
        screen = S_PLAYING;
      }
      delay(10);
      break;
  }
}