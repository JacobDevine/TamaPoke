// The Town's stamp card (fork_town.h; android/TOWN_PLAN.md, phase 6): stamps
// derived from the record's own counters, each announced once, a full row's
// hat and a full card's medal each given once ever, the card surviving all
// three endings and a reload, and the record's stamp block.
#include "Arduino.h"
#include "Preferences.h"
#include "fork.h"
#include "fork_town.h"
#include "fork_i18n.h"
#include "ckpt.h"
#include "pet.h"
#include "i18n.h"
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

static const uint32_t DAY0 = 20000u * 86400u;

static void awake(Pet &p) {
  if (p.isEgg()) p.dbgHatchAs(4, false);
  p.sleeping = false;
  p.ceremony = CER_NONE;
  p.energy = 90; p.joy = 50; p.fullness = 80; p.hygiene = 80;
  p.lastSeenEpoch = DAY0 + 12 * 3600;
  forkData.st.expKey = 0;
  forkData.st.sickKey = 0;
}

// The head banner's two lines, or empty ones.
static void head(const char **a, const char **b) {
  static const char *none = "";
  if (!forkBanner(a, b)) { *a = none; *b = none; }
}

// Every counter the card asks, to exactly what it needs.
static void fill(TownState &s) {
  for (uint8_t i = 0; i < TOWN_PLACES; i++) s.visits[i] = 10;
  s.martBuys = 1; s.dealBuys = 1; s.treats = 10; s.flavorsEver = 0x1F; s.fetches = 10; s.cures = 3;
  for (int16_t d = 1; d <= 25; d++) s.met[d >> 3] |= 1u << (d & 7);
}

int main() {
  forkSetFeatures(true);
  gRegionArt = 0xFFFF;
  gNowMs = 1000;   // the banner queue takes millis() 0 for "never drawn"
  nvs().clear();
  Pet p;
  p.begin();
  townBegin();
  awake(p);

  // --- derived, never stored ----------------------------------------------------
  {
    TownState s;
    ck(townStampMask(s) == 0, "a new record has no stamps");
    s.visits[TOWN_CAFE] = 1;
    ck(townStampMask(s) == (1u << (TOWN_CAFE * TOWN_STAMP_ROW)), "one cafe visit is the cafe's first stamp, and only that");
    s.visits[TOWN_MART] = 9;
    ck(townStampOf(s, 0) && !townStampOf(s, 1), "nine Mart visits: the first stamp, not the ten");
    uint32_t have = 0, need = 0;
    ck(townStampProgress(s, 1, &have, &need) && have == 9 && need == 10, "progress reads 9/10");
    s.visits[TOWN_MART] = 400;
    ck(townStampProgress(s, 1, &have, &need) && have == 10, "progress is capped at the need");
    s.flavorsEver = 0x0F;
    ck(!townStampOf(s, TOWN_CAFE * TOWN_STAMP_ROW + 3), "four flavours of five: not every flavour");
    s.flavorsEver = 0x1F;
    ck(townStampOf(s, TOWN_CAFE * TOWN_STAMP_ROW + 3), "all five: stamped");
    for (int16_t d = 1; d <= 24; d++) s.met[d >> 3] |= 1u << (d & 7);
    ck(townStampOf(s, TOWN_PARK * TOWN_STAMP_ROW + 2) && !townStampOf(s, TOWN_PARK * TOWN_STAMP_ROW + 3),
       "24 species met: the 10, not the 25");
    TownState f;
    fill(f);
    ck(townStampMask(f) == TOWN_STAMP_ALL, "exactly the needs fill the whole card");
    ck(!townStampOf(f, TOWN_STAMPS) && !townStampProgress(f, TOWN_STAMPS, &have, &need), "past the last stamp is nothing");
    bool hats = true;
    for (uint8_t i = 0; i < TOWN_PLACES; i++)
      for (uint8_t j = 0; j < i; j++) hats &= townStampHat(i) != townStampHat(j) && townStampHat(i) != FORK_ACC_NONE;
    ck(hats, "every row gives a hat of its own");
  }

  // --- the actions stamp, and each stamp is announced once -------------------------
  {
    forkBannerClear();
    TownOuting o;
    ck(townGo(p, TOWN_MART, &o), "an outing to the Mart");
    const char *a, *b;
    head(&a, &b);
    ck(townStamps() == 1 && !strcmp(a, FT(FS_STAMP_NEW)) && !strcmp(b, FT(FS_STAMP_VISIT)),
       "the first visit stamps the Mart, with a banner naming it");
    forkBannerClear();
    p.energy = 90;
    townGo(p, TOWN_MART, &o);
    head(&a, &b);
    ck(!*a, "a second visit stamps nothing new and says nothing");
    townMartBought(p, false);
    ck(gTown.martBuys == 1 && gTown.dealBuys == 0 && townStampOf(gTown, 2) && !townStampOf(gTown, 3),
       "a purchase at the Mart stamps BUY, not the deal");
    townMartBought(p, true);
    ck(gTown.dealBuys == 1 && townStampOf(gTown, 3), "buying the deal stamps it");
    townStampPoll(p);
    forkBannerClear();
    townStampPoll(p);
    head(&a, &b);
    ck(!*a, "polling again announces nothing");
    // Earned before anyone looked (a save from before the card): one banner counts them.
    gTown.visits[TOWN_CAFE] = 1;
    gTown.visits[TOWN_PARK] = 1;
    townStampPoll(p);
    head(&a, &b);
    char two[32];
    snprintf(two, sizeof(two), FT(FS_STAMPS_NEW_FMT), 2u);
    ck(!strcmp(a, FT(FS_STAMP_NEW)) && !strcmp(b, two), "two stamps at once are one banner that counts them");
    forkBannerClear();
  }

  // --- a full row gives its hat once; a full card a medal once ----------------------
  {
    ck(!forkAccOwned(FORK_ACC_VISOR), "no visor before the Mart's row is full");
    gTown.visits[TOWN_MART] = 10;
    townStampPoll(p);
    ck(forkAccOwned(FORK_ACC_VISOR) && (gTown.stampPaid & 1), "the full Mart row gives the visor");
    ck(!forkAccOwned(FORK_ACC_CHEF), "and nothing for a row that is not full");
    // Taking it away proves the row is paid once, not "while not owned".
    forkData.st.accOwnedHi &= ~(1u << (FORK_ACC_VISOR - 17));
    townStampPoll(p);
    ck(!forkAccOwned(FORK_ACC_VISOR), "a paid row does not pay again");
    forkAccGive(FORK_ACC_VISOR);

    const uint16_t medals0 = p.totalMedals;
    fill(gTown);
    forkBannerClear();
    townStampPoll(p);
    ck(forkAccOwned(FORK_ACC_CHEF) && forkAccOwned(FORK_ACC_SUNHAT) && forkAccOwned(FORK_ACC_NURSE),
       "the other three rows give their hats");
    ck(p.totalMedals == medals0 + 1 && (gTown.stampPaid & TOWN_PAID_MEDAL), "the full card gives one medal");
    const char *a, *b;
    head(&a, &b);
    ck(!strcmp(a, FT(FS_ACC_NEW)), "completing the card leads with the hats, not a count the queue would drop");
    townStampPoll(p);
    townStampPoll(p);
    ck(p.totalMedals == medals0 + 1, "and only one, however often it is polled");
    Pet q;
    q.begin();
    ck(q.totalMedals == medals0 + 1, "the medal is saved with the player");
  }

  // --- the card is the player's: endings and a reload --------------------------------
  {
    const uint16_t m = townStamps();
    const uint8_t paid = gTown.stampPaid;
    const char *names[] = { "farewell", "runaway", "release" };
    for (int e = 0; e < 3; e++) {
      Pet r;
      r.begin();
      awake(r);
      r.ageMinutes = 4UL * 24 * 60;
      if (e == 0) r.startFarewell(); else if (e == 1) r.startRunaway(); else r.release();
      gNowMs += 60000;
      r.update(gNowMs);
      char msg[80];
      snprintf(msg, sizeof(msg), "the %s ends in an egg", names[e]);
      ck(r.isEgg(), msg);
      townBegin();
      snprintf(msg, sizeof(msg), "the card and its rewards survive a %s and a reload", names[e]);
      ck(townStamps() == m && gTown.stampPaid == paid && gTown.stampSeen == m, msg);
      townStampPoll(r);
      snprintf(msg, sizeof(msg), "and nothing is paid twice after a %s", names[e]);
      ck(r.totalMedals == p.totalMedals, msg);
    }
  }

  // --- the record's stamp block ------------------------------------------------------
  {
    TownState s;
    s.outings = 7; s.cures = 2; s.martBuys = 70000; s.dealBuys = 3; s.stampSeen = 0x8421; s.stampPaid = 0x15;
    uint8_t buf[TOWN_CAP], cut[TOWN_CAP];
    const uint16_t n = townEncode(s, buf, sizeof(buf), 9);
    TownState back;
    ck(n && n <= TOWN_CAP && townDecode(buf, n, back) && back.martBuys == 70000 && back.dealBuys == 3 &&
           back.stampSeen == 0x8421 && back.stampPaid == 0x15 && back.cures == 2 && back.outings == 7,
       "the stamp block round-trips, beside the older blocks");
    // A phase-5 record ends after the Center: it loads with nothing announced
    // or paid, so its first poll announces what its counters already earned.
    memcpy(cut, buf, n);
    const uint16_t n5 = ckptSeal(cut, n - CKPT_CRC - TOWN_GAMES_BLOCK - TOWN_STAMP_BLOCK, TOWN_MAGIC, 4, 9);
    ck(n5 && townDecode(cut, n5, back) && back.cures == 2 && back.martBuys == 0 && back.stampSeen == 0 &&
           back.stampPaid == 0,
       "a record from before the card loads, with nothing announced or paid");
    // A later build's bits (more stamps, more rewards) are not this build's.
    s.stampSeen = 0xFFFF; s.stampPaid = 0xFF;
    const uint16_t nl = townEncode(s, buf, sizeof(buf), 10);
    ck(nl && townDecode(buf, nl, back) && back.stampSeen == TOWN_STAMP_ALL &&
           back.stampPaid == (((1u << TOWN_PLACES) - 1) | TOWN_PAID_MEDAL),
       "bits past this build's stamps and rewards are dropped");
  }

  // --- the strings ------------------------------------------------------------------
  {
    int problems = 0;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      char t[48];
      for (uint8_t i = 0; i < TOWN_STAMPS; i++) {
        townStampText(i, t, sizeof(t));
        if (!*t || strlen(t) > 27) { printf("  lang %u stamp %u: '%s'\n", l, i, t); problems++; }
      }
      char many[40];
      snprintf(many, sizeof(many), FT(FS_STAMPS_NEW_FMT), 16u);
      if (strlen(FT(FS_STAMP_NEW)) > 23 || strlen(FT(FS_STAMP_FULL)) > 23 || strlen(many) > 27 ||
          strlen(FT(FS_STAMP_MEDAL)) > 27 || strlen(FT(FS_SUB_STAMPS)) > 10 || strlen(FT(FS_STAMPS_HINT)) > 36) {
        printf("  lang %u: a banner, the pill or the hint is too long\n", l);
        problems++;
      }
    }
    setLang(LANG_EN);
    ck(problems == 0, "every stamp's line, the banners, the pill and the hint fit, in all seven languages");
  }

  // --- switch off: none of it -------------------------------------------------------
  {
    forkSetFeatures(false);
    const uint32_t buys = gTown.martBuys;
    townMartBought(p, true);
    ck(gTown.martBuys == buys, "with the fork off, the Mart counts nothing");
    forkSetFeatures(true);
  }

  printf(bad ? "FAILED (%d)\n" : "PASSED\n", bad);
  return bad ? 1 : 0;
}
