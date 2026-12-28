#pragma once
#include <Arduino.h>

// Bluetooth LOW ENERGY link. The ESP32 is NOT a speaker: it only receives
// "what is playing" from the Pulse app on the phone. Audio stays on the phone.

struct BtSnapshot {
  char     title[64];
  char     artist[48];
  char     album[48];
  char     app[16];       // app name sent by the phone (used for unknown apps)
  uint32_t durationMs;
  uint8_t  source;        // 0 Spotify, 1 Apple Music, 2 YT Music, 3 other
};

// Start BLE once (safe to call again). deviceName = BLE name.
void btStart(const char* deviceName);

// Call often from loop(): handles the data that arrived from the phone.
void btPoll();

bool btIsConnected();

// Each returns true once when something new arrived.
bool btTakeTrackChange(BtSnapshot& s);
bool btTakePosition(uint32_t& positionMs);
bool btTakePlayState(bool& playing);
// 64x64 cover. mono = true: 1 bit per pixel (512 bytes, MSB first, row by row).
// mono = false: RGB565 (8192 bytes). Returns true once when a new cover is complete.
bool btTakeArt(const uint8_t** data, bool* mono);
