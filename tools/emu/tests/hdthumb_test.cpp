// The phone's smooth icons (thumbshd.bin / formthumbshd.bin, make_thumbs_hd.py).
//
// Three things, each of which could fail quietly:
//  - the board never sees them: with forkFeatures() off every thumbnail draws
//    through the old nearest-neighbour code, which is what keeps the 466x466
//    screenshots byte-identical (android/PHONE_LAYOUT_PLAN.md, Phase 1);
//  - the HD twin of a blob is the SAME creature. The lookup goes by position in
//    the file, so an off-by-one would put every species in its neighbour's
//    picture. Checked by palette, which Scale4x never changes, over every
//    species and every form -- pixels, not pointers (CLAUDE.md § 3);
//  - the CALLERS use it (trap 1): the HOME tab, rendered through the real
//    sketch, must change when the HD files are taken away;
//  - the ANIMATED sprite is smoothed the same way, as it is drawn, through
//    drawPmdActFit(), and lands in the rect its blocks would have covered,
//    so nothing laid out around the creature moves.
//
// Needs both files beside the sprites: `python3 tools/pack_forms.py --unpack`.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "dex.h"
#include "fork.h"
#include "sdmon.h"
#include <set>
#include <string.h>
#include <vector>

uint32_t g_seed = 0x4D7;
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
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound;
extern SdThumbs formThumbs, thumbsHd, formThumbsHd;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
const uint8_t *thumbHdFor(const uint8_t *b);
bool drawThumbHd(const uint8_t *lo, int dx, int dy, int dw, int dh, bool flip, int32_t sil);
bool drawThumbHdAt(const uint8_t *b, int ox, int oy, int s, bool flip, int32_t sil);
void drawThumb(const uint8_t *b, int x, int y, int s, bool sil);
bool drawPmdFrameSmooth(const uint8_t *fr, int w, int h, const uint16_t *pal, int x0, int y0, int s, int32_t sil);
void drawPmdActFit(PmdMon &m, uint8_t actId, int cx, int groundY, uint32_t t, bool loop, bool sil,
                   uint8_t maxS, int fitH, int capH);
void ensureMon();
extern PmdMon pmd;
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

// The HD twin is the creature's whole PMD frame, so it holds every colour of
// the low-res blob (which nearest-neighbour shrinking may have thinned), and
// exactly those colours when the blob was not shrunk (both sides under 40).
// Scale4x invents none. `lo` is thumbs or formThumbs. Returns how many slots were compared; *bad counts the
// twins that fail it, *exact how many were held to equality.
static int samePalettes(const SdThumbs &lo, int *bad, int *exact) {
  int n = 0;
  *bad = *exact = 0;
  for (int i = 1; i <= lo.count; i++) {
    // through the firmware's own lookup, not slot i of the file: the lookup is
    // where an off-by-one would live
    const uint8_t *a = lo.get((int16_t)i), *b = a && a[0] ? thumbHdFor(a) : nullptr;
    if (!a || !a[0]) continue;
    n++;
    const std::set<uint16_t> pa = palOf(a), pb = b && b[0] ? palOf(b) : std::set<uint16_t>();
    bool ok = true;
    for (uint16_t c : pa) ok = ok && pb.count(c);
    if (a[0] < 40 && a[1] < 40) { (*exact)++; ok = ok && pa == pb; }
    if (!ok) {
      if (*bad < 3) printf("     slot %d: the HD twin is another creature\n", i);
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
  CHECK(!drawThumbHdAt(zard, 0, 0, 2, false, -1) && !thumbsHd.loaded,
        "board: no HD art, and the file is not even loaded");
  gfx->fillScreen(0);
  drawThumb(zard, 100, 100, 3, false);
  {
    const std::set<uint16_t> pal = palOf(zard);
    int off = 0;
    for (uint16_t p : std::vector<uint16_t>(gfx->buffer(), gfx->buffer() + 466 * H))
      if (p && !pal.count(p)) off++;
    CHECK(off == 0, "board: drawThumb paints only the thumbnail's own colours (%d others)", off);
  }

  // ---- the phone: the same creature ---------------------------------------
  forkSetFeatures(true);
  gfx->fillScreen(0);
  CHECK(drawThumbHdAt(zard, 100, 100, 3, false, -1) && thumbsHd.loaded && formThumbsHd.loaded,
        "phone: the HD files load and the draw takes them");
  {
    // Blended edges are the point: colours that are in no palette at all.
    const std::set<uint16_t> pal = palOf(zard);
    int off = 0;
    for (uint16_t p : std::vector<uint16_t>(gfx->buffer(), gfx->buffer() + 466 * H))
      if (p && !pal.count(p)) off++;
    CHECK(off > 20, "phone: the edges are blended, not stepped (%d blended pixels)", off);
  }
  CHECK(thumbsHd.count == thumbs.count, "thumbshd.bin has a slot per dex (%u vs %u)", thumbsHd.count, thumbs.count);
  int bad, exact, n = samePalettes(thumbs, &bad, &exact);
  CHECK(n > 900 && exact > 100 && bad == 0,
        "every species' HD twin is that species (%d compared, %d exactly, %d wrong)", n, exact, bad);
  if (!formThumbs.loaded) formThumbs.load("formthumbs.bin");
  CHECK(formThumbsHd.count == formThumbs.count, "formthumbshd.bin has a slot per form (%u vs %u)",
        formThumbsHd.count, formThumbs.count);
  n = samePalettes(formThumbs, &bad, &exact);
  CHECK(n > 40 && bad == 0, "every form's HD twin is that form (%d compared, %d wrong)", n, bad);

  // ---- a caller: the HOME tab, on the pet screen -----------------------------
  // MAGIKARP: hatched, it has nothing to offer, so no learn prompt covers the
  // pet screen.
  pet.dbgHatchAs(129, false);
  step(3);
  const std::vector<uint16_t> withHd = frame();
  SdThumbs saved = thumbsHd;
  thumbsHd.loaded = false;               // as if the forms pack were missing
  const std::vector<uint16_t> without = frame();
  thumbsHd = saved;
  int tabDiff = 0;
  const int tabTop = H - 120;            // the tab bar is the bottom of the canvas
  for (int i = 0; i < 466 * H; i++)
    if (withHd[i] != without[i] && i / 466 >= tabTop) tabDiff++;
  CHECK(tabDiff > 20, "the HOME tab draws the HD art (%d pixels differ in the tab bar)", tabDiff);
  CHECK(frame() == withHd, "and puts it back once the file is there again");

  // ---- the animated sprite ------------------------------------------------
  ensureMon();
  const PmdAct &a = pmd.acts[PMD_IDLE];
  CHECK(pmd.loaded && a.frames && pmd.dex == 129, "MAGIKARP's PMD sprite is loaded");
  struct Box { int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1, off = 0; };
  auto measure = [&]() {
    Box b;
    std::set<uint16_t> pal(pmd.pal, pmd.pal + pmd.palCount);
    const uint16_t *f = gfx->buffer();
    for (int y = 0; y < H; y++)
      for (int x = 0; x < 466; x++) {
        const uint16_t p = f[y * 466 + x];
        if (!p) continue;
        if (x < b.x0) b.x0 = x;
        if (x > b.x1) b.x1 = x;
        if (y < b.y0) b.y0 = y;
        if (y > b.y1) b.y1 = y;
        if (!pal.count(p)) b.off++;
      }
    return b;
  };
  forkSetFeatures(false);
  CHECK(!drawPmdFrameSmooth(a.data, a.w, a.h, pmd.pal, 50, 50, 5, -1), "board: the animated frame is never smoothed");
  gfx->fillScreen(0);
  drawPmdActFit(pmd, PMD_IDLE, 233, 400, 0, true, false, 5, 170, 250);
  const Box blocks = measure();
  CHECK(blocks.x1 > 0 && blocks.off == 0, "board: drawPmdActFit paints the sprite's own colours (%d others)", blocks.off);
  forkSetFeatures(true);
  gfx->fillScreen(0);
  drawPmdActFit(pmd, PMD_IDLE, 233, 400, 0, true, false, 5, 170, 250);
  const Box smooth = measure();
  CHECK(smooth.off > 20, "phone: drawPmdActFit blends the edges (%d blended pixels)", smooth.off);
  // bilinear edges may bleed a pixel past the blocks or stop short of them
  const int s5 = 5;
  CHECK(abs(smooth.x0 - blocks.x0) <= s5 && abs(smooth.x1 - blocks.x1) <= s5 &&
        abs(smooth.y0 - blocks.y0) <= s5 && abs(smooth.y1 - blocks.y1) <= s5,
        "phone: and it covers the blocks' rect (%d,%d-%d,%d vs %d,%d-%d,%d)",
        smooth.x0, smooth.y0, smooth.x1, smooth.y1, blocks.x0, blocks.y0, blocks.x1, blocks.y1);

  printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
  return fails ? 1 : 0;
}
