// Mythicals are earned, never rolled (fork.h section 21).
//
// The gate: no random pool -- wild, egg, egg region swap -- ever yields one,
// with a companion proving each pool DID yield one before the gate, so "never"
// cannot pass by the pool simply being unable to reach them.
// The earning: completing a region's Pokedex makes its mythical the next
// encounter, through the real startWildBattle(), and catching it ends that.
// And the requirement can always be met: every species "complete" asks for can
// be produced by the wild picker.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_ritual.h"
#include "fork_i18n.h"
#include "i18n.h"
#include "types.h"
#include "ckpt.h"
#include <math.h>
#include "wild.h"
#include "noart.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 0x3E77;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
bool startWildBattle(uint8_t region, bool hard);
extern Pet pet;
extern int16_t wildDex;
extern uint8_t wildIv[4];
extern uint8_t btlMsgCount;
extern char btlMsg[][40];
extern uint16_t gRegionArt;
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

// Every species the wild picker can produce for a region at level 100, over
// every tier and enough rolls to reach each index of the largest pool.
static void wildReach(uint8_t region, bool *seen) {
  memset(seen, 0, sizeof(bool) * (DEX_COUNT + 1));
  for (uint8_t tier = R_EVO; tier <= R_LEGENDARIO; tier++)
    for (uint32_t roll = 0; roll < 1100; roll++) {
      const int16_t d = wildPickSpecies(region, tier, roll, MAX_LEVEL);
      if (d >= 1 && d <= DEX_COUNT) seen[d] = true;
    }
}

static bool anyMythical(const bool *seen) {
  for (int16_t d = 1; d <= DEX_COUNT; d++)
    if (seen[d] && forkIsMythical(d)) return true;
  return false;
}

// Marks every drawable, non-mythical species of a span caught.
static void completeSpan(Pet &p, uint16_t lo, uint16_t hi, int16_t except = 0) {
  for (uint16_t d = lo; d <= hi && d <= DEX_COUNT; d++)
    if (speciesHasArt((int16_t)d) && !forkIsMythical((int16_t)d) && (int16_t)d != except)
      p.noteCaught((int16_t)d, false);
}

// --- part 2's harness -----------------------------------------------------------

static const uint32_t DAY0 = 20400;   // a day number; the hour is added per check
static uint32_t at(uint32_t day, int hh) { return day * 86400u + (uint32_t)hh * 3600u; }

// The live pet, hatched, awake and fit to do a ritual or evolve.
static void live(int16_t dex, uint32_t epoch) {
  pet.dbgHatchAs(dex, false);
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  pet.poops = 0;
  pet.lastSeenEpoch = epoch;
}

// One real ritual through forkRitualBegin()/forkRitualPoll(): the ICE one,
// whatever the creature's type -- a run counts the creature, not the ritual.
static uint32_t gT = 2000000;
static bool doRitual(uint32_t day) {
  static const ForkRitGeom G = { -180, -480, 217, 70 };
  pet.lastSeenEpoch = at(day, 12);
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  forkRitualTestReset();
  forkRitualTestType(T_ICE);
  if (!forkRitualBegin(pet, G, gT)) return false;
  uint8_t res = FORK_RIT_GOING;
  auto tick = [&]() { gT += 20; if (res == FORK_RIT_GOING) res = forkRitualPoll(pet, true, gT); };
  while (res == FORK_RIT_GOING && forkRitualMsLeft(gT) > 0) {
    const ForkRit &R = forkRitual();
    forkRitualDown((int16_t)lroundf(R.p[0].x), (int16_t)lroundf(R.p[0].y), gT); tick();
    forkRitualUp((int16_t)lroundf(R.p[0].x), (int16_t)lroundf(R.p[0].y), gT); tick();
  }
  forkRitualTestType(-1);
  return res == FORK_RIT_DONE;
}

static void walk(uint32_t steps, uint32_t day) {
  ForkStepBucket b = { day, steps };
  forkStepsApply(pet, b, at(day, 12));
}

// An adventure brought to its end the way the keep screen does it.
static void advEnd(uint8_t role, uint32_t otherPlayer, bool won, uint8_t diff) {
  gAdv = AdvRun();
  gAdv.phase = ADV_KEEP;
  gAdv.won = won;
  gAdv.diff = diff;
  gAdv.net.role = role;
  gAdv.net.player[2] = otherPlayer;
  advFinish();
}

// Runs the live pet's ending out through Pet::update(), as the loop does.
static void endWith(bool farewell) {
  if (farewell) pet.startFarewell();
  else pet.release();
  emuAdvanceMs(CEREMONY_MS + 500);
  pet.update(millis());
}

static bool hintFor(const Pet &p, int16_t d, char *h, size_t n) { h[0] = 0; return forkMythicalHint(p, d, h, n); }

int main() {
  setup();
  gRegionArt = 0xFFFF;
  forkData.st = ForkState();   // no steps, runs or latches: only what each section gives
  static bool seen[DEX_COUNT + 1];

  // --- the gate: wild ----------------------------------------------------------
  forkSetFeatures(false);
  wildReach(0, seen);
  ck(seen[151], "companion: with the switch off, Kanto's wild pool does reach MEW");
  forkSetFeatures(true);
  bool wildClean = true;
  for (uint8_t r = 0; r < REGION_COUNT; r++) {
    wildReach(r, seen);
    if (anyMythical(seen)) { wildClean = false; printf("      region %u still rolls a mythical\n", r); }
  }
  ck(wildClean, "no region's wild pool, at any tier, rolls a mythical");

  // --- the gate: eggs ----------------------------------------------------------
  {
    Pet p;
    for (int16_t d = 1; d <= 40; d++) p.dbgHatchAs(d, false);   // past the 25 legendary eggs need
    p.lastEnd = CER_FAREWELL;
    p.streak = 30;
    bool offSeen = false, onSeen = false, legSeen = false;
    forkSetFeatures(false);
    p.region = 0;
    for (int i = 0; i < 400 && !offSeen; i++) offSeen = p.rollInRegion(0, R_LEGENDARIO) == 151;
    for (int i = 0; i < 6000 && !offSeen; i++) offSeen = p.pickEggSpecies() == 151;
    ck(offSeen, "companion: with the switch off, a Kanto egg can be MEW");
    forkSetFeatures(true);
    for (uint8_t r = 0; r < REGION_COUNT; r++) {
      p.region = r;
      for (int i = 0; i < 300; i++) {
        const int16_t d = p.rollInRegion(r, R_LEGENDARIO);
        onSeen |= forkIsMythical(d);
        legSeen |= DEX_TBL[d].rarity == R_LEGENDARIO;
      }
      for (int i = 0; i < 1500; i++) onSeen |= forkIsMythical(p.pickEggSpecies());
    }
    ck(!onSeen, "no egg, nor an egg moved to another region, is ever a mythical");
    ck(legSeen, "...while legendary eggs still come (the tier was not emptied)");
  }

  // --- the requirement can be met ----------------------------------------------
  {
    bool reachable = true;
    for (uint8_t r = 0; r < REGION_COUNT; r++) {
      wildReach(r, seen);
      for (uint16_t d = REGIONS[r].lo; d <= REGIONS[r].hi && d <= DEX_COUNT; d++)
        if (speciesHasArt((int16_t)d) && !forkIsMythical((int16_t)d) && !seen[d]) {
          reachable = false;
          printf("      %s needs %d %s, which Explore never offers\n", REGIONS[r].name, d, DEX_TBL[d].name);
        }
    }
    ck(reachable, "every species a complete Pokedex asks for can be met in Explore");
    bool tableOk = true;
    int16_t md; uint8_t mk; uint16_t ma;
    for (uint8_t i = 0; forkMythEarnAt(i, &md, &mk, &ma); i++) {
      if (!forkIsMythical(md) || !speciesHasArt(md)) tableOk = false;
      if (mk == FORK_EARN_DEX && ma != REGION_ALL && regionOfDex(md) != ma) tableOk = false;
    }
    ck(tableOk, "each table entry is a drawable mythical, and a dex-earned one is its region's");
    // Every drawable mythical has exactly one way, so none is left to the raid
    // alone (the plan's whole point) and none is earned twice over.
    bool oneEach = true;
    for (int16_t d = 1; d <= DEX_COUNT; d++) {
      if (!forkIsMythical(d)) continue;
      unsigned n = 0;
      for (uint8_t i = 0; forkMythEarnAt(i, &md, nullptr, nullptr); i++) n += md == d ? 1 : 0;
      if (n != (speciesHasArt(d) ? 1u : 0u)) { oneEach = false; printf("      %d %s has %u ways\n", d, DEX_TBL[d].name, n); }
    }
    ck(oneEach, "every drawable mythical has exactly one way to be earned; ZARUDE (no art) none");
  }

  // --- earning one --------------------------------------------------------------
  {
    Pet p;
    ck(forkMythicalDue(p) == 0, "a fresh Pokedex has earned nothing");
    completeSpan(p, 1, 151, 150);
    ck(!forkDexComplete(p, 0) && forkMythicalDue(p) == 0, "Kanto short only MEWTWO earns nothing");
    p.noteCaught(150, false);
    ck(forkDexComplete(p, 0), "Kanto is complete without MEW (the mythical is not asked of itself)");
    ck(forkMythicalDue(p) == 151, "...and MEW is due");
    gRegionArt = 0xFFFF & ~1u;
    ck(forkMythicalDue(p) == 0, "not without the Kanto pack installed");
    gRegionArt = 0xFFFF;
    forkSetFeatures(false);
    ck(forkMythicalDue(p) == 0, "nothing is due with the switch off");
    forkSetFeatures(true);
    p.noteCaught(151, false);
    ck(forkMythicalDue(p) == 0, "caught, MEW is no longer offered");

    Pet all;
    completeSpan(all, 1, DEX_COUNT);
    int16_t md; uint8_t mk;
    uint8_t earned = 0;
    for (int guard = 0; guard < 20; guard++) {
      const int16_t d = forkMythicalDue(all);
      if (!d) break;
      earned++;
      all.noteCaught(d, false);
    }
    uint8_t table = 0;
    for (uint8_t i = 0; forkMythEarnAt(i, &md, &mk, nullptr); i++) table += mk == FORK_EARN_DEX ? 1 : 0;
    ck(earned == table && all.inDex(DEXV_COMPLETE, false, 493),
       "a whole Pokedex earns every dex mythical, ARCEUS included, each once, and nothing else");
  }

  // --- the encounter odds -------------------------------------------------------
  {
    ck(forkMythicalMeet(385, 99), "the first time a mythical is due, it takes the encounter");
    unsigned yes = 0;
    for (uint8_t roll = 0; roll < 100; roll++) yes += forkMythicalMeet(385, roll) ? 1 : 0;
    ck(yes == FORK_MYTH_AGAIN_PCT, "after that, FORK_MYTH_AGAIN_PCT of encounters");
  }

  // --- the Pokedex hint ---------------------------------------------------------
  {
    Pet p;
    char h[48] = "";
    ck(forkMythicalHint(p, 151, h, sizeof h) && strstr(h, "KANTO"), "MEW's entry names the dex that earns it");
    printf("      %s\n", h);
    ck(forkMythicalHint(p, 493, h, sizeof h) && !strstr(h, "%"), "ARCEUS's asks for the whole dex");
    ck(forkMythicalHint(p, 489, h, sizeof h) && strstr(h, "MANAPHY"), "PHIONE's names the creature whose farewell brings it");
    ck(!forkMythicalHint(p, 6, h, sizeof h), "an ordinary species has no hint");
    ck(!forkMythicalHint(p, 893, h, sizeof h), "nor ZARUDE, which cannot be drawn");
    completeSpan(p, 1, 151);
    char roam[48] = "";
    ck(forkMythicalHint(p, 151, roam, sizeof roam) && strcmp(roam, h) != 0 && !strstr(roam, "KANTO"),
       "earned, MEW's entry says to go and find it");
    p.noteCaught(151, false);
    ck(!forkMythicalHint(p, 151, h, sizeof h), "had, it says nothing more");
    forkSetFeatures(false);
    ck(!forkMythicalHint(p, 251, h, sizeof h), "no hint with the switch off");
    forkSetFeatures(true);
  }

  // --- end to end, through the real encounter builder -----------------------------
  {
    pet.dbgHatchAs(6, false);
    pet.ageMinutes = 40UL * MINUTES_PER_LEVEL;
    completeSpan(pet, 152, 251);              // Johto, which earns CELEBI
    ck(startWildBattle(0, false) && wildDex == 251,
       "with Johto complete, the next encounter -- even in Kanto -- is CELEBI");
    uint8_t perfect = 0;
    for (int i = 0; i < 4; i++) perfect += wildIv[i] == 31 ? 1 : 0;
    ck(perfect >= 3, "...with three perfect IVs, as a legendary hatches");
    bool said = false;
    for (uint8_t i = 0; i < btlMsgCount; i++) said |= strstr(btlMsg[i], "MYTHICAL") != nullptr;
    ck(said, "...and the fight says what it is");

    unsigned again = 0, n = 400;
    for (unsigned i = 0; i < n; i++) {
      if (!startWildBattle(0, false)) { again = 999; break; }
      again += wildDex == 251 ? 1 : 0;
    }
    printf("      CELEBI again in %u of %u encounters\n", again, n);
    ck(again >= n * 15 / 100 && again <= n * 35 / 100,
       "uncaught, it keeps coming back in about a quarter of encounters, not all of them");

    pet.noteCaught(251, false);
    pet.lastSeenEpoch = at(DAY0, 12);   // noon: DARKRAI's window is shut (part 2 opens it)
    bool myth = false;
    for (unsigned i = 0; i < 600; i++) {
      if (!startWildBattle((uint8_t)(i % 9), i & 1)) continue;
      myth |= forkIsMythical(wildDex);
    }
    ck(!myth, "caught, no encounter in any region or difficulty is a mythical again");
  }

  // ================= part 2: a way of its own for each of the rest ===============
  emuSetClockPaused(true);
  pet.dbgHatchAs(6, false);
  completeSpan(pet, 1, DEX_COUNT);   // every dex mythical out of the way...
  {
    int16_t md; uint8_t mk;
    for (uint8_t i = 0; forkMythEarnAt(i, &md, &mk, nullptr); i++)
      if (mk == FORK_EARN_DEX) pet.noteCaught(md, false);   // ...and had
  }
  forkData.st = ForkState();

  // --- DARKRAI: the night window, both sides of 06:00 ---------------------------
  {
    pet.lastSeenEpoch = at(DAY0, 12);
    char h[48];
    ck(forkMythicalDue(pet) == 0 && hintFor(pet, 491, h, sizeof h) && strstr(h, "NIGHT"),
       "at noon DARKRAI is not about, and its entry says when it is");
    printf("      %s\n", h);
    pet.lastSeenEpoch = at(DAY0, 5) + 3599;
    ck(forkMythicalDue(pet) == 491, "05:59: DARKRAI is due");
    pet.lastSeenEpoch = at(DAY0, 6);
    ck(forkMythicalDue(pet) == 0, "06:00: gone again -- a window, not a latch");
    pet.lastSeenEpoch = at(DAY0, 0);
    ck(forkMythicalDue(pet) == 491, "00:00: back");
    pet.lastSeenEpoch = at(DAY0, 23) + 3599;
    ck(forkMythicalDue(pet) == 0, "23:59 is not yet the night window");
    pet.lastSeenEpoch = at(DAY0, 2);
    ck(startWildBattle(0, false) && wildDex == 491, "at 02:00 the next encounter is DARKRAI, through startWildBattle()");
    pet.noteCaught(491, false);
    ck(forkMythicalDue(pet) == 0, "caught, it never comes again, night or not");
  }

  // --- the ritual runs, through real rituals ------------------------------------
  {
    live(1, at(DAY0, 12));   // BULBASAUR: GRASS and POISON
    bool done = true;
    for (uint32_t d = 1; d <= 6; d++) done &= doRitual(DAY0 + d);
    char h[48];
    ck(done && forkRitualRun(pet, T_GRASS) == 6 && forkRitualRun(pet, T_POISON) == 6,
       "six days of rituals by a GRASS/POISON creature: both runs at 6 (the ritual was ICE every day)");
    ck(!forkMythicalEarned(pet, 492) && hintFor(pet, 492, h, sizeof h) && strstr(h, "GRASS") && strstr(h, "6/7"),
       "SHAYMIN not yet, and its entry counts the days");
    printf("      %s\n", h);
    ck(doRitual(DAY0 + 7) && forkMythicalEarned(pet, 492) && forkMythicalDue(pet) == 492,
       "the seventh day earns SHAYMIN, and it is due");
    ck(forkRitualRun(pet, T_ICE) == 0 && !forkMythicalEarned(pet, 494),
       "the ICE ritual itself counted for no ICE run, and FIRE (VICTINI) is untouched");
    ck(doRitual(DAY0 + 9) && forkRitualRun(pet, T_GRASS) == 1 && forkMythicalEarned(pet, 492),
       "a missed day starts the run again at 1, and SHAYMIN stays earned (the latch)");
    // another creature's days do not carry a run that is not its type
    live(4, at(DAY0 + 10, 12));   // CHARMANDER
    ck(doRitual(DAY0 + 10) && forkRitualRun(pet, T_GRASS) == 0 && forkRitualRun(pet, T_FIRE) == 1,
       "a FIRE creature's day ends the GRASS run and starts a FIRE one");
    // the record keeps the runs and the latch
    uint8_t buf[FORK_BLOB_CAP];
    const uint16_t n = Fork::encode(forkData.st, buf, sizeof buf, 1);
    ForkState back;
    ck(n && Fork::decode(buf, n, back) && back.ritRun[T_FIRE] == 1 && (back.ritSeven >> T_GRASS) & 1 &&
       !((back.ritSeven >> T_FIRE) & 1), "the runs and the latch survive the record");
    // A record from before part 2 ends at FORK_OFF_RIT_RUN: its body read by the
    // prefix rule must come back with no runs and nothing latched.
    ForkState full = forkData.st;
    full.mythFlags = FORK_MYTH_KNOWN;
    full.meltanKey = 5; full.meltanSteps = 6;
    Fork::encode(full, buf, sizeof buf, 1);
    ck(Fork::decode(buf, (uint16_t)(CKPT_HDR + FORK_OFF_RIT_RUN + CKPT_CRC), back) &&
       back.ritSeven == 0 && back.mythFlags == 0 && back.ritRun[T_FIRE] == 0 && back.meltanKey == 0 &&
       back.ritStreak == full.ritStreak, "an older record (cut at the new fields) reads as nothing earned");
    // and a later build's latch bits are not read as earned here
    buf[CKPT_HDR + FORK_OFF_MYTH_FLAGS] = 0xFF;
    ck(Fork::decode(buf, n, back) && back.mythFlags == FORK_MYTH_KNOWN, "unknown latch bits are dropped");
    pet.noteCaught(492, false);
  }

  // --- MELTAN: lifetime steps ---------------------------------------------------
  {
    live(6, at(DAY0 + 20, 12));
    walk(49999, DAY0 + 20);
    char h[48];
    ck(!forkMythicalEarned(pet, 808) && hintFor(pet, 808, h, sizeof h) && strstr(h, "49999"),
       "49,999 steps: not yet, and MELTAN's entry shows the count");
    printf("      %s\n", h);
    walk(1, DAY0 + 20);
    ck(forkMythicalEarned(pet, 808) && forkMythicalDue(pet) == 808, "the 50,000th step earns MELTAN");
    ck(hintFor(pet, 809, h, sizeof h) && strstr(h, "MELTAN"), "MELMETAL's entry says MELTAN walks into it");
    ck(forkMythicalDue(pet) != 809, "MELMETAL itself is never offered in Explore");
    pet.noteCaught(808, false);
  }

  // --- MELMETAL: MELTAN evolves by walking ----------------------------------------
  {
    live(808, at(DAY0 + 21, 12));
    pet.ageMinutes = 40UL * MINUTES_PER_LEVEL;
    pet.careMistakes = 0;
    ck(pet.level() >= DEX_TBL[808].evolveLevel && !pet.canEvolveNow(),
       "a level 40 MELTAN that has not walked does not evolve");
    ck(pet.forkEvoWaitText() && !strcmp(pet.forkEvoWaitText(), FT(FS_EVO_WAIT_WALK)),
       "and says it is the walk that is missing, not the bond");
    walk(24999, DAY0 + 21);
    ck(forkEvoWalked(pet) == 24999 && !pet.canEvolveNow(), "24,999 steps together: not yet");
    // a different MELTAN starts its own count; the first keeps its own
    const uint8_t iv0 = pet.ivAtk;
    pet.ivAtk = (uint8_t)(iv0 ^ 1);
    ck(forkEvoWalked(pet) == 0, "another MELTAN has walked nothing");
    pet.ivAtk = iv0;
    ck(forkEvoWalked(pet) == 24999, "...and the first still has its 24,999");
    walk(1, DAY0 + 21);
    ck(pet.canEvolveNow() && pet.forkEvoPick() == 809, "the 25,000th: it can evolve, into MELMETAL");
    pet.evolve();
    ck(pet.speciesId == 809, "and it does, through Pet::evolve()");
    forkSetFeatures(false);
    ck(!forkEvoWalks(808) && forkEvoWalked(pet) == 0, "with the switch off nothing evolves by walking");
    forkSetFeatures(true);
  }

  // --- a Champion on Hard ----------------------------------------------------------
  {
    char h[48];
    ck(!forkMythicalEarned(pet, 647) && hintFor(pet, 647, h, sizeof h) && strstr(h, "UNOVA"),
       "KELDEO's entry names UNOVA's Champion");
    printf("      %s\n", h);
    pet.winBadge(4, 12, false);
    ck(!forkMythicalEarned(pet, 647), "beating the Champion on easy earns nothing");
    pet.winBadge(4, 12 - 1, true);
    ck(!forkMythicalEarned(pet, 647), "nor the last Elite 4 on Hard");
    pet.winBadge(4, 12, true);
    ck(forkMythicalEarned(pet, 647) && forkMythicalDue(pet) == 647 && !forkMythicalEarned(pet, 721),
       "UNOVA's Champion on Hard earns KELDEO, and not KALOS's VOLCANION");
    pet.noteCaught(647, false);
  }

  // --- adventures won with other players, through advFinish() -----------------------
  {
    advEnd(ADV_SOLO, 0, true, RAID_HARD);
    ck(!forkMythicalEarned(pet, 648) && !forkMythicalEarned(pet, 720), "a solo win earns neither");
    advEnd(ADV_HOSTED, 0, true, RAID_HARD);
    ck(!forkMythicalEarned(pet, 648), "nor a hosted run with only AI companions in it");
    advEnd(ADV_HOSTED, 77, false, RAID_HARD);
    ck(!forkMythicalEarned(pet, 648), "nor a loss with a friend");
    advEnd(ADV_HOSTED, 77, true, RAID_NORMAL);
    ck(forkMythicalEarned(pet, 648) && !forkMythicalEarned(pet, 720),
       "a host's win with a friend in a seat earns MELOETTA, not (on normal) HOOPA");
    advEnd(ADV_GUEST, 0, true, RAID_HARD);
    ck(forkMythicalEarned(pet, 720), "a guest's Hard win earns HOOPA");
    ck((forkData.st.mythFlags & FORK_MYTH_KNOWN) == forkData.st.mythFlags, "only known latch bits are set");
    pet.noteCaught(648, false);
    pet.noteCaught(720, false);
  }

  // --- PHIONE: a MANAPHY's farewell brings its egg -----------------------------------
  {
    live(490, at(DAY0 + 30, 12));
    endWith(false);
    ck(pet.isEgg() && pet.eggPeek() != 489, "a released MANAPHY leaves an ordinary egg");
    live(4, at(DAY0 + 30, 12));
    endWith(true);
    ck(pet.isEgg() && pet.eggPeek() != 489, "another creature's farewell does too");
    live(490, at(DAY0 + 30, 12));
    endWith(true);
    ck(pet.isEgg() && pet.eggPeek() == 489, "a MANAPHY's farewell leaves PHIONE's egg");
    for (int i = 0; i < 3 && pet.isEgg(); i++) pet.eggTap();   // three taps hatch it
    ck(pet.speciesId == 489 && pet.inDex(DEXV_COMPLETE, false, 489), "which hatches PHIONE, into the Pokedex");
    live(490, at(DAY0 + 31, 12));
    endWith(true);
    ck(pet.isEgg() && pet.eggPeek() != 489, "had, the next MANAPHY farewell is an ordinary egg again");
    live(490, at(DAY0 + 31, 12));
    forkSetFeatures(false);
    ck(forkMythicalEgg(pet, 490, CER_FAREWELL) == 0, "nothing with the switch off");
    forkSetFeatures(true);
  }

  // --- the Hard boss pool: only mythicals already had --------------------------------
  {
    Pet fresh;
    forkMythicalBind(&fresh);
    ck(!advBossOk(RAID_HARD, 151, 0) && advBossOk(RAID_HARD, 150, 0),
       "a player without MEW never meets it as a Hard boss; MEWTWO is still one");
    fresh.noteCaught(151, false);
    ck(advBossOk(RAID_HARD, 151, 0), "had, MEW is a Hard boss");
    forkMythicalBind(nullptr);
    ck(!advBossOk(RAID_HARD, 151, 0), "with nobody bound, no mythical boss");
    forkSetFeatures(false);
    ck(advBossOk(RAID_HARD, 151, 0), "with the switch off the pool is upstream's");
    forkSetFeatures(true);
    forkMythicalBind(&pet);
  }

  // --- every hint fits, in every language ---------------------------------------------
  {
    Pet p;
    forkData.st = ForkState();
    forkData.st.stepsTotal = 49999;
    forkData.st.ritDay = 0;
    bool fits = true, ascii = true;
    size_t longest = 0;
    const Lang lang0 = gLang;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      gLang = (Lang)l;
      for (int16_t d = 1; d <= DEX_COUNT; d++) {
        char h[64];
        if (!hintFor(p, d, h, sizeof h)) continue;
        const size_t n = strlen(h);
        if (n > longest) longest = n;
        if (n > 30) { fits = false; printf("      lang %u %d: \"%s\" (%u)\n", l, d, h, (unsigned)n); }
        for (const char *c = h; *c; c++) ascii &= (unsigned char)*c < 128;
      }
      for (uint16_t i = 0; i < 2; i++) {
        const char *w = FT(i ? FS_EVO_STEPS_FMT : FS_EVO_WAIT_WALK);
        for (const char *c = w; *c; c++) ascii &= (unsigned char)*c < 128;
      }
    }
    gLang = lang0;
    ck(fits, "every mythical's hint is 30 characters or fewer in all seven languages");
    ck(ascii, "and ASCII, as the font needs");
    printf("      longest %u\n", (unsigned)longest);
  }

  printf(bad ? "\n%d FAILED\n" : "\nall passed\n", bad);
  return bad ? 1 : 0;
}
