// Move effects (android/COMMUNITY_PLAN.md, Phase A; fork_movefx.h, ported from
// vunguyen2712's ui_movefx.ino). Every move has a look; a turn on the phone
// lands when its move's effect does, so a slow projectile and a fast slash land
// at different times; the effect is actually drawn while the turn plays;
// drawing it changes nothing about the fight; and the board draws none of it.
// Driven through the real sketch at the phone's canvas with the clock paused.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "battle.h"
#include "fork.h"
#include <cstdio>
#include <cstring>

uint32_t g_seed = 0xF0E1D2;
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
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void rtcSetEpoch(uint32_t e);
uint32_t uiBtlEvHitMs();
int uiBtlEvActor();
uint8_t uiMoveFxShape(uint8_t mv);
void uiMoveFxFor(const void *log, uint8_t *shape, uint16_t *impact, uint16_t *dur);
uint8_t uiFxDrawnTake();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, battleOpen;
extern uint16_t gRegionArt;
extern uint8_t btlMsgCount, btlSquadN;
extern Combatant btlYou, btlFoe;

// the shapes, as fork_movefx.h numbers them
enum { S_NONE = 0, S_CONTACT, S_PROJ, S_STREAM, S_BEAM, S_BOLTS, S_FALL, S_QUAKE, S_SLASH,
       S_BITE, S_WAVE, S_MULTI, S_BUFF, S_DEBUFF, S_HEAL, S_CHARGE, S_SELFHIT, S_JET };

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
static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 16) { emuAdvanceMs(16); render(); }
}
static void cell(int i) {
  int x, y, w, h;
  uiBtlCellRect(i, &x, &y, &w, &h);
  battleTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  render();
}
static void only(Combatant &c, uint8_t mv) {
  c.moves[0] = mv;
  for (int i = 1; i < 4; i++) c.moves[i] = 0;
}
// A plain landed hit of move `mv`, as battleAct would log it.
static TurnLog hitLog(uint8_t mv) {
  TurnLog l;
  l.move = mv;
  l.damage = MOVE_TBL[mv].cat == MC_STATUS ? 0 : 10;
  l.hits = 3;
  return l;
}
static uint16_t impactOf(uint8_t mv) {
  uint8_t s; uint16_t imp, dur;
  const TurnLog l = hitLog(mv);
  uiMoveFxFor(&l, &s, &imp, &dur);
  return imp < 90 ? 90 : imp;   // the event never lands before 90 ms
}

// One turn where both sides use `mv`. Returns the shapes drawn while it played,
// as a bit mask, and the hit of its first event in *hit.
static uint32_t playTurn(uint8_t mv, uint32_t *hit, bool *fightUntouched) {
  only(btlYou, mv);
  only(btlFoe, mv);
  btlYou.maxHp = btlYou.hp = 900;
  btlFoe.maxHp = btlFoe.hp = 900;
  uiFxDrawnTake();
  cell(0); cell(0);   // FIGHT, then the one move
  *hit = uiBtlEvHitMs();
  Combatant y0 = btlYou, f0 = btlFoe;   // the fight as the turn left it
  uint32_t drawn = 0;
  for (int i = 0; i < 400 && btlMsgCount; i++) {
    emuAdvanceMs(16);
    render();
    drawn |= 1u << uiFxDrawnTake();
  }
  if (fightUntouched)
    *fightUntouched = btlYou.hp == y0.hp && btlFoe.hp == f0.hp && btlYou.ailment == y0.ailment &&
                      btlFoe.ailment == f0.ailment && !memcmp(btlYou.stage, y0.stage, sizeof(y0.stage)) &&
                      !memcmp(btlFoe.stage, f0.stage, sizeof(f0.stage));
  step(500);
  return drawn & ~1u;   // bit 0 is "nothing"
}

int main() {
  // ---- every move has a look, and it lands before it is over ---------------------
  {
    int none = 0, order = 0;
    for (int m = 1; m < MOVE_COUNT; m++) {
      if (uiMoveFxShape((uint8_t)m) == S_NONE) { printf("      no effect: %s\n", MOVE_TBL[m].name); none++; }
      uint8_t s; uint16_t imp, dur;
      const TurnLog hl = hitLog((uint8_t)m);
      uiMoveFxFor(&hl, &s, &imp, &dur);
      if (s == S_NONE || dur == 0 || imp >= dur) { printf("      bad timing: %s\n", MOVE_TBL[m].name); order++; }
    }
    ck(none == 0, "every move in MOVE_TBL has an effect");
    ck(order == 0, "and every one lands before it is over");
    ck(uiMoveFxShape(moveId("THUNDERBOLT")) == S_BOLTS && uiMoveFxShape(moveId("WATER GUN")) == S_JET &&
       uiMoveFxShape(moveId("EARTHQUAKE")) == S_QUAKE && uiMoveFxShape(moveId("BITE")) == S_BITE &&
       uiMoveFxShape(moveId("HYPER BEAM")) == S_BEAM && uiMoveFxShape(moveId("SWORDS DANCE")) == S_BUFF,
       "signature moves wear their own shapes");
    TurnLog sk = hitLog(moveId("SWIFT"));
    sk.skipped = true;
    uint8_t s; uint16_t imp, dur;
    uiMoveFxFor(&sk, &s, &imp, &dur);
    ck(s == S_NONE && dur == 0, "a skipped turn (asleep, frozen) shows nothing");
    TurnLog cf = hitLog(moveId("SWIFT"));
    cf.hurtSelf = true;
    uiMoveFxFor(&cf, &s, &imp, &dur);
    ck(s == S_SELFHIT, "a confused creature hitting itself shows that, not its move");
    ck(impactOf(moveId("SWIFT")) != impactOf(moveId("SCRATCH")),
       "(premise: a projectile and a slash land at different times)");
  }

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
  rtcSetEpoch(20769u * 86400u + 12 * 3600);
  emuSetClockPaused(true);
  pet.dbgHatchAs(6, false);   // CHARIZARD
  pet.ageMinutes = 40 * 60;
  pet.relearnFromLevel();

  // ---- on the phone: a turn lands when its effect does, and draws it --------------
  startBattle(143, 38);   // SNORLAX: NORMAL, so SWIFT and SCRATCH both land
  step(3000);
  btlSquadN = 1;
  {
    const uint8_t SWIFT = moveId("SWIFT"), SCRATCH = moveId("SCRATCH"), TBOLT = moveId("THUNDERBOLT");
    uint32_t hitS = 0, hitC = 0, hitT = 0;
    bool same = false;
    const uint32_t dS = playTurn(SWIFT, &hitS, &same);
    ck(hitS == impactOf(SWIFT), "SWIFT's turn lands when its stars arrive");
    ck(dS == (1u << S_PROJ), "and its stars are what is drawn");
    ck(same, "drawing the turn changes nothing about the fight");
    const uint32_t dC = playTurn(SCRATCH, &hitC, nullptr);
    ck(hitC == impactOf(SCRATCH) && hitC < hitS, "SCRATCH lands sooner, when its claws do");
    ck(dC == (1u << S_SLASH), "and its claws are what is drawn");
    const uint32_t dT = playTurn(TBOLT, &hitT, nullptr);
    ck(dT == (1u << S_BOLTS), "THUNDERBOLT draws its bolts");
    step(2000);
    uiFxDrawnTake();
    step(1000);
    ck(uiFxDrawnTake() == S_NONE, "with no turn playing, nothing is drawn");
  }

  // ---- the board draws none of it ----------------------------------------------------
  {
    gfx->resize(466, 466);
    gPanelH = 466;
    gPanelRound = true;
    gGfxOriginY = gFrameSquareY = 0;
    gInsetTop = 0;
    startBattle(143, 38);
    step(1000);
    only(btlYou, moveId("SWIFT"));
    only(btlFoe, moveId("SWIFT"));
    btlYou.maxHp = btlYou.hp = btlFoe.maxHp = btlFoe.hp = 900;
    uiFxDrawnTake();
    cell(0); cell(0);
    uint32_t drawn = 0;
    for (int i = 0; i < 6 && btlMsgCount; i++) {   // the board pages its lines by tapping
      step(800);
      drawn |= 1u << uiFxDrawnTake();
      cell(0);
    }
    ck(drawn == 1u, "the board's battle screen draws no move effects");
  }

  printf("%s (%d failed)\n", bad ? "FAILED" : "ALL PASS", bad);
  return bad ? 1 : 0;
}
