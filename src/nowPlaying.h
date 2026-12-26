#pragma once
#include <Arduino.h>

// Source ids
enum { NP_SPOTIFY = 0, NP_APPLE = 1, NP_YTMUSIC = 2, NP_GENERIC = 3 };

struct NowPlaying {
  char     title[64]  = "";
  char     artist[48] = "";
  char     album[48]  = "";
  uint32_t durationMs = 0;
  bool     playing    = true;
};

// Enter the Now Playing screen for a source
void nowPlayingEnter(uint8_t source);
void nowPlayingTick();
void nowPlayingRedraw();   // repaint after the help screen

// API to feed data into the screen
void npSetSource(uint8_t source);
void npSetTrack(const char* title, const char* artist, const char* album, uint32_t durationMs);
void npSetPosition(uint32_t positionMs);
void npSetPlaying(bool playing);