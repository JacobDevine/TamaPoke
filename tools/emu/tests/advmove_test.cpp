// Adventures, E: moves and pacing (FEATURES_PLAN 12k). Each move button shows
// what it does to the boss, as the engine reckons it; a transform plays as the
// evolution does, two white silhouettes trading places faster and faster, a
// flash, then the new form in colour. Driven through the real fight screen.
#include "Arduino.h"
#include <vector>
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include "inventory.h"
#include "items.h"
#include "fork.h"
#include "fork_adv.h"
// 12m: a move may be cooling down, so a test starts a turn on the first move
// the player may actually press (the screen refuses the others).
static uint8_t readyMove() {
  for (uint8_t i = 0; i < MOVE_SLOTS; i++)
    if (raidSlotReady(gAdv.battle.seat[0], i)) return i;
  return 0;
}
#include "fork_i18n.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 67;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void emuAdvanceMs(uint32_t ms);
void setup();
void loop();
void render();
int uiAdvLabels();
int uiAdvOverlaps(bool dump);
void onTap(int16_t x, int16_t y);
uint8_t uiCurrentScreen();
void uiExploreRects(int *regY, int *regH, int *difY, int *difH, int *btnY, int *btnH);
void uiAdvRect(uint8_t what, uint8_t i, int *x, int *y, int *w, int *h);
const char *uiAdvKeepTitle();
bool uiAdvPlaying();
uint8_t uiAdvPlayAt();
bool uiAdv2x();
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h);
static void tapTab(int i) {
  int x, y, w, h;
  uiExploreTabRect(i, &x, &y, &w, &h);
  onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
}
uint32_t rtcEpoch();
void rtcSetEpoch(uint32_t e);
extern Pet pet;
extern Party party;
extern bool exploreOpen, forkExpMode, forkAdvMode;
extern uint8_t forkAdvDiff;
extern uint16_t gRegionArt;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;


static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const int H = 1010;
static const uint32_t T0 = 20769u * 86400u + 12 * 3600;

enum { R_DIFF, R_START, R_LOAN, R_DOOR, R_MOVE, R_TWO, R_KEEP, R_GIVEUP, R_SPEED = 14 };
static void tapRect(uint8_t what, uint8_t i) {
  int x, y, w, h;
  uiAdvRect(what, i, &x, &y, &w, &h);
  onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
}

static bool flushes() {
  gfx->frameReady = false;
  render();
  return gfx->frameReady;
}

const char *uiAdvEffShown(uint8_t i);
const char *uiAdvIntent(uint8_t a);
uint8_t uiAdvIntentThreat(uint8_t a);
const char *uiAdvCell(uint8_t i);
uint8_t uiAdvFormDrawn();
bool uiAdvFormFlash();
uint32_t uiAdvFormFlashMs();
bool uiAdvFormLoaded();
const RaidEvent *uiAdvEvent();
void advEvTimingT(const RaidEvent &e, uint32_t *hit, uint32_t *dur);

enum { R_MEGA = 15 };
static const uint8_t RAZOR = 27, TBOLT = 23, EMBER = 11, GROWL = 82;

// A tank of a boss with no shields, of the given typing; seat 0 full and
// holding the four moves above.
static void setUp(uint8_t t1, uint8_t t2) {
  RaidBattle &b = gAdv.battle;
  b.boss.mon.maxHp = b.boss.mon.hp = 9000;
  b.boss.mon.typed = true;
  b.boss.mon.type1 = t1;
  b.boss.mon.type2 = t2;
  b.boss.shields = 0;
  b.boss.barrier = RAID_BARRIERS_MAX;
  for (uint8_t i = 0; i < RAID_SEATS; i++) { b.seat[i].mon.hp = b.seat[i].mon.maxHp; b.seat[i].down = false; }
  Combatant &me = b.seat[0].mon;
  me.moves[0] = RAZOR; me.moves[1] = TBOLT; me.moves[2] = EMBER; me.moves[3] = GROWL;
  memset(b.seat[0].cool, 0, sizeof(b.seat[0].cool));   // 12m: every move ready and fresh
  b.seat[0].lastMv = b.seat[0].streak = 0;
  gAdv.hearts = RAID_HEARTS;
}

static bool chips(const char *a, const char *b, const char *c, const char *d) {
  render();
  const char *want[4] = { a, b, c, d };
  bool ok = true;
  for (uint8_t i = 0; i < 4; i++) {
    if (strcmp(uiAdvEffShown(i), want[i])) ok = false;
    printf("      [%u] '%s'%s", i, uiAdvEffShown(i), i == 3 ? "\n" : "");
  }
  return ok;
}

// Every event of the turn a move tap starts, tapped through; `at` sees each first.
template <class F> static void playTurn(uint8_t slot, F at) {
  tapRect(R_MOVE, slot);
  for (int ev = 0; ev < RAID_EVENTS_MAX + 2 && uiAdvPlaying(); ev++) {
    const RaidEvent *ep = uiAdvEvent();
    if (ep) {
      const RaidEvent e = *ep;
      uint32_t hit, dur;
      advEvTimingT(e, &hit, &dur);
      at(e, hit, dur);
    }
    render();
    if (uiAdvPlaying()) tapRect(R_MOVE, readyMove());
  }
  for (int p = 0; p < RAID_EVENTS_MAX + 2 && uiAdvPlaying(); p++) { emuAdvanceMs(50); render(); if (uiAdvPlaying()) tapRect(R_MOVE, readyMove()); }
}

// White pixels inside the caption box (the move grid's place while a turn plays).
static int whiteInBox() {
  int x0, y0, w0, h0, x3, y3, w3, h3, mx, my, mw, mh;
  uiAdvRect(R_MOVE, 0, &x0, &y0, &w0, &h0);
  uiAdvRect(R_MOVE, 3, &x3, &y3, &w3, &h3);
  uiAdvRect(R_MEGA, 0, &mx, &my, &mw, &mh);
  const uint16_t *buf = gfx->getFramebuffer();
  int n = 0;
  for (int y = my + 12; y < y3 + h3 - 50; y++)
    for (int x = x0 + 12; x < x3 + w3 - 12; x++)
      if (buf[y * 466 + x] == 0xFFFF) n++;
  return n;
}

// The Explore page's lobby opens on the Deep Den (fork_denui.h); these
// checks are the raid's, so they set its DEN RAID mode.
extern bool denLobbyRaid;

int main() {
  denLobbyRaid = true;
  gRegionArt = 0xFFFF;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkSetFeatures(true);
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  rtcSetEpoch(T0);
  pet.dbgSetSeen(T0);
  forkData.begin();
  forkTestSetSickness(false);
  advBegin();
  forkData.st.coins = 100;
  exploreOpen = true;
  tapTab(2);
  forkAdvDiff = RAID_NORMAL;
  tapRect(R_DIFF, RAID_NORMAL);
  tapRect(R_START, 0);
  tapRect(R_LOAN, 0);
  tapRect(R_DOOR, 0);
  ck(gAdv.phase == ADV_FIGHT, "a fight to look at");

  // ---- E1. each move button says what it does to the boss --------------------------
  setUp(T_WATER, T_GROUND);
  ck(chips("x4", "x0", "x1/2", ""), "WATER/GROUND: grass x4, electric x0, fire x1/2, a status move none");
  setUp(T_NORMAL, T_NONE);
  ck(chips("", "", "", ""), "a neutral move carries no chip");
  setUp(T_GHOST, T_NONE);   // GROWL is NORMAL: a damaging NORMAL move would read x0
  ck(chips("", "", "", ""), "a status move carries none, even where its type would not touch");
  setUp(T_FIRE, T_NONE);
  ck(chips("x1/2", "", "x1/2", ""), "FIRE: grass and fire x1/2");
  setUp(T_WATER, T_FLYING);
  ck(chips("", "x4", "x1/2", ""), "WATER/FLYING: electric x4, grass cancels out (x2 and x1/2)");

  // ...and the chip is the engine's number: the hit lands as the button said.
  {
    int hits = 0, agree = 0, chipsInPlay = 0;
    for (int turn = 0; turn < 8 && hits < 3 && gAdv.phase == ADV_FIGHT; turn++) {
      setUp(T_WATER, T_GROUND);
      render();
      const char *said = uiAdvEffShown(0);
      const bool four = !strcmp(said, "x4");
      playTurn(0, [&](const RaidEvent &e, uint32_t hit, uint32_t) {
        emuAdvanceMs(hit / 2);
        render();
        for (uint8_t i = 0; i < MOVE_SLOTS; i++) if (uiAdvEffShown(i)[0]) chipsInPlay++;
        if (e.actor != 0 || e.log.move != RAZOR || e.log.missed) return;
        hits++;
        if (four && e.log.effPct == 400) agree++;
      });
    }
    ck(hits >= 2 && agree == hits, "the hit lands at the multiplier its button showed");
    ck(chipsInPlay == 0, "no chips while a turn plays (the box is the story's)");
  }

  uint32_t hit1x = 0;
  // ---- E2. the transform ----------------------------------------------------------
  {
    RaidSeat &s = gAdv.battle.seat[0];
    uint8_t mx = 0;
    for (uint8_t id = 1; id <= FORM_COUNT; id++)
      if (FORM_TBL[id].dex == 6 && !strcmp(FORM_TBL[id].label, "MEGA X")) mx = id;
    Combatant zard;
    raidMon(zard, 6, 40, 15, false);
    s.mon = zard;
    s.form = mx;
    s.formed = false;
    setUp(T_NORMAL, T_NONE);
    render();
    ck(mx && !uiAdvFormLoaded(), "(premise: a CHARIZARD with MEGA X, nothing streamed yet)");
    const int restWhite = whiteInBox();
    ck(uiAdvLabels() > 6 && uiAdvOverlaps(true) == 0, "the TRANSFORM row and the moves overlap nothing (part 12e)");
    tapRect(R_MEGA, 0);
    int seen = 0, early = 0, flips = 0, flipsA = 0, flipsB = 0, white = 0, flash = 0, colour = 0, after = 0;
    int loaded = 0;
    playTurn(0, [&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
      if (!e.transformed) return;
      seen++;
      // Frame by frame until the new form shows in colour.
      uint8_t last = 0;
      uint32_t t = 0;
      for (; t < 2 * hit; t += 20) {
        emuAdvanceMs(20);
        render();
        const uint8_t d = uiAdvFormDrawn();
        if (d == 3) break;
        if (d != 1 && d != 2) early++;
        if (last && d != last) { flips++; (t < hit / 2 ? flipsA : flipsB)++; }
        last = d;
        if (t == 100) { white = whiteInBox(); loaded = uiAdvFormLoaded(); }
      }
      if (uiAdvFormDrawn() == 3 && uiAdvFormFlash() && t + 160 >= hit) flash++;   // not before the hit
      emuAdvanceMs(uiAdvFormFlashMs() + 60);
      render();
      if (uiAdvFormDrawn() == 3 && !uiAdvFormFlash()) colour++;
      hit1x = hit;
      (void)dur;
    });
    render();
    after = uiAdvFormLoaded() ? 0 : 1;
    printf("      %d flips (%d in the first half, %d in the second), %d white px at rest, %d in the flicker\n",
           flips, flipsA, flipsB, restWhite, white);
    ck(seen == 1 && s.formed, "(premise: the turn opened with the transform)");
    ck(loaded, "its two sprites are streamed for it");
    ck(early == 0, "until the hit only its silhouettes show");
    ck(white > restWhite + 400, "and they are white, on a dark stage");
    ck(flips >= 8 && flipsB > flipsA, "they trade places, faster and faster");
    ck(flash == 1, "a white flash at the hit, the new form under it");
    ck(colour == 1, "then the new form in colour");
    ck(after, "and the sprites are freed once the turn has played");
    // Its icon in the seat strip follows too. The same frame with the seat's
    // combatant back in its species must differ; the stage sprite is gone by
    // now (just checked), so only the icon can.
    render();
    const std::vector<uint16_t> mega(gfx->buffer(), gfx->buffer() + 466 * H);
    s.mon.form = 0;
    render();
    const std::vector<uint16_t> plain(gfx->buffer(), gfx->buffer() + 466 * H);
    s.mon.form = mx;
    int d = 0;
    for (size_t k = 0; k < mega.size(); k++) if (mega[k] != plain[k]) d++;
    printf("      %d pixels differ with the seat back in its species\n", d);
    ck(d > 100, "and its seat icon is MEGA X's");
  }

  // ---- 2X halves it ----------------------------------------------------------------
  {
    RaidSeat &s = gAdv.battle.seat[0];
    s.formed = false;
    if (!uiAdv2x()) tapRect(R_SPEED, 0);
    setUp(T_NORMAL, T_NONE);
    render();
    tapRect(R_MEGA, 0);
    int quick = 0, seen = 0;
    playTurn(0, [&](const RaidEvent &e, uint32_t hit, uint32_t) {
      if (!e.transformed) return;
      seen++;
      emuAdvanceMs(hit + 30);
      render();
      if (uiAdvFormDrawn() == 3 && hit1x && hit == hit1x / 2) quick++;
    });
    ck(seen == 1 && quick == 1, "at 2X the flash comes in half the time");
    tapRect(R_SPEED, 0);
  }
  // ---- 12m. the boss's intents, and cooling and STALE on the buttons ----------------
  // Read back off what the screen drew, against what the ENGINE planned.
  {
    setUp(T_NORMAL, T_NONE);
    RaidBattle &b = gAdv.battle;
    raidPlanIntents(b);
    render();
    const RaidIntent &in = b.boss.intent[0];
    char want[48] = "";
    if (in.kind == INTENT_MOVE && in.target < RAID_SEATS)
      snprintf(want, sizeof(want), "%s > %s", moveName(in.mv), b.seat[in.target].mon.name);
    printf("      intent row: '%s'\n", uiAdvIntent(0));
    ck(want[0] && !strcmp(uiAdvIntent(0), want) &&
       uiAdvIntentThreat(0) == raidThreatOf(b.boss.mon, b.seat[in.target].mon, in.mv),
       "the intent row is the boss's planned move, its target and the hit's threat word");
    b.boss.stunned = true;
    raidPlanIntents(b);
    render();
    ck(!strcmp(uiAdvIntent(0), FT(FS_INTENT_STUNNED)) && uiAdvIntentThreat(0) == 0xFF,
       "a stunned boss's row says so, with no threat");
    b.boss.stunned = false;
    raidPlanIntents(b);

    b.seat[0].cool[1] = 2;
    render();
    char ready[24];
    snprintf(ready, sizeof(ready), FT(FS_ADV_READY_FMT), 2u);
    ck(!strcmp(uiAdvCell(1), ready), "a cooling move's button says when it is back");
    const uint16_t t0 = b.turn;
    tapRect(R_MOVE, 1);
    ck(b.turn == t0 && !uiAdvPlaying(), "and tapping it starts no turn");
    b.seat[0].cool[1] = 0;
    b.seat[0].lastMv = RAZOR;
    b.seat[0].streak = 1;
    render();
    printf("      after a RAZOR LEAF: '%s'\n", uiAdvCell(0));
    ck(strstr(uiAdvCell(0), "-20%") && !uiAdvCell(1)[0], "a repeat shows its stale share on that button only");
    b.seat[0].lastMv = b.seat[0].streak = 0;
  }

  ck(flushes(), "the fight still flushes");

  printf("%s\n", bad ? "advmove_test: FAILED" : "advmove_test: all passed");
  return bad ? 1 : 0;
}
