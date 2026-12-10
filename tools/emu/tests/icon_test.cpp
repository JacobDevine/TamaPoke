// The item icons (fork_items.h; android/ROGUELIKE_PLAN.md section 15), drawn
// through the real sketch on the phone canvas.
//
// The real icons are fetched, never committed, so this test writes its OWN
// items.bin: every icon a solid square in a colour no other icon has. Each
// place an icon is drawn is then checked for ITS colour and for no other
// icon's, which catches an icon drawn from the wrong row -- an off-by-one in
// the id mapping draws a believable item, so nothing short of this sees it
// (CLAUDE.local.md, trap 2: "the same trap wearing an INDEX").
//
//   - the bag: every item row and the two medicine rows
//   - the Den's spoils: a charm card and a NEW MOVE card (its type's TM)
//   - the battle bag's cells (the phone's tall ones)
//   - Kecleon's mart: each kind of ware, and none for the MYSTERY ITEM
//   - the STATS sheet: the charms you carry, and no others
//   - without the file: no icon, and the screens still draw
//   - on the board (forkFeatures() off): never an icon, file or not
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include "inventory.h"
#include "fork.h"
#include "fork_adv.h"
#include "fork_denrun.h"
#include "fork_denhit.h"
#include "fork_items.h"
#include "moves.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

uint32_t g_seed = 37;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void emuSetSpriteDir(const char *d);
void setup();
void render();
int uiBagRowCenterY(int i);
uint8_t forkBagRows();
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h);
void onTap(int16_t x, int16_t y);
bool uiDenHit(uint8_t id, uint8_t arg, int *x, int *y, int *w, int *h, bool *on);
const uint8_t *forkIcon(uint8_t id);
bool forkDrawIcon(uint8_t id, int cx, int cy, int box);
void uiIconsReset();
void startTrainerBattle(uint8_t idx, bool hard);
void uiBtlCellRect(int i, int *x, int *y, int *w, int *h);
extern bool battleOpen;
extern uint8_t btlMenu, btlBagPage;
uint8_t bagPerPage();
extern uint8_t bagPage;
void rtcSetEpoch(uint32_t e);
extern Pet pet;
extern Inventory bag;
extern bool exploreOpen, bagOpen;
extern uint16_t gRegionArt;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const int H = 1010;
static const int SQ = 12;   // each fixture icon is SQ x SQ

// Icon id i's colour: green is the id (red takes the overflow past 63), over
// a fixed odd blue, so every id differs; and nearly no red with that blue is
// nothing the UI paints (its greys, whites, inks and the den's purples).
static uint16_t colourOf(uint8_t i) { return (uint16_t)(((i >> 6) << 11) | ((i & 63) << 5) | 0x13); }

// The fixture: items.bin beside an empty sprite dir, as the app's pack lays it out.
static std::string makeFixture() {
  char tmpl[] = "/tmp/icon_testXXXXXX";
  const std::string root = mkdtemp(tmpl);
  mkdir((root + "/mons").c_str(), 0755);
  mkdir((root + "/items").c_str(), 0755);
  std::vector<uint8_t> out = { 'T', 'P', 'T', 'H' };
  const uint16_t n = ICON_COUNT - 1;
  out.push_back(n & 0xFF); out.push_back(n >> 8);
  const uint32_t blobLen = 3 + 2 + SQ * SQ;
  for (uint16_t k = 0; k < n; k++) {
    const uint32_t off = 6 + 4 * n + k * blobLen;
    for (int b = 0; b < 4; b++) out.push_back((off >> (8 * b)) & 0xFF);
  }
  for (uint16_t k = 0; k < n; k++) {
    const uint16_t c = colourOf((uint8_t)(k + 1));
    out.push_back(SQ); out.push_back(SQ); out.push_back(1);
    out.push_back(c & 0xFF); out.push_back(c >> 8);
    for (int p = 0; p < SQ * SQ; p++) out.push_back(0);
  }
  FILE *f = fopen((root + "/items/items.bin").c_str(), "wb");
  fwrite(out.data(), 1, out.size(), f);
  fclose(f);
  return root;
}

// Which icon colours the rectangle holds: a bit per icon id.
static std::vector<bool> iconsIn(int x, int y, int w, int h) {
  std::vector<bool> got(ICON_COUNT, false);
  const uint16_t *b = gfx->buffer();
  for (int yy = y < 0 ? 0 : y; yy < y + h && yy < H; yy++)
    for (int xx = x < 0 ? 0 : x; xx < x + w && xx < 466; xx++)
      for (uint8_t i = 1; i < ICON_COUNT; i++)
        if (b[yy * 466 + xx] == colourOf(i)) got[i] = true;
  return got;
}
// The rectangle shows icon `want` and no other (ICON_NONE: none at all).
static bool only(int x, int y, int w, int h, uint8_t want) {
  const std::vector<bool> got = iconsIn(x, y, w, h);
  for (uint8_t i = 1; i < ICON_COUNT; i++)
    if (got[i] != (i == want)) return false;
  return true;
}

static bool bagRowShows(int i, uint8_t want) {
  const int cy = uiBagRowCenterY(i);
  return only(0, cy - 30, 466, 60, want);
}

int main() {
  // every colour distinct, or the test could not tell two icons apart
  {
    bool distinct = true;
    for (uint8_t a = 1; a < ICON_COUNT; a++)
      for (uint8_t b = a + 1; b < ICON_COUNT; b++) distinct &= colourOf(a) != colourOf(b);
    ck(distinct, "(premise: every fixture icon has its own colour)");
  }
  const std::string root = makeFixture();
  emuSetSpriteDir((root + "/mons").c_str());

  gRegionArt = 0xFFFF;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  forkSetFeatures(true);
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  rtcSetEpoch(20769u * 86400u + 12 * 3600);
  forkData.begin();
  advBegin();

  // --- the table itself ---
  ck(forkIcon(ICON_POTION) != nullptr, "the fixture's items.bin loads from <sprites>/../items/");
  ck(forkIcon(ICON_COUNT - 1) != nullptr && forkIcon(ICON_COUNT) == nullptr, "every icon id has an entry, and none past the end");
  ck(forkIcon(ICON_NONE) == nullptr, "ICON_NONE draws nothing");
  {
    bool named = true;
    for (uint8_t i = 1; i < ICON_COUNT; i++) named &= FORK_ICON_SLUG[i] && FORK_ICON_SLUG[i][0];
    ck(named, "every icon has a PokeAPI name to fetch");
  }

  // --- the bag ---
  bag.clear();
  for (ItemKey k = 1; k < ITEM_COUNT; k++) bag.add(k, 2);
  bagOpen = true;
  const uint8_t nf = forkBagRows();
  bool rows = true;
  bagPage = 0;
  render();
  ck(bagRowShows(0, ICON_MEDICINE), "the bag: the medicine row shows the medicine's icon");
  ck(bagRowShows(1, ICON_NONE), "and the SHOP row (its own ball drawing) shows no item icon");
  {
    // rows past the medicine are the bag's items in key order
    const uint8_t per = bagPerPage();
    int checked = 0;
    for (uint8_t idx = nf; idx < nf + bag.distinctCount(); idx++) {
      bagPage = idx / per;
      render();   // render(), not renderBag(): it sets the tall canvas up first
      const ItemKey k = bag.keyAt(idx - nf);
      if (!bagRowShows(idx % per, (uint8_t)k)) {
        rows = false;
        printf("      row %u (%s) does not show icon %u alone\n", idx, itemEntry(k).name, (unsigned)k);
      }
      checked++;
    }
    char m[96];
    snprintf(m, sizeof(m), "the bag: each of the %d items shows its own icon and no other", checked);
    ck(rows && checked == ITEM_COUNT - 1, m);
  }
  bagPage = 0;
  bagOpen = false;

  // --- the battle bag: four cells a page, the battle-usable items in key order ---
  bag.clear();
  for (ItemKey k = IT_POKEBALL; k <= IT_FULLHEAL; k++) bag.add(k, 2);
  if (pet.isEgg()) pet.dbgHatchAs(6, false);   // an egg cannot battle
  startTrainerBattle(3, false);
  ck(battleOpen, "(premise: a gym battle is open)");
  btlMenu = 3;
  {
    bool cells = true;
    for (uint8_t pg = 0; pg < 2; pg++) {
      btlBagPage = pg;
      render();
      for (int c = 0; c < 4; c++) {
        int x, y, w, h;
        uiBtlCellRect(c, &x, &y, &w, &h);
        const uint8_t want = (uint8_t)(IT_POKEBALL + pg * 4 + c);
        if (!only(x, y, w, h, want)) { cells = false; printf("      page %u cell %d is not icon %u alone\n", pg, c, want); }
      }
    }
    ck(cells, "the battle bag: each of the 8 cells shows its own item's icon and no other");
  }
  battleOpen = false;
  btlMenu = 0;
  btlBagPage = 0;

  // --- the Den: spoils and mart ---
  exploreOpen = true;
  {
    int x, y, w, h;
    uiExploreTabRect(2, &x, &y, &w, &h);
    onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  }
  denStart(1, 99u, 0);
  denPickPartner(0);
  gDen.phase = DR_SPOILS;
  uint8_t mv = 0;
  for (uint8_t m = 1; m < MOVE_COUNT && !mv; m++)
    if (MOVE_TBL[m].type == T_GHOST && MOVE_TBL[m].cat != MC_STATUS) mv = m;
  gDen.card[0].kind = DC_CHARM; gDen.card[0].id = 9;    // SOOTHE BELL
  gDen.card[1].kind = DC_MOVE;  gDen.card[1].id = mv;   // a GHOST move: the GHOST TM
  gDen.card[2].kind = DC_CHARM; gDen.card[2].id = 33;   // FAIRY FEATHER, the last charm
  render();
  {
    int x, y, w, h;
    uiDenHit(DNH_CARD, 0, &x, &y, &w, &h, nullptr);
    ck(only(x, y, w, h, ICON_CHARM1 + 9 - 1), "spoils: a charm card shows that charm's icon");
    uiDenHit(DNH_CARD, 1, &x, &y, &w, &h, nullptr);
    ck(mv && only(x, y, w, h, ICON_TM + T_GHOST), "spoils: a NEW MOVE card shows its type's TM");
    uiDenHit(DNH_CARD, 2, &x, &y, &w, &h, nullptr);
    ck(only(x, y, w, h, ICON_CHARM1 + 33 - 1), "spoils: the last charm has the last charm icon (not the HERB after it)");
  }
  gDen.phase = DR_MART;
  static const uint8_t KIND[DEN_WARES] = { DW_CHARM, DW_HERB, DW_DISC, DW_CANDY, DW_POTION, DW_CHARM };
  for (uint8_t i = 0; i < DEN_WARES; i++) {
    gDen.ware[i] = DenWare();
    gDen.ware[i].kind = KIND[i];
    gDen.ware[i].id = KIND[i] == DW_CHARM ? 2 : KIND[i] == DW_DISC ? mv : 0;
  }
  gDen.ware[5].hidden = true;
  render();
  {
    static const uint8_t WANT[DEN_WARES] = { ICON_CHARM1 + 1, ICON_HERB, ICON_TM + T_GHOST, ICON_CANDY, ICON_POTION, ICON_NONE };
    static const char *WHAT[DEN_WARES] = { "a charm", "the REVIVAL HERB", "a disc (its type's TM)", "the RARE CANDY",
                                           "the POTION", "the MYSTERY ITEM: none" };
    for (uint8_t i = 0; i < DEN_WARES; i++) {
      int x, y, w, h;
      char m[96];
      snprintf(m, sizeof(m), "mart: %s", WHAT[i]);
      ck(uiDenHit(DNH_WARE, i, &x, &y, &w, &h, nullptr) && only(x, y, w, h, WANT[i]), m);
    }
  }

  // --- the STATS sheet: the charms carried, and nothing else on the page ---
  gDen = DenRun();   // the mart's run is still on, and denStart() refuses over one
  ck(denStart(1, 7u, 0) && denPickPartner(0), "(premise: a fresh run starts)");
  {
    uint8_t c = 0;
    while (c < DEN_COLS - 1 && !(denChoices(gDen) >> c & 1)) c++;
    gDen.map[0][c].kind = DN_FIGHT;
    denGo(c);
  }
  ck(gDen.phase == DR_FIGHT, "(premise: a Den fight is on)");
  for (uint8_t i = 0; i < DEN_CHARMS_MAX; i++) gDen.charms[i] = 0;
  gDen.charms[0] = 2;    // LEFTOVERS
  gDen.charms[1] = 33;   // FAIRY FEATHER
  render();
  {
    int x, y, w, h;
    uiDenHit(DNH_STATS, 0, &x, &y, &w, &h, nullptr);
    onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
    render();
    const std::vector<bool> got = iconsIn(0, 0, 466, H);
    bool ok = got[ICON_CHARM1 + 1] && got[ICON_CHARM1 + 32];
    for (uint8_t i = 1; i < ICON_COUNT; i++)
      if (got[i] && i != ICON_CHARM1 + 1 && i != ICON_CHARM1 + 32) ok = false;
    ck(uiDenHit(DNH_CLOSE, 0, &x, &y, &w, &h, nullptr) && ok,
       "the STATS sheet shows the two charms carried, and no other icon");
    onTap((int16_t)(x + w / 2), (int16_t)(y + h / 2));
  }

  // --- without the file: nothing, and the screens still draw ---
  emuSetSpriteDir("/nonexistent/mons");
  uiIconsReset();
  ck(forkIcon(ICON_POTION) == nullptr, "without items.bin there is no icon");
  gDen.phase = DR_MART;
  gDen.ware[0] = DenWare();
  gDen.ware[0].kind = DW_CHARM;
  gDen.ware[0].id = 2;
  render();
  {
    int x, y, w, h;
    ck(uiDenHit(DNH_WARE, 0, &x, &y, &w, &h, nullptr) && only(x, y, w, h, ICON_NONE),
       "and the mart draws its rows without one");
  }

  // --- the board: never, even with the file there ---
  emuSetSpriteDir((root + "/mons").c_str());
  uiIconsReset();
  forkSetFeatures(false);
  ck(forkIcon(ICON_POTION) == nullptr, "with the fork's features off, no icon even with items.bin present");
  ck(!forkDrawIcon(ICON_POTION, 100, 100, 40), "and forkDrawIcon() draws nothing");
  forkSetFeatures(true);
  ck(forkIcon(ICON_POTION) != nullptr, "(premise: the same file does give icons with them on)");

  printf(bad ? "SOME CHECKS FAILED\n" : "ALL CHECKS PASSED\n");
  return bad ? 1 : 0;
}
