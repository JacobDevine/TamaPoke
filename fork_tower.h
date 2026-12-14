// ANDROID FORK: THE BATTLE TOWER AND GYM REMATCHES (android/COMMUNITY_PLAN.md,
// Phase B, step 2).
//
// Ported from vunguyen2712/TamaPoke's tower.cpp (MIT), with its rules and its
// test cases; the glue is this fork's own. The design notes there
// (docs/adventure-tower.md) are summarised here.
//
// Once a region's champion is beaten, two things open:
//
//   REMATCHES. A region whose champion fell on EASY offers its 13 trainers
//   again, stronger: levels x5/4 + 10, members evolved where the level allows,
//   filled to six with drawable creatures of the leader's type. Sequential like
//   the ladder. A rematch pays training, coins and items, NEVER a badge.
//
//   THE TOWER. Open once ANY champion has fallen, on either difficulty. An
//   endless climb of 3-on-3 fights with every creature at level 50 on both
//   sides, a streak and a best streak, and items every 7th win. A loss, or
//   RUN, ends the run.
//
// GAME LOGIC ONLY: no gfx, no touch. The screen is fork_towerui.h, and both
// fights are the sketch's ordinary trainer battle: they hand
// btlOpenTeamFight() a TrainerMon team, which the battle copies and owns
// (Phase B, step 1).
//
// FLOORS ARE DETERMINISTIC. towerTeamFor(floor, seed) uses its own xorshift,
// never random(), so the screen can show the floor's team and the fight is
// exactly that team. The seed is rolled when a run ENDS, not on START, so the
// floor-1 team shown before START is the one fought. A power cut mid-fight
// leaves the streak as it was and the same floor waiting.
//
// THE POOL is what an egg could be: drawable (art and its region's pack),
// never a mythical (they are met, not fought), no legendary before
// TOWER_LEGEND_FLOOR (judged by the ROOT of the line, so COSMOEM counts), and
// a base-stat-total band that climbs with the floor and widens when the card
// holds too few species to field a team.
//
// THE RECORD is player-wide, like the badges: it outlives every creature.
// `twrA`/`twrB` (ckpt.h), with the dimensions in the body so a later build
// with more ladders reads this one's masks into the front, additively.
// Nothing is kept or written unless forkFeatures(): the board has neither.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "trainers.h"

class Pet;

// ---- the tower
#define TOWER_LEVEL 50          // both sides, for the fight only
#define TOWER_TEAM 3            // 3 vs 3
#define TOWER_REWARD_EVERY 7    // items at every 7th straight win
#define TOWER_SMART_FLOOR 7     // the AI reads the type chart from this floor on
#define TOWER_IV_FLOORS 14      // EASY_IV on floor 1, rising to HARD_IV on floor 15
#define TOWER_LEGEND_FLOOR 22   // no legendary before the third reward
// Opponents come from a base-stat-total band that climbs with the floor:
// centre = START + STEP * (floor - 1), capped at TOP, +-HALF either side.
#define TOWER_BST_START 380
#define TOWER_BST_STEP 10
#define TOWER_BST_TOP 600
#define TOWER_BST_HALF 50
#define TOWER_STREAK_MAX 30000

// ---- gym rematches
#define REMATCH_IV 24           // between EASY_IV and HARD_IV
// level' = level * 5/4 + 10, capped at MAX_TRAINER_LEVEL
uint8_t rematchLevel(uint8_t lvl);

// ---- the record
#define TOWER_MAGIC 0x52575454u   // "TTWR"
#define TOWER_VERSION 1
void towerBegin();      // opens its handle and loads; nothing unless forkFeatures()
bool towerSave();
void towerClear();      // forget the run and every rematch (tests); does not save
uint16_t towerEncode(uint8_t *buf, size_t cap, uint32_t generation);
bool towerDecode(const uint8_t *buf, uint16_t n);

// Open once ANY region's champion (index TRAINER_COUNT-1) has been beaten, on
// either difficulty. False with the switch off.
bool towerUnlocked(const Pet &p);

uint16_t towerStreak();         // wins in a row in the current run
uint16_t towerBest();           // best streak ever
inline uint16_t towerFloor() { return (uint16_t)(towerStreak() + 1); }   // the next fight
bool towerRunActive();          // a run with at least one win: CONTINUE
uint32_t towerSeed();

struct TowerTeam {
  TrainerMon mon[TOWER_TEAM];
  uint8_t count;
  uint8_t iv;
  bool smart;                   // the hard-mode AI (and the hard trainers' items)
};

// The species pool's rules, shared with the rematch fillers.
bool towerDrawable(int16_t dex);
bool speciesLegendary(int16_t dex);
uint16_t speciesBst(int16_t dex);
// Follows the line while the level allows and the next stage is drawable.
int16_t evolveForLevel(int16_t dex, uint8_t lvl);

void towerBand(uint16_t floor, uint16_t &lo, uint16_t &hi);
uint8_t towerIvFor(uint16_t floor);
bool towerSmartFor(uint16_t floor);
// A trainer class, not a person: English in every language, like the species.
const char *towerFoeName(uint16_t floor);
// The team on `floor` of the run seeded `seed`. Deterministic. False if the
// pool cannot field anyone (no pack at all).
bool towerTeamFor(uint16_t floor, uint32_t seed, TowerTeam &out);

// ---- rewards: bag items (balls) and held items (fork_held.h)
enum : uint8_t { TWR_BAG = 0, TWR_HELD = 1 };
struct TowerReward {
  uint8_t kind[3];
  uint8_t item[3];
  uint8_t qty[3];
  uint8_t n;
};
const char *towerRewardName(const TowerReward &r, uint8_t i);
// What reaching `streak` is worth. True only at a multiple of TOWER_REWARD_EVERY.
bool towerRewardFor(uint16_t streak, TowerReward &r);
// A floor cleared: streak +1, best kept, SAVED, then the reward (if any) given
// once. A reset between the two loses a reward rather than paying it twice.
// Returns the new streak.
uint16_t towerWin(TowerReward *got);
// A loss, or RUN: the run is over and the next one climbs a different tower.
void towerLoss();

// ---- rematches: open per region once its champion fell on EASY
bool rematchUnlocked(const Pet &p, uint8_t region);
uint16_t rematchMask(uint8_t region);
bool rematchWon(uint8_t region, uint8_t idx);
uint8_t rematchWins(uint8_t region);
// Sequential like the ladder: the first is open, each next once the previous fell.
bool rematchOpen(const Pet &p, uint8_t region, uint8_t idx);
// The stronger team; deterministic per (region, trainer). Returns the count.
uint8_t rematchTeam(uint8_t region, uint8_t idx, TrainerMon *out);
uint8_t rematchTop(uint8_t region, uint8_t idx, uint8_t *count = nullptr);
bool rematchRewardFor(uint8_t idx, bool first, TowerReward &r);
// Records the win (never a badge) and gives the reward. True if it was the
// first rematch win against that trainer.
bool rematchWin(uint8_t region, uint8_t idx, TowerReward *got);
