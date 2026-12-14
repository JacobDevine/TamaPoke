// ANDROID FORK: the Town's rules and record. See fork_town.h.
#include "fork_town.h"
#include <Preferences.h>
#include <string.h>
#include "ckpt.h"
#include "dex.h"
#include "types.h"
#include "fork.h"
#include "fork_i18n.h"
#include "noart.h"
#include "inventory.h"

TownState gTown;

// --- likes ---------------------------------------------------------------------

// MART is STEEL (the shop's shelves and tins), CAFE NORMAL (everyone eats),
// PARK GRASS, CENTER FAIRY (the nurse's kind of place). NORMAL is super
// effective against nothing, so nobody dislikes the cafe on type alone.
uint8_t townPlaceType(uint8_t place) {
  switch (place) {
    case TOWN_MART:   return T_STEEL;
    case TOWN_CAFE:   return T_NORMAL;
    case TOWN_PARK:   return T_GRASS;
    case TOWN_CENTER: return T_FAIRY;
    default:          return T_NONE;
  }
}

// The nature's own favourite: browsing, eating, playing, being looked after,
// sitting down. Two natures share the cafe; the lazy one is there for the chair.
uint8_t townNaturePlace(uint8_t nature) {
  switch (nature) {
    case NATURE_EASYGOING: return TOWN_MART;
    case NATURE_GLUTTON:   return TOWN_CAFE;
    case NATURE_PLAYFUL:   return TOWN_PARK;
    case NATURE_TIDY:      return TOWN_CENTER;
    case NATURE_LAZY:      return TOWN_CAFE;
    default:               return TOWN_PLACES;   // none
  }
}

uint8_t townLikeFor(int16_t dex, uint8_t nature, uint8_t place) {
  if (dex < 1 || dex > DEX_COUNT || place >= TOWN_PLACES) return TOWN_MEH;
  const uint8_t t = townPlaceType(place);
  const DexEntry &e = DEX_TBL[dex];
  // A liking wins over a dislike: a FAIRY creature never minds the Center.
  if (e.type1 == t || e.type2 == t) return TOWN_LIKE;
  if (nature < NATURE_COUNT && townNaturePlace(nature) == place) return TOWN_LIKE;
  if (typeEffPct(t, e.type1, e.type2) > 100) return TOWN_DISLIKE;
  return TOWN_MEH;
}

uint8_t townLikeOf(const Pet &p, uint8_t place) {
  if (p.isEgg()) return TOWN_MEH;
  return townLikeFor(p.speciesId, p.nature(), place);
}

// --- going out ------------------------------------------------------------------

uint8_t townCanGo(const Pet &p) {
  if (p.isEgg() || p.awaitingStarter()) return TOWN_EGG;
  if (p.ceremony != CER_NONE) return TOWN_BUSY;
  if (p.sleeping) return TOWN_ASLEEP;
  if (forkAway(p)) return TOWN_AWAY;
  if (p.energy < TOWN_ENERGY_MIN) return TOWN_TIRED;
  return TOWN_OK;
}

// Pet::today()'s day, from the same clock reading. Pet keeps today() private.
uint32_t townDayOf(const Pet &p) { return p.lastSeenEpoch ? p.lastSeenEpoch / 86400 : 0; }
static uint32_t townDay(const Pet &p) { return townDayOf(p); }

uint8_t townClerkLine(const Pet &p) {
  if (forkSick(p)) return TOWN_CLERK_SICK;
  if (p.fullness < FORK_SAY_LOW) return TOWN_CLERK_HUNGRY;
  if (p.hygiene < FORK_SAY_LOW) return TOWN_CLERK_DIRTY;
  if (p.energy < FORK_SAY_LOW) return TOWN_CLERK_SLEEPY;
  if (p.joy < FORK_SAY_LOW) return TOWN_CLERK_SAD;
  return TOWN_CLERK_FINE;
}

// A new day clears every daily counter: the outings' and the cafe's.
static void townRollDay(const Pet &p) {
  const uint32_t day = townDay(p);
  if (day == gTown.day) return;
  gTown.day = day;
  gTown.joyToday = 0;
  gTown.bondToday = 0;
  gTown.treatsToday = 0;
  gTown.playToday = 0;
}

bool townGo(Pet &p, uint8_t place, TownOuting *out) {
  if (!forkFeatures() || place >= TOWN_PLACES || townCanGo(p) != TOWN_OK) return false;
  townRollDay(p);

  TownOuting o;
  o.place = place;
  o.like = townLikeOf(p, place);
  o.sick = forkSick(p);
  uint8_t joy = o.like == TOWN_LIKE ? TOWN_JOY_LIKE : o.like == TOWN_DISLIKE ? TOWN_JOY_DISLIKE : TOWN_JOY_MEH;
  uint8_t bond = o.like == TOWN_LIKE ? TOWN_BOND_LIKE : o.like == TOWN_DISLIKE ? TOWN_BOND_DISLIKE : TOWN_BOND_MEH;
  if (o.sick && place != TOWN_CENTER) joy /= 2;
  o.capped = gTown.joyToday >= TOWN_JOY_DAY && gTown.bondToday >= TOWN_BOND_DAY;
  if (joy > TOWN_JOY_DAY - gTown.joyToday) joy = TOWN_JOY_DAY - gTown.joyToday;
  if (bond > TOWN_BOND_DAY - gTown.bondToday) bond = TOWN_BOND_DAY - gTown.bondToday;

  // What it actually got: joy stops at 100, and the bond also passes through
  // Pet's own daily cap, so count what moved rather than what was offered.
  const uint8_t joy0 = p.joy, bond0 = p.bond;
  p.forkTouchCare((int8_t)joy, bond);
  o.joy = p.joy - joy0;
  o.bond = p.bond - bond0;
  gTown.joyToday += joy;
  gTown.bondToday += bond;
  p.energy = p.energy > TOWN_ENERGY_COST ? p.energy - TOWN_ENERGY_COST : 0;
  if (gTown.visits[place] < 0xFFFF) gTown.visits[place]++;
  gTown.outings++;
  p.saveNow();
  townSave();
  townStampPoll(p);
  if (out) *out = o;
  Serial.printf("town: went to %u, like %u, joy +%u bond +%u%s%s\n", place, o.like, o.joy, o.bond,
                o.sick ? " (sick)" : "", o.capped ? " (capped)" : "");
  return true;
}

// --- the cafe (phase 3) ------------------------------------------------------------

uint8_t tasteFromIVs(uint8_t ivAtk, uint8_t ivDef, uint8_t ivSpe, uint8_t ivHp, bool shiny) {
  // The nature's 21 bits through a different mixer (splitmix32's, with its
  // own seed), so the taste does not follow the nature. Never change this:
  // see fork_town.h.
  uint32_t h = (uint32_t)(ivAtk & 31) | (uint32_t)(ivDef & 31) << 5 |
               (uint32_t)(ivSpe & 31) << 10 | (uint32_t)(ivHp & 31) << 15 |
               (uint32_t)(shiny ? 1 : 0) << 20;
  h += 0x7F4A7C15u;
  h ^= h >> 15; h *= 0x2C1B3C6Du;
  h ^= h >> 12; h *= 0x297A2D39u;
  h ^= h >> 15;
  return (uint8_t)(h % TASTE_COUNT);
}

// The games' grid: the row is the liked flavour, the column the disliked one.
uint8_t tasteLikes(uint8_t taste) {
  if (taste >= TASTE_COUNT || taste / FLAVOR_COUNT == taste % FLAVOR_COUNT) return FLAVOR_NONE;
  return taste / FLAVOR_COUNT;
}
uint8_t tasteDislikes(uint8_t taste) {
  if (taste >= TASTE_COUNT || taste / FLAVOR_COUNT == taste % FLAVOR_COUNT) return FLAVOR_NONE;
  return taste % FLAVOR_COUNT;
}

const char *flavorName(uint8_t f) {
  return f < FLAVOR_COUNT ? FT((FStrId)(FS_FLAV_SPICY + f)) : "";
}

static uint8_t tasteOfPet(const Pet &p) {
  return tasteFromIVs(p.ivAtk, p.ivDef, p.ivSpe, p.ivHp, p.shiny);
}

uint8_t townTasteOf(const Pet &p, uint8_t flavor) {
  if (p.isEgg() || flavor >= FLAVOR_COUNT) return TOWN_MEH;
  const uint8_t t = tasteOfPet(p);
  if (tasteLikes(t) == flavor) return TOWN_LIKE;
  if (tasteDislikes(t) == flavor) return TOWN_DISLIKE;
  return TOWN_MEH;
}

uint8_t townTasteTried(const Pet &p) {
  const uint32_t key = forkCreatureKey(p);
  return key && gTown.tasteKey == key ? gTown.tasteTried : 0;
}

uint8_t townTasteKnown(const Pet &p) {
  if (p.isEgg()) return FLAVOR_NONE;
  const uint8_t t = tasteOfPet(p), tried = townTasteTried(p);
  const uint8_t like = tasteLikes(t);
  if (like != FLAVOR_NONE) return (tried >> like) & 1 ? like : FLAVOR_NONE;
  return tried == (1u << FLAVOR_COUNT) - 1 ? FLAVOR_COUNT : FLAVOR_NONE;
}

uint8_t townCanEatGift(const Pet &p) {
  if (p.isEgg() || p.awaitingStarter()) return TOWN_EGG;
  if (p.ceremony != CER_NONE) return TOWN_BUSY;
  if (p.sleeping) return TOWN_ASLEEP;
  if (forkAway(p)) return TOWN_AWAY;
  return TOWN_OK;
}

uint8_t townCanTreat(const Pet &p) {
  const uint8_t why = townCanEatGift(p);
  if (why != TOWN_OK) return why;
  if (forkData.st.coins < TOWN_TREAT_PRICE) return TOWN_NOCOINS;
  return TOWN_OK;
}

static bool townEat(Pet &p, uint8_t flavor, bool paid, TownTreat *out);

bool townTreat(Pet &p, uint8_t flavor, TownTreat *out) {
  if (!forkFeatures() || flavor >= FLAVOR_COUNT || townCanTreat(p) != TOWN_OK) return false;
  return townEat(p, flavor, true, out);
}

bool townTreatGift(Pet &p, uint8_t flavor, TownTreat *out) {
  if (!forkFeatures() || flavor >= FLAVOR_COUNT || townCanEatGift(p) != TOWN_OK) return false;
  return townEat(p, flavor, false, out);
}

// One treat eaten, the cafe's and a gift's alike: one copy of the rule.
static bool townEat(Pet &p, uint8_t flavor, bool paid, TownTreat *out) {
  townRollDay(p);
  if (paid) {
    forkData.st.coins -= TOWN_TREAT_PRICE;
    forkData.markDirty();
    forkFlush();
  }

  TownTreat t;
  t.flavor = flavor;
  t.like = townTasteOf(p, flavor);
  t.sick = forkSick(p);
  t.capped = gTown.treatsToday >= TOWN_TREATS_DAY;
  uint8_t joy = t.like == TOWN_LIKE ? TOWN_TREAT_JOY_LIKE : t.like == TOWN_DISLIKE ? TOWN_TREAT_JOY_YUCK
                                                                                   : TOWN_TREAT_JOY_MEH;
  uint8_t bond = t.like == TOWN_LIKE ? TOWN_TREAT_BOND_LIKE : t.like == TOWN_DISLIKE ? 0 : TOWN_TREAT_BOND_MEH;
  if (t.sick) joy /= 2;
  if (t.capped) joy = bond = 0;

  // The owner stamp: another creature's tastings do not count for this one.
  const uint32_t key = forkCreatureKey(p);
  if (gTown.tasteKey != key) { gTown.tasteKey = key; gTown.tasteTried = 0; }
  const uint8_t known0 = townTasteKnown(p);
  gTown.tasteTried |= 1u << flavor;
  gTown.flavorsEver |= 1u << flavor;
  t.found = known0 == FLAVOR_NONE && townTasteKnown(p) != FLAVOR_NONE;

  // What it actually got: every stat stops at 100, and the bond also passes
  // through Pet's own daily cap, so count what moved.
  const uint8_t food0 = p.fullness, joy0 = p.joy, bond0 = p.bond;
  p.fullness = p.fullness + TOWN_TREAT_FOOD > 100 ? 100 : p.fullness + TOWN_TREAT_FOOD;
  p.forkTouchCare((int8_t)joy, bond);
  t.food = p.fullness - food0;
  t.joy = p.joy - joy0;
  t.bond = p.bond - bond0;
  if (gTown.treatsToday < 0xFF) gTown.treatsToday++;
  gTown.treats++;
  p.saveNow();
  townSave();
  townStampPoll(p);
  if (out) *out = t;
  Serial.printf("town: %s %u, like %u, food +%u joy +%u bond +%u%s%s%s\n", paid ? "treat" : "gift", flavor, t.like, t.food,
                t.joy, t.bond, t.sick ? " (sick)" : "", t.capped ? " (capped)" : "", t.found ? " (found)" : "");
  return true;
}

// --- the park (phase 4) ------------------------------------------------------------

uint8_t townParkCondition(uint8_t weather, uint8_t sky) {
  switch (weather) {
    case FORK_WX_RAIN:  return TOWN_PARK_RAIN;
    case FORK_WX_STORM: return TOWN_PARK_STORM;
    case FORK_WX_SNOW:  return TOWN_PARK_SNOW;
    case FORK_WX_FOG:   return TOWN_PARK_FOG;
    default: break;
  }
  switch (sky) {
    case FORK_SKY_NIGHT: return TOWN_PARK_NIGHT;
    case FORK_SKY_DAWN:  return TOWN_PARK_DAWN;
    case FORK_SKY_DUSK:  return TOWN_PARK_DUSK;
    default:             return weather == FORK_WX_CLEAR ? TOWN_PARK_SUNNY : TOWN_PARK_DAY;
  }
}

// Fire and grass in the sun, water in the rain, ghosts at dusk, dark at night.
const uint8_t *townParkTypes(uint8_t cond) {
  // No two conditions share more than one type, so each one looks like itself
  // even in a region missing some types (Kanto has almost no DARK).
  static const uint8_t T[TOWN_PARK_CONDS][TOWN_WANDER_TYPES] = {
    { T_FIRE, T_GRASS, T_GROUND },      // SUNNY
    { T_NORMAL, T_FLYING, T_FIGHTING }, // DAY
    { T_BUG, T_FAIRY, T_ROCK },         // DAWN
    { T_GHOST, T_PSYCHIC, T_FAIRY },    // DUSK
    { T_DARK, T_POISON, T_GHOST },      // NIGHT
    { T_WATER, T_BUG, T_GRASS },        // RAIN
    { T_ELECTRIC, T_DRAGON, T_WATER },  // STORM
    { T_ICE, T_STEEL, T_WATER },        // SNOW
    { T_PSYCHIC, T_DRAGON, T_ICE },     // FOG
  };

  return T[cond < TOWN_PARK_CONDS ? cond : TOWN_PARK_DAY];
}

// A species that may wander: drawable, its pack installed, not a legendary
// and not a mythical. The wild pool's filters, minus the level (nothing here
// is fought), plus the mythicals, which are met their own way.
static bool townCanWander(int16_t d) {
  return DEX_TBL[d].rarity != R_LEGENDARIO && speciesHasArt(d) && regionAvailable(regionOfDex(d)) &&
         !forkIsMythical(d);
}
static bool townFavoured(int16_t d, const uint8_t *types) {
  for (uint8_t i = 0; i < TOWN_WANDER_TYPES; i++)
    if (DEX_TBL[d].type1 == types[i] || DEX_TBL[d].type2 == types[i]) return true;
  return false;
}
static uint32_t townMix(uint32_t h) {
  h ^= h >> 16; h *= 0x7FEB352Du;
  h ^= h >> 15; h *= 0x846CA68Bu;
  h ^= h >> 16;
  return h;
}

uint8_t townWanderers(uint8_t region, uint32_t day, uint8_t hour, uint8_t cond, int16_t out[TOWN_WANDER_MAX]) {
  uint16_t lo = 1, hi = DEX_COUNT;
  if (region < REGION_COUNT && region != REGION_ALL) { lo = REGIONS[region].lo; hi = REGIONS[region].hi; }
  if (hi > DEX_COUNT) hi = DEX_COUNT;
  const uint8_t *types = townParkTypes(cond);
  // Two passes rather than a candidate list, as wildPickSpecies() does.
  uint16_t all = 0, fav = 0;
  for (uint16_t d = lo; d <= hi; d++) {
    if (!townCanWander((int16_t)d)) continue;
    all++;
    if (townFavoured((int16_t)d, types)) fav++;
  }
  if (!all) return 0;
  const uint32_t seed = townMix(day * 24u + hour) ^ townMix(0x51ED0000u + region * 64u + cond);
  uint8_t n = 1 + seed % TOWN_WANDER_MAX;
  if (n > all) n = (uint8_t)all;
  uint8_t got = 0;
  for (uint8_t i = 0; got < n && i < 4 * TOWN_WANDER_MAX; i++) {
    const uint32_t r = townMix(seed + 0x9E3779B9u * (i + 1));
    const bool wantFav = fav && r % 100 < TOWN_WANDER_FAV_PCT;
    uint16_t want = (uint16_t)((r >> 8) % (wantFav ? fav : all));
    int16_t pick = 0;
    for (uint16_t d = lo; d <= hi && !pick; d++) {
      if (!townCanWander((int16_t)d) || (wantFav && !townFavoured((int16_t)d, types))) continue;
      if (!want) pick = (int16_t)d;
      else want--;
    }
    bool dup = false;
    for (uint8_t k = 0; k < got; k++) dup |= out[k] == pick;
    if (pick && !dup) out[got++] = pick;
  }
  return got;
}

uint8_t townWanderersNow(const Pet &p, int16_t out[TOWN_WANDER_MAX]) {
  const uint32_t e = p.lastSeenEpoch;
  const uint8_t cond = townParkCondition(forkWeather(), forkSkyPhase(e));
  return townWanderers(p.region, townDayOf(p), (uint8_t)((e % 86400u) / 3600u), cond, out);
}

bool townMet(int16_t dex) {
  return dex >= 1 && dex <= DEX_COUNT && (gTown.met[dex >> 3] >> (dex & 7)) & 1;
}
uint16_t townMetCountOf(const TownState &s) {
  uint16_t n = 0;
  for (int16_t d = 1; d <= DEX_COUNT; d++) n += (s.met[d >> 3] >> (d & 7)) & 1;
  return n;
}
uint16_t townMetCount() { return townMetCountOf(gTown); }
uint8_t townParkSee(Pet &p) {
  if (!forkFeatures()) return 0;
  int16_t w[TOWN_WANDER_MAX];
  const uint8_t n = townWanderersNow(p, w);
  uint8_t fresh = 0;
  for (uint8_t i = 0; i < n; i++)
    if (!townMet(w[i])) { gTown.met[w[i] >> 3] |= 1u << (w[i] & 7); fresh++; }
  if (fresh) { townSave(); townStampPoll(p); }
  return fresh;
}

uint8_t townCanPlay(const Pet &p) {
  if (p.isEgg() || p.awaitingStarter()) return TOWN_EGG;
  if (p.ceremony != CER_NONE) return TOWN_BUSY;
  if (p.sleeping) return TOWN_ASLEEP;
  if (forkAway(p)) return TOWN_AWAY;
  if (p.energy < TOWN_PLAY_ENERGY) return TOWN_TIRED;
  return TOWN_OK;
}

bool townPlay(Pet &p, TownPlay *out) {
  if (!forkFeatures() || townCanPlay(p) != TOWN_OK) return false;
  townRollDay(p);
  TownPlay t;
  t.sick = forkSick(p);
  t.capped = gTown.playToday >= TOWN_PLAY_DAY;
  uint8_t joy = TOWN_PLAY_JOY;
  if (t.sick) joy /= 2;
  if (joy > TOWN_PLAY_DAY - gTown.playToday) joy = TOWN_PLAY_DAY - gTown.playToday;
  gTown.fetches++;
  if (joy) {
    const uint8_t joy0 = p.joy;
    p.forkTouchCare((int8_t)joy, 0);
    t.joy = p.joy - joy0;
    gTown.playToday += joy;
    // Only a fetch that gave something is worth a write: past the cap a
    // player may throw all evening, and the count rides with the next save.
    p.saveNow();
    townSave();
  }
  townStampPoll(p);   // the tenth fetch stamps, capped or not
  if (out) *out = t;
  Serial.printf("town: fetch, joy +%u%s%s\n", t.joy, t.sick ? " (sick)" : "", t.capped ? " (capped)" : "");
  return true;
}

// --- the park games (community plan, phase D) ------------------------------------
//
// Fishing and Rhythm. Their rules are fork_fishing.h and fork_rhythm.h; this is
// only what a round pays, and it shares the fetch's day (gTown.playToday).

uint8_t townGameJoyFor(uint8_t game, uint16_t score, uint8_t tier) {
  if (game >= TOWN_GAMES || !score) return 0;
  const uint16_t full = TOWN_GAME_FULL[game];
  uint16_t base = score >= full ? TOWN_GAME_JOY : (uint16_t)((uint32_t)score * TOWN_GAME_JOY / full);
  if (!base) base = 1;   // anything scored is worth something
  const uint16_t j = forkTrainPay(base, tier);
  return (uint8_t)(j > 255 ? 255 : j);
}

uint16_t townGameBest(uint8_t game) { return game < TOWN_GAMES ? gTown.gameBest[game] : 0; }

bool townGamePay(Pet &p, uint8_t game, uint16_t score, uint8_t rares, uint8_t tier, TownGame *out) {
  if (!forkFeatures() || game >= TOWN_GAMES) return false;
  // Asleep, an egg or a ceremony cannot have started a round; TIRED can arise
  // DURING one (a round costs energy only at its end), so it is not asked.
  const uint8_t why = townCanPlay(p);
  if (why != TOWN_OK && why != TOWN_TIRED) return false;
  townRollDay(p);
  TownGame t;
  t.sick = forkSick(p);
  t.capped = gTown.playToday >= TOWN_PLAY_DAY;
  t.record = score > gTown.gameBest[game];
  if (t.record) gTown.gameBest[game] = score;
  if (score) {
    gTown.gamesPlayed++;
    uint16_t joy = townGameJoyFor(game, score, tier);
    const uint8_t bond = game == TOWN_GAME_RHYTHM ? (uint8_t)(1 + joy / 4) : 0;
    if (t.sick) joy /= 2;
    if (joy > (uint16_t)(TOWN_PLAY_DAY - gTown.playToday)) joy = TOWN_PLAY_DAY - gTown.playToday;
    const uint8_t joy0 = p.joy, bond0 = p.bond;
    p.forkTouchCare((int8_t)joy, bond);   // saves when the bond moved
    t.joy = p.joy - joy0;
    t.bond = p.bond - bond0;
    gTown.playToday += (uint8_t)joy;
    p.energy = p.energy > TOWN_PLAY_ENERGY + TOWN_GAME_ENERGY ? p.energy - TOWN_GAME_ENERGY
             : p.energy > TOWN_PLAY_ENERGY ? TOWN_PLAY_ENERGY : p.energy;
    const uint32_t today = townDay(p) + 1;
    if (game == TOWN_GAME_FISH && rares && gTown.fishItemDay != today) {
      t.item = bag.grantWeightedDrop((uint32_t)random(0x7fffffff));
      if (t.item) gTown.fishItemDay = today;   // add() saved the bag
    }
    p.saveNow();
  }
  if (score || t.record) townSave();
  if (out) *out = t;
  Serial.printf("town: %s round %u, joy +%u bond +%u item %u%s%s\n", game == TOWN_GAME_FISH ? "fishing" : "rhythm",
                (unsigned)score, t.joy, t.bond, t.item, t.sick ? " (sick)" : "", t.capped ? " (capped)" : "");
  return true;
}

// --- the Pokemon Center (phase 5) ---------------------------------------------------

uint8_t townLowestNeed(const Pet &p, uint8_t *value) {
  const uint8_t v[TOWN_NEEDS] = { p.fullness, p.joy, p.energy, p.hygiene };
  uint8_t lo = 0;
  for (uint8_t i = 1; i < TOWN_NEEDS; i++)
    if (v[i] < v[lo]) lo = i;
  if (value) *value = v[lo];
  return lo;
}

bool townCureFree(const Pet &p) { return gTown.cureDay != townDay(p) + 1; }
uint16_t townCurePrice(const Pet &p) { return townCureFree(p) ? 0 : TOWN_CURE_PRICE; }

uint8_t townCanCure(const Pet &p) {
  if (p.isEgg() || p.awaitingStarter()) return TOWN_EGG;
  if (p.ceremony != CER_NONE) return TOWN_BUSY;
  if (p.sleeping) return TOWN_ASLEEP;
  if (forkAway(p)) return TOWN_AWAY;
  if (!forkSick(p)) return TOWN_NOTSICK;
  if (forkData.st.coins < townCurePrice(p)) return TOWN_NOCOINS;
  return TOWN_OK;
}

bool townCure(Pet &p, TownCure *out) {
  if (!forkFeatures() || townCanCure(p) != TOWN_OK) return false;
  TownCure c;
  c.free = townCureFree(p);
  c.paid = townCurePrice(p);
  if (!forkHeal(p)) return false;   // townCanCure() said sick: cannot happen
  if (c.paid) {
    forkData.st.coins -= c.paid;
    forkData.markDirty();
    forkFlush();
  }
  if (c.free) gTown.cureDay = townDay(p) + 1;
  gTown.cures++;
  townSave();
  townStampPoll(p);
  if (out) *out = c;
  Serial.printf("town: cured at the Center, %s\n", c.free ? "free" : "paid");
  return true;
}

// --- the stamp card ------------------------------------------------------------
//
// Row by row in TOWN_* order: the first visit, then three of the place's own
// milestones. Each asks a counter the record already keeps.
const TownStampDef TOWN_STAMP_DEF[TOWN_STAMPS] = {
  { TOWN_STK_VISITS, 1 }, { TOWN_STK_VISITS, 10 }, { TOWN_STK_BUYS, 1 },    { TOWN_STK_DEALS, 1 },        // Mart
  { TOWN_STK_VISITS, 1 }, { TOWN_STK_TREATS, 1 },  { TOWN_STK_TREATS, 10 }, { TOWN_STK_FLAVORS, FLAVOR_COUNT },  // cafe
  { TOWN_STK_VISITS, 1 }, { TOWN_STK_FETCHES, 10 }, { TOWN_STK_MET, 10 },   { TOWN_STK_MET, 25 },         // park
  { TOWN_STK_VISITS, 1 }, { TOWN_STK_VISITS, 10 }, { TOWN_STK_CURES, 1 },   { TOWN_STK_CURES, 3 },        // Center
};

static uint32_t stampCounter(const TownState &s, uint8_t i) {
  const uint8_t place = i / TOWN_STAMP_ROW;
  switch (TOWN_STAMP_DEF[i].kind) {
    case TOWN_STK_VISITS:  return s.visits[place];
    case TOWN_STK_BUYS:    return s.martBuys;
    case TOWN_STK_DEALS:   return s.dealBuys;
    case TOWN_STK_TREATS:  return s.treats;
    case TOWN_STK_FLAVORS: return (uint32_t)__builtin_popcount(s.flavorsEver);
    case TOWN_STK_FETCHES: return s.fetches;
    case TOWN_STK_MET:     return townMetCountOf(s);
    case TOWN_STK_CURES:   return s.cures;
    default:               return 0;
  }
}

bool townStampProgress(const TownState &s, uint8_t i, uint32_t *have, uint32_t *need) {
  if (i >= TOWN_STAMPS) return false;
  const uint32_t n = TOWN_STAMP_DEF[i].need, h = stampCounter(s, i);
  if (have) *have = h < n ? h : n;
  if (need) *need = n;
  return true;
}

bool townStampOf(const TownState &s, uint8_t i) {
  return i < TOWN_STAMPS && stampCounter(s, i) >= TOWN_STAMP_DEF[i].need;
}

uint16_t townStampMask(const TownState &s) {
  uint16_t m = 0;
  for (uint8_t i = 0; i < TOWN_STAMPS; i++)
    if (townStampOf(s, i)) m |= (uint16_t)(1u << i);
  return m;
}
uint16_t townStamps() { return townStampMask(gTown); }
uint8_t townStampCount() { return (uint8_t)__builtin_popcount(townStamps()); }

uint8_t townStampHat(uint8_t place) {
  switch (place) {
    case TOWN_MART:   return FORK_ACC_VISOR;
    case TOWN_CAFE:   return FORK_ACC_CHEF;
    case TOWN_PARK:   return FORK_ACC_SUNHAT;
    case TOWN_CENTER: return FORK_ACC_NURSE;
    default:          return FORK_ACC_NONE;
  }
}

const char *townStampText(uint8_t i, char *buf, size_t n) {
  if (!buf || !n) return "";
  buf[0] = 0;
  if (i >= TOWN_STAMPS) return buf;
  const unsigned need = TOWN_STAMP_DEF[i].need;
  switch (TOWN_STAMP_DEF[i].kind) {
    case TOWN_STK_VISITS:
      if (need == 1) snprintf(buf, n, "%s", FT(FS_STAMP_VISIT));
      else snprintf(buf, n, FT(FS_STAMP_VISITS_FMT), need);
      break;
    case TOWN_STK_BUYS:    snprintf(buf, n, "%s", FT(FS_STAMP_BUY)); break;
    case TOWN_STK_DEALS:   snprintf(buf, n, "%s", FT(FS_STAMP_DEAL)); break;
    case TOWN_STK_TREATS:
      if (need == 1) snprintf(buf, n, "%s", FT(FS_STAMP_TREAT));
      else snprintf(buf, n, FT(FS_STAMP_TREATS_FMT), need);
      break;
    case TOWN_STK_FLAVORS: snprintf(buf, n, "%s", FT(FS_STAMP_FLAVORS)); break;
    case TOWN_STK_FETCHES: snprintf(buf, n, FT(FS_STAMP_FETCHES_FMT), need); break;
    case TOWN_STK_MET:     snprintf(buf, n, FT(FS_STAMP_MET_FMT), need); break;
    case TOWN_STK_CURES:
      if (need == 1) snprintf(buf, n, "%s", FT(FS_STAMP_CURE));
      else snprintf(buf, n, FT(FS_STAMP_CURES_FMT), need);
      break;
  }
  return buf;
}

void townStampPoll(Pet &p) {
  if (!forkFeatures()) return;
  const uint16_t m = townStamps();
  bool dirty = false;
  // New stamps: one banner, naming the stamp when there is one (a save from
  // before the card can have earned several at once).
  // When the card is completed now, the medal's banner says so, and the queue
  // holds four: the count would be the one dropped behind three hats.
  const bool medalNow = m == TOWN_STAMP_ALL && !(gTown.stampPaid & TOWN_PAID_MEDAL);
  const uint16_t fresh = m & (uint16_t)~gTown.stampSeen;
  if (fresh && medalNow) {
    gTown.stampSeen |= fresh;
    dirty = true;
  } else if (fresh) {
    const int n = __builtin_popcount(fresh);
    char l2[32];
    if (n == 1) {
      const uint8_t i = (uint8_t)__builtin_ctz(fresh);
      char what[28];
      snprintf(l2, sizeof(l2), "%s", townStampText(i, what, sizeof(what)));
      forkBannerPush(FT(FS_STAMP_NEW), l2);
    } else {
      snprintf(l2, sizeof(l2), FT(FS_STAMPS_NEW_FMT), (unsigned)n);
      forkBannerPush(FT(FS_STAMP_NEW), l2);
    }
    gTown.stampSeen |= fresh;
    dirty = true;
  }
  // A full row: its place's hat, once. forkAccGive() says so itself.
  for (uint8_t place = 0; place < TOWN_PLACES; place++) {
    if (!townStampRowFull(m, place) || (gTown.stampPaid & (1u << place))) continue;
    forkAccGive(townStampHat(place));   // false if already owned: still paid
    gTown.stampPaid |= (uint8_t)(1u << place);
    dirty = true;
  }
  // The whole card: one medal, once ever.
  if (medalNow) {
    gTown.stampPaid |= TOWN_PAID_MEDAL;
    if (p.totalMedals < 0xFFFF) p.totalMedals++;
    p.saveNow();
    forkBannerPush(FT(FS_STAMP_FULL), FT(FS_STAMP_MEDAL));
    dirty = true;
  }
  if (dirty) {
    townSave();
    Serial.printf("town: stamps 0x%04x, paid 0x%02x\n", m, gTown.stampPaid);
  }
}

void townMartBought(Pet &p, bool deal) {
  if (!forkFeatures()) return;
  gTown.martBuys++;
  if (deal) gTown.dealBuys++;
  townSave();
  townStampPoll(p);
}

// --- the record ------------------------------------------------------------------
//
// Body, by byte offset, APPEND ONLY:
//   +0  u32 day   +4 u8 joyToday   +5 u8 bondToday   +6 u8 places (TOWN_PLACES when written)
//   +7  u8 pad    +8 u16 visits[places]   then u32 outings
//   phase 3, after outings (call it +o):
//   +o  u32 tasteKey   +4 u8 tasteTried   +5 u8 treatsToday   +6 u8 flavorsEver
//   +7  u8 pad         +8 u32 treats
//   phase 4, after the cafe (call it +k):
//   +k  u8 playToday   +1 u8 pad   +2 u16 metBytes   +4 u32 fetches
//   +8  u8 met[metBytes]   bit d = dex d
//   phase 5, after the met bitmap (call it +c):
//   +c  u32 cureDay (townDayOf() + 1 of the last free cure, 0 never)   +4 u32 cures
//   phase 6, after the Center (call it +s):
//   +s  u32 martBuys   +4 u32 dealBuys   +8 u16 stampSeen   +10 u8 stampPaid   +11 u8 pad
//   the park games, after the stamp card (call it +g):
//   +g  u16 gameBest[FISH]   +2 u16 gameBest[RHYTHM]   +4 u32 fishItemDay   +8 u32 gamesPlayed
// The met bitmap carries its own length, like the visits: a build with a
// bigger dex reads this one's prefix, and this one ignores a bigger tail.
// The visit array carries its own length, so a later build with more places
// reads this one's prefix and a this-build reader ignores a later one's extra.
// A record from before phase 3 ends at outings and reads the cafe as empty.
#define TWN_FIXED 8
#define TWN_CAFE  TOWN_CAFE_BLOCK
#define TWN_PARK  8
#define TWN_CENTER TOWN_CENTER_BLOCK
#define TWN_STAMP TOWN_STAMP_BLOCK
#define TWN_GAMES TOWN_GAMES_BLOCK
static_assert(TOWN_GAMES == 2, "the games block holds two records; a third game appends its own block");
static_assert(TOWN_MET_BYTES - 1 == (DEX_COUNT >> 3), "the met bitmap holds bit DEX_COUNT in its last byte");
static_assert(TOWN_PARK_BLOCK == TWN_PARK + TOWN_MET_BYTES, "the park block is its fixed part and the bitmap");

uint16_t townEncode(const TownState &s, uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t cafe = CKPT_HDR + TWN_FIXED + 2 * TOWN_PLACES + 4;
  const size_t park = cafe + TWN_CAFE;
  const size_t center = park + TWN_PARK + TOWN_MET_BYTES;
  const size_t stamp = center + TWN_CENTER;
  const size_t games = stamp + TWN_STAMP;
  const size_t bodyEnd = games + TWN_GAMES;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  ckptWr32(b + 0, s.day);
  b[4] = s.joyToday;
  b[5] = s.bondToday;
  b[6] = TOWN_PLACES;
  for (uint8_t i = 0; i < TOWN_PLACES; i++) ckptWr16(b + TWN_FIXED + 2 * i, s.visits[i]);
  ckptWr32(b + TWN_FIXED + 2 * TOWN_PLACES, s.outings);
  uint8_t *c = buf + cafe;
  ckptWr32(c + 0, s.tasteKey);
  c[4] = s.tasteTried;
  c[5] = s.treatsToday;
  c[6] = s.flavorsEver;
  ckptWr32(c + 8, s.treats);
  uint8_t *k = buf + park;
  k[0] = s.playToday;
  ckptWr16(k + 2, TOWN_MET_BYTES);
  ckptWr32(k + 4, s.fetches);
  memcpy(k + TWN_PARK, s.met, TOWN_MET_BYTES);
  uint8_t *e = buf + center;
  ckptWr32(e + 0, s.cureDay);
  ckptWr32(e + 4, s.cures);
  uint8_t *m = buf + stamp;
  ckptWr32(m + 0, s.martBuys);
  ckptWr32(m + 4, s.dealBuys);
  ckptWr16(m + 8, s.stampSeen);
  m[10] = s.stampPaid;
  uint8_t *g = buf + games;
  ckptWr16(g + 0, s.gameBest[TOWN_GAME_FISH]);
  ckptWr16(g + 2, s.gameBest[TOWN_GAME_RHYTHM]);
  ckptWr32(g + 4, s.fishItemDay);
  ckptWr32(g + 8, s.gamesPlayed);
  return ckptSeal(buf, bodyEnd, TOWN_MAGIC, TOWN_VERSION, generation);
}

bool townDecode(const uint8_t *buf, uint16_t n, TownState &out) {
  out = TownState();
  if (n < CKPT_HDR + TWN_FIXED + CKPT_CRC) return false;
  const size_t body = n - CKPT_HDR - CKPT_CRC;
  const uint8_t *b = buf + CKPT_HDR;
  const uint8_t places = b[6];
  if (places == 0 || TWN_FIXED + 2u * places + 4u > body) return false;
  TownState s;
  s.day = ckptRd32(b + 0);
  s.joyToday = b[4];
  s.bondToday = b[5];
  if (s.joyToday > TOWN_JOY_DAY || s.bondToday > TOWN_BOND_DAY) return false;
  for (uint8_t i = 0; i < places && i < TOWN_PLACES; i++) s.visits[i] = ckptRd16(b + TWN_FIXED + 2 * i);
  s.outings = ckptRd32(b + TWN_FIXED + 2 * places);
  const size_t cafe = TWN_FIXED + 2u * places + 4u;
  if (cafe + TWN_CAFE <= body) {   // absent before phase 3: the cafe reads empty
    const uint8_t *c = b + cafe;
    const uint8_t all = (1u << FLAVOR_COUNT) - 1;
    s.tasteKey = ckptRd32(c + 0);
    s.tasteTried = c[4] & all;
    s.treatsToday = c[5];
    s.flavorsEver = c[6] & all;
    s.treats = ckptRd32(c + 8);
    const size_t park = cafe + TWN_CAFE;
    if (park + TWN_PARK <= body) {   // absent before phase 4: the park reads empty
      const uint8_t *k = b + park;
      const uint16_t metBytes = ckptRd16(k + 2);
      if (park + TWN_PARK + metBytes > body || k[0] > TOWN_PLAY_DAY) return false;
      s.playToday = k[0];
      s.fetches = ckptRd32(k + 4);
      memcpy(s.met, k + TWN_PARK, metBytes < TOWN_MET_BYTES ? metBytes : TOWN_MET_BYTES);
      s.met[0] &= ~1u;   // there is no dex 0
      s.met[DEX_COUNT >> 3] &= (uint8_t)((2u << (DEX_COUNT & 7)) - 1);   // nor anything past the dex
      const size_t center = park + TWN_PARK + metBytes;
      if (center + TWN_CENTER <= body) {   // absent before phase 5: no cure taken yet
        const uint8_t *e = b + center;
        s.cureDay = ckptRd32(e + 0);
        s.cures = ckptRd32(e + 4);
        const size_t stamp = center + TWN_CENTER;
        if (stamp + TWN_STAMP <= body) {   // absent before phase 6: nothing announced or paid yet
          const uint8_t *m = b + stamp;
          s.martBuys = ckptRd32(m + 0);
          s.dealBuys = ckptRd32(m + 4);
          s.stampSeen = ckptRd16(m + 8) & TOWN_STAMP_ALL;
          s.stampPaid = m[10] & (((1u << TOWN_PLACES) - 1) | TOWN_PAID_MEDAL);
          const size_t games = stamp + TWN_STAMP;
          if (games + TWN_GAMES <= body) {   // absent before the park games: no rounds yet
            const uint8_t *g = b + games;
            s.gameBest[TOWN_GAME_FISH] = ckptRd16(g + 0);
            s.gameBest[TOWN_GAME_RHYTHM] = ckptRd16(g + 2);
            s.fishItemDay = ckptRd32(g + 4);
            s.gamesPlayed = ckptRd32(g + 8);
          }
        }
      }
    }
  }
  out = s;
  return true;
}

static Preferences gTownPrefs;   // its own handle, never copied
static bool gTownOpen = false;
static uint32_t gTownGen = 0;

void townBegin() {
  gTown = TownState();
  gTownGen = 0;
  if (!forkFeatures()) return;
  if (!gTownOpen) gTownOpen = gTownPrefs.begin("tamapoke", false);
  if (!gTownOpen) {
    Serial.println("save: NVS would not open for the town record");
    return;
  }
  static uint8_t buf[TOWN_CAP];
  const uint16_t n = ckptReadNewest(gTownPrefs, "twnA", "twnB", TOWN_MAGIC, buf, sizeof(buf));
  if (!n) return;
  gTownGen = ckptRd32(buf + 8);
  if (!townDecode(buf, n, gTown)) Serial.println("save: the town record did not decode");
}

bool townSave() {
  if (!forkFeatures() || !gTownOpen) return false;
  static uint8_t buf[TOWN_CAP];
  const uint32_t next = gTownGen + 1;
  const uint16_t n = townEncode(gTown, buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "twnA", "twnB");
  if (gTownPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the town record (%s) did not write\n", key);
    return false;
  }
  gTownGen = next;
  return true;
}

void townPrint(const Pet &p) {
  static const char *const NAME[TOWN_PLACES] = { "mart", "cafe", "park", "center" };
  static const char *const LIKE[3] = { "meh", "likes", "not a fan" };
  Serial.printf("town: day %lu  joy %u/%u  bond %u/%u  outings %lu  can go: %u\n",
                (unsigned long)gTown.day, gTown.joyToday, TOWN_JOY_DAY, gTown.bondToday, TOWN_BOND_DAY,
                (unsigned long)gTown.outings, townCanGo(p));
  for (uint8_t i = 0; i < TOWN_PLACES; i++)
    Serial.printf("  %-6s visits %u  %s\n", NAME[i], gTown.visits[i], LIKE[townLikeOf(p, i)]);
  static const char *const FLAV[FLAVOR_COUNT] = { "spicy", "dry", "sweet", "bitter", "sour" };
  const uint8_t t = p.isEgg() ? 0 : tasteFromIVs(p.ivAtk, p.ivDef, p.ivSpe, p.ivHp, p.shiny);
  const uint8_t like = tasteLikes(t), hate = tasteDislikes(t), known = townTasteKnown(p);
  Serial.printf("cafe: treats %u/%u today, %lu ever  taste %u (likes %s, dislikes %s)  tried 0x%02x  card %s\n",
                gTown.treatsToday, TOWN_TREATS_DAY, (unsigned long)gTown.treats, t,
                like < FLAVOR_COUNT ? FLAV[like] : "-", hate < FLAVOR_COUNT ? FLAV[hate] : "-",
                townTasteTried(p), known < FLAVOR_COUNT ? FLAV[known] : known == FLAVOR_COUNT ? "any" : "?");
  int16_t w[TOWN_WANDER_MAX];
  const uint8_t n = townWanderersNow(p, w);
  Serial.printf("park: play %u/%u today, %lu fetches  met %u  out now:", gTown.playToday, TOWN_PLAY_DAY,
                (unsigned long)gTown.fetches, townMetCount());
  for (uint8_t i = 0; i < n; i++) Serial.printf(" %s", DEX_TBL[w[i]].name);
  Serial.println();
  static const char *const NEED[TOWN_NEEDS] = { "food", "joy", "energy", "hygiene" };
  uint8_t v = 0;
  const uint8_t lo = townLowestNeed(p, &v);
  Serial.printf("center: cures %lu  free today %s  can cure: %u  lowest %s %u  mistakes %u\n",
                (unsigned long)gTown.cures, townCureFree(p) ? "yes" : "no", townCanCure(p),
                NEED[lo], v, p.careMistakes);
  Serial.printf("games: fishing best %u  rhythm best %u  rounds %lu  item found today %s\n",
                gTown.gameBest[TOWN_GAME_FISH], gTown.gameBest[TOWN_GAME_RHYTHM],
                (unsigned long)gTown.gamesPlayed, gTown.fishItemDay == townDay(p) + 1 ? "yes" : "no");
}
