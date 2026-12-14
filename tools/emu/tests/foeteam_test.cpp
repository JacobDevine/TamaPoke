// The battle owns its foe team (android/COMMUNITY_PLAN.md, Phase B, step 1).
// A trainer fight copies its roster into btlFoeTeam once; the lead, every
// replacement, the "X sends out Y" line and "anyone left?" all ask that copy.
// Proved by CHANGING the copy mid-fight and watching the fight follow it: a
// test that only compared the copy with the roster would pass with the fight
// still reading the roster, since the two are equal until something differs.
// And every fight that is not a trainer's must leave no team behind it, or a
// debug or wild fight after a gym fight would inherit the leader's bench.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "dex.h"
#include "fork.h"
#include "battle.h"
#include "trainers.h"
#include "link.h"
#include <string.h>

uint32_t g_seed = 0xF0E7;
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
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, battleOpen, btlOver, btlWon;
extern uint8_t btlMsgCount, btlFoeAt;
extern char btlMsg[12][40];
extern Combatant btlYou, btlFoe;
extern TrainerMon btlFoeTeam[TRAINER_TEAM_MAX];
extern uint8_t btlFoeTeamN, btlFoeIv;
extern const char *btlFoeName;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void startTrainerBattle(uint8_t idx, bool hard);
void startBattle(int16_t dex, uint8_t lvl);
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);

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
static void fakeBackup() {}
static bool said(const char *s) {
  for (uint8_t i = 0; i < btlMsgCount; i++) if (strstr(btlMsg[i], s)) return true;
  return false;
}

// Play until the foe on the field is no longer `dex` or the fight ends. The foe
// is left at 1 HP before each move so the first hit downs it whatever the
// matchup; the player's creature is topped up so it never goes down first.
// Returns whether the line naming the replacement was seen.
static bool downFoe(int16_t dex, const char *sendsOut) {
  bool saw = false;
  for (int turn = 0; turn < 60 && battleOpen && !btlOver && btlFoe.dex == dex; turn++) {
    if (btlMsgCount) {
      if (sendsOut && said(sendsOut)) saw = true;
      tap(233, 900);
      step(40);
      continue;
    }
    if (!btlFoe.fainted()) btlFoe.hp = 1;
    btlYou.hp = btlYou.maxHp;
    int x, y, w, h;
    uiBtlCellRect(0, &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    step(5);
  }
  if (sendsOut && said(sendsOut)) saw = true;
  return saw;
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
  pet.dbgHatchAs(7, false);   // SQUIRTLE
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 90;
  pet.ageMinutes = 29u * MINUTES_PER_LEVEL;
  pet.relearnFromLevel();
  while (pet.hasLearnOffer()) pet.declineLearn();
  step(3);

  const Trainer &brock = TRAINER_SETS[0].list[0];

  // ---- the copy is the roster, and the lead comes from it ---------------------------------
  {
    startTrainerBattle(0, false);
    CHECK(battleOpen, "an easy BROCK fight starts");
    bool same = btlFoeTeamN == brock.count;
    for (uint8_t k = 0; same && k < brock.count; k++)
      same = btlFoeTeam[k].dex == brock.team[k].dex && btlFoeTeam[k].level == brock.team[k].level;
    CHECK(same, "the battle holds BROCK's team, %u creatures", btlFoeTeamN);
    CHECK(btlFoeIv == EASY_IV && !strcmp(btlFoeName, brock.name), "easy IVs, and the name %s", btlFoeName);
    CHECK(btlFoe.dex == brock.team[0].dex && btlFoeAt == 0, "the lead is the team's first (%s)", btlFoe.name);
    battleOpen = false;
    step(3);
  }

  // ---- change the copy: the replacement follows it, not the roster ------------------------
  // MAGIKARP at 9 is in no gym's team anywhere, so if it comes out, the swap read
  // the copy. Put the roster read back in the swap and ONIX comes out instead.
  {
    startTrainerBattle(0, false);
    btlFoeTeam[1].dex = 129;
    btlFoeTeam[1].level = 9;
    const int16_t lead = btlFoe.dex;
    char line[40];
    snprintf(line, sizeof(line), "%s", brock.name);
    const bool saw = downFoe(lead, line);
    CHECK(!btlOver && btlFoe.dex == 129 && btlFoeAt == 1,
          "the second creature out is the battle's own: %s (dex %d, wanted 129)", btlFoe.name, btlFoe.dex);
    CHECK(btlFoe.level == 9, "at the copy's level (%u)", btlFoe.level);
    CHECK(saw, "and the line names the battle's trainer");
    battleOpen = false;
    step(3);
  }

  // ---- shorten the copy: "anyone left?" asks it, so one KO ends the fight ----------------
  // Put the roster's count back in btlResolve and BROCK sends out a second creature.
  {
    startTrainerBattle(0, false);
    btlFoeTeamN = 1;
    downFoe(btlFoe.dex, nullptr);
    for (int i = 0; i < 20 && btlMsgCount && !btlOver; i++) { tap(233, 900); step(40); }
    CHECK(btlOver && btlWon, "a team of one is beaten by one KO (over=%d won=%d foeAt=%u)",
          btlOver, btlWon, btlFoeAt);
    battleOpen = false;
    step(3);
  }

  // ---- a fight with no trainer leaves no team behind -------------------------------------
  {
    startTrainerBattle(0, false);
    CHECK(btlFoeTeamN == brock.count, "a gym fight has a team");
    battleOpen = false;
    step(3);
    startBattle(25, 10);
    CHECK(battleOpen && btlFoeTeamN == 0, "a debug fight after it has none (%u)", btlFoeTeamN);
    downFoe(25, nullptr);
    for (int i = 0; i < 20 && btlMsgCount && !btlOver; i++) { tap(233, 900); step(40); }
    CHECK(btlOver && btlWon, "and one KO ends it, no leader's bench behind it");
    battleOpen = false;
    step(3);
  }

  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
