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
  // Held items only (fork_held.h): no charm has these, so the Den's text
  // (FS_DN_FX_*, which stops at FX_CAMP) never needs a line for them.
  FX_LUM,          // once a fight per creature: an ailment or confusion is cured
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
// One effect onto `d`, by the same rule denModsFor() stacks them with. A held
// item (fork_held.h) is exactly one of these.
void denModsApply(DenMods &d, uint8_t fx, uint8_t param);
// A run-level effect's strength (FX_DUST, FX_CAMP): the sum over the charms
// and the trait; 0 if none has it.
uint16_t denFxSum(const uint8_t *charms, uint8_t n, uint8_t trait, uint8_t fx);

// The charms' ARITHMETIC, in one place: the Den's fight and the held items of
// gym, wild and link fights (fork_held.h) both call these, so a LEFTOVERS
// charm and a held LEFTOVERS can never heal different amounts.
//
// The share, in percent, that `mv` deals to `foe` from an attacker under `d`,
// starting from `p` (the Den's STALE and EXPOSED, or 100) and taking the
// weather's `wxPct` (100 outside the Den). Each factor rounds down in turn.
uint32_t denModsHitPct(const DenMods &d, const Combatant &foe, uint8_t mv, uint32_t p, uint16_t wxPct);
// The share of `mv` a defender under `d` takes, likewise.
uint32_t denModsTakenPct(const DenMods &d, const Combatant &me, uint8_t mv, uint16_t wxPct);
// LEFTOVERS, SITRUS BERRY: `hp` raised by `pct` of `maxHp` (at least 1 if
// `atLeast1`), never past `maxHp`.
uint16_t denHealBy(uint16_t hp, uint16_t maxHp, uint8_t pct, bool atLeast1);
// SHELL BELL: what dealing `dealt` heals (at least 1 when anything was dealt).
uint16_t denBellHeal(uint16_t dealt, uint8_t div);
// LIFE ORB: what a landed hit costs the user, out of its `hp`.
uint16_t denOrbCost(uint16_t maxHp, uint16_t hp, uint8_t pct);
// ROCKY HELMET: what hurting a holder costs the attacker, out of its `hp`.
uint16_t denHelmetChip(uint16_t maxHp, uint16_t hp, uint8_t div);
// SITRUS BERRY's moment: standing, at half HP or under.
inline bool denBerryDue(uint16_t hp, uint16_t maxHp) { return hp && (uint32_t)hp * 2 <= maxHp; }
// FOCUS SASH's moment: a blow from full HP that knocked it out.
inline bool denSashDue(uint16_t before, uint16_t maxHp, uint16_t hp) { return !hp && before == maxHp; }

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
