// The phone's full-height canvas (android/PHONE_LAYOUT_PLAN.md), driven through
// the REAL setup()/loop()/handleTouch() at 466 x 1010 -- the shape a 1440x3120
// phone gets -- with a camera-cutout inset.
//
// What it proves, because the emulator's square build cannot:
//   - the pet screen's controls answer at the place they are DRAWN on a tall
//     canvas (buttons, the food popup, the header band), via the same position
//     functions the drawing uses;
//   - a SQUARE screen on the tall canvas still flushes and says where it sits
//     (a minigame, square by design);
//   - a vertical swipe anywhere pages a paged screen, down on the first view
//     backs out, and Back leaves the screen rather than turning a page;
//   - every frame on the tall canvas flushes, and a square frame says where it
//     sits (gFrameSquareY), which is what the host's band fill reads.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "fork.h"
#include <vector>

uint32_t g_seed = 0xC0FFEE;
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
extern bool gPanelRound;
extern bool menuOpen, cardOpen, gymOpen, gymPick;
extern uint8_t cardPage, gymPage;
extern uint64_t feedMenuUntil;
uint8_t uiCurrentScreen();
bool uiTall();
int uiSquareOy();
int uiFeedMenuY();
void uiHeaderBand(int *top, int *bot);
void uiMenuChevronRect(int *x, int *y, int *w, int *h);
bool uiMenuCanPull();
void uiButtonAt(int i, int *cx, int *cy, int *half);
// the minigames
extern bool gameOpen, sackOpen, spdOpen;
extern uint8_t gameScore;
extern uint16_t sackHits, spdHits;
extern int16_t spdX, spdY;
extern float ballX, ballY, ballVX, ballVY, ballPX, ballPY;
extern uint32_t gameTickAt;
void startGame();
void startSack();
void startSpeedGame();
void startMemoGame();
int gameY(int y);
int gameR(int n);
void quizOptRect(int i, int *x, int *y, int *w, int *h);
int quizOptAt(int16_t x, int16_t y);
int uiQuizOpts();
int uiQuizOptH();
extern void (*gHostHaptic)(uint8_t kind);
static int gBuzz = 0;
static void countBuzz(uint8_t) { gBuzz++; }
int uiMenuRowCenterY(int i);
uint8_t uiRimPages();
uint8_t uiRimPage();
void uiBackKey();
bool uiScrollBandRect(int *top, int *bot);
void uiRimSetView(int v);
float uiScrollFrac();
bool uiScrollAnimating();
bool uiPhoneBarRect(int *y0, int *y1, int *t0, int *tl);
bool uiPhoneBarHeld();
void uiTileGo(int i);
int uiTileCount();
int uiTileNamed(const char *n);
#define T_PLAYER  uiTileNamed("player")
#define T_MEDALS  uiTileNamed("medals")
#define T_PARTY   uiTileNamed("party")
#define T_PET     uiTileNamed("pet")
#define T_EXPLORE uiTileNamed("explore")
#define T_GYM     uiTileNamed("gym")
#define T_DEX     uiTileNamed("dex")
void startBattle(int16_t dex, uint8_t lvl);
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
void uiBtlBackRect(int *x, int *y, int *w, int *h);
extern bool battleOpen, movePickOpen, playerOpen;
extern uint8_t movePickSlot, playerPage, cardPage;
int uiStackPageOy(uint8_t page);
float uiStackScrollPos();
void uiPlayerTallAvatar(int *x, int *y);
int uiMoveRowY(int i);
int uiGymRegions();
extern uint8_t btlMenu, btlMsgCount;
int uiTapFinger();
int uiGameResetY();
extern Party party;
extern bool partyOpen, boxOpen;
extern bool medalsOpen;
extern uint8_t medalsPage;
extern uint8_t partyDetail, boxDetail, boxPage, boxSort;
void partySlotPos(int i, int *cx, int *cy);
int partySlotAt(int16_t x, int16_t y);
bool partyHubAt(int16_t x, int16_t y);
bool partyCellRect(int i, int *x, int *y, int *w, int *h);
void partyButtonRects(int *boxTop, int *boxBot, int *closeTop, int *closeBot);
uint8_t boxPerView();
int gymRowsPerPage();
void gymRowRect(int i, int *x, int *y, int *w, int *h);
void gymLanRect(int *x, int *y, int *w, int *h);
void uiGymDifRect(int *x, int *y, int *w, int *h);
void rpickLanRect(int *x, int *y, int *w, int *h);
int rpickBackTop(uint8_t mode);
int uiRegionRowCenterY(int row);
int uiRegionRowX();
int uiRegionRowsPerPage();
uint8_t rpickPageCount(uint8_t mode);
uint8_t rpickModeNow();
void uiGalleryCellRect(int i, int *x, int *y, int *w, int *h);
void uiGalleryFilterBand(int *top, int *bot);
void galleryViewRect(uint8_t i, int *x, int *w);
extern bool gStepCounterEnabled;
void setStepCounter(bool on);
int uiSetStepsRow();
int uiGalleryViewLabelW(uint8_t i);
void uiStarterRowRect(int i, int *x, int *y, int *w, int *h);
void uiDexEntryLayout(int *headY, int *groundY, int *statY, int *backY);
uint16_t galleryPerPage();
uint8_t galleryPages();
int16_t galleryAt(uint16_t visual);
extern bool pickOpen, lanOpen, gymHard, galleryOpen, galleryPick, galleryDirty, clockOpen;
extern uint8_t pickTrainer, gymRegion, rpickPage, galleryPage, galleryRegion, galleryFilter, clockPage;
extern int16_t galleryDetail;
#include "inventory.h"
extern bool exploreOpen, exploreHard, bagOpen, kbOpen, resetConfirm;
extern uint8_t exploreRegion, bagPage;
extern int clockH;
void uiExploreRects(int *regY, int *regH, int *difY, int *difH, int *btnY, int *btnH);
uint8_t bagPerPage();
uint8_t bagPages();
void bagRowRect(int i, int *x, int *y, int *w, int *h);
void uiClockTallOy(int *oyTime, int *oyOpts, int *split);
void openClock();
bool uiSaveBtnRect(int i, int *x, int *y, int *w, int *h);
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
static int gBackups = 0, gRestores = 0;
static void countBackup() { gBackups++; }
static void countRestore() { gRestores++; }
void setRowRect(int i, int *x, int *y, int *w, int *h);
void openKeyboardFor(uint8_t target);
void uiKbKeyRect(int i, int *x, int *y, int *w, int *h);
extern char nameBuf[];
void uiSheetMoveRect(int i, int *x, int *y, int *w, int *h);
void uiSheetBtnRect(bool left, int *x, int *y, int *w, int *h);
extern bool releaseConfirm;
extern uint8_t movePickParty;
extern bool trainOpen, memoOpen;
void leaveMemo();
void uiTrainRowRect(int i, int *x, int *y, int *w, int *h);
void uiTrainPanelRect(int *x, int *y, int *w, int *h);
void uiConfirmRects(int *b1Top, int *b1Bot, int *b2Top, int *b2Bot);
// The phone's confirm dialogs, canvas coordinates (drawPhoneDlg()).
void uiReleasePetRect(int i, int *x, int *y, int *w, int *h);
void uiSheetReleaseRect(bool fromBox, int i, int *x, int *y, int *w, int *h);
void uiResetRect(int i, int *x, int *y, int *w, int *h);
uint8_t audioVolume();
void uiMenuRowRect(int i, int *x, int *y, int *w, int *h);
int uiMenuRowNamed(const char *n);
void uiMenuPanelRect(int *x, int *y, int *w, int *h);
uint8_t pickPerPage();
void uiPickCellRect(int i, int *x, int *y, int *w, int *h);
void uiPickButtonRect(bool go, int *x, int *y, int *w, int *h);
void pickDefault(uint8_t cap);
uint8_t pickChosen();
uint8_t pickOrderOf(uint8_t n);
extern Combatant btlYou, btlSquad[];
extern uint16_t squadMask;
extern uint8_t pickPage, pickRegion;
extern bool pickHard;
uint8_t movePickPerPage();
void uiMovePickRowRect(int i, int *x, int *y, int *w, int *h);
void uiLearnRowRect(int i, int *x, int *y, int *w, int *h);
void uiLearnSkipRect(int *x, int *y, int *w, int *h);
uint8_t learnableList(uint8_t *out, uint8_t max);
extern uint8_t movePickParty, movePickPage;
extern uint64_t btlWinUntil;
void audioSetVolume(uint8_t v);
#include "link.h"
extern Link lan;
extern bool lanWantHost, btlLink;
void uiLanButtonRect(int i, int *x, int *y, int *w, int *h);
void uiLanActionRect(int *x, int *y, int *w, int *h);
int uiLanBackTop();
const char *lanStatusText();
#include "i18n.h"
void uiTransferLines(int *titleY, int *countY, int *hintY, int *countS);
extern uint32_t sdTransferAt;
extern uint16_t sdTransferFiles;
void emuAdvanceMs(uint32_t ms);
bool uiTabBarOn();
bool uiBackArrowOn();
void uiBackArrowRect(int *x, int *y, int *w, int *h);
int uiTabBarTop();
void uiTabLabelSpan(int i, int *l, int *r);
void uiTabCellRect(int i, int *x, int *y, int *w, int *h);
int uiTileIndex();
extern uint64_t confirmUntil;
extern uint8_t choiceKind;
void uiChoiceRect(int i, int *x, int *y, int *w, int *h);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void pump(int n) {
  for (int i = 0; i < n; i++) {
    emuAdvanceMs(30);   // the virtual clock: a frame without waiting one out
    loop();
  }
}
// Canvas coordinates, exactly what the Android host delivers.
static void click(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt();
  pump(4);
  g_touchDown = false; emuFireInterrupt();
  pump(3);
}
static void drag(int x0, int y0, int x1, int y1, int steps) {
  g_touchX = x0; g_touchY = y0; g_touchDown = true; emuFireInterrupt();
  pump(2);
  for (int i = 1; i <= steps; i++) {
    g_touchX = x0 + (x1 - x0) * i / steps; g_touchY = y0 + (y1 - y0) * i / steps;
    emuFireInterrupt();
    pump(1);
  }
  g_touchDown = false; emuFireInterrupt();
  pump(3);
}
// A phone pages by swiping the content: up for the next view, down for the
// previous one. Through the middle, clear of the edge.
static void swipeUp() { drag(233, 650, 233, 450, 8); }
// A drag that stops before lifting: a scroll that does not fling.
static void held(int x0, int y0, int x1, int y1) {
  g_touchX = x0; g_touchY = y0; g_touchDown = true; emuFireInterrupt();
  pump(2);
  const int steps = (abs(y1 - y0) + 9) / 10;
  for (int i = 1; i <= steps; i++) {
    g_touchX = x0 + (x1 - x0) * i / steps; g_touchY = y0 + (y1 - y0) * i / steps;
    emuFireInterrupt();
    pump(1);
  }
  pump(5);   // still, for longer than the release looks back
  g_touchDown = false; emuFireInterrupt();
  pump(3);
}
// Scrolls the current list to the TOP of view v, by held drags through the
// real touch path: each loses the 12 px slop, which the next makes up.
static void scrollToView(int v) {
  int t, b;
  if (!uiScrollBandRect(&t, &b)) return;
  const float BH = (float)(b - t);
  for (int i = 0; i < 12; i++) {
    const float rem = v * BH - (uiRimPage() * BH + uiScrollFrac() * BH);
    if (rem > -0.5f && rem < 0.5f) return;
    int d = (int)(rem > 0 ? rem + 0.5f : rem - 0.5f);
    if (d > 500) d = 500;
    if (d < -500) d = -500;
    const int span = (d > 0 ? d : -d) + 12;
    if (d > 0) held(233, 300 + span, 233, 300);
    else held(233, 300, 233, 300 + span);
  }
}
// Waits for a fling to come to rest.
static void settle() {
  for (int i = 0; i < 300 && uiScrollAnimating(); i++) pump(1);
  pump(2);
}
static void swipeDown() { drag(233, 450, 233, 650, 8); }
bool uiMenuPullAnimating();
int uiMenuPullPx();
int uiPetMidY();
int uiSceneOy();
bool inPetZone(int16_t x, int16_t y);
extern const char *const SCREEN_NAME[];
static bool onMain() { return !strcmp(SCREEN_NAME[uiCurrentScreen()], "main"); }
// By name, never by number: upstream inserts screens (JUKEBOX moved every one after it).
static bool onScreen(const char *n) { return !strcmp(SCREEN_NAME[uiCurrentScreen()], n); }
// Waits for the pull-down shade to finish settling.
static void settle2() {
  for (int i = 0; i < 100 && uiMenuPullAnimating(); i++) pump(1);
  pump(2);
}

int main() {
  // What android_main.cpp does before setup().
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;

  setup();
  pump(3);
  // ---- first boot: the region chooser, then the starter cards ----
  CHECK(pet.awaitingStarter(), "a fresh save starts at the first-boot choice");
  if (pet.awaitingStarter()) {
    CHECK(onScreen("region") && uiTall(), "the first-boot region chooser is full height");
    click(uiRegionRowX(), uiRegionRowCenterY(0));   // KANTO
    CHECK(onScreen("starter") && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the starter choice is full height (square y %d)", gFrameSquareY);
    int x0, y0, w0, h0, x1, y1, w1, h1, x2, y2, w2, h2;
    uiStarterRowRect(0, &x0, &y0, &w0, &h0);
    uiStarterRowRect(1, &x1, &y1, &w1, &h1);
    uiStarterRowRect(2, &x2, &y2, &w2, &h2);
    CHECK(h0 >= 94 && y0 > gInsetTop + 40 && y2 + h2 < H - 20 && y1 > y0 + h0 && y2 > y1 + h1,
          "three cards at least a finger tall, apart and on the canvas (%d tall, %d..%d)", h0, y0, y2 + h2);
    click(233, (y0 + h0 + y1) / 2);   // the gap between the first two
    CHECK(pet.awaitingStarter(), "a tap between the cards chooses nothing");
    click(233, y0 - 12);              // just above the first
    CHECK(pet.awaitingStarter(), "a tap above the cards chooses nothing");
    click(x1 + w1 - 4, y1 + h1 - 4);  // the second card's lower-right corner
    CHECK(!pet.awaitingStarter() && pet.eggPeek() == 4,
          "the second card's corner chooses CHARMANDER (#%d)", (int)pet.eggPeek());
  }
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  if (pet.isEgg()) pet.dbgHatchAs(4, false);
  pet.sleeping = false;
  pet.fullness = 10;
  pump(3);

  CHECK(!onScreen("starter") && uiTall(), "the pet screen is full height");
  gfx->frameReady = false;
  pump(2);
  CHECK(gfx->frameReady, "the full-height pet screen flushes");
  CHECK(gFrameSquareY == -1, "and says it is not a square frame (%d)", gFrameSquareY);

  // the food button, where drawButtons() put it
  int cx, cy, half;
  uiButtonAt(0, &cx, &cy, &half);
  CHECK(cy > H / 2, "the button row is in the lower half (cy=%d)", cy);
  click(cx, cy);
  CHECK(feedMenuUntil != 0, "tapping the FOOD button opens the food popup");
  const uint8_t before = pet.fullness;
  click(101 + 33, uiFeedMenuY() + 32);   // the popup's first item
  CHECK(pet.fullness > before, "the popup's first item feeds (%u -> %u)", before, pet.fullness);
  pump(60);   // let the eating animation finish

  // the header band opens the menu, below the cutout
  int ht, hb;
  uiHeaderBand(&ht, &hb);
  CHECK(ht >= gInsetTop, "the header band is below the cutout (%d >= %d)", ht, gInsetTop);
  click(233, (ht + hb) / 2);
  CHECK(menuOpen, "tapping the header opens the menu");
  // The menu is a shade hanging from the top edge: four tiles, RETIRE across
  // the width, and the handle strip (the CLOSE row) along its bottom edge.
  // Every tile answers where it is drawn. Taps aim near EDGES: a centred tap
  // would also fall inside the board's row of the same index and pass with
  // the tall layout forgotten.
  gfx->frameReady = false;
  pump(5);
  CHECK(uiTall() && gfx->frameReady && gFrameSquareY == -1, "the menu is full height and flushes as such (%d)", gFrameSquareY);
  {
    int px, py, pw, ph, rx, ry, rw, rh;
    uiMenuPanelRect(&px, &py, &pw, &ph);
    CHECK(py == 0 && pw == 466 && ph < H * 2 / 3, "the shade hangs from the top edge, across the width (y %d, %dx%d)", py, pw, ph);
    uiMenuRowRect(0, &rx, &ry, &rw, &rh);
    CHECK(ry > gInsetTop, "its first tile is below the cutout (%d > %d)", ry, gInsetTop);
    uiMenuRowRect(uiMenuRowNamed("close"), &rx, &ry, &rw, &rh);
    CHECK(ry + rh == py + ph && rw == 466, "CLOSE is the handle strip along the shade's bottom edge (%d)", ry + rh);
    bool finger = true;
    for (int i = 0; i < uiMenuRowNamed("close"); i++) { uiMenuRowRect(i, &rx, &ry, &rw, &rh); finger = finger && rh >= uiTapFinger(); }
    CHECK(finger, "every tile and RETIRE is finger-sized");
    // the gaps between tiles are inside the shade: nothing happens
    int r1x, r2y;
    uiMenuRowRect(0, &rx, &ry, &rw, &rh);
    uiMenuRowRect(1, &r1x, nullptr, nullptr, nullptr);
    click((rx + rw + r1x) / 2, ry + rh / 2);
    CHECK(menuOpen && !cardOpen && !bagOpen, "a tap between two tiles keeps the menu open");
    uiMenuRowRect(2, nullptr, &r2y, nullptr, nullptr);
    click(rx + 20, (ry + rh + r2y) / 2);
    CHECK(menuOpen && !cardOpen && !galleryOpen, "a tap between two rows of tiles keeps it open");
    // BAG at its top-left corner
    uiMenuRowRect(1, &rx, &ry, &rw, &rh);
    click(rx + 3, ry + 3);
    CHECK(!menuOpen && bagOpen, "BAG answers at its top-left corner");
    bagOpen = false; pump(2);
    // SETTINGS at its bottom-right corner
    menuOpen = true; pump(2);
    uiMenuRowRect(uiMenuRowNamed("settings"), &rx, &ry, &rw, &rh);
    click(rx + rw - 3, ry + rh - 3);
    CHECK(!menuOpen && clockOpen, "SETTINGS answers at its bottom-right corner");
    clockOpen = false; pump(2);
    // the handle at its lower edge shuts the menu and opens nothing
    menuOpen = true; pump(2);
    uiMenuRowRect(uiMenuRowNamed("close"), &rx, &ry, &rw, &rh);
    click(40, ry + rh - 3);
    CHECK(!menuOpen && !cardOpen && !bagOpen && !clockOpen && !galleryOpen && !trainOpen,
          "the handle answers at its lower edge and returns to the pet");
    // below the shade is the dimmed pet: a tap there closes, as on the board
    menuOpen = true; pump(2);
    click(233, py + ph + 12);
    CHECK(!menuOpen && !cardOpen, "a tap below the shade closes the menu");
    // and a swipe up puts it away
    menuOpen = true; pump(2);
    drag(233, 400, 233, 200, 6);
    settle2();
    CHECK(!menuOpen && !cardOpen && uiMenuPullPx() == 0, "a swipe up on the shade closes it");

    // ---- the chevron under the header is a button, not only a hint ----
    {
      int cx2, cy2, cw2, ch2;
      uiMenuChevronRect(&cx2, &cy2, &cw2, &ch2);
      CHECK(uiMenuCanPull(), "the chevron is drawn (the shade can be pulled)");
      CHECK(cw2 >= uiTapFinger() && ch2 >= 44, "the chevron's hit area is finger-sized (%dx%d)", cw2, ch2);
      // it used to be drawing only: a tap on it fell through to the creature
      click(233, cy2 + ch2 / 2);
      CHECK(menuOpen && !cardOpen, "tapping the chevron opens the menu");
      menuOpen = false; pump(3);
      click(cx2 + cw2 - 3, cy2 + ch2 - 3);
      CHECK(menuOpen, "the chevron answers at its lower-right corner");
      menuOpen = false; pump(3);
      click(233, cy2 + ch2 + 4);   // just under it: the sky, not the chevron
      CHECK(!menuOpen, "a tap just below the chevron does not open the menu");
      pump(3);
    }

    // ---- pulled down by a finger, from the sky above the creature ----
    int ht2, hb2;
    uiHeaderBand(&ht2, &hb2);
    const int y0 = hb2 + 10;
    // RETIRE, then NO: the shade must still pull afterwards. The choice
    // dialog's timer was never cleared on NO, and the pull's gate read it.
    menuOpen = true; pump(2);
    uiMenuRowRect(uiMenuRowNamed("retire"), &rx, &ry, &rw, &rh);
    click(rx + rw / 2, ry + rh / 2);
    CHECK(choiceKind == 3, "RETIRE asks first");
    {
      // The phone's dialog: centred, its buttons finger-sized, and answering
      // where they are drawn (uiChoiceRect() is what the drawing reads).
      int ax, ay, aw, ah, kx, ky, kw, kh;
      uiChoiceRect(0, &ax, &ay, &aw, &ah);
      uiChoiceRect(1, &kx, &ky, &kw, &kh);
      CHECK(ah >= uiTapFinger() - 10 && kh == ah && aw > 466 / 2 + 100 && ky > ay + ah,
            "the dialog's buttons are finger-sized and stacked (%dx%d)", aw, ah);
      const int mid = (ay + ky + kh) / 2;
      CHECK(mid > H / 2 - 120 && mid < H / 2 + 120, "and sit near the middle of the canvas (%d of %d)", mid, H);
      // the tab bar under it is dimmed with the rest: a tap there is "no", not a tab
      int tx, ty, tw, th;
      uiTabCellRect(uiTileNamed("party"), &tx, &ty, &tw, &th);
      click(tx + tw / 2, ty + th / 2);
      CHECK(choiceKind == 0 && !pet.ceremony && onMain(), "a tap on the tab bar under it just says no");
      menuOpen = true; pump(2);
      click(rx + rw / 2, ry + rh / 2);
      CHECK(choiceKind == 3, "RETIRE asks again");
      click(kx + kw - 3, ky + kh - 3);   // NO at its lower-right corner
    }
    CHECK(choiceKind == 0 && !pet.ceremony && onMain(), "NO keeps the creature");
    held(233, y0, 233, y0 + ph * 2 / 3);
    settle2();
    CHECK(menuOpen, "and the shade pulls down again straight after");
    menuOpen = false; pump(3);
    CHECK(!inPetZone(233, y0 - uiSceneOy()), "the pull starts clear of the creature (y %d)", y0);
    held(233, y0, 233, y0 + ph * 2 / 3);
    settle2();
    CHECK(menuOpen, "a slow drag two thirds of the shade's height opens it");
    menuOpen = false; pump(3);
    held(233, y0, 233, y0 + ph / 5);
    settle2();
    CHECK(!menuOpen && !cardOpen && onMain(), "a slow drag a fifth of the way lets it go back up");
    drag(233, y0, 233, y0 + 140, 4);
    settle2();
    CHECK(menuOpen, "a quick flick down opens it");
    menuOpen = false; pump(3);
    // the shade follows the finger while it is held
    g_touchX = 233; g_touchY = y0; g_touchDown = true; emuFireInterrupt();
    pump(2);
    g_touchY = y0 + 200; emuFireInterrupt();
    pump(2);
    const int mid = uiMenuPullPx();
    CHECK(mid > 150 && mid <= 200 && !menuOpen, "held 200 px down, the shade is %d px out and not yet open", mid);
    g_touchDown = false; emuFireInterrupt();
    pump(3); settle2();
    menuOpen = false; pump(3);
    // a downward drag that starts ON the creature is not a pull
    {
      int pcx = 233, pcy = uiPetMidY() + uiSceneOy();
      CHECK(inPetZone(pcx, pcy - uiSceneOy()), "the creature's middle is in the pet zone");
      // as far as a pull that opens it from the sky (2/3 of the shade)
      const int to = pcy + ph * 2 / 3 < H - 4 ? pcy + ph * 2 / 3 : H - 4;
      CHECK(to - pcy > ph / 2, "the drag is long enough to open a pull (%d px)", to - pcy);
      held(pcx, pcy, pcx, to);
      settle2();
      CHECK(!menuOpen, "a drag down from the creature itself does not pull the menu");
    }
    // ---- pushed back up by the handle ----
    menuOpen = true; pump(2);
    uiMenuRowRect(uiMenuRowNamed("close"), &rx, &ry, &rw, &rh);
    const int hy = ry + rh / 2;
    g_touchX = 233; g_touchY = hy; g_touchDown = true; emuFireInterrupt();
    pump(2);
    g_touchY = hy - 150; emuFireInterrupt();
    pump(2);
    const int up = uiMenuPullPx();
    CHECK(!menuOpen && up < ph && up > ph - 150, "dragging the handle up 150 px carries the shade with it (%d of %d out)", up, ph);
    g_touchDown = false; emuFireInterrupt();
    pump(3); settle2();
    CHECK(!menuOpen && onMain() && uiMenuPullPx() == 0, "let go a third of the way up, it closes");
    menuOpen = true; pump(2);
    held(233, hy, 233, hy - ph / 5);
    settle2();
    CHECK(menuOpen && uiMenuPullPx() == 0, "nudged a fifth of the way, it settles back open");
    drag(233, hy, 233, hy - 120, 3);
    settle2();
    CHECK(!menuOpen, "a quick flick up from the handle closes it");
    // a tile can be the grip too, and a tap on it is still a tap
    menuOpen = true; pump(2);
    uiMenuRowRect(2, &rx, &ry, &rw, &rh);
    held(rx + 20, ry + rh - 10, rx + 20, ry + rh - 10 - ph / 2);
    settle2();
    CHECK(!menuOpen && !galleryOpen, "pushing up from a tile closes the shade and opens nothing");

    // ---- the tab bar stays above the dimming, and works ----
    menuOpen = true; pump(2);
    CHECK(uiTabBarOn(), "the tab bar is on under the pull-down menu");
    int tx, ty, tw, th;
    uiTabCellRect(uiTileNamed("party"), &tx, &ty, &tw, &th);
    CHECK(ty > py + ph, "and lies below the shade (%d > %d)", ty, py + ph);
    click(tx + tw / 2, ty + th / 2);
    CHECK(!menuOpen && !strcmp(SCREEN_NAME[uiCurrentScreen()], "party"), "PARTY on it leaves the menu for the party (%s)",
          SCREEN_NAME[uiCurrentScreen()]);
    uiTileGo(uiTileNamed("pet")); pump(2);
    menuOpen = true; pump(2);
    uiTabCellRect(uiTileNamed("pet"), &tx, &ty, &tw, &th);
    click(tx + tw / 2, ty + th / 2);
    CHECK(!menuOpen && onMain(), "HOME on it just closes the menu");

    menuOpen = true; pump(2);
    uiMenuRowRect(0, &rx, &ry, &rw, &rh);
    click(rx + 3, ry + rh - 3);
  }
  CHECK(!menuOpen && cardOpen && cardPage == 1, "the menu's STATS tile answers at its lower-left corner");

  // The creature card stacks its board pages as ONE column, each page cut to
  // the rows it draws. cardPage keeps its BOARD meaning: the page at the top.
  gfx->frameReady = false;
  pump(5);
  CHECK(gfx->frameReady && gFrameSquareY == -1 && uiTall(), "the card is full height");
  {
    // scrolled as far toward STATS as the column goes: its title is on screen
    int bt, bb;
    uiScrollBandRect(&bt, &bb);
    const int sy = uiStackPageOy(1) + 60;
    CHECK(cardPage == 1 && uiStackScrollPos() > 0 && sy > bt && sy < bb,
          "opened at STATS, the card scrolls to it (pos %.0f, STATS at %d)", uiStackScrollPos(), sy);
  }
  cardPage = 0;
  pump(3);
  CHECK(uiStackScrollPos() == 0 && uiRimPage() == 0 && uiRimPages() == 4,
        "back at the profile, the column is at its top (pos %.0f, %u of %u)", uiStackScrollPos(), uiRimPage(), uiRimPages());
  // THE POINT OF THE COLUMN: no wide blank band between two pages. A page
  // drawn for the round glass leaves ~60-90 px empty above and below its
  // content; stacked whole, that put 100+ px between every two pages.
  {
    int bt, bb;
    CHECK(uiScrollBandRect(&bt, &bb), "the card scrolls");
    const uint16_t *fb = gfx->buffer();
    const uint16_t bg = fb[(size_t)(bt + 2) * 466 + 2];
    int first = -1, last = -1, run = 0, worst = 0;
    (void)bg;
    for (int r = bt; r < bb; r++) {
      // one colour across the row is blank: the page colour, or the hairline
      // between two pages, which would otherwise split a wide gap in two
      bool blank = true;
      const uint16_t c0 = fb[(size_t)r * 466 + 90];
      for (int x = 90; x < 420 && blank; x++) blank = fb[(size_t)r * 466 + x] == c0;   // clear of the back arrow
      if (blank) { run++; continue; }
      if (first >= 0 && run > worst) worst = run;
      if (first < 0) first = r;
      last = r;
      run = 0;
    }
    CHECK(first >= 0 && worst <= 60, "no blank band over 60 px between the card's pages (%d px, rows %d..%d)", worst, first, last);
  }
  // A drag moves the column by the finger, and the page variable follows it.
  {
    const float p0 = uiStackScrollPos();
    held(233, 700, 233, 400);
    const float p1 = uiStackScrollPos();
    CHECK(cardOpen && p1 - p0 > 250 && p1 - p0 < 300, "a 300 px drag scrolls the card about that far (%.0f)", p1 - p0);
    CHECK(cardPage == uiRimPage(), "the page variable follows the scroll (%u, %u)", cardPage, uiRimPage());
  }
  // Every move row answers in its own place, wherever the column put the
  // moves page. Aimed near each row's LOWER edge and checked by slot: a centred
  // tap would land in the right row even with a small offset forgotten.
  for (int i = 0; i < 4; i++) {
    movePickOpen = false;
    cardOpen = true;
    cardPage = 2;
    pump(3);
    click(233, uiStackPageOy(2) + uiMoveRowY(i) + 45);
    CHECK(movePickOpen && movePickSlot == i, "move row %d on the stacked moves page opens slot %d (%d)",
          i, i, movePickOpen ? movePickSlot : -1);
  }
  movePickOpen = false;
  cardOpen = true;
  cardPage = 2;
  pump(3);
  // ...and the same spot on the progress page, under it, has no buttons: a
  // dead spot on the card does nothing (upstream #24; BACK is the arrow).
  {
    const int y = uiStackPageOy(3) + uiMoveRowY(0) + 25;
    int bt, bb;
    uiScrollBandRect(&bt, &bb);
    CHECK(y > bt && y < bb, "the progress page is on screen under the moves (%d)", y);
    click(233, y);
    CHECK(cardOpen && !movePickOpen, "the progress section's matching spot is not a move row");
  }

  // Back is a downward drag, in canvas coordinates (android_main.cpp's).
  cardOpen = true; cardPage = 0;
  pump(3);
  drag(233, H / 2 - 80, 233, H / 2 + 80, 4);
  CHECK(!cardOpen, "a downward drag backs out of the card");

  // The player card: one view for you and every region's badges.
  uiTileGo(T_PLAYER);   // PLAYER
  pump(5);
  // One view: the medals and today's goals live on the MEDALS tab, not here too.
  CHECK(playerOpen && uiTall() && uiRimPages() <= 1,
        "the player card is full height with %u views", uiRimPages());
  const uint8_t av = pet.avatar;
  int ax, ay;
  uiPlayerTallAvatar(&ax, &ay);
  click(ax, ay);
  CHECK(playerOpen && pet.avatar != av, "the avatar answers where the overview draws it");

  // The party: a 2x3 grid of cards. Each cell answers over its WHOLE
  // rectangle, so the taps aim near corners -- a centred tap would also land
  // inside the board's ring disc of the same index and prove nothing.
  for (int i = 0; i < 3; i++) {
    PartyMon m; m.dex = (int16_t)(25 + i); m.level = (uint8_t)(20 + i);
    party.replaceAt(i, m);
  }
  for (int i = 0; i < 10; i++) { PartyMon m; m.dex = (int16_t)(60 + i); m.level = 30; party.box[i] = m; }
  uiTileGo(T_PARTY);   // PARTY
  gfx->frameReady = false;
  pump(5);
  CHECK(partyOpen && !boxOpen && uiTall() && gfx->frameReady && gFrameSquareY == -1,
        "the party is full height (square y %d)", gFrameSquareY);
  int px, py, pw, ph, wrong = 0;
  for (int i = 0; i < 6; i++) {
    partyCellRect(i, &px, &py, &pw, &ph);
    const int cx4[4] = { px + 4, px + pw - 5, px + 4, px + pw - 5 };
    const int cy4[4] = { py + 4, py + 4, py + ph - 5, py + ph - 5 };
    for (int c = 0; c < 4; c++) if (partySlotAt(cx4[c], cy4[c]) != i) wrong++;
  }
  CHECK(wrong == 0, "every party card answers at all four corners (%d wrong)", wrong);
  CHECK(pw >= uiTapFinger() && ph >= uiTapFinger(), "a party card is finger-sized (%dx%d)", pw, ph);
  partyCellRect(2, &px, &py, &pw, &ph);
  click(px + 8, py + ph - 8);
  gfx->frameReady = false;
  pump(5);
  CHECK(partyDetail == 3 && uiTall() && gfx->frameReady && gFrameSquareY == -1,
        "slot 3's lower-left corner opens its sheet, full height (%d)", gFrameSquareY);
  // The sheet: its rows and buttons answer where drawn. Corners, not centres,
  // for the menu's reason -- a centre can coincide with the board's layout.
  {
    int rx, ry, rw, rh, bx, by, bw, bh;
    uiSheetMoveRect(3, &rx, &ry, &rw, &rh);
    uiSheetBtnRect(true, &bx, &by, &bw, &bh);
    CHECK(rh >= uiTapFinger() && ry + rh < by, "a move row is finger-sized and above the buttons (%d tall)", rh);
    CHECK(bh >= uiTapFinger() && by + bh <= H - gInsetBot - 40 && bx < 233 && 233 < bx + bw,
          "the primary is finger-sized, by the bottom edge, and owns the centre line");
    click(rx + rw - 3, ry + rh - 3);
    CHECK(movePickOpen && movePickParty == 3 && movePickSlot == 3,
          "the 4th move row answers at its bottom-right corner (party %u slot %u)", movePickParty, movePickSlot);
    movePickOpen = false;
    pump(3);
    CHECK(partyDetail == 3, "and the picker returns to the sheet");
    uiSheetBtnRect(false, &bx, &by, &bw, &bh);
    click(bx + bw - 3, by + bh - 3);
    CHECK(boxOpen && !partyDetail, "TO BOX answers at its bottom-right corner");
    boxOpen = false;
    pump(3);
  }
  int bt, bb, ct, cb;
  partyButtonRects(&bt, &bb, &ct, &cb);
  CHECK(bb < ct && ct > py + ph, "BOX sits under the grid and above CLOSE (%d..%d, %d..%d)", bt, bb, ct, cb);
  CHECK(bb - bt >= uiTapFinger(), "the BOX pill is finger-sized (%d)", bb - bt);
  click(233, (bt + bb) / 2);
  CHECK(boxOpen && uiTall(), "the BOX pill opens the box, full height");

  // The box: several board pages per view, paged by the edge strip.
  const uint8_t bper = boxPerView();
  // the second cell of the SECOND view, wherever the view size puts it
  { PartyMon m; m.dex = 150; m.level = 70; party.box[bper + 1] = m; }
  // Derived from BOX_SLOTS: the box grew from 36 to 1200 in upstream v4.3.0,
  // and a 12-view cap on the rim hid everything past slot 144 on a phone.
  const int bppv = bper / 6, bviews = (BOX_SLOTS / 6 + bppv - 1) / bppv;
  CHECK(bper > 6 && bper % 6 == 0 && uiRimPages() == bviews,
        "the box shows %u slots a view, %u views", bper, uiRimPages());
  int sx, sy;
  partySlotPos(8, &sx, &sy);
  click(sx, sy);
  pump(3);
  CHECK(boxDetail == 9 && uiTall(), "cell 9 of the first view opens box slot 9's sheet, full height (%u)", boxDetail);
  {
    // A sheet is one screen. The box behind it used to stay paged, so a swipe
    // on the sheet turned the box's pages unseen and the sheet "scrolled
    // forever"; it also drew the box's scroll bar over the sheet.
    CHECK(uiRimPages() == 1, "a box creature's sheet does not page (%u)", uiRimPages());
    int y0, y1, t0, tl;
    CHECK(!uiPhoneBarRect(&y0, &y1, &t0, &tl), "and draws no scroll bar");
    const uint8_t pg = boxPage;
    swipeUp(); swipeUp(); settle();
    CHECK(boxDetail == 9 && boxPage == pg, "swipes on the sheet leave it, and the box, where they were (page %u)", boxPage);
  }
  {
    // RELEASE asks first, in the phone's dialog. Its buttons are aimed at by
    // their CORNERS: the board's centred NO happens to fall inside the phone's
    // NO too, so a centred tap passed with the dialog's taps unconverted.
    int bx, by, bw, bh;
    uiSheetBtnRect(false, &bx, &by, &bw, &bh);
    click(bx + 3, by + 3);
    CHECK(releaseConfirm && boxDetail == 9, "RELEASE answers at its top-left corner, and asks");
    int ax, ay, aw, ah, nx, ny, nw, nh;
    uiSheetReleaseRect(true, 0, &ax, &ay, &aw, &ah);
    uiSheetReleaseRect(true, 1, &nx, &ny, &nw, &nh);
    CHECK(ah >= 80 && nh == ah && ny > ay + ah && aw > 300, "the release dialog's buttons are finger-sized (%dx%d)", aw, ah);
    click(233, ay - 30);   // the dialog's text: nothing, it stays up
    CHECK(releaseConfirm && !party.box[8].empty(), "a tap on the dialog's text answers nothing");
    click(nx + nw - 3, ny + nh - 3);
    CHECK(!releaseConfirm && boxDetail == 9 && !party.box[8].empty(),
          "NO answers at its lower-right corner, and keeps the creature");
    click(bx + 3, by + 3);
    CHECK(releaseConfirm, "RELEASE asks again");
    click(ax + 3, ay + 3);
    CHECK(!releaseConfirm && party.box[8].empty(), "RELEASE in the dialog answers at its upper-left corner, and lets it go");
  }
  boxDetail = 0;
  pump(3);
  {
    // The scroll bar runs beside the list it scrolls, not at the board's rows,
    // and a finger can drag it.
    int t, b, y0, y1, t0, tl;
    CHECK(uiScrollBandRect(&t, &b) && uiPhoneBarRect(&y0, &y1, &t0, &tl),
          "the box has a scroll band and a bar");
    CHECK(y0 >= t && y1 <= b && y1 - y0 > (b - t) * 9 / 10,
          "the bar spans the box's rows (%d..%d in %d..%d)", y0, y1, t, b);
    CHECK(t0 == y0 && tl >= 48, "at the top, with a thumb a finger can find (%d, %d)", t0, tl);
    const int views = uiRimPages();
    const int room = (y1 - y0) - tl;
    // a quarter of the way down the track, held still before lifting
    held(466 - 10, t0 + tl / 2, 466 - 10, t0 + tl / 2 + room / 4);
    const int want = (views - 1) / 4;
    CHECK(boxOpen && !boxDetail && abs((int)uiRimPage() - want) <= 1,
          "dragging the thumb a quarter down scrolls a quarter of the box (view %u, want ~%d of %d)",
          uiRimPage(), want, views);
    CHECK(!uiPhoneBarHeld(), "and lets go of the bar on release");
    // a drag starting BESIDE the thumb, over the cells' right edge, takes it too
    uiPhoneBarRect(&y0, &y1, &t0, &tl);
    const uint8_t v1 = uiRimPage();
    held(466 - 36, t0 + tl / 2, 466 - 36, t0 + tl / 2 - room / 8);
    CHECK(boxOpen && !boxDetail && uiRimPage() < v1 && uiRimPage() + views / 4 > v1,
          "a drag up beside the thumb takes it back (view %u -> %u)", v1, uiRimPage());
    // a tap on the track jumps there, and does not back out of the box
    click(466 - 8, y1 - 2);
    pump(2);
    CHECK(boxOpen && uiRimPage() == views - 1, "a tap at the track's foot jumps to the last view (%u)", uiRimPage());
    // the bar's own thumb, tapped, does nothing
    uiPhoneBarRect(&y0, &y1, &t0, &tl);
    click(466 - 8, t0 + tl / 2);
    CHECK(boxOpen && uiRimPage() == views - 1, "a tap on the thumb leaves the list where it is");
    // a plain tap beside the thumb is still a tap on what is under it
    uiRimSetView(0);
    pump(3);
  }
  scrollToView(1);
  CHECK(boxOpen && uiRimPage() == 1 && boxPage == bper / 6, "scrolling a view down shows the next slots (boxPage %u)", boxPage);
  partySlotPos(1, &sx, &sy);
  click(sx, sy);
  CHECK(boxDetail == bper + 2, "cell 2 of the second view is box slot %u, not slot 2 (%u)", bper + 2, boxDetail);
  boxDetail = 0;
  pump(3);
  int hy = -1;
  for (int y = H - 1; y > 0 && hy < 0; y--) if (partyHubAt(233, (int16_t)y)) hy = y - 10;
  const uint8_t sort0 = boxSort;
  click(233, hy);
  CHECK(boxOpen && boxSort != sort0, "the sort pill cycles the order (%u -> %u)", sort0, boxSort);
  boxSort = 0;
  click(233, H - 20);
  CHECK(!boxOpen && partyOpen, "a tap off the grid backs out to the party");
  pump(3);
  click(233, (ct + cb) / 2);
  CHECK(!partyOpen, "CLOSE answers where it is drawn");
  pump(3);

  // Scrolling on a rectangle: the list follows the finger and coasts.
  uiTileGo(T_GYM);   // GYM
  pump(2);
  gymPick = false;
  gymPage = 0;
  pump(2);
  CHECK(gymOpen && uiRimPages() > 1, "the gym ladder is open and paged (%u pages)", uiRimPages());
  {
    const uint16_t badges0 = pet.badges;
    pet.badges = 0x01FF;   // the second view's leaders are open, so its rows answer
    int bt = 0, bb = 0;
    CHECK(uiScrollBandRect(&bt, &bb) && bb - bt > 200, "the ladder scrolls inside a band (%d..%d)", bt, bb);
    const int BH = bb - bt;
    const uint8_t views = uiRimPages(), reg = gymRegion;
    auto pos = [&] { return uiRimPage() * BH + uiScrollFrac() * BH; };

    // A slow drag: the list moves with the finger (less the slop) and stays.
    held(233, 700, 233, 600);
    float p = pos();
    CHECK(p >= 85 && p <= 100, "a 100 px drag moves the list 100 px, less the slop (%.0f)", p);
    CHECK(!uiScrollAnimating(), "a finger that stopped before lifting does not fling");
    held(233, 700, 233, 450);
    p = pos();
    CHECK(uiRimPage() == 0 && p > 300, "and a longer one goes further (%.0f)", p);

    // The frame is the two views spliced: the band shows view 0 from row f,
    // then view 1 from its top. Compared against each view drawn unscrolled.
    const int f = (int)(uiScrollFrac() * BH);
    pump(5);
    std::vector<uint16_t> shot(gfx->buffer(), gfx->buffer() + (size_t)466 * H);
    auto rowSame = [&](const uint16_t *a, const uint16_t *b) {
      for (int x = 0; x < 466 - 44; x++) if (a[x] != b[x]) return false;   // not the bar
      return true;
    };
    gymPage = 1;
    pump(5);
    bool seam = true;
    for (int r = 0; r < f; r += 7) seam &= rowSame(&shot[(size_t)(bb - f + r) * 466], gfx->buffer() + (size_t)(bt + r) * 466);
    gymPage = 0;   // moving the page by other means also drops the scroll
    pump(5);
    CHECK(uiScrollFrac() == 0, "a page set from outside resets the scroll");
    bool body = true;
    for (int r = 0; r < BH - f; r += 7) body &= rowSame(&shot[(size_t)(bt + r) * 466], gfx->buffer() + (size_t)(bt + f + r) * 466);
    CHECK(body, "the band shows view 0 moved up by %d", f);
    CHECK(seam, "and the top of view 1 under it");

    // A tap goes to the row under the finger, in whichever view that is.
    const int per = gymRowsPerPage();
    held(233, 700, 233, 450);
    const int g = (int)(uiScrollFrac() * BH);
    int rx, ry, rw, rh;
    gymRowRect(0, &rx, &ry, &rw, &rh);   // view 1's first row, drawn at view 0's first
    click(rx + 20, ry + (bb - bt) - g + 6);
    CHECK(pickOpen && pickTrainer == per, "a tap on the next view's first row is leader %d (got %u)", per, pickTrainer);
    pickOpen = false; gymOpen = true; gymPick = false; gymPage = 0;
    pump(2);
    held(233, 700, 233, 450);
    const int g2 = (int)(uiScrollFrac() * BH);
    int k = 0;
    gymRowRect(k, &rx, &ry, &rw, &rh);
    while (ry - g2 < bt && k + 1 < per) gymRowRect(++k, &rx, &ry, &rw, &rh);
    click(rx + 20, ry - g2 + 6);
    CHECK(pickOpen && pickTrainer == k, "a tap on a scrolled row of this view is leader %d (got %u)", k, pickTrainer);
    pickOpen = false; gymOpen = true; gymPick = false; gymPage = 0;
    pump(2);

    // A flick coasts after the finger lifts, further than the finger went.
    drag(233, 700, 233, 600, 3);
    const bool coasting = uiScrollAnimating();
    settle();
    CHECK(coasting && pos() > 100, "a flick coasts on after the finger lifts (%.0f px)", pos());
    for (int i = 0; i < 8; i++) { drag(233, 800, 233, 500, 3); settle(); }
    // Up past the end must not fall through to the ladder's own "up", which
    // cycles the region: the list would change under the finger.
    CHECK(gymOpen && !gymPick && uiRimPage() == views - 1 && uiScrollFrac() == 0 && gymRegion == reg,
          "flinging past the end stops at the last view (view %u of %u, region %u -> %u)",
          uiRimPage(), views, reg, gymRegion);
    for (int i = 0; i < 8 && pos() > 0; i++) { drag(233, 500, 233, 800, 3); settle(); }
    CHECK(gymOpen && !gymPick && pos() == 0, "flinging back stops at the top, still on the ladder");
    swipeDown();
    CHECK(gymOpen && gymPick, "a pull down at the very top is BACK, to the region chooser");

    // Back LEAVES, wherever the list is resting.
    gymPick = false; gymPage = 0;
    pump(2);
    held(233, 700, 233, 450);
    CHECK(uiScrollFrac() > 0, "resting between two views before Back");
    uiBackKey();
    pump(2);
    CHECK(gymOpen && gymPick, "Back from mid-scroll backs out to the chooser");

    // A sideways drag does not scroll, and a tap that wobbled is still a tap.
    gymPick = false; gymPage = 0;
    pump(2);
    drag(233, 600, 133, 520, 4);
    CHECK(gymOpen && !gymPick && pos() == 0, "a diagonal drag does not scroll (%.0f)", pos());
    gymRowRect(2, &rx, &ry, &rw, &rh);
    drag(rx + 20, ry + 20, rx + 20, ry + 28, 2);
    CHECK(pickOpen && pickTrainer == 2, "an 8 px wobble on a row is still a tap on it (trainer %u)", pickTrainer);
    pickOpen = false; gymOpen = true; gymPick = false; gymPage = 0;
    pump(2);

    // The region chooser scrolls too, and stops at its end instead of wrapping.
    gymPick = true; rpickPage = 0;
    pump(2);
    if (uiRimPages() > 1) {
      const uint8_t rn = uiRimPages();
      for (int i = 0; i < 8; i++) { drag(233, 800, 233, 500, 3); settle(); }
      CHECK(gymPick && rpickPage == rn - 1 && uiScrollFrac() == 0,
            "the chooser scrolls to its last view and stops (page %u of %u)", rpickPage, rn);
      rpickPage = 0;
      pump(2);
    }
    pet.badges = badges0;
  }

  // ---- the lists: gym ladder, region chooser, Pokedex (Phase 4 step 4) ----
  // The region chooser is where the back swipe above left us.
  {
    CHECK(uiTall() && rpickModeNow() != 0xFF, "the gym region chooser is full height");
    gfx->frameReady = false;
    pump(5);   // past one 100 ms render period
    CHECK(gfx->frameReady && gFrameSquareY == -1, "and flushes as a full-height frame (%d)", gFrameSquareY);
    const int per = uiRegionRowsPerPage();
    CHECK(per > 3, "it shows more than the board's three regions a view (%d)", per);
    CHECK(rpickPageCount(rpickModeNow()) * per >= uiGymRegions(),
          "and every ladder is on some view (%u x %d >= %d)", rpickPageCount(rpickModeNow()), per, uiGymRegions());
    // The LAST row, aimed near its lower edge: a row-0-only or a board-pitch
    // mapping cannot land this one by coincidence.
    const int last = per - 1;
    rpickPage = 0;
    const int rowPitch = uiRegionRowCenterY(1) - uiRegionRowCenterY(0);
    click(uiRegionRowX(), uiRegionRowCenterY(last) + rowPitch / 2 - 18);
    CHECK(gymOpen && !gymPick && gymRegion == last, "the last region row answers where it is drawn (region %u)", gymRegion);
    // back to the chooser; its LAN button and its BACK band
    drag(233, H / 2 - 80, 233, H / 2 + 80, 4);
    CHECK(gymOpen && gymPick, "down backs out of the ladder to the chooser");
    int lx, ly, lw, lh;
    rpickLanRect(&lx, &ly, &lw, &lh);
    CHECK(ly > H / 2 && lh >= 64, "LAN BATTLE sits low and is finger-sized (y=%d h=%d)", ly, lh);
    click(lx + lw / 2, ly + lh - 4);
    CHECK(lanOpen && !gymOpen, "the chooser's LAN BATTLE answers where it is drawn");
    lanOpen = false;
    gymOpen = true; gymPick = true; rpickPage = 0;
    pump(2);
    click(233, rpickBackTop(0) - 4);   // just above the BACK band: inside the gap, nothing
    CHECK(gymOpen && gymPick, "a tap just above the BACK band does not back out");
    click(233, rpickBackTop(0) + 10);
    CHECK(!gymOpen, "a tap in the BACK band does");
  }
  {
    // The ladder: Kanto, the first nine easy leaders beaten so the second view
    // is open too.
    gymOpen = true; gymPick = false; gymRegion = 0; gymPage = 0; gymHard = false;
    pet.badges = 0x01FF;
    pump(3);
    CHECK(uiTall(), "the gym ladder is full height");
    const int per = gymRowsPerPage();
    CHECK(per > 5, "it shows more than the board's five leaders a view (%d)", per);
    CHECK(uiRimPages() == (13 + per - 1) / per, "and its view count follows (%u)", uiRimPages());
    int rx, ry, rw, rh;
    gymRowRect(per - 1, &rx, &ry, &rw, &rh);
    CHECK(rh >= 80 && rx + rw <= 466 - 44, "a row is tall and stays out of the edge strip (h=%d right=%d)", rh, rx + rw);
    click(rx + rw - 10, ry + rh - 4);
    CHECK(pickOpen && pickTrainer == per - 1, "the view's last leader answers near its corner (trainer %u)", pickTrainer);
    pickOpen = false; gymOpen = true; gymPick = false;
    pump(2);
    // Second view: its first row is leader `per`, not leader 0.
    gymPage = 1;
    pump(2);
    gymRowRect(0, &rx, &ry, &rw, &rh);
    click(rx + 20, ry + 6);
    CHECK(pickOpen && pickTrainer == per, "the second view's first row is leader %d, not 0 (got %u)", per, pickTrainer);
    pickOpen = false; gymOpen = true; gymPick = false; gymPage = 0;
    pump(2);
    int dx, dy, dw, dh;
    uiGymDifRect(&dx, &dy, &dw, &dh);
    click(233, dy + dh - 4);
    CHECK(gymOpen && gymHard, "the EASY/HARD pill answers where it is drawn");
    click(233, dy + dh - 4);
    CHECK(!gymHard, "and toggles back");
    gymLanRect(&dx, &dy, &dw, &dh);
    click(dx + dw / 2, dy + 4);
    CHECK(lanOpen && !gymOpen, "the ladder's LAN BATTLE answers where it is drawn");
    lanOpen = false;
    pet.badges = 0;
  }
  {
    // The Pokedex: its chooser, then a taller grid.
    galleryOpen = true; galleryPick = true; rpickPage = 0; galleryDetail = 0; galleryDirty = true;
    pump(3);
    CHECK(uiTall() && uiRegionRowsPerPage() > 3, "the Pokedex chooser is full height (%d a view)", uiRegionRowsPerPage());
    click(uiRegionRowX(), uiRegionRowCenterY(0));
    CHECK(galleryOpen && !galleryPick && galleryRegion == 0, "its first row opens Kanto");
    galleryFilter = 0; galleryPage = 0; galleryDirty = true;
    pump(3);
    CHECK(uiTall(), "the grid is full height");
    const int per = galleryPerPage();
    CHECK(per > 16 && galleryPages() < 10, "more than 16 a view, so Kanto takes fewer than ten (%d, %u views)",
          per, galleryPages());
    // Second view, the last cell's lower-right corner.
    galleryPage = 1; galleryDirty = true;
    pump(2);
    int cx2, cy2, cw, ch;
    uiGalleryCellRect(per - 1, &cx2, &cy2, &cw, &ch);
    CHECK(cy2 + ch < H - 60 && cx2 + cw <= 466 - 44, "the grid stays on the canvas and out of the strip");
    click(cx2 + cw - 4, cy2 + ch - 4);
    CHECK(galleryDetail == galleryAt((uint16_t)(per + per - 1)),
          "the second view's last cell opens #%d (got #%d)", galleryAt((uint16_t)(2 * per - 1)), galleryDetail);
    pump(2);
    CHECK(uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "an entry's detail is full height (square y %d)", gFrameSquareY);
    {
      int hy, gy, sy, by;
      uiDexEntryLayout(&hy, &gy, &sy, &by);
      CHECK(hy >= gInsetTop && hy + 24 < gy - 200 && gy < sy && sy + 44 < by && by + 16 < H - 40,
            "name %d, creature on %d, stats %d, BACK %d: in order, clear of the cutout and the dots",
            hy, gy, sy, by);
      CHECK(gy - 330 > hy + 24 + 12 + 16, "the creature's box is taller than the pet screen's biggest, 330 px (ground %d)", gy);
    }
    {
      // An entry is one screen: the grid behind it used to page unseen, so the
      // entry "scrolled forever" under its own scroll bar.
      const int16_t was = galleryDetail;
      int y0, y1, t0, tl;
      CHECK(uiRimPages() == 1 && !uiPhoneBarRect(&y0, &y1, &t0, &tl),
            "an entry does not page and has no scroll bar (%u views)", uiRimPages());
      swipeUp(); swipeUp(); settle();
      CHECK(galleryDetail == was && galleryPage == 1,
            "swipes up leave the entry, and the grid behind it, where they were (#%d, page %u)", galleryDetail, galleryPage);
    }
    // A tap anywhere goes back -- at the very bottom, under the hint, too.
    click(233, H - 30);
    CHECK(galleryOpen && !galleryDetail, "a tap at the bottom goes back to the grid");
    click(cx2 + cw - 4, cy2 + ch - 4);
    CHECK(galleryDetail != 0, "the entry opens again");
    click(233, H / 2);   // back to the grid
    pump(2);
    {
      // Resting between two views, a tap on the LOWER one's cell opens it, and
      // closing the entry finds the grid exactly where it was.
      uiRimSetView(0);
      pump(2);
      held(200, H / 2 + 60, 200, H / 2 - 60);
      settle();
      const uint8_t pg = galleryPage;
      const float fr = uiScrollFrac();
      int bt, bb;
      CHECK(uiScrollBandRect(&bt, &bb) && fr > 0.05f, "the grid rests between two views (%.2f)", fr);
      const int seam = bb - (int)(fr * (bb - bt));
      int c0x, c0y, c0w, c0h;
      uiGalleryCellRect(0, &c0x, &c0y, &c0w, &c0h);
      click(c0x + c0w / 2, seam + (c0y - bt) + c0h / 4);
      CHECK(galleryDetail == galleryAt((uint16_t)((pg + 1) * per)),
            "a tap under the seam opens the next view's first cell (#%d)", galleryDetail);
      click(233, H / 2);
      pump(2);
      CHECK(!galleryDetail && galleryPage == pg && fabsf(uiScrollFrac() - fr) < 0.01f,
            "and closing it leaves the grid where it was (page %u, %.2f; was %u, %.2f)",
            galleryPage, uiScrollFrac(), pg, fr);
    }
    int ft, fb;
    uiGalleryFilterBand(&ft, &fb);
    {
      int vx, vw;   // HATCHED, the second of upstream's four view buttons
      galleryViewRect(1, &vx, &vw);
      CHECK(vw >= uiTapFinger() - 10 && fb - ft >= 44, "the view buttons are finger-sized (%dx%d)", vw, fb - ft);
      // every label fits its button, in every language (they are sized to it)
      int worst = 1000;
      for (uint8_t l = 0; l < LANG_COUNT; l++) {
        setLang((Lang)l);
        int prev = 0;
        for (uint8_t i = 0; i < 4; i++) {
          int bx, bw;
          galleryViewRect(i, &bx, &bw);
          const int spare = bw - uiGalleryViewLabelW(i);
          if (spare < worst) worst = spare;
          if (i && bx < prev) worst = -1000;   // overlapping its neighbour
          prev = bx + bw;
        }
        if (prev > 466 - 20) worst = -1000;    // off the canvas or into the strip
      }
      setLang(LANG_EN);
      CHECK(worst >= 16, "each view label fits its button in all languages (worst spare %d px)", worst);
      click(vx + vw - 3, fb - 3);
      CHECK(galleryFilter == 1 && galleryOpen, "a view button answers at its lower-right corner");
    }
    galleryFilter = 0;
    click(233, ft - 6);
    // the header above them no longer leaves (upstream #24); the arrow does
    CHECK(galleryOpen && galleryFilter == 0, "a tap above the buttons does nothing");
    galleryOpen = false;
    galleryDirty = true;
  }

  // ---- explore, the bag, settings (Phase 4 step 5) ----
  {
    uiTileGo(T_EXPLORE);   // EXPLORE
    pump(3);
    CHECK(exploreOpen && uiTall(), "explore is full height");
    gfx->frameReady = false;
    pump(5);   // past one 100 ms render period
    CHECK(gfx->frameReady && gFrameSquareY == -1, "and flushes as a full-height frame (%d)", gFrameSquareY);
    int regY, regH, difY, difH, btnY, btnH;
    uiExploreRects(&regY, &regH, &difY, &difH, &btnY, &btnH);
    CHECK(regY > H / 2 && btnY > difY && difY > regY && btnH >= uiTapFinger(),
          "its controls sit in the lower half, EXPLORE nearest the thumb (reg %d dif %d btn %d)", regY, difY, btnY);
    const uint8_t r0 = exploreRegion;
    click(466 - 24 - 10, regY + regH - 4);   // the right arrow, near its lower corner
    CHECK(exploreRegion != r0, "the region's right arrow answers where it is drawn (%u -> %u)", r0, exploreRegion);
    click(30, regY + regH - 4);              // and the left one
    CHECK(exploreRegion == r0, "the left arrow steps back (%u)", exploreRegion);
    const bool h0 = exploreHard;
    click(233, difY + difH - 3);
    CHECK(exploreHard != h0, "the EASY/HARD pill answers near its lower edge");
    click(233, difY + difH - 3);
    click(233, btnY + btnH - 4);
    CHECK(battleOpen && !exploreOpen, "EXPLORE answers near its lower edge and starts a wild fight");
    battleOpen = false;
    pump(2);
  }
  {
    // Every item, so the bag spans more than one view.
    for (ItemKey k = IT_POKEBALL; k < ITEM_COUNT; k++) bag.add(k, 2);
    bagOpen = true; bagPage = 0;
    pump(3);
    CHECK(uiTall(), "the bag is full height");
    const int per = bagPerPage();
    CHECK(per > 5 && bagPages() == (bag.distinctCount() + per - 1) / per,
          "more than the board's five rows a view (%d), and the views follow (%u)", per, bagPages());
    // PROTEIN, wherever it is: its view, then its row near the lower edge.
    uint8_t idx = 0;
    while (idx < bag.distinctCount() && bag.keyAt(idx) != IT_PROTEIN) idx++;
    CHECK(idx >= per, "PROTEIN is past the first view (index %u), so the mapping is exercised", idx);
    bagPage = (uint8_t)(idx / per);
    pump(2);
    int rx, ry, rw, rh;
    bagRowRect(idx % per, &rx, &ry, &rw, &rh);
    pet.trAtk = 0;
    const uint8_t had = bag.count(IT_PROTEIN);
    click(rx + rw - 10, ry + rh - 4);
    CHECK(bag.count(IT_PROTEIN) == had - 1 && pet.trAtk > 0,
          "PROTEIN's row answers where it is drawn (count %u -> %u, atk %u)", had, bag.count(IT_PROTEIN), pet.trAtk);
    pump(80);   // let the message go
    click(233, H - 60);
    CHECK(!bagOpen, "a tap off the rows closes the bag");
  }
  {
    // Settings at full height is ONE scrolling column: upstream's three pages
    // (options, clock, game) and the phone's own block under them, each page
    // answering in its own square. Opening on a page scrolls to it.
    clockOpen = true; clockPage = 1; resetConfirm = false;
    pump(3);
    int bt, bb;
    CHECK(uiTall() && uiScrollBandRect(&bt, &bb), "settings is full height and scrolls");
    int oyT, oyO, oyG;
    uiClockTallOy(&oyT, &oyO, &oyG);
    CHECK(oyO < oyT && oyT < oyG, "options, then the clock, then the game page (%d %d %d)", oyO, oyT, oyG);
    // the clock section: HOUR + (board x 170..228, y 184..242; upstream moved it up 6)
    const int h0 = clockH;
    CHECK(oyT + 242 > bt && oyT + 242 < bb, "opened on the clock, its buttons are on screen (%d)", oyT + 242);
    click(199, oyT + 242 - 3);
    CHECK(clockH == (h0 + 1) % 24, "the clock's HOUR + answers in its section (%d -> %d)", h0, clockH);
    // the options section: VOL + at the row's right end
    clockOpen = false; pump(2);
    clockOpen = true; clockPage = 0; pump(3);
    uiClockTallOy(&oyT, &oyO, &oyG);
    audioSetVolume(5);
    int rx, ry, rw, rh;
    setRowRect(1, &rx, &ry, &rw, &rh);
    click(rx + rw - 10, oyO + ry + rh - 3);
    CHECK(audioVolume() == 6, "VOL + answers in the options section (%u)", audioVolume());
    // Upstream's STEPS switch drives the board's IMU counter. The phone counts
    // its own steps, so with fork features on the row is not drawn and a tap
    // where it would be changes nothing. Off (the board), the same tap toggles:
    // the companion that proves the tap is aimed at the row.
    {
      setRowRect(uiSetStepsRow(), &rx, &ry, &rw, &rh);
      const bool was = gStepCounterEnabled;
      forkSetFeatures(false);
      click(rx + rw / 2, oyO + ry + rh / 2);
      CHECK(gStepCounterEnabled != was, "on the board, STEPS toggles where the test taps");
      setStepCounter(was);
      forkSetFeatures(true);
      const bool flick = forkFlickOn();
      click(rx + rw / 2, oyO + ry + rh / 2);
      CHECK(gStepCounterEnabled == was, "on the phone, upstream's STEPS switch is not there");
      // ...and flick to throw has the row instead (fork.h section 9)
      CHECK(forkFlickOn() != flick, "on the phone, the row is the flick-to-throw switch");
      click(rx + rw / 2, oyO + ry + rh / 2);
      CHECK(forkFlickOn() == flick, "...and a second tap turns it back");
      forkSetFeatures(false);
    }
    // RESET is on the game page: it opens the confirm; NO closes it, where the
    // centred dialog draws it
    clockOpen = false; pump(2);
    clockOpen = true; clockPage = 2; pump(3);
    uiClockTallOy(&oyT, &oyO, &oyG);
    const int resetY = oyG + uiGameResetY();
    CHECK(resetY > bt && resetY < bb, "opened on the game page, RESET GAME is on screen (%d)", resetY);
    click(233, resetY);
    CHECK(resetConfirm, "RESET asks first");
    {
      int ax, ay, aw, ah, nx, ny, nw, nh;
      uiResetRect(0, &ax, &ay, &aw, &ah);
      uiResetRect(1, &nx, &ny, &nw, &nh);
      CHECK(ah >= 80 && ny > ay + ah, "the reset dialog's buttons are finger-sized and stacked (%d)", ah);
      click(nx + 3, ny + nh - 3);   // NO at its lower-left corner
    }
    CHECK(clockOpen && !resetConfirm, "NO answers at its lower-left corner");

    // The phone's BACK UP / RESTORE: nothing without a host to answer them...
    CHECK(!uiSaveBtnRect(0, nullptr, nullptr, nullptr, nullptr), "no host, no backup buttons");
    // ...and with one, in the phone's block under the game page, finger-sized
    gHostSaveBackup = countBackup;
    gHostSaveRestore = countRestore;
    clockOpen = false; pump(2);
    clockOpen = true; clockPage = 3; pump(3);   // the phone's block: the column's last item
    uiClockTallOy(&oyT, &oyO, &oyG);
    int bx[2], by[2], bw[2], bh[2];
    const bool have = uiSaveBtnRect(0, &bx[0], &by[0], &bw[0], &bh[0]) &&
                      uiSaveBtnRect(1, &bx[1], &by[1], &bw[1], &bh[1]);
    CHECK(have && by[0] > oyG + uiGameResetY() && by[0] > bt && by[0] + bh[0] < bb && bh[0] >= uiTapFinger(),
          "BACK UP and RESTORE sit under the game page, on screen, a finger tall (y %d, h %d)", by[0], bh[0]);
    if (have) {
      click(bx[0] + 2, by[0] + 2);
      CHECK(gBackups == 1 && gRestores == 0, "BACK UP answers at its top-left corner");
      click(bx[1] + bw[1] - 2, by[1] + bh[1] - 2);
      CHECK(gBackups == 1 && gRestores == 1, "RESTORE answers at its bottom-right corner");
      click((bx[0] + bw[0] + bx[1]) / 2, by[0] + bh[0] / 2);
      CHECK(gBackups == 1 && gRestores == 1 && clockOpen, "the gap between them does nothing");
      // the reset confirm is modal: RESTORE under it does nothing
      resetConfirm = true; pump(2);
      click(bx[1] + bw[1] / 2, by[1] + bh[1] / 2);
      CHECK(resetConfirm && gRestores == 1, "RESTORE does not answer under the reset confirm");
      {
        int nx, ny, nw, nh;
        uiResetRect(1, &nx, &ny, &nw, &nh);
        click(nx + nw - 3, ny + 3);
      }
      CHECK(!resetConfirm, "NO answers at its upper-right corner");
    }
    gHostSaveBackup = gHostSaveRestore = nullptr;
    clockOpen = false;
    pump(2);
  }

  // The training submenu: the menu's sheet arrangement, rows answering where
  // drawn. Taps aim at row EDGES, for the menu's reason: a centred tap would
  // also land in the board's row of the same index shifted into the square.
  {
    trainOpen = true;
    gfx->frameReady = false;
    pump(5);
    CHECK(uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "training is full height and flushes as such (%d)", gFrameSquareY);
    int px, py, pw, ph, rx, ry, rw, rh;
    uiTrainPanelRect(&px, &py, &pw, &ph);
    CHECK(py + ph <= H - gInsetBot && py + ph >= H - gInsetBot - 80,
          "the sheet ends by the bottom edge (%d)", py + ph);
    uiTrainRowRect(0, &rx, &ry, &rw, &rh);
    CHECK(rh >= uiTapFinger() && rw > 466 / 2 + 100,
          "a training row is finger-sized and spans the width (%dx%d)", rw, rh);
    // between two rows: inside the sheet, nothing starts
    int r1y;
    uiTrainRowRect(1, nullptr, &r1y, nullptr, nullptr);
    click(233, (ry + rh + r1y) / 2);
    CHECK(trainOpen && !memoOpen, "a tap between training rows keeps it open");
    // above the sheet is the dimmed pet: a tap there closes it
    click(233, py - 12);
    CHECK(!trainOpen && !memoOpen, "a tap above the sheet closes training");
    // TYPES (the quiz, in the memory game's old row), at its bottom-right corner
    trainOpen = true; pump(2);
    uiTrainRowRect(3, &rx, &ry, &rw, &rh);
    click(rx + rw - 3, ry + rh - 3);
    CHECK(!trainOpen && memoOpen, "TYPES answers at its bottom-right corner");
    // The type quiz: the board's layout spread down a full-height frame.
    // The minigames were the last square screens; see the games block below.
    gfx->frameReady = false;
    pump(5);
    CHECK(uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the type quiz flushes as a full-height frame (%d)", gFrameSquareY);
    leaveMemo();
    pump(2);
  }

  // The keyboard (step 6): bigger keys at the bottom, answering where drawn.
  {
    openKeyboardFor(1);   // KB_TRAINER: commits to the trainer name
    gfx->frameReady = false;
    pump(5);
    CHECK(kbOpen && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the keyboard is full height and flushes as such (%d)", gFrameSquareY);
    int kx, ky, kw, kh, ax, ay, aw, ah;
    uiKbKeyRect(29, &kx, &ky, &kw, &kh);
    CHECK(ky + kh <= H - gInsetBot && ky + kh >= H - gInsetBot - 60,
          "the keys end just above the bottom edge, by the thumb (bottom %d)", ky + kh);
    CHECK(kh >= uiTapFinger(), "a key is finger-sized (%d >= %d)", kh, uiTapFinger());
    uiKbKeyRect(0, &ax, &ay, &aw, &ah);
    CHECK(ay > H / 3, "and start below the name field's third (y=%d)", ay);
    // clear whatever name is there, at DEL's top-left corner
    uiKbKeyRect(28, &kx, &ky, &kw, &kh);
    for (int i = 0; i < 12; i++) click(kx + 3, ky + 3);
    CHECK(nameBuf[0] == 0, "DEL answers at its top-left corner (left '%s')", nameBuf);
    // A at its bottom-right corner, Z (25) at its top-left, O (14) in its middle
    click(ax + aw - 3, ay + ah - 3);
    uiKbKeyRect(25, &kx, &ky, &kw, &kh);
    click(kx + 3, ky + 3);
    uiKbKeyRect(14, &kx, &ky, &kw, &kh);
    click(kx + kw / 2, ky + kh / 2);
    CHECK(!strcmp(nameBuf, "AZO"), "keys answer at their corners ('%s')", nameBuf);
    // The board's A, shifted as a square screen would be: under the field on
    // the phone, so it must not type anything. Nor may the band just above A.
    click(40 + 29, 150 + 23 + uiSquareOy());
    click(ax + aw / 2, ay - 8);
    CHECK(!strcmp(nameBuf, "AZO"), "nothing above the keys types ('%s')", nameBuf);
    uiKbKeyRect(29, &kx, &ky, &kw, &kh);
    click(kx + kw - 3, ky + kh - 3);
    CHECK(!kbOpen && !strcmp(pet.trainerName, "AZO"),
          "OK at its bottom-right corner commits ('%s')", pet.trainerName);
    pump(2);
  }

  // The battle screen: full height, with its grid answering where it is drawn.
  startBattle(25, 20);
  pump(3);
  while (btlMsgCount) { click(233, H / 2); }   // the opening narration
  CHECK(battleOpen && uiTall(), "the battle is full height");
  gfx->frameReady = false;
  pump(5);   // past one 100 ms render period
  CHECK(gfx->frameReady && gFrameSquareY == -1, "it flushes as a full-height frame (%d)", gFrameSquareY);
  int bx, by, bw, bh;
  uiBtlCellRect(2, &bx, &by, &bw, &bh);
  CHECK(by > H / 2 && by + bh <= H - gInsetBot, "the grid sits in the lower half, on the canvas (y=%d)", by);
  CHECK(bh >= uiTapFinger(), "a cell is finger-sized (%d >= %d)", bh, uiTapFinger());
  // Where FIGHT is on the board, shifted as a square screen would be: on the
  // full-height battle that is scenery, so nothing may happen.
  click(69 + 80, 270 + 27 + uiSquareOy());
  CHECK(btlMenu == 0, "a tap at the board's FIGHT position does nothing here");
  uiBtlCellRect(0, &bx, &by, &bw, &bh);
  click(bx + bw / 2, by + bh / 2);
  CHECK(btlMenu == 1, "FIGHT answers where it is drawn");
  uiBtlBackRect(&bx, &by, &bw, &bh);
  click(bx + bw / 2, by + bh / 2);
  CHECK(btlMenu == 0, "BACK answers where it is drawn");
  uiBtlCellRect(2, &bx, &by, &bw, &bh);
  click(bx + bw / 2, by + bh - 4);
  CHECK(btlMenu == 2, "the bottom row (POKEMON) answers near its lower edge");

  // The move picker: bigger rows, more of them a view, each answering where
  // it is drawn. A banked level 60 member has a learnset long enough to page.
  {
    battleOpen = false;
    pump(2);
    PartyMon m; m.dex = 6; m.level = 60;   // CHARIZARD
    for (int k = 0; k < 4; k++) m.moves[k] = 0;
    party.replaceAt(0, m);
    movePickParty = 1; movePickSlot = 2; movePickPage = 0;
    movePickOpen = true;
    gfx->frameReady = false;
    pump(5);
    uint8_t all[64];
    const uint8_t n = learnableList(all, sizeof(all));
    const uint8_t per = movePickPerPage();
    CHECK(movePickOpen && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the move picker is full height and flushes as such (%d)", gFrameSquareY);
    CHECK(n > per && per > 5 && uiRimPages() == (n + per - 1) / per,
          "more than the board's five rows a view (%u of %u), and the views follow (%u)", per, n, uiRimPages());
    int rx, ry, rw, rh;
    uiMovePickRowRect(per - 1, &rx, &ry, &rw, &rh);
    CHECK(rh >= uiTapFinger() - 12 && rw > 466 / 2 + 100 && ry + rh < H - gInsetBot - 60,
          "a row is tall, wide, and the view's last stays above BACK (%dx%d, bottom %d)", rw, rh, ry + rh);
    // the view's last row, at its top-left corner
    click(rx + 3, ry + 3);
    CHECK(!movePickOpen && party.slots[0].moves[2] == all[per - 1],
          "the view's last row answers at its corner (slot holds %u, want %u)", party.slots[0].moves[2], all[per - 1]);
    // the second view's first row, at its bottom-right corner: move `per`, not 5
    movePickOpen = true; movePickPage = 1; movePickSlot = 3;
    pump(3);
    uiMovePickRowRect(0, &rx, &ry, &rw, &rh);
    click(rx + rw - 3, ry + rh - 3);
    CHECK(!movePickOpen && party.slots[0].moves[3] == all[per],
          "the second view's first row is move %u (slot holds %u, want %u)", per, party.slots[0].moves[3], all[per]);
    // a swipe up pages; a tap off the rows backs out
    movePickOpen = true; movePickPage = 0;
    pump(3);
    scrollToView(1);
    CHECK(movePickOpen && movePickPage == 1, "the picker scrolls to its second view (page %u)", movePickPage);
    click(233, H - gInsetBot - 20);
    CHECK(!movePickOpen, "a tap off the rows backs out");
    movePickParty = 0; movePickPage = 0;
    pump(2);
  }

  // The learn prompt: the offer at the top as a full row, your four by the
  // thumb, SKIP at the bottom. Raised the way the --shot does it, on the
  // shot's CHARIZARD: a level 1 CHARMANDER knows all its level 1 moves
  // already, so it would have nothing to offer.
  {
    pet.dbgHatchAs(6, false);
    pet.sleeping = false;
    // Re-hatching leaves whatever was queued for the previous creature;
    // answer it first, or the offer below can be a move already known.
    for (int k = 0; k < 16 && pet.hasLearnOffer(); k++) pet.declineLearn();
    pet.relearnFromLevel();
    pet.lastLearnLevel = 0;
    pet.checkLearnGates();
    gfx->frameReady = false;
    pump(5);
    CHECK(pet.hasLearnOffer() && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the learn prompt is full height and flushes as such (%d)", gFrameSquareY);
    int rx, ry, rw, rh, sx, sy, sw, sh;
    uiLearnSkipRect(&sx, &sy, &sw, &sh);
    uiLearnRowRect(3, &rx, &ry, &rw, &rh);
    CHECK(sh >= uiTapFinger() && sy + sh >= H - gInsetBot - 80 && ry + rh < sy,
          "SKIP is finger-sized at the bottom, under the fourth row (%d..%d, row ends %d)", sy, sy + sh, ry + rh);
    CHECK(rh >= uiTapFinger(), "a row is finger-sized (%d)", rh);
    // the gap between the offer and the four answers nothing: the prompt is modal
    const uint8_t offer = pet.learnOffer();
    uint8_t before[4];
    for (int k = 0; k < 4; k++) before[k] = pet.moves[k];
    uiLearnRowRect(0, &rx, &ry, &rw, &rh);
    click(233, ry - 20);
    CHECK(pet.hasLearnOffer() && pet.learnOffer() == offer && !memcmp(before, pet.moves, 4),
          "a tap above the four does nothing");
    // the fourth row at its bottom-right corner takes the offer
    uiLearnRowRect(3, &rx, &ry, &rw, &rh);
    click(rx + rw - 3, ry + rh - 3);
    CHECK(before[3] != offer && pet.moves[3] == offer && !memcmp(before, pet.moves, 3),
          "the fourth row answers at its corner (slot 3 holds %u, want %u)", pet.moves[3], offer);
    // SKIP at its top-left corner, for every offer left -- at least one, so
    // the check below cannot pass by there being nothing to skip
    if (!pet.hasLearnOffer()) { pet.lastLearnLevel = 0; pet.checkLearnGates(); }
    CHECK(pet.hasLearnOffer(), "there is an offer left to skip");
    int guard = 0;
    while (pet.hasLearnOffer() && guard++ < 16) {
      uint8_t mv[4];
      for (int k = 0; k < 4; k++) mv[k] = pet.moves[k];
      const uint8_t o = pet.learnOffer();
      pump(2);
      click(sx + 3, sy + 3);
      if (!memcmp(mv, pet.moves, 4) && (!pet.hasLearnOffer() || pet.learnOffer() != o)) continue;
      guard = 99;
    }
    CHECK(!pet.hasLearnOffer() && guard >= 1 && guard < 99,
          "SKIP answers at its corner and changes no move (%d skipped)", guard);
    pump(2);
  }

  // Team select: every candidate in one view, BACK and FIGHT by the thumb.
  // Last in the file because FIGHT starts a battle.
  {
    battleOpen = false;
    pump(2);
    for (int i = 0; i < 6; i++) {
      PartyMon m; m.dex = (int16_t)(1 + 3 * i); m.level = (uint8_t)(30 + i);
      party.replaceAt(i, m);
    }
    pickRegion = 0; gymRegion = 0;
    pickTrainer = 0; pickHard = true;   // BROCK on hard: a cap of 2
    pickPage = 0;
    pickDefault(2);
    pickOpen = true;
    gfx->frameReady = false;
    pump(5);
    CHECK(pickOpen && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "team select is full height and flushes as such (%d)", gFrameSquareY);
    CHECK(pickPerPage() >= 7 && uiRimPages() == 1,
          "all seven candidates share one view (%u a view, %u views)", pickPerPage(), uiRimPages());
    int cx0, cy0, cw, ch, bx, by, bw, bh;
    uiPickCellRect(6, &cx0, &cy0, &cw, &ch);
    CHECK(cw >= uiTapFinger() && ch >= uiTapFinger(), "a card is finger-sized (%dx%d)", cw, ch);
    uiPickButtonRect(true, &bx, &by, &bw, &bh);
    CHECK(bh >= uiTapFinger() && by > cy0 + ch && by + bh >= H - gInsetBot - 80,
          "FIGHT is finger-sized, under the grid, by the bottom edge (y=%d h=%d)", by, bh);
    {
      // Names stay inside their card: a long one was drawn from left of its
      // cursor, over the card's border. Every candidate chosen, so every card
      // has its order disc on the right as well.
      const char *longest[6] = { "ARAQUANID", "RAYQUAZA", "POLTCHAGEIST", "FLETCHINDER", "MEDICHAM", "BLAZIKEN" };
      PartyMon was[6];
      const uint16_t maskWas = squadMask;
      for (int i = 0; i < 6; i++) {
        was[i] = party.slots[i];
        for (int d = 1; d <= DEX_COUNT; d++)
          if (!strcmp(DEX_TBL[d].name, longest[i])) party.slots[i].dex = (int16_t)d;
        if (i == 4) strcpy(party.slots[i].nick, "WWWWWWWWWWW");
      }
      squadMask = 0x7F;
      pump(3);
      for (int i = 1; i <= 6; i++) {
        int x, y, w, h;
        uiPickCellRect(i, &x, &y, &w, &h);
        const uint16_t *fb = gfx->buffer();
        const uint16_t card = fb[(size_t)(y + 32) * 466 + x + 7];   // bare card, under the name
        auto inkIn = [&](int x0, int x1, int y0, int y1) {
          int n = 0;
          for (int r = y0; r < y1; r++)
            for (int c = x0; c < x1; c++) if (fb[(size_t)r * 466 + c] != card) n++;
          return n;
        };
        const int left = inkIn(x + 5, x + 11, y + 12, y + 30);
        const int disc = inkIn(x + w - 40, x + w - 36, y + 8, y + 30);
        const int name = inkIn(x + 12, x + w - 40, y + 8, y + 30);
        const int right = inkIn(x + w - 7, x + w - 4, y + 38, y + h - 14);
        CHECK(name > 40 && !left && !disc && !right,
              "card %d's name (%s) keeps its margins (ink %d; left %d, by the disc %d, right %d)",
              i, party.slots[i - 1].nick[0] ? party.slots[i - 1].nick : longest[i - 1], name, left, disc, right);
        // the level and the type start in one column
        const int tx = x + w - 106;
        auto firstInk = [&](int y0) {
          for (int c = tx - 6; c < x + w - 8; c++) if (inkIn(c, c + 1, y0, y0 + 16)) return c - tx;
          return 99;
        };
        const int a = firstInk(y + 40), b = firstInk(y + 68);
        CHECK(abs(a - b) <= 2 && a >= -1, "and its level and type line up (%d, %d)", a, b);
      }
      for (int i = 0; i < 6; i++) party.slots[i] = was[i];
      squadMask = maskWas;
      pump(3);
    }
    // the seventh candidate, at its bottom-right corner: off the board's page
    click(cx0 + cw - 3, cy0 + ch - 3);
    CHECK((squadMask & (1 << 6)) && pickChosen() == 3, "the 7th card answers at its corner (chosen %u)", pickChosen());
    click(bx + bw / 2, by + bh / 2);
    CHECK(pickOpen && !battleOpen, "FIGHT stays inert over the cap");
    // the first card, at its top-left corner, back under the cap
    uiPickCellRect(0, &cx0, &cy0, &cw, &ch);
    click(cx0 + 3, cy0 + 3);
    CHECK(!(squadMask & 1) && pickChosen() == 2, "the 1st card answers at its corner (chosen %u)", pickChosen());
    // The order you tap is the order you fight in: drop the 2nd card and take
    // it back, and the 7th, picked before it now, leads.
    uiPickCellRect(1, &cx0, &cy0, &cw, &ch);
    click(cx0 + cw / 2, cy0 + ch / 2);
    click(cx0 + cw / 2, cy0 + ch / 2);
    CHECK(pickChosen() == 2 && pickOrderOf(6) == 1 && pickOrderOf(1) == 2,
          "a card taken back goes to the end of the order (7th is #%u, 2nd is #%u)", pickOrderOf(6), pickOrderOf(1));
    // BACK at its top-left corner
    uiPickButtonRect(false, &bx, &by, &bw, &bh);
    click(bx + 3, by + 3);
    CHECK(!pickOpen && gymOpen, "BACK answers at its corner and returns to the gym");
    gymOpen = false;
    pickOpen = true; pump(3);
    uiPickButtonRect(true, &bx, &by, &bw, &bh);
    click(bx + bw - 3, by + bh - 3);
    CHECK(!pickOpen && battleOpen, "FIGHT answers at its corner and starts the fight");
    CHECK(btlYou.dex == party.slots[5].dex && btlSquad[1].dex == party.slots[0].dex,
          "the fight goes in the picked order: #1 leads (lead dex %d, then %d)", btlYou.dex, btlSquad[1].dex);

    // ...and that fight's win screen, at full height like the battle it
    // follows, not a square dropped into the middle of it.
    btlWinUntil = deadlineIn(60000);
    gfx->frameReady = false;
    pump(5);
    CHECK(battleOpen && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the win screen is full height and flushes as such (%d)", gFrameSquareY);
    click(233, H - gInsetBot - 30);   // the BACK hint at the bottom edge
    CHECK(!battleOpen && btlWinUntil == 0, "a tap at the BACK hint leaves the fight");
  }

  {
    // ---- the LAN screen: HOST/JOIN, FIGHT, AGAIN and BACK, from a known state ----
    battleOpen = false; btlLink = false; pickOpen = false; gymOpen = false;
    lan.state = LINK_OFF;
    lanOpen = true;
    gfx->frameReady = false;
    pump(5);
    CHECK(onScreen("lan") && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the LAN screen is full height (screen %u, square y %d)", uiCurrentScreen(), gFrameSquareY);
    int hx, hy, hw, hh, jx, jy, jw, jh;
    uiLanButtonRect(0, &hx, &hy, &hw, &hh);
    uiLanButtonRect(1, &jx, &jy, &jw, &jh);
    CHECK(hh >= uiTapFinger() && jh >= uiTapFinger() && hy > H / 2 && jy > hy + hh &&
          jy + jh < uiLanBackTop(),
          "HOST and JOIN are finger-sized, low, apart and above BACK (%d..%d, back %d)",
          hy, jy + jh, uiLanBackTop());
    click(233, (hy + hh + jy) / 2);   // the gap between them
    CHECK(lanOpen && !pickOpen, "a tap between HOST and JOIN does nothing");
    click(233, hy - 12);              // just above HOST
    CHECK(lanOpen && !pickOpen, "a tap above HOST does nothing");
    click(jx + jw - 4, jy + jh - 4);  // JOIN, lower-right corner
    CHECK(pickOpen && !lanOpen && pickTrainer == 0xFF && !lanWantHost,
          "JOIN answers at its corner and opens the LAN team select");
    pickOpen = false; lanOpen = true; pump(2);
    click(hx + 4, hy + 4);            // HOST, upper-left corner
    CHECK(pickOpen && !lanOpen && lanWantHost, "HOST answers at its corner");
    // FIGHT on the team select brings the radio up; there is none here, so
    // the screen must say that, not blame a peer that was never heard
    {
      int fx, fy, fw, fh;
      uiPickButtonRect(true, &fx, &fy, &fw, &fh);
      click(fx + fw / 2, fy + fh / 2);
      CHECK(lanOpen && lan.state == LINK_REFUSED && !strcmp(lanStatusText(), T(S_LAN_NORADIO)),
            "no radio says so (\"%s\")", lanStatusText());
    }
    pickOpen = false; lanOpen = true; lan.state = LINK_OFF; pump(2);
    click(233, uiLanBackTop() - 6);   // between JOIN and the BACK band
    CHECK(lanOpen, "a tap just above the BACK band stays");
    click(233, uiLanBackTop() + 10);
    CHECK(!lanOpen, "a tap in the BACK band leaves");

    // READY: a paired rival, faked where the radio would have finished
    lan.begin(true, "A");
    LinkMon m = {};
    m.dex = 4; m.level = 20; m.maxHp = 50;
    for (int k = 0; k < SI_COUNT; k++) m.base[k] = 30;
    snprintf(m.name, sizeof(m.name), "%s", "CHAR");
    lan.mine[0] = m; lan.mineN = 1;
    lan.theirs[0] = m; lan.theirsN = 1;
    snprintf(lan.peerName, sizeof(lan.peerName), "%s", "MISTY");
    lan.state = LINK_READY;
    lanOpen = true;
    pump(2);
    int ax, ay, aw, ah;
    uiLanActionRect(&ax, &ay, &aw, &ah);
    CHECK(ah >= uiTapFinger() && ay == jy, "FIGHT is finger-sized, where JOIN was (y=%d h=%d)", ay, ah);
    click(233, ay - 12);
    CHECK(lanOpen && !battleOpen, "a tap above FIGHT does nothing");
    click(ax + aw - 4, ay + ah - 4);
    CHECK(!lanOpen && battleOpen && btlLink, "FIGHT answers at its corner and starts the linked fight");
    battleOpen = false; btlLink = false;

    // DONE: AGAIN goes back to READY without leaving
    lan.state = LINK_DONE;
    lanOpen = true;
    pump(2);
    click(ax + 4, ay + 4);
    CHECK(lanOpen && lan.state == LINK_READY, "AGAIN answers at its corner (state %u)", lan.state);
    click(233, H - gInsetBot - 30);   // the BACK hint at the bottom edge
    CHECK(!lanOpen && lan.state == LINK_OFF, "the BACK hint leaves and drops the link");
  }
  {
    // ---- the transfer screen: a sprite pack streaming in ----
    emuAdvanceMs(1);
    sdTransferAt = millis();
    sdTransferFiles = 12;
    pump(1);                 // the screen changes, and starts its 1 s pace
    gfx->frameReady = false;
    emuAdvanceMs(1100);      // still inside the 3 s idle window
    pump(1);
    CHECK(onScreen("transfer") && uiTall() && gfx->frameReady && gFrameSquareY == -1,
          "the transfer screen is full height (screen %u, square y %d)", uiCurrentScreen(), gFrameSquareY);
    int ty, cy, hy, cs;
    uiTransferLines(&ty, &cy, &hy, &cs);
    CHECK(ty > gInsetTop && ty < cy && cy + 8 * cs < hy && hy < H - 40 && cy > H / 2 - 100 && cy < H / 2 + 100,
          "its lines are in order and centred on the canvas (%d, %d, %d)", ty, cy, hy);
    sdTransferAt = 0;
    pump(1);
    CHECK(!onScreen("transfer"), "and it ends when the transfer does");
  }

  // The splice on the screens that redraw differently from the lists: the
  // Pokedex grid draws only when marked dirty, and the card stacks pages.
  {
    auto splices = [&](const char *what) {
      int bt, bb;
      if (!uiScrollBandRect(&bt, &bb)) { CHECK(false, "%s scrolls", what); return; }
      held(233, 750, 233, 550);
      const int BH = bb - bt, f = (int)(uiScrollFrac() * BH), v = uiRimPage();
      CHECK(f > 100, "%s rests between two views after a drag (%d px)", what, f);
      pump(5);
      std::vector<uint16_t> shot(gfx->buffer(), gfx->buffer() + (size_t)466 * H);
      // The back arrow floats over the band's top-left corner and is drawn
      // once over the spliced frame, so its own rectangle is left out on
      // either row; every other column is compared.
      int ax, ay, aw, ah;
      uiBackArrowRect(&ax, &ay, &aw, &ah);
      auto same = [&](const uint16_t *a, int ya, const uint16_t *b, int yb) {
        const bool arrow = uiBackArrowOn() && ((ya >= ay && ya < ay + ah) || (yb >= ay && yb < ay + ah));
        for (int x = arrow ? ax + aw : 0; x < 466 - 44; x++) if (a[x] != b[x]) return false;
        return true;
      };
      uiRimSetView(v + 1);
      pump(5);
      bool seam = true, body = true;
      for (int r = 0; r < f; r += 5) seam &= same(&shot[(size_t)(bb - f + r) * 466], bb - f + r, gfx->buffer() + (size_t)(bt + r) * 466, bt + r);
      uiRimSetView(v);
      pump(5);
      for (int r = 0; r < BH - f; r += 5) body &= same(&shot[(size_t)(bt + r) * 466], bt + r, gfx->buffer() + (size_t)(bt + f + r) * 466, bt + f + r);
      CHECK(body && seam, "%s shows this view moved up and the next under it (body %d, seam %d)", what, body, seam);
      // ... and the scroll bar's lane holds one bar, not pieces of two: away
      // from the thumb's columns (x 448..459, asked of the bar) the lane is
      // the page colour, below the track there is nothing, and down the
      // thumb's edge column -- right of the track -- exactly one thumb's rows
      int y0, y1, t0, tl;
      const bool has = uiPhoneBarRect(&y0, &y1, &t0, &tl);
      const uint16_t bg = shot[(size_t)(bt + 5) * 466 + 466 - 4];
      bool lane = has;
      for (int r = bt; r < bb; r += 3)
        for (int x = 466 - 20; x < 466; x++)
          if ((x < 448 || x > 459) && shot[(size_t)r * 466 + x] != bg) lane = false;
      bool bar = true;
      for (int r = y1 + 4; r < bb; r += 3)   // below the bar's own track
        for (int x = 448; x <= 459; x++)
          if (shot[(size_t)r * 466 + x] != bg) bar = false;
      int rows = 0;
      for (int r = bt; r < bb; r++) if (shot[(size_t)r * 466 + 449] != bg) rows++;
      if (rows > tl || rows < tl - 12) bar = false;
      CHECK(lane && bar, "%s keeps its scroll bar whole (lane %d, bar %d: thumb rows %d of %d)", what, lane, bar, rows, tl);
    };
    uiTileGo(T_DEX);   // DEX
    pump(2);
    galleryPick = false; galleryRegion = 0; galleryPage = 0; galleryDirty = true;
    pump(3);
    splices("the Pokedex grid");
    uiTileGo(T_PET);
    pump(2);
    cardOpen = true; cardPage = 0;
    pump(3);
    // The card is one column scrolled by the pixel, never two views spliced:
    // after a drag the frame is the one before it moved up by the scroll.
    {
      int bt, bb;
      CHECK(uiScrollBandRect(&bt, &bb), "the creature card scrolls");
      std::vector<uint16_t> before(gfx->buffer(), gfx->buffer() + (size_t)466 * H);
      const float p0 = uiStackScrollPos();
      held(233, 600, 233, 450);
      const int d = (int)(uiStackScrollPos() - p0);
      int rows = 0, match = 0;
      for (int r = bt; r + d < bb; r += 3) {
        rows++;
        bool same = true;
        for (int x = 90; x < 466 - 20 && same; x++)
          same = gfx->buffer()[(size_t)r * 466 + x] == before[(size_t)(r + d) * 466 + x];
        match += same;
      }
      // the creature's sprite animates, so not every row; nearly all
      CHECK(d > 100 && match * 10 >= rows * 9, "the creature card moves up %d px as one piece (%d of %d rows)", d, match, rows);
    }
    cardOpen = false;
    pump(2);

    // The medals tile stacks its board pages like the card and scrolls the
    // same way. Upstream's two pages share one view, so it is the fork's steps
    // page (switch on, as in the app) that gives it a second view to scroll to.
    forkSetFeatures(true);
    gForkHost.stepsStatus = [] { return (uint8_t)FORK_STEPS_OFF; };
    static int asks = 0;
    gForkHost.askSteps = [](bool) { asks++; };
    uiTileGo(T_MEDALS);
    pump(3);
    CHECK(medalsOpen && uiTall() && gFrameSquareY == -1, "the medals screen is full height");
    CHECK(uiRimPages() >= 3, "its pages stack into one column (%u)", uiRimPages());
    held(233, 800, 233, 300);
    CHECK(medalsOpen && medalsPage >= 1, "scrolling down moves through the pages (page %u)", medalsPage);
    medalsPage = 2;   // the steps page, scrolled to the top
    pump(3);
    // The steps page's button answers where the column draws it...
    asks = 0;
    click(233, uiStackPageOy(2) + 78 + 25);
    CHECK(medalsOpen && asks == 1, "the stacked steps page's button asks for the permission (%d)", asks);
    // ...and a dead spot still backs out, as on the board.
    click(233, uiStackPageOy(2) + 250);
    CHECK(!medalsOpen, "a dead spot on the stacked medals screen backs out");
    gForkHost = ForkHost();
    forkSetFeatures(false);
    uiTileGo(T_PET);
    pump(2);
  }

  // ---- the tab bar ----
  // On a rectangle the tile axis is a bar of six tappable stops. Every stop is
  // reached by a TAP through the real touch path, at both corners of its cell,
  // so a cell that only works at its centre fails here.
  {
    uiTileGo(T_PET);
    pump(3);
    CHECK(uiTabBarOn() && uiTileIndex() == T_PET, "the pet screen has the tab bar");
    int bx, by, bw, bh;
    bool corners = true, tiles = true;
    for (int i = 0; i < uiTileCount(); i++) {
      uiTabCellRect(i, &bx, &by, &bw, &bh);
      tiles &= (i == 0 ? bx == 0 : true) && (i == uiTileCount() - 1 ? bx + bw == 466 : true) && by + bh == H - gInsetBot;
      for (int c = 0; c < 2; c++) {
        uiTileGo(T_PET);
        pump(2);
        if (c == 0) click(bx + 1, by + 1);
        else click(bx + bw - 2, by + bh - 2);
        if (uiTileIndex() != i) { corners = false; printf("     stop %d corner %d -> %d\n", i, c, uiTileIndex()); }
      }
    }
    CHECK(tiles, "the six cells span the width and sit on the bottom edge");

    // Each stop's label, read off the PIXELS in every language: its ink stays
    // inside the canvas and inside uiTabLabelSpan(). POKEDEX ran off the right
    // edge once the proportional font arrived, past a clamp that still assumed
    // 12 px a character.
    {
      int worstL = 999, worstR = -999, outside = 0;
      for (uint8_t lg = 0; lg < LANG_COUNT; lg++) {
        setLang((Lang)lg);
        for (int i = 0; i < uiTileCount(); i++) {
          uiTileGo(i);
          pump(2);
          uiTabCellRect(i, &bx, &by, &bw, &bh);
          const uint16_t *fb = gfx->buffer();
          // the bar's own colour, from the bottom row under the label
          const uint16_t bg = fb[(size_t)(by + bh - 1) * 466 + 233];
          int lo = 999, hi = -1;
          for (int y = by + 50; y < by + bh - 1; y++)
            for (int x = 0; x < 466; x++)
              if (fb[(size_t)y * 466 + x] != bg) { if (x < lo) lo = x; if (x > hi) hi = x; }
          int l, r;
          uiTabLabelSpan(i, &l, &r);
          if (hi < 0) { outside++; printf("     no label for stop %d (lang %u)\n", i, lg); continue; }
          if (lo < worstL) worstL = lo;
          if (hi > worstR) worstR = hi;
          if (lo < l - 3 || hi > r + 3) { outside++; printf("     stop %d lang %u ink %d..%d span %d..%d\n", i, lg, lo, hi, l, r); }
        }
      }
      setLang(LANG_EN);
      CHECK(outside == 0 && worstL >= 2 && worstR <= 463,
            "every tab label is drawn where its span says, inside the canvas (ink %d..%d)", worstL, worstR);
    }
    CHECK(corners, "every stop answers a tap at both corners of its cell");

    // Between two cells there is no dead pixel: the last column of one and the
    // first of the next go to their own stops.
    uiTabCellRect(T_EXPLORE, &bx, &by, &bw, &bh);
    uiTileGo(T_PET); pump(2);
    click(bx - 1, by + bh / 2);
    const int left = uiTileIndex();
    uiTileGo(T_PET); pump(2);
    click(bx, by + bh / 2);
    CHECK(left == T_PET && uiTileIndex() == T_EXPLORE, "the seam between HOME and EXPLORE splits cleanly (%d, %d)", left, uiTileIndex());

    // Just above the bar is the screen's, not the bar's.
    uiTileGo(T_PARTY); pump(2);
    click(40, uiTabBarTop() - 2);
    CHECK(uiTileIndex() == T_PARTY, "a tap just above the bar does not change stop (%d)", uiTileIndex());

    // Tapping the stop you are on goes to its root: a gym ladder back to the
    // region chooser.
    uiTileGo(T_GYM); pump(2);
    gymPick = false; gymPage = 1;
    pump(2);
    uiTabCellRect(T_GYM, &bx, &by, &bw, &bh);
    click(bx + bw / 2, by + bh / 2);
    CHECK(gymOpen && gymPick && gymPage == 0, "tapping GYMS on a ladder returns to its chooser");

    // Nothing on a tile reaches under the bar: each scrolling band ends above it,
    // and the pet's care buttons do too.
    bool clear = true;
    for (int i = 0; i < uiTileCount(); i++) {
      uiTileGo(i); pump(2);
      if (i == T_GYM) { gymPick = false; pump(2); }
      if (i == T_DEX) { galleryPick = false; galleryRegion = 0; galleryDirty = true; pump(2); }
      int t, b;
      if (uiScrollBandRect(&t, &b) && b > uiTabBarTop()) { clear = false; printf("     stop %d band ends %d, bar %d\n", i, b, uiTabBarTop()); }
    }
    uiTileGo(T_PET); pump(2);
    for (int i = 0; i < 4; i++) {
      int cx, cy, half;
      uiButtonAt(i, &cx, &cy, &half);
      if (cy + half > uiTabBarTop()) { clear = false; printf("     care button %d ends %d\n", i, cy + half); }
    }
    CHECK(clear, "every list and the care buttons end above the bar");

    // Held while something waits for an answer: a confirm stays where it is.
    confirmUntil = deadlineIn(10000);
    uiTabCellRect(T_EXPLORE, &bx, &by, &bw, &bh);
    click(bx + bw / 2, by + bh / 2);
    CHECK(uiTileIndex() == T_PET, "a tap on the bar is refused under a confirm (%d)", uiTileIndex());
    confirmUntil = 0;
    click(bx + bw / 2, by + bh / 2);
    CHECK(uiTileIndex() == T_EXPLORE, "...and answered once it is gone, so the refusal is not just a dead bar");

    // Not under a sheet: a creature's sheet has its own buttons there.
    uiTileGo(T_PARTY); pump(2);
    partyDetail = 1; pump(2);
    CHECK(!uiTabBarOn(), "a creature's sheet has no tab bar over its buttons");
    partyDetail = 0;
    uiTileGo(T_PET); pump(2);
  }

  // ---- the back arrow ----
  // Every screen one level deep has an arrow at the top left that leaves it,
  // through the real touch path, at both corners of its hit area. Each screen
  // is opened fresh for each corner: the first tap is supposed to leave it.
  {
    auto shut = [] {
      cardOpen = bagOpen = clockOpen = kbOpen = movePickOpen = pickOpen = lanOpen = false;
      partyDetail = boxDetail = 0; galleryDetail = 0;
      uiTileGo(T_PET);
      pump(2);
    };
    struct Deep { const char *name; void (*open)(); };
    const Deep deep[] = {
      { "a gym ladder",   [] { uiTileGo(T_GYM); gymPick = false; gymRegion = 0; } },
      { "the Pokedex grid", [] { uiTileGo(T_DEX); galleryPick = false; galleryRegion = 0; galleryDirty = true; } },
      { "a Pokedex entry", [] { uiTileGo(T_DEX); galleryPick = false; galleryRegion = 0; galleryDetail = 25; galleryDirty = true; } },
      { "the box",        [] { uiTileGo(T_PARTY); boxOpen = true; } },
      { "a creature's sheet", [] { uiTileGo(T_PARTY); partyDetail = 1; } },
      { "the creature card", [] { cardOpen = true; cardPage = 0; } },
      { "the bag",        [] { bagOpen = true; bagPage = 0; } },
      { "settings",       [] { clockOpen = true; clockPage = 0; } },
      { "the move picker", [] { movePickParty = 1; movePickSlot = 0; movePickPage = 0; movePickOpen = true; } },
      { "team select",    [] { uiTileGo(T_GYM); gymPick = false; pickTrainer = 0; pickPage = 0; pickOpen = true; } },
      { "the LAN screen", [] { uiTileGo(T_GYM); lanOpen = true; } },
    };
    PartyMon pm; pm.dex = 6; pm.level = 60;
    for (int k = 0; k < 4; k++) pm.moves[k] = 0;
    party.replaceAt(0, pm);   // the sheet and the picker need somebody to show
    int ax, ay, aw, ah;
    uiBackArrowRect(&ax, &ay, &aw, &ah);
    for (const Deep &d : deep) {
      bool drawn = false, left = true;
      for (int c = 0; c < 2; c++) {
        shut();
        d.open();
        pump(4);
        const uint8_t scr = uiCurrentScreen();
        const int pd = partyDetail, gd = galleryDetail;
        if (!uiBackArrowOn()) { left = false; printf("     %s: no arrow (screen %u)\n", d.name, scr); continue; }
        // the chevron's point, in the ink it is drawn in
        if (c == 0) drawn = gfx->buffer()[(size_t)(ay + ah / 2) * 466 + ax + 25] == 0x2946;   // UI_INK
        if (c == 0) click(ax + 1, ay + 1);
        else click(ax + aw - 2, ay + ah - 2);
        const bool gone = uiCurrentScreen() != scr || partyDetail != pd || galleryDetail != gd;
        if (!gone) { left = false; printf("     %s: corner %d stayed\n", d.name, c); }
      }
      CHECK(drawn && left, "%s has a back arrow that leaves it from both corners (drawn %d)", d.name, drawn);
    }

    // ...and none where there is nowhere it should go: a tile's root (the tab
    // bar is its navigation) and a fight.
    shut();
    bool none = true;
    for (int i = 0; i < uiTileCount(); i++) {
      uiTileGo(i); pump(2);
      if (uiBackArrowOn()) { none = false; printf("     tile %d has an arrow\n", i); }
    }
    startBattle(25, 20); pump(3);
    if (uiBackArrowOn()) { none = false; printf("     a battle has an arrow\n"); }
    battleOpen = false; pump(2);
    CHECK(none, "no arrow on a tile's root or in a fight");

    // It floats over a scrolled band and still wins the tap.
    shut();
    cardOpen = true; cardPage = 0; pump(3);
    held(233, 700, 233, 560);
    click(ax + aw / 2, ay + ah / 2);
    CHECK(!cardOpen, "the arrow leaves the card from mid-scroll");
    shut();
  }

  // ---- the back arrow cancels an edited time ----
  // Upstream's settings close with CLOSE in their footer; on the phone the
  // arrow is the way out, and like the board's swipe it does not apply the time.
  {
    clockOpen = true; clockPage = 1; resetConfirm = false; pump(3);
    int oyT, oyO, split;
    // The arrow is the cancel the hint promised: an edited hour is not applied.
    openClock();
    clockPage = 1;   // openClock() opens on the options; scroll to the clock
    pump(3);
    uiClockTallOy(&oyT, &oyO, &split);
    const int before = clockH;
    click(199, oyT + 242 - 3);   // HOUR +
    const int edited = clockH;
    int ax, ay, aw, ah;
    uiBackArrowRect(&ax, &ay, &aw, &ah);
    click(ax + aw / 2, ay + ah / 2);
    const bool left = !clockOpen;
    openClock();   // reads the clock afresh
    CHECK(left && edited != before && clockH == before,
          "the arrow leaves settings without applying the time (%d -> %d, reopened at %d)", before, edited, clockH);
    clockOpen = false; pump(2);
  }


  // ---- the minigames (SCR_GAME) ----
  // The board's layout spread down the canvas (gameY), drawn half as big again
  // (gameR) with hit areas to match. A hit lands at touch-down; a miss does
  // nothing (no strip quits, nothing falls through to the pet screen); the back
  // arrow leaves; frames every 16 ms while the ball keeps the board's 85 ms step;
  // a hit buzzes through the host's hook.
  {
    gHostHaptic = countBuzz;
    pet.sleeping = false;
    feedMenuUntil = 0;
    startGame();
    pump(2);
    CHECK(gameOpen && onScreen("minigame") && uiTall() && gFrameSquareY == -1,
          "the ball game is open, full height (screen %d, square y %d)", uiCurrentScreen(), gFrameSquareY);
    CHECK(gameY(0) == gInsetTop && gameY(466) == H - gInsetBot && gameR(74) > 74,
          "the board's rows span the canvas (0 -> %d, 466 -> %d) and things grow (%d)",
          gameY(0), gameY(466), gameR(74));
    // the scene is spread too: the ground starts where the board's horizon maps
    {
      const uint16_t *fb = gfx->buffer();
      const int hz = gameY(376);
      const uint16_t sky = fb[(size_t)(hz - 1) * 466 + 2], soil = fb[(size_t)hz * 466 + 2];
      const uint16_t bottom = fb[(size_t)(H - 1) * 466 + 2];
      CHECK(sky != soil && soil == bottom, "the ground starts at y %d and reaches the bottom (%04x %04x %04x)",
            hz, sky, soil, bottom);
    }
    CHECK(uiBackArrowOn(), "a game has the back arrow");
    // a ball parked out of the way, at rest
    ballX = ballPX = 420; ballY = ballPY = 300; ballVX = ballVY = 0;
    gameTickAt = millis();
    const int buzz0 = gBuzz;
    click(233, 50);   // the top, where the board's y < 72 strip quit the game
    CHECK(gameOpen && gameScore == 0, "a tap at the top does not end the game");
    click(233, H - 10);
    CHECK(gameOpen && gameScore == 0, "nor one at the bottom");
    CHECK(gBuzz == buzz0, "and misses do not buzz (%d)", gBuzz - buzz0);
    // the ball, hit at touch-down at the edge of its grown hit area
    ballX = ballPX = 233; ballY = ballPY = 250; ballVX = ballVY = 0;
    gameTickAt = millis();
    const int edge = gameR(74) - 3;
    g_touchX = 233 + edge; g_touchY = gameY(250); g_touchDown = true; emuFireInterrupt();
    pump(2);
    CHECK(gameScore == 1, "a hit at the drawn ball's edge (+%d px) counts at touch-down (score %u)", edge, gameScore);
    CHECK(gBuzz == buzz0 + 1, "and buzzes (%d)", gBuzz - buzz0);
    // ...and that finger, dragged down and lifted, is not a swipe out
    for (int i = 1; i <= 8; i++) { g_touchY = gameY(250) + i * 30; emuFireInterrupt(); pump(1); }
    g_touchDown = false; emuFireInterrupt();
    pump(3);
    CHECK(gameOpen && gameScore == 1, "a hit dragged down does not leave the game");
    // just past the hit area: a miss
    ballX = ballPX = 233; ballY = ballPY = 250; ballVX = ballVY = 0;
    gameTickAt = millis();
    click(233 + gameR(74) + 3, gameY(250));
    CHECK(gameScore == 1, "just past the grown hit area is a miss (score %u)", gameScore);
    ballX = ballPX = 420; ballY = ballPY = 300; ballVX = ballVY = 0;
    // frames every 16 ms: every loop of 30 ms draws one
    {
      int frames = 0;
      for (int i = 0; i < 10; i++) { gfx->frameReady = false; pump(1); frames += gfx->frameReady; }
      CHECK(frames == 10, "the game draws every loop (%d of 10)", frames);
    }
    // the physics keep the board's step: a ball let go from rest falls (in board
    // units) as far as the clock allows, not a step a frame
    {
      ballX = ballPX = 233; ballY = ballPY = 150; ballVX = ballVY = 0;
      gameTickAt = millis();
      const uint32_t t0 = millis();
      for (int i = 0; i < 12; i++) pump(1);
      const float fell = ballY - 150;
      const uint32_t ms = millis() - t0;
      // n steps from rest fall g*n(n+1)/2, g between 0.40 and 0.80. A step a
      // frame would be 12 steps: at least 0.40*78 = 31. The clock allows at
      // most ms/85 + 1 steps, at most g = 0.80 each.
      const int n = (int)(ms / 85) + 1;
      const float most = 0.80f * n * (n + 1) / 2;
      CHECK(fell > 0.5f && fell <= most && fell < 31.0f,
            "the ball falls %.1f in %u ms (at most %.1f): stepped, not per frame", fell, ms, most);
    }
    {
      int ax, ay, aw, ah;
      uiBackArrowRect(&ax, &ay, &aw, &ah);
      click(ax + aw - 3, ay + ah - 3);
      CHECK(!gameOpen, "the back arrow leaves the ball game");
      CHECK(pet.gameHi >= 1, "keeping what was earned (record %u)", pet.gameHi);
    }
    // the bag: a press anywhere is a punch -- but the back arrow is not
    startSack();
    pump(2);
    CHECK(sackOpen && sackHits == 0, "the bag is open");
    click(233, 50);
    CHECK(sackOpen && sackHits == 1, "a press at the top punches rather than quitting (%u)", sackHits);
    {
      int ax, ay, aw, ah;
      uiBackArrowRect(&ax, &ay, &aw, &ah);
      click(ax + 3, ay + 3);
      CHECK(!sackOpen && sackHits == 1, "the back arrow leaves the bag without punching (%u)", sackHits);
    }
    // the reaction test: the target where it is drawn, and a miss over the pet
    // screen's FOOD button reaching nothing underneath
    startSpeedGame();
    pump(2);
    spdX = 233; spdY = 233 - 150;   // up and out of the way of the button
    {
      int cx, cy, half;
      uiButtonAt(0, &cx, &cy, &half);
      click(cx, cy);
      CHECK(spdOpen && spdHits == 0 && feedMenuUntil == 0,
            "a miss over the pet's FOOD button (%d,%d) opens nothing", cx, cy);
    }
    spdX = 233; spdY = 233;
    click(spdX + gameR(46 + 14) - 3, gameY(spdY));
    CHECK(spdOpen && spdHits == 1, "the target counts at its grown edge (%u)", spdHits);
    // A MISSED tap that slides on the way to the next target lifts as a swipe.
    // It used to close the game mid-session, which players read as a crash.
    // Every direction, fast: the reaction test is where fingers move quickest.
    spdX = 233; spdY = 233 - 150;   // the target out of the way: these all miss
    {
      const int y0 = gameY(300);
      const int d[4][2] = { { 160, 0 }, { -160, 0 }, { 0, 160 }, { 0, -160 } };
      for (auto &v : d) {
        g_touchX = 233; g_touchY = y0; g_touchDown = true; emuFireInterrupt(); pump(1);
        for (int i = 1; i <= 4; i++) {
          g_touchX = 233 + v[0] * i / 4; g_touchY = y0 + v[1] * i / 4; emuFireInterrupt(); pump(1);
        }
        g_touchDown = false; emuFireInterrupt(); pump(2);
      }
      CHECK(spdOpen && spdHits == 1 && onScreen("minigame"),
            "four fast swipes (left, right, down, up) leave the reaction test open (%d)", (int)spdOpen);
    }
    uiBackKey();
    pump(2);
    CHECK(!spdOpen, "Back leaves the reaction test");
    CHECK(pet.spdHi >= 1, "...keeping what was earned (record %u)", pet.spdHi);
    // the type quiz: an answer responds where it is drawn, at its grown height
    startMemoGame();
    pump(2);
    {
      int x0, y0, w0, h0;
      quizOptRect(0, &x0, &y0, &w0, &h0);
      CHECK(quizOptAt(x0 + w0 / 2, y0 + h0 - 2) == 0 && quizOptAt(x0 + w0 / 2, y0 - 2) != 0,
            "the first answer's hit area is its drawn %dx%d box at (%d,%d)", w0, h0, x0, y0);
      CHECK(h0 > uiQuizOptH(), "on a tall canvas each answer grows (%d > %d)", h0, uiQuizOptH());
      int xl, yl, wl, hl;
      quizOptRect(uiQuizOpts() - 1, &xl, &yl, &wl, &hl);
      CHECK(y0 > gameY(144) && yl + hl < gameY(366),
            "the answers sit between the question and the clock (%d..%d)", y0, yl + hl);
    }
    leaveMemo();
    pump(2);
    gHostHaptic = nullptr;
  }

  // The long-press release on the pet, in the phone's dialog: NO at its
  // corner keeps it; YES at its corner lets it go.
  {
    while (gymOpen || cardOpen || menuOpen) { uiBackKey(); pump(2); }
    uiTileGo(uiTileNamed("pet")); pump(3);
    if (pet.isEgg()) pet.dbgHatchAs(4, false);
    pet.ceremony = 0; pet.sleeping = false;
    confirmUntil = deadlineIn(10000); pump(2);
    int ax, ay, aw, ah, nx, ny, nw, nh;
    uiReleasePetRect(0, &ax, &ay, &aw, &ah);
    uiReleasePetRect(1, &nx, &ny, &nw, &nh);
    CHECK(ah >= 80 && ny > ay + ah, "the release dialog's YES and NO are finger-sized and stacked (%d)", ah);
    click(nx + nw - 3, ny + nh - 3);
    CHECK(!confirmUntil && !pet.isEgg() && !pet.ceremony, "NO keeps the creature");
    confirmUntil = deadlineIn(10000); pump(2);
    click(ax + 3, ay + 3);
    CHECK(!confirmUntil && (pet.ceremony != 0 || pet.isEgg()), "YES at its corner lets it go (ceremony %d)", pet.ceremony);
    for (int i = 0; i < 400 && pet.ceremony; i++) pump(1);
    pump(3);
  }

  // LAST, since it ends the creature: the dialog's action button answers at
  // its corner where the phone draws it. A tap anywhere else is also "no", so
  // only the action can tell a hit from a miss.
  {
    while (gymOpen || cardOpen || menuOpen) { uiBackKey(); pump(2); }
    uiTileGo(uiTileNamed("pet")); pump(3);
    if (pet.isEgg()) pet.dbgHatchAs(4, false);
    pet.ceremony = 0; pet.sleeping = false; confirmUntil = 0;
    pump(2);
    if (pet.canRetireNow()) {
      menuOpen = true; pump(2);
      int rx, ry, rw, rh, ax, ay, aw, ah;
      uiMenuRowRect(uiMenuRowNamed("retire"), &rx, &ry, &rw, &rh);
      click(rx + rw / 2, ry + rh / 2);
      CHECK(choiceKind == 3, "RETIRE asks, for the last time");
      uiChoiceRect(0, &ax, &ay, &aw, &ah);
      click(ax + 3, ay + 3);   // GOODBYE at its upper-left corner
      CHECK(choiceKind == 0 && pet.ceremony != 0, "its action button answers at its corner (ceremony %d)", pet.ceremony);
    } else {
      CHECK(false, "the creature can be retired for the last check");
    }
  }

  printf(fails ? "\n%d FAILED\n" : "\nPASS tall_test\n", fails);
  return fails ? 1 : 0;
}
