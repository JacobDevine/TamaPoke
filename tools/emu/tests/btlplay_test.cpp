// The gym fight, played back (android/README.md § "The fight, played back").
// A turn resolves in one call; on the phone it is then SHOWN an event at a
// time: nothing lands before its hit, the second action waits for the first,
// it moves on without a tap, a tap finishes the event on screen, a knocked-out
// creature sinks before its replacement steps in, a gym win plays its winning
// turn before the badge, and the last line of a lost fight waits for a tap.
// Driven through the real sketch at the phone's canvas with the clock paused.
// The board's tap-a-line queue is checked to be untouched at the end.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "battle.h"
#include "fork.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 0xBA771E;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
void render();
void battleTap(int16_t x, int16_t y);
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
void startBattle(int16_t dex, uint8_t lvl);
void startTrainerBattle(uint8_t idx, bool hard);
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void rtcSetEpoch(uint32_t e);
uint16_t btlShowHpOf(uint8_t who);
uint8_t uiBtlEvLines();
bool uiBtlEvHolds();
int uiBtlQuake();
bool uiBtlMonDrawn(uint8_t who);
int uiBtlEvActor();
uint32_t uiBtlEvHitMs();
int uiTextAtMeasured(int x, int y, int ts, const char *t);
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, battleOpen, btlOver;
extern uint16_t gRegionArt;
extern uint8_t gymRegion, btlMsgCount, btlFoeAt, btlSquadN;
extern char btlMsg[12][40];
extern int8_t btlSwapWho;
extern uint64_t btlWinUntil;
extern Combatant btlYou, btlFoe;
extern int g_emuSfxCount;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const int H = 1010;
// By name, never by index: a move's index is its place in MOVE_TBL.
static uint8_t moveId(const char *name) {
  for (int m = 1; m < MOVE_COUNT; m++) if (!strcmp(MOVE_TBL[m].name, name)) return (uint8_t)m;
  printf("FAIL  no move named %s\n", name);
  exit(1);
}
static uint8_t SWIFT;   // never misses: every hit below lands

static void step(uint32_t ms) {   // the clock and the screen together, a frame at a time
  for (uint32_t t = 0; t < ms; t += 16) { emuAdvanceMs(16); render(); }
}
static void cell(int i) {
  int x, y, w, h;
  uiBtlCellRect(i, &x, &y, &w, &h);
  battleTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  render();
}
static void swiftOnly(Combatant &c) {
  c.moves[0] = SWIFT;
  for (int i = 1; i < 4; i++) c.moves[i] = 0;
}
static void fight() { cell(0); cell(0); }   // FIGHT, then the one move

int main() {
  gRegionArt = 0xFFFF;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkSetFeatures(true);
  setup();
  SWIFT = moveId("SWIFT");
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  rtcSetEpoch(20769u * 86400u + 12 * 3600);
  emuSetClockPaused(true);
  pet.dbgHatchAs(6, false);   // CHARIZARD
  pet.ageMinutes = 40 * 60;
  pet.relearnFromLevel();

  // ---- text lands where it was measured ----------------------------------------
  // A plate puts "Lv." right after the name's measured width, so a measure
  // that disagrees with the face actually drawn puts the level on top of the
  // name and pushes its first letter off the plate (STONJOURNER did both).
  {
    static const char *const NAMES[] = { "MEW", "CHARIZARD", "DRAGON CLAW", "STONJOURNER", "CRABOMINABLE" };
    bool fits = true;
    for (const char *nm : NAMES) {
      const int x0 = 100, y0 = 300;
      gfx->fillScreen(0);         // the whole canvas: the text lands at y0 + the frame's origin
      gfx->setTextColor(0xFFFF);
      const int w = uiTextAtMeasured(x0, y0, 2, nm);
      int lo = 9999, hi = -1;
      for (int y = 0; y < H; y++)
        for (int x = 0; x < 466; x++)
          if (gfx->getFramebuffer()[y * 466 + x]) { if (x < lo) lo = x; if (x > hi) hi = x; }
      if (hi < 0 || lo < x0 - 1 || hi > x0 + w + 1) {   // no ink at all fails too
        printf("  \"%s\" inked %d..%d, measured %d..%d\n", nm, lo, hi, x0, x0 + w);
        fits = false;
      }
    }
    ck(fits, "a name's ink starts at its left edge and ends within its measured width");
  }

  // ---- a turn plays, an event at a time --------------------------------------
  startBattle(9, 38);         // BLASTOISE
  step(3000);                 // both have stepped in
  ck(uiBtlMonDrawn(0) && uiBtlMonDrawn(1), "both creatures are on screen once they have stepped in");
  swiftOnly(btlYou);
  swiftOnly(btlFoe);
  btlYou.maxHp = btlYou.hp = 900;   // no knockouts in this part
  btlFoe.maxHp = btlFoe.hp = 900;
  const uint16_t you0 = btlYou.hp, foe0 = btlFoe.hp;
  const int sfxBefore = g_emuSfxCount;
  fight();
  const int sfxAtTap = g_emuSfxCount;
  ck(sfxAtTap - sfxBefore == 2, "the two taps make their tap sounds and nothing else yet");
  ck(btlYou.hp < you0 && btlFoe.hp < foe0, "the turn resolved on the tap (both were hit)");
  ck(btlMsgCount > uiBtlEvLines() && uiBtlEvLines() > 0, "the turn is more than one event");
  ck(btlShowHpOf(0) == you0 && btlShowHpOf(1) == foe0, "nothing has landed at the start of the turn");
  const int first = uiBtlEvActor();
  ck(first == 0 || first == 1, "the first event is an action");
  const int target = first ? 0 : 1, other = first;   // the first is hit, then the other side
  // when it lands is the move's effect's to say (fork_movefx.h): ask, never assume
  const uint32_t hit1 = uiBtlEvHitMs();
  ck(hit1 >= 160, "the hit comes after a windup");
  step(hit1 - 80);
  ck(g_emuSfxCount == sfxAtTap, "no hit sound before the hit");
  ck(btlShowHpOf(target) == (target ? foe0 : you0), "the hit has not landed during the windup");
  step(160);   // past the hit
  ck(g_emuSfxCount > sfxAtTap, "the hit sounds as it lands, not on the tap");
  ck(btlShowHpOf(target) < (target ? foe0 : you0), "the first action's damage lands at its hit");
  ck(btlShowHpOf(other) == (other ? foe0 : you0), "the second action's damage waits for its own event");
  char head[40];
  strcpy(head, btlMsg[0]);
  for (int i = 0; i < 200 && !strcmp(head, btlMsg[0]) && btlMsgCount; i++) step(16);
  ck(btlMsgCount && strcmp(head, btlMsg[0]) && uiBtlEvActor() == target, "the second action follows without a tap");
  step(uiBtlEvHitMs() + 80);
  ck(btlShowHpOf(other) == (other ? btlFoe.hp : btlYou.hp), "and lands at its own hit");
  step(4000);
  ck(btlMsgCount == 0 && battleOpen, "the menu comes back by itself");

  // ---- a tap finishes the event on screen --------------------------------------
  {
    btlYou.moves[0] = moveId("SHOCK WAVE");   // never misses, super effective: a two-line event
    btlYou.base[SI_SPE] = 999;
    const uint16_t y0 = btlYou.hp, f0 = btlFoe.hp;
    fight();
    ck(uiBtlEvLines() >= 2, "the event on screen has more than one line");
    const int who = uiBtlEvActor();
    const uint8_t n = btlMsgCount, lines = uiBtlEvLines();
    cell(0);   // anywhere: a tap
    ck(btlMsgCount == n - lines, "a tap moves on by exactly the event on screen");
    const int hit = who ? 0 : 1;
    ck(btlShowHpOf(hit) < (hit ? f0 : y0), "and what it did has landed");
    step(5000);
  }

  // ---- a knockout, the replacement, and a gym win ------------------------------
  gymRegion = 0;
  startTrainerBattle(0, false);   // BROCK: GEODUDE, then ONIX
  step(3000);
  ck(btlFoeAt == 0 && battleOpen, "a gym fight to look at");
  swiftOnly(btlYou);
  btlYou.moves[0] = moveId("FEINT ATTACK");   // never misses, neutral on GEODUDE: a short event
  btlYou.maxHp = btlYou.hp = 900;
  btlFoe.hp = 1;
  btlYou.base[SI_SPE] = 999;   // first, so the knockout is the first event
  fight();
  ck(btlSwapWho == 1, "the knockout flags a replacement");
  step(500);
  ck(uiBtlMonDrawn(1), "the knocked-out foe is still there just after the hit");
  bool sunk = false;   // gone from the screen while it is still the one out
  for (int i = 0; i < 400 && btlFoeAt == 0; i++) {
    step(16);
    if (btlFoeAt == 0 && !uiBtlMonDrawn(1)) sunk = true;
  }
  ck(sunk, "it sinks away before its replacement steps in");
  ck(btlFoeAt == 1, "the replacement steps in without a tap");
  ck(btlWinUntil == 0, "no badge yet");
  step(1500);
  ck(uiBtlMonDrawn(1), "and is drawn");
  step(3000);
  btlFoe.hp = 1;
  btlYou.base[SI_SPE] = 999;
  fight();
  ck(btlOver && btlWinUntil == 0, "the winning tap does not jump to the badge");
  render();
  ck(btlMsgCount > 0 && uiBtlMonDrawn(0), "the winning turn is on screen");
  for (int i = 0; i < 400 && !btlWinUntil; i++) step(16);
  ck(btlWinUntil != 0 && btlMsgCount == 0, "the badge comes once the turn has played");
  battleTap(233, 500);   // leave
  render();

  // ---- a super-effective hit shakes the scene; a plain one does not -------------
  {
    startBattle(9, 38);
    step(3000);
    btlYou.moves[0] = SWIFT;
    btlFoe.moves[0] = SWIFT;
    for (int i = 1; i < 4; i++) btlYou.moves[i] = btlFoe.moves[i] = 0;
    btlYou.maxHp = btlYou.hp = btlFoe.maxHp = btlFoe.hp = 900;
    fight();
    int q = 0;
    for (int i = 0; i < 120; i++) { step(16); if (uiBtlQuake()) q++; }
    ck(q == 0, "a neutral hit does not shake the scene (unless it crits)");
    step(5000);
    // WATER PULSE on CHARIZARD is super effective
    const uint8_t wp = moveId("WATER PULSE");
    btlFoe.moves[0] = wp;
    btlFoe.base[SI_SPE] = 999;
    fight();
    q = 0;
    for (int i = 0; i < 120; i++) { step(16); if (uiBtlQuake()) q++; }
    ck(wp && q > 0, "a super-effective hit shakes the scene as it lands");
    step(6000);
  }

  // ---- a lost fight waits on its last line ---------------------------------------
  {
    startBattle(9, 38);
    step(3000);
    swiftOnly(btlYou);
    swiftOnly(btlFoe);
    btlSquadN = 1;
    btlYou.hp = 1;
    btlFoe.maxHp = btlFoe.hp = 900;
    fight();
    step(10000);
    ck(btlOver && battleOpen && btlMsgCount > 0 && uiBtlEvHolds(), "the loss waits for a tap");
    battleTap(233, 500);
    render();
    ck(!battleOpen, "and the tap leaves");
  }

  // ---- the board keeps its tap-a-line queue --------------------------------------
  {
    gfx->resize(466, 466);
    gPanelH = 466;
    gPanelRound = true;
    gGfxOriginY = gFrameSquareY = 0;
    gInsetTop = 0;
    startBattle(9, 38);
    step(1000);
    swiftOnly(btlYou);
    swiftOnly(btlFoe);
    btlYou.maxHp = btlYou.hp = btlFoe.maxHp = btlFoe.hp = 900;
    fight();
    const uint8_t n = btlMsgCount;
    step(10000);
    ck(n > 1 && btlMsgCount == n, "on the board nothing moves on without a tap");
    ck(btlShowHpOf(0) == btlYou.hp && btlShowHpOf(1) == btlFoe.hp, "and the board's bars read the real HP");
    cell(0);
    ck(btlMsgCount == n - 1, "a tap shows the next line, one at a time");
  }

  printf("%s (%d failed)\n", bad ? "FAILED" : "ALL PASS", bad);
  return bad ? 1 : 0;
}
