// The Town's screens (fork_townui.h; android/TOWN_PLAN.md, phases 1-2), driven
// through the REAL sketch at the phone's canvas with the fork's features on:
// the TOWN pill opens the map, a building takes the pet on an outing, the walk
// ends inside the place, LEAVE and Back come out a level at a time, a place it
// cannot go to says why and gives nothing, and the three pills keep their
// size-2 labels in every language. With the switch off there is no TOWN pill.
// The Mart (phase 2): SHOP opens the shop at the Mart's prices, today's deal
// is paid by tapping its row, back returns to the Mart, the bag's own SHOP
// still charges the list price, and its text fits in all seven languages.
//
// The cafe (phase 3): ORDER opens the menu, its five rows are finger-sized,
// a row with no coins to pay for it changes nothing, a paid row feeds the pet
// and closes the menu, Back closes the menu before the cafe, and the menu and
// every reaction fit in all seven languages.
//
// The park (phase 4): wanderers are out and on the MET list, a flick throws
// the ball without turning into a swipe along the tabs, the fetch counts only
// when the pet is back with it, a tap on the grass throws too, a wanderer tapped
// is greeted and nothing more, a pet too tired to run does not, TRAIN opens the
// training menu over the park and a game from it comes back to the park, and
// every line fits in all seven languages.
//
// The stamp card (phase 6): STAMPS is the PLAYER tab's third pill, the map's
// stamp count opens it too, a stamp tapped names what it asks for and how far
// along it is, a row's hat says how to get it, Back leaves for the pet, and
// its text fits in all seven languages.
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
#include "fork_friends.h"
#include "fork_pvp.h"
#include "fork_raidnet.h"
#include "noart.h"
#include "fork_townhit.h"
#include "fork_i18n.h"
#include "dex.h"
#include "i18n.h"
#include "items.h"
#include "inventory.h"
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
extern bool gPanelRound, exploreOpen, gymOpen, townOpen, bagOpen, menuOpen;
extern uint8_t bagShop;
int uiBagRowCenterY(int i);
const char *uiTownOverflow();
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
bool uiCafeMenu();
bool townOnMap();
const TownTreat &uiCafeLast();
bool uiParkBusy();
const TownPlay &uiParkLast();
bool uiParkPlayed();
int8_t uiParkGreeted();
uint8_t uiParkWho(int16_t *out);
void uiParkScene(int *x, int *y, int *w, int *h);
int uiTrainRowTop(int i);
int uiTrainRowH();
int uiTouchOy();
const char *uiNurseLine();
uint8_t uiStampSel();
extern bool stampsOpen, medalsOpen, playerOpen;
void onRim(int dir);
bool uiTownFriends();
uint32_t forkRaidPlayer();
uint32_t rtcEpoch();
void rtcSetEpoch(uint32_t e);
uint8_t uiFriendsPage();
uint8_t uiFriendsPerPage();
int16_t uiParkFriend();
bool uiParkFriendFun();
extern bool tcardOpen;
const char *uiTcardName();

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

  // ===================== the Mart =====================
  {
    go("explore");
    tapPill(0);
    rested();
    step(2);
    tapHit(TWH_PLACE, TOWN_MART);
    step(80);
    CHECK(uiTownPlace() == TOWN_MART, "in the Mart");
    int x, y, w, h, lx, ly, lw, lh;
    CHECK(uiTownHit(TWH_SHOP, 0, &x, &y, &w, &h) && w >= 94 && h >= 94, "the Mart has a finger-sized SHOP button");
    CHECK(uiTownHit(TWH_LEAVE, 0, &lx, &ly, &lw, &lh) && lw >= 94 && lh >= 94 && (lx >= x + w || lx + lw <= x),
          "LEAVE is still finger-sized, beside SHOP rather than under it");
    CHECK(!uiTownOverflow(), "the Mart's text fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");

    const uint32_t day = pet.lastSeenEpoch / 86400;
    const uint8_t r = forkShopDealRow(day);
    const uint16_t list = forkShopPrice(r), deal = forkShopPrice(r, day);
    CHECK(deal < list, "today's deal row is cheaper at the Mart (%u < %u)", deal, list);
    tapHit(TWH_SHOP);
    step(2);
    CHECK(bagOpen && bagShop == 3 && !strcmp(scr(), "bag"), "SHOP opens the shop, in its Mart mode (%s)", scr());
    forkData.st.coins = 200;
    forkData.st.medicine = 0;
    while (bag.count(IT_POKEBALL)) bag.consume(IT_POKEBALL);
    while (bag.count(IT_GREATBALL)) bag.consume(IT_GREATBALL);
    while (bag.count(IT_ULTRABALL)) bag.consume(IT_ULTRABALL);
    const uint8_t own0 = forkShopOwned(r);
    tap(233, uiBagRowCenterY(r));
    step(2);
    CHECK(forkShopOwned(r) == own0 + 1 && forkData.st.coins == 200u - deal,
          "tapping the deal row buys it at the deal price (paid %u)", (unsigned)(200 - forkData.st.coins));
    uiBackKey();
    step(2);
    CHECK(!bagOpen && townOpen && uiTownPlace() == TOWN_MART, "back from the shop is the Mart again (%s)", scr());

    // The deal card on the floor opens the same shop.
    CHECK(uiTownHit(TWH_SHOP, 1, &x, &y, &w, &h) && h >= 84, "today's deal is on a card on the floor");
    tapHit(TWH_SHOP, 1);
    step(2);
    CHECK(bagOpen && bagShop == 3, "the deal card opens the shop too");
    uiBackKey();
    step(2);
    CHECK(!bagOpen && uiTownPlace() == TOWN_MART, "and back is the Mart");

    // Every line the shopkeeper can say, with the longest name a pet can
    // have, and the deal card and buttons, fit in all seven languages.
    strcpy(pet.nick, "WWWWWWWWWWW");
    bool fit = true;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (uint8_t line = 0; line <= TOWN_CLERK_FINE; line++) {
        rested();
        pet.joy = 80;
        if (line == TOWN_CLERK_SICK) forkData.st.sickKey = forkCreatureKey(pet);
        if (line == TOWN_CLERK_HUNGRY) pet.fullness = 0;
        if (line == TOWN_CLERK_DIRTY) pet.hygiene = 0;
        if (line == TOWN_CLERK_SLEEPY) pet.energy = 0;
        if (line == TOWN_CLERK_SAD) pet.joy = 0;
        step(10);   // long enough for a frame: what is checked is what was drawn
        if (townClerkLine(pet) != line) { fit = false; printf("  could not set up line %u\n", line); }
        if (uiTownOverflow()) { fit = false; printf("  language %d, line %u: \"%s\" does not fit\n", l, line, uiTownOverflow()); }
      }
    }
    // every deal item's name, too: walk the days until each row has been the deal
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (uint32_t d = 0; d < FORK_SHOP_ROWS; d++) {
        pet.lastSeenEpoch += 86400;
        step(10);
        if (uiTownOverflow()) { fit = false; printf("  language %d, deal row %u: \"%s\" does not fit\n", l, forkShopDealRow(pet.lastSeenEpoch / 86400), uiTownOverflow()); }
      }
    }
    setLang(LANG_EN);
    pet.nick[0] = 0;
    rested();
    step(2);
    CHECK(fit, "the shopkeeper's lines, the deal card and the buttons fit in all seven languages");

    // Elsewhere today's deal row costs the list price: the deal is the Mart's.
    // (The checks above moved the date, so ask again which row it is.)
    const uint8_t r2 = forkShopDealRow(pet.lastSeenEpoch / 86400);
    CHECK(forkShopPrice(r2, pet.lastSeenEpoch / 86400) < forkShopPrice(r2), "row %u is today's deal", r2);
    forkData.st.coins = 200;
    forkData.st.medicine = 0;
    while (bag.count(IT_GREATBALL)) bag.consume(IT_GREATBALL);
    bagOpen = true; bagShop = 2;
    step(2);
    tap(233, uiBagRowCenterY(r2));
    step(2);
    CHECK(forkData.st.coins == 200u - forkShopPrice(r2), "the menu's shop charges the list price for it (paid %u)",
          (unsigned)(200 - forkData.st.coins));
    bagOpen = false; bagShop = 0;
    step(2);
  }


  // ===================== the cafe =====================
  {
    // A creature with a favourite flavour: walk the attack IV until it has one.
    while (tasteLikes(tasteFromIVs(pet.ivAtk, pet.ivDef, pet.ivSpe, pet.ivHp, pet.shiny)) == FLAVOR_NONE)
      pet.ivAtk = (pet.ivAtk + 1) & 31;
    const uint8_t taste = tasteFromIVs(pet.ivAtk, pet.ivDef, pet.ivSpe, pet.ivHp, pet.shiny);
    const uint8_t like = tasteLikes(taste), hate = tasteDislikes(taste);
    gTown.tasteKey = 0; gTown.tasteTried = 0; gTown.treatsToday = 0;
    go("explore");
    tapPill(0);
    rested();
    step(2);
    tapHit(TWH_PLACE, TOWN_CAFE);
    step(80);
    CHECK(uiTownPlace() == TOWN_CAFE && !uiCafeMenu(), "in the cafe, the menu closed");
    int x, y, w, h, lx, ly, lw, lh;
    CHECK(uiTownHit(TWH_ORDER, 0, &x, &y, &w, &h) && w >= 94 && h >= 94, "the cafe has a finger-sized ORDER button");
    CHECK(uiTownHit(TWH_LEAVE, 0, &lx, &ly, &lw, &lh) && lw >= 94 && lh >= 94 && (lx >= x + w || lx + lw <= x),
          "LEAVE is beside ORDER");
    CHECK(!uiTownHit(TWH_TREAT, 0, &x, &y, &w, &h), "no treat rows while the menu is closed");
    tapHit(TWH_ORDER);
    step(2);
    CHECK(uiCafeMenu(), "ORDER opens the menu");
    bool rows = true, apart = true;
    int prevBot = -1;
    for (uint8_t f = 0; f < FLAVOR_COUNT; f++) {
      if (!uiTownHit(TWH_TREAT, f, &x, &y, &w, &h)) { rows = false; continue; }
      rows &= w >= 94 && h >= 94;
      apart &= y >= prevBot && y + h <= ly;
      prevBot = y + h;
    }
    CHECK(rows, "all five treats are rows at least a finger (94 px) each way");
    CHECK(apart, "the rows do not overlap each other or the buttons under them");
    CHECK(!uiTownOverflow(), "the menu's text fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");

    // No coins: the tap changes nothing, and the menu says why.
    forkData.st.coins = TOWN_TREAT_PRICE - 1;
    const uint8_t food0 = pet.fullness;
    tapHit(TWH_TREAT, like);
    step(2);
    CHECK(uiCafeMenu() && forkData.st.coins == TOWN_TREAT_PRICE - 1u && pet.fullness == food0 &&
              uiCafeLast().flavor == FLAVOR_NONE && townTasteTried(pet) == 0,
          "a treat it cannot pay for changes nothing and the menu stays open");

    // With coins: the favourite, by a tap on its row.
    forkData.st.coins = 100;
    pet.fullness = 20;
    tapHit(TWH_TREAT, like);
    step(2);
    CHECK(!uiCafeMenu() && forkData.st.coins == 100u - TOWN_TREAT_PRICE, "a paid treat closes the menu (paid %u)",
          (unsigned)(100 - forkData.st.coins));
    CHECK(uiCafeLast().flavor == like && uiCafeLast().like == TOWN_LIKE && uiCafeLast().found && pet.fullness > 20,
          "it ate its favourite, found it out, and is fuller");
    CHECK(townTasteKnown(pet) == like, "the favourite is known now");
    CHECK(!uiTownOverflow(), "the reaction fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");

    // Back closes the menu first, then the cafe.
    tapHit(TWH_ORDER);
    step(2);
    uiBackKey();
    step(2);
    CHECK(!uiCafeMenu() && uiTownPlace() == TOWN_CAFE, "Back closes the menu and stays in the cafe");
    uiBackKey();
    step(2);
    CHECK(townOnMap(), "Back again is the map");

    // Every language: the menu, the hint saying no coins, and each reaction
    // (loved and found, fine, disliked, past the cap) and the found chip.
    bool fit = true;
    rested();
    step(2);
    tapHit(TWH_PLACE, TOWN_CAFE);
    step(80);
    CHECK(uiTownPlace() == TOWN_CAFE, "back in the cafe for the language checks");
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      rested();
      const uint8_t meh = (uint8_t)((like + 1) % FLAVOR_COUNT == hate ? (like + 2) % FLAVOR_COUNT : (like + 1) % FLAVOR_COUNT);
      const uint8_t pick[4] = { like, meh, hate, like };
      for (int k = 0; k < 5; k++) {
        tapHit(TWH_ORDER);
        step(4);
        if (!uiCafeMenu()) { fit = false; printf("  language %d, step %d: the menu did not open (place %u, screen %s)\n", l, k, uiTownPlace(), scr()); }
        if (uiTownOverflow()) { fit = false; printf("  language %d, menu: \"%s\" does not fit\n", l, uiTownOverflow()); }
        if (k == 4) {   // the no-coins hint
          forkData.st.coins = 0;
          tapHit(TWH_TREAT, like);
          step(4);
          if (uiTownOverflow()) { fit = false; printf("  language %d, no coins: \"%s\" does not fit\n", l, uiTownOverflow()); }
          tapHit(TWH_ORDER);
          step(2);
          break;
        }
        forkData.st.coins = 100;
        gTown.tasteTried = 0;   // so the favourite is found again, and its chip drawn
        gTown.treatsToday = k == 3 ? TOWN_TREATS_DAY : 0;
        tapHit(TWH_TREAT, pick[k]);
        step(4);
        if (uiCafeLast().flavor != pick[k] || (k == 3) != uiCafeLast().capped) { fit = false; printf("  language %d: treat %d did not happen\n", l, k); }
        if (uiTownOverflow()) { fit = false; printf("  language %d, reaction %d: \"%s\" does not fit\n", l, k, uiTownOverflow()); }
      }
    }
    setLang(LANG_EN);
    CHECK(fit, "the menu, the no-coins hint and every reaction fit in all seven languages");
    uiBackKey();
    step(2);
  }

  // ===================== the park =====================
  {
    go("explore");
    tapPill(0);
    rested();
    gTown.playToday = 0;
    step(2);
    tapHit(TWH_PLACE, TOWN_PARK);
    step(80);
    CHECK(uiTownPlace() == TOWN_PARK, "in the park");
    int x, y, w, h, lx, ly, lw, lh, sx, sy, sw, sh;
    CHECK(uiTownHit(TWH_TRAIN, 0, &x, &y, &w, &h) && w >= 94 && h >= 94, "the park has a finger-sized TRAIN button");
    CHECK(uiTownHit(TWH_LEAVE, 0, &lx, &ly, &lw, &lh) && lw >= 94 && lh >= 94 && (lx >= x + w || lx + lw <= x),
          "LEAVE is beside TRAIN");
    CHECK(!uiTownOverflow(), "the park's text fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");
    int16_t who[TOWN_WANDER_MAX];
    const uint8_t n = uiParkWho(who);
    bool met = n >= 1, hits = true;
    for (uint8_t i = 0; i < n; i++) {
      met &= townMet(who[i]);
      hits &= uiTownHit(TWH_WANDER, i, &x, &y, &w, &h) && w >= 94 && h >= 94;
    }
    CHECK(met, "%u wanderer(s) out, each on the MET list", n);
    CHECK(hits, "each wanderer is a finger-sized target");
    int16_t now[TOWN_WANDER_MAX];
    const uint8_t n2 = townWanderersNow(pet, now);
    CHECK(n2 == n && !memcmp(now, who, n * sizeof(int16_t)), "the screen shows exactly townWanderersNow()");

    // A flick throws the ball: the finger is the park's, not a swipe.
    uiParkScene(&sx, &sy, &sw, &sh);
    const int gx = sx + 60, gy = sy + sh - 60;   // on the grass, clear of the wanderers
    const int tile0 = uiTileIndex();
    const uint8_t joy0 = pet.joy;
    const uint32_t f0 = gTown.fetches;
    down(gx, gy);
    g_touchX = gx + 120; step(2);
    g_touchX = gx + 260; g_touchY = gy - 40; step(2);
    up();
    CHECK(uiParkBusy(), "a flick throws the ball");
    CHECK(townOpen && uiTownPlace() == TOWN_PARK && uiTileIndex() == tile0, "...and is not a swipe along the tabs (%s)", scr());
    CHECK(gTown.fetches == f0 && pet.joy == joy0, "nothing counts until the ball is back");
    // A second throw while it is out does nothing.
    tap(gx, gy);
    step(250);
    CHECK(!uiParkBusy() && uiParkPlayed() && gTown.fetches == f0 + 1, "the pet brings it back, and that is one fetch");
    CHECK(pet.joy == joy0 + TOWN_PLAY_JOY && uiParkLast().joy == TOWN_PLAY_JOY, "the fetch gave its joy (+%u)", pet.joy - joy0);
    CHECK(!uiTownOverflow(), "the fetch's line fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");

    // A tap on the grass throws it there.
    tap(gx + 200, gy);
    CHECK(uiParkBusy(), "a tap on the grass throws too");
    step(250);
    CHECK(gTown.fetches == f0 + 2, "...and it comes back");

    // A wanderer tapped is greeted: no throw, nothing given.
    const uint8_t joy1 = pet.joy;
    tapHit(TWH_WANDER, 0);
    step(2);
    CHECK(uiParkGreeted() == 0 && !uiParkBusy() && pet.joy == joy1 && gTown.fetches == f0 + 2,
          "a wanderer tapped is greeted, and nothing else happens");

    // Too tired to run: a throw is refused and nothing changes.
    pet.energy = TOWN_PLAY_ENERGY - 1;
    step(2);
    tap(gx, gy);
    step(2);
    CHECK(!uiParkBusy() && gTown.fetches == f0 + 2 && pet.joy == joy1, "too tired: the ball stays put");
    rested();

    // TRAIN: upstream's training menu over the park, and back to the park.
    tapHit(TWH_TRAIN);
    step(2);
    CHECK(!strcmp(scr(), "train") && townOpen, "TRAIN opens the training menu (%s)", scr());
    uiBackKey();
    step(2);
    CHECK(!strcmp(scr(), "town") && uiTownPlace() == TOWN_PARK, "back from it is the park (%s)", scr());
    tapHit(TWH_TRAIN);
    step(2);
    tap(233, uiTrainRowTop(0) + uiTrainRowH() / 2 + uiTouchOy());
    step(2);
    CHECK(!strcmp(scr(), "minigame") && townOpen, "a row of it starts a game over the park (%s)", scr());
    uiBackKey();
    step(4);
    CHECK(!strcmp(scr(), "town") && uiTownPlace() == TOWN_PARK, "leaving the game is the park again (%s)", scr());

    // Every language: the hint and MET chip, each line -- a fetch, past the
    // cap, too tired, a greeting and a warm one -- and the buttons.
    bool fit = true;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (int k = 0; k < 4; k++) {
        rested();
        gTown.playToday = k == 1 ? TOWN_PLAY_DAY : 0;
        if (k == 2) pet.energy = TOWN_PLAY_ENERGY - 1;
        if (k == 3) { tapHit(TWH_WANDER, 0); step(4); }
        else { tap(gx, gy); step(250); }
        if (uiTownOverflow()) { fit = false; printf("  language %d, line %d: \"%s\" does not fit\n", l, k, uiTownOverflow()); }
      }
      // Fresh in, so the hint shows.
      rested();
      tapHit(TWH_LEAVE);
      step(2);
      tapHit(TWH_PLACE, TOWN_PARK);
      step(80);
      if (uiTownOverflow()) { fit = false; printf("  language %d, hint: \"%s\" does not fit\n", l, uiTownOverflow()); }
    }
    // The longest species name, greeted both ways, in every language: two
    // lines of the 230 px bubble hold 34 characters.
    const char *longest = "";
    for (int16_t d = 1; d <= DEX_COUNT; d++)
      if (strlen(DEX_TBL[d].name) > strlen(longest)) longest = DEX_TBL[d].name;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (int warm = 0; warm < 2; warm++) {
        char b[96];
        snprintf(b, sizeof(b), FT(warm ? FS_PARK_SAY_PAL_FMT : FS_PARK_SAY_HI_FMT), longest);
        if (strlen(b) > 34) { fit = false; printf("  language %d: \"%s\" is longer than two lines of the bubble\n", l, b); }
      }
    }
    setLang(LANG_EN);
    CHECK(fit, "the park's hint, MET chip, buttons and every line fit in all seven languages");
    rested();
    uiBackKey();
    step(2);
  }

  // ===================== the Pokemon Center =====================
  {
    go("explore");
    tapPill(0);
    rested();
    forkData.st.coins = 0;
    forkData.st.medicine = 0;
    gTown.cureDay = 0;
    step(2);
    tapHit(TWH_PLACE, TOWN_CENTER);
    step(80);
    CHECK(uiTownPlace() == TOWN_CENTER, "in the Center");
    int x, y, w, h, lx, ly, lw, lh;
    CHECK(!uiTownHit(TWH_CURE, 0, &x, &y, &w, &h), "a healthy pet is offered no CURE");
    CHECK(uiTownHit(TWH_LEAVE, 0, &lx, &ly, &lw, &lh) && lw > 400, "and LEAVE takes the whole width");
    CHECK(!uiTownOverflow(), "the Center's text fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");

    // sick, with no medicine and no coins: the dead end the Center closes
    forkData.st.sickKey = forkCreatureKey(pet);
    step(4);
    CHECK(uiTownHit(TWH_CURE, 0, &x, &y, &w, &h) && w >= 94 && h >= 94, "sick, a finger-sized CURE appears");
    CHECK(uiTownHit(TWH_LEAVE, 0, &lx, &ly, &lw, &lh) && (lx >= x + w || lx + lw <= x), "beside LEAVE");
    char want[96];
    snprintf(want, sizeof(want), FT(FS_NURSE_SICK_FREE), DEX_TBL[pet.speciesId].name);
    CHECK(!strcmp(uiNurseLine(), want), "the nurse says today's cure is free");
    tapHit(TWH_CURE);
    step(4);
    CHECK(!forkSick(pet) && forkData.st.medicine == 0 && forkData.st.coins == 0,
          "CURE cures it with no medicine and no coins");
    CHECK(!uiTownHit(TWH_CURE, 0, &x, &y, &w, &h), "and CURE goes away");
    snprintf(want, sizeof(want), FT(FS_NURSE_CURED), DEX_TBL[pet.speciesId].name);
    CHECK(!strcmp(uiNurseLine(), want), "the nurse says it is better");

    // sick again the same day, still broke: refused, and told why
    forkData.st.sickKey = forkCreatureKey(pet);
    step(4);
    tapHit(TWH_CURE);
    step(4);
    CHECK(forkSick(pet) && !strcmp(uiNurseLine(), FT(FS_NURSE_NOCOINS)), "a second cure without coins is refused, and she says why");
    forkData.st.coins = TOWN_CURE_PRICE;
    tapHit(TWH_CURE);
    step(4);
    CHECK(!forkSick(pet) && forkData.st.coins == 0, "with the price it cures");

    // every nurse line, the check-up card and CURE, with the longest name, in every language
    strcpy(pet.nick, "WWWWWWWWWWW");
    bool fit = true;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (int k = 0; k < 9; k++) {
        rested();
        pet.joy = 80;
        gTown.cureDay = 0;
        forkData.st.coins = 0;
        if (k == 1) pet.fullness = 0;
        if (k == 2) pet.hygiene = 0;
        if (k == 3) pet.energy = 0;
        if (k == 4) pet.joy = 0;
        if (k == 5 || k == 6) forkData.st.sickKey = forkCreatureKey(pet);
        if (k == 6) gTown.cureDay = townDayOf(pet) + 1;   // the free one is used: the paid line
        step(6);
        if (k == 7 || k == 8) {   // cured; then sick again and broke
          forkData.st.sickKey = forkCreatureKey(pet);
          step(4);
          tapHit(TWH_CURE);
          if (k == 8) { forkData.st.sickKey = forkCreatureKey(pet); step(4); tapHit(TWH_CURE); }
        }
        pet.careMistakes = 9;
        step(6);
        if (uiTownOverflow()) { fit = false; printf("  language %d, case %d: \"%s\" does not fit\n", l, k, uiTownOverflow()); }
      }
    }
    setLang(LANG_EN);
    pet.nick[0] = 0;
    pet.careMistakes = 0;
    rested();
    CHECK(fit, "every nurse line, the check-up and CURE fit in all seven languages");
    uiBackKey();
    step(2);
  }

  // ===================== the stamp card =====================
  {
    const uint8_t S_STAMPS = scrId("stamps"), S_MEDALS = scrId("medals"), S_PLAYER = scrId("player");
    go("player");
    CHECK(uiSubTabIndexOf(S_PLAYER) == 0 && uiSubTabIndexOf(S_MEDALS) == 1 && uiSubTabIndexOf(S_STAMPS) == 2,
          "the PLAYER tab's pills are PLAYER | MEDALS | STAMPS");
    tapPill(uiSubTabIndexOf(S_STAMPS));
    step(2);
    CHECK(stampsOpen && !medalsOpen && !playerOpen && !strcmp(scr(), "stamps"), "STAMPS opens the card (%s)", scr());
    CHECK(uiTileIndex() == uiTileNamed("medals") && uiSubTabsFor(uiCurrentScreen()),
          "it counts as the medals' stop and keeps the pills");
    tapPill(uiSubTabIndexOf(S_MEDALS));
    CHECK(medalsOpen && !stampsOpen, "MEDALS leaves it (%s)", scr());
    tapPill(uiSubTabIndexOf(S_STAMPS));
    step(2);
    // a stamp: its line names it with its progress
    const uint32_t v0 = gTown.visits[TOWN_CENTER];
    gTown.visits[TOWN_CENTER] = 4;
    step(2);
    CHECK(tapHit(TWH_STAMP, TOWN_CENTER * TOWN_STAMP_ROW + 1) && uiStampSel() == TOWN_CENTER * TOWN_STAMP_ROW + 1,
          "a stamp takes its tap (%u, %s)", uiStampSel(), scr());
    step(2);
    CHECK(!uiTownOverflow(), "its line fits (%s)", uiTownOverflow() ? uiTownOverflow() : "");
    CHECK(tapHit(TWH_STAMPHAT, TOWN_PARK) && uiStampSel() == TOWN_STAMPS + TOWN_PARK, "a row's hat takes its tap");
    gTown.visits[TOWN_CENTER] = v0;
    // the map's count opens it as well
    go("explore");
    tapPill(0);
    step(2);
    CHECK(townOnMap() && tapHit(TWH_STAMPS), "the map has a stamp count to tap");
    step(2);
    CHECK(stampsOpen && !townOpen && !strcmp(scr(), "stamps"), "it opens the stamp card (%s)", scr());
    // every line, in every language
    bool fit = true;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (int k = 0; k < TOWN_STAMPS + TOWN_PLACES + 1; k++) {
        if (k < TOWN_STAMPS) tapHit(TWH_STAMP, k);
        else if (k < TOWN_STAMPS + TOWN_PLACES) tapHit(TWH_STAMPHAT, k - TOWN_STAMPS);
        step(2);
        if (uiTownOverflow()) { fit = false; printf("  language %d, line %d: \"%s\" does not fit\n", l, k, uiTownOverflow()); }
      }
    }
    setLang(LANG_EN);
    CHECK(fit, "every stamp's line, every hat's and the hint fit in all seven languages");
    uiBackKey();
    step(2);
    CHECK(!stampsOpen && !strcmp(scr(), "main"), "Back leaves it for the pet (%s)", scr());
  }

  // ===================== friends (phase 8) =====================
  {
    rested();
    friendsClear();
    go("explore");
    tapPill(0);
    step(2);
    CHECK(townOnMap() && tapHit(TWH_FRIENDS), "the map has a friend count to tap");
    step(2);
    CHECK(uiTownFriends() && !strcmp(scr(), "town"), "it opens the friend list, a level under the map (%s)", scr());
    bool fit = true;
    for (int l = 0; l < LANG_COUNT; l++) {   // empty: where friends come from
      setLang((Lang)l);
      step(2);
      if (uiTownOverflow()) { fit = false; printf("  language %d, empty list: \"%s\" does not fit\n", l, uiTownOverflow()); }
    }
    setLang(LANG_EN);
    uiBackKey();
    step(2);
    CHECK(townOnMap(), "Back from it is the map");

    // Met in the link room: the room's poll keeps the card. Your own is not a friend.
    const uint32_t day = pet.lastSeenEpoch / 86400;
    const uint32_t me = forkRaidPlayer();
    int16_t johto = 0;
    for (int16_t d = 152; d <= DEX_COUNT && !johto; d++) if (regionOfDex(d) == 1 && speciesHasArt(d)) johto = d;
    for (uint32_t i = 0; i < 9; i++) {
      TrainerCard c;
      cardDefaultLook(c, (uint8_t)(i % TRAINER_BODIES));
      c.tid = 7000 + i * 31;
      snprintf(c.name, sizeof(c.name), "PAL%u", (unsigned)i);
      c.lead = i ? 25 : johto;
      friendMeet(c, me, day - 9 + i);
    }
    TrainerCard own = forkCardMine(pet);
    friendMeet(own, me, day);
    // ...and the loop keeps whoever the link room and a raid hold, on its own
    {
      TrainerCard c;
      cardDefaultLook(c, 2);
      c.tid = 0xC0FFEEu;
      snprintf(c.name, sizeof(c.name), "LINKY");
      c.lead = 25;
      gPvp.state = PVP_LOBBY;
      gPvp.peer.card = c;
      step(1);
      gPvp.state = PVP_OFF;
      gPvp.peer.card = TrainerCard();
      const int16_t k = friendFind(0xC0FFEEu);
      CHECK(k >= 0 && friendAt(k)->card.lead == 25, "a trainer in the link room's lobby becomes a friend");
      c.tid = 0xBEEFu;
      snprintf(c.name, sizeof(c.name), "RAIDY");
      gRaid.state = RNET_IN;
      gRaid.cards[1] = c;
      gRaid.cards[0] = own;
      step(1);
      gRaid.state = RNET_OFF;
      gRaid.cards[0] = gRaid.cards[1] = TrainerCard();
      CHECK(friendFind(0xBEEFu) >= 0 && friendFind(own.tid) < 0, "so does one at a raid's table, and never your own seat");
      // keep the nine below: drop these two
      friendsClear();
      for (uint32_t i = 0; i < 9; i++) {
        TrainerCard d;
        cardDefaultLook(d, (uint8_t)(i % TRAINER_BODIES));
        d.tid = 7000 + i * 31;
        snprintf(d.name, sizeof(d.name), "PAL%u", (unsigned)i);
        d.lead = i ? 25 : johto;
        friendMeet(d, me, day - 9 + i);
      }
    }
    CHECK(friendsCount() == 9, "nine met, and never your own card (%u)", (unsigned)friendsCount());
    tapHit(TWH_FRIENDS);
    step(2);
    uint8_t pages = 0;
    const uint8_t per = uiFriendsPerPage();
    CHECK(per >= 3, "at least three friends a page (%u)", per);
    onRim(1);
    step(2);
    CHECK(uiTownFriends() && uiFriendsPage() == (per < 9 ? 1 : 0), "the rim pages the list, which stays open (page %u)", uiFriendsPage());
    onRim(-1);
    step(2);
    CHECK(uiFriendsPage() == 0, "and back");
    (void)pages;
    // the newest is first: PAL8; its row opens its card
    uint8_t order[FRIENDS_MAX];
    friendsOrder(order);
    CHECK(tapHit(TWH_FRIEND, order[0]), "the first row has a tap");
    step(2);
    CHECK(tcardOpen && !strcmp(uiTcardName(), "PAL8") && !strcmp(scr(), "tcard"), "it opens that friend's card (%s, %s)",
          uiTcardName(), scr());
    uiBackKey();
    step(2);
    CHECK(!tcardOpen && uiTownFriends(), "Back closes the card onto the list (%s)", scr());
    for (int l = 0; l < LANG_COUNT; l++) {   // the plate and the rows
      setLang((Lang)l);
      step(2);
      if (uiTownOverflow()) { fit = false; printf("  language %d, list: \"%s\" does not fit\n", l, uiTownOverflow()); }
    }
    setLang(LANG_EN);
    uiBackKey();
    step(2);

    // A friend's pet visits the park on some days: step the clock to one. The
    // pet's own reading moves with it, so no offline catch-up runs.
    const uint32_t e0 = rtcEpoch();
    uint32_t e = e0;
    for (int k = 0; k < 40 && friendVisitor(e / 86400) < 0; k++) e += 86400;
    rtcSetEpoch(e);
    pet.lastSeenEpoch = e;
    const int16_t v = friendVisitor(e / 86400);
    rested();
    step(2);   // the map's frame, under the new day
    tapHit(TWH_PLACE, TOWN_PARK);
    step(80);
    CHECK(uiTownPlace() == TOWN_PARK, "in the park");
    CHECK(v >= 0 && uiParkFriend() == v, "the day's visitor is in the park (%d, %d)", v, uiParkFriend());
    const uint16_t p0 = friendAt(v)->points;
    CHECK(tapHit(TWH_VISITOR), "the visitor has a tap");
    step(4);
    CHECK(uiParkFriendFun() && friendAt(v)->points == p0 + 1, "playing with it raises the friendship (%u)", friendAt(v)->points);
    tapHit(TWH_VISITOR);
    step(4);
    CHECK(!uiParkFriendFun() && friendAt(v)->points == p0 + 1, "but only once a day");
    // every line the pet says about a visitor, with the longest name, fits
    const char *longest = "";
    for (int16_t d = 1; d <= DEX_COUNT; d++)
      if (strlen(DEX_TBL[d].name) > strlen(longest)) longest = DEX_TBL[d].name;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (const FStrId id : { FS_FRIEND_VISIT_FMT, FS_FRIEND_AGAIN_FMT, FS_FRIEND_FUN_FMT }) {
        char b[96];
        snprintf(b, sizeof(b), FT(id), longest);
        if (strlen(b) > 34) { fit = false; printf("  language %d: \"%s\" is longer than the bubble\n", l, b); }
      }
      if (strlen(FT(FS_FRIEND_DONE)) > 34) { fit = false; printf("  language %d: \"%s\"\n", l, FT(FS_FRIEND_DONE)); }
      step(2);
      if (uiTownOverflow()) { fit = false; printf("  language %d, park: \"%s\" does not fit\n", l, uiTownOverflow()); }
    }
    setLang(LANG_EN);
    CHECK(fit, "the friend list, its empty lines and the visitor's lines fit in all seven languages");
    // a day with no visitor has nobody there
    tapHit(TWH_LEAVE);
    step(2);
    for (int k = 0; k < 40 && friendVisitor(e / 86400) >= 0; k++) e += 86400;
    rtcSetEpoch(e);
    pet.lastSeenEpoch = e;
    rested();
    step(2);
    tapHit(TWH_PLACE, TOWN_PARK);
    step(80);
    int hx, hy, hw, hh;
    CHECK(uiTownPlace() == TOWN_PARK && uiParkFriend() < 0 && !uiTownHit(TWH_VISITOR, 0, &hx, &hy, &hw, &hh),
          "a day without a visitor has nobody to tap");
    tapHit(TWH_LEAVE);
    step(2);
    rtcSetEpoch(e0);
    pet.lastSeenEpoch = e0;
    friendsClear();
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
