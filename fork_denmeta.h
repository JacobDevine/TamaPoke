#pragma once
#include <stddef.h>
#include <stdint.h>

// The Deep Den's META progress (android/ROGUELIKE_PLAN.md sections 8 and 11,
// build-order phase 7): everything that outlives a run. Fork-only.
//
//  - HEAT 0-10, the difficulty. Each level adds ONE rule to the ones below
//    it (denHeat*() in fork_denrun.h asks this table, never a copy), and a
//    Heat opens once the one below it has been WON.
//  - EXPLORER RANK, from XP every run earns, won or lost (floors walked,
//    alphas and bosses beaten, a clear), times the Heat's reward. Each rank
//    unlocks VARIETY, not power: a story, partners from more generations,
//    charms entering the pool; and late, two conveniences (starting dust, a
//    free reroll). Never stats, so Heat stays honest.
//  - THE JOURNAL, the trophy shelf: clears per partner TYPE, the best hit,
//    the deepest floor, the deepest Daily Dive, and running totals.
//  - THE DAILY DIVE: today's seed, the same map for every player, at Heat 0
//    and with every unlock (so ranks do not split the board), ONCE a day. It
//    spends the day's free run like any other (a run after it costs coins),
//    and keeps its own best floor.
//
// Its own record, `dmtA` / `dmtB` ("TPDM"), written when a run starts and
// when it ends. The end is LOGGED ONCE per run, keyed by the run's number,
// so a crash between the run's record and this one can neither lose a run
// nor count it twice (denMetaLog()).

#define DEN_HEAT_MAX      10
#define DEN_RANKS         9
#define DEN_RANK_ALL      (DEN_RANKS - 1)   // every unlock open (the Daily Dive, an old record)
#define DEN_XP_FLOOR      2     // a floor walked onto
#define DEN_XP_ALPHA      5     // an alpha (or Kecleon, or a story's fight) beaten
#define DEN_XP_BOSS       15    // a layer boss beaten
#define DEN_XP_WIN        30    // the last boss
#define DEN_HEAT_XP_STEP  20    // each Heat adds this % to a run's XP: x1.0 at 0, x3.0 at 10
#define DEN_RANK_DUST     30    // DU_DUST's start
#define DEN_DAILY_HEAT    0

// The Heat rules, one row a level (row 0: the base game). Read through
// denHeatRule(): `heat` has every rule at or below it.
enum : uint8_t {
  DH_BASE,          // 0: 4 hearts, intents always shown, the base curve
  DH_ALPHAS,        // 1: alphas twice as common, from floor 2
  DH_MART,          // 2: Kecleon charges 25% more
  DH_THIRD_PHASE,   // 3: layer bosses get a third phase
  DH_SMART_FOES,    // 4: wild foes and alphas pick moves with the hard-mode AI
  DH_LEVELS,        // 5: foes +2 levels
  DH_CAMP,          // 6: a camp's REST heals 25% instead of 40%
  DH_SMART_BOSS,    // 7: bosses use the hard-mode AI too
  DH_HEARTS,        // 8: 3 hearts
  DH_SHIELD,        // 9: alphas carry one more shield
  DH_LEGEND,        // 10: the last boss is a box legendary, with a fourth phase
};
inline bool denHeatRule(uint8_t heat, uint8_t rule) { return heat >= rule; }
// A run's XP and (once the Den pays any) its rewards, in percent.
inline uint16_t denHeatRewardPct(uint8_t heat) { return (uint16_t)(100 + DEN_HEAT_XP_STEP * heat); }

// What a rank unlocks.
enum : uint8_t { DU_NONE, DU_STORY, DU_PARTNERS, DU_CHARM, DU_DUST, DU_REROLL };
struct DenRankRow {
  uint32_t xp;      // total XP to reach it
  uint8_t kind;
  uint16_t arg;     // STORY: its row; PARTNERS: the highest dex; CHARM: its id
};
extern const DenRankRow DEN_RANK_TBL[DEN_RANKS];

struct DenMeta {
  uint32_t xp = 0;
  uint32_t started = 0;      // runs started: the next run's number is this + 1
  uint32_t logged = 0;       // the last run whose end was counted
  uint16_t runs = 0, wins = 0;
  uint16_t heatWon = 0;      // a bit per Heat won
  uint32_t typeClears = 0;   // a bit per partner TYPE that has won a run
  uint16_t alphas = 0, bosses = 0;
  uint16_t bestHit = 0;      // the journal's best hit: damage, by whom, with what
  uint16_t bestHitDex = 0;
  uint8_t bestHitMv = 0;
  uint8_t deepest = 0;       // depth (denDepth()) of the deepest run
  uint8_t dailyBest = 0;     // ...and of the deepest Daily Dive ever
  uint32_t diveDay = 0xFFFFFFFFu;   // the day of the last Daily Dive
  uint8_t diveDepth = 0;     // ...how deep it went
  bool diveWon = false;
};

extern DenMeta gDenMeta;

// The rank (0-based) `xp` reaches, and whether rank `rank` has row `i`'s unlock.
uint8_t denRankFor(uint32_t xp);
inline bool denRankHas(uint8_t rank, uint8_t i) { return i <= rank; }
// The unlocks a run at `rank` has, asked by the run itself.
bool denStoryOpen(uint8_t rank, uint8_t story);
bool denCharmOpen(uint8_t rank, uint8_t charm);
int16_t denPartnerDexMax(uint8_t rank);
uint16_t denStartDust(uint8_t rank);
uint8_t denFreeRerolls(uint8_t rank);
// The highest Heat a run may start at: one above the highest won (0 to begin).
uint8_t denHeatOpen(const DenMeta &m);
// The Daily Dive's seed for `day`: the same for every player.
uint32_t denDailySeed(uint32_t day);
bool denDailyOpen(const DenMeta &m, uint32_t day);

// What one run is worth (fork_denrun.h's DenRun, passed in pieces so this
// file needs nothing of it).
struct DenRunSummary {
  uint32_t runNo = 0;
  uint8_t heat = 0;
  bool daily = false;
  uint32_t day = 0;          // a Daily Dive's day
  bool won = false;
  uint8_t depth = 0;         // denDepth()
  uint8_t alphas = 0, bosses = 0;
  uint8_t partnerType = 0;   // the partner's first type, + 1 (0: none picked)
  uint16_t bestHit = 0, bestHitDex = 0;
  uint8_t bestHitMv = 0;
};
uint32_t denRunXp(const DenRunSummary &s);
// Counts the run's end ONCE (its number must be the next not logged) and
// saves. False if it was already counted. `xpOut` gets what it earned.
bool denMetaLog(const DenRunSummary &s, uint32_t *xpOut = nullptr);
// A run begins: its number, and (a Daily Dive) today's attempt spent. Saves.
uint32_t denMetaStart(bool daily, uint32_t day);

void denMetaBegin();
bool denMetaSave();
uint16_t denMetaEncode(const DenMeta &m, uint8_t *buf, size_t cap, uint32_t generation);
bool denMetaDecode(const uint8_t *buf, uint16_t n, DenMeta &out);
#define DEN_META_MAGIC   0x4D445054u   // "TPDM"
#define DEN_META_VERSION 1
#define DEN_META_CAP     256

// Prints rank, Heat and the journal (the serial console's DEN META).
void denMetaPrint();
