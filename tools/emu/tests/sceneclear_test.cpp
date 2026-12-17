// Things drawn over a phone scene stay clear of what the scene draws, driven
// through the real sketch at the phone's canvas with the fork's features on.
//
// - The fight: your creature is fitted by its HEIGHT, so a wide one ran under
//   your own HP plate (CORVIKNIGHT's wing and foot). Every species with a
//   sprite is drawn in a real fight frame, and no painted pixel of its idle
//   animation may land inside the plate.
// - The expedition: the walking bonus was free text over the sky, and on the
//   volcano it sat across the smoke column. It is on a card now, so the card's
//   pixels must not change while the scene behind it animates, on every site
//   and in both states (choosing a trip, and the countdown while it is out,
//   where the digits tick and so only the card's frame is held still -- which
//   also catches the card resizing as the digits change width).
//
// Each guard has a companion proving it engaged: some species were lifted
// clear (CORVIKNIGHT among them) while others stayed where they stood, and
// the scene around the card did animate.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "battle.h"
#include "fork.h"
#include "sdmon.h"
#include <cstdio>
#include <cstring>
#include <vector>

uint32_t g_seed = 0x5CE7E;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
void render();
void startBattle(int16_t dex, uint8_t lvl);
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
void rtcSetEpoch(uint32_t e);
uint32_t rtcEpoch();
bool uiBtlMonDrawn(uint8_t who);
void uiBtlMonFeet(uint8_t who, int *cx, int *feet);
bool uiBtlPlateRect(uint8_t who, int *x, int *y, int *w, int *h);
bool uiExpCardRect(int *x, int *y, int *w, int *h);
void uiExploreTabRect(int i, int *x, int *y, int *w, int *h);
void uiExploreRects(int *regY, int *regH, int *difY, int *difH, int *btnY, int *btnH);
uint8_t pmdFitScale(PmdMon &m, uint8_t maxS, int fitH);
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, battleOpen, exploreOpen, forkExpMode, gFitLine;
extern uint16_t gRegionArt;
extern uint8_t forkExpSite, forkExpLen;
extern PmdMon btlPmd[2];

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static const int H = 1010;
static const int FIT_H = 210;   // the box btlPhoneScene() fits your creature to
static const int CORVIKNIGHT = 823;
static const int CARD_R = 16;   // the card's corner radius

static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 16) { emuAdvanceMs(16); render(); }
}

// How many painted pixels of your creature's idle animation, placed where the
// last frame put it, land inside the rect.
static int paintedInside(int px, int py, int pw, int ph) {
  PmdMon &m = btlPmd[0];
  const PmdAct &a = m.acts[PMD_IDLE];
  int cx, feet;
  uiBtlMonFeet(0, &cx, &feet);
  gFitLine = true;
  const int s = pmdFitScale(m, 6, FIT_H);
  gFitLine = false;
  const int base = a.base ? a.base : a.h, x0 = cx - a.w * s / 2, y0 = feet - base * s;
  int n = 0;
  for (uint8_t f = 0; f < a.frames; f++)
    for (int r = 0; r < a.h; r++)
      for (int c = 0; c < a.w; c++) {
        if (a.data[(uint32_t)f * a.w * a.h + (uint32_t)r * a.w + c] == 0xFF) continue;
        const int x = x0 + c * s, y = y0 + r * s;   // the block this pixel paints
        if (x + s > px && x < px + pw && y + s > py && y < py + ph) n++;
      }
  return n;
}

static std::vector<uint16_t> grab(int x, int y, int w, int h) {
  std::vector<uint16_t> v;
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++) v.push_back(gfx->buffer()[(size_t)yy * 466 + xx]);
  return v;
}

// The expedition's middle, for every site: the card sits between the tabs and
// the site row, and its pixels hold still while the scene behind it moves.
static void checkCard(const char *state, bool ticking) {
  int tx, ty, tw, th, regY, regH, difY, difH, btnY, btnH;
  uiExploreTabRect(1, &tx, &ty, &tw, &th);
  uiExploreRects(&regY, &regH, &difY, &difH, &btnY, &btnH);
  bool placed = true, still = true, moved = false;
  for (uint8_t site = 0; site < FORK_EXP_SITES; site++) {
    forkExpSite = site;
    int x, y, w, h;
    render();
    if (!uiExpCardRect(&x, &y, &w, &h)) { placed = false; continue; }
    if (y < ty + th || y + h > regY || x < 0 || x + w > 466) {
      printf("  site %u: card %d,%d %dx%d, tabs end %d, site row at %d\n", site, x, y, w, h, ty + th, regY);
      placed = false;
    }
    // the sky to either side of the card, a band as tall as it
    const int sx = 4, sw = x - 12 > sx ? x - 12 - sx : 0;
    const std::vector<uint16_t> c0 = grab(x, y, w, h), s0 = grab(sx, y - 40, sw, h + 80);
    for (int i = 0; i < 12; i++) {
      step(400);
      const std::vector<uint16_t> c1 = grab(x, y, w, h);
      for (size_t k = 0; still && k < c0.size(); k++) {
        const int kx = (int)(k % w), ky = (int)(k / w);
        // the rounded corners show the scene through them, as any box's do
        if ((kx < CARD_R || kx >= w - CARD_R) && (ky < CARD_R || ky >= h - CARD_R)) continue;
        // a running countdown changes its own digits: there, only the card's
        // frame around the text is held still
        if (ticking && kx >= 12 && kx < w - 12 && ky >= 12 && ky < h - 12) continue;
        if (c0[k] != c1[k]) {
          printf("  site %u: changed at %d,%d of a %dx%d card\n", site, kx, ky, w, h);
          still = false;
        }
      }
      if (grab(sx, y - 40, sw, h + 80) != s0) moved = true;
    }
  }
  char buf[120];
  snprintf(buf, sizeof(buf), "%s: the card sits between the tabs and the site row on every site", state);
  ck(placed, buf);
  snprintf(buf, sizeof(buf), "%s: the card's pixels hold still while the scene animates", state);
  ck(still, buf);
  snprintf(buf, sizeof(buf), "%s: ...and the scene beside it did animate", state);
  ck(moved, buf);
}

int main() {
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
  emuSetClockPaused(true);
  pet.dbgHatchAs(25, false);
  pet.ageMinutes = 30 * 60;
  pet.relearnFromLevel();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 90;

  // ---- the fight: your creature clears your plate ------------------------------
  startBattle(71, 29);   // VICTREEBEL
  step(3000);            // both have stepped in
  int px, py, pw, ph;
  ck(battleOpen && uiBtlPlateRect(0, &px, &py, &pw, &ph), "the phone's fight has your plate");
  int species = 0, overlapping = 0, lifted = 0, stayed = 0, deepest = -1, worstDex = 0, worst = 0;
  bool corviLifted = false, pastTop = false;
  for (int16_t d = 1; d <= DEX_COUNT; d++) {
    if (!btlPmd[0].load(d) || !btlPmd[0].has(PMD_IDLE)) continue;
    render();
    if (!uiBtlMonDrawn(0)) continue;
    species++;
    int cx, feet;
    uiBtlMonFeet(0, &cx, &feet);
    if (feet > deepest) deepest = feet;
    if (feet < py - 6) pastTop = true;
    const int n = paintedInside(px, py, pw, ph);
    if (n) { overlapping++; if (n > worst) { worst = n; worstDex = d; } }
  }
  // a second pass once the deepest stance is known: who was lifted, who was not
  for (int16_t d = 1; d <= DEX_COUNT; d++) {
    if (!btlPmd[0].load(d) || !btlPmd[0].has(PMD_IDLE)) continue;
    render();
    if (!uiBtlMonDrawn(0)) continue;
    int cx, feet;
    uiBtlMonFeet(0, &cx, &feet);
    if (feet < deepest) { lifted++; if (d == CORVIKNIGHT) corviLifted = true; }
    else stayed++;
  }
  printf("  %d species drawn: %d lifted clear, %d where they stood\n", species, lifted, stayed);
  ck(species > 900, "nearly every species has a sprite to check");
  ck(!overlapping, "no species paints under your plate");
  if (overlapping) printf("  (%d do; the worst is dex %d, %d px)\n", overlapping, worstDex, worst);
  ck(corviLifted, "CORVIKNIGHT, which did, was lifted clear");
  ck(stayed > 0 && lifted < species, "and a creature that already clears it is not moved");
  ck(!pastTop, "none is lifted past the plate's top edge");
  battleOpen = false;

  // ---- the expedition: the line sits on a card ---------------------------------
  exploreOpen = true;
  forkExpMode = true;
  forkExpLen = 1;
  checkCard("choosing a trip", false);
  ck(forkExpSend(pet, FORK_EXP_VOLCANO, 1, rtcEpoch()), "a trip goes out");
  exploreOpen = true;
  forkExpMode = true;
  checkCard("out on a trip", true);

  printf("%s\n", bad ? "FAILED" : "all passed");
  return bad ? 1 : 0;
}
