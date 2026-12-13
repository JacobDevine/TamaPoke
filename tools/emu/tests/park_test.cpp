// The Town's park (fork_town.h; android/TOWN_PLAN.md, phase 4): who wanders
// by and why, the MET list, what a fetch gives and the day's cap, and the
// record's park block.
//
// The wanderer checks are on the RULE, not on a value: the same inputs give
// the same creatures, a new hour gives new ones, a condition shows more of its
// own types than another condition does, and no wanderer is ever one that
// cannot be drawn, is locked away with its pack, or is a legendary or mythical.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_town.h"
#include "ckpt.h"
#include "dex.h"
#include "noart.h"
#include "pet.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 11;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
bool wasPressed = false;
static uint32_t gNowMs = 0;
uint32_t millis() { return gNowMs; }
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void sfxPlay(uint8_t) {}
#endif

extern uint16_t gRegionArt;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const uint32_t DAY0 = 20000u;   // a day number well clear of zero

static Pet p;
static void rested(uint32_t epoch) {
  p.dbgHatchAs(4, false);
  p.tuneToastUntil = 0;
  p.sleeping = false;
  p.ceremony = CER_NONE;
  p.energy = 100;
  p.joy = 20;
  p.lastSeenEpoch = epoch;
  forkData.st.sickKey = 0;
  forkData.st.expKey = 0;
}

static bool hasType(int16_t d, const uint8_t *t) {
  for (int i = 0; i < TOWN_WANDER_TYPES; i++)
    if (DEX_TBL[d].type1 == t[i] || DEX_TBL[d].type2 == t[i]) return true;
  return false;
}
// The share of wanderers, over many days and hours, of a type `types` favours.
static double shareOf(uint8_t region, uint8_t cond, const uint8_t *types) {
  int16_t w[TOWN_WANDER_MAX];
  int n = 0, hit = 0;
  for (uint32_t d = 0; d < 120; d++)
    for (uint8_t h = 0; h < 24; h += 3) {
      const uint8_t k = townWanderers(region, DAY0 + d, h, cond, w);
      for (uint8_t i = 0; i < k; i++) { n++; hit += hasType(w[i], types); }
    }
  return n ? (double)hit / n : 0;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  p.begin();
  townBegin();

  // --- the condition ------------------------------------------------------------------
  {
    ck(townParkCondition(FORK_WX_RAIN, FORK_SKY_DAY) == TOWN_PARK_RAIN &&
           townParkCondition(FORK_WX_STORM, FORK_SKY_NIGHT) == TOWN_PARK_STORM &&
           townParkCondition(FORK_WX_SNOW, FORK_SKY_DUSK) == TOWN_PARK_SNOW &&
           townParkCondition(FORK_WX_FOG, FORK_SKY_DAWN) == TOWN_PARK_FOG,
       "wet, snowy and foggy weather decides who is out, whatever the sky");
    ck(townParkCondition(FORK_WX_CLEAR, FORK_SKY_DAY) == TOWN_PARK_SUNNY &&
           townParkCondition(FORK_WX_NONE, FORK_SKY_DAY) == TOWN_PARK_DAY &&
           townParkCondition(FORK_WX_CLOUDY, FORK_SKY_DAY) == TOWN_PARK_DAY,
       "a clear day is sunny; no report, or cloud, is a plain day");
    ck(townParkCondition(FORK_WX_NONE, FORK_SKY_NIGHT) == TOWN_PARK_NIGHT &&
           townParkCondition(FORK_WX_CLEAR, FORK_SKY_DUSK) == TOWN_PARK_DUSK &&
           townParkCondition(FORK_WX_NONE, FORK_SKY_DAWN) == TOWN_PARK_DAWN,
       "otherwise the sky: night, dusk and dawn");
  }

  // --- who wanders ------------------------------------------------------------------
  {
    int16_t a[TOWN_WANDER_MAX], b[TOWN_WANDER_MAX];
    bool same = true, sized = true, distinct = true, drawable = true, tame = true, local = true;
    bool counts[TOWN_WANDER_MAX + 1] = {};
    for (uint8_t r = 0; r < REGION_COUNT; r++)
      for (uint8_t c = 0; c < TOWN_PARK_CONDS; c++)
        for (uint32_t d = 0; d < 20; d++)
          for (uint8_t h = 0; h < 24; h += 5) {
            const uint8_t n = townWanderers(r, DAY0 + d, h, c, a);
            const uint8_t m = townWanderers(r, DAY0 + d, h, c, b);
            same &= n == m && !memcmp(a, b, n * sizeof(int16_t));
            sized &= n >= 1 && n <= TOWN_WANDER_MAX;
            counts[n] = true;
            for (uint8_t i = 0; i < n; i++) {
              for (uint8_t j = 0; j < i; j++) distinct &= a[i] != a[j];
              drawable &= a[i] >= 1 && a[i] <= DEX_COUNT && speciesHasArt(a[i]);
              tame &= DEX_TBL[a[i]].rarity != R_LEGENDARIO && !forkIsMythical(a[i]);
              if (r != REGION_ALL) local &= a[i] >= REGIONS[r].lo && a[i] <= REGIONS[r].hi;
            }
          }
    ck(same, "the same region, day, hour and condition give the same wanderers");
    ck(sized && counts[1] && counts[2] && counts[3], "one to three are out, and each count happens");
    ck(distinct, "no species is out twice at once");
    ck(drawable, "no wanderer lacks art");
    ck(tame, "no wanderer is a legendary or a mythical");
    ck(local, "a region's wanderers are its own species");

    // A new hour, a new crowd: across 200 days, the next hour differs nearly always.
    int differ = 0;
    for (uint32_t d = 0; d < 200; d++) {
      const uint8_t n = townWanderers(0, DAY0 + d, 10, TOWN_PARK_DAY, a);
      const uint8_t m = townWanderers(0, DAY0 + d, 11, TOWN_PARK_DAY, b);
      differ += n != m || memcmp(a, b, n * sizeof(int16_t)) != 0;
    }
    ck(differ >= 180, "the wanderers change with the hour");
    differ = 0;
    for (uint32_t d = 0; d < 200; d++) {
      const uint8_t n = townWanderers(0, DAY0 + d, 10, TOWN_PARK_DAY, a);
      const uint8_t m = townWanderers(0, DAY0 + d + 1, 10, TOWN_PARK_DAY, b);
      differ += n != m || memcmp(a, b, n * sizeof(int16_t)) != 0;
    }
    ck(differ >= 180, "...and with the day");

    // Each condition shows more of its own types than the others do.
    bool own = true;
    for (uint8_t r : { (uint8_t)0, (uint8_t)REGION_ALL })
      for (uint8_t c = 0; c < TOWN_PARK_CONDS; c++) {
        const uint8_t *t = townParkTypes(c);
        const double mine = shareOf(r, c, t);
        for (uint8_t o = 0; o < TOWN_PARK_CONDS; o++) {
          if (o == c) continue;
          const double theirs = shareOf(r, o, t);
          if (!(mine > theirs)) {
            own = false;
            printf("  region %u: condition %u's types are %.2f of its wanderers but %.2f under %u\n", r, c, mine, theirs, o);
          }
        }
        if (mine < 0.6) { own = false; printf("  region %u: condition %u shows its types only %.2f of the time\n", r, c, mine); }
      }
    ck(own, "every condition's types are most of its wanderers, and more than under any other condition");
    // The rain shows water types; the sun does not, as much.
    const uint8_t water[TOWN_WANDER_TYPES] = { T_WATER, T_WATER, T_WATER };
    ck(shareOf(REGION_ALL, TOWN_PARK_RAIN, water) > 2 * shareOf(REGION_ALL, TOWN_PARK_SUNNY, water),
       "rain brings out at least twice the water types the sun does");
  }

  // --- a region without its pack -------------------------------------------------------
  {
    int16_t w[TOWN_WANDER_MAX];
    bool kanto = true;
    gRegionArt = 1u << 0;   // only Kanto's pack on the card
    for (uint32_t d = 0; d < 300; d++)
      for (uint8_t c = 0; c < TOWN_PARK_CONDS; c++) {
        const uint8_t n = townWanderers(REGION_ALL, DAY0 + d, 12, c, w);
        for (uint8_t i = 0; i < n; i++) kanto &= regionOfDex(w[i]) == 0;
      }
    ck(kanto, "with only Kanto's pack, the mixed region's wanderers are all from Kanto");
    ck(townWanderers(1, DAY0, 12, TOWN_PARK_DAY, w) == 0, "a region whose pack is missing has nobody out");
    // ...and the filter does something: with every pack, the mix leaves Kanto.
    gRegionArt = 0xFFFF;
    bool past = false;
    for (uint32_t d = 0; d < 50 && !past; d++) {
      const uint8_t n = townWanderers(REGION_ALL, DAY0 + d, 12, TOWN_PARK_DAY, w);
      for (uint8_t i = 0; i < n; i++) past |= regionOfDex(w[i]) != 0;
    }
    ck(past, "(with every pack, the mixed region does reach past Kanto)");
  }

  // --- met in town ------------------------------------------------------------------
  {
    memset(gTown.met, 0, sizeof(gTown.met));
    rested((DAY0 + 3) * 86400u + 14 * 3600);
    p.region = 0;
    int16_t w[TOWN_WANDER_MAX];
    const uint8_t n = townWanderersNow(p, w);
    ck(townMetCount() == 0 && n > 0, "(nobody met yet, and somebody is out)");
    ck(townParkSee(p) == n && townMetCount() == n, "seeing the park puts everyone out on the MET list");
    bool all = true;
    for (uint8_t i = 0; i < n; i++) all &= townMet(w[i]);
    ck(all, "...each of them");
    ck(townParkSee(p) == 0 && townMetCount() == n, "seeing them again adds nobody");
    p.lastSeenEpoch += 3600;
    townParkSee(p);
    const uint16_t later = townMetCount();
    ck(later >= n, "an hour later, more may join");
    townBegin();
    ck(townMetCount() == later && townMet(w[0]), "the MET list comes back after a restart");
    // It is the player's: the next creature keeps it.
    p.dbgHatchAs(7, false);
    ck(townMetCount() == later, "a new creature does not clear the MET list");
    ck(!townMet(0) && !townMet(DEX_COUNT + 1), "nothing outside the dex is ever met");
  }

  // --- play -------------------------------------------------------------------------
  {
    const uint32_t noon = (DAY0 + 40) * 86400u + 12 * 3600;
    rested(noon);
    TownPlay t;
    gTown.playToday = 0;
    const uint32_t f0 = gTown.fetches;
    const uint8_t en0 = p.energy;
    ck(townPlay(p, &t) && t.joy == TOWN_PLAY_JOY && !t.capped && p.joy == 20 + TOWN_PLAY_JOY,
       "a fetch gives its joy");
    ck(p.energy == en0 && p.bond == 0, "...and only joy: no energy, no bond");
    ck(gTown.fetches == f0 + 1, "...and is counted");

    bool given = true;
    for (int i = 1; i < TOWN_PLAY_DAY / TOWN_PLAY_JOY; i++) given &= townPlay(p, &t) && t.joy == TOWN_PLAY_JOY;
    ck(given && gTown.playToday == TOWN_PLAY_DAY, "the day's play adds up to its cap");
    const uint8_t joy = p.joy;
    ck(townPlay(p, &t) && t.capped && t.joy == 0 && p.joy == joy, "past the cap a fetch still happens, and gives nothing");
    p.lastSeenEpoch = noon + 12 * 3600 + 60;   // a minute past midnight
    p.joy = 20;
    ck(townPlay(p, &t) && !t.capped && t.joy == TOWN_PLAY_JOY, "after midnight the cap starts again");
    p.lastSeenEpoch = noon + 15 * 86400u;
    gTown.playToday = TOWN_PLAY_DAY;
    gTown.day = (noon / 86400u) + 1;   // a stale day, as after two weeks away
    ck(townPlay(p, &t) && !t.capped && gTown.playToday == TOWN_PLAY_JOY, "after two weeks away it starts again");

    rested(noon + 20 * 86400u);
    forkData.st.sickKey = forkCreatureKey(p);
    ck(townPlay(p, &t) && t.sick && t.joy == TOWN_PLAY_JOY / 2, "a sick pet still plays, for half the joy");

    rested(noon + 21 * 86400u);
    p.energy = TOWN_PLAY_ENERGY - 1;
    const uint32_t f1 = gTown.fetches;
    ck(townCanPlay(p) == TOWN_TIRED && !townPlay(p, &t) && gTown.fetches == f1 && p.joy == 20,
       "too tired to run: no fetch, and nothing changes");
    p.energy = TOWN_PLAY_ENERGY;
    ck(townCanPlay(p) == TOWN_OK, "...exactly enough energy is enough");
    p.sleeping = true;
    ck(townCanPlay(p) == TOWN_ASLEEP, "asleep: no play");
    p.sleeping = false;
    p.ceremony = CER_FAREWELL;
    ck(townCanPlay(p) == TOWN_BUSY, "mid-ceremony: no play");
  }

  // --- the record's park block ----------------------------------------------------------
  {
    TownState s;
    s.day = 321; s.outings = 12; s.treats = 5; s.tasteKey = 0x80000001u;
    s.playToday = 15; s.fetches = 4242;
    s.met[25 >> 3] |= 1u << (25 & 7);
    s.met[DEX_COUNT >> 3] |= 1u << (DEX_COUNT & 7);
    uint8_t buf[TOWN_CAP], cut[TOWN_CAP];
    const uint16_t n = townEncode(s, buf, sizeof(buf), 5);
    TownState back;
    ck(n && n <= TOWN_CAP && townDecode(buf, n, back) && back.playToday == 15 && back.fetches == 4242 &&
           (back.met[25 >> 3] >> (25 & 7) & 1) && (back.met[DEX_COUNT >> 3] >> (DEX_COUNT & 7) & 1) &&
           back.treats == 5 && back.outings == 12,
       "the park block round-trips, the last dex number included");
    // Where the park block starts: before it, the Center's (phase 5), the stamp card's
    // (phase 6) and the park games' at the end.
    const size_t park = n - CKPT_CRC - TOWN_GAMES_BLOCK - TOWN_STAMP_BLOCK - TOWN_CENTER_BLOCK - TOWN_PARK_BLOCK;
    // A phase-3 record ends after the cafe: it loads, with the park empty.
    memcpy(cut, buf, n);
    const uint16_t n3 = ckptSeal(cut, park, TOWN_MAGIC, 2, 5);
    ck(n3 && townDecode(cut, n3, back) && back.treats == 5 && back.tasteKey == 0x80000001u &&
           back.playToday == 0 && back.fetches == 0 && townMetCountOf(back) == 0,
       "a record from before the park loads, with the park empty");
    // A smaller dex's bitmap reads into the front; a bigger one's tail is ignored.
    memcpy(cut, buf, n);
    ckptWr16(cut + park + 2, 20);
    const uint16_t ns = ckptSeal(cut, park + 8 + 20, TOWN_MAGIC, 3, 5);
    ck(ns && townDecode(cut, ns, back) && (back.met[25 >> 3] >> (25 & 7) & 1) &&
           !(back.met[DEX_COUNT >> 3] >> (DEX_COUNT & 7) & 1),
       "a shorter MET bitmap (a smaller dex) reads into the front");
    uint8_t big[TOWN_CAP + 32];
    memcpy(big, buf, n - CKPT_CRC);
    memset(big + n - CKPT_CRC, 0xFF, 16);
    ckptWr16(big + park + 2, TOWN_MET_BYTES + 16);
    big[park + 8] |= 1;   // a "dex 0" bit, which no build should believe
    const uint16_t nb = ckptSeal(big, n - CKPT_CRC + 16, TOWN_MAGIC, 4, 5);
    ck(nb && townDecode(big, nb, back) && back.fetches == 4242, "a longer MET bitmap (a bigger dex) still loads");
    ck(!(back.met[0] & 1), "there is no dex 0 to have met");
    // A play count past the cap is not believed.
    memcpy(cut, buf, n);
    cut[park] = TOWN_PLAY_DAY + 1;
    const uint16_t nx = ckptSeal(cut, n - CKPT_CRC, TOWN_MAGIC, 3, 5);
    ck(!townDecode(cut, nx, back), "a day's play past the cap is refused");
    // A bitmap that claims more bytes than the record holds is refused.
    memcpy(cut, buf, n);
    ckptWr16(cut + park + 2, TOWN_MET_BYTES + TOWN_CENTER_BLOCK + TOWN_STAMP_BLOCK + TOWN_GAMES_BLOCK + 1);
    const uint16_t nl = ckptSeal(cut, n - CKPT_CRC, TOWN_MAGIC, 3, 5);
    ck(!townDecode(cut, nl, back), "a MET bitmap longer than its record is refused");
  }

  printf(bad ? "FAILED (%d)\n" : "PASSED\n", bad);
  return bad ? 1 : 0;
}
