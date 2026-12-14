// The Town's Pokemon Center (fork_town.h; android/TOWN_PLAN.md, phase 5): the
// cure (free once a day, then the medicine's price, never a medicine from the
// bag), who may be cured, the nurse's reading of the lowest need, and the
// record's Center block.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_town.h"
#include "ckpt.h"
#include "pet.h"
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

// An awake, hatched creature at noon on day `d` (0 = DAY0), sick or not, with
// `coins` and `med` medicine.
static void fresh(bool sick, uint32_t coins, uint8_t med, uint32_t d = 0) {
  p.dbgHatchAs(4, false);
  p.tuneToastUntil = 0;
  p.sleeping = false;
  p.ceremony = CER_NONE;
  p.energy = 80; p.joy = 80; p.fullness = 80; p.hygiene = 80;
  p.lastSeenEpoch = DAY0 + d * 86400u + 12 * 3600;
  forkData.st.expKey = 0;
  forkData.st.coins = coins;
  forkData.st.medicine = med;
  forkData.st.sickKey = sick ? forkCreatureKey(p) : 0;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  p.begin();
  townBegin();

  // --- who can be cured ---------------------------------------------------------
  {
    fresh(false, 100, 0);
    TownCure c;
    ck(townCanCure(p) == TOWN_NOTSICK && !townCure(p, &c), "a healthy pet is not cured");
    ck(forkData.st.coins == 100 && gTown.cures == 0, "and nothing was spent or counted");
    fresh(true, 100, 0);
    p.sleeping = true;
    ck(townCanCure(p) == TOWN_ASLEEP && !townCure(p, &c), "an asleep pet is not cured");
    p.sleeping = false;
    p.ceremony = CER_FAREWELL;
    ck(townCanCure(p) == TOWN_BUSY, "nor one mid-ceremony");
    p.ceremony = CER_NONE;
    ck(forkSick(p) && townCanCure(p) == TOWN_OK, "a sick, awake pet can be cured");
  }

  // --- free once a day, then paid, never a medicine --------------------------------
  {
    fresh(true, 0, 3);
    ck(townCureFree(p) && townCurePrice(p) == 0, "the first cure of a day is free");
    TownCure c;
    ck(townCure(p, &c) && c.free && c.paid == 0, "with no coins at all, it cures");
    ck(!forkSick(p), "and the pet is well");
    ck(forkData.st.medicine == 3, "it did not take a medicine from the bag");
    ck(gTown.cures == 1, "the cure is counted");

    // sick again the same day: the free one is used
    forkData.st.sickKey = forkCreatureKey(p);
    ck(!townCureFree(p) && townCurePrice(p) == TOWN_CURE_PRICE, "a second cure that day costs the medicine's price");
    ck(townCanCure(p) == TOWN_NOCOINS && !townCure(p, &c), "without the coins it is refused");
    ck(forkSick(p) && forkData.st.medicine == 3 && gTown.cures == 1, "and nothing changed");
    forkData.st.coins = TOWN_CURE_PRICE + 7;
    ck(townCure(p, &c) && !c.free && c.paid == TOWN_CURE_PRICE, "with the coins it cures, paid");
    ck(forkData.st.coins == 7 && !forkSick(p) && forkData.st.medicine == 3, "it took the price, not a medicine");

    // the next day the free one is back
    p.lastSeenEpoch += 86400;
    forkData.st.sickKey = forkCreatureKey(p);
    forkData.st.coins = 0;
    ck(townCureFree(p) && townCure(p, &c) && c.free, "the next day the first cure is free again");

    // the free cure is the player's, not the creature's
    fresh(true, 0, 0, 1);
    ck(!townCureFree(p) && townCanCure(p) == TOWN_NOCOINS, "another creature the same day does not get a second free one");

    // the free day survives a reload
    townBegin();
    ck(!townCureFree(p) && gTown.cures == 3, "the day's free cure, and the count, survive a reload");
  }

  // --- the nurse's reading ---------------------------------------------------------
  {
    fresh(false, 0, 0);
    uint8_t v = 0;
    p.energy = 30;
    ck(townLowestNeed(p, &v) == TOWN_NEED_ENERGY && v == 30, "the lowest need is named, with its value");
    p.hygiene = 12;
    ck(townLowestNeed(p, &v) == TOWN_NEED_HYGIENE && v == 12, "whichever it is");
    p.fullness = 12;
    ck(townLowestNeed(p, &v) == TOWN_NEED_FOOD, "a tie names the first in order, food");
    ck(TOWN_NEED_FOOD == 0 && TOWN_NEEDS == 4, "four needs");
  }

  // --- the record's Center block ----------------------------------------------------
  {
    TownState s;
    s.day = 321; s.outings = 12; s.fetches = 44;
    s.cureDay = 20001; s.cures = 9;
    uint8_t buf[TOWN_CAP], cut[TOWN_CAP];
    const uint16_t n = townEncode(s, buf, sizeof(buf), 5);
    TownState back;
    ck(n && n <= TOWN_CAP && townDecode(buf, n, back) && back.cureDay == 20001 && back.cures == 9 &&
           back.fetches == 44 && back.outings == 12,
       "the Center block round-trips, beside the older blocks");
    // A phase-4 record ends after the park: it loads, with no cure taken.
    memcpy(cut, buf, n);
    const uint16_t n4 = ckptSeal(cut, n - CKPT_CRC - TOWN_GAMES_BLOCK - TOWN_STAMP_BLOCK - TOWN_CENTER_BLOCK, TOWN_MAGIC, 3, 5);
    ck(n4 && townDecode(cut, n4, back) && back.cureDay == 0 && back.cures == 0 && back.fetches == 44,
       "a record from before the Center loads, with today's free cure unused");
  }

  printf(bad ? "FAILED (%d)\n" : "PASSED\n", bad);
  return bad ? 1 : 0;
}
