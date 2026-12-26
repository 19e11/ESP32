#include <Arduino.h>
#include <TFT_eSPI.h>
#include "app.h"
#include "nowplaying.h"
#include "btlink.h"

// 1 = run on built-in demo songs (no phone needed), 0 = live data from the phone
#define NP_DEMO 0

// -------------------------------------------------------------
// NOW PLAYING SCREEN (160 x 128, landscape)
// Fed by the phone app over BLE (btlink.cpp).
// -------------------------------------------------------------

// ---- Source icons: 14x14 pixel art. '#' = accent, 'k' = dark, 'w' = white ----
static const char* const ICON_SPOTIFY[14] = {
  ".....####.....",
  "...########...",
  "..##########..",
  ".############.",
  ".#kkkkkkkkkk#.",
  ".############.",
  ".##kkkkkkkk##.",
  ".############.",
  ".###kkkkkk###.",
  ".############.",
  "..##########..",
  "...########...",
  "....######....",
  ".....####....."
};
static const char* const ICON_APPLE[14] = {
  "..##########..",
  ".############.",
  "#####wwwww####",
  "#####wwwww####",
  "#####w###w####",
  "#####w###w####",
  "#####w###w####",
  "#####w###w####",
  "###www#www####",
  "###www#www####",
  "####ww##ww####",
  "##############",
  ".############.",
  "..##########.."
};
static const char* const ICON_YTM[14] = {
  ".....####.....",
  "...########...",
  "..###wwww###..",
  ".###w####w###.",
  ".##w##w###w##.",
  "##w###www##w##",
  "##w###wwwwww##",
  "##w###wwww#w##",
  "##w###ww###w##",
  ".##w##w###w##.",
  ".###w####w###.",
  "..###wwww###..",
  "...########...",
  ".....####....."
};

struct SourceStyle { const char* name; uint8_t r, g, b; const char* const* icon; };
static const SourceStyle STYLES[4] = {
  { "Spotify",     29, 185, 84,  ICON_SPOTIFY },
  { "Apple Music", 250, 45, 72,  ICON_APPLE   },
  { "YT Music",    255, 0,   0,  ICON_YTM     },
  { "Now Playing", 80, 170, 255, ICON_APPLE   },   // unknown app: generic note icon
};

// ---- Colours (RGB565) ----
#define NP_BG     0x0000
#define NP_TEXT   0xFFFF
#define NP_MUTED  0x8C71
#define NP_DIM    0x2965
#define NP_FAINT  0x4A69

// ---- Layout ----
#define ART_X 4
#define ART_Y 22
#define ART_S 64
#define TXT_X 74
#define TXT_W 82
#define BAR_X 6
#define BAR_Y 96
#define BAR_SEG_W 3
#define BAR_SEG_GAP 1
#define BAR_SEGS 37            // 37 * 4 = 148 px

// ---- State ----
static NowPlaying np;
static uint8_t    curSource = NP_GENERIC;
static char       appLabel[16] = "";              // app name for unknown apps
static bool       hasArt = false;                 // real cover received
static const uint16_t* artPx = nullptr;
static TFT_eSprite line = TFT_eSprite(&tft);
static bool       spriteOk = false;

static uint32_t baseStamp = 0, basePos = 0;
static int      lastFilled = -1, lastSecond = -1;
static uint32_t lastMarquee = 0, lastBar = 0;
static int      offTitle = 0, offArtist = 0;
static int      demoIndex = 0;

// ---- Helpers ----
static uint16_t accent565() {
  const SourceStyle& s = STYLES[curSource];
  return tft.color565(s.r, s.g, s.b);
}

static uint32_t hashStr(const char* a, const char* b) {
  uint32_t h = 2166136261u;                       // FNV-1a
  for (const char* p = a; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  for (const char* p = b; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  return h;
}

static uint16_t hsv565(int h, int s, int v) {      // h 0-359, s/v 0-255
  int region = h / 60, rem = (h % 60) * 255 / 60;
  int p = (v * (255 - s)) / 255;
  int q = (v * (255 - (s * rem) / 255)) / 255;
  int t = (v * (255 - (s * (255 - rem)) / 255)) / 255;
  int r, g, b;
  switch (region) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
  return tft.color565(r, g, b);
}

static void drawIcon(int x, int y, const char* const* rows) {
  uint16_t acc = accent565();
  for (int ry = 0; ry < 14; ry++) {
    for (int rx = 0; rx < 14; rx++) {
      char c = rows[ry][rx];
      if (c == '.') continue;
      uint16_t col = (c == '#') ? acc : (c == 'k') ? 0x1082 : 0xFFFF;
      tft.drawPixel(x + rx, y + ry, col);
    }
  }
}

// Generated pixel-art cover: 8x8 grid, mirrored left/right, unique per song.
// Uses no RAM (draws straight to the screen). Used when no real cover exists.
static void drawFallbackArt() {
  uint32_t h = hashStr(np.title, np.artist);
  uint16_t fg = hsv565(h % 360, 200, 255);
  uint16_t fg2 = hsv565((h % 360 + 40) % 360, 160, 170);
  uint32_t bits = h >> 9;
  tft.fillRect(ART_X, ART_Y, ART_S, ART_S, 0x1082);
  const int cell = ART_S / 8;
  for (int row = 0; row < 8; row++) {
    for (int col = 0; col < 4; col++) {
      int bit = row * 4 + col;
      bool on = (bits >> bit) & 1;
      if (!on) continue;
      uint16_t c = ((bits >> (bit + 3)) & 1) ? fg : fg2;
      tft.fillRect(ART_X + col * cell,       ART_Y + row * cell, cell - 1, cell - 1, c);
      tft.fillRect(ART_X + (7 - col) * cell, ART_Y + row * cell, cell - 1, cell - 1, c);
    }
  }
}

static void drawArt() {
  if (hasArt && artPx) tft.pushImage(ART_X, ART_Y, ART_S, ART_S, (uint16_t*)artPx);
  else                 drawFallbackArt();
}

static void fmtTime(char* out, uint32_t ms) {
  uint32_t s = ms / 1000;
  snprintf(out, 8, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

static void drawTimes(uint32_t pos) {
  char a[8], b[8];
  fmtTime(a, pos);
  fmtTime(b, np.durationMs);
  tft.setTextColor(NP_MUTED, NP_BG);
  tft.fillRect(BAR_X, BAR_Y + 8, 40, 8, NP_BG);
  tft.fillRect(BAR_X + 108, BAR_Y + 8, 40, 8, NP_BG);
  tft.setTextDatum(TL_DATUM);
  tft.drawString(a, BAR_X, BAR_Y + 8, 1);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(b, BAR_X + 148, BAR_Y + 8, 1);
  tft.setTextDatum(TL_DATUM);
}

static void drawBar(uint32_t pos) {
  int filled = 0;
  if (np.durationMs > 0) filled = (int)((uint64_t)pos * BAR_SEGS / np.durationMs);
  if (filled > BAR_SEGS) filled = BAR_SEGS;
  if (filled == lastFilled) return;
  uint16_t acc = accent565();
  int from = (lastFilled < 0 || filled < lastFilled) ? 0 : lastFilled;
  for (int i = from; i < BAR_SEGS; i++) {
    int x = BAR_X + i * (BAR_SEG_W + BAR_SEG_GAP);
    tft.fillRect(x, BAR_Y, BAR_SEG_W, 4, i < filled ? acc : NP_DIM);
  }
  lastFilled = filled;
}

static void drawPlayState() {
  const int x = 146, y = 3;
  tft.fillRect(x, y, 10, 12, NP_BG);
  uint16_t acc = accent565();
  if (np.playing) {
    tft.fillTriangle(x + 1, y + 1, x + 1, y + 11, x + 9, y + 6, acc);
  } else {
    tft.fillRect(x + 1, y + 1, 3, 10, NP_MUTED);
    tft.fillRect(x + 6, y + 1, 3, 10, NP_MUTED);
  }
}

// One text line that scrolls sideways when it does not fit. Flicker-free via sprite.
static void drawLine(const char* text, int y, int font, uint16_t color, int& offset) {
  if (!spriteOk) { tft.setTextColor(color, NP_BG); tft.drawString(text, TXT_X, y, font); return; }
  line.fillSprite(NP_BG);
  line.setTextColor(color, NP_BG);
  int w = line.textWidth(text, font);
  if (w <= TXT_W) {
    line.drawString(text, 0, 0, font);
  } else {
    int span = w + 24;
    if (offset >= span) offset = 0;
    line.drawString(text, -offset, 0, font);
    line.drawString(text, -offset + span, 0, font);
  }
  line.pushSprite(TXT_X, y);
}

static void drawTexts() {
  drawLine(np.title,  24, 2, NP_TEXT,  offTitle);
  drawLine(np.artist, 44, 2, NP_MUTED, offArtist);
  int dummy = 0;
  drawLine(np.album,  66, 1, NP_FAINT, dummy);
}

static void drawTopBar() {
  const SourceStyle& s = STYLES[curSource];
  tft.fillRect(0, 0, 160, 20, NP_BG);
  drawIcon(4, 3, s.icon);
  tft.setTextColor(NP_TEXT, NP_BG);
  tft.drawString((curSource == NP_GENERIC && appLabel[0]) ? appLabel : s.name, 24, 3, 2);
  // small "i" help icon (tap BOOT to open help)
  tft.drawCircle(134, 10, 6, NP_MUTED);
  tft.fillRect(133, 6, 2, 2, NP_MUTED);
  tft.fillRect(133, 9, 2, 5, NP_MUTED);
  drawPlayState();
}

static uint32_t currentPos() {
  if (!np.playing) return basePos;
  uint32_t p = basePos + (millis() - baseStamp);
  if (np.durationMs > 0 && p > np.durationMs) p = np.durationMs;
  return p;
}

static void fullRedraw() {
  tft.fillScreen(NP_BG);
  drawTopBar();
  drawArt();
  offTitle = offArtist = 0;
  drawTexts();
  lastFilled = -1;
  lastSecond = -1;
  uint32_t p = currentPos();
  drawBar(p);
  drawTimes(p);
}

// ---- Public API ----
void npSetSource(uint8_t source) { curSource = source > 3 ? NP_GENERIC : source; }

static void setTrackAt(const char* title, const char* artist, const char* album,
                       uint32_t durationMs, uint32_t startPos) {
  strlcpy(np.title,  title,  sizeof(np.title));
  strlcpy(np.artist, artist, sizeof(np.artist));
  strlcpy(np.album,  album,  sizeof(np.album));
  np.durationMs = durationMs;
  basePos = startPos; baseStamp = millis();
  hasArt = false;                      // new track: cover arrives a moment later
  fullRedraw();
}

void npSetTrack(const char* title, const char* artist, const char* album, uint32_t durationMs) {
  setTrackAt(title, artist, album, durationMs, 0);
}

void npSetPosition(uint32_t positionMs) { basePos = positionMs; baseStamp = millis(); }

void npSetPlaying(bool playing) {
  basePos = currentPos();
  baseStamp = millis();
  np.playing = playing;
  drawPlayState();
}

// ---- Demo feed (only when NP_DEMO = 1) ----
#if NP_DEMO
struct DemoTrack { const char* t; const char* a; const char* al; uint32_t d; };
static const DemoTrack DEMO[] = {
  { "Blinding Lights",            "The Weeknd",   "After Hours",  200000 },
  { "Kesariya",                   "Arijit Singh", "Brahmastra",   268000 },
  { "Starboy (feat. Daft Punk)",  "The Weeknd",   "Starboy",      230000 },
};
static const int DEMO_COUNT = sizeof(DEMO) / sizeof(DEMO[0]);
static void loadDemo(int i) {
  const DemoTrack& d = DEMO[i % DEMO_COUNT];
  setTrackAt(d.t, d.a, d.al, d.d, 62000);
}
#endif

// ---- Phone link -> screen ----
static bool haveTrack = false;      // a real track from the phone is on screen
static bool statusKnown = false;    // phone has told us play/pause at least once
static bool statusPlaying = true;

static void showStatus(const char* line1, const char* line2) {
  haveTrack = false;
  np.playing = false;
  setTrackAt(line1, line2, "", 0, 0);
}

void nowPlayingRedraw() { fullRedraw(); }

void nowPlayingEnter(uint8_t source) {
  curSource = source > 3 ? NP_GENERIC : source;
  appLabel[0] = 0;
  hasArt = false;
  spriteOk = (line.createSprite(TXT_W, 16) != nullptr);
  np.playing = true;

#if NP_DEMO
  demoIndex = 0;
  loadDemo(demoIndex);
#else
  showStatus("Connected", "Play a song");
#endif
}

void nowPlayingTick() {
  uint32_t now = millis();

#if NP_DEMO
  if (consumeBootShort()) { demoIndex++; loadDemo(demoIndex); }
  if (np.playing && currentPos() >= np.durationMs) { demoIndex++; loadDemo(demoIndex); return; }
#else
  // ---- live data from the phone ----
  BtSnapshot snap;
  if (btTakeTrackChange(snap)) {
    haveTrack = true;
    npSetSource(snap.source);
    strlcpy(appLabel, snap.app, sizeof(appLabel));
    np.playing = statusKnown ? statusPlaying : true;   // keep what the phone last said
    setTrackAt(snap.title[0] ? snap.title : "Unknown", snap.artist, snap.album, snap.durationMs, 0);
  }
  uint32_t p;
  if (btTakePosition(p)) npSetPosition(p);
  bool pl;
  if (btTakePlayState(pl)) {
    statusKnown = true;
    statusPlaying = pl;
    if (haveTrack) npSetPlaying(pl);     // before a track arrives we just remember it
  }
  const uint16_t* px; int aw, ah;
  if (btTakeArt(&px, &aw, &ah) && haveTrack) {
    artPx = px;
    hasArt = true;
    drawArt();
  }
#endif

  uint32_t pos = currentPos();

  // Progress bar ~4x/second, time text once per second
  if (now - lastBar >= 250) {
    lastBar = now;
    drawBar(pos);
    int sec = (int)(pos / 1000);
    if (sec != lastSecond) { lastSecond = sec; drawTimes(pos); }
  }

  // Marquee ~16 steps/second (only moves when a line is too long)
  if (now - lastMarquee >= 60) {
    lastMarquee = now;
    if (spriteOk) {
      if (line.textWidth(np.title, 2) > TXT_W)  { offTitle++;  drawLine(np.title,  24, 2, NP_TEXT,  offTitle); }
      if (line.textWidth(np.artist, 2) > TXT_W) { offArtist++; drawLine(np.artist, 44, 2, NP_MUTED, offArtist); }
    }
  }
  delay(5);
}