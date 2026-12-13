// Adventures, B: the boss (FEATURES_PLAN 12h). The boss FILLS its box rather
// than drawing as the smallest creature on screen; the seat it goes for is
// marked from the windup and the screen shakes as the blow lands; its HP bar
// trails a ghost of what it just lost; and a barrier flares when the bar stops
// on it. Driven through the real fight screen, an event at a time.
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

// The panel was flushed by this render: frameReady is set by gfx->flush().
static bool flushes() {
  gfx->frameReady = false;
  render();
  return gfx->frameReady;
}

static bool gEndPlayed = false;   // the last fightOut()'s final turn was played back
// Taps a move until the fight ends, the narration paged through between.
static void fightOut(bool winIt) {
  for (int t = 0; t < 80 && gAdv.phase == ADV_FIGHT; t++) {
    if (winIt) {
      RaidBoss &k = gAdv.battle.boss;
      k.shields = 0; k.barrier = RAID_BARRIERS_MAX; k.mon.hp = 1;
    }
    tapRect(R_MOVE, readyMove());
    for (int p = 0; p < 20 && gAdv.phase == ADV_FIGHT; p++) {   // page the narration
      int x, y, w, h;
      uiAdvRect(R_MOVE, 0, &x, &y, &w, &h);
      const uint16_t turn = gAdv.battle.turn;
      onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
      if (gAdv.battle.turn != turn) break;   // that tap was a move: the narration had closed
    }
  }
  // The fight's last turn plays out over the next screen until tapped through.
  gEndPlayed = gAdv.phase != ADV_FIGHT && uiAdvPlaying();
  for (int p = 0; p < RAID_EVENTS_MAX + 2 && uiAdvPlaying(); p++) tapRect(R_MOVE, readyMove());
}

// A screen that is only being LOOKED AT asks for no sound. The run's screens
// build their creatures by hatching a scratch Pet, and hatch() used to play the
// hatch jingle and the medal fanfare -- six of them a frame on the loan screen,
// queued back to back, which is what the ear heard as piercing "music" that
// followed the player off the screen. Counted against the real sketch's render.
extern int g_emuSfxCount;
static bool silentWhileShown(int frames) {
  const int before = g_emuSfxCount;
  for (int i = 0; i < frames; i++) { emuAdvanceMs(100); render(); }
  return g_emuSfxCount == before;
}


int uiAdvBossPx();
int uiAdvBossBox();
int uiAdvBossTopY();
int uiAdvHeaderBottom();
float uiAdvBossGhost();
float uiAdvBossHpShown();
int uiAdvBossAim();
uint8_t uiFxDrawnTake();   // the move effect last drawn (fork_movefx.h), cleared
int uiAdvQuake();
bool uiAdvBarrierFlash();
const RaidEvent *uiAdvEvent();
#include "noart.h"
void advEvTimingT(const RaidEvent &e, uint32_t *hit, uint32_t *dur);

static uint16_t gBossMax = 0;   // the boss's own maximum; 0 = a tank's
static void heal() {
  RaidBattle &b = gAdv.battle;
  b.boss.mon.maxHp = gBossMax ? gBossMax : 9000;   // a tank, so the fight outlasts the checks
  b.boss.mon.hp = b.boss.mon.maxHp;
  for (uint8_t i = 0; i < RAID_SEATS; i++) b.seat[i].mon.hp = b.seat[i].mon.maxHp;
  gAdv.hearts = RAID_HEARTS;   // and the hearts: a knockout from full HP still happens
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
  forkAdvDiff = RAID_EASY;
  tapRect(R_DIFF, RAID_EASY);
  tapRect(R_START, 0);
  tapRect(R_LOAN, 0);
  tapRect(R_DOOR, 0);
  ck(gAdv.phase == ADV_FIGHT, "a fight to look at");

  // ---- the boss fills its box ------------------------------------------------
  {
    const int box = uiAdvBossBox();
    int n = 0, small = 0, worst = 9999, worstDex = 0, big = 0;
    RaidBoss &k = gAdv.battle.boss;
    const RaidBoss keep = k;
    for (int16_t d = 1; d <= DEX_COUNT; d += 3) {
      if (!speciesHasArt(d)) continue;
      k.mon.dex = d; k.form = 0; k.mon.shiny = false;
      render();
      const int px = uiAdvBossPx();
      n++;
      if (px < worst) { worst = px; worstDex = d; }
      if (px * 10 < box * 7) small++;
      if (px * 10 > box * 13) big++;
    }
    printf("      %d bosses, the smallest %d px (dex %d) in a %d px box\n", n, worst, worstDex, box);
    ck(n > 200 && small * 50 <= n, "a boss fills at least 70% of its box (all but the widest few)");
    ck(big == 0, "and never more than 130% of it");
    k = keep;
    render();
  }

  // ---- the boss's blows, the ghost on its bar ---------------------------------
  const uint16_t bossMax = gAdv.battle.boss.mon.maxHp;
  {
    int highest = 9999;
    bool drew = false;   // a move's effect was drawn during this event
    auto look = [&]() { render(); if (uiAdvBossTopY() < highest) highest = uiAdvBossTopY(); if (uiFxDrawnTake()) drew = true; };
    int fxBoss = 0, fxSeat = 0;
    int aimed = 0, quaked = 0, aimWrong = 0, quakeWrong = 0, ghosts = 0, ghostWrong = 0, follows = 0;
    for (int turn = 0; turn < 40 && gAdv.phase == ADV_FIGHT; turn++) {
      heal();
      gAdv.battle.boss.shields = 0;
      render();
      tapRect(R_MOVE, readyMove());
      for (int ev = 0; ev < RAID_EVENTS_MAX + 2 && uiAdvPlaying(); ev++) {
        const RaidEvent *ep = uiAdvEvent();
        if (!ep) { tapRect(R_MOVE, readyMove()); continue; }
        const RaidEvent e = *ep;
        uint32_t hit, dur;
        advEvTimingT(e, &hit, &dur);
        render();
        const bool bossBlow = e.actor == RAID_BOSS_ACTOR && e.target < RAID_SEATS && !e.endTurn &&
                              e.log.move && !e.log.skipped && !e.log.hurtSelf;
        const bool lands = bossBlow && e.log.damage && !e.log.missed && !e.log.immune;
        if (bossBlow) {
          if (uiAdvBossAim() == e.target) aimed++; else aimWrong++;   // from the windup
          if (uiAdvQuake() != 0) quakeWrong++;                        // not yet
        } else if (uiAdvBossAim() != -1) aimWrong++;
        const bool onBoss = e.actor < RAID_SEATS && e.target == RAID_BOSS_ACTOR && !e.endTurn &&
                            e.log.damage && !e.shielded && !e.log.missed && !e.log.immune && !e.log.hurtSelf;
        uiFxDrawnTake();
        drew = false;
        for (uint32_t ms = 0; ms < hit; ms += 40) { emuAdvanceMs(40); look(); }   // the windup, every frame
        emuAdvanceMs(hit + 60 - (hit + 39) / 40 * 40);
        look();
        if (drew && bossBlow) fxBoss++;
        if (drew && onBoss) fxSeat++;
        if (lands) { if (uiAdvQuake() != 0) quaked++; else quakeWrong++; }
        else if (uiAdvQuake() != 0) quakeWrong++;
        if (onBoss && uiAdvBossHpShown() > 0.5f) {
          emuAdvanceMs(150);
          render();
          const float held = uiAdvBossGhost();
          if (held > uiAdvBossHpShown() + 0.5f) ghosts++; else ghostWrong++;
          emuAdvanceMs(dur - hit - 260);
          if (uiAdvEvent() && uiAdvEvent()->actor == e.actor) {
            render();
            if (uiAdvBossGhost() < held - 0.5f && uiAdvBossGhost() >= uiAdvBossHpShown() - 0.5f) follows++;
          }
        }
        if (uiAdvPlaying()) tapRect(R_MOVE, readyMove());
      }
    }
    printf("      boss blows marked %d, landed with a shake %d; ghosts %d, following %d\n", aimed, quaked, ghosts, follows);
    printf("      the boss reached y=%d; the header ends at %d\n", highest, uiAdvHeaderBottom());
    ck(highest < 9999 && highest >= uiAdvHeaderBottom(), "the boss never rises over the header, in any action");
    ck(aimed >= 5 && aimWrong == 0, "the seat the boss goes for is marked from the windup, and only then");
    ck(quaked >= 3 && quakeWrong == 0, "the screen shakes as a boss blow lands, and at no other time");
    ck(ghosts >= 5 && ghostWrong == 0, "the boss's bar keeps a ghost of what a hit took");
    ck(follows >= 3, "and the ghost then follows the bar down");
    printf("      move effects drawn: %d boss blows, %d seat blows\n", fxBoss, fxSeat);
    ck(fxBoss >= 3 && fxSeat >= 3, "a move's effect is drawn for the boss's blows and for the seats' (fork_movefx.h)");
  }

  // ---- a barrier: the bar stops on it, and it flares --------------------------
  gBossMax = bossMax;
  {
    int flared = 0, early = 0;
    for (int turn = 0; turn < 30 && gAdv.phase == ADV_FIGHT && !flared; turn++) {
      heal();
      RaidBoss &k = gAdv.battle.boss;
      k.shields = 0;
      if (k.barrier >= RAID_BARRIERS_MAX || !k.barrierPct[k.barrier]) k.barrier = 0;
      if (!k.barrierPct[k.barrier]) break;
      k.mon.hp = (uint16_t)(k.mon.maxHp * k.barrierPct[k.barrier] / 100 + 1);
      render();
      tapRect(R_MOVE, readyMove());
      for (int ev = 0; ev < RAID_EVENTS_MAX + 2 && uiAdvPlaying(); ev++) {
        const RaidEvent *ep = uiAdvEvent();
        if (ep && ep->barrier) {
          uint32_t hit, dur;
          advEvTimingT(*ep, &hit, &dur);
          render();
          if (uiAdvBarrierFlash()) early++;
          emuAdvanceMs(hit + 40);
          render();
          if (uiAdvBarrierFlash()) flared++;
        }
        if (uiAdvPlaying()) tapRect(R_MOVE, readyMove());
      }
    }
    ck(flared > 0 && early == 0, "a barrier flares as the bar reaches it, not before");
  }

  ck(flushes(), "the fight still flushes");
  printf("%s\n", bad ? "advboss_test: FAILED" : "advboss_test: all passed");
  return bad ? 1 : 0;
}
