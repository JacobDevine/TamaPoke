// The Deep Den's charms, traits and wares. See fork_denloot.h.
#include "fork_denloot.h"
#include "fork_items.h"
#include "moves.h"
#include "dex.h"

const DenCharm DEN_CHARMS[] = {
  { "-", FX_NONE, 0, false },                     // 0: no charm
  { "SHELL BELL", FX_BELL, 8, false },            // 1
  { "LEFTOVERS", FX_LEFTOVERS, 6, true },         // 2
  { "EXPERT BELT", FX_SE, 25, false },            // 3
  { "MUSCLE BAND", FX_PHYS, 15, false },          // 4
  { "WISE GLASSES", FX_SPEC, 15, false },         // 5
  { "QUICK CLAW", FX_QUICK, 0, false },           // 6
  { "FOCUS SASH", FX_SASH, 0, true },             // 7
  { "AMULET COIN", FX_DUST, 50, false },          // 8
  { "SOOTHE BELL", FX_CAMP, 60, false },          // 9
  { "LIFE ORB", FX_ORB, 30, true },               // 10
  { "ROCKY HELMET", FX_HELMET, 8, false },        // 11
  { "EVIOLITE", FX_EVIOLITE, 25, false },         // 12
  { "ASSAULT VEST", FX_SPEC_TAKEN, 20, false },   // 13
  { "PROTECTOR", FX_GUARD, 1, false },            // 14
  { "SITRUS BERRY", FX_SITRUS, 25, false },       // 15
  // The type boosters, in PkType order: +DEN_TYPE_BOOST% to one type.
  { "SILK SCARF", FX_TYPE, T_NORMAL, false },     // 16
  { "CHARCOAL", FX_TYPE, T_FIRE, false },         // 17
  { "MYSTIC WATER", FX_TYPE, T_WATER, false },    // 18
  { "MAGNET", FX_TYPE, T_ELECTRIC, false },       // 19
  { "MIRACLE SEED", FX_TYPE, T_GRASS, false },    // 20
  { "NEVERMELTICE", FX_TYPE, T_ICE, false },      // 21
  { "BLACK BELT", FX_TYPE, T_FIGHTING, false },   // 22
  { "POISON BARB", FX_TYPE, T_POISON, false },    // 23
  { "SOFT SAND", FX_TYPE, T_GROUND, false },      // 24
  { "SHARP BEAK", FX_TYPE, T_FLYING, false },     // 25
  { "TWISTEDSPOON", FX_TYPE, T_PSYCHIC, false },  // 26
  { "SILVERPOWDER", FX_TYPE, T_BUG, false },      // 27
  { "HARD STONE", FX_TYPE, T_ROCK, false },       // 28
  { "SPELL TAG", FX_TYPE, T_GHOST, false },       // 29
  { "DRAGON FANG", FX_TYPE, T_DRAGON, false },    // 30
  { "BLACKGLASSES", FX_TYPE, T_DARK, false },     // 31
  { "METAL COAT", FX_TYPE, T_STEEL, false },      // 32
  { "FAIRY FEATHER", FX_TYPE, T_FAIRY, false },   // 33
  // APPEND-ONLY BELOW HERE: a saved run stores these indices raw.
};
const uint8_t DEN_CHARM_COUNT = sizeof(DEN_CHARMS) / sizeof(DEN_CHARMS[0]);
// Every charm has its icon (fork_items.h): a charm appended here needs a name
// appended there, or the next charm would draw the HERB.
static_assert(sizeof(DEN_CHARMS) / sizeof(DEN_CHARMS[0]) == FORK_ICON_CHARMS + 1,
              "a new charm needs its icon in fork_items.h (FORK_ICON_SLUG, FORK_ICON_CHARMS)");

// In PkType order. The partner's first type when it is picked decides it.
const DenTrait DEN_TRAITS[TYPE_COUNT] = {
  { "PICKUP", FX_DUST, 50 },           // NORMAL
  { "BLAZE", FX_TYPE, T_FIRE },        // FIRE
  { "TORRENT", FX_TYPE, T_WATER },     // WATER
  { "QUICK FEET", FX_QUICK, 0 },       // ELECTRIC
  { "OVERGROW", FX_TYPE, T_GRASS },    // GRASS
  { "ICE BODY", FX_LEFTOVERS, 4 },     // ICE
  { "GUTS", FX_PHYS, 15 },             // FIGHTING
  { "POISON POINT", FX_HELMET, 8 },    // POISON
  { "STURDY", FX_SASH, 0 },            // GROUND
  { "SNIPER", FX_SE, 25 },             // FLYING
  { "TELEPATHY", FX_SPEC, 15 },        // PSYCHIC
  { "SHIELD DUST", FX_SPEC_TAKEN, 20 },// BUG
  { "SOLID ROCK", FX_SE_TAKEN, 25 },   // ROCK
  { "SOUL SIPHON", FX_KO_HEAL, 8 },    // GHOST
  { "DRAGONS MAW", FX_TYPE, T_DRAGON },// DRAGON
  { "INTIMIDATE", FX_TAKEN, 10 },      // DARK
  { "STALWART", FX_GUARD, 1 },         // STEEL
  { "HEALER", FX_SITRUS, 25 },         // FAIRY
};

uint8_t denTraitFor(int16_t dex) {
  if (dex < 1 || dex > DEX_COUNT) return 0;
  const uint8_t t = DEX_TBL[dex].type1;
  return t < TYPE_COUNT ? (uint8_t)(t + 1) : 0;
}

namespace {
struct Fx { uint8_t fx, param; };
}

// Every effect in play: the charms, then the trait.
static uint8_t gather(const uint8_t *charms, uint8_t n, uint8_t trait, Fx *out, uint8_t cap) {
  uint8_t k = 0;
  for (uint8_t i = 0; i < n && k < cap; i++)
    if (charms[i] && charms[i] < DEN_CHARM_COUNT) out[k++] = { DEN_CHARMS[charms[i]].fx, DEN_CHARMS[charms[i]].param };
  if (trait && trait <= TYPE_COUNT && k < cap) out[k++] = { DEN_TRAITS[trait - 1].fx, DEN_TRAITS[trait - 1].param };
  return k;
}

static void up(uint8_t &pct, uint8_t by) {
  const uint32_t v = (uint32_t)pct * (100 + by) / 100;
  pct = (uint8_t)(v > 255 ? 255 : v);
}
static void down(uint8_t &pct, uint8_t by) {
  pct = (uint8_t)((uint32_t)pct * (by >= 100 ? 0 : 100 - by) / 100);
}

DenMods denModsFor(const uint8_t *charms, uint8_t n, uint8_t trait) {
  DenMods d;
  Fx fx[24];
  const uint8_t k = gather(charms, n, trait, fx, 24);
  for (uint8_t i = 0; i < k; i++) denModsApply(d, fx[i].fx, fx[i].param);
  return d;
}

void denModsApply(DenMods &d, uint8_t fx, uint8_t p) {
  {
    switch (fx) {
      case FX_TYPE: if (p < TYPE_COUNT) up(d.typePct[p], DEN_TYPE_BOOST); break;
      case FX_PHYS: up(d.physPct, p); break;
      case FX_SPEC: up(d.specPct, p); break;
      case FX_SE: up(d.sePct, p); break;
      case FX_ORB: up(d.orbPct, p); d.orbCost = (uint8_t)(d.orbCost + DEN_ORB_COST); break;
      // Two healing-by-share effects: the larger share (smaller divisor) wins.
      case FX_BELL: if (p && (!d.bellDiv || p < d.bellDiv)) d.bellDiv = p; break;
      case FX_LEFTOVERS: d.leftovers = (uint8_t)(d.leftovers + p); break;
      case FX_QUICK: d.quick = true; break;
      case FX_SASH: d.sash = true; break;
      case FX_HELMET: if (p && (!d.helmetDiv || p < d.helmetDiv)) d.helmetDiv = p; break;
      case FX_EVIOLITE: down(d.evioPct, p); break;
      case FX_SPEC_TAKEN: down(d.specTakenPct, p); break;
      case FX_SE_TAKEN: down(d.seTakenPct, p); break;
      case FX_TAKEN: down(d.takenPct, p); break;
      case FX_GUARD: d.guards = (uint8_t)(d.guards + p); break;
      case FX_SITRUS: d.sitrus = (uint8_t)(d.sitrus + p); break;
      case FX_KO_HEAL: d.koHeal = (uint8_t)(d.koHeal + p); break;
      case FX_LUM: d.lum = true; break;
      default: break;   // FX_DUST, FX_CAMP: the run's, not the fight's
    }
  }
}

uint16_t denFxSum(const uint8_t *charms, uint8_t n, uint8_t trait, uint8_t fx) {
  Fx all[24];
  const uint8_t k = gather(charms, n, trait, all, 24);
  uint16_t s = 0;
  for (uint8_t i = 0; i < k; i++)
    if (all[i].fx == fx) s += all[i].param;
  return s;
}

// --- the mart ---

uint16_t denWarePrice(const DenWare &w) {
  if (w.hidden) return 35;
  switch (w.kind) {
    case DW_CHARM: return w.id < DEN_CHARM_COUNT && DEN_CHARMS[w.id].rare ? 100 : 60;
    case DW_HERB: return 50;
    case DW_DISC: return 40;
    case DW_CANDY: return 45;
    case DW_POTION: return 20;
    default: return 0;
  }
}

const char *denWareName(const DenWare &w) {
  if (w.hidden) return "MYSTERY ITEM";
  switch (w.kind) {
    case DW_CHARM: return w.id < DEN_CHARM_COUNT ? DEN_CHARMS[w.id].name : "?";
    case DW_HERB: return "REVIVAL HERB";
    case DW_DISC: return w.id < MOVE_COUNT ? MOVE_TBL[w.id].name : "?";
    case DW_CANDY: return "RARE CANDY";
    case DW_POTION: return "POTION";
    default: return "-";
  }
}

// --- the charms' arithmetic (fork_denloot.h), the Den's and held items' ---

static bool validMove(uint8_t mv) { return mv && mv < MOVE_COUNT; }

uint32_t denModsHitPct(const DenMods &d, const Combatant &foe, uint8_t mv, uint32_t p, uint16_t wxPct) {
  if (!validMove(mv) || MOVE_TBL[mv].cat == MC_STATUS) return p;
  const MoveEntry &e = MOVE_TBL[mv];
  if (e.type < TYPE_COUNT) p = p * d.typePct[e.type] / 100;
  p = p * wxPct / 100;
  p = p * (e.cat == MC_PHYS ? d.physPct : d.specPct) / 100;
  if (battleEffVs(e.type, foe) > 100) p = p * d.sePct / 100;
  p = p * d.orbPct / 100;
  return p;
}

uint32_t denModsTakenPct(const DenMods &d, const Combatant &me, uint8_t mv, uint16_t wxPct) {
  if (!validMove(mv) || MOVE_TBL[mv].cat == MC_STATUS) return 100;
  const MoveEntry &e = MOVE_TBL[mv];
  uint32_t p = d.takenPct;
  p = p * wxPct / 100;
  if (DEX_TBL[me.dex].evolvesTo) p = p * d.evioPct / 100;   // EEVEE's branches too
  if (e.cat == MC_SPEC) p = p * d.specTakenPct / 100;
  if (battleEffVs(e.type, me) > 100) p = p * d.seTakenPct / 100;
  return p;
}

uint16_t denHealBy(uint16_t hp, uint16_t maxHp, uint8_t pct, bool atLeast1) {
  const uint32_t add = (uint32_t)maxHp * pct / 100;
  const uint32_t to = hp + (add ? add : atLeast1 ? 1 : 0);
  return (uint16_t)(to > maxHp ? maxHp : to);
}

uint16_t denBellHeal(uint16_t dealt, uint8_t div) {
  if (!div || !dealt) return 0;
  return dealt / div ? dealt / div : 1;
}

uint16_t denOrbCost(uint16_t maxHp, uint16_t hp, uint8_t pct) {
  if (!pct) return 0;
  const uint16_t cost = (uint16_t)((uint32_t)maxHp * pct / 100);
  const uint16_t c = cost ? cost : 1;
  return c >= hp ? hp : c;
}

uint16_t denHelmetChip(uint16_t maxHp, uint16_t hp, uint8_t div) {
  if (!div) return 0;
  const uint16_t c = maxHp / div;
  return c ? (c >= hp ? hp : c) : 1;
}
