#pragma once
#include <stddef.h>
#include <stdint.h>
#include "fork_den.h"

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
//   RECRUIT  you won an ordinary fight: take the foe into the team, or not
//   CAMP     one action: REST (everyone +40%), or EVOLVE one creature
//   OVER     the run ended, won or lost: keep ONE creature, or none
//
// Each layer is DEN_FLOORS rows of 2-4 nodes, then a boss. Floor 1 is always
// a FIGHT and floor 8 always a CAMP; a CAMP never links to another CAMP. Every
// node links to 1-2 nodes on the next floor, links never cross, and every node
// is reachable from floor 1, so every path reaches the boss (denmap_test).
//
// LEVELS. The team starts at DEN_START_LEVEL and every creature gains one
// level a won fight (two for a boss), fainted or not. Foes follow the FLOOR
// (denFoeLevel()), never the team, so falling behind is felt. A level up keeps
// the moves; a move newly unlocked fills an EMPTY slot only (the replace prompt
// comes with the move draft, phase 4).
//
// HEARTS. Every knockout of one of yours costs a heart, recoil included. A
// knocked-out creature sits at 0 HP until the next CAMP, where it comes back at
// DEN_REVIVE_PCT before the camp's own action. A lost fight (everyone down)
// revives the team at DEN_REVIVE_PCT and the run goes on past that node; a
// lost BOSS fight is fought again. The knockout that spends the last heart
// ends the run at once.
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
#define DEN_FLOORS       8     // rows before each layer's boss
#define DEN_COLS         4     // nodes a row holds at most
#define DEN_COLS_MIN     2
#define DEN_HEARTS       4
#define DEN_PARTNERS     3
#define DEN_START_LEVEL  12
#define DEN_REVIVE_PCT   25
#define DEN_REST_PCT     40
#define DEN_CAMP_PCT     25    // a floor (2-7) node is a CAMP this often
#define DEN_BOSS_HP_MULT 2
#define DEN_BOSS_SHIELDS 3
#define DEN_BOSS_LEVELS  2     // a boss is this far above its floor
#define DEN_BST_BASE      300   // a foe's base stat total may reach this + 8 a level
#define DEN_BST_BOSS      360   // ...and a boss's this + 8 a level
#define DEN_BST_PER_LEVEL 8
#define DEN_EVO_MAX      8     // branches a creature may evolve into (EEVEE's 8)
#define DEN_AT_ENTRANCE  0xFF  // `floor` before the first node of a layer
#define DEN_KEEP_NONE    0xFF

// Node kinds. APPEND-ONLY: a saved map stores them raw. Spoils, events, the
// mart and loot (phases 4-5) go after DN_CAMP.
enum : uint8_t { DN_NONE, DN_FIGHT, DN_CAMP };
enum : uint8_t { DR_IDLE, DR_PARTNER, DR_MAP, DR_FIGHT, DR_RECRUIT, DR_CAMP, DR_OVER, DR_PHASES };
enum : uint8_t { DEN_CAMP_REST, DEN_CAMP_EVOLVE };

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
// A team creature that has reached its evolution level and has somewhere to go.
bool denCanEvolve(const DenMember &t);

// --- the run ---
uint8_t denTeamCount(const DenRun &r);
// The columns of the next floor you may go to, a bit each. After floor 8 it is
// bit 0: the boss. 0 outside MAP.
uint8_t denChoices(const DenRun &r);
// What starting a run costs today: 0 for the day's free one.
uint32_t denStartCost(uint32_t day);
// Starts a run (none may be on). Marks the free run taken; the caller pays
// any price. False if a run is on or no partner can be found.
bool denStart(uint32_t day, uint32_t seed);
bool denPickPartner(uint8_t i);
// MAP: walk to column `col` of the next floor (0 for the boss).
bool denGo(uint8_t col);
// FIGHT: one action (fork_den.h's denAct()), then the run moves on if the
// fight ended: RECRUIT, MAP, the next layer, or OVER.
bool denRunAct(uint8_t kind, uint8_t arg, DenTurn &out);
// RECRUIT: take the foe into the empty slot (`slot` = the team count), in
// place of team member `slot`, or not at all (DEN_KEEP_NONE).
bool denRecruit(uint8_t slot);
// CAMP: DEN_CAMP_REST, or DEN_CAMP_EVOLVE team member `who` into option `opt`
// of denEvoOptions().
bool denCamp(uint8_t kind, uint8_t who = 0, uint8_t opt = 0);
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
#define DEN_VERSION  1
#define DEN_BLOB_CAP 2048

// The serial console's DEN RUN commands (phase 3's way in, before a screen):
//   DEN RUN START [seed] | DEN RUN PARTNER <1-3> | DEN RUN GO <col 1-4>
//   DEN RUN MOVE <1-4> | DEN RUN GUARD | DEN RUN SWAP <1-4>
//   DEN RUN RECRUIT <slot 1-4> | DEN RUN RECRUIT SKIP
//   DEN RUN CAMP REST | DEN RUN CAMP EVOLVE <who 1-4> [option 1-8]
//   DEN RUN QUIT | DEN RUN            (DEN RUN KEEP is the sketch's: it banks)
// `day` is today, for the free run. True if `line` was one (it then also
// printed DONE).
bool denRunSerial(const char *line, uint32_t day);
// Prints the run as a screen would show it.
void denRunPrint();
