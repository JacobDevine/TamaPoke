// Adventures, D: your team (FEATURES_PLAN 12j). A seat that goes down drains,
// then turns grey and slumps, and stays grey while it is down; the heart it
// cost flies from its row to the header and breaks there (the header counts it
// until it lands); the revive sparkles, flashes, and fills the bar from empty
// to the revive share. Driven through the real fight screen, an event at a time.
#include "Arduino.h"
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

uint32_t g_seed = 61;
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

uint8_t uiAdvGreyMask();
uint8_t uiAdvHeartsDrawn();
int uiAdvHeartsFlying();
int uiAdvHeartsBreaking();
int uiAdvSparks();
int uiAdvSinkPx();
bool uiAdvReviveFlash();
float uiAdvSeatHpShown(uint8_t i);
const RaidEvent *uiAdvEvent();
void advEvTimingT(const RaidEvent &e, uint32_t *hit, uint32_t *dur);

// Every seat one blow from going down, the boss a tank with no shields.
static void brink() {
  RaidBattle &b = gAdv.battle;
  b.boss.mon.maxHp = 9000;
  b.boss.mon.hp = 9000;
  b.boss.shields = 0;
  b.boss.barrier = RAID_BARRIERS_MAX;
  for (uint8_t i = 0; i < RAID_SEATS; i++) {
    b.seat[i].mon.hp = 1;
    b.seat[i].down = false;
  }
  gAdv.hearts = RAID_HEARTS;
}

static uint8_t downMask(const RaidEvent &e) {
  if (!e.heartsLost) return 0;
  uint8_t m = 0;
  if (e.target < RAID_SEATS && !e.targetHp) m |= 1 << e.target;
  if (e.actor < RAID_SEATS && !e.actorHp) m |= 1 << e.actor;
  return m;
}

// Plays the turn the move tap started, calling `at(e, hit, dur)` at the start
// of each event; it may advance the clock (staying inside the event), and the
// event is then tapped through.
static bool stuckPlaying = false;
template <class F> static void playTurn(F at) {
  tapRect(R_MOVE, readyMove());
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
  stuckPlaying |= uiAdvPlaying();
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

  // ---- at rest, nobody is grey ------------------------------------------------------
  brink();
  for (uint8_t i = 0; i < RAID_SEATS; i++) gAdv.battle.seat[i].mon.hp = gAdv.battle.seat[i].mon.maxHp;
  render();
  ck(uiAdvGreyMask() == 0 && uiAdvHeartsDrawn() == RAID_HEARTS, "at rest: every seat in colour, every heart whole");

  // ---- going down -------------------------------------------------------------------
  {
    int downs = 0, earlyGrey = 0, grey = 0, slumping = 0, slumped = 0, counted = 0, flew = 0, landed = 0;
    int others = 0, stayed = 0, revives = 0, sparkBefore = 0, back = 0, flash = 0, filling = 0, filled = 0;
    for (int turn = 0; turn < 20 && gAdv.phase == ADV_FIGHT && (downs < 4 || revives < 4); turn++) {
      brink();
      render();
      uint8_t wentDown = 0;
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        const uint8_t m = downMask(e);
        if (e.revived) {
          revives++;
          const uint8_t s = e.actor;
          emuAdvanceMs(100);
          render();
          if (((uiAdvGreyMask() >> s) & 1) && uiAdvSparks() > 0) sparkBefore++;
          emuAdvanceMs(hit - 100 + 60);
          render();
          const float want = gAdv.battle.seat[s].mon.maxHp * RAID_REVIVE_PCT / 100.0f;
          if (!((uiAdvGreyMask() >> s) & 1)) back++;
          if (uiAdvReviveFlash()) flash++;
          if (uiAdvSeatHpShown(s) > 0 && uiAdvSeatHpShown(s) < want - 1) filling++;
          emuAdvanceMs(dur - hit - 60 - 20);
          render();
          if (uiAdvSeatHpShown(s) > want - 1.5f && uiAdvSparks() == 0) filled++;
          return;
        }
        if (!m) {   // the companion: nothing else turns a seat grey or flies a heart
          emuAdvanceMs(hit + 600);
          render();
          if ((uiAdvGreyMask() & ~wentDown) || uiAdvHeartsFlying() || uiAdvHeartsBreaking()) others++;
          if (wentDown) { if ((uiAdvGreyMask() & wentDown) == wentDown) stayed++; else others++; }
          return;
        }
        downs++;
        wentDown |= m;
        const int before = e.heartsAfter + e.heartsLost > RAID_HEARTS ? RAID_HEARTS : e.heartsAfter + e.heartsLost;
        emuAdvanceMs(hit + 40);
        render();
        if (uiAdvGreyMask() & m) earlyGrey++;   // the bar drains first
        if (uiAdvHeartsDrawn() == before) counted++;
        emuAdvanceMs(380 - 40 + 60);   // into the slump
        render();
        if (uiAdvSinkPx() > 0 && uiAdvSinkPx() < 5) slumping++;
        emuAdvanceMs(150);   // 590 after the blow: slumped, and the heart in the air
        render();
        if ((uiAdvGreyMask() & m) == m) grey++;
        if (uiAdvSinkPx() == 5) slumped++;
        if (uiAdvHeartsFlying() > 0 && uiAdvHeartsDrawn() == before) flew++;
        emuAdvanceMs(500);   // 1090: it has landed and is breaking
        render();
        if (uiAdvHeartsFlying() == 0 && uiAdvHeartsBreaking() > 0 && uiAdvHeartsDrawn() == e.heartsAfter) landed++;
      });
      if (wentDown) gAdv.hearts = RAID_HEARTS;
    }
    printf("      %d seats down, %d revives\n", downs, revives);
    ck(downs >= 3 && revives >= 3, "(premise: seats knocked out, and brought back)");
    ck(earlyGrey == 0 && counted == downs, "as the blow lands the bar drains first, and the header still counts the heart");
    ck(slumping == downs && slumped == downs && grey == downs, "then the row goes grey as the creature slumps");
    ck(flew == downs, "a heart flies from the row to the header");
    ck(landed == downs, "and breaks there, the header's count dropping as it lands");
    ck(others == 0, "nothing else greys a seat or flies a heart, and a seat stays grey until its revive");
    ck(stayed > 0, "(premise: events between a seat going down and its revive)");
    ck(sparkBefore == revives, "the revive sparkles over the grey row");
    ck(back == revives && flash == revives, "and flashes as the creature comes back in colour");
    ck(filling == revives && filled == revives, "its bar fills from empty to the revive share");
  }

  // ---- 2X halves it ---------------------------------------------------------------
  {
    if (!uiAdv2x()) tapRect(R_SPEED, 0);
    int seen = 0, quick = 0;
    for (int turn = 0; turn < 10 && gAdv.phase == ADV_FIGHT && !seen; turn++) {
      brink();
      render();
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        if (!downMask(e) || seen) return;
        seen++;
        emuAdvanceMs(hit + (450 + 500) / 2 + 40);
        render();
        if (uiAdvHeartsBreaking() > 0) quick++;
      });
      gAdv.hearts = RAID_HEARTS;
    }
    ck(seen && quick == seen, "at 2X the heart lands in half the time");
    tapRect(R_SPEED, 0);
  }
  ck(gAdv.phase == ADV_FIGHT && !stuckPlaying, "(premise: still fighting, every turn played out)");
  ck(flushes(), "the fight still flushes");

  // ---- the last heart: it breaks before OUT OF HEARTS -------------------------------
  {
    int broke = 0;
    for (int turn = 0; turn < 10 && gAdv.phase == ADV_FIGHT; turn++) {
      brink();
      gAdv.hearts = 1;
      render();
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        if (!downMask(e) || e.heartsAfter) return;
        emuAdvanceMs(hit + 450 + 500 + 60);
        render();
        if (uiAdvHeartsBreaking() > 0 && uiAdvHeartsDrawn() == 0) broke++;
      });
    }
    ck(gAdv.phase != ADV_FIGHT && broke == 1, "the last heart breaks on screen before the run ends");
  }

  printf("%s\n", bad ? "advteam_test: FAILED" : "advteam_test: all passed");
  return bad ? 1 : 0;
}
