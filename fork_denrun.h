#pragma once
#include <stddef.h>
#include <stdint.h>
#include "fork_den.h"
#include "fork_denloot.h"
#include "fork_denevent.h"
#include "fork_denmeta.h"

// The Deep Den's RUN: the map, the partner, levels, hearts, the camp, and the
// saved record (android/ROGUELIKE_PLAN.md section 4 and 9, build-order phase
// 3). The fight itself is fork_den.h; this file decides who fights whom, and
// what is left of the team afterwards. Fork-only: nothing here runs unless
// forkFeatures() is on, and the board never sees it.
//
// A run is a small state machine over one global record, `gDen`:
//
//   PARTNER  pick one of three first forms; it is the whole team at first
//   MAP      pick the next node: any on floor 1 of a layer, then only those
//            the node you stand on links to; after floor 8, the layer's boss
//   FIGHT    a 1v1 Den fight (denAct()) against the node's foe
//   SPOILS   you won: draft ONE of three cards (the foe as a recruit, a move,
//            a charm), REROLL them for dust, or SKIP for dust
//   CAMP     one action: REST (everyone +40%), EVOLVE one creature, TUTOR a
//            move from its own learnset, or DIG for dust
//   MART     Kecleon's: buy with dust, or STEAL one ware and likely fight
//   EVENT    a story card (fork_denevent.h): take one of its options; some
//            start a fight, which then ends like any other
//   OVER     the run ended, won or lost: keep ONE creature, or none
//
// Each layer is DEN_FLOORS rows of 2-4 nodes, then a boss. Floor 1 is always
// a FIGHT and floor 8 always a CAMP; a CAMP never links to another CAMP, nor a
// MART to a MART; every layer has a MART; ALPHAs (a stronger foe with shields
// and rare spoils) never stand on floors 1-2; EVENTs (story cards) stand
// on floors 2-7. Every node links to 1-2 nodes on
// the next floor, links never cross, and every node is reachable from floor
// 1, so every path reaches the boss (denmap_test).
//
// DUST is the run's own money, lost when it ends: from every won fight (more
// from alphas and bosses), a skipped draft and a camp's DIG; spent at the mart
// and on rerolls. CHARMS (fork_denloot.h) are held by the team, up to
// DEN_CHARMS_MAX, and the partner brings a TRAIT that works like one.
//
// LEVELS. The team starts at DEN_START_LEVEL and every creature gains
// DEN_FLOOR_LEVELS for every FLOOR it walks onto, whatever the node holds,
// fainted or not (as a Mystery Dungeon partner grows on the way down, so an
// event or a camp is as good for growth as a fight). Beating a boss gives
// DEN_BOSS_LEVELUP more, and winning any fight one more to a creature below
// the foe's level (DEN_CATCH_UP). Foes follow the FLOOR
// (denFoeLevel()), never the team, so falling behind is felt. A level up keeps
// the moves; a move newly unlocked at a level fills an EMPTY slot, and with
// four already known it waits in the LEARN queue (denLearnNext()) for the
// player to replace one or let it go, as the main game's level-up prompt does.
//
// MOVES. A creature only ever learns what denCanLearn() allows: its learnset
// and its earlier forms', each behind its unlock level (TMs at 40) -- the main
// game's move picker's rule. The draft's move cards, Kecleon's discs and a
// camp's TUTOR all ask it, and the draft only rolls a move someone can learn.
//
// HEARTS. A fight costs ONE heart when the first of yours is knocked out in
// it (recoil included), and no more however many follow. A
// knocked-out creature sits at 0 HP until the next CAMP, where it comes back at
// DEN_REVIVE_PCT before the camp's own action. Every step onto a node heals
// the creatures still standing DEN_WALK_PCT. A lost fight (everyone down)
// revives the team at DEN_REVIVE_PCT and the run goes on past that node; a
// lost BOSS fight is fought again; a fight WON with nobody left standing gets
// the team up the same way. The knockout that spends the last heart ends the
// run at once.
//
// SEEDED. Everything rolled (partners, maps, foes, bosses, and the dice inside
// each fight turn) comes from the run's seed and WHERE it is rolled, never
// from the order things happened in. So a killed app cannot reroll anything,
// the same seed always draws the same map (the Daily Dive, phase 7), and a run
// resumed from its record plays out exactly as one never interrupted
// (denrun_test).
//
// SAVED AFTER EVERY STEP AND EVERY TURN in its own record, `denA` / `denB`,
// as `advA` is, because Android kills apps. One free run a day (its own day,
// kept through the end of a run), then ADV_RUN_PRICE coins: the caller pays.

#define DEN_LAYERS       3
#define DEN_BOSS_PHASES  2     // a layer boss's phases (Heat raises it later)
#define DEN_THEME_PCT    60    // a wild foe comes from its layer's types this often
#define DEN_WX_FLOOR_PCT 30    // a floor (2-8) has its layer's weather this often
#define DEN_BOSS_TYPE2_FLOOR 5 // the boss's second type shows from this floor (index; floor 6)
#define DEN_THEME_TYPES  3
#define DEN_FLOORS       8     // rows before each layer's boss
#define DEN_COLS         4     // nodes a row holds at most
#define DEN_COLS_MIN     2
#define DEN_HEARTS       4
#define DEN_FIGHT_HEARTS 1     // the most hearts one fight can cost
#define DEN_PARTNERS     3
#define DEN_START_LEVEL  12
#define DEN_REVIVE_PCT   25
#define DEN_REST_PCT     40
#define DEN_WALK_PCT     15    // every step onto a node heals the standing this much
#define DEN_RECRUIT_LAG  2     // a recruit joins this far below the team's best (or at its own level)
#define DEN_CATCH_UP     1     // extra level a win for a creature below the foe's level
#define DEN_FLOOR_LEVELS 1     // levels for every floor walked onto
#define DEN_BOSS_LEVELUP 2     // levels for beating a boss
#define DEN_CAMP_PCT     15    // a floor (2-7) node is a CAMP this often
#define DEN_BOSS_HP_PCT  100
#define DEN_BOSS_SHIELDS 3
#define DEN_BOSS_HEARTS  1     // hearts a beaten boss gives back (up to DEN_HEARTS)
#define DEN_BOSS_LEVELS  2     // a boss is this far above its floor
#define DEN_FOE_LAG      6     // floor 1's foes are this far below DEN_START_LEVEL...
#define DEN_FOE_RAMP     34    // ...and climb this many levels to the last floor
#define DEN_BST_BASE      260   // a foe's base stat total may reach this + 8 a level
#define DEN_BST_BOSS      300   // ...and a boss's this + 8 a level
#define DEN_BST_PER_LEVEL 8
// A partner's base stat total is at least this. Stats here are base + level
// (pet.cpp calcStat()), so the SPECIES decides an early fight far more than a
// level does: a TYROGUE (210) lost to a FRIGIBAX (320) six levels below it.
#define DEN_PARTNER_BST  270
#define DEN_EVO_MAX      8     // branches a creature may evolve into (EEVEE's 8)
#define DEN_AT_ENTRANCE  0xFF  // `floor` before the first node of a layer
#define DEN_KEEP_NONE    0xFF

#define DEN_MART_PCT     10    // a floor (2-7) node is a MART this often...
#define DEN_ALPHA_PCT    12    // ...and (floors 3-7) an ALPHA this often
#define DEN_ALPHA_LEVELS 2     // an alpha is this far above its floor
#define DEN_ALPHA_HP_PCT 150
#define DEN_ALPHA_SHIELDS 2
#define DEN_KECLEON_LEVELS 4   // a thief's Kecleon is this far above its floor
#define DEN_CHARMS_MAX   8
#define DEN_CARDS        3
#define DEN_DUST_FIGHT   10    // a won fight: this + DEN_DUST_LAYER a layer...
#define DEN_DUST_LAYER   4
#define DEN_DUST_ALPHA   2     // ...times this for an alpha
#define DEN_DUST_BOSS    40    // a boss: this + 10 a layer
#define DEN_SKIP_DUST    20
#define DEN_DIG_DUST     30    // a camp's DIG: this + 10 a layer
#define DEN_REROLL_DUST  15    // a draft's first reroll; each one after +DEN_REROLL_STEP
#define DEN_REROLL_STEP  10
#define DEN_TUTOR_MAX    16
#define DEN_LEARN_MAX    8     // level-up moves waiting for an answer
#define DEN_LEARN_SKIP   0xFF  // denLearnAnswer(): let the move go

// Node kinds. APPEND-ONLY: a saved map stores them raw.
enum : uint8_t { DN_NONE, DN_FIGHT, DN_CAMP, DN_ALPHA, DN_MART, DN_EVENT, DN_KINDS };
// Phases, stored raw. DR_SPOILS took phase 3's DR_RECRUIT's place (4): that
// record never left its branch.
enum : uint8_t { DR_IDLE, DR_PARTNER, DR_MAP, DR_FIGHT, DR_SPOILS, DR_CAMP, DR_OVER, DR_MART, DR_EVENT, DR_PHASES };
enum : uint8_t { DEN_CAMP_REST, DEN_CAMP_EVOLVE, DEN_CAMP_TUTOR, DEN_CAMP_DIG };
// Draft cards, stored raw.
enum : uint8_t { DC_NONE, DC_RECRUIT, DC_MOVE, DC_CHARM, DC_KINDS };

struct DenCard {
  uint8_t kind = DC_NONE;
  uint16_t id = 0;     // RECRUIT: the foe's dex (gDen.foe is the creature); MOVE: the move; CHARM: the charm
};

struct DenNode {
  uint8_t kind = DN_NONE;
  uint8_t next = 0;   // a bit per column of the floor above it (floor 8: the boss)
};

// A team creature between fights: who it is (to rebuild it on a level up or
// an evolution) and the state it carries (level, moves, HP).
struct DenMember {
  AdvMon m;           // species, IVs, shiny; form unused for now
  Combatant c;        // level, moves and HP; no stages or ailments between fights
  bool present() const { return m.dex != 0; }
};

// A move a level up unlocked for a member with four moves already: it waits
// for the player. `dex` is who it was for, so a recruit that took the slot
// since is not asked about its predecessor's move.
struct DenLearn {
  uint8_t who = 0;
  int16_t dex = 0;
  uint8_t mv = 0;
};

struct DenRun {
  uint8_t phase = DR_IDLE;
  uint32_t seed = 0;
  uint32_t freeDay = 0xFFFFFFFFu;   // the day the last free run was taken
  uint8_t layer = 0;                // 0..DEN_LAYERS-1
  uint8_t floor = DEN_AT_ENTRANCE;  // where you stand: 0..DEN_FLOORS-1, DEN_FLOORS = the boss
  uint8_t col = 0;
  uint8_t hearts = 0;
  bool won = false;                 // OVER: the last boss fell
  AdvMon partner[DEN_PARTNERS];     // PARTNER: the three offered
  DenMember team[DEN_TEAM];         // packed from slot 0; team[0] starts as the partner
  DenNode map[DEN_FLOORS][DEN_COLS];   // this layer's
  uint8_t width[DEN_FLOORS] = {};      // nodes on each floor, from column 0
  AdvMon boss;                      // this layer's, shown on the map from the start
  AdvMon foe;                       // FIGHT / RECRUIT: this node's
  uint8_t foeLevel = 0;
  uint16_t fightNo = 0;             // fights started this run: salts each fight's dice
  uint16_t fightsWon = 0;
  DenFight fight;                   // FIGHT
  uint16_t dust = 0;
  uint8_t trait = 0;                // the partner's (fork_denloot.h), 0 = none
  uint8_t charms[DEN_CHARMS_MAX] = {};   // packed from slot 0, no repeats
  DenCard card[DEN_CARDS];          // SPOILS: this draft's
  uint8_t rerolls = 0;              // SPOILS: rerolls bought for this draft
  DenWare ware[DEN_WARES];          // MART: this one's shelf
  uint8_t story = 0;                // EVENT (and a fight it started): DEN_STORIES' row
  uint8_t prize = 0;                // ...the charm it holds (0: none left to give)
  uint8_t gift = 0;                 // ...and the common charm a gift gives
  uint32_t seen = 0;                // a bit per story met this run: none repeats until all have
  // Phase 7: the Heat it was started at, a Daily Dive, the explorer rank it
  // was started with (its unlocks hold for the whole run, whatever the meta
  // record does meanwhile), and what the journal and the XP will read.
  uint8_t heat = 0;
  bool daily = false;
  uint8_t rank = DEN_RANK_ALL;
  uint32_t runNo = 0;               // gDenMeta.started when it began; 0: not counted
  uint8_t alphas = 0;               // alphas (Kecleon, a story's fight) beaten
  uint8_t bosses = 0;               // layer bosses beaten
  uint8_t freeRerolls = 0;          // left this run (an explorer rank's)
  uint16_t bestHit = 0, bestHitDex = 0;
  uint8_t bestHitMv = 0;
  DenLearn learn[DEN_LEARN_MAX];    // the LEARN queue, oldest first
  uint8_t learnN = 0;
};

// What taking an event's option did, for a screen to narrate.
struct DenOutcome {
  bool lucky = false;     // a snatch or a bet that came off
  int32_t dust = 0;       // dust won (or lost, below 0)
  uint8_t got = 0;        // a charm gained
  uint8_t lost = 0;       // a charm washed away
  uint8_t hurt = 0;       // a bit per team member that lost HP
  bool fight = false;     // it started a fight (the run is in FIGHT)
};

extern DenRun gDen;

// --- the dice ---
// A roll from the run's seed and a place: the same (seed, a, b, c, d) always
// gives the same stream, whatever happened before.
struct DenRng {
  uint32_t s;
  DenRng(uint32_t seed, uint32_t a, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0);
  uint32_t next();
  uint32_t below(uint32_t n);   // 0..n-1; 0 for n <= 1
};

// --- the layers (phase 6) ---
// Each layer has a THEME: DEN_THEME_TYPES types its wild foes come from
// DEN_THEME_PCT of the time and its boss always (if any can be the boss at
// its level), a NAME, and a WEATHER that some of its floors have, shown on
// the map. MOSSY HOLLOW (GRASS, BUG, POISON; RAIN), CRYSTAL VEIN (ROCK,
// STEEL, ICE; SANDSTORM), EMBER CORE (FIRE, DRAGON, DARK; SUN).
struct DenLayer {
  uint16_t name;                    // an FStrId
  uint8_t types[DEN_THEME_TYPES];
  uint8_t weather;
};
extern const DenLayer DEN_LAYER_TBL[DEN_LAYERS];
// Whether `dex` has one of the layer's types.
bool denThemeHas(uint8_t layer, int16_t dex);
// A floor's weather (DEN_WX_NONE on floor 1 and at the boss), from the seed
// alone, so the map can show it before you walk there.
uint8_t denFloorWeather(uint32_t seed, uint8_t layer, uint8_t floor);
// How many of the boss's types the map shows: the first from the start, the
// second from floor DEN_BOSS_TYPE2_FLOOR + 1.
uint8_t denBossTypesShown(const DenRun &r);
// The HP barriers of a boss with `phases` phases, descending, 0 ends:
// 2 -> 50; 3 -> 67, 34.
void denBossBarriers(uint8_t phases, uint8_t out[RAID_BARRIERS_MAX]);

// --- the pieces, for the screens and the tests ---
// A layer's map from the seed alone: every rule above holds for every seed.
void denMakeMap(uint32_t seed, uint8_t layer, DenNode map[DEN_FLOORS][DEN_COLS],
                uint8_t width[DEN_FLOORS]);
// The foes' level on a floor (DEN_FLOORS: the boss) of a layer.
uint8_t denFoeLevel(uint8_t layer, uint8_t floor);
// The base stat total a foe (or a boss) at `lvl` may have; denrun_test
// checks every foe rolled keeps to it.
uint16_t denBstCap(uint8_t lvl, bool boss);
// A first form fit to be a partner: it evolves, it is no legendary or
// mythical, nobody evolves into it, it can be drawn and can attack at
// DEN_START_LEVEL.
bool denPartnerOk(int16_t dex);
// Where `dex` may evolve to: its own target, EVO_RULES' branches and EEVEE's,
// each drawable. Writes up to `max` into `out` (may be null) and returns how
// many there are.
uint8_t denEvoOptions(int16_t dex, int16_t *out, uint8_t max);
// It evolves in the games, but no form it could become can be drawn (its next
// form has no sprite): it never evolves. Never a partner; a recruit card says so.
bool denEvoDeadEnd(int16_t dex);
// A team creature that has reached its evolution level and has somewhere to go.
bool denCanEvolve(const DenMember &t);

// --- the run ---
uint8_t denTeamCount(const DenRun &r);
// The columns of the next floor you may go to, a bit each. After floor 8 it is
// bit 0: the boss. 0 outside MAP.
uint8_t denChoices(const DenRun &r);
// What starting a run costs today: 0 for the day's free one.
uint32_t denStartCost(uint32_t day);
// Starts a run (none may be on) at `heat`, which must be open
// (denHeatOpen()). Marks the free run taken; the caller pays any price.
// False if a run is on, the Heat is locked or no partner can be found.
bool denStart(uint32_t day, uint32_t seed, uint8_t heat = 0);
// Starts today's DAILY DIVE: denDailySeed(day), Heat 0, every unlock open.
// Once a day (denDailyOpen()); it spends the free run like any start.
bool denStartDaily(uint32_t day);

// --- Heat (phase 7): every rule asks one of these ---
uint8_t denHeartsMax(const DenRun &r);
// The foes' level on `floor` (DEN_FLOORS: the boss) of this run: the curve
// (denFoeLevel()) plus the Heat's levels.
uint8_t denRunFoeLevel(const DenRun &r, uint8_t floor);
// Ware `i`'s price at this run's Heat.
uint16_t denWareCost(const DenRun &r, uint8_t i);
// A camp's REST at this run's Heat (before SOOTHE BELL).
uint8_t denRestPct(const DenRun &r);
// A layer boss's phases, and an alpha's shields.
uint8_t denBossPhases(const DenRun &r, uint8_t layer);
uint8_t denAlphaShields(const DenRun &r);
// The layer map for a Heat: alphas are twice as common, and from floor 2,
// at DH_ALPHAS.
void denMakeMapAt(uint32_t seed, uint8_t layer, uint8_t heat, DenNode map[DEN_FLOORS][DEN_COLS],
                  uint8_t width[DEN_FLOORS]);
// What the run is worth to the meta record (fork_denmeta.h).
DenRunSummary denSummary(const DenRun &r);
// How deep a run has gone: floors walked over every layer, the bosses counted
// as floors (27 for a clear).
uint8_t denDepth(const DenRun &r);
bool denPickPartner(uint8_t i);
// MAP: walk to column `col` of the next floor (0 for the boss).
bool denGo(uint8_t col);
// FIGHT: one action (fork_den.h's denAct()), then the run moves on if the
// fight ended: RECRUIT, MAP, the next layer, or OVER.
bool denRunAct(uint8_t kind, uint8_t arg, DenTurn &out);
// SPOILS: take card `i`. A RECRUIT goes into team slot `who` (the team count
// for an empty slot, or a member it replaces); a MOVE into move slot `slot`
// of team member `who` (one it does not know already); a CHARM needs room.
bool denTake(uint8_t i, uint8_t who = 0, uint8_t slot = 0);
// SPOILS: none of them, for DEN_SKIP_DUST.
bool denSkip();
// SPOILS: three new cards (the recruit stays) for denRerollCost() dust.
bool denReroll();
uint16_t denRerollCost(const DenRun &r);
// The level a recruit joins at: its foe's, or DEN_RECRUIT_LAG below the
// team's best, whichever is higher.
uint8_t denRecruitLevel(const DenRun &r);
// CAMP: DEN_CAMP_REST; DEN_CAMP_EVOLVE team member `who` into option `opt`
// of denEvoOptions(); DEN_CAMP_TUTOR `who` option `opt` of denTutorOptions()
// into move slot `slot`; or DEN_CAMP_DIG.
bool denCamp(uint8_t kind, uint8_t who = 0, uint8_t opt = 0, uint8_t slot = 0);
// Every move `dex` can know at `lvl`: its learnset and its earlier forms',
// each behind moveUnlockLevel(). The sketch's learnableFor() is the same rule
// (denscreen_test holds them equal). Up to `max` into `out`; returns how many.
uint8_t denLearnable(int16_t dex, uint8_t lvl, uint8_t *out, uint8_t max);
// Whether team creature `t` may learn `mv` now (known or not).
bool denCanLearn(const DenMember &t, uint8_t mv);
// Whether member `who` could take move `mv` (from a card, a disc or a tutor):
// present, able to learn it, and not knowing it already.
bool denCanTeach(const DenRun &r, uint8_t who, uint8_t mv);
// The LEARN queue's head, dropping any that no longer apply (the member was
// replaced, learnt it meanwhile); null when nothing waits.
const DenLearn *denLearnNext();
// Answers the head: replace move slot `slot`, or DEN_LEARN_SKIP to let it go.
bool denLearnAnswer(uint8_t slot);
// The moves a camp's TUTOR offers `t`: denLearnable() at its level, less
// what it knows. With `out` null it only counts them, whatever `max`. Up to `max` into `out` (may be null); returns how many.
uint8_t denTutorOptions(const DenMember &t, uint8_t *out, uint8_t max);
// MART: buy ware `i` (`who` / `slot` as denTake() for a move disc; `who` for
// a candy or a potion). False if it is sold, unaffordable or of no use.
bool denBuy(uint8_t i, uint8_t who = 0, uint8_t slot = 0);
// MART: take ware `i` for nothing, once. Kecleon notices DEN_STEAL_SEEN times
// in DEN_STEAL_OF (seeded by the place) and you fight it as an alpha;
// either way the mart is closed to you after.
bool denSteal(uint8_t i, uint8_t who = 0, uint8_t slot = 0);
// MART: back to the map.
bool denLeave();
// EVENT: whether option `i` of the story may be taken (`arg` as denChoose()).
bool denOptionOpen(const DenRun &r, uint8_t i, uint8_t arg = 0);
// EVENT: the team member a TEAM ONLY option names (the first standing one
// of its type), or DEN_KEEP_NONE.
uint8_t denOptionWho(const DenRun &r, uint8_t i);
// EVENT: option `i`'s label and description, filled in, in the current
// language. A TEAM ONLY label names the member who would take it, or, when
// nobody can, the TYPE it needs (so the player learns what to bring).
void denOptionText(const DenRun &r, uint8_t i, char *label, size_t labelCap, char *desc, size_t descCap);
// EVENT: the charm option `i` gives (its description's %s), or 0.
uint8_t denOptionCharm(const DenRun &r, uint8_t i);
// EVENT: take option `i`. `arg` is the charm slot a BATHE washes away.
// Rolls are seeded by the place and the option, so quitting cannot reroll
// a coin.
bool denChoose(uint8_t i, uint8_t arg = 0, DenOutcome *out = nullptr);
// Whether ware `i` could be bought (or stolen) now for `who` / `slot`,
// leaving dust aside: the rule denBuy() itself checks.
bool denWareUsable(const DenRun &r, uint8_t i, uint8_t who, uint8_t slot);
// The charms held, and the fight's numbers from them and the trait.
uint8_t denCharmCount(const DenRun &r);
DenMods denRunMods(const DenRun &r);
// `base` dust after the AMULET COIN (and PICKUP).
uint16_t denDustFor(const DenRun &r, uint16_t base);
// Give up: straight to OVER, as a loss.
bool denForfeit();
// OVER: the run ends. The caller banks the creature it keeps FIRST (from
// gDen.team), so a cut between the two can never lose it.
bool denFinish();

// The record. denRunBegin() opens its handle and loads it (nothing unless
// forkFeatures()); denRunSave() writes the next slot.
void denRunBegin();
bool denRunSave();
uint16_t denEncode(const DenRun &r, uint8_t *buf, size_t cap, uint32_t generation);
bool denDecode(const uint8_t *buf, uint16_t n, DenRun &out);
#define DEN_MAGIC    0x4E445054u   // "TPDN"
#define DEN_VERSION  6
#define DEN_BLOB_CAP 2048
// Phase 6's block (the fight's weather and its boss: weather boss maxMv
// phaseWx charge pad) is the record's LAST, after phase 5's event block. A
// record without it reads as a fight in clear weather against no boss.
#define DEN_BOSS_B   6
// Phase 7's block (heat daily rank alphas bosses freeRerolls bestHitMv pad |
// u32 runNo | u16 bestHit bestHitDex) follows phase 6's. A record without it
// reads as a Heat 0 run with every unlock, one the meta record never counts.
#define DEN_META_B   16
// The LEARN queue's block (count | per entry: who mv u16 dex) follows phase
// 7's. A record without it has nothing waiting.
#define DEN_LEARN_B  (1 + DEN_LEARN_MAX * 4)

// The serial console's DEN RUN commands (phase 3's way in, before a screen):
//   DEN RUN START [seed] [HEAT n] | DEN RUN DAILY | DEN META
//   DEN RUN PARTNER <1-3> | DEN RUN GO <col 1-4>
//   DEN RUN MOVE <1-4> | DEN RUN GUARD | DEN RUN SWAP <1-4>
//   DEN RUN TAKE <card 1-3> [who 1-4] [slot 1-4] | DEN RUN SKIP | DEN RUN REROLL
//   DEN RUN CAMP REST | DEN RUN CAMP EVOLVE <who 1-4> [option 1-8]
//   DEN RUN CAMP TUTOR <who> <option> <slot> | DEN RUN CAMP DIG
//   DEN RUN BUY <ware 1-6> [who] [slot] | DEN RUN STEAL <ware> [who] [slot] | DEN RUN LEAVE
//   DEN RUN PICK <option 1-4> [charm 1-8]
//   DEN RUN LEARN <slot 1-4> | DEN RUN LEARN SKIP   (a level-up move waiting)
//   DEN RUN QUIT | DEN RUN            (DEN RUN KEEP is the sketch's: it banks)
// `day` is today, for the free run. True if `line` was one (it then also
// printed DONE).
bool denRunSerial(const char *line, uint32_t day);
// Prints the run as a screen would show it.
void denRunPrint();
