#pragma once
#include <stdint.h>

// ANDROID FORK: the Park's fishing game, pure logic (no hardware, no drawing).
//
// Ported from johanvanhelden/TamaPoke's fishing.h (MIT; written by Johan in
// commit 94ebabd, 2026-11-28; see CREDITS.md). Their rules are kept: cast, wait a random
// time, tap when the float dips; the faster the reaction, the bigger the fish.
// Added here: a TIER (forkTrainTier(), by the creature's level) that narrows
// the windows, as every training game does on this fork (android/README.md
// § "Training by level"). Tier 0 is their game exactly.
//
// All times are ms. The caller steps the clock and passes taps; the judgement
// never depends on the frame rate (the excess of a step carries over).

#define FISH_CASTS 5
#define FISH_WAIT_MIN_MS 1500
#define FISH_WAIT_MAX_MS 4000
#define FISH_RESULT_MS 1400         // how long a result is shown
#define FISH_TIERS 4

// The windows by tier: after FISH_REACT the fish is gone; a reaction up to
// FISH_RARE is a rare fish, up to FISH_MEDIUM a medium one, else small.
static const uint16_t FISH_REACT_MS[FISH_TIERS]  = { 1000, 900, 800, 700 };
static const uint16_t FISH_RARE_MS[FISH_TIERS]   = { 380, 350, 320, 300 };
static const uint16_t FISH_MEDIUM_MS[FISH_TIERS] = { 650, 600, 550, 500 };

enum : uint8_t { FISH_IDLE = 0, FISH_WAIT, FISH_BITE, FISH_RESULT, FISH_DONE };
enum : uint8_t {
  FISHRES_NONE = 0, FISHRES_EARLY, FISHRES_AWAY, FISHRES_SMALL, FISHRES_MEDIUM, FISHRES_RARE
};

struct FishState {
  uint32_t rng = 0;
  uint32_t phaseMs = 0;     // time spent in the current phase
  uint32_t waitMs = 0;      // chosen wait before the bite
  uint16_t reactMs = 0;     // reaction time of the last hook
  uint16_t score = 0;
  uint8_t phase = FISH_IDLE;
  uint8_t casts = 0;        // casts used so far
  uint8_t result = FISHRES_NONE;   // FISHRES_* of the last cast
  uint8_t tier = 0;
  uint8_t rares = 0;        // rare fish landed this round
  uint8_t caught = 0;       // fish of any size landed this round
};

inline uint8_t fishTier(uint8_t t) { return t < FISH_TIERS ? t : (uint8_t)(FISH_TIERS - 1); }

inline uint32_t fishRand(FishState &s) {
  uint32_t x = s.rng ? s.rng : 0x9E3779B9u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  s.rng = x;
  return x;
}

inline void fishInit(FishState &s, uint32_t seed, uint8_t tier = 0) {
  s = FishState();
  s.rng = seed ? seed : 0x7654321u;
  s.tier = fishTier(tier);
}

inline uint8_t fishResultForReaction(uint32_t reactMs, uint8_t tier = 0) {
  tier = fishTier(tier);
  if (reactMs <= FISH_RARE_MS[tier]) return FISHRES_RARE;
  if (reactMs <= FISH_MEDIUM_MS[tier]) return FISHRES_MEDIUM;
  return FISHRES_SMALL;
}

inline uint8_t fishPoints(uint8_t result) {
  switch (result) {
    case FISHRES_RARE: return 4;
    case FISHRES_MEDIUM: return 2;
    case FISHRES_SMALL: return 1;
    default: return 0;
  }
}

inline void fishEnterResult(FishState &s, uint8_t result) {
  s.phase = FISH_RESULT;
  s.result = result;
  s.phaseMs = 0;
  s.score += fishPoints(result);
  if (fishPoints(result)) s.caught++;
  if (result == FISHRES_RARE) s.rares++;
}

inline bool fishCast(FishState &s) {
  if (s.phase != FISH_IDLE || s.casts >= FISH_CASTS) return false;
  s.casts++;
  s.phase = FISH_WAIT;
  s.phaseMs = 0;
  s.result = FISHRES_NONE;
  s.waitMs = FISH_WAIT_MIN_MS + fishRand(s) % (FISH_WAIT_MAX_MS - FISH_WAIT_MIN_MS + 1);
  return true;
}

// A tap: casts when idle, ruins the cast when too early, hooks the fish on a
// bite. A tap while a result shows does nothing.
inline void fishTap(FishState &s) {
  if (s.phase == FISH_IDLE) fishCast(s);
  else if (s.phase == FISH_WAIT) fishEnterResult(s, FISHRES_EARLY);
  else if (s.phase == FISH_BITE) {
    s.reactMs = (uint16_t)(s.phaseMs > 0xFFFFu ? 0xFFFFu : s.phaseMs);
    fishEnterResult(s, fishResultForReaction(s.phaseMs, s.tier));
  }
}

// Advances time. Returns true when the bite starts during this step (play the
// cue). The excess over the wait carries into the bite phase so the reaction
// time stays exact even with coarse frame steps.
inline bool fishStep(FishState &s, uint32_t dtMs) {
  bool bite = false;
  s.phaseMs += dtMs;
  if (s.phase == FISH_WAIT && s.phaseMs >= s.waitMs) {
    s.phaseMs -= s.waitMs;
    s.phase = FISH_BITE;
    bite = true;
  }
  if (s.phase == FISH_BITE && s.phaseMs >= FISH_REACT_MS[s.tier]) fishEnterResult(s, FISHRES_AWAY);
  if (s.phase == FISH_RESULT && s.phaseMs >= FISH_RESULT_MS) {
    s.phase = s.casts >= FISH_CASTS ? FISH_DONE : FISH_IDLE;
    s.phaseMs = 0;
  }
  return bite;
}
