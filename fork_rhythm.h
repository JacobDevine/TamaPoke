#pragma once
#include <stdint.h>

// ANDROID FORK: the Park's rhythm game, pure logic (no hardware, no drawing).
//
// Ported from johanvanhelden/TamaPoke's rhythm.h (MIT; written by Johan in
// commit ad1640d, 2026-11-28; see CREDITS.md). Their rules are kept: notes
// fall down three lanes toward a hit line, a tap in a lane is judged against
// the nearest pending note of that lane, PERFECT or GOOD, and a combo
// multiplies the score (x1, x2 from 10, x3 from 25).
//
// Changed here:
//  - The notes come from a real tune (rhythmInitFromTune()): each falls on a
//    note of the jukebox melody that plays during the round, and its lane is
//    the note's pitch (low, middle, high). Their seeded pattern
//    (rhythmInitRandom()) stays for when there is no tune.
//  - A TIER (forkTrainTier(), by the creature's level) narrows the timing
//    windows and spaces the notes closer, as every training game does on this
//    fork. Tier 0 keeps their windows.
//
// All times are ms since the round started (0 = the tune's first note). The
// caller passes the time of the touch itself, so the judgement does not
// depend on the frame rate.

#define RHY_LANES 3
#define RHY_MAX_NOTES 64
#define RHY_LEADIN_MS 2000       // the first note is due no sooner: it must fall from the top
#define RHY_ROUND_MS 30000
#define RHY_LAST_NOTE_MS 28000   // no note is due later than this
#define RHY_FALL_MS 1500         // time a note needs from the top to the hit line
#define RHY_TAIL_MS 700          // time after the last note before the round ends
#define RHY_TIERS 4

static const uint8_t RHY_PERFECT_MS[RHY_TIERS] = { 90, 80, 70, 60 };
static const uint8_t RHY_GOOD_MS[RHY_TIERS]    = { 170, 150, 135, 120 };
// The closest two notes may be, so the lanes never turn into a drum roll.
// The park's tunes move on a grid of about 235-250 ms, so these pick every
// third note of it at tier 0, every other at 1 and 2, and at tier 3 the
// 250 ms grid whole (a 235 ms one still every other).
static const uint16_t RHY_GAP_MS[RHY_TIERS]    = { 700, 460, 330, 240 };

enum : uint8_t { RHY_PENDING = 0, RHY_PERFECT, RHY_GOOD, RHY_MISS };
enum : uint8_t { RHY_NONE = 0, RHY_J_PERFECT, RHY_J_GOOD, RHY_J_MISS };

struct RhyNote {
  uint32_t dueMs;
  uint8_t lane;
  uint8_t state;   // RHY_*
};

struct RhythmState {
  uint32_t rng = 0;
  uint8_t tier = 0;
  uint8_t count = 0;
  RhyNote notes[RHY_MAX_NOTES] = {};
  uint16_t score = 0;
  uint16_t combo = 0, bestCombo = 0;
  uint8_t perfects = 0, goods = 0, misses = 0;
  uint32_t endMs = 0;
  bool done = false;
  uint8_t lastJudge = RHY_NONE;   // RHY_J_* of the most recent judgement
  uint8_t lastLane = 0;
  uint32_t lastJudgeMs = 0;
};

inline uint8_t rhythmTier(uint8_t t) { return t < RHY_TIERS ? t : (uint8_t)(RHY_TIERS - 1); }

inline uint32_t rhythmRand(RhythmState &s) {
  uint32_t x = s.rng ? s.rng : 0x9E3779B9u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  s.rng = x;
  return x;
}

// Score multiplier for the current combo: x1, x2 from 10, x3 from 25.
inline uint8_t rhythmMultiplier(uint16_t combo) {
  return (uint8_t)(1 + (combo >= 10) + (combo >= 25));
}

// A note at `due` in `lane`, unless it is too close to the last one. Never the
// same lane three times running: the third moves over one.
inline void rhythmPush(RhythmState &s, uint32_t due, uint8_t lane) {
  if (s.count >= RHY_MAX_NOTES || lane >= RHY_LANES) return;
  if (s.count) {
    const RhyNote &p = s.notes[s.count - 1];
    if (due < p.dueMs + RHY_GAP_MS[s.tier]) return;
    if (s.count >= 2 && p.lane == lane && s.notes[s.count - 2].lane == lane)
      lane = (uint8_t)((lane + 1 + rhythmRand(s) % (RHY_LANES - 1)) % RHY_LANES);
  }
  s.notes[s.count].dueMs = due;
  s.notes[s.count].lane = lane;
  s.notes[s.count].state = RHY_PENDING;
  s.count++;
}

inline void rhythmFinishInit(RhythmState &s) {
  const uint32_t end = s.count ? s.notes[s.count - 1].dueMs + RHY_TAIL_MS : RHY_LEADIN_MS + RHY_TAIL_MS;
  s.endMs = end > RHY_ROUND_MS ? RHY_ROUND_MS : end;
}

// Their seeded pattern: an eighth-note grid at 100-130 bpm, stronger beats
// likelier, one note at a time.
inline void rhythmInitRandom(RhythmState &s, uint32_t seed, uint8_t tier = 0) {
  s = RhythmState();
  s.rng = seed ? seed : 0x5EED1u;
  s.tier = rhythmTier(tier);
  const uint16_t bpm = (uint16_t)(100 + 10 * (rhythmRand(s) % 4));
  const uint16_t stepMs = (uint16_t)(60000u / bpm / 2);
  for (int step = 0; s.count < RHY_MAX_NOTES; step++) {
    const uint32_t due = RHY_LEADIN_MS + (uint32_t)step * stepMs;
    if (due > RHY_LAST_NOTE_MS) break;
    const uint32_t chance = (step % 2 == 0) ? 70 : 28;
    if (rhythmRand(s) % 100 >= chance) continue;
    rhythmPush(s, due, (uint8_t)(rhythmRand(s) % RHY_LANES));
  }
  rhythmFinishInit(s);
}

// The notes of a tune: `freq` and `ms` are its melody, one entry per note
// (freq 0 = a rest), restarting at `loop` if it ends before the round does. Each note that
// starts a sound is a candidate; its lane is its pitch among the tune's own
// notes -- low, middle or high by RANK, since the frequency register is not
// linear in pitch and a melody would bunch into one lane by value. `stride`
// is the size of one entry, so a caller can pass two fields of an array of
// structs.
#define RHY_PITCHES 48
inline uint16_t rhythmField(const uint16_t *p, uint32_t i, uint16_t stride) {
  return *(const uint16_t *)((const uint8_t *)p + i * stride);
}
inline void rhythmInitFromTune(RhythmState &s, uint32_t seed, uint8_t tier,
                               const uint16_t *freq, const uint16_t *ms, uint16_t n, uint16_t loop, uint16_t stride) {
  s = RhythmState();
  s.rng = seed ? seed : 0x5EED1u;
  s.tier = rhythmTier(tier);
  // the distinct pitches, sorted
  uint16_t pitch[RHY_PITCHES];
  uint8_t np = 0;
  uint32_t len = 0;
  for (uint16_t i = 0; i < n; i++) {
    const uint16_t f = rhythmField(freq, i, stride);
    len += rhythmField(ms, i, stride);
    if (!f) continue;
    uint8_t j = 0;
    while (j < np && pitch[j] < f) j++;
    if (j < np && pitch[j] == f) continue;
    if (np == RHY_PITCHES) continue;   // past the table: such a note takes the nearest lane below
    for (uint8_t k = np; k > j; k--) pitch[k] = pitch[k - 1];
    pitch[j] = f;
    np++;
  }
  if (!n || !len || !np) { rhythmInitRandom(s, seed, tier); return; }
  if (loop >= n) loop = 0;
  uint32_t t = 0;
  for (uint32_t k = 0; t <= RHY_LAST_NOTE_MS && s.count < RHY_MAX_NOTES; k++) {
    // the first pass whole, then from `loop` round again, as the tune plays
    const uint16_t i = (uint16_t)(k < n ? k : loop + (k - n) % (n - loop));
    const uint16_t f = rhythmField(freq, i, stride);
    if (f && t >= RHY_LEADIN_MS) {
      uint8_t r = 0;
      while (r + 1 < np && pitch[r + 1] <= f) r++;
      rhythmPush(s, t, (uint8_t)((uint32_t)r * RHY_LANES / np));
    }
    t += rhythmField(ms, i, stride);
  }
  // A tune too sparse to fill a round still has to be a game.
  if (s.count < 8) { rhythmInitRandom(s, seed, tier); return; }
  rhythmFinishInit(s);
}

inline uint32_t rhythmAbsDiff(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

// Judges a tap in `lane` at time tMs: the pending note of that lane closest to
// its due time within the good window is hit. RHY_NONE for a stray tap.
inline uint8_t rhythmTap(RhythmState &s, uint8_t lane, uint32_t tMs) {
  if (s.done || lane >= RHY_LANES) return RHY_NONE;
  int best = -1;
  uint32_t bestDiff = (uint32_t)RHY_GOOD_MS[s.tier] + 1;
  for (uint8_t i = 0; i < s.count; i++) {
    if (s.notes[i].state != RHY_PENDING || s.notes[i].lane != lane) continue;
    const uint32_t diff = rhythmAbsDiff(tMs, s.notes[i].dueMs);
    if (diff < bestDiff) {
      bestDiff = diff;
      best = i;
    }
  }
  if (best < 0) return RHY_NONE;
  const bool perfect = bestDiff <= RHY_PERFECT_MS[s.tier];
  s.notes[best].state = perfect ? RHY_PERFECT : RHY_GOOD;
  s.score = (uint16_t)(s.score + (perfect ? 2 : 1) * rhythmMultiplier(s.combo));
  s.combo++;
  if (s.combo > s.bestCombo) s.bestCombo = s.combo;
  if (perfect) s.perfects++;
  else s.goods++;
  s.lastJudge = perfect ? RHY_J_PERFECT : RHY_J_GOOD;
  s.lastLane = lane;
  s.lastJudgeMs = tMs;
  return s.lastJudge;
}

// Marks notes whose good window has passed as missed; ends the round. Returns
// the number of new misses.
inline uint8_t rhythmStep(RhythmState &s, uint32_t nowMs) {
  uint8_t newMisses = 0;
  for (uint8_t i = 0; i < s.count; i++) {
    if (s.notes[i].state == RHY_PENDING && nowMs > s.notes[i].dueMs + RHY_GOOD_MS[s.tier]) {
      s.notes[i].state = RHY_MISS;
      s.combo = 0;
      if (s.misses < 255) s.misses++;
      newMisses++;
      s.lastJudge = RHY_J_MISS;
      s.lastLane = s.notes[i].lane;
      s.lastJudgeMs = nowMs;
    }
  }
  if (nowMs >= s.endMs) s.done = true;
  return newMisses;
}
