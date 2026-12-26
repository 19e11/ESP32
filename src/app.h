#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>

// Name shown on the phone's Bluetooth list and on screen. Change it here only.
#define APP_NAME "Pulse"

// Shared display object (defined in main.cpp)
extern TFT_eSPI tft;

// On-board BOOT button (active LOW)
#define PIN_BOOT_BTN   0

// True exactly once after a SHORT press of the BOOT button.
bool consumeBootShort();