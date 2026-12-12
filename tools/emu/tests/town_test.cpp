// The Town's rules and record (fork_town.h; android/TOWN_PLAN.md, phase 1):
// who likes which place, who can go, what an outing gives and costs, the
// day's caps across midnight and a two-week jump, and the twnA/twnB record.
//
// Likes are checked against creatures whose matchups are known from the
// games (Squirtle is weak to Grass, Machop to Fairy), not by re-running the
// rule over the type chart: that would only prove the rule was typed twice.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_town.h"
#include "ckpt.h"
#include "pet.h"
#include "types.h"
#include <cstdio>
#include <cstring>

#ifndef TAMA_NATIVE_TEST
uint32_t g_seed = 7;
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

static const uint32_t DAY0 = 20000u * 86400u;   // a day well clear of zero

static Pet p;

// A rested, awake, healthy creature of `dex` with `nature`, at noon on `day`.
static void fresh(int16_t dex, uint8_t nature, uint32_t epoch = DAY0 + 12 * 3600) {
  p.dbgHatchAs(dex, false);
  p.tuneToastUntil = 0;
  p.ivDef = 20; p.ivSpe = 7; p.ivHp = 25;
  for (p.ivAtk = 0; natureFromIVs(p.ivAtk, 20, 7, 25, false) != nature; p.ivAtk++) {}
  p.sleeping = false;
  p.ceremony = CER_NONE;
  p.energy = 100;
  p.joy = 20;
  p.bond = 0;
  p.lastSeenEpoch = epoch;
  forkData.st.sickKey = 0;
  forkData.st.expKey = 0;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  p.begin();
  townBegin();

  // --- likes ----------------------------------------------------------------
  {
    // CHARMANDER is plain Fire, EASYGOING likes the Mart: nothing else moves it.
    fresh(4, NATURE_EASYGOING);
    ck(townLikeOf(p, TOWN_MART) == TOWN_LIKE, "an EASYGOING creature likes the Mart");
    ck(townLikeOf(p, TOWN_PARK) == TOWN_MEH, "Fire at the Park (Grass) is neither");
    fresh(7, NATURE_TIDY);   // SQUIRTLE
    ck(townLikeOf(p, TOWN_PARK) == TOWN_DISLIKE, "Squirtle is not a fan of the Park: Grass beats Water");
    ck(townLikeOf(p, TOWN_CENTER) == TOWN_LIKE, "a TIDY creature likes the Center");
    fresh(66, NATURE_LAZY);  // MACHOP
    ck(townLikeOf(p, TOWN_CENTER) == TOWN_DISLIKE, "Machop is not a fan of the Center: Fairy beats Fighting");
    ck(townLikeOf(p, TOWN_CAFE) == TOWN_LIKE, "a LAZY creature likes the Cafe");
    fresh(1, NATURE_GLUTTON);   // BULBASAUR, Grass/Poison
    ck(townLikeOf(p, TOWN_PARK) == TOWN_LIKE, "Bulbasaur likes the Park: it is Grass");
    // A liked place wins over a matchup that would put it off.
    fresh(7, NATURE_PLAYFUL);
    ck(townLikeOf(p, TOWN_PARK) == TOWN_LIKE, "a PLAYFUL Squirtle likes the Park all the same");
    // Every place has a nature that likes it, so none is liked by nobody.
    bool each[TOWN_PLACES] = {};
    for (uint8_t n = 0; n < NATURE_COUNT; n++) each[townNaturePlace(n)] = true;
    bool all = true;
    for (bool e : each) all &= e;
    ck(all, "every place is some nature's favourite");
    ck(townLikeFor(-1, NATURE_NONE, TOWN_MART) == TOWN_MEH, "an egg likes nowhere and is put off by nowhere");
  }

  // --- who can go -----------------------------------------------------------
  {
    fresh(4, NATURE_EASYGOING);
    ck(townCanGo(p) == TOWN_OK, "a rested, awake creature can go");
    p.sleeping = true;
    ck(townCanGo(p) == TOWN_ASLEEP, "asleep: it stays home");
    p.sleeping = false;
    p.energy = TOWN_ENERGY_MIN - 1;
    ck(townCanGo(p) == TOWN_TIRED, "too tired: it stays home");
    p.energy = TOWN_ENERGY_MIN;
    ck(townCanGo(p) == TOWN_OK, "at the minimum energy it still goes");
    p.ceremony = CER_FAREWELL;
    ck(townCanGo(p) == TOWN_BUSY, "not in the middle of a ceremony");
    p.ceremony = CER_NONE;
    forkData.st.expKey = forkCreatureKey(p);
    ck(townCanGo(p) == TOWN_AWAY, "not while away on an expedition");
    forkData.st.expKey = 0;
    forkData.st.sickKey = forkCreatureKey(p);
    ck(townCanGo(p) == TOWN_OK, "a sick creature may still go (the Center is the point)");
    forkData.st.sickKey = 0;
    const int16_t dex = p.speciesId;
    p.speciesId = -1;
    ck(townCanGo(p) == TOWN_EGG, "an egg cannot go");
    p.speciesId = dex;

    // A refusal changes nothing at all.
    p.sleeping = true;
    const uint8_t joy0 = p.joy, en0 = p.energy;
    const uint32_t out0 = gTown.outings;
    TownOuting o;
    ck(!townGo(p, TOWN_CAFE, &o) && p.joy == joy0 && p.energy == en0 && gTown.outings == out0,
       "a refused outing gives and costs nothing");
    p.sleeping = false;
    ck(!townGo(p, TOWN_PLACES, &o), "there is no fifth place");
    forkSetFeatures(false);
    ck(!townGo(p, TOWN_CAFE, &o) && gTown.outings == out0, "the board has no town");
    forkSetFeatures(true);
  }

  // --- an outing ------------------------------------------------------------
  {
    fresh(4, NATURE_EASYGOING, DAY0 + 1 * 86400 + 12 * 3600);
    TownOuting o;
    const uint8_t joy0 = p.joy, en0 = p.energy;
    const uint16_t v0 = gTown.visits[TOWN_MART];
    ck(townGo(p, TOWN_MART, &o), "a liked place: it goes");
    ck(o.like == TOWN_LIKE && o.joy == TOWN_JOY_LIKE && p.joy == joy0 + TOWN_JOY_LIKE, "a liked place gives the most joy");
    ck(p.energy == en0 - TOWN_ENERGY_COST, "an outing tires it");
    ck(o.bond >= TOWN_BOND_LIKE, "and gives bond");
    ck(gTown.visits[TOWN_MART] == v0 + 1, "the visit is counted");
    // A place it is not a fan of still gives a little.
    fresh(7, NATURE_TIDY, DAY0 + 2 * 86400 + 12 * 3600);
    const uint8_t j1 = p.joy;
    townGo(p, TOWN_PARK, &o);
    ck(o.like == TOWN_DISLIKE && o.joy == TOWN_JOY_DISLIKE && p.joy == j1 + TOWN_JOY_DISLIKE, "a disliked place gives a little joy");
    // Sick: half the joy, except at the Center.
    fresh(4, NATURE_GLUTTON, DAY0 + 3 * 86400 + 12 * 3600);
    forkData.st.sickKey = forkCreatureKey(p);
    townGo(p, TOWN_CAFE, &o);
    ck(o.sick && o.joy == TOWN_JOY_LIKE / 2, "sick, a liked place gives half the joy");
    townGo(p, TOWN_CENTER, &o);
    ck(o.sick && o.joy == TOWN_JOY_MEH, "sick, the Center gives its full joy");
    forkData.st.sickKey = 0;
    // Joy stops at 100, and the chip shows what moved.
    fresh(4, NATURE_EASYGOING, DAY0 + 4 * 86400 + 12 * 3600);
    p.joy = 95;
    townGo(p, TOWN_MART, &o);
    ck(p.joy == 100 && o.joy == 5, "joy stops at 100, and the outing reports the 5 it really gave");
  }

  // --- the day's caps -------------------------------------------------------
  {
    const uint32_t noon = DAY0 + 10 * 86400 + 12 * 3600;
    fresh(4, NATURE_EASYGOING, noon);
    unsigned joySum = 0, n = 0;
    bool sawCap = false;
    TownOuting o;
    for (int i = 0; i < 12; i++) {
      p.energy = 100;
      p.joy = 0;
      if (!townGo(p, TOWN_MART, &o)) break;
      joySum += o.joy;
      n++;
      if (o.capped) sawCap = true;
    }
    ck(n == 12, "the cap never stops an outing, only what it gives");
    ck(joySum == TOWN_JOY_DAY, "a day's outings give exactly the day's joy cap");
    ck(gTown.joyToday == TOWN_JOY_DAY && gTown.bondToday <= TOWN_BOND_DAY, "the tally sits at the cap");
    ck(sawCap && o.capped && o.joy == 0 && o.bond == 0, "past the cap an outing says so and gives nothing");
    // Midnight: a new day, a new allowance.
    p.lastSeenEpoch = noon + 12 * 3600;
    p.energy = 100; p.joy = 0;
    townGo(p, TOWN_MART, &o);
    ck(!o.capped && o.joy == TOWN_JOY_LIKE && gTown.joyToday == TOWN_JOY_LIKE, "after midnight the allowance is back");
    // Two weeks off: no overflow, the allowance is simply a new day's.
    p.lastSeenEpoch = noon + 15 * 86400;
    p.energy = 100; p.joy = 0;
    townGo(p, TOWN_MART, &o);
    ck(!o.capped && gTown.joyToday == TOWN_JOY_LIKE && gTown.day == (noon + 15 * 86400) / 86400,
       "two weeks later it is one fresh day, not fourteen");
  }

  // --- the record -----------------------------------------------------------
  {
    const TownState was = gTown;
    gTown = TownState();
    townBegin();
    bool same = gTown.day == was.day && gTown.joyToday == was.joyToday && gTown.bondToday == was.bondToday &&
                gTown.outings == was.outings;
    for (uint8_t i = 0; i < TOWN_PLACES; i++) same &= gTown.visits[i] == was.visits[i];
    ck(same && was.outings > 0, "the record comes back after a restart");

    uint8_t buf[TOWN_CAP];
    const uint16_t n = townEncode(was, buf, sizeof(buf), 5);
    TownState back;
    ck(n && townDecode(buf, n, back) && back.outings == was.outings, "encode then decode round-trips");
    ck(!townDecode(buf, CKPT_HDR + 4 + CKPT_CRC, back), "a short body is refused");
    uint8_t bad1[TOWN_CAP];
    memcpy(bad1, buf, n);
    bad1[CKPT_HDR + 6] = 0;
    ck(!townDecode(bad1, n, back), "a record of zero places is refused");
    memcpy(bad1, buf, n);
    bad1[CKPT_HDR + 4] = TOWN_JOY_DAY + 1;
    ck(!townDecode(bad1, n, back), "a joy tally over the cap is refused");
    ck(townEncode(was, buf, 10, 1) == 0, "an encode with no room writes nothing");

    // A torn write of the newest slot falls back to the one before it.
    TownOuting o;
    p.energy = 100;
    townGo(p, TOWN_PARK, &o);
    const uint32_t before = gTown.outings - 1;
    // the slot just written holds the newest; tear it
    Preferences pr;
    pr.begin("tamapoke", false);
    uint8_t blob[TOWN_CAP];
    const char *slots[2] = { "twnA", "twnB" };
    uint32_t newestGen = 0;
    int newest = -1;
    for (int s = 0; s < 2; s++) {
      const size_t len = pr.getBytes(slots[s], blob, sizeof(blob));
      if (len >= CKPT_HDR && ckptRd32(blob + 8) >= newestGen) { newestGen = ckptRd32(blob + 8); newest = s; }
    }
    const size_t len = pr.getBytes(slots[newest], blob, sizeof(blob));
    blob[len - 1] ^= 0xFF;
    pr.putBytes(slots[newest], blob, len);
    pr.end();
    townBegin();
    ck(gTown.outings == before, "a torn newest record falls back to the previous one");
  }

  printf(bad ? "FAILED (%d)\n" : "PASSED\n", bad);
  return bad ? 1 : 0;
}
