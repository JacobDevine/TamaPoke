// The phone's five tabs (android/REDESIGN_PLAN.md step 4), driven through the
// REAL sketch at the phone's canvas with the fork's features on: the bar is
// five cells over the seven stops, MEDALS and GYMS are reached by the second
// pill at the top of their tab's screen, the swipe still walks all seven, and
// with the switch off the bar is upstream's seven cells with no pills.
#include "Arduino.h"
#include <vector>
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "fork.h"
#include "fork_adv.h"
#include "i18n.h"
#include <string.h>

uint32_t g_seed = 0x5AB5;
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
extern bool gPanelRound, gymOpen, gymPick, medalsOpen, playerOpen, exploreOpen;
extern uint8_t gymRegion;
extern bool forkAdvMode;
extern uint64_t confirmUntil;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int uiTabBarTop();
void render();
bool uiTabBarOn();
int uiTileCount();
int uiTileNamed(const char *n);
int uiTileIndex();
void uiTileGo(int i);
void uiTabCellRect(int i, int *x, int *y, int *w, int *h);
bool uiSubTabsFor(uint8_t scr);
int uiSubTabsBot();
void uiSubTabRect(int k, int *x, int *y, int *w, int *h);
int uiSubTabIndexOf(uint8_t stop);
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h);
bool uiScrollBandRect(int *top, int *bot);
void onSwipe(int dir);
const char *uiButtonLabel(int i);
int uiButtonLabelW(int i);
void uiButtonAt(int i, int *cx, int *cy, int *half);
void startTrainerBattle(uint8_t idx, bool hard);
int uiBtlPromptSpare(const char *name);
bool uiBtlPromptDrawn();
int uiBtlSceneBot();
extern bool battleOpen;
extern bool partyOpen, boxOpen, partyPick;
extern uint8_t partyDetail;
bool partyCellRect(int i, int *x, int *y, int *w, int *h);
int partySlotAt(int16_t x, int16_t y);
bool partyHubAt(int16_t x, int16_t y);
bool partyCloseAt(int16_t x, int16_t y);
int uiTapFinger();
int uiPartyFreeSpare();
#include "types.h"
#include "party.h"
#include "fork_i18n.h"
extern Party party;
// step 8: the Pokedex cards and the trainer's ID card
extern bool galleryOpen, galleryDirty, galleryPick, kbOpen;
extern uint8_t galleryRegion, galleryPage, galleryFilter;
extern int16_t galleryDetail;
int16_t galleryAt(uint16_t visual);
uint16_t galleryPerPage();
void uiGalleryCellRect(int i, int *x, int *y, int *w, int *h);
int uiTinyW(const char *t);
uint16_t lerp565(uint16_t a, uint16_t b, int i, int n);
uint8_t uiCaseRegion();
int uiCaseArrowAt(int16_t x, int16_t y);
void uiCaseArrowRect(int dir, int *x, int *y, int *w, int *h);
void uiCaseDisc(int i, int *cx, int *cy);
int8_t uiNextLeader(uint8_t region);
int uiStackPageOy(uint8_t page);
bool playerTallNameHit(int16_t x, int16_t y);
int uiGymRegions();
// part 11: the Pokedex header band
bool uiGalleryBand();
bool uiGalleryPillRect(uint8_t r, int *x, int *y, int *w, int *h);
int8_t uiGalleryPillAt(int16_t x, int16_t y);
void uiGalleryFilterBand(int *top, int *bot);
bool uiBackArrowOn();
void uiBackKey();
extern uint16_t gRegionArt;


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
// A screen's id by its name: the SCR_ enum is the sketch's own.
static uint8_t scrId(const char *n) { uint8_t i = 0; while (strcmp(SCREEN_NAME[i], n)) i++; return i; }
static void go(const char *tile) { uiTileGo(uiTileNamed(tile)); step(4); }
static void tapPill(int k) {
  int x, y, w, h;
  uiSubTabRect(k, &x, &y, &w, &h);
  tap(x + w / 2, y + h / 2);
}
static const uint16_t WHITE = 0xFFFF;
static uint16_t px(int x, int y) { return gfx->buffer()[(size_t)y * 466 + x]; }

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
  go("pet");

  const int T_PLAYER = uiTileNamed("player"), T_MEDALS = uiTileNamed("medals");
  const int T_EXPLORE = uiTileNamed("explore"), T_GYM = uiTileNamed("gym");

  // ===================== the bar: five cells =====================
  {
    CHECK(uiTabBarOn() && !strcmp(scr(), "main"), "the pet screen has the bar (%s)", scr());
    // the cells, one per tab, in TILE order, tiling the width
    const char *tabs[] = { "player", "party", "pet", "explore", "dex" };
    const char *lands[] = { "player", "party", "main", "explore", "gallery" };   // the band: the grid, no chooser
    int prevEnd = 0;
    bool tiles = true;
    for (int c = 0; c < 5; c++) {
      int x, y, w, h;
      uiTabCellRect(uiTileNamed(tabs[c]), &x, &y, &w, &h);
      if (x != prevEnd || w < 466 / 5 - 1 || y != uiTabBarTop()) { tiles = false; printf("  %s at %d+%d\n", tabs[c], x, w); }
      prevEnd = x + w;
    }
    CHECK(tiles && prevEnd == 466, "five cells span the width with no dead pixel (%d)", prevEnd);
    int a[4], b[4];
    uiTabCellRect(T_MEDALS, &a[0], &a[1], &a[2], &a[3]);
    uiTabCellRect(T_PLAYER, &b[0], &b[1], &b[2], &b[3]);
    CHECK(a[0] == b[0] && a[2] == b[2], "MEDALS lives in the trainer's cell");
    uiTabCellRect(T_GYM, &a[0], &a[1], &a[2], &a[3]);
    uiTabCellRect(T_EXPLORE, &b[0], &b[1], &b[2], &b[3]);
    CHECK(a[0] == b[0] && a[2] == b[2], "GYMS lives in Explore's cell");

    // every cell answers a tap at both of its corners, through the real touch path
    bool corners = true;
    for (int c = 0; c < 5; c++) {
      int x, y, w, h;
      uiTabCellRect(uiTileNamed(tabs[c]), &x, &y, &w, &h);
      for (int k = 0; k < 2; k++) {
        go("pet");
        if (k == 0) tap(x + 1, y + 1);
        else tap(x + w - 2, y + h - 2);
        if (strcmp(scr(), lands[c])) { corners = false; printf("  cell %s corner %d -> %s\n", tabs[c], k, scr()); }
      }
    }
    CHECK(corners, "each of the five opens its tab at both corners");
  }

  // ===================== the swipe still walks all seven =====================
  {
    go("player");
    int seen = 1, last = uiTileIndex();
    bool inOrder = true;
    for (int i = 0; i < uiTileCount() + 2; i++) {
      onSwipe(-1);
      step(3);
      const int t = uiTileIndex();
      if (t == last) continue;   // the bump at the far end
      if (t != last + 1) inOrder = false;
      last = t;
      seen++;
    }
    CHECK(inOrder && seen == uiTileCount(), "a swipe still visits all %d stops in order (%d)", uiTileCount(), seen);
  }

  // ===================== the Trainer tab's pills =====================
  {
    go("player");
    CHECK(uiSubTabsFor(uiCurrentScreen()), "the trainer card has the pills");
    tapPill(1);
    CHECK(medalsOpen && !strcmp(scr(), "medals"), "MEDALS opens the medals screen (%s)", scr());
    // the lifted disc stays on the trainer's cell: its white ring, beside the
    // icon (after the slide from wherever the last section left it has settled)
    step(30);
    int x, y, w, h;
    uiTabCellRect(T_PLAYER, &x, &y, &w, &h);
    const bool ring = px(x + w / 2 - 21, y + 28) == WHITE;
    uiTabCellRect(uiTileNamed("party"), &x, &y, &w, &h);
    const bool notParty = px(x + w / 2 - 21, y + 28) != WHITE;
    CHECK(ring && notParty, "on MEDALS the bar still lights the trainer's tab");
    int t, b;
    CHECK(uiScrollBandRect(&t, &b) && t >= uiSubTabsBot(), "the medals column scrolls under the pills (%d >= %d)", t, uiSubTabsBot());
    // a tap on the pill that is already lit stays put: it is not a dead spot
    // that backs out, the way the rest of the medals screen's blank is
    tapPill(1);
    CHECK(medalsOpen, "tapping the lit MEDALS pill keeps the screen");
    tapPill(0);
    CHECK(playerOpen && !strcmp(scr(), "player"), "the trainer pill goes back (%s)", scr());
    // One overview now (the medals are the other pill), which fits a tall
    // phone unscrolled; a shorter one scrolls, and then under the pills.
    t = uiSubTabsBot();
    CHECK(!uiScrollBandRect(&t, &b) || t >= uiSubTabsBot(), "the trainer column, if it scrolls, scrolls under the pills (%d)", t);
    // the gap between the pills is split, no dead pixel
    int x0, y0, w0, h0, x1, y1, w1, h1;
    uiSubTabRect(0, &x0, &y0, &w0, &h0);
    uiSubTabRect(1, &x1, &y1, &w1, &h1);
    tap(x1 - 1, y1 + h1 / 2);
    const bool split = medalsOpen;
    go("player");
    tap(x0 + w0, y0 + h0 / 2);
    CHECK(split && playerOpen, "the gap between the pills goes to the nearer one");
    // refused while something waits for an answer
    go("player");
    confirmUntil = deadlineIn(10000);
    tapPill(1);
    CHECK(playerOpen, "a pill is refused under a confirm");
    confirmUntil = 0;
  }

  // ===================== the Explore tab's pills =====================
  {
    go("explore");
    CHECK(uiSubTabsFor(uiCurrentScreen()), "explore has the pills");
    int x, y, w, h;
    uiExploreTabRect(0, &x, &y, &w, &h);
    CHECK(y >= uiSubTabsBot(), "explore's own EXPLORE/EXPEDITION/ADVENTURE row sits under them (%d >= %d)", y, uiSubTabsBot());
    // Explore's pills are TOWN | WILD | GYMS: aimed by what they open, not
    // by a position a fourth pill would move.
    const int gyms = uiSubTabIndexOf(scrId("gym")), wild = uiSubTabIndexOf(scrId("explore"));
    CHECK(gyms == 2 && wild == 1, "explore's pills: WILD second, GYMS third (%d %d)", wild, gyms);
    tapPill(gyms);
    CHECK(gymOpen && gymPick && !strcmp(scr(), "gympick"), "GYMS opens the gym chooser (%s)", scr());
    int t, b;
    if (uiScrollBandRect(&t, &b)) CHECK(t >= uiSubTabsBot(), "the region rows start under the pills (%d)", t);
    tapPill(wild);
    CHECK(exploreOpen && !strcmp(scr(), "explore"), "WILD goes back to explore (%s)", scr());
    // a ladder is a level deeper: no pills, its back arrow; the bar's Explore
    // cell leaves it for explore
    go("gym");
    gymPick = false; gymRegion = 0;
    step(4);
    CHECK(!strcmp(scr(), "gym") && !uiSubTabsFor(uiCurrentScreen()), "a gym ladder has no pills (%s)", scr());
    uiTabCellRect(T_GYM, &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    CHECK(exploreOpen && !strcmp(scr(), "explore"), "the Explore cell on a ladder goes to explore (%s)", scr());
  }

  // ===================== not during an adventure run =====================
  // the fight needs the rows: the pills squeezed its move buttons to half height
  {
    go("explore");
    forkAdvMode = true;
    CHECK(uiSubTabsFor(uiCurrentScreen()), "the ADVENTURE tab, before a run, has the pills");
    const uint8_t keep = gAdv.phase;
    gAdv.phase = ADV_FIGHT;
    CHECK(!uiSubTabsFor(uiCurrentScreen()), "an adventure run has none");
    gAdv.phase = keep;
    forkAdvMode = false;
    step(2);
  }

  // ===================== other tabs have none =====================
  {
    bool none = true;
    for (const char *t : { "party", "pet", "dex" }) {
      go(t);
      if (uiSubTabsFor(uiCurrentScreen())) { none = false; printf("  %s has pills\n", t); }
    }
    CHECK(none, "the single-stop tabs have no pills");
  }

  // ===================== the home buttons' labels (step 5) =====================
  {
    go("pet");
    pet.sleeping = false;
    step(3);
    // every label, in every language, fits its tile with a margin each side
    int worst = 0, over = 0;
    for (uint8_t lg = 0; lg < LANG_COUNT; lg++) {
      setLang((Lang)lg);
      for (int s = 0; s < 2; s++) {
        pet.sleeping = s;
        for (int i = 0; i < 4; i++) {
          int cx, cy, half;
          uiButtonAt(i, &cx, &cy, &half);
          const int w = uiButtonLabelW(i);
          if (w > worst) worst = w;
          if (w > 2 * half - 8) { over++; printf("  lang %u button %d '%s' %d px\n", lg, i, uiButtonLabel(i), w); }
        }
      }
    }
    setLang(LANG_EN);
    pet.sleeping = false;
    CHECK(over == 0, "every button label fits its tile in all seven languages (widest %d px)", worst);
    CHECK(!strcmp(uiButtonLabel(1), "SLEEP"), "awake, the light button says SLEEP (%s)", uiButtonLabel(1));
    pet.sleeping = true;
    CHECK(!strcmp(uiButtonLabel(1), "WAKE"), "asleep, it says WAKE (%s)", uiButtonLabel(1));
    pet.sleeping = false;
    step(3);
    // and it is drawn: dark ink in the label's band of each tile
    bool inked = true;
    for (int i = 0; i < 4; i++) {
      int cx, cy, half;
      uiButtonAt(i, &cx, &cy, &half);
      int n = 0;
      for (int y = cy + 20; y < cy + 38; y++)
        for (int x = cx - half + 6; x < cx + half - 6; x++) {
          const uint16_t c = px(x, y);
          if (((c >> 11) & 31) < 10 && ((c >> 5) & 63) < 20) n++;
        }
      if (n < 40) { inked = false; printf("  button %d label ink %d\n", i, n); }
    }
    CHECK(inked, "each tile has its label drawn under the icon");
  }

  // ===================== the battle plates and prompt (step 6) =====================
  int onBot = 0;
  {
    gymRegion = 0;
    startTrainerBattle(0, false);
    step(200);
    onBot = uiBtlSceneBot();
    CHECK(battleOpen && uiBtlPromptDrawn(), "a fight waiting on you shows the prompt strip");
    // the strip lies between the scene and the grid, and is dark ink
    int inked = 0;
    for (int y = onBot; y < onBot + 70; y++) inked += px(440, y) == 0x2946;   // UI_INK, right of the text
    CHECK(inked >= 30, "it is drawn under the scene, in ink (%d rows from %d)", inked, onBot);
    // an 11-letter name fits in every language
    int worst = 9999;
    for (uint8_t lg = 0; lg < LANG_COUNT; lg++) {
      setLang((Lang)lg);
      const int sp = uiBtlPromptSpare("WWWWWWWWWWW");
      if (sp < worst) worst = sp;
      if (sp < 0) printf("  lang %u: %d px over\n", lg, -sp);
    }
    setLang(LANG_EN);
    CHECK(worst >= 0, "the prompt fits an 11-letter name in all seven languages (%d px spare)", worst);
    battleOpen = false;
    step(4);
  }

  // ===================== the party as a list (step 7) =====================
  {
    for (int i = 0; i < PARTY_SLOTS; i++) party.slots[i] = PartyMon();
    for (int i = 0; i < 3; i++) {
      PartyMon m; m.dex = (int16_t)(4 + 3 * i); m.level = (uint8_t)(20 + i);   // 4 7 10
      party.replaceAt(i, m);
    }
    go("party");
    CHECK(partyOpen && !boxOpen, "the party is open (%s)", scr());
    step(10);   // a frame or two: the panel redraws at 10 fps
    // six full-width rows, finger-sized, stacked in order, each answering at
    // all four corners
    int prevBot = 0, wrong = 0, x = 0, y = 0, w = 0, h = 0, minH = 9999, minW = 9999;
    bool ordered = true;
    for (int i = 0; i < PARTY_SLOTS; i++) {
      if (!partyCellRect(i, &x, &y, &w, &h)) { wrong++; continue; }
      if (y <= prevBot) ordered = false;
      prevBot = y + h;
      if (h < minH) minH = h;
      if (w < minW) minW = w;
      const int cx4[4] = { x + 3, x + w - 4, x + 3, x + w - 4 };
      const int cy4[4] = { y + 3, y + 3, y + h - 4, y + h - 4 };
      for (int c = 0; c < 4; c++) if (partySlotAt(cx4[c], cy4[c]) != i) wrong++;
    }
    CHECK(wrong == 0 && ordered, "six rows, top to bottom, each answering at its corners (%d wrong)", wrong);
    CHECK(minW >= 400 && minH >= uiTapFinger(), "a row spans the screen and is finger-sized (%dx%d)", minW, minH);
    CHECK(!partyCellRect(PARTY_SLOTS, &x, &y, &w, &h), "and there is no seventh");
    // the typing is drawn: row 0 (CHARMANDER) carries FIRE's colour, row 1 (SQUIRTLE) WATER's
    int fire = 0, water = 0;
    partyCellRect(0, &x, &y, &w, &h);
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) fire += px(xx, yy) == typeColor(T_FIRE);
    partyCellRect(1, &x, &y, &w, &h);
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) water += px(xx, yy) == typeColor(T_WATER);
    CHECK(fire > 200 && water > 200, "each row shows its creature's type pill (%d, %d px)", fire, water);
    // the first empty row explains itself; the next is only outlined
    auto ink = [&](int i) {
      int n = 0;
      partyCellRect(i, &x, &y, &w, &h);
      for (int yy = y + 6; yy < y + h - 6; yy++)
        for (int xx = x + 6; xx < x + w - 6; xx++) {
          const uint16_t c = px(xx, yy);
          if (((c >> 11) & 31) < 16 && ((c >> 5) & 63) < 32) n++;
        }
      return n;
    };
    CHECK(ink(3) > 2000 && ink(4) < 20, "the first free row has both its lines, the next none (%d, %d)", ink(3), ink(4));
    int worst = 9999;
    for (uint8_t lg = 0; lg < LANG_COUNT; lg++) {
      setLang((Lang)lg);
      const int sp = uiPartyFreeSpare();
      if (sp < worst) worst = sp;
      if (sp < 0) printf("  lang %u: %d px over\n", lg, -sp);
    }
    setLang(LANG_EN);
    CHECK(worst >= 0, "the free-slots lines fit a row in all seven languages (%d px spare)", worst);
    // BOX and CLOSE share the row under the list, both finger-sized
    int bx = -1, cxp = -1, by = -1;
    for (int yy = H - 1; yy > prevBot && by < 0; yy -= 2)
      for (int xx = 0; xx < 466 && by < 0; xx += 2) if (partyHubAt(xx, yy)) by = yy;
    for (int xx = 0; xx < 466 && bx < 0; xx++) if (partyHubAt(xx, by)) bx = xx;
    for (int xx = 465; xx >= 0 && cxp < 0; xx--) if (partyCloseAt(xx, by)) cxp = xx;
    int bTop = by, bBot = by;
    while (partyHubAt(bx, bTop - 1)) bTop--;
    while (partyHubAt(bx, bBot + 1)) bBot++;
    CHECK(by > prevBot && bx >= 0 && bx < 233 && cxp > 233, "BOX on the left and CLOSE on the right, under the rows");
    CHECK(bBot - bTop + 1 >= uiTapFinger() && partyCloseAt(cxp - 4, bTop + 2) && partyCloseAt(cxp - 4, bBot - 2),
          "both are finger-sized, side by side (%d tall)", bBot - bTop + 1);
    CHECK(!partyHubAt(cxp - 4, by) && !partyCloseAt(bx + 4, by), "and neither answers for the other");
    partyCellRect(1, &x, &y, &w, &h);
    tap(x + w - 8, y + h - 8);
    CHECK(partyDetail == 2, "a row's corner opens that creature's sheet (%u)", partyDetail);
    partyDetail = 0;
    step(3);
    tap(bx + 8, (bTop + bBot) / 2);
    CHECK(boxOpen, "BOX opens the box");
    boxOpen = false;
    step(3);
    // a newcomer waiting for a slot: no hub, so LET GO takes the whole row
    partyPick = true;
    step(3);
    CHECK(partyCloseAt(bx + 4, by) && partyCloseAt(cxp - 4, by), "with a newcomer waiting, LET GO spans the row");
    partyPick = false;
    step(3);
    tap(cxp - 8, by);
    CHECK(!partyOpen, "CLOSE closes the party");
  }

  // ===================== the Pokedex as cards (step 8) =====================
  {
    pet.dexReg[0] |= 1;   // BULBASAUR, for its card's tint below
    go("dex");
    galleryPick = false; galleryRegion = 0; galleryFilter = 0; galleryPage = 0;
    galleryDetail = 0; galleryDirty = true;
    step(4);
    CHECK(galleryOpen && !galleryPick, "the Kanto grid is open (%s)", scr());
    const int per = galleryPerPage();
    int x, y, w, h, x1, y1;
    uiGalleryCellRect(0, &x, &y, &w, &h);
    uiGalleryCellRect(1, &x1, &y1, &w, &h);
    int cols = 1;
    for (int i = 1; i < per; i++) { int a, b, c, d; uiGalleryCellRect(i, &a, &b, &c, &d); if (b == y) cols++; }
    CHECK(cols == 3 && w >= 110 && h >= 110 && x1 > x + w, "three cards a row, %dx%d, with a gap (%d a view)", w, h, per);
    int lx, ly, lw, lh;
    uiGalleryCellRect(per - 1, &lx, &ly, &lw, &lh);
    CHECK(ly + lh < uiTabBarTop() - 30 && lx + lw <= 466 - 44, "the last card clears the page number and the scroll lane");
    // every corner of a card opens that card's entry -- the tap divides by the pitch
    int wrong = 0;
    for (int i : { 0, 4, per - 1 }) {
      uiGalleryCellRect(i, &x, &y, &w, &h);
      const int cx4[4] = { x + 2, x + w - 3, x + 2, x + w - 3 };
      const int cy4[4] = { y + 2, y + 2, y + h - 3, y + h - 3 };
      for (int c = 0; c < 4; c++) {
        tap(cx4[c], cy4[c]);
        if (galleryDetail != galleryAt((uint16_t)i)) { wrong++; printf("  card %d corner %d opened #%d\n", i, c, galleryDetail); }
        tap(233, H / 2);   // back to the grid
        step(2);
      }
    }
    CHECK(wrong == 0, "each card answers at all four corners (%d wrong)", wrong);
    // a filled-in card is tinted by its first type; one not filled in is not
    const uint16_t grass = lerp565(typeColor(T_GRASS), WHITE, 4, 5);
    auto tint = [&](int i) {
      int n = 0;
      uiGalleryCellRect(i, &x, &y, &w, &h);
      for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) n += px(xx, yy) == grass;
      return n;
    };
    const bool ivy = pet.inDex(DEXV_COMPLETE, false, 2);
    CHECK(tint(0) > 4000, "BULBASAUR's card is tinted GRASS (%d px)", tint(0));
    if (!ivy) CHECK(tint(1) == 0, "IVYSAUR, not filled in, is untinted (%d px)", tint(1));
    // every name in the dex fits a card in the tiny font
    // every name fits a card: the tiny font, or the board's 6 px one for the
    // few too long for it -- and those stay few, or the cards are too narrow
    int over = 0, lost = 0;
    for (int d = 1; d <= DEX_COUNT; d++) {
      const char *nm = DEX_TBL[d].name;
      if (uiTinyW(nm) <= w - 10) continue;
      over++;
      if ((int)strlen(nm) * 6 > w - 10) { lost++; printf("  #%d %s fits neither font\n", d, nm); }
    }
    CHECK(lost == 0 && over <= 16, "all %d names fit a %d px card, %d in the small fallback", DEX_COUNT, w, over);
    galleryOpen = false;
    step(3);
  }

  // ===================== the Pokedex header band (part 11) =====================
  {
    galleryRegion = 3;   // left on SINNOH: the tab reopens on it, no chooser
    go("dex");
    CHECK(!strcmp(scr(), "gallery") && uiGalleryBand() && !uiBackArrowOn() && galleryRegion == 3,
          "the Pokedex tab opens on the grid, SINNOH as left, no back arrow (%s, %u)", scr(), galleryRegion);
    // every region has a pill: on the canvas, a finger's minimum tall, none
    // overlapping, all above the view buttons
    const int nreg = REGION_COUNT - 1;
    int vt, vb;
    uiGalleryFilterBand(&vt, &vb);
    int bad = 0;
    int rx[16], ry[16], rw[16], rh[16];
    for (int r = 0; r < nreg; r++) {
      if (!uiGalleryPillRect((uint8_t)r, &rx[r], &ry[r], &rw[r], &rh[r])) { bad++; continue; }
      if (rx[r] < 24 || rx[r] + rw[r] > 466 - 30 || rh[r] < 44 || ry[r] + rh[r] >= vt) {
        bad++; printf("  pill %d at %d,%d %dx%d\n", r, rx[r], ry[r], rw[r], rh[r]);
      }
      for (int q = 0; q < r; q++)
        if (rx[q] < rx[r] + rw[r] && rx[r] < rx[q] + rw[q] && ry[q] < ry[r] + rh[r] && ry[r] < ry[q] + rh[q]) {
          bad++; printf("  pills %d and %d overlap\n", q, r);
        }
    }
    CHECK(bad == 0 && !uiGalleryPillRect((uint8_t)nreg, &rx[15], &ry[15], &rw[15], &rh[15]),
          "all %d regions have a pill, apart, on the canvas, above the views (%d bad)", nreg, bad);
    // each pill's centre and corners pick its region, through the real touch path
    int wrong = 0;
    for (int r = 0; r < nreg; r++) {
      const int xs[3] = { rx[r] + rw[r] / 2, rx[r] + 1, rx[r] + rw[r] - 2 };
      const int ys[3] = { ry[r] + rh[r] / 2, ry[r] + 1, ry[r] + rh[r] - 2 };
      for (int k = 0; k < 3; k++) {
        galleryRegion = (uint8_t)((r + 1) % nreg);
        galleryPage = 2;
        tap(xs[k], ys[k]);
        if (galleryRegion != r || galleryPage != 0 || strcmp(scr(), "gallery") || galleryDetail) {
          wrong++; printf("  pill %d point %d -> region %u page %u %s\n", r, k, galleryRegion, galleryPage, scr());
        }
      }
    }
    CHECK(wrong == 0, "every pill picks its region at its centre and corners, from page 1 (%d wrong)", wrong);
    // the chosen pill is drawn white; the tally bar fills by the tally
    galleryRegion = 0; galleryDirty = true; step(3);
    CHECK(px(rx[0] + rw[0] / 2, ry[0] + 3) == WHITE && px(rx[1] + rw[1] / 2, ry[1] + rh[1] / 2) != WHITE,
          "KANTO's pill is the filled one, JOHTO's is not");
    // a region with no pack is refused, and the tab never reopens on one
    const uint16_t keep = gRegionArt;
    gRegionArt = (uint16_t)(keep & ~(1u << 1));
    galleryRegion = 0;
    tap(rx[1] + rw[1] / 2, ry[1] + rh[1] / 2);
    CHECK(galleryRegion == 0, "JOHTO's pill, its pack gone, is refused (%u)", galleryRegion);
    galleryRegion = 1;
    go("pet");
    go("dex");
    CHECK(galleryRegion != 1 && !strcmp(scr(), "gallery"), "and the tab does not reopen on it (%u)", galleryRegion);
    gRegionArt = keep;
    // the grid is the tile's root: Back goes home, an entry's Back to the grid
    tap(233, uiTabBarTop() - 200);   // a card
    CHECK(galleryDetail && uiBackArrowOn(), "an entry has the back arrow (#%d)", galleryDetail);
    uiBackKey(); step(3);
    CHECK(!galleryDetail && !strcmp(scr(), "gallery"), "Back from an entry is the grid (%s)", scr());
    uiBackKey(); step(3);
    CHECK(!strcmp(scr(), "main"), "Back from the grid is home, not a chooser (%s)", scr());
    // the region chooser is still the board's: the band only with the switch on
    forkSetFeatures(false);
    go("dex");
    CHECK(!strcmp(scr(), "dexpick") && !uiGalleryBand(), "switch off, the tab opens on the chooser (%s)", scr());
    forkSetFeatures(true);
    go("pet");
  }

  // ===================== the trainer's ID card (step 8) =====================
  {
    pet.badges = 0x7;   // Kanto: the first three leaders down
    go("player");
    CHECK(playerOpen, "the player card is open (%s)", scr());
    step(6);
    const int oy = uiStackPageOy(0);
    CHECK(uiNextLeader(0) == 3 && uiCaseRegion() < uiGymRegions(), "the case opens on a region (%u)", uiCaseRegion());
    // NEXT: a gold ring on the next leader's disc and on no other
    const uint16_t gold = 0xFEC9;   // C565(0xff, 0xd8, 0x4d)
    const uint8_t r0 = uiCaseRegion();
    auto goldAt = [&](int i) {
      int cx, cy, n = 0;
      uiCaseDisc(i, &cx, &cy);
      for (int yy = cy - 30; yy <= cy + 30; yy++) for (int xx = cx - 30; xx <= cx + 30; xx++) n += px(xx, yy + oy) == gold;
      return n;
    };
    if (r0 == 0) {
      CHECK(goldAt(3) > 100 && goldAt(2) == 0 && goldAt(4) == 0, "NEXT rings the fourth disc only (%d, %d, %d)",
            goldAt(3), goldAt(2), goldAt(4));
    } else {
      CHECK(false, "with Kanto unfinished the case should open on it (%u)", r0);
    }
    // the arrows step the region, both ways, and wrap
    int ax, ay, aw, ah;
    uiCaseArrowRect(1, &ax, &ay, &aw, &ah);
    tap(ax + aw / 2, ay + ah / 2 + oy);
    CHECK(playerOpen && uiCaseRegion() == (r0 + 1) % uiGymRegions(), "the right arrow shows the next region (%u)", uiCaseRegion());
    uiCaseArrowRect(-1, &ax, &ay, &aw, &ah);
    tap(ax + 4, ay + 4 + oy);
    tap(ax + aw - 4, ay + ah - 4 + oy);
    CHECK(playerOpen && uiCaseRegion() == (r0 + uiGymRegions() - 1) % uiGymRegions(),
          "the left arrow goes back, past the first to the last (%u)", uiCaseRegion());
    CHECK(uiCaseArrowAt(233, ay + ah / 2) == 0, "the region's name between them is not an arrow");
    // the red band renames, as the old name line did; the body under it does not
    CHECK(playerTallNameHit(60, gInsetTop + 50) && !playerTallNameHit(60, gInsetTop + 200),
          "the band is the rename target, the body is not");
    // NEXT fits its disc in every language
    int worst = 9999;
    for (uint8_t lg = 0; lg < LANG_COUNT; lg++) {
      setLang((Lang)lg);
      // inside the gold ring (3 px), with 2 px either side
      const int sp = 2 * (27 - 3) - 4 - uiTinyW(FT(FS_BADGE_NEXT));
      if (sp < worst) worst = sp;
      if (sp < 0) printf("  lang %u: %s is %d px over\n", lg, FT(FS_BADGE_NEXT), -sp);
    }
    setLang(LANG_EN);
    CHECK(worst >= 0, "NEXT fits inside its disc in all seven languages (%d px spare)", worst);
    pet.badges = 0;
    playerOpen = false;
    step(3);
  }

  // ===================== switch off: upstream's bar =====================
  {
    forkSetFeatures(false);
    go("pet");
    int x, y, w, h;
    uiTabCellRect(T_MEDALS, &x, &y, &w, &h);
    int px0, py0, pw0, ph0;
    uiTabCellRect(T_PLAYER, &px0, &py0, &pw0, &ph0);
    CHECK(w < 466 / 6 && x != px0, "switch off, MEDALS has its own cell of seven (%d+%d)", x, w);
    go("player");
    CHECK(!uiSubTabsFor(uiCurrentScreen()), "switch off, the trainer card has no pills");
    go("explore");
    int ex, ey, ew, eh;
    uiExploreTabRect(0, &ex, &ey, &ew, &eh);
    CHECK(ey < uiSubTabsBot(), "switch off, explore's row is back at the top (%d)", ey);
    CHECK(uiButtonLabel(0) == nullptr, "switch off, the home buttons carry no labels");
    go("party");
    int qx, qy, qw, qh;
    CHECK(partyCellRect(0, &qx, &qy, &qw, &qh) && qw < 233 && partyCellRect(1, &qx, &qy, &qw, &qh) && qx > 233,
          "switch off, the party is the 2x3 grid again");
    go("pet");
    startTrainerBattle(0, false);
    step(200);
    CHECK(battleOpen && !uiBtlPromptDrawn(), "switch off, a fight shows no prompt strip");
    CHECK(uiBtlSceneBot() > onBot + 40, "switch off, the scene runs on to the grid as before (%d, on %d)",
          uiBtlSceneBot(), onBot);
    battleOpen = false;
    forkSetFeatures(true);
    go("pet");
  }

  // ===================== the Pokedex: the bar after its pill slide =====================
  // The grid draws only when dirty. Drawn once as the tab opened, the bar froze
  // at the slide's first frame -- the Pokedex disc on HOME's cell -- until a
  // second tap redrew it. What the panel shows once the slide is over must be
  // the bar at rest.
  {
    go("pet");
    step(30);   // well past any slide
    int x, y, w, h;
    uiTabCellRect(uiTileNamed("dex"), &x, &y, &w, &h);
    tap(x + w / 2, y + h / 2);
    step(40);   // 800 ms: the 220 ms slide and then some
    CHECK(!strcmp(scr(), "gallery"), "one tap on the Pokedex tab opens it (%s)", scr());
    const int top = uiTabBarTop();
    std::vector<uint16_t> shown(gfx->buffer() + (size_t)top * 466, gfx->buffer() + (size_t)H * 466);
    galleryDirty = true;
    render();
    int diff = 0;
    for (size_t i = 0; i < shown.size(); i++) diff += shown[i] != gfx->buffer()[(size_t)top * 466 + i];
    CHECK(!diff, "after one tap the panel's tab bar is the bar at rest, the disc on the Pokedex (%d px differ)", diff);
    go("pet");
  }

  printf("%s (%d failed)\n", fails ? "FAILED" : "PASSED", fails);
  return fails ? 1 : 0;
}
