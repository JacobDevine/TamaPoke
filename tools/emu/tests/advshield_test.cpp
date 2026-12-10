// Adventures, C: shields and the stagger (FEATURES_PLAN 12i). A bubble round
// the boss while a shield stands, a blow on it that does not make the boss
// flinch, diamonds that keep their slots and shatter, pop in at a barrier, and
// the stagger: the bubble bursts, the boss reels, its defences are marked down.
// Driven through the real fight screen, an event at a time.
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



int uiAdvBubbleR();
int uiAdvShards();
void uiAdvSlots(int *full, int *hollow);
bool uiAdvStars();
bool uiAdvDefDown();
bool uiAdvBubbleHit();
int uiAdvStaggerSink();
bool uiAdvBossFlinch();
int uiAdvBossBox();
const RaidEvent *uiAdvEvent();
void advEvTimingT(const RaidEvent &e, uint32_t *hit, uint32_t *dur);

static void heal() {
  RaidBattle &b = gAdv.battle;
  b.boss.mon.hp = b.boss.mon.maxHp;
  for (uint8_t i = 0; i < RAID_SEATS; i++) b.seat[i].mon.hp = b.seat[i].mon.maxHp;
  gAdv.hearts = RAID_HEARTS;   // so the fight outlasts the checks
}

// Pixels of the bubble's own colour on the boss's part of the screen.
static int bubblePixels() {
  const uint16_t *fb = gfx->buffer();
  int n = 0;
  for (int y = gInsetTop + 84; y < gInsetTop + 84 + 220 && y < H; y++)
    for (int x = 0; x < 466; x++) n += fb[y * 466 + x] == 0x5DDF;
  return n;
}

// Plays the turn the move tap started, calling `at(e, hit, dur)` once at the
// start of each event with a visible effect; it may advance the clock itself,
// and the event is then tapped through.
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
    render();   // ticks the playback: time the callback let pass may have ended it,
                // and a tap then would be the next turn's move
    if (uiAdvPlaying()) tapRect(R_MOVE, readyMove());
  }
  for (int p = 0; p < RAID_EVENTS_MAX + 2 && uiAdvPlaying(); p++) { emuAdvanceMs(50); render(); if (uiAdvPlaying()) tapRect(R_MOVE, readyMove()); }
  stuckPlaying |= uiAdvPlaying();
}

static bool bossHitBySeat(const RaidEvent &e) {
  return e.actor < RAID_SEATS && e.target == RAID_BOSS_ACTOR && !e.endTurn && !e.log.hurtSelf;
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
  RaidBoss &k = gAdv.battle.boss;
  ck(k.shieldsMax >= 2, "(premise: normal raises at least two shields)");
  k.mon.maxHp = 9000;   // a tank, so the fight outlasts the checks
  int full, hollow;

  // ---- standing: a bubble, and a diamond per shield -----------------------------
  {
    heal();
    k.shields = k.shieldsMax;
    render();
    uiAdvSlots(&full, &hollow);
    const int px = bubblePixels();
    ck(uiAdvBubbleR() > uiAdvBossBox() / 2 && px > 200, "while shields stand, a bubble sits round the boss");
    ck(full == k.shieldsMax && hollow == 0, "and a diamond per shield");
    k.shields = 1;
    render();
    uiAdvSlots(&full, &hollow);
    ck(full == 1 && hollow == k.shieldsMax - 1, "a broken shield keeps its slot, as an outline");
    k.shields = 0;
    k.barrier = 0;
    for (int8_t &st : k.mon.stage) st = 0;
    render();
    uiAdvSlots(&full, &hollow);
    ck(uiAdvBubbleR() == 0 && bubblePixels() == 0 && full + hollow == 0, "with none standing, no bubble and no row");
    ck(!uiAdvDefDown(), "and no stagger mark on a boss that was never staggered");
  }

  // ---- a blow on a shield ---------------------------------------------------------
  {
    int onShield = 0, flinched = 0, noFlash = 0, shards = 0, shardWrong = 0, early = 0, gone = 0;
    int plain = 0, plainFlinch = 0;
    for (int turn = 0; turn < 30 && gAdv.phase == ADV_FIGHT; turn++) {
      heal();
      const bool shielded = turn % 3 != 2;   // and every third turn none, for the companion check
      k.shields = shielded ? k.shieldsMax : 0;
      k.barrier = RAID_BARRIERS_MAX;          // no barrier to cross in the unshielded turns
      render();
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        render();
        if (uiAdvShards()) early++;
        emuAdvanceMs(hit + 40);
        render();
        if (bossHitBySeat(e) && e.shielded && !e.staggered) {
          onShield++;
          if (uiAdvBossFlinch()) flinched++;
          if (!uiAdvBubbleHit()) noFlash++;
          if (uiAdvShards() == e.shieldsBroken * 5) shards++; else shardWrong++;
          emuAdvanceMs(650);
          render();
          if (uiAdvShards() == 0) gone++;
        } else if (bossHitBySeat(e) && !e.shielded && e.log.damage && !e.log.missed && !e.log.immune) {
          plain++;
          if (uiAdvBossFlinch()) plainFlinch++;
        } else if (!e.staggered && uiAdvShards()) shardWrong++;
      });
    }
    printf("      %d blows on a shield, %d on the boss itself\n", onShield, plain);
    ck(onShield >= 5 && flinched == 0, "a blow on a shield does not make the boss flinch");
    ck(plain >= 3 && plainFlinch == plain, "(companion: a blow that hurts it does)");
    ck(noFlash == 0, "the bubble flashes where the blow lands");
    ck(shards == onShield && shardWrong == 0, "each broken diamond shatters, and nothing else does");
    ck(early == 0 && gone == onShield, "the shards fly from the hit, and are gone after");
  }

  // ---- the last one: the stagger --------------------------------------------------
  {
    int staggers = 0, stars = 0, sank = 0, burst = 0, before = 0, marked = 0, after = 0, others = 0;
    for (int turn = 0; turn < 30 && gAdv.phase == ADV_FIGHT && staggers < 4; turn++) {
      heal();
      k.shields = 1;
      k.barrier = 1;
      for (int8_t &st : k.mon.stage) st = 0;
      render();
      bool stag = false;
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        render();
        if (uiAdvStars() || uiAdvStaggerSink()) before++;
        emuAdvanceMs(hit + 40);
        render();
        if (!e.staggered) { if (uiAdvStars()) others++; return; }
        stag = true;
        staggers++;
        if (uiAdvBubbleR() > uiAdvBossBox() / 2 + 8 && bubblePixels() == 0) burst++;   // bursting, past it
        if (uiAdvStars()) stars++;
        emuAdvanceMs(260);
        render();
        if (uiAdvStaggerSink() > 4) sank++;
        emuAdvanceMs(500);
        render();
        if (uiAdvDefDown()) marked++;   // the mark is up while the turn still plays
      });
      if (stag) { render(); if (uiAdvDefDown() && !k.shields) after++; }
    }
    printf("      %d staggers\n", staggers);
    ck(staggers >= 2, "(premise: blows that break the last shield)");
    ck(burst == staggers, "breaking the last shield bursts the bubble");
    ck(stars == staggers && sank == staggers, "and the boss reels, stars circling its head");
    ck(before == 0 && others == 0, "not before the blow, and not for a shield that was not the last");
    ck(marked == staggers && after == staggers, "its defences are marked down, from the stagger on");
    k.shields = k.shieldsMax;
    render();
    ck(!uiAdvDefDown(), "the mark gives way to the next barrier's shields");
  }

  // ---- a barrier: the bubble grows and the diamonds pop in ------------------------
  {
    int raised = 0, grew = 0, popped = 0, allIn = 0;
    for (int turn = 0; turn < 30 && gAdv.phase == ADV_FIGHT && raised < 2; turn++) {
      heal();
      k.shields = 0;
      k.barrier = 0;
      k.mon.hp = (uint16_t)(k.mon.maxHp * k.barrierPct[0] / 100 + 1);
      render();
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        if (!e.barrier) return;
        raised++;
        emuAdvanceMs(hit + 60);
        render();
        uiAdvSlots(&full, &hollow);
        if (uiAdvBubbleR() > 0 && uiAdvBubbleR() < uiAdvBossBox() / 2) grew++;
        if (full < k.shieldsMax && full + hollow == k.shieldsMax) popped++;
        emuAdvanceMs(k.shieldsMax * 110 + 200);
        render();
        uiAdvSlots(&full, &hollow);
        if (full == k.shieldsMax && hollow == 0) allIn++;
      });
    }
    ck(raised >= 1, "(premise: a barrier reached)");
    ck(grew == raised, "at a barrier the bubble grows round the boss");
    ck(popped == raised && allIn == raised, "and the diamonds pop in one after another");
  }

  // ---- 2X halves it ----------------------------------------------------------------
  {
    k.mon.maxHp = 9000;
    if (!uiAdv2x()) tapRect(R_SPEED, 0);
    ck(uiAdv2x(), "(premise: 2X on)");
    int seen = 0, quick = 0;
    for (int turn = 0; turn < 10 && gAdv.phase == ADV_FIGHT && !seen; turn++) {
      heal();
      k.shields = k.shieldsMax;
      render();
      playTurn([&](const RaidEvent &e, uint32_t hit, uint32_t dur) {
        if (!(bossHitBySeat(e) && e.shielded) || seen) return;
        seen++;
        emuAdvanceMs(hit + 20);
        render();
        const bool on = uiAdvShards() > 0;
        emuAdvanceMs(320);
        render();
        if (on && uiAdvShards() == 0) quick++;
      });
    }
    ck(seen && quick == seen, "at 2X the shards fly in half the time");
    tapRect(R_SPEED, 0);
  }

  ck(gAdv.phase == ADV_FIGHT && !stuckPlaying, "(premise: still fighting at the end, every turn played out)");
  ck(flushes(), "the fight still flushes");
  printf("%s\n", bad ? "advshield_test: FAILED" : "advshield_test: all passed");
  return bad ? 1 : 0;
}
