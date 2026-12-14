// The Town's berry cafe (fork_town.h; android/TOWN_PLAN.md, phase 3): the
// hidden taste, what a treat costs and gives, the day's cap, finding out the
// favourite (owned by the creature that ate it), and the record's cafe block.
//
// The taste grid is checked against the games' own nature table, written out
// below as data (nature, raised stat, lowered stat), not by re-running the
// rule: a nature likes the flavour of the stat it raises and dislikes the one
// of the stat it lowers.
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

// The games' 25 natures. Stats: A attack, D defence, S speed, C sp. attack,
// F sp. defence. Flavours: attack spicy, defence sour, speed sweet, sp. attack
// dry, sp. defence bitter. The same stat twice is a neutral nature.
struct GameNature { const char *name; char up, down; };
static const GameNature GAMES[25] = {
  { "HARDY", 'A', 'A' },  { "LONELY", 'A', 'D' }, { "BRAVE", 'A', 'S' },   { "ADAMANT", 'A', 'C' }, { "NAUGHTY", 'A', 'F' },
  { "BOLD", 'D', 'A' },   { "DOCILE", 'D', 'D' }, { "RELAXED", 'D', 'S' }, { "IMPISH", 'D', 'C' },  { "LAX", 'D', 'F' },
  { "TIMID", 'S', 'A' },  { "HASTY", 'S', 'D' },  { "SERIOUS", 'S', 'S' }, { "JOLLY", 'S', 'C' },   { "NAIVE", 'S', 'F' },
  { "MODEST", 'C', 'A' }, { "MILD", 'C', 'D' },   { "QUIET", 'C', 'S' },   { "BASHFUL", 'C', 'C' }, { "RASH", 'C', 'F' },
  { "CALM", 'F', 'A' },   { "GENTLE", 'F', 'D' }, { "SASSY", 'F', 'S' },   { "CAREFUL", 'F', 'C' }, { "QUIRKY", 'F', 'F' },
};
static uint8_t flavorOfStat(char s) {
  switch (s) {
    case 'A': return FLAVOR_SPICY;
    case 'D': return FLAVOR_SOUR;
    case 'S': return FLAVOR_SWEET;
    case 'C': return FLAVOR_DRY;
    default:  return FLAVOR_BITTER;
  }
}

static Pet p;

// A rested, awake, healthy creature of `dex` whose taste is `taste`, at noon
// on `day`; `alt` picks another individual with the same taste.
static bool withTaste(int16_t dex, uint8_t taste, int alt = 0, uint32_t epoch = DAY0 + 12 * 3600) {
  p.dbgHatchAs(dex, false);
  p.tuneToastUntil = 0;
  p.sleeping = false;
  p.ceremony = CER_NONE;
  p.energy = 100;
  p.joy = 20;
  p.fullness = 20;
  p.bond = 0;
  p.lastSeenEpoch = epoch;
  p.shiny = false;
  forkData.st.sickKey = 0;
  forkData.st.expKey = 0;
  forkData.st.coins = 1000;
  for (int a = 0; a < 32; a++)
    for (int d = 0; d < 32; d++)
      if (tasteFromIVs(a, d, 9, 14, false) == taste && alt-- == 0) {
        p.ivAtk = a; p.ivDef = d; p.ivSpe = 9; p.ivHp = 14;
        return true;
      }
  return false;
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  nvs().clear();
  p.begin();
  townBegin();

  // --- the taste grid against the games ----------------------------------------
  {
    // Every (liked, disliked) pair of the games' table is exactly one taste,
    // and the five neutral natures are the five neutral tastes.
    int matched = 0, neutral = 0;
    bool once = true;
    for (int g = 0; g < 25; g++) {
      const bool isNeutral = GAMES[g].up == GAMES[g].down;
      const uint8_t like = flavorOfStat(GAMES[g].up), hate = flavorOfStat(GAMES[g].down);
      int hits = 0;
      for (uint8_t t = 0; t < TASTE_COUNT; t++) {
        if (isNeutral) hits += tasteLikes(t) == FLAVOR_NONE && tasteDislikes(t) == FLAVOR_NONE && t / FLAVOR_COUNT == like;
        else hits += tasteLikes(t) == like && tasteDislikes(t) == hate;
      }
      once &= hits == 1;
      if (hits == 1) (isNeutral ? neutral : matched)++;
    }
    ck(once, "every nature of the games is exactly one taste");
    ck(matched == 20 && neutral == 5, "20 tastes like one flavour and dislike another, 5 have no preference");
    ck(tasteLikes(TASTE_COUNT) == FLAVOR_NONE && tasteDislikes(0xFF) == FLAVOR_NONE, "out of range: no taste");

    // Spread and independence over every individual a creature can be: each
    // taste near 1/25, and the liked flavour no likelier for one nature.
    static uint32_t count[TASTE_COUNT];
    static uint32_t byNature[NATURE_COUNT][FLAVOR_COUNT + 1], natureN[NATURE_COUNT];
    for (uint32_t bits = 0; bits < (1u << 21); bits++) {
      const uint8_t a = bits & 31, d = (bits >> 5) & 31, s = (bits >> 10) & 31, h = (bits >> 15) & 31;
      const bool sh = (bits >> 20) & 1;
      const uint8_t t = tasteFromIVs(a, d, s, h, sh), n = natureFromIVs(a, d, s, h, sh);
      count[t]++;
      const uint8_t l = tasteLikes(t);
      byNature[n][l == FLAVOR_NONE ? FLAVOR_COUNT : l]++;
      natureN[n]++;
    }
    bool even = true;
    for (uint8_t t = 0; t < TASTE_COUNT; t++) even &= count[t] > (1u << 21) / 25 * 97 / 100 && count[t] < (1u << 21) / 25 * 103 / 100;
    ck(even, "every taste is within 3% of 1 in 25 over all 2^21 individuals");
    bool indep = true;
    for (uint8_t n = 0; n < NATURE_COUNT; n++)
      for (uint8_t f = 0; f < FLAVOR_COUNT; f++) {
        // 4 of the 25 tastes like each flavour; 5 like none.
        const double share = (double)byNature[n][f] / natureN[n];
        indep &= share > 0.16 * 0.95 && share < 0.16 * 1.05;
      }
    ck(indep, "the favourite flavour does not follow the nature (each 16% +-5% within every nature)");
    ck(tasteFromIVs(31, 31, 31, 31, true) == tasteFromIVs(31, 31, 31, 31, true), "the taste is the same every time");
  }

  // --- what a treat gives, by taste ---------------------------------------------
  {
    // For every taste with a preference: the liked treat gives more joy than
    // the disliked one, and some bond where the disliked gives none.
    bool more = true, bonded = true, fed = true;
    for (uint8_t t = 0; t < TASTE_COUNT; t++) {
      if (tasteLikes(t) == FLAVOR_NONE) continue;
      // A day each, so Pet's own daily bond cap never gets in the way.
      TownTreat a, b;
      withTaste(4, t, 0, DAY0 + (100 + t) * 86400u + 12 * 3600);
      gTown.treatsToday = 0;
      townTreat(p, tasteLikes(t), &a);
      withTaste(4, t, 0, DAY0 + (100 + t) * 86400u + 12 * 3600);
      gTown.treatsToday = 0;
      townTreat(p, tasteDislikes(t), &b);
      more &= a.like == TOWN_LIKE && b.like == TOWN_DISLIKE && a.joy > b.joy;
      bonded &= a.bond > 0 && b.bond == 0;
      fed &= a.food == TOWN_TREAT_FOOD && b.food == TOWN_TREAT_FOOD;
    }
    ck(more, "for every taste the liked treat gives more joy than the disliked one");
    ck(bonded, "the liked treat bonds; the disliked one does not");
    ck(fed, "any treat fills the same hunger");
    // A neutral taste: every treat is the middle one.
    uint8_t nt = 0;
    while (tasteLikes(nt) != FLAVOR_NONE) nt++;
    bool mid = true;
    for (uint8_t f = 0; f < FLAVOR_COUNT; f++) mid &= (withTaste(4, nt), townTasteOf(p, f) == TOWN_MEH);
    ck(mid, "a neutral taste is neither keen nor put off by any flavour");
  }

  // --- the price ---------------------------------------------------------------
  {
    withTaste(4, 1);
    gTown.treatsToday = 0;
    forkData.st.coins = TOWN_TREAT_PRICE;
    TownTreat t;
    ck(townTreat(p, FLAVOR_SWEET, &t) && forkData.st.coins == 0, "a treat costs its price, and exactly the price is enough");
    const uint8_t food = p.fullness, joy = p.joy, tried = townTasteTried(p), today = gTown.treatsToday;
    forkData.st.coins = TOWN_TREAT_PRICE - 1;
    ck(townCanTreat(p) == TOWN_NOCOINS, "one coin short: the cafe says so");
    ck(!townTreat(p, FLAVOR_SOUR, &t) && forkData.st.coins == TOWN_TREAT_PRICE - 1u && p.fullness == food &&
           p.joy == joy && townTasteTried(p) == tried && gTown.treatsToday == today,
       "one coin short: refused, and nothing changes");
    forkData.st.coins = 100;
    ck(!townTreat(p, FLAVOR_COUNT, &t) && forkData.st.coins == 100, "a flavour that does not exist costs nothing");
  }

  // --- who can have one -----------------------------------------------------------
  {
    withTaste(4, 1);
    p.energy = 0;
    ck(townCanTreat(p) == TOWN_OK, "a pet too tired to go out can still eat at the cafe");
    p.sleeping = true;
    ck(townCanTreat(p) == TOWN_ASLEEP && !townTreat(p, 0, nullptr), "asleep: no treat");
    p.sleeping = false;
    p.ceremony = CER_FAREWELL;
    ck(townCanTreat(p) == TOWN_BUSY, "mid-ceremony: no treat");
    p.ceremony = CER_NONE;
    forkData.st.sickKey = forkCreatureKey(p);
    TownTreat s, h;
    gTown.treatsToday = 0;
    ck(townTreat(p, tasteLikes(1), &s) && s.sick, "a sick pet may still eat");
    withTaste(4, 1);
    gTown.treatsToday = 0;
    townTreat(p, tasteLikes(1), &h);
    ck(s.joy == h.joy / 2, "...for half the joy");
  }

  // --- the day's cap -------------------------------------------------------------
  {
    withTaste(4, 1);   // likes spicy (row 0), dislikes dry
    gTown.day = 0;
    TownTreat t;
    bool given = true;
    for (int i = 0; i < TOWN_TREATS_DAY; i++) {
      p.joy = 20;
      given &= townTreat(p, tasteLikes(1), &t) && t.joy > 0 && !t.capped;
    }
    ck(given, "the first treats of a day all give joy");
    p.joy = 20;
    p.fullness = 20;
    ck(townTreat(p, tasteLikes(1), &t) && t.capped && t.joy == 0 && t.bond == 0, "past the cap a treat gives no joy or bond");
    ck(t.food == TOWN_TREAT_FOOD, "...but it still feeds");
    ck(gTown.treatsToday == TOWN_TREATS_DAY + 1, "...and it is counted");
    // A minute after midnight it starts again; so does a two-week jump.
    p.lastSeenEpoch = DAY0 + 86400 + 60;
    p.joy = 20;
    ck(townTreat(p, tasteLikes(1), &t) && !t.capped && t.joy > 0, "after midnight the cap starts again");
    for (int i = 0; i < 5; i++) townTreat(p, 0, nullptr);
    p.lastSeenEpoch = DAY0 + 15 * 86400 + 3600;
    p.joy = 20;
    ck(townTreat(p, tasteLikes(1), &t) && !t.capped && gTown.treatsToday == 1, "after two weeks away it starts again");
    // An outing on a new day clears the treats too: one daily roll for both.
    p.lastSeenEpoch = DAY0 + 16 * 86400 + 3600;
    gTown.treatsToday = TOWN_TREATS_DAY;
    townGo(p, TOWN_CAFE, nullptr);
    ck(gTown.treatsToday == 0, "an outing on a new day clears the treat count too");
  }

  // --- finding out the favourite ------------------------------------------------------
  {
    gTown.tasteKey = 0;
    gTown.tasteTried = 0;
    gTown.flavorsEver = 0;
    withTaste(4, 3);   // likes spicy, dislikes bitter
    const uint8_t like = tasteLikes(3), hate = tasteDislikes(3);
    ck(townTasteKnown(p) == FLAVOR_NONE, "a new creature's favourite is unknown");
    TownTreat t;
    townTreat(p, hate, &t);
    ck(!t.found && townTasteKnown(p) == FLAVOR_NONE, "eating the flavour it dislikes does not show the favourite");
    townTreat(p, like, &t);
    ck(t.found && townTasteKnown(p) == like, "eating its favourite shows it, once");
    townTreat(p, like, &t);
    ck(!t.found, "...and only the first time");
    // It survives a restart.
    townBegin();
    ck(townTasteKnown(p) == like && townTasteTried(p) == ((1u << like) | (1u << hate)), "what it has tried comes back after a restart");
    // Another creature, the same species and even the same taste, knows nothing.
    const uint32_t k1 = forkCreatureKey(p);
    withTaste(4, 3, 1);
    ck(forkCreatureKey(p) != k1, "(a second individual of the same taste)");
    ck(townTasteKnown(p) == FLAVOR_NONE && townTasteTried(p) == 0, "the next creature does not inherit the last one's discovery");
    townTreat(p, hate, &t);
    ck(townTasteTried(p) == (1u << hate) && gTown.tasteKey == forkCreatureKey(p), "its own tasting starts afresh");
    ck(gTown.flavorsEver == ((1u << like) | (1u << hate)), "the player's flavours-ever list keeps both creatures' tastings");
    // A neutral taste is known only once all five have been tried.
    uint8_t nt = 0;
    while (tasteLikes(nt) != FLAVOR_NONE) nt++;
    withTaste(4, nt);
    bool hidden = true;
    for (uint8_t f = 0; f < FLAVOR_COUNT; f++) {
      hidden &= townTasteKnown(p) == FLAVOR_NONE;
      townTreat(p, f, &t);
    }
    ck(hidden, "a neutral taste stays unknown until the last flavour");
    ck(t.found && townTasteKnown(p) == FLAVOR_COUNT, "after all five it reads as no preference");
  }

  // --- the record's cafe block -----------------------------------------------------------
  {
    TownState s;
    s.day = 123; s.outings = 9; s.visits[TOWN_CAFE] = 4;
    s.tasteKey = 0x80012345u; s.tasteTried = 0x15; s.treatsToday = 2; s.flavorsEver = 0x1F; s.treats = 77;
    uint8_t buf[TOWN_CAP], back0[TOWN_CAP];
    const uint16_t n = townEncode(s, buf, sizeof(buf), 3);
    TownState back;
    ck(n && townDecode(buf, n, back) && back.tasteKey == s.tasteKey && back.tasteTried == 0x15 &&
           back.treatsToday == 2 && back.flavorsEver == 0x1F && back.treats == 77 && back.outings == 9,
       "the cafe block round-trips");
    // A phase-2 record ends at the outings: it still loads, with an empty cafe.
    memcpy(back0, buf, n);
    const uint16_t n1 = ckptSeal(back0, n - CKPT_CRC - TOWN_GAMES_BLOCK - TOWN_STAMP_BLOCK - TOWN_CENTER_BLOCK - TOWN_PARK_BLOCK - TOWN_CAFE_BLOCK, TOWN_MAGIC, 1, 3);
    ck(n1 && townDecode(back0, n1, back) && back.outings == 9 && back.visits[TOWN_CAFE] == 4 &&
           back.tasteKey == 0 && back.tasteTried == 0 && back.treats == 0,
       "a record from before the cafe loads, with the cafe empty");
    // Bits for flavours this build does not have are dropped, not believed.
    s.tasteTried = 0xFF; s.flavorsEver = 0xE0;
    const uint16_t n2 = townEncode(s, buf, sizeof(buf), 4);
    ck(townDecode(buf, n2, back) && back.tasteTried == 0x1F && back.flavorsEver == 0, "flavour bits past FLAVOR_COUNT are dropped");
  }

  printf(bad ? "FAILED (%d)\n" : "PASSED\n", bad);
  return bad ? 1 : 0;
}
