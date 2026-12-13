// Flick to throw (fork.h section 9, android/COMMUNITY_PLAN.md phase E), driven
// through the REAL sketch at the phone's canvas, the accelerometer fed the way
// android_main.cpp feeds it: forkMotionSample() samples, the loop doing the rest.
//
// What it holds: a firm flick throws the wild BAG's ready ball, a weak one does
// not; a flick only counts while that bag is on screen and taking taps, and a
// stale one is never saved up for later; a shake throws once; the ball thrown
// last is the one a flick reaches for; the setting turns it off and persists;
// the prompt and the ring say so only when it would work; and a flick and a tap
// catch at the same rate (the owner chose no bonus). The switch-off half proves
// the board hears none of it.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "items.h"
#include "inventory.h"
#include "fork.h"
#include "fork_i18n.h"
#include <string.h>
#include <vector>

uint32_t g_seed = 0xF11C;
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
extern bool gPanelRound, battleOpen, btlWild, wildCaught, btlOver;
extern uint8_t btlMenu, btlMsgCount, btlBagPage;
extern uint64_t btlWinUntil;
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
bool startWildBattle(uint8_t region, bool hard);
uint8_t currentExploreRegion();
const char *uiBtlPromptText();
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
int btlFlickCell();
uint8_t uiCurrentScreen();
bool btlFlickReady();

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
// One jolt `d` m/s^2 past 1 g and back to still, as a sensor reports it.
static void flick(float d) {
  forkMotionSample(0, 0, 9.81f + d, millis());
  emuAdvanceMs(16);
  forkMotionSample(0, 0, 9.81f, millis());
}
static void still() { forkMotionSample(0, 0, 9.81f, millis()); }
static unsigned balls() {
  unsigned n = 0;
  for (ItemKey k = IT_POKEBALL; k < ITEM_COUNT; k++) if (itemIsBall(k)) n += bag.count(k);
  return n;
}
// A fresh wild fight with its bag open and nothing to read.
static void wildBag() {
  battleOpen = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 100;   // a fight costs energy
  if (!startWildBattle(currentExploreRegion(), false)) { printf("FAIL no wild fight\n"); fails++; }
  btlMsgCount = 0;
  btlMenu = 3;
  btlBagPage = 0;
  step(2);
}
static void leave() { battleOpen = false; btlWild = false; btlWinUntil = 0; step(2); }
static uint16_t ringPixel(int cell) {
  int x, y, w, h;
  uiBtlCellRect(cell, &x, &y, &w, &h);
  return gfx->buffer()[(y + h / 2) * 466 + (x - 2)];
}

int main() {
  // ===================== the switch off: the board =====================
  forkSetFeatures(false);
  setup();
  emuSetClockPaused(true);
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  pet.dbgHatchAs(6, false);
  pet.ageMinutes = 30UL * MINUTES_PER_LEVEL;
  bag.clear();
  bag.add(IT_POKEBALL, 5);
  startWildBattle(currentExploreRegion(), false);
  btlMsgCount = 0; btlMenu = 3;
  still();
  flick(25);
  step(3);
  CHECK(!forkHasMotion() && !btlFlickReady() && balls() == 5, "off: the board hears no motion and throws nothing");
  leave();

  // ===================== on: the phone =====================
  forkSetFeatures(true);
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkData = Fork();
  forkData.begin();
  forkTouchReset();
  forkTipMark(FORK_TIP_THROW);
  step(3);

  // ---- no sensor: no flick, and no hint of one
  bag.clear();
  bag.add(IT_POKEBALL, 9);
  bag.add(IT_GREATBALL, 9);
  wildBag();
  CHECK(!forkHasMotion() && !btlFlickReady(), "a phone with no sensor has no flick");
  char hint[64];
  CHECK(strncmp(uiBtlPromptText(), FT(FS_FLICK_HINT_FMT), 8) != 0, "...and the prompt never offers one (\"%s\")", uiBtlPromptText());
  const uint16_t ringOff = ringPixel(0);

  // ---- a sensor: the bag offers its first ball, ringed
  still();
  step(2);
  CHECK(forkHasMotion() && btlFlickReady() && btlFlickCell() == 0, "with a sensor the wild bag has a ball ready (cell %d)", btlFlickCell());
  snprintf(hint, sizeof(hint), FT(FS_FLICK_HINT_FMT), itemEntry(IT_POKEBALL).name);
  CHECK(!strcmp(uiBtlPromptText(), hint), "the prompt says what a flick throws (\"%s\")", uiBtlPromptText());
  CHECK(ringPixel(0) != ringOff, "the ready ball is ringed (0x%04x, 0x%04x without)", ringPixel(0), ringOff);

  // ---- a firm flick throws it; a weak one does not
  flick(6);
  step(3);
  CHECK(bag.count(IT_POKEBALL) == 9 && btlMenu == 3, "a weak flick (6 m/s^2) throws nothing");
  emuAdvanceMs(1000);
  flick(20);
  step(3);
  CHECK(bag.count(IT_POKEBALL) == 8 && bag.count(IT_GREATBALL) == 9 && btlMenu != 3,
        "a firm flick (20 m/s^2) threw one POKE BALL, as tapping it would");
  CHECK(btlMsgCount > 0, "...and the fight says so");

  // ---- outside the bag, or with a line to read, a flick is spent on nothing
  leave();
  wildBag();
  btlMenu = 0;
  emuAdvanceMs(1000);
  flick(20);
  step(3);
  CHECK(balls() == 17 && btlMenu == 0, "on the fight's own menu a flick throws nothing");
  btlMenu = 3;
  step(3);
  CHECK(balls() == 17, "...and is not saved up for when the bag opens");
  emuAdvanceMs(1000);
  btlMsgCount = 1;
  CHECK(!btlFlickReady(), "nor while a line waits to be read");
  flick(20);
  step(1);
  CHECK(balls() == 17, "...so a flick then throws nothing (%u, line count %u)", balls(), btlMsgCount);
  btlMsgCount = 0;
  // a flick that sat untaken past FORK_FLICK_FRESH_MS throws nothing
  emuAdvanceMs(1000);
  forkMotionSample(0, 0, 9.81f + 20, millis());
  emuAdvanceMs(FORK_FLICK_FRESH_MS + 50);
  forkMotionSample(0, 0, 9.81f, millis());
  CHECK(!forkFlickTake(millis()), "a flick older than %u ms is stale", (unsigned)FORK_FLICK_FRESH_MS);
  emuAdvanceMs(1000);
  flick(20);
  CHECK(forkFlickTake(millis()), "...the companion: a fresh one is taken");

  // ---- a shake is three jolts: one throw
  emuAdvanceMs(1000);
  step(2);
  for (int i = 0; i < 3; i++) { flick(20); emuAdvanceMs(120); step(1); }
  step(3);
  CHECK(balls() == 16, "a shake throws one ball, not three (%u left)", balls());

  // ---- the ball thrown last is the one a flick reaches for
  leave();
  wildBag();
  {
    int x, y, w, h;
    uiBtlCellRect(1, &x, &y, &w, &h);   // GREAT BALL, by hand
    tap(x + w / 2, y + h / 2);
  }
  CHECK(bag.count(IT_GREATBALL) == 8, "a tap threw a GREAT BALL");
  leave();
  wildBag();
  CHECK(btlFlickCell() == 1, "next time the GREAT BALL is ready (cell %d)", btlFlickCell());
  emuAdvanceMs(1000);
  flick(20);
  step(3);
  CHECK(bag.count(IT_GREATBALL) == 7 && bag.count(IT_POKEBALL) == 7, "...and a flick throws it");

  // ---- a trainer fight has no ball to throw
  leave();
  wildBag();
  btlWild = false;
  CHECK(!btlFlickReady() && btlFlickCell() < 0, "a trainer fight has no ball ready");
  btlWild = true;

  // ---- the setting
  forkSetFlick(false);
  step(2);
  emuAdvanceMs(1000);
  flick(20);
  step(3);
  CHECK(balls() == 14 && !btlFlickReady(), "with the setting off a flick throws nothing");
  CHECK(strncmp(uiBtlPromptText(), FT(FS_FLICK_HINT_FMT), 8) != 0 && ringPixel(btlFlickCell()) == ringOff,
        "...and neither the prompt nor the ring offers it");
  {
    Fork reload; reload.begin();
    CHECK(reload.st.flags & FORK_FLAG_NO_FLICK, "the setting is on disk");
  }
  forkSetFlick(true);
  CHECK(forkFlickOn(), "and back on");
  leave();

  // ---- a flick and a tap catch at the same rate. The throw is the same call;
  // this proves nothing sits between them. A weak foe, so the chance is middling.
  {
    int got[2] = { 0, 0 }, spent[2] = { 0, 0 };
    const int N = 150;
    for (int how = 0; how < 2; how++) {
      randomSeed(1234);
      for (int i = 0; i < N; i++) {
        bag.clear();
        bag.add(IT_POKEBALL, 1);
        wildBag();
        if (how == 0) {
          int x, y, w, h;
          uiBtlCellRect(0, &x, &y, &w, &h);
          tap(x + w / 2, y + h / 2);
        } else {
          emuAdvanceMs(1000);
          flick(20);
          step(3);
        }
        // a catch's drops can hand a ball straight back, so a catch counts as thrown
        if (bag.count(IT_POKEBALL) == 0 || wildCaught) spent[how]++;
        if (wildCaught) got[how]++;
        leave();
      }
    }
    CHECK(spent[0] == N && spent[1] == N, "every throw spent its ball (tap %d, flick %d of %d)", spent[0], spent[1], N);
    const int diff = got[0] > got[1] ? got[0] - got[1] : got[1] - got[0];
    CHECK(got[0] > 5 && got[0] < N - 5, "the test's foe is catchable but not certain (%d/%d)", got[0], N);
    CHECK(diff <= N / 8, "tap caught %d of %d, flick %d: the same odds", got[0], N, got[1]);
  }

  printf("\n%s (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
  return fails ? 1 : 0;
}
