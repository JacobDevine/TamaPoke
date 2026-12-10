#pragma once
#include <stdint.h>
#include "fork_den.h"

// The Deep Den's loot: CHARMS (run-only relics), the partner's TRAIT, and
// what Kecleon's Mart sells (android/ROGUELIKE_PLAN.md sections 4 and 6,
// build-order phase 4). Data and prices only; the run (fork_denrun.h)
// decides who gets what, and the fight (fork_den.h) applies a DenMods.
//
// A charm is held by the TEAM, not a creature, so there is no held-item UI.
// Charms and traits share one effect enum, so a trait is "a charm you start
// with and cannot lose" and every effect is applied in exactly one place.

// Effects. A run stores charm ids, never effects, so this may be reordered;
// DEN_CHARMS below may not.
enum : uint8_t {
  FX_NONE,
  FX_TYPE,         // your moves of type `param` +DEN_TYPE_BOOST%
  FX_PHYS,         // your physical moves +param%
  FX_SPEC,         // your special moves +param%
  FX_SE,           // your super-effective hits +param%
  FX_ORB,          // every damaging move +param%, DEN_ORB_COST% of max HP a hit
  FX_BELL,         // heal 1/param of the damage you deal
  FX_LEFTOVERS,    // the active creature heals param% of max a turn
  FX_QUICK,        // you act first on a fight's first turn
  FX_SASH,         // once a fight per creature: a KO from full leaves 1 HP
  FX_HELMET,       // a foe that hurts you loses 1/param of its max HP
  FX_EVIOLITE,     // a creature that can still evolve takes param% less
  FX_SPEC_TAKEN,   // special hits taken -param%
  FX_SE_TAKEN,     // super-effective hits taken -param%
  FX_TAKEN,        // every hit taken -param%
  FX_GUARD,        // +param GUARDs a creature a fight
  FX_SITRUS,       // once a fight per creature: at half HP, heal param%
  FX_KO_HEAL,      // a won fight heals everyone standing param%
  FX_DUST,         // dust earned +param%
  FX_CAMP,         // a camp's REST heals param% instead of DEN_REST_PCT
  FX_COUNT
};

#define DEN_TYPE_BOOST 20
#define DEN_ORB_COST   10

struct DenCharm {
  const char *name;   // the games' item name, ASCII (the font rule)
  uint8_t fx;
  uint8_t param;
  bool rare;          // from alphas, bosses and the mart's top shelf only
};

// APPEND-ONLY: a saved run stores these indices raw. Entry 0 is "no charm".
extern const DenCharm DEN_CHARMS[];
extern const uint8_t DEN_CHARM_COUNT;   // including entry 0

// The partner's TRAIT: one per partner TYPE (its first type when it is
// picked), so it is data, never code per species. Index = trait id - 1 =
// the type; 0 means "no trait".
struct DenTrait {
  const char *name;
  uint8_t fx;
  uint8_t param;
};
extern const DenTrait DEN_TRAITS[TYPE_COUNT];
uint8_t denTraitFor(int16_t dex);   // the trait id a partner of `dex` brings

// The fight's numbers from the charms held and the trait. Effects of one
// kind stack: percentages multiply, counts add.
DenMods denModsFor(const uint8_t *charms, uint8_t n, uint8_t trait);
// A run-level effect's strength (FX_DUST, FX_CAMP): the sum over the charms
// and the trait; 0 if none has it.
uint16_t denFxSum(const uint8_t *charms, uint8_t n, uint8_t trait, uint8_t fx);

// --- Kecleon's Mart (plan section 6) ---
// Ware kinds. APPEND-ONLY: a saved mart stores them raw.
enum : uint8_t { DW_NONE, DW_CHARM, DW_HERB, DW_DISC, DW_CANDY, DW_POTION, DW_KINDS };
#define DEN_WARES       6
#define DEN_CANDY_LVLS  2    // a RARE CANDY: one creature +2 levels
#define DEN_POTION_PCT  50   // a POTION: one creature +50% (not a downed one)
#define DEN_STEAL_SEEN  3    // Kecleon notices a theft 3 times in 4
#define DEN_STEAL_OF    4
#define DEN_KECLEON     352

struct DenWare {
  uint8_t kind = DW_NONE;
  uint16_t id = 0;        // DW_CHARM: the charm; DW_DISC: the move
  bool hidden = false;    // the MYSTERY item: shown as "?" until bought
  bool sold = false;
};
// What a ware costs, in dust.
uint16_t denWarePrice(const DenWare &w);
// The name a ware shows (a hidden one is "MYSTERY ITEM").
const char *denWareName(const DenWare &w);
