#include <Arduino.h>
#include <NimBLEDevice.h>
#include "btlink.h"

// Packets sent by the phone app (all numbers little-endian):
//   0x01 TRACK : [src u8][duration u32][titleLen][artistLen][albumLen][appLen] + title + artist + album + app
//   0x02 STATE : [playing u8][position u32]
//   0x03 ARTHDR: [w u8][h u8][totalBytes u16]   512 bytes = 1-bit picture, 8192 = RGB565
//   0x04 ARTDAT: [offset u16] + picture bytes
//   0x05 ARTOFF: no cover for this track

static const char* SERVICE_UUID = "7d0a0001-1f5b-4e5c-9a58-5b4d1b0e0001";
static const char* RX_UUID      = "7d0a0002-1f5b-4e5c-9a58-5b4d1b0e0001";

// ---- raw packets: BLE callback -> queue -> btPoll() in loop() ----
struct Frame { uint16_t len; uint8_t data[244]; };
static QueueHandle_t frameQ = nullptr;
static volatile int  connCount = 0;
static bool started = false;

class RxCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    NimBLEAttValue v = c->getValue();
    size_t n = v.length();
    if (n == 0 || n > sizeof(Frame::data)) return;
    Frame f;
    f.len = (uint16_t)n;
    memcpy(f.data, v.data(), n);
    xQueueSend(frameQ, &f, 0);
  }
};

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, ble_gap_conn_desc* desc) override {
    connCount = (int)s->getConnectedCount();
    s->updateConnParams(desc->conn_handle, 6, 12, 0, 300);   // fast link: 7.5-15 ms
    Serial.println("[BLE] phone connected");
  }
  void onDisconnect(NimBLEServer* s) override {
    connCount = (int)s->getConnectedCount();
    Serial.println("[BLE] phone disconnected");
    NimBLEDevice::startAdvertising();
  }
};

// ---- decoded state (only touched from loop(), no locking needed) ----
static BtSnapshot cur;
static bool     trackNew = false;
static uint32_t posMs = 0;      static bool posNew = false;
static bool     playing = false; static bool playNew = false;

static uint16_t artBuf[64 * 64];
static uint32_t artTotal = 0, artGot = 0;
static bool     artActive = false, artNew = false, artMono = false;

// Keep plain ASCII only: the screen font cannot draw other scripts (they become '?').
static void copyAscii(char* dst, size_t cap, const uint8_t* src, size_t n) {
  size_t o = 0;
  for (size_t i = 0; i < n && o + 1 < cap; i++) {
    uint8_t c = src[i];
    if (c >= 0x20 && c < 0x7F) {
      dst[o++] = (char)c;
    } else if (c >= 0xC0) {
      if (o == 0 || dst[o - 1] != '?') dst[o++] = '?';
    }
  }
  dst[o] = 0;
}

static uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static void handleFrame(const uint8_t* d, size_t n) {
  switch (d[0]) {
    case 0x01: {                                   // TRACK
      if (n < 10) return;
      size_t tl = d[6], al = d[7], bl = d[8], pl = d[9];
      if (n < 10 + tl + al + bl + pl) return;
      const uint8_t* p = d + 10;
      cur.source = d[1];
      cur.durationMs = rd32(d + 2);
      copyAscii(cur.title,  sizeof(cur.title),  p, tl); p += tl;
      copyAscii(cur.artist, sizeof(cur.artist), p, al); p += al;
      copyAscii(cur.album,  sizeof(cur.album),  p, bl); p += bl;
      copyAscii(cur.app,    sizeof(cur.app),    p, pl);
      artActive = false; artNew = false;           // old cover no longer valid
      trackNew = true;
      Serial.printf("[BLE] track '%s' - %s (src %u)\n", cur.title, cur.artist, cur.source);
      break;
    }
    case 0x02:                                     // STATE
      if (n < 6) return;
      playing = d[1] != 0;
      posMs = rd32(d + 2);
      playNew = posNew = true;
      Serial.printf("[BLE] state playing=%u pos=%u\n", (unsigned)playing, (unsigned)posMs);
      break;
    case 0x03:                                     // ART header
      if (n < 5) return;
      {
        uint32_t total = d[3] | (d[4] << 8);
        if (d[1] == 64 && d[2] == 64 && (total == 64 * 64 / 8 || total == 64 * 64 * 2)) {
          artTotal = total; artMono = (total == 64 * 64 / 8);
          artGot = 0; artActive = true; artNew = false;
        }
      }
      break;
    case 0x04: {                                   // ART data
      if (!artActive || n < 4) return;
      uint32_t off = d[1] | (d[2] << 8);
      uint32_t len = n - 3;
      if (off + len > artTotal) return;
      memcpy(((uint8_t*)artBuf) + off, d + 3, len);
      artGot += len;
      if (artGot >= artTotal) { artActive = false; artNew = true; Serial.println("[BLE] cover received"); }
      break;
    }
    case 0x05:
      artActive = false; artNew = false;
      break;
    default: break;
  }
}

void btPoll() {
  if (!frameQ) return;
  Frame f;
  while (xQueueReceive(frameQ, &f, 0) == pdTRUE) handleFrame(f.data, f.len);
}

void btStart(const char* deviceName) {
  if (started) return;
  started = true;
  frameQ = xQueueCreate(48, sizeof(Frame));

  NimBLEDevice::init(deviceName);
  NimBLEDevice::setMTU(247);
  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  NimBLEService* svc = server->createService(SERVICE_UUID);
  NimBLECharacteristic* rx = svc->createCharacteristic(
      RX_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(new RxCallbacks());
  svc->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  adv->start();
  Serial.printf("[BLE] advertising as '%s'\n", deviceName);
}

bool btIsConnected() { return started && connCount > 0; }

bool btTakeTrackChange(BtSnapshot& s) {
  if (!trackNew) return false;
  s = cur; trackNew = false;
  return true;
}
bool btTakePosition(uint32_t& p) { if (!posNew) return false; p = posMs; posNew = false; return true; }
bool btTakePlayState(bool& pl)   { if (!playNew) return false; pl = playing; playNew = false; return true; }
bool btTakeArt(const uint8_t** data, bool* mono) {
  if (!artNew) return false;
  artNew = false; *data = (const uint8_t*)artBuf; *mono = artMono;
  return true;
}
