// The adventure on the den (android/REDESIGN_PLAN.md, part 12): every page of a
// run on a phone's full-height screen, in all seven languages, with nothing it
// draws as a label or a pill running into another or off the canvas. The owner
// asked for exactly that ("make sure there's no overlap on any of those pills"),
// and the old fight rows had a name the type chips ran into at 44 px.
//
// The labels are the ones the den pages record as they draw them
// (uiAdvLabels(), uiAdvOverlaps()), so each check also asserts that a page
// recorded some: a page that recorded nothing would pass vacuously.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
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
#include "i18n.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 29;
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
void render();
void onTap(int16_t x, int16_t y);
void uiAdvRect(uint8_t what, uint8_t i, int *x, int *y, int *w, int *h);
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h);
bool uiAdvPlaying();
uint8_t uiAdvFx();
bool uiAdvMovesOn();
int uiAdvLabels();
int uiAdvOverlaps(bool dump);
void rtcSetEpoch(uint32_t e);
extern Pet pet;
extern bool exploreOpen;
extern uint8_t forkAdvDiff;
extern uint16_t gRegionArt;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;
extern Lang gLang;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const int H = 1010;
static const uint32_t T0 = 20769u * 86400u + 12 * 3600;
enum { R_DIFF, R_START, R_LOAN, R_DOOR, R_MOVE, R_TWO, R_KEEP, R_GIVEUP };

static void tapRect(uint8_t what, uint8_t i) {
  int x, y, w, h;
  uiAdvRect(what, i, &x, &y, &w, &h);
  onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
}
static void at(uint32_t ms) { emuAdvanceMs(ms); render(); }
static void settle() { render(); for (int i = 0; i < 60 && (uiAdvFx() || uiAdvPlaying()); i++) at(100); }

// The page as it stands, in every language: labels recorded, none colliding.
static void page(const char *what) {
  const Lang was = gLang;
  int worst = 0, fewest = 999;
  Lang at_ = LANG_EN;
  for (int l = 0; l < LANG_COUNT; l++) {
    gLang = (Lang)l;
    render();
    const int o = uiAdvOverlaps(false), n = uiAdvLabels();
    if (n < fewest) fewest = n;
    if (o > worst) { worst = o; at_ = (Lang)l; }
  }
  if (worst) { gLang = at_; render(); printf("      language %d:\n", (int)at_); uiAdvOverlaps(true); }
  gLang = was;
  render();
  char m[160];
  snprintf(m, sizeof(m), "%s: labels recorded in every language (at least %d)", what, fewest);
  ck(fewest >= 3, m);
  snprintf(m, sizeof(m), "%s: no label or pill overlaps another or leaves the screen", what);
  ck(worst == 0, m);
}

// The boss one blow from the end, then moves until the fight has played out.
static void winFight() {
  for (int t = 0; t < 40 && gAdv.phase == ADV_FIGHT; t++) {
    RaidBoss &k = gAdv.battle.boss;
    k.shields = 0; k.barrier = RAID_BARRIERS_MAX; k.mon.hp = 1;
    settle();
    tapRect(R_MOVE, readyMove());
    settle();
  }
  settle();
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
  forkData.st.coins = 500;
  exploreOpen = true;
  {
    int x, y, w, h;
    uiExploreTabRect(2, &x, &y, &w, &h);
    onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  }
  render();
  ck(gAdv.phase == ADV_IDLE, "(premise: the adventure tab, idle)");
  for (uint8_t d = 0; d < RAID_DIFFS; d++) {
    tapRect(R_DIFF, d);
    page(d == 0 ? "the lobby, EASY" : d == 1 ? "the lobby, NORMAL" : "the lobby, HARD");
  }
  tapRect(R_START, 0);
  ck(gAdv.phase == ADV_LOAN, "(premise: a run, at its loan)");
  page("the loans");
  tapRect(R_LOAN, 0);
  page("a loan picked");   // the loan pick moves straight on to the doors
  ck(gAdv.phase == ADV_DOOR, "(premise: the doors)");
  page("the doors");
  {
    const uint16_t hp = gAdv.seat[1].hp;
    gAdv.seat[1].hp = 0;
    page("the doors, a seat down");
    gAdv.seat[1].hp = hp;
  }
  tapRect(R_GIVEUP, 0);
  page("the doors, GIVE UP asking");
  emuAdvanceMs(3500);
  tapRect(R_DOOR, 0);
  settle();
  ck(gAdv.phase == ADV_FIGHT && uiAdvMovesOn(), "(premise: a fight, its moves on screen)");
  page("the fight, its moves");
  winFight();
  ck(gAdv.phase == ADV_CATCH, "(premise: a catch)");
  settle();
  page("the catch");
  emuAdvanceMs(1000);
  tapRect(R_TWO, 1);   // KEEP MINE
  for (int s = 1; s < ADV_STAGES - 1 && gAdv.phase == ADV_DOOR; s++) {
    tapRect(R_DOOR, s % 2);
    settle();
    if (s == 2) { ck(uiAdvMovesOn(), "(premise: its moves on screen)"); page("a fight further in"); }
    winFight();
    settle();
    emuAdvanceMs(1000);
    tapRect(R_TWO, 1);
  }
  settle();
  ck(gAdv.phase == ADV_FIGHT && gAdv.battle.boss.final && uiAdvMovesOn(), "(premise: the boss, the moves on screen)");
  page("the final fight (the BOSS badge)");
  winFight();
  settle();
  emuAdvanceMs(1000);
  ck(gAdv.phase == ADV_KEEP && gAdv.caughtN == ADV_STAGES, "(premise: KEEP ONE, five catches)");
  page("KEEP ONE");
  tapRect(R_KEEP, 0);
  page("KEEP ONE, the boss chosen (its reward line)");
  tapRect(R_KEEP, gAdv.caughtN);
  page("KEEP ONE, nothing chosen");

  // A run given up with one catch: a short grid.
  {
    tapRect(R_TWO, 0);   // DONE
    settle();
    emuAdvanceMs(1000);
    ck(gAdv.phase == ADV_IDLE, "(premise: the run is over)");
    tapRect(R_START, 0);
    emuAdvanceMs(100);
    tapRect(R_START, 0);   // a paid run asks first
    tapRect(R_LOAN, 1);
    tapRect(R_GIVEUP, 0);
    tapRect(R_GIVEUP, 0);
    settle();
    ck(gAdv.phase == ADV_KEEP && !gAdv.won, "(premise: a run given up, at KEEP)");
    page("KEEP ONE after giving up");
  }

  printf("%s\n", bad ? "SOME CHECKS FAILED" : "all passed");
  return bad ? 1 : 0;
}
