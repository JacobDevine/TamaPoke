// The Town, phase 9: a LIVE VISIT through the real sketch (fork_townui.h),
// against a second phone that is a VisitNet in this process. The transport is
// faked at gForkHost, where the app plugs phone_net.cpp in, so everything the
// sketch does -- the friend list's VISIT, the lobby, the park with a friend in
// it, throws both ways, gifts both ways, leaving -- runs exactly as on a phone.
//
// A fresh harness rather than more of townscreen_test: that one leaves the
// pet, the park and the friend list in whatever state its last section did.
#include "Arduino.h"
#include <vector>
#include <deque>
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "fork.h"
#include "fork_town.h"
#include "fork_friends.h"
#include "fork_visit.h"
#include "fork_pvp.h"
#include "fork_raidnet.h"
#include "fork_townhit.h"
#include "fork_i18n.h"
#include "link.h"
#include "dex.h"
#include "i18n.h"
#include <string.h>

uint32_t g_seed = 0x7151;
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
extern bool gPanelRound, townOpen;
const char *uiTownOverflow();
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int uiTileNamed(const char *n);
void uiTileGo(int i);
void uiSubTabRect(int k, int *x, int *y, int *w, int *h);
void uiBackKey();
bool uiTownHit(uint8_t id, uint8_t arg, int *x, int *y, int *w, int *h);
uint8_t uiTownPlace();
bool townOnMap();
bool uiParkBusy();
bool uiParkPlayed();
void uiParkScene(int *x, int *y, int *w, int *h);
bool uiTownFriends();
uint32_t forkRaidPlayer();
uint32_t rtcEpoch();
int16_t uiParkFriend();
bool uiTownVisit();
bool uiGiftMenu();
int16_t uiVisitFriend();
const char *uiVisitLine();
const TownTreat &uiVisitAte();
uint8_t uiParkRunner();

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

// --- the friend's phone, and the wire between ---------------------------------------
static VisitNet F;                       // the friend
static const uint32_t F_TID = 0xF00Du;
static std::deque<std::vector<uint8_t>> toMe, toF;
static bool gOpen = false, gAimed = false, gNetOn = true;
static int fEaten = 0, fPaid = 0;
static uint8_t fReaction = TOWN_LIKE;
static uint32_t fNow = 1000;

static void sendToF(void *, const uint8_t *b, uint8_t n) { if (gAimed) toF.emplace_back(b, b + n); }
static void sendToMe(void *, const uint8_t *b, uint8_t n) { toMe.emplace_back(b, b + n); }
static void fakeRole(bool, const char *, uint8_t) {}
static bool fakeVisitBegin(VisitNet *v) {
  if (!gNetOn) return false;
  gOpen = true; gAimed = false;
  toMe.clear(); toF.clear();
  v->send = sendToF; v->ctx = nullptr;
  return true;
}
// the socket's lock: let in, then aimed (phone_net.cpp's netVisitPoll())
static void fakeVisitPoll() {
  while (!toMe.empty()) {
    std::vector<uint8_t> b = toMe.front();
    toMe.pop_front();
    const uint8_t before = gVisit.state;
    gVisit.onPacket(b.data(), (uint8_t)b.size());
    if (!gAimed && before == VISIT_LOOKING && gVisit.state != VISIT_LOOKING) gAimed = true;
  }
}
static void fakeVisitEnd() { gOpen = false; gAimed = false; }
static uint8_t fakeHosts(ForkNetHost *out, uint8_t max) {
  // the friend, a stranger, and this phone itself: only the first may be offered
  const char *names[3] = { "", "V-0000abcd", "" };
  static char f[16], me[16];
  visitNameFor(F_TID, f);
  visitNameFor(forkRaidPlayer(), me);
  names[0] = f; names[2] = me;
  uint8_t n = 0;
  for (int i = 0; i < 3 && n < max; i++, n++) {
    snprintf(out[n].name, sizeof(out[n].name), "%s", names[i]);
    snprintf(out[n].addr, sizeof(out[n].addr), "10.0.0.%d:47474", i + 2);
  }
  return n;
}
static char gJoined[32] = "";
static bool fakeJoin(const char *a) { snprintf(gJoined, sizeof(gJoined), "%s", a); gAimed = true; return true; }
static bool fakeTargeted() { return gAimed; }
static bool fakeLocked() { return gAimed; }
static bool fakeMyAddr(char *out, uint8_t n) { snprintf(out, n, "10.0.0.9"); return true; }
static bool fKnown(void *, uint32_t tid) { return tid == forkRaidPlayer(); }
static uint8_t fEat(void *, uint8_t, const TrainerCard &) { fEaten++; return fReaction; }
static void fPaidHook(void *, uint8_t, uint8_t) { fPaid++; }

static void fStep() {
  fNow += 20;
  while (!toF.empty()) {
    std::vector<uint8_t> b = toF.front();
    toF.pop_front();
    F.onPacket(b.data(), (uint8_t)b.size());
  }
  F.tick(fNow);
}
static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); fStep(); }
}
static void down(int x, int y) { g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3); }
static void up() { g_touchDown = false; emuFireInterrupt(); step(3); }
static void tap(int x, int y) { down(x, y); up(); }
static void fakeBackup() {}
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }
static void go(const char *tile) { uiTileGo(uiTileNamed(tile)); step(4); }
static bool hit(uint8_t id, uint8_t arg = 0) { int x, y, w, h; return uiTownHit(id, arg, &x, &y, &w, &h); }
static bool tapHit(uint8_t id, uint8_t arg = 0) {
  int x, y, w, h;
  if (!uiTownHit(id, arg, &x, &y, &w, &h)) return false;
  tap(x + w / 2, y + h / 2);
  return true;
}
static void rested() {
  pet.sleeping = false;
  pet.ceremony = CER_NONE;
  pet.fullness = 40;
  pet.hygiene = 80;
  pet.energy = 90;
  pet.joy = 20;
  forkData.st.expKey = forkData.st.sickKey = 0;
}
static void openFriendList() {
  go("explore");
  int x, y, w, h;
  uiSubTabRect(0, &x, &y, &w, &h);   // TOWN
  tap(x + w / 2, y + h / 2);
  step(2);
  tapHit(TWH_FRIENDS);
  step(2);
}
static void friendLooks() {
  F.reset();
  F.send = sendToMe; F.ctx = nullptr;
  F.known = fKnown; F.eat = fEat; F.paid = fPaidHook;
  TrainerCard c;
  cardDefaultLook(c, 2);
  c.tid = F_TID;
  snprintf(c.name, sizeof(c.name), "FERNANDA");
  c.lead = 25;   // PIKACHU
  F.setCard(c);
  F.look(F_TID, 0x5E55u + fNow);
  F.setCanPlay(true);
}
// The park's grass at `pct` across, for a tap that throws there.
static void tapGrass(int pct) {
  int x, y, w, h;
  uiParkScene(&x, &y, &w, &h);
  tap(x + w * pct / 100, y + h * 68 / 100 + 24);
}
static void waitBall() { for (int i = 0; i < 400 && uiParkBusy(); i++) step(1, 25); step(2); }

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
  rested();
  friendsClear();
  const uint32_t me = forkRaidPlayer();
  const uint32_t day = (rtcEpoch() ? rtcEpoch() : pet.lastSeenEpoch) / 86400;
  {
    TrainerCard c;
    cardDefaultLook(c, 2);
    c.tid = F_TID;
    snprintf(c.name, sizeof(c.name), "FERNANDA");
    c.lead = 1;   // a snapshot from when they met: BULBASAUR then
    friendMeet(c, me, day - 3);
  }
  const int16_t fi = friendFind(F_TID);
  CHECK(fi >= 0, "the friend is on the list");

  // ===================== no network, no VISIT =====================
  openFriendList();
  CHECK(uiTownFriends() && !hit(TWH_VISIT), "with no phone transport the list has no VISIT (%s)", scr());

  gForkHost.netRole = fakeRole;
  gForkHost.visitBegin = fakeVisitBegin;
  gForkHost.visitPoll = fakeVisitPoll;
  gForkHost.visitEnd = fakeVisitEnd;
  gForkHost.netHosts = fakeHosts;
  gForkHost.netJoin = fakeJoin;
  gForkHost.netTargeted = fakeTargeted;
  gForkHost.netLocked = fakeLocked;
  gForkHost.netMyAddress = fakeMyAddr;
  openFriendList();   // drawn afresh, now that the phone can visit
  {
    int x, y, w, h;
    CHECK(uiTownHit(TWH_VISIT, 0, &x, &y, &w, &h) && h >= 94 && w >= 94, "with one, VISIT is a finger-sized button");
  }

  // ===================== asleep: greyed, and refused =====================
  pet.sleeping = true;
  openFriendList();
  CHECK(hit(TWH_VISIT), "asleep, VISIT is still drawn (greyed, saying why)");
  tapHit(TWH_VISIT);
  step(2);
  CHECK(uiTownFriends() && !forkVisitIsOpen(), "asleep, VISIT is refused and the list stays");
  rested();
  step(2);

  // ===================== the lobby =====================
  friendLooks();
  CHECK(tapHit(TWH_VISIT), "VISIT has a tap");
  step(3);
  CHECK(uiTownVisit() && forkVisitIsOpen() && gVisit.state == VISIT_LOOKING && !strcmp(scr(), "town"),
        "it opens the lobby, the socket open and looking (%s)", scr());
  CHECK(hit(TWH_VCALL, (uint8_t)fi) && hit(TWH_VADDR), "the friend found nearby is listed to call, and ADDRESS is there");
  {
    int n = 0;
    for (int a = 0; a < FRIENDS_MAX; a++) n += hit(TWH_VCALL, (uint8_t)a);
    CHECK(n == 1, "only the friend: never a stranger, never this phone itself (%d rows)", n);
  }
  bool fit = true;
  for (int l = 0; l < LANG_COUNT; l++) {
    setLang((Lang)l);
    step(2);
    if (uiTownOverflow()) { fit = false; printf("  language %d, lobby: \"%s\" does not fit\n", l, uiTownOverflow()); }
  }
  setLang(LANG_EN);

  // ===================== calling: both in the park =====================
  const uint16_t p0 = friendAt(fi)->points;
  tapHit(TWH_VCALL, (uint8_t)fi);
  step(10);
  CHECK(!strcmp(gJoined, "10.0.0.2:47474"), "the call goes to the friend's address (%s)", gJoined);
  CHECK(gVisit.state == VISIT_ON && F.state == VISIT_ON, "the friend answers: both phones are in the visit");
  CHECK(uiTownPlace() == TOWN_PARK && uiVisitFriend() == fi && uiParkFriend() == fi,
        "the lobby turns into the park, with the friend in it (%u, %d)", uiTownPlace(), uiParkFriend());
  CHECK(friendAt(fi)->card.lead == 25, "and their card is refreshed: the pet they have NOW (%d)", friendAt(fi)->card.lead);
  CHECK(hit(TWH_GIFT) && !hit(TWH_TRAIN) && hit(TWH_VISITOR), "the park offers GIFT instead of TRAIN, and their pet to tap");

  // ===================== throws =====================
  {
    tapGrass(80);
    step(2);
    CHECK(uiParkBusy() && uiParkRunner() == 1, "my first throw: both can play, so the friend's pet runs first");
    VisitThrow t;
    step(4);
    CHECK(F.takeThrow(&t) && t.fetch == VISIT_FETCH_OTHER, "...and the friend's phone is told it is THEIR pet's fetch");
    waitBall();
    CHECK(!uiParkPlayed() && friendAt(fi)->points == p0 + FRIEND_LIVE_POINTS,
          "it brought the ball: no fetch for mine, and the friendship rises by the live amount (%u)", friendAt(fi)->points);
    tapGrass(70);
    step(2);
    CHECK(uiParkBusy() && uiParkRunner() == 0, "the next throw is my pet's turn");
    step(4);
    CHECK(F.takeThrow(&t) && t.fetch == VISIT_FETCH_THROWER, "...told as the thrower's own");
    waitBall();
    CHECK(uiParkPlayed(), "my pet's fetch counts as a fetch");
    CHECK(friendAt(fi)->points == p0 + FRIEND_LIVE_POINTS, "the friendship rose once today, not per throw");
    F.throwBall(500, 10, 80, VISIT_FETCH_OTHER);   // the friend throws for MY pet
    step(6);
    CHECK(uiParkBusy() && uiParkRunner() == 0, "the friend's throw for my pet: mine runs");
    waitBall();
    F.throwBall(300, 10, 80, VISIT_FETCH_THROWER);   // ...and for theirs
    step(6);
    CHECK(uiParkBusy() && uiParkRunner() == 1, "the friend's throw for their own: theirs runs");
    waitBall();
  }

  // ===================== gifts =====================
  {
    const uint32_t c0 = forkData.st.coins = 100;
    CHECK(tapHit(TWH_GIFT) && (step(2), uiGiftMenu()), "GIFT opens the menu over the park");
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      step(2);
      if (uiTownOverflow()) { fit = false; printf("  language %d, gift menu: \"%s\" does not fit\n", l, uiTownOverflow()); }
    }
    setLang(LANG_EN);
    {
      // the chalkboard's title, over the grass: a tap there is the menu's, never a throw
      int x, y, w, h;
      uiParkScene(&x, &y, &w, &h);
      (void)h;
      tap(x + w / 3, y + 30);
      CHECK(uiGiftMenu() && !uiParkBusy(), "a tap on the open menu never throws the ball under it");
    }
    CHECK(tapHit(TWH_GIFTROW, FLAVOR_SWEET), "a flavour row has a tap");
    step(12);
    CHECK(!uiGiftMenu() && fEaten == 1 && fPaid == 0, "the friend's pet eats it, on the friend's phone");
    CHECK(forkData.st.coins == c0 - TOWN_TREAT_PRICE && !gVisit.giftPending(), "and I pay for it once, when it was eaten (%lu)",
          (unsigned long)forkData.st.coins);
    CHECK(strstr(uiVisitLine(), "PIKACHU") && strstr(uiVisitLine(), "loved"), "my pet says how theirs took it (%s)", uiVisitLine());
    step(20);
    CHECK(forkData.st.coins == c0 - TOWN_TREAT_PRICE, "never paid twice");
    fReaction = VISIT_GIFT_REFUSED;
    tapHit(TWH_GIFT); step(2);
    tapHit(TWH_GIFTROW, FLAVOR_DRY);
    step(12);
    CHECK(forkData.st.coins == c0 - TOWN_TREAT_PRICE && strstr(uiVisitLine(), "can't"),
          "a gift their pet could not eat costs nothing (%s)", uiVisitLine());
    fReaction = TOWN_LIKE;
    forkData.st.coins = 5;
    tapHit(TWH_GIFT); step(2);
    tapHit(TWH_GIFTROW, FLAVOR_DRY);
    step(4);
    CHECK(uiGiftMenu() && !gVisit.giftPending() && forkData.st.coins == 5, "with too few coins, nothing is sent");
    uiBackKey(); step(2);
    CHECK(!uiGiftMenu() && uiTownPlace() == TOWN_PARK && forkVisitIsOpen(), "Back closes the menu, not the visit");
    // their gift for my pet: eaten here by its own taste, free
    forkData.st.coins = 50;
    const uint8_t full0 = pet.fullness;
    F.gift(FLAVOR_SPICY);
    step(12);
    CHECK(uiVisitAte().flavor == FLAVOR_SPICY && pet.fullness > full0 && forkData.st.coins == 50,
          "the friend's gift: my pet eats it, and nothing is taken from me (food %u -> %u)", full0, pet.fullness);
    CHECK(strstr(uiVisitLine(), "FERNANDA"), "my pet says who it was from (%s)", uiVisitLine());
    CHECK(F.takeGiftDone(nullptr, nullptr) && fPaid == 1, "and the friend's phone hears it was eaten, and pays");
    // every gift line fits the bubble with the longest species and name
    const char *longest = "";
    for (int16_t d = 1; d <= DEX_COUNT; d++)
      if (strlen(DEX_TBL[d].name) > strlen(longest)) longest = DEX_TBL[d].name;
    for (int l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (const FStrId id : { FS_VISIT_LOVED_FMT, FS_VISIT_ATE_FMT, FS_VISIT_YUCK_FMT, FS_VISIT_CANT_FMT,
                               FS_VISIT_FROM_FMT, FS_VISIT_GONE_FMT }) {
        char b[96];
        snprintf(b, sizeof(b), FT(id), longest);
        if (strlen(b) > 34) { fit = false; printf("  language %d: \"%s\" is longer than the bubble\n", l, b); }
      }
      for (const FStrId id : { FS_VISIT_CALLING_FMT, FS_VISIT_NOANSWER_FMT, FS_VISIT_GIFT_HINT_FMT }) {
        char b[96];
        snprintf(b, sizeof(b), FT(id), "ABCDEFGHIJK");
        if (strlen(b) > 34) { fit = false; printf("  language %d: \"%s\" does not fit the line\n", l, b); }
      }
      step(2);
      if (uiTownOverflow()) { fit = false; printf("  language %d, park: \"%s\" does not fit\n", l, uiTownOverflow()); }
    }
    setLang(LANG_EN);
  }

  // ===================== one socket =====================
  {
    Link lan;
    gForkHost.pvpBegin = [](Link *, PvpNet *) { return true; };
    CHECK(!forkPvpHost(lan, "ME") && gForkNetFail == NETFAIL_VISIT, "BATTLE & TRADE is refused while a visit holds the link");
    gForkHost.pvpBegin = nullptr;
  }

  // ===================== the friend goes home =====================
  F.leave();
  step(12);
  CHECK(!forkVisitIsOpen() && uiTownPlace() == TOWN_PARK && uiParkFriend() < 0 && strstr(uiVisitLine(), "went home"),
        "the friend goes home: their pet leaves, my pet says so (%s)", uiVisitLine());
  CHECK(hit(TWH_TRAIN) && !hit(TWH_GIFT) && !hit(TWH_VISITOR), "and the park is the plain park again");
  tapHit(TWH_LEAVE);
  step(2);

  // ===================== leaving ends it on both phones =====================
  openFriendList();
  friendLooks();
  tapHit(TWH_VISIT);
  step(3);
  tapHit(TWH_VCALL, (uint8_t)fi);
  step(10);
  CHECK(uiTownPlace() == TOWN_PARK && F.state == VISIT_ON, "visiting again");
  go("pet");
  step(3);
  CHECK(!forkVisitIsOpen() && F.state == VISIT_LOST && F.peerLeft,
        "leaving the Town ends the visit, and the friend's phone hears goodbye");

  // ===================== nobody answers =====================
  openFriendList();
  F.reset();   // the friend's phone is not open for a visit
  tapHit(TWH_VISIT);
  step(3);
  tapHit(TWH_VCALL, (uint8_t)fi);
  step(VISIT_CALL_TIMEOUT_MS / 20 + 20);
  CHECK(uiTownVisit() && gVisit.state == VISIT_LOST && hit(TWH_VADDR), "an unanswered call ends in the lobby, with TRY AGAIN");
  tapHit(TWH_VADDR);
  step(3);
  CHECK(uiTownVisit() && gVisit.state == VISIT_LOOKING, "TRY AGAIN looks again");
  uiBackKey();
  step(3);
  CHECK(uiTownFriends() && !forkVisitIsOpen(), "Back from the lobby closes it, onto the friend list");

  // ===================== no socket =====================
  gNetOn = false;
  rested();
  step(2);
  tapHit(TWH_VISIT);
  step(3);
  CHECK(uiTownVisit() && !forkVisitIsOpen() && hit(TWH_VADDR), "a socket that will not open says so, with TRY AGAIN");
  gNetOn = true;
  uiBackKey();
  step(3);

  CHECK(fit, "the lobby, the gift menu and every visit line fit in all seven languages");

  // ===================== the board =====================
  forkSetFeatures(false);
  CHECK(!forkVisitOn() && !forkVisitOpen(), "switch off, there is no visit");
  forkSetFeatures(true);

  printf(fails ? "FAILED (%d failed)\n" : "PASSED (0 failed)\n", fails);
  return fails ? 1 : 0;
}
