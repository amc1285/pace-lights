// Millard North pace lights - ESP32 controller
//
// The ESP32 makes its own Wi-Fi network. Join it on a phone and the control
// page opens (or browse to http://192.168.4.1). The ESP32 keeps the pace
// clock and drives the LED strips, so the lights stay on time even if the
// phone locks or leaves the deck.
//
// Pace logic lives in pace_logic.h and matches the Lane Pacer Simulator exactly.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <FastLED.h>       // colors and math only; LED data goes out through our own RMT driver below
#include "driver/rmt_tx.h"
#include "esp_system.h"
#include <ESP_I2S.h>   // Gledopto's built-in PDM microphone (party mode)
// Bluetooth is off: Wi-Fi only (join MN-PaceLights, open http://192.168.4.1).
// To try Bluetooth again later, uncomment these lines.
// #include <BLE.h>
// #define USE_BLE 1
#include "web_page.h"
#include "pace_logic.h"

// ---------------- hardware settings ----------------
#define MAX_LANES 6
#define MAX_LEDS_PER_LANE 1600   // 25 yd at 60 LEDs/m is 1372; five 5 m reels are 1500

// Two controller boards are supported (Light settings > Controller board):
//  Gledopto Elite GL-C-618WL (default): level shifter built in, lanes 1-4 on IO16, IO12, IO4, IO2.
//    Its relay on GPIO18 switches power to the 4 output terminals; GPIO17 is its button.
//  ESP32 + 74AHCT125 chip: lanes 1-6 on the pins below (lanes 1-4 on chip 1, 5-6 on chip 2).
#define GL_L1 16
#define GL_L2 12
#define GL_L3 4
#define GL_L4 2
#define GL_RELAY 18
#define PIN_L1 18
#define PIN_L2 17
#define PIN_L3 16
#define PIN_L4 19
#define PIN_L5 21
#define PIN_L6 22

const char *AP_SSID = "MN-PaceLights";
// Wi-Fi password comes from the AP_PASS repository secret (GitHub writes secrets.h
// at build time). For an Arduino IDE build, make PaceLights/secrets.h yourself with:
//   #define PACE_AP_PASS "yourpassword"   (8+ characters; don't commit it)
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing secrets.h - see the comment above."
#endif
const char *AP_PASS = PACE_AP_PASS;
const float LEAD_IN = -5.0f;          // clock starts at -0:05
const char *CONFIG_PATH = "/config.json";
const char *RACES_PATH = "/races.json";   // saved meet races for Race splits

// Same swimmer colors as the control page
const CRGB SWIMMER_COLORS[MAX_SWIMMERS] = {
  CRGB(0x2b, 0xff, 0x5f), CRGB(0xff, 0x3b, 0x3b), CRGB(0xff, 0x3b, 0xd0), CRGB(0x38, 0xe8, 0xff),
  CRGB(0x7c, 0xff, 0x3a), CRGB(0xff, 0x2d, 0x8f), CRGB(0x7a, 0x5c, 0xff), CRGB(0xff, 0xe2, 0x3a),
  CRGB(0xff, 0x8a, 0x2b), CRGB(0xff, 0xff, 0xff)};

// ---------------- configuration ----------------

Lane lanes[MAX_LANES];
uint8_t numLanes = 1;
float lightLenYd = 2.0f;
uint8_t brightness = 100;        // 0-255
uint16_t ledsPerLane = 686;      // 30 LEDs/m x 22.86 m
uint16_t laneLeds[MAX_LANES];    // per-lane LED count while lanes are being built up; 0 = ledsPerLane
// Strip layout (see StripGeo in pace_logic.h). ledsPerM 0 = stretch all LEDs evenly over 25 yd.
float ledsPerM = 0;              // 60 for 60 LEDs/m strip
uint16_t ledsPerReel = 0;        // 300 for 5 m reels at 60/m; 0 = no gaps
float gapIn = 0;                 // dark inches at each reel-to-reel join
bool anchorFar = false;          // true: last LED against the far wall
char colorOrder[4] = "GRB";
enum : uint8_t { BOARD_GLEDOPTO = 0, BOARD_CHIP = 1 };
uint8_t board = BOARD_GLEDOPTO;
bool relayHigh = true;           // tested on a real GL-C-618WL: outputs powered when GPIO18 is high
uint8_t regBoard = 255;
int maxLanes() { return 2; }   // two strips, two lanes (each gets the biggest LED buffer)
String configJson;               // last saved config, served back to the page
// Track mode: lane 1's strip lies along a track or runway (meters). See Track in pace_logic.h.
bool trackOn = false;
Track trk;

// LED buffers are allocated at power-on for the lanes in use only, after Bluetooth
// and Wi-Fi have started (Bluetooth needs a big block of free memory to start).
CRGB *leds[MAX_LANES] = {nullptr};
// What the LED driver was set up with at power-on. Changing lanes or LED counts restarts.
uint8_t regLanes = 0;
uint16_t regLeds[MAX_LANES];
const uint8_t LANE_PINS[MAX_LANES] = {PIN_L1, PIN_L2, PIN_L3, PIN_L4, PIN_L5, PIN_L6};
const uint8_t GL_PINS[4] = {GL_L1, GL_L2, GL_L3, GL_L4};

// ---------- LED output ----------
// Each lane gets its own RMT channel with as much buffer memory as the chip
// allows (2 lanes: 256 bits each), so Wi-Fi interrupts can't starve the
// refill and scramble the data. All lanes send at the same time.
struct LedOut { rmt_channel_handle_t ch; rmt_encoder_handle_t enc; uint8_t *buf; uint16_t n; };
LedOut ledOut[MAX_LANES] = {};
int ledOuts = 0;

bool ledOutAdd(int i, int pin, uint16_t n, int lanes) {
  size_t mem = lanes <= 2 ? 256 : lanes <= 4 ? 128 : 64;
  LedOut &o = ledOut[i];
  o.buf = (uint8_t *)calloc(n, 3);
  if (!o.buf) return false;
  o.n = n;
  rmt_bytes_encoder_config_t ec = {};
  // 10 MHz ticks: 0 = 0.3 us high, 0.9 us low; 1 = 0.8 us high, 0.4 us low (WS2812B/WS2815)
  ec.bit0.duration0 = 3; ec.bit0.level0 = 1; ec.bit0.duration1 = 9; ec.bit0.level1 = 0;
  ec.bit1.duration0 = 8; ec.bit1.level0 = 1; ec.bit1.duration1 = 4; ec.bit1.level1 = 0;
  ec.flags.msb_first = 1;
  if (rmt_new_bytes_encoder(&ec, &o.enc) != ESP_OK) return false;
  rmt_tx_channel_config_t cc = {};
  cc.gpio_num = (gpio_num_t)pin;
  cc.clk_src = RMT_CLK_SRC_DEFAULT;
  cc.resolution_hz = 10000000;
  cc.trans_queue_depth = 1;
  for (; mem >= 64; mem /= 2) {
    cc.mem_block_symbols = mem;
    if (rmt_new_tx_channel(&cc, &o.ch) == ESP_OK) break;
    o.ch = nullptr;
  }
  if (!o.ch) return false;
  rmt_enable(o.ch);
  Serial.printf("Lane %d: GPIO %d, %u LEDs, %u-bit buffer\n", i + 1, pin, n, (unsigned)mem);
  return true;
}

void ledShow() {
  rmt_transmit_config_t tc = {};
  uint16_t scale = (uint16_t)brightness + 1;
  for (int i = 0; i < ledOuts; i++) {
    LedOut &o = ledOut[i];
    if (!o.ch || !leds[i]) continue;
    uint8_t *b = o.buf;
    for (uint16_t j = 0; j < o.n; j++) {
      const CRGB &c = leds[i][j];
      *b++ = (c.r * scale) >> 8; *b++ = (c.g * scale) >> 8; *b++ = (c.b * scale) >> 8;
    }
    rmt_transmit(o.ch, o.enc, o.buf, (size_t)o.n * 3, &tc);
  }
  for (int i = 0; i < ledOuts; i++) if (ledOut[i].ch) rmt_tx_wait_all_done(ledOut[i].ch, 200);
  delayMicroseconds(300);   // latch (WS2815 needs 280 us of low)
}

uint16_t nLeds(int lane) { return laneLeds[lane] ? laneLeds[lane] : ledsPerLane; }

// configJson is read by the Bluetooth task and written by loop(); this keeps them apart.
SemaphoreHandle_t cfgLock = nullptr;

// ---------------- pace clock ----------------
bool running = false;
float tBase = LEAD_IN;
uint32_t msBase = 0;
uint32_t testUntil = 0;
uint8_t fun = 0;   // fun lights: 0 off, 1 party lights (on their own), 2 music lights (Gledopto mic)

// The clock starts at -0:05 for swimming, or at -countdown for track.
float leadIn() { return trackOn ? -trk.countdown : LEAD_IN; }

float clockNow() {
  return running ? tBase + (millis() - msBase) / 1000.0f : tBase;
}

// ---------------- LED drawing ----------------
CRGB orderColor(CRGB c) {
  // Strips are driven as RGB; remap here so the color order is a setting, not a rebuild.
  uint8_t v[3] = {c.r, c.g, c.b};
  uint8_t out[3];
  for (int q = 0; q < 3; q++) {
    char ch = colorOrder[q];
    out[q] = ch == 'R' ? v[0] : ch == 'G' ? v[1] : v[2];
  }
  return CRGB(out[0], out[1], out[2]);
}

StripGeo geo(int lane) {
  StripGeo g;
  g.n = nLeds(lane);
  if (ledsPerM > 0) {
    g.pitch = 1.0f / (ledsPerM * 0.9144f);   // yards per LED
    g.perReel = ledsPerReel;
    g.gap = gapIn / 36.0f;
    g.far = anchorFar;
  } else {                                   // stretch to fit, as before
    g.pitch = poolFloor().len / (g.n - 1);
    g.perReel = 0; g.gap = 0; g.far = false;
  }
  return g;
}

void setPx(int lane, int idx, CRGB c) {
  if (idx < 0 || idx >= nLeds(lane)) return;
  if (!leds[lane] || idx >= regLeds[lane]) return;   // lane not set up since power-on
  leds[lane][idx] = orderColor(c);
}

// Light from yard a to yard b. Brightness fades from the lead edge (lead) back.
void litRange(int lane, const Lane &l, float a, float b, CRGB color, float lead, bool fade) {
  if (b < a) { float tmp = a; a = b; b = tmp; }
  if (a < 0) a = 0;
  if (b > POOL_YD) b = POOL_YD;
  StripGeo g = geo(lane);
  float ua = uForYd(g, l.reverse, a), ub = uForYd(g, l.reverse, b);
  if (ua > ub) { float tmp = ua; ua = ub; ub = tmp; }
  int qa = max(0, (int)floorf(qApprox(g, ua)) - 1);
  int qb = min((int)g.n - 1, (int)ceilf(qApprox(g, ub)) + 1);
  float span = b - a > 0.01f ? b - a : 0.01f;
  for (int q = qa; q <= qb; q++) {
    float u = ledYd(g, l.reverse, q);
    if (u < a - 0.001f || u > b + 0.001f) continue;
    float alpha = fade ? 0.35f + 0.65f * (1.0f - fabsf(lead - u) / span) : 1.0f;
    CRGB c = color;
    c.nscale8_video((uint8_t)(constrain(alpha, 0.0f, 1.0f) * 255));
    setPx(lane, q, c);
  }
}

void drawLane(int i, float t) {
  if (!leds[i]) return;
  fill_solid(leds[i], regLeds[i], CRGB::Black);
  if (i >= numLanes) return;
  const Lane &l = lanes[i];
  for (int k = l.swimmers - 1; k >= 0; k--) {  // swimmer 1 drawn last, on top
    SwimState s = swimmerState(l, k, t);
    CRGB color = SWIMMER_COLORS[k];
    if (s.phase == SWIM) {
      litRange(i, l, s.x - s.dir * lightLenYd, s.x, color, s.x, true);
    } else if ((s.phase == READY || s.phase == REST) && s.wait <= 5.0f && fmodf(s.wait, 1.0f) > 0.5f) {
      // 5-second countdown blink: a 1-yard block at the wall the swimmer leaves from
      if (s.end < 1.0f) litRange(i, l, 0, 1, color, 0, false);
      else litRange(i, l, POOL_YD - 1, POOL_YD, color, 0, false);
    }
  }
}

// ---------------- track drawing ----------------
// Lane 1's strip measured in meters from its start end (the end the athlete runs from).
// "Strip cable at far wall" means the data cable is at the finish end.
StripGeo trackGeo() {
  StripGeo g;
  g.n = nLeds(0);
  if (ledsPerM > 0) { g.pitch = 1.0f / ledsPerM; g.perReel = ledsPerReel; g.gap = gapIn * 0.0254f; }
  else { g.pitch = 25.0f / (g.n - 1); g.perReel = 0; g.gap = 0; }   // no layout set: 25 m
  g.far = false;
  return g;
}
float trackLedM(const StripGeo &g, int q) { float u = geoU(g, q); return lanes[0].reverse ? geoLen(g) - u : u; }

// Light from a to b meters. fade: brightest at the lead end.
void litM(float a, float b, CRGB color, float lead, bool fade) {
  if (b < a) { float tmp = a; a = b; b = tmp; }
  StripGeo g = trackGeo();
  float L = geoLen(g);
  if (a < 0) a = 0;
  if (b > L) b = L;
  if (b < a) return;
  float ua = lanes[0].reverse ? L - b : a, ub = lanes[0].reverse ? L - a : b;
  int qa = max(0, (int)floorf(qApprox(g, ua)) - 1);
  int qb = min((int)g.n - 1, (int)ceilf(qApprox(g, ub)) + 1);
  float span = b - a > 0.01f ? b - a : 0.01f;
  for (int q = qa; q <= qb; q++) {
    float x = trackLedM(g, q);
    if (x < a - 0.001f || x > b + 0.001f) continue;
    float alpha = fade ? 0.35f + 0.65f * (1.0f - fabsf(lead - x) / span) : 1.0f;
    CRGB c = color;
    c.nscale8_video((uint8_t)(constrain(alpha, 0.0f, 1.0f) * 255));
    setPx(0, q, c);
  }
}

const CRGB TR_RUN(0x2b, 0xff, 0x5f), TR_STEP(0x38, 0xe8, 0xff), TR_BOARD(0xff, 0xff, 0xff), TR_LAND(0xff, 0x8a, 0x2b);

void drawTrack(float t) {
  for (int i = 0; i < regLanes; i++) if (leds[i]) fill_solid(leds[i], regLeds[i], CRGB::Black);
  if (!leds[0]) return;
  // Countdown: a red block at the start end blinks once a second, then a green "go" flash.
  if (t < 0 && t >= -trk.countdown && fmodf(-t, 1.0f) > 0.5f) litM(0, 1, CRGB(255, 0, 0), 0, false);
  if (t >= 0 && t < 0.3f) litM(0, 2, CRGB(0, 255, 0), 0, false);
  if (trk.mode == TR_JUMP) {
    bool live = t <= trackEnd(trk);
    if (live) litM(trk.jBoard - 0.05f, trk.jBoard + 0.05f, CRGB(40, 40, 40), 0, false);   // dim board line
    for (int m = 0; m < trk.nMarks; m++) {
      float x = trk.jBoard + trk.markX[m];
      CRGB c = trk.markX[m] < -0.01f ? TR_STEP : trk.markX[m] > 0.01f ? TR_LAND : TR_BOARD;
      float tm = trk.markT[m];
      if (t >= tm - trk.jLead && t < tm + 0.08f) litM(x - 0.25f, x + 0.25f, c, x, false);
      else if (t < 0 && live) { CRGB d = c; d.nscale8_video(30); litM(x - 0.1f, x + 0.1f, d, x, false); }  // where each foot goes
    }
    return;
  }
  TrackState s = trackState(trk, t);
  if (s.phase == SWIM) litM(s.x - trk.lightLen, s.x, TR_RUN, s.x, true);
  else if (trk.mode == TR_FLY && s.phase == READY && t >= 0.3f) {
    // run-in: the strip start glows so the athlete knows where the light will pick them up
    uint8_t v = 60 + (uint8_t)(50 * (1 + sinf(t * 6.0f)));
    litM(0, 1, CRGB(v, v, v), 0, false);
  }
}

// Wiring test: the whole strand lights up, a different color each yard.
// Five colors repeat (red, orange, yellow, green, blue), so a red yard starts
// at 0, 5, 10, 15 and 20 yd: yard 1 is red at the start wall and the last yard
// at the far wall is blue. If yard 1 isn't red, change Color order. LEDs that
// land off the pool (up a wall, on the deck) glow dim white so the whole strand shows.
// Colors are dimmed on purpose: a whole 25 m strand at full brightness draws far
// more than the 7.5 A fuse.
const CRGB YARD_COLORS[5] = {CRGB(110, 0, 0), CRGB(110, 40, 0), CRGB(85, 75, 0), CRGB(0, 110, 0), CRGB(0, 0, 110)};
void drawTest() {
  if (trackOn) {   // track: a different color each meter, red at 0, 5, 10, 15, 20 and 25 m
    StripGeo g = trackGeo();
    for (int q = 0; q < g.n; q++) {
      int m = (int)floorf(trackLedM(g, q));
      setPx(0, q, YARD_COLORS[(m < 0 ? 0 : m) % 5]);
    }
    return;
  }
  for (int i = 0; i < numLanes; i++) {
    const Lane &l = lanes[i];
    StripGeo g = geo(i);
    for (int q = 0; q < g.n; q++) {
      float y = ledYd(g, l.reverse, q);
      if (y < -0.001f || y > POOL_YD + 0.001f) { setPx(i, q, CRGB(18, 18, 18)); continue; }
      int yard = (int)floorf(y);
      if (yard > 24) yard = 24;
      if (yard < 0) yard = 0;
      setPx(i, q, YARD_COLORS[yard % 5]);
    }
  }
}

// ---------------- party mode ----------------
// The Gledopto Elite has a PDM microphone: clock on GPIO15, data on GPIO32.
// A small task reads it and keeps a loudness value; the lights react to it.
#define MIC_CLK 15
#define MIC_DATA 32
I2SClass mic;
volatile float micRms = 0;
bool micOn = false;
void micTask(void *) {
  static int16_t buf[256];
  float dc = 0;
  for (;;) {
    size_t n = mic.readBytes((char *)buf, sizeof(buf)) / 2;
    if (!n) { vTaskDelay(10); continue; }
    float acc = 0;
    for (size_t k = 0; k < n; k++) { dc += (buf[k] - dc) * 0.01f; float v = buf[k] - dc; acc += v * v; }
    micRms = sqrtf(acc / n);
  }
}
void micStart() {
  if (micOn || board != BOARD_GLEDOPTO) return;
  mic.setPinsPdmRx(MIC_CLK, MIC_DATA);
  if (!mic.begin(I2S_MODE_PDM_RX, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) { Serial.println("Mic did not start"); return; }
  micOn = true;
  xTaskCreatePinnedToCore(micTask, "mic", 3072, nullptr, 1, nullptr, 0);
  Serial.println("Mic on");
}

// Loudness 0..1 with automatic gain, plus beat detection. Without a mic, a 120 bpm pulse.
float pLevel = 0, pPeak = 1, pFloor = 1e9, pAvg = 0;
uint32_t lastBeat = 0;
float ripples[6]; int nRipples = 0;   // beat waves running down the lane (yards)
void musicFrame(float dt) {
  float level; bool beat = false;
  if (micOn) {
    float r = micRms;
    pFloor = min(pFloor * 1.002f + 0.5f, max(r, 1.0f));   // slowly rising noise floor
    pPeak = max(r, pPeak * 0.997f);
    if (pPeak < pFloor * 3) pPeak = pFloor * 3;
    level = constrain((r - pFloor) / (pPeak - pFloor), 0.0f, 1.0f);
    pAvg += (r - pAvg) * 0.05f;
    if (r > pAvg * 1.6f && r > pFloor * 2.5f && millis() - lastBeat > 180) beat = true;
  } else {
    float ph = (millis() % 500) / 500.0f;
    level = 0.35f + 0.65f * (1 - ph);
    if (millis() - lastBeat > 500) beat = true;
  }
  if (beat) { lastBeat = millis(); if (nRipples < 6) ripples[nRipples++] = 0; }
  pLevel = level > pLevel ? level : pLevel * 0.92f + level * 0.08f;   // fast up, slow down
  for (int k = 0; k < nRipples;) {
    ripples[k] += 18.0f * dt;                                        // 18 yd/s
    if (ripples[k] > POOL_YD + 2) ripples[k] = ripples[--nRipples]; else k++;
  }
  float hueT = millis() * 0.03f;
  for (int i = 0; i < numLanes && i < regLanes; i++) {
    if (!leds[i]) continue;
    const Lane &l = lanes[i];
    StripGeo g = geo(i);
    fill_solid(leds[i], regLeds[i], CRGB::Black);
    for (int q = 0; q < g.n; q++) {
      float y = ledYd(g, l.reverse, q);
      if (y < 0 || y > POOL_YD) continue;
      uint8_t v = y <= pLevel * POOL_YD ? 200 : 30;                  // music level fills the lane
      CRGB c = CHSV((uint8_t)(y * 10 + hueT + i * 40), 255, v);
      for (int k = 0; k < nRipples; k++) if (fabsf(y - ripples[k]) < 0.6f) c = CRGB(170, 170, 170);  // beat wave
      setPx(i, q, c);
    }
  }
}

// Party lights: three looks that change every 15 seconds, no mic needed.
void partyLightsFrame() {
  uint32_t ms = millis();
  int look = (ms / 15000) % 3;
  float t = ms / 1000.0f;
  for (int i = 0; i < numLanes && i < regLanes; i++) {
    if (!leds[i]) continue;
    const Lane &l = lanes[i];
    StripGeo g = geo(i);
    fill_solid(leds[i], regLeds[i], CRGB::Black);
    for (int q = 0; q < g.n; q++) {
      float y = ledYd(g, l.reverse, q);
      if (y < 0 || y > POOL_YD) continue;
      CRGB c;
      if (look == 0) {                       // rainbow wave rolling down the lane
        c = CHSV((uint8_t)(y * 12 - t * 60 + i * 40), 255, 170);
      } else if (look == 1) {                // team-color blocks chasing each other
        int band = (int)floorf((y - t * 6) / 2.0f);
        c = (band & 1) ? CRGB(150, 150, 150) : CRGB(0, 40, 170);
      } else {                               // twinkling sparkles on a slow color fade
        c = CHSV((uint8_t)(t * 20 + i * 40), 255, 35);
        if (random8() < 6) c = CRGB(200, 200, 200);
      }
      setPx(i, q, c);
    }
  }
}

// ---------------- config load / save ----------------
void setDefaults() {
  numLanes = 1;
  for (int i = 0; i < MAX_LANES; i++) {
    Lane &l = lanes[i];
    memset(&l, 0, sizeof(Lane));
    l.reps = 10; l.dist = 100; l.interval = 100; l.hold = 70;
    l.spacing = 5; l.delay = 0; l.swimmers = 4; l.reverse = false;
    laneLeds[i] = 0;
  }
  configJson = "";
}

float numOr(JsonVariantConst v, float d) { return (v.is<float>() || v.is<int>()) ? v.as<float>() : d; }

// Returns true if a setting that needs a restart (LED count) changed.
bool applyConfig(const String &json, String &err) {
  JsonDocument doc;
  DeserializationError de = deserializeJson(doc, json);
  if (de) { err = de.c_str(); return false; }
  JsonArray arr = doc["lanes"].as<JsonArray>();
  if (arr.isNull() || arr.size() == 0) { err = "no lanes"; return false; }

  ledsPerLane = (uint16_t)constrain((int)numOr(doc["ledsPerLane"], ledsPerLane), 10, MAX_LEDS_PER_LANE);
  ledsPerM = constrain(numOr(doc["ledsPerM"], 0), 0.0f, 200.0f);
  ledsPerReel = (uint16_t)constrain((int)numOr(doc["ledsPerReel"], 0), 0, MAX_LEDS_PER_LANE);
  gapIn = constrain(numOr(doc["gapIn"], 0), 0.0f, 240.0f);
  { const char *an = doc["anchor"] | "start"; anchorFar = strcmp(an, "far") == 0; }
  {  // pool floor profile: [[feet from start wall, depth feet], ...]
    float fx[16], fd[16]; int fn = 0;
    JsonArray fa = doc["floor"].as<JsonArray>();
    for (JsonVariant v : fa) { if (fn >= 16) break; fx[fn] = v[0] | 0.0f; fd[fn] = v[1] | 0.0f; fn++; }
    setPoolFloor(fx, fd, fn);
  }
  lightLenYd = constrain(numOr(doc["lightLen"], lightLenYd), 0.5f, 10.0f);
  brightness = (uint8_t)constrain((int)numOr(doc["brightness"], brightness), 5, 255);
  const char *co = doc["colorOrder"] | "GRB";
  if (strlen(co) == 3) strncpy(colorOrder, co, 4);
  const char *bd = doc["board"] | "gledopto";
  board = strcmp(bd, "chip") == 0 ? BOARD_CHIP : BOARD_GLEDOPTO;
  // "relayLow" (newer setting) wins; older saved setups may only have "relayHigh"
  if (!doc["relayLow"].isNull()) relayHigh = !(doc["relayLow"] | false);
  else relayHigh = doc["relayHigh"] | true;
  if (board == BOARD_GLEDOPTO && regBoard == BOARD_GLEDOPTO) digitalWrite(GL_RELAY, relayHigh ? HIGH : LOW);

  numLanes = min((int)arr.size(), maxLanes());
  for (int i = 0; i < numLanes; i++) {
    JsonObject o = arr[i];
    Lane &l = lanes[i];
    memset(&l, 0, sizeof(Lane));
    l.reps = o["reps"].isNull() ? -1 : (int)numOr(o["reps"], 10);
    l.dist = max(25, (int)numOr(o["dist"], 100));
    l.interval = max(1.0f, numOr(o["interval"], 100));
    l.hold = max(1.0f, numOr(o["hold"], 70));
    l.spacing = max(0.0f, numOr(o["spacing"], 5));
    l.delay = max(0.0f, numOr(o["delay"], 0));
    l.swimmers = (uint8_t)constrain((int)numOr(o["swimmers"], 1), 1, MAX_SWIMMERS);
    l.reverse = o["reverse"] | false;
    int nl = (int)numOr(o["leds"], 0);   // this lane's LED count (0 = LEDs per lane)
    laneLeds[i] = nl >= 10 ? (uint16_t)min(nl, MAX_LEDS_PER_LANE) : 0;
    JsonObject ov = o["overrides"];
    for (JsonPair p : ov) {
      int k = atoi(p.key().c_str());
      if (k >= 0 && k < MAX_SWIMMERS) l.overrides[k] = p.value().as<float>();
    }
    JsonObject sp = o["splits"];
    for (JsonPair p : sp) {
      int k = atoi(p.key().c_str());
      if (k < 0 || k >= MAX_SWIMMERS) continue;
      JsonArray a = p.value().as<JsonArray>();
      int n = min((int)a.size(), MAX_SPLITS);
      for (int j = 0; j < n; j++) l.splits[k][j] = a[j].as<float>();
      l.nSplits[k] = n;
    }
    // Pace by repeat, e.g. broken 200 IM: [29, 31, 35, 30]
    JsonArray rh = o["repHolds"].as<JsonArray>();
    if (!rh.isNull()) {
      int n = 0;
      for (JsonVariant v : rh) {
        if (n >= MAX_REP_HOLDS) break;
        float h = v.as<float>();
        if (h > 0) l.repHolds[n++] = h;
      }
      l.nRepHolds = (uint8_t)n;
    }
    // Each swimmer's own pace by repeat: {"0": [29, 31, 35, 30], ...}
    JsonObject srh = o["swRepHolds"];
    for (JsonPair p : srh) {
      int k = atoi(p.key().c_str());
      if (k < 0 || k >= MAX_SWIMMERS) continue;
      int n = 0;
      for (JsonVariant v : p.value().as<JsonArray>()) {
        if (n >= MAX_SW_REP) break;
        float h = v.as<float>();
        if (h > 0) l.swRep[k][n++] = h;
      }
      l.nSwRep[k] = (uint8_t)n;
    }
    // Underwater kick off the push-off wall: uwYd yards (0 = off) at uwSpeed yd/s
    l.uwYd = constrain(numOr(o["uwYd"], 0), 0.0f, 15.0f);
    l.uwSpeed = constrain(numOr(o["uwSpeed"], 2.5f), 0.5f, 6.0f);
    // Which pacing runs. Setups saved before the picker get it from what was set.
    const char *md = o["mode"] | "";
    if (!strcmp(md, "pace")) l.mode = MODE_PACE;
    else if (!strcmp(md, "repeat")) l.mode = MODE_REPEAT;
    else if (!strcmp(md, "race")) l.mode = MODE_RACE;
    else if (!strcmp(md, "uw")) l.mode = MODE_UW;
    else {
      bool anySplits = false;
      for (int k = 0; k < MAX_SWIMMERS; k++) if (l.nSplits[k]) anySplits = true;
      l.mode = l.uwYd > 0 ? MODE_UW : l.nRepHolds ? MODE_REPEAT : anySplits ? MODE_RACE : MODE_PACE;
    }
  }
  // Track mode
  {
    const char *sp = doc["sport"] | "swim";
    bool wasTrack = trackOn;
    trackOn = strcmp(sp, "track") == 0;
    JsonObject tr = doc["track"];
    memset(&trk, 0, sizeof(Track));
    const char *tm = tr["mode"] | "blocks";
    trk.mode = !strcmp(tm, "fly") ? TR_FLY : !strcmp(tm, "jump") ? TR_JUMP : TR_BLOCKS;
    trk.countdown = constrain(numOr(tr["countdown"], 3), 1.0f, 10.0f);
    trk.lightLen = constrain(numOr(tr["lightLen"], 2), 0.3f, 10.0f);
    JsonObject b = tr["blocks"];
    trk.bDist = constrain(numOr(b["dist"], 25), 1.0f, 200.0f);
    trk.bTime = constrain(numOr(b["time"], 3.9f), 0.5f, 60.0f);
    trk.bTau = constrain(numOr(b["tau"], 1.2f), 0.0f, 3.0f);
    trk.bReact = constrain(numOr(b["react"], 0), 0.0f, 1.0f);
    JsonObject f = tr["fly"];
    trk.fRunIn = constrain(numOr(f["runIn"], 20), 0.0f, 400.0f);
    trk.fDelay = constrain(numOr(f["delay"], 3), 0.0f, 120.0f);
    trk.fDist = constrain(numOr(f["dist"], 25), 1.0f, 200.0f);
    trk.fTime = constrain(numOr(f["time"], 2.8f), 0.5f, 60.0f);
    JsonObject j = tr["jump"];
    trk.jBoard = constrain(numOr(j["board"], 18), 0.0f, 200.0f);
    trk.jLead = constrain(numOr(j["lead"], 0.25f), 0.0f, 1.0f);
    // Only the athlete picked to run is kept on the controller.
    JsonArray ath = j["athletes"].as<JsonArray>();
    int ai = (int)numOr(j["athlete"], 0);
    if (!ath.isNull() && ai >= 0 && ai < (int)ath.size()) {
      int n = 0;
      for (JsonVariant v : ath[ai]["marks"].as<JsonArray>()) {
        if (n >= MAX_JUMP_MARKS) break;
        trk.markX[n] = v[0] | 0.0f; trk.markT[n] = v[1] | 0.0f; n++;
      }
      trk.nMarks = n;
    }
    if (trackOn != wasTrack && !running) tBase = leadIn();
  }
  if (cfgLock) xSemaphoreTake(cfgLock, portMAX_DELAY);
  configJson = json;
  if (cfgLock) xSemaphoreGive(cfgLock);
  // The LED driver is set up once at power-on, so a new lane count or LED count needs a restart.
  bool needRestart = false;
  if (regLanes) {
    if (numLanes != regLanes || board != regBoard) needRestart = true;
    for (int i = 0; i < numLanes && i < regLanes; i++) if (nLeds(i) != regLeds[i]) needRestart = true;
  }
  return needRestart;
}

void loadConfig() {
  setDefaults();
  if (!LittleFS.exists(CONFIG_PATH)) return;
  File f = LittleFS.open(CONFIG_PATH, "r");
  String json = f.readString();
  f.close();
  String err;
  applyConfig(json, err);
}

void saveConfig(const String &json) {
  File f = LittleFS.open(CONFIG_PATH, "w");
  f.print(json);
  f.close();
}

// ---------------- web server ----------------
WebServer server(80);
DNSServer dns;

void sendJson(const String &s, int code) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", s);
}

// Why the board last started: shows on the page so a power dip (brownout)
// can be told apart from a crash.
const char *resetWhy() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_BROWNOUT: return "power dip";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "froze";
    case ESP_RST_SW: return "settings restart";
    default: return "other";
  }
}

String stateJson() {
  String s = "{\"t\":";
  s += String(clockNow(), 3);
  s += ",\"running\":";
  s += running ? "true" : "false";
  s += ",\"testing\":";
  s += millis() < testUntil ? "true" : "false";
  s += ",\"fun\":";
  s += String(fun);
  s += ",\"mic\":";
  s += micOn ? "true" : "false";
  s += ",\"track\":";
  s += trackOn ? "true" : "false";
  s += ",\"up\":";
  s += String(millis() / 1000);
  s += ",\"reset\":\"";
  s += resetWhy();
  s += "\",\"device\":true}";
  return s;
}

// Start / pause / reset / wiring test, from the web page or Bluetooth.
void doCommand(const String &c) {
  // Track: Go always starts a fresh countdown; Stop (pause) goes back to the start.
  if (trackOn && (c == "start" || c == "pause" || c == "reset")) {
    fun = 0;
    tBase = leadIn();
    running = c == "start";
    msBase = millis();
    return;
  }
  if (c == "start") { fun = 0; if (!running) { msBase = millis(); running = true; } }
  else if (c == "pause") { if (running) { tBase = clockNow(); running = false; } }
  else if (c == "reset") { fun = 0; running = false; tBase = leadIn(); }
  else if (c == "test") { fun = 0; testUntil = millis() + 15000; }
  else if (c == "party" || c == "music") {
    uint8_t want = c == "party" ? 1 : 2;
    fun = fun == want ? 0 : want;               // same button again turns it off
    if (fun) { if (running) { tBase = clockNow(); running = false; } testUntil = 0; }
    if (fun == 2) micStart();
  }
}

// ---------------- Bluetooth ----------------
// Lets the phone app control the lights over Bluetooth while the phone stays
// on its normal Wi-Fi or cell data. Same actions as the web API:
//   CMD   (write)  "start" | "pause" | "reset" | "test" | "cfg?N" (load config chunk N into OUT)
//   CFG   (write)  config JSON in chunks: byte 0 flags (1 = first chunk, 2 = last), then text
//   STATE (read)   the same JSON as /api/state, plus the result of the last config save
//   OUT   (read)   a config chunk asked for with "cfg?N": byte 0 = 2 on the last chunk
#ifdef USE_BLE
#define BLE_NAME "MN-PaceLights"
#define BLE_SVC   "6e5a0001-7f3a-4c1e-9b0a-5ad1e7c0ffee"
#define BLE_CMD   "6e5a0002-7f3a-4c1e-9b0a-5ad1e7c0ffee"
#define BLE_CFG   "6e5a0003-7f3a-4c1e-9b0a-5ad1e7c0ffee"
#define BLE_STATE "6e5a0004-7f3a-4c1e-9b0a-5ad1e7c0ffee"
#define BLE_OUT   "6e5a0005-7f3a-4c1e-9b0a-5ad1e7c0ffee"
const int BLE_CHUNK = 400;

static const BLEUUID UUID_SVC(BLE_SVC), UUID_CMD(BLE_CMD), UUID_CFG(BLE_CFG), UUID_STATE(BLE_STATE), UUID_OUT(BLE_OUT);
BLEServer bleSrv;
BLECharacteristic bleCmdChr, bleCfgChr, bleState, bleOut;
String bleCfgBuf;
String blePendingCmd, blePendingCfg;
volatile bool bleCmdReady = false, bleCfgReady = false;
uint32_t cfgSeq = 0;
String cfgResult = "none";

// Phone wrote a command. "cfg?N" is answered right here (cheap); the rest run in loop().
void onBleCmd(BLECharacteristic &c, const BLEConnInfo &) {
  size_t n = 0;
  const uint8_t *d = c.getValue(&n);
  String cmd;
  for (size_t i = 0; i < n; i++) cmd += (char)d[i];
  cmd.trim();
  if (cmd.startsWith("cfg?")) {
    int k = cmd.substring(4).toInt();
    xSemaphoreTake(cfgLock, portMAX_DELAY);
    const String src = configJson.length() ? configJson : String("{}");
    xSemaphoreGive(cfgLock);
    int from = k * BLE_CHUNK;
    int to = min((int)src.length(), from + BLE_CHUNK);
    String part = from < (int)src.length() ? src.substring(from, to) : String("");
    uint8_t buf[BLE_CHUNK + 1];
    buf[0] = to >= (int)src.length() ? 2 : 0;
    memcpy(buf + 1, part.c_str(), part.length());
    bleOut.setValue(buf, part.length() + 1);
    return;
  }
  blePendingCmd = cmd;
  bleCmdReady = true;
}

// Phone wrote one chunk of a new config: byte 0 = flags (1 first, 2 last), then text.
void onBleCfg(BLECharacteristic &c, const BLEConnInfo &) {
  size_t n = 0;
  const uint8_t *d = c.getValue(&n);
  if (n < 1) return;
  uint8_t flags = d[0];
  if (flags & 1) bleCfgBuf = "";
  for (size_t i = 1; i < n; i++) bleCfgBuf += (char)d[i];
  if (flags & 2) {
    xSemaphoreTake(cfgLock, portMAX_DELAY);
    blePendingCfg = bleCfgBuf;
    xSemaphoreGive(cfgLock);
    bleCfgBuf = ""; bleCfgReady = true;
  }
}

void setupBle() {
  BLE.setMTU(517);                    // must come before begin()
  Serial.printf("BT: free memory %u (largest block %u)\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  BTStatus st = BLE.begin(BLE_NAME);
  if (!st || !BLE.isInitialized()) { Serial.printf("BT: did not start (%s)\n", st.toString()); return; }
  bleSrv = BLE.createServer();
  if (!bleSrv) { Serial.println("BT: no server"); return; }
  bleSrv.onConnect([](BLEServer, const BLEConnInfo &c) { Serial.printf("BT: phone connected (MTU %d)\n", c.getMTU()); });
  bleSrv.onDisconnect([](BLEServer, const BLEConnInfo &, uint8_t reason) { Serial.printf("BT: phone disconnected (reason 0x%02X)\n", reason); });
  BLEService svc = bleSrv.createService(UUID_SVC);
  if (!svc) { Serial.println("BT: no service"); return; }
  bleCmdChr = svc.createCharacteristic(UUID_CMD, BLEProperty::Write, BLEPermission::WriteOpen);
  bleCmdChr.onWrite(onBleCmd);
  bleCfgChr = svc.createCharacteristic(UUID_CFG, BLEProperty::Write, BLEPermission::WriteOpen);
  bleCfgChr.onWrite(onBleCfg);
  bleState = svc.createCharacteristic(UUID_STATE, BLEProperty::Read, BLEPermission::ReadOpen);
  bleOut = svc.createCharacteristic(UUID_OUT, BLEProperty::Read, BLEPermission::ReadOpen);
  if (!bleCmdChr || !bleCfgChr || !bleState || !bleOut) Serial.println("BT: a characteristic failed");
  bleSrv.advertiseOnDisconnect(true);  // let the phone reconnect
  st = bleSrv.start();
  Serial.printf("BT: server start %s\n", st.toString());
  BLEAdvertising adv = BLE.getAdvertising();
  adv.addServiceUUID(UUID_SVC);
  adv.setName(BLE_NAME);
  adv.setScanResponse(true);
  st = BLE.startAdvertising();
  Serial.printf("BT: advertising %s as %s\n", st.toString(), BLE_NAME);
}

String bleStateJson() {
  String s = stateJson();
  s.remove(s.length() - 1);  // drop the closing brace
  s += ",\"cfgSeq\":"; s += String(cfgSeq);
  s += ",\"cfgResult\":\""; s += cfgResult; s += "\"}";
  return s;
}

void bleLoop() {
  if (!bleState) return;   // Bluetooth didn't start
  if (bleCmdReady) { bleCmdReady = false; doCommand(blePendingCmd); }
  if (bleCfgReady) {
    bleCfgReady = false;
    xSemaphoreTake(cfgLock, portMAX_DELAY);
    String json = blePendingCfg;
    xSemaphoreGive(cfgLock);
    String err;
    bool restart = applyConfig(json, err);
    cfgSeq++;
    if (err.length()) cfgResult = "error: " + err;
    else { saveConfig(json); cfgResult = restart ? "restart" : "ok"; }
    bleState.setValue(bleStateJson());
    if (restart && !err.length()) { delay(800); ESP.restart(); }
  }
  static uint32_t lastState = 0;
  if (millis() - lastState > 200) { lastState = millis(); bleState.setValue(bleStateJson()); }
}
#endif

void setupRoutes() {
  server.on("/", HTTP_GET, []() {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", (const char *)CONTROL_PAGE_GZ, CONTROL_PAGE_GZ_LEN);
  });
  server.on("/api/state", HTTP_GET, []() { sendJson(stateJson(), 200); });
  server.on("/api/config", HTTP_GET, []() {
    xSemaphoreTake(cfgLock, portMAX_DELAY);
    String s = configJson.length() ? configJson : String("{}");
    xSemaphoreGive(cfgLock);
    sendJson(s, 200);
  });
  server.on("/api/config", HTTP_POST, []() {
    String body = server.arg("plain");
    String err;
    bool restart = applyConfig(body, err);
    if (err.length()) { sendJson("{\"error\":\"" + err + "\"}", 400); return; }
    saveConfig(body);
    sendJson(restart ? "{\"ok\":true,\"restart\":true}" : "{\"ok\":true}", 200);
    if (restart) { delay(300); ESP.restart(); }
  });
  // Saved races: the page keeps the whole list (name, distance, 25 splits) in one file.
  server.on("/api/races", HTTP_GET, []() {
    File f = LittleFS.open(RACES_PATH, "r");
    if (!f) { sendJson("[]", 200); return; }
    server.streamFile(f, "application/json");
    f.close();
  });
  server.on("/api/races", HTTP_POST, []() {
    String body = server.arg("plain");
    if (body.length() > 48000) { sendJson("{\"error\":\"too many races\"}", 400); return; }
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc.is<JsonArray>()) { sendJson("{\"error\":\"bad race list\"}", 400); return; }
    File f = LittleFS.open(RACES_PATH, "w");
    if (!f) { sendJson("{\"error\":\"storage full\"}", 500); return; }
    f.print(body);
    f.close();
    sendJson("{\"ok\":true}", 200);
  });
  server.on("/api/start", HTTP_POST, []() { doCommand("start"); sendJson(stateJson(), 200); });
  server.on("/api/pause", HTTP_POST, []() { doCommand("pause"); sendJson(stateJson(), 200); });
  server.on("/api/reset", HTTP_POST, []() { doCommand("reset"); sendJson(stateJson(), 200); });
  server.on("/api/test", HTTP_POST, []() { doCommand("test"); sendJson(stateJson(), 200); });
  server.on("/api/party", HTTP_POST, []() { doCommand("party"); sendJson(stateJson(), 200); });
  server.on("/api/music", HTTP_POST, []() { doCommand("music"); sendJson(stateJson(), 200); });
  // Captive portal: any other address goes to the control page.
  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });
}

// ---------------- Wokwi simulator demo ----------------
// Build with WOKWI_DEMO defined to run in the Wokwi online simulator: shorter
// strips, a preset 2-lane workout, and the clock starts by itself.
#ifdef WOKWI_DEMO
const char *DEMO_CONFIG = "{\"board\":\"chip\",\"lightLen\":2,\"brightness\":160,\"ledsPerLane\":100,\"colorOrder\":\"GRB\",\"lanes\":[{\"name\":\"State\",\"reps\":10,\"dist\":100,\"interval\":100,\"hold\":70,\"swimmers\":4,\"spacing\":5,\"delay\":0,\"overrides\":{\"2\":75},\"splits\":{}},{\"name\":\"Race 500\",\"reps\":1,\"dist\":500,\"interval\":480,\"hold\":330,\"swimmers\":2,\"spacing\":10,\"delay\":0,\"mode\":\"race\",\"overrides\":{},\"splits\":{\"0\":[14.1,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.6,15.6,15.6,15.6,15.6,15.5,15.3,15.2,14.9]}}]}";

void demoReport() {
  static int lastSec = -999;
  float t = clockNow();
  int sec = (int)floorf(t);
  if (sec == lastSec) return;
  lastSec = sec;
  Serial.printf("clock %s%d:%02d", t < 0 ? "-" : "", abs(sec) / 60, abs(sec) % 60);
  for (int i = 0; i < numLanes; i++) {
    SwimState s = swimmerState(lanes[i], 0, t);
    const char *ph = s.phase == SWIM ? "swim" : s.phase == REST ? "rest" : s.phase == READY ? "ready" : "done";
    if (s.phase == SWIM) Serial.printf(" | lane %d S1 %s at %.1f yd %s", i + 1, ph, s.x, s.dir > 0 ? "out" : "back");
    else Serial.printf(" | lane %d S1 %s", i + 1, ph);
  }
  Serial.println();
}
#endif

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  cfgLock = xSemaphoreCreateMutex();
  LittleFS.begin(true);  // formats on first boot
  loadConfig();
  tBase = leadIn();
#ifdef WOKWI_DEMO
  { String err; applyConfig(DEMO_CONFIG, err); }
#endif

  // Bluetooth first, while the most memory is free.
#ifdef USE_BLE
  setupBle();
#endif
#ifdef WOKWI_DEMO
  WiFi.mode(WIFI_STA);
  WiFi.begin("Wokwi-GUEST", "", 6);  // the simulator's built-in network
#else
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
#endif
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  dns.start(53, "*", WiFi.softAPIP());
  setupRoutes();
  server.begin();

  // Only the lanes in use get LED data, and LED memory.
  for (int i = 0; i < MAX_LANES; i++) {
    regLeds[i] = nLeds(i);
    if (i < numLanes) {
      leds[i] = (CRGB *)calloc(regLeds[i], sizeof(CRGB));
      if (!leds[i]) { Serial.printf("No memory for lane %d LEDs\n", i + 1); numLanes = i; break; }
    }
  }
  if (board == BOARD_GLEDOPTO) {
    pinMode(GL_RELAY, OUTPUT);
    digitalWrite(GL_RELAY, relayHigh ? HIGH : LOW);   // power on to the strips
  } else for (int i = numLanes; i < MAX_LANES; i++) {
    // unused lanes' pins are held low so the level shifter's inputs don't float
    pinMode(LANE_PINS[i], OUTPUT); digitalWrite(LANE_PINS[i], LOW);
  }
  for (int i = 0; i < numLanes; i++) {
    int pin = board == BOARD_GLEDOPTO ? GL_PINS[i] : LANE_PINS[i];
    if (!ledOutAdd(i, pin, regLeds[i], numLanes)) { Serial.printf("Lane %d: no LED output\n", i + 1); numLanes = i; break; }
  }
  ledOuts = numLanes;
  regLanes = numLanes;
  regBoard = board;
  ledShow();
  Serial.printf("Free memory: %u bytes (largest block %u)\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  Serial.printf("Pace lights ready. Wi-Fi: %s  Page: http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
#ifdef WOKWI_DEMO
  Serial.println("Wokwi demo: lane 1 = 10x100 @1:40 hold 1:10, 4 swimmers 5s apart (swimmer 3 holds 1:15). Lane 2 = 500 race splits, goal 5:10.");
  msBase = millis(); running = true;
#endif
}

uint32_t lastFrame = 0;

void loop() {
  dns.processNextRequest();
  server.handleClient();
#ifdef USE_BLE
  bleLoop();
#endif
  if (millis() - lastFrame < 20) return;  // about 50 frames a second
  lastFrame = millis();
  static uint32_t lastPartyMs = 0;
  if (millis() < testUntil) {
    drawTest();
  } else if (fun == 2) {
    musicFrame(lastPartyMs ? (millis() - lastPartyMs) / 1000.0f : 0.02f);
    lastPartyMs = millis();
  } else if (fun == 1) {
    partyLightsFrame();
  } else if (trackOn) {
    float t = clockNow();
    if (running && t > trackEnd(trk) + 1.5f) { tBase = t; running = false; }   // run over: stop the clock
    drawTrack(t);
  } else {
    float t = clockNow();
    for (int i = 0; i < numLanes && i < regLanes; i++) drawLane(i, t);
  }
  ledShow();
#ifdef WOKWI_DEMO
  demoReport();
#endif
}
