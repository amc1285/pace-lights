// Pace logic shared by the firmware and the host test. No Arduino code here.
// It matches the Lane Pacer Simulator / control page exactly.
#pragma once
#include <math.h>
#include <stdint.h>

#define MAX_SWIMMERS 10
#define MAX_SPLITS 80            // 25s per repeat (2000 yd max)
#define MAX_REP_HOLDS 20         // pace by repeat: one hold per repeat, then it cycles

static const float POOL_YD = 25.0f;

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
  return l.nSplits[k] > 0 && l.nSplits[k] * 25 == l.dist;
}

// Hold time for swimmer k on repeat r (0-based). Order: race splits, then
// pace by repeat, then the swimmer's own hold, then the lane hold.
inline float swimmerHold(const Lane &l, int k, int r) {
  if (hasSplits(l, k)) {
    float s = 0;
    for (int j = 0; j < l.nSplits[k]; j++) s += l.splits[k][j];
    return s;
  }
  if (l.nRepHolds > 0) return l.repHolds[(r < 0 ? 0 : r) % l.nRepHolds];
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
    s.phase = SWIM;
    posFor(D, s.x, s.dir);
    return s;
  }
  if (l.reps >= 0 && r + 1 >= l.reps) { s.phase = DONE; posFor((float)l.reps * l.dist, s.end, dirTmp); return s; }
  s.phase = REST;
  s.wait = (r + 1) * l.interval - te;
  posFor((float)(r + 1) * l.dist, s.end, dirTmp);
  return s;
}

