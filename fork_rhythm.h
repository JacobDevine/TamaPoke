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
#define RHY_MAX_NOTES 96   // tier 3 fills a round with ~70; the pay caps at TOWN_GAME_FULL, not by note count
#define RHY_LEADIN_MS 2000       // the first note is due no sooner: it must fall from the top
#define RHY_ROUND_MS 30000
#define RHY_LAST_NOTE_MS 28000   // no note is due later than this
#define RHY_FALL_MS 1500         // time a note needs from the top to the hit line
#define RHY_TAIL_MS 700          // time after the last note before the round ends
#define RHY_TIERS 4

static const uint8_t RHY_PERFECT_MS[RHY_TIERS] = { 90, 80, 70, 60 };
static const uint8_t RHY_GOOD_MS[RHY_TIERS]    = { 170, 150, 135, 120 };
// The closest two notes may be, so the lanes never turn into a drum roll: a
// floor under the beat rules below (RHY_GRID), which do the real spacing on
// the tune's own beat. The park's tunes have eighths of 226-251 ms, so tier 3 may
// take two in a row and the others never.
static const uint16_t RHY_GAP_MS[RHY_TIERS]    = { 700, 400, 400, 200 };

enum : uint8_t { RHY_PENDING = 0, RHY_PERFECT, RHY_GOOD, RHY_MISS };
enum : uint8_t { RHY_NONE = 0, RHY_J_PERFECT, RHY_J_GOOD, RHY_J_MISS };

struct RhyNote {
  uint32_t dueMs;
  uint8_t lane;
  uint8_t state;   // RHY_*
  uint16_t freq = 0;   // the tune's pitch there (Game Boy register), for the hit's blip; 0 = none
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
  // the tune's beat (a quarter note) and one moment on it, for the screen to
  // pulse with; 0 for the seeded pattern, whose beat is its own step
  uint16_t beatMs = 0;
  uint32_t beat0Ms = 0;
  int16_t lastOffsetMs = 0;   // the last hit's tap minus its note: + late, - early
  uint8_t lastNote = 0;       // the note the last hit was on
  int32_t offsetSum = 0;      // every hit's offset (and near miss's), summed, and how many: rhythmLearnCal()
  uint8_t offsetN = 0;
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
  s.notes[s.count].freq = 0;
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
  s.beatMs = (uint16_t)(2 * stepMs);
  s.beat0Ms = RHY_LEADIN_MS;
  for (int step = 0; s.count < RHY_MAX_NOTES; step++) {
    const uint32_t due = RHY_LEADIN_MS + (uint32_t)step * stepMs;
    if (due > RHY_LAST_NOTE_MS) break;
    const uint32_t chance = (step % 2 == 0) ? 70 : 28;
    if (rhythmRand(s) % 100 >= chance) continue;
    rhythmPush(s, due, (uint8_t)(rhythmRand(s) % RHY_LANES));
  }
  rhythmFinishInit(s);
}

// One channel of a tune: note i's frequency register (0 = a rest) and its
// length in ms, `stride` bytes apart, so a caller can pass two fields of an
// array of structs; after the last note it restarts at `loop`, as the player
// does.
struct RhyChannel {
  const uint16_t *freq = nullptr, *ms = nullptr;
  uint16_t n = 0, loop = 0, stride = 2;
};
#define RHY_PITCHES 48
inline uint16_t rhythmField(const uint16_t *p, uint32_t i, uint16_t stride) {
  return *(const uint16_t *)((const uint8_t *)p + i * stride);
}

// The distinct pitches of a channel, sorted; returns how many.
inline uint8_t rhythmPitches(const RhyChannel &c, uint16_t *pitch) {
  uint8_t np = 0;
  for (uint16_t i = 0; i < c.n; i++) {
    const uint16_t f = rhythmField(c.freq, i, c.stride);
    if (!f) continue;
    uint8_t j = 0;
    while (j < np && pitch[j] < f) j++;
    if (j < np && pitch[j] == f) continue;
    if (np == RHY_PITCHES) continue;   // past the table: such a note takes the nearest lane below
    for (uint8_t k = np; k > j; k--) pitch[k] = pitch[k - 1];
    pitch[j] = f;
    np++;
  }
  return np;
}
// A pitch's lane: low, middle or high by its RANK among the channel's own
// pitches, since the frequency register is not linear in pitch and a melody
// would bunch into one lane by value.
inline uint8_t rhythmLaneOf(const uint16_t *pitch, uint8_t np, uint16_t f) {
  uint8_t r = 0;
  while (r + 1 < np && pitch[r + 1] <= f) r++;
  return (uint8_t)((uint32_t)r * RHY_LANES / np);
}

// The tune's eighth note in ms: the note length, between 170 and 330 ms, that
// most lengths of both channels sit within 20 ms of, averaged over those. The
// Game Boy counts tempo in frames, so one tune's eighths come out as, say,
// 234, 235 and 251 ms in turn; their mean is the tune's true eighth.
inline uint32_t rhythmEighth16(const RhyChannel *ch, uint8_t nch) {   // in 1/16 ms
  uint16_t bestE = 0, bestN = 0;
  for (uint16_t e = 170; e <= 330; e++) {
    uint16_t c = 0;
    for (uint8_t k = 0; k < nch; k++)
      for (uint16_t i = 0; i < ch[k].n; i++) {
        const uint16_t d = rhythmField(ch[k].ms, i, ch[k].stride);
        if (d + 20 >= e && d <= e + 20) c++;
      }
    if (c > bestN) { bestN = c; bestE = e; }
  }
  if (!bestN) return 0;
  uint32_t sum = 0, n = 0;
  for (uint8_t k = 0; k < nch; k++)
    for (uint16_t i = 0; i < ch[k].n; i++) {
      const uint16_t d = rhythmField(ch[k].ms, i, ch[k].stride);
      if (d + 20 >= bestE && d <= bestE + 20) { sum += d; n++; }
    }
  return (sum * 16 + n / 2) / n;
}

// Walks a channel as the audio task plays it -- the first pass whole, then from
// `loop` round again -- calling f(timeMs, sixteenth, freq) for each note that
// starts by `limitMs`. The sixteenth is the note's place on the tune's own
// grid, each length rounded to whole sixteenths and summed, so it is exact
// where the time is not: both channels land on the same sixteenth for the
// same moment (parkgame_test checks it).
template <typename F>
inline void rhythmWalk(const RhyChannel &c, uint32_t eighth16, uint32_t limitMs, F f) {
  if (!c.n) return;
  const uint16_t loop = c.loop < c.n ? c.loop : 0;
  uint32_t t = 0, u = 0;
  for (uint32_t k = 0; t <= limitMs; k++) {
    const uint16_t i = (uint16_t)(k < c.n ? k : loop + (k - c.n) % (c.n - loop));
    const uint16_t ms = rhythmField(c.ms, i, c.stride);
    f(t, u, rhythmField(c.freq, i, c.stride));
    if (!ms) break;   // a zero-length tune would never move on
    t += ms;
    u += (ms * 32u + eighth16 / 2) / eighth16;   // ms / (eighth / 2)
  }
}

// How a tier reads the tune, all of it anchored on the tune's BEAT:
//   tier 0  every other beat (half notes), whichever of the two halves the
//           tune fills more
//   tier 1  every beat
//   tier 2  every beat, and an offbeat only as a SYNCOPATION: a note the tune
//           starts between two beats when the beat after it is silent
//   tier 3  as 2, plus an offbeat straight after a beat -- never more than
//           three eighths running (beat, offbeat, beat)
// RHY_GRID is the step a gap is a whole number of (in sixteenths); RHY_GAP_MS
// is a floor in ms on top, so a fast tune cannot turn into a drum roll.
static const uint8_t RHY_GRID[RHY_TIERS] = { 8, 4, 2, 2 };

// The notes of a tune, ON ITS BEAT. Every note is due on a moment where the
// tune's melody (ch 0) or its bass (ch 1) starts a note, so what falls is what
// you hear, and the tier says which of those moments are played (above).
//
// WHERE THE BEAT IS. A sixteenth grid has two candidate phases for the beat
// (u % 4 == 0 or 2), and counting onsets cannot tell them apart -- a melody of
// running eighths starts as many notes on the offbeats. What does tell them
// apart is LENGTH: the long notes of a tune start on its beats, and the short
// ones lead into them. So the phase is whichever has more note-length starting
// on it, both channels summed. The first version picked the phase that gave the
// most notes, and put every note of the Pokemon Center's easy chart on the
// offbeat; the player hears that as "the notes do not match the music".
//
// The lane is the melody's pitch sounding then (low, middle, high), or the
// bass's where the melody rests; the note keeps that pitch for its hit sound.
inline void rhythmInitFromTracks(RhythmState &s, uint32_t seed, uint8_t tier, const RhyChannel *ch, uint8_t nch) {
  s = RhythmState();
  s.rng = seed ? seed : 0x5EED1u;
  s.tier = rhythmTier(tier);
  if (nch > 2) nch = 2;
  uint16_t pitch[2][RHY_PITCHES];
  uint8_t np[2] = { 0, 0 };
  for (uint8_t k = 0; k < nch; k++) np[k] = rhythmPitches(ch[k], pitch[k]);
  const uint32_t e16 = nch ? rhythmEighth16(ch, nch) : 0;
  if (!nch || !np[0] || !e16) { rhythmInitRandom(s, seed, tier); return; }
  // every sixteenth that starts a note in the round: its time, lane and pitch
  static const uint16_t SLOTS = 352;   // 28 s of sixteenths at the slowest eighth rhythmEighth16() allows (170 ms) is 330
  struct Slot { uint32_t t; uint16_t freq; uint8_t lane, from; };   // from: 0 none, 1 melody, 2 bass
  Slot slot[SLOTS];
  for (uint16_t i = 0; i < SLOTS; i++) slot[i] = { 0, 0, 0, 0 };
  uint16_t top = 0;
  uint32_t weight[2] = { 0, 0 };   // note-length starting on each beat phase
  for (uint8_t k = 0; k < nch; k++) {
    if (!np[k]) continue;
    int32_t openU = -1;   // the sounding note's start, to weigh it when it ends
    rhythmWalk(ch[k], e16, RHY_LAST_NOTE_MS, [&](uint32_t t, uint32_t u, uint16_t f) {
      if (openU >= 0 && openU % 2 == 0) weight[(openU / 2) % 2] += u - (uint32_t)openU;
      openU = f ? (int32_t)u : -1;
      if (!f || u >= SLOTS) return;
      if (slot[u].from && slot[u].from <= k + 1) return;   // the melody's lane wins a shared moment
      slot[u] = { t, f, rhythmLaneOf(pitch[k], np[k], f), (uint8_t)(k + 1) };
      if (u + 1 > top) top = (uint16_t)(u + 1);
    });
  }
  const uint16_t bp = weight[1] > weight[0] ? 2 : 0;
  auto has = [&](int32_t u) { return u >= 0 && u < (int32_t)top && slot[u].from && slot[u].t >= RHY_LEADIN_MS; };
  auto onBeat = [&](int32_t u) { return ((u - bp) % 4 + 4) % 4 == 0; };
  // the chart of one half-beat phase (tier 0) or the whole beat (tiers 1-3)
  auto build = [&](RhythmState &c, uint16_t half) {
    int32_t last = -1000, before = -1000;
    for (int32_t u = bp; u < (int32_t)top && c.count < RHY_MAX_NOTES; u += 2) {
      if (!has(u)) continue;
      const int32_t gap = u - last;
      bool take;
      if (c.tier == 0) take = (u - bp) % 8 == half && gap >= 8;
      else if (onBeat(u)) take = gap >= (c.tier >= 3 ? 2 : 4);
      else if (c.tier == 1) take = false;
      else {
        const bool syncopation = gap >= 4 && !has(u + 2);
        const bool afterBeat = c.tier >= 3 && gap == 2 && last - before >= 4;
        take = syncopation || afterBeat;
      }
      if (!take) continue;
      const uint8_t n0 = c.count;
      rhythmPush(c, slot[u].t, slot[u].lane);
      if (c.count == n0) continue;   // under the ms floor
      c.notes[c.count - 1].freq = slot[u].freq;
      before = last;
      last = u;
    }
  };
  if (s.tier == 0) {
    RhythmState a = s, b = s;
    build(a, 0);
    build(b, 4);
    s = b.count > a.count ? b : a;
  } else {
    build(s, 0);
  }
  s.beatMs = (uint16_t)((e16 * 2 + 8) / 16);
  s.beat0Ms = 0;
  for (uint16_t u = bp; u < top; u = (uint16_t)(u + 4))
    if (slot[u].from) { s.beat0Ms = slot[u].t; break; }
  // A tune too sparse to fill a round still has to be a game.
  if (s.count < 8) { rhythmInitRandom(s, seed, tier); return; }
  rhythmFinishInit(s);
}

// The old single-channel entry, kept for callers with only a melody.
inline void rhythmInitFromTune(RhythmState &s, uint32_t seed, uint8_t tier,
                               const uint16_t *freq, const uint16_t *ms, uint16_t n, uint16_t loop, uint16_t stride) {
  RhyChannel c;
  c.freq = freq; c.ms = ms; c.n = n; c.loop = loop; c.stride = stride;
  rhythmInitFromTracks(s, seed, tier, &c, 1);
}

inline uint32_t rhythmAbsDiff(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

// Judges a tap in `lane` at time tMs: the pending note of that lane closest to
// its due time within the good window is hit. RHY_NONE for a stray tap.
#define RHY_CAL_NEAR_MS 350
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
  if (best < 0) {
    // Not a hit -- but a tap within RHY_CAL_NEAR_MS of a note in its lane is
    // still a reading of how this player's taps land. Without it, a phone
    // whose speaker runs further behind than the GOOD window misses
    // everything and could never learn its way back.
    int32_t nearOff = RHY_CAL_NEAR_MS + 1;
    for (uint8_t i = 0; i < s.count; i++) {
      if (s.notes[i].lane != lane || s.notes[i].state == RHY_PERFECT || s.notes[i].state == RHY_GOOD) continue;
      const int32_t off = (int32_t)tMs - (int32_t)s.notes[i].dueMs;
      if ((off < 0 ? -off : off) < (nearOff < 0 ? -nearOff : nearOff)) nearOff = off;
    }
    if (nearOff <= RHY_CAL_NEAR_MS && nearOff >= -RHY_CAL_NEAR_MS) {
      s.offsetSum += nearOff;
      if (s.offsetN < 255) s.offsetN++;
    }
    return RHY_NONE;
  }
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
  s.lastOffsetMs = (int16_t)((int32_t)tMs - (int32_t)s.notes[best].dueMs);
  s.lastNote = (uint8_t)best;
  s.offsetSum += s.lastOffsetMs;
  if (s.offsetN < 255) s.offsetN++;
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

// LEARNING THE PLAYER'S TIMING. A phone hears the music late (the audio is
// queued, then mixed) and sees a touch late (the panel scans, then the OS
// delivers it), and neither delay can be asked for exactly -- Bluetooth
// earphones add a fifth of a second on their own. So the game learns it: a
// tap is judged at its time less `calMs`, and after a round of at least
// RHY_CAL_MIN_HITS hits the offset moves HALFWAY to where the player's hits
// actually landed on average. Halfway, so one sloppy round cannot throw it
// off, and a steady bias is still gone in three or four rounds. Clamped to
// RHY_CAL_MAX_MS either way.
#define RHY_CAL_MIN_HITS 8
#define RHY_CAL_MAX_MS 250
inline int16_t rhythmLearnCal(int16_t calMs, const RhythmState &s) {
  if (s.offsetN < RHY_CAL_MIN_HITS) return calMs;
  const int32_t mean = s.offsetSum / (int32_t)s.offsetN;
  int32_t c = calMs + mean / 2;
  if (c > RHY_CAL_MAX_MS) c = RHY_CAL_MAX_MS;
  if (c < -RHY_CAL_MAX_MS) c = -RHY_CAL_MAX_MS;
  return (int16_t)c;
}

// A round's grade, from its accuracy: a PERFECT counts whole, a GOOD half.
// 'S' only with no miss at all.
inline uint8_t rhythmAccuracy(const RhythmState &s) {
  if (!s.count) return 0;
  return (uint8_t)((200u * s.perfects + 100u * s.goods) / (2u * s.count));
}
inline char rhythmGrade(const RhythmState &s) {
  const uint8_t a = rhythmAccuracy(s);
  if (a >= 95 && !s.misses) return 'S';
  if (a >= 85) return 'A';
  if (a >= 70) return 'B';
  if (a >= 50) return 'C';
  return 'D';
}
