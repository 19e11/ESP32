#include <Arduino.h>
#include <TFT_eSPI.h>
#include "app.h"
#include "ui.h"
#include "nowplaying.h"
#include "btlink.h"

// 1 = run on built-in demo songs (no phone needed), 0 = live data from the phone
#define NP_DEMO 0

// -------------------------------------------------------------
// NOW PLAYING SCREEN (160 x 128, landscape), pixel / terminal style
//
//  [icon] SOURCE NAME                    (i) ||||.
//  ......................................
//  +--------+  > Title (scrolls if long)
//  | 64x64  |  @ Artist
//  |  cover |  # Album
//  +--------+  01:02
//  [|||||||||||#.......................]
//  -02:18                    VIA SOURCE _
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

// ---- Themes: one per source. YT Music is "amber mono" like an old terminal. ----
struct Theme {
  const char* name;
  uint16_t bg, accent, text, muted, faint, dim;
  uint16_t cov1, cov2, covBg;
  bool mono;
  const char* const* icon;
};
static const Theme THEMES[4] = {
  { "SPOTIFY",     UI_BG, C565(29, 185, 84),  UI_TEXT, UI_MUTED, C565(80, 90, 135), UI_DIM,
    C565(81, 170, 63),  C565(221, 255, 55), C565(16, 16, 20), false, ICON_SPOTIFY },
  { "APPLE MUSIC", UI_BG, C565(250, 45, 72),  UI_TEXT, UI_MUTED, C565(80, 90, 135), UI_DIM,
    C565(170, 63, 145), C565(168, 55, 255), C565(16, 16, 20), false, ICON_APPLE },
  { "YT MUSIC",    C565(0, 0, 0), C565(255, 176, 0), C565(255, 176, 0), C565(150, 100, 0), C565(140, 96, 0), C565(60, 40, 0),
    C565(140, 96, 0),   C565(255, 176, 0),  C565(14, 9, 0),   true,  ICON_YTM },
  { "NOW PLAYING", UI_BG, UI_ACCENT,           UI_TEXT, UI_MUTED, C565(80, 90, 135), UI_DIM,
    C565(63, 145, 170), C565(55, 168, 255), C565(16, 16, 20), false, ICON_APPLE },
};

// ---- Layout ----
#define ART_X 6
#define ART_Y 24
#define ART_S 64
#define PFX_X 82               // prompt characters  > @ #
#define TXT_X 90               // text start
#define TXT_W 66               // text width
#define L1_Y  26
#define L2_Y  39
#define L3_Y  51
#define TIME_X 80
#define TIME_Y 67
#define BAR_X 6
#define BAR_Y 100
#define BAR_SEGS 37            // 37 * 4 px = 148 px
#define FOOT_Y 112

// ---- State ----
static NowPlaying np;
static uint8_t    curSource = NP_GENERIC;
static char       appLabel[16] = "";
static bool       hasArt = false;
static const uint8_t* artData = nullptr;      // cover from the phone
static bool       artMono = false;
static uint16_t   artRender[64 * 64];           // 1-bit cover expanded to screen colours
static TFT_eSprite line = TFT_eSprite(&tft);
static bool       spriteOk = false;

static uint32_t baseStamp = 0, basePos = 0;
static int      lastFilled = -1, lastSecond = -1;
static uint32_t lastMarquee = 0, lastBar = 0, lastEq = 0, lastBlink = 0;
static int      offTitle = 0, offArtist = 0;
static int      eqH[5] = {2, 2, 2, 2, 2};
static bool     blinkOn = true;
static bool     statusMode = false;   // showing a message (not a real track)
static int      demoIndex = 0;

static const Theme& T() { return THEMES[curSource]; }

// ---- Helpers ----
static uint32_t hashStr(const char* a, const char* b) {
  uint32_t h = 2166136261u;                       // FNV-1a
  for (const char* p = a; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  for (const char* p = b; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  return h;
}

static String sourceName() {
  if (curSource == NP_GENERIC && appLabel[0]) return uiUpper(appLabel);
  return String(T().name);
}

static void drawIcon(int x, int y) {
  const Theme& t = T();
  for (int ry = 0; ry < 14; ry++) {
    for (int rx = 0; rx < 14; rx++) {
      char c = t.icon[ry][rx];
      if (c == '.') continue;
      uint16_t col;
      if (t.mono) col = (c == '#') ? t.muted : (c == 'k') ? t.bg : t.accent;
      else        col = (c == '#') ? t.accent : (c == 'k') ? C565(16, 16, 16) : UI_TEXT;
      tft.drawPixel(x + rx, y + ry, col);
    }
  }
}

// ---- Header: icon + name, (i) help icon, equalizer ----
static void drawEq() {
  const Theme& t = T();
  tft.fillRect(139, 2, 21, 16, t.bg);
  for (int i = 0; i < 5; i++) {
    int x = 140 + i * 4;
    if (np.playing) {
      int h = eqH[i];
      tft.fillRect(x, 16 - h, 3, h, t.accent);
    } else {
      tft.fillRect(x, 14, 3, 2, t.dim);            // paused: flat dots
    }
  }
}

static void drawHeader() {
  const Theme& t = T();
  tft.fillRect(0, 0, 160, 21, t.bg);
  drawIcon(5, 3);
  uiText(sourceName().c_str(), 23, 7, t.text, t.bg);
  tft.drawCircle(131, 10, 5, t.muted);             // (i) help icon
  tft.fillRect(130, 6, 2, 2, t.muted);
  tft.fillRect(130, 9, 2, 4, t.muted);
  drawEq();
  uiDotted(20, t.dim);
}

// ---- Cover ----
static void drawArtFrame() {
  const Theme& t = T();
  tft.drawRect(ART_X - 1, ART_Y - 1, ART_S + 2, ART_S + 2, t.dim);
  const int L = 5;                                 // accent corner brackets
  int x0 = ART_X - 2, y0 = ART_Y - 2, x1 = ART_X + ART_S + 1, y1 = ART_Y + ART_S + 1;
  tft.drawFastHLine(x0, y0, L, t.accent);         tft.drawFastVLine(x0, y0, L, t.accent);
  tft.drawFastHLine(x1 - L + 1, y0, L, t.accent); tft.drawFastVLine(x1, y0, L, t.accent);
  tft.drawFastHLine(x0, y1, L, t.accent);         tft.drawFastVLine(x0, y1 - L + 1, L, t.accent);
  tft.drawFastHLine(x1 - L + 1, y1, L, t.accent); tft.drawFastVLine(x1, y1 - L + 1, L, t.accent);
}

// Generated pixel-art cover: 8x8 grid, mirrored left/right, unique per song.
static void drawFallbackArt() {
  const Theme& t = T();
  uint32_t h = hashStr(np.title, np.artist);
  uint32_t bits = h >> 4;
  tft.fillRect(ART_X, ART_Y, ART_S, ART_S, t.covBg);
  for (int row = 0; row < 8; row++) {
    for (int col = 0; col < 4; col++) {
      int bit = row * 4 + col;
      if (!((bits >> bit) & 1)) continue;
      uint16_t c = ((h >> (bit % 24)) & 4) ? t.cov2 : t.cov1;
      tft.fillRect(ART_X + col * 8,       ART_Y + row * 8, 7, 7, c);
      tft.fillRect(ART_X + (7 - col) * 8, ART_Y + row * 8, 7, 7, c);
    }
  }
}

static void drawArt() {
  if (hasArt && artData) {
    if (artMono) {
      // 1-bit dithered cover: bright pixels in the theme's text colour on a dark background
      const Theme& t = T();
      for (int i = 0; i < 64 * 64; i++) {
        bool on = artData[i >> 3] & (0x80 >> (i & 7));
        artRender[i] = on ? t.text : t.covBg;
      }
      tft.pushImage(ART_X, ART_Y, ART_S, ART_S, artRender);
    } else {
      tft.pushImage(ART_X, ART_Y, ART_S, ART_S, (uint16_t*)artData);
    }
  } else {
    drawFallbackArt();
  }
  drawArtFrame();
}

// ---- Text ----
// One text line that scrolls sideways when it does not fit. Flicker-free via sprite.
static void drawLine(const char* text, int y, uint16_t color, int& offset) {
  const Theme& t = T();
  if (!spriteOk) { uiText(text, TXT_X, y, color, t.bg); return; }
  line.fillSprite(t.bg);
  line.setTextSize(1);
  line.setTextDatum(TL_DATUM);
  line.setTextColor(color, t.bg);
  int w = line.textWidth(text, 1);
  if (w <= TXT_W) {
    line.drawString(text, 0, 0, 1);
  } else {
    int span = w + 24;
    if (offset >= span) offset = 0;
    line.drawString(text, -offset, 0, 1);
    line.drawString(text, -offset + span, 0, 1);
  }
  line.pushSprite(TXT_X, y);
}

static void drawTexts() {
  const Theme& t = T();
  uiText(">", PFX_X, L1_Y, t.accent, t.bg);
  drawLine(np.title, L1_Y, t.text, offTitle);
  uiText("@", PFX_X, L2_Y, t.muted, t.bg);
  drawLine(np.artist, L2_Y, t.muted, offArtist);
  if (np.album[0]) {
    int dummy = 0;
    uiText("#", PFX_X, L3_Y, t.faint, t.bg);
    drawLine(np.album, L3_Y, t.faint, dummy);
  }
}

static void fmtTime(char* out, uint32_t ms) {
  uint32_t s = ms / 1000;
  snprintf(out, 8, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

static void drawTimeBig(uint32_t pos) {
  const Theme& t = T();
  char a[8];
  fmtTime(a, pos);
  tft.fillRect(TIME_X, TIME_Y, 54, 16, t.bg);
  if (statusMode) return;                          // no clock while we only show a message
  tft.setTextSize(1);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(t.accent, t.bg);
  tft.drawString(a, TIME_X, TIME_Y, 2);
}

static void drawFooter(uint32_t pos, bool full) {
  const Theme& t = T();
  if (full) {
    String via;
    if (statusMode) via = "WAITING FOR MUSIC";
    else            via = String("VIA ") + sourceName();
    tft.fillRect(0, FOOT_Y, 160, 10, t.bg);
    uiText(via.c_str(), 148, FOOT_Y, t.muted, t.bg, TR_DATUM);
  }
  // remaining time, left
  char b[12];
  if (statusMode) {
    b[0] = 0;
  } else if (np.durationMs > 0) {
    uint32_t rem = np.durationMs > pos ? np.durationMs - pos : 0;
    char m[8]; fmtTime(m, rem);
    snprintf(b, sizeof(b), "-%s", m);
  } else {
    snprintf(b, sizeof(b), "-%s", "--:--");
  }
  tft.fillRect(BAR_X, FOOT_Y, 40, 8, t.bg);
  uiText(b, BAR_X, FOOT_Y, t.muted, t.bg);
}

static void drawCursor() {
  const Theme& t = T();
  tft.fillRect(151, FOOT_Y + 7, 6, 1, blinkOn ? t.accent : t.bg);
}

// Segmented progress bar with a white thumb at the current position.
static void drawBar(uint32_t pos) {
  const Theme& t = T();
  int filled = 0;
  if (np.durationMs > 0) filled = (int)((uint64_t)pos * BAR_SEGS / np.durationMs);
  if (filled > BAR_SEGS) filled = BAR_SEGS;
  if (filled == lastFilled) return;
  tft.fillRect(BAR_X - 1, BAR_Y - 3, 152, 11, t.bg);
  for (int i = 0; i < BAR_SEGS; i++) {
    tft.fillRect(BAR_X + i * 4, BAR_Y, 3, 4, i < filled ? t.accent : t.dim);
  }
  if (np.durationMs > 0) {
    int tx = BAR_X + filled * 4 - 1;
    tft.fillRect(tx, BAR_Y - 2, 2, 8, t.text);
  }
  lastFilled = filled;
}

static uint32_t currentPos() {
  if (!np.playing) return basePos;
  uint32_t p = basePos + (millis() - baseStamp);
  if (np.durationMs > 0 && p > np.durationMs) p = np.durationMs;
  return p;
}

static void fullRedraw() {
  const Theme& t = T();
  tft.fillScreen(t.bg);
  drawHeader();
  drawArt();
  offTitle = offArtist = 0;
  drawTexts();
  lastFilled = -1;
  lastSecond = -1;
  uint32_t p = currentPos();
  drawBar(p);
  drawTimeBig(p);
  drawFooter(p, true);
  drawCursor();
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
  statusMode = false;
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
  drawEq();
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
  statusMode = true;                   // setTrackAt cleared it; redraw as a message screen
  fullRedraw();
}

void nowPlayingRedraw() { fullRedraw(); }

void nowPlayingEnter(uint8_t source) {
  curSource = source > 3 ? NP_GENERIC : source;
  appLabel[0] = 0;
  hasArt = false;
  spriteOk = (line.createSprite(TXT_W, 9) != nullptr);
  np.playing = true;

#if NP_DEMO
  demoIndex = 0;
  loadDemo(demoIndex);
#else
  showStatus("CONNECTED", "PLAY A SONG");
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
  const uint8_t* ad; bool am;
  if (btTakeArt(&ad, &am) && haveTrack) {
    artData = ad;
    artMono = am;
    hasArt = true;
    drawArt();
  }
#endif

  uint32_t pos = currentPos();

  // Progress bar ~4x/second, times once per second
  if (now - lastBar >= 250) {
    lastBar = now;
    drawBar(pos);
    int sec = (int)(pos / 1000);
    if (sec != lastSecond) { lastSecond = sec; drawTimeBig(pos); drawFooter(pos, false); }
  }

  // Equalizer bars (only while playing)
  if (np.playing && now - lastEq >= 130) {
    lastEq = now;
    for (int i = 0; i < 5; i++) {
      int target = 2 + (int)random(0, 12);
      eqH[i] = (eqH[i] * 2 + target) / 3;
    }
    drawEq();
  }

  // Blinking cursor
  if (now - lastBlink >= 500) {
    lastBlink = now;
    blinkOn = !blinkOn;
    drawCursor();
  }

  // Marquee ~16 steps/second (only moves when a line is too long)
  if (now - lastMarquee >= 60) {
    lastMarquee = now;
    if (spriteOk) {
      const Theme& t = T();
      line.setTextSize(1);
      if (line.textWidth(np.title, 1) > TXT_W)  { offTitle++;  drawLine(np.title,  L1_Y, t.text,  offTitle); }
      if (line.textWidth(np.artist, 1) > TXT_W) { offArtist++; drawLine(np.artist, L2_Y, t.muted, offArtist); }
    }
  }
  delay(5);
}
