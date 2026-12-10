// Adventures, F: around the fight (FEATURES_PLAN 12l). The door opens on the
// foe, which drops in, lands, grows to its full size, and is announced before
// the moves appear; a catch is a ball thrown, the creature drawn in, a fall,
// three wobbles and a click before the choice; a new stage slides its number
// in and bumps the header; the final fight's header says BOSS. Driven through
// the real screens, frame by frame.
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

uint32_t g_seed = 71;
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

extern int g_emuSfxCount;
uint8_t uiAdvFx();
int uiAdvDoorLeafW();
int uiAdvBossGrow();
int uiAdvBossDrop();
bool uiAdvMovesOn();
bool uiAdvBannerOn();
int uiAdvCatchBeat();
int uiAdvCatchMonBox();
float uiAdvCatchTilt();
int uiAdvCatchSparks();
bool uiAdvCatchButtonsOn();
void uiAdvStageFx(int *oldDy, int *newDy, int *bumped, bool *flash);
bool uiAdvBossBadge();
uint8_t uiAdvDoorGrey();
const char *uiAdvBannerText();
bool uiAdvKeepListOn();
int uiAdvKeepPick();
// The rows the header's boss silhouette paints (INK_K), measured off the frame
// in the header's right end -- where 2X sits in a fight.
static int silRows() {
  int sx, sy, sw, sh;
  uiAdvRect(R_SPEED, 0, &sx, &sy, &sw, &sh);
  const uint16_t *b = gfx->getFramebuffer();
  int top = -1, bot = -1;
  for (int y = sy - 18; y < sy + sh + 14; y++)
    for (int x = sx - 20; x < sx + sw; x++)
      if (b[y * 466 + x] == 0x18C4) { if (top < 0) top = y; bot = y; break; }
  return top < 0 ? 0 : bot - top + 1;
}

static void at(uint32_t ms) { emuAdvanceMs(ms); render(); }

// The boss one blow from the end, and moves until the fight is over and played.
static void winFight() {
  for (int t = 0; t < 40 && gAdv.phase == ADV_FIGHT; t++) {
    RaidBoss &k = gAdv.battle.boss;
    k.shields = 0; k.barrier = RAID_BARRIERS_MAX; k.mon.hp = 1;
    for (int i = 0; i < 30 && uiAdvFx(); i++) at(100);   // let an intro finish
    tapRect(R_MOVE, readyMove());
    for (int p = 0; p < 40 && uiAdvPlaying(); p++) at(400);
  }
  for (int p = 0; p < 40 && uiAdvPlaying(); p++) at(400);
}

// Plays an intro frame by frame from its start; `door` says it opens at one.
static void checkIntro(bool door, const char *where) {
  char m[120];
  render();
  snprintf(m, sizeof(m), "%s: the intro starts", where);
  ck(uiAdvFx() == 1, m);
  int leafA = -1, leafB = -1;
  if (door) {
    at(100); leafA = uiAdvDoorLeafW();
    at(450); leafB = uiAdvDoorLeafW();
    snprintf(m, sizeof(m), "%s: the door picked swings open (%d px, then %d)", where, leafA, leafB);
    ck(leafA > 0 && leafB > 0 && leafB < leafA / 2, m);
    at(250);   // 800: past the door
  } else {
    at(100);
  }
  const bool falling = uiAdvBossDrop() > 0 && uiAdvBossGrow() == 0 && !uiAdvMovesOn() && !uiAdvBannerOn();
  const int drop1 = uiAdvBossDrop();
  at(150);
  snprintf(m, sizeof(m), "%s: it drops in at an ordinary size, no moves yet", where);
  ck(falling && uiAdvBossDrop() < drop1, m);
  at(320);   // landed
  snprintf(m, sizeof(m), "%s: it lands", where);
  ck(uiAdvBossDrop() == 0 && uiAdvBossGrow() == 0, m);
  at(300);   // growing
  const int g1 = uiAdvBossGrow();
  at(150);
  const int g2 = uiAdvBossGrow();
  snprintf(m, sizeof(m), "%s: then grows to its full size (%d%%, %d%%)", where, g1, g2);
  ck(g1 > 0 && g2 > g1 && g2 < 100, m);
  at(350);   // grown: the banner
  snprintf(m, sizeof(m), "%s: it is announced where the moves will be", where);
  ck(uiAdvBossGrow() == -1 && uiAdvBannerOn() && !uiAdvMovesOn(), m);
  for (int i = 0; i < 20 && uiAdvFx(); i++) at(100);
  snprintf(m, sizeof(m), "%s: and then the moves", where);
  ck(!uiAdvFx() && uiAdvMovesOn() && !uiAdvBannerOn(), m);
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
  render();
  ck(gAdv.phase == ADV_DOOR && !uiAdvFx(), "the doors, with nothing playing");
  printf("      the header's silhouette: %d px tall\n", silRows());
  ck(silRows() >= 40, "the boss waits in the header as a silhouette of a size to read");

  // A seat that went down stays down at the doors, as the fight drew it.
  {
    ck(uiAdvDoorGrey() == 0, "nobody is drawn down at the doors while all stand");
    const uint16_t hp = gAdv.seat[1].hp;
    gAdv.seat[1].hp = 0;
    render();
    ck(uiAdvDoorGrey() == 2, "a seat at 0 HP is drawn down at the doors, and only that one");
    gAdv.seat[1].hp = hp;
    render();
  }

  // ---- 19. the intro -----------------------------------------------------------------
  tapRect(R_DOOR, 0);
  checkIntro(true, "stage 1");
  ck(!uiAdvBossBadge(), "a stage before the last has no BOSS badge");

  // a tap during the intro finishes it, and plays no turn
  {
    const uint16_t turn = gAdv.battle.turn;
    gAdv.phase = ADV_DOOR; render();   // see the doors again,
    gAdv.phase = ADV_FIGHT; render();  // and come through one
    at(200);
    tapRect(R_MOVE, readyMove());
    render();
    ck(!uiAdvFx() && uiAdvMovesOn() && gAdv.battle.turn == turn, "a tap finishes the intro and plays no turn");
    tapRect(R_MOVE, readyMove());
    ck(gAdv.battle.turn == turn + 1, "the next tap is a move");
    for (int p = 0; p < 40 && uiAdvPlaying(); p++) at(400);
  }

  // ---- 20. the catch -----------------------------------------------------------------
  {
    winFight();
    ck(gAdv.phase == ADV_CATCH && !uiAdvPlaying(), "(premise: the fight won and played out)");
    const int sfx0 = g_emuSfxCount;
    render();
    ck(uiAdvFx() == 2 && !uiAdvCatchButtonsOn(), "a catch opens on the ball, not the choice");
    int last = -1, order = 1, seen = 0, inBox = 0, boxThrow = 0, tilts = 0, flatFall = 1, sparks = 0;
    int shrinking = 1, prevBox = 999, buttons = 0;
    for (int f = 0; f < 80 && uiAdvFx(); f++) {
      at(40);
      const int b = uiAdvCatchBeat();
      if (b < 0) break;
      if (b < last) order = 0;
      if (b != last) seen |= 1 << b;
      last = b;
      if (b == 0 && uiAdvCatchMonBox() > 100) boxThrow++;
      if (b == 1) { if (uiAdvCatchMonBox() > prevBox) shrinking = 0; prevBox = uiAdvCatchMonBox(); }
      if (b >= 2 && uiAdvCatchMonBox() == 0) inBox++;
      if (b == 2 && uiAdvCatchTilt() != 0) flatFall = 0;
      if (b == 3 && fabsf(uiAdvCatchTilt()) > 0.1f) tilts++;
      if (b == 4 && uiAdvCatchSparks() > 0) sparks++;
      if (uiAdvCatchButtonsOn()) buttons++;
    }
    render();
    printf("      beats seen %02x, %d wobbling frames, %d cues\n", seen, tilts, g_emuSfxCount - sfx0);
    ck(seen == 0x1F && order, "throw, into the ball, the fall, the wobbles, the click, in that order");
    ck(boxThrow > 0 && shrinking && inBox > 0, "the creature is there for the throw, shrinks into the ball, and stays in");
    ck(flatFall && tilts >= 6, "the ball falls level, then wobbles");
    ck(sparks > 0, "it clicks with a burst");
    ck(g_emuSfxCount - sfx0 == 5, "a cue for the ball opening, the landing, two more wobbles and the click");
    ck(buttons == 0 && !uiAdvFx() && uiAdvCatchButtonsOn(), "the choice appears only once it has clicked");

    // a tap on the ball finishes it and chooses nothing
    gAdv.phase = ADV_FIGHT; render();
    gAdv.phase = ADV_CATCH; render();
    emuAdvanceMs(900);
    const uint8_t stage = gAdv.stage;
    tapRect(R_TWO, 0);
    render();
    ck(gAdv.phase == ADV_CATCH && gAdv.stage == stage && uiAdvCatchButtonsOn(),
       "a tap during the catch finishes it and answers nothing");

    // ---- 21. the stage moves on ----------------------------------------------------
    tapRect(R_TWO, 1);   // KEEP MINE
    ck(gAdv.phase == ADV_DOOR && gAdv.stage == stage + 1, "(premise: the next stage)");
    int oldDy, newDy, bumped;
    bool flash;
    at(60);
    uiAdvStageFx(&oldDy, &newDy, &bumped, &flash);
    const int old1 = oldDy, new1 = newDy;
    ck(flash && old1 >= 0 && new1 > 0, "a new stage: the header flashes, the old number is still leaving");
    at(300);   // the first frame is the step's start, so this is 300 ms in
    uiAdvStageFx(&oldDy, &newDy, &bumped, &flash);
    printf("      old %d->%d new %d->%d bumped %d\n", old1, oldDy, new1, newDy, bumped);
    ck(oldDy > old1 && newDy < new1 && bumped > 0, "the old number slides up, the new one in, the hearts bump");
    at(700);
    uiAdvStageFx(&oldDy, &newDy, &bumped, &flash);
    ck(oldDy == -1 && newDy == 0 && !bumped && !flash, "and it settles");
  }

  // ---- 2X halves the intro ---------------------------------------------------------
  {
    tapRect(R_DOOR, 0);
    render();
    tapRect(R_MOVE, readyMove());   // finish it, to reach 2X in the header
    tapRect(R_SPEED, 0);
    gAdv.phase = ADV_DOOR; render();
    gAdv.phase = ADV_FIGHT; render();
    at((700 + 1100) / 2 + 60);
    ck(uiAdvBannerOn(), "at 2X the foe is announced in half the time");
    tapRect(R_MOVE, readyMove());
    tapRect(R_SPEED, 0);
    winFight();
    for (int i = 0; i < 80 && uiAdvFx(); i++) at(100);
    tapRect(R_TWO, 1);
  }

  // ---- the final stage: no doors, and a badge -----------------------------------------
  {
    for (int st = 0; st < ADV_STAGES && !(gAdv.phase == ADV_FIGHT && gAdv.battle.boss.final); st++) {
      render();
      if (gAdv.phase == ADV_DOOR) { tapRect(R_DOOR, 0); render(); }
      if (gAdv.phase == ADV_FIGHT && gAdv.battle.boss.final) break;
      winFight();
      for (int i = 0; i < 80 && uiAdvFx(); i++) at(100);
      if (gAdv.stage == ADV_STAGES - 2) {   // the catch before the boss: watch what follows
        tapRect(R_TWO, 1);
        break;
      }
      tapRect(R_TWO, 1);
    }
    ck(gAdv.phase == ADV_FIGHT && gAdv.battle.boss.final, "(premise: the boss fight)");
    // A boss in a form is announced by the name its row shows: the S24 said
    // "A wild MEDICHAM appeared!" over MEDICHAM MEGA.
    RaidBoss &k = gAdv.battle.boss;
    const uint8_t form0 = k.form;
    k.form = 1;
    ck(forkForm(1) != nullptr, "(premise: form 1 exists)");
    checkIntro(false, "the boss");
    ck(uiAdvBossBadge(), "the final fight's header says BOSS");
    {
      // checkIntro saw the banner; replay to read it at its moment
      gAdv.phase = ADV_CATCH; render();
      gAdv.phase = ADV_FIGHT; render();
      for (int i = 0; i < 30 && !uiAdvBannerOn(); i++) at(100);
      const char *t = uiAdvBannerText();
      printf("      banner: \"%s\"\n", t);
      ck(uiAdvBannerOn() && strstr(t, k.mon.name) && strstr(t, forkForm(1)->label),
         "the banner names the boss with its form, as its row does");
      for (int i = 0; i < 30 && uiAdvFx(); i++) at(100);
    }
    k.form = form0;
  }

  // ---- the final boss is caught too, before KEEP ONE ---------------------------------
  {
    winFight();
    ck(gAdv.phase == ADV_KEEP && gAdv.won && !uiAdvPlaying(), "(premise: the boss beaten and played out)");
    const int sfx0 = g_emuSfxCount;
    render();
    ck(uiAdvFx() == 2 && !uiAdvKeepListOn(), "a beaten boss opens on the ball, not the list");
    int seen = 0, listed = 0;
    for (int f = 0; f < 80 && uiAdvFx(); f++) {
      at(40);
      const int b = uiAdvCatchBeat();
      if (b < 0) break;   // it has ended: this frame is the list
      seen |= 1 << b;
      if (uiAdvKeepListOn()) listed++;
    }
    render();
    printf("      boss catch: beats %02x, %d cues\n", seen, g_emuSfxCount - sfx0);
    ck(seen == 0x1F && g_emuSfxCount - sfx0 == 5, "the boss gets the whole catch, cues and all");
    ck(listed == 0 && !uiAdvFx() && uiAdvKeepListOn(), "KEEP ONE appears only once it has clicked");

    // a tap during it finishes it and picks nothing
    gAdv.phase = ADV_FIGHT; render();
    gAdv.phase = ADV_KEEP; render();
    emuAdvanceMs(900);
    tapRect(R_KEEP, 0);
    render();
    ck(uiAdvKeepPick() < 0 && gAdv.phase == ADV_KEEP && uiAdvKeepListOn(),
       "a tap during the boss's catch finishes it and picks nothing");

    // a run that ENDED without a win has nothing to catch
    gAdv.won = false;
    gAdv.phase = ADV_FIGHT; render();
    gAdv.phase = ADV_KEEP; render();
    ck(uiAdvFx() == 0 && uiAdvKeepListOn(), "a lost or abandoned run goes straight to the list");
    gAdv.won = true;
  }
  ck(flushes(), "the fight still flushes");

  printf("%s\n", bad ? "advround_test: FAILED" : "advround_test: all passed");
  return bad ? 1 : 0;
}
