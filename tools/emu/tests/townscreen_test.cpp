// The Town's screens (fork_townui.h; android/TOWN_PLAN.md, phase 1), driven
// through the REAL sketch at the phone's canvas with the fork's features on:
// the TOWN pill opens the map, a building takes the pet on an outing, the walk
// ends inside the place, LEAVE and Back come out a level at a time, a place it
// cannot go to says why and gives nothing, and the three pills keep their
// size-2 labels in every language. With the switch off there is no TOWN pill.
//
// Every tap is aimed through uiTownHit(), which reads the table the last frame
// drew, so a building that moves takes its tap with it.
#include "Arduino.h"
#include <vector>
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "fork.h"
#include "fork_town.h"
#include "fork_townhit.h"
#include "i18n.h"
#include <string.h>

uint32_t g_seed = 0x70A1;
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
extern bool gPanelRound, exploreOpen, gymOpen, townOpen;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int uiTileNamed(const char *n);
int uiTileIndex();
void uiTileGo(int i);
bool uiSubTabsFor(uint8_t scr);
void uiSubTabRect(int k, int *x, int *y, int *w, int *h);
int uiSubTabIndexOf(uint8_t stop);
bool uiSubTabsFitAll(const char **bad);
void uiBackKey();
void onSwipe(int dir);
bool uiTownHit(uint8_t id, uint8_t arg, int *x, int *y, int *w, int *h);
uint8_t uiTownPlace();
bool uiTownWalking();
const TownOuting &uiTownLast();

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void down(int x, int y) { g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3); }
static void up() { g_touchDown = false; emuFireInterrupt(); step(3); }
static void tap(int x, int y) { down(x, y); up(); }
static void fakeBackup() {}
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }
static uint8_t scrId(const char *n) { uint8_t i = 0; while (strcmp(SCREEN_NAME[i], n)) i++; return i; }
static void go(const char *tile) { uiTileGo(uiTileNamed(tile)); step(4); }
static void tapPill(int k) {
  int x, y, w, h;
  uiSubTabRect(k, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
}
static bool tapHit(uint8_t id, uint8_t arg = 0) {
  int x, y, w, h;
  if (!uiTownHit(id, arg, &x, &y, &w, &h)) return false;
  tap(x + w / 2, y + h / 2);
  return true;
}
static void rested() {
  pet.sleeping = false;
  pet.ceremony = CER_NONE;
  pet.fullness = pet.hygiene = 80;
  pet.energy = 90;
  pet.joy = 20;
  forkData.st.expKey = forkData.st.sickKey = 0;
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
  pet.dbgHatchAs(7, false);   // SQUIRTLE: Grass beats it, so the Park is not its favourite
  while (pet.hasLearnOffer()) pet.declineLearn();
  rested();
  go("pet");

  const uint8_t S_TOWN = scrId("town"), S_WILD = scrId("explore"), S_GYM = scrId("gym");

  // ===================== the pill =====================
  {
    go("explore");
    const int k = uiSubTabIndexOf(S_TOWN);
    CHECK(k == 0, "TOWN is Explore's first pill (%d)", k);
    tapPill(k);
    step(2);
    CHECK(townOpen && !strcmp(scr(), "town"), "the TOWN pill opens the town (%s)", scr());
    CHECK(uiTileIndex() == uiTileNamed("explore"), "the town counts as Explore's stop");
    CHECK(uiSubTabsFor(uiCurrentScreen()) && uiSubTabIndexOf(S_TOWN) == 0, "the map keeps the pills, TOWN lit");
    tapPill(uiSubTabIndexOf(S_WILD));
    CHECK(exploreOpen && !townOpen && !strcmp(scr(), "explore"), "WILD leaves the town (%s)", scr());
    tapPill(0);
    tapPill(uiSubTabIndexOf(S_GYM));
    CHECK(gymOpen && !townOpen, "GYMS leaves the town too (%s)", scr());
    // a sideways swipe walks upstream's stops, never into the town
    go("pet");
    onSwipe(-1);
    step(4);
    CHECK(!townOpen && exploreOpen, "a swipe from the pet lands on WILD, not the town (%s)", scr());
  }

  // ===================== every place is on the map =====================
  {
    go("explore");
    tapPill(0);
    step(2);
    bool all = true;
    int x, y, w, h;
    for (uint8_t p = 0; p < TOWN_PLACES; p++) all &= uiTownHit(TWH_PLACE, p, &x, &y, &w, &h) && w >= 94 && h >= 94;
    CHECK(all, "all four places are drawn, each a finger-sized target");
  }

  // ===================== an outing =====================
  {
    rested();
    step(2);
    const uint8_t joy0 = pet.joy, en0 = pet.energy;
    const uint32_t out0 = gTown.outings;
    CHECK(tapHit(TWH_PLACE, TOWN_CAFE), "the cafe can be tapped");
    CHECK(gTown.outings == out0 + 1 && pet.joy > joy0 && pet.energy < en0, "the outing happened on the tap (instant)");
    CHECK(uiTownWalking(), "and the pet walks to the door");
    step(80);   // past the walk
    CHECK(uiTownPlace() == TOWN_CAFE && !uiTownWalking(), "the walk ends inside the cafe");
    CHECK(!uiSubTabsFor(uiCurrentScreen()), "inside a place: no pills, its back arrow");
    CHECK(uiTownLast().place == TOWN_CAFE && uiTownLast().joy == pet.joy - joy0, "the place shows what the outing gave");
    int x, y, w, h;
    CHECK(uiTownHit(TWH_LEAVE, 0, &x, &y, &w, &h) && h >= 94, "LEAVE is a finger-sized button");
    tapHit(TWH_LEAVE);
    step(2);
    CHECK(townOpen && uiTownPlace() == 0xFF, "LEAVE goes back to the map");

    // the walk is skippable, and Back from a place goes to the map, then the pet
    rested();
    step(2);
    tapHit(TWH_PLACE, TOWN_MART);
    tap(233, 600);
    CHECK(uiTownPlace() == TOWN_MART && !uiTownWalking(), "a tap skips the walk");
    step(2);
    uiBackKey();
    step(2);
    CHECK(townOpen && uiTownPlace() == 0xFF, "Back from a place goes to the map");
    uiBackKey();
    step(2);
    CHECK(!townOpen && !strcmp(scr(), "main"), "Back from the map goes to the pet (%s)", scr());
  }

  // ===================== a place it cannot go to =====================
  {
    go("explore");
    tapPill(0);
    rested();
    pet.energy = TOWN_ENERGY_MIN - 1;
    step(2);
    const uint32_t out0 = gTown.outings;
    tapHit(TWH_PLACE, TOWN_PARK);
    step(2);
    CHECK(gTown.outings == out0 && uiTownPlace() == 0xFF && !uiTownWalking(), "too tired: a tap goes nowhere and gives nothing");
    rested();
    pet.sleeping = true;
    step(2);
    tapHit(TWH_PLACE, TOWN_PARK);
    CHECK(gTown.outings == out0 && !uiTownWalking(), "asleep: likewise");
    pet.sleeping = false;
  }

  // ===================== three pills, never crowded =====================
  {
    bool fit = true;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      const char *bad = nullptr;
      if (!uiSubTabsFitAll(&bad)) { fit = false; printf("  language %d: \"%s\" would drop to size 1\n", l, bad ? bad : "?"); }
    }
    setLang(LANG_EN);
    CHECK(fit, "every pill keeps its size-2 label in all seven languages");
  }

  // ===================== the board has no town =====================
  {
    go("pet");
    forkSetFeatures(false);
    go("explore");
    CHECK(!uiSubTabsFor(uiCurrentScreen()), "switch off, explore has no pills, so no TOWN");
    forkSetFeatures(true);
  }

  printf(fails ? "FAILED (%d failed)\n" : "PASSED (0 failed)\n", fails);
  return fails ? 1 : 0;
}
