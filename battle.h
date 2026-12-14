#pragma once
#include <Arduino.h>
#include "pet.h"
#include "party.h"
#include "moves.h"

// Turn resolution. Deliberately free of any UI or hardware so the whole thing
// can be simulated headlessly -- see tools/emu.
//
// Integer maths only, like types.h: no floats anywhere on the MCU.

enum : uint8_t { SI_ATK = 0, SI_DEF, SI_SPA, SI_SPD, SI_SPE, SI_COUNT };

// A creature as it exists inside a battle. Built from the live pet or from a
// banked party member; nothing here is ever written back, which is what keeps
// ailments battle-only.
struct Combatant {
  int16_t dex = 0;
  uint8_t level = 1;
  uint16_t maxHp = 1, hp = 1;
  uint16_t base[SI_COUNT] = { 1, 1, 1, 1, 1 };  // before stat stages
  uint8_t moves[MOVE_SLOTS] = { 0, 0, 0, 0 };
  int8_t stage[SI_COUNT] = { 0, 0, 0, 0, 0 };   // -6..+6
  uint8_t ailment = AIL_NONE;
  uint8_t ailTurns = 0;      // sleep/freeze countdown
  uint8_t confuseTurns = 0;  // confusion runs alongside a real ailment
  bool recharge = false;     // EF_RECHARGE spent this creature's next turn
  uint8_t charging = 0;      // EF_CHARGE move already wound up
  bool shiny = false;        // which sprite variant to stream
  char name[12] = "";
  // ANDROID FORK: a form's own typing (Mega Charizard X is FIRE/DRAGON), set by
  // forkApplyForm(). False keeps the species' typing, so upstream never sees it.
  bool typed = false;
  uint8_t type1 = 0, type2 = 0;
  // ANDROID FORK (12f): the form it is in now (forkApplyForm() sets it, so the
  // battle sprite can follow), and a kept Mega/G-Max it MAY become once in a
  // gym or wild fight (forkSquadForm()). Both 0 on the board.
  uint8_t form = 0;
  uint8_t canForm = 0;
  // ANDROID FORK (the Den's STALE rule, fork_adv.h 12m): the share of its
  // damage this creature's NEXT action deals, in percent. Set around one
  // battleAct() call and put back; 100 everywhere else, so the board and every
  // prediction never see it.
  uint8_t dmgPct = 100;
  // ANDROID FORK (fork_held.h): the item it holds into this fight, and which
  // of its once-a-fight effects it has spent (HELD_SPENT_*). Both 0 on the
  // board, so battle.cpp and every upstream path never see them.
  uint8_t held = 0;
  uint8_t heldSpent = 0;

  bool fainted() const { return hp == 0; }
};

// ANDROID FORK: levelFix (the Battle Tower) builds it at exactly that level.
void combatantFromPet(Combatant &c, const Pet &p, uint8_t levelCap = 0, uint8_t levelFix = 0);
void combatantFromParty(Combatant &c, const PartyMon &m);

// What one action did, so the UI can narrate it without recomputing anything.
struct TurnLog {
  uint8_t move = 0;
  uint16_t damage = 0;
  uint16_t effPct = 100;   // type effectiveness, percent
  uint8_t hits = 0;        // >1 for EF_MULTI
  uint8_t inflicted = AIL_NONE;
  int8_t stageDelta = 0;   // for EF_STAGE, so the UI can say "rose sharply"
  uint8_t stageMask = 0;
  bool missed = false;
  bool crit = false;
  bool immune = false;     // type chart says it does nothing
  bool skipped = false;    // asleep, frozen, fully paralysed or recharging
  bool hurtSelf = false;   // confusion
  bool charged = false;    // spent the turn winding up
  bool healed = false;
  bool targetFainted = false;
};

uint16_t stagedStat(uint16_t base, int8_t stage);

// ANDROID FORK: the typing every battle rule reads, so a form's counts in
// damage, STAB, immunity and the AI alike.
uint16_t battleEffVs(uint8_t moveType, const Combatant &def);
bool battleStab(const Combatant &c, uint8_t moveType);
// ANDROID FORK: the two halves of battleMovesFirst(), for the raid's turn order
// of five actors: a move's priority, and the staged speed paralysis halves.
int8_t battlePriority(uint8_t mv);
uint16_t battleSpeed(const Combatant &c);
uint16_t battleDamage(const Combatant &atk, const Combatant &def, uint8_t mv,
                      bool crit, uint8_t roll);

// True if `a` using `ma` acts before `b` using `mb`. Priority first, then the
// staged speed, and paralysis halves it.
bool battleMovesFirst(const Combatant &a, uint8_t ma,
                      const Combatant &b, uint8_t mb);

// One creature's action. Applies damage, ailments, stat stages and recoil.
void battleAct(Combatant &atk, Combatant &def, uint8_t mv, TurnLog &log);

// Burn and poison chip damage, applied to one creature after both have acted.
void battleEndTurn(Combatant &c, TurnLog &log);

// Picks the attacker's move. `smart` is what separates hard mode from easy:
// easy picks uniformly at random, hard reads the type chart, accuracy, whether
// a move kills this turn, and whether a status or a stat boost is worth the
// turn it costs.
uint8_t aiChooseMove(const Combatant &self, const Combatant &foe, bool smart);
