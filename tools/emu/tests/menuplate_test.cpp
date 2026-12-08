// The phone's menu sheet and name plate (android/REDESIGN_PLAN.md steps 2 and
// 3), driven through the REAL sketch at the phone's canvas with the fork's
// features on: every menu entry opening what it names, the sheet clear of the
// tab bar on a short phone too, RETIRE's line following Pet::retireIsFree(),
// and the plate opening the menu from anywhere on it, its menu button, and
// its level bar.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "fork.h"
#include <string.h>

uint32_t g_seed = 0x3E4A;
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
extern bool gPanelRound, cardOpen, menuOpen, bagOpen, galleryOpen, jukeOpen, clockOpen, helpOpen;
extern uint8_t cardPage, choiceKind;
extern uint64_t choiceUntil;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int uiMenuRowNamed(const char *n);
int uiMenuRowCount();
void uiMenuRowRect(int i, int *x, int *y, int *w, int *h);
void uiMenuPanelRect(int *x, int *y, int *w, int *h);
int uiTabBarTop();
void uiHeaderBand(int *top, int *bot);
void uiMenuChevronRect(int *x, int *y, int *w, int *h);
void uiPlateBarRect(int *x, int *y, int *w, int *h);
bool uiPetPlate();
void closeForkHelp();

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
static void home() {
  cardOpen = menuOpen = bagOpen = galleryOpen = jukeOpen = clockOpen = false;
  if (helpOpen) closeForkHelp();
  choiceKind = 0; choiceUntil = 0;
  step(4);
}
static void openMenu() { home(); menuOpen = true; step(4); }
// Pixels in a band that are strongly red (the early-retire warning's colour
// family), counted rather than matched to one value.
static int redIn(int y0, int y1) {
  int n = 0;
  for (int y = y0; y < y1; y++)
    for (int x = 20; x < 446; x++) {
      const uint16_t c = gfx->buffer()[(size_t)y * 466 + x];
      const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
      if (r > 24 && g < 40 && b < 16) n++;
    }
  return n;
}
static int greenIn(int x0, int y0, int w, int h) {
  int n = 0, all = 0;
  const int y = y0 + h / 2;
  for (int x = x0 + 4; x < x0 + w - 4; x++) {
    const uint16_t c = gfx->buffer()[(size_t)y * 466 + x];
    const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    all++;
    if (g > 36 && r < 20 && b < 20) n++;
  }
  return all ? n * 100 / all : 0;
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
  pet.dbgHatchAs(25, false);   // PIKACHU
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  step(3);

  // ===================== the menu =====================
  openMenu();
  CHECK(!strcmp(scr(), "menu") && gfx->frameReady, "the menu is up (%s)", scr());
  {
    int px, py, pw, ph;
    uiMenuPanelRect(&px, &py, &pw, &ph);
    CHECK(py + ph <= uiTabBarTop(), "the sheet stops above the tab bar (%d <= %d)", py + ph, uiTabBarTop());
    // every entry: inside the sheet, finger-sized, overlapping no other
    const char *names[] = { "stats", "bag", "dex", "jukebox", "settings", "help", "shop", "retire" };
    bool fine = true;
    for (const char *a : names) {
      int ax, ay, aw, ah;
      uiMenuRowRect(uiMenuRowNamed(a), &ax, &ay, &aw, &ah);
      if (ay < py || ay + ah > py + ph || ah < 94) { fine = false; printf("  %s at %d+%d\n", a, ay, ah); }
      for (const char *b : names) {
        if (a == b) continue;
        int bx, by, bw, bh;
        uiMenuRowRect(uiMenuRowNamed(b), &bx, &by, &bw, &bh);
        if (ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah) { fine = false; printf("  %s overlaps %s\n", a, b); }
      }
    }
    CHECK(fine, "every entry is in the sheet, at least a finger tall, and overlaps none");
  }
  // every entry opens what it names, tapped near its lower-left corner
  struct { const char *n; bool *flag; } opens[] = {
    { "bag", &bagOpen }, { "dex", &galleryOpen }, { "jukebox", &jukeOpen },
    { "settings", &clockOpen }, { "help", &helpOpen }, { "shop", &bagOpen },
  };
  for (auto &o : opens) {
    openMenu();
    int x, y, w, h;
    uiMenuRowRect(uiMenuRowNamed(o.n), &x, &y, &w, &h);
    tap(x + 4, y + h - 4);
    CHECK(!menuOpen && *o.flag, "%s opens from its corner", o.n);
  }
  openMenu();
  {
    int x, y, w, h;
    uiMenuRowRect(uiMenuRowNamed("stats"), &x, &y, &w, &h);
    tap(x + w - 6, y + h - 4);
    CHECK(!menuOpen && cardOpen && cardPage == 1, "the card row opens the card on its stats");
  }
  openMenu();
  {
    int x, y, w, h;
    uiMenuRowRect(uiMenuRowNamed("retire"), &x, &y, &w, &h);
    // the line above RETIRE is words, not a button
    tap(233, y - 30);
    CHECK(menuOpen && choiceKind == 0, "a tap on RETIRE's line keeps the menu, and asks nothing");
    tap(x + w / 2, y + h / 2);
    CHECK(!menuOpen && choiceKind == 3, "RETIRE asks first");
  }

  // RETIRE's line says what Pet::retireIsFree() says: red while retiring
  // would be early, ink once the farewell is earned or spent.
  {
    openMenu();
    int x, y, w, h;
    uiMenuRowRect(uiMenuRowNamed("retire"), &x, &y, &w, &h);
    pet.farewellDone = false;
    step(3);
    const bool early = !pet.retireIsFree();
    const int redEarly = redIn(y - 70, y - 6);
    pet.farewellDone = true;
    step(3);
    const int redFree = redIn(y - 70, y - 6);
    CHECK(early && redEarly > 200, "early, the line is the red warning (%d px)", redEarly);
    CHECK(pet.retireIsFree() && redFree < redEarly / 10, "free, it is not (%d px)", redFree);
    pet.farewellDone = false;
  }

  // A short phone (16:9, 828 tall) gets the compact sheet, still clear of the bar.
  {
    home();
    const int16_t keepH = gPanelH;
    gPanelH = 828;
    int px, py, pw, ph;
    uiMenuPanelRect(&px, &py, &pw, &ph);
    int rx, ry, rw, rh;
    uiMenuRowRect(uiMenuRowNamed("retire"), &rx, &ry, &rw, &rh);
    CHECK(py + ph <= uiTabBarTop() && rh >= 94, "on an 828 px phone the sheet still stops above the bar (%d <= %d)",
          py + ph, uiTabBarTop());
    gPanelH = keepH;
  }

  // ===================== the plate =====================
  home();
  CHECK(uiPetPlate(), "home has the plate");
  {
    int ht, hb;
    uiHeaderBand(&ht, &hb);
    int bx, by, bw, bh;
    uiPlateBarRect(&bx, &by, &bw, &bh);
    CHECK(by > ht && by + bh < hb, "the level bar is inside the band that opens the menu");
    tap(233, hb - 6);   // the plate's bottom row, under the bar
    CHECK(menuOpen, "a tap on the plate's bottom row opens the menu");
    home();
    int mx, my, mw, mh;
    uiMenuChevronRect(&mx, &my, &mw, &mh);
    CHECK(my >= ht && my + mh <= hb && mx + mw <= 466 - 20, "the menu button is inside the plate");
    tap(mx + mw / 2, my + mh / 2);
    CHECK(menuOpen, "and tapping it opens the menu");
  }
  // the bar: fresh into a level it is near empty; a companion's is full
  {
    home();
    pet.ageMinutes -= pet.ageMinutes % MINUTES_PER_LEVEL;   // the start of its level
    step(3);
    int bx, by, bw, bh;
    uiPlateBarRect(&bx, &by, &bw, &bh);
    const int fresh = greenIn(bx, by, bw, bh);
    pet.frozen = true;
    step(3);
    const int frozen = greenIn(bx, by, bw, bh);
    pet.frozen = false;
    step(3);
    CHECK(fresh < 15 && frozen > 85, "the bar is empty at a level's start (%d%%) and full for a companion (%d%%)",
          fresh, frozen);
  }
  // switch off: no plate, and the band is upstream's
  {
    home();
    forkSetFeatures(false);
    int ht, hb;
    uiHeaderBand(&ht, &hb);
    CHECK(!uiPetPlate() && hb - ht == 66, "with the switch off there is no plate, and the band is the old one");
    forkSetFeatures(true);
  }

  printf(fails ? "\nmenuplate_test: %d FAILED\n" : "\nmenuplate_test: all passed\n", fails);
  return fails ? 1 : 0;
}
