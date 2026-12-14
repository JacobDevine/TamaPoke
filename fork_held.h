// ANDROID FORK: HELD ITEMS (android/COMMUNITY_PLAN.md, Phase C).
//
// A creature can hold one item into a gym, wild or LAN fight: LEFTOVERS heals
// it a little each turn, a FOCUS SASH survives one knockout from full HP, a
// type booster strengthens that type's moves. Items are given and taken from
// the creature's sheet (party, box) or its card (the live pet), and bought at
// the Mart, whose counter sells one a day.
//
// ONE EFFECT TABLE. Every held item IS a Den charm effect (fork_denloot.h's
// FX_ rules): heldMods() builds a DenMods through denModsApply(), and every
// number goes through the same denModsHitPct()/denHealBy()/... the Den's fight
// uses. A held LEFTOVERS and a Den LEFTOVERS cannot heal different amounts.
// The Den itself ignores held items -- its charms are the run's version.
//
// NOT ON PartyMon (the owner's call, plan section 9 question 2). Like the
// nature and the kept form, the item is looked up by what travels with the
// creature everywhere: forkCreatureKey()'s bits, plus its FAMILY ROOT
// (cardFamilyRoot()), so an evolution keeps the item and two creatures of
// different lines that share IVs cannot share an entry. Its own record,
// `hldA`/`hldB`, also holds the bag of held items the player owns.
//
// IN A FIGHT the item rides on the Combatant (`held`, `heldSpent`), set by
// forkSquadHeld() while the squad is built, so a switch carries it. The
// trainer's side holds items too (owner's call, question 3): heldForTrainer().
// battle.cpp is untouched: the sketch calls heldBeforeAct()/heldAfterAct()/
// heldEndTurn() around battleAct(), the way the Den sets dmgPct.
//
// APPEND-ONLY: HELD_TBL's index is stored raw, in the record and on the wire.
// An id this build does not know loads as nothing held.
//
// Nothing here happens unless forkFeatures(): on the board no creature holds
// anything, held stays 0 and every fight is upstream's.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "battle.h"
#include "fork_den.h"   // DenMods

class Pet;
struct PartyMon;

enum : uint8_t { HELD_NONE = 0 };
// The fixed rows of HELD_TBL that other code names (the trainers' berries, the
// Tower's rewards). Positional like the table, so append-only too.
enum : uint8_t {
  HELD_LEFTOVERS = 1, HELD_FOCUS_SASH = 2, HELD_SITRUS = 3, HELD_ORAN = 4,
  HELD_LUM = 5, HELD_QUICK_CLAW = 6,
};

struct HeldItem {
  const char *name;
  uint8_t fx;       // FX_*, fork_denloot.h
  uint8_t param;
  uint8_t icon;     // ICON_*, fork_items.h
  uint16_t price;   // coins, at the Mart
};
extern const HeldItem HELD_TBL[];
// Entries, HELD_NONE included. A constant, not the table's size, so link.cpp
// can put it in the build tag without linking this file; fork_held.cpp
// asserts the two agree.
#define HELD_COUNT 27

#define HELD_MAGIC 0x44485054u      // "TPHD"
#define HELD_VERSION 1
#define HELD_ENTRY 8                // bytes per creature entry this build writes
#define HELD_MAX 128                // creatures holding something
#define HELD_OWN_MAX 99             // of one item in the bag
#define HELD_BLOB_CAP 2048          // room for a later build's longer record

bool heldValid(uint8_t item);
const char *heldName(uint8_t item);   // "-" for none or unknown

// The effects of one item, as the Den would apply that charm.
DenMods heldMods(uint8_t item);

// --- the record ---------------------------------------------------------------

void heldBegin();     // opens its handle and loads; nothing unless forkFeatures()
bool heldSave();
void heldClear();     // forget everything (tests, a restore)
uint16_t heldEncode(uint8_t *buf, size_t cap, uint32_t generation);
bool heldDecode(const uint8_t *buf, uint16_t n);

// The bag: how many of `item` the player holds, and adding (a purchase, a
// reward). False when full or not an item.
uint8_t heldOwned(uint8_t item);
bool heldAdd(uint8_t item, uint8_t n = 1);
// Kinds in the bag, and the k-th of them (for the bag's rows).
uint8_t heldKinds();
uint8_t heldKindAt(uint8_t k);

// What a creature holds, by its key and species.
uint8_t heldOf(uint32_t key, int16_t dex);
// Gives `item` from the bag (whatever it held goes back to the bag), or takes
// its item back with HELD_NONE. False, and nothing changes, when the bag has
// none, the creature is an egg (key 0), the record is full or will not save.
bool heldGive(uint32_t key, int16_t dex, uint8_t item);
// Its entry, without the bag: a trade (the given creature's item leaves with
// it, the received one's arrives). False when full.
bool heldSet(uint32_t key, int16_t dex, uint8_t item);
uint8_t heldHolders();   // creatures holding something

uint8_t heldOfPet(const Pet &p);
uint8_t heldOfMon(const PartyMon &m);

// --- the Mart -----------------------------------------------------------------

// The item the Mart's counter sells on `day` (townDayOf()): one a day, never the
// same two days running.
uint8_t heldOfDay(uint32_t day);
// Buys one `item` for its price in coins: FORK_BUY_OK, or FORK_BUY_FULL /
// FORK_BUY_COINS / FORK_BUY_OFF (fork.h section 22) and nothing changes.
uint8_t heldBuy(uint8_t item);

// --- in a fight ---------------------------------------------------------------

// What the trainer's creature in slot `slot` of a team of `count` holds. The
// ace (the last) holds a berry -- ORAN on easy, SITRUS on hard -- and on hard
// the rest hold their first type's booster. Wild creatures hold nothing.
uint8_t heldForTrainer(int16_t dex, uint8_t slot, uint8_t count, bool hard);

// Puts `item` on a squad member (and clears what it spent). Nothing unless
// forkFeatures(), so the board's squad is upstream's.
void forkSquadHeld(Combatant &c, uint8_t item);

// QUICK CLAW: +1 when `a` jumps the queue against `b`, -1 when `b` does, 0
// when neither (or both) do. A claw works once per creature per fight, on its
// first action; heldClawSpend() marks it used by whoever went first.
int8_t heldQuickOrder(const Combatant &a, const Combatant &b);
void heldClawSpend(Combatant &c);

// What the items did around one action, for the narration.
struct HeldNews {
  bool sash = false;           // the target hung on
  uint16_t atkHeal = 0, defHeal = 0;   // berries
  uint8_t atkBerry = 0, defBerry = 0;  // which berry, for the line
  bool atkLum = false, defLum = false;
};

// Before battleAct(atk, def, mv): the share of damage atk's item and def's
// item make of this move, onto atk.dmgPct. Returns def's HP, for the sash.
uint16_t heldBeforeAct(Combatant &atk, const Combatant &def, uint8_t mv);
// After it: dmgPct back to 100, FOCUS SASH (which may unset targetFainted),
// the berries and LUM on both sides.
HeldNews heldAfterAct(Combatant &atk, Combatant &def, uint16_t defHpBefore, TurnLog &lg);
// After battleEndTurn(c): a berry for the chip, then LEFTOVERS. Returns the
// LEFTOVERS heal (berry heal in *berry, which berry in *which).
uint16_t heldEndTurn(Combatant &c, uint16_t *berry, uint8_t *which);

void heldPrint();   // the HELD console line
