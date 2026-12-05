// Training that hardens with level (fork.h section 20; android/FEATURES_PLAN.md,
// the playtest notes). The tier and its numbers first (pure), then the pay
// through the real Pet, then the two games through the real sketch at the
// phone's canvas: the swinging bag refusing a tap off it, the reaction test's
// shorter window and smaller target, the HUD's multiplier, and a whole bag
// session paying the scaled amount. With the switch off every answer is the
// board's, which is checked alongside each rule.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "fork.h"
#include <cstdio>
#include <vector>

uint32_t g_seed = 0x7a1;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void FakeESP::restart() { exit(0); }

void setup();
void loop();
void render();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, sackOpen, spdOpen;
extern uint16_t sackHits, spdHits;
extern uint8_t sackGain;
extern int16_t spdX, spdY;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);
int gameY(int y);
void startSack();
void startSpeedGame();
void leaveSack();
void leaveSpeed();
int uiSpdLife();
int uiSpdHitR();
void uiSackBagRect(int *x, int *y, int *w, int *h);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void tap(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(1);
  g_touchDown = false; emuFireInterrupt(); step(1);
}
static void fakeBackup() {}

// A healthy, awake creature at `level`, with perfect IVs so the ceiling is
// 100 and never the thing that limits a gain, and no training yet.
static void atLevel(uint8_t level) {
  pet.ageMinutes = (uint32_t)(level - 1) * MINUTES_PER_LEVEL;
  while (pet.hasLearnOffer()) pet.declineLearn();
  pet.sleeping = false;
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 90;
  pet.ivAtk = pet.ivDef = pet.ivSpe = pet.ivHp = 31;
  pet.trAtk = pet.trDef = pet.trSpe = 0;
}

int main() {
  // ===================== the tier and its numbers (pure) =====================
  {
    forkSetFeatures(false);
    bool off0 = true;
    for (int l = 1; l <= 100; l++) off0 &= forkTrainTier((uint8_t)l) == 0;
    CHECK(off0, "switch off: tier 0 at every level, so the board never changes");
    forkSetFeatures(true);
    CHECK(forkTrainTier(1) == 0 && forkTrainTier(24) == 0 && forkTrainTier(25) == 1 &&
          forkTrainTier(49) == 1 && forkTrainTier(50) == 2 && forkTrainTier(74) == 2 &&
          forkTrainTier(75) == 3 && forkTrainTier(100) == 3 && forkTrainTier(255) == 3,
          "tiers: 1-24, 25-49, 50-74, 75 and up");
    CHECK(forkTrainPayPct(0) == 100 && forkTrainPayPct(1) == 125 && forkTrainPayPct(2) == 150 &&
          forkTrainPayPct(3) == 175 && forkTrainPayPct(9) == 175,
          "the pay: 100 / 125 / 150 / 175 %%, clamped past the last tier");
    bool same = true;
    for (int h = 0; h <= 60; h++) {
      const int board = 1100 - h * 32 < 380 ? 380 : 1100 - h * 32;
      same &= forkSpdLife(0, (uint16_t)h, 1100, 380) == board;
    }
    CHECK(same && forkSpdRadius(0, 46) == 46, "tier 0's reaction window and target are the board's exactly");
    bool harder = true;
    for (uint8_t t = 1; t < FORK_TRAIN_TIERS; t++) {
      harder &= forkSpdLife(t, 0, 1100, 380) < forkSpdLife(t - 1, 0, 1100, 380);
      harder &= forkSpdLife(t, 60, 1100, 380) < forkSpdLife(t - 1, 60, 1100, 380);
      harder &= forkSpdRadius(t, 46) < forkSpdRadius(t - 1, 46);
    }
    CHECK(harder && forkSpdLife(3, 1000, 1100, 380) >= 280,
          "each tier: a shorter window and a smaller target, never a window under 280 ms (%u)",
          (unsigned)forkSpdLife(3, 1000, 1100, 380));
    int amp[FORK_TRAIN_TIERS] = {};
    for (uint8_t t = 0; t < FORK_TRAIN_TIERS; t++)
      for (uint32_t ms = 0; ms < 10000; ms += 10) {
        const int a = abs(forkSackSwayX(t, ms));
        if (a > amp[t]) amp[t] = a;
      }
    CHECK(amp[0] == 0 && amp[1] > 0 && amp[2] > amp[1] && amp[3] > amp[2],
          "the bag stays still at tier 0 and swings wider each tier (%d %d %d %d)", amp[0], amp[1], amp[2], amp[3]);
  }

  // ===================== the pay, through the real Pet =====================
  {
    forkSetFeatures(true);
    pet.dbgHatchAs(4, false);
    atLevel(10);
    const uint8_t g10 = pet.trainStrength(40);
    atLevel(80);
    const uint8_t g80 = pet.trainStrength(40);
    CHECK(g10 == 10 && g80 == 17, "40 hits on the bag: +10 ATK at level 10, +17 at level 80 (%u, %u)", g10, g80);
    atLevel(80);
    const uint8_t cap80 = pet.trainStrength(400);
    atLevel(10);
    const uint8_t cap10 = pet.trainStrength(400);
    CHECK(cap10 == 18 && cap80 == forkTrainPay(18, 3), "and the session cap scales too: 18 -> %u (%u)",
          (unsigned)forkTrainPay(18, 3), cap80);
    atLevel(60);
    const uint8_t s60 = pet.trainSpeed(20);
    CHECK(s60 == 15 && pet.trSpe == 15, "20 reactions at level 60: +15 SPE (x1.5 of 10; %u)", s60);
    atLevel(80);
    pet.trAtk = 95;
    const uint8_t near = pet.trainStrength(400);
    CHECK(near == 5 && pet.trAtk == 100, "the IV-bound ceiling still holds: +5 to 100, not +31 (%u)", near);
    forkSetFeatures(false);
    atLevel(80);
    const uint8_t board = pet.trainStrength(400);
    atLevel(80);
    const uint8_t boardS = pet.trainSpeed(40);
    CHECK(board == 18 && boardS == 18, "switch off at level 80: the board's 18 and 18 (%u, %u)", board, boardS);
  }

  // ===================== the games, through the sketch =====================
  forkSetFeatures(true);
  gHostSaveBackup = fakeBackup;
  gHostSaveRestore = fakeBackup;
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  gRegionArt = 0xFFFF;
  setup();
  emuSetClockPaused(true);
  if (pet.awaitingStarter()) pet.dbgHatchAs(4, false);
  step(3);

  // ---- the bag ----
  {
    int bx, by, bw, bh;
    atLevel(10);
    startSack();
    render();
    tap(30, H - 60);   // far from the bag
    CHECK(sackOpen && sackHits == 1, "level 10: a tap anywhere is a hit, as on the board (%u)", sackHits);
    uiSackBagRect(&bx, &by, &bw, &bh);
    const int x0 = bx;
    step(25);
    uiSackBagRect(&bx, &by, &bw, &bh);
    CHECK(bx == x0, "and the bag hangs still");
    leaveSack();

    atLevel(80);
    const uint8_t before = pet.trAtk;
    startSack();
    render();
    uiSackBagRect(&bx, &by, &bw, &bh);
    int moved = 0;
    const int first = bx;
    for (int i = 0; i < 40; i++) {
      step(1, 25);
      uiSackBagRect(&bx, &by, &bw, &bh);
      if (abs(bx - first) > moved) moved = abs(bx - first);
    }
    CHECK(moved > 100, "level 80: the bag swings (%d px)", moved);
    const uint16_t h0 = sackHits;
    tap(30, H - 60);
    CHECK(sackOpen && sackHits == h0, "a tap off the swinging bag is not a hit (%u)", sackHits);
    // Forty taps, each aimed where the bag is at that moment.
    for (int i = 0; i < 40; i++) {
      uiSackBagRect(&bx, &by, &bw, &bh);
      tap(bx + bw / 2, by + bh / 2);
    }
    CHECK(sackHits == h0 + 40, "every tap on the bag is a hit (%u of 40)", (unsigned)(sackHits - h0));
    const uint16_t hits = sackHits;
    step(600);   // past the 10 s and into the results
    CHECK(sackGain == forkTrainPay(hits / 4, 3) && pet.trAtk == before + sackGain,
          "the session pays x1.75: %u hits -> +%u ATK (%u -> %u)", hits, sackGain, before, pet.trAtk);
    step(250);
    CHECK(!sackOpen, "and closes after its results");
  }

  // ---- the reaction test ----
  {
    atLevel(10);
    startSpeedGame();
    const int life10 = uiSpdLife(), r10 = uiSpdHitR();
    leaveSpeed();
    atLevel(80);
    startSpeedGame();
    const int life80 = uiSpdLife(), r80 = uiSpdHitR();
    CHECK(life10 == 1100 && life80 < life10 && r80 < r10,
          "level 80: a shorter first window (%d ms vs %d) and a smaller target (%d px vs %d)", life80, life10, r80, r10);
    // A tap inside level 10's hit circle but outside level 80's misses at 80.
    spdX = 233; spdY = 300;
    const int ty = gameY(300), between = (r10 + r80) / 2;
    const uint16_t h = spdHits;
    tap(233 + between, ty);
    CHECK(spdHits == h, "a tap %d px out misses at level 80", between);
    leaveSpeed();
    atLevel(10);
    startSpeedGame();
    spdX = 233; spdY = 300;
    tap(233 + between, ty);
    CHECK(spdHits == 1, "and hits at level 10");
    leaveSpeed();
  }

  // ---- the HUD shows the multiplier, and only when there is one ----
  {
    const int y0 = gameY(104) - 4, y1 = gameY(104) + 22;
    auto inkIn = [&](uint8_t level) {
      atLevel(level);
      startSpeedGame();
      spdX = 233; spdY = 330;
      render();
      const uint16_t *b = gfx->buffer();
      const uint16_t bg = b[y0 * 466 + 10];
      int n = 0;
      for (int y = y0; y < y1; y++)
        for (int x = 160; x < 306; x++) n += b[y * 466 + x] != bg;
      leaveSpeed();
      return n;
    };
    const int none = inkIn(10), some = inkIn(80);
    CHECK(none == 0 && some > 40, "the HUD reads x1.75 at level 80 and nothing at level 10 (%d px vs %d)", some, none);
  }

  printf("%s (%d failure%s)\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
  return fails ? 1 : 0;
}
