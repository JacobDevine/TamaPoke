// Held items on screen (fork_heldui.h): through the real sketch at the phone's
// canvas. The live pet's card has a HELD row that opens the picker; the picker
// gives and takes; a party creature's sheet has a HELD chip doing the same; the
// Mart sells the day's item from one more row; and a gym fight starts with both
// sides holding their items and says when one works.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "dex.h"
#include "fork.h"
#include "fork_held.h"
#include "fork_town.h"
#include "battle.h"
#include "trainers.h"
#include "link.h"
#include <string.h>

uint32_t g_seed = 0x4E1D;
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
extern bool gPanelRound, cardOpen, kbOpen, movePickOpen, heldPickOpen, partyOpen, bagOpen, battleOpen;
extern bool btlOver, btlWon;
extern uint8_t cardPage, partyDetail, bagShop, bagPage, btlMsgCount;
extern char btlMsg[12][40];
extern Combatant btlYou, btlFoe;
extern uint16_t squadMask;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int uiStackPageOy(uint8_t page);
void uiCardHeldRect(int *x, int *y, int *w, int *h);
void uiCardMoveRowRect(int i, int *x, int *y, int *w, int *h);
uint8_t uiHeldPickPerPage();
uint8_t uiHeldPickPages();
uint8_t uiHeldPickPage();
void uiHeldPickRowRect(int i, int *x, int *y, int *w, int *h);
void uiHeldPickPageRect(int dir, int *x, int *y, int *w, int *h);
int uiHeldPickRowOf(uint8_t item);
bool uiSheetHeldRect(const PartyMon &m, int *x, int *y, int *w, int *h);
void bagRowRect(int i, int *x, int *y, int *w, int *h);
uint8_t bagPerPage();
uint8_t bagPages();
void startTrainerBattle(uint8_t idx, bool hard);
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
void uiBackKey();
bool uiBackArrowOn();
void uiBackArrowRect(int *x, int *y, int *w, int *h);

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
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }
static uint8_t heldNamed(const char *n) {
  for (uint8_t i = 1; i < HELD_COUNT; i++) if (!strcmp(HELD_TBL[i].name, n)) return i;
  printf("no held item %s\n", n);
  fails++;
  return 0;
}
static void closeAll() {
  heldPickOpen = kbOpen = movePickOpen = cardOpen = partyOpen = bagOpen = false;
  partyDetail = 0;
  bagShop = 0;
  step(3);
}
static void tapPickRow(uint8_t item) {
  const int r = uiHeldPickRowOf(item);
  if (r < 0) { printf("     (row for item %u not on this page)\n", item); return; }
  int x, y, w, h;
  uiHeldPickRowRect(r, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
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
  pet.ageMinutes = 29u * MINUTES_PER_LEVEL;
  pet.relearnFromLevel();
  while (pet.hasLearnOffer()) pet.declineLearn();
  step(3);
  heldClear();
  heldSave();
  const uint8_t LEFT = heldNamed("LEFTOVERS"), SASH = heldNamed("FOCUS SASH");

  // ---- the live pet's card: the HELD row --------------------------------------------
  {
    closeAll();
    cardOpen = true;
    cardPage = 2;
    step(4);
    int x, y, w, h, mx, my, mw, mh;
    uiCardHeldRect(&x, &y, &w, &h);
    uiCardMoveRowRect(3, &mx, &my, &mw, &mh);
    CHECK(y >= my + mh && y + h <= 466, "the HELD row sits under the four moves, inside the page (%d..%d)", y, y + h);
    tap(x + w / 2, uiStackPageOy(2) + y + h / 2);
    CHECK(heldPickOpen && !movePickOpen && !strcmp(scr(), "heldpick"), "the row opens the picker (%s)", scr());
    gfx->frameReady = false;
    render();
    CHECK(heldPickOpen && gfx->frameReady, "and the picker flushes its frame");
    CHECK(uiHeldPickRowOf(LEFT) < 0 && uiHeldPickRowOf(HELD_NONE) < 0, "an empty bag offers nothing to give or take");
    uiBackKey();
    step(3);
    CHECK(!heldPickOpen && cardOpen, "Back closes the picker onto the card");
    tap(x + w / 2, uiStackPageOy(2) + y + h / 2);
    int ax, ay, aw, ah;
    uiBackArrowRect(&ax, &ay, &aw, &ah);
    CHECK(heldPickOpen && uiBackArrowOn(), "the picker has the back arrow");
    tap(ax + aw / 2, ay + ah / 2);
    CHECK(!heldPickOpen && cardOpen, "and the arrow closes it onto the card too");

    heldAdd(LEFT);
    heldAdd(SASH);
    tap(x + w / 2, uiStackPageOy(2) + y + h / 2);
    CHECK(heldPickOpen && uiHeldPickRowOf(LEFT) >= 0 && uiHeldPickRowOf(SASH) >= 0, "with items, each is a row");
    tapPickRow(LEFT);
    CHECK(!heldPickOpen && heldOfPet(pet) == LEFT && heldOwned(LEFT) == 0, "a tap gives it: the pet holds LEFTOVERS");
    tap(x + w / 2, uiStackPageOy(2) + y + h / 2);
    CHECK(heldPickOpen && uiHeldPickRowOf(HELD_NONE) == 0, "holding something, TAKE BACK is the first row");
    tapPickRow(HELD_NONE);
    CHECK(heldOfPet(pet) == HELD_NONE && heldOwned(LEFT) == 1, "TAKE BACK: it goes back in the bag");
    // the move rows still open their slots
    uiCardMoveRowRect(3, &mx, &my, &mw, &mh);
    tap(mx + mw / 2, uiStackPageOy(2) + my + mh - 4);
    CHECK(movePickOpen && !heldPickOpen, "the fourth move row still opens its slot");
    closeAll();
  }

  // ---- many kinds page -------------------------------------------------------------
  {
    for (uint8_t i = 1; i < HELD_COUNT; i++) if (!heldOwned(i)) heldAdd(i);
    closeAll();
    cardOpen = true;
    cardPage = 2;
    step(4);
    int x, y, w, h;
    uiCardHeldRect(&x, &y, &w, &h);
    tap(x + w / 2, uiStackPageOy(2) + y + h / 2);
    const uint8_t pages = uiHeldPickPages();
    CHECK(pages > 1 && pages * uiHeldPickPerPage() >= HELD_COUNT - 1, "26 kinds take %u pages of %u", pages, uiHeldPickPerPage());
    uiHeldPickPageRect(1, &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    CHECK(heldPickOpen && uiHeldPickPage() == 1, "the right button turns the page");
    uiHeldPickPageRect(-1, &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    CHECK(heldPickOpen && uiHeldPickPage() == 0, "and the left one back");
    const uint8_t last = HELD_COUNT - 1;
    for (uint8_t p = 0; p < pages && uiHeldPickRowOf(last) < 0; p++) {
      uiHeldPickPageRect(1, &x, &y, &w, &h);
      tap(x + w / 2, y + h / 2);
    }
    tapPickRow(last);
    CHECK(heldOfPet(pet) == last, "the last kind is reachable and given (%s)", heldName(heldOfPet(pet)));
    heldGive(forkCreatureKey(pet), pet.speciesId, HELD_NONE);
    closeAll();
  }

  // ---- a party creature's sheet: the HELD chip --------------------------------------
  {
    PartyMon m;
    m.dex = 25;
    m.level = 20;
    m.ivAtk = 3; m.ivDef = 9; m.ivSpe = 27; m.ivHp = 14;
    m.moves[0] = 1;
    party.slots[0] = m;
    closeAll();
    partyOpen = true;
    partyDetail = 1;
    step(4);
    int x, y, w, h;
    CHECK(uiSheetHeldRect(party.slots[0], &x, &y, &w, &h) && x + w <= 466 - 10, "the sheet has a HELD chip, on screen");
    tap(x + w / 2, y + h / 2);
    CHECK(heldPickOpen, "the chip opens the picker");
    tapPickRow(SASH);
    CHECK(heldOfMon(party.slots[0]) == SASH && partyOpen && partyDetail == 1,
          "the PIKACHU holds the FOCUS SASH, and the sheet is still open");
    party.slots[0] = PartyMon();
    closeAll();
  }

  // ---- the Mart's counter -------------------------------------------------------------
  {
    closeAll();
    bagOpen = true;
    bagShop = 2;   // the shop from the menu: no held row
    step(3);
    const uint8_t perPage = bagPerPage();
    CHECK(bagPages() == 1 || perPage >= 4, "the shop away from the Mart");
    bagShop = 3;   // at the Mart
    bagPage = 0;
    step(3);
    const uint8_t it = heldOfDay(townDayOf(pet));
    const uint8_t row = 4;
    bagPage = row / perPage;
    step(3);
    int x, y, w, h;
    bagRowRect(row % perPage, &x, &y, &w, &h);
    forkData.st.coins = 500;
    const uint8_t had = heldOwned(it);
    tap(x + w / 2, y + h / 2);
    CHECK(heldOwned(it) == had + 1 && forkData.st.coins == 500 - HELD_TBL[it].price,
          "the Mart's fifth row sells today's %s for %u", HELD_TBL[it].name, HELD_TBL[it].price);
    closeAll();
  }

  // ---- a gym fight: both sides hold their items ---------------------------------------
  {
    closeAll();
    heldGive(forkCreatureKey(pet), pet.speciesId, LEFT);
    squadMask = 1;   // the live pet alone
    startTrainerBattle(0, true);   // BROCK, hard
    CHECK(battleOpen, "a hard BROCK fight starts");
    const Trainer &brock = TRAINER_SETS[0].list[0];
    CHECK(btlYou.held == LEFT, "the pet goes in holding its LEFTOVERS");
    CHECK(btlFoe.held == heldForTrainer(brock.team[0].dex, 0, brock.count, true) && btlFoe.held,
          "BROCK's lead holds its item (%s)", heldName(btlFoe.held));
    bool saidLeft = false;
    for (int turn = 0; turn < 40 && battleOpen && !saidLeft; turn++) {
      if (btlMsgCount) {
        for (uint8_t i = 0; i < btlMsgCount; i++) if (strstr(btlMsg[i], "LEFTOVERS")) saidLeft = true;
        tap(233, 900);
        step(20);
        continue;
      }
      if (btlOver) break;
      int x, y, w, h;
      uiBtlCellRect(0, &x, &y, &w, &h);
      tap(x + w / 2, y + h / 2);
    }
    CHECK(saidLeft, "the narration says when LEFTOVERS healed it");
    battleOpen = false;
    step(3);
  }

  // ---- with the switch off, nothing holds anything -----------------------------------------
  {
    forkSetFeatures(false);
    CHECK(heldOfPet(pet) == HELD_NONE, "the board's pet holds nothing");
    forkSetFeatures(true);
  }

  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
