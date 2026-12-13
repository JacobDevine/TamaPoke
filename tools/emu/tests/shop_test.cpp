// The Android fork's shop and the tips saying where items come from (fork.h
// section 22), driven through the REAL sketch at the phone's canvas.
//
// A playtester did not know how to get more balls once the starting five were
// gone. So this checks every way in to the answer, through its CALLER rather
// than the rule alone: the menu's SHOP tile and the bag's
// SHOP row both open the shop and back out to where they came from; a tap on
// a row buys through forkShopBuy() and refuses without spending; the wild
// fight's prompt strip says how to throw and where balls come from; the two
// banners fire once each and persist; the help has an items page. The
// switch-off half proves the board sees none of it.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "items.h"
#include "inventory.h"
#include "fork.h"
#include "fork_i18n.h"
#include <string.h>

uint32_t g_seed = 0x5A0B;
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
extern bool battleOpen, btlWild;
extern uint8_t bagShop, bagPage, btlMenu, choiceKind, btlMsgCount;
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
int uiBagRowCenterY(int i);
uint8_t forkBagRows();
void closeForkHelp();
void onSwipe(int dir);
bool startWildBattle(uint8_t region, bool hard);
const char *uiBtlPromptText();
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
uint8_t currentExploreRegion();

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
  bagShop = 0;
  if (helpOpen) closeForkHelp();
  choiceKind = 0; choiceUntil = 0;
  step(4);
}
static void openMenu() { home(); menuOpen = true; step(4); }
static void tapMenu(const char *name) {
  int x, y, w, h;
  uiMenuRowRect(uiMenuRowNamed(name), &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
}
static void tapRow(uint8_t row) { step(2); tap(233, uiBagRowCenterY(row)); }
static unsigned balls() {
  unsigned n = 0;
  for (ItemKey k = IT_POKEBALL; k < ITEM_COUNT; k++) if (itemIsBall(k)) n += bag.count(k);
  return n;
}
// Drains the fork's banner queue, returning how many held line 1 == l1.
static int bannersSaying(const char *l1) {
  int n = 0;
  const char *a, *b;
  for (int i = 0; i < 40 && forkBanner(&a, &b); i++) {
    if (!strcmp(a, l1)) n++;
    forkBannerClear();
  }
  return n;
}

int main() {
  // ===================== the switch off: the board =====================
  forkSetFeatures(false);
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  setup();
  emuSetClockPaused(true);
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  pet.dbgHatchAs(25, false);
  CHECK(forkShopBuy(0) == FORK_BUY_OFF, "off: the shop sells nothing");
  CHECK(forkBagRows() == 0, "off: the bag has no SHOP row");
  forkOnBallThrown();
  forkOnCoinsWon(50);
  CHECK(forkData.st.tips == 0 && !forkBanner(nullptr, nullptr) , "off: no tip is marked and no banner queued");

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
  step(3);
  pet.dbgHatchAs(25, false);   // PIKACHU
  pet.ageMinutes = 20UL * MINUTES_PER_LEVEL;
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  step(3);

  // ---- the stock: three ordinary balls and the medicine, never a MASTER BALL
  {
    bool master = false, three = true;
    for (uint8_t r = 0; r < FORK_SHOP_ROWS; r++) if (forkShopItem(r) == IT_MASTERBALL) master = true;
    for (uint8_t r = 0; r < 3; r++) if (!itemIsBall((ItemKey)forkShopItem(r)) || !forkShopPrice(r)) three = false;
    CHECK(three && !master && forkShopItem(FORK_SHOP_ROWS - 1) == ITEM_NONE,
          "the shop sells POKE/GREAT/ULTRA BALL and the medicine, and no MASTER BALL");
    CHECK(forkShopPrice(0) < forkShopPrice(1) && forkShopPrice(1) < forkShopPrice(2),
          "a better ball costs more (%u < %u < %u)", forkShopPrice(0), forkShopPrice(1), forkShopPrice(2));
  }

  // ---- the menu's SHOP tile opens the shop, and back closes it
  openMenu();
  CHECK(uiMenuRowCount() > uiMenuRowNamed("shop"), "the menu answers taps on its SHOP tile");
  tapMenu("shop");
  CHECK(bagOpen && bagShop == 2 && !menuOpen && !strcmp(scr(), "bag"), "the SHOP tile opens the shop (%s)", scr());
  onSwipe(1);
  step(2);
  CHECK(!bagOpen && bagShop == 0 && !strcmp(scr(), "main"), "back from a shop opened in the menu goes home (%s)", scr());

  // ---- the bag's SHOP row opens it, and back returns to the bag
  openMenu();
  tapMenu("bag");
  CHECK(bagOpen && bagShop == 0, "the BAG tile opens the bag, not the shop");
  tapRow(1);
  CHECK(bagOpen && bagShop == 1, "the bag's SHOP row opens the shop");
  onSwipe(1);
  step(2);
  CHECK(bagOpen && bagShop == 0, "back from a shop opened in the bag returns to the bag");
  onSwipe(1);
  step(2);
  CHECK(!bagOpen, "and back again closes the bag");

  // ---- buying, through taps on the rows
  home();
  bag.clear();
  forkData.st.coins = FORK_PRICE_POKEBALL - 1;
  bagOpen = true; bagShop = 2; bagPage = 0;
  tapRow(0);
  CHECK(bag.count(IT_POKEBALL) == 0 && forkData.st.coins == FORK_PRICE_POKEBALL - 1,
        "short of coins: no ball, and no coins spent");
  forkData.st.coins = FORK_PRICE_POKEBALL + FORK_PRICE_GREATBALL + 3;
  tapRow(0);
  tapRow(1);
  CHECK(bag.count(IT_POKEBALL) == 1 && bag.count(IT_GREATBALL) == 1 && forkData.st.coins == 3,
        "a tap on POKE then GREAT BALL buys one of each and spends %u", FORK_PRICE_POKEBALL + FORK_PRICE_GREATBALL);
  CHECK(bagOpen && bagShop == 2, "and the shop stays open between purchases");
  {
    Fork reload; reload.begin();
    CHECK(reload.st.coins == 3, "the spent coins are on disk (%lu)", (unsigned long)reload.st.coins);
  }
  bag.add(IT_ULTRABALL, BAG_STACK_MAX);
  forkData.st.coins = 500;
  tapRow(2);
  CHECK(bag.count(IT_ULTRABALL) == BAG_STACK_MAX && forkData.st.coins == 500,
        "a full stack is refused, and costs nothing");
  home();

  // ---- the wild prompt: how to throw, then where balls come from
  bag.clear();
  bag.add(IT_POKEBALL, 1);
  forkData.st.tips = 0;
  CHECK(startWildBattle(currentExploreRegion(), false), "a wild fight starts");
  btlMenu = 0;
  CHECK(!strcmp(uiBtlPromptText(), FT(FS_TIP_THROW)), "before any throw, the prompt says how (\"%s\")", uiBtlPromptText());
  btlMenu = 3;
  CHECK(strcmp(uiBtlPromptText(), FT(FS_TIP_THROW)) != 0, "inside the bag it stops saying to open the bag");
  btlMenu = 0;
  forkTipMark(FORK_TIP_THROW);
  CHECK(strcmp(uiBtlPromptText(), FT(FS_TIP_THROW)) != 0 && strcmp(uiBtlPromptText(), FT(FS_TIP_NOBALLS_BTL)) != 0,
        "after a throw, with a ball left, it is the ordinary prompt (\"%s\")", uiBtlPromptText());
  bag.clear();
  CHECK(!strcmp(uiBtlPromptText(), FT(FS_TIP_NOBALLS_BTL)), "with no ball, it says where to get them (\"%s\")", uiBtlPromptText());
  btlWild = false;
  CHECK(strcmp(uiBtlPromptText(), FT(FS_TIP_NOBALLS_BTL)) != 0, "a trainer fight (no ball can be thrown) never says it");
  btlWild = true;
  battleOpen = false;
  home();

  // ---- the throw: through the real battle bag, the tip and the banner once
  bannersSaying("");   // empty the queue
  forkData.st.tips = 0;
  bag.clear();
  bag.add(IT_POKEBALL, 2);
  for (int round = 0; round < 2; round++) {
    // a fresh wild fight per throw, so a catch on the first cannot end the test
    startWildBattle(currentExploreRegion(), false);
    btlMsgCount = 0;
    btlMenu = 3;   // the battle bag; its first cell is the ball
    step(2);
    int x, y, w, h;
    uiBtlCellRect(0, &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);   // a finger on the ball's cell
    battleOpen = false;
    home();
  }
  CHECK(balls() == 0 && forkTipSeen(FORK_TIP_THROW), "two throws through the battle bag used both balls and marked the throw tip");
  CHECK(forkTipSeen(FORK_TIP_NOBALLS) && bannersSaying(FT(FS_TIP_NOBALLS_1)) == 1,
        "the last ball queued the out-of-balls banner, once");
  bag.add(IT_POKEBALL, 1);
  forkOnBallThrown();
  bag.clear();
  forkOnBallThrown();
  CHECK(bannersSaying(FT(FS_TIP_NOBALLS_1)) == 0, "running out again says nothing more");

  // ---- coins: a banner the first time only
  forkData.st.tips &= (uint8_t)~FORK_TIP_COINS;
  forkOnCoinsWon(0);
  CHECK(!forkTipSeen(FORK_TIP_COINS), "a win that paid nothing is not the first coins");
  forkOnCoinsWon(5);
  forkOnCoinsWon(5);
  CHECK(bannersSaying(FT(FS_TIP_COINS_1)) == 1, "the first coins queue one banner, the second none");
  {
    Fork reload; reload.begin();
    CHECK((reload.st.tips & (FORK_TIP_THROW | FORK_TIP_NOBALLS | FORK_TIP_COINS)) ==
          (FORK_TIP_THROW | FORK_TIP_NOBALLS | FORK_TIP_COINS), "the tips given are on disk (0x%02x)", reload.st.tips);
  }

  // ---- the record: a save from before the tips reads none given
  {
    ForkState s;
    s.tips = 0x05;
    s.coins = 77;
    uint8_t buf[FORK_BLOB_CAP];
    uint16_t n = Fork::encode(s, buf, sizeof(buf), 3);
    ForkState back;
    CHECK(n && Fork::decode(buf, n, back) && back.tips == 0x05 && back.coins == 77, "the tips round-trip");
  }

  // ---- the help has an items page
  {
    const uint8_t pg = FORK_HELP_PAGES - 2;   // the town's page came after it
    int lines = 0;
    for (uint8_t k = 0; k < FORK_HELP_LINES; k++) lines += forkHelpLine(pg, k)[0] ? 1 : 0;
    CHECK(!strcmp(forkHelpTitle(pg), FT(FS_HELP_ITEMS)) && lines >= 4,
          "the help has an ITEMS page, with %d lines", lines);
  }

  printf("%s shop_test: %d failure(s)\n", fails ? "FAIL" : "PASS", fails);
  return fails ? 1 : 0;
}
