#pragma once
#include <Arduino.h>

void scrIntro();                 // button guide, shown at start
void scrConnectBegin();          // "Connect your phone" screen (static part)
void scrConnectTick();           // animated rings, call from loop()
void scrCelebrate();             // short "connected" night-sky animation (blocking ~3 s)
void scrInfo(bool connected);    // help screen (opened with a BOOT tap while playing)