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

int main() {
  setup();
  gRegionArt = 0xFFFF;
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
    int16_t md; uint8_t mr;
    for (uint8_t i = 0; forkDexMythAt(i, &md, &mr); i++) {
      if (!forkIsMythical(md) || !speciesHasArt(md)) tableOk = false;
      if (mr != REGION_ALL && regionOfDex(md) != mr) tableOk = false;
    }
    ck(tableOk, "each dex-earned mythical is a drawable mythical of the region that earns it");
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
    int16_t md; uint8_t mr;
    uint8_t earned = 0;
    for (int guard = 0; guard < 20; guard++) {
      const int16_t d = forkMythicalDue(all);
      if (!d) break;
      earned++;
      all.noteCaught(d, false);
    }
    uint8_t table = 0;
    for (uint8_t i = 0; forkDexMythAt(i, &md, &mr); i++) table++;
    ck(earned == table && all.inDex(DEXV_COMPLETE, false, 493),
       "a whole Pokedex earns every one of them, ARCEUS included, each once");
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
    ck(forkMythicalHint(p, 489, h, sizeof h) && !strstr(h, "SINNOH"), "PHIONE's (no dex path) points at the Hard adventure");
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
    bool myth = false;
    for (unsigned i = 0; i < 600; i++) {
      if (!startWildBattle((uint8_t)(i % 9), i & 1)) continue;
      myth |= forkIsMythical(wildDex);
    }
    ck(!myth, "caught, no encounter in any region or difficulty is a mythical again");
  }

  printf(bad ? "\n%d FAILED\n" : "\nall passed\n", bad);
  return bad ? 1 : 0;
}
