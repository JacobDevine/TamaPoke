// Phase 11's smaller ideas (android/FEATURES_PLAN.md): the card frames
// (fork.h section 16), the scrub (17) and the help (18). Each through its pure
// rules first, then through the REAL sketch at the phone's canvas: the frame
// chip's tap, a scrub won and a scrub abandoned by real fingers, and the help
// opened by a new save's starter and by the menu's tile.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "fork.h"
#include "fork_i18n.h"
#include "i18n.h"
#include "ckpt.h"
#include "sdmon.h"
#include "uifont.h"   // UIT_SMALL
#include <string.h>
#include <vector>

uint32_t g_seed = 0x511;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
int uiStackPageOy(uint8_t page);
void loop();
void render();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, playerOpen, menuOpen, helpOpen;
extern bool cardOpen;
extern uint8_t dimStage;
bool forkRitualActive();
extern uint8_t playerPage, helpPage;
extern uint64_t bathUntil, choiceUntil;
extern uint8_t choiceKind;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
extern const char *const SCREEN_NAME[];
int uiSceneOy();
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void rtcSetEpoch(uint32_t e);
uint32_t rtcEpoch();
bool uiFrameChipRect(int *x, int *y, int *w, int *h);
bool uiBdayChipRect(int *x, int *y, int *w, int *h);
void uiButtonAt(int i, int *cx, int *cy, int *half);
bool uiScrubSpotAt(uint8_t i, int *x, int *y);
void uiStarterRowRect(int i, int *x, int *y, int *w, int *h);
void uiStarterRandomRect(int *x, int *y, int *w, int *h);
void rpickRandomRect(int *x, int *y, int *w, int *h);
int uiRegionRowsPerPage();
int16_t starterOf(uint8_t region, uint8_t i);
extern bool starterRegionDone;
void uiMenuRowRect(int i, int *x, int *y, int *w, int *h);
int uiMenuRowNamed(const char *n);
int uiMenuRowCount();
int uiTileNamed(const char *n);
int uiTileCount();
int uiRegionRowCenterY(int row);
int uiRegionRowX();
uint8_t uiHelpPageForTile(int tile);
uint8_t uiRimPages();
int uiTapFinger();
int uiTabBarTop();
int uiPetX();
uint8_t uiCtaAt(int x, int sy);
bool uiBackArrowOn();
void uiBackArrowRect(int *x, int *y, int *w, int *h);
void uiBackKey();
int uiSwipeAxis(int dx, int dy);
void galleryOpenEntry(int16_t dex);
extern PmdMon pmd, galleryPmd;
extern bool galleryOpen;
int gameY(int y);
int gameR(int n);
int gameTs(int n);
void startGame();
void startSack();
void startSpeedGame();
void leaveGame();
void leaveSack();
void leaveSpeed();
void spdSpawn();
extern int16_t spdX, spdY;

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void down(int x, int y) { g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3); }
static void move(int x, int y) { g_touchX = x; g_touchY = y; emuFireInterrupt(); step(2); }
static void up() { g_touchDown = false; emuFireInterrupt(); step(3); }
static void tap(int x, int y) { down(x, y); up(); }
// A drag in `n` steps, released at the end.
static void drag(int x0, int y0, int x1, int y1, int n = 8) {
  down(x0, y0);
  for (int i = 1; i <= n; i++) move(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
  up();
}
static void fakeBackup() {}
static const char *scr() { return SCREEN_NAME[uiCurrentScreen()]; }

static uint32_t localEpoch(int y, int m, int d, int hh) {
  return forkDayNumber((uint16_t)y, (uint8_t)m, (uint8_t)d) * 86400u + hh * 3600u;
}
static void registerFirst(uint16_t n) {
  memset(pet.dexReg, 0, sizeof(pet.dexReg));
  for (int16_t d = 1; d <= DEX_COUNT && d <= n; d++) pet.dexReg[(d - 1) >> 3] |= (uint8_t)(1u << ((d - 1) & 7));
}
static bool bannerIs(const char *l1, const char *l2) {
  const char *a, *b;
  return forkBanner(&a, &b) && !strcmp(a, l1) && !strcmp(b, l2);
}
static bool asciiFits(const char *t, size_t max) {
  if (!t || !*t || strlen(t) > max) return false;
  for (const char *p = t; *p; p++) if (*p < 32 || *p > 126) return false;
  return true;
}
static std::vector<uint16_t> frame() {
  render();
  const uint16_t *b = gfx->buffer();
  return std::vector<uint16_t>(b, b + 466 * H);
}
static int diffIn(const std::vector<uint16_t> &a, const std::vector<uint16_t> &b, int y0, int y1) {
  int n = 0;
  for (int y = y0; y < y1 && y < H; y++)
    for (int x = 0; x < 466; x++) n += a[y * 466 + x] != b[y * 466 + x];
  return n;
}
static void healthyPet() {
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = 80;
  pet.lastSeenEpoch = rtcEpoch();
}

int main() {
  // ===================== the strings, all seven languages =====================
  {
    int problems = 0;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (uint8_t f = 0; f < FORK_FRAME_COUNT; f++) {
        char chip[48];
        snprintf(chip, sizeof(chip), "%s: %s", FT(FS_FRAME), forkFrameName(f));
        // the chip's left half: 48 px of swatch, then size 2 text, inside 418
        if (!asciiFits(forkFrameName(f), 12) || 48 + (int)strlen(chip) * 12 > 418 - 24) {
          printf("  lang %u frame %u: '%s'\n", l, f, chip); problems++;
        }
      }
      char nx[32];
      snprintf(nx, sizeof(nx), FT(FS_FRAME_NEXT_FMT), 1025u);
      if (!asciiFits(FT(FS_FRAME_NEW), 23) || !asciiFits(FT(FS_FRAME), 10) || !asciiFits(nx, 20) ||
          !asciiFits(FT(FS_SCRUB_SAY), 24) || !asciiFits(FT(FS_HELP), 10) || !asciiFits(FT(FS_HELP_GESTURES), 16)) {
        printf("  lang %u: a frame, scrub or help label is missing, too long or not ASCII\n", l); problems++;
      }
      for (uint8_t p = 0; p < FORK_HELP_PAGES; p++) {
        const char *t = forkHelpTitle(p);
        if (!t[0] || (int)strlen(t) * 12 > 466 - 48) { printf("  lang %u help page %u title '%s'\n", l, p, t); problems++; }
        for (uint8_t k = 0; k < FORK_HELP_LINES; k++)
          if (!asciiFits(forkHelpLine(p, k), 30)) {
            printf("  lang %u help %u.%u '%s'\n", l, p, k, forkHelpLine(p, k)); problems++;
          }
      }
    }
    setLang(LANG_EN);
    CHECK(problems == 0, "every frame, scrub and help string is there, ASCII and fits, in all seven languages");
    CHECK(!forkHelpLine(FORK_HELP_PAGES, 0)[0] && !forkHelpLine(0, FORK_HELP_LINES)[0] && !forkFrameName(FORK_FRAME_COUNT)[0],
          "past the end is empty, never another string");
  }

  // ===================== frames: the rules (pure) =====================
  {
    bool rising = true;
    for (uint8_t f = 1; f < FORK_FRAME_COUNT; f++) rising &= forkFrameNeed(f) > forkFrameNeed(f - 1);
    CHECK(rising && forkFrameNeed(FORK_FRAME_NONE) == 0 && forkFrameNeed(FORK_FRAME_MASTER) == DEX_COUNT,
          "thresholds rise from 0, and MASTER is the whole Pokedex (%u)", (unsigned)DEX_COUNT);
    CHECK(forkFrameBest(0) == FORK_FRAME_NONE && forkFrameBest(24) == FORK_FRAME_NONE &&
          forkFrameBest(25) == FORK_FRAME_BRONZE && forkFrameBest(249) == FORK_FRAME_SILVER &&
          forkFrameBest(250) == FORK_FRAME_GOLD && forkFrameBest(DEX_COUNT - 1) == FORK_FRAME_CRYSTAL &&
          forkFrameBest(DEX_COUNT) == FORK_FRAME_MASTER, "the best open frame follows the count, edge by edge");
  }
  CHECK(forkFrameShown(DEX_COUNT) == FORK_FRAME_NONE && forkFrameCycle(DEX_COUNT) == FORK_FRAME_NONE &&
        forkData.st.frame == 0, "switch off: no frame is shown and the chip changes nothing");
  CHECK(!forkScrubWanted(pet) && !forkScrubActive(), "switch off: the bath is no scrub");
  CHECK(!forkHelpFirstRun() && !forkHelpSeen(), "switch off: the help never opens by itself, and nothing is marked");

  // ===================== frames: the record =====================
  {
    ForkState s;
    s.frame = FORK_FRAME_GOLD + 1;
    s.frameSeen = FORK_FRAME_CRYSTAL;
    s.flags = FORK_FLAG_HELP_SEEN;
    uint8_t buf[FORK_BLOB_CAP];
    uint16_t n = Fork::encode(s, buf, sizeof(buf), 3);
    ForkState back;
    CHECK(n && Fork::decode(buf, n, back) && back.frame == s.frame && back.frameSeen == s.frameSeen &&
          (back.flags & FORK_FLAG_HELP_SEEN), "the chosen frame, the one announced and the help flag survive the record");
    const uint16_t old = (uint16_t)ckptSeal(buf, CKPT_HDR + FORK_OFF_FRAME, FORK_MAGIC, FORK_VERSION, 3);
    CHECK(Fork::decode(buf, old, back) && back.frame == 0 && back.frameSeen == 0,
          "a record from before frames reads as 'the best open' and nothing announced");
    s.frame = FORK_FRAME_COUNT + 7;   // a later build's
    s.frameSeen = 200;
    n = Fork::encode(s, buf, sizeof(buf), 4);
    CHECK(Fork::decode(buf, n, back) && back.frame == 0 && back.frameSeen == FORK_FRAME_COUNT - 1,
          "a frame this build does not know reads as the best open, and the announced one is clamped");
  }

  // ===================== the phone, through the sketch =====================
  forkSetFeatures(true);
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  rtcSetEpoch(localEpoch(2026, 11, 21, 10));
  setup();
  emuSetClockPaused(true);
  step(3);

  // ---- the help: a new save's first look ----
  CHECK(pet.awaitingStarter() && !helpOpen, "a new save starts on the starter screen, with no help over it");

  // ---- first boot: the region chooser shows starters, and the starters go back ----
  {
    CHECK(!strcmp(scr(), "region") && !uiBackArrowOn(), "first boot opens on the region chooser, with no back arrow");
    // Each row carries its region's starters at its right: thumbnails, so ink
    // where the board leaves a blank row. Measured against the row's own fill.
    const std::vector<uint16_t> f = frame();
    const int cy = uiRegionRowCenterY(0), x0 = uiRegionRowX();
    const uint16_t fill = f[cy * 466 + x0 - 120];   // inside the row, left of the thumbnails
    int ink = 0;
    for (int y = cy - 30; y <= cy + 30; y++)
      for (int x = x0 + 10; x < x0 + 190; x++) ink += f[y * 466 + x] != fill;
    CHECK(ink > 600, "KANTO's row shows its starters at the right (%d px of art)", ink);
    tap(uiRegionRowX(), uiRegionRowCenterY(1));   // JOHTO
    step(2);
    CHECK(!strcmp(scr(), "starter") && pet.region == 1 && uiBackArrowOn(),
          "JOHTO opens its starters, with a back arrow (%s, region %u)", scr(), pet.region);
    uiBackKey();
    step(2);
    CHECK(!strcmp(scr(), "region") && pet.awaitingStarter(), "Back returns to the region chooser, nothing chosen (%s)", scr());
    tap(uiRegionRowX(), uiRegionRowCenterY(1));
    step(2);
    int ax, ay, aw, ah;
    uiBackArrowRect(&ax, &ay, &aw, &ah);
    tap(ax + aw / 2, ay + ah / 2);
    CHECK(!strcmp(scr(), "region") && pet.awaitingStarter(), "and so does the arrow (%s)", scr());
    uiBackKey();
    step(2);
    CHECK(!strcmp(scr(), "region") && pet.awaitingStarter(), "Back on the region chooser goes nowhere: it is the root");
  }
  // ---- RANDOM on both first-boot screens: clear of every row, and a row's own taps ----
  // It used to sit at the board's coordinates, straddling JOHTO and HOENN here
  // and covering the first starter card, where its hit area took the taps.
  {
    int qx, qy, qw, qh;
    rpickRandomRect(&qx, &qy, &qw, &qh);
    const int rows = uiRegionRowsPerPage();
    int overlaps = 0;
    for (int r = 0; r < rows; r++) {
      const int cy = uiRegionRowCenterY(r), pitch = r + 1 < rows ? uiRegionRowCenterY(r + 1) - cy : 0;
      const int half = pitch ? pitch / 2 : 40;   // a row reaches no further than half its pitch
      if (cy + half > qy && cy - half < qy + qh) overlaps++;
    }
    CHECK(rows >= 3 && !overlaps && qh >= 44 && qy + qh < H,
          "the region chooser's RANDOM sits clear of all %d rows (at y %d..%d)", rows, qy, qy + qh);
    // A tap where the board keeps RANDOM (233, 336..380) is a row's here.
    tap(233, 358);
    step(2);
    CHECK(!strcmp(scr(), "starter") && pet.region != REGION_ALL && pet.awaitingStarter(),
          "a tap at the board's RANDOM spot opens that row's region, not a random starter (%s, region %u)",
          scr(), pet.region);
    if (!strcmp(scr(), "starter")) { uiBackKey(); step(2); }
    tap(qx + qw / 2, qy + qh / 2);
    step(2);
    CHECK(!pet.awaitingStarter() && pet.region == REGION_ALL,
          "and its own tap still picks a random starter from every region");
    pet.setRegion(0);          // undo it: a new save's egg, so the chooser again
    pet.newEgg();
    starterRegionDone = false;
    step(2);
    CHECK(!strcmp(scr(), "region") && pet.awaitingStarter(), "(back on the chooser for what follows: %s)", scr());
  }
  tap(uiRegionRowX(), uiRegionRowCenterY(0));   // KANTO
  step(2);
  CHECK(!strcmp(scr(), "starter"), "on the starter cards (%s)", scr());
  {
    int qx, qy, qw, qh, overlaps = 0;
    uiStarterRandomRect(&qx, &qy, &qw, &qh);
    for (int i = 0; i < 3; i++) {
      int x, y, w, h;
      uiStarterRowRect(i, &x, &y, &w, &h);
      if (x < qx + qw && qx < x + w && y < qy + qh && qy < y + h) overlaps++;
    }
    CHECK(!overlaps && qh >= 44 && qy + qh < H, "the starter screen's RANDOM sits clear of the three cards (y %d..%d)",
          qy, qy + qh);
    // The board's RANDOM is at y 350..398, which here is inside the first
    // card: a tap there must choose that card's starter.
    int x, y, w, h;
    uiStarterRowRect(0, &x, &y, &w, &h);
    CHECK(y <= 374 && 374 < y + h, "(the board's RANDOM spot, y 374, is inside the first card: %d..%d)", y, y + h);
    tap(233, 374);
  }
  CHECK(!pet.awaitingStarter() && pet.eggPeek() == starterOf(0, 0),
        "a starter was chosen by a tap, the card's own (%d, wanted %d)", pet.eggPeek(), starterOf(0, 0));
  CHECK(helpOpen && !strcmp(scr(), "help") && helpPage == 0 && forkHelpSeen(),
        "and the help opened by itself, on the gestures page, marked seen");
  CHECK(!forkHelpFirstRun(), "once only: it will not open by itself again");
  {
    // tap through: each tap turns a page, the last tap closes
    int taps = 0;
    while (helpOpen && taps < 20) { tap(233, 500); taps++; }
    CHECK(!helpOpen && taps == FORK_HELP_PAGES, "a tap turns each page and the last closes it (%d taps)", taps);
  }
  {
    // Every line of every page at size 2's face, in every language. The font
    // used to step down past the monospace box, so a line of wide letters
    // (TAP YOUR NAME TO RENAME) came out tiny between its neighbours.
    extern int8_t gUiTextRoomMinFont;
    int small = 0;
    for (uint8_t l = 0; l < LANG_COUNT; l++) {
      setLang((Lang)l);
      for (uint8_t p = 0; p < FORK_HELP_PAGES; p++) {
        helpOpen = true;
        helpPage = p;
        gUiTextRoomMinFont = 127;
        render();
        if (gUiTextRoomMinFont != UIT_SMALL) {
          printf("  lang %u page %u: a line in face %d\n", l, p, gUiTextRoomMinFont);
          small++;
        }
      }
    }
    setLang(LANG_EN);
    helpOpen = false;
    helpPage = 0;
    CHECK(!small, "every help line in all %u languages draws in size 2's face, none stepped down", (unsigned)LANG_COUNT);
  }
  {
    // The menu's card over an egg: no species, so no row of the table to read.
    // The pull and the header tap both refuse an egg; drawn anyway, it must
    // not read DEX_TBL[-1] (it crashed a walkthrough that forced it open).
    CHECK(pet.isEgg() && pet.speciesId < 1, "(still an egg here: %d)", pet.speciesId);
    menuOpen = true;
    const std::vector<uint16_t> f = frame();
    CHECK(!strcmp(scr(), "menu"), "the menu draws over an egg without reading a species (%s)", scr());
    menuOpen = false;
    step(2);
  }
  forkData.begin();
  CHECK(forkHelpSeen(), "seen survives a reload");

  pet.dbgHatchAs(4, false);   // CHARMANDER
  healthyPet();
  step(3);
  CHECK(!strcmp(scr(), "main"), "on the pet screen");

  // ---- the help's pages are the tiles' own ----
  {
    struct { const char *tile; const char *title; } T2[] = {
      { "player", T(S_TAB_PLAYER) }, { "medals", T(S_GOALS) }, { "party", T(S_PARTY) },
      { "pet", T(S_TAB_HOME) }, { "explore", T(S_EXPLORE) }, { "gym", T(S_GYMS) }, { "dex", T(S_TAB_DEX) },
    };
    int bad = 0;
    for (auto &t : T2) {
      const uint8_t p = uiHelpPageForTile(uiTileNamed(t.tile));
      if (p >= FORK_HELP_PAGES || strcmp(forkHelpTitle(p), t.title)) {
        printf("  tile %s opens help page %u, titled '%s', not '%s'\n", t.tile, p, forkHelpTitle(p), t.title); bad++;
      }
    }
    // the gestures first, a page per tile, then ITEMS (fork.h section 22), then TOWN
    CHECK(bad == 0 && uiTileCount() + 3 == FORK_HELP_PAGES &&
          !strcmp(forkHelpTitle(FORK_HELP_PAGES - 2), FT(FS_HELP_ITEMS)) &&
          !strcmp(forkHelpTitle(FORK_HELP_PAGES - 1), FT(FS_TOWN)),
          "each tile's help page carries that tile's own name: the help's order is the axis's, then ITEMS, then TOWN");
    int town = 0;
    for (uint8_t k = 0; k < FORK_HELP_LINES; k++) town += forkHelpLine(FORK_HELP_PAGES - 1, k)[0] ? 1 : 0;
    CHECK(town == FORK_HELP_LINES, "the TOWN page has all %d lines (%d)", FORK_HELP_LINES, town);
  }

  // ---- the help: the menu's tile ----
  {
    menuOpen = true;
    step(2);
    CHECK(uiMenuRowCount() == uiMenuRowNamed("shop") + 1 && uiMenuRowNamed("shop") == uiMenuRowNamed("help") + 1,
          "the phone's shade answers two more tiles, HELP and SHOP (%d)", uiMenuRowCount());
    int rx, ry, rw, rh, hx, hy, hw, hh, sx, sy, sw, sh;
    uiMenuRowRect(uiMenuRowNamed("settings"), &rx, &ry, &rw, &rh);
    uiMenuRowRect(uiMenuRowNamed("help"), &hx, &hy, &hw, &hh);
    uiMenuRowRect(uiMenuRowNamed("shop"), &sx, &sy, &sw, &sh);
    // The redesigned sheet (REDESIGN_PLAN.md step 2) put HELP on the line under
    // the grid; the shop (fork.h section 22) now shares that line with it.
    CHECK(hy > ry + rh && hh == rh && hw == rw && hh >= uiTapFinger(),
          "HELP is a tile under SETTINGS, apart from it, finger-sized (%dx%d)", hw, hh);
    CHECK(sy == hy && sh == hh && sw == hw && sx > hx + hw,
          "SHOP sits beside HELP, the same size, not overlapping it (%d,%d %dx%d)", sx, sy, sw, sh);
    tap(hx + hw / 2, hy + hh / 2);
    CHECK(helpOpen && !menuOpen && helpPage == uiHelpPageForTile(uiTileNamed("pet")),
          "tapping it opens the help on the pet's page (%u)", helpPage);
    CHECK(uiRimPages() == FORK_HELP_PAGES, "the help is a paged screen of %u", (unsigned)uiRimPages());
    const uint8_t p0 = helpPage;
    drag(233, 700, 233, 420);   // a swipe up: the next page
    CHECK(helpOpen && helpPage == p0 + 1, "a swipe up turns to the next page (%u)", helpPage);
    helpPage = 0;
    drag(233, 420, 233, 700);   // a swipe down on the first page: back
    CHECK(!helpOpen && !strcmp(scr(), "main"), "a swipe down on the first page closes it (%s)", scr());
    menuOpen = true;
    step(2);
    uiMenuRowRect(uiMenuRowNamed("retire"), &rx, &ry, &rw, &rh);
    tap(rx + rw / 2, ry + rh / 2);
    CHECK(!helpOpen && choiceKind == 3, "RETIRE is still RETIRE: it asks to confirm, and is not HELP");
    choiceKind = 0;   // put back what was borrowed: the dialog would take the next tap
    choiceUntil = 0;
    menuOpen = false;
    step(2);
  }

  // ---- frames on the player card ----
  registerFirst(120);
  forkData.st.frame = 0;
  forkData.st.frameSeen = 0;
  forkBannerClear();
  forkFramePoll(pet);
  CHECK(bannerIs(FT(FS_FRAME_NEW), forkFrameName(FORK_FRAME_SILVER)) && forkData.st.frameSeen == FORK_FRAME_SILVER,
        "with 120 registered, the first poll announces SILVER (the best, not each below it)");
  forkBannerClear();
  forkFramePoll(pet);
  {
    const char *a, *b;
    CHECK(!forkBanner(&a, &b), "and never twice");
  }
  CHECK(forkFrameShown(120) == FORK_FRAME_SILVER, "never chosen, the best open is shown");
  {
    uint8_t seen[8] = { 0 };
    for (int k = 0; k < 6; k++) seen[k] = forkFrameCycle(120);
    CHECK(seen[0] == FORK_FRAME_NONE && seen[1] == FORK_FRAME_BRONZE && seen[2] == FORK_FRAME_SILVER &&
          seen[3] == FORK_FRAME_NONE, "the chip cycles the open frames only, wrapping through NONE");
  }
  forkData.st.frame = FORK_FRAME_GOLD + 1;   // chosen, then the count fell (an older save restored)
  CHECK(forkFrameShown(120) == FORK_FRAME_SILVER, "a chosen frame that is not open shows the best open instead");

  playerOpen = true;
  playerPage = 0;
  forkData.st.frame = FORK_FRAME_NONE + 1;
  step(3);
  CHECK(!strcmp(scr(), "player"), "on the player card");
  {
    int fx, fy, fw, fh, bx, by, bw, bh;
    CHECK(uiFrameChipRect(&fx, &fy, &fw, &fh) && fh >= 44, "the frame chip is there, at least the 44 px floor tall");
    forkSetBirthday(0, 0);
    // both rects are in the overview page's own rows; the column places that
    // page below the phone's pills, so aim where it is drawn
    const int oy = uiStackPageOy(0);
    fy += oy;
    if (uiBdayChipRect(&bx, &by, &bw, &bh) && (by += oy, true))
      CHECK(by + bh <= fy, "and below the birthday chip, never over it (%d..%d vs %d)", by, by + bh, fy);
    const std::vector<uint16_t> plain = frame();
    tap(fx + fw / 2, fy + fh / 2);
    CHECK(playerOpen && forkData.st.frame == FORK_FRAME_BRONZE + 1, "tapping the chip changes the frame, and the card stays");
    const std::vector<uint16_t> framed = frame();
    CHECK(diffIn(plain, framed, 0, fy) > 0, "the border appears round the header (%d px)", diffIn(plain, framed, 0, fy));
    // down to the tab bar, whose pill eases after any tap whatever it hit
    CHECK(diffIn(plain, framed, fy + fh + 2, uiTabBarTop()) == 0,
          "and nothing between the chip and the tab bar moves: the badge rows are untouched");
    tap(fx + fw / 2, fy + fh + 40);
    // below the chip is the badge rows: not the chip, so it closes as before
    CHECK(!playerOpen, "a tap off the chip still backs out, as it always did");
  }
  forkData.st.frame = 0;
  step(2);

  // ---- the scrub ----
  CHECK(forkScrubSpotsFor(100) == FORK_SCRUB_MIN && forkScrubSpotsFor(0) == FORK_SCRUB_MAX, "3 spots clean, 9 filthy");
  {
    bool mono = true;
    for (int h = 1; h <= 100; h++) mono &= forkScrubSpotsFor((uint8_t)h) <= forkScrubSpotsFor((uint8_t)(h - 1));
    CHECK(mono, "and never fewer for a dirtier creature");
  }
  CHECK(forkScrubPartial(40, 150, 300) == 70 && forkScrubPartial(40, 0, 300) == 40 &&
        forkScrubPartial(40, 300, 300) == 100 && forkScrubPartial(100, 0, 300) == 100 && forkScrubPartial(40, 5, 0) == 40,
        "a stopped scrub pays the share wiped of what was lacking");

  int bx, by;
  uiButtonAt(2, &bx, &by, nullptr);   // BATH
  healthyPet();
  pet.hygiene = 30;
  pet.poops = 2;
  step(2);
  forkData.st.touchDay = 0;
  forkData.st.touchJoy = 0;
  tap(bx, by);
  CHECK(forkScrubActive() && bathUntil == 0, "with the switch on, BATH starts a scrub, not the bath");
  CHECK(forkScrubCount() == forkScrubSpotsFor(30), "%u spots at hygiene 30", forkScrubCount());
  CHECK(!strcmp(scr(), "main"), "on the pet screen still");
  {
    // the spots sit on the creature: inside the pet zone's columns, above the ground
    int off = 0;
    for (uint8_t i = 0; i < forkScrubCount(); i++) {
      int x, y;
      uiScrubSpotAt(i, &x, &y);
      if (x < 60 || x > 406 || y > uiSceneOy() + 340 || y < uiSceneOy() - 40) off++;
    }
    CHECK(off == 0, "every spot is on the creature, none in the sky or the panel");
  }
  {
    // Rub each spot with wide side-to-side strokes: wider than a tile swipe,
    // which a scrub must never be read as.
    const uint8_t joy0 = pet.joy;
    for (int pass = 0; pass < 2 && forkScrubLeft(); pass++)
      for (uint8_t i = 0; i < forkScrubCount(); i++) {
        int16_t dx, dy; uint8_t dirt;
        forkScrubSpot(i, &dx, &dy, &dirt);
        if (!dirt) continue;
        int x, y;
        uiScrubSpotAt(i, &x, &y);
        down(x - 60, y);
        move(x, y); move(x + 60, y); move(x, y); move(x - 60, y); move(x + 60, y);
        up();
        if (strcmp(scr(), "main")) break;
      }
    CHECK(!strcmp(scr(), "main"), "120 px rubs never turned into a swipe off the pet screen (%s)", scr());
    step(2);
    CHECK(!forkScrubActive() && bathUntil != 0, "every spot gone, upstream's bath starts");
    CHECK(pet.joy == (uint8_t)(joy0 + FORK_SCRUB_JOY > 100 ? 100 : joy0 + FORK_SCRUB_JOY),
          "and a little joy for it (%u -> %u)", joy0, pet.joy);
    step(200);   // the bath's three seconds
    CHECK(bathUntil == 0 && pet.hygiene == 100 && pet.poops == 0, "the bath ends clean: hygiene 100, no poops (%u, %u)",
          pet.hygiene, pet.poops);
  }
  {
    // A scrub abandoned: one spot rubbed, then a tap off the creature.
    healthyPet();
    pet.hygiene = 40;
    pet.poops = 1;
    step(2);
    tap(bx, by);
    CHECK(forkScrubActive(), "a second scrub");
    int x, y;
    uiScrubSpotAt(0, &x, &y);
    down(x - 50, y); move(x + 50, y); up();
    uint16_t wiped = 0;
    for (uint8_t i = 0; i < forkScrubCount(); i++) { uint8_t d; forkScrubSpot(i, nullptr, nullptr, &d); wiped += FORK_SCRUB_DIRT - d; }
    const uint16_t total = (uint16_t)forkScrubCount() * FORK_SCRUB_DIRT;
    CHECK(forkScrubActive() && wiped > 0 && wiped < total, "part of it wiped (%u of %u)", wiped, total);
    const uint8_t bond0 = pet.bond;
    tap(30, uiSceneOy() + 150);   // the sky beside it
    CHECK(!forkScrubActive() && bathUntil == 0, "a tap off the creature stops it, with no bath");
    CHECK(pet.hygiene == forkScrubPartial(40, wiped, total) && pet.hygiene > 40 && pet.hygiene < 100,
          "hygiene rises by the share wiped (%u)", pet.hygiene);
    CHECK(pet.poops == 1 && pet.bond == bond0, "and that is all: the poop stays, no bond");
    CHECK(!strcmp(scr(), "main"), "and the tap did nothing else (%s)", scr());
  }
  {
    // Playtesters TAPPED the dirt and nothing happened. A tap on a spot wipes
    // it now (two taps a spot), through real fingers, and a bath cleared by
    // tapping alone is upstream's bath like any other.
    healthyPet();
    pet.hygiene = 30;
    step(2);
    tap(bx, by);
    CHECK(forkScrubActive(), "a scrub to tap");
    const uint8_t n = forkScrubCount();
    int x, y;
    uiScrubSpotAt(0, &x, &y);
    tap(x, y);
    uint8_t d0, d1;
    forkScrubSpot(0, nullptr, nullptr, &d0);
    forkScrubSpot(1, nullptr, nullptr, &d1);
    CHECK(d0 == FORK_SCRUB_DIRT - FORK_SCRUB_TAP && d1 == FORK_SCRUB_DIRT,
          "one tap on spot 0 takes %u off it (%u left) and leaves spot 1 alone (%u)", FORK_SCRUB_TAP, d0, d1);
    CHECK(forkScrubActive(), "and a tap ON the creature does not stop it, as one beside it does");
    for (int pass = 0; pass < 3 && forkScrubActive(); pass++)
      for (uint8_t i = 0; i < n && forkScrubActive(); i++) {
        uint8_t d;
        if (!forkScrubSpot(i, nullptr, nullptr, &d) || !d) continue;
        uiScrubSpotAt(i, &x, &y);
        tap(x, y);
      }
    step(2);
    CHECK(!forkScrubActive() && bathUntil != 0, "every spot tapped away, upstream's bath starts (%u spots)", n);
    emuAdvanceMs(4000);
    step(3);
  }
  {
    // The ghost finger: nothing for FORK_HINT_IDLE_MS, then a hand rubbing a
    // spot that still has dirt; gone the moment a finger is down.
    healthyPet();
    pet.hygiene = 30;
    step(2);
    tap(bx, by);
    CHECK(forkScrubActive(), "a scrub to idle in");
    ForkHint h;
    const uint32_t t0 = millis();
    CHECK(!forkScrubHint(t0 + 200, &h) && !h.on, "no hand at first: somebody who knows needs none");
    CHECK(forkScrubHint(t0 + FORK_HINT_IDLE_MS + 700, &h) && h.on && h.press,
          "after %u ms idle, a hand, pressing", FORK_HINT_IDLE_MS);
    int16_t sx, sy;
    forkScrubSpot(0, &sx, &sy, nullptr);
    CHECK(fabsf(h.x - sx) <= 23 && fabsf(h.y - sy) <= 7, "rubbing the first dirty spot (%.0f,%.0f vs %d,%d)", h.x, h.y, sx, sy);
    int x, y;
    uiScrubSpotAt(0, &x, &y);
    tap(x, y); tap(x, y);   // spot 0 clean: the hand moves on to the next
    forkScrubSpot(1, &sx, &sy, nullptr);
    CHECK(forkScrubHint(millis() + FORK_HINT_IDLE_MS + 700, &h) && fabsf(h.x - sx) <= 23 && fabsf(h.y - sy) <= 7,
          "a clean spot is never the one shown: it moves to spot 1");
    CHECK(!forkScrubHint(millis() + 100, &h), "a tap restarts the idle");
    down(x, y);
    CHECK(!forkScrubHint(millis() + 60000, &h), "and with a finger down there is no hand at all");
    up();
    playerOpen = true;   // leave it, so the next block starts from nothing
    step(2);
    playerOpen = false;
    step(2);
  }
  {
    // Time running out, and leaving the screen, both stop it the same way.
    healthyPet();
    pet.hygiene = 50;
    step(2);
    tap(bx, by);
    CHECK(forkScrubActive(), "a third scrub");
    emuAdvanceMs(FORK_SCRUB_MS + 100);
    step(2);
    CHECK(!forkScrubActive() && pet.hygiene == 50 && bathUntil == 0, "left untouched, it stops by itself, paying nothing");
    tap(bx, by);
    CHECK(forkScrubActive(), "a fourth");
    playerOpen = true;
    step(2);
    CHECK(!forkScrubActive(), "leaving the pet screen stops it");
    playerOpen = false;
    step(2);
  }
  {
    // It stands still while it is scrubbed. Started MID-WALK, so a creature
    // left to its planner would visibly carry on walking.
    healthyPet();
    pet.hygiene = 50;
    bool walking = false;
    for (int k = 0; k < 600 && !walking; k++) {
      const int x0 = uiPetX();
      step(3, 50);
      render();
      walking = uiPetX() != x0;
    }
    CHECK(walking, "the creature was caught walking (the control)");
    tap(bx, by);
    const int sx0 = uiPetX();
    bool still = true;
    for (int k = 0; k < 40; k++) {
      step(5, 50);
      render();
      if (uiPetX() != sx0) still = false;
    }
    CHECK(forkScrubActive() && still, "and it stops for ten seconds of scrub (x %d -> %d)", sx0, uiPetX());
    tap(30, uiSceneOy() + 150);
  }
  {
    // A scrub under an evolve button. The button is drawn over the creature, on
    // top of the dirt, and the scrub used to swallow every finger -- so its taps
    // did nothing and a player cleaned "behind" it. A TAP on it now stops the
    // scrub and opens the dialog; a RUB across it is still a rub.
    healthyPet();
    pet.ageMinutes = 20 * 60;          // level 21: CHARMANDER evolves at 16
    pet.careMistakes = 0;
    pet.hygiene = 40;
    step(2);
    CHECK(pet.wantEvolveButton(), "the control: CHARMANDER at level %u wants to evolve", pet.level());
    const int ex = 233, ey = uiSceneOy() + 172 + 32;   // EVO_BTN's middle, where it is drawn
    CHECK(uiCtaAt(ex, ey - uiSceneOy()), "...and its button answers there");
    tap(bx, by);
    CHECK(forkScrubActive() && choiceKind == 0, "BATH starts a scrub with the evolve button up");
    drag(ex - 80, ey, ex + 80, ey);
    CHECK(forkScrubActive() && choiceKind == 0, "a rub across the button is still the scrub's");
    tap(ex, ey);
    CHECK(!forkScrubActive(), "a tap on the button stops the scrub");
    CHECK(choiceKind == 1, "...and opens the evolve dialog (choiceKind %u)", choiceKind);
    choiceKind = 0;

    healthyPet();
    pet.hygiene = 100;
    pet.ageMinutes = 60;
    step(2);
  }
  {
    // The board keeps its instant bath.
    forkSetFeatures(false);
    healthyPet();
    step(2);
    tap(bx, by);
    CHECK(!forkScrubActive() && bathUntil != 0, "switch off: BATH is upstream's instant bath");
    step(200);
    forkSetFeatures(true);
  }

  // ---- sizes within an evolution line (playtest notes, 2026-11-26) ----
  {
    // What the pet screen DRAWS, read back from the draw itself (the head note
    // records the scale), times the rows the idle frame paints. Fitting the
    // canvas made 235 of 458 evolutions smaller than what they came from
    // (CHARMANDER into a smaller CHARMELEON). Two are crowds whose sprite is a
    // group, not a creature: MAUSHOLD and CETITAN's flat wide pose.
    healthyPet();
    pet.ageMinutes = 60;
    auto painted = [](const PmdMon &m) {
      const PmdAct &a = m.acts[PMD_IDLE];
      int top = a.h;
      for (int f = 0; f < a.frames; f++)
        for (int r = 0; r < top; r++) {
          const uint8_t *row = a.data + ((uint32_t)f * a.h + r) * a.w;
          for (int c = 0; c < a.w; c++) if (row[c] != 0xFF) { top = r; break; }
        }
      return (a.base ? a.base : a.h) - top;
    };
    auto drawn = [&](int16_t d) {
      pet.dbgHatchAs(d, false);
      pet.ageMinutes = 60;
      healthyPet();
      step(2);
      forkHeadClear();
      render();
      const ForkHead h = forkHeadLast();
      if (strcmp(scr(), "main") || !pmd.loaded || pmd.dex != d || !h.ok || !pmd.acts[PMD_IDLE].h) return -1;
      return painted(pmd) * h.s;
    };
    static int16_t memo[DEX_COUNT + 1];
    for (int d = 0; d <= DEX_COUNT; d++) memo[d] = -2;
    auto height = [&](int16_t d) { if (memo[d] == -2) memo[d] = (int16_t)drawn(d); return (int)memo[d]; };
    int pairs = 0, smaller = 0;
    for (int16_t d = 1; d <= DEX_COUNT; d++) {
      int16_t pre[1];
      if (!preEvolutions(d, pre, 1)) continue;
      const int a = height(pre[0]), b = height(d);
      if (a < 0 || b < 0) continue;
      pairs++;
      if (b < a && d != 925 && d != 975) {
        printf("  %s %d px -> %s %d px\n", DEX_TBL[pre[0]].name, a, DEX_TBL[d].name, b);
        smaller++;
      }
    }
    CHECK(pairs > 400 && smaller == 0, "on the pet screen no evolution draws smaller than its pre-evolution (%d pairs)", pairs);
    CHECK(height(4) < height(5) && height(5) < height(6) && height(653) < height(654) && height(654) < height(655),
          "CHARMANDER %d < CHARMELEON %d < CHARIZARD %d; FENNEKIN %d < BRAIXEN %d < DELPHOX %d",
          height(4), height(5), height(6), height(653), height(654), height(655));
    // A legendary with no line gets the whole box, as a final evolution does.
    // At 85% KYUREM drew at 156 px beside a 203 px CHARIZARD.
    CHECK(height(646) >= height(6), "KYUREM %d is as big as CHARIZARD %d", height(646), height(6));

    // The Pokedex entry, the other place a creature is drawn large: every pair again.
    auto entry = [&](int16_t d) {
      galleryOpen = true;
      galleryOpenEntry(d);
      step(1);
      forkHeadClear();
      render();
      const ForkHead h = forkHeadLast();
      if (!h.ok || !galleryPmd.loaded || galleryPmd.dex != d || !galleryPmd.acts[PMD_IDLE].h) return -1;
      return painted(galleryPmd) * h.s;
    };
    for (int d = 0; d <= DEX_COUNT; d++) memo[d] = -2;
    registerFirst(DEX_COUNT);
    int epairs = 0, esmaller = 0;
    for (int16_t d = 1; d <= DEX_COUNT; d++) {
      int16_t pre[1];
      if (!preEvolutions(d, pre, 1)) continue;
      if (memo[pre[0]] == -2) memo[pre[0]] = (int16_t)entry(pre[0]);
      if (memo[d] == -2) memo[d] = (int16_t)entry(d);
      const int a = memo[pre[0]], b = memo[d];
      if (a < 0 || b < 0) continue;
      epairs++;
      if (b < a && d != 925 && d != 975) {
        printf("  entry: %s %d px -> %s %d px\n", DEX_TBL[pre[0]].name, a, DEX_TBL[d].name, b);
        esmaller++;
      }
    }
    CHECK(epairs > 400 && esmaller == 0, "nor on the Pokedex entry (%d pairs; CHARMANDER %d, CHARMELEON %d, CHARIZARD %d)",
          epairs, memo[4], memo[5], memo[6]);
    galleryOpen = false;
    step(2);
  }

  // ---- one HUD for the three training games (playtest notes, 2026-11-26) ----
  {
    // The ball game had a score, its record and a time bar at the top; the bag
    // had a count under the bag and no record, the reaction test a seconds
    // count. On the phone all three draw the ball game's. Compared row by row
    // against the ball game itself, so the HUD is one, not three alike.
    healthyPet();
    pet.gameHi = pet.strHi = pet.spdHi = 7;
    emuSetClockPaused(true);
    const int scoreY = gameY(30), scoreH = gameTs(4) * 8;
    const int barY = gameY(124), barH = gameR(10);
    auto band = [](const std::vector<uint16_t> &f, int y0, int h) {
      return std::vector<uint16_t>(f.begin() + y0 * 466, f.begin() + (y0 + h) * 466);
    };
    startGame();
    const std::vector<uint16_t> ball = frame();
    leaveGame();
    startSack();
    const std::vector<uint16_t> bag = frame();
    leaveSack();
    startSpeedGame();
    spdX = 233; spdY = 300;   // a target where it cannot touch the HUD
    const std::vector<uint16_t> spd = frame();
    leaveSpeed();
    emuSetClockPaused(false);
    CHECK(band(bag, scoreY, scoreH) == band(ball, scoreY, scoreH) &&
          band(spd, scoreY, scoreH) == band(ball, scoreY, scoreH),
          "the bag and the reaction test show the score where the ball game does");
    CHECK(band(bag, barY, barH) == band(ball, barY, barH) && band(spd, barY, barH) == band(ball, barY, barH),
          "and its time bar, full at the start");
    const int recY = gameY(76), recH = gameTs(2) * 8;
    int ink = 0;
    for (int i = recY * 466; i < (recY + recH) * 466; i++) ink += bag[i] != bag[recY * 466];
    CHECK(ink > 100 && band(bag, recY, recH) == band(spd, recY, recH),
          "and the record under it, the same in both (%d px)", ink);
    // Nothing of either game reaches into the HUD: the bag hangs below the bar
    // (down to it, the bag's frame is the reaction test's, whose target is
    // low), and a target is never spawned over it.
    CHECK(band(bag, 0, barY + barH) == band(spd, 0, barY + barH), "the bag hangs below the HUD");
    int over = 0;
    startSpeedGame();
    for (int i = 0; i < 2000; i++) {
      spdSpawn();
      if (gameY(spdY) - gameR(46) <= barY + barH) over++;
    }
    leaveSpeed();
    CHECK(over == 0, "no reaction-test target spawns over the HUD (%d of 2000)", over);
  }

  // ---- the phone draws no dim, so no touch is spent waking it ----
  // After 90 s idle the board dims and its next touch only wakes the panel. The
  // phone never shows the dim, so that rule ate the first gesture after 90 s:
  // "the swipe up does not work sometimes". touchOnlyWakes() keeps the board's
  // rule on the board only; gesture_test holds the board to it.
  {
    emuSetClockPaused(true);
    cardOpen = false;
    healthyPet();
    pet.hygiene = 80;
    step(5);
    CHECK(!strcmp(scr(), "main") && !pet.isEgg() && !forkScrubActive() && !forkRitualActive(),
          "dim: starting on the pet screen, nothing over it (%s)", scr());
    for (int i = 0; i < 95; i++) step(1, 1000);
    CHECK(dimStage > 0, "dim: 95 s idle still counts as dimmed on the phone (it times the autosave)");
    drag(233, 700, 233, 420);
    CHECK(cardOpen, "dim: and yet the first swipe up after it opens the card");
    cardOpen = true;   // on its own, whatever the swipe above did
    step(3);
    for (int i = 0; i < 95; i++) step(1, 1000);
    CHECK(cardOpen && dimStage > 0, "dim: idle again, on the card");
    uiBackKey();
    step(3);
    CHECK(!cardOpen, "dim: and the first Back closes it");
  }

  // ---- a thumb's swipe arcs, and still counts ----
  // Recorded on the S24 (getevent, scaled to the 466-wide canvas): every one of
  // these up-swipes was dropped, because the board's rule wants under 70 px
  // sideways and a right thumb drifts 70-156 px as it rises. Reported as "the
  // swipe up stops working after opening and closing it once" -- the closing
  // down-swipes were straight, so only the reopening failed.
  {
    static const int16_t ARCS[][4] = {   // x0, y0, dx, dy
      {326, 685, 136, -301}, {339, 643, 125, -252}, {304, 651, 156, -290},
      {290, 663, 123, -283}, {265, 726, 111, -328}, {323, 696, 103, -206},
      {265, 672, 129, -233}, {212, 714, 114, -441},
    };
    int opened = 0;
    for (const auto &a : ARCS) {
      cardOpen = false;
      healthyPet();
      step(3);
      drag(a[0], a[1], a[0] + a[2], a[1] + a[3], 6);
      if (cardOpen) opened++;
    }
    CHECK(opened == (int)(sizeof(ARCS) / sizeof(ARCS[0])),
          "arc: every recorded thumb arc opens the card (%d of %d)", opened, (int)(sizeof(ARCS) / sizeof(ARCS[0])));
    // ...and a true diagonal is still nothing, so the axes stay apart
    CHECK(uiSwipeAxis(150, -150) == 0 && uiSwipeAxis(150, -120) == 0,
          "arc: a 45-degree drag is neither axis (%d %d)", uiSwipeAxis(150, -150), uiSwipeAxis(150, -120));
    CHECK(uiSwipeAxis(156, -290) == 2 && uiSwipeAxis(-290, 120) == 1,
          "arc: the dominant axis wins within ~35 degrees");
    cardOpen = false;
    step(3);
  }

  printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
  return fails ? 1 : 0;
}
