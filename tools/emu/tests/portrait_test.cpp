// The phone's card icons are PMD portraits (portraits.bin / formportraits.bin,
// tools/pack_portraits.py), and nothing else is.
//
//  - the board never sees them: forkFeatures() off, no file is even loaded;
//  - the lookup is the firmware's own, slot for slot with thumbs.bin and
//    formthumbs.bin, over every species and every form;
//  - they are SHARP: a 40 px portrait at an exact multiple paints only its own
//    palette. The bilinear path the HD icons use would blend every seam;
//  - only inside a PortraitScope: the party draws them (trap 1: test the
//    CALLER), while the HOME tab on the same screen keeps its sprite icon and a
//    silhouette is never a portrait.
//
// Needs the files beside the sprites: `python3 tools/pack_portraits.py --unpack`.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "fork.h"
#include "sdmon.h"
#include "party.h"
#include <set>
#include <string.h>
#include <vector>

uint32_t g_seed = 0x9077;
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
extern bool gPanelRound, partyOpen, galleryOpen, galleryDirty, galleryPick;
extern uint8_t galleryRegion, galleryPage, galleryFilter;
extern int16_t galleryDetail;
void uiGalleryCellRect(int i, int *x, int *y, int *w, int *h);
extern SdThumbs formThumbs, portraits, formPortraits;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
const uint8_t *portraitFor(const uint8_t *b);
bool drawPortrait(const uint8_t *b, int x, int y, int side);
void drawThumb(const uint8_t *b, int x, int y, int s, bool sil);
int uiTileNamed(const char *n);
void uiTileGo(int i);
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n) { for (int i = 0; i < n; i++) { emuAdvanceMs(20); loop(); } }
static void fakeBackup() {}

static std::set<uint16_t> palOf(const uint8_t *b) {
  std::set<uint16_t> s;
  for (int i = 0; i < b[2]; i++) s.insert((uint16_t)(b[3 + i * 2] | (b[4 + i * 2] << 8)));
  return s;
}
// Painted pixels on a black canvas whose colour is not in `pal`.
static int offPalette(const std::set<uint16_t> &pal, int *on = nullptr) {
  int off = 0, n = 0;
  for (int k = 0; k < 466 * H; k++) {
    const uint16_t p = gfx->buffer()[k];
    if (!p) continue;
    n++;
    if (!pal.count(p)) off++;
  }
  if (on) *on = n;
  return off;
}
// Through the firmware's lookup, not slot i of the file: that is where an
// off-by-one would live. Returns how many were compared; *bad the mismatches.
static int sameSlots(const SdThumbs &lo, const SdThumbs &pt, int *bad) {
  int n = 0;
  *bad = 0;
  for (int i = 1; i <= lo.count; i++) {
    const uint8_t *a = lo.get((int16_t)i);
    if (!a || !a[0]) continue;
    const uint8_t *want = pt.get((int16_t)i);
    if (!want || !want[0]) continue;   // no portrait: the sprite draws
    n++;
    if (portraitFor(a) != want) {
      if (*bad < 3) printf("     slot %d: another creature's portrait\n", i);
      (*bad)++;
    }
  }
  return n;
}
static std::vector<uint16_t> frame() {
  render();
  const uint16_t *b = gfx->buffer();
  return std::vector<uint16_t>(b, b + 466 * H);
}

int main() {
  gRegionArt = 0xFFFF;
  gHostSaveBackup = gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  setup();
  emuSetClockPaused(true);
  step(3);
  if (pet.awaitingStarter()) pet.chooseStarter(0);
  const uint8_t *zard = thumbs.get(6);
  CHECK(zard && zard[0], "Charizard's thumbnail is there");

  // ---- the board: never ---------------------------------------------------
  forkSetFeatures(false);
  CHECK(!portraitFor(zard) && !drawPortrait(zard, 0, 0, 120) && !portraits.loaded,
        "board: no portrait, and the file is not even loaded");

  // ---- the phone: the files and the lookup ----------------------------------
  forkSetFeatures(true);
  const uint8_t *zp = portraitFor(zard);
  CHECK(zp && portraits.loaded && formPortraits.loaded, "phone: both portrait files load");
  CHECK(zp && zp[0] == 40 && zp[1] == 40, "a portrait is 40x40 (%dx%d)", zp ? zp[0] : 0, zp ? zp[1] : 0);
  CHECK(portraits.count == thumbs.count, "portraits.bin has a slot per dex (%u vs %u)",
        portraits.count, thumbs.count);
  int bad, n = sameSlots(thumbs, portraits, &bad);
  CHECK(n > 900 && bad == 0, "every species finds its own portrait (%d compared, %d wrong)", n, bad);
  if (!formThumbs.loaded) formThumbs.load("formthumbs.bin");
  CHECK(formPortraits.count == formThumbs.count, "formportraits.bin has a slot per form (%u vs %u)",
        formPortraits.count, formThumbs.count);
  n = sameSlots(formThumbs, formPortraits, &bad);
  CHECK(n > 40 && bad == 0, "every form finds its own portrait (%d compared, %d wrong)", n, bad);

  // ---- sharp, not smooth ----------------------------------------------------
  // 120 px is exactly 3x: area-averaging paints whole blocks, every one in the
  // portrait's palette. Bilinear would blend each seam into new colours.
  gfx->fillScreen(0);
  CHECK(drawPortrait(zard, 100, 100, 120), "the portrait draws");
  int on = 0, off = offPalette(palOf(zp), &on);
  CHECK(on > 120 * 120 / 2 && off == 0,
        "at an exact multiple it is pixel art: %d painted, %d off the palette", on, off);

  // ---- only where asked ---------------------------------------------------
  gfx->fillScreen(0);
  drawThumb(zard, 100, 100, 2, false);   // no PortraitScope: the sprite icon
  off = offPalette(palOf(zp), &on);
  CHECK(on > 0 && off > on / 2, "outside a card the icon is the sprite (%d of %d off the portrait)", off, on);

  // ---- a caller: the party, and the HOME tab on the same frame ----------------
  pet.dbgHatchAs(129, false);   // MAGIKARP: nothing to learn, no prompt
  for (int i = 0; i < PARTY_SLOTS; i++) party.slots[i] = PartyMon();
  for (int i = 0; i < 3; i++) {
    PartyMon m;
    m.dex = (int16_t)(3 + 3 * i);   // 3 6 9
    m.level = 40;
    party.replaceAt(i, m);
  }
  uiTileGo(uiTileNamed("party"));
  step(10);
  CHECK(partyOpen, "the party is open");
  const std::vector<uint16_t> with = frame();
  portraits.loaded = false;   // as if the pack were missing
  const std::vector<uint16_t> without = frame();
  portraits.loaded = true;
  const int tabTop = H - 120;   // the tab bar is the bottom of the canvas
  int cards = 0, tab = 0;
  for (int i = 0; i < 466 * H; i++)
    if (with[i] != without[i]) (i / 466 >= tabTop ? tab : cards)++;
  CHECK(cards > 3000, "the party's cards draw portraits (%d pixels differ)", cards);
  CHECK(tab == 0, "and the HOME tab keeps its sprite icon (%d pixels differ in the bar)", tab);
  CHECK(frame() == with, "the portraits come back once the file is there again");

  // ---- a silhouette is never a portrait -------------------------------------
  // The Pokedex grid is a scope, and draws a species nobody has met as ink.
  // Only BULBASAUR is registered: its card must change with the portraits
  // (the scope engaged), the eleven silhouettes beside it must not.
  for (size_t i = 0; i < sizeof(pet.dexReg); i++) pet.dexReg[i] = 0;
  pet.dexReg[0] |= 1;
  uiTileGo(uiTileNamed("dex"));
  galleryPick = false; galleryRegion = 0; galleryFilter = 0; galleryPage = 0;
  galleryDetail = 0; galleryDirty = true;
  step(4);
  CHECK(galleryOpen && !galleryPick, "the Kanto grid is open");
  const std::vector<uint16_t> gWith = frame();
  portraits.loaded = false;
  galleryDirty = true;
  const std::vector<uint16_t> gWithout = frame();
  portraits.loaded = true;
  galleryDirty = true;
  int own = 0, shadows = 0;
  for (int c = 0; c < 12; c++) {
    int x, y, w, h;
    uiGalleryCellRect(c, &x, &y, &w, &h);
    for (int yy = y; yy < y + h; yy++)
      for (int xx = x; xx < x + w; xx++) {
        const size_t k = (size_t)yy * 466 + xx;
        if (k < gWith.size() && gWith[k] != gWithout[k]) (c == 0 ? own : shadows)++;
      }
  }
  CHECK(own > 500, "BULBASAUR's card draws its portrait (%d pixels differ)", own);
  CHECK(shadows == 0, "and the silhouettes stay silhouettes (%d pixels differ)", shadows);

  printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
  return fails ? 1 : 0;
}
