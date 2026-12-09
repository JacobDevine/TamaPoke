#pragma once
#include <stdint.h>
#include "battle.h"
#include "fork_adv.h"

// The Deep Den's fight: ONE of yours against ONE foe, with a bench to swap
// to (android/ROGUELIKE_PLAN.md section 5, build-order phase 2). Fork-only;
// the board never builds a DenFight.
//
// It keeps the raid's fight rules (fork_adv.h 12m) and asks the SAME functions
// for them, never its own copy (CLAUDE.md trap 1):
//
//  - INTENTS. The foe chooses its action a turn ahead, and an alpha shows the
//    one after it as well. The next turn plays exactly intent[0]. A SWAP
//    re-aims it at the newcomer with the same move; a BREAK crosses it out.
//  - STALE and COOLDOWNS, per creature: raidStaleFor(), raidReadyFor(),
//    raidUsedMove(). A creature that swaps out comes back fresh (no streak).
//    One Den rule on top: STALE needs a choice, so a creature with no OTHER
//    ready damaging move hits in full with the one it has.
//  - SHIELDS (alphas): raised at HP barriers; while any stand, no damage gets
//    through, raidShieldBreak() decides how many a hit breaks. Breaking the
//    last one STUNS the foe (its next action is lost) and EXPOSES it: your
//    hits do +50% until the end of the turn after the break.
//
// New here:
//
//  - GUARD: the active creature braces. Goes first; the foe's hits this turn
//    deal 25%. DEN_GUARDS a fight per creature.
//  - SWAP: goes first; the incoming creature takes the foe's intended move.
//    The threat word for each bench creature is denThreatFor(), worked out
//    with the same battleDamage() the hit will use.
//  - A knocked-out active creature is replaced by a FREE swap (DEN_REPLACE):
//    the player picks who comes in, and no turn passes.
//
// The foe never stales or cools down: it is the puzzle, not the player.
//
// PURE apart from battleAct()'s own dice and aiChooseMove(): every Den roll
// (speed ties) comes from the RaidRoll passed in.

#define DEN_TEAM        4
#define DEN_GUARDS      1     // per creature per fight
#define DEN_GUARDS_MAX  4     // ...with every extra a charm or trait can add
#define DEN_GUARD_PCT   25    // share of a hit a guard lets through
#define DEN_EXPOSE_PCT  150   // your hits on a foe just BROKEN
#define DEN_INTENTS     2     // this turn, and (alphas) the one after
#define DEN_EVENTS_MAX  12

enum : uint8_t { DEN_ON, DEN_REPLACE, DEN_WON, DEN_LOST };
enum : uint8_t { DEN_ACT_MOVE, DEN_ACT_GUARD, DEN_ACT_SWAP };

// Run-long boosts: the run's charms and its partner's trait
// (fork_denloot.h), folded into the numbers the fight reads. Neutral by
// default, so a fight begun without them (the console's DEN FIGHT) plays as
// before. Every one is applied in ONE place below, and the screen's numbers
// (denMovePct(), denThreatFor()) ask the same functions the hits use.
struct DenMods {
  uint8_t typePct[TYPE_COUNT];   // your moves of a type, in percent
  uint8_t physPct = 100;         // your physical moves
  uint8_t specPct = 100;         // your special moves
  uint8_t sePct = 100;           // your super-effective hits
  uint8_t orbPct = 100;          // LIFE ORB: every damaging move of yours...
  uint8_t orbCost = 0;           // ...costs the user this % of its max HP a landed hit
  uint8_t bellDiv = 0;           // SHELL BELL: heal 1/n of the damage dealt
  uint8_t leftovers = 0;         // the active creature heals this % of max a turn
  bool quick = false;            // QUICK CLAW: you act first on a fight's first turn
  bool sash = false;             // FOCUS SASH: once a fight per creature, a KO from full leaves 1 HP
  uint8_t helmetDiv = 0;         // ROCKY HELMET: a foe that hurts you loses 1/n of its max
  uint8_t evioPct = 100;         // hits taken by a creature that can still evolve
  uint8_t specTakenPct = 100;    // special hits taken
  uint8_t seTakenPct = 100;      // super-effective hits taken
  uint8_t takenPct = 100;        // every hit taken
  uint8_t guards = 0;            // extra GUARDs per creature per fight
  uint8_t sitrus = 0;            // once a fight per creature: hit under half, heal this %
  uint8_t koHeal = 0;            // the foe falling heals the team this %
  DenMods() { for (uint8_t &p : typePct) p = 100; }
};

struct DenMon {
  Combatant mon;
  uint8_t cool[MOVE_SLOTS] = { 0, 0, 0, 0 };
  uint8_t lastMv = 0, streak = 0;
  uint8_t guards = DEN_GUARDS;
  bool sashUsed = false;      // FOCUS SASH spent this fight
  bool sitrusUsed = false;    // SITRUS BERRY eaten this fight
  bool present() const { return mon.dex != 0; }
};

struct DenFoe {
  Combatant mon;
  bool alpha = false;        // shows intent[1]; carries shields
  bool smart = false;        // aiChooseMove()'s hard mode
  uint8_t shields = 0;       // standing now
  uint8_t shieldsMax = 0;    // raised at each barrier
  uint8_t barrier = 0;       // index of the next barrier to cross
  uint8_t barrierPct[RAID_BARRIERS_MAX] = { 0, 0, 0 };
  bool stunned = false;      // loses its next action (a BREAK)
  uint8_t exposed = 0;       // turn-ends left in which your hits do +50%
  RaidIntent intent[DEN_INTENTS];   // target is unused: always the active creature
};

struct DenFight {
  DenMon team[DEN_TEAM];
  uint8_t active = 0;
  DenFoe foe;
  uint8_t state = DEN_ON;
  uint16_t turn = 0;
  uint8_t koCount = 0;       // your creatures knocked out this fight (hearts, phase 3)
  DenMods mods;              // not saved: the run rebuilds them from its charms
};

// What one action did. `mine` says which side acted.
struct DenEvent {
  bool mine = false;
  uint8_t who = 0;           // mine: the team slot that acted (or swapped OUT)
  TurnLog log;
  bool guard = false;        // mine: braced
  bool swapIn = false;       // mine: team slot `to` came in
  uint8_t to = 0;
  bool guarded = false;      // the foe's hit landed on a guard
  bool sash = false;         // a FOCUS SASH left 1 HP
  uint16_t healed = 0;       // HP a charm gave back after this action (SHELL BELL,
                             // SITRUS BERRY, LEFTOVERS, a KO's heal on the active)
  uint16_t charmHurt = 0;    // HP a charm took: LIFE ORB from yours, ROCKY HELMET from the foe
  bool endTurn = false;      // burn / poison chip on `who`'s side (log from battleEndTurn)
  bool stunned = false;      // the foe lost this action to a BREAK
  bool shielded = false;     // the hit landed on shields
  uint8_t shieldsBroken = 0;
  bool barrier = false;      // the hit raised shields
  bool broke = false;        // the hit broke the last shield: STUN + EXPOSE
  uint8_t dmgPct = 100;      // mine: the share of its damage the hit dealt
  // The state the moment this event is over, for a screen playing it back.
  uint16_t myHp = 0, foeHp = 0;
  uint8_t shieldsAfter = 0;
};
struct DenTurn {
  DenEvent ev[DEN_EVENTS_MAX];
  uint8_t n = 0;
};

// A fresh fight: the team (up to DEN_TEAM, empty dex = no creature) and the
// foe, already built. `alpha` gives it shields (`shields` raised at each of
// `barrierPct`, descending, 0 ends) and the second intent. The first live
// team member leads. The foe plans its first turn at once.
void denBegin(DenFight &f, const Combatant team[], uint8_t n, const Combatant &foe,
              bool smart, RaidRoll roll = nullptr, const DenMods *mods = nullptr);
void denMakeAlpha(DenFight &f, uint8_t shields, const uint8_t barrierPct[RAID_BARRIERS_MAX],
                  RaidRoll roll = nullptr);

// --- what the screen asks ---
// The active creature is mid wind-up or recharging: its turn is forced, and
// only DEN_ACT_MOVE (any slot) is legal.
bool denLocked(const DenFight &f);
// Each of these is the rule the action itself checks (denAct refuses what
// they refuse), so a button that is lit can always be pressed.
bool denCanMove(const DenFight &f, uint8_t slot);
bool denCanGuard(const DenFight &f);
bool denCanSwap(const DenFight &f, uint8_t to);
// The share of its damage `slot` would deal now: STALE, +50% on an exposed
// foe, and the charms. Capped at 255 (Combatant::dmgPct is a byte).
uint8_t denMovePct(const DenFight &f, uint8_t slot);
// The share of its damage the foe's `mv` deals to team slot `i`: the
// defensive charms, before any GUARD.
uint8_t denTakenPct(const DenFight &f, uint8_t i, uint8_t mv);
// The threat word of the foe's intent[0] against team slot `i` as it stands
// (the active creature, or a bench creature that would swap in).
// THREAT_LIGHT for an intent that is not a damaging move.
uint8_t denThreatFor(const DenFight &f, uint8_t i);

// --- stat changes (plan 5.8): the chips and the STATS sheet read these ---
struct DenChip { uint8_t stat = 0; int8_t stage = 0; };
// The (up to) two largest stage changes on `c`, largest first, ties in stat
// order. Returns how many.
uint8_t denStatChips(const Combatant &c, DenChip out[2]);
// The multiplier a stage gives, in percent (stagedStat()'s, so 2 = 200).
uint16_t denStagePct(int8_t stage);

// --- acting ---
// One turn: a move slot, a GUARD, or a SWAP to team slot `arg`. In
// DEN_REPLACE only a swap is legal, and it takes no turn. False (nothing
// happens) if the action is not legal.
bool denAct(DenFight &f, uint8_t kind, uint8_t arg, DenTurn &out, RaidRoll roll = nullptr);
// The number of team creatures still standing.
uint8_t denAlive(const DenFight &f);

// The serial console's DEN commands (phase 2's way in, before any screen):
//   DEN FIGHT <dex> [lvl] [ALPHA]   a fight against <dex>; your team is `team`
//                                   (the live pet, then the party), all at lvl
//   DEN MOVE <1-4> | DEN GUARD | DEN SWAP <1-4> | DEN   act, or just print it
// Prints the turn and the fight as the screen would show it. True if `line`
// was a DEN command (it then also printed DONE).
bool denSerial(const char *line, const int16_t *team, uint8_t n);
// The fight as the console shows it, and one turn of it (the run's console
// prints with these too, fork_denrun.h).
void denPrint(const DenFight &f);
void denPrintTurn(const DenFight &f, const DenTurn &t);
