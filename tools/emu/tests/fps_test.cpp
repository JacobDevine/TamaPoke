// The phone's FRAME RATE setting (android/REDESIGN_PLAN.md part 10d), driven
// through the REAL sketch at the phone's canvas with the clock paused:
// uiPhonePeriod() -- the setting's only reader -- in every mode, lit, dimmed
// and dark; 120 offered only with a fast display; the choice through the fork
// record and back; settings' own row answering where it is drawn; and the
// round board's period whatever the record says.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "fork.h"
#include "ckpt.h"
#include <string.h>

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
void render();
extern Pet pet;
extern Arduino_Canvas *gfx;
extern int16_t gPanelH, gInsetTop, gInsetBot, gGfxOriginY, gFrameSquareY;
extern bool gPanelRound, clockOpen, resetConfirm, screenOff, battleOpen;
extern uint8_t clockPage, dimStage, gBrightNow;
extern uint32_t lastInteract;
extern void (*gHostSaveBackup)();
extern void (*gHostSaveRestore)();
uint8_t uiCurrentScreen();
bool uiPolishOn();
uint32_t uiPhonePeriod(uint32_t period, uint32_t now);
bool uiFrameRateRect(int i, int *x, int *y, int *w, int *h);
bool uiSaveBtnRect(int i, int *x, int *y, int *w, int *h);
bool uiStandbyRect(int *x, int *y, int *w, int *h);
bool uiUpdateBtnRect(int *x, int *y, int *w, int *h);
bool uiFeedbackBtnRect(int *x, int *y, int *w, int *h);
bool uiStackBand(int *top, int *bot);
float uiStackScrollPos();
void uiStackScrollSet(float pos);
void uiBehWalk(float from, float to);
void startBattle(int16_t dex, uint8_t lvl);
void emuAdvanceMs(uint32_t ms);
void emuSetClockPaused(bool paused);

static const int H = 1010;
static int fails = 0;
#define CHECK(c, ...) do { if (c) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
                           else { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void step(int n, uint32_t ms = 20) {
  for (int i = 0; i < n; i++) { emuAdvanceMs(ms); loop(); }
}
static void tap(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); step(3);
  g_touchDown = false; emuFireInterrupt(); step(3);
}

static uint16_t hz = 60;
static int updateCalls = 0;
static void countUpdate() { updateCalls++; }
static int feedbackCalls = 0;
static char feedbackDiag[200];
static void countFeedback(const char *d) {
  feedbackCalls++;
  snprintf(feedbackDiag, sizeof(feedbackDiag), "%s", d ? d : "");
}
#define SAVE_GAP_PROBE 10   // inside the 20 px gap between RESTORE and the button
static uint16_t fakeMaxHz() { return hz; }
static void noop() {}

// The pet screen with nothing moving and nobody touching: AUTO's idle.
static void settle() {
  pet.sleeping = false;
  uiBehWalk(150, 150);
  for (int i = 0; i < 40 && uiPhonePeriod(100, millis()) != 100; i++) step(1, 300);
}

int main() {
  forkSetFeatures(true);
  gfx->resize(466, H);
  gPanelH = H;
  gPanelRound = false;
  gInsetTop = 42;
  gInsetBot = 0;
  gGfxOriginY = gFrameSquareY = (H - 466) / 2;
  gForkHost.maxHz = fakeMaxHz;
  setup();
  emuSetClockPaused(true);
  step(3);
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  if (pet.isEgg()) pet.dbgHatchAs(4, false);
  pet.fullness = pet.joy = pet.energy = pet.hygiene = 80;
  step(3);
  CHECK(uiPolishOn() && forkFrameRate() == FORK_FPS_AUTO, "a new save starts on AUTO");

  // ---- what is offered ----
  hz = 60;
  CHECK(forkFrameRateChoices() == 2, "a 60 Hz display is offered AUTO and 60");
  forkSetFrameRate(FORK_FPS_120);
  CHECK(forkFrameRate() == FORK_FPS_AUTO && forkData.st.fps == FORK_FPS_AUTO, "and choosing 120 there is refused");
  hz = 120;
  CHECK(forkFrameRateChoices() == 3, "a 120 Hz display is offered 120 as well");

  // ---- the period, lit ----
  settle();
  CHECK(uiPhonePeriod(100, millis()) == 100, "AUTO, idle on the pet screen: the board's 10 fps");
  CHECK(uiPhonePeriod(16, millis()) == 16, "AUTO, a game's 16 ms: unchanged");
  forkSetFrameRate(FORK_FPS_60);
  CHECK(uiPhonePeriod(100, millis()) == 16 && uiPhonePeriod(16, millis()) == 16,
        "60: 16 ms when idle as well as in a game");
  CHECK(uiPhonePeriod(1000, millis()) == 16, "60: even a slow screen's period");
  forkSetFrameRate(FORK_FPS_120);
  CHECK(forkFrameRate() == FORK_FPS_120 && uiPhonePeriod(100, millis()) == 8 && uiPhonePeriod(16, millis()) == 8,
        "120: 8 ms, idle and in a game");

  // ---- dimmed, dark, transfer: the slow rate in every mode ----
  for (uint8_t f = 0; f < FORK_FPS_COUNT; f++) {
    forkSetFrameRate(f);
    dimStage = 1;
    const uint32_t dim = uiPhonePeriod(100, millis());
    dimStage = 0;
    gBrightNow = 0;
    const uint32_t dark = uiPhonePeriod(100, millis());
    gBrightNow = 255;
    screenOff = true;
    const uint32_t off = uiPhonePeriod(100, millis());
    screenOff = false;
    CHECK(dim == 100 && dark == 100 && off == 100,
          "mode %u: dimmed %u, dark %u, screen off %u ms -- the slow rate", f, dim, dark, off);
  }

  // ---- the round board: its own period whatever the record says ----
  forkSetFrameRate(FORK_FPS_120);
  gPanelRound = true;
  CHECK(uiPhonePeriod(100, millis()) == 100 && uiPhonePeriod(85, millis()) == 85,
        "on the round board, 120 chosen: 100 and 85 ms come back as they went in");
  gPanelRound = false;

  // ---- a save without a fast display ----
  hz = 60;
  CHECK(forkData.st.fps == FORK_FPS_120 && forkFrameRate() == FORK_FPS_60 && uiPhonePeriod(100, millis()) == 16,
        "120 kept in the record runs at 60 on a phone without a fast display");
  hz = 120;

  // ---- the record ----
  {
    forkSetFrameRate(FORK_FPS_120);
    Fork reload;
    reload.begin();
    CHECK(reload.st.fps == FORK_FPS_120, "the choice is on disk after a reload");
    uint8_t buf[CKPT_HDR + FORK_BODY_LEN + CKPT_CRC];
    ForkState s, back;
    s.fps = FORK_FPS_60;
    uint16_t n = Fork::encode(s, buf, sizeof(buf), 1);
    CHECK(n && Fork::decode(buf, n, back) && back.fps == FORK_FPS_60, "encode and decode keep 60");
    // a record from before the field: one byte shorter, CRC moved up
    s.fps = FORK_FPS_120;
    n = Fork::encode(s, buf, sizeof(buf), 1);
    uint8_t old[sizeof(buf)];
    memcpy(old, buf, CKPT_HDR + FORK_OFF_FPS);
    const uint16_t on = ckptSeal(old, CKPT_HDR + FORK_OFF_FPS, FORK_MAGIC, FORK_VERSION, 1);
    CHECK(on && Fork::decode(old, on, back) && back.fps == FORK_FPS_AUTO,
          "a record from before the setting reads as AUTO");
    // a later build's value this one does not know
    buf[CKPT_HDR + FORK_OFF_FPS] = 7;
    n = ckptSeal(buf, CKPT_HDR + FORK_BODY_LEN, FORK_MAGIC, FORK_VERSION, 1);
    CHECK(n && Fork::decode(buf, n, back) && back.fps == FORK_FPS_AUTO, "an unknown value reads as AUTO");
  }

  // ---- settings' own row ----
  {
    CHECK(!uiFrameRateRect(0, nullptr, nullptr, nullptr, nullptr), "no host, no frame-rate row");
    gHostSaveBackup = gHostSaveRestore = noop;
    forkSetFrameRate(FORK_FPS_AUTO);
    clockOpen = true; clockPage = 3; resetConfirm = false;
    step(3);
    int x[3], y[3], w[3], h[3], sx, sy, sw, sh, bx, by, bw, bh;
    bool have = true;
    for (int i = 0; i < 3; i++) have = have && uiFrameRateRect(i, &x[i], &y[i], &w[i], &h[i]);
    const bool laid = have && uiStandbyRect(&sx, &sy, &sw, &sh) && uiSaveBtnRect(0, &bx, &by, &bw, &bh);
    CHECK(laid && y[0] > sy + sh && by > y[0] + h[0] && h[0] >= 44 && x[1] > x[0] + w[0] && x[2] > x[1] + w[1] &&
          y[2] + h[2] < H,
          "three segments under the charging row and over the backup buttons, on screen (y %d)", laid ? y[0] : -1);
    CHECK(!uiFrameRateRect(3, nullptr, nullptr, nullptr, nullptr), "and no fourth");
    if (laid) {
      tap(x[2] + w[2] / 2, y[2] + h[2] / 2);
      CHECK(clockOpen && forkFrameRate() == FORK_FPS_120, "a tap on 120 chooses it");
      tap(x[1] + 3, y[1] + 3);
      CHECK(forkFrameRate() == FORK_FPS_60, "a tap on 60's top-left corner chooses 60");
      tap(x[0] + w[0] - 3, y[0] + h[0] - 3);
      CHECK(forkFrameRate() == FORK_FPS_AUTO, "a tap on AUTO's bottom-right corner chooses AUTO");
      tap((x[0] + w[0] + x[1]) / 2, y[0] + h[0] / 2);
      CHECK(forkFrameRate() == FORK_FPS_AUTO && clockOpen, "the gap between two does nothing");
      resetConfirm = true; step(2);
      tap(x[2] + w[2] / 2, y[2] + h[2] / 2);
      CHECK(forkFrameRate() == FORK_FPS_AUTO, "nothing answers under the reset confirm");
      resetConfirm = false; step(2);
    }
    hz = 60;
    step(3);
    CHECK(uiFrameRateRect(1, nullptr, nullptr, nullptr, nullptr) && !uiFrameRateRect(2, nullptr, nullptr, nullptr, nullptr),
          "a 60 Hz display: two segments, no 120");
    clockOpen = false;
    gHostSaveBackup = gHostSaveRestore = nullptr;
  }

  // ---- CHECK FOR UPDATES: under the backup buttons, only with the app's hook ----
  {
    gHostSaveBackup = gHostSaveRestore = noop;
    clockOpen = true; clockPage = 3; resetConfirm = false;
    step(3);
    CHECK(!uiUpdateBtnRect(nullptr, nullptr, nullptr, nullptr), "no hook, no update button");
    gForkHost.checkUpdate = countUpdate;
    step(3);
    int ux, uy, uw, uh, bx, by, bw, bh, top = 0, bot = 0;
    const bool laid = uiUpdateBtnRect(&ux, &uy, &uw, &uh) && uiSaveBtnRect(1, &bx, &by, &bw, &bh);
    CHECK(laid && uy > by + bh && uh >= 94 && ux + uw >= bx + bw,
          "a finger-tall button under BACK UP and RESTORE, as wide as both (y %d)", laid ? uy : -1);
    // scroll the column until the button is inside the band, then tap it
    for (int i = 0; i < 40 && laid && uiStackBand(&top, &bot) && !(uy >= top && uy + uh <= bot); i++) {
      uiStackScrollSet(uiStackScrollPos() + 40); step(2);
      uiUpdateBtnRect(&ux, &uy, &uw, &uh);
    }
    CHECK(laid && uy >= top && uy + uh <= bot, "it can be scrolled into view");
    if (laid) {
      updateCalls = 0;
      tap(ux + uw / 2, uy + uh / 2);
      CHECK(updateCalls == 1 && clockOpen, "a tap asks the app to check, once");
      tap(ux + uw / 2, uy - SAVE_GAP_PROBE);
      CHECK(updateCalls == 1, "a tap in the gap above it does not");
      resetConfirm = true; step(2);
      tap(ux + uw / 2, uy + uh / 2);
      CHECK(updateCalls == 1, "nothing answers under the reset confirm");
      resetConfirm = false; step(2);
    }
    gForkHost.checkUpdate = nullptr;
    step(3);
    CHECK(!uiUpdateBtnRect(nullptr, nullptr, nullptr, nullptr), "and it goes with the hook");
    clockOpen = false;
    gHostSaveBackup = gHostSaveRestore = nullptr;
  }

  // ---- SEND FEEDBACK: under CHECK FOR UPDATES, only with the app's hook ----
  {
    gHostSaveBackup = gHostSaveRestore = noop;
    gForkHost.checkUpdate = countUpdate;
    clockOpen = true; clockPage = 3; resetConfirm = false;
    step(3);
    CHECK(!uiFeedbackBtnRect(nullptr, nullptr, nullptr, nullptr), "no hook, no feedback button");
    gForkHost.sendFeedback = countFeedback;
    step(3);
    int fx, fy, fw, fh, ux, uy, uw, uh, top = 0, bot = 0;
    const bool laid = uiFeedbackBtnRect(&fx, &fy, &fw, &fh) && uiUpdateBtnRect(&ux, &uy, &uw, &uh);
    CHECK(laid && fy > uy + uh && fh >= 94 && fx == ux && fw == uw,
          "a finger-tall button under CHECK FOR UPDATES, as wide (y %d)", laid ? fy : -1);
    for (int i = 0; i < 60 && laid && uiStackBand(&top, &bot) && !(fy >= top && fy + fh <= bot); i++) {
      uiStackScrollSet(uiStackScrollPos() + 40); step(2);
      uiFeedbackBtnRect(&fx, &fy, &fw, &fh);
    }
    CHECK(laid && fy >= top && fy + fh <= bot, "it can be scrolled into view (y %d, band %d..%d)", fy, top, bot);
    if (laid) {
      feedbackCalls = 0; updateCalls = 0; feedbackDiag[0] = 0;
      tap(fx + fw / 2, fy + fh / 2);
      CHECK(feedbackCalls == 1 && updateCalls == 0 && clockOpen, "a tap asks the app for feedback, once");
      CHECK(strncmp(feedbackDiag, "Game v", 6) == 0 && strstr(feedbackDiag, "Pet: "), "and hands it the game's version: '%s'", feedbackDiag);
      bool ascii = true;
      for (const char *c = feedbackDiag; *c; c++) if ((unsigned char)*c > 126) ascii = false;
      CHECK(ascii && strlen(feedbackDiag) < 160, "in ASCII, inside the button's buffer");
      tap(fx + fw / 2, fy - SAVE_GAP_PROBE);
      CHECK(feedbackCalls == 1 && updateCalls == 0, "a tap in the gap above it does neither");
      resetConfirm = true; step(2);
      tap(fx + fw / 2, fy + fh / 2);
      CHECK(feedbackCalls == 1, "nothing answers under the reset confirm");
      resetConfirm = false; step(2);
    }
    gForkHost.checkUpdate = nullptr;   // without CHECK FOR UPDATES it moves up under BACK UP
    step(3);
    int bx, by, bw, bh;
    CHECK(uiFeedbackBtnRect(&fx, &fy, &fw, &fh) && uiSaveBtnRect(0, &bx, &by, &bw, &bh) && fy > by + bh &&
          fy - (by + bh) < 40, "with no update hook it sits under BACK UP");
    gForkHost.sendFeedback = nullptr;
    step(3);
    CHECK(!uiFeedbackBtnRect(nullptr, nullptr, nullptr, nullptr), "and it goes with the hook");
    clockOpen = false;
    gHostSaveBackup = gHostSaveRestore = nullptr;
  }

  printf("%s\n", fails ? "FAILURES" : "the frame rate is the player's, and only while the screen is lit");
  return fails ? 1 : 0;
}
