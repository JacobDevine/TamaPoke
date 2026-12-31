// The park's games, Fishing and Rhythm (community plan, phase D;
// android/COMMUNITY_PLAN.md section 6).
//
// Three parts, as the code is split:
//  - the RULES, pure (fork_fishing.h, fork_rhythm.h), ported from
//    johanvanhelden's fork with their own test cases brought along, plus the
//    tiers this fork added and the notes taken from a real tune;
//  - the PAY (townGamePay()): joy from the park's one daily allowance, scaled
//    by the training tier, a fishing find once a day, rhythm's bond, the
//    records in the town record;
//  - the SCREENS through the real sketch at the phone's canvas: the two rows
//    only over the park, a round played by taps at known times, a round left
//    early banking what it scored, and every frame flushed.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "fork.h"
#include "fork_town.h"
#include "fork_fishing.h"
#include "fork_rhythm.h"
#include "audio.h"
#include "inventory.h"
#include "ckpt.h"
#include "music_ids.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 0x9a7c;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void setup();
void loop();
void render();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, trainOpen, townOpen, parkGameOpen;
extern uint16_t gRegionArt;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void uiBackKey();
void townShowPlace(uint8_t p);
int uiTrainRows();
void uiTrainRowRect(int i, int *x, int *y, int *w, int *h);
bool uiParkGameOpen();
uint8_t uiParkGame();
bool uiParkGameOver();
const TownGame &uiParkGamePaid();
uint16_t uiParkGameScore();
const FishState &uiParkFish();
const RhythmState &uiParkRhythm();
uint32_t uiParkRhythmNow();
void uiParkLanePoint(uint8_t lane, int *x, int *y);
void uiParkPondPoint(int *x, int *y);
const uint8_t *uiParkTunes();
uint8_t uiParkTuneCount();
uint8_t uiParkTune();
int16_t uiParkRhythmCal();
extern int32_t g_emuMusicPos;
extern int g_emuRestarts;
extern int g_emuTicks, g_emuStrongTicks, g_emuSfxCount;
extern bool g_emuTickMode;
extern uint16_t g_emuTickFreq;

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void tap(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(1);
  g_touchDown = false; emuFireInterrupt(); step(1);
}
static void fakeBackup() {}

// ---------------------------------------------------------------- fishing ---

static FishState biteAfter(uint32_t extraMs, uint8_t tier = 0) {
  FishState s;
  fishInit(s, 21, tier);
  fishTap(s);                       // cast
  fishStep(s, s.waitMs + extraMs);  // the bite started extraMs ago
  return s;
}

static void testFishing() {
  // their cases, at tier 0
  FishState a, b;
  fishInit(a, 11); fishInit(b, 11);
  fishCast(a); fishCast(b);
  bool inRange = a.waitMs == b.waitMs;
  for (uint32_t seed = 1; seed < 400; seed++) {
    FishState s;
    fishInit(s, seed);
    fishCast(s);
    inRange &= s.waitMs >= FISH_WAIT_MIN_MS && s.waitMs <= FISH_WAIT_MAX_MS;
  }
  CHECK(inRange, "fishing: the wait is seeded and always %u-%u ms", FISH_WAIT_MIN_MS, FISH_WAIT_MAX_MS);
  CHECK(fishResultForReaction(0) == FISHRES_RARE && fishResultForReaction(380) == FISHRES_RARE &&
        fishResultForReaction(381) == FISHRES_MEDIUM && fishResultForReaction(650) == FISHRES_MEDIUM &&
        fishResultForReaction(651) == FISHRES_SMALL,
        "fishing tier 0: their windows exactly (rare to 380 ms, medium to 650)");
  CHECK(fishPoints(FISHRES_RARE) > fishPoints(FISHRES_MEDIUM) && fishPoints(FISHRES_MEDIUM) > fishPoints(FISHRES_SMALL) &&
        fishPoints(FISHRES_AWAY) == 0 && fishPoints(FISHRES_EARLY) == 0, "a bigger fish scores more; none scores 0");
  FishState s = biteAfter(100);
  CHECK(s.phase == FISH_BITE && s.phaseMs == 100, "a coarse step carries its excess into the bite (%u ms)", (unsigned)s.phaseMs);
  fishStep(s, 200);
  fishTap(s);
  CHECK(s.phase == FISH_RESULT && s.reactMs == 300 && s.result == FISHRES_RARE && s.score == 4 && s.rares == 1,
        "a hook 300 ms after the bite: a rare fish, 4 points");
  FishState late = biteAfter(FISH_REACT_MS[0] - 1);
  fishTap(late);
  FishState gone = biteAfter(FISH_REACT_MS[0]);
  CHECK(late.result == FISHRES_SMALL && gone.phase == FISH_RESULT && gone.result == FISHRES_AWAY && gone.score == 0,
        "the last ms of the window lands a small fish; at the window it is gone");
  FishState e;
  fishInit(e, 5);
  fishTap(e); fishStep(e, 100); fishTap(e);
  CHECK(e.result == FISHRES_EARLY && e.score == 0 && e.casts == 1, "a tap before the bite wastes the cast");
  FishState r;
  fishInit(r, 8);
  for (int i = 0; i < FISH_CASTS; i++) {
    fishTap(r); fishStep(r, r.waitMs); fishTap(r); fishStep(r, FISH_RESULT_MS);
  }
  CHECK(r.phase == FISH_DONE && r.casts == FISH_CASTS && !fishCast(r), "five casts, then the round is over");
  // ours: each tier is narrower, and a reaction that was rare at tier 0 is not at tier 3
  bool narrower = true;
  for (uint8_t t = 1; t < FISH_TIERS; t++)
    narrower &= FISH_REACT_MS[t] < FISH_REACT_MS[t - 1] && FISH_RARE_MS[t] < FISH_RARE_MS[t - 1] &&
                FISH_MEDIUM_MS[t] < FISH_MEDIUM_MS[t - 1];
  CHECK(narrower && fishResultForReaction(340, 0) == FISHRES_RARE && fishResultForReaction(340, 3) == FISHRES_MEDIUM,
        "each tier narrows every window: 340 ms is rare at tier 0, medium at tier 3");
  FishState t3 = biteAfter(FISH_REACT_MS[3], 3);
  CHECK(t3.result == FISHRES_AWAY, "and at tier 3 the fish is gone after %u ms", FISH_REACT_MS[3]);
}

// ----------------------------------------------------------------- rhythm ---

static bool patternFair(const RhythmState &s, uint16_t minCount) {
  if (s.count < minCount || s.count > RHY_MAX_NOTES || s.endMs > RHY_ROUND_MS) return false;
  uint8_t run = 1;
  for (uint8_t i = 0; i < s.count; i++) {
    if (s.notes[i].lane >= RHY_LANES || s.notes[i].dueMs < RHY_LEADIN_MS || s.notes[i].dueMs > RHY_LAST_NOTE_MS) return false;
    if (i == 0) continue;
    if (s.notes[i].dueMs < s.notes[i - 1].dueMs + RHY_GAP_MS[s.tier]) return false;
    run = s.notes[i].lane == s.notes[i - 1].lane ? (uint8_t)(run + 1) : (uint8_t)1;
    if (run > 2) return false;
  }
  return true;
}

// The melody (channel 0) of `track` as the audio task plays it -- whole once,
// then from its loop point -- each sounding note's start and length in ms,
// walked here by hand rather than through rhythmWalk(), so the test does not
// share the code it checks.
struct TestMel { uint32_t t, ms; };
static int melodyOf(uint8_t track, TestMel *out, int cap) {
  const uint16_t *f, *ms;
  uint16_t n, loop, stride;
  if (!audioTrackChannel(track, 0, &f, &ms, &n, &loop, &stride)) return 0;
  int c = 0;
  uint32_t at = 0;
  for (uint32_t k = 0; at <= RHY_ROUND_MS && c < cap; k++) {
    const uint16_t i = (uint16_t)(k < n ? k : loop + (k - n) % (n - loop));
    const uint16_t fi = *(const uint16_t *)((const uint8_t *)f + (uint32_t)i * stride);
    const uint16_t len = *(const uint16_t *)((const uint8_t *)ms + (uint32_t)i * stride);
    if (fi) out[c++] = { at, len };
    at += len;
  }
  return c;
}
static bool onMelody(uint8_t track, uint32_t t) {
  static TestMel m[600];
  const int n = melodyOf(track, m, 600);
  for (int i = 0; i < n; i++) if (m[i].t == t) return true;
  return false;
}

static uint8_t tuneChannels(uint8_t track, RhyChannel *ch) {
  uint8_t n = 0;
  for (uint8_t c = 0; c < 2; c++)
    if (audioTrackChannel(track, c, &ch[n].freq, &ch[n].ms, &ch[n].n, &ch[n].loop, &ch[n].stride)) n++;
  return n;
}
static void tuneRound(RhythmState &s, uint8_t track, uint8_t tier, uint32_t seed) {
  RhyChannel ch[2];
  const uint8_t n = tuneChannels(track, ch);
  rhythmInitFromTracks(s, seed, tier, ch, n);
}
// Is every gap a whole number of the tune's sixteenths, and at least the
// tier's spacing? Within 4%: the Game Boy's eighths come out 234, 235 and 251.
static bool onGrid(const RhythmState &s) {
  const float step = s.beatMs / 4.0f;
  for (uint8_t i = 1; i < s.count; i++) {
    const float g = (s.notes[i].dueMs - s.notes[i - 1].dueMs) / step;
    const float whole = (float)(int)(g + 0.5f);
    if (whole < RHY_MIN_UNITS[s.tier] || (g - whole) > 0.04f * whole + 0.03f || (whole - g) > 0.04f * whole + 0.03f)
      return false;
  }
  return true;
}

// A round of `n` notes a second apart, lanes in turn: far enough apart that a
// late tap can only be judged on its own note.
static void spacedRound(RhythmState &s, uint8_t n) {
  rhythmInitRandom(s, 3, 0);
  s.count = n;
  for (uint8_t i = 0; i < n; i++) s.notes[i] = { 3000u + 1000u * i, (uint8_t)(i % RHY_LANES), RHY_PENDING };
  s.endMs = 3000u + 1000u * n;
}

static void testRhythm() {
  bool fair = true;
  for (uint32_t seed = 1; seed <= 200; seed++)
    for (uint8_t t = 0; t < RHY_TIERS; t++) {
      RhythmState s;
      rhythmInitRandom(s, seed, t);
      fair &= patternFair(s, 15);
    }
  CHECK(fair, "rhythm, their seeded pattern: in the round, never closer than the tier's gap, no lane 3x running");

  const uint8_t *tunes = uiParkTunes();   // the screen's own pool
  bool melodyOnly = true, tuneFair = true, allLanes = true, grid = true, rising = true, aligned = true,
       pitched = true, longKept = true, notMetronome = true;
  for (uint8_t k = 0; k < uiParkTuneCount(); k++) {
    // both channels put the same moment on the same sixteenth: the grid is one
    RhyChannel ch[2];
    tuneChannels(tunes[k], ch);
    const uint32_t e16 = rhythmEighth16(ch, 2);
    uint32_t atU[400];
    for (uint32_t &a : atU) a = UINT32_MAX;
    rhythmWalk(ch[0], e16, RHY_LAST_NOTE_MS, [&](uint32_t t, uint32_t u, uint16_t) { if (u < 400) atU[u] = t; });
    uint16_t shared = 0;
    rhythmWalk(ch[1], e16, RHY_LAST_NOTE_MS, [&](uint32_t t, uint32_t u, uint16_t) {
      if (u < 400 && atU[u] != UINT32_MAX) { shared++; aligned &= atU[u] == t; }
    });
    aligned &= shared > 20;
    static TestMel mel[600];
    const int nmel = melodyOf(tunes[k], mel, 600);
    uint8_t prev = 0;
    for (uint8_t t = 0; t < RHY_TIERS; t++) {
      RhythmState s;
      tuneRound(s, tunes[k], t, 7);
      tuneFair &= patternFair(s, 20);
      grid &= onGrid(s);
      rising &= s.count >= prev;
      prev = s.count;
      uint8_t used = 0;
      for (uint8_t i = 0; i < s.count; i++) {
        melodyOnly &= onMelody(tunes[k], s.notes[i].dueMs);
        pitched &= s.notes[i].freq != 0;
        used |= (uint8_t)(1u << s.notes[i].lane);
      }
      allLanes &= used == 7;
      // the tune's LONG notes (a beat or more) are what the ear follows: kept
      int longs = 0, kept = 0;
      for (int i = 0; i < nmel; i++) {
        if (mel[i].t < RHY_LEADIN_MS || mel[i].t > RHY_LAST_NOTE_MS || mel[i].ms * 100 < s.beatMs * 95u) continue;
        longs++;
        for (uint8_t j = 0; j < s.count; j++) kept += s.notes[j].dueMs == mel[i].t;
      }
      longKept &= kept * 100 >= longs * (t == 0 ? 60 : 90);
      // and the gaps vary as the melody does, rather than ticking evenly
      uint16_t gaps[8];
      uint8_t ng = 0;
      for (uint8_t i = 1; i < s.count; i++) {
        const uint16_t g = (uint16_t)((s.notes[i].dueMs - s.notes[i - 1].dueMs) * 4 / s.beatMs + 0.5f);
        bool seen = false;
        for (uint8_t q = 0; q < ng; q++) seen |= gaps[q] == g;
        if (!seen && ng < 8) gaps[ng++] = g;
      }
      if (t >= 1) notMetronome &= ng >= 3;
      printf("     %s at tier %u: %u notes over %lu ms, %d of %d long notes kept, %u gap lengths\n",
             audioTrackName(tunes[k]), t, s.count, (unsigned long)s.endMs, kept, longs, ng);
    }
  }
  CHECK(aligned, "the tunes' two channels land on the same sixteenth at the same ms: one grid for both");
  CHECK(melodyOnly, "every note of a tune round is a note the MELODY starts (loop included)");
  CHECK(longKept, "the melody's long notes are kept: 9 in 10 from tier 1, 6 in 10 at tier 0");
  CHECK(notMetronome, "and from tier 1 the gaps vary as the melody does (3+ lengths), not a steady tick");
  CHECK(grid, "every gap is a whole number of the tune's sixteenths, at least the tier's spacing");
  CHECK(rising, "each tier gives at least as many notes as the tier before, for every tune");
  CHECK(tuneFair && allLanes, "and the round is fair, with notes in all three lanes, for every tune at every tier");
  CHECK(pitched, "every note carries the melody's pitch there, for its blip");
  RhythmState d0, d3;
  tuneRound(d0, TUNE_PALLET, 0, 7);
  tuneRound(d3, TUNE_PALLET, 3, 7);
  CHECK(d3.count > d0.count, "a higher tier plays more of the melody (%u > %u)", d3.count, d0.count);
  // Where the beat is (the screen's pulse) comes from note LENGTH: the long
  // notes start on it. Pinned per tune: Pallet Town and the Center open on the
  // beat; Route 1's long notes start an eighth in, after its pickup. If one of
  // these moves, listen to the tune before believing the new value.
  RhythmState bR, bP, bC;
  tuneRound(bR, TUNE_ROUTE1, 1, 7);
  tuneRound(bP, TUNE_PALLET, 1, 7);
  tuneRound(bC, TUNE_CENTER, 1, 7);
  const uint32_t rPhase = bR.beat0Ms % bR.beatMs;
  CHECK(bP.beat0Ms % bP.beatMs == 0 && bC.beat0Ms % bC.beatMs == 0 && rPhase > 200 && rPhase < 260,
        "the beat: Pallet and the Center on their first note, Route 1 an eighth in (%u ms)", rPhase);
  RhythmState x1, x2, x3;
  tuneRound(x1, TUNE_ROUTE1, 0, 77);
  tuneRound(x2, TUNE_ROUTE1, 0, 77);
  CHECK(x1.count == x2.count && !memcmp(x1.notes, x2.notes, sizeof(x1.notes)), "and the same tune and seed give the same round");
  const uint16_t rest[4] = { 0, 0, 0, 0 }, len[4] = { 500, 500, 500, 500 };
  rhythmInitFromTune(x3, 5, 0, rest, len, 4, 0, 2);
  CHECK(patternFair(x3, 15), "a tune of rests falls back to the seeded pattern rather than an empty round");

  // judging, at tier 0 then 3
  RhythmState s;
  rhythmInitRandom(s, 1, 0);
  s.count = 1;
  s.notes[0] = { 5000, 1, RHY_PENDING };
  s.endMs = 6000;
  CHECK(rhythmTap(s, 0, 5000) == RHY_NONE, "a tap in another lane is a stray, not a hit");
  CHECK(rhythmTap(s, 1, 5000 + RHY_PERFECT_MS[0]) == RHY_J_PERFECT && s.score == 2 && s.combo == 1,
        "within %u ms: PERFECT, 2 points", RHY_PERFECT_MS[0]);
  s.notes[0].state = RHY_PENDING;
  CHECK(rhythmTap(s, 1, 5000 - RHY_GOOD_MS[0]) == RHY_J_GOOD, "within %u ms: GOOD", RHY_GOOD_MS[0]);
  s.notes[0].state = RHY_PENDING;
  CHECK(rhythmTap(s, 1, 5000 + RHY_GOOD_MS[0] + 1) == RHY_NONE, "past it: nothing");
  CHECK(rhythmStep(s, 5000 + RHY_GOOD_MS[0] + 1) == 1 && s.combo == 0 && s.misses == 1, "and the step marks it missed, breaking the combo");
  rhythmStep(s, 6000);
  CHECK(s.done, "the round ends at its end");
  RhythmState h;
  rhythmInitRandom(h, 1, 3);
  h.count = 1;
  h.notes[0] = { 5000, 2, RHY_PENDING };
  CHECK(rhythmTap(h, 2, 5000 + RHY_PERFECT_MS[0]) == RHY_J_GOOD, "tier 3: what was PERFECT at tier 0 is only GOOD");
  CHECK(rhythmMultiplier(0) == 1 && rhythmMultiplier(9) == 1 && rhythmMultiplier(10) == 2 &&
        rhythmMultiplier(24) == 2 && rhythmMultiplier(25) == 3, "the combo: x1, x2 from 10, x3 from 25");

  // learning the player's timing
  RhythmState c;
  spacedRound(c, 12);
  for (uint8_t i = 0; i < 10 && i < c.count; i++) rhythmTap(c, c.notes[i].lane, c.notes[i].dueMs + 100);
  CHECK(c.offsetN == 10 && c.offsetSum == 1000, "each hit keeps how late it was: 10 hits, 100 ms late each");
  CHECK(rhythmLearnCal(0, c) == 50 && rhythmLearnCal(40, c) == 90, "and the offset moves HALFWAY there per round");
  CHECK(rhythmLearnCal(240, c) == RHY_CAL_MAX_MS, "never past %d ms", RHY_CAL_MAX_MS);
  RhythmState nm;
  spacedRound(nm, 12);
  for (uint8_t i = 0; i < 6; i++) rhythmTap(nm, nm.notes[i].lane, nm.notes[i].dueMs + 250);
  CHECK(nm.score == 0 && nm.offsetN == 6 && nm.offsetSum == 1500,
        "a tap 250 ms late is no hit, but still teaches where this player's taps land");
  rhythmTap(nm, nm.notes[7].lane, nm.notes[7].dueMs + RHY_CAL_NEAR_MS + 1);
  CHECK(nm.offsetN == 6, "past %u ms it is just a stray tap", RHY_CAL_NEAR_MS);
  RhythmState few;
  spacedRound(few, 12);
  for (uint8_t i = 0; i < RHY_CAL_MIN_HITS - 1; i++) rhythmTap(few, few.notes[i].lane, few.notes[i].dueMs + 100);
  CHECK(rhythmLearnCal(30, few) == 30, "a round with under %u hits teaches nothing", RHY_CAL_MIN_HITS);
  RhythmState gr;
  rhythmInitRandom(gr, 3, 0);
  gr.count = 20;
  gr.perfects = 20;
  CHECK(rhythmGrade(gr) == 'S' && rhythmAccuracy(gr) == 100, "all PERFECT: S, 100%%");
  gr.perfects = 19; gr.misses = 1;
  CHECK(rhythmGrade(gr) == 'A', "one miss can never be an S (95%%: A)");
  gr.perfects = 0; gr.goods = 20; gr.misses = 0;
  CHECK(rhythmGrade(gr) == 'C' && rhythmAccuracy(gr) == 50, "all GOOD: half the accuracy, C");
}

// ---------------------------------------------------------------- the pay ---

static void rested(uint8_t level) {
  pet.ageMinutes = (uint32_t)(level - 1) * MINUTES_PER_LEVEL;
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.ceremony = CER_NONE;
  pet.fullness = pet.energy = pet.hygiene = 90;
  pet.joy = 10;
  forkData.st.sickKey = 0;
  forkData.st.expKey = 0;
}

static void testPay() {
  CHECK(townGameJoyFor(TOWN_GAME_FISH, 0, 0) == 0 && townGameJoyFor(TOWN_GAME_FISH, 1, 0) == 1 &&
        townGameJoyFor(TOWN_GAME_FISH, TOWN_GAME_FULL[0], 0) == TOWN_GAME_JOY &&
        townGameJoyFor(TOWN_GAME_FISH, 99, 0) == TOWN_GAME_JOY &&
        townGameJoyFor(TOWN_GAME_RHYTHM, TOWN_GAME_FULL[1] / 2, 0) == TOWN_GAME_JOY / 2,
        "joy: pro rata to a full round, at least 1 for anything scored, never past a full round's");
  bool scaled = true;
  for (uint8_t t = 0; t < FORK_TRAIN_TIERS; t++)
    scaled &= townGameJoyFor(TOWN_GAME_RHYTHM, 999, t) == forkTrainPay(TOWN_GAME_JOY, t);
  CHECK(scaled, "and it scales with the training tier: %u / %u / %u / %u", townGameJoyFor(1, 999, 0),
        townGameJoyFor(1, 999, 1), townGameJoyFor(1, 999, 2), townGameJoyFor(1, 999, 3));

  // a fresh day
  pet.lastSeenEpoch += 86400;
  rested(10);
  TownGame g;
  const uint8_t e0 = pet.energy;
  CHECK(townGamePay(pet, TOWN_GAME_FISH, 0, 0, 0, &g) && g.joy == 0 && pet.energy == e0 && pet.joy == 10,
        "a round scoring 0 pays nothing and costs nothing");
  bag.clear();
  CHECK(townGamePay(pet, TOWN_GAME_FISH, 8, 1, 0, &g) && g.joy == townGameJoyFor(0, 8, 0) && pet.joy == 10 + g.joy &&
        pet.energy == e0 - TOWN_GAME_ENERGY,
        "fishing 8 points: +%u joy, -%u energy", g.joy, TOWN_GAME_ENERGY);
  CHECK(g.item && bag.count(g.item) == 1, "and its first rare fish of the day finds an item (%s)", itemEntry(g.item).name);
  CHECK(townGamePay(pet, TOWN_GAME_FISH, 8, 2, 0, &g) && !g.item, "a second rare round that day finds nothing");
  const uint8_t joyBefore = pet.joy;
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, 60, 0, 0, &g) && g.joy == TOWN_PLAY_DAY - 2 * townGameJoyFor(0, 8, 0) &&
        g.bond >= 1 + TOWN_GAME_JOY / 4 && pet.joy == joyBefore + g.joy,
        "rhythm: the joy stops at the day's %u, shared with fishing (+%u), and bond +%u (the day's first care adds its own)",
        TOWN_PLAY_DAY, g.joy, g.bond);
  TownPlay fetch;
  CHECK(townPlay(pet, &fetch) && fetch.joy == 0 && fetch.capped, "and a fetch after them finds the day already given");
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, 60, 0, 0, &g) && g.joy == 0 && g.capped, "as does another round");
  pet.lastSeenEpoch += 86400;
  rested(10);
  CHECK(townGamePay(pet, TOWN_GAME_FISH, 4, 1, 0, &g) && g.item && g.joy, "a new day: joy again, and a find again");
  rested(10);
  forkData.st.sickKey = forkCreatureKey(pet);
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, 60, 0, 0, &g) && g.sick && g.joy == TOWN_GAME_JOY / 2,
        "sick: half the joy, as a fetch (+%u)", g.joy);
  forkData.st.sickKey = 0;
  pet.energy = 6;
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, 10, 0, 0, &g) && pet.energy == TOWN_PLAY_ENERGY,
        "a round never takes energy under the fetch's floor (%u)", pet.energy);
  pet.energy = 2;
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, 10, 0, 0, &g), "a round that tired it out is still paid");
  pet.sleeping = true;
  CHECK(!townGamePay(pet, TOWN_GAME_RHYTHM, 10, 0, 0, &g), "but asleep, nothing can have been played: refused");
  pet.sleeping = false;

  // the records, through the record's bytes and back
  rested(10);
  const uint16_t best = townGameBest(TOWN_GAME_RHYTHM);
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, best + 5, 0, 0, &g) && g.record && townGameBest(TOWN_GAME_RHYTHM) == best + 5,
        "a better round is a new record (%u)", best + 5);
  CHECK(townGamePay(pet, TOWN_GAME_RHYTHM, best, 0, 0, &g) && !g.record, "an equal one is not");
  static uint8_t buf[TOWN_CAP];
  const uint16_t n = townEncode(gTown, buf, sizeof(buf), 3);
  TownState back;
  CHECK(n && townDecode(buf, n, back) && back.gameBest[TOWN_GAME_RHYTHM] == best + 5 &&
        back.gameBest[TOWN_GAME_FISH] == gTown.gameBest[TOWN_GAME_FISH] && back.fishItemDay == gTown.fishItemDay &&
        back.gamesPlayed == gTown.gamesPlayed && back.gamesPlayed > 0,
        "the records, the find's day and the rounds survive the record's bytes");
  // a record from before the games: cut their block off and reseal it
  const uint16_t body = n - CKPT_HDR - CKPT_CRC - TOWN_GAMES_BLOCK;
  const uint16_t m = ckptSeal(buf, CKPT_HDR + body, TOWN_MAGIC, TOWN_VERSION, 3);
  TownState old;
  CHECK(m && townDecode(buf, m, old) && old.gameBest[0] == 0 && old.gameBest[1] == 0 && old.fishItemDay == 0 &&
        old.stampSeen == gTown.stampSeen && old.fetches == gTown.fetches,
        "a record from before the games reads them as never played, and everything else as it was");
}

// ------------------------------------------------------------ the screens ---

static bool flushed() {
  gfx->frameReady = false;
  render();
  return gfx->frameReady;
}

static void openPark() {
  townShowPlace(TOWN_PARK);
  step(2);
  trainOpen = true;
  step(1);
}

static void testScreens() {
  forkSetFeatures(true);
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  gRegionArt = 0xFFFF;
  setup();
  emuSetClockPaused(true);
  if (pet.awaitingStarter()) pet.dbgHatchAs(4, false);
  step(3);
  pet.lastSeenEpoch += 3 * 86400;   // a day nothing has been played on
  rested(10);

  // the rows: only over the park
  trainOpen = true;
  step(1);
  CHECK(!townOpen && uiTrainRows() == 4, "the training sheet from home: the four, as upstream's");
  trainOpen = false;
  openPark();
  CHECK(townOpen && uiTrainRows() == 6, "over the park: six, the park's two games under the four");
  int x, y, w, h;
  uiTrainRowRect(5, &x, &y, &w, &h);
  CHECK(y + h < H - 40 && h >= 44, "and the sixth still fits above the bottom, a finger tall (%d px)", h);

  // fishing, a whole round by taps
  uiTrainRowRect(4, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  CHECK(uiParkGameOpen() && uiParkGame() == TOWN_GAME_FISH && !trainOpen, "the FISHING row opens the game");
  CHECK(flushed(), "and its frame is flushed");
  int px, py;
  uiParkPondPoint(&px, &py);
  int rare = 0;
  for (int c = 0; c < FISH_CASTS; c++) {
    tap(px, py);   // cast
    for (int i = 0; i < 400 && uiParkFish().phase == FISH_WAIT; i++) step(1);
    tap(px, py);   // the bite: at once
    rare += uiParkFish().result == FISHRES_RARE;
    for (int i = 0; i < 200 && uiParkFish().phase == FISH_RESULT; i++) step(1);
  }
  CHECK(rare == FISH_CASTS, "five casts, each hooked the frame after the bite: five rare fish (%d)", rare);
  CHECK(uiParkGameOver() && uiParkGameScore() == 20 && uiParkGamePaid().joy == TOWN_GAME_JOY && uiParkGamePaid().item,
        "the round is over and paid: 20 points, +%u joy, an item found", uiParkGamePaid().joy);
  CHECK(flushed(), "the result screen is flushed");
  step(200);
  CHECK(!uiParkGameOpen() && townOpen, "it closes by itself, back to the park");

  // leaving early banks what was scored
  openPark();
  uiTrainRowRect(4, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  tap(px, py);
  for (int i = 0; i < 400 && uiParkFish().phase == FISH_WAIT; i++) step(1);
  tap(px, py);
  const uint32_t played = gTown.gamesPlayed;
  uiBackKey();
  step(1);
  CHECK(!uiParkGameOpen() && uiParkGameScore() == 4 && gTown.gamesPlayed == played + 1,
        "BACK after one fish: the game closes and the 4 points are paid");

  // rhythm: every note hit on time
  pet.lastSeenEpoch += 86400;
  rested(10);
  openPark();
  uiTrainRowRect(5, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  bool inPool = false;
  for (uint8_t k = 0; k < uiParkTuneCount(); k++) inPool |= uiParkTunes()[k] == uiParkTune();
  CHECK(uiParkGameOpen() && uiParkGame() == TOWN_GAME_RHYTHM && inPool && audioCurrentTrack() == uiParkTune(),
        "the RHYTHM row opens the game, and one of its tunes plays");
  CHECK(flushed(), "and its frame is flushed");
  const RhythmState &r = uiParkRhythm();
  const uint8_t notes = r.count;
  const int ticks0 = g_emuTicks, strong0 = g_emuStrongTicks, sfx0 = g_emuSfxCount;
  int perfect = 0;
  for (uint8_t i = 0; i < notes; i++) {
    const uint32_t now = uiParkRhythmNow();
    if (r.notes[i].dueMs > now + 20) emuAdvanceMs(r.notes[i].dueMs - now - 20);
    int lx, ly;
    uiParkLanePoint(r.notes[i].lane, &lx, &ly);
    tap(lx, ly);
    perfect += r.notes[i].state == RHY_PERFECT;
  }
  CHECK(perfect == notes, "a tap on each lane as its note lands: %d of %u PERFECT", perfect, notes);
  CHECK(g_emuTicks - ticks0 == notes && g_emuStrongTicks - strong0 == notes && g_emuSfxCount == sfx0,
        "each hit clicks (%d), the PERFECT click, and never through an effect, which would pause the tune",
        g_emuTicks - ticks0);
  CHECK(g_emuTickMode, "the audio task listens for clicks closely during the round");
  CHECK(g_emuTickFreq && g_emuTickFreq == r.notes[notes - 1].freq, "and the blip is at the pitch of the note that was hit");
  step(100);
  CHECK(uiParkGameOver() || !uiParkGameOpen(), "the round ends after its last note");
  CHECK(uiParkGamePaid().record && uiParkGamePaid().bond > 0 && uiParkGameScore() > 2 * notes,
        "a full combo scores past 2 a note (%u), a record, and bond", uiParkGameScore());
  CHECK(audioCurrentTrack() == 0xFF, "and the speaker is given back: nothing was playing before");
  CHECK(!g_emuTickMode, "and stops listening for them once it is over");
  CHECK(forkData.st.rhyCal == 0, "taps right on the note teach no offset (%d)", forkData.st.rhyCal);
  step(400);
  CHECK(!uiParkGameOpen(), "the result screen closes by itself");

  // THE SPEAKER IS THE CLOCK. Here it runs 150 ms behind the wall, as a phone's
  // does: a tap on each note as it is HEARD must be PERFECT. Timed from the
  // wall clock, every one would land 150 ms late -- GOOD at best.
  pet.lastSeenEpoch += 86400;
  rested(10);
  openPark();
  audioPlayTrack(TUNE_CENTER);   // the park already playing a pool tune: the round must still start it over
  const int restarts = g_emuRestarts;
  uiTrainRowRect(5, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  CHECK(g_emuRestarts == restarts + 1, "a round restarts its tune from the first note, whatever was playing");
  const uint32_t wall0 = millis();
  auto speaker = [&]() { g_emuMusicPos = (int32_t)(millis() - wall0) - 150; };
  speaker();
  step(1);
  const RhythmState &rs = uiParkRhythm();
  int heardPerfect = 0;
  for (uint8_t i = 0; i < rs.count; i++) {
    for (int g = 0; g < 2000 && g_emuMusicPos + 20 < (int32_t)rs.notes[i].dueMs; g++) { speaker(); step(1, 5); }
    speaker();
    int lx2, ly2;
    uiParkLanePoint(rs.notes[i].lane, &lx2, &ly2);
    g_touchX = lx2; g_touchY = ly2; g_touchDown = true; emuFireInterrupt(); speaker(); step(1);
    g_touchDown = false; emuFireInterrupt(); speaker(); step(1);
    heardPerfect += rs.notes[i].state == RHY_PERFECT;
  }
  CHECK(heardPerfect == rs.count, "notes follow the speaker, not the wall: %d of %u PERFECT 150 ms behind it",
        heardPerfect, rs.count);
  g_emuMusicPos = AUDIO_POS_NONE;
  step(500);

  // and a player whose taps land late is learned: half the lateness a round
  pet.lastSeenEpoch += 86400;
  rested(10);
  forkData.st.rhyCal = 0;
  openPark();
  uiTrainRowRect(5, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  const RhythmState &rl = uiParkRhythm();
  for (uint8_t i = 0; i < rl.count; i++) {
    const uint32_t now2 = uiParkRhythmNow();
    if (rl.notes[i].dueMs + 110 > now2 + 20) emuAdvanceMs(rl.notes[i].dueMs + 110 - now2 - 20);
    int lx2, ly2;
    uiParkLanePoint(rl.notes[i].lane, &lx2, &ly2);
    tap(lx2, ly2);
  }
  step(100);
  // 110, not more: the melody's eighths are 226 ms apart, and a tap later than
  // half that would be judged on the NEXT note of its lane
  CHECK(rl.perfects == 0 && rl.goods == rl.count, "taps 110 ms late: every one only GOOD");
  CHECK(forkData.st.rhyCal * 2 >= 50 && forkData.st.rhyCal * 2 <= 60,
        "and the offset learned is half that (%d ms)", forkData.st.rhyCal * 2);
  step(400);
  openPark();
  uiTrainRowRect(5, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  CHECK(uiParkRhythmCal() == forkData.st.rhyCal * 2, "and the next round judges with it (%d ms)", uiParkRhythmCal());
  {
    const RhythmState &rn = uiParkRhythm();
    const uint32_t now2 = uiParkRhythmNow();
    emuAdvanceMs(rn.notes[0].dueMs + 110 - now2 - 20);
    int lx2, ly2;
    uiParkLanePoint(rn.notes[0].lane, &lx2, &ly2);
    tap(lx2, ly2);
    CHECK(rn.notes[0].state == RHY_PERFECT, "so the same 110 ms late tap is PERFECT now");
  }
  uiBackKey();
  step(1);
  forkData.st.rhyCal = 0;

  // a stray tap off the lanes' notes changes nothing; BACK banks
  openPark();
  uiTrainRowRect(5, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  int lx, ly;
  uiParkLanePoint(0, &lx, &ly);
  const int strayTicks = g_emuTicks;
  tap(lx, ly);   // in the lead-in: no note near
  CHECK(uiParkRhythm().score == 0 && uiParkGameOpen() && g_emuTicks == strayTicks, "a tap with no note near is nothing, not even a click");
  const uint32_t now = uiParkRhythmNow();
  const RhyNote first = uiParkRhythm().notes[0];
  emuAdvanceMs(first.dueMs - now - 20);
  uiParkLanePoint(first.lane, &lx, &ly);
  tap(lx, ly);
  uiBackKey();
  step(1);
  CHECK(!uiParkGameOpen() && uiParkGameScore() == 2, "BACK after one note: the game closes and its 2 points are paid");

  // asleep: the rows refuse
  openPark();
  pet.sleeping = true;
  uiTrainRowRect(4, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
  CHECK(!uiParkGameOpen(), "asleep, a game row opens nothing");
  pet.sleeping = false;
}

int main() {
  forkSetFeatures(true);
  testFishing();
  testRhythm();
  testScreens();   // sets up the sketch, whose pet the pay tests use too
  testPay();
  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
