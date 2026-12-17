// The phone's tabbed creature card (android/REDESIGN_PLAN.md step 1), driven
// through the REAL sketch at the phone's canvas with the fork's features on:
// the header and its four tabs, the tab following cardPage, the move rows
// answering in their own places, RENAME, the swipe between tabs, the header
// staying put while the column under it scrolls, and the switch-off phone
// keeping the old stacked column.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "fork.h"
#include <string.h>
#include <vector>

uint32_t g_seed = 0xCA4D;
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
extern bool gPanelRound, cardOpen, kbOpen, movePickOpen, heldPickOpen;
extern uint8_t cardPage, movePickSlot;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int uiStackPageOy(uint8_t page);
bool uiScrollBandRect(int *top, int *bot);
float uiStackScrollPos();
bool uiStackColumn();
uint8_t uiCardWardrobePage();
uint8_t uiCardCharmsPage();
void onSwipe(int dir);

bool uiCardTabs();
uint8_t uiCardTab();
void uiCardTabRect(uint8_t t, int *x, int *y, int *w, int *h);
void uiCardRenameRect(int *x, int *y, int *w, int *h);
void uiCardMoveRowRect(int i, int *x, int *y, int *w, int *h);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void down(int x, int y) { g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3); }
static void move(int x, int y) { g_touchX = x; g_touchY = y; step(2); }
static void up() { g_touchDown = false; emuFireInterrupt(); step(3); }
static void tap(int x, int y) { down(x, y); up(); }
static void fakeBackup() {}
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }
// From a known state every time: the card open on `page`, nothing over it.
static void openCard(uint8_t page) {
  kbOpen = movePickOpen = false;
  cardOpen = true;
  cardPage = page;
  step(4);
}
// The rows of the tab strip, as drawn.
static std::vector<uint16_t> tabRows() {
  int x, y, w, h;
  uiCardTabRect(0, &x, &y, &w, &h);
  return std::vector<uint16_t>(gfx->buffer() + (size_t)y * 466, gfx->buffer() + (size_t)(y + h) * 466);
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
  pet.dbgHatchAs(4, false);   // CHARMANDER
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  pet.moves[0] = 1; pet.moves[1] = 2; pet.moves[2] = 3; pet.moves[3] = 4;   // four real moves
  step(3);

  // ---- the header and the tab ----
  openCard(0);
  CHECK(!strcmp(scr(), "card") && uiCardTabs() && uiCardTab() == 0 && gfx->frameReady,
        "the card opens tabbed, on STATS (%s, tab %u)", scr(), uiCardTab());
  // The tab is the one holding cardPage: no second state to keep in step.
  const uint8_t want[][2] = { {1, 0}, {2, 1}, {3, 2}, {4, 2} };
  for (auto &w : want) {
    openCard(w[0]);
    CHECK(uiCardTab() == w[1], "page %u is in tab %u (%u)", w[0], w[1], uiCardTab());
  }
  openCard(uiCardWardrobePage());
  CHECK(uiCardTab() == 3, "the wardrobe is in STYLE");
  openCard(uiCardCharmsPage());
  CHECK(uiCardTab() == 3, "and so are the charms");

  // ---- tapping a tab ----
  openCard(0);
  for (int t = 3; t >= 0; t--) {
    int x, y, w, h;
    uiCardTabRect((uint8_t)t, &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    CHECK(cardOpen && uiCardTab() == t, "tapping tab %d opens it (%u)", t, uiCardTab());
  }
  {
    // the gap between two tabs is the nearer one's: no dead strip
    int x0, y0, w0, h0, x1, y1, w1, h1;
    uiCardTabRect(1, &x0, &y0, &w0, &h0);
    uiCardTabRect(2, &x1, &y1, &w1, &h1);
    const int gx = x0 + w0 + (x1 - (x0 + w0)) / 2;
    tap(gx - 1, y0 + h0 / 2);
    CHECK(cardOpen && uiCardTab() == 1, "the left half of a gap is the left tab's (%u)", uiCardTab());
    tap(gx + 1, y0 + h0 / 2);
    CHECK(cardOpen && uiCardTab() == 2, "the right half the right tab's (%u)", uiCardTab());
  }
  // a tap on the hero away from RENAME does nothing: the header never closes the card
  {
    openCard(1);
    int x, y, w, h;
    uiCardTabRect(0, &x, &y, &w, &h);
    tap(233, y - 60);
    CHECK(cardOpen && uiCardTab() == 0 && !kbOpen, "a tap on the hero leaves the card as it was");
  }

  // ---- the header stays put while the column scrolls ----
  // STYLE is the tab long enough to scroll: the wardrobe, then the charms.
  openCard(uiCardWardrobePage());
  {
    int bt = 0, bb = 0, tx, ty, tw, th;
    uiCardTabRect(0, &tx, &ty, &tw, &th);
    CHECK(uiScrollBandRect(&bt, &bb) && bt > ty + th, "STYLE scrolls, in a band that starts under the tabs (%d > %d)",
          bt, ty + th);
  }
  {
    const std::vector<uint16_t> before = tabRows();
    const float p0 = uiStackScrollPos();
    down(233, 900); move(233, 800); move(233, 700); move(233, 650); up();
    step(40);
    const float p1 = uiStackScrollPos();
    CHECK(cardOpen && p1 > p0 + 20, "a drag in the band scrolls the column (%.0f -> %.0f)", p0, p1);
    CHECK(tabRows() == before, "and the tab strip does not move with it");
  }

  // ---- the moves ----
  for (int i = 0; i < 4; i++) {
    openCard(2);
    int x, y, w, h;
    uiCardMoveRowRect(i, &x, &y, &w, &h);
    // near the row's LOWER edge, checked by slot: a centred tap would land in
    // the right row even with an offset forgotten
    tap(x + w / 2, uiStackPageOy(2) + y + h - 6);
    CHECK(movePickOpen && movePickSlot == i, "move row %d opens slot %d (%d)", i, i, movePickOpen ? movePickSlot : -1);
  }
  {
    openCard(2);
    int x, y, w, h;
    // under the last row: the HELD row (fork_heldui.h) is row 4's rect, so
    // aim under that
    uiCardMoveRowRect(MOVE_SLOTS, &x, &y, &w, &h);
    tap(x + w / 2, uiStackPageOy(2) + y + h + 10);
    CHECK(cardOpen && !movePickOpen && !heldPickOpen, "under the last row nothing opens, and the card stays");
  }

  // ---- RENAME ----
  openCard(2);
  {
    int x, y, w, h;
    uiCardRenameRect(&x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    CHECK(kbOpen, "RENAME opens the keyboard");
    kbOpen = false;
    step(2);
  }

  // ---- a sideways swipe moves between tabs, and bumps at the ends ----
  openCard(0);
  onSwipe(-1);
  CHECK(cardOpen && uiCardTab() == 1, "a swipe left goes to the next tab (%u)", uiCardTab());
  onSwipe(+1);
  CHECK(cardOpen && uiCardTab() == 0, "a swipe right comes back (%u)", uiCardTab());
  onSwipe(+1);
  CHECK(cardOpen && uiCardTab() == 0, "and at STATS it bumps, the card still open");
  openCard(uiCardCharmsPage());
  onSwipe(-1);
  CHECK(cardOpen && uiCardTab() == 3, "at STYLE it bumps the other way");

  // ---- every label clear of its tab's sides ----
  // Each tab's label must leave a margin on both sides: measured at 12 px a
  // letter, GROWTH ran from border to border. Checked in the pixels, on the
  // white (unopened) tabs, 6..10 px in from each side over the middle rows.
  for (uint8_t open = 0; open < 2; open++) {
    openCard(open ? uiCardWardrobePage() : 0);
    int ink = 0;
    for (uint8_t t = 0; t < 4; t++) {
      if (t == uiCardTab()) continue;
      int x, y, w, h;
      uiCardTabRect(t, &x, &y, &w, &h);
      for (int yy = y + 12; yy < y + h - 16; yy++)
        for (int k = 6; k < 10; k++) {
          if (gfx->buffer()[(size_t)yy * 466 + x + k] != 0xFFFF) ink++;
          if (gfx->buffer()[(size_t)yy * 466 + x + w - 1 - k] != 0xFFFF) ink++;
        }
    }
    CHECK(ink == 0, "every white tab's label leaves its sides clear (%d px of ink)", ink);
  }

  // ---- switch off: the phone keeps the old stacked column, untabbed ----
  forkSetFeatures(false);
  openCard(0);
  CHECK(uiStackColumn() && !uiCardTabs(), "with the switch off the card is the plain column");
  forkSetFeatures(true);
  cardOpen = false;
  step(2);

  printf(fails ? "\ncardtab_test: %d FAILED\n" : "\ncardtab_test: all passed\n", fails);
  return fails ? 1 : 0;
}
