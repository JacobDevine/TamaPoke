// ANDROID FORK: held items. See fork_held.h.
#include "fork_held.h"
#include "fork.h"
#include "fork_card.h"      // cardFamilyRoot()
#include "fork_denloot.h"   // FX_*, denModsApply() and the charms' arithmetic
#include "fork_items.h"     // ICON_*
#include "ckpt.h"
#include "dex.h"
#include "moves.h"
#include "party.h"
#include "pet.h"
#include <Preferences.h>
#include <string.h>

// APPEND-ONLY BELOW HERE: an id is stored raw in the record and on the wire.
const HeldItem HELD_TBL[] = {
  { "-", FX_NONE, 0, ICON_NONE, 0 },                              // 0: nothing held
  { "LEFTOVERS", FX_LEFTOVERS, 6, ICON_CHARM1 + 1, 100 },         // 1
  { "FOCUS SASH", FX_SASH, 0, ICON_CHARM1 + 6, 90 },              // 2
  { "SITRUS BERRY", FX_SITRUS, 25, ICON_CHARM1 + 14, 50 },        // 3
  { "ORAN BERRY", FX_SITRUS, 10, ICON_ORAN, 20 },                 // 4
  { "LUM BERRY", FX_LUM, 0, ICON_LUM, 40 },                       // 5
  { "QUICK CLAW", FX_QUICK, 0, ICON_CHARM1 + 5, 70 },             // 6
  { "MUSCLE BAND", FX_PHYS, 10, ICON_CHARM1 + 3, 70 },            // 7
  { "WISE GLASSES", FX_SPEC, 10, ICON_CHARM1 + 4, 70 },           // 8
  // the type boosters, in PkType order: HELD_BOOST0 + type
  { "SILK SCARF", FX_TYPE, T_NORMAL, ICON_CHARM1 + 15, 50 },      // 9
  { "CHARCOAL", FX_TYPE, T_FIRE, ICON_CHARM1 + 16, 50 },
  { "MYSTIC WATER", FX_TYPE, T_WATER, ICON_CHARM1 + 17, 50 },
  { "MAGNET", FX_TYPE, T_ELECTRIC, ICON_CHARM1 + 18, 50 },
  { "MIRACLE SEED", FX_TYPE, T_GRASS, ICON_CHARM1 + 19, 50 },
  { "NEVERMELTICE", FX_TYPE, T_ICE, ICON_CHARM1 + 20, 50 },
  { "BLACK BELT", FX_TYPE, T_FIGHTING, ICON_CHARM1 + 21, 50 },
  { "POISON BARB", FX_TYPE, T_POISON, ICON_CHARM1 + 22, 50 },
  { "SOFT SAND", FX_TYPE, T_GROUND, ICON_CHARM1 + 23, 50 },
  { "SHARP BEAK", FX_TYPE, T_FLYING, ICON_CHARM1 + 24, 50 },
  { "TWISTEDSPOON", FX_TYPE, T_PSYCHIC, ICON_CHARM1 + 25, 50 },
  { "SILVERPOWDER", FX_TYPE, T_BUG, ICON_CHARM1 + 26, 50 },
  { "HARD STONE", FX_TYPE, T_ROCK, ICON_CHARM1 + 27, 50 },
  { "SPELL TAG", FX_TYPE, T_GHOST, ICON_CHARM1 + 28, 50 },
  { "DRAGON FANG", FX_TYPE, T_DRAGON, ICON_CHARM1 + 29, 50 },
  { "BLACKGLASSES", FX_TYPE, T_DARK, ICON_CHARM1 + 30, 50 },
  { "METAL COAT", FX_TYPE, T_STEEL, ICON_CHARM1 + 31, 50 },
  { "FAIRY FEATHER", FX_TYPE, T_FAIRY, ICON_CHARM1 + 32, 50 },    // 26
};
static_assert(sizeof(HELD_TBL) / sizeof(HELD_TBL[0]) == HELD_COUNT, "HELD_COUNT is the table's size");
#define HELD_BOOST0 9
static_assert(HELD_LEFTOVERS == 1 && HELD_FOCUS_SASH == 2 && HELD_SITRUS == 3 && HELD_ORAN == 4 &&
              HELD_LUM == 5 && HELD_QUICK_CLAW == 6, "the named rows of HELD_TBL (fork_held.h)");
static_assert(sizeof(HELD_TBL) / sizeof(HELD_TBL[0]) == HELD_BOOST0 + TYPE_COUNT,
              "the type boosters are the table's tail, one per type");
static_assert(sizeof(HELD_TBL) / sizeof(HELD_TBL[0]) <= 64, "an id must fit the record's own-count block");

// heldSpent bits
#define HELD_SPENT_SASH 0x01
#define HELD_SPENT_BERRY 0x02
#define HELD_SPENT_LUM 0x04
#define HELD_SPENT_CLAW 0x08

bool heldValid(uint8_t item) { return item > HELD_NONE && item < HELD_COUNT; }
const char *heldName(uint8_t item) { return heldValid(item) ? HELD_TBL[item].name : "-"; }

DenMods heldMods(uint8_t item) {
  DenMods d;
  if (heldValid(item)) denModsApply(d, HELD_TBL[item].fx, HELD_TBL[item].param);
  return d;
}

// --- the record ---------------------------------------------------------------

struct HeldEntry {
  uint32_t key = 0;   // forkCreatureKey()'s bits; 0 = empty
  int16_t root = 0;   // cardFamilyRoot() of its species
  uint8_t item = 0;
};
static HeldEntry gHeld[HELD_MAX];
static uint8_t gHeldN = 0;
static uint8_t gOwned[64];   // by id; [0] unused
static Preferences gHeldPrefs;   // its own handle, never copied
static bool gHeldOpen = false;
static uint32_t gHeldGen = 0;

// body: u8 kinds, u8 entry size, u16 entries, then kinds own-counts, then entries
#define HB_FIXED 4

void heldClear() {
  for (auto &e : gHeld) e = HeldEntry();
  memset(gOwned, 0, sizeof(gOwned));
  gHeldN = 0;
}

uint16_t heldEncode(uint8_t *buf, size_t cap, uint32_t generation) {
  const size_t own = CKPT_HDR + HB_FIXED;
  const size_t ent = own + HELD_COUNT;
  const size_t bodyEnd = ent + (size_t)gHeldN * HELD_ENTRY;
  if (cap < bodyEnd + CKPT_CRC) return 0;
  memset(buf, 0, bodyEnd + CKPT_CRC);
  uint8_t *b = buf + CKPT_HDR;
  b[0] = HELD_COUNT;
  b[1] = HELD_ENTRY;
  ckptWr16(b + 2, gHeldN);
  for (uint8_t i = 1; i < HELD_COUNT; i++) buf[own + i] = gOwned[i];
  for (uint8_t i = 0; i < gHeldN; i++) {
    uint8_t *e = buf + ent + (size_t)i * HELD_ENTRY;
    ckptWr32(e + 0, gHeld[i].key);
    ckptWr16(e + 4, (uint16_t)gHeld[i].root);
    e[6] = gHeld[i].item;
  }
  return ckptSeal(buf, bodyEnd, HELD_MAGIC, HELD_VERSION, generation);
}

// Tolerant, like every fork record: the DIMENSIONS travel in the body, so a
// later build's longer table or wider entry reads as far as this one knows,
// and an item id this build has never heard of loads as nothing held.
bool heldDecode(const uint8_t *buf, uint16_t n) {
  heldClear();
  if (n < CKPT_HDR + HB_FIXED + CKPT_CRC) return false;
  const size_t bodyEnd = n - CKPT_CRC;
  const uint8_t *b = buf + CKPT_HDR;
  const uint8_t kinds = b[0], es = b[1];
  const uint16_t count = ckptRd16(b + 2);
  const size_t own = CKPT_HDR + HB_FIXED;
  const size_t ent = own + kinds;
  if (es < 7 || ent + (size_t)count * es > bodyEnd) return false;
  for (uint8_t i = 1; i < kinds && i < HELD_COUNT; i++)
    gOwned[i] = buf[own + i] > HELD_OWN_MAX ? HELD_OWN_MAX : buf[own + i];
  for (uint16_t i = 0; i < count && gHeldN < HELD_MAX; i++) {
    const uint8_t *e = buf + ent + (size_t)i * es;
    HeldEntry h;
    h.key = ckptRd32(e + 0);
    h.root = (int16_t)ckptRd16(e + 4);
    h.item = e[6];
    if (!h.key || h.root < 1 || h.root > DEX_COUNT || !heldValid(h.item)) continue;
    gHeld[gHeldN++] = h;
  }
  return true;
}

void heldBegin() {
  heldClear();
  gHeldGen = 0;
  if (!forkFeatures()) return;
  if (!gHeldOpen) gHeldOpen = gHeldPrefs.begin("tamapoke", false);
  if (!gHeldOpen) {
    Serial.println("save: NVS would not open for the held items");
    return;
  }
  static uint8_t buf[HELD_BLOB_CAP];
  const uint16_t n = ckptReadNewest(gHeldPrefs, "hldA", "hldB", HELD_MAGIC, buf, sizeof(buf));
  if (!n) return;
  gHeldGen = ckptRd32(buf + 8);
  if (!heldDecode(buf, n)) Serial.println("save: the held items did not decode");
}

bool heldSave() {
  if (!forkFeatures() || !gHeldOpen) return false;
  static uint8_t buf[HELD_BLOB_CAP];
  const uint32_t next = gHeldGen + 1;
  const uint16_t n = heldEncode(buf, sizeof(buf), next);
  if (!n) return false;
  const char *key = ckptSlot(next, "hldA", "hldB");
  if (gHeldPrefs.putBytes(key, buf, n) != n) {
    Serial.printf("save: the held items (%s) did not write\n", key);
    return false;
  }
  gHeldGen = next;
  return true;
}

uint8_t heldOwned(uint8_t item) { return heldValid(item) ? gOwned[item] : 0; }

bool heldAdd(uint8_t item, uint8_t n) {
  if (!forkFeatures() || !heldValid(item) || !n) return false;
  if (gOwned[item] + n > HELD_OWN_MAX) return false;
  gOwned[item] = (uint8_t)(gOwned[item] + n);
  heldSave();
  return true;
}

uint8_t heldKinds() {
  uint8_t k = 0;
  for (uint8_t i = 1; i < HELD_COUNT; i++) if (gOwned[i]) k++;
  return k;
}
uint8_t heldKindAt(uint8_t k) {
  for (uint8_t i = 1; i < HELD_COUNT; i++)
    if (gOwned[i] && k-- == 0) return i;
  return HELD_NONE;
}

static int findEntry(uint32_t key, int16_t root) {
  for (uint8_t i = 0; i < gHeldN; i++)
    if (gHeld[i].key == key && gHeld[i].root == root) return i;
  return -1;
}

uint8_t heldOf(uint32_t key, int16_t dex) {
  if (!forkFeatures() || !key) return HELD_NONE;
  const int i = findEntry(key, cardFamilyRoot(dex));
  return i < 0 ? HELD_NONE : gHeld[i].item;
}

// The entry alone; the caller saves.
static bool setEntry(uint32_t key, int16_t root, uint8_t item) {
  const int i = findEntry(key, root);
  if (!heldValid(item)) {
    if (i >= 0) {
      gHeld[i] = gHeld[gHeldN - 1];
      gHeld[--gHeldN] = HeldEntry();
    }
    return true;
  }
  if (i >= 0) { gHeld[i].item = item; return true; }
  if (gHeldN >= HELD_MAX) return false;
  gHeld[gHeldN].key = key;
  gHeld[gHeldN].root = root;
  gHeld[gHeldN].item = item;
  gHeldN++;
  return true;
}

bool heldGive(uint32_t key, int16_t dex, uint8_t item) {
  if (!forkFeatures() || !key || !gHeldOpen) return false;
  const int16_t root = cardFamilyRoot(dex);
  if (!root || (item && !heldValid(item))) return false;
  const uint8_t old = heldOf(key, dex);
  if (old == item) return true;
  if (item && !gOwned[item]) return false;
  if (old && gOwned[old] >= HELD_OWN_MAX) return false;
  static HeldEntry saved[HELD_MAX];   // static: not on the loop task's stack
  memcpy(saved, gHeld, sizeof(saved));
  const uint8_t savedN = gHeldN;
  static uint8_t savedOwn[sizeof(gOwned)];
  memcpy(savedOwn, gOwned, sizeof(gOwned));
  if (!setEntry(key, root, item)) return false;
  if (item) gOwned[item]--;
  if (old) gOwned[old]++;
  if (!heldSave()) {   // nothing half-done: the bag and the creature agree
    memcpy(gHeld, saved, sizeof(saved));
    gHeldN = savedN;
    memcpy(gOwned, savedOwn, sizeof(gOwned));
    return false;
  }
  return true;
}

bool heldSet(uint32_t key, int16_t dex, uint8_t item) {
  if (!forkFeatures() || !key) return false;
  const int16_t root = cardFamilyRoot(dex);
  if (!root) return false;
  if (!setEntry(key, root, heldValid(item) ? item : HELD_NONE)) return false;
  heldSave();
  return true;
}

uint8_t heldHolders() { return gHeldN; }

uint8_t heldOfPet(const Pet &p) { return p.isEgg() ? HELD_NONE : heldOf(forkCreatureKey(p), p.speciesId); }
uint8_t heldOfMon(const PartyMon &m) {
  if (m.empty()) return HELD_NONE;
  return heldOf(forkKeyOf(m.ivAtk, m.ivDef, m.ivSpe, m.ivHp, m.shiny), m.dex);
}

// --- the Mart -----------------------------------------------------------------

// A stride coprime with the 26 items walks all of them before repeating, and
// never lands on the same one two days running.
uint8_t heldOfDay(uint32_t day) {
  const uint32_t n = HELD_COUNT - 1;
  return (uint8_t)(1 + (day * 7u) % n);
}

uint8_t heldBuy(uint8_t item) {
  if (!forkFeatures() || !heldValid(item) || !gHeldOpen) return FORK_BUY_OFF;
  ForkState &s = forkData.st;
  // Room first, then coins, so a full stack never costs anything.
  if (gOwned[item] >= HELD_OWN_MAX) return FORK_BUY_FULL;
  if (s.coins < HELD_TBL[item].price) return FORK_BUY_COINS;
  // The item is written before the coins: a power cut between the two gives
  // an item away rather than taking coins for nothing.
  if (!heldAdd(item)) return FORK_BUY_FULL;
  s.coins -= HELD_TBL[item].price;
  forkData.markDirty();
  forkFlush();
  return FORK_BUY_OK;
}

// --- in a fight ---------------------------------------------------------------

uint8_t heldForTrainer(int16_t dex, uint8_t slot, uint8_t count, bool hard) {
  if (!forkFeatures() || dex < 1 || dex > DEX_COUNT || !count) return HELD_NONE;
  if (slot + 1 == count) return hard ? HELD_SITRUS : HELD_ORAN;
  if (!hard) return HELD_NONE;
  const uint8_t t = DEX_TBL[dex].type1;
  return t < TYPE_COUNT ? (uint8_t)(HELD_BOOST0 + t) : HELD_NONE;
}

void forkSquadHeld(Combatant &c, uint8_t item) {
  if (!forkFeatures()) return;
  c.held = heldValid(item) ? item : HELD_NONE;
  c.heldSpent = 0;
}

static bool clawReady(const Combatant &c) {
  return c.held && heldMods(c.held).quick && !(c.heldSpent & HELD_SPENT_CLAW);
}
int8_t heldQuickOrder(const Combatant &a, const Combatant &b) {
  const bool qa = clawReady(a), qb = clawReady(b);
  return qa == qb ? 0 : qa ? 1 : -1;
}
void heldClawSpend(Combatant &c) { if (c.held) c.heldSpent |= HELD_SPENT_CLAW; }

uint16_t heldBeforeAct(Combatant &atk, const Combatant &def, uint8_t mv) {
  if ((atk.held || def.held) && mv && mv < MOVE_COUNT) {
    uint32_t p = denModsHitPct(heldMods(atk.held), def, mv, 100, 100);
    p = p * denModsTakenPct(heldMods(def.held), def, mv, 100) / 100;
    atk.dmgPct = (uint8_t)(p > 255 ? 255 : p);
  }
  return def.hp;
}

// A berry, once a fight: the heal, and which berry it was.
static uint16_t berry(Combatant &c, uint8_t *which) {
  if (!c.held || (c.heldSpent & HELD_SPENT_BERRY)) return 0;
  const DenMods d = heldMods(c.held);
  if (!d.sitrus || !denBerryDue(c.hp, c.maxHp)) return 0;
  c.heldSpent |= HELD_SPENT_BERRY;
  const uint16_t was = c.hp;
  c.hp = denHealBy(c.hp, c.maxHp, d.sitrus, false);
  if (which) *which = c.held;
  return (uint16_t)(c.hp - was);
}

static bool lum(Combatant &c) {
  if (!c.held || c.fainted() || (c.heldSpent & HELD_SPENT_LUM) || !heldMods(c.held).lum) return false;
  if (c.ailment == AIL_NONE && !c.confuseTurns) return false;
  c.heldSpent |= HELD_SPENT_LUM;
  c.ailment = AIL_NONE;
  c.ailTurns = 0;
  c.confuseTurns = 0;
  return true;
}

HeldNews heldAfterAct(Combatant &atk, Combatant &def, uint16_t defHpBefore, TurnLog &lg) {
  HeldNews n;
  atk.dmgPct = 100;
  if (&atk == &def) return n;
  // FOCUS SASH: a blow from full that knocked it out leaves 1 HP.
  if (def.held && !(def.heldSpent & HELD_SPENT_SASH) && heldMods(def.held).sash &&
      denSashDue(defHpBefore, def.maxHp, def.hp)) {
    def.hp = 1;
    def.heldSpent |= HELD_SPENT_SASH;
    lg.targetFainted = false;
    n.sash = true;
  }
  n.defHeal = berry(def, &n.defBerry);
  n.atkHeal = berry(atk, &n.atkBerry);
  n.defLum = lum(def);
  n.atkLum = lum(atk);
  return n;
}

uint16_t heldEndTurn(Combatant &c, uint16_t *berryHeal, uint8_t *which) {
  if (berryHeal) *berryHeal = 0;
  if (!c.held || c.fainted()) return 0;
  const uint16_t b = berry(c, which);
  if (berryHeal) *berryHeal = b;
  const DenMods d = heldMods(c.held);
  if (!d.leftovers || c.hp >= c.maxHp) return 0;
  const uint16_t was = c.hp;
  c.hp = denHealBy(c.hp, c.maxHp, d.leftovers, true);
  return (uint16_t)(c.hp - was);
}

void heldPrint() {
  Serial.printf("held: %u holding, %u kinds in the bag\n", gHeldN, heldKinds());
  for (uint8_t i = 1; i < HELD_COUNT; i++)
    if (gOwned[i]) Serial.printf("  %2u %-13s x%u\n", i, HELD_TBL[i].name, gOwned[i]);
  for (uint8_t i = 0; i < gHeldN; i++)
    Serial.printf("  key %06lx  line %d  holds %s\n", (unsigned long)gHeld[i].key, gHeld[i].root,
                  HELD_TBL[gHeld[i].item].name);
}
