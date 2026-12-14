// The Battle Tower and gym rematches on screen (android/COMMUNITY_PLAN.md,
// Phase B, step 2), driven through the real sketch at 466x1010 by taps.
// Ported from vunguyen2712/TamaPoke's tower_ui_test and rematch_ui_test (MIT).
//
//   THE TOWER: its button on the gym chooser, locked until a champion falls
//   (Johto's, so "Kanto" is not what unlocks it), START opening the picker at
//   three, both sides at exactly 50 with nothing stored touched, the team
//   fought being the team shown, each replacement the next of it, a win, the
//   7th win's reward through the real flow, RUN and a loss each ending the
//   run, Back to the chooser, and a gym win leaving the streak alone.
//
//   REMATCHES: the pill's third mode only after the EASY champion, the rows
//   sequential, the fight holding the rematch team at its raised levels, the
//   win screen, and the win recorded in the rematch mask and NOT as a badge.
//   The save holds the champion's badge ALONE, so putting the old guard
//   (btlTrainer >= 0) back awards Brock's badge here and fails.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "dex.h"
#include "fork.h"
#include "fork_tower.h"
#include "fork_held.h"
#include "battle.h"
#include "trainers.h"
#include "inventory.h"
#include "moves.h"
#include "link.h"
#include <string.h>

uint32_t g_seed = 0x70E2;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
void loop();
void render();
extern Pet pet;
extern Party party;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, battleOpen, btlOver, btlWon, pickOpen, gymOpen, gymPick, gymHard;
extern bool gymTower, gymRematch, pickRematch;
extern uint8_t btlMsgCount, btlFoeAt, btlSquadN, pickTrainer, gymRegion, gymPage, btlKind, btlRegion;
extern int8_t btlTrainer;
extern uint64_t btlWinUntil;
extern bool btlHard;
extern char btlMsg[12][40];
extern Combatant btlYou, btlFoe;
extern Combatant btlSquad[TRAINER_TEAM_MAX + 1];
extern TrainerMon btlFoeTeam[TRAINER_TEAM_MAX];
extern uint8_t btlFoeTeamN;
extern uint16_t squadMask;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void uiTileGo(int i);
int uiTileNamed(const char *n);
void rpickLanRect(int *x, int *y, int *w, int *h);
void rpickTowerRect(int *x, int *y, int *w, int *h);
void uiTowerStartRect(int *x, int *y, int *w, int *h);
uint8_t uiTowerShownTeam(TrainerMon *out);
void uiPickButtonRect(bool go, int *x, int *y, int *w, int *h);
void uiGymDifRect(int *x, int *y, int *w, int *h);
void gymRowRect(int i, int *x, int *y, int *w, int *h);
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
uint8_t squadCap(uint8_t idx, bool hard);
uint8_t pickChosen();
bool gymRematchOn();
void uiBackKey();
bool uiBackArrowOn();
void startTrainerBattle(uint8_t idx, bool hard);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void tap(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3);
  g_touchDown = false; emuFireInterrupt(); step(3);
}
static void tapRect(void (*f)(int *, int *, int *, int *)) {
  int x, y, w, h;
  f(&x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
}
static void fakeBackup() {}
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }
static bool flushes() { gfx->frameReady = false; render(); return gfx->frameReady; }
static void tapGo() { int x, y, w, h; uiPickButtonRect(true, &x, &y, &w, &h); tap(x + w / 2, y + h / 2); }
static void tapPickBack() { int x, y, w, h; uiPickButtonRect(false, &x, &y, &w, &h); tap(x + w / 2, y + h / 2); }
static void tapPill() { int x, y, w, h; uiGymDifRect(&x, &y, &w, &h); tap(x + w / 2, y + h / 2); }
static void tapRow(int i) { int x, y, w, h; gymRowRect(i, &x, &y, &w, &h); tap(x + w / 2, y + h / 2); }
static void tapCell(int i) { int x, y, w, h; uiBtlCellRect(i, &x, &y, &w, &h); tap(x + w / 2, y + h / 2); }

// FIGHT, then the first move.
static void attack() { tapCell(0); step(2); tapCell(0); step(5); }

// Plays to a win, steering only HP: any hit downs the foe, nothing downs us.
// Returns whether every foe that came out was the next of `want`, in order.
static bool fightToWin(const TrainerMon *want, uint8_t n) {
  bool ok = !n || btlFoe.dex == (int16_t)want[0].dex;
  int16_t seen = btlFoe.dex;
  int idx = 0;
  for (int turn = 0; battleOpen && turn < 400; turn++) {
    if (btlFoe.dex != seen) {
      seen = btlFoe.dex;
      idx++;
      if (idx >= n || btlFoe.dex != (int16_t)want[idx].dex) ok = false;
    }
    if (btlWinUntil) break;            // leave the win screen up for a look
    if (btlMsgCount) { tap(233, 900); step(40); continue; }
    btlFoe.hp = 1;
    btlYou.hp = btlYou.maxHp;
    attack();
  }
  if (n && idx != n - 1) ok = false;
  return ok;
}
// Plays to a loss: our side at 1 HP with only a status move, the foe topped up.
static void fightToLose() {
  uint8_t st = 0;
  for (uint8_t m = 1; m < MOVE_COUNT && !st; m++) if (MOVE_TBL[m].cat == MC_STATUS) st = m;
  for (int i = 0; i < btlSquadN; i++) {
    btlSquad[i].hp = 1;
    for (int k = 0; k < MOVE_SLOTS; k++) btlSquad[i].moves[k] = k ? 0 : st;
  }
  for (int turn = 0; battleOpen && turn < 600; turn++) {
    if (btlWinUntil) { tap(233, 900); continue; }
    if (btlMsgCount) { tap(233, 900); step(40); continue; }
    btlYou.hp = 1;
    for (int k = 0; k < MOVE_SLOTS; k++) btlYou.moves[k] = k ? 0 : st;
    btlFoe.hp = btlFoe.maxHp;
    attack();
  }
}
// Through the messages to the end of a fight already decided.
static void closeFight() {
  for (int i = 0; battleOpen && i < 60; i++) { tap(233, 900); step(40); }
}
static void openChooser() {
  uiTileGo(uiTileNamed("gym"));
  step(3);
}
static void openLadder(uint8_t region) {
  openChooser();
  gymRegion = region;
  gymPage = 0;
  gymPick = false;
  step(3);
}

int main() {
  forkSetFeatures(true);
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  setup();
  emuSetClockPaused(true);
  step(3);
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  pet.dbgHatchAs(9, false);   // BLASTOISE
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 90;
  pet.ageMinutes = 99u * MINUTES_PER_LEVEL;   // L100, so the cap down to 50 shows
  pet.relearnFromLevel();
  while (pet.hasLearnOffer()) pet.declineLearn();
  // banked: one well under 50 and one well over, so raising AND capping both show
  {
    const int16_t dx[2] = { 6, 3 };
    const uint8_t lv[2] = { 20, 90 };
    for (int i = 0; i < 2; i++) {
      PartyMon m;
      m.dex = dx[i];
      m.level = lv[i];
      m.ivAtk = m.ivDef = m.ivSpe = m.ivHp = 20;
      m.moves[0] = 1;
      party.replaceAt(i, m);
    }
  }
  pet.badges = pet.badgesHard = 0;
  for (int r = 0; r < GYM_REGIONS - 1; r++) pet.badgesX[r] = pet.badgesHardX[r] = 0;
  towerClear();
  towerSave();
  step(3);

  // ================================ THE TOWER ================================
  openChooser();
  CHECK(!strcmp(scr(), "gympick"), "the GYMS stop opens on its chooser (%s)", scr());
  {
    int lx, ly, lw, lh, tx, ty, tw, th;
    rpickLanRect(&lx, &ly, &lw, &lh);
    rpickTowerRect(&tx, &ty, &tw, &th);
    CHECK(ty == ly && th == lh && tx >= lx + lw && tx + tw <= 466 - 6,
          "THE TOWER sits beside LAN BATTLE, not over it (lan %d+%d, tower %d+%d)", lx, lw, tx, tw);
    CHECK(tw >= 150 && th >= 64, "and is a finger's size (%dx%d)", tw, th);
  }
  CHECK(!towerUnlocked(pet), "a fresh save: the Tower is locked");
  tapRect(rpickTowerRect);
  CHECK(!strcmp(scr(), "tower") && flushes(), "the locked button still opens the Tower, to say why (%s)", scr());
  tapRect(uiTowerStartRect);
  CHECK(!pickOpen, "but there is no START to press");
  CHECK(uiBackArrowOn(), "the Tower has the back arrow");
  uiBackKey();
  step(3);
  CHECK(!strcmp(scr(), "gympick"), "and Back returns to the chooser (%s)", scr());

  pet.winBadge(1, TRAINER_COUNT - 2, false);
  CHECK(!towerUnlocked(pet), "the last Elite 4 member is not enough");
  pet.winBadge(1, TRAINER_COUNT - 1, false);   // JOHTO's champion
  CHECK(towerUnlocked(pet), "a champion -- Johto's, not Kanto's -- unlocks it");
  tapRect(rpickTowerRect);
  CHECK(!strcmp(scr(), "tower") && flushes(), "the open Tower flushes its frame");

  // ---- START: the picker, three at level 50
  TrainerMon shown[TOWER_TEAM];
  const uint8_t shownN = uiTowerShownTeam(shown);
  CHECK(shownN == TOWER_TEAM, "the screen shows floor 1's three");
  const uint32_t age0 = pet.ageMinutes;
  const PartyMon p0 = party.slots[0], p1 = party.slots[1];
  tapRect(uiTowerStartRect);
  CHECK(pickOpen && pickTrainer == 0xFE && !pickRematch, "START opens the picker for the Tower");
  CHECK(squadCap(0xFE, false) == TOWER_TEAM && pickChosen() == TOWER_TEAM, "it asks for exactly three (%u)", pickChosen());
  CHECK(flushes() && !strcmp(scr(), "pick"), "the Tower's picker flushes");
  tapPickBack();
  CHECK(!pickOpen && !strcmp(scr(), "tower"), "the picker's BACK returns to the Tower (%s)", scr());
  tapRect(uiTowerStartRect);
  tapGo();
  CHECK(battleOpen && btlKind == 3 && btlTrainer == -1, "FIGHT starts a Tower floor (kind %u)", btlKind);
  bool all50 = btlSquadN == TOWER_TEAM;
  for (int i = 0; i < btlSquadN; i++) all50 &= btlSquad[i].level == TOWER_LEVEL;
  CHECK(all50, "ours fight at exactly 50: the L100 pet and the L90 capped, the L20 raised");
  bool foe50 = btlFoeTeamN == TOWER_TEAM, same = btlFoeTeamN == shownN;
  for (int i = 0; i < btlFoeTeamN && i < shownN; i++) {
    foe50 &= btlFoeTeam[i].level == TOWER_LEVEL;
    same &= btlFoeTeam[i].dex == shown[i].dex;
  }
  CHECK(foe50 && btlFoe.level == TOWER_LEVEL, "the foe's three are level 50 too");
  CHECK(same && btlFoe.dex == (int16_t)shown[0].dex, "the team fought is the team the screen showed");
  CHECK(!btlHard, "floor 1 has the easy AI");
  CHECK(pet.ageMinutes == age0 && party.slots[0].level == p0.level && party.slots[1].level == p1.level,
        "and nothing stored was touched to do it");

  // ---- a win
  CHECK(fightToWin(shown, shownN), "each replacement came from the battle's team, in order");
  closeFight();
  CHECK(btlWon && !battleOpen && !btlWinUntil, "the floor is won and the fight closes with no win screen");
  CHECK(towerStreak() == 1 && towerBest() == 1, "streak 1, best 1");
  CHECK(!strcmp(scr(), "tower"), "and the Tower is back (%s)", scr());
  CHECK(!pet.hasBadge(1, 0, false) && !pet.hasBadge(0, 0, false), "a floor never touches a badge");
  towerBegin();
  CHECK(towerStreak() == 1 && towerRunActive(), "the streak is on flash");

  // ---- the 7th win pays, through the real flow
  for (int i = 0; i < 5; i++) towerWin(nullptr);   // streak 6: floor 7 is next
  const uint8_t ub = bag.count(IT_ULTRABALL), sit = heldOwned(HELD_SITRUS);
  tapRect(uiTowerStartRect);
  tapGo();
  CHECK(battleOpen && btlHard, "floor 7 has the smart AI");
  fightToWin(nullptr, 0);
  closeFight();
  CHECK(towerStreak() == 7 && bag.count(IT_ULTRABALL) == ub + 3 && heldOwned(HELD_SITRUS) == sit + 2,
        "clearing floor 7 gives the reward (balls %u -> %u)", ub, bag.count(IT_ULTRABALL));
  CHECK(flushes() && !strcmp(scr(), "tower"), "the Tower shows it and flushes");

  // ---- RUN ends the run
  tapRect(uiTowerStartRect);
  tapGo();
  CHECK(battleOpen, "floor 8 starts");
  tapCell(3);   // RUN
  step(3);
  CHECK(!battleOpen && towerStreak() == 0 && towerBest() == 7, "RUN ends the run; best 7 kept");
  CHECK(!strcmp(scr(), "tower"), "and the Tower is back");

  // ---- a real loss ends it too
  tapRect(uiTowerStartRect);
  tapGo();
  fightToWin(nullptr, 0);
  closeFight();
  CHECK(towerStreak() == 1, "a new run: 1");
  tapRect(uiTowerStartRect);
  tapGo();
  fightToLose();
  CHECK(!battleOpen && !btlWon, "the second floor is lost");
  CHECK(towerStreak() == 0 && towerBest() == 7, "a loss resets the streak and keeps the best");
  towerBegin();
  CHECK(towerStreak() == 0 && towerBest() == 7, "both on flash");

  // ---- a gym win never touches the run
  towerWin(nullptr);
  const uint16_t s = towerStreak();
  gymTower = false;
  openLadder(0);
  startTrainerBattle(0, false);
  fightToWin(nullptr, 0);
  if (btlWinUntil) tap(233, 900);
  closeFight();
  CHECK(towerStreak() == s && pet.hasBadge(0, 0, false), "a gym win gives Brock's badge and leaves the streak alone");

  // ================================ REMATCHES ================================
  // A save with KANTO's easy champion ALONE: a badge leak shows as Brock's.
  pet.badges = pet.badgesHard = 0;
  for (int r = 0; r < GYM_REGIONS - 1; r++) pet.badgesX[r] = pet.badgesHardX[r] = 0;
  openLadder(0);
  gymHard = false;
  gymRematch = false;
  tapPill();
  CHECK(gymHard && !gymRematchOn(), "pill: EASY -> HARD");
  tapPill();
  CHECK(!gymHard && !gymRematchOn(), "and HARD -> EASY while the champion stands: no REMATCH");
  pet.winBadge(0, TRAINER_COUNT - 1, true);
  tapPill();
  tapPill();
  CHECK(!gymRematchOn(), "a HARD champion win does not open the rematches");
  pet.badgesHard = 0;
  pet.badges = (uint16_t)(1u << (TRAINER_COUNT - 1));
  const uint16_t badges0 = pet.badges;
  CHECK(rematchUnlocked(pet, 0) && !rematchUnlocked(pet, 1), "Kanto's easy champion opens Kanto's rematches only");
  gymHard = false;
  gymRematch = false;
  tapPill();
  tapPill();
  CHECK(gymRematchOn() && !gymHard, "pill: EASY -> HARD -> REMATCH");
  CHECK(!strcmp(scr(), "gym") && flushes(), "the rematch ladder flushes");

  tapRow(1);
  CHECK(!pickOpen, "the second rematch is locked until the first is won");
  tapRow(0);
  CHECK(pickOpen && pickRematch && pickTrainer == 0, "the first opens the picker as a REMATCH");
  CHECK(squadCap(0, false) == TRAINER_TEAM_MAX && flushes(), "six may come, and the picker flushes");
  TrainerMon want[TRAINER_TEAM_MAX];
  const uint8_t wn = rematchTeam(0, 0, want);
  uint8_t top = 0;
  for (int k = 0; k < wn; k++) if (want[k].level > top) top = want[k].level;
  const Trainer &brock = TRAINER_SETS[0].list[0];
  CHECK(wn == TRAINER_TEAM_MAX && top > 14, "Brock returns with six, at up to Lv.%u", top);

  const uint8_t oran = heldOwned(HELD_ORAN), ultra = bag.count(IT_ULTRABALL);
  tapGo();
  CHECK(battleOpen && btlKind == 2 && btlTrainer == 0 && btlRegion == 0, "FIGHT starts a REMATCH (kind %u)", btlKind);
  bool sameTeam = btlFoeTeamN == wn;
  for (int k = 0; k < btlFoeTeamN && k < wn; k++)
    sameTeam &= btlFoeTeam[k].dex == want[k].dex && btlFoeTeam[k].level == want[k].level;
  CHECK(sameTeam, "the battle holds the rematch team, not the roster");
  CHECK(btlFoe.level == rematchLevel(brock.team[0].level), "the lead at its raised level (%u)", btlFoe.level);
  CHECK(btlYou.level == top, "your level is capped to the rematch's best (%u)", btlYou.level);
  CHECK(!btlHard, "rematches use the easy AI (the levels are the difficulty)");
  CHECK(fightToWin(want, wn), "all six came out, each the battle team's next");
  CHECK(btlWon && btlWinUntil && !strcmp(scr(), "win") && flushes(), "won, and the win screen is up and flushes");
  tap(233, 900);
  closeFight();
  CHECK(!battleOpen, "a tap leaves it");
  CHECK(rematchWon(0, 0) && rematchMask(0) == 1, "the win is in the rematch mask");
  CHECK(pet.badges == badges0 && !pet.hasBadge(0, 0, false),
        "and NOT Brock's badge (the champion-only save makes this able to fail)");
  CHECK(heldOwned(HELD_ORAN) == oran + 1 && bag.count(IT_ULTRABALL) == ultra + 2,
        "the reward: an ORAN BERRY and, the first time, 2 ULTRA BALLs");
  towerBegin();
  CHECK(rematchWon(0, 0), "the rematch survives a reload");

  openLadder(0);
  CHECK(gymRematchOn(), "rematch mode is still selected");
  tapRow(1);
  CHECK(pickOpen && pickRematch && pickTrainer == 1, "winning the first opened the second");
  tapPickBack();

  // the ordinary ladder still behaves exactly as before
  openLadder(0);
  tapPill();
  CHECK(!gymRematchOn() && !gymHard, "pill: REMATCH -> EASY");
  tapRow(0);
  CHECK(pickOpen && !pickRematch, "Brock on EASY opens a normal fight");
  tapGo();
  CHECK(battleOpen && btlKind == 1, "a gym battle, BK_GYM");
  CHECK(fightToWin(brock.team, brock.count), "the regular Brock sends his own roster");
  if (btlWinUntil) tap(233, 900);
  closeFight();
  CHECK(pet.hasBadge(0, 0, false) && rematchMask(0) == 1, "his badge the regular way, the rematch mask untouched");

  // a region whose champion stands is not in rematch mode
  openLadder(0);
  gymHard = false;
  gymRematch = true;
  CHECK(gymRematchOn(), "(rematch mode in Kanto)");
  gymRegion = 2;
  CHECK(!gymRematchOn(), "Hoenn, champion unbeaten: the ordinary ladder");

  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
