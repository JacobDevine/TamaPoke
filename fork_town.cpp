// ANDROID FORK: the Town's rules and record. See fork_town.h.
#include "fork_town.h"
#include <Preferences.h>
#include <string.h>
#include "ckpt.h"
#include "dex.h"
#include "types.h"
#include "fork.h"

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

bool townGo(Pet &p, uint8_t place, TownOuting *out) {
  if (!forkFeatures() || place >= TOWN_PLACES || townCanGo(p) != TOWN_OK) return false;
  const uint32_t day = townDay(p);
  if (day != gTown.day) { gTown.day = day; gTown.joyToday = 0; gTown.bondToday = 0; }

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
  if (out) *out = o;
  Serial.printf("town: went to %u, like %u, joy +%u bond +%u%s%s\n", place, o.like, o.joy, o.bond,
                o.sick ? " (sick)" : "", o.capped ? " (capped)" : "");
  return true;
}

// --- the record ------------------------------------------------------------------
//
// Body, by byte offset, APPEND ONLY:
//   +0  u32 day   +4 u8 joyToday   +5 u8 bondToday   +6 u8 places (TOWN_PLACES when written)
//   +7  u8 pad    +8 u16 visits[places]   then u32 outings
// The visit array carries its own length, so a later build with more places
// reads this one's prefix and a this-build reader ignores a later one's extra.
#define TWN_FIXED 8

uint16_t townEncode(const TownState &s, uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t bodyEnd = CKPT_HDR + TWN_FIXED + 2 * TOWN_PLACES + 4;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  ckptWr32(b + 0, s.day);
  b[4] = s.joyToday;
  b[5] = s.bondToday;
  b[6] = TOWN_PLACES;
  for (uint8_t i = 0; i < TOWN_PLACES; i++) ckptWr16(b + TWN_FIXED + 2 * i, s.visits[i]);
  ckptWr32(b + TWN_FIXED + 2 * TOWN_PLACES, s.outings);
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
}
