// Pace logic shared by the firmware and the host test. No Arduino code here.
// It matches the Lane Pacer Simulator / control page exactly.
#pragma once
#include <math.h>
#include <stdint.h>

#define MAX_SWIMMERS 10
#define MAX_SPLITS 80            // 25s per repeat (2000 yd max)
#define MAX_REP_HOLDS 20         // pace by repeat: one hold per repeat, then it cycles
#define MAX_SW_REP 8             // pace by repeat: each swimmer's own list (broken 200 IM = 4)

static const float POOL_YD = 25.0f;

// Which pacing a lane runs (picked on the lane card).
enum LaneMode : uint8_t { MODE_PACE = 0, MODE_REPEAT = 1, MODE_RACE = 2, MODE_UW = 3 };

struct Lane {
  int reps;          // -1 = keeps going
  int dist;          // yards per repeat
  float interval;    // seconds, swim + rest
  float hold;        // seconds per repeat
  float spacing;     // seconds between swimmer starts
  float delay;       // seconds after 0:00 before swimmer 1 goes
  uint8_t swimmers;
  bool reverse;      // strip data input is at the far wall
  float overrides[MAX_SWIMMERS];          // 0 = use lane hold
  uint8_t nSplits[MAX_SWIMMERS];          // 0 = no race splits
  float splits[MAX_SWIMMERS][MAX_SPLITS];
  // Pace by repeat (broken 200 IM, descend sets): repeat 1 holds repHolds[0],
  // repeat 2 holds repHolds[1], ... then the list starts over. 0 entries = off.
  uint8_t nRepHolds;
  float repHolds[MAX_REP_HOLDS];
  // Each swimmer's own pace-by-repeat list (0 entries = use the lane list).
  uint8_t nSwRep[MAX_SWIMMERS];
  float swRep[MAX_SWIMMERS][MAX_SW_REP];
  // Underwater kick: the light leaves the push-off wall at uwSpeed yd/s, runs
  // uwYd yards (up to 15) and goes dark at the breakout until the next send-off.
  // uwYd 0 = off. When on, it replaces the swim pace for everyone in the lane.
  float uwYd;
  float uwSpeed;
  uint8_t mode;      // LaneMode: only that mode's settings are used
};

enum Phase { READY, SWIM, REST, DONE };
struct SwimState {
  Phase phase;
  float x;      // yards from start wall
  int dir;      // +1 away from start wall, -1 toward it
  float wait;   // seconds until next send-off (READY/REST)
  float end;    // wall position while waiting
};

inline void posFor(float D, float &x, int &dir) {
  int seg = (int)floorf(D / POOL_YD + 1e-6f);
  float p = D - seg * POOL_YD;
  bool out = (seg % 2) == 0;
  x = out ? p : POOL_YD - p;
  dir = out ? 1 : -1;
}

inline bool hasSplits(const Lane &l, int k) {
  return l.mode == MODE_RACE && l.nSplits[k] > 0 && l.nSplits[k] * 25 == l.dist;
}

// Hold time for swimmer k on repeat r (0-based), by the lane's mode. A swimmer
// with no race splits, or a lane with no repeat times, falls back to the
// swimmer's own hold, then the lane hold.
inline bool uwOn(const Lane &l) { return l.mode == MODE_UW && l.uwYd > 0 && l.uwSpeed > 0; }

inline float swimmerHold(const Lane &l, int k, int r) {
  if (uwOn(l)) return l.uwYd / l.uwSpeed;
  if (hasSplits(l, k)) {
    float s = 0;
    for (int j = 0; j < l.nSplits[k]; j++) s += l.splits[k][j];
    return s;
  }
  if (l.mode == MODE_REPEAT && l.nSwRep[k] > 0) return l.swRep[k][(r < 0 ? 0 : r) % l.nSwRep[k]];
  if (l.mode == MODE_REPEAT && l.nRepHolds > 0) return l.repHolds[(r < 0 ? 0 : r) % l.nRepHolds];
  return l.overrides[k] > 0 ? l.overrides[k] : l.hold;
}

inline SwimState swimmerState(const Lane &l, int k, float t) {
  SwimState s{READY, 0, 1, 0, 0};
  float te = t - l.delay - k * l.spacing;
  int dirTmp;
  if (te < 0) { s.phase = READY; s.wait = -te; s.end = 0; return s; }
  int r = (int)floorf(te / l.interval);
  if (l.reps >= 0 && r >= l.reps) { s.phase = DONE; posFor((float)l.reps * l.dist, s.end, dirTmp); return s; }
  float hold = swimmerHold(l, k, r);
  float e = te - r * l.interval;
  if (e < hold) {
    s.phase = SWIM;
    if (uwOn(l)) {          // underwater: out from the wall this repeat leaves from
      float x0; int d0;
      posFor((float)r * l.dist, x0, d0);
      float u = e * l.uwSpeed;
      if (u > l.uwYd) u = l.uwYd;
      s.x = x0 + d0 * u; s.dir = d0;
      return s;
    }
    float D;
    if (hasSplits(l, k)) {
      float c = 0; int j = 0;
      while (j < l.nSplits[k] - 1 && e >= c + l.splits[k][j]) { c += l.splits[k][j]; j++; }
      float f = (e - c) / l.splits[k][j];
      if (f > 1) f = 1;
      D = (float)r * l.dist + j * POOL_YD + f * POOL_YD;
    } else {
      D = (float)r * l.dist + (e / hold) * l.dist;
    }
    posFor(D, s.x, s.dir);
    return s;
  }
  if (l.reps >= 0 && r + 1 >= l.reps) { s.phase = DONE; posFor((float)l.reps * l.dist, s.end, dirTmp); return s; }
  s.phase = REST;
  s.wait = (r + 1) * l.interval - te;
  posFor((float)(r + 1) * l.dist, s.end, dirTmp);
  return s;
}


// ---------------- strip layout ----------------
// Where each LED sits in the pool, in yards from the start wall.
// pitch: yards between LEDs. perReel: LEDs per reel (0 = one unbroken strip).
// gap: extra dark yards at each reel-to-reel join. far: the strip's LAST LED is
// against the wall opposite the data input (else the FIRST LED is at the input wall).
// LEDs that land outside 0..25 yd (up a wall, on the deck) stay dark.
struct StripGeo { int n; float pitch; int perReel; float gap; bool far; };

// Pool floor: a sloped bottom is longer than the 25 yd of water above it, so a
// strip lying on the floor drifts behind true yards toward the deep end. The
// profile maps between yards (horizontal, from the start wall) and distance
// along the floor. No profile = flat floor.
struct PoolFloor { int n = 0; float x[16]; float f[16]; float len = POOL_YD; };
inline PoolFloor &poolFloor() { static PoolFloor p; return p; }
// xFt: feet from the start wall, dFt: depth in feet, in order. n < 2 clears it.
inline void setPoolFloor(const float *xFt, const float *dFt, int n) {
  PoolFloor &p = poolFloor();
  p.n = 0; p.len = POOL_YD;
  if (n < 2) return;
  float px[18], pd[18]; int m = 0;
  if (xFt[0] > 0) { px[m] = 0; pd[m++] = dFt[0]; }
  for (int i = 0; i < n && m < 16; i++) {
    float x = xFt[i] < 0 ? 0 : (xFt[i] > 75 ? 75 : xFt[i]);
    if (m && x <= px[m - 1]) continue;
    px[m] = x; pd[m++] = dFt[i];
  }
  if (px[m - 1] < 75 && m < 16) { px[m] = 75; pd[m] = pd[m - 1]; m++; }
  if (m < 2 || px[m - 1] < 75) return;
  float f = 0;
  for (int i = 0; i < m; i++) {
    if (i) f += sqrtf((px[i] - px[i - 1]) * (px[i] - px[i - 1]) + (pd[i] - pd[i - 1]) * (pd[i] - pd[i - 1])) / 3.0f;
    p.x[i] = px[i] / 3.0f; p.f[i] = f;
  }
  p.n = m; p.len = f;
}
inline float floorFromYd(float y) {
  const PoolFloor &p = poolFloor();
  if (p.n < 2 || y <= 0) return y;
  if (y >= POOL_YD) return p.len + (y - POOL_YD);
  for (int i = 0; i + 1 < p.n; i++)
    if (y <= p.x[i + 1]) return p.f[i] + (y - p.x[i]) / (p.x[i + 1] - p.x[i]) * (p.f[i + 1] - p.f[i]);
  return p.len;
}
inline float ydFromFloor(float s) {
  const PoolFloor &p = poolFloor();
  if (p.n < 2 || s <= 0) return s;
  if (s >= p.len) return POOL_YD + (s - p.len);
  for (int i = 0; i + 1 < p.n; i++)
    if (s <= p.f[i + 1]) return p.x[i] + (s - p.f[i]) / (p.f[i + 1] - p.f[i]) * (p.x[i + 1] - p.x[i]);
  return POOL_YD;
}

inline float geoU(const StripGeo &g, int q) {
  return q * g.pitch + (g.perReel > 0 ? (float)(q / g.perReel) * g.gap : 0.0f);
}
inline float geoLen(const StripGeo &g) { return geoU(g, g.n - 1); }
// Data input at the start wall unless reverse.
inline float ledYd(const StripGeo &g, bool reverse, int q) {
  float u = geoU(g, q), L = geoLen(g), F = poolFloor().len;
  float s = !reverse ? (g.far ? F - (L - u) : u) : (g.far ? L - u : F - u);   // along the floor
  return ydFromFloor(s);
}
inline float uForYd(const StripGeo &g, bool reverse, float y) {
  float L = geoLen(g), F = poolFloor().len, s = floorFromYd(y);
  if (!reverse) return g.far ? s - F + L : s;
  return g.far ? L - s : F - s;
}
// Approximate (fractional) LED index at distance u along the strip.
inline float qApprox(const StripGeo &g, float u) {
  if (u <= 0) return 0;
  if (g.perReel > 0) {
    float span = g.perReel * g.pitch + g.gap;
    int k = (int)floorf(u / span);
    float w = u - k * span, maxw = (g.perReel - 1) * g.pitch;
    if (w > maxw) w = maxw;
    return k * g.perReel + w / g.pitch;
  }
  return u / g.pitch;
}

// ---------------- track ----------------
// Track mode lays lane 1's strip along a track or runway. Distances are meters
// from the strip's start end (the end the athlete runs from). The clock counts
// down from -countdown; 0 is "go".
enum TrackMode : uint8_t { TR_BLOCKS = 0, TR_FLY = 1, TR_JUMP = 2 };
#define MAX_JUMP_MARKS 40

struct Track {
  uint8_t mode;
  float countdown;   // seconds of countdown before go
  float lightLen;    // meters
  // Block start: bDist meters in bTime seconds from blocks, speeding up like a
  // sprinter (bTau seconds; 0 = even pace). The light leaves bReact s after go.
  float bDist, bTime, bTau, bReact;
  // Flying start: the athlete runs fRunIn meters (no lights) in fDelay seconds,
  // then the light leaves the strip start and runs fDist meters in fTime seconds.
  float fRunIn, fDelay, fDist, fTime;
  // Jump approach: one athlete's foot strikes. markX = meters from the board
  // (negative = before it, 0 = takeoff, positive = hop / step landings),
  // markT = seconds after go. Each mark lights jLead s before the foot lands.
  float jBoard;      // meters from the strip start to the board
  float jLead;
  uint8_t nMarks;
  float markX[MAX_JUMP_MARKS];
  float markT[MAX_JUMP_MARKS];
};

// Meters covered tt seconds into a run of D meters in T seconds. tau > 0 speeds
// up like a sprinter out of the blocks (d = v(t - tau(1 - e^-t/tau))); tau 0 = even pace.
inline float sprintX(float tt, float D, float T, float tau) {
  if (tt <= 0) return 0;
  if (tt >= T) return D;
  if (tau < 0.05f) return D * tt / T;
  float v = D / (T - tau * (1.0f - expf(-T / tau)));
  return v * (tt - tau * (1.0f - expf(-tt / tau)));
}

struct TrackState { Phase phase; float x; };

// Where the moving light's front is, in meters from the strip start.
// READY: before the light leaves (x = 0). SWIM: moving. DONE: finished.
inline TrackState trackState(const Track &k, float t) {
  TrackState s{READY, 0};
  if (k.mode == TR_BLOCKS) {
    float tt = t - k.bReact;
    if (tt < 0) return s;
    if (tt >= k.bTime) { s.phase = DONE; s.x = k.bDist; return s; }
    s.phase = SWIM; s.x = sprintX(tt, k.bDist, k.bTime, k.bTau);
  } else if (k.mode == TR_FLY) {
    float tt = t - k.fDelay;
    if (tt < 0) return s;
    if (tt >= k.fTime) { s.phase = DONE; s.x = k.fDist; return s; }
    s.phase = SWIM; s.x = k.fDist * tt / k.fTime;
  } else {
    if (t < 0) return s;
    float last = k.nMarks ? k.markT[k.nMarks - 1] : 0;
    s.phase = t > last + 0.3f ? DONE : SWIM;
  }
  return s;
}

// Seconds after go when the run is over.
inline float trackEnd(const Track &k) {
  if (k.mode == TR_BLOCKS) return k.bReact + k.bTime;
  if (k.mode == TR_FLY) return k.fDelay + k.fTime;
  return (k.nMarks ? k.markT[k.nMarks - 1] : 0) + 0.3f;
}
